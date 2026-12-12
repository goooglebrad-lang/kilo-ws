#include "shared/data/operation_compact.h"

#include <stddef.h>
#include <string.h>

#define FRAME_BYTES (IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE)

_Static_assert(sizeof(irr_operation_compact_policy_t) * IRR_OPERATION_COMPACT_MAX_ZONES <= 576u,
               "Compaction policy workspace exceeds its fixed budget");

static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0u;
    for (unsigned i = 0; i < 8u; ++i) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static bool overlaps(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    if (an > UINTPTR_MAX - x || bn > UINTPTR_MAX - y) return true;
    return x < y + bn && y < x + an;
}

static bool valid_region(const irr_operation_compact_region_t *r)
{
    return r->media != NULL && r->media->erase_size == 1u &&
        r->region_size >= IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE &&
        r->region_size <= r->media->size &&
        r->base_off <= r->media->size - r->region_size;
}

static bool disjoint(const irr_operation_compact_request_t *r)
{
    const irr_media_t *a = r->source.media, *b = r->destination.media;
    if (overlaps(a, sizeof(*a), b, sizeof(*b)) ||
        (a->ctx != NULL && (a->ctx == b->ctx || a->ctx == b)) || b->ctx == a ||
        (a->backing != NULL && b->ctx != NULL && overlaps(a->backing, a->size, b->ctx, 1u)) ||
        (b->backing != NULL && a->ctx != NULL && overlaps(b->backing, b->size, a->ctx, 1u)) ||
        (a->backing != NULL && overlaps(a->backing, a->size, b, sizeof(*b))) ||
        (b->backing != NULL && overlaps(b->backing, b->size, a, sizeof(*a))) ||
        (a->backing != NULL && b->backing != NULL &&
         overlaps(a->backing, a->size, b->backing, b->size))) return false;
    if (a->ops != NULL || b->ops != NULL) return r->physically_disjoint;
    return a->backing != NULL && b->backing != NULL;
}

/* Workspace aliases could otherwise mutate source bytes before validation.
 * Reject overlap among all scratch objects and all directly visible media. */
static bool workspace_disjoint(const irr_operation_compact_request_t *r,
                               const irr_operation_compact_summary_t *summary)
{
    const irr_operation_compact_workspace_t *w = &r->workspace;
    const void *p[] = {w->source_store, w->destination_store, w->source_budget,
        w->destination_budget, w->policies, summary};
    const size_t n[] = {sizeof(*w->source_store), sizeof(*w->destination_store),
        sizeof(*w->source_budget), sizeof(*w->destination_budget),
        w->policy_capacity * sizeof(*w->policies), sizeof(*summary)};
    for (unsigned i = 0u; i < sizeof(p) / sizeof(p[0]); ++i) {
        if (p[i] == NULL || overlaps(p[i], n[i], r, sizeof(*r)) ||
            overlaps(p[i], n[i], r->source.media, sizeof(*r->source.media)) ||
            overlaps(p[i], n[i], r->destination.media, sizeof(*r->destination.media)))
            return false;
        const irr_media_t *m[] = {r->source.media, r->destination.media};
        for (unsigned j = 0u; j < 2u; ++j)
            if ((m[j]->backing != NULL && overlaps(p[i], n[i], m[j]->backing, m[j]->size)) ||
                (m[j]->ctx != NULL && overlaps(p[i], n[i], m[j]->ctx, 1u)))
                return false;
        for (unsigned j = 0u; j < i; ++j)
            if (overlaps(p[i], n[i], p[j], n[j])) return false;
    }
    return true;
}

static bool recover(const irr_operation_compact_request_t *r, bool destination)
{
    const irr_operation_compact_region_t *region = destination ? &r->destination : &r->source;
    irr_operation_store_t *s = destination ? r->workspace.destination_store : r->workspace.source_store;
    irr_operation_budget_t *b = destination ? r->workspace.destination_budget : r->workspace.source_budget;
    irr_operation_store_init(s, region->media, region->base_off, region->region_size);
    if (!irr_operation_store_set_budget_workspace(s, b) ||
        !irr_operation_store_require_budget(s, r->require_budget) ||
        !irr_operation_store_require_identity(s, &r->expected_identity) ||
        !irr_operation_store_require_run_guard(s) ||
        !irr_operation_store_set_policy_callback(s, r->policy_codec, r->policy_ctx)) return false;
    (void)irr_operation_store_recover(s);
    return s->ready && s->status == IRR_OPERATION_STORE_OK &&
        s->journal.ready && s->journal.torn == 0u;
}

static uint32_t frame(const irr_journal_t *j, uint32_t off, uint64_t expected,
                      uint8_t *payload, uint8_t *kind, uint8_t *len)
{
    uint8_t buf[FRAME_BYTES];
    if (off >= j->head) return 0u;
    uint32_t want = j->head - off;
    if (want > sizeof(buf)) want = sizeof(buf);
    if (irr_media_read(j->media, j->base_off + off, buf, want) != IRR_MEDIA_OK) return 0u;
    uint64_t seq;
    uint32_t n = irr_journal_decode(buf, want, &seq, kind, payload, len);
    return n != 0u && seq == expected ? n : 0u;
}

static uint32_t policy_slot(const irr_operation_compact_request_t *r,
                            uint32_t count, uint64_t zone)
{
    for (uint32_t i = 0u; i < count; ++i)
        if (r->workspace.policies[i].zone_id == zone) return i;
    return count;
}

static bool keep(const irr_operation_compact_request_t *r, uint32_t zones,
                 uint8_t kind, const uint8_t *p, uint64_t seq)
{
    if (kind != IRR_JOURNAL_KIND_OP_POLICY) return true;
    uint32_t slot = policy_slot(r, zones, get64(p + 2));
    return slot < zones && r->workspace.policies[slot].latest_seq == seq;
}

static bool budget_equal(const irr_operation_budget_projection_t *a,
                         const irr_operation_budget_projection_t *b)
{
    if (a->configured != b->configured || a->inventory_seen != b->inventory_seen ||
        a->batch_open != b->batch_open || a->legacy_seen != b->legacy_seen ||
        a->rebase_required != b->rebase_required || a->batch_received != b->batch_received ||
        a->profile.id != b->profile.id || a->profile.capacity_ul != b->profile.capacity_ul ||
        a->profile.reserve_ul != b->profile.reserve_ul || a->profile.count != b->profile.count)
        return false;
    for (unsigned i = 0u; i < a->profile.count; ++i) {
        const irr_operation_budget_zone_t *x = &a->profile.zones[i], *y = &b->profile.zones[i];
        if (x->zone_id != y->zone_id || x->rolling_cap_ul != y->rolling_cap_ul ||
            x->minimum_interval_us != y->minimum_interval_us) return false;
    }
    const irr_budget_t *x = &a->ledger, *y = &b->ledger;
    if (x->capacity_ul != y->capacity_ul || x->reserve_ul != y->reserve_ul ||
        x->available_ul != y->available_ul || x->lifetime_consumed_ul != y->lifetime_consumed_ul ||
        x->high_water_id != y->high_water_id || x->now_us != y->now_us ||
        x->tank_known != y->tank_known || x->uncertain != y->uncertain) return false;
    for (unsigned i = 0u; i < IRR_BUDGET_SLOTS; ++i) {
        const irr_budget_entry_t *u = &x->entries[i], *v = &y->entries[i];
        if (u->id != v->id || u->zone_id != v->zone_id || u->reserved_ul != v->reserved_ul ||
            u->charged_ul != v->charged_ul || u->finished_us != v->finished_us ||
            u->dispatched != v->dispatched || u->terminal != v->terminal) return false;
    }
    return true;
}

static bool run_state_equal(const irr_operation_store_run_state_t *a,
                            const irr_operation_store_run_state_t *b)
{
    const irr_operation_store_close_t *x = &a->close, *y = &b->close;
    return !a->owned && !b->owned && a->closed == b->closed && a->recovered == b->recovered && a->revoked == b->revoked &&
        a->guard_version == b->guard_version && a->run_token_highwater == b->run_token_highwater &&
        a->operation_id_highwater == b->operation_id_highwater &&
        a->previous_closed_token == b->previous_closed_token && a->config_revision == b->config_revision &&
        a->opened_us == b->opened_us &&
        a->rebind_pending == b->rebind_pending && a->rebind_revision == b->rebind_revision &&
        memcmp(a->rebind_digest, b->rebind_digest, sizeof(a->rebind_digest)) == 0 &&
        memcmp(a->bound_config_digest, b->bound_config_digest, sizeof(a->bound_config_digest)) == 0 &&
        x->desired_enable_on_restart == y->desired_enable_on_restart &&
        x->quiescence_basis == y->quiescence_basis && x->run_token == y->run_token &&
        x->operation_id_highwater == y->operation_id_highwater &&
        x->config_revision == y->config_revision && x->budget_profile_id == y->budget_profile_id &&
        x->now_us == y->now_us && x->quiescence_generation == y->quiescence_generation &&
        x->policy_count == y->policy_count &&
        memcmp(x->config_digest, y->config_digest, sizeof(x->config_digest)) == 0 &&
        memcmp(x->policy_digest, y->policy_digest, sizeof(x->policy_digest)) == 0;
}

static bool checkpoint_valid(const irr_operation_compact_request_t *r,
                             const irr_operation_store_t *store,
                             const irr_operation_store_run_state_t *state)
{
    return !(state->closed && !state->revoked) ||
        (r->checkpoint_codec != NULL && r->checkpoint_codec(r->checkpoint_ctx, store));
}

irr_operation_compact_status_t irr_operation_compact_export(
    const irr_operation_compact_request_t *r, irr_operation_compact_summary_t *summary)
{
    if (r == NULL || summary == NULL || !valid_region(&r->source) ||
        !valid_region(&r->destination) || !r->source_offline_exclusive ||
        !r->destination_explicit_blank || !irr_operation_store_identity_valid(&r->expected_identity) ||
        r->policy_codec == NULL) return IRR_OPERATION_COMPACT_ERR_ARGUMENT;
    if (r->workspace.policy_capacity == 0u ||
        r->workspace.policy_capacity > IRR_OPERATION_COMPACT_MAX_ZONES)
        return IRR_OPERATION_COMPACT_ERR_LIMIT;
    if (!disjoint(r) || !workspace_disjoint(r, summary)) return IRR_OPERATION_COMPACT_ERR_ALIAS;
    if (!recover(r, false)) return IRR_OPERATION_COMPACT_ERR_SOURCE;
    irr_operation_store_t *src = r->workspace.source_store, *dst = r->workspace.destination_store;
    irr_operation_compact_summary_t result = {0};
    result.source_bytes = src->journal.head;
    result.source_records = src->journal.count;
    result.next_id = src->next_id;
    result.run_guard_id = src->run_guard_id;
    if (!irr_operation_store_run_state(src, &result.run_state) || result.run_state.owned ||
        !checkpoint_valid(r, src, &result.run_state)) return IRR_OPERATION_COMPACT_ERR_SOURCE;
    uint8_t p[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
    uint32_t zones = 0u, off = 0u;
    for (uint64_t seq = 1u; seq <= result.source_records; ++seq) {
        uint32_t n = frame(&src->journal, off, seq, p, &kind, &len);
        if (n == 0u) return IRR_OPERATION_COMPACT_ERR_SOURCE;
        if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
            bool approved = (r->policy_v1_approved && len == 80u && p[0] == 1u) ||
                (r->policy_v2_approved && len == 98u && p[0] == 2u) ||
                (r->policy_v3_approved && len == 105u && p[0] == 3u);
            if (!approved ||
                !irr_zone_id_valid(get64(p + 2)) || !r->policy_codec(r->policy_ctx, p, len, false))
                return IRR_OPERATION_COMPACT_ERR_POLICY;
            uint32_t slot = policy_slot(r, zones, get64(p + 2));
            if (slot == zones) {
                if (zones == r->workspace.policy_capacity) return IRR_OPERATION_COMPACT_ERR_LIMIT;
                r->workspace.policies[slot].zone_id = get64(p + 2);
                ++zones;
            }
            r->workspace.policies[slot].latest_seq = seq;
        }
        if (kind == IRR_JOURNAL_KIND_OP_ADMIT) {
            /* All supported ADMIT schemas carry an explicit ID at offset 2. */
            if (len < 10u) return IRR_OPERATION_COMPACT_ERR_SOURCE;
            uint64_t id = get64(p + 2);
            if (id > result.high_water_id) result.high_water_id = id;
        }
        off += n;
    }
    /* Plan in a second bounded pass, before the first destination mutation. */
    off = 0u;
    for (uint64_t seq = 1u; seq <= result.source_records; ++seq) {
        uint32_t n = frame(&src->journal, off, seq, p, &kind, &len);
        if (n == 0u) return IRR_OPERATION_COMPACT_ERR_SOURCE;
        if (keep(r, zones, kind, p, seq)) {
            ++result.destination_records;
            result.destination_bytes += n;
            if (kind == IRR_JOURNAL_KIND_BOOT_RUN_GUARD) {
                /* Legacy tokens are frame sequences. V2 independent tokens may
                 * move, but their complete source-validated payload never changes. */
                if (len == 17u && p[0] == 1u) {
                    if (seq != result.destination_records || get64(p + 1) != seq)
                        return IRR_OPERATION_COMPACT_ERR_SOURCE;
                } else if (len != 76u || p[0] != 2u || get64(p + 4) == 0u ||
                           get64(p + 4) == UINT64_MAX) return IRR_OPERATION_COMPACT_ERR_SOURCE;
            }
        } else ++result.removed_policy_records;
        off += n;
    }
    if (result.destination_bytes > r->destination.region_size) return IRR_OPERATION_COMPACT_ERR_LIMIT;
    irr_journal_init(&dst->journal, r->destination.media, r->destination.base_off,
                     r->destination.region_size);
    (void)irr_journal_recover(&dst->journal);
    if (!dst->journal.ready || dst->journal.head != 0u || dst->journal.count != 0u)
        return IRR_OPERATION_COMPACT_ERR_DESTINATION;
    off = 0u;
    for (uint64_t seq = 1u; seq <= result.source_records; ++seq) {
        uint32_t n = frame(&src->journal, off, seq, p, &kind, &len);
        if (n == 0u) return IRR_OPERATION_COMPACT_ERR_SOURCE;
        if (keep(r, zones, kind, p, seq) &&
            irr_journal_append(&dst->journal, kind, p, len) == 0u)
            return IRR_OPERATION_COMPACT_ERR_IO;
        off += n;
    }
    /* Independent full tail/framing and semantic recovery, never live ownership. */
    if (!recover(r, true)) return IRR_OPERATION_COMPACT_ERR_VERIFY;
    irr_operation_store_run_state_t destination_run;
    if (!irr_operation_store_run_state(dst, &destination_run) ||
        !run_state_equal(&result.run_state, &destination_run) ||
        !checkpoint_valid(r, dst, &destination_run)) return IRR_OPERATION_COMPACT_ERR_VERIFY;
    if (dst->journal.head != result.destination_bytes || dst->journal.count != result.destination_records ||
        src->next_id != dst->next_id || src->active_count != dst->active_count ||
        src->identity_seen != dst->identity_seen || src->run_guard_id != dst->run_guard_id ||
        src->run_guard_owned != dst->run_guard_owned || src->recovery_latched != dst->recovery_latched ||
        irr_operation_store_control_suspended(src) != irr_operation_store_control_suspended(dst) ||
        irr_operation_store_recovery_required(src) != irr_operation_store_recovery_required(dst) ||
        !budget_equal(src->budget, dst->budget)) return IRR_OPERATION_COMPACT_ERR_VERIFY;
    off = 0u;
    uint32_t dest_off = 0u;
    uint64_t dest_seq = 1u;
    for (uint64_t seq = 1u; seq <= result.source_records; ++seq) {
        uint32_t n = frame(&src->journal, off, seq, p, &kind, &len);
        if (n == 0u) return IRR_OPERATION_COMPACT_ERR_VERIFY;
        if (keep(r, zones, kind, p, seq)) {
            uint8_t q[IRR_JOURNAL_MAX_PAYLOAD], dk, dl;
            uint32_t dn = frame(&dst->journal, dest_off, dest_seq++, q, &dk, &dl);
            if (dn != n || dk != kind || dl != len || memcmp(p, q, len) != 0)
                return IRR_OPERATION_COMPACT_ERR_VERIFY;
            dest_off += dn;
        }
        if (kind == IRR_JOURNAL_KIND_OP_ADMIT) {
            irr_operation_store_entry_t a = {0}, b = {0};
            uint64_t id = get64(p + 2);
            if (irr_operation_store_find_id(src, id, &a) != IRR_OPERATION_STORE_OK ||
                irr_operation_store_find_id(dst, id, &b) != IRR_OPERATION_STORE_OK ||
                a.recovery != b.recovery || a.recovery_required != b.recovery_required ||
                a.dispatch_intent != b.dispatch_intent || a.terminal_committed != b.terminal_committed ||
                a.view.id != b.view.id || a.view.phase != b.view.phase ||
                a.view.outcome != b.view.outcome || a.view.rejection != b.view.rejection)
                return IRR_OPERATION_COMPACT_ERR_VERIFY;
        }
        off += n;
    }
    if (dest_off != result.destination_bytes) return IRR_OPERATION_COMPACT_ERR_VERIFY;
    result.reclaimed_bytes = result.source_bytes - result.destination_bytes;
    result.verified = true;
    *summary = result;
    return IRR_OPERATION_COMPACT_OK;
}

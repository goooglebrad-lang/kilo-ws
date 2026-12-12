/**
 * @file operation_store.c
 * @brief Implementation of the durable operation admission store (see
 *        operation_store.h).
 *
 * @req FLS-T-010
 */

#include "shared/data/operation_store.h"

#include <string.h>

/** @brief Legacy v1 ADMIT payload size. */
#define IRR_OP_STORE_V1_ADMIT_SIZE 62u
/** @brief Current ADMIT payload size. */
#define IRR_OP_STORE_ADMIT_SIZE 95u
#define IRR_OP_STORE_KEYED_ADMIT_SIZE 112u
#define IRR_OP_STORE_BUDGET_ADMIT_SIZE 121u
/* OP_BUDGET v1: version,type,profile_id then exact per-type fields (LE).
 * TANK: capacity,reserve,count (27); ZONE: index,zone,cap,interval (35);
 * COMMIT: count (11); INVENTORY: amount,now (26); REBASE: now (18).
 * CONFIG batches are contiguous and ordered, and publish only at COMMIT. */
enum { BUDGET_CONFIG_TANK = 1, BUDGET_CONFIG_ZONE = 2,
       BUDGET_CONFIG_COMMIT = 3, BUDGET_INVENTORY = 4, BUDGET_REBASE = 5 };
/** @brief DISPATCH_INTENT payload size. */
#define IRR_OP_STORE_DISPATCH_SIZE 18u
/** @brief Legacy terminal payload size. */
#define IRR_OP_STORE_LEGACY_TERMINAL_SIZE 44u
/** @brief Current terminal payload size. */
#define IRR_OP_STORE_TERMINAL_SIZE 45u
/** @brief IDENTITY payload size (tag + identity bytes). */
#define IRR_OP_STORE_IDENTITY_SIZE (1u + IRR_OPERATION_STORE_IDENTITY_BYTES)
/** @brief BOOT_RUN_GUARD payload size. */
#define IRR_OP_STORE_RUN_GUARD_SIZE 17u
#define IRR_OP_STORE_OPEN_SIZE 76u
#define IRR_OP_STORE_CLOSE_SIZE 120u
#define IRR_OP_STORE_REVOKE_SIZE 17u
/* Fault ack: version,source,serial,code_len,code[,acked_us]. */
#define IRR_OP_STORE_FAULT_KEY_SIZE 7u
#define IRR_OP_STORE_FAULT_ACK_EXTRA 8u
#define IRR_OP_STORE_FAULT_ACK_MAX_SIZE \
    (IRR_OP_STORE_FAULT_KEY_SIZE + IRR_OPERATION_STORE_FAULT_CODE_MAX + \
     IRR_OP_STORE_FAULT_ACK_EXTRA)
/* Canonical event: version,type,severity,source,serial,code_len,code,time. */
#define IRR_OP_STORE_EVENT_KEY_SIZE 9u

/** @brief Validate a provisioned store identity. */
bool irr_operation_store_identity_valid(const irr_operation_store_identity_t *identity)
{
    if (identity == NULL) return false;
    bool nonzero = false, nonerased = false;
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_IDENTITY_BYTES; ++i) {
        nonzero |= identity->bytes[i] != 0u;
        nonerased |= identity->bytes[i] != 0xFFu;
    }
    return nonzero && nonerased;
}

_Static_assert(IRR_OP_STORE_ADMIT_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "ADMIT payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_KEYED_ADMIT_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "keyed ADMIT payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_BUDGET_ADMIT_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "budget ADMIT payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_DISPATCH_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "DISPATCH_INTENT payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_TERMINAL_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "TERMINAL payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_FAULT_ACK_MAX_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "fault acknowledgement payload exceeds journal capacity");
_Static_assert(IRR_OPERATION_STORE_EVENT_MAX_PAYLOAD <= IRR_JOURNAL_MAX_PAYLOAD,
               "canonical event payload exceeds journal capacity");
_Static_assert(IRR_OPERATION_STORE_EVENT_MAX_PAYLOAD <= 160u,
               "canonical event payload exceeds the 160-byte contract");
_Static_assert(IRR_OP_STORE_EVENT_KEY_SIZE == IRR_OPERATION_STORE_EVENT_HEADER_SIZE,
               "canonical event header size mismatch");
_Static_assert(IRR_OPERATION_STORE_CALIBRATION_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "calibration payload exceeds journal capacity");
_Static_assert(IRR_OPERATION_STORE_CALIBRATION_SIZE <= 160u,
               "calibration payload exceeds the 160-byte contract");
_Static_assert(IRR_OPERATION_STORE_ACTIVE_CAPACITY <= IRR_OPERATION_STORE_SLOTS,
               "active capacity exceeds store slots");
_Static_assert(sizeof(irr_operation_budget_t) <= IRR_OPERATION_BUDGET_WORKSPACE_MAX_BYTES,
               "budget workspace exceeds the explicit 4.5 KiB bound");

/** @brief Store a little-endian 32-bit value. */
static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/** @brief Load a little-endian 32-bit value. */
static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/** @brief Store a little-endian 16-bit value. */
static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

/** @brief Load a little-endian 16-bit value. */
static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/** @brief Store a little-endian signed 32-bit value. */
static void put_i32(uint8_t *p, int32_t v)
{
    put_u32(p, (uint32_t)v);
}

/** @brief Load a little-endian signed 32-bit value. */
static int32_t get_i32(const uint8_t *p)
{
    return (int32_t)get_u32(p);
}

/** @brief Store a little-endian 64-bit value. */
static void put_u64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
}

/** @brief Load a little-endian 64-bit value. */
static uint64_t get_u64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) {
        v = (v << 8) | p[i];
    }
    return v;
}

/** @brief Store a monotonic time value. */
static void put_time(uint8_t *p, irr_time_us v)
{
    put_u64(p, (uint64_t)v);
}

/** @brief Load a monotonic time value. */
static irr_time_us get_time(const uint8_t *p)
{
    return (irr_time_us)get_u64(p);
}

/** @brief Test whether a monotonic instant is usable. */
static bool time_is_valid(irr_time_us t)
{
    return t >= 0 && t != IRR_TIME_NEVER;
}

static bool digest_valid(const uint8_t *digest)
{
    bool nonzero = false, nonerased = false;
    for (unsigned i = 0; i < IRR_OPERATION_STORE_DIGEST_BYTES; ++i) {
        nonzero |= digest[i] != 0u;
        nonerased |= digest[i] != 0xffu;
    }
    return nonzero && nonerased;
}

/* Do not confuse a cold clock rebase requirement with unknown water. */
static bool run_clean(const irr_operation_store_t *store)
{
    if (store->active_count != 0u || store->recovery_latched) return false;
    const irr_operation_budget_projection_t *b = store->budget;
    if (b == NULL || !b->configured) return !store->budget_required;
    if (b->batch_open || b->legacy_seen || !b->inventory_seen ||
        !b->ledger.tank_known || b->ledger.uncertain) return false;
    for (unsigned i = 0; i < IRR_BUDGET_SLOTS; ++i)
        if (b->ledger.entries[i].id != 0u && !b->ledger.entries[i].terminal) return false;
    return true;
}

static uint64_t run_profile(const irr_operation_store_t *store)
{
    return store->budget != NULL && store->budget->configured ? store->budget->profile.id : 0u;
}

static void encode_close(uint8_t *p, const irr_operation_store_close_t *c)
{
    memset(p, 0, IRR_OP_STORE_CLOSE_SIZE);
    p[0] = 1u;
    p[1] = c->desired_enable_on_restart ? 1u : 0u;
    p[2] = c->quiescence_basis;
    put_u64(p + 4, c->run_token);
    put_u64(p + 12, c->operation_id_highwater);
    put_u64(p + 20, c->config_revision);
    put_u64(p + 28, c->budget_profile_id);
    put_time(p + 36, c->now_us);
    put_u64(p + 44, c->quiescence_generation);
    memcpy(p + 52, c->config_digest, 32u);
    memcpy(p + 84, c->policy_digest, 32u);
    put_u32(p + 116, c->policy_count);
}

static bool apply_close(irr_operation_store_t *store, const uint8_t *p,
    uint8_t len, uint64_t max_id, bool publish, bool recovery)
{
    if (len != IRR_OP_STORE_CLOSE_SIZE || p[0] != (recovery ? IRR_OPERATION_STORE_RECOVER_VERSION : 1u) ||
        (recovery ? (p[1] != 0u || p[3] != 2u || store->run_state.guard_version != 2u) :
                    ((p[1] & ~1u) != 0u || p[3] != 0u)) ||
        (p[2] != IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW &&
         p[2] != IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP) ||
        store->run_guard_id == 0u || store->run_state.closed || store->run_state.revoked ||
        store->run_state.rebind_pending ||
        !run_clean(store) || get_u64(p + 4) != store->run_guard_id ||
        get_u64(p + 12) != max_id || get_u64(p + 20) == 0u ||
        get_u64(p + 20) == UINT64_MAX || get_u64(p + 28) != run_profile(store) ||
        !time_is_valid(get_time(p + 36)) || (!recovery && get_time(p + 36) < store->run_state.opened_us) ||
        (!recovery && store->budget != NULL && store->budget->configured &&
         get_time(p + 36) < store->budget->ledger.now_us) || get_u64(p + 44) == 0u ||
        get_u64(p + 44) == UINT64_MAX || !digest_valid(p + 52) || !digest_valid(p + 84) ||
        (store->run_state.guard_version == 2u &&
         (store->run_state.config_revision != get_u64(p + 20) ||
          memcmp(store->run_state.bound_config_digest, p + 52, 32u) != 0))) return false;
    if (!publish) return true;
    irr_operation_store_close_t *c = &store->run_state.close;
    c->desired_enable_on_restart = p[1] != 0u;
    c->quiescence_basis = p[2];
    c->run_token = get_u64(p + 4);
    c->operation_id_highwater = get_u64(p + 12);
    c->config_revision = get_u64(p + 20);
    c->budget_profile_id = get_u64(p + 28);
    c->now_us = get_time(p + 36);
    c->quiescence_generation = get_u64(p + 44);
    memcpy(c->config_digest, p + 52, 32u);
    memcpy(c->policy_digest, p + 84, 32u);
    c->policy_count = get_u32(p + 116);
    store->run_state.closed = true;
    store->run_state.recovered = recovery;
    store->run_state.previous_closed_token = c->run_token;
    store->run_guard_owned = false;
    store->bootstrap_only = false;
    return true;
}

static bool apply_rebind(irr_operation_store_t *s, const uint8_t *p, uint8_t len,
                         uint64_t highwater, bool publish)
{
    irr_operation_store_run_state_t *r = &s->run_state;
    if (r->guard_version != 2u || r->closed || r->revoked || !run_clean(s)) return false;
    if (len == 97u && p[0] == 1u) {
        if (r->rebind_pending || get_u64(p + 1) != s->run_guard_id ||
            get_u64(p + 9) != highwater || get_u64(p + 17) != r->config_revision ||
            memcmp(p + 25, r->bound_config_digest, 32) != 0 ||
            get_u64(p + 57) != r->config_revision + 1u ||
            get_u64(p + 57) == UINT64_MAX || !digest_valid(p + 65)) return false;
        if (publish) {
            r->rebind_pending = true;
            r->rebind_revision = get_u64(p + 57);
            memcpy(r->rebind_digest, p + 65, 32);
        }
        return true;
    }
    if (len != 10u || p[0] != 2u || p[1] > 1u || !r->rebind_pending ||
        get_u64(p + 2) != s->run_guard_id) return false;
    if (publish) {
        if (p[1] != 0u) {
            r->config_revision = r->rebind_revision;
            memcpy(r->bound_config_digest, r->rebind_digest, 32);
        }
        r->rebind_pending = false;
        r->rebind_revision = 0;
        memset(r->rebind_digest, 0, 32);
    }
    return true;
}

/* Known policy schemas only, with no evaluated/claimed/spent/latched state.
 * The owner codec additionally validates recurrence and all structural fields. */
static bool pristine_policy(const uint8_t *p, uint8_t len)
{
    if (!((len == 80u && p[0] == 1u) || (len == 98u && p[0] == 2u) ||
          (len == 105u && p[0] == 3u)) ||
        (p[1] & ~3u) != 0u) return false;
    for (unsigned i = 10; i < 34; ++i)
        if (p[i] != (((p[1] & 3u) == 1u) ? 255u : 0u)) return false;
    for (unsigned i = 34; i < 80; ++i) {
        if ((p[1] & 2u) != 0u && i >= 71u && i < 79u) continue;
        if (p[i] != 0u) return false;
    }
    return true;
}

static bool apply_open(irr_operation_store_t *store, const uint8_t *p, uint8_t len, bool publish)
{
    bool first = store->run_guard_id == 0u;
    if (len != IRR_OP_STORE_OPEN_SIZE || p[0] != 2u || p[1] != 1u ||
        p[2] != (first ? 0u : 1u) || p[3] != 0u || !store->identity_seen ||
        store->run_state.revoked || !run_clean(store) ||
        (first ? !store->bootstrap_only : !store->run_state.closed) ||
        store->run_state.run_token_highwater >= UINT64_MAX - 1u ||
        get_u64(p + 4) != store->run_state.run_token_highwater + 1u ||
        get_u64(p + 12) != store->run_state.previous_closed_token ||
        !time_is_valid(get_time(p + 20)) || get_u64(p + 28) == 0u ||
        get_u64(p + 28) == UINT64_MAX || get_u64(p + 36) != run_profile(store) ||
        !digest_valid(p + 44)) return false;
    if (!first && (get_u64(p + 28) != store->run_state.close.config_revision ||
        memcmp(p + 44, store->run_state.close.config_digest, 32u) != 0)) return false;
    if (!publish) return true;
    if (store->budget != NULL && store->budget->configured) {
        if (irr_budget_rebase(&store->budget->ledger, get_time(p + 20)) != IRR_BUDGET_OK)
            return false;
        store->budget->rebase_required = false;
    }
    store->run_guard_id = get_u64(p + 4);
    store->run_state.run_token_highwater = store->run_guard_id;
    store->run_state.config_revision = get_u64(p + 28);
    store->run_state.opened_us = get_time(p + 20);
    memcpy(store->run_state.bound_config_digest, p + 44, 32u);
    store->run_state.guard_version = 2u;
    store->run_state.closed = false;
    store->run_state.recovered = false;
    store->bootstrap_only = false;
    return true;
}

bool irr_operation_budget_profile_valid(const irr_operation_budget_profile_t *p)
{
    if (p == NULL || p->id == 0u || p->id == UINT64_MAX ||
        p->capacity_ul == 0u || p->capacity_ul == UINT64_MAX ||
        p->reserve_ul > p->capacity_ul || p->count == 0u ||
        p->count > IRR_OPERATION_BUDGET_MAX_ZONES) return false;
    for (unsigned i = 0; i < p->count; ++i) {
        const irr_operation_budget_zone_t *z = &p->zones[i];
        if (!irr_zone_id_valid(z->zone_id) || z->rolling_cap_ul == 0u ||
            z->rolling_cap_ul == UINT64_MAX || z->minimum_interval_us < 0 ||
            z->minimum_interval_us > IRR_BUDGET_DAY_US) return false;
        for (unsigned j = 0; j < i; ++j)
            if (p->zones[j].zone_id == z->zone_id) return false;
    }
    return true;
}

static bool profiles_equal(const irr_operation_budget_profile_t *a,
                           const irr_operation_budget_profile_t *b)
{
    if (a->id != b->id || a->capacity_ul != b->capacity_ul ||
        a->reserve_ul != b->reserve_ul || a->count != b->count) return false;
    for (unsigned i = 0; i < a->count; ++i)
        if (a->zones[i].zone_id != b->zones[i].zone_id ||
            a->zones[i].rolling_cap_ul != b->zones[i].rolling_cap_ul ||
            a->zones[i].minimum_interval_us != b->zones[i].minimum_interval_us) return false;
    return true;
}

static const irr_operation_budget_zone_t *budget_zone(
    const irr_operation_budget_profile_t *p, irr_zone_id_t zone)
{
    for (unsigned i = 0; i < p->count; ++i)
        if (p->zones[i].zone_id == zone) return &p->zones[i];
    return NULL;
}

static irr_operation_store_status_t budget_status(irr_budget_status_t status)
{
    switch (status) {
    case IRR_BUDGET_OK: return IRR_OPERATION_STORE_OK;
    case IRR_BUDGET_UNKNOWN: return IRR_OPERATION_STORE_ERR_BUDGET_UNKNOWN;
    case IRR_BUDGET_WATER: return IRR_OPERATION_STORE_ERR_BUDGET_WATER;
    case IRR_BUDGET_CAP: return IRR_OPERATION_STORE_ERR_BUDGET_CAP;
    case IRR_BUDGET_INTERVAL: return IRR_OPERATION_STORE_ERR_BUDGET_INTERVAL;
    case IRR_BUDGET_FULL: return IRR_OPERATION_STORE_ERR_FULL;
    case IRR_BUDGET_ARGUMENT: return IRR_OPERATION_STORE_ERR_ARGUMENT;
    case IRR_BUDGET_TIME:
    case IRR_BUDGET_STATE:
    default: return IRR_OPERATION_STORE_ERR_STATE;
    }
}

static bool apply_budget_record(irr_operation_store_t *store, const uint8_t *p, uint8_t len)
{
    irr_operation_budget_projection_t *b = store->budget;
    if (b == NULL || len < 10u || p[0] != 1u) return false;
    uint64_t profile_id = get_u64(p + 2);
    if (p[1] == BUDGET_CONFIG_TANK) {
        if (len != 27u || b->configured || b->batch_open || !store->identity_seen ||
            !store->bootstrap_only || store->run_guard_id != 0u || b->legacy_seen) return false;
        memset(&b->profile, 0, sizeof(b->profile));
        b->profile.id = profile_id;
        b->profile.capacity_ul = get_u64(p + 10);
        b->profile.reserve_ul = get_u64(p + 18);
        b->profile.count = p[26];
        if (profile_id == 0u || profile_id == UINT64_MAX || p[26] == 0u ||
            p[26] > IRR_OPERATION_BUDGET_MAX_ZONES ||
            !irr_budget_init(&b->ledger, b->profile.capacity_ul, b->profile.reserve_ul)) return false;
        b->batch_open = true;
        b->batch_received = 0u;
        return true;
    }
    if (profile_id != b->profile.id) return false;
    if (p[1] == BUDGET_CONFIG_ZONE) {
        if (len != 35u || !b->batch_open || p[10] != b->batch_received ||
            b->batch_received >= b->profile.count) return false;
        irr_operation_budget_zone_t *z = &b->profile.zones[b->batch_received++];
        z->zone_id = get_u64(p + 11);
        z->rolling_cap_ul = get_u64(p + 19);
        z->minimum_interval_us = get_time(p + 27);
        return true;
    }
    if (p[1] == BUDGET_CONFIG_COMMIT) {
        if (len != 11u || !b->batch_open || p[10] != b->profile.count ||
            b->batch_received != b->profile.count || !irr_operation_budget_profile_valid(&b->profile))
            return false;
        b->batch_open = false;
        b->configured = true;
        return true;
    }
    if (!b->configured || b->batch_open) return false;
    if (p[1] == BUDGET_INVENTORY) {
        if (len != 26u || b->inventory_seen || b->legacy_seen || !store->bootstrap_only ||
            store->run_guard_id != 0u || !time_is_valid(get_time(p + 18)) ||
            irr_budget_advance(&b->ledger, get_time(p + 18)) != IRR_BUDGET_OK ||
            irr_budget_reconcile_tank(&b->ledger, get_u64(p + 10)) != IRR_BUDGET_OK) return false;
        b->inventory_seen = true;
        return true;
    }
    if (p[1] == BUDGET_REBASE) {
        return len == 18u && irr_budget_rebase(&b->ledger, get_time(p + 10)) == IRR_BUDGET_OK;
    }
    return false;
}

static bool budget_reserve(irr_operation_budget_projection_t *b, irr_budget_t *candidate,
    const irr_operation_admission_t *a, irr_operation_id_t id, irr_time_us now)
{
    const irr_operation_budget_zone_t *z = budget_zone(&b->profile, a->request.zone_id);
    return b->configured && !b->legacy_seen && b->inventory_seen &&
        a->budget_profile_id == b->profile.id && a->accounting_class == 0u &&
        a->reserved_ul == a->request.requested_volume_ul && z != NULL &&
        irr_budget_advance(candidate, now) == IRR_BUDGET_OK &&
        irr_budget_reserve(candidate, id, a->request.zone_id, a->reserved_ul,
            z->rolling_cap_ul, z->minimum_interval_us) == IRR_BUDGET_OK;
}

/** @brief Validate a complete admission envelope. */
static bool admission_valid(const irr_operation_admission_t *admission)
{
    return admission != NULL && irr_operation_request_valid(&admission->request) &&
        admission->binding.pc_serial != 0u &&
        admission->binding.pc_serial != admission->binding.vc_serial &&
        admission->binding.physical_outlet <= IRR_ZONE_PHYSICAL_OUTLET_MAX &&
        admission->reserved_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
        (admission->reserved_ul == 0u ||
         admission->reserved_ul >= admission->request.requested_volume_ul);
}

/** @brief Test whether an instant is inside the request window. */
static bool inside_window(const irr_operation_request_t *request, irr_time_us now_us)
{
    return (request->window_start_us == IRR_TIME_NEVER || now_us >= request->window_start_us) &&
        (request->window_close_us == IRR_TIME_NEVER || now_us < request->window_close_us);
}

/** @brief Test whether an outcome is terminal. */
static bool terminal_outcome_valid(irr_operation_outcome_t outcome)
{
    return outcome == IRR_OP_OUTCOME_SUCCESS ||
           outcome == IRR_OP_OUTCOME_CANCELLED ||
           outcome == IRR_OP_OUTCOME_FAILED ||
           outcome == IRR_OP_OUTCOME_UNCERTAIN;
}

/** @brief Test whether a phase may carry dispatch intent. */
static bool dispatch_phase_valid(irr_operation_phase_t phase)
{
    return phase == IRR_OP_PHASE_PREPARING || phase == IRR_OP_PHASE_OPENING ||
           phase == IRR_OP_PHASE_STARTING;
}

/** @brief Test whether an isolation-quality value is defined. */
static bool isolation_quality_valid(uint8_t q)
{
    return q <= (uint8_t)IRR_ISOLATION_MECHANICAL;
}

/** @brief Find a mutable entry by operation ID. */
static irr_operation_store_entry_t *find_entry(irr_operation_store_t *store,
                                               irr_operation_id_t id)
{
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        if (store->entries[i].view.id == id) {
            return &store->entries[i];
        }
    }
    return NULL;
}

/** @brief Find a const entry by operation ID. */
static const irr_operation_store_entry_t *find_entry_const(
    const irr_operation_store_t *store, irr_operation_id_t id)
{
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        if (store->entries[i].view.id == id) {
            return &store->entries[i];
        }
    }
    return NULL;
}

/** @brief Find an unused entry slot. */
static uint32_t find_free_slot(const irr_operation_store_t *store)
{
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        if (store->entries[i].view.id == IRR_OPERATION_ID_NONE) {
            return i;
        }
    }
    return IRR_OPERATION_STORE_SLOTS;
}

/** @brief Find the oldest committed terminal slot for eviction. */
static uint32_t find_oldest_terminal_slot(const irr_operation_store_t *store)
{
    uint32_t slot = IRR_OPERATION_STORE_SLOTS;
    irr_operation_id_t oldest = UINT64_MAX;
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        const irr_operation_store_entry_t *e = &store->entries[i];
        if (e->view.id != IRR_OPERATION_ID_NONE && e->terminal_committed &&
            e->view.id < oldest) {
            oldest = e->view.id;
            slot = i;
        }
    }
    return slot;
}

/** @brief Clear all entries and derived counters. */
static void reset_entries(irr_operation_store_t *store)
{
    memset(store->entries, 0, sizeof(store->entries));
    memset(store->fault_acks, 0, sizeof(store->fault_acks));
    store->fault_ack_count = 0u;
    memset(store->events, 0, sizeof(store->events));
    store->event_count = 0u;
    store->event_next = 0u;
    store->event_truncated = false;
    memset(store->fault_presence, 0, sizeof(store->fault_presence));
    store->fault_presence_count = 0u;
    memset(store->soil_calibrations, 0, sizeof(store->soil_calibrations));
    store->soil_calibration_count = 0u;
    store->active_count = 0u;
    store->next_id = 1u;
    store->recovery_latched = false;
}

/** @brief Classify whether a terminal result must latch recovery. */
static bool terminal_requires_recovery(const irr_operation_store_entry_t *entry,
                                      const irr_operation_result_t *result,
                                      bool recovered_terminal)
{
    /* Destination attribution alone may legitimately be unknown with a known
     * common-meter debit. Do not confuse it with unknown tank consumption. */
    return recovered_terminal || result->outcome == IRR_OP_OUTCOME_UNCERTAIN ||
        result->common_meter_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
        result->uncertain_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
        (entry->dispatch_intent && result->isolation_quality == IRR_ISOLATION_NONE);
}

/** @brief Encode one ADMIT payload. */
static uint32_t encode_admit(uint8_t *out, const irr_operation_admission_t *admission,
                             irr_operation_id_t id, irr_time_us accepted_us)
{
    if (out == NULL || admission == NULL) {
        return 0u;
    }
    const irr_operation_request_t *request = &admission->request;
    out[0] = (uint8_t)IRR_OPERATION_STORE_SCHEMA_VERSION;
    out[1] = (uint8_t)request->trigger;
    put_u64(out + 2, id);
    put_u64(out + 10, request->zone_id);
    put_u32(out + 18, request->expected_config_revision);
    put_u64(out + 22, request->requested_volume_ul);
    put_time(out + 30, request->window_start_us);
    put_time(out + 38, request->window_close_us);
    put_time(out + 46, request->expiry_us);
    put_time(out + 54, accepted_us);
    put_u32(out + 62, admission->binding.pc_serial);
    put_u32(out + 66, admission->binding.vc_serial);
    out[70] = admission->binding.physical_outlet;
    put_u64(out + 71, admission->reserved_ul);
    put_time(out + 79, request->civil_open_epoch_s);
    put_time(out + 87, request->civil_close_epoch_s);
    if (admission->budget_profile_id != 0u || irr_operation_client_key_valid(&request->client_key)) {
        out[0] = IRR_OPERATION_STORE_ADMIT_VERSION;
        memcpy(out + 95, request->client_key.bytes, 16u);
        out[111] = request->derived_window ? 1u : 0u;
        if (admission->budget_profile_id != 0u) {
            out[0] = IRR_OPERATION_STORE_BUDGET_ADMIT_VERSION;
            put_u64(out + 112, admission->budget_profile_id);
            out[120] = admission->accounting_class;
            return IRR_OP_STORE_BUDGET_ADMIT_SIZE;
        }
        return IRR_OP_STORE_KEYED_ADMIT_SIZE;
    }
    return IRR_OP_STORE_ADMIT_SIZE;
}

/** @brief Decode and validate an ADMIT payload (v1 or current). */
static bool decode_admit(const uint8_t *payload, uint8_t len,
                         irr_operation_admission_t *admission, bool *binding_known,
                         irr_operation_id_t *id, irr_time_us *accepted_us)
{
    if (payload == NULL || admission == NULL || binding_known == NULL ||
        id == NULL || accepted_us == NULL || len == 0u) {
        return false;
    }
    bool legacy = payload[0] == 1u && len == IRR_OP_STORE_V1_ADMIT_SIZE;
    bool keyed = payload[0] == IRR_OPERATION_STORE_ADMIT_VERSION &&
        len == IRR_OP_STORE_KEYED_ADMIT_SIZE;
    bool budgeted = payload[0] == IRR_OPERATION_STORE_BUDGET_ADMIT_VERSION &&
        len == IRR_OP_STORE_BUDGET_ADMIT_SIZE;
    if (!legacy && !keyed && !budgeted && (payload[0] != IRR_OPERATION_STORE_SCHEMA_VERSION ||
                    len != IRR_OP_STORE_ADMIT_SIZE)) return false;
    memset(admission, 0, sizeof(*admission));
    irr_operation_request_t *request = &admission->request;
    request->trigger = (irr_operation_trigger_t)payload[1];
    if (keyed || budgeted) {
        if ((payload[111] & ~1u) != 0u) return false;
        memcpy(request->client_key.bytes, payload + 95, 16u);
        request->derived_window = payload[111] != 0u;
        if (keyed && !irr_operation_client_key_valid(&request->client_key)) return false;
    }
    if (budgeted) {
        admission->budget_profile_id = get_u64(payload + 112);
        admission->accounting_class = payload[120];
        if (admission->budget_profile_id == 0u || admission->budget_profile_id == UINT64_MAX ||
            admission->accounting_class != 0u) return false;
    }
    *id = get_u64(payload + 2);
    request->zone_id = get_u64(payload + 10);
    request->expected_config_revision = get_u32(payload + 18);
    request->requested_volume_ul = get_u64(payload + 22);
    request->window_start_us = get_time(payload + 30);
    request->window_close_us = get_time(payload + 38);
    request->expiry_us = get_time(payload + 46);
    *accepted_us = get_time(payload + 54);
    *binding_known = !legacy;
    if (!legacy) {
        admission->binding.pc_serial = get_u32(payload + 62);
        admission->binding.vc_serial = get_u32(payload + 66);
        admission->binding.physical_outlet = payload[70];
        admission->reserved_ul = get_u64(payload + 71);
        request->civil_open_epoch_s = get_time(payload + 79);
        request->civil_close_epoch_s = get_time(payload + 87);
        if (!admission_valid(admission)) return false;
    }
    if (!irr_operation_id_valid(*id) || *id == UINT64_MAX) {
        return false;
    }
    if (!time_is_valid(*accepted_us)) {
        return false;
    }
    if (legacy) {
        /* Preserve evidence the v1 writer could emit: inclusive close, and its
         * older shape checks. Recovered work is never eligible for dispatch. */
        return irr_operation_trigger_valid(request->trigger) &&
            irr_zone_id_valid(request->zone_id) && request->requested_volume_ul != 0u &&
            request->expiry_us != IRR_TIME_NEVER && request->expiry_us > *accepted_us &&
            (request->window_close_us == IRR_TIME_NEVER || request->window_start_us == IRR_TIME_NEVER ||
             request->window_close_us >= request->window_start_us) &&
            (request->window_start_us == IRR_TIME_NEVER || *accepted_us >= request->window_start_us) &&
            (request->window_close_us == IRR_TIME_NEVER || *accepted_us <= request->window_close_us);
    }
    return irr_operation_request_valid(request) && request->expiry_us > *accepted_us &&
        inside_window(request, *accepted_us);
}

/** @brief Encode one DISPATCH_INTENT payload. */
static uint32_t encode_dispatch(uint8_t *out, irr_operation_id_t id,
                                irr_operation_phase_t phase, irr_time_us now_us)
{
    if (out == NULL) {
        return 0u;
    }
    out[0] = (uint8_t)IRR_OPERATION_STORE_SCHEMA_VERSION;
    put_u64(out + 1, id);
    out[9] = (uint8_t)phase;
    put_time(out + 10, now_us);
    return IRR_OP_STORE_DISPATCH_SIZE;
}

/** @brief Decode and validate a DISPATCH_INTENT payload. */
static bool decode_dispatch(const uint8_t *payload, uint8_t len,
                            irr_operation_id_t *id,
                            irr_operation_phase_t *phase, irr_time_us *now_us)
{
    if (payload == NULL || id == NULL || phase == NULL || now_us == NULL ||
        len != IRR_OP_STORE_DISPATCH_SIZE ||
        (payload[0] != 1u && payload[0] != IRR_OPERATION_STORE_SCHEMA_VERSION)) {
        return false;
    }
    *id = get_u64(payload + 1);
    *phase = (irr_operation_phase_t)payload[9];
    *now_us = get_time(payload + 10);
    return irr_operation_id_valid(*id) && dispatch_phase_valid(*phase) &&
           time_is_valid(*now_us);
}

/** @brief Encode one TERMINAL payload. */
static uint32_t encode_terminal(uint8_t *out,
                                const irr_operation_result_t *result,
                                bool recovered_terminal)
{
    if (out == NULL || result == NULL) {
        return 0u;
    }
    out[0] = (uint8_t)IRR_OPERATION_STORE_TERMINAL_VERSION;
    put_u64(out + 1, result->id);
    out[9] = (uint8_t)result->outcome;
    out[10] = (uint8_t)result->rejection;
    out[11] = result->isolation_quality;
    put_u64(out + 12, result->common_meter_ul);
    put_u64(out + 20, result->estimated_destination_ul);
    put_u64(out + 28, result->uncertain_ul);
    put_time(out + 36, result->finished_us);
    out[44] = recovered_terminal ? 1u : 0u;
    return IRR_OP_STORE_TERMINAL_SIZE;
}

/** @brief Decode and validate a TERMINAL payload (legacy or current). */
static bool decode_terminal(const uint8_t *payload, uint8_t len,
                            irr_operation_result_t *result, bool *recovered_terminal)
{
    if (payload == NULL || result == NULL || recovered_terminal == NULL || len == 0u) {
        return false;
    }
    bool legacy = len == IRR_OP_STORE_LEGACY_TERMINAL_SIZE &&
        (payload[0] == 1u || payload[0] == IRR_OPERATION_STORE_SCHEMA_VERSION);
    if (!legacy && (len != IRR_OP_STORE_TERMINAL_SIZE ||
        payload[0] != IRR_OPERATION_STORE_TERMINAL_VERSION || payload[44] > 1u)) return false;
    *recovered_terminal = !legacy && payload[44] != 0u;
    memset(result, 0, sizeof(*result));
    result->id = get_u64(payload + 1);
    result->outcome = (irr_operation_outcome_t)payload[9];
    result->rejection = (irr_operation_rejection_t)payload[10];
    result->isolation_quality = payload[11];
    result->common_meter_ul = get_u64(payload + 12);
    result->estimated_destination_ul = get_u64(payload + 20);
    result->uncertain_ul = get_u64(payload + 28);
    result->finished_us = get_time(payload + 36);
    result->meter_qualified = true; /* v5 writers persist already-normalized evidence */
    return irr_operation_id_valid(result->id) &&
           terminal_outcome_valid(result->outcome) &&
           irr_operation_rejection_valid(result->rejection) &&
           isolation_quality_valid(result->isolation_quality) &&
           time_is_valid(result->finished_us);
}

/** @brief Replay one ADMIT record into the entry table. */
static bool apply_admit(irr_operation_store_t *store, const uint8_t *payload,
                        uint8_t len, irr_operation_id_t *max_id)
{
    irr_operation_admission_t admission;
    bool binding_known = false;
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    irr_time_us accepted_us = IRR_TIME_NEVER;
    if (!decode_admit(payload, len, &admission, &binding_known, &id, &accepted_us)) {
        return false;
    }
    if (id <= *max_id) {
        return false;
    }
    if (admission.budget_profile_id != 0u) {
        if (store->budget == NULL ||
            !budget_reserve(store->budget, &store->budget->ledger, &admission, id, accepted_us))
            return false;
    } else if (store->budget != NULL) {
        store->budget->legacy_seen = true;
        if (store->budget->configured) return false; /* no downgrade after authority */
    }
    if (store->active_count >= IRR_OPERATION_STORE_ACTIVE_CAPACITY) {
        return false;
    }

    uint32_t slot = find_free_slot(store);
    if (slot == IRR_OPERATION_STORE_SLOTS) {
        slot = find_oldest_terminal_slot(store);
        if (slot == IRR_OPERATION_STORE_SLOTS) {
            return false;
        }
        memset(&store->entries[slot], 0, sizeof(store->entries[slot]));
    }

    irr_operation_store_entry_t *entry = &store->entries[slot];
    const irr_operation_request_t request = admission.request;
    entry->request = request;
    entry->binding = admission.binding;
    entry->binding_known = binding_known;
    entry->budget_profile_id = admission.budget_profile_id;
    entry->view.id = id;
    entry->view.client_key = request.client_key;
    entry->view.zone_id = request.zone_id;
    entry->view.trigger = request.trigger;
    entry->view.phase = IRR_OP_PHASE_QUEUED;
    entry->view.outcome = IRR_OP_OUTCOME_NONE;
    entry->view.rejection = IRR_OP_REJECT_NONE;
    entry->view.accepted_us = accepted_us;
    entry->view.started_us = IRR_TIME_NEVER;
    entry->view.finished_us = IRR_TIME_NEVER;
    entry->view.requested_ul = request.requested_volume_ul;
    entry->view.reserved_ul = admission.reserved_ul;
    entry->view.common_meter_ul = 0u;
    entry->view.estimated_destination_ul = 0u;
    entry->view.uncertain_ul = 0u;
    entry->view.isolation_quality = (uint8_t)IRR_ISOLATION_NONE;
    entry->view.queue_position = 0u;
    entry->view.effective_revision = request.expected_config_revision;
    entry->dispatch_intent_us = IRR_TIME_NEVER;
    entry->dispatch_intent = false;
    entry->terminal_committed = false;
    entry->recovery_required = false;
    entry->recovery = IRR_OPERATION_STORE_RECOVERY_NONE;

    store->active_count++;
    *max_id = id;
    return true;
}

/** @brief Replay one DISPATCH_INTENT record into the entry table. */
static bool apply_dispatch(irr_operation_store_t *store, const uint8_t *payload,
                           uint8_t len)
{
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    irr_operation_phase_t phase = IRR_OP_PHASE_VALIDATING;
    irr_time_us now_us = IRR_TIME_NEVER;
    if (!decode_dispatch(payload, len, &id, &phase, &now_us)) {
        return false;
    }
    irr_operation_store_entry_t *entry = find_entry(store, id);
    if (entry == NULL || entry->terminal_committed) {
        return false;
    }
    if (entry->dispatch_intent) {
        return entry->budget_profile_id == 0u;
    }
    if (payload[0] == 1u && entry->binding_known) return false;
    if (payload[0] != 1u && (now_us < entry->view.accepted_us ||
        now_us >= entry->request.expiry_us || !inside_window(&entry->request, now_us))) return false;
    if (entry->budget_profile_id != 0u && (store->budget == NULL ||
        irr_budget_advance(&store->budget->ledger, now_us) != IRR_BUDGET_OK ||
        irr_budget_dispatch(&store->budget->ledger, id) != IRR_BUDGET_OK)) return false;
    entry->dispatch_intent = true;
    entry->dispatch_intent_us = now_us;
    entry->view.phase = phase;
    return true;
}

/** @brief Replay one TERMINAL record into the entry table. */
static bool apply_terminal(irr_operation_store_t *store, const uint8_t *payload,
                           uint8_t len)
{
    irr_operation_result_t result;
    bool recovered_terminal = false;
    if (!decode_terminal(payload, len, &result, &recovered_terminal)) {
        return false;
    }
    irr_operation_store_entry_t *entry = find_entry(store, result.id);
    if (entry == NULL || entry->terminal_committed) {
        return false;
    }
    /* Revalidate the same barriers on recovery as on the live path. A terminal
     * that claims actuation without a durable dispatch intent is not credible;
     * neither is a successful outcome with a rejection reason. */
    if ((result.outcome == IRR_OP_OUTCOME_SUCCESS ||
         result.outcome == IRR_OP_OUTCOME_UNCERTAIN) &&
        !entry->dispatch_intent) {
        return false;
    }
    if (recovered_terminal && (!entry->dispatch_intent ||
        result.outcome == IRR_OP_OUTCOME_SUCCESS)) return false;
    if (result.outcome == IRR_OP_OUTCOME_SUCCESS &&
        result.rejection != IRR_OP_REJECT_NONE) {
        return false;
    }
    if (payload[0] != IRR_OPERATION_STORE_TERMINAL_VERSION && entry->dispatch_intent &&
        result.outcome != IRR_OP_OUTCOME_SUCCESS) {
        /* Older writers did not distinguish live cancellation from unclean
         * recovery. Preserve their facts, but do not invent recovery proof. */
        recovered_terminal = true;
    }
    if (entry->budget_profile_id != 0u) {
        if (payload[0] != IRR_OPERATION_STORE_TERMINAL_VERSION || store->budget == NULL ||
            irr_budget_advance(&store->budget->ledger, result.finished_us) != IRR_BUDGET_OK)
            return false;
        if (!entry->dispatch_intent) {
            if (result.outcome != IRR_OP_OUTCOME_CANCELLED ||
                result.common_meter_ul != 0u || result.uncertain_ul != 0u ||
                irr_budget_cancel(&store->budget->ledger, result.id) != IRR_BUDGET_OK) return false;
        } else {
            if (result.isolation_quality < IRR_ISOLATION_HYDRAULIC &&
                result.common_meter_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
                result.uncertain_ul != IRR_OPERATION_VOLUME_UNKNOWN) return false;
            if ((result.common_meter_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
                 result.uncertain_ul == IRR_OPERATION_VOLUME_UNKNOWN) &&
                result.outcome != IRR_OP_OUTCOME_UNCERTAIN) return false;
            if (irr_budget_settle(&store->budget->ledger, result.id, result.common_meter_ul,
                                  result.uncertain_ul) != IRR_BUDGET_OK) return false;
        }
    }
    entry->view.phase = IRR_OP_PHASE_TERMINAL;
    entry->recovery_required = terminal_requires_recovery(entry, &result, recovered_terminal);
    if (entry->recovery_required) store->recovery_latched = true;
    entry->view.outcome = result.outcome;
    entry->view.rejection = result.rejection;
    entry->view.common_meter_ul = result.common_meter_ul;
    entry->view.estimated_destination_ul = result.estimated_destination_ul;
    entry->view.uncertain_ul = result.uncertain_ul;
    entry->view.isolation_quality = result.isolation_quality;
    entry->view.finished_us = result.finished_us;
    entry->terminal_committed = true;
    entry->recovery = IRR_OPERATION_STORE_RECOVERY_NONE;
    if (store->active_count > 0u) {
        store->active_count--;
    }
    return true;
}

/** @brief Validate the exact canonical key shape shared by ACK and CLEAR. */
static bool fault_key_fields_valid(uint8_t source, uint32_t serial,
                                   const uint8_t *code, uint8_t code_len)
{
    if (code == NULL || code_len == 0u ||
        code_len > IRR_OPERATION_STORE_FAULT_CODE_MAX) return false;
    if (source == IRR_OPERATION_FAULT_SOURCE_WC) {
        if (serial != 0u) return false;
    } else if (source == IRR_OPERATION_FAULT_SOURCE_PC ||
               source == IRR_OPERATION_FAULT_SOURCE_VC) {
        if (serial == 0u) return false;
    } else {
        return false;
    }
    for (uint8_t i = 0u; i < code_len; ++i)
        if (code[i] < 0x21u || code[i] > 0x7Eu) return false;
    return true;
}

/** @brief Compare two acknowledgement keys exactly (all code bytes). */
bool irr_operation_store_fault_key_match(const irr_operation_fault_key_t *a,
    const irr_operation_fault_key_t *b)
{
    if (a == NULL || b == NULL) return false;
    return a->source == b->source && a->serial == b->serial &&
        a->code_len == b->code_len &&
        memcmp(a->code, b->code, a->code_len) == 0;
}

static int find_fault_ack_slot(const irr_operation_store_t *store,
                               const irr_operation_fault_key_t *key)
{
    for (uint32_t i = 0u; i < store->fault_ack_count; ++i) {
        irr_operation_fault_key_t stored;
        stored.source = store->fault_acks[i].source;
        stored.serial = store->fault_acks[i].serial;
        stored.code_len = store->fault_acks[i].code_len;
        memcpy(stored.code, store->fault_acks[i].code, stored.code_len);
        if (irr_operation_store_fault_key_match(&stored, key)) return (int)i;
    }
    return -1;
}

/** @brief Canonically encode one ACK (with time) or CLEAR (key only). */
static uint8_t encode_fault_record(uint8_t *p, uint8_t source, uint32_t serial,
    const uint8_t *code, uint8_t code_len, irr_time_us acked_us, bool clear)
{
    if (!fault_key_fields_valid(source, serial, code, code_len) ||
        (!clear && !time_is_valid(acked_us))) return 0u;
    p[0] = IRR_OPERATION_STORE_FAULT_ACK_VERSION;
    p[1] = source;
    put_u32(p + 2, serial);
    p[6] = code_len;
    memcpy(p + IRR_OP_STORE_FAULT_KEY_SIZE, code, code_len);
    uint32_t off = IRR_OP_STORE_FAULT_KEY_SIZE + code_len;
    if (!clear) {
        put_time(p + off, acked_us);
        off += IRR_OP_STORE_FAULT_ACK_EXTRA;
    }
    return (uint8_t)off;
}

/** @brief Strictly decode one ACK/CLEAR payload and its exact key shape. */
static bool decode_fault_record(const uint8_t *p, uint8_t len,
    irr_operation_fault_key_t *key, irr_time_us *acked_us, bool clear)
{
    if (p == NULL || key == NULL || len < IRR_OP_STORE_FAULT_KEY_SIZE + 1u ||
        p[0] != IRR_OPERATION_STORE_FAULT_ACK_VERSION) return false;
    uint8_t source = p[1];
    uint32_t serial = get_u32(p + 2);
    uint8_t code_len = p[6];
    uint32_t expected = IRR_OP_STORE_FAULT_KEY_SIZE + (uint32_t)code_len +
        (clear ? 0u : IRR_OP_STORE_FAULT_ACK_EXTRA);
    if (expected != len || !fault_key_fields_valid(source, serial, p + 7, code_len))
        return false;
    memset(key, 0, sizeof(*key));
    key->source = source;
    key->serial = serial;
    key->code_len = code_len;
    memcpy(key->code, p + IRR_OP_STORE_FAULT_KEY_SIZE, code_len);
    if (!clear) {
        irr_time_us t = get_time(p + IRR_OP_STORE_FAULT_KEY_SIZE + code_len);
        if (!time_is_valid(t)) return false;
        *acked_us = t;
    }
    return true;
}

/** @brief Replay one ACK (insert/replace) or CLEAR (remove) record. */
static bool apply_fault_record(irr_operation_store_t *store,
    const uint8_t *payload, uint8_t len, bool clear)
{
    irr_operation_fault_key_t key;
    irr_time_us acked_us = IRR_TIME_NEVER;
    if (!decode_fault_record(payload, len, &key, &acked_us, clear)) return false;
    int slot = find_fault_ack_slot(store, &key);
    if (clear) {
        if (slot < 0) return true; /* clearing an absent key is a no-op */
        for (uint32_t i = (uint32_t)slot; i + 1u < store->fault_ack_count; ++i)
            store->fault_acks[i] = store->fault_acks[i + 1u];
        store->fault_ack_count--;
        memset(&store->fault_acks[store->fault_ack_count], 0,
               sizeof(store->fault_acks[store->fault_ack_count]));
        return true;
    }
    if (slot >= 0) {
        /* Replacement keeps the stable insertion position. */
        store->fault_acks[slot].acked_us = acked_us;
        return true;
    }
    if (store->fault_ack_count >= IRR_OPERATION_STORE_FAULT_ACK_CAPACITY)
        return false;
    irr_operation_fault_ack_t *entry = &store->fault_acks[store->fault_ack_count++];
    memset(entry, 0, sizeof(*entry));
    entry->source = key.source;
    entry->serial = key.serial;
    entry->code_len = key.code_len;
    memcpy(entry->code, key.code, key.code_len);
    entry->acked_us = acked_us;
    return true;
}

/* ---- per-sensor soil calibration (WUI-13 first slice) ------------------- */

/** @brief Validate the complete numeric calibration contract. */
static bool calibration_values_valid(uint32_t sensor_serial, uint16_t dry,
    uint16_t wet, uint16_t gain, int32_t offset, irr_time_us captured_us)
{
    if (sensor_serial == 0u) return false;
    if (dry > IRR_OPERATION_CALIBRATION_PERMILLE_MAX ||
        wet > IRR_OPERATION_CALIBRATION_PERMILLE_MAX || dry >= wet)
        return false;
    if (gain < IRR_OPERATION_CALIBRATION_GAIN_MIN ||
        gain > IRR_OPERATION_CALIBRATION_GAIN_MAX) return false;
    if (offset < IRR_OPERATION_CALIBRATION_OFFSET_MIN ||
        offset > IRR_OPERATION_CALIBRATION_OFFSET_MAX) return false;
    return time_is_valid(captured_us);
}

/** @brief Find the current calibration slot by sensor serial, or -1. */
static int find_calibration_slot(const irr_operation_store_t *store,
                                 uint32_t sensor_serial)
{
    for (uint32_t i = 0u; i < store->soil_calibration_count; ++i)
        if (store->soil_calibrations[i].sensor_serial == sensor_serial)
            return (int)i;
    return -1;
}

/** @brief True when every measured calibration value is identical. */
static bool calibration_values_equal(const irr_operation_calibration_t *a,
                                     const irr_operation_calibration_t *b)
{
    return a->dry_permille == b->dry_permille &&
        a->wet_permille == b->wet_permille &&
        a->gain_permille == b->gain_permille &&
        a->offset_permille == b->offset_permille;
}

/** @brief Canonically encode one v1 calibration payload; 0 on invalid input. */
static uint8_t encode_calibration(uint8_t *p,
    const irr_operation_calibration_t *calibration)
{
    if (p == NULL || calibration == NULL ||
        calibration->revision == 0u ||
        calibration->source != IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR ||
        !calibration_values_valid(calibration->sensor_serial,
            calibration->dry_permille, calibration->wet_permille,
            calibration->gain_permille, calibration->offset_permille,
            calibration->captured_us))
        return 0u;
    p[0] = IRR_OPERATION_STORE_CALIBRATION_VERSION;
    put_u32(p + 1, calibration->sensor_serial);
    put_u16(p + 5, calibration->dry_permille);
    put_u16(p + 7, calibration->wet_permille);
    put_u16(p + 9, calibration->gain_permille);
    put_i32(p + 11, calibration->offset_permille);
    put_time(p + 15, calibration->captured_us);
    put_u32(p + 23, calibration->revision);
    p[27] = calibration->source;
    return (uint8_t)IRR_OPERATION_STORE_CALIBRATION_SIZE;
}

/** @brief Strictly decode one v1 calibration payload. */
static bool decode_calibration(const uint8_t *p, uint8_t len,
                               irr_operation_calibration_t *out)
{
    if (p == NULL || out == NULL ||
        len != IRR_OPERATION_STORE_CALIBRATION_SIZE ||
        p[0] != IRR_OPERATION_STORE_CALIBRATION_VERSION) return false;
    uint32_t sensor_serial = get_u32(p + 1);
    uint16_t dry = get_u16(p + 5);
    uint16_t wet = get_u16(p + 7);
    uint16_t gain = get_u16(p + 9);
    int32_t offset = get_i32(p + 11);
    irr_time_us captured_us = get_time(p + 15);
    uint32_t revision = get_u32(p + 23);
    uint8_t source = p[27];
    if (revision == 0u ||
        source != IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR ||
        !calibration_values_valid(sensor_serial, dry, wet, gain, offset,
                                  captured_us))
        return false;
    memset(out, 0, sizeof(*out));
    out->sensor_serial = sensor_serial;
    out->dry_permille = dry;
    out->wet_permille = wet;
    out->gain_permille = gain;
    out->offset_permille = offset;
    out->captured_us = captured_us;
    out->revision = revision;
    out->source = source;
    return true;
}

/** @brief Insert one calibration keeping the table serial-sorted. */
static void calibration_insert(irr_operation_store_t *store,
    const irr_operation_calibration_t *calibration)
{
    uint32_t pos = store->soil_calibration_count;
    for (uint32_t i = 0u; i < store->soil_calibration_count; ++i) {
        if (store->soil_calibrations[i].sensor_serial >
            calibration->sensor_serial) {
            pos = i;
            break;
        }
    }
    for (uint32_t i = store->soil_calibration_count; i > pos; --i)
        store->soil_calibrations[i] = store->soil_calibrations[i - 1u];
    store->soil_calibrations[pos] = *calibration;
    store->soil_calibration_count++;
}

/** @brief Replay one calibration record enforcing per-sensor monotonicity. */
static bool apply_calibration(irr_operation_store_t *store,
    const uint8_t *payload, uint8_t len)
{
    irr_operation_calibration_t calibration;
    if (!decode_calibration(payload, len, &calibration)) return false;
    int slot = find_calibration_slot(store, calibration.sensor_serial);
    if (slot >= 0) {
        const irr_operation_calibration_t *current =
            &store->soil_calibrations[slot];
        /* Noncanonical history: revisions must advance exactly and values
         * must actually change; an identical capture is never persisted. */
        if (current->revision == UINT32_MAX ||
            calibration.revision != current->revision + 1u ||
            calibration_values_equal(current, &calibration))
            return false;
        store->soil_calibrations[slot] = calibration;
        return true;
    }
    if (calibration.revision != 1u ||
        store->soil_calibration_count >=
            IRR_OPERATION_STORE_CALIBRATION_CAPACITY)
        return false;
    calibration_insert(store, &calibration);
    return true;
}

/** @brief Validate an upgrade-only canonical event type. */
static bool event_type_valid(uint8_t event_type)
{
    return event_type == IRR_OPERATION_EVENT_FAULT_RAISED ||
        event_type == IRR_OPERATION_EVENT_FAULT_CLEARED ||
        event_type == IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED ||
        event_type == IRR_OPERATION_EVENT_OPERATION_ADMITTED ||
        event_type == IRR_OPERATION_EVENT_OPERATION_STARTED ||
        event_type == IRR_OPERATION_EVENT_OPERATION_TERMINAL ||
        event_type == IRR_OPERATION_EVENT_CONFIG_COMMITTED ||
        event_type == IRR_OPERATION_EVENT_CONFIG_RESET;
}

/** @brief True for the owner-sourced operation/config lifecycle events. */
static bool event_type_is_owner(uint8_t event_type)
{
    return event_type == IRR_OPERATION_EVENT_OPERATION_ADMITTED ||
        event_type == IRR_OPERATION_EVENT_OPERATION_STARTED ||
        event_type == IRR_OPERATION_EVENT_OPERATION_TERMINAL ||
        event_type == IRR_OPERATION_EVENT_CONFIG_COMMITTED ||
        event_type == IRR_OPERATION_EVENT_CONFIG_RESET;
}

/** @brief Validate a typed canonical severity. */
static bool event_severity_valid(uint8_t severity)
{
    return severity <= IRR_OPERATION_EVENT_SEVERITY_CRITICAL;
}

/** @brief Validate exact event key fields with the tighter event code bound. */
static bool event_key_fields_valid(uint8_t source, uint32_t serial,
                                   const uint8_t *code, uint8_t code_len)
{
    if (code == NULL || code_len == 0u ||
        code_len > IRR_OPERATION_STORE_EVENT_CODE_MAX) return false;
    if (source == IRR_OPERATION_FAULT_SOURCE_WC ||
        source == IRR_OPERATION_FAULT_SOURCE_OWNER) {
        if (serial != 0u) return false;
    } else if (source == IRR_OPERATION_FAULT_SOURCE_PC ||
               source == IRR_OPERATION_FAULT_SOURCE_VC) {
        if (serial == 0u) return false;
    } else {
        return false;
    }
    for (uint8_t i = 0u; i < code_len; ++i)
        if (code[i] < 0x21u || code[i] > 0x7Eu) return false;
    return true;
}

/** @brief Couple event type to its canonical source/serial/link shape. */
static bool event_shape_valid(uint8_t event_type, uint8_t source,
                              uint32_t serial, uint64_t link)
{
    if (!event_type_valid(event_type)) return false;
    if (event_type_is_owner(event_type)) {
        return source == IRR_OPERATION_FAULT_SOURCE_OWNER && serial == 0u &&
            link != 0u;
    }
    /* Fault lifecycle events never carry a link and stay WC/PC/VC sourced. */
    return source != IRR_OPERATION_FAULT_SOURCE_OWNER && link == 0u;
}

/** @brief Find a presence slot by exact key. */
static int find_presence_slot(const irr_operation_store_t *store,
                              uint8_t source, uint32_t serial,
                              const uint8_t *code, uint8_t code_len)
{
    for (uint32_t i = 0u; i < store->fault_presence_count; ++i) {
        const irr_operation_fault_presence_t *p = &store->fault_presence[i];
        if (p->source == source && p->serial == serial &&
            p->code_len == code_len &&
            memcmp(p->code, code, code_len) == 0) return (int)i;
    }
    return -1;
}

/** @brief Insert one presence key; false when the bounded map is full. */
static bool presence_insert(irr_operation_store_t *store, uint8_t source,
                            uint32_t serial, const uint8_t *code,
                            uint8_t code_len)
{
    if (find_presence_slot(store, source, serial, code, code_len) >= 0)
        return true;
    if (store->fault_presence_count >= IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY)
        return false;
    irr_operation_fault_presence_t *p =
        &store->fault_presence[store->fault_presence_count++];
    memset(p, 0, sizeof(*p));
    p->source = source;
    p->serial = serial;
    p->code_len = code_len;
    memcpy(p->code, code, code_len);
    return true;
}

/** @brief Remove one presence slot preserving order. */
static void presence_remove(irr_operation_store_t *store, uint32_t slot)
{
    if (slot >= store->fault_presence_count) return;
    for (uint32_t i = slot; i + 1u < store->fault_presence_count; ++i)
        store->fault_presence[i] = store->fault_presence[i + 1u];
    store->fault_presence_count--;
    memset(&store->fault_presence[store->fault_presence_count], 0,
           sizeof(store->fault_presence[store->fault_presence_count]));
}

/** @brief Push one event into the circular ring, evicting the oldest. */
static void event_ring_push(irr_operation_store_t *store,
                            const irr_operation_store_event_t *event)
{
    if (store->event_count >= IRR_OPERATION_STORE_EVENT_CAPACITY)
        store->event_truncated = true;
    else
        store->event_count++;
    store->events[store->event_next] = *event;
    store->event_next =
        (store->event_next + 1u) % IRR_OPERATION_STORE_EVENT_CAPACITY;
}

/** @brief Canonically encode one v3 event payload; 0 on invalid input. */
static uint8_t encode_canonical_event(uint8_t *p, uint8_t event_type,
    uint8_t severity, uint8_t source, uint32_t serial, const uint8_t *code,
    uint8_t code_len, uint64_t link, uint64_t volume_ul, irr_time_us time_us)
{
    if (p == NULL || !event_shape_valid(event_type, source, serial, link) ||
        !event_severity_valid(severity) ||
        !event_key_fields_valid(source, serial, code, code_len) ||
        !time_is_valid(time_us)) return 0u;
    /* Only terminal operation events carry a measured volume. Zero is known. */
    if (event_type != IRR_OPERATION_EVENT_OPERATION_TERMINAL &&
        volume_ul != IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN) return 0u;
    p[0] = IRR_OPERATION_STORE_EVENT_VERSION;
    p[1] = event_type;
    p[2] = severity;
    p[3] = source;
    put_u32(p + 4, serial);
    p[8] = code_len;
    memcpy(p + IRR_OP_STORE_EVENT_KEY_SIZE, code, code_len);
    uint32_t off = IRR_OP_STORE_EVENT_KEY_SIZE + (uint32_t)code_len;
    put_time(p + off, time_us);
    off += 8u;
    put_u64(p + off, link);
    off += IRR_OPERATION_STORE_EVENT_LINK_SIZE;
    put_u64(p + off, volume_ul);
    off += IRR_OPERATION_STORE_EVENT_VOLUME_SIZE;
    return (uint8_t)off;
}

/** @brief Strictly decode one v1, v2 or v3 canonical event payload. */
static bool decode_canonical_event(const uint8_t *p, uint8_t len,
                                   irr_operation_store_event_t *event)
{
    if (p == NULL || event == NULL || len < IRR_OP_STORE_EVENT_KEY_SIZE + 1u)
        return false;
    uint8_t version = p[0];
    if (version < 1u || version > IRR_OPERATION_STORE_EVENT_VERSION)
        return false;
    uint8_t event_type = p[1];
    uint8_t severity = p[2];
    uint8_t source = p[3];
    uint32_t serial = get_u32(p + 4);
    uint8_t code_len = p[8];
    uint32_t expected = IRR_OP_STORE_EVENT_KEY_SIZE + (uint32_t)code_len + 8u;
    if (version >= 2u)
        expected += IRR_OPERATION_STORE_EVENT_LINK_SIZE;
    if (version >= 3u)
        expected += IRR_OPERATION_STORE_EVENT_VOLUME_SIZE;
    if (expected != len || !event_type_valid(event_type) ||
        !event_severity_valid(severity) ||
        !event_key_fields_valid(source, serial, p + IRR_OP_STORE_EVENT_KEY_SIZE,
                                code_len))
        return false;
    irr_time_us time_us = get_time(p + IRR_OP_STORE_EVENT_KEY_SIZE + code_len);
    if (!time_is_valid(time_us)) return false;
    uint32_t off = IRR_OP_STORE_EVENT_KEY_SIZE + (uint32_t)code_len + 8u;
    uint64_t link = 0u;
    if (version >= 2u) {
        link = get_u64(p + off);
        off += IRR_OPERATION_STORE_EVENT_LINK_SIZE;
    }
    uint64_t volume_ul = IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN;
    if (version >= 3u)
        volume_ul = get_u64(p + off);
    if (!event_shape_valid(event_type, source, serial, link)) return false;
    /* Canonical v3 requires unknown volumes on every non-terminal event. */
    if (event_type != IRR_OPERATION_EVENT_OPERATION_TERMINAL &&
        volume_ul != IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN) return false;
    memset(event, 0, sizeof(*event));
    event->event_type = event_type;
    event->severity = severity;
    event->source = source;
    event->serial = serial;
    event->code_len = code_len;
    memcpy(event->code, p + IRR_OP_STORE_EVENT_KEY_SIZE, code_len);
    event->time_us = time_us;
    event->link = link;
    event->volume_ul = volume_ul;
    event->volume_known =
        volume_ul != IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN;
    return true;
}

/** @brief Apply one event to the replay-derived presence map. */
static bool apply_event_presence(irr_operation_store_t *store,
                                 const irr_operation_store_event_t *event)
{
    if (event->event_type == IRR_OPERATION_EVENT_FAULT_RAISED)
        return presence_insert(store, event->source, event->serial,
                               event->code, event->code_len);
    if (event->event_type == IRR_OPERATION_EVENT_FAULT_CLEARED) {
        int slot = find_presence_slot(store, event->source, event->serial,
                                      event->code, event->code_len);
        if (slot >= 0) presence_remove(store, (uint32_t)slot);
    }
    /* Acknowledged events never change presence. */
    return true;
}

/** @brief Replay one canonical event record. */
static bool apply_event_record(irr_operation_store_t *store,
    const uint8_t *payload, uint8_t len, uint64_t sequence)
{
    irr_operation_store_event_t event;
    if (!decode_canonical_event(payload, len, &event)) return false;
    event.event_id = sequence;
    if (!apply_event_presence(store, &event)) return false;
    event_ring_push(store, &event);
    return true;
}

/** @brief Scan and strictly validate every journal record in order. */
static irr_operation_store_status_t scan_records(irr_operation_store_t *store,
    const irr_operation_client_key_t *key, irr_operation_id_t id,
    irr_operation_store_entry_t *found,
    bool apply_policy)
{
    uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD +
                IRR_JOURNAL_CRC_SIZE];
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD];
    uint32_t off = 0u;
    irr_operation_id_t max_id = IRR_OPERATION_ID_NONE;

    while (off < store->journal.head) {
        uint32_t remaining = store->journal.head - off;
        uint32_t want = remaining < (uint32_t)sizeof(buf)
                            ? remaining
                            : (uint32_t)sizeof(buf);
        if (irr_media_read(store->journal.media,
                           store->journal.base_off + off, buf, want) !=
            IRR_MEDIA_OK) {
            return IRR_OPERATION_STORE_ERR_STORAGE;
        }

        uint8_t kind = 0u;
        uint8_t payload_len = 0u;
        uint64_t sequence = 0u;
        uint32_t record_size = irr_journal_decode(buf, want, &sequence, &kind,
                                                  payload, &payload_len);
        if (record_size == 0u || record_size > remaining) {
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        }

        bool ok = false;
        if (store->budget != NULL && store->budget->batch_open &&
            kind != IRR_JOURNAL_KIND_OP_BUDGET) return IRR_OPERATION_STORE_ERR_CORRUPT;
        if (store->identity_required && !store->identity_seen &&
            kind != IRR_JOURNAL_KIND_OP_IDENTITY) return IRR_OPERATION_STORE_ERR_IDENTITY;
        if (store->run_state.closed && kind != IRR_JOURNAL_KIND_BOOT_RUN_GUARD &&
            kind != IRR_JOURNAL_KIND_MONOTONIC_RUN_REVOKE &&
            kind != IRR_JOURNAL_KIND_FAULT_ACK && kind != IRR_JOURNAL_KIND_FAULT_ACK_CLEAR &&
            kind != IRR_JOURNAL_KIND_CANONICAL_EVENT &&
            kind != IRR_JOURNAL_KIND_CALIBRATION)
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        if (store->run_state.rebind_pending && kind != IRR_JOURNAL_KIND_CONFIG_REBIND &&
            kind != IRR_JOURNAL_KIND_OP_POLICY && kind != IRR_JOURNAL_KIND_MONOTONIC_RUN_REVOKE &&
            kind != IRR_JOURNAL_KIND_FAULT_ACK && kind != IRR_JOURNAL_KIND_FAULT_ACK_CLEAR &&
            kind != IRR_JOURNAL_KIND_CANONICAL_EVENT &&
            kind != IRR_JOURNAL_KIND_CALIBRATION &&
            !(kind == IRR_JOURNAL_KIND_OP_BUDGET && payload_len == 18u && payload[1] == BUDGET_REBASE))
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        switch (kind) {
        case IRR_JOURNAL_KIND_OP_IDENTITY: {
            if (off != 0u || store->identity_seen || payload_len != IRR_OP_STORE_IDENTITY_SIZE ||
                payload[0] != 1u) return IRR_OPERATION_STORE_ERR_CORRUPT;
            irr_operation_store_identity_t identity;
            memcpy(identity.bytes, payload + 1, sizeof(identity.bytes));
            if (!irr_operation_store_identity_valid(&identity)) return IRR_OPERATION_STORE_ERR_CORRUPT;
            if (store->identity_required && memcmp(identity.bytes, store->expected_identity.bytes,
                                                   sizeof(identity.bytes)) != 0)
                return IRR_OPERATION_STORE_ERR_IDENTITY;
            store->identity_seen = true;
            ok = true;
            break;
        }
        case IRR_JOURNAL_KIND_OP_ADMIT:
            store->bootstrap_only = false;
            ok = apply_admit(store, payload, payload_len, &max_id);
            break;
        case IRR_JOURNAL_KIND_BOOT_RUN_GUARD:
            if (payload_len != 0u && payload[0] == 2u) {
                ok = apply_open(store, payload, payload_len, true);
                break;
            }
            if (!store->identity_seen || store->run_guard_id != 0u || store->run_state.revoked ||
                !store->bootstrap_only ||
                (store->budget != NULL && store->budget->configured &&
                 (!store->budget->inventory_seen || !store->budget->ledger.tank_known ||
                  store->budget->ledger.uncertain)) ||
                payload_len != IRR_OP_STORE_RUN_GUARD_SIZE || payload[0] != 1u ||
                get_u64(payload + 1) != sequence || !time_is_valid(get_time(payload + 9)))
                return IRR_OPERATION_STORE_ERR_CORRUPT;
            store->run_guard_id = sequence;
            store->run_state.guard_version = 1u;
            store->run_state.opened_us = get_time(payload + 9);
            store->run_state.run_token_highwater = sequence;
            ok = true;
            break;
        case IRR_JOURNAL_KIND_CLEAN_CLOSE:
            ok = apply_close(store, payload, payload_len, max_id, true, false);
            break;
        case IRR_JOURNAL_KIND_RUN_RECOVER:
            ok = apply_close(store, payload, payload_len, max_id, true, true);
            break;
        case IRR_JOURNAL_KIND_CONFIG_REBIND:
            ok = apply_rebind(store, payload, payload_len, max_id, true);
            break;
        case IRR_JOURNAL_KIND_MONOTONIC_RUN_REVOKE:
            ok = payload_len == IRR_OP_STORE_REVOKE_SIZE && payload[0] == 1u &&
                store->identity_seen && get_u64(payload + 1) == store->run_guard_id &&
                time_is_valid(get_time(payload + 9));
            if (ok) store->run_state.revoked = true;
            break;
        case IRR_JOURNAL_KIND_OP_DISPATCH_INTENT:
            ok = apply_dispatch(store, payload, payload_len);
            break;
        case IRR_JOURNAL_KIND_OP_TERMINAL:
            ok = apply_terminal(store, payload, payload_len);
            break;
        case IRR_JOURNAL_KIND_OP_POLICY:
            ok = payload_len != 0u && store->policy_callback != NULL &&
                store->policy_callback(store->policy_ctx, payload, payload_len, false);
            if (store->run_guard_required && store->run_guard_id == 0u) ok = ok && store->bootstrap_only &&
                store->identity_seen && pristine_policy(payload, payload_len);
            else store->bootstrap_only = false;
            if (ok && apply_policy)
                ok = store->policy_callback(store->policy_ctx, payload, payload_len, true);
            break;
        case IRR_JOURNAL_KIND_OP_BUDGET:
            ok = apply_budget_record(store, payload, payload_len);
            break;
        case IRR_JOURNAL_KIND_FAULT_ACK:
            ok = apply_fault_record(store, payload, payload_len, false);
            break;
        case IRR_JOURNAL_KIND_FAULT_ACK_CLEAR:
            ok = apply_fault_record(store, payload, payload_len, true);
            break;
        case IRR_JOURNAL_KIND_CANONICAL_EVENT:
            ok = apply_event_record(store, payload, payload_len, sequence);
            break;
        case IRR_JOURNAL_KIND_CALIBRATION:
            ok = apply_calibration(store, payload, payload_len);
            break;
        default:
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        }
        if (!ok) {
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        }
        if (key != NULL || id != IRR_OPERATION_ID_NONE) {
            for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; ++i) {
                const irr_operation_store_entry_t *entry = &store->entries[i];
                if (entry->view.id != IRR_OPERATION_ID_NONE &&
                    ((key != NULL && memcmp(entry->request.client_key.bytes, key->bytes, 16u) == 0) ||
                     (key == NULL && entry->view.id == id))) {
                    if (found->view.id != IRR_OPERATION_ID_NONE &&
                        found->view.id != entry->view.id) return IRR_OPERATION_STORE_ERR_CORRUPT;
                    *found = *entry;
                }
            }
        }
        off += record_size;
    }

    if (off != store->journal.head) {
        return IRR_OPERATION_STORE_ERR_CORRUPT;
    }
    if (store->budget != NULL && store->budget->batch_open) return IRR_OPERATION_STORE_ERR_CORRUPT;
    if (store->identity_required && !store->identity_seen) return IRR_OPERATION_STORE_ERR_IDENTITY;
    if (max_id >= UINT64_MAX - 1u) {
        store->next_id = UINT64_MAX;
    } else {
        store->next_id = max_id + 1u;
    }
    return IRR_OPERATION_STORE_OK;
}

/** @brief Reflect an append failure into the store status. */
static irr_operation_store_status_t append_failure(
    irr_operation_store_t *store)
{
    if (store->journal.status == IRR_JOURNAL_ERR_FULL) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }
    store->ready = false;
    store->status = IRR_OPERATION_STORE_ERR_STORAGE;
    return store->status;
}

static irr_operation_store_status_t append_budget(irr_operation_store_t *store,
    const uint8_t *payload, uint8_t len)
{
    if (store->run_state.closed) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
        return store->status;
    }
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_OP_BUDGET, payload, len) == 0u) {
        irr_operation_store_status_t status = append_failure(store);
        store->ready = false;
        return status;
    }
    return IRR_OPERATION_STORE_OK;
}

bool irr_operation_store_budget_snapshot(const irr_operation_store_t *store, irr_budget_t *out)
{
    if (store == NULL || out == NULL || !store->ready || store->budget == NULL ||
        !store->budget->configured || store->budget->legacy_seen) return false;
    *out = store->budget->ledger;
    return true;
}

bool irr_operation_store_budget_profile(const irr_operation_store_t *store,
    irr_operation_budget_profile_t *out)
{
    if (store == NULL || out == NULL || !store->ready || store->budget == NULL ||
        !store->budget->configured || store->budget->legacy_seen) return false;
    *out = store->budget->profile;
    return true;
}

irr_operation_store_status_t irr_operation_store_configure_budget(
    irr_operation_store_t *store, const irr_operation_budget_profile_t *profile,
    bool explicit_provision)
{
    if (store == NULL || !irr_operation_budget_profile_valid(profile))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (store->budget == NULL) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (store->budget->configured)
        return profiles_equal(&store->budget->profile, profile) ? IRR_OPERATION_STORE_OK :
                                                               IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (!explicit_provision || !store->identity_required || !store->identity_seen ||
        !store->bootstrap_only || store->journal.count != 1u || store->run_guard_id != 0u ||
        store->budget->legacy_seen) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    /* Refuse a knowingly incomplete batch before emitting its first record. */
    uint32_t bytes = (27u + 11u + 2u * (IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE)) +
        profile->count * (35u + IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE);
    if (bytes > store->journal.region_size - store->journal.head) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }
    uint8_t p[35] = {1u, BUDGET_CONFIG_TANK};
    put_u64(p + 2, profile->id);
    put_u64(p + 10, profile->capacity_ul);
    put_u64(p + 18, profile->reserve_ul);
    p[26] = profile->count;
    irr_operation_store_status_t status = append_budget(store, p, 27u);
    if (status != IRR_OPERATION_STORE_OK) return status;
    for (unsigned i = 0; i < profile->count; ++i) {
        p[1] = BUDGET_CONFIG_ZONE;
        p[10] = (uint8_t)i;
        put_u64(p + 11, profile->zones[i].zone_id);
        put_u64(p + 19, profile->zones[i].rolling_cap_ul);
        put_time(p + 27, profile->zones[i].minimum_interval_us);
        status = append_budget(store, p, 35u);
        if (status != IRR_OPERATION_STORE_OK) return status;
    }
    p[1] = BUDGET_CONFIG_COMMIT;
    p[10] = profile->count;
    status = append_budget(store, p, 11u);
    if (status != IRR_OPERATION_STORE_OK) return status;
    store->budget->profile = *profile;
    (void)irr_budget_init(&store->budget->ledger, profile->capacity_ul, profile->reserve_ul);
    store->budget->configured = true;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_reconcile_tank(
    irr_operation_store_t *store, uint64_t water_ul, irr_time_us now_us, bool explicit_provision)
{
    if (store == NULL || !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    irr_operation_budget_projection_t *b = store->budget;
    if (b == NULL || !b->configured || b->legacy_seen) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (b->rebase_required) return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
    if (!explicit_provision || !store->identity_required || !store->identity_seen ||
        !store->bootstrap_only || store->run_guard_id != 0u || b->inventory_seen)
        return IRR_OPERATION_STORE_ERR_STATE;
    irr_budget_t *candidate = &store->budget_workspace->candidate;
    *candidate = b->ledger;
    irr_budget_status_t prepared = irr_budget_advance(candidate, now_us);
    if (prepared == IRR_BUDGET_OK) prepared = irr_budget_reconcile_tank(candidate, water_ul);
    if (prepared != IRR_BUDGET_OK) return budget_status(prepared);
    uint8_t p[26] = {1u, BUDGET_INVENTORY};
    put_u64(p + 2, b->profile.id);
    put_u64(p + 10, water_ul);
    put_time(p + 18, now_us);
    irr_operation_store_status_t status = append_budget(store, p, sizeof(p));
    if (status != IRR_OPERATION_STORE_OK) return status;
    b->ledger = *candidate;
    b->inventory_seen = true;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_rebase_budget(
    irr_operation_store_t *store, irr_time_us now_us)
{
    if (store == NULL || !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    irr_operation_budget_projection_t *b = store->budget;
    if (b == NULL || !b->configured || b->legacy_seen) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (!b->rebase_required) return IRR_OPERATION_STORE_OK;
    uint8_t p[18] = {1u, BUDGET_REBASE};
    put_u64(p + 2, b->profile.id);
    put_time(p + 10, now_us);
    irr_operation_store_status_t status = append_budget(store, p, sizeof(p));
    if (status != IRR_OPERATION_STORE_OK) return status;
    (void)irr_budget_rebase(&b->ledger, now_us);
    b->rebase_required = false;
    return IRR_OPERATION_STORE_OK;
}

static irr_operation_store_status_t prepare_budget(irr_operation_store_t *store,
    const irr_operation_admission_t *a, irr_time_us now)
{
    irr_operation_budget_projection_t *b = store->budget;
    if (b == NULL || !b->configured || b->legacy_seen) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (b->rebase_required) return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
    if (a->accounting_class != 0u || (a->budget_profile_id != 0u &&
        a->budget_profile_id != b->profile.id)) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    const irr_operation_budget_zone_t *z = budget_zone(&b->profile, a->request.zone_id);
    if (z == NULL) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (store->next_id == 0u || store->next_id == UINT64_MAX) return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    irr_budget_t *candidate = &store->budget_workspace->candidate;
    *candidate = b->ledger;
    irr_budget_status_t status = irr_budget_advance(candidate, now);
    if (status == IRR_BUDGET_OK)
        status = irr_budget_reserve(candidate, store->next_id, a->request.zone_id,
            a->request.requested_volume_ul, z->rolling_cap_ul, z->minimum_interval_us);
    return budget_status(status);
}

irr_operation_store_status_t irr_operation_store_check_budget(
    irr_operation_store_t *store, const irr_operation_admission_t *a, irr_time_us now)
{
    if (store == NULL || a == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (irr_operation_client_key_valid(&a->request.client_key)) {
        irr_operation_store_entry_t original;
        irr_operation_store_status_t status = irr_operation_store_lookup_key(store, &a->request, &original);
        if (status == IRR_OPERATION_STORE_OK) return IRR_OPERATION_STORE_DUPLICATE;
        if (status != IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED) return status;
    }
    if (!admission_valid(a) || !time_is_valid(now)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (irr_operation_store_control_suspended(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (irr_operation_store_recovery_required(store)) return IRR_OPERATION_STORE_ERR_STATE;
    if (a->request.expiry_us <= now) return IRR_OPERATION_STORE_ERR_EXPIRED;
    if (!inside_window(&a->request, now)) return IRR_OPERATION_STORE_ERR_WINDOW;
    if (store->active_count >= IRR_OPERATION_STORE_ACTIVE_CAPACITY)
        return IRR_OPERATION_STORE_ERR_FULL;
    if (!store->budget_required && (store->budget == NULL || !store->budget->configured))
        return IRR_OPERATION_STORE_OK;
    return prepare_budget(store, a, now);
}

/** @brief Map a journal status to the operation-store status space. */
static irr_operation_store_status_t map_journal_status(
    irr_journal_status_t status)
{
    switch (status) {
    case IRR_JOURNAL_ERR_ARGUMENT:
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    case IRR_JOURNAL_ERR_CORRUPT:
    case IRR_JOURNAL_ERR_SEQUENCE:
        return IRR_OPERATION_STORE_ERR_CORRUPT;
    case IRR_JOURNAL_ERR_MEDIA:
    case IRR_JOURNAL_ERR_NOT_RECOVERED:
    case IRR_JOURNAL_ERR_FULL:
    case IRR_JOURNAL_OK:
    default:
        return IRR_OPERATION_STORE_ERR_STORAGE;
    }
}

/** @brief Bind an operation store to a journal region. */
void irr_operation_store_init(irr_operation_store_t *store, irr_media_t *media,
                              uint32_t base_off, uint32_t region_size)
{
    if (store == NULL) {
        return;
    }
    irr_journal_init(&store->journal, media, base_off, region_size);
    reset_entries(store);
    store->identity_required = false;
    store->identity_seen = false;
    store->run_guard_required = false;
    store->run_guard_owned = false;
    store->run_guard_revoked = false;
    store->run_guard_id = 0u;
    memset(&store->run_state, 0, sizeof(store->run_state));
    memset(&store->expected_identity, 0, sizeof(store->expected_identity));
    store->ready = false;
    store->status = IRR_OPERATION_STORE_ERR_NOT_RECOVERED;
    store->policy_callback = NULL;
    store->policy_ctx = NULL;
    store->budget_required = false;
    store->bootstrap_only = true;
    store->budget_workspace = NULL;
    store->budget = NULL;
}

bool irr_operation_store_set_budget_workspace(irr_operation_store_t *store,
    irr_operation_budget_t *workspace)
{
    if (store == NULL || workspace == NULL || store->journal.ready || store->ready) return false;
    memset(workspace, 0, sizeof(*workspace));
    store->budget_workspace = workspace;
    store->budget = &workspace->live;
    return true;
}

bool irr_operation_store_require_budget(irr_operation_store_t *store, bool required)
{
    if (store == NULL || store->journal.ready || store->ready) return false;
    store->budget_required = required;
    return true;
}

bool irr_operation_store_set_policy_callback(irr_operation_store_t *store,
    irr_operation_store_policy_fn callback, void *ctx)
{
    if (store == NULL || store->journal.ready || store->ready || callback == NULL) return false;
    store->policy_callback = callback;
    store->policy_ctx = ctx;
    return true;
}

/** @brief Require a provisioned identity before recovery. */
bool irr_operation_store_require_identity(irr_operation_store_t *store,
    const irr_operation_store_identity_t *expected)
{
    if (store == NULL) return false;
    store->ready = false;
    store->identity_required = true;
    store->identity_seen = false;
    if (store->journal.ready || !irr_operation_store_identity_valid(expected)) {
        memset(&store->expected_identity, 0, sizeof(store->expected_identity));
        store->status = IRR_OPERATION_STORE_ERR_IDENTITY;
        return false;
    }
    store->expected_identity = *expected;
    return true;
}

/** @brief Provision an identity into a blank journal region. */
irr_operation_store_status_t irr_operation_store_provision_empty(
    irr_media_t *media, uint32_t base_off, uint32_t region_size,
    const irr_operation_store_identity_t *identity)
{
    if (media == NULL || !irr_operation_store_identity_valid(identity) || region_size == 0u ||
        base_off >= media->size || region_size > media->size - base_off)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    irr_journal_t journal;
    irr_journal_init(&journal, media, base_off, region_size);
    (void)irr_journal_recover(&journal);
    if (!journal.ready) return map_journal_status(journal.status);
    if (journal.head != 0u || journal.count != 0u) return IRR_OPERATION_STORE_ERR_STATE;
    uint8_t payload[IRR_OP_STORE_IDENTITY_SIZE];
    payload[0] = 1u;
    memcpy(payload + 1, identity->bytes, sizeof(identity->bytes));
    if (irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_IDENTITY, payload, sizeof(payload)) == 0u)
        return journal.status == IRR_JOURNAL_ERR_FULL ? IRR_OPERATION_STORE_ERR_FULL :
                                                       map_journal_status(journal.status);
    return IRR_OPERATION_STORE_OK;
}

/** @brief Require the boot-run guard before recovery. */
bool irr_operation_store_require_run_guard(irr_operation_store_t *store)
{
    if (store == NULL) return false;
    store->ready = false;
    store->run_guard_required = true;
    store->run_guard_owned = false;
    if (store->journal.ready) {
        store->status = IRR_OPERATION_STORE_ERR_SUSPENDED;
        return false;
    }
    return true;
}

/** @brief Test whether control ownership is suspended. */
bool irr_operation_store_control_suspended(const irr_operation_store_t *store)
{
    return store == NULL || !store->ready ||
        store->run_state.closed || store->run_state.revoked || store->run_state.rebind_pending ||
        (store->run_guard_required && (!store->run_guard_owned || store->run_guard_revoked));
}

/** @brief Immediately revoke the current owner claim in RAM. */
void irr_operation_store_suspend_run(irr_operation_store_t *store)
{
    if (store != NULL && store->run_guard_required) {
        store->run_guard_owned = false;
        store->run_guard_revoked = true;
    }
}

bool irr_operation_store_run_state(const irr_operation_store_t *store,
    irr_operation_store_run_state_t *out)
{
    if (store == NULL || out == NULL || !store->ready) return false;
    *out = store->run_state;
    out->operation_id_highwater = store->next_id - 1u;
    out->owned = store->run_guard_owned && !store->run_guard_revoked &&
        !out->revoked && !out->closed && !out->rebind_pending;
    out->revoked |= store->run_guard_revoked;
    return true;
}

/* A failed state transition never retains an optimistic owner claim. */
static irr_operation_store_status_t append_run(irr_operation_store_t *store,
    uint8_t kind, const uint8_t *p, uint8_t len)
{
    irr_operation_store_status_t status;
    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX)
        status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
    else if (irr_journal_append(&store->journal, kind, p, len) != 0u)
        return IRR_OPERATION_STORE_OK;
    else status = append_failure(store);
    store->run_guard_owned = false;
    store->run_guard_revoked = true;
    store->ready = false;
    store->status = status;
    return status;
}

irr_operation_store_status_t irr_operation_store_prepare_rebind(irr_operation_store_t *s,
    uint64_t revision, const uint8_t digest[32])
{
    if (s == NULL || digest == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (irr_operation_store_control_suspended(s)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    uint8_t p[97] = {1u};
    put_u64(p + 1, s->run_guard_id);
    put_u64(p + 9, s->next_id - 1u);
    put_u64(p + 17, s->run_state.config_revision);
    memcpy(p + 25, s->run_state.bound_config_digest, 32);
    put_u64(p + 57, revision);
    memcpy(p + 65, digest, 32);
    if (!apply_rebind(s, p, sizeof(p), s->next_id - 1u, false)) return IRR_OPERATION_STORE_ERR_STATE;
    irr_operation_store_status_t status = append_run(s, IRR_JOURNAL_KIND_CONFIG_REBIND, p, sizeof(p));
    if (status == IRR_OPERATION_STORE_OK) (void)apply_rebind(s, p, sizeof(p), s->next_id - 1u, true);
    return status;
}

irr_operation_store_status_t irr_operation_store_resolve_rebind(irr_operation_store_t *s,
    uint64_t revision, const uint8_t digest[32])
{
    if (s == NULL || digest == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!s->ready) return s->status;
    const irr_operation_store_run_state_t *r = &s->run_state;
    bool next = revision == r->rebind_revision && memcmp(digest, r->rebind_digest, 32) == 0;
    if (!next && !(revision == r->config_revision && memcmp(digest, r->bound_config_digest, 32) == 0))
        return IRR_OPERATION_STORE_ERR_STATE;
    uint8_t p[10] = {2u, next ? 1u : 0u};
    put_u64(p + 2, s->run_guard_id);
    if (!apply_rebind(s, p, sizeof(p), s->next_id - 1u, false)) return IRR_OPERATION_STORE_ERR_STATE;
    irr_operation_store_status_t status = append_run(s, IRR_JOURNAL_KIND_CONFIG_REBIND, p, sizeof(p));
    if (status == IRR_OPERATION_STORE_OK) (void)apply_rebind(s, p, sizeof(p), s->next_id - 1u, true);
    return status;
}

irr_operation_store_status_t irr_operation_store_suspend_run_durable(
    irr_operation_store_t *store, irr_time_us now_us)
{
    if (store == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    irr_operation_store_suspend_run(store);
    if (!time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->identity_seen) return IRR_OPERATION_STORE_ERR_IDENTITY;
    if (store->run_state.revoked) return IRR_OPERATION_STORE_OK;
    uint8_t p[IRR_OP_STORE_REVOKE_SIZE] = {1u};
    put_u64(p + 1, store->run_guard_id);
    put_time(p + 9, now_us);
    irr_operation_store_status_t status = append_run(store,
        IRR_JOURNAL_KIND_MONOTONIC_RUN_REVOKE, p, sizeof(p));
    if (status == IRR_OPERATION_STORE_OK) store->run_state.revoked = true;
    return status;
}

irr_operation_store_status_t irr_operation_store_close_run(
    irr_operation_store_t *store, const irr_operation_store_close_t *evidence)
{
    if (store == NULL || evidence == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->run_guard_required || !store->run_guard_owned || store->run_guard_revoked ||
        store->run_state.revoked || store->run_state.closed)
        return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (store->budget != NULL && store->budget->rebase_required)
        return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
    uint8_t p[IRR_OP_STORE_CLOSE_SIZE];
    encode_close(p, evidence);
    if (!apply_close(store, p, sizeof(p), store->next_id - 1u, false, false))
        return IRR_OPERATION_STORE_ERR_STATE;
    irr_operation_store_status_t status = append_run(store, IRR_JOURNAL_KIND_CLEAN_CLOSE,
        p, sizeof(p));
    if (status != IRR_OPERATION_STORE_OK) return status;
    (void)apply_close(store, p, sizeof(p), store->next_id - 1u, true, false);
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_recover_run(
    irr_operation_store_t *store, const irr_operation_store_close_t *evidence)
{
    if (store == NULL || evidence == NULL || evidence->desired_enable_on_restart)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->identity_required || !store->run_guard_required || store->run_guard_owned ||
        store->run_guard_revoked || store->run_state.revoked || !store->budget_required)
        return IRR_OPERATION_STORE_ERR_SUSPENDED;
    uint8_t p[IRR_OP_STORE_CLOSE_SIZE];
    encode_close(p, evidence);
    p[0] = IRR_OPERATION_STORE_RECOVER_VERSION;
    p[3] = 2u; /* Exact previous guard schema, not a legacy adoption. */
    if (store->run_state.closed) {
        uint8_t previous[IRR_OP_STORE_CLOSE_SIZE];
        encode_close(previous, &store->run_state.close);
        previous[0] = IRR_OPERATION_STORE_RECOVER_VERSION;
        previous[3] = 2u;
        return store->run_state.recovered && memcmp(p, previous, sizeof(p)) == 0 ?
            IRR_OPERATION_STORE_OK : IRR_OPERATION_STORE_ERR_STATE;
    }
    if (!apply_close(store, p, sizeof(p), store->next_id - 1u, false, true))
        return IRR_OPERATION_STORE_ERR_STATE;
    irr_operation_store_status_t status = append_run(store, IRR_JOURNAL_KIND_RUN_RECOVER, p, sizeof(p));
    if (status != IRR_OPERATION_STORE_OK) return status;
    (void)apply_close(store, p, sizeof(p), store->next_id - 1u, true, true);
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_open_next_run(
    irr_operation_store_t *store, const irr_operation_store_open_t *request,
    uint64_t *out_run_id)
{
    if (store == NULL || request == NULL || !time_is_valid(request->now_us) ||
        !request->explicit_enable_intent) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->identity_required || !store->run_guard_required || store->run_guard_revoked)
        return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (store->run_state.run_token_highwater >= UINT64_MAX - 1u ||
        store->next_id == 0u || store->next_id == UINT64_MAX)
        return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    uint8_t p[IRR_OP_STORE_OPEN_SIZE] = {2u, 1u};
    p[2] = (uint8_t)(store->run_guard_id == 0u ? 0u : 1u);
    put_u64(p + 4, store->run_state.run_token_highwater + 1u);
    put_u64(p + 12, store->run_state.previous_closed_token);
    put_time(p + 20, request->now_us);
    put_u64(p + 28, request->config_revision);
    put_u64(p + 36, request->budget_profile_id);
    memcpy(p + 44, request->config_digest, 32u);
    if (!apply_open(store, p, sizeof(p), false)) return IRR_OPERATION_STORE_ERR_STATE;
    bool rebase = store->budget != NULL && store->budget->configured;
    if (rebase) {
        store->budget_workspace->candidate = store->budget->ledger;
        if (irr_budget_rebase(&store->budget_workspace->candidate, request->now_us) != IRR_BUDGET_OK)
            return IRR_OPERATION_STORE_ERR_STATE;
    }
    irr_operation_store_status_t status = append_run(store, IRR_JOURNAL_KIND_BOOT_RUN_GUARD,
        p, sizeof(p));
    if (status != IRR_OPERATION_STORE_OK) return status;
    (void)apply_open(store, p, sizeof(p), true);
    if (rebase) store->budget->ledger = store->budget_workspace->candidate;
    store->run_guard_owned = true;
    if (out_run_id != NULL) *out_run_id = store->run_guard_id;
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Make an explicit first-run claim on an identity-only journal. */
irr_operation_store_status_t irr_operation_store_open_run_guard(
    irr_operation_store_t *store, irr_time_us now_us, uint64_t *out_run_id)
{
    if (store == NULL || !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->run_guard_required || !store->identity_required || !store->identity_seen ||
        store->run_guard_id != 0u || store->run_guard_revoked || store->run_state.revoked ||
        !store->bootstrap_only ||
        irr_operation_store_recovery_required(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if ((store->budget_required || (store->budget != NULL && store->budget->configured)) &&
        (store->budget == NULL || !store->budget->configured ||
        !store->budget->inventory_seen || store->budget->legacy_seen || store->budget->rebase_required ||
        !store->budget->ledger.tank_known || store->budget->ledger.uncertain))
        return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    uint64_t run_id = store->journal.next_seq;
    if (run_id == 0u || run_id == UINT64_MAX) return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    uint8_t payload[IRR_OP_STORE_RUN_GUARD_SIZE];
    payload[0] = 1u;
    put_u64(payload + 1, run_id);
    put_time(payload + 9, now_us);
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_BOOT_RUN_GUARD,
                            payload, sizeof(payload)) == 0u) return append_failure(store);
    store->run_guard_id = run_id;
    store->run_state.guard_version = 1u;
    store->run_state.opened_us = now_us;
    store->run_state.run_token_highwater = run_id;
    store->run_guard_owned = true;
    if (out_run_id != NULL) *out_run_id = run_id;
    store->status = IRR_OPERATION_STORE_OK;
    return store->status;
}

/** @brief Recover the journal and classify recovered active work. */
uint32_t irr_operation_store_recover(irr_operation_store_t *store)
{
    if (store == NULL) {
        return 0u;
    }
    reset_entries(store);
    store->ready = false;
    store->status = IRR_OPERATION_STORE_ERR_NOT_RECOVERED;
    store->identity_seen = false;
    store->run_guard_owned = false;
    store->run_guard_id = 0u;
    memset(&store->run_state, 0, sizeof(store->run_state));
    store->bootstrap_only = true;
    if (store->budget != NULL) memset(store->budget, 0, sizeof(*store->budget));
    if (store->identity_required && !irr_operation_store_identity_valid(&store->expected_identity)) {
        store->status = IRR_OPERATION_STORE_ERR_IDENTITY;
        return 0u;
    }

    (void)irr_journal_recover(&store->journal);
    if (!store->journal.ready) {
        store->status = map_journal_status(store->journal.status);
        return 0u;
    }

    irr_operation_store_status_t scan = scan_records(store, NULL, IRR_OPERATION_ID_NONE, NULL, false);
    if (scan != IRR_OPERATION_STORE_OK) {
        reset_entries(store);
        store->status = scan;
        return 0u;
    }

    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        irr_operation_store_entry_t *entry = &store->entries[i];
        if (entry->view.id == IRR_OPERATION_ID_NONE ||
            entry->terminal_committed) {
            continue;
        }
        entry->recovery = entry->dispatch_intent
                              ? IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH
                              : IRR_OPERATION_STORE_RECOVERY_CANCELLED_BEFORE_DISPATCH;
    }

    store->ready = true;
    if (store->budget != NULL && store->budget->configured) store->budget->rebase_required = true;
    store->status = IRR_OPERATION_STORE_OK;
    return store->active_count;
}

/** @brief Number of recovered operations that may have actuated unrecorded. */
uint32_t irr_operation_store_unreconciled_count(
    const irr_operation_store_t *store)
{
    if (store == NULL) {
        return 0u;
    }
    uint32_t count = 0u;
    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        const irr_operation_store_entry_t *entry = &store->entries[i];
        if (entry->view.id != IRR_OPERATION_ID_NONE &&
            !entry->terminal_committed &&
            entry->recovery ==
                IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH) {
            count++;
        }
    }
    return count;
}

/** @brief Fail-closed actuation gate. */
bool irr_operation_store_recovery_required(const irr_operation_store_t *store)
{
    return store == NULL || !store->ready || store->recovery_latched ||
        irr_operation_store_unreconciled_count(store) != 0u;
}

/**
 * @brief Append an owner lifecycle event after a durable transition.
 *
 * Audit only: never changes operation state, IDs, dispatch, budget or safety.
 * Any failure fences the store through the writer path and is returned so the
 * caller can report the durable-transition/audit mismatch honestly.
 */
static irr_operation_store_status_t emit_operation_event(
    irr_operation_store_t *store, uint8_t event_type, const char *code,
    uint64_t link, uint64_t volume_ul, irr_time_us now_us)
{
    irr_operation_store_status_t status =
        irr_operation_store_event_append_volume(store, event_type,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, IRR_OPERATION_FAULT_SOURCE_OWNER,
            0u, code, (uint8_t)strlen(code), link, volume_ul, now_us, NULL);
    if (status != IRR_OPERATION_STORE_OK) {
        store->ready = false;
        store->status = status;
    }
    return status;
}

/** @brief Terminal outcome wire token for an operation event. */
static const char *operation_terminal_code(const irr_operation_result_t *result)
{
    if (result->rejection != IRR_OP_REJECT_NONE) return "rejected";
    switch (result->outcome) {
    case IRR_OP_OUTCOME_SUCCESS: return "completed";
    case IRR_OP_OUTCOME_CANCELLED: return "cancelled";
    case IRR_OP_OUTCOME_FAILED: return "failed";
    case IRR_OP_OUTCOME_UNCERTAIN: return "uncertain";
    default: return "failed";
    }
}

/** @brief Durably admit the complete owner-resolved envelope. */
irr_operation_store_status_t irr_operation_store_admit(
    irr_operation_store_t *store, const irr_operation_admission_t *admission,
    irr_time_us now_us, irr_operation_id_t *out_id,
    irr_operation_view_t *out_view)
{
    if (store == NULL || admission == NULL) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    if (!store->ready) {
        return store->status;
    }
    if (irr_operation_client_key_valid(&admission->request.client_key)) {
        irr_operation_store_entry_t original;
        irr_operation_store_status_t lookup = irr_operation_store_lookup_key(
            store, &admission->request, &original);
        if (lookup == IRR_OPERATION_STORE_OK) {
            if (out_id != NULL) *out_id = original.view.id;
            if (out_view != NULL) *out_view = original.view;
            return IRR_OPERATION_STORE_DUPLICATE;
        }
        if (lookup != IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED) return lookup;
    }
    if (irr_operation_store_control_suspended(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    /* Terminal classification is not proof that physical state or unknown
     * water was reconciled. History-derived recovery survives result eviction. */
    if (irr_operation_store_recovery_required(store)) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
    bool budgeted = store->budget_required || (store->budget != NULL && store->budget->configured);
    irr_operation_admission_t effective = *admission;
    if (budgeted) {
        effective.reserved_ul = admission->request.requested_volume_ul;
    } else if (admission->budget_profile_id != 0u || admission->accounting_class != 0u) {
        return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    }
    admission = &effective;
    if (!admission_valid(admission) || !time_is_valid(now_us)) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    const irr_operation_request_t *request = &admission->request;
    if (request->expiry_us <= now_us) {
        store->status = IRR_OPERATION_STORE_ERR_EXPIRED;
        return store->status;
    }
    if (!inside_window(request, now_us)) {
        store->status = IRR_OPERATION_STORE_ERR_WINDOW;
        return store->status;
    }
    if (store->active_count >= IRR_OPERATION_STORE_ACTIVE_CAPACITY) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }
    irr_operation_id_t id = store->next_id;
    if (id == IRR_OPERATION_ID_NONE || id == UINT64_MAX) {
        store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
        return store->status;
    }
    if (budgeted) {
        irr_operation_store_status_t prepared = prepare_budget(store, admission, now_us);
        if (prepared != IRR_OPERATION_STORE_OK) return prepared;
        effective.budget_profile_id = store->budget->profile.id;
    }

    uint32_t slot = find_free_slot(store);
    uint32_t evict = IRR_OPERATION_STORE_SLOTS;
    if (slot == IRR_OPERATION_STORE_SLOTS) {
        evict = find_oldest_terminal_slot(store);
        if (evict == IRR_OPERATION_STORE_SLOTS) {
            store->status = IRR_OPERATION_STORE_ERR_FULL;
            return store->status;
        }
    }

    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX)
        return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    uint8_t payload[IRR_OP_STORE_BUDGET_ADMIT_SIZE];
    uint32_t payload_len = encode_admit(payload, admission, id, now_us);
    if (payload_len == 0u) {
        store->status = IRR_OPERATION_STORE_ERR_ARGUMENT;
        return store->status;
    }
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_OP_ADMIT, payload,
                           (uint8_t)payload_len) == 0u) {
        irr_operation_store_status_t failure = append_failure(store);
        if (budgeted) store->ready = false;
        return failure;
    }
    if (budgeted) store->budget->ledger = store->budget_workspace->candidate;
    store->bootstrap_only = false;

    if (slot == IRR_OPERATION_STORE_SLOTS) {
        slot = evict;
        memset(&store->entries[slot], 0, sizeof(store->entries[slot]));
    }
    irr_operation_store_entry_t *entry = &store->entries[slot];
    entry->request = *request;
    entry->binding = admission->binding;
    entry->binding_known = true;
    entry->budget_profile_id = admission->budget_profile_id;
    entry->view.id = id;
    entry->view.client_key = request->client_key;
    entry->view.zone_id = request->zone_id;
    entry->view.trigger = request->trigger;
    entry->view.phase = IRR_OP_PHASE_QUEUED;
    entry->view.outcome = IRR_OP_OUTCOME_NONE;
    entry->view.rejection = IRR_OP_REJECT_NONE;
    entry->view.accepted_us = now_us;
    entry->view.started_us = IRR_TIME_NEVER;
    entry->view.finished_us = IRR_TIME_NEVER;
    entry->view.requested_ul = request->requested_volume_ul;
    entry->view.reserved_ul = admission->reserved_ul;
    entry->view.common_meter_ul = 0u;
    entry->view.estimated_destination_ul = 0u;
    entry->view.uncertain_ul = 0u;
    entry->view.isolation_quality = (uint8_t)IRR_ISOLATION_NONE;
    entry->view.queue_position = 0u;
    entry->view.effective_revision = request->expected_config_revision;
    entry->dispatch_intent_us = IRR_TIME_NEVER;
    entry->dispatch_intent = false;
    entry->terminal_committed = false;
    entry->recovery_required = false;
    entry->recovery = IRR_OPERATION_STORE_RECOVERY_NONE;

    store->active_count++;
    store->next_id = (id >= UINT64_MAX - 1u) ? UINT64_MAX : id + 1u;
    store->status = IRR_OPERATION_STORE_OK;

    /* Durable ADMIT succeeded; audit it with the same operation ID. */
    irr_operation_store_status_t audit = emit_operation_event(store,
        IRR_OPERATION_EVENT_OPERATION_ADMITTED, "accepted", id,
        IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN, now_us);
    if (audit != IRR_OPERATION_STORE_OK) return audit;

    if (out_id != NULL) {
        *out_id = id;
    }
    if (out_view != NULL) {
        *out_view = entry->view;
    }
    return IRR_OPERATION_STORE_OK;
}

/** @brief Durably record dispatch intent before irreversible actuation. */
irr_operation_store_status_t irr_operation_store_dispatch_intent(
    irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_phase_t phase, irr_time_us now_us,
    irr_operation_view_t *out_view)
{
    if (store == NULL) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    if (!store->ready) {
        return store->status;
    }
    if (irr_operation_store_control_suspended(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (irr_operation_store_recovery_required(store)) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
    if (!irr_operation_id_valid(id) || !dispatch_phase_valid(phase) ||
        !time_is_valid(now_us)) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    irr_operation_store_entry_t *entry = find_entry(store, id);
    if (entry == NULL) {
        store->status = IRR_OPERATION_STORE_ERR_NOT_FOUND;
        return store->status;
    }
    if (entry->terminal_committed ||
        entry->recovery != IRR_OPERATION_STORE_RECOVERY_NONE) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
    bool budgeted = entry->budget_profile_id != 0u;
    if (store->budget_required && !budgeted) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (budgeted) {
        if (store->budget == NULL || store->budget->rebase_required)
            return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
        store->budget_workspace->candidate = store->budget->ledger;
        if (irr_budget_advance(&store->budget_workspace->candidate, now_us) != IRR_BUDGET_OK ||
            irr_budget_dispatch(&store->budget_workspace->candidate, id) != IRR_BUDGET_OK)
            return IRR_OPERATION_STORE_ERR_STATE;
    }
    if (entry->dispatch_intent) {
        if (out_view != NULL) {
            *out_view = entry->view;
        }
        store->status = IRR_OPERATION_STORE_OK;
        return IRR_OPERATION_STORE_OK;
    }

    if (now_us < entry->view.accepted_us) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (now_us >= entry->request.expiry_us) {
        store->status = IRR_OPERATION_STORE_ERR_EXPIRED;
        return store->status;
    }
    if (!inside_window(&entry->request, now_us)) {
        store->status = IRR_OPERATION_STORE_ERR_WINDOW;
        return store->status;
    }

    uint8_t payload[IRR_OP_STORE_DISPATCH_SIZE];
    if (encode_dispatch(payload, id, phase, now_us) !=
        IRR_OP_STORE_DISPATCH_SIZE) {
        store->status = IRR_OPERATION_STORE_ERR_ARGUMENT;
        return store->status;
    }
    if (irr_journal_append(&store->journal,
                           IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, payload,
                           (uint8_t)IRR_OP_STORE_DISPATCH_SIZE) == 0u) {
        irr_operation_store_status_t failure = append_failure(store);
        if (budgeted) store->ready = false;
        return failure;
    }

    entry->dispatch_intent = true;
    if (budgeted) store->budget->ledger = store->budget_workspace->candidate;
    entry->dispatch_intent_us = now_us;
    entry->view.phase = phase;
    store->status = IRR_OPERATION_STORE_OK;

    /* Durable dispatch intent succeeded; audit the start with the operation ID. */
    irr_operation_store_status_t audit = emit_operation_event(store,
        IRR_OPERATION_EVENT_OPERATION_STARTED, "started", id,
        IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN, now_us);
    if (audit != IRR_OPERATION_STORE_OK) return audit;

    if (out_view != NULL) {
        *out_view = entry->view;
    }
    return IRR_OPERATION_STORE_OK;
}

/** @brief Durably commit one terminal result. */
irr_operation_store_status_t irr_operation_store_finish(
    irr_operation_store_t *store, const irr_operation_result_t *result,
    irr_operation_view_t *out_view)
{
    if (store == NULL || result == NULL) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    if (!store->ready) {
        return store->status;
    }
    if (!irr_operation_id_valid(result->id) ||
        !terminal_outcome_valid(result->outcome) ||
        !irr_operation_rejection_valid(result->rejection) ||
        !isolation_quality_valid(result->isolation_quality) ||
        !time_is_valid(result->finished_us)) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    if (result->outcome == IRR_OP_OUTCOME_SUCCESS &&
        result->rejection != IRR_OP_REJECT_NONE) {
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    }
    irr_operation_store_entry_t *entry = find_entry(store, result->id);
    if (entry == NULL) {
        store->status = IRR_OPERATION_STORE_ERR_NOT_FOUND;
        return store->status;
    }
    if (entry->terminal_committed) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
    /* A recovered post-dispatch operation may have actuated, but the missing
     * terminal record means success was never proven. Refuse to manufacture
     * it after the fact; the owner must reconcile honestly. */
    if (entry->recovery ==
            IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH &&
        result->outcome == IRR_OP_OUTCOME_SUCCESS) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
    if ((result->outcome == IRR_OP_OUTCOME_SUCCESS ||
         result->outcome == IRR_OP_OUTCOME_UNCERTAIN) &&
        !entry->dispatch_intent) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }

    irr_operation_result_t normalized = *result;
    bool budgeted = entry->budget_profile_id != 0u;
    if (budgeted) {
        if (store->budget == NULL || store->budget->rebase_required)
            return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
        irr_budget_t *candidate = &store->budget_workspace->candidate;
        *candidate = store->budget->ledger;
        if (irr_budget_advance(candidate, result->finished_us) != IRR_BUDGET_OK)
            return IRR_OPERATION_STORE_ERR_STATE;
        if (!entry->dispatch_intent) {
            if (result->outcome != IRR_OP_OUTCOME_CANCELLED ||
                result->common_meter_ul != 0u || result->uncertain_ul != 0u ||
                irr_budget_cancel(candidate, result->id) != IRR_BUDGET_OK)
                return IRR_OPERATION_STORE_ERR_STATE;
        } else {
            if (!result->meter_qualified || result->isolation_quality < IRR_ISOLATION_HYDRAULIC ||
                result->common_meter_ul == IRR_OPERATION_VOLUME_UNKNOWN ||
                result->uncertain_ul == IRR_OPERATION_VOLUME_UNKNOWN) {
                normalized.outcome = IRR_OP_OUTCOME_UNCERTAIN;
                if (normalized.common_meter_ul != IRR_OPERATION_VOLUME_UNKNOWN)
                    normalized.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            }
            if (normalized.common_meter_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
                normalized.uncertain_ul != IRR_OPERATION_VOLUME_UNKNOWN &&
                normalized.common_meter_ul >= UINT64_MAX - normalized.uncertain_ul)
                normalized.outcome = IRR_OP_OUTCOME_UNCERTAIN;
            if (irr_budget_settle(candidate, result->id, normalized.common_meter_ul,
                                  normalized.uncertain_ul) != IRR_BUDGET_OK)
                return IRR_OPERATION_STORE_ERR_STATE;
        }
    }
    result = &normalized;

    uint8_t payload[IRR_OP_STORE_TERMINAL_SIZE];
    bool recovered_terminal = entry->recovery == IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH;
    /* Recovery classifies and durably commits outstanding work, but it never
     * fabricates a canonical event: only live transitions emit. */
    const bool recovered_finish =
        entry->recovery != IRR_OPERATION_STORE_RECOVERY_NONE;
    if (encode_terminal(payload, result, recovered_terminal) != IRR_OP_STORE_TERMINAL_SIZE) {
        store->status = IRR_OPERATION_STORE_ERR_ARGUMENT;
        return store->status;
    }
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_OP_TERMINAL, payload,
                           (uint8_t)IRR_OP_STORE_TERMINAL_SIZE) == 0u) {
        /* A terminal commit is the only durable evidence that work finished.
         * If it cannot be written, the operation result is ambiguous; fence
         * admission (including a full journal) until recovery classifies it. */
        if (store->journal.status == IRR_JOURNAL_ERR_FULL) {
            store->ready = false;
            store->status = IRR_OPERATION_STORE_ERR_FULL;
            return store->status;
        }
        return append_failure(store);
    }

    entry->view.phase = IRR_OP_PHASE_TERMINAL;
    if (budgeted) store->budget->ledger = store->budget_workspace->candidate;
    entry->recovery_required = terminal_requires_recovery(entry, result, recovered_terminal);
    if (entry->recovery_required) store->recovery_latched = true;
    entry->view.outcome = result->outcome;
    entry->view.rejection = result->rejection;
    entry->view.common_meter_ul = result->common_meter_ul;
    entry->view.estimated_destination_ul = result->estimated_destination_ul;
    entry->view.uncertain_ul = result->uncertain_ul;
    entry->view.isolation_quality = result->isolation_quality;
    entry->view.finished_us = result->finished_us;
    entry->terminal_committed = true;
    entry->recovery = IRR_OPERATION_STORE_RECOVERY_NONE;
    if (store->active_count > 0u) {
        store->active_count--;
    }
    store->status = IRR_OPERATION_STORE_OK;

    /* Durable terminal commit succeeded; audit a live outcome exactly once with
     * only the committed qualified common-meter volume. A qualified zero stays
     * a known zero; estimates/uncertainty are never substituted. Recovery
     * finish never emits. */
    if (!recovered_finish) {
        const uint64_t terminal_volume = result->meter_qualified
            ? result->common_meter_ul
            : IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN;
        irr_operation_store_status_t audit = emit_operation_event(store,
            IRR_OPERATION_EVENT_OPERATION_TERMINAL, operation_terminal_code(result),
            result->id, terminal_volume, result->finished_us);
        if (audit != IRR_OPERATION_STORE_OK) return audit;
    }

    if (out_view != NULL) {
        *out_view = entry->view;
    }
    return IRR_OPERATION_STORE_OK;
}

/** @brief Copy the retained entry for an operation. */
bool irr_operation_store_get(const irr_operation_store_t *store,
                             irr_operation_id_t id,
                             irr_operation_store_entry_t *out_entry)
{
    if (store == NULL || out_entry == NULL || !irr_operation_id_valid(id)) {
        return false;
    }
    const irr_operation_store_entry_t *entry = find_entry_const(store, id);
    if (entry == NULL) {
        return false;
    }
    *out_entry = *entry;
    return true;
}

/** @brief Find one result with bounded scratch space, validating all history. */
static void init_replay(irr_operation_store_t *scratch, irr_operation_store_t *store)
{
    irr_operation_store_init(scratch, store->journal.media,
        store->journal.base_off, store->journal.region_size);
    scratch->journal = store->journal;
    scratch->identity_required = store->identity_required;
    scratch->run_guard_required = store->run_guard_required;
    scratch->expected_identity = store->expected_identity;
    scratch->policy_callback = store->policy_callback;
    scratch->policy_ctx = store->policy_ctx;
    scratch->budget_required = store->budget_required;
    scratch->budget_workspace = store->budget_workspace;
    if (store->budget_workspace != NULL) {
        scratch->budget = &store->budget_workspace->replay;
        memset(scratch->budget, 0, sizeof(*scratch->budget));
    }
}

/** @brief Find one result with bounded scratch space, validating all history. */
static irr_operation_store_status_t find_retained(
    irr_operation_store_t *store, const irr_operation_key_t *key, irr_operation_id_t id,
    irr_operation_store_entry_t *out_entry)
{
    if (!store->ready) return store->status;
    /* Replay a bounded scratch projection, retaining the requested result even
     * when later admissions evict it. Never mutate the live owner or media. */
    irr_operation_store_t scratch;
    init_replay(&scratch, store);
    irr_operation_store_entry_t found;
    memset(&found, 0, sizeof(found));
    irr_operation_store_status_t status = scan_records(&scratch, key, id, &found, false);
    if (status != IRR_OPERATION_STORE_OK) {
        store->ready = false;
        store->status = status;
        return status;
    }
    if (found.view.id == IRR_OPERATION_ID_NONE)
        return key != NULL ? IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED : IRR_OPERATION_STORE_ERR_NOT_FOUND;
    const irr_operation_store_entry_t *live = find_entry_const(store, found.view.id);
    if (live != NULL) found = *live;
    *out_entry = found;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Find a keyed result across the complete retained journal. */
irr_operation_store_status_t irr_operation_store_find_key(
    irr_operation_store_t *store, const irr_operation_key_t *key,
    irr_operation_store_entry_t *out_entry)
{
    if (store == NULL || out_entry == NULL || !irr_operation_client_key_valid(key))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    return find_retained(store, key, IRR_OPERATION_ID_NONE, out_entry);
}

/** @brief Find keyed or unkeyed evidence by ID across the retained journal. */
irr_operation_store_status_t irr_operation_store_find_id(
    irr_operation_store_t *store, irr_operation_id_t id,
    irr_operation_store_entry_t *out_entry)
{
    if (store == NULL || out_entry == NULL || !irr_operation_id_valid(id))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    return find_retained(store, NULL, id, out_entry);
}

/** @brief Find original evidence and compare canonical logical intent. */
irr_operation_store_status_t irr_operation_store_lookup_key(
    irr_operation_store_t *store, const irr_operation_request_t *request,
    irr_operation_store_entry_t *out_entry)
{
    if (request == NULL || out_entry == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    irr_operation_store_entry_t found;
    irr_operation_store_status_t status = irr_operation_store_find_key(
        store, &request->client_key, &found);
    if (status != IRR_OPERATION_STORE_OK) return status;
    if (!irr_operation_request_same_intent(&found.request, request))
        return IRR_OPERATION_STORE_ERR_CONFLICT;
    *out_entry = found;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Append validated owner policy evidence through the sole journal writer. */
irr_operation_store_status_t irr_operation_store_append_policy(
    irr_operation_store_t *store, const uint8_t *payload, uint8_t len)
{
    if (store == NULL || payload == NULL || len == 0u || len > IRR_JOURNAL_MAX_PAYLOAD)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (store->budget != NULL && store->budget->rebase_required)
        return IRR_OPERATION_STORE_ERR_BUDGET_REBASE;
    bool bootstrap = store->run_guard_id == 0u && store->bootstrap_only &&
        store->identity_seen && !store->run_guard_revoked && !store->run_state.revoked &&
        pristine_policy(payload, len);
    bool rebind = store->run_state.rebind_pending && !store->run_guard_revoked &&
        !store->run_state.revoked;
    if (!bootstrap && !rebind && irr_operation_store_control_suspended(store))
        return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (irr_operation_store_recovery_required(store)) return IRR_OPERATION_STORE_ERR_STATE;
    if (store->policy_callback == NULL ||
        !store->policy_callback(store->policy_ctx, payload, len, false))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX)
        return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_OP_POLICY, payload, len) == 0u)
        return append_failure(store);
    if (!bootstrap) store->bootstrap_only = false;
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Replay policy evidence without mutating the live operation projection. */
irr_operation_store_status_t irr_operation_store_visit_policy(irr_operation_store_t *store)
{
    if (store == NULL) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    irr_operation_store_t scratch;
    init_replay(&scratch, store);
    irr_operation_store_status_t status = scan_records(&scratch, NULL, IRR_OPERATION_ID_NONE, NULL, false);
    if (status == IRR_OPERATION_STORE_OK) {
        init_replay(&scratch, store);
        status = scan_records(&scratch, NULL, IRR_OPERATION_ID_NONE, NULL, true);
    }
    if (status != IRR_OPERATION_STORE_OK) {
        store->ready = false;
        store->status = status;
    }
    return status;
}

/** @brief Never report success for a store that is not recovered/ready. */
static irr_operation_store_status_t fault_store_not_ready(
    const irr_operation_store_t *store)
{
    return store->status != IRR_OPERATION_STORE_OK ? store->status :
        IRR_OPERATION_STORE_ERR_NOT_RECOVERED;
}

/** @brief Append one auxiliary acknowledgement record through the sole writer. */
static irr_operation_store_status_t append_fault_record(irr_operation_store_t *store,
    uint8_t kind, const uint8_t *payload, uint8_t len)
{
    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
        return store->status;
    }
    if (irr_journal_append(&store->journal, kind, payload, len) == 0u)
        return append_failure(store);
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_fault_ack(
    irr_operation_store_t *store, uint8_t source, uint32_t serial,
    const char *code, uint8_t code_len, irr_time_us now_us)
{
    if (store == NULL || code == NULL ||
        !fault_key_fields_valid(source, serial, (const uint8_t *)code, code_len) ||
        !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    if (store->budget != NULL && store->budget->batch_open)
        return IRR_OPERATION_STORE_ERR_STATE;
    if (store->identity_required && !store->identity_seen)
        return IRR_OPERATION_STORE_ERR_IDENTITY;

    irr_operation_fault_key_t key;
    memset(&key, 0, sizeof(key));
    key.source = source;
    key.serial = serial;
    key.code_len = code_len;
    memcpy(key.code, code, code_len);
    bool present = find_fault_ack_slot(store, &key) >= 0;
    if (!present && store->fault_ack_count >= IRR_OPERATION_STORE_FAULT_ACK_CAPACITY) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }

    uint8_t payload[IRR_OP_STORE_FAULT_ACK_MAX_SIZE];
    uint8_t len = encode_fault_record(payload, source, serial,
        (const uint8_t *)code, code_len, now_us, false);
    if (len == 0u) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    irr_operation_store_status_t status = append_fault_record(store,
        IRR_JOURNAL_KIND_FAULT_ACK, payload, len);
    if (status != IRR_OPERATION_STORE_OK) return status;
    (void)apply_fault_record(store, payload, len, false);

    /* The acknowledgement is already durable. A failed follow-up event append
     * must be reported as a typed failure and fences readiness, but it never
     * rolls back the ack or claims full success. */
    status = irr_operation_store_event_append(store,
        IRR_OPERATION_EVENT_FAULT_ACKNOWLEDGED,
        IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, source, serial, code, code_len,
        now_us, NULL);
    if (status != IRR_OPERATION_STORE_OK) {
        store->ready = false;
        store->status = status;
        return status;
    }
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_fault_ack_prune(
    irr_operation_store_t *store, const irr_operation_fault_key_t *observed,
    size_t count)
{
    if (store == NULL || (observed == NULL && count != 0u))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    if (store->budget != NULL && store->budget->batch_open)
        return IRR_OPERATION_STORE_ERR_STATE;
    if (store->identity_required && !store->identity_seen)
        return IRR_OPERATION_STORE_ERR_IDENTITY;

    uint8_t payload[IRR_OP_STORE_FAULT_ACK_MAX_SIZE];
    uint32_t i = 0u;
    while (i < store->fault_ack_count) {
        irr_operation_fault_key_t stored;
        memset(&stored, 0, sizeof(stored));
        stored.source = store->fault_acks[i].source;
        stored.serial = store->fault_acks[i].serial;
        stored.code_len = store->fault_acks[i].code_len;
        memcpy(stored.code, store->fault_acks[i].code, stored.code_len);
        bool keep = false;
        for (size_t j = 0u; j < count; ++j) {
            if (irr_operation_store_fault_key_match(&stored, &observed[j])) {
                keep = true;
                break;
            }
        }
        if (keep) {
            ++i;
            continue;
        }
        uint8_t len = encode_fault_record(payload, stored.source, stored.serial,
            stored.code, stored.code_len, IRR_TIME_NEVER, true);
        if (len == 0u) {
            store->status = IRR_OPERATION_STORE_ERR_CORRUPT;
            return store->status;
        }
        irr_operation_store_status_t status = append_fault_record(store,
            IRR_JOURNAL_KIND_FAULT_ACK_CLEAR, payload, len);
        if (status != IRR_OPERATION_STORE_OK) return status;
        (void)apply_fault_record(store, payload, len, true);
    }
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t irr_operation_store_fault_ack_list(
    const irr_operation_store_t *store, irr_operation_fault_ack_t *out,
    size_t cap, size_t *out_count)
{
    if (store == NULL || out_count == NULL || (out == NULL && cap != 0u))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    *out_count = store->fault_ack_count;
    size_t n = store->fault_ack_count < cap ? (size_t)store->fault_ack_count : cap;
    for (size_t i = 0u; i < n; ++i) out[i] = store->fault_acks[i];
    return IRR_OPERATION_STORE_OK;
}

bool irr_operation_store_fault_ack_get(const irr_operation_store_t *store,
    const irr_operation_fault_key_t *key, irr_operation_fault_ack_t *out)
{
    if (store == NULL || key == NULL || out == NULL || !store->ready)
        return false;
    int slot = find_fault_ack_slot(store, key);
    if (slot < 0) return false;
    *out = store->fault_acks[slot];
    return true;
}

/** @brief Durably capture one operator-entered soil calibration. */
irr_operation_store_status_t irr_operation_store_capture_soil_calibration(
    irr_operation_store_t *store, uint32_t sensor_serial, uint16_t dry_permille,
    uint16_t wet_permille, uint16_t gain_permille, int32_t offset_permille,
    irr_time_us captured_us, irr_operation_calibration_t *out,
    bool *out_unchanged)
{
    if (out_unchanged != NULL) *out_unchanged = false;
    if (store == NULL ||
        !calibration_values_valid(sensor_serial, dry_permille, wet_permille,
                                  gain_permille, offset_permille, captured_us))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    if (store->budget != NULL && store->budget->batch_open)
        return IRR_OPERATION_STORE_ERR_STATE;
    if (store->identity_required && !store->identity_seen)
        return IRR_OPERATION_STORE_ERR_IDENTITY;

    int slot = find_calibration_slot(store, sensor_serial);
    if (slot >= 0) {
        const irr_operation_calibration_t *current =
            &store->soil_calibrations[slot];
        if (current->dry_permille == dry_permille &&
            current->wet_permille == wet_permille &&
            current->gain_permille == gain_permille &&
            current->offset_permille == offset_permille) {
            if (out != NULL) *out = *current;
            if (out_unchanged != NULL) *out_unchanged = true;
            store->status = IRR_OPERATION_STORE_OK;
            return IRR_OPERATION_STORE_DUPLICATE;
        }
        if (current->revision == UINT32_MAX) {
            store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
            return store->status;
        }
    } else if (store->soil_calibration_count >=
               IRR_OPERATION_STORE_CALIBRATION_CAPACITY) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }

    irr_operation_calibration_t record;
    memset(&record, 0, sizeof(record));
    record.sensor_serial = sensor_serial;
    record.dry_permille = dry_permille;
    record.wet_permille = wet_permille;
    record.gain_permille = gain_permille;
    record.offset_permille = offset_permille;
    record.captured_us = captured_us;
    record.revision = slot >= 0
        ? store->soil_calibrations[slot].revision + 1u : 1u;
    record.source = IRR_OPERATION_CALIBRATION_SOURCE_OPERATOR;

    uint8_t payload[IRR_OPERATION_STORE_CALIBRATION_SIZE];
    uint8_t len = encode_calibration(payload, &record);
    if (len == 0u) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (store->journal.next_seq == 0u ||
        store->journal.next_seq == UINT64_MAX) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
        return store->status;
    }
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_CALIBRATION,
                           payload, len) == 0u)
        return append_failure(store);

    if (slot >= 0)
        store->soil_calibrations[slot] = record;
    else
        calibration_insert(store, &record);
    store->status = IRR_OPERATION_STORE_OK;
    if (out != NULL) *out = record;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Pure bounded serial-ordered copy of the current calibration table. */
irr_operation_store_status_t irr_operation_store_soil_calibration_list(
    const irr_operation_store_t *store, irr_operation_calibration_t *out,
    size_t cap, size_t *out_count)
{
    if (store == NULL || out_count == NULL || (out == NULL && cap != 0u))
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    *out_count = store->soil_calibration_count;
    size_t n = store->soil_calibration_count < cap
        ? (size_t)store->soil_calibration_count : cap;
    for (size_t i = 0u; i < n; ++i) out[i] = store->soil_calibrations[i];
    return IRR_OPERATION_STORE_OK;
}

/** @brief Pure lookup of one current calibration by sensor serial. */
bool irr_operation_store_soil_calibration_get(const irr_operation_store_t *store,
    uint32_t sensor_serial, irr_operation_calibration_t *out)
{
    if (store == NULL || out == NULL || !store->ready ||
        sensor_serial == 0u) return false;
    int slot = find_calibration_slot(store, sensor_serial);
    if (slot < 0) return false;
    *out = store->soil_calibrations[slot];
    return true;
}

/** @brief Latest known valid owner monotonic instant retained by the store. */
static irr_time_us store_latest_owner_time(const irr_operation_store_t *store)
{
    irr_time_us latest = store->run_state.opened_us;
    if (latest < 0 || latest == IRR_TIME_NEVER) latest = 0;
    for (uint32_t i = 0u; i < store->fault_ack_count; ++i)
        if (store->fault_acks[i].acked_us > latest) latest = store->fault_acks[i].acked_us;
    for (uint32_t i = 0u; i < store->event_count; ++i)
        if (store->events[i].time_us > latest) latest = store->events[i].time_us;
    return latest;
}

/** @brief Append one encoded canonical event and return its journal sequence. */
static irr_operation_store_status_t append_canonical_event(
    irr_operation_store_t *store, const uint8_t *payload, uint8_t len,
    uint64_t *out_event_id)
{
    if (store->journal.next_seq == 0u || store->journal.next_seq == UINT64_MAX) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_EXHAUSTED;
        return store->status;
    }
    uint64_t sequence = irr_journal_append(&store->journal,
        IRR_JOURNAL_KIND_CANONICAL_EVENT, payload, len);
    if (sequence == 0u) return append_failure(store);
    if (out_event_id != NULL) *out_event_id = sequence;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Durably append one canonical event through the sole writer. */
irr_operation_store_status_t irr_operation_store_event_append(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    irr_time_us now_us, uint64_t *out_event_id)
{
    return irr_operation_store_event_append_linked(store, event_type, severity,
        source, serial, code, code_len, 0u, now_us, out_event_id);
}

/** @brief Durably append one linked canonical event through the sole writer. */
irr_operation_store_status_t irr_operation_store_event_append_linked(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    uint64_t link, irr_time_us now_us, uint64_t *out_event_id)
{
    return irr_operation_store_event_append_volume(store, event_type, severity,
        source, serial, code, code_len, link,
        IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN, now_us, out_event_id);
}

/** @brief Durably append one canonical event with an explicit volume. */
irr_operation_store_status_t irr_operation_store_event_append_volume(
    irr_operation_store_t *store, uint8_t event_type, uint8_t severity,
    uint8_t source, uint32_t serial, const char *code, uint8_t code_len,
    uint64_t link, uint64_t volume_ul, irr_time_us now_us,
    uint64_t *out_event_id)
{
    if (store == NULL || code == NULL ||
        !event_shape_valid(event_type, source, serial, link) ||
        !event_severity_valid(severity) ||
        !event_key_fields_valid(source, serial, (const uint8_t *)code, code_len) ||
        !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (event_type != IRR_OPERATION_EVENT_OPERATION_TERMINAL &&
        volume_ul != IRR_OPERATION_STORE_EVENT_VOLUME_UNKNOWN)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    if (store->budget != NULL && store->budget->batch_open)
        return IRR_OPERATION_STORE_ERR_STATE;
    if (store->identity_required && !store->identity_seen)
        return IRR_OPERATION_STORE_ERR_IDENTITY;
    if (event_type == IRR_OPERATION_EVENT_FAULT_RAISED &&
        find_presence_slot(store, source, serial, (const uint8_t *)code,
                           code_len) < 0 &&
        store->fault_presence_count >= IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }

    uint8_t payload[IRR_OPERATION_STORE_EVENT_MAX_PAYLOAD];
    uint8_t len = encode_canonical_event(payload, event_type, severity, source,
        serial, (const uint8_t *)code, code_len, link, volume_ul, now_us);
    if (len == 0u) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    uint64_t sequence = 0u;
    irr_operation_store_status_t status =
        append_canonical_event(store, payload, len, &sequence);
    if (status != IRR_OPERATION_STORE_OK) return status;
    if (!apply_event_record(store, payload, len, sequence)) {
        store->ready = false;
        store->status = IRR_OPERATION_STORE_ERR_CORRUPT;
        return store->status;
    }
    if (out_event_id != NULL) *out_event_id = sequence;
    store->status = IRR_OPERATION_STORE_OK;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Pure bounded newest-first event listing. */
irr_operation_store_status_t irr_operation_store_event_list(
    const irr_operation_store_t *store, bool have_cursor, uint64_t cursor,
    size_t limit, irr_operation_store_event_t *out, size_t cap,
    size_t *out_count, uint64_t *out_next_cursor, size_t *out_retained,
    bool *out_truncated)
{
    if (store == NULL || out_count == NULL || out_next_cursor == NULL ||
        out_retained == NULL || out_truncated == NULL ||
        (out == NULL && cap != 0u)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    size_t bound = cap < (size_t)IRR_OPERATION_STORE_EVENT_CAPACITY
        ? cap : (size_t)IRR_OPERATION_STORE_EVENT_CAPACITY;
    if (limit == 0u || limit > bound) limit = bound;
    size_t copied = 0u;
    uint64_t resume = 0u;
    bool pending_resume = false;
    for (uint32_t j = 0u; j < store->event_count; ++j) {
        uint32_t idx = (store->event_next + IRR_OPERATION_STORE_EVENT_CAPACITY -
                        1u - j) % IRR_OPERATION_STORE_EVENT_CAPACITY;
        const irr_operation_store_event_t *event = &store->events[idx];
        if (have_cursor && event->event_id >= cursor) continue;
        if (copied == limit) {
            pending_resume = true;
            break;
        }
        out[copied++] = *event;
    }
    if (pending_resume && copied != 0u) resume = out[copied - 1u].event_id;
    *out_count = copied;
    *out_next_cursor = resume;
    *out_retained = store->event_count;
    *out_truncated = store->event_truncated;
    return IRR_OPERATION_STORE_OK;
}

/** @brief Emit raised/cleared events from valid observed keys only. */
irr_operation_store_status_t irr_operation_store_fault_events(
    irr_operation_store_t *store, const irr_operation_fault_key_t *observed,
    size_t count)
{
    if (store == NULL || (observed == NULL && count != 0u) ||
        count > IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return fault_store_not_ready(store);
    if (store->budget != NULL && store->budget->batch_open)
        return IRR_OPERATION_STORE_ERR_STATE;
    if (store->identity_required && !store->identity_seen)
        return IRR_OPERATION_STORE_ERR_IDENTITY;

    irr_operation_fault_key_t unique[IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY];
    size_t unique_count = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (observed[i].source == IRR_OPERATION_FAULT_SOURCE_OWNER ||
            !event_key_fields_valid(observed[i].source, observed[i].serial,
                                    observed[i].code, observed[i].code_len))
            return IRR_OPERATION_STORE_ERR_ARGUMENT;
        bool seen = false;
        for (size_t j = 0u; j < unique_count; ++j) {
            if (irr_operation_store_fault_key_match(&unique[j], &observed[i])) {
                seen = true;
                break;
            }
        }
        if (!seen) unique[unique_count++] = observed[i];
    }

    size_t new_count = 0u;
    for (size_t i = 0u; i < unique_count; ++i) {
        if (find_presence_slot(store, unique[i].source, unique[i].serial,
                               unique[i].code, unique[i].code_len) < 0)
            new_count++;
    }
    if (store->fault_presence_count + new_count >
        IRR_OPERATION_STORE_FAULT_PRESENCE_CAPACITY) {
        store->status = IRR_OPERATION_STORE_ERR_FULL;
        return store->status;
    }

    irr_time_us now_us = store_latest_owner_time(store);
    for (size_t i = 0u; i < unique_count; ++i) {
        if (find_presence_slot(store, unique[i].source, unique[i].serial,
                               unique[i].code, unique[i].code_len) >= 0) continue;
        irr_operation_store_status_t status = irr_operation_store_event_append(
            store, IRR_OPERATION_EVENT_FAULT_RAISED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, unique[i].source,
            unique[i].serial, (const char *)unique[i].code, unique[i].code_len,
            now_us, NULL);
        if (status != IRR_OPERATION_STORE_OK) return status;
    }

    uint32_t i = 0u;
    while (i < store->fault_presence_count) {
        const irr_operation_fault_presence_t *present = &store->fault_presence[i];
        bool keep = false;
        for (size_t j = 0u; j < unique_count; ++j) {
            if (present->source == unique[j].source &&
                present->serial == unique[j].serial &&
                present->code_len == unique[j].code_len &&
                memcmp(present->code, unique[j].code, present->code_len) == 0) {
                keep = true;
                break;
            }
        }
        if (keep) {
            ++i;
            continue;
        }
        uint8_t source = present->source;
        uint32_t serial = present->serial;
        uint8_t code_len = present->code_len;
        uint8_t code[IRR_OPERATION_STORE_EVENT_CODE_MAX];
        memcpy(code, present->code, code_len);
        irr_operation_store_status_t status = irr_operation_store_event_append(
            store, IRR_OPERATION_EVENT_FAULT_CLEARED,
            IRR_OPERATION_EVENT_SEVERITY_UNKNOWN, source, serial,
            (const char *)code, code_len, now_us, NULL);
        if (status != IRR_OPERATION_STORE_OK) return status;
    }
    return IRR_OPERATION_STORE_OK;
}

/** @brief Number of active operations. */
uint32_t irr_operation_store_active_count(const irr_operation_store_t *store)
{
    return store == NULL ? 0u : store->active_count;
}

/**
 * @file watering_loop.cpp
 * @brief Implementation of the end-to-end watering loop.
 * @req WC-T-008
 */

#include "controllers/wc/ccu/watering_loop.h"
#include "shared/comm/sha256.h"
#include <cstring>

namespace irr {
namespace wc {

namespace {

/* OP_POLICY v1, little endian: version/flags [0..1], zone [2..9],
 * claim/scan/pending [10..33], missed [34..37], daily amount/count [38..49],
 * campaign amount/count [50..61], state [62], soak/warmup bounds [63..78],
 * limit latch [79]. No prior-boot monotonic timestamp is elapsed-time proof.
 * This is policy evidence, NOT a complete clean-run checkpoint or tank ledger. */
/* v2 appends the exact recurrence, independent of global revision/dose:
 * kind/mask/n-days/day/anchor/hour/minute/window [80..96], reserved [97]. */
constexpr uint8_t kPolicyBytes = WateringLoop::kPolicyV2Bytes;
static_assert(kPolicyBytes <= IRR_JOURNAL_MAX_PAYLOAD, "policy must fit one atomic journal frame");
uint8_t policyLength(const uint8_t *b)
{
    return b[0] == 1u ? WateringLoop::kPolicyV1Bytes : WateringLoop::kPolicyV2Bytes;
}
void policyPut(uint8_t *p, uint64_t value, unsigned width)
{
    for (unsigned i = 0; i < width; ++i) p[i] = static_cast<uint8_t>(value >> (8u * i));
}
uint64_t policyGet(const uint8_t *p, unsigned width)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) value |= static_cast<uint64_t>(p[i]) << (8u * i);
    return value;
}

void policyRecurrence(uint8_t *b, const irr_recurrence_t &r)
{
    b[0] = static_cast<uint8_t>(r.kind);
    b[1] = r.weekday_mask;
    policyPut(b + 2, r.n_days, 2);
    b[4] = r.day_of_month;
    policyPut(b + 5, static_cast<uint64_t>(r.anchor_epoch), 8);
    b[13] = r.hour;
    b[14] = r.minute;
    policyPut(b + 15, r.window_minutes, 2);
}

bool policyHasEvidence(const uint8_t *b)
{
    const bool schedule_evidence = (b[1] & 3u) == 1u &&
        (policyGet(b + 10, 8) != UINT64_MAX ||
        policyGet(b + 18, 8) != UINT64_MAX || policyGet(b + 26, 8) != UINT64_MAX ||
        policyGet(b + 34, 4) != 0u);
    return (b[1] & 12u) != 0u || schedule_evidence || policyGet(b + 38, 8) != 0u ||
        policyGet(b + 50, 8) != 0u || b[62] != IRR_MOISTURE_IDLE || b[79] != 0u;
}

/* A fresh claim-free scheduler shares the full bounded window-span predicate,
 * independent of occurrence claims. Even multi-day windows remain eligible. */
/**
 * @brief Test whether a recurrence window is open at @p now_epoch.
 */
bool window_open_for(const irr_recurrence_t *r, int64_t now_epoch,
                      int64_t *open_epoch, int64_t *close_epoch)
{
    irr_scheduler_t gate;
    irr_scheduler_init(&gate, r);
    return irr_scheduler_due(&gate, now_epoch, open_epoch, close_epoch);
}

/**
 * @brief Convert a civil window-close epoch into a monotonic close instant.
 *
 * Trims one whole second to avoid inventing a subsecond clock phase; returns
 * @p now_us when the window is not in the future.
 *
 */
irr_time_us window_close_at(int64_t close_epoch, int64_t epoch_s, irr_time_us now_us)
{
    if (epoch_s < 0 || close_epoch <= epoch_s) return now_us;
    /* epoch_s is whole seconds: trim one second rather than inventing a
     * subsecond clock phase and granting permission past the civil close. */
    int64_t remaining = close_epoch - epoch_s - 1;
    if (remaining <= 0 || remaining > INT64_MAX / INT64_C(1000000)) return now_us;
    irr_time_us close = irr_time_add_us(now_us, remaining * INT64_C(1000000));
    return close == IRR_TIME_NEVER ? now_us : close;
}

} // namespace

/**
 * @brief Construct a loop over the given coordinators.
 */
WateringLoop::WateringLoop(CommissioningCoordinator &cc, DeviceSupervisor &sup,
                           WateringCoordinator &wc)
    : cc_(cc), sup_(sup), wc_(wc)
{
    wc_.setAdmissionBarrier(admissionPolicy, this);
}

bool WateringLoop::persistPolicy(size_t index, const EntryState &st)
{
    auto *store = wc_.operationStore();
    if (store == nullptr) return true; /* standalone primitive harness */
    uint8_t bytes[kPolicyBytes]{};
    const auto &e = entries_[index];
    bytes[0] = 2u;
    bytes[1] = static_cast<uint8_t>((e.schedule_enabled ? 1u : 0u) |
        (e.moisture_enabled ? 2u : 0u) | (st.evaluated ? 4u : 0u) |
        (st.scheduler.scan_incomplete ? 8u : 0u));
    policyPut(bytes + 2, e.zone_id, 8);
    policyPut(bytes + 10, static_cast<uint64_t>(st.scheduler.last_claimed_epoch), 8);
    policyPut(bytes + 18, static_cast<uint64_t>(st.scheduler.scanned_through_epoch), 8);
    policyPut(bytes + 26, static_cast<uint64_t>(st.scheduler.pending_claim_epoch), 8);
    policyPut(bytes + 34, st.scheduler.missed_count, 4);
    const auto &m = st.moisture;
    policyPut(bytes + 38, m.reserved_ul, 8);
    policyPut(bytes + 46, m.doses_reserved, 4);
    policyPut(bytes + 50, m.campaign_ul, 8);
    policyPut(bytes + 58, m.campaign_doses, 4);
    bytes[62] = static_cast<uint8_t>(m.state);
    policyPut(bytes + 63, static_cast<uint64_t>(m.soak_duration_us), 8);
    policyPut(bytes + 71, static_cast<uint64_t>(m.warmup_duration_us), 8);
    bytes[79] = m.limit_pending ? 1u : 0u;
    if (e.schedule_enabled) policyRecurrence(bytes + 80, e.schedule);
    if (irr_operation_store_append_policy(store, bytes, sizeof(bytes)) == IRR_OPERATION_STORE_OK) {
        std::memcpy(retained_policy_[index], bytes, sizeof(bytes));
        return true;
    }
    policy_ready_ = false;
    irr_operation_store_suspend_run(store);
    return false;
}

static bool policyStructure(const uint8_t *b, uint8_t len)
{
    if (b == nullptr || !((len == WateringLoop::kPolicyV1Bytes && b[0] == 1u) ||
        (len == kPolicyBytes && b[0] == 2u)) || (b[1] & 0xf0u) != 0u ||
        !irr_zone_id_valid(policyGet(b + 2, 8)) || b[62] > IRR_MOISTURE_LIMIT_REACHED ||
        b[79] > 1u || policyGet(b + 63, 8) >= static_cast<uint64_t>(IRR_TIME_NEVER) ||
        policyGet(b + 71, 8) >= static_cast<uint64_t>(IRR_TIME_NEVER)) return false;
    for (unsigned off = 10u; off <= 26u; off += 8u) {
        uint64_t value = policyGet(b + off, 8);
        if (value > static_cast<uint64_t>(INT64_MAX) && value != UINT64_MAX) return false;
    }
    const uint64_t reserved = policyGet(b + 38, 8), campaign = policyGet(b + 50, 8);
    const uint64_t doses = policyGet(b + 46, 4), campaign_doses = policyGet(b + 58, 4);
    if (reserved == UINT64_MAX || campaign == UINT64_MAX || doses == UINT32_MAX ||
        campaign_doses == UINT32_MAX || reserved < doses || campaign < campaign_doses ||
        ((reserved == 0u) != (doses == 0u)) ||
        ((campaign == 0u) != (campaign_doses == 0u)) ||
        (b[62] == IRR_MOISTURE_AWAITING_SOAK && campaign == 0u)) return false;
    if (b[0] == 2u) {
        if (b[97] != 0u) return false;
        if ((b[1] & 1u) != 0u) {
            irr_recurrence_t r{};
            r.kind = static_cast<irr_recur_kind_t>(b[80]); r.weekday_mask = b[81];
            r.n_days = static_cast<uint16_t>(policyGet(b + 82, 2)); r.day_of_month = b[84];
            r.anchor_epoch = static_cast<int64_t>(policyGet(b + 85, 8));
            r.hour = b[93]; r.minute = b[94];
            r.window_minutes = static_cast<uint16_t>(policyGet(b + 95, 2));
            if (!irr_recurrence_valid(&r)) return false;
        } else {
            for (unsigned i = 80; i < 97; ++i) if (b[i] != 0u) return false;
        }
    }
    return true;
}

bool WateringLoop::policyRecord(void *ctx, const uint8_t *b, uint8_t len, bool apply)
{
    if (!policyStructure(b, len)) return false;
    if (!apply) return true;
    if (ctx == nullptr) return false;
    auto &loop = *static_cast<WateringLoop *>(ctx);
    for (size_t i = 0; i < loop.count_; ++i) {
        const auto &e = loop.entries_[i];
        if (e.zone_id != policyGet(b + 2, 8)) continue;
        /* Unevaluated historical modes have no exclusions to restore. */
        if (!policyHasEvidence(b) && (e.schedule_enabled != ((b[1] & 1u) != 0u) ||
            e.moisture_enabled != ((b[1] & 2u) != 0u))) continue;
        EntryState st{};
        if (!restorePolicy(e, b, loop.policy_recovery_now_, st)) {
            loop.policy_ready_ = false;
            return false;
        }
        loop.states_[i] = st;
        std::memset(loop.retained_policy_[i], 0, kPolicyBytes);
        std::memcpy(loop.retained_policy_[i], b, len);
    }
    return true;
}

bool WateringLoop::restorePolicy(const WateringEntry &e, const uint8_t *b,
                                 irr_time_us now_us, EntryState &st)
{
        if (e.schedule_enabled != ((b[1] & 1u) != 0u) ||
            e.moisture_enabled != ((b[1] & 2u) != 0u)) return !policyHasEvidence(b);
        if (b[0] == 2u && e.schedule_enabled) {
            uint8_t recurrence[17]{};
            policyRecurrence(recurrence, e.schedule);
            if (std::memcmp(recurrence, b + 80, sizeof(recurrence)) != 0 &&
                policyHasEvidence(b)) return false;
        }
        st.evaluated = (b[1] & 4u) != 0u;
        if (e.schedule_enabled && !e.moisture_enabled) {
            irr_scheduler_init(&st.scheduler, &e.schedule);
            st.scheduler.last_claimed_epoch = static_cast<int64_t>(policyGet(b + 10, 8));
            st.scheduler.scanned_through_epoch = static_cast<int64_t>(policyGet(b + 18, 8));
            st.scheduler.pending_claim_epoch = static_cast<int64_t>(policyGet(b + 26, 8));
            st.scheduler.missed_count = static_cast<uint32_t>(policyGet(b + 34, 4));
            st.scheduler.scan_incomplete = (b[1] & 8u) != 0u;
            if (b[0] == 1u) {
                /* v1 has no recurrence binding. Import timestamps as opaque
                 * exclusion barriers, never as occurrences of the loaded rule.
                 * This may skip an unclaimed overlapping legacy window; it
                 * cannot reopen anything at/before the durable scan frontier. */
                int64_t barrier = st.scheduler.scanned_through_epoch;
                if (st.scheduler.last_claimed_epoch > barrier) barrier = st.scheduler.last_claimed_epoch;
                if (st.scheduler.pending_claim_epoch > barrier) barrier = st.scheduler.pending_claim_epoch;
                st.scheduler.last_claimed_epoch = barrier;
                st.scheduler.pending_claim_epoch = -1;
            }
        }
        if (e.moisture_enabled) {
            irr_moisture_init(&st.moisture, &e.moisture);
            irr_moisture_recovery_t recovery{};
            recovery.reserved_ul = policyGet(b + 38, 8);
            recovery.doses_reserved = static_cast<uint32_t>(policyGet(b + 46, 4));
            recovery.campaign_ul = policyGet(b + 50, 8);
            recovery.campaign_doses = static_cast<uint32_t>(policyGet(b + 58, 4));
            recovery.state = static_cast<irr_moisture_state_t>(b[62]);
            recovery.soak_duration_us = static_cast<irr_time_us>(policyGet(b + 63, 8));
            recovery.warmup_duration_us = static_cast<irr_time_us>(policyGet(b + 71, 8));
            recovery.limit_pending = b[79] != 0u;
            if (!irr_moisture_restore(&st.moisture, &recovery, now_us)) return false;
        }
    return true;
}

bool WateringLoop::validatePolicy(void *ctx, const uint8_t *b, uint8_t len, bool apply)
{
    if (apply || ctx == nullptr || !policyStructure(b, len)) return false;
    const auto &workspace = *static_cast<const PolicyValidationWorkspace *>(ctx);
    if (workspace.count > kMaxEntries) return false;
    for (uint32_t i = 0; i < workspace.count; ++i) {
        const auto &e = workspace.entries[i];
        if (e.zone_id != policyGet(b + 2, 8)) continue;
        EntryState scratch{};
        if (!restorePolicy(e, b, 0, scratch)) return false;
    }
    return true;
}

irr_operation_store_policy_fn WateringLoop::policyValidationCodec() noexcept
{
    return validatePolicy;
}

bool WateringLoop::recoverPolicy(irr_time_us now_us)
{
    if (wc_.active() || wc_.hasQueuedWork()) return false;
    policy_ready_ = false;
    if (now_us < 0 || now_us == IRR_TIME_NEVER) return false;
    policy_recovery_now_ = now_us;
    auto *store = wc_.operationStore();
    policy_ready_ = store == nullptr ||
        irr_operation_store_visit_policy(store) == IRR_OPERATION_STORE_OK;
    return policy_ready_;
}

bool WateringLoop::pendingPolicy() const
{
    if (prepared_ || !policy_ready_) return true;
    for (size_t i = 0; i < count_; ++i)
        if (states_[i].moisture_pending != IRR_OPERATION_ID_NONE ||
            states_[i].moisture_terminal_observed) return true;
    return false;
}

bool WateringLoop::retainedPolicyDigest(uint8_t digest[32]) const
{
    if (digest == nullptr || !policy_ready_) return false;
    irr_sha256_ctx_t hash;
    irr_sha256_init(&hash);
    const uint8_t domain[] = {'I','R','R','-','P','O','L','I','C','Y',1};
    irr_sha256_update(&hash, domain, sizeof(domain));
    uint8_t count[4];
    policyPut(count, count_, sizeof(count));
    irr_sha256_update(&hash, count, sizeof(count));
    irr_zone_id_t previous = 0;
    for (size_t n = 0; n < count_; ++n) {
        size_t selected = count_;
        for (size_t i = 0; i < count_; ++i)
            if (entries_[i].zone_id > previous && (selected == count_ ||
                entries_[i].zone_id < entries_[selected].zone_id)) selected = i;
        if (selected == count_ || (retained_policy_[selected][0] != 1u &&
            retained_policy_[selected][0] != 2u)) return false;
        previous = entries_[selected].zone_id;
        if (policyGet(retained_policy_[selected] + 2, 8) != previous) return false;
        /* Explicit versioned fields, no raw object bytes or journal sequence. */
        irr_sha256_update(&hash, retained_policy_[selected], policyLength(retained_policy_[selected]));
    }
    irr_sha256_final(&hash, digest);
    return true;
}

bool WateringLoop::flushCleanPolicy(irr_time_us now_us, uint8_t digest[32])
{
    trackPending(now_us);
    if (pendingPolicy()) return false;
    for (size_t i = 0; i < count_; ++i)
        if (!persistPolicy(i, states_[i])) return false;
    return retainedPolicyDigest(digest);
}

bool WateringLoop::checkpointPolicyValid(const irr_operation_store_t &store,
                                         const PolicyValidationWorkspace &workspace)
{
    irr_operation_store_run_state_t run{};
    if (!store.ready || !irr_operation_store_run_state(&store, &run) || !run.closed ||
        run.revoked || workspace.count > kMaxEntries ||
        run.close.policy_count != workspace.count) return false;
    irr_sha256_ctx_t hash;
    irr_sha256_init(&hash);
    const uint8_t domain[] = {'I','R','R','-','P','O','L','I','C','Y',1};
    irr_sha256_update(&hash, domain, sizeof(domain));
    uint8_t count[4];
    policyPut(count, workspace.count, sizeof(count));
    irr_sha256_update(&hash, count, sizeof(count));
    irr_zone_id_t previous = 0;
    for (uint32_t n = 0; n < workspace.count; ++n) {
        size_t selected = workspace.count;
        for (uint32_t i = 0; i < workspace.count; ++i)
            if (workspace.entries[i].zone_id > previous && (selected == workspace.count ||
                workspace.entries[i].zone_id < workspace.entries[selected].zone_id)) selected = i;
        if (selected == workspace.count) return false;
        previous = workspace.entries[selected].zone_id;
        uint8_t latest[kPolicyBytes]{};
        uint32_t offset = 0;
        uint64_t expected = 1;
        while (offset < store.journal.head) {
            uint8_t frame[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
            if (irr_media_read(store.journal.media, store.journal.base_off + offset,
                               frame, IRR_JOURNAL_HEADER_SIZE) != IRR_MEDIA_OK) return false;
            const uint32_t length = IRR_JOURNAL_HEADER_SIZE + frame[11] + IRR_JOURNAL_CRC_SIZE;
            if (frame[11] > IRR_JOURNAL_MAX_PAYLOAD || length > store.journal.head - offset ||
                irr_media_read(store.journal.media, store.journal.base_off + offset,
                               frame, length) != IRR_MEDIA_OK) return false;
            uint64_t sequence;
            uint8_t kind, bytes[IRR_JOURNAL_MAX_PAYLOAD], size;
            if (irr_journal_decode(frame, length, &sequence, &kind, bytes, &size) != length ||
                sequence != expected++) return false;
            if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
                if (!validatePolicy(const_cast<PolicyValidationWorkspace *>(&workspace), bytes, size, false))
                    return false;
                if (policyGet(bytes + 2, 8) == previous) {
                    std::memset(latest, 0, sizeof(latest));
                    std::memcpy(latest, bytes, size);
                }
            }
            offset += length;
        }
        if (latest[0] != 1u && latest[0] != 2u) return false;
        irr_sha256_update(&hash, latest, policyLength(latest));
    }
    uint8_t digest[32];
    return irr_sha256_final(&hash, digest) &&
        std::memcmp(digest, run.close.policy_digest, sizeof(digest)) == 0;
}

bool WateringLoop::admissionPolicy(void *ctx, const DeliveryRequest &request,
                                   irr_time_us now_us, uint64_t &reserved_ul)
{
    auto &loop = *static_cast<WateringLoop *>(ctx);
    reserved_ul = 0u;
    if (!loop.policy_ready_ || loop.clean_frozen_) return false;
    for (size_t i = 0; i < loop.count_; ++i) {
        const auto &entry = loop.entries_[i];
        if (entry.destination != request.destination) continue;
        EntryState candidate = loop.states_[i];
        if (request.trigger == IRR_OP_TRIGGER_SCHEDULED && entry.moisture_enabled) return false;
        if (entry.moisture_enabled) {
            if (candidate.moisture_pending != IRR_OPERATION_ID_NONE ||
                !irr_moisture_record_dose(&candidate.moisture, request.volume_ul, now_us))
                return false;
            candidate.evaluated = true;
        } else if (request.trigger == IRR_OP_TRIGGER_SCHEDULED) {
            int64_t open = -1, close = -1;
            if (!entry.schedule_enabled || !loop.scheduled_admission_pending_ ||
                loop.scheduled_admission_now_us_ != now_us ||
                loop.scheduled_admission_.zone_id != entry.zone_id ||
                request.zone_id != entry.zone_id ||
                request.civil_open_epoch_s != loop.scheduled_admission_.local_civil_open_epoch_s ||
                !irr_scheduler_due(&candidate.scheduler, loop.scheduled_admission_epoch_s_, &open, &close) ||
                open != request.civil_open_epoch_s || close != request.civil_close_epoch_s ||
                loop.scheduled_admission_epoch_s_ < open ||
                loop.scheduled_admission_epoch_s_ >= close) return false;
            if (!irr_scheduler_claim(&candidate.scheduler, request.civil_open_epoch_s)) return false;
            candidate.evaluated = true;
        } else return true;
        if (!loop.persistPolicy(i, candidate)) return false;
        loop.states_[i] = candidate;
        /* This is the real moisture bucket debit above, not requested volume
         * relabelled as a shared-tank reservation. Other policies have no debit. */
        if (entry.moisture_enabled) reserved_ul = request.volume_ul;
        return true;
    }
    return !loop.configuration_managed_;
}

/**
 * @brief Add a plan entry.
 *           selected recurrence/moisture config is invalid.
 */
bool WateringLoop::addEntry(const WateringEntry &e)
{
    if (clean_frozen_ || configuration_managed_ || count_ >= kMaxEntries ||
        (e.schedule_enabled && !irr_recurrence_valid(&e.schedule)) ||
        (e.moisture_enabled && (e.moisture_sensor_serial == 0u ||
                              !irr_moisture_config_valid(&e.moisture)))) {
        return false;
    }
    for (size_t i = 0; i < count_; i++) {
        if (entries_[i].destination == e.destination) {
            return false; /* one plan per destination */
        }
    }
    entries_[count_] = e;
    if (e.zone_id == IRR_ZONE_ID_NONE) {
        const auto *binding = cc_.zoneForDestination(e.destination);
        if (binding != nullptr) entries_[count_].zone_id = binding->zone_id;
    }
    if (e.schedule_enabled && !e.moisture_enabled) {
        irr_scheduler_init(&states_[count_].scheduler, &entries_[count_].schedule);
    }
    if (e.moisture_enabled) {
        irr_moisture_init(&states_[count_].moisture, &entries_[count_].moisture);
    }
    count_++;
    return true;
}

bool WateringLoop::prepareConfiguration(irr_zone_id_t id, const WateringEntry *e,
                                         irr_time_us now_us)
{
    prepared_ = false;
    if (clean_frozen_ || !irr_zone_id_valid(id) || now_us < 0 || now_us == IRR_TIME_NEVER ||
        wc_.active() || wc_.hasQueuedWork()) return false;
    size_t index = count_;
    for (size_t i = 0; i < count_; ++i) {
        if (entries_[i].zone_id == id) index = i;
        else if (e != nullptr && entries_[i].destination == e->destination) return false;
    }
    if ((index == count_ && (e == nullptr || count_ == kMaxEntries)) ||
        (index < count_ && states_[index].moisture_pending != IRR_OPERATION_ID_NONE))
        return false;
    EntryState next{};
    if (index < count_) next = states_[index];
    if (e == nullptr) {
        if (entries_[index].schedule_enabled && next.evaluated) return false;
        /* A removed moisture context must not erase outstanding budgets/soak. */
        if (entries_[index].moisture_enabled &&
            (next.evaluated || next.moisture.reserved_ul != 0u ||
             next.moisture.campaign_ul != 0u)) return false;
    } else {
        if (e->zone_id != id || e->destination < 0 || e->destination >= kMaxDestinations ||
            e->volume_ul > e->volume_limit_ul ||
            (e->schedule_enabled && !irr_recurrence_valid(&e->schedule)) ||
            (e->moisture_enabled && (e->moisture_sensor_serial == 0u ||
                                    !irr_moisture_config_valid(&e->moisture)))) return false;
        bool structural = index == count_;
        if (index < count_) {
            const WateringEntry &old = entries_[index];
            const irr_recurrence_t &a = old.schedule, &b = e->schedule;
            structural = old.destination != e->destination || old.pc_serial != e->pc_serial ||
                old.vc_serial != e->vc_serial || old.valve_index != e->valve_index ||
                old.network != e->network || old.schedule_enabled != e->schedule_enabled ||
                old.moisture_enabled != e->moisture_enabled ||
                old.moisture_sensor_serial != e->moisture_sensor_serial ||
                a.kind != b.kind || a.weekday_mask != b.weekday_mask || a.n_days != b.n_days ||
                a.day_of_month != b.day_of_month || a.anchor_epoch != b.anchor_epoch ||
                a.hour != b.hour || a.minute != b.minute || a.window_minutes != b.window_minutes;
            if (structural && next.evaluated) return false;
            if (configuration_managed_ && old.moisture_enabled && e->moisture_enabled &&
                (next.evaluated || next.moisture.reserved_ul != 0u ||
                 next.moisture.campaign_ul != 0u || next.moisture.state != IRR_MOISTURE_IDLE)) {
                const auto &a_cfg = old.moisture, &b_cfg = e->moisture;
                /* Config and policy have separate durable records. Until their
                 * transaction is qualified, never acknowledge edits that can
                 * create RAM-only longer timing bounds or sticky limit evidence. */
                if (a_cfg.daily_cap_ul != b_cfg.daily_cap_ul ||
                    a_cfg.campaign_cap_ul != b_cfg.campaign_cap_ul ||
                    a_cfg.max_campaign_doses != b_cfg.max_campaign_doses ||
                    a_cfg.soak_minutes != b_cfg.soak_minutes ||
                    a_cfg.sensor_warmup_us != b_cfg.sensor_warmup_us ||
                    a_cfg.max_sample_age_us != b_cfg.max_sample_age_us ||
                    a_cfg.dry_threshold_permille != b_cfg.dry_threshold_permille ||
                    a_cfg.wet_threshold_permille != b_cfg.wet_threshold_permille) return false;
            }
        }
        if (structural) {
            next = EntryState{};
            if (e->schedule_enabled && !e->moisture_enabled)
                irr_scheduler_init(&next.scheduler, &e->schedule);
            if (e->moisture_enabled) irr_moisture_init(&next.moisture, &e->moisture);
        } else if (e->moisture_enabled &&
                   !irr_moisture_reconfigure(&next.moisture, &e->moisture, now_us)) return false;
        prepared_entry_ = *e;
    }
    prepared_index_ = index;
    prepared_state_ = next;
    prepared_delete_ = e == nullptr;
    prepared_ = true;
    return true;
}

void WateringLoop::applyPreparedConfiguration()
{
    if (!prepared_) return;
    if (prepared_delete_) {
        --count_;
        entries_[prepared_index_] = entries_[count_];
        states_[prepared_index_] = states_[count_];
        std::memcpy(retained_policy_[prepared_index_], retained_policy_[count_], kPolicyBytes);
    } else {
        entries_[prepared_index_] = prepared_entry_;
        states_[prepared_index_] = prepared_state_;
        if (prepared_index_ == count_) ++count_;
    }
    prepared_ = false;
}

/**
 * @brief Read-only recurrence preview for one plan entry.
 */
bool WateringLoop::nextScheduledOccurrence(size_t index, int64_t from_epoch,
                                            int64_t *occurrence_epoch,
                                            int64_t *window_close) const
{
    return index < count_ && entries_[index].schedule_enabled &&
        !entries_[index].moisture_enabled &&
        irr_scheduler_next(&states_[index].scheduler, from_epoch,
                             occurrence_epoch, window_close);
}

/**
 * @brief Change an entry's moisture parameters.
 */
bool WateringLoop::reconfigureMoisture(size_t index, const irr_moisture_config_t &cfg,
                                       irr_time_us now_us)
{
    if (clean_frozen_ || configuration_managed_ || index >= count_ || !entries_[index].moisture_enabled ||
        states_[index].moisture_pending != IRR_OPERATION_ID_NONE) return false;
    irr_moisture_t candidate = states_[index].moisture;
    if (!irr_moisture_reconfigure(&candidate, &cfg, now_us)) return false;
    states_[index].moisture = candidate;
    entries_[index].moisture = cfg;
    return true;
}

/**
 * @brief Re-arm moisture policy for an entry.
 */
bool WateringLoop::rearmMoisture(size_t index, irr_time_us now_us)
{
    if (clean_frozen_ || index >= count_ || !entries_[index].moisture_enabled ||
        states_[index].moisture_pending != IRR_OPERATION_ID_NONE ||
        wc_.active() || wc_.hasQueuedWork()) return false;
    EntryState candidate = states_[index];
    if (!irr_moisture_rearm(&candidate.moisture, now_us) || !persistPolicy(index, candidate))
        return false;
    states_[index] = candidate;
    return true;
}

/**
 * @brief Read an entry's moisture state.
 */
bool WateringLoop::moistureState(size_t index, irr_moisture_t &out) const
{
    if (index >= count_ || !entries_[index].moisture_enabled) return false;
    out = states_[index].moisture;
    return true;
}

/**
 * @brief Queue a manual one-shot delivery.
 */
bool WateringLoop::manualDeliver(int destination, uint32_t vc_serial,
                                 uint32_t pc_serial, uint8_t valve_index,
                                 uint64_t volume_ul, irr_time_us deadline_us,
                                 irr_time_us permit_us, irr_time_us now_us)
{
    DeliveryRequest r;
    if (configuration_managed_) {
        if (!configuration_authority_ready_ || now_us < 0 || now_us == IRR_TIME_NEVER)
            return false;
        const WateringEntry *entry = nullptr;
        for (size_t i = 0; i < count_; ++i)
            if (entries_[i].destination == destination) entry = &entries_[i];
        if (entry == nullptr || entry->pc_serial != pc_serial || entry->vc_serial != vc_serial ||
            entry->valve_index != valve_index || entry->deadline_us <= 0 ||
            volume_ul == 0 || volume_ul > entry->volume_limit_ul ||
            deadline_us <= now_us || deadline_us - now_us > entry->deadline_us)
            return false;
        r.zone_id = entry->zone_id;
        r.expected_config_revision = entry->config_revision;
        r.permit_until_deadline = true;
    }
    r.destination = destination;
    r.vc_serial = vc_serial;
    r.pc_serial = pc_serial;
    r.valve_index = valve_index;
    r.volume_ul = volume_ul;
    r.deadline = deadline_us;
    r.pc_permit_us = permit_us;
    r.trigger = IRR_OP_TRIGGER_MANUAL;
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    if (!wc_.enqueue(r, now_us, &id)) return false;
    for (size_t i = 0; i < count_; ++i)
        if (entries_[i].destination == destination && entries_[i].moisture_enabled)
            states_[i].moisture_pending = id;
    return true;
}

/**
 * @brief Build a delivery request for an entry and enqueue it.
 */
bool WateringLoop::enqueueEntry(const WateringEntry &e, uint64_t volume_ul,
                                irr_operation_trigger_t trigger,
                                irr_time_us now_us, irr_operation_id_t *admitted_id,
                                irr_time_us window_close_us, int64_t civil_open_epoch_s,
                                int64_t civil_close_epoch_s)
{
    if (volume_ul == 0u || volume_ul > e.volume_limit_ul) return false;
    DeliveryRequest r;
    r.destination = e.destination;
    r.zone_id = e.zone_id;
    r.expected_config_revision = e.config_revision;
    r.vc_serial = e.vc_serial;
    r.pc_serial = e.pc_serial;
    r.valve_index = e.valve_index;
    r.volume_ul = volume_ul;
    r.deadline = irr_time_add_us(now_us, e.deadline_us);
    r.pc_permit_us = e.permit_us;
    r.permit_until_deadline = configuration_managed_;
    r.trigger = trigger;
    r.window_start_us = window_close_us == IRR_TIME_NEVER ? IRR_TIME_NEVER : now_us;
    r.window_close_us = window_close_us;
    r.civil_open_epoch_s = civil_open_epoch_s;
    r.civil_close_epoch_s = civil_close_epoch_s;
    scheduled_admission_pending_ = trigger == IRR_OP_TRIGGER_SCHEDULED;
    scheduled_admission_ = {e.zone_id, civil_open_epoch_s};
    scheduled_admission_now_us_ = now_us;
    const bool admitted = wc_.enqueue(r, now_us, admitted_id);
    scheduled_admission_pending_ = false;
    return admitted;
}

/**
 * @brief Maintain admitted moisture work independently of calendar eligibility.
 */
void WateringLoop::trackPending(irr_time_us now_us)
{
    for (size_t i = 0; i < count_; ++i) {
        EntryState &st = states_[i];

        if (st.moisture_pending == IRR_OPERATION_ID_NONE) continue;
        auto *store = wc_.operationStore();
        if (store != nullptr) {
            irr_operation_store_entry_t terminal{};
            const bool found = store->ready &&
                (irr_operation_store_get(store, st.moisture_pending, &terminal) ||
                 irr_operation_store_find_id(store, st.moisture_pending, &terminal) ==
                     IRR_OPERATION_STORE_OK);
            if (found && terminal.terminal_committed &&
                terminal.view.phase == IRR_OP_PHASE_TERMINAL)
                st.moisture_terminal_observed = true;
        } else if (wc_.phase() == DeliveryPhase::Done &&
                   wc_.current().operation_id == st.moisture_pending) {
            st.moisture_terminal_observed = true;
        }
        if (!irr_moisture_hold(&st.moisture, now_us)) continue;
        if (st.moisture_terminal_observed) {
            st.moisture_pending = IRR_OPERATION_ID_NONE;
            st.moisture_terminal_observed = false;
        }
    }
}

/**
 * @brief Advance one step: evaluate, enqueue, then step the coordinator.
 */
WcCommand WateringLoop::step(irr_time_us now_us, int64_t epoch_s,
                             const WateringCoordinator::Feedback &fb,
                             MoistureSampleFn moisture_fn, void *moisture_ctx)
{
    trackPending(now_us);
    if (!policy_ready_ || !automatic_admission_enabled_ ||
        (configuration_managed_ && !configuration_authority_ready_))
        return wc_.step(now_us, fb, epoch_s);
    if (now_us < 0 || now_us == IRR_TIME_NEVER || now_us < last_policy_step_us_)
        return wc_.step(now_us, fb, epoch_s);
    last_policy_step_us_ = now_us;
    scheduled_admission_epoch_s_ = epoch_s;
    for (size_t i = 0; i < count_; i++) {
        WateringEntry &e = entries_[i];
        EntryState &st = states_[i];

        /* Queue feasibility precedes the durable policy barrier. Once the
         * barrier commits, a failed ADMIT/crash must not reopen the occurrence. */
        if (e.schedule_enabled && !e.moisture_enabled) {
            if (epoch_s < 0 || epoch_s < st.scheduler.scanned_through_epoch) continue;
            const bool first_evaluation = !st.evaluated;
            st.evaluated = true;
            const auto before = st.scheduler;
            irr_scheduler_advance(&st.scheduler, epoch_s);
            int64_t previous_open = -1, next_open = -1;
            const bool previous_available = irr_scheduler_next(&before, 0, &previous_open, nullptr);
            const bool next_available = irr_scheduler_next(&st.scheduler, 0, &next_open, nullptr);
            /* A scan frontier only excludes occurrences as their windows close.
             * Persist first evaluation and exclusion transitions, not every second.
             * Claim barriers still persist the full current scan before ADMIT. */
            if ((first_evaluation ||
                 previous_available != next_available || previous_open != next_open ||
                 before.pending_claim_epoch != st.scheduler.pending_claim_epoch ||
                 before.missed_count != st.scheduler.missed_count ||
                 before.scan_incomplete != st.scheduler.scan_incomplete) &&
                !persistPolicy(i, st)) break;
            int64_t occ = 0;
            int64_t close = 0;
            if (irr_scheduler_due(&st.scheduler, epoch_s, &occ, &close) &&
                 enqueueEntry(e, e.volume_ul, IRR_OP_TRIGGER_SCHEDULED,
                              now_us, nullptr, window_close_at(close, epoch_s, now_us),
                              occ, close)) {
                schedules_claimed_++;
            }
        }

        /* Moisture-driven: each entry evaluates its own zone's sample via the
         * per-VC source; the watering window is derived from the entry's own
         * schedule (or always open for a moisture-only entry). */
        if (e.moisture_enabled && st.moisture_pending == IRR_OPERATION_ID_NONE &&
            moisture_fn != nullptr) {
            st.evaluated = true;
            irr_telemetry_t m{};
            m.quality = IRR_QUALITY_UNSUPPORTED;
            moisture_fn(moisture_ctx, e.moisture_sensor_serial, now_us, &m);
            irr_moisture_inputs_t in;
            in.moisture = m;
            in.now_us = now_us;
            int64_t open_epoch = 0, close_epoch = 0;
            in.window_open = !e.schedule_enabled ||
                window_open_for(&e.schedule, epoch_s, &open_epoch, &close_epoch);
            irr_time_us close_us = IRR_TIME_NEVER;
            if (in.window_open && e.schedule_enabled) {
                close_us = window_close_at(close_epoch, epoch_s, now_us);
                in.window_open = close_us > now_us;
            }
            irr_moisture_outputs_t out;
            const auto before = st.moisture;
            irr_moisture_update(&st.moisture, &in, &out);
            if ((before.state != st.moisture.state ||
                 before.reserved_ul != st.moisture.reserved_ul ||
                 before.doses_reserved != st.moisture.doses_reserved ||
                 before.campaign_ul != st.moisture.campaign_ul ||
                 before.campaign_doses != st.moisture.campaign_doses ||
                 before.soak_duration_us != st.moisture.soak_duration_us ||
                 before.warmup_duration_us != st.moisture.warmup_duration_us ||
                 before.limit_pending != st.moisture.limit_pending) &&
                !persistPolicy(i, st)) break;
            irr_operation_id_t id = IRR_OPERATION_ID_NONE;
            if (out.dose_now &&
                enqueueEntry(e, out.dose_ul, IRR_OP_TRIGGER_MOISTURE,
                              now_us, &id, close_us, open_epoch, close_epoch)) {
                st.moisture_pending = id;
                doses_released_++;
            }
        }
    }

    if (!policy_ready_) wc_.abortAll(now_us);
    return wc_.step(now_us, fb, epoch_s);
}

} // namespace wc
} // namespace irr

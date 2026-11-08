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
_Static_assert(IRR_OP_STORE_DISPATCH_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "DISPATCH_INTENT payload exceeds journal capacity");
_Static_assert(IRR_OP_STORE_TERMINAL_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "TERMINAL payload exceeds journal capacity");
_Static_assert(IRR_OPERATION_STORE_ACTIVE_CAPACITY <= IRR_OPERATION_STORE_SLOTS,
               "active capacity exceeds store slots");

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
    if (!legacy && (payload[0] != IRR_OPERATION_STORE_SCHEMA_VERSION ||
                    len != IRR_OP_STORE_ADMIT_SIZE)) return false;
    memset(admission, 0, sizeof(*admission));
    irr_operation_request_t *request = &admission->request;
    request->trigger = (irr_operation_trigger_t)payload[1];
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
    result->id = get_u64(payload + 1);
    result->outcome = (irr_operation_outcome_t)payload[9];
    result->rejection = (irr_operation_rejection_t)payload[10];
    result->isolation_quality = payload[11];
    result->common_meter_ul = get_u64(payload + 12);
    result->estimated_destination_ul = get_u64(payload + 20);
    result->uncertain_ul = get_u64(payload + 28);
    result->finished_us = get_time(payload + 36);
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
    entry->view.id = id;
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
        return true;
    }
    if (payload[0] == 1u && entry->binding_known) return false;
    if (payload[0] != 1u && (now_us < entry->view.accepted_us ||
        now_us >= entry->request.expiry_us || !inside_window(&entry->request, now_us))) return false;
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

/** @brief Scan and strictly validate every journal record in order. */
static irr_operation_store_status_t scan_records(irr_operation_store_t *store)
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
        if (store->identity_required && !store->identity_seen &&
            kind != IRR_JOURNAL_KIND_OP_IDENTITY) return IRR_OPERATION_STORE_ERR_IDENTITY;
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
            ok = apply_admit(store, payload, payload_len, &max_id);
            break;
        case IRR_JOURNAL_KIND_BOOT_RUN_GUARD:
            if (!store->identity_seen || store->run_guard_id != 0u ||
                off != IRR_JOURNAL_HEADER_SIZE + IRR_OP_STORE_IDENTITY_SIZE + IRR_JOURNAL_CRC_SIZE ||
                payload_len != IRR_OP_STORE_RUN_GUARD_SIZE || payload[0] != 1u ||
                get_u64(payload + 1) != sequence || !time_is_valid(get_time(payload + 9)))
                return IRR_OPERATION_STORE_ERR_CORRUPT;
            store->run_guard_id = sequence;
            ok = true;
            break;
        case IRR_JOURNAL_KIND_OP_DISPATCH_INTENT:
            ok = apply_dispatch(store, payload, payload_len);
            break;
        case IRR_JOURNAL_KIND_OP_TERMINAL:
            ok = apply_terminal(store, payload, payload_len);
            break;
        default:
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        }
        if (!ok) {
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        }
        off += record_size;
    }

    if (off != store->journal.head) {
        return IRR_OPERATION_STORE_ERR_CORRUPT;
    }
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
    memset(&store->expected_identity, 0, sizeof(store->expected_identity));
    store->ready = false;
    store->status = IRR_OPERATION_STORE_ERR_NOT_RECOVERED;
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

/** @brief Make an explicit first-run claim on an identity-only journal. */
irr_operation_store_status_t irr_operation_store_open_run_guard(
    irr_operation_store_t *store, irr_time_us now_us, uint64_t *out_run_id)
{
    if (store == NULL || !time_is_valid(now_us)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready) return store->status;
    if (!store->run_guard_required || !store->identity_required || !store->identity_seen ||
        store->run_guard_id != 0u || store->run_guard_revoked || store->journal.count != 1u ||
        irr_operation_store_recovery_required(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    uint64_t run_id = store->journal.next_seq;
    if (run_id == 0u || run_id == UINT64_MAX) return IRR_OPERATION_STORE_ERR_EXHAUSTED;
    uint8_t payload[IRR_OP_STORE_RUN_GUARD_SIZE];
    payload[0] = 1u;
    put_u64(payload + 1, run_id);
    put_time(payload + 9, now_us);
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_BOOT_RUN_GUARD,
                            payload, sizeof(payload)) == 0u) return append_failure(store);
    store->run_guard_id = run_id;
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
    if (store->identity_required && !irr_operation_store_identity_valid(&store->expected_identity)) {
        store->status = IRR_OPERATION_STORE_ERR_IDENTITY;
        return 0u;
    }

    (void)irr_journal_recover(&store->journal);
    if (!store->journal.ready) {
        store->status = map_journal_status(store->journal.status);
        return 0u;
    }

    irr_operation_store_status_t scan = scan_records(store);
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
    if (irr_operation_store_control_suspended(store)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    /* Terminal classification is not proof that physical state or unknown
     * water was reconciled. History-derived recovery survives result eviction. */
    if (irr_operation_store_recovery_required(store)) {
        store->status = IRR_OPERATION_STORE_ERR_STATE;
        return store->status;
    }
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

    uint32_t slot = find_free_slot(store);
    uint32_t evict = IRR_OPERATION_STORE_SLOTS;
    if (slot == IRR_OPERATION_STORE_SLOTS) {
        evict = find_oldest_terminal_slot(store);
        if (evict == IRR_OPERATION_STORE_SLOTS) {
            store->status = IRR_OPERATION_STORE_ERR_FULL;
            return store->status;
        }
    }

    uint8_t payload[IRR_OP_STORE_ADMIT_SIZE];
    if (encode_admit(payload, admission, id, now_us) != IRR_OP_STORE_ADMIT_SIZE) {
        store->status = IRR_OPERATION_STORE_ERR_ARGUMENT;
        return store->status;
    }
    if (irr_journal_append(&store->journal, IRR_JOURNAL_KIND_OP_ADMIT, payload,
                           (uint8_t)IRR_OP_STORE_ADMIT_SIZE) == 0u) {
        return append_failure(store);
    }

    if (slot == IRR_OPERATION_STORE_SLOTS) {
        slot = evict;
        memset(&store->entries[slot], 0, sizeof(store->entries[slot]));
    }
    irr_operation_store_entry_t *entry = &store->entries[slot];
    entry->request = *request;
    entry->binding = admission->binding;
    entry->binding_known = true;
    entry->view.id = id;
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
        return append_failure(store);
    }

    entry->dispatch_intent = true;
    entry->dispatch_intent_us = now_us;
    entry->view.phase = phase;
    store->status = IRR_OPERATION_STORE_OK;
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

    uint8_t payload[IRR_OP_STORE_TERMINAL_SIZE];
    bool recovered_terminal = entry->recovery == IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH;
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

/** @brief Number of active operations. */
uint32_t irr_operation_store_active_count(const irr_operation_store_t *store)
{
    return store == NULL ? 0u : store->active_count;
}

/**
 * @file config_service.c
 * @brief Implementation of the durable zone-configuration owner (see
 *        config_service.h).
 *
 * @req FLS-T-009
 */

#include "shared/data/config_service.h"

#include <string.h>

/** @brief Configuration payload size. */
#define SIZE IRR_CONFIG_SERVICE_PAYLOAD_SIZE
#define SIZE_V3 IRR_CONFIG_SERVICE_MANUAL_PAYLOAD_SIZE
#define SIZE_V4 IRR_CONFIG_SERVICE_SCHEDULE_PAYLOAD_SIZE
#define SIZE_V5 IRR_CONFIG_SERVICE_CALIBRATION_PAYLOAD_SIZE
#define SIZE_V6 IRR_CONFIG_SERVICE_ELAPSED_PAYLOAD_SIZE
_Static_assert(SIZE_V6 <= IRR_JOURNAL_MAX_PAYLOAD, "configuration fits journal");

/** @brief Whole-configuration transaction COMMIT payload layout.
 *  0 version; 1..4 first stage offset; 5..8 stage count; 9..16 base revision;
 *  17..24 committed revision. All integers are little endian. */
#define TXN_COMMIT_VERSION 1u
#define TXN_COMMIT_PAYLOAD_SIZE 25u
#define TXN_COMMIT_RECORD_SIZE \
    (IRR_JOURNAL_HEADER_SIZE + TXN_COMMIT_PAYLOAD_SIZE + IRR_JOURNAL_CRC_SIZE)
#define FRAME_CAPACITY \
    (IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE)
_Static_assert(TXN_COMMIT_PAYLOAD_SIZE <= IRR_JOURNAL_MAX_PAYLOAD,
               "transaction commit fits journal");

static uint32_t payload_size(uint8_t version)
{
    return version == 6u ? SIZE_V6 : version == 5u ? SIZE_V5 :
        version == 4u ? SIZE_V4 : version == 3u ? SIZE_V3 : SIZE;
}

/**
 * @brief Store a little-endian fixed-width unsigned value.
 * @param p  Destination.
 * @param v  Value.
 * @param n  Byte width.
 */
static void put(uint8_t *p, uint64_t v, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

/**
 * @brief Load a little-endian fixed-width unsigned value.
 * @param p  Source.
 * @param n  Byte width.
 * @return   Value.
 */
static uint64_t get(const uint8_t *p, unsigned n)
{
    uint64_t v = 0;
    while (n != 0u) { --n; v = (v << 8) | p[n]; }
    return v;
}

/**
 * @brief Index of a zone by ID.
 * @param s   Snapshot.
 * @param id  Zone ID.
 * @return    Index, or -1 when absent.
 */
static int index_of(const irr_config_snapshot_t *s, uint64_t id)
{
    for (uint32_t i = 0; i < s->count; ++i)
        if (s->zones[i].id == id) return (int)i;
    return -1;
}

/**
 * @brief Test whether two zones claim conflicting hydraulic bindings.
 * @param a  First zone.
 * @param b  Second zone.
 * @return   true when the bindings conflict.
 */
static bool binding_conflict(const irr_config_zone_t *a, const irr_config_zone_t *b)
{
    if (a->vc_serial != 0u && a->vc_serial == b->vc_serial) return true;
    return a->pc_serial == b->pc_serial && (a->outlet_mask & b->outlet_mask) != 0u &&
        (a->vc_serial == 0u || b->vc_serial == 0u || a->network != b->network);
}

/**
 * @brief Normalize unused fields so they have no bearing on equality or storage.
 *
 * @param in  Input zone.
 * @param z   Receives the normalized zone.
 * @return    false when the zone is invalid or inconsistent.
 */
static bool normalize_checked(const irr_config_zone_t *in, irr_config_zone_t *z,
                              const char **field, const char **reason, bool enforce_own_source)
{
#define REJECT(f, r) do { *field = (f); *reason = (r); return false; } while (0)
    if (in == NULL || in->id == 0u || in->id == UINT64_MAX ||
        in->pc_serial == 0u || in->outlet > IRR_ZONE_PHYSICAL_OUTLET_MAX ||
        (in->network != IRR_NETWORK_PYRAMID && in->network != IRR_NETWORK_TRUNK) ||
        (in->network == IRR_NETWORK_TRUNK && in->vc_serial == 0u) ||
        (unsigned)in->policy > IRR_CONFIG_MOISTURE ||
        (unsigned)in->basis > IRR_CONFIG_PER_PLANT ||
        (unsigned)in->recurrence.kind > IRR_RECUR_MONTHLY ||
        in->soil_calibration_revision == UINT32_MAX ||
        in->plant_count < 1u ||
        (in->network == IRR_NETWORK_PYRAMID &&
         (in->plant_count & (in->plant_count - 1u)) != 0u)) REJECT("zone", "invalid_identity_or_shape");
    memset(z, 0, sizeof(*z));
    z->id = in->id; z->pc_serial = in->pc_serial; z->vc_serial = in->vc_serial;
    z->soil_serial = in->soil_serial; z->outlet = in->outlet;
    z->outlet_mask = 1u << z->outlet;
    z->enabled = in->enabled != 0u;
    z->plant_count = in->plant_count; z->network = in->network;
    z->policy = in->policy; z->basis = in->basis;
    /* Manual policy is independent of the automatic trigger policy. */
    if ((unsigned)in->manual_basis > IRR_CONFIG_PER_PLANT) REJECT("manual_basis", "invalid_manual_basis");
    z->manual_dose_ul = in->manual_dose_ul;
    z->manual_basis = in->manual_basis;
    z->manual_max_runtime_us = in->manual_max_runtime_us;
    if (z->manual_dose_ul != 0u) {
        uint64_t manual_multiplier = z->manual_basis == IRR_CONFIG_PER_PLANT ? z->plant_count : 1u;
        if (z->manual_dose_ul > (UINT64_MAX - 1u) / manual_multiplier)
            REJECT("manual_dose_ul", "scaled_dose_overflow");
        if (z->manual_max_runtime_us <= 0 || z->manual_max_runtime_us >= IRR_TIME_NEVER)
            REJECT("manual_max_runtime_us", "finite_positive_runtime_required");
    } else {
        z->manual_basis = IRR_CONFIG_PER_ZONE;
        z->manual_max_runtime_us = 0;
    }
    z->soil_calibration_revision = in->soil_calibration_revision;
    if (z->policy == IRR_CONFIG_OFF) return true;
    z->dose_ul = in->dose_ul;
    uint64_t multiplier = z->basis == IRR_CONFIG_PER_PLANT ? z->plant_count : 1u;
    if (z->dose_ul == 0u) REJECT("dose_ul", "positive_dose_required");
    if (z->dose_ul > (UINT64_MAX - 1u) / multiplier) REJECT("dose_ul", "scaled_dose_overflow");
    if (in->max_runtime_us <= 0 || in->max_runtime_us >= IRR_TIME_NEVER)
        REJECT("max_runtime_us", "finite_positive_runtime_required");
    if (in->volume_limit_ul == UINT64_MAX || in->volume_limit_ul < z->dose_ul * multiplier)
        REJECT("volume_limit_ul", "ceiling_below_effective_dose");
    if (!irr_recurrence_valid(&in->recurrence)) REJECT("recurrence", "invalid_recurrence");
    if ((uint64_t)in->max_runtime_us > (uint64_t)in->recurrence.window_minutes * 60000000u)
        REJECT("max_runtime_us", "runtime_exceeds_window");
    z->max_runtime_us = in->max_runtime_us; z->volume_limit_ul = in->volume_limit_ul;
    z->recurrence = in->recurrence;
    /* Unused recurrence basis members are normalized, not persisted as noise. */
    if (z->recurrence.kind != IRR_RECUR_WEEKLY) z->recurrence.weekday_mask = 0;
    if (z->recurrence.kind != IRR_RECUR_N_DAYS) {
        z->recurrence.n_days = 0; z->recurrence.anchor_epoch = 0;
    }
    if (z->recurrence.kind != IRR_RECUR_MONTHLY) z->recurrence.day_of_month = 0;
    /* Multiple start times are normalized: default one start; unused slots zero. */
    if (z->recurrence.start_count == 0u) z->recurrence.start_count = 1u;
    if (z->recurrence.start_count > 4u) REJECT("start_count", "too_many_start_times");
    for (unsigned i = z->recurrence.start_count - 1u; i < 3u; ++i) {
        z->recurrence.extra_hour[i] = 0u; z->recurrence.extra_minute[i] = 0u;
    }
    for (unsigned i = 1u; i < z->recurrence.start_count; ++i) {
        if (z->recurrence.extra_hour[i - 1u] > 23u || z->recurrence.extra_minute[i - 1u] > 59u)
            REJECT("start_times", "invalid_start_time");
        if (z->recurrence.extra_hour[i - 1u] == z->recurrence.hour &&
            z->recurrence.extra_minute[i - 1u] == z->recurrence.minute)
            REJECT("start_times", "duplicate_start_time");
    }
    if (z->policy == IRR_CONFIG_MOISTURE) {
        if (z->soil_serial == 0u) REJECT("soil_serial", "soil_binding_required");
        if (enforce_own_source && z->vc_serial == 0u)
            REJECT("vc_serial", "moisture_requires_delivery_vc");
        if (enforce_own_source && z->soil_serial != z->vc_serial)
            REJECT("soil_serial", "own_vc_soil_source_required");
        z->moisture = in->moisture;
        z->moisture.dose_ul = z->dose_ul * multiplier;
        if (!irr_moisture_config_valid(&z->moisture)) REJECT("moisture", "invalid_moisture_limits");
    }
    return true;
#undef REJECT
}

static bool normalize(const irr_config_zone_t *in, irr_config_zone_t *z)
{
    const char *field, *reason;
    return normalize_checked(in, z, &field, &reason, true);
}

bool irr_config_zone_budget_feasible(const irr_config_zone_t *zone,
    uint64_t capacity_ul, uint64_t reserve_ul, uint64_t rolling_cap_ul)
{
    irr_config_zone_t z;
    if (capacity_ul == 0 || capacity_ul == UINT64_MAX || reserve_ul >= capacity_ul ||
        rolling_cap_ul == 0 || rolling_cap_ul == UINT64_MAX ||
        !normalize(zone, &z)) return false;
    if (z.policy == IRR_CONFIG_OFF) return true;
    uint64_t dose = z.dose_ul * (z.basis == IRR_CONFIG_PER_PLANT ? z.plant_count : 1u);
    return dose <= rolling_cap_ul && dose <= capacity_ul - reserve_ul;
}

/**
 * @brief Encode a zone configuration record.
 *
 * V1: header 8, id/revision 16, bindings 12, dose 8, recurrence 17, moisture
 * 44, runtime/volume ceiling 16. Moisture dose is reconstructed.
 *
 * @param p    Destination payload.
 * @param z    Zone.
 * @param rev  Record revision.
 * @param del  Encode a tombstone.
 */
static void encode_version(uint8_t *p, const irr_config_zone_t *z, uint64_t rev, bool del, uint8_t version)
{
    memset(p, 0, payload_size(version)); p[0] = version; p[1] = del ? 1u : 0u;
    put(p + 8, z->id, 8); put(p + 16, rev, 8);
    if (del) return;
    p[2] = (uint8_t)z->policy; p[3] = (uint8_t)z->basis;
    p[4] = z->plant_count; p[5] = (uint8_t)z->network;
    p[6] = (version == 1u) ? z->outlet : z->outlet_mask;
    p[7] = (version == 1u) ? 0u : z->enabled;
    put(p + 24, z->pc_serial, 4); put(p + 28, z->vc_serial, 4);
    put(p + 32, z->soil_serial, 4); put(p + 36, z->dose_ul, 8);
    p[44] = (uint8_t)z->recurrence.kind; p[45] = z->recurrence.weekday_mask;
    put(p + 46, z->recurrence.n_days, 2); p[48] = z->recurrence.day_of_month;
    put(p + 49, (uint64_t)z->recurrence.anchor_epoch, 8);
    p[57] = z->recurrence.hour; p[58] = z->recurrence.minute;
    put(p + 59, z->recurrence.window_minutes, 2);
    put(p + 61, z->moisture.daily_cap_ul, 8); put(p + 69, z->moisture.campaign_cap_ul, 8);
    put(p + 77, (uint32_t)z->moisture.dry_threshold_permille, 2);
    put(p + 79, (uint32_t)z->moisture.wet_threshold_permille, 2);
    put(p + 81, z->moisture.soak_minutes, 4);
    put(p + 85, (uint64_t)z->moisture.max_sample_age_us, 8);
    put(p + 93, (uint64_t)z->moisture.sensor_warmup_us, 8);
    put(p + 101, z->moisture.max_campaign_doses, 4);
    put(p + 105, (uint64_t)z->max_runtime_us, 8); put(p + 113, z->volume_limit_ul, 8);
    if (version >= 3u) {
        put(p + 121, z->manual_dose_ul, 8);
        p[129] = (uint8_t)z->manual_basis;
        put(p + 130, (uint64_t)z->manual_max_runtime_us, 8);
    }
    if (version >= 4u) {
        p[138] = z->recurrence.start_count;
        for (unsigned i = 0; i < 3u; ++i) {
            p[139 + i] = z->recurrence.extra_hour[i];
            p[142 + i] = z->recurrence.extra_minute[i];
        }
    }
    if (version >= 5u) put(p + 145, z->soil_calibration_revision, 4);
    if (version >= 6u) put(p + 149, z->moisture.campaign_max_elapsed_s, 4);
}

static void encode(uint8_t *p, const irr_config_zone_t *z, uint64_t rev, bool del)
{
    encode_version(p, z, rev, del, 6u); /* current schema; schema 1..5 read on recovery */
}

/**
 * @brief Decode and canonically validate a zone configuration record.
 * @param p    Payload bytes.
 * @param len  Payload length.
 * @param z    Receives the zone.
 * @param rev  Receives the revision.
 * @param del  Receives the tombstone flag.
 * @return     true when the record is valid and canonical.
 */
static bool decode(const uint8_t *p, uint8_t len, irr_config_zone_t *z, uint64_t *rev, bool *del)
{
    const uint8_t version = p[0];
    if (len != payload_size(version) || (version < 1u || version > 6u) || p[1] > 1u ||
        (version == 1u ? p[7] != 0u : p[7] > 1u) ||
        get(p + 49, 8) > INT64_MAX || get(p + 85, 8) > INT64_MAX ||
        get(p + 93, 8) > INT64_MAX || get(p + 105, 8) > INT64_MAX ||
        (version >= 3u && get(p + 130, 8) > INT64_MAX) ||
        (version >= 5u && get(p + 145, 4) == UINT32_MAX) ||
        (version >= 6u && get(p + 149, 4) > UINT32_MAX - 2u)) return false;
    irr_config_zone_t raw;
    memset(&raw, 0, sizeof(raw));
    raw.id = get(p + 8, 8); *rev = get(p + 16, 8); *del = p[1] != 0u;
    if (raw.id == 0u || raw.id == UINT64_MAX || *rev == 0u || *rev == UINT64_MAX) return false;
    raw.policy = (irr_config_policy_t)p[2]; raw.basis = (irr_config_basis_t)p[3];
    raw.plant_count = p[4]; raw.network = (irr_network_type_t)p[5];
    raw.enabled = (version == 1u) ? 1u : p[7];
    if (!*del) {
        if (version >= 2u) {
            uint8_t mask = p[6];
            if (mask == 0u || (mask & ~0x0Fu) != 0u || (mask & (mask - 1u)) != 0u) return false;
            raw.outlet = (uint8_t)((mask & 1u) ? 0u : (mask & 2u) ? 1u : (mask & 4u) ? 2u : 3u);
        } else {
            raw.outlet = p[6];
        }
    }
    raw.pc_serial = (uint32_t)get(p + 24, 4); raw.vc_serial = (uint32_t)get(p + 28, 4);
    raw.soil_serial = (uint32_t)get(p + 32, 4); raw.dose_ul = get(p + 36, 8);
    raw.recurrence.kind = (irr_recur_kind_t)p[44]; raw.recurrence.weekday_mask = p[45];
    raw.recurrence.n_days = (uint16_t)get(p + 46, 2); raw.recurrence.day_of_month = p[48];
    raw.recurrence.anchor_epoch = (int64_t)get(p + 49, 8);
    raw.recurrence.hour = p[57]; raw.recurrence.minute = p[58];
    raw.recurrence.window_minutes = (uint16_t)get(p + 59, 2);
    raw.moisture.daily_cap_ul = get(p + 61, 8); raw.moisture.campaign_cap_ul = get(p + 69, 8);
    raw.moisture.dry_threshold_permille = (int32_t)get(p + 77, 2);
    raw.moisture.wet_threshold_permille = (int32_t)get(p + 79, 2);
    raw.moisture.soak_minutes = (uint32_t)get(p + 81, 4);
    raw.moisture.max_sample_age_us = (irr_time_us)get(p + 85, 8);
    raw.moisture.sensor_warmup_us = (irr_time_us)get(p + 93, 8);
    raw.moisture.max_campaign_doses = (uint32_t)get(p + 101, 4);
    raw.max_runtime_us = (irr_time_us)get(p + 105, 8); raw.volume_limit_ul = get(p + 113, 8);
    if ((version >= 3u) && !*del) {
        raw.manual_dose_ul = get(p + 121, 8);
        raw.manual_basis = (irr_config_basis_t)p[129];
        raw.manual_max_runtime_us = (irr_time_us)get(p + 130, 8);
    }
    if ((version >= 4u) && !*del) {
        raw.recurrence.start_count = p[138];
        for (unsigned i = 0; i < 3u; ++i) {
            raw.recurrence.extra_hour[i] = p[139 + i];
            raw.recurrence.extra_minute[i] = p[142 + i];
        }
    }
    if (version >= 5u && !*del)
        raw.soil_calibration_revision = (uint32_t)get(p + 145, 4);
    if (version >= 6u && !*del)
        raw.moisture.campaign_max_elapsed_s = (uint32_t)get(p + 149, 4);
    if (*del) { memset(z, 0, sizeof(*z)); z->id = raw.id; }
    else {
        /* Decode historical bytes under their original structural rules. Current
         * source ownership is checked on the final live state before publication. */
        const char *field, *reason;
        if (!normalize_checked(&raw, z, &field, &reason, false)) return false;
    }
    uint8_t canonical[SIZE_V6]; encode_version(canonical, z, *rev, *del, version);
    return memcmp(p, canonical, payload_size(version)) == 0;
}

/** @brief Initialise the configuration service. */
void irr_config_service_init(irr_config_service_t *s, irr_media_t *media,
                             uint32_t base, uint32_t size, irr_config_validate_fn validate,
                             irr_config_prepare_fn prepare, void *ctx)
{
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    irr_journal_init(&s->journal, media, base, size);
    s->validate = validate; s->prepare = prepare; s->ctx = ctx;
}

/**
 * @brief Read one valid journal record at a region-relative offset.
 *
 * Callers pass a buffer of @ref FRAME_CAPACITY; the tail read is shortened to
 * the journal's valid prefix. Returns a status rather than a size so a failed
 * media read and a malformed record are both hard errors.
 */
static irr_config_status_t read_record(irr_config_service_t *s, uint32_t off,
    uint8_t frame[FRAME_CAPACITY], uint32_t *total, uint64_t *seq,
    uint8_t *kind, uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], uint8_t *len)
{
    if (s == NULL || off >= s->journal.head) return IRR_CONFIG_IO;
    uint32_t remain = s->journal.head - off;
    uint32_t want = remain < (uint32_t)FRAME_CAPACITY ? remain : (uint32_t)FRAME_CAPACITY;
    if (irr_media_read(s->journal.media, s->journal.base_off + off, frame, want) !=
        IRR_MEDIA_OK) return IRR_CONFIG_IO;
    uint32_t n = irr_journal_decode(frame, want, seq, kind, payload, len);
    if (n == 0u) return IRR_CONFIG_IO;
    *total = n;
    return IRR_CONFIG_OK;
}

/** @brief Apply one legacy CHECKPOINT record to the replay snapshot. */
static irr_config_status_t apply_checkpoint(irr_config_snapshot_t *next,
    const uint8_t *payload, uint8_t len, uint64_t seq, bool new_format)
{
    uint64_t rev; bool del; irr_config_zone_t z;
    if (!decode(payload, len, &z, &rev, &del) || rev != next->revision + 1u ||
        (!new_format && seq != rev)) return IRR_CONFIG_IO;
    int idx = index_of(next, z.id);
    if (del) {
        if (idx < 0) return IRR_CONFIG_IO;
        next->zones[idx] = next->zones[--next->count];
    } else if (idx >= 0) {
        next->zones[idx] = z;
    } else {
        if (next->highwater >= UINT64_MAX - 1u || z.id != next->highwater + 1u ||
            next->count == IRR_CONFIG_SERVICE_MAX_ZONES) return IRR_CONFIG_IO;
        next->highwater = z.id; next->zones[next->count++] = z;
    }
    next->revision = rev;
    return IRR_CONFIG_OK;
}

/** @brief Decode a transaction COMMIT payload. */
static bool decode_commit(const uint8_t *p, uint8_t len, uint32_t *start,
    uint32_t *count, uint64_t *base, uint64_t *rev)
{
    if (p == NULL || len != TXN_COMMIT_PAYLOAD_SIZE || p[0] != TXN_COMMIT_VERSION)
        return false;
    *start = (uint32_t)get(p + 1, 4);
    *count = (uint32_t)get(p + 5, 4);
    *base = get(p + 9, 8);
    *rev = get(p + 17, 8);
    return *base != UINT64_MAX && *rev == *base + 1u &&
        *count <= IRR_CONFIG_SERVICE_MAX_ZONES;
}

/**
 * @brief Validate and apply one committed whole-configuration transaction.
 *
 * The COMMIT payload locates the staged frames so they can be re-read rather
 * than retained in parallel memory. Validation walks the frames once, then a
 * second pass builds the replacement generation in @p next. Frames are bounded
 * by @p count and the recovered journal prefix; a mismatch is a hard error so
 * recovery never publishes a half-applied generation.
 *
 * @param s          Service.
 * @param next       Replay snapshot (not yet published).
 * @param floor      First offset that may own staged frames.
 * @param commit_off Offset of the COMMIT record.
 * @param payload    COMMIT payload.
 * @param len        COMMIT payload length.
 */
static irr_config_status_t apply_transaction(irr_config_service_t *s,
    irr_config_snapshot_t *next, uint32_t floor, uint32_t commit_off,
    const uint8_t *payload, uint8_t len)
{
    uint32_t start, count;
    uint64_t base, rev;
    if (!decode_commit(payload, len, &start, &count, &base, &rev)) return IRR_CONFIG_IO;
    if (base != next->revision || start < floor || start > commit_off ||
        commit_off >= s->journal.head) return IRR_CONFIG_IO;
    if ((count == 0u && start != commit_off) ||
        (count != 0u && start >= commit_off)) return IRR_CONFIG_IO;

    uint64_t ids[IRR_CONFIG_SERVICE_MAX_ZONES];
    uint64_t max_id = 0;
    uint32_t cursor = start;
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t frame[FRAME_CAPACITY], stage_payload[IRR_JOURNAL_MAX_PAYLOAD], kind, plen;
        uint64_t seq, zrev; uint32_t total; bool del; irr_config_zone_t z;
        if (cursor >= commit_off) return IRR_CONFIG_IO;
        if (read_record(s, cursor, frame, &total, &seq, &kind, stage_payload, &plen) !=
            IRR_CONFIG_OK) return IRR_CONFIG_IO;
        if (kind != IRR_JOURNAL_KIND_CONFIG_TXN_STAGE ||
            !decode(stage_payload, plen, &z, &zrev, &del) || del || zrev != rev)
            return IRR_CONFIG_IO;
        for (uint32_t j = 0; j < i; ++j)
            if (ids[j] == z.id) return IRR_CONFIG_IO;
        ids[i] = z.id;
        if (z.id > max_id) max_id = z.id;
        cursor += total;
    }
    if (cursor != commit_off) return IRR_CONFIG_IO;

    next->count = 0u;
    next->revision = rev;
    if (max_id > next->highwater) next->highwater = max_id;
    cursor = start;
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t frame[FRAME_CAPACITY], stage_payload[IRR_JOURNAL_MAX_PAYLOAD], kind, plen;
        uint64_t seq, zrev; uint32_t total; bool del; irr_config_zone_t z;
        if (read_record(s, cursor, frame, &total, &seq, &kind, stage_payload, &plen) !=
            IRR_CONFIG_OK || kind != IRR_JOURNAL_KIND_CONFIG_TXN_STAGE ||
            !decode(stage_payload, plen, &z, &zrev, &del) || del ||
            zrev != rev || next->count == IRR_CONFIG_SERVICE_MAX_ZONES)
            return IRR_CONFIG_IO;
        next->zones[next->count++] = z;
        cursor += total;
    }
    return IRR_CONFIG_OK;
}

/** @brief Replay the journal into a caller-owned staging snapshot. */
irr_config_status_t irr_config_service_recover(irr_config_service_t *s,
                                               irr_config_snapshot_t *staging)
{
    if (s == NULL || staging == NULL || staging == &s->snapshot ||
        s->validate == NULL || s->prepare == NULL) return IRR_CONFIG_INVALID;
    s->snapshot.ready = false;
    (void)irr_journal_recover(&s->journal);
    if (!s->journal.ready) return IRR_CONFIG_IO;
    irr_config_snapshot_t *next = staging;
    memset(next, 0, sizeof(*next));
    uint32_t off = 0;
    bool new_format = false;
    while (off < s->journal.head) {
        uint8_t frame[FRAME_CAPACITY], payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint64_t seq; uint32_t total;
        irr_config_status_t status = read_record(s, off, frame, &total, &seq, &kind,
                                                 payload, &len);
        if (status != IRR_CONFIG_OK) return status;
        if (kind == IRR_JOURNAL_KIND_CHECKPOINT) {
            status = apply_checkpoint(next, payload, len, seq, new_format);
            if (status != IRR_CONFIG_OK) return status;
            off += total;
        } else if (kind == IRR_JOURNAL_KIND_CONFIG_TXN_STAGE) {
            new_format = true;
            /* Walk the consecutive STAGE run. A COMMIT can own only a suffix,
             * so earlier frames may be an uncommitted prefix from a crash. */
            uint32_t scan = off, next_total = 0;
            uint64_t next_seq = 0;
            uint8_t next_kind = 0, next_len = 0;
            uint8_t next_payload[IRR_JOURNAL_MAX_PAYLOAD];
            while (scan < s->journal.head) {
                uint8_t look[FRAME_CAPACITY];
                status = read_record(s, scan, look, &next_total, &next_seq, &next_kind,
                                     next_payload, &next_len);
                if (status != IRR_CONFIG_OK) return status;
                if (next_kind != IRR_JOURNAL_KIND_CONFIG_TXN_STAGE) break;
                scan += next_total;
            }
            if (scan >= s->journal.head) break; /* trailing staged prefix */
            if (next_kind != IRR_JOURNAL_KIND_CONFIG_TXN_COMMIT) {
                off = scan; continue; /* orphan stages; process the next record */
            }
            status = apply_transaction(s, next, off, scan, next_payload, next_len);
            if (status != IRR_CONFIG_OK) return status;
            off = scan + next_total;
        } else if (kind == IRR_JOURNAL_KIND_CONFIG_TXN_COMMIT) {
            new_format = true;
            status = apply_transaction(s, next, off, off, payload, len);
            if (status != IRR_CONFIG_OK) return status;
            off += total;
        } else {
            return IRR_CONFIG_IO;
        }
    }
    for (uint32_t i = 0; i < next->count; ++i) {
        irr_config_zone_t checked;
        if (!normalize(&next->zones[i], &checked)) return IRR_CONFIG_INVALID;
        for (uint32_t j = 0; j < i; ++j)
            if (binding_conflict(&next->zones[i], &next->zones[j])) return IRR_CONFIG_INVALID;
        if (!s->validate(s->ctx, &next->zones[i])) return IRR_CONFIG_INVALID;
    }
    next->valid = true; next->ready = true; next->armed = false;
    s->snapshot = *next;
    return IRR_CONFIG_OK;
}

/** @brief Copy the current snapshot. */
bool irr_config_snapshot_digest(const irr_config_snapshot_t *snapshot,
                                uint8_t out[IRR_SHA256_BYTES])
{
    if (snapshot == NULL || out == NULL || !snapshot->valid || !snapshot->ready ||
        snapshot->count > IRR_CONFIG_SERVICE_MAX_ZONES || snapshot->highwater == UINT64_MAX ||
        snapshot->revision == UINT64_MAX ||
        (snapshot->count != 0u && snapshot->revision == 0u)) return false;
    irr_config_zone_t normalized;
    for (uint32_t i = 0; i < snapshot->count; ++i) {
        if (!normalize(&snapshot->zones[i], &normalized) ||
            normalized.id > snapshot->highwater) return false;
        for (uint32_t j = 0; j < i; ++j) {
            if (snapshot->zones[i].id == snapshot->zones[j].id ||
                binding_conflict(&snapshot->zones[i], &snapshot->zones[j])) return false;
        }
    }
    irr_sha256_ctx_t hash;
    static const uint8_t domain[] = {'I','R','R','C','F','G',1,0};
    uint8_t metadata[20], payload[SIZE_V6];
    put(metadata, snapshot->revision, 8);
    put(metadata + 8, snapshot->highwater, 8);
    put(metadata + 16, snapshot->count, 4);
    if (!irr_sha256_init(&hash) || !irr_sha256_update(&hash, domain, sizeof(domain)) ||
        !irr_sha256_update(&hash, metadata, sizeof(metadata))) return false;
    uint64_t previous = 0;
    for (uint32_t i = 0; i < snapshot->count; ++i) {
        const irr_config_zone_t *selected = NULL;
        for (uint32_t j = 0; j < snapshot->count; ++j) {
            const irr_config_zone_t *zone = &snapshot->zones[j];
            if (zone->id > previous && (selected == NULL || zone->id < selected->id)) selected = zone;
        }
        if (selected == NULL || !normalize(selected, &normalized)) return false;
        encode(payload, &normalized, snapshot->revision, false);
        if (!irr_sha256_update(&hash, payload, SIZE_V6)) return false;
        previous = selected->id;
    }
    return irr_sha256_final(&hash, out);
}

bool irr_config_checkpoint_digest(const irr_config_snapshot_t *snapshot,
    const uint8_t qualification[IRR_SHA256_BYTES], uint8_t out[IRR_SHA256_BYTES])
{
    if (qualification == NULL || out == NULL) return false;
    uint8_t any = 0, config[IRR_SHA256_BYTES];
    for (size_t i = 0; i < IRR_SHA256_BYTES; ++i) any |= qualification[i];
    if (any == 0 || !irr_config_snapshot_digest(snapshot, config)) return false;
    irr_sha256_ctx_t hash;
    static const uint8_t domain[] = {'I','R','R','-','C','L','E','A','N',1};
    return irr_sha256_init(&hash) && irr_sha256_update(&hash, domain, sizeof(domain)) &&
        irr_sha256_update(&hash, config, sizeof(config)) &&
        irr_sha256_update(&hash, qualification, IRR_SHA256_BYTES) && irr_sha256_final(&hash, out);
}

bool irr_config_service_snapshot(const irr_config_service_t *s, irr_config_snapshot_t *out)
{
    if (s == NULL || out == NULL || !s->snapshot.valid) return false;
    *out = s->snapshot; return true;
}

static const char *const diff_field_names[] = {
    "pc_serial", "vc_serial", "soil_serial", "outlet", "plant_count", "network",
    "enabled", "policy", "basis", "dose_ul", "recurrence", "moisture",
    "max_runtime_us", "volume_limit_ul", "manual_dose_ul", "manual_basis",
    "manual_max_runtime_us", "soil_calibration_revision"
};

const char *irr_config_diff_field_name(unsigned field)
{
    _Static_assert(sizeof(diff_field_names) / sizeof(diff_field_names[0]) ==
        IRR_CONFIG_DIFF_FIELD_COUNT, "diff field names stay exhaustive");
    return field < IRR_CONFIG_DIFF_FIELD_COUNT ? diff_field_names[field] : NULL;
}

/** @brief Classify changed normalized fields between two zone assignments. */
static uint32_t changed_fields(const irr_config_zone_t *a, const irr_config_zone_t *b)
{
    uint32_t changed = 0;
#define SET(field, bit) do { \
    if (a->field != b->field) changed |= 1u << (bit); \
} while (0)
    SET(pc_serial, IRR_CONFIG_DIFF_PC_SERIAL);
    SET(vc_serial, IRR_CONFIG_DIFF_VC_SERIAL);
    SET(soil_serial, IRR_CONFIG_DIFF_SOIL_SERIAL);
    SET(outlet, IRR_CONFIG_DIFF_OUTLET);
    SET(plant_count, IRR_CONFIG_DIFF_PLANT_COUNT);
    SET(network, IRR_CONFIG_DIFF_NETWORK);
    SET(enabled, IRR_CONFIG_DIFF_ENABLED);
    SET(policy, IRR_CONFIG_DIFF_POLICY);
    SET(basis, IRR_CONFIG_DIFF_BASIS);
    SET(dose_ul, IRR_CONFIG_DIFF_DOSE);
    SET(max_runtime_us, IRR_CONFIG_DIFF_MAX_RUNTIME);
    SET(volume_limit_ul, IRR_CONFIG_DIFF_VOLUME_LIMIT);
    SET(manual_dose_ul, IRR_CONFIG_DIFF_MANUAL_DOSE);
    SET(manual_basis, IRR_CONFIG_DIFF_MANUAL_BASIS);
    SET(manual_max_runtime_us, IRR_CONFIG_DIFF_MANUAL_RUNTIME);
    SET(soil_calibration_revision, IRR_CONFIG_DIFF_SOIL_CALIBRATION_REVISION);
#undef SET
    const irr_recurrence_t *ra = &a->recurrence, *rb = &b->recurrence;
    if (ra->kind != rb->kind || ra->weekday_mask != rb->weekday_mask ||
        ra->n_days != rb->n_days || ra->day_of_month != rb->day_of_month ||
        ra->anchor_epoch != rb->anchor_epoch || ra->hour != rb->hour ||
        ra->minute != rb->minute || ra->window_minutes != rb->window_minutes ||
        ra->start_count != rb->start_count)
        changed |= 1u << IRR_CONFIG_DIFF_RECURRENCE;
    for (unsigned i = 0; i < 3u; ++i)
        if (ra->extra_hour[i] != rb->extra_hour[i] ||
            ra->extra_minute[i] != rb->extra_minute[i])
            changed |= 1u << IRR_CONFIG_DIFF_RECURRENCE;
    /* moisture.dose_ul is derived from dose_ul and is not authoritative here. */
    const irr_moisture_config_t *ma = &a->moisture, *mb = &b->moisture;
    if (ma->daily_cap_ul != mb->daily_cap_ul ||
        ma->campaign_cap_ul != mb->campaign_cap_ul ||
        ma->dry_threshold_permille != mb->dry_threshold_permille ||
        ma->wet_threshold_permille != mb->wet_threshold_permille ||
        ma->soak_minutes != mb->soak_minutes ||
        ma->max_sample_age_us != mb->max_sample_age_us ||
        ma->sensor_warmup_us != mb->sensor_warmup_us ||
        ma->campaign_max_elapsed_s != mb->campaign_max_elapsed_s ||
        ma->max_campaign_doses != mb->max_campaign_doses)
        changed |= 1u << IRR_CONFIG_DIFF_MOISTURE;
    return changed;
}

static void insert_added(irr_config_diff_t *d, uint64_t id)
{
    uint32_t i = d->added_count;
    while (i > 0u && d->added[i - 1u] > id) { d->added[i] = d->added[i - 1u]; --i; }
    d->added[i] = id; ++d->added_count;
}

static void insert_removed(irr_config_diff_t *d, uint64_t id)
{
    uint32_t i = d->removed_count;
    while (i > 0u && d->removed[i - 1u] > id) { d->removed[i] = d->removed[i - 1u]; --i; }
    d->removed[i] = id; ++d->removed_count;
}

static void insert_changed(irr_config_diff_t *d, uint64_t id, uint32_t fields)
{
    uint32_t i = d->changed_count;
    while (i > 0u && d->changed[i - 1u].id > id) {
        d->changed[i] = d->changed[i - 1u]; --i;
    }
    d->changed[i].id = id; d->changed[i].fields = fields; ++d->changed_count;
}

bool irr_config_diff_apply(irr_config_diff_t *out,
    const irr_config_snapshot_t *current, const irr_config_zone_t *candidate,
    uint32_t count)
{
    if (out == NULL) return false;
    memset(out, 0, sizeof(*out));
    if (current == NULL || (candidate == NULL && count != 0u)) return false;
    if (current->count > IRR_CONFIG_SERVICE_MAX_ZONES ||
        count > IRR_CONFIG_SERVICE_MAX_ZONES || !current->valid || !current->ready)
        return false;
    const char *field, *reason;
    for (uint32_t i = 0; i < count; ++i) {
        irr_config_zone_t z;
        if (!normalize_checked(&candidate[i], &z, &field, &reason, true)) return false;
        bool found = false;
        for (uint32_t j = 0; j < current->count && !found; ++j) {
            if (current->zones[j].id != z.id) continue;
            irr_config_zone_t previous;
            if (!normalize(&current->zones[j], &previous)) return false;
            uint32_t fields = changed_fields(&previous, &z);
            if (fields != 0u) insert_changed(out, z.id, fields);
            found = true;
        }
        if (!found) insert_added(out, z.id);
    }
    for (uint32_t i = 0; i < current->count; ++i) {
        bool present = false;
        for (uint32_t j = 0; j < count && !present; ++j)
            present = candidate[j].id == current->zones[i].id;
        if (!present) insert_removed(out, current->zones[i].id);
    }
    return true;
}

/** @brief Prepare, append and revision-bump one durable mutation. */
static irr_config_status_t commit(irr_config_service_t *s, const irr_config_zone_t *old,
                                  const irr_config_zone_t *z, bool del)
{
    if (s->snapshot.revision >= UINT64_MAX - 1u || s->journal.next_seq == UINT64_MAX)
        return IRR_CONFIG_EXHAUSTED;
    if (s->journal.head > s->journal.region_size ||
        SIZE_V6 + IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE > s->journal.region_size - s->journal.head)
        return IRR_CONFIG_FULL;
    if (!s->prepare(s->ctx, old, del ? NULL : z)) return IRR_CONFIG_BUSY;
    uint8_t payload[SIZE_V6]; encode(payload, z, s->snapshot.revision + 1u, del);
    if (irr_journal_append(&s->journal, IRR_JOURNAL_KIND_CHECKPOINT, payload, SIZE_V6) == 0u) {
        if (!s->journal.ready) s->snapshot.ready = false;
        return s->journal.status == IRR_JOURNAL_ERR_FULL ? IRR_CONFIG_FULL : IRR_CONFIG_IO;
    }
    ++s->snapshot.revision;
    return IRR_CONFIG_OK;
}

irr_config_status_t irr_config_service_validate(const irr_config_service_t *s,
    const irr_config_zone_t *input, uint64_t expected, irr_config_validation_t *out)
{
    if (s == NULL || input == NULL || out == NULL) return IRR_CONFIG_INVALID;
    if (!s->snapshot.ready || s->validate == NULL) return IRR_CONFIG_NOT_READY;
    if (expected != s->snapshot.revision) return IRR_CONFIG_STALE;
    irr_config_validation_t result = {0};
    result.revision = s->snapshot.revision;
    result.field = "zone"; result.reason = "valid";
    irr_config_zone_t candidate = *input, z;
    int idx = candidate.id == 0u ? -1 : index_of(&s->snapshot, candidate.id);
    if (candidate.id == 0u) {
        if (s->snapshot.count == IRR_CONFIG_SERVICE_MAX_ZONES) return IRR_CONFIG_CAPACITY;
        if (s->snapshot.highwater >= UINT64_MAX - 1u) return IRR_CONFIG_EXHAUSTED;
        candidate.id = s->snapshot.highwater + 1u;
    } else if (idx < 0) return IRR_CONFIG_NOT_FOUND;
    if (!normalize_checked(&candidate, &z, &result.field, &result.reason, true)) {
        *out = result; return IRR_CONFIG_OK;
    }
    for (uint32_t i = 0; i < s->snapshot.count; ++i) {
        if ((int)i != idx && binding_conflict(&z, &s->snapshot.zones[i])) {
            result.field = "binding"; result.reason = "conflicting_route";
            *out = result; return IRR_CONFIG_OK;
        }
    }
    if (!s->validate(s->ctx, &z)) {
        result.field = "binding"; result.reason = "commissioning_projection_or_budget";
        *out = result; return IRR_CONFIG_OK;
    }
    result.valid = true; result.normalized_candidate = z;
    result.effective_dose_ul = z.dose_ul * (z.basis == IRR_CONFIG_PER_PLANT ? z.plant_count : 1u);
    *out = result;
    return IRR_CONFIG_OK;
}

irr_config_status_t irr_config_import_validate(const irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    irr_config_import_validation_t *out)
{
    if (s == NULL || out == NULL || (zones == NULL && count != 0u)) return IRR_CONFIG_INVALID;
    if (!s->snapshot.ready || s->validate == NULL) return IRR_CONFIG_NOT_READY;
    if (expected != s->snapshot.revision) return IRR_CONFIG_STALE;
    irr_config_import_validation_t result = {0};
    result.revision = s->snapshot.revision;
    result.count = count;
    result.field = "import"; result.reason = "valid";
    if (count > IRR_CONFIG_SERVICE_MAX_ZONES) {
        result.field = "zones"; result.reason = "too_many_zones";
        *out = result; return IRR_CONFIG_OK;
    }
    for (uint32_t i = 0; i < count; ++i) {
        irr_config_zone_t candidate;
        if (!normalize_checked(&zones[i], &candidate, &result.field, &result.reason, true)) {
            *out = result; return IRR_CONFIG_OK;
        }
        for (uint32_t j = 0; j < i; ++j) {
            irr_config_zone_t previous;
            const char *field, *reason;
            if (zones[j].id == zones[i].id) {
                result.field = "id"; result.reason = "duplicate_zone_id";
                *out = result; return IRR_CONFIG_OK;
            }
            if (!normalize_checked(&zones[j], &previous, &field, &reason, true) ||
                binding_conflict(&candidate, &previous)) {
                result.field = "binding"; result.reason = "conflicting_route";
                *out = result; return IRR_CONFIG_OK;
            }
        }
        if (!s->validate(s->ctx, &candidate)) {
            result.field = "binding"; result.reason = "commissioning_projection_or_budget";
            *out = result; return IRR_CONFIG_OK;
        }
    }
    result.valid = true;
    if (!irr_config_diff_apply(&result.diff, &s->snapshot, zones, count)) {
        result.valid = false;
        result.field = "diff"; result.reason = "diff_unavailable";
    }
    *out = result;
    return IRR_CONFIG_OK;
}

/** @brief Canonical equality of two normalized zones, independent of revision. */
static bool zones_equal(const irr_config_zone_t *a, const irr_config_zone_t *b)
{
    uint8_t left[SIZE_V6], right[SIZE_V6];
    encode(left, a, 1u, false);
    encode(right, b, 1u, false);
    return memcmp(left, right, SIZE_V6) == 0;
}

/** @brief Test whether a raw candidate set already names @p id. */
static bool candidate_contains(const irr_config_zone_t *zones, uint32_t count,
                               uint64_t id)
{
    for (uint32_t i = 0; i < count; ++i)
        if (zones[i].id == id) return true;
    return false;
}

bool irr_config_zone_normalize(const irr_config_zone_t *in, irr_config_zone_t *out)
{
    if (in == NULL || out == NULL) return false;
    return normalize(in, out);
}

/** @brief Shared implementation for the per-zone and caller-preflighted import. */
static irr_config_status_t import_commit(irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t *out_revision, bool preflighted)
{
    if (s == NULL || out_revision == NULL || (zones == NULL && count != 0u))
        return IRR_CONFIG_INVALID;
    if (!s->snapshot.ready || s->validate == NULL ||
        (!preflighted && s->prepare == NULL))
        return IRR_CONFIG_NOT_READY;
    if (expected != s->snapshot.revision) return IRR_CONFIG_STALE;

    irr_config_import_validation_t validation;
    irr_config_status_t status = irr_config_import_validate(s, zones, count, expected,
                                                            &validation);
    if (status != IRR_CONFIG_OK) return status;
    if (!validation.valid) return IRR_CONFIG_INVALID;

    if (s->snapshot.revision >= UINT64_MAX - 1u ||
        s->journal.next_seq == 0u || s->journal.next_seq == UINT64_MAX ||
        s->journal.next_seq > UINT64_MAX - ((uint64_t)count + 1u))
        return IRR_CONFIG_EXHAUSTED;
    uint64_t needed = (uint64_t)count * (uint64_t)IRR_CONFIG_SERVICE_RECORD_SIZE +
        (uint64_t)TXN_COMMIT_RECORD_SIZE;
    if (s->journal.head > s->journal.region_size ||
        needed > (uint64_t)(s->journal.region_size - s->journal.head))
        return IRR_CONFIG_FULL;

    /* All validation and every prepare refusal happen before the first append.
     * A caller-preflighted import already staged and disarmed exactly this set,
     * so its per-zone prepare callback is not invoked a second time. */
    const char *field, *reason;
    if (!preflighted) {
        for (uint32_t i = 0; i < count; ++i) {
            irr_config_zone_t candidate;
            if (!normalize_checked(&zones[i], &candidate, &field, &reason, true))
                return IRR_CONFIG_INVALID;
            int idx = index_of(&s->snapshot, candidate.id);
            if (idx < 0) {
                if (!s->prepare(s->ctx, NULL, &candidate)) return IRR_CONFIG_BUSY;
            } else if (!zones_equal(&s->snapshot.zones[idx], &candidate)) {
                if (!s->prepare(s->ctx, &s->snapshot.zones[idx], &candidate))
                    return IRR_CONFIG_BUSY;
            }
        }
        for (uint32_t i = 0; i < s->snapshot.count; ++i) {
            if (candidate_contains(zones, count, s->snapshot.zones[i].id)) continue;
            if (!s->prepare(s->ctx, &s->snapshot.zones[i], NULL)) return IRR_CONFIG_BUSY;
        }
    }

    uint32_t start = s->journal.head;
    uint64_t new_revision = expected + 1u;
    uint8_t payload[SIZE_V6];
    for (uint32_t i = 0; i < count; ++i) {
        irr_config_zone_t candidate;
        if (!normalize_checked(&zones[i], &candidate, &field, &reason, true))
            return IRR_CONFIG_INVALID;
        encode(payload, &candidate, new_revision, false);
        if (irr_journal_append(&s->journal, IRR_JOURNAL_KIND_CONFIG_TXN_STAGE,
                               payload, SIZE_V6) == 0u) {
            if (!s->journal.ready) s->snapshot.ready = false;
            return s->journal.status == IRR_JOURNAL_ERR_FULL ? IRR_CONFIG_FULL
                                                             : IRR_CONFIG_IO;
        }
    }
    uint8_t commit_payload[TXN_COMMIT_PAYLOAD_SIZE];
    memset(commit_payload, 0, sizeof(commit_payload));
    commit_payload[0] = TXN_COMMIT_VERSION;
    put(commit_payload + 1, start, 4);
    put(commit_payload + 5, count, 4);
    put(commit_payload + 9, expected, 8);
    put(commit_payload + 17, new_revision, 8);
    if (irr_journal_append(&s->journal, IRR_JOURNAL_KIND_CONFIG_TXN_COMMIT,
                           commit_payload, TXN_COMMIT_PAYLOAD_SIZE) == 0u) {
        if (!s->journal.ready) s->snapshot.ready = false;
        return s->journal.status == IRR_JOURNAL_ERR_FULL ? IRR_CONFIG_FULL : IRR_CONFIG_IO;
    }

    /* Publish the replacement generation only after COMMIT is durable. */
    uint64_t highwater = s->snapshot.highwater;
    s->snapshot.count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        irr_config_zone_t candidate;
        if (!normalize_checked(&zones[i], &candidate, &field, &reason, true)) {
            s->snapshot.ready = false;
            return IRR_CONFIG_IO;
        }
        if (candidate.id > highwater) highwater = candidate.id;
        s->snapshot.zones[s->snapshot.count++] = candidate;
    }
    s->snapshot.revision = new_revision;
    s->snapshot.highwater = highwater;
    s->snapshot.armed = false;
    *out_revision = new_revision;
    return IRR_CONFIG_OK;
}

irr_config_status_t irr_config_service_import_commit(irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t *out_revision)
{
    return import_commit(s, zones, count, expected, out_revision, false);
}

irr_config_status_t irr_config_service_import_commit_prepared(irr_config_service_t *s,
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t *out_revision)
{
    return import_commit(s, zones, count, expected, out_revision, true);
}

/** @brief Create or update a zone configuration under revision CAS. */
irr_config_status_t irr_config_service_upsert(irr_config_service_t *s, const irr_config_zone_t *input,
    uint64_t expected, uint64_t *out_id, uint64_t *out_revision)
{
    if (s == NULL || input == NULL || out_id == NULL || out_revision == NULL) return IRR_CONFIG_INVALID;
    irr_config_validation_t validation;
    irr_config_status_t checked = irr_config_service_validate(s, input, expected, &validation);
    if (checked != IRR_CONFIG_OK) return checked;
    if (!validation.valid) return IRR_CONFIG_INVALID;
    irr_config_zone_t z = validation.normalized_candidate;
    int idx = index_of(&s->snapshot, z.id);
    const irr_config_zone_t *old = idx < 0 ? NULL : &s->snapshot.zones[idx];
    if (old != NULL) {
        uint8_t a[SIZE_V6], b[SIZE_V6]; encode(a, old, 1u, false); encode(b, &z, 1u, false);
        if (memcmp(a, b, SIZE_V6) == 0) {
            *out_id = z.id; *out_revision = s->snapshot.revision; return IRR_CONFIG_OK;
        }
    }
    irr_config_status_t status = commit(s, old, &z, false);
    if (status != IRR_CONFIG_OK) return status;
    if (idx < 0) { s->snapshot.highwater = z.id; idx = (int)s->snapshot.count++; }
    s->snapshot.zones[idx] = z;
    *out_id = z.id; *out_revision = s->snapshot.revision;
    return IRR_CONFIG_OK;
}

/** @brief Delete a zone configuration under revision CAS. */
irr_config_status_t irr_config_service_delete(irr_config_service_t *s, uint64_t id,
                                               uint64_t expected, uint64_t *out_revision)
{
    if (s == NULL || out_revision == NULL || id == 0u || id == UINT64_MAX) return IRR_CONFIG_INVALID;
    if (!s->snapshot.ready) return IRR_CONFIG_NOT_READY;
    if (expected != s->snapshot.revision) return IRR_CONFIG_STALE;
    int idx = index_of(&s->snapshot, id);
    if (idx < 0) return IRR_CONFIG_NOT_FOUND;
    irr_config_status_t status = commit(s, &s->snapshot.zones[idx], &s->snapshot.zones[idx], true);
    if (status != IRR_CONFIG_OK) return status;
    s->snapshot.zones[idx] = s->snapshot.zones[--s->snapshot.count];
    *out_revision = s->snapshot.revision; return IRR_CONFIG_OK;
}

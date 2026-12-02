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
_Static_assert(SIZE <= IRR_JOURNAL_MAX_PAYLOAD, "configuration fits journal");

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
    return a->pc_serial == b->pc_serial && a->outlet == b->outlet &&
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
                              const char **field, const char **reason)
{
#define REJECT(f, r) do { *field = (f); *reason = (r); return false; } while (0)
    if (in == NULL || in->id == 0u || in->id == UINT64_MAX ||
        in->pc_serial == 0u || in->outlet > IRR_ZONE_PHYSICAL_OUTLET_MAX ||
        (in->network != IRR_NETWORK_PYRAMID && in->network != IRR_NETWORK_TRUNK) ||
        (in->network == IRR_NETWORK_TRUNK && in->vc_serial == 0u) ||
        (unsigned)in->policy > IRR_CONFIG_MOISTURE ||
        (unsigned)in->basis > IRR_CONFIG_PER_PLANT ||
        (unsigned)in->recurrence.kind > IRR_RECUR_MONTHLY ||
        in->plant_count < 1u ||
        (in->network == IRR_NETWORK_PYRAMID &&
         (in->plant_count & (in->plant_count - 1u)) != 0u)) REJECT("zone", "invalid_identity_or_shape");
    memset(z, 0, sizeof(*z));
    z->id = in->id; z->pc_serial = in->pc_serial; z->vc_serial = in->vc_serial;
    z->soil_serial = in->soil_serial; z->outlet = in->outlet;
    z->plant_count = in->plant_count; z->network = in->network;
    z->policy = in->policy; z->basis = in->basis;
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
    if (z->policy == IRR_CONFIG_MOISTURE) {
        if (z->soil_serial == 0u) REJECT("soil_serial", "soil_binding_required");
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
    return normalize_checked(in, z, &field, &reason);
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
static void encode(uint8_t *p, const irr_config_zone_t *z, uint64_t rev, bool del)
{
    memset(p, 0, SIZE); p[0] = 1; p[1] = del ? 1u : 0u;
    put(p + 8, z->id, 8); put(p + 16, rev, 8);
    if (del) return;
    p[2] = (uint8_t)z->policy; p[3] = (uint8_t)z->basis;
    p[4] = z->plant_count; p[5] = (uint8_t)z->network; p[6] = z->outlet;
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
    if (len != SIZE || p[0] != 1u || p[1] > 1u || p[7] != 0u ||
        get(p + 49, 8) > INT64_MAX || get(p + 85, 8) > INT64_MAX ||
        get(p + 93, 8) > INT64_MAX || get(p + 105, 8) > INT64_MAX) return false;
    irr_config_zone_t raw;
    memset(&raw, 0, sizeof(raw));
    raw.id = get(p + 8, 8); *rev = get(p + 16, 8); *del = p[1] != 0u;
    if (raw.id == 0u || raw.id == UINT64_MAX || *rev == 0u || *rev == UINT64_MAX) return false;
    raw.policy = (irr_config_policy_t)p[2]; raw.basis = (irr_config_basis_t)p[3];
    raw.plant_count = p[4]; raw.network = (irr_network_type_t)p[5]; raw.outlet = p[6];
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
    if (*del) { memset(z, 0, sizeof(*z)); z->id = raw.id; }
    else if (!normalize(&raw, z)) return false;
    uint8_t canonical[SIZE]; encode(canonical, z, *rev, *del);
    return memcmp(p, canonical, SIZE) == 0;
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
    while (off < s->journal.head) {
        uint8_t frame[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint32_t remain = s->journal.head - off;
        uint32_t want = remain < sizeof(frame) ? remain : (uint32_t)sizeof(frame);
        uint64_t seq, rev; bool del; irr_config_zone_t z;
        if (irr_media_read(s->journal.media, s->journal.base_off + off, frame, want) != IRR_MEDIA_OK)
            return IRR_CONFIG_IO;
        uint32_t n = irr_journal_decode(frame, want, &seq, &kind, payload, &len);
        if (n == 0u || kind != IRR_JOURNAL_KIND_CHECKPOINT ||
            !decode(payload, len, &z, &rev, &del) || rev != next->revision + 1u || seq != rev)
            return IRR_CONFIG_IO;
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
        next->revision = rev; off += n;
    }
    for (uint32_t i = 0; i < next->count; ++i) {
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
    uint8_t metadata[20], payload[SIZE];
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
        if (!irr_sha256_update(&hash, payload, sizeof(payload))) return false;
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

/** @brief Prepare, append and revision-bump one durable mutation. */
static irr_config_status_t commit(irr_config_service_t *s, const irr_config_zone_t *old,
                                  const irr_config_zone_t *z, bool del)
{
    if (s->snapshot.revision >= UINT64_MAX - 1u || s->journal.next_seq == UINT64_MAX)
        return IRR_CONFIG_EXHAUSTED;
    if (s->journal.head > s->journal.region_size ||
        SIZE + IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE > s->journal.region_size - s->journal.head)
        return IRR_CONFIG_FULL;
    if (!s->prepare(s->ctx, old, del ? NULL : z)) return IRR_CONFIG_BUSY;
    uint8_t payload[SIZE]; encode(payload, z, s->snapshot.revision + 1u, del);
    if (irr_journal_append(&s->journal, IRR_JOURNAL_KIND_CHECKPOINT, payload, SIZE) == 0u) {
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
    if (!normalize_checked(&candidate, &z, &result.field, &result.reason)) {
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
        uint8_t a[SIZE], b[SIZE]; encode(a, old, 1u, false); encode(b, &z, 1u, false);
        if (memcmp(a, b, SIZE) == 0) {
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

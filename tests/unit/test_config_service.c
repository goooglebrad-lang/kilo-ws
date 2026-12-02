// Requirements: FLS-T-009, SYS-T-008, WC-F-001
#include <string.h>
#include "unity.h"
#include "shared/data/config_service.h"

#define RECORD (IRR_CONFIG_SERVICE_PAYLOAD_SIZE + IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_CRC_SIZE)
static uint8_t bytes[8192];
static irr_media_t media;
static irr_config_service_t service;
static irr_config_snapshot_t staging;
static unsigned prepares, validations;
static bool allow_prepare, allow_validate;
static uint32_t rejected_pc;
static bool prepared_old_present, prepared_new_present;
static irr_config_zone_t prepared_old, prepared_new;

static bool validate(void *ctx, const irr_config_zone_t *z)
{
    (void)ctx; ++validations;
    return allow_validate && z->pc_serial != 99u && z->pc_serial != rejected_pc;
}
static bool prepare(void *ctx, const irr_config_zone_t *old, const irr_config_zone_t *next)
{
    (void)ctx; ++prepares;
    prepared_old_present = old != NULL;
    prepared_new_present = next != NULL;
    if (old != NULL) prepared_old = *old;
    if (next != NULL) prepared_new = *next;
    return allow_prepare;
}
static void init(void)
{
    irr_config_service_init(&service, &media, 0, sizeof(bytes), validate, prepare, NULL);
}
void setUp(void)
{
    memset(bytes, 0xff, sizeof(bytes));
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    prepares = validations = 0; allow_prepare = allow_validate = true; rejected_pc = 0;
    init();
}
void tearDown(void) {}
static irr_config_zone_t zone(void)
{
    irr_config_zone_t z;
    memset(&z, 0, sizeof(z));
    z.pc_serial = 1; z.network = IRR_NETWORK_PYRAMID; z.plant_count = 4;
    z.policy = IRR_CONFIG_MOISTURE; z.basis = IRR_CONFIG_PER_PLANT;
    z.soil_serial = 7; z.dose_ul = 10; z.recurrence.kind = IRR_RECUR_DAILY;
    z.recurrence.hour = 7; z.recurrence.window_minutes = 30;
    z.moisture.daily_cap_ul = 500; z.moisture.campaign_cap_ul = 200;
    z.moisture.dry_threshold_permille = 200; z.moisture.wet_threshold_permille = 400;
    z.moisture.soak_minutes = 5; z.moisture.max_sample_age_us = 1000;
    z.moisture.sensor_warmup_us = 10; z.moisture.max_campaign_doses = 3;
    z.max_runtime_us = 10000; z.volume_limit_ul = 100;
    return z;
}
static void recover(void) { TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_recover(&service, &staging)); }
static uint64_t create(irr_config_zone_t *z)
{
    uint64_t id = 0, rev = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, z, service.snapshot.revision, &id, &rev));
    TEST_ASSERT_EQUAL_UINT64(service.snapshot.revision, rev);
    z->id = id; return id;
}

static void test_cas_noop_and_restart(void)
{
    recover(); irr_config_zone_t z = zone(); uint64_t id = create(&z), rev = 0, out = 0;
    TEST_ASSERT_EQUAL_UINT64(1, id); TEST_ASSERT_EQUAL_UINT64(40, service.snapshot.zones[0].moisture.dose_ul);
    uint32_t head = service.journal.head; unsigned p = prepares;
    z.moisture.dose_ul = 999; z.recurrence.n_days = 99;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &out, &rev));
    TEST_ASSERT_EQUAL_UINT64(1, rev); TEST_ASSERT_EQUAL_UINT32(head, service.journal.head);
    TEST_ASSERT_EQUAL_UINT(p, prepares);
    z.dose_ul = 11; out = 42; rev = 43;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, irr_config_service_upsert(&service, &z, 0, &out, &rev));
    TEST_ASSERT_EQUAL_UINT64(42, out); TEST_ASSERT_EQUAL_UINT64(43, rev);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &out, &rev));
    TEST_ASSERT_EQUAL_UINT64(2, rev);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, irr_config_service_delete(&service, id, 1, &rev));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_delete(&service, id, 2, &rev));
    TEST_ASSERT_EQUAL_UINT64(3, rev);
    init(); recover();
    irr_config_snapshot_t snapshot;
    TEST_ASSERT_TRUE(irr_config_service_snapshot(&service, &snapshot));
    TEST_ASSERT_TRUE(snapshot.ready); TEST_ASSERT_FALSE(snapshot.armed);
    TEST_ASSERT_EQUAL_UINT32(0, snapshot.count); TEST_ASSERT_EQUAL_UINT64(1, snapshot.highwater);
    z.id = 0; TEST_ASSERT_EQUAL_UINT64(2, create(&z));
}

static void test_validation_and_busy(void)
{
    recover(); irr_config_zone_t z = zone(), bad; uint64_t id = 55, rev = 66;
    for (unsigned i = 0; i < 17; ++i) {
        bad = z;
        switch (i) {
        case 0: bad.pc_serial = 0; break;
        case 1: bad.pc_serial = 99; break;
        case 2: bad.outlet = 4; break;
        case 3: bad.network = IRR_NETWORK_NONE; break;
        case 4: bad.network = IRR_NETWORK_TRUNK; break;
        case 5: bad.policy = (irr_config_policy_t)9; break;
        case 6: bad.basis = (irr_config_basis_t)9; break;
        case 7: bad.plant_count = 0; break;
        case 8: bad.plant_count = 5; break;
        case 9: bad.dose_ul = UINT64_MAX / 4u + 1u; break;
        case 10: bad.soil_serial = 0; break;
        case 11: bad.moisture.max_sample_age_us = 0; break;
        case 12: bad.moisture.campaign_cap_ul = 0; break;
        case 13: bad.moisture.max_campaign_doses = 0; break;
        case 14: bad.recurrence.kind = IRR_RECUR_NONE; break;
        case 15: bad.max_runtime_us = 0; break;
        default: bad.volume_limit_ul = 39; break;
        }
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &bad, 0, &id, &rev));
        TEST_ASSERT_EQUAL_UINT64(55, id); TEST_ASSERT_EQUAL_UINT64(66, rev);
    }
    TEST_ASSERT_EQUAL_UINT32(0, service.journal.head); TEST_ASSERT_EQUAL_UINT(0, prepares);
    allow_prepare = false;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_BUSY, irr_config_service_upsert(&service, &z, 0, &id, &rev));
    TEST_ASSERT_EQUAL_UINT32(0, service.journal.head); TEST_ASSERT_EQUAL_UINT32(0, service.snapshot.count);
    allow_prepare = true; z.policy = IRR_CONFIG_OFF; z.recurrence.kind = IRR_RECUR_NONE;
    z.max_runtime_us = 0; z.volume_limit_ul = 0; z.soil_serial = 0;
    create(&z);
    unsigned before = prepares; z.dose_ul = 777;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_EQUAL_UINT(before, prepares); TEST_ASSERT_EQUAL_UINT64(1, rev);
}

static void test_all_torn_positions(void)
{
    recover(); irr_config_zone_t z = zone(); create(&z);
    uint8_t original[sizeof(bytes)]; memcpy(original, bytes, sizeof(bytes));
    z.dose_ul = 11;
    for (uint32_t i = 0; i < RECORD; ++i) {
        memcpy(bytes, original, sizeof(bytes)); irr_fault_reset(&media.fault); init(); recover();
        media.fault.tear_write_after = i; uint64_t id = 55, rev = 66;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_upsert(&service, &z, 1, &id, &rev));
        TEST_ASSERT_FALSE(service.snapshot.ready); TEST_ASSERT_TRUE(service.snapshot.valid);
        TEST_ASSERT_EQUAL_UINT64(1, service.snapshot.revision);
        TEST_ASSERT_EQUAL_UINT64(55, id); TEST_ASSERT_EQUAL_UINT64(66, rev);
        irr_fault_reset(&media.fault); init();
        irr_config_status_t status = irr_config_service_recover(&service, &staging);
        if (i == 0) { TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, status); TEST_ASSERT_FALSE(service.snapshot.armed); }
        else { TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, status); TEST_ASSERT_FALSE(service.snapshot.ready); }
    }
}

static void test_fault_boundaries(void)
{
    for (unsigned i = 0; i < 4; ++i) {
        setUp(); recover(); irr_config_zone_t z = zone(); create(&z); z.dose_ul = 11;
        if (i == 0) media.fault.fail_erase_off = RECORD;
        if (i == 1) media.fault.fail_write_off = RECORD;
        if (i == 2) media.fault.fail_sync = true;
        if (i == 3) media.fault.fail_read_off = RECORD;
        uint64_t id = 77, rev = 88;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_upsert(&service, &z, 1, &id, &rev));
        TEST_ASSERT_FALSE(service.snapshot.ready); TEST_ASSERT_EQUAL_UINT64(1, service.snapshot.revision);
        TEST_ASSERT_EQUAL_UINT64(77, id); TEST_ASSERT_EQUAL_UINT64(88, rev);
        irr_fault_reset(&media.fault); init(); recover();
        TEST_ASSERT_FALSE(service.snapshot.armed);
        TEST_ASSERT_EQUAL_UINT64(i < 2 ? 1 : 2, service.snapshot.revision);
    }
}

static void test_corruption_and_order(void)
{
    recover(); irr_config_zone_t z = zone(); create(&z);
    uint8_t original[sizeof(bytes)]; memcpy(original, bytes, sizeof(bytes));
    uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind, len; uint64_t seq;
    TEST_ASSERT_EQUAL_UINT32(RECORD, irr_journal_decode(bytes, RECORD, &seq, &kind, payload, &len));
    uint8_t saved[IRR_JOURNAL_MAX_PAYLOAD]; memcpy(saved, payload, len);
    for (unsigned i = 0; i < 8; ++i) {
        memcpy(bytes, original, sizeof(bytes)); memcpy(payload, saved, len);
        uint8_t k = kind; uint64_t second_seq = 2;
        payload[16] = 2;
        switch (i) {
        case 0: payload[0] = 2; break;
        case 1: k = IRR_JOURNAL_KIND_OP_START; break;
        case 2: payload[16] = 1; break;
        case 3: second_seq = 3; break;
        case 4: payload[8] = 3; break;
        case 5: payload[1] = 1; break; /* noncanonical tombstone */
        case 6: payload[7] = 1; break;
        default: payload[5] = 99; break;
        }
        TEST_ASSERT_EQUAL_UINT32(RECORD, irr_journal_encode(bytes + RECORD, sizeof(bytes) - RECORD,
                                                            second_seq, k, payload, len));
        init(); TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_recover(&service, &staging));
        irr_config_snapshot_t out, before; memset(&out, 0x5a, sizeof(out)); before = out;
        TEST_ASSERT_FALSE(irr_config_service_snapshot(&service, &out));
        TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
    }
    memcpy(bytes, original, sizeof(bytes)); bytes[RECORD - 1] ^= 1; init();
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_recover(&service, &staging));
}

static void test_final_capability_only(void)
{
    recover(); irr_config_zone_t z = zone(); create(&z);
    z.pc_serial = 2; uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    /* Historical PC 1 is no longer commissioned; callback is called only once. */
    rejected_pc = 1; validations = 0; init(); recover(); TEST_ASSERT_EQUAL_UINT(1, validations);
    allow_validate = false; TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_recover(&service, &staging));
    TEST_ASSERT_TRUE(service.snapshot.valid); TEST_ASSERT_FALSE(service.snapshot.ready);
}

static void test_policies_and_recurrence(void)
{
    recover(); irr_config_zone_t z = zone(); z.policy = IRR_CONFIG_SCHEDULE;
    z.soil_serial = 0; z.network = IRR_NETWORK_TRUNK; z.vc_serial = 123;
    z.basis = IRR_CONFIG_PER_ZONE; z.dose_ul = 100; z.volume_limit_ul = 100;
    create(&z);
    uint64_t id, rev;
    for (unsigned kind = IRR_RECUR_WEEKLY; kind <= IRR_RECUR_MONTHLY; ++kind) {
        z.recurrence.kind = (irr_recur_kind_t)kind;
        z.recurrence.weekday_mask = 1; z.recurrence.n_days = 3;
        z.recurrence.anchor_epoch = 86400; z.recurrence.day_of_month = 31;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, service.snapshot.revision, &id, &rev));
    }
    init(); recover();
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_SCHEDULE, service.snapshot.zones[0].policy);
    TEST_ASSERT_EQUAL_INT(IRR_RECUR_MONTHLY, service.snapshot.zones[0].recurrence.kind);
    TEST_ASSERT_EQUAL_UINT(31, service.snapshot.zones[0].recurrence.day_of_month);
    z.recurrence.kind = (irr_recur_kind_t)99;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 4, &id, &rev));
    z.recurrence.kind = IRR_RECUR_DAILY; z.max_runtime_us = INT64_C(1800000001);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 4, &id, &rev));
}

static void test_capacity_full_and_exhaustion(void)
{
    recover(); irr_config_zone_t z = zone();
    for (unsigned i = 0; i < IRR_CONFIG_SERVICE_MAX_ZONES; ++i) {
        z.id = 0; z.pc_serial = 100u + i; create(&z);
    }
    uint64_t id = 9, rev = 9; z.id = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_CAPACITY, irr_config_service_upsert(&service, &z, IRR_CONFIG_SERVICE_MAX_ZONES, &id, &rev));
    TEST_ASSERT_EQUAL_UINT64(9, id); TEST_ASSERT_EQUAL_UINT64(9, rev);
    init(); recover(); TEST_ASSERT_EQUAL_UINT32(IRR_CONFIG_SERVICE_MAX_ZONES, service.snapshot.count);
    service.snapshot.revision = UINT64_MAX - 1u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_EXHAUSTED, irr_config_service_delete(&service, 1, UINT64_MAX - 1u, &rev));
    service.snapshot.revision = IRR_CONFIG_SERVICE_MAX_ZONES; service.snapshot.highwater = UINT64_MAX - 1u;
    service.snapshot.count = IRR_CONFIG_SERVICE_MAX_ZONES - 1u;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_EXHAUSTED, irr_config_service_upsert(&service, &z, IRR_CONFIG_SERVICE_MAX_ZONES, &id, &rev));
    setUp(); irr_config_service_init(&service, &media, 0, RECORD, validate, prepare, NULL); recover();
    create(&z); z.dose_ul = 11; unsigned p = prepares;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_FULL, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_EQUAL_UINT(p, prepares); TEST_ASSERT_TRUE(service.snapshot.ready);
}

static void test_geometry_and_callbacks(void)
{
    irr_config_snapshot_t out, before; memset(&out, 0xa5, sizeof(out)); before = out;
    TEST_ASSERT_FALSE(irr_config_service_snapshot(&service, &out)); TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
    irr_config_service_init(&service, &media, 0, 100, NULL, prepare, NULL);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_recover(&service, &staging));
    irr_config_service_init(&service, &media, 8190, 100, validate, prepare, NULL);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_recover(&service, &staging));
    media.erase_size = 16; init(); TEST_ASSERT_EQUAL_INT(IRR_CONFIG_IO, irr_config_service_recover(&service, &staging));
}

static void test_prepare_scope_and_sparse_ids_survive_recovery(void)
{
    recover();
    irr_config_zone_t z = zone();
    create(&z);
    TEST_ASSERT_FALSE(prepared_old_present); TEST_ASSERT_TRUE(prepared_new_present);
    TEST_ASSERT_EQUAL_UINT64(z.id, prepared_new.id);
    uint64_t id, rev;
    z.pc_serial = 2;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_TRUE(prepared_old_present); TEST_ASSERT_TRUE(prepared_new_present);
    TEST_ASSERT_EQUAL_UINT32(1, prepared_old.pc_serial);
    TEST_ASSERT_EQUAL_UINT32(2, prepared_new.pc_serial);
    for (unsigned i = 2; i <= 4; ++i) { z.id = 0; z.pc_serial = i + 10; create(&z); }
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_delete(&service, 2, 5, &rev));
    TEST_ASSERT_TRUE(prepared_old_present); TEST_ASSERT_FALSE(prepared_new_present);
    TEST_ASSERT_EQUAL_UINT64(2, prepared_old.id);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_delete(&service, 4, 6, &rev));
    init(); recover();
    TEST_ASSERT_EQUAL_UINT64(4, service.snapshot.highwater);
    TEST_ASSERT_EQUAL_UINT32(2, service.snapshot.count);
    z.id = 0; z.pc_serial = 50;
    TEST_ASSERT_EQUAL_UINT64(5, create(&z));
}

static void test_binding_conflicts_reject_before_prepare_or_write(void)
{
    recover();
    irr_config_zone_t z = zone(); create(&z);
    uint32_t head = service.journal.head;
    unsigned p = prepares;
    z.id = 0;
    uint64_t id = 99, rev = 99;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    z.vc_serial = 123; /* cannot overlay a VC on a whole-outlet zone */
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_EQUAL_UINT32(head, service.journal.head);
    TEST_ASSERT_EQUAL_UINT(p, prepares);
    TEST_ASSERT_EQUAL_UINT64(99, id);
    z.outlet = 1; create(&z);
    z.id = 0; z.pc_serial = 2;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 2, &id, &rev));
}

static void test_complete_selected_fields_round_trip_and_staging_alias_rejection(void)
{
    recover();
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_recover(&service, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_recover(&service, &service.snapshot));
    TEST_ASSERT_TRUE(service.snapshot.ready);
    irr_config_zone_t z = zone();
    z.vc_serial = 88; z.outlet = 3; z.network = IRR_NETWORK_TRUNK;
    z.recurrence.kind = IRR_RECUR_N_DAYS; z.recurrence.n_days = 14;
    z.recurrence.anchor_epoch = INT64_C(1735689600);
    z.recurrence.hour = 13; z.recurrence.minute = 14;
    z.moisture.soak_minutes = 12345; z.moisture.max_sample_age_us = 987654;
    z.moisture.sensor_warmup_us = 123456; z.max_runtime_us = 10001;
    create(&z);
    irr_config_zone_t expected = service.snapshot.zones[0];
    init(); recover();
    TEST_ASSERT_EQUAL_MEMORY(&expected, &service.snapshot.zones[0], sizeof(expected));
    TEST_ASSERT_FALSE(service.snapshot.armed);
}

static void test_four_plant_zone_and_per_plant_volume_are_not_conflated(void)
{
    recover();
    irr_config_zone_t z = zone();
    z.basis = IRR_CONFIG_PER_ZONE;
    create(&z);
    TEST_ASSERT_EQUAL_UINT64(10, service.snapshot.zones[0].moisture.dose_ul);
    z.basis = IRR_CONFIG_PER_PLANT;
    uint64_t id, rev;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_EQUAL_UINT64(40, service.snapshot.zones[0].moisture.dose_ul);
    z.plant_count = 5;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &z, 2, &id, &rev));
    TEST_ASSERT_EQUAL_UINT64(2, service.snapshot.revision);
}

static void test_maximum_vcs_and_remaining_pyramid_outlets_survive_recovery(void)
{
    recover();
    irr_config_zone_t z = zone();
    z.network = IRR_NETWORK_TRUNK;
    z.plant_count = 1;
    for (unsigned i = 0; i < 32; ++i) {
        z.id = 0;
        z.vc_serial = 100u + i;
        z.soil_serial = z.vc_serial;
        TEST_ASSERT_EQUAL_UINT64(i + 1u, create(&z));
    }
    z.network = IRR_NETWORK_PYRAMID;
    z.vc_serial = 0;
    z.policy = IRR_CONFIG_SCHEDULE;
    z.soil_serial = 0;
    z.plant_count = 4;
    for (uint8_t outlet = 1; outlet < 4; ++outlet) {
        z.id = 0;
        z.outlet = outlet;
        TEST_ASSERT_EQUAL_UINT64(32u + outlet, create(&z));
    }
    TEST_ASSERT_EQUAL_UINT32(35, service.snapshot.count);
    init();
    recover();
    TEST_ASSERT_EQUAL_UINT32(35, service.snapshot.count);
    TEST_ASSERT_EQUAL_UINT64(35, service.snapshot.revision);
    TEST_ASSERT_FALSE(service.snapshot.armed);
    for (unsigned i = 0; i < 35; ++i) {
        const irr_config_zone_t *saved = &service.snapshot.zones[i];
        TEST_ASSERT_EQUAL_UINT64(i + 1u, saved->id);
        TEST_ASSERT_EQUAL_UINT32(1, saved->pc_serial);
        TEST_ASSERT_EQUAL_UINT32(i < 32 ? 100u + i : 0, saved->vc_serial);
        TEST_ASSERT_EQUAL_UINT8(i < 32 ? 0 : i - 31u, saved->outlet);
        TEST_ASSERT_EQUAL_INT(i < 32 ? IRR_NETWORK_TRUNK : IRR_NETWORK_PYRAMID,
                              saved->network);
    }
}

static void test_eight_plant_pyramid_basis_and_overflow(void)
{
    recover();
    irr_config_zone_t z = zone();
    z.plant_count = 8;
    create(&z);
    TEST_ASSERT_EQUAL_UINT64(80, service.snapshot.zones[0].moisture.dose_ul);
    uint64_t id = 0, rev = 0;
    z.basis = IRR_CONFIG_PER_ZONE;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK,
        irr_config_service_upsert(&service, &z, 1, &id, &rev));
    TEST_ASSERT_EQUAL_UINT64(10, service.snapshot.zones[0].moisture.dose_ul);
    init();
    recover();
    TEST_ASSERT_EQUAL_UINT8(8, service.snapshot.zones[0].plant_count);
    TEST_ASSERT_EQUAL_UINT64(10, service.snapshot.zones[0].moisture.dose_ul);
    z.basis = IRR_CONFIG_PER_PLANT;
    z.dose_ul = UINT64_MAX / 8u + 1u;
    z.volume_limit_ul = UINT64_MAX - 1u;
    uint32_t head = service.journal.head;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID,
        irr_config_service_upsert(&service, &z, 2, &id, &rev));
    TEST_ASSERT_EQUAL_UINT32(head, service.journal.head);
    TEST_ASSERT_EQUAL_UINT64(2, service.snapshot.revision);
}

static void test_canonical_digest_ignores_order_and_unused_fields_without_io(void)
{
    recover();
    irr_config_zone_t a = zone(); create(&a);
    irr_config_zone_t b = zone(); b.outlet = 1; create(&b);
    irr_config_snapshot_t snapshot = service.snapshot;
    uint8_t expected[32], actual[32], original[sizeof(bytes)];
    memcpy(original, bytes, sizeof(original));
    unsigned old_prepares = prepares, old_validations = validations;
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot, expected));
    irr_config_zone_t swap = snapshot.zones[0];
    snapshot.zones[0] = snapshot.zones[1]; snapshot.zones[1] = swap;
    snapshot.zones[0].recurrence.n_days = 123; // unused for DAILY
    snapshot.zones[0].moisture.dose_ul = 999; // derived, not authoritative input
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot, actual));
    TEST_ASSERT_EQUAL_MEMORY(expected, actual, sizeof(actual));
    TEST_ASSERT_EQUAL_MEMORY(original, bytes, sizeof(bytes));
    TEST_ASSERT_EQUAL_UINT(old_prepares, prepares);
    TEST_ASSERT_EQUAL_UINT(old_validations, validations);
    ++snapshot.revision;
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot, actual));
    TEST_ASSERT_TRUE(memcmp(expected, actual, sizeof(actual)) != 0);
    snapshot = service.snapshot; ++snapshot.highwater;
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot, actual));
    TEST_ASSERT_TRUE(memcmp(expected, actual, sizeof(actual)) != 0);
    snapshot = service.snapshot; ++snapshot.zones[0].dose_ul;
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&snapshot, actual));
    TEST_ASSERT_TRUE(memcmp(expected, actual, sizeof(actual)) != 0);
    init(); recover();
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&service.snapshot, actual));
    TEST_ASSERT_EQUAL_MEMORY(expected, actual, sizeof(actual));
}

static void test_canonical_digest_rejects_invalid_authority_without_output_change(void)
{
    recover(); irr_config_zone_t z = zone(); create(&z);
    uint8_t out[32], before[32];
    memset(before, 0xa5, sizeof(before));
    for (unsigned bad = 0; bad < 8; ++bad) {
        irr_config_snapshot_t snapshot = service.snapshot;
        switch (bad) {
        case 0: snapshot.ready = false; break;
        case 1: snapshot.valid = false; break;
        case 2: snapshot.count = IRR_CONFIG_SERVICE_MAX_ZONES + 1u; break;
        case 3: snapshot.highwater = 0; break;
        case 4: snapshot.revision = UINT64_MAX; break;
        case 5: snapshot.zones[0].dose_ul = UINT64_MAX; break;
        case 6: snapshot.count = 2; snapshot.zones[1] = snapshot.zones[0]; break;
        default: snapshot.highwater = UINT64_MAX; break;
        }
        memcpy(out, before, sizeof(out));
        TEST_ASSERT_FALSE(irr_config_snapshot_digest(&snapshot, out));
        TEST_ASSERT_EQUAL_MEMORY(before, out, sizeof(out));
    }
    TEST_ASSERT_FALSE(irr_config_snapshot_digest(NULL, out));
    TEST_ASSERT_FALSE(irr_config_snapshot_digest(&service.snapshot, NULL));
}

static void test_checkpoint_digest_binds_qualification_and_preserves_failures(void)
{
    recover(); irr_config_zone_t z = zone(); create(&z);
    uint8_t qualification[32] = {1}, expected[32], actual[32], config[32];
    TEST_ASSERT_TRUE(irr_config_checkpoint_digest(&service.snapshot, qualification, expected));
    TEST_ASSERT_TRUE(irr_config_snapshot_digest(&service.snapshot, config));
    TEST_ASSERT_TRUE(memcmp(config, expected, sizeof(config)) != 0);
    qualification[0] = 2;
    TEST_ASSERT_TRUE(irr_config_checkpoint_digest(&service.snapshot, qualification, actual));
    TEST_ASSERT_TRUE(memcmp(actual, expected, sizeof(actual)) != 0);
    qualification[0] = 1;
    TEST_ASSERT_TRUE(irr_config_checkpoint_digest(&service.snapshot, qualification, actual));
    TEST_ASSERT_EQUAL_MEMORY(expected, actual, sizeof(actual));
    memset(qualification, 0, sizeof(qualification));
    memset(actual, 0xa5, sizeof(actual));
    uint8_t before[32]; memcpy(before, actual, sizeof(before));
    TEST_ASSERT_FALSE(irr_config_checkpoint_digest(&service.snapshot, qualification, actual));
    TEST_ASSERT_EQUAL_MEMORY(before, actual, sizeof(actual));
    qualification[0] = 1;
    TEST_ASSERT_FALSE(irr_config_checkpoint_digest(NULL, qualification, actual));
    TEST_ASSERT_FALSE(irr_config_checkpoint_digest(&service.snapshot, NULL, actual));
    TEST_ASSERT_FALSE(irr_config_checkpoint_digest(&service.snapshot, qualification, NULL));
    service.snapshot.ready = false;
    TEST_ASSERT_FALSE(irr_config_checkpoint_digest(&service.snapshot, qualification, actual));
    TEST_ASSERT_EQUAL_MEMORY(before, actual, sizeof(actual));
}

static void test_permanent_budget_feasibility_uses_effective_dose_not_ceiling(void)
{
    irr_config_zone_t z = zone();
    z.id = 1;
    irr_config_zone_t before = z;
    TEST_ASSERT_TRUE(irr_config_zone_budget_feasible(&z, 100, 60, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 61, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 60, 39));
    TEST_ASSERT_EQUAL_MEMORY(&before, &z, sizeof(z));
    z.basis = IRR_CONFIG_PER_ZONE;
    z.dose_ul = 40;
    TEST_ASSERT_TRUE(irr_config_zone_budget_feasible(&z, 100, 60, 40));
    z.dose_ul = 41;
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 60, 40));
    z.policy = IRR_CONFIG_OFF;
    z.dose_ul = UINT64_MAX;
    z.max_runtime_us = -1;
    z.volume_limit_ul = UINT64_MAX;
    z.recurrence.kind = IRR_RECUR_NONE;
    TEST_ASSERT_TRUE(irr_config_zone_budget_feasible(&z, 100, 60, 40));
}

static void test_budget_feasibility_refuses_unknown_invalid_and_overflow(void)
{
    irr_config_zone_t z = zone();
    z.id = 1;
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(NULL, 100, 0, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 0, 0, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, UINT64_MAX, 0, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 100, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 101, 40));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 0, 0));
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 0, UINT64_MAX));
    z.dose_ul = 0;
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, 100, 0, 40));
    z.dose_ul = UINT64_MAX;
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, UINT64_MAX - 1, 0, UINT64_MAX - 1));
    z.dose_ul = UINT64_MAX / 4 + 1;
    TEST_ASSERT_FALSE(irr_config_zone_budget_feasible(&z, UINT64_MAX - 1, 0, UINT64_MAX - 1));
}

static bool validate_commissioned_budget(void *ctx, const irr_config_zone_t *z)
{
    (void)ctx;
    return irr_config_zone_budget_feasible(z, 100, 60, 40);
}

static void test_recovery_revalidates_permanent_budget_without_rewriting_media(void)
{
    recover();
    irr_config_zone_t z = zone();
    z.dose_ul = 11; /* Historical valid syntax, effective44 exceeds new cap40. */
    create(&z);
    uint8_t before[sizeof(bytes)];
    memcpy(before, bytes, sizeof(bytes));
    unsigned prior_prepares = prepares;
    irr_config_service_init(&service, &media, 0, sizeof(bytes),
        validate_commissioned_budget, prepare, NULL);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_recover(&service, &staging));
    TEST_ASSERT_FALSE(service.snapshot.ready);
    TEST_ASSERT_FALSE(service.snapshot.valid);
    TEST_ASSERT_FALSE(service.snapshot.armed);
    TEST_ASSERT_EQUAL_UINT(prior_prepares, prepares);
    TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes));
}

static void test_draft_validation_is_pure_and_shared_with_save(void)
{
    recover();
    irr_config_zone_t z = zone();
    uint8_t before[sizeof(bytes)]; memcpy(before, bytes, sizeof(bytes));
    irr_config_service_t prior = service;
    irr_config_validation_t result;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_validate(&service, &z, 0, &result));
    TEST_ASSERT_TRUE(result.valid); TEST_ASSERT_EQUAL_UINT64(1, result.normalized_candidate.id);
    TEST_ASSERT_EQUAL_UINT64(40, result.effective_dose_ul);
    TEST_ASSERT_EQUAL_UINT64(40, result.normalized_candidate.moisture.dose_ul);
    TEST_ASSERT_EQUAL_MEMORY(&prior, &service, sizeof(service));
    TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes)); TEST_ASSERT_EQUAL_UINT(0, prepares);
    const irr_config_zone_t canonical = result.normalized_candidate;
    create(&z); TEST_ASSERT_EQUAL_MEMORY(&canonical, &service.snapshot.zones[0], sizeof(canonical));
    for (unsigned i = 0; i < 6; ++i) {
        irr_config_zone_t bad = z;
        const char *reason = NULL;
        switch (i) {
        case 0: bad.dose_ul = UINT64_MAX; reason = "scaled_dose_overflow"; break;
        case 1: bad.max_runtime_us = 1800000001; reason = "runtime_exceeds_window"; break;
        case 2: bad.moisture.wet_threshold_permille = 100; reason = "invalid_moisture_limits"; break;
        case 3: bad.soil_serial = 0; reason = "soil_binding_required"; break;
        case 4: bad.pc_serial = 99; reason = "commissioning_projection_or_budget"; break;
        default: bad.id = 0; reason = "conflicting_route"; break;
        }
        prior = service; memcpy(before, bytes, sizeof(bytes)); unsigned count = prepares;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, irr_config_service_validate(&service, &bad, 1, &result));
        TEST_ASSERT_FALSE(result.valid); TEST_ASSERT_EQUAL_STRING(reason, result.reason);
        uint64_t id = 0, revision = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, irr_config_service_upsert(&service, &bad, 1, &id, &revision));
        TEST_ASSERT_EQUAL_MEMORY(&prior, &service, sizeof(service));
        TEST_ASSERT_EQUAL_MEMORY(before, bytes, sizeof(bytes)); TEST_ASSERT_EQUAL_UINT(count, prepares);
    }
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, irr_config_service_validate(&service, &z, 0, &result));
    service.snapshot.ready = false;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_NOT_READY, irr_config_service_validate(&service, &z, 1, &result));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_draft_validation_is_pure_and_shared_with_save);
    RUN_TEST(test_permanent_budget_feasibility_uses_effective_dose_not_ceiling);
    RUN_TEST(test_budget_feasibility_refuses_unknown_invalid_and_overflow);
    RUN_TEST(test_recovery_revalidates_permanent_budget_without_rewriting_media);
    RUN_TEST(test_checkpoint_digest_binds_qualification_and_preserves_failures);
    RUN_TEST(test_canonical_digest_ignores_order_and_unused_fields_without_io);
    RUN_TEST(test_canonical_digest_rejects_invalid_authority_without_output_change);
    RUN_TEST(test_cas_noop_and_restart);
    RUN_TEST(test_validation_and_busy);
    RUN_TEST(test_all_torn_positions);
    RUN_TEST(test_fault_boundaries);
    RUN_TEST(test_corruption_and_order);
    RUN_TEST(test_final_capability_only);
    RUN_TEST(test_policies_and_recurrence);
    RUN_TEST(test_capacity_full_and_exhaustion);
    RUN_TEST(test_geometry_and_callbacks);
    RUN_TEST(test_prepare_scope_and_sparse_ids_survive_recovery);
    RUN_TEST(test_binding_conflicts_reject_before_prepare_or_write);
    RUN_TEST(test_complete_selected_fields_round_trip_and_staging_alias_rejection);
    RUN_TEST(test_four_plant_zone_and_per_plant_volume_are_not_conflated);
    RUN_TEST(test_maximum_vcs_and_remaining_pyramid_outlets_survive_recovery);
    RUN_TEST(test_eight_plant_pyramid_basis_and_overflow);
    return UNITY_END();
}

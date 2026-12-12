// Requirements: FLS-T-005
#include "unity.h"
#include "shared/data/operation_compact.h"
#include "shared/comm/sha256.h"

#include <string.h>

#define SIZE 16384u
_Alignas(irr_operation_budget_t) static uint8_t source[SIZE];
static uint8_t destination[SIZE], saved[SIZE], exported[SIZE];
static irr_media_t sm, dm;
static irr_operation_store_t ss, ds, writer;
static irr_operation_budget_t sb, db, wb;
static irr_operation_compact_policy_t policies[IRR_OPERATION_COMPACT_MAX_ZONES];
static irr_operation_compact_request_t request;
static unsigned applies;

void setUp(void) {}
void tearDown(void) {}

static void put64(uint8_t *p, uint64_t value)
{
    for (unsigned i = 0u; i < 8u; ++i) p[i] = (uint8_t)(value >> (8u * i));
}

static bool codec(void *ctx, const uint8_t *p, uint8_t n, bool apply)
{
    (void)ctx;
    if (apply) ++applies;
    return n == 80u && p[0] == 1u && p[79] <= 1u;
}

static bool future_codec(void *ctx, const uint8_t *p, uint8_t n, bool apply)
{
    (void)ctx;
    (void)p;
    (void)apply;
    return n == 80u;
}

static bool replacement_codec(void *ctx, const uint8_t *p, uint8_t n, bool apply)
{
    return codec(ctx, p, n, apply) || (n == 98u && p[0] == 2u && p[97] == 0u);
}

static bool multistart_codec(void *ctx, const uint8_t *p, uint8_t n, bool apply)
{
    return replacement_codec(ctx, p, n, apply) ||
        (n == 105u && p[0] == 3u && p[97] == 0u && p[98] == 2u &&
         p[99] == 12u && p[100] == 30u && p[101] == 0u && p[102] == 0u &&
         p[103] == 0u && p[104] == 0u);
}

static bool permissive_codec(void *ctx, const uint8_t *p, uint8_t n, bool apply)
{
    (void)ctx; (void)p; (void)n;
    if (apply) ++applies;
    return true;
}

static void reset(void)
{
    memset(source, 0xff, sizeof(source));
    memset(destination, 0xff, sizeof(destination));
    irr_media_init(&sm, IRR_MEDIA_FRAM, source, SIZE, 1u);
    irr_media_init(&dm, IRR_MEDIA_FRAM, destination, SIZE, 1u);
    memset(&request, 0, sizeof(request));
    request.source = (irr_operation_compact_region_t){&sm, 0u, SIZE};
    request.destination = (irr_operation_compact_region_t){&dm, 0u, SIZE};
    request.expected_identity.bytes[0] = 7u;
    request.source_offline_exclusive = true;
    request.destination_explicit_blank = true;
    request.policy_v1_approved = true;
    request.policy_codec = codec;
    request.workspace = (irr_operation_compact_workspace_t){&ss, &ds, &sb, &db,
        policies, IRR_OPERATION_COMPACT_MAX_ZONES};
    applies = 0u;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_provision_empty(&sm, 0u, SIZE, &request.expected_identity));
    irr_operation_store_init(&writer, &sm, 0u, SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&writer, &request.expected_identity));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&writer));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&writer, codec, NULL));
    (void)irr_operation_store_recover(&writer);
    TEST_ASSERT_TRUE(writer.ready);
}

static void guard(void)
{
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_open_run_guard(&writer, 0, NULL));
}

static void policy(uint64_t zone, uint8_t value)
{
    uint8_t p[80] = {1u};
    put64(p + 2, zone);
    p[34] = value;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_POLICY, p, sizeof(p)));
}

static void admit(uint8_t version, uint64_t id)
{
    uint8_t p[112] = {0};
    p[0] = version;
    p[1] = IRR_OP_TRIGGER_MANUAL;
    put64(p + 2, id);
    put64(p + 10, 1u);
    p[18] = 3u;
    put64(p + 22, 100u);
    put64(p + 38, INT64_MAX);
    put64(p + 46, INT64_MAX - 1u);
    put64(p + 54, 1u);
    p[62] = 2u;
    p[66] = 1u;
    p[70] = 3u;
    p[95] = (uint8_t)id;
    uint8_t len = version == 1u ? 62u : version == 2u ? 95u : 112u;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_ADMIT, p, len));
}

static void terminal(uint64_t id, bool uncertain)
{
    uint8_t p[45] = {3u};
    put64(p + 1, id);
    p[9] = uncertain ? IRR_OP_OUTCOME_UNCERTAIN : IRR_OP_OUTCOME_CANCELLED;
    p[11] = IRR_ISOLATION_MECHANICAL;
    put64(p + 36, 3u);
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_TERMINAL, p, sizeof(p)));
}

static void dispatch(uint64_t id)
{
    uint8_t p[18] = {2u};
    put64(p + 1, id);
    p[9] = IRR_OP_PHASE_OPENING;
    put64(p + 10, 2u);
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_DISPATCH_INTENT, p, sizeof(p)));
}

static irr_operation_compact_summary_t run(void)
{
    irr_operation_compact_summary_t out = {0};
    memcpy(saved, source, SIZE);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_COMPACT_OK, irr_operation_compact_export(&request, &out));
    TEST_ASSERT_TRUE(out.verified);
    TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
    TEST_ASSERT_EQUAL_UINT(0u, applies);
    TEST_ASSERT_FALSE(ss.run_guard_owned);
    TEST_ASSERT_FALSE(ds.run_guard_owned);
    return out;
}

static void fails_without_mutation(irr_operation_compact_status_t expected)
{
    irr_operation_compact_summary_t out, before;
    memset(&out, 0x5a, sizeof(out));
    before = out;
    memcpy(saved, source, SIZE);
    memcpy(exported, destination, SIZE);
    TEST_ASSERT_EQUAL_INT(expected, irr_operation_compact_export(&request, &out));
    TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
    TEST_ASSERT_EQUAL_MEMORY(exported, destination, SIZE);
    TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
}

static const uint8_t checkpoint_config_digest[32] = {0x42u};

/* Synthetic caller codec: SHA-256 of the two final per-zone payloads in zone
 * order. This exercises the exporter callback, not the runtime's digest format. */
static bool final_policy_digest(const irr_operation_store_t *store,
                               uint8_t digest[32], uint32_t *count)
{
    uint8_t latest[2][80] = {{0}};
    bool seen[2] = {false, false};
    uint32_t off = 0u;
    while (off < store->journal.head) {
        uint8_t buf[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
        uint8_t p[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint32_t want = store->journal.head - off;
        if (want > sizeof(buf)) want = sizeof(buf);
        if (irr_media_read(store->journal.media, store->journal.base_off + off, buf, want) != 0)
            return false;
        uint32_t n = irr_journal_decode(buf, want, NULL, &kind, p, &len);
        if (n == 0u) return false;
        if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
            if (len != 80u || (p[2] != 1u && p[2] != 2u)) return false;
            unsigned zone = p[2] - 1u;
            memcpy(latest[zone], p, len);
            seen[zone] = true;
        }
        off += n;
    }
    irr_sha256_ctx_t hash;
    if (!irr_sha256_init(&hash)) return false;
    *count = 0u;
    for (unsigned i = 0u; i < 2u; ++i) {
        if (!seen[i]) continue;
        if (!irr_sha256_update(&hash, latest[i], sizeof(latest[i]))) return false;
        ++*count;
    }
    return irr_sha256_final(&hash, digest);
}

static bool checkpoint_codec(void *ctx, const irr_operation_store_t *store)
{
    (void)ctx;
    irr_operation_store_run_state_t state;
    uint8_t digest[32];
    uint32_t count;
    return irr_operation_store_run_state(store, &state) && state.closed &&
        !state.revoked && !state.owned && state.close.config_revision == 7u &&
        memcmp(state.close.config_digest, checkpoint_config_digest, sizeof(checkpoint_config_digest)) == 0 &&
        final_policy_digest(store, digest, &count) && state.close.policy_count == count &&
        memcmp(state.close.policy_digest, digest, sizeof(digest)) == 0;
}

static irr_operation_store_open_t clean_open_request(irr_time_us now)
{
    irr_operation_store_open_t open = {0};
    open.explicit_enable_intent = true;
    open.config_revision = 7u;
    open.now_us = now;
    memcpy(open.config_digest, checkpoint_config_digest, sizeof(open.config_digest));
    return open;
}

static void clean_cycles(bool legacy_first)
{
    reset();
    request.checkpoint_codec = checkpoint_codec;
    for (unsigned cycle = 1u; cycle <= 3u; ++cycle) {
        if (cycle == 1u && legacy_first) guard();
        else {
            irr_operation_store_open_t open = clean_open_request(cycle * 100);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_open_next_run(&writer, &open, NULL));
        }
        policy(1u, (uint8_t)(cycle * 10u));
        irr_operation_admission_t a = {0};
        a.request.trigger = IRR_OP_TRIGGER_MANUAL;
        a.request.zone_id = 1u;
        a.request.expected_config_revision = 7u;
        a.request.requested_volume_ul = 100u;
        a.request.window_close_us = IRR_TIME_NEVER;
        a.request.expiry_us = INT64_MAX - 1;
        a.request.client_key.bytes[0] = (uint8_t)cycle;
        a.binding.pc_serial = 2u;
        a.binding.vc_serial = 1u;
        a.binding.physical_outlet = 3u;
        irr_operation_id_t id;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&writer, &a, cycle * 100 + 1, &id, NULL));
        irr_operation_result_t t = {0};
        t.id = id;
        t.outcome = IRR_OP_OUTCOME_CANCELLED;
        t.finished_us = cycle * 100 + 2;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&writer, &t, NULL));
        policy(2u, (uint8_t)cycle);
        policy(1u, (uint8_t)(cycle * 10u + 1u));
        irr_operation_store_close_t close = {0};
        close.desired_enable_on_restart = cycle != 3u;
        close.quiescence_basis = IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP;
        close.run_token = writer.run_guard_id;
        close.operation_id_highwater = writer.next_id - 1u;
        close.config_revision = 7u;
        close.now_us = cycle * 100 + 3;
        close.quiescence_generation = cycle;
        memcpy(close.config_digest, checkpoint_config_digest, sizeof(close.config_digest));
        TEST_ASSERT_TRUE(final_policy_digest(&writer, close.policy_digest, &close.policy_count));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_close_run(&writer, &close));
    }
}

static void test_three_clean_runs_move_v2_frames_preserve_tokens_keys_and_cold_state(void)
{
    for (unsigned legacy = 0u; legacy < 2u; ++legacy) {
        clean_cycles(legacy != 0u);
        uint64_t token = legacy != 0u ? 4u : 3u;
        irr_operation_compact_summary_t out = run();
        TEST_ASSERT_EQUAL_UINT32(7u, out.removed_policy_records);
        TEST_ASSERT_EQUAL_UINT64(token, out.run_guard_id);
        TEST_ASSERT_EQUAL_UINT64(token, out.run_state.run_token_highwater);
        TEST_ASSERT_EQUAL_UINT64(token, out.run_state.previous_closed_token);
        TEST_ASSERT_EQUAL_UINT64(token, out.run_state.close.run_token);
        TEST_ASSERT_EQUAL_UINT64(7u, out.run_state.config_revision);
        TEST_ASSERT_EQUAL_UINT64(3u, out.high_water_id);
        TEST_ASSERT_EQUAL_UINT64(4u, out.next_id);
        TEST_ASSERT_TRUE(out.run_state.closed);
        TEST_ASSERT_FALSE(out.run_state.revoked);
        TEST_ASSERT_FALSE(out.run_state.owned);
        TEST_ASSERT_FALSE(out.run_state.close.desired_enable_on_restart);
        TEST_ASSERT_TRUE(irr_operation_store_control_suspended(&ds));
        TEST_ASSERT_TRUE(checkpoint_codec(NULL, &ds));
        for (unsigned i = 1u; i <= 3u; ++i) {
            irr_operation_key_t key = {{0}};
            key.bytes[0] = (uint8_t)i;
            irr_operation_store_entry_t entry;
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_key(&ds, &key, &entry));
            TEST_ASSERT_EQUAL_UINT64(i, entry.view.id);
            TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, entry.view.outcome);
        }
        irr_operation_store_open_t open = clean_open_request(400);
        uint64_t next_token;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_open_next_run(&ds, &open, &next_token));
        TEST_ASSERT_EQUAL_UINT64(token + 1u, next_token);
        TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
    }
}

static void test_closed_checkpoint_requires_codec_and_revocation_remains_ineligible(void)
{
    clean_cycles(false);
    request.checkpoint_codec = NULL;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    request.checkpoint_codec = checkpoint_codec;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_suspend_run_durable(&writer, 400));
    request.checkpoint_codec = NULL; /* Ineligible history is preserved, not adopted. */
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_TRUE(out.run_state.closed);
    TEST_ASSERT_TRUE(out.run_state.revoked);
    TEST_ASSERT_FALSE(out.run_state.owned);
    irr_operation_store_open_t open = clean_open_request(500);
    TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_STORE_OK, irr_operation_store_open_next_run(&ds, &open, NULL));
    TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
}

static void test_invalid_closed_digest_count_and_policy_mode_never_prune_repaired(void)
{
    for (unsigned invalid = 0u; invalid < 4u; ++invalid) {
        clean_cycles(false);
        uint32_t off = 0u;
        bool changed = false;
        while (off < writer.journal.head) {
            uint8_t p[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
            uint64_t seq;
            uint32_t n = irr_journal_decode(source + off, writer.journal.head - off,
                &seq, &kind, p, &len);
            TEST_ASSERT_NOT_EQUAL(0u, n);
            if ((invalid < 2u && kind == IRR_JOURNAL_KIND_CLEAN_CLOSE &&
                 off + n == writer.journal.head) ||
                (invalid == 2u && kind == IRR_JOURNAL_KIND_OP_POLICY && !changed)) {
                if (invalid == 0u) p[84] ^= 1u; /* Valid framing, wrong final digest. */
                else if (invalid == 1u) p[116] ^= 1u; /* Wrong final policy count. */
                else p[79] = 2u; /* Invalid obsolete mode must still be decoded. */
                TEST_ASSERT_EQUAL_UINT32(n, irr_journal_encode(source + off, n, seq, kind, p, len));
                changed = true;
            }
            off += n;
        }
        if (invalid == 3u) {
            policy(1u, 99u); /* Policy mutation while CLOSED is not repairable. */
        } else TEST_ASSERT_TRUE(changed);
        fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    }
}

static void test_interleaved_zones_all_legacy_admits_and_evicted_uncertainty(void)
{
    reset();
    guard();
    policy(1u, 1u);
    admit(1u, 41u);
    terminal(41u, false);
    policy(2u, 2u);
    admit(2u, 42u);
    dispatch(42u);
    terminal(42u, true);
    for (uint64_t id = 43u; id < 54u; ++id) {
        policy(1u, (uint8_t)id);
        admit(4u, id);
        terminal(id, false);
    }
    policy(2u, 99u);
    admit(4u, 54u);
    dispatch(54u); /* Active uncertain recovery classification must survive. */
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(12u, out.removed_policy_records);
    TEST_ASSERT_EQUAL_UINT32(12u * 95u, out.reclaimed_bytes);
    TEST_ASSERT_EQUAL_UINT64(54u, out.high_water_id);
    TEST_ASSERT_EQUAL_UINT64(55u, out.next_id);
    TEST_ASSERT_EQUAL_UINT64(2u, out.run_guard_id);
    TEST_ASSERT_TRUE(ss.recovery_latched);
    TEST_ASSERT_TRUE(ds.recovery_latched);
    irr_operation_key_t key = {{43u}};
    irr_operation_store_entry_t a, b;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_key(&ss, &key, &a));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_key(&ds, &key, &b));
    TEST_ASSERT_EQUAL_UINT64(43u, b.view.id);
    TEST_ASSERT_EQUAL_INT(a.view.outcome, b.view.outcome);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&ds, 42u, &b));
    TEST_ASSERT_TRUE(b.recovery_required);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_find_id(&ds, 54u, &b));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_RECOVERY_UNCERTAIN_AFTER_DISPATCH, b.recovery);
}

static void test_no_policy_and_repeated_export_have_no_additional_gain(void)
{
    reset();
    guard();
    admit(2u, 78u);
    request.require_budget = true; /* Readable legacy history is not upgraded. */
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(0u, out.reclaimed_bytes);
    TEST_ASSERT_EQUAL_MEMORY(source, destination, SIZE);
    reset();
    guard();
    policy(1u, 1u);
    policy(1u, 2u);
    out = run();
    TEST_ASSERT_EQUAL_UINT32(95u, out.reclaimed_bytes);
    memcpy(source, destination, SIZE);
    memset(destination, 0xff, SIZE);
    out = run();
    TEST_ASSERT_EQUAL_UINT32(0u, out.removed_policy_records);
    TEST_ASSERT_EQUAL_MEMORY(source, destination, SIZE);
    reset();
    guard();
    admit(2u, UINT64_MAX - 1u);
    out = run();
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX - 1u, out.high_water_id);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, out.next_id);
}

static void test_nonzero_regions_and_nor_keep_bytes_outside_destination(void)
{
    reset();
    guard();
    policy(1u, 1u);
    policy(1u, 2u);
    uint32_t source_bytes = writer.journal.head;
    memmove(source + 256u, source, source_bytes);
    memset(source, 0xa5, 256u);
    memset(source + 256u + source_bytes, 0xff, SIZE - 256u - source_bytes);
    source[SIZE - 1u] = 0x5au; /* Outside the qualified source region. */
    request.source.base_off = 256u;
    request.source.region_size = SIZE - 512u;
    memset(destination, 0xa5, 128u);
    destination[SIZE - 1u] = 0x5au;
    request.destination.base_off = 128u;
    request.destination.region_size = SIZE - 256u;
    dm.kind = IRR_MEDIA_NOR;
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(source_bytes - 95u, out.destination_bytes);
    for (unsigned i = 0u; i < 128u; ++i) TEST_ASSERT_EQUAL_HEX8(0xa5u, destination[i]);
    TEST_ASSERT_EQUAL_HEX8(0x5au, destination[SIZE - 1u]);
}

static void test_budget_v5_inventory_rebase_prefix_and_guard_are_preserved(void)
{
    reset();
    /* Attach before replay: budget bootstrap precedes the guard. */
    irr_operation_store_init(&writer, &sm, 0u, SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&writer, &wb));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(&writer, true));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&writer, &request.expected_identity));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&writer));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&writer, codec, NULL));
    (void)irr_operation_store_recover(&writer);
    irr_operation_budget_profile_t profile = {0};
    profile.id = 7u;
    profile.capacity_ul = 100000u;
    profile.reserve_ul = 1000u;
    profile.count = 2u;
    profile.zones[0] = (irr_operation_budget_zone_t){1u, 90000u, 0};
    profile.zones[1] = (irr_operation_budget_zone_t){2u, 90000u, 0};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_configure_budget(&writer, &profile, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(&writer, 95000u, 0, true));
    guard();
    uint64_t token = writer.run_guard_id;
    TEST_ASSERT_TRUE(token > 2u);
    policy(1u, 1u);
    irr_operation_admission_t a = {0};
    a.request.trigger = IRR_OP_TRIGGER_MANUAL;
    a.request.zone_id = 1u;
    a.request.expected_config_revision = 3u;
    a.request.requested_volume_ul = 100u;
    a.request.window_close_us = IRR_TIME_NEVER;
    a.request.expiry_us = INT64_MAX - 1;
    a.request.client_key.bytes[0] = 9u;
    a.binding.pc_serial = 2u;
    a.binding.vc_serial = 1u;
    a.binding.physical_outlet = 3u;
    irr_operation_id_t id;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_admit(&writer, &a, 1, &id, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_dispatch_intent(&writer, id, IRR_OP_PHASE_OPENING, 2, NULL));
    irr_operation_result_t t = {0};
    t.id = id;
    t.outcome = IRR_OP_OUTCOME_SUCCESS;
    t.common_meter_ul = 110u;
    t.isolation_quality = IRR_ISOLATION_HYDRAULIC;
    t.meter_qualified = true;
    t.finished_us = 3;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&writer, &t, NULL));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_rebase_budget(&writer, 4));
    /* Fill all sixteen mandatory ledger slots, beyond the result cache. */
    for (unsigned i = 2u; i <= 16u; ++i) {
        a.request.client_key.bytes[0] = (uint8_t)(i + 32u);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_admit(&writer, &a, i * 10, &id, NULL));
        if (i == 16u) break; /* Retain a genuine live reservation as well. */
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_dispatch_intent(&writer, id, IRR_OP_PHASE_OPENING, i * 10 + 1, NULL));
        t.id = id;
        t.common_meter_ul = 100u;
        t.finished_us = i * 10 + 2;
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_finish(&writer, &t, NULL));
    }
    policy(2u, 2u);
    policy(1u, 3u);
    request.require_budget = true;
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(95u, out.reclaimed_bytes);
    TEST_ASSERT_EQUAL_UINT64(token, out.run_guard_id);
    TEST_ASSERT_EQUAL_UINT64(93490u, ds.budget->ledger.available_ul);
    TEST_ASSERT_EQUAL_UINT64(92390u, irr_budget_spendable(&ds.budget->ledger));
    TEST_ASSERT_EQUAL_UINT64(1510u, ds.budget->ledger.lifetime_consumed_ul);
    TEST_ASSERT_EQUAL_UINT64(16u, out.high_water_id);
    unsigned retained = 0u;
    for (unsigned i = 0u; i < IRR_BUDGET_SLOTS; ++i)
        if (ds.budget->ledger.entries[i].id != 0u) ++retained;
    TEST_ASSERT_EQUAL_UINT(16u, retained);
    TEST_ASSERT_TRUE(ds.budget->rebase_required);
}

static void test_invalid_obsolete_policy_unknown_version_and_source_tail_refuse(void)
{
    reset();
    guard();
    uint8_t p[80] = {1u};
    put64(p + 2, 1u);
    p[79] = 2u;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal, IRR_JOURNAL_KIND_OP_POLICY, p, 80u));
    policy(1u, 5u);
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    reset();
    guard();
    policy(1u, 1u);
    request.policy_v1_approved = false;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_POLICY);
    reset();
    guard();
    p[0] = 2u;
    p[79] = 0u;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal, IRR_JOURNAL_KIND_OP_POLICY, p, 80u));
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    request.policy_codec = future_codec;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_POLICY);
    reset();
    guard();
    source[SIZE - 1u] = 0u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    reset();
    guard();
    request.expected_identity.bytes[0] = 99u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
}

static void test_invalid_guard_and_superseded_semantic_history_never_repaired(void)
{
    reset();
    /* Even two removable-policy candidates cannot be pruned to repair a guard
     * illegally placed after policy history. */
    policy(1u, 1u);
    policy(1u, 2u);
    uint8_t g[17] = {1u};
    put64(g + 1, writer.journal.next_seq);
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_BOOT_RUN_GUARD, g, sizeof(g)));
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    reset();
    g[1] = 99u;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_BOOT_RUN_GUARD, g, sizeof(g)));
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    reset();
    guard();
    admit(4u, 41u);
    terminal(41u, false);
    terminal(41u, false); /* Invalid duplicate terminal, despite valid framing. */
    policy(1u, 1u);
    policy(1u, 2u);
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
}

static void test_limits_dirty_destination_aliases_and_explicit_preconditions(void)
{
    reset();
    guard();
    policy(1u, 1u);
    policy(2u, 1u);
    request.workspace.policy_capacity = 1u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_LIMIT);
    request.workspace.policy_capacity = 36u;
    request.destination.region_size = 31u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_LIMIT);
    request.destination.region_size = SIZE;
    destination[SIZE - 1u] = 0u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_DESTINATION);
    memset(destination, 0xff, SIZE);
    request.destination.media = &sm;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    request.destination.media = &dm;
    dm.backing = source + 1u;
    dm.size = SIZE - 1u;
    request.destination.region_size = SIZE - 1u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    dm.backing = destination;
    dm.size = SIZE;
    request.destination.region_size = SIZE;
    request.source_offline_exclusive = false;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ARGUMENT);
    request.source_offline_exclusive = true;
    request.destination_explicit_blank = false;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ARGUMENT);
    request.destination_explicit_blank = true;
    request.workspace.destination_budget = &sb;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    request.workspace.destination_budget = &db;
    request.workspace.policy_capacity = 0u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_LIMIT);
    request.workspace.policy_capacity = 37u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_LIMIT);
    request.workspace.policy_capacity = 36u;
    request.physically_disjoint = true;
    dm.ops = NULL;
    dm.ctx = source + 1u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    reset();
    guard();
    for (uint64_t zone = 1u; zone <= 37u; ++zone) policy(zone, 1u);
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_LIMIT);
}

/* Deterministic callback faults include reads after successful writes/syncs,
 * final whole-stream readback, and independent semantic recovery. */
enum { READ, WRITE, ERASE, SYNC, OPS };
typedef struct {
    uint8_t *bytes;
    unsigned calls[OPS];
    unsigned fail_op, fail_n;
    bool corrupt_tail;
    bool rewrite_policy;
    uint32_t last_write_off, last_write_len;
} backend_t;
static backend_t source_backend, dest_backend;

static bool fault(backend_t *b, unsigned op)
{
    return ++b->calls[op] == b->fail_n && op == b->fail_op;
}
static int backend_read(void *ctx, uint32_t off, uint8_t *p, uint32_t n)
{
    backend_t *b = ctx;
    if (fault(b, READ)) return -1;
    memcpy(p, b->bytes + off, n);
    return 0;
}
static int backend_write(void *ctx, uint32_t off, const uint8_t *p, uint32_t n)
{
    backend_t *b = ctx;
    if (fault(b, WRITE)) return -1;
    memcpy(b->bytes + off, p, n);
    b->last_write_off = off;
    b->last_write_len = n;
    return 0;
}
static int backend_erase(void *ctx, uint32_t off, uint32_t n)
{
    backend_t *b = ctx;
    if (fault(b, ERASE)) return -1;
    memset(b->bytes + off, 0xff, n);
    return 0;
}
static int backend_sync(void *ctx)
{
    backend_t *b = ctx;
    if (fault(b, SYNC)) return -1;
    if (b->corrupt_tail && b->calls[WRITE] != 0u) b->bytes[SIZE - 1u] = 0u;
    /* Change a complete, codec-valid policy with a valid replacement CRC only
     * after append readbacks, just before independent recovery. Semantics and
     * framing still pass: exact planned-stream comparison must catch it. */
    if (b->rewrite_policy && b->calls[WRITE] != 0u &&
        b->calls[SYNC] == b->calls[WRITE] + 2u) {
        uint8_t p[128], kind, len;
        uint64_t seq;
        uint8_t *record = b->bytes + b->last_write_off;
        if (irr_journal_decode(record, b->last_write_len, &seq, &kind, p, &len) == 0u)
            return -1;
        p[34] ^= 1u;
        if (irr_journal_encode(record, b->last_write_len, seq, kind, p, len) == 0u)
            return -1;
    }
    return 0;
}
static const irr_media_ops_t ops = {backend_read, backend_write, backend_erase, backend_sync};

static void backends(void)
{
    memset(&source_backend, 0, sizeof(source_backend));
    memset(&dest_backend, 0, sizeof(dest_backend));
    source_backend.bytes = source;
    dest_backend.bytes = destination;
    TEST_ASSERT_EQUAL_INT(0, irr_media_init_backend(&sm, IRR_MEDIA_FRAM, &ops, &source_backend, SIZE, 1u));
    TEST_ASSERT_EQUAL_INT(0, irr_media_init_backend(&dm, IRR_MEDIA_FRAM, &ops, &dest_backend, SIZE, 1u));
    request.physically_disjoint = true;
}

static unsigned direct_context_calls;

static int direct_read(void *ctx, uint32_t off, uint8_t *p, uint32_t n)
{
    ++direct_context_calls;
    memcpy(p, (uint8_t *)ctx + off, n);
    return 0;
}

static int direct_write(void *ctx, uint32_t off, const uint8_t *p, uint32_t n)
{
    ++direct_context_calls;
    memcpy((uint8_t *)ctx + off, p, n);
    return 0;
}

static int direct_erase(void *ctx, uint32_t off, uint32_t n)
{
    ++direct_context_calls;
    memset((uint8_t *)ctx + off, 0xff, n);
    return 0;
}

static int direct_sync(void *ctx)
{
    (void)ctx;
    ++direct_context_calls;
    return 0;
}

static const irr_media_ops_t direct_ops = {direct_read, direct_write, direct_erase, direct_sync};

static void test_opaque_context_aliases_rejected_before_initialization_or_io(void)
{
    reset();
    guard();
    policy(1u, 1u);
    policy(1u, 2u);
    TEST_ASSERT_EQUAL_INT(0,
        irr_media_init_backend(&sm, IRR_MEDIA_FRAM, &direct_ops, source, SIZE, 1u));
    request.physically_disjoint = true;
    request.workspace.source_budget = (irr_operation_budget_t *)(void *)source;
    direct_context_calls = 0u;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    TEST_ASSERT_EQUAL_UINT(0u, direct_context_calls);
    request.workspace.source_budget = &sb;
    (void)run(); /* Direct byte contexts are valid when scratch is independent. */

    reset();
    guard();
    policy(1u, 1u);
    policy(1u, 2u);
    backends();
    irr_operation_compact_summary_t out, before;
    uint8_t *ranges[] = {(uint8_t *)&ss, (uint8_t *)&ds, (uint8_t *)&sb,
        (uint8_t *)&db, (uint8_t *)policies, (uint8_t *)&out};
    const size_t sizes[] = {sizeof(ss), sizeof(ds), sizeof(sb), sizeof(db),
        sizeof(policies), sizeof(out)};
    /* The context may equal an object, lie inside it, or point at its last byte.
     * Both source and destination must be rejected before even source replay. */
    for (unsigned medium = 0u; medium < 2u; ++medium) {
        for (unsigned range = 0u; range < sizeof(ranges) / sizeof(ranges[0]); ++range) {
            const size_t offsets[] = {0u, sizes[range] / 2u, sizes[range] - 1u};
            for (unsigned i = 0u; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
                sm.ctx = &source_backend;
                dm.ctx = &dest_backend;
                irr_media_t *m = medium == 0u ? &sm : &dm;
                m->ctx = ranges[range] + offsets[i];
                memset(&out, 0x5a, sizeof(out));
                memcpy(&before, &out, sizeof(out));
                memcpy(saved, source, SIZE);
                memcpy(exported, destination, SIZE);
                memset(&ss, 0xa5, sizeof(ss));
                memset(&ds, 0xa5, sizeof(ds));
                TEST_ASSERT_EQUAL_INT(IRR_OPERATION_COMPACT_ERR_ALIAS,
                    irr_operation_compact_export(&request, &out));
                TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
                TEST_ASSERT_EQUAL_MEMORY(exported, destination, SIZE);
                TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
                const uint8_t *store_bytes[] = {(const uint8_t *)&ss, (const uint8_t *)&ds};
                for (unsigned s = 0u; s < 2u; ++s)
                    for (size_t b = 0u; b < sizeof(ss); ++b)
                        TEST_ASSERT_EQUAL_HEX8(0xa5u, store_bytes[s][b]);
                for (unsigned op = 0u; op < OPS; ++op) {
                    TEST_ASSERT_EQUAL_UINT(0u, source_backend.calls[op]);
                    TEST_ASSERT_EQUAL_UINT(0u, dest_backend.calls[op]);
                }
            }
        }
    }
    sm.ctx = &source_backend;
    dm.ctx = &dest_backend;
    (void)run(); /* Independent opaque contexts remain supported. */
}

static void test_opaque_alias_proof_and_every_backend_fault_cut(void)
{
    reset();
    guard();
    policy(1u, 1u);
    admit(4u, 41u);
    dispatch(41u);
    terminal(41u, true);
    policy(1u, 2u);
    backends();
    request.physically_disjoint = false;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    request.physically_disjoint = true;
    dm.ctx = sm.ctx;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_ALIAS);
    dm.ctx = &dest_backend;
    (void)run();
    unsigned counts[2][OPS];
    memcpy(counts[0], source_backend.calls, sizeof(counts[0]));
    memcpy(counts[1], dest_backend.calls, sizeof(counts[1]));
    for (unsigned medium = 0u; medium < 2u; ++medium) {
        for (unsigned op = 0u; op < OPS; ++op) {
            for (unsigned cut = 1u; cut <= counts[medium][op]; ++cut) {
                memset(destination, 0xff, SIZE);
                backends();
                backend_t *b = medium == 0u ? &source_backend : &dest_backend;
                b->fail_op = op;
                b->fail_n = cut;
                irr_operation_compact_summary_t out, before;
                memset(&out, 0xa5, sizeof(out));
                before = out;
                TEST_ASSERT_NOT_EQUAL(IRR_OPERATION_COMPACT_OK,
                    irr_operation_compact_export(&request, &out));
                TEST_ASSERT_EQUAL_MEMORY(&before, &out, sizeof(out));
                TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
                TEST_ASSERT_EQUAL_UINT(0u, source_backend.calls[WRITE]);
                TEST_ASSERT_EQUAL_UINT(0u, source_backend.calls[ERASE]);
            }
        }
    }
    memset(destination, 0xff, SIZE);
    backends();
    dest_backend.corrupt_tail = true;
    irr_operation_compact_summary_t out = {0};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_COMPACT_ERR_VERIFY, irr_operation_compact_export(&request, &out));
    TEST_ASSERT_FALSE(out.verified);
    TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
    memset(destination, 0xff, SIZE);
    backends();
    dest_backend.rewrite_policy = true;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_COMPACT_ERR_VERIFY, irr_operation_compact_export(&request, &out));
    TEST_ASSERT_FALSE(out.verified);
    TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
}

static void test_all_torn_record_byte_cuts_preserve_source_and_summary(void)
{
    reset();
    guard();
    policy(1u, 1u);
    policy(1u, 2u);
    memcpy(saved, source, SIZE);
    for (uint32_t cut = 0u; cut < 95u; ++cut) {
        memset(destination, 0xff, SIZE);
        irr_fault_reset(&dm.fault);
        dm.fault.tear_write_after = cut;
        irr_operation_compact_summary_t out = {0};
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_COMPACT_ERR_IO, irr_operation_compact_export(&request, &out));
        TEST_ASSERT_FALSE(out.verified);
        TEST_ASSERT_EQUAL_MEMORY(saved, source, SIZE);
    }
}

static bool recovery_checkpoint(void *ctx, const irr_operation_store_t *store)
{
    (void)ctx;
    return store->run_state.closed && store->run_state.recovered &&
        !store->run_state.close.desired_enable_on_restart &&
        store->run_state.close.policy_count == 1 && store->run_state.close.policy_digest[0] == 0x52;
}

static void test_v2_policy_requires_approval_and_recover_audit_survives_export(void)
{
    reset();
    irr_operation_store_init(&writer, &sm, 0, SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&writer, &request.expected_identity));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&writer));
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&writer, &wb));
    TEST_ASSERT_TRUE(irr_operation_store_require_budget(&writer, true));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&writer, replacement_codec, NULL));
    (void)irr_operation_store_recover(&writer);
    irr_operation_budget_profile_t profile = {0};
    profile.id = 1; profile.capacity_ul = 100000; profile.reserve_ul = 1000; profile.count = 1;
    profile.zones[0] = (irr_operation_budget_zone_t){1, 90000, 0};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_configure_budget(&writer, &profile, true));
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        irr_operation_store_reconcile_tank(&writer, 100000, 0, true));
    irr_operation_store_open_t open = clean_open_request(100);
    open.budget_profile_id = 1;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_open_next_run(&writer, &open, NULL));
    policy(1, 1);
    uint8_t p[98] = {2}; put64(p + 2, 1); p[80] = 3; p[82] = 1;
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&writer.journal, IRR_JOURNAL_KIND_OP_POLICY, p, sizeof(p)));
    writer.run_guard_owned = false; /* Cold ownership is never restored. */
    irr_operation_store_close_t recovery = {0};
    recovery.quiescence_basis = IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP;
    recovery.quiescence_generation = 2; recovery.run_token = writer.run_guard_id;
    recovery.config_revision = 7; recovery.budget_profile_id = 1; recovery.policy_count = 1;
    memcpy(recovery.config_digest, checkpoint_config_digest, 32);
    memset(recovery.policy_digest, 0x52, 32);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, irr_operation_store_recover_run(&writer, &recovery));
    request.policy_codec = replacement_codec;
    request.require_budget = true;
    /* No checkpoint codec is a distinct source refusal, even for RECOVER. */
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    request.checkpoint_codec = recovery_checkpoint;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_POLICY);
    request.policy_v2_approved = true;
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(1, out.removed_policy_records);
    TEST_ASSERT_FALSE(out.run_state.owned);
    TEST_ASSERT_EQUAL_UINT64(1, out.run_state.run_token_highwater);
    TEST_ASSERT_TRUE(out.run_state.closed);
    TEST_ASSERT_TRUE(out.run_state.recovered);
    TEST_ASSERT_EQUAL_UINT64(1, out.run_state.close.run_token);
    TEST_ASSERT_EQUAL_MEMORY(recovery.policy_digest, out.run_state.close.policy_digest, 32);
    TEST_ASSERT_EQUAL_UINT64(100000, ds.budget->ledger.available_ul);
}

static void test_bootstrap_policy_and_pending_or_committed_rebind_survive_compaction(void)
{
    for (unsigned committed = 0; committed < 2; ++committed) {
        reset();
        uint8_t pristine[80] = {1u}; put64(pristine + 2, 1);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_append_policy(&writer, pristine, sizeof(pristine)));
        irr_operation_store_open_t open = clean_open_request(0);
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_open_next_run(&writer, &open, NULL));
        uint8_t digest[32] = {0x61};
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_prepare_rebind(&writer, 8, digest));
        TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_append_policy(&writer, pristine, sizeof(pristine)));
        if (committed) TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
            irr_operation_store_resolve_rebind(&writer, 8, digest));
        irr_operation_compact_summary_t summary = run();
        TEST_ASSERT_EQUAL_INT(!committed, summary.run_state.rebind_pending);
        TEST_ASSERT_EQUAL_UINT64(committed ? 8 : 7, ds.run_state.config_revision);
        TEST_ASSERT_EQUAL_UINT32(1, summary.removed_policy_records);
        TEST_ASSERT_EQUAL_UINT64(writer.run_guard_id, ds.run_guard_id);
        if (!committed) {
            TEST_ASSERT_EQUAL_UINT64(8, ds.run_state.rebind_revision);
            TEST_ASSERT_EQUAL_MEMORY(digest, ds.run_state.rebind_digest, 32);
            TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
                irr_operation_store_resolve_rebind(&ds, 8, digest));
            TEST_ASSERT_FALSE(ds.run_guard_owned);
        }
    }
}

static void test_v3_mixed_replacements_compact_and_cold_recover_exact_payload(void)
{
    reset();
    guard();
    policy(1u, 1u);
    uint8_t p[105] = {2u};
    put64(p + 2, 1u);
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_POLICY, p, 98u));
    p[0] = 3u; p[98] = 2u; p[99] = 12u; p[100] = 30u;
    TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
        IRR_JOURNAL_KIND_OP_POLICY, p, sizeof(p)));
    policy(2u, 7u);
    request.policy_codec = multistart_codec;
    request.policy_v2_approved = true;
    fails_without_mutation(IRR_OPERATION_COMPACT_ERR_POLICY);
    request.policy_v3_approved = true;
    irr_operation_compact_summary_t out = run();
    TEST_ASSERT_EQUAL_UINT32(2u, out.removed_policy_records);
    TEST_ASSERT_EQUAL_UINT32(95u + 113u, out.reclaimed_bytes);

    /* Discard exporter scratch; reopen using only the exported media. */
    irr_operation_store_init(&writer, &dm, 0u, SIZE);
    TEST_ASSERT_TRUE(irr_operation_store_set_budget_workspace(&writer, &wb));
    TEST_ASSERT_TRUE(irr_operation_store_require_identity(&writer, &request.expected_identity));
    TEST_ASSERT_TRUE(irr_operation_store_require_run_guard(&writer));
    TEST_ASSERT_TRUE(irr_operation_store_set_policy_callback(&writer, multistart_codec, NULL));
    (void)irr_operation_store_recover(&writer);
    TEST_ASSERT_TRUE(writer.ready);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, writer.status);
    TEST_ASSERT_FALSE(writer.run_guard_owned);
    TEST_ASSERT_EQUAL_UINT64(out.run_guard_id, writer.run_guard_id);
    uint32_t off = 0u, found = 0u;
    while (off < writer.journal.head) {
        uint8_t q[IRR_JOURNAL_MAX_PAYLOAD], kind, len;
        uint32_t n = irr_journal_decode(destination + off, writer.journal.head - off,
            NULL, &kind, q, &len);
        TEST_ASSERT_NOT_EQUAL(0u, n);
        if (kind == IRR_JOURNAL_KIND_OP_POLICY && q[0] == 3u) {
            TEST_ASSERT_EQUAL_UINT8(sizeof(p), len);
            TEST_ASSERT_EQUAL_MEMORY(p, q, sizeof(p));
            ++found;
        }
        off += n;
    }
    TEST_ASSERT_EQUAL_UINT32(1u, found);
    TEST_ASSERT_EQUAL_UINT(0u, applies);
}

static void test_v3_approval_does_not_bypass_version_length_or_older_opt_ins(void)
{
    const uint8_t versions[] = {1u, 2u, 3u, 4u};
    const uint8_t lengths[] = {80u, 98u, 104u, 105u, 106u};
    for (unsigned v = 0u; v < sizeof(versions); ++v) {
        for (unsigned l = 0u; l < sizeof(lengths); ++l) {
            if (versions[v] == 3u && lengths[l] == 105u) continue;
            reset();
            guard();
            uint8_t p[106] = {0}; p[0] = versions[v]; put64(p + 2, 1u);
            TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
                IRR_JOURNAL_KIND_OP_POLICY, p, lengths[l]));
            request.policy_codec = permissive_codec;
            request.policy_v1_approved = request.policy_v2_approved = false;
            request.policy_v3_approved = true;
            fails_without_mutation(IRR_OPERATION_COMPACT_ERR_POLICY);
        }
    }
}

static void test_malformed_obsolete_v3_is_not_repaired_by_compaction(void)
{
    for (unsigned field = 97u; field < 105u; ++field) {
        reset();
        guard();
        uint8_t p[105] = {3u}; put64(p + 2, 1u);
        p[98] = 2u; p[99] = 12u; p[100] = 30u;
        p[field] = 255u;
        TEST_ASSERT_NOT_EQUAL(0u, irr_journal_append(&writer.journal,
            IRR_JOURNAL_KIND_OP_POLICY, p, sizeof(p)));
        policy(1u, 9u); /* Even an obsolete malformed snapshot must be refused. */
        request.policy_codec = multistart_codec;
        request.policy_v3_approved = true;
        fails_without_mutation(IRR_OPERATION_COMPACT_ERR_SOURCE);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_v3_mixed_replacements_compact_and_cold_recover_exact_payload);
    RUN_TEST(test_v3_approval_does_not_bypass_version_length_or_older_opt_ins);
    RUN_TEST(test_malformed_obsolete_v3_is_not_repaired_by_compaction);
    RUN_TEST(test_bootstrap_policy_and_pending_or_committed_rebind_survive_compaction);
    RUN_TEST(test_v2_policy_requires_approval_and_recover_audit_survives_export);
    RUN_TEST(test_three_clean_runs_move_v2_frames_preserve_tokens_keys_and_cold_state);
    RUN_TEST(test_closed_checkpoint_requires_codec_and_revocation_remains_ineligible);
    RUN_TEST(test_invalid_closed_digest_count_and_policy_mode_never_prune_repaired);
    RUN_TEST(test_interleaved_zones_all_legacy_admits_and_evicted_uncertainty);
    RUN_TEST(test_no_policy_and_repeated_export_have_no_additional_gain);
    RUN_TEST(test_nonzero_regions_and_nor_keep_bytes_outside_destination);
    RUN_TEST(test_budget_v5_inventory_rebase_prefix_and_guard_are_preserved);
    RUN_TEST(test_invalid_obsolete_policy_unknown_version_and_source_tail_refuse);
    RUN_TEST(test_invalid_guard_and_superseded_semantic_history_never_repaired);
    RUN_TEST(test_limits_dirty_destination_aliases_and_explicit_preconditions);
    RUN_TEST(test_opaque_context_aliases_rejected_before_initialization_or_io);
    RUN_TEST(test_opaque_alias_proof_and_every_backend_fault_cut);
    RUN_TEST(test_all_torn_record_byte_cuts_preserve_source_and_summary);
    return UNITY_END();
}

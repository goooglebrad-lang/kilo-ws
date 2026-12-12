// Requirements: SIM-F-002
#include "unity.h"

#include "sim/scenario/config.h"
#include "sim/scenario/runner.h"
#include "sim/scenario/scenario.h"
#include "sim/scenario/runtime.h"
#include "shared/comm/json.h"
#include <cstring>

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static Config makeConfig(void)
{
    Config c;
    c.schema = 1;
    c.name = "test";
    c.observations["pressure_pa"] = {0, "Pa"};
    c.observations["tank_level_ml"] = {50000, "ml"};
    return c;
}

static void test_reject_bad_schema(void)
{
    ScenarioResult r = parseScenario("schema: 2\nid: x\n", "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_bad_op(void)
{
    ScenarioResult r = parseScenario(
        "schema: 1\nid: x\nconfig: default\nseed: 1\nduration_ms: 100\n"
        "assertions:\n  - {kind: always, observation: pressure_pa, op: foo, value: 1}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_input_out_of_range(void)
{
    ScenarioResult r = parseScenario(
        "schema: 1\nid: x\nconfig: default\nseed: 1\nduration_ms: 100\n"
        "inputs:\n  - {at_ms: 500, observation: pressure_pa, set: 1}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_always_passes(void)
{
    Config c = makeConfig();
    Scenario s;
    s.id = "sc";
    s.duration_ms = 100;
    Assertion a;
    a.kind = AssertionKind::ALWAYS;
    a.observation = "pressure_pa";
    a.op = CmpOp::GE;
    a.value = 0;
    s.assertions.push_back(a);

    RunResult r = runScenario(s, c);
    TEST_ASSERT_TRUE(r.ok);
    TEST_ASSERT_TRUE(r.outcomes[0].passed);
}

static void test_always_fails(void)
{
    Config c = makeConfig();
    Scenario s;
    s.id = "sc";
    s.duration_ms = 100;
    Assertion a;
    a.kind = AssertionKind::ALWAYS;
    a.observation = "pressure_pa";
    a.op = CmpOp::GT;
    a.value = 0;
    s.assertions.push_back(a);

    RunResult r = runScenario(s, c);
    TEST_ASSERT_FALSE(r.ok);
    TEST_ASSERT_FALSE(r.outcomes[0].passed);
}

static void test_eventually_within(void)
{
    Config c = makeConfig();
    Scenario s;
    s.id = "sc";
    s.duration_ms = 1000;
    ScenarioInput in;
    in.at_ms = 500;
    in.observation = "pressure_pa";
    in.set = 150000;
    s.inputs.push_back(in);
    Assertion a;
    a.kind = AssertionKind::EVENTUALLY_WITHIN;
    a.observation = "pressure_pa";
    a.op = CmpOp::GT;
    a.value = 100000;
    a.within_ms = 1000;
    s.assertions.push_back(a);

    RunResult r = runScenario(s, c);
    TEST_ASSERT_TRUE(r.ok);
    TEST_ASSERT_TRUE(r.outcomes[0].passed);
}

static void test_eventually_within_missed(void)
{
    Config c = makeConfig();
    Scenario s;
    s.id = "sc";
    s.duration_ms = 1000;
    ScenarioInput in;
    in.at_ms = 500;
    in.observation = "pressure_pa";
    in.set = 150000;
    s.inputs.push_back(in);
    Assertion a;
    a.kind = AssertionKind::EVENTUALLY_WITHIN;
    a.observation = "pressure_pa";
    a.op = CmpOp::GT;
    a.value = 100000;
    a.within_ms = 100; /* window ends before the input at 500ms */
    s.assertions.push_back(a);

    RunResult r = runScenario(s, c);
    TEST_ASSERT_FALSE(r.ok);
    TEST_ASSERT_FALSE(r.outcomes[0].passed);
}

static void test_unknown_observation(void)
{
    Config c = makeConfig();
    Scenario s;
    s.id = "sc";
    s.duration_ms = 100;
    Assertion a;
    a.kind = AssertionKind::ALWAYS;
    a.observation = "does_not_exist";
    a.op = CmpOp::EQ;
    a.value = 0;
    s.assertions.push_back(a);

    RunResult r = runScenario(s, c);
    TEST_ASSERT_FALSE(r.ok);
    TEST_ASSERT_FALSE(r.error.empty());
}

static void test_report_strings_are_escaped_and_parseable(void)
{
    Config config = makeConfig(); const std::string observation = "level\"\\\n";
    config.observations[observation] = {0, "ml"};
    Scenario scenario; scenario.id = "scenario\"\\\n"; scenario.duration_ms = 10;
    scenario.assertions.push_back({AssertionKind::ALWAYS, observation, CmpOp::EQ, 0, 0});
    const auto result = runScenario(scenario, config);
    TEST_ASSERT_TRUE(result.ok);
    irr_json_reader_t reader; irr_json_reader_init(&reader, result.reportJson.data(), result.reportJson.size());
    TEST_ASSERT_TRUE(irr_json_begin_object(&reader));
    char key[64], value[128]; bool found = false;
    while (irr_json_next_key(&reader, key, sizeof(key))) {
        if (!strcmp(key, "scenario")) {
            TEST_ASSERT_TRUE(irr_json_read_string(&reader, value, sizeof(value)));
            TEST_ASSERT_EQUAL_STRING(scenario.id.c_str(), value); found = true;
        } else irr_json_skip_value(&reader);
    }
    TEST_ASSERT_TRUE(irr_json_end_object(&reader)); TEST_ASSERT_TRUE(found);
}

static int64_t observed(const ScenarioRuntime &runtime, const char *name)
{
    int64_t value = -1;
    TEST_ASSERT_TRUE(runtime.observation(name, value));
    return value;
}

static void test_scheduler_actions_initialize_single_start_on_every_init()
{
    ScenarioRuntime runtime;
    TEST_ASSERT_TRUE(runtime.init(makeConfig()));
    const int64_t day = 1767225600; // Thursday, 2026-01-01 UTC.
    for (int kind : {IRR_RECUR_DAILY, IRR_RECUR_WEEKLY, IRR_RECUR_N_DAYS}) {
        for (int hour : {6, 18}) {
            Action init;
            init.type = ActionType::SchedInit;
            init.cmd = kind;
            init.weekday_mask = 1u << 3;
            init.n_days = 3;
            init.anchor_epoch = day;
            init.hour = hour;
            init.minute = 15;
            init.window_minutes = 30;
            TEST_ASSERT_TRUE(runtime.apply(init));

            Action clock;
            clock.type = ActionType::ClockSet;
            clock.epoch = day + hour * 3600 + 15 * 60;
            TEST_ASSERT_TRUE(runtime.apply(clock));
            runtime.step(1000);
            TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "sched.due"));
            TEST_ASSERT_EQUAL_INT64(clock.epoch, observed(runtime, "sched.occ_epoch"));
            TEST_ASSERT_EQUAL_INT64(clock.epoch + 1800, observed(runtime, "sched.window_close"));
            TEST_ASSERT_EQUAL_INT64(-1, observed(runtime, "sched.last_claimed"));
            TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "sched.missed_count"));

            Action claim;
            claim.type = ActionType::SchedClaim;
            TEST_ASSERT_TRUE(runtime.apply(claim));
            runtime.step(1000);
            TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "sched.due"));
            TEST_ASSERT_EQUAL_INT64(clock.epoch, observed(runtime, "sched.last_claimed"));

            clock.epoch = day + 23 * 3600;
            TEST_ASSERT_TRUE(runtime.apply(clock));
            Action advance;
            advance.type = ActionType::SchedAdvance;
            TEST_ASSERT_TRUE(runtime.apply(advance));
            runtime.step(1000);
            TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "sched.due"));
            TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "sched.missed_count"));
        }
    }
}

static Config deliveryConfig()
{
    Config config = makeConfig();
    config.devices = {{"wc", DeviceRole::WC, "wc"}, {"pc", DeviceRole::PC, "pc", 4},
                      {"vc1", DeviceRole::VC, "vc1"}};
    return config;
}

static void advance(ScenarioRuntime &runtime, int64_t until_us)
{
    while (runtime.nowUs() < until_us) runtime.step(1000);
}

static void startDelivery(ScenarioRuntime &runtime)
{
    TEST_ASSERT_TRUE(runtime.init(deliveryConfig()));
    Action enqueue;
    enqueue.type = ActionType::WcEnqueue;
    enqueue.vc = "vc1"; enqueue.pc = "pc";
    enqueue.volume_ul = 1000000; enqueue.deadline_us = 60000000; enqueue.permit_us = 10000000;
    TEST_ASSERT_TRUE(runtime.apply(enqueue));
    advance(runtime, 1000000);
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.active"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.pc_start_commands"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "pc.pump_on"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "vc.vc1.valve_energized"));
}

static void test_active_vc_loss_masks_feedback_keeps_close_unconfirmed_and_never_restarts()
{
    ScenarioRuntime runtime; startDelivery(runtime);
    const int64_t lease = observed(runtime, "vc.vc1.lease_expiry_us");
    TEST_ASSERT_TRUE(lease > runtime.nowUs());
    TEST_ASSERT_TRUE(lease < 14000000);
    Action link; link.type = ActionType::WcLink; link.device = "vc1"; link.up = 0;
    TEST_ASSERT_TRUE(runtime.apply(link));
    runtime.step(1000);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.vc_feedback_available"));
    advance(runtime, 3000000);
    TEST_ASSERT_TRUE(observed(runtime, "wc.pc_stop_commands") > 0);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "pc.pump_on"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "vc.vc1.valve_energized"));
    TEST_ASSERT_EQUAL_INT64(lease, observed(runtime, "vc.vc1.lease_expiry_us"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.vc_renew_commands"));
    advance(runtime, lease + 1000);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "vc.vc1.valve_energized"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "vc.vc1.lease_active"));
    link.up = 1; TEST_ASSERT_TRUE(runtime.apply(link));
    advance(runtime, 20000000);
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.pc_start_commands"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.vc_open_commands"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "pc.pump_on"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.active"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.aborted"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.done"));
}

static void test_pc_loss_masks_feedback_and_local_permit_expires_without_remote_stop()
{
    ScenarioRuntime runtime; startDelivery(runtime);
    Action link; link.type = ActionType::WcLink; link.device = "pc"; link.up = 0;
    TEST_ASSERT_TRUE(runtime.apply(link));
    runtime.step(1000);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.pc_feedback_available"));
    advance(runtime, 3000000);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.pc_stop_commands"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "vc.vc1.valve_energized"));
    advance(runtime, 15000000);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "pc.pump_on"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "pc.terminal_stopped"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.pc_stop_commands"));
    link.up = 1; TEST_ASSERT_TRUE(runtime.apply(link));
    advance(runtime, 20000000);
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.pc_start_commands"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.active"));
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "pc.pump_on"));
}

static void test_runtime_reinit_resets_link_and_command_evidence()
{
    ScenarioRuntime runtime; startDelivery(runtime);
    Action link; link.type = ActionType::WcLink; link.device = "vc1"; link.up = 0;
    TEST_ASSERT_TRUE(runtime.apply(link));
    runtime.step(1000);
    startDelivery(runtime);
    TEST_ASSERT_EQUAL_INT64(0, observed(runtime, "wc.commands_dropped"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.vc_feedback_available"));
    TEST_ASSERT_EQUAL_INT64(1, observed(runtime, "wc.pc_start_commands"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_scheduler_actions_initialize_single_start_on_every_init);
    RUN_TEST(test_report_strings_are_escaped_and_parseable);
    RUN_TEST(test_active_vc_loss_masks_feedback_keeps_close_unconfirmed_and_never_restarts);
    RUN_TEST(test_pc_loss_masks_feedback_and_local_permit_expires_without_remote_stop);
    RUN_TEST(test_runtime_reinit_resets_link_and_command_evidence);
    RUN_TEST(test_reject_bad_schema);
    RUN_TEST(test_reject_bad_op);
    RUN_TEST(test_reject_input_out_of_range);
    RUN_TEST(test_always_passes);
    RUN_TEST(test_always_fails);
    RUN_TEST(test_eventually_within);
    RUN_TEST(test_eventually_within_missed);
    RUN_TEST(test_unknown_observation);
    return UNITY_END();
}

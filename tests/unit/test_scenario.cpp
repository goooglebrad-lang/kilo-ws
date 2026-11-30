// Requirements: SIM-F-002
#include "unity.h"

#include "sim/scenario/config.h"
#include "sim/scenario/runner.h"
#include "sim/scenario/scenario.h"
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

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_report_strings_are_escaped_and_parseable);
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

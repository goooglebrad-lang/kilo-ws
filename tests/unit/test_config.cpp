// Requirements: SIM-F-002
#include "unity.h"
#include "sim/scenario/config.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_reject_bad_schema(void)
{
    ConfigResult r = parseConfig("schema: 2\nname: x\n", "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_unknown_field(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\ntopology: {devices: [], networks: []}\nbogus: 1\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_duplicate_yaml_key(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\nname: y\ntopology: {devices: [], networks: []}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_duplicate_device(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\ntopology:\n  devices:\n"
        "    - {id: a, role: pc, serial: S1, outlets: 4}\n"
        "    - {id: a, role: vc, serial: S2}\n  networks: []\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_unknown_unit(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\ntopology: {devices: [], networks: []}\n"
        "physical:\n  observations:\n    foo: {value: 1, unit: parsec}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_outlet_range(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\ntopology:\n  devices:\n"
        "    - {id: pc, role: pc, serial: S1, outlets: 4}\n  networks:\n"
        "    - {id: n1, type: pyramid, outlet: 5, destinations: [{id: d1, plants: 4}]}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_reject_networks_without_pc(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: x\ntopology:\n  devices:\n"
        "    - {id: wc, role: wc, serial: S1}\n  networks:\n"
        "    - {id: n1, type: pyramid, outlet: 1, destinations: [{id: d1, plants: 4}]}\n",
        "test");
    TEST_ASSERT_FALSE(r.ok);
}

static void test_parse_valid(void)
{
    ConfigResult r = parseConfig(
        "schema: 1\nname: ok\ntopology:\n  devices:\n"
        "    - {id: pc, role: pc, serial: S1, outlets: 4}\n  networks:\n"
        "    - {id: n1, type: pyramid, outlet: 1, destinations: [{id: d1, plants: 4}]}\n"
        "profiles:\n  flow_ml_per_min: 750.0\nphysical:\n  observations:\n"
        "    p: {value: 10, unit: Pa}\n",
        "test");
    TEST_ASSERT_TRUE(r.ok);
    TEST_ASSERT_EQUAL_INT(1, (int)r.config.devices.size());
    TEST_ASSERT_EQUAL_INT(1, (int)r.config.networks.size());
    TEST_ASSERT_EQUAL_INT64(10, r.config.observations["p"].value);
    TEST_ASSERT_EQUAL_STRING("Pa", r.config.observations["p"].unit.c_str());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_reject_bad_schema);
    RUN_TEST(test_reject_unknown_field);
    RUN_TEST(test_reject_duplicate_yaml_key);
    RUN_TEST(test_reject_duplicate_device);
    RUN_TEST(test_reject_unknown_unit);
    RUN_TEST(test_reject_outlet_range);
    RUN_TEST(test_reject_networks_without_pc);
    RUN_TEST(test_parse_valid);
    return UNITY_END();
}

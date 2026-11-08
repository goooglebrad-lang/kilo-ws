// Requirements: COM-T-007, SIM-T-007
#include <cstdio>
#include <cstring>

#include "unity.h"

#include "sim/world/rs485_network.h"
#include "sim/world/topology.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_discovery_snapshot(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(4, out.line_count);

    /* Default fixture: one PC + four VCs. */
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_EQUAL_STRING("PC-0001", out.pcs[0].serial);
    TEST_ASSERT_TRUE(out.pcs[0].online);
    TEST_ASSERT_TRUE(out.pcs[0].address != 0);

    /* line 1: VC-0001, VC-0002; line 2: VC-0003; line 3: VC-0004; line 4: empty */
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[0].id);
    TEST_ASSERT_EQUAL_UINT8(2, out.lines[0].vc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[0].vcs[0].id);
    TEST_ASSERT_EQUAL_STRING("VC-0001", out.lines[0].vcs[0].serial);
    TEST_ASSERT_TRUE(out.lines[0].vcs[0].online);
    TEST_ASSERT_EQUAL_STRING("VC-0002", out.lines[0].vcs[1].serial);
    TEST_ASSERT_TRUE(out.lines[0].vcs[1].online);

    TEST_ASSERT_EQUAL_UINT8(1, out.lines[1].vc_count);
    TEST_ASSERT_EQUAL_STRING("VC-0003", out.lines[1].vcs[0].serial);
    TEST_ASSERT_EQUAL_UINT8(1, out.lines[2].vc_count);
    TEST_ASSERT_EQUAL_STRING("VC-0004", out.lines[2].vcs[0].serial);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[3].vc_count);

    /* Flat /network list carries all four VCs. */
    TEST_ASSERT_EQUAL_UINT8(4, out.net_vc_count);

    /* Sensors are projected from VcState. */
    TEST_ASSERT_EQUAL_INT64(22000, out.net_vcs[0].temp_mc);
    TEST_ASSERT_EQUAL_INT64(30, out.net_vcs[0].moisture_pct);
    TEST_ASSERT_TRUE(out.net_vcs[0].temp_valid);
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_valid);
    TEST_ASSERT_TRUE(out.net_vcs[0].pressure_valid);
}

static void test_multi_pc_discovery(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();

    /* Add a second PC with one VC on its own line 1 (serial VC-0005). */
    PcState pc2{};
    pc2.id = 2;
    std::snprintf(pc2.serial, sizeof(pc2.serial), "PC-0002");
    pc2.address = 3;
    LineState line{};
    line.id = 1;
    VcState vc{};
    vc.id = 1;
    std::snprintf(vc.serial, sizeof(vc.serial), "VC-0005");
    line.vcs.push_back(vc);
    pc2.lines.push_back(line);
    t.pcs.push_back(pc2);

    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(2, out.pc_count);

    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_EQUAL_STRING("PC-0001", out.pcs[0].serial);
    TEST_ASSERT_TRUE(out.pcs[0].online);
    TEST_ASSERT_EQUAL_UINT8(2, out.pcs[1].id);
    TEST_ASSERT_EQUAL_STRING("PC-0002", out.pcs[1].serial);
    TEST_ASSERT_TRUE(out.pcs[1].online);
    TEST_ASSERT_TRUE(out.pcs[1].address != 0);

    /* All five VCs discovered across both PCs. */
    TEST_ASSERT_EQUAL_UINT8(5, out.net_vc_count);
    bool found_pc2_vc = false;
    for (uint8_t i = 0; i < out.net_vc_count; i++) {
        if (out.net_vcs[i].pc_id == 2) {
            found_pc2_vc = true;
            TEST_ASSERT_EQUAL_STRING("VC-0005", out.net_vcs[i].serial);
            TEST_ASSERT_TRUE(out.net_vcs[i].online);
        }
    }
    TEST_ASSERT_TRUE(found_pc2_vc);
}

static void test_pc_fault_rs485_offline(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    t.pcs[0].fault_rs485 = true;
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_EQUAL_UINT8(1, out.pcs[0].id);
    TEST_ASSERT_FALSE(out.pcs[0].online); /* discovered but faulted */

    /* VCs remain independently reachable on the bus. */
    TEST_ASSERT_EQUAL_UINT8(4, out.net_vc_count);
    TEST_ASSERT_TRUE(out.net_vcs[0].online);
}

static void test_command_over_bus(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);

    /* WC commands VC-0001 (serial 1) OPEN, then CLOSE, over the bus. */
    TEST_ASSERT_TRUE(net.applyOpen(1, 1000));
    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.lines[0].vcs[0].open);

    TEST_ASSERT_TRUE(net.applyClose(1, 2000));
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_FALSE(out.lines[0].vcs[0].open);

    /* Unknown serial is rejected. */
    TEST_ASSERT_FALSE(net.applyOpen(0xFFFFFFFFu, 3000));
}

static void test_empty_network(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    for (PcState &pc : t.pcs) {
        for (LineState &line : pc.lines) {
            line.vcs.clear();
        }
    }
    net.resync(t);

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.configured);
    TEST_ASSERT_EQUAL_UINT8(4, out.line_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[0].vc_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.lines[3].vc_count);
    TEST_ASSERT_EQUAL_UINT8(0, out.net_vc_count);
    /* The PC is still discovered. */
    TEST_ASSERT_EQUAL_UINT8(1, out.pc_count);
    TEST_ASSERT_TRUE(out.pcs[0].online);
}


static void test_pc_level_telemetry_roundtrip(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    t.pcs[0].level_ml = 12345;
    t.pcs[0].level_valid = true;
    net.resync(t);
    net.step(t, 1000);

    int64_t level = 0;
    TEST_ASSERT_TRUE(net.readPcLevel(1u, 2000, &level));
    TEST_ASSERT_EQUAL_INT64(12345, level);

    /* A stale/invalid LEVEL is not reported as a valid reading. */
    t.pcs[0].level_valid = false;
    net.step(t, 3000);
    TEST_ASSERT_FALSE(net.readPcLevel(1u, 4000, &level));
}

static void test_pc_feedback_requires_matching_operation(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);

    TEST_ASSERT_TRUE(net.applyPcStart(1u, 0u, 5000u, 60000000, 30000000,
                                      1000, 42u));
    net.step(t, 2000);

    bool terminal = true;
    bool fault = true;
    bool dose_complete = true;
    uint64_t dose_ul = 99u;
    irr_validity_t validity = IRR_VALIDITY_UNKNOWN;
    TEST_ASSERT_TRUE(net.pcFeedback(1u, 42u, &terminal, &fault, &dose_complete,
                                    &dose_ul, &validity));
    TEST_ASSERT_FALSE(terminal);
    TEST_ASSERT_FALSE(fault);
    TEST_ASSERT_FALSE(dose_complete);
    TEST_ASSERT_EQUAL_UINT64(0u, dose_ul);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_VALID, (int)validity);

    /* A previous or missing operation identity cannot describe this core. */
    TEST_ASSERT_FALSE(net.pcFeedback(1u, 41u, &terminal, &fault,
                                     &dose_complete, &dose_ul, &validity));
    TEST_ASSERT_FALSE(net.pcFeedback(1u, IRR_OPERATION_ID_NONE, &terminal,
                                     &fault, &dose_complete, &dose_ul,
                                     &validity));

    /* An unqualified flow path never produces a valid dose measurement. */
    t.pcs[0].fault_water_meter = true;
    net.step(t, 3000);
    TEST_ASSERT_TRUE(net.pcFeedback(1u, 42u, &terminal, &fault, &dose_complete,
                                    &dose_ul, &validity));
    TEST_ASSERT_TRUE(terminal);
    TEST_ASSERT_TRUE(fault);
    TEST_ASSERT_EQUAL_INT(IRR_VALIDITY_INVALID, (int)validity);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_VOLUME_UNKNOWN, dose_ul);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_discovery_snapshot);
    RUN_TEST(test_multi_pc_discovery);
    RUN_TEST(test_pc_fault_rs485_offline);
    RUN_TEST(test_command_over_bus);
    RUN_TEST(test_empty_network);
    RUN_TEST(test_pc_level_telemetry_roundtrip);
    RUN_TEST(test_pc_feedback_requires_matching_operation);
    return UNITY_END();
}

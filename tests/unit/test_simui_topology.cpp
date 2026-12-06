// Requirements: SIM-F-001
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include "unity.h"

#include "sim/world/environment.h"
#include "sim/world/topology.h"
#include "sim/world/topology_io.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_default_seeding(void)
{
    SimTopology t = makeDefaultTopology();
    TEST_ASSERT_TRUE(t.physical_sim_enabled);
    TEST_ASSERT_EQUAL_INT(1, (int)t.pcs.size());

    const PcState &pc = t.pcs[0];
    TEST_ASSERT_EQUAL_INT(1, pc.id);
    TEST_ASSERT_EQUAL_INT(2, pc.address);
    TEST_ASSERT_EQUAL_INT64(200000, pc.pressure_setpoint_pa);
    TEST_ASSERT_EQUAL_STRING("WC-0001", t.wc.serial);
    TEST_ASSERT_EQUAL_STRING("PC-0001", pc.serial);

    TEST_ASSERT_EQUAL_INT(4, (int)pc.lines.size());
    TEST_ASSERT_EQUAL_INT(2, (int)pc.lines[0].vcs.size());
    TEST_ASSERT_EQUAL_INT(1, (int)pc.lines[1].vcs.size());
    TEST_ASSERT_EQUAL_INT(1, (int)pc.lines[2].vcs.size());
    TEST_ASSERT_EQUAL_INT(0, (int)pc.lines[3].vcs.size());

    /* VCs get distinct serials (VC-0001..VC-0004); next is VC-0005 */
    TEST_ASSERT_EQUAL_STRING("VC-0001", pc.lines[0].vcs[0].serial);
    TEST_ASSERT_EQUAL_STRING("VC-0002", pc.lines[0].vcs[1].serial);
    TEST_ASSERT_EQUAL_STRING("VC-0003", pc.lines[1].vcs[0].serial);
    TEST_ASSERT_EQUAL_STRING("VC-0004", pc.lines[2].vcs[0].serial);
    TEST_ASSERT_EQUAL_INT(5, nextVcSerial(t));

    /* The default physical model is a pyramid network on every line. */
    for (const LineState &line : pc.lines) {
        TEST_ASSERT_TRUE(line.network_type == NetworkType::kPyramid);
    }

    /* VCs get distinct RS-485 addresses (master=1, PC=2, VCs 3..6). */
    TEST_ASSERT_EQUAL_INT(3, pc.lines[0].vcs[0].address);
    TEST_ASSERT_EQUAL_INT(4, pc.lines[0].vcs[1].address);
    TEST_ASSERT_EQUAL_INT(5, pc.lines[1].vcs[0].address);
    TEST_ASSERT_EQUAL_INT(6, pc.lines[2].vcs[0].address);
}

static void test_add_vc_bound(void)
{
    SimTopology t = makeDefaultTopology();
    LineState &line = t.pcs[0].lines[0];
    line.vcs.clear();
    for (int i = 0; i < kMaxVcPerLine; i++) {
        VcState *vc = addVc(t, line);
        TEST_ASSERT_NOT_NULL(vc);
        TEST_ASSERT_EQUAL_INT(i + 1, vc->id);
    }
    TEST_ASSERT_NULL(addVc(t, line));
    TEST_ASSERT_EQUAL_INT(kMaxVcPerLine, (int)line.vcs.size());

    /* added VCs get globally-unique serials (default seeds VC-0002..VC-0004) */
    TEST_ASSERT_EQUAL_STRING("VC-0005", line.vcs[0].serial);
    TEST_ASSERT_EQUAL_STRING("VC-0006", line.vcs[1].serial);
}

static void test_remove_vc_renumbering(void)
{
    SimTopology t = makeDefaultTopology();
    LineState &line = t.pcs[0].lines[0];
    line.vcs.clear();
    addVc(t, line);
    addVc(t, line);
    addVc(t, line);
    TEST_ASSERT_EQUAL_INT(3, (int)line.vcs.size());

    TEST_ASSERT_TRUE(removeVc(line, 2));
    TEST_ASSERT_EQUAL_INT(2, (int)line.vcs.size());
    TEST_ASSERT_EQUAL_INT(1, line.vcs[0].id);
    TEST_ASSERT_EQUAL_INT(2, line.vcs[1].id);

    TEST_ASSERT_FALSE(removeVc(line, 5));
    TEST_ASSERT_FALSE(removeVc(line, 0));
    TEST_ASSERT_EQUAL_INT(2, (int)line.vcs.size());
}

static void test_find_helpers(void)
{
    SimTopology t = makeDefaultTopology();
    TEST_ASSERT_NOT_NULL(findLine(t, 1, 1));
    TEST_ASSERT_NULL(findLine(t, 1, 5));
    TEST_ASSERT_NULL(findLine(t, 2, 1));
    TEST_ASSERT_NOT_NULL(findVc(t, 1, 1, 1));
    TEST_ASSERT_NOT_NULL(findVc(t, 1, 1, 2));
    TEST_ASSERT_NULL(findVc(t, 1, 1, 3));
}

static SimTopology single_vc_topology(void)
{
    SimTopology t = makeDefaultTopology();
    /* Strip down to one VC on line 1 for a clean propagation matrix. */
    for (PcState &pc : t.pcs) {
        for (LineState &line : pc.lines) {
            line.vcs.clear();
        }
    }
    VcState *vc = addVc(t, t.pcs[0].lines[0]);
    TEST_ASSERT_NOT_NULL(vc);
    t.pcs[0].lines[0].valve_open = true;
    t.pcs[0].pump_on = true;
    t.pcs[0].pressure_setpoint_pa = 100000;
    t.physical_sim_enabled = true;
    return t;
}

static int64_t first_vc_pressure(const SimTopology &t)
{
    return t.pcs[0].lines[0].vcs[0].pressure_pa;
}

static bool first_vc_valid(const SimTopology &t)
{
    return t.pcs[0].lines[0].vcs[0].pressure_valid;
}

static void test_pressure_propagation_matrix(void)
{
    /* baseline: pump on + valve open -> pressure reaches the VC */
    {
        SimTopology t = single_vc_topology();
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(100000, first_vc_pressure(t));
        TEST_ASSERT_TRUE(first_vc_valid(t));
    }
    /* pump off */
    {
        SimTopology t = single_vc_topology();
        t.pcs[0].pump_on = false;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(0, first_vc_pressure(t));
    }
    /* pump fault forces no pressure */
    {
        SimTopology t = single_vc_topology();
        t.pcs[0].fault_pump = true;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(0, first_vc_pressure(t));
    }
    /* valve closed */
    {
        SimTopology t = single_vc_topology();
        t.pcs[0].lines[0].valve_open = false;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(0, first_vc_pressure(t));
    }
    /* line break */
    {
        SimTopology t = single_vc_topology();
        t.pcs[0].lines[0].fault_break = true;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(0, first_vc_pressure(t));
    }
    /* physical simulation disabled */
    {
        SimTopology t = single_vc_topology();
        t.physical_sim_enabled = false;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(0, first_vc_pressure(t));
    }
    /* pressure sensor fault invalidates the reading (but value stays) */
    {
        SimTopology t = single_vc_topology();
        t.pcs[0].lines[0].vcs[0].fault_pressure_sensor = true;
        SimEnvironment::propagate(t);
        TEST_ASSERT_EQUAL_INT64(100000, first_vc_pressure(t));
        TEST_ASSERT_FALSE(first_vc_valid(t));
    }
}

static void test_model_pressure_remains_available_to_workbench(void)
{
    SimTopology t = single_vc_topology();
    for (bool fault : {false, true}) {
        t.pcs[0].lines[0].vcs[0].fault_pressure_sensor = fault;
        SimEnvironment::propagate(t);
        const VcState &vc = t.pcs[0].lines[0].vcs[0];
        char buf[2048];
        TEST_ASSERT_TRUE(serializeVc(vc, buf, sizeof(buf)) > 0);
        TEST_ASSERT_NOT_NULL(strstr(buf, "\"pressure_pa\":100000"));
        TEST_ASSERT_NOT_NULL(strstr(buf, fault ? "\"pressure_valid\":false" :
                                               "\"pressure_valid\":true"));
        TEST_ASSERT_NOT_NULL(strstr(buf, fault ? "\"pressure_sensor\":true" :
                                               "\"pressure_sensor\":false"));
    }
}

static void test_round_trip(void)
{
    SimTopology t = makeDefaultTopology();
    t.wc.tank_water_ml = 12345;
    t.wc.fault_oled = true;
    t.pcs[0].pump_on = true;
    t.pcs[0].fault_leak = true;
    t.pcs[0].lines[1].fault_break = true;
    t.pcs[0].lines[2].network_type = NetworkType::kTrunk;
    t.pcs[0].lines[3].network_type = NetworkType::kLine;
    t.pcs[0].lines[0].vcs[0].moisture_pct = 77;
    t.pcs[0].lines[0].vcs[0].fault_temp_sensor = true;

    char buf1[kTopologyJsonBufSize];
    char buf2[kTopologyJsonBufSize];
    size_t n1 = serializeTopology(t, buf1, sizeof(buf1));
    TEST_ASSERT_TRUE(n1 > 0);

    SimTopology out;
    std::string err;
    TEST_ASSERT_TRUE(deserializeTopology(buf1, n1, &out, &err));

    size_t n2 = serializeTopology(out, buf2, sizeof(buf2));
    TEST_ASSERT_TRUE(n1 == n2);
    TEST_ASSERT_EQUAL_STRING(buf1, buf2);

    TEST_ASSERT_TRUE(out.pcs[0].lines[2].network_type == NetworkType::kTrunk);
    TEST_ASSERT_TRUE(out.pcs[0].lines[3].network_type == NetworkType::kLine);
}

static void test_network_type_rejects_unknown(void)
{
    SimTopology t = makeDefaultTopology();
    char buf[kTopologyJsonBufSize];
    size_t n = serializeTopology(t, buf, sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);

    std::string doc(buf, n);
    size_t pos = doc.find("\"network_type\":\"pyramid\"");
    TEST_ASSERT_TRUE(pos != std::string::npos);
    doc.replace(pos, strlen("\"network_type\":\"pyramid\""),
                "\"network_type\":\"mesh\"");
    SimTopology out;
    std::string err;
    TEST_ASSERT_FALSE(deserializeTopology(doc.c_str(), doc.size(), &out, &err));
}

static void test_deserialize_rejects_malformed(void)
{
    SimTopology out;
    std::string err;

    TEST_ASSERT_FALSE(deserializeTopology("not json", 8, &out, &err));
    TEST_ASSERT_FALSE(deserializeTopology("{\"physical_sim\":true}", 21, &out, &err));
    TEST_ASSERT_FALSE(deserializeTopology("", 0, &out, &err));

    /* unknown root field */
    TEST_ASSERT_FALSE(
        deserializeTopology("{\"physical_sim\":true,\"wc\":{},\"pcs\":[],\"nope\":1}",
                            53, &out, &err));

    /* duplicate root field */
    const char *dup = "{\"physical_sim\":true,\"physical_sim\":false}";
    TEST_ASSERT_FALSE(deserializeTopology(dup, strlen(dup), &out, &err));
}

static void test_deserialize_rejects_out_of_range(void)
{
    SimTopology t = makeDefaultTopology();
    char buf[kTopologyJsonBufSize];
    size_t n = serializeTopology(t, buf, sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);

    /* Easiest: build a document with a bad moisture value by string surgery is
     * fragile; instead validate the whole-document path against a hand-written
     * minimal-but-out-of-range field. A single VC moisture_pct of 101. */
    SimTopology out;
    std::string err;
    const char *bad_moist =
        "{\"physical_sim\":true,\"wc\":{\"serial\":\"WC-0001\",\"irrigation_active\":false,"
        "\"datetime\":{\"y\":2026,\"mo\":10,\"d\":25,\"h\":9,\"mi\":0,\"s\":0},"
        "\"schedule\":{\"start_min\":0,\"duration_min\":0},"
        "\"tank_water_ml\":50000,\"tank_capacity_ml\":50000,"
        "\"faults\":{\"rs485\":false,\"config_flash\":false,\"oled\":false,\"buzzer\":false}},"
        "\"pcs\":[{\"id\":1,\"serial\":\"PC-0001\",\"address\":2,\"pump_on\":false,"
        "\"pressure_pa\":200000,"
        "\"faults\":{\"leak\":false,\"config_storage\":false,\"pump\":false,"
        "\"valve\":false,\"water_meter\":false,\"rs485\":false},"
        "\"lines\":[{\"id\":1,\"valve_open\":false,\"fault_break\":false,"
        "\"vcs\":[{\"id\":1,\"serial\":\"VC-0001\",\"light_lux\":0,\"temp_mc\":22000,"
        "\"moisture_pct\":101,\"pressure_pa\":0,\"pressure_valid\":true,"
        "\"faults\":{\"valve\":false,\"pressure_sensor\":false,\"temp\":false,\"light\":false}}]},"
        "{\"id\":2,\"valve_open\":false,\"fault_break\":false,\"vcs\":[]},"
        "{\"id\":3,\"valve_open\":false,\"fault_break\":false,\"vcs\":[]},"
        "{\"id\":4,\"valve_open\":false,\"fault_break\":false,\"vcs\":[]}]}]}";
    TEST_ASSERT_FALSE(deserializeTopology(bad_moist, strlen(bad_moist), &out, &err));
}

static void test_file_round_trip(void)
{
    char path[128];
    snprintf(path, sizeof(path), "/tmp/irr_topo_test_%d.json", (int)getpid());

    SimTopology t = makeDefaultTopology();
    t.wc.tank_water_ml = 99999;
    std::string err;
    TEST_ASSERT_TRUE(saveTopologyFile(t, path, &err));

    SimTopology loaded;
    TEST_ASSERT_TRUE(loadTopologyFile(loaded, path, &err));
    TEST_ASSERT_EQUAL_INT64(99999, loaded.wc.tank_water_ml);

    unlink(path);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_default_seeding);
    RUN_TEST(test_add_vc_bound);
    RUN_TEST(test_remove_vc_renumbering);
    RUN_TEST(test_find_helpers);
    RUN_TEST(test_pressure_propagation_matrix);
    RUN_TEST(test_model_pressure_remains_available_to_workbench);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_network_type_rejects_unknown);
    RUN_TEST(test_deserialize_rejects_malformed);
    RUN_TEST(test_deserialize_rejects_out_of_range);
    RUN_TEST(test_file_round_trip);
    return UNITY_END();
}

// Requirements: SYS-T-008, FLS-T-003
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>

#include "unity.h"
#include "controllers/wc/api/wc_api_util.h"
#include "sim/api/sim_api.h"
#include "sim/world/topology_io.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "tests/helpers/shared_owner_fixture.h"

static char g_dir[1024];
static char g_path[1200];

extern "C" void setUp(void)
{
    const char *tmp = std::getenv("TMPDIR");
    int n = std::snprintf(g_dir, sizeof(g_dir), "%s/config_apply_XXXXXX",
                           tmp != nullptr && *tmp != '\0' ? tmp : "/tmp");
    TEST_ASSERT_TRUE(n > 0 && static_cast<size_t>(n) < sizeof(g_dir));
    TEST_ASSERT_NOT_NULL(mkdtemp(g_dir));
    std::snprintf(g_path, sizeof(g_path), "%s/topology.json", g_dir);
}

extern "C" void tearDown(void)
{
    (void)irr_wc_api_set_clock_source(nullptr);
    irr_wc_api_set_world_source(nullptr);
    irr_sim_api_set_watering_cfg_source(nullptr);
    (void)unlink(g_path);
    (void)rmdir(g_dir);
}

static void idle_config(irr_wc_watering_cfg_t *out)
{
    *out = {};
    out->period = IRR_WC_PERIOD_ALLDAY;
    std::memcpy(out->start_time, "23:59", 6);
    out->freq_times = 1;
    out->freq_per_days = 1;
    out->portion_ml = 20;
    out->humidity_target_pct = 40;
    out->max_duration_s = 60;
}

static irr_wc_watering_status_t load(const irr::SimTopology &topology)
{
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(irr::saveTopologyFile(topology, g_path, &error), error.c_str());
    int fd = open(g_path, O_RDWR);
    TEST_ASSERT_TRUE(fd >= 0);
    int sync_result = fsync(fd);
    close(fd);
    TEST_ASSERT_EQUAL_INT(0, sync_result);
    irr::SimTopology saved;
    bool loaded = irr::loadTopologyFile(saved, g_path, &error);
    TEST_ASSERT_TRUE_MESSAGE(loaded, error.c_str());
    TEST_ASSERT_EQUAL_size_t(topology.pcs.size(), saved.pcs.size());
    irr_wc_api_init();
    irr_wc_world_source_t source{};
    source.read_topology = irr_sim_api_world_read_topology;
    irr_wc_api_set_world_source(&source);
    irr_sim_api_set_fixture_path(g_path);
    irr_sim_api_set_watering_cfg_source(idle_config);
    irr_sim_api_init();
    irr_wc_watering_status_t status{};
    irr_sim_api_world_read_watering_status(&status);
    return status;
}

static void assert_refused(const irr::SimTopology &topology)
{
    irr_wc_watering_status_t status = load(topology);
    irr::wc::CcuRuntime rejected;
    TEST_ASSERT_FALSE(irr_sim_api_attach_runtime(&rejected));
    TEST_ASSERT_TRUE(status.config_unsupported);
    TEST_ASSERT_FALSE(status.active);
    TEST_ASSERT_EQUAL_UINT32(0, status.entries);
    TEST_ASSERT_EQUAL_UINT32(0, status.schedules_claimed);
    TEST_ASSERT_FALSE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_START, 1, 5000));
    TEST_ASSERT_FALSE(irr_sim_api_world_set_pump(true));
    TEST_ASSERT_FALSE(irr_sim_api_world_set_valve(1, true));
    TEST_ASSERT_FALSE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_STOP, 1, 0));
    TEST_ASSERT_TRUE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_ABORT, 0, 0));
    for (unsigned i = 0; i < 5; ++i) irr_sim_api_tick();
    irr_sim_api_world_read_watering_status(&status);
    TEST_ASSERT_TRUE(status.config_unsupported);
    TEST_ASSERT_FALSE(status.active);
    TEST_ASSERT_EQUAL_UINT32(0, status.schedules_claimed);
}

static void test_single_pc_plan_remains_supported(void)
{
    irr_wc_watering_status_t status = load(irr::makeDefaultTopology());
    TEST_ASSERT_TRUE(status.config_unsupported);
    TEST_ASSERT_EQUAL_UINT32(0, status.entries);
    TEST_ASSERT_TRUE(irr_test_owner_attach(0));
    irr_sim_api_world_read_watering_status(&status);
    TEST_ASSERT_FALSE(status.config_unsupported);
    TEST_ASSERT_FALSE(status.plan_overflow);
    TEST_ASSERT_EQUAL_UINT32(5, status.entries);
    TEST_ASSERT_TRUE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_START, 1, 5000));
    bool pumping = false;
    for (unsigned i = 0; i < 300 && !pumping; ++i) {
        irr_sim_api_tick();
        irr_wc_topology_t observed{};
        irr_sim_api_world_read_topology(&observed);
        irr_wc_world_t physical{};
        irr_sim_api_world_read(&physical);
        pumping = physical.pump_running && physical.valve_open[0] &&
            observed.pc_count == 1 && observed.pcs[0].pump_cycles > 0;
    }
    TEST_ASSERT_TRUE(pumping);
    auto *owner = static_cast<irr::wc::CcuRuntime *>(irr_test_owner_runtime());
    const auto operation = owner->watering().current().operation_id;
    TEST_ASSERT_NOT_EQUAL(0, operation);
    TEST_ASSERT_FALSE(owner->controlSuspended());
    TEST_ASSERT_FALSE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_STOP, 999, 0));
    TEST_ASSERT_EQUAL_UINT64(operation, owner->watering().current().operation_id);
    TEST_ASSERT_FALSE(owner->controlSuspended());
    const auto records = owner->operationStore().journal.count;
    const auto now = irr_sim_api_now_us();
    irr_sim_api_init();
    TEST_ASSERT_EQUAL_INT64(now, irr_sim_api_now_us());
    TEST_ASSERT_EQUAL_UINT32(records, owner->operationStore().journal.count);
    TEST_ASSERT_TRUE(irr_sim_api_attach_runtime(owner));
    TEST_ASSERT_FALSE(irr_sim_api_attach_runtime(nullptr));
    irr::wc::CcuRuntime replacement;
    TEST_ASSERT_FALSE(irr_sim_api_attach_runtime(&replacement));
    TEST_ASSERT_FALSE(irr_sim_api_world_set_pump(true));
    TEST_ASSERT_FALSE(irr_sim_api_world_set_valve(1, true));
    TEST_ASSERT_TRUE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_ABORT, 1, 0));
    TEST_ASSERT_TRUE(owner->controlSuspended());
    for (unsigned i = 0; i < 500; ++i) irr_sim_api_tick();
    irr_wc_world_t stopped{};
    irr_sim_api_world_read(&stopped);
    TEST_ASSERT_FALSE(stopped.pump_running);
    for (unsigned i = 0; i < IRR_WC_MAX_VALVES; ++i)
        TEST_ASSERT_FALSE(stopped.valve_open[i]);
}

static void test_default_is_inspectable_not_commissioned(void)
{
    auto status = load(irr::makeDefaultTopology());
    TEST_ASSERT_TRUE(status.config_unsupported);
    TEST_ASSERT_EQUAL_UINT32(0, status.entries);
    TEST_ASSERT_FALSE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_START, 1, 5000));
    for (unsigned i = 0; i < 100; ++i) irr_sim_api_tick();
    irr_sim_api_world_read_watering_status(&status);
    TEST_ASSERT_FALSE(status.active);
    TEST_ASSERT_EQUAL_UINT32(0, status.schedules_claimed);
    TEST_ASSERT_EQUAL_UINT32(0, status.entries);
    irr::wc::CcuRuntime mismatched;
    TEST_ASSERT_TRUE(mismatched.commissioning().addDevice(
        0x80000001u, irr::wc::DeviceRole::Pc, 2)); /* discovered address is 5 */
    TEST_ASSERT_FALSE(irr_sim_api_attach_runtime(&mismatched));
    pid_t pid = fork();
    TEST_ASSERT_TRUE(pid >= 0);
    if (pid == 0) {
        irr::wc::CcuRuntime incomplete;
        bool safe = irr_sim_api_attach_runtime(&incomplete) &&
            !irr_sim_api_world_watering_cmd(IRR_WC_WATER_START, 1, 5000);
        for (unsigned i = 0; i < 20; ++i) irr_sim_api_tick();
        safe = safe && !incomplete.bootReady(irr_sim_api_now_us()) &&
            incomplete.loop().entryCount() == 0 && !incomplete.watering().active();
        _exit(safe ? 0 : 1);
    }
    int child = 0;
    TEST_ASSERT_EQUAL_INT(pid, waitpid(pid, &child, 0));
    TEST_ASSERT_TRUE(WIFEXITED(child) && WEXITSTATUS(child) == 0);
}

static void test_multi_pc_is_not_a_partial_watering_plan(void)
{
    irr::SimTopology topology = irr::makeDefaultTopology();
    irr::PcState second = topology.pcs[0];
    second.id = 2;
    second.address = 20;
    std::snprintf(second.serial, sizeof(second.serial), "PC-0002");
    for (irr::LineState &line : second.lines) line.vcs.clear();
    topology.pcs.push_back(second);
    assert_refused(topology);
}

static void test_malformed_or_role_colliding_serial_cannot_arm(void)
{
    irr::SimTopology topology = irr::makeDefaultTopology();
    std::snprintf(topology.pcs[0].lines[0].vcs[0].serial, 16, "VC-0001x");
    assert_refused(topology);
    std::snprintf(topology.pcs[0].lines[0].vcs[0].serial, 16, "VC-2147483648");
    assert_refused(topology);
}

static void test_truncated_inventory_cannot_enable_the_first_32_zones(void)
{
    irr::SimTopology topology = irr::makeDefaultTopology();
    irr::VcState model = topology.pcs[0].lines[0].vcs[0];
    for (irr::LineState &line : topology.pcs[0].lines) line.vcs.clear();
    for (unsigned i = 0; i < 33; ++i) {
        irr::VcState vc = model;
        std::snprintf(vc.serial, sizeof(vc.serial), "VC-%04u", i + 1);
        vc.address = static_cast<int>(i + 3);
        vc.id = static_cast<int>(i < 30 ? i + 1 : i - 29);
        topology.pcs[0].lines[i < 30 ? 0 : 1].vcs.push_back(vc);
    }
    assert_refused(topology);
}

static void test_clock_projection_honors_owner_persistence_fence(void)
{
    irr_wc_api_init();
    uint8_t bytes[8u * IRR_CLOCK_STORE_RECORD_SIZE];
    std::memset(bytes, 0xff, sizeof(bytes));
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, bytes, sizeof(bytes), 1);
    irr::wc::CcuRuntime owner;
    TEST_ASSERT_TRUE(owner.configureClockStore(&media, 0, sizeof(bytes)));
    struct ClockPort {
        irr::wc::CcuRuntime *owner;
        irr_time_us now;
    } port{&owner, 1000};
    irr_wc_clock_source_t source{&port, [](void *ctx, irr_clock_snapshot_t *out) {
        auto *p = static_cast<ClockPort *>(ctx);
        return p->owner->clockSnapshot(p->now, *out);
    }};
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(&source));
    irr_clock_snapshot_t snapshot{};
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_TRUE(owner.configureClock(10000, 1000, 0));
    irr_calendar_t utc{};
    utc.year = 2026; utc.month = 11; utc.day = 16; utc.valid = true;
    TEST_ASSERT_TRUE(owner.syncClock(IRR_CLOCK_SRC_MANUAL, utc, port.now, 12, 100));
    const auto before = owner.clock();
    ++port.now;
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_TRUE(snapshot.valid);
    TEST_ASSERT_EQUAL_INT64(1, snapshot.holdover_us);
    TEST_ASSERT_EQUAL_UINT64(13, snapshot.error_bound_us);
    TEST_ASSERT_EQUAL_MEMORY(&before, &owner.clock(), sizeof(before));

    media.fault.fail_sync = true;
    TEST_ASSERT_FALSE(owner.syncClock(IRR_CLOCK_SRC_NTP, utc, port.now, 0, 0));
    /* Raw retained authority is still valid. Only the owner can expose the
     * failed durable checkpoint fence, so projecting raw clock() is unsafe. */
    TEST_ASSERT_TRUE(irr_clock_valid(&owner.clock(), port.now));
    TEST_ASSERT_TRUE(irr_wc_api_read_clock(&snapshot));
    TEST_ASSERT_FALSE(snapshot.valid);
    TEST_ASSERT_FALSE(snapshot.utc.valid);
    TEST_ASSERT_FALSE(snapshot.local.valid);
    TEST_ASSERT_EQUAL_INT(IRR_CLOCK_SRC_MANUAL, snapshot.source);
    TEST_ASSERT_EQUAL_INT64(1, snapshot.holdover_us);
    TEST_ASSERT_EQUAL_UINT64(13, snapshot.error_bound_us);
    TEST_ASSERT_EQUAL_MEMORY(&before, &owner.clock(), sizeof(before));
    TEST_ASSERT_TRUE(irr_wc_api_set_clock_source(nullptr));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_clock_projection_honors_owner_persistence_fence);
    RUN_TEST(test_default_is_inspectable_not_commissioned);
    RUN_TEST(test_multi_pc_is_not_a_partial_watering_plan);
    RUN_TEST(test_malformed_or_role_colliding_serial_cannot_arm);
    RUN_TEST(test_truncated_inventory_cannot_enable_the_first_32_zones);
    RUN_TEST(test_single_pc_plan_remains_supported);
    return UNITY_END();
}

// Requirements: SYS-T-008, SYS-T-009, FLS-T-013, FLS-T-014
#include "apps/control_owner.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/wc/api/configuration_api.h"
#include "hal/host/hal_host.h"
#include "unity.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>

using irr::host::ControlOwner;
using irr::wc::CcuRuntime;
static std::string directory, profile_path;
static const char *files[] = {"control-config.bin", "control-operations.bin", "control-clock.bin"};

static std::string profile()
{
    return R"({"schema":2,"model":"host-fram","operation_identity":"0123456789abcdef0123456789abcdef",
"config_bytes":32768,"operation_bytes":32768,"clock_bytes":0,"test_commissioning":true,
"devices":[{"role":"pc","serial":100,"address":10},{"role":"vc","serial":1,"address":3}],
"zones":[{"zone_id":"1","destination":0,"pc_serial":100,"vc_serial":1,"outlet":0,
"network":"linear","soil_serial":1,"max_plants":8,"volume_limit_ul":"1000000","max_runtime_us":"60000000",
"rolling_cap_ul":"2000000","minimum_interval_us":"0"}],
"budget":{"profile_id":"1","capacity_ul":"50000000","reserve_ul":"1000000","initial_inventory_ul":"10000000"},
"clock":{"source":"host-system","max_holdover_us":"3600000000","max_error_us":"1000000",
"sample_error_us":"1000","drift_ppm":"100","offset_min":0}})";
}
static void save(const std::string &path, const std::string &bytes)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();
    TEST_ASSERT_TRUE(out.good());
}
static std::string load(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    TEST_ASSERT_TRUE(in.good());
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
extern "C" void setUp(void)
{
    char name[] = "/tmp/host_control_owner_XXXXXX";
    TEST_ASSERT_NOT_NULL(mkdtemp(name));
    directory = name; profile_path = directory + "/profile.json";
    save(profile_path, profile());
    irr_wc_configuration_set_source(nullptr);
    irr_hal_host_set_now(0);
}
extern "C" void tearDown(void)
{
    irr_wc_configuration_set_source(nullptr);
    for (const char *file : files) unlink((directory + "/alias/" + file).c_str());
    unlink((directory + "/alias/.control.lock").c_str());
    rmdir((directory + "/alias").c_str());
    for (const char *file : files) unlink((directory + "/" + file).c_str());
    unlink(profile_path.c_str()); unlink((directory + "/.control.lock").c_str());
    rmdir(directory.c_str());
}
static void open(ControlOwner &owner, bool provision = true)
{
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(owner.open(directory.c_str(), profile_path.c_str(), provision, error), error.c_str());
}
static irr_config_zone_t zone()
{
    irr_config_zone_t z{};
    z.pc_serial = 100; z.vc_serial = 1; z.soil_serial = 1;
    z.plant_count = 1; z.network = IRR_NETWORK_TRUNK; z.policy = IRR_CONFIG_OFF;
    z.enabled = 1;
    return z;
}
static void boot_evidence(CcuRuntime &runtime)
{
    runtime.recordBootCheck(IRR_CCU_BOOT_CHECK_IDENTITY, true, 0);
    runtime.recordBootCheck(IRR_CCU_BOOT_CHECK_BUS, true, 0);
}
static void assert_disarmed(CcuRuntime &runtime)
{
    TEST_ASSERT_FALSE(runtime.commissioning().find(100)->armed);
    TEST_ASSERT_FALSE(runtime.commissioning().find(1)->armed);
}
static void test_reopen_cas_and_effective_revision()
{
    {
        CcuRuntime runtime;
        ControlOwner owner(runtime); open(owner);
        TEST_ASSERT_TRUE(irr_wc_configuration_attached());
        uint64_t id = 0, revision = 0;
        auto z = zone();
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 0, id, revision, 0));
        TEST_ASSERT_EQUAL_UINT64(1, id);
        TEST_ASSERT_EQUAL_UINT64(1, revision);
        TEST_ASSERT_EQUAL_UINT64(1, runtime.effectiveConfigurationRevision());
        z.id = id; z.plant_count = 2;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_STALE, runtime.upsertZoneConfiguration(z, 0, id, revision, 0));
    }
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
    CcuRuntime recovered;
    ControlOwner owner(recovered); open(owner, false);
    irr_config_snapshot_t snapshot{};
    TEST_ASSERT_TRUE(recovered.configurationSnapshot(snapshot));
    TEST_ASSERT_EQUAL_UINT32(1, snapshot.count);
    TEST_ASSERT_EQUAL_UINT64(1, snapshot.revision);
    TEST_ASSERT_EQUAL_UINT64(1, recovered.effectiveConfigurationRevision());
    assert_disarmed(recovered);
    TEST_ASSERT_TRUE(recovered.controlSuspended());
    uint64_t id = 1, revision = 0;
    auto z = zone(); z.id = 1; z.plant_count = 2;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, recovered.upsertZoneConfiguration(z, 1, id, revision, 0));
    TEST_ASSERT_EQUAL_UINT64(2, revision);
}
static void test_committed_config_survives_killed_process_disarmed()
{
    int channel[2]; TEST_ASSERT_EQUAL_INT(0, pipe(channel));
    pid_t child = fork(); TEST_ASSERT_TRUE(child >= 0);
    if (child == 0) {
        close(channel[0]);
        CcuRuntime runtime; ControlOwner owner(runtime);
        std::string error;
        if (!owner.open(directory.c_str(), profile_path.c_str(), true, error)) _exit(2);
        auto z = zone(); uint64_t id = 0, revision = 0;
        if (runtime.upsertZoneConfiguration(z, 0, id, revision, 0) != IRR_CONFIG_OK) _exit(3);
        boot_evidence(runtime);
        if (!owner.enableFirstRun(error)) _exit(4);
        char ready = 'R';
        if (write(channel[1], &ready, 1) != 1) _exit(5);
        for (;;) pause();
    }
    close(channel[1]); char ready = 0;
    ssize_t got = read(channel[0], &ready, 1); close(channel[0]);
    kill(child, SIGKILL); int status = 0; waitpid(child, &status, 0);
    TEST_ASSERT_EQUAL_INT(1, got); TEST_ASSERT_EQUAL_CHAR('R', ready);
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner, false);
    TEST_ASSERT_EQUAL_UINT64(1, runtime.effectiveConfigurationRevision());
    assert_disarmed(runtime);
    TEST_ASSERT_TRUE(runtime.controlSuspended());
    boot_evidence(runtime); std::string error;
    TEST_ASSERT_FALSE(owner.enableFirstRun(error));
    assert_disarmed(runtime);
}
static void test_invalid_profile_never_changes_existing_media()
{
    { CcuRuntime runtime; ControlOwner owner(runtime); open(owner); }
    const auto before_config = load(directory + "/" + files[0]);
    const auto before_operations = load(directory + "/" + files[1]);
    const std::string valid = profile();
    std::string invalid[] = {
        valid + " false", "{\"schema\":1,\"schema\":1}",
        valid.substr(0, valid.size() - 1) + ",\"surprise\":1}",
        std::string(32769, ' ')
    };
    for (const auto &input : invalid) {
        save(profile_path, input);
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), true, error));
        TEST_ASSERT_FALSE(error.empty());
        TEST_ASSERT_TRUE(before_config == load(directory + "/" + files[0]));
        TEST_ASSERT_TRUE(before_operations == load(directory + "/" + files[1]));
        TEST_ASSERT_FALSE(runtime.configurationReady());
    }
}
static void test_missing_journal_and_partial_media_are_never_formatted()
{
    { CcuRuntime runtime; ControlOwner owner(runtime); open(owner); }
    const auto before = load(directory + "/" + files[0]);
    TEST_ASSERT_EQUAL_INT(0, unlink((directory + "/" + files[1]).c_str()));
    for (bool provision : {false, true}) {
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), provision, error));
        TEST_ASSERT_TRUE(before == load(directory + "/" + files[0]));
        TEST_ASSERT_EQUAL_INT(-1, access((directory + "/" + files[1]).c_str(), F_OK));
    }
}
static void test_wrong_identity_preserves_existing_journal()
{
    { CcuRuntime runtime; ControlOwner owner(runtime); open(owner); }
    const auto before = load(directory + "/" + files[1]);
    std::string wrong = profile();
    wrong.replace(wrong.find("0123456789abcdef0123456789abcdef"), 32, "1123456789abcdef0123456789abcdef");
    save(profile_path, wrong);
    CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
    TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), false, error));
    TEST_ASSERT_FALSE(runtime.operationStoreReady());
    TEST_ASSERT_TRUE(before == load(directory + "/" + files[1]));
}
static void test_blank_existing_journal_is_not_automatically_provisioned()
{
    { CcuRuntime runtime; ControlOwner owner(runtime); open(owner); }
    const std::string blank(32768, char(0xff));
    save(directory + "/" + files[1], blank);
    for (bool provision : {false, true}) {
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), provision, error));
        TEST_ASSERT_TRUE(blank == load(directory + "/" + files[1]));
        TEST_ASSERT_FALSE(runtime.operationStoreReady());
    }
}
static void test_first_enable_requires_explicit_provision_and_boot_evidence()
{
    {
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), false, error));
        TEST_ASSERT_FALSE(owner.enableFirstRun(error));
    }
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
    std::string error;
    TEST_ASSERT_FALSE(owner.enableFirstRun(error));
    TEST_ASSERT_EQUAL_UINT64(0, runtime.operationStore().run_guard_id);
    assert_disarmed(runtime);
    boot_evidence(runtime);
    TEST_ASSERT_TRUE_MESSAGE(owner.enableFirstRun(error), error.c_str());
    TEST_ASSERT_TRUE(runtime.commissioning().find(100)->armed);
    TEST_ASSERT_TRUE(runtime.commissioning().find(1)->armed);
    runtime.abortAll(0);
    TEST_ASSERT_FALSE(owner.enableFirstRun(error));
}
static void test_profile_overflow_binding_and_unknown_keys_refused_before_media()
{
    const auto valid = profile();
    struct Change { const char *old_value; const char *new_value; } changes[] = {
        {"\"zone_id\":\"1\"", "\"zone_id\":\"01\""},
        {"\"zone_id\":\"1\"", "\"zone_id\":\"18446744073709551616\""},
        {"\"zone_id\":\"1\"", "\"zone_id\":\"18446744073709551615\""},
        {"\"pc_serial\":100", "\"pc_serial\":4294967296"},
        {"\"pc_serial\":100", "\"pc_serial\":101"},
        {"\"outlet\":0", "\"outlet\":256"},
        {"\"test_commissioning\":true", "\"test_commissioning\":false"},
        {"\"serial\":100", "\"serial\":100,\"serial\":100"},
        {"\"serial\":100", "\"serial\":0100"},
        {"\"address\":10", "\"address\":34"},
        {"\"zone_id\":\"1\"", "\"zone_id\":\"1\\u0000extra\""},
        {"\"schema\":2", "\"schema\":1"},
        {"\"profile_id\":\"1\"", "\"profile_id\":\"0\""},
        {"\"capacity_ul\":\"50000000\"", "\"capacity_ul\":\"0\""},
        {"\"reserve_ul\":\"1000000\"", "\"reserve_ul\":\"50000000\""},
        {"\"initial_inventory_ul\":\"10000000\"", "\"initial_inventory_ul\":\"50000001\""},
        {"\"rolling_cap_ul\":\"2000000\"", "\"rolling_cap_ul\":\"0\""},
        {"\"minimum_interval_us\":\"0\"", "\"minimum_interval_us\":\"86400000001\""},
        {"\"minimum_interval_us\":\"0\"", "\"minimum_interval_us\":\"-1\""}
    };
    for (const auto &change : changes) {
        auto invalid = valid;
        invalid.replace(invalid.find(change.old_value), std::strlen(change.old_value), change.new_value);
        save(profile_path, invalid);
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), true, error));
        TEST_ASSERT_EQUAL_INT(-1, access((directory + "/" + files[0]).c_str(), F_OK));
    }
}
static void test_normal_startup_does_not_reapply_initial_inventory()
{
    {
        CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
        irr_budget_t snapshot{};
        TEST_ASSERT_TRUE(runtime.budgetSnapshot(snapshot));
        TEST_ASSERT_TRUE(snapshot.tank_known);
        TEST_ASSERT_EQUAL_UINT64(10000000, snapshot.available_ul);
    }
    auto changed = profile();
    const char *old = "\"initial_inventory_ul\":\"10000000\"";
    changed.replace(changed.find(old), std::strlen(old), "\"initial_inventory_ul\":\"50000000\"");
    save(profile_path, changed);
    CcuRuntime recovered; ControlOwner owner(recovered); open(owner, false);
    irr_budget_t snapshot{};
    TEST_ASSERT_TRUE(recovered.budgetSnapshot(snapshot));
    TEST_ASSERT_TRUE(snapshot.tank_known);
    TEST_ASSERT_EQUAL_UINT64(10000000, snapshot.available_ul);
    TEST_ASSERT_EQUAL_UINT64(9000000, irr_budget_spendable(&snapshot));
}

static void test_budget_profile_change_cannot_rewrite_committed_authority()
{
    {
        CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
    }
    const auto before = load(directory + "/" + files[1]);
    auto changed = profile();
    const char *old = "\"rolling_cap_ul\":\"2000000\"";
    changed.replace(changed.find(old), std::strlen(old), "\"rolling_cap_ul\":\"3000000\"");
    save(profile_path, changed);
    CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
    TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), false, error));
    TEST_ASSERT_FALSE(runtime.budgetReady());
    TEST_ASSERT_TRUE(before == load(directory + "/" + files[1]));
    assert_disarmed(runtime);
}

static void test_control_namespace_excludes_second_owner()
{
    CcuRuntime first, second; ControlOwner a(first), b(second); open(a);
    // Remove the independent HTTP exclusivity gate to exercise the actual flock.
    irr_wc_configuration_set_source(nullptr);
    std::string error;
    TEST_ASSERT_FALSE(b.open(directory.c_str(), profile_path.c_str(), false, error));
    TEST_ASSERT_TRUE(error.find("lock") != std::string::npos);
    TEST_ASSERT_FALSE(second.operationStoreReady());
}
static void test_optional_clock_checkpoint_reopens_without_stale_sample()
{
    auto input = profile();
    input.replace(input.find("\"clock_bytes\":0"), std::strlen("\"clock_bytes\":0"), "\"clock_bytes\":16384");
    save(profile_path, input);
    {
        CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
        TEST_ASSERT_TRUE(runtime.clockStoreReady());
        irr_clock_snapshot_t clock{};
        TEST_ASSERT_TRUE(runtime.clockSnapshot(0, clock));
        TEST_ASSERT_TRUE(clock.valid);
        TEST_ASSERT_TRUE(clock.utc.year >= 2026);
    }
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner, false);
    TEST_ASSERT_TRUE(runtime.clockStoreReady());
    irr_clock_snapshot_t clock{};
    TEST_ASSERT_TRUE(runtime.clockSnapshot(0, clock));
    TEST_ASSERT_TRUE(clock.valid);
    TEST_ASSERT_EQUAL_INT(IRR_CLOCK_SRC_MANUAL, clock.source);
    TEST_ASSERT_TRUE(runtime.clockSnapshot(3600000001LL, clock));
    TEST_ASSERT_FALSE(clock.valid);
    assert_disarmed(runtime);
}
static void test_cross_directory_hardlinked_control_media_refused()
{
    CcuRuntime first; ControlOwner active(first); open(active);
    const auto alias = directory + "/alias";
    TEST_ASSERT_EQUAL_INT(0, mkdir(alias.c_str(), 0700));
    const auto config = load(directory + "/" + files[0]);
    const auto operations = load(directory + "/" + files[1]);
    for (unsigned i = 0; i < 2; ++i)
        TEST_ASSERT_EQUAL_INT(0, link((directory + "/" + files[i]).c_str(), (alias + "/" + files[i]).c_str()));
    irr_wc_configuration_set_source(nullptr);
    for (bool provision : {false, true}) {
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(alias.c_str(), profile_path.c_str(), provision, error));
        TEST_ASSERT_TRUE(error.find("link-count") != std::string::npos);
        TEST_ASSERT_FALSE(runtime.operationStoreReady());
        TEST_ASSERT_FALSE(runtime.configurationReady());
        TEST_ASSERT_FALSE(irr_wc_configuration_attached());
        TEST_ASSERT_TRUE(config == load(alias + "/" + files[0]));
        TEST_ASSERT_TRUE(operations == load(alias + "/" + files[1]));
    }
}
static void test_renamed_single_link_media_still_excludes_concurrent_owner()
{
    const auto alias = directory + "/alias";
    TEST_ASSERT_EQUAL_INT(0, mkdir(alias.c_str(), 0700));
    CcuRuntime rejected; ControlOwner blocked(rejected);
    {
        CcuRuntime first; ControlOwner active(first); open(active);
        const auto config = load(directory + "/" + files[0]);
        const auto operations = load(directory + "/" + files[1]);
        for (unsigned i = 0; i < 2; ++i) {
            TEST_ASSERT_EQUAL_INT(0, rename((directory + "/" + files[i]).c_str(), (alias + "/" + files[i]).c_str()));
            struct stat info{};
            TEST_ASSERT_EQUAL_INT(0, lstat((alias + "/" + files[i]).c_str(), &info));
            TEST_ASSERT_EQUAL_UINT(1, info.st_nlink);
        }
        irr_wc_configuration_set_source(nullptr);
        std::string error;
        TEST_ASSERT_FALSE(blocked.open(alias.c_str(), profile_path.c_str(), false, error));
        TEST_ASSERT_TRUE(error.find("cannot lock control media") != std::string::npos);
        TEST_ASSERT_FALSE(rejected.operationStoreReady());
        TEST_ASSERT_FALSE(irr_wc_configuration_attached());
        TEST_ASSERT_TRUE(config == load(alias + "/" + files[0]));
        TEST_ASSERT_TRUE(operations == load(alias + "/" + files[1]));
    }
    // Failed owner remains alive: both its namespace lock and descriptors must
    // already be released. Closing the active owner releases the inode locks.
    CcuRuntime recovered; ControlOwner owner(recovered); std::string error;
    TEST_ASSERT_TRUE_MESSAGE(owner.open(alias.c_str(), profile_path.c_str(), false, error), error.c_str());
    TEST_ASSERT_TRUE(recovered.operationStoreReady());
    assert_disarmed(recovered);
}
static void test_later_media_lock_failure_releases_all_opened_descriptors()
{
    { CcuRuntime runtime; ControlOwner owner(runtime); open(owner); }
    const auto config = load(directory + "/" + files[0]);
    const auto operations = load(directory + "/" + files[1]);
    int held = ::open((directory + "/" + files[1]).c_str(), O_RDWR | O_CLOEXEC);
    TEST_ASSERT_TRUE(held >= 0);
    TEST_ASSERT_EQUAL_INT(0, flock(held, LOCK_EX | LOCK_NB));
    CcuRuntime rejected; ControlOwner blocked(rejected); std::string error;
    const bool accepted = blocked.open(directory.c_str(), profile_path.c_str(), true, error);
    close(held);
    TEST_ASSERT_FALSE(accepted);
    TEST_ASSERT_TRUE(error.find("cannot lock control media") != std::string::npos);
    TEST_ASSERT_FALSE(rejected.operationStoreReady());
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
    TEST_ASSERT_TRUE(config == load(directory + "/" + files[0]));
    TEST_ASSERT_TRUE(operations == load(directory + "/" + files[1]));
    // Reopening while the failed owner is still alive proves no earlier media
    // descriptor or directory lock was retained by the failed attempt.
    CcuRuntime recovered; ControlOwner owner(recovered); open(owner, false);
    TEST_ASSERT_TRUE(recovered.operationStoreReady());
}
static void test_healthy_same_owner_explicit_rearm_after_commit()
{
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner); boot_evidence(runtime);
    std::string error;
    TEST_ASSERT_TRUE(owner.enableFirstRun(error));
    const auto token = runtime.operationStore().run_guard_id;
    auto z = zone(); uint64_t id = 0, revision = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 0, id, revision, 0));
    assert_disarmed(runtime);
    TEST_ASSERT_TRUE(owner.enableFirstRun(error));
    TEST_ASSERT_EQUAL_UINT64(token, runtime.operationStore().run_guard_id);
    TEST_ASSERT_TRUE(runtime.commissioning().find(1)->armed);
    runtime.abortAll(0);
    TEST_ASSERT_FALSE(owner.enableFirstRun(error));
}
static void test_invalid_combined_observation_bound_does_not_provision_media()
{
    const char *bounds[][2] = {
        {"9223372036854775806", "1"},
        {"9223372036854775805", "2"},
        {"1", "9223372036854775806"},
        {"9223372036854775806", "9223372036854775806"}
    };
    for (const auto &bound : bounds) {
        auto text = profile();
        text.insert(text.size() - 1, std::string(",\"flow_observation\":{\"meter_qualified\":true,\"quiet_us\":\"") +
                    bound[0] + "\",\"max_age_us\":\"" + bound[1] + "\"}");
        save(profile_path, text);
        CcuRuntime runtime;
        ControlOwner owner(runtime);
        std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), true, error));
        for (const char *file : files)
            TEST_ASSERT_EQUAL_INT(-1, access((directory + "/" + file).c_str(), F_OK));
        TEST_ASSERT_EQUAL_INT(-1, access((directory + "/.control.lock").c_str(), F_OK));
    }
    auto valid = profile();
    valid.insert(valid.size() - 1,
        ",\"flow_observation\":{\"meter_qualified\":true,\"quiet_us\":\"100000\",\"max_age_us\":\"50000\"}");
    save(profile_path, valid);
    CcuRuntime runtime;
    ControlOwner owner(runtime);
    open(owner);
}

static void test_qualification_digest_is_canonical_not_raw_profile_text(void)
{
    uint8_t expected[32], actual[32];
    {
        CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
        TEST_ASSERT_TRUE(runtime.cleanCheckpointDigest(expected));
        irr_time_us quiet = 77, age = 88;
        TEST_ASSERT_FALSE(owner.modelSessionObservation(quiet, age));
        TEST_ASSERT_EQUAL_INT64(77, quiet); TEST_ASSERT_EQUAL_INT64(88, age);
    }
    auto changed = profile();
    const char *devices = "\"devices\":[{\"role\":\"pc\",\"serial\":100,\"address\":10},{\"role\":\"vc\",\"serial\":1,\"address\":3}]";
    changed.replace(changed.find(devices), std::strlen(devices),
        "\"devices\":[{\"role\":\"vc\",\"serial\":1,\"address\":3},{\"role\":\"pc\",\"serial\":100,\"address\":10}]");
    const char *inventory = "\"initial_inventory_ul\":\"10000000\"";
    changed.replace(changed.find(inventory), std::strlen(inventory), "\"initial_inventory_ul\":\"50000000\"");
    save(profile_path, changed);
    {
        CcuRuntime runtime; ControlOwner owner(runtime); open(owner, false);
        TEST_ASSERT_TRUE(runtime.cleanCheckpointDigest(actual));
        TEST_ASSERT_EQUAL_MEMORY(expected, actual, sizeof(actual));
        irr_budget_t water{}; TEST_ASSERT_TRUE(runtime.budgetSnapshot(water));
        TEST_ASSERT_EQUAL_UINT64(10000000, water.available_ul);
    }
    const char *error = "\"max_error_us\":\"1000000\"";
    changed.replace(changed.find(error), std::strlen(error), "\"max_error_us\":\"2000000\"");
    save(profile_path, changed);
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner, false);
    TEST_ASSERT_TRUE(runtime.cleanCheckpointDigest(actual));
    TEST_ASSERT_TRUE(std::memcmp(expected, actual, sizeof(actual)) != 0);
}

static void test_model_session_optin_is_not_implicit_qualification(void)
{
    auto invalid = profile();
    invalid.insert(invalid.size() - 1, ",\"clean_model_session_qualified\":true");
    save(profile_path, invalid);
    {
        CcuRuntime runtime; ControlOwner owner(runtime); std::string error;
        TEST_ASSERT_FALSE(owner.open(directory.c_str(), profile_path.c_str(), true, error));
        for (const char *file : files)
            TEST_ASSERT_EQUAL_INT(-1, access((directory + "/" + file).c_str(), F_OK));
    }
    auto valid = profile();
    valid.insert(valid.size() - 1,
        ",\"clean_model_session_qualified\":true,\"flow_observation\":{\"meter_qualified\":true,\"quiet_us\":\"100000\",\"max_age_us\":\"50000\"}");
    save(profile_path, valid);
    CcuRuntime runtime; ControlOwner owner(runtime); open(owner);
    irr_time_us quiet = 0, age = 0;
    TEST_ASSERT_TRUE(owner.modelSessionObservation(quiet, age));
    TEST_ASSERT_EQUAL_INT64(100000, quiet); TEST_ASSERT_EQUAL_INT64(50000, age);
    TEST_ASSERT_EQUAL_INT((int)CcuRuntime::CleanRunResult::NotOwned, (int)runtime.closeCleanRun(true, 0));
    TEST_ASSERT_FALSE(runtime.commissioning().find(100)->armed);
}

static void assert_configured_dose_budget_boundary()
{
    CcuRuntime runtime;
    ControlOwner owner(runtime); open(owner);
    auto z = zone();
    z.plant_count = 4;
    uint64_t id = 0, revision = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 0, id, revision, 0));
    z.id = id;
    irr_config_snapshot_t before{};
    TEST_ASSERT_TRUE(runtime.configurationSnapshot(before));
    const auto media = load(directory + "/" + files[0]);
    z.policy = IRR_CONFIG_SCHEDULE;
    z.dose_ul = 200000;
    z.max_runtime_us = 30000000;
    z.volume_limit_ul = 1000000; /* A ceiling is not the actual planned dose. */
    z.recurrence.kind = IRR_RECUR_DAILY;
    z.recurrence.window_minutes = 1;
    uint64_t out_id = 99, out_rev = 98;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, runtime.upsertZoneConfiguration(z, 1, out_id, out_rev, 0));
    z.basis = IRR_CONFIG_PER_PLANT;
    z.dose_ul = 25001; /* Effective dose 100004, not the unscaled 25001. */
    irr_config_validation_t validation{};
    const auto operations = load(directory + "/" + files[1]);
    uint8_t runtime_before[sizeof(runtime)]; std::memcpy(runtime_before, &runtime, sizeof(runtime));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.validateZoneConfiguration(z, 1, validation));
    TEST_ASSERT_FALSE(validation.valid);
    TEST_ASSERT_EQUAL_STRING("commissioning_projection_or_budget", validation.reason);
    TEST_ASSERT_EQUAL_MEMORY(runtime_before, &runtime, sizeof(runtime));
    TEST_ASSERT_TRUE(operations == load(directory + "/" + files[1]));
    TEST_ASSERT_TRUE(media == load(directory + "/" + files[0]));
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_INVALID, runtime.upsertZoneConfiguration(z, 1, out_id, out_rev, 0));
    TEST_ASSERT_EQUAL_UINT64(99, out_id);
    TEST_ASSERT_EQUAL_UINT64(98, out_rev);
    irr_config_snapshot_t after{};
    TEST_ASSERT_TRUE(runtime.configurationSnapshot(after));
    TEST_ASSERT_EQUAL_MEMORY(&before, &after, sizeof(before));
    TEST_ASSERT_TRUE(media == load(directory + "/" + files[0]));
    z.dose_ul = 25000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.validateZoneConfiguration(z, 1, validation));
    TEST_ASSERT_TRUE(validation.valid); TEST_ASSERT_EQUAL_UINT64(100000, validation.effective_dose_ul);
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 1, id, revision, 0));
    TEST_ASSERT_EQUAL_UINT64(2, revision);
    irr_ccu_config_explanation_t explanation{};
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.explainZoneConfiguration(id, revision, 0, explanation));
    TEST_ASSERT_EQUAL_UINT64(validation.effective_dose_ul, explanation.effective_dose_ul);
    irr_operation_view_t absent{};
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_ERR_NOT_FOUND, owner.lookupOperation(123, absent));
    z.basis = IRR_CONFIG_PER_ZONE;
    z.dose_ul = 100000;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 2, id, revision, 0));
    TEST_ASSERT_EQUAL_UINT64(3, revision);
    irr_budget_t budget{};
    TEST_ASSERT_TRUE(runtime.budgetSnapshot(budget));
    TEST_ASSERT_EQUAL_UINT64(0, irr_budget_spendable(&budget));
    assert_disarmed(runtime);
}

static void test_configured_dose_must_fit_commissioned_rolling_cap()
{
    auto text = profile();
    text.replace(text.find("\"rolling_cap_ul\":\"2000000\""),
        std::strlen("\"rolling_cap_ul\":\"2000000\""), "\"rolling_cap_ul\":\"100000\"");
    text.replace(text.find("\"initial_inventory_ul\":\"10000000\""),
        std::strlen("\"initial_inventory_ul\":\"10000000\""), "\"initial_inventory_ul\":\"0\"");
    save(profile_path, text);
    assert_configured_dose_budget_boundary();
}

static void test_configured_dose_must_fit_maximum_usable_tank()
{
    auto text = profile();
    text.replace(text.find("\"capacity_ul\":\"50000000\""),
        std::strlen("\"capacity_ul\":\"50000000\""), "\"capacity_ul\":\"1100000\"");
    text.replace(text.find("\"initial_inventory_ul\":\"10000000\""),
        std::strlen("\"initial_inventory_ul\":\"10000000\""), "\"initial_inventory_ul\":\"0\"");
    save(profile_path, text);
    assert_configured_dose_budget_boundary();
}

static void test_owner_queue_pure_expired_snapshot_and_atomic_cancel()
{
    CcuRuntime runtime; ControlOwner owner(runtime);
    irr_ccu_queue_snapshot_t q{};
    TEST_ASSERT_FALSE(owner.queueSnapshot(0, q));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_UNAVAILABLE,
        owner.cancelQueuedOperation(q.authority, 1, 0));
    open(owner); boot_evidence(runtime);
    auto z = zone(); z.dose_ul = 5000; z.volume_limit_ul = 100000;
    z.max_runtime_us = 30000000;
    z.manual_dose_ul = 5000; z.manual_basis = IRR_CONFIG_PER_ZONE; z.manual_max_runtime_us = 30000000;
    z.policy = IRR_CONFIG_SCHEDULE; z.recurrence.kind = IRR_RECUR_DAILY;
    z.recurrence.window_minutes = 1;
    uint64_t id = 0, revision = 0;
    TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(z, 0, id, revision, 0));
    std::string error; TEST_ASSERT_TRUE_MESSAGE(owner.enableFirstRun(error), error.c_str());
    runtime.supervisor().noteLink(100, true, 0); runtime.supervisor().noteLink(1, true, 0);
    irr_operation_key_t key{}; key.bytes[0] = 1;
    irr_operation_view_t view{}; bool duplicate = false;
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK,
        runtime.startClientOperation(id, revision, key, 0, view, duplicate));
    const auto config = load(directory + "/" + files[0]);
    const auto operations = load(directory + "/" + files[1]);
    unsigned char before[sizeof(runtime)]; std::memcpy(before, &runtime, sizeof(runtime));
    TEST_ASSERT_TRUE(owner.queueSnapshot(30000000, q));
    TEST_ASSERT_EQUAL_UINT32(1, q.waiting_count); TEST_ASSERT_TRUE(q.waiting[0].deadline_reached);
    TEST_ASSERT_EQUAL_UINT64(view.id, q.waiting[0].id);
    TEST_ASSERT_EQUAL_MEMORY(before, &runtime, sizeof(runtime));
    TEST_ASSERT_TRUE(config == load(directory + "/" + files[0]));
    TEST_ASSERT_TRUE(operations == load(directory + "/" + files[1]));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_COMMITTED,
        owner.cancelQueuedOperation(q.authority, view.id, 30000000));
    TEST_ASSERT_EQUAL_INT(IRR_CCU_CANCEL_QUEUED_NOT_QUEUED,
        owner.cancelQueuedOperation(q.authority, view.id, 30000001));
    TEST_ASSERT_TRUE(owner.queueSnapshot(30000001, q));
    TEST_ASSERT_EQUAL_UINT32(0, q.waiting_count); TEST_ASSERT_FALSE(q.active_present);
    TEST_ASSERT_EQUAL_INT(IRR_OPERATION_STORE_OK, owner.lookupOperation(view.id, view));
    TEST_ASSERT_EQUAL_INT(IRR_OP_OUTCOME_CANCELLED, view.outcome);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_owner_queue_pure_expired_snapshot_and_atomic_cancel);
    RUN_TEST(test_configured_dose_must_fit_commissioned_rolling_cap);
    RUN_TEST(test_configured_dose_must_fit_maximum_usable_tank);
    RUN_TEST(test_qualification_digest_is_canonical_not_raw_profile_text);
    RUN_TEST(test_model_session_optin_is_not_implicit_qualification);
    RUN_TEST(test_invalid_combined_observation_bound_does_not_provision_media);
    RUN_TEST(test_reopen_cas_and_effective_revision);
    RUN_TEST(test_committed_config_survives_killed_process_disarmed);
    RUN_TEST(test_invalid_profile_never_changes_existing_media);
    RUN_TEST(test_missing_journal_and_partial_media_are_never_formatted);
    RUN_TEST(test_wrong_identity_preserves_existing_journal);
    RUN_TEST(test_blank_existing_journal_is_not_automatically_provisioned);
    RUN_TEST(test_first_enable_requires_explicit_provision_and_boot_evidence);
    RUN_TEST(test_profile_overflow_binding_and_unknown_keys_refused_before_media);
    RUN_TEST(test_normal_startup_does_not_reapply_initial_inventory);
    RUN_TEST(test_budget_profile_change_cannot_rewrite_committed_authority);
    RUN_TEST(test_control_namespace_excludes_second_owner);
    RUN_TEST(test_optional_clock_checkpoint_reopens_without_stale_sample);
    RUN_TEST(test_cross_directory_hardlinked_control_media_refused);
    RUN_TEST(test_renamed_single_link_media_still_excludes_concurrent_owner);
    RUN_TEST(test_later_media_lock_failure_releases_all_opened_descriptors);
    RUN_TEST(test_healthy_same_owner_explicit_rearm_after_commit);
    return UNITY_END();
}

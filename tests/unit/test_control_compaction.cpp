// Requirements: FLS-T-013, FLS-T-014, SYS-T-008, SYS-T-009
#include "apps/control_owner.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/wc/api/configuration_api.h"
#include "hal/host/hal_host.h"
#include "hal/host/paged_file_media.h"
#include "unity.h"
#include <cerrno>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using irr::host::ControlOwner;
using irr::wc::CcuRuntime;
namespace {
enum class Fault { None, Reopen, ReopenedRead, SourceRead, TempSync, Rename,
                   DirectorySync, DirectoryClose, TemporaryClose, ReopenedClose, ReplaceTemp };
enum class Boundary { None, BeforeRename, AfterRename, AfterDirectorySync };
bool g_enabled = false, g_renamed = false, g_triggered = false;
Fault g_fault = Fault::None;
Boundary g_boundary = Boundary::None;
int g_source = -1, g_temp = -1, g_reopened = -1, g_directory = -1;
int g_temp_syncs = 0, g_channel = -1;
unsigned g_temp_closes = 0, g_reopened_closes = 0;
std::string directory, profile_path, snapshot_path, temp_path;
int caller_locks[2] = {-1, -1};

bool suffix(const char *path, const char *ending)
{
    const size_t a = std::strlen(path), b = std::strlen(ending);
    return a >= b && !std::strcmp(path + a - b, ending);
}
int injected_error()
{
    g_triggered = true;
    errno = EIO;
    return -1;
}
void boundary(Boundary point)
{
    if (g_boundary != point) return;
    const char ready = 'R';
    if (write(g_channel, &ready, 1) != 1) _exit(80);
    // The parent kills us once it observes this exact syscall boundary.
    alarm(10);
    for (;;) pause();
}
std::string load(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    TEST_ASSERT_TRUE_MESSAGE(in.good(), path.c_str());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void save(const std::string &path, const std::string &bytes)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();
    TEST_ASSERT_TRUE(out.good());
}
struct stat info(const std::string &path)
{
    struct stat st{};
    TEST_ASSERT_EQUAL_INT(0, lstat(path.c_str(), &st));
    return st;
}
void same_inode(const struct stat &before, const std::string &path)
{
    const auto after = info(path);
    TEST_ASSERT_EQUAL_UINT64(before.st_dev, after.st_dev);
    TEST_ASSERT_EQUAL_UINT64(before.st_ino, after.st_ino);
}
void replace(std::string &text, const char *from, const char *to)
{
    const auto at = text.find(from);
    TEST_ASSERT_TRUE(at != std::string::npos);
    text.replace(at, std::strlen(from), to);
}
void provision(bool configured = false, bool multistart = false)
{
    CcuRuntime runtime;
    ControlOwner owner(runtime);
    std::string error;
    TEST_ASSERT_TRUE_MESSAGE(owner.open(directory.c_str(), profile_path.c_str(), true, error), error.c_str());
    if (configured) {
        irr_config_zone_t zone{};
        zone.pc_serial = 2147483649u; zone.vc_serial = zone.soil_serial = 1;
        zone.plant_count = 1; zone.network = IRR_NETWORK_TRUNK; zone.policy = IRR_CONFIG_OFF;
        zone.enabled = 1;
        if (multistart) {
            zone.policy = IRR_CONFIG_SCHEDULE; zone.dose_ul = 5000;
            zone.volume_limit_ul = 100000; zone.max_runtime_us = 30000000;
            zone.recurrence.kind = IRR_RECUR_DAILY; zone.recurrence.window_minutes = 1;
            zone.recurrence.hour = 6; zone.recurrence.start_count = 4;
            for (unsigned i = 0; i < 3; ++i) {
                zone.recurrence.extra_hour[i] = uint8_t(12 + i * 3);
                zone.recurrence.extra_minute[i] = uint8_t(i * 5);
            }
        }
        uint64_t id = 0, revision = 0;
        TEST_ASSERT_EQUAL_INT(IRR_CONFIG_OK, runtime.upsertZoneConfiguration(zone, 0, id, revision, 0));
    }
}
ControlOwner::CompactPublication compact(irr_operation_compact_summary_t &summary,
                                      std::string &error, Fault fault = Fault::None)
{
    g_source = g_temp = g_reopened = g_directory = -1;
    g_temp_syncs = 0; g_renamed = g_triggered = false; g_fault = fault;
    g_temp_closes = g_reopened_closes = 0;
    g_enabled = true;
    const auto result = ControlOwner::compactOffline(snapshot_path.c_str(), profile_path.c_str(), summary, error);
    g_enabled = false;
    return result;
}
void refused(Fault fault = Fault::None, bool temp_exists = false)
{
    const auto operations = directory + "/control-operations.bin";
    const auto before = load(operations), config = load(directory + "/control-config.bin");
    const auto clock = load(directory + "/control-clock.bin"), profile = load(profile_path);
    const auto inode = info(operations);
    irr_operation_compact_summary_t summary;
    std::memset(&summary, 0x5a, sizeof summary);
    unsigned char unchanged[sizeof summary];
    std::memcpy(unchanged, &summary, sizeof summary);
    std::string error;
    const auto result = compact(summary, error, fault);
    TEST_ASSERT_EQUAL_INT(ControlOwner::NotPublished, result);
    TEST_ASSERT_FALSE(error.empty());
    TEST_ASSERT_EQUAL_MEMORY(unchanged, &summary, sizeof summary);
    TEST_ASSERT_TRUE(before == load(operations));
    TEST_ASSERT_TRUE(config == load(directory + "/control-config.bin"));
    TEST_ASSERT_TRUE(clock == load(directory + "/control-clock.bin"));
    TEST_ASSERT_TRUE(profile == load(profile_path));
    same_inode(inode, operations);
    TEST_ASSERT_EQUAL_INT(temp_exists ? 0 : -1, access(temp_path.c_str(), F_OK));
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
    if (fault != Fault::None) TEST_ASSERT_TRUE(g_triggered);
}
void append_invalid_policy()
{
    irr_paged_file_media_t media{};
    irr_paged_file_media_init(&media);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK, irr_paged_file_media_open(
        &media, (directory + "/control-operations.bin").c_str(), 32768, false));
    irr_journal_t journal{};
    irr_journal_init(&journal, &media.media, 0, 32768);
    (void)irr_journal_recover(&journal);
    TEST_ASSERT_TRUE(journal.ready);
    uint8_t payload[80]{};
    payload[0] = payload[1] = payload[2] = 1; // Schedule evidence contradicts the configured OFF zone.
    TEST_ASSERT_TRUE(irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY, payload, sizeof payload) != 0);
    irr_paged_file_media_close(&media);
}
unsigned source_calls = 0;
bool source_snapshot(void *, irr_config_snapshot_t *out, uint64_t *revision)
{
    ++source_calls; *out = {}; out->ready = true; out->revision = *revision = 77;
    return true;
}
irr_config_status_t source_upsert(void *, const irr_config_zone_t *, uint64_t, uint64_t *, uint64_t *)
{
    ++source_calls; return IRR_CONFIG_BUSY;
}
irr_config_status_t source_remove(void *, uint64_t, uint64_t, uint64_t *)
{
    ++source_calls; return IRR_CONFIG_BUSY;
}
struct HttpProbe { size_t offset = 0; std::string output; };
int source_read(void *ctx, uint8_t *bytes, size_t capacity, size_t *got)
{
    static const std::string request = "GET /owner HTTP/1.1\r\nHost: localhost\r\n\r\n";
    auto &probe = *static_cast<HttpProbe *>(ctx);
    *got = request.size() - probe.offset;
    if (*got > capacity) *got = capacity;
    std::memcpy(bytes, request.data() + probe.offset, *got); probe.offset += *got;
    return 0;
}
int source_write(void *ctx, const uint8_t *bytes, size_t size)
{
    static_cast<HttpProbe *>(ctx)->output.append(reinterpret_cast<const char *>(bytes), size);
    return 0;
}
}

extern "C" {
int __real_open(const char *, int, ...);
ssize_t __real_pread(int, void *, size_t, off_t);
int __real_fsync(int);
int __real_renameat(int, const char *, int, const char *);
int __real_close(int);

int __wrap_open(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args; va_start(args, flags); mode = va_arg(args, mode_t); va_end(args);
    }
    const bool temporary = g_enabled && suffix(path, "/.control-operations.compact.tmp");
    if (temporary && !(flags & O_CREAT) && g_fault == Fault::Reopen) return injected_error();
    const int fd = __real_open(path, flags, mode);
    if (g_enabled && fd >= 0) {
        if (!std::strcmp(path, directory.c_str()) && g_directory < 0) g_directory = fd;
        if (suffix(path, "/control-operations.bin")) g_source = fd;
        if (temporary) {
            if (flags & O_CREAT) g_temp = fd;
            else g_reopened = fd;
        }
    }
    return fd;
}
ssize_t __wrap_pread(int fd, void *bytes, size_t size, off_t offset)
{
    if (g_enabled && ((g_fault == Fault::ReopenedRead && fd == g_reopened) ||
        (g_fault == Fault::SourceRead && fd == g_source && g_reopened >= 0))) return injected_error();
    return __real_pread(fd, bytes, size, offset);
}
int __wrap_fsync(int fd)
{
    if (g_enabled) {
        if (fd == g_temp && ++g_temp_syncs >= 2 && g_fault == Fault::TempSync) return injected_error();
        if (fd == g_directory && g_renamed && g_fault == Fault::DirectorySync) return injected_error();
    }
    const int result = __real_fsync(fd);
    if (g_enabled && fd == g_directory && g_renamed && result == 0) boundary(Boundary::AfterDirectorySync);
    return result;
}
int __wrap_renameat(int from, const char *old_path, int to, const char *new_path)
{
    if (g_enabled) {
        boundary(Boundary::BeforeRename);
        if (g_fault == Fault::Rename) return injected_error();
        if (g_fault == Fault::ReplaceTemp) {
            // Simulate a namespace replacement after validation. Cleanup must
            // never unlink a replacement inode which this call did not create.
            if (unlinkat(from, old_path, 0)) _exit(81);
            int fd = __real_open(temp_path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
            if (fd < 0 || write(fd, "foreign", 7) != 7) _exit(82);
            __real_close(fd);
            return injected_error();
        }
    }
    const int result = __real_renameat(from, old_path, to, new_path);
    if (g_enabled && result == 0) {
        g_renamed = true;
        boundary(Boundary::AfterRename);
    }
    return result;
}
int __wrap_close(int fd)
{
    if (g_enabled && g_renamed) {
        if (fd == g_temp) ++g_temp_closes;
        if (fd == g_reopened) ++g_reopened_closes;
    }
    const bool fail = g_enabled && g_renamed &&
        ((fd == g_directory && g_fault == Fault::DirectoryClose) ||
         (fd == g_temp && g_fault == Fault::TemporaryClose) ||
         (fd == g_reopened && g_fault == Fault::ReopenedClose));
    const int result = __real_close(fd);
    return fail ? injected_error() : result;
}

void setUp(void)
{
    g_enabled = false; g_boundary = Boundary::None;
    char name[] = "/tmp/control_publication_XXXXXX";
    TEST_ASSERT_NOT_NULL(mkdtemp(name));
    directory = name; profile_path = directory + "/profile.json";
    snapshot_path = directory + "/snapshot.bin";
    temp_path = directory + "/.control-operations.compact.tmp";
    auto profile = load(IRR_TEST_SOURCE_DIR "/configs/host-control.example.json");
    replace(profile, "\"clock_bytes\": 0", "\"clock_bytes\": 16384");
    save(profile_path, profile);
    save(snapshot_path, "compatibility snapshot"); save(snapshot_path + ".sd", "compatibility SD");
    const std::string locks[] = {snapshot_path + ".lock", snapshot_path + ".sd.lock"};
    for (unsigned i = 0; i < 2; ++i) {
        caller_locks[i] = ::open(locks[i].c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        TEST_ASSERT_TRUE(caller_locks[i] >= 0);
        TEST_ASSERT_EQUAL_INT(0, flock(caller_locks[i], LOCK_EX | LOCK_NB));
    }
    irr_wc_configuration_set_source(nullptr);
    irr_hal_host_set_now(0);
}
void tearDown(void)
{
    g_enabled = false; g_boundary = Boundary::None;
    for (int &fd : caller_locks) { if (fd >= 0) close(fd); fd = -1; }
    irr_wc_configuration_set_source(nullptr);
    std::filesystem::remove_all(directory);
}
}

static void test_no_gain_publishes_fresh_inode_without_live_owner_side_effects()
{
    provision(true);
    const auto operations = directory + "/control-operations.bin";
    const auto before = load(operations), config = load(directory + "/control-config.bin");
    const auto clock = load(directory + "/control-clock.bin"), profile = load(profile_path);
    const auto snapshot = load(snapshot_path), sd = load(snapshot_path + ".sd");
    const auto inode = info(operations);
    CcuRuntime untouched;
    irr_operation_compact_summary_t summary{};
    std::string error;
    TEST_ASSERT_EQUAL_INT(ControlOwner::Published, compact(summary, error));
    TEST_ASSERT_EQUAL_UINT32(1, g_temp_closes);
    TEST_ASSERT_EQUAL_UINT32(1, g_reopened_closes);
    TEST_ASSERT_TRUE(error.empty()); TEST_ASSERT_TRUE(summary.verified);
    TEST_ASSERT_EQUAL_UINT32(0, summary.reclaimed_bytes);
    TEST_ASSERT_EQUAL_UINT32(0, summary.removed_policy_records);
    TEST_ASSERT_EQUAL_UINT32(summary.source_records, summary.destination_records);
    TEST_ASSERT_EQUAL_UINT32(summary.source_bytes, summary.destination_bytes);
    TEST_ASSERT_EQUAL_UINT64(0, summary.run_guard_id);
    TEST_ASSERT_TRUE(inode.st_ino != info(operations).st_ino);
    TEST_ASSERT_TRUE(before == load(operations));
    TEST_ASSERT_TRUE(config == load(directory + "/control-config.bin"));
    TEST_ASSERT_TRUE(clock == load(directory + "/control-clock.bin"));
    TEST_ASSERT_TRUE(profile == load(profile_path));
    TEST_ASSERT_TRUE(snapshot == load(snapshot_path)); TEST_ASSERT_TRUE(sd == load(snapshot_path + ".sd"));
    TEST_ASSERT_FALSE(irr_wc_configuration_attached());
    TEST_ASSERT_FALSE(untouched.operationStoreReady()); TEST_ASSERT_FALSE(untouched.configurationReady());
    TEST_ASSERT_EQUAL_UINT32(0, untouched.commissioning().count());
    TEST_ASSERT_EQUAL_INT(-1, access(temp_path.c_str(), F_OK));
}
static void test_stale_temp_refuses_without_deleting_or_truncating_it()
{
    provision(); save(temp_path, "stale evidence");
    const auto inode = info(temp_path);
    refused(Fault::None, true);
    TEST_ASSERT_EQUAL_STRING("stale evidence", load(temp_path).c_str()); same_inode(inode, temp_path);
}
static void test_v3_multistart_publication_and_cold_owner_reopen()
{
    provision(true, true);
    const auto operations = directory + "/control-operations.bin";
    const auto config = load(directory + "/control-config.bin");
    const auto clock = load(directory + "/control-clock.bin");
    irr_paged_file_media_t media{}; irr_paged_file_media_init(&media);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&media, operations.c_str(), 32768, false));
    irr_journal_t journal{}; irr_journal_init(&journal, &media.media, 0, 32768);
    (void)irr_journal_recover(&journal);
    uint8_t latest[irr::wc::WateringLoop::kPolicyV3Bytes]{};
    const uint8_t length = sizeof(latest);
    latest[0] = 3; latest[1] = latest[2] = 1;
    std::memset(latest + 10, 0xff, 24); // Pristine, unclaimed bootstrap snapshot.
    latest[80] = IRR_RECUR_DAILY; latest[93] = 6; latest[95] = 1; latest[98] = 4;
    for (unsigned i = 0; i < 3; ++i) {
        latest[99 + 2 * i] = uint8_t(12 + i * 3);
        latest[100 + 2 * i] = uint8_t(i * 5);
    }
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY, latest, length));
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY, latest, length));
    irr_paged_file_media_close(&media);
    irr_operation_compact_summary_t summary{}; std::string error;
    const auto publication = compact(summary, error);
    TEST_ASSERT_EQUAL_INT_MESSAGE(ControlOwner::Published, publication, error.c_str());
    TEST_ASSERT_TRUE(summary.verified);
    TEST_ASSERT_EQUAL_UINT32(1, summary.removed_policy_records);
    TEST_ASSERT_EQUAL_UINT32(IRR_JOURNAL_HEADER_SIZE + length + IRR_JOURNAL_CRC_SIZE, summary.reclaimed_bytes);
    TEST_ASSERT_TRUE(config == load(directory + "/control-config.bin"));
    TEST_ASSERT_TRUE(clock == load(directory + "/control-clock.bin"));
    {
        CcuRuntime runtime; ControlOwner owner(runtime);
        TEST_ASSERT_TRUE_MESSAGE(owner.open(directory.c_str(), profile_path.c_str(), false, error), error.c_str());
        TEST_ASSERT_TRUE(runtime.operationStoreReady());
        irr_config_snapshot_t snapshot{}; TEST_ASSERT_TRUE(runtime.configurationSnapshot(snapshot));
        TEST_ASSERT_EQUAL_UINT8(4, snapshot.zones[0].recurrence.start_count);
        for (unsigned i = 0; i < 3; ++i) {
            TEST_ASSERT_EQUAL_UINT8(latest[99 + 2 * i], snapshot.zones[0].recurrence.extra_hour[i]);
            TEST_ASSERT_EQUAL_UINT8(latest[100 + 2 * i], snapshot.zones[0].recurrence.extra_minute[i]);
        }
    }
    /* A CRC-valid malformed obsolete snapshot is not repaired by a later valid one. */
    auto bytes = load(operations);
    for (uint32_t off = 0; off < summary.destination_bytes;) {
        uint8_t p[IRR_JOURNAL_MAX_PAYLOAD], kind, len; uint64_t seq;
        const auto n = irr_journal_decode(reinterpret_cast<const uint8_t *>(bytes.data()) + off,
            summary.destination_bytes - off, &seq, &kind, p, &len);
        TEST_ASSERT_NOT_EQUAL(0, n);
        if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
            TEST_ASSERT_EQUAL_UINT8(length, len);
            TEST_ASSERT_EQUAL_MEMORY(latest, p, length);
            p[98] = 5;
            TEST_ASSERT_EQUAL_UINT32(n, irr_journal_encode(reinterpret_cast<uint8_t *>(&bytes[off]),
                n, seq, kind, p, len));
            break;
        }
        off += n;
    }
    save(operations, bytes);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK,
        irr_paged_file_media_open(&media, operations.c_str(), 32768, false));
    irr_journal_init(&journal, &media.media, 0, 32768); (void)irr_journal_recover(&journal);
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY, latest, length));
    irr_paged_file_media_close(&media);
    refused();
}
static void test_active_v4_policy_is_refused_even_when_superseded()
{
    provision();
    using irr::wc::WateringLoop;
    uint8_t policy[WateringLoop::kPolicyV4Bytes]{};
    policy[0] = 4; policy[1] = 2; policy[2] = 42;
    std::memset(policy + 10, 0xff, 24);
    policy[38] = policy[50] = 1;
    policy[46] = policy[58] = 1;
    policy[62] = IRR_MOISTURE_AWAITING_SOAK;
    policy[105] = 42;
    WateringLoop::PolicyValidationWorkspace workspace{};
    TEST_ASSERT_TRUE(WateringLoop::policyValidationCodec()(&workspace, policy, sizeof policy, false));
    irr_paged_file_media_t media{}; irr_paged_file_media_init(&media);
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK, irr_paged_file_media_open(
        &media, (directory + "/control-operations.bin").c_str(), 32768, false));
    irr_journal_t journal{}; irr_journal_init(&journal, &media.media, 0, 32768);
    (void)irr_journal_recover(&journal);
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY, policy, sizeof policy));
    irr_paged_file_media_close(&media);
    refused();
    policy[0] = 3;
    TEST_ASSERT_TRUE(WateringLoop::policyValidationCodec()(&workspace, policy, WateringLoop::kPolicyV3Bytes, false));
    TEST_ASSERT_EQUAL_INT(IRR_PAGED_FILE_OK, irr_paged_file_media_open(
        &media, (directory + "/control-operations.bin").c_str(), 32768, false));
    irr_journal_init(&journal, &media.media, 0, 32768); (void)irr_journal_recover(&journal);
    TEST_ASSERT_NOT_EQUAL(0, irr_journal_append(&journal, IRR_JOURNAL_KIND_OP_POLICY,
                                               policy, WateringLoop::kPolicyV3Bytes));
    irr_paged_file_media_close(&media);
    refused();
}
static void test_prepublication_fault_matrix_preserves_source_and_summary()
{
    provision();
    for (Fault fault : {Fault::Reopen, Fault::ReopenedRead, Fault::SourceRead, Fault::TempSync, Fault::Rename})
        refused(fault);
}
static void test_postrename_errors_report_uncertainty_without_rollback()
{
    provision();
    for (Fault fault : {Fault::DirectorySync, Fault::DirectoryClose, Fault::TemporaryClose, Fault::ReopenedClose}) {
        const auto path = directory + "/control-operations.bin";
        const auto before = load(path); const auto inode = info(path);
        irr_operation_compact_summary_t summary{}; std::string error;
        TEST_ASSERT_EQUAL_INT(ControlOwner::PublishedDurabilityUncertain, compact(summary, error, fault));
        TEST_ASSERT_TRUE(g_triggered); TEST_ASSERT_TRUE(summary.verified); TEST_ASSERT_FALSE(error.empty());
        TEST_ASSERT_TRUE(inode.st_ino != info(path).st_ino); TEST_ASSERT_TRUE(before == load(path));
        TEST_ASSERT_EQUAL_INT(-1, access(temp_path.c_str(), F_OK));
        TEST_ASSERT_EQUAL_UINT32(1, g_temp_closes);
        TEST_ASSERT_EQUAL_UINT32(1, g_reopened_closes);
    }
}
static void test_cleanup_preserves_foreign_replacement_inode()
{
    provision(); refused(Fault::ReplaceTemp, true);
    TEST_ASSERT_EQUAL_STRING("foreign", load(temp_path).c_str());
}
static void test_invalid_profile_identity_and_budget_are_read_only()
{
    provision(); const auto valid = load(profile_path);
    const char *from[] = {"\"schema\": 2", "0123456789abcdef0123456789abcdef", "\"capacity_ul\": \"50000000\""};
    const char *to[] = {"\"schema\": 1", "1123456789abcdef0123456789abcdef", "\"capacity_ul\": \"60000000\""};
    for (unsigned i = 0; i < 3; ++i) {
        auto changed = valid; replace(changed, from[i], to[i]); save(profile_path, changed); refused();
    }
}
static void test_invalid_configuration_projection_is_read_only()
{
    provision(true); auto changed = load(profile_path);
    replace(changed, "\"soil_serial\": 1", "\"soil_serial\": 0");
    save(profile_path, changed); refused();
}
static void test_maintenance_does_not_attach_replace_or_invoke_http_source()
{
    provision(); source_calls = 0;
    const irr_wc_configuration_source_t source{nullptr, false, source_snapshot, source_upsert, source_remove, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    TEST_ASSERT_TRUE(irr_wc_configuration_set_source(&source));
    irr_operation_compact_summary_t summary{}; std::string error;
    TEST_ASSERT_EQUAL_INT(ControlOwner::Published, compact(summary, error));
    TEST_ASSERT_EQUAL_UINT32(0, source_calls);
    TEST_ASSERT_TRUE(irr_wc_configuration_attached());
    HttpProbe probe;
    irr_http_stream_t stream{&probe, source_read, source_write};
    irr_http_request_t request{};
    const irr_http_route_t route{"GET", "/owner", irr_wc_configuration_status};
    TEST_ASSERT_EQUAL_INT(0, irr_http_serve(&stream, &request, &route, 1));
    TEST_ASSERT_EQUAL_UINT32(1, source_calls);
    TEST_ASSERT_NOT_NULL(std::strstr(probe.output.c_str(), "\"revision\":\"77\""));
}
static void test_torn_configuration_is_never_repaired()
{
    provision(true); auto bytes = load(directory + "/control-config.bin");
    bytes[0] ^= 1; save(directory + "/control-config.bin", bytes); refused();
}
static void test_invalid_policy_with_valid_frame_is_never_published()
{
    provision(true); append_invalid_policy(); refused();
}
static void test_namespace_and_media_locks_refuse_and_release_partial_acquisition()
{
    provision();
    for (const char *name : {".control.lock", "control-config.bin", "control-operations.bin", "control-clock.bin"}) {
        int fd = ::open((directory + "/" + name).c_str(), O_RDWR | O_CLOEXEC);
        TEST_ASSERT_TRUE(fd >= 0); TEST_ASSERT_EQUAL_INT(0, flock(fd, LOCK_EX | LOCK_NB));
        refused(); close(fd);
    }
    irr_operation_compact_summary_t summary{}; std::string error;
    TEST_ASSERT_EQUAL_INT(ControlOwner::Published, compact(summary, error));
}
static void test_hardlink_and_snapshot_aliases_are_refused()
{
    provision(); const auto operations = directory + "/control-operations.bin";
    const auto alias = directory + "/alias";
    TEST_ASSERT_EQUAL_INT(0, link(operations.c_str(), alias.c_str())); refused(); unlink(alias.c_str());
    unlink(snapshot_path.c_str());
    TEST_ASSERT_EQUAL_INT(0, symlink(operations.c_str(), snapshot_path.c_str())); refused();
}
static void test_kill_boundaries_leave_old_or_new_complete_generation()
{
    provision();
    for (Boundary point : {Boundary::BeforeRename, Boundary::AfterRename, Boundary::AfterDirectorySync}) {
        const auto path = directory + "/control-operations.bin";
        const auto bytes = load(path); const auto inode = info(path);
        int channel[2]; TEST_ASSERT_EQUAL_INT(0, pipe(channel));
        const pid_t child = fork(); TEST_ASSERT_TRUE(child >= 0);
        if (!child) {
            close(channel[0]); g_channel = channel[1]; g_boundary = point;
            irr_operation_compact_summary_t summary{}; std::string error;
            (void)compact(summary, error); _exit(83);
        }
        close(channel[1]);
        pollfd pending{channel[0], POLLIN, 0};
        int ready; do { ready = poll(&pending, 1, 5000); } while (ready < 0 && errno == EINTR);
        char mark = 0; const auto count = ready > 0 ? read(channel[0], &mark, 1) : -1;
        close(channel[0]); kill(child, SIGKILL);
        int status = 0; TEST_ASSERT_EQUAL_INT(child, waitpid(child, &status, 0));
        TEST_ASSERT_EQUAL_INT(1, ready); TEST_ASSERT_EQUAL_INT(1, count); TEST_ASSERT_EQUAL_CHAR('R', mark);
        TEST_ASSERT_TRUE(WIFSIGNALED(status)); TEST_ASSERT_EQUAL_INT(SIGKILL, WTERMSIG(status));
        TEST_ASSERT_TRUE(bytes == load(path));
        if (point == Boundary::BeforeRename) {
            same_inode(inode, path); TEST_ASSERT_EQUAL_INT(0, access(temp_path.c_str(), F_OK));
            refused(Fault::None, true); unlink(temp_path.c_str());
        } else {
            TEST_ASSERT_TRUE(inode.st_ino != info(path).st_ino);
            TEST_ASSERT_EQUAL_INT(-1, access(temp_path.c_str(), F_OK));
        }
        // A subsequent full validation/publication proves kernel locks were released.
        irr_operation_compact_summary_t summary{}; std::string error;
        TEST_ASSERT_EQUAL_INT(ControlOwner::Published, compact(summary, error));
    }
}
int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_no_gain_publishes_fresh_inode_without_live_owner_side_effects);
    RUN_TEST(test_v3_multistart_publication_and_cold_owner_reopen);
    RUN_TEST(test_active_v4_policy_is_refused_even_when_superseded);
    RUN_TEST(test_stale_temp_refuses_without_deleting_or_truncating_it);
    RUN_TEST(test_prepublication_fault_matrix_preserves_source_and_summary);
    RUN_TEST(test_postrename_errors_report_uncertainty_without_rollback);
    RUN_TEST(test_cleanup_preserves_foreign_replacement_inode);
    RUN_TEST(test_invalid_profile_identity_and_budget_are_read_only);
    RUN_TEST(test_invalid_configuration_projection_is_read_only);
    RUN_TEST(test_maintenance_does_not_attach_replace_or_invoke_http_source);
    RUN_TEST(test_torn_configuration_is_never_repaired);
    RUN_TEST(test_invalid_policy_with_valid_frame_is_never_published);
    RUN_TEST(test_namespace_and_media_locks_refuse_and_release_partial_acquisition);
    RUN_TEST(test_hardlink_and_snapshot_aliases_are_refused);
    RUN_TEST(test_kill_boundaries_leave_old_or_new_complete_generation);
    return UNITY_END();
}

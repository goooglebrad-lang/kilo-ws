// REQ: WC-T-011, UI-T-003, SIM-T-008 — host WC simulator HTTP server
#include <cstdio>
#include "apps/http_access.h"
#include "apps/scenario_jobs.h"
#include <filesystem>
#include <memory>
#include <netinet/in.h>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <cmath>
#include <filesystem>
#include <string>
#include <algorithm>
#include <chrono>
#include <string_view>
#include <strings.h>

#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "controllers/wc/api/configuration_api.h"
#include "controllers/wc/api/operation_api.h"
#include "controllers/wc/api/control_run_api.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "control_owner.h"
#include "hal/host/socket.h"
#include "hal/host/file_media.h"
#include "shared/net/http.h"
#include "sim/api/sim_api.h"
#include "static_files.h"

#ifndef IRR_WEBUI_DIR
#define IRR_WEBUI_DIR "webui"
#endif
#ifndef IRR_TESTUI_DIR
#define IRR_TESTUI_DIR "testui"
#endif

namespace {

/* Set by the SIGINT/SIGTERM handler so the serve loop can save persistence and
 * exit cleanly. */
volatile sig_atomic_t g_stop = 0;

void handle_stop(int)
{
    g_stop = 1;
}

bool owner_snapshot(void *ctx, irr_config_snapshot_t *out, uint64_t *effective)
{
    auto &owner = *static_cast<irr::wc::CcuRuntime *>(ctx);
    *effective = owner.effectiveConfigurationRevision();
    return owner.configurationSnapshot(*out);
}

irr_config_status_t owner_upsert(void *ctx, const irr_config_zone_t *zone,
                               uint64_t expected, uint64_t *id, uint64_t *revision)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->upsertZoneConfiguration(
        *zone, expected, *id, *revision, irr_sim_api_now_us());
}

irr_config_status_t owner_delete(void *ctx, uint64_t id, uint64_t expected,
                               uint64_t *revision)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->deleteZoneConfiguration(
        id, expected, *revision, irr_sim_api_now_us());
}

bool operation_ready(void *ctx)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->operationStoreReady();
}

irr_operation_store_status_t operation_start(void *ctx, uint64_t zone,
    uint64_t revision, const irr_operation_key_t *key, irr_operation_view_t *out,
    bool *duplicate)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->startClientOperation(
        zone, revision, *key, irr_sim_api_now_us(), *out, *duplicate);
}

bool operation_get(void *ctx, irr_operation_id_t id, irr_operation_view_t *out)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->operationView(id, *out);
}

bool operation_stop(void *ctx, irr_operation_id_t id)
{
    using Result = irr::wc::CcuRuntime::StopOperationResult;
    switch (static_cast<irr::wc::CcuRuntime *>(ctx)->stopOperation(id, irr_sim_api_now_us())) {
    case Result::ActiveStopAccepted:
    case Result::QueuedCancelled:
        return true;
    case Result::Rejected:
        return false;
    }
    return false;
}

bool operation_budget(void *ctx, irr_budget_t *out,
                      irr_operation_budget_profile_t *profile, bool *ready)
{
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
    *ready = runtime.budgetReady();
    return runtime.budgetSnapshot(*out) && runtime.budgetProfile(*profile);
}

bool operation_abort(void *ctx, irr_wc_operation_abort_result_t *out)
{
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
    runtime.abortAll(irr_sim_api_now_us());
    out->dispatched = true;
    out->control_suspended = runtime.controlSuspended();
    out->recovery_required = runtime.recoveryRequired();
    out->recovery_commands_pending = runtime.recoveryCommandsPending();
    const auto &store = runtime.operationStore();
    // The committed projection, not the RAM suspension latch, proves revocation.
    out->durable_result = store.ready && store.run_state.revoked
        ? IRR_OPERATION_STORE_OK
        : (store.status != IRR_OPERATION_STORE_OK ? store.status : IRR_OPERATION_STORE_ERR_STORAGE);
    return true;
}

bool operation_identity(void *ctx, irr_operation_store_identity_t *out)
{
    const auto &store = static_cast<irr::wc::CcuRuntime *>(ctx)->operationStore();
    if (!store.ready || !store.identity_required || !store.identity_seen ||
        !irr_operation_store_identity_valid(&store.expected_identity)) return false;
    *out = store.expected_identity;
    return true;
}

bool control_state(void *ctx, irr_operation_store_run_state_t *out)
{
    return irr_operation_store_run_state(&static_cast<irr::wc::CcuRuntime *>(ctx)->operationStore(), out);
}

irr_wc_clean_result_t control_result(irr::wc::CcuRuntime::CleanRunResult result)
{
    using Result = irr::wc::CcuRuntime::CleanRunResult;
    switch (result) {
    case Result::Ok: return IRR_WC_CLEAN_OK;
    case Result::Busy: return IRR_WC_CLEAN_BUSY;
    case Result::NotOwned: return IRR_WC_CLEAN_NOT_OWNED;
    case Result::Revoked: return IRR_WC_CLEAN_REVOKED;
    case Result::Storage: return IRR_WC_CLEAN_STORAGE;
    case Result::Configuration: return IRR_WC_CLEAN_CONFIGURATION;
    case Result::Qualification: return IRR_WC_CLEAN_QUALIFICATION;
    case Result::Clock: return IRR_WC_CLEAN_CLOCK;
    case Result::Budget: return IRR_WC_CLEAN_BUDGET;
    case Result::Recovery: return IRR_WC_CLEAN_RECOVERY;
    case Result::Hazard: return IRR_WC_CLEAN_HAZARD;
    case Result::MissingSession: return IRR_WC_CLEAN_MISSING_SESSION;
    case Result::StaleSession: return IRR_WC_CLEAN_STALE_SESSION;
    case Result::Quiescence: return IRR_WC_CLEAN_QUIESCENCE;
    case Result::DesiredDisabled: return IRR_WC_CLEAN_DESIRED_DISABLED;
    case Result::Readiness: return IRR_WC_CLEAN_READINESS;
    }
    return IRR_WC_CLEAN_UNSUPPORTED;
}

irr_wc_clean_result_t control_close(void *ctx, uint64_t expected, bool desired)
{
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
    if (!runtime.configurationReady()) return IRR_WC_CLEAN_CONFIGURATION;
    if (expected != runtime.effectiveConfigurationRevision()) return IRR_WC_CLEAN_STALE_REVISION;
    return control_result(runtime.closeCleanRun(desired, irr_sim_api_now_us()));
}

irr_wc_clean_result_t control_open(void *ctx, uint64_t expected, bool explicit_enable)
{
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
    if (!runtime.configurationReady()) return IRR_WC_CLEAN_CONFIGURATION;
    if (expected != runtime.effectiveConfigurationRevision()) return IRR_WC_CLEAN_STALE_REVISION;
    return control_result(runtime.openCleanRun(explicit_enable, irr_sim_api_now_us()));
}

bool fresh_model_generation(uint64_t &generation)
{
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        uint64_t candidate = 0;
        if (getrandom(&candidate, sizeof(candidate), GRND_NONBLOCK) == (ssize_t)sizeof(candidate) && candidate != 0u) {
            generation = candidate;
            return true;
        }
    }
    return false;
}

bool parse_port(const char *text, uint16_t &port)
{
    if (*text == '\0') return false;
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    char *end = nullptr;
    errno = 0;
    unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || *end != '\0' || value > 65535) return false;
    port = static_cast<uint16_t>(value);
    return true;
}

/* Keep the sidecar inode: unlinking it would let new contenders bypass an
 * existing lock. The kernel releases this descriptor's lock even on SIGKILL. */
struct StateLock {
    int fd = -1;
    ~StateLock() { if (fd >= 0) (void)close(fd); }
    bool acquire(const std::string &path)
    {
        fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        struct stat info = {};
        return fd >= 0 && fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
               info.st_nlink == 1 && flock(fd, LOCK_EX | LOCK_NB) == 0;
    }
};

int commit_network_snapshot(void *ctx, const uint8_t *image, uint32_t size)
{
    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_FRAM, const_cast<uint8_t *>(image), size, 1u);
    irr_file_media_t file;
    irr_file_media_init(&file, &media, static_cast<const char *>(ctx));
    return irr_file_media_save(&file);
}

static bool safe_state_namespace(const std::string &snapshot, const char *profile)
{
    namespace fs = std::filesystem;
    const fs::path directory = fs::path(snapshot).parent_path();
    const std::string paths[] = {
        snapshot, snapshot + ".sd", snapshot + ".lock", snapshot + ".sd.lock",
        (directory / "control-config.bin").string(),
        (directory / "control-operations.bin").string(),
        (directory / "control-clock.bin").string(),
        (directory / ".control.lock").string(),
        (directory / ".control-operations.compact.tmp").string(),
        profile == nullptr ? "" : profile
    };
    constexpr size_t count = sizeof(paths) / sizeof(paths[0]);
    fs::path canonical[count];
    struct stat identity[count] = {};
    bool exists[count] = {};
    for (size_t i = 0; i < count; ++i) {
        if (paths[i].empty()) continue;
        std::error_code error;
        canonical[i] = fs::weakly_canonical(paths[i], error);
        if (error) return false;
        if (stat(paths[i].c_str(), &identity[i]) == 0) exists[i] = true;
        else if (errno != ENOENT) return false;
        for (size_t j = 0; j < i; ++j) {
            if (paths[j].empty()) continue;
            if (canonical[i] == canonical[j] ||
                (exists[i] && exists[j] && identity[i].st_dev == identity[j].st_dev &&
                 identity[i].st_ino == identity[j].st_ino)) return false;
        }
    }
    return true;
}

/* Host-only convenience: serve the static Web UI pages on the same ports so the
 * browser gets a real page at `/` instead of the JSON API 404. When a minified
 * dist tree is selected (IRR_WEBUI_DIR / IRR_TESTUI_DIR point at it), a
 * `<file>.gz` sibling is served with Content-Encoding: gzip when the client
 * allows it. */
void handle_static_webui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(IRR_WEBUI_DIR, req, resp);
}

void handle_static_testui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(IRR_TESTUI_DIR, req, resp);
}

using ServiceClock = std::chrono::steady_clock;
constexpr size_t kClientSlots = 8;
constexpr size_t kRequestBytes = IRR_HTTP_MAX_HEADER_LINE + IRR_HTTP_MAX_HEADER_BYTES +
                                 2 + IRR_HTTP_MAX_BODY;
constexpr size_t kResponseBytes = 2 * 1024 * 1024;
constexpr size_t kIoBytes = 16384;
constexpr auto kTickPeriod = std::chrono::milliseconds(10);
constexpr unsigned kMaxCatchupTicks = 4;

/* One owner thread owns descriptors, parsing, callbacks and ticks. Deadlines are
 * absolute (not refreshed by trickled bytes), and each ready fd gets one I/O. */
struct HttpClient {
    int fd = -1;
    bool wc = false;
    bool responding = false;
    bool overflow = false;
    size_t received = 0, scanned = 0, line_start = 0, header_end = 0;
    size_t header_count = 0, body_length = 0;
    bool have_length = false;
    size_t read_offset = 0, written = 0, sent = 0;
    ServiceClock::time_point deadline{};
    uint8_t request[kRequestBytes];
    uint8_t response[kResponseBytes];

    void close()
    {
        if (fd >= 0) (void)::close(fd);
        fd = -1;
    }

    void start(int descriptor, bool is_wc)
    {
        fd = descriptor;
        wc = is_wc;
        responding = overflow = have_length = false;
        received = scanned = line_start = header_end = header_count = body_length = 0;
        read_offset = written = sent = 0;
        deadline = ServiceClock::now() + std::chrono::seconds(2);
    }

    static int read(void *ctx, uint8_t *buf, size_t cap, size_t *got)
    {
        auto &client = *static_cast<HttpClient *>(ctx);
        *got = std::min(cap, client.received - client.read_offset);
        memcpy(buf, client.request + client.read_offset, *got);
        client.read_offset += *got;
        return 0;
    }

    static int write(void *ctx, const uint8_t *buf, size_t len)
    {
        auto &client = *static_cast<HttpClient *>(ctx);
        if (client.overflow || len > sizeof(client.response) - client.written) {
            client.overflow = true;
            return -1;
        }
        memcpy(client.response + client.written, buf, len);
        client.written += len;
        return 0;
    }

    void reject(int status)
    {
        written = sent = 0;
        overflow = false;
        irr_http_stream_t stream{this, read, write};
        irr_http_response_t response{};
        response.stream = &stream;
        const char *reason = irr_http_reason(status);
        irr_http_respond(&response, status, "text/plain",
                         reinterpret_cast<const uint8_t *>(reason), strlen(reason));
        responding = true;
        deadline = ServiceClock::now() + std::chrono::seconds(5);
    }

    /* Only frame here; the existing parser remains responsible for request
     * semantics and dispatch. Match its length syntax and reject ambiguous
     * framing before waiting for a body or invoking an authority callback. */
    bool complete()
    {
        while (header_end == 0 && scanned < received) {
            const size_t end = scanned++;
            if (request[end] != '\n') {
                if (scanned - line_start >= IRR_HTTP_MAX_HEADER_LINE - 1) reject(431);
                if (responding) return false;
                continue;
            }
            if (end == line_start || request[end - 1] != '\r') {
                reject(400);
                return false;
            }
            std::string_view line(reinterpret_cast<const char *>(request + line_start),
                                  end - line_start - 1);
            const bool first = line_start == 0;
            line_start = scanned;
            if (first) continue;
            if (line.empty()) {
                header_end = scanned;
                break;
            }
            if (++header_count > IRR_HTTP_MAX_HEADERS ||
                scanned > IRR_HTTP_MAX_HEADER_LINE + IRR_HTTP_MAX_HEADER_BYTES) {
                reject(431);
                return false;
            }
            const size_t colon = line.find(':');
            if (colon == std::string_view::npos) { reject(400); return false; }
            auto name = line.substr(0, colon);
            auto value = line.substr(colon + 1);
            while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
            while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
            if (name.size() == 17 && strncasecmp(name.data(), "Transfer-Encoding", 17) == 0) {
                reject(400);
                return false;
            }
            if (name.size() != 14 || strncasecmp(name.data(), "Content-Length", 14) != 0) continue;
            if (have_length || value.empty()) { reject(400); return false; }
            have_length = true;
            for (char c : value) {
                if (c < '0' || c > '9' || body_length > (SIZE_MAX - size_t(c - '0')) / 10) {
                    reject(400);
                    return false;
                }
                body_length = body_length * 10 + size_t(c - '0');
            }
            if (body_length > IRR_HTTP_MAX_BODY) { reject(413); return false; }
        }
        return header_end != 0 && received - header_end >= body_length;
    }
};

bool nonblocking(int fd)
{
    if (fd < 0 || fd >= FD_SETSIZE) return false;
    const int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

} /* namespace */

int main(int argc, char **argv)
{
    uint16_t wc_port = 8080;
    uint16_t sim_port = 8081;
    const char *bind_addr = "127.0.0.1";
    irr::host::HttpAccess access;
    bool allow_lan = false;
    bool scenario_jobs_enabled = false;
    const char *fixture = nullptr;
    const char *persist = nullptr;
    const char *state_dir = nullptr;
    const char *control_profile = nullptr;
    bool provision_control = false;
    bool enable_control = false;
    bool ephemeral = false;
    bool compact_control = false;
    bool execution_option = false;
    double speed = 1.0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fixture") == 0 || strcmp(argv[i], "--wc-port") == 0 ||
            strcmp(argv[i], "--sim-port") == 0 || strcmp(argv[i], "--bind") == 0 ||
            strcmp(argv[i], "--speed") == 0 || strcmp(argv[i], "--allow-lan") == 0 ||
            strcmp(argv[i], "--trusted-host") == 0 || strcmp(argv[i], "--scenario-jobs") == 0) execution_option = true;
        if (strcmp(argv[i], "--fixture") == 0 && i + 1 < argc) {
            fixture = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--wc-port") == 0 && i + 1 < argc) {
            if (!parse_port(argv[i + 1], wc_port)) {
                fprintf(stderr, "sim_wc_server: invalid --wc-port\n");
                return 1;
            }
            i++;
        } else if (strcmp(argv[i], "--sim-port") == 0 && i + 1 < argc) {
            if (!parse_port(argv[i + 1], sim_port)) {
                fprintf(stderr, "sim_wc_server: invalid --sim-port\n");
                return 1;
            }
            i++;
        } else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) {
            bind_addr = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--allow-lan") == 0) {
            allow_lan = true;
        } else if (strcmp(argv[i], "--scenario-jobs") == 0) {
            scenario_jobs_enabled = true;
        } else if (strcmp(argv[i], "--trusted-host") == 0 && i + 1 < argc) {
            if (!access.addHost(argv[++i])) {
                fprintf(stderr, "sim_wc_server: invalid --trusted-host (at most eight DNS names or IPv4 addresses, no ports)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc) {
            char *end = nullptr;
            errno = 0;
            speed = strtod(argv[i + 1], &end);
            if (errno != 0 || end == argv[i + 1] || *end != '\0' ||
                !std::isfinite(speed) || speed <= 0.0 || speed > 1000.0) {
                fprintf(stderr, "sim_wc_server: invalid --speed (expected 0 < speed <= 1000)\n");
                return 1;
            }
            i++;
        } else if (strcmp(argv[i], "--persist") == 0 && i + 1 < argc) {
            if (persist != nullptr) return 1;
            persist = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--state-dir") == 0 && i + 1 < argc) {
            if (state_dir != nullptr) return 1;
            state_dir = argv[++i];
        } else if (strcmp(argv[i], "--ephemeral") == 0) {
            if (ephemeral) return 1;
            ephemeral = true;
        } else if (strcmp(argv[i], "--control-profile") == 0 && i + 1 < argc) {
            if (control_profile != nullptr) return 1;
            control_profile = argv[++i];
        } else if (strcmp(argv[i], "--provision-control") == 0) {
            if (provision_control) return 1;
            provision_control = true;
        } else if (strcmp(argv[i], "--enable-control") == 0) {
            if (enable_control) return 1;
            enable_control = true;
        } else if (strcmp(argv[i], "--compact-control") == 0) {
            if (compact_control) return 1;
            compact_control = true;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: sim_wc_server [--ephemeral | --persist FILE | --state-dir DIR]\n"
                   "  Default: .run/wc_state.json relative to the working directory (as in start.sh).\n"
                   "  --state-dir DIR uses DIR/wc_state.json; creates the directory if needed.\n"
                   "  --persist FILE preserves the existing snapshot format; parent must exist.\n"
                   "  --ephemeral uses RAM only and creates no persistence artifacts.\n"
                   "  Other options: --wc-port 0..65535 --sim-port 0..65535 --bind ADDRESS\n"
                    "                 --speed NUMBER (0 < NUMBER <= 1000) --fixture FILE\n"
                    "                 --allow-lan --trusted-host NAME (up to eight distinct names)\n"
                    "                 --scenario-jobs (opt in to isolated registered fixture execution)\n"
                    "  Non-loopback --bind requires --allow-lan. Wildcard bind also requires trusted hosts.\n"
                    "  Trusted hosts/origin checks are not authentication; do not expose to the Internet.\n"
                    "  --control-profile FILE attaches explicitly commissioned host-model control.\n"
                    "  --provision-control explicitly provisions new control media once; never automatic.\n"
                     "  --enable-control requests qualified first-run enable; never resumes old work.\n"
                     "  --compact-control validates and publishes an offline compact journal, then exits.\n"
                     "    Requires an existing persistent namespace and profile; cannot run/provision/enable.\n"
                    "  Without a control profile, watering is inhibited. Profiles require persistent mode.\n"
                   "  Snapshots do not guarantee per-response crash durability.\n");
            return 0;
        } else {
            fprintf(stderr, "sim_wc_server: unknown argument: %s\n", argv[i]);
            return 1;
        }
    }

    if (!access.configure(bind_addr, allow_lan)) {
        fprintf(stderr, "sim_wc_server: invalid access policy: use numeric IPv4; non-loopback requires --allow-lan; wildcard requires --trusted-host\n");
        return 1;
    }
    if ((ephemeral && (persist != nullptr || state_dir != nullptr)) ||
        (persist != nullptr && state_dir != nullptr) ||
        (persist != nullptr && *persist == '\0') ||
        (state_dir != nullptr && *state_dir == '\0')) {
        fprintf(stderr, "sim_wc_server: invalid storage mode or empty path\n");
        return 1;
    }
    if ((control_profile != nullptr && (*control_profile == '\0' || ephemeral)) ||
        ((provision_control || enable_control) && control_profile == nullptr)) {
        fprintf(stderr, "sim_wc_server: control profile requires persistent mode; control flags require a profile\n");
        return 1;
    }
    if (compact_control && (control_profile == nullptr || ephemeral || provision_control ||
                            enable_control || execution_option)) {
        fprintf(stderr, "sim_wc_server: offline compaction requires only persistent storage and a control profile\n");
        return 1;
    }
    std::string state_path;
    StateLock state_lock;
    StateLock sd_lock;
    if (!ephemeral) {
        std::error_code ec;
        std::filesystem::path path;
        if (persist != nullptr) {
            path = persist;
        } else {
            path = state_dir != nullptr ? state_dir : ".run";
            if (compact_control) {
                if (!std::filesystem::is_directory(path, ec)) {
                    fprintf(stderr, "sim_wc_server: offline compaction requires an existing state directory\n");
                    return 1;
                }
            } else {
                std::filesystem::create_directories(path, ec);
            }
            if (ec) {
                fprintf(stderr, "sim_wc_server: cannot create state directory: %s\n", ec.message().c_str());
                return 1;
            }
            path /= "wc_state.json";
        }
        path = std::filesystem::weakly_canonical(path, ec);
        if (ec || !std::filesystem::is_directory(path.parent_path(), ec)) {
            fprintf(stderr, "sim_wc_server: persist load failed: invalid parent directory\n");
            return 1;
        }
        state_path = path.string();
        /* Bound the legacy snapshot API's fixed-size companion/temp paths. */
        if (state_path.size() > 480) {
            fprintf(stderr, "sim_wc_server: persistence path too long\n");
            return 1;
        }
        struct stat info = {};
        if (stat(state_path.c_str(), &info) == 0 &&
            (!S_ISREG(info.st_mode) || info.st_nlink != 1)) {
            fprintf(stderr, "sim_wc_server: persist load failed: state must be a regular, non-hardlinked file\n");
            return 1;
        }
        if (!safe_state_namespace(state_path, control_profile)) {
            fprintf(stderr, "sim_wc_server: persist load failed: unsafe storage namespace (snapshot, profile or control media alias)\n");
            return 1;
        }
        if (!state_lock.acquire(state_path + ".lock") ||
            !sd_lock.acquire(state_path + ".sd.lock")) {
            fprintf(stderr, "sim_wc_server: persistence lock failed (state in use or invalid lock path): %s\n",
                    state_path.c_str());
            return 1;
        }
        persist = state_path.c_str();
        if (!compact_control) printf("Persistent compatibility snapshots: %s\n"
               "Snapshots occur periodically and on clean shutdown; no per-response crash durability guarantee except network configuration commits.\n",
               persist);
    } else {
        printf("Ephemeral mode: RAM only; no persistence artifacts.\n");
    }

    if (compact_control) {
        irr_operation_compact_summary_t summary{};
        std::string error;
        using Publication = irr::host::ControlOwner::CompactPublication;
        Publication result = irr::host::ControlOwner::compactOffline(
            state_path.c_str(), control_profile, summary, error);
        if (result == Publication::NotPublished) {
            fprintf(stderr, "sim_wc_server: offline compaction refused: %s\n", error.c_str());
            return 1;
        }
        if (result == Publication::PublishedDurabilityUncertain) {
            fprintf(stderr, "sim_wc_server: compact journal publication durability uncertain: %s\n", error.c_str());
            return 2;
        }
        printf("Control journal compacted: records %u -> %u; reclaimed %u bytes. "
               "No runtime or authority was enabled.\n",
               summary.source_records, summary.destination_records, summary.reclaimed_bytes);
        return 0;
    }

    if (fixture != nullptr) {
        irr_sim_api_set_fixture_path(fixture);
    }
    irr_sim_api_init();
    irr_sim_api_set_speed(speed);
    irr_wc_api_init();
    if (persist != nullptr) {
        int prc = irr_wc_api_persist_load(persist);
        if (prc < 0) {
            fprintf(stderr, "sim_wc_server: persist load failed: %s\n", persist);
            /* Never overwrite unreadable existing state with seeded defaults. */
            return 1;
        } else if (prc == 0) {
            printf("WC snapshot restored from %s\n", persist);
        } else {
            printf("No existing WC snapshot at %s; starting with defaults (no state file written at startup).\n", persist);
        }
    }
    /* The canonical namespace and both sidecar locks remain held for the callback. */
    irr_wc_api_set_network_persistence(persist != nullptr ? commit_network_snapshot : nullptr,
                                       persist != nullptr ? state_path.data() : nullptr, ephemeral);
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance());
    irr::host::ControlOwner control(runtime);
    if (control_profile != nullptr) {
        std::string error;
        const std::string directory = std::filesystem::path(state_path).parent_path().string();
        if (!control.open(directory.c_str(), control_profile, provision_control, error)) {
            fprintf(stderr, "sim_wc_server: control owner startup failed: %s\n", error.c_str());
            return 1;
        }
    } else {
        irr_wc_configuration_source_t source = {};
        source.ctx = &runtime;
        source.snapshot = owner_snapshot;
        source.upsert = owner_upsert;
        source.remove = owner_delete;
        source.validate = [](void *ctx, const irr_config_zone_t *zone, uint64_t expected,
                             irr_config_validation_t *out) {
            if (!zone || !out) return IRR_CONFIG_INVALID;
            return static_cast<irr::wc::CcuRuntime *>(ctx)->validateZoneConfiguration(*zone, expected, *out);
        };
        source.explain = [](void *ctx, uint64_t id, uint64_t expected,
                            irr_ccu_config_explanation_t *out) {
            if (!out) return IRR_CONFIG_INVALID;
            return static_cast<irr::wc::CcuRuntime *>(ctx)->explainZoneConfiguration(id, expected, irr_sim_api_now_us(), *out);
        };
        source.preview = [](void *ctx, uint64_t zone_id, uint64_t expected,
                            irr_ccu_policy_preview_t *out) {
            if (!out) return IRR_CONFIG_INVALID;
            return static_cast<irr::wc::CcuRuntime *>(ctx)->previewZoneConfiguration(
                zone_id, expected, irr_sim_api_now_us(), *out);
        };
        source.import_validate = [](void *ctx, const irr_config_zone_t *zones,
                                    uint32_t count, uint64_t expected,
                                    irr_config_import_validation_t *out) {
            if (!out) return IRR_CONFIG_INVALID;
            return static_cast<irr::wc::CcuRuntime *>(ctx)->validateImportedConfiguration(
                zones, count, expected, *out);
        };
        source.import_commit = [](void *ctx, const irr_config_zone_t *zones,
                                  uint32_t count, uint64_t expected,
                                  uint64_t *out_revision) {
            if (!out_revision) return IRR_CONFIG_INVALID;
            return static_cast<irr::wc::CcuRuntime *>(ctx)->importZoneConfigurationAtomic(
                zones, count, expected, *out_revision, irr_sim_api_now_us());
        };
        if (!irr_wc_configuration_set_source(&source)) return 1;
        printf("Control owner is uncommissioned: watering inhibited; no topology-derived plan or implicit arming.\n");
    }
    bool model_sessions = false;
    irr_time_us session_quiet = 0, session_age = 0;
    if (control.modelSessionObservation(session_quiet, session_age)) {
        uint64_t generation = 0;
        if (!fresh_model_generation(generation) ||
            !irr_sim_api_configure_model_sessions(true, generation, session_quiet, session_age)) {
            fprintf(stderr, "sim_wc_server: explicit synthetic model-session setup failed\n");
            return 1;
        }
        model_sessions = true;
        printf("Synthetic HOST-MODEL session observation enabled; no wire or physical qualification implied.\n");
    }
    irr_operation_store_run_state_t initial_run{};
    bool auto_clean_pending = model_sessions &&
        irr_operation_store_run_state(&runtime.operationStore(), &initial_run) &&
        initial_run.closed && !initial_run.revoked && initial_run.close.desired_enable_on_restart;
    if (!irr_sim_api_attach_runtime(&runtime)) {
        fprintf(stderr, "sim_wc_server: control owner does not match the simulated network\n");
        return 1;
    }
    if (enable_control) {
        std::string error;
        if (!control.enableFirstRun(error)) {
            fprintf(stderr, "sim_wc_server: control enable refused: %s\n", error.c_str());
            return 1;
        }
    }
    irr_wc_operation_source_t operations = {};
    operations.ctx = &runtime;
    operations.durable = control_profile != nullptr;
    operations.ready = operation_ready;
    operations.start = operation_start;
    operations.get = operation_get;
    operations.get_status = [](void *ctx, irr_operation_id_t id, irr_operation_view_t *out) {
        if (!out) return IRR_OPERATION_STORE_ERR_ARGUMENT;
        return static_cast<irr::wc::CcuRuntime *>(ctx)->lookupOperation(id, *out);
    };
    operations.stop = operation_stop;
    operations.budget = operation_budget;
    operations.abort = operation_abort;
    operations.identity = operation_identity;
    operations.history = [](void *ctx, uint16_t offset, const uint8_t *generation,
                            irr_operation_page_t *out) {
        if (!out) return IRR_OPERATION_STORE_ERR_ARGUMENT;
        return static_cast<irr::wc::CcuRuntime *>(ctx)->operationHistory(offset, generation, *out);
    };
    operations.queue = [](void *ctx, irr_ccu_queue_snapshot_t *out) {
        return out && static_cast<irr::wc::CcuRuntime *>(ctx)->queueSnapshot(irr_sim_api_now_us(), *out);
    };
    operations.cancel_queued = [](void *ctx, const uint8_t authority[16], uint64_t id) {
        return static_cast<irr::wc::CcuRuntime *>(ctx)->cancelQueuedOperation(authority, id, irr_sim_api_now_us());
    };
    if (!irr_wc_operation_set_source(&operations)) return 1;
    irr_wc_control_run_source_t control_runs = {};
    control_runs.ctx = &runtime;
    control_runs.durable = control_profile != nullptr;
    control_runs.state = control_state;
    control_runs.close = control_close;
    control_runs.open = control_open;
    static irr::host::ControlOwner *recovery_owner = &control;
    control_runs.recover = [](void *ctx, uint64_t revision, uint64_t token, uint64_t highwater) {
        const auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
        if (revision != runtime.effectiveConfigurationRevision()) return IRR_WC_CLEAN_STALE_REVISION;
        return control_result(recovery_owner->recoverIdleRun(revision, token, highwater,
            irr_sim_api_now_us()));
    };
    control_runs.readiness = [](void *ctx, uint64_t zone_id, irr_ccu_readiness_t *out) {
        return static_cast<irr::wc::CcuRuntime *>(ctx)->readinessSnapshot(
            irr_sim_api_now_us(), zone_id, *out);
    };
    if (!irr_wc_control_run_set_source(&control_runs)) return 1;

    irr_wc_world_source_t src = {};
    src.read = irr_sim_api_world_read;
    src.set_pump = irr_sim_api_world_set_pump;
    src.set_valve = irr_sim_api_world_set_valve;
    src.read_topology = irr_sim_api_world_read_topology;
    src.read_watering_status = irr_sim_api_world_read_watering_status;
    src.set_power = irr_sim_api_world_set_power;
    src.poweroff = irr_sim_api_world_poweroff;
    src.set_pump_select = irr_sim_api_world_set_pump_select;
    src.reset_stats = irr_sim_api_world_reset_stats;
    src.watering_cmd = irr_sim_api_world_watering_cmd;
    src.zone_cmd = irr_sim_api_world_zone_cmd;
    src.read_sensor_history = irr_sim_api_world_read_sensor_history;
    /* Durable informational fault acknowledgements delegate to the same
     * runtime/operation store used by the host ControlOwner. */
    src.fault_ack = [](uint8_t source, uint32_t serial, const char *code,
                       size_t len) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->acknowledgeFault(source, serial, code, len, irr_sim_api_now_us());
    };
    src.fault_ack_list = [](irr_operation_fault_ack_t *out, size_t cap,
                            size_t *out_count) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->listFaultAcks(out, cap, out_count);
    };
    src.fault_ack_prune = [](const irr_operation_fault_key_t *retain, size_t count) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->pruneFaultAcks(retain, count);
    };
    src.fault_events = [](const irr_operation_fault_key_t *observed, size_t count) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->emitFaultEvents(observed, count);
    };
    src.fault_event_list = [](bool have_cursor, uint64_t cursor, size_t limit,
                              irr_operation_store_event_t *out, size_t cap,
                              size_t *out_count, uint64_t *out_next_cursor,
                              size_t *out_retained, bool *out_truncated) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->listFaultEvents(have_cursor, cursor, limit, out, cap, out_count,
                              out_next_cursor, out_retained, out_truncated);
    };
    /* WUI-13 operator-entered soil calibration delegates to the same durable
     * runtime/operation store. The runtime validates numbers only; this host
     * bridge qualifies the exact own-VC sensor serial before any append. */
    src.soil_calibration_capture = [](uint32_t sensor_serial, uint16_t dry,
                                      uint16_t wet, uint16_t gain,
                                      int32_t offset,
                                      irr_operation_calibration_t *out,
                                      bool *unchanged) {
        irr_operation_calibration_t record{};
        bool was_unchanged = false;
        const auto status =
            static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
                ->captureSoilCalibration(sensor_serial, dry, wet, gain, offset,
                                         irr_sim_api_now_us(), record,
                                         was_unchanged);
        if (out != nullptr) *out = record;
        if (unchanged != nullptr) *unchanged = was_unchanged;
        return status;
    };
    src.soil_calibration_list = [](irr_operation_calibration_t *out, size_t cap,
                                   size_t *out_count) {
        return static_cast<irr::wc::CcuRuntime *>(irr_ccu_runtime_instance())
            ->listSoilCalibrations(out, cap, out_count);
    };
    /* The simulator models the soil sensor on a VC, so only that exact nonzero
     * serial may be captured. No calibration values come from here. */
    src.soil_sensor_known = [](void *ctx, uint32_t serial) {
        (void)ctx;
        return serial != 0u &&
            serial == irr_sim_api_world_soil_sensor_serial();
    };
    irr_wc_api_set_world_source(&src);

    irr_wc_clock_source_t clock_source = {};
    clock_source.ctx = &runtime;
    clock_source.snapshot = [](void *ctx, irr_clock_snapshot_t *out) {
        return static_cast<irr::wc::CcuRuntime *>(ctx)->clockSnapshot(
            irr_sim_api_now_us(), *out);
    };
    if (!irr_wc_api_set_clock_source(&clock_source)) return 1;

    int wc_lfd = irr_socket_listen_addr(wc_port, bind_addr);
    int sim_lfd = irr_socket_listen_addr(sim_port, bind_addr);
    if (!nonblocking(wc_lfd) || !nonblocking(sim_lfd)) {
        fprintf(stderr, "sim_wc_server: listen failed (bind %s)\n", bind_addr);
        irr_socket_close(wc_lfd);
        irr_socket_close(sim_lfd);
        return 1;
    }
    const auto bound_port = [](int fd, uint16_t &port) {
        sockaddr_in address{}; socklen_t length = sizeof(address);
        if (getsockname(fd, reinterpret_cast<sockaddr *>(&address), &length) != 0 ||
            address.sin_family != AF_INET) return false;
        port = ntohs(address.sin_port);
        return port != 0;
    };
    if (!bound_port(wc_lfd, wc_port) || !bound_port(sim_lfd, sim_port)) {
        irr_socket_close(wc_lfd); irr_socket_close(sim_lfd); return 1;
    }
    irr::host::HttpAccess::Context wc_access{&access, wc_port}, sim_access{&access, sim_port};
    std::unique_ptr<irr::host::ScenarioJobs> scenarios;
    if (scenario_jobs_enabled) {
        std::error_code runner_error;
        const auto executable = std::filesystem::canonical("/proc/self/exe", runner_error);
        const auto runner = runner_error ? std::filesystem::path{} : executable.parent_path() / "irrigation-sim";
        scenarios = std::make_unique<irr::host::ScenarioJobs>(runner.string(), IRR_SCENARIO_DIR, IRR_SCENARIO_CONFIG_DIR,
            [](void *ctx) {
                const auto &owner = *static_cast<irr::wc::CcuRuntime *>(ctx);
                irr_ccu_readiness_t s{};
                if (!owner.readinessSnapshot(irr_sim_api_now_us(), 0, s)) return false;
                const auto &store = owner.operationStore();
                const bool configured = store.journal.media || irr_operation_store_identity_valid(&store.expected_identity);
                const bool recovery = configured && s.recovery_required;
                // Closed/disarmed owners are intentionally inhibited. That is not
                // active work or recovery, and this job never touches their world.
                return !s.run_owned && !s.busy && !s.recovery_commands_pending && !recovery;
            }, &runtime, irr::host::ScenarioJobs::Limits{});
        const auto scenario_source = scenarios->source();
        if (!irr_sim_api_set_scenario_source(&scenario_source)) return 1;
    }
    printf("WC UI + API listening on http://%s:%u\n", bind_addr, (unsigned)wc_port);
    printf("Simulator UI + API listening on http://%s:%u\n", bind_addr,
           (unsigned)sim_port);
    if (strcmp(bind_addr, "0.0.0.0") == 0) {
        printf("(bound to all interfaces; use this host's LAN IP from another device)\n");
    }
    fflush(stdout);

    size_t wc_count = 0;
    const irr_http_route_t *wc_routes = irr_wc_api_routes(&wc_count);
    size_t sim_count = 0;
    const irr_http_route_t *sim_routes = irr_sim_api_routes(&sim_count);

    static HttpClient clients[kClientSlots];

    signal(SIGINT, handle_stop);
    signal(SIGTERM, handle_stop);

    /* Periodic compatibility snapshot only: this does NOT provide per-response
     * crash durability. Production commits must use owner-attached durable media. */
    time_t last_save = time(nullptr);
    auto next_tick = ServiceClock::now() + kTickPeriod;

    for (;;) {
        fd_set rfds, wfds;
        FD_ZERO(&rfds);
        FD_ZERO(&wfds);
        FD_SET(wc_lfd, &rfds);
        FD_SET(sim_lfd, &rfds);
        int maxfd = std::max(wc_lfd, sim_lfd);
        const auto now = ServiceClock::now();
        for (auto &client : clients) {
            if (client.fd < 0) continue;
            if (now >= client.deadline) { client.close(); continue; }
            FD_SET(client.fd, client.responding ? &wfds : &rfds);
            maxfd = std::max(maxfd, client.fd);
        }

        /* HTTP readiness never earns a virtual tick. Retain overdue deadlines
         * across bounded catch-up batches; neither skip time nor advance early.
         * The simulator itself applies --speed to each scheduled step. */
        const auto wait = next_tick > now
            ? std::chrono::ceil<std::chrono::microseconds>(next_tick - now).count() : 0;
        struct timeval tv;
        tv.tv_sec = wait / 1000000;
        tv.tv_usec = wait % 1000000;

        int rc = select(maxfd + 1, &rfds, &wfds, nullptr, &tv);
        if (rc < 0) {
            if (g_stop) {
                break;
            }
            continue;
        }

        for (auto &client : clients) {
            if (client.fd < 0) continue;
            if (ServiceClock::now() >= client.deadline) { client.close(); continue; }
            if (client.responding) {
                if (!FD_ISSET(client.fd, &wfds)) continue;
                const ssize_t n = send(client.fd, client.response + client.sent,
                    std::min(kIoBytes, client.written - client.sent), MSG_NOSIGNAL);
                if (n > 0) client.sent += size_t(n);
                else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) client.close();
                if (client.sent == client.written) client.close();
                continue;
            }
            if (!FD_ISSET(client.fd, &rfds)) continue;
            const ssize_t n = recv(client.fd, client.request + client.received,
                std::min(kIoBytes, sizeof(client.request) - client.received), 0);
            if (n <= 0) {
                if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) client.close();
                continue;
            }
            client.received += size_t(n);
            if (client.complete()) {
                irr_http_stream_t stream{&client, HttpClient::read, HttpClient::write};
                irr_http_request_t req;
                (void)irr_http_serve_guarded(&stream, &req,
                    client.wc ? wc_routes : sim_routes, client.wc ? wc_count : sim_count,
                    client.wc ? handle_static_webui : handle_static_testui,
                    irr::host::HttpAccess::guard, client.wc ? &wc_access : &sim_access);
                if (client.overflow) client.reject(500);
                else {
                    client.responding = true;
                    client.deadline = ServiceClock::now() + std::chrono::seconds(5);
                    if (client.written == 0) client.close();
                }
            } else if (!client.responding && client.received == sizeof(client.request)) {
                client.reject(431);
            }
        }
        for (int listener : {wc_lfd, sim_lfd}) {
            if (!FD_ISSET(listener, &rfds)) continue;
            const int cfd = irr_socket_accept(listener);
            if (cfd < 0) continue;
            HttpClient *slot = nullptr;
            for (auto &client : clients) if (client.fd < 0) { slot = &client; break; }
            const int send_bytes = static_cast<int>(kIoBytes);
            if (!nonblocking(cfd) || slot == nullptr ||
                setsockopt(cfd, SOL_SOCKET, SO_SNDBUF, &send_bytes, sizeof(send_bytes)) != 0) {
                /* Capacity rejection must never wait on an untrusted peer. */
                (void)::close(cfd);
                continue;
            }
            slot->start(cfd, listener == wc_lfd);
        }
        if (scenarios) scenarios->tick();
        const auto tick_now = ServiceClock::now();
        for (unsigned ticks = 0; ticks < kMaxCatchupTicks && next_tick <= tick_now && !g_stop; ++ticks) {
            irr_sim_api_tick();
            next_tick += kTickPeriod;
        }
        // Only an eligible CLOSED state observed at startup can auto-open.
        // A new CLOSE in this process remains frozen until an explicit action.
        if (auto_clean_pending) {
            irr_operation_store_run_state_t state{};
            if (!irr_operation_store_run_state(&runtime.operationStore(), &state) ||
                !state.closed || state.revoked || !state.close.desired_enable_on_restart) {
                auto_clean_pending = false;
            } else {
                using Result = irr::wc::CcuRuntime::CleanRunResult;
                const Result result = runtime.openCleanRun(false, irr_sim_api_now_us());
                if (result == Result::Ok) {
                    if (scenarios) scenarios->tick(); // The newly opened owner takes priority.
                    auto_clean_pending = false;
                    printf("Qualified clean checkpoint opened a new control run for future work.\n");
                } else if (result != Result::MissingSession && result != Result::StaleSession &&
                           result != Result::Quiescence && result != Result::Readiness && result != Result::Clock) {
                    auto_clean_pending = false;
                    fprintf(stderr, "sim_wc_server: clean automatic restart remains inhibited (reason %u)\n",
                            (unsigned)control_result(result));
                }
            }
        }

        if (persist != nullptr) {
            time_t now_wall = time(nullptr);
            if (now_wall - last_save >= 5) {
                (void)irr_wc_api_persist_save(persist);
                last_save = now_wall;
            }
        }

        if (g_stop) {
            break;
        }
    }

    for (auto &client : clients) client.close();
    irr_socket_close(wc_lfd);
    irr_socket_close(sim_lfd);
    if (persist != nullptr) {
        if (irr_wc_api_persist_save(persist) == 0) {
            printf("WC snapshot saved to %s\n", persist);
        } else {
            fprintf(stderr, "sim_wc_server: persist save failed: %s\n", persist);
        }
    }
    return 0;
}

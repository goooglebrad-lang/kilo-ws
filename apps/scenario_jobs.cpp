#include "scenario_jobs.h"
#include "shared/comm/json.h"
#include "sim/scenario/scenario.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace irr::host {
namespace {
void key(irr_json_writer_t &w, const char *name) {
    if (w.len && w.buf[w.len - 1] != '{' && w.buf[w.len - 1] != '[') irr_json_w_comma(&w);
    irr_json_w_key(&w, name);
}
void text(irr_json_writer_t &w, const char *name, const std::string &value) {
    key(w, name); irr_json_w_string(&w, value.c_str());
}
void flag(irr_json_writer_t &w, const char *name, bool value) { key(w, name); irr_json_w_bool(&w, value); }
void number(irr_json_writer_t &w, const char *name, int64_t value) { key(w, name); irr_json_w_int(&w, value); }
void error(irr_http_response_t *response, int code, const char *message) {
    char body[256]; irr_json_writer_t w; irr_json_writer_init(&w, body, sizeof(body));
    irr_json_w_obj_begin(&w); text(w, "error", message); irr_json_w_obj_end(&w);
    irr_http_respond_json(response, code, body, w.len);
}
bool body(const irr_http_request_t *req, const char *a, std::string &first,
          const char *b = nullptr, std::string *second = nullptr) {
    if (req->query[0] || !req->body_len || req->body_len >= 512) return false;
    if (memchr(req->body, '\\', req->body_len) || memchr(req->body, 0, req->body_len)) return false;
    irr_json_reader_t r; irr_json_reader_init(&r, reinterpret_cast<const char *>(req->body), req->body_len);
    if (!irr_json_begin_object(&r)) return false;
    bool seen_a = false, seen_b = false; char name[48], value[129];
    while (irr_json_next_key(&r, name, sizeof(name))) {
        if (!irr_json_read_string(&r, value, sizeof(value))) return false;
        if (!strcmp(name, a) && !seen_a) { first = value; seen_a = true; }
        else if (b && !strcmp(name, b) && !seen_b) { *second = value; seen_b = true; }
        else return false;
    }
    return irr_json_end_object(&r) && seen_a && (!b || seen_b);
}
bool write_file(const std::filesystem::path &path, const std::string &bytes) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    size_t offset = 0;
    while (offset < bytes.size()) {
        ssize_t n = write(fd, bytes.data() + offset, bytes.size() - offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(fd); return false; }
        offset += static_cast<size_t>(n);
    }
    return close(fd) == 0;
}
bool limit(int resource, rlim_t value) { const rlimit bounds{value, value}; return setrlimit(resource, &bounds) == 0; }
void signal_group(pid_t group, pid_t child, int signal) {
    if (group > 0 && kill(-group, signal) == 0) return;
    if (child > 0) (void)kill(child, signal);
}
}

ScenarioJobs::ScenarioJobs(std::string runner, std::string scenarios, std::string configs,
    Eligible eligible, void *ctx, Limits limits)
    : runner_(std::move(runner)), eligible_(eligible), ctx_(ctx), limits_(limits)
{
    uint8_t bytes[16];
    const auto count = getrandom(bytes, sizeof(bytes), GRND_NONBLOCK);
    if (count != static_cast<ssize_t>(sizeof(bytes))) { error_ = "job_instance_unavailable"; return; }
    static constexpr char hex[] = "0123456789abcdef";
    for (auto byte : bytes) { instance_ += hex[byte >> 4]; instance_ += hex[byte & 15]; }
    if (!limits_.wall_ms || limits_.wall_ms > 30000 || !limits_.kill_grace_ms || limits_.kill_grace_ms > 1000 ||
        !eligible_ || access(runner_.c_str(), X_OK) != 0) { error_ = "runner_unavailable"; return; }
    (void)catalog_.load(scenarios, configs, error_);
}

ScenarioJobs::~ScenarioJobs()
{
    signal_group(group_, pid_, SIGKILL);
    if (pid_ > 0) { while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {} }
    if (output_fd_ >= 0) close(output_fd_);
    cleanup();
}
void ScenarioJobs::cleanup() {
    if (!directory_.empty()) { std::error_code ec; std::filesystem::remove_all(directory_, ec); directory_.clear(); }
}

bool ScenarioJobs::launch(const ScenarioAsset &asset)
{
    cleanup();
    char pattern[] = "/tmp/irr-scenario-job-XXXXXX";
    char *dir = mkdtemp(pattern);
    if (!dir) return false;
    directory_ = dir;
    std::error_code ec;
    std::filesystem::create_directory(std::filesystem::path(directory_) / "configs", ec);
    const std::string scenario = directory_ + "/scenario.yaml", configs = directory_ + "/configs";
    if (ec || !write_file(scenario, asset.scenario_text) ||
        !write_file(configs + "/" + asset.config_id + ".yaml", asset.config_text)) { cleanup(); return false; }
    int pipes[2];
    if (pipe2(pipes, O_CLOEXEC) != 0) { cleanup(); return false; }
    for (unsigned i = 0; i < 2; ++i) if (pipes[i] < 3) {
        const int duplicate = fcntl(pipes[i], F_DUPFD_CLOEXEC, 3);
        if (duplicate < 0) { close(pipes[0]); close(pipes[1]); cleanup(); return false; }
        close(pipes[i]); pipes[i] = duplicate;
    }
    const int mode = fcntl(pipes[0], F_GETFL, 0);
    if (mode < 0 || fcntl(pipes[0], F_SETFL, mode | O_NONBLOCK) != 0) {
        close(pipes[0]); close(pipes[1]); cleanup(); return false;
    }
    char *argv[] = {const_cast<char *>(runner_.c_str()), const_cast<char *>(scenario.c_str()),
        const_cast<char *>("--config-dir"), const_cast<char *>(configs.c_str()),
        const_cast<char *>("--workdir"), const_cast<char *>(directory_.c_str()), nullptr};
    // Model execution does not need the parent's credentials or loader overrides.
    std::array<std::string, 4> environment{{"LANG=C", "LC_ALL=C", "", ""}};
    size_t variables = 2;
    for (const char *name : {"ASAN_OPTIONS", "UBSAN_OPTIONS"}) {
        const char *value = getenv(name);
        if (value && strlen(value) <= 4096) environment[variables++] = std::string(name) + "=" + value;
    }
    std::array<char *, 5> env{};
    for (size_t i = 0; i < variables; ++i) env[i] = environment[i].data();
    const pid_t parent = getpid();
    rlimit descriptors{};
    if (getrlimit(RLIMIT_NOFILE, &descriptors) != 0 || descriptors.rlim_cur == RLIM_INFINITY ||
        descriptors.rlim_cur > 1048576u) { close(pipes[0]); close(pipes[1]); cleanup(); return false; }
#if defined(__SANITIZE_ADDRESS__)
    memory_limit_ = false; // ASan reserves a much larger virtual shadow range.
#else
    memory_limit_ = true;
#endif
    const pid_t child = fork();
    if (child == 0) {
        const int input = open("/dev/null", O_RDONLY);
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent || setpgid(0, 0) != 0 ||
            input < 0 || dup2(input, STDIN_FILENO) < 0 ||
            dup2(pipes[1], STDOUT_FILENO) < 0 || dup2(pipes[1], STDERR_FILENO) < 0) _exit(125);
        bool closed = false;
#ifdef SYS_close_range
        closed = syscall(SYS_close_range, 3u, ~0u, 0u) == 0;
#endif
        if (!closed) for (rlim_t fd = 3; fd < descriptors.rlim_cur; ++fd) close(static_cast<int>(fd));
        if (!limit(RLIMIT_CPU, 15) || !limit(RLIMIT_FSIZE, 1048576) || !limit(RLIMIT_NOFILE, 32) ||
            !limit(RLIMIT_CORE, 0) || (memory_limit_ && !limit(RLIMIT_AS, 268435456))) _exit(125);
        execve(runner_.c_str(), argv, env.data());
        _exit(126);
    }
    close(pipes[1]);
    if (child < 0) { close(pipes[0]); cleanup(); return false; }
    pid_ = group_ = child; output_fd_ = pipes[0]; exit_seen_ = truncated_ = incomplete_ = verified_ = false;
    exit_code_ = -1; termination_signal_ = 0; output_.clear(); reason_.clear(); state_ = "running"; began_ = Clock::now();
    stop_at_ = reaped_at_ = Clock::time_point{};
    return true;
}

void ScenarioJobs::drain()
{
    size_t budget = 8192;
    char bytes[4096];
    while (output_fd_ >= 0 && budget) {
        ssize_t n = read(output_fd_, bytes, std::min(budget, sizeof(bytes)));
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (n < 0 && errno == EINTR) return;
        if (n <= 0) {
            if (n < 0) incomplete_ = true;
            close(output_fd_); output_fd_ = -1; return;
        }
        budget -= static_cast<size_t>(n);
        const auto keep = std::min(static_cast<size_t>(n), MaxOutput - output_.size());
        output_.append(bytes, keep);
        if (keep != static_cast<size_t>(n)) truncated_ = true;
    }
}

void ScenarioJobs::stop(const char *reason, Clock::time_point now)
{
    if (!active() || !reason_.empty()) return;
    reason_ = reason; state_ = "cancelling"; stop_at_ = now;
    signal_group(group_, pid_, SIGTERM);
}

void ScenarioJobs::tick(Clock::time_point now)
{
    if (!active()) return;
    if (!eligible_(ctx_)) stop("owner_took_priority", now);
    if (now - began_ >= std::chrono::milliseconds(limits_.wall_ms)) stop("wall_deadline", now);
    if (!reason_.empty() && now - stop_at_ >= std::chrono::milliseconds(limits_.kill_grace_ms))
        signal_group(group_, pid_, SIGKILL);
    drain();
    if (pid_ > 0 && !exit_seen_) {
        siginfo_t status{};
        // Retain the exited leader until output/group cleanup is finished. Its
        // reserved PID prevents a delayed cancellation from hitting a reused ID.
        const int result = waitid(P_PID, static_cast<id_t>(pid_), &status, WEXITED | WNOHANG | WNOWAIT);
        if (result == 0 && status.si_pid == pid_) {
            exit_code_ = status.si_code == CLD_EXITED ? status.si_status : -1;
            termination_signal_ = status.si_code == CLD_EXITED ? 0 : status.si_status;
            exit_seen_ = true; reaped_at_ = now;
            if (reason_.empty()) state_ = "collecting";
        } else if (result < 0 && errno != EINTR) {
            pid_ = group_ = -1; exit_seen_ = true; incomplete_ = true; reaped_at_ = now;
        }
    }
    if (exit_seen_ && output_fd_ >= 0 && now - reaped_at_ >= std::chrono::milliseconds(limits_.kill_grace_ms)) {
        signal_group(group_, pid_, SIGKILL); close(output_fd_); output_fd_ = -1; incomplete_ = true;
    }
    if (exit_seen_ && output_fd_ < 0) finish();
}

bool ScenarioJobs::verifyReport(bool &passed) const
{
    if (truncated_ || incomplete_ || output_.empty()) return false;
    if (output_.find('\0') != std::string::npos) return false;
    for (size_t i = 0; i < output_.size();) {
        if (output_[i] != '\\') { ++i; continue; }
        const size_t begin = i;
        while (i < output_.size() && output_[i] == '\\') ++i;
        if ((i - begin) % 2u && output_.compare(i, 5, "u0000") == 0) return false;
    }
    const auto expected = parseScenario(selected_.scenario_text, selected_.id);
    if (!expected.ok || expected.scenario.assertions.size() != selected_.assertion_count) return false;
    irr_json_reader_t r; irr_json_reader_init(&r, output_.data(), output_.size());
    if (!irr_json_begin_object(&r)) return false;
    char name[64], value[4096]; unsigned seen = 0, count = 0; bool all = true;
    while (irr_json_next_key(&r, name, sizeof(name))) {
        if (!strcmp(name, "scenario") && !(seen & 1)) {
            if (!irr_json_read_string(&r, value, sizeof(value)) || value != selected_.declared_id) return false;
            seen |= 1;
        } else if (!strcmp(name, "passed") && !(seen & 2)) {
            if (!irr_json_read_bool(&r, &passed)) return false;
            seen |= 2;
        } else if (!strcmp(name, "assertions") && !(seen & 4)) {
            if (!irr_json_begin_array(&r)) return false;
            while (irr_json_array_next(&r)) {
                if (++count > expected.scenario.assertions.size() || !irr_json_begin_object(&r)) return false;
                const auto &assertion = expected.scenario.assertions[count - 1];
                unsigned fields = 0; bool assertion_passed = false;
                while (irr_json_next_key(&r, name, sizeof(name))) {
                    unsigned bit = !strcmp(name, "kind") ? 1u : !strcmp(name, "observation") ? 2u :
                        !strcmp(name, "op") ? 4u : !strcmp(name, "value") ? 8u :
                        !strcmp(name, "passed") ? 16u : !strcmp(name, "reason") ? 32u : 0u;
                    if (!bit || (fields & bit)) return false;
                    fields |= bit;
                    if (bit == 16) { if (!irr_json_read_bool(&r, &assertion_passed)) return false; }
                    else if (bit == 8) { int64_t number; if (!irr_json_read_int(&r, &number) || number != assertion.value) return false; }
                    else {
                        if (!irr_json_read_string(&r, value, sizeof(value))) return false;
                        const char *kind = assertion.kind == AssertionKind::ALWAYS ? "always" :
                            assertion.kind == AssertionKind::NEVER ? "never" :
                            assertion.kind == AssertionKind::EVENTUALLY_WITHIN ? "eventually_within" : "finally";
                        static constexpr const char *ops[] = {"lt", "le", "eq", "ge", "gt"};
                        if ((bit == 1 && strcmp(value, kind)) || (bit == 2 && value != assertion.observation) ||
                            (bit == 4 && strcmp(value, ops[static_cast<unsigned>(assertion.op)]))) return false;
                    }
                }
                if (!irr_json_end_object_value(&r) || fields != 63) return false;
                all = all && assertion_passed;
            }
            if (!irr_json_end_array(&r)) return false;
            seen |= 4;
        } else return false;
    }
    return irr_json_end_object(&r) && seen == 7 && count == selected_.assertion_count && count && passed == all;
}

void ScenarioJobs::finish()
{
    signal_group(group_, pid_, SIGKILL);
    if (pid_ > 0) {
        int status = 0;
        const pid_t result = waitpid(pid_, &status, WNOHANG);
        if (result == 0 || (result < 0 && errno == EINTR)) return;
        if (result != pid_) incomplete_ = true;
        pid_ = -1;
    }
    bool passed = false;
    verified_ = reason_.empty() && (exit_code_ == 0 || exit_code_ == 1) && verifyReport(passed) &&
        ((exit_code_ == 0) == passed);
    state_ = !reason_.empty() ? reason_ == "wall_deadline" ? "timed_out" : "cancelled" :
        verified_ ? passed ? "passed" : "failed" : "error";
    if (reason_.empty() && !verified_) reason_ = exit_code_ == 125 ? "runner_setup_failed" :
        exit_code_ == 126 ? "runner_exec_failed" : termination_signal_ ? "runner_signal" : "unverified_runner_report";
    group_ = -1; cleanup();
}

irr_sim_scenario_source_t ScenarioJobs::source()
{
    return {this,
        [](void *p, const irr_http_request_t *r, irr_http_response_t *s) { static_cast<ScenarioJobs *>(p)->catalog(r, s); },
        [](void *p, const irr_http_request_t *r, irr_http_response_t *s) { static_cast<ScenarioJobs *>(p)->start(r, s); },
        [](void *p, const irr_http_request_t *r, irr_http_response_t *s) { static_cast<ScenarioJobs *>(p)->status(r, s); },
        [](void *p, const irr_http_request_t *r, irr_http_response_t *s) { static_cast<ScenarioJobs *>(p)->cancel(r, s); }};
}

void ScenarioJobs::catalog(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (strcmp(req->method, "GET") || req->query[0] || req->body_len) { error(resp, 400, "invalid_request"); return; }
    if (!error_.empty()) { error(resp, 503, error_.c_str()); return; }
    irr_json_writer_t w; irr_json_writer_init(&w, response_.data(), response_.size());
    irr_json_w_obj_begin(&w); text(w, "scope", "isolated_headless_model");
    text(w, "generation", catalog_.generation()); number(w, "wall_limit_ms", limits_.wall_ms);
    number(w, "output_limit_bytes", MaxOutput); flag(w, "physical_qualification", false);
    number(w, "cpu_limit_seconds", 15); number(w, "file_limit_bytes", 1048576);
#if defined(__SANITIZE_ADDRESS__)
    key(w, "address_space_limit_bytes"); irr_json_w_null(&w);
    text(w, "address_space_limit_exception", "asan_shadow_mapping");
#else
    number(w, "address_space_limit_bytes", 268435456);
    text(w, "address_space_limit_exception", "");
#endif
    key(w, "scenarios"); irr_json_w_array_begin(&w);
    for (size_t i = 0; i < catalog_.assets().size(); ++i) {
        if (i) irr_json_w_comma(&w);
        const auto &asset = catalog_.assets()[i]; irr_json_w_obj_begin(&w);
        text(w, "id", asset.id); text(w, "declared_id", asset.declared_id); text(w, "config", asset.config_id);
        text(w, "digest", asset.digest); number(w, "duration_ms", asset.duration_ms);
        number(w, "assertions", static_cast<int64_t>(asset.assertion_count)); irr_json_w_obj_end(&w);
    }
    irr_json_w_array_end(&w); irr_json_w_obj_end(&w);
    if (w.overflow) error(resp, 503, "catalog_response_overflow");
    else irr_http_respond_json(resp, 200, w.buf, w.len);
}

void ScenarioJobs::start(const irr_http_request_t *req, irr_http_response_t *resp)
{
    std::string id, generation;
    if (strcmp(req->method, "POST") || !body(req, "scenario_id", id, "catalog_generation", &generation)) { error(resp, 400, "invalid_request"); return; }
    if (!error_.empty()) { error(resp, 503, error_.c_str()); return; }
    if (generation != catalog_.generation()) { error(resp, 409, "catalog_changed"); return; }
    const auto *asset = catalog_.find(id);
    if (!asset) { error(resp, 404, "scenario_not_registered"); return; }
    if (active()) { error(resp, 409, "scenario_job_busy"); return; }
    if (!eligible_(ctx_)) { error(resp, 409, "owner_not_quiescent"); return; }
    if (serial_ == UINT64_MAX) { error(resp, 503, "job_capacity_exhausted"); return; }
    ScenarioAsset selected = *asset;
    std::string next_id = instance_ + "." + std::to_string(serial_ + 1);
    if (!launch(selected)) { error(resp, 503, "scenario_spawn_failed"); return; }
    selected_ = std::move(selected); id_ = std::move(next_id); ++serial_;
    respond(resp, 202);
}

void ScenarioJobs::status(const irr_http_request_t *req, irr_http_response_t *resp)
{
    if (strcmp(req->method, "GET") || req->body_len ||
        (req->query[0] && (strncmp(req->query, "id=", 3) || !req->query[3] ||
                          strchr(req->query, '&') || strchr(req->query, '%')))) {
        error(resp, 400, "invalid_request"); return;
    }
    if (req->query[0] && (strncmp(req->query, "id=", 3) || id_ != req->query + 3)) {
        error(resp, 404, "job_not_retained"); return;
    }
    respond(resp);
}
void ScenarioJobs::cancel(const irr_http_request_t *req, irr_http_response_t *resp)
{
    std::string id;
    if (strcmp(req->method, "POST") || !body(req, "job_id", id)) { error(resp, 400, "invalid_request"); return; }
    if (id_.empty() || id != id_) { error(resp, 404, "job_not_retained"); return; }
    stop("user_cancelled", Clock::now()); respond(resp, active() ? 202 : 200);
}

void ScenarioJobs::respond(irr_http_response_t *resp, int status)
{
    irr_json_writer_t w; irr_json_writer_init(&w, response_.data(), response_.size());
    irr_json_w_obj_begin(&w); text(w, "scope", "isolated_headless_model");
    flag(w, "available", error_.empty());
    number(w, "wall_limit_ms", limits_.wall_ms); number(w, "output_limit_bytes", MaxOutput);
    number(w, "cpu_limit_seconds", 15); number(w, "file_limit_bytes", 1048576);
    flag(w, "physical_qualification", false); flag(w, "shared_owner_coverage", false);
    text(w, "job_id", id_); text(w, "state", state_); text(w, "reason", reason_);
    text(w, "scenario_id", selected_.id); text(w, "declared_id", selected_.declared_id);
    text(w, "fixture_digest", selected_.digest); text(w, "catalog_generation", catalog_.generation());
    flag(w, "active", active()); flag(w, "progress_known", false);
    flag(w, "result_verified", verified_); number(w, "exit_code", exit_code_);
    number(w, "termination_signal", termination_signal_);
    flag(w, "output_truncated", truncated_); flag(w, "output_incomplete", incomplete_);
    flag(w, "address_space_limit_requested", memory_limit_);
    key(w, "address_space_limit_applied");
    if (memory_limit_ && !verified_) irr_json_w_null(&w);
    else irr_json_w_bool(&w, memory_limit_ && verified_);
    std::string hex; hex.reserve(output_.size() * 2);
    static constexpr char digits[] = "0123456789abcdef";
    for (unsigned char c : output_) { hex += digits[c >> 4]; hex += digits[c & 15]; }
    text(w, "output_hex", hex); irr_json_w_obj_end(&w);
    if (w.overflow) error(resp, 503, "job_response_overflow");
    else irr_http_respond_json(resp, status, w.buf, w.len);
}
}

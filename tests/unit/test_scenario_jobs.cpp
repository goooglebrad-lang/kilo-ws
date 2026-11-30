#include "unity.h"
#include <filesystem>
#include <fstream>
#include <thread>
#include <array>
#include <chrono>
#include <string>
#include <vector>
#define private public
#include "apps/scenario_jobs.h"
#undef private
#include <cstring>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <cerrno>
#include <sys/stat.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Jobs = irr::host::ScenarioJobs;
static fs::path root;
static bool eligible;
static unsigned eligibility_reads;
static bool can_start(void *) { ++eligibility_reads; return eligible; }
static void put(const fs::path &file, const std::string &text) {
    std::ofstream out(file, std::ios::binary); out << text; TEST_ASSERT_TRUE(out.good());
}
static std::string fixture(const char *id, const char *op) {
    return std::string("schema: 1\nid: ") + id + "\nconfig: default\nduration_ms: 10\nassertions:\n"
        "  - kind: finally\n    observation: tank_level_ml\n    op: " + op + "\n    value: 0\n";
}
extern "C" void setUp(void) {
    char pattern[] = "/tmp/irr-job-test-XXXXXX"; const char *name = mkdtemp(pattern);
    TEST_ASSERT_NOT_NULL(name); root = name; eligible = true; eligibility_reads = 0;
    fs::create_directory(root / "scenarios"); fs::create_directory(root / "configs");
    fs::copy_file(fs::path(IRR_TEST_CONFIG_DIR) / "default.yaml", root / "configs/default.yaml");
    put(root / "scenarios/pass.yaml", fixture("PASS", "ge"));
    put(root / "scenarios/fail.yaml", fixture("FAIL", "lt"));
}
extern "C" void tearDown(void) { std::error_code ec; fs::remove_all(root, ec); }
struct Response {
    std::string raw;
    static int write(void *ctx, const uint8_t *bytes, size_t length) {
        static_cast<Response *>(ctx)->raw.append(reinterpret_cast<const char *>(bytes), length); return 0;
    }
};
static std::string call(Jobs &jobs, const char *action, const std::string &payload = "", const std::string &query = "") {
    irr_http_request_t request{};
    strcpy(request.method, !strcmp(action, "start") || !strcmp(action, "cancel") ? "POST" : "GET");
    TEST_ASSERT_TRUE(payload.size() < sizeof(request.body));
    memcpy(request.body, payload.data(), payload.size()); request.body_len = payload.size();
    TEST_ASSERT_TRUE(query.size() < sizeof(request.query)); strcpy(request.query, query.c_str());
    Response result; irr_http_stream_t stream{}; stream.ctx = &result; stream.write = Response::write;
    irr_http_response_t response{}; response.stream = &stream;
    if (!strcmp(action, "catalog")) jobs.catalog(&request, &response);
    else if (!strcmp(action, "start")) jobs.start(&request, &response);
    else if (!strcmp(action, "status")) jobs.status(&request, &response);
    else jobs.cancel(&request, &response);
    return result.raw;
}
static std::string field(const std::string &body, const char *key) {
    const auto start = body.find(std::string("\"") + key + "\":\"");
    if (start == std::string::npos) return "";
    const auto value = start + strlen(key) + 4;
    return body.substr(value, body.find('"', value) - value);
}
static std::string unhex(const std::string &hex) {
    std::string bytes;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
        bytes += static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1]));
    return bytes;
}
static std::string start(Jobs &jobs, const char *id = "pass") {
    const auto generation = field(call(jobs, "catalog"), "generation");
    TEST_ASSERT_EQUAL_UINT(64, generation.size());
    return call(jobs, "start", std::string("{\"scenario_id\":\"") + id + "\",\"catalog_generation\":\"" + generation + "\"}");
}
static void done(Jobs &jobs) {
    const auto deadline = Jobs::Clock::now() + std::chrono::seconds(3);
    while (jobs.active() && Jobs::Clock::now() < deadline) {
        jobs.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TEST_ASSERT_FALSE(jobs.active());
}
static std::string runner_script(const std::string &text) {
    const auto path = root / "runner"; put(path, "#!/bin/sh\n" + text + "\n");
    TEST_ASSERT_EQUAL_INT(0, chmod(path.c_str(), 0700)); return path.string();
}
static void actual_selected_pass_and_fail_are_distinct_verified_results() {
    Jobs jobs(IRR_TEST_RUNNER, (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
    auto first = start(jobs); TEST_ASSERT_NOT_NULL(strstr(first.c_str(), "202"));
    const auto first_id = field(first, "job_id");
    const auto reads = eligibility_reads;
    for (unsigned i = 0; i < 20; ++i) {
        auto snapshot = call(jobs, "status"); TEST_ASSERT_EQUAL_STRING("running", field(snapshot, "state").c_str());
    }
    TEST_ASSERT_EQUAL_UINT(reads, eligibility_reads); // GET did not poll/reap or advance a job.
    TEST_ASSERT_NOT_NULL(strstr(start(jobs).c_str(), "scenario_job_busy"));
    done(jobs); auto passed = call(jobs, "status", "", "id=" + first_id);
    TEST_ASSERT_EQUAL_STRING("passed", field(passed, "state").c_str());
    TEST_ASSERT_NOT_NULL(strstr(passed.c_str(), "\"result_verified\":true"));
    TEST_ASSERT_NOT_NULL(strstr(passed.c_str(), "\"physical_qualification\":false"));
    TEST_ASSERT_NOT_NULL(strstr(passed.c_str(), "\"shared_owner_coverage\":false"));
    auto second = start(jobs, "fail");
    TEST_ASSERT_TRUE(field(second, "job_id") != first_id);
    TEST_ASSERT_NOT_NULL(strstr(call(jobs, "cancel", "{\"job_id\":\"" + first_id + "\"}").c_str(), "404"));
    done(jobs); auto failed = call(jobs, "status");
    TEST_ASSERT_EQUAL_STRING("failed", field(failed, "state").c_str());
    TEST_ASSERT_NOT_NULL(strstr(failed.c_str(), "\"result_verified\":true"));
}
static void malformed_stale_and_owned_starts_do_not_spawn() {
    Jobs jobs(IRR_TEST_RUNNER, (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
    for (const auto *bad : {"{}", "{\"scenario_id\":\"pass\"}",
        "{\"scenario_id\":\"pass\\u0000other\",\"catalog_generation\":\"x\"}",
        "{\"scenario_id\":\"pass\",\"scenario_id\":\"fail\",\"catalog_generation\":\"x\"}"}) {
        TEST_ASSERT_NOT_NULL(strstr(call(jobs, "start", bad).c_str(), "400")); TEST_ASSERT_FALSE(jobs.active());
    }
    TEST_ASSERT_NOT_NULL(strstr(call(jobs, "start", "{\"scenario_id\":\"pass\",\"catalog_generation\":\"stale\"}").c_str(), "catalog_changed"));
    TEST_ASSERT_NOT_NULL(strstr(start(jobs, "../pass").c_str(), "scenario_not_registered"));
    eligible = false;
    TEST_ASSERT_NOT_NULL(strstr(start(jobs).c_str(), "owner_not_quiescent"));
    TEST_ASSERT_FALSE(jobs.active());
    TEST_ASSERT_NOT_NULL(strstr(call(jobs, "status", "", "unknown=1").c_str(), "400"));
}
static void cancellation_and_owner_priority_never_publish_pass() {
    Jobs jobs(runner_script("exec /bin/sleep 10"), (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
    auto opened = start(jobs); const auto id = field(opened, "job_id"); TEST_ASSERT_FALSE(id.empty());
    TEST_ASSERT_NOT_NULL(strstr(call(jobs, "cancel", "{\"job_id\":\"wrong\"}").c_str(), "404"));
    TEST_ASSERT_TRUE(jobs.active());
    TEST_ASSERT_NOT_NULL(strstr(call(jobs, "cancel", "{\"job_id\":\"" + id + "\"}").c_str(), "202"));
    done(jobs); auto result = call(jobs, "status");
    TEST_ASSERT_EQUAL_STRING("cancelled", field(result, "state").c_str());
    TEST_ASSERT_NOT_NULL(strstr(result.c_str(), "\"result_verified\":false"));
    (void)start(jobs); eligible = false; done(jobs);
    TEST_ASSERT_EQUAL_STRING("owner_took_priority", field(call(jobs, "status"), "reason").c_str());
}
static void wall_deadline_escalates_and_reaps_without_get_progress() {
    Jobs jobs(runner_script("trap '' TERM\nexec /bin/sleep 10"), (root / "scenarios").string(),
        (root / "configs").string(), can_start, nullptr, {20, 20});
    (void)start(jobs);
    const auto later = Jobs::Clock::now() + std::chrono::seconds(1);
    for (unsigned i = 0; jobs.active() && i < 100; ++i) {
        jobs.tick(later + std::chrono::milliseconds(i)); std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    TEST_ASSERT_FALSE(jobs.active());
    TEST_ASSERT_EQUAL_STRING("timed_out", field(call(jobs, "status"), "state").c_str());
}
static void output_overflow_and_forged_success_are_not_passes() {
    {
        Jobs jobs(runner_script("printf 'not-json'\nexit 0"), (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
        (void)start(jobs); done(jobs); TEST_ASSERT_EQUAL_STRING("error", field(call(jobs, "status"), "state").c_str());
    }
    {
        const std::string wrong = R"({"scenario":"PASS","passed":true,"assertions":[{"kind":"finally","observation":"wrong","op":"ge","value":0,"passed":true,"reason":""}]})";
        Jobs jobs(runner_script("printf '%s' '" + wrong + "'"), (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
        (void)start(jobs); done(jobs); TEST_ASSERT_EQUAL_STRING("error", field(call(jobs, "status"), "state").c_str());
    }
    {
        Jobs jobs(runner_script("/bin/dd if=/dev/zero bs=1024 count=100 2>/dev/null"),
            (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
        (void)start(jobs); done(jobs); const auto result = call(jobs, "status");
        TEST_ASSERT_NOT_NULL(strstr(result.c_str(), "\"output_truncated\":true"));
        TEST_ASSERT_EQUAL_UINT(Jobs::MaxOutput * 2, field(result, "output_hex").size());
        TEST_ASSERT_EQUAL_STRING("error", field(result, "state").c_str());
    }
}
static void service_descriptors_and_ambient_secrets_are_not_inherited() {
    int file = open((root / "owner-data").c_str(), O_CREAT | O_RDWR, 0600);
    TEST_ASSERT_TRUE(file >= 0);
    int secret = fcntl(file, F_DUPFD, 500); close(file); TEST_ASSERT_TRUE(secret >= 500);
    const std::string variable = "IRR_SCENARIO_JOB_TEST_SECRET";
    const char *old = getenv(variable.c_str()); const bool had_old = old != nullptr;
    const std::string saved = old ? old : "";
    TEST_ASSERT_EQUAL_INT(0, setenv(variable.c_str(), "parent-only", 1));
    std::string result;
    {
        const auto script = "if [ -e /proc/$$/fd/" + std::to_string(secret) +
            " ]; then printf leaked; else printf closed; fi\nprintf ':%s' \"${IRR_SCENARIO_JOB_TEST_SECRET-unset}\"";
        Jobs jobs(runner_script(script), (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
        (void)start(jobs); done(jobs); result = unhex(field(call(jobs, "status"), "output_hex"));
    }
    if (had_old) setenv(variable.c_str(), saved.c_str(), 1); else unsetenv(variable.c_str());
    const bool parent_still_open = fcntl(secret, F_GETFD) >= 0; close(secret);
    TEST_ASSERT_TRUE(parent_still_open); TEST_ASSERT_EQUAL_STRING("closed:unset", result.c_str());
}
struct ParentDeathInfo { pid_t pid; char directory[128]; };
static int parent_death_helper(int notify, const std::string &runner) {
    Jobs jobs(runner, (root / "scenarios").string(), (root / "configs").string(), can_start, nullptr, {});
    const auto generation = field(call(jobs, "catalog"), "generation");
    if (generation.size() != 64) return 2;
    (void)call(jobs, "start", "{\"scenario_id\":\"pass\",\"catalog_generation\":\"" + generation + "\"}");
    const auto deadline = Jobs::Clock::now() + std::chrono::seconds(1);
    while (Jobs::Clock::now() < deadline) {
        jobs.tick();
        const auto pid = unhex(field(call(jobs, "status"), "output_hex"));
        if (!pid.empty()) {
            ParentDeathInfo info{};
            info.pid = static_cast<pid_t>(strtol(pid.c_str(), nullptr, 10));
            if (jobs.directory_.size() >= sizeof(info.directory)) return 2;
            strcpy(info.directory, jobs.directory_.c_str());
            if (info.pid <= 0 || write(notify, &info, sizeof(info)) != static_cast<ssize_t>(sizeof(info))) return 2;
            _exit(0); // Deliberately bypass the manager destructor.
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return 2;
}
static void abrupt_parent_exit_kills_and_allows_reaping_the_runner() {
    const auto runner = runner_script("printf '%s' \"$$\"\nexec /bin/sleep 10");
    int prior = 0; TEST_ASSERT_EQUAL_INT(0, prctl(PR_GET_CHILD_SUBREAPER, &prior));
    TEST_ASSERT_EQUAL_INT(0, prctl(PR_SET_CHILD_SUBREAPER, 1));
    int pipes[2]; TEST_ASSERT_EQUAL_INT(0, pipe(pipes));
    const pid_t helper = fork(); TEST_ASSERT_TRUE(helper >= 0);
    if (!helper) { close(pipes[0]); _exit(parent_death_helper(pipes[1], runner)); }
    close(pipes[1]);
    pollfd fd{pipes[0], POLLIN, 0}; const int ready = poll(&fd, 1, 2000);
    ParentDeathInfo info{};
    const auto count = ready > 0 ? read(pipes[0], &info, sizeof(info)) : -1;
    const pid_t runner_pid = count == sizeof(info) ? info.pid : -1;
    close(pipes[0]);
    int helper_status = 0; while (waitpid(helper, &helper_status, 0) < 0 && errno == EINTR) {}
    int status = 0; pid_t observed = 0;
    const auto deadline = Jobs::Clock::now() + std::chrono::seconds(2);
    while (runner_pid > 0 && Jobs::Clock::now() < deadline) {
        observed = waitpid(runner_pid, &status, WNOHANG);
        if (observed != 0) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const bool killed_automatically = observed == runner_pid && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL;
    if (runner_pid > 0 && observed == 0) { kill(runner_pid, SIGKILL); while (waitpid(runner_pid, nullptr, 0) < 0 && errno == EINTR) {} }
    (void)prctl(PR_SET_CHILD_SUBREAPER, prior);
    if (count == sizeof(info) && !strncmp(info.directory, "/tmp/irr-scenario-job-", 22)) {
        std::error_code ec; fs::remove_all(info.directory, ec);
    }
    TEST_ASSERT_EQUAL_INT(sizeof(info), count);
    TEST_ASSERT_TRUE(WIFEXITED(helper_status) && WEXITSTATUS(helper_status) == 0);
    TEST_ASSERT_TRUE(killed_automatically);
}
int main() {
    UNITY_BEGIN(); RUN_TEST(actual_selected_pass_and_fail_are_distinct_verified_results);
    RUN_TEST(malformed_stale_and_owned_starts_do_not_spawn);
    RUN_TEST(cancellation_and_owner_priority_never_publish_pass);
    RUN_TEST(wall_deadline_escalates_and_reaps_without_get_progress);
    RUN_TEST(output_overflow_and_forged_success_are_not_passes);
    RUN_TEST(service_descriptors_and_ambient_secrets_are_not_inherited);
    RUN_TEST(abrupt_parent_exit_kills_and_allows_reaping_the_runner);
    return UNITY_END();
}

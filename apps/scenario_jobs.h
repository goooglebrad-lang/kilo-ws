#ifndef IRR_APPS_SCENARIO_JOBS_H
#define IRR_APPS_SCENARIO_JOBS_H

#include "sim/scenario/catalog.h"
#include "sim/api/sim_api.h"
#include <array>
#include <chrono>
#include <sys/types.h>

namespace irr::host {
/** Owner-thread model-job service. Never calls the live owner's model runner. */
class ScenarioJobs {
public:
    using Clock = std::chrono::steady_clock;
    using Eligible = bool (*)(void *);
    static constexpr size_t MaxOutput = 65536;
    struct Limits {
        unsigned wall_ms = 30000, kill_grace_ms = 1000;
    };
    ScenarioJobs(std::string runner, std::string scenarios, std::string configs,
                 Eligible eligible, void *ctx, Limits limits);
    ~ScenarioJobs();
    ScenarioJobs(const ScenarioJobs &) = delete;
    ScenarioJobs &operator=(const ScenarioJobs &) = delete;
    void tick(Clock::time_point now = Clock::now());
    bool active() const { return pid_ > 0 || output_fd_ >= 0; }
    irr_sim_scenario_source_t source();
    void catalog(const irr_http_request_t *, irr_http_response_t *);
    void start(const irr_http_request_t *, irr_http_response_t *);
    void status(const irr_http_request_t *, irr_http_response_t *);
    void cancel(const irr_http_request_t *, irr_http_response_t *);
private:
    bool launch(const ScenarioAsset &);
    void stop(const char *reason, Clock::time_point now);
    void drain();
    void finish();
    void cleanup();
    bool verifyReport(bool &passed) const;
    void respond(irr_http_response_t *, int status = 200);
    std::string runner_, error_, instance_, directory_;
    ScenarioCatalog catalog_;
    ScenarioAsset selected_;
    Eligible eligible_;
    void *ctx_;
    Limits limits_;
    uint64_t serial_ = 0;
    std::string id_, state_ = "idle", reason_, output_;
    pid_t pid_ = -1, group_ = -1;
    int output_fd_ = -1, exit_code_ = -1, termination_signal_ = 0;
    bool exit_seen_ = false, truncated_ = false, incomplete_ = false, verified_ = false;
    bool memory_limit_ = false;
    Clock::time_point began_{}, stop_at_{}, reaped_at_{};
    std::array<char, MaxOutput * 2 + 65536> response_{};
};
}
#endif

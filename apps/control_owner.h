#ifndef IRR_APPS_CONTROL_OWNER_H
#define IRR_APPS_CONTROL_OWNER_H

#include <memory>
#include <string>
#include "shared/data/operation_compact.h"
#include "controllers/wc/ccu/ccu_runtime.h"

namespace irr { namespace wc { class CcuRuntime; }
namespace host {

// The caller serializes all access and stops runtime/HTTP use before destruction.
// The runtime is borrowed and must not be used after this owner's media close.
class ControlOwner {
public:
    enum CompactPublication { NotPublished, Published, PublishedDurabilityUncertain };
    // Caller holds compatibility snapshot and SD sidecar locks. Advisory locking
    // assumes cooperating filesystem users, not hostile namespace writers.
    static CompactPublication compactOffline(const char *snapshot_path,
        const char *profile_path, irr_operation_compact_summary_t &summary,
        std::string &error);
    explicit ControlOwner(wc::CcuRuntime &runtime);
    ~ControlOwner();
    ControlOwner(const ControlOwner &) = delete;
    ControlOwner &operator=(const ControlOwner &) = delete;
    ControlOwner(ControlOwner &&) = delete;
    ControlOwner &operator=(ControlOwner &&) = delete;
    bool open(const char *state_directory, const char *profile_path,
              bool provision, std::string &error);
    bool enableFirstRun(std::string &error);
    wc::CcuRuntime::CleanRunResult recoverIdleRun(uint64_t expected_revision,
        uint64_t expected_run_token, uint64_t expected_operation_highwater,
        irr_time_us now_us);
    /** Explicit opt-in to synthetic model-session observation, never wire proof. */
    bool modelSessionObservation(irr_time_us &quiet_us, irr_time_us &max_age_us) const;
    irr_operation_store_status_t lookupOperation(irr_operation_id_t id, irr_operation_view_t &out);
    bool queueSnapshot(irr_time_us now_us, irr_ccu_queue_snapshot_t &out) const;
    irr_ccu_cancel_queued_result_t cancelQueuedOperation(const uint8_t authority[16],
        uint64_t id, irr_time_us now_us);
private:
    struct State;
    std::unique_ptr<State> state_;
};
} }
#endif

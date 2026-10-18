#ifndef IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H
#define IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H

/*
 * PSU (power supply unit) coordination (S09).
 *
 * Static-state C++ controller (no heap, no exceptions, no RTTI, no static
 * local objects) so it links onto the STM32G030K6 without a C++ runtime. It
 * consumes the shared C telemetry primitive (irr_telemetry_t) and never talks
 * to a network; protections are entirely local and do not depend on a working
 * HTTP server.
 */

#include <cstdint>

#include "shared/control/quality.h"

namespace irr {
namespace psu {

enum class RailId : uint8_t {
    Rail12V = 0, /* PC/VC common rail (also the standalone-PC external rail) */
    Rail5V = 1,
    Rail3V3 = 2,
    Ccu = 3,
    Count = 4
};

constexpr int kRailCount = 4;

enum class PowerSource : uint8_t { Off = 0, Mains = 1, Battery = 2 };

enum class Indicator : uint8_t {
    Off = 0,       /* dark */
    SupplyCheck = 1, /* slow blink */
    Running = 2,   /* solid */
    CcuLost = 3,   /* fast blink */
    Fault = 4,     /* rapid blink, latched */
    Update = 5     /* update in progress */
};

struct PsuInputs {
    irr_telemetry_t rail_mv[kRailCount]; /* rail voltage, scaled mV */
    irr_telemetry_t rail_ma[kRailCount]; /* rail current, scaled mA */
    irr_telemetry_t battery_mv;          /* battery voltage, scaled mV */
    irr_telemetry_t temp_mc;             /* temperature, scaled mC */

    bool mains_present;
    bool ccu_heartbeat_ok;
    bool shutdown_requested;
    bool update_in_progress;
    bool pc_externally_powered; /* standalone PC has its own supply */

    int64_t now_us;
};

struct PsuOutputs {
    bool rail_enabled[kRailCount];
    bool ccu_boot_enable;
    PowerSource source;
    bool fault_latched;
    Indicator indicator;
    bool power_state_for_update; /* rails preserved across an update */
};

class PsuController {
public:
    void reset();
    void step(const PsuInputs &in, PsuOutputs &out);

    /* Scaled-unit thresholds. */
    static const int32_t kRailMinMv[kRailCount];
    static const int32_t kRailMaxMv[kRailCount];
    static const int32_t kRailMaxMa[kRailCount];
    static const int32_t kBatteryMinMv;
    static const int32_t kTempCriticalMc;
    static const int64_t kCcuLossGraceUs;
};

} /* namespace psu */
} /* namespace irr */

#endif /* IRR_CONTROLLERS_WC_PSU_PSU_CONTROLLER_H */

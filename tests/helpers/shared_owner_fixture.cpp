#include "tests/helpers/shared_owner_fixture.h"
#include <cstring>
#include <cstdio>
#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/wc/api/configuration_api.h"
#include "sim/api/sim_api.h"

namespace {
irr::wc::CcuRuntime owner;
uint8_t operations[65536];
uint8_t configuration[32768];
irr_media_t operation_media, configuration_media;
irr_config_snapshot_t staging;
bool attached = false;
constexpr uint32_t pc_serial = 0x80000001u;
const irr_operation_store_identity_t identity =
    {{0x31, 0x72, 0xb4, 0x19, 0x08, 0xd1, 0x22, 0x63,
      0xa9, 0x55, 0xc0, 0x04, 0x7b, 0x91, 0xe2, 0x16}};

bool qualified(void *, const irr_config_zone_t *zone)
{
    return zone->pc_serial == pc_serial && zone->plant_count == 1 &&
        zone->network == (zone->vc_serial == 0 ? IRR_NETWORK_PYRAMID : IRR_NETWORK_TRUNK) &&
        zone->outlet < 4 &&
        zone->volume_limit_ul <= 1000000 && zone->max_runtime_us <= 60000000;
}

bool snapshot(void *ctx, irr_config_snapshot_t *out, uint64_t *effective)
{
    auto &runtime = *static_cast<irr::wc::CcuRuntime *>(ctx);
    *effective = runtime.effectiveConfigurationRevision();
    return runtime.configurationSnapshot(*out);
}
irr_config_status_t upsert(void *ctx, const irr_config_zone_t *zone,
    uint64_t expected, uint64_t *id, uint64_t *revision)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->upsertZoneConfiguration(
        *zone, expected, *id, *revision, irr_sim_api_now_us());
}
irr_config_status_t remove(void *ctx, uint64_t id, uint64_t expected, uint64_t *revision)
{
    return static_cast<irr::wc::CcuRuntime *>(ctx)->deleteZoneConfiguration(
        id, expected, *revision, irr_sim_api_now_us());
}
}

extern "C" bool irr_test_owner_attach(unsigned policy)
{
    if (attached || policy > 4) return false;
    const irr_time_us now = irr_sim_api_now_us();
    std::memset(operations, 0xff, sizeof(operations));
    std::memset(configuration, 0xff, sizeof(configuration));
    irr_media_init(&operation_media, IRR_MEDIA_FRAM, operations, sizeof(operations), 1);
    irr_media_init(&configuration_media, IRR_MEDIA_FRAM, configuration, sizeof(configuration), 1);
    if (irr_operation_store_provision_empty(&operation_media, 0, sizeof(operations),
            &identity) != IRR_OPERATION_STORE_OK ||
        !owner.configureStorageIdentity(identity) ||
        !owner.configureCommonMeter(true) || /* explicit calibrated synthetic meter */
        !owner.configureFlowObservation(100000, 50000) || /* synthetic 10 ms input producer */
        !owner.configureBudgetProfile(irr_test_budget_profile(), true) ||
        !owner.configureOperationStore(&operation_media, 0, sizeof(operations), now)) return false;
    if (owner.reconcileBudgetInventory(IRR_TEST_BUDGET_INVENTORY_UL, now, true) !=
        IRR_OPERATION_STORE_OK) return false;

    auto &cc = owner.commissioning();
    /* These are the default fixture's discovered addresses, not its pre-bus
     * topology hints. Discovery assigns VC1..4 =>1..4, then PC =>5. */
    if (!cc.addDevice(pc_serial, irr::wc::DeviceRole::Pc, 5)) return false;
    const uint8_t outlets[5] = {0, 0, 1, 2, 3};
    for (unsigned i = 0; i < 5; ++i) {
        const uint32_t vc = i < 4 ? i + 1 : 0;
        if (vc != 0 && (!cc.addDevice(vc, irr::wc::DeviceRole::Vc, vc) ||
            !cc.bindDestination(vc, static_cast<int>(i)))) return false;
        if (!cc.bindZone(i + 1, static_cast<int>(i), pc_serial, vc, outlets[i])) return false;
    }
    if (owner.configureConfigurationStore(&configuration_media, 0, sizeof(configuration),
            staging, qualified, nullptr, now) != IRR_CONFIG_OK) return false;
    uint64_t revision = 0;
    for (unsigned i = 0; i < 5; ++i) {
        irr_config_zone_t zone{};
        zone.pc_serial = pc_serial; zone.vc_serial = i < 4 ? i + 1 : 0;
        zone.soil_serial = zone.vc_serial; zone.outlet = outlets[i];
        zone.enabled = 1;
        zone.manual_dose_ul = 20000; zone.manual_basis = IRR_CONFIG_PER_ZONE;
        zone.manual_max_runtime_us = 60000000;
        zone.network = zone.vc_serial == 0 ? IRR_NETWORK_PYRAMID : IRR_NETWORK_TRUNK;
        zone.plant_count = 1;
        zone.policy = policy == 2 && i == 0 ? IRR_CONFIG_MOISTURE :
            IRR_CONFIG_SCHEDULE;
        zone.basis = IRR_CONFIG_PER_ZONE;
        zone.dose_ul = policy == 2 || policy == 4 ? 5000 : 20000;
        zone.volume_limit_ul = 1000000; zone.max_runtime_us = 60000000;
        zone.recurrence.kind = policy == 3 ? IRR_RECUR_MONTHLY : IRR_RECUR_DAILY;
        zone.recurrence.hour = policy == 4 || (policy != 0 && i == 0) ? 6 : 23;
        zone.recurrence.day_of_month = policy == 3 ? 15 : 0;
        zone.recurrence.window_minutes = 60;
        zone.moisture.dry_threshold_permille = 500; zone.moisture.wet_threshold_permille = 600;
        zone.moisture.daily_cap_ul = 20000; zone.moisture.campaign_cap_ul = 20000;
        zone.moisture.max_campaign_doses = 4; zone.moisture.soak_minutes = 30;
        zone.moisture.max_sample_age_us = 1000000; zone.moisture.sensor_warmup_us = 10000;
        uint64_t id = 0;
        const auto status = owner.upsertZoneConfiguration(zone, revision, id, revision, now);
        if (status != IRR_CONFIG_OK || id != i + 1) {
            std::fprintf(stderr, "fixture zone %u rejected: %u\n", i + 1, static_cast<unsigned>(status));
            return false;
        }
    }
    if (!owner.configureClock(3600000000LL, 1000000, 0)) return false;
    irr_calendar_t utc{};
    utc.year = 2026; utc.month = 1; utc.day = 15; utc.hour = 6; utc.valid = true;
    if (!owner.syncClock(IRR_CLOCK_SRC_RTC, utc, now, 0, 0)) return false;
    if (!irr_sim_api_attach_runtime(&owner)) {
        std::fprintf(stderr, "fixture owner attachment rejected\n");
        return false;
    }
    if (!owner.beginControlRun(now)) {
        std::fprintf(stderr, "fixture control enable rejected\n");
        return false;
    }
    for (size_t i = 0; i < cc.count(); ++i) {
        if (!cc.arm(cc.at(i)->serial)) return false;
        owner.supervisor().noteLink(cc.at(i)->serial, true, now);
    }
    attached = true;
    irr_wc_configuration_source_t source{};
    source.ctx = &owner; source.snapshot = snapshot;
    source.upsert = upsert; source.remove = remove;
    return irr_wc_configuration_set_source(&source) && owner.bootReady(now);
}

extern "C" void *irr_test_owner_runtime(void) { return &owner; }

extern "C" bool irr_test_owner_has_quiescence(uint32_t serial)
{
    irr::wc::WateringCoordinator::QuiescenceCertificate certificate{};
    return owner.watering().quiescenceCertificate(serial, irr_sim_api_now_us(), certificate);
}

extern "C" uint64_t irr_test_owner_requested_volume(void)
{
    return owner.watering().current().volume_ul;
}

extern "C" bool irr_test_owner_edit_schedule(void)
{
    irr_config_snapshot_t snapshot{};
    if (!owner.configurationSnapshot(snapshot) || snapshot.count == 0) return false;
    auto zone = snapshot.zones[0];
    zone.recurrence.hour = 7;
    uint64_t id = 0, revision = 0;
    return owner.upsertZoneConfiguration(zone, snapshot.revision, id, revision,
        irr_sim_api_now_us()) == IRR_CONFIG_OK;
}

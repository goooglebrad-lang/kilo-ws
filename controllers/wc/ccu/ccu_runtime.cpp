/**
 * @file ccu_runtime.cpp
 * @brief Implementation of the CCU application runtime and its C bridge.
 * @req WC-T-010
 */

#include "controllers/wc/ccu/ccu_runtime.h"
#include <cstring>

#include "shared/comm/link.h"
#include "shared/comm/message.h"
#include "shared/comm/sha256.h"

namespace irr {
namespace wc {

/**
 * @brief True when two regions on the same media object overlap.
 * @param a       First media object.
 * @param a_base  First region base offset.
 * @param a_size  First region size.
 * @param b       Second media object.
 * @param b_base  Second region base offset.
 * @param b_size  Second region size.
 * @return        true when the regions alias on the same medium.
 */
static bool regionsOverlap(irr_media_t *a, uint32_t a_base, uint32_t a_size,
                            irr_media_t *b, uint32_t b_base, uint32_t b_size)
{
    if (a == nullptr || b == nullptr) return false;
    if (a->ops == nullptr && b->ops == nullptr && a->backing != nullptr && b->backing != nullptr) {
        const uintptr_t aa = reinterpret_cast<uintptr_t>(a->backing) + a_base;
        const uintptr_t bb = reinterpret_cast<uintptr_t>(b->backing) + b_base;
        return aa < bb + b_size && bb < aa + a_size;
    }
    return (a == b || (a->ops != nullptr && a->ops == b->ops && a->ctx == b->ctx)) &&
           static_cast<uint64_t>(a_base) < static_cast<uint64_t>(b_base) + b_size &&
           static_cast<uint64_t>(b_base) < static_cast<uint64_t>(a_base) + a_size;
}

static bool addressKnown(const CommissioningCoordinator &cc, uint32_t serial, DeviceRole role)
{
    const DeviceRecord *device = cc.find(serial);
    if (device == nullptr || device->retired || device->role != role ||
        device->address < IRR_LINK_ADDR_MIN || device->address > IRR_LINK_ADDR_MAX) return false;
    for (size_t i = 0; i < cc.count(); ++i) {
        const DeviceRecord *other = cc.at(i);
        if (other->serial != serial && !other->retired && other->address == device->address)
            return false;
    }
    return true;
}

static const irr_config_zone_t *findConfigurationZone(const irr_config_snapshot_t &snapshot,
                                                      uint64_t id)
{
    for (uint32_t i = 0; i < snapshot.count; ++i)
        if (snapshot.zones[i].id == id) return &snapshot.zones[i];
    return nullptr;
}

bool CcuRuntime::projectConfiguration(const irr_config_zone_t &z, uint64_t revision,
    WateringEntry &e) const
{
    return projectConfiguration(z, revision, cc_, e);
}

bool CcuRuntime::projectConfiguration(const irr_config_zone_t &z, uint64_t revision,
    const CommissioningCoordinator &cc, WateringEntry &e)
{
    if (revision > UINT32_MAX || !addressKnown(cc, z.pc_serial, DeviceRole::Pc) ||
        (z.vc_serial != 0u && !addressKnown(cc, z.vc_serial, DeviceRole::Vc)) ||
        (z.policy == IRR_CONFIG_MOISTURE &&
         !addressKnown(cc, z.soil_serial, DeviceRole::Vc))) return false;
    const ZoneBinding *binding = nullptr;
    for (int d = 0; d < kMaxDestinations; ++d) {
        const ZoneBinding *candidate = cc.zoneForDestination(d);
        if (candidate != nullptr && candidate->zone_id == z.id) binding = candidate;
    }
    if (binding == nullptr || binding->target.pc_serial != z.pc_serial ||
        binding->target.vc_serial != z.vc_serial ||
        binding->target.physical_outlet != z.outlet) return false;
    if (z.vc_serial != 0u && cc.find(z.vc_serial)->destination != binding->destination)
        return false;
    e = WateringEntry{};
    e.zone_id = z.id;
    e.config_revision = static_cast<uint32_t>(revision);
    e.destination = binding->destination;
    e.pc_serial = z.pc_serial;
    e.vc_serial = z.vc_serial;
    e.valve_index = z.outlet;
    e.network = z.network;
    e.enabled = z.enabled != 0u;
    if (z.policy == IRR_CONFIG_OFF) return true;
    const uint64_t multiplier = z.basis == IRR_CONFIG_PER_PLANT ? z.plant_count : 1u;
    if (multiplier == 0u || z.dose_ul == 0u ||
        z.dose_ul > (UINT64_MAX - 1u) / multiplier) return false;
    e.volume_ul = z.dose_ul * multiplier;
    e.volume_limit_ul = z.volume_limit_ul;
    e.deadline_us = z.max_runtime_us;
    /* Managed requests consume this cap during setup; the coordinator grants
     * only the remainder at PC dispatch without moving the absolute deadline. */
    e.permit_us = z.max_runtime_us;
    e.schedule = z.recurrence;
    e.schedule_enabled = true;
    e.moisture_enabled = z.policy == IRR_CONFIG_MOISTURE;
    if (e.moisture_enabled) {
        e.moisture = z.moisture;
        e.moisture.dose_ul = e.volume_ul;
        e.moisture_sensor_serial = z.soil_serial;
    }
    return e.volume_ul <= e.volume_limit_ul;
}

bool CcuRuntime::validateConfiguration(void *ctx, const irr_config_zone_t *zone)
{
    auto &owner = *static_cast<CcuRuntime *>(ctx);
    WateringEntry entry;
    if (owner.config_validate_ == nullptr ||
        !owner.config_validate_(owner.config_validate_ctx_, zone) ||
        !owner.projectConfiguration(*zone, 0u, entry)) return false;
    if (zone->soil_calibration_revision == 0u) return true; /* explicitly uncalibrated */
    irr_operation_calibration_t calibration{};
    if (!irr_operation_store_soil_calibration_get(&owner.operation_store_,
            zone->soil_serial, &calibration) ||
        calibration.sensor_serial != zone->soil_serial ||
        calibration.revision != zone->soil_calibration_revision) return false;
    return true;
}

bool CcuRuntime::prepareConfiguration(void *ctx, const irr_config_zone_t *old_zone,
                                       const irr_config_zone_t *new_zone)
{
    auto &owner = *static_cast<CcuRuntime *>(ctx);
    if (owner.clean_frozen_ || owner.config_service_.snapshot.revision >= UINT32_MAX ||
        owner.wc_.active() || owner.wc_.hasQueuedWork() || owner.recoveryCommandsPending() ||
        (owner.operation_store_.journal.media != nullptr && owner.recoveryRequired())) return false;
    WateringEntry entry;
    if (new_zone != nullptr &&
        !owner.projectConfiguration(*new_zone, owner.config_service_.snapshot.revision + 1u, entry))
        return false;
    const uint64_t id = new_zone != nullptr ? new_zone->id : old_zone->id;
    const bool bound = owner.operation_store_.run_state.guard_version == 2u;
    if (bound) {
        uint8_t policy[32];
        if (owner.controlSuspended() || !owner.loop_.flushCleanPolicy(owner.config_now_us_, policy))
            return false;
    }
    if (!owner.loop_.prepareConfiguration(id, new_zone != nullptr ? &entry : nullptr,
                                            owner.config_now_us_)) return false;
    if (bound) {
        /* WAL precedes the separate config journal write. Until resolution,
         * only this exact old/new snapshot may be reconciled, never dispatched. */
        irr_config_snapshot_t candidate = owner.config_service_.snapshot;
        uint32_t index = 0;
        while (index < candidate.count && candidate.zones[index].id != id) ++index;
        if (new_zone != nullptr) {
            if (index == candidate.count) ++candidate.count;
            candidate.zones[index] = *new_zone;
            if (id > candidate.highwater) candidate.highwater = id;
        } else {
            for (uint32_t i = index + 1; i < candidate.count; ++i)
                candidate.zones[i - 1] = candidate.zones[i];
            --candidate.count;
        }
        ++candidate.revision;
        uint8_t digest[32];
        if (!irr_config_checkpoint_digest(&candidate, owner.clean_qualification_digest_, digest) ||
            irr_operation_store_prepare_rebind(&owner.operation_store_, candidate.revision, digest) !=
                IRR_OPERATION_STORE_OK) {
            owner.loop_.discardPreparedConfiguration();
            return false;
        }
    }
    /* Shared PC/outlet scope is disarmed, without resetting any policy state. */
    if (old_zone != nullptr) {
        owner.cc_.disarm(old_zone->pc_serial);
        if (old_zone->vc_serial != 0u) owner.cc_.disarm(old_zone->vc_serial);
    }
    if (new_zone != nullptr) {
        owner.cc_.disarm(new_zone->pc_serial);
        if (new_zone->vc_serial != 0u) owner.cc_.disarm(new_zone->vc_serial);
    }
    return true;
}

irr_config_status_t CcuRuntime::configureConfigurationStore(irr_media_t *media,
    uint32_t base, uint32_t size, irr_config_snapshot_t &staging,
    irr_config_validate_fn validate, void *ctx, irr_time_us now_us)
{
    if (config_attached_ || loop_.entryCount() != 0u || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending()) return IRR_CONFIG_BUSY;
    if (media == nullptr || validate == nullptr || now_us < 0 || now_us == IRR_TIME_NEVER ||
        size < IRR_CONFIG_SERVICE_RECORD_SIZE || base > media->size || size > media->size - base ||
        media->erase_size != 1u || (media->kind != IRR_MEDIA_FRAM && media->kind != IRR_MEDIA_NOR) ||
        regionsOverlap(media, base, size, operation_store_.journal.media,
            operation_store_.journal.base_off, operation_store_.journal.region_size) ||
        regionsOverlap(media, base, size, clock_store_.journal.media,
            clock_store_.journal.base_off, clock_store_.journal.region_size) ||
        regionsOverlap(media, base, size, line_store_.journal.media,
            line_store_.journal.base_off, line_store_.journal.region_size)) return IRR_CONFIG_INVALID;
    config_attached_ = true;
    loop_.configuration_managed_ = true;
    loop_.configuration_authority_ready_ = false;
    config_validate_ = validate;
    config_validate_ctx_ = ctx;
    config_now_us_ = now_us;
    irr_config_service_init(&config_service_, media, base, size,
                            validateConfiguration, prepareConfiguration, this);
    irr_config_status_t status = irr_config_service_recover(&config_service_, &staging);
    if (status != IRR_CONFIG_OK) return status;
    if (staging.revision > UINT32_MAX) {
        config_service_.snapshot.ready = false;
        return IRR_CONFIG_EXHAUSTED;
    }
    /* Preflight the complete recovered projection before publishing any entry. */
    for (uint32_t i = 0; i < staging.count; ++i) {
        WateringEntry entry;
        if (!projectConfiguration(staging.zones[i], staging.revision, entry) ||
            !loop_.prepareConfiguration(entry.zone_id, &entry, now_us)) {
            loop_.discardPreparedConfiguration();
            config_service_.snapshot.ready = false;
            return IRR_CONFIG_INVALID;
        }
        loop_.discardPreparedConfiguration();
    }
    for (uint32_t i = 0; i < staging.count; ++i) {
        const irr_config_zone_t &z = staging.zones[i];
        WateringEntry entry;
        if (!projectConfiguration(z, staging.revision, entry) ||
            !loop_.prepareConfiguration(z.id, &entry, now_us)) {
            config_service_.snapshot.ready = false;
            loop_.discardPreparedConfiguration();
            return IRR_CONFIG_INVALID;
        }
        loop_.applyPreparedConfiguration();
        cc_.disarm(z.pc_serial);
        if (z.vc_serial != 0u) cc_.disarm(z.vc_serial);
    }
    config_effective_ = true;
    loop_.configuration_authority_ready_ = true;
    config_effective_revision_ = staging.revision;
    if (operation_store_.ready && !loop_.recoverPolicy(now_us)) {
        config_effective_ = false;
        loop_.configuration_authority_ready_ = false;
        return IRR_CONFIG_NOT_READY;
    }
    return IRR_CONFIG_OK;
}

void CcuRuntime::finishConfiguration(irr_config_status_t status)
{
    if (status == IRR_CONFIG_OK) {
        loop_.applyPreparedConfiguration();
        config_effective_revision_ = config_service_.snapshot.revision;
        for (size_t i = 0; i < loop_.count_; ++i)
            loop_.entries_[i].config_revision = static_cast<uint32_t>(config_effective_revision_);
    } else {
        loop_.discardPreparedConfiguration();
        if (!config_service_.snapshot.ready) {
            config_effective_ = false;
            loop_.configuration_authority_ready_ = false;
            /* Readback remains diagnostic; no retained entry can admit work. */
            for (uint32_t i = 0; i < config_service_.snapshot.count; ++i) {
                const auto &z = config_service_.snapshot.zones[i];
                cc_.disarm(z.pc_serial);
                if (z.vc_serial != 0u) cc_.disarm(z.vc_serial);
            }
        }
    }
    if (operation_store_.run_state.rebind_pending && config_service_.snapshot.ready) {
        uint8_t config[32], policy[32];
        if (!cleanCheckpointDigest(config) || !loop_.flushCleanPolicy(config_now_us_, policy) ||
            irr_operation_store_resolve_rebind(&operation_store_, config_effective_revision_, config) !=
                IRR_OPERATION_STORE_OK) {
            config_effective_ = false;
            loop_.configuration_authority_ready_ = false;
            freezeCleanRun();
        }
    }
}

irr_config_status_t CcuRuntime::upsertZoneConfiguration(const irr_config_zone_t &zone,
    uint64_t expected, uint64_t &id, uint64_t &revision, irr_time_us now_us)
{
    if (clean_frozen_) return IRR_CONFIG_BUSY;
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    if (now_us < 0 || now_us == IRR_TIME_NEVER) return IRR_CONFIG_INVALID;
    config_now_us_ = now_us;
    const auto status = irr_config_service_upsert(&config_service_, &zone, expected, &id, &revision);
    finishConfiguration(status);
    return status == IRR_CONFIG_OK && !configurationReady() ? IRR_CONFIG_NOT_READY : status;
}

irr_config_status_t CcuRuntime::deleteZoneConfiguration(uint64_t id, uint64_t expected,
    uint64_t &revision, irr_time_us now_us)
{
    if (clean_frozen_) return IRR_CONFIG_BUSY;
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    if (now_us < 0 || now_us == IRR_TIME_NEVER) return IRR_CONFIG_INVALID;
    config_now_us_ = now_us;
    const auto status = irr_config_service_delete(&config_service_, id, expected, &revision);
    finishConfiguration(status);
    return status == IRR_CONFIG_OK && !configurationReady() ? IRR_CONFIG_NOT_READY : status;
}

bool CcuRuntime::configurationSnapshot(irr_config_snapshot_t &out) const
{
    if (!irr_config_service_snapshot(&config_service_, &out)) return false;
    out.ready = configurationReady();
    return true;
}

irr_config_status_t CcuRuntime::validateZoneConfiguration(const irr_config_zone_t &zone,
    uint64_t expected, irr_config_validation_t &out) const
{
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    return irr_config_service_validate(&config_service_, &zone, expected, &out);
}

irr_config_status_t CcuRuntime::validateImportedConfiguration(
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    irr_config_import_validation_t &out) const
{
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    return irr_config_import_validate(&config_service_, zones, count, expected, &out);
}

irr_config_status_t CcuRuntime::importZoneConfigurationAtomic(
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t &out_revision)
{
    return importZoneConfigurationAtomic(zones, count, expected, out_revision,
                                         config_now_us_);
}

irr_config_status_t CcuRuntime::importZoneConfigurationAtomic(
    const irr_config_zone_t *zones, uint32_t count, uint64_t expected,
    uint64_t &out_revision, irr_time_us now_us)
{
    if (zones == nullptr && count != 0u) return IRR_CONFIG_INVALID;
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    if (now_us < 0 || now_us == IRR_TIME_NEVER) return IRR_CONFIG_INVALID;
    if (clean_frozen_ || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending() ||
        (operation_store_.journal.media != nullptr &&
         (recoveryRequired() || operation_store_.run_state.rebind_pending)))
        return IRR_CONFIG_BUSY;
    if (config_service_.snapshot.revision >= UINT32_MAX) return IRR_CONFIG_BUSY;
    if (expected != config_service_.snapshot.revision ||
        expected != config_effective_revision_) return IRR_CONFIG_STALE;

    /* Build the exact replacement generation the service will publish: one
     * fixed candidate revision, monotonic high-water and normalized zones. */
    irr_config_snapshot_t candidate{};
    candidate.valid = true;
    candidate.ready = true;
    candidate.revision = expected + 1u;
    candidate.highwater = config_service_.snapshot.highwater;
    for (uint32_t i = 0; i < count; ++i) {
        if (!irr_config_zone_normalize(&zones[i], &candidate.zones[i]))
            return IRR_CONFIG_INVALID;
        if (candidate.zones[i].id > candidate.highwater)
            candidate.highwater = candidate.zones[i].id;
    }
    candidate.count = count;

    irr_config_import_validation_t validation{};
    irr_config_status_t status = irr_config_import_validate(&config_service_,
        candidate.zones, count, expected, &validation);
    if (status != IRR_CONFIG_OK) return status;
    if (!validation.valid) return IRR_CONFIG_INVALID;

    const bool bound = operation_store_.run_state.guard_version == 2u;
    const auto disarm_scope = [this](const irr_config_zone_t &zone) {
        cc_.disarm(zone.pc_serial);
        if (zone.vc_serial != 0u) cc_.disarm(zone.vc_serial);
    };
    const auto stage_zone = [this, &candidate, now_us](uint64_t id) {
        const irr_config_zone_t *zone = findConfigurationZone(candidate, id);
        WateringEntry entry;
        return zone != nullptr &&
            projectConfiguration(*zone, candidate.revision, entry) &&
            loop_.prepareConfiguration(id, &entry, now_us);
    };
    config_now_us_ = now_us;

    /* Preflight every projection, loop transaction and affected scope before
     * the durable write. Nothing here publishes or appends a config frame. */
    for (uint32_t i = 0; i < validation.diff.removed_count; ++i) {
        if (!loop_.prepareConfiguration(validation.diff.removed[i], nullptr, now_us)) {
            loop_.discardPreparedConfiguration();
            return IRR_CONFIG_BUSY;
        }
        loop_.discardPreparedConfiguration();
    }
    for (uint32_t i = 0; i < validation.diff.changed_count; ++i) {
        if (!stage_zone(validation.diff.changed[i].id)) {
            loop_.discardPreparedConfiguration();
            return IRR_CONFIG_INVALID;
        }
        loop_.discardPreparedConfiguration();
    }
    for (uint32_t i = 0; i < validation.diff.added_count; ++i) {
        if (!stage_zone(validation.diff.added[i])) {
            loop_.discardPreparedConfiguration();
            return IRR_CONFIG_INVALID;
        }
        loop_.discardPreparedConfiguration();
    }

    /* Disarm old and new PC/VC scopes without resetting retained policy. */
    for (uint32_t i = 0; i < validation.diff.removed_count; ++i) {
        const irr_config_zone_t *old = findConfigurationZone(
            config_service_.snapshot, validation.diff.removed[i]);
        if (old != nullptr) disarm_scope(*old);
    }
    for (uint32_t i = 0; i < validation.diff.changed_count; ++i) {
        const uint64_t id = validation.diff.changed[i].id;
        const irr_config_zone_t *old = findConfigurationZone(config_service_.snapshot, id);
        const irr_config_zone_t *next = findConfigurationZone(candidate, id);
        if (old != nullptr) disarm_scope(*old);
        if (next != nullptr) disarm_scope(*next);
    }
    for (uint32_t i = 0; i < validation.diff.added_count; ++i) {
        const irr_config_zone_t *next = findConfigurationZone(
            candidate, validation.diff.added[i]);
        if (next != nullptr) disarm_scope(*next);
    }

    /* One WAL rebind covers the whole candidate, never one per zone. */
    if (bound) {
        uint8_t policy[32], digest[32];
        if (controlSuspended() || !loop_.flushCleanPolicy(now_us, policy) ||
            !irr_config_checkpoint_digest(&candidate, clean_qualification_digest_, digest) ||
            irr_operation_store_prepare_rebind(&operation_store_, candidate.revision, digest) !=
                IRR_OPERATION_STORE_OK) {
            loop_.discardPreparedConfiguration();
            return IRR_CONFIG_BUSY;
        }
    }

    uint64_t new_revision = 0;
    status = irr_config_service_import_commit_prepared(&config_service_,
        candidate.zones, count, expected, &new_revision);
    if (status != IRR_CONFIG_OK) {
        /* Existing reconciliation: discard staging and cancel a prepared
         * rebind when the durable pre-import generation is still known. */
        finishConfiguration(status);
        return status;
    }

    /* The generation is durable. Audit the committed revision (or the empty-set
     * reset) before local publication; an append failure fences authority and is
     * reported honestly without rolling back the committed generation. */
    if (operation_store_.journal.media != nullptr) {
        const bool reset = count == 0u;
        const char *event_code = reset ? "reset" : "import";
        if (irr_operation_store_event_append_linked(&operation_store_,
                reset ? IRR_OPERATION_EVENT_CONFIG_RESET
                      : IRR_OPERATION_EVENT_CONFIG_COMMITTED,
                IRR_OPERATION_EVENT_SEVERITY_UNKNOWN,
                IRR_OPERATION_FAULT_SOURCE_OWNER, 0u, event_code,
                (uint8_t)strlen(event_code), new_revision, now_us, nullptr) !=
            IRR_OPERATION_STORE_OK) {
            config_effective_ = false;
            loop_.configuration_authority_ready_ = false;
            loop_.discardPreparedConfiguration();
            for (uint32_t i = 0; i < config_service_.snapshot.count; ++i)
                disarm_scope(config_service_.snapshot.zones[i]);
            if (bound) freezeCleanRun();
            return IRR_CONFIG_IO;
        }
    }

    /* Publish the committed set in one owner step. apply cannot fail; a failed
     * prepare freezes authority before any mixed set can admit work. */
    bool published = true;
    uint32_t index = 0;
    for (; index < validation.diff.removed_count; ++index) {
        if (!loop_.prepareConfiguration(validation.diff.removed[index], nullptr, now_us)) {
            published = false;
            break;
        }
        loop_.applyPreparedConfiguration();
    }
    if (published) for (index = 0; index < validation.diff.changed_count; ++index) {
        if (!stage_zone(validation.diff.changed[index].id)) {
            published = false;
            break;
        }
        loop_.applyPreparedConfiguration();
    }
    if (published) for (index = 0; index < validation.diff.added_count; ++index) {
        if (!stage_zone(validation.diff.added[index])) {
            published = false;
            break;
        }
        loop_.applyPreparedConfiguration();
    }

    config_effective_revision_ = new_revision;
    for (size_t i = 0; i < loop_.count_; ++i)
        loop_.entries_[i].config_revision = static_cast<uint32_t>(new_revision);

    if (published && bound) {
        uint8_t digest[32];
        if (!cleanCheckpointDigest(digest) ||
            irr_operation_store_resolve_rebind(&operation_store_, new_revision, digest) !=
                IRR_OPERATION_STORE_OK)
            published = false;
    }

    if (!published) {
        config_effective_ = false;
        loop_.configuration_authority_ready_ = false;
        loop_.discardPreparedConfiguration();
        for (uint32_t i = 0; i < config_service_.snapshot.count; ++i)
            disarm_scope(config_service_.snapshot.zones[i]);
        if (bound) freezeCleanRun();
        return IRR_CONFIG_IO;
    }
    out_revision = new_revision;
    return IRR_CONFIG_OK;
}

irr_config_status_t CcuRuntime::explainZoneConfiguration(uint64_t zone_id,
    uint64_t expected, irr_time_us now_us, irr_ccu_config_explanation_t &out) const
{
    (void)now_us;
    if (zone_id == 0 || zone_id == UINT64_MAX) return IRR_CONFIG_INVALID;
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    if (expected != config_effective_revision_) return IRR_CONFIG_STALE;
    for (uint32_t i = 0; i < config_service_.snapshot.count; ++i) {
        const auto &zone = config_service_.snapshot.zones[i];
        if (zone.id != zone_id) continue;
        WateringEntry entry;
        if (!projectConfiguration(zone, expected, entry)) return IRR_CONFIG_NOT_READY;
        irr_ccu_config_explanation_t result{};
        result.zone_id = zone_id; result.revision = config_service_.snapshot.revision;
        result.effective_revision = config_effective_revision_; result.zone = zone;
        result.effective_dose_ul = entry.volume_ul;
        result.plant_multiplier = zone.basis == IRR_CONFIG_PER_PLANT ? zone.plant_count : 1u;
        if (zone.policy == IRR_CONFIG_MOISTURE) {
            for (size_t j = 0; j < loop_.count_; ++j) {
                const auto &live = loop_.entries_[j];
                if (live.zone_id != zone_id || live.config_revision != expected ||
                    !live.moisture_enabled) continue;
                const auto &m = loop_.states_[j].moisture;
                if (m.cfg.campaign_max_elapsed_s != zone.moisture.campaign_max_elapsed_s) break;
                if (m.cfg.campaign_max_elapsed_s == 0) { result.elapsed_status = 1; break; }
                /* The existing API represents a civil-time difference, which
                 * cannot truthfully represent the monotonic safety budget. */
                result.elapsed_status = 0;
                break;
            }
        }
        out = result;
        return IRR_CONFIG_OK;
    }
    return IRR_CONFIG_NOT_FOUND;
}

irr_config_status_t CcuRuntime::previewZoneConfiguration(uint64_t zone_id,
    uint64_t expected, irr_time_us now, irr_ccu_policy_preview_t &out) const
{
    out = {};
    out.zone_id = zone_id;
    out.revision = config_service_.snapshot.revision;
    out.effective_revision = config_effective_revision_;
    if (zone_id == 0) return IRR_CONFIG_INVALID;
    if (!configurationReady()) return IRR_CONFIG_NOT_READY;
    if (expected != config_effective_revision_) return IRR_CONFIG_STALE;
    const irr_config_zone_t *zone = nullptr;
    for (uint32_t i = 0; i < config_service_.snapshot.count; ++i)
        if (config_service_.snapshot.zones[i].id == zone_id)
            zone = &config_service_.snapshot.zones[i];
    if (zone == nullptr) return IRR_CONFIG_NOT_FOUND;
    out.policy = zone->policy;
    out.reason = IRR_CCU_PREVIEW_NO_OCCURRENCE;
    if (zone->policy == IRR_CONFIG_OFF) out.reason = IRR_CCU_PREVIEW_OFF;
    else if (zone->policy == IRR_CONFIG_MOISTURE) out.reason = IRR_CCU_PREVIEW_MOISTURE;
    else {
        irr_clock_snapshot_t clock{};
        if (!clockSnapshot(now, clock) || !clock.valid) {
            out.reason = IRR_CCU_PREVIEW_INVALID_CLOCK;
            return IRR_CONFIG_OK;
        }
        const int64_t from = irr_calendar_to_epoch(&clock.local);
        for (size_t i = 0; i < loop_.entryCount(); ++i) {
            if (loop_.entry(i).zone_id != zone_id) continue;
            const auto &scheduler = loop_.states_[i].scheduler;
            if (scheduler.scan_incomplete && from > scheduler.scanned_through_epoch) {
                out.reason = IRR_CCU_PREVIEW_PENDING_SCAN;
                break;
            }
            int64_t occurrence = 0, close = 0;
            if (loop_.nextScheduledOccurrence(i, from, &occurrence, &close)) {
                const int64_t offset = static_cast<int64_t>(clock.fixed_offset_min) * 60;
                if (offset < 0 && close > INT64_MAX + offset) break;
                out.occurrence_utc_epoch_s = occurrence - offset;
                out.window_close_utc_epoch_s = close - offset;
                out.has_occurrence = true;
                out.reason = IRR_CCU_PREVIEW_OCCURRENCE;
            }
            break;
        }
    }
    return IRR_CONFIG_OK;
}

bool CcuRuntime::operationView(irr_operation_id_t id, irr_operation_view_t &out)
{
    return lookupOperation(id, out) == IRR_OPERATION_STORE_OK;
}

bool CcuRuntime::queueSnapshot(irr_time_us now, irr_ccu_queue_snapshot_t &out) const
{
    out = {};
    if (!operation_store_.ready || !operation_store_.identity_seen ||
        !operation_store_.identity_required ||
        !irr_operation_store_identity_valid(&operation_store_.expected_identity)) return false;
    memcpy(out.authority, operation_store_.expected_identity.bytes, sizeof(out.authority));
    out.observed_at_us = now;
    out.monotonic_valid = now >= 0 && now != IRR_TIME_NEVER &&
        (queue_time_domain_valid_ || (!wc_.active() && !wc_.hasQueuedWork()));
    out.clock_generation = clock_.generation;
    out.boot_id = clock_.boot_id;
    out.fixed_offset_min = clock_.fixed_offset_min;
    irr_clock_snapshot_t clock{};
    if (clockSnapshot(now, clock)) {
        out.clock_valid = clock.valid;
    }
    out.run_token = operation_store_.run_guard_id;
    out.effective_revision = effectiveConfigurationRevision();
    out.store_ready = operation_store_.ready;
    out.store_fenced = wc_.storeFenced();
    out.run_owned = operation_store_.run_guard_owned;
    out.run_frozen = clean_frozen_;
    out.run_revoked = run_revoked_ || operation_store_.run_guard_revoked;
    out.control_suspended = controlSuspended();
    out.recovery_required = recoveryRequired();
    out.recovery_commands_pending = recoveryCommandsPending();
    out.durable_live_count = operation_store_.active_count;
    const auto copy = [&](const DeliveryRequest &r, irr_ccu_queue_entry_t &e, uint8_t position, uint8_t phase) {
        e.id = r.operation_id; e.zone_id = r.zone_id;
        e.requested_ul = r.volume_ul; e.pc_serial = r.pc_serial; e.vc_serial = r.vc_serial;
        e.effective_revision = r.expected_config_revision;
        e.outlet = r.valve_index; e.trigger = static_cast<uint8_t>(r.trigger);
        e.position = position; e.phase = phase;
        e.deadline_us = r.deadline; e.not_before_us = r.window_start_us;
        e.window_close_us = r.window_close_us;
        e.civil_open_epoch_s = r.civil_open_epoch_s; e.civil_close_epoch_s = r.civil_close_epoch_s;
        e.deadline_observation_valid = out.monotonic_valid && r.deadline >= 0 && r.deadline != IRR_TIME_NEVER;
        if (e.deadline_observation_valid) {
            e.deadline_reached = now >= r.deadline;
            e.remaining_at_observation_us = e.deadline_reached ? 0 : r.deadline - now;
        }
    };
    out.waiting_count = static_cast<uint32_t>(wc_.pendingCount());
    for (uint32_t i = 0; i < out.waiting_count; ++i)
        copy(*wc_.waitingAt(i), out.waiting[i], static_cast<uint8_t>(i + 1), 0);
    out.active_present = wc_.active() && wc_.phase() != DeliveryPhase::Done;
    if (out.active_present) copy(wc_.current(), out.active, 0, static_cast<uint8_t>(wc_.phase()));
    return true;
}

irr_ccu_cancel_queued_result_t CcuRuntime::cancelQueuedOperation(
    const uint8_t authority[16], uint64_t id, irr_time_us now)
{
    if (!authority || !irr_operation_id_valid(id) || now < 0 || now == IRR_TIME_NEVER ||
        !operation_store_.ready || wc_.storeFenced() || !operation_store_.identity_seen)
        return IRR_CCU_CANCEL_QUEUED_UNAVAILABLE;
    if (memcmp(authority, operation_store_.expected_identity.bytes, 16))
        return IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;

    /* Independently recover using the existing bounded replay workspace, never
     * the live ledger or policy state. Validate the physical tail as well as
     * the retained prefix before appending at the owner's cached head. */
    irr_operation_store_t verified = operation_store_;
    verified.budget = operation_store_.budget ? &budget_workspace_.replay : nullptr;
    (void)irr_operation_store_recover(&verified);
    if (!verified.ready) return verified.status == IRR_OPERATION_STORE_ERR_IDENTITY ?
        IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED : IRR_CCU_CANCEL_QUEUED_UNAVAILABLE;
    if (verified.journal.head != operation_store_.journal.head ||
        verified.journal.next_seq != operation_store_.journal.next_seq ||
        verified.run_guard_id != operation_store_.run_guard_id ||
        verified.next_id != operation_store_.next_id)
        return IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;
    if (verified.budget) {
        const auto &a = *verified.budget;
        const auto &b = *operation_store_.budget;
        if (a.configured != b.configured || a.inventory_seen != b.inventory_seen ||
            a.legacy_seen != b.legacy_seen || a.profile.id != b.profile.id ||
            a.profile.capacity_ul != b.profile.capacity_ul || a.profile.reserve_ul != b.profile.reserve_ul ||
            a.profile.count != b.profile.count || a.ledger.capacity_ul != b.ledger.capacity_ul ||
            a.ledger.reserve_ul != b.ledger.reserve_ul || a.ledger.available_ul != b.ledger.available_ul ||
            a.ledger.lifetime_consumed_ul != b.ledger.lifetime_consumed_ul ||
            a.ledger.high_water_id != b.ledger.high_water_id || a.ledger.now_us != b.ledger.now_us ||
            a.ledger.tank_known != b.ledger.tank_known || a.ledger.uncertain != b.ledger.uncertain)
            return IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;
        for (uint8_t i = 0; i < a.profile.count; ++i)
            if (a.profile.zones[i].zone_id != b.profile.zones[i].zone_id ||
                a.profile.zones[i].rolling_cap_ul != b.profile.zones[i].rolling_cap_ul ||
                a.profile.zones[i].minimum_interval_us != b.profile.zones[i].minimum_interval_us)
                return IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;
        for (size_t i = 0; i < IRR_BUDGET_SLOTS; ++i) {
            const auto &x = a.ledger.entries[i]; const auto &y = b.ledger.entries[i];
            if (x.id != y.id || x.zone_id != y.zone_id || x.reserved_ul != y.reserved_ul ||
                x.charged_ul != y.charged_ul || x.finished_us != y.finished_us ||
                x.dispatched != y.dispatched || x.terminal != y.terminal)
                return IRR_CCU_CANCEL_QUEUED_OWNER_CHANGED;
        }
    }
    const DeliveryRequest *waiting = nullptr;
    for (size_t i = 0; i < wc_.pendingCount(); ++i)
        if (wc_.waitingAt(i)->operation_id == id) waiting = wc_.waitingAt(i);
    if (!waiting) return IRR_CCU_CANCEL_QUEUED_NOT_QUEUED;
    irr_operation_store_entry_t entry{}, live{};
    if (!irr_operation_store_get(&verified, id, &entry) || entry.terminal_committed || entry.dispatch_intent ||
        !irr_operation_store_get(&operation_store_, id, &live) ||
        !irr_operation_request_same_intent(&entry.request, &live.request) ||
        entry.request.expiry_us != live.request.expiry_us ||
        entry.request.window_start_us != live.request.window_start_us ||
        entry.request.window_close_us != live.request.window_close_us ||
        entry.binding.pc_serial != live.binding.pc_serial ||
        entry.binding.vc_serial != live.binding.vc_serial ||
        entry.binding.physical_outlet != live.binding.physical_outlet ||
        entry.view.zone_id != waiting->zone_id || entry.view.requested_ul != waiting->volume_ul)
        return IRR_CCU_CANCEL_QUEUED_UNAVAILABLE;
    if (!wc_.cancelQueuedOperation(id, now)) {
        /* Existing storage-failure fence may require an active safety stop on
         * the next tick. This is not a successful queued cancellation. */
        return IRR_CCU_CANCEL_QUEUED_COMMIT_UNKNOWN;
    }
    return IRR_CCU_CANCEL_QUEUED_COMMITTED;
}

irr_operation_store_status_t CcuRuntime::lookupOperation(irr_operation_id_t id,
    irr_operation_view_t &out)
{
    irr_operation_store_entry_t entry{};
    const auto status = irr_operation_store_find_id(&operation_store_, id, &entry);
    if (status != IRR_OPERATION_STORE_OK) return status;
    out = entry.view;
    return IRR_OPERATION_STORE_OK;
}

irr_operation_store_status_t CcuRuntime::operationHistory(uint16_t offset,
    const uint8_t *generation, irr_operation_page_t &out) const
{
    return irr_operation_query_page(&operation_store_, offset, generation, &out);
}

irr_operation_store_status_t CcuRuntime::acknowledgeFault(uint8_t source,
    uint32_t serial, const char *code, size_t code_len, irr_time_us now_us)
{
    if (code == NULL || code_len == 0u ||
        code_len > IRR_OPERATION_STORE_FAULT_CODE_MAX)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    return irr_operation_store_fault_ack(&operation_store_, source, serial, code,
        static_cast<uint8_t>(code_len), now_us);
}

irr_operation_store_status_t CcuRuntime::listFaultAcks(
    irr_operation_fault_ack_t *out, size_t cap, size_t *out_count) const
{
    return irr_operation_store_fault_ack_list(&operation_store_, out, cap, out_count);
}

irr_operation_store_status_t CcuRuntime::pruneFaultAcks(
    const irr_operation_fault_key_t *observed, size_t count)
{
    return irr_operation_store_fault_ack_prune(&operation_store_, observed, count);
}

irr_operation_store_status_t CcuRuntime::captureSoilCalibration(
    uint32_t sensor_serial, uint16_t dry_permille, uint16_t wet_permille,
    uint16_t gain_permille, int32_t offset_permille, irr_time_us now_us,
    irr_operation_calibration_t &out, bool &unchanged)
{
    unchanged = false;
    return irr_operation_store_capture_soil_calibration(&operation_store_,
        sensor_serial, dry_permille, wet_permille, gain_permille,
        offset_permille, now_us, &out, &unchanged);
}

irr_operation_store_status_t CcuRuntime::captureSoilCalibration(
    uint32_t sensor_serial, uint16_t dry_permille, uint16_t wet_permille,
    uint16_t gain_permille, int32_t offset_permille, irr_time_us now_us,
    irr_operation_calibration_t &out)
{
    bool unchanged = false;
    return captureSoilCalibration(sensor_serial, dry_permille, wet_permille,
        gain_permille, offset_permille, now_us, out, unchanged);
}

irr_operation_store_status_t CcuRuntime::listSoilCalibrations(
    irr_operation_calibration_t *out, size_t cap, size_t *out_count) const
{
    return irr_operation_store_soil_calibration_list(&operation_store_, out,
        cap, out_count);
}

bool CcuRuntime::getSoilCalibration(uint32_t sensor_serial,
    irr_operation_calibration_t &out) const
{
    return irr_operation_store_soil_calibration_get(&operation_store_,
        sensor_serial, &out);
}

irr_operation_store_status_t CcuRuntime::listFaultEvents(bool have_cursor,
    uint64_t cursor, size_t limit, irr_operation_store_event_t *out, size_t cap,
    size_t *out_count, uint64_t *out_next_cursor, size_t *out_retained,
    bool *out_truncated) const
{
    return irr_operation_store_event_list(&operation_store_, have_cursor, cursor,
        limit, out, cap, out_count, out_next_cursor, out_retained, out_truncated);
}

irr_operation_store_status_t CcuRuntime::emitFaultEvents(
    const irr_operation_fault_key_t *observed, size_t count)
{
    return irr_operation_store_fault_events(&operation_store_, observed, count);
}

irr_operation_store_status_t CcuRuntime::startClientOperation(irr_zone_id_t zone_id,
    uint64_t expected_revision, const irr_operation_key_t &key,
    irr_time_us now_us, irr_operation_view_t &out, bool &duplicate)
{
    duplicate = false;
    if (!irr_zone_id_valid(zone_id) || expected_revision > UINT32_MAX ||
        !irr_operation_client_key_valid(&key)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    /* Retry is a read, even when this session is suspended or configuration has
     * changed. The key's original immutable dose is not recomputed from edits. */
    irr_operation_store_entry_t retained{};
    auto status = irr_operation_store_find_key(&operation_store_, &key, &retained);
    if (status == IRR_OPERATION_STORE_OK) {
        if (retained.request.trigger != IRR_OP_TRIGGER_MANUAL ||
            retained.request.zone_id != zone_id ||
            retained.request.expected_config_revision != expected_revision)
            return IRR_OPERATION_STORE_ERR_CONFLICT;
        out = retained.view;
        duplicate = true;
        return IRR_OPERATION_STORE_OK;
    }
    if (status != IRR_OPERATION_STORE_ERR_KEY_NOT_RETAINED) return status;
    if (clean_frozen_ || !configurationReady() || !bootReady(now_us)) return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (expected_revision != config_effective_revision_) return IRR_OPERATION_STORE_ERR_CONFLICT;
    const WateringEntry *entry = nullptr;
    for (size_t i = 0; i < loop_.entryCount(); ++i)
        if (loop_.entry(i).zone_id == zone_id) entry = &loop_.entry(i);
    if (entry == nullptr || now_us < 0 || now_us == IRR_TIME_NEVER)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    /* A client Start uses the manual policy, independent of the automatic
     * trigger policy. An absent or overflowed manual policy blocks Start. */
    const irr_config_zone_t *configured = nullptr;
    for (uint32_t i = 0; i < config_service_.snapshot.count; ++i)
        if (config_service_.snapshot.zones[i].id == zone_id) configured = &config_service_.snapshot.zones[i];
    if (configured == nullptr || configured->enabled == 0u ||
        (line_store_attached_ &&
         !irr_line_store_enabled_serial(&line_store_, configured->pc_serial, configured->outlet)) ||
        configured->manual_dose_ul == 0u ||
        configured->manual_max_runtime_us <= 0 || configured->manual_max_runtime_us >= IRR_TIME_NEVER)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    const uint64_t manual_multiplier = configured->manual_basis == IRR_CONFIG_PER_PLANT
        ? configured->plant_count : 1u;
    if (manual_multiplier == 0u || configured->manual_dose_ul > (UINT64_MAX - 1u) / manual_multiplier)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    const uint64_t manual_volume = configured->manual_dose_ul * manual_multiplier;
    if (manual_volume == 0u || manual_volume > configured->volume_limit_ul)
        return IRR_OPERATION_STORE_ERR_ARGUMENT;
    const auto *pc = cc_.find(entry->pc_serial);
    const auto *vc = entry->vc_serial == 0u ? nullptr : cc_.find(entry->vc_serial);
    if (pc == nullptr || !pc->armed || !sup_.reachable(entry->pc_serial) ||
        (entry->vc_serial != 0u && (vc == nullptr || !vc->armed ||
                                  !sup_.reachable(entry->vc_serial))))
        return IRR_OPERATION_STORE_ERR_SUSPENDED;
    if (wc_.pendingCount() >= wc_.queueCapacity() ||
        operation_store_.active_count >= IRR_OPERATION_STORE_ACTIVE_CAPACITY)
        return IRR_OPERATION_STORE_ERR_QUEUE_FULL;
    DeliveryRequest request;
    request.destination = entry->destination;
    request.zone_id = zone_id;
    request.vc_serial = entry->vc_serial;
    request.pc_serial = entry->pc_serial;
    request.valve_index = entry->valve_index;
    request.volume_ul = manual_volume;
    request.deadline = irr_time_add_us(now_us, configured->manual_max_runtime_us);
    request.pc_permit_us = configured->manual_max_runtime_us;
    request.permit_until_deadline = true;
    request.expected_config_revision = static_cast<uint32_t>(expected_revision);
    request.client_key = key;
    request.derived_window = true;
    int64_t civil_epoch_s = WateringLoop::kCivilEpochUnavailable;
    if (!(clock_store_attached_ && !clock_store_.ready)) {
        irr_calendar_t local;
        if (irr_clock_local_now(&clock_, now_us, &local))
            civil_epoch_s = irr_calendar_to_epoch(&local);
    }
    loop_.admission_civil_epoch_s_ = civil_epoch_s;
    loop_.admission_civil_valid_ = civil_epoch_s >= 0;
    irr_operation_id_t id = IRR_OPERATION_ID_NONE;
    if (!wc_.enqueue(request, now_us, &id))
        return operation_store_.status != IRR_OPERATION_STORE_OK
            ? operation_store_.status : wc_.lastAdmissionStatus();
    for (size_t i = 0; i < loop_.entryCount(); ++i)
        if (loop_.entry(i).zone_id == zone_id && loop_.entry(i).moisture_enabled)
            loop_.states_[i].moisture_pending = id;
    return operationView(id, out) ? IRR_OPERATION_STORE_OK : IRR_OPERATION_STORE_ERR_NOT_FOUND;
}

/**
 * @brief Construct the runtime, coordinators, clock and boot checks.
 */
CcuRuntime::CcuRuntime()
    : sup_(cc_), wc_(cc_, sup_), loop_(cc_, sup_, wc_)
{
    loop_.line_enabled_ctx_ = this;
    loop_.line_enabled_ = [](void *ctx, uint32_t pc_serial, uint8_t line) {
        const auto &owner = *static_cast<const CcuRuntime *>(ctx);
        return !owner.line_store_attached_ || irr_line_store_enabled_serial(&owner.line_store_,
            pc_serial, line);
    };
    irr_clock_init(&clock_);
    /* No medium is attached at construction: admission and irreversible
     * dispatch remain disabled until configureOperationStore() recovers one. */
    irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
    (void)irr_operation_store_set_budget_workspace(&operation_store_, &budget_workspace_);
    (void)irr_operation_store_require_budget(&operation_store_, true);
    (void)irr_operation_store_require_identity(&operation_store_, nullptr);
    (void)irr_operation_store_require_run_guard(&operation_store_);
    wc_.attachOperationStore(&operation_store_);
    /* Dependency-ordered boot checks (S14): identity, config, bus, durable
     * operation store. Storage is its own blocking check so an unconfigured
     * journal cannot hide behind a passing identity check.
     * No deadlines: results legitimately arrive after startup/discovery (F09). */
    boot_.addCheck(IRR_CCU_BOOT_CHECK_IDENTITY, -1, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_CONFIG, IRR_CCU_BOOT_CHECK_IDENTITY, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_BUS, -1, true,
                   BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    IRR_CCU_BOOT_CHECK_IDENTITY, true,
                    BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_RECOVERY, IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    true, BootIntegrityCoordinator::kNoDeadline);
    boot_.addCheck(IRR_CCU_BOOT_CHECK_RUN_GUARD, IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                    true, BootIntegrityCoordinator::kNoDeadline);
    boot_.start();
}

/**
 * @brief Publish the trusted durable storage identity.
 */
bool CcuRuntime::configureStorageIdentity(const irr_operation_store_identity_t &identity)
{
    if (!irr_operation_store_identity_valid(&identity)) return false;
    if (storage_identity_configured_)
        return std::memcmp(storage_identity_.bytes, identity.bytes, sizeof(identity.bytes)) == 0;
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending() ||
        operation_store_.journal.media != nullptr) return false;
    storage_identity_ = identity;
    storage_identity_configured_ = true;
    return true;
}

bool CcuRuntime::configureBudgetProfile(const irr_operation_budget_profile_t &profile,
                                       bool explicit_provision)
{
    if (!irr_operation_budget_profile_valid(&profile)) return false;
    if (budget_profile_configured_) {
        const auto &old = budget_profile_;
        if (old.id != profile.id || old.capacity_ul != profile.capacity_ul ||
            old.reserve_ul != profile.reserve_ul || old.count != profile.count) return false;
        for (uint8_t i = 0; i < old.count; ++i)
            if (old.zones[i].zone_id != profile.zones[i].zone_id ||
                old.zones[i].rolling_cap_ul != profile.zones[i].rolling_cap_ul ||
                old.zones[i].minimum_interval_us != profile.zones[i].minimum_interval_us) return false;
        return true;
    }
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending() ||
        operation_store_.journal.media != nullptr) return false;
    budget_profile_ = profile;
    budget_profile_configured_ = true;
    budget_explicit_provision_ = explicit_provision;
    return true;
}

bool CcuRuntime::budgetSnapshot(irr_budget_t &out) const
{
    return irr_operation_store_budget_snapshot(&operation_store_, &out);
}

bool CcuRuntime::configureCommonMeter(bool qualified)
{
    if (common_meter_configured_) return common_meter_qualified_ == qualified;
    if (operation_store_.journal.media != nullptr || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending()) return false;
    common_meter_configured_ = true;
    common_meter_qualified_ = qualified;
    wc_.common_meter_qualified_ = qualified;
    return true;
}

bool CcuRuntime::configureFlowObservation(irr_time_us quiet_us, irr_time_us max_age_us)
{
    if (operation_store_.journal.media != nullptr || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending()) return false;
    return wc_.configureFlowObservation(quiet_us, max_age_us, wc_.common_meter_qualified_);
}

bool CcuRuntime::budgetProfile(irr_operation_budget_profile_t &out) const
{
    return irr_operation_store_budget_profile(&operation_store_, &out);
}

bool CcuRuntime::budgetReady() const
{
    const auto &projection = budget_workspace_.live;
    return operation_store_.ready && budget_profile_verified_ && projection.configured &&
        projection.inventory_seen && !projection.legacy_seen && !projection.rebase_required &&
        projection.ledger.tank_known && !projection.ledger.uncertain;
}

irr_operation_store_status_t CcuRuntime::reconcileBudgetInventory(uint64_t water_ul,
    irr_time_us now_us, bool explicit_provision)
{
    if (!budget_profile_verified_) return IRR_OPERATION_STORE_ERR_BUDGET_PROFILE;
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending())
        return IRR_OPERATION_STORE_ERR_STATE;
    return irr_operation_store_reconcile_tank(&operation_store_, water_ul, now_us, explicit_provision);
}

/**
 * @brief Attach and recover the durable operation journal.
 */
bool CcuRuntime::configureOperationStore(irr_media_t *media, uint32_t base_off,
                                          uint32_t region_size,
                                          irr_time_us now_us)
{
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending()) return false;
    budget_profile_verified_ = false;
    if (regionsOverlap(media, base_off, region_size, config_service_.journal.media,
            config_service_.journal.base_off, config_service_.journal.region_size) ||
        (clock_store_attached_ && regionsOverlap(media, base_off, region_size,
            clock_store_.journal.media, clock_store_.journal.base_off,
            clock_store_.journal.region_size)) ||
        regionsOverlap(media, base_off, region_size, line_store_.journal.media,
            line_store_.journal.base_off, line_store_.journal.region_size)) {
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
        return false;
    }
    if (operation_store_.run_guard_revoked || operation_store_.run_guard_id != 0u ||
        operation_store_.run_guard_owned) {
        run_revoked_ = true;
    }
    recovery_count_ = 0;
    recovery_context_ = false;
    if (!storage_identity_configured_) {
        irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
        (void)irr_operation_store_set_budget_workspace(&operation_store_, &budget_workspace_);
        (void)irr_operation_store_require_budget(&operation_store_, true);
        (void)irr_operation_store_require_identity(&operation_store_, nullptr);
        (void)irr_operation_store_require_run_guard(&operation_store_);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    if (media == nullptr || region_size == 0u || now_us < 0 ||
        now_us == IRR_TIME_NEVER) {
        /* Fence any previously attached store rather than silently keeping
         * dispatch enabled after a failed reconfiguration. */
        irr_operation_store_init(&operation_store_, nullptr, 0u, 0u);
        (void)irr_operation_store_set_budget_workspace(&operation_store_, &budget_workspace_);
        (void)irr_operation_store_require_budget(&operation_store_, true);
        (void)irr_operation_store_require_identity(&operation_store_, &storage_identity_);
        (void)irr_operation_store_require_run_guard(&operation_store_);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    irr_operation_store_init(&operation_store_, media, base_off, region_size);
    (void)irr_operation_store_set_budget_workspace(&operation_store_, &budget_workspace_);
    (void)irr_operation_store_require_budget(&operation_store_, true);
    irr_operation_store_set_policy_callback(&operation_store_, WateringLoop::policyRecord, &loop_);
    (void)irr_operation_store_require_identity(&operation_store_, &storage_identity_);
    (void)irr_operation_store_require_run_guard(&operation_store_);
    (void)irr_operation_store_recover(&operation_store_);
    if (!operation_store_.ready) {
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    irr_operation_store_run_state_t recovered_run{};
    if (!irr_operation_store_run_state(&operation_store_, &recovered_run)) return false;
    if (recovered_run.closed) {
        /* CLOSED is staged before every write-capable rebase/classification.
         * Diagnostics remain readable even if current qualification mismatches. */
        freezeCleanRun();
        wc_.invalidateQuiescence();
        if (!budget_profile_configured_ ||
            irr_operation_store_configure_budget(&operation_store_, &budget_profile_, false) !=
                IRR_OPERATION_STORE_OK || !loop_.recoverPolicy(now_us)) return false;
        budget_profile_verified_ = true;
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, true, now_us);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !recoveryRequired(), now_us);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, false, now_us);
        return true;
    }
    /* Re-verification cannot prove continuity of mutable media objects. It
     * restores readable facts, never authority from a recovered guard ID. */
    recovery_last_us_ = now_us;
    /* Snapshot before writing classifications: even a failed terminal write
     * must not discard already validated physical targets for safety STOP. */
    const auto remember_target = [this, now_us](const irr_operation_store_entry_t &entry) {
        if (!entry.dispatch_intent || !entry.binding_known ||
            (entry.terminal_committed && !entry.recovery_required)) return;
        for (uint32_t i = 0; i < recovery_count_; ++i)
            if (recovery_targets_[i].id == entry.view.id) return;
        RecoveryTarget &target = recovery_targets_[recovery_count_++];
        target = RecoveryTarget{};
        target.id = entry.view.id;
        target.zone_id = entry.request.zone_id;
        target.binding = entry.binding;
        target.requested_ul = entry.request.requested_volume_ul;
        target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kPcTerminalTimeoutUs);
        if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
    };
    for (const auto &entry : operation_store_.entries) remember_target(entry);
    /* Budget debits outlive the eight-result cache. Retain their physical
     * targets before a rebase/profile write can fail; never invent addresses. */
    for (const auto &debit : budget_workspace_.live.ledger.entries) {
        if (debit.id == IRR_OPERATION_ID_NONE || !debit.dispatched) continue;
        irr_operation_store_entry_t entry{};
        if (irr_operation_store_find_id(&operation_store_, debit.id, &entry) != IRR_OPERATION_STORE_OK)
            return false;
        remember_target(entry);
    }

    if (!budget_profile_configured_ ||
        irr_operation_store_configure_budget(&operation_store_, &budget_profile_,
            budget_explicit_provision_) != IRR_OPERATION_STORE_OK ||
        irr_operation_store_rebase_budget(&operation_store_, now_us) != IRR_OPERATION_STORE_OK ||
        !loop_.recoverPolicy(now_us)) {
        irr_operation_store_suspend_run(&operation_store_);
        boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
        return false;
    }
    budget_profile_verified_ = true;
    if (operation_store_.run_state.rebind_pending) {
        /* A crash may leave either complete config prefix. Restore exclusions
         * first, then durably complete its policy projection without owning it. */
        uint8_t config[32], policy[32];
        const auto &state = operation_store_.run_state;
        if (!cleanCheckpointDigest(config) ||
            !((config_effective_revision_ == state.config_revision &&
               std::memcmp(config, state.bound_config_digest, 32) == 0) ||
              (config_effective_revision_ == state.rebind_revision &&
               std::memcmp(config, state.rebind_digest, 32) == 0)) ||
            !loop_.flushCleanPolicy(now_us, policy) ||
            irr_operation_store_resolve_rebind(&operation_store_, config_effective_revision_, config) !=
                IRR_OPERATION_STORE_OK) return false;
    }

    for (uint32_t i = 0; i < IRR_OPERATION_STORE_SLOTS; i++) {
        const irr_operation_store_entry_t *entry = &operation_store_.entries[i];
        if (entry->view.id == IRR_OPERATION_ID_NONE ||
            entry->terminal_committed) {
            continue;
        }
        irr_operation_result_t result{};
        result.id = entry->view.id;
        result.outcome = entry->dispatch_intent
                             ? IRR_OP_OUTCOME_UNCERTAIN
                             : IRR_OP_OUTCOME_CANCELLED;
        result.rejection = IRR_OP_REJECT_NONE;
        result.isolation_quality = (uint8_t)IRR_ISOLATION_NONE;
        result.finished_us = now_us;
        if (entry->dispatch_intent) {
            /* The journal has no meter or destination evidence, and an
             * interrupted operation may have overrun. Do not substitute the
             * requested volume or zero for unknown volumes. */
            result.common_meter_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            result.estimated_destination_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            result.uncertain_ul = IRR_OPERATION_VOLUME_UNKNOWN;
            /* v1 lacks bindings; v2 retains them but shared-tank reconciliation
             * is still unqualified. Keep the stronger global inhibition until
             * physical state and uncertain water have been reconciled. */
            wc_.inhibitAllDestinations();
        }
        if (irr_operation_store_finish(&operation_store_, &result, nullptr) !=
            IRR_OPERATION_STORE_OK) {
            boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, false, now_us);
            return false;
        }
    }
    if (recoveryRequired()) wc_.inhibitAllDestinations();
    const bool ready = operation_store_.ready;
    boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, ready, now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !recoveryRequired(), now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, !controlSuspended(), now_us);
    return ready;
}

/**
 * @brief Explicit first-run control enable intent.
 */
bool CcuRuntime::beginControlRun(irr_time_us now_us)
{
    if (clean_frozen_ || now_us < 0 || now_us == IRR_TIME_NEVER || run_revoked_ ||
        !budgetReady() ||
        operation_store_.run_guard_revoked || wc_.active() || wc_.hasQueuedWork() ||
        recoveryCommandsPending() || recoveryRequired()) return false;
    if (!controlSuspended()) return true;
    uint8_t digest[32];
    if (config_effective_revision_ != 0 && cleanCheckpointDigest(digest)) {
        irr_operation_store_open_t request{};
        request.explicit_enable_intent = true;
        request.config_revision = config_effective_revision_;
        request.budget_profile_id = budget_profile_.id;
        request.now_us = now_us;
        std::memcpy(request.config_digest, digest, sizeof(digest));
        uint8_t policy[32];
        if (!loop_.flushCleanPolicy(now_us, policy)) return false;
        if (irr_operation_store_open_next_run(&operation_store_, &request, nullptr) !=
            IRR_OPERATION_STORE_OK) return false;
    } else if (irr_operation_store_open_run_guard(&operation_store_, now_us, nullptr) !=
               IRR_OPERATION_STORE_OK) return false;
    return true;
}

bool CcuRuntime::noteFreshSession(const FreshSessionEvidence &evidence)
{
    const bool accepted = wc_.noteFreshSession(evidence);
    if (wc_.quiescence_contradiction_ && !run_revoked_) {
        run_revoked_ = true;
        /* Includes CLOSED: an old clean checkpoint cannot undo this hazard. */
        wc_.abortAll(evidence.sampled_us);
        freezeCleanRun();
    }
    return accepted;
}

bool CcuRuntime::configureCleanQualification(const uint8_t digest[32])
{
    if (digest == nullptr) return false;
    uint8_t any = 0;
    for (size_t i = 0; i < 32; ++i) any |= digest[i];
    if (any == 0) return false;
    if (clean_qualification_configured_)
        return std::memcmp(clean_qualification_digest_, digest, 32) == 0;
    if (operation_store_.run_guard_owned || wc_.active() || wc_.hasQueuedWork()) return false;
    std::memcpy(clean_qualification_digest_, digest, 32);
    clean_qualification_configured_ = true;
    return true;
}

bool CcuRuntime::cleanCheckpointDigest(uint8_t digest[32]) const
{
    if (digest == nullptr || !clean_qualification_configured_ || !configurationReady()) return false;
    return irr_config_checkpoint_digest(&config_service_.snapshot, clean_qualification_digest_, digest);
}

void CcuRuntime::freezeCleanRun()
{
    clean_frozen_ = true;
    wc_.admissions_frozen_ = true;
    loop_.clean_frozen_ = true;
    loop_.setAutomaticAdmissionEnabled(false);
    for (size_t i = 0; i < cc_.count(); ++i) cc_.disarm(cc_.at(i)->serial);
}

CcuRuntime::CleanRunResult CcuRuntime::cleanPredicates(irr_time_us now, bool opening,
    uint64_t &generation, uint8_t &basis)
{
    generation = 0;
    basis = IRR_OPERATION_STORE_QUIESCENCE_STOP_FLOW;
    if (run_revoked_ || operation_store_.run_guard_revoked) return CleanRunResult::Revoked;
    if (!operation_store_.ready) return CleanRunResult::Storage;
    if (wc_.active() || wc_.hasQueuedWork() || operation_store_.active_count != 0 ||
        loop_.pendingPolicy()) return CleanRunResult::Busy;
    if (recoveryCommandsPending() || recoveryRequired()) return CleanRunResult::Recovery;
    if (!configurationReady()) return CleanRunResult::Configuration;
    if (!clean_qualification_configured_) return CleanRunResult::Qualification;
    const auto &budget = budget_workspace_.live;
    if (!budget_profile_verified_ || !budget.configured || !budget.inventory_seen ||
        budget.legacy_seen || (!opening && budget.rebase_required) ||
        !budget.ledger.tank_known || budget.ledger.uncertain) return CleanRunResult::Budget;
    for (const auto &entry : budget.ledger.entries)
        if (entry.id != IRR_OPERATION_ID_NONE && !entry.terminal) return CleanRunResult::Budget;
    for (int destination = 0; destination < kMaxDestinations; ++destination)
        if (wc_.isInhibited(destination)) return CleanRunResult::Hazard;
    irr_clock_snapshot_t clock{};
    if (!clockSnapshot(now, clock) || !clock.valid) return CleanRunResult::Clock;
    for (size_t i = 0; i < boot_.checkCount(); ++i) {
        const auto &check = boot_.check(i);
        if ((check.id == IRR_CCU_BOOT_CHECK_IDENTITY || check.id == IRR_CCU_BOOT_CHECK_BUS) &&
            check.status != CheckStatus::Pass) return CleanRunResult::Readiness;
    }
    size_t scopes = 0;
    for (size_t i = 0; i < cc_.count(); ++i) {
        const auto *pc = cc_.at(i);
        if (pc->retired || pc->role != DeviceRole::Pc) continue;
        if (++scopes > WateringCoordinator::kMaxPcScopes ||
            !addressKnown(cc_, pc->serial, DeviceRole::Pc) || !sup_.reachable(pc->serial))
            return CleanRunResult::Readiness;
        WateringCoordinator::QuiescenceCertificate *found = nullptr;
        for (auto &certificate : wc_.quiescence_)
            if (certificate.session.pc_serial == pc->serial) found = &certificate;
        if (found == nullptr || !found->session.qualified) return CleanRunResult::MissingSession;
        if (now < found->session.sampled_us || now == IRR_TIME_NEVER || now < 0 ||
            now - found->session.sampled_us > wc_.flow_max_age_us_) {
            found->valid = false;
            return CleanRunResult::StaleSession;
        }
        WateringCoordinator::QuiescenceCertificate certificate;
        if (!wc_.quiescenceCertificate(pc->serial, now, certificate)) return CleanRunResult::Quiescence;
        if (certificate.basis == IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP)
            basis = IRR_OPERATION_STORE_QUIESCENCE_BOOTSTRAP;
        if (certificate.session.generation > generation) generation = certificate.session.generation;
    }
    return scopes == 0 ? CleanRunResult::MissingSession : CleanRunResult::Ok;
}

CcuRuntime::CleanRunResult CcuRuntime::closeCleanRun(bool desired, irr_time_us now)
{
    if (wc_.active() || wc_.hasQueuedWork()) return CleanRunResult::Busy;
    if (!operation_store_.run_guard_owned) return CleanRunResult::NotOwned;
    freezeCleanRun();
    loop_.trackPending(now);
    uint64_t generation;
    uint8_t basis;
    auto result = cleanPredicates(now, false, generation, basis);
    if (result != CleanRunResult::Ok) return result;
    irr_operation_store_close_t close{};
    close.desired_enable_on_restart = desired;
    close.run_token = operation_store_.run_guard_id;
    close.operation_id_highwater = operation_store_.next_id - 1;
    close.config_revision = config_effective_revision_;
    close.budget_profile_id = budget_profile_.id;
    close.now_us = now;
    close.quiescence_generation = generation;
    close.quiescence_basis = basis;
    close.policy_count = static_cast<uint32_t>(loop_.entryCount());
    if (!cleanCheckpointDigest(close.config_digest)) return CleanRunResult::Configuration;
    if (!loop_.flushCleanPolicy(now, close.policy_digest)) return CleanRunResult::Storage;
    result = cleanPredicates(now, false, generation, basis);
    uint8_t current[32];
    if (result != CleanRunResult::Ok || generation != close.quiescence_generation ||
        basis != close.quiescence_basis || !cleanCheckpointDigest(current) ||
        std::memcmp(current, close.config_digest, sizeof(current)) != 0)
        return result == CleanRunResult::Ok ? CleanRunResult::Configuration : result;
    if (irr_operation_store_close_run(&operation_store_, &close) != IRR_OPERATION_STORE_OK) {
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
        return CleanRunResult::Storage;
    }
    wc_.invalidateQuiescence();
    for (auto &certificate : wc_.quiescence_) certificate.session.qualified = false;
    return CleanRunResult::Ok;
}

CcuRuntime::CleanRunResult CcuRuntime::recoverIdleRun(uint64_t token,
    uint64_t highwater, irr_time_us now)
{
    irr_operation_store_run_state_t state{};
    if (!irr_operation_store_run_state(&operation_store_, &state)) return CleanRunResult::Storage;
    if (state.revoked || run_revoked_ || operation_store_.run_guard_revoked)
        return CleanRunResult::Revoked;
    if (state.owned || state.guard_version != 2u || token == 0 ||
        token != state.run_token_highwater || highwater != operation_store_.next_id - 1)
        return CleanRunResult::NotOwned;
    uint8_t config[32], policy[32];
    if (!cleanCheckpointDigest(config) || state.config_revision != config_effective_revision_ ||
        std::memcmp(config, state.bound_config_digest, 32) != 0 ||
        !loop_.retainedPolicyDigest(policy)) return CleanRunResult::Configuration;
    if (state.closed) {
        /* Lost response: read back the immutable audit, never mint fresh evidence. */
        if (!state.recovered || state.close.run_token != token ||
            state.close.operation_id_highwater != highwater ||
            state.close.policy_count != loop_.entryCount() ||
            std::memcmp(policy, state.close.policy_digest, 32) != 0 ||
            std::memcmp(config, state.close.config_digest, 32) != 0)
            return CleanRunResult::Configuration;
        freezeCleanRun();
        return CleanRunResult::Ok;
    }
    uint64_t generation;
    uint8_t basis;
    auto result = cleanPredicates(now, true, generation, basis);
    if (result != CleanRunResult::Ok) return result;
    freezeCleanRun();
    irr_operation_store_close_t evidence{};
    evidence.run_token = token;
    evidence.operation_id_highwater = highwater;
    evidence.config_revision = config_effective_revision_;
    evidence.budget_profile_id = budget_profile_.id;
    evidence.now_us = now;
    evidence.quiescence_generation = generation;
    evidence.quiescence_basis = basis;
    evidence.policy_count = static_cast<uint32_t>(loop_.entryCount());
    std::memcpy(evidence.config_digest, config, 32);
    std::memcpy(evidence.policy_digest, policy, 32);
    if (irr_operation_store_recover_run(&operation_store_, &evidence) != IRR_OPERATION_STORE_OK)
        return CleanRunResult::Storage;
    wc_.invalidateQuiescence();
    for (auto &certificate : wc_.quiescence_) certificate.session.qualified = false;
    return CleanRunResult::Ok;
}

CcuRuntime::CleanRunResult CcuRuntime::openCleanRun(bool explicit_enable, irr_time_us now)
{
    irr_operation_store_run_state_t state{};
    if (!irr_operation_store_run_state(&operation_store_, &state)) return CleanRunResult::Storage;
    if (state.owned || (!state.closed && state.run_token_highwater != 0)) return CleanRunResult::NotOwned;
    if (!explicit_enable && (!state.closed || !state.close.desired_enable_on_restart))
        return CleanRunResult::DesiredDisabled;
    uint64_t generation;
    uint8_t basis;
    auto result = cleanPredicates(now, true, generation, basis);
    if (result != CleanRunResult::Ok) return result;
    irr_operation_store_open_t request{};
    request.explicit_enable_intent = true;
    request.config_revision = config_effective_revision_;
    request.budget_profile_id = budget_profile_.id;
    request.now_us = now;
    if (!cleanCheckpointDigest(request.config_digest)) return CleanRunResult::Configuration;
    if (state.closed) {
        uint8_t policy[32];
        if (state.close.config_revision != config_effective_revision_ ||
            state.close.budget_profile_id != budget_profile_.id ||
            std::memcmp(state.close.config_digest, request.config_digest, 32) != 0)
            return CleanRunResult::Configuration;
        if (state.close.policy_count != loop_.entryCount() || !loop_.retainedPolicyDigest(policy) ||
            std::memcmp(state.close.policy_digest, policy, 32) != 0) return CleanRunResult::Configuration;
    } else {
        uint8_t policy[32];
        if (!loop_.flushCleanPolicy(now, policy)) return CleanRunResult::Storage;
    }
    if (irr_operation_store_open_next_run(&operation_store_, &request, nullptr) != IRR_OPERATION_STORE_OK) {
        freezeCleanRun();
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
        return CleanRunResult::Storage;
    }
    for (size_t i = 0; i < cc_.count(); ++i) {
        const auto *device = cc_.at(i);
        if (!device->retired && !cc_.arm(device->serial)) {
            (void)irr_operation_store_suspend_run_durable(&operation_store_, now);
            run_revoked_ = true;
            freezeCleanRun();
            return CleanRunResult::Readiness;
        }
    }
    if (!bootReady(now)) {
        (void)irr_operation_store_suspend_run_durable(&operation_store_, now);
        run_revoked_ = true;
        freezeCleanRun();
        return CleanRunResult::Readiness;
    }
    clean_frozen_ = false;
    wc_.admissions_frozen_ = false;
    loop_.clean_frozen_ = false;
    loop_.setAutomaticAdmissionEnabled(true);
    return CleanRunResult::Ok;
}

/**
 * @brief True while recovery still has commands to attempt.
 */
bool CcuRuntime::recoveryCommandsPending() const
{
    for (uint32_t i = 0; i < recovery_count_; ++i)
        if (recovery_targets_[i].phase != RecoveryPhase::Attempted) return true;
    return false;
}

/**
 * @brief True when a serial maps to a known, unique, correctly-roled address.
 */
bool CcuRuntime::recoveryAddressKnown(uint32_t serial, DeviceRole role) const
{
    return addressKnown(cc_, serial, role);
}

/**
 * @brief Publish a recovery target as the current command context.
 */
void CcuRuntime::recoveryContext(uint32_t index)
{
    const RecoveryTarget &target = recovery_targets_[index];
    recovery_context_ = true;
    recovery_context_index_ = index;
    recovery_order_ = DeliveryRequest{};
    recovery_order_.destination = kNoDestination;
    recovery_order_.zone_id = target.zone_id;
    recovery_order_.operation_id = target.id;
    recovery_order_.pc_serial = target.binding.pc_serial;
    recovery_order_.vc_serial = target.binding.vc_serial;
    recovery_order_.valve_index = target.binding.physical_outlet;
    recovery_order_.volume_ul = target.requested_ul; /* original request, never a receipt */
    recovery_order_.deadline = IRR_TIME_NEVER; /* prior boot's clock is not this clock */
    recovery_order_.pc_permit_us = 0; /* no permission to START/RENEW */
}

/**
 * @brief Match a status message against recovery targets.
 */
bool CcuRuntime::noteRecoveryStatus(uint32_t address, uint8_t message_type,
                                    irr_operation_id_t operation_id, bool settled, bool fault)
{
    bool matched = false;
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        const bool pc = message_type == IRR_MSG_PC_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitStop && operation_id == target.id;
        const bool vc = message_type == IRR_MSG_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitClose;
        uint32_t serial = pc ? target.binding.pc_serial : vc ? target.binding.vc_serial : 0u;
        if (serial == 0u || !recoveryAddressKnown(serial, pc ? DeviceRole::Pc : DeviceRole::Vc))
            continue;
        if (cc_.find(serial)->address != address) continue;
        matched = true;
        if (settled && !fault) target.acknowledged = true;
    }
    return matched;
}

/**
 * @brief Advance recovery STOP/CLOSE attempts for retained targets.
 */
WcCommand CcuRuntime::stepRecovery(irr_time_us now_us)
{
    if (now_us < recovery_last_us_ || now_us == IRR_TIME_NEVER) now_us = recovery_last_us_;
    recovery_last_us_ = now_us;
    /* Give every routable PC its STOP before spending time on valve waits.
     * Unknown inventory never invents an address or blocks other known PCs. */
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        if (target.phase == RecoveryPhase::Stop &&
            recoveryAddressKnown(target.binding.pc_serial, DeviceRole::Pc)) {
            const bool route_expired = now_us >= target.deadline_us;
            recoveryContext(i);
            target.phase = RecoveryPhase::WaitStop;
            target.acknowledged = false;
            /* A newly discovered late route still gets its safety command,
             * but cannot open another full wait window after route expiry. */
            target.deadline_us = route_expired ? now_us :
                irr_time_add_us(now_us, WateringCoordinator::kPcTerminalTimeoutUs);
            if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
            return WcCommand{WcCmdKind::PcStop, target.binding.pc_serial, 0};
        }
    }
    for (uint32_t i = 0; i < recovery_count_; ++i) {
        RecoveryTarget &target = recovery_targets_[i];
        if ((target.phase == RecoveryPhase::Stop && now_us >= target.deadline_us) ||
            (target.phase == RecoveryPhase::WaitStop &&
             (target.acknowledged || now_us >= target.deadline_us))) {
            target.phase = RecoveryPhase::Close;
            target.acknowledged = false;
            target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kVcCloseTimeoutUs);
            if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
        }
        if (target.phase == RecoveryPhase::WaitClose &&
            (target.acknowledged || now_us >= target.deadline_us))
            target.phase = RecoveryPhase::Attempted;
        if (target.phase != RecoveryPhase::Close) continue;
        if (target.binding.vc_serial == 0u) {
            target.phase = RecoveryPhase::Attempted;
        } else if (recoveryAddressKnown(target.binding.vc_serial, DeviceRole::Vc)) {
            const bool route_expired = now_us >= target.deadline_us;
            recoveryContext(i);
            target.phase = route_expired ? RecoveryPhase::Attempted : RecoveryPhase::WaitClose;
            target.acknowledged = false;
            if (!route_expired) {
                target.deadline_us = irr_time_add_us(now_us, WateringCoordinator::kVcCloseTimeoutUs);
                if (target.deadline_us == IRR_TIME_NEVER) target.deadline_us = IRR_TIME_NEVER - 1;
            }
            return WcCommand{WcCmdKind::VcClose, target.binding.vc_serial, 0};
        } else if (now_us >= target.deadline_us) {
            target.phase = RecoveryPhase::Attempted;
        }
    }
    return WcCommand{};
}

/**
 * @brief Record one boot-integrity check result.
 */
void CcuRuntime::recordBootCheck(uint32_t id, bool pass, irr_time_us now_us)
{
    boot_.recordResult(id, pass, now_us);
}

/**
 * @brief Derive live storage/gate checks and finalize readiness.
 */
bool CcuRuntime::bootReady(irr_time_us now_us)
{
    if (config_attached_)
        boot_.recordResult(IRR_CCU_BOOT_CHECK_CONFIG, configurationReady(), now_us);
    /* Derive the storage check from the live store rather than trusting a
     * caller-supplied result: an unrecovered journal must never be reported
     * ready, and a later storage failure must revoke readiness. */
    boot_.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                        operation_store_.ready && budgetReady(), now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !recoveryRequired(), now_us);
    boot_.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, !controlSuspended(), now_us);
    return boot_.finalize(now_us);
}

/**
 * @brief Configure clock authority limits and fixed offset.
 */
bool CcuRuntime::configureClock(irr_time_us max_holdover_us, uint64_t max_error_us,
                                int16_t fixed_offset_min)
{
    irr_clock_authority_t candidate = clock_;
    if (!irr_clock_set_limits(&candidate, max_holdover_us, max_error_us) ||
        !irr_clock_set_fixed_offset(&candidate, fixed_offset_min)) {
        return false;
    }
    if (clock_store_attached_) {
        if (!clock_store_.ready) return false;
        if (candidate.generation != clock_.generation &&
            !irr_clock_store_save(&clock_store_, &candidate)) {
            clock_store_.ready = false;
            return false;
        }
    }
    clock_ = candidate;
    return true;
}

/**
 * @brief Apply a UTC time sample from the given source.
 */
bool CcuRuntime::syncClock(irr_clock_source_t source, const irr_calendar_t &utc,
                           irr_time_us now_us, uint64_t error_us, uint64_t drift_ppm)
{
    irr_clock_authority_t candidate = clock_;
    if (!irr_clock_set_utc(&candidate, source, &utc, now_us, error_us, drift_ppm))
        return false;
    if (clock_store_attached_ && !irr_clock_store_save(&clock_store_, &candidate)) {
        clock_store_.ready = false;
        return false;
    }
    clock_ = candidate;
    return true;
}

/**
 * @brief Attach the optional clock checkpoint region once.
 */
bool CcuRuntime::configureClockStore(irr_media_t *media, uint32_t base_off,
                                     uint32_t region_size)
{
    if (clock_store_attached_ || clock_.generation != 0u || wc_.active() ||
        wc_.hasQueuedWork() || recoveryCommandsPending()) return false;
    clock_store_attached_ = true;
    irr_clock_store_init(&clock_store_, media, base_off, region_size);
    if (regionsOverlap(media, base_off, region_size, operation_store_.journal.media,
            operation_store_.journal.base_off, operation_store_.journal.region_size) ||
        regionsOverlap(media, base_off, region_size, config_service_.journal.media,
            config_service_.journal.base_off, config_service_.journal.region_size) ||
        regionsOverlap(media, base_off, region_size, line_store_.journal.media,
            line_store_.journal.base_off, line_store_.journal.region_size))
        return false;
    bool has_checkpoint = false;
    return irr_clock_store_recover(&clock_store_, &clock_, &has_checkpoint);
}

bool CcuRuntime::configureLineStore(irr_media_t *media, uint32_t base_off, uint32_t region_size)
{
    if (line_store_attached_) return false;
    /* Attachment is sticky and gates future admission, not dispatch. Refuse a
     * late attach while admitted work exists so queued starts cannot bypass a
     * recovered OFF checkpoint. */
    if (wc_.active() || wc_.hasQueuedWork() || recoveryCommandsPending()) return false;
    if (regionsOverlap(media, base_off, region_size, operation_store_.journal.media,
            operation_store_.journal.base_off, operation_store_.journal.region_size) ||
        regionsOverlap(media, base_off, region_size, config_service_.journal.media,
            config_service_.journal.base_off, config_service_.journal.region_size) ||
        (clock_store_attached_ && regionsOverlap(media, base_off, region_size,
            clock_store_.journal.media, clock_store_.journal.base_off,
            clock_store_.journal.region_size)))
        return false;
    line_store_attached_ = true;
    irr_line_store_init(&line_store_, media, base_off, region_size);
    return irr_line_store_recover(&line_store_);
}

bool CcuRuntime::disableLine(uint32_t pc_serial, uint8_t line, irr_time_us now_us)
{
    if (!line_store_attached_ || line >= IRR_LINE_STORE_MAX_LINES ||
        now_us < 0 || now_us == IRR_TIME_NEVER) return false;
    const DeviceRecord *pc = cc_.find(pc_serial);
    if (pc == nullptr || pc->role != DeviceRole::Pc) return false;
    const bool persisted = irr_line_store_disable_serial(&line_store_, pc_serial, line);
    /* A prior or current persistence failure fences admission but must not suppress
     * stop/cancel requests for already admitted work on the affected line. */
    if (wc_.active() && wc_.phase() != DeliveryPhase::Done &&
        wc_.current().pc_serial == pc_serial && wc_.current().valve_index == line &&
        !wc_.stopOperation(wc_.current().operation_id, now_us)) return false;
    /* Cancellation compacts the queue; reverse traversal cannot skip neighbors.
     * A failed commit may fence/drop the queue, so stop immediately on failure. */
    for (size_t q = wc_.pendingCount(); q > 0; --q) {
        const DeliveryRequest *waiting = wc_.waitingAt(q - 1);
        if (waiting != nullptr && waiting->pc_serial == pc_serial &&
            waiting->valve_index == line &&
            !wc_.cancelQueuedOperation(waiting->operation_id, now_us)) return false;
    }
    return persisted;
}

bool CcuRuntime::enableLine(uint32_t pc_serial, uint8_t line)
{
    if (!line_store_attached_ || !line_store_.ready) return false;
    const DeviceRecord *pc = cc_.find(pc_serial);
    if (pc == nullptr || pc->retired || pc->role != DeviceRole::Pc) return false;
    return irr_line_store_enable_serial(&line_store_, pc_serial, line);
}

/**
 * @brief Produce an owner-level clock snapshot.
 */
bool CcuRuntime::clockSnapshot(irr_time_us now_us, irr_clock_snapshot_t &out) const
{
    irr_clock_snapshot_t snapshot;
    if (!irr_clock_snapshot(&clock_, now_us, &snapshot)) return false;
    if (clock_store_attached_ && !clock_store_.ready) {
        snapshot.valid = false;
        snapshot.utc = {};
        snapshot.local = {};
    }
    out = snapshot;
    return true;
}

bool CcuRuntime::readinessSnapshot(irr_time_us now, uint64_t zone_id,
                                  irr_ccu_readiness_t &out) const
{
    if (now < 0 || now == IRR_TIME_NEVER) return false;
    irr_ccu_readiness_t s{};
    s.observed_at_us = now;
    s.readable = true;
    s.store_ready = operation_store_.ready;
    s.store_status = operation_store_.status;
    s.configuration_ready = configurationReady();
    s.effective_revision = config_effective_revision_;
    s.run_owned = operation_store_.run_guard_owned;
    s.run_frozen = clean_frozen_ || wc_.admissions_frozen_;
    s.run_revoked = run_revoked_ || operation_store_.run_guard_revoked;
    s.control_suspended = controlSuspended();
    const auto &budget = budget_workspace_.live;
    s.budget_configured = budget.configured && budget_profile_verified_;
    s.budget_known = budget.configured && budget.ledger.tank_known;
    s.budget_uncertain = budget.ledger.uncertain;
    s.budget_ready = budgetReady();
    s.inventory_seen = budget.inventory_seen;
    s.inventory_ul = budget.ledger.available_ul;
    irr_clock_snapshot_t clock{};
    s.clock_valid = clockSnapshot(now, clock) && clock.valid;
    s.recovery_required = recoveryRequired();
    s.recovery_commands_pending = recoveryCommandsPending();
    s.busy = wc_.active() || wc_.hasQueuedWork();
    s.queued_count = static_cast<uint32_t>(wc_.pendingCount());
    s.queue_capacity = static_cast<uint32_t>(wc_.queueCapacity());
    s.admitted_count = operation_store_.active_count;
    s.admission_capacity = IRR_OPERATION_STORE_ACTIVE_CAPACITY;
    s.queue_has_capacity = s.queued_count < s.queue_capacity &&
        s.admitted_count < s.admission_capacity;
    bool all_inhibited = true;
    for (int d = 0; d < kMaxDestinations; ++d) {
        s.pending_hazards = s.pending_hazards || wc_.isInhibited(d);
        all_inhibited = all_inhibited && wc_.isInhibited(d);
    }

    /* Match bootReady's live derivation and deadline/dependency semantics on a
     * local value only. Never finalize or record checks in the owner on a read. */
    auto checks = boot_;
    if (config_attached_)
        checks.recordResult(IRR_CCU_BOOT_CHECK_CONFIG, s.configuration_ready, now);
    checks.recordResult(IRR_CCU_BOOT_CHECK_OPERATION_STORE, s.store_ready && s.budget_ready, now);
    checks.recordResult(IRR_CCU_BOOT_CHECK_RECOVERY, !s.recovery_required, now);
    checks.recordResult(IRR_CCU_BOOT_CHECK_RUN_GUARD, !s.control_suspended, now);
    s.boot_checks_passed = checks.finalize(now);

    if (!s.store_ready) s.reasons |= IRR_CCU_READINESS_STORE;
    if (!s.configuration_ready) s.reasons |= IRR_CCU_READINESS_CONFIGURATION;
    if (!s.boot_checks_passed) s.reasons |= IRR_CCU_READINESS_BOOT;
    if (!s.run_owned) s.reasons |= IRR_CCU_READINESS_NOT_OWNED;
    if (s.run_frozen) s.reasons |= IRR_CCU_READINESS_FROZEN;
    if (s.run_revoked) s.reasons |= IRR_CCU_READINESS_REVOKED;
    if (s.control_suspended) s.reasons |= IRR_CCU_READINESS_SUSPENDED;
    if (!s.budget_ready) s.reasons |= IRR_CCU_READINESS_BUDGET;
    if (!s.clock_valid) s.reasons |= IRR_CCU_READINESS_CLOCK;
    if (s.recovery_required) s.reasons |= IRR_CCU_READINESS_RECOVERY;
    if (s.recovery_commands_pending) s.reasons |= IRR_CCU_READINESS_RECOVERY_PENDING;
    if (all_inhibited) s.reasons |= IRR_CCU_READINESS_HAZARD;
    if (s.busy) s.reasons |= IRR_CCU_READINESS_BUSY;
    s.global_ready = s.reasons == 0u;

    auto &z = s.selected_zone;
    z.zone_id = zone_id;
    if (zone_id != 0u) {
        const irr_config_zone_t *configured = nullptr;
        for (uint32_t i = 0; i < config_service_.snapshot.count; ++i)
            if (config_service_.snapshot.zones[i].id == zone_id)
                configured = &config_service_.snapshot.zones[i];
        const ZoneBinding *binding = nullptr;
        for (int d = 0; d < kMaxDestinations; ++d) {
            const auto *candidate = cc_.zoneForDestination(d);
            if (candidate != nullptr && candidate->zone_id == zone_id) binding = candidate;
        }
        z.exists = configured != nullptr || binding != nullptr;
        z.commissioned = binding != nullptr &&
            addressKnown(cc_, binding->target.pc_serial, DeviceRole::Pc) &&
            (binding->target.vc_serial == 0u ||
             (addressKnown(cc_, binding->target.vc_serial, DeviceRole::Vc) &&
              cc_.find(binding->target.vc_serial)->destination == binding->destination));
        if (configured != nullptr) {
            WateringEntry projected;
            z.commissioned = z.commissioned &&
                projectConfiguration(*configured, config_effective_revision_, projected);
        }
        const WateringEntry *entry = nullptr;
        for (size_t i = 0; i < loop_.entryCount(); ++i)
            if (loop_.entry(i).zone_id == zone_id) entry = &loop_.entry(i);
        z.enabled = configured != nullptr && configured->policy != IRR_CONFIG_OFF &&
            configured->enabled != 0u &&
            (!line_store_attached_ ||
             irr_line_store_enabled_serial(&line_store_, configured->pc_serial, configured->outlet));
        z.configured = s.configuration_ready && entry != nullptr &&
            entry->config_revision == config_effective_revision_ && entry->volume_ul != 0u &&
            entry->deadline_us > 0 && entry->volume_ul <= entry->volume_limit_ul;
        if (entry != nullptr) {
            const auto *pc = cc_.find(entry->pc_serial);
            const auto *vc = entry->vc_serial == 0u ? nullptr : cc_.find(entry->vc_serial);
            z.armed = pc != nullptr && pc->armed &&
                (entry->vc_serial == 0u || (vc != nullptr && vc->armed));
            z.reachable = sup_.reachable(entry->pc_serial) &&
                (entry->vc_serial == 0u || sup_.reachable(entry->vc_serial));
            if (wc_.isInhibited(entry->destination) || wc_.pcScopeInhibited(entry->pc_serial))
                z.reasons |= IRR_CCU_READINESS_HAZARD;
        }
        if (!z.exists) z.reasons |= IRR_CCU_READINESS_ZONE_MISSING;
        if (!z.commissioned) z.reasons |= IRR_CCU_READINESS_ZONE_UNCOMMISSIONED;
        if (!z.enabled) z.reasons |= IRR_CCU_READINESS_ZONE_DISABLED;
        if (!z.configured) z.reasons |= IRR_CCU_READINESS_ZONE_UNCONFIGURED;
        if (!z.armed) z.reasons |= IRR_CCU_READINESS_ZONE_DISARMED;
        if (!z.reachable) z.reasons |= IRR_CCU_READINESS_ZONE_UNREACHABLE;
    }
    /* Coordinator window/binding, durable capacity, rolling budget and policy
     * barriers have no complete pure dry-run here. Inventory/profile presence
     * also cannot establish live flow, hydraulics or target-driver validity. */
    s.eligibility_complete = false;
    s.admission_eligible = false;
    out = s;
    return true;
}

/**
 * @brief Record a platform reset and invalidate clock context.
 */
void CcuRuntime::noteReset(uint32_t boot_id, irr_clock_reset_reason_t reason)
{
    if (wc_.active() || wc_.hasQueuedWork()) queue_time_domain_valid_ = false;
    wc_.invalidateQuiescence();
    for (auto &certificate : wc_.quiescence_) certificate.session.qualified = false;
    /* An initial platform report on an unclaimed factory asset is not an
     * operator ABORT. Any existing claim/open guard or revocation still fences. */
    if (run_revoked_ || operation_store_.run_guard_revoked ||
        operation_store_.run_guard_owned || operation_store_.run_guard_id != 0u) {
        run_revoked_ = true;
        irr_operation_store_suspend_run(&operation_store_);
    }
    irr_clock_note_reset(&clock_, boot_id, reason);
    /* Invalidation is immediate even when context persistence fails. */
    if (clock_store_attached_ && !irr_clock_store_save(&clock_store_, &clock_))
        clock_store_.ready = false;
}

/**
 * @brief Apply source/role/phase filtering and operation correlation.
 */
bool CcuRuntime::acceptsStatusFrom(uint32_t address, uint8_t message_type,
                                   irr_operation_id_t operation_id) const
{
    if (address < IRR_LINK_ADDR_MIN || address > IRR_LINK_ADDR_MAX) {
        return false;
    }
    if (recovery_context_) {
        const RecoveryTarget &target = recovery_targets_[recovery_context_index_];
        const bool pc = message_type == IRR_MSG_PC_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitStop && operation_id == target.id;
        const bool vc = message_type == IRR_MSG_STATUS_ACK &&
            target.phase == RecoveryPhase::WaitClose;
        uint32_t serial = pc ? target.binding.pc_serial : vc ? target.binding.vc_serial : 0u;
        const DeviceRecord *device = cc_.find(serial);
        return serial != 0u && recoveryAddressKnown(serial, pc ? DeviceRole::Pc : DeviceRole::Vc) &&
            device->address == address;
    }
    const DeliveryRequest &r = wc_.current();
    const DeliveryPhase phase = wc_.phase();
    uint32_t serial = 0;
    DeviceRole role;
    if (message_type == IRR_MSG_STATUS_ACK &&
        (phase == DeliveryPhase::AwaitVcAck || phase == DeliveryPhase::Delivering ||
         phase == DeliveryPhase::StopRequested || phase == DeliveryPhase::Isolating ||
         phase == DeliveryPhase::Aborting || phase == DeliveryPhase::Aborted)) {
        serial = r.vc_serial;
        role = DeviceRole::Vc;
    } else if (message_type == IRR_MSG_PC_STATUS_ACK &&
               (phase == DeliveryPhase::Delivering ||
                phase == DeliveryPhase::StopRequested ||
                phase == DeliveryPhase::Isolating ||
                phase == DeliveryPhase::Aborting ||
                phase == DeliveryPhase::Aborted)) {
        /* PC status is accepted only for the operation it names. An absent or
         * stale ID must never terminate or complete the current operation. */
        if (!irr_operation_id_valid(operation_id) ||
            operation_id != r.operation_id) {
            return false;
        }
        serial = r.pc_serial;
        role = DeviceRole::Pc;
    } else {
        return false;
    }
    const DeviceRecord *device = cc_.find(serial);
    return serial != 0 && device != nullptr && device->role == role &&
           device->address == address;
}

/**
 * @brief Stop the operation identified by @p id.
 */
CcuRuntime::StopOperationResult
CcuRuntime::stopOperation(irr_operation_id_t id, irr_time_us now_us)
{
    /* The coordinator's bool means "accepted" for an active operation and
     * "durably cancelled" for a queued one. Classify the live target before
     * delegating so the two meanings are not conflated by the runtime bridge. */
    const DeliveryPhase phase = wc_.phase();
    const bool active_match =
        phase != DeliveryPhase::Idle && phase != DeliveryPhase::Done &&
        wc_.current().operation_id == id;
    if (!wc_.stopOperation(id, now_us)) {
        return StopOperationResult::Rejected;
    }
    return active_match ? StopOperationResult::ActiveStopAccepted
                        : StopOperationResult::QueuedCancelled;
}

/**
 * @brief Request safety-wide STOP_ALL dispatch.
 */
void CcuRuntime::abortAll(irr_time_us now_us)
{
    run_revoked_ = true;
    /* A request, not a terminal claim: queued cancellations still go through
     * the durable store path and the active stop completes on later steps. */
    wc_.abortAll(now_us);
}

/**
 * @brief Advance the watering loop by one tick.
 */
WcCommand CcuRuntime::step(irr_time_us now_us,
                           const WateringCoordinator::Feedback &fb,
                           MoistureSampleFn moisture_fn, void *moisture_ctx)
{
    loop_.trackPending(now_us);
    if (recoveryCommandsPending()) {
        wc_.stopForSafety(now_us);
        if (!wc_.active()) return stepRecovery(now_us);
    }
    recovery_context_ = false;
    /* Readiness gates admission, not stop/isolation of an active delivery. */
    if (!bootReady(now_us)) {
        wc_.stopForSafety(now_us); /* queued admissions also need cancellation */
        return wc_.step(now_us, fb);
    }
    int64_t epoch_s = WateringLoop::kCivilEpochUnavailable;
    if (!(clock_store_attached_ && !clock_store_.ready)) {
        irr_calendar_t local;
        if (irr_clock_local_now(&clock_, now_us, &local))
            epoch_s = irr_calendar_to_epoch(&local);
    }
    /* The explicit unavailable marker is forwarded, never a monotonic or
     * boot-uptime substitute. The loop still permits zones without an elapsed
     * cap; schedule windows remain closed and cap-enabled campaigns do not dose. */
    return loop_.step(now_us, epoch_s, fb, moisture_fn, moisture_ctx);
}

} // namespace wc
} // namespace irr

/* ---- C bridge: single static instance, no heap ---- */

/* Single static runtime instance behind the C bridge. */
static irr::wc::CcuRuntime g_ccu_runtime;

/* Reject timestamps that cannot fit the signed monotonic domain. Safety STOP
 * uses the last valid instant instead of failing, so an invalid caller time
 * cannot suppress an abort or make a queued cancellation non-durable. */
/**
 * @brief True when a caller timestamp fits the signed monotonic domain.
 * @param now_us  Caller timestamp.
 * @return        true when representable.
 */
static bool ccu_bridge_time_valid(uint64_t now_us)
{
    return now_us < (uint64_t)IRR_TIME_NEVER;
}

/**
 * @brief Clamp a caller timestamp to the last valid monotonic instant.
 * @param now_us  Caller timestamp.
 * @return        Valid monotonic instant.
 */
static irr_time_us ccu_bridge_safe_now(uint64_t now_us)
{
    return ccu_bridge_time_valid(now_us)
               ? (irr_time_us)now_us
               : (irr_time_us)(IRR_TIME_NEVER - 1);
}

extern "C" {

/**
 * @brief Opaque runtime instance pointer.
 */
void *irr_ccu_runtime_instance(void)
{
    return &g_ccu_runtime;
}

/**
 * @brief Record a boot-integrity check result.
 */
void irr_ccu_runtime_record_boot(uint32_t id, bool pass, uint64_t now_us)
{
    g_ccu_runtime.recordBootCheck(id, pass, (irr_time_us)now_us);
}

/**
 * @brief Finalize and report boot readiness.
 */
bool irr_ccu_runtime_boot_ready(uint64_t now_us)
{
    return g_ccu_runtime.bootReady((irr_time_us)now_us);
}

/**
 * @brief Request an operation-scoped stop.
 */
int irr_ccu_runtime_stop_operation(uint64_t operation_id, uint64_t now_us)
{
    if (!ccu_bridge_time_valid(now_us)) {
        /* Do not narrow an out-of-domain timestamp or touch queue state. */
        return IRR_CCU_STOP_REJECTED;
    }
    switch (g_ccu_runtime.stopOperation((irr_operation_id_t)operation_id,
                                        (irr_time_us)now_us)) {
    case irr::wc::CcuRuntime::StopOperationResult::ActiveStopAccepted:
        return IRR_CCU_STOP_ACTIVE_ACCEPTED;
    case irr::wc::CcuRuntime::StopOperationResult::QueuedCancelled:
        return IRR_CCU_STOP_QUEUED_CANCELLED;
    case irr::wc::CcuRuntime::StopOperationResult::Rejected:
    default:
        return IRR_CCU_STOP_REJECTED;
    }
}

/**
 * @brief Request safety-wide STOP_ALL, clamping invalid timestamps.
 */
void irr_ccu_runtime_abort_all(uint64_t now_us)
{
    /* Safety path: an invalid timestamp is clamped, never treated as a reason
     * to leave active work running or queued work eligible. */
    g_ccu_runtime.abortAll(ccu_bridge_safe_now(now_us));
}

/**
 * @brief Add a discovered device to the inventory.
 */
int irr_ccu_runtime_add_device(uint32_t serial, int role, uint32_t address)
{
    if (serial == 0 || (role != 0 && role != 1) ||
        address < IRR_LINK_ADDR_MIN || address > IRR_LINK_ADDR_MAX) {
        return 0;
    }
    irr::wc::DeviceRole r = (role == 1) ? irr::wc::DeviceRole::Pc
                                        : irr::wc::DeviceRole::Vc;
    return g_ccu_runtime.commissioning().addDevice(serial, r, address) ? 1 : 0;
}

/**
 * @brief Bind a device to a destination.
 */
int irr_ccu_runtime_bind_destination(uint32_t serial, int destination)
{
    return g_ccu_runtime.commissioning().bindDestination(serial, destination)
               ? 1
               : 0;
}

/**
 * @brief Arm a commissioned device.
 */
int irr_ccu_runtime_arm(uint32_t serial)
{
    return g_ccu_runtime.commissioning().arm(serial) ? 1 : 0;
}

/**
 * @brief Report link state for a device.
 */
int irr_ccu_runtime_note_link(uint32_t serial, int up, uint64_t now_us)
{
    g_ccu_runtime.supervisor().noteLink(serial, up != 0, (irr_time_us)now_us);
    return 1;
}

/**
 * @brief Look up a commissioned device's bus address.
 */
uint32_t irr_ccu_runtime_address(uint32_t serial)
{
    irr::wc::DeviceRecord *d = g_ccu_runtime.commissioning().find(serial);
    return (d != nullptr) ? d->address : 0u;
}

/**
 * @brief Check whether a status message may be accepted.
 */
bool irr_ccu_runtime_accepts_status_from(uint32_t address, uint8_t message_type,
                                         uint64_t operation_id)
{
    return g_ccu_runtime.acceptsStatusFrom(
        address, message_type, (irr_operation_id_t)operation_id);
}

/**
 * @brief Configure clock authority limits and offset.
 */
bool irr_ccu_runtime_configure_clock(int64_t max_holdover_us, uint64_t max_error_us,
                                    int16_t fixed_offset_min)
{
    return g_ccu_runtime.configureClock(max_holdover_us, max_error_us, fixed_offset_min);
}

/**
 * @brief Apply a UTC time sample.
 */
bool irr_ccu_runtime_sync_clock(int source, const irr_calendar_t *utc,
                               uint64_t now_us, uint64_t error_us, uint64_t drift_ppm)
{
    if (utc == nullptr || now_us >= static_cast<uint64_t>(IRR_TIME_NEVER) ||
        (source != IRR_CLOCK_SRC_RTC && source != IRR_CLOCK_SRC_NTP &&
         source != IRR_CLOCK_SRC_MANUAL)) {
        return false;
    }
    return g_ccu_runtime.syncClock(static_cast<irr_clock_source_t>(source), *utc,
                                  static_cast<irr_time_us>(now_us), error_us, drift_ppm);
}

/**
 * @brief Record a platform reset.
 */
void irr_ccu_runtime_note_reset(uint32_t boot_id, int reason)
{
    irr_clock_reset_reason_t reset = IRR_CLOCK_RST_UNKNOWN;
    if (reason >= IRR_CLOCK_RST_UNKNOWN && reason <= IRR_CLOCK_RST_SOFTWARE)
        reset = static_cast<irr_clock_reset_reason_t>(reason);
    g_ccu_runtime.noteReset(boot_id, reset);
}

/**
 * @brief Produce an owner-level clock snapshot.
 */
bool irr_ccu_runtime_clock_snapshot(uint64_t now_us, irr_clock_snapshot_t *out)
{
    return out != nullptr && ccu_bridge_time_valid(now_us) &&
           g_ccu_runtime.clockSnapshot(static_cast<irr_time_us>(now_us), *out);
}

bool irr_ccu_runtime_readiness_snapshot(uint64_t now_us, uint64_t zone_id,
                                       irr_ccu_readiness_t *out)
{
    return out != nullptr && ccu_bridge_time_valid(now_us) &&
        g_ccu_runtime.readinessSnapshot(static_cast<irr_time_us>(now_us), zone_id, *out);
}

bool irr_ccu_runtime_queue_snapshot(uint64_t now_us, irr_ccu_queue_snapshot_t *out)
{
    if (!out) return false;
    return g_ccu_runtime.queueSnapshot(now_us >= static_cast<uint64_t>(IRR_TIME_NEVER) ?
        IRR_TIME_NEVER : static_cast<irr_time_us>(now_us), *out);
}

irr_ccu_cancel_queued_result_t irr_ccu_runtime_cancel_queued(
    const uint8_t authority[16], uint64_t id, uint64_t now_us)
{
    if (now_us >= static_cast<uint64_t>(IRR_TIME_NEVER)) return IRR_CCU_CANCEL_QUEUED_UNAVAILABLE;
    return g_ccu_runtime.cancelQueuedOperation(authority, id, static_cast<irr_time_us>(now_us));
}

/**
 * @brief Attach the optional clock checkpoint region.
 */
bool irr_ccu_runtime_configure_clock_store(irr_media_t *media, uint32_t base_off,
                                           uint32_t region_size)
{
    return g_ccu_runtime.configureClockStore(media, base_off, region_size);
}

/**
 * @brief True when the clock store is attached and ready.
 */
bool irr_ccu_runtime_clock_store_ready(void)
{
    return g_ccu_runtime.clockStoreReady();
}

/**
 * @brief Attach the durable operation journal.
 */
bool irr_ccu_runtime_configure_operation_store(irr_media_t *media,
                                               uint32_t base_off,
                                               uint32_t region_size,
                                               uint64_t now_us)
{
    if (now_us >= static_cast<uint64_t>(IRR_TIME_NEVER)) {
        return g_ccu_runtime.configureOperationStore(media, base_off, region_size, IRR_TIME_NEVER);
    }
    return g_ccu_runtime.configureOperationStore(
        media, base_off, region_size, static_cast<irr_time_us>(now_us));
}

/**
 * @brief Publish the trusted storage identity.
 */
bool irr_ccu_runtime_configure_storage_identity(const uint8_t *identity, size_t len)
{
    if (identity == nullptr || len != IRR_OPERATION_STORE_IDENTITY_BYTES) return false;
    irr_operation_store_identity_t supplied;
    std::memcpy(supplied.bytes, identity, sizeof(supplied.bytes));
    return g_ccu_runtime.configureStorageIdentity(supplied);
}

/**
 * @brief True when the durable operation store is available.
 */
bool irr_ccu_runtime_operation_store_ready(void)
{
    return g_ccu_runtime.operationStoreReady();
}

/**
 * @brief Explicit first-run control enable intent.
 */
bool irr_ccu_runtime_begin_control_run(uint64_t now_us)
{
    return ccu_bridge_time_valid(now_us) && g_ccu_runtime.beginControlRun((irr_time_us)now_us);
}

/**
 * @brief True when control is suspended.
 */
bool irr_ccu_runtime_control_suspended(void)
{
    return g_ccu_runtime.controlSuspended();
}

/**
 * @brief True when interrupted work requires recovery.
 */
bool irr_ccu_runtime_recovery_required(void)
{
    return g_ccu_runtime.recoveryRequired();
}

/**
 * @brief Report a recovery-target status.
 */
bool irr_ccu_runtime_note_recovery_status(uint32_t address, uint8_t message_type,
                                          uint64_t operation_id, bool settled, bool fault)
{
    return g_ccu_runtime.noteRecoveryStatus(address, message_type,
                                            operation_id, settled, fault);
}

/**
 * @brief Advance the runtime by one tick and report the bus command.
 */
int irr_ccu_runtime_tick(uint64_t now_us,
                         bool vc_open_ack, bool vc_closed_ack,
                         bool pc_terminal, bool pc_fault,
                         bool pc_dose_complete,
                         uint64_t pc_dose_ul, uint8_t pc_dose_validity,
                         uint32_t *serial, uint64_t *lease_us,
                         irr_ccu_order_t *order)
{
    irr::wc::WateringCoordinator::Feedback fb;
    fb.vc_open_ack = vc_open_ack;
    fb.vc_closed_ack = vc_closed_ack;
    fb.pc_terminal = pc_terminal;
    fb.pc_fault = pc_fault;
    fb.pc_dose_complete = pc_dose_complete;
    fb.pc_dose_ul = pc_dose_ul;
    fb.pc_dose_validity = (pc_dose_validity <= (uint8_t)IRR_VALIDITY_UNKNOWN)
                              ? (irr_validity_t)pc_dose_validity
                              : IRR_VALIDITY_INVALID;

    irr::wc::WcCommand cmd =
        g_ccu_runtime.step((irr_time_us)now_us, fb, nullptr, nullptr);

    if (serial != NULL) {
        *serial = cmd.serial;
    }
    if (lease_us != NULL) {
        *lease_us = (uint64_t)cmd.lease_us;
    }
    if (order != NULL) {
        const irr::wc::DeliveryRequest &r = g_ccu_runtime.commandRequest();
        order->valve_index = r.valve_index;
        order->volume_ul = r.volume_ul;
        order->operation_id = (uint64_t)r.operation_id;
        order->deadline_us = (int64_t)r.deadline;
        order->permit_us = r.pc_permit_us > 0
            ? irr_time_add_us(ccu_bridge_safe_now(now_us), r.pc_permit_us) : 0;
        order->renewal_seq = cmd.renewal_seq;
    }

    switch (cmd.kind) {
    case irr::wc::WcCmdKind::VcOpen:
        return IRR_CCU_WC_VCOPEN;
    case irr::wc::WcCmdKind::VcClose:
        return IRR_CCU_WC_VCCLOSE;
    case irr::wc::WcCmdKind::VcRenew:
        return IRR_CCU_WC_VCRENEW;
    case irr::wc::WcCmdKind::PcStart:
        return IRR_CCU_WC_PCSTART;
    case irr::wc::WcCmdKind::PcStop:
        return IRR_CCU_WC_PCSTOP;
    case irr::wc::WcCmdKind::PcRenew:
        return IRR_CCU_WC_PCRENEW;
    case irr::wc::WcCmdKind::None:
    default:
        return IRR_CCU_WC_NONE;
    }
}

} // extern "C"

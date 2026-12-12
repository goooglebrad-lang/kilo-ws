#include "apps/control_owner.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/wc/api/configuration_api.h"
#include "hal/host/paged_file_media.h"
#include "hal/include/hal.h"
#include "shared/comm/json.h"
#include "shared/comm/link.h"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace irr { namespace host {
namespace {
constexpr size_t kProfileLimit = 32768;
struct Device { uint32_t serial = 0, address = 0; wc::DeviceRole role{}; };
struct Binding {
    uint64_t id = 0, volume = 0, runtime = 0;
    uint64_t rolling_cap = 0, minimum_interval = 0;
    uint32_t pc = 0, vc = 0, soil = 0;
    int destination = 0;
    uint8_t outlet = 0, plants = 0;
    irr_network_type_t network{};
};
struct Profile {
    irr_operation_store_identity_t identity{};
    uint64_t budget_id = 0, capacity = 0, reserve = 0, initial_water = 0;
    uint32_t config = 0, operations = 0, clock = 0;
    uint64_t holdover = 0, error = 0, sample_error = 0, drift = 0;
    uint64_t flow_quiet = 0, flow_max_age = 0;
    bool flow_present = false, meter_qualified = false;
    bool model_session_qualified = false;
    int16_t offset = 0;
    std::vector<Device> devices;
    std::vector<Binding> zones;
};

// Container helpers restore the reader's parent separator state explicitly.
template<class F> bool object(irr_json_reader_t &r, const char *const *names,
                              size_t count, F field, bool root = false, uint64_t optional = 0)
{
    const bool member = r.first_member, item = r.first_item;
    if (!irr_json_begin_object(&r)) return false;
    uint64_t seen = 0;
    char key[48];
    while (irr_json_next_key(&r, key, sizeof key)) {
        size_t i = 0;
        while (i < count && std::strcmp(key, names[i]) != 0) ++i;
        if (i == count || (seen & (uint64_t(1) << i)) || !field(i)) return false;
        seen |= uint64_t(1) << i;
    }
    bool ok = (seen | optional) == ((uint64_t(1) << count) - 1) &&
        (root ? irr_json_end_object(&r) : irr_json_end_object_value(&r));
    r.first_member = member; r.first_item = item;
    return ok;
}
template<class F> bool array(irr_json_reader_t &r, size_t limit, F element)
{
    const bool member = r.first_member, item = r.first_item;
    if (!irr_json_begin_array(&r)) return false;
    size_t n = 0;
    while (irr_json_array_next(&r)) if (++n > limit || !element()) return false;
    bool ok = n != 0 && irr_json_end_array(&r);
    r.first_member = member; r.first_item = item;
    return ok;
}
bool text(irr_json_reader_t &r, const char *expected)
{
    char value[48];
    return irr_json_read_string(&r, value, sizeof value) && !std::strcmp(value, expected);
}
bool decimal(irr_json_reader_t &r, uint64_t &out, uint64_t maximum = UINT64_MAX)
{
    char value[21];
    if (!irr_json_read_string(&r, value, sizeof value) || !value[0] ||
        (value[0] == '0' && value[1])) return false;
    uint64_t n = 0;
    for (const char *p = value; *p; ++p) {
        if (*p < '0' || *p > '9' || n > (maximum - unsigned(*p - '0')) / 10)
            return false;
        n = n * 10 + unsigned(*p - '0');
    }
    out = n;
    return true;
}
bool number(irr_json_reader_t &r, int64_t low, int64_t high, int64_t &out)
{
    // The shared integer reader accepts leading zeroes, so enforce JSON grammar here.
    const char *p = r.p;
    while (p < r.end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    if (p < r.end && *p == '-') ++p;
    if (p + 1 < r.end && *p == '0' && p[1] >= '0' && p[1] <= '9') return false;
    return irr_json_read_int(&r, &out) && out >= low && out <= high;
}
bool parse(const char *bytes, size_t size, Profile &p)
{
    // This schema contains only ASCII identifiers/enums/decimal strings. No
    // escapes are needed; rejecting them also excludes embedded decoded NULs.
    for (size_t i = 0; i < size; ++i)
        if (bytes[i] == '\\' || static_cast<unsigned char>(bytes[i]) >= 128) return false;
    irr_json_reader_t r;
    irr_json_reader_init(&r, bytes, size);
    const char *const keys[] = {"schema", "model", "operation_identity", "config_bytes",
        "operation_bytes", "clock_bytes", "devices", "zones", "clock", "test_commissioning", "budget",
        "flow_observation", "clean_model_session_qualified"};
    return object(r, keys, 13, [&](size_t k) {
        int64_t n = 0;
        if (k == 0) return number(r, 2, 2, n);
        if (k == 1) return text(r, "host-fram");
        if (k == 2) {
            char hex[33];
            if (!irr_json_read_string(&r, hex, sizeof hex) || std::strlen(hex) != 32) return false;
            for (size_t i = 0; i < 32; ++i) {
                unsigned v;
                if (hex[i] >= '0' && hex[i] <= '9') v = hex[i] - '0';
                else if (hex[i] >= 'a' && hex[i] <= 'f') v = hex[i] - 'a' + 10;
                else if (hex[i] >= 'A' && hex[i] <= 'F') v = hex[i] - 'A' + 10;
                else return false;
                p.identity.bytes[i / 2] |= uint8_t(v << (i % 2 ? 0 : 4));
            }
            return irr_operation_store_identity_valid(&p.identity);
        }
        if (k >= 3 && k <= 5) {
            if (!number(r, k == 5 ? 0 : 4096, UINT32_MAX, n)) return false;
            (k == 3 ? p.config : k == 4 ? p.operations : p.clock) = uint32_t(n);
            return k != 5 || n == 0 || n >= 4096;
        }
        if (k == 6) return array(r, 33, [&]() {
            Device d;
            const char *const fields[] = {"role", "serial", "address"};
            if (!object(r, fields, 3, [&](size_t f) {
                if (f == 0) {
                    char role[4];
                    if (!irr_json_read_string(&r, role, sizeof role)) return false;
                    if (!std::strcmp(role, "pc")) d.role = wc::DeviceRole::Pc;
                    else if (!std::strcmp(role, "vc")) d.role = wc::DeviceRole::Vc;
                    else return false;
                    return true;
                }
                if (!number(r, 1, UINT32_MAX, n)) return false;
                if (f == 2 && (n < IRR_LINK_ADDR_MIN || n > IRR_LINK_ADDR_MAX)) return false;
                (f == 1 ? d.serial : d.address) = uint32_t(n);
                return true;
            })) return false;
            p.devices.push_back(d); return true;
        });
        if (k == 7) return array(r, IRR_CONFIG_SERVICE_MAX_ZONES, [&]() {
            Binding b;
            const char *const fields[] = {"zone_id", "destination", "pc_serial", "vc_serial",
                "outlet", "network", "soil_serial", "max_plants", "volume_limit_ul", "max_runtime_us",
                "rolling_cap_ul", "minimum_interval_us"};
            if (!object(r, fields, 12, [&](size_t f) {
                if (f == 0) return decimal(r, b.id, UINT64_MAX - 1) && b.id != 0;
                if (f == 8) return decimal(r, b.volume, UINT64_MAX - 1) && b.volume != 0;
                if (f == 9) return decimal(r, b.runtime, INT64_MAX - 1) && b.runtime != 0;
                if (f == 10) return decimal(r, b.rolling_cap, UINT64_MAX - 1) && b.rolling_cap != 0;
                if (f == 11) return decimal(r, b.minimum_interval, IRR_BUDGET_DAY_US);
                if (f == 5) {
                    char network[12];
                    if (!irr_json_read_string(&r, network, sizeof network)) return false;
                    if (!std::strcmp(network, "linear")) b.network = IRR_NETWORK_TRUNK;
                    else if (!std::strcmp(network, "pyramid")) b.network = IRR_NETWORK_PYRAMID;
                    else return false;
                    return true;
                }
                int64_t max = f == 1 ? 35 : f == 4 ? 3 : f == 7 ? 255 : UINT32_MAX;
                if (!number(r, f == 2 || f == 7 ? 1 : 0, max, n)) return false;
                switch (f) {
                case 1: b.destination = int(n); break;
                case 2: b.pc = uint32_t(n); break;
                case 3: b.vc = uint32_t(n); break;
                case 4: b.outlet = uint8_t(n); break;
                case 6: b.soil = uint32_t(n); break;
                case 7: b.plants = uint8_t(n); break;
                }
                return true;
            })) return false;
            p.zones.push_back(b); return true;
        });
        if (k == 8) {
            const char *const fields[] = {"source", "max_holdover_us", "max_error_us",
                "sample_error_us", "drift_ppm", "offset_min"};
            return object(r, fields, 6, [&](size_t f) {
                if (f == 0) return text(r, "host-system");
                if (f == 5) {
                    if (!number(r, -1439, 1439, n)) return false;
                    p.offset = int16_t(n); return true;
                }
                uint64_t &v = f == 1 ? p.holdover : f == 2 ? p.error : f == 3 ? p.sample_error : p.drift;
                return decimal(r, v, f == 1 ? uint64_t(INT64_MAX - 1) : UINT64_MAX - 1);
            });
        }
        if (k == 9) {
            bool qualified = false;
            return irr_json_read_bool(&r, &qualified) && qualified;
        }
        if (k == 11) {
            p.flow_present = true;
            const char *const fields[] = {"meter_qualified", "quiet_us", "max_age_us"};
            return object(r, fields, 3, [&](size_t f) {
                if (f == 0) return irr_json_read_bool(&r, &p.meter_qualified);
                uint64_t &value = f == 1 ? p.flow_quiet : p.flow_max_age;
                return decimal(r, value, INT64_MAX - 1) && value != 0;
            });
        }
        if (k == 12) return irr_json_read_bool(&r, &p.model_session_qualified);
        const char *const fields[] = {"profile_id", "capacity_ul", "reserve_ul", "initial_inventory_ul"};
        return object(r, fields, 4, [&](size_t f) {
            uint64_t &value = f == 0 ? p.budget_id : f == 1 ? p.capacity : f == 2 ? p.reserve : p.initial_water;
            return decimal(r, value, UINT64_MAX - 1) && (f > 1 || value != 0);
        });
    }, true, (uint64_t(1) << 11) | (uint64_t(1) << 12));
}
bool qualify(const Profile &p)
{
    size_t pc_count = 0;
    for (size_t i = 0; i < p.devices.size(); ++i) {
        if (p.devices[i].role == wc::DeviceRole::Pc) ++pc_count;
        for (size_t j = 0; j < i; ++j)
            if (p.devices[i].serial == p.devices[j].serial || p.devices[i].address == p.devices[j].address)
                return false;
    }
    if (pc_count != 1 || p.devices.size() - pc_count > 32 || p.sample_error > p.error ||
        p.reserve >= p.capacity || p.initial_water > p.capacity) return false;
    if (p.flow_present && p.flow_quiet >= uint64_t(IRR_TIME_NEVER) - p.flow_max_age)
        return false;
    if (p.model_session_qualified && (!p.flow_present || !p.meter_qualified)) return false;
    auto device = [&](uint32_t serial, wc::DeviceRole role) {
        for (const auto &d : p.devices) if (d.serial == serial) return d.role == role;
        return false;
    };
    for (size_t i = 0; i < p.zones.size(); ++i) {
        const auto &b = p.zones[i];
        if (!device(b.pc, wc::DeviceRole::Pc) || (b.vc && !device(b.vc, wc::DeviceRole::Vc)) ||
            (b.soil && !device(b.soil, wc::DeviceRole::Vc)) ||
            (b.network == IRR_NETWORK_TRUNK && !b.vc) ||
            (b.network == IRR_NETWORK_PYRAMID && (b.plants & (b.plants - 1)))) return false;
        for (size_t j = 0; j < i; ++j) {
            const auto &a = p.zones[j];
            if (a.id == b.id || a.destination == b.destination || (b.vc && a.vc == b.vc) ||
                (a.pc == b.pc && a.outlet == b.outlet &&
                 (!a.vc || !b.vc || a.network != b.network))) return false;
        }
    }
    return true;
}
bool qualificationDigest(const Profile &p, uint8_t out[32])
{
    irr_sha256_ctx_t hash;
    static const uint8_t domain[] = {'I','R','R','-','H','O','S','T','-','Q',1};
    if (!irr_sha256_init(&hash) || !irr_sha256_update(&hash, domain, sizeof(domain)) ||
        !irr_sha256_update(&hash, p.identity.bytes, sizeof(p.identity.bytes))) return false;
    const auto number = [&](uint64_t value) {
        uint8_t bytes[8];
        for (unsigned i = 0; i < 8; ++i) bytes[i] = uint8_t(value >> (8u * i));
        return irr_sha256_update(&hash, bytes, sizeof(bytes));
    };
    // Initial inventory is a provisioning input, not a repeated startup fact.
    if (!number(p.config) || !number(p.operations) || !number(p.clock) ||
        !number(p.budget_id) || !number(p.capacity) || !number(p.reserve) ||
        !number(p.holdover) || !number(p.error) || !number(p.sample_error) ||
        !number(p.drift) || !number(uint64_t(int64_t(p.offset))) ||
        !number(p.flow_present) || !number(p.meter_qualified) || !number(p.flow_quiet) ||
        !number(p.flow_max_age) || !number(p.model_session_qualified) ||
        !number(p.devices.size()) || !number(p.zones.size())) return false;
    uint64_t previous = 0;
    for (size_t i = 0; i < p.devices.size(); ++i) {
        const Device *selected = nullptr;
        for (const auto &device : p.devices)
            if (device.serial > previous && (!selected || device.serial < selected->serial)) selected = &device;
        if (!selected || !number(selected->serial) || !number(selected->address) ||
            !number(selected->role == wc::DeviceRole::Pc ? 1u : 2u)) return false;
        previous = selected->serial;
    }
    previous = 0;
    for (size_t i = 0; i < p.zones.size(); ++i) {
        const Binding *selected = nullptr;
        for (const auto &zone : p.zones)
            if (zone.id > previous && (!selected || zone.id < selected->id)) selected = &zone;
        if (!selected || !number(selected->id) || !number(uint64_t(selected->destination)) ||
            !number(selected->pc) || !number(selected->vc) || !number(selected->soil) ||
            !number(selected->outlet) || !number(selected->network) || !number(selected->plants) ||
            !number(selected->volume) || !number(selected->runtime) ||
            !number(selected->rolling_cap) || !number(selected->minimum_interval)) return false;
        previous = selected->id;
    }
    return irr_sha256_final(&hash, out);
}

bool fail(std::string &error, const std::string &message) { error = message; return false; }
bool loadProfile(const char *path, Profile &profile, std::string &error)
{
    int fd = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return fail(error, "cannot open control profile");
    struct stat st{};
    char bytes[kProfileLimit + 1];
    size_t used = 0;
    bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1 &&
        st.st_size > 0 && st.st_size <= off_t(kProfileLimit);
    while (ok && used < sizeof bytes) {
        ssize_t n = read(fd, bytes + used, sizeof bytes - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { ok = false; break; }
        if (!n) break;
        used += size_t(n);
    }
    close(fd);
    return (ok && used <= kProfileLimit && !std::memchr(bytes, 0, used) &&
        parse(bytes, used, profile) && qualify(profile)) ||
        fail(error, "invalid control profile: strict schema, bounds, identity or qualification");
}
bool validateBinding(void *ctx, const irr_config_zone_t *z)
{
    const auto &p = *static_cast<Profile *>(ctx);
    for (const auto &b : p.zones) if (b.id == z->id)
        return b.pc == z->pc_serial && b.vc == z->vc_serial && b.soil == z->soil_serial &&
            b.outlet == z->outlet && b.network == z->network && z->plant_count != 0 &&
            z->plant_count <= b.plants && z->volume_limit_ul <= b.volume &&
            z->max_runtime_us >= 0 && uint64_t(z->max_runtime_us) <= b.runtime &&
            irr_config_zone_budget_feasible(z, p.capacity, p.reserve, b.rolling_cap) &&
            (z->network != IRR_NETWORK_PYRAMID || !(z->plant_count & (z->plant_count - 1)));
    return false;
}
irr_operation_budget_profile_t budgetProfile(const Profile &p)
{
    irr_operation_budget_profile_t b{};
    b.id = p.budget_id; b.capacity_ul = p.capacity; b.reserve_ul = p.reserve;
    b.count = uint8_t(p.zones.size());
    for (size_t i = 0; i < p.zones.size(); ++i) {
        b.zones[i].zone_id = p.zones[i].id;
        b.zones[i].rolling_cap_ul = p.zones[i].rolling_cap;
        b.zones[i].minimum_interval_us = irr_time_us(p.zones[i].minimum_interval);
    }
    return b;
}
bool sameInode(const struct stat &a, const struct stat &b)
{ return a.st_dev == b.st_dev && a.st_ino == b.st_ino; }
bool ownedPath(int fd, const std::string &path, off_t size = -1)
{
    struct stat a{}, b{};
    return !fstat(fd, &a) && !lstat(path.c_str(), &b) &&
        S_ISREG(a.st_mode) && S_ISREG(b.st_mode) && a.st_nlink == 1 && b.st_nlink == 1 &&
        sameInode(a, b) && (size < 0 || a.st_size == size);
}
bool lockControl(int &fd, const std::string &path)
{
    fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    return fd >= 0 && ownedPath(fd, path) && !flock(fd, LOCK_EX | LOCK_NB);
}

struct Maintenance {
    Profile profile;
    wc::CommissioningCoordinator registry;
    wc::WateringLoop::PolicyValidationWorkspace policy;
    irr_config_service_t configuration{};
    irr_config_snapshot_t staging{};
    irr_operation_store_t source{}, destination{};
    irr_operation_budget_t source_budget{}, destination_budget{};
    irr_operation_compact_policy_t policies[IRR_OPERATION_COMPACT_MAX_ZONES]{};
    irr_paged_file_media_t media[3]{}, temporary{}, reopened{};
    int lock = -1, directory = -1;
    std::string temp_path;
    bool created = false, published = false;
    Maintenance() {
        for (auto &m : media) irr_paged_file_media_init(&m);
        irr_paged_file_media_init(&temporary); irr_paged_file_media_init(&reopened);
    }
    ~Maintenance() {
        if (created && !published && ownedPath(temporary.fd, temp_path))
            (void)unlink(temp_path.c_str());
        irr_paged_file_media_close(&reopened); irr_paged_file_media_close(&temporary);
        for (auto &m : media) irr_paged_file_media_close(&m);
        if (directory >= 0) (void)close(directory);
        if (lock >= 0) (void)close(lock);
    }
    static bool validate(void *ctx, const irr_config_zone_t *zone) {
        auto &s = *static_cast<Maintenance *>(ctx);
        wc::WateringEntry entry{};
        return validateBinding(&s.profile, zone) &&
            wc::CcuRuntime::projectConfiguration(*zone, 0, s.registry, entry);
    }
    static bool deny(void *, const irr_config_zone_t *, const irr_config_zone_t *) { return false; }
};

bool maintenanceNamespace(const std::string &snapshot, const char *profile)
{
    namespace fs = std::filesystem;
    const fs::path base = fs::path(snapshot).parent_path();
    const std::string paths[] = {snapshot, snapshot + ".sd", snapshot + ".lock", snapshot + ".sd.lock",
        (base / "control-config.bin").string(), (base / "control-operations.bin").string(),
        (base / "control-clock.bin").string(), (base / ".control.lock").string(),
        (base / ".control-operations.compact.tmp").string(), profile};
    std::filesystem::path names[10];
    struct stat identity[10]{};
    bool exists[10]{};
    for (size_t i = 0; i < 10; ++i) {
        std::error_code ec;
        names[i] = fs::weakly_canonical(paths[i], ec);
        if (ec) return false;
        if (!stat(paths[i].c_str(), &identity[i])) exists[i] = true;
        else if (errno != ENOENT) return false;
        for (size_t j = 0; j < i; ++j)
            if (names[i] == names[j] || (exists[i] && exists[j] && sameInode(identity[i], identity[j])))
                return false;
    }
    struct stat temporary{};
    return lstat(paths[8].c_str(), &temporary) != 0 && errno == ENOENT;
}

bool sameProfile(const irr_operation_budget_profile_t &a, const irr_operation_budget_profile_t &b)
{
    if (a.id != b.id || a.capacity_ul != b.capacity_ul || a.reserve_ul != b.reserve_ul || a.count != b.count)
        return false;
    for (uint8_t i = 0; i < a.count; ++i)
        if (a.zones[i].zone_id != b.zones[i].zone_id || a.zones[i].rolling_cap_ul != b.zones[i].rolling_cap_ul ||
            a.zones[i].minimum_interval_us != b.zones[i].minimum_interval_us) return false;
    return true;
}

bool validateMaintenanceCheckpoint(void *ctx, const irr_operation_store_t *store)
{
    auto &s = *static_cast<Maintenance *>(ctx);
    irr_operation_store_run_state_t run{};
    if (!irr_operation_store_run_state(store, &run)) return false;
    if (run.closed && !run.revoked) {
        uint8_t qualification[32], binding[32];
        if (!qualificationDigest(s.profile, qualification) ||
            !irr_config_checkpoint_digest(&s.configuration.snapshot, qualification, binding) ||
            run.close.config_revision != s.configuration.snapshot.revision ||
            std::memcmp(run.close.config_digest, binding, sizeof(binding)) != 0) return false;
    }
    return true;
}

bool recoverMaintenance(irr_operation_store_t &store, irr_operation_budget_t &budget,
                         irr_media_t &media, Maintenance &s)
{
    irr_operation_store_init(&store, &media, 0, s.profile.operations);
    if (!irr_operation_store_require_identity(&store, &s.profile.identity) ||
        !irr_operation_store_require_run_guard(&store) ||
        !irr_operation_store_set_budget_workspace(&store, &budget) ||
        !irr_operation_store_require_budget(&store, true) ||
        !irr_operation_store_set_policy_callback(&store, wc::WateringLoop::policyValidationCodec(), &s.policy))
        return false;
    (void)irr_operation_store_recover(&store);
    irr_operation_budget_profile_t recovered{};
    if (!store.ready || !irr_operation_store_budget_profile(&store, &recovered) ||
        !sameProfile(recovered, budgetProfile(s.profile))) return false;
    return validateMaintenanceCheckpoint(&s, &store);
}

uint32_t compactFrame(irr_media_t &media, uint32_t off, uint32_t head, uint64_t expected,
                       uint8_t *payload, uint8_t &kind, uint8_t &length)
{
    uint8_t bytes[IRR_JOURNAL_HEADER_SIZE + IRR_JOURNAL_MAX_PAYLOAD + IRR_JOURNAL_CRC_SIZE];
    if (off >= head) return 0;
    uint32_t want = head - off;
    if (want > sizeof(bytes)) want = sizeof(bytes);
    if (irr_media_read(&media, off, bytes, want) != IRR_MEDIA_OK) return 0;
    uint64_t sequence = 0;
    uint32_t size = irr_journal_decode(bytes, want, &sequence, &kind, payload, &length);
    return sequence == expected ? size : 0;
}

bool verifyReopened(Maintenance &s, const irr_operation_compact_summary_t &summary)
{
    if (!recoverMaintenance(s.destination, s.destination_budget, s.reopened.media, s) ||
        s.destination.journal.head != summary.destination_bytes ||
        s.destination.journal.count != summary.destination_records ||
        s.destination.next_id != summary.next_id || s.destination.run_guard_id != summary.run_guard_id ||
        s.destination.run_guard_owned || s.source.active_count != s.destination.active_count ||
        s.source.recovery_latched != s.destination.recovery_latched) return false;
    uint32_t offset = 0, destination = 0;
    uint64_t next = 1;
    for (uint64_t seq = 1; seq <= summary.source_records; ++seq) {
        uint8_t payload[IRR_JOURNAL_MAX_PAYLOAD], kind = 0, length = 0;
        uint32_t size = compactFrame(s.media[1].media, offset, summary.source_bytes, seq, payload, kind, length);
        if (!size) return false;
        bool keep = true;
        if (kind == IRR_JOURNAL_KIND_OP_POLICY) {
            if (!((length == wc::WateringLoop::kPolicyV1Bytes && payload[0] == 1) ||
                  (length == wc::WateringLoop::kPolicyV2Bytes && payload[0] == 2) ||
                  (length == wc::WateringLoop::kPolicyV3Bytes && payload[0] == 3))) return false;
            uint64_t zone = 0;
            for (unsigned i = 0; i < 8; ++i) zone |= uint64_t(payload[2 + i]) << (8 * i);
            keep = false;
            for (const auto &policy : s.policies)
                if (policy.zone_id == zone && policy.latest_seq == seq) keep = true;
        }
        if (keep) {
            uint8_t other[IRR_JOURNAL_MAX_PAYLOAD], other_kind = 0, other_length = 0;
            uint32_t actual = compactFrame(s.reopened.media, destination, summary.destination_bytes,
                                           next++, other, other_kind, other_length);
            if (actual != size || kind != other_kind || length != other_length ||
                std::memcmp(payload, other, length)) return false;
            destination += actual;
        }
        offset += size;
    }
    return offset == summary.source_bytes && destination == summary.destination_bytes;
}
}

ControlOwner::CompactPublication ControlOwner::compactOffline(const char *snapshot_path,
    const char *profile_path, irr_operation_compact_summary_t &summary, std::string &error)
{
    error.clear();
    const auto refuse = [&](const char *message) { error = message; return NotPublished; };
    if (!snapshot_path || !*snapshot_path || !profile_path || !*profile_path)
        return refuse("snapshot and profile paths are required");
    std::error_code ec;
    const auto snapshot = std::filesystem::weakly_canonical(snapshot_path, ec);
    if (ec || !std::filesystem::is_directory(snapshot.parent_path(), ec))
        return refuse("existing state directory is required");
    if (!maintenanceNamespace(snapshot.string(), profile_path))
        return refuse("unsafe maintenance namespace or pre-existing compact temp");
    auto owned = std::make_unique<Maintenance>();
    auto &s = *owned;
    struct stat profile_before{};
    if (lstat(profile_path, &profile_before)) return refuse("cannot inspect control profile");
    if (!loadProfile(profile_path, s.profile, error)) return NotPublished;
    const std::string base = snapshot.parent_path().string();
    if (!lockControl(s.lock, base + "/.control.lock")) return refuse("control namespace is in use or invalid");
    s.directory = ::open(base.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (s.directory < 0) return refuse("cannot hold publication directory");
    const std::string paths[] = {base + "/control-config.bin", base + "/control-operations.bin", base + "/control-clock.bin"};
    const uint32_t sizes[] = {s.profile.config, s.profile.operations, s.profile.clock};
    const unsigned count = s.profile.clock ? 3u : 2u;
    struct stat original[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        if (i >= count) {
            struct stat unused{};
            if (!lstat(paths[i].c_str(), &unused) || errno != ENOENT)
                return refuse("unexpected clock media");
            continue;
        }
        if (lstat(paths[i].c_str(), &original[i]) || !S_ISREG(original[i].st_mode) ||
            original[i].st_nlink != 1 || original[i].st_size != sizes[i] ||
            irr_paged_file_media_open(&s.media[i], paths[i].c_str(), sizes[i], false) != IRR_PAGED_FILE_OK ||
            flock(s.media[i].fd, LOCK_EX | LOCK_NB) || !ownedPath(s.media[i].fd, paths[i], sizes[i]))
            return refuse("cannot validate or exclusively lock existing control media");
        struct stat current{};
        if (fstat(s.media[i].fd, &current) || !sameInode(original[i], current))
            return refuse("control media inode changed during open");
    }
    for (const auto &device : s.profile.devices)
        if (!s.registry.addDevice(device.serial, device.role, device.address))
            return refuse("invalid maintenance identity mapping");
    for (const auto &binding : s.profile.zones)
        if ((binding.vc && !s.registry.bindDestination(binding.vc, binding.destination)) ||
            !s.registry.bindZone(binding.id, binding.destination, binding.pc, binding.vc, binding.outlet))
            return refuse("invalid maintenance zone binding");
    irr_config_service_init(&s.configuration, &s.media[0].media, 0, s.profile.config,
                            Maintenance::validate, Maintenance::deny, &s);
    if (irr_config_service_recover(&s.configuration, &s.staging) != IRR_CONFIG_OK ||
        !s.configuration.snapshot.ready || s.configuration.journal.torn)
        return refuse("configuration validation failed; maintenance never repairs history");
    for (uint32_t i = 0; i < s.configuration.snapshot.count; ++i) {
        if (i >= wc::WateringLoop::kMaxEntries || !wc::CcuRuntime::projectConfiguration(
                s.configuration.snapshot.zones[i], s.configuration.snapshot.revision,
                s.registry, s.policy.entries[i])) return refuse("configuration projection failed");
        ++s.policy.count;
    }
    if (s.profile.clock) {
        irr_clock_store_t store{};
        irr_clock_authority_t clock{};
        bool present = false;
        irr_clock_store_init(&store, &s.media[2].media, 0, s.profile.clock);
        if (!irr_clock_store_recover(&store, &clock, &present) || store.journal.torn)
            return refuse("clock checkpoint validation failed");
    }
    if (!recoverMaintenance(s.source, s.source_budget, s.media[1].media, s))
        return refuse("operation history or explicit budget profile failed validation");
    s.temp_path = base + "/.control-operations.compact.tmp";
    if (irr_paged_file_media_open(&s.temporary, s.temp_path.c_str(), s.profile.operations, true) != IRR_PAGED_FILE_OK)
        return refuse("cannot exclusively create compact temp");
    s.created = true;
    if (flock(s.temporary.fd, LOCK_EX | LOCK_NB) || !ownedPath(s.temporary.fd, s.temp_path, s.profile.operations))
        return refuse("compact temp identity/lock validation failed");
    struct stat temporary{};
    if (fstat(s.temporary.fd, &temporary) || sameInode(original[1], temporary))
        return refuse("compact source and destination are not disjoint");
    irr_operation_compact_request_t request{};
    request.source = {&s.media[1].media, 0, s.profile.operations};
    request.destination = {&s.temporary.media, 0, s.profile.operations};
    request.expected_identity = s.profile.identity;
    request.require_budget = request.source_offline_exclusive = request.destination_explicit_blank = true;
    request.physically_disjoint = request.policy_v1_approved = true;
    request.policy_v2_approved = true;
    request.policy_v3_approved = true;
    request.policy_codec = wc::WateringLoop::policyValidationCodec(); request.policy_ctx = &s.policy;
    request.checkpoint_codec = validateMaintenanceCheckpoint; request.checkpoint_ctx = &s;
    request.workspace = {&s.source, &s.destination, &s.source_budget, &s.destination_budget,
                         s.policies, IRR_OPERATION_COMPACT_MAX_ZONES};
    irr_operation_compact_summary_t verified{};
    if (irr_operation_compact_export(&request, &verified) != IRR_OPERATION_COMPACT_OK || !verified.verified ||
        irr_media_sync(&s.temporary.media) != IRR_MEDIA_OK ||
        irr_paged_file_media_open(&s.reopened, s.temp_path.c_str(), s.profile.operations, false) != IRR_PAGED_FILE_OK ||
        !ownedPath(s.reopened.fd, s.temp_path, s.profile.operations))
        return refuse("compact export, sync or independent reopen failed");
    struct stat reopened{};
    if (fstat(s.reopened.fd, &reopened) || !sameInode(temporary, reopened) || !verifyReopened(s, verified))
        return refuse("reopened compact stream or semantics failed verification");
    struct stat profile_after{};
    if (lstat(profile_path, &profile_after) || !sameInode(profile_before, profile_after) ||
        profile_before.st_size != profile_after.st_size ||
        profile_before.st_mtim.tv_sec != profile_after.st_mtim.tv_sec ||
        profile_before.st_mtim.tv_nsec != profile_after.st_mtim.tv_nsec)
        return refuse("profile changed before publication");
    for (unsigned i = 0; i < count; ++i) {
        struct stat current{};
        if (!ownedPath(s.media[i].fd, paths[i], sizes[i]) || fstat(s.media[i].fd, &current) ||
            !sameInode(original[i], current) || original[i].st_mtim.tv_sec != current.st_mtim.tv_sec ||
            original[i].st_mtim.tv_nsec != current.st_mtim.tv_nsec)
            return refuse("source media changed before publication");
    }
    if (!ownedPath(s.temporary.fd, s.temp_path, s.profile.operations) ||
        renameat(s.directory, ".control-operations.compact.tmp", s.directory, "control-operations.bin"))
        return refuse("compact rename failed; source remains authoritative");
    s.published = true;
    summary = verified;
    if (fsync(s.directory) || !ownedPath(s.temporary.fd, paths[1], s.profile.operations)) {
        error = "rename completed but publication durability or identity is uncertain; no rollback attempted";
        return PublishedDurabilityUncertain;
    }
    int directory = s.directory; s.directory = -1;
    if (close(directory)) {
        error = "publication directory close failed after rename; no rollback attempted";
        return PublishedDurabilityUncertain;
    }
    const auto close_published = [](irr_paged_file_media_t &media) {
        const int descriptor = media.fd;
        media.fd = -1; // A failed close must not be retried on a possibly reused FD.
        const bool closed = descriptor >= 0 && close(descriptor) == 0;
        irr_paged_file_media_close(&media);
        return closed;
    };
    const bool reopened_closed = close_published(s.reopened);
    const bool published_closed = close_published(s.temporary);
    if (!reopened_closed || !published_closed) {
        error = "published journal close failed after rename; durability uncertain, no rollback attempted";
        return PublishedDurabilityUncertain;
    }
    return Published;
}

struct ControlOwner::State {
    explicit State(wc::CcuRuntime &r, ControlOwner &o) : runtime(r), owner(o) {
        irr_paged_file_media_init(&config); irr_paged_file_media_init(&operations);
        irr_paged_file_media_init(&clock);
    }
    wc::CcuRuntime &runtime;
    ControlOwner &owner;
    Profile profile;
    irr_paged_file_media_t config{}, operations{}, clock{};
    irr_config_snapshot_t staging{};
    int lock = -1;
    bool attempted = false, opened = false, attached = false, runtime_touched = false;
    static bool validate(void *ctx, const irr_config_zone_t *z) {
        return validateBinding(&static_cast<State *>(ctx)->profile, z);
    }
    static bool snapshot(void *ctx, irr_config_snapshot_t *out, uint64_t *revision) {
        auto &r = static_cast<State *>(ctx)->runtime;
        if (!out || !revision || !r.configurationSnapshot(*out)) return false;
        *revision = r.effectiveConfigurationRevision(); return true;
    }
    static irr_config_status_t upsert(void *ctx, const irr_config_zone_t *z,
        uint64_t expected, uint64_t *id, uint64_t *revision) {
        if (!z || !id || !revision) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.upsertZoneConfiguration(*z, expected,
            *id, *revision, irr_hal_now_us());
    }
    static irr_config_status_t remove(void *ctx, uint64_t id, uint64_t expected, uint64_t *revision) {
        if (!revision) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.deleteZoneConfiguration(id, expected,
            *revision, irr_hal_now_us());
    }
    static irr_config_status_t arm(void *ctx, uint64_t expected) {
        auto &s = *static_cast<State *>(ctx);
        irr_config_snapshot_t snapshot{};
        if (!s.runtime.configurationSnapshot(snapshot) || !snapshot.ready) return IRR_CONFIG_NOT_READY;
        if (snapshot.revision != expected) return IRR_CONFIG_STALE;
        std::string error;
        return s.owner.enableFirstRun(error) ? IRR_CONFIG_OK : IRR_CONFIG_BUSY;
    }
    static irr_config_status_t preview(void *ctx, uint64_t zone_id,
        uint64_t expected, irr_ccu_policy_preview_t *out) {
        if (!out) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.previewZoneConfiguration(
             zone_id, expected, irr_hal_now_us(), *out);
    }
    static irr_config_status_t validateDraft(void *ctx, const irr_config_zone_t *zone,
        uint64_t expected, irr_config_validation_t *out) {
        if (!zone || !out) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.validateZoneConfiguration(*zone, expected, *out);
    }
    static irr_config_status_t explain(void *ctx, uint64_t id,
        uint64_t expected, irr_ccu_config_explanation_t *out) {
        if (!out) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.explainZoneConfiguration(id, expected, irr_hal_now_us(), *out);
    }
    static irr_config_status_t importValidate(void *ctx, const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected, irr_config_import_validation_t *out) {
        if (!out) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.validateImportedConfiguration(
            zones, count, expected, *out);
    }
    static irr_config_status_t importCommit(void *ctx, const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected, uint64_t *revision) {
        if (!revision) return IRR_CONFIG_INVALID;
        return static_cast<State *>(ctx)->runtime.importZoneConfigurationAtomic(
            zones, count, expected, *revision, irr_hal_now_us());
    }
};

ControlOwner::ControlOwner(wc::CcuRuntime &runtime) : state_(new State(runtime, *this)) {}
irr_operation_store_status_t ControlOwner::lookupOperation(irr_operation_id_t id,
    irr_operation_view_t &out)
{
    return state_->runtime.lookupOperation(id, out);
}
ControlOwner::~ControlOwner()
{
    auto &s = *state_;
    if (s.attached) irr_wc_configuration_set_source(nullptr);
    if (s.runtime_touched)
        for (const auto &d : s.profile.devices) s.runtime.commissioning().disarm(d.serial);
    irr_paged_file_media_close(&s.clock);
    irr_paged_file_media_close(&s.operations);
    irr_paged_file_media_close(&s.config);
    if (s.lock >= 0) close(s.lock);
}

bool ControlOwner::queueSnapshot(irr_time_us now, irr_ccu_queue_snapshot_t &out) const
{
    out = {};
    return state_->opened && state_->runtime.queueSnapshot(now, out);
}

irr_ccu_cancel_queued_result_t ControlOwner::cancelQueuedOperation(
    const uint8_t authority[16], uint64_t id, irr_time_us now)
{
    return state_->opened ? state_->runtime.cancelQueuedOperation(authority, id, now) :
        IRR_CCU_CANCEL_QUEUED_UNAVAILABLE;
}

bool ControlOwner::open(const char *directory, const char *path, bool provision, std::string &error)
{
    auto &s = *state_;
    error.clear();
    if (s.attempted) return fail(error, "control owner open is single-use");
    s.attempted = true;
    if (!directory || !*directory || !path || !*path) return fail(error, "state directory and control profile are required");
    struct stat info{};
    if (!loadProfile(path, s.profile, error)) return false;
    if (irr_wc_configuration_attached()) return fail(error, "configuration HTTP source already attached");
    if (s.runtime.operationStoreReady() || s.runtime.configurationReady() || s.runtime.loop().entryCount())
        return fail(error, "control runtime already configured");
    auto &inventory = s.runtime.commissioning();
    for (size_t i = 0; i < inventory.count(); ++i) {
        const auto *existing = inventory.at(i);
        bool matched = false;
        for (const auto &d : s.profile.devices)
            if (existing->serial == d.serial && existing->role == d.role &&
                existing->address == d.address && !existing->retired) matched = true;
        if (!matched) return fail(error, "runtime inventory conflicts with explicit profile");
    }
    for (int d = 0; d < wc::kMaxDestinations; ++d) {
        const auto *existing = inventory.zoneForDestination(d);
        if (!existing) continue;
        bool matched = false;
        for (const auto &b : s.profile.zones)
            if (existing->destination == b.destination && existing->zone_id == b.id &&
                existing->target.pc_serial == b.pc && existing->target.vc_serial == b.vc &&
                existing->target.physical_outlet == b.outlet) matched = true;
        if (!matched) return fail(error, "runtime zone bindings conflict with explicit profile");
    }
    const std::string base(directory);
    if (!lockControl(s.lock, base + "/.control.lock"))
        return fail(error, "cannot lock control state directory: " + std::string(std::strerror(errno)));
    const std::string paths[] = {base + "/control-config.bin", base + "/control-operations.bin", base + "/control-clock.bin"};
    const uint32_t sizes[] = {s.profile.config, s.profile.operations, s.profile.clock};
    irr_paged_file_media_t *media[] = {&s.config, &s.operations, &s.clock};
    struct stat inspected[3]{};
    unsigned present = 0, required = s.profile.clock ? 3 : 2;
    for (unsigned i = 0; i < 3; ++i) {
        if (lstat(paths[i].c_str(), &info) == 0) {
            if (!sizes[i] || !S_ISREG(info.st_mode) || info.st_size != sizes[i] || info.st_nlink != 1)
                return fail(error, "control media geometry/type/link-count mismatch: " + paths[i]);
            inspected[i] = info;
            ++present;
        } else if (errno != ENOENT) return fail(error, "cannot inspect " + paths[i] + ": " + std::strerror(errno));
    }
    if (present != required && (present || !provision))
        return fail(error, "missing or partial control media; provisioning requires all media absent");
    const bool fresh = present == 0;
    // No runtime borrows these media yet. Release every descriptor (and any
    // acquired inode locks) immediately if opening/ownership validation fails.
    auto refuse_media = [&](const std::string &message) {
        for (auto *m : media) irr_paged_file_media_close(m);
        close(s.lock); s.lock = -1;
        return fail(error, message);
    };
    for (unsigned i = 0; i < required; ++i) {
        int result = irr_paged_file_media_open(media[i], paths[i].c_str(), sizes[i], fresh);
        if (result != IRR_PAGED_FILE_OK)
            return refuse_media("cannot open " + paths[i] + " (paged media status " + std::to_string(result) + ")");
        if (flock(media[i]->fd, LOCK_EX | LOCK_NB))
            return refuse_media("cannot lock control media " + paths[i] + ": " + std::strerror(errno));
        struct stat opened{}, current{};
        if (fstat(media[i]->fd, &opened) || lstat(paths[i].c_str(), &current))
            return refuse_media("cannot verify opened control media " + paths[i] + ": " + std::strerror(errno));
        if (!S_ISREG(opened.st_mode) || opened.st_nlink != 1 || opened.st_size != sizes[i] ||
            !S_ISREG(current.st_mode) || current.st_nlink != 1 ||
            opened.st_dev != current.st_dev || opened.st_ino != current.st_ino ||
            (!fresh && (opened.st_dev != inspected[i].st_dev || opened.st_ino != inspected[i].st_ino)))
            return refuse_media("control media identity/type/link-count changed during open: " + paths[i]);
    }
    if (fresh && irr_operation_store_provision_empty(&s.operations.media, 0, s.profile.operations,
            &s.profile.identity) != IRR_OPERATION_STORE_OK)
        return fail(error, "explicit operation identity provisioning failed");
    auto &r = s.runtime;
    if (!r.configureStorageIdentity(s.profile.identity)) return fail(error, "runtime storage identity rejected");
    s.runtime_touched = true;
    auto &cc = r.commissioning();
    for (const auto &d : s.profile.devices) {
        const auto *existing = cc.find(d.serial);
        if (existing ? existing->role != d.role || existing->address != d.address || existing->retired :
                       !cc.addDevice(d.serial, d.role, d.address))
            return fail(error, "commissioned device identity conflicts with runtime inventory");
        cc.disarm(d.serial);
    }
    for (const auto &b : s.profile.zones) {
        if ((b.vc && !cc.bindDestination(b.vc, b.destination)) ||
            !cc.bindZone(b.id, b.destination, b.pc, b.vc, b.outlet))
            return fail(error, "explicit zone binding rejected");
    }
    const auto now = irr_hal_now_us();
    if (!r.configureCommonMeter(s.profile.meter_qualified) ||
        (s.profile.flow_present && !r.configureFlowObservation(
            irr_time_us(s.profile.flow_quiet), irr_time_us(s.profile.flow_max_age))))
        return fail(error, "explicit common-meter observation qualification rejected");
    uint8_t qualification[32];
    if (!qualificationDigest(s.profile, qualification) || !r.configureCleanQualification(qualification))
        return fail(error, "canonical clean-control qualification rejected");
    const auto budget = budgetProfile(s.profile);
    if (!r.configureBudgetProfile(budget, fresh && provision))
        return fail(error, "explicit shared water budget profile rejected");
    if (s.profile.clock && !r.configureClockStore(&s.clock.media, 0, s.profile.clock))
        return fail(error, "clock checkpoint recovery failed");
    // Install the disarmed configuration before interrupted-operation recovery
    // queues isolation commands, which intentionally block configuration edits.
    if (r.configureConfigurationStore(&s.config.media, 0, s.profile.config, s.staging,
            State::validate, &s, now) != IRR_CONFIG_OK)
        return fail(error, "configuration recovery failed against explicit commissioning profile");
    if (!r.configureOperationStore(&s.operations.media, 0, s.profile.operations, now))
        return fail(error, "operation journal recovery failed (missing/mismatched identity or corrupt media)");
    if (fresh && provision && r.reconcileBudgetInventory(s.profile.initial_water, now, true) != IRR_OPERATION_STORE_OK)
        return fail(error, "explicit initial water inventory provisioning failed");
    if (!r.configureClock(irr_time_us(s.profile.holdover), s.profile.error, s.profile.offset))
        return fail(error, "explicit clock policy rejected");
    timespec realtime{};
    tm utc{};
    if (clock_gettime(CLOCK_REALTIME, &realtime) || realtime.tv_sec <= 0 || !gmtime_r(&realtime.tv_sec, &utc) ||
        utc.tm_year < -1899 || utc.tm_year > 8099)
        return fail(error, "host system UTC unavailable");
    irr_calendar_t sample{};
    sample.year = uint16_t(utc.tm_year + 1900); sample.month = uint8_t(utc.tm_mon + 1);
    sample.day = uint8_t(utc.tm_mday); sample.hour = uint8_t(utc.tm_hour);
    sample.minute = uint8_t(utc.tm_min); sample.second = uint8_t(utc.tm_sec);
    sample.millis = uint16_t(realtime.tv_nsec / 1000000); sample.valid = true;
    // MANUAL denotes explicitly authorized host system time, not an invented NTP/RTC claim.
    if (!r.syncClock(IRR_CLOCK_SRC_MANUAL, sample, irr_hal_now_us(), s.profile.sample_error, s.profile.drift))
        return fail(error, "host system clock sample rejected");
    irr_wc_configuration_source_t source{&s, true, State::snapshot, State::upsert, State::remove,
        State::arm, State::preview, State::validateDraft, State::explain, State::importValidate,
        State::importCommit};
    if (!irr_wc_configuration_set_source(&source)) return fail(error, "configuration HTTP attachment rejected");
    s.attached = s.opened = true;
    return true;
}

bool ControlOwner::modelSessionObservation(irr_time_us &quiet_us, irr_time_us &max_age_us) const
{
    if (!state_ || !state_->opened || !state_->profile.model_session_qualified ||
        !state_->profile.flow_present || !state_->profile.meter_qualified) return false;
    quiet_us = irr_time_us(state_->profile.flow_quiet);
    max_age_us = irr_time_us(state_->profile.flow_max_age);
    return true;
}

wc::CcuRuntime::CleanRunResult ControlOwner::recoverIdleRun(uint64_t revision,
    uint64_t token, uint64_t highwater, irr_time_us now)
{
    using Result = wc::CcuRuntime::CleanRunResult;
    if (!state_ || !state_->opened) return Result::Storage;
    auto &runtime = state_->runtime;
    if (!runtime.configurationReady() || revision != runtime.effectiveConfigurationRevision())
        return Result::Configuration;
    return runtime.recoverIdleRun(token, highwater, now);
}

bool ControlOwner::enableFirstRun(std::string &error)
{
    error.clear();
    auto &s = *state_;
    auto &r = s.runtime;
    const auto now = irr_hal_now_us();
    if (!s.opened) return fail(error, "first-run enable requires an open owner");
    if (!r.budgetReady()) return fail(error, "shared water budget or inventory is not authoritative");
    const auto &store = r.operationStore();
    if (!r.configurationReady() || !r.operationStoreReady() || r.recoveryRequired() ||
        r.recoveryCommandsPending() || (store.run_guard_id && !store.run_guard_owned) || store.run_guard_revoked ||
        r.watering().active() || r.watering().hasQueuedWork())
        return fail(error, "first-run enable refused: unresolved recovery or previous control run");
    for (const auto &d : s.profile.devices) {
        const auto *live = r.commissioning().find(d.serial);
        if (!live || live->retired || live->role != d.role || live->address != d.address)
            return fail(error, "first-run enable refused: commissioned identity changed");
    }
    // The bus/platform adapter must supply evidence, not profile assumptions.
    for (size_t i = 0; i < r.boot().checkCount(); ++i) {
        const auto &check = r.boot().check(i);
        if (check.blocking && check.id != IRR_CCU_BOOT_CHECK_RUN_GUARD &&
            check.id != IRR_CCU_BOOT_CHECK_OPERATION_STORE && check.id != IRR_CCU_BOOT_CHECK_CONFIG &&
            check.id != IRR_CCU_BOOT_CHECK_RECOVERY && check.status != wc::CheckStatus::Pass)
            return fail(error, "first-run enable refused: platform identity or bus not ready");
    }
    irr_clock_snapshot_t clock{};
    if (!r.clockSnapshot(now, clock) || !clock.valid)
        return fail(error, "first-run enable refused: clock not ready");
    if (!r.beginControlRun(now) || !r.bootReady(now))
        return fail(error, "first-run enable refused: runtime readiness/run guard failed");
    for (const auto &d : s.profile.devices) {
        if (!r.commissioning().arm(d.serial)) {
            for (const auto &other : s.profile.devices) r.commissioning().disarm(other.serial);
            return fail(error, "first-run enable refused: commissioned device cannot arm");
        }
    }
    return true;
}
} }

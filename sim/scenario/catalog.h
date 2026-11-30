#ifndef IRR_SIM_SCENARIO_CATALOG_H
#define IRR_SIM_SCENARIO_CATALOG_H

#include <string>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace irr {
struct ScenarioAsset {
    std::string id, declared_id, config_id;
    std::string scenario_text, config_text, digest;
    int64_t duration_ms = 0;
    size_t assertion_count = 0;
};

/** Startup snapshot of trusted fixture files, not a sandbox for arbitrary YAML.
 * Consumers execute these pinned bytes rather than reopening request paths. */
class ScenarioCatalog {
public:
    static constexpr size_t MaxAssets = 128;
    static constexpr size_t MaxFileBytes = 65536;
    bool load(const std::string &scenario_dir, const std::string &config_dir, std::string &error);
    const std::vector<ScenarioAsset> &assets() const { return assets_; }
    const std::string &generation() const { return generation_; }
    const ScenarioAsset *find(const std::string &id) const;
    static bool identifier(const std::string &value);
private:
    std::vector<ScenarioAsset> assets_;
    std::string generation_;
};
}
#endif

#include "catalog.h"
#include "config.h"
#include "scenario.h"
#include "shared/comm/sha256.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <exception>

namespace irr {
namespace {
bool read_fixture(const std::filesystem::path &path, std::string &text)
{
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error || !std::filesystem::is_regular_file(status)) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::array<char, ScenarioCatalog::MaxFileBytes + 1> bytes{};
    in.read(bytes.data(), bytes.size());
    const auto count = in.gcount();
    if (in.bad() || count < 0 || static_cast<size_t>(count) > ScenarioCatalog::MaxFileBytes) return false;
    text.assign(bytes.data(), static_cast<size_t>(count));
    return true;
}
bool hash_text(irr_sha256_ctx_t &hash, const std::string &text)
{
    uint8_t length[8];
    const uint64_t size = text.size();
    for (unsigned i = 0; i < sizeof(length); ++i) length[i] = static_cast<uint8_t>(size >> (i * 8u));
    return irr_sha256_update(&hash, length, sizeof(length)) &&
        irr_sha256_update(&hash, text.data(), text.size());
}
bool finish(irr_sha256_ctx_t &hash, std::string &out)
{
    uint8_t bytes[32];
    if (!irr_sha256_final(&hash, bytes)) return false;
    static constexpr char hex[] = "0123456789abcdef";
    out.clear(); out.reserve(64);
    for (auto b : bytes) { out.push_back(hex[b >> 4]); out.push_back(hex[b & 15]); }
    return true;
}
}

bool ScenarioCatalog::identifier(const std::string &value)
{
    if (value.empty() || value.size() > 96) return false;
    for (char c : value) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    return true;
}

const ScenarioAsset *ScenarioCatalog::find(const std::string &id) const
{
    const auto it = std::lower_bound(assets_.begin(), assets_.end(), id,
        [](const ScenarioAsset &asset, const std::string &key) { return asset.id < key; });
    return it != assets_.end() && it->id == id ? &*it : nullptr;
}

bool ScenarioCatalog::load(const std::string &scenario_dir, const std::string &config_dir, std::string &error)
{
    assets_.clear(); generation_.clear(); error.clear();
    try {
        std::vector<ScenarioAsset> prepared;
        for (const auto &file : std::filesystem::directory_iterator(scenario_dir)) {
            const auto extension = file.path().extension().string();
            if (extension != ".yaml" && extension != ".yml") continue;
            ScenarioAsset asset; asset.id = file.path().stem().string();
            if (prepared.size() >= MaxAssets || !identifier(asset.id) ||
                !read_fixture(file.path(), asset.scenario_text)) { error = "invalid_scenario_asset"; return false; }
            auto parsed = parseScenario(asset.scenario_text, asset.id);
            if (!parsed.ok || !identifier(parsed.scenario.id) || !identifier(parsed.scenario.config) ||
                parsed.scenario.duration_ms < 0 || parsed.scenario.duration_ms > 120000 ||
                parsed.scenario.assertions.empty() || parsed.scenario.assertions.size() > 128) {
                error = "unsupported_scenario_schema:" + asset.id; return false;
            }
            asset.declared_id = parsed.scenario.id; asset.config_id = parsed.scenario.config;
            asset.duration_ms = parsed.scenario.duration_ms; asset.assertion_count = parsed.scenario.assertions.size();
            if (!read_fixture(std::filesystem::path(config_dir) / (asset.config_id + ".yaml"), asset.config_text) ||
                !parseConfig(asset.config_text, asset.config_id).ok) {
                error = "invalid_config_asset:" + asset.id; return false;
            }
            irr_sha256_ctx_t digest;
            if (!irr_sha256_init(&digest) || !hash_text(digest, "irr-scenario-asset-v1") ||
                !hash_text(digest, asset.id) || !hash_text(digest, asset.scenario_text) ||
                !hash_text(digest, asset.config_text) || !finish(digest, asset.digest)) {
                error = "catalog_digest_failed"; return false;
            }
            prepared.push_back(std::move(asset));
        }
        std::sort(prepared.begin(), prepared.end(), [](const ScenarioAsset &a, const ScenarioAsset &b) { return a.id < b.id; });
        if (prepared.empty()) { error = "catalog_empty"; return false; }
        irr_sha256_ctx_t digest;
        if (!irr_sha256_init(&digest) || !hash_text(digest, "irr-scenario-catalog-v1")) {
            error = "catalog_digest_failed"; return false;
        }
        for (size_t i = 0; i < prepared.size(); ++i) {
            if ((i && prepared[i - 1].id == prepared[i].id) || !hash_text(digest, prepared[i].id) ||
                !hash_text(digest, prepared[i].digest)) { error = "catalog_duplicate_or_digest"; return false; }
        }
        if (!finish(digest, generation_)) { error = "catalog_digest_failed"; return false; }
        assets_ = std::move(prepared);
        return true;
    } catch (const std::exception &) {
        error = "catalog_load_failed"; return false;
    }
}
}

#include "unity.h"
#include "sim/scenario/catalog.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstdlib>

namespace fs = std::filesystem;
static fs::path root;
static std::string scenario(const std::string &id = "CASE1", const std::string &config = "default") {
    return "schema: 1\nid: " + id + "\nconfig: " + config + "\nduration_ms: 10\nassertions:\n"
        "  - kind: finally\n    observation: tank_level_ml\n    op: ge\n    value: 0\n";
}
static void put(const fs::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary); file << text;
    TEST_ASSERT_TRUE(file.good());
}
extern "C" void setUp(void) {
    char pattern[] = "/tmp/irr-catalog-test-XXXXXX";
    const char *directory = mkdtemp(pattern); TEST_ASSERT_NOT_NULL(directory); root = directory;
    fs::create_directory(root / "scenarios"); fs::create_directory(root / "configs");
    fs::copy_file(fs::path(IRR_TEST_CONFIG_DIR) / "default.yaml", root / "configs/default.yaml");
}
extern "C" void tearDown(void) { std::error_code error; fs::remove_all(root, error); }
static void repository_catalog_is_supported_and_identifies_exact_file(void) {
    irr::ScenarioCatalog catalog; std::string error;
    const bool loaded = catalog.load(IRR_TEST_SCENARIO_DIR, IRR_TEST_CONFIG_DIR, error);
    TEST_ASSERT_TRUE_MESSAGE(loaded, error.c_str());
    TEST_ASSERT_TRUE(catalog.assets().size() > 0 && catalog.assets().size() <= irr::ScenarioCatalog::MaxAssets);
    const auto *asset = catalog.find("sc001-drop-delivery-ack");
    TEST_ASSERT_NOT_NULL(asset); TEST_ASSERT_EQUAL_STRING("SC001", asset->declared_id.c_str());
    TEST_ASSERT_NULL(catalog.find("../sc001-drop-delivery-ack"));
    TEST_ASSERT_NULL(catalog.find("SC001")); TEST_ASSERT_EQUAL_UINT(64, catalog.generation().size());
    TEST_ASSERT_EQUAL_UINT(64, asset->digest.size());
}
static void pinned_bytes_and_generation_are_deterministic(void) {
    put(root / "scenarios/b.yaml", scenario("CASE2")); put(root / "scenarios/a.yaml", scenario());
    irr::ScenarioCatalog catalog, another; std::string error;
    TEST_ASSERT_TRUE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    TEST_ASSERT_TRUE(another.load((root / "scenarios").string(), (root / "configs").string(), error));
    TEST_ASSERT_EQUAL_STRING(catalog.generation().c_str(), another.generation().c_str());
    TEST_ASSERT_EQUAL_STRING("a", catalog.assets()[0].id.c_str());
    const auto old_generation = catalog.generation();
    put(root / "scenarios/a.yaml", scenario("CHANGED"));
    TEST_ASSERT_EQUAL_STRING("CASE1", catalog.find("a")->declared_id.c_str());
    TEST_ASSERT_EQUAL_STRING(old_generation.c_str(), catalog.generation().c_str());
    TEST_ASSERT_TRUE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    TEST_ASSERT_TRUE(old_generation != catalog.generation());
}
static void invalid_reload_never_publishes_an_old_or_partial_catalog(void) {
    put(root / "scenarios/a.yaml", scenario()); irr::ScenarioCatalog catalog; std::string error;
    TEST_ASSERT_TRUE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    put(root / "scenarios/b.yaml", scenario("../unsafe", "default"));
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    TEST_ASSERT_TRUE(catalog.assets().empty()); TEST_ASSERT_TRUE(catalog.generation().empty());
    fs::remove(root / "scenarios/b.yaml");
    put(root / "scenarios/a.yaml", scenario("CASE1", "../outside"));
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
}
static void symlinks_and_oversized_files_are_refused(void) {
    put(root / "outside.yaml", scenario());
    fs::create_symlink(root / "outside.yaml", root / "scenarios/alias.yaml");
    irr::ScenarioCatalog catalog; std::string error;
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    fs::remove(root / "scenarios/alias.yaml");
    put(root / "scenarios/large.yaml", std::string(irr::ScenarioCatalog::MaxFileBytes + 1, 'x'));
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    fs::remove(root / "scenarios/large.yaml"); put(root / "scenarios/a.yaml", scenario());
    fs::rename(root / "configs/default.yaml", root / "outside-config.yaml");
    fs::create_symlink(root / "outside-config.yaml", root / "configs/default.yaml");
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
}
static void duplicate_ids_empty_and_capacity_overflow_are_not_success(void) {
    irr::ScenarioCatalog catalog; std::string error;
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    put(root / "scenarios/a.yaml", scenario()); put(root / "scenarios/a.yml", scenario());
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    fs::remove(root / "scenarios/a.yml"); fs::remove(root / "scenarios/a.yaml");
    for (size_t i = 0; i <= irr::ScenarioCatalog::MaxAssets; ++i)
        put(root / "scenarios" / ("case" + std::to_string(i) + ".yaml"), scenario());
    TEST_ASSERT_FALSE(catalog.load((root / "scenarios").string(), (root / "configs").string(), error));
    TEST_ASSERT_TRUE(catalog.assets().empty());
}
int main() {
    UNITY_BEGIN(); RUN_TEST(repository_catalog_is_supported_and_identifies_exact_file);
    RUN_TEST(pinned_bytes_and_generation_are_deterministic);
    RUN_TEST(invalid_reload_never_publishes_an_old_or_partial_catalog);
    RUN_TEST(symlinks_and_oversized_files_are_refused);
    RUN_TEST(duplicate_ids_empty_and_capacity_overflow_are_not_success);
    return UNITY_END();
}

// Requirements: SIM-F-010, SIM-T-012
#include <cstring>
#include <string>

#include "unity.h"
#include "sim/api/sim_api.h"

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static int capture(void *ctx, const uint8_t *buf, size_t len)
{
    static_cast<std::string *>(ctx)->append(reinterpret_cast<const char *>(buf), len);
    return 0;
}

static std::string topology_request(const char *method, const char *path,
                                    const char *body = "")
{
    size_t count = 0;
    const irr_http_route_t *routes = irr_sim_api_routes(&count);
    irr_http_request_t req{};
    std::strcpy(req.method, method);
    std::strcpy(req.path, path);
    req.body_len = std::strlen(body);
    std::memcpy(req.body, body, req.body_len);
    std::string result;
    irr_http_stream_t stream{&result, nullptr, capture};
    irr_http_response_t resp{&stream, false, false, false};
    bool found = false;
    for (size_t i = 0; i < count; ++i) {
        if (std::strcmp(routes[i].method, method) == 0 &&
            std::strcmp(routes[i].path, path) == 0) {
            routes[i].handler(&req, &resp);
            found = true;
            break;
        }
    }
    TEST_ASSERT_TRUE(found);
    TEST_ASSERT_NOT_NULL(std::strstr(result.c_str(), "200 OK"));
    return result;
}

/** @brief Extract the 16-character lowercase hex topology revision, if present. */
static bool topology_revision(const std::string &response, std::string *out)
{
    const char *key = "\"revision\":\"";
    size_t at = response.find(key);
    if (at == std::string::npos) {
        return false;
    }
    at += std::strlen(key);
    size_t end = response.find('"', at);
    if (end == std::string::npos || end - at != 16) {
        return false;
    }
    for (size_t i = at; i < end; ++i) {
        char c = response[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    *out = response.substr(at, end - at);
    return true;
}

static void test_history_excludes_vc_model_pressure_but_retains_pc_pressure(void)
{
    /* A missing fixture selects the deterministic built-in topology. */
    irr_sim_api_set_fixture_path("/tmp/kilo/provenance-no-fixture.json");
    irr_sim_api_init();
    topology_request("POST", "/api/v1/topology/pc", "{\"pc\":1,\"pump_on\":true}");
    topology_request("POST", "/api/v1/topology/line",
                     "{\"pc\":1,\"line\":1,\"valve_open\":true}");
    const std::string model = topology_request("GET", "/api/v1/topology");
    TEST_ASSERT_NOT_NULL(std::strstr(model.c_str(),
        "\"pressure_pa\":200000,\"pressure_valid\":true"));

    for (int i = 0; i < 101; ++i) irr_sim_api_tick();
    irr_wc_topology_t topo{};
    irr_sim_api_world_read_topology(&topo);
    TEST_ASSERT_TRUE(topo.pcs[0].pressure_valid);
    TEST_ASSERT_FALSE(topo.lines[0].vcs[0].pressure_valid);
    TEST_ASSERT_FALSE(topo.net_vcs[0].pressure_valid);

    irr_wc_sensor_history_t history{};
    irr_sim_api_world_read_sensor_history("VC-0001", "pressure", 0, 2, 1, &history);
    TEST_ASSERT_EQUAL_UINT32(0, history.count);
    TEST_ASSERT_FALSE(history.buckets[0].has_data);
    TEST_ASSERT_FALSE(history.buckets[1].has_data);
    irr_sim_api_world_read_sensor_history("PC-0001", "pressure", 0, 2, 1, &history);
    TEST_ASSERT_EQUAL_UINT32(2, history.count);
    TEST_ASSERT_TRUE(history.buckets[0].has_data);
    TEST_ASSERT_TRUE(history.buckets[1].has_data);
    TEST_ASSERT_EQUAL_INT32(topo.pcs[0].pressure_in_pa, history.buckets[1].mean);
    irr_sim_api_world_read_sensor_history("VC-0001", "moisture", 0, 2, 1, &history);
    TEST_ASSERT_EQUAL_UINT32(2, history.count);
}

static void test_topology_revision_tracks_content(void)
{
    irr_sim_api_set_fixture_path("/tmp/kilo/wui31-no-fixture.json");
    irr_sim_api_init();
    std::string before, after;
    TEST_ASSERT_TRUE(topology_revision(topology_request("GET", "/api/v1/topology"), &before));
    TEST_ASSERT_TRUE(topology_revision(topology_request("GET", "/api/v1/topology"), &after));
    TEST_ASSERT_EQUAL_STRING(before.c_str(), after.c_str());
    topology_request("POST", "/api/v1/topology/wc", "{\"tank_water_ml\":4242}");
    TEST_ASSERT_TRUE(topology_revision(topology_request("GET", "/api/v1/topology"), &after));
    TEST_ASSERT_TRUE(before != after);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_history_excludes_vc_model_pressure_but_retains_pc_pressure);
    RUN_TEST(test_topology_revision_tracks_content);
    return UNITY_END();
}

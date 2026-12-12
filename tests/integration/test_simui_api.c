// Requirements: SIM-F-001
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "hal/host/socket.h"
#include "sim/api/sim_api.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

#define TEST_PORT 18082

static void *server_thread(void *arg)
{
    (void)arg;
    size_t route_count = 0;
    const irr_http_route_t *routes = irr_sim_api_routes(&route_count);
    int lfd = irr_socket_listen(TEST_PORT);
    if (lfd < 0) {
        return (void *)1;
    }
    for (;;) {
        int cfd = irr_socket_accept(lfd);
        if (cfd < 0) {
            continue;
        }
        irr_http_stream_t stream;
        irr_socket_stream_init(&stream, cfd);
        irr_http_request_t req;
        (void)irr_http_serve(&stream, &req, routes, route_count);
        irr_socket_close(cfd);
    }
}

static size_t raw_request(const char *text, uint8_t *out, size_t cap)
{
    int fd = irr_socket_connect(TEST_PORT);
    TEST_ASSERT_TRUE(fd >= 0);
    size_t tl = strlen(text);
    size_t off = 0;
    while (off < tl) {
        ssize_t n = send(fd, text + off, tl - off, 0);
        TEST_ASSERT_TRUE(n > 0);
        off += (size_t)n;
    }
    size_t total = 0;
    for (;;) {
        ssize_t n = recv(fd, out + total, cap - total - 1u, 0);
        if (n <= 0) {
            break;
        }
        total += (size_t)n;
        if (total >= cap - 1u) {
            break;
        }
    }
    out[total] = '\0';
    irr_socket_close(fd);
    return total;
}

static size_t get(const char *path, uint8_t *out, size_t cap)
{
    char req[512];
    snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: x\r\n\r\n", path);
    return raw_request(req, out, cap);
}

static size_t post(const char *path, const char *body, uint8_t *out, size_t cap)
{
    char req[8192];
    snprintf(req, sizeof(req),
             "POST %s HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
             "Content-Length: %zu\r\n\r\n%s",
             path, strlen(body), body);
    return raw_request(req, out, cap);
}

static void reset_topo(void)
{
    uint8_t out[512];
    (void)post("/api/v1/control", "{\"action\":\"reset\"}", out, sizeof(out));
}

/** @brief Extract the 16-character lowercase hex topology revision, if present. */
static int topology_revision(const char *response, char out[17])
{
    const char *key = "\"revision\":\"";
    const char *p = strstr(response, key);
    if (p == NULL) {
        return 0;
    }
    p += strlen(key);
    for (int i = 0; i < 16; i++) {
        if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'))) {
            return 0;
        }
        out[i] = p[i];
    }
    if (p[16] != '"') {
        return 0;
    }
    out[16] = '\0';
    return 1;
}

static void test_topology_shape(void)
{
    reset_topo();
    uint8_t out[65536];
    size_t n = get("/api/v1/topology", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"revision\":\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"physical_sim\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"wc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pcs\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"lines\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"vcs\""));
}

static void test_topology_revision_stable(void)
{
    reset_topo();
    uint8_t first[65536], second[65536];
    char rev1[17], rev2[17];
    TEST_ASSERT_TRUE(get("/api/v1/topology", first, sizeof(first)) > 0);
    TEST_ASSERT_TRUE(get("/api/v1/topology", second, sizeof(second)) > 0);
    TEST_ASSERT_TRUE(topology_revision((char *)first, rev1));
    TEST_ASSERT_TRUE(topology_revision((char *)second, rev2));
    TEST_ASSERT_EQUAL_STRING(rev1, rev2);
}

static void test_topology_revision_tracks_content(void)
{
    reset_topo();
    uint8_t out[65536];
    char before[17], after[17];
    TEST_ASSERT_TRUE(get("/api/v1/topology", out, sizeof(out)) > 0);
    TEST_ASSERT_TRUE(topology_revision((char *)out, before));
    (void)post("/api/v1/topology/wc", "{\"tank_water_ml\":424242}",
               out, sizeof(out));
    TEST_ASSERT_TRUE(get("/api/v1/topology", out, sizeof(out)) > 0);
    TEST_ASSERT_TRUE(topology_revision((char *)out, after));
    TEST_ASSERT_TRUE(strcmp(before, after) != 0);
}

static void test_sensor_history_retention_counters(void)
{
    reset_topo();
    uint8_t out[512];
    (void)post("/api/v1/control", "{\"action\":\"speed\",\"speed\":100000}",
               out, sizeof(out));
    for (int i = 0; i < 3; i++) {
        (void)post("/api/v1/control", "{\"action\":\"step\"}", out, sizeof(out));
    }
    irr_wc_sensor_history_t history;
    irr_sim_api_world_read_sensor_history("VC-0001", "moisture", 0, 100000, 10,
                                          &history);
    TEST_ASSERT_EQUAL_UINT32(4096u, history.capacity);
    TEST_ASSERT_EQUAL_UINT32(3u, history.retained);
    TEST_ASSERT_TRUE(history.retained <= history.capacity);
    TEST_ASSERT_FALSE(history.ring_exhausted);
}

static void test_soil_sensor_serial_getter(void)
{
    reset_topo();
    /* Default topology's first VC is VC-0001 (stable numeric serial 1). */
    TEST_ASSERT_EQUAL_UINT32(1u, irr_sim_api_world_soil_sensor_serial());

    uint8_t out[512];
    (void)post("/api/v1/topology/vc/remove", "{\"pc\":1,\"line\":1,\"vc\":2}",
               out, sizeof(out));
    (void)post("/api/v1/topology/vc/remove", "{\"pc\":1,\"line\":1,\"vc\":1}",
               out, sizeof(out));
    (void)post("/api/v1/topology/vc/remove", "{\"pc\":1,\"line\":2,\"vc\":1}",
               out, sizeof(out));
    (void)post("/api/v1/topology/vc/remove", "{\"pc\":1,\"line\":3,\"vc\":1}",
               out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(0u, irr_sim_api_world_soil_sensor_serial());
}

static void test_settings_roundtrip(void)
{
    reset_topo();
    uint8_t out[512];
    size_t n = post("/api/v1/topology/settings", "{\"physical_sim\":false}",
                    out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"physical_sim\":false"));
}

static void test_wc_mutation(void)
{
    reset_topo();
    uint8_t out[512];
    size_t n = post("/api/v1/topology/wc", "{\"tank_water_ml\":12345}",
                    out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"wc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tank_water_ml\":12345"));
}

static void test_pc_mutation(void)
{
    reset_topo();
    uint8_t out[512];
    size_t n = post("/api/v1/topology/pc", "{\"pc\":1,\"pump_on\":true}",
                    out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pump_on\":true"));
}

static void test_line_mutation(void)
{
    reset_topo();
    uint8_t out[512];
    size_t n = post("/api/v1/topology/line",
                    "{\"pc\":1,\"line\":1,\"valve_open\":true}", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"line\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"valve_open\":true"));
}

static void test_vc_mutation(void)
{
    reset_topo();
    uint8_t out[512];
    size_t n = post("/api/v1/topology/vc",
                    "{\"pc\":1,\"line\":1,\"vc\":1,\"moisture_pct\":42}",
                    out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"vc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"moisture_pct\":42"));
}

static void test_vc_add_remove_renumber(void)
{
    reset_topo();
    uint8_t out[512];

    /* line 4 starts empty: add yields id 1 */
    (void)post("/api/v1/topology/vc/add", "{\"pc\":1,\"line\":4}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":1"));

    /* remove the first VC from line 1 (default 2 VCs) */
    (void)post("/api/v1/topology/vc/remove", "{\"pc\":1,\"line\":1,\"vc\":1}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    /* former vc 2 is now vc 1 */
    (void)post("/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":1,\"moisture_pct\":55}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    /* vc 2 no longer exists */
    (void)post("/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":2,\"moisture_pct\":55}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_vc_bound_30(void)
{
    reset_topo();
    uint8_t out[512];
    for (int i = 0; i < 30; i++) {
        (void)post("/api/v1/topology/vc/add", "{\"pc\":1,\"line\":4}",
                   out, sizeof(out));
    }
    (void)post("/api/v1/topology/vc/add", "{\"pc\":1,\"line\":4}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_unknown_ids_404(void)
{
    reset_topo();
    uint8_t out[512];
    (void)post("/api/v1/topology/pc", "{\"pc\":9,\"pump_on\":true}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    (void)post("/api/v1/topology/line", "{\"pc\":1,\"line\":5,\"valve_open\":true}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    (void)post("/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":99,\"moisture_pct\":1}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_malformed_400(void)
{
    reset_topo();
    uint8_t out[512];
    (void)post("/api/v1/topology/settings", "{\"bogus\":true}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "400"));
}

static void test_save_load_roundtrip(void)
{
    reset_topo();
    uint8_t out[512];

    (void)post("/api/v1/topology/settings", "{\"physical_sim\":false}",
               out, sizeof(out));
    (void)post("/api/v1/topology/save", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    /* mutate in-memory away from the saved state */
    (void)post("/api/v1/topology/settings", "{\"physical_sim\":true}",
               out, sizeof(out));

    (void)post("/api/v1/topology/load", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    uint8_t topo[65536];
    (void)get("/api/v1/topology", topo, sizeof(topo));
    TEST_ASSERT_NOT_NULL(strstr((char *)topo, "\"physical_sim\":false"));
}

int main(void)
{
    UNITY_BEGIN();

    char fixture[128];
    snprintf(fixture, sizeof(fixture), "/tmp/irr_simui_%d.json", (int)getpid());
    unlink(fixture); /* ensure a fresh default-topology start */
    irr_sim_api_set_fixture_path(fixture);
    irr_sim_api_init();

    pthread_t tid;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));
    usleep(200000);

    RUN_TEST(test_topology_shape);
    RUN_TEST(test_topology_revision_stable);
    RUN_TEST(test_topology_revision_tracks_content);
    RUN_TEST(test_sensor_history_retention_counters);
    RUN_TEST(test_soil_sensor_serial_getter);
    RUN_TEST(test_settings_roundtrip);
    RUN_TEST(test_wc_mutation);
    RUN_TEST(test_pc_mutation);
    RUN_TEST(test_line_mutation);
    RUN_TEST(test_vc_mutation);
    RUN_TEST(test_vc_add_remove_renumber);
    RUN_TEST(test_vc_bound_30);
    RUN_TEST(test_unknown_ids_404);
    RUN_TEST(test_malformed_400);
    RUN_TEST(test_save_load_roundtrip);

    unlink(fixture);
    return UNITY_END();
}

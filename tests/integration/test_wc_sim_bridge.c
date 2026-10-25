#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"
#include "sim/api/sim_api.h"

void setUp(void) {}
void tearDown(void) {}

#define WC_PORT 19082
#define SIM_PORT 19083

static size_t wc_count = 0;
static const irr_http_route_t *wc_routes = NULL;
static size_t sim_count = 0;
static const irr_http_route_t *sim_routes = NULL;

/* Single-threaded select() loop over both listeners (mirrors the merged
 * apps/sim_wc_server.cpp). */
static void *server_thread(void *arg)
{
    (void)arg;
    int wc_lfd = irr_socket_listen(WC_PORT);
    int sim_lfd = irr_socket_listen(SIM_PORT);
    if (wc_lfd < 0 || sim_lfd < 0) {
        return (void *)1;
    }
    int maxfd = wc_lfd > sim_lfd ? wc_lfd : sim_lfd;
    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(wc_lfd, &rfds);
        FD_SET(sim_lfd, &rfds);
        if (select(maxfd + 1, &rfds, NULL, NULL, NULL) < 0) {
            continue;
        }
        if (FD_ISSET(wc_lfd, &rfds)) {
            int cfd = irr_socket_accept(wc_lfd);
            if (cfd >= 0) {
                irr_http_stream_t stream;
                irr_socket_stream_init(&stream, cfd);
                irr_http_request_t req;
                (void)irr_http_serve(&stream, &req, wc_routes, wc_count);
                irr_socket_close(cfd);
            }
        }
        if (FD_ISSET(sim_lfd, &rfds)) {
            int cfd = irr_socket_accept(sim_lfd);
            if (cfd >= 0) {
                irr_http_stream_t stream;
                irr_socket_stream_init(&stream, cfd);
                irr_http_request_t req;
                (void)irr_http_serve(&stream, &req, sim_routes, sim_count);
                irr_socket_close(cfd);
            }
        }
        irr_sim_api_tick();
    }
}

static size_t request(uint16_t port, const char *text, uint8_t *out, size_t cap)
{
    int fd = irr_socket_connect(port);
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

static size_t get(uint16_t port, const char *path, uint8_t *out, size_t cap)
{
    char req[512];
    snprintf(req, sizeof(req), "GET %s HTTP/1.1\r\nHost: x\r\n\r\n", path);
    return request(port, req, out, cap);
}

static size_t post(uint16_t port, const char *path, const char *body,
                   uint8_t *out, size_t cap)
{
    char req[8192];
    snprintf(req, sizeof(req),
             "POST %s HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
             "Content-Length: %zu\r\n\r\n%s",
             path, strlen(body), body);
    return request(port, req, out, cap);
}

static void reset_sim(void)
{
    uint8_t out[512];
    (void)post(SIM_PORT, "/api/v1/control", "{\"action\":\"reset\"}",
               out, sizeof(out));
}

static void test_sim_tank_to_wc_capacity(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(SIM_PORT, "/api/v1/topology/wc", "{\"tank_water_ml\":12345}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/telemetry/current", out, sizeof(out));
    /* 12345 / 50000 * 100 = 24 (integer). */
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_pct\":24"));
}

static void test_sim_pump_to_wc_control(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(SIM_PORT, "/api/v1/topology/pc", "{\"pc\":1,\"pump_on\":true}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/control", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"running\":true"));
}

static void test_wc_pump_to_sim_topology(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(WC_PORT, "/api/v1/control/pump", "{\"run\":true}",
               out, sizeof(out));
    (void)get(SIM_PORT, "/api/v1/topology", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pump_on\":true"));
}

static void test_wc_valve_to_sim_line(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(WC_PORT, "/api/v1/control/valves", "{\"id\":1,\"open\":true}",
               out, sizeof(out));
    (void)get(SIM_PORT, "/api/v1/topology", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":1,\"valve_open\":true"));
}

static void test_sim_break_to_wc_degraded(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(SIM_PORT, "/api/v1/topology/line",
               "{\"pc\":1,\"line\":1,\"fault_break\":true}", out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"degraded\":true"));
}

static void test_unknown_valve_404(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(WC_PORT, "/api/v1/control/valves", "{\"id\":9,\"open\":true}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_sim_vc_add_to_wc_zones(void)
{
    reset_sim();
    uint8_t out[65536];
    /* Default topology seeds VC-0001..VC-0004; the next add is VC-0005, placed
     * on the empty line 4 as its first VC. */
    (void)post(SIM_PORT, "/api/v1/topology/vc/add", "{\"pc\":1,\"line\":4}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/config/zones", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"configured\":true"));
    TEST_ASSERT_NOT_NULL(
        strstr((char *)out,
               "\"id\":4,\"vcs\":[{\"id\":1,\"serial\":\"VC-0005\",\"online\":true,\"open\":false}]"));

    /* The WC derives one lane per discovered network. */
    (void)get(WC_PORT, "/api/v1/config/lanes", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"valve\":\"V04\""));
}

static void test_network_real(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)get(WC_PORT, "/api/v1/network", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"bus\":\"ok\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pc_count\":1"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"vc_count\":4"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"PC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"online\":true"));
}

static void test_devices_real(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)get(WC_PORT, "/api/v1/devices", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"found\":{\"pc\":1,\"vc\":4}"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":\"pc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"PC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":\"vc\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
}

static void test_telemetry_devices_real(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)get(WC_PORT, "/api/v1/telemetry/devices", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"light_lux\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"temp_mc\":22000"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"moisture_pct\":30"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pressure_pa\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pressure\":true"));
}

static void test_config_vc_unknown_404(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(WC_PORT, "/api/v1/config/vc", "{\"serial\":\"VC-9999\"}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_schedule_opens_vc(void)
{
    reset_sim();
    uint8_t out[65536];

    /* A daily schedule at 00:00 all-day is due at the sim's epoch 0. */
    (void)post(WC_PORT, "/api/v1/config/schedule",
               "{\"period\":\"allday\",\"start_time\":\"00:00\","
               "\"frequency_times\":1,\"frequency_per_days\":1}",
               out, sizeof(out));

    /* Drive a few sim ticks so the loop evaluates and applies VcOpen. */
    for (int i = 0; i < 5; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }

    /* The schedule-driven delivery opened the first VC on line 1. */
    (void)get(WC_PORT, "/api/v1/config/zones", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(
        strstr((char *)out,
               "\"serial\":\"VC-0001\",\"online\":true,\"open\":true"));

    /* The watering run state reports the claimed schedules (one per line). */
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":3"));
}

int main(void)
{
    UNITY_BEGIN();

    char fixture[128];
    snprintf(fixture, sizeof(fixture), "/tmp/irr_wc_sim_bridge_%d.json",
             (int)getpid());
    unlink(fixture); /* ensure a fresh default-topology start */
    irr_sim_api_set_fixture_path(fixture);
    irr_sim_api_init();
    irr_wc_api_init();
    irr_sim_api_set_watering_cfg_source(irr_wc_api_get_watering_cfg);

    irr_wc_world_source_t src;
    memset(&src, 0, sizeof(src));
    src.read = irr_sim_api_world_read;
    src.set_pump = irr_sim_api_world_set_pump;
    src.set_valve = irr_sim_api_world_set_valve;
    src.read_topology = irr_sim_api_world_read_topology;
    src.read_watering_status = irr_sim_api_world_read_watering_status;
    irr_wc_api_set_world_source(&src);

    wc_routes = irr_wc_api_routes(&wc_count);
    sim_routes = irr_sim_api_routes(&sim_count);

    pthread_t tid;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));
    usleep(300000);

    RUN_TEST(test_sim_tank_to_wc_capacity);
    RUN_TEST(test_sim_pump_to_wc_control);
    RUN_TEST(test_wc_pump_to_sim_topology);
    RUN_TEST(test_wc_valve_to_sim_line);
    RUN_TEST(test_sim_break_to_wc_degraded);
    RUN_TEST(test_unknown_valve_404);
    RUN_TEST(test_sim_vc_add_to_wc_zones);
    RUN_TEST(test_network_real);
    RUN_TEST(test_devices_real);
    RUN_TEST(test_telemetry_devices_real);
    RUN_TEST(test_config_vc_unknown_404);
    RUN_TEST(test_schedule_opens_vc);

    unlink(fixture);
    return UNITY_END();
}

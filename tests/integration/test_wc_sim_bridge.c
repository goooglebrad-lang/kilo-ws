// Requirements: SIM-T-008
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <netinet/in.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"
#include "sim/api/sim_api.h"
#include "tests/helpers/shared_owner_fixture.h"

void setUp(void) {}
void tearDown(void) {}

static uint16_t wc_port;
static uint16_t sim_port;
static int wc_listener;
static int sim_listener;
#define WC_PORT wc_port
#define SIM_PORT sim_port

static size_t wc_count = 0;
static const irr_http_route_t *wc_routes = NULL;
static size_t sim_count = 0;
static const irr_http_route_t *sim_routes = NULL;
static irr_http_route_t test_sim_routes[32];

/* Fixture operations run on the same owner thread as HTTP and world stepping. */
static void attach_owner(const irr_http_request_t *req, irr_http_response_t *resp)
{
    bool ok = req->body_len == 1 && req->body[0] >= '0' && req->body[0] <= '3' &&
        irr_test_owner_attach((unsigned)(req->body[0] - '0'));
    irr_http_respond_json(resp, ok ? 200 : 409, "{}", 2);
}

static void edit_owner(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    irr_http_respond_json(resp, irr_test_owner_edit_schedule() ? 200 : 409, "{}", 2);
}

static void owner_request(const irr_http_request_t *req, irr_http_response_t *resp)
{
    (void)req;
    char json[80];
    int n = snprintf(json, sizeof(json), "{\"volume_ul\":%llu}",
        (unsigned long long)irr_test_owner_requested_volume());
    irr_http_respond_json(resp, 200, json, (size_t)n);
}

/* Single-threaded select() loop over both listeners (mirrors the merged
 * apps/sim_wc_server.cpp). */
static atomic_int g_server_stop;

static void *server_thread(void *arg)
{
    (void)arg;
    int wc_lfd = wc_listener;
    int sim_lfd = sim_listener;
    int maxfd = wc_lfd > sim_lfd ? wc_lfd : sim_lfd;
    while (!g_server_stop) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(wc_lfd, &rfds);
        FD_SET(sim_lfd, &rfds);
        struct timeval tv = {0, 100000};
        int rc = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (rc < 0) {
            continue;
        }
        if (rc == 0) {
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
    irr_socket_close(wc_lfd);
    irr_socket_close(sim_lfd);
    return NULL;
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
    /* Physical-only cases may reset before explicit owner attachment. */
    (void)post(WC_PORT, "/api/v1/config/schedule",
               "{\"period\":\"allday\",\"start_time\":\"23:59\","
               "\"frequency\":{\"times\":1,\"per_days\":1},\"portion_ml\":1000,"
               "\"moisture\":{\"enabled\":false}}", out, sizeof(out));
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


static void test_pc_level_tank_fullness(void)
{
    reset_sim();
    uint8_t out[4096];

    /* Valid PC LEVEL over RS-485 sources the tank fullness. */
    (void)post(SIM_PORT, "/api/v1/topology/pc",
               "{\"pc\":1,\"level_ml\":12345,\"level_valid\":true}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/telemetry/current", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"level_valid\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_pct\":24"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"water_ml\":12345"));

    /* Stale/missing level falls back to the WC tank model, not fabricated. */
    (void)post(SIM_PORT, "/api/v1/topology/pc",
               "{\"pc\":1,\"level_valid\":false}", out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/telemetry/current", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"level_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"capacity_pct\":100"));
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
    TEST_ASSERT_NULL(strstr((char *)out, "200 OK"));
    (void)get(SIM_PORT, "/api/v1/topology", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pump_on\":false"));
}

static void test_uncommissioned_watering_inhibited(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(WC_PORT, "/api/v1/config/schedule",
        "{\"period\":\"allday\",\"start_time\":\"00:00\","
        "\"frequency_times\":1,\"frequency_per_days\":1}", out, sizeof(out));
    (void)post(WC_PORT, "/api/v1/watering/start", "{\"vc_serial\":\"VC-0001\"}",
        out, sizeof(out));
    TEST_ASSERT_NULL(strstr((char *)out, "200 OK"));
    for (int i = 0; i < 20; ++i) (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":0"));
}

static void test_idle_owner_cannot_be_replaced(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(SIM_PORT, "/test/owner/attach", "0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    const char *paths[] = {"/api/v1/topology/load", "/api/v1/topology/vc/add",
        "/api/v1/topology/vc/remove"};
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        (void)post(SIM_PORT, paths[i], "{\"pc\":1,\"line\":1,\"vc\":1}", out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    }
    (void)post(SIM_PORT, "/api/v1/topology/pc",
        "{\"pc\":1,\"serial\":\"PC-9999\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    (void)post(SIM_PORT, "/api/v1/topology/vc",
        "{\"pc\":1,\"line\":1,\"vc\":1,\"address\":9}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    (void)post(SIM_PORT, "/api/v1/control", "{\"action\":\"reset\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":5"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":false"));
}

static void test_wc_valve_to_sim_line(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(WC_PORT, "/api/v1/control/valves", "{\"id\":1,\"open\":true}",
                out, sizeof(out));
    TEST_ASSERT_NULL(strstr((char *)out, "200 OK"));
    (void)get(SIM_PORT, "/api/v1/topology", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"id\":1,\"valve_open\":false"));
}


static void test_driver_faults_api(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(SIM_PORT, "/api/v1/topology/driver-faults",
               "{\"target\":\"VC-0001\",\"overrun\":true,"
               "\"de_turnaround_ticks\":2,\"adc_latency_ticks\":3,"
               "\"teardrop\":false}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    (void)post(SIM_PORT, "/api/v1/topology/driver-faults",
               "{\"target\":\"VC-9999\",\"overrun\":true}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    reset_sim();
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
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pressure_pa\":null"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pressure\":false"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"pressure\":true"));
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

    /* Explicit 2026-01-15 06:00 clock and one due, commissioned schedule. */
    (void)post(SIM_PORT, "/test/owner/attach", "1", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    /* Drive a few sim ticks so the loop evaluates and applies VcOpen. */
    for (int i = 0; i < 5; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }

    /* The schedule-driven delivery opened the first VC on line 1. */
    (void)get(WC_PORT, "/api/v1/network", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(
        strstr((char *)out,
                "\"serial\":\"VC-0001\",\"line\":1,\"online\":true,\"open\":true"));

    /* Only the explicitly due destination is claimed. */
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":1"));

    /* Legacy writes cannot replace an attached owner's effective plan. */
    (void)post(WC_PORT, "/api/v1/config/schedule",
               "{\"period\":\"allday\",\"start_time\":\"01:00\","
               "\"frequency_times\":1,\"frequency_per_days\":1}",
               out, sizeof(out));
    TEST_ASSERT_NULL(strstr((char *)out, "200 OK"));
    (void)post(SIM_PORT, "/test/owner/edit", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"config_pending\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":1"));
    (void)post(WC_PORT, "/api/v1/config/schedule",
               "{\"period\":\"allday\",\"start_time\":\"00:00\","
               "\"frequency_times\":1,\"frequency_per_days\":1}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"config_pending\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":1"));
    (void)post(WC_PORT, "/api/v1/config/zones/retype",
               "{\"pc\":1,\"line\":1,\"kind\":1}", out, sizeof(out));
    TEST_ASSERT_NULL(strstr((char *)out, "200 OK")); /* cannot rebuild active cores */

    /* Advancing time must reach the actual PC core, not merely VC_OPEN. */
    int pumping = 0;
    for (int i = 0; i < 200 && !pumping; ++i) {
        (void)get(WC_PORT, "/api/v1/control", out, sizeof(out));
        pumping = strstr((char *)out, "\"running\":true") != NULL &&
            strstr((char *)out, "\"id\":1,\"open\":true") != NULL;
    }
    TEST_ASSERT_TRUE(pumping);
    (void)get(WC_PORT, "/api/v1/network", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"pump_cycles\":1"));
    (void)post(SIM_PORT, "/api/v1/control", "{\"action\":\"reset\"}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "409"));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":1"));
}


static void test_zone_monthly_schedule_binds(void)
{
    reset_sim();
    uint8_t out[65536];

    (void)post(SIM_PORT, "/test/owner/attach", "3", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    for (int i = 0; i < 5; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }

    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"recur\":4"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"day_of_month\":15"));
}


static void test_zone_retype_real(void)
{
    reset_sim();
    uint8_t out[65536];

    (void)post(WC_PORT, "/api/v1/config/zones/retype",
               "{\"pc\":1,\"line\":1,\"kind\":1}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));

    (void)get(WC_PORT, "/api/v1/config/zones", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"network_type\":\"trunk\""));

    /* Unknown line -> 404, and the type stays unchanged. */
    (void)post(WC_PORT, "/api/v1/config/zones/retype",
               "{\"pc\":1,\"line\":9,\"kind\":2}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));

    /* Unknown network type -> 404. */
    (void)post(WC_PORT, "/api/v1/config/zones/retype",
               "{\"pc\":1,\"line\":1,\"kind\":9}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

static void test_config_settings_real(void)
{
    reset_sim();
    uint8_t out[4096];
    (void)post(WC_PORT, "/api/v1/config/settings",
               "{\"diagnostic_mode\":true,\"poll_period_ms\":250}", out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/config/settings", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"diagnostic_mode\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"poll_period_ms\":250"));
}

static void test_zone_edit_real(void)
{
    reset_sim();
    uint8_t out[65536];
    /* Add a VC on line 4 -> VC-0005 appears in the product zone tree. */
    (void)post(WC_PORT, "/api/v1/config/zones/add", "{\"pc\":1,\"line\":4}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/config/zones", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"serial\":\"VC-0005\""));

    /* Remove it again. */
    (void)post(WC_PORT, "/api/v1/config/zones/remove", "{\"pc\":1,\"line\":4,\"vc\":1}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/config/zones", out, sizeof(out));
    TEST_ASSERT_NULL(strstr((char *)out, "\"serial\":\"VC-0005\""));
}

static void test_manual_watering_real(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(SIM_PORT, "/test/owner/attach", "0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    /* Run past the configured 60-second duration before admission. The new
     * deadline is relative to this request, not simulator epoch zero. */
    (void)post(SIM_PORT, "/api/v1/control", "{\"action\":\"speed\",\"speed\":100000}",
        out, sizeof(out));
    for (int i = 0; i < 70; ++i) (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    (void)post(SIM_PORT, "/api/v1/control", "{\"action\":\"speed\",\"speed\":1000}",
        out, sizeof(out));
    (void)post(WC_PORT, "/api/v1/watering/start", "{\"vc_serial\":\"VC-0001\"}",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));
    (void)get(SIM_PORT, "/test/owner/request", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"volume_ul\":20000"));

    /* Drive a few ticks to let the loop advance. */
    for (int i = 0; i < 3; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }
    (void)post(WC_PORT, "/api/v1/watering/stop", "{\"vc_serial\":\"VC-0001\"}",
                out, sizeof(out));
    /* STOP is asynchronous; allow bounded isolation to finish. */
    for (int i = 0; i < 200; ++i) {
        (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
        if (strstr((char *)out, "\"active\":false") != NULL) break;
    }
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":false"));
    (void)get(WC_PORT, "/api/v1/control", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"running\":false"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"open\":true"));
}

static void test_power_pump_select_real(void)
{
    reset_sim();
    uint8_t out[2048];
    (void)post(WC_PORT, "/api/v1/control/power", "{\"line\":\"pwr1\",\"on\":true}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));

    (void)post(WC_PORT, "/api/v1/control/pump/select", "{\"pump\":\"reserve\"}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active_pump\":2"));

    (void)post(WC_PORT, "/api/v1/stats/reset", "{\"scope\":\"all\"}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));
}

static void test_network_stats_and_faults(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(SIM_PORT, "/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":1,\"faults\":{\"valve\":false,"
               "\"pressure_sensor\":false,\"temp\":false,\"light\":false,"
               "\"moisture\":true}}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/network", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"crc_errors\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"retries\":"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"moisture_sensor\""));
}

static void test_sensor_history(void)
{
    reset_sim();
    uint8_t out[65536];
    /* Speed up so each tick advances ~1 s, sampling the rolling sensor ring. */
    (void)post(SIM_PORT, "/api/v1/control",
               "{\"action\":\"speed\",\"speed\":100000}", out, sizeof(out));
    for (int i = 0; i < 5; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }
    (void)get(WC_PORT,
              "/api/v1/history/telemetry?device=VC-0001&sensor=moisture"
              "&start=0&end=100&bucket=10",
              out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"device\":\"VC-0001\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"sensor\":\"moisture\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"buckets\":["));
    (void)post(SIM_PORT, "/api/v1/control",
               "{\"action\":\"speed\",\"speed\":1000}", out, sizeof(out));
}

static void test_pressure_diff_fault(void)
{
    reset_sim();
    uint8_t out[65536];
    (void)post(SIM_PORT, "/test/owner/attach", "0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    /* A leak drops the outlet pressure (PRESS2) so PRESS1/PRESS2 disagree. */
    (void)post(SIM_PORT, "/api/v1/topology/pc",
               "{\"pc\":1,\"faults\":{\"leak\":true,\"config_storage\":false,"
               "\"pump\":false,\"valve\":false,\"water_meter\":false,"
               "\"rs485\":false,\"flow\":false}}",
               out, sizeof(out));
    (void)post(WC_PORT, "/api/v1/watering/start", "{\"vc_serial\":\"VC-0001\"}",
               out, sizeof(out));
    /* Drive the delivery until the PC is pumping against the leak. */
    int found = 0;
    for (int i = 0; i < 500 && !found; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
        (void)get(WC_PORT, "/api/v1/network", out, sizeof(out));
        found = strstr((char *)out, "\"pressure_diff\"") != NULL;
    }
    TEST_ASSERT_TRUE(found);
}

static void test_fault_event_log(void)
{
    reset_sim();
    uint8_t out[65536];
    /* Prime the fault snapshot. */
    (void)get(WC_PORT, "/api/v1/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_valid\":false"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"time_epoch_s\":null"));
    /* Inject a fault no other test sets, then observe it as a history event. */
    (void)post(SIM_PORT, "/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":1,\"faults\":{\"valve\":false,"
                "\"pressure_sensor\":false,\"temp\":true,\"light\":false,"
                "\"moisture\":false}}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    (void)get(WC_PORT, "/api/v1/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    /* No controller clock is registered in this fixture. The legacy logs
     * query excludes unknown time, even without explicit range parameters. */
    (void)get(WC_PORT, "/api/v1/history/logs?channel=event&limit=20",
              out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
    const char *sources[] = {"hot", "sd"};
    for (unsigned i = 0; i < 2u; ++i) {
        char path[160];
        snprintf(path, sizeof(path), "/api/v1/history/pages?source=%s&channel=event", sources[i]);
        (void)get(WC_PORT, path, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"channel\":\"event\""));
        TEST_ASSERT_NOT_NULL(strstr((char *)out,
            "\"ts_epoch\":\"0\",\"value\":303,\"flags\":2,\"time_valid\":false,\"sample_valid\":true"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":1"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"matching_count\":1,\"returned_count\":1"));
        /* Unknown time must not match a UTC range containing zero or uptime. */
        snprintf(path, sizeof(path),
            "/api/v1/history/pages?source=%s&channel=event&start=0&end=1800000000", sources[i]);
        (void)get(WC_PORT, path, out, sizeof(out));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"entries\":[]"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_count\":1"));
        TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"unknown_time_policy\":\"excluded\""));
    }
}

/* A legacy run can predate owner attachment. This exercises the real simulator
 * watering callback, not a physical check executor or the operations callback. */
static void test_simulator_abort_leaves_legacy_check_report_unchanged(void)
{
    uint8_t out[4096];
    char before[512];
    (void)post(WC_PORT, "/api/v1/check-runs", "{\"checks\":[1,2]}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "201 Created"));
    (void)get(WC_PORT, "/api/v1/check-runs", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_NOT_NULL(strstr(body, "\"status\":\"running\""));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"planned\":[1,2]"));
    TEST_ASSERT_NOT_NULL(strstr(body, "\"results\":[]"));
    TEST_ASSERT_TRUE(strlen(body + 4) < sizeof(before));
    strcpy(before, body + 4);

    (void)post(SIM_PORT, "/test/owner/attach", "0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    /* The bridge does not install sim_wc_server's operation source. */
    (void)post(WC_PORT, "/api/v1/operations/abort", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503 Service Unavailable"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"abort_unavailable\""));
    (void)get(WC_PORT, "/api/v1/check-runs", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_EQUAL_STRING(before, body + 4);
    TEST_ASSERT_TRUE(strlen(body + 4) < sizeof(before));
    strcpy(before, body + 4);
    (void)post(WC_PORT, "/api/v1/watering/abort", "{}", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"abort_requested\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"completion\":\"pending\""));

    /* Known report-state gap only; no physical cancellation is established. */
    (void)get(WC_PORT, "/api/v1/check-runs", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    TEST_ASSERT_EQUAL_STRING(before, body + 4);
}

static void (*current_case)(void);

/* These cases execute entirely on the owner thread, without HTTP proof hooks. */
static void test_model_session_opt_in_and_sticky_attachment(void)
{
    TEST_ASSERT_FALSE(irr_sim_api_configure_model_sessions(false, 41, 100000, 50000));
    TEST_ASSERT_FALSE(irr_sim_api_configure_model_sessions(true, 0, 100000, 50000));
    TEST_ASSERT_FALSE(irr_sim_api_configure_model_sessions(true, 41, -1, 50000));
    TEST_ASSERT_TRUE(irr_sim_api_configure_model_sessions(true, 41, 100000, 50000));
    for (unsigned i = 0; i < 15; ++i) irr_sim_api_tick();
    TEST_ASSERT_FALSE(irr_sim_api_world_watering_cmd(IRR_WC_WATER_START, 1, 5000));
    TEST_ASSERT_TRUE(irr_test_owner_attach(0));
    irr_sim_api_tick();
    TEST_ASSERT_TRUE(irr_test_owner_has_quiescence(0x80000001u));
    TEST_ASSERT_FALSE(irr_test_owner_has_quiescence(0x80000002u));
    TEST_ASSERT_FALSE(irr_sim_api_configure_model_sessions(true, 42, 100000, 50000));
    const irr_time_us now = irr_sim_api_now_us();
    irr_sim_api_init();
    TEST_ASSERT_EQUAL_INT64(now, irr_sim_api_now_us());
    TEST_ASSERT_FALSE(irr_sim_api_configure_model_sessions(true, 42, 100000, 50000));
}

static void test_model_session_default_has_no_certificate(void)
{
    TEST_ASSERT_TRUE(irr_test_owner_attach(0));
    for (unsigned i = 0; i < 15; ++i) irr_sim_api_tick();
    TEST_ASSERT_FALSE(irr_test_owner_has_quiescence(0x80000001u));
}

static void run_case_body(void)
{
    char fixture[128];
    snprintf(fixture, sizeof(fixture), "/tmp/irr_wc_sim_bridge_%d.json",
             (int)getpid());
    unlink(fixture); /* ensure a fresh default-topology start */
    irr_sim_api_set_fixture_path(fixture);
    irr_sim_api_init();
    if (current_case == test_model_session_opt_in_and_sticky_attachment ||
        current_case == test_model_session_default_has_no_certificate) {
        current_case();
        unlink(fixture);
        return;
    }
    irr_wc_api_init();
    irr_sim_api_set_watering_cfg_source(irr_wc_api_get_watering_cfg);

    irr_wc_world_source_t src;
    memset(&src, 0, sizeof(src));
    src.read = irr_sim_api_world_read;
    src.set_pump = irr_sim_api_world_set_pump;
    src.set_valve = irr_sim_api_world_set_valve;
    src.read_topology = irr_sim_api_world_read_topology;
    src.read_watering_status = irr_sim_api_world_read_watering_status;
    src.set_power = irr_sim_api_world_set_power;
    src.poweroff = irr_sim_api_world_poweroff;
    src.set_pump_select = irr_sim_api_world_set_pump_select;
    src.reset_stats = irr_sim_api_world_reset_stats;
    src.watering_cmd = irr_sim_api_world_watering_cmd;
    src.zone_cmd = irr_sim_api_world_zone_cmd;
    src.read_sensor_history = irr_sim_api_world_read_sensor_history;
    irr_wc_api_set_world_source(&src);

    wc_routes = irr_wc_api_routes(&wc_count);
    sim_routes = irr_sim_api_routes(&sim_count);
    TEST_ASSERT_TRUE(sim_count + 3 <= sizeof(test_sim_routes) / sizeof(test_sim_routes[0]));
    memcpy(test_sim_routes, sim_routes, sim_count * sizeof(*sim_routes));
    test_sim_routes[sim_count++] = (irr_http_route_t){"POST", "/test/owner/attach", attach_owner};
    test_sim_routes[sim_count++] = (irr_http_route_t){"POST", "/test/owner/edit", edit_owner};
    test_sim_routes[sim_count++] = (irr_http_route_t){"GET", "/test/owner/request", owner_request};
    sim_routes = test_sim_routes;

    pthread_t tid;
    /* Bind and retain OS-assigned ports before publishing them to the client. */
    wc_listener = irr_socket_listen(0);
    sim_listener = irr_socket_listen(0);
    TEST_ASSERT_TRUE(wc_listener >= 0 && sim_listener >= 0);
    struct sockaddr_in address;
    socklen_t length = sizeof(address);
    TEST_ASSERT_EQUAL_INT(0, getsockname(wc_listener, (struct sockaddr *)&address, &length));
    wc_port = ntohs(address.sin_port);
    length = sizeof(address);
    TEST_ASSERT_EQUAL_INT(0, getsockname(sim_listener, (struct sockaddr *)&address, &length));
    sim_port = ntohs(address.sin_port);
    g_server_stop = 0;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));

    current_case();
    g_server_stop = 1;
    pthread_join(tid, NULL);
    unlink(fixture);
}

static void run_isolated(void)
{
    /* Fresh processes model process-lifetime ownership without a detach/reset
     * backdoor, and fork before any server thread or socket exists. */
    fflush(NULL);
    pid_t pid = fork();
    TEST_ASSERT_TRUE(pid >= 0);
    if (pid == 0) {
        if (TEST_PROTECT()) {
            setUp();
            run_case_body();
        }
        if (TEST_PROTECT()) tearDown();
        const int failed = Unity.CurrentTestFailed || Unity.CurrentTestIgnored;
        if (failed) UnityConcludeTest();
        fflush(NULL);
        _exit(failed ? 1 : 0);
    }
    int status = 0;
    TEST_ASSERT_EQUAL_INT(pid, waitpid(pid, &status, 0));
    TEST_ASSERT_TRUE_MESSAGE(WIFEXITED(status) && WEXITSTATUS(status) == 0,
        "isolated bridge case failed");
}

#undef RUN_TEST
#define RUN_TEST(test) do { current_case = test; UnityDefaultTestRun(run_isolated, #test, __LINE__); } while (0)

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_model_session_opt_in_and_sticky_attachment);
    RUN_TEST(test_model_session_default_has_no_certificate);
    RUN_TEST(test_simulator_abort_leaves_legacy_check_report_unchanged);

    RUN_TEST(test_sim_tank_to_wc_capacity);
    RUN_TEST(test_pc_level_tank_fullness);
    RUN_TEST(test_sim_pump_to_wc_control);
    RUN_TEST(test_wc_pump_to_sim_topology);
    RUN_TEST(test_wc_valve_to_sim_line);
    RUN_TEST(test_uncommissioned_watering_inhibited);
    RUN_TEST(test_idle_owner_cannot_be_replaced);
    RUN_TEST(test_sim_break_to_wc_degraded);
    RUN_TEST(test_driver_faults_api);
    RUN_TEST(test_unknown_valve_404);
    RUN_TEST(test_sim_vc_add_to_wc_zones);
    RUN_TEST(test_network_real);
    RUN_TEST(test_devices_real);
    RUN_TEST(test_telemetry_devices_real);
    RUN_TEST(test_config_vc_unknown_404);
    RUN_TEST(test_schedule_opens_vc);
    RUN_TEST(test_zone_monthly_schedule_binds);
    RUN_TEST(test_zone_retype_real);
    RUN_TEST(test_config_settings_real);
    RUN_TEST(test_zone_edit_real);
    RUN_TEST(test_manual_watering_real);
    RUN_TEST(test_power_pump_select_real);
    RUN_TEST(test_network_stats_and_faults);
    RUN_TEST(test_sensor_history);
    RUN_TEST(test_pressure_diff_fault);
    RUN_TEST(test_fault_event_log);

    return UNITY_END();
}

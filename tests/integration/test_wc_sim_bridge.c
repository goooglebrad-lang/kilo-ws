// Requirements: SIM-T-008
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
static volatile int g_server_stop;

static void *server_thread(void *arg)
{
    (void)arg;
    int wc_lfd = irr_socket_listen(WC_PORT);
    int sim_lfd = irr_socket_listen(SIM_PORT);
    if (wc_lfd < 0 || sim_lfd < 0) {
        return (void *)1;
    }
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
    /* WC config survives a simulator world reset. Make the next fresh owner
     * idle before resetting, rather than depending on a previous test's active
     * midnight schedule being destructively replaced by a topology edit. */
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

    /* Only the active destination is claimed. The remaining four cannot fit
     * behind its worst-case deadline with their unchanged 60-second expiry;
     * they remain eligible for a later tick, rather than being claimed early. */
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"schedules_claimed\":1"));

    /* Saving a different schedule must not replace the active coordinator. */
    (void)post(WC_PORT, "/api/v1/config/schedule",
               "{\"period\":\"allday\",\"start_time\":\"01:00\","
               "\"frequency_times\":1,\"frequency_per_days\":1}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    (void)get(WC_PORT, "/api/v1/watering/status", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"config_pending\":true"));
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
}


static void test_zone_monthly_schedule_binds(void)
{
    reset_sim();
    uint8_t out[65536];

    (void)post(WC_PORT, "/api/v1/config/zones",
               "{\"vc_serial\":\"VC-0001\",\"volume_ml\":100,"
               "\"schedule\":{\"period\":\"allday\",\"start_time\":\"00:00\","
               "\"weekday_mask\":127,\"interval_days\":15,"
               "\"interval_basis\":\"month\"}}",
               out, sizeof(out));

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
    (void)post(WC_PORT, "/api/v1/watering/start", "{\"vc_serial\":\"VC-0001\"}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));

    /* Drive a few ticks to let the loop advance. */
    for (int i = 0; i < 3; i++) {
        (void)get(SIM_PORT, "/api/v1/engine", out, sizeof(out));
    }
    (void)post(WC_PORT, "/api/v1/watering/stop", "{\"vc_serial\":\"VC-0001\"}",
               out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":false"));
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
    /* Inject a fault no other test sets, then observe it as a history event. */
    (void)post(SIM_PORT, "/api/v1/topology/vc",
               "{\"pc\":1,\"line\":1,\"vc\":1,\"faults\":{\"valve\":false,"
               "\"pressure_sensor\":false,\"temp\":true,\"light\":false,"
               "\"moisture\":false}}",
               out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/status", out, sizeof(out));
    (void)get(WC_PORT, "/api/v1/history/logs?channel=event&limit=20",
              out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"channel\":\"event\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"value\":303"));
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

    pthread_t tid;
    g_server_stop = 0;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));
    usleep(300000);

    RUN_TEST(test_sim_tank_to_wc_capacity);
    RUN_TEST(test_pc_level_tank_fullness);
    RUN_TEST(test_sim_pump_to_wc_control);
    RUN_TEST(test_wc_pump_to_sim_topology);
    RUN_TEST(test_wc_valve_to_sim_line);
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

    g_server_stop = 1;
    pthread_join(tid, NULL);
    unlink(fixture);
    return UNITY_END();
}

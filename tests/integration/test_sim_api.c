// Requirements: SIM-F-001
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "hal/host/socket.h"
#include "sim/api/sim_api.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

#define TEST_PORT 18081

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

static size_t request(const char *text, uint8_t *out, size_t cap)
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

static void test_world_ground_truth(void)
{
    uint8_t out[512];
    size_t n = request("GET /api/v1/world HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tank_l\""));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"residual_ml\""));
}

static void test_world_edit(void)
{
    uint8_t out[512];
    size_t n = request("POST /api/v1/world HTTP/1.1\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: 18\r\n\r\n"
                       "{\"tank_add_l\":500}",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));
}

static void test_fault_inject_clear(void)
{
    uint8_t out[512];
    size_t n = request("POST /api/v1/faults HTTP/1.1\r\n"
                       "Content-Type: application/json\r\n"
                       "Content-Length: 32\r\n\r\n"
                       "{\"scope\":1,\"id\":1,\"active\":true}",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));

    n = request("POST /api/v1/faults HTTP/1.1\r\n"
                "Content-Type: application/json\r\n"
                "Content-Length: 33\r\n\r\n"
                "{\"scope\":1,\"id\":1,\"active\":false}",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":false"));
}

static void test_pause_step_reset(void)
{
    uint8_t out[512];
    /* Pause. */
    request("POST /api/v1/control HTTP/1.1\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: 18\r\n\r\n"
            "{\"action\":\"pause\"}",
            out, sizeof(out));

    /* Read engine steps. */
    (void)request("GET /api/v1/engine HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"paused\":true"));

    /* Tick in-process while paused: steps must not advance. */
    irr_sim_api_tick();
    irr_sim_api_tick();
    (void)request("GET /api/v1/engine HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"steps\":0"));

    /* Step once. */
    request("POST /api/v1/control HTTP/1.1\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: 17\r\n\r\n"
            "{\"action\":\"step\"}",
            out, sizeof(out));
    (void)request("GET /api/v1/engine HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"steps\":1"));

    /* Reset. */
    request("POST /api/v1/control HTTP/1.1\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: 18\r\n\r\n"
            "{\"action\":\"reset\"}",
            out, sizeof(out));
    (void)request("GET /api/v1/engine HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"steps\":0"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"generation\":2"));
}

static void test_scenario_run(void)
{
    uint8_t out[512];
    size_t n = request("POST /api/v1/scenarios/run HTTP/1.1\r\n"
                       "Content-Length: 0\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "503"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "scenario_service_unavailable"));
    TEST_ASSERT_NULL(strstr((char *)out, "builtin-reach"));
    TEST_ASSERT_NULL(strstr((char *)out, "\"ok\":true"));
    irr_sim_scenario_source_t incomplete = {0};
    TEST_ASSERT_FALSE(irr_sim_api_set_scenario_source(&incomplete));
}

int main(void)
{
    UNITY_BEGIN();

    irr_sim_api_init();

    pthread_t tid;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, NULL));
    usleep(200000);

    RUN_TEST(test_world_ground_truth);
    RUN_TEST(test_world_edit);
    RUN_TEST(test_fault_inject_clear);
    RUN_TEST(test_pause_step_reset);
    RUN_TEST(test_scenario_run);

    return UNITY_END();
}

// Requirements: UI-T-005
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <netinet/in.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "sim/api/sim_api.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

static uint16_t wc_port, sim_port;
#define WC_PORT wc_port
#define SIM_PORT sim_port
static atomic_int server_stop;

typedef struct {
    const irr_http_route_t *routes;
    size_t count;
    int listener;
    void (*tick)(void);
} server_cfg_t;

static void *server_thread(void *arg)
{
    const server_cfg_t *cfg = (const server_cfg_t *)arg;
    int maxfd = cfg[0].listener > cfg[1].listener ? cfg[0].listener : cfg[1].listener;
    /* Match production: two listeners, one owner execution domain. */
    while (!atomic_load(&server_stop)) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(cfg[0].listener, &readable);
        FD_SET(cfg[1].listener, &readable);
        struct timeval timeout = {0, 100000};
        if (select(maxfd + 1, &readable, NULL, NULL, &timeout) < 0) continue;
        for (unsigned i = 0; i < 2; ++i) {
            if (FD_ISSET(cfg[i].listener, &readable)) {
                int cfd = irr_socket_accept(cfg[i].listener);
                if (cfd >= 0) {
                    irr_http_stream_t stream;
                    irr_socket_stream_init(&stream, cfd);
                    irr_http_request_t req;
                    (void)irr_http_serve(&stream, &req, cfg[i].routes, cfg[i].count);
                    irr_socket_close(cfd);
                }
            }
        }
        if (cfg[1].tick != NULL) cfg[1].tick();
    }
    return NULL;
}

static size_t request(uint16_t port, const char *text, uint8_t *out, size_t cap)
{
    int fd = irr_socket_connect(port);
    TEST_ASSERT_TRUE(fd >= 0);
    struct timeval timeout = {2, 0};
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)));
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

static void test_concurrent_wc_and_sim(void)
{
    uint8_t out[2048];

    /* Control traffic + history reads on the WC listener. */
    size_t n = request(WC_PORT, "GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"state\":\"ready\""));

    n = request(WC_PORT, "POST /api/v1/check-runs HTTP/1.1\r\n"
                         "Content-Type: application/json\r\n"
                         "Content-Length: 18\r\n\r\n"
                         "{\"checks\":[1,2,3]}",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "run_id"));

    n = request(WC_PORT, "GET /api/v1/history/telemetry?start=1000&end=1200&bucket=100 HTTP/1.1\r\n"
                         "Host: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mean\":20"));

    /* Fault injection + ground truth on the simulator listener (separate). */
    n = request(SIM_PORT, "POST /api/v1/faults HTTP/1.1\r\n"
                          "Content-Type: application/json\r\n"
                          "Content-Length: 32\r\n\r\n"
                          "{\"scope\":1,\"id\":1,\"active\":true}",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"active\":true"));

    n = request(SIM_PORT, "GET /api/v1/world HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"tank_l\""));
    /* Ground truth stays on the simulator listener, not the WC listener. */
    TEST_ASSERT_NULL(strstr((char *)out, "run_id"));

    /* WC status still healthy after concurrent simulator activity. */
    n = request(WC_PORT, "GET /api/v1/status HTTP/1.1\r\nHost: x\r\n\r\n",
                out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"ok\":true"));
}

static void test_control_vs_checkrun(void)
{
    uint8_t out[2048];

    /* A control mutation and a check-run start serialize without corrupting
     * either listener's state. */
    (void)request(WC_PORT, "POST /api/v1/control/mode HTTP/1.1\r\n"
                           "Content-Type: application/json\r\n"
                           "Content-Length: 16\r\n\r\n"
                           "{\"mode\":\"slave\"}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"slave\""));

    (void)request(WC_PORT, "POST /api/v1/check-runs HTTP/1.1\r\n"
                           "Content-Type: application/json\r\n"
                           "Content-Length: 18\r\n\r\n"
                           "{\"checks\":[1,2,3]}",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "run_id"));

    /* Control state survives the concurrent check-run traffic. */
    (void)request(WC_PORT, "GET /api/v1/control HTTP/1.1\r\nHost: x\r\n\r\n",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "\"mode\":\"slave\""));

    (void)request(WC_PORT, "POST /api/v1/check-runs/cancel HTTP/1.1\r\nHost: x\r\n\r\n",
                  out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "cancelled"));
}

static int listener(uint16_t *port)
{
    int fd = irr_socket_listen(0);
    struct sockaddr_in address;
    socklen_t len = sizeof(address);
    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, getsockname(fd, (struct sockaddr *)&address, &len));
    *port = ntohs(address.sin_port);
    return fd;
}

int main(void)
{
    UNITY_BEGIN();

    irr_wc_api_init();
    irr_wc_api_append_telemetry(1000, 10, 0x03);
    irr_wc_api_append_telemetry(1050, 20, 0x03);
    irr_wc_api_append_telemetry(1099, 30, 0x03);
    irr_sim_api_init();

    size_t wc_count = 0;
    const irr_http_route_t *wc_routes = irr_wc_api_routes(&wc_count);
    size_t sim_count = 0;
    const irr_http_route_t *sim_routes = irr_sim_api_routes(&sim_count);

    server_cfg_t cfg[] = {
        {wc_routes, wc_count, listener(&wc_port), NULL},
        {sim_routes, sim_count, listener(&sim_port), irr_sim_api_tick}
    };
    pthread_t tid;
    atomic_store(&server_stop, 0);
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&tid, NULL, server_thread, cfg));

    RUN_TEST(test_control_vs_checkrun);
    RUN_TEST(test_concurrent_wc_and_sim);

    atomic_store(&server_stop, 1);
    TEST_ASSERT_EQUAL_INT(0, pthread_join(tid, NULL));
    irr_socket_close(cfg[0].listener);
    irr_socket_close(cfg[1].listener);
    return UNITY_END();
}

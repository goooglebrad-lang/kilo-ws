#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "apps/static_files.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

#define TEST_PORT 18090

static const char *g_dir = ".";

static void serve_fallback(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(g_dir, req, resp);
}

static void *server_thread(void *arg)
{
    (void)arg;
    irr_http_route_t no_routes[1] = {{NULL, NULL, NULL}};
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
        (void)irr_http_serve_ex(&stream, &req, no_routes, 0, serve_fallback);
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

static void start_server(const char *dir)
{
    g_dir = dir;
    pthread_t th;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&th, NULL, server_thread, NULL));
    pthread_detach(th);
    usleep(50000);
}

static bool file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void test_source_tree_serves_index(void)
{
    start_server(IRR_TEST_WEBUI_SRC);

    uint8_t out[8192];
    size_t n = request("GET / HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Content-Type: text/html; charset=utf-8"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "TIS Web FrontEnd"));
    TEST_ASSERT_NULL(strstr((char *)out, "Content-Encoding: gzip"));
}

#ifdef IRR_TEST_WEBUI_DIST
static void test_minified_dist_tree_exists(void)
{
    char path[1024];
    const char *files[] = {"index.html", "style.css", "js/app.js"};
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", IRR_TEST_WEBUI_DIST, files[i]);
        TEST_ASSERT_TRUE_MESSAGE(file_exists(path), path);
        snprintf(path, sizeof(path), "%s/%s.gz", IRR_TEST_WEBUI_DIST, files[i]);
        TEST_ASSERT_TRUE_MESSAGE(file_exists(path), path);
    }
}

static void test_dist_serves_gzip(void)
{
    start_server(IRR_TEST_WEBUI_DIST);

    uint8_t out[16384];
    size_t n = request("GET / HTTP/1.1\r\nHost: x\r\nAccept-Encoding: gzip\r\n\r\n",
                       out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Content-Type: text/html; charset=utf-8"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "Content-Encoding: gzip"));

    const char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    body += 4;
    TEST_ASSERT_EQUAL_HEX8(0x1f, (uint8_t)body[0]);
    TEST_ASSERT_EQUAL_HEX8(0x8b, (uint8_t)body[1]);
}

static void test_dist_serves_plain_when_not_accepted(void)
{
    start_server(IRR_TEST_WEBUI_DIST);

    uint8_t out[16384];
    size_t n = request("GET /js/app.js HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "application/javascript"));
    TEST_ASSERT_NULL(strstr((char *)out, "Content-Encoding: gzip"));
}
#endif

static void test_path_traversal_rejected(void)
{
    start_server(IRR_TEST_WEBUI_SRC);

    uint8_t out[1024];
    size_t n = request("GET /../secret HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "404"));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_source_tree_serves_index);
#ifdef IRR_TEST_WEBUI_DIST
    RUN_TEST(test_minified_dist_tree_exists);
    RUN_TEST(test_dist_serves_gzip);
    RUN_TEST(test_dist_serves_plain_when_not_accepted);
#endif
    RUN_TEST(test_path_traversal_rejected);
    return UNITY_END();
}

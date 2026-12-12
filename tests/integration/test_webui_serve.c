// Requirements: UI-T-003, UI-T-004
#define _DEFAULT_SOURCE 1

#include "unity.h"

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "apps/static_files.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"

void setUp(void) {}
void tearDown(void) {}

static const char *g_dir = ".";
static int g_listen_fd;

static void serve_fallback(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(g_dir, req, resp);
}

static void *server_thread(void *arg)
{
    (void)arg;
    irr_http_route_t no_routes[1] = {{NULL, NULL, NULL}};
    int cfd = irr_socket_accept(g_listen_fd);
    if (cfd < 0) {
        return (void *)1;
    }
    const struct timeval timeout = {.tv_sec = 5, .tv_usec = 0};
    (void)setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    (void)setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    irr_http_stream_t stream;
    irr_socket_stream_init(&stream, cfd);
    irr_http_request_t req;
    (void)irr_http_serve_ex(&stream, &req, no_routes, 0, serve_fallback);
    irr_socket_close(cfd);
    return NULL;
}

static size_t request(const char *text, uint8_t *out, size_t cap)
{
    /* One joined server per request: no detached listeners, shared-dir races,
     * fixed-port conflicts or startup sleeps. */
    g_listen_fd = irr_socket_listen(0);
    TEST_ASSERT_TRUE(g_listen_fd >= 0);
    struct sockaddr_in addr;
    socklen_t addr_len = sizeof(addr);
    TEST_ASSERT_EQUAL_INT(0, getsockname(g_listen_fd, (struct sockaddr *)&addr, &addr_len));
    pthread_t th;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&th, NULL, server_thread, NULL));
    int fd = irr_socket_connect(ntohs(addr.sin_port));
    TEST_ASSERT_TRUE(fd >= 0);
    const struct timeval timeout = {.tv_sec = 5, .tv_usec = 0};
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)));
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
    void *result = NULL;
    TEST_ASSERT_EQUAL_INT(0, pthread_join(th, &result));
    irr_socket_close(g_listen_fd);
    TEST_ASSERT_NULL(result);
    return total;
}

static void start_server(const char *dir)
{
    g_dir = dir;
}

static void assert_asset(const char *dir, const char *asset, const char *encoding,
                         bool gzip)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s%s", dir, asset, gzip ? ".gz" : "");
    static uint8_t expected[262144];
    FILE *f = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, path);
    size_t expected_len = fread(expected, 1u, sizeof(expected), f);
    int extra = fgetc(f);
    int read_error = ferror(f);
    fclose(f);
    TEST_ASSERT_EQUAL_INT_MESSAGE(EOF, extra, path);
    TEST_ASSERT_EQUAL_INT(0, read_error);
    TEST_ASSERT_TRUE_MESSAGE(expected_len > 0, path);
    if (gzip) {
        TEST_ASSERT_TRUE_MESSAGE(expected_len >= 2u, path);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x1f, expected[0], path);
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0x8b, expected[1], path);
    }

    char text[512];
    snprintf(text, sizeof(text), "GET /%s HTTP/1.1\r\nHost: x\r\nAccept-Encoding: %s\r\n\r\n",
             asset, encoding);
    start_server(dir);
    static uint8_t out[sizeof(expected) + 4096];
    size_t n = request(text, out, sizeof(out));
    TEST_ASSERT_NOT_NULL_MESSAGE(strstr((char *)out, "HTTP/1.1 200 OK\r\n"), path);
    const char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    body += 4;
    size_t header_len = (size_t)(body - (char *)out);
    char length_header[80];
    snprintf(length_header, sizeof(length_header), "\r\nContent-Length: %zu\r\n", expected_len);
    const char *length = strstr((char *)out, length_header);
    TEST_ASSERT_NOT_NULL(length);
    TEST_ASSERT_TRUE((size_t)(length - (char *)out) < header_len);
    const char *encoded = strstr((char *)out, "\r\nContent-Encoding: gzip\r\n");
    TEST_ASSERT_EQUAL_INT(gzip, encoded != NULL && encoded < body);
    const char *ext = strrchr(asset, '.');
    const char *mime = ext != NULL && strcmp(ext, ".js") == 0
                           ? "Content-Type: application/javascript\r\n"
                           : ext != NULL && strcmp(ext, ".css") == 0
                                 ? "Content-Type: text/css\r\n"
                                 : "Content-Type: text/html; charset=utf-8\r\n";
    TEST_ASSERT_NOT_NULL(strstr((char *)out, mime));
    TEST_ASSERT_EQUAL_size_t_MESSAGE(expected_len, n - header_len, path);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(expected, body, expected_len, path);
}

static void assert_referenced_assets(const char *dir, bool gzip)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/index.html", dir);
    FILE *f = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL(f);
    char html[32768];
    size_t len = fread(html, 1u, sizeof(html) - 1u, f);
    TEST_ASSERT_TRUE(feof(f));
    fclose(f);
    html[len] = '\0';
    assert_asset(dir, "index.html", gzip ? "gzip" : "identity", gzip);
    const char *attributes[] = {"src=\"", "href=\""};
    unsigned count = 0;
    for (size_t i = 0; i < sizeof(attributes) / sizeof(attributes[0]); ++i) {
        const char *p = html;
        while ((p = strstr(p, attributes[i])) != NULL) {
            p += strlen(attributes[i]);
            const char *end = strchr(p, '"');
            TEST_ASSERT_NOT_NULL(end);
            if (*p == '#' || ((size_t)(end - p) >= 5u && strncmp(p, "data:", 5u) == 0)) {
                p = end + 1;
                continue;
            }
            char asset[IRR_HTTP_MAX_PATH];
            size_t asset_len = (size_t)(end - p);
            TEST_ASSERT_TRUE(asset_len > 0 && asset_len < sizeof(asset));
            bool external = (asset_len >= 7u && strncmp(p, "http://", 7u) == 0) ||
                            (asset_len >= 8u && strncmp(p, "https://", 8u) == 0) ||
                            (asset_len >= 2u && strncmp(p, "//", 2u) == 0);
            TEST_ASSERT_FALSE_MESSAGE(external, "external network asset reference");
            memcpy(asset, p, asset_len);
            asset[asset_len] = '\0';
            assert_asset(dir, asset, gzip ? "gzip" : "identity", gzip);
            ++count;
            p = end + 1;
        }
    }
    TEST_ASSERT_TRUE(count > 0);
}

static void test_all_referenced_source_assets(void)
{
    assert_referenced_assets(IRR_TEST_WEBUI_SRC, false);
    assert_referenced_assets(IRR_TEST_TESTUI_SRC, false);
    assert_asset(IRR_TEST_WEBUI_SRC, "js/i18n.js", "gzip", false);
}

#ifdef IRR_TEST_WEBUI_DIST
static void test_all_referenced_dist_assets(void)
{
    assert_referenced_assets(IRR_TEST_WEBUI_DIST, false);
    assert_referenced_assets(IRR_TEST_WEBUI_DIST, true);
    assert_referenced_assets(IRR_TEST_TESTUI_DIST, false);
    assert_referenced_assets(IRR_TEST_TESTUI_DIST, true);
}

static void test_gzip_negotiation(void)
{
    const char *plain[] = {"gzip;q=0", "br, gzip;q=0.000", "xgzip", "gzip-extra",
                           "*;q=0", "gzip;q=0, *;q=1", "gzip, gzip;q=0",
                           "gzip;q=0, gzip", "gzip;q=1.001", "gzip;q=0.0001",
                           "gzip;q=2", "gzip;q=", "gzip;other=1", "br"};
    for (size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i) {
        assert_asset(IRR_TEST_WEBUI_DIST, "js/i18n.js", plain[i], false);
    }
    const char *gzip[] = {"gzip", "br, gzip;q=0.5", "GZip;Q=1.000", "*;q=1"};
    for (size_t i = 0; i < sizeof(gzip) / sizeof(gzip[0]); ++i) {
        assert_asset(IRR_TEST_WEBUI_DIST, "js/i18n.js", gzip[i], true);
    }
}
#endif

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

static void test_large_asset_not_truncated(void)
{
    /* F14: i18n.js is a large multi-dictionary asset, larger than the old 16 KiB
     * read buffer, which used to be truncated mid-script. The served body must
     * be byte-for-byte identical to the on-disk file. */
    start_server(IRR_TEST_WEBUI_SRC);

    char path[1024];
    snprintf(path, sizeof(path), "%s/js/i18n.js", IRR_TEST_WEBUI_SRC);

    static uint8_t expect[262144];
    FILE *f = fopen(path, "rb");
    TEST_ASSERT_NOT_NULL(f);
    size_t expect_len = fread(expect, 1u, sizeof(expect), f);
    fclose(f);
    TEST_ASSERT_TRUE(expect_len > 16384u); /* exceeds the old truncation bound */

    static uint8_t out[262144];
    size_t n = request("GET /js/i18n.js HTTP/1.1\r\nHost: x\r\n\r\n", out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "200 OK"));
    TEST_ASSERT_NOT_NULL(strstr((char *)out, "application/javascript"));

    const char *body = strstr((char *)out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body);
    body += 4;
    size_t body_len = n - (size_t)(body - (char *)out);
    TEST_ASSERT_EQUAL_size_t(expect_len, body_len);
    TEST_ASSERT_EQUAL_MEMORY(expect, (const uint8_t *)body, expect_len);
}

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
    RUN_TEST(test_large_asset_not_truncated);
    RUN_TEST(test_all_referenced_source_assets);
#ifdef IRR_TEST_WEBUI_DIST
    RUN_TEST(test_all_referenced_dist_assets);
    RUN_TEST(test_gzip_negotiation);
    RUN_TEST(test_minified_dist_tree_exists);
    RUN_TEST(test_dist_serves_gzip);
    RUN_TEST(test_dist_serves_plain_when_not_accepted);
#endif
    RUN_TEST(test_path_traversal_rejected);
    return UNITY_END();
}

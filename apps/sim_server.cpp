#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hal/host/socket.h"
#include "sim/api/sim_api.h"
#include "shared/net/http.h"

#ifndef IRR_TESTUI_DIR
#define IRR_TESTUI_DIR "testui"
#endif

namespace {

/* Host-only convenience: serve the static testui/ pages on the same port so
 * the browser gets a real page at `/` instead of the JSON API 404. When the
 * minified dist tree is selected (IRR_TESTUI_DIR points at it), a `<file>.gz`
 * sibling is served with Content-Encoding: gzip when the client allows it. */
const char *content_type_for(const char *path)
{
    if (strstr(path, ".html") != nullptr) {
        return "text/html; charset=utf-8";
    }
    if (strstr(path, ".css") != nullptr) {
        return "text/css";
    }
    if (strstr(path, ".js") != nullptr) {
        return "application/javascript";
    }
    return "application/octet-stream";
}

bool read_file(const char *path, char *buf, size_t cap, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    size_t n = fread(buf, 1u, cap - 1u, f);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) {
        return false;
    }
    buf[n] = '\0';
    *len = n;
    return true;
}

void not_found_json(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          sizeof("{\"error\":\"not_found\"}") - 1u);
}

void handle_static(const irr_http_request_t *req, irr_http_response_t *resp)
{
    const char *p = req->path;

    if (strcmp(req->method, "GET") != 0 || strstr(p, "..") != nullptr) {
        not_found_json(resp);
        return;
    }
    if (strcmp(p, "/") == 0) {
        p = "/index.html";
    }

    char fp[IRR_HTTP_MAX_PATH + 512u];
    snprintf(fp, sizeof(fp), IRR_TESTUI_DIR "%s", p);

    char buf[16384];
    size_t len = 0;

    if (strstr(req->accept_encoding, "gzip") != nullptr) {
        char gz[IRR_HTTP_MAX_PATH + 512u + 16u];
        snprintf(gz, sizeof(gz), "%s.gz", fp);
        if (read_file(gz, buf, sizeof(buf), &len)) {
            irr_http_respond_encoded(resp, 200, content_type_for(fp), "gzip",
                                     (const uint8_t *)buf, len);
            return;
        }
    }

    if (!read_file(fp, buf, sizeof(buf), &len)) {
        not_found_json(resp);
        return;
    }
    irr_http_respond(resp, 200, content_type_for(fp),
                     (const uint8_t *)buf, len);
}

} /* namespace */

int main(int argc, char **argv)
{
    uint16_t port = 8081;
    const char *fixture = nullptr;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fixture") == 0 && i + 1 < argc) {
            fixture = argv[i + 1];
            i++;
        } else {
            port = (uint16_t)atoi(argv[i]);
        }
    }

    if (fixture != nullptr) {
        irr_sim_api_set_fixture_path(fixture);
    }
    irr_sim_api_init();

    int lfd = irr_socket_listen(port);
    if (lfd < 0) {
        fprintf(stderr, "sim_server: listen failed\n");
        return 1;
    }
    printf("Simulator UI + API listening on http://127.0.0.1:%u\n", (unsigned)port);

    size_t route_count = 0;
    const irr_http_route_t *routes = irr_sim_api_routes(&route_count);

    for (;;) {
        int cfd = irr_socket_accept(lfd);
        if (cfd >= 0) {
            irr_http_stream_t stream;
            irr_socket_stream_init(&stream, cfd);
            irr_http_request_t req;
            (void)irr_http_serve_ex(&stream, &req, routes, route_count, handle_static);
            irr_socket_close(cfd);
        }
        irr_sim_api_tick();
    }
    return 0;
}

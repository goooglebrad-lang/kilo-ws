#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"

#ifndef IRR_WEBUI_DIR
#define IRR_WEBUI_DIR "webui"
#endif

/* Host-only convenience: serve the static webui pages on the same port so the
 * browser gets a real page at `/` instead of the JSON API 404. When the
 * minified dist tree is selected (IRR_WEBUI_DIR points at it), a `<file>.gz`
 * sibling is served with Content-Encoding: gzip when the client allows it. */
static const char *content_type_for(const char *path)
{
    if (strstr(path, ".html") != NULL) {
        return "text/html; charset=utf-8";
    }
    if (strstr(path, ".css") != NULL) {
        return "text/css";
    }
    if (strstr(path, ".js") != NULL) {
        return "application/javascript";
    }
    return "application/octet-stream";
}

static int read_file(const char *path, char *buf, size_t cap, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    size_t n = fread(buf, 1u, cap - 1u, f);
    int ok = !ferror(f);
    fclose(f);
    if (!ok) {
        return 0;
    }
    buf[n] = '\0';
    *len = n;
    return 1;
}

static void not_found_json(irr_http_response_t *resp)
{
    irr_http_respond_json(resp, 404, "{\"error\":\"not_found\"}",
                          sizeof("{\"error\":\"not_found\"}") - 1u);
}

static void handle_static(const irr_http_request_t *req, irr_http_response_t *resp)
{
    const char *p = req->path;

    if (strcmp(req->method, "GET") != 0 || strstr(p, "..") != NULL) {
        not_found_json(resp);
        return;
    }
    if (strcmp(p, "/") == 0) {
        p = "/index.html";
    }

    char fp[IRR_HTTP_MAX_PATH + 512u];
    snprintf(fp, sizeof(fp), IRR_WEBUI_DIR "%s", p);

    char buf[16384];
    size_t len = 0;

    /* Prefer a gzip sibling when the client accepts it. */
    if (strstr(req->accept_encoding, "gzip") != NULL) {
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

int main(int argc, char **argv)
{
    uint16_t port = 8080;
    if (argc > 1) {
        port = (uint16_t)atoi(argv[1]);
    }

    irr_wc_api_init();

    int lfd = irr_socket_listen(port);
    if (lfd < 0) {
        fprintf(stderr, "wc_server: listen failed\n");
        return 1;
    }
    printf("WC UI + API listening on http://127.0.0.1:%u\n", (unsigned)port);

    size_t route_count = 0;
    const irr_http_route_t *routes = irr_wc_api_routes(&route_count);

    for (;;) {
        int cfd = irr_socket_accept(lfd);
        if (cfd < 0) {
            continue;
        }
        irr_http_stream_t stream;
        irr_socket_stream_init(&stream, cfd);
        irr_http_request_t req;
        (void)irr_http_serve_ex(&stream, &req, routes, route_count, handle_static);
        irr_socket_close(cfd);
    }
    return 0;
}

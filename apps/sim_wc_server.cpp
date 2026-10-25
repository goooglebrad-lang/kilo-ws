#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <signal.h>
#include <sys/select.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"
#include "sim/api/sim_api.h"

#ifndef IRR_WEBUI_DIR
#define IRR_WEBUI_DIR "webui"
#endif
#ifndef IRR_TESTUI_DIR
#define IRR_TESTUI_DIR "testui"
#endif

namespace {

/* Set by the SIGINT/SIGTERM handler so the serve loop can save persistence and
 * exit cleanly. */
volatile sig_atomic_t g_stop = 0;

void handle_stop(int)
{
    g_stop = 1;
}

/* Host-only convenience: serve the static Web UI pages on the same ports so the
 * browser gets a real page at `/` instead of the JSON API 404. When a minified
 * dist tree is selected (IRR_WEBUI_DIR / IRR_TESTUI_DIR point at it), a
 * `<file>.gz` sibling is served with Content-Encoding: gzip when the client
 * allows it. */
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

void handle_static_dir(const char *dir, const irr_http_request_t *req,
                       irr_http_response_t *resp)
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
    snprintf(fp, sizeof(fp), "%s%s", dir, p);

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
    irr_http_respond(resp, 200, content_type_for(fp), (const uint8_t *)buf, len);
}

void handle_static_webui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_static_dir(IRR_WEBUI_DIR, req, resp);
}

void handle_static_testui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    handle_static_dir(IRR_TESTUI_DIR, req, resp);
}

} /* namespace */

int main(int argc, char **argv)
{
    uint16_t wc_port = 8080;
    uint16_t sim_port = 8081;
    const char *fixture = nullptr;
    const char *persist = nullptr;
    double speed = 1.0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fixture") == 0 && i + 1 < argc) {
            fixture = argv[i + 1];
            i++;
        } else if (strcmp(argv[i], "--wc-port") == 0 && i + 1 < argc) {
            wc_port = (uint16_t)atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "--sim-port") == 0 && i + 1 < argc) {
            sim_port = (uint16_t)atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc) {
            speed = atof(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "--persist") == 0 && i + 1 < argc) {
            persist = argv[i + 1];
            i++;
        } else {
            fprintf(stderr, "sim_wc_server: unknown argument: %s\n", argv[i]);
            return 1;
        }
    }

    if (fixture != nullptr) {
        irr_sim_api_set_fixture_path(fixture);
    }
    irr_sim_api_init();
    irr_sim_api_set_speed(speed);
    irr_wc_api_init();
    if (persist != nullptr) {
        int prc = irr_wc_api_persist_load(persist);
        if (prc < 0) {
            fprintf(stderr, "sim_wc_server: persist load failed: %s\n", persist);
        } else if (prc == 0) {
            printf("WC durable state restored from %s\n", persist);
        }
    }
    irr_sim_api_set_watering_cfg_source(irr_wc_api_get_watering_cfg);

    irr_wc_world_source_t src = {};
    src.read = irr_sim_api_world_read;
    src.set_pump = irr_sim_api_world_set_pump;
    src.set_valve = irr_sim_api_world_set_valve;
    src.read_topology = irr_sim_api_world_read_topology;
    src.read_watering_status = irr_sim_api_world_read_watering_status;
    irr_wc_api_set_world_source(&src);

    int wc_lfd = irr_socket_listen(wc_port);
    int sim_lfd = irr_socket_listen(sim_port);
    if (wc_lfd < 0 || sim_lfd < 0) {
        fprintf(stderr, "sim_wc_server: listen failed\n");
        return 1;
    }
    printf("WC UI + API listening on http://127.0.0.1:%u\n", (unsigned)wc_port);
    printf("Simulator UI + API listening on http://127.0.0.1:%u\n",
           (unsigned)sim_port);

    size_t wc_count = 0;
    const irr_http_route_t *wc_routes = irr_wc_api_routes(&wc_count);
    size_t sim_count = 0;
    const irr_http_route_t *sim_routes = irr_sim_api_routes(&sim_count);

    int maxfd = (wc_lfd > sim_lfd) ? wc_lfd : sim_lfd;

    signal(SIGINT, handle_stop);
    signal(SIGTERM, handle_stop);

    for (;;) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(wc_lfd, &rfds);
        FD_SET(sim_lfd, &rfds);

        /* 10 ms tick: the sim advances one 10 ms step per iteration, so wall
         * time tracks sim time at speed 1 and Nx at --speed N. */
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 10000;

        int rc = select(maxfd + 1, &rfds, nullptr, nullptr, &tv);
        if (rc < 0) {
            if (g_stop) {
                break;
            }
            continue;
        }

        if (FD_ISSET(wc_lfd, &rfds)) {
            int cfd = irr_socket_accept(wc_lfd);
            if (cfd >= 0) {
                irr_http_stream_t stream;
                irr_socket_stream_init(&stream, cfd);
                irr_http_request_t req;
                (void)irr_http_serve_ex(&stream, &req, wc_routes, wc_count,
                                         handle_static_webui);
                irr_socket_close(cfd);
            }
        }
        if (FD_ISSET(sim_lfd, &rfds)) {
            int cfd = irr_socket_accept(sim_lfd);
            if (cfd >= 0) {
                irr_http_stream_t stream;
                irr_socket_stream_init(&stream, cfd);
                irr_http_request_t req;
                (void)irr_http_serve_ex(&stream, &req, sim_routes, sim_count,
                                         handle_static_testui);
                irr_socket_close(cfd);
            }
        }
        irr_sim_api_tick();

        if (g_stop) {
            break;
        }
    }

    if (persist != nullptr) {
        if (irr_wc_api_persist_save(persist) == 0) {
            printf("WC durable state saved to %s\n", persist);
        } else {
            fprintf(stderr, "sim_wc_server: persist save failed: %s\n", persist);
        }
    }
    return 0;
}

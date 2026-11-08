// REQ: WC-T-011, UI-T-003, SIM-T-008 — host WC simulator HTTP server
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <signal.h>
#include <sys/select.h>

#include "controllers/wc/api/wc_api.h"
#include "hal/host/socket.h"
#include "shared/net/http.h"
#include "sim/api/sim_api.h"
#include "static_files.h"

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
void handle_static_webui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(IRR_WEBUI_DIR, req, resp);
}

void handle_static_testui(const irr_http_request_t *req, irr_http_response_t *resp)
{
    irr_static_serve_dir(IRR_TESTUI_DIR, req, resp);
}

} /* namespace */

int main(int argc, char **argv)
{
    uint16_t wc_port = 8080;
    uint16_t sim_port = 8081;
    const char *bind_addr = "127.0.0.1";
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
        } else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) {
            bind_addr = argv[i + 1];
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
    src.set_power = irr_sim_api_world_set_power;
    src.poweroff = irr_sim_api_world_poweroff;
    src.set_pump_select = irr_sim_api_world_set_pump_select;
    src.reset_stats = irr_sim_api_world_reset_stats;
    src.watering_cmd = irr_sim_api_world_watering_cmd;
    src.zone_cmd = irr_sim_api_world_zone_cmd;
    src.read_sensor_history = irr_sim_api_world_read_sensor_history;
    irr_wc_api_set_world_source(&src);

    int wc_lfd = irr_socket_listen_addr(wc_port, bind_addr);
    int sim_lfd = irr_socket_listen_addr(sim_port, bind_addr);
    if (wc_lfd < 0 || sim_lfd < 0) {
        fprintf(stderr, "sim_wc_server: listen failed (bind %s)\n", bind_addr);
        return 1;
    }
    printf("WC UI + API listening on http://%s:%u\n", bind_addr, (unsigned)wc_port);
    printf("Simulator UI + API listening on http://%s:%u\n", bind_addr,
           (unsigned)sim_port);
    if (strcmp(bind_addr, "0.0.0.0") == 0) {
        printf("(bound to all interfaces; use this host's LAN IP from another device)\n");
    }

    size_t wc_count = 0;
    const irr_http_route_t *wc_routes = irr_wc_api_routes(&wc_count);
    size_t sim_count = 0;
    const irr_http_route_t *sim_routes = irr_sim_api_routes(&sim_count);

    int maxfd = (wc_lfd > sim_lfd) ? wc_lfd : sim_lfd;

    signal(SIGINT, handle_stop);
    signal(SIGTERM, handle_stop);

    /* Periodic durable save so acknowledged changes survive a hard kill, not
     * just a graceful shutdown (F44). */
    time_t last_save = time(nullptr);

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

        if (persist != nullptr) {
            time_t now_wall = time(nullptr);
            if (now_wall - last_save >= 5) {
                (void)irr_wc_api_persist_save(persist);
                last_save = now_wall;
            }
        }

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

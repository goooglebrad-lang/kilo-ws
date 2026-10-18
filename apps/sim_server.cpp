#include <cstdio>
#include <cstdlib>

#include "hal/host/socket.h"
#include "sim/api/sim_api.h"
#include "shared/net/http.h"

int main(int argc, char **argv)
{
    uint16_t port = 8081;
    if (argc > 1) {
        port = (uint16_t)atoi(argv[1]);
    }

    irr_sim_api_init();

    int lfd = irr_socket_listen(port);
    if (lfd < 0) {
        fprintf(stderr, "sim_server: listen failed\n");
        return 1;
    }
    printf("Simulator API listening on http://127.0.0.1:%u\n", (unsigned)port);

    size_t route_count = 0;
    const irr_http_route_t *routes = irr_sim_api_routes(&route_count);

    for (;;) {
        int cfd = irr_socket_accept(lfd);
        if (cfd >= 0) {
            irr_http_stream_t stream;
            irr_socket_stream_init(&stream, cfd);
            irr_http_request_t req;
            (void)irr_http_serve(&stream, &req, routes, route_count);
            irr_socket_close(cfd);
        }
        irr_sim_api_tick();
    }
    return 0;
}

#ifndef IRR_HAL_HOST_SOCKET_H
#define IRR_HAL_HOST_SOCKET_H

/*
 * Host-only POSIX TCP socket adapter (S17).
 *
 * Provides a loopback listener and a client connector for validating the WC
 * HTTP service. This code never links into a target image (host build only).
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_SOCKET_OK 0
#define IRR_SOCKET_ERR (-1)

/* Listen on 127.0.0.1:port. Returns a listening fd (>=0) or IRR_SOCKET_ERR. */
int irr_socket_listen(uint16_t port);

/* Accept one connection. Returns a connection fd (>=0) or IRR_SOCKET_ERR. */
int irr_socket_accept(int listen_fd);

/* Connect to 127.0.0.1:port. Returns a connection fd (>=0) or IRR_SOCKET_ERR. */
int irr_socket_connect(uint16_t port);

void irr_socket_close(int fd);

/* Wrap a connection fd into an irr_http_stream_t. */
void irr_socket_stream_init(irr_http_stream_t *stream, int fd);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_SOCKET_H */

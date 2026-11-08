#ifndef IRR_HAL_HOST_SOCKET_H
#define IRR_HAL_HOST_SOCKET_H

/**
 * @file socket.h
 * @brief Host-only POSIX TCP socket adapter (S17).
 *
 * @req COM-T-012
 *
 * Provides a configurable listener (loopback by default) and a loopback client
 * connector for validating the WC HTTP service. This code never links into a
 * target image (host build only).
 */

#include <stddef.h>
#include <stdint.h>

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Operation succeeded. */
#define IRR_SOCKET_OK 0
/** @brief Socket operation failed. */
#define IRR_SOCKET_ERR (-1)

/**
 * @brief Listen on @p bind_addr : @p port.
 *
 * @param port       TCP port.
 * @param bind_addr  IPv4 address string ("127.0.0.1", "0.0.0.0", or a specific
 *                   address), parsed with inet_pton().
 * @return           A listening fd (>=0), or @ref IRR_SOCKET_ERR on an invalid
 *                   address or socket/bind/listen failure.
 */
int irr_socket_listen_addr(uint16_t port, const char *bind_addr);

/**
 * @brief Listen on 127.0.0.1 : @p port.
 *
 * @param port  TCP port.
 * @return      A listening fd (>=0), or @ref IRR_SOCKET_ERR.
 */
int irr_socket_listen(uint16_t port);

/**
 * @brief Accept one connection on a listening socket.
 *
 * @param listen_fd  Listening fd from irr_socket_listen*().
 * @return           A connection fd (>=0), or @ref IRR_SOCKET_ERR.
 */
int irr_socket_accept(int listen_fd);

/**
 * @brief Connect to 127.0.0.1 : @p port.
 *
 * @param port  TCP port.
 * @return      A connection fd (>=0), or @ref IRR_SOCKET_ERR.
 */
int irr_socket_connect(uint16_t port);

/**
 * @brief Close a socket fd.
 *
 * @param fd  Descriptor to close; negative values are ignored.
 */
void irr_socket_close(int fd);

/**
 * @brief Wrap a connection fd into an @ref irr_http_stream_t.
 *
 * The stream does not take ownership of @p fd; the caller must keep it open
 * for the duration of stream use and close it with irr_socket_close().
 *
 * @param stream  Stream to initialize.
 * @param fd      Connected socket fd.
 */
void irr_socket_stream_init(irr_http_stream_t *stream, int fd);

#ifdef __cplusplus
}
#endif

#endif /* IRR_HAL_HOST_SOCKET_H */

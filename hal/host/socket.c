/**
 * @file socket.c
 * @brief Implementation of the host POSIX TCP socket adapter (see socket.h).
 * @req COM-T-012
 */

#include "hal/host/socket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/**
 * @brief Listen on @p bind_addr : @p port.
 *
 * @note SO_REUSEADDR is enabled and the listen backlog is 4.
 */
int irr_socket_listen_addr(uint16_t port, const char *bind_addr)
{
    struct in_addr parsed;
    if (bind_addr == NULL || inet_pton(AF_INET, bind_addr, &parsed) != 1) {
        return IRR_SOCKET_ERR;
    }
    int fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return IRR_SOCKET_ERR;
    }
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr = parsed;
    addr.sin_port = htons(port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return IRR_SOCKET_ERR;
    }
    if (listen(fd, 4) != 0) {
        close(fd);
        return IRR_SOCKET_ERR;
    }
    return fd;
}

/**
 * @brief Listen on 127.0.0.1 : @p port.
 */
int irr_socket_listen(uint16_t port)
{
    return irr_socket_listen_addr(port, "127.0.0.1");
}

/**
 * @brief Accept one connection on a listening socket.
 */
int irr_socket_accept(int listen_fd)
{
    return (int)accept(listen_fd, NULL, NULL);
}

/**
 * @brief Connect to 127.0.0.1 : @p port.
 */
int irr_socket_connect(uint16_t port)
{
    int fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return IRR_SOCKET_ERR;
    }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return IRR_SOCKET_ERR;
    }
    return fd;
}

/**
 * @brief Close a socket fd.
 */
void irr_socket_close(int fd)
{
    if (fd >= 0) {
        close(fd);
    }
}

/**
 * @brief Stream read callback backed by recv().
 *
 * @param ctx  Socket fd stored as an intptr_t in the stream context.
 * @param buf  Destination buffer.
 * @param cap  Buffer capacity.
 * @param got  Set to the bytes received, or 0 when no data is available.
 * @return     0 on success (including EINTR/EAGAIN/EWOULDBLOCK with *got == 0),
 *             @ref IRR_SOCKET_ERR on a transport error.
 */
static int sock_read(void *ctx, uint8_t *buf, size_t cap, size_t *got)
{
    int fd = (int)(intptr_t)ctx;
    ssize_t n = recv(fd, buf, cap, 0);
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            *got = 0;
            return 0;
        }
        return IRR_SOCKET_ERR;
    }
    *got = (size_t)n;
    return 0;
}

/**
 * @brief Stream write callback backed by send().
 *
 * Loops until all bytes are sent, retrying EINTR without process-wide SIGPIPE.
 *
 * @param ctx  Socket fd stored as an intptr_t in the stream context.
 * @param buf  Source bytes.
 * @param len  Byte count.
 * @return     0 on success, @ref IRR_SOCKET_ERR on a transport error.
 */
static int sock_write(void *ctx, const uint8_t *buf, size_t len)
{
    int fd = (int)(intptr_t)ctx;
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IRR_SOCKET_ERR;
        }
        if (n == 0) {
            return IRR_SOCKET_ERR;
        }
        off += (size_t)n;
    }
    return 0;
}

/**
 * @brief Wrap a connection fd into an @ref irr_http_stream_t.
 */
void irr_socket_stream_init(irr_http_stream_t *stream, int fd)
{
    stream->ctx = (void *)(intptr_t)fd;
    stream->read = sock_read;
    stream->write = sock_write;
}

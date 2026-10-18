#include "hal/host/socket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int irr_socket_listen(uint16_t port)
{
    int fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return IRR_SOCKET_ERR;
    }
    int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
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

int irr_socket_accept(int listen_fd)
{
    return (int)accept(listen_fd, NULL, NULL);
}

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

void irr_socket_close(int fd)
{
    if (fd >= 0) {
        close(fd);
    }
}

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

static int sock_write(void *ctx, const uint8_t *buf, size_t len)
{
    int fd = (int)(intptr_t)ctx;
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, buf + off, len - off, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IRR_SOCKET_ERR;
        }
        off += (size_t)n;
    }
    return 0;
}

void irr_socket_stream_init(irr_http_stream_t *stream, int fd)
{
    stream->ctx = (void *)(intptr_t)fd;
    stream->read = sock_read;
    stream->write = sock_write;
}

#ifndef IRR_SHARED_NET_HTTP_H
#define IRR_SHARED_NET_HTTP_H

/*
 * Minimal fixed-route HTTP/1.1 service (S17), shared C11, transport-agnostic.
 *
 * A small server core with strict request parsing and bounded buffers. It is not
 * a general application server: a fixed route table dispatches exact method/path
 * pairs, bodies are bounded, unsupported encodings are rejected, and responses
 * are either Content-Length or chunked (for SSE). The byte-stream transport
 * makes the same core portable to lwIP; the host uses a POSIX socket adapter.
 *
 * Every response carries permissive CORS headers, and OPTIONS preflight requests
 * are answered without routing, so the browser UIs can call the API cross-origin.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_HTTP_MAX_METHOD 8
#define IRR_HTTP_MAX_PATH 128
#define IRR_HTTP_MAX_QUERY 256
#define IRR_HTTP_MAX_HEADER_LINE 1024
#define IRR_HTTP_MAX_BODY 4096
#define IRR_HTTP_MAX_CONTENT_TYPE 64

typedef struct {
    void *ctx;
    /* Read into buf up to cap; *got bytes written. 0 => connection open/EOF
     * (caller distinguishes by *got == 0), <0 => transport error. */
    int (*read)(void *ctx, uint8_t *buf, size_t cap, size_t *got);
    int (*write)(void *ctx, const uint8_t *buf, size_t len);
} irr_http_stream_t;

typedef struct {
    char method[IRR_HTTP_MAX_METHOD];
    char path[IRR_HTTP_MAX_PATH];
    char query[IRR_HTTP_MAX_QUERY];
    char content_type[IRR_HTTP_MAX_CONTENT_TYPE];
    char accept_encoding[IRR_HTTP_MAX_CONTENT_TYPE];
    uint8_t body[IRR_HTTP_MAX_BODY];
    size_t body_len;
    bool body_too_large;
} irr_http_request_t;

typedef struct irr_http_response_t irr_http_response_t;

typedef void (*irr_http_handler_t)(const irr_http_request_t *req,
                                   irr_http_response_t *resp);

typedef struct {
    const char *method;
    const char *path;
    irr_http_handler_t handler;
} irr_http_route_t;

struct irr_http_response_t {
    irr_http_stream_t *stream;
    bool headers_sent;
    bool chunked;
};

/* Handle a single request on the stream: parse, dispatch, respond. Returns 0 on
 * success, -1 on a transport error, 1 when the connection should close (bad
 * request, unsupported method, oversized body, etc.). */
int irr_http_serve(irr_http_stream_t *stream, irr_http_request_t *req,
                   const irr_http_route_t *routes, size_t route_count);

/* Same as irr_http_serve, but calls `fallback` (if non-NULL) when no route
 * matches instead of emitting the built-in 404. Useful for serving static
 * files from the same listener as the JSON API. */
int irr_http_serve_ex(irr_http_stream_t *stream, irr_http_request_t *req,
                      const irr_http_route_t *routes, size_t route_count,
                      irr_http_handler_t fallback);

/* One-shot response with Content-Length. */
void irr_http_respond(irr_http_response_t *resp, int status, const char *content_type,
                      const uint8_t *body, size_t body_len);

/* One-shot response with Content-Length and an optional Content-Encoding header
 * (e.g. "gzip"); pass NULL for content_encoding to omit the header. */
void irr_http_respond_encoded(irr_http_response_t *resp, int status,
                              const char *content_type, const char *content_encoding,
                              const uint8_t *body, size_t body_len);

/* Generic chunked response: begin (headers, chunked), send raw chunks, end.
 * Used by streaming exports so a long result never needs one buffer. */
void irr_http_chunked_begin(irr_http_response_t *resp, int status,
                            const char *content_type);
void irr_http_send_chunk(irr_http_response_t *resp, const uint8_t *data, size_t len);
void irr_http_chunked_end(irr_http_response_t *resp);

/* SSE response: begin (headers, chunked), then send events, then end. */
void irr_http_sse_begin(irr_http_response_t *resp);
void irr_http_sse_send(irr_http_response_t *resp, const char *event, const char *data);
void irr_http_sse_end(irr_http_response_t *resp);

/* Convenience: send a fixed JSON body with the JSON content type. */
void irr_http_respond_json(irr_http_response_t *resp, int status, const char *json,
                           size_t len);

/* Simple status reason lookup for a status line. */
const char *irr_http_reason(int status);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_NET_HTTP_H */

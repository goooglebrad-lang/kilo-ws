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
 * Browser UIs must be served on the API's origin. Mutations reject foreign/null
 * Origin and cross-site fetch metadata, and require non-simple media types for
 * bodies. Origin-less JSON/binary and bodyless clients remain supported. Current
 * adapters are plaintext HTTP, not TLS. This is containment, not
 * authentication or the complete GP-26 trusted-Host/session-token policy.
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
#define IRR_HTTP_MAX_HOST 256
#define IRR_HTTP_MAX_ORIGIN 512
#define IRR_HTTP_MAX_HEADERS 32u
#define IRR_HTTP_MAX_HEADER_BYTES 8192u
#define IRR_HTTP_MAX_SSE_EVENT 64u
#define IRR_HTTP_MAX_SSE_DATA 4096u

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
    char host[IRR_HTTP_MAX_HOST];
    char origin[IRR_HTTP_MAX_ORIGIN];
    char fetch_site[16];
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

/* Streamed Content-Length response: send headers with a known total length,
 * then append the body with irr_http_respond_body in bounded chunks. Lets a
 * large asset be served without a full in-memory buffer. */
void irr_http_respond_begin(irr_http_response_t *resp, int status,
                            const char *content_type, const char *content_encoding,
                            size_t content_length);
void irr_http_respond_body(irr_http_response_t *resp, const uint8_t *data, size_t len);

/* Generic chunked response: begin (headers, chunked), send raw chunks, end.
 * Used by streaming exports so a long result never needs one buffer. */
void irr_http_chunked_begin(irr_http_response_t *resp, int status,
                            const char *content_type);
void irr_http_send_chunk(irr_http_response_t *resp, const uint8_t *data, size_t len);
void irr_http_chunked_end(irr_http_response_t *resp);

/* SSE response: begin (headers, chunked), then send events, then end. */
void irr_http_sse_begin(irr_http_response_t *resp);
/* Bounded borrowed spans; no NUL terminators required. Reject invalid lengths,
 * NUL bytes and event-name line injection before writing. Data line endings
 * are normalized into SSE data fields. False means invalid input/stream error. */
bool irr_http_sse_send(irr_http_response_t *resp, const char *event, size_t event_len,
                       const char *data, size_t data_len);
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

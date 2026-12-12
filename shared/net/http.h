#ifndef IRR_SHARED_NET_HTTP_H
#define IRR_SHARED_NET_HTTP_H

/**
 * @file http.h
 * @brief Minimal fixed-route HTTP/1.1 service (S17), shared C11,
 *        transport-agnostic.
 *
 * @req COM-T-012
 *
 * A small server core with strict request parsing and bounded buffers. It is
 * not a general application server: a fixed route table dispatches exact
 * method/path pairs, bodies are bounded, unsupported encodings are rejected,
 * and responses are either Content-Length or chunked (for SSE). The byte-stream
 * transport makes the same core portable to lwIP; the host uses a POSIX socket
 * adapter.
 *
 * Browser UIs must be served on the API's origin. Mutations reject
 * foreign/null Origin and cross-site fetch metadata, and require non-simple
 * media types for bodies. Origin-less JSON/binary and bodyless clients remain
 * supported. Current adapters are plaintext HTTP, not TLS. This is containment,
 * not authentication or the complete GP-26 trusted-Host/session-token policy.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Request method buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_METHOD 8
/** @brief Request path buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_PATH 128
/** @brief Request query buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_QUERY 256
/** @brief Request/header line buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_HEADER_LINE 1024
/** @brief Maximum accepted request body size in bytes.
 *
 * Host/simulator HTTP only: large enough for a full 36-zone configuration
 * import (~15 KiB) with a strict 32 KiB bound. Target firmware does not compile
 * this server; raising it does not change target RAM budgets. */
#define IRR_HTTP_MAX_BODY 32768
/** @brief Content-Type and Accept-Encoding buffer size in bytes, including the
 *         terminator. */
#define IRR_HTTP_MAX_CONTENT_TYPE 64
/** @brief Host buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_HOST 256
/** @brief Origin buffer size in bytes, including the terminator. */
#define IRR_HTTP_MAX_ORIGIN 512
/** @brief Maximum number of request header lines. */
#define IRR_HTTP_MAX_HEADERS 32u
/** @brief Maximum aggregate request header bytes. */
#define IRR_HTTP_MAX_HEADER_BYTES 8192u
/** @brief Maximum SSE event-name span in bytes accepted by
 *         irr_http_sse_send(). */
#define IRR_HTTP_MAX_SSE_EVENT 64u
/** @brief Maximum SSE data span in bytes accepted by irr_http_sse_send(). */
#define IRR_HTTP_MAX_SSE_DATA 4096u

/**
 * @brief Byte-stream transport callbacks used by the HTTP core.
 *
 * The core only reads and writes byte spans; framing and buffering belong to
 * the adapter. The @c ctx member is caller-owned and passed to every callback.
 */
typedef struct {
    void *ctx; /**< Opaque context passed to every callback. */
    int (*read)(void *ctx, uint8_t *buf, size_t cap, size_t *got); /**< Read up
        to @p cap bytes into @p buf and set @p *got to the count written.
        Returns 0 on success (including a zero-byte read at EOF) and <0 on a
        transport error. */
    int (*write)(void *ctx, const uint8_t *buf, size_t len); /**< Write @p len
        bytes from @p buf. Returns 0 on success and non-zero on error. */
} irr_http_stream_t;

/** @brief Parsed request fields for one HTTP/1.1 request. */
typedef struct {
    char method[IRR_HTTP_MAX_METHOD]; /**< NUL-terminated request method. */
    char path[IRR_HTTP_MAX_PATH]; /**< NUL-terminated request path, without
        the query string. */
    char query[IRR_HTTP_MAX_QUERY]; /**< NUL-terminated query string, or
        empty. */
    char content_type[IRR_HTTP_MAX_CONTENT_TYPE]; /**< NUL-terminated
        Content-Type value, or empty. */
    char accept_encoding[IRR_HTTP_MAX_CONTENT_TYPE]; /**< NUL-terminated
        Accept-Encoding value, or empty. */
    char host[IRR_HTTP_MAX_HOST]; /**< NUL-terminated Host value, or empty. */
    char origin[IRR_HTTP_MAX_ORIGIN]; /**< NUL-terminated Origin value, or
        empty. */
    char fetch_site[16]; /**< NUL-terminated Sec-Fetch-Site value, or empty. */
    uint8_t body[IRR_HTTP_MAX_BODY]; /**< Received request body bytes. */
    size_t body_len; /**< Number of valid bytes in @ref body. */
    bool body_too_large; /**< true when the declared Content-Length exceeded
        @ref IRR_HTTP_MAX_BODY (the request was rejected with 413). */
} irr_http_request_t;

/** @brief In-progress HTTP response bound to a stream. */
typedef struct irr_http_response_t irr_http_response_t;

/**
 * @brief Route handler.
 *
 * Invoked for a matched method/path pair and writes the response through
 * @p resp.
 *
 * @param req   Parsed request.
 * @param resp  Response writer for this request.
 */
typedef void (*irr_http_handler_t)(const irr_http_request_t *req,
                                   irr_http_response_t *resp);

/** @brief Fixed-route table entry: exact method/path pair and its handler. */
typedef struct {
    const char *method; /**< Exact request method to match. */
    const char *path; /**< Exact request path to match (without query). */
    irr_http_handler_t handler; /**< Handler invoked on a match. */
} irr_http_route_t;

/** @brief Response state bound to the request's stream. */
struct irr_http_response_t {
    irr_http_stream_t *stream; /**< Borrowed transport stream. */
    bool headers_sent; /**< true once the header block has been terminated. */
    bool chunked; /**< true while a chunked/SSE response is active. */
    bool write_failed; /**< Sticky transport failure; all later writes are suppressed. */
};

/**
 * @brief Handle a single request on the stream: parse, dispatch, respond.
 *
 * @param stream       Transport stream carrying the request/response.
 * @param req          Receives the parsed request.
 * @param routes       Fixed route table.
 * @param route_count  Number of entries in @p routes.
 * @return             0 on success, -1 on a transport error, 1 when the
 *                     connection should close (bad request, unsupported
 *                     method, oversized body, etc.).
 */
int irr_http_serve(irr_http_stream_t *stream, irr_http_request_t *req,
                   const irr_http_route_t *routes, size_t route_count);

/**
 * @brief Like irr_http_serve(), with a fallback handler for unmatched routes.
 *
 * Calls @p fallback (if non-NULL) when no route matches instead of emitting
 * the built-in 404. Useful for serving static files from the same listener as
 * the JSON API.
 *
 * @param stream       Transport stream carrying the request/response.
 * @param req          Receives the parsed request.
 * @param routes       Fixed route table.
 * @param route_count  Number of entries in @p routes.
 * @param fallback     Handler for unmatched requests, or NULL for the
 *                     built-in 404.
 * @return             Same values as irr_http_serve().
 */
int irr_http_serve_ex(irr_http_stream_t *stream, irr_http_request_t *req,
                      const irr_http_route_t *routes, size_t route_count,
                      irr_http_handler_t fallback);

/** Header-only admission guard, called before body handling or any route.
 * A false result must send a response; otherwise the core sends a denial.
 * This is a transport boundary, never watering permission or authentication. */
typedef bool (*irr_http_guard_t)(void *ctx, const irr_http_request_t *req,
                                 irr_http_response_t *resp);
int irr_http_serve_guarded(irr_http_stream_t *stream, irr_http_request_t *req,
    const irr_http_route_t *routes, size_t route_count, irr_http_handler_t fallback,
    irr_http_guard_t guard, void *guard_ctx);
/** Existing plaintext-origin/Fetch-Metadata check, independent of trusted hosts. */
bool irr_http_request_origin_allowed(const irr_http_request_t *req);

/**
 * @brief One-shot response with Content-Length.
 *
 * @param resp          Response bound to the request's stream.
 * @param status        HTTP status code.
 * @param content_type  Content-Type header value.
 * @param body          Response body bytes; may be NULL when @p body_len is 0.
 * @param body_len      Response body length in bytes.
 */
void irr_http_respond(irr_http_response_t *resp, int status, const char *content_type,
                      const uint8_t *body, size_t body_len);

/**
 * @brief One-shot response with Content-Length and an optional Content-Encoding.
 *
 * @param resp              Response bound to the request's stream.
 * @param status            HTTP status code.
 * @param content_type      Content-Type header value.
 * @param content_encoding  Content-Encoding value (e.g. "gzip"), or NULL to
 *                          omit the header.
 * @param body              Response body bytes; may be NULL when @p body_len
 *                          is 0.
 * @param body_len          Response body length in bytes.
 */
void irr_http_respond_encoded(irr_http_response_t *resp, int status,
                              const char *content_type, const char *content_encoding,
                              const uint8_t *body, size_t body_len);

/**
 * @brief Begin a streamed Content-Length response.
 *
 * Sends headers with a known total length; append the body with
 * irr_http_respond_body() in bounded chunks. Lets a large asset be served
 * without a full in-memory buffer.
 *
 * @param resp              Response bound to the request's stream.
 * @param status            HTTP status code.
 * @param content_type      Content-Type header value.
 * @param content_encoding  Content-Encoding value, or NULL to omit the header.
 * @param content_length    Total number of body bytes that will follow.
 *
 * @note The caller must send exactly @p content_length bytes through
 *       irr_http_respond_body(); the core does not enforce the total.
 */
void irr_http_respond_begin(irr_http_response_t *resp, int status,
                            const char *content_type, const char *content_encoding,
                            size_t content_length);

/**
 * @brief Append body bytes to a streamed Content-Length response.
 *
 * @param resp  Response begun with irr_http_respond_begin().
 * @param data  Body bytes.
 * @param len   Number of bytes to send.
 */
void irr_http_respond_body(irr_http_response_t *resp, const uint8_t *data, size_t len);

/**
 * @brief Begin a generic chunked response.
 *
 * Sends the headers with Transfer-Encoding: chunked. Used by streaming exports
 * so a long result never needs one buffer. Send chunks with
 * irr_http_send_chunk() and finish with irr_http_chunked_end().
 *
 * @param resp          Response bound to the request's stream.
 * @param status        HTTP status code.
 * @param content_type  Content-Type header value.
 */
void irr_http_chunked_begin(irr_http_response_t *resp, int status,
                            const char *content_type);

/**
 * @brief Send one chunk in a chunked response.
 *
 * @param resp  Response begun with irr_http_chunked_begin().
 * @param data  Chunk bytes.
 * @param len   Chunk length in bytes; zero sends nothing.
 */
void irr_http_send_chunk(irr_http_response_t *resp, const uint8_t *data, size_t len);

/**
 * @brief End a chunked response.
 *
 * @param resp  Response begun with irr_http_chunked_begin().
 */
void irr_http_chunked_end(irr_http_response_t *resp);

/**
 * @brief Begin an SSE response (headers plus chunked Transfer-Encoding).
 *
 * Send events with irr_http_sse_send() and finish with irr_http_sse_end().
 *
 * @param resp  Response bound to the request's stream.
 */
void irr_http_sse_begin(irr_http_response_t *resp);

/**
 * @brief Send one SSE event.
 *
 * Accepts bounded borrowed spans; no NUL terminators are required. Invalid
 * lengths, NUL bytes and event-name line injection are rejected before
 * writing without marking a transport failure. Data line endings are normalized
 * into separate SSE data fields. A transport failure suppresses all later writes.
 *
 * @param resp       Response begun with irr_http_sse_begin().
 * @param event      Event name span; may be NULL when @p event_len is 0.
 * @param event_len  Event name length in bytes, at most
 *                   @ref IRR_HTTP_MAX_SSE_EVENT.
 * @param data       Data span; may be NULL when @p data_len is 0.
 * @param data_len   Data length in bytes, at most @ref IRR_HTTP_MAX_SSE_DATA.
 * @return           true on success; false on invalid input or a stream error.
 */
bool irr_http_sse_send(irr_http_response_t *resp, const char *event, size_t event_len,
                       const char *data, size_t data_len);

/**
 * @brief End an SSE response.
 *
 * @param resp  Response begun with irr_http_sse_begin().
 */
void irr_http_sse_end(irr_http_response_t *resp);

/**
 * @brief Send a fixed JSON body with the JSON content type.
 *
 * @param resp    Response bound to the request's stream.
 * @param status  HTTP status code.
 * @param json    JSON body bytes.
 * @param len     JSON body length in bytes.
 */
void irr_http_respond_json(irr_http_response_t *resp, int status, const char *json,
                           size_t len);

/**
 * @brief Look up the reason phrase for a status code.
 *
 * @param status  HTTP status code.
 * @return        Reason phrase, or "Unknown" for an unrecognized code.
 */
const char *irr_http_reason(int status);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_NET_HTTP_H */

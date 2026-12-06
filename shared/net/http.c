/**
 * @file http.c
 * @brief Implementation of the fixed-route HTTP/1.1 service core (see
 *        http.h).
 *
 * @req COM-T-012
 */

#include "shared/net/http.h"

#include <string.h>

/* ---- helpers ----------------------------------------------------------- */

/**
 * @brief Write a byte span to the stream.
 * @param s     Response bound to the transport stream.
 * @param data  Bytes to write.
 * @param len   Number of bytes.
 * @return      true when the transport write succeeds.
 */
static bool stream_write(irr_http_response_t *s, const void *data, size_t len)
{
    if (s->write_failed) return false;
    if (s->stream->write(s->stream->ctx, (const uint8_t *)data, len) != 0) {
        s->write_failed = true;
        return false;
    }
    return true;
}

/**
 * @brief Write a NUL-terminated string to the stream.
 * @param s    Transport stream.
 * @param str  String to write.
 * @return     true when the transport write succeeds.
 */
static bool stream_write_str(irr_http_response_t *s, const char *str)
{
    return stream_write(s, str, strlen(str));
}

/**
 * @brief Write an unsigned value as decimal text.
 * @param s  Transport stream.
 * @param v  Value to write.
 * @return   true when every byte write succeeds.
 */
static bool stream_write_u(irr_http_response_t *s, size_t v)
{
    char tmp[24];
    int i = 0;
    do {
        tmp[i++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v != 0u);
    while (i > 0) {
        if (!stream_write(s, &tmp[--i], 1)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Write an unsigned value as lowercase hexadecimal text.
 * @param s  Transport stream.
 * @param v  Value to write.
 * @return   true when every byte write succeeds.
 */
static bool stream_write_hex(irr_http_response_t *s, size_t v)
{
    static const char digits[] = "0123456789abcdef";
    char tmp[2 * sizeof(size_t)];
    int i = 0;
    do {
        tmp[i++] = digits[v & 0xFu];
        v >>= 4;
    } while (v != 0u);
    while (i > 0) {
        if (!stream_write(s, &tmp[--i], 1)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Compare two NUL-terminated strings case-insensitively (ASCII).
 * @param a  First string.
 * @param b  Second string.
 * @return   true when the strings are equal ignoring ASCII case.
 */
static bool ci_equal(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

/**
 * @brief Look up the reason phrase for a status code.
 */
const char *irr_http_reason(int status)
{
    switch (status) {
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 204:
        return "No Content";
    case 400:
        return "Bad Request";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 409:
        return "Conflict";
    case 413:
        return "Payload Too Large";
    case 415:
        return "Unsupported Media Type";
    case 431:
        return "Request Header Fields Too Large";
    case 500:
        return "Internal Server Error";
    case 503:
        return "Service Unavailable";
    default:
        return "Unknown";
    }
}

/**
 * @brief Write the HTTP status line for a status code.
 * @param resp    Response bound to the stream.
 * @param status  HTTP status code.
 */
static void send_status(irr_http_response_t *resp, int status)
{
    irr_http_response_t *s = resp;
    stream_write_str(s, "HTTP/1.1 ");
    stream_write_u(s, (size_t)status);
    stream_write_str(s, " ");
    stream_write_str(s, irr_http_reason(status));
    stream_write_str(s, "\r\n");
}

/**
 * @brief Write one response header line.
 * @param resp   Response bound to the stream.
 * @param name   Header name.
 * @param value  Header value.
 */
static void send_header(irr_http_response_t *resp, const char *name, const char *value)
{
    irr_http_response_t *s = resp;
    stream_write_str(s, name);
    stream_write_str(s, ": ");
    stream_write_str(s, value);
    stream_write_str(s, "\r\n");
}

/**
 * @brief Terminate the response header block.
 * @param resp  Response bound to the stream; marks headers as sent.
 */
static void end_headers(irr_http_response_t *resp)
{
    if (stream_write_str(resp, "\r\n")) resp->headers_sent = true;
}

/**
 * @brief One-shot response with Content-Length and an optional Content-Encoding.
 */
void irr_http_respond_encoded(irr_http_response_t *resp, int status,
                              const char *content_type, const char *content_encoding,
                              const uint8_t *body, size_t body_len)
{
    irr_http_respond_begin(resp, status, content_type, content_encoding, body_len);
    irr_http_respond_body(resp, body, body_len);
}

/**
 * @brief Begin a streamed Content-Length response.
 *
 * @note The caller must send exactly @p content_length bytes through
 *       irr_http_respond_body(); the core does not enforce the total.
 */
void irr_http_respond_begin(irr_http_response_t *resp, int status,
                            const char *content_type, const char *content_encoding,
                            size_t content_length)
{
    irr_http_response_t *s = resp;
    send_status(resp, status);
    send_header(resp, "Content-Type", content_type);
    if (content_encoding != NULL) {
        send_header(resp, "Content-Encoding", content_encoding);
    }
    stream_write_str(s, "Content-Length: ");
    stream_write_u(s, content_length);
    stream_write_str(s, "\r\n");
    send_header(resp, "Connection", "close");
    end_headers(resp);
}

/**
 * @brief Append body bytes to a streamed Content-Length response.
 */
void irr_http_respond_body(irr_http_response_t *resp, const uint8_t *data, size_t len)
{
    if (len != 0u) {
        stream_write(resp, data, len);
    }
}

/**
 * @brief One-shot response with Content-Length.
 */
void irr_http_respond(irr_http_response_t *resp, int status, const char *content_type,
                      const uint8_t *body, size_t body_len)
{
    irr_http_respond_encoded(resp, status, content_type, NULL, body, body_len);
}

/**
 * @brief Send a fixed JSON body with the JSON content type.
 */
void irr_http_respond_json(irr_http_response_t *resp, int status, const char *json,
                           size_t len)
{
    irr_http_respond(resp, status, "application/json; charset=utf-8",
                     (const uint8_t *)json, len);
}

/**
 * @brief Begin an SSE response (headers plus chunked Transfer-Encoding).
 */
void irr_http_sse_begin(irr_http_response_t *resp)
{
    send_status(resp, 200);
    send_header(resp, "Content-Type", "text/event-stream");
    send_header(resp, "Cache-Control", "no-cache");
    send_header(resp, "Connection", "keep-alive");
    send_header(resp, "Transfer-Encoding", "chunked");
    end_headers(resp);
    if (!resp->write_failed) resp->chunked = true;
}

/**
 * @brief Write one HTTP chunk (hex length, CRLF, data, CRLF).
 * @param resp  Response bound to the stream.
 * @param data  Chunk bytes.
 * @param len   Chunk length; zero writes nothing.
 * @return      true when every byte write succeeds.
 */
static bool write_chunk(irr_http_response_t *resp, const void *data, size_t len)
{
    if (resp->write_failed) return false;
    if (len == 0u) return true;
    return stream_write_hex(resp, len) &&
        stream_write_str(resp, "\r\n") &&
        stream_write(resp, data, len) &&
        stream_write_str(resp, "\r\n");
}

/**
 * @brief Write one SSE field as a chunk.
 * @param resp        Response bound to the stream.
 * @param prefix      Field prefix bytes (e.g. "data: ").
 * @param prefix_len  Prefix length in bytes.
 * @param data        Field data bytes.
 * @param len         Field data length in bytes.
 * @return            true when every byte write succeeds.
 */
static bool write_sse_field(irr_http_response_t *resp, const char *prefix,
                            size_t prefix_len, const char *data, size_t len)
{
    return stream_write_hex(resp, prefix_len + len + 1u) &&
        stream_write_str(resp, "\r\n") &&
        stream_write(resp, prefix, prefix_len) &&
        (len == 0u || stream_write(resp, data, len)) &&
        stream_write_str(resp, "\n\r\n");
}

/**
 * @brief Send one SSE event.
 *
 * Rejects invalid lengths, NUL bytes and event-name line injection before
 * writing; data line endings are normalized into separate SSE data fields.
 *
 */
bool irr_http_sse_send(irr_http_response_t *resp, const char *event, size_t event_len,
                       const char *data, size_t data_len)
{
    if (resp == NULL || resp->stream == NULL || resp->write_failed || !resp->chunked ||
        event_len > IRR_HTTP_MAX_SSE_EVENT || data_len > IRR_HTTP_MAX_SSE_DATA ||
        (event == NULL && event_len != 0u) || (data == NULL && data_len != 0u))
        return false;
    for (size_t i = 0; i < event_len; ++i)
        if (event[i] == '\r' || event[i] == '\n' || event[i] == '\0') return false;
    for (size_t i = 0; i < data_len; ++i)
        if (data[i] == '\0') return false;
    if (event_len != 0u && !write_sse_field(resp, "event: ", 7u, event, event_len))
        return false;
    size_t start = 0;
    for (size_t i = 0; i <= data_len; ++i) {
        if (i != data_len && data[i] != '\n' && data[i] != '\r') continue;
        if (!write_sse_field(resp, "data: ", 6u,
                             data == NULL ? "" : data + start, i - start)) return false;
        if (i < data_len && data[i] == '\r' && i + 1u < data_len && data[i + 1u] == '\n')
            ++i;
        start = i + 1u;
    }
    return write_chunk(resp, "\n", 1u);
}

/**
 * @brief Begin a generic chunked response.
 */
void irr_http_chunked_begin(irr_http_response_t *resp, int status,
                            const char *content_type)
{
    send_status(resp, status);
    send_header(resp, "Content-Type", content_type);
    send_header(resp, "Cache-Control", "no-store");
    send_header(resp, "Connection", "close");
    send_header(resp, "Transfer-Encoding", "chunked");
    end_headers(resp);
    if (!resp->write_failed) resp->chunked = true;
}

/**
 * @brief Send one chunk in a chunked response.
 */
void irr_http_send_chunk(irr_http_response_t *resp, const uint8_t *data, size_t len)
{
    if (len == 0u) {
        return;
    }
    (void)write_chunk(resp, data, len);
}

/**
 * @brief End a chunked response with the terminating chunk.
 */
void irr_http_chunked_end(irr_http_response_t *resp)
{
    stream_write_str(resp, "0\r\n\r\n");
    resp->chunked = false;
}

/**
 * @brief End an SSE response with the terminating chunk.
 */
void irr_http_sse_end(irr_http_response_t *resp)
{
    irr_http_chunked_end(resp);
}

/* ---- request parsing --------------------------------------------------- */

/**
 * @brief Read a single CRLF-terminated line and strip the CRLF.
 * @param stream  Transport stream.
 * @param buf     Destination buffer.
 * @param cap     Destination capacity.
 * @return        Bytes read (>=0), or -1 on error, EOF or an overlong line.
 */
static long read_line(irr_http_stream_t *stream, char *buf, size_t cap)
{
    size_t n = 0;
    while (n < cap - 1u) {
        uint8_t c;
        size_t got = 0;
        int r = stream->read(stream->ctx, &c, 1, &got);
        if (r < 0) {
            return -1;
        }
        if (got == 0) {
            return -1;
        }
        if (c == '\n') {
            buf[n] = '\0';
            if (n > 0 && buf[n - 1] == '\r') {
                buf[n - 1] = '\0';
                return (long)(n - 1);
            }
            return -1;
        }
        if (c == 0u || c == 127u || (c < 32u && c != '\r' && c != '\t') ||
            (n > 0u && buf[n - 1u] == '\r')) return -1;
        buf[n++] = (char)c;
    }
    return -1; /* line too long */
}

/**
 * @brief Parse the request line into method, path and query.
 * @param req   Request to fill.
 * @param line  NUL-terminated request line, modified in place.
 * @return      true for a valid HTTP/1.0 or HTTP/1.1 request line.
 */
static bool parse_request_line(irr_http_request_t *req, char *line)
{
    /* "METHOD SP TARGET SP HTTP/x.y" */
    char *sp1 = strchr(line, ' ');
    if (sp1 == NULL) {
        return false;
    }
    *sp1 = '\0';
    size_t method_len = strlen(line);
    if (method_len == 0u || method_len >= sizeof(req->method)) return false;
    for (size_t i = 0; i < method_len; ++i)
        if (line[i] < 'A' || line[i] > 'Z') return false;
    memcpy(req->method, line, method_len + 1u);

    char *target = sp1 + 1;
    char *sp2 = strchr(target, ' ');
    if (sp2 == NULL || (strcmp(sp2 + 1, "HTTP/1.1") != 0 &&
                       strcmp(sp2 + 1, "HTTP/1.0") != 0)) return false;
    *sp2 = '\0';
    if (target[0] != '/') return false;
    for (char *p = target; *p != '\0'; ++p)
        if ((unsigned char)*p <= 32u || *p == '#') return false;

    /* Split path and query. */
    char *q = strchr(target, '?');
    if (q != NULL) {
        *q = '\0';
        if (strlen(q + 1) >= sizeof(req->query)) return false;
        memcpy(req->query, q + 1, strlen(q + 1) + 1u);
    } else {
        req->query[0] = '\0';
    }
    if (strlen(target) >= sizeof(req->path)) return false;
    memcpy(req->path, target, strlen(target) + 1u);
    return true;
}

/**
 * @brief Send a plain-text rejection response.
 * @param resp    Response bound to the stream.
 * @param status  HTTP status code to send.
 * @return        Always 1, the close-connection result for irr_http_serve().
 */
static int reject_request(irr_http_response_t *resp, int status)
{
    const char *reason = irr_http_reason(status);
    irr_http_respond(resp, status, "text/plain", (const uint8_t *)reason, strlen(reason));
    return 1;
}

/**
 * @brief Test whether a mutation request's Origin is acceptable.
 *
 * The origin authority must be a single exact Host value, not a URL prefix.
 * This does not replace the listener's trusted-Host/rebinding policy.
 *
 * @param req  Parsed request.
 * @return     true when no Origin was supplied (non-browser client) or the
 *             http:// authority exactly matches Host; false otherwise.
 */
bool irr_http_request_origin_allowed(const irr_http_request_t *req)
{
    if (ci_equal(req->fetch_site, "cross-site")) return false;
    if (req->origin[0] == '\0') return true; /* non-browser client */
    const char *authority;
    /* Current adapters are plaintext HTTP. A future TLS adapter must explicitly
     * supply its scheme instead of treating HTTP and HTTPS as one origin. */
    if (strncmp(req->origin, "http://", 7u) != 0) return false;
    authority = req->origin + 7u;
    if (req->host[0] == '\0' || authority[0] == '\0') return false;
    for (const char *p = authority; *p != '\0'; ++p)
        if (*p == '/' || *p == '?' || *p == '#' || *p == '@' || *p == ',' ||
            *p == '\\' || (unsigned char)*p <= 32u) return false;
    return ci_equal(authority, req->host);
}

/**
 * @brief Test whether a mutation body uses an accepted media type.
 * @param value  Content-Type header value.
 * @return       true for application/json or application/octet-stream,
 *               ignoring parameters and surrounding whitespace.
 */
static bool mutation_type_allowed(const char *value)
{
    char media[IRR_HTTP_MAX_CONTENT_TYPE];
    size_t n = 0;
    while (value[n] != '\0' && value[n] != ';') ++n;
    while (n > 0u && (value[n - 1u] == ' ' || value[n - 1u] == '\t')) --n;
    memcpy(media, value, n);
    media[n] = '\0';
    return ci_equal(media, "application/json") || ci_equal(media, "application/octet-stream");
}

/**
 * @brief Handle one request, with a fallback handler for unmatched routes.
 *                     built-in 404.
 *                     connection should close after a rejected request.
 */
int irr_http_serve_guarded(irr_http_stream_t *stream, irr_http_request_t *req,
                      const irr_http_route_t *routes, size_t route_count,
                      irr_http_handler_t fallback, irr_http_guard_t guard, void *guard_ctx)
{
    irr_http_response_t resp;
    resp.stream = stream;
    resp.headers_sent = false;
    resp.chunked = false;
    resp.write_failed = false;

    memset(req, 0, sizeof(*req));
    req->content_type[0] = '\0';

    char line[IRR_HTTP_MAX_HEADER_LINE];
    if (read_line(stream, line, sizeof(line)) < 0) {
        return -1;
    }
    if (!parse_request_line(req, line)) {
        irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
        return 1;
    }

    /* Headers. */
    size_t content_length = 0;
    bool have_length = false;
    bool have_type = false, have_host = false, have_origin = false, have_site = false;
    size_t header_bytes = 0;
    for (unsigned count = 0; ; ++count) {
        long n = read_line(stream, line, sizeof(line));
        if (n < 0) {
            irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
            return 1;
        }
        if (n == 0) {
            break; /* empty line = end of headers */
        }
        header_bytes += (size_t)n + 2u;
        if (count >= IRR_HTTP_MAX_HEADERS || header_bytes > IRR_HTTP_MAX_HEADER_BYTES)
            return reject_request(&resp, 431);
        char *colon = strchr(line, ':');
        if (colon == NULL) {
            irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
            return 1;
        }
        *colon = '\0';
        if (line[0] == '\0') return reject_request(&resp, 400);
        for (char *p = line; *p != '\0'; ++p) {
            if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                (*p >= '0' && *p <= '9') || strchr("!#$%&'*+-.^_`|~", *p) != NULL)
                continue;
            return reject_request(&resp, 400);
        }
        char *value = colon + 1;
        while (*value == ' ' || *value == '\t') {
            value++;
        }
        size_t value_len = strlen(value);
        while (value_len > 0u && (value[value_len - 1u] == ' ' || value[value_len - 1u] == '\t'))
            value[--value_len] = '\0';
        if (ci_equal(line, "Content-Length")) {
            if (have_length || value[0] == '\0') return reject_request(&resp, 400);
            content_length = 0;
            for (char *p = value; *p != '\0'; p++) {
                if (*p < '0' || *p > '9' ||
                    content_length > (SIZE_MAX - (size_t)(*p - '0')) / 10u)
                    return reject_request(&resp, 400);
                content_length = content_length * 10u + (size_t)(*p - '0');
            }
            have_length = true;
        } else if (ci_equal(line, "Content-Type")) {
            if (have_type || value_len >= sizeof(req->content_type))
                return reject_request(&resp, 400);
            have_type = true;
            memcpy(req->content_type, value, value_len + 1u);
        } else if (ci_equal(line, "Accept-Encoding")) {
            if (value_len >= sizeof(req->accept_encoding)) return reject_request(&resp, 400);
            memcpy(req->accept_encoding, value, value_len + 1u);
        } else if (ci_equal(line, "Host")) {
            if (have_host || value_len == 0u || value_len >= sizeof(req->host))
                return reject_request(&resp, 400);
            have_host = true;
            memcpy(req->host, value, value_len + 1u);
        } else if (ci_equal(line, "Origin")) {
            if (have_origin || value_len == 0u || value_len >= sizeof(req->origin))
                return reject_request(&resp, 400);
            have_origin = true;
            memcpy(req->origin, value, value_len + 1u);
        } else if (ci_equal(line, "Sec-Fetch-Site")) {
            if (have_site || value_len == 0u || value_len >= sizeof(req->fetch_site))
                return reject_request(&resp, 400);
            have_site = true;
            memcpy(req->fetch_site, value, value_len + 1u);
        } else if (ci_equal(line, "Transfer-Encoding")) {
            return reject_request(&resp, 400); /* request chunking is unsupported */
        }
    }

    if (guard) {
        bool allowed = guard(guard_ctx, req, &resp);
        if (resp.write_failed) return -1;
        if (!allowed) {
            if (!resp.headers_sent) {
                (void)reject_request(&resp, 403);
                return resp.write_failed ? -1 : 1;
            }
            return 0;
        }
    }
    if (strcmp(req->method, "POST") == 0 || strcmp(req->method, "OPTIONS") == 0) {
        if (!irr_http_request_origin_allowed(req)) return reject_request(&resp, 403);
    }
    if (have_length && content_length > IRR_HTTP_MAX_BODY) {
        req->body_too_large = true;
        return reject_request(&resp, 413);
    }
    if (strcmp(req->method, "POST") == 0 && (content_length != 0u || have_type) &&
        !mutation_type_allowed(req->content_type))
        return reject_request(&resp, 415);

    /* Body. */
    if (have_length) {
        size_t got = 0;
        while (got < content_length) {
            size_t chunk = 0;
            int r = stream->read(stream->ctx, &req->body[got], content_length - got, &chunk);
            if (r < 0 || chunk == 0) {
                return -1;
            }
            got += chunk;
        }
        req->body_len = content_length;
    }

    /* Same-origin OPTIONS never grants cross-origin access. */
    if (strcmp(req->method, "OPTIONS") == 0) {
        irr_http_respond(&resp, 204, "text/plain", NULL, 0);
        return resp.write_failed ? -1 : 0;
    }
    if (strcmp(req->method, "GET") != 0 && strcmp(req->method, "POST") != 0)
        return reject_request(&resp, 405);

    /* Dispatch. */
    for (size_t i = 0; i < route_count; i++) {
        if (strcmp(routes[i].method, req->method) == 0 &&
            strcmp(routes[i].path, req->path) == 0) {
            routes[i].handler(req, &resp);
            if (resp.chunked) {
                /* handler started SSE; it is expected to end it. */
            }
            return resp.write_failed ? -1 : 0;
        }
    }

    if (fallback != NULL) {
        fallback(req, &resp);
        return resp.write_failed ? -1 : 0;
    }

    irr_http_respond(&resp, 404, "application/json; charset=utf-8",
                     (const uint8_t *)"{\"error\":\"not_found\"}",
                     sizeof("{\"error\":\"not_found\"}") - 1u);
    return resp.write_failed ? -1 : 0;
}

/**
 * @brief Handle a single request on the stream: parse, dispatch, respond.
 *                     connection should close after a rejected request.
 */
int irr_http_serve_ex(irr_http_stream_t *stream, irr_http_request_t *req,
    const irr_http_route_t *routes, size_t route_count, irr_http_handler_t fallback)
{
    return irr_http_serve_guarded(stream, req, routes, route_count, fallback, NULL, NULL);
}

int irr_http_serve(irr_http_stream_t *stream, irr_http_request_t *req,
                   const irr_http_route_t *routes, size_t route_count)
{
    return irr_http_serve_ex(stream, req, routes, route_count, NULL);
}

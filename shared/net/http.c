#include "shared/net/http.h"

#include <string.h>

/* ---- helpers ----------------------------------------------------------- */

static bool stream_write(irr_http_stream_t *s, const void *data, size_t len)
{
    return s->write(s->ctx, (const uint8_t *)data, len) == 0;
}

static bool stream_write_str(irr_http_stream_t *s, const char *str)
{
    return stream_write(s, str, strlen(str));
}

static bool stream_write_u(irr_http_stream_t *s, size_t v)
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

static bool stream_write_hex(irr_http_stream_t *s, unsigned long v)
{
    static const char digits[] = "0123456789abcdef";
    char tmp[2 * sizeof(unsigned long)];
    int i = 0;
    do {
        tmp[i++] = digits[v & 0xFu];
        v >>= 4;
    } while (v != 0ul);
    while (i > 0) {
        if (!stream_write(s, &tmp[--i], 1)) {
            return false;
        }
    }
    return true;
}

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
    case 500:
        return "Internal Server Error";
    default:
        return "Unknown";
    }
}

static void send_status(irr_http_response_t *resp, int status)
{
    irr_http_stream_t *s = resp->stream;
    stream_write_str(s, "HTTP/1.1 ");
    stream_write_u(s, (size_t)status);
    stream_write_str(s, " ");
    stream_write_str(s, irr_http_reason(status));
    stream_write_str(s, "\r\n");
}

static void send_header(irr_http_response_t *resp, const char *name, const char *value)
{
    irr_http_stream_t *s = resp->stream;
    stream_write_str(s, name);
    stream_write_str(s, ": ");
    stream_write_str(s, value);
    stream_write_str(s, "\r\n");
}

static void end_headers(irr_http_response_t *resp)
{
    stream_write_str(resp->stream, "\r\n");
    resp->headers_sent = true;
}

static void send_cors_headers(irr_http_response_t *resp)
{
    send_header(resp, "Access-Control-Allow-Origin", "*");
    send_header(resp, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    send_header(resp, "Access-Control-Allow-Headers", "Content-Type");
}

void irr_http_respond_encoded(irr_http_response_t *resp, int status,
                              const char *content_type, const char *content_encoding,
                              const uint8_t *body, size_t body_len)
{
    irr_http_stream_t *s = resp->stream;
    send_status(resp, status);
    send_cors_headers(resp);
    send_header(resp, "Content-Type", content_type);
    if (content_encoding != NULL) {
        send_header(resp, "Content-Encoding", content_encoding);
    }
    stream_write_str(s, "Content-Length: ");
    stream_write_u(s, body_len);
    stream_write_str(s, "\r\n");
    send_header(resp, "Connection", "close");
    end_headers(resp);
    if (body_len != 0u) {
        stream_write(s, body, body_len);
    }
}

void irr_http_respond(irr_http_response_t *resp, int status, const char *content_type,
                      const uint8_t *body, size_t body_len)
{
    irr_http_respond_encoded(resp, status, content_type, NULL, body, body_len);
}

void irr_http_respond_json(irr_http_response_t *resp, int status, const char *json,
                           size_t len)
{
    irr_http_respond(resp, status, "application/json; charset=utf-8",
                     (const uint8_t *)json, len);
}

void irr_http_sse_begin(irr_http_response_t *resp)
{
    send_status(resp, 200);
    send_cors_headers(resp);
    send_header(resp, "Content-Type", "text/event-stream");
    send_header(resp, "Cache-Control", "no-cache");
    send_header(resp, "Connection", "keep-alive");
    send_header(resp, "Transfer-Encoding", "chunked");
    end_headers(resp);
    resp->chunked = true;
}

void irr_http_sse_send(irr_http_response_t *resp, const char *event, const char *data)
{
    irr_http_stream_t *s = resp->stream;
    /* Build the event payload, then emit as one chunk. */
    char buf[1024];
    size_t n = 0;
    if (event != NULL) {
        size_t el = strlen(event);
        if (el + n + 8 < sizeof(buf)) {
            memcpy(&buf[n], "event: ", 7);
            n += 7;
            memcpy(&buf[n], event, el);
            n += el;
            buf[n++] = '\n';
        }
    }
    size_t dl = strlen(data);
    if (dl + n + 8 < sizeof(buf)) {
        memcpy(&buf[n], "data: ", 6);
        n += 6;
        memcpy(&buf[n], data, dl);
        n += dl;
        buf[n++] = '\n';
    }
    buf[n++] = '\n';

    stream_write_u(s, n);
    stream_write_str(s, "\r\n");
    stream_write(s, buf, n);
    stream_write_str(s, "\r\n");
}

void irr_http_chunked_begin(irr_http_response_t *resp, int status,
                            const char *content_type)
{
    send_status(resp, status);
    send_cors_headers(resp);
    send_header(resp, "Content-Type", content_type);
    send_header(resp, "Cache-Control", "no-store");
    send_header(resp, "Connection", "close");
    send_header(resp, "Transfer-Encoding", "chunked");
    end_headers(resp);
    resp->chunked = true;
}

void irr_http_send_chunk(irr_http_response_t *resp, const uint8_t *data, size_t len)
{
    if (len == 0u) {
        return;
    }
    stream_write_hex(resp->stream, (unsigned long)len);
    stream_write_str(resp->stream, "\r\n");
    stream_write(resp->stream, data, len);
    stream_write_str(resp->stream, "\r\n");
}

void irr_http_chunked_end(irr_http_response_t *resp)
{
    stream_write_str(resp->stream, "0\r\n\r\n");
    resp->chunked = false;
}

void irr_http_sse_end(irr_http_response_t *resp)
{
    stream_write_str(resp->stream, "0\r\n\r\n");
    resp->chunked = false;
}

/* ---- request parsing --------------------------------------------------- */

/* Read a single CRLF-terminated line (strips CRLF). Returns bytes read (>=0),
 * or -1 on error/EOF. */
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
            return (long)n;
        }
        buf[n++] = (char)c;
    }
    return -1; /* line too long */
}

static void parse_request_line(irr_http_request_t *req, char *line)
{
    /* "METHOD SP TARGET SP HTTP/x.y" */
    char *sp1 = strchr(line, ' ');
    if (sp1 == NULL) {
        req->method[0] = '\0';
        return;
    }
    *sp1 = '\0';
    strncpy(req->method, line, IRR_HTTP_MAX_METHOD - 1u);
    req->method[IRR_HTTP_MAX_METHOD - 1u] = '\0';

    char *target = sp1 + 1;
    char *sp2 = strchr(target, ' ');
    if (sp2 != NULL) {
        *sp2 = '\0';
    }

    /* Split path and query. */
    char *q = strchr(target, '?');
    if (q != NULL) {
        *q = '\0';
        strncpy(req->query, q + 1, IRR_HTTP_MAX_QUERY - 1u);
        req->query[IRR_HTTP_MAX_QUERY - 1u] = '\0';
    } else {
        req->query[0] = '\0';
    }
    strncpy(req->path, target, IRR_HTTP_MAX_PATH - 1u);
    req->path[IRR_HTTP_MAX_PATH - 1u] = '\0';
}

int irr_http_serve_ex(irr_http_stream_t *stream, irr_http_request_t *req,
                      const irr_http_route_t *routes, size_t route_count,
                      irr_http_handler_t fallback)
{
    irr_http_response_t resp;
    resp.stream = stream;
    resp.headers_sent = false;
    resp.chunked = false;

    memset(req, 0, sizeof(*req));
    req->content_type[0] = '\0';

    char line[IRR_HTTP_MAX_HEADER_LINE];
    if (read_line(stream, line, sizeof(line)) < 0) {
        return -1;
    }
    parse_request_line(req, line);
    if (req->method[0] == '\0' || req->path[0] == '\0') {
        irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
        return 1;
    }

    /* Headers. */
    size_t content_length = 0;
    bool have_length = false;
    for (;;) {
        long n = read_line(stream, line, sizeof(line));
        if (n < 0) {
            irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
            return 1;
        }
        if (n == 0) {
            break; /* empty line = end of headers */
        }
        char *colon = strchr(line, ':');
        if (colon == NULL) {
            irr_http_respond(&resp, 400, "text/plain", (const uint8_t *)"bad request\r\n",
                         sizeof("bad request\r\n") - 1u);
            return 1;
        }
        *colon = '\0';
        char *value = colon + 1;
        while (*value == ' ' || *value == '\t') {
            value++;
        }
        if (ci_equal(line, "Content-Length")) {
            content_length = 0;
            for (char *p = value; *p >= '0' && *p <= '9'; p++) {
                content_length = content_length * 10u + (size_t)(*p - '0');
            }
            have_length = true;
        } else if (ci_equal(line, "Content-Type")) {
            strncpy(req->content_type, value, IRR_HTTP_MAX_CONTENT_TYPE - 1u);
            req->content_type[IRR_HTTP_MAX_CONTENT_TYPE - 1u] = '\0';
        } else if (ci_equal(line, "Accept-Encoding")) {
            strncpy(req->accept_encoding, value, IRR_HTTP_MAX_CONTENT_TYPE - 1u);
            req->accept_encoding[IRR_HTTP_MAX_CONTENT_TYPE - 1u] = '\0';
        }
    }

    /* Body. */
    if (have_length) {
        if (content_length > IRR_HTTP_MAX_BODY) {
            req->body_too_large = true;
            irr_http_respond(&resp, 413, "text/plain",
                             (const uint8_t *)"payload too large\r\n",
                             sizeof("payload too large\r\n") - 1u);
            return 1;
        }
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

    /* CORS preflight: answer OPTIONS without routing. The request is fully
     * consumed above so the connection closes cleanly. */
    if (strcmp(req->method, "OPTIONS") == 0) {
        irr_http_respond(&resp, 204, "text/plain", NULL, 0);
        return 0;
    }

    /* Dispatch. */
    for (size_t i = 0; i < route_count; i++) {
        if (strcmp(routes[i].method, req->method) == 0 &&
            strcmp(routes[i].path, req->path) == 0) {
            routes[i].handler(req, &resp);
            if (resp.chunked) {
                /* handler started SSE; it is expected to end it. */
            }
            return 0;
        }
    }

    if (fallback != NULL) {
        fallback(req, &resp);
        return 0;
    }

    irr_http_respond(&resp, 404, "application/json; charset=utf-8",
                     (const uint8_t *)"{\"error\":\"not_found\"}",
                     sizeof("{\"error\":\"not_found\"}") - 1u);
    return 0;
}

int irr_http_serve(irr_http_stream_t *stream, irr_http_request_t *req,
                   const irr_http_route_t *routes, size_t route_count)
{
    return irr_http_serve_ex(stream, req, routes, route_count, NULL);
}

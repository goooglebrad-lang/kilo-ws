// REQ: WC-T-011, UI-T-003, SIM-T-008 — host static-file fallback module
#include "static_files.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#define IRR_STATIC_BUF_BYTES 16384u
#define IRR_STATIC_PATH_BYTES (IRR_HTTP_MAX_PATH + 512u)

const char *irr_static_content_type(const char *path)
{
    if (strstr(path, ".html") != NULL) {
        return "text/html; charset=utf-8";
    }
    if (strstr(path, ".css") != NULL) {
        return "text/css";
    }
    if (strstr(path, ".js") != NULL) {
        return "application/javascript";
    }
    return "application/octet-stream";
}

static void not_found_json(irr_http_response_t *resp)
{
    static const char body[] = "{\"error\":\"not_found\"}";
    irr_http_respond_json(resp, 404, body, sizeof(body) - 1u);
}

static bool accepts_gzip(const char *encoding)
{
    bool gzip_seen = false;
    bool gzip_allowed = true;
    bool wildcard_allowed = false;
    while (*encoding != '\0') {
        const char *end = strchr(encoding, ',');
        if (end == NULL) {
            end = encoding + strlen(encoding);
        }
        const char *p = encoding;
        while (p < end && (*p == ' ' || *p == '\t')) {
            ++p;
        }
        const char *token = p;
        while (p < end && *p != ';' && *p != ' ' && *p != '\t') {
            ++p;
        }
        size_t token_len = (size_t)(p - token);
        while (p < end && (*p == ' ' || *p == '\t')) {
            ++p;
        }
        bool allowed = true;
        if (p < end) {
            bool valid = *p++ == ';';
            while (p < end && (*p == ' ' || *p == '\t')) {
                ++p;
            }
            valid = valid && p < end && (*p == 'q' || *p == 'Q');
            if (p < end) {
                ++p;
            }
            valid = valid && p < end && *p == '=';
            if (p < end) {
                ++p;
            }
            bool one = p < end && *p == '1';
            valid = valid && p < end && (*p == '0' || one);
            if (p < end) {
                ++p;
            }
            allowed = one;
            if (p < end && *p == '.') {
                ++p;
                unsigned digits = 0;
                while (p < end && *p >= '0' && *p <= '9') {
                    if (*p != '0') {
                        allowed = true;
                        valid = valid && !one;
                    }
                    ++digits;
                    ++p;
                }
                valid = valid && digits <= 3;
            }
            while (p < end && (*p == ' ' || *p == '\t')) {
                ++p;
            }
            allowed = allowed && valid && p == end;
        }
        if (token_len == 4 && strncasecmp(token, "gzip", token_len) == 0) {
            gzip_seen = true;
            /* Conflicting duplicate entries cannot override a refusal. */
            gzip_allowed = gzip_allowed && allowed;
        } else if (token_len == 1 && *token == '*') {
            wildcard_allowed = allowed;
        }
        encoding = *end == ',' ? end + 1 : end;
    }
    return gzip_seen ? gzip_allowed : wildcard_allowed;
}

/* Stream a file with a true Content-Length in bounded chunks so large assets
 * are never silently truncated (F14). Returns false only when the file cannot
 * be opened, so the caller may fall through to the next candidate; once opened
 * the response is committed. */
static bool serve_file(irr_http_response_t *resp, const char *path,
                       const char *content_type, const char *content_encoding)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        not_found_json(resp);
        return true; /* opened, response committed */
    }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        not_found_json(resp);
        return true;
    }

    irr_http_respond_begin(resp, 200, content_type, content_encoding, (size_t)size);

    char buf[IRR_STATIC_BUF_BYTES];
    long remaining = size;
    while (remaining > 0) {
        size_t want = ((size_t)remaining < sizeof(buf)) ? (size_t)remaining
                                                        : sizeof(buf);
        size_t n = fread(buf, 1u, want, f);
        if (n == 0u) {
            break; /* short read: connection closes, client sees truncation */
        }
        irr_http_respond_body(resp, (const uint8_t *)buf, n);
        remaining -= (long)n;
    }
    fclose(f);
    return true;
}

void irr_static_serve_dir(const char *dir, const irr_http_request_t *req,
                          irr_http_response_t *resp)
{
    const char *p = req->path;

    if (strcmp(req->method, "GET") != 0 || strstr(p, "..") != NULL) {
        not_found_json(resp);
        return;
    }
    if (strcmp(p, "/") == 0) {
        p = "/index.html";
    }

    char fp[IRR_STATIC_PATH_BYTES];
    snprintf(fp, sizeof(fp), "%s%s", dir, p);

    const char *ct = irr_static_content_type(fp);

    if (accepts_gzip(req->accept_encoding)) {
        char gz[IRR_STATIC_PATH_BYTES + 16u];
        snprintf(gz, sizeof(gz), "%s.gz", fp);
        if (serve_file(resp, gz, ct, "gzip")) {
            return;
        }
    }

    if (serve_file(resp, fp, ct, NULL)) {
        return;
    }
    not_found_json(resp);
}

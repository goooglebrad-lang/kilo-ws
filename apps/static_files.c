#include "static_files.h"

#include <stdio.h>
#include <string.h>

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

static bool read_file(const char *path, char *buf, size_t cap, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    size_t n = fread(buf, 1u, cap - 1u, f);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) {
        return false;
    }
    buf[n] = '\0';
    *len = n;
    return true;
}

static void not_found_json(irr_http_response_t *resp)
{
    static const char body[] = "{\"error\":\"not_found\"}";
    irr_http_respond_json(resp, 404, body, sizeof(body) - 1u);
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

    char buf[IRR_STATIC_BUF_BYTES];
    size_t len = 0;

    if (strstr(req->accept_encoding, "gzip") != NULL) {
        char gz[IRR_STATIC_PATH_BYTES + 16u];
        snprintf(gz, sizeof(gz), "%s.gz", fp);
        if (read_file(gz, buf, sizeof(buf), &len)) {
            irr_http_respond_encoded(resp, 200, irr_static_content_type(fp), "gzip",
                                     (const uint8_t *)buf, len);
            return;
        }
    }

    if (!read_file(fp, buf, sizeof(buf), &len)) {
        not_found_json(resp);
        return;
    }
    irr_http_respond(resp, 200, irr_static_content_type(fp), (const uint8_t *)buf, len);
}

#ifndef IRR_APPS_STATIC_FILES_H
#define IRR_APPS_STATIC_FILES_H

/*
 * Host static-file fallback for the JSON APIs (S39).
 *
 * Serves a directory tree rooted at `dir` under the request path, mapping `/`
 * to `index.html`, serving a `<file>.gz` sibling with `Content-Encoding: gzip`
 * when the client advertises gzip, and rejecting path traversal. Shared by the
 * host servers and the WebUI acceptance test so both exercise the same code.
 */

// REQ: WC-T-011 — /api/v1 static asset serving
// REQ: UI-T-003 — static asset + gzip serving with traversal guard
// REQ: SIM-T-008 — shared static module used by the simulator listener

#include "shared/net/http.h"

#ifdef __cplusplus
extern "C" {
#endif

const char *irr_static_content_type(const char *path);
void irr_static_serve_dir(const char *dir, const irr_http_request_t *req,
                          irr_http_response_t *resp);

#ifdef __cplusplus
}
#endif

#endif /* IRR_APPS_STATIC_FILES_H */

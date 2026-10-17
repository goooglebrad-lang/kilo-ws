#ifndef WEBUI_H
#define WEBUI_H

/*
 * Web UI server (host only).
 *
 * Stands in for the WC's embedded web server (LwIP on target). Serves a small
 * dashboard and a JSON status/log API. Excluded from target builds.
 */

#ifdef __cplusplus
extern "C" {
#endif

void webui_start(void);

#ifdef __cplusplus
}
#endif

#endif /* WEBUI_H */

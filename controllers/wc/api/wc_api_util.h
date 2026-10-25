#ifndef IRR_CONTROLLERS_WC_API_WC_API_UTIL_H
#define IRR_CONTROLLERS_WC_API_WC_API_UTIL_H

/*
 * File-scope helpers shared by the WC API handlers (wc_api.c) and their unit
 * tests. Everything here is pure and side-effect-free; functions are declared
 * `static inline` so the header adds no public API surface and the WC singleton
 * stays file-scope in wc_api.c.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "shared/data/history.h"
#include "shared/data/query.h"
#include "shared/net/http.h"

/* Host-model enum values (comments in wc_api.c mirror these). */
#define IRR_WC_MODE_AUTO 0u
#define IRR_WC_MODE_SLAVE 1u
#define IRR_WC_MODE_TEST 2u

#define IRR_WC_WATERING_MAINTENANCE 0u
#define IRR_WC_WATERING_PORTION 1u

#define IRR_WC_PERIOD_NIGHT 0u
#define IRR_WC_PERIOD_DAY 1u
#define IRR_WC_PERIOD_ALLDAY 2u

#define IRR_WC_LANE_STATUS_OK 0u
#define IRR_WC_LANE_STATUS_PARTIAL 1u
#define IRR_WC_LANE_STATUS_FULL 2u

/* Parse exactly "HH:MM" (5 chars, 0..23 / 0..59). No trimming, no tolerance. */
static inline bool wc_parse_hhmm(const char *s, int *hh, int *mm)
{
    if (s == NULL || s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9' ||
        s[2] != ':' || s[3] < '0' || s[3] > '9' || s[4] < '0' || s[4] > '9' ||
        s[5] != '\0') {
        return false;
    }
    int h = (s[0] - '0') * 10 + (s[1] - '0');
    int m = (s[3] - '0') * 10 + (s[4] - '0');
    if (h > 23 || m > 59) {
        return false;
    }
    *hh = h;
    *mm = m;
    return true;
}

/* Parse "k=v&k2=v2" for a named string parameter. Returns false when absent.
 * Values are copied verbatim (no percent-decoding; query values here are ASCII
 * tokens). */
static inline bool wc_query_str(const irr_http_request_t *req, const char *key,
                                char *out, size_t n)
{
    const char *q = req->query;
    size_t klen = strlen(key);
    while (*q != '\0') {
        if (strncmp(q, key, klen) == 0 && q[klen] == '=') {
            const char *v = q + klen + 1;
            size_t i = 0;
            while (*v != '\0' && *v != '&') {
                if (i + 1u < n) {
                    out[i] = *v;
                    i++;
                }
                v++;
            }
            out[i] = '\0';
            return true;
        }
        const char *amp = strchr(q, '&');
        if (amp == NULL) {
            break;
        }
        q = amp + 1;
    }
    return false;
}

static inline const char *wc_mode_str(uint8_t mode)
{
    switch (mode) {
    case IRR_WC_MODE_SLAVE:
        return "slave";
    case IRR_WC_MODE_TEST:
        return "test";
    case IRR_WC_MODE_AUTO:
    default:
        return "auto";
    }
}

/* Returns -1 on unknown. */
static inline int wc_mode_from_str(const char *s)
{
    if (strcmp(s, "auto") == 0) {
        return (int)IRR_WC_MODE_AUTO;
    }
    if (strcmp(s, "slave") == 0) {
        return (int)IRR_WC_MODE_SLAVE;
    }
    if (strcmp(s, "test") == 0) {
        return (int)IRR_WC_MODE_TEST;
    }
    return -1;
}

static inline const char *wc_watering_mode_str(uint8_t m)
{
    return m == IRR_WC_WATERING_PORTION ? "portion" : "maintenance";
}

/* Returns -1 on unknown. */
static inline int wc_watering_mode_from_str(const char *s)
{
    if (strcmp(s, "maintenance") == 0) {
        return (int)IRR_WC_WATERING_MAINTENANCE;
    }
    if (strcmp(s, "portion") == 0) {
        return (int)IRR_WC_WATERING_PORTION;
    }
    return -1;
}

static inline const char *wc_period_str(uint8_t p)
{
    switch (p) {
    case IRR_WC_PERIOD_DAY:
        return "day";
    case IRR_WC_PERIOD_ALLDAY:
        return "allday";
    case IRR_WC_PERIOD_NIGHT:
    default:
        return "night";
    }
}

/* Returns -1 on unknown. */
static inline int wc_period_from_str(const char *s)
{
    if (strcmp(s, "night") == 0) {
        return (int)IRR_WC_PERIOD_NIGHT;
    }
    if (strcmp(s, "day") == 0) {
        return (int)IRR_WC_PERIOD_DAY;
    }
    if (strcmp(s, "allday") == 0) {
        return (int)IRR_WC_PERIOD_ALLDAY;
    }
    return -1;
}

static inline const char *wc_lane_status_str(uint8_t s)
{
    switch (s) {
    case IRR_WC_LANE_STATUS_PARTIAL:
        return "partial";
    case IRR_WC_LANE_STATUS_FULL:
        return "full";
    case IRR_WC_LANE_STATUS_OK:
    default:
        return "ok";
    }
}

/* Map a channel token to a history channel, defaulting to ANY. */
static inline uint8_t wc_channel_from_str(const char *s)
{
    if (strcmp(s, "telemetry") == 0) {
        return IRR_HISTORY_CH_TELEMETRY;
    }
    if (strcmp(s, "event") == 0) {
        return IRR_HISTORY_CH_EVENT;
    }
    if (strcmp(s, "checkrun") == 0) {
        return IRR_HISTORY_CH_CHECKRUN;
    }
    if (strcmp(s, "watering") == 0) {
        return IRR_HISTORY_CH_WATERING;
    }
    return IRR_QUERY_CHANNEL_ANY;
}

static inline const char *wc_channel_str(uint8_t ch)
{
    switch (ch) {
    case IRR_HISTORY_CH_TELEMETRY:
        return "telemetry";
    case IRR_HISTORY_CH_EVENT:
        return "event";
    case IRR_HISTORY_CH_CHECKRUN:
        return "checkrun";
    case IRR_HISTORY_CH_WATERING:
        return "watering";
    default:
        return "unknown";
    }
}

#endif /* IRR_CONTROLLERS_WC_API_WC_API_UTIL_H */

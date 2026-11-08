/**
 * @file codec_json.c
 * @brief Implementation of the strict JSON message codec (see codec_json.h).
 *
 * @req COM-T-006
 */

#include "shared/comm/codec_json.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* ---- reader ------------------------------------------------------------ */

/** @brief Minimal JSON cursor over a caller-owned document. */
typedef struct {
    const char *s;
    size_t len;
    size_t pos;
} json_reader_t;

/**
 * @brief Skip JSON whitespace.
 * @param r  Reader.
 */
static void skip_ws(json_reader_t *r)
{
    while (r->pos < r->len && (r->s[r->pos] == ' ' || r->s[r->pos] == '\t' ||
                               r->s[r->pos] == '\n' || r->s[r->pos] == '\r')) {
        r->pos++;
    }
}

/**
 * @brief Parse a quoted JSON string without escape processing.
 * @param r          Reader.
 * @param out        Destination buffer.
 * @param out_size   Destination capacity.
 * @return           true on success.
 */
static bool parse_string(json_reader_t *r, char *out, size_t out_size)
{
    if (r->pos >= r->len || r->s[r->pos] != '"') {
        return false;
    }
    r->pos++;
    size_t n = 0;
    while (r->pos < r->len && r->s[r->pos] != '"') {
        if (n + 1 >= out_size) {
            return false; /* too long */
        }
        out[n++] = r->s[r->pos++];
    }
    if (r->pos >= r->len) {
        return false; /* unterminated */
    }
    r->pos++; /* closing quote */
    out[n] = '\0';
    return true;
}

/**
 * @brief Parse a strict JSON integer (rejects NaN, Infinity and overflow).
 * @param r    Reader.
 * @param out  Receives the value.
 * @return     true on success.
 */
static bool parse_int(json_reader_t *r, int64_t *out)
{
    bool neg = false;
    if (r->pos < r->len && r->s[r->pos] == '-') {
        neg = true;
        r->pos++;
    }
    if (r->pos >= r->len || !isdigit((unsigned char)r->s[r->pos])) {
        return false; /* rejects empty, NaN, Infinity, ... */
    }

    uint64_t mag = 0;
    while (r->pos < r->len && isdigit((unsigned char)r->s[r->pos])) {
        int d = r->s[r->pos] - '0';
        if (mag > (UINT64_MAX - (uint64_t)d) / 10U) {
            return false; /* overflow */
        }
        mag = mag * 10U + (uint64_t)d;
        r->pos++;
    }

    if (neg) {
        uint64_t limit = (uint64_t)INT64_MAX + 1U;
        if (mag > limit) {
            return false;
        }
        *out = (mag == limit) ? INT64_MIN : -(int64_t)mag;
    } else {
        if (mag > (uint64_t)INT64_MAX) {
            return false;
        }
        *out = (int64_t)mag;
    }
    return true;
}

/* ---- encode ------------------------------------------------------------ */

/** @brief Encode a supported message as a JSON document. */
irr_json_status_t irr_msg_json_encode(const irr_msg_t *msg, char *buf,
                                      size_t buf_size, size_t *out_len)
{
    int n = 0;
    switch (msg->type) {
    case IRR_MSG_PING:
        n = snprintf(buf, buf_size, "{\"type\":\"ping\",\"seq\":%u}",
                     (unsigned)msg->u.ping.seq);
        break;
    case IRR_MSG_TELEMETRY:
        n = snprintf(buf, buf_size,
                     "{\"type\":\"telemetry\",\"device_id\":%u,\"value\":%d,"
                     "\"scale\":%d,\"timestamp_us\":%lld,\"quality\":%u}",
                     (unsigned)msg->u.telemetry.device_id,
                     (int)msg->u.telemetry.value,
                     (int)msg->u.telemetry.scale,
                     (long long)msg->u.telemetry.timestamp_us,
                     (unsigned)msg->u.telemetry.quality);
        break;
    default:
        return IRR_JSON_ERR_BAD_TYPE;
    }

    if (n < 0 || (size_t)n >= buf_size) {
        return IRR_JSON_ERR_OVERFLOW;
    }
    if (out_len != NULL) {
        *out_len = (size_t)n;
    }
    return IRR_JSON_OK;
}

/* ---- decode ------------------------------------------------------------ */

/** @brief Accumulated fields while decoding one JSON object. */
typedef struct {
    bool has_type, has_seq, has_device_id, has_value, has_scale, has_timestamp, has_quality;
    uint32_t seq, device_id, quality;
    int32_t value, scale;
    int64_t timestamp_us;
    bool unknown_field;
} json_state_t;

/**
 * @brief Parse and store one object member value by key.
 * @param r          Reader.
 * @param key        Member key.
 * @param st         Accumulated decode state.
 * @param is_type    Set when the key was @c type.
 * @param type_out   Receives the type string.
 * @param type_size  Type buffer capacity.
 * @return           true on success.
 */
static bool parse_value_for_key(json_reader_t *r, const char *key, json_state_t *st,
                                bool *is_type, char *type_out, size_t type_size)
{
    skip_ws(r);
    if (strcmp(key, "type") == 0) {
        if (!parse_string(r, type_out, type_size)) {
            return false;
        }
        st->has_type = true;
        *is_type = true;
    } else {
        int64_t v = 0;
        if (!parse_int(r, &v)) {
            return false;
        }
        if (strcmp(key, "seq") == 0) {
            if (v < 0 || v > (int64_t)UINT32_MAX) return false;
            st->seq = (uint32_t)v; st->has_seq = true;
        } else if (strcmp(key, "device_id") == 0) {
            if (v < 0 || v > (int64_t)UINT32_MAX) return false;
            st->device_id = (uint32_t)v; st->has_device_id = true;
        } else if (strcmp(key, "value") == 0) {
            st->value = (int32_t)v; st->has_value = true;
        } else if (strcmp(key, "scale") == 0) {
            st->scale = (int32_t)v; st->has_scale = true;
        } else if (strcmp(key, "timestamp_us") == 0) {
            st->timestamp_us = v; st->has_timestamp = true;
        } else if (strcmp(key, "quality") == 0) {
            if (v < 0 || v > 255) return false;
            st->quality = (uint32_t)v; st->has_quality = true;
        } else {
            st->unknown_field = true; /* caller rejects */
            /* still need to consume the value */
        }
    }
    return true;
}

/** @brief Decode a strict JSON document into a message. */
irr_json_status_t irr_msg_json_decode(const char *json, size_t len, irr_msg_t *out)
{
    json_reader_t r = {json, len, 0};
    json_state_t st;
    memset(&st, 0, sizeof(st));
    char type_buf[16] = {0};

    skip_ws(&r);
    if (r.pos >= r.len || r.s[r.pos] != '{') {
        return IRR_JSON_ERR_MALFORMED;
    }
    r.pos++;

    skip_ws(&r);
    if (r.pos < r.len && r.s[r.pos] == '}') {
        r.pos++; /* empty object -> missing type */
    } else {
        for (;;) {
            skip_ws(&r);
            char key[24];
            if (!parse_string(&r, key, sizeof(key))) {
                return IRR_JSON_ERR_MALFORMED;
            }
            skip_ws(&r);
            if (r.pos >= r.len || r.s[r.pos] != ':') {
                return IRR_JSON_ERR_MALFORMED;
            }
            r.pos++;

            bool is_type = false;
            if (!parse_value_for_key(&r, key, &st, &is_type, type_buf, sizeof(type_buf))) {
                /* NaN/Infinity/overflow/empty value -> NAN or MALFORMED */
                skip_ws(&r);
                return (r.pos < r.len && r.s[r.pos] != ',' && r.s[r.pos] != '}')
                           ? IRR_JSON_ERR_NAN
                           : IRR_JSON_ERR_MALFORMED;
            }
            (void)is_type;

            skip_ws(&r);
            if (r.pos < r.len && r.s[r.pos] == ',') {
                r.pos++;
                continue;
            }
            if (r.pos < r.len && r.s[r.pos] == '}') {
                r.pos++;
                break;
            }
            return IRR_JSON_ERR_MALFORMED;
        }
    }

    /* trailing content after the object */
    skip_ws(&r);
    if (r.pos != r.len) {
        return IRR_JSON_ERR_TRAILING;
    }

    if (st.unknown_field) {
        return IRR_JSON_ERR_UNKNOWN_FIELD;
    }
    if (!st.has_type) {
        return IRR_JSON_ERR_MISSING_FIELD;
    }

    if (strcmp(type_buf, "ping") == 0) {
        if (!st.has_seq) {
            return IRR_JSON_ERR_MISSING_FIELD;
        }
        if (st.has_device_id || st.has_value || st.has_scale || st.has_timestamp || st.has_quality) {
            return IRR_JSON_ERR_UNKNOWN_FIELD;
        }
        memset(out, 0, sizeof(*out));
        out->type = IRR_MSG_PING;
        out->u.ping.seq = st.seq;
        return IRR_JSON_OK;
    }

    if (strcmp(type_buf, "telemetry") == 0) {
        if (!st.has_device_id || !st.has_value || !st.has_scale ||
            !st.has_timestamp || !st.has_quality) {
            return IRR_JSON_ERR_MISSING_FIELD;
        }
        if (st.has_seq) {
            return IRR_JSON_ERR_UNKNOWN_FIELD;
        }
        memset(out, 0, sizeof(*out));
        out->type = IRR_MSG_TELEMETRY;
        out->u.telemetry.device_id = st.device_id;
        out->u.telemetry.value = st.value;
        out->u.telemetry.scale = st.scale;
        out->u.telemetry.timestamp_us = st.timestamp_us;
        out->u.telemetry.quality = (uint8_t)st.quality;
        return IRR_JSON_OK;
    }

    return IRR_JSON_ERR_BAD_TYPE;
}

/**
 * @file json.c
 * @brief Implementation of the bounded JSON writer and strict reader (see
 *        json.h).
 *
 * @req COM-T-012
 */

#include "shared/comm/json.h"

#include <string.h>

/* ---- writer ----------------------------------------------------------- */

/** @brief Initialise a JSON writer over a caller-owned buffer. */
void irr_json_writer_init(irr_json_writer_t *w, char *buf, size_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->overflow = false;
}

/**
 * @brief Append one byte, flagging overflow when the buffer is full.
 * @param w  Writer.
 * @param c  Byte.
 */
static void w_put(irr_json_writer_t *w, char c)
{
    if (w->len + 1u < w->cap) {
        w->buf[w->len] = c;
        w->len++;
    } else {
        w->overflow = true;
    }
}

/**
 * @brief Append a NUL-terminated string.
 * @param w  Writer.
 * @param s  String.
 */
static void w_puts(irr_json_writer_t *w, const char *s)
{
    for (; *s != '\0'; s++) {
        w_put(w, *s);
    }
}

/** @brief Append raw (already valid) JSON text. */
void irr_json_w_raw(irr_json_writer_t *w, const char *s)
{
    w_puts(w, s);
}

/**
 * @brief Append a four-digit lowercase hexadecimal escape.
 * @param w  Writer.
 * @param v  Value.
 */
static void w_hex4(irr_json_writer_t *w, unsigned v)
{
    const char *d = "0123456789abcdef";
    w_put(w, d[(v >> 12) & 0xF]);
    w_put(w, d[(v >> 8) & 0xF]);
    w_put(w, d[(v >> 4) & 0xF]);
    w_put(w, d[v & 0xF]);
}

/** @brief Append a quoted, escaped JSON string. */
void irr_json_w_string(irr_json_writer_t *w, const char *s)
{
    w_put(w, '"');
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"':
            w_puts(w, "\\\"");
            break;
        case '\\':
            w_puts(w, "\\\\");
            break;
        case '\n':
            w_puts(w, "\\n");
            break;
        case '\r':
            w_puts(w, "\\r");
            break;
        case '\t':
            w_puts(w, "\\t");
            break;
        default:
            if (c < 0x20u) {
                w_put(w, '\\');
                w_put(w, 'u');
                w_hex4(w, c);
            } else {
                w_put(w, (char)c);
            }
            break;
        }
    }
    w_put(w, '"');
}

/** @brief Append a signed 64-bit integer. */
void irr_json_w_int(irr_json_writer_t *w, int64_t v)
{
    char tmp[24];
    int i = 0;
    bool neg = v < 0;
    uint64_t uv = neg ? (uint64_t)(-(v + 1)) + 1u : (uint64_t)v;
    do {
        tmp[i++] = (char)('0' + (int)(uv % 10u));
        uv /= 10u;
    } while (uv != 0u);
    if (neg) {
        tmp[i++] = '-';
    }
    while (i > 0) {
        w_put(w, tmp[--i]);
    }
}

/** @brief Append an unsigned 64-bit integer. */
void irr_json_w_uint(irr_json_writer_t *w, uint64_t v)
{
    char tmp[24];
    int i = 0;
    do {
        tmp[i++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v != 0u);
    while (i > 0) {
        w_put(w, tmp[--i]);
    }
}

/** @brief Append a boolean. */
void irr_json_w_bool(irr_json_writer_t *w, bool v)
{
    w_puts(w, v ? "true" : "false");
}

/** @brief Append a JSON null. */
void irr_json_w_null(irr_json_writer_t *w)
{
    w_puts(w, "null");
}

/** @brief Append an object opening brace. */
void irr_json_w_obj_begin(irr_json_writer_t *w)
{
    w_put(w, '{');
}

/** @brief Append an object closing brace. */
void irr_json_w_obj_end(irr_json_writer_t *w)
{
    w_put(w, '}');
}

/** @brief Append an array opening bracket. */
void irr_json_w_array_begin(irr_json_writer_t *w)
{
    w_put(w, '[');
}

/** @brief Append an array closing bracket. */
void irr_json_w_array_end(irr_json_writer_t *w)
{
    w_put(w, ']');
}

/** @brief Append a member/item separator comma. */
void irr_json_w_comma(irr_json_writer_t *w)
{
    w_put(w, ',');
}

/** @brief Append a quoted object key and the following colon. */
void irr_json_w_key(irr_json_writer_t *w, const char *key)
{
    irr_json_w_string(w, key);
    w_put(w, ':');
}

/* ---- parser ----------------------------------------------------------- */

/** @brief Initialise a strict JSON reader over a caller-owned buffer. */
void irr_json_reader_init(irr_json_reader_t *r, const char *buf, size_t len)
{
    r->p = buf;
    r->end = buf + len;
    r->err = IRR_JSON_R_OK;
    r->first_member = true;
    r->first_item = true;
}

/**
 * @brief Record a reader error and return false.
 * @param r  Reader.
 * @param e  Error to record.
 * @return   false.
 */
static bool r_fail(irr_json_reader_t *r, irr_json_r_status_t e)
{
    r->err = e;
    return false;
}

/**
 * @brief Skip JSON whitespace.
 * @param r  Reader.
 */
static void skip_ws(irr_json_reader_t *r)
{
    while (r->p < r->end && (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' ||
                             *r->p == '\r')) {
        r->p++;
    }
}

/**
 * @brief Consume the next non-whitespace character, requiring an exact match.
 * @param r  Reader.
 * @param c  Expected character.
 * @return   true on match.
 */
static bool expect_char(irr_json_reader_t *r, char c)
{
    skip_ws(r);
    if (r->p >= r->end || *r->p != c) {
        return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
    }
    r->p++;
    return true;
}

/**
 * @brief Decode one hexadecimal digit (0xFFFF when invalid).
 * @param c  Character.
 * @return   Digit value.
 */
static unsigned hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return (unsigned)(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return (unsigned)(c - 'a' + 10);
    }
    if (c >= 'A' && c <= 'F') {
        return (unsigned)(c - 'A' + 10);
    }
    return 0xFFFFu;
}

/** @brief Consume the root object's opening brace. */
bool irr_json_begin_object(irr_json_reader_t *r)
{
    r->first_member = true;
    return expect_char(r, '{');
}

/** @brief Consume an array's opening bracket. */
bool irr_json_begin_array(irr_json_reader_t *r)
{
    r->first_item = true;
    return expect_char(r, '[');
}

/** @brief Advance to the next array element (skipping commas). */
bool irr_json_array_next(irr_json_reader_t *r)
{
    skip_ws(r);
    if (r->p >= r->end) {
        return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
    }
    if (*r->p == ']') {
        return false; /* end (closing bracket left for end_array) */
    }
    if (!r->first_item) {
        if (*r->p != ',') {
            return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        }
        r->p++;
        skip_ws(r);
        if (r->p >= r->end || *r->p == ']') {
            return r_fail(r, IRR_JSON_R_ERR_MALFORMED); /* trailing comma */
        }
    }
    r->first_item = false;
    return true;
}

/** @brief Verify the array's closing bracket. */
bool irr_json_end_array(irr_json_reader_t *r)
{
    if (r->err != IRR_JSON_R_OK || !expect_char(r, ']')) return false;
    r->first_member = false;
    r->first_item = false;
    return true;
}

/**
 * @brief Parse a JSON string literal with escape processing.
 * @param r         Reader.
 * @param out       Receives the decoded string.
 * @param out_size  Destination capacity.
 * @return          true on success.
 */
static bool parse_string_lit(irr_json_reader_t *r, char *out, size_t out_size)
{
    skip_ws(r);
    if (r->p >= r->end || *r->p != '"') {
        return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
    }
    r->p++;
    size_t n = 0;
    while (r->p < r->end) {
        char c = *r->p;
        if (c == '"') {
            r->p++;
            if (n < out_size) {
                out[n] = '\0';
            } else if (out_size != 0u) {
                return r_fail(r, IRR_JSON_R_ERR_OVERFLOW);
            }
            return true;
        }
        if (c == '\\') {
            r->p++;
            if (r->p >= r->end) {
                return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
            }
            char e = *r->p++;
            switch (e) {
            case '"':
            case '\\':
            case '/':
                c = e;
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'u': {
                if (r->end - r->p < 4) {
                    return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
                }
                unsigned v = (hex_val(r->p[0]) << 12) | (hex_val(r->p[1]) << 8) |
                             (hex_val(r->p[2]) << 4) | hex_val(r->p[3]);
                if (v > 0xFFFFu) {
                    return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
                }
                r->p += 4;
                if (v >= 0xD800u && v <= 0xDBFFu && r->end - r->p >= 6 &&
                    r->p[0] == '\\' && r->p[1] == 'u') {
                    unsigned lo = (hex_val(r->p[2]) << 12) | (hex_val(r->p[3]) << 8) |
                                  (hex_val(r->p[4]) << 4) | hex_val(r->p[5]);
                    if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                        v = 0x10000u + ((v - 0xD800u) << 10) + (lo - 0xDC00u);
                        r->p += 6;
                    }
                }
                char ub[4];
                int un = 0;
                if (v < 0x80u) {
                    ub[un++] = (char)v;
                } else if (v < 0x800u) {
                    ub[un++] = (char)(0xC0u | (v >> 6));
                    ub[un++] = (char)(0x80u | (v & 0x3Fu));
                } else if (v < 0x10000u) {
                    ub[un++] = (char)(0xE0u | (v >> 12));
                    ub[un++] = (char)(0x80u | ((v >> 6) & 0x3Fu));
                    ub[un++] = (char)(0x80u | (v & 0x3Fu));
                } else {
                    ub[un++] = (char)(0xF0u | (v >> 18));
                    ub[un++] = (char)(0x80u | ((v >> 12) & 0x3Fu));
                    ub[un++] = (char)(0x80u | ((v >> 6) & 0x3Fu));
                    ub[un++] = (char)(0x80u | (v & 0x3Fu));
                }
                for (int i = 0; i < un; i++) {
                    if (n < out_size - 1u) {
                        out[n++] = ub[i];
                    } else {
                        return r_fail(r, IRR_JSON_R_ERR_OVERFLOW);
                    }
                }
                continue; /* r->p already advanced past the escape */
            }
            default:
                return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
            }
        } else {
            r->p++; /* plain character */
        }
        if (n < out_size - 1u) {
            out[n++] = c;
        } else {
            return r_fail(r, IRR_JSON_R_ERR_OVERFLOW);
        }
    }
    return r_fail(r, IRR_JSON_R_ERR_MALFORMED); /* unterminated */
}

/** @brief Read the next member key without quotes. */
bool irr_json_next_key(irr_json_reader_t *r, char *key, size_t key_size)
{
    skip_ws(r);
    if (r->p >= r->end) {
        return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
    }
    if (*r->p == '}') {
        return false; /* end of object (the closing brace is left for end_object) */
    }
    if (!r->first_member) {
        if (*r->p != ',') {
            return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        }
        r->p++;
        skip_ws(r);
        if (r->p >= r->end || *r->p == '}') {
            return r_fail(r, IRR_JSON_R_ERR_MALFORMED); /* trailing comma */
        }
    }
    r->first_member = false;
    if (!parse_string_lit(r, key, key_size)) {
        return false;
    }
    return expect_char(r, ':');
}

/** @brief Read a string value at the current position. */
bool irr_json_read_string(irr_json_reader_t *r, char *out, size_t out_size)
{
    return parse_string_lit(r, out, out_size);
}

/** @brief Read an integer value at the current position. */
bool irr_json_read_int(irr_json_reader_t *r, int64_t *out)
{
    skip_ws(r);
    if (r->p >= r->end) {
        return r_fail(r, IRR_JSON_R_ERR_MALFORMED);
    }
    bool neg = false;
    if (*r->p == '-') {
        neg = true;
        r->p++;
    }
    if (r->p >= r->end || *r->p < '0' || *r->p > '9') {
        return r_fail(r, IRR_JSON_R_ERR_BAD_TYPE);
    }
    uint64_t limit = (uint64_t)INT64_MAX + (neg ? 1u : 0u);
    uint64_t v = 0;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') {
        unsigned d = (unsigned)(*r->p - '0');
        if (v > (UINT64_MAX - (uint64_t)d) / 10u) {
            return r_fail(r, IRR_JSON_R_ERR_OVERFLOW);
        }
        v = v * 10u + (uint64_t)d;
        if (v > limit) {
            return r_fail(r, IRR_JSON_R_ERR_OVERFLOW);
        }
        r->p++;
    }
    *out = neg ? -(int64_t)(v - 1u) - 1 : (int64_t)v;
    return true;
}

/** @brief Read a boolean value at the current position. */
bool irr_json_read_bool(irr_json_reader_t *r, bool *out)
{
    skip_ws(r);
    if (r->end - r->p >= 4 && strncmp(r->p, "true", 4) == 0) {
        r->p += 4;
        *out = true;
        return true;
    }
    if (r->end - r->p >= 5 && strncmp(r->p, "false", 5) == 0) {
        r->p += 5;
        *out = false;
        return true;
    }
    return r_fail(r, IRR_JSON_R_ERR_BAD_TYPE);
}

/** @brief Read and consume a null value at the current position. */
bool irr_json_read_null(irr_json_reader_t *r)
{
    skip_ws(r);
    if (r->end - r->p >= 4 && strncmp(r->p, "null", 4) == 0) {
        r->p += 4;
        return true;
    }
    return r_fail(r, IRR_JSON_R_ERR_BAD_TYPE);
}

/** @brief Skip the current value without interpreting it. */
void irr_json_skip_value(irr_json_reader_t *r)
{
    skip_ws(r);
    if (r->p >= r->end) {
        r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        return;
    }
    char c = *r->p;
    if (c == '"') {
        /* Skip the raw string bytes (with escapes) without decoding. */
        r->p++;
        while (r->p < r->end) {
            if (*r->p == '\\') {
                r->p += 2;
            } else if (*r->p == '"') {
                r->p++;
                return;
            } else {
                r->p++;
            }
        }
        r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        return;
    }
    if (c == '{') {
        r->p++;
        int depth = 1;
        while (r->p < r->end && depth > 0) {
            if (*r->p == '"') {
                r->p++;
                while (r->p < r->end && *r->p != '"') {
                    if (*r->p == '\\') {
                        r->p++;
                    }
                    r->p++;
                }
                if (r->p < r->end) {
                    r->p++;
                }
            } else if (*r->p == '{') {
                depth++;
                r->p++;
            } else if (*r->p == '}') {
                depth--;
                r->p++;
            } else {
                r->p++;
            }
        }
        if (depth != 0) {
            r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        }
        return;
    }
    if (c == '[') {
        r->p++;
        int depth = 1;
        while (r->p < r->end && depth > 0) {
            if (*r->p == '"') {
                r->p++;
                while (r->p < r->end && *r->p != '"') {
                    if (*r->p == '\\') {
                        r->p++;
                    }
                    r->p++;
                }
                if (r->p < r->end) {
                    r->p++;
                }
            } else if (*r->p == '[') {
                depth++;
                r->p++;
            } else if (*r->p == ']') {
                depth--;
                r->p++;
            } else {
                r->p++;
            }
        }
        if (depth != 0) {
            r_fail(r, IRR_JSON_R_ERR_MALFORMED);
        }
        return;
    }
    if (c == 't' || c == 'f') {
        bool ignored;
        (void)irr_json_read_bool(r, &ignored);
        return;
    }
    if (c == 'n') {
        (void)irr_json_read_null(r);
        return;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        int64_t ignored;
        (void)irr_json_read_int(r, &ignored);
        return;
    }
    r_fail(r, IRR_JSON_R_ERR_BAD_TYPE);
}

/** @brief Consume an object's closing brace (no end-of-input check). */
bool irr_json_end_object_value(irr_json_reader_t *r)
{
    if (r->err != IRR_JSON_R_OK || !expect_char(r, '}')) return false;
    /* A completed container is one value in its parent, even when empty. */
    r->first_member = false;
    r->first_item = false;
    return true;
}

/** @brief Verify the object close and that only whitespace remains. */
bool irr_json_end_object(irr_json_reader_t *r)
{
    if (!irr_json_end_object_value(r)) {
        return false;
    }
    skip_ws(r);
    if (r->p != r->end) {
        return r_fail(r, IRR_JSON_R_ERR_TRAILING);
    }
    return true;
}

/** @brief Report the reader's first error. */
irr_json_r_status_t irr_json_reader_status(const irr_json_reader_t *r)
{
    return r->err;
}

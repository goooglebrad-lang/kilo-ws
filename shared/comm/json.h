#ifndef IRR_SHARED_COMM_JSON_H
#define IRR_SHARED_COMM_JSON_H

/*
 * Bounded JSON writer and strict parser (S17).
 *
 * The writer appends to a caller-owned fixed buffer and flags overflow instead
 * of reallocating. The parser is a strict recursive-descent reader over a
 * caller-owned buffer: it rejects malformed documents, trailing content,
 * unterminated structures and non-finite numbers, and never allocates.
 *
 * The reader supports the bounded request/response schemas used by the WC API;
 * it is not a general JSON DOM.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- writer ----------------------------------------------------------- */

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} irr_json_writer_t;

void irr_json_writer_init(irr_json_writer_t *w, char *buf, size_t cap);

void irr_json_w_raw(irr_json_writer_t *w, const char *s);
void irr_json_w_string(irr_json_writer_t *w, const char *s);
void irr_json_w_int(irr_json_writer_t *w, int64_t v);
void irr_json_w_uint(irr_json_writer_t *w, uint64_t v);
void irr_json_w_bool(irr_json_writer_t *w, bool v);
void irr_json_w_null(irr_json_writer_t *w);

void irr_json_w_obj_begin(irr_json_writer_t *w);
void irr_json_w_obj_end(irr_json_writer_t *w);
void irr_json_w_array_begin(irr_json_writer_t *w);
void irr_json_w_array_end(irr_json_writer_t *w);
void irr_json_w_comma(irr_json_writer_t *w);
void irr_json_w_key(irr_json_writer_t *w, const char *key);

/* ---- parser (strict reader) ------------------------------------------ */

typedef enum {
    IRR_JSON_R_OK = 0,
    IRR_JSON_R_ERR_MALFORMED = 1,
    IRR_JSON_R_ERR_OVERFLOW = 2,
    IRR_JSON_R_ERR_TRAILING = 3,
    IRR_JSON_R_ERR_BAD_TYPE = 4
} irr_json_r_status_t;

typedef struct {
    const char *p;
    const char *end;
    irr_json_r_status_t err;
    bool first_member;
    bool first_item;
} irr_json_reader_t;

void irr_json_reader_init(irr_json_reader_t *r, const char *buf, size_t len);

/* Consume the root object's opening '{'; fails unless the root is an object. */
bool irr_json_begin_object(irr_json_reader_t *r);

/* Consume an array's opening '['; fails unless an array is present. */
bool irr_json_begin_array(irr_json_reader_t *r);

/* Advance to the next array element (skipping commas). Returns false at the
 * closing ']' (left for irr_json_end_array). */
bool irr_json_array_next(irr_json_reader_t *r);

/* Verify the array's closing ']'. */
bool irr_json_end_array(irr_json_reader_t *r);

/* Read the next member key into key/key_size (without quotes). Returns false
 * at the object end; the caller may then call irr_json_end_object. */
bool irr_json_next_key(irr_json_reader_t *r, char *key, size_t key_size);

/* Read a scalar value (string/int/bool/null) at the current position. */
bool irr_json_read_string(irr_json_reader_t *r, char *out, size_t out_size);
bool irr_json_read_int(irr_json_reader_t *r, int64_t *out);
bool irr_json_read_bool(irr_json_reader_t *r, bool *out);
bool irr_json_read_null(irr_json_reader_t *r);

/* Skip the current value (object/array/scalar) without interpreting it. */
void irr_json_skip_value(irr_json_reader_t *r);

/* Consume an object's closing '}' (no end-of-input check). Use this for nested
 * objects; irr_json_end_object is the whole-document variant that also requires
 * only whitespace to remain. */
bool irr_json_end_object_value(irr_json_reader_t *r);

/* Verify the object close and that only whitespace remains. */
bool irr_json_end_object(irr_json_reader_t *r);

irr_json_r_status_t irr_json_reader_status(const irr_json_reader_t *r);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_JSON_H */

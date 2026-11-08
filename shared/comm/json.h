#ifndef IRR_SHARED_COMM_JSON_H
#define IRR_SHARED_COMM_JSON_H

/**
 * @file json.h
 * @brief Bounded JSON writer and strict parser (S17).
 *
 * @req COM-T-012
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

/** @brief Bounded JSON writer state. */
typedef struct {
    char *buf;       /**< Destination buffer. */
    size_t cap;      /**< Destination capacity. */
    size_t len;      /**< Bytes written. */
    bool overflow;   /**< A write was rejected for lack of space. */
} irr_json_writer_t;

/**
 * @brief Initialise a JSON writer over a caller-owned buffer.
 * @param w    Writer.
 * @param buf  Destination buffer.
 * @param cap  Destination capacity.
 */
void irr_json_writer_init(irr_json_writer_t *w, char *buf, size_t cap);

/**
 * @brief Append raw (already valid) JSON text.
 * @param w  Writer.
 * @param s  Text.
 */
void irr_json_w_raw(irr_json_writer_t *w, const char *s);

/**
 * @brief Append a quoted, escaped JSON string.
 * @param w  Writer.
 * @param s  String value.
 */
void irr_json_w_string(irr_json_writer_t *w, const char *s);

/**
 * @brief Append a signed integer.
 * @param w  Writer.
 * @param v  Value.
 */
void irr_json_w_int(irr_json_writer_t *w, int64_t v);

/**
 * @brief Append an unsigned integer.
 * @param w  Writer.
 * @param v  Value.
 */
void irr_json_w_uint(irr_json_writer_t *w, uint64_t v);

/**
 * @brief Append a boolean.
 * @param w  Writer.
 * @param v  Value.
 */
void irr_json_w_bool(irr_json_writer_t *w, bool v);

/**
 * @brief Append a JSON null.
 * @param w  Writer.
 */
void irr_json_w_null(irr_json_writer_t *w);

/**
 * @brief Append an object opening brace.
 * @param w  Writer.
 */
void irr_json_w_obj_begin(irr_json_writer_t *w);

/**
 * @brief Append an object closing brace.
 * @param w  Writer.
 */
void irr_json_w_obj_end(irr_json_writer_t *w);

/**
 * @brief Append an array opening bracket.
 * @param w  Writer.
 */
void irr_json_w_array_begin(irr_json_writer_t *w);

/**
 * @brief Append an array closing bracket.
 * @param w  Writer.
 */
void irr_json_w_array_end(irr_json_writer_t *w);

/**
 * @brief Append a member/item separator comma.
 * @param w  Writer.
 */
void irr_json_w_comma(irr_json_writer_t *w);

/**
 * @brief Append a quoted object key and the following colon.
 * @param w    Writer.
 * @param key  Key text.
 */
void irr_json_w_key(irr_json_writer_t *w, const char *key);

/* ---- parser (strict reader) ------------------------------------------ */

/** @brief Strict JSON reader result codes. */
typedef enum {
    IRR_JSON_R_OK = 0,              /**< Success. */
    IRR_JSON_R_ERR_MALFORMED = 1,   /**< Malformed document. */
    IRR_JSON_R_ERR_OVERFLOW = 2,    /**< Destination buffer too small. */
    IRR_JSON_R_ERR_TRAILING = 3,    /**< Trailing content after the document. */
    IRR_JSON_R_ERR_BAD_TYPE = 4     /**< Value has an unexpected JSON type. */
} irr_json_r_status_t;

/** @brief Strict JSON reader state. */
typedef struct {
    const char *p;              /**< Current read position. */
    const char *end;            /**< One past the last input byte. */
    irr_json_r_status_t err;    /**< First error encountered. */
    bool first_member;          /**< Object member separator state. */
    bool first_item;            /**< Array item separator state. */
} irr_json_reader_t;

/**
 * @brief Initialise a strict reader over a caller-owned buffer.
 * @param r    Reader.
 * @param buf  Document bytes (need not be NUL-terminated).
 * @param len  Document length.
 */
void irr_json_reader_init(irr_json_reader_t *r, const char *buf, size_t len);

/**
 * @brief Consume the root object's opening brace.
 * @param r  Reader.
 * @return   false unless the root is an object.
 */
bool irr_json_begin_object(irr_json_reader_t *r);

/**
 * @brief Consume an array's opening bracket.
 * @param r  Reader.
 * @return   false unless an array is present.
 */
bool irr_json_begin_array(irr_json_reader_t *r);

/**
 * @brief Advance to the next array element (skipping commas).
 * @param r  Reader.
 * @return   false at the closing bracket (left for irr_json_end_array).
 */
bool irr_json_array_next(irr_json_reader_t *r);

/**
 * @brief Verify the array's closing bracket.
 * @param r  Reader.
 * @return   true on success.
 */
bool irr_json_end_array(irr_json_reader_t *r);

/**
 * @brief Read the next member key without quotes.
 * @param r         Reader.
 * @param key       Receives the key.
 * @param key_size  Key buffer capacity.
 * @return          false at the object end.
 */
bool irr_json_next_key(irr_json_reader_t *r, char *key, size_t key_size);

/**
 * @brief Read a string value at the current position.
 * @param r         Reader.
 * @param out       Receives the unescaped string.
 * @param out_size  Destination capacity.
 * @return          true on success.
 */
bool irr_json_read_string(irr_json_reader_t *r, char *out, size_t out_size);

/**
 * @brief Read an integer value at the current position.
 * @param r    Reader.
 * @param out  Receives the value.
 * @return     true on success.
 */
bool irr_json_read_int(irr_json_reader_t *r, int64_t *out);

/**
 * @brief Read a boolean value at the current position.
 * @param r    Reader.
 * @param out  Receives the value.
 * @return     true on success.
 */
bool irr_json_read_bool(irr_json_reader_t *r, bool *out);

/**
 * @brief Read and consume a null value at the current position.
 * @param r  Reader.
 * @return   true when a null was consumed.
 */
bool irr_json_read_null(irr_json_reader_t *r);

/**
 * @brief Skip the current value (object/array/scalar) without interpreting it.
 * @param r  Reader.
 */
void irr_json_skip_value(irr_json_reader_t *r);

/**
 * @brief Consume an object's closing brace (no end-of-input check).
 *
 * Use this for nested objects; irr_json_end_object is the whole-document
 * variant that also requires only whitespace to remain.
 *
 * @param r  Reader.
 * @return   true on success.
 */
bool irr_json_end_object_value(irr_json_reader_t *r);

/**
 * @brief Verify the object close and that only whitespace remains.
 * @param r  Reader.
 * @return   true on success.
 */
bool irr_json_end_object(irr_json_reader_t *r);

/**
 * @brief Report the reader's first error.
 * @param r  Reader.
 * @return   Status code.
 */
irr_json_r_status_t irr_json_reader_status(const irr_json_reader_t *r);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_JSON_H */

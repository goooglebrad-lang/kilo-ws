// Requirements: COM-T-006
#include "unity.h"

#include <string.h>

#include "shared/comm/json.h"

void setUp(void) {}
void tearDown(void) {}

static void test_writer_object(void)
{
    char buf[128];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));

    irr_json_w_obj_begin(&w);
    irr_json_w_key(&w, "ok");
    irr_json_w_bool(&w, true);
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "name");
    irr_json_w_string(&w, "a\"b\nc");
    irr_json_w_comma(&w);
    irr_json_w_key(&w, "n");
    irr_json_w_int(&w, -42);
    irr_json_w_obj_end(&w);

    TEST_ASSERT_FALSE(w.overflow);
    const char *expected = "{\"ok\":true,\"name\":\"a\\\"b\\nc\",\"n\":-42}";
    TEST_ASSERT_EQUAL_size_t(strlen(expected), w.len);
    TEST_ASSERT_EQUAL_MEMORY(expected, buf, w.len);
}

static void test_writer_overflow(void)
{
    char buf[8];
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, sizeof(buf));
    irr_json_w_string(&w, "a very long string");
    TEST_ASSERT_TRUE(w.overflow);
}

static void test_parse_object(void)
{
    const char *doc = "{\"name\":\"pump\",\"count\":3,\"ok\":true,\"none\":null}";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));

    TEST_ASSERT_TRUE(irr_json_begin_object(&r));

    char key[16];
    char name[16];
    int64_t count = 0;
    bool ok = false;
    bool saw_none = false;
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "name") == 0) {
            TEST_ASSERT_TRUE(irr_json_read_string(&r, name, sizeof(name)));
        } else if (strcmp(key, "count") == 0) {
            TEST_ASSERT_TRUE(irr_json_read_int(&r, &count));
        } else if (strcmp(key, "ok") == 0) {
            TEST_ASSERT_TRUE(irr_json_read_bool(&r, &ok));
        } else if (strcmp(key, "none") == 0) {
            saw_none = irr_json_read_null(&r);
        } else {
            irr_json_skip_value(&r);
        }
    }
    TEST_ASSERT_TRUE(irr_json_end_object(&r));
    TEST_ASSERT_EQUAL_INT(IRR_JSON_R_OK, irr_json_reader_status(&r));
    TEST_ASSERT_EQUAL_STRING("pump", name);
    TEST_ASSERT_EQUAL_INT64(3, count);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_TRUE(saw_none);
}

static void test_parse_unicode_escape(void)
{
    const char *doc = "{\"c\":\"\\u00e9\\u4e2d\"}";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));
    char key[8], val[16];
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_TRUE(irr_json_read_string(&r, val, sizeof(val)));
    TEST_ASSERT_TRUE(irr_json_end_object(&r));
    /* \u00e9 -> UTF-8 C3 A9, \u4e2d -> E4 B8 AD */
    TEST_ASSERT_EQUAL_UINT8(0xC3, (uint8_t)val[0]);
    TEST_ASSERT_EQUAL_UINT8(0xA9, (uint8_t)val[1]);
    TEST_ASSERT_EQUAL_UINT8(0xE4, (uint8_t)val[2]);
    TEST_ASSERT_EQUAL_UINT8(0xB8, (uint8_t)val[3]);
    TEST_ASSERT_EQUAL_UINT8(0xAD, (uint8_t)val[4]);
}

static void test_parse_trailing_rejected(void)
{
    const char *doc = "{\"a\":1} extra";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));
    char key[8];
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    int64_t v;
    TEST_ASSERT_TRUE(irr_json_read_int(&r, &v));
    TEST_ASSERT_FALSE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_FALSE(irr_json_end_object(&r));
    TEST_ASSERT_EQUAL_INT(IRR_JSON_R_ERR_TRAILING, irr_json_reader_status(&r));
}

static void test_parse_malformed_rejected(void)
{
    const char *doc = "{\"a\": 1"; /* missing close */
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));
    char key[8];
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    int64_t v;
    TEST_ASSERT_TRUE(irr_json_read_int(&r, &v));
    TEST_ASSERT_FALSE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_EQUAL_INT(IRR_JSON_R_ERR_MALFORMED, irr_json_reader_status(&r));
}

static void test_parse_skip_nested(void)
{
    const char *doc = "{\"meta\":{\"a\":[1,2,3],\"b\":\"x\"},\"v\":7}";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));
    char key[16];
    int64_t v = 0;
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "meta") == 0) {
            irr_json_skip_value(&r);
        } else if (strcmp(key, "v") == 0) {
            TEST_ASSERT_TRUE(irr_json_read_int(&r, &v));
        }
    }
    TEST_ASSERT_TRUE(irr_json_end_object(&r));
    TEST_ASSERT_EQUAL_INT64(7, v);
}

static void test_parse_nested_object(void)
{
    const char *doc = "{\"outer\":{\"a\":1,\"b\":true},\"v\":7}";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));

    char key[16];
    int64_t a = 0, v = 0;
    bool b = false;
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "outer") == 0) {
            TEST_ASSERT_TRUE(irr_json_begin_object(&r));
            char ikey[8];
            while (irr_json_next_key(&r, ikey, sizeof(ikey))) {
                if (strcmp(ikey, "a") == 0) {
                    TEST_ASSERT_TRUE(irr_json_read_int(&r, &a));
                } else if (strcmp(ikey, "b") == 0) {
                    TEST_ASSERT_TRUE(irr_json_read_bool(&r, &b));
                }
            }
            TEST_ASSERT_TRUE(irr_json_end_object_value(&r));
        } else if (strcmp(key, "v") == 0) {
            TEST_ASSERT_TRUE(irr_json_read_int(&r, &v));
        }
    }
    TEST_ASSERT_TRUE(irr_json_end_object(&r));
    TEST_ASSERT_EQUAL_INT64(1, a);
    TEST_ASSERT_TRUE(b);
    TEST_ASSERT_EQUAL_INT64(7, v);
}

static void test_object_close_does_not_hide_a_prior_parse_error(void)
{
    const char *docs[] = {"{\"v\":1,}", "{\"v\":1,,}"};
    for (size_t i = 0; i < sizeof(docs) / sizeof(docs[0]); ++i) {
        irr_json_reader_t r;
        irr_json_reader_init(&r, docs[i], strlen(docs[i]));
        TEST_ASSERT_TRUE(irr_json_begin_object(&r));
        char key[8];
        while (irr_json_next_key(&r, key, sizeof(key))) {
            int64_t value;
            TEST_ASSERT_TRUE(irr_json_read_int(&r, &value));
        }
        TEST_ASSERT_FALSE(irr_json_end_object_value(&r));
        TEST_ASSERT_FALSE(irr_json_end_object(&r));
    }
}

static void test_empty_nested_containers_restore_parent_separator_state(void)
{
    const char *doc = "{\"a\":[{},{}],\"b\":[[],[]],\"v\":7}";
    irr_json_reader_t r;
    irr_json_reader_init(&r, doc, strlen(doc));
    TEST_ASSERT_TRUE(irr_json_begin_object(&r));
    char key[8];
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_TRUE(irr_json_begin_array(&r));
    for (unsigned i = 0; i < 2; ++i) {
        TEST_ASSERT_TRUE(irr_json_array_next(&r));
        TEST_ASSERT_TRUE(irr_json_begin_object(&r));
        TEST_ASSERT_FALSE(irr_json_next_key(&r, key, sizeof(key)));
        TEST_ASSERT_TRUE(irr_json_end_object_value(&r));
    }
    TEST_ASSERT_FALSE(irr_json_array_next(&r));
    TEST_ASSERT_TRUE(irr_json_end_array(&r));
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_TRUE(irr_json_begin_array(&r));
    for (unsigned i = 0; i < 2; ++i) {
        TEST_ASSERT_TRUE(irr_json_array_next(&r));
        TEST_ASSERT_TRUE(irr_json_begin_array(&r));
        TEST_ASSERT_FALSE(irr_json_array_next(&r));
        TEST_ASSERT_TRUE(irr_json_end_array(&r));
    }
    TEST_ASSERT_FALSE(irr_json_array_next(&r));
    TEST_ASSERT_TRUE(irr_json_end_array(&r));
    TEST_ASSERT_TRUE(irr_json_next_key(&r, key, sizeof(key)));
    int64_t value;
    TEST_ASSERT_TRUE(irr_json_read_int(&r, &value));
    TEST_ASSERT_FALSE(irr_json_next_key(&r, key, sizeof(key)));
    TEST_ASSERT_TRUE(irr_json_end_object(&r));
    TEST_ASSERT_EQUAL_INT64(7, value);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_writer_object);
    RUN_TEST(test_writer_overflow);
    RUN_TEST(test_parse_object);
    RUN_TEST(test_parse_unicode_escape);
    RUN_TEST(test_parse_trailing_rejected);
    RUN_TEST(test_parse_malformed_rejected);
    RUN_TEST(test_parse_skip_nested);
    RUN_TEST(test_parse_nested_object);
    RUN_TEST(test_object_close_does_not_hide_a_prior_parse_error);
    RUN_TEST(test_empty_nested_containers_restore_parent_separator_state);
    return UNITY_END();
}

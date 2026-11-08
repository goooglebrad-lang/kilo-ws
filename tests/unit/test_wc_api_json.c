// Requirements: COM-T-012, WC-T-011
#include "unity.h"

#include <string.h>

#include "controllers/wc/api/wc_api_util.h"

void setUp(void) {}
void tearDown(void) {}

static void test_parse_hhmm_valid(void)
{
    int hh = 0, mm = 0;
    TEST_ASSERT_TRUE(wc_parse_hhmm("00:00", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(0, hh);
    TEST_ASSERT_EQUAL_INT(0, mm);

    TEST_ASSERT_TRUE(wc_parse_hhmm("23:59", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(23, hh);
    TEST_ASSERT_EQUAL_INT(59, mm);

    TEST_ASSERT_TRUE(wc_parse_hhmm("18:05", &hh, &mm));
    TEST_ASSERT_EQUAL_INT(18, hh);
    TEST_ASSERT_EQUAL_INT(5, mm);
}

static void test_parse_hhmm_invalid(void)
{
    int hh = 0, mm = 0;
    TEST_ASSERT_FALSE(wc_parse_hhmm("24:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:60", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("123:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("1:00", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:5", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("12:30x", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("1200", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm(NULL, &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm("ab:cd", &hh, &mm));
    TEST_ASSERT_FALSE(wc_parse_hhmm(" 12:30", &hh, &mm));
}

static void test_mode_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_mode_from_str("auto"));
    TEST_ASSERT_EQUAL_INT(1, wc_mode_from_str("slave"));
    TEST_ASSERT_EQUAL_INT(2, wc_mode_from_str("test"));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str("AUTO"));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str(""));
    TEST_ASSERT_EQUAL_INT(-1, wc_mode_from_str("manual"));

    TEST_ASSERT_EQUAL_STRING("auto", wc_mode_str(0));
    TEST_ASSERT_EQUAL_STRING("slave", wc_mode_str(1));
    TEST_ASSERT_EQUAL_STRING("test", wc_mode_str(2));
    TEST_ASSERT_EQUAL_STRING("auto", wc_mode_str(99));
}

static void test_watering_mode_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_watering_mode_from_str("maintenance"));
    TEST_ASSERT_EQUAL_INT(1, wc_watering_mode_from_str("portion"));
    TEST_ASSERT_EQUAL_INT(-1, wc_watering_mode_from_str("drip"));

    TEST_ASSERT_EQUAL_STRING("maintenance", wc_watering_mode_str(0));
    TEST_ASSERT_EQUAL_STRING("portion", wc_watering_mode_str(1));
    TEST_ASSERT_EQUAL_STRING("maintenance", wc_watering_mode_str(7));
}

static void test_period_mappers(void)
{
    TEST_ASSERT_EQUAL_INT(0, wc_period_from_str("night"));
    TEST_ASSERT_EQUAL_INT(1, wc_period_from_str("day"));
    TEST_ASSERT_EQUAL_INT(2, wc_period_from_str("allday"));
    TEST_ASSERT_EQUAL_INT(-1, wc_period_from_str("noon"));

    TEST_ASSERT_EQUAL_STRING("night", wc_period_str(0));
    TEST_ASSERT_EQUAL_STRING("day", wc_period_str(1));
    TEST_ASSERT_EQUAL_STRING("allday", wc_period_str(2));
    TEST_ASSERT_EQUAL_STRING("night", wc_period_str(9));
}

static void test_lane_status_str(void)
{
    TEST_ASSERT_EQUAL_STRING("ok", wc_lane_status_str(0));
    TEST_ASSERT_EQUAL_STRING("partial", wc_lane_status_str(1));
    TEST_ASSERT_EQUAL_STRING("full", wc_lane_status_str(2));
    TEST_ASSERT_EQUAL_STRING("ok", wc_lane_status_str(42));
}

static void test_channel_mappers(void)
{
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_TELEMETRY, wc_channel_from_str("telemetry"));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_EVENT, wc_channel_from_str("event"));
    TEST_ASSERT_EQUAL_UINT8(IRR_HISTORY_CH_CHECKRUN, wc_channel_from_str("checkrun"));
    TEST_ASSERT_EQUAL_UINT8(IRR_QUERY_CHANNEL_ANY, wc_channel_from_str("any"));
    TEST_ASSERT_EQUAL_UINT8(IRR_QUERY_CHANNEL_ANY, wc_channel_from_str(""));

    TEST_ASSERT_EQUAL_STRING("telemetry", wc_channel_str(IRR_HISTORY_CH_TELEMETRY));
    TEST_ASSERT_EQUAL_STRING("event", wc_channel_str(IRR_HISTORY_CH_EVENT));
    TEST_ASSERT_EQUAL_STRING("checkrun", wc_channel_str(IRR_HISTORY_CH_CHECKRUN));
    TEST_ASSERT_EQUAL_STRING("unknown", wc_channel_str(9));
}

static void test_query_str(void)
{
    irr_http_request_t req;
    memset(&req, 0, sizeof(req));
    strcpy(req.query, "channel=telemetry&format=csv");

    char out[16];
    TEST_ASSERT_TRUE(wc_query_str(&req, "channel", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("telemetry", out);

    TEST_ASSERT_TRUE(wc_query_str(&req, "format", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("csv", out);

    TEST_ASSERT_FALSE(wc_query_str(&req, "limit", out, sizeof(out)));

    /* Truncation keeps a NUL-terminated prefix. */
    char small[4];
    TEST_ASSERT_TRUE(wc_query_str(&req, "channel", small, sizeof(small)));
    TEST_ASSERT_EQUAL_STRING("tel", small);
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_parse_hhmm_valid);
    RUN_TEST(test_parse_hhmm_invalid);
    RUN_TEST(test_mode_mappers);
    RUN_TEST(test_watering_mode_mappers);
    RUN_TEST(test_period_mappers);
    RUN_TEST(test_lane_status_str);
    RUN_TEST(test_channel_mappers);
    RUN_TEST(test_query_str);

    return UNITY_END();
}

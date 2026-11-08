// Requirements: SIM-T-005
#include "unity.h"
#include "sim/core/engine.h"

#include <stdint.h>

void setUp(void) {}
void tearDown(void) {}

static irr_event_t make_event(irr_time_us time, uint8_t prio, uint32_t dev,
                              irr_event_type_t type, uint32_t data)
{
    irr_event_t e = {0};
    e.time = time;
    e.priority = prio;
    e.device_id = dev;
    e.type = type;
    e.data = data;
    return e;
}

static void test_total_order(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);

    /* Insert out of order. */
    irr_event_t e1 = make_event(10, IRR_PRIORITY_CONTROL, 2, IRR_EVENT_TIMER, 1);
    irr_event_t e2 = make_event(10, IRR_PRIORITY_POWER, 2, IRR_EVENT_POWER, 2);
    irr_event_t e3 = make_event(5, IRR_PRIORITY_CONTROL, 1, IRR_EVENT_SENSOR, 3);
    irr_event_t e4 = make_event(10, IRR_PRIORITY_CONTROL, 1, IRR_EVENT_COMMAND, 4);

    irr_engine_schedule(&eng, &e1, NULL);
    irr_engine_schedule(&eng, &e2, NULL);
    irr_engine_schedule(&eng, &e3, NULL);
    irr_engine_schedule(&eng, &e4, NULL);

    irr_event_t out;
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_INT(5, out.time);          /* earliest time first */
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PRIORITY_POWER, out.priority); /* power before control */
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_INT(1, out.device_id);     /* lower device before higher */
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_INT(IRR_PRIORITY_CONTROL, out.priority);
    TEST_ASSERT_EQUAL_INT(2, out.device_id);
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_EMPTY, irr_engine_advance(&eng, &out));
}

static void test_seq_tiebreak(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);

    /* Three identical (time, priority, device) events: insertion order wins. */
    for (uint32_t i = 0; i < 3; i++) {
        irr_event_t e = make_event(100, IRR_PRIORITY_CONTROL, 7, IRR_EVENT_TIMER, i);
        irr_engine_schedule(&eng, &e, NULL);
    }

    irr_event_t out;
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_UINT32(0, out.data);
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_UINT32(1, out.data);
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_UINT32(2, out.data);
}

static void test_full_and_empty(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);

    irr_event_t out;
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_EMPTY, irr_engine_advance(&eng, &out));

    irr_engine_status_t status = IRR_ENGINE_OK;
    for (int i = 0; i < IRR_ENGINE_MAX_EVENTS; i++) {
        irr_event_t e = make_event((irr_time_us)i, 0, 0, IRR_EVENT_TIMER, (uint32_t)i);
        status = irr_engine_schedule(&eng, &e, NULL);
        TEST_ASSERT_EQUAL_INT(IRR_ENGINE_OK, status);
    }
    irr_event_t e = make_event(9999, 0, 0, IRR_EVENT_TIMER, 9999);
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_FULL, irr_engine_schedule(&eng, &e, NULL));
}

static void test_zero_time_loop_bound(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);
    irr_engine_set_zero_time_budget(&eng, 3);

    for (uint32_t i = 0; i < 5; i++) {
        irr_event_t e = make_event(42, IRR_PRIORITY_CONTROL, 0, IRR_EVENT_TIMER, i);
        irr_engine_schedule(&eng, &e, NULL);
    }

    irr_event_t out;
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_OK, irr_engine_advance(&eng, &out));
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_OK, irr_engine_advance(&eng, &out));
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_OK, irr_engine_advance(&eng, &out));
    TEST_ASSERT_EQUAL_INT(IRR_ENGINE_ZERO_TIME_LOOP, irr_engine_advance(&eng, &out));
}

static void test_reset_invalidates_handles(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);

    irr_event_t e = make_event(10, 0, 0, IRR_EVENT_HAL_DONE, 1);
    irr_event_handle_t h;
    irr_engine_schedule(&eng, &e, &h);

    TEST_ASSERT_TRUE(irr_engine_handle_valid(&eng, h));
    TEST_ASSERT_EQUAL_INT(1, irr_engine_pending(&eng));

    irr_engine_reset(&eng);

    TEST_ASSERT_FALSE(irr_engine_handle_valid(&eng, h));
    TEST_ASSERT_EQUAL_INT(0, irr_engine_pending(&eng));
    TEST_ASSERT_EQUAL_INT(0, irr_engine_now(&eng));
}

static void test_pause_no_hidden_time(void)
{
    irr_engine_t eng;
    irr_engine_init(&eng);

    irr_event_t e = make_event(1000, 0, 0, IRR_EVENT_TIMER, 0);
    irr_engine_schedule(&eng, &e, NULL);

    irr_event_t out;
    irr_engine_advance(&eng, &out);
    TEST_ASSERT_EQUAL_INT64(1000, irr_engine_now(&eng));

    irr_engine_pause(&eng);
    TEST_ASSERT_TRUE(irr_engine_paused(&eng));
    TEST_ASSERT_EQUAL_INT64(1000, irr_engine_now(&eng)); /* pause moves no time */

    irr_engine_resume(&eng);
    TEST_ASSERT_FALSE(irr_engine_paused(&eng));
    TEST_ASSERT_EQUAL_INT64(1000, irr_engine_now(&eng));
}

static void test_trace_determinism(void)
{
    irr_engine_t a;
    irr_engine_t b;
    irr_engine_init(&a);
    irr_engine_init(&b);

    irr_event_t evs[3] = {
        make_event(1, IRR_PRIORITY_POWER, 1, IRR_EVENT_POWER, 100),
        make_event(2, IRR_PRIORITY_CONTROL, 2, IRR_EVENT_TIMER, 200),
        make_event(2, IRR_PRIORITY_CONTROL, 2, IRR_EVENT_COMMAND, 300),
    };

    for (int i = 0; i < 3; i++) {
        irr_engine_schedule(&a, &evs[i], NULL);
        irr_engine_schedule(&b, &evs[i], NULL);
    }

    irr_event_t out;
    while (irr_engine_advance(&a, &out) == IRR_ENGINE_OK) {
    }
    while (irr_engine_advance(&b, &out) == IRR_ENGINE_OK) {
    }

    TEST_ASSERT_TRUE(irr_engine_trace_equal(&a, &b));
    TEST_ASSERT_EQUAL_INT(3, irr_engine_trace_count(&a));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_total_order);
    RUN_TEST(test_seq_tiebreak);
    RUN_TEST(test_full_and_empty);
    RUN_TEST(test_zero_time_loop_bound);
    RUN_TEST(test_reset_invalidates_handles);
    RUN_TEST(test_pause_no_hidden_time);
    RUN_TEST(test_trace_determinism);
    return UNITY_END();
}

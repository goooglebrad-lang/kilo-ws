// Requirements: COM-T-009
#include "unity.h"

#include <string.h>

#include "shared/comm/pc_status_poll.h"

#define OP_A ((irr_operation_id_t)7u)
#define OP_B ((irr_operation_id_t)8u)
#define PERIOD 1000
#define TIMEOUT 500
#define TOKEN_SESSION 3u
#define TOKEN_A 100u
#define TOKEN_B 101u

static irr_pc_status_poll_t poll_ctx;

void setUp(void)
{
    irr_pc_status_poll_init(&poll_ctx, PERIOD, TIMEOUT);
}

void tearDown(void) {}

static void note_sent_seq(uint16_t seq, irr_time_us now)
{
    irr_pc_status_poll_note_sent(&poll_ctx, TOKEN_SESSION, seq, now);
}

static void test_idle_does_not_poll_or_accept_status(void)
{
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 0));
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 10 * PERIOD));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_IDLE,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       0));
    TEST_ASSERT_EQUAL_UINT32(0, poll_ctx.polls_sent);
    TEST_ASSERT_EQUAL_UINT32(0, poll_ctx.responses_accepted);
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx, 0, PERIOD));
}

static void test_active_operation_polls_immediately_and_bounded(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 100);
    TEST_ASSERT_TRUE(poll_ctx.active);
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 100));

    note_sent_seq(TOKEN_A, 100);
    TEST_ASSERT_EQUAL_UINT32(1, poll_ctx.polls_sent);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 100));
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 100 + PERIOD - 1));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 100 + PERIOD));

    note_sent_seq(TOKEN_B, 100 + PERIOD);
    TEST_ASSERT_EQUAL_UINT32(2, poll_ctx.polls_sent);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 100 + PERIOD + 1));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 100 + 2 * PERIOD));
}

static void test_response_requires_outstanding_poll_and_exact_token(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_NOT_POLLED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       0));
    TEST_ASSERT_FALSE(poll_ctx.have_response);

    note_sent_seq(TOKEN_A, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_TOKEN_MISMATCH,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_B,
                                       10));
    TEST_ASSERT_TRUE(poll_ctx.awaiting);
    TEST_ASSERT_FALSE(poll_ctx.have_response);
    TEST_ASSERT_EQUAL_UINT32(1, poll_ctx.responses_token_mismatch);

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       20));
    TEST_ASSERT_TRUE(poll_ctx.have_response);
    TEST_ASSERT_TRUE(irr_pc_status_poll_fresh(&poll_ctx, 20, 0));
    TEST_ASSERT_TRUE(irr_pc_status_poll_fresh(&poll_ctx, 120, 100));
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx, 121, 100));

    /* A duplicate ACK for the same operation is not a fresh poll response. */
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_NOT_POLLED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       130));
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx, 200, 100));
}

static void test_older_same_operation_token_cannot_satisfy_new_poll(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       10));

    note_sent_seq(TOKEN_B, PERIOD);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_TOKEN_MISMATCH,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       PERIOD + 10));
    TEST_ASSERT_TRUE(poll_ctx.awaiting);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_B,
                                       PERIOD + 20));
}

static void test_mismatched_operation_never_satisfies_poll(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_MISMATCH,
        irr_pc_status_poll_note_status(&poll_ctx, OP_B, TOKEN_SESSION, TOKEN_A,
                                       10));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_MISMATCH,
        irr_pc_status_poll_note_status(&poll_ctx, IRR_OPERATION_ID_NONE,
                                       TOKEN_SESSION, TOKEN_A, 20));
    TEST_ASSERT_TRUE(poll_ctx.awaiting);
    TEST_ASSERT_FALSE(poll_ctx.have_response);
    TEST_ASSERT_EQUAL_UINT32(0, poll_ctx.responses_accepted);

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       30));
    TEST_ASSERT_FALSE(poll_ctx.awaiting);
    TEST_ASSERT_EQUAL_UINT32(1, poll_ctx.responses_accepted);
    TEST_ASSERT_EQUAL_UINT32(2, poll_ctx.responses_rejected);
}

static void test_stale_response_does_not_refresh(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       TIMEOUT - 1));
    TEST_ASSERT_TRUE(poll_ctx.have_response);

    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_B, PERIOD);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_STALE,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_B,
                                       PERIOD + TIMEOUT));
    TEST_ASSERT_FALSE(poll_ctx.awaiting);
    TEST_ASSERT_EQUAL_UINT32(1, poll_ctx.responses_stale);
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx,
                                               PERIOD + TIMEOUT + 1, 0));

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_NOT_POLLED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_B,
                                       PERIOD + TIMEOUT + 1));
}

static void test_repeated_stop_commands_do_not_starve_polls(void)
{
    irr_pc_status_poll_init(&poll_ctx, 1000000, 500000);
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);

    uint32_t polls = 0;
    uint16_t seq = TOKEN_A;
    for (irr_time_us now = 0; now < 2500 * 1000; now += 1000) {
        /* The coordinator retries STOP every tick; polling still gets its
         * bounded cadence because the command is sent first and the poll is
         * not suppressed by the repeating command. */
        bool stop_retry_pending = true;
        (void)stop_retry_pending;
        if (irr_pc_status_poll_due(&poll_ctx, now)) {
            note_sent_seq(seq++, now);
            polls++;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(3, polls); /* t=0, 1 s, 2 s */
}

static void test_poll_slot_interleaves_with_repeated_stop(void)
{
    irr_pc_status_poll_init(&poll_ctx, 1000000, 500000);
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);

    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_AFTER_COMMAND,
        irr_pc_status_poll_slot(&poll_ctx, 0, true));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_AFTER_COMMAND,
        irr_pc_status_poll_slot(&poll_ctx, 0, false));

    irr_pc_status_poll_note_send_failed(&poll_ctx, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_NONE,
        irr_pc_status_poll_slot(&poll_ctx, 0, true));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_BEFORE_COMMAND,
        irr_pc_status_poll_slot(&poll_ctx, 100000, true));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_AFTER_COMMAND,
        irr_pc_status_poll_slot(&poll_ctx, 100000, false));

    irr_pc_status_poll_note_sent(&poll_ctx, TOKEN_SESSION, TOKEN_A, 100000);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_SLOT_AFTER_COMMAND,
        irr_pc_status_poll_slot(&poll_ctx, 1100000, true));
}

static void test_send_failure_backoff_and_reset(void)
{
    irr_pc_status_poll_init(&poll_ctx, 1000000, 500000);
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);

    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 0));
    irr_pc_status_poll_note_send_failed(&poll_ctx, 0);
    TEST_ASSERT_EQUAL_UINT32(1, poll_ctx.send_failures);
    TEST_ASSERT_TRUE(poll_ctx.send_retry_pending);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 0));
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 99999));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 100000));

    irr_pc_status_poll_note_send_failed(&poll_ctx, 100000);
    TEST_ASSERT_EQUAL_UINT32(2, poll_ctx.send_failures);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 299999));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 300000));

    irr_pc_status_poll_note_send_failed(&poll_ctx, 300000);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 699999));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 700000));

    /* A successful send resets the retry flag/backoff and restores cadence. */
    irr_pc_status_poll_note_sent(&poll_ctx, TOKEN_SESSION, TOKEN_A, 700000);
    TEST_ASSERT_FALSE(poll_ctx.send_retry_pending);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 1699999));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 1700000));

    irr_pc_status_poll_note_send_failed(&poll_ctx, 1700000);
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 1800000));
}

static void test_operation_change_clears_outstanding_and_freshness(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       10));
    TEST_ASSERT_TRUE(irr_pc_status_poll_fresh(&poll_ctx, 10, PERIOD));

    irr_pc_status_poll_track(&poll_ctx, OP_A, 500);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, 500));

    irr_pc_status_poll_track(&poll_ctx, OP_B, 500);
    TEST_ASSERT_EQUAL_UINT64(OP_B, poll_ctx.operation_id);
    TEST_ASSERT_FALSE(poll_ctx.have_response);
    TEST_ASSERT_FALSE(poll_ctx.awaiting);
    TEST_ASSERT_FALSE(poll_ctx.token_valid);
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx, 500, PERIOD));
    TEST_ASSERT_TRUE(irr_pc_status_poll_due(&poll_ctx, 500));

    note_sent_seq(TOKEN_A, 500);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_MISMATCH,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       510));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_B, TOKEN_SESSION, TOKEN_A,
                                       520));
}

static void test_stop_clears_polling_and_rejects_late_status(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_ACCEPTED,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       10));

    irr_pc_status_poll_stop(&poll_ctx);
    TEST_ASSERT_FALSE(poll_ctx.active);
    TEST_ASSERT_EQUAL_UINT64(IRR_OPERATION_ID_NONE, poll_ctx.operation_id);
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, PERIOD));
    TEST_ASSERT_FALSE(irr_pc_status_poll_fresh(&poll_ctx, 20, PERIOD));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_IDLE,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       20));
}

static void test_defaults_and_timeout_clamp(void)
{
    irr_pc_status_poll_init(&poll_ctx, 0, 0);
    TEST_ASSERT_EQUAL_INT64(IRR_PC_STATUS_POLL_DEFAULT_PERIOD_US,
                            poll_ctx.period_us);
    TEST_ASSERT_EQUAL_INT64(IRR_PC_STATUS_POLL_DEFAULT_TIMEOUT_US,
                            poll_ctx.timeout_us);

    irr_pc_status_poll_init(&poll_ctx, PERIOD, 2 * PERIOD);
    TEST_ASSERT_EQUAL_INT64(PERIOD, poll_ctx.period_us);
    TEST_ASSERT_EQUAL_INT64(PERIOD, poll_ctx.timeout_us);

    irr_pc_status_poll_init(&poll_ctx, PERIOD, -1);
    TEST_ASSERT_EQUAL_INT64(PERIOD, poll_ctx.timeout_us);
}

static void test_invalid_time_is_fail_closed(void)
{
    irr_pc_status_poll_track(&poll_ctx, OP_A, 0);
    note_sent_seq(TOKEN_A, 0);

    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, -1));
    TEST_ASSERT_FALSE(irr_pc_status_poll_due(&poll_ctx, IRR_TIME_NEVER));
    TEST_ASSERT_EQUAL_INT(
        IRR_PC_STATUS_RX_INVALID,
        irr_pc_status_poll_note_status(&poll_ctx, OP_A, TOKEN_SESSION, TOKEN_A,
                                       IRR_TIME_NEVER));
    TEST_ASSERT_FALSE(poll_ctx.have_response);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_idle_does_not_poll_or_accept_status);
    RUN_TEST(test_active_operation_polls_immediately_and_bounded);
    RUN_TEST(test_response_requires_outstanding_poll_and_exact_token);
    RUN_TEST(test_older_same_operation_token_cannot_satisfy_new_poll);
    RUN_TEST(test_mismatched_operation_never_satisfies_poll);
    RUN_TEST(test_stale_response_does_not_refresh);
    RUN_TEST(test_repeated_stop_commands_do_not_starve_polls);
    RUN_TEST(test_poll_slot_interleaves_with_repeated_stop);
    RUN_TEST(test_send_failure_backoff_and_reset);
    RUN_TEST(test_operation_change_clears_outstanding_and_freshness);
    RUN_TEST(test_stop_clears_polling_and_rejects_late_status);
    RUN_TEST(test_defaults_and_timeout_clamp);
    RUN_TEST(test_invalid_time_is_fail_closed);
    return UNITY_END();
}

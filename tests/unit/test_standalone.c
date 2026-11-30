// Requirements: PC-F-002
#include "unity.h"

#include <string.h>

#include "shared/control/standalone.h"
#include "shared/control/operation.h"

extern int irr_standalone_selfcheck(void);

void setUp(void) {}
void tearDown(void) {}

static irr_standalone_program_t prog(void)
{
    irr_standalone_program_t p;
    memset(&p, 0, sizeof(p));
    p.count = 1;
    p.entry[0].schedule.kind = IRR_RECUR_DAILY;
    p.entry[0].schedule.hour = 6;
    p.entry[0].schedule.minute = 0;
    p.entry[0].schedule.window_minutes = 30;
    p.entry[0].dose_ul = 5000;
    return p;
}

static void test_load_requires_readback_and_enable(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));

    /* Loading alone does not enable AUTO authority. */
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));

    /* Read-back verification makes it valid but still not enabled. */
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_TRUE(s.program.valid);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO)); /* not enabled */

    /* Explicit enable then allows AUTO. */
    TEST_ASSERT_TRUE(irr_standalone_enable(&s));
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_AUTO, s.mode);
}

static void test_readback_mismatch_invalidates(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);

    irr_standalone_program_t bad = p;
    bad.entry[0].dose_ul = 999999; /* corrupted read-back */
    TEST_ASSERT_FALSE(irr_standalone_readback(&s, &bad));
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
}

static void test_mode_change_requires_stopped_delivery(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);
    irr_standalone_readback(&s, &p);
    irr_standalone_enable(&s);

    irr_standalone_delivery_started(&s);
    /* Ownership change during delivery is rejected (SC56). */
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_TEST));

    irr_standalone_delivery_stopped(&s);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
}

static void test_disable_reverts_authority(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);

    irr_standalone_program_t p = prog();
    irr_standalone_load(&s, &p);
    irr_standalone_readback(&s, &p);
    irr_standalone_enable(&s);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));

    irr_standalone_disable(&s);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO)); /* re-enable needed */
}

static void test_null_and_oversize_are_safe(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);
    irr_standalone_program_t p = prog();
    TEST_ASSERT_FALSE(irr_standalone_program_valid(NULL));
    TEST_ASSERT_FALSE(irr_standalone_load(NULL, &p));
    TEST_ASSERT_FALSE(irr_standalone_load(&s, NULL));
    TEST_ASSERT_FALSE(irr_standalone_readback(NULL, &p));
    TEST_ASSERT_FALSE(irr_standalone_enable(NULL));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(NULL, IRR_MODE_SLAVE));
    TEST_ASSERT_FALSE(irr_standalone_readback(&s, NULL));
    for (unsigned count = IRR_STANDALONE_MAX_PROGRAMS + 1; count <= UINT8_MAX; count++) {
        p.count = (uint8_t)count;
        TEST_ASSERT_FALSE(irr_standalone_program_valid(&p));
        TEST_ASSERT_FALSE(irr_standalone_load(&s, &p));
        TEST_ASSERT_FALSE(irr_standalone_readback(&s, &p));
        s.program = p; /* Corrupt stored count must not index beyond the array. */
        s.program.valid = true;
        s.program.enabled = true;
        TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
        TEST_ASSERT_FALSE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_FALSE(s.program.valid);
        TEST_ASSERT_FALSE(s.program.enabled);
    }
}

static void test_each_invalid_recurrence_and_dose_is_rejected(void)
{
    for (unsigned invalid = 0; invalid < 15; invalid++) {
        irr_standalone_t s;
        irr_standalone_init(&s);
        irr_standalone_program_t p = prog();
        irr_recurrence_t *r = &p.entry[0].schedule;
        switch (invalid) {
        case 0: r->kind = IRR_RECUR_NONE; break;
        case 1: r->kind = (irr_recur_kind_t)-1; break;
        case 2: r->kind = (irr_recur_kind_t)(IRR_RECUR_MONTHLY + 1); break;
        case 3: r->hour = 24; break;
        case 4: r->minute = 60; break;
        case 5: r->window_minutes = 0; break;
        case 6: r->kind = IRR_RECUR_WEEKLY; r->weekday_mask = 0; break;
        case 7: r->kind = IRR_RECUR_WEEKLY; r->weekday_mask = 0x80; break;
        case 8: r->kind = IRR_RECUR_WEEKLY; r->weekday_mask = 0xff; break;
        case 9: r->kind = IRR_RECUR_N_DAYS; r->n_days = 0; break;
        case 10:
            r->kind = IRR_RECUR_N_DAYS;
            r->n_days = 1;
            r->anchor_epoch = -1;
            break;
        case 11: r->kind = IRR_RECUR_MONTHLY; r->day_of_month = 0; break;
        case 12: r->kind = IRR_RECUR_MONTHLY; r->day_of_month = 32; break;
        case 13: p.entry[0].dose_ul = 0; break;
        case 14: p.entry[0].dose_ul = IRR_OPERATION_VOLUME_UNKNOWN; break;
        }
        p.valid = true;
        p.enabled = true;
        TEST_ASSERT_FALSE(irr_standalone_program_valid(&p));
        TEST_ASSERT_FALSE(irr_standalone_load(&s, &p));
        TEST_ASSERT_EQUAL_UINT8(0, s.program.count);

        /* Equal invalid data is not proof of a usable program. */
        s.program = p;
        TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
        TEST_ASSERT_FALSE(irr_standalone_enable(&s));
        TEST_ASSERT_FALSE(s.program.valid);
        TEST_ASSERT_FALSE(s.program.enabled);
        s.program = p;
        TEST_ASSERT_FALSE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_FALSE(s.program.valid);
        TEST_ASSERT_FALSE(s.program.enabled);
    }
}

static void test_empty_program_never_acquires_authority(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);
    irr_standalone_program_t p = prog();
    p.count = 0;
    p.valid = true;
    p.enabled = true;
    TEST_ASSERT_TRUE(irr_standalone_program_valid(&p));
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_FALSE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
    s.program.valid = true;
    s.program.enabled = true;
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
}

static void test_boundary_programs_and_unused_fields(void)
{
    irr_standalone_program_t p = prog();
    p.count = IRR_STANDALONE_MAX_PROGRAMS;
    for (unsigned i = 0; i < IRR_STANDALONE_MAX_PROGRAMS; i++) {
        p.entry[i] = p.entry[0];
        irr_recurrence_t *r = &p.entry[i].schedule;
        r->kind = (irr_recur_kind_t)(IRR_RECUR_DAILY + i);
        r->hour = 23;
        r->minute = 59;
        r->window_minutes = UINT16_MAX;
        r->weekday_mask = 0x7f;
        r->n_days = UINT16_MAX;
        r->anchor_epoch = INT64_MAX;
        r->day_of_month = 31;
        p.entry[i].dose_ul = IRR_OPERATION_VOLUME_UNKNOWN - 1;
    }
    for (unsigned boundary = 0; boundary < 2; boundary++) {
        irr_standalone_t s;
        irr_standalone_init(&s);
        TEST_ASSERT_TRUE(irr_standalone_program_valid(&p));
        TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_enable(&s));
        TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
        for (unsigned i = 0; i < p.count; i++) {
            p.entry[i].schedule.hour = 0;
            p.entry[i].schedule.minute = 0;
            p.entry[i].schedule.window_minutes = 1;
            p.entry[i].schedule.weekday_mask = 1;
            p.entry[i].schedule.n_days = 1;
            p.entry[i].schedule.anchor_epoch = 0;
            p.entry[i].schedule.day_of_month = 1;
            p.entry[i].dose_ul = 1;
        }
    }
    p = prog();
    p.entry[0].schedule.weekday_mask = 0xff;
    p.entry[0].schedule.anchor_epoch = -1;
    p.entry[0].schedule.day_of_month = 255;
    p.entry[1].dose_ul = 0; /* Unused entries and basis fields are ignored. */
    TEST_ASSERT_TRUE(irr_standalone_program_valid(&p));
    p.count = IRR_STANDALONE_MAX_PROGRAMS;
    for (unsigned i = 1; i < p.count; i++) {
        p.entry[i] = p.entry[0];
    }
    TEST_ASSERT_TRUE(irr_standalone_program_valid(&p));
    p.entry[p.count - 1].dose_ul = 0;
    TEST_ASSERT_FALSE(irr_standalone_program_valid(&p));
}

static void test_every_readback_field_must_match(void)
{
    for (unsigned field = 0; field < 10; field++) {
        irr_standalone_t s;
        irr_standalone_init(&s);
        irr_standalone_program_t p = prog();
        TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_enable(&s));
        irr_standalone_program_t bad = p;
        switch (field) {
        case 0:
            bad.count = 2;
            bad.entry[1] = bad.entry[0];
            break;
        case 1:
            bad.entry[0].schedule.kind = IRR_RECUR_WEEKLY;
            bad.entry[0].schedule.weekday_mask = 1;
            break;
        case 2: bad.entry[0].schedule.weekday_mask++; break;
        case 3: bad.entry[0].schedule.n_days++; break;
        case 4: bad.entry[0].schedule.day_of_month++; break;
        case 5: bad.entry[0].schedule.anchor_epoch++; break;
        case 6: bad.entry[0].schedule.hour++; break;
        case 7: bad.entry[0].schedule.minute++; break;
        case 8: bad.entry[0].schedule.window_minutes++; break;
        case 9: bad.entry[0].dose_ul++; break;
        }
        TEST_ASSERT_TRUE(irr_standalone_program_valid(&bad));
        TEST_ASSERT_FALSE(irr_standalone_readback(&s, &bad));
        TEST_ASSERT_FALSE(s.program.valid);
        TEST_ASSERT_FALSE(s.program.enabled);
    }
}

static void test_caller_flags_and_readback_never_grant_enable(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);
    irr_standalone_program_t p = prog();
    p.valid = true;
    p.enabled = true;
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_TRUE(irr_standalone_enable(&s));
    p.valid = false;
    p.enabled = false;
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_TRUE(s.program.enabled); /* Existing explicit enable survives. */
}

static void test_replacement_preserves_old_program_on_rejection(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);
    irr_standalone_program_t p = prog();
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_TRUE(irr_standalone_enable(&s));
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    irr_standalone_t old = s;
    TEST_ASSERT_FALSE(irr_standalone_load(&s, NULL));
    p.entry[0].dose_ul = 0;
    TEST_ASSERT_FALSE(irr_standalone_load(&s, &p));
    TEST_ASSERT_EQUAL_MEMORY(&old, &s, sizeof(s));
    p = prog();
    p.entry[0].dose_ul++;
    irr_standalone_delivery_started(&s);
    old = s;
    TEST_ASSERT_FALSE(irr_standalone_load(&s, &p));
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_TEST));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_EQUAL_MEMORY(&old, &s, sizeof(s));
    irr_standalone_delivery_stopped(&s);
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_AUTO, s.mode);
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_FALSE(s.program.enabled);
    TEST_ASSERT_TRUE(irr_standalone_enable(&s));
    p.count = 0;
    TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
    TEST_ASSERT_FALSE(irr_standalone_readback(&s, &p));
    TEST_ASSERT_FALSE(irr_standalone_enable(&s));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_AUTO, s.mode);
    TEST_ASSERT_FALSE(s.program.valid);
    TEST_ASSERT_FALSE(s.program.enabled);
}

static void test_readback_failure_revokes_enable_without_owner_change(void)
{
    for (unsigned failure = 0; failure < 3; failure++) {
        irr_standalone_t s;
        irr_standalone_init(&s);
        irr_standalone_program_t p = prog();
        TEST_ASSERT_TRUE(irr_standalone_load(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_TRUE(irr_standalone_enable(&s));
        TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
        irr_standalone_delivery_started(&s);
        TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
        irr_standalone_program_t bad = p;
        if (failure == 0) bad.entry[0].dose_ul++;
        if (failure == 1) bad.entry[0].dose_ul = 0;
        TEST_ASSERT_FALSE(irr_standalone_readback(&s, failure == 2 ? NULL : &bad));
        TEST_ASSERT_FALSE(s.program.valid);
        TEST_ASSERT_FALSE(s.program.enabled);
        TEST_ASSERT_EQUAL_INT(IRR_MODE_AUTO, s.mode);
        TEST_ASSERT_TRUE(s.delivery_active);
        TEST_ASSERT_EQUAL_UINT64(p.entry[0].dose_ul, s.program.entry[0].dose_ul);
        TEST_ASSERT_TRUE(irr_standalone_readback(&s, &p));
        TEST_ASSERT_FALSE(s.program.enabled);
        TEST_ASSERT_FALSE(irr_standalone_enable(&s));
        TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
        irr_standalone_delivery_stopped(&s);
        TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
        TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
        TEST_ASSERT_TRUE(irr_standalone_enable(&s));
        TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_AUTO));
    }
}

static void test_undefined_modes_are_rejected(void)
{
    irr_standalone_t s;
    irr_standalone_init(&s);
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, (irr_mode_t)-1));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, (irr_mode_t)(IRR_MODE_TEST + 1)));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_SLAVE, s.mode);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_TEST));
    TEST_ASSERT_FALSE(irr_standalone_set_mode(&s, (irr_mode_t)255));
    TEST_ASSERT_EQUAL_INT(IRR_MODE_TEST, s.mode);
    TEST_ASSERT_TRUE(irr_standalone_set_mode(&s, IRR_MODE_SLAVE));
}

static void test_existing_selfcheck_succeeds(void)
{
    TEST_ASSERT_EQUAL_INT(0, irr_standalone_selfcheck());
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_load_requires_readback_and_enable);
    RUN_TEST(test_readback_mismatch_invalidates);
    RUN_TEST(test_mode_change_requires_stopped_delivery);
    RUN_TEST(test_disable_reverts_authority);
    RUN_TEST(test_null_and_oversize_are_safe);
    RUN_TEST(test_each_invalid_recurrence_and_dose_is_rejected);
    RUN_TEST(test_empty_program_never_acquires_authority);
    RUN_TEST(test_boundary_programs_and_unused_fields);
    RUN_TEST(test_every_readback_field_must_match);
    RUN_TEST(test_caller_flags_and_readback_never_grant_enable);
    RUN_TEST(test_replacement_preserves_old_program_on_rejection);
    RUN_TEST(test_readback_failure_revokes_enable_without_owner_change);
    RUN_TEST(test_undefined_modes_are_rejected);
    RUN_TEST(test_existing_selfcheck_succeeds);
    return UNITY_END();
}

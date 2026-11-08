// Requirements: SIM-T-006, FLT-T-002
#include "unity.h"

#include "shared/control/quality.h"
#include "sim/world/fault.h"
#include "sim/world/recorder.h"
#include "sim/world/sensors.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_raw_calibrated(void)
{
    Sensors s;
    s.init(1000000);
    s.set_supported(0, true);
    s.set_calibration(0, 2, 1, 10, -1); /* calibrated = raw*2 + 10, scale -1 */
    s.set_raw(0, 5, 0);

    irr_telemetry_t t = s.read(0, 0);
    TEST_ASSERT_EQUAL_INT(IRR_QUALITY_VALID, t.quality);
    TEST_ASSERT_EQUAL_INT32(20, t.value);
    TEST_ASSERT_EQUAL_INT32(-1, t.scale);
}

static void test_stale(void)
{
    Sensors s;
    s.init(100); /* 100 us validity window */
    s.set_supported(0, true);
    s.set_calibration(0, 1, 1, 0, 0);
    s.set_raw(0, 7, 0);

    TEST_ASSERT_EQUAL_INT(IRR_QUALITY_VALID, s.read(0, 100).quality);
    TEST_ASSERT_EQUAL_INT(IRR_QUALITY_STALE, s.read(0, 101).quality);
}

static void test_unsupported(void)
{
    Sensors s;
    s.init(1000000);
    s.set_supported(0, false);
    s.set_raw(0, 9, 0);
    TEST_ASSERT_EQUAL_INT(IRR_QUALITY_UNSUPPORTED, s.read(0, 0).quality);
}

static void test_fault_scoping(void)
{
    FaultInjector f;
    TEST_ASSERT_FALSE(f.active(FaultScope::Electrical, 0));
    f.inject(FaultScope::Electrical, 0);
    TEST_ASSERT_TRUE(f.active(FaultScope::Electrical, 0));
    TEST_ASSERT_FALSE(f.active(FaultScope::Hydraulic, 0)); /* scope isolation */
    TEST_ASSERT_FALSE(f.active(FaultScope::Electrical, 1)); /* id isolation */

    f.clear(FaultScope::Electrical, 0);
    TEST_ASSERT_FALSE(f.active(FaultScope::Electrical, 0));

    f.inject(FaultScope::Storage, 3);
    f.clear_all();
    TEST_ASSERT_FALSE(f.active(FaultScope::Storage, 3));
}

static void test_recorder_replay(void)
{
    Recorder r;
    double v0[2] = {0.0, 1.0};
    double v1[2] = {2.0, 3.0};
    r.record(0, v0, 2);
    r.record(1000, v1, 2);

    TEST_ASSERT_EQUAL_INT(2, (int)r.size());
    TEST_ASSERT_EQUAL_INT64(0, r.at(0).t_us);
    TEST_ASSERT_EQUAL_DOUBLE(3.0, r.at(1).values[1]);

    /* Trapezoidal integral of column 0 over dt=1.0: (0+2)/2 = 1.0. */
    TEST_ASSERT_EQUAL_DOUBLE(1.0, r.integrate(0, 1.0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_raw_calibrated);
    RUN_TEST(test_stale);
    RUN_TEST(test_unsupported);
    RUN_TEST(test_fault_scoping);
    RUN_TEST(test_recorder_replay);
    return UNITY_END();
}

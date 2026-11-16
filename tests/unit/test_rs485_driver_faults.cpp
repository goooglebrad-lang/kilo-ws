// Requirements: COM-T-004, FLT-T-003
#include <cstring>

#include "unity.h"

#include "sim/world/rs485_network.h"
#include "sim/world/topology.h"

using namespace irr;

extern "C" void setUp(void) {}
extern "C" void tearDown(void) {}

static void test_baseline_reachable(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    TEST_ASSERT_TRUE(net.applyOpen(1u, 1000));
    TEST_ASSERT_TRUE(net.vcMoisturePct(1u, 2000, NULL));
}

static void test_rx_overrun_one_error_then_resync(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    irr_wc_topology_t before;
    TEST_ASSERT_TRUE(net.snapshot(&before));

    DriverFaults f;
    f.overrun = true;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));

    /* The reply is torn by RX overrun: actuation remains uncertain. */
    TEST_ASSERT_FALSE(net.applyOpen(1u, 1000));

    irr_wc_topology_t after;
    TEST_ASSERT_TRUE(net.snapshot(&after));
    TEST_ASSERT_TRUE(after.retries > before.retries);
    TEST_ASSERT_TRUE(after.net_vcs[0].open);
    TEST_ASSERT_EQUAL_INT64(-1, after.last_valid_response_age_us);

    /* The next idle gap resynchronizes; the command succeeds. */
    f.overrun = false;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    TEST_ASSERT_TRUE(net.applyOpen(1u, 2000));

    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].open);
}

static void test_de_turnaround_too_long_loses_response(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    DriverFaults f;
    f.de_turnaround_ticks = 400; /* beyond the 300-beat round-trip window */
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    TEST_ASSERT_FALSE(net.applyOpen(1u, 1000));
    irr_wc_topology_t out{};
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].open); /* request arrived; reply did not */

    /* Removing the fault lets the response through. */
    f.de_turnaround_ticks = 0;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    TEST_ASSERT_TRUE(net.applyOpen(1u, 2000));
}

static void test_torn_command_ack_is_uncertain_after_actuation(void)
{
    Rs485Network net;
    auto t = makeDefaultTopology();
    net.resync(t);
    net.step(t, 0);
    DriverFaults faults;
    faults.teardrop = true;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1, faults));
    TEST_ASSERT_FALSE(net.applyOpen(1, 42, 1000000, 2000000, 1000));
    irr_wc_topology_t out{};
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].open);
    TEST_ASSERT_EQUAL_INT64(-1, out.last_valid_response_age_us);
    faults.teardrop = false;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1, faults));
    TEST_ASSERT_TRUE(net.applyOpen(1, 42, 1000000, 2000000, 2000));
    /* Duplicate acceptance does not renew the original lease. */
    net.step(t, 1001000);
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_FALSE(out.net_vcs[0].open);
    TEST_ASSERT_FALSE(net.applyOpen(1, 42, 1000000, 2000000, 1002000));
}

static void test_pc_reply_faults_do_not_claim_command_acceptance(void)
{
    for (unsigned fault = 0; fault < 3; ++fault) {
        Rs485Network net;
        auto t = makeDefaultTopology();
        net.resync(t);
        net.step(t, 0);
        DriverFaults faults;
        faults.overrun = fault == 0;
        faults.teardrop = fault == 1;
        faults.de_turnaround_ticks = fault == 2 ? 400 : 0;
        TEST_ASSERT_TRUE(net.setPcDriverFaults(1, faults));
        TEST_ASSERT_FALSE(net.applyPcStart(1, 0, 5000, 60000000, 30000000, 1000, 42));
        bool terminal = true;
        TEST_ASSERT_FALSE(net.pcFeedback(1, 42, &terminal, nullptr, nullptr, nullptr, nullptr));
        TEST_ASSERT_TRUE(terminal); /* Missing wire status must not expose private core state. */
        irr_wc_topology_t out{};
        TEST_ASSERT_TRUE(net.snapshot(&out));
        TEST_ASSERT_EQUAL_INT64(-1, out.last_valid_response_age_us);
        TEST_ASSERT_TRUE(net.setPcDriverFaults(1, DriverFaults{}));
        TEST_ASSERT_TRUE(net.pcFeedback(1, 42, &terminal, nullptr, nullptr, nullptr, nullptr));
        TEST_ASSERT_FALSE(terminal); /* A recovered status observes the accepted command. */
        TEST_ASSERT_TRUE(net.applyPcStop(1, 42, 2000));
    }
}

static void test_teardrop_drops_telemetry(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    DriverFaults f;
    f.teardrop = true;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    TEST_ASSERT_FALSE(net.vcMoisturePct(1u, 1000, NULL));

    f.teardrop = false;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    TEST_ASSERT_TRUE(net.vcMoisturePct(1u, 2000, NULL));
}

static void test_adc_latency_surfaces_stale(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);

    DriverFaults f;
    f.adc_latency_ticks = 3;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));

    /* Fill the pipeline with the original 30% reading. */
    for (int i = 0; i < 3; i++) {
        net.step(t, 1000 + i * 10000);
    }
    irr_wc_topology_t out;
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_pct == 30);
    TEST_ASSERT_FALSE(out.net_vcs[0].moisture_valid); /* delayed => stale */

    /* A new reading arrives but the core still sees the delayed value. */
    t.pcs[0].lines[0].vcs[0].moisture_pct = 55;
    net.step(t, 100000);
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_pct == 30);
    TEST_ASSERT_FALSE(out.net_vcs[0].moisture_valid);
    TEST_ASSERT_FALSE(net.vcMoisturePct(1u, 110000, NULL));

    /* Disabling the latency restores a fresh, valid sample. */
    f.adc_latency_ticks = 0;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    net.step(t, 120000);
    TEST_ASSERT_TRUE(net.snapshot(&out));
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_pct == 55);
    TEST_ASSERT_TRUE(out.net_vcs[0].moisture_valid);
}

static void test_moisture_capture_provenance(void)
{
    Rs485Network net;
    SimTopology t = makeDefaultTopology();
    net.resync(t);
    irr_telemetry_t sample{};
    TEST_ASSERT_FALSE(net.vcMoistureTelemetry(1u, 1000, &sample));
    net.step(t, 1000);
    TEST_ASSERT_FALSE(net.vcMoistureTelemetry(999999u, 2000, &sample));
    TEST_ASSERT_FALSE(net.vcMoistureTelemetry(1u, 999, &sample));
    TEST_ASSERT_TRUE(net.vcMoistureTelemetry(1u, 2000, &sample));
    TEST_ASSERT_EQUAL_INT64(1000, sample.timestamp_us);
    TEST_ASSERT_EQUAL_INT64(300, sample.value);
    TEST_ASSERT_TRUE(net.vcMoistureTelemetry(1u, 3000000, &sample));
    TEST_ASSERT_EQUAL_INT64(1000, sample.timestamp_us); /* no fresh capture */

    DriverFaults f;
    f.adc_latency_ticks = 1;
    TEST_ASSERT_TRUE(net.setVcDriverFaults(1u, f));
    net.step(t, 4000000);
    TEST_ASSERT_FALSE(net.vcMoistureTelemetry(1u, 4000000, &sample));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_baseline_reachable);
    RUN_TEST(test_rx_overrun_one_error_then_resync);
    RUN_TEST(test_de_turnaround_too_long_loses_response);
    RUN_TEST(test_teardrop_drops_telemetry);
    RUN_TEST(test_torn_command_ack_is_uncertain_after_actuation);
    RUN_TEST(test_pc_reply_faults_do_not_claim_command_acceptance);
    RUN_TEST(test_adc_latency_surfaces_stale);
    RUN_TEST(test_moisture_capture_provenance);
    return UNITY_END();
}

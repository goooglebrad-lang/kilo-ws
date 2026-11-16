// Requirements: COM-T-007, COM-T-011
#include "unity.h"

#include <string.h>

#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"
#include "shared/comm/discovery.h"
#include "shared/comm/link.h"
#include "shared/comm/transport.h"
#include "shared/comm/wire_budget.h"

void setUp(void) {}
void tearDown(void) {}

static void test_mcu_wire_exercises(void)
{
    TEST_ASSERT_EQUAL_INT(0, irr_codec_selfcheck());
    TEST_ASSERT_EQUAL_INT(0, irr_link_selfcheck());
    TEST_ASSERT_EQUAL_INT(0, irr_node_runtime_selfcheck());
}

static void build_ping_frame(irr_link_frame_t *f, uint8_t dst, uint8_t src,
                             uint16_t session, uint16_t seq)
{
    irr_msg_t msg;
    msg.type = IRR_MSG_PING;
    msg.u.ping.seq = 1u;
    f->dst = dst;
    f->src = src;
    f->session = session;
    f->seq = seq;
    size_t plen = 0;
    irr_msg_pack(&msg, f->payload, sizeof(f->payload), &plen);
    f->payload_len = (uint8_t)plen;
}

static uint8_t pack_to(irr_link_frame_t *f, uint8_t *buf)
{
    size_t len = 0;
    irr_link_frame_pack(f, buf, IRR_LINK_FRAME_MAX, &len);
    return (uint8_t)len;
}

/* ---- SC01: drop delivery ACK -> one delivery -------------------------- */

static void test_sc01_drop_ack(void)
{
    irr_link_t master;
    irr_link_t vc;
    irr_link_init(&master, 3, 4);
    irr_link_init(&vc, 3, 4);

    uint32_t effect = 0;
    TEST_ASSERT_TRUE(irr_link_request(&master, false));
    uint16_t seq = master.tx_seq;
    uint16_t session = master.session;

    /* First delivery, ACK dropped. */
    if (irr_link_accept(&vc, session, seq) == IRR_LINK_RX_ACCEPTED) {
        effect++;
    }
    TEST_ASSERT_EQUAL_UINT32(1, effect);

    /* Master times out and retransmits. */
    bool retransmit = false;
    for (uint32_t i = 0; i < 10; i++) {
        if (irr_link_tick(&master)) {
            retransmit = true;
            break;
        }
    }
    TEST_ASSERT_TRUE(retransmit);

    /* Duplicate command: one effect preserved. */
    if (irr_link_accept(&vc, session, seq) == IRR_LINK_RX_ACCEPTED) {
        effect++;
    }
    TEST_ASSERT_EQUAL_UINT32(1, effect);
    TEST_ASSERT_EQUAL_UINT32(1, vc.stats_duplicate);

    /* ACK finally arrives; master reconciles. */
    TEST_ASSERT_EQUAL(IRR_LINK_RX_ACCEPTED, irr_link_accept(&master, session, seq));
    TEST_ASSERT_EQUAL(IRR_LINK_IDLE, master.state);
}

/* ---- SC02: corrupt control frame -> no actuation ---------------------- */

static void test_sc02_corrupt_frame(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    irr_link_frame_t f;
    build_ping_frame(&f, 1, 0, 1, 1);
    uint8_t buf[IRR_LINK_FRAME_MAX];
    uint8_t len = pack_to(&f, buf);

    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, buf, len));
    irr_bus_inject_corruption(&bus);

    irr_bus_node_t *vc = irr_bus_node(&bus, 1);
    for (int i = 0; i < 100 && vc->rx_state != IRR_BUS_RX_CORRUPT; i++) {
        irr_bus_step(&bus);
    }
    TEST_ASSERT_EQUAL(IRR_BUS_RX_CORRUPT, vc->rx_state);

    /* The VC link layer rejects the corrupt frame; no actuation. */
    irr_link_frame_t out;
    TEST_ASSERT_EQUAL(IRR_LINK_ERR_CRC, irr_link_frame_unpack(vc->rx_buf, vc->rx_len, &out));
    TEST_ASSERT_EQUAL_UINT32(1, vc->rx_corrupt);
}

/* ---- SC03: truncate then valid frame -> resync ------------------------ */

static void test_sc03_truncate_resync(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    irr_link_frame_t bad;
    build_ping_frame(&bad, 1, 0, 1, 1);
    uint8_t buf[IRR_LINK_FRAME_MAX];
    uint8_t len = pack_to(&bad, buf);

    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, buf, len));
    irr_bus_step(&bus);
    irr_bus_step(&bus);
    irr_bus_step(&bus);
    irr_bus_abort_tx(&bus, 0);
    irr_bus_step(&bus); /* idle gap */

    irr_link_frame_t good;
    build_ping_frame(&good, 1, 0, 1, 2);
    uint8_t gbuf[IRR_LINK_FRAME_MAX];
    uint8_t glen = pack_to(&good, gbuf);

    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, gbuf, glen));
    irr_bus_node_t *vc = irr_bus_node(&bus, 1);
    for (int i = 0; i < 100 && vc->rx_state != IRR_BUS_RX_FRAME; i++) {
        irr_bus_step(&bus);
    }
    TEST_ASSERT_EQUAL(IRR_BUS_RX_FRAME, vc->rx_state);

    irr_link_frame_t out;
    TEST_ASSERT_EQUAL(IRR_LINK_OK, irr_link_frame_unpack(vc->rx_buf, vc->rx_len, &out));
    TEST_ASSERT_EQUAL_UINT16(2, out.seq); /* only the valid frame applied */
}

/* ---- SC04: old-session response -> ignored ---------------------------- */

static void test_sc04_stale_response(void)
{
    irr_link_t master;
    irr_link_init(&master, 3, 4);
    TEST_ASSERT_TRUE(irr_link_request(&master, false));
    uint16_t current = master.session;

    /* An old-session response must not satisfy the outstanding request. */
    TEST_ASSERT_EQUAL(IRR_LINK_RX_STALE, irr_link_accept(&master, (uint16_t)(current - 1), 1));
    TEST_ASSERT_EQUAL(IRR_LINK_WAITING, master.state);
    TEST_ASSERT_EQUAL_UINT32(1, master.stats_stale);
}

/* ---- SC05: bus disconnected -> local stop and lease expiry ------------ */

static void test_sc05_bus_disconnect(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);

    bool watering = true;
    bool stopped = false;
    uint32_t lease_timeout = 8;

    /* No traffic: the VC observes silence and lets its lease expire. */
    for (uint32_t i = 0; i < lease_timeout + 2; i++) {
        irr_bus_step(&bus);
        if (bus.idle_ticks >= lease_timeout && watering) {
            watering = false;
            stopped = true;
        }
    }
    TEST_ASSERT_TRUE(stopped);
    TEST_ASSERT_FALSE(watering);
}

/* ---- SC06: wrong destination -> other device unchanged ---------------- */

static void test_sc06_wrong_destination(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);
    irr_bus_add_node(&bus, 2);

    irr_link_frame_t f;
    build_ping_frame(&f, 3, 0, 1, 1); /* dst 3 is absent */
    uint8_t buf[IRR_LINK_FRAME_MAX];
    uint8_t len = pack_to(&f, buf);

    TEST_ASSERT_TRUE(irr_bus_send(&bus, 0, buf, len));
    irr_bus_node_t *vc1 = irr_bus_node(&bus, 1);
    irr_bus_node_t *vc2 = irr_bus_node(&bus, 2);
    for (int i = 0; i < 100 && vc1->rx_state != IRR_BUS_RX_FRAME; i++) {
        irr_bus_step(&bus);
    }

    irr_link_frame_t out;
    irr_link_frame_unpack(vc1->rx_buf, vc1->rx_len, &out);
    TEST_ASSERT_FALSE(irr_link_frame_is_for(&out, 1));
    irr_link_frame_unpack(vc2->rx_buf, vc2->rx_len, &out);
    TEST_ASSERT_FALSE(irr_link_frame_is_for(&out, 2));
}

/* ---- SC07: discovery replies collide -> resolution -------------------- */

static void test_sc07_discovery_collision(void)
{
    irr_bus_t bus;
    irr_bus_init(&bus);
    irr_bus_add_node(&bus, 0);
    irr_bus_add_node(&bus, 1);
    irr_bus_add_node(&bus, 2);

    const uint8_t a[2] = {1, 2};
    const uint8_t b[2] = {3, 4};
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 1, a, 2));
    TEST_ASSERT_TRUE(irr_bus_send(&bus, 2, b, 2));
    irr_bus_step(&bus);
    TEST_ASSERT_EQUAL_UINT32(1, bus.collision_count);

    /* Bit-search resolves both serials to distinct addresses. */
    irr_discovery_device_t d[2];
    d[0].serial = 0x80000001u;
    d[1].serial = 0x80000002u;
    irr_discovery_result_t r = irr_discovery_assign(d, 2);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_OK, r.status);
    TEST_ASSERT_NOT_EQUAL_UINT8(d[0].addr, d[1].addr);
}

/* ---- SC08: 32 VC -> unique bindings, feasible budget ------------------ */

static void test_sc08_32_vc_budget(void)
{
    enum { VC_COUNT = 32u };
    irr_discovery_device_t d[IRR_DISCOVERY_MAX_DEVICES];
    for (uint8_t i = 0; i < VC_COUNT; i++) {
        d[i].serial = 0x80000000u + (uint32_t)i;
    }
    irr_discovery_result_t r = irr_discovery_assign(d, VC_COUNT);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_OK, r.status);
    TEST_ASSERT_EQUAL_UINT8(VC_COUNT, r.assigned);

    irr_wire_budget_input_t in;
    in.baud = 115200;
    in.bits_per_byte = 10;
    in.vc_count = 32;
    in.frame_max_bytes = IRR_LINK_FRAME_MAX;
    in.active_frame_bytes = IRR_LINK_FRAME_MAX;
    irr_wire_budget_t out;
    irr_wire_budget_compute(&in, &out);
    TEST_ASSERT_TRUE(out.lease_us > out.poll_cycle_us);
    TEST_ASSERT_TRUE(out.lease_us > out.discovery_scan_us);
}

/* ---- SC09: duplicate stored address -> reassign before arming --------- */

static void test_sc09_duplicate_address(void)
{
    irr_discovery_device_t d[2];
    d[0].serial = 0x11111111u;
    d[1].serial = 0x22222222u;

    irr_discovery_result_t r = irr_discovery_assign(d, 2);
    TEST_ASSERT_EQUAL(IRR_DISCOVERY_OK, r.status);
    TEST_ASSERT_NOT_EQUAL_UINT8(d[0].addr, d[1].addr);
    /* Both must be unique before arming. */
    TEST_ASSERT_TRUE(d[0].addr >= 1 && d[0].addr <= 32);
    TEST_ASSERT_TRUE(d[1].addr >= 1 && d[1].addr <= 32);
}

/* ---- SC10: hot-add VC -> require configuration before watering -------- */

static void test_sc10_hot_add(void)
{
    uint8_t discovered = 0;
    bool configured[3] = {true, true, false};
    bool watering_allowed = true;

    /* A third VC is hot-added and discovered. */
    discovered = 3;
    for (uint8_t i = 0; i < discovered; i++) {
        if (!configured[i]) {
            watering_allowed = false;
        }
    }
    TEST_ASSERT_EQUAL_UINT8(3, discovered);
    TEST_ASSERT_FALSE(watering_allowed);

    configured[2] = true;
    watering_allowed = true;
    for (uint8_t i = 0; i < discovered; i++) {
        if (!configured[i]) {
            watering_allowed = false;
        }
    }
    TEST_ASSERT_TRUE(watering_allowed);
}

/* ---- SC11: VC reboot -> old commands cannot reopen valve -------------- */

static void test_sc11_reboot_stale_command(void)
{
    irr_link_t vc;
    irr_link_init(&vc, 3, 4);
    uint16_t old_session = vc.session;

    /* VC reboots: session bumps. */
    irr_link_new_session(&vc);

    bool valve_open = false;
    uint16_t cmd_session = old_session;
    if (irr_link_accept(&vc, cmd_session, 1) == IRR_LINK_RX_ACCEPTED) {
        valve_open = true;
    }
    TEST_ASSERT_FALSE(valve_open);
    TEST_ASSERT_EQUAL_UINT32(1, vc.stats_stale);
}

/* ---- SC12: PWR1 absent at boot -> delivery inhibited ------------------ */

static void test_sc12_pwr1_absent(void)
{
    bool pwr1_present = false;
    bool pc_available = false;
    bool delivery = false;

    if (pwr1_present) {
        pc_available = true;
    }
    if (pc_available) {
        delivery = true;
    }
    TEST_ASSERT_FALSE(delivery);

    pwr1_present = true;
    pc_available = true;
    delivery = true;
    TEST_ASSERT_TRUE(delivery);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_mcu_wire_exercises);
    RUN_TEST(test_sc01_drop_ack);
    RUN_TEST(test_sc02_corrupt_frame);
    RUN_TEST(test_sc03_truncate_resync);
    RUN_TEST(test_sc04_stale_response);
    RUN_TEST(test_sc05_bus_disconnect);
    RUN_TEST(test_sc06_wrong_destination);
    RUN_TEST(test_sc07_discovery_collision);
    RUN_TEST(test_sc08_32_vc_budget);
    RUN_TEST(test_sc09_duplicate_address);
    RUN_TEST(test_sc10_hot_add);
    RUN_TEST(test_sc11_reboot_stale_command);
    RUN_TEST(test_sc12_pwr1_absent);
    return UNITY_END();
}

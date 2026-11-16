// Requirements: COM-T-008
#include "unity.h"

#include <string.h>

#include "controllers/vc/vc_controller.h"
#include "controllers/vc/vc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/transport.h"

#define N_VCS 4
#define BYTE_US 100

static irr_bus_t bus;
static irr_master_t master;
static irr_byte_link_t master_link;
static irr_bus_byte_link_ctx_t master_link_ctx;

static irr_node_t node[N_VCS];
static irr_byte_link_t node_link[N_VCS];
static irr_bus_byte_link_ctx_t node_link_ctx[N_VCS];
static irr_vc_t vc[N_VCS];
static irr_vc_node_ctx_t vc_ctx[N_VCS];
static irr_vc_outputs_t vc_out[N_VCS];
static irr_time_us now_us;

static irr_msg_t got;
static irr_master_rx_meta_t got_meta;
static irr_link_addr_t expected_status_src;
static bool got_pending;

void setUp(void)
{
    int i;

    memset(&bus, 0, sizeof(bus));
    irr_bus_init(&bus);
    (void)irr_bus_add_node(&bus, IRR_LINK_ADDR_MASTER);

    irr_bus_byte_link_init(&master_link, &master_link_ctx, &bus,
                           IRR_LINK_ADDR_MASTER);
    irr_master_init(&master, &master_link, IRR_LINK_ADDR_MASTER);

    for (i = 0; i < N_VCS; i++) {
        uint8_t addr = (uint8_t)(i + 1);
        irr_vc_config_t cfg;

        (void)irr_bus_add_node(&bus, addr);

        irr_vc_config_default(&cfg);
        irr_vc_init(&vc[i], &cfg);
        irr_vc_boot(&vc[i], addr, 0u);

        memset(&vc_ctx[i], 0, sizeof(vc_ctx[i]));
        vc_ctx[i].core = &vc[i];
        vc_ctx[i].serial = (uint32_t)(i + 1);
        vc_ctx[i].lease_us = 1000000u;

        irr_bus_byte_link_init(&node_link[i], &node_link_ctx[i], &bus, addr);
        irr_node_init(&node[i], &node_link[i], addr, irr_vc_node_apply,
                      &vc_ctx[i]);

        memset(&vc_out[i], 0, sizeof(vc_out[i]));
    }

    memset(&got, 0, sizeof(got));
    memset(&got_meta, 0, sizeof(got_meta));
    expected_status_src = 2u;
    got_pending = false;
    now_us = 0;
}

void tearDown(void) {}

static void step_vc(int i)
{
    bool energized = (vc[i].state == IRR_VC_STATE_OPENING ||
                      vc[i].state == IRR_VC_STATE_OPEN);
    irr_vc_inputs_t in;

    memset(&in, 0, sizeof(in));
    in.feedback_supported = true;
    in.open_feedback = energized;
    in.closed_feedback = !energized;
    in.coil_current_ma.value = energized ? 200 : 0;
    in.coil_current_ma.quality = IRR_QUALITY_VALID;
    in.coil_current_ma.timestamp_us = now_us;
    in.coil_ok = true;
    in.supply_mv.value = 5000;
    in.supply_mv.quality = IRR_QUALITY_VALID;
    in.supply_mv.timestamp_us = now_us;
    in.supply_ok = true;
    in.now_us = now_us;
    irr_vc_step(&vc[i], &in, &vc_out[i]);
}

static void beat(void)
{
    int i;
    irr_msg_t m;
    irr_bus_step(&bus);
    if (irr_master_receive_meta(&master, &m, &got_meta)) {
        got = m;
        got_pending = true;
    }
    for (i = 0; i < N_VCS; i++) {
        irr_node_tick(&node[i], now_us);
        step_vc(i);
    }
    now_us += BYTE_US;
}

static bool master_received(irr_msg_type_t type)
{
    if (got_pending && got.type == type) {
        TEST_ASSERT_EQUAL_UINT8(IRR_LINK_ADDR_MASTER, got_meta.dst);
        TEST_ASSERT_EQUAL_UINT16(master.session, got_meta.session);
        TEST_ASSERT_EQUAL_UINT16(master.tx_seq, got_meta.seq);
        got_pending = false;
        return true;
    }
    return false;
}

static void drive_until(bool (*done)(void), int max_beats)
{
    int i;
    for (i = 0; i < max_beats; i++) {
        beat();
        if (done()) {
            /* TX completion is not the idle beat separating bus frames. */
            beat();
            return;
        }
    }
    TEST_FAIL_MESSAGE("drive_until: predicate never satisfied");
}

static bool vc2_open(void)
{
    return vc_out[1].valve_open && vc[1].state == IRR_VC_STATE_OPEN &&
           !node[1].pending && irr_bus_idle(&bus);
}

static bool vc2_closed(void)
{
    return !vc_out[1].valve_open && vc[1].state == IRR_VC_STATE_IDLE &&
           !node[1].pending && irr_bus_idle(&bus);
}

static bool status_ack_received(void)
{
    if (!master_received(IRR_MSG_STATUS_ACK)) {
        return false;
    }
    TEST_ASSERT_EQUAL_UINT8(expected_status_src, got_meta.src);
    return true;
}

static bool telemetry_received(void)
{
    if (!master_received(IRR_MSG_TELEMETRY)) {
        return false;
    }
    TEST_ASSERT_EQUAL_UINT8(1u, got_meta.src);
    return true;
}

static void rebind_cb(void *ctx, irr_link_addr_t new_addr)
{
    irr_bus_byte_link_rebind((irr_bus_byte_link_ctx_t *)ctx,
                             (uint8_t)new_addr);
}

static bool set_address_ack_received(void)
{
    if (!master_received(IRR_MSG_SET_ADDRESS_ACK)) {
        return false;
    }
    TEST_ASSERT_EQUAL_UINT8(9u, got_meta.src);
    return true;
}

static void assert_command_result(irr_msg_type_t command)
{
    TEST_ASSERT_TRUE(master_received(IRR_MSG_COMMAND_RESULT));
    TEST_ASSERT_EQUAL_UINT8(2u, got_meta.src);
    TEST_ASSERT_EQUAL_UINT8(command, got.u.command_result.command);
    TEST_ASSERT_EQUAL_UINT64(1u, got.u.command_result.operation_id);
    TEST_ASSERT_EQUAL_UINT8(IRR_COMMAND_RESULT_APPLIED, got.u.command_result.result);
}

static bool send_valve_command(uint8_t addr, irr_msg_type_t type)
{
    irr_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.type = type;
    if (type == IRR_MSG_OPEN) {
        msg.u.vc_open.operation_id = 1u;
        msg.u.vc_open.lease_us = 1000000u;
        msg.u.vc_open.max_total_us = 1000000u;
    } else {
        msg.u.vc_close.operation_id = 1u;
    }
    return irr_master_send_msg(&master, addr, &msg);
}

static void test_open_only_addresses_target(void)
{
    TEST_ASSERT_TRUE(send_valve_command(2u, IRR_MSG_OPEN));
    drive_until(vc2_open, 1000);
    assert_command_result(IRR_MSG_OPEN);

    TEST_ASSERT_TRUE(vc_out[1].valve_open);
    TEST_ASSERT_FALSE(vc_out[0].valve_open);
    TEST_ASSERT_FALSE(vc_out[2].valve_open);
    TEST_ASSERT_FALSE(vc_out[3].valve_open);
}

static void test_status_and_close(void)
{
    TEST_ASSERT_TRUE(send_valve_command(2u, IRR_MSG_OPEN));
    drive_until(vc2_open, 1000);
    assert_command_result(IRR_MSG_OPEN);

    TEST_ASSERT_TRUE(irr_master_send(&master, 2u, IRR_MSG_STATUS));
    drive_until(status_ack_received, 1000);
    TEST_ASSERT_TRUE(got.u.status_ack.open);

    TEST_ASSERT_TRUE(send_valve_command(2u, IRR_MSG_CLOSE));
    drive_until(vc2_closed, 1000);
    assert_command_result(IRR_MSG_CLOSE);

    TEST_ASSERT_TRUE(irr_master_send(&master, 2u, IRR_MSG_STATUS));
    drive_until(status_ack_received, 1000);
    TEST_ASSERT_FALSE(got.u.status_ack.open);
    TEST_ASSERT_EQUAL_UINT32(4u, node[1].tx_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, node[1].parser.errors);
    TEST_ASSERT_EQUAL_UINT32(0u, master.parser.errors);
    TEST_ASSERT_EQUAL_UINT32(0u, bus.collision_count);
}

static void test_corrupt_frame_resyncs(void)
{
    /* Corrupt the next byte slot, then send STATUS: the VC must discard the
     * frame (CRC) and stay idle; a clean retry then answers normally. */
    irr_bus_inject_corruption(&bus);
    TEST_ASSERT_TRUE(irr_master_send(&master, 2u, IRR_MSG_STATUS));

    /* Drain the corrupt exchange; no clean STATUS_ACK is expected. */
    int i;
    for (i = 0; i < 200; i++) {
        beat();
    }

    TEST_ASSERT_TRUE(irr_master_send(&master, 2u, IRR_MSG_STATUS));
    drive_until(status_ack_received, 1000);
    TEST_ASSERT_FALSE(got.u.status_ack.open);
}

static void test_telemetry_response(void)
{
    vc_ctx[0].moisture_pct = 30;
    vc_ctx[0].moisture_valid = true;

    TEST_ASSERT_TRUE(irr_master_send(&master, 1u, IRR_MSG_TELEMETRY));
    drive_until(telemetry_received, 1000);

    TEST_ASSERT_EQUAL_UINT32(1u, got.u.telemetry.device_id);
    TEST_ASSERT_EQUAL_INT(300, got.u.telemetry.value); /* 30% -> permille */
    TEST_ASSERT_EQUAL_INT((int)IRR_QUALITY_VALID, got.u.telemetry.quality);
}

static void test_set_address_rebinds(void)
{
    irr_msg_t m;

    (void)irr_bus_add_node(&bus, 9u); /* new slot */
    irr_node_set_rebind(&node[0], rebind_cb, &node_link_ctx[0]);

    memset(&m, 0, sizeof(m));
    m.type = IRR_MSG_SET_ADDRESS;
    m.u.set_address.address = 9u;
    TEST_ASSERT_TRUE(irr_master_send_msg(&master, 1u, &m));
    drive_until(set_address_ack_received, 1000);

    TEST_ASSERT_EQUAL_UINT8(9u, got.u.set_address_ack.address);
    TEST_ASSERT_EQUAL_UINT8(9u, node[0].addr);

    /* The node now answers STATUS at its new address. */
    expected_status_src = 9u;
    TEST_ASSERT_TRUE(irr_master_send(&master, 9u, IRR_MSG_STATUS));
    drive_until(status_ack_received, 1000);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_open_only_addresses_target);
    RUN_TEST(test_status_and_close);
    RUN_TEST(test_corrupt_frame_resyncs);
    RUN_TEST(test_telemetry_response);
    RUN_TEST(test_set_address_rebinds);
    return UNITY_END();
}

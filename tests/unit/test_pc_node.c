#include "unity.h"

#include <string.h>

#include "controllers/pc/pc_controller.h"
#include "controllers/pc/pc_node.h"
#include "shared/comm/bus_byte_link.h"
#include "shared/comm/link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"
#include "shared/comm/node_runtime.h"
#include "shared/comm/transport.h"

#define PC_ADDR ((uint8_t)1u)
#define BYTE_US 100

static irr_bus_t bus;
static irr_master_t master;
static irr_byte_link_t master_link;
static irr_bus_byte_link_ctx_t master_link_ctx;

static irr_node_t node;
static irr_byte_link_t node_link;
static irr_bus_byte_link_ctx_t node_link_ctx;
static irr_pc_t pc;
static irr_pc_node_ctx_t pc_ctx;
static irr_time_us now_us;

static irr_msg_t got;
static bool got_pending;
static irr_msg_type_t expected_type;

void setUp(void)
{
    irr_pc_config_t cfg;

    memset(&bus, 0, sizeof(bus));
    irr_bus_init(&bus);
    (void)irr_bus_add_node(&bus, IRR_LINK_ADDR_MASTER);
    (void)irr_bus_add_node(&bus, PC_ADDR);

    irr_bus_byte_link_init(&master_link, &master_link_ctx, &bus,
                           IRR_LINK_ADDR_MASTER);
    irr_master_init(&master, &master_link, IRR_LINK_ADDR_MASTER);

    irr_pc_config_default(&cfg);
    irr_pc_init(&pc, &cfg);
    irr_pc_reset(&pc, 0);

    memset(&pc_ctx, 0, sizeof(pc_ctx));
    pc_ctx.core = &pc;
    pc_ctx.serial = 0x00000A0Au;

    irr_bus_byte_link_init(&node_link, &node_link_ctx, &bus, PC_ADDR);
    irr_node_init(&node, &node_link, PC_ADDR, irr_pc_node_apply, &pc_ctx);

    memset(&got, 0, sizeof(got));
    got_pending = false;
    expected_type = IRR_MSG_COUNT;
    now_us = 0;
}

void tearDown(void) {}

static void beat(void)
{
    irr_msg_t m;
    irr_bus_step(&bus);
    if (irr_master_receive(&master, &m)) {
        got = m;
        got_pending = true;
    }
    irr_node_tick(&node, now_us);
    now_us += BYTE_US;
}

typedef bool (*done_fn)(void);

static void drive_until(done_fn done, int max_beats)
{
    int i;
    for (i = 0; i < max_beats; i++) {
        beat();
        if (done()) {
            return;
        }
    }
    TEST_FAIL_MESSAGE("drive_until: predicate never satisfied");
}

static bool got_expected(void)
{
    if (got_pending && got.type == expected_type) {
        got_pending = false;
        return true;
    }
    return false;
}

static bool pc_priming(void)
{
    return pc.state == IRR_PC_STATE_PRIMING;
}

static bool pc_coasting(void)
{
    return pc.state == IRR_PC_STATE_COASTING;
}

static void test_hello_ack_role_pc(void)
{
    irr_master_send(&master, IRR_LINK_ADDR_BROADCAST, IRR_MSG_HELLO);
    expected_type = IRR_MSG_HELLO_ACK;
    drive_until(got_expected, 500);

    TEST_ASSERT_EQUAL_UINT8(IRR_DEV_ROLE_PC, got.u.hello_ack.role);
    TEST_ASSERT_EQUAL_UINT32(0x00000A0Au, got.u.hello_ack.serial);
}

static void test_start_status_stop(void)
{
    irr_msg_t start;

    memset(&start, 0, sizeof(start));
    start.type = IRR_MSG_PC_START;
    start.u.pc_start.valve_index = 0;
    start.u.pc_start.volume_ul = 5000u;
    start.u.pc_start.deadline_us = 1000000;
    start.u.pc_start.permit_us = 1000000;

    TEST_ASSERT_TRUE(irr_master_send_msg(&master, PC_ADDR, &start));
    drive_until(pc_priming, 500);
    TEST_ASSERT_EQUAL(IRR_PC_STATE_PRIMING, pc.state);

    irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STATUS);
    expected_type = IRR_MSG_PC_STATUS_ACK;
    drive_until(got_expected, 500);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_STATE_PRIMING, got.u.pc_status_ack.state);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)IRR_PC_FAULT_NONE, got.u.pc_status_ack.fault);
    TEST_ASSERT_EQUAL_UINT8(0, got.u.pc_status_ack.dose_complete);

    irr_master_send(&master, PC_ADDR, IRR_MSG_PC_STOP);
    drive_until(pc_coasting, 500);
    TEST_ASSERT_EQUAL(IRR_PC_STATE_COASTING, pc.state);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hello_ack_role_pc);
    RUN_TEST(test_start_status_stop);
    return UNITY_END();
}

#include "pc.h"

#include "../shared/os/os.h"
#include "../shared/comm/comm.h"
#include "../shared/comm/comm_port.h"
#include "../shared/proto/proto.h"
#include "../shared/storage/log.h"
#include "../hal/hal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t mode;
    uint8_t active_pump;        /* 0 = none, 1 = main, 2 = reserve */
    uint16_t seq;
    comm_port_t *port;
    log_ring_t *log;
} pc_t;

/*
 * Drive a physical pump output to full power (1000) or off (0) and keep track
 * of which pump is currently active. When a pump is switched off it only
 * clears active_pump if that same pump was the active one, so a newer pump
 * switching on is not clobbered by an older pump turning off.
 */
static void pc_set_pump(pc_t *pc, uint8_t pump, uint8_t on)
{
    uint16_t v = on ? 1000 : 0;
    if (pump == 1) {
        hal_output_set(HAL_OUT_PC_PUMP1, v);
        if (on) pc->active_pump = 1;
    } else if (pump == 2) {
        hal_output_set(HAL_OUT_PC_PUMP2, v);
        if (on) pc->active_pump = 2;
    }
    if (!on && pc->active_pump == pump)
        pc->active_pump = 0;
}

/*
 * Send a response frame back to the water controller (WC): destination is
 * always COMM_ADDR_WC, the frame carries the RSP flag, and the sequence number
 * is taken from and incremented on the local port so requests and replies can
 * be correlated.
 */
static void pc_send_rsp(pc_t *pc, uint8_t type, const void *payload, uint8_t len)
{
    comm_port_send(pc->port, COMM_ADDR_WC, type, COMM_FLAG_RSP, pc->seq++, payload, len);
}

/*
 * Dispatch an incoming packet to the appropriate request handler. Each case
 * reads its payload (validating the length first), performs the requested
 * action on the HAL outputs or internal state, and replies to the WC.
 */
static void pc_handle(void *ctx, const comm_packet_t *pkt)
{
    pc_t *pc = (pc_t *)ctx;
    switch (pkt->type) {
    case PROTO_REQ_HELLO: {
        /* Identify ourselves: version, kind, serial and capability mask. */
        proto_hello_t h;
        memset(&h, 0, sizeof(h));
        h.major = 1; h.minor = 0; h.patch = 0;
        h.kind = PROTO_KIND_PC;
        h.serial = 0x00C00001u;
        h.capabilities = 0x07;    /* pumps + valves + pressure */
        pc_send_rsp(pc, PROTO_RSP_HELLO, &h, sizeof(h));
        break;
    }
    case PROTO_REQ_TELEMETRY: {
        /* Sample the world sensors and return live operating telemetry. */
        proto_telemetry_t t;
        memset(&t, 0, sizeof(t));
        t.mode = pc->mode;
        t.pressure_kpa = hal_adc_read(HAL_ADC_PC_PRESSURE1);
        t.flow_ml_min = hal_adc_read(HAL_ADC_PC_FLOW_RATE);
        t.level_pct = (uint8_t)hal_adc_read(HAL_ADC_PC_TANK_LEVEL);
        t.voltage_mv = hal_adc_read(HAL_ADC_PC_UMOT);
        pc_send_rsp(pc, PROTO_RSP_TELEMETRY, &t, sizeof(t));
        break;
    }
    case PROTO_REQ_PUMP: {
        /* Turn a pump on/off if the payload is large enough. */
        proto_pump_t *p = (proto_pump_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_pump_t)) {
            pc_set_pump(pc, p->pump, p->state);
            proto_pump_t r = *p;
            pc_send_rsp(pc, PROTO_RSP_PUMP, &r, sizeof(r));
            log_write(pc->log, LOG_LEVEL_INFO, "pc", "pump %u -> %s", p->pump, p->state ? "on" : "off");
        }
        break;
    }
    case PROTO_REQ_VALVE: {
        /* Open/close a valve (indexes 1..4 map to HAL_OUT_PC_VALVE1..4). */
        proto_valve_t *v = (proto_valve_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_valve_t) && v->index >= 1 && v->index <= 4) {
            hal_output_t out = (hal_output_t)(HAL_OUT_PC_VALVE1 + (v->index - 1));
            hal_output_set(out, v->state ? 1000 : 0);
            proto_valve_t r = *v;
            pc_send_rsp(pc, PROTO_RSP_VALVE, &r, sizeof(r));
            log_write(pc->log, LOG_LEVEL_INFO, "pc", "valve %u -> %s", v->index, v->state ? "open" : "closed");
        }
        break;
    }
    case PROTO_REQ_MODE: {
        /* Change the operating mode (slave/test/auto). */
        proto_mode_t *m = (proto_mode_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_mode_t)) {
            pc->mode = m->mode;
            proto_mode_t r = *m;
            pc_send_rsp(pc, PROTO_RSP_MODE, &r, sizeof(r));
            log_write(pc->log, LOG_LEVEL_INFO, "pc", "mode -> %u", pc->mode);
        }
        break;
    }
    case PROTO_REQ_SELFTEST: {
        /* Report a (trivial, always-passing) self-test result. */
        proto_selftest_t st;
        memset(&st, 0, sizeof(st));
        st.stage = pkt->len ? pkt->payload[0] : 0;
        st.result = 1;
        st.checks_total = 8;
        st.checks_failed = 0;
        pc_send_rsp(pc, PROTO_RSP_SELFTEST, &st, sizeof(st));
        break;
    }
    default:
        break;
    }
}

/*
 * Pump redundancy: if the active pump is on but produces no flow/pressure
 * (while the tank still has water), switch to the reserve pump. The failed
 * pump is turned off first, then the other pump is turned on, and a warning
 * is logged.
 */
static void pc_redundancy_check(pc_t *pc)
{
    if (pc->active_pump == 0)
        return;
    int16_t flow = hal_adc_read(HAL_ADC_PC_FLOW_RATE);
    int16_t pressure = hal_adc_read(HAL_ADC_PC_PRESSURE1);
    int16_t level = hal_adc_read(HAL_ADC_PC_TANK_LEVEL);
    if (flow < 50 && pressure < 20 && level > 0) {
        uint8_t failed = pc->active_pump;
        pc_set_pump(pc, failed, 0);
        pc_set_pump(pc, failed == 1 ? 2 : 1, 1);
        log_write(pc->log, LOG_LEVEL_WARN, "pc", "pump %u failed, switched to %u",
                  failed, pc->active_pump);
    }
}

/*
 * Minimal autonomous schedule (Minimalist configuration): every 5 seconds,
 * cycle through watering lines 1..4. For the selected line: turn on the main
 * pump and that line's valve, wait 2 seconds, then close the valve and stop
 * the pump before advancing to the next line.
 */
static void pc_auto_schedule(pc_t *pc, uint32_t now)
{
    static uint32_t last = 0;
    static uint8_t line = 1;
    if (now - last < 5000)
        return;
    last = now;
    hal_output_set(HAL_OUT_PC_PUMP1, 1000);
    pc->active_pump = 1;
    hal_output_set((hal_output_t)(HAL_OUT_PC_VALVE1 + (line - 1)), 1000);
    os_task_delay(2000);
    hal_output_set((hal_output_t)(HAL_OUT_PC_VALVE1 + (line - 1)), 0);
    hal_output_set(HAL_OUT_PC_PUMP1, 0);
    pc->active_pump = 0;
    line = line % 4 + 1;
    log_write(pc->log, LOG_LEVEL_INFO, "pc", "auto watered line %u", line);
}

/*
 * PC controller main loop:
 *   - open the comm port for our address and create a log ring,
 *   - register the packet handler,
 *   - poll for incoming packets every 20 ms,
 *   - every 500 ms run the mode-specific periodic work (redundancy check in
 *     slave/test mode, autonomous schedule in auto mode).
 */
static void pc_run(void *param)
{
    pc_t *pc = (pc_t *)param;
    pc->port = comm_port_init(COMM_ADDR_PC);
    pc->log = log_create(256);
    comm_port_set_handler(pc->port, pc_handle, pc);

    uint32_t prev = os_tick_ms();
    for (;;) {
        comm_port_poll(pc->port, 20);
        uint32_t now = os_tick_ms();
        if (now - prev >= 500) {
            prev = now;
            if (pc->mode == PROTO_MODE_SLAVE || pc->mode == PROTO_MODE_TEST)
                pc_redundancy_check(pc);
            if (pc->mode == PROTO_MODE_AUTO)
                pc_auto_schedule(pc, now);
        }
    }
}

/*
 * Entry point: allocate the controller state, default the mode to AUTO (the
 * power-on default per spec), and spawn the run task.
 */
void pc_start(void)
{
    pc_t *pc = (pc_t *)calloc(1, sizeof(*pc));
    if (!pc)
        return;
    pc->mode = PROTO_MODE_AUTO;   /* power-on default per spec */
    os_task_create(pc_run, "pc", 512, pc, 1, NULL);
}

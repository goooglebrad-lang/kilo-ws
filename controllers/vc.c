#include "vc.h"

#include "../shared/os/os.h"
#include "../shared/comm/comm.h"
#include "../shared/comm/comm_port.h"
#include "../shared/proto/proto.h"
#include "../hal/hal.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    uint8_t index;
    uint8_t addr;
    uint32_t serial;
    uint16_t seq;
    comm_port_t *port;
} vc_t;

static void vc_send_rsp(vc_t *v, uint8_t type, const void *payload, uint8_t len)
{
    comm_port_send(v->port, COMM_ADDR_WC, type, COMM_FLAG_RSP, v->seq++, payload, len);
}

static void vc_handle(void *ctx, const comm_packet_t *pkt)
{
    vc_t *v = (vc_t *)ctx;
    switch (pkt->type) {
    case PROTO_REQ_HELLO: {
        proto_hello_t h;
        memset(&h, 0, sizeof(h));
        h.major = 1; h.minor = 0; h.patch = 0;
        h.kind = PROTO_KIND_VC;
        h.serial = v->serial;
        h.capabilities = 0x01;   /* has soil sensor */
        vc_send_rsp(v, PROTO_RSP_HELLO, &h, sizeof(h));
        break;
    }
    case PROTO_REQ_TELEMETRY: {
        proto_telemetry_t t;
        memset(&t, 0, sizeof(t));
        t.mode = PROTO_MODE_SLAVE;
        t.soil_moist_pct = hal_adc_read_indexed(HAL_ADC_VC_SOIL_MOIST, v->index);
        t.light_lux = hal_adc_read(HAL_ADC_VC_LIGHT);
        t.temp_c_x10 = hal_adc_read(HAL_ADC_VC_TEMP);
        t.voltage_mv = hal_adc_read(HAL_ADC_VC_VALVE_V);
        vc_send_rsp(v, PROTO_RSP_TELEMETRY, &t, sizeof(t));
        break;
    }
    case PROTO_REQ_VALVE: {
        proto_valve_t *val = (proto_valve_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_valve_t)) {
            hal_output_set_indexed(HAL_OUT_VC_VALVE, v->index, val->state ? 1000 : 0);
            proto_valve_t r;
            memset(&r, 0, sizeof(r));
            r.index = v->index;
            r.state = val->state;
            vc_send_rsp(v, PROTO_RSP_VALVE, &r, sizeof(r));
        }
        break;
    }
    case PROTO_REQ_SELFTEST: {
        proto_selftest_t st;
        memset(&st, 0, sizeof(st));
        st.stage = pkt->len ? pkt->payload[0] : 0;
        st.result = 1;            /* VC self-test passes in nominal sim */
        st.checks_total = 6;
        st.checks_failed = 0;
        vc_send_rsp(v, PROTO_RSP_SELFTEST, &st, sizeof(st));
        break;
    }
    default:
        break;
    }
}

static void vc_run(void *param)
{
    vc_t *v = (vc_t *)param;
    v->port = comm_port_init(v->addr);
    comm_port_set_handler(v->port, vc_handle, v);

    for (;;)
        comm_port_poll(v->port, 20);
}

void vc_start(uint8_t index)
{
    vc_t *v = (vc_t *)calloc(1, sizeof(*v));
    if (!v)
        return;
    v->index = index;
    v->addr = (uint8_t)(COMM_VC_ADDR_BASE + index);
    v->serial = 0x0000C000u | (uint32_t)index;
    os_task_create(vc_run, "vc", 512, v, 1, NULL);
}

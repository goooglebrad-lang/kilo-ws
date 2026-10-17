#include "wc.h"

#include "../shared/os/os.h"
#include "../shared/comm/comm.h"
#include "../shared/comm/comm_port.h"
#include "../shared/proto/proto.h"
#include "../shared/storage/log.h"
#include "../shared/storage/data.h"
#include "../hal/hal.h"

#ifdef HAL_HOST
#include "../webui/webui.h"
#endif

#include <stdlib.h>
#include <string.h>

/* Watering policy */
#define WC_SOIL_THRESHOLD_X10   400      /* 40.0% - start watering below this */
#define WC_SOIL_TARGET_X10      600      /* 60.0% - stop watering at this */
#define WC_WATERING_MAX_MS      15000    /* safety cap */
#define WC_TELE_PERIOD_MS       500
#define WC_HELLO_PERIOD_MS      5000
#define WC_PRESENCE_TIMEOUT_MS  10000

typedef struct {
    comm_port_t *port;
    log_ring_t  *log;
    data_series_t *soil[WC_VC_MAX];
    uint16_t    seq;
    uint32_t    last_tele;
    uint32_t    last_hello;
    uint32_t    boot_ms;
} wc_t;

static wc_status_t g_status;
static os_mutex_t g_status_lock;

int wc_status_snapshot(wc_status_t *out)
{
    if (!out)
        return -1;
    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    *out = g_status;
    os_mutex_unlock(g_status_lock);
    return 0;
}

uint32_t wc_log_count(void);
int wc_log_read(uint32_t i, log_record_t *out);

static wc_t *g_wc;

uint32_t wc_log_count(void)
{
    return g_wc ? log_count(g_wc->log) : 0;
}

int wc_log_read(uint32_t i, log_record_t *out)
{
    return g_wc ? log_read(g_wc->log, i, out) : -1;
}

/* ------------------------------------------------------------------ helpers */

static void wc_send_req(wc_t *w, uint8_t dst, uint8_t type, const void *payload, uint8_t len)
{
    comm_port_send(w->port, dst, type, COMM_FLAG_REQ, w->seq++, payload, len);
}

static void wc_mark_device(uint8_t src, uint8_t kind, const proto_telemetry_t *t)
{
    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    if (src == COMM_ADDR_PC) {
        g_status.pc.present = 1;
        g_status.pc.kind = kind;
        if (t) g_status.pc.tele = *t;
        g_status.pc.last_rx_ms = os_tick_ms();
    } else if (src >= COMM_VC_ADDR_BASE && src < COMM_VC_ADDR_BASE + WC_VC_MAX) {
        uint8_t i = (uint8_t)(src - COMM_VC_ADDR_BASE);
        g_status.vc[i].present = 1;
        g_status.vc[i].kind = kind;
        if (t) g_status.vc[i].tele = *t;
        g_status.vc[i].last_rx_ms = os_tick_ms();
    }
    os_mutex_unlock(g_status_lock);
}

/* ------------------------------------------------------------------ rx     */

static void wc_handle(void *ctx, const comm_packet_t *pkt)
{
    wc_t *w = (wc_t *)ctx;
    switch (pkt->type) {
    case PROTO_RSP_HELLO: {
        proto_hello_t *h = (proto_hello_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_hello_t))
            wc_mark_device(pkt->src, h->kind, NULL);
        break;
    }
    case PROTO_RSP_TELEMETRY: {
        proto_telemetry_t *t = (proto_telemetry_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_telemetry_t)) {
            wc_mark_device(pkt->src, pkt->src == COMM_ADDR_PC ? PROTO_KIND_PC : PROTO_KIND_VC, t);
            if (pkt->src == COMM_ADDR_PC) {
                os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
                g_status.pc_mode = t->mode;
                os_mutex_unlock(g_status_lock);
            }
        }
        break;
    }
    case PROTO_EVT_ALARM: {
        proto_alarm_t *a = (proto_alarm_t *)pkt->payload;
        if (pkt->len >= (uint8_t)sizeof(proto_alarm_t))
            log_write(w->log, LOG_LEVEL_WARN, "wc", "alarm %u sev %u val %d",
                      a->code, a->severity, a->value);
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------------------ watering */

static void wc_begin_water(wc_t *w, uint8_t i, uint32_t now)
{
    uint8_t line = (uint8_t)((i % 4) + 1);
    proto_valve_t v = { line, 1 };
    wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_VALVE, &v, sizeof(v));
    proto_pump_t p = { 1, 1 };
    wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_PUMP, &p, sizeof(p));
    v.index = 0; v.state = 1;
    wc_send_req(w, (uint8_t)(COMM_VC_ADDR_BASE + i), PROTO_REQ_VALVE, &v, sizeof(v));

    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    g_status.watering = 1;
    g_status.watering_vc = i;
    g_status.watering_started_ms = now;
    os_mutex_unlock(g_status_lock);

    log_write(w->log, LOG_LEVEL_INFO, "wc", "start watering VC %u", i);
}

void wc_manual_water(uint8_t vc_index)
{
    wc_t *w = g_wc;
    if (!w || vc_index >= WC_VC_MAX)
        return;
    uint32_t now = os_tick_ms();
    uint8_t busy = 0;
    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    busy = g_status.watering;
    os_mutex_unlock(g_status_lock);
    if (!busy)
        wc_begin_water(w, vc_index, now);
}

static void wc_watering_tick(wc_t *w, uint32_t now)
{
    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    uint8_t watering = g_status.watering;
    uint8_t watering_vc = g_status.watering_vc;
    uint32_t started = g_status.watering_started_ms;
    os_mutex_unlock(g_status_lock);

    if (watering) {
        int16_t soil = 0;
        int16_t pc_flow = 0;
        os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
        soil = g_status.vc[watering_vc].tele.soil_moist_pct;
        pc_flow = g_status.pc.tele.flow_ml_min;
        os_mutex_unlock(g_status_lock);

        uint32_t elapsed = now - started;
        if (soil >= WC_SOIL_TARGET_X10 || elapsed >= WC_WATERING_MAX_MS) {
            /* stop watering */
            uint8_t line = (uint8_t)((watering_vc % 4) + 1);
            proto_valve_t v = { line, 0 };
            wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_VALVE, &v, sizeof(v));
            proto_pump_t p = { 1, 0 };
            wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_PUMP, &p, sizeof(p));
            v.index = 0; v.state = 0;
            wc_send_req(w, (uint8_t)(COMM_VC_ADDR_BASE + watering_vc), PROTO_REQ_VALVE, &v, sizeof(v));

            uint32_t ml = (uint32_t)((float)pc_flow * (float)elapsed / 60000.0f);

            os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
            g_status.watering = 0;
            g_status.total_watered_ml += ml;
            os_mutex_unlock(g_status_lock);

            log_write(w->log, LOG_LEVEL_INFO, "wc", "watered VC %u (%u ml, soil %d)",
                      watering_vc, ml, soil);
        }
        return;
    }

    /* find first VC below threshold */
    for (uint8_t i = 0; i < WC_VC_MAX; i++) {
        wc_device_t dev;
        os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
        dev = g_status.vc[i];
        os_mutex_unlock(g_status_lock);
        if (!dev.present)
            continue;
        if (dev.tele.soil_moist_pct < WC_SOIL_THRESHOLD_X10) {
            /* begin watering this VC */
            wc_begin_water(w, i, now);
            break;
        }
    }
}

/* ------------------------------------------------------------------ presence */

static void wc_presence_tick(wc_t *w, uint32_t now)
{
    os_mutex_lock(g_status_lock, OS_WAIT_FOREVER);
    if (g_status.pc.present && now - g_status.pc.last_rx_ms > WC_PRESENCE_TIMEOUT_MS)
        g_status.pc.present = 0;
    for (uint8_t i = 0; i < WC_VC_MAX; i++)
        if (g_status.vc[i].present && now - g_status.vc[i].last_rx_ms > WC_PRESENCE_TIMEOUT_MS)
            g_status.vc[i].present = 0;
    g_status.uptime_ms = now - w->boot_ms;
    os_mutex_unlock(g_status_lock);
}

/* ------------------------------------------------------------------ run    */

static void wc_run(void *param)
{
    wc_t *w = (wc_t *)param;
    w->boot_ms = os_tick_ms();
    w->port = comm_port_init(COMM_ADDR_WC);
    w->log = log_create(1024);
    for (uint8_t i = 0; i < WC_VC_MAX; i++)
        w->soil[i] = data_create(4096, "soil");

    comm_port_set_handler(w->port, wc_handle, w);

#ifdef HAL_HOST
    webui_start();
#endif

    log_write(w->log, LOG_LEVEL_INFO, "wc", "booted");

    /* put PC into SLAVE (executive) mode and discover devices (broadcast) */
    proto_mode_t m = { PROTO_MODE_SLAVE };
    wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_MODE, &m, sizeof(m));
    wc_send_req(w, COMM_ADDR_BROADCAST, PROTO_REQ_HELLO, NULL, 0);

    uint32_t prev_tele = os_tick_ms();
    uint32_t prev_hello = prev_tele;

    for (;;) {
        comm_port_poll(w->port, 20);
        uint32_t now = os_tick_ms();

        if (now - prev_tele >= WC_TELE_PERIOD_MS) {
            prev_tele = now;

            wc_status_t s;
            wc_status_snapshot(&s);

            /* ensure PC is in SLAVE mode */
            if (s.pc.present && s.pc_mode != PROTO_MODE_SLAVE) {
                proto_mode_t mm = { PROTO_MODE_SLAVE };
                wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_MODE, &mm, sizeof(mm));
            }

            /* poll telemetry only from known devices */
            if (s.pc.present)
                wc_send_req(w, COMM_ADDR_PC, PROTO_REQ_TELEMETRY, NULL, 0);
            for (uint8_t i = 0; i < WC_VC_MAX; i++)
                if (s.vc[i].present)
                    wc_send_req(w, (uint8_t)(COMM_VC_ADDR_BASE + i), PROTO_REQ_TELEMETRY, NULL, 0);

            /* register soil history for present VCs */
            for (uint8_t i = 0; i < WC_VC_MAX; i++)
                if (s.vc[i].present)
                    data_append(w->soil[i], s.vc[i].tele.soil_moist_pct);

            wc_presence_tick(w, now);
            wc_watering_tick(w, now);
        }

        if (now - prev_hello >= WC_HELLO_PERIOD_MS) {
            prev_hello = now;
            wc_send_req(w, COMM_ADDR_BROADCAST, PROTO_REQ_HELLO, NULL, 0);
        }
    }
}

void wc_start(void)
{
    wc_t *w = (wc_t *)calloc(1, sizeof(*w));
    if (!w)
        return;
    g_wc = w;
    g_status_lock = os_mutex_create();
    memset(&g_status, 0, sizeof(g_status));
    g_status.boot_ms = os_tick_ms();
    os_task_create(wc_run, "wc", 1024, w, 2, NULL);
}

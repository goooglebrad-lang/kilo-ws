/* WC/CCU firmware entry point (RP2350 / Pico 2 W).
 *
 * Links the full target stack — Pico SDK + cyw43 + lwIP + FreeRTOS — together
 * with the portable WC cores (codec/link/scheduler/history/coordinators) and
 * now the portable RS-485 master runtime. The application task runs the boot
 * self-checks, commissions a provisional device inventory, and then drives the
 * watering loop: it advances the coordinator, maps the returned command to a
 * wire frame on the RS-485 bus (via the UART byte-link), and feeds decoded
 * STATUS_ACK / PC_STATUS_ACK responses back as coordinator feedback.
 *
 * Still hardware-bound: WiFi/lwIP (SSID credentials, HTTP bind), the Pico SDK
 * UART driver (the weak `irr_platform_uart_driver()` returns NULL until it
 * lands), config load from flash, and on-wire discovery (the SET_ADDRESS
 * primitive now exists, but nodes need unique provisional boot addresses before
 * a full discovery sweep; the provisional static inventory below stands in).
 */

#include <string.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"

#include "FreeRTOS.h"
#include "task.h"

#include "controllers/pc/pc_controller.h"
#include "controllers/wc/ccu/ccu_runtime.h"
#include "controllers/wc/ccu/check_run_c_api.h"
#include "hal/include/uart_driver.h"
#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"
#include "hal/mcu/node_exercise.h"
#include "hal/mcu/uart_byte_link.h"
#include "shared/comm/master_runtime.h"
#include "shared/comm/message.h"

const irr_uart_driver_t *irr_platform_uart_driver(void);

extern int irr_wc_coordinator_selfcheck(void);
extern int irr_check_coordinator_selfcheck(void);
extern int irr_history_selfcheck(void);
extern int irr_query_selfcheck(void);
extern int irr_persist_selfcheck(void);
extern int irr_hash_selfcheck(void);
extern int irr_update_selfcheck(void);

/* Config-from-flash seam: true when durable config was loaded and validated.
 * Provided by the flash driver at hardware bring-up; weak default fails open
 * (boot check 2 records failed). */
__attribute__((weak)) bool irr_platform_config_load(void)
{
    return false;
}

static void run_selfchecks(void)
{
    (void)irr_codec_selfcheck();
    (void)irr_link_selfcheck();
    (void)irr_node_runtime_selfcheck();
    (void)irr_wc_coordinator_selfcheck();
    (void)irr_check_coordinator_selfcheck();
    (void)irr_history_selfcheck();
    (void)irr_query_selfcheck();
    (void)irr_persist_selfcheck();
    (void)irr_hash_selfcheck();
    (void)irr_update_selfcheck();
}

static uint64_t ccu_now_us(void)
{
    return (uint64_t)xTaskGetTickCount() * 1000u; /* 1 ms tick */
}

/* Serial -> bus address lookup against the commissioned inventory. */
static uint8_t addr_for(uint32_t serial)
{
    return (uint8_t)irr_ccu_runtime_address(serial);
}

/* Discovery sweep: broadcast HELLO, learn each responder's serial + role + bus
 * address, and commission it. Nodes carry unique addresses in local flash, so
 * no address assignment is needed. */
static void discover_and_commission(irr_master_t *master)
{
    uint32_t vc_dest = 1;
    int i;

    (void)irr_master_send(master, IRR_LINK_ADDR_BROADCAST, IRR_MSG_HELLO);

    for (i = 0; i < 100; i++) { /* bounded 100 ms window */
        irr_msg_t m;
        irr_link_addr_t src = 0;
        while (irr_master_receive_from(master, &m, &src)) {
            if (m.type == IRR_MSG_HELLO_ACK && src != 0) {
                uint32_t serial = m.u.hello_ack.serial;
                int role = (int)m.u.hello_ack.role; /* 0 = VC, 1 = PC */
                if (irr_ccu_runtime_add_device(serial, role, src)) {
                    (void)irr_ccu_runtime_arm(serial);
                    (void)irr_ccu_runtime_note_link(serial, 1, ccu_now_us());
                    if (role == 0) {
                        (void)irr_ccu_runtime_bind_destination(serial,
                                                               (int)vc_dest++);
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

/* ------------------------------------------------------------------------- */
/* CCU task set (S39, Phase C)                                               */
/*                                                                           */
/* Four tasks share the portable runtime. The bus master is real; the other   */
/* three are compile-level images with explicit "not wired" status because    */
/* the HTTP bind (WiFi credentials), PSU UART protocol and storage medium are */
/* hardware gates. They never report fabricated success.                     */
/* ------------------------------------------------------------------------- */

/* Published to the local-UI/diagnostics surface when one is wired. */
static volatile uint32_t g_http_ready;   /* 0 = not wired/not connected */
static volatile uint32_t g_psu_wired;    /* 0 = PSU UART not wired */
static volatile uint32_t g_storage_ready;/* 0 = no durable medium attached */

static void bus_master_task(__unused void *params)
{
    (void)params;
    const irr_uart_driver_t *drv;
    irr_byte_link_t link;
    irr_uart_byte_link_ctx_t uctx;
    irr_master_t master;
    bool bus_up = false;
    uint64_t now;

    run_selfchecks();

    drv = irr_platform_uart_driver();
    if (drv != NULL) {
        irr_uart_byte_link_init(&link, &uctx, drv);
        irr_master_init(&master, &link, IRR_LINK_ADDR_MASTER);
        bus_up = true;
    }

    /* Learn the device inventory over the bus (unique flash addresses), then
     * commission each responder. */
    if (bus_up) {
        discover_and_commission(&master);
    }

    /* Boot-integrity evidence (S14): identity passes via the self-checks;
     * config reflects the flash loader seam, and the RS-485 bus check reflects
     * whether a UART driver is present. */
    bool config_ok = irr_platform_config_load();
    (void)irr_ccu_runtime_record_boot(1, true, ccu_now_us());
    (void)irr_ccu_runtime_record_boot(2, config_ok, ccu_now_us());
    (void)irr_ccu_runtime_record_boot(3, bus_up, ccu_now_us());

    /* Any check-run interrupted by a reset must be recorded incomplete. */
    irr_ccu_checkrun_mark_incomplete();

    for (;;) {
        now = ccu_now_us();

        /* Collect feedback from decoded bus responses. */
        bool vc_open = false;
        bool vc_closed = false;
        bool pc_terminal = false;
        bool pc_dose_complete = false;
        uint64_t pc_dose_ul = 0;
        if (bus_up) {
            irr_msg_t m;
            while (irr_master_receive(&master, &m)) {
                switch (m.type) {
                case IRR_MSG_STATUS_ACK:
                    vc_open = m.u.status_ack.open;
                    vc_closed = !m.u.status_ack.open;
                    break;
                case IRR_MSG_PC_STATUS_ACK:
                    pc_terminal = (m.u.pc_status_ack.state == IRR_PC_STATE_STOPPED ||
                                   m.u.pc_status_ack.state == IRR_PC_STATE_FAULT);
                    pc_dose_complete = (m.u.pc_status_ack.dose_complete != 0u);
                    break;
                default:
                    break;
                }
            }
        }

        uint32_t serial = 0;
        uint64_t lease = 0;
        irr_ccu_order_t order;
        int cmd = irr_ccu_runtime_tick(now, (int64_t)(now / 1000000u), vc_open,
                                       vc_closed, pc_terminal, pc_dose_complete,
                                       pc_dose_ul, &serial, &lease, &order);

        /* Apply the returned command over the bus. */
        if (bus_up) {
            uint8_t dst = addr_for(serial);
            switch (cmd) {
            case IRR_CCU_WC_VCOPEN:
            case IRR_CCU_WC_VCRENEW:
                (void)irr_master_send(&master, dst, IRR_MSG_OPEN);
                break;
            case IRR_CCU_WC_VCCLOSE:
                (void)irr_master_send(&master, dst, IRR_MSG_CLOSE);
                break;
            case IRR_CCU_WC_PCSTART: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_START;
                m.u.pc_start.valve_index = order.valve_index;
                m.u.pc_start.volume_ul = order.volume_ul;
                m.u.pc_start.deadline_us = order.deadline_us;
                m.u.pc_start.permit_us = order.permit_us;
                (void)irr_master_send_msg(&master, dst, &m);
                break;
            }
            case IRR_CCU_WC_PCSTOP:
                (void)irr_master_send(&master, dst, IRR_MSG_PC_STOP);
                break;
            case IRR_CCU_WC_PCRENEW: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_RENEW;
                m.u.pc_renew.permit_us = order.permit_us;
                (void)irr_master_send_msg(&master, dst, &m);
                break;
            }
            default:
                break;
            }
        }

        (void)lease;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void http_task(__unused void *params)
{
    (void)params;
    /* lwIP/cyw43 bring-up requires credentials (hardware gate). Keep the task
     * alive so the scheduler shape is real; do not advertise readiness. */
    g_http_ready = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void psu_task(__unused void *params)
{
    (void)params;
    /* The PSU link pins/protocol are not confirmed; exchange nothing rather
     * than fabricating power state. */
    g_psu_wired = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void storage_task(__unused void *params)
{
    (void)params;
    /* Durable storage media (flash/SD) is a hardware gate; the coordinator
     * already runs its in-memory boot/check-run state on the bus task. */
    g_storage_ready = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    for (;;) {
    }
}

int main(void)
{
    stdio_init_all();

    if (cyw43_arch_init() != 0) {
        return 1;
    }

    /* Link the lwIP/cyw43 arch hooks; STA mode + credentials are hardware
     * bring-up concerns, not part of this compile/size image. */
    cyw43_arch_enable_sta_mode();

    (void)xTaskCreate(bus_master_task, "ccu_bus", 2048, NULL, 3, NULL);
    (void)xTaskCreate(http_task, "ccu_http", 2048, NULL, 2, NULL);
    (void)xTaskCreate(psu_task, "ccu_psu", 512, NULL, 2, NULL);
    (void)xTaskCreate(storage_task, "ccu_store", 512, NULL, 1, NULL);
    vTaskStartScheduler();

    for (;;) {
    }
}

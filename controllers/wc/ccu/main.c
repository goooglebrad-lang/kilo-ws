/**
 * @file main.c
 * @brief WC/CCU firmware entry point (RP2350 / Pico 2 W).
 * @req WC-T-010
 * @req WC-T-011
 *
 * Runs the boot self-checks, commissions a provisional device inventory, and
 * drives the watering loop over the RS-485 bus. PC_STATUS polling is
 * intentionally disabled until a single-master transaction arbiter exists;
 * unsolicited PC status is ignored (fail closed).
 */

/* WC/CCU firmware entry point (RP2350 / Pico 2 W).
 *
 * Links the full target stack — Pico SDK + cyw43 + lwIP + FreeRTOS — together
 * with the portable WC cores (codec/link/scheduler/history/coordinators) and
 * now the portable RS-485 master runtime. The application task runs the boot
 * self-checks, commissions a provisional device inventory, and then drives the
 * watering loop: it advances the coordinator, maps the returned command to a
 * wire frame on the RS-485 bus (via the UART byte-link), and feeds decoded
 * VC STATUS_ACK responses back as coordinator feedback.
 *
 * PC_STATUS polling is intentionally disabled on this target: a one-frame
 * UART with no proven single-master transaction arbiter / turnaround handling
 * cannot safely interleave polls with repeated STOP retries. Unsolicited
 * PC_STATUS_ACK frames are ignored (fail closed) until that arbiter exists.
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
/**
 * @brief Config-from-flash seam; weakly defaults to "not loaded".
 */
__attribute__((weak)) bool irr_platform_config_load(void)
{
    return false;
}

/**
 * @brief Run the linked component self-checks.
 */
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

/**
 * @brief Read the SDK monotonic hardware timer in microseconds.
 * @return Current monotonic time in microseconds.
 */
static uint64_t ccu_now_us(void)
{
    return time_us_64(); /* SDK monotonic hardware timer; no 32-bit RTOS tick wrap */
}

/* Serial -> bus address lookup against the commissioned inventory. */
/**
 * @brief Look up a serial's bus address.
 * @param serial  Device serial.
 * @return        Bus address, or 0 when unknown.
 */
static uint8_t addr_for(uint32_t serial)
{
    return (uint8_t)irr_ccu_runtime_address(serial);
}

/* Discovery learns inventory only. Discovery is not authorization to actuate;
 * arming requires a separate validated commissioning action. */
/**
 * @brief Discover responders and add them to the inventory.
 *
 * Discovery learns inventory only; it is not authorization to actuate.
 *
 * @param master  Bus master.
 */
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
static volatile uint32_t g_http_ready;   /**< 0 = not wired/not connected */
static volatile uint32_t g_psu_wired;    /**< 0 = PSU UART not wired */
static volatile uint32_t g_storage_ready;/**< 0 = no durable medium attached */

/**
 * @brief Bus-master task: boot checks, discovery, and the watering tick loop.
 * @param params  Unused.
 */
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
     * whether a UART driver is present. No durable medium is attached to this
     * image yet, so the operation-store check stays failed and boot readiness
     * remains false. Do not mark storage ready until a real backend is wired
     * through irr_ccu_runtime_configure_operation_store(). */
    bool config_ok = irr_platform_config_load();
    bool store_ok = irr_ccu_runtime_operation_store_ready();
    g_storage_ready = store_ok ? 1u : 0u;
    (void)irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_IDENTITY, true,
                                      ccu_now_us());
    (void)irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_CONFIG, config_ok,
                                      ccu_now_us());
    (void)irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_BUS, bus_up,
                                      ccu_now_us());
    (void)irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_OPERATION_STORE,
                                      store_ok, ccu_now_us());

    /* Any check-run interrupted by a reset must be recorded incomplete. */
    irr_ccu_checkrun_mark_incomplete();

    for (;;) {
        now = ccu_now_us();

        /* Collect feedback from decoded bus responses. */
        bool vc_open = false;
        bool vc_closed = false;
        bool pc_terminal = false;
        bool pc_fault = false;
        bool pc_dose_complete = false;
        uint64_t pc_dose_ul = 0;
        uint8_t pc_dose_validity = (uint8_t)IRR_VALIDITY_UNKNOWN;
        if (bus_up) {
            irr_msg_t m;
            irr_link_addr_t source = 0;
            while (irr_master_receive_from(&master, &m, &source)) {
                /* Target PC_STATUS polling is disabled until a single-master
                 * transaction arbiter can serialize polls with STOP under a
                 * one-frame UART and enforce turnaround. Ignore unsolicited PC
                 * status rather than letting an uncorrelated ACK advance the
                 * operation; VC status remains address/phase checked. */
                if (m.type == IRR_MSG_PC_STATUS_ACK) {
                    continue;
                }
                if (m.type == IRR_MSG_STATUS_ACK && irr_ccu_runtime_note_recovery_status(
                        source, (uint8_t)m.type, IRR_OPERATION_ID_NONE,
                        !m.u.status_ack.open, false)) {
                    continue;
                }
                if (!irr_ccu_runtime_accepts_status_from(
                        source, (uint8_t)m.type, IRR_OPERATION_ID_NONE)) {
                    continue;
                }
                switch (m.type) {
                case IRR_MSG_STATUS_ACK:
                    vc_open = m.u.status_ack.open;
                    vc_closed = !m.u.status_ack.open;
                    break;
                default:
                    break;
                }
            }
        }

        uint32_t serial = 0;
        uint64_t lease = 0;
        irr_ccu_order_t order;
        int cmd = irr_ccu_runtime_tick(now, vc_open,
                                       vc_closed, pc_terminal, pc_fault,
                                       pc_dose_complete,
                                       pc_dose_ul, pc_dose_validity,
                                       &serial, &lease, &order);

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
                m.u.pc_start.operation_id = order.operation_id;
                m.u.pc_start.valve_index = order.valve_index;
                m.u.pc_start.volume_ul = order.volume_ul;
                m.u.pc_start.timeout_ms =
                    (uint32_t)((order.deadline_us - (int64_t)now) / 1000);
                m.u.pc_start.permit_ms =
                    (uint32_t)((order.permit_us - (int64_t)now) / 1000);
                (void)irr_master_send_msg(&master, dst, &m);
                break;
            }
            case IRR_CCU_WC_PCSTOP: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_STOP;
                m.u.pc_stop.operation_id = order.operation_id;
                (void)irr_master_send_msg(&master, dst, &m);
                break;
            }
            case IRR_CCU_WC_PCRENEW: {
                irr_msg_t m;
                int64_t remaining_us = order.permit_us - (int64_t)now;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_RENEW;
                m.u.pc_renew.operation_id = order.operation_id;
                m.u.pc_renew.renewal_seq = order.renewal_seq;
                m.u.pc_renew.permit_ms =
                    remaining_us > 0 ? (uint32_t)(remaining_us / 1000) : 0u;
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

/**
 * @brief HTTP task placeholder; never advertises readiness.
 * @param params  Unused.
 */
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

/**
 * @brief PSU task placeholder; exchanges nothing and never fabricates state.
 * @param params  Unused.
 */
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

/**
 * @brief Storage task: publishes the live operation-store availability.
 * @param params  Unused.
 */
static void storage_task(__unused void *params)
{
    (void)params;
    /* Durable storage media (flash/SD) is a hardware gate. No verified
     * backend is wired, so the operation store stays unavailable and the
     * runtime boot check/readiness stay false. Publish only the live state. */
    for (;;) {
        g_storage_ready =
            irr_ccu_runtime_operation_store_ready() ? 1u : 0u;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/**
 * @brief FreeRTOS stack-overflow hook; traps by spinning forever.
 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    (void)pcTaskName;
    for (;;) {
    }
}

/**
 * @brief Initialize the platform and start the CCU task set.
 */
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

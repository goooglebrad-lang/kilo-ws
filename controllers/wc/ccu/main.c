/**
 * @file main.c
 * @brief WC/CCU firmware entry point (RP2350 / Pico 2 W).
 * @req WC-T-010
 * @req WC-T-011
 *
 * Runs the boot self-checks, commissions a provisional device inventory, and
 * drives the watering loop through the portable single-owner bus service.
 */

/* WC/CCU firmware entry point (RP2350 / Pico 2 W).
 *
 * Links the full target stack — Pico SDK + cyw43 + lwIP + FreeRTOS — together
 * with the portable WC cores (codec/link/scheduler/history/coordinators) and
 * now the portable RS-485 master runtime. The application task runs the boot
 * self-checks, commissions a provisional device inventory, and then drives the
 * watering loop: it advances the coordinator, maps the returned command to a
 * wire frame on the RS-485 bus (via the UART byte-link).
 *
 * The bus service serializes mutations and polls, including turnaround and
 * source/session/sequence/command/operation correlation. Command acceptance
 * is not terminal or physical evidence. PC_STATUS contains no raw Hall counter
 * or restart-session proof. An electrical OPEN indication is not physical
 * position evidence. This target
 * adapter is not feature-complete and does not bypass storage/boot/run gates.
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
#include "controllers/wc/ccu/bus_adapter.h"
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

/* Reject expired, absent and unbounded deadlines before unsigned subtraction. */
static uint64_t remaining_us(int64_t deadline_us, uint64_t now_us)
{
    if (deadline_us <= 0 || deadline_us == INT64_MAX ||
        now_us >= (uint64_t)deadline_us) {
        return 0;
    }
    return (uint64_t)deadline_us - now_us;
}

static uint32_t duration_ms(uint64_t us)
{
    uint64_t ms = us / 1000u;
    return ms > UINT32_MAX ? UINT32_MAX : (uint32_t)ms;
}

typedef struct {
    irr_msg_vc_open_t payload;
    uint32_t serial;
    uint32_t renewal_seq;
} vc_open_intent_t;

/* Bus-task owned, volatile intent, not durable actuation authority. Retain
 * before submission: even a failed send may have an ambiguous delivery result. */
static bool retain_vc_open_intent(vc_open_intent_t *intent, uint32_t serial,
                                 const irr_ccu_order_t *order, uint64_t lease,
                                 uint64_t now)
{
    if (order->operation_id == 0 || order->operation_id < intent->payload.operation_id) {
        return false;
    }
    if (order->operation_id == intent->payload.operation_id) {
        return serial == intent->serial;
    }
    uint64_t total = remaining_us(order->deadline_us, now);
    if (total == 0 || lease == 0 || lease == UINT64_MAX) {
        return false;
    }
    *intent = (vc_open_intent_t){
        .payload = { .operation_id = order->operation_id,
                     .lease_us = lease < total ? lease : total,
                     .max_total_us = total },
        .serial = serial,
        .renewal_seq = 0
    };
    return true;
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

typedef struct {
    uint32_t pc_serial, vc_serial;
    uint64_t pc_operation, vc_operation;
    bool pc_terminal, pc_fault, pc_dose_complete;
    uint64_t pc_dose_ul;
    uint8_t pc_dose_validity;
    irr_bus_completion_t last_result;
    irr_bus_submit_result_t last_submit;
} target_bus_feedback_t;

static void bus_result(void *ctx, const irr_bus_completion_t *result)
{
    target_bus_feedback_t *feedback = ctx;
    feedback->last_result = *result;
    if (result->event != IRR_BUS_EVENT_COMPLETE || !result->has_response) return;
    /* A correlated acceptance is never promoted to terminal/output evidence. */
    if (result->response.type == IRR_MSG_PC_STATUS_ACK &&
        result->tag == feedback->pc_serial &&
        result->response.u.pc_status_ack.operation_id == feedback->pc_operation &&
        irr_ccu_runtime_accepts_status_from(result->dst, IRR_MSG_PC_STATUS_ACK,
                                            feedback->pc_operation)) {
        const irr_msg_pc_status_ack_t *status = &result->response.u.pc_status_ack;
        if (status->state > IRR_PC_STATE_FAULT || status->fault > IRR_PC_FAULT_ISOLATION ||
            status->dose_complete > 1 || status->dose_validity > IRR_VALIDITY_UNKNOWN)
            return;
        feedback->pc_terminal = status->state == IRR_PC_STATE_STOPPED ||
                                status->state == IRR_PC_STATE_FAULT;
        feedback->pc_fault = status->state == IRR_PC_STATE_FAULT ||
                             status->fault != IRR_PC_FAULT_NONE;
        feedback->pc_dose_complete = status->dose_complete && !feedback->pc_fault;
        feedback->pc_dose_ul = status->dose_ul;
        feedback->pc_dose_validity = status->dose_validity;
    }
    /* VC STATUS has only electrical state on fixed hardware. Do not bind its
     * commanded open bit to runtime physical-open/closed evidence. No status
     * supplies raw flow, storage qualification, or a restart-session witness. */
}

static void submit_bus(irr_wc_bus_adapter_t *adapter, target_bus_feedback_t *feedback,
                       uint8_t dst, uint32_t serial, const irr_msg_t *msg,
                       uint64_t operation_id)
{
    feedback->last_submit = irr_wc_bus_adapter_submit(adapter, dst, msg,
                                                      operation_id, serial,
                                                      (irr_time_us)ccu_now_us());
    if (feedback->last_submit != IRR_BUS_SUBMIT_OK) return;
    if (msg->type == IRR_MSG_PC_START || msg->type == IRR_MSG_PC_STOP ||
        msg->type == IRR_MSG_PC_RENEW) {
        feedback->pc_serial = serial;
        feedback->pc_operation = operation_id;
    } else if (msg->type == IRR_MSG_OPEN || msg->type == IRR_MSG_CLOSE ||
               msg->type == IRR_MSG_VC_RENEW) {
        feedback->vc_serial = serial;
        feedback->vc_operation = operation_id;
    }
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
    static irr_wc_bus_adapter_t adapter;
    static target_bus_feedback_t feedback;
    uint64_t next_poll_us = 0;
    bool poll_pc = true;
    bool bus_up = false;
    uint64_t now;
    vc_open_intent_t vc_intent = {0};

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
        irr_wc_bus_adapter_init(&adapter, &master, NULL, bus_result, &feedback);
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

        /* Fresh correlated operational facts only. Physical VC and restart /
         * common-meter evidence remain unavailable, preserving runtime gates. */
        bool vc_open = false;
        bool vc_closed = false;
        feedback.pc_terminal = false;
        feedback.pc_fault = false;
        feedback.pc_dose_complete = false;
        feedback.pc_dose_ul = 0;
        feedback.pc_dose_validity = (uint8_t)IRR_VALIDITY_UNKNOWN;
        if (bus_up) {
            if (irr_wc_bus_adapter_step(&adapter, (irr_time_us)now) == IRR_BUS_EVENT_BUS_FAULT) {
                irr_ccu_runtime_record_boot(IRR_CCU_BOOT_CHECK_BUS, false, now);
                irr_ccu_runtime_abort_all(now);
            }
        }

        uint32_t serial = 0;
        uint64_t lease = 0;
        irr_ccu_order_t order;
        int cmd = irr_ccu_runtime_tick(now, vc_open,
                                       vc_closed, feedback.pc_terminal, feedback.pc_fault,
                                       feedback.pc_dose_complete,
                                       feedback.pc_dose_ul, feedback.pc_dose_validity,
                                       &serial, &lease, &order);

        /* Apply the returned command over the bus. */
        if (bus_up) {
            uint8_t dst = addr_for(serial);
            switch (cmd) {
            case IRR_CCU_WC_VCOPEN: {
                irr_msg_t m = {0};
                if (!retain_vc_open_intent(&vc_intent, serial, &order, lease, now)) {
                    break;
                }
                m.type = IRR_MSG_OPEN;
                m.u.vc_open = vc_intent.payload;
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            case IRR_CCU_WC_VCRENEW: {
                uint64_t total = remaining_us(order.deadline_us, now);
                irr_msg_t m = {0};
                uint32_t permit = duration_ms(lease < total ? lease : total);
                if (order.operation_id == 0 ||
                    order.operation_id != vc_intent.payload.operation_id ||
                    serial != vc_intent.serial ||
                    vc_intent.renewal_seq == UINT32_MAX || permit == 0) {
                    break;
                }
                m.type = IRR_MSG_VC_RENEW;
                m.u.vc_renew.operation_id = order.operation_id;
                /* Duplicate OPEN never resets this sequence. Link retries must
                 * reuse the encoded renewal, not issue a new transaction. */
                m.u.vc_renew.renewal_seq = ++vc_intent.renewal_seq;
                m.u.vc_renew.permit_ms = permit;
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            case IRR_CCU_WC_VCCLOSE: {
                irr_msg_t m = {0};
                m.type = order.operation_id == 0 ? IRR_MSG_STOP_ALL : IRR_MSG_CLOSE;
                m.u.vc_close.operation_id = order.operation_id;
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            case IRR_CCU_WC_PCSTART: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_START;
                m.u.pc_start.operation_id = order.operation_id;
                m.u.pc_start.valve_index = order.valve_index;
                m.u.pc_start.volume_ul = order.volume_ul;
                m.u.pc_start.timeout_ms = duration_ms(remaining_us(order.deadline_us, now));
                m.u.pc_start.permit_ms = duration_ms(remaining_us(order.permit_us, now));
                if (order.operation_id == 0 || m.u.pc_start.timeout_ms == 0 ||
                    m.u.pc_start.permit_ms == 0) {
                    break;
                }
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            case IRR_CCU_WC_PCSTOP: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = order.operation_id == 0 ? IRR_MSG_STOP_ALL : IRR_MSG_PC_STOP;
                m.u.pc_stop.operation_id = order.operation_id;
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            case IRR_CCU_WC_PCRENEW: {
                irr_msg_t m;
                memset(&m, 0, sizeof(m));
                m.type = IRR_MSG_PC_RENEW;
                m.u.pc_renew.operation_id = order.operation_id;
                m.u.pc_renew.renewal_seq = order.renewal_seq;
                m.u.pc_renew.permit_ms = duration_ms(remaining_us(order.permit_us, now));
                if (order.operation_id == 0 || order.renewal_seq == 0 ||
                    m.u.pc_renew.permit_ms == 0) {
                    break;
                }
                submit_bus(&adapter, &feedback, dst, serial, &m, order.operation_id);
                break;
            }
            default:
                break;
            }
            if (now >= next_poll_us && irr_bus_service_idle(&adapter.service)) {
                irr_msg_t poll = {0};
                uint32_t poll_serial = poll_pc ? feedback.pc_serial : feedback.vc_serial;
                uint64_t operation = poll_pc ? feedback.pc_operation : feedback.vc_operation;
                poll.type = poll_pc ? IRR_MSG_PC_STATUS : IRR_MSG_STATUS;
                if (poll_serial != 0 && operation != 0)
                    submit_bus(&adapter, &feedback, addr_for(poll_serial), poll_serial,
                               &poll, operation);
                poll_pc = !poll_pc;
                next_poll_us = now + 100000u;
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

#ifndef IRR_CONTROLLERS_WC_API_CONTROL_RUN_API_H
#define IRR_CONTROLLERS_WC_API_CONTROL_RUN_API_H

/** @file control_run_api.h
 * @brief Owner-thread clean-run transitions, distinct from STOP/ABORT.
 * @req SYS-T-005
 * @req SYS-T-009
 */
#include "shared/data/operation_store.h"
#include "shared/net/http.h"
#include "controllers/wc/ccu/ccu_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_WC_CLEAN_OK = 0,
    IRR_WC_CLEAN_BUSY,
    IRR_WC_CLEAN_NOT_OWNED,
    IRR_WC_CLEAN_REVOKED,
    IRR_WC_CLEAN_STORAGE,
    IRR_WC_CLEAN_CONFIGURATION,
    IRR_WC_CLEAN_QUALIFICATION,
    IRR_WC_CLEAN_CLOCK,
    IRR_WC_CLEAN_BUDGET,
    IRR_WC_CLEAN_RECOVERY,
    IRR_WC_CLEAN_HAZARD,
    IRR_WC_CLEAN_MISSING_SESSION,
    IRR_WC_CLEAN_STALE_SESSION,
    IRR_WC_CLEAN_QUIESCENCE,
    IRR_WC_CLEAN_DESIRED_DISABLED,
    IRR_WC_CLEAN_READINESS,
    IRR_WC_CLEAN_STALE_REVISION,
    IRR_WC_CLEAN_UNSUPPORTED
} irr_wc_clean_result_t;

typedef struct {
    void *ctx;
    bool durable;
    bool (*state)(void *ctx, irr_operation_store_run_state_t *out);
    irr_wc_clean_result_t (*close)(void *ctx, uint64_t expected_revision,
                                  bool desired_enable_on_restart);
    irr_wc_clean_result_t (*open)(void *ctx, uint64_t expected_revision,
                                  bool explicit_enable);
    /* Optional pure owner callback; the adapter supplies monotonic now. */
    bool (*readiness)(void *ctx, uint64_t zone_id, irr_ccu_readiness_t *out);
    irr_wc_clean_result_t (*recover)(void *ctx, uint64_t expected_revision,
        uint64_t expected_run_token, uint64_t expected_operation_highwater);
} irr_wc_control_run_source_t;

bool irr_wc_control_run_set_source(const irr_wc_control_run_source_t *source);
bool irr_wc_control_run_attached(void);
/** Pure owner snapshots. Failed callbacks never expose partial writes. */
bool irr_wc_control_run_read_state(irr_operation_store_run_state_t *out);
bool irr_wc_control_run_read_readiness(uint64_t zone_id, irr_ccu_readiness_t *out);
/** Global-only diagnostic projection shared by control and SSE; no authority mutation. */
bool irr_wc_control_run_project(char *body, size_t capacity, size_t *length);
void irr_wc_control_run_get(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_control_readiness_get(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_control_run_close(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_control_run_open(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_control_run_recover(const irr_http_request_t *req, irr_http_response_t *resp);

#ifdef __cplusplus
}
#endif
#endif

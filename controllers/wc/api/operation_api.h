#ifndef IRR_CONTROLLERS_WC_API_OPERATION_API_H
#define IRR_CONTROLLERS_WC_API_OPERATION_API_H

/** @file operation_api.h
 * @brief Serialized product adapter for keyed owner admission and readback.
 * @req SYS-T-003
 * @req SYS-T-005
 */
#include "shared/data/operation_store.h"
#include "shared/data/operation_query.h"
#include "shared/net/http.h"
#include "controllers/wc/ccu/ccu_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owner diagnostics after global abort; no field proves physical isolation. */
typedef struct {
    bool dispatched;
    bool control_suspended;
    bool recovery_required;
    bool recovery_commands_pending;
    irr_operation_store_status_t durable_result;
} irr_wc_operation_abort_result_t;

typedef struct {
    void *ctx;
    bool durable;
    /** Diagnostic readiness only; the owner resolves retries before admission gates. */
    bool (*ready)(void *ctx);
    irr_operation_store_status_t (*start)(void *ctx, uint64_t zone_id,
        uint64_t expected_revision, const irr_operation_key_t *key,
        irr_operation_view_t *out, bool *duplicate);
    bool (*get)(void *ctx, irr_operation_id_t id, irr_operation_view_t *out);
    bool (*stop)(void *ctx, irr_operation_id_t id);
    /** Optional read-only projection of the same owner's committed water ledger. */
    bool (*budget)(void *ctx, irr_budget_t *out,
                   irr_operation_budget_profile_t *profile, bool *ready);
    /** Optional global protective request. True means out diagnostics are valid,
     * not that dispatch, durable suspension, or physical completion succeeded. */
    bool (*abort)(void *ctx, irr_wc_operation_abort_result_t *out);
    /** Optional read-only retained-store scope, not authentication. */
    bool (*identity)(void *ctx, irr_operation_store_identity_t *out);
    /** Optional pure bounded recent retained projection; never authorizes work. */
    irr_operation_store_status_t (*history)(void *ctx, uint16_t offset,
        const uint8_t *generation, irr_operation_page_t *out);
    /** Optional full retained-journal ID lookup. NOT_FOUND is verified absence;
     * storage/corruption/unavailable results must never be collapsed into absence. */
    irr_operation_store_status_t (*get_status)(void *ctx, irr_operation_id_t id,
        irr_operation_view_t *out);
    bool (*queue)(void *ctx, irr_ccu_queue_snapshot_t *out);
    irr_ccu_cancel_queued_result_t (*cancel_queued)(void *ctx,
        const uint8_t authority[16], uint64_t id);
} irr_wc_operation_source_t;

/** Borrow complete callbacks on the owner thread; NULL detaches before teardown. */
bool irr_wc_operation_set_source(const irr_wc_operation_source_t *source);
bool irr_wc_operation_attached(void);
/** Pure same-owner budget projection; failure clears all outputs. */
bool irr_wc_operation_read_budget(irr_budget_t *budget,
    irr_operation_budget_profile_t *profile, bool *ready, bool *durable);
void irr_wc_operation_start(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_get(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_authority(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_history(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_stop(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_abort(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_queue(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_operation_cancel_queued(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_budget_get(const irr_http_request_t *req, irr_http_response_t *resp);

#ifdef __cplusplus
}
#endif
#endif

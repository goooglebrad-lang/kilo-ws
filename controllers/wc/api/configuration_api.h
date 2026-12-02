#ifndef IRR_CONTROLLERS_WC_API_CONFIGURATION_API_H
#define IRR_CONTROLLERS_WC_API_CONFIGURATION_API_H

/** @file configuration_api.h
 * @brief Owner-thread HTTP adapter; borrows authority and never owns a store.
 * @req SYS-T-008
 * @req SYS-T-009
 */
#include "shared/data/config_service.h"
#include "shared/net/http.h"
#include "controllers/wc/ccu/ccu_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/** All callbacks run on the same serialized thread as their borrowed owner. */
typedef struct {
    void *ctx;
    bool durable; /**< True only for a file-sync-backed owner, not RAM snapshots. */
    bool (*snapshot)(void *ctx, irr_config_snapshot_t *out, uint64_t *effective_revision);
    irr_config_status_t (*upsert)(void *ctx, const irr_config_zone_t *zone,
                                 uint64_t expected_revision, uint64_t *id,
                                 uint64_t *revision);
    irr_config_status_t (*remove)(void *ctx, uint64_t id,
                                 uint64_t expected_revision, uint64_t *revision);
    /** Optional explicit commissioned re-arm; never clears abort/recovery guards. */
    irr_config_status_t (*arm)(void *ctx, uint64_t expected_revision);
    /** Optional pure persisted-zone preview, using actual owner monotonic time. */
    irr_config_status_t (*preview)(void *ctx, uint64_t zone_id,
        uint64_t expected_revision, irr_ccu_policy_preview_t *out);
    irr_config_status_t (*validate)(void *ctx, const irr_config_zone_t *zone,
        uint64_t expected_revision, irr_config_validation_t *out);
    irr_config_status_t (*explain)(void *ctx, uint64_t zone_id,
        uint64_t expected_revision, irr_ccu_config_explanation_t *out);
} irr_wc_configuration_source_t;

/** Attach a complete borrowed callback port; NULL resets it before owner teardown. */
bool irr_wc_configuration_set_source(const irr_wc_configuration_source_t *source);
bool irr_wc_configuration_attached(void);
void irr_wc_configuration_status(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_zones(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_upsert(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_delete(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_arm(const irr_http_request_t *req, irr_http_response_t *resp);
/** GET requires exactly zone_id (>0) and expected_revision (>=0), canonical
 * uint64 decimals, and no body. UTC epochs/revisions/IDs serialize as strings;
 * missing epochs are null. Preview is eligibility only, never permission. */
void irr_wc_configuration_preview(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_validate(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_explain(const irr_http_request_t *req, irr_http_response_t *resp);

#ifdef __cplusplus
}
#endif
#endif

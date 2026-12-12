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
    /** Optional pure whole-candidate import validation; never commits. */
    irr_config_status_t (*import_validate)(void *ctx, const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected_revision,
        irr_config_import_validation_t *out);
    /** Optional atomic whole-candidate import commit; returns the new revision. */
    irr_config_status_t (*import_commit)(void *ctx, const irr_config_zone_t *zones,
        uint32_t count, uint64_t expected_revision, uint64_t *out_revision);
} irr_wc_configuration_source_t;

/** Attach a complete borrowed callback port; NULL resets it before owner teardown. */
bool irr_wc_configuration_set_source(const irr_wc_configuration_source_t *source);
bool irr_wc_configuration_attached(void);
void irr_wc_configuration_status(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_zones(const irr_http_request_t *req, irr_http_response_t *resp);
/** GET whole-configuration export. Emits the exact import document shape with
 * canonical decimal strings, ascending-ID zone order, unkeyed content identity
 * and current revision as expected_revision. Typed not_ready when detached,
 * unready, or the canonical projection/digest is unavailable. Read-only: no
 * secrets, active state, operations, counters or credentials. */
void irr_wc_configuration_export(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_upsert(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_delete(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_arm(const irr_http_request_t *req, irr_http_response_t *resp);
/** GET requires exactly zone_id (>0) and expected_revision (>=0), canonical
 * uint64 decimals, and no body. UTC epochs/revisions/IDs serialize as strings;
 * missing epochs are null. Preview is eligibility only, never permission. */
void irr_wc_configuration_preview(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_validate(const irr_http_request_t *req, irr_http_response_t *resp);
void irr_wc_configuration_explain(const irr_http_request_t *req, irr_http_response_t *resp);
/** POST whole-configuration import preview. Strict bounded JSON with exact
 * format/schema/units, canonical revision/high-water decimal strings, a 64-char
 * lowercase content identity digest, current-revision CAS and up to the service
 * zone bound. Validation is pure; no commit, reset, disarm or arming. */
void irr_wc_configuration_import_validate(const irr_http_request_t *req,
    irr_http_response_t *resp);
/** POST whole-configuration import apply. Accepts the same strict bounded import
 * document as validate, including the current-revision CAS. Returns 200 only
 * after the owner reports an atomic commit, with the committed revision, count,
 * committed=true and the owner's durability flag. Stale is 409; invalid input is
 * 400; busy/io/unavailable are 503. No partial-success status is emitted. */
void irr_wc_configuration_import_apply(const irr_http_request_t *req,
    irr_http_response_t *resp);
/** POST irrigation-configuration reset. Strict bounded JSON with exactly the
 * canonical current expected_revision and the literal confirm value
 * "RESET_IRRIGATION". After the attached, ready current revision passes CAS the
 * existing atomic owner import commit is called once with an empty candidate,
 * so every zone is removed and the revision advances by one while high-water,
 * network, operation, history and budget state remain owner-bound. Returns 200
 * only after the owner reports commit; stale is 409, invalid input is 400 and
 * busy/io/unavailable are 503. No partial or pre-commit success is emitted. */
void irr_wc_configuration_import_reset(const irr_http_request_t *req,
    irr_http_response_t *resp);

#ifdef __cplusplus
}
#endif
#endif

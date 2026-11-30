#ifndef IRR_SHARED_DATA_OPERATION_QUERY_H
#define IRR_SHARED_DATA_OPERATION_QUERY_H

#include "shared/data/operation_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_OPERATION_PAGE_SIZE 4u
#define IRR_OPERATION_GENERATION_BYTES 32u

typedef struct {
    irr_operation_store_identity_t identity;
    uint8_t generation[IRR_OPERATION_GENERATION_BYTES];
    uint16_t total, offset, count;
    bool has_more;
    irr_operation_id_t retained_highwater_id;
    irr_operation_view_t entries[IRR_OPERATION_PAGE_SIZE];
} irr_operation_page_t;

/* Pure fixed-capacity retained projection, newest ID first. No media access.
 * Continuations require the previous logical projection digest; unrelated journal
 * appends do not invalidate otherwise identical rows. This is neither complete lifetime
 * history nor authentication/rollback protection. Failure clears the result. */
irr_operation_store_status_t irr_operation_query_page(
    const irr_operation_store_t *store, uint16_t offset,
    const uint8_t *expected_generation, irr_operation_page_t *out);

#ifdef __cplusplus
}
#endif
#endif

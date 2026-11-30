#include "operation_query.h"
#include "shared/comm/sha256.h"
#include <string.h>

static bool number(irr_sha256_ctx_t *hash, uint64_t value)
{
    uint8_t bytes[8];
    for (unsigned i = 0; i < sizeof(bytes); ++i) bytes[i] = (uint8_t)(value >> (8u * i));
    return irr_sha256_update(hash, bytes, sizeof(bytes));
}

static bool view_digest(irr_sha256_ctx_t *hash, const irr_operation_view_t *v)
{
    return number(hash, v->id) && number(hash, v->zone_id) &&
        number(hash, v->trigger) && number(hash, v->phase) && number(hash, v->outcome) &&
        number(hash, v->rejection) && number(hash, (uint64_t)v->accepted_us) &&
        number(hash, (uint64_t)v->started_us) && number(hash, (uint64_t)v->finished_us) &&
        number(hash, v->requested_ul) && number(hash, v->reserved_ul) &&
        number(hash, v->common_meter_ul) && number(hash, v->estimated_destination_ul) &&
        number(hash, v->uncertain_ul) && number(hash, v->isolation_quality) &&
        number(hash, v->queue_position) && number(hash, v->effective_revision) &&
        irr_sha256_update(hash, v->client_key.bytes, sizeof(v->client_key.bytes));
}

irr_operation_store_status_t irr_operation_query_page(
    const irr_operation_store_t *store, uint16_t offset,
    const uint8_t *expected_generation, irr_operation_page_t *out)
{
    if (!out) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    uint8_t expected[IRR_OPERATION_GENERATION_BYTES];
    if (expected_generation) {
        memcpy(expected, expected_generation, sizeof(expected));
        expected_generation = expected;
    }
    memset(out, 0, sizeof(*out));
    if (!store || (offset && !expected_generation)) return IRR_OPERATION_STORE_ERR_ARGUMENT;
    if (!store->ready || !store->journal.ready) return IRR_OPERATION_STORE_ERR_NOT_RECOVERED;
    if (!store->identity_required || !store->identity_seen ||
        !irr_operation_store_identity_valid(&store->expected_identity))
        return IRR_OPERATION_STORE_ERR_IDENTITY;

    uint16_t indexes[IRR_OPERATION_STORE_SLOTS], count = 0;
    for (uint16_t i = 0; i < IRR_OPERATION_STORE_SLOTS; ++i) {
        irr_operation_id_t id = store->entries[i].view.id;
        if (!id) continue;
        uint16_t position = count;
        while (position && store->entries[indexes[position - 1u]].view.id < id) {
            indexes[position] = indexes[position - 1u];
            --position;
        }
        if ((position && store->entries[indexes[position - 1u]].view.id == id) ||
            (position < count && store->entries[indexes[position]].view.id == id))
            return IRR_OPERATION_STORE_ERR_CORRUPT;
        indexes[position] = i;
        ++count;
    }

    irr_sha256_ctx_t hash;
    uint8_t generation[IRR_OPERATION_GENERATION_BYTES];
    static const char domain[] = "irr-retained-operation-page-v1";
    bool ok = irr_sha256_init(&hash) && irr_sha256_update(&hash, domain, sizeof(domain)) &&
        irr_sha256_update(&hash, store->expected_identity.bytes, sizeof(store->expected_identity.bytes)) &&
        number(&hash, count);
    for (uint16_t i = 0; ok && i < count; ++i)
        ok = view_digest(&hash, &store->entries[indexes[i]].view);
    if (!ok || !irr_sha256_final(&hash, generation)) return IRR_OPERATION_STORE_ERR_STATE;
    if (expected_generation && memcmp(expected_generation, generation, sizeof(generation)))
        return IRR_OPERATION_STORE_ERR_CONFLICT;
    if (offset > count) return IRR_OPERATION_STORE_ERR_ARGUMENT;

    out->identity = store->expected_identity;
    memcpy(out->generation, generation, sizeof(generation));
    out->total = count;
    out->offset = offset;
    out->retained_highwater_id = count ? store->entries[indexes[0]].view.id : 0;
    for (uint16_t i = offset; i < count && out->count < IRR_OPERATION_PAGE_SIZE; ++i)
        out->entries[out->count++] = store->entries[indexes[i]].view;
    out->has_more = (unsigned)offset + out->count < count;
    return IRR_OPERATION_STORE_OK;
}

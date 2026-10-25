#include "shared/comm/node_identity.h"

#include <string.h>

#include "shared/comm/crc24.h"

void irr_node_identity_make(irr_node_identity_t *out, uint32_t serial,
                            uint8_t role, uint8_t address)
{
    memset(out, 0, sizeof(*out));
    out->magic = IRR_NODE_IDENTITY_MAGIC;
    out->serial = serial;
    out->role = role;
    out->address = address;
    out->crc = irr_crc24((const uint8_t *)out, 12u);
}

bool irr_node_identity_valid(const irr_node_identity_t *in)
{
    uint32_t crc;

    if (in == NULL || in->magic != IRR_NODE_IDENTITY_MAGIC) {
        return false;
    }
    crc = irr_crc24((const uint8_t *)in, 12u);
    return crc == in->crc;
}

bool irr_node_identity_load(const irr_media_t *media, uint32_t offset,
                            irr_node_identity_t *out)
{
    if (media == NULL || out == NULL) {
        return false;
    }
    if (irr_media_read((irr_media_t *)media, offset, (uint8_t *)out,
                       sizeof(*out)) != IRR_MEDIA_OK) {
        return false;
    }
    return irr_node_identity_valid(out);
}

bool irr_node_identity_store(irr_media_t *media, uint32_t offset,
                             const irr_node_identity_t *in)
{
    if (media == NULL || in == NULL) {
        return false;
    }
    /* NOR/mcu flash: erase to 0xFF, then program (clear bits). */
    if (irr_media_erase(media, offset, IRR_NODE_IDENTITY_REGION_SIZE) !=
        IRR_MEDIA_OK) {
        return false;
    }
    return irr_media_write(media, offset, (const uint8_t *)in,
                           sizeof(*in)) == IRR_MEDIA_OK;
}

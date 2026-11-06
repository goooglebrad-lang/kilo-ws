#include "shared/control/zone.h"

#include <stddef.h>

bool irr_zone_id_valid(irr_zone_id_t id)
{
    return id != IRR_ZONE_ID_NONE;
}

bool irr_scope_valid(irr_scope_t scope)
{
    return scope == IRR_SCOPE_SYSTEM || scope == IRR_SCOPE_PC ||
           scope == IRR_SCOPE_LINE || scope == IRR_SCOPE_ZONE;
}

bool irr_network_type_valid(irr_network_type_t type)
{
    return type == IRR_NETWORK_NONE || type == IRR_NETWORK_PYRAMID ||
           type == IRR_NETWORK_TRUNK;
}

bool irr_zone_identity_valid(const irr_zone_identity_t *z)
{
    if (z == NULL) {
        return false;
    }
    if (!irr_zone_id_valid(z->zone_id)) {
        return false;
    }
    if (!irr_scope_valid(z->scope) || !irr_network_type_valid(z->network_type)) {
        return false;
    }
    if (z->physical_outlet > IRR_ZONE_PHYSICAL_OUTLET_MAX) {
        return false;
    }
    if (z->scope == IRR_SCOPE_ZONE && z->pc_serial == 0u) {
        return false; /* a zone destination must bind an owning PC */
    }
    if (z->network_type == IRR_NETWORK_TRUNK && z->vc_serial == 0u) {
        return false; /* a Trunk always flows through a VC */
    }
    return true;
}

int irr_zone_selfcheck(void)
{
    irr_zone_identity_t z;
    z.zone_id = 1ull;
    z.scope = IRR_SCOPE_ZONE;
    z.pc_serial = 100u;
    z.vc_serial = 200u;
    z.physical_outlet = 1u;
    z.network_type = IRR_NETWORK_TRUNK;
    return irr_zone_identity_valid(&z) ? 0 : 1;
}

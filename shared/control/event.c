#include "shared/control/event.h"

int irr_event_compare(const irr_event_t *a, const irr_event_t *b)
{
    if (a->time != b->time) {
        return (a->time < b->time) ? -1 : 1;
    }
    if (a->priority != b->priority) {
        return (a->priority < b->priority) ? -1 : 1;
    }
    if (a->device_id != b->device_id) {
        return (a->device_id < b->device_id) ? -1 : 1;
    }
    if (a->seq != b->seq) {
        return (a->seq < b->seq) ? -1 : 1;
    }
    return 0;
}

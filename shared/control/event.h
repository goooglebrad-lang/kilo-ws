#ifndef IRR_SHARED_CONTROL_EVENT_H
#define IRR_SHARED_CONTROL_EVENT_H

/**
 * @file event.h
 * @brief Event and command contract for the portable controller core.
 *
 * @req SIM-T-005
 *
 * Core controller functions consume timestamped events and produce bounded
 * commands plus a next deadline. Events are ordered by
 * (time_us, priority, device_id, seq) where a lower priority value is earlier
 * and seq is a monotonically increasing insertion counter that makes equal
 * timestamps fully deterministic.
 */

#include <stdint.h>

#include "shared/control/time.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Event categories consumed by the controller core. */
typedef enum {
    IRR_EVENT_NONE = 0,      /**< No event. */
    IRR_EVENT_TIMER,         /**< Controller deadline fired. */
    IRR_EVENT_COMMAND,       /**< External command from UI/other device. */
    IRR_EVENT_SENSOR,        /**< Sensor sample delivered. */
    IRR_EVENT_POWER,         /**< Power state / fault change. */
    IRR_EVENT_HAL_DONE,      /**< Asynchronous HAL operation completed. */
    IRR_EVENT_FAULT,         /**< Fault injected or reported. */
    IRR_EVENT_ASSERT          /**< Scenario assertion checkpoint. */
} irr_event_type_t;

/** @brief Priority values: a lower value is processed earlier at equal time. */
#define IRR_PRIORITY_POWER   0  /**< Power/fault changes first. */
#define IRR_PRIORITY_PHYSICAL 1 /**< Physical input updates. */
#define IRR_PRIORITY_DELIVERY 2 /**< Bus/sensor delivery. */
#define IRR_PRIORITY_CONTROL  3 /**< Controller timers. */
#define IRR_PRIORITY_ASSERT   4 /**< Assertions last. */

/**
 * @brief A scheduled controller event.
 *
 * The pair (time, priority, device_id, seq) defines a deterministic total
 * order; see @ref irr_event_compare.
 */
typedef struct {
    irr_time_us time;      /**< Virtual monotonic time the event is due. */
    uint8_t priority;      /**< Tie-break, lower first. */
    uint32_t device_id;    /**< Owning device/context. */
    uint64_t seq;          /**< Insertion sequence, assigned by the engine. */
    irr_event_type_t type; /**< Event category. */
    uint32_t data;         /**< Opaque payload (command id, sensor id, ...). */
} irr_event_t;

/**
 * @brief Deterministic total order over events.
 *
 * @param a  First event.
 * @param b  Second event.
 * @return   <0 if @p a orders before @p b, 0 if equal, >0 otherwise.
 *
 * @note Equal timestamps are resolved by priority, then device id, then the
 *       insertion sequence, so replay is deterministic.
 */
int irr_event_compare(const irr_event_t *a, const irr_event_t *b);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_CONTROL_EVENT_H */

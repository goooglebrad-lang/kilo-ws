#ifndef VC_H
#define VC_H

/*
 * Valve (flower) controller firmware - VC.
 *
 * Runs as one FreeRTOS task per VC instance. Responds to WC master requests on
 * the RS-485 bus: hello/identity, telemetry, valve open/close, self-test.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Start a VC instance with the given 0-based index (0..31). */
void vc_start(uint8_t index);

#ifdef __cplusplus
}
#endif

#endif /* VC_H */

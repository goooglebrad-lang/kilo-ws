#ifndef PC_H
#define PC_H

/*
 * Pump controller firmware - PC.
 *
 * Runs as a single FreeRTOS task. Modes: TEST / AUTO (autonomous) / SLAVE
 * (executive, driven by WC over RS-485). Implements pump redundancy and
 * pressure/flow feedback control at a simplified level.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pc_start(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_H */

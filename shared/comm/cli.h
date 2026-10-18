#ifndef IRR_SHARED_COMM_CLI_H
#define IRR_SHARED_COMM_CLI_H

/*
 * Standalone diagnostic CLI contract (S06).
 *
 * The optional host diagnostic tool is the sole master while connected and
 * uses the same packed codec + link frames as the controllers over a real
 * serial adapter (or the virtual transport for validation). Command set:
 *
 *   STATUS    read current state, lease and mode
 *   PROGRAM   program load / readback / enable
 *   TIME      get/set wall clock
 *   CONFIG    get/set controller configuration
 *   LOGS      retrieve logs and modes
 *
 * Detailed semantics follow at S13 (scheduling) and S19 (host update). The
 * full message catalog for these commands is defined on top of this codec.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IRR_CLI_STATUS = 0,
    IRR_CLI_PROGRAM = 1,
    IRR_CLI_TIME = 2,
    IRR_CLI_CONFIG = 3,
    IRR_CLI_LOGS = 4,
    IRR_CLI_MODE = 5,
    IRR_CLI_COUNT
} irr_cli_command_t;

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_CLI_H */

/**
 * @file flash_identity_stm32g0.c
 * @brief STM32G0 node-identity flash media (read-only).
 */

// REQ: COM-T-010

#include "shared/comm/node_identity.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * STM32G0 node-identity flash media (read-only).
 *
 * The internal flash is memory-mapped at 0x08000000; the identity record lives
 * at a fixed offset in the bootloader-reserved region below the application
 * (0x08004000). The firmware only *reads* it — the host `node_id_builder`
 * writes it into the flash image at programming time.
 */

#define IRR_STM32_FLASH_BASE 0x08000000u
#define IRR_NODE_IDENTITY_FLASH_OFFSET 0u

static irr_media_t g_identity_media;
static bool g_identity_ready = false;

/**
 * @brief Return the flash media covering the node-identity record region.
 * @note The media points at memory-mapped flash; the firmware only reads it.
 */
const irr_media_t *irr_platform_flash_media(void)
{
    if (!g_identity_ready) {
        irr_media_init(&g_identity_media, IRR_MEDIA_NOR,
                       (uint8_t *)(IRR_STM32_FLASH_BASE +
                                   IRR_NODE_IDENTITY_FLASH_OFFSET),
                       IRR_NODE_IDENTITY_REGION_SIZE, 64u);
        g_identity_ready = true;
    }
    return &g_identity_media;
}

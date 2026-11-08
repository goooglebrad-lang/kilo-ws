/* Host "node identity builder": writes a per-node RS-485 identity record
 * (serial + role + address) into a flash image at a reserved offset, so a fleet
 * can be programmed with unique addresses without recompiling.
 *
 * Usage:
 *   node_id_builder --serial N --role vc|pc --address A [--image file.bin] [--offset 0]
 *
 * With --image, the record is erase-programmed into the file at `offset`
 * (NOR semantics); the file is created if absent. Without --image, the 16-byte
 * record is printed as hex to stdout.
 */

// REQ: COM-T-010 — host node identity image builder
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared/comm/node_identity.h"

#define IMAGE_CAP (1u << 20) /* 1 MiB */

static void usage(void)
{
    fprintf(stderr,
            "usage: node_id_builder --serial N --role vc|pc --address A "
            "[--image file.bin] [--offset 0]\n");
}

int main(int argc, char **argv)
{
    uint32_t serial = 0;
    uint8_t role = 0;
    uint8_t address = 0;
    int have_serial = 0, have_role = 0, have_address = 0;
    const char *image = NULL;
    long offset = 0;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--serial") == 0 && i + 1 < argc) {
            serial = (uint32_t)strtoul(argv[++i], NULL, 0);
            have_serial = 1;
        } else if (strcmp(argv[i], "--role") == 0 && i + 1 < argc) {
            const char *r = argv[++i];
            role = (strcmp(r, "pc") == 0) ? 1u : 0u;
            have_role = 1;
        } else if (strcmp(argv[i], "--address") == 0 && i + 1 < argc) {
            address = (uint8_t)strtoul(argv[++i], NULL, 0);
            have_address = 1;
        } else if (strcmp(argv[i], "--image") == 0 && i + 1 < argc) {
            image = argv[++i];
        } else if (strcmp(argv[i], "--offset") == 0 && i + 1 < argc) {
            offset = strtol(argv[++i], NULL, 0);
        } else {
            usage();
            return 2;
        }
    }

    if (!have_serial || !have_role || !have_address) {
        usage();
        return 2;
    }
    if (address == 0) {
        fprintf(stderr, "node_id_builder: address must be non-zero\n");
        return 2;
    }
    if (offset < 0 || offset + IRR_NODE_IDENTITY_REGION_SIZE > IMAGE_CAP) {
        fprintf(stderr, "node_id_builder: offset out of range\n");
        return 2;
    }

    irr_node_identity_t id;
    irr_node_identity_make(&id, serial, role, address);

    if (image == NULL) {
        const uint8_t *p = (const uint8_t *)&id;
        for (size_t k = 0; k < sizeof(id); k++) {
            printf("%02x", p[k]);
        }
        printf("\n");
        return 0;
    }

    FILE *f = fopen(image, "rb+");
    if (f == NULL) {
        f = fopen(image, "wb+");
    }
    if (f == NULL) {
        perror("node_id_builder: fopen");
        return 1;
    }

    static uint8_t backing[IMAGE_CAP];
    memset(backing, 0xFF, sizeof(backing));

    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0 || len > (long)IMAGE_CAP) {
        fprintf(stderr, "node_id_builder: image too large\n");
        fclose(f);
        return 1;
    }
    if (len > 0) {
        size_t n = fread(backing, 1u, (size_t)len, f);
        (void)n;
    }

    irr_media_t media;
    irr_media_init(&media, IRR_MEDIA_NOR, backing, IMAGE_CAP, 64u);
    if (!irr_node_identity_store(&media, (uint32_t)offset, &id)) {
        fprintf(stderr, "node_id_builder: store failed\n");
        fclose(f);
        return 1;
    }

    fseek(f, 0, SEEK_SET);
    size_t out_len = (offset + IRR_NODE_IDENTITY_REGION_SIZE > len)
                         ? (size_t)(offset + IRR_NODE_IDENTITY_REGION_SIZE)
                         : (size_t)len;
    if (fwrite(backing, 1u, out_len, f) != out_len) {
        perror("node_id_builder: fwrite");
        fclose(f);
        return 1;
    }
    fclose(f);
    return 0;
}

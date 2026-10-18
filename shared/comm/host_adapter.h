#ifndef IRR_SHARED_COMM_HOST_ADAPTER_H
#define IRR_SHARED_COMM_HOST_ADAPTER_H

/*
 * Host serial-adapter contract for the standalone diagnostic CLI.
 *
 * A host tool attaches as one node on the bus and speaks the same C link
 * frames as the controllers; it is the sole master while connected. The
 * interface is transport-agnostic so the same CLI drives a real USB/serial
 * adapter (S19) or the virtual bus (used for validation now).
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IRR_HOST_ADAPTER_OK 0
#define IRR_HOST_ADAPTER_ERR_OPEN (-1)
#define IRR_HOST_ADAPTER_ERR_TX (-2)
#define IRR_HOST_ADAPTER_ERR_RX (-3)
#define IRR_HOST_ADAPTER_ERR_BUSY (-4)

typedef struct {
    void *ctx;
    int (*open)(void *ctx);
    int (*write_frame)(void *ctx, const uint8_t *data, size_t len);
    int (*read_frame)(void *ctx, uint8_t *buf, size_t buf_size, size_t *len);
    int (*close)(void *ctx);
} irr_host_adapter_t;

/* ---- virtual-bus adapter ---------------------------------------------- */

struct irr_bus; /* forward declaration */

typedef struct {
    struct irr_bus *bus;
    uint8_t addr;
} irr_virtual_adapter_ctx_t;

/* Initializes an adapter backed by the virtual bus; addr must be a node that
 * has been added with irr_bus_add_node. */
void irr_virtual_adapter_init(irr_host_adapter_t *adapter,
                              irr_virtual_adapter_ctx_t *ctx, struct irr_bus *bus,
                              uint8_t addr);

#ifdef __cplusplus
}
#endif

#endif /* IRR_SHARED_COMM_HOST_ADAPTER_H */

#include "bus.h"

#include "../shared/comm/comm.h"

#include <stdlib.h>
#include <string.h>

void bus_init(rs485_bus_t *b)
{
    memset(b, 0, sizeof(*b));
    pthread_mutex_init(&b->lock, NULL);
    b->rng_state = 0x9E3779B97F4A7C15ull;
}

void bus_seed(rs485_bus_t *b, uint64_t seed)
{
    b->rng_state = seed ? seed : 0x9E3779B97F4A7C15ull;
}

uint32_t bus_rand(rs485_bus_t *b, uint32_t bound)
{
    /* xorshift64* */
    uint64_t x = b->rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    b->rng_state = x;
    uint64_t r = x * 0x2545F4914F6CDD1Dull;
    return bound ? (uint32_t)(r % bound) : 0;
}

int bus_attach(rs485_bus_t *b, uint8_t addr, hal_uart_rx_cb_t cb, void *ctx)
{
    pthread_mutex_lock(&b->lock);
    if (b->count >= BUS_MAX_NODES) {
        pthread_mutex_unlock(&b->lock);
        return -1;
    }
    /* replace an existing node with the same addr */
    for (int i = 0; i < b->count; i++) {
        if (b->nodes[i].present && b->nodes[i].addr == addr) {
            b->nodes[i].cb = cb;
            b->nodes[i].ctx = ctx;
            pthread_mutex_unlock(&b->lock);
            return 0;
        }
    }
    bus_node_t *n = &b->nodes[b->count++];
    n->addr = addr;
    n->cb = cb;
    n->ctx = ctx;
    n->present = 1;
    pthread_mutex_unlock(&b->lock);
    return 0;
}

void bus_detach(rs485_bus_t *b, uint8_t addr)
{
    pthread_mutex_lock(&b->lock);
    for (int i = 0; i < b->count; i++) {
        if (b->nodes[i].addr == addr) {
            b->nodes[i].present = 0;
            break;
        }
    }
    pthread_mutex_unlock(&b->lock);
}

void bus_send(rs485_bus_t *b, uint8_t src, const uint8_t *data, uint32_t len)
{
    if (len > COMM_MAX_FRAME)
        return;

    pthread_mutex_lock(&b->lock);
    b->tx_count++;

    for (int i = 0; i < b->count; i++) {
        bus_node_t *n = &b->nodes[i];
        if (!n->present || n->addr == src)
            continue;

        /* fault injection: drop */
        if (b->drop_permille && bus_rand(b, 1000) < b->drop_permille) {
            b->drop_count++;
            continue;
        }

        /* fault injection: corrupt (flip a byte in the copy) */
        if (b->corrupt_permille && bus_rand(b, 1000) < b->corrupt_permille) {
            uint8_t copy[COMM_MAX_FRAME];
            memcpy(copy, data, len);
            uint32_t idx = bus_rand(b, len ? len : 1);
            copy[idx] ^= (uint8_t)(1u << (bus_rand(b, 8)));
            b->corrupt_count++;
            if (n->cb)
                n->cb(n->ctx, copy, len);
            continue;
        }

        if (n->cb)
            n->cb(n->ctx, data, len);
        b->delivered_count++;
    }

    pthread_mutex_unlock(&b->lock);
}

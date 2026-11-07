/**
 * @file mem.c
 * @brief Minimal libc memory routines for -nostdlib bare-metal builds.
 *
 * FreeRTOS and the application call memcpy/memset/memmove; the full newlib
 * libc is intentionally not linked into these resource-constrained skeletons.
 */

#include <stddef.h>

/**
 * @brief Copy @p n bytes from @p src to @p dst.
 * @note The regions must not overlap; use @ref memmove for overlapping copies.
 */
void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

/**
 * @brief Fill @p n bytes at @p dst with the byte value @p c.
 */
void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    while (n--) {
        *d++ = (unsigned char)c;
    }
    return dst;
}

/**
 * @brief Copy @p n bytes from @p src to @p dst, allowing overlap.
 * @note Copies backwards when @p dst is at or after @p src so overlapping
 *       regions are preserved.
 */
void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s) {
        while (n--) {
            *d++ = *s++;
        }
    } else {
        d += n;
        s += n;
        while (n--) {
            *--d = *--s;
        }
    }
    return dst;
}

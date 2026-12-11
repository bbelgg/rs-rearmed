// The renderer's 64-bit hash of bytes, one copy for every backend: the Metal core's maps and disk cache
// (mtl_context.m's rsm_hash), and the hash of a texture by which a mod names it to the render API (rs_render.h), the
// same on the Metal core and on Linux's OpenGL (linux/gl/render_gl.c). A mod lists those hashes, and the disk cache
// keeps them: changing the function changes every one.
//
// FNV-1a's constants over the bytes 8 at a time (each word read in the machine's order, little-endian on every machine
// the project runs on, and mixed down), then over the bytes left one at a time; never 0.
#ifndef RS_HASH_H
#define RS_HASH_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static inline uint64_t rs_hash(const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    uint64_t h = 1469598103934665603ull;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        memcpy(&v, b + i, 8);
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    for (; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    h ^= h >> 32;
    return h ? h : 1;
}

#endif

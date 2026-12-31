/* Shared UE4 PSML texture checks. Used by both the renderer and host diagnostics. */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum {
    UE4_RGBA16_FLOAT = 71,
    UE4_RG16_UNORM = 23,
    UE4_RGBA16_UNORM = 65,
    UE4_DCC_WRITE = 1u << 20,
    /* GFX10 SQ_IMG_RSRC_WORD6 for the captured UE4 render targets:
     * 256 B uncompressed, 128 B compressed, pipe aligned, DCC, alpha MSB.
     * The top byte and word 7 hold the metadata address. */
    UE4_DCC_LAYOUT = (2u << 15) | (1u << 17) | (1u << 19) | (1u << 21) | (1u << 22)
};

static inline unsigned ue4_format(const uint32_t *t) {
    return (t[1] >> 20) & 511u;
}

static inline uint32_t ue4_width(const uint32_t *t) {
    return ((t[1] >> 30) | ((t[2] & 4095u) << 2)) + 1u;
}

static inline uint32_t ue4_height(const uint32_t *t) {
    return ((t[2] >> 14) & 16383u) + 1u;
}

static inline uint64_t ue4_base(const uint32_t *t) {
    return ((uint64_t)(t[1] & 255u) << 40) | ((uint64_t)t[0] << 8);
}

static inline uint64_t ue4_meta(const uint32_t *t) {
    return ((uint64_t)t[7] << 16) | ((t[6] >> 24) << 8);
}

/* Return the native fallback reason, or zero. Never clear metadata to pretend
 * a compressed allocation is uncompressed. Only accept the UE4 trailing-DCC layout. */
static inline unsigned ue4_texture_check(const uint32_t tex[4][8],
                                         uint32_t iw, uint32_t ih, uint32_t ow, uint32_t oh) {
    const uint32_t *out = tex[0];
    uint64_t base = ue4_base(out), meta = ue4_meta(out);
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t *t = tex[i];
        if (!t[0] || (i && (ue4_base(t) == base || ue4_meta(t) == base ||
            (meta && (ue4_base(t) == meta || ue4_meta(t) == meta))))) return 6;
        if (ue4_width(t) < (i ? iw : ow) || ue4_height(t) < (i ? ih : oh)) return 7;
    }
    if (!out[6] && !out[7]) return 0;
    if (ue4_format(out) != UE4_RGBA16_FLOAT || ue4_format(tex[1]) != UE4_RGBA16_FLOAT ||
        (out[6] & (0x00ffffffu & ~UE4_DCC_WRITE)) != UE4_DCC_LAYOUT) return 11;
    /* Single 2D level, no array slices. The metadata must follow at least
     * the entire FP16 image. Padded extents can exceed the active viewport. */
    unsigned swizzle = (out[3] >> 20) & 31u;
    if ((out[3] >> 28) != 9 || !swizzle || (out[3] & 0x000ff000u) ||
        (out[4] & 0x1fff1fffu) || (out[5] & 0xf0u)) return 11;
    uint64_t bytes = (uint64_t)ue4_width(out) * ue4_height(out) * 8u;
    if (!meta || meta < base + bytes || (meta & 0xffffu)) return 12;
    for (unsigned i = 1; i < 4; ++i) {
        uint64_t input = ue4_base(tex[i]), input_meta = ue4_meta(tex[i]);
        if ((input >= base && input <= meta) ||
            (input_meta >= base && input_meta <= meta)) return 6;
    }
    return 0;
}

/* Only the private output view is used for stores. Preserve all address bits,
 * block sizes, swizzles and the read-only input views exactly as supplied. */
static inline uint32_t ue4_store_word6(uint32_t word6) {
    return word6 ? word6 | UE4_DCC_WRITE : 0;
}

static inline void ue4_copy_dispatch_views(uint32_t dst[4][8], const uint32_t src[4][8]) {
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++)
            dst[i][j] = src[i][j];
    dst[0][6] = ue4_store_word6(dst[0][6]);
}

static inline int ue4_velocity_unorm(const uint32_t *t) {
    return ue4_format(t) == UE4_RG16_UNORM || ue4_format(t) == UE4_RGBA16_UNORM;
}

static inline int ue4_command_fits(uintptr_t top, uintptr_t end, size_t bytes) {
    if (!top || top > UINTPTR_MAX - 7u) return 0;
    uintptr_t aligned = (top + 7u) & ~(uintptr_t)7u;
    return aligned <= end && bytes <= end - aligned;
}

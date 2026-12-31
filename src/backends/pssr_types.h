/* PS5 Pro PSSR (libScePsmlMfsr*.prx) backend interface scaffold.
 *
 * Titles without native PSSR (e.g. FSR 2/3/4, RS/TSR, or TAA games like
 * Cyberpunk 2077: Ultimate Edition) can route their hooked upscaler pass
 * to either QSSR (base PS5 + Pro) or PSSR (PS5 Pro ML hardware) through
 * a unified frame descriptor.
 */
#pragma once
#include <stdint.h>

struct pssr_frame_inputs {
    const uint32_t *output_color;   /* SceAgc::Core::Texture descriptor (8 dwords) */
    const uint32_t *input_color;    /* Jittered scene color */
    const uint32_t *depth;          /* Scene depth */
    const uint32_t *motion_vectors; /* Per-pixel motion vectors */
    uint32_t render_w, render_h;
    uint32_t output_w, output_h;
    float jitter_x, jitter_y;
    float near_plane, far_plane;
    float sharpness;
    uint8_t reset_history;
    uint8_t reversed_depth;
};

/* PSML dispatch parameters. Engine-specific frame layouts must be converted first. */
#pragma once
#include <stddef.h>
#include <stdint.h>

struct psml_dispatch_params {
    const uint32_t *m_outputColor;       /* +0x00 */
    const uint32_t *m_color;             /* +0x08 */
    const uint32_t *m_motionVectors;     /* +0x10 */
    const uint32_t *m_depth;             /* +0x18 */
    const uint32_t *m_exposure;          /* +0x20 */
    const uint32_t *m_smallParticleMask; /* +0x28 */
    uint32_t m_preExposure;              /* +0x30 */
    uint32_t m_renderRect_x;             /* +0x34 */
    uint32_t m_renderRect_y;             /* +0x38 */
    uint32_t m_renderRect_w;             /* +0x3c */
    uint32_t m_renderRect_h;             /* +0x40 */
    uint32_t m_jitter_x;                 /* +0x44 */
    uint32_t m_jitter_y;                 /* +0x48 */
    uint32_t m_mvScale_x;                /* +0x4c */
    uint32_t m_mvScale_y;                /* +0x50 */
    uint32_t m_mvOffset_x;               /* +0x54 */
    uint32_t m_mvOffset_y;               /* +0x58 */
    uint32_t m_nearZ;                    /* +0x5c */
    uint32_t m_farZ;                     /* +0x60 */
    uint8_t  m_reset;                    /* +0x64 */
    uint8_t  m_reserved1;                /* +0x65 */
    uint8_t  m_perceptualEncoding;       /* +0x66 */
    uint8_t  m_smallParticleMaskBitMask; /* +0x67 */
    uint32_t m_optionFlags;              /* +0x68 */
    uint32_t m_sharpness;                /* +0x6c */
};
_Static_assert(sizeof(struct psml_dispatch_params) == 0x70, "PSML dispatch params size");
_Static_assert(offsetof(struct psml_dispatch_params, m_motionVectors) == 0x10 &&
               offsetof(struct psml_dispatch_params, m_depth) == 0x18, "PSML input order");
_Static_assert(offsetof(struct psml_dispatch_params, m_optionFlags) == 0x68, "PSML flags");

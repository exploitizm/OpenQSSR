/* Shared host <-> device state for Cyberpunk 2077 (Native PSSR -> PSML 2b / QSSR). */
#pragma once
#include <stddef.h>
#include <stdint.h>

struct cp_psml_dispatch {
    const uint32_t *m_outputColor;       /* +0x00 */
    const uint32_t *m_color;             /* +0x08 */
    const uint32_t *m_depth;             /* +0x10 */
    const uint32_t *m_motionVectors;     /* +0x18 */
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
_Static_assert(sizeof(struct cp_psml_dispatch) == 0x70, "PSML dispatch params size");

struct cp_qs_api {
    int (*initialize)(void);
    int (*shared_size)(void *, const void *);
    int (*shared_create)(void **, const void *);
    int (*shared_release)(void *);
    int (*context_size)(void *, const void *);
    int (*context_create)(void **, const void *);
    int (*context_release)(void *);
    int (*dispatch)(void *context, void *commands, const void *parameters);
};

enum cp_qs_phase {
    CP_PHASE_IDLE = 0,
    CP_PHASE_LOADING,
    CP_PHASE_LINKING,
    CP_PHASE_READY,
    CP_PHASE_DRAWING,
    CP_PHASE_DISPATCH_ERR,
    CP_PHASE_UNAVAILABLE,
};

struct cp_qs_report {
    uint8_t  enabled;
    volatile uint8_t phase;
    uint8_t  active;
    uint8_t  pad0;
    int32_t  error;
    int32_t  module;
    volatile uint32_t linked;
    uint32_t frames;
    uint32_t skipped;
    uint32_t view_w, view_h;
    uint32_t out_w, out_h;
    uint32_t command_bytes;
    uint32_t sharpness; /* float bits (0 = use game's native sharpness) */
};

struct cp_qs_state {
    struct cp_qs_report report;
    struct cp_qs_api api;
    char module[64];
};
_Static_assert(sizeof(struct cp_qs_state) <= 0x600, "CP2077 state fits in 0x600-byte .bss cave");

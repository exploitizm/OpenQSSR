/* Shared host <-> device state for Stellar Blade (UE4 TAAU -> PSML 2b / QSSR). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "common/paths.h"
#include "backends/pssr_exports.h"

struct sb_qs_requirement { uint64_t bytes, alignment, count; };
struct sb_qs_region { uint64_t address, bytes; };
struct sb_qs_shared {
    uint64_t reserved;
    struct sb_qs_region *regions;
    uint64_t count;
    uint16_t width, height;
    uint32_t pad;
};
struct sb_qs_params {
    uint64_t reserved;
    void *shared;
    struct sb_qs_region *regions;
    uint64_t count;
    const char *label;
    uint16_t width, height;
    uint32_t flags;
};
_Static_assert(sizeof(struct sb_qs_shared) == 32 && offsetof(struct sb_qs_shared, width) == 24, "PSML shared");
_Static_assert(sizeof(struct sb_qs_params) == 48 && offsetof(struct sb_qs_params, width) == 40, "PSML params");

struct sb_psml_dispatch {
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
_Static_assert(sizeof(struct sb_psml_dispatch) == 0x70, "PSML dispatch params size");
_Static_assert(offsetof(struct sb_psml_dispatch, m_outputColor) == 0x00 &&
               offsetof(struct sb_psml_dispatch, m_color) == 0x08 &&
               offsetof(struct sb_psml_dispatch, m_motionVectors) == 0x10 &&
               offsetof(struct sb_psml_dispatch, m_depth) == 0x18, "PSML texture order");

struct sb_qs_api {
    int (*initialize)(void);
    int (*shared_size)(struct sb_qs_requirement *, const struct sb_qs_shared *);
    int (*shared_create)(void **, const struct sb_qs_shared *);
    int (*shared_release)(void *);
    int (*context_size)(struct sb_qs_requirement *, const struct sb_qs_params *);
    int (*context_create)(void **, const struct sb_qs_params *);
    int (*context_release)(void *);
    int (*dispatch)(void *context, void *commands, const void *parameters);
    int (*command_size)(void *context, uint32_t *dwords_out);
    int (*dispatch_cmd)(void *context, struct pssr_cmd_buf *buf, const void *parameters);
};

enum sb_qs_phase {
    SB_PHASE_IDLE = 0,
    SB_PHASE_LOADING,
    SB_PHASE_LINKING,
    SB_PHASE_INIT,
    SB_PHASE_SHARED_SIZE,
    SB_PHASE_SHARED_CREATE,
    SB_PHASE_CONTEXT_SIZE,
    SB_PHASE_ALLOCATE,
    SB_PHASE_MAP,
    SB_PHASE_CONTEXT_CREATE,
    SB_PHASE_READY,
    SB_PHASE_DRAWING,
    SB_PHASE_DISPATCH_ERR,
    SB_PHASE_UNAVAILABLE,
};

struct sb_qs_report {
    uint8_t  enabled;
    volatile uint8_t phase;
    uint8_t  active;
    uint8_t  requested;
    int32_t  error;
    int32_t  module;
    volatile uint32_t linked;
    uint32_t frames;
    uint32_t skipped;
    uint32_t reason;
    uint32_t view_w, view_h;
    uint32_t out_w, out_h;
    uint64_t bytes;
    uint32_t command_bytes;
    uint32_t sharpness;
    uint32_t has_downsampled;
    uint32_t textures[4][8];
    uint32_t context_w, context_h;
};

struct sb_qs_state {
    struct sb_qs_report report;
    struct sb_qs_api api;
    /* Dynamically resolved libkernel/sysmodule functions (written by host core.c). */
    int (*load_module)(const char *, size_t, const void *, uint32_t, const void *, int *);
    int (*map_dm2)(void **, size_t, int, int, int, int64_t, size_t);
    int (*sysmod_load)(uint32_t id);
    uint32_t use_pssr;
    uint32_t start_disabled;
    uint32_t force_velocity;
    uint32_t screen_pct_bits;
    uint32_t pad0;
    uint32_t mv_scale_x, mv_scale_y;
    uint32_t mv_offset_x, mv_offset_y;
    int64_t  phys_addr;
    uint64_t va_addr;
    uint64_t region_bytes;
    void    *shared;
    void    *context;
    const void *rhi_vtable[2];
    char     module[64];
    char     label[16];
};
_Static_assert(sizeof(struct sb_qs_state) <= 0x600, "Stellar Blade state fits in 0x600-byte .bss cave");

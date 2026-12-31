/* Shared host <-> device state for Stray (UE4.27 TAAU -> PSML 2b / QSSR). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "common/paths.h"
#include "backends/pssr_exports.h"

/* PSML 2b API structures (identical to libScePsmlMfsr2b.prx ABI). */
struct stray_qs_requirement { uint64_t bytes, alignment, count; };
struct stray_qs_region { uint64_t address, bytes; };
struct stray_qs_shared {
    uint64_t reserved;
    struct stray_qs_region *regions;
    uint64_t count;
    uint16_t width, height;
    uint32_t pad;
};
struct stray_qs_params {
    uint64_t reserved;
    void *shared;
    struct stray_qs_region *regions;
    uint64_t count;
    const char *label;
    uint16_t width, height;
    uint32_t flags;
};
_Static_assert(sizeof(struct stray_qs_shared) == 32 && offsetof(struct stray_qs_shared, width) == 24, "PSML shared");
_Static_assert(sizeof(struct stray_qs_params) == 48 && offsetof(struct stray_qs_params, width) == 40, "PSML params");

/* sce::Psml::Mfsr2::DispatchParameters (112 bytes, verified against libScePsmlMfsr2b.prx). */
struct stray_psml_dispatch {
    const uint32_t *m_outputColor;       /* +0x00 */
    const uint32_t *m_color;             /* +0x08 */
    const uint32_t *m_motionVectors;     /* +0x10 */
    const uint32_t *m_depth;             /* +0x18 */
    const uint32_t *m_exposure;          /* +0x20 */
    const uint32_t *m_smallParticleMask; /* +0x28 */
    uint32_t m_preExposure;              /* +0x30 (float bits) */
    uint32_t m_renderRect_x;             /* +0x34 */
    uint32_t m_renderRect_y;             /* +0x38 */
    uint32_t m_renderRect_w;             /* +0x3c */
    uint32_t m_renderRect_h;             /* +0x40 */
    uint32_t m_jitter_x;                 /* +0x44 (float bits) */
    uint32_t m_jitter_y;                 /* +0x48 (float bits) */
    uint32_t m_mvScale_x;                /* +0x4c (float bits) */
    uint32_t m_mvScale_y;                /* +0x50 (float bits) */
    uint32_t m_mvOffset_x;               /* +0x54 (float bits) */
    uint32_t m_mvOffset_y;               /* +0x58 (float bits) */
    uint32_t m_nearZ;                    /* +0x5c (float bits) */
    uint32_t m_farZ;                     /* +0x60 (float bits) */
    uint8_t  m_reset;                    /* +0x64 */
    uint8_t  m_reserved1;                /* +0x65 (must be 0) */
    uint8_t  m_perceptualEncoding;       /* +0x66 (0 = kLinear) */
    uint8_t  m_smallParticleMaskBitMask; /* +0x67 (must be 0 when mask is NULL) */
    uint32_t m_optionFlags;              /* +0x68 (bit0=DepthInv, bit1=AutoExp, bit3=Sharpen) */
    uint32_t m_sharpness;                /* +0x6c (float bits 0..1) */
};
_Static_assert(sizeof(struct stray_psml_dispatch) == 0x70, "PSML dispatch params size");
_Static_assert(offsetof(struct stray_psml_dispatch, m_outputColor) == 0x00 &&
               offsetof(struct stray_psml_dispatch, m_color) == 0x08 &&
               offsetof(struct stray_psml_dispatch, m_motionVectors) == 0x10 &&
               offsetof(struct stray_psml_dispatch, m_depth) == 0x18, "PSML texture order");
_Static_assert(offsetof(struct stray_psml_dispatch, m_optionFlags) == 0x68, "PSML optionFlags offset");

struct stray_qs_api {
    int (*initialize)(void);
    int (*shared_size)(struct stray_qs_requirement *, const struct stray_qs_shared *);
    int (*shared_create)(void **, const struct stray_qs_shared *);
    int (*shared_release)(void *);
    int (*context_size)(struct stray_qs_requirement *, const struct stray_qs_params *);
    int (*context_create)(void **, const struct stray_qs_params *);
    int (*context_release)(void *);
    int (*dispatch)(void *context, void *commands, const void *parameters);
    int (*command_size)(void *context, uint32_t *dwords_out);
    int (*dispatch_cmd)(void *context, struct pssr_cmd_buf *buf, const void *parameters);
};

enum stray_qs_phase {
    STRAY_PHASE_IDLE = 0,
    STRAY_PHASE_LOADING,
    STRAY_PHASE_LINKING,
    STRAY_PHASE_INIT,
    STRAY_PHASE_SHARED_SIZE,
    STRAY_PHASE_SHARED_CREATE,
    STRAY_PHASE_CONTEXT_SIZE,
    STRAY_PHASE_ALLOCATE,
    STRAY_PHASE_MAP,
    STRAY_PHASE_CONTEXT_CREATE,
    STRAY_PHASE_READY,
    STRAY_PHASE_DRAWING,
    STRAY_PHASE_DISPATCH_ERR,
    STRAY_PHASE_UNAVAILABLE,
};

/* Sticky milestones survive transitions shorter than a host polling interval. */
enum stray_checkpoint {
    ST_ENTER, ST_DIMENSIONS_OK, ST_SETTINGS_DONE, ST_TEXTURES_OK,
    ST_LOAD_BEGIN, ST_LOAD_END, ST_SHARED_EMPTY, ST_CONTEXT_OK, ST_QUEUED,
    ST_DISPATCH_BEGIN, ST_DISPATCH_END, ST_POST_DONE, ST_CHECKPOINT_COUNT
};
_Static_assert(ST_CHECKPOINT_COUNT <= 32, "checkpoint mask");

struct stray_qs_report {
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
    uint32_t checkpoints;
    int32_t load_rc, start_rc;
    uint32_t failed_phase;
    int32_t cleanup_rc;
    uint32_t context_w, context_h;
};

struct stray_qs_state {
    struct stray_qs_report report;
    struct stray_qs_api api;
    int (*sysmod_load)(uint32_t id);
    uint32_t use_pssr;
    uint32_t start_disabled;
    uint32_t force_velocity;
    uint32_t screen_pct_bits; /* 0 = leave game default, else float bits (e.g. 50.0f..100.0f) */
    uint32_t pad0;
    uint32_t mv_scale_x, mv_scale_y;   /* float bits (0 = auto) */
    uint32_t mv_offset_x, mv_offset_y; /* float bits */
    int64_t  phys_addr;
    uint64_t va_addr;
    uint64_t region_bytes;
    void    *shared;
    void    *context;
    const void *rhi_vtable[2]; /* populated at runtime with PC-relative fn ptrs (ASLR-safe) */
    char     module[64];
    char     label[16];
};
_Static_assert(sizeof(struct stray_qs_state) <= 0x600, "Stray state fits in 0x600-byte .bss cave");

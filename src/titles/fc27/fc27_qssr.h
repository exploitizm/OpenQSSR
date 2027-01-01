/* Shared host <-> device state for EA SPORTS FC 27 (native PSSR v1 -> PSML 2b / QSSR). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "backends/psml_dispatch.h"
#include "backends/qssr_types.h"

/* Zero-initialize when creating or replacing a context. */
struct fc27_renderer {
    void *context;
    int (*dispatch)(void *, void *, const void *);
    int history_valid;
};

/* sharpness_bits encodes an IEEE-754 float in [0,1]. */
int fc27_dispatch(struct fc27_renderer *r, void *commands,
                  const struct psml_dispatch_params *input, uint32_t sharpness_bits);

/* scePsmlMfsrGetDispatchMfsrPacket1100 parameters, as the render module fills them. */
struct fc27_v1_dispatch {
    const uint32_t *output;        /* +0x00 */
    const uint32_t *color;         /* +0x08 */
    const uint32_t *motion;        /* +0x10 */
    const uint32_t *prev_depth;    /* +0x18, never set by FC 27 */
    const uint32_t *depth;         /* +0x20 */
    const uint32_t *exposure;      /* +0x28 */
    const uint32_t *reactive_mask; /* +0x30 */
    const uint32_t *prev_motion;   /* +0x38, never set by FC 27 */
    uint32_t reserved40[9];        /* +0x40 */
    uint32_t pre_exposure;         /* +0x64 */
    uint32_t nits;                 /* +0x68 */
    uint32_t projection[16];       /* +0x6c */
    uint32_t camera_axes[9];       /* +0xac */
    uint64_t camera_position[3];   /* +0xd0, doubles */
    uint32_t near_z, far_z;        /* +0xe8 */
    uint32_t render_w, render_h;   /* +0xf0 */
    uint32_t render_x, render_y;   /* +0xf8 */
    uint32_t jitter_x, jitter_y;   /* +0x100, render pixels */
    uint32_t mv_scale_x, mv_scale_y;   /* +0x108, to render pixels */
    uint32_t mv_offset_x, mv_offset_y; /* +0x110 */
    uint32_t reserved118;          /* +0x118 */
    uint8_t reset, pad11d[3];      /* +0x11c */
    uint32_t flags;                /* +0x120 */
};
_Static_assert(offsetof(struct fc27_v1_dispatch, pre_exposure) == 0x64 &&
               offsetof(struct fc27_v1_dispatch, camera_position) == 0xd0 &&
               offsetof(struct fc27_v1_dispatch, render_w) == 0xf0 &&
               offsetof(struct fc27_v1_dispatch, jitter_x) == 0x100 &&
               offsetof(struct fc27_v1_dispatch, reset) == 0x11c &&
               offsetof(struct fc27_v1_dispatch, flags) == 0x120, "PSSR v1 dispatch layout");
#define FC27_V1_REVERSED_DEPTH 0x8000u

/* scePsmlMfsr*Context*1100 parameters. Only the fields that 2b needs. */
struct fc27_v1_context {
    uint64_t reserved;
    struct qs_region *regions; /* +0x08 */
    uint64_t count;            /* +0x10 */
    uint16_t width, height;    /* +0x18, output size */
};
_Static_assert(offsetof(struct fc27_v1_context, width) == 0x18, "PSSR v1 context layout");

/* Frostbite render settings read and written by the mode hook. */
#define FC27_SET_MODE     0xccu  /* TemporalUpsampleMode: class << 8 | quality */
#define FC27_SET_AA       0x1c0u /* 2 = temporal upsampling */
#define FC27_SET_REVISION 0x1d8u
#define FC27_MODE_PSSR    0x700u
#define FC27_MODE_FSR3    0x800u

enum fc27_phase {
    FC27_PHASE_IDLE = 0,     /* the game has not selected an upscaler yet */
    FC27_PHASE_WAIT_HOST,
    FC27_PHASE_LOADING,
    FC27_PHASE_LINKING,
    FC27_PHASE_READY,
    FC27_PHASE_DRAWING,
    FC27_PHASE_DISPATCH_ERR, /* PSSR given up, the game is back on FSR 3 */
    FC27_PHASE_UNAVAILABLE,
};

/* Error codes of our own; PSML's are 0x8a8axxxx. */
enum { FC27_ERR_LINK = -2, FC27_ERR_CONTEXTS = -3, FC27_ERR_MEMORY = -4, FC27_ERR_INPUT = -5, FC27_ERR_SIZE = -6 };

/* Written by the host only. */
struct fc27_host {
    volatile uint32_t ready;  /* the render module is hooked and `module` is set */
    volatile uint32_t linked; /* 1 = api is valid, 2 = refused */
    uint32_t sharpness;       /* float bits */
    uint32_t pad;
    struct qs_api api;
    char module[64];
};

/* Written by the device only. */
struct fc27_report {
    volatile uint32_t phase;
    int32_t error;
    int32_t module;
    uint32_t mode, aa;        /* last settings seen, before any change */
    uint32_t frames, skipped;
    uint32_t view_w, view_h, out_w, out_h;
    uint32_t command_bytes;
};

#define FC27_MAGIC 0x37324346u /* "FC27" */
#define FC27_CONTEXTS 4
struct fc27_state {
    uint32_t magic, bytes;
    struct fc27_host host;
    struct fc27_report report;
    volatile uint32_t ready;  /* sticky: 2b is initialized */
    volatile uint32_t failed; /* sticky: use FSR 3 */
    uint32_t pending;         /* context sizes asked for without a create */
    uint32_t misses;          /* consecutive frames without output */
    struct fc27_renderer renderers[FC27_CONTEXTS];
};
#define FC27_STATE_BYTES 0x4000u
_Static_assert(sizeof(struct fc27_state) <= FC27_STATE_BYTES, "FC 27 state fits its page");

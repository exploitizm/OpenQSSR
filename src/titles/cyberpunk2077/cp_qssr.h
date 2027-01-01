/* Shared host <-> device state for Cyberpunk 2077 (Native PSSR -> PSML 2b / QSSR). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "backends/psml_dispatch.h"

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

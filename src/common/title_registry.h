#ifndef OPENQSSR_TITLE_REGISTRY_H
#define OPENQSSR_TITLE_REGISTRY_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>

/* Supported upscaler hook sources in target games. */
enum upscaler_source_kind {
    UPSCALER_SRC_PSSR,    /* Game already has PS5 Pro PSSR -> add base-PS5 QSSR */
    UPSCALER_SRC_FSR2,    /* Game uses AMD FSR 2.x -> bridge to QSSR / PSSR */
    UPSCALER_SRC_FSR3,    /* Game uses AMD FSR 3.x -> bridge to QSSR / PSSR */
    UPSCALER_SRC_FSR4,    /* Game uses AMD FSR 4.x -> bridge to QSSR / PSSR */
    UPSCALER_SRC_RS_TSR,  /* Game uses Resolution Scaling / UE TSR -> bridge to QSSR / PSSR */
    UPSCALER_SRC_TAA,     /* Game uses TAA/TAAU -> bridge to QSSR / PSSR */
};

/* Supported target backend bitmask for a title plugin. */
enum upscaler_backend_caps {
    UPSCALER_CAP_QSSR = 1u << 0, /* Base PS5 (+ Pro) via libScePsmlMfsr2b.prx */
    UPSCALER_CAP_PSSR = 1u << 1, /* PS5 Pro ML upscaler via libScePsmlMfsr*.prx */
};

/* Stable 16-byte unpatched code window used to identify an exact executable version. */
struct game_window { uint32_t rva; uint8_t bytes[16]; };

enum game_build { GAME_UNREADABLE, GAME_MISMATCH, GAME_MATCH };

static inline enum game_build game_windows_check(const struct game_window *w, size_t n, uint64_t base,
                                                 int (*read_bytes)(uint64_t, void *, size_t)) {
    uint8_t buf[sizeof w->bytes];
    if (!base || !n) return GAME_MISMATCH;
    for (size_t i = 0; i < n; i++) {
        if (read_bytes(base + w[i].rva, buf, sizeof buf)) return GAME_UNREADABLE;
        size_t z = 0;
        while (z < sizeof buf && !buf[z]) z++;
        if (z == sizeof buf) return GAME_UNREADABLE;
        if (memcmp(buf, w[i].bytes, sizeof buf)) return GAME_MISMATCH;
    }
    return GAME_MATCH;
}

/* One supported executable version of a title. */
struct game_core {
    const char *version;
    const struct game_window *windows;
    size_t nwindows;
    int (*ready)(void);   /* 0 = recognized scaffold, leave game untouched */
    void (*run)(pid_t pid, uint64_t base, uint64_t cr3);
};

/* One supported game title registered with the unified payload. */
struct upscaler_title {
    const char *slug;                        /* e.g. "gta6", "fc27", "cyberpunk2077" */
    const char *name;                        /* Display name for logs/notifications */
    enum upscaler_source_kind source;        /* Native upscaler hooked in this game */
    uint32_t backend_caps;                   /* UPSCALER_CAP_QSSR | UPSCALER_CAP_PSSR */
    const char *const *title_ids;            /* Known regional PPSA IDs */
    size_t ntitle_ids;
    const struct game_core *const *cores;    /* Supported builds, newest first */
    size_t ncores;
};

static inline int title_is_ready(const struct upscaler_title *t) {
    for (size_t i = 0; i < t->ncores; i++)
        if (t->cores[i] && t->cores[i]->run && t->cores[i]->ready && t->cores[i]->ready())
            return 1;
    return 0;
}

static inline int title_matches_id(const struct upscaler_title *t, const char *tid) {
    for (size_t i = 0; i < t->ntitle_ids; i++)
        if (!strcmp(tid, t->title_ids[i])) return 1;
    return 0;
}

static inline enum game_build game_pick(const struct game_core *const *cores, size_t n, uint64_t base,
                                        int (*read_bytes)(uint64_t, void *, size_t), const struct game_core **core) {
    enum game_build result = GAME_MISMATCH;
    for (size_t i = 0; i < n; i++) {
        enum game_build b = game_windows_check(cores[i]->windows, cores[i]->nwindows, base, read_bytes);
        if (b == GAME_MATCH) { *core = cores[i]; return b; }
        if (b == GAME_UNREADABLE) result = b;
    }
    return result;
}

enum window_answer { WINDOW_READ, WINDOW_NOT_IN, WINDOW_REFUSED, WINDOW_LOCKED };
static inline enum window_answer window_ask(uint64_t va, uint8_t *b, size_t n, int (*ask)(uint64_t, void *, size_t)) {
    uint8_t again[sizeof ((struct game_window *)0)->bytes];
    size_t z = 0;
    if (n > sizeof again) return WINDOW_REFUSED;
    memset(b, 0x5A, n);
    memset(again, 0xA5, n);
    if (ask(va, b, n) || ask(va, again, n)) return WINDOW_REFUSED;
    for (size_t i = 0; i < n; i++) if (b[i] == 0x5A && again[i] == 0xA5) return WINDOW_LOCKED;
    while (z < n && !b[z]) z++;
    return z == n || memcmp(b, again, n) ? WINDOW_NOT_IN : WINDOW_READ;
}

static inline enum game_build game_ask(const struct game_core *const *cores, size_t n, uint64_t base,
                                       int (*ask)(uint64_t, void *, size_t), const struct game_core **core, enum window_answer *got) {
    const struct game_core *match = NULL;
    *got = WINDOW_NOT_IN;
    if (!base) return GAME_UNREADABLE;
    for (size_t i = 0; i < n; i++) {
        if (!cores[i]->nwindows) continue;
        int same = 1;
        for (size_t k = 0; k < cores[i]->nwindows; k++) {
            const struct game_window *w = &cores[i]->windows[k];
            uint8_t b[sizeof w->bytes];
            if ((*got = window_ask(base + w->rva, b, sizeof b, ask)) != WINDOW_READ) return GAME_UNREADABLE;
            same &= !memcmp(b, w->bytes, sizeof b);
        }
        if (same && !match) match = cores[i];
    }
    if (!match) return GAME_MISMATCH;
    *core = match;
    return GAME_MATCH;
}

#endif

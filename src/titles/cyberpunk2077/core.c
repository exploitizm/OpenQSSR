/* Cyberpunk 2077: Ultimate Edition (PPSA03974 02.310.100) QSSR host core
 * (Native PS5 Pro PSSR pipeline -> PSML 2b on base PS5). */
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "common/title_registry.h"
#include "common/phys_mem.h"
#include "common/paths.h"
#include "common/config.h"
#include "backends/psml_verify.h"
#include "build.h"
#include "cp_qssr.h"
#include "cp_device.h"

extern char g_game_title_id[16];
extern void lg(const char *fmt, ...);
extern void notify(const char *fmt, ...);
extern int64_t now_ms(void);

static const uint8_t cp_psml_sha256[32] = {
    0x3e,0x03,0x83,0x74,0x36,0x8d,0x19,0x6c,0x9b,0xc4,0x2c,0xc0,0x16,0x7e,0x80,0xa6,
    0x3f,0x29,0xd4,0x41,0x3d,0x71,0x10,0xe4,0x23,0x3b,0x3b,0xfb,0x3a,0xe2,0x5a,0x18
};
#define CP_PSML_BYTES 927818u

static uint32_t f32_bits(float v) {
    uint32_t b;
    memcpy(&b, &v, sizeof b);
    return b;
}

static int cp_gone(pid_t pid, uint64_t cr3) {
    return proc_cr3(pid) != cr3;
}

static int cp_read(uint64_t va, void *buf, size_t n) {
    return phys_rw(va, buf, n, 0);
}

static int cp_put(pid_t pid, uint64_t cr3, uint64_t va, const void *buf, size_t n) {
    static uint8_t check[4096];
    if (n > sizeof check || cp_gone(pid, cr3)) return 0;
    if (phys_rw(va, (void *)buf, n, 1)) return 0;
    return !cp_read(va, check, n) && !memcmp(check, buf, n);
}

static int cp_matches(uint64_t va, const void *buf, size_t n) {
    static uint8_t check[4096];
    return n <= sizeof check && !cp_read(va, check, n) && !memcmp(check, buf, n);
}

static const char *cp_phase_name(uint8_t p) {
    static const char *const names[] = {
        "IDLE", "LOADING", "LINKING", "READY", "DRAWING", "DISPATCH_ERR", "UNAVAILABLE",
    };
    return p < sizeof names / sizeof names[0] ? names[p] : "?";
}

static int cp_link_exports(pid_t pid, uint32_t module, const struct qs_offsets *offs,
                           struct cp_qs_api *api) {
    intptr_t mbase = kernel_dynlib_mapbase_addr(pid, module);
    if (mbase <= 0) {
        lg("CP2077 QSSR: kernel_dynlib_mapbase_addr(%u) failed (%ld)", module, (long)mbase);
        return 0;
    }
#define CP_BIND(name, nid, off) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= mbase || (uint64_t)(fn - mbase) != offs->rva[QS_IDX_##name]) { \
        lg("CP2077 QSSR: export mismatch for " #name " (got %lx, want +%x)", \
           (unsigned long)fn, offs->rva[QS_IDX_##name]); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    QS_PSML_EXPORTS(CP_BIND)
#undef CP_BIND
    return 1;
}

static int cp_all_orig(uint64_t base) {
    for (size_t i = 0; i < sizeof cp_routes / sizeof cp_routes[0]; i++) {
        const struct cp_route *r = &cp_routes[i];
        if (!cp_matches(base + r->site, r->before, r->size)) {
            lg("CP2077 QSSR: unexpected bytes at %#x", r->site);
            return 0;
        }
    }
    return 1;
}

static int cp_all_patched(uint64_t base) {
    for (size_t i = 0; i < sizeof cp_routes / sizeof cp_routes[0]; i++) {
        const struct cp_route *r = &cp_routes[i];
        if (!cp_matches(base + r->site, r->after, r->size)) return 0;
    }
    return 1;
}

static void cp_run_core(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)eboot_base;
    struct upscaler_game_cfg cfg;
    if (!upscaler_cfg_load("cyberpunk2077", &cfg) || !cfg.enabled || !strcmp(cfg.backend, "PSSR")) {
        lg("CP2077 QSSR: disabled in config (enabled=%d backend=%s), leaving untouched",
           cfg.enabled, cfg.backend);
        return;
    }

    struct qs_offsets offs = {0};
    const char *mod_path = QS_MODULE_PATH;
    enum qs_module_result mr = qs_verify_module(mod_path, CP_PSML_BYTES, cp_psml_sha256, &offs);
    if (mr != QS_FILE_OK) {
        struct qs_offsets alt_offs = {0};
        enum qs_module_result alt = qs_verify_module(QS_ALT_MODULE_PATH, CP_PSML_BYTES, cp_psml_sha256, &alt_offs);
        if (alt == QS_FILE_OK || (alt == QS_FILE_UNTESTED && mr != QS_FILE_UNTESTED) || mr == QS_FILE_MISSING) {
            mod_path = QS_ALT_MODULE_PATH;
            offs = alt_offs;
            mr = alt;
        }
    }
    if (mr != QS_FILE_OK && mr != QS_FILE_UNTESTED) {
        lg("CP2077 QSSR: PSML module unavailable (result=%d)", (int)mr);
        notify("Cyberpunk 2077: Missing or invalid %s.", QS_MODULE);
        return;
    }
    char resolved_mod[64];
    uint32_t ga = 0, gb = 0, pa = 0, pb = 0;
    if (qs_prepare_prx_for_title(g_game_title_id, mod_path, resolved_mod, sizeof resolved_mod,
                                 &ga, &gb, &pa, &pb)) {
        lg("CP2077 QSSR: backport SDK mismatch (game %08x/%08x, PRX %08x/%08x) -> using %s",
           ga, gb, pa, pb, resolved_mod);
    }
    lg("CP2077 QSSR: selected %s (result=%d)", resolved_mod, (int)mr);

    time_t last_mtime = upscaler_cfg_mtime("cyberpunk2077");
    uint32_t last_gen = upscaler_cfg_generation();

    g_cr3 = proc_cr3(pid);
    if (!g_cr3 || g_cr3 != cr3) return;

    struct cp_qs_state state;
    memset(&state, 0, sizeof state);
    state.report.sharpness = cfg.sharpness ? f32_bits(cfg.sharpness / 100.0f) : 0u;
    memcpy(state.module, resolved_mod, strlen(resolved_mod) + 1);

    static const uint8_t zero_state[sizeof state] = {0};

    lg("CP2077 QSSR: stopping pid %d to install native PSSR->QSSR hooks (%zu sites)",
       pid, sizeof cp_routes / sizeof cp_routes[0]);
    if (kill(pid, SIGSTOP)) {
        lg("CP2077 QSSR: SIGSTOP failed (errno %d)", errno);
        return;
    }
    usleep(10000);

    int ok = 0;
    if (!cp_gone(pid, cr3)) {
        if (cp_all_patched(base)) {
            lg("CP2077 QSSR: hooks already installed; re-attaching");
            ok = 1;
        } else if (cp_all_orig(base) &&
                   cp_matches(base + CP_STATE_CAVE, zero_state, sizeof zero_state) &&
                   cp_put(pid, cr3, base + CP_CODE_CAVE, cp_device_code, sizeof cp_device_code) &&
                   cp_put(pid, cr3, base + CP_STATE_CAVE, &state, sizeof state)) {
            size_t i = 0;
            for (; i < sizeof cp_routes / sizeof cp_routes[0]; i++) {
                const struct cp_route *r = &cp_routes[i];
                if (!cp_put(pid, cr3, base + r->site, r->after, r->size)) break;
            }
            if (i == sizeof cp_routes / sizeof cp_routes[0]) {
                ok = 1;
            } else {
                for (size_t j = i + 1; j > 0 && !cp_gone(pid, cr3); j--) {
                    const struct cp_route *r = &cp_routes[j - 1];
                    cp_put(pid, cr3, base + r->site, r->before, r->size);
                }
            }
        }
    }
    kill(pid, SIGCONT);

    if (!ok) {
        notify("Cyberpunk 2077: QSSR hook failed. Check payload.log.");
        return;
    }
    lg("CP2077 QSSR: armed (%zu bytes @ %llx, %zu sites)",
       sizeof cp_device_code, (unsigned long long)(base + CP_CODE_CAVE),
       sizeof cp_routes / sizeof cp_routes[0]);
    notify("Cyberpunk 2077: QSSR armed (native PSSR -> PSML 2b).");

    strncpy(g_live.slug, "cyberpunk2077", sizeof g_live.slug - 1);
    strncpy(g_live.name, "Cyberpunk 2077", sizeof g_live.name - 1);
    strncpy(g_live.title_id, g_game_title_id, sizeof g_live.title_id - 1);
    strncpy(g_live.version, GAME_VERSION, sizeof g_live.version - 1);
    strcpy(g_live.phase, "ARMED");
    upscaler_live_publish();

    int last_phase = -1;
    int drawing_notified = 0;
    int64_t next_log = now_ms() + 5000;
    int64_t next_cfg_check = now_ms() + 1000;

    while (!cp_gone(pid, cr3)) {
        struct cp_qs_report r;
        if (cp_read(base + CP_STATE_CAVE, &r, sizeof r)) {
            usleep(20000);
            continue;
        }

        strncpy(g_live.phase, cp_phase_name(r.phase), sizeof g_live.phase - 1);
        g_live.active = r.active;
        g_live.error = r.error;
        g_live.view_w = r.view_w;
        g_live.view_h = r.view_h;
        g_live.out_w = r.out_w;
        g_live.out_h = r.out_h;
        g_live.frames = r.frames;
        g_live.skipped = r.skipped;
        g_live.command_bytes = r.command_bytes;
        upscaler_live_publish();

        int64_t now = now_ms();
        uint32_t cur_gen = upscaler_cfg_generation();
        if (cur_gen != last_gen || now >= next_cfg_check) {
            next_cfg_check = now + 1000;
            time_t mt = upscaler_cfg_mtime("cyberpunk2077");
            if (cur_gen != last_gen || (mt && mt != last_mtime)) {
                last_gen = cur_gen;
                last_mtime = mt;
                if (upscaler_cfg_load("cyberpunk2077", &cfg)) {
                    uint32_t sharp = cfg.sharpness ? f32_bits(cfg.sharpness / 100.0f) : 0u;
                    cp_put(pid, cr3, base + CP_STATE_CAVE + offsetof(struct cp_qs_state, report.sharpness),
                           &sharp, sizeof sharp);
                    lg("CP2077 QSSR: live sharpness updated (%d%%)", cfg.sharpness);
                }
            }
        }

        if (r.phase == CP_PHASE_LINKING && !r.linked && r.module > 0) {
            struct cp_qs_api api = {0};
            uint32_t linked = cp_link_exports(pid, (uint32_t)r.module, &offs, &api) ? 1u : 2u;
            if (linked == 1u) {
                if (!cp_put(pid, cr3, base + CP_STATE_CAVE + offsetof(struct cp_qs_state, api),
                            &api, sizeof api))
                    linked = 2u;
            }
            cp_put(pid, cr3, base + CP_STATE_CAVE + offsetof(struct cp_qs_report, linked),
                   &linked, sizeof linked);
            lg("CP2077 QSSR: link module=%d -> linked=%u", r.module, linked);
        }

        if ((int)r.phase != last_phase) {
            last_phase = (int)r.phase;
            lg("CP2077 QSSR: phase=%s err=%d mod=%d view=%ux%u out=%ux%u frames=%u skipped=%u cmd=%uB",
               cp_phase_name(r.phase), r.error, r.module,
               r.view_w, r.view_h, r.out_w, r.out_h,
               r.frames, r.skipped, r.command_bytes);
            if (r.phase == CP_PHASE_DRAWING && !drawing_notified) {
                drawing_notified = 1;
                notify("Cyberpunk 2077: QSSR active (%ux%u -> %ux%u).", r.view_w, r.view_h, r.out_w, r.out_h);
            } else if (r.phase == CP_PHASE_UNAVAILABLE || r.phase == CP_PHASE_DISPATCH_ERR) {
                notify("Cyberpunk 2077: QSSR error (%s, err %d).", cp_phase_name(r.phase), r.error);
            }
        }

        if (now >= next_log) {
            next_log = now + 10000;
            lg("CP2077 QSSR heartbeat: phase=%s frames=%u skipped=%u cmd=%uB view=%ux%u out=%ux%u",
               cp_phase_name(r.phase), r.frames, r.skipped, r.command_bytes,
               r.view_w, r.view_h, r.out_w, r.out_h);
        }

        usleep(r.phase == CP_PHASE_LINKING || r.phase == CP_PHASE_LOADING ? 2000 : 50000);
    }
    upscaler_live_clear();
    lg("Cyberpunk 2077 exited: detaching QSSR monitor");
}

static int cp_ready(void) { return GAME_READY; }

const struct game_core core_cp77_02310100 = {
    .version  = GAME_VERSION,
    .windows  = cp77_02310100_signatures,
    .nwindows = sizeof cp77_02310100_signatures / sizeof cp77_02310100_signatures[0],
    .ready    = cp_ready,
    .run      = cp_run_core,
};

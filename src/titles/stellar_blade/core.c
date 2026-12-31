/* Stellar Blade (PPSA13197 01.014.001) QSSR host core (UE4 TAAU -> PSML 2b). */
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
#include "sb_qssr.h"
#include "backends/ue4_texture.h"
#include "sb_device.h"

extern char g_game_title_id[16];
extern void lg(const char *fmt, ...);
extern void notify(const char *fmt, ...);
extern int64_t now_ms(void);

static const uint8_t sb_psml_sha256[32] = {
    0x3e,0x03,0x83,0x74,0x36,0x8d,0x19,0x6c,0x9b,0xc4,0x2c,0xc0,0x16,0x7e,0x80,0xa6,
    0x3f,0x29,0xd4,0x41,0x3d,0x71,0x10,0xe4,0x23,0x3b,0x3b,0xfb,0x3a,0xe2,0x5a,0x18
};
#define SB_PSML_BYTES 927818u

static uint32_t f32_bits(float v) {
    uint32_t b;
    memcpy(&b, &v, sizeof b);
    return b;
}

static int sb_gone(pid_t pid, uint64_t cr3) {
    return proc_cr3(pid) != cr3;
}

static int sb_read(uint64_t va, void *buf, size_t n) {
    return phys_rw(va, buf, n, 0);
}

static int sb_put(pid_t pid, uint64_t cr3, uint64_t va, const void *buf, size_t n) {
    static uint8_t check[16384];
    if (n > sizeof check || sb_gone(pid, cr3)) return 0;
    if (phys_rw(va, (void *)buf, n, 1)) return 0;
    return !sb_read(va, check, n) && !memcmp(check, buf, n);
}

static int sb_matches(uint64_t va, const void *buf, size_t n) {
    static uint8_t check[16384];
    return n <= sizeof check && !sb_read(va, check, n) && !memcmp(check, buf, n);
}

static const char *sb_phase_name(uint8_t p) {
    static const char *const names[] = {
        "IDLE", "LOADING", "LINKING", "INIT", "SHARED_SIZE", "SHARED_CREATE",
        "CONTEXT_SIZE", "ALLOCATE", "MAP", "CONTEXT_CREATE", "READY",
        "DRAWING", "DISPATCH_ERR", "UNAVAILABLE",
    };
    return p < sizeof names / sizeof names[0] ? names[p] : "?";
}

static int sb_resolve_libkernel(pid_t pid, struct sb_qs_state *st) {
    uint32_t hk = 0;
    if (kernel_dynlib_handle(pid, "libkernel.sprx", &hk) &&
        kernel_dynlib_handle(pid, "libkernel_web.sprx", &hk) &&
        kernel_dynlib_handle(pid, "libkernel_sys.sprx", &hk)) {
        hk = 0x2001u;
    }
    intptr_t fn_load = kernel_dynlib_resolve(pid, hk, "wzvqT4UqKX8"); /* sceKernelLoadStartModule */
    intptr_t fn_map2 = kernel_dynlib_resolve(pid, hk, "BQQniolj9tQ"); /* sceKernelMapDirectMemory2 */
    if (fn_load <= 0 || fn_map2 <= 0) {
        lg("Stellar Blade QSSR: libkernel resolve failed (hk=%#x load=%lx map2=%lx)",
           hk, (unsigned long)fn_load, (unsigned long)fn_map2);
        return 0;
    }
    st->load_module = (__typeof__(st->load_module))fn_load;
    st->map_dm2 = (__typeof__(st->map_dm2))fn_map2;
    lg("Stellar Blade QSSR: libkernel hk=%#x load=%lx map_dm2=%lx",
       hk, (unsigned long)fn_load, (unsigned long)fn_map2);
    return 1;
}

static int sb_link_exports(pid_t pid, uint32_t module, const struct qs_offsets *offs,
                           struct sb_qs_api *api) {
    intptr_t mbase = kernel_dynlib_mapbase_addr(pid, module);
    if (mbase <= 0) {
        lg("Stellar Blade QSSR: kernel_dynlib_mapbase_addr(%u) failed (%ld)", module, (long)mbase);
        return 0;
    }
#define SB_BIND(name, nid, off) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= mbase || (uint64_t)(fn - mbase) != offs->rva[QS_IDX_##name]) { \
        lg("Stellar Blade QSSR: export mismatch for " #name " (got %lx, want +%x)", \
           (unsigned long)fn, offs->rva[QS_IDX_##name]); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    QS_PSML_EXPORTS(SB_BIND)
#undef SB_BIND
    return 1;
}

static int sb_link_pssr(pid_t pid, struct sb_qs_api *api) {
    uint32_t module = 0;
    if (kernel_dynlib_handle(pid, PSSR_MODULE_SPRX, &module) || !module) {
        lg("Stellar Blade PSSR: %s handle not found", PSSR_MODULE_SPRX);
        return 0;
    }
#define SB_PSSR_BIND(name, nid) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= 0) { \
        lg("Stellar Blade PSSR: failed resolving " #name " (%s)", nid); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    PSSR_PSML_EXPORTS(SB_PSSR_BIND)
#undef SB_PSSR_BIND
    return 1;
}

static void sb_log_textures(const struct sb_qs_report *r) {
    static const char *const tn[4] = {"out", "color", "depth", "vel"};
    for (int i = 0; i < 4; i++) {
        const uint32_t *t = r->textures[i];
        lg("Stellar Blade QSSR tex[%s]: %ux%u fmt=%u words=%08x %08x %08x %08x %08x %08x %08x %08x",
           tn[i], ue4_width(t), ue4_height(t), ue4_format(t),
           t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7]);
    }
    unsigned reason = ue4_texture_check(r->textures, r->view_w, r->view_h, r->out_w, r->out_h);
    uint32_t w6 = r->textures[0][6];
    lg("Stellar Blade QSSR output: check=%u original=%08x store=%08x", reason, w6,
       reason ? 0u : ue4_store_word6(w6));
}

static void sb_apply_live_cfg(pid_t pid, uint64_t base, uint64_t cr3,
                              const struct upscaler_game_cfg *cfg) {
    uint8_t req = cfg->enabled ? 1u : 0u;
    uint32_t dis = cfg->enabled ? 0u : 1u;
    uint32_t sharp = cfg->sharpness ? f32_bits(cfg->sharpness / 100.0f) : 0u;
    uint32_t pct = cfg->screen_pct ? f32_bits((float)cfg->screen_pct) : 0u;
    uint32_t vel = cfg->force_velocity ? 1u : 0u;

    uint64_t st_va = base + SB_STATE_CAVE;
    sb_put(pid, cr3, st_va + offsetof(struct sb_qs_state, report.requested), &req, sizeof req);
    sb_put(pid, cr3, st_va + offsetof(struct sb_qs_state, report.sharpness), &sharp, sizeof sharp);
    sb_put(pid, cr3, st_va + offsetof(struct sb_qs_state, start_disabled), &dis, sizeof dis);
    sb_put(pid, cr3, st_va + offsetof(struct sb_qs_state, force_velocity), &vel, sizeof vel);
    sb_put(pid, cr3, st_va + offsetof(struct sb_qs_state, screen_pct_bits), &pct, sizeof pct);
}

static void sb_run_core(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)eboot_base;
    struct upscaler_game_cfg cfg;
    uint32_t last_gen = upscaler_cfg_generation();
    time_t last_mtime = upscaler_cfg_mtime("stellar_blade");
    if (!upscaler_cfg_load("stellar_blade", &cfg) || !cfg.enabled) {
        lg("stellar_blade settings unavailable or disabled during launch, skipping");
        return;
    }
    int use_pssr = !strcmp(cfg.backend, "PSSR") ||
                   (!strcmp(cfg.backend, "Auto") && upscaler_is_ps5_pro());
    if (use_pssr && !upscaler_is_ps5_pro()) {
        lg("Stellar Blade: PSSR requested on base PS5, skipping");
        return;
    }

    struct qs_offsets offs = {0};
    const char *mod_path = QS_MODULE_PATH;
    char resolved_mod[64] = "";
    int (*sysmod_load_fn)(uint32_t) = NULL;
    if (use_pssr) {
        uint32_t hsm = 0;
        if (kernel_dynlib_handle(pid, PSSR_SYSMOD_SPRX, &hsm) || !hsm) {
            lg("Stellar Blade PSSR: %s not loaded in game", PSSR_SYSMOD_SPRX);
            notify("Stellar Blade: PSSR sysmodule loader unavailable.");
            return;
        }
        intptr_t fn = kernel_dynlib_resolve(pid, hsm, PSSR_SYSMOD_LOAD_NID);
        if (fn <= 0) {
            lg("Stellar Blade PSSR: sceSysmoduleLoadModule resolve failed");
            return;
        }
        sysmod_load_fn = (__typeof__(sysmod_load_fn))fn;
        lg("Stellar Blade PSSR: selected PS5 Pro native PSSR (sysmodule %#x)", PSSR_SYSMODULE_ID);
    } else {
        enum qs_module_result mr = qs_verify_module(mod_path, SB_PSML_BYTES, sb_psml_sha256, &offs);
        if (mr != QS_FILE_OK) {
            struct qs_offsets alt_offs = {0};
            enum qs_module_result alt = qs_verify_module(QS_ALT_MODULE_PATH, SB_PSML_BYTES, sb_psml_sha256, &alt_offs);
            if (alt == QS_FILE_OK || (alt == QS_FILE_UNTESTED && mr != QS_FILE_UNTESTED) || mr == QS_FILE_MISSING) {
                mod_path = QS_ALT_MODULE_PATH;
                offs = alt_offs;
                mr = alt;
            }
        }
        if (mr != QS_FILE_OK && mr != QS_FILE_UNTESTED) {
            lg("Stellar Blade QSSR: PSML module unavailable (result=%d)", (int)mr);
            notify("Stellar Blade: Missing or invalid %s.", QS_MODULE);
            return;
        }
        uint32_t ga = 0, gb = 0, pa = 0, pb = 0;
        if (qs_prepare_prx_for_title(g_game_title_id, mod_path, resolved_mod, sizeof resolved_mod,
                                     &ga, &gb, &pa, &pb)) {
            lg("Stellar Blade QSSR: backport SDK mismatch (game %08x/%08x, PRX %08x/%08x) -> using %s",
               ga, gb, pa, pb, resolved_mod);
        }
        lg("Stellar Blade QSSR: selected %s (result=%d)", resolved_mod, (int)mr);
    }
    lg("Stellar Blade %s: config enabled=%d backend=%s sharpness=%d screen_pct=%d force_vel=%d",
       use_pssr ? "PSSR" : "QSSR", cfg.enabled, cfg.backend, cfg.sharpness, cfg.screen_pct, cfg.force_velocity);

    g_cr3 = proc_cr3(pid);
    if (!g_cr3 || g_cr3 != cr3) return;

    struct sb_qs_state state;
    memset(&state, 0, sizeof state);
    if (!sb_resolve_libkernel(pid, &state)) {
        notify("Stellar Blade: libkernel resolve failed. Check payload.log.");
        return;
    }
    state.use_pssr = use_pssr ? 1u : 0u;
    state.sysmod_load = sysmod_load_fn;
    state.report.requested = cfg.enabled ? 1u : 0u;
    state.report.sharpness = cfg.sharpness ? f32_bits(cfg.sharpness / 100.0f) : 0u;
    state.start_disabled = cfg.enabled ? 0u : 1u;
    state.force_velocity = cfg.force_velocity ? 1u : 0u;
    state.screen_pct_bits = cfg.screen_pct ? f32_bits((float)cfg.screen_pct) : 0u;
    if (!use_pssr) memcpy(state.module, resolved_mod, strlen(resolved_mod) + 1);
    memcpy(state.label, use_pssr ? "SB_PSSR" : "SB_QSSR", 8);

    static const uint8_t zero_state[sizeof state] = {0};

    lg("Stellar Blade QSSR: stopping pid %d to install hook (code=%#x state=%#x exec=%#x)",
       pid, SB_CODE_CAVE, SB_STATE_CAVE, SB_TAA_EXEC);
    if (kill(pid, SIGSTOP)) {
        lg("Stellar Blade QSSR: SIGSTOP failed (errno %d)", errno);
        return;
    }
    usleep(10000);

    int ok = 0;
    if (!sb_gone(pid, cr3)) {
        int already_patched = sb_matches(base + SB_TAA_EXEC, sb_taa_patch, sizeof sb_taa_patch);
        int orig_ok = sb_matches(base + SB_TAA_EXEC, sb_taa_orig, sizeof sb_taa_orig);
        if (already_patched) {
            lg("Stellar Blade: existing hook has unknown report layout, refusing reattach. Restart game.");
        } else if (orig_ok &&
                   sb_matches(base + SB_STATE_CAVE, zero_state, sizeof zero_state) &&
                   sb_put(pid, cr3, base + SB_CODE_CAVE, sb_device_code, sizeof sb_device_code) &&
                   sb_put(pid, cr3, base + SB_STATE_CAVE, &state, sizeof state) &&
                   sb_put(pid, cr3, base + SB_TAA_EXEC, sb_taa_patch, sizeof sb_taa_patch)) {
            ok = 1;
        } else {
            lg("Stellar Blade QSSR: patch validation/write failed (orig=%d)", orig_ok);
        }
    }
    kill(pid, SIGCONT);

    if (!ok) {
        notify("Stellar Blade: QSSR hook failed. Check payload.log.");
        return;
    }
    lg("Stellar Blade QSSR: hooked TAAU ExecuteImpl @ %llx -> cave %llx (%zu bytes)",
       (unsigned long long)(base + SB_TAA_EXEC),
       (unsigned long long)(base + SB_CODE_CAVE),
       sizeof sb_device_code);
    notify("Stellar Blade: %s armed (UE4 TAAU -> %s).",
           use_pssr ? "PSSR" : "QSSR", use_pssr ? "PS5 Pro PSSR" : "PSML 2b");

    strncpy(g_live.slug, "stellar_blade", sizeof g_live.slug - 1);
    strncpy(g_live.name, "Stellar Blade", sizeof g_live.name - 1);
    strncpy(g_live.title_id, g_game_title_id, sizeof g_live.title_id - 1);
    strncpy(g_live.version, GAME_VERSION, sizeof g_live.version - 1);
    strcpy(g_live.phase, "ARMED");
    upscaler_live_publish();

    int last_phase = -1;
    uint32_t texture_events = 0;
    int drawing_notified = 0;
    int64_t next_log = now_ms() + 5000;
    int64_t next_cfg_check = now_ms() + 1000;

    while (!sb_gone(pid, cr3)) {
        struct sb_qs_report r;
        if (sb_read(base + SB_STATE_CAVE, &r, sizeof r)) {
            usleep(20000);
            continue;
        }

        strncpy(g_live.phase, sb_phase_name(r.phase), sizeof g_live.phase - 1);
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
            time_t mt = upscaler_cfg_mtime("stellar_blade");
            if (cur_gen != last_gen || mt != last_mtime) {
                last_gen = cur_gen;
                last_mtime = mt;
                upscaler_cfg_load("stellar_blade", &cfg);
                sb_apply_live_cfg(pid, base, cr3, &cfg);
                lg("Stellar Blade QSSR: live config reloaded (enabled=%d sharp=%d pct=%d vel=%d)",
                   cfg.enabled, cfg.sharpness, cfg.screen_pct, cfg.force_velocity);
                notify("Stellar Blade: %s | %d%% | Sharp %d%%",
                       cfg.enabled ? "QSSR On" : "QSSR Off", cfg.screen_pct, cfg.sharpness);
            }
        }

        if (r.phase == SB_PHASE_LINKING && !r.linked && r.module > 0) {
            struct sb_qs_api api = {0};
            uint32_t linked = (use_pssr
                ? sb_link_pssr(pid, &api)
                : sb_link_exports(pid, (uint32_t)r.module, &offs, &api)) ? 1u : 2u;
            if (linked == 1u) {
                if (!sb_put(pid, cr3, base + SB_STATE_CAVE + offsetof(struct sb_qs_state, api),
                            &api, sizeof api))
                    linked = 2u;
            }
            sb_put(pid, cr3, base + SB_STATE_CAVE + offsetof(struct sb_qs_report, linked),
                   &linked, sizeof linked);
            lg("Stellar Blade QSSR: link module=%d -> linked=%u", r.module, linked);
        }

        /* A placeholder texture at startup must not suppress the first real view.
         * Keep disk I/O out of the time-sensitive PSML link handshake. */
        if (r.textures[0][0] && r.phase != SB_PHASE_LINKING && r.phase != SB_PHASE_LOADING) {
            unsigned event = r.phase == SB_PHASE_DRAWING ? 14 : (r.reason < 13 ? r.reason : 13);
            if (!(texture_events & (1u << event))) {
                texture_events |= 1u << event;
                sb_log_textures(&r);
            }
        }
        if ((int)r.phase != last_phase) {
            last_phase = (int)r.phase;
            lg("Stellar Blade QSSR: phase=%s err=%d mod=%d view=%ux%u out=%ux%u bytes=%llu frames=%u skipped=%u reason=%u down=%u",
               sb_phase_name(r.phase), r.error, r.module,
               r.view_w, r.view_h, r.out_w, r.out_h,
               (unsigned long long)r.bytes, r.frames, r.skipped, r.reason, r.has_downsampled);
            if (r.phase == SB_PHASE_DRAWING && !drawing_notified) {
                drawing_notified = 1;
                notify("Stellar Blade: QSSR active (%ux%u -> %ux%u).", r.view_w, r.view_h, r.out_w, r.out_h);
            } else if (r.phase == SB_PHASE_UNAVAILABLE || r.phase == SB_PHASE_DISPATCH_ERR) {
                notify("Stellar Blade: QSSR fallback (%s, err %d).", sb_phase_name(r.phase), r.error);
            }
        }

        if (now >= next_log) {
            next_log = now + 10000;
            lg("Stellar Blade QSSR heartbeat: phase=%s frames=%u skipped=%u reason=%u cmd=%uB view=%ux%u out=%ux%u",
               sb_phase_name(r.phase), r.frames, r.skipped, r.reason,
               r.command_bytes, r.view_w, r.view_h, r.out_w, r.out_h);
        }

        usleep(r.phase == SB_PHASE_LINKING || r.phase == SB_PHASE_LOADING ? 2000 : 50000);
    }
    upscaler_live_clear();
    lg("Stellar Blade exited: detaching QSSR monitor");
}

static int sb_ready(void) { return GAME_READY; }

const struct game_core core_sb_01014001 = {
    .version  = GAME_VERSION,
    .windows  = sb_01014001_signatures,
    .nwindows = sizeof sb_01014001_signatures / sizeof sb_01014001_signatures[0],
    .ready    = sb_ready,
    .run      = sb_run_core,
};

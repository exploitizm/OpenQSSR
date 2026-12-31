/* Stray (PPSA02101 01.002.000) QSSR host core (UE4.27 TAAU -> PSML 2b). */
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
#include "stray_qssr.h"
#include "backends/ue4_texture.h"
#include "stray_device.h"

extern char g_game_title_id[16];
extern void lg(const char *fmt, ...);
extern void notify(const char *fmt, ...);
extern int64_t now_ms(void);

static const uint8_t stray_psml_sha256[32] = {
    0x3e,0x03,0x83,0x74,0x36,0x8d,0x19,0x6c,0x9b,0xc4,0x2c,0xc0,0x16,0x7e,0x80,0xa6,
    0x3f,0x29,0xd4,0x41,0x3d,0x71,0x10,0xe4,0x23,0x3b,0x3b,0xfb,0x3a,0xe2,0x5a,0x18
};
#define STRAY_PSML_BYTES 927818u

static uint32_t f32_bits(float v) {
    uint32_t b;
    memcpy(&b, &v, sizeof b);
    return b;
}

static int stray_gone(pid_t pid, uint64_t cr3) {
    return proc_cr3(pid) != cr3;
}

static int stray_read(uint64_t va, void *buf, size_t n) {
    return phys_rw(va, buf, n, 0);
}

static int stray_put(pid_t pid, uint64_t cr3, uint64_t va, const void *buf, size_t n) {
    static uint8_t check[16384];
    if (n > sizeof check || stray_gone(pid, cr3)) return 0;
    if (phys_rw(va, (void *)buf, n, 1)) return 0;
    return !stray_read(va, check, n) && !memcmp(check, buf, n);
}

static int stray_matches(uint64_t va, const void *buf, size_t n) {
    static uint8_t check[16384];
    return n <= sizeof check && !stray_read(va, check, n) && !memcmp(check, buf, n);
}

static const char *stray_phase_name(uint8_t p) {
    static const char *const names[] = {
        "IDLE", "LOADING", "LINKING", "INIT", "SHARED_SIZE", "SHARED_CREATE",
        "CONTEXT_SIZE", "ALLOCATE", "MAP", "CONTEXT_CREATE", "READY",
        "DRAWING", "DISPATCH_ERR", "UNAVAILABLE",
    };
    return p < sizeof names / sizeof names[0] ? names[p] : "?";
}

static void stray_diagnostics(const struct stray_qs_report *r, uint32_t *seen,
                              uint32_t *skips, int64_t elapsed) {
    static const char *const milestones[] = {
        "entered", "dimensions-ok", "settings-done", "textures-ok",
        "load-begin", "load-returned", "shared-ok-null", "context-ready", "queued",
        "dispatch-begin", "dispatch-returned", "post-done"
    };
    static const char *const reasons[] = {
        "none", "missing-input", "missing-rdg", "missing-rhi", "missing-texture",
        "dimensions", "descriptor", "texture-size", "downsample", "output-resized",
        "command-capacity", "unsupported-dcc-layout", "invalid-dcc-address"
    };
    _Static_assert(sizeof milestones / sizeof *milestones == ST_CHECKPOINT_COUNT, "Stray trace labels");
    uint32_t fresh = r->checkpoints & ~*seen;
    if (fresh) {
        char list[256] = "";
        for (unsigned i = 0; i < ST_CHECKPOINT_COUNT; ++i) {
            if (!(fresh & (1u << i))) continue;
            size_t n = strlen(list);
            snprintf(list + n, sizeof list - n, "%s%s", n ? "," : "", milestones[i]);
        }
        lg("Stray +%lldms observed=%s phase=%s", (long long)elapsed, list, stray_phase_name(r->phase));
        if (fresh & (1u << ST_LOAD_END))
            lg("Stray PSML load=0x%08x start=0x%08x%s", (unsigned)r->load_rc,
               (unsigned)r->start_rc, (uint32_t)r->load_rc == 0x80020063u ? " ESDKVERSION" : "");
        *seen |= fresh;
    }
    if (r->skipped && r->reason && r->reason < sizeof reasons / sizeof *reasons &&
        !(*skips & (1u << r->reason))) {
        *skips |= 1u << r->reason;
        lg("Stray +%lldms native fallback=%s view=%ux%u out=%ux%u context=%ux%u",
           (long long)elapsed, reasons[r->reason], r->view_w, r->view_h, r->out_w,
           r->out_h, r->context_w, r->context_h);
    }
}

static int stray_link_exports(pid_t pid, uint32_t module, const struct qs_offsets *offs,
                              struct stray_qs_api *api) {
    intptr_t mbase = kernel_dynlib_mapbase_addr(pid, module);
    if (mbase <= 0) {
        lg("Stray QSSR: kernel_dynlib_mapbase_addr(%u) failed (%ld)", module, (long)mbase);
        return 0;
    }
#define ST_BIND(name, nid, off) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= mbase || (uint64_t)(fn - mbase) != offs->rva[QS_IDX_##name]) { \
        lg("Stray QSSR: export mismatch for " #name " (got %lx, want +%x)", \
           (unsigned long)fn, offs->rva[QS_IDX_##name]); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    QS_PSML_EXPORTS(ST_BIND)
#undef ST_BIND
    return 1;
}

static int stray_link_pssr(pid_t pid, struct stray_qs_api *api) {
    uint32_t module = 0;
    if (kernel_dynlib_handle(pid, PSSR_MODULE_SPRX, &module) || !module) {
        lg("Stray PSSR: %s handle not found", PSSR_MODULE_SPRX);
        return 0;
    }
#define ST_PSSR_BIND(name, nid) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= 0) { \
        lg("Stray PSSR: failed resolving " #name " (%s)", nid); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    PSSR_PSML_EXPORTS(ST_PSSR_BIND)
#undef ST_PSSR_BIND
    return 1;
}

static void stray_log_textures(const struct stray_qs_report *r) {
    static const char *const tn[4] = {"out", "color", "depth", "vel"};
    for (int i = 0; i < 4; i++) {
        const uint32_t *t = r->textures[i];
        lg("Stray QSSR tex[%s]: %ux%u fmt=%u words=%08x %08x %08x %08x %08x %08x %08x %08x",
           tn[i], ue4_width(t), ue4_height(t), ue4_format(t),
           t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7]);
    }
    unsigned reason = ue4_texture_check(r->textures, r->view_w, r->view_h, r->out_w, r->out_h);
    uint32_t w6 = r->textures[0][6];
    lg("Stray QSSR output: check=%u original=%08x store=%08x", reason, w6,
       reason ? 0u : ue4_store_word6(w6));
}

static void stray_apply_live_cfg(pid_t pid, uint64_t base, uint64_t cr3,
                                 const struct upscaler_game_cfg *cfg) {
    uint8_t req = cfg->enabled ? 1u : 0u;
    uint32_t dis = cfg->enabled ? 0u : 1u;
    uint32_t sharp = cfg->sharpness ? f32_bits(cfg->sharpness / 100.0f) : 0u;
    uint32_t pct = cfg->screen_pct ? f32_bits((float)cfg->screen_pct) : 0u;
    uint32_t vel = cfg->force_velocity ? 1u : 0u;

    uint64_t st_va = base + STRAY_STATE_CAVE;
    stray_put(pid, cr3, st_va + offsetof(struct stray_qs_state, report.requested), &req, sizeof req);
    stray_put(pid, cr3, st_va + offsetof(struct stray_qs_state, report.sharpness), &sharp, sizeof sharp);
    stray_put(pid, cr3, st_va + offsetof(struct stray_qs_state, start_disabled), &dis, sizeof dis);
    stray_put(pid, cr3, st_va + offsetof(struct stray_qs_state, force_velocity), &vel, sizeof vel);
    stray_put(pid, cr3, st_va + offsetof(struct stray_qs_state, screen_pct_bits), &pct, sizeof pct);
}

static void stray_run_core(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)eboot_base;
    struct upscaler_game_cfg cfg;
    uint32_t last_gen = upscaler_cfg_generation();
    time_t last_mtime = upscaler_cfg_mtime("stray");
    if (!upscaler_cfg_load("stray", &cfg) || !cfg.enabled) {
        lg("stray settings unavailable or disabled during launch, skipping");
        return;
    }
    int use_pssr = !strcmp(cfg.backend, "PSSR") ||
                   (!strcmp(cfg.backend, "Auto") && upscaler_is_ps5_pro());
    if (use_pssr && !upscaler_is_ps5_pro()) {
        lg("Stray: PSSR requested on base PS5, skipping");
        return;
    }

    struct qs_offsets offs = {0};
    const char *mod_path = QS_MODULE_PATH;
    char resolved_mod[64] = "";
    int (*sysmod_load_fn)(uint32_t) = NULL;
    if (use_pssr) {
        uint32_t hsm = 0;
        if (kernel_dynlib_handle(pid, PSSR_SYSMOD_SPRX, &hsm) || !hsm) {
            lg("Stray PSSR: %s not loaded in game", PSSR_SYSMOD_SPRX);
            notify("Stray: PSSR sysmodule loader unavailable.");
            return;
        }
        intptr_t fn = kernel_dynlib_resolve(pid, hsm, PSSR_SYSMOD_LOAD_NID);
        if (fn <= 0) {
            lg("Stray PSSR: sceSysmoduleLoadModule resolve failed");
            return;
        }
        sysmod_load_fn = (__typeof__(sysmod_load_fn))fn;
        lg("Stray PSSR: selected PS5 Pro native PSSR (sysmodule %#x)", PSSR_SYSMODULE_ID);
    } else {
        lg("Stray: build matched, checking PSML files (no module load yet)");
        enum qs_module_result mr = qs_verify_module(mod_path, STRAY_PSML_BYTES, stray_psml_sha256, &offs);
        if (mr != QS_FILE_OK) {
            struct qs_offsets alt_offs = {0};
            enum qs_module_result alt = qs_verify_module(QS_ALT_MODULE_PATH, STRAY_PSML_BYTES, stray_psml_sha256, &alt_offs);
            if (alt == QS_FILE_OK || (alt == QS_FILE_UNTESTED && mr != QS_FILE_UNTESTED) || mr == QS_FILE_MISSING) {
                mod_path = QS_ALT_MODULE_PATH;
                offs = alt_offs;
                mr = alt;
            }
        }
        if (mr != QS_FILE_OK && mr != QS_FILE_UNTESTED) {
            lg("Stray QSSR: PSML module unavailable (result=%d)", (int)mr);
            notify("Stray: Missing or invalid %s.", QS_MODULE);
            return;
        }
        uint32_t ga = 0, gb = 0, pa = 0, pb = 0;
        if (qs_prepare_prx_for_title(g_game_title_id, mod_path, resolved_mod, sizeof resolved_mod,
                                     &ga, &gb, &pa, &pb)) {
            lg("Stray QSSR: backport SDK mismatch (game %08x/%08x, PRX %08x/%08x) -> using %s",
               ga, gb, pa, pb, resolved_mod);
        }
        lg("Stray QSSR: selected %s (result=%d, %s)", resolved_mod, (int)mr,
           mr == QS_FILE_OK ? "reference" : "untested, public interface matched");
    }
    lg("Stray %s: config enabled=%d backend=%s sharpness=%d screen_pct=%d force_vel=%d",
       use_pssr ? "PSSR" : "QSSR", cfg.enabled, cfg.backend, cfg.sharpness, cfg.screen_pct, cfg.force_velocity);

    g_cr3 = proc_cr3(pid);
    if (!g_cr3 || g_cr3 != cr3) {
        lg("Stray: process changed or unavailable before setup, aborting");
        return;
    }

    struct stray_qs_state state;
    memset(&state, 0, sizeof state);
    state.use_pssr = use_pssr ? 1u : 0u;
    state.sysmod_load = sysmod_load_fn;
    state.report.requested = cfg.enabled ? 1u : 0u;
    state.report.sharpness = cfg.sharpness ? f32_bits(cfg.sharpness / 100.0f) : 0u;
    state.start_disabled = cfg.enabled ? 0u : 1u;
    state.force_velocity = cfg.force_velocity ? 1u : 0u;
    state.screen_pct_bits = cfg.screen_pct ? f32_bits((float)cfg.screen_pct) : 0u;
    if (!use_pssr) memcpy(state.module, resolved_mod, strlen(resolved_mod) + 1);
    memcpy(state.label, use_pssr ? "StrayPSSR" : "StrayQSSR", 10);

    static const uint8_t zero_state[sizeof state] = {0};

    lg("Stray QSSR: stopping pid %d to install hook (code=%#x state=%#x exec=%#x)",
       pid, STRAY_CODE_CAVE, STRAY_STATE_CAVE, STRAY_TAA_EXEC);
    if (kill(pid, SIGSTOP)) {
        lg("Stray QSSR: SIGSTOP failed (errno %d)", errno);
        return;
    }
    usleep(10000);

    int ok = 0;
    if (!stray_gone(pid, cr3)) {
        int already_patched = stray_matches(base + STRAY_TAA_EXEC, stray_taa_patch, sizeof stray_taa_patch);
        int orig_ok = stray_matches(base + STRAY_TAA_EXEC, stray_taa_orig, sizeof stray_taa_orig);
        if (already_patched) {
            lg("Stray: existing hook has unknown report layout, refusing reattach. Restart game.");
        } else if (orig_ok &&
                   stray_matches(base + STRAY_STATE_CAVE, zero_state, sizeof zero_state) &&
                   stray_put(pid, cr3, base + STRAY_CODE_CAVE, stray_device_code, sizeof stray_device_code) &&
                   stray_put(pid, cr3, base + STRAY_STATE_CAVE, &state, sizeof state) &&
                   stray_put(pid, cr3, base + STRAY_TAA_EXEC, stray_taa_patch, sizeof stray_taa_patch)) {
            ok = 1;
        } else {
            lg("Stray QSSR: patch validation/write failed (orig=%d)", orig_ok);
        }
    }
    if (kill(pid, SIGCONT)) {
        lg("Stray: resume failed errno=%d setup_ok=%d", errno, ok);
        notify("Stray: process resume failed. See payload.log.");
        return;
    }

    if (!ok) {
        notify("Stray: QSSR hook failed. Check payload.log.");
        return;
    }
    lg("Stray QSSR: hooked TAAU ExecuteImpl @ %llx -> cave %llx (%zu bytes)",
       (unsigned long long)(base + STRAY_TAA_EXEC),
       (unsigned long long)(base + STRAY_CODE_CAVE),
       sizeof stray_device_code);
    notify("Stray: %s armed (UE4 TAAU -> %s).",
           use_pssr ? "PSSR" : "QSSR", use_pssr ? "PS5 Pro PSSR" : "PSML 2b");

    strncpy(g_live.slug, "stray", sizeof g_live.slug - 1);
    strncpy(g_live.name, "Stray", sizeof g_live.name - 1);
    strncpy(g_live.title_id, g_game_title_id, sizeof g_live.title_id - 1);
    strncpy(g_live.version, GAME_VERSION, sizeof g_live.version - 1);
    strcpy(g_live.phase, "ARMED");
    upscaler_live_publish();

    int last_phase = -1;
    uint32_t texture_events = 0;
    int drawing_notified = 0;
    uint32_t seen = 0, skips = 0, read_errors = 0;
    const int64_t started = now_ms();
    int64_t next_log = started + 1000;
    lg("Stray: monitoring started, waiting for first report");
    int64_t next_cfg_check = now_ms() + 1000;

    while (!stray_gone(pid, cr3)) {
        struct stray_qs_report r;
        if (stray_read(base + STRAY_STATE_CAVE, &r, sizeof r)) {
            if (++read_errors == 1 || read_errors % 250 == 0)
                lg("Stray: report unavailable count=%u last_phase=%s", read_errors,
                   last_phase < 0 ? "none" : stray_phase_name((uint8_t)last_phase));
            usleep(20000);
            continue;
        }

        if (read_errors) {
            lg("Stray: reports resumed after %u failed reads", read_errors);
            read_errors = 0;
        }
        if (r.phase > STRAY_PHASE_UNAVAILABLE || r.linked > 2 ||
            r.checkpoints >> ST_CHECKPOINT_COUNT) {
            lg("Stray: inconsistent report phase=%u link=%u checkpoints=%#x, stopping monitor",
               r.phase, r.linked, r.checkpoints);
            break;
        }

        /* Publish live telemetry for Web UI. */
        strncpy(g_live.phase, stray_phase_name(r.phase), sizeof g_live.phase - 1);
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

        /* Hot-reload config on Web UI save or FTP .txt edit. */
        int64_t now = now_ms();
        uint32_t cur_gen = upscaler_cfg_generation();
        if (cur_gen != last_gen || now >= next_cfg_check) {
            next_cfg_check = now + 1000;
            time_t mt = upscaler_cfg_mtime("stray");
            if (cur_gen != last_gen || mt != last_mtime) {
                last_gen = cur_gen;
                last_mtime = mt;
                upscaler_cfg_load("stray", &cfg);
                stray_apply_live_cfg(pid, base, cr3, &cfg);
                lg("Stray QSSR: live config reloaded (enabled=%d sharp=%d pct=%d vel=%d)",
                   cfg.enabled, cfg.sharpness, cfg.screen_pct, cfg.force_velocity);
                notify("Stray: %s | %d%% | Sharp %d%%",
                       cfg.enabled ? "QSSR On" : "QSSR Off", cfg.screen_pct, cfg.sharpness);
            }
        }

        if (r.phase == STRAY_PHASE_LINKING && !r.linked && r.module > 0) {
            struct stray_qs_api api = {0};
            uint32_t linked = (use_pssr
                ? stray_link_pssr(pid, &api)
                : stray_link_exports(pid, (uint32_t)r.module, &offs, &api)) ? 1u : 2u;
            if (linked == 1u) {
                if (!stray_put(pid, cr3, base + STRAY_STATE_CAVE + offsetof(struct stray_qs_state, api),
                               &api, sizeof api))
                    linked = 2u;
            }
            stray_put(pid, cr3, base + STRAY_STATE_CAVE + offsetof(struct stray_qs_report, linked),
                      &linked, sizeof linked);
            lg("Stray QSSR: link module=%d -> linked=%u", r.module, linked);
        }

        stray_diagnostics(&r, &seen, &skips, now - started);
        /* A placeholder texture at startup must not suppress the first real view.
         * Keep disk I/O out of the time-sensitive PSML link handshake. */
        if (r.textures[0][0] && r.phase != STRAY_PHASE_LINKING && r.phase != STRAY_PHASE_LOADING) {
            unsigned event = r.phase == STRAY_PHASE_DRAWING ? 14 : (r.reason < 13 ? r.reason : 13);
            if (!(texture_events & (1u << event))) {
                texture_events |= 1u << event;
                stray_log_textures(&r);
            }
        }
        if ((int)r.phase != last_phase) {
            if (r.phase == STRAY_PHASE_UNAVAILABLE || r.phase == STRAY_PHASE_DISPATCH_ERR)
                lg("Stray: failed=%s rc=0x%08x cleanup=0x%08x linked=%u",
                   r.phase == STRAY_PHASE_UNAVAILABLE ? stray_phase_name(r.failed_phase) : "dispatch",
                   (unsigned)r.error, (unsigned)r.cleanup_rc, r.linked);
            last_phase = (int)r.phase;
            lg("Stray QSSR: phase=%s err=%d mod=%d view=%ux%u out=%ux%u bytes=%llu frames=%u skipped=%u reason=%u down=%u",
               stray_phase_name(r.phase), r.error, r.module,
               r.view_w, r.view_h, r.out_w, r.out_h,
               (unsigned long long)r.bytes, r.frames, r.skipped, r.reason, r.has_downsampled);
            if (r.phase == STRAY_PHASE_DRAWING && !drawing_notified) {
                drawing_notified = 1;
                notify("Stray: QSSR active (%ux%u -> %ux%u).", r.view_w, r.view_h, r.out_w, r.out_h);
            } else if (r.phase == STRAY_PHASE_UNAVAILABLE || r.phase == STRAY_PHASE_DISPATCH_ERR) {
                notify("Stray: QSSR fallback (%s, err %d).", stray_phase_name(r.phase), r.error);
            }
        }

        if (now >= next_log) {
            next_log = now + (now - started < 5000 ? 1000 : 10000);
            lg("Stray QSSR heartbeat: phase=%s frames=%u skipped=%u reason=%u cmd=%uB view=%ux%u out=%ux%u",
               stray_phase_name(r.phase), r.frames, r.skipped, r.reason,
               r.command_bytes, r.view_w, r.view_h, r.out_w, r.out_h);
        }

        usleep(r.phase == STRAY_PHASE_LINKING || r.phase == STRAY_PHASE_LOADING ? 2000 : 50000);
    }
    upscaler_live_clear();
    lg("Stray: monitor ended after %lldms last_phase=%s checkpoints=%#x read_errors=%u",
       (long long)(now_ms() - started), last_phase < 0 ? "none" : stray_phase_name((uint8_t)last_phase),
       seen, read_errors);
}

static int stray_ready(void) { return GAME_READY; }

const struct game_core core_stray_01002000 = {
    .version  = GAME_VERSION,
    .windows  = stray_01002000_signatures,
    .nwindows = sizeof stray_01002000_signatures / sizeof stray_01002000_signatures[0],
    .ready    = stray_ready,
    .run      = stray_run_core,
};

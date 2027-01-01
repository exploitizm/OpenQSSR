/* EA SPORTS FC 27 (PPSA34015 01.000.004) QSSR host core
 * (native PS5 Pro PSSR pipeline -> PSML 2b on base PS5). */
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
#include "fc27_qssr.h"
#include "fc27_device.h"

extern char g_game_title_id[16];
extern void lg(const char *fmt, ...);
extern void notify(const char *fmt, ...);
extern int64_t now_ms(void);

static const uint8_t fc27_psml_sha256[32] = {
    0x3e,0x03,0x83,0x74,0x36,0x8d,0x19,0x6c,0x9b,0xc4,0x2c,0xc0,0x16,0x7e,0x80,0xa6,
    0x3f,0x29,0xd4,0x41,0x3d,0x71,0x10,0xe4,0x23,0x3b,0x3b,0xfb,0x3a,0xe2,0x5a,0x18
};
#define FC27_PSML_BYTES 927818u
#define FC27_NROUTES (sizeof fc27_routes / sizeof fc27_routes[0])

static uint32_t f32_bits(float v) {
    uint32_t b;
    memcpy(&b, &v, sizeof b);
    return b;
}

static uint32_t fc27_sharpness(const struct upscaler_game_cfg *cfg) {
    return cfg->sharpness ? f32_bits(cfg->sharpness / 100.0f) : 0u;
}

static int fc27_gone(pid_t pid, uint64_t cr3) {
    return proc_cr3(pid) != cr3;
}

static int fc27_read(uint64_t va, void *buf, size_t n) {
    return phys_rw(va, buf, n, 0);
}

static int fc27_matches(uint64_t va, const void *buf, size_t n) {
    static uint8_t check[4096];
    return n <= sizeof check && !fc27_read(va, check, n) && !memcmp(check, buf, n);
}

static int fc27_put(pid_t pid, uint64_t cr3, uint64_t va, const void *buf, size_t n) {
    if (fc27_gone(pid, cr3) || phys_rw(va, (void *)buf, n, 1)) return 0;
    return fc27_matches(va, buf, n);
}

static const char *fc27_phase_name(uint32_t p) {
    static const char *const names[] = {
        "IDLE", "WAIT_HOST", "LOADING", "LINKING", "READY", "DRAWING", "DISPATCH_ERR", "UNAVAILABLE",
    };
    return p < sizeof names / sizeof names[0] ? names[p] : "?";
}

static int fc27_link_exports(pid_t pid, uint32_t module, const struct qs_offsets *offs, struct qs_api *api) {
    intptr_t mbase = kernel_dynlib_mapbase_addr(pid, module);
    if (mbase <= 0) {
        lg("FC 27 QSSR: kernel_dynlib_mapbase_addr(%u) failed (%ld)", module, (long)mbase);
        return 0;
    }
#define FC27_BIND(name, nid, off) do { \
    intptr_t fn = kernel_dynlib_resolve(pid, module, nid); \
    if (fn <= mbase || (uint64_t)(fn - mbase) != offs->rva[QS_IDX_##name]) { \
        lg("FC 27 QSSR: export mismatch for " #name " (got %lx, want +%x)", \
           (unsigned long)fn, offs->rva[QS_IDX_##name]); \
        return 0; \
    } \
    api->name = (__typeof__(api->name))fn; \
} while (0);
    QS_PSML_EXPORTS(FC27_BIND)
#undef FC27_BIND
    return 1;
}

static int fc27_routes_are(uint64_t base, int patched) {
    for (size_t i = 0; i < FC27_NROUTES; i++) {
        const struct fc27_route *r = &fc27_routes[i];
        if (!fc27_matches(base + r->site, patched ? r->after : r->before, r->size)) {
            if (!patched) lg("FC 27 QSSR: unexpected bytes at %#x", r->site);
            return 0;
        }
    }
    return 1;
}

static int fc27_install(pid_t pid, uint64_t base, uint64_t cr3) {
    if (fc27_gone(pid, cr3)) return 0;
    if (fc27_routes_are(base, 1)) {
        if (!fc27_matches(base + FC27_CODE_CAVE, fc27_device_code, sizeof fc27_device_code)) {
            lg("FC 27 QSSR: another payload build is installed; restart the game");
            return 0;
        }
        lg("FC 27 QSSR: hooks already installed; re-attaching");
        return 1;
    }
    if (!fc27_routes_are(base, 0) ||
        !fc27_put(pid, cr3, base + FC27_CODE_CAVE, fc27_device_code, sizeof fc27_device_code))
        return 0;
    for (size_t i = 0; i < FC27_NROUTES; i++) {
        if (fc27_put(pid, cr3, base + fc27_routes[i].site, fc27_routes[i].after, fc27_routes[i].size)) continue;
        for (size_t j = i + 1; j > 0 && !fc27_gone(pid, cr3); j--) {
            const struct fc27_route *r = &fc27_routes[j - 1];
            fc27_put(pid, cr3, base + r->site, r->before, r->size);
        }
        return 0;
    }
    return 1;
}

/* Point the render module's PSSR packet wrapper at our dispatch. The game calls it in PSSR mode only,
 * which the mode hook does not select before host.ready, so nothing runs it while it is written.
 * 1 = hooked, 0 = not loaded or not readable yet, -1 = not the module we know. */
static int fc27_hook_render(pid_t pid, uint64_t base, uint64_t cr3) {
    uint32_t module = 0;
    if (kernel_dynlib_handle(pid, FC27_RENDER_MODULE, &module) || !module) return 0;
    intptr_t mbase = kernel_dynlib_mapbase_addr(pid, module);
    if (mbase <= 0) return 0;
    for (size_t i = 0; i < sizeof fc27_01000004_render_windows / sizeof fc27_01000004_render_windows[0]; i++) {
        const struct game_window *w = &fc27_01000004_render_windows[i];
        uint8_t got[sizeof w->bytes];
        if (fc27_read((uint64_t)mbase + w->rva, got, sizeof got)) return 0;
        if (memcmp(got, w->bytes, sizeof got)) {
            lg("FC 27 QSSR: unknown %s (bytes at %#x)", FC27_RENDER_MODULE, w->rva);
            return -1;
        }
    }
    uint64_t site = (uint64_t)mbase + FC27_RENDER_DISPATCH, target = base + FC27_DEVICE_DISPATCH;
    uint8_t jump[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0}; /* movabs rax, target; jmp rax */
    memcpy(jump + 2, &target, sizeof target);
    _Static_assert(sizeof jump == sizeof fc27_01000004_render_dispatch, "render hook size");
    if (fc27_matches(site, jump, sizeof jump)) return 1;
    if (!fc27_matches(site, fc27_01000004_render_dispatch, sizeof jump)) {
        lg("FC 27 QSSR: unexpected bytes at %s+%#x", FC27_RENDER_MODULE, FC27_RENDER_DISPATCH);
        return -1;
    }
    if (!fc27_put(pid, cr3, site, jump, sizeof jump)) {
        fc27_put(pid, cr3, site, fc27_01000004_render_dispatch, sizeof jump);
        return -1;
    }
    lg("FC 27 QSSR: hooked %s @ %llx", FC27_RENDER_MODULE, (unsigned long long)site);
    return 1;
}

/* The device maps its state on the first frame of an upscaled view; 0 until then. */
static uint64_t fc27_state_va(uint64_t base) {
    uint64_t va = 0;
    uint32_t head[2];
    if (fc27_read(base + FC27_STATE_SLOT, &va, sizeof va) || !va || (va & 0x3fff) || va >> 47) return 0;
    if (fc27_read(va, head, sizeof head) || head[0] != FC27_MAGIC || head[1] != sizeof(struct fc27_state)) return 0;
    return va;
}

static void fc27_run_core(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)eboot_base;
    struct upscaler_game_cfg cfg;
    if (!upscaler_cfg_load("fc27", &cfg) || !cfg.enabled || !strcmp(cfg.backend, "PSSR")) {
        lg("FC 27 QSSR: disabled in config (enabled=%d backend=%s), leaving untouched", cfg.enabled, cfg.backend);
        return;
    }

    if (upscaler_is_ps5_pro()) {
        lg("FC 27 QSSR: PS5 Pro runs the game's own PSSR, leaving untouched");
        return;
    }

    struct qs_offsets offs = {0};
    const char *mod_path = QS_MODULE_PATH;
    enum qs_module_result mr = qs_verify_module(mod_path, FC27_PSML_BYTES, fc27_psml_sha256, &offs);
    if (mr != QS_FILE_OK) {
        struct qs_offsets alt_offs = {0};
        enum qs_module_result alt = qs_verify_module(QS_ALT_MODULE_PATH, FC27_PSML_BYTES, fc27_psml_sha256, &alt_offs);
        if (alt == QS_FILE_OK || (alt == QS_FILE_UNTESTED && mr != QS_FILE_UNTESTED) || mr == QS_FILE_MISSING) {
            mod_path = QS_ALT_MODULE_PATH;
            offs = alt_offs;
            mr = alt;
        }
    }
    if (mr != QS_FILE_OK && mr != QS_FILE_UNTESTED) {
        lg("FC 27 QSSR: PSML module unavailable (result=%d)", (int)mr);
        notify("EA SPORTS FC 27: Missing or invalid %s.", QS_MODULE);
        return;
    }
    struct fc27_host host;
    memset(&host, 0, sizeof host);
    uint32_t ga = 0, gb = 0, pa = 0, pb = 0;
    if (qs_prepare_prx_for_title(g_game_title_id, mod_path, host.module, sizeof host.module, &ga, &gb, &pa, &pb))
        lg("FC 27 QSSR: backport SDK mismatch (game %08x/%08x, PRX %08x/%08x) -> using %s", ga, gb, pa, pb, host.module);
    lg("FC 27 QSSR: selected %s (result=%d)", host.module, (int)mr);
    host.sharpness = fc27_sharpness(&cfg);

    time_t last_mtime = upscaler_cfg_mtime("fc27");
    uint32_t last_gen = upscaler_cfg_generation();

    g_cr3 = proc_cr3(pid);
    if (!g_cr3 || g_cr3 != cr3) return;

    lg("FC 27 QSSR: stopping pid %d to install native PSSR->QSSR hooks (%zu sites)", pid, FC27_NROUTES);
    if (kill(pid, SIGSTOP)) {
        lg("FC 27 QSSR: SIGSTOP failed (errno %d)", errno);
        return;
    }
    usleep(10000);
    int ok = fc27_install(pid, base, cr3);
    kill(pid, SIGCONT);
    if (!ok) {
        notify("EA SPORTS FC 27: QSSR hook failed. Check payload.log.");
        return;
    }
    lg("FC 27 QSSR: armed (%zu bytes @ %llx, %zu sites)", sizeof fc27_device_code,
       (unsigned long long)(base + FC27_CODE_CAVE), FC27_NROUTES);
    notify("EA SPORTS FC 27: QSSR armed (experimental).");

    strncpy(g_live.slug, "fc27", sizeof g_live.slug - 1);
    strncpy(g_live.name, "EA SPORTS FC 27", sizeof g_live.name - 1);
    strncpy(g_live.title_id, g_game_title_id, sizeof g_live.title_id - 1);
    strncpy(g_live.version, GAME_VERSION, sizeof g_live.version - 1);
    strcpy(g_live.phase, "ARMED");
    upscaler_live_publish();

    uint32_t last_phase = UINT32_MAX, last_mode = UINT32_MAX, last_aa = UINT32_MAX;
    int drawing_notified = 0, render = 0;
    int64_t next_log = now_ms() + 5000, next_cfg_check = now_ms() + 1000;

    while (!fc27_gone(pid, cr3)) {
        int64_t now = now_ms();
        if (!render) {
            render = fc27_hook_render(pid, base, cr3);
            if (render < 0) notify("EA SPORTS FC 27: Unknown render module, keeping FSR 3.");
        }
        uint64_t va = fc27_state_va(base);
        struct fc27_state s;
        if (!va || fc27_read(va, &s, sizeof s)) {
            if (now >= next_log) {
                next_log = now + 10000;
                lg("FC 27 QSSR: waiting for a rendered view (render module %s)", render > 0 ? "hooked" : "not hooked");
            }
            usleep(20000);
            continue;
        }
        const struct fc27_report *r = &s.report;

        if (render > 0 && !s.host.ready) {
            uint32_t one = 1;
            if (fc27_put(pid, cr3, va + offsetof(struct fc27_state, host), &host, sizeof host) &&
                fc27_put(pid, cr3, va + offsetof(struct fc27_state, host.ready), &one, sizeof one))
                lg("FC 27 QSSR: state @ %llx, device enabled", (unsigned long long)va);
        }
        if (r->phase == FC27_PHASE_LINKING && !s.host.linked && r->module > 0) {
            struct qs_api api = {0};
            uint32_t linked = fc27_link_exports(pid, (uint32_t)r->module, &offs, &api) ? 1u : 2u;
            if (linked == 1u && !fc27_put(pid, cr3, va + offsetof(struct fc27_state, host.api), &api, sizeof api))
                linked = 2u;
            fc27_put(pid, cr3, va + offsetof(struct fc27_state, host.linked), &linked, sizeof linked);
            lg("FC 27 QSSR: link module=%d -> linked=%u", r->module, linked);
        }

        uint32_t cur_gen = upscaler_cfg_generation();
        if (cur_gen != last_gen || now >= next_cfg_check) {
            next_cfg_check = now + 1000;
            time_t mt = upscaler_cfg_mtime("fc27");
            if (cur_gen != last_gen || (mt && mt != last_mtime)) {
                last_gen = cur_gen;
                last_mtime = mt;
                if (upscaler_cfg_load("fc27", &cfg)) {
                    host.sharpness = fc27_sharpness(&cfg);
                    fc27_put(pid, cr3, va + offsetof(struct fc27_state, host.sharpness),
                             &host.sharpness, sizeof host.sharpness);
                    lg("FC 27 QSSR: live sharpness updated (%d%%)", cfg.sharpness);
                }
            }
        }

        strncpy(g_live.phase, fc27_phase_name(r->phase), sizeof g_live.phase - 1);
        g_live.active = r->phase == FC27_PHASE_DRAWING;
        g_live.error = r->error;
        g_live.view_w = r->view_w;
        g_live.view_h = r->view_h;
        g_live.out_w = r->out_w;
        g_live.out_h = r->out_h;
        g_live.frames = r->frames;
        g_live.skipped = r->skipped;
        g_live.command_bytes = r->command_bytes;
        upscaler_live_publish();

        /* Mode 0x8xx with aa 2 is FSR 3, the only one that is replaced. */
        if (r->mode != last_mode || r->aa != last_aa) {
            last_mode = r->mode;
            last_aa = r->aa;
            lg("FC 27 QSSR: game selects upscaler mode %#x, aa %u%s", r->mode, r->aa,
               r->aa == 2u && (r->mode & ~15u) == FC27_MODE_FSR3 ? "" : " (not FSR 3, left alone)");
        }
        if (r->phase != last_phase || now >= next_log) {
            next_log = now + 10000;
            lg("FC 27 QSSR: phase=%s err=%#x mod=%d view=%ux%u out=%ux%u frames=%u skipped=%u cmd=%uB",
               fc27_phase_name(r->phase), (unsigned)r->error, r->module, r->view_w, r->view_h, r->out_w, r->out_h,
               r->frames, r->skipped, r->command_bytes);
        }
        if (r->phase != last_phase) {
            last_phase = r->phase;
            if (r->phase == FC27_PHASE_DRAWING && !drawing_notified) {
                drawing_notified = 1;
                notify("EA SPORTS FC 27: QSSR active (%ux%u -> %ux%u).", r->view_w, r->view_h, r->out_w, r->out_h);
            } else if (r->phase == FC27_PHASE_UNAVAILABLE || r->phase == FC27_PHASE_DISPATCH_ERR) {
                notify("EA SPORTS FC 27: QSSR error (%s, %#x). Back on FSR 3.",
                       fc27_phase_name(r->phase), (unsigned)r->error);
            }
        }
        usleep(r->phase < FC27_PHASE_READY ? 2000 : 50000);
    }
    upscaler_live_clear();
    lg("EA SPORTS FC 27 exited: detaching QSSR monitor");
}

static int fc27_ready(void) { return GAME_READY; }

const struct game_core core_fc27_01000004 = {
    .version  = GAME_VERSION,
    .windows  = fc27_01000004_signatures,
    .nwindows = sizeof fc27_01000004_signatures / sizeof fc27_01000004_signatures[0],
    .ready    = fc27_ready,
    .run      = fc27_run_core,
};

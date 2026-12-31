/* GTA VI version-specific QSSR core. Compiled once per supported build
 * with -Isrc/titles/gta6/builds/<ver> -Isrc/obj/gta6/<ver>. */
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <ps5/kernel.h>
#include "common/title_registry.h"
#include "common/phys_mem.h"
#include "common/paths.h"
#include "common/config.h"
#include "build.h"
#include "backends/qssr_types.h"

extern char g_game_title_id[16];
extern void lg(const char *fmt, ...);
extern void notify(const char *fmt, ...);
extern int64_t now_ms(void);
extern int64_t game_age_ms(void);

static int game_title_known(const char *tid) {
    return !strcmp(tid, "PPSA01547") || !strcmp(tid, "PPSA38500");
}

static uint64_t g_base;
static pid_t g_pid;
static int g_late, qs_available, g_own_gone;

static int own_gone(pid_t pid) {
    if (!g_own_gone && proc_cr3(pid) != g_cr3) {
        g_own_gone = 1;
        lg("GTA VI is gone: QSSR stops its work in it");
    }
    return g_own_gone;
}

static int game_stop(void) {
    if (own_gone(g_pid) || kill(g_pid, SIGSTOP)) return -1;
    usleep(10000);
    if (own_gone(g_pid)) { kill(g_pid, SIGCONT); return -1; }
    return 0;
}

static void game_cont(void) { kill(g_pid, SIGCONT); }

static int qs_read(uint64_t va, void *buf, size_t n) { return phys_rw(va, buf, n, 0); }
static int qs_matches(uint64_t addr, const void *bytes, size_t n) {
    static uint8_t check[16384];
    return n <= sizeof check && !qs_read(addr, check, n) && !memcmp(check, bytes, n);
}
static int qs_put(uint64_t addr, const void *bytes, size_t n) {
    return !own_gone(g_pid) && !phys_rw(addr, (void *)bytes, n, 1) && qs_matches(addr, bytes, n);
}

#include "backends/psml_verify.h"
#include "host.h"

static void run_core(pid_t pid, uint64_t base, uint64_t cr3) {
    (void)eboot_base;
    qs_begin_launch(g_game_title_id);
    if (!qs_available) return;
    lg("Selected %s", qs_module_path);

    struct upscaler_game_cfg cfg;
    uint32_t last_gen = upscaler_cfg_generation();
    time_t last_mtime = upscaler_cfg_mtime("gta6");
    if (!upscaler_cfg_load("gta6", &cfg) || !cfg.enabled) {
        lg("gta6 settings unavailable or disabled during launch, skipping");
        return;
    }
    lg("GTA VI QSSR: config enabled=%d backend=%s sharpness=%d screen_pct=%d",
       cfg.enabled, cfg.backend, cfg.sharpness, cfg.screen_pct);

    g_cr3 = proc_cr3(pid);
    if (!g_cr3 || g_cr3 != cr3) return;
    g_pid = pid;
    g_base = base;
    g_late = game_age_ms() >= 10000;
    g_own_gone = 0;

    int64_t until = now_ms() + 3000;
    while (!g_late && now_ms() < until && !own_gone(pid) && !qs_early()) {
        uint8_t selected = 0;
        if (!qs_read(g_base + QS_SELECTED, &selected, 1) && selected) break;
        usleep(5000);
    }
    if (own_gone(pid)) return;
    qs_start(&cfg);
    if (!qs_available) return;
    if (!qs_installed) {
        notify("QSSR skipped. Start before GTA VI with stock resolution.");
        return;
    }

    strncpy(g_live.slug, "gta6", sizeof g_live.slug - 1);
    strncpy(g_live.name, "Grand Theft Auto VI", sizeof g_live.name - 1);
    strncpy(g_live.title_id, g_game_title_id, sizeof g_live.title_id - 1);
    strncpy(g_live.version, GAME_VERSION, sizeof g_live.version - 1);
    strcpy(g_live.phase, "INSTALLED");
    upscaler_live_publish();

    int cur_enabled = cfg.enabled;
    int cur_sharpness = cfg.sharpness;
#ifdef VI_QSSR_LIVE_INPUT
    int cur_screen_pct = cfg.screen_pct;
#endif
    int64_t next_cfg_check = now_ms() + 1000;

    while (!own_gone(pid)) {
        int64_t now = now_ms();
        qs_tick(now);
        if (g_own_gone) break;

        uint32_t cur_gen = upscaler_cfg_generation();
        if (cur_gen != last_gen || now >= next_cfg_check) {
            next_cfg_check = now + 1000;
            time_t mt = upscaler_cfg_mtime("gta6");
            if (cur_gen != last_gen || mt != last_mtime) {
                last_gen = cur_gen;
                last_mtime = mt;
                if (upscaler_cfg_load("gta6", &cfg)) {
                    if (cfg.enabled != cur_enabled) {
                        if (!qs_request(cfg.enabled, now))
                            cur_enabled = cfg.enabled;
                    }
                    if (cfg.sharpness != cur_sharpness) {
                        if (!qs_set_sharpness(cfg.sharpness))
                            cur_sharpness = cfg.sharpness;
                    }
#ifdef VI_QSSR_LIVE_INPUT
                    if (cfg.screen_pct != cur_screen_pct) {
                        if (!qs_stage_input(gta6_input_index(cfg.screen_pct), now))
                            cur_screen_pct = cfg.screen_pct;
                    }
#endif
                    lg("GTA VI QSSR: live config reloaded (enabled=%d sharp=%d pct=%d)",
                       cfg.enabled, cfg.sharpness, cfg.screen_pct);
                }
            }
        }
        usleep(qs_waiting ? 2000 : 50000);
    }
    upscaler_live_clear();
}

static int ready(void) { return GAME_READY; }
const struct game_core GAME_CORE = {
    GAME_VERSION, game_signatures, sizeof game_signatures / sizeof game_signatures[0], ready, run_core
};

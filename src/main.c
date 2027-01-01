/* OpenQSSR: unified multi-title QSSR / PSSR homebrew payload for PS5. */
#include <errno.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/user.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>
#include "common/paths.h"
#include "common/title_registry.h"
#include "common/phys_mem.h"
#include "common/proc_list.h"
#include "common/config.h"
#include "common/webui.h"
#include "titles/registry.h"

#define OLD_LOGS 2
#define VERSION "0.1.1"
#define LOCK_PORT 47995

static const char g_build[] = "OpenQSSR " VERSION;

int64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#include "common/startup.h"
#include "common/identify.h"

static int claim(int port) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in sa = {0};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(port);
    if (!bind(fd, (struct sockaddr *)&sa, sizeof sa)) return fd;
    int occupied = errno == EADDRINUSE;
    close(fd);
    return occupied ? -2 : -1;
}

static int detect_ps5_pro(void) {
    pid_t self = getpid();
    uint32_t hk = 0;
    if (kernel_dynlib_handle(self, "libkernel_web.sprx", &hk) &&
        kernel_dynlib_handle(self, "libkernel.sprx", &hk) &&
        kernel_dynlib_handle(self, "libkernel_sys.sprx", &hk))
        return 0;
    intptr_t fn = kernel_dynlib_resolve(self, hk, "tU5e3f9gSiU"); /* sceKernelIsProsperoPro */
    if (fn <= 0) return 0;
    typedef int (*is_pro_fn)(void);
    return ((is_pro_fn)fn)() != 0;
}

static void run_title(const struct upscaler_title *title, pid_t pid) {
    if (!title_is_ready(title)) {
        g_live = (struct upscaler_live_status){.phase = "UNAVAILABLE"};
        snprintf(g_live.slug, sizeof g_live.slug, "%s", title->slug);
        snprintf(g_live.name, sizeof g_live.name, "%s", title->name);
        snprintf(g_live.title_id, sizeof g_live.title_id, "%s", g_game_title_id);
        upscaler_live_publish();
        lg("%s (%s) pid %d: no runnable renderer, leaving game untouched",
           title->name, g_game_title_id, pid);
        return;
    }
    /* If disabled in per-game config, leave the game 100% untouched:
     * no memory reads, no SIGSTOP, no code injection. */
    struct upscaler_game_cfg cfg;
    if (!upscaler_cfg_load(title->slug, &cfg) || !cfg.enabled) {
        lg("%s (%s) pid %d: disabled or missing valid settings, skipping game",
           title->name, g_game_title_id, pid);
        return;
    }
    if (!strcmp(cfg.backend, "PSSR") &&
        (!upscaler_is_ps5_pro() || !(title->backend_caps & UPSCALER_CAP_PSSR))) {
        lg("%s (%s) pid %d: PSSR requested but unavailable on this console/title, skipping game",
           title->name, g_game_title_id, pid);
        return;
    }
    if (!strcmp(title->slug, "stray"))
        lg("Stray: enabled, starting build identification pid=%d", pid);
    uint64_t base = 0;
    const struct game_core *core = identify_title_build(title, pid, &base);
    if (!core || !core->run) return;
    core->run(pid, base, g_cr3);
}

int main(void) {
    if (claim(LOCK_PORT) < 0) return 1;
    syscall(SYS_thr_set_name, -1, "OpenQSSR.elf");
    mkdir(OPENQSSR_DATA_DIR, 0777);
    log_open();
    for (size_t i = 0; i < NTITLES; i++) {
        if (upscaler_cfg_ensure(TITLES[i]->slug))
            lg("Created default config %s/%s.txt", OPENQSSR_DATA_DIR, TITLES[i]->slug);
    }
    int is_pro = detect_ps5_pro();
    upscaler_set_ps5_pro(is_pro);
    lg("OpenQSSR %s started (%s)", VERSION, is_pro ? "PS5 Pro" : "Base PS5");
    if (webui_start()) notify("Web UI failed to start.");
    else notify("v" VERSION " loaded (%zu titles). Web UI on :%d", (size_t)NTITLES, WEBUI_PORT);
    const struct upscaler_title *title = NULL;
    pid_t pid = find_supported_game(&title);
    int first = pid > 0;
    for (;;) {
        if (pid <= 0 || !title) {
            usleep(20000);
            pid = find_supported_game(&title);
            continue;
        }
        game_dated(pid, first);
        first = 0;
        run_title(title, pid);
        while (find_supported_game(NULL) == pid) usleep(100000);
        upscaler_live_clear();
        pid = -1;
        title = NULL;
    }
}

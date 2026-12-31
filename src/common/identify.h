/* Safe multi-title executable version identification.
 * Uses mdbg_copyout first on firmware >= 14.00 to avoid panicking on locked PSN copies. */
#ifndef OPENQSSR_IDENTIFY_H
#define OPENQSSR_IDENTIFY_H

#define UNREAD_WORDS "could not read the code of this game, so nothing was changed (see payload.log)."
#define ASK_FW      0x14000000u
#define ASK_MS      30000
#define ASK_FAST_MS 3000

static int game_read(uint64_t va, void *buf, size_t len) {
    return phys_rw(va, buf, len, 0);
}
static pid_t g_ask_pid;
static int mdbg_read(uint64_t va, void *buf, size_t len) {
    return mdbg_copyout(g_ask_pid, (intptr_t)va, buf, len);
}
static int ask_first(void) {
    uint32_t fw = kernel_get_fw_version();
    return !fw || fw >= ASK_FW;
}

static struct { pid_t pid; struct timeval start; } g_refused;
static int refused_before(pid_t pid) {
    return pid == g_refused.pid && g_refused.start.tv_sec && g_refused.start.tv_sec == g_game_start.tv_sec &&
           g_refused.start.tv_usec == g_game_start.tv_usec;
}

static const struct game_core *identify_title_build(const struct upscaler_title *title, pid_t pid, uint64_t *base) {
    const struct game_core *core = NULL;
    enum game_build result = GAME_UNREADABLE;
    enum window_answer got = WINDOW_NOT_IN;
    int any_ready = 0;
    for (size_t i = 0; i < title->ncores; i++)
        if (title->cores[i]->ready && title->cores[i]->ready()) any_ready = 1;
    if (!any_ready) {
        lg("%s (%s) pid %d detected: scaffold only (no ready builds yet, leaving game untouched)",
           title->name, g_game_title_id, pid);
        return NULL;
    }

    const int ask = ask_first();
    const int64_t begin = ask ? now_ms() : 0;
    uint64_t base_ok = 0, cr3_ok = 0;
    int looks = 0;
    char how[96] = "";
    if (ask) {
        if (refused_before(pid)) return NULL;
        g_ask_pid = pid;
        lg_step("Game found: checking code through mdbg before touching direct map");
    }
    for (int i = 0; ask ? now_ms() - begin < ASK_MS : i < 4000; i++) {
        *base = eboot_base(pid);
        if (*base && (g_cr3 = proc_cr3(pid))) {
            if (ask && (*base != base_ok || g_cr3 != cr3_ok)) {
                looks++;
                result = game_ask(title->cores, title->ncores, *base, mdbg_read, &core, &got);
                if (result == GAME_MISMATCH) break;
                if (result == GAME_MATCH) {
                    base_ok = *base; cr3_ok = g_cr3;
                    result = GAME_UNREADABLE;
                    continue;
                }
            } else {
                result = game_pick(title->cores, title->ncores, *base, game_read, &core);
                if (result != GAME_UNREADABLE) break;
            }
        }
        if (i % 20 == 0 && find_supported_game(NULL) != pid) return NULL;
        const int slow = ask && now_ms() - begin >= ASK_FAST_MS;
        usleep(slow ? 100000 : 5000);
        if (slow && find_supported_game(NULL) != pid) return NULL;
    }
    if (ask) snprintf(how, sizeof how, ", asked through mdbg %d time%s, known %lld ms after it was found",
                      looks, looks == 1 ? "" : "s", (long long)(now_ms() - begin));
    if (result == GAME_MATCH && core->ready && core->ready()) {
        lg("%s %s %s pid %d base 0x%llx (code matches%s)", title->name, g_game_title_id, core->version, pid,
           (unsigned long long)*base, how);
        return core;
    }
    if (ask && result == GAME_UNREADABLE) {
        if (find_supported_game(NULL) != pid) return NULL;
        if (got == WINDOW_LOCKED || got == WINDOW_REFUSED) {
            g_refused.pid = pid; g_refused.start = g_game_start;
            lg("%s %s pid %d left alone (mdbg %s, %d looks in %lld ms)", title->name, g_game_title_id, pid,
               got == WINDOW_LOCKED ? "locked" : "refused", looks, (long long)(now_ms() - begin));
            if (got == WINDOW_LOCKED)
                notify("%s appears to be a locked PS Store copy on this firmware; nothing was changed.", title->name);
            else notify(UNREAD_WORDS);
            return NULL;
        }
    }
    char known[96] = "";
    int ready_cnt = 0;
    for (size_t i = 0; i < title->ncores; i++) {
        if (!title->cores[i]->ready || !title->cores[i]->ready()) continue;
        size_t k = strlen(known);
        snprintf(known + k, sizeof known - k, "%s%s", ready_cnt++ ? ", " : "", title->cores[i]->version);
    }
    lg("%s %s pid %d skipped (%s, expected %s)", title->name, g_game_title_id, pid,
       result == GAME_MATCH ? "build not ready" : result == GAME_MISMATCH ? "different executable" : "unreadable",
       known);
    if (result == GAME_UNREADABLE)
        notify(UNREAD_WORDS);
    else
        notify("%s (%s) version is unsupported by OpenQSSR " VERSION " (supports: %s).",
               title->name, g_game_title_id, known);
    return NULL;
}

#endif

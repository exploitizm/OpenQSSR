/* Logging, PS5 notifications, and multi-title process watcher. */
#pragma once
#include <pthread.h>

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct { char pad[45]; char msg[3075]; } notify_t;
int sceKernelSendNotificationRequest(int, notify_t *, size_t, int);

static FILE *g_log;
static long g_log_size;
#define LOG_MAX 1000000

static int local_tm(time_t t, struct tm *tm) {
    memset(tm, 0, sizeof *tm);
    (void)localtime_r(&t, tm);
    return tm->tm_mday >= 1 && tm->tm_mday <= 31 && tm->tm_mon >= 0 && tm->tm_mon <= 11;
}

static void log_open(void) {
    if (g_log) fclose(g_log);
    for (int i = OLD_LOGS; i > 0; i--) {
        char from[64], to[64];
        if (i > 1) snprintf(from, sizeof from, OPENQSSR_LOG_PATH ".%d", i - 1);
        else snprintf(from, sizeof from, OPENQSSR_LOG_PATH);
        snprintf(to, sizeof to, OPENQSSR_LOG_PATH ".%d", i);
        rename(from, to);
    }
    g_log = fopen(OPENQSSR_LOG_PATH, "w");
    g_log_size = 0;
}

void lg(const char *fmt, ...) {
    char b[1024]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    pthread_mutex_lock(&log_lock);
    if (g_log) {
        struct timeval tv; struct tm tm; char ts[32] = "";
        gettimeofday(&tv, NULL);
        time_t t = tv.tv_sec;
        if (local_tm(t, &tm)) strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tm);
        g_log_size += fprintf(g_log, "%s.%03d %s\n", ts, (int)(tv.tv_usec / 1000), b);
        fflush(g_log);
        fsync(fileno(g_log));
        if (g_log_size > LOG_MAX) {
            log_open();
            if (g_log) g_log_size += fprintf(g_log, "%s: log rotated\n", g_build);
        }
    }
    pthread_mutex_unlock(&log_lock);
    klog_printf("[OpenQSSR] %s\n", b);
}

void lg_step(const char *what) {
    lg("%s", what);
}

void notify(const char *fmt, ...) {
    notify_t n; va_list ap; memset(&n, 0, sizeof n);
    strcpy(n.msg, "OpenQSSR: ");
    va_start(ap, fmt); vsnprintf(n.msg + strlen(n.msg), 2000, fmt, ap); va_end(ap);
    lg("NOTE %s", n.msg);
    sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
}

/* Active game process tracking across all registered titles. */
static struct timeval g_game_start;
char g_game_title_id[16];
static const struct upscaler_title *g_game_title;

struct find_ctx {
    pid_t pid;
    const struct upscaler_title *title;
};

static int match_registered_game(const struct kinfo_proc *ki, void *arg) {
    struct find_ctx *ctx = arg;
    char tid[16];
    if (strncmp(ki->ki_comm, "eboot.bin", 9) || title_of(ki->ki_pid, tid)) return 0;
    for (size_t i = 0; i < NTITLES; i++) {
        if (title_matches_id(TITLES[i], tid)) {
            ctx->pid = ki->ki_pid;
            ctx->title = TITLES[i];
            g_game_start = ki->ki_start;
            memcpy(g_game_title_id, tid, 10);
            g_game_title = TITLES[i];
            return 1;
        }
    }
    return 0;
}

static pid_t find_supported_game(const struct upscaler_title **out_title) {
    struct find_ctx ctx = { -1, NULL };
    proc_each(match_registered_game, &ctx);
    if (out_title) *out_title = ctx.title;
    return ctx.pid;
}

static int64_t g_game_t0;
int g_found_running;
int64_t game_age_ms(void) { return now_ms() - g_game_t0; }

static void game_dated(pid_t pid, int running) {
    static pid_t last; static struct timeval start;
    if (pid == last && start.tv_sec && start.tv_sec == g_game_start.tv_sec && start.tv_usec == g_game_start.tv_usec) return;
    last = pid; start = g_game_start;
    g_found_running = running;
    g_game_t0 = now_ms();
    if (!running) return;
    struct timeval now; gettimeofday(&now, NULL);
    int64_t age = g_game_start.tv_sec ? (int64_t)(now.tv_sec - g_game_start.tv_sec) * 1000 + (now.tv_usec - g_game_start.tv_usec) / 1000 : -1;
    if (age < 0) { g_game_t0 -= 3600000; lg("%s was already running (start time unreadable)", g_game_title ? g_game_title->name : "Game"); return; }
    g_game_t0 -= age;
    lg("%s (%s) was already running, for %lld ms", g_game_title ? g_game_title->name : "Game", g_game_title_id, (long long)age);
}

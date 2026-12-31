/* Per-game config persistence and live telemetry state. */
#include <pthread.h>
#include <strings.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "common/paths.h"
#include "common/config.h"

struct upscaler_live_status g_live;
static struct upscaler_live_status published;
static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t generation;
static int ps5_pro;

int upscaler_is_ps5_pro(void) {
    return __atomic_load_n(&ps5_pro, __ATOMIC_ACQUIRE);
}

void upscaler_set_ps5_pro(int is_pro) {
    __atomic_store_n(&ps5_pro, is_pro ? 1 : 0, __ATOMIC_RELEASE);
}

uint32_t upscaler_cfg_generation(void) {
    return __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
}

void upscaler_live_publish(void) {
    pthread_mutex_lock(&live_lock);
    published = g_live;
    pthread_mutex_unlock(&live_lock);
}

struct upscaler_live_status upscaler_live_snapshot(void) {
    pthread_mutex_lock(&live_lock);
    struct upscaler_live_status copy = published;
    pthread_mutex_unlock(&live_lock);
    return copy;
}

void upscaler_cfg_path(const char *slug, char *out, size_t out_sz) {
    snprintf(out, out_sz, "%s/%s.txt", OPENQSSR_DATA_DIR, slug);
}

void upscaler_cfg_defaults(struct upscaler_game_cfg *c) {
    c->enabled = 0;
    strcpy(c->backend, "Auto");
    c->sharpness = 0;
    c->screen_pct = 0;
    c->force_velocity = 1;
}

static int upscaler_cfg_write(const char *slug, const struct upscaler_game_cfg *cfg, int bump_gen) {
    char path[128];
    upscaler_cfg_path(slug, path, sizeof path);
    char tmp[sizeof path + 4];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    int written = fprintf(f,
        "# %s OpenQSSR config (hot-reloaded live)\n"
        "QSSR=%s\n"
        "Backend=%s\n"
        "Sharpness=%d\n"
        "ScreenPercentage=%d\n"
        "ForceVelocity=%d\n",
        slug,
        cfg->enabled ? "On" : "Off",
        cfg->backend[0] ? cfg->backend : "Auto",
        cfg->sharpness,
        cfg->screen_pct,
        cfg->force_velocity ? 1 : 0);
    if (fclose(f) || written < 0 || rename(tmp, path)) {
        unlink(tmp);
        return 0;
    }
    if (bump_gen) __atomic_add_fetch(&generation, 1u, __ATOMIC_RELEASE);
    return 1;
}

int upscaler_cfg_save(const char *slug, const struct upscaler_game_cfg *cfg) {
    return upscaler_cfg_write(slug, cfg, 1);
}

int upscaler_cfg_ensure(const char *slug) {
    char path[128];
    upscaler_cfg_path(slug, path, sizeof path);
    if (access(path, F_OK) == 0) return 0;
    struct upscaler_game_cfg def;
    upscaler_cfg_defaults(&def);
    return upscaler_cfg_write(slug, &def, 0);
}

int upscaler_cfg_number(const char *s, int *value) {
    if (!*s) return 0;
    int n = 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return 0;
        n = n * 10 + (*s - '0');
        if (n > 100) return 0;
    }
    *value = n;
    return 1;
}

static char *trim(char *s) {
    s += strspn(s, " \t");
    size_t n = strlen(s);
    while (n && strchr(" \t\r\n", s[n - 1])) s[--n] = 0;
    return s;
}

int upscaler_cfg_load(const char *slug, struct upscaler_game_cfg *out) {
    upscaler_cfg_defaults(out);
    char path[128];
    upscaler_cfg_path(slug, path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return 0;

    struct upscaler_game_cfg cfg = *out;
    int seen = 0, valid = 1;
    char line[160];
    while (valid && fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n') && !feof(f)) { valid = 0; break; }
        line[strcspn(line, "#")] = 0;
        char *key = trim(line);
        if (!*key) continue;
        char *eq = strchr(key, '=');
        if (!eq) { valid = 0; break; }
        *eq++ = 0;
        trim(key);
        char *v = trim(eq);
        if (!strcasecmp(key, "QSSR") || !strcasecmp(key, "Enabled")) {
            if (seen++) { valid = 0; break; }
            if (!strcasecmp(v, "On") || !strcasecmp(v, "true") || !strcmp(v, "1"))
                cfg.enabled = 1;
            else if (strcasecmp(v, "Off") && strcasecmp(v, "false") && strcmp(v, "0"))
                valid = 0;
        } else if (!strcmp(key, "Backend")) {
            if (!strcmp(v, "Auto") || !strcmp(v, "QSSR") || !strcmp(v, "PSSR"))
                strcpy(cfg.backend, v);
            else valid = 0;
        } else if (!strcmp(key, "Sharpness")) {
            valid = upscaler_cfg_number(v, &cfg.sharpness);
        } else if (!strcmp(key, "ScreenPercentage")) {
            valid = upscaler_cfg_number(v, &cfg.screen_pct) &&
                    (!cfg.screen_pct || cfg.screen_pct >= 50);
        } else if (!strcmp(key, "ForceVelocity")) {
            valid = upscaler_cfg_number(v, &cfg.force_velocity) && cfg.force_velocity <= 1;
        }
    }
    if (ferror(f)) valid = 0;
    if (fclose(f) || !valid || !seen) return 0;
    *out = cfg;
    return 1;
}

time_t upscaler_cfg_mtime(const char *slug) {
    char path[128];
    upscaler_cfg_path(slug, path, sizeof path);
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return st.st_mtime;
}

void upscaler_live_clear(void) {
    memset(&g_live, 0, sizeof g_live);
    upscaler_live_publish();
}

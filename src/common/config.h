/* Per-game persistent config + live telemetry shared between title cores and Web UI. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

struct upscaler_game_cfg {
    int  enabled;        /* 0 = Off, 1 = On */
    char backend[16];    /* "Auto", "QSSR", "PSSR" */
    int  sharpness;      /* 0..100 */
    int  screen_pct;     /* 0 = game default, or 50..100 */
    int  force_velocity; /* 0/1 (UE4 r.BasePassForceOutputsVelocity) */
};

struct upscaler_live_status {
    char slug[32];
    char name[64];
    char title_id[16];
    char version[24];
    char phase[24];
    int  active;
    int  error;
    uint32_t view_w, view_h;
    uint32_t out_w, out_h;
    uint32_t frames;
    uint32_t skipped;
    uint32_t command_bytes;
};

/* Only the game thread edits g_live. Readers use the published copy. */
extern struct upscaler_live_status g_live;
void upscaler_live_publish(void);
struct upscaler_live_status upscaler_live_snapshot(void);
uint32_t upscaler_cfg_generation(void);
int upscaler_cfg_number(const char *s, int *value);
int upscaler_is_ps5_pro(void);
void upscaler_set_ps5_pro(int is_pro);

void   upscaler_cfg_path(const char *slug, char *out, size_t out_sz);
void   upscaler_cfg_defaults(struct upscaler_game_cfg *c);
int    upscaler_cfg_ensure(const char *slug);
int    upscaler_cfg_load(const char *slug, struct upscaler_game_cfg *out);
int    upscaler_cfg_save(const char *slug, const struct upscaler_game_cfg *cfg);
time_t upscaler_cfg_mtime(const char *slug);
void   upscaler_live_clear(void);

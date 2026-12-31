/* Drive a UE4 title's real TAA hook and queued command on the host, then check
 * which texture reaches each PSML slot. Built once per title by tests/stray.py.
 * The slots are read as raw offsets, so a reordered struct cannot hide a swap. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef TEST_STELLAR_BLADE
#include "titles/stellar_blade/qssr_device.c"
#define TITLE "Stellar Blade"
#define S sb
#define PHASE_READY SB_PHASE_READY
#define COMMAND sb_rhi_cmd
#define NATIVE sb_orig_taa_resume
enum { COLOR = 0x1a8, DEPTH = 0x208, VELOCITY = 0x218, OUTPUT = 0x268, OUT_W = 2561, OUT_H = 1441 };
struct sb_qs_state sb;
uint32_t *sb_cvar_screen_pct;
int32_t *sb_cvar_force_vel, *sb_cvar_taau;
int sb_usleep(unsigned us) { (void)us; abort(); }
int sb_alloc_main_dm(size_t n, size_t a, int t, int64_t *p) { (void)n; (void)a; (void)t; (void)p; abort(); }
int sb_munmap(void *p, size_t n) { (void)p; (void)n; abort(); }
int sb_free_dm(int64_t p, size_t n) { (void)p; (void)n; abort(); }
#else
#include "titles/stray/qssr_device.c"
#define TITLE "Stray"
#define S st
#define PHASE_READY STRAY_PHASE_READY
#define COMMAND stray_rhi_cmd
#define NATIVE st_orig_taa_resume
enum { COLOR = 0x1b0, DEPTH = 0x210, VELOCITY = 0x220, OUTPUT = 0x268, OUT_W = 3840, OUT_H = 2160 };
struct stray_qs_state st;
uint32_t *st_cvar_screen_pct;
int32_t *st_cvar_force_vel, *st_cvar_taau;
int st_load_module(const char *p, size_t n, const void *a, uint32_t f, const void *o, int *r) {
    (void)p; (void)n; (void)a; (void)f; (void)o; (void)r; abort();
}
int st_usleep(unsigned us) { (void)us; abort(); }
int st_alloc_main_dm(size_t n, size_t a, int t, int64_t *p) { (void)n; (void)a; (void)t; (void)p; abort(); }
int st_map_dm2(void **v, size_t n, int t, int p, int f, int64_t o, size_t m) {
    (void)v; (void)n; (void)t; (void)p; (void)f; (void)o; (void)m; abort();
}
int st_munmap(void *p, size_t n) { (void)p; (void)n; abort(); }
int st_free_dm(int64_t p, size_t n) { (void)p; (void)n; abort(); }
void st_agc_post_dispatch(void *ctx) { (void)ctx; }
#endif
/* Falling back to native TAA would mean the hook never reached PSML. */
void NATIVE(void) { abort(); }

enum { IN_W = 1280, IN_H = 720, R32_FLOAT = 22 };
/* Descriptors logged on a console (see ue4_texture.c), in out/colour/depth/velocity
 * order. Depth is single-channel float, velocity is the engine's RGBA16 UNORM target. */
#ifdef TEST_STELLAR_BLADE
#define SIZE 0x0168c280
#else
#define SIZE 0x021bc3bf
#endif
#define TEX(base, fmt, flags, meta) {base, fmt, SIZE, 0x91b00fac, 0, 0x00400000, flags, meta}
static const uint32_t logged[4][8] = {
    TEX(0x20756e00, 0xc4700000, 0x006b0000, 0x0020796e),
    TEX(0x20614a00, 0xc4700000, 0x006b0000, 0x0020654a),
    TEX(0x201ef300, 0xc1600000, 0, 0),
    TEX(0x201af300, 0xc4100000, 0x006b0000, 0x00204126)
};

/* FRHITexture stand-in: inputs come from the virtual at +0x50, output from +0x48. */
struct texture { void *(**vtable)(void *); uint8_t pad[0x40]; uint32_t view[8]; };
_Static_assert(offsetof(struct texture, view) == 0x48, "RHI output view");
static void *texture_base(void *t) { return (uint8_t *)t + 0x40; }
static void *(*texture_vtable[11])(void *) = {[0x50 / 8] = texture_base};
struct rdg { uint8_t pad[0x10]; struct texture *rhi; };

static int calls, context;
static uint32_t commands[64];

static void check(const void *params) {
    const uint32_t *slot[6];
    memcpy(slot, params, sizeof slot);
    assert(slot[0] && slot[1] && slot[2] && slot[3] && !slot[4] && !slot[5]);
    assert(slot[0][0] == logged[0][0] && slot[0][6] == (logged[0][6] | UE4_DCC_WRITE)); /* +0x00 output */
    assert(!memcmp(slot[1], logged[1], 32));                                            /* +0x08 colour */
    assert(!memcmp(slot[2], logged[3], 32) && ue4_format(slot[2]) == UE4_RGBA16_UNORM); /* +0x10 motion */
    assert(!memcmp(slot[3], logged[2], 32) && ue4_format(slot[3]) == R32_FLOAT);        /* +0x18 depth */
    ++calls;
}
static int dispatch_qssr(void *ctx, void *dcb, const void *params) {
    assert(ctx == &context);
    check(params);
    *(uint32_t **)((uint8_t *)dcb + 0x10) += 4;
    return 0;
}
static int command_size(void *ctx, uint32_t *dwords) {
    assert(ctx == &context);
    *dwords = 4;
    return 0;
}
static int dispatch_pssr(void *ctx, struct pssr_cmd_buf *buf, const void *params) {
    assert(ctx == &context && buf->cmd == commands && buf->dwords == 4);
    check(params);
    return 0;
}

static void put_float(uint8_t *at, float v) { memcpy(at, &v, sizeof v); }
static void put_ptr(uint8_t *at, void *v) { memcpy(at, &v, sizeof v); }

static void frame(int pssr) {
    static const int offset[4] = {OUTPUT, COLOR, DEPTH, VELOCITY};
    static struct texture texture[4];
    static struct rdg rdg[4];
    _Alignas(16) static uint8_t params[0x300], pass[0x100], list[0x40], agc[0x600], stack[0x400];
    memset(params, 0, sizeof params);
    memset(list, 0, sizeof list);
    memset(agc, 0, sizeof agc);
    for (int i = 0; i < 4; i++) {
        texture[i].vtable = texture_vtable;
        memcpy(texture[i].view, logged[i], 32);
        rdg[i].rhi = &texture[i];
        put_ptr(params + offset[i], &rdg[i]);
    }
    put_float(params + 0x240, IN_W);
    put_float(params + 0x244, IN_H);
    put_float(params + 0x140, OUT_W);
    put_float(params + 0x144, OUT_H);
    put_ptr(pass + 0xf0, params);

    void *head = NULL;
    put_ptr(list + 0x08, &head);
    put_ptr(list + 0x28, agc);
    put_ptr(list + 0x30, stack);
    put_ptr(list + 0x38, stack + sizeof stack);
    put_ptr(agc + 0x230, commands);
    put_ptr(agc + 0x240, commands);
    put_ptr(agc + 0x248, commands + 64);

    memset(&S, 0, sizeof S);
    S.report.requested = S.report.enabled = 1;
    S.report.phase = PHASE_READY;
    S.report.context_w = OUT_W;
    S.report.context_h = OUT_H;
    S.context = &context;
    S.use_pssr = (uint32_t)pssr;
    S.api.dispatch = pssr ? NULL : dispatch_qssr;
    S.api.command_size = command_size;
    S.api.dispatch_cmd = dispatch_pssr;

    int before = calls;
    qs_taa_execute(pass, list);
    assert(head && calls == before);
    struct COMMAND *cmd = head;
    ((void (*)(struct COMMAND *, void *))cmd->vtable[0])(cmd, list);
    assert(calls == before + 1 && S.report.frames == 1 && !S.report.skipped && !S.report.error);
}

int main(void) {
    frame(0);
    frame(1);
    puts(TITLE " PSML texture slot checks passed");
}

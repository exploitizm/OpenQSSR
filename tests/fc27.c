#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "titles/fc27/fc27_qssr.h"

static int calls, result, context, commands;
static struct psml_dispatch_params submitted;

static int submit(void *ctx, void *cmd, const void *params) {
    assert(ctx == &context && cmd == &commands);
    ++calls;
    submitted = *(const struct psml_dispatch_params *)params;
    return result;
}

static void adapter(void) {
    uint32_t color[8] = {1, 3u << 30, 479u | (1079u << 14)};
    uint32_t depth[8] = {2, color[1], color[2]};
    uint32_t velocity[8] = {3, color[1], color[2]};
    uint32_t output[8] = {4, 3u << 30, 959u | (2159u << 14)};
    struct fc27_renderer r = {.context=&context, .dispatch=submit};
    struct psml_dispatch_params input = {
        .m_color=color, .m_depth=depth, .m_motionVectors=velocity, .m_outputColor=output,
        .m_renderRect_w=1920, .m_renderRect_h=1080, .m_exposure=color,
        .m_optionFlags=9, .m_sharpness=0x3f800000u, .m_jitter_y=0xbe800000u
    };
    struct psml_dispatch_params original = input;
    assert(!fc27_dispatch(&r, &commands, &input, 0));
    assert(!memcmp(&input, &original, sizeof input));
    assert(submitted.m_reset && submitted.m_optionFlags == 3 && !submitted.m_exposure);
    assert(!submitted.m_sharpness && submitted.m_jitter_y == input.m_jitter_y);
    assert(!fc27_dispatch(&r, &commands, &input, 0x3f000000u));
    assert(!submitted.m_reset && submitted.m_optionFlags == 11 && submitted.m_sharpness == 0x3f000000u);
    input.m_renderRect_x = UINT32_MAX;
    assert(fc27_dispatch(&r, &commands, &input, 0));
    input.m_renderRect_x = 0;
    velocity[0] = 0;
    assert(fc27_dispatch(&r, &commands, &input, 0));
    velocity[0] = 3;
    assert(fc27_dispatch(&r, &commands, &input, 0x7fc00000u));
    assert(fc27_dispatch(&r, NULL, &input, 0));
    assert(calls == 2 && !r.history_valid);
    result = -6;
    assert(fc27_dispatch(&r, &commands, &input, 0) == -6 && submitted.m_reset);
    result = 0;
    assert(!fc27_dispatch(&r, &commands, &input, 0) && submitted.m_reset);
    input.m_reset = 1;
    assert(!fc27_dispatch(&r, &commands, &input, 0) && submitted.m_reset);
}

/* The device code against a mock game, loader and 2b library. */
struct fc27_state *fc_state_slot;
static union { struct fc27_state s; uint8_t b[FC27_STATE_BYTES]; } page;
static int map_result, load_result = 7, init_result, size_result, create_result;
static int loads, inits, creates, releases;
static struct qs_params seen_params;
static int handles[FC27_CONTEXTS + 1];

void fc_select_mode(uint8_t *settings);
int fc_available(void);
int fc_load_psml(void);
int fc_shared_size(struct qs_requirement *req, const void *v1);
int fc_shared_create(void **out, const void *v1);
int fc_shared_release(void *handle);
int fc_context_size(struct qs_requirement *req, const struct fc27_v1_context *v1);
int fc_context_create(void **out, const struct fc27_v1_context *v1);
int fc_context_release(void *context);
int fc_dispatch(void *context, void *commands, const struct fc27_v1_dispatch *v1);

int fc_map_flexible(void **address, size_t bytes, int protection, int flags) {
    assert(bytes == FC27_STATE_BYTES && protection == 3 && !flags);
    if (map_result) return map_result;
    memset(&page, 0, sizeof page);
    *address = &page;
    return 0;
}
int fc_load_module(const char *path, size_t args, const void *argp, uint32_t flags, const void *opt, int *res) {
    assert(!strcmp(path, "/data/x.prx") && !args && !argp && !flags && !opt);
    ++loads;
    *res = 0;
    return load_result;
}
static int api_init(void) { ++inits; return init_result; }
static int api_size(struct qs_requirement *req, const struct qs_params *p) {
    seen_params = *p;
    *req = (struct qs_requirement){0x200000, 0x200000, 1};
    return size_result;
}
static int api_create(void **out, const struct qs_params *p) {
    seen_params = *p;
    *out = &handles[creates % (FC27_CONTEXTS + 1)];
    ++creates;
    return create_result;
}
static int api_release(void *ctx) { assert(ctx); ++releases; return 0; }
static int api_dispatch(void *ctx, void *cmd, const void *params) {
    assert(ctx && cmd);
    ++calls;
    ((uintptr_t *)cmd)[2] += 0x400;
    submitted = *(const struct psml_dispatch_params *)params;
    return result;
}

static _Alignas(8) uint8_t settings[0x200];
static uint32_t *const mode = (uint32_t *)(settings + FC27_SET_MODE);
static uint32_t *const aa = (uint32_t *)(settings + FC27_SET_AA);
static uint32_t *const revision = (uint32_t *)(settings + FC27_SET_REVISION);
static uint32_t select_mode(uint32_t m) {
    *mode = m;
    fc_select_mode(settings);
    return *mode;
}

/* Up to a linked and initialized 2b, as the host would drive it. */
static void start(void) {
    fc_state_slot = NULL;
    loads = inits = creates = releases = calls = 0;
    result = init_result = size_result = create_result = 0;
    load_result = 7;
    *aa = 2;
    *revision = 0;
    assert(select_mode(0x801) == 0x801 && fc_state_slot == &page.s);
    assert(page.s.magic == FC27_MAGIC && page.s.bytes == sizeof page.s);
    assert(page.s.report.phase == FC27_PHASE_WAIT_HOST && page.s.report.mode == 0x801 && !loads);
    assert(!fc_available() && fc_load_psml());
    strcpy(page.s.host.module, "/data/x.prx");
    page.s.host.ready = 1;
    assert(select_mode(0x801) == 0x801 && loads == 1);
}
static void link_api(void) {
    assert(page.s.report.phase == FC27_PHASE_LINKING && page.s.report.module == 7);
    assert(select_mode(0x801) == 0x801 && loads == 1 && !*revision);
    page.s.host.api = (struct qs_api){.initialize = api_init, .context_size = api_size,
        .context_create = api_create, .context_release = api_release, .dispatch = api_dispatch};
    page.s.host.linked = 1;
}

static void runtime(void) {
    /* Without memory the game goes on as it was. */
    fc_state_slot = NULL;
    map_result = -1;
    *aa = 2;
    assert(select_mode(0x801) == 0x801 && !fc_state_slot);
    map_result = 0;

    /* Views without FSR 3 never start 2b. */
    *aa = 1;
    assert(select_mode(0x801) == 0x801 && !page.s.report.phase && page.s.report.aa == 1);
    *aa = 2;
    assert(select_mode(0x001) == 0x001 && !page.s.report.phase && page.s.report.mode == 1);

    /* A refused load, link or initialize leaves FSR 3 on, for good. */
    for (int k = 0; k < 3; k++) {
        start();
        if (k == 0) {
            page.s.report.phase = FC27_PHASE_WAIT_HOST;
            load_result = -9;
        } else {
            link_api();
            if (k == 1) page.s.host.linked = 2;
            else init_result = -9;
        }
        for (int i = 0; i < 3; i++) assert(select_mode(0x801) == 0x801);
        assert(page.s.report.phase == FC27_PHASE_UNAVAILABLE && inits == (k == 2) && !fc_available());
        assert(page.s.report.error == (k == 1 ? FC27_ERR_LINK : -9));
    }

    start();
    link_api();
    static const uint32_t modes[][2] = {
        {0x800, 0x700}, {0x801, 0x701}, {0x802, 0x702}, {0x803, 0x703},
        {0x804, 0x703}, {0x806, 0x706}, /* 1.3x does not exist in PSSR */
        {0x001, 0x001}, {0x303, 0x303}, {0x901, 0x901}, {0x701, 0x701},
    };
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; i++) assert(select_mode(modes[i][0]) == modes[i][1]);
    assert(inits == 1 && *revision == 6 && fc_available() && !fc_load_psml());

    /* Shared memory: one small block, and the state pointer survives the game's use of the slot. */
    struct qs_requirement req = {0};
    assert(!fc_shared_size(&req, NULL) && req.bytes == 0x10000 && req.alignment == 0x10000 && req.count == 1);
    assert(!fc_shared_create((void **)&fc_state_slot, NULL) && fc_state_slot == &page.s);

    struct qs_region region = {0x1000000, 0x200000};
    struct fc27_v1_context v1c = {.width = 3840, .height = 2160};
    void *ctx = NULL;
    assert(!fc_context_size(&req, &v1c) && req.bytes == 0x200000);
    v1c.regions = &region;
    v1c.count = 1;
    assert(!fc_context_create(&ctx, &v1c) && ctx == &handles[0]);
    assert(seen_params.regions == &region && seen_params.count == 1 && !seen_params.shared && !seen_params.label);
    assert(seen_params.width == 3840 && seen_params.height == 2160 && !seen_params.flags);

    uint32_t color[8] = {1, 3u << 30, 479u | (1079u << 14)};
    uint32_t depth[8] = {2, color[1], color[2]}, motion[8] = {3, color[1], color[2]};
    uint32_t output[8] = {4, 3u << 30, 959u | (2159u << 14)};
    struct fc27_v1_dispatch v = {
        .output = output, .color = color, .motion = motion, .depth = depth, .exposure = color,
        .pre_exposure = 0x40000000u, .near_z = 0x3dcccccdu, .far_z = 0x7f800000u,
        .render_w = 1920, .render_h = 1080, .jitter_x = 0xbe800000u, .jitter_y = 0x3e000000u,
        .mv_scale_x = 0xc4700000u, .mv_scale_y = 0x44070000u, .flags = FC27_V1_REVERSED_DEPTH,
    };
    uintptr_t dcb[8] = {0x1000, 0, 0x2000};
    page.s.host.sharpness = 0x3f000000u;
    assert(!fc_dispatch(ctx, dcb, &v));
    /* The library reads motion before depth. */
    assert(((const uint32_t *const *)&submitted)[2] == motion && ((const uint32_t *const *)&submitted)[3] == depth);
    assert(submitted.m_outputColor == output && submitted.m_color == color && !submitted.m_exposure);
    assert(submitted.m_renderRect_w == 1920 && submitted.m_renderRect_h == 1080 && !submitted.m_renderRect_x);
    assert(submitted.m_jitter_x == v.jitter_x && submitted.m_jitter_y == v.jitter_y);
    assert(submitted.m_mvScale_x == v.mv_scale_x && submitted.m_mvScale_y == v.mv_scale_y);
    assert(submitted.m_preExposure == 0x40000000u && submitted.m_optionFlags == (1 | 2 | 8) && submitted.m_reset);
    assert(submitted.m_nearZ == 0x3dcccccdu && submitted.m_farZ == 0x47c35000u); /* 2b takes no infinite plane */
    assert(page.s.report.phase == FC27_PHASE_DRAWING && page.s.report.frames == 1);
    assert(page.s.report.command_bytes == 0x400 && page.s.report.view_w == 1920 && page.s.report.out_w == 3840);

    v.near_z = 0x461c4000u; /* swapped planes, no exposure, no depth flag */
    v.far_z = 0x3dcccccdu;
    v.pre_exposure = 0;
    v.flags = 0;
    assert(!fc_dispatch(ctx, dcb, &v) && !submitted.m_reset);
    assert(submitted.m_nearZ == 0x3dcccccdu && submitted.m_farZ == 0x461c4000u);
    assert(submitted.m_preExposure == 0x3f800000u && submitted.m_optionFlags == (2 | 8));

    /* A context that is not ours, then short gaps: no fallback, only a history reset. */
    assert(fc_dispatch(&v, dcb, &v) == -1 && !page.s.report.skipped);
    v.motion = NULL;
    for (int i = 0; i < 7; i++) assert(fc_dispatch(ctx, dcb, &v) == -1);
    v.motion = motion;
    assert(!fc_dispatch(ctx, dcb, &v) && submitted.m_reset && !page.s.failed && page.s.report.skipped == 7);

    /* 2b that keeps failing: back to FSR 3, with upscaling still allowed, and never tried again. */
    result = -77;
    for (int i = 0; i < 8; i++) assert(fc_dispatch(ctx, dcb, &v) == -77);
    result = 0;
    assert(page.s.failed && page.s.report.phase == FC27_PHASE_DISPATCH_ERR && page.s.report.error == -77);
    int before = calls;
    assert(fc_dispatch(ctx, dcb, &v) == -1 && calls == before);
    assert(fc_available() && fc_load_psml() && fc_context_size(&req, &v1c) == -1);
    assert(select_mode(0x701) == 0x801 && select_mode(0x706) == 0x806 && select_mode(0x801) == 0x801);
    assert(!fc_context_release(ctx) && releases == 1 && !fc_context_release(ctx) && releases == 1);
    assert(!fc_context_release(NULL) && !fc_shared_release(&page.s));

    /* Direct memory that never comes: the game asks for the size again every frame. */
    start();
    link_api();
    assert(select_mode(0x801) == 0x701);
    for (int i = 0; i < FC27_CONTEXTS; i++) assert(!fc_context_size(&req, &v1c));
    assert(fc_context_size(&req, &v1c) == FC27_ERR_MEMORY && select_mode(0x701) == 0x801);

    /* More views than contexts, and a size that 2b does not take. */
    start();
    link_api();
    assert(select_mode(0x801) == 0x701);
    for (int i = 0; i < FC27_CONTEXTS; i++) assert(!fc_context_create(&ctx, &v1c));
    assert(fc_context_create(&ctx, &v1c) == FC27_ERR_CONTEXTS && page.s.failed);
    start();
    link_api();
    assert(select_mode(0x801) == 0x701);
    v1c.width = 7680;
    assert(fc_context_size(&req, &v1c) == FC27_ERR_SIZE && page.s.failed);
}

#ifdef __x86_64__
/* rax and the flags of the replaced comparison have to come out of the hook. */
static int hook(uint32_t aa_value) {
    int equal;
    void *kept;
    *aa = aa_value;
    __asm__ volatile("call fc_mode_hook\n\tsete %b0\n\tmovzbl %b0, %0"
                     : "=&r"(equal), "=a"(kept) : "a"(settings)
                     : "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "cc", "memory",
                       "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8",
                       "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
    assert(kept == settings);
    return equal;
}
#endif

int main(void) {
    adapter();
    runtime();
#ifdef __x86_64__
    assert(hook(2) && !hook(1) && !hook(3));
#endif
    puts("FC 27 synthetic QSSR frame checks passed");
}

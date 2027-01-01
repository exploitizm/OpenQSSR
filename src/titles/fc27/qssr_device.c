/* Freestanding PS5 device adapter for EA SPORTS FC 27 (PPSA34015 01.000.004).
 *
 * FC 27 drives PSSR through the first-generation scePsmlMfsr*1100 API. QSSR (PSML 2b) has other
 * structures, so shared, context and dispatch parameters are translated here. On a base PS5 the game
 * selects FSR 3; the mode hook changes that to the PSSR mode of the same quality once 2b is
 * initialized, and changes it back for good if 2b ever fails.
 *
 * .text is execute-only, so this file must not produce .rodata. The game's RELRO segment is not
 * written either: state lives in a page of our own, published through the PSSR shared handle. */
#include "fc27_qssr.h"

#define FC_EXT extern __attribute__((visibility("hidden")))
FC_EXT struct fc27_state *fc_state_slot; /* the game's PSSR shared handle, used by its PSSR code only */
FC_EXT int fc_map_flexible(void **address, size_t bytes, int protection, int flags);
FC_EXT int fc_load_module(const char *path, size_t args, const void *argp,
                          uint32_t flags, const void *opt, int *res);

/* Positive, finite and not zero. */
static int positive(uint32_t bits) { return bits - 1u < 0x7f7fffffu; }

static int fits(const uint32_t *tex, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!tex || (!tex[0] && !(tex[1] & 0xffu))) return 0;
    uint32_t width = ((tex[1] >> 30) | ((tex[2] & 4095u) << 2)) + 1u;
    uint32_t height = ((tex[2] >> 14) & 16383u) + 1u;
    return x < width && y < height && w <= width - x && h <= height - y;
}

int fc27_dispatch(struct fc27_renderer *r, void *commands,
                  const struct psml_dispatch_params *input, uint32_t sharpness_bits) {
    if (!r) return -1;
    int reset = !r->history_valid;
    r->history_valid = 0;
    if (!r->dispatch || !r->context || !commands || !input || sharpness_bits > 0x3f800000u)
        return -1;
    uint32_t x = input->m_renderRect_x, y = input->m_renderRect_y;
    uint32_t w = input->m_renderRect_w, h = input->m_renderRect_h;
    if (!w || !h || !fits(input->m_color, x, y, w, h) ||
        !fits(input->m_depth, x, y, w, h) || !fits(input->m_motionVectors, x, y, w, h) ||
        !fits(input->m_outputColor, 0, 0, w, h))
        return -1;

    struct psml_dispatch_params frame = *input;
    frame.m_reset = reset || input->m_reset;
    frame.m_exposure = NULL;
    frame.m_sharpness = sharpness_bits;
    enum { AUTO_EXPOSURE = 2u, SHARPEN = 8u };
    frame.m_optionFlags = (frame.m_optionFlags & ~SHARPEN) | AUTO_EXPOSURE;
    if (sharpness_bits) frame.m_optionFlags |= SHARPEN;
    int rc = r->dispatch(r->context, commands, &frame);
    r->history_valid = rc == 0;
    return rc;
}

static int fail(struct fc27_state *s, uint32_t phase, int error) {
    if (!__atomic_exchange_n(&s->failed, 1u, __ATOMIC_ACQ_REL)) {
        s->report.error = error;
        __atomic_store_n(&s->report.phase, phase, __ATOMIC_RELEASE);
    }
    return error ? error : -1;
}

static struct fc27_state *state(void) {
    struct fc27_state *s = __atomic_load_n(&fc_state_slot, __ATOMIC_ACQUIRE);
    if (s) return s;
    void *page = NULL;
    if (fc_map_flexible(&page, FC27_STATE_BYTES, 3, 0) || !page) return NULL;
    s = page;
    s->bytes = sizeof *s;
    s->report.phase = FC27_PHASE_IDLE;
    s->magic = FC27_MAGIC;
    __atomic_store_n(&fc_state_slot, s, __ATOMIC_RELEASE);
    return s;
}

/* One step per frame, so the game never waits for the host. */
static int prepare(struct fc27_state *s) {
    if (s->failed) return 0;
    if (s->ready) return 1;
    if (s->report.phase <= FC27_PHASE_WAIT_HOST) {
        s->report.phase = FC27_PHASE_WAIT_HOST;
        if (!__atomic_load_n(&s->host.ready, __ATOMIC_ACQUIRE)) return 0;
        s->report.phase = FC27_PHASE_LOADING;
        int res = 0;
        int module = fc_load_module(s->host.module, 0, NULL, 0, NULL, &res);
        if (module <= 0 || res < 0) {
            fail(s, FC27_PHASE_UNAVAILABLE, module <= 0 ? module : res);
            return 0;
        }
        s->report.module = module;
        __atomic_store_n(&s->report.phase, FC27_PHASE_LINKING, __ATOMIC_RELEASE);
        return 0;
    }
    uint32_t linked = __atomic_load_n(&s->host.linked, __ATOMIC_ACQUIRE);
    if (!linked) return 0;
    int rc = linked == 1u ? s->host.api.initialize() : FC27_ERR_LINK;
    if (rc) {
        fail(s, FC27_PHASE_UNAVAILABLE, rc);
        return 0;
    }
    __atomic_store_n(&s->report.phase, FC27_PHASE_READY, __ATOMIC_RELEASE);
    __atomic_store_n(&s->ready, 1u, __ATOMIC_RELEASE);
    return 1;
}

static void set_mode(uint8_t *settings, uint32_t mode) {
    __atomic_store_n((uint32_t *)(settings + FC27_SET_MODE), mode, __ATOMIC_RELEASE);
    __atomic_add_fetch((uint32_t *)(settings + FC27_SET_REVISION), 1u, __ATOMIC_ACQ_REL);
}

/* Called for every view, right before the game reads its mode and prepares its PSSR object. */
__attribute__((used))
void fc_select_mode(uint8_t *settings) {
    struct fc27_state *s = state();
    if (!s) return;
    uint32_t aa = *(uint32_t *)(settings + FC27_SET_AA);
    uint32_t mode = *(uint32_t *)(settings + FC27_SET_MODE);
    if ((mode & ~15u) != FC27_MODE_PSSR) {
        s->report.aa = aa;
        s->report.mode = mode;
    }
    if (aa != 2u) return;
    /* PSSR has no 1.3x mode: its ratio for that index is 0, and the game divides by it. */
    uint32_t quality = mode & 15u;
    if (quality > 3u && quality != 6u) quality = 3u;
    if ((mode & ~15u) == FC27_MODE_FSR3 && prepare(s))
        set_mode(settings, FC27_MODE_PSSR | quality);
    else if ((mode & ~15u) == FC27_MODE_PSSR && s->failed)
        set_mode(settings, FC27_MODE_FSR3 | quality);
}

/* Replaces `cmp dword [rax + 0x1c0], 2`: rax and the comparison's flags are what the game goes on with. */
__asm__(".section .entry,\"ax\",@progbits\n"
        ".globl fc_mode_hook\n.hidden fc_mode_hook\n"
        "fc_mode_hook:\n"
        "  pushq %rax\n"
        "  movq %rax, %rdi\n"
        "  callq fc_select_mode\n"
        "  popq %rax\n"
        "  cmpl $2, 0x1c0(%rax)\n"
        "  retq\n"
        ".text\n");

static struct fc27_state *usable(void) {
    struct fc27_state *s = fc_state_slot;
    return s && s->ready && !s->failed ? s : NULL;
}

/* Replaces both sceKernelIsProsperoPro calls. Stays 1 after a failure, so that the settings check does
 * not turn temporal upsampling off before the mode hook has restored FSR 3. */
int fc_available(void) {
    struct fc27_state *s = fc_state_slot;
    return s && s->ready;
}

/* Replaces sceSysmoduleLoadModule(0x137) and the initialize stub; prepare() has done both. */
int fc_load_psml(void) { return usable() ? 0 : -1; }

/* 2b needs no shared memory. The game wants a block all the same: give it the smallest one. */
int fc_shared_size(struct qs_requirement *req, const void *v1) {
    (void)v1;
    if (!usable()) return -1;
    req->bytes = req->alignment = 0x10000u;
    req->count = 1;
    return 0;
}
int fc_shared_create(void **out, const void *v1) {
    (void)v1;
    struct fc27_state *s = usable();
    if (!s) return -1;
    *out = s; /* out is fc_state_slot: keep its value */
    return 0;
}
int fc_shared_release(void *handle) {
    (void)handle;
    return 0;
}

static int context_params(const struct fc27_v1_context *v1, struct qs_params *p) {
    *p = (struct qs_params){0};
    if (!v1->width || !v1->height || v1->width > 3840u || v1->height > 2160u) return FC27_ERR_SIZE;
    p->regions = v1->regions;
    p->count = v1->count;
    p->width = v1->width;
    p->height = v1->height;
    return 0;
}

int fc_context_size(struct qs_requirement *req, const struct fc27_v1_context *v1) {
    struct fc27_state *s = usable();
    if (!s) return -1;
    /* The game allocates between this call and the create, and retries every frame if it cannot. */
    if (__atomic_add_fetch(&s->pending, 1u, __ATOMIC_ACQ_REL) > FC27_CONTEXTS)
        return fail(s, FC27_PHASE_DISPATCH_ERR, FC27_ERR_MEMORY);
    struct qs_params p;
    int rc = context_params(v1, &p);
    p.regions = NULL;
    p.count = 0;
    if (!rc) rc = s->host.api.context_size(req, &p);
    return rc ? fail(s, FC27_PHASE_DISPATCH_ERR, rc) : 0;
}

int fc_context_create(void **out, const struct fc27_v1_context *v1) {
    struct fc27_state *s = usable();
    if (!s) return -1;
    s->pending = 0;
    struct fc27_renderer *r = NULL;
    for (unsigned i = 0; i < FC27_CONTEXTS; i++)
        if (!s->renderers[i].context) { r = &s->renderers[i]; break; }
    if (!r) return fail(s, FC27_PHASE_DISPATCH_ERR, FC27_ERR_CONTEXTS);
    struct qs_params p;
    int rc = context_params(v1, &p);
    if (!rc) rc = s->host.api.context_create(out, &p);
    if (rc) return fail(s, FC27_PHASE_DISPATCH_ERR, rc);
    r->dispatch = s->host.api.dispatch;
    r->history_valid = 0;
    __atomic_store_n(&r->context, *out, __ATOMIC_RELEASE);
    s->report.out_w = p.width;
    s->report.out_h = p.height;
    return 0;
}

int fc_context_release(void *context) {
    struct fc27_state *s = fc_state_slot;
    if (!s || !context) return 0;
    for (unsigned i = 0; i < FC27_CONTEXTS; i++)
        if (s->renderers[i].context == context) {
            int rc = s->host.api.context_release(context);
            __atomic_store_n(&s->renderers[i].context, NULL, __ATOMIC_RELEASE);
            return rc;
        }
    return 0;
}

/* Replaces the render module's two-call packet wrapper; same arguments. Jitter and motion vectors have
 * the same units and signs in both generations: render pixels, motion towards the previous frame. */
int fc_dispatch(void *context, void *commands, const struct fc27_v1_dispatch *v1) {
    struct fc27_state *s = usable();
    if (!s || !context || !commands || !v1) return -1;
    struct fc27_renderer *r = NULL;
    for (unsigned i = 0; i < FC27_CONTEXTS; i++)
        if (s->renderers[i].context == context) { r = &s->renderers[i]; break; }
    if (!r) return -1;

    struct psml_dispatch_params f = {0};
    f.m_outputColor = v1->output;
    f.m_color = v1->color;
    f.m_motionVectors = v1->motion;
    f.m_depth = v1->depth;
    f.m_preExposure = positive(v1->pre_exposure) ? v1->pre_exposure : 0x3f800000u;
    f.m_renderRect_x = v1->render_x;
    f.m_renderRect_y = v1->render_y;
    f.m_renderRect_w = v1->render_w;
    f.m_renderRect_h = v1->render_h;
    f.m_jitter_x = v1->jitter_x;
    f.m_jitter_y = v1->jitter_y;
    f.m_mvScale_x = v1->mv_scale_x;
    f.m_mvScale_y = v1->mv_scale_y;
    f.m_mvOffset_x = v1->mv_offset_x;
    f.m_mvOffset_y = v1->mv_offset_y;
    /* 2b takes finite planes, near first. Positive floats order like their bits. */
    uint32_t near_z = positive(v1->near_z) ? v1->near_z : 0x3dcccccdu; /* 0.1f */
    uint32_t far_z = positive(v1->far_z) ? v1->far_z : 0x47c35000u;    /* 100000.0f */
    f.m_nearZ = near_z < far_z ? near_z : far_z;
    f.m_farZ = near_z < far_z ? far_z : near_z;
    f.m_reset = v1->reset != 0;
    f.m_optionFlags = v1->flags & FC27_V1_REVERSED_DEPTH ? 1u : 0u; /* kDepthInverted */

    s->report.view_w = v1->render_w;
    s->report.view_h = v1->render_h;
    const uintptr_t *dcb = commands;
    uintptr_t begin = dcb[0], before = dcb[2];
    int rc = fc27_dispatch(r, commands, &f, __atomic_load_n(&s->host.sharpness, __ATOMIC_RELAXED));
    uintptr_t span = dcb[2] - (dcb[0] == begin ? before : dcb[0]);
    if (!rc) {
        s->report.command_bytes = span <= 0x100000u ? (uint32_t)span : 0u;
        s->misses = 0;
        ++s->report.frames;
        s->report.phase = FC27_PHASE_DRAWING;
        return 0;
    }
    ++s->report.skipped;
    if (++s->misses >= 8u)
        return fail(s, FC27_PHASE_DISPATCH_ERR, rc == -1 ? FC27_ERR_INPUT : rc);
    return rc;
}

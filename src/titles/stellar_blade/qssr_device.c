/* Freestanding PS5 device adapter for Stellar Blade (PPSA13197 01.014.001).
 * Hooks TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl (0x4612b70)
 * and enqueues a custom FRHICommand that runs PSML 2b (QSSR) on the RHI thread
 * directly into FAgcCommandContext's embedded Sce::Agc::DrawCommandBuffer (+0x230).
 *
 * Compiled with -mno-sse -mno-avx (pure integer bit ops, zero XMM clobber). */
#include "sb_qssr.h"
#include "backends/ue4_texture.h"

#define SB_EXT extern __attribute__((visibility("hidden")))
SB_EXT struct sb_qs_state sb;

/* Stellar Blade PLT & engine symbols resolved via linker --defsym in build_device.py. */
SB_EXT int sb_usleep(unsigned us);
SB_EXT int sb_alloc_main_dm(size_t len, size_t align, int type, int64_t *phys_out);
SB_EXT int sb_munmap(void *addr, size_t len);
SB_EXT int sb_free_dm(int64_t phys, size_t len);

SB_EXT void  sb_orig_taa_resume(void);

/* UE4 CVar value pointer globals (pointers to [2] arrays: [0]=GT, [1]=RT). */
SB_EXT uint32_t *sb_cvar_screen_pct;
SB_EXT int32_t  *sb_cvar_force_vel;
SB_EXT int32_t  *sb_cvar_taau;

static uint32_t f32_to_u32(uint32_t bits) {
    if (bits & 0x80000000u) return 0;
    uint32_t exp = (bits >> 23) & 0xffu;
    if (exp < 127u || exp == 255u) return 0;
    uint32_t mant = (bits & 0x7fffffu) | 0x800000u;
    uint32_t shift = exp - 127u;
    if (shift >= 31u) return 0;
    return shift >= 23u ? (mant << (shift - 23u)) : (mant >> (23u - shift));
}

static const uint32_t *rhi_tex_to_agc(void *rhi_tex) {
    if (!rhi_tex) return NULL;
    typedef void *(*get_base_fn)(void *);
    get_base_fn *vt = *(get_base_fn **)rhi_tex;
    if (!vt || !vt[0x50 / 8]) return NULL;
    uint8_t *base = (uint8_t *)vt[0x50 / 8](rhi_tex);
    return base ? (const uint32_t *)(base + 0x8) : NULL;
}

__attribute__((naked))
static void orig_taa_execute(void *rdg_pass __attribute__((unused)),
                             void *rhi_cmd_list __attribute__((unused))) {
    __asm__ volatile(
        "push %%rbp\n"
        "mov %%rsp, %%rbp\n"
        "push %%r15\n"
        "jmp sb_orig_taa_resume\n"
        ::: "memory"
    );
}

struct sb_rhi_cmd {
    const void *const *vtable;
    struct sb_rhi_cmd *next;
    uint32_t tex[4][8];
    struct sb_psml_dispatch params;
};

static void sb_rhi_nop(struct sb_rhi_cmd *cmd) { (void)cmd; }

static void sb_rhi_exec(struct sb_rhi_cmd *cmd, void *rhi_cmd_list_base) {
    int has_disp = sb.use_pssr ? (sb.api.command_size && sb.api.dispatch_cmd) : (sb.api.dispatch != NULL);
    if (sb.report.phase == SB_PHASE_DISPATCH_ERR || !cmd || !rhi_cmd_list_base ||
        !sb.context || !has_disp) return;
    uint8_t *agc_ctx = *(uint8_t **)((uint8_t *)rhi_cmd_list_base + 0x28);
    if (!agc_ctx) return;
    void *agc_dcb = agc_ctx + 0x230;

    cmd->params.m_outputColor   = cmd->tex[0];
    cmd->params.m_color         = cmd->tex[1];
    cmd->params.m_depth         = cmd->tex[2];
    cmd->params.m_motionVectors = cmd->tex[3];

    const uintptr_t *dcb = (const uintptr_t *)agc_dcb;
    uintptr_t before_begin = dcb[0];
    uintptr_t before_cmd   = dcb[2];
    int rc = sb.use_pssr
        ? pssr_dcb_dispatch(sb.context, agc_dcb, &cmd->params, sb.api.command_size, sb.api.dispatch_cmd)
        : sb.api.dispatch(sb.context, agc_dcb, &cmd->params);
    uintptr_t after_begin  = dcb[0];
    uintptr_t after_cmd    = dcb[2];
    uintptr_t span = (after_begin == before_begin)
        ? (after_cmd - before_cmd)
        : (after_cmd >= after_begin ? (after_cmd - after_begin) : 0u);
    sb.report.command_bytes = span <= 0x100000u ? (uint32_t)span : 0u;
    if (!rc && after_begin == before_begin && after_cmd == before_cmd) rc = -12;
    if (rc) {
        sb.report.error = rc;
        sb.report.active = 0;
        sb.report.phase = SB_PHASE_DISPATCH_ERR;
    }
    /* Inlined BasicContext::reset() verified at 0x3ba8e..0x3ba95 in PPSA13197 01.014.001. */
    *(uint8_t *)(agc_ctx + 0x2d0) = 0;
    *(uint64_t *)(agc_ctx + 0x5f8) = 0;
    if (!rc) {
        ++sb.report.frames;
        sb.report.active = 1;
        sb.report.phase = SB_PHASE_DRAWING;
    }
}

static void qs_drop(void) {
    if (sb.context && sb.api.context_release) {
        if (sb.api.context_release(sb.context) == 0) sb.context = NULL;
        else return;
    }
    if (sb.va_addr && sb.region_bytes) {
        if (sb_munmap((void *)sb.va_addr, sb.region_bytes)) return;
        sb.va_addr = 0;
    }
    if (sb.region_bytes) {
        sb_free_dm(sb.phys_addr, sb.region_bytes);
        sb.region_bytes = 0;
        sb.phys_addr = 0;
    }
    if (sb.shared && sb.api.shared_release) {
        sb.api.shared_release(sb.shared);
        sb.shared = NULL;
    }
}

static int qs_module_ready(void) {
    if (sb.api.initialize) return 1;
    if (!sb.map_dm2 || (sb.use_pssr ? !sb.sysmod_load : !sb.load_module)) {
        sb.report.error = -10;
        return 0;
    }
    sb.report.phase = SB_PHASE_LOADING;
    int res = 0;
    int mod;
    if (sb.use_pssr) {
        res = sb.sysmod_load(PSSR_SYSMODULE_ID);
        mod = res == 0 ? (int)PSSR_SYSMODULE_ID : res;
    } else {
        mod = sb.load_module(sb.module, 0, NULL, 0, NULL, &res);
    }
    if (mod <= 0 || res < 0) {
        sb.report.error = mod <= 0 ? mod : res;
        return 0;
    }
    sb.report.module = mod;
    __atomic_store_n(&sb.report.phase, SB_PHASE_LINKING, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 1500; i++) {
        uint32_t linked = __atomic_load_n(&sb.report.linked, __ATOMIC_ACQUIRE);
        if (linked) return linked == 1 && sb.api.initialize != NULL;
        if (sb_usleep(1000) < 0) break;
    }
    sb.report.error = -1;
    return 0;
}

static int qs_prepare(uint32_t out_w, uint32_t out_h) {
    struct sb_qs_report *r = &sb.report;
    if (!out_w || !out_h || out_w > 3840u || out_h > 2160u) {
        r->error = -2;
        return 0;
    }
    if (!qs_module_ready()) return 0;

    r->phase = SB_PHASE_INIT;
    if ((r->error = sb.api.initialize())) return 0;

    struct sb_qs_shared sh = {.width = (uint16_t)out_w, .height = (uint16_t)out_h};
    struct sb_qs_requirement need = {0};
    r->phase = SB_PHASE_SHARED_SIZE;
    if ((r->error = sb.api.shared_size(&need, &sh))) return 0;
    if (need.count || need.bytes) { r->error = -3; return 0; }

    r->phase = SB_PHASE_SHARED_CREATE;
    if ((r->error = sb.api.shared_create(&sb.shared, &sh))) return 0;

    struct sb_qs_params p = {
        .shared = sb.shared, .label = sb.label,
        .width = (uint16_t)out_w, .height = (uint16_t)out_h,
    };
    r->phase = SB_PHASE_CONTEXT_SIZE;
    if ((r->error = sb.api.context_size(&need, &p))) goto fail;
    r->bytes = need.bytes;
    if (need.count != 1 || !need.bytes || need.bytes > (256ull << 20) ||
        !need.alignment || (need.alignment & (need.alignment - 1u))) {
        r->error = -4;
        goto fail;
    }

    uint64_t pages = (need.bytes + 0x3fffu) & ~0x3fffull;
    uint64_t align = need.alignment < 0x4000u ? 0x4000u : need.alignment;
    int mem_type = 11; /* SCE_KERNEL_WC_GARLIC */
    int64_t phys = 0;
    r->phase = SB_PHASE_ALLOCATE;
    int rc = sb_alloc_main_dm(pages, align, mem_type, &phys);
    if (rc) {
        mem_type = 12; /* fallback: SCE_KERNEL_WB_ONION */
        rc = sb_alloc_main_dm(pages, align, mem_type, &phys);
    }
    if (rc) { r->error = rc; goto fail; }
    sb.phys_addr = phys;
    sb.region_bytes = pages;

    void *va = NULL;
    r->phase = SB_PHASE_MAP;
    if ((r->error = sb.map_dm2(&va, pages, mem_type, 0x33, 0, phys, 0)) || !va) goto fail;
    sb.va_addr = (uint64_t)va;

    struct sb_qs_region reg = {.address = (uint64_t)va, .bytes = pages};
    p.regions = &reg;
    p.count = 1;
    r->phase = SB_PHASE_CONTEXT_CREATE;
    void *ctx = NULL;
    r->error = sb.api.context_create(&ctx, &p);
    if (r->error || !ctx) goto fail;
    r->context_w = out_w;
    r->context_h = out_h;
    sb.context = ctx;
    r->active = 0; /* Published only once dispatch emits commands. */
    r->enabled = 1;
    r->phase = SB_PHASE_READY;
    return 1;
fail:
    qs_drop();
    return 0;
}

static void apply_cvars(void) {
    if (sb.force_velocity) {
        int32_t *fv = sb_cvar_force_vel;
        if (fv) { fv[0] = 1; fv[1] = 1; }
    }
    if (sb.screen_pct_bits) {
        uint32_t *sp = sb_cvar_screen_pct;
        if (sp) { sp[0] = sb.screen_pct_bits; sp[1] = sb.screen_pct_bits; }
        int32_t *taau = sb_cvar_taau;
        if (taau) { taau[0] = 1; taau[1] = 1; }
    }
}

static void qs_skip(uint32_t reason) {
    ++sb.report.skipped;
    sb.report.reason = reason;
}

/* Entry point: replaces TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl (0x4612b70). */
__attribute__((section(".entry")))
void qs_taa_execute(void *rdg_pass, void *rhi_cmd_list) {
    if (sb.start_disabled || !sb.report.requested || sb.report.phase == SB_PHASE_UNAVAILABLE ||
        sb.report.phase == SB_PHASE_DISPATCH_ERR) {
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    uint8_t *params = rdg_pass ? *(uint8_t **)((uint8_t *)rdg_pass + 0xf0) : NULL;
    if (!params || !rhi_cmd_list) {
        qs_skip(1);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    uint32_t in_w  = f32_to_u32(*(const uint32_t *)(params + 0x240));
    uint32_t in_h  = f32_to_u32(*(const uint32_t *)(params + 0x244));
    uint32_t out_w = f32_to_u32(*(const uint32_t *)(params + 0x140));
    uint32_t out_h = f32_to_u32(*(const uint32_t *)(params + 0x144));
    sb.report.view_w = in_w;
    sb.report.view_h = in_h;
    sb.report.out_w  = out_w;
    sb.report.out_h  = out_h;

    if (!in_w || !in_h || !out_w || !out_h || in_w > out_w || in_h > out_h ||
        out_w > 3840u || out_h > 2160u) {
        qs_skip(5);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    apply_cvars();

    /* Stellar Blade FTemporalAAShader::FParameters offsets (verified at 0x45fe500..0x4600500). */
    void *rdg_color = *(void **)(params + 0x1a8);
    void *rdg_depth = *(void **)(params + 0x208);
    void *rdg_vel   = *(void **)(params + 0x218);
    void *rdg_out   = *(void **)(params + 0x268);
    void *rdg_down  = *(void **)(params + 0x288);
    sb.report.has_downsampled = rdg_down != NULL ? 1u : 0u;

    if (!rdg_color || !rdg_depth || !rdg_vel || !rdg_out) {
        qs_skip(2);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    void *rhi_color = *(void **)((uint8_t *)rdg_color + 0x10);
    void *rhi_depth = *(void **)((uint8_t *)rdg_depth + 0x10);
    void *rhi_vel   = *(void **)((uint8_t *)rdg_vel   + 0x10);
    void *rhi_out   = *(void **)((uint8_t *)rdg_out   + 0x10);
    if (!rhi_color || !rhi_depth || !rhi_vel || !rhi_out) {
        qs_skip(3);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    const uint32_t *t_out   = (const uint32_t *)((uint8_t *)rhi_out + 0x48);
    const uint32_t *t_color = rhi_tex_to_agc(rhi_color);
    const uint32_t *t_depth = rhi_tex_to_agc(rhi_depth);
    const uint32_t *t_vel   = rhi_tex_to_agc(rhi_vel);
    if (!t_out || !t_color || !t_depth || !t_vel) {
        qs_skip(4);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    uint32_t snapshot[4][8];
    const uint32_t *ts[4] = {t_out, t_color, t_depth, t_vel};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++)
            sb.report.textures[i][j] = snapshot[i][j] = ts[i][j];

    unsigned reason = ue4_texture_check(snapshot, in_w, in_h, out_w, out_h);
    if (reason) {
        qs_skip(reason);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    if (rdg_down != NULL) {
        qs_skip(8);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    uint8_t expected = SB_PHASE_IDLE;
    if (__atomic_compare_exchange_n(&sb.report.phase, &expected, SB_PHASE_LOADING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (!qs_prepare(out_w, out_h)) {
            sb.report.phase = SB_PHASE_UNAVAILABLE;
        }
    }

    if (!sb.report.enabled || !sb.context ||
        sb.report.phase == SB_PHASE_UNAVAILABLE ||
        sb.report.phase == SB_PHASE_DISPATCH_ERR) {
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    if (sb.report.context_w != out_w || sb.report.context_h != out_h) {
        qs_skip(9);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    uint8_t *cmd_list = (uint8_t *)rhi_cmd_list;
    uintptr_t top = *(uintptr_t *)(cmd_list + 0x30);
    uintptr_t end = *(uintptr_t *)(cmd_list + 0x38);
    struct sb_rhi_cmd **tail = *(struct sb_rhi_cmd ***)(cmd_list + 0x08);
    const size_t need_sz = sizeof(struct sb_rhi_cmd);
    if (!tail || !ue4_command_fits(top, end, need_sz) ||
        *(uint32_t *)(cmd_list + 0x14) == UINT32_MAX) {
        qs_skip(10);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    uintptr_t aligned = (top + 7u) & ~(uintptr_t)7u;
    *(uintptr_t *)(cmd_list + 0x30) = aligned + need_sz;

    sb.rhi_vtable[0] = (const void *)sb_rhi_exec;
    sb.rhi_vtable[1] = (const void *)sb_rhi_nop;
    struct sb_rhi_cmd *cmd = (struct sb_rhi_cmd *)aligned;
    cmd->vtable = sb.rhi_vtable;
    cmd->next = NULL;
    ue4_copy_dispatch_views(cmd->tex, snapshot);

    struct sb_psml_dispatch *dp = &cmd->params;
    dp->m_outputColor = NULL;
    dp->m_color = NULL;
    dp->m_depth = NULL;
    dp->m_motionVectors = NULL;
    dp->m_exposure = NULL;
    dp->m_smallParticleMask = NULL;
    dp->m_preExposure = 0x3f800000u; /* 1.0f */
    dp->m_renderRect_x = 0;
    dp->m_renderRect_y = 0;
    dp->m_renderRect_w = in_w;
    dp->m_renderRect_h = in_h;

    /* UE4 TemporalJitterPixels uses (+2/W, -2/H) projection offset, matching PSML 2b directly. */
    dp->m_jitter_x = *(const uint32_t *)(params + 0x258);
    dp->m_jitter_y = *(const uint32_t *)(params + 0x25c);

    if (sb.mv_scale_x || sb.mv_scale_y) {
        dp->m_mvScale_x  = sb.mv_scale_x;
        dp->m_mvScale_y  = sb.mv_scale_y;
        dp->m_mvOffset_x = sb.mv_offset_x;
        dp->m_mvOffset_y = sb.mv_offset_y;
    } else if (ue4_velocity_unorm(cmd->tex[3])) {
        dp->m_mvScale_x  = 0x4000419cu; /* +2.004008f */
        dp->m_mvScale_y  = 0xc000419cu; /* -2.004008f */
        dp->m_mvOffset_x = 0xbf80419cu; /* -1.002004f */
        dp->m_mvOffset_y = 0x3f80419cu; /* +1.002004f */
    } else {
        dp->m_mvScale_x  = 0x3f800000u; /* +1.0f */
        dp->m_mvScale_y  = 0xbf800000u; /* -1.0f */
        dp->m_mvOffset_x = 0u;
        dp->m_mvOffset_y = 0u;
    }

    dp->m_nearZ = 0x3dcccccdU; /* 0.1f */
    dp->m_farZ  = 0x461c4000u; /* 10000.0f */
    uint32_t cam_cut = *(const uint32_t *)(params + 0x34); /* Stellar Blade: bCameraCut @ +0x34 */
    dp->m_reset = (cam_cut != 0u || sb.report.frames == 0u) ? 1u : 0u;
    dp->m_reserved1 = 0;
    dp->m_perceptualEncoding = 0;
    dp->m_smallParticleMaskBitMask = 0;
    uint32_t sharp = __atomic_load_n(&sb.report.sharpness, __ATOMIC_RELAXED);
    dp->m_sharpness = sharp;
    dp->m_optionFlags = sharp ? (1u | 2u | 8u) : (1u | 2u);

    *tail = cmd;
    *(struct sb_rhi_cmd ***)(cmd_list + 0x08) = &cmd->next;
    (*(uint32_t *)(cmd_list + 0x14))++;
}

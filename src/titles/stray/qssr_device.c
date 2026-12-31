/* Freestanding PS5 device adapter for Stray (PPSA02101 01.002.000).
 * Hooks TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl (0x2b40780)
 * and enqueues a custom FRHICommand that runs PSML 2b (QSSR) on the RHI thread
 * directly into FAgcCommandContext's embedded Sce::Agc::DrawCommandBuffer (+0x230).
 *
 * Compiled with -mno-sse -mno-avx (pure integer bit ops, zero XMM clobber). */
#include "stray_qssr.h"
#include "backends/ue4_texture.h"

#define ST_EXT extern __attribute__((visibility("hidden")))
ST_EXT struct stray_qs_state st;

/* Stray PLT & engine symbols resolved via linker --defsym in build_device.py. */
ST_EXT int st_load_module(const char *path, size_t args, const void *argp,
                          uint32_t flags, const void *opt, int *res);
ST_EXT int st_usleep(unsigned us);
ST_EXT int st_alloc_main_dm(size_t len, size_t align, int type, int64_t *phys_out);
ST_EXT int st_map_dm2(void **addr, size_t len, int type, int prot, int flags,
                      int64_t phys, size_t max_page_size);
ST_EXT int st_munmap(void *addr, size_t len);
ST_EXT int st_free_dm(int64_t phys, size_t len);


ST_EXT void  st_agc_post_dispatch(void *basic_ctx);
ST_EXT void  st_orig_taa_resume(void);

/* UE4 CVar value pointer globals (pointers to [2] arrays: [0]=GT, [1]=RT). */
ST_EXT uint32_t *st_cvar_screen_pct;
ST_EXT int32_t  *st_cvar_force_vel;
ST_EXT int32_t  *st_cvar_taau;

static void checkpoint(enum stray_checkpoint point) {
    const uint32_t bit = 1u << point;
    if (!(__atomic_load_n(&st.report.checkpoints, __ATOMIC_RELAXED) & bit))
        __atomic_fetch_or(&st.report.checkpoints, bit, __ATOMIC_RELEASE);
}

/* Convert positive IEEE-754 float bits to uint32_t without SSE/x87. */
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

/* Trampoline to invoke original TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl. */
__attribute__((naked))
static void orig_taa_execute(void *rdg_pass __attribute__((unused)),
                             void *rhi_cmd_list __attribute__((unused))) {
    __asm__ volatile(
        "push %%rbp\n"
        "mov %%rsp, %%rbp\n"
        "push %%r15\n"
        "jmp st_orig_taa_resume\n"
        ::: "memory"
    );
}

/* Custom FRHICommand executed on the RHI thread in exact GPU command order. */
struct stray_rhi_cmd {
    const void *const *vtable;
    struct stray_rhi_cmd *next;
    uint32_t tex[4][8];
    struct stray_psml_dispatch params;
};

static void stray_rhi_nop(struct stray_rhi_cmd *cmd) { (void)cmd; }

static void stray_rhi_exec(struct stray_rhi_cmd *cmd, void *rhi_cmd_list_base) {
    if (st.report.phase == STRAY_PHASE_DISPATCH_ERR) return;
    int has_disp = st.use_pssr ? (st.api.command_size && st.api.dispatch_cmd) : (st.api.dispatch != NULL);
    if (!cmd || !rhi_cmd_list_base || !st.context || !has_disp) {
        st.report.error = -10;
        st.report.active = 0;
        st.report.phase = STRAY_PHASE_DISPATCH_ERR;
        return;
    }
    uint8_t *agc_ctx = *(uint8_t **)((uint8_t *)rhi_cmd_list_base + 0x28);
    if (!agc_ctx) {
        st.report.error = -11;
        st.report.active = 0;
        st.report.phase = STRAY_PHASE_DISPATCH_ERR;
        return;
    }
    void *agc_dcb = agc_ctx + 0x230;

    cmd->params.m_outputColor   = cmd->tex[0];
    cmd->params.m_color         = cmd->tex[1];
    cmd->params.m_depth         = cmd->tex[2];
    cmd->params.m_motionVectors = cmd->tex[3];

    const uintptr_t *dcb = (const uintptr_t *)agc_dcb;
    uintptr_t before_begin = dcb[0];
    uintptr_t before_cmd   = dcb[2];
    checkpoint(ST_DISPATCH_BEGIN);
    int rc = st.use_pssr
        ? pssr_dcb_dispatch(st.context, agc_dcb, &cmd->params, st.api.command_size, st.api.dispatch_cmd)
        : st.api.dispatch(st.context, agc_dcb, &cmd->params);
    uintptr_t after_begin  = dcb[0];
    uintptr_t after_cmd    = dcb[2];
    uintptr_t span = (after_begin == before_begin)
        ? (after_cmd - before_cmd)
        : (after_cmd >= after_begin ? (after_cmd - after_begin) : 0u);
    st.report.command_bytes = span <= 0x100000u ? (uint32_t)span : 0u;
    if (!rc && after_begin == before_begin && after_cmd == before_cmd) rc = -12;
    if (rc) {
        st.report.error = rc;
        st.report.active = 0;
        st.report.phase = STRAY_PHASE_DISPATCH_ERR;
    }
    checkpoint(ST_DISPATCH_END);
    st_agc_post_dispatch(agc_dcb);
    checkpoint(ST_POST_DONE);
    if (!rc) {
        ++st.report.frames;
        st.report.active = 1;
        st.report.phase = STRAY_PHASE_DRAWING;
    }
}

/* ASLR-safe vtable initialized at runtime in st.rhi_vtable via PC-relative lea. */

static void qs_drop(void) {
    if (st.context && st.api.context_release) {
        st.report.cleanup_rc = st.api.context_release(st.context);
        if (st.report.cleanup_rc) return;
        st.context = NULL;
    }
    if (st.va_addr && st.region_bytes) {
        st.report.cleanup_rc = st_munmap((void *)st.va_addr, st.region_bytes);
        if (st.report.cleanup_rc) return; /* Still mapped. Do not free the backing store. */
        st.va_addr = 0;
    }
    if (st.region_bytes) {
        st.report.cleanup_rc = st_free_dm(st.phys_addr, st.region_bytes);
        if (st.report.cleanup_rc) return;
        st.region_bytes = 0;
        st.phys_addr = 0;
    }
    if (st.shared && st.api.shared_release) {
        st.report.cleanup_rc = st.api.shared_release(st.shared);
        if (st.report.cleanup_rc) return;
        st.shared = NULL;
    }
}

static int qs_module_ready(void) {
    if (st.api.initialize) return 1;
    st.report.phase = STRAY_PHASE_LOADING;
    int res = 0;
    checkpoint(ST_LOAD_BEGIN);
    int mod;
    if (st.use_pssr) {
        if (!st.sysmod_load) { st.report.error = -10; return 0; }
        res = st.sysmod_load(PSSR_SYSMODULE_ID);
        mod = res == 0 ? (int)PSSR_SYSMODULE_ID : res;
    } else {
        mod = st_load_module(st.module, 0, NULL, 0, NULL, &res);
    }
    st.report.load_rc = mod;
    st.report.start_rc = res;
    checkpoint(ST_LOAD_END);
    if (mod <= 0 || res < 0) {
        st.report.error = mod < 0 ? mod : res < 0 ? res : -5;
        return 0;
    }
    st.report.module = mod;
    __atomic_store_n(&st.report.phase, STRAY_PHASE_LINKING, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 1500; i++) {
        uint32_t linked = __atomic_load_n(&st.report.linked, __ATOMIC_ACQUIRE);
        if (linked) {
            if (linked == 1 && st.api.initialize) return 1;
            st.report.error = -9;
            return 0;
        }
        if (st_usleep(1000) < 0) break;
    }
    st.report.error = -1;
    return 0;
}

static int qs_prepare(uint32_t out_w, uint32_t out_h) {
    struct stray_qs_report *r = &st.report;
    if (!out_w || !out_h || out_w > 3840u || out_h > 2160u) {
        r->error = -2;
        return 0;
    }
    if (!qs_module_ready()) return 0;

    r->phase = STRAY_PHASE_INIT;
    if ((r->error = st.api.initialize())) return 0;

    struct stray_qs_shared sh = {.width = (uint16_t)out_w, .height = (uint16_t)out_h};
    struct stray_qs_requirement need = {0};
    r->phase = STRAY_PHASE_SHARED_SIZE;
    if ((r->error = st.api.shared_size(&need, &sh))) return 0;
    if (need.count || need.bytes) { r->error = -3; return 0; }

    r->phase = STRAY_PHASE_SHARED_CREATE;
    if ((r->error = st.api.shared_create(&st.shared, &sh))) return 0;

    /* PSML 2b can succeed with no shared handle when it requested no regions.
     * Pass that result through to context_size, just as GTA VI does. */
    if (!st.shared) checkpoint(ST_SHARED_EMPTY);

    struct stray_qs_params p = {
        .shared = st.shared, .label = st.label,
        .width = (uint16_t)out_w, .height = (uint16_t)out_h,
    };
    r->phase = STRAY_PHASE_CONTEXT_SIZE;
    if ((r->error = st.api.context_size(&need, &p))) goto fail;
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
    r->phase = STRAY_PHASE_ALLOCATE;
    int rc = st_alloc_main_dm(pages, align, mem_type, &phys);
    if (rc) {
        mem_type = 12; /* fallback: SCE_KERNEL_WB_ONION */
        rc = st_alloc_main_dm(pages, align, mem_type, &phys);
    }
    if (rc) { r->error = rc; goto fail; }
    st.phys_addr = phys;
    st.region_bytes = pages;

    void *va = NULL;
    r->phase = STRAY_PHASE_MAP;
    /* prot 0x33 = CPU_READ|CPU_WRITE|GPU_READ|GPU_WRITE */
    if ((r->error = st_map_dm2(&va, pages, mem_type, 0x33, 0, phys, 0))) goto fail;
    if (!va) { r->error = -7; goto fail; }
    st.va_addr = (uint64_t)va;

    struct stray_qs_region reg = {.address = (uint64_t)va, .bytes = pages};
    p.regions = &reg;
    p.count = 1;
    r->phase = STRAY_PHASE_CONTEXT_CREATE;
    void *ctx = NULL;
    r->error = st.api.context_create(&ctx, &p);
    if (r->error) goto fail;
    if (!ctx) { r->error = -8; goto fail; }
    r->context_w = out_w;
    r->context_h = out_h;
    st.context = ctx;
    r->active = 0; /* Published only once dispatch emits commands. */
    r->enabled = 1;
    checkpoint(ST_CONTEXT_OK);
    r->phase = STRAY_PHASE_READY;
    return 1;
fail:
    qs_drop();
    return 0;
}

static void apply_cvars(void) {
    if (st.force_velocity) {
        int32_t *fv = st_cvar_force_vel;
        if (fv) { fv[0] = 1; fv[1] = 1; }
    }
    if (st.screen_pct_bits) {
        uint32_t *sp = st_cvar_screen_pct;
        if (sp) { sp[0] = st.screen_pct_bits; sp[1] = st.screen_pct_bits; }
        int32_t *taau = st_cvar_taau;
        if (taau) { taau[0] = 1; taau[1] = 1; }
    }
}

static void qs_skip(uint32_t reason) {
    ++st.report.skipped;
    st.report.reason = reason;
}

/* Entry point: replaces TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl (0x2b40780). */
__attribute__((section(".entry")))
void qs_taa_execute(void *rdg_pass, void *rhi_cmd_list) {
    checkpoint(ST_ENTER);
    if (st.start_disabled || !st.report.requested ||
        st.report.phase == STRAY_PHASE_UNAVAILABLE ||
        st.report.phase == STRAY_PHASE_DISPATCH_ERR) {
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
    st.report.view_w = in_w;
    st.report.view_h = in_h;
    st.report.out_w  = out_w;
    st.report.out_h  = out_h;

    /* Validate dimensions before any texture access. */
    if (!in_w || !in_h || !out_w || !out_h || in_w > out_w || in_h > out_h ||
        out_w > 3840u || out_h > 2160u) {
        qs_skip(5);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    checkpoint(ST_DIMENSIONS_OK);
    apply_cvars();
    checkpoint(ST_SETTINGS_DONE);

    void *rdg_color = *(void **)(params + 0x1b0);
    void *rdg_depth = *(void **)(params + 0x210);
    void *rdg_vel   = *(void **)(params + 0x220);
    void *rdg_out   = *(void **)(params + 0x268);
    void *rdg_down  = *(void **)(params + 0x288);
    st.report.has_downsampled = rdg_down != NULL ? 1u : 0u;

    if (rdg_down != NULL) {
        /* If a downsampled output is also requested, let native TAAU write both. */
        qs_skip(8);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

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

    /* Record live AGC T# descriptors for host diagnostics. */
    uint32_t snapshot[4][8];
    const uint32_t *ts[4] = {t_out, t_color, t_depth, t_vel};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++)
            st.report.textures[i][j] = snapshot[i][j] = ts[i][j];

    unsigned reason = ue4_texture_check(snapshot, in_w, in_h, out_w, out_h);
    if (reason) {
        qs_skip(reason);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    checkpoint(ST_TEXTURES_OK);

    /* One-time lazy PSML initialization on first valid TAAU frame. */
    uint8_t expected = STRAY_PHASE_IDLE;
    if (__atomic_compare_exchange_n(&st.report.phase, &expected, STRAY_PHASE_LOADING,
                                    0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        if (!qs_prepare(out_w, out_h)) {
            st.report.failed_phase = st.report.phase;
            st.report.phase = STRAY_PHASE_UNAVAILABLE;
        }
    }

    if (!st.report.enabled || !st.context ||
        st.report.phase == STRAY_PHASE_UNAVAILABLE ||
        st.report.phase == STRAY_PHASE_DISPATCH_ERR) {
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }

    if (st.report.context_w != out_w || st.report.context_h != out_h) {
        qs_skip(9);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    uint8_t *cmd_list = (uint8_t *)rhi_cmd_list;
    uintptr_t top = *(uintptr_t *)(cmd_list + 0x30);
    uintptr_t end = *(uintptr_t *)(cmd_list + 0x38);
    struct stray_rhi_cmd **tail = *(struct stray_rhi_cmd ***)(cmd_list + 0x08);
    const size_t need_sz = sizeof(struct stray_rhi_cmd);
    /* Only consume existing capacity. Never assume a failed growth request succeeded. */
    if (!tail || !ue4_command_fits(top, end, need_sz) ||
        *(uint32_t *)(cmd_list + 0x14) == UINT32_MAX) {
        qs_skip(10);
        orig_taa_execute(rdg_pass, rhi_cmd_list);
        return;
    }
    uintptr_t aligned = (top + 7u) & ~(uintptr_t)7u;
    *(uintptr_t *)(cmd_list + 0x30) = aligned + need_sz;

    st.rhi_vtable[0] = (const void *)stray_rhi_exec;
    st.rhi_vtable[1] = (const void *)stray_rhi_nop;
    struct stray_rhi_cmd *cmd = (struct stray_rhi_cmd *)aligned;
    cmd->vtable = st.rhi_vtable;
    cmd->next = NULL;
    ue4_copy_dispatch_views(cmd->tex, snapshot);

    /* Populate sce::Psml::Mfsr2::DispatchParameters. */
    struct stray_psml_dispatch *dp = &cmd->params;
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

    /* Motion vector scale/offset: auto-select UNORM vs FLOAT from live velocity T#. */
    if (st.mv_scale_x || st.mv_scale_y) {
        dp->m_mvScale_x  = st.mv_scale_x;
        dp->m_mvScale_y  = st.mv_scale_y;
        dp->m_mvOffset_x = st.mv_offset_x;
        dp->m_mvOffset_y = st.mv_offset_y;
    } else if (ue4_velocity_unorm(cmd->tex[3])) {
        /* UE4 PF_G16R16 (R16G16_UNORM): dUV_x = (raw - 0.5) * 2.004008, dUV_y = -(raw - 0.5) * 2.004008 */
        dp->m_mvScale_x  = 0x4000419cu; /* +2.004008f */
        dp->m_mvScale_y  = 0xc000419cu; /* -2.004008f */
        dp->m_mvOffset_x = 0xbf80419cu; /* -1.002004f */
        dp->m_mvOffset_y = 0x3f80419cu; /* +1.002004f */
    } else {
        /* Signed float/snorm velocity in NDC or UV. */
        dp->m_mvScale_x  = 0x3f800000u; /* +1.0f */
        dp->m_mvScale_y  = 0xbf800000u; /* -1.0f */
        dp->m_mvOffset_x = 0u;
        dp->m_mvOffset_y = 0u;
    }

    dp->m_nearZ = 0x3dcccccdU; /* 0.1f */
    dp->m_farZ  = 0x461c4000u; /* 10000.0f */
    uint32_t cam_cut = *(const uint32_t *)(params + 0x30);
    dp->m_reset = (cam_cut != 0u || st.report.frames == 0u) ? 1u : 0u;
    dp->m_reserved1 = 0;
    dp->m_perceptualEncoding = 0; /* kLinear */
    dp->m_smallParticleMaskBitMask = 0;
    uint32_t sharp = __atomic_load_n(&st.report.sharpness, __ATOMIC_RELAXED);
    dp->m_sharpness = sharp;
    /* bit 0 = kDepthInverted (UE4 reversed-Z), bit 1 = kAutoExposure, bit 3 = kEnableSharpening */
    dp->m_optionFlags = sharp ? (1u | 2u | 8u) : (1u | 2u);

    /* Link into FRHICommandListImmediate tail (+0x08) and increment NumCommands (+0x14). */
    *tail = cmd;
    *(struct stray_rhi_cmd ***)(cmd_list + 0x08) = &cmd->next;
    (*(uint32_t *)(cmd_list + 0x14))++;
    checkpoint(ST_QUEUED);
}

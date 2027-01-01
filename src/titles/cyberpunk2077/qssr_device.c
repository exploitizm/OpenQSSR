/* Freestanding PS5 device adapter for Cyberpunk 2077 (PPSA03974 02.310.100).
 * Hooks CDPR's native PS5 Pro PSSR (sce::Psml::Mfsr2) pipeline to run PSML 2b (QSSR)
 * on base PS5. Compiled with -Oz -mno-sse -mno-avx to fit cleanly in 0x6cd7780..0x6cd7f80. */
#include "cp_qssr.h"

#define CP_EXT extern __attribute__((visibility("hidden")))
CP_EXT struct cp_qs_state cp;

CP_EXT int cp_load_module(const char *path, size_t args, const void *argp,
                          uint32_t flags, const void *opt, int *res);
CP_EXT int cp_usleep(unsigned us);

/* Replaces sceSysmoduleLoadModule(0x137) at 0x648828f.
 * Returns 0 on success so REDengine proceeds to initialize/sharedCreate/contextCreate. */
__attribute__((section(".entry")))
int cp_load_psml(int sysmod_id) {
    (void)sysmod_id;
    if (cp.api.initialize) return 0;
    cp.report.phase = CP_PHASE_LOADING;
    int res = 0;
    int mod = cp_load_module(cp.module, 0, NULL, 0, NULL, &res);
    if (mod <= 0 || res < 0) {
        cp.report.error = mod <= 0 ? mod : res;
        cp.report.phase = CP_PHASE_UNAVAILABLE;
        return -1;
    }
    cp.report.module = mod;
    __atomic_store_n(&cp.report.phase, CP_PHASE_LINKING, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 1500; i++) {
        uint32_t linked = __atomic_load_n(&cp.report.linked, __ATOMIC_ACQUIRE);
        if (linked) {
            if (linked == 1 && cp.api.initialize) {
                cp.report.enabled = 1;
                cp.report.active = 1;
                cp.report.phase = CP_PHASE_READY;
                return 0;
            }
            cp.report.phase = CP_PHASE_UNAVAILABLE;
            return -1;
        }
        if (cp_usleep(1000) < 0) break;
    }
    cp.report.error = -1;
    cp.report.phase = CP_PHASE_UNAVAILABLE;
    return -1;
}

int cp_initialize(void) {
    return cp.api.initialize ? cp.api.initialize() : -1;
}
int cp_shared_size(void *req, const void *sh) {
    return cp.api.shared_size ? cp.api.shared_size(req, sh) : -1;
}
int cp_shared_create(void **out, const void *sh) {
    return cp.api.shared_create ? cp.api.shared_create(out, sh) : -1;
}
int cp_shared_release(void *sh) {
    return cp.api.shared_release ? cp.api.shared_release(sh) : 0;
}
int cp_context_size(void *req, const void *p) {
    return cp.api.context_size ? cp.api.context_size(req, p) : -1;
}
int cp_context_create(void **out, const void *p) {
    return cp.api.context_create ? cp.api.context_create(out, p) : -1;
}
int cp_context_release(void *ctx) {
    return cp.api.context_release ? cp.api.context_release(ctx) : 0;
}

/* Replaces CDPR's PS5 Pro 2-call dispatch wrapper at 0x81390 with direct PSML 2b dispatch. */
int cp_dispatch(void *ctx, void *agc_dcb, const struct psml_dispatch_params *native) {
    if (!ctx || !agc_dcb || !native || !cp.api.dispatch) {
        ++cp.report.skipped;
        return -1;
    }
    struct psml_dispatch_params f = *native;
    /* PSML 2b uses auto-exposure instead of PS5 Pro's exposure texture. */
    f.m_exposure = NULL;
    f.m_optionFlags |= 2u; /* kAutoExposure */

    uint32_t sharp = __atomic_load_n(&cp.report.sharpness, __ATOMIC_RELAXED);
    if (sharp) {
        f.m_sharpness = sharp;
        f.m_optionFlags |= 8u; /* kEnableSharpening */
    }

    cp.report.view_w = f.m_renderRect_w;
    cp.report.view_h = f.m_renderRect_h;
    if (f.m_outputColor) {
        const uint32_t *t = f.m_outputColor;
        cp.report.out_w = ((t[1] >> 30) | ((t[2] & 4095u) << 2)) + 1u;
        cp.report.out_h = ((t[2] >> 14) & 16383u) + 1u;
    }

    const uintptr_t *dcb = (const uintptr_t *)agc_dcb;
    uintptr_t before_begin = dcb[0];
    uintptr_t before_cmd   = dcb[2];
    int rc = cp.api.dispatch(ctx, agc_dcb, &f);
    uintptr_t after_begin  = dcb[0];
    uintptr_t after_cmd    = dcb[2];
    uintptr_t span = (after_begin == before_begin)
        ? (after_cmd - before_cmd)
        : (after_cmd >= after_begin ? (after_cmd - after_begin) : 0u);
    cp.report.command_bytes = span <= 0x100000u ? (uint32_t)span : 0u;
    if (rc) {
        cp.report.error = rc;
        cp.report.phase = CP_PHASE_DISPATCH_ERR;
    } else {
        ++cp.report.frames;
        if (cp.report.phase != CP_PHASE_DISPATCH_ERR)
            cp.report.phase = CP_PHASE_DRAWING;
    }
    return rc;
}

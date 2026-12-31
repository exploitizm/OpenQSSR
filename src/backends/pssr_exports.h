/* PS5 Pro native PSSR (libScePsml.sprx / libScePsml_mfsr2) exports and 2-call DCB dispatch.
 * All 9 NIDs and the command_size -> DCB reserve -> dispatch_cmd sequence were verified
 * against Cyberpunk 2077 02.310.100 (0x81320..0x81464). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define PSSR_SYSMODULE_ID  0x137u
#define PSSR_MODULE_SPRX   "libScePsml.sprx"
#define PSSR_SYSMOD_SPRX   "libSceSysmodule.sprx"
#define PSSR_SYSMOD_LOAD_NID "g8cM39EUZ6o" /* sceSysmoduleLoadModule */

struct pssr_cmd_buf {
    uint32_t *cmd;
    uint32_t  dwords;
    uint32_t  pad;
};

#define PSSR_PSML_EXPORTS(X) \
    X(initialize,      "o+NM86gEwFE") \
    X(shared_size,     "1ic5q-kdOsc") \
    X(shared_create,   "gMduXCLYrNg") \
    X(shared_release,  "0GAw7SmkwII") \
    X(context_size,    "5z2gBlqxJ+0") \
    X(context_create,  "m9JLPc3wOQw") \
    X(context_release, "Kyy1baXgaVU") \
    X(command_size,    "ZLL31lzzxr4") \
    X(dispatch_cmd,    "lrJwpLjKXRc")

/* Freestanding PS5 Pro PSSR 2-call dispatch helper matching sce::Psml::Mfsr2::dispatch.
 * Calls command_size(ctx, &dwords), ensures space in Sce::Agc::DrawCommandBuffer (invoking
 * its grow callback if needed), emits commands via dispatch_cmd(ctx, &buf, params),
 * and advances dcb->m_cmd by dwords on success. */
static inline int pssr_dcb_dispatch(
    void *ctx,
    void *agc_dcb,
    const void *params,
    int (*command_size)(void *, uint32_t *),
    int (*dispatch_cmd)(void *, struct pssr_cmd_buf *, const void *))
{
    if (!ctx || !agc_dcb || !params || !command_size || !dispatch_cmd) return -1;
    uint32_t dwords = 0;
    int rc = command_size(ctx, &dwords);
    if (rc) return rc;

    uint8_t *dcb = (uint8_t *)agc_dcb;
    uint32_t *cmd = *(uint32_t **)(dcb + 0x10);
    uint32_t *end = *(uint32_t **)(dcb + 0x18);
    uint32_t reserve = *(uint32_t *)(dcb + 0x30);
    int64_t avail = (int64_t)(end - cmd) - (int64_t)reserve;
    if (avail < 0) avail = 0;

    if ((uint64_t)avail < (uint64_t)dwords) {
        uint64_t needed = (uint64_t)reserve + (uint64_t)dwords;
        if (needed <= 0xffffffffull) {
            typedef void (*dcb_cb_fn)(void *, uint32_t, void *);
            dcb_cb_fn cb = *(dcb_cb_fn *)(dcb + 0x20);
            void *user = *(void **)(dcb + 0x28);
            if (cb) cb(dcb, (uint32_t)needed, user);
            cmd = *(uint32_t **)(dcb + 0x10);
            end = *(uint32_t **)(dcb + 0x18);
            reserve = *(uint32_t *)(dcb + 0x30);
            avail = (int64_t)(end - cmd) - (int64_t)reserve;
            if (avail < 0) avail = 0;
        }
    }
    if ((uint64_t)avail < (uint64_t)dwords) return (int)0x8a810006u;

    struct pssr_cmd_buf buf = { .cmd = cmd, .dwords = dwords, .pad = 0 };
    rc = dispatch_cmd(ctx, &buf, params);
    if (!rc) *(uint32_t **)(dcb + 0x10) = cmd + dwords;
    return rc;
}

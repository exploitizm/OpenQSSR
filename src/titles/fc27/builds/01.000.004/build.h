/* EA SPORTS FC 27 (PPSA34015 01.000.004): Native PSSR -> QSSR (PSML 2b).
 * Verified against fSELF eboot.bin (SHA-256 c69385a35d806a7d1e6f7d2b13669cddd147c6feb93d5c28ef55d24ba3d35c58).
 * eboot.bin queues each frame for Engine.Render.Core2.PlatformPs5.prx (SHA-256
 * 62b6180f5fe3ffb0a1f27f27e623f652d19d5371b0a2187c89fc4b23d1e73fb4), which dispatches it. */
#pragma once
#define GAME_VERSION "01.000.004"
#define GAME_READY   1 /* experimental: not yet run on a console; off by default */

/* Verified PLT imports in PPSA34015 01.000.004. */
#define FC27_PLT_USLEEP      0xd82b9b0u /* sceKernelUsleep */
#define FC27_PLT_SYSMOD_LOAD 0xd82ab00u /* sceSysmoduleLoadModule */
#define FC27_PLT_IS_PRO      0xd82b760u /* sceKernelIsProsperoPro */
#define FC27_PLT_LOAD_MODULE 0xd82c580u /* sceKernelLoadStartModule */
#define FC27_PLT_DLSYM       0xd82c930u /* sceKernelDlsym */
#define FC27_PLT_MAP_FLEX    0xd82b790u /* sceKernelMapFlexibleMemory */

/* Verified native PSSR (libScePsml) sites in PPSA34015 01.000.004. */
#define FC27_PRO_CHECK_CAPS  0xa8cdbf7u /* call sceKernelIsProsperoPro (capability query) */
#define FC27_PRO_CHECK_INIT  0xa8cdde8u /* call sceKernelIsProsperoPro (context creation) */
#define FC27_SYSMOD_SITE     0xa8cd2a8u /* call sceSysmoduleLoadModule(0x137) */
#define FC27_STUB_INIT       0xa8d6860u /* initialize */
#define FC27_STUB_SH_SIZE    0xa8d6870u /* shared_size */
#define FC27_STUB_SH_CREATE  0xa8d6880u /* shared_create */
#define FC27_STUB_SH_REL     0xa8d6890u /* shared_release */
#define FC27_STUB_CTX_SIZE   0xa8d68a0u /* context_size */
#define FC27_STUB_CTX_CREATE 0xa8d68b0u /* context_create */
#define FC27_STUB_CTX_REL    0xa8d68c0u /* context_release */

/* Frame path up to the render module. The payload is recorded here, not dispatched. */
#define FC27_PSSR_CREATE     0xa8cd230u /* create PSSR object; context handle at +0x20 */
#define FC27_PSSR_DESTROY    0xa8cd300u
#define FC27_SHARED_CREATE   0xa8d45c0u /* shared parameters carry no width/height */
#define FC27_CONTEXT_CREATE  0xa8d4ab0u /* v1 parameters, translated to 2b qs_params */
#define FC27_PASS_EXECUTE    0xa8d5d50u /* TemporalUpsample_PSSR: builds the frame payload */
#define FC27_RECORD_PSSR     0xa9ad700u /* record(command_list, payload) */
#define FC27_RECORD_OPCODE   0x3eu
#define FC27_RECORD_SIZE     0x108u     /* payload starts at +8 */
#define FC27_RENDER_LOAD     0xa9b12b0u /* loads the render module, resolves rc2DeviceInit */

/* Per-view update of the upscaler module: `cmp dword [rax + 0x1c0], 2`, rax = live render settings.
 * The game reads the mode (+0xcc) and creates the view's PSSR object right after it. */
#define FC27_MODE_SITE       0xd164489u

/* Free cave at the end of .text (0xd82ca0c..0xd830000), which is execute-only. */
#define FC27_CODE_CAVE       0xd82ca80u
#define FC27_CODE_LIMIT      0xd82f800u
/* PSSR shared handle in .bss, used by nothing but the PSSR code. It holds the pointer to our state. The
 * space at 0x1121e720..0x11220000 is no place for it: that is the RELRO segment. */
#define FC27_STATE_SLOT      0x12f52810u

/* Engine.Render.Core2.PlatformPs5.prx: PSSR packet wrapper(context, commands, parameters), called once,
 * from the opcode 0x3e handler at 0xb03d0. */
#define FC27_RENDER_MODULE   "Engine.Render.Core2.PlatformPs5.prx"
#define FC27_RENDER_DISPATCH 0xd0u
static const struct game_window fc27_01000004_render_windows[] = {
    {0x00000c0, {0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0x00b05fd, {0xc7, 0x45, 0xa0, 0x00, 0x80, 0x00, 0x00, 0x48, 0x8b, 0x38, 0x48, 0x8b, 0xb3, 0xd8, 0x09, 0x00}},
    {0x00b060d, {0x00, 0xe8, 0xbd, 0xfa, 0xf4, 0xff, 0x49, 0x8b, 0x07, 0x48, 0x3b, 0x45, 0xe0, 0x75, 0x0e, 0x48}},
};
static const uint8_t fc27_01000004_render_dispatch[12] = {
    0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x48,
};

static const struct game_window fc27_01000004_signatures[] = {
    {0x0000080, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x44, 0x8b, 0x37, 0x48, 0x89, 0xf3}},
    {0x1000000, {0x31, 0xd2, 0x44, 0x89, 0xf1, 0xc1, 0xe9, 0x08, 0x49, 0x8b, 0x04, 0x24, 0x48, 0x89, 0x45, 0xd0}},
    {0x5000000, {0xf0, 0x03, 0x83, 0xf1, 0x05, 0x89, 0x4b, 0x40, 0x89, 0x43, 0x30, 0xc5, 0xf1, 0xc6, 0xc1, 0x01}},
};

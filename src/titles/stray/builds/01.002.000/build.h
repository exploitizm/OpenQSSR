/* Stray (PPSA02101 01.002.000): UE4.27 TAAU -> QSSR (PSML 2b).
 * Verified against fSELF eboot.bin (SHA-256 24e0ba7dddf1537357b7eb1c61f477bb9d585d0164b932f7828c6dbd04afc676). */
#pragma once
#define GAME_VERSION "01.002.000"
#define GAME_READY   1

/* Verified PLT imports in PPSA02101 01.002.000. */
#define STRAY_PLT_USLEEP      0x5829710u /* sceKernelUsleep */
#define STRAY_PLT_ALLOC_DM    0x5829db0u /* sceKernelAllocateDirectMemory */
#define STRAY_PLT_MAP_DM2     0x5829dc0u /* sceKernelMapDirectMemory2 */
#define STRAY_PLT_MUNMAP      0x5829de0u /* sceKernelMunmap */
#define STRAY_PLT_FREE_DM     0x5829df0u /* sceKernelReleaseDirectMemory */
#define STRAY_PLT_ALLOC_MAIN  0x5829f90u /* sceKernelAllocateMainDirectMemory */
#define STRAY_PLT_LOAD_MODULE 0x582a0e0u /* sceKernelLoadStartModule */

/* Verified UE4.27 + AGC RHI engine routines in PPSA02101 01.002.000. */
#define STRAY_TAA_EXEC        0x2b40780u /* TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl */
#define STRAY_TAA_RESUME      0x2b40786u /* after 6-byte prologue: push rbp; mov rbp,rsp; push r15 */
#define STRAY_MEMSTACK_ALLOC  0x1449900u /* FMemStackBase::AllocateNewChunk */
#define STRAY_AGC_POST_DISP   0x4a886b0u /* sce::Agc::Core::BasicContext::reset (post-dispatch) */

/* Verified UE4 CVar value pointers (TAutoConsoleVariable<T> -> [0]=GT, [1]=RT). */
#define STRAY_CVAR_SCREEN_PCT 0x7da1160u /* r.ScreenPercentage (float*) */
#define STRAY_CVAR_FORCE_VEL  0x7f134f0u /* r.BasePassForceOutputsVelocity (int*) */
#define STRAY_CVAR_TAAU       0x7fa1308u /* r.TemporalAA.Upsampling (int*) */

/* Free caves at end of .text (0x582c44c..0x5830000) and .bss (0x80129b8..0x8014000). */
#define STRAY_CODE_CAVE       0x582c600u
#define STRAY_CODE_LIMIT      0x582fc00u
#define STRAY_STATE_CAVE      0x8012a00u
#define STRAY_STATE_END       0x8013000u

static const struct game_window stray_01002000_signatures[] = {
    {0x0000080, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x44, 0x8b, 0x37, 0x48, 0x89, 0xf3}},
    {0x1000000, {0x1d, 0x5b, 0x86, 0x9b, 0x05, 0xc5, 0xf8, 0x11, 0x25, 0x63, 0x9c, 0xd0, 0x06, 0xc4, 0xe2, 0x79}},
    {0x3000000, {0x00, 0x00, 0x7e, 0x0c, 0x49, 0x8b, 0x8f, 0x80, 0x00, 0x00, 0x00, 0x89, 0xc0, 0x8b, 0x0c, 0x81}},
};

/* Stellar Blade (PPSA13197 01.014.001): UE4 TAAU -> QSSR (PSML 2b).
 * Verified against fSELF eboot.bin (SHA-256 16d24f2cac2a7ce350e25f7dccc86a23d7a285631f4d1ec681d5468b4e47f459). */
#pragma once
#define GAME_VERSION "01.014.001"
#define GAME_READY   1

/* Verified PLT imports in PPSA13197 01.014.001.
 * sceKernelLoadStartModule and sceKernelMapDirectMemory2 are resolved dynamically
 * from libkernel.sprx by host core.c via kernel_dynlib_resolve(). */
#define SB_PLT_USLEEP      0x57edf10u /* sceKernelUsleep */
#define SB_PLT_ALLOC_MAIN  0x57edc10u /* sceKernelAllocateMainDirectMemory */
#define SB_PLT_FREE_DM     0x57edc20u /* sceKernelReleaseDirectMemory */
#define SB_PLT_MUNMAP      0x57ee720u /* sceKernelMunmap */

/* Verified UE4 + AGC RHI engine routines in PPSA13197 01.014.001. */
#define SB_TAA_EXEC        0x4612b70u /* TRDGLambdaPass<FTemporalAAParameters>::ExecuteImpl */
#define SB_TAA_RESUME      0x4612b76u /* after 6-byte prologue: push rbp; mov rbp,rsp; push r15 */
#define SB_MEMSTACK_ALLOC  0x0068690u /* FMemStackBase::AllocateNewChunk */

/* Verified UE4 CVar value pointers (TAutoConsoleVariable<T> -> [0]=GT, [1]=RT). */
#define SB_CVAR_SCREEN_PCT 0x81ed140u /* r.ScreenPercentage (float*) */
#define SB_CVAR_FORCE_VEL  0x832c720u /* r.BasePassForceOutputsVelocity (int*) */
#define SB_CVAR_TAAU       0x83b1180u /* r.TemporalAA.Upsampling (int*) */

/* Free caves at end of .text (0x57f037c..0x57f4000) and .bss (0x84026d0..0x8404000). */
#define SB_CODE_CAVE       0x57f0600u
#define SB_CODE_LIMIT      0x57f3c00u
#define SB_STATE_CAVE      0x8402700u
#define SB_STATE_END       0x8402d00u

static const struct game_window sb_01014001_signatures[] = {
    {0x0000080, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x48, 0x8b, 0x1f, 0x44, 0x8b, 0x7f}},
    {0x1000000, {0x0d, 0xab, 0x71, 0xb0, 0x02, 0x48, 0xbe, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x48}},
    {0x3000000, {0x7c, 0x28, 0x3c, 0x48, 0x63, 0x96, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x85, 0xd2, 0x0f, 0x84, 0x1d}},
};

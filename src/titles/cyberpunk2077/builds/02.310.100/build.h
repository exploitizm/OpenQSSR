/* Cyberpunk 2077: Ultimate Edition (PPSA03974 02.310.100): Native PSSR -> QSSR (PSML 2b).
 * Verified against fSELF eboot.bin (SHA-256 a5ef391c2fe08ac7e0c167e57eb58fa2a4424e43a87aa0ff73cda1cc18528f72). */
#pragma once
#define GAME_VERSION "02.310.100"
#define GAME_READY   1

/* Verified PLT imports in PPSA03974 02.310.100. */
#define CP_PLT_USLEEP      0x6cd3a90u /* sceKernelUsleep */
#define CP_PLT_LOAD_MODULE 0x6cd4690u /* sceKernelLoadStartModule */

/* Verified native PSSR (sce::Psml::Mfsr2) hook sites in PPSA03974 02.310.100. */
#define CP_PRO_CHECK_SITE  0x6488255u /* cmp dword [0x845cbe0], 0xb (7 bytes) */
#define CP_SYSMOD_SITE     0x648828fu /* call sceSysmoduleLoadModule(0x137) (5 bytes) */
#define CP_STUB_INIT       0x0081320u /* initialize */
#define CP_STUB_SH_SIZE    0x0081330u /* shared_size */
#define CP_STUB_SH_CREATE  0x0081340u /* shared_create */
#define CP_STUB_SH_REL     0x0081350u /* shared_release */
#define CP_STUB_CTX_SIZE   0x0081360u /* context_size */
#define CP_STUB_CTX_CREATE 0x0081370u /* context_create */
#define CP_STUB_CTX_REL    0x0081380u /* context_release */
#define CP_STUB_DISPATCH   0x0081390u /* Pro 2-call dispatch wrapper -> direct 2b dispatch */

/* Free caves at end of .text (0x6cd773c..0x6cd8000) and .bss (0xa118220..0xa11c000). */
#define CP_CODE_CAVE       0x6cd7780u
#define CP_CODE_LIMIT      0x6cd7f80u
#define CP_STATE_CAVE      0xa118280u
#define CP_STATE_END       0xa118880u

static const struct game_window cp77_02310100_signatures[] = {
    {0x0000080, {0x4c, 0x8d, 0x7f, 0x08, 0xe8, 0x77, 0x39, 0xcd, 0x06, 0x48, 0x89, 0xdf, 0xe8, 0x7f, 0x39, 0xcd}},
    {0x1000000, {0xff, 0x00, 0x00, 0x00, 0x00, 0xc5, 0xf8, 0x57, 0xc0, 0xc5, 0xf8, 0x11, 0x85, 0xa0, 0xfe, 0xff}},
    {0x3000000, {0x3d, 0xc3, 0xc9, 0x45, 0x05, 0x48, 0x8d, 0x75, 0xd8, 0x48, 0x89, 0x45, 0xd8, 0x48, 0xc7, 0x45}},
};

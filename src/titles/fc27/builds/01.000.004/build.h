/* EA SPORTS FC 27 (PPSA34015 01.000.004): Native PSSR -> QSSR (PSML 2b).
 * Verified against fSELF eboot.bin (SHA-256 c69385a35d806a7d1e6f7d2b13669cddd147c6feb93d5c28ef55d24ba3d35c58).
 * Scaffold: GAME_READY=0 until the PSML dispatch site is wired into the device adapter. */
#pragma once
#define GAME_VERSION "01.000.004"
#define GAME_READY   0

/* Verified PLT imports in PPSA34015 01.000.004. */
#define FC27_PLT_USLEEP      0xd82a570u /* sceKernelUsleep */
#define FC27_PLT_SYSMOD_LOAD 0xd82ab00u /* sceSysmoduleLoadModule */
#define FC27_PLT_IS_PRO      0xd82b760u /* sceKernelIsProsperoPro */
#define FC27_PLT_LOAD_MODULE 0xd82c580u /* sceKernelLoadStartModule */

/* Verified native PSSR (libScePsml_mfsr2) sites in PPSA34015 01.000.004. */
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

/* Verified free caves at end of .text (0xd82ca0c..0xd830000) and RW segment PH[3] (0x1121e720..0x11220000). */
#define FC27_CODE_CAVE       0xd82ca80u
#define FC27_CODE_LIMIT      0xd82f800u
#define FC27_STATE_CAVE      0x1121e800u
#define FC27_STATE_END       0x1121f000u

static const struct game_window fc27_01000004_signatures[] = {
    {0x0000080, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x53, 0x50, 0x44, 0x8b, 0x37, 0x48, 0x89, 0xf3}},
    {0x1000000, {0x31, 0xd2, 0x44, 0x89, 0xf1, 0xc1, 0xe9, 0x08, 0x49, 0x8b, 0x04, 0x24, 0x48, 0x89, 0x45, 0xd0}},
    {0x5000000, {0xf0, 0x03, 0x83, 0xf1, 0x05, 0x89, 0x4b, 0x40, 0x89, 0x43, 0x30, 0xc5, 0xf1, 0xc6, 0xc1, 0x01}},
};

/* Stellar Blade title plugin (UE4 TAAU / PSSR -> QSSR). */
#include "common/title_registry.h"

extern const struct game_core core_sb_01014001;

static const char *const sb_title_ids[] = {
    "PPSA13197", /* Complete Edition / EU */
    "PPSA13196", /* US */
    "PPSA13198", /* JP / KR */
};

static const struct game_core *const sb_cores[] = {
    &core_sb_01014001,
};

const struct upscaler_title title_stellar_blade = {
    .slug         = "stellar_blade",
    .name         = "Stellar Blade",
    .source       = UPSCALER_SRC_TAA,
    .backend_caps = UPSCALER_CAP_QSSR | UPSCALER_CAP_PSSR,
    .title_ids    = sb_title_ids,
    .ntitle_ids   = sizeof sb_title_ids / sizeof sb_title_ids[0],
    .cores        = sb_cores,
    .ncores       = sizeof sb_cores / sizeof sb_cores[0],
};

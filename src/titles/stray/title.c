/* Stray title plugin (UE4.27 TAAU -> QSSR / PSSR). */
#include "common/title_registry.h"

extern const struct game_core core_stray_01002000;

static const char *const stray_title_ids[] = {
    "PPSA02101", /* US */
    "PPSA02100", /* EU */
};

static const struct game_core *const stray_cores[] = {
    &core_stray_01002000,
};

const struct upscaler_title title_stray = {
    .slug         = "stray",
    .name         = "Stray",
    .source       = UPSCALER_SRC_TAA,
    .backend_caps = UPSCALER_CAP_QSSR | UPSCALER_CAP_PSSR,
    .title_ids    = stray_title_ids,
    .ntitle_ids   = sizeof stray_title_ids / sizeof stray_title_ids[0],
    .cores        = stray_cores,
    .ncores       = sizeof stray_cores / sizeof stray_cores[0],
};

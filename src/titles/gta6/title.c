/* Grand Theft Auto VI title plugin (PSSR -> QSSR on base PS5). */
#include "common/title_registry.h"

extern const struct game_core core_01003001;
extern const struct game_core core_01002001;

static const char *const gta6_title_ids[] = {
    "PPSA01547",
    "PPSA38500",
};

static const struct game_core *const gta6_cores[] = {
    &core_01003001,
    &core_01002001,
};

const struct upscaler_title title_gta6 = {
    .slug         = "gta6",
    .name         = "Grand Theft Auto VI",
    .source       = UPSCALER_SRC_PSSR,
    .backend_caps = UPSCALER_CAP_QSSR,
    .title_ids    = gta6_title_ids,
    .ntitle_ids   = sizeof gta6_title_ids / sizeof gta6_title_ids[0],
    .cores        = gta6_cores,
    .ncores       = sizeof gta6_cores / sizeof gta6_cores[0],
};

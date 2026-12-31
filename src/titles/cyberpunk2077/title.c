/* Cyberpunk 2077: Ultimate Edition title plugin (Native PSSR -> QSSR on base PS5). */
#include "common/title_registry.h"

extern const struct game_core core_cp77_02310100;

/* Known PS5 regional Title IDs for Cyberpunk 2077. */
static const char *const cp77_title_ids[] = {
    "PPSA03974", /* US */
    "PPSA03975", /* EU */
    "PPSA04027", /* JP */
    "PPSA04029", /* AS */
};

static const struct game_core *const cp77_cores[] = {
    &core_cp77_02310100,
};

const struct upscaler_title title_cyberpunk2077 = {
    .slug         = "cyberpunk2077",
    .name         = "Cyberpunk 2077",
    .source       = UPSCALER_SRC_PSSR,
    .backend_caps = UPSCALER_CAP_QSSR,
    .title_ids    = cp77_title_ids,
    .ntitle_ids   = sizeof cp77_title_ids / sizeof cp77_title_ids[0],
    .cores        = cp77_cores,
    .ncores       = sizeof cp77_cores / sizeof cp77_cores[0],
};

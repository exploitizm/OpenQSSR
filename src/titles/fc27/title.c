/* EA SPORTS FC 27 title plugin (Frostbite native PSSR -> QSSR on base PS5).
 * Scaffold: ready=0 until the PSML dispatch site is wired into a device adapter. */
#include <stddef.h>
#include "common/title_registry.h"
#include "builds/01.000.004/build.h"

static int fc27_01000004_ready(void) { return GAME_READY; }

static const struct game_core core_fc27_01000004 = {
    .version  = GAME_VERSION,
    .windows  = fc27_01000004_signatures,
    .nwindows = sizeof fc27_01000004_signatures / sizeof fc27_01000004_signatures[0],
    .ready    = fc27_01000004_ready,
    .run      = NULL,
};

/* Known PS5 Title IDs for EA SPORTS FC 27. */
static const char *const fc27_title_ids[] = {
    "PPSA34015",
};

static const struct game_core *const fc27_cores[] = {
    &core_fc27_01000004,
};

const struct upscaler_title title_fc27 = {
    .slug         = "fc27",
    .name         = "EA SPORTS FC 27",
    .source       = UPSCALER_SRC_PSSR,
    .backend_caps = UPSCALER_CAP_QSSR,
    .title_ids    = fc27_title_ids,
    .ntitle_ids   = sizeof fc27_title_ids / sizeof fc27_title_ids[0],
    .cores        = fc27_cores,
    .ncores       = sizeof fc27_cores / sizeof fc27_cores[0],
};

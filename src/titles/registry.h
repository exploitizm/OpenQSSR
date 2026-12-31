/* Master registry of all supported titles compiled into OpenQSSR.elf.
 * To add a new title, add its extern declaration and append it to TITLES[]. */
#pragma once
#include "common/title_registry.h"

extern const struct upscaler_title title_gta6;
extern const struct upscaler_title title_fc27;
extern const struct upscaler_title title_cyberpunk2077;
extern const struct upscaler_title title_stray;
extern const struct upscaler_title title_stellar_blade;

static const struct upscaler_title *const TITLES[] = {
    &title_gta6,
    &title_fc27,
    &title_cyberpunk2077,
    &title_stray,
    &title_stellar_blade,
};
#define NTITLES (sizeof TITLES / sizeof TITLES[0])

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "backends/ue4_texture.h"

/* 0.1.2 logged words 0, 1, 2, 6 and 7 only. Model a 2D single-level view
 * for the three missing words. These are parser tests, not PSML/GPU tests. */
#define TEX(base, fmt, size, flags, meta) \
    {base, fmt, size, 0x91b00fac, 0, 0x00400000, flags, meta}
static const uint32_t stray[4][8] = {
    TEX(0x20756e00, 0xc4700000, 0x021bc3bf, 0x006b0000, 0x0020796e),
    TEX(0x20614a00, 0xc4700000, 0x021bc3bf, 0x006b0000, 0x0020654a),
    TEX(0x201ef300, 0xc1600000, 0x021bc3bf, 0, 0),
    TEX(0x201af300, 0xc4100000, 0x021bc3bf, 0x006b0000, 0x00204126)
};
static const uint32_t stellar[4][8] = {
    TEX(0x20629900, 0xc4700000, 0x0168c280, 0x006b0000, 0x00206499),
    TEX(0x20609500, 0xc4700000, 0x0168c280, 0x006b0000, 0x00206295),
    TEX(0x20729a00, 0xc1600000, 0x0168c280, 0, 0),
    TEX(0x20547800, 0xc4100000, 0x0168c280, 0x006b0000, 0x00205678)
};

static void replay(const uint32_t src[4][8], unsigned w, unsigned h) {
    uint32_t t[4][8];
    memcpy(t, src, sizeof t);
    assert(ue4_format(t[0]) == 71 && ue4_velocity_unorm(t[3]));
    assert(!ue4_texture_check(t, w, h, w, h));
    assert(!ue4_texture_check(t, 1920, 1080, w, h));
    ue4_copy_dispatch_views(t, src);
    assert(src[0][6] == 0x006b0000);
    for (int i = 0; i < 8; ++i)
        if (i != 6) assert(t[0][i] == src[0][i]);
    assert(t[0][6] == 0x007b0000 && ue4_meta(t[0]) == ue4_meta(src[0]));
    assert(!ue4_texture_check(t, w, h, w, h));
    assert(ue4_store_word6(t[0][6]) == t[0][6]);
    assert(!memcmp(t[1], src[1], 3 * sizeof t[1]));
    t[0][6] = t[0][7] = 0;
    assert(!ue4_texture_check(t, w, h, w, h) && !ue4_store_word6(0));

    for (int i = 1; i < 4; i++) {
        memcpy(t, src, sizeof t);
        t[i][0] = t[0][0];
        assert(ue4_texture_check(t, w, h, w, h) == 6);
        t[i][0] = 0;
        assert(ue4_texture_check(t, w, h, w, h) == 6);
    }
    memcpy(t, src, sizeof t);
    t[0][7] = t[1][7];
    assert(ue4_texture_check(t, w, h, w, h) == 6);
    memcpy(t, src, sizeof t);
    t[0][7] = 0;
    assert(ue4_texture_check(t, w, h, w, h) == 12);
    t[0][7] = (t[0][0] >> 8) + 1;
    assert(ue4_texture_check(t, w, h, w, h) == 12);
    memcpy(t, src, sizeof t);
    t[0][6] ^= 1u << 17;
    assert(ue4_texture_check(t, w, h, w, h) == 11);
    memcpy(t, src, sizeof t);
    t[0][3] &= ~(31u << 20);
    assert(ue4_texture_check(t, w, h, w, h) == 11);
    memcpy(t, src, sizeof t);
    t[0][3] |= 1u << 16;
    assert(ue4_texture_check(t, w, h, w, h) == 11);
    memcpy(t, src, sizeof t);
    t[0][1] ^= 1u << 20;
    assert(ue4_texture_check(t, w, h, w, h) == 11);
    memcpy(t, src, sizeof t);
    const uint32_t placeholder[8] = TEX(0x20165e00, 0x03800000, 0, 0, 0);
    memcpy(t[3], placeholder, sizeof placeholder);
    assert(ue4_texture_check(t, w, h, w, h) == 7);
}

int main(void) {
    assert(ue4_width(stray[0]) == 3840 && ue4_height(stray[0]) == 2160);
    assert(ue4_width(stellar[0]) == 2564 && ue4_height(stellar[0]) == 1444);
    replay(stray, 3840, 2160);
    replay(stellar, 2561, 1441);
    puts("UE4 output descriptor checks passed");
}

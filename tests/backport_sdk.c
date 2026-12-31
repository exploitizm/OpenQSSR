/* Host-only tests for automatic backport PRX SDK matching (VI.QSSR#15 / EmiGITs). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "backends/psml_verify.h"

static void write_mock_prx(const char *path, uint32_t sdk_a, uint32_t sdk_b, int dup_magic) {
    uint8_t buf[256];
    memset(buf, 0xAA, sizeof buf);
    static const uint8_t magic[12] = {
        0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xbf, 0xf4, 0x13, 0x3c
    };
    memcpy(buf + 0x40, magic, sizeof magic);
    uint32_t ver = 1;
    memcpy(buf + 0x4c, &ver, 4);
    memcpy(buf + 0x50, &sdk_a, 4);
    memcpy(buf + 0x54, &sdk_b, 4);
    if (dup_magic) memcpy(buf + 0x80, magic, sizeof magic);
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(buf, 1, sizeof buf, f) == sizeof buf && !fclose(f));
}

int main(void) {
    char dir[] = "/tmp/openqssr-backport-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));

    /* 1. PRX SDK newer than backported game SDK -> writes patched copy, original untouched. */
    write_mock_prx("src.prx", 0x13090001u, 0x12000064u, 0);
    uint32_t pa = 0, pb = 0, out_a = 0, out_b = 0;
    assert(qs_patch_prx_sdk("src.prx", "patched.prx", 0x09040001u, 0x04000031u, &pa, &pb) == 1);
    assert(pa == 0x13090001u && pb == 0x12000064u);
    assert(qs_read_file_sdk("patched.prx", &out_a, &out_b) == 1);
    assert(out_a == 0x09040001u && out_b == 0x04000031u);
    /* Original file must remain unmodified. */
    assert(qs_read_file_sdk("src.prx", &out_a, &out_b) == 1);
    assert(out_a == 0x13090001u && out_b == 0x12000064u);

    /* 2. Non-backported game (game SDK >= PRX SDK) -> returns 0, no patch written. */
    assert(qs_patch_prx_sdk("src.prx", "nopatch.prx", 0x13090001u, 0x12000064u, &pa, &pb) == 0);
    assert(access("nopatch.prx", F_OK) != 0);

    /* 3. Ambiguous/duplicate magic -> rejected safely (-1). */
    write_mock_prx("dup.prx", 0x13090001u, 0x12000064u, 1);
    assert(qs_patch_prx_sdk("dup.prx", "bad.prx", 0x09040001u, 0x04000031u, NULL, NULL) == -1);
    assert(access("bad.prx", F_OK) != 0);

    assert(!unlink("src.prx") && !unlink("patched.prx") && !unlink("dup.prx"));
    assert(!chdir("/") && !rmdir(dir));
    puts("Backport PRX SDK matching checks passed");
    return 0;
}

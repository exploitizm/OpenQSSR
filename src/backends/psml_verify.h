/* A fingerprint identifies the tested PSML revision. For any other build,
   check the public interface before allowing it to reach the loader.
   Also detects backported games whose process SDK is lower than the PRX's
   PT_SCE_MODULE_PARAM SDK and generates a per-title SDK-matched PRX copy
   (technique by EmiGITs, VI.QSSR#15) to avoid SCE_KERNEL_ERROR_ESDKVERSION. */
#ifndef VI_QSSR_VERIFY_H
#define VI_QSSR_VERIFY_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <bearssl_hash.h>
#include <errno.h>
#include "psml_prx.h"

static int qs_tested_file(FILE *f,size_t size,const uint8_t expected[32]) {
    br_sha256_context ctx;
    br_sha256_init(&ctx);
    uint8_t buf[4096], digest[32];
    while (size) {
        size_t n=fread(buf,1,size<sizeof buf ? size : sizeof buf,f);
        if (!n) return 0;
        br_sha256_update(&ctx,buf,n);
        size-=n;
    }
    br_sha256_out(&ctx,digest);
    return memcmp(digest,expected,sizeof digest)==0;
}

static enum qs_module_result qs_verify_module(const char *path,size_t size,
                                              const uint8_t expected[32],struct qs_offsets *out) {
    FILE *f=fopen(path,"rb");
    if (!f) return errno==ENOENT ? QS_FILE_MISSING : QS_FILE_UNREADABLE;
    long length=fseek(f,0,SEEK_END) ? -1 : ftell(f);
    enum qs_module_result result=QS_FILE_UNREADABLE;
    if (length>=0 && !fseek(f,0,SEEK_SET)) {
        if ((size_t)length==size && qs_tested_file(f,size,expected)) {
            *out=qs_reference;
            result=QS_FILE_OK;
        } else {
            result=qs_prx_offsets(f,length,out) ? QS_FILE_UNTESTED : QS_FILE_INVALID;
        }
    }
    if (ferror(f)) result=QS_FILE_UNREADABLE;
    fclose(f);
    return result;
}

/* Locate the unique PT_SCE_MODULE_PARAM header (size=0x20, magic=0x3c13f4bf).
 * The two 32-bit SDK words (PS4 SDK, PS5 SDK) sit at offset +0x10 and +0x14. */
static int qs_find_module_param(const uint8_t *buf, size_t len, size_t *off_out) {
    static const uint8_t magic[12] = {
        0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xbf, 0xf4, 0x13, 0x3c
    };
    if (!buf || len < 0x18) return 0;
    size_t found = 0;
    int count = 0;
    for (size_t i = 0; i + 0x18 <= len; i++) {
        if (buf[i] == 0x20 && !memcmp(buf + i, magic, sizeof magic)) {
            found = i;
            if (++count > 1) return 0;
        }
    }
    if (count != 1) return 0;
    *off_out = found;
    return 1;
}

static uint8_t *qs_read_whole_file(const char *path, size_t max_bytes, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || (size_t)sz > max_bytes || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *len_out = (size_t)sz;
    return buf;
}

static int qs_read_file_sdk(const char *path, uint32_t *sdk_a, uint32_t *sdk_b) {
    size_t len = 0;
    uint8_t *buf = qs_read_whole_file(path, 16u * 1024u * 1024u, &len);
    if (!buf) return 0;
    size_t off = 0;
    int ok = qs_find_module_param(buf, len, &off);
    if (ok) {
        memcpy(sdk_a, buf + off + 0x10, 4);
        memcpy(sdk_b, buf + off + 0x14, 4);
    }
    free(buf);
    return ok;
}

/* Returns: 1 = wrote SDK-matched copy to dst_path, 0 = PRX SDK already <= game SDK, -1 = error. */
static int qs_patch_prx_sdk(const char *src_path, const char *dst_path,
                            uint32_t game_a, uint32_t game_b,
                            uint32_t *prx_a_out, uint32_t *prx_b_out) {
    size_t len = 0;
    uint8_t *buf = qs_read_whole_file(src_path, 8u * 1024u * 1024u, &len);
    if (!buf) return -1;
    size_t off = 0;
    if (!qs_find_module_param(buf, len, &off)) {
        free(buf);
        return -1;
    }
    uint32_t prx_a = 0, prx_b = 0;
    memcpy(&prx_a, buf + off + 0x10, 4);
    memcpy(&prx_b, buf + off + 0x14, 4);
    if (prx_a_out) *prx_a_out = prx_a;
    if (prx_b_out) *prx_b_out = prx_b;

    if (prx_a <= game_a && prx_b <= game_b) {
        free(buf);
        return 0;
    }
    memcpy(buf + off + 0x10, &game_a, 4);
    memcpy(buf + off + 0x14, &game_b, 4);

    char tmp[128];
    int n = snprintf(tmp, sizeof tmp, "%s.tmp", dst_path);
    if (n <= 0 || (size_t)n >= sizeof tmp) { free(buf); return -1; }
    FILE *f = fopen(tmp, "wb");
    if (!f) { free(buf); return -1; }
    int ok = fwrite(buf, 1, len, f) == len;
    if (fclose(f) || !ok) {
        unlink(tmp);
        free(buf);
        return -1;
    }
    free(buf);
    chmod(tmp, 0777);
    if (rename(tmp, dst_path)) {
        unlink(tmp);
        return -1;
    }
    return 1;
}

/* Check the running game's sce_module/libc.prx for backported SDK words.
 * If the selected QSSR PRX has a newer SDK than the game, write a per-title
 * patched copy to /data/OpenQSSR/psml_<title_id>.prx and store its path in out_path.
 * Always leaves the user's original PRX unmodified.
 * Returns: 1 = backport patch applied (out_path updated), 0 = original src_path kept. */
static int qs_prepare_prx_for_title(const char *title_id, const char *src_path,
                                    char *out_path, size_t out_sz,
                                    uint32_t *game_a_out, uint32_t *game_b_out,
                                    uint32_t *prx_a_out, uint32_t *prx_b_out) {
    if (!src_path || !out_path || !out_sz) return 0;
    snprintf(out_path, out_sz, "%s", src_path);
    if (!title_id || !title_id[0]) return 0;

    uint32_t ga = 0, gb = 0;
    int got_game = 0;
    for (int slot = 0; slot < 4 && !got_game; slot++) {
        char libc_path[128];
        snprintf(libc_path, sizeof libc_path,
                 "/mnt/sandbox/%s_%03d/app0/sce_module/libc.prx", title_id, slot);
        got_game = qs_read_file_sdk(libc_path, &ga, &gb);
    }
    if (!got_game) return 0;
    if (game_a_out) *game_a_out = ga;
    if (game_b_out) *game_b_out = gb;

    char dst[64];
    int n = snprintf(dst, sizeof dst, OPENQSSR_DATA_DIR "/psml_%s.prx", title_id);
    if (n <= 0 || (size_t)n >= sizeof dst || (size_t)n >= out_sz) return 0;

    int rc = qs_patch_prx_sdk(src_path, dst, ga, gb, prx_a_out, prx_b_out);
    if (rc == 1) {
        snprintf(out_path, out_sz, "%s", dst);
        return 1;
    }
    return 0;
}
#endif

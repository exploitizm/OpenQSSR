/* A fingerprint identifies the tested PSML revision. For any other build,
   check the public interface before allowing it to reach the loader. */
#ifndef VI_QSSR_VERIFY_H
#define VI_QSSR_VERIFY_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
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
#endif

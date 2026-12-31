"""Run Stray's guard and report functions, and both UE4 titles' PSML slot checks, with host mocks only."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = root / 'src/titles/stray'
device = (src / 'qssr_device.c').read_text()
host = (src / 'core.c').read_text()


def section(source, start, stop):
    a = source.index(start)
    return source[a:source.index(stop, a)]


code = r'''
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "stray_qssr.h"
#include "backends/ue4_texture.h"
static struct stray_qs_state st;
static int load_result, start_result, unmap_result, frees;
static char messages[4096];
static void lg(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    size_t n = strlen(messages);
    vsnprintf(messages + n, sizeof messages - n, fmt, args);
    va_end(args);
}
static int st_load_module(const char *path, size_t n, const void *a, unsigned flags,
                          const void *opt, int *result) {
    (void)path; (void)n; (void)a; (void)flags; (void)opt;
    *result = start_result;
    return load_result;
}
static int shared_rc, context_calls, shared_bytes;
static int initialize(void) { return 0; }
static int shared_size(struct stray_qs_requirement *r, const struct stray_qs_shared *s) {
    assert(s->width == 3840 && s->height == 2160);
    r->bytes = shared_bytes;
    return 0;
}
static int shared_create(void **out, const struct stray_qs_shared *s) {
    assert(!s->count && !s->regions);
    *out = NULL;
    return shared_rc;
}
static int context_size(struct stray_qs_requirement *r, const struct stray_qs_params *p) {
    assert(!p->shared && p->width == 3840 && p->height == 2160);
    ++context_calls;
    r->count = 1; r->bytes = 16384; r->alignment = 16384;
    return 0;
}
static char region[16384];
static int st_alloc_main_dm(size_t n, size_t align, int type, int64_t *phys) {
    assert(n == sizeof region && align == n && type == 11);
    *phys = 0;
    return 0;
}
static int st_map_dm2(void **addr, size_t len, int type, int prot, int flags,
                      int64_t phys, size_t max_page_size) {
    (void)type; (void)prot; (void)flags; (void)phys; (void)max_page_size;
    assert(len == sizeof region);
    *addr = region;
    return 0;
}
static int context_create(void **out, const struct stray_qs_params *p) {
    assert(!p->shared && p->regions->address == (uintptr_t)region);
    *out = region;
    return 0;
}
static int st_usleep(unsigned us) { (void)us; return -1; }
static int st_munmap(void *ptr, size_t bytes) {
    (void)ptr; (void)bytes; return unmap_result;
}
static int st_free_dm(int64_t phys, size_t bytes) {
    (void)phys; (void)bytes; ++frees; return 0;
}
'''
code += section(device, 'static void checkpoint', '/* Convert positive')
code += section(device, 'static void qs_drop', 'static void apply_cvars')
code += section(host, 'static const char *stray_phase_name', 'static int stray_link_exports')
code += r'''
int main(void) {
    assert(!ue4_command_fits(0, 1024, 256));
    assert(!ue4_command_fits(UINTPTR_MAX - 3, UINTPTR_MAX, 256));
    assert(!ue4_command_fits(512, 256, 256));
    assert(!ue4_command_fits(1, 263, 256));
    assert(ue4_command_fits(1, 264, 256));
    assert(ue4_command_fits(8, 264, 256));

    load_result = (int32_t)0x80020063u;
    assert(!qs_module_ready() && st.report.error == load_result);
    uint32_t seen = 0, skips = 0;
    stray_diagnostics(&st.report, &seen, &skips, 1);
    assert(strstr(messages, "load-begin,load-returned"));
    assert(strstr(messages, "load=0x80020063 start=0x00000000 ESDKVERSION"));
    size_t len = strlen(messages);
    stray_diagnostics(&st.report, &seen, &skips, 2);
    assert(strlen(messages) == len);
    st.report.skipped = 1;
    st.report.reason = 10;
    stray_diagnostics(&st.report, &seen, &skips, 3);
    assert(strstr(messages, "native fallback=command-capacity"));
    load_result = 8; start_result = -42;
    assert(!qs_module_ready() && st.report.error == -42 && st.report.load_rc == 8);
    start_result = 0; st.report.linked = 2;
    assert(!qs_module_ready() && st.report.error == -9);

    st.va_addr = 1; st.region_bytes = 16384;
    unmap_result = -12;
    qs_drop();
    assert(!frees && st.va_addr && st.region_bytes && st.report.cleanup_rc == -12);
    unmap_result = 0;
    qs_drop();
    qs_drop();
    assert(frees == 1 && !st.region_bytes && !st.va_addr);
    memset(&st, 0, sizeof st);
    st.api.initialize = initialize;
    st.api.shared_size = shared_size;
    st.api.shared_create = shared_create;
    st.api.context_size = context_size;
    st.api.context_create = context_create;
    shared_bytes = 1;
    assert(!qs_prepare(3840, 2160) && st.report.error == -3 && !context_calls);
    shared_bytes = 0;
    shared_rc = -6;
    assert(!qs_prepare(3840, 2160) && st.report.error == -6 && !context_calls);
    assert(!(st.report.checkpoints & (1u << ST_SHARED_EMPTY)));
    shared_rc = 0;
    assert(qs_prepare(3840, 2160) && context_calls == 1);
    assert(st.report.phase == STRAY_PHASE_READY && st.context && !st.shared);
    assert(!st.report.active && !st.report.frames);
    stray_diagnostics(&st.report, &seen, &skips, 4);
    assert(strstr(messages, "shared-ok-null,context-ready"));
    puts("Stray renderer guard and diagnostics checks passed");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([os.getenv('CC', 'cc'), '-Wall', '-Wextra', '-Werror',
                    *shlex.split(os.getenv('CFLAGS', '')), '-I', root / 'src', '-I', src,
                    '-x', 'c', '-', '-o', 'stray'], cwd=tmp, text=True, input=code, check=True)
    subprocess.run(['./stray'], cwd=tmp, check=True)
    for title in ('stray', 'stellar_blade'):
        subprocess.run([os.getenv('CC', 'cc'), '-Wall', '-Wextra', '-Werror',
                        *shlex.split(os.getenv('CFLAGS', '')), f'-DTEST_{title.upper()}',
                        '-I', root / 'src', root / 'tests/ue4_dispatch.c', '-o', title], cwd=tmp, check=True)
        subprocess.run([f'./{title}'], cwd=tmp, check=True)

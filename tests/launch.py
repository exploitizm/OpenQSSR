"""Exercise the launch decision with a counting stub in place of game access."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/main.c').read_text()
start = source.index('static void run_title(')
end = source.index('\nint main(', start)
harness = r'''
#include <assert.h>
#include <stdio.h>
#include "common/config.h"
#include "common/title_registry.h"

static uint64_t g_cr3;
static unsigned calls;
static const char g_game_title_id[] = "TEST";
static void lg(const char *fmt, ...) { (void)fmt; }
static const struct game_core *identify_title_build(
    const struct upscaler_title *title, pid_t pid, uint64_t *base) {
    (void)title; (void)pid; (void)base;
    calls++;
    return NULL;
}
''' + source[start:end] + r'''
int main(void) {
    const char *games[] = {"gta6", "stray", "stellar_blade"};
    const char *cases[] = {"", "QSSR=Off", "Enabled=0", "QSSR=On\\nEnabled=Off",
                           "QSSR=On\\nBackend=PSSR", "QSSR=On"};
    for (unsigned i = 0; i < 3; ++i) {
        struct upscaler_title title = {.slug = games[i], .name = games[i]};
        calls = 0;
        run_title(&title, 1);
        assert(!calls);
        for (unsigned j = 0; j < sizeof cases / sizeof cases[0]; ++j) {
            char path[128];
            upscaler_cfg_path(title.slug, path, sizeof path);
            FILE *f = fopen(path, "w");
            assert(f && fputs(cases[j], f) >= 0 && !fclose(f));
            run_title(&title, 1);
            assert(calls == (j == 5));
        }
    }
    puts("Launch gate checks passed");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([os.getenv('CC', 'cc'), '-Wall', '-Wextra', '-Werror', '-pthread',
                    *shlex.split(os.getenv('CFLAGS', '')), '-I', root / 'src',
                    '-DOPENQSSR_DATA_DIR="."', root / 'src/common/config.c', '-x', 'c', '-',
                    '-o', 'launch'], cwd=tmp, text=True, input=harness, check=True)
    subprocess.run(['./launch'], cwd=tmp, check=True)

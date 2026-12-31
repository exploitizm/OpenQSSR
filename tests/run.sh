#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp /tmp/openqssr-dashboard.XXXXXX)
trap 'rm -f "$bin"' EXIT
${CC:-cc} -Wall -Wextra -Werror -pthread -Isrc -DOPENQSSR_DATA_DIR='"."' ${CFLAGS:-} \
    tests/dashboard.c src/common/config.c src/titles/*/title.c -o "$bin"
"$bin"
python3 -B tests/launch.py
python3 -B tests/stray.py
${CC:-cc} -Wall -Wextra -Werror -Isrc ${CFLAGS:-} tests/ue4_texture.c -o "$bin"
"$bin"

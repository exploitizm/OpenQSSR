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
${CC:-cc} -Wall -Wextra -Werror -Isrc -Ithird_party/bearssl/inc -Ithird_party/bearssl/src \
    -Wno-unused-function ${CFLAGS:-} tests/backport_sdk.c \
    third_party/bearssl/src/hash/sha2small.c \
    third_party/bearssl/src/codec/dec32be.c \
    third_party/bearssl/src/codec/enc32be.c -o "$bin"
"$bin"
${CC:-cc} -Wall -Wextra -Werror -Isrc ${CFLAGS:-} tests/fc27.c src/titles/fc27/qssr_device.c -o "$bin"
"$bin"

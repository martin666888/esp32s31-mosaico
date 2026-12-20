#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
target=$1
board=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project=$(CDPATH= cd -- "$board/../../../.." && pwd)
cc="$HOST_DIR/bin/riscv64-esp-linux-musl-gcc"
cd "$project/apps"

build() {
    app=$1
    source=$2
    shift 2
    "$cc" -march=rv32imac -mabi=ilp32 -Wall -Wextra -Werror -static -s \
        "$source" -o "$target/usr/bin/$app" "$@"
}

for app in mosaico-panel-test mosaico-touch-test mosaico-play; do
    build "$app" "$app.c" -Os -lm
done
build mosaico-camera mosaico-camera-probe.c -O3 -pthread
build mosaico-boot-splash mosaico-boot-splash.c -O2
build mosaico-character mosaico-character.c -O2
install -D -m 0644 character.rgb565 "$target/usr/share/mosaico/character.rgb565"
install -m 0755 "$board/mosaico-hmi" "$target/usr/bin/mosaico-hmi"
if ! grep -qxF '::once:/usr/bin/mosaico-hmi' "$target/etc/inittab"; then
    printf '%s\n' '::once:/usr/bin/mosaico-hmi' >> "$target/etc/inittab"
fi

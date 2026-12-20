#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
target=$1
board=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project=$(CDPATH= cd -- "$board/../../../.." && pwd)
cc="$HOST_DIR/bin/riscv64-esp-linux-musl-gcc"
# Dropbear reads /root/.ssh/authorized_keys. Only /run is writable.
# Reject any legacy identity copied into the target by a stale overlay.
if [ -e "$target/etc/ssh/mosaico-host-ed25519" ] || [ -d "$target/root/.ssh" ]; then
    echo "Legacy SSH files in build target. Use a clean output directory." >&2
    exit 1
fi
mkdir -p "$target/root"
ln -sfn /run/mosaico-ssh "$target/root/.ssh"
# Start Dropbear only through mosaico-ssh, even if rcS is run manually.
rm -f "$target/etc/init.d/S50dropbear"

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

#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Run from a checkout or extracted source archive. Never flash the device.
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 || ( $# == 3 && $3 != --ram-build ) ]]; then
    echo "Usage: bash scripts/clean-build.sh CACHE NEW_DIRECTORY [--ram-build]" >&2
    exit 2
fi
if [[ -n ${MOSAICO_USB_ID:-} && ! $MOSAICO_USB_ID =~ ^[0-9a-fA-F]{10}$ ]]; then
    echo "MOSAICO_USB_ID must contain exactly 10 hexadecimal digits" >&2
    exit 2
fi
umask 077
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
root=$(cd "$(dirname "$0")/.." && pwd)
cache=$(realpath -e "$1")
work=$(realpath -m "$2")
if [[ -e $work || -L $2 ]]; then
    echo "Choose a new, unused directory: $work" >&2
    exit 2
fi
if [[ $(uname -m) != aarch64 || $(python3 -c 'import sys;print(sys.version_info[:2])') != '(3, 12)' ]]; then
    echo "This offline tool set targets Linux AArch64 with Python 3.12." >&2
    exit 2
fi
for tool in fdtget fdtput bwrap gcc g++ make patch rsync ssh-keygen python3 tar; do
    command -v "$tool" >/dev/null
done

mounts=()
project=/userdata/esp32s31
if [[ ${3:-} == --ram-build ]]; then
    available=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
    if (( available < 11 * 1024 * 1024 )); then
        echo "Less than 11 GiB available for this RAM build. Use a disk build." >&2
        exit 2
    fi
    # Kconfig renames files between the output root and build/buildroot-config.
    # Keep them on one filesystem and put only the largest packages in RAM.
    build="$project/output-mosaico/build"
    mounts=(--size 3221225472 --tmpfs "$build/linux-custom"
            --size 3221225472 --tmpfs "$build/host-rust-bin-1.82.0"
            --size 2147483648 --tmpfs "$build/host-python-maturin-1.8.1")
fi

mkdir -m 700 "$work"
mkdir "$work/home" "$work/tmp" "$work/logs" "$work/keys"
trap 'rc=$?; echo "$rc" > "$work/logs/exit"; date -Is > "$work/logs/end"' EXIT
date -Is > "$work/logs/start"
dst="$work/project"
python3 -I "$root/scripts/prepare-archives.py" "$cache" --copy-to "$dst"

# Only take source inputs. The old overlay can contain a board's host key.
umask 022
cd "$root"
tar --exclude='*/rootfs_overlay/etc/ssh' --exclude='*/rootfs_overlay/root/.ssh' \
    --exclude='*.key' --exclude='*.pem' --exclude='*.o' --exclude='__pycache__' \
    -cf - apps mosaico-usb-external scripts/build-mosaico-usb.sh \
    scripts/verify-home.sh scripts/clean-stage.sh docs/home-apps.sha256 \
    docs/private-reference.sha256 python-packages.lock.txt |
    tar -xf - -C "$dst"
mkdir -p "$dst/sources/buildroot" "$dst/output-mosaico/build" "$dst/logs"
tar -xf "$dst/buildroot-source.tar" -C "$dst/sources/buildroot" --no-same-owner
chmod +x "$dst/mosaico-usb-external/board/espressif/esp32s31-mosaico-v1.2/install-hmi.sh"
chmod +x "$dst/mosaico-usb-external/board/espressif/esp32s31/"{rootfs-cramfs.sh,post-image.sh,rootfs_overlay/etc/init.d/mosaico-usb}

# The test client key stays outside the build environment and target filesystem.
umask 077
ssh-keygen -q -t ed25519 -N '' -C 'offline-test' -f "$work/keys/client"
overlay="$dst/mosaico-usb-external/board/espressif/esp32s31/rootfs_overlay"
install -D -m 0600 "$work/keys/client.pub" "$overlay/root/.ssh/authorized_keys"
mkdir -p "$overlay/etc/ssh"
ssh-keygen -q -t ed25519 -N '' -C 'offline-host' -f "$work/keys/host"
install -m 0600 "$work/keys/host" "$overlay/etc/ssh/mosaico-host-ed25519"

# Only this fresh project is visible at the BSP's fixed path.
echo "Log: $work/logs/build.log"
bwrap --unshare-net --unshare-ipc --unshare-pid --unshare-uts \
    --ro-bind /usr /usr --ro-bind /etc /etc --ro-bind /sys /sys \
    --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/sbin /sbin \
    --dev /dev --proc /proc --tmpfs /run --bind "$work/tmp" /tmp \
    --bind "$work/home" /home/builder --bind "$dst" "$project" \
    --bind "$work/logs" /audit "${mounts[@]}" --chdir "$project" --clearenv \
    --setenv PATH "$PATH" --setenv HOME /home/builder \
    --setenv USER "$(id -un)" --setenv LOGNAME "$(id -un)" \
    --setenv LC_ALL C.UTF-8 --setenv TZ Asia/Shanghai \
    --setenv BR2_DL_DIR "$project/dl" --setenv ESP_ESPTOOL "$project/.venv/bin/esptool" \
    --setenv MOSAICO_USB_ID "${MOSAICO_USB_ID:-}" \
    --setenv PIP_NO_INDEX 1 --setenv CCACHE_DISABLE 1 \
    bash scripts/clean-stage.sh > "$work/logs/build.log" 2>&1 || {
        tail -n 20 "$work/logs/build.log" >&2
        exit 1
    }
echo "Private image: $dst/output-mosaico/images/s31_full_flash.bin"
cat "$work/logs/images.sha256"

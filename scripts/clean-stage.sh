#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Internal entry point, launched inside the clean-build mount namespace only.
set -euo pipefail
umask 022
test -d /audit
test ! -e output-mosaico/.config
test ! -e output-mosaico/host
test ! -e output-mosaico/target
test ! -e output-mosaico/images
test -z "$(find output-mosaico/build -mindepth 1 ! -type d -print -quit)"
test ! -e .venv
test ! -e private

python3 -m venv .venv
pip=(.venv/bin/python -m pip install --no-index --no-cache-dir --find-links=python)
"${pip[@]}" setuptools==84.0.0 wheel==0.48.0 packaging==26.3
"${pip[@]}" --no-build-isolation -r python-packages.lock.txt
.venv/bin/python -m pip check
.venv/bin/esptool version

make -C sources/buildroot BR2_EXTERNAL="$PWD/mosaico-external" \
    O="$PWD/output-mosaico" espressif_esp32s31_mosaico_v1_2_usb_defconfig
bash scripts/build-mosaico-usb.sh
kernel=output-mosaico/build/linux-custom
cp "$kernel/.applied_patches_list" /audit/linux-patches.txt
cp "$kernel/.config" /audit/linux.config
test "$(wc -l < /audit/linux-patches.txt)" -eq 28
grep -qx 'CONFIG_XIP_KERNEL=y' /audit/linux.config
grep -qx 'CONFIG_ESP32S31_MOSAICO_DVP=y' /audit/linux.config
grep -qx 'CONFIG_USB_G_NCM=y' /audit/linux.config
export HOST_DIR="$PWD/output-mosaico/host"
export PATH="$HOST_DIR/bin:$PATH"
images=output-mosaico/images
cp "$images/mosaico-usb-id.txt" /audit/mosaico-usb-id.txt
verify_dir=$(mktemp -d /tmp/verify-XXXXXXXX)
# Match Buildroot fs/common.mk. UID 0 exists only inside the fake root.
FAKEROOTDONTTRYCHOWN=1 fakeroot -- cramfsck -x "$verify_dir/fs" "$images/rootfs.cramfs"
bash scripts/verify-home.sh "$verify_dir/fs"

# The board creates its keys only on demand, never inside the flash image.
fs="$verify_dir/fs"
test -x "$fs/usr/bin/mosaico-ssh"
test -x "$fs/usr/bin/dropbearkey"
test -x "$fs/usr/sbin/dropbear"
test "$(readlink "$fs/root/.ssh")" = /run/mosaico-ssh
test ! -e "$fs/etc/init.d/S50dropbear"
test ! -e "$fs/run/mosaico-ssh"
if find "$fs" -type f \( -name authorized_keys -o -name '*host_key*' -o -name '*ed25519*' \) -print -quit | grep -q .; then
    echo "Unexpected SSH identity in rootfs" >&2
    exit 1
fi
if grep -IrlE -- '-----BEGIN ([A-Z0-9 ]+ )?PRIVATE KEY-----' "$fs"; then
    echo "Unexpected private key in rootfs" >&2
    exit 1
fi
echo "Temporary SSH configuration verified"
grep -qxF '::once:/usr/bin/mosaico-hmi' "$verify_dir/fs/etc/inittab"
.venv/bin/python - <<'PY'
from pathlib import Path
images = Path("output-mosaico/images")
image = (images / "s31_full_flash.bin").read_bytes()
slots = [
    (0x2000, "spl_app.bin"),
    (0x100000, "u-boot.itb"),
    (0x300000, "esp32s31-mosaico-v1.2-usb.dtb"),
    (0x500000, "xipImage"),
    (0xc00000, "rootfs.cramfs"),
]
limit = 16 * 1024 * 1024
if len(image) > limit:
    raise SystemExit("Image exceeds NOR capacity")
for start, name in reversed(slots):
    part = (images / name).read_bytes()
    end = start + len(part)
    if not part or end > limit or image[start:end] != part:
        raise SystemExit(f"Invalid image component: {name}")
    limit = start
app = (images / "fw_dynamic.bin").read_bytes()
if not app or app not in (images / "u-boot.itb").read_bytes():
    raise SystemExit("OpenSBI payload not present in U-Boot FIT")
print("Image layout and OpenSBI payload verified")
PY
cd "$images"
sha256sum spl_app.bin fw_dynamic.bin u-boot.itb esp32s31-mosaico-v1.2-usb.dtb \
    xipImage rootfs.cramfs s31_full_flash.bin > /audit/images.sha256

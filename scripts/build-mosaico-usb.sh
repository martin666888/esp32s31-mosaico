#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/output-mosaico"
if ! grep -Fxq "BR2_EXTERNAL_ESP_LINUX_BSP_PATH=\"$PWD/mosaico-external\"" "$out/.config" ||
   ! grep -Fxq 'BR2_LINUX_KERNEL_INTREE_DTS_NAME="espressif/esp32s31-mosaico-v1.2-usb"' "$out/.config"; then
    echo "Expected the current Mosaico defconfig in $out. Preserve existing builds and use a new output directory." >&2
    exit 1
fi
mkdir -p logs
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY ALL_PROXY all_proxy
export ESP_ESPTOOL="${ESP_ESPTOOL:-$PWD/.venv/bin/esptool}"
printf 'running\n' > logs/build-usb.status
trap 'result=$?; printf "%s\n" "$result" > logs/build-usb.exit; if [ "$result" = 0 ]; then printf "complete\n" > logs/build-usb.status; else printf "failed\n" > logs/build-usb.status; fi' EXIT
make -C sources/buildroot O="$out" BR2_JLEVEL=6 BR2_WGET='wget --passive-ftp -nd -t 2 --timeout=30'
sha256sum output-mosaico/images/s31_full_flash.bin > output-mosaico/images/SHA256SUMS

#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Generate a Buildroot configuration without writing into the BSP or resetting an existing output.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:-$PWD/output-mosaico}"
if [[ $# -gt 1 || -z "$out" ]]; then
    echo "Usage: bash scripts/configure-mosaico.sh [NEW_OUTPUT_DIRECTORY]" >&2
    exit 2
fi
out=$(realpath -m "$out")
if [[ -e $out/.config || -e $out/build || -e $out/host ]]; then
    echo "Build directory already configured. Choose a fresh output directory: $out" >&2
    exit 1
fi
exec make -C sources/buildroot BR2_EXTERNAL="$PWD/mosaico-external" O="$out" \
    espressif_esp32s31_mosaico_v1_2_usb_defconfig

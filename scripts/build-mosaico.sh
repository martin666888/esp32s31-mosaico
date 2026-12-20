#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Compatibility entry point for the single Mosaico build.
set -euo pipefail
exec bash "$(dirname "$0")/build-mosaico-usb.sh" "$@"

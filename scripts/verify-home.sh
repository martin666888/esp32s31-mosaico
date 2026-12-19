#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Verify only the app binaries and asset. SSH identities are intentionally excluded.
set -eu
project=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test "$#" -eq 1 || { echo 'Usage: verify-home.sh TARGET_DIR' >&2; exit 2; }
cd "$1"
sha256sum -c "$project/docs/home-apps.sha256"

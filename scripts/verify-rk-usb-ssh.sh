#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Run after the UART fingerprint check and the first interactive login.
set -euo pipefail
cd "$(dirname "$0")/.."

timeout 30 bash scripts/ssh-mosaico.sh -o BatchMode=yes '
    set -e
    uname -a
    cat /proc/device-tree/model
    echo
    head -n 6 /proc/meminfo
    file=$(mktemp /tmp/usb-ssh-smoke.XXXXXX)
    printf "usb-ssh-ok\n" > "$file"
    grep -qx usb-ssh-ok "$file"
    rm -f "$file"
    df -h / /tmp
'
timeout 20 bash scripts/ssh-mosaico.sh -o BatchMode=yes -tt \
    'tty && echo interactive-pty-ok' </dev/null

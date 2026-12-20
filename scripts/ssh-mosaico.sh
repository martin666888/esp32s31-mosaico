#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Compare the first connection's SHA256 fingerprint with mosaico-ssh status on UART0.
set -eu
key=${MOSAICO_SSH_KEY:-"$HOME/.ssh/mosaico"}
hosts=${MOSAICO_KNOWN_HOSTS:-"$HOME/.ssh/mosaico_known_hosts"}

if [ ! -f "$key" ]; then
    echo "Missing SSH client key: $key. See USB-SSH-STATUS.md." >&2
    exit 1
fi

exec ssh -i "$key" -o IdentitiesOnly=yes -o ConnectTimeout=10 \
    -o StrictHostKeyChecking=ask -o FingerprintHash=sha256 \
    -o "UserKnownHostsFile=$hosts" root@192.168.7.2 "$@"

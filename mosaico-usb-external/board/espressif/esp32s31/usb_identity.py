#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Assign a local CDC-NCM identity to the staged Mosaico DTB before packaging."""
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import sys
import tempfile

DTB = "esp32s31-mosaico-v1.2-usb.dtb"
ID_KEYS = ("g_ncm.dev_addr", "g_ncm.host_addr", "g_ncm.iSerialNumber")


def select_id(id_file):
    value = os.environ.get("MOSAICO_USB_ID", "")
    if not value and id_file.exists():
        value = id_file.read_text(encoding="ascii").strip()
    if not value:
        value = secrets.token_hex(5)
    if not re.fullmatch(r"[0-9a-fA-F]{10}", value):
        raise SystemExit("MOSAICO_USB_ID must contain exactly 10 hexadecimal digits")
    return value.lower()


def bootargs_with_id(bootargs, usb_id):
    # Both prefixes specify locally administered, unicast MAC addresses.
    suffix = bytes.fromhex(usb_id).hex(":")
    args = []
    for arg in bootargs.split():
        key = arg.partition("=")[0]
        if key not in ID_KEYS:
            args.append(arg)
    if args.count("g_ncm.qmult=1") != 1:
        raise SystemExit("Expected the Mosaico USB NCM board configuration")
    args.append("g_ncm.dev_addr=02:" + suffix)
    args.append("g_ncm.host_addr=06:" + suffix)
    args.append("g_ncm.iSerialNumber=Mosaico" + usb_id)
    return " ".join(args)


def read_args(dtb):
    return subprocess.check_output(
        ["fdtget", "-t", "s", dtb, "/chosen", "bootargs"], text=True
    ).strip()


def configure(images):
    dtb = images / DTB
    id_file = images / "mosaico-usb-id.txt"
    usb_id = select_id(id_file)
    desired = bootargs_with_id(read_args(dtb), usb_id)
    # Do not modify a symlink target or a hard-linked kernel build artifact.
    with tempfile.TemporaryDirectory(dir=images) as work:
        candidate = Path(work) / DTB
        shutil.copyfile(dtb, candidate)
        subprocess.run(
            ["fdtput", "-t", "s", candidate, "/chosen", "bootargs", desired],
            check=True,
        )
        if read_args(candidate) != desired:
            raise SystemExit("DTB USB identity verification failed")
        saved = Path(work) / id_file.name
        saved.write_text(usb_id + "\n", encoding="ascii")
        candidate.replace(dtb)
        saved.replace(id_file)
    print("Mosaico USB identity saved to", id_file)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: usb_identity.py IMAGES_DIR")
    configure(Path(sys.argv[1]))

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Validate the pinned ARM64 inputs. Never copy an existing build tree."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

ROOT = Path(__file__).resolve().parents[1]
LOGICAL_ROOT = Path("/userdata/esp32s31")


def input_files():
    # The four core archives can appear in both lock files under different names.
    for name in ("archives.lock.json", "domestic-downloads.lock.json"):
        entries = json.loads((ROOT / name).read_text())
        for entry in entries.values():
            yield Path(entry["file"]).relative_to(LOGICAL_ROOT), entry["sha256"]

    extra = ROOT / "scripts/arm64-extra.sha256"
    for line in extra.read_text().splitlines():
        checksum, name = line.split(maxsplit=1)
        yield Path(name), checksum


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path)
    parser.add_argument("--copy-to", type=Path, help="New empty project directory")
    args = parser.parse_args()
    cache = args.cache.resolve(strict=True)
    required = list(input_files())
    verified = {}
    for relative, expected in required:
        if relative.is_absolute() or ".." in relative.parts:
            sys.exit(f"Invalid input path: {relative}")
        path = cache / relative
        if not path.is_file():
            continue
        if not path.resolve().is_relative_to(cache) or sha256(path) != expected:
            sys.exit(f"Invalid archive or SHA-256 mismatch: {relative}")
        verified[expected] = path

    missing = [str(p) for p, h in required if h not in verified]
    if missing:
        sys.exit("Missing offline inputs:\n" + "\n".join(missing))
    print(f"Verified {len(verified)} distinct files for {len(required)} paths.")
    if not args.copy_to:
        return
    dest = args.copy_to.resolve()
    dest.mkdir(mode=0o700, exist_ok=False)
    for relative, expected in required:
        target = dest / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(verified[expected], target)
        if sha256(target) != expected:
            sys.exit(f"Copy verification failed: {relative}")


if __name__ == "__main__":
    main()

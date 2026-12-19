# SPDX-License-Identifier: GPL-2.0-only
"""Host-side port selection and checks shared by the Mosaico scripts."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
NOR_BYTES = 16 * 1024 * 1024


def add_port(parser, variable):
    parser.add_argument(
        "--port", default=os.environ.get(variable),
        help=f"Linux serial device path. Defaults to {variable}.",
    )


def check_port(parser, path, variable):
    if not path or not path.strip():
        parser.error(f"Specify --port or set {variable}. No automatic selection.")
    device = Path(path)
    if not device.is_absolute() or not device.resolve().is_relative_to("/dev"):
        parser.error("Use an absolute serial device path under /dev")
    if not device.is_char_device():
        parser.error(f"Serial device not available: {device}")
    resolved = device.resolve()
    if not re.fullmatch(r"/dev/(?:tty[A-Za-z]+\d+|rfcomm\d+|pts/\d+)", str(resolved)):
        parser.error(f"Expected a serial port, got {device}")
    return str(device)


def uart_port():
    parser = argparse.ArgumentParser(description="Select the external UART0 adapter.")
    add_port(parser, "MOSAICO_UART_PORT")
    args = parser.parse_args()
    return check_port(parser, args.port, "MOSAICO_UART_PORT")


def sha256_arg(value):
    if not re.fullmatch("[0-9a-fA-F]{64}", value):
        raise argparse.ArgumentTypeError("Expected a 64-digit SHA-256 digest")
    return value.lower()


def flash_options(*, incremental=False):
    parser = argparse.ArgumentParser(description="Verify local files before opening the ROM download port.")
    add_port(parser, "MOSAICO_FLASH_PORT")
    parser.add_argument("--backup-dir", type=Path, required=True, help="This board's NOR backup directory")
    parser.add_argument("--backup-sha256", type=sha256_arg, required=True, help="Recorded NOR backup digest")
    parser.add_argument("--candidate-sha256", type=sha256_arg, required=True, help="Approved full image digest")
    parser.add_argument("--check-only", action="store_true", help="Check files without connecting to hardware")
    if incremental:
        parser.add_argument("--previous-candidate", type=Path, help="Required for rootfs updates")
    args = parser.parse_args()
    if not args.check_only:
        args.port = check_port(parser, args.port, "MOSAICO_FLASH_PORT")
    return args


def verify_backup(args, *, first_install=False):
    directory = args.backup_dir.resolve()
    if first_install:
        backup = directory / "factory-nor.bin.partial"
        if (directory / "factory-nor.bin").exists():
            raise SystemExit("Refusing to replace an existing factory backup")
    else:
        backup = directory / "factory-nor.bin"
        status = directory / "backup.status"
        if not status.is_file() or status.read_text().strip() != "verified":
            raise SystemExit("Expected a previously verified backup for the selected board")
    if not backup.is_file() or backup.stat().st_size != NOR_BYTES:
        raise SystemExit("Expected a complete 16 MiB NOR backup")
    if hashlib.sha256(backup.read_bytes()).hexdigest() != args.backup_sha256:
        raise SystemExit("NOR backup checksum mismatch")
    return backup


def verify_image(path, expected_hash):
    if not path.is_file() or not 0 < path.stat().st_size <= NOR_BYTES:
        raise SystemExit("Invalid flash image size")
    image = path.read_bytes()
    if hashlib.sha256(image).hexdigest() != expected_hash:
        raise SystemExit("Candidate image checksum mismatch")
    return image


def staged_candidate(args):
    checks = ROOT / "checks"
    plan = json.loads((checks / "usb-flash-plan.json").read_text())
    if plan["full_sha256"] != args.candidate_sha256:
        raise SystemExit("Flash plan and requested image do not match")
    candidate = Path(plan["directory"]).resolve()
    expected = checks.resolve() / ("usb-candidate-" + args.candidate_sha256[:12])
    if candidate != expected:
        raise SystemExit("Plan must point to the matching local candidate directory")
    manifest = json.loads((candidate / "usb-image-manifest.json").read_text())
    if manifest["s31_full_flash.bin"]["sha256"] != args.candidate_sha256:
        raise SystemExit("Manifest and requested image do not match")
    return plan, candidate, manifest


def finish_preflight(args):
    if args.check_only:
        print("Local file checks passed. No hardware connection was attempted.")
        raise SystemExit(0)
    (ROOT / "logs").mkdir(exist_ok=True)


if __name__ == "__main__":
    print(uart_port())

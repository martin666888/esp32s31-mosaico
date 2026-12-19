# SPDX-License-Identifier: GPL-2.0-only
"""Flash preflight with synthetic data. No serial device or esptool required."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = Path(__file__).resolve().parents[1]


def digest(data):
    return hashlib.sha256(data).hexdigest()


class FlashTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.tools = self.root / "scripts"
        self.tools.mkdir()
        for name in ("flash-usb-update.py", "flash-usb-single-session.py",
                     "flash-linux-single-session.py", "device_options.py"):
            shutil.copyfile(SCRIPTS / name, self.tools / name)
        # Any import of the hardware tool during a file-only test is a failure.
        (self.tools / "esptool.py").write_text("raise RuntimeError('unexpected device access')\n")
        self.backup = self.root / "backup"
        self.backup.mkdir()
        self.factory = self.backup / "factory-nor.bin"
        self.factory.write_bytes(bytes(16 * 1024 * 1024))
        (self.backup / "backup.status").write_text("verified\n")
        self.checks = self.root / "checks"
        self.checks.mkdir()
        self.plan = self.checks / "usb-flash-plan.json"
        self.offset = 0x300000
        self.part = "esp32s31-mosaico-v1.2-usb.dtb"
        data = b"test image"
        self.image = bytes(self.offset) + data
        self.candidate = self.stage(self.image)
        (self.candidate / self.part).write_bytes(data)
        self.options = [
            "--check-only", "--backup-dir", str(self.backup),
            "--backup-sha256", digest(self.factory.read_bytes()),
            "--candidate-sha256", digest(self.image),
        ]
        (self.root / "logs").mkdir()
        (self.root / "logs/build-usb.status").write_text("complete\n")
        self.write_plan()

    def stage(self, image):
        directory = self.checks / ("usb-candidate-" + digest(image)[:12])
        directory.mkdir()
        (directory / "s31_full_flash.bin").write_bytes(image)
        manifest = {
            "s31_full_flash.bin": {"sha256": digest(image)},
            self.part: {"offset": hex(self.offset), "sha256": digest(image[self.offset:])},
        }
        (directory / "usb-image-manifest.json").write_text(json.dumps(manifest))
        return directory

    def write_plan(self, offset=None):
        self.plan.write_text(json.dumps({
            "directory": str(self.candidate),
            "full_sha256": digest(self.image),
            "parts": [[self.part, self.offset if offset is None else offset]],
        }))

    def check(self, script="flash-usb-update.py", error=None):
        env = dict(os.environ, MOSAICO_FLASH_PORT="")
        result = subprocess.run([sys.executable, "-B", self.tools / script, *self.options],
                                capture_output=True, text=True, env=env)
        if error:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("No hardware", result.stdout)

    def test_file_only(self):
        self.check()
        self.check("flash-usb-single-session.py")
        self.factory.rename(self.backup / "factory-nor.bin.partial")
        images = self.root / "output-mosaico/images"
        images.mkdir(parents=True)
        (images / "s31_full_flash.bin").write_bytes(self.image)
        self.check("flash-linux-single-session.py")
        self.assertFalse(self.factory.exists())

    def test_missing_port(self):
        self.options.remove("--check-only")
        self.check(error="MOSAICO_FLASH_PORT")

    def test_bad_backup(self):
        self.options[4] = "f" * 64
        self.check(error="NOR backup checksum mismatch")

    def test_wrong_part(self):
        self.write_plan(0x500000)
        self.check(error="Wrong offset")
        self.write_plan()
        (self.candidate / self.part).write_bytes(b"wrong")
        self.check(error="checksum mismatch")

    def test_unchanged_slots(self):
        previous = self.stage(bytes(self.offset) + b"prior")
        self.options.extend(["--previous-candidate", str(previous)])
        self.check()
        unrelated = self.stage(b"!" + self.image[1:])
        self.options[-1] = str(unrelated)
        self.check(error="Unplanned flash changes")


if __name__ == "__main__":
    unittest.main()

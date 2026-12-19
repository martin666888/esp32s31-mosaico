# SPDX-License-Identifier: GPL-2.0-only
"""Offline regression tests. No serial hardware or private backup is used."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "scripts"
BOARD = ROOT / "mosaico-usb-external/board/espressif/esp32s31"
DTB = "esp32s31-mosaico-v1.2-usb.dtb"


class IdentityTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.dtb = self.folder / DTB
        self.saved = self.folder / "mosaico-usb-id.txt"
        fixture = '/dts-v1/; / { chosen { bootargs = "console=ttyS0 spidev.bufsiz=32768 g_ncm.qmult=1"; }; };'
        subprocess.run(["dtc", "-I", "dts", "-O", "dtb", "-o", self.dtb],
                       input=fixture, text=True, check=True)

    def configure(self, value):
        env = dict(os.environ, MOSAICO_USB_ID=value)
        return subprocess.run([sys.executable, BOARD / "usb_identity.py", self.folder],
                              env=env, capture_output=True, text=True)

    def arguments(self):
        return subprocess.check_output(
            ["fdtget", "-t", "s", self.dtb, "/chosen", "bootargs"], text=True
        ).split()

    def test_persist_and_replace(self):
        self.assertEqual(self.configure("").returncode, 0)
        generated = self.saved.read_text().strip()
        self.assertRegex(generated, r"^[0-9a-f]{10}$")
        first = self.arguments()
        self.assertIn("g_ncm.iSerialNumber=Mosaico" + generated, first)
        self.assertEqual(self.configure("").returncode, 0)
        self.assertEqual(self.arguments(), first)
        self.assertEqual(self.configure("a1B2c3D4e5").returncode, 0)
        tail = bytes.fromhex("a1b2c3d4e5").hex(":")
        self.assertEqual(self.arguments(), [
            "console=ttyS0", "spidev.bufsiz=32768", "g_ncm.qmult=1",
            "g_ncm.dev_addr=02:" + tail, "g_ncm.host_addr=06:" + tail,
            "g_ncm.iSerialNumber=Mosaicoa1b2c3d4e5",
        ])

    def test_bad_id_keeps_original(self):
        before = self.dtb.read_bytes()
        for invalid in ("abc", "00000000000", "zzzzzzzzzz", "a b c d e "):
            self.assertNotEqual(self.configure(invalid).returncode, 0)
        self.assertEqual(self.dtb.read_bytes(), before)
        self.assertFalse(self.saved.exists())


class PortTests(unittest.TestCase):
    def test_no_implicit_port(self):
        env = dict(os.environ, MOSAICO_UART_PORT="", MOSAICO_FLASH_PORT="")
        for name in ("device_options.py", "capture-linux-boot.py", "capture-usb-boot.py"):
            result = subprocess.run([sys.executable, SCRIPTS / name], env=env, text=True, capture_output=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn("MOSAICO_UART_PORT", result.stderr)

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux serial devices")
    def test_cli_has_priority(self):
        import pty
        master, slave = pty.openpty()
        try:
            port = os.ttyname(slave)
            env = dict(os.environ, MOSAICO_UART_PORT="/dev/null")
            command = [sys.executable, SCRIPTS / "device_options.py"]
            self.assertEqual(subprocess.run(command, env=env, capture_output=True).returncode, 2)
            value = subprocess.check_output(command + ["--port", port], env=env, text=True)
            self.assertEqual(value.strip(), port)
        finally:
            os.close(slave)
            os.close(master)


if __name__ == "__main__":
    unittest.main()

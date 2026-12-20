# ESP-Mosaico V1.2 USB SSH

2026-10-19: RK3588 and Windows USB networking, DHCP and SSH verified on hardware.

See [per-board USB settings and serial ports](docs/DEVICE.md) for current builds. The results below refer to the original test firmware.

## Connect

Connect the Mosaico Type-C port to the host with a USB data cable. Boot normally without BOOT. UART is optional for SSH and remains useful for boot diagnostics.

Board address: `192.168.7.2/30`. Host DHCP address: `192.168.7.1`. No default gateway or DNS is advertised. SSH accepts dedicated client keys; password login is disabled.

RK3588:

```sh
bash /userdata/esp32s31/scripts/ssh-mosaico.sh
```

Windows uses the local OpenSSH client with the dedicated device identity. The historical `Connect-Mosaico.cmd` launcher belongs to the private Windows workspace and is not distributed in this repository.

Exit with `exit`. The root filesystem is read-only; `/tmp` is writable RAM storage cleared on power loss.

## Verified on RK3588

- Full flash digest matched the frozen candidate.
- Linux `6.18.0-mosaico-v1.2-usb`, build #3, boots successfully.
- The RK3588 host loaded the `cdc_ncm` driver for the USB network interface.
- DHCP automatically assigns `192.168.7.1/30`; ping passes.
- Pinned host-key verification and client public-key authentication pass.
- Remote commands, temporary-file read/write and interactive `/dev/pts/0` pass.
- 65,549 random bytes returned through SSH match byte for byte.
- TCP and UDP checksum error counters remain zero after testing.
- Approximately 11.2 MiB available RAM during SSH operation.

## Verified on Windows

- Native `UsbNcm Host Device` driver loads automatically; no additional driver package was installed.
- DHCP automatically assigns `192.168.7.1/30`; ping passes.
- Windows OpenSSH verifies the pinned device host key and authenticates with its dedicated client key.
- Commands and interactive `/dev/pts/0` pass.
- 65,549 random bytes returned through SSH match byte for byte.
- The same firmware was used for both host tests.

## Firmware

Image SHA256: `3212a0c4e87a3ac50ff3e8c612841b243949c2d51cafcc4a866dbdd06b5f42df`.

| Component | NOR offset | Bytes |
| --- | --- | --- |
| SPL | `0x2000` | 38,032 |
| U-Boot FIT | `0x100000` | 259,208 |
| USB board DTB | `0x300000` | 6,067 |
| Linux XIP image | `0x500000` | 2,844,325 |
| cramfs root | `0xC00000` | 3,678,208 |

Full image: 16,261,120 bytes including erased padding; 516,096 bytes remain at the end of NOR. SPI NAND is untouched.

USB configuration: `/userdata/esp32s31/mosaico-external/`. Build: `bash /userdata/esp32s31/scripts/build-mosaico-usb.sh`. Dependencies use cache and domestic mirrors. For the historical UART-only configuration, inspect `mosaico-external/` at commit `b44d2ed`. The current board still exposes UART0.

Local evidence: `usb-image-manifest.json`, `usb-hardware-result.json`, `usb-rk-boot-20261019.txt`. Local firmware: `s31_usb_ssh_flash.bin`. The archive `mosaico-usb-config.tar.gz` excludes private host keys. Firmware contains this device's host private key and belongs with private backups.

## USB fixes

The original BSP supplies host FIFO sizes but no usable device layout. Hardware reported RX 1,024 words and EP0 TX 512 words despite only 896 total words. The ESP peripheral layout now uses RX 256, EP0 TX 64, two TX FIFOs of 128, and five of 64 words. USB enumeration then succeeds.

Descriptor DMA caused reproducible corruption of received frame bytes. The host sent a correct SSH version packet, but a byte changed on receipt. A byte-copy self-check passed. Conventional buffer DMA resolved SSH and DHCP; the binary roundtrip passed. This bring-up kernel retains a rate-limited NCM receive-copy consistency check; no mismatches were reported.

On the test host, NetworkManager excluded Ethernet devices by default. The USB connection used a per-interface exception and DHCP, with default routing and automatic DNS disabled. If the USB ID changes, check the interface with `ip -br link` and update the connection profile.

## Recovery

Keep the verified NOR backup and its SHA-256 for each board in private storage. This repository does not distribute backups or device keys.

Use the [file-only preflight](docs/DEVICE.md) with the intended image digest, backup and local candidate plan. A physical update additionally requires an explicit ROM download port.

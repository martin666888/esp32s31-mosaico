# Source and license notices · v0.1.0

The firmware is a collection of separately licensed works. This tag preserves the UART board support, build and installation scripts, changes to upstream code, dependency locks and build instructions. See [LICENSE](../LICENSE) for the project's GPL-2.0 terms. Upstream files retain their own terms and notices.

Download **[ESP-Mosaico-v0.1.0-Sources.tar](https://github.com/martin666888/esp32s31-mosaico/releases/download/v0.1.0/ESP-Mosaico-v0.1.0-Sources.tar)** alongside the firmware. It contains the project snapshot, upstream source archives, configurations and notices. Source archives generated automatically by GitHub cover the tagged repository only.

| Component | Source and notices in the bundle |
| --- | --- |
| Linux 6.18 | `inputs/archives/linux-*.tar.gz`, including COPYING and LICENSES. GPL-2.0-only with applicable exceptions and per-file terms. The board patch is in `project/mosaico-external/patches/linux/`. |
| U-Boot and SPL 2024.07 | `inputs/archives/u-boot-*.tar.gz`, including Licenses. See its GPL terms, exceptions and individual file headers. |
| OpenSBI | `inputs/archives/opensbi-*.tar.gz`, including COPYING.BSD and individual notices. |
| BusyBox 1.37.0 | `inputs/dl/busybox/`, GPL-2.0 and the bzip2-1.0.4 notice in `licenses/BusyBox/bzip2-LICENSE`. Buildroot supplies the package patches in `package/busybox/`. |
| Buildroot 2025.02 | `inputs/buildroot-source.tar`, including COPYING, package recipes, system skeleton, startup scripts and patches. |
| Espressif board integration | ESP build system files under `project/mosaico-external/` are derived from the Espressif external tree in [sources.lock.json](../sources.lock.json). Flash packaging scripts in `inputs/archives/esp-linux-bsp-*.tar.gz` retain the upstream Apache-2.0 license. |
| musl and GCC runtime | See `licenses/musl/COPYRIGHT`, `licenses/GCC/COPYING3` and `licenses/GCC/COPYING.RUNTIME` from the matching toolchain. The image contains musl loaders, libc, libatomic, libgcc and libstdc++. The accompanying libstdc++ GDB helper is supplied in source form under its own GPL terms. |

The [build guide](BUILD.md) identifies the separate host toolchain and other host dependencies. The archive excludes the cross-compiler, the Rust host toolchain, Python wheels and private device material. Use the upstream sources together with the project patch set and configuration files. The upstream Linux and U-Boot archives already contain Espressif's changes. Do not apply the reconstruction patches a second time.

This prerelease is provided without warranty. This is an independent board port. See [hardware support and limitations](VERIFICATION.md) before programming a board.

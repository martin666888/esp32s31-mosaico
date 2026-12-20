# 构建 ESP-Mosaico USB 版

[项目首页](../README.md) · [实板验证](HARDWARE.md)

仓库维护的是 Buildroot 外部树、板级补丁和构建脚本。Linux、U-Boot、OpenSBI 等上游源码按锁定版本单独准备。下面先做一次只生成配置的检查，之后再说明完整构建所需的输入。

已备好依赖的 ARM64 主机可直接使用[离线构建脚本](OFFLINE.md)。以下内容用于单独查看配置和手动构建。

## 构建目标

主线使用 28 个内核补丁，包含触摸首页、摄像头和系统启动脚本。参考固件为 32fae36cbe27，核验方法与范围见[复现记录](PARITY.md)。

## 外部树迁移

当前主线使用 `mosaico-external/`，保留 USB 版 defconfig 名称和 UART0 控制台。早期只含串口的配置可从 [b44d2ed 的历史目录](https://github.com/martin666888/esp32s31-mosaico/tree/b44d2ed/mosaico-external) 查阅。旧构建树中的绝对路径与补丁记录不会自动更新。保留有本地改动的构建树，使用空输出目录或离线脚本验证新版本。

## 1. 生成配置

在 Linux 主机执行。已验证的主机为 ARM64 RK3588。进入本项目根目录，在 `sources/buildroot` 准备 [版本清单](../sources.lock.json) 中指定的 Buildroot 2025.02 源码。主机需要可用的 C 编译器和 GNU Make。

```sh
out="$PWD/output-usb-check"
make -C sources/buildroot \
    BR2_EXTERNAL="$PWD/mosaico-external" \
    O="$out" \
    espressif_esp32s31_mosaico_v1_2_usb_defconfig

grep -E '^BR2_(RISCV_32|LINUX_KERNEL_DEFCONFIG|LINUX_KERNEL_INTREE_DTS_NAME|GLOBAL_PATCH_DIR|PACKAGE_DROPBEAR|ROOTFS_POST_BUILD_SCRIPT)=' "$out/.config"
```

这一步使用 [USB 版 defconfig](../mosaico-external/configs/espressif_esp32s31_mosaico_v1_2_usb_defconfig) 生成 `output-usb-check/.config` 文件。这个独立输出目录可以避免覆盖已有的 `output-mosaico` 配置。再次执行 defconfig 会重置所选输出目录里的配置。

检查这几个结果就可以判断选中了哪套板级配置。

| 配置项 | 预期结果与含义 |
| --- | --- |
| `BR2_RISCV_32` | `y`，目标为 32 位 RISC-V |
| `BR2_LINUX_KERNEL_DEFCONFIG` | `esp32s31_minimal`，选用内核里的基础配置 |
| `BR2_LINUX_KERNEL_INTREE_DTS_NAME` | `espressif/esp32s31-mosaico-v1.2-usb`，指定构建时要编译的设备树 |
| `BR2_GLOBAL_PATCH_DIR` | 指向统一外部树的 `patches` 目录。内核补丁见 [patches/linux](../mosaico-external/patches/linux/) |
| `BR2_PACKAGE_DROPBEAR` | `y`，在根文件系统中安装 SSH 服务 |
| `BR2_ROOTFS_POST_BUILD_SCRIPT` | 指向 [install-hmi.sh](../mosaico-external/board/espressif/esp32s31-mosaico-v1.2/install-hmi.sh)，编译并安装屏幕、触摸和摄像头应用 |

内核功能由 [linux-usb.fragment](../mosaico-external/board/espressif/esp32s31-mosaico-v1.2/linux-usb.fragment) 在基础配置上补充。板级 DTS 还要通过补丁进入内核源码树。排查硬件配置时，同时检查 [板级 DTS](../mosaico-external/board/espressif/esp32s31-mosaico-v1.2/esp32s31-mosaico-v1.2-usb.dts)、实际应用的补丁和生成的 DTB。

## 2. 准备完整构建的输入

手动构建时，现有配置与脚本使用 `/userdata/esp32s31` 下的绝对路径。完整构建沿用此路径，或先统一修改 defconfig、包定义和脚本中的路径。只改 `O=` 不会改变源码归档的位置。离线脚本通过独立挂载工作区解决路径问题，不会覆盖宿主机同名目录。

- **源码**　按 [sources.lock.json](../sources.lock.json) 核对上游提交，按 [archives.lock.json](../archives.lock.json) 核对 `archives/` 下 Linux、U-Boot、OpenSBI 和 esp-linux-bsp 的文件名和 SHA-256。Linux 与 U-Boot 的基础版本、补丁及目标源码树记录在 [重建清单](../official-patches/source-reconstruction.json)。
- **工具**　准备匹配主机架构的 RISC-V Linux musl 工具链、Buildroot 主机依赖、`device-tree-compiler`（`fdtget`、`fdtput`）和支持 ESP32-S31 的 `.venv/bin/esptool`。见 [Python 版本清单](../python-packages.lock.txt) 和 [下载清单](../domestic-downloads.lock.json)。`dl/` 是下载缓存，无法替代配置明确指定的 `file://` 归档。
- **设备身份**　使用自己的 SSH 主机密钥和登录公钥。在 `mosaico-external/board/espressif/esp32s31/rootfs_overlay/` 下准备 `etc/ssh/mosaico-host-ed25519` 和 `root/.ssh/authorized_keys`。文件权限由 [设备权限表](../mosaico-external/board/espressif/esp32s31-mosaico-v1.2/usb-permissions.txt) 指定。客户端私钥留在开发主机。USB 网卡地址与序列号在打包时自动生成。通过 [MOSAICO_USB_ID](DEVICE.md) 可为每块板指定固定编号。

## 3. 编译与打包

下面的命令沿用第一步的输出目录。完整依赖和设备身份准备好后，再从工程根目录执行。

```sh
out="$PWD/output-usb-check"
BR2_DL_DIR="$PWD/dl" ESP_ESPTOOL="$PWD/.venv/bin/esptool" \
    make -C sources/buildroot O="$out" BR2_JLEVEL=6
```

Buildroot 会根据 `.config` 准备源码、应用补丁、交叉编译并生成根文件系统。[cramfs 脚本](../mosaico-external/board/espressif/esp32s31/rootfs-cramfs.sh) 和 [镜像脚本](../mosaico-external/board/espressif/esp32s31/post-image.sh) 负责最终打包。预期完整镜像位于 `output-usb-check/images/s31_full_flash.bin`。

**验证范围**　本版已在 RK3588 隔离环境内使用新生成的密钥，从上游归档完成全量构建。新镜像尚未烧录。已有的 [构建脚本](../scripts/build-mosaico-usb.sh) 和 [候选生成脚本](../scripts/stage-usb-candidate.py) 使用 `output-mosaico`，不要与本示例的输出目录混用。

## 调试和发布

- [USB 启动脚本](../mosaico-external/board/espressif/esp32s31/rootfs_overlay/etc/init.d/mosaico-usb) 配置 `usb0`、DHCP 和 Dropbear。主机识别出网卡后，还要检查 IP 地址和 SSH 身份。连接方法见 [USB 说明](../USB-SSH-STATUS.md)。
- 查看从上电开始的日志时，使用外接 UART0，串口参数为 115200、8N1。串口监听与烧录分别指定端口，详见[设备参数](DEVICE.md)。
- 只读根文件系统会打包设备 SSH 主机私钥。请勿发布该镜像或将同一主机身份复制到多块板上。

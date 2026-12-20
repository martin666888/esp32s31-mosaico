# ESP-Mosaico Linux · v0.1.0

**UART0 串口启动版 · 预发行版**　[下载固件与烧录指南](https://github.com/martin666888/esp32s31-mosaico/releases/tag/v0.1.0) · [构建说明](docs/BUILD.md) · [硬件验证](docs/VERIFICATION.md) · [当前主线](https://github.com/martin666888/esp32s31-mosaico/tree/main)

本版本在 ESP-Mosaico V1.2 上从板载 NOR 启动 Linux，经 UART0 进入 BusyBox Shell。适用于观察启动流程、验证内存和文件系统，以及对照后续版本的板级改动。

> **仅用于受控开发环境。** UART0 直接提供免密 root Shell。屏幕保持黑屏，请使用独立的 3.3 V USB 转 TTL 串口查看输出。烧录会覆盖当前系统，操作前请完整备份本板的 NOR。

| 项目 | v0.1.0 |
| --- | --- |
| 实测硬件 | ESP-Mosaico V1.2，ESP32-S31 rev v0.0，16 MiB PSRAM，16 MiB NOR |
| 启动过程 | ROM → SPL → OpenSBI → U-Boot 2024.07 → Linux 6.18 → BusyBox |
| 内核 | RISC-V 32 位，XIP，`6.18.0-mosaico-v1.2` |
| 用户空间 | Buildroot 2025.02，BusyBox 1.37.0 |
| 文件系统 | 只读 cramfs，`/tmp` 和 `/run` 使用易失的 tmpfs |
| 调试接口 | UART0，115200 8N1，无流控 |

本版未提供 USB 网络、SSH、Wi-Fi、显示、触摸、相机或 NAND 持久化存储。需要触屏相机功能请参阅主线。

## 接线与验证

主机通过板载 USB-C 口连接 ROM 下载器。断电后将独立串口转接板接到右侧 H1 接口，转接板的电源脚保持悬空。

| 串口转接板 | ESP-Mosaico H1 |
| --- | --- |
| TX | 13 · RX0 · GPIO59 |
| RX | 15 · TX0 · GPIO58 |
| GND | 20 · GND |

下载页中的中英文 PDF 提供备份、写入、恢复和校验步骤。请先核对 [乐鑫硬件指南](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html) 中的引脚编号。只在已确认兼容且未启用安全启动和 Flash 加密的开发板上使用。

烧录完成后开启串口监听，松开 BOOT，关机后按 POWER 正常开机。进入 Shell 后执行以下命令。

```sh
uname -r
cat /etc/os-release
mount
```

串口应显示 `6.18.0-mosaico-v1.2`、Buildroot 2025.02 和只读根文件系统。历史日志摘录见发布附件 `BOOT-LOG.txt`。

## 源码与版本记录

2026 年 10 月 19 日首次实机启动时，项目尚未建立 Git 历史。此标签根据当时保留的板级源码、依赖清单和配置恢复。发布的二进制文件为当时完成上电验证的原始镜像。

- [UART 板级配置](mosaico-external/configs/espressif_esp32s31_mosaico_v1_2_uart_defconfig) 选择启动组件、内核和根文件系统。
- [内核补丁](mosaico-external/patches/linux/0001-add-mosaico-v1.2-uart-board.patch) 添加板级设备树并注册 DTB 构建目标。
- [构建脚本](scripts/clean-build.sh) 校验依赖并在隔离目录中生成完整 NOR 镜像。
- [第三方组件](docs/NOTICES.md) 列出源码、许可文件和依赖版本。固件对应的上游源码随 Release 提供。

## English

UART-only bring-up for the ESP-Mosaico V1.2. The board boots Linux 6.18 from NOR into a BusyBox shell. The display stays off. Use a separate **3.3 V UART adapter at 115200 8N1** and keep the adapter supply disconnected. The USB-C port is used for ROM flashing. Anyone with serial access gets an **unauthenticated root shell**. Back up the entire NOR first. See page 2 of the [flash guide](https://github.com/martin666888/esp32s31-mosaico/releases/download/v0.1.0/ESP-Mosaico-v0.1.0-Flash-Guide.pdf) for instructions.

This historical prerelease ships the original board-tested image. The source snapshot was reconstructed from the saved UART build inputs. See [build instructions](docs/BUILD.md), [verification](docs/VERIFICATION.md) and [third-party notices](docs/NOTICES.md).

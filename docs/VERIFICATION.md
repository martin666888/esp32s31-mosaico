# v0.1.0 · UART 启动验证

[项目首页](../README.md) · [构建说明](BUILD.md) · [源码与许可](NOTICES.md)

## 实机记录

2026 年 10 月 19 日在 ESP-Mosaico V1.2 上将完整镜像从偏移 `0x0` 写入 16 MiB NOR，并完成写入校验。松开 BOOT 后重新上电，串口记录覆盖 ROM、SPL、OpenSBI、U-Boot、Linux 和用户空间。原始镜像共 **16,080,896 字节**。

| 实机检查 | 观察结果 |
| --- | --- |
| 内核 | `6.18.0-mosaico-v1.2`，RV32，XIP |
| 板型 | `Espressif ESP-Mosaico V1.2 (UART bring-up)` |
| 根文件系统 | `mtd:rootfs` 挂载为只读 cramfs |
| 临时文件 | 在 `/tmp` 写入、读回 `mosaico-linux-ok` 后删除 |
| 终端 | UART0 可执行 Shell 命令，`/etc/os-release` 标识为 Buildroot 2025.02 |

[串口摘录](https://github.com/martin666888/esp32s31-mosaico/releases/download/v0.1.0/BOOT-LOG.txt) 仅保留相关行，去除 NUL 字节。U-Boot 在 `0x2f030000` 报告 FDT 内存区域保留失败，Linux 在 `0x50000000` 报告 System RAM 资源注册失败。该次启动仍进入了 Shell。两条告警原因尚未查明，未验证长期稳定性。

## 源码恢复和独立构建

首启时没有对应的 Git 提交。以首个公开提交 `a9fd45c` 中的 UART 外部树为基础，恢复首启归档中的设备树。核对了 22 个外部树文件和 4 份依赖清单。Buildroot、Linux、U-Boot、OpenSBI 和 esp-linux-bsp 的源码树摘要与锁定版本相符。

独立构建在空目录内运行，使用已校验的源码归档、预编译交叉工具链和主机依赖，未复用旧版编译输出。两个镜像的 SHA-256 如下。

| 镜像 | SHA-256 |
| --- | --- |
| 发布附件，原始实机版 | `0ae30a4358ec4c86db7a1a1f1155b44c1b39ecd6199885164c878518d649429c` |
| 独立构建，仅离线验证 | `4eea25355fbd0d99fecd2fd46a369b08ef4fce46b1c008b47ff45065a24d8623` |

| 项目 | 比对结果 |
| --- | --- |
| Buildroot 和 Linux 最终配置 | 完全一致 |
| OpenSBI、板级 DTB、U-Boot 控制 DTB | 完全一致 |
| SPL 和 U-Boot | 差异限于编译时间、FIT 时间和由此变化的校验字段 |
| XIP 内核 | 在独立副本上按[历史构建元数据](reference-kbuild.mk)重编后，镜像与实机版逐字节一致 |
| 根文件系统 | 含根目录共 371 项，路径、权限、属主和链接一致。文件内容仅 BusyBox 的编译时间字符串不同 |

验证时单独保留了正常构建的输出。历史元数据仅用于核对内核，未改写发布镜像。此轮没有重新烧录或上电测试。

## English

The downloadable binary was tested on physical ESP-Mosaico V1.2 hardware on 19 October 2026. It reached a UART shell and passed a temporary file write/read check. Both memory warnings remain open. Serial output can include NUL bytes.

A separate clean build used the pinned inputs. Buildroot and kernel configurations, OpenSBI and both device trees matched. SPL and U-Boot differed in timestamps and derived checksums. A separate kernel rebuild with the original version and time metadata matched the archived XIP image. Root filesystem contents differed only in the BusyBox timestamp. The independent build was not flashed.

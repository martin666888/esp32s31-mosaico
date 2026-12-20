# ![Linux on ESP-Mosaico · ESP32-S31 开发板与翻转摄像头](docs/images/mosaico.gif)

**在 16 MiB PSRAM 的 ESP32-S31 上运行 Linux 6.18。** 本项目基于乐鑫的 [Buildroot 外部树](https://github.com/espressif/esp-buildroot-external) 适配 ESP-Mosaico V1.2，提供 Buildroot 板级配置、设备树、内核补丁和调试工具。

此前的实板验证固件（镜像 SHA-256 前缀 `32fae36cbe27`）支持 DVP 摄像头实时预览和触屏交互。点击卡通角色可触发眨眼动画，点击角色手中的相机或底栏相机图标可进入取景界面。点击取景画面返回首页。

正常启动后，USB-C 提供 CDC-NCM 网卡。SSH 默认关闭。需要远程登录时，通过 UART0 执行 `mosaico-ssh enable`，粘贴自己的登录公钥并核对主机指纹。重启后需重新授权。

[离线构建](docs/OFFLINE.md) · [构建指南](docs/BUILD.md) · [实板验证](docs/HARDWARE.md) · [USB 网络与 SSH](USB-SSH-STATUS.md) · [上游提案](https://github.com/espressif/linux/pull/5)

> **验证范围**　上图为三维演示。触屏和取景的实测记录来自参考镜像。v0.2.0 已在 ESP-Mosaico V1.2 上完成烧录、USB 网络通信和 SSH 公钥登录验证。

## 在实板上运行

| 子系统 | 实现与验证结果 |
| --- | --- |
| 启动与存储 | 片内 ROM 经 SPL、OpenSBI、U-Boot 启动 RV32 XIP 内核。16 MiB NOR 用于存放启动组件、内核和只读 cramfs。`/run` 为临时文件系统，断电清空 |
| 开发与调试 | UART0 提供早期启动日志和 Shell。USB CDC-NCM 提供网络，板端提供 DHCP 服务，按需启动 Dropbear，仅支持公钥登录 |
| 触摸与显示 | CST9220 通过 I²C 上报触摸。CO5300 屏幕分辨率为 480 × 480，通过 40 MHz 四线 SPI 传输 RGB565 像素 |
| 相机 | SC101IOT 通过 DVP 采集 640 × 480 图像。旋转后以 360 × 480 显示，保留完整 4:3 视野 |
| 音频 | I²S0、DMA 和 ES8311 已在独立测试中完成 16 kHz PCM 扬声器播放 |

## 固件实测

**USB 枚举（A/B 对照固件，内核 `122cae9e`）**　ESP32-S31 的 DWC2 控制器共有 896 个 32 位字的 FIFO 空间。驱动默认将接收 FIFO 设为 2,048 字，超出硬件总容量。与 A 版相比，B 版仅调整了设备树中的三项 FIFO 参数。10 条参数告警全部消失，连续 6 次冷启动均成功枚举 CDC-NCM 网卡。相关修改已提交至乐鑫仓库，见 [espressif/linux#5](https://github.com/espressif/linux/pull/5)。网络传输在启用 Buffer DMA 的 C 版固件上验证。

**显示撕裂（固件 `249f86fa24fc`）**　关闭相机采集后，移动条纹仍能复现画面断层。改用共享映射缓冲区，每帧只提交一次 SPI 消息，送屏耗时 P95 从 **38.47 ms 降至 29.27 ms**。启用屏幕 TE 同步后，实板复测未再出现画面断层。快速移动时仍可观察到卷帘快门形变。[测试条件与限制](docs/HARDWARE.md)

## 开始

- **查看应用**　[启动画面](apps/mosaico-boot-splash.c) · [触摸首页](apps/mosaico-character.c) · [底栏](apps/mosaico-dock.h) · [相机预览](apps/mosaico-camera-probe.c)
- **临时 SSH**　[使用串口授权并登录](USB-SSH-STATUS.md)。正常启动后，开发板地址为 `192.168.7.2`，主机通过 DHCP 获取 `192.168.7.1`。
- **准备构建**　在 ARM64 主机上按[离线构建指南](docs/OFFLINE.md)核验归档并生成镜像。手动配置步骤见[构建指南](docs/BUILD.md)。
- **查看板级适配**　从 [USB 版 defconfig](mosaico-external/configs/espressif_esp32s31_mosaico_v1_2_usb_defconfig) 进入 [板级设备树和内核配置](mosaico-external/board/espressif/esp32s31-mosaico-v1.2/)，再看 [按顺序应用的 Linux 补丁](mosaico-external/patches/linux/)。

## 后续计划

1. 适配板载 128 MiB SPI NAND，验证 MTD、UBI 和 UBIFS。
2. 支持相机拍照及照片存储。

## 关于项目

本项目基于乐鑫公开源码，由个人独立维护，用于学习嵌入式 Linux 驱动开发与板级验证。

原创脚本、配置改动和文档采用 [GPL-2.0-only](LICENSE)。各文件已有的 SPDX 标识和上游许可优先。乐鑫外部树采用的版本未附根许可证，继承内容不另行授权。依赖来源见 [版本清单](sources.lock.json)。

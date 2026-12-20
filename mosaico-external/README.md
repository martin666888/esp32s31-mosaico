# ESP-Mosaico V1.2 · Buildroot 外部树

此目录基于乐鑫的 [esp-buildroot-external](https://github.com/espressif/esp-buildroot-external)，适配 ESP32-S31 和 ESP-Mosaico V1.2。源版本见[锁定清单](../sources.lock.json)。

- [defconfig](configs/espressif_esp32s31_mosaico_v1_2_usb_defconfig) 选择内核、根文件系统和 USB 版设备树，同时保留 UART0 控制台。
- [board](board/espressif/esp32s31-mosaico-v1.2/) 保存设备树、内核配置片段和应用安装脚本。
- [patches/linux](patches/linux/) 按编号将板级改动应用到锁定的 Linux 源码。0001 为后续补丁提供初始设备树。
- [package](package/) 提供交叉链接器和镜像打包工具的集成规则。

详见[构建指南](../docs/BUILD.md)及[离线构建](../docs/OFFLINE.md)。旧版仅含 UART 的配置保存在 Git 历史中。

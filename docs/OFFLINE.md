# ESP-Mosaico 离线构建

[项目首页](../README.md) · [构建原理与配置](BUILD.md) · [核验记录](PARITY.md)

在准备好依赖归档的 Linux ARM64 主机上，用下面的命令从空目录构建触摸相机版。构建不需要连接开发板，也不会操作串口或 Flash。

## 使用方法

已验证的主机环境为 Ubuntu 24.04.5 ARM64、Python 3.12、Bubblewrap 0.9。需要可运行 `bwrap` 的普通用户环境、`python3-venv`、`rsync`、`device-tree-compiler`（`fdtget`、`fdtput`）和 Buildroot 主机编译依赖。当前的工具链和 Python 依赖清单限定了主机架构和 Python 版本。

USB 编号默认自动生成。需要固定编号时，在构建前设置 [MOSAICO_USB_ID](DEVICE.md)。

解压源码，进入包含 `README.md` 的目录。将 `cache` 指向准备好的依赖目录。`work` 必须是尚不存在的目录，脚本会创建它。

```sh
cache="$HOME/mosaico-inputs"
work="$HOME/mosaico-build"
python3 -I scripts/prepare-archives.py "$cache"
bash scripts/clean-build.sh "$cache" "$work"
```

第一条 Python 命令只检查文件，不会联网。正式构建也会自动检查。依赖缺失、校验失败或工作目录已存在时，脚本会退出。每次重新构建都使用新的工作目录。

**磁盘和内存。** 完整磁盘构建建议预留 15 GiB 可用空间和 35 万个文件节点，可用 `df -h`、`df -i` 查看。若磁盘有空间但文件节点不足，且系统有至少 11 GiB 可用内存，可在最后一条命令末尾加上 `--ram-build`。该选项把 Linux、Rust 和 maturin 的中间目录放入临时内存盘，进程退出后这些目录不会保留。配置、镜像和日志仍写入磁盘。

## 依赖目录

```text
mosaico-inputs/
├── buildroot-source.tar
├── archives/   Linux、U-Boot、OpenSBI、esp-linux-bsp
├── dl/         交叉工具链、BusyBox、Dropbear、主机工具及其他源码
└── python/     22 份 Python 依赖包，含 esptool 源码
```

- **Buildroot**　从 [版本清单](../sources.lock.json) 指定的 Git 提交导出。下方命令假定 `/path/to/buildroot` 为已获取的 Buildroot 仓库，目标归档目录已存在。
- **核心源码**　将 [archives.lock.json](../archives.lock.json) 中的四份归档放入 `archives/`。Linux 和 U-Boot 使用重建归档，版本和补丁见 [重建记录](../official-patches/source-reconstruction.json)。相同版本号的其他压缩包可能具有不同的摘要。
- **下载缓存**　按 [下载清单](../domestic-downloads.lock.json) 保留 `dl/` 内的子目录。四份核心源码在两个清单中都有记录，同一 SHA-256 只需准备一份，脚本会在新工作区补齐对应文件。`queue.h` 为单独的源码头文件。
- **其他输入**　[补充清单](../scripts/arm64-extra.sha256) 记录 Buildroot 归档、Dropbear 源码和 Python 包的摘要。Python 依赖版本见 [python-packages.lock.txt](../python-packages.lock.txt)。若主机已有这些文件，可直接使用本地副本。

```sh
git -C /path/to/buildroot archive --format=tar \
    aa2d7ca53f704af901f6c33c13e4bb1591886700 > "$cache/buildroot-source.tar"
```

仓库不包含依赖归档。发行版配套源码包提供部分依赖，仍需补齐主机工具等其余文件。当前清单共 91 个路径，按摘要去重后共 87 个文件。检查器会逐项列出缺失文件，并拒绝摘要不符的文件。

## 构建过程

1. 将已核验的依赖和板级源码复制到新目录，排除旧版的密钥和授权目录。构建期间不生成 SSH 密钥。
2. 用 Bubblewrap 将新工作区映射为 `/userdata/esp32s31`，使原有 Buildroot 配置中的绝对路径指向新目录。构建进程使用独立网络命名空间、空的用户目录和新的 Python 环境。
3. 先离线安装固定版本的 setuptools、wheel 和 packaging，再安装 esptool 及其余依赖。使用乐鑫发布的交叉工具链归档，不调用旧工作区的工具链。
4. 生成 USB 版配置，由 Buildroot 编译启动程序、内核和用户空间，调用板级脚本安装界面，最终生成完整的 NOR 镜像。
5. 检查内核补丁数、关键配置、镜像布局、OpenSBI 载荷、开机入口和 8 项应用文件。应用摘要针对本版源码和工具链。如果修改了应用，先定位变化并重新验证，再更新参考清单。

## 查看结果

| 工作目录内的路径 | 用途 |
| --- | --- |
| `logs/build.log` | 编译和校验日志 |
| `logs/exit` | 完成后生成的退出码，0 表示本次检查通过 |
| `logs/linux.config`、`logs/linux-patches.txt` | 最终内核配置和实际应用的补丁 |
| `logs/mosaico-usb-id.txt` | 本轮 USB 设备编号，重新构建时可指定同一编号 |
| `logs/images.sha256` | 本次构建输出的 SHA-256 |
| `project/output-mosaico/images/s31_full_flash.bin` | 从 NOR 地址 `0x0` 写入的完整镜像 |


在宿主机查看文件时使用 `"$work/project"`，不要将日志中的沙箱路径当作宿主机上的工程目录。烧录脚本需要本地候选计划和独立端口，详见[设备参数](DEVICE.md)。不要上传整个工作目录、SSH 密钥或含密钥的镜像。

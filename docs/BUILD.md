# 在 Linux ARM64 上构建 UART 固件

[项目首页](../README.md) · [核验记录](VERIFICATION.md) · [许可与源码](NOTICES.md)

## 1. 准备输入

验证环境为 Ubuntu 24.04 ARM64、Python 3.12、Bubblewrap 0.9。需要可运行 `bwrap` 的普通用户、Buildroot 主机依赖、`python3-venv`、`rsync`、`device-tree-compiler` 和充足的磁盘及 inode 空间。脚本不会操作开发板。

下载 [v0.1.0](https://github.com/martin666888/esp32s31-mosaico/releases/tag/v0.1.0) 下的 `ESP-Mosaico-v0.1.0-Sources.tar` 和 `SHA256SUMS`，在新目录中校验并解包。

```bash
grep '  ESP-Mosaico-v0.1.0-Sources.tar$' SHA256SUMS | sha256sum -c -
tar -xf ESP-Mosaico-v0.1.0-Sources.tar
cd ESP-Mosaico-v0.1.0
sha256sum -c SOURCE-SHA256SUMS
cache="$PWD/inputs"
cd project
```

归档包含本标签的代码、Buildroot、Linux、OpenSBI、U-Boot、esp-linux-bsp、BusyBox 源码及配置。GitHub 自动生成的 Source code 压缩包仅含本标签代码。主机工具等其他依赖需另行准备，归档本身不能完成全离线安装。

| 路径 | 内容与来源 |
| --- | --- |
| `inputs/buildroot-source.tar` | Buildroot 2025.02，已提供 |
| `inputs/archives/` | 已提供四个核心归档，文件名与摘要见 [archives.lock.json](../archives.lock.json) |
| `inputs/dl/` | 已提供 BusyBox。其余路径见 [domestic-downloads.lock.json](../domestic-downloads.lock.json)，去掉路径前缀 `/userdata/esp32s31/` 后放入 `inputs/` |
| `inputs/python/` | Python 3.12 ARM64 依赖包，版本见 [Python 清单](../python-packages.lock.txt)，精确文件名与校验值见 [补充清单](../scripts/arm64-extra.sha256) |

## 2. 补齐主机依赖

可从已有 Buildroot 下载缓存复制**相同摘要**的归档，或使用 [Buildroot 源码镜像](https://mirrors.nju.edu.cn/buildroot/) 按包目录查找。清单中 `existing-cache` 仅表示导出时已在缓存中。四个核心归档在两个清单中都有记录，相同摘要的文件只需一份。

- [乐鑫 ARM64 交叉工具链](https://dl.espressif.cn/dl/toolchains/preview/riscv64/14.1.1_20260922/riscv64-esp-linux-musl-14.1.1_20260922-aarch64-linux-gnu.tar.xz) 放入 `inputs/dl/toolchain-external-custom/`。目标为 RV32IMAC、ILP32。
- Rust、Python 主机源码按下载清单中的 URL 和摘要准备。Python 包可按补充清单在对应的 PyPI 发行版文件中查找。相同版本的 wheel 和源码包可能具有不同摘要。
- 在构建主机执行以下检查，按输出补齐缺少的文件。检查器不会联网，不会自动下载，也不会接受摘要不符的替代文件。

```bash
python3 -I scripts/prepare-archives.py "$cache"
```

## 3. 从空目录构建

```bash
work="$HOME/mosaico-v010-build"
bash scripts/clean-build.sh "$cache" "$work"
cat "$work/logs/images.sha256"
```

`work` 必须是尚不存在的目录。脚本重新校验并复制输入，将新目录隔离映射到 BSP 中的固定路径 `/userdata/esp32s31`。构建过程禁用网络和编译缓存。已有的构建输出、私钥和板卡备份不会挂载进工作区。

隔离环境先根据 `espressif_esp32s31_mosaico_v1_2_uart_defconfig` 生成 Buildroot 配置，再编译并打包。Linux 解包后应用板级补丁。修改设备树时同步更新补丁中的 DTS。使用本归档时无需再次应用 `official-patches/` 下的差异文件。

最终镜像位于 `$work/project/output-mosaico/images/s31_full_flash.bin`。完整日志位于 `$work/logs/build.log`。默认使用当前时间和编译主机信息，生成的镜像摘要通常与历史实机镜像不同。

## English

Extract the companion source bundle and check its internal manifest as shown above. Supply the remaining ARM64 host dependencies in `inputs/dl/` and `inputs/python/` using the locked paths and SHA-256 values. Run the checker, then the clean build from `project/` on AArch64 Linux with Python 3.12. The build creates a fresh directory, isolates the BSP path with Bubblewrap, disables networking, and never flashes a board. New timestamps and build metadata can change the result. See [verification](VERIFICATION.md) for the comparison with the original.

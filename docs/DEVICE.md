# USB 设备身份与串口选择

[构建指南](BUILD.md) · [离线构建](OFFLINE.md) · [USB 网络与 SSH](../USB-SSH-STATUS.md)

## 每块板使用独立的 USB 身份

打包时，[脚本](../mosaico-external/board/espressif/esp32s31/usb_identity.py) 将两端的 CDC-NCM 网卡地址和 USB 序列号写入输出目录的 DTB。开发主机需要安装 `device-tree-compiler`，提供 `fdtget` 和 `fdtput`。

默认首次打包自动生成 10 位十六进制编号，保存在 `images/mosaico-usb-id.txt`。同一输出目录再次打包会沿用该编号。离线构建还会在 `$work/logs/mosaico-usb-id.txt` 留一份记录。

若要在全新构建中保留网络接口身份，可在执行构建命令前指定编号。以下为示例，多块板应分别配置。

```sh
export MOSAICO_USB_ID=123456789a
```

脚本将编号转成五个字节，设备端 MAC 首字节为 `02`，主机端为 `06`。USB 序列号由 `Mosaico` 和小写编号组成。更换编号后，主机可能创建新的网卡，需要按实际接口更新 NetworkManager 配置。原先根据旧 MAC 绑定的连接不会自动迁移。

USB 编号和 SSH 主机密钥相互独立。即使 USB 编号不变，重新上电后也需通过 UART0 重新授权并核对新指纹。不同 USB 编号无法消除多块板使用同一默认 IP 网段时的路由冲突。

## UART0 与 ROM 下载口

在 Linux 主机上运行 `ls -l /dev/serial/by-id/`，分别确认外接 UART0 适配器和进入下载模式后的原生 USB 口。两者用途不同。传给脚本的参数优先于环境变量，未指定时脚本会退出。

| 脚本 | 使用的端口 |
| --- | --- |
| `console-mosaico.sh`、`capture-linux-boot.py`、`capture-usb-boot.py` | `--port` 或 `MOSAICO_UART_PORT`，外接 UART0，115200 8N1 |
| `flash-linux-single-session.py`、`flash-usb-single-session.py`、`flash-usb-update.py` | `--port` 或 `MOSAICO_FLASH_PORT`，ROM 下载口 |

```sh
# 使用已确认的实际路径替换示例中的占位名称。
export MOSAICO_UART_PORT=/dev/serial/by-id/YOUR_UART_ADAPTER
bash scripts/console-mosaico.sh
```

普通交互使用 `console-mosaico.sh`。两个采集脚本识别到 Shell 提示符后会自动发送诊断命令。端口校验只检查设备路径，无法判断线缆实际接到了哪块板。

## 烧录前只检查文件

三个烧录脚本均要求显式指定 `--backup-dir`、`--backup-sha256` 和 `--candidate-sha256`。摘要均为事先记录的 64 位十六进制 SHA-256。请使用目标板自身的完整 16 MiB NOR 备份。`--check-only` 只检查本地文件，不打开串口。

- 首次安装脚本检查 `factory-nor.bin.partial`，实际写入前还会把它与原板核对。检查模式不会重命名备份。
- USB 全量和增量脚本检查 `factory-nor.bin`、`backup.status`（内容为 `verified`）、`checks/usb-flash-plan.json` 及其对应的候选目录。根文件系统增量更新还需 `--previous-candidate`，指向此前已验证的完整候选目录。
- 候选生成及烧录脚本以自身所在工程为基准，从 `output-mosaico`、`logs`、`checks` 读取文件。离线输出目录与源码目录分离，不要混用其他工程的烧录计划。

```sh
# 适用于已生成候选计划并配置了下列变量的工程。
python3 scripts/flash-usb-update.py --check-only \
  --backup-dir "$BACKUP_DIR" --backup-sha256 "$BACKUP_SHA256" \
  --candidate-sha256 "$CANDIDATE_SHA256" --previous-candidate "$PREVIOUS_CANDIDATE"
```

## 离线测试

```sh
python3 -B -m unittest discover -s scripts/tests -v
```

测试使用临时设备树、虚拟串口和模拟文件，不需要连接开发板。

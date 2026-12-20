# ESP-Mosaico V1.2 · USB 网络与临时 SSH

[项目首页](README.md) · [端口选择](docs/DEVICE.md)

只使用屏幕和相机，可以跳过这一节。也可以继续用 UART0 操作 Linux。

板载 USB-C 和外接转串口模块先都接好。以下操作需要两个终端。**终端 A** 是 Linux 主机上的普通终端，**终端 B** 是马赛克的 UART0 串口终端。看到 `~ #` 时，输入的命令在马赛克上执行。

打开终端 B 前，先用 `ls -l /dev/serial/by-id/` 确认外接 USB 转串口模块的端口。串口参数为 115200、8N1、无流控。下例使用已安装 pySerial 的 Python 环境。

```bash
python3 -m serial.tools.miniterm --eol LF /dev/ttyACM0 115200
```

**1. 终端 A · 连接马赛克的 USB 网卡**

马赛克正常开机后，板载 USB-C 会从下载口切换成 CDC-NCM 网卡。板端地址为 `192.168.7.2`，主机端应为 `192.168.7.1/30`。这一步先让两端能互相通信，暂时不用配置 SSH 密钥。

**找到 USB 网卡**

```bash
ip -br addr
```

我在 RK3588 上第一次查看时，USB 网卡已经出现，但状态是 `DOWN`，右侧也没有 IP 地址。以下网卡名为示例，请把 `IFACE` 换成自己主机上的实际名称，后面的命令在同一个终端执行。

```text
enx06aabbccddee  DOWN
```

```bash
IFACE=enx06aabbccddee
readlink -f "/sys/class/net/$IFACE/device/driver"
ip -br link show dev "$IFACE"
```

驱动路径应以 `/cdc_ncm` 结尾。如果有多块同类网卡，可先给马赛克关机，再正常开机，对照哪块网卡消失又出现。若没有新网卡，检查 USB-C 数据线，并确认开机时没有按住 BOOT。

**网卡显示 `DOWN` 时**

如果已经显示 `UP`，跳过下面两行。

```bash
sudo ip link set dev "$IFACE" up
ip -br link show dev "$IFACE"
```

正常情况下可看到 `UP` 和 `LOWER_UP`，说明网卡已启用，USB 链路也已建立。若仍然显示 `NO-CARRIER`，先检查接线和开发板的启动状态。

**检查主机是否拿到了 IP 地址**

```bash
ip -4 -br addr show dev "$IFACE"
```

若已显示 `192.168.7.1/30`，直接检查路由和连通性。启用网卡只会把接口打开，主机还需要通过 DHCP 获取地址，或手动设置地址。

我这台 RK3588 上，`nmcli device status` 显示这块网卡为 `unmanaged`，NetworkManager 没有接管它。若网卡已启用但没有 IPv4 地址，且其他网卡没有使用 `192.168.7.0/30` 网段，可以临时给 USB 网卡设置地址。

```bash
sudo ip addr add 192.168.7.1/30 dev "$IFACE"
ip -4 -br addr show dev "$IFACE"
```

这条命令只给主机的 USB 网卡添加地址，无需设置默认网关。拔插数据线或重启后，地址可能丢失。再次连接时先检查，不要重复添加。若其他网卡已使用相同网段，先解决地址冲突。

**检查路由和连通性**

```bash
ip route get 192.168.7.2
ping -c 3 192.168.7.2
```

下面是路由示例。请核对 `dev` 后的 USB 网卡名和 `src` 后的主机地址。

```text
192.168.7.2 dev enx06aabbccddee src 192.168.7.1
```

如果路由仍指向 Wi-Fi，先核对 USB 网卡名和 IPv4 地址。确认收到来自 `192.168.7.2` 的回复后，再进行下一步。

**2. 终端 A · 准备自己的 SSH 公钥**

如果已有专用于这块板的 Ed25519 密钥，直接查看公钥即可。首次使用时执行以下命令，按提示设置私钥口令。若提示文件已存在，请勿覆盖原有密钥。

```bash
mkdir -p ~/.ssh
ssh-keygen -t ed25519 -f ~/.ssh/mosaico -C mosaico
```

```bash
cat ~/.ssh/mosaico.pub
```

复制以 `ssh-ed25519` 开头的整行内容。**只复制 `mosaico.pub` 中的公钥。`mosaico` 是私钥，留在主机上。**

**3. 终端 B · 在马赛克上授权**

如果已经退出串口监听，请先在主机上重新打开外接串口，按一下回车，看到 `~ #` 后执行以下命令。

```sh
mosaico-ssh enable
```

看到下面的提示后，粘贴刚才复制的公钥并按回车。

```text
Paste one OpenSSH Ed25519 public key (.pub), then press Enter:
```

首次启用时，马赛克会生成本次开机使用的主机密钥。终端会显示登录地址和指纹，保留这个窗口，下一步需要核对。

```text
SSH enabled: root@192.168.7.2
Fingerprint: SHA256:…
```

**4. 终端 A · 登录马赛克**

```bash
ssh -i ~/.ssh/mosaico -o IdentitiesOnly=yes -o StrictHostKeyChecking=ask -o FingerprintHash=sha256 -o UserKnownHostsFile="$HOME/.ssh/mosaico_known_hosts" root@192.168.7.2
```

第一次连接时，对照终端 B 显示的 `SHA256` 指纹。两边完全一致再输入 `yes`。如果设置了私钥口令，按提示输入。连接成功后执行 `uname -r`，应看到 `6.18.0-mosaico-v1.2-usb`。输入 `exit` 返回主机。

**5. 终端 B · 查看状态或关闭 SSH**

```sh
mosaico-ssh status
```

执行下面的命令会停止接收新连接并清除授权。已经登录的会话请分别执行 `exit` 退出。

```sh
mosaico-ssh disable
```

**重新上电后怎么连接？**

电脑上的密钥可以继续使用。马赛克把主机密钥和授权公钥保存在 `/run`，重启后 SSH 默认关闭。先用终端 A 查看原来的 `~/.ssh/mosaico.pub`，再用终端 B 重新执行 `mosaico-ssh enable` 并粘贴公钥。

重新上电后，马赛克的主机指纹会变化。若终端 A 显示 `REMOTE HOST IDENTIFICATION HAS CHANGED!`，先在终端 B 执行 `mosaico-ssh status`，确认连接的是刚重新上电的这块板，核对新指纹。若不一致，停止连接。确认无误后，在终端 A 移除这块板的旧记录，再按第 4 步登录并复核指纹。

```bash
ssh-keygen -f "$HOME/.ssh/mosaico_known_hosts" -R 192.168.7.2
```

同一次开机中关闭再启用 SSH 时，主机指纹保持不变。

## 使用仓库中的连接脚本

先按上面的步骤核对指纹。之后在仓库根目录执行下列命令，分别用于登录和检查远程命令、临时目录读写及交互终端。

```bash
bash scripts/ssh-mosaico.sh
```

退出登录后再执行检查。

```bash
bash scripts/verify-rk-usb-ssh.sh
```

脚本默认使用 `~/.ssh/mosaico` 和 `~/.ssh/mosaico_known_hosts`。如需指定其他文件，分别设置 `MOSAICO_SSH_KEY` 和 `MOSAICO_KNOWN_HOSTS`。

## 运行时文件

`/root/.ssh` 指向 `/run/mosaico-ssh`。Dropbear 从这里读取 `authorized_keys`。主机密钥 `host_key` 由开发板在本次开机第一次启用 SSH 时生成。两个文件均在内存中，关闭 SSH 时撤销公钥，重启后清空整个目录。只读的根文件系统不需要重新挂载。

<details>
<summary>2026-10-19 · 早期 USB 固件实测记录（使用预置密钥）</summary>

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



## USB fixes

The original BSP supplies host FIFO sizes but no usable device layout. Hardware reported RX 1,024 words and EP0 TX 512 words despite only 896 total words. The ESP peripheral layout now uses RX 256, EP0 TX 64, two TX FIFOs of 128, and five of 64 words. USB enumeration then succeeds.

Descriptor DMA caused reproducible corruption of received frame bytes. The host sent a correct SSH version packet, but a byte changed on receipt. A byte-copy self-check passed. Conventional buffer DMA resolved SSH and DHCP; the binary roundtrip passed. This bring-up kernel retains a rate-limited NCM receive-copy consistency check; no mismatches were reported.

On the test host, NetworkManager excluded Ethernet devices by default. The USB connection used a per-interface exception and DHCP, with default routing and automatic DNS disabled. If the USB ID changes, check the interface with `ip -br link` and update the connection profile.

## Recovery

Keep the verified NOR backup and its SHA-256 for each board in private storage. This repository does not distribute backups or device keys.

Use the [file-only preflight](docs/DEVICE.md) with the intended image digest, backup and local candidate plan. A physical update additionally requires an explicit ROM download port.

</details>

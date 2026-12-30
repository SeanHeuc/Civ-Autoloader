# Civ-Autoloader

[English](README.md) | **简体中文** | [开发者指南](readme_dev.zh-CN.md)

![Civ-Autoloader 第二阶段完成](docs/images/stage-two-finished.jpg)

Switch 2 上的 **Civilization VII** 自动加载器。一台主机加入游戏的本地无线（LDN）大厅，写入一个存档；下一次 **Load Game** 时，这个存档会自动启动kaiHEN。

```text
阶段 1 — 安装（一次性）
  ESP32 板 / Switch 1 NRO / Linux
    -> LDN 大厅 -> chat payload -> userland exploit
    -> UDP :9027 -> 存档模板 + 安装器
    -> 覆盖存档

阶段 2 — 自动加载（每次 Load Game）
  Civ VII -> Load Game -> userland -> FS exploit
    -> 准备 kaiHEN -> 启动 kaiHEN
    -> 在 Switch 1 或 Switch 2 游戏上按住 R 打开 hbmenu
```

> [!WARNING]
> CivSwitchFS 利用的是共享文件系统服务，存在小概率变砖风险。运行前请阅读 [`BRICK_RISKS.md`](BRICK_RISKS.md)，尤其是 `STATE IS UNSAFE` 和 `STATE IS UNKNOWN` 时的硬重启说明。

## 支持的安装方式

| 入口 | 主机 | 状态 |
|---|---|---|
| **ESP32 系列** | ESP32-S3/C3/C6/C2、ESP32-S2 或经典 ESP32 板（4 MB 以上 flash） | 全自动、离线、支持 N-Hole（S3 已实机测试，其他芯片可用 `--chip` 构建） |
| **Civ-Autoloader-S1** | 第二台 S1 主机 | 任何能跑自制软件的 Switch 1 |
| **Civ-Autoloader-S2** | 当前已启动 kaiHEN 的 S2 | 轻松更新自动加载器 |
| **Linux PC** | Linux + Wi-Fi 网卡 | Linux LDN 已测试 |

## 你需要什么

| 项目 | 说明 |
|---|---|
| 主机 | Switch 2，固件 **23.0.1** |
| 游戏 | Civilization VII **1.0.0 实体卡带** |
| 安装方式 | 见上一节。 |
| 密钥 | ESP32 路径需要你自己的 `prod.keys`；NRO 不需要 |
| SD 卡 | 推荐 microSD Express；支持 exFAT 就用 exFAT，否则 FAT32 |
| kaiHEN | **20261127.1 以上**；推荐[官方 kaiHEN latest](https://github.com/ouncebrew/kaihen/releases/latest)（旧版 fork 构建也支持）。需要单独下载；本 release 不再内置 kaiHEN。 |

## 快速更新自动加载器 — Civ-Autoloader-S2

![Civ-Autoloader-S2 on a Switch 2: the current save, its version, the save space and the SD footer](docs/images/Civ-Autoloader-S2.jpg)

kaiHEN 已经在运行时，用这个自制软件就能替换存档。把`Civ-Autoloader-S2.nro` 复制到 Switch 2 SD 卡：

```text
/switch/Civ-Autoloader-S2.nro
```

在 hbmenu 里对任意游戏按住 **R**，选择这个 NRO。进入后先选择主机用户（每个用户的 Civ VII 存档是独立的；Up/Down 选择，A 确认），然后检测该用户的当前存档：

- 显示 `XSTRIG.Civ7Save` 的大小，以及存档分区的可用/总空间
- 检查 `XSSP:` autoloader 标记
- 如果是普通 Civ VII 存档，按 A/X 写入前会**先询问是否备份**
- 备份位置：`/Civ-Autoloader-S2/<时间戳>/XSTRIG.Civ7Save`
- 也可以明确选择“不备份，直接写”
- 如果已经是 autoloader 存档，不会强制备份，但可以在 Y 菜单里手工强制备份

菜单：

| 按键 | 作用 |
|---|---|
| **A** | 写入正常 autoloader 存档 |
| **X** | 写入 manual-payload 存档（仅开发和调试） |
| **Y** | 备份：新建、浏览、恢复、删除 |
| **+** | 退出 |

**按 A 之前不会覆盖任何文件。** 写入成功后，存档区只保留新存档；备份都在SD 卡的 `/Civ-Autoloader-S2/<时间戳>/` 目录里。关闭 NRO，正常启动 Civ VII，选择 **Load Game**。

1.6.0 beta 及以后推荐用这个方式更新。下面的 ESP32 和 Switch 1 方式用于首次安装和恢复。

## 快速开始 — ESP32（推荐）

### 1. 下载 release 文件

从本 release 页面下载：

```text
Civ-Autoloader-esp32-<version>.zip   预编译 ESP32-S3 固件 + 刷写脚本
Civ-Autoloader-esp32c3-<version>.zip  （以及 esp32c6/esp32c2/esp32s2/esp32-classic）用于其他 ESP32 芯片
Civ-Autoloader-S1.nro                Switch 1 安装器
Civ-Autoloader-S2.nro                Switch 2 图形化存档更新器（kaiHEN）
SHA256SUMS.txt                       可选校验
```

另外从官方 kaiHEN 的[latest release](https://github.com/ouncebrew/kaihen/releases/latest) 单独下载 kaiHEN。本 release **不再内置 kaiHEN**。

另外需要你自己的 `prod.keys`（从你的 Switch 1 导出）。ESP32 预编译包里**不含任何 key**。

### 2. 准备 SD 卡

解压 kaiHEN release，把它 `sdcard/` 目录里的**内容**复制到 Switch 2 SD 卡根目录。指定的标准 bootstrap 路径是 `/kaihen/bin/bootstrap.bin`（始终优先读取）；旧版遗留路径 `/kaihen/bootstrap.bin` 暂时保留为回退兼容，未来版本会移除支持。注意：官方 kaiHEN 1.0.0 zip 目前只把 `bootstrap.bin` 放在压缩包根目录，所以还需把它也复制到卡上的 `kaihen/bin/bootstrap.bin`（路径标准化已向上游提交 PR #102）。

SD 卡需要这些 kaiHEN 启动文件：

```text
/kaihen/bin/bootstrap.bin   (或 /kaihen/bootstrap.bin)
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/bin/game/main
```

kaiHEN release 里的其他文件（`/hbmenu.nro`、`/kaihen/lib/...`、`/kaihen/system.json`、`/kaihen/bin/attach/subsdk`、`/kaihen/hen-options.txt`、OunceShell）对 HEN 启动是可选的。

如果使用 Switch 1 NRO，再把 `Civ-Autoloader-S1.nro` 复制到`/switch/Civ-Autoloader-S1.nro`。在 `Load Game` **之前**把卡插入 Switch 2。

### 3. 刷写板子

解压与板子匹配的 ESP32 包（ESP32-S3 用 `Civ-Autoloader-esp32-<version>.zip`；其他芯片用 `esp32c3`、`esp32c6`、`esp32c2`、`esp32s2` 或 `esp32-classic`），在解压后的目录里运行刷写脚本。需要 **Python 3.9+** 和 **esptool 4.8+**（用 `python3 --version` 和 `python3 -m esptool version` 查看版本；esptool 5.x 需要 Python 3.10+，Python 3.9 上 pip 会安装 esptool 4.8.x）。

```sh
python3 -m pip install --upgrade "esptool>=4.8"
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

脚本直接使用同目录下的镜像，不会联网下载。它会做 **full chip erase**，写入固件，把你的 key 写进独立的 `keys` 分区，最后重启板子。包里的 `flash_config.json` 记录了该芯片正确的 bootloader 偏移和 flash 参数。

- `--port` 可以省略，esptool 会自动探测板子。只有自动探测失败或连接了多个串口时，才需要加 `--port PORT`；`--list-ports` 可以列出探测到的串口。USB-Serial/JTAG 芯片（S3/C3/C6）通常用 `ls /dev/cu.usbmodem*`（macOS）或 `ls /dev/ttyACM*`（Linux）；UART0 芯片（ESP32/S2/C2）用 `/dev/cu.usbserial*` / `/dev/cu.SLAB_USBtoUART` / `/dev/cu.wchusbserial*`（macOS）、`/dev/ttyUSB*`，或设备管理器“端口 (COM 和 LPT)”（例如 `COM5`）。ESP32-S2 的原生 USB-OTG 口不能用于刷写。
- `--check` 只校验，不刷写。
- `--merged full.bin` 生成包含 key 的单一合并镜像，供 Espressif Flash Download Tool 或网页刷写工具使用；不要分享该镜像。
- Windows 用 `py -3 flash_prebuilt.py ...`（安装 esptool 用 `py -3 -m pip install --upgrade "esptool>=4.8"`）。

刷写脚本会根据 esptool 版本和芯片选择正确的命令参数及复位序列，正常情况下不需要按 BOOT 或 RESET。如果 esptool 仍然连不上：按住 **BOOT**，点一下 **RESET**，松开 **BOOT**，再跑一次；如果 460800 波特率写入失败，可改用 `--baud 115200`。

### 4. 安装存档

1. Switch 2 上启动 Civ VII，进入`MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY`，保持 lobby 打开。
2. 给板子上电（USB 供电即可），它会出现在 **N-Hole** 热点。
3. 按一下 **BOOT**（约 50 ms 的短按，不是长按）。板子离开热点，扫描、加入lobby、发送 payload，并通过 UDP 9027 传输存档。
4. 等 console 显示：

   ```text
   Install finished
   Restart Civ7 then Load Game
   ```

5. **完全关闭 Civ VII**，重新启动，选择 **Load Game**。

### 5. 观察第二阶段

屏幕会切到 autoloader 面板并运行：

```text
Civ-Autoloader <version> by sean (build ...)
Preparing file-system access...
...
Preparing kaiHEN...
Loading kaiHEN...
kaiHEN booted.
Autoloader finished. You can close Civ7 now.
```

进度条到 100% 变绿，标题显示 `finished`。关闭 Civ VII，然后在打开 Switch 1或 Switch 2 游戏时按住 **R**，即可进入 hbmenu。

## 快速开始 — Civ-Autoloader-S1

已破解的 Switch 1 把安装器当作 homebrew 运行，所以不需要 PC，也不需要`prod.keys`。两台机器要靠近（仅本地无线）。

1. 从 release 下载 `Civ-Autoloader-S1.nro`。
2. 复制到 Switch 1 的 SD 卡：

   ```text
   /switch/Civ-Autoloader-S1.nro
   ```

3. 确认 **Switch 2** 的 SD 卡里有 kaiHEN 的文件（来自 kaiHEN release，不是本 release）；第二阶段用的是这张卡。
4. 从 Album 启动（applet 模式）。界面显示：

   ```text
   Civ-Autoloader-S1 <version>
   press R: install autoloader (kaiHEN)
   ```

| 按键 | 写入的存档 | 下一次 `Load Game` |
|---|---|---|
| **R** | autoloader 存档 | CivSwitchFS -> 准备 kaiHEN -> 启动 hbmenu |

5. 在 Switch 2 上保持 Civ VII 无线 lobby 打开。
6. 按 **R**。只看到一个 LDN 房间时会自动加入并安装；看到多个房间时用 Up/Down 选择，按 **A**。请确认是 Civ VII 的房间。
7. 等 `Install finished`，完全关闭 Civ VII，重新打开并 `Load Game`。

如果 `ldn_mitm` 常驻，NRO 会显示提示并拒绝运行；它也会拒绝 application mode（按住 R 覆盖启动），除非被覆盖的标题就是 Civ VII。

## 游戏 mod

kaiHEN 20261128.1 以上内置 LayeredFS；推荐使用的版本也包含。把游戏 mod 放在 SD 卡的`/kaihen/contents/<folder ID>/` 下，目录结构和 Atmosphère 一样：`romfs/`、`exefs/`、`exefs.nsp`，以及 `kaihen/exefs_patches/` 或`kaihen/nro_patches/` 下的 IPS patch。Switch 2 游戏用 `04` 程序 ID，最后三位改成 `000`；没有 Switch 2 Edition 的 Switch 1 游戏用它的 `01` title ID。完整目录和限制见 kaiHEN 的 `layeredfs/README.md`。

## N-Hole

N-Hole 是 ESP32 的空闲状态：一个开放 Wi-Fi 热点 `192.168.4.1`，带Nintendo 相关域名的 DNS sinkhole 和 HTTP responder。Civ VII 会看到“网络正常”并保持离线可用；Switch 2 不会连上互联网。PC 也可以加入这个假 LAN，访问console 的服务。按一下 **BOOT** 离开 N-Hole，执行一次安装。

## 故障排查

| 现象 | 处理 |
|---|---|
| `esptool` 连不上 | 按住 **BOOT**，点 **RESET**，松开 **BOOT**，重试；如果有多个串口，传 `--port PORT` |
| `esptool 4.8 or newer is required` | 运行 `python3 -m pip install --upgrade "esptool>=4.8"`（esptool 5.x 需要 Python 3.10+） |
| 提示 package 是其他芯片 | 下载与板子匹配的包（`esp32` 是 S3，其他为 `esp32c3`/`esp32c6`/`esp32c2`/`esp32s2`/`esp32-classic`） |
| 串口被占用 | 关掉串口 reader；同一时间只能有一个进程用串口 |
| 看不到 N-Hole | 板子还在下载模式；点一下 **RESET** |
| 安装一直不开始 | 确认 lobby 已打开，再按一次 **BOOT** |
| 第二阶段停了 | 看[开发者指南](readme_dev.zh-CN.md#日志与诊断)里的日志部分 |

## 开发者指南

从源码构建、完整架构、Linux 入口、手动 payload 模式、日志和所有内部细节都在[`readme_dev.zh-CN.md`](readme_dev.zh-CN.md)。常用参考：

- [`docs/build.md`](docs/build.md) — 一步步构建
- [`docs/flashing.md`](docs/flashing.md) — 刷写与首次运行
- [`docs/compatibility.md`](docs/compatibility.md) — 支持的固件
- [`docs/architecture.md`](docs/architecture.md) — 两阶段流程
- [`BRICK_RISKS.md`](BRICK_RISKS.md) — 漏洞风险与硬重启规则

## 许可证

ESP32 的 LDN 传输部分是 GPL-3.0-only/AGPL-3.0；JavaScript payload 是 MIT。见 [`LICENSE`](LICENSE) 和 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。

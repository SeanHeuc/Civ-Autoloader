# Civ-Autoloader — 开发者指南

[English](readme_dev.md) | **简体中文** | [用户指南](README.zh-CN.md)

![Civ-Autoloader 第二阶段完成](docs/images/stage-two-finished.jpg)

这是详细的构建与内部实现指南。只想快速安装/使用，请看
[`README.zh-CN.md`](README.zh-CN.md)。

Switch 2 上的 **Civilization VII** 自动加载器。

一台主机加入游戏的本地无线（LDN）大厅，写入一个存档文件。
下一次 **Load Game** 时，这个存档会自动启动 kaiHEN。

整个流程分两个阶段，运行在两个不同的游戏进程里：

```text
阶段 1 — 安装（一次）
  主机（ESP32 / Switch 1 / Linux）
    -> LDN 大厅 -> chat payload -> userland exploit
    -> UDP :9027 -> 存档模板 + 存档安装器
    -> 覆盖存档

阶段 2 — 自动加载（每次 Load Game）
  Civ VII -> Load Game -> userland -> FS exploit
    -> 准备 kaiHEN -> 启动 kaiHEN
    -> 在任意 Switch 1 或 Switch 2 游戏上按住 R 启动 hbmenu
```

两个阶段是两个独立进程。Civ VII 会在它们之间重启，所以第二阶段的面板是
从零开始绘制的，两个阶段各有自己的进度条。

## 为什么选择 Civ-Autoloader

- **安装存档和运行时都不需要 PC。** ESP32 系列板子（S3 已实测，C3/C6/C2/S2/
  经典 ESP32 已支持）或 Switch 1 NRO 通过本地无线写入存档。之后 `Load Game`
  在主机上跑完整个链路：不需要 PC、不需要 TCP listener、不需要 90DNS。
- **Switch 1 和 Switch 2 游戏都支持。** 内置 HEN 带 Switch 1 title 支持：
  在 Switch 1 或 Switch 2 游戏上按住 R，都会打开 hbmenu。原版 HEN 只对
  Switch 2 游戏生效。
- **N-Hole 假网络。** ESP32 会变成一个开放热点，带 Nintendo 感知的 DNS
  sinkhole 和 HTTP responder。Civ VII 离线也能保持流畅，主机不会连上互联网，
  PC 还可以加入同一个假 LAN 做 FTP。
- **两个阶段共用同一个面板。** 同样的 info+ 日志、里程碑、本地时间和 100%
  进度条；`--debug-ui` 会额外显示 debug 行和 overlay 细节。
- **自动时序学习。** 成功的 wave schedule 会被记录，下次启动直接复用；不需要
  手动调延迟。
- **半 untethered。** 存档和 HEN 会一直保留到主机重启；不需要一直插着 dongle
  或 PC。
- **三种传输入口。** ESP32 系列（完全离线）、Switch 1 homebrew NRO，以及
  Linux LDN 入口（已在硬件上测试，包含 LDN 修复）。
- **一键构建与刷写。** `build_and_flash.py` 会组装 payload 和 blob、构建固件，
  并默认整片擦除后刷写。

## 状态

| 入口 | 主机 | 状态 |
|---|---|---|
| **ESP32-S3** | 完全离线板 | **已测试** — 全自动、离线、Switch 2 23.0.1 |
| **ESP32-C3/C6/C2/S2/ESP32** | 同一固件，`--chip <chip>` | 已支持构建（按芯片区分刷写偏移和控制台） |
| **Switch 1 NRO** | 第二台主机 | **已测试** — Switch 2 23.0.1 |
| **Linux PC** | Linux + Wi-Fi 网卡 | **已测试** — Linux LDN 修复 |

ESP32 路径已经跑完整条链 — 安装、`Load Game`、CivSwitchFS、kaiHEN、
hbmenu — 面板现在会显示主机的本地时间。Switch 1 NRO 使用同一个存档和同一套
LDN 协议。

## 你需要什么

| 项目 | 说明 |
|---|---|
| 主机 | Switch 2，固件 **23.0.1** |
| 游戏 | Civilization VII **1.0.0 实体卡带** |
| 入口主机 | 一块 ESP32-S3/C3/C6/C2/S2/ESP32 板（4 MB 以上 flash），**或** 一台已破解的 Switch 1，**或** 一台带 Wi-Fi 网卡的 Linux |
| 密钥 | 你自己的 `prod.keys`（仅 ESP32 和 Linux 需要；NRO 不需要） |
| SD 卡 | 推荐 **microSD Express**；普通 microSD 也可以用。固件支持的话用 exFAT，否则 FAT32。 |

kaiHEN 需要 SD 卡（`hbmenu.nro`、`kaihen/`）。没有 SD 卡时 FS 阶段仍会完成，
但 kaiHEN 准备阶段会停下，并在屏幕上提示缺少哪些文件。

ESP32 固件使用紧凑分区布局，可以放进 **4 MB flash**，因此同一布局可运行在
任何拥有 4 MB 或以上四线 SPI flash 的受支持模块上：ESP32-S3（例如
ESP32-S3-WROOM-1/1U 的 N4、N8、N16，以及带 R2/R8 PSRAM 的版本）、ESP32-C3、
ESP32-C6、ESP32-C2、ESP32-S2 和经典 ESP32。PSRAM 关闭且未使用，所以 R2/R8
模块和没有 PSRAM 的模块表现相同。板子需要引出 GPIO0 的 BOOT 按键。
S3/C3/C6 使用原生 USB-Serial/JTAG 作为 console 和刷写端口；ESP32/S2/C2 没有
USB-Serial/JTAG，使用 UART0 + USB-UART 桥接（ESP32-S2 的原生 USB-OTG 口不能
用于刷写），并通过 `sdkconfig.defaults.<chip>` 降低 Wi-Fi 缓冲区以留出 DRAM。
八线 flash 的模块（如 ESP32-S3-WROOM-2）不在此构建覆盖范围内。

## 快速开始 — ESP32

### 1. 准备 SD 卡

```sh
python3 packages/sdcard/stage.py
```

把 `packages/sdcard/contents/` 里的**内容**复制到 SD 卡根目录，然后插入
Switch 2。文件结构如下：

```text
/hbmenu.nro
/kaihen/bootstrap.bin
/kaihen/bin/hen/main
/kaihen/bin/ro/main
/kaihen/bin/game/main
/kaihen/hen-options.txt
/licenses/...
```

`kaihen/hen-options.txt` 和 `licenses/`。在 `Load Game` **之前**把卡插入
Switch 2。

### 2. 刷写板子

**推荐：预编译包。** 从 release 下载与板子匹配的包（S3 用
`Civ-Autoloader-esp32-<version>.zip`；其他芯片用 `esp32c3`、`esp32c6`、
`esp32c2`、`esp32s2` 或 `esp32-classic`），解压后在该目录运行刷写脚本。需要
**Python 3.9+** 和 **esptool 4.8+**（`python3 -m pip install --upgrade "esptool>=4.8"`；
esptool 5.x 需要 Python 3.10+）：

```sh
python3 flash_prebuilt.py --keys /path/to/prod.keys
```

脚本直接使用同目录下的镜像，不会联网下载。压缩包里不含 key。脚本会整片擦除、
写入预编译固件，并把你的 key 写入独立的 `keys` 分区。这条路径不需要 ESP-IDF，
也不需要 Node.js。串口会自动探测；只有探测失败或连接了多个串口时才需要加
`--port PORT`（可用 `--list-ports` 列出串口）。USB-Serial/JTAG 芯片（S3/C3/C6）
通常用 `ls /dev/cu.usbmodem*`（macOS）或 `ls /dev/ttyACM*`（Linux）；UART0 芯片
（ESP32/S2/C2）用 `/dev/cu.usbserial*` / `/dev/cu.SLAB_USBtoUART` /
`/dev/cu.wchusbserial*`（macOS）、`/dev/ttyUSB*`，或设备管理器中的 `COM5`。
可以先加 `--check` 只校验不刷写；`--merged full.bin` 会生成包含 key 的单一镜像，
供 Espressif Flash Download Tool 或网页刷写工具使用。

**从源码构建。** 把你的 `prod.keys` 放到
`packages/installer/esp32/prod.keys`（已被 gitignore），然后：

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
python3 tools/build_and_flash.py --keys prod.keys \
  --port /dev/cu.usbmodemXXXX --flash
# 其他芯片加 --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32
```

`build_and_flash.py` 会一次完成所有事情：生成 `blobs/keys.bin`、组装 chat
payload、重建持久化存档 blob、构建固件，并刷写 app + installer + keys。用
`--no-build` 跳过 `idf.py`，或只用 `--flash` 写入已有构建。

正常 release 构建不要打开 `CIV7_HOLD_LOBBY`。debug 构建可以用 `--debug`
（`-DCIV7_HOLD_LOBBY=ON`）：板子在安装结束后会留在 lobby，方便继续通过 LDN
接收 console 日志，按 **BOOT** 退出 lobby。

### 3.（可选）连接 N-Hole

从 Switch 2 连接 `N-Hole` 热点。Civ VII 在假网络上运行更流畅，而且保持离线。
板子执行安装时会离开热点，安装结束后需要重新连接。

### 4. 安装存档

1. Switch 2 上启动 Civ VII，然后进入
   `MULTIPLAYER -> WIRELESS -> CREATE GAME -> HOST LOBBY`，保持 lobby 打开。
2. 给板子上电（USB 供电即可）。它会以 **N-Hole** 热点启动。
3. **按一次 BOOT**（约 50 ms 的轻按即可，不是长按）。板子会离开热点、扫描、
   加入 lobby、发送 payload，并通过 UDP 9027 传输存档。
4. 等待 console 显示：

   ```text
   Install finished
   Restart Civ7 then Load Game
   ```

   板子回到热点后会打印 `N-Hole up: ...`。debug 构建会留在 lobby，直到再次
   按 BOOT。

5. **完全关闭 Civ VII**，重新启动，选择 **Load Game**，加载
   `XSTRIG.Civ7Save`。

### 5. 观察第二阶段

屏幕会切换到 autoloader 面板，并运行：

```text
Civ-Autoloader <version> by sean (build ...)
Preparing file-system access...
...
Preparing kaiHEN...
Loading kaiHEN...
kaiHEN booted.
Autoloader finished. You can close Civ7 now.
```

进度条最终停在绿色 100%，标题显示 `finished`。游戏会自行干净退出；之后按住 R 打开游戏即可进入 hbmenu。

## N-Hole：ESP32 的假网络

N-Hole 是板子的第二项工作，和存档安装器相互独立。一次 LDN 安装结束后，无线电
会变成一个开放的 Wi-Fi 接入点：

| 项目 | 值 |
|---|---|
| SSID | `N-Hole`（开放，无密码） |
| 板子地址 | `192.168.4.1` |
| 服务 | UDP `:53` 上的 DNS，TCP `:80` 上的 HTTP |
| 客户端 | 最多 4 个 |

这是板子的空闲状态：上电就进入 N-Hole，每次安装结束后也会回到这里。

**给 Civ VII 的假互联网。** 板子会对 Nintendo 的联网检测域名
（`ctest.cdn.nintendo.net`、`ctest.srv.nintendo.net`、
`conntest.nintendowifi.net`）返回 `200 OK`，其他 `*.nintendo.*` 域名返回
`0.0.0.0`，其余域名返回 NXDOMAIN。Civ VII 会看到联网检测正常，而不是卡在
不可达的互联网上，所以菜单、lobby 和存档加载都能保持响应。云存档按设计不可用。

**Switch 2 不会连上互联网。** N-Hole 没有上行链路：DNS 是 sinkhole，流量不会
被转发。这是故意的 — autoloader 运行期间主机保持离线。

**同一个假 LAN 也可以给 PC 用。** 从电脑连接 `N-Hole`，就能访问主机在这个 LAN
上的服务。板子自己是 `192.168.4.1`。这个 AP 没有互联网上行，所以如果你同时
需要互联网，让电脑的普通网络走另一个网口。

要回到板子的 LDN 模式，按一次 **BOOT**；它会离开 N-Hole，执行一次安装，然后
返回。debug 构建（`CIV7_HOLD_LOBBY`）在安装结束后会留在 lobby，直到按 BOOT，
所以 N-Hole 不会自动回来。

## Switch 1 homebrew

一台已破解的 Switch 1 可以用 homebrew 方式运行安装器，不需要 PC，也不需要
`prod.keys`。两台主机必须靠近（仅本地无线）。

构建：

```sh
cd packages/installer/switch1
export DEVKITPRO=/path/to/devkitpro

# 重新生成内嵌 payload，然后构建 NRO。
python3 tools/generate_assets.py
make

# 或者用已经提交的 assets 编译：
# python3 tools/generate_assets.py --no-build && make
```

输出：`Civ-Autoloader-S1.nro`。复制到 **Switch 1** 的 SD 卡：

```text
/switch/Civ-Autoloader-S1.nro
```

从 Album（applet 模式）启动。应用会显示：

```text
Civ-Autoloader-S1 <version>
press R: install autoloader (kaiHEN)
```

| 按键 | 存档 | 下次 `Load Game` 做什么 |
|---|---|---|
| **R** | autoloader 存档 | CivSwitchFS -> 准备 kaiHEN -> 启动 hbmenu（autoloader 面板） |

已经加入 lobby 时，按 **R** 会立即安装。没有加入 lobby 时，按 **R** 会立即
扫描：只看到一个 LDN 房间时会自动加入并安装，不需要额外输入（请确认它就是
Civ VII 的房间）。看到多个房间时，动作会保持待命：用 Up/Down 选择，然后按
**A**。需要手动扫描时，按 **X**，用 Up/Down 选择，按 **A** 加入，再按 **R**
安装。

如果 `ldn_mitm` 正在运行，NRO 会阻止并给出说明；它也会拒绝 application 模式
（hold-R title override），除非被覆盖的 title 就是 Civ VII 本身。

## Linux PC

要求：真正的 Linux（不是 WSL）、一个支持 nl80211 的 Wi-Fi 网卡、
NetworkManager、Python 3.12+、`libcap2-bin`。

```sh
cd packages/installer/linux
npm install                 # 创建 ldn/.venv，并请求 sudo 执行 setcap
cp /path/to/prod.keys prod.keys
node index.js --verbose
```

保持 Civ VII 的无线 lobby 打开。脚本会释放 Wi-Fi 网卡、通过 LDN 加入 lobby、
发送 chat payload、通过 UDP 9027 传输存档，然后恢复网络。之后关闭 Civ VII，
重新打开，选择 `Load Game`。

Linux 入口可以构建并复用协议代码。贡献者已经在硬件上完成安装（2026-11-29 合并的 LDN 修复）。

## 从源码构建

### 前置条件

- ESP32 固件需要 ESP-IDF **v6.1**（包含 `idf.py` 和 `esptool` 5.x）
- Node.js 20+ 和 npm
- 源码构建需要 Python 3.10+（预编译包刷新脚本支持 Python 3.9+ / esptool 4.8+）
- Switch 1 NRO 需要 devkitPro + libnx
- 一张用 `packages/sdcard/stage.py` 准备好的 microSD 卡

### 子模块和 Node 依赖

```sh
git submodule update --init --recursive

(cd third_party/CivSwitchFS && npm ci)
(cd packages/userland && npm ci)
```

`third_party/CivSwitchFS` 是 FS 提权 payload 和 autoloader overlay。
`third_party/kaihen` 是 HEN/RO/bootstrap 运行时；`stage.py` 已经把它放进
`packages/sdcard/contents/`，所以只有改 native 侧时才需要重新构建它。

游戏侧的 CivSwitch loader 已经内置到本仓库的
`packages/userland/civswitch/core.js`；不再有 `third_party/CivSwitch` 子模块。

### ESP32

```sh
source /path/to/esp-idf/export.sh
cd packages/installer/esp32
cp /path/to/prod.keys prod.keys        # 已被 gitignore，永远不要提交
python3 tools/build_and_flash.py --keys prod.keys
# 其他芯片加 --chip esp32c3 / esp32c6 / esp32c2 / esp32s2 / esp32
```

支持的芯片：`esp32s3`（默认）、`esp32c3`、`esp32c6`、`esp32c2`、`esp32s2`
和经典 `esp32`。非 S3 目标构建到单独的 `build-<chip>/`，使用
`build-<chip>/sdkconfig` 和 `-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.<chip>`，
不会覆盖 S3 构建。

输出：

```text
blobs/blob_tpl.bin        存档模板（u32 长度 + base64）
blobs/blob_apply.bin      存档安装器 + 压缩后的 CFS 阶段
blobs/keys.bin            `keys` 分区的 LDN 密钥
build/esp32-ldn-civ7.bin  固件镜像（或 build-<chip>/esp32-ldn-civ7.bin）
```

只刷已有构建、不重新构建：

```sh
python3 tools/flash.py                  # app + installer（默认 esp32s3）
python3 tools/flash.py --chip esp32s2   # 刷 build-esp32s2/
python3 tools/flash.py --all            # 同时刷 bootloader、分区表、模板、keys
```

如果另一个进程（串口 reader）占着端口，`flash.py` 会拒绝运行，因为 reader 和
刷写工具不能同时使用 `/dev/cu.usbmodem*`。

### Switch 1 NRO

```sh
cd packages/installer/switch1
export DEVKITPRO=/path/to/devkitpro
python3 tools/generate_assets.py      # version.h + chat/persist assets
make clean all
```

`generate_assets.py` 会生成：

```text
source/version.h                    来自 packages/userland/version.json 的版本
source/chat_payload.h               core.js + UDP :9027 receiver
source/installer_payload.h          CivSwitchFS persist bootstrap（R）
data/save_template.bin              原始存档模板
```

NRO 的 `.nacp` 版本也来自 `packages/userland/version.json`。修改版本号后，重新
运行 `generate_assets.py` 和 `make`；`main.c` 会包含 `source/version.h`。

### Debug 构建

正常构建让面板保持 info+，overlay 只显示里程碑。需要诊断时加 `--debug-ui`：

```sh
python3 tools/build_and_flash.py --keys prod.keys --debug-ui \
  --port /dev/cu.usbmodemXXXX --flash
# 或者，对已有的 persist 构建：
cd third_party/CivSwitchFS && CIV_DEBUG_UI=1 node tools/persist-build.mjs
```

这个 flag 会把 `__CIV_DEBUG_UI__` 写进两个 payload；`core.js` 把它映射到
`__AUTOLOADER_DEBUG__`，所以面板会显示 debug 行（暗色）和 overlay 的地址级
细节。它是构建选项，不是按键手势。

### 版本与构建时间戳

`packages/userland/version.json` 是唯一版本来源：

```json
{"version": "1.7.9 beta"}
```

它会用于生成 chat payload banner、persist payload banner、NRO banner 和 NRO
`.nacp`。构建时间戳来自 `CIV_BUILD_UTC`；`build_and_flash.py` 会给两个 payload
设置同一个时间戳，所以两个阶段报告的时间一致。`generate_assets.py` 对 NRO
做同样的事。

## 安装内容

安装器会写入一个文件 `XSTRIG.Civ7Save`，并且**替换所有 Civilization VII
单机存档**。请先备份。存档是交接点；同会话 CFS 阶段故意不使用，因为存档安装
后立刻运行 CFS 可能会让主机卡死。

有时需要干净安装。如果 `Load Game` 始终进不了 autoloader，先清掉游戏数据：

1. `System Settings -> Data Management -> Quick Delete`（在 **Software Data**
   下），删除 **Civ VII** 的软件数据。
2. 在同一个菜单里打开 **Save Data**，把 Civ VII 的存档数据也删掉。
3. 启动游戏，创建新的无线 lobby。
4. 用你的入口执行安装。
5. 完全重启游戏，然后 `Load Game`。

只删存档往往不够；软件数据是大家最容易跳过的一步。

## 日志与诊断

所有运行日志都在仓库的 `logs/` 目录下，该目录已被 gitignore。工具会按需创建：

```text
logs/autoloader-live.log      wait-log.py、console.py、wait_ready.py（共享）
logs/serial-run.log           serial-record.py
logs/serial-live.log          read-serial.py（追加）
```

`packages/installer/esp32/build/log/` 是 ESP-IDF 自己的构建日志，位于 `build/`
下（已被 gitignore）；它不是运行日志。

### 串口 console

```sh
cd packages/installer/esp32
python3 tools/read-serial.py                 # 实时读取，同时追加 logs/serial-live.log
python3 tools/wait-log.py --port /dev/cu.usbmodem2101
python3 tools/console.py tail 30             # 实时日志的最后几行
```

`wait-log.py` 会在第一阶段成功行（`Restart Civ7 then Load Game`）、第二阶段
成功行或失败行出现时退出。板子重启、USB-Serial/JTAG 重新枚举后，它会自动
重新打开端口。**同一时间只用一个串口 reader。**

`console.py` 会发送 bridge 命令并显示新的日志行：

```sh
python3 tools/console.py send "dev on"
python3 tools/console.py run "dev on" "launchloop:180" "henboot:240"
```

### 第二阶段 TCP 日志（手动 payload 模式）

嵌入模式不会打开 TCP 端口；它会立即运行 payload，输出只在屏幕上。开发时可以
构建手动 payload，从 PC 发送：

```sh
# 1. 构建 listener + payload（在仓库根目录）
(cd third_party/CivSwitchFS && node tools/persist-build.mjs --manual-payload)

# 2. 把 listener 放进存档 blob
(cd packages/installer/esp32 && python3 tools/make_persist_blobs.py --no-build)
python3 tools/flash.py

# 3. Load Game 后，存档会打印 "Awaiting payload at <ip>:9026"
python3 packages/userland/tools/tcp-payload.py <console-ip> \
  --out logs/stage2.log
```

主机会通过同一个 socket 发回 `<level>:<text>` 行。客户端**不要**半关闭写端：
loader 会先读 4 字节小端长度，再读正好这么多字节，所以消息结束是显式的。
消息体开头有一个格式字节（`0` = 纯 JS，`1` = raw deflate）。`--raw` 发送纯 JS；
`--watch` 会一直重试直到 listener 出现；不建议用 `--resend`（每个连接只跑一次）。

### 日志级别

每一行都带一个级别：

```text
debug   仅开发通道（串口 / TCP）；不会上屏
info    上屏，普通颜色
stage   上屏，琥珀色；表示一个步骤正在进行
ok      上屏，绿色；表示一个结果
err     上屏，红色
```

级别由调用点声明。面板隐藏 `debug`；串口 relay 和第二阶段的 socket 会带全部
内容。没有标记的行属于开发细节，按 `debug` 处理，这也是每轮时序表不会出现在
面板上的原因。

红色行不一定代表运行结束：被拒绝的 chunk、一次失败的尝试、listener 建立失败
都会重试。面板只会在明确的停止行上变红（`Stopped after ...`、
`kaiHEN prepare failed`、`HEN: auto failed`、`PAYLOAD ERROR`、`EXCEPTION`，
以及第一阶段的安装失败）。

## 自动时序学习

存档里带有一段 60 字节的时序记录，位于 ` XCFG:1:<120 hex>` 段（role 延迟、
guard 延迟、成功计数和 CRC32）。安装时这段记录是全零。

- canary 翻转成功时，获胜尝试使用的 schedule 会写入记录：
  `TIMING: winning schedule recorded for the next boot`。
- 下次启动时，会在 race 之前读取记录：
  `TIMING: recorded schedule loaded (win N); starting from it.`
  以及 `Using the recorded race timing schedule (win N).`
- 记录缺失、损坏、越界或不单调时会被忽略，改用内置表。记录是尽力而为的，不会
  阻止成功运行。
- 重新安装存档会把记录重置为零。

## 手动 payload 模式与嵌入模式

| | 嵌入（默认） | 手动（`--manual-payload`） |
|---|---|---|
| 存档里的阶段 | 嵌入 payload | 只有 listener |
| 存档 bootstrap | 用来写入存档 | 用来写入存档 |
| 线上 payload | 无（已经在存档里） | 由 `tcp-payload.py` 发送（默认 deflate） |
| TCP `:9026` | 不打开 | listener 等待 payload |
| 日志 | 仅屏幕 | 屏幕 + TCP socket |
| 用途 | release / 全自动 | 开发、调试 payload |

嵌入构建会把 standalone 插到 `remote_js_loader()` 开头，并在 listener 循环
之前 `return`。手动构建会保留 listener；`tcp-payload.py` 提供 payload 并接收
日志。

手动构建会**替换** `dist/persist/`。构建 release 存档之前，重新运行
`node tools/persist-build.mjs`（不带 flag），让嵌入 standalone 回到
`dist/persist/`，然后重建 blob。

两种构建的启动 buffer 都是 `MAXSIZE = 500 KiB`，它是 exploit 校准过的堆布局
的一部分。bundler 里的 `MAX_PAYLOAD_BYTES = 500000` 与它匹配。没有完整硬件
测试不要增大任何一个；构建在超过 480 KB 时会警告，超过 500 KB 会失败。

## 故障排查

| 现象 | 检查什么 |
|---|---|
| `Stopped after N attempts ... Reason: ...` | FS race 没有通过判定（qualify）。再跑之前重启 Civ VII；elevated handle 会改变 race 校准用的堆。 |
| `kaiHEN prepare failed: SD card is missing ...` | 把 `packages/sdcard/contents/` 复制到卡根目录并重新插入。 |
| `HEN: auto failed: ...` | 检查 `/kaihen/bin/hen/main`、`/kaihen/bin/ro/main`、`/kaihen/bin/game/main` 和 `/kaihen/bootstrap.bin`。 |
| `This game session already ran the autoloader` | 每个游戏会话只能跑一次 exploit；重启 Civ VII。 |
| `Awaiting payload at ...`（手动模式） | 对这个 IP 运行 `tcp-payload.py`；如果启动太早，用 `--watch`。 |
| 面板一直不出现，屏幕停在领袖头像 | payload 没到面板挂载点；检查串口日志里的 build/version。 |
| `UDP repairing 96 chunk(s)` 反复出现 | 96 是每轮 NAK 上限，不是总数。console 每轮至少缺 96 个 chunk。先完整刷板子（默认）并重装存档；如果还不行，检查板子串口是否有 `chunk ... corrupt in flash`，以及 `rx=` 是否增长。几轮修复是正常的。 |
| `Timed out repairing installer chunks`（NRO） | 有 chunk 没到；重启游戏再试。确认两台主机靠得足够近。 |
| `flash.py` 提示端口被占用 | 停掉 `read-serial.py` / `wait-log.py` / 任何串口监视器；同一时间只能有一个 reader。 |
| 板子卡在 N-Hole | 这是空闲状态。按一次 **BOOT** 执行一次；debug 构建会留在 lobby 直到按 BOOT。 |

板子的串口日志是完整记录，包含 console UI 永远不会显示的行。进入 lobby
**之前**先启动 `read-serial.py` 或 `wait-log.py`。

## 已知限制

- 安装器会**替换所有单机存档**。
- **嵌入构建没有 TCP 日志。** 用屏幕，或者构建手动模式。
- **Linux 入口已在硬件上测试**，包含 LDN 修复。
- **堆布局是校准过的。** 500 KiB payload buffer、worker 角色和时序表都是
  exploit 的一部分；改动需要完整跑一次硬件测试。
- **NRO 需要移除 `ldn_mitm`**，并使用 applet 模式（或 Civ VII title override）。

## 项目结构

```text
packages/
  installer/
    esp32/               ESP-IDF 固件（已测试入口）
    switch1/       Switch 1 homebrew 入口（LDN）
    switch2/                 Switch 2 NRO（图形界面，直接更新存档）
    linux/               Linux PC 入口
    build-payload.js     共享 chat payload 组装器
    list-engines.js      读取所有 engine.json
  userland/
    lib/                 日志协议、管线和面板
    civswitch/core.js    内置的游戏侧 userland loader
    civswitch/installer-creator/  内置的存档安装器辅助代码
    version.json         唯一版本号
  sdcard/                SD 卡暂存和固定预编译二进制
  fs/ kaihen/ orchestrator/   阶段管线笔记
third_party/
  CivSwitchFS/           FS elevation + autoloader overlay
  kaihen/                HEN / RO / bootstrap
docs/                    架构、构建、差异、兼容性
logs/                    运行日志（gitignored，按需创建）
```

每个 transport 通过 `engine.json` 声明自己：

```sh
node packages/installer/list-engines.js
```

```text
id         name                                   platforms              port  status   tested
esp32-ldn       ESP32 board over local wireless        esp32s3,esp32c3,esp32c6,esp32c2,esp32s2,esp32  9027  present  yes
linux-ldn  Linux PC over local wireless           linux-x64,linux-arm64  9027  present  no
switch1-ldn    Switch 1 homebrew over local wireless  switch1-homebrew       9027  present  no
```

## 站在巨人的肩膀上

没有下面这些工作，这个项目不会存在。谢谢。

### 链路

| 项目 | 我们用了什么 | 许可证 |
|---|---|---|
| [CivSwitch](https://github.com/Gezine/CivSwitch) | userland exploit、Remote JS Loader、持久化存档安装器、chat 压缩 | MIT |
| [CivSwitchFS](https://github.com/ItsNerisma/CivSwitchFS) | FS 提权、持久化存档编解码器/安装器、`fsKaihen` follow-up hook | MIT |
| [kaiHEN](https://github.com/ouncebrew/kaihen) | HEN、RO、bootstrap、插件运行时、hbmenu/hbloader 打包 | GPL-2.0-only；`libkaihen` ISC |

### LDN 传输

| 项目 | 我们用了什么 | 许可证 |
|---|---|---|
| [CivSwitchLDN](https://github.com/ItsNerisma/CivSwitchLDN) | LDN 客户端、Civ VII lobby 协议、UDP installer 设计；Linux 入口是它的 fork | GPL-3.0-only |
| [Kinnay LDN](https://github.com/kinnay/LDN) | 密钥派生、广播/认证格式、nl80211 接口处理 | GPL-3.0 |
| [pokeldn](https://github.com/Decryptu/pokeldn) | ESP32 `wpa_funcs` patch，用于免握手关联 | AGPL-3.0 |
| [IZCIVSwitch](https://github.com/byizmysh/IZCIVSwitch) | 接口级 radio release（`nmcli device set managed no`）、netlink teardown、关联清理保护、`engine.json` 想法 | GPL-2.0-or-later（它自己的代码） |
| [xiaolizi23/civswitch-ldn-nx](https://github.com/xiaolizi23/civswitch-ldn-nx) | Switch 1 NRO：LDN 加入、`ldn_mitm` guard、launch-mode guard | GPL-3.0-only |

### Homebrew 运行时

| 项目 | 我们用了什么 | 许可证 |
|---|---|---|
| [ounce-hbloader](https://github.com/ouncebrew/ounce-hbloader) | NS2 `game/main` | ISC |
| [ounce-hbmenu](https://github.com/ouncebrew/ounce-hbmenu) | NS2 `hbmenu.nro` | ISC |
| [nx-hbloader](https://github.com/switchbrew/nx-hbloader) | NS1 loader 参考（未随包发布） | ISC |
| [nx-hbmenu](https://github.com/switchbrew/nx-hbmenu) | NS1 menu 参考（未随包发布） | ISC |
| [OunceShell](https://github.com/kurumuz/ounceshell) | `ftpd` 插件源码、可选文件管理器 | GPL-3.0 |
| [ftpd](https://github.com/kurumuz/ounceshell) | FTP 服务器（`switch2/third_party/ftpd`） | Unlicense |
| [libnx](https://github.com/switchbrew/libnx) | Switch 运行时 | ISC |
| [libounce](https://github.com/ouncebrew/ounce-devkit) | Switch 2 运行时、插件 API | ISC |
| [ESP-IDF](https://github.com/espressif/esp-idf) | ESP32 固件框架 | Apache-2.0 |
| [devkitPro](https://devkitpro.org/) | 工具链和 portlibs | 多种；见 `packages/sdcard/licenses/` |

### 研究参考

这里没有随包发布这些项目的源码；它们影响了实现。

| 项目 | 影响了什么 |
|---|---|
| [ns2jb](https://gitlab.com/kurumuz/ns2jb) | FS path-normalizer overflow、reserved-gap allocator race |
| [civ7-fs-kaihen](https://github.com/s8n/civ7-fs-kaihen) | arm 流程、raw thread scheduling、FS memory primitives |
| CivSwitch ns2jb port（Slapah） | FS 获取思路和参考结构检查 |
| [civ7-fs](https://github.com/HerXayah/civ7-fs) | Civ7 FS 移植谱系 |
| [civswitch-kit](https://gitee.com/mza1010/civswitch-kit) | 参考 / 对照实现 |
| [Atmosphere](https://github.com/Atmosphere-NX/Atmosphere) | FS 源码对比、会话数限制分析 |
| [SwitchBrew](https://switchbrew.org/) | 系统文档、title ID、service 表 |

随包组件的完整许可证文本在 `packages/sdcard/licenses/` 和
`THIRD_PARTY_NOTICES.md`。

## 许可证

原始 JavaScript payload 和工具是 MIT。ESP32 固件的 LDN 传输移植自
GPL-3.0-only / AGPL-3.0 项目，所以 `packages/installer/esp32` 以 GPL-3.0
分发（其中源自 pokeldn 的部分以 AGPL-3.0 分发）。第三方组件保留自己的许可证；
见 `THIRD_PARTY_NOTICES.md` 和 `packages/sdcard/licenses/`。

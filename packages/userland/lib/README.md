# Civ-Autoloader 日志与界面

两个阶段共用同一套代码，构建时分别 flatten 进各自的 payload：

```text
log-levels.mjs   级别协议、行规范化、文案表
log.mjs          日志管线：解析一次，分发给所有 sink
ui.mjs           主机屏幕上的面板
```

`ui-preview.html` 是纯浏览器预览，不参与构建。

## 一条日志的路径

```text
生产者 log(level, text)
      │
      ▼
  log.mjs emit()  ── 解析级别 / 规范化文本
      │
      ├─► 面板 sink      （主机屏幕）
      └─► 开发通道 sink  （第一阶段：串口；第二阶段：TCP）
```

- **第一阶段**（装存档）：payload 由板子经 UDP `:9027` 送进主机，日志经串口
  回板子转发。
- **第二阶段**（Load Game）：存档里的 standalone 起面板。发布构建把 payload
  内嵌在存档里，直接执行；开发构建（`--manual-payload`）才监听 TCP `:9026`，
  payload 由 Mac 送进去，日志经同一个 socket 回来。

## 级别决定可见性

| 级别 | 字符 | 屏幕 | 开发通道 |
|---|---|---|---|
| `debug` | `\u000e` | 不显示 | 发送 |
| `info` | `\u000f` | 显示 | 发送 |
| `stage` | `\u0010` | 黄色，进行中 | 发送 |
| `ok` | `\u0011` | 绿色，结果 | 发送 |
| `err` | `\u0012` | 红色，失败 | 发送 |
| `progress` | `\u001f` | 只推进度条 | 发送 |

没有级别标记的行按 `debug` 处理：那是开发数据（FS payload 每个 wave 都会打印
时序表），必须到 socket / 串口，但不能刷屏。

## 文案表只改文案

`log-levels.mjs` 里的 `STAGE_ONE` / `STAGE_TWO` / `FAILURES` 只做两件事：

1. 把内部措辞换成给人看的话；
2. 推进进度条。

**它不决定一行是否显示。** 可见性由级别决定 —— 否则新加的行会静默消失，
直到有人想起往表里补一条。

`FAILURES` 是唯一的例外：匹配到的行会被标成 `err` 并结束进度条（变红），
因为那些行确实终止了本次运行。普通 `err` 行只变红，不结束 —— 被重试的失败
（`Attempt failed`、坏块重传、监听器重建）不该把面板冻在失败状态。

## 第二阶段：手动 payload（开发用）

正式发布时 payload 内嵌在存档里，`Load Game` 直接执行。开发时用
`--manual-payload` 构建：payload 不内嵌，standalone 只负责监听。

```sh
# 只重建 payload，不动存档
cd civ-autoloader/third_party/CivSwitchFS
node tools/persist-build.mjs --manual-payload
# 产物：dist/persist/tcp-payload.js
```

主机上：

```sh
cd /path/to/Projects/ns2
python3 civ-autoloader/packages/userland/tools/tcp-payload.py \
    <console-ip> --watch --out logs/stage2.log
```

屏幕上出现 `Waiting for the payload...` 后再运行。

连接建立后的两个方向：

```text
Mac → 主机   4 字节小端长度 + 正好这么多字节的 JS
主机 → Mac   <level>:<text>\n，每行一条
```

长度前缀是有意的：上游的读循环把 FIN 当作"消息结束"，而这要求半关闭之后
反方向仍然可写。加一个长度前缀就不依赖这个语义，连接的读写两个方向在整个
payload 执行期间都保持完好。

**什么时候需要重装存档**：只有 `persist/core.js`（standalone）变了才需要。
只改 `src/`（payload）时重跑构建、重发即可 —— 这也是手动模式最大的好处。

## 改文案

改 `log-levels.mjs` 里的数组：

```js
["Checking the canary window", "stage", 30, "Finding the race window..."],
//  ^匹配子串                  ^级别   ^进度  ^显示文字（null = 只更新进度）
```

## 结束状态

一次成功的运行以绿色的 **`Autoloader finished. You can close Civ7 now.`** 结束：
进度 100%，右上角 `finished`，进度条变绿。

两条规则保证这一点：

- 文案表里"完成"那一行必须是 `ok` + 100，而且**拼写要和 payload 实际发出的完全
  一致** —— `indexOf` 区分大小写，表里写 `kaihen` 匹配不到实际发出的 `kaiHEN`，
  结果是 100% 和绿色都不触发。
- `finish()` 之后到达的行不再改阶段和进度。FS 阶段在 autoloader 交接返回后还会
  打自己的收尾行（`User storage access verified.` 是 88%），它不能把结论覆盖掉。

## 界面规则

- 面板**完全接管**：挂载时删除 CivSwitchFS 自己的日志面板和原生 `<pre>`；
  挂载失败直接抛错，不退回别的界面 —— 一个"看起来像产品"的降级界面比报错
  更难排查。
- 行使用绝对定位，不用 flex / inline-block：这个 WebKit 上 flex 慢，
  inline-block 的基线会被裁掉。
- 进度条只在 `stage` / `ok` / `err` 时变化；`info` 不推进度。

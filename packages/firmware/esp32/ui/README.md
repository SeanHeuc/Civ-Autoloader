# Civ-Autoloader 界面

`index.html` 是**独立可预览**的版本：直接用浏览器打开就能看到两个阶段的
完整流程（由 `runDemo()` 驱动，不需要主机）。

游戏内实际运行的是 `packages/userland/lib/ui.mjs`（`third_party/CivSwitchFS/src/core/ui.mjs`
只是转发），它是同一套样式的 JS 实现——因为 payload 在主机自己的 WebKit
视图里跑，不能加载外部文件。**两者要保持同步**：改配色或文案时两边一起改。
本预览是设计稿，可能落后于运行时文案；以 `lib/ui.mjs` 和 `lib/log-levels.mjs`
为准。

## 为什么是"完全接管"

`ui.mjs` 会：

1. 删除 CivSwitchFS 自己的日志面板（`[aria-label="CivSwitchFS logs"]`、
   `[aria-label="CivSwitchFS status"]`）和原生 `<pre>`；
2. 通过 `setLogPolicy()` 接管 payload 的全部日志；
3. 只渲染下表里列出的阶段，其他全部丢弃（`setVerbose(true)` 可放开）。

所以主机的屏幕上**只有我们的界面**。

## 两个阶段

第一阶段是**装存档**（`RUNNING PERSIST` → `PERSIST INSTALL DONE`），
第二阶段是 **Load Game → FS payload → kaiHEN**。

阶段切换时会插入一条分隔标题：

```
--- Installing the autoloader save ---
--- Load Game: FS payload and kaiHEN ---
```

## 第一阶段文案（已有）

| 事件 | 颜色 | 进度 | 显示文字 |
|---|---|---|---|
| `UDP PAYLOAD CHANNEL :9027` | 灰 | — | 原样 |
| `RUNNING PERSIST` | 黄 | 55% | Installing the autoloader save... |
| `persistence installer ready` | 灰 | 62% | — |
| `PERSIST RETURNED` | 灰 | 70% | — |
| `PERSIST INSTALL DONE` | 绿 | 80% | Save installed. |
| `Installed. Restart the game` | 绿 | 100% | **Autoloader installed.** |

## 第二阶段文案（本次新增）

原则同第一阶段：过程一条黄，完成一条灰或绿，失败一条红，**结尾必须是一条
绿色或红色的结论**。

| 事件 | 颜色 | 进度 | 显示文字 |
|---|---|---|---|
| `AUTOLOADER: BUILD:` | 灰 | 4% | — |
| `Preparing file-system access...` | 黄 | 10% | Preparing file-system access... |
| `File-system access ... ready` | 灰 | 18% | File-system access ready. |
| `Checking the canary window` | 黄 | 26% | Finding the race window... |
| `Canary did not flip` | 灰 | 26% | Race window missed; retrying... |
| `Installing the memory alias` | 黄 | 38% | Mapping memory... |
| `MEMORY ALIAS INSTALLED` | 灰 | 48% | Memory mapped. |
| `Preparing memory search` | 黄 | 56% | Searching memory... |
| `Verifying the memory address` | 黄 | 66% | Verifying the address... |
| `MEMORY ADDRESS VERIFIED` | 灰 | 72% | Memory address verified. |
| `Checking access to user storage` | 黄 | 84% | Checking user storage... |
| `USER STORAGE ACCESS VERIFIED` | 灰 | 88% | User storage access verified. |
| `You just Civ Sevened your machine` | 绿 | 90% | **File-system payload complete.** |
| `AUTOLOADER: handoff completed` | 灰 | 92% | — |
| `KAIHEN PREP: required SD files are present` | 灰 | 94% | SD layout verified. |
| `DONOR: captured` | 灰 | 96% | RO donor captured. |
| `HEN: boot sequence complete` | 绿 | 98% | **kaiHEN booted.** |
| `AUTOLOADER: kaiHEN installation complete` | 绿 | 100% | **Autoloader finished.** |

### 失败文案（红色，同时终止进度条）

| 事件 | 显示文字 |
|---|---|
| `AUTOLOADER: ERROR:` | Autoloader failed: ... |
| `AUTOLOADER: kaiHEN prepare failed` | kaiHEN preparation failed: ... |
| `AUTOLOADER: HEN: auto failed` | kaiHEN did not start: ... |
| `PROMOTION: failed` | Promotion failed: ... |
| `Attempt failed` | Promotion attempt failed: ... |
| `Cleanup failed` | Cleanup failed; another attempt is unsafe |
| `stopped responding` | The file-system service stopped responding |
| `is unavailable` | A required service is unavailable: ... |

## 需要注意的两点

**`Canary did not flip` 不是失败。** canary 未翻转是重试循环的正常现象，
一次成功的运行会经历很多次。它显示成灰色提示，不终止进度条。

**只有结尾才是结论。** 中间的 `err` 行会立刻把进度条切成红色并显示
`Failed`，因为那通常意味着本次尝试结束；如果后续重试成功，绿色结论会覆盖
状态栏。

## 调整文案

改 `src/core/ui.mjs` 里的 `STAGES` / `FAILURES` 数组：

```js
["PERSIST INSTALL DONE", 1, "ok", 80, "Save installed."],
//  ^匹配子串            ^阶段 ^颜色 ^进度 ^显示文字（null = 只更新进度）
```

`kind` 取值：`info`（灰）、`stage`（黄，进行中）、`ok`（绿）、`err`（红）。

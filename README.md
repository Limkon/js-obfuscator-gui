# JS 专业代码混淆器 GUI

同一套混淆能力，两种打包方式：

| 版本 | 产物 | 体积 | 依赖 | 适用系统 |
| --- | --- | --- | --- | --- |
| Electron 版（原有） | `dist/Obfuscator-GUI.exe`（portable） | ~80–100 MB | 自带 Chromium + Node | **Windows 10 / 11** |
| **原生版（新增）** | `native/build/Obfuscator-GUI-win7-x86.exe` / `-x64.exe` | **~3.5 MB** | **无**（静态链接，单文件） | **Windows 7 SP1 及以上** |

## 为什么原生版能跑在 Win7

* 不打包 Chromium：界面是纯 Win32 控件（Tab / 编辑框 / 复选框 / 下拉框 / 日志面板）。
* 不依赖 Node.js：用 [QuickJS](https://bellard.org/quickjs/) 作为内嵌 JS 引擎，运行打包后的
  `javascript-obfuscator` + `@babel`（与 Electron 版完全相同的混淆引擎与自定义 AST 规则）。
* 不依赖 .NET / WebView2 / VC 运行库：静态链接，只需系统自带的 `kernel32/user32/gdi32/comctl32/comdlg32/ole32/shell32`。
* 只用到 Win7 起就存在的 API（`_WIN32_WINNT 0x0601`），附带 manifest 支持 Win7 视觉样式与高 DPI。
* 混淆在后台线程执行，大文件处理时界面不假死。

## 构建

```bash
npm install                 # 需要 javascript-obfuscator / @babel/* / esbuild
npm run build:engine        # 只生成引擎头文件 native/engine/engine_js_g.h
npm run build:win7          # 生成 x86 + x64 单文件 exe（需要 zig 在 PATH 中）
```

`build:win7` 使用 `zig cc -target x86-windows-gnu / x86_64-windows-gnu` 交叉编译，
因此在 Windows / Linux / macOS 上都能产出 Windows 程序。CI 见
`.github/workflows/Build-Win7-Native.yml`（手动触发，产物在 Actions 的 Artifacts 里）。

## v2 界面（自绘，跟随原版 index.html 的视觉）

* 全部控件 GDI 手绘：白色圆角卡片、#e1e4e8 细边框、绿色主色 #8ccf98，
  复选框、下拉框、Tab 都是自绘，不再使用系统老样式。
* 5 个卡片式参数分组：基础设置 / 混淆强度 / 运行环境 / 高级设置。
* 日志面板为深色终端风格，带 `[HH:MM:SS]` 时间戳。
* 编译为 **Windows GUI 子系统**，运行时不会出现黑色命令行窗口。

## 原生版功能对照

* 粘贴代码 / 选择文件（支持把文件直接拖进窗口）/ 结果查看与复制
* 文件模式自动输出到源文件同目录的 `<原名>_obfuscated.js`（UTF-8 BOM）
* 自定义 AST 规则（敏感词、中文替换为字典 `_D.kN`）
* 运行环境：Browser / Browser(无 Eval) / Node.js / Node.js(纯净 - 无 Window，含 Worker 兼容补丁)
* Compact、Simplify、SelfDefending、DebugProtection、DisableConsoleOutput、
  NumbersToExpressions、SplitStrings、UnicodeEscapeSequence、RenameGlobals
* DeadCode 与 ControlFlowFlattening 及各自比例
* 标识符生成器：hexadecimal / mangled / mangled-shuffled / dictionary
* 域名锁定、保留字符串、保留变量名
* 三个快捷预设（默认 / 极简-体积最小 / 高强度）
* 实时日志面板（与 Electron 版相同的日志文案），体积统计

## 目录结构

```
main.js / preload.js / renderer.js / index.html   Electron 版
custom-ast.js                                     自定义 AST 规则（两个版本共用）
native/
  src/main_win32.c                                Win32 界面（原生版入口）
  src/main_cli.c                                  仅开发机自测用的命令行壳
  engine/bridge.js                                C <-> JS 桥接（请求/结果 JSON 协议）
  quickjs-amalgam.c                               QuickJS 引擎（MIT，见 LICENSE-quickjs.txt）
  include/quickjs.h
  res/app.rc / app.manifest / app.ico             图标与清单
scripts/build-native.mjs                          打包引擎 + 交叉编译脚本
```

## 已知限制

* Win7 上没有 `SetThreadDescription` 之类的现代 API，因此没有对线程命名。
* 单次处理建议 < 300 KB 源码；超大文件（>1 MB）在高强度选项下会比较慢（QuickJS 解释执行）。
* 原生版对 `debugProtection` 的输出与 Electron 版一致，但调试器行为取决于目标运行环境。

## 许可

QuickJS（MIT）、javascript-obfuscator（BSD-2-Clause）、Babel（MIT）等第三方许可文本见 `native/LICENSE-*.txt`。

## 参数区（v3，对齐设计稿）

参数区改为**扁平四栏 + 外层白卡**，与设计稿逐项对应：

| 栏 | 内容 |
| --- | --- |
| 混淆选项预设 | 单选：默认/高性能、低混淆/高性能、中等混淆/性能均衡、高混淆/低性能（切换即联动全部开关） |
| 基础设置 | 紧凑的代码、禁止格式化、禁止控制台调试、禁止控制台输出、数值转表达式、优化代码结构、分割字符串、转义 Unicode、重命名全局变量、重命名方法&属性；底部「启用自定义 AST 规则」＋ 敏感词输入框 ＋ 运行环境下拉 |
| 加密系数 | 注入死代码（阈值 0.4）、控制流平坦化（阈值 0.75）、变量加密规则、标识符名称生成器 |
| 高级设置 | 域名锁定、域名锁定重定向、强制转换字符串、保留字符串、保留变量名（后 4 个带「+」按钮） |

细节：

* 每个选项文字后的 **“?”** 悬停会弹出绿色系说明气泡（自绘提示窗，不用系统 tooltip，Win7 上样式一致）。
* 阈值输入框**跟随开关灰化**：未勾选「注入死代码 / 控制流平坦化」时输入框为禁用态，勾选后自动可用。
* 「+」按钮把当前输入内容加入对应列表并记入日志（域名锁定 / 强制转换字符串 / 保留字符串 / 保留变量名）。
* 新增生效选项：`renameProperties`（重命名方法&属性）、`forceTransformStrings`（强制转换字符串）、`domainLockRedirectUrl`（重定向地址）。
* 预设实测强度（同一段 115 B 源码）：默认 1627 B → 低混淆 1068 B → 中等 5457 B → 高强度 27320 B。

## 闪退修复（v3.1）

定位并修复了「混淆过程中闪退」的根因，并用 ASAN 复现验证。

### 根因：作业结构被错误释放（堆破坏）

`obf_core.c` 在线程收尾时对 `ObfJob*` 调用 `free(job)`，但调用方传进来的作业
未必是堆分配（CLI/测试传栈变量）。释放后堆元数据被破坏，紧接着的任意一次
`malloc/free` 就会触发 `munmap_chunk(): invalid pointer` 并**直接 abort**。
表现为：第一次混淆正常，第二次或点几次之后进程静默消失。

ASAN 原始报告：

```
ERROR: AddressSanitizer: attempting free on address which was not malloc()-ed
  #1 obf_free_job native/src/obf_core.c
Address ... is located in stack of thread T0 at offset 32 in frame 'main'
```

修复方式：`ObfJob` 增加 `heap_owned` 标记，只有显式标记为堆分配的作业才由引擎
释放结构本身；栈上作业只清理内部字段。压力测试从「第 2 次必崩」变为
**60 次连续混淆零错误、零泄漏**。

### 同时加固的其它隐患

| 位置 | 问题 | 处理 |
| --- | --- | --- |
| 日志绘制 `draw_log` | 每次 PAINT 都 malloc 两个数组且不检查失败；首行未初始化即可能被读取 | 改为**零分配**的尾部回溯绘制，只画最后 N 行 |
| 日志缓冲 | `realloc` 失败后继续写入越界 | 失败即丢弃该条日志 |
| 控件访问 | `GWLP_USERDATA` 被无条件当 `UiControl*` 解引用 | 新增 `ctl_of()`，先校验窗口类名 |
| 每 150ms 提示定时器 | 对 `WindowFromPoint` 返回的任意窗口取 USERDATA（含系统编辑框）→ 野指针 | 走 `ctl_of()` 校验，非法窗口直接忽略 |
| 控件销毁 | `UiControl`、下拉项、日志缓冲从不释放 | `WM_NCDESTROY` 统一释放 |
| 下拉列表 | owner 已销毁仍 `InvalidateRect`/`SendMessage` | 全部加 `IsWindow` 保护 |
| 主窗口绘制 | 最小化（宽高为 0）时 `CreateCompatibleBitmap(0,0)` 失败后继续 `SelectObject` | 尺寸检查 + 失败分支 |
| `PostMessage` 失败 | 日志/结果内存泄漏 | 失败即就地释放 |
| 结果写盘 | `WideCharToMultiByte` 返回负值或 malloc 失败仍写入 | 检查并跳过写盘，日志报错 |
| 引擎回调 | `log` 回调为 NULL 时引擎调用会跳到 0 地址 | 始终注入真实函数 |

### 新增：崩溃自动记录

若仍发生异常，程序会在 **exe 同目录**写一个 `crash.log`，内容形如：

```
CRASH
code=0xC0000005
address=0x00000000
```

把这个文件内容反馈给我即可精确定位。

### 新增：处理中状态

点击「混淆加密」后按钮变灰显示「处理中…」，状态栏显示「正在混淆，请稍候…」，
避免重复点击叠加任务。

## 输出被截断修复（v3.2）

用户反馈：343 KB 的 `_worker.js` 混淆后只得到 **499 字节**，且内容在半句中间断掉。

### 根因：UTF-8 → wchar_t 转换遇非法字节即截断

引擎侧其实算出了完整结果（`obfuscatedSize` 报告的字节数与真实输出一致），
但把结果从 UTF-8 转成宽字符时用了系统 API：

```c
MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);   /* Windows */
mbstowcs(w, s, n);                              /* POSIX */
```

这两个 API 遇到**一个**非法 UTF-8 字节序列就会停下。javascript-obfuscator /
babel 生成的代码里含 `\xNN` 形式的十六进制转义，解码后会形成孤立的高位字节，
于是转换在 4 万字符处中断——这正是「输出只有一小段」。

实测对比（同一份 `_worker.js`）：

| 阶段 | 长度 |
| --- | --- |
| 引擎返回的 JSON | 372,074 字节 ✅ |
| `json_string_dup` 解出的 code | 366,563 字节 ✅ |
| `utf8_to_wide` 转换后 | **22,281 字符** ❌ ← 断在这里 |

### 修复

1. `utf8_to_wide` 改为**手写容错解码**：非法序列按单个 `U+FFFD` 处理并前进 1
   字节，绝不丢尾巴；Windows 上正确拆分代理对（emoji/生僻字）。
2. `json_string_dup` 重写：补全 `\/` 转义、`\u` 后的容量检查、代理对校验，
   非法转义宁可返回 NULL 也不输出半截；`\xNN` 不再被错误当成十六进制吞掉。
3. 请求发送方向 `json_str`：不再因 `WideCharToMultiByte` 返回 0 而把整段源码
   当空串发出去。

### 验证（真实文件，全部 `node --check` 通过）

| 用例 | 输入 | 输出 | 完整性 |
| --- | --- | --- | --- |
| `_worker.js` 默认档 | 343,910 B | 361,556 字符 | 结尾 `export{index_default as default};` ✅ |
| `_worker.js` 中等档 | 343,910 B | 361,970 字符 | 同上 ✅ |
| `_worker.js` 高强度档 | 343,910 B | 361,841 字符 | 同上 ✅ |
| `_worker.js` AST 模式 | 343,910 B | 480,088 字符 | 同上 ✅ |
| 中文/emoji 源码 | 7,107 字符 | 11,996 字符 | `globalThis['输出']=处理(配置['名称'])` 保留 ✅ |

### 顺带修复：结果区无法显示长文本

`UICM_SETTEXT` 对多行编辑框先把文本截断到 512 字符的 `c->text` 再转发，
导致**界面上**也只能看到前 500 字。现在多行框直接把完整文本交给内部 EDIT，
并且读取改用 `WM_GETTEXT` + `WM_GETTEXTLENGTH`（`GetWindowText` 对跨进程窗口
有 32 KB 上限）。

---

## 修复「一混淆就无响应」（v3.3）

### 现象
打开 `_worker.js` 点「混淆加密」后，窗口变灰、标题栏显示「未响应」，只能强杀进程。

### 根因
问题不在混淆算法，而在**结果区的绘制**。

实测同一文件的输出形态：

| 预设 | 输出字符数 | 行数 | **最长行** | 耗时 |
| --- | --- | --- | --- | --- |
| 默认 | 361,357 | 3 | **361,051** | 9.8 s |
| 高强度 | 1,605,218 | 3 | **1,604,912** | 35 s |

`compact: true` 会把整个文件压成极少数几行。原先的编辑框带 `ES_MULTILINE | ES_AUTOVSCROLL` 却**没有** `ES_AUTOHSCROLL`，于是编辑框必须为一个 36 万（甚至 160 万）字符的**单行**计算折行布局 —— 这个计算量足以让 UI 线程卡死几十秒到数分钟，系统就把窗口标成「未响应」。

CLI 侧同一文件 10~35 秒内正常出结果，证明引擎本身没问题。

### 修复（三个层次）

1. **不再折行**：编辑框加上 `WS_HSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL`。
2. **显示用软换行**：新增 `soft_wrap()`，超过 4000 字符的行会被插入**仅用于显示**的换行符。160 万字符的单行变成约 403 行 × 4000 字符，绘制压力下降几个数量级。
   - 读取时用 `soft_unwrap()` 把插入的换行按同样的列计数规则剥掉，**复制/统计拿到的仍是原始文本**。保存文件直接用引擎返回的 `res->code`，完全不经过编辑框。
3. **写入时关闭重绘**：`WM_SETREDRAW` 包裹 `SetWindowTextW`，避免逐段重排时反复刷新。

### 附带改进

- **耗时提示**：混淆过程中状态栏显示「正在混淆，已用时 N 秒，请稍候…」，长任务不再像死机。
- **内存上限**：`JS_SetMemoryLimit` 限制引擎堆内存（x64 1 GB / x86 640 MB）。32 位地址空间只有 2 GB，超限时抛出可恢复的 OutOfMemory 错误并弹提示，**而不是把整机拖到无响应**。

### 验证

| 项目 | 结果 |
| --- | --- |
| 4 档预设（343 KB 输入） | 360,920 / 361,515 / 361,488 / 362,081 字符，尾部均为 `export{index_default as default};` |
| 高强度档 | 1,605,218 字符，35 s 正常完成 |
| 软换行边界 | 短文本原样返回；10,000 字符 → 3 行，最长 4000；字符零丢失 |
| `--smoke` | 1547 B，通过 |

---

## 全量代码审计（v3.4）

对全部 3,900 行 C / JS 源码做了一次逐文件审计，重点排查内存安全、整数溢出、
编码转换与线程生命周期。以下问题**已全部修复**。

### 内存安全与崩溃

| 问题 | 位置 | 后果 | 修复 |
| --- | --- | --- | --- |
| `malloc(size + 1)` 当 `size == 0xFFFFFFFF` | 文件读取 | 回绕成 0 字节缓冲区后 `ReadFile` 写入 4 GB | 改用 `GetFileSizeEx` + 32 MB 上限 |
| `ReadFile` 返回值未检查，`malloc` 结果未判空 | 文件读取 | 读失败时解码未初始化内存 | 两者都检查，失败给明确提示 |
| `buf_add` 的 `realloc` 失败直接覆盖指针 | 请求拼装 | 泄漏 + 后续写 NULL | 失败保留原缓冲区并返回错误 |
| `(logLen + need + 2) * 2` 整数回绕 | 日志缓冲 | 负数 `newCap` → `realloc` 巨量申请 | 改用 `long long` 并设 8M 字符上限 |
| `create()` 的 `calloc` 未判空即解引用 | 控件创建 | 内存耗尽时立刻访问违例 | 判空返回 NULL，调用方逐层检查 |
| `wsprintfW` 的目标缓冲未判空 | 日志时间戳 | 内存紧张时崩溃 | 判空后丢弃该条日志 |
| `wcsstr` 在日志行内扫描越界 | 日志着色 | 读到 `logLen` 之后的内容 | 新增 `wline_has()`，严格按行长度查找 |

### 编码与内容正确性

| 问题 | 后果 | 修复 |
| --- | --- | --- |
| `\uD800\u0041` 这类畸形代理对 | 算出 0x2441，写出错误的 4 字节 UTF-8 | 校验低代理必须落在 `0xDC00-0xDFFF`，否则降级为 U+FFFD |
| 孤立代理直接返回 NULL | 整个混淆结果丢失 | 降级为 U+FFFD，保留其余文本 |
| `soft_unwrap` 丢弃 `\r` | **CRLF 文件复制出来变成 LF** | `\r` 原样保留，且不计入列宽 |
| 查找扩展名用 `wcsrchr(out, L'.')` | 目录名带点时截错路径 | 只在最后一个 `\` 之后找点 |
| `Number(x) \|\| 默认值` | 用户填的 `0` 被悄悄改成默认值 | 新增 `num()`，显式判空并夹到 `(0,1]` |
| `AST` 未定义时 `typeof` 保护缺失 | 关闭 AST 时抛 ReferenceError | 加 `typeof AST !== 'undefined'` 判断 |

### 线程与生命周期

| 问题 | 后果 | 修复 |
| --- | --- | --- |
| 混淆中关闭窗口后引擎仍调用 `finish_job` | 访问已销毁控件 | `WM_DESTROY` 先等引擎收工（最多 10 s），之后 `g_hwnd = NULL` |
| 窗口销毁时后台线程仍存活 | 进程带线程退出，可能写坏文件 | 同上，收工后才 `PostQuitMessage` |
| `json_key` 用 `strstr` 匹配 | 若 `code` 值里含 `"ok":` 会误判 | 改为按 JSON 语法逐层跳过字符串，只在顶层取键 |

### 健壮性与体验

- **文件过大会明确拒绝**（32 MB 上限）而不是把 32 位进程撑爆。
- **UTF-16 LE/BE BOM 支持**：从记事本另存的文件现在能正确打开（原先只有 UTF-8 BOM）。
- **窗口极小时不再算出负宽度**：`layout()` 钳到 640×480 最小尺寸，`g_colW` 不低于 80。
- **控件创建失败立即中止**：`create_children()` 返回 -1 让 `CreateWindowExW` 失败，不再带病运行。
- **字符统计防抖**：输入框每次按键都全量复制 34 万字符并做 UTF-8 换算，改为停手 150 ms 后算一次。
- **构建脚本检查 zig**：缺失时给出安装提示而不是抛底层异常。

### 验证

| 项目 | 结果 |
| --- | --- |
| ASAN + UBSAN（4 档预设 / 中文 emoji / AST / 特殊字符） | **零报告** |
| ASAN 连续 20 次运行 | 零报告 |
| `json_key` 模糊测试（4000 组随机字节 + 全部截断变体） | 零崩溃 |
| `json_string_dup` / `utf8_to_wide` 模糊测试（各 5000 组随机字节） | 零崩溃 |
| 代理对专项（正常对 / 孤立高 / 孤立低 / 畸形组合） | 全部正确 |
| CRLF/LF 往返测试（6 种换行分布，含 160 万字符） | 全部无损 |
| 4 档预设回归 | 全部 `ok=1`，尾部完整 |

删除的死代码：`file_to_wide`、`wide_to_file`、`json_quote`、`StrBuf`/`sb_init`/`sb_add`
（共 115 行，零调用，其中 `file_to_wide` 还带着上面那个整数溢出隐患）。

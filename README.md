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

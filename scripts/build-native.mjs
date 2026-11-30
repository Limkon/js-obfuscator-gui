#!/usr/bin/env node
/**
 * build-native.mjs
 * ---------------------------------------------------------------
 * 构建「免运行时」版本：
 *   1. 用 esbuild 把 javascript-obfuscator + @babel 打包成纯 IIFE 脚本
 *   2. 拼上 native/engine/bridge.js（C 与 JS 之间的调用约定）
 *   3. 生成 C 数组头文件 native/engine/engine_js_g.h
 *   4. 调 zig cc 编译出 Win7 可用的 qjs x86 / x64 单文件 exe
 *
 * 用法：
 *   node scripts/build-native.mjs                # 只生成 engine_js_g.h
 *   node scripts/build-native.mjs --build        # 生成头文件并交叉编译 windows exe
 *   node scripts/build-native.mjs --build --run  # 额外编译一个 Linux 版做本机自测
 */
import { build } from 'esbuild';
import fs from 'node:fs';
import path from 'node:path';
import url from 'node:url';
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const pkgRoot = path.resolve(path.dirname(require.resolve('javascript-obfuscator/package.json')), '..');
const obfBrowser = path.join(pkgRoot, 'javascript-obfuscator', 'dist', 'index.browser.js');

const root = path.resolve(path.dirname(url.fileURLToPath(import.meta.url)), '..');
const nativeDir = path.join(root, 'native');
const outDir = path.join(nativeDir, 'build');
const args = process.argv.slice(2);
const doBuild = args.includes('--build');
const doRun = args.includes('--run');

fs.mkdirSync(outDir, { recursive: true });

/* ------------------------------------------------------------------ */
/* 1. 打包 JS 引擎                                                     */
/* ------------------------------------------------------------------ */

const obfEntry = path.join(outDir, 'obf-entry.js');
fs.writeFileSync(obfEntry, `module.exports = require(${JSON.stringify(obfBrowser)});\n`);

const astEntry = path.join(outDir, 'ast-entry.js');
fs.writeFileSync(
  astEntry,
  `module.exports = { applyCustomRules: require(${JSON.stringify(path.join(root, 'custom-ast.js'))}) };\n`
);

async function bundle(entry, globalName, outfile) {
  await build({
    entryPoints: [entry],
    bundle: true,
    platform: 'browser',
    format: 'iife',
    globalName,
    minify: true,
    legalComments: 'none',
    target: ['es2017'],
    outfile,
    logLevel: 'error'
  });
  return fs.statSync(outfile).size;
}

const obfSize = await bundle(obfEntry, 'OBF', path.join(outDir, 'obf.iife.js'));
const astSize = await bundle(astEntry, 'AST', path.join(outDir, 'ast.iife.js'));
console.log(`[engine] javascript-obfuscator: ${(obfSize / 1048576).toFixed(2)} MB`);
console.log(`[engine] custom-ast (babel):   ${(astSize / 1048576).toFixed(2)} MB`);

/* ------------------------------------------------------------------ */
/* 2. 拼接 bridge.js -> engine.js                                      */
/* ------------------------------------------------------------------ */

const bridge = fs.readFileSync(path.join(nativeDir, 'engine', 'bridge.js'), 'utf8');
const shim = [
  '/* QuickJS 没有 window/self/document，先造一个最小全局环境 */',
  'var globalThisRef = this;',
  'if (typeof globalThisRef.self === "undefined") globalThisRef.self = globalThisRef;',
  'if (typeof globalThisRef.window === "undefined") globalThisRef.window = globalThisRef;',
  'if (typeof globalThisRef.console === "undefined") globalThisRef.console = { log: function () {}, info: function () {}, warn: function () {}, error: function () {}, debug: function () {}, trace: function () {}, group: function () {}, groupEnd: function () {}, time: function () {}, timeEnd: function () {}, table: function () {} };',
  'if (typeof globalThisRef.document === "undefined") { globalThisRef.document = { createElement: function () { return { appendChild: function () {}, getContext: function () {} }; } }; }',
  'if (typeof globalThisRef.navigator === "undefined") globalThisRef.navigator = { userAgent: "qjs" };',
  ''
].join('\n');

const engineJs = [
  shim,
  fs.readFileSync(path.join(outDir, 'obf.iife.js'), 'utf8'),
  '\n',
  fs.readFileSync(path.join(outDir, 'ast.iife.js'), 'utf8'),
  '\n',
  bridge
].join('\n');

fs.writeFileSync(path.join(outDir, 'engine.js'), engineJs);
console.log(`[engine] engine.js 合并完成: ${(Buffer.byteLength(engineJs) / 1048576).toFixed(2)} MB`);

/* ------------------------------------------------------------------ */
/* 3. 生成 C 头文件                                                    */
/* ------------------------------------------------------------------ */

function toCArray(buf, name) {
  const parts = [];
  const CHUNK = 4096;
  for (let i = 0; i < buf.length; i += CHUNK) {
    const slice = buf.subarray(i, i + CHUNK);
    let line = '';
    for (const b of slice) line += b + ',';
    parts.push(line);
  }
  return `static const unsigned char ${name}[] = {\n${parts.join('\n')}\n};\nstatic const unsigned int ${name}_len = ${buf.length - 1}u; /* 末尾的 0 不计入 */\n`;
}

/* 末尾必须补一个 NUL：QuickJS 的 next_token 会向前多看 1 个字节，
   没有终止符就会读越界（表现为随机的 "xxx is not defined"）。 */
const engineBuf = Buffer.concat([Buffer.from(engineJs, 'utf8'), Buffer.from([0])]);
const header = `/* 由 scripts/build-native.mjs 自动生成，请勿手工编辑 */
#ifndef ENGINE_JS_G_H
#define ENGINE_JS_G_H
${toCArray(engineBuf, 'ENGINE_JS')}
#endif
`;
fs.writeFileSync(path.join(nativeDir, 'engine', 'engine_js_g.h'), header);
console.log(`[engine] 已写出 native/engine/engine_js_g.h (${(engineBuf.length / 1048576).toFixed(2)} MB)`);

/* ------------------------------------------------------------------ */
/* 4. 交叉编译                                                        */
/* ------------------------------------------------------------------ */

const zig = process.env.ZIG || 'zig';
const sources = [
  path.join(nativeDir, 'src', 'main_win32.c'), /* 界面 */
  path.join(nativeDir, 'src', 'ui_controls.c'), /* 自绘控件 */
  path.join(nativeDir, 'src', 'ui_draw.c'),     /* GDI 绘制辅助 */
  path.join(nativeDir, 'src', 'obf_core.c'),    /* 引擎宿主 */
  path.join(nativeDir, 'res', 'app.rc'),        /* 图标 + manifest */
  path.join(nativeDir, 'quickjs-amalgam.c')     /* QuickJS */
];
const commonFlags = [
  '-O2',
  '-w',
  '-municode',
  '-I', path.join(nativeDir, 'include'),
  '-I', path.join(nativeDir, 'src'),
  '-I', path.join(nativeDir, 'engine'),
  '-I', path.join(nativeDir, 'res')
];

function compile(target, outfile) {
  try {
    execFileSync(zig, ['version'], { stdio: 'pipe' });
  } catch {
    console.error(`[错误] 找不到 zig 编译器（当前: ${zig}）`);
    console.error('       请安装 zig 后重试，或用 ZIG=/path/to/zig 指定路径。');
    console.error('       pip install ziglang   或   从 ziglang.org 下载');
    process.exit(1);
  }
  execFileSync(
    zig,
    ['cc', '-target', target, ...commonFlags, '-o', outfile, ...sources, '-static',
      /* -Wl,--subsystem,windows 必须显式传：否则 zig 会按 GCC 默认产出控制台程序，
         运行时后面就会挂一个黑色 cmd 窗口 */
      '-Wl,--subsystem,windows', '-Wl,--gc-sections',
      '-lmingw32', '-lgdi32', '-luser32', '-lcomdlg32', '-lcomctl32', '-lole32', '-lshell32',
      '-ladvapi32'],
    { stdio: 'inherit' }
  );
  const size = fs.statSync(outfile).size;
  console.log(`[zig] ${path.basename(outfile)}  ${(size / 1048576).toFixed(2)} MB  (${target})`);
}

if (doBuild) {
  compile('x86-windows-gnu', path.join(outDir, 'Obfuscator-GUI-win7-x86.exe'));
  compile('x86_64-windows-gnu', path.join(outDir, 'Obfuscator-GUI-win7-x64.exe'));
}

if (doRun) {
  /* 引擎宿主是纯 C + QuickJS，同一个 obf_core.c 也能在开发机上编译，
     用来做“改界面后引擎没坏”的回归自测。 */
  execFileSync('cc', ['-O2', '-w', '-DSTANDALONE_CLI=1',
    '-I', path.join(nativeDir, 'include'), '-I', path.join(nativeDir, 'src'), '-I', path.join(nativeDir, 'engine'),
    '-o', path.join(outDir, 'obf-cli'), path.join(nativeDir, 'src', 'main_cli.c'),
    path.join(nativeDir, 'src', 'obf_core.c'), path.join(nativeDir, 'quickjs-amalgam.c'),
    '-lm', '-lpthread'], { stdio: 'inherit' });
  console.log('[cc] 本机 CLI 自测版已生成: native/build/obf-cli');
}

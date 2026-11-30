/* ------------------------------------------------------------------
 * bridge.js —— C 主程序与混淆引擎之间的唯一接口
 *
 * 由 scripts/build-native.mjs 拼接在 OBF / AST 两个打包产物之后，
 * 运行在 QuickJS 中。约定：
 *   - 全局 __request : JSON 字符串（C 端填好）
 *   - 全局 log(msg)  : C 端注入的函数，把日志打到界面
 *   - 全局 __obfuscate(): 返回 JSON 字符串给 C 端
 *
 * 返回值结构:
 *   { ok:true, code:"...", stats:{originalSize,obfuscatedSize}, savedPath:"..." }
 *   { ok:false, error:"..." }
 * ------------------------------------------------------------------ */
/* QuickJS 只注入 log；javascript-obfuscator 内部会调用 console.*，这里补一个 */
(function (G) {
  if (typeof G.console === 'undefined') {
    var noop = function () {};
    G.console = { log: noop, info: noop, warn: noop, error: noop, debug: noop, trace: noop };
  }
})(typeof globalThis !== 'undefined' ? globalThis : this);

(function () {
  var G = typeof globalThis !== 'undefined' ? globalThis : this;

  /* 同时接受短代码（原生界面发送）与中文标签（兼容旧调用） */
  var TARGETS = {
    'browser': 'browser',
    'browser-no-eval': 'browser-no-eval',
    'node': 'node',
    'node-pure': 'node-pure',
    'Browser (浏览器)': 'browser',
    'Browser (无 Eval)': 'browser-no-eval',
    'Node.js (通用)': 'node',
    'Node.js (纯净 - 无 Window)': 'node-pure'
  };

  var CF_PATCH =
    'var window = typeof window !== "undefined" ? window : (typeof globalThis !== "undefined" ? globalThis : (typeof self !== "undefined" ? self : {}));\n' +
    'var document = typeof document !== "undefined" ? document : { createElement: function(){ return { appendChild: function(){}, getContext: function(){} }; } };\n';

  function out(msg) {
    if (typeof G.log === 'function') {
      try { G.log(String(msg)); } catch (e) {}
    }
  }

  function estimateUtf8(str) {
    /* 粗略字节数：C 端最终会用真实长度覆盖，这里仅用于日志 */
    var n = 0;
    for (var i = 0; i < str.length; i++) {
      var c = str.charCodeAt(i);
      n += c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
    }
    return n;
  }

  G.__obfuscate = function () {
    var t0 = Date.now();
    var req;
    try {
      req = JSON.parse(G.__request);
    } catch (e) {
      return JSON.stringify({ ok: false, error: '请求解析失败: ' + e });
    }

    try {
      var code = req.code || '';
      if (!code || !code.replace(/\s/g, '')) throw new Error('代码为空');

      var originalSize = estimateUtf8(code);
      out('>>> 开始混淆流程');

      /* --- Phase 1: 自定义 AST 规则 --- */
      if (req.enableCustomAST) {
        out('>>> [Phase 1] 执行自定义 AST 混淆（敏感词/中文 -> 字典）');
        try {
          var rules = (typeof AST !== 'undefined' && AST && AST.applyCustomRules)
            ? AST.applyCustomRules : null;
          if (!rules) throw new Error('AST 模块未加载');
          code = rules(code, { sensitiveWords: req.astKeywords || [] });
        } catch (astErr) {
          out('!!! AST 处理异常，降级使用源码: ' + astErr);
        }
      }

      /* --- Phase 2: 通用混淆 --- */
      var target = TARGETS[req.target] || 'browser';
      var options = {
        target: target === 'node-pure' ? 'node' : target,
        compact: !!req.compact,
        selfDefending: !!req.selfDefending,
        debugProtection: !!req.debugProtection,
        disableConsoleOutput: !!req.disableConsoleOutput,
        numbersToExpressions: !!req.numbersToExpressions,
        simplify: !!req.simplify,
        splitStrings: !!req.splitStrings,
        unicodeEscapeSequence: !!req.unicodeEscapeSequence,
        renameGlobals: !!req.renameGlobals,
        renameProperties: !!req.renameProperties,
        deadCodeInjection: !!req.deadCodeInjection,
        deadCodeInjectionThreshold: num(req.deadCodeInjectionThreshold, 0.4),
        controlFlowFlattening: !!req.controlFlowFlattening,
        controlFlowFlatteningThreshold: num(req.controlFlowFlatteningThreshold, 0.75),
        identifierNamesGenerator: cleanNames(req.identifierNamesGenerator),
        domainLock: req.domainLock || [],
        domainLockRedirectUrl: req.domainLockRedirectUrl || 'about:blank',
        reservedStrings: req.reservedStrings || [],
        reservedNames: req.reservedNames || [],
        forceTransformStrings: req.forceTransformStrings || [],
        ignoreRequireImports: true
      };

      /* node / node-pure 都不应带浏览器专属选项 */
      if (target === 'node' || target === 'node-pure') {
        delete options.domainLock;
      }
      if (target === 'node-pure') {
        out('>>> [模式] 适配 Cloudflare Worker / 无 Window 环境');
        options.debugProtection = false;
        options.selfDefending = false;
        options.splitStrings = false;
        options.domainLock = [];
        delete options.domainLockRedirectUrl;
      }
      if (req.enableCustomAST && req.simplify) {
        out('>>> [提示] 已开启 Simplify，若关键词被还原请关闭"优化代码结构"');
      }

      out('>>> [Phase 2] 执行通用混淆 (target=' + options.target + ')');
      var result = OBF.obfuscate(code, options);
      var obfuscated = result.getObfuscatedCode();

      /* 与 Electron 版保持一致：Worker 兼容补丁永远加在最前面 */
      obfuscated = CF_PATCH + obfuscated;

      var stats = { originalSize: originalSize, obfuscatedSize: estimateUtf8(obfuscated) };
      out('>>> 完成，用时 ' + (Date.now() - t0) + ' ms');

      return JSON.stringify({
        ok: true,
        code: obfuscated,
        stats: stats
      });
    } catch (err) {
      out('!!!! 混淆失败: ' + (err && err.message ? err.message : err));
      return JSON.stringify({ ok: false, error: String((err && err.stack) || err) });
    }
  };

  /* Number(x) || 默认值 会把用户明确填的 0 悄悄换成默认值，
     而且 NaN/负数/超过 1 的值会直接抛给引擎。这里统一夹到 (0,1]。 */
  function num(v, def) {
    var n = Number(v);
    if (v === null || v === undefined || v === '' || !isFinite(n) || n <= 0) return def;
    return n > 1 ? 1 : n;
  }

  function cleanNames(v) {
    var allowed = ['hexadecimal', 'mangled', 'mangled-shuffled', 'dictionary'];
    return allowed.indexOf(v) >= 0 ? v : 'hexadecimal';
  }
})();

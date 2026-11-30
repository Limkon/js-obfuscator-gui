/* ------------------------------------------------------------------
 * main_win32.c —— Obfuscator GUI (Win7 免运行时版)
 *
 * 单个 exe：不含 Electron / Node / Chromium / WebView2 / .NET。
 * 静态链接，无需安装任何运行库，Windows 7 SP1 及以上可直接双击运行
 * （提供 x86 与 x64 两个版本）。
 *
 *   界面 : 纯 Win32 控件
 *   引擎 : 内嵌 QuickJS，运行打包后的 javascript-obfuscator + Babel
 *   线程 : 混淆在后台线程执行，界面不卡死
 * ------------------------------------------------------------------ */
#define _WIN32_WINNT 0x0601 /* Windows 7 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <ole2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"
#include "engine_js_g.h"
#include "resource.h"

#define APP_TITLE L"JS 专业代码混淆器 (Win7 免运行时版)"
#define WM_APP_LOG (WM_APP + 1)
#define WM_APP_DONE (WM_APP + 2)

#define CTRL_TAB 1000
#define CTRL_ED_INPUT 1001
#define CTRL_BTN_CLEAR 1002
#define CTRL_BTN_PICK 1003
#define CTRL_ST_FILE 1004
#define CTRL_ED_RESULT 1005
#define CTRL_BTN_COPY 1006
#define CTRL_BTN_RUN 1007
#define CTRL_ST_STATUS 1008
#define CTRL_LOG 1009
#define CTRL_ST_SIZES 1010
#define CTRL_LBL_CONFIG 1011
#define CTRL_LBL_LOG 1012

#define CFG_BASE 2000
enum {
    CFG_CHK_AST = CFG_BASE,
    CFG_ED_ASTKW,
    CFG_CHK_SIMPLIFY,
    CFG_CHK_COMPACT,
    CFG_CHK_SELFDEF,
    CFG_CHK_DEBUG,
    CFG_CHK_NOCONSOLE,
    CFG_CHK_NUMBERS,
    CFG_CHK_SPLIT,
    CFG_CHK_UNICODE,
    CFG_CHK_RENAMEGLOBAL,
    CFG_LBL_TARGET,
    CFG_CB_TARGET,
    CFG_LBL_NAMES,
    CFG_CB_NAMES,
    CFG_CHK_DEAD,
    CFG_ED_DEAD,
    CFG_CHK_FLATTEN,
    CFG_ED_FLATTEN,
    CFG_ED_RESERVED_S,
    CFG_ED_RESERVED_N,
    CFG_ED_DOMAIN,
    CFG_CB_PRESET
};

/* ------------------------------------------------------------------ */
/* 全局状态                                                            */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HFONT g_fontUi, g_fontCode, g_fontBold;
static HBRUSH g_brLog;
static int g_dpi = 96;

static HWND g_tab, g_page[3];
static HWND g_edInput, g_edResult, g_btnRun, g_btnCopy, g_btnClear, g_btnPick;
static HWND g_stFile, g_stStatus, g_stSizes, g_log, g_lblConfig, g_lblLog;

static HWND g_chkAst, g_edAstKw, g_chkSimplify, g_chkCompact, g_chkSelfDef,
    g_chkDebug, g_chkNoConsole, g_chkNumbers, g_chkSplit, g_chkUnicode,
    g_chkRenameGlobal, g_cbTarget, g_cbNames, g_chkDead, g_edDead,
    g_chkFlatten, g_edFlatten, g_edReservedS, g_edReservedN, g_edDomain,
    g_cbPreset;
static HWND g_lblTarget, g_lblNames;
static HWND g_cfgWidgets[32];
static int g_cfgCount = 0;

static int g_mode = 0; /* 0=粘贴 1=文件 2=结果 */
static wchar_t g_selectedFile[MAX_PATH * 4] = {0};
static int g_busy = 0;

#define SC(x) MulDiv((x), g_dpi, 96)

/* ------------------------------------------------------------------ */
/* 字符串 / 文件工具                                                    */
/* ------------------------------------------------------------------ */
static wchar_t *file_to_wide(const wchar_t *path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, read = 0;
    char *buf;
    int wlen;
    wchar_t *wbuf;
    unsigned char *p;
    DWORD off = 0;

    if (h == INVALID_HANDLE_VALUE) return NULL;
    size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE) { CloseHandle(h); return NULL; }
    buf = (char *)malloc(size + 1);
    if (!buf) { CloseHandle(h); return NULL; }
    ReadFile(h, buf, size, &read, NULL);
    CloseHandle(h);
    buf[read] = 0;

    p = (unsigned char *)buf;
    /* 跳过 UTF-8 BOM */
    if (read >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) off = 3;

    wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, buf + off, (int)(read - off), NULL, 0);
    if (wlen <= 0) {
        /* 不是合法 UTF-8：按系统 ANSI 代码页解码，保证老文件也能打开 */
        wlen = MultiByteToWideChar(CP_ACP, 0, buf, (int)read, NULL, 0);
        wbuf = (wchar_t *)malloc((wlen + 1) * sizeof(wchar_t));
        if (wbuf) {
            MultiByteToWideChar(CP_ACP, 0, buf, (int)read, wbuf, wlen);
            wbuf[wlen] = 0;
        }
    } else {
        wbuf = (wchar_t *)malloc((wlen + 1) * sizeof(wchar_t));
        if (wbuf) {
            MultiByteToWideChar(CP_UTF8, 0, buf + off, (int)(read - off), wbuf, wlen);
            wbuf[wlen] = 0;
        }
    }
    free(buf);
    return wbuf;
}

static int wide_to_file(const wchar_t *path, const wchar_t *text) {
    int len = (int)wcslen(text);
    int n = WideCharToMultiByte(CP_UTF8, 0, text, len, NULL, 0, NULL, NULL);
    char *buf = (char *)malloc((size_t)n + 3);
    HANDLE h;
    DWORD written = 0;
    if (!buf) return 0;
    buf[0] = (char)0xEF; buf[1] = (char)0xBB; buf[2] = (char)0xBF;
    WideCharToMultiByte(CP_UTF8, 0, text, len, buf + 3, n, NULL, NULL);
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { free(buf); return 0; }
    WriteFile(h, buf, (DWORD)(n + 3), &written, NULL);
    CloseHandle(h);
    free(buf);
    return 1;
}

static wchar_t *edit_text(HWND ed) {
    int len = GetWindowTextLengthW(ed);
    wchar_t *buf = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!buf) return NULL;
    GetWindowTextW(ed, buf, len + 1);
    return buf;
}

static void log_wide(const wchar_t *msg) {
    wchar_t *dup = _wcsdup(msg ? msg : L"");
    PostMessageW(g_hwnd, WM_APP_LOG, 0, (LPARAM)dup);
}

static void log_utf8(const char *utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    log_wide(w);
    free(w);
}

/* UTF-16 -> JSON 字符串字面量（UTF-8 编码，含转义） */
static char *json_quote(const wchar_t *s, int len) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, len, NULL, 0, NULL, NULL);
    char *tmp = (char *)malloc((size_t)n + 1);
    char *out;
    size_t o = 0;
    int i;
    if (!tmp) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, s, len, tmp, n, NULL, NULL);
    tmp[n] = 0;

    out = (char *)malloc((size_t)n * 6 + 8);
    if (!out) { free(tmp); return NULL; }
    out[o++] = '"';
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)tmp[i];
        switch (c) {
            case '"': out[o++] = '\\'; out[o++] = '"'; break;
            case '\\': out[o++] = '\\'; out[o++] = '\\'; break;
            case '\n': out[o++] = '\\'; out[o++] = 'n'; break;
            case '\r': out[o++] = '\\'; out[o++] = 'r'; break;
            case '\t': out[o++] = '\\'; out[o++] = 't'; break;
            default:
                if (c < 0x20) o += (size_t)sprintf(out + o, "\\u%04x", c);
                else out[o++] = (char)c;
        }
    }
    out[o++] = '"';
    out[o] = 0;
    free(tmp);
    return out;
}

typedef struct { char *buf; size_t len, cap; } StrBuf;

static void sb_init(StrBuf *sb, size_t cap) {
    sb->buf = (char *)malloc(cap);
    sb->buf[0] = 0;
    sb->len = 0;
    sb->cap = cap;
}

static void sb_add(StrBuf *sb, const char *s) {
    size_t n = strlen(s);
    if (sb->len + n + 1 > sb->cap) {
        sb->cap = (sb->len + n + 1) * 2 + 256;
        sb->buf = (char *)realloc(sb->buf, sb->cap);
    }
    memcpy(sb->buf + sb->len, s, n + 1);
    sb->len += n;
}

/* 逗号/换行分隔的文本 -> JSON 数组 */
static void sb_add_list(StrBuf *sb, HWND ed, int allowNewline) {
    wchar_t *txt = edit_text(ed);
    wchar_t *p, *start;
    int first = 1;
    sb_add(sb, "[");
    if (txt) {
        start = txt;
        for (p = txt;; p++) {
            int isSep = (*p == L',' || *p == L'，' || (allowNewline && *p == L'\n') || *p == 0);
            if (isSep) {
                int a = 0, b = (int)(p - start);
                while (a < b && (start[a] == L' ' || start[a] == L'\r' || start[a] == L'\t')) a++;
                while (b > a && (start[b - 1] == L' ' || start[b - 1] == L'\r' || start[b - 1] == L'\t')) b--;
                if (b > a) {
                    char *js = json_quote(start + a, b - a);
                    if (!first) sb_add(sb, ",");
                    sb_add(sb, js);
                    free(js);
                    first = 0;
                }
                start = p + 1;
                if (*p == 0) break;
            }
        }
        free(txt);
    }
    sb_add(sb, "]");
}

static int is_checked(HWND h) { return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }

static int combo_index(HWND cb) {
    int i = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
    return i == CB_ERR ? 0 : i;
}

/* ------------------------------------------------------------------ */
/* 引擎线程                                                            */
/* ------------------------------------------------------------------ */
typedef struct {
    char *request;
    int file_mode;
    wchar_t *file_path;
} Job;

typedef struct {
    int ok;
    wchar_t *code;
    long original_size, obfuscated_size;
    wchar_t *error;
} JobResult;

static JSValue js_bridge_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc >= 1) {
        const char *s = JS_ToCString(ctx, argv[0]);
        if (s) {
            size_t l = strlen(s);
            if (l > 8000) l = 8000;
            char *tmp = (char *)malloc(l + 1);
            memcpy(tmp, s, l);
            tmp[l] = 0;
            log_utf8(tmp);
            free(tmp);
            JS_FreeCString(ctx, s);
        }
    }
    return JS_UNDEFINED;
}

/* ---------------- 极简 JSON 取值（只处理引擎返回格式） ---------------- */
static const char *json_key(const char *json, const char *key) {
    char pat[64];
    const char *p;
    sprintf(pat, "\"%s\":", key);
    p = strstr(json, pat);
    return p ? p + strlen(pat) : NULL;
}

/* 反转义 JSON 字符串；成功返回 malloc 的 UTF-8，失败返回 NULL */
static char *json_string_dup(const char *p) {
    size_t cap = 256, len = 0;
    char *out;
    if (!p || *p != '"') return NULL;
    p++;
    out = (char *)malloc(cap);
    if (!out) return NULL;
    while (*p && *p != '"') {
        unsigned int cp = 0;
        char c = *p;
        if (c == '\\') {
            p++;
            switch (*p) {
                case 'n': c = '\n'; p++; break;
                case 'r': c = '\r'; p++; break;
                case 't': c = '\t'; p++; break;
                case 'b': c = '\b'; p++; break;
                case 'f': c = '\f'; p++; break;
                case 'u': {
                    int i;
                    for (i = 0; i < 4 && p[1 + i]; i++) {
                        char h = p[1 + i];
                        unsigned int v = 0;
                        if (h >= '0' && h <= '9') v = (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') v = (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') v = (unsigned)(h - 'A' + 10);
                        cp = (cp << 4) | v;
                    }
                    p += 5;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                        unsigned int lo = 0;
                        for (i = 0; i < 4 && p[2 + i]; i++) {
                            char h = p[2 + i];
                            unsigned int v = 0;
                            if (h >= '0' && h <= '9') v = (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') v = (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') v = (unsigned)(h - 'A' + 10);
                            lo = (lo << 4) | v;
                        }
                        p += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    if (len + 5 > cap) { cap = (len + 5) * 2; out = (char *)realloc(out, cap); }
                    if (cp < 0x80) out[len++] = (char)cp;
                    else if (cp < 0x800) {
                        out[len++] = (char)(0xC0 | (cp >> 6));
                        out[len++] = (char)(0x80 | (cp & 0x3F));
                    } else if (cp < 0x10000) {
                        out[len++] = (char)(0xE0 | (cp >> 12));
                        out[len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        out[len++] = (char)(0x80 | (cp & 0x3F));
                    } else {
                        out[len++] = (char)(0xF0 | (cp >> 18));
                        out[len++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                        out[len++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                        out[len++] = (char)(0x80 | (cp & 0x3F));
                    }
                    continue;
                }
                default: c = *p; p++; break;
            }
        } else {
            p++;
        }
        if (len + 2 > cap) { cap *= 2; out = (char *)realloc(out, cap); }
        out[len++] = c;
    }
    out[len] = 0;
    return out;
}

static wchar_t *utf8_to_wide(const char *s) {
    int n;
    wchar_t *w;
    if (!s) return NULL;
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static int parse_engine_result(char *json, JobResult *res) {
    const char *p = json_key(json, "ok");
    char *code = NULL, *err = NULL;
    if (p && strncmp(p, "true", 4) == 0) res->ok = 1;
    p = json_key(json, "originalSize");
    if (p) res->original_size = atol(p);
    p = json_key(json, "obfuscatedSize");
    if (p) res->obfuscated_size = atol(p);
    if (res->ok) {
        p = json_key(json, "code");
        code = p ? json_string_dup(p) : NULL;
        res->code = utf8_to_wide(code);
        free(code);
        if (!res->code) res->ok = 0;
    }
    if (!res->ok) {
        p = json_key(json, "error");
        err = p ? json_string_dup(p) : NULL;
        res->error = utf8_to_wide(err ? err : "未知错误");
        free(err);
    }
    return res->ok;
}

static DWORD WINAPI worker(LPVOID param) {
    Job *job = (Job *)param;
    JobResult *res = (JobResult *)calloc(1, sizeof(JobResult));
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx;
    JSValue global, ev;

    /* 与 CreateThread 申请的栈配合：QuickJS 内部上限 < 线程栈上限 */
    JS_SetMaxStackSize(rt, 6 * 1024 * 1024);
    ctx = JS_NewContext(rt);

    global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__request", JS_NewString(ctx, job->request));
    JS_SetPropertyStr(ctx, global, "log", JS_NewCFunction(ctx, js_bridge_log, "log", 1));
    JS_FreeValue(ctx, global);

    ev = JS_Eval(ctx, (const char *)ENGINE_JS, ENGINE_JS_len, "engine.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(ev)) {
        res->error = _wcsdup(L"引擎加载失败（详见日志）");
        log_utf8("!!!! 引擎加载失败");
        {
            JSValue e = JS_GetException(ctx);
            const char *s = JS_ToCString(ctx, e);
            if (s) { log_utf8(s); JS_FreeCString(ctx, s); }
            JS_FreeValue(ctx, e);
        }
    } else {
        JSValue fn, out;
        JS_FreeValue(ctx, ev);
        global = JS_GetGlobalObject(ctx);
        fn = JS_GetPropertyStr(ctx, global, "__obfuscate");
        out = JS_Call(ctx, fn, global, 0, NULL);
        if (JS_IsException(out)) {
            res->error = _wcsdup(L"引擎执行异常（详见日志）");
            {
                JSValue e = JS_GetException(ctx);
                const char *s = JS_ToCString(ctx, e);
                if (s) { log_utf8(s); JS_FreeCString(ctx, s); }
                JS_FreeValue(ctx, e);
            }
        } else {
            size_t l = 0;
            const char *s = JS_ToCStringLen(ctx, &l, out);
            if (s) {
                char *json = (char *)malloc(l + 1);
                memcpy(json, s, l);
                json[l] = 0;
                parse_engine_result(json, res);
                free(json);
                JS_FreeCString(ctx, s);
            }
            JS_FreeValue(ctx, out);
        }
        JS_FreeValue(ctx, fn);
        JS_FreeValue(ctx, global);
    }

    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    free(job->request);
    free(job->file_path);
    free(job);

    PostMessageW(g_hwnd, WM_APP_DONE, 0, (LPARAM)res);
    return 0;
}

static void start_job(void) {
    StrBuf sb;
    Job *job;
    wchar_t *code = NULL;
    const char *targets[] = {"browser", "browser-no-eval", "node", "node-pure"};
    const char *names[] = {"hexadecimal", "mangled", "mangled-shuffled", "dictionary"};
    struct { HWND h; const char *key; } flags[] = {
        {g_chkSimplify, "simplify"},
        {g_chkCompact, "compact"},
        {g_chkSelfDef, "selfDefending"},
        {g_chkDebug, "debugProtection"},
        {g_chkNoConsole, "disableConsoleOutput"},
        {g_chkNumbers, "numbersToExpressions"},
        {g_chkSplit, "splitStrings"},
        {g_chkUnicode, "unicodeEscapeSequence"},
        {g_chkRenameGlobal, "renameGlobals"},
        {g_chkDead, "deadCodeInjection"},
        {g_chkFlatten, "controlFlowFlattening"}};
    int i, ti, ni;
    char num[96];

    if (g_busy) return;

    if (g_mode == 0) {
        code = edit_text(g_edInput);
        if (!code || !code[0]) {
            log_wide(L"[错误] 粘贴框为空");
            free(code);
            return;
        }
    } else {
        if (!g_selectedFile[0]) { log_wide(L"[错误] 未选择文件"); return; }
        code = file_to_wide(g_selectedFile);
        if (!code) { log_wide(L"[错误] 文件读取失败"); return; }
    }

    sb_init(&sb, 4096);
    sb_add(&sb, "{\"code\":");
    {
        char *q = json_quote(code, (int)wcslen(code));
        sb_add(&sb, q);
        free(q);
    }
    free(code);
    sb_add(&sb, ",\"mode\":");
    sb_add(&sb, g_mode == 0 ? "\"paste\"" : "\"file\"");
    sb_add(&sb, ",\"fileName\":");
    {
        char *q = json_quote(g_selectedFile, (int)wcslen(g_selectedFile));
        sb_add(&sb, q);
        free(q);
    }

    ti = combo_index(g_cbTarget);
    if (ti < 0 || ti > 3) ti = 0;
    sprintf(num, ",\"target\":\"%s\"", targets[ti]);
    sb_add(&sb, num);

    ni = combo_index(g_cbNames);
    if (ni < 0 || ni > 3) ni = 0;
    sprintf(num, ",\"identifierNamesGenerator\":\"%s\"", names[ni]);
    sb_add(&sb, num);

    sb_add(&sb, ",\"enableCustomAST\":");
    sb_add(&sb, is_checked(g_chkAst) ? "true" : "false");
    sb_add(&sb, ",\"astKeywords\":");
    sb_add_list(&sb, g_edAstKw, 0);

    for (i = 0; i < (int)(sizeof(flags) / sizeof(flags[0])); i++) {
        sprintf(num, ",\"%s\":", flags[i].key);
        sb_add(&sb, num);
        sb_add(&sb, is_checked(flags[i].h) ? "true" : "false");
    }

    {
        wchar_t *t = edit_text(g_edDead);
        double v = t ? _wtof(t) : 0.4;
        free(t);
        if (v <= 0 || v > 1) v = 0.4;
        sprintf(num, ",\"deadCodeInjectionThreshold\":%.2f", v);
        sb_add(&sb, num);
    }
    {
        wchar_t *t = edit_text(g_edFlatten);
        double v = t ? _wtof(t) : 0.75;
        free(t);
        if (v <= 0 || v > 1) v = 0.75;
        sprintf(num, ",\"controlFlowFlatteningThreshold\":%.2f", v);
        sb_add(&sb, num);
    }

    sb_add(&sb, ",\"domainLock\":");
    sb_add_list(&sb, g_edDomain, 1);
    sb_add(&sb, ",\"reservedStrings\":");
    sb_add_list(&sb, g_edReservedS, 1);
    sb_add(&sb, ",\"reservedNames\":");
    sb_add_list(&sb, g_edReservedN, 1);
    sb_add(&sb, "}");

    job = (Job *)calloc(1, sizeof(Job));
    job->request = sb.buf;
    job->file_mode = (g_mode == 1);
    job->file_path = g_selectedFile[0] ? _wcsdup(g_selectedFile) : NULL;

    g_busy = 1;
    EnableWindow(g_btnRun, FALSE);
    SetWindowTextW(g_btnRun, L"正在处理...");
    SetWindowTextW(g_stStatus, L"");
    SetWindowTextW(g_stSizes, L"");
    CreateThread(NULL, 16 * 1024 * 1024, worker, job, 0, NULL);
}

/* ------------------------------------------------------------------ */
/* 界面布局                                                            */
/* ------------------------------------------------------------------ */
static HWND mk(const wchar_t *cls, const wchar_t *text, DWORD style, DWORD exStyle, int id, HWND parent) {
    HWND h = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, 0, 0, 10, 10, parent,
                             (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (h) SendMessageW(h, WM_SETFONT, (WPARAM)g_fontUi, TRUE);
    return h;
}

static HWND mkEdit(int id, HWND parent, int multiline, int readonly, HFONT font, const wchar_t *cue) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL;
    HWND h;
    if (multiline) style = WS_CHILD | WS_VISIBLE | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL;
    if (readonly) style |= ES_READONLY;
    h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", style, 0, 0, 10, 10, parent,
                        (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (h) {
        SendMessageW(h, WM_SETFONT, (WPARAM)(font ? font : g_fontUi), TRUE);
        if (cue) SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
    }
    return h;
}

static HWND mkCombo(int id, HWND parent, const wchar_t *const *items, int count, int sel) {
    HWND h = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                             0, 0, 200, SC(200), parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    int i;
    SendMessageW(h, WM_SETFONT, (WPARAM)g_fontUi, TRUE);
    for (i = 0; i < count; i++) SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)items[i]);
    SendMessageW(h, CB_SETCURSEL, sel, 0);
    return h;
}

static void place(HWND h, int x, int y, int w, int ht) {
    if (h) SetWindowPos(h, NULL, x, y, w, ht, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void do_layout(int W, int H) {
    int pad = SC(10);
    int logH = SC(140);
    int cfgH = SC(272);
    int logY, cfgY, tabH, tabY;
    RECT rc;
    int pw, ph;

    if (W < SC(700)) W = SC(700);
    if (H < SC(520)) H = SC(520);

    logY = H - pad - logH;
    cfgY = logY - SC(14) - cfgH;
    tabY = pad;
    tabH = cfgY - SC(14) - tabY;
    if (tabH < SC(140)) tabH = SC(140);

    place(g_lblConfig, pad, cfgY - SC(2), W - pad * 2, SC(18));
    place(g_tab, pad, tabY, W - pad * 2, tabH);
    place(g_lblLog, pad, logY - SC(20), SC(300), SC(18));
    place(g_log, pad, logY, W - pad * 2, logH);

    GetClientRect(g_tab, &rc);
    pw = rc.right;
    ph = rc.bottom - SC(30) - SC(38);
    if (ph < SC(60)) ph = SC(60);
    for (int i = 0; i < 3; i++) place(g_page[i], 0, SC(30), pw, ph);

    place(g_edInput, 0, 0, pw, ph);
    place(g_btnClear, pw - SC(70), SC(6), SC(62), SC(24));
    place(g_btnRun, SC(8), ph + SC(6), SC(120), SC(28));
    place(g_stStatus, SC(136), ph + SC(11), SC(240), SC(20));
    place(g_stSizes, SC(380), ph + SC(11), pw - SC(388), SC(20));

    place(g_btnPick, pw / 2 - SC(90), ph / 2 - SC(56), SC(180), SC(34));
    place(g_stFile, SC(10), ph / 2 - SC(14), pw - SC(20), SC(40));

    place(g_edResult, 0, 0, pw, ph);
    place(g_btnCopy, pw - SC(96), SC(6), SC(88), SC(24));

    /* ---- 配置区：两列 ---- */
    {
        int colW = (W - pad * 3) / 2;
        int c1 = pad;
        int c2 = pad * 2 + colW;
        int y = cfgY + SC(20);
        int rowH = SC(24);
        int i = 0;

        place(g_chkAst, c1, y + rowH * i++, colW, SC(20));
        place(g_edAstKw, c1, y + rowH * i++, colW, SC(21));
        place(g_chkSimplify, c1, y + rowH * i++, colW, SC(20));
        place(g_chkCompact, c1, y + rowH * i++, colW, SC(20));
        place(g_chkSelfDef, c1, y + rowH * i++, colW, SC(20));
        place(g_chkDebug, c1, y + rowH * i++, colW, SC(20));
        place(g_chkNoConsole, c1, y + rowH * i++, colW, SC(20));
        place(g_chkNumbers, c1, y + rowH * i++, colW, SC(20));
        place(g_chkSplit, c1, y + rowH * i++, colW, SC(20));

        i = 0;
        place(g_lblTarget, c2, y + rowH * i, SC(80), SC(20));
        place(g_cbTarget, c2 + SC(84), y + rowH * i++, colW - SC(84), SC(200));
        place(g_lblNames, c2, y + rowH * i, SC(80), SC(20));
        place(g_cbNames, c2 + SC(84), y + rowH * i++, colW - SC(84), SC(200));
        place(g_chkDead, c2, y + rowH * i, colW - SC(76), SC(20));
        place(g_edDead, c2 + colW - SC(72), y + rowH * i++, SC(72), SC(21));
        place(g_chkFlatten, c2, y + rowH * i, colW - SC(76), SC(20));
        place(g_edFlatten, c2 + colW - SC(72), y + rowH * i++, SC(72), SC(21));
        place(g_edReservedS, c2, y + rowH * i++, colW, SC(21));
        place(g_edReservedN, c2, y + rowH * i++, colW, SC(21));

        /* 第三行左侧继续：Unicode / 重命名全局 / 域名锁定 / 预设 */
        place(g_chkUnicode, c1, y + rowH * 9, colW, SC(20));
        place(g_chkRenameGlobal, c1, y + rowH * 10, colW, SC(20));
        place(g_edDomain, c1, y + rowH * 11, colW, SC(21));
        place(g_cbPreset, c2, y + rowH * 8, colW, SC(200));
    }
}

/* ------------------------------------------------------------------ */
/* 交互                                                                */
/* ------------------------------------------------------------------ */
static void set_mode(int mode) {
    g_mode = mode;
    for (int i = 0; i < 3; i++) ShowWindow(g_page[i], i == mode ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btnRun, mode == 2 ? SW_HIDE : SW_SHOW);
    ShowWindow(g_stStatus, mode == 2 ? SW_HIDE : SW_SHOW);
    ShowWindow(g_stSizes, mode == 2 ? SW_HIDE : SW_SHOW);
    if (mode == 0) SetFocus(g_edInput);
}

static LRESULT CALLBACK TabSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    if (msg == WM_COMMAND && LOWORD(wp) == CTRL_BTN_RUN) {
        start_job();
        return 0;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static void pick_file(void) {
    wchar_t file[MAX_PATH * 2] = {0};
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = L"JavaScript (*.js;*.mjs)\0*.js;*.mjs\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        lstrcpynW(g_selectedFile, file, MAX_PATH * 4 - 1);
        SetWindowTextW(g_stFile, file);
        log_wide(L"[信息] 已选择文件");
        set_mode(1);
    }
}

static void copy_text(HWND ed) {
    wchar_t *t = edit_text(ed);
    if (t && t[0]) {
        int len = (int)wcslen(t);
        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(wchar_t));
        if (mem) {
            memcpy(GlobalLock(mem), t, (len + 1) * sizeof(wchar_t));
            GlobalUnlock(mem);
            if (OpenClipboard(g_hwnd)) {
                EmptyClipboard();
                SetClipboardData(CF_UNICODETEXT, mem);
                CloseClipboard();
                log_wide(L"[信息] 已复制到剪贴板");
            }
        }
    }
    free(t);
}

static void apply_preset(int idx) {
    /* 0=默认  1=极简(体积最小)  2=高强度 */
    if (idx == 1) {
        SendMessageW(g_chkCompact, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkSimplify, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkSelfDef, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkDebug, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkNoConsole, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkNumbers, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkSplit, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkUnicode, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkDead, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkFlatten, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkRenameGlobal, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_cbNames, CB_SETCURSEL, 1, 0);
        log_wide(L"[信息] 已应用：极简模式（体积最小）");
    } else if (idx == 2) {
        SendMessageW(g_chkCompact, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkSelfDef, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkDebug, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkDead, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkFlatten, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_cbNames, CB_SETCURSEL, 0, 0);
        log_wide(L"[信息] 已应用：高强度混淆（体积最大、性能最低）");
    } else {
        SendMessageW(g_chkCompact, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkSimplify, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(g_chkSelfDef, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkDebug, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkDead, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_chkFlatten, BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(g_cbNames, CB_SETCURSEL, 0, 0);
        log_wide(L"[信息] 已应用：默认配置");
    }
}

static void on_done(JobResult *res) {
    g_busy = 0;
    EnableWindow(g_btnRun, TRUE);
    SetWindowTextW(g_btnRun, L"开始混淆");

    if (res->ok) {
        wchar_t msg[256];
        SetWindowTextW(g_edResult, res->code ? res->code : L"");
        wsprintfW(msg, L"原始 %ld 字节  →  混淆后 %ld 字节", res->original_size, res->obfuscated_size);
        SetWindowTextW(g_stSizes, msg);
        SetWindowTextW(g_stStatus, L"混淆成功");
        log_wide(L"[成功] 混淆完成");

        if (g_mode == 1 && g_selectedFile[0]) {
            /* 与 Electron 版一致：写到源文件同目录 <name>_obfuscated.js */
            wchar_t out[MAX_PATH * 4];
            wchar_t dir[MAX_PATH * 4];
            wchar_t *dot, *slash;
            lstrcpynW(dir, g_selectedFile, MAX_PATH * 4);
            slash = wcsrchr(dir, L'\\');
            dot = wcsrchr(dir, L'.');
            if (slash && dot && dot > slash) *dot = 0;
            wsprintfW(out, L"%s_obfuscated.js", dir);
            if (wide_to_file(out, res->code ? res->code : L"")) {
                wchar_t m2[MAX_PATH * 4 + 32];
                wsprintfW(m2, L"[信息] 已写入: %s", out);
                log_wide(m2);
            } else {
                log_wide(L"[错误] 结果文件写入失败（目录可能不可写）");
            }
        }
        set_mode(2);
    } else {
        SetWindowTextW(g_stStatus, L"混淆失败");
        log_wide(res->error ? res->error : L"[错误] 混淆失败");
    }
    free(res->code);
    free(res->error);
    free(res);
}

/* ------------------------------------------------------------------ */
/* 窗口过程                                                            */
/* ------------------------------------------------------------------ */
static void create_controls(void) {
    const wchar_t *targetItems[] = {
        L"Browser (浏览器)", L"Browser (无 Eval)",
        L"Node.js (通用)", L"Node.js (纯净 - 无 Window)"};
    const wchar_t *nameItems[] = {
        L"hexadecimal (16 进制)", L"mangled (最短)",
        L"mangled-shuffled", L"dictionary (字典)"};
    const wchar_t *presetItems[] = {L"预设：默认（推荐）", L"预设：极简（体积最小）", L"预设：高强度（最慢）"};
    TCITEMW item;
    int i;
    const wchar_t *tabNames[3] = {L"粘贴 JavaScript 代码", L"选择 JavaScript 文件", L"加密结果"};

    g_fontUi = CreateFontW(-SC(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontBold = CreateFontW(-SC(12), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontCode = CreateFontW(-SC(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, GB2312_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    g_brLog = CreateSolidBrush(RGB(28, 28, 28));

    g_lblConfig = mk(L"STATIC", L"高级参数配置", SS_LEFT, 0, CTRL_LBL_CONFIG, g_hwnd);
    SendMessageW(g_lblConfig, WM_SETFONT, (WPARAM)g_fontBold, TRUE);
    g_lblLog = mk(L"STATIC", L"调试日志", SS_LEFT, 0, CTRL_LBL_LOG, g_hwnd);
    SendMessageW(g_lblLog, WM_SETFONT, (WPARAM)g_fontBold, TRUE);

    g_tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_TABSTOP,
                            0, 0, 10, 10, g_hwnd, (HMENU)CTRL_TAB, GetModuleHandleW(NULL), NULL);
    SendMessageW(g_tab, WM_SETFONT, (WPARAM)g_fontUi, TRUE);
    ZeroMemory(&item, sizeof(item));
    item.mask = TCIF_TEXT;
    for (i = 0; i < 3; i++) {
        item.pszText = (LPWSTR)tabNames[i];
        SendMessageW(g_tab, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&item);
    }

    for (i = 0; i < 3; i++)
        g_page[i] = CreateWindowExW(WS_EX_CONTROLPARENT, L"STATIC", L"", WS_CHILD,
                                    0, 0, 10, 10, g_tab, NULL, GetModuleHandleW(NULL), NULL);

    g_edInput = mkEdit(CTRL_ED_INPUT, g_page[0], 1, 0, g_fontCode, NULL);
    SetWindowTextW(g_edInput, L"");
    SendMessageW(g_edInput, EM_SETLIMITTEXT, 0x7FFFFFF0, 0);
    g_btnClear = mk(L"BUTTON", L"清空", BS_PUSHBUTTON | WS_TABSTOP, 0, CTRL_BTN_CLEAR, g_page[0]);

    g_btnPick = mk(L"BUTTON", L"点击选择 JS 文件", BS_PUSHBUTTON | WS_TABSTOP, 0, CTRL_BTN_PICK, g_page[1]);
    g_stFile = mk(L"STATIC", L"", SS_CENTER | SS_PATHELLIPSIS, 0, CTRL_ST_FILE, g_page[1]);

    g_edResult = mkEdit(CTRL_ED_RESULT, g_page[2], 1, 1, g_fontCode, NULL);
    g_btnCopy = mk(L"BUTTON", L"复制结果", BS_PUSHBUTTON | WS_TABSTOP, 0, CTRL_BTN_COPY, g_page[2]);

    g_log = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                            0, 0, 10, 10, g_hwnd, (HMENU)CTRL_LOG, GetModuleHandleW(NULL), NULL);
    SendMessageW(g_log, WM_SETFONT, (WPARAM)g_fontCode, TRUE);
    SetWindowTextW(g_log, L"等待操作...\r\n");

    /* ---------------- 配置区 ---------------- */
    g_chkAst = mk(L"BUTTON", L"启用自定义 AST 规则（敏感词 / 中文替换为字典）", BS_AUTOCHECKBOX, 0, CFG_CHK_AST, g_hwnd);
    g_edAstKw = mkEdit(CFG_ED_ASTKW, g_hwnd, 0, 0, g_fontUi, L"敏感词，逗号分隔 例：vless, uuid, password");
    g_chkSimplify = mk(L"BUTTON", L"优化代码结构 (Simplify)", BS_AUTOCHECKBOX, 0, CFG_CHK_SIMPLIFY, g_hwnd);
    SendMessageW(g_chkSimplify, BM_SETCHECK, BST_CHECKED, 0);
    g_chkCompact = mk(L"BUTTON", L"紧凑代码 (Compact)", BS_AUTOCHECKBOX, 0, CFG_CHK_COMPACT, g_hwnd);
    SendMessageW(g_chkCompact, BM_SETCHECK, BST_CHECKED, 0);
    g_chkSelfDef = mk(L"BUTTON", L"自我保护（防格式化）", BS_AUTOCHECKBOX, 0, CFG_CHK_SELFDEF, g_hwnd);
    g_chkDebug = mk(L"BUTTON", L"禁止控制台调试", BS_AUTOCHECKBOX, 0, CFG_CHK_DEBUG, g_hwnd);
    g_chkNoConsole = mk(L"BUTTON", L"禁止 Console 输出", BS_AUTOCHECKBOX, 0, CFG_CHK_NOCONSOLE, g_hwnd);
    g_chkNumbers = mk(L"BUTTON", L"数值转表达式", BS_AUTOCHECKBOX, 0, CFG_CHK_NUMBERS, g_hwnd);
    g_chkSplit = mk(L"BUTTON", L"分割字符串", BS_AUTOCHECKBOX, 0, CFG_CHK_SPLIT, g_hwnd);
    g_chkUnicode = mk(L"BUTTON", L"Unicode 转义", BS_AUTOCHECKBOX, 0, CFG_CHK_UNICODE, g_hwnd);
    g_chkRenameGlobal = mk(L"BUTTON", L"重命名全局变量", BS_AUTOCHECKBOX, 0, CFG_CHK_RENAMEGLOBAL, g_hwnd);

    g_lblTarget = mk(L"STATIC", L"运行环境", SS_LEFT, 0, CFG_LBL_TARGET, g_hwnd);
    g_cbTarget = mkCombo(CFG_CB_TARGET, g_hwnd, targetItems, 4, 0);
    g_lblNames = mk(L"STATIC", L"标识符", SS_LEFT, 0, CFG_LBL_NAMES, g_hwnd);
    g_cbNames = mkCombo(CFG_CB_NAMES, g_hwnd, nameItems, 4, 0);

    g_chkDead = mk(L"BUTTON", L"注入死代码（比例 0~1）", BS_AUTOCHECKBOX, 0, CFG_CHK_DEAD, g_hwnd);
    g_edDead = mkEdit(CFG_ED_DEAD, g_hwnd, 0, 0, g_fontUi, L"0.4");
    SetWindowTextW(g_edDead, L"0.4");
    g_chkFlatten = mk(L"BUTTON", L"控制流平坦化（比例 0~1）", BS_AUTOCHECKBOX, 0, CFG_CHK_FLATTEN, g_hwnd);
    g_edFlatten = mkEdit(CFG_ED_FLATTEN, g_hwnd, 0, 0, g_fontUi, L"0.75");
    SetWindowTextW(g_edFlatten, L"0.75");
    g_edReservedS = mkEdit(CFG_ED_RESERVED_S, g_hwnd, 0, 0, g_fontUi, L"保留字符串，逗号分隔（例：react, vue）");
    g_edReservedN = mkEdit(CFG_ED_RESERVED_N, g_hwnd, 0, 0, g_fontUi, L"保留变量名，逗号分隔（例：jQuery, $）");
    g_edDomain = mkEdit(CFG_ED_DOMAIN, g_hwnd, 0, 0, g_fontUi, L"域名锁定，逗号分隔（留空不锁，例：example.com）");
    g_cbPreset = mkCombo(CFG_CB_PRESET, g_hwnd, presetItems, 3, 0);

    /* 主操作按钮最后创建，保证浮在 Tab 内容页之上 */
    g_stStatus = mk(L"STATIC", L"", SS_LEFT, 0, CTRL_ST_STATUS, g_tab);
    g_stSizes = mk(L"STATIC", L"", SS_RIGHT, 0, CTRL_ST_SIZES, g_tab);
    g_btnRun = mk(L"BUTTON", L"开始混淆", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, CTRL_BTN_RUN, g_tab);

    EnableWindow(g_edAstKw, FALSE);
    DragAcceptFiles(g_hwnd, TRUE);
    SetWindowSubclass(g_tab, TabSubclass, 1, 0);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            create_controls();
            set_mode(0);
            return 0;

        case WM_SIZE:
            do_layout(LOWORD(lp), HIWORD(lp));
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lp;
            mmi->ptMinTrackSize.x = SC(820);
            mmi->ptMinTrackSize.y = SC(600);
            return 0;
        }

        case WM_NOTIFY: {
            LPNMHDR nh = (LPNMHDR)lp;
            if (nh->hwndFrom == g_tab && nh->code == TCN_SELCHANGE) {
                set_mode((int)SendMessageW(g_tab, TCM_GETCURSEL, 0, 0));
            }
            return 0;
        }

        case WM_DROPFILES: {
            wchar_t file[MAX_PATH * 2];
            HDROP drop = (HDROP)wp;
            if (DragQueryFileW(drop, 0xFFFFFFFF, NULL, 0) > 0 &&
                DragQueryFileW(drop, 0, file, MAX_PATH * 2)) {
                lstrcpynW(g_selectedFile, file, MAX_PATH * 4 - 1);
                SetWindowTextW(g_stFile, file);
                set_mode(1);
                log_wide(L"[信息] 已载入拖入的文件");
            }
            DragFinish(drop);
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            switch (id) {
                case CTRL_BTN_CLEAR:
                    SetWindowTextW(g_edInput, L"");
                    SetFocus(g_edInput);
                    break;
                case CTRL_BTN_PICK:
                    pick_file();
                    break;
                case CTRL_BTN_COPY:
                    copy_text(g_edResult);
                    break;
                case CTRL_BTN_RUN:
                    start_job();
                    break;
                case CFG_CHK_AST:
                    EnableWindow(g_edAstKw, is_checked(g_chkAst));
                    break;
                case CFG_CB_PRESET:
                    if (code == CBN_SELCHANGE) apply_preset(combo_index(g_cbPreset));
                    break;
            }
            return 0;
        }

        case WM_APP_LOG: {
            wchar_t *text = (wchar_t *)lp;
            int total = GetWindowTextLengthW(g_log);
            int add = (int)wcslen(text) + 2;
            wchar_t *merged = (wchar_t *)malloc(((size_t)total + add + 1) * sizeof(wchar_t));
            if (merged) {
                GetWindowTextW(g_log, merged, total + 1);
                lstrcatW(merged, text);
                lstrcatW(merged, L"\r\n");
                /* 日志太长时截掉前半段，避免 EDIT 控件越来越慢 */
                if ((int)wcslen(merged) > 200000) {
                    wchar_t *tail = merged + wcslen(merged) - 120000;
                    while (*tail && *tail != L'\n') tail++;
                    if (*tail) tail++;
                    SetWindowTextW(g_log, tail);
                } else {
                    SetWindowTextW(g_log, merged);
                }
                free(merged);
            }
            SendMessageW(g_log, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
            SendMessageW(g_log, EM_SCROLLCARET, 0, 0);
            free(text);
            return 0;
        }

        case WM_APP_DONE:
            on_done((JobResult *)lp);
            return 0;

        case WM_CTLCOLORSTATIC:
            if ((HWND)lp == g_log) {
                SetBkColor((HDC)wp, RGB(28, 28, 28));
                SetTextColor((HDC)wp, RGB(120, 220, 140));
                return (LRESULT)g_brLog;
            }
            return (LRESULT)GetStockObject(WHITE_BRUSH);

        case WM_CTLCOLOREDIT:
            if ((HWND)lp == g_log) {
                SetBkColor((HDC)wp, RGB(28, 28, 28));
                SetTextColor((HDC)wp, RGB(120, 220, 140));
                return (LRESULT)g_brLog;
            }
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdline, int show) {
    INITCOMMONCONTROLSEX icc;
    WNDCLASSEXW wc;
    HDC screen;
    HRESULT hrOle;

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    screen = GetDC(NULL);
    if (screen) {
        g_dpi = (int)GetDeviceCaps(screen, LOGPIXELSY);
        ReleaseDC(NULL, screen);
    }
    if (g_dpi < 96) g_dpi = 96;

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"ObfuscatorGuiWnd";
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                   SC(16), SC(16), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    if (!wc.hIconSm) wc.hIconSm = LoadIconW(NULL, IDI_APPLICATION);
    RegisterClassExW(&wc);

    hrOle = OleInitialize(NULL); /* 仅为了拖放与富编辑，失败也继续 */
    (void)hrOle;

    g_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, APP_TITLE,
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, SC(1000), SC(800),
                             NULL, NULL, inst, NULL);
    if (!g_hwnd) return 1;

    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);

    for (;;) {
        MSG m;
        int r = GetMessageW(&m, NULL, 0, 0);
        if (r <= 0) break;
        if (IsDialogMessageW(g_hwnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    OleUninitialize();
    return 0;
}

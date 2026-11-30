/* ------------------------------------------------------------------
 * obf_core.c —— 引擎宿主（与界面完全解耦）
 *
 * 内嵌 QuickJS + 打包后的 javascript-obfuscator / Babel，
 * GUI（main_win32.c）与 CLI（main_cli.c）共用本文件。
 * ------------------------------------------------------------------ */
#ifdef STANDALONE_CLI
/* 开发机（POSIX）上编译给 CLI 做引擎回归测试用 */
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>
#include <pthread.h>
typedef unsigned long DWORD;
typedef int BOOL;

/* POSIX 下补 _wcsdup / _wtof 等 MSVC 扩展 */
static wchar_t *dupe_wcs(const wchar_t *s) {
    size_t n = wcslen(s) + 1;
    wchar_t *p = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (p) memcpy(p, s, n * sizeof(wchar_t));
    return p;
}
#define _wcsdup dupe_wcs
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>

#include "quickjs.h"
#include "engine_js_g.h"
#include "obf_core.h"


#ifndef STANDALONE_CLI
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


#endif /* !STANDALONE_CLI */
static ObfLogFn g_on_log = NULL;
static ObfDoneFn g_on_done = NULL;

static void log_wide(const wchar_t *msg) {
    if (g_on_log) g_on_log(msg ? msg : L"");
}

static void log_utf8(const char *utf8) {
#ifdef STANDALONE_CLI
    size_t n = strlen(utf8) + 1;
    wchar_t *w = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (!w) return;
    mbstowcs(w, utf8, n);
    log_wide(w);
    free(w);
#else
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (!w) return;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    log_wide(w);
    free(w);
#endif
}

static char *json_quote(const wchar_t *s, int len) {
#ifdef STANDALONE_CLI
    (void)s; (void)len;
    return strdup("\"\"");
#else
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
#endif /* STANDALONE_CLI */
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

static const char *json_key(const char *json, const char *key) {
    char pat[64];
    const char *p;
    sprintf(pat, "\"%s\":", key);
    p = strstr(json, pat);
    return p ? p + strlen(pat) : NULL;
}

/* 把 JSON 字符串字面量（含转义）解码成 UTF-8 字节串。
   必须支持 \" \\ \/ \b \f \n \r \t \uXXXX（含代理对）。
   注意：JSON 里不存在 \xNN；若源文本中存在，说明是 'x' 前有反斜杠的普通
   转义，按 JSON 规范应当只解出 'x'，不能把后续字节当十六进制吃掉。 */
static char *json_string_dup(const char *p) {
    size_t cap, len = 0;
    char *out;
    if (!p || *p != '"') return NULL;
    p++;
    cap = 256;
    out = (char *)malloc(cap);
    if (!out) return NULL;

    while (*p && *p != '"') {
        unsigned int cp;
        const char *start;

        if (*p != '\\') {
            start = p;
            if (len + 2 > cap) {
                char *nb = (char *)realloc(out, cap * 2);
                if (!nb) { free(out); return NULL; }
                out = nb; cap *= 2;
            }
            out[len++] = *p++;
            continue;
        }

        /* 反斜杠转义 */
        p++;
        switch (*p) {
            case '"':  cp = '"';  p++; break;
            case '\\': cp = '\\'; p++; break;
            case '/':  cp = '/';  p++; break;
            case 'b':  cp = '\b'; p++; break;
            case 'f':  cp = '\f'; p++; break;
            case 'n':  cp = '\n'; p++; break;
            case 'r':  cp = '\r'; p++; break;
            case 't':  cp = '\t'; p++; break;
            case 'u': {
                int i;
                cp = 0;
                p++;
                for (i = 0; i < 4; i++) {
                    unsigned int v;
                    char h = p[i];
                    if (h >= '0' && h <= '9') v = (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') v = (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') v = (unsigned)(h - 'A' + 10);
                    else return (free(out), NULL);   /* 非法转义：宁可失败也不输出半截 */
                    cp = (cp << 4) | v;
                }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                    unsigned int lo = 0;
                    int i2, ok = 1;
                    for (i2 = 0; i2 < 4; i2++) {
                        char h = p[2 + i2];
                        unsigned int v;
                        if (h >= '0' && h <= '9') v = (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') v = (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') v = (unsigned)(h - 'A' + 10);
                        else { ok = 0; break; }
                        lo = (lo << 4) | v;
                    }
                    if (ok) {
                        p += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                }
                break;
            }
            case 0:
                free(out);
                return NULL;
            default:
                /* 未知转义（例如 \x）：按 JSON 宽松处理，只取该字符本身 */
                cp = (unsigned char)*p;
                p++;
                break;
        }

        /* 编码成 UTF-8，先确保容量 */
        if (len + 5 > cap) {
            char *nb = (char *)realloc(out, cap * 2);
            if (!nb) { free(out); return NULL; }
            out = nb; cap *= 2;
        }
        if (cp < 0x80) {
            out[len++] = (char)cp;
        } else if (cp < 0x800) {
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
    }
    out[len] = 0;
    return out;
}

/* UTF-8 -> wchar_t，**容错解码**。
   系统 API（mbstowcs / MultiByteToWideChar）遇到一个非法字节序列就会整体
   失败或截断，而混淆结果里含有 babel 生成的 \\xNN 转义解码后形成的孤立高位
   字节，正是「结果只出来一小段」的原因。这里手写解码：
   非法序列按单个 U+FFFD 处理并前进 1 字节，保证绝不丢尾巴。 */
static wchar_t *utf8_to_wide(const char *s) {
    size_t len, i = 0, o = 0;
    wchar_t *w;
    if (!s) return NULL;
    len = strlen(s);
    w = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
    if (!w) return NULL;

    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        unsigned int cp;
        int extra, k;

        if (c < 0x80) { w[o++] = (wchar_t)c; i++; continue; }
        else if ((c & 0xE0) == 0xC0) { cp = (unsigned int)(c & 0x1F); extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = (unsigned int)(c & 0x0F); extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = (unsigned int)(c & 0x07); extra = 3; }
        else { w[o++] = (wchar_t)0xFFFD; i++; continue; }   /* 孤儿续字节 */

        if (i + (size_t)extra >= len) {                        /* 尾部被截断 */
            w[o++] = (wchar_t)0xFFFD; i++; continue;
        }
        for (k = 1; k <= extra; k++) {
            unsigned char cc = (unsigned char)s[i + (size_t)k];
            if ((cc & 0xC0) != 0x80) break;
            cp = (cp << 6) | (unsigned int)(cc & 0x3F);
        }
        if (k <= extra) { w[o++] = (wchar_t)0xFFFD; i++; continue; }  /* 非法序列 */

        i += (size_t)extra + 1;
#ifdef _WIN32
        /* Windows 的 wchar_t 是 UTF-16：补充平面字符拆成代理对 */
        if (cp >= 0x10000 && cp <= 0x10FFFF) {
            cp -= 0x10000;
            w[o++] = (wchar_t)(0xD800 + (cp >> 10));
            w[o++] = (wchar_t)(0xDC00 + (cp & 0x3FF));
            continue;
        }
        w[o++] = (wchar_t)(cp <= 0xFFFF ? cp : 0xFFFD);
#else
        w[o++] = (wchar_t)(cp <= 0x10FFFF ? cp : 0xFFFD);
#endif
    }
    w[o] = 0;
    return w;
}

static int parse_engine_result(char *json, ObfResult *res) {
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

static JSValue js_bridge_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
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

void obf_run_job(ObfJob *job) {
    ObfResult *res = (ObfResult *)calloc(1, sizeof(ObfResult));
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx;
    JSValue global, ev;

    /* 与 CreateThread 申请的栈配合：QuickJS 内部上限 < 线程栈上限 */
    JS_SetMaxStackSize(rt, 6 * 1024 * 1024);
#if defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__) || (defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 8)
    /* 64 位：给足空间，主要防止异常输入把内存吃爆 */
    JS_SetMemoryLimit(rt, (size_t)1024 * 1024 * 1024);   /* 1 GB */
#else
    /* 32 位地址空间只有 2 GB：留出余量给系统与界面，
       超限时 QuickJS 抛 OutOfMemory（可恢复），而不是让整机失去响应。 */
    JS_SetMemoryLimit(rt, (size_t)640 * 1024 * 1024);    /* 640 MB */
#endif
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
    if (g_on_done) g_on_done(res);
    else obf_free_result(res);
}

/* ------------------------------------------------------------------ */
/* 线程包装                                                            */
/* ------------------------------------------------------------------ */
#ifdef STANDALONE_CLI
#include <pthread.h>
#endif

/* 只释放 job 内部持有的资源，不释放 job 结构本身：
   job 的生命周期由调用方管理（GUI 用 calloc，CLI/测试可能用栈变量）。 */
static void obf_free_job_fields(ObfJob *job) {
    int owned;
    if (!job) return;
    owned = job->heap_owned;
    free(job->request);
    free(job->file_path);
    job->request = NULL;
    job->file_path = NULL;
    if (owned) free(job);   /* 只有显式标记为堆分配的作业才释放结构本身 */
}
#ifdef STANDALONE_CLI
static int obf_cli_thread(void *fn, void *param);
static void *obf_cli_thread_fn(void *param) {
    ObfJob *job = (ObfJob *)param;
    obf_run_job(job);
    obf_free_job_fields(job);
    return NULL;
}
static int obf_cli_thread(void *fn, void *param) {
    pthread_t th;
    (void)fn;
    return pthread_create(&th, NULL, obf_cli_thread_fn, param) == 0;
}
#else
static DWORD WINAPI obf_thread(LPVOID param) {
    ObfJob *job = (ObfJob *)param;
    obf_run_job(job);
    obf_free_job_fields(job);
    /* 注意：不 free(job)。作业结构由 obf_start 的调用方分配（GUI 用 calloc），
       这里若一并释放，栈上传入的作业就会触发堆破坏 —— 正是闪退的根因。 */
    return 0;
}
#endif

void obf_set_callbacks(ObfLogFn on_log, ObfDoneFn on_done) {
    g_on_log = on_log;
    g_on_done = on_done;
}

int obf_start(ObfJob *job) {
    if (!job) return 0;
#ifdef STANDALONE_CLI
    return obf_cli_thread(NULL, job);
#else
    {
        /* 16MB 栈：引擎层递归较深时不容易爆栈 */
        HANDLE th = CreateThread(NULL, 16 * 1024 * 1024, obf_thread, job, 0, NULL);
        if (!th) return 0;
        CloseHandle(th);
    }
    return 1;
#endif
}

void obf_free_result(ObfResult *result) {
    if (!result) return;
    free(result->code);
    free(result->error);
    free(result);
}

static ObfResult *g_sync_result = NULL;

static void sync_capture(ObfResult *res) { g_sync_result = res; }

ObfResult *obf_run_sync(ObfJob *job) {
    ObfDoneFn save;
    if (!job) return NULL;
    save = g_on_done;
    g_sync_result = NULL;
    g_on_done = sync_capture;
    obf_run_job(job);
    g_on_done = save;
    obf_free_job_fields(job);   /* 同步路径同样遵循「谁申请谁标记」的释放约定 */
    return g_sync_result;
}

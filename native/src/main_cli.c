/* ------------------------------------------------------------------
 * main_cli.c —— 仅在开发机（Linux/macOS）上自测引擎用。
 * Windows 版不会编译这个文件。
 *
 * 用法: obf-cli request.json   （request.json 即桥接层期望的 __request 结构）
 *       obf-cli --smoke        代码内置的快速冒烟测试
 * ------------------------------------------------------------------ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "quickjs.h"
#include "engine_js_g.h"

static char *read_all(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(buf); return NULL; }
    buf[n] = 0;
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static JSValue js_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc >= 1) {
        const char *s = JS_ToCString(ctx, argv[0]);
        if (s) { fprintf(stderr, "  [log] %s\n", s); JS_FreeCString(ctx, s); }
    }
    return JS_UNDEFINED;
}

static int run(const char *request, int dump_logs, char **outJson) {
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    JSValue global, ev, fn, out;
    int rc = 0;

    global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, "__request", JS_NewString(ctx, request));
    JS_SetPropertyStr(ctx, global, "log", JS_NewCFunction(ctx, js_log, "log", 1));
    JS_FreeValue(ctx, global);

    ev = JS_Eval(ctx, (const char *)ENGINE_JS, ENGINE_JS_len, "engine.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(ev)) {
        JSValue e = JS_GetException(ctx);
        const char *s = JS_ToCString(ctx, e);
        fprintf(stderr, "engine load error: %s\n", s ? s : "?");
        rc = 3;
        goto done;
    }
    JS_FreeValue(ctx, ev);

    global = JS_GetGlobalObject(ctx);
    fn = JS_GetPropertyStr(ctx, global, "__obfuscate");
    out = JS_Call(ctx, fn, global, 0, NULL);
    if (JS_IsException(out)) {
        fprintf(stderr, "call error\n");
        rc = 4;
    } else {
        const char *s = JS_ToCString(ctx, out);
        if (outJson && s) {
            *outJson = strdup(s);
        }
        JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, out);
    }
    JS_FreeValue(ctx, fn);
    JS_FreeValue(ctx, global);
done:
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    (void)dump_logs;
    return rc;
}

int main(int argc, char **argv) {
    char *outJson = NULL;
    if (argc >= 2 && strcmp(argv[1], "--smoke") == 0) {
        const char *req =
            "{\"code\":\"const vless = { uuid: \\\"abc-123\\\", server: \\\"example.com\\\" };\\n"
            "function greet(name){ return \\\"你好 \\\" + name; }\\nconsole.log(greet(vless.uuid));\","
            "\"mode\":\"paste\",\"target\":\"Browser (浏览器)\",\"identifierNamesGenerator\":\"hexadecimal\","
            "\"enableCustomAST\":true,\"astKeywords\":[\"vless\"],\"simplify\":true,\"compact\":true}";
        clock_t t0 = clock();
        int rc = run(req, 1, &outJson);
        double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
        fprintf(stderr, "--- smoke rc=%d  %.0f ms ---\n", rc, ms);
        if (outJson) {
            printf("%s\n", outJson[0] ? outJson : "(empty)");
            free(outJson);
        }
        return rc;
    }
    if (argc >= 2) {
        size_t len = 0;
        char *req = read_all(argv[1], &len);
        if (!req) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
        run(req, 1, &outJson);
        if (outJson) { printf("%s\n", outJson); free(outJson); }
        free(req);
        return 0;
    }
    fprintf(stderr, "usage: %s <request.json> | --smoke\n", argv[0]);
    return 1;
}

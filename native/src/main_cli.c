/* ------------------------------------------------------------------
 * main_cli.c —— 开发机自测用的命令行壳（Windows 版不会编译）
 *
 * 用法: obf-cli <request.json>   请求为桥接层 JSON
 *       obf-cli --smoke          内置冒烟测试
 * ------------------------------------------------------------------ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "obf_core.h"

static char *read_all(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    fclose(f);
    return buf;
}

static void on_log(const wchar_t *msg) {
    printf("[log] %ls\n", msg);
}

static void on_done(ObfResult *res) {
    if (!res) {
        printf("{\"ok\":false,\"error\":\"no result\"}\n");
        return;
    }
    if (res->ok) {
        /* 直接打印桥接层的原始 JSON 不好拿，这里输出结构与 GUI 一致的信息 */
        printf("{\"ok\":true,\"originalSize\":%ld,\"obfuscatedSize\":%ld,\"code\":\"",
               res->original_size, res->obfuscated_size);
        if (res->code) {
            const wchar_t *p;
            for (p = res->code; *p; p++) {
                if (*p == L'"' || *p == L'\\') printf("\\%c", (char)*p);
                else if (*p == L'\n') printf("\\n");
                else if (*p == L'\r') printf("\\r");
                else printf("%c", (char)*p);
            }
        }
        printf("\"}\n");
    } else {
        printf("{\"ok\":false,\"error\":\"%ls\"}\n", res->error ? res->error : L"?");
    }
    fflush(stdout);
}

int main(int argc, char **argv) {
    ObfJob *job;
    ObfResult *res;
    char *req;
    clock_t t0;

    obf_set_callbacks(on_log, on_done);

    if (argc >= 2 && strcmp(argv[1], "--smoke") == 0) {
        static const char *smoke =
            "{\"code\":\"const vless = { uuid: \\\"abc-123\\\" }; function greet(n){ return \\\"hi \\\" + n; } console.log(greet(vless.uuid));\","
            "\"mode\":\"paste\",\"target\":\"browser\",\"identifierNamesGenerator\":\"hexadecimal\","
            "\"enableCustomAST\":true,\"astKeywords\":[\"vless\"],\"simplify\":true,\"compact\":true}";
        req = strdup(smoke);
    } else if (argc >= 2) {
        req = read_all(argv[1]);
        if (!req) {
            fprintf(stderr, "cannot read %s\n", argv[1]);
            return 2;
        }
    } else {
        fprintf(stderr, "usage: %s <request.json> | --smoke\n", argv[0]);
        return 1;
    }

    job = (ObfJob *)calloc(1, sizeof(ObfJob));
    if (!job) { free(req); fprintf(stderr, "oom\n"); return 3; }
    job->heap_owned = 1;   /* 由引擎收尾时一并释放，测试壳不做 double free */
    job->request = req;
    job->file_mode = 0;
    job->file_path = NULL;

    t0 = clock();
    /* obf_run_sync 会把 g_on_done 临时替换成内部捕获函数，因此这里必须自己打印。
       顺序很重要：先打印（on_done 内部只读），再释放结果。 */
    res = obf_run_sync(job);
    fprintf(stderr, "--- done in %.0f ms ---\n", (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    on_done(res);
    if (res) obf_free_result(res);
    return 0;
}

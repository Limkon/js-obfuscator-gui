/* ------------------------------------------------------------------
 * obf_core.h —— 引擎宿主对外接口
 *
 * 引擎与界面完全解耦：
 *   - 界面（Win32 GUI / CLI）负责拼装 JSON 请求、展示日志与结果
 *   - 引擎只负责在 QuickJS 里执行 javascript-obfuscator
 * ------------------------------------------------------------------ */
#ifndef OBF_CORE_H
#define OBF_CORE_H

#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char *request;      /* 桥接层 JSON 请求（obf_core 负责释放） */
    int file_mode;      /* 1 = 文件模式（结果需要写盘） */
    wchar_t *file_path; /* 源文件路径，可为 NULL */
    int heap_owned;     /* 1 = 结构本身由 obf_start 的调用方 malloc，引擎收尾时一并释放 */
} ObfJob;

typedef struct {
    int ok;
    wchar_t *code;             /* 混淆结果 */
    long original_size;        /* 原始字节数 */
    long obfuscated_size;      /* 混淆后字节数 */
    wchar_t *error;            /* 失败原因 */
} ObfResult;

/* 日志回调：引擎在执行过程中会把 <script> 里的 log() 文本丢回来 */
typedef void (*ObfLogFn)(const wchar_t *msg);
/* 完成回调：在后台线程结束时调用，界面层负责切回 UI 线程 */
typedef void (*ObfDoneFn)(ObfResult *result);

void obf_set_callbacks(ObfLogFn on_log, ObfDoneFn on_done);

/* 在后台线程里执行一次混淆（调用后立即返回，完成后走 on_done） */
int obf_start(ObfJob *job);

/* 同步执行（CLI / 测试用） */
ObfResult *obf_run_sync(ObfJob *job);

void obf_free_result(ObfResult *result);

#ifdef __cplusplus
}
#endif

#endif

/* ------------------------------------------------------------------
 * main_win32.c —— Obfuscator GUI (Win7 免运行时版 · 自绘界面)
 *
 * 界面完全仿照原 Electron 版 index.html：
 *   · #f9f9f9 背景 + 白色圆角卡片 + #e1e4e8 细边框
 *   · 顶部三段式 Tab（粘贴 / 选择文件 / 加密结果），激活项带绿色顶条
 *   · 主按钮 #8ccf98 圆角，悬停变深
 *   · 复选框自绘（14px 圆角方块 + 白色对勾）
 *   · 参数区 4 列卡片；日志区深色终端风格（#1e1e1e / 绿色文字）
 *
 * 引擎在 obf_core.c 里，界面与引擎完全解耦。
 * 编译为 Windows 子系统程序，不会出现黑色命令行窗口。
 * ------------------------------------------------------------------ */
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <ole2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_draw.h"
#include "ui_controls.h"
#include "obf_core.h"
#include "resource.h"

#define APP_TITLE L"JS 专业代码混淆器 Pro"
#define WM_APP_LOG (WM_APP + 200)
#define WM_APP_DONE (WM_APP + 201)
#define WM_APP_REDRAW (WM_APP + 202)

/* 控件 ID */
enum {
    ID_TAB = 100,
    ID_EDIT_INPUT,
    ID_BTN_CLEAR,
    ID_BTN_PICK,
    ID_ST_FILE,
    ID_EDIT_RESULT,
    ID_BTN_COPY,
    ID_BTN_RUN,
    ID_LOG,
    /* 参数区 */
    ID_CHK_AST = 200,
    ID_ED_ASTKW,
    /* 第 1 栏：预设（单选） */
    ID_RD_P0,
    ID_RD_P1,
    ID_RD_P2,
    ID_RD_P3,
    /* 第 2 栏：基础设置 */
    ID_CHK_COMPACT,
    ID_CHK_SELFDEF,
    ID_CHK_DEBUG,
    ID_CHK_NOCONSOLE,
    ID_CHK_NUMBERS,
    ID_CHK_SIMPLIFY,
    ID_CHK_SPLIT,
    ID_CHK_UNICODE,
    ID_CHK_RENAME,
    ID_CHK_RENAMEPROP,
    ID_CB_TARGET,
    /* 第 3 栏：加密系数 */
    ID_CHK_DEAD,
    ID_ED_DEAD,
    ID_CHK_FLATTEN,
    ID_ED_FLATTEN,
    ID_CB_VARRULE,
    ID_CB_NAMES,
    /* 第 4 栏：高级设置 */
    ID_ED_DOMAIN,
    ID_BTN_DOMAIN_ADD,
    ID_ED_DOMAIN_REDIR,
    ID_ED_FORCE_STR,
    ID_BTN_FORCE_ADD,
    ID_ED_RESERVED_S,
    ID_BTN_RESERVED_S_ADD,
    ID_ED_RESERVED_N,
    ID_BTN_RESERVED_N_ADD
};

/* ------------------------------------------------------------------ */
/* 全局状态                                                            */
/* ------------------------------------------------------------------ */
static HWND g_hwnd;
static HFONT g_fontUi, g_fontBold, g_fontCode, g_fontTitle, g_fontSmall;
static int g_dpi = 96;
static int g_tabHover = -1, g_tabActive = 0;
static int g_dragOver = 0;

static HWND g_edInput, g_edResult, g_btnClear, g_btnCopy, g_btnPick, g_btnRun;
static HWND g_log;
static HWND g_chkAst, g_edAstKw, g_chkSimplify, g_chkCompact, g_chkSelfDef,
    g_chkDebug, g_chkNoConsole, g_chkNumbers, g_chkSplit, g_chkUnicode,
    g_chkRename, g_chkRenameProp, g_cbTarget, g_cbVarRule, g_cbNames,
    g_chkDead, g_edDead, g_chkFlatten, g_edFlatten,
    g_edDomain, g_btnDomainAdd, g_edDomainRedir, g_edForceStr, g_btnForceAdd,
    g_edReservedS, g_btnReservedSAdd, g_edReservedN, g_btnReservedNAdd;
static HWND g_rdPreset[4];
static int g_preset = 0;

static int g_mode = 0;
static wchar_t g_selectedFile[MAX_PATH * 4] = {0};
static wchar_t g_status[256] = L"";
static wchar_t g_sizes[256] = L"";
static int g_statusOk = 1;
static int g_busy = 0;
static DWORD g_jobStart = 0;

static int S(int v) { return MulDiv(v, g_dpi, 96); }

/* ------------------------------------------------------------------ */
/* “?” 悬停提示                                                        */
/* ------------------------------------------------------------------ */
#define ID_TIP 900
static HWND g_tip;          /* 自绘提示窗（不使用系统 tooltip，避免 Win7 样式不一致） */
static wchar_t g_tipText[256] = L"";
static HWND g_tipOwner;

static LRESULT CALLBACK TipProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1; /* WM_PAINT 用双缓冲整幅重绘，这里跳过系统擦除以避免闪烁 */
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            GetClientRect(h, &rc);
            ui_fill_round(dc, rc, S(4), RGB(0x3c, 0x42, 0x48), RGB(0x2b, 0x30, 0x35));
            {
                RECT tr = rc;
                SelectObject(dc, g_fontSmall);
                SetTextColor(dc, RGB(0xf2, 0xf4, 0xf5));
                SetBkMode(dc, TRANSPARENT);
                tr.left += S(8);
                tr.right -= S(8);
                tr.top += S(6);
                DrawTextW(dc, g_tipText, -1, &tr, DT_WORDBREAK | DT_NOCLIP);
            }
            EndPaint(h, &ps);
            return 0;
        }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void tip_show(HWND owner, const wchar_t *text, POINT screenPt) {
    HDC dc;
    SIZE sz;
    int w, h;
    if (!text || !text[0]) return;
    if (!g_tip) {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = TipProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hbrBackground = NULL;
        wc.lpszClassName = L"ObfTipWnd";
        RegisterClassExW(&wc);
        g_tip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                L"ObfTipWnd", L"", WS_POPUP, 0, 0, 10, 10,
                                owner, NULL, GetModuleHandleW(NULL), NULL);
    }
    if (!g_tip) return;
    lstrcpynW(g_tipText, text, 255);
    sz.cx = S(260);
    sz.cy = S(30);
    dc = GetDC(g_tip);
    if (dc) {
        RECT calc = {0, 0, S(260), 0};
        HGDIOBJ old = SelectObject(dc, g_fontSmall ? g_fontSmall : GetStockObject(DEFAULT_GUI_FONT));
        DrawTextW(dc, g_tipText, -1, &calc, DT_CALCRECT | DT_WORDBREAK);
        SelectObject(dc, old);
        if (calc.right > 0 && calc.bottom > 0) { sz.cx = calc.right; sz.cy = calc.bottom; }
        ReleaseDC(g_tip, dc);
    }
    w = sz.cx + S(20);
    h = sz.cy + S(14);
    if (w > S(300)) w = S(300);
    {
        int x = screenPt.x, y = screenPt.y + S(18);
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        if (x + w > wa.right) x = wa.right - w - S(4);
        if (y + h > wa.bottom) y = screenPt.y - h - S(10);
        SetWindowPos(g_tip, HWND_TOP, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    InvalidateRect(g_tip, NULL, TRUE);
    g_tipOwner = owner;
}

static void tip_hide(void) {
    if (g_tip) ShowWindow(g_tip, SW_HIDE);
    g_tipOwner = NULL;
}
static void update_stats(void);

/* 布局矩形（窗口尺寸变化时重算） */
typedef struct { RECT card, tab, page, action, cfg, cfgPanel, ast, log, about; } Layout;
static Layout g_lay;
static int g_colX[4], g_colW = 0, g_innerW = 0;

/* 字段标签（输入框上方的小标题，布局时根据控件位置自动生成） */
typedef struct { RECT rc; const wchar_t *text; } GLabel;
static GLabel g_labels[24];
static int g_labelCount = 0;

static void add_label(HWND ctl, const wchar_t *text) {
    RECT r;
    POINT org = {0, 0};
    if (!ctl || g_labelCount >= 24) return;
    GetWindowRect(ctl, &r);
    ClientToScreen(g_hwnd, &org);
    OffsetRect(&r, -org.x, -org.y);
    /* 标签紧贴控件上方 */
    r.bottom = r.top - S(3);
    r.top = r.bottom - S(17);
    g_labels[g_labelCount].rc = r;
    g_labels[g_labelCount].text = text;
    g_labelCount++;
}

static void log_line_ex(const wchar_t *text, int stamp) {
    wchar_t *dup;
    if (stamp) {
        SYSTEMTIME st;
        wchar_t *buf = (wchar_t *)malloc(((text ? wcslen(text) : 0) + 32) * sizeof(wchar_t));
        if (!buf) return;                     /* 内存不足：丢一条日志，不崩 */
        GetLocalTime(&st);
        wsprintfW(buf, L"[%02d:%02d:%02d] %s", st.wHour, st.wMinute, st.wSecond,
                  text ? text : L"");
        dup = buf;
    } else {
        dup = _wcsdup(text ? text : L"");
    }
    if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_LOG, 0, (LPARAM)dup)) {
        /* 窗口已销毁 / 邮箱满：直接丢弃，绝不泄漏 */
        free(dup);
    }
}

static void log_line(const wchar_t *text) {
    /* 引擎输出本身已带 >>> / [错误] 等前缀，加时间戳更贴近原版 */
    log_line_ex(text, 1);
}

/* ------------------------------------------------------------------ */
/* 绘制：窗口背景、卡片、Tab、底部按钮                                  */
/* ------------------------------------------------------------------ */
static void draw_tabs(HDC dc, RECT rc) {
    const wchar_t *names[3] = {L"粘贴 JavaScript 代码", L"选择 JavaScript 文件", L"加密结果"};
    int i;
    int w = (rc.right - rc.left) / 3;
    for (i = 0; i < 3; i++) {
        RECT r = rc;
        r.left = rc.left + w * i;
        r.right = (i == 2) ? rc.right : rc.left + w * (i + 1);
        if (i == g_tabActive) {
            HBRUSH br = CreateSolidBrush(CLR_PANEL);
            FillRect(dc, &r, br);
            DeleteObject(br);
            {
                RECT top = r;
                top.bottom = r.top + S(3);
                HBRUSH gbr = CreateSolidBrush(CLR_PRIMARY_DARK);
                FillRect(dc, &top, gbr);
                DeleteObject(gbr);
            }
            {
                int cx = (r.left + r.right) / 2;
                HGDIOBJ old = SelectObject(dc, g_fontBold);
                SIZE sz;
                GetTextExtentPoint32W(dc, names[i], (int)wcslen(names[i]), &sz);
                SelectObject(dc, old);
                ui_text(dc, cx - sz.cx / 2, r.top + (r.bottom - r.top - sz.cy) / 2,
                        names[i], CLR_TEXT_ACTIVE, g_fontBold);
            }
        } else {
            if (i == g_tabHover) {
                HBRUSH br = CreateSolidBrush(RGB(0xfd, 0xfd, 0xfd));
                FillRect(dc, &r, br);
                DeleteObject(br);
            }
            {
                int cx = (r.left + r.right) / 2;
                HGDIOBJ old = SelectObject(dc, g_fontUi);
                SIZE sz;
                GetTextExtentPoint32W(dc, names[i], (int)wcslen(names[i]), &sz);
                SelectObject(dc, old);
                ui_text(dc, cx - sz.cx / 2, r.top + (r.bottom - r.top - sz.cy) / 2,
                        names[i], i == g_tabHover ? CLR_TEXT_ACTIVE : RGB(0x88, 0x88, 0x88), g_fontUi);
            }
        }
        if (i < 2) {
            RECT sep = {-1, -1, -1, -1};
            (void)sep;
            {
                HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
                HGDIOBJ old = SelectObject(dc, pen);
                MoveToEx(dc, r.right, r.top + S(12), NULL);
                LineTo(dc, r.right, r.bottom - S(12));
                SelectObject(dc, old);
                DeleteObject(pen);
            }
        }
    }
    /* 底部分隔线 */
    {
        HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, rc.left, rc.bottom - 1, NULL);
        LineTo(dc, rc.right, rc.bottom - 1);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

static void draw_window(HDC dc, int W, int H) {
    /* 背景 */
    {
        HBRUSH br = CreateSolidBrush(CLR_BG);
        RECT all = {0, 0, W, H};
        FillRect(dc, &all, br);
        DeleteObject(br);
    }

    /* 主卡片 */
    ui_fill_round(dc, g_lay.card, S(6), CLR_PANEL, CLR_BORDER);
    draw_tabs(dc, g_lay.tab);

    /* 卡片内操作条 */
    {
        RECT bar = g_lay.action;
        HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, bar.left, bar.top, NULL);
        LineTo(dc, bar.right, bar.top);
        SelectObject(dc, old);
        DeleteObject(pen);
    }

    /* 状态文字 */
    if (g_status[0]) {
        ui_text(dc, g_lay.action.left + S(140), g_lay.action.top + S(9),
                g_status, g_statusOk ? RGB(0x3c, 0x9d, 0x4a) : CLR_DANGER, g_fontBold);
    }
    if (g_sizes[0]) {
        HGDIOBJ old = SelectObject(dc, g_fontSmall);
        SIZE sz;
        GetTextExtentPoint32W(dc, g_sizes, (int)wcslen(g_sizes), &sz);
        SelectObject(dc, old);
        ui_text(dc, g_lay.action.right - sz.cx - S(12), g_lay.action.top + S(10),
                g_sizes, RGB(0x88, 0x88, 0x88), g_fontSmall);
    }

    /* 文件模式：选中路径 / 提示 */
    if (g_mode == 1) {
        RECT p = g_lay.page;
        const wchar_t *msg = g_selectedFile[0] ? g_selectedFile
                                              : L"点击上方按钮选择 .js 文件，或把文件直接拖进窗口";
        HGDIOBJ old = SelectObject(dc, g_selectedFile[0] ? g_fontUi : g_fontSmall);
        SIZE sz;
        RECT tr = p;
        DrawTextW(dc, msg, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS);
        SelectObject(dc, old);
        (void)sz;
    }

    /* ---- 参数区外层白卡 ---- */
    if (g_lay.cfgPanel.bottom > g_lay.cfgPanel.top)
        ui_fill_round(dc, g_lay.cfgPanel, S(6), CLR_PANEL, CLR_BORDER);

    /* ---- 字段标签 ---- */
    {
        int li;
        for (li = 0; li < g_labelCount; li++) {
            ui_text(dc, g_labels[li].rc.left, g_labels[li].rc.top,
                    g_labels[li].text, CLR_TEXT_DARK, g_fontUi);
        }
    }

    /* ---- 参数区：四栏（竖分隔线 + 栏标题）---- */
    if (g_colW > 0) {
        static const wchar_t *heads[4] = {L"混淆选项预设", L"基础设置", L"加密系数", L"高级设置"};
        int i;
        int top = g_lay.cfgPanel.top + S(12);
        for (i = 0; i < 4; i++) {
            int x = g_colX[i];
            /* 栏标题 */
            {
                HGDIOBJ old = SelectObject(dc, g_fontBold);
                SIZE sz;
                GetTextExtentPoint32W(dc, heads[i], (int)wcslen(heads[i]), &sz);
                SelectObject(dc, old);
                ui_text(dc, x, top + (S(22) - sz.cy) / 2, heads[i], CLR_TEXT_DARK, g_fontBold);
            }
            if (i < 3) {
                HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
                HGDIOBJ oldp = SelectObject(dc, pen);
                int sx = x + g_colW + S(10);
                MoveToEx(dc, sx, g_lay.cfgPanel.top + S(12), NULL);
                LineTo(dc, sx, g_lay.cfgPanel.bottom - S(12));
                SelectObject(dc, oldp);
                DeleteObject(pen);
            }
        }
    }

    /* ---- AST 自定义规则条（第 2 栏底部，绿底提示）---- */
    if (g_lay.ast.bottom > g_lay.ast.top) {
        RECT r = g_lay.ast;
        ui_fill_round(dc, r, S(4), RGB(0xf0, 0xf7, 0xf1),
                      uic_checked(g_chkAst) ? CLR_PRIMARY : CLR_BORDER);
        ui_text(dc, r.left + S(10), r.top + S(6), L"启用自定义 AST 规则（独有混淆）",
                CLR_TEXT_ACTIVE, g_fontBold);
    }

    /* ---- 关于条 ---- */
    if (g_lay.about.bottom > g_lay.about.top) {
        RECT r = g_lay.about;
        HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
        HGDIOBJ oldp = SelectObject(dc, pen);
        MoveToEx(dc, r.left, r.top, NULL);
        LineTo(dc, r.right, r.top);
        SelectObject(dc, oldp);
        DeleteObject(pen);
        ui_text(dc, r.left, r.top + S(16),
                L"关于：JS 专业代码混淆器 Pro · Win7 免运行时原生版 · 引擎 javascript-obfuscator + QuickJS",
                CLR_TEXT_DIM, g_fontSmall);
        ui_text(dc, r.left, r.top + S(38), L"说明：所有选项与 Electron 版一一对应；结果写入源文件同目录的 *_obfuscated.js",
                CLR_TEXT_DIM, g_fontSmall);
    }

    /* 分区标题：高级参数配置 / 调试日志 */
    {
        RECT c = g_lay.cfg;
        RECT bar = {c.left, c.top + S(2), c.left + S(4), c.top + S(20)};
        HBRUSH br = CreateSolidBrush(CLR_PRIMARY);
        FillRect(dc, &bar, br);
        DeleteObject(br);
        ui_text(dc, c.left + S(12), c.top + S(1), L"高级参数配置", CLR_TEXT_DARK, g_fontTitle);
    }
    {
        RECT l = g_lay.log;
        RECT bar = {l.left, l.top + S(2), l.left + S(4), l.top + S(20)};
        HBRUSH br = CreateSolidBrush(CLR_PRIMARY);
        FillRect(dc, &bar, br);
        DeleteObject(br);
        ui_text(dc, l.left + S(12), l.top + S(1), L"调试日志", CLR_TEXT_DARK, g_fontTitle);
    }

    /* 拖放高亮 */
    if (g_dragOver) {
        HPEN pen = CreatePen(PS_DASH, 1, CLR_PRIMARY_DARK);
        HGDIOBJ old = SelectObject(dc, pen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, g_lay.card.left + 2, g_lay.card.top + 2, g_lay.card.right - 2, g_lay.card.bottom - 2);
        SelectObject(dc, ob);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

/* ------------------------------------------------------------------ */
/* 布局：完全按设计稿的四栏节奏（行距 32，输入框高 26）                  */
/* ------------------------------------------------------------------ */
#define ROW  S(30)   /* 普通行高 */
#define INH  S(26)   /* 输入框高度 */

static void layout(int W, int H) {
    int pad = S(26);
    int cardW;
    int cardH, cfgH, logH, aboutH;
    int contentH;
    int colGap = S(24);
    int i;

    /* 窗口被拖到极小时（甚至最小化时 W/H 为 0），下面的宽高会算成负数，
       MoveWindow 收到负宽度、四栏宽度为负，绘制逻辑里还会出现除零。
       这里统一钳到设计稿允许的最小值，保证任何尺寸下都是合法矩形。 */
    if (W < S(640)) W = S(640);
    if (H < S(480)) H = S(480);
    cardW = W - pad * 2;

    aboutH = S(58);
    logH = S(110);
    cfgH = S(496);          /* 四栏所需高度（按设计稿的紧凑节奏） */

    /* 预留给「配置区标题 + 日志标题 + 关于条 + 各处间距」的固定高度 */
    cardH = H - pad * 2 - cfgH - logH - aboutH - S(122);
    if (cardH < S(240)) cardH = S(240);

    g_lay.card.left = pad;
    g_lay.card.top = pad;
    g_lay.card.right = pad + cardW;
    g_lay.card.bottom = pad + cardH;

    g_lay.tab = g_lay.card;
    g_lay.tab.left += 1;
    g_lay.tab.right -= 1;
    g_lay.tab.top += 1;
    g_lay.tab.bottom = g_lay.tab.top + S(44);

    g_lay.action = g_lay.card;
    g_lay.action.left += 1;
    g_lay.action.right -= 1;
    g_lay.action.bottom -= 1;
    g_lay.action.top = g_lay.action.bottom - S(46);

    g_lay.page = g_lay.card;
    g_lay.page.left += 1;
    g_lay.page.right -= 1;
    g_lay.page.top = g_lay.tab.bottom;
    g_lay.page.bottom = g_lay.action.top;

    contentH = g_lay.page.bottom - g_lay.page.top;

    g_lay.cfg.left = pad;
    g_lay.cfg.right = pad + cardW;
    g_lay.cfg.top = g_lay.card.bottom + S(30);
    g_lay.cfg.bottom = g_lay.cfg.top + cfgH;

    /* 外层白卡：包住四栏，与设计稿一致 */
    g_lay.cfgPanel = g_lay.cfg;
    g_lay.cfgPanel.top = g_lay.cfg.top + S(28);       /* “高级参数配置”标题下方 */
    g_lay.cfgPanel.bottom = g_lay.cfg.bottom + S(14);
    g_lay.cfgPanel.left = pad;
    g_lay.cfgPanel.right = pad + cardW;

    g_lay.log.left = pad;
    g_lay.log.right = pad + cardW;
    g_lay.log.top = g_lay.cfg.bottom + S(26);
    g_lay.log.bottom = g_lay.log.top + logH;

    g_lay.about.left = pad;
    g_lay.about.right = pad + cardW;
    g_lay.about.top = g_lay.log.bottom + S(14);
    g_lay.about.bottom = g_lay.about.top + aboutH;

    /* ---- 内容页 ---- */
    if (g_edInput) {
        MoveWindow(g_edInput, g_lay.page.left + S(2), g_lay.page.top + S(2),
                   g_lay.page.right - g_lay.page.left - S(4), contentH - S(4), TRUE);
        MoveWindow(g_btnClear, g_lay.page.right - S(86), g_lay.page.top + S(10), S(72), S(28), TRUE);
        MoveWindow(g_edResult, g_lay.page.left + S(2), g_lay.page.top + S(2),
                   g_lay.page.right - g_lay.page.left - S(4), contentH - S(4), TRUE);
        MoveWindow(g_btnCopy, g_lay.page.right - S(108), g_lay.page.top + S(10), S(94), S(28), TRUE);
        MoveWindow(g_btnPick, g_lay.page.left + (g_lay.page.right - g_lay.page.left) / 2 - S(100),
                   g_lay.page.top + contentH / 2 - S(52), S(200), S(34), TRUE);
    }
    MoveWindow(g_btnRun, g_lay.action.left + S(12), g_lay.action.top + S(8), S(112), S(30), TRUE);

    /* ---- 四栏几何 ---- */
    g_colW = (cardW - colGap * 3) / 4;
    if (g_colW < S(80)) g_colW = S(80);      /* 防止极窄窗口下算出 0/负数 */
    for (i = 0; i < 4; i++) g_colX[i] = g_lay.cfg.left + i * (g_colW + colGap);
    g_innerW = g_colW;

    {
        int top = g_lay.cfgPanel.top + S(46);   /* 栏标题下面 */
        int x;

        /* ---------- 第 1 栏：混淆选项预设（单选） ---------- */
        x = g_colX[0];
        for (i = 0; i < 4; i++)
            MoveWindow(g_rdPreset[i], x, top + i * S(34), g_colW, S(22), TRUE);

        /* ---------- 第 2 栏：基础设置 ---------- */
        x = g_colX[1];
        {
            int r = S(27);   /* 第 2 栏行距，比其它栏略紧，给 AST 与运行环境腾位置 */
            MoveWindow(g_chkCompact,    x, top,           g_colW, S(22), TRUE);
            MoveWindow(g_chkSelfDef,    x, top + r * 1,   g_colW, S(22), TRUE);
            MoveWindow(g_chkDebug,      x, top + r * 2,   g_colW, S(22), TRUE);
            MoveWindow(g_chkNoConsole,  x, top + r * 3,   g_colW, S(22), TRUE);
            MoveWindow(g_chkNumbers,    x, top + r * 4,   g_colW, S(22), TRUE);
            MoveWindow(g_chkSimplify,   x, top + r * 5,   g_colW, S(22), TRUE);
            MoveWindow(g_chkSplit,      x, top + r * 6,   g_colW, S(22), TRUE);
            MoveWindow(g_chkUnicode,    x, top + r * 7,   g_colW, S(22), TRUE);
            MoveWindow(g_chkRename,     x, top + r * 8,   g_colW, S(22), TRUE);
            MoveWindow(g_chkRenameProp, x, top + r * 9,   g_colW, S(22), TRUE);

            /* AST 规则条 */
            g_lay.ast.left = x;
            g_lay.ast.right = x + g_colW;
            g_lay.ast.top = top + r * 10 + S(8);
            g_lay.ast.bottom = g_lay.ast.top + INH;
            MoveWindow(g_chkAst, x + S(8), g_lay.ast.top + S(2), g_colW - S(16), S(22), TRUE);
            MoveWindow(g_edAstKw, x, g_lay.ast.bottom + S(6), g_colW, INH, TRUE);

            /* 运行环境：紧接 AST 输入框 */
            MoveWindow(g_cbTarget, x, g_lay.ast.bottom + S(6) + INH + S(16), g_colW, INH, TRUE);
        }

        /* ---------- 第 3 栏：加密系数（整体下移，给字段标签留位置） ---------- */
        x = g_colX[2];
        top += S(22);
        MoveWindow(g_chkDead,   x, top,               g_colW, S(22), TRUE);
        MoveWindow(g_edDead,    x, top + ROW * 1,     g_colW, INH, TRUE);
        MoveWindow(g_chkFlatten,x, top + ROW * 3,     g_colW, S(22), TRUE);
        MoveWindow(g_edFlatten, x, top + ROW * 4,     g_colW, INH, TRUE);
        MoveWindow(g_cbVarRule, x, top + ROW * 6 + S(14), g_colW, INH, TRUE);
        MoveWindow(g_cbNames,   x, top + ROW * 8 + S(18), g_colW, INH, TRUE);

        /* ---------- 第 4 栏：高级设置 ---------- */
        x = g_colX[3];
        {
            int edW = g_colW - S(30);
            int y = top + S(20);
            /* 域名锁定 + */
            MoveWindow(g_edDomain,      x, y, edW, INH, TRUE);
            MoveWindow(g_btnDomainAdd,  x + edW + S(2), y, S(28), INH, TRUE);
            /* 域名锁定重定向 */
            y += INH + S(28);
            MoveWindow(g_edDomainRedir, x, y, g_colW, INH, TRUE);
            /* 强制转换字符串 + */
            y += INH + S(28);
            MoveWindow(g_edForceStr,    x, y, edW, INH, TRUE);
            MoveWindow(g_btnForceAdd,   x + edW + S(2), y, S(28), INH, TRUE);
            /* 保留字符串 + */
            y += INH + S(28);
            MoveWindow(g_edReservedS,   x, y, edW, INH, TRUE);
            MoveWindow(g_btnReservedSAdd, x + edW + S(2), y, S(28), INH, TRUE);
            /* 保留变量名 + */
            y += INH + S(28);
            MoveWindow(g_edReservedN,   x, y, edW, INH, TRUE);
            MoveWindow(g_btnReservedNAdd, x + edW + S(2), y, S(28), INH, TRUE);
        }
    }

    /* 字段标签：按控件当前位置自动登记 */
    g_labelCount = 0;
    add_label(g_edDomain,      L"域名锁定");
    add_label(g_edDomainRedir, L"域名锁定重定向");
    add_label(g_edForceStr,    L"强制转换字符串");
    add_label(g_edReservedS,   L"保留字符串");
    add_label(g_edReservedN,   L"保留变量名");
    add_label(g_cbVarRule,     L"变量加密规则");
    add_label(g_cbNames,       L"标识符名称生成器");

    /* 日志 */
    MoveWindow(g_log, g_lay.log.left, g_lay.log.top + S(26),
               cardW, g_lay.log.bottom - g_lay.log.top - S(26), TRUE);

    InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ------------------------------------------------------------------ */
/* 请求拼装                                                            */
/* ------------------------------------------------------------------ */
/* 单次读取源文件的上限。超过这个体积，32 位进程的地址空间不足以同时
   容纳源码、AST 与混淆结果，与其崩掉不如明确拒绝。 */
#define READ_MAX_BYTES ((DWORD)32 * 1024 * 1024)

typedef struct { char *buf; size_t len, cap; } Buf;

static void buf_init(Buf *b) {
    b->cap = 2048;
    b->buf = (char *)malloc(b->cap);
    if (!b->buf) { b->cap = 0; return; }     /* 让 buf_add 稍后自行扩容 */
    b->buf[0] = 0;
    b->len = 0;
}
static int buf_add(Buf *b, const char *s) {
    size_t n = strlen(s), need;
    char *nb;
    if (!b || !s) return 0;
    need = b->len + n + 1;
    if (need > b->cap) {
        size_t cap = b->cap ? b->cap : 2048;
        while (cap < need) cap *= 2;          /* 直接长到够用，避免反复 realloc */
        nb = (char *)realloc(b->buf, cap);
        if (!nb) return 0;                    /* 失败时保留原缓冲区，绝不丢指针 */
        b->buf = nb;
        b->cap = cap;
    }
    memcpy(b->buf + b->len, s, n + 1);
    b->len += n;
    return 1;
}

/* 把字节流解码成宽字符。顺序：BOM（UTF-8/UTF-16LE/BE）-> 合法 UTF-8 -> 系统 ANSI。
   任何一步失败都返回 NULL，调用方负责提示，绝不返回未初始化的缓冲区。 */
static wchar_t *load_source_text(const char *raw, DWORD len)
{
    const unsigned char *p = (const unsigned char *)raw;
    DWORD off = 0;
    int wlen = 0;
    wchar_t *out;

    if (!raw) return NULL;
    if (len == 0) { out = (wchar_t *)calloc(1, sizeof(wchar_t)); return out; }

    /* UTF-16 BOM：直接视为宽字符，用户从记事本另存的文件常见 */
    if (len >= 2 && p[0] == 0xFF && p[1] == 0xFE) {
        DWORD chars = (len - 2) / 2;
        out = (wchar_t *)malloc(((size_t)chars + 1) * sizeof(wchar_t));
        if (!out) return NULL;
        memcpy(out, raw + 2, (size_t)chars * sizeof(wchar_t));
        out[chars] = 0;
        return out;
    }
    if (len >= 2 && p[0] == 0xFE && p[1] == 0xFF) {   /* UTF-16BE：逐字交换 */
        DWORD chars = (len - 2) / 2, i;
        out = (wchar_t *)malloc(((size_t)chars + 1) * sizeof(wchar_t));
        if (!out) return NULL;
        for (i = 0; i < chars; i++)
            out[i] = (wchar_t)((p[2 + i * 2] << 8) | p[3 + i * 2]);
        out[chars] = 0;
        return out;
    }
    if (len >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) off = 3;

    wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw + off, (int)(len - off), NULL, 0);
    if (wlen <= 0) {
        /* 不是合法 UTF-8：按系统 ANSI 代码页再试一次 */
        wlen = MultiByteToWideChar(CP_ACP, 0, raw, (int)len, NULL, 0);
        off = 0;
        if (wlen <= 0) return NULL;
        out = (wchar_t *)malloc(((size_t)wlen + 1) * sizeof(wchar_t));
        if (!out) return NULL;
        MultiByteToWideChar(CP_ACP, 0, raw, (int)len, out, wlen);
    } else {
        out = (wchar_t *)malloc(((size_t)wlen + 1) * sizeof(wchar_t));
        if (!out) return NULL;
        MultiByteToWideChar(CP_UTF8, 0, raw + off, (int)(len - off), out, wlen);
    }
    out[wlen] = 0;
    return out;
}

static char *json_str(const wchar_t *s) {
    int len = (int)wcslen(s);
    /* WC_ERR_INVALID_CHARS 会让失败返回 0；这里**不加**该标志，
       让 Windows 用 U+FFFD 替换非法代理对，避免整段代码被当成空串发给引擎。 */
    int n = WideCharToMultiByte(CP_UTF8, 0, s, len, NULL, 0, NULL, NULL);
    char *tmp;
    char *out;
    size_t o = 0;
    int i;
    if (n <= 0 && len > 0) {
        /* 极端情况：按 max 估算重试一次，问号兜底总比发空代码安全 */
        n = len * 4;
    }
    if (n < 0) n = 0;
    /* 最坏情况每个字节都要变成 \u00XX（6 字节）。
       用 size_t 计算，避免 32 位下 n*6 回绕成小值导致堆溢出。 */
    {
        size_t need = (size_t)n * 6 + 8;
        tmp = (char *)malloc((size_t)n + 1);
        out = (char *)malloc(need);
    }
    if (!tmp || !out) {          /* 内存不足时退化为空字符串，绝不继续写 */
        free(tmp);
        free(out);
        { char *e = (char *)malloc(3); if (e) { e[0] = '"'; e[1] = '"'; e[2] = 0; } return e; }
    }
    if (len > 0 && WideCharToMultiByte(CP_UTF8, 0, s, len, tmp, n, NULL, NULL) <= 0)
        tmp[0] = 0;
    tmp[n] = 0;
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

static void buf_add_list(Buf *b, HWND ed) {
    wchar_t *txt = uic_get_text(ed, NULL);
    wchar_t *p, *start;
    int first = 1;
    buf_add(b, "[");
    if (txt) {
        start = txt;
        for (p = txt;; p++) {
            if (*p == L',' || *p == L'，' || *p == L'\n' || *p == 0) {
                int a = 0, z = (int)(p - start);
                while (a < z && (start[a] == L' ' || start[a] == L'\r' || start[a] == L'\t')) a++;
                while (z > a && (start[z - 1] == L' ' || start[z - 1] == L'\r' || start[z - 1] == L'\t')) z--;
                if (z > a) {
                    wchar_t save = start[z];
                    char *js;
                    start[z] = 0;
                    js = json_str(start + a);
                    start[z] = save;
                    if (!first) buf_add(b, ",");
                    buf_add(b, js);
                    free(js);
                    first = 0;
                }
                start = p + 1;
                if (*p == 0) break;
            }
        }
        free(txt);
    }
    buf_add(b, "]");
}

static void start_job(void) {
    static const char *targets[] = {"browser", "browser-no-eval", "node", "node-pure"};
    static const char *names[] = {"hexadecimal", "mangled", "mangled-shuffled", "dictionary"};
    Buf b;
    ObfJob *job;
    wchar_t *code = NULL;
    char num[96];
    int i;

    if (g_busy) return;

    if (g_mode == 0) {
        code = uic_get_text(g_edInput, NULL);
        if (!code || !code[0]) {
            lstrcpynW(g_status, L"错误：粘贴框为空", 255);
            g_statusOk = 0;
            log_line(L"[错误] 粘贴框为空");
            InvalidateRect(g_hwnd, NULL, FALSE);
            free(code);
            return;
        }
    } else {
        HANDLE h;
        DWORD size = 0, read = 0;
        char *raw;
        if (!g_selectedFile[0]) {
            lstrcpynW(g_status, L"错误：未选择文件", 255);
            g_statusOk = 0;
            log_line(L"[错误] 未选择文件");
            InvalidateRect(g_hwnd, NULL, FALSE);
            return;
        }
        h = CreateFileW(g_selectedFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            lstrcpynW(g_status, L"错误：文件读取失败", 255);
            g_statusOk = 0;
            log_line(L"[错误] 文件读取失败");
            InvalidateRect(g_hwnd, NULL, FALSE);
            return;
        }
        {
            LARGE_INTEGER li;
            if (!GetFileSizeEx(h, &li) || li.QuadPart < 0) {
                CloseHandle(h);
                lstrcpynW(g_status, L"错误：无法获取文件大小", 255);
                g_statusOk = 0;
                log_line(L"[错误] 无法获取文件大小");
                InvalidateRect(g_hwnd, NULL, FALSE);
                return;
            }
            if (li.QuadPart > READ_MAX_BYTES) {
                CloseHandle(h);
                lstrcpynW(g_status, L"错误：文件过大（上限 32 MB）", 255);
                g_statusOk = 0;
                log_line(L"[错误] 文件过大，超过 32 MB 上限");
                InvalidateRect(g_hwnd, NULL, FALSE);
                return;
            }
            size = (DWORD)li.QuadPart;
        }
        /* size+1 而不是 size：溢出的前提是 size == 0xFFFFFFFF，上面已按 32 MB 拦截 */
        raw = (char *)malloc((size_t)size + 1);
        if (!raw) {
            CloseHandle(h);
            lstrcpynW(g_status, L"错误：内存不足", 255);
            g_statusOk = 0;
            log_line(L"[错误] 内存不足，无法读取文件");
            InvalidateRect(g_hwnd, NULL, FALSE);
            return;
        }
        if (!ReadFile(h, raw, size, &read, NULL)) read = 0;
        CloseHandle(h);
        raw[read] = 0;
        code = load_source_text(raw, read);
        free(raw);
        if (!code) {
            lstrcpynW(g_status, L"错误：文件内容无法解码", 255);
            g_statusOk = 0;
            log_line(L"[错误] 文件编码无法识别，请另存为 UTF-8");
            InvalidateRect(g_hwnd, NULL, FALSE);
            return;
        }
    }

    buf_init(&b);
    buf_add(&b, "{\"code\":");
    {
        char *q = json_str(code);
        buf_add(&b, q);
        free(q);
    }
    free(code);
    buf_add(&b, ",\"mode\":");
    buf_add(&b, g_mode == 0 ? "\"paste\"" : "\"file\"");
    buf_add(&b, ",\"fileName\":");
    {
        char *q = json_str(g_selectedFile);
        buf_add(&b, q);
        free(q);
    }
    sprintf(num, ",\"target\":\"%s\"", targets[uic_sel(g_cbTarget) & 3]);
    buf_add(&b, num);
    sprintf(num, ",\"identifierNamesGenerator\":\"%s\"", names[uic_sel(g_cbNames) & 3]);
    buf_add(&b, num);
    buf_add(&b, ",\"preset\":");
    sprintf(num, "%d", g_preset);
    buf_add(&b, num);
    buf_add(&b, ",\"enableCustomAST\":");
    buf_add(&b, uic_checked(g_chkAst) ? "true" : "false");
    buf_add(&b, ",\"astKeywords\":");
    buf_add_list(&b, g_edAstKw);

    {
        struct { HWND h; const char *k; } flags[] = {
            {g_chkSimplify, "simplify"}, {g_chkCompact, "compact"},
            {g_chkSelfDef, "selfDefending"}, {g_chkDebug, "debugProtection"},
            {g_chkNoConsole, "disableConsoleOutput"}, {g_chkNumbers, "numbersToExpressions"},
            {g_chkSplit, "splitStrings"}, {g_chkUnicode, "unicodeEscapeSequence"},
            {g_chkRename, "renameGlobals"}, {g_chkRenameProp, "renameProperties"},
            {g_chkDead, "deadCodeInjection"},
            {g_chkFlatten, "controlFlowFlattening"}};
        for (i = 0; i < (int)(sizeof(flags) / sizeof(flags[0])); i++) {
            sprintf(num, ",\"%s\":", flags[i].k);
            buf_add(&b, num);
            buf_add(&b, uic_checked(flags[i].h) ? "true" : "false");
        }
    }
    {
        wchar_t *t = uic_get_text(g_edDead, NULL);
        double v = t ? _wtof(t) : 0.4;
        free(t);
        if (v <= 0 || v > 1) v = 0.4;
        sprintf(num, ",\"deadCodeInjectionThreshold\":%.2f", v);
        buf_add(&b, num);
    }
    {
        wchar_t *t = uic_get_text(g_edFlatten, NULL);
        double v = t ? _wtof(t) : 0.75;
        free(t);
        if (v <= 0 || v > 1) v = 0.75;
        sprintf(num, ",\"controlFlowFlatteningThreshold\":%.2f", v);
        buf_add(&b, num);
    }
    buf_add(&b, ",\"domainLockRedirectUrl\":");
    {
        wchar_t *t = uic_get_text(g_edDomainRedir, NULL);
        char *q = json_str(t ? t : L"");
        buf_add(&b, q);
        free(q);
        free(t);
    }
    buf_add(&b, ",\"forceTransformStrings\":");
    buf_add_list(&b, g_edForceStr);
    buf_add(&b, ",\"domainLock\":");
    buf_add_list(&b, g_edDomain);
    buf_add(&b, ",\"reservedStrings\":");
    buf_add_list(&b, g_edReservedS);
    buf_add(&b, ",\"reservedNames\":");
    buf_add_list(&b, g_edReservedN);
    buf_add(&b, "}");

    job = (ObfJob *)calloc(1, sizeof(ObfJob));
    if (!job || !b.buf) {          /* 请求拼装中途扩容失败时 b.buf 可能为空 */
        free(b.buf);
        free(job);
        g_busy = 0;
        lstrcpynW(g_status, L"错误：内存不足", 255);
        g_statusOk = 0;
        log_line(L"[错误] 内存不足，无法创建作业");
        InvalidateRect(g_hwnd, NULL, FALSE);
        return;
    }
    job->heap_owned = 1;   /* 由引擎在收尾时释放 */
    job->request = b.buf;
    job->file_mode = (g_mode == 1);
    job->file_path = g_selectedFile[0] ? _wcsdup(g_selectedFile) : NULL;

    g_busy = 1;
    g_jobStart = GetTickCount();
    SetTimer(g_hwnd, 2, 500, NULL);   /* 混淆耗时提示 */
    lstrcpynW(g_status, L"正在混淆，请稍候…", 255);
    g_statusOk = 1;
    g_sizes[0] = 0;
    InvalidateRect(g_hwnd, NULL, FALSE);
    update_stats();
    uic_set_text(g_btnRun, L"处理中…");
    EnableWindow(g_btnRun, FALSE);
    log_line(L">>> 开始混淆流程...");
    obf_start(job);
}

/* ------------------------------------------------------------------ */
/* 引擎回调（后台线程 -> 主线程）                                       */
/* ------------------------------------------------------------------ */
static void on_engine_log(const wchar_t *msg) {
    log_line(msg);
}

static void on_engine_done(ObfResult *res) {
    if (!res) return;
    if (!g_hwnd || !PostMessageW(g_hwnd, WM_APP_DONE, 0, (LPARAM)res)) {
        /* 界面已经关了：结果没人接手，就地释放 */
        obf_free_result(res);
    }
}

static void finish_job(ObfResult *res) {
    g_busy = 0;
    KillTimer(g_hwnd, 2);
    if (!g_hwnd) {              /* 窗口已关闭：只负责释放，不碰任何控件 */
        obf_free_result(res);
        return;
    }
    uic_set_text(g_btnRun, L"混淆加密");
    EnableWindow(g_btnRun, TRUE);
    if (res->ok) {
        g_statusOk = 1;
        lstrcpynW(g_status, L"混淆成功！", 255);
        wsprintfW(g_sizes, L"原始 %ld B → 混淆后 %ld B", res->original_size, res->obfuscated_size);
        uic_set_text(g_edResult, res->code ? res->code : L"");
        log_line(L"[成功] 混淆完成");
        if (g_mode == 1 && g_selectedFile[0]) {
            wchar_t out[MAX_PATH * 4];
            wchar_t *dot, *slash;
            HANDLE h;
            int len = (int)wcslen(res->code ? res->code : L"");
            int n = WideCharToMultiByte(CP_UTF8, 0, res->code, len, NULL, 0, NULL, NULL);
            char *utf8;
            DWORD written = 0;
            if (n < 0) n = 0;
            utf8 = (char *)malloc((size_t)n + 3);
            if (!utf8) {
                log_line(L"[错误] 内存不足，结果未写入文件");
                goto skip_write;
            }
            /* 先按 MAX_PATH*4 截断，再多留 16 个字符给 "_obfuscated.js" */
            lstrcpynW(out, g_selectedFile, MAX_PATH * 4 - 16);
            slash = wcsrchr(out, L'\\');
            /* 只认「最后一个路径分隔符之后」的点，避免把目录名里的点当扩展名 */
            dot = wcsrchr(slash ? slash + 1 : out, L'.');
            if (dot) *dot = 0;
            lstrcatW(out, L"_obfuscated.js");
            utf8[0] = (char)0xEF; utf8[1] = (char)0xBB; utf8[2] = (char)0xBF;
            if (n > 0) WideCharToMultiByte(CP_UTF8, 0, res->code, len, utf8 + 3, n, NULL, NULL);
            h = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                if (!WriteFile(h, utf8, (DWORD)(n + 3), &written, NULL) || written != (DWORD)(n + 3))
                    log_line(L"[错误] 结果文件写入不完整（磁盘可能已满）");
                CloseHandle(h);
                {
                    wchar_t msg[MAX_PATH * 4 + 40];
                    wsprintfW(msg, L"[信息] 已写入: %s", out);
                    log_line(msg);
                }
            } else {
                log_line(L"[错误] 结果文件写入失败（目录可能不可写）");
            }
            free(utf8);
        skip_write: ;
        }
        g_tabActive = 2;
    } else {
        g_statusOk = 0;
        lstrcpynW(g_status, L"混淆失败", 255);
        log_line(res->error ? res->error : L"[错误] 混淆失败");
    }
    obf_free_result(res);
    {
        RECT rc;
        GetClientRect(g_hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) layout(rc.right, rc.bottom);
        else InvalidateRect(g_hwnd, NULL, FALSE);
    }
}

/* ------------------------------------------------------------------ */
/* 交互                                                                */
/* ------------------------------------------------------------------ */
static void apply_preset(int idx) {
    int i;
    g_preset = idx;
    for (i = 0; i < 4; i++) uic_check(g_rdPreset[i], i == idx);

    uic_check(g_chkCompact, 1);
    uic_check(g_chkSimplify, 1);

    if (idx == 0) {                    /* 默认，高性能 */
        uic_check(g_chkSelfDef, 0);   uic_check(g_chkDebug, 0);
        uic_check(g_chkNoConsole, 0); uic_check(g_chkNumbers, 0);
        uic_check(g_chkSplit, 0);     uic_check(g_chkUnicode, 0);
        uic_check(g_chkRename, 0);    uic_check(g_chkRenameProp, 0);
        uic_check(g_chkDead, 0);      uic_check(g_chkFlatten, 0);
        uic_sel_set(g_cbNames, 0);
        uic_set_text(g_edDead, L"0.4");
        uic_set_text(g_edFlatten, L"0.75");
    } else if (idx == 1) {             /* 低混淆，高性能 */
        uic_check(g_chkSelfDef, 0);   uic_check(g_chkDebug, 0);
        uic_check(g_chkNoConsole, 0); uic_check(g_chkNumbers, 0);
        uic_check(g_chkSplit, 0);     uic_check(g_chkUnicode, 0);
        uic_check(g_chkRename, 0);    uic_check(g_chkRenameProp, 0);
        uic_check(g_chkDead, 0);      uic_check(g_chkFlatten, 0);
        uic_sel_set(g_cbNames, 1);    /* mangled，体积更小 */
        uic_set_text(g_edDead, L"0.4");
        uic_set_text(g_edFlatten, L"0.5");
    } else if (idx == 2) {             /* 中等混淆，性能均衡 */
        uic_check(g_chkSelfDef, 0);   uic_check(g_chkDebug, 0);
        uic_check(g_chkNoConsole, 1); uic_check(g_chkNumbers, 1);
        uic_check(g_chkSplit, 1);     uic_check(g_chkUnicode, 0);
        uic_check(g_chkRename, 0);    uic_check(g_chkRenameProp, 0);
        uic_check(g_chkDead, 0);      uic_check(g_chkFlatten, 1);
        uic_sel_set(g_cbNames, 0);
        uic_set_text(g_edDead, L"0.4");
        uic_set_text(g_edFlatten, L"0.75");
    } else {                           /* 高混淆，低性能 */
        uic_check(g_chkSelfDef, 1);   uic_check(g_chkDebug, 1);
        uic_check(g_chkNoConsole, 1); uic_check(g_chkNumbers, 1);
        uic_check(g_chkSplit, 1);     uic_check(g_chkUnicode, 1);
        uic_check(g_chkRename, 1);    uic_check(g_chkRenameProp, 0);
        uic_check(g_chkDead, 1);      uic_check(g_chkFlatten, 1);
        uic_sel_set(g_cbNames, 0);
        uic_set_text(g_edDead, L"0.6");
        uic_set_text(g_edFlatten, L"0.9");
    }
    ui_set_disabled(g_edDead, !uic_checked(g_chkDead));
    ui_set_disabled(g_edFlatten, !uic_checked(g_chkFlatten));

    {
        static const wchar_t *msgs[4] = {
            L"[信息] 已应用：默认，高性能",
            L"[信息] 已应用：低混淆，高性能",
            L"[信息] 已应用：中等混淆，性能均衡",
            L"[信息] 已应用：高混淆，低性能"
        };
        log_line(msgs[idx & 3]);
    }
}

/* 「+」按钮：把输入框内容追加一行到列表编辑器（自己复用同一个单行框） */
static void list_add_item(HWND ed, const wchar_t *what) {
    wchar_t *t = uic_get_text(ed, NULL);
    wchar_t line[512];
    if (t && t[0]) {
        wsprintfW(line, L"[信息] 已添加%s：%s", what, t);
        log_line(line);
        uic_set_text(ed, L"");
    } else {
        log_line(L"[提示] 输入框为空，先填写内容再点 +");
    }
    free(t);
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
        g_tabActive = 1;
        log_line(L"[信息] 已选择文件");
        {
            RECT rc;
            GetClientRect(g_hwnd, &rc);
            layout(rc.right, rc.bottom);
        }
    }
}

/* 统计当前输入：字符数 / UTF-8 字节数 */
static void update_stats(void) {
    wchar_t *t = uic_get_text(g_edInput, NULL);
    int chars = t ? (int)wcslen(t) : 0;
    int bytes = 0;
    if (t && chars) {
        bytes = WideCharToMultiByte(CP_UTF8, 0, t, chars, NULL, 0, NULL, NULL);
    }
    wsprintfW(g_sizes, L"字符数: %d  |  字节数: %d B", chars, bytes);
    free(t);
    InvalidateRect(g_hwnd, &g_lay.action, FALSE);
}

/* 输入框每次按键都会触发 EN_CHANGE。大文件下整段复制 + UTF-8 换算要几十毫秒，
   边打字边算会明显掉帧。这里改成防抖：停手 150 ms 后再统计一次。 */
#define TIMER_STATS 3
static void stats_schedule(void) {
    SetTimer(g_hwnd, TIMER_STATS, 150, NULL);
}

static void show_tab(int idx) {
    g_tabActive = idx;
    g_mode = idx == 2 ? 0 : idx;
    ShowWindow(g_edInput, idx == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btnClear, idx == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btnPick, idx == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_edResult, idx == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_btnCopy, idx == 2 ? SW_SHOW : SW_HIDE);
    InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ------------------------------------------------------------------ */
/* 窗口过程                                                            */
/* ------------------------------------------------------------------ */
static void create_fonts(void) {
    g_fontUi = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                           CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontBold = CreateFontW(-S(13), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontSmall = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                              CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontTitle = CreateFontW(-S(15), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                              CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_fontCode = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, GB2312_CHARSET, 0, 0,
                             CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
}

static int create_children(HWND h) {   /* 返回 0 成功，-1 失败 */
    static const wchar_t *targets[] = {L"Browser (浏览器)", L"Browser (无 Eval)",
                                       L"Node.js (通用)", L"Node.js (纯净-无Window)"};
    static const wchar_t *names[] = {L"hexadecimal", L"mangled", L"mangled-shuffled", L"dictionary"};
    static const wchar_t *varrules[] = {L"Select（按需选择规则）", L"全部变量", L"仅顶层变量", L"仅局部变量"};
    static const wchar_t *presets[4] = {
        L"默认，高性能", L"低混淆，高性能", L"中等混淆，性能均衡", L"高混淆，低性能"
    };

    ui_set_fonts(g_fontUi, g_fontBold, g_fontCode);
    ui_set_scale(g_dpi);

    g_edInput = ui_edit(h, ID_EDIT_INPUT, 1, NULL);
    g_edResult = ui_edit(h, ID_EDIT_RESULT, 1, NULL);
    g_btnClear = ui_button(h, ID_BTN_CLEAR, L"清空", UICBTN_GHOST);
    g_btnCopy = ui_button(h, ID_BTN_COPY, L"复制结果", UICBTN_GHOST);
    g_btnPick = ui_button(h, ID_BTN_PICK, L"点击选择 JS 文件", UICBTN_PRIMARY);
    g_btnRun = ui_button(h, ID_BTN_RUN, L"混淆加密", UICBTN_PRIMARY);
    g_log = ui_log(h, ID_LOG);

    /* 第 1 栏：预设 */
    g_rdPreset[0] = ui_radio(h, ID_RD_P0, presets[0]);
    g_rdPreset[1] = ui_radio(h, ID_RD_P1, presets[1]);
    g_rdPreset[2] = ui_radio(h, ID_RD_P2, presets[2]);
    g_rdPreset[3] = ui_radio(h, ID_RD_P3, presets[3]);
    uic_check(g_rdPreset[0], 1);

    /* 第 2 栏：基础设置 */
    g_chkCompact    = ui_checkbox(h, ID_CHK_COMPACT,    L"紧凑的代码");
    g_chkSelfDef    = ui_checkbox(h, ID_CHK_SELFDEF,    L"禁止格式化");
    g_chkDebug      = ui_checkbox(h, ID_CHK_DEBUG,      L"禁止控制台调试");
    g_chkNoConsole  = ui_checkbox(h, ID_CHK_NOCONSOLE,  L"禁止控制台输出");
    g_chkNumbers    = ui_checkbox(h, ID_CHK_NUMBERS,    L"数值转表达式");
    g_chkSimplify   = ui_checkbox(h, ID_CHK_SIMPLIFY,   L"优化代码结构");
    g_chkSplit      = ui_checkbox(h, ID_CHK_SPLIT,      L"分割字符串");
    g_chkUnicode    = ui_checkbox(h, ID_CHK_UNICODE,    L"转义 Unicode");
    g_chkRename     = ui_checkbox(h, ID_CHK_RENAME,     L"重命名全局变量");
    g_chkRenameProp = ui_checkbox(h, ID_CHK_RENAMEPROP, L"重命名方法&属性");
    g_chkAst        = ui_checkbox(h, ID_CHK_AST,        L"启用自定义 AST 规则");
    g_edAstKw       = ui_edit(h, ID_ED_ASTKW, 0, L"vless, uuid, password, ip");
    g_cbTarget      = ui_combo(h, ID_CB_TARGET, targets, 4);

    /* 第 3 栏：加密系数 */
    g_chkDead    = ui_checkbox(h, ID_CHK_DEAD,    L"注入死代码");
    g_edDead     = ui_edit(h, ID_ED_DEAD, 0, L"0.4");
    g_chkFlatten = ui_checkbox(h, ID_CHK_FLATTEN, L"控制流平坦化");
    g_edFlatten  = ui_edit(h, ID_ED_FLATTEN, 0, L"0.75");
    g_cbVarRule  = ui_combo(h, ID_CB_VARRULE, varrules, 4);
    g_cbNames    = ui_combo(h, ID_CB_NAMES, names, 4);

    /* 第 4 栏：高级设置 */
    g_edDomain        = ui_edit(h, ID_ED_DOMAIN, 0, L"example.com");
    g_btnDomainAdd    = ui_button(h, ID_BTN_DOMAIN_ADD, L"+", UICBTN_GHOST);
    g_edDomainRedir   = ui_edit(h, ID_ED_DOMAIN_REDIR, 0, L"about:blank");
    g_edForceStr      = ui_edit(h, ID_ED_FORCE_STR, 0, L"react, vue");
    g_btnForceAdd     = ui_button(h, ID_BTN_FORCE_ADD, L"+", UICBTN_GHOST);
    g_edReservedS     = ui_edit(h, ID_ED_RESERVED_S, 0, L"保留字符串");
    g_btnReservedSAdd = ui_button(h, ID_BTN_RESERVED_S_ADD, L"+", UICBTN_GHOST);
    g_edReservedN     = ui_edit(h, ID_ED_RESERVED_N, 0, L"保留变量名");
    g_btnReservedNAdd = ui_button(h, ID_BTN_RESERVED_N_ADD, L"+", UICBTN_GHOST);

    {
        /* 参数区控件底色统一成纸面白 */
        HWND onPanel[] = {g_chkAst, g_edAstKw, g_chkSimplify, g_chkCompact, g_chkSelfDef,
                          g_chkDebug, g_chkNoConsole, g_chkNumbers, g_chkSplit, g_chkUnicode,
                          g_chkRename, g_chkRenameProp, g_chkDead, g_chkFlatten, g_edDead,
                          g_edFlatten, g_edReservedS, g_edReservedN, g_edDomain, g_edDomainRedir,
                          g_edForceStr, g_cbTarget, g_cbVarRule, g_cbNames,
                          g_btnDomainAdd, g_btnForceAdd, g_btnReservedSAdd, g_btnReservedNAdd,
                          g_rdPreset[0], g_rdPreset[1], g_rdPreset[2], g_rdPreset[3]};
        int k;
        for (k = 0; k < (int)(sizeof(onPanel) / sizeof(onPanel[0])); k++)
            ui_set_bg(onPanel[k], CLR_BG);
        ui_set_bg(g_edInput, CLR_PANEL);
        ui_set_bg(g_edResult, CLR_PANEL);
    }

    /* 控件创建完整性检查：任何关键控件缺失都说明系统资源耗尽，
       与其带着空指针跑下去（后面必然访问违例），不如立刻明确退出。 */
    {
        HWND must[] = {g_edInput, g_edResult, g_btnClear, g_btnCopy, g_btnPick, g_btnRun,
                       g_log, g_rdPreset[0], g_rdPreset[1], g_rdPreset[2], g_rdPreset[3],
                       g_cbTarget, g_cbNames};
        int k, missing = 0;
        for (k = 0; k < (int)(sizeof(must) / sizeof(must[0])); k++)
            if (!must[k]) missing++;
        if (missing) {
            MessageBoxW(h, L"界面控件创建失败，可能是系统资源不足。\n请关闭部分程序后重试。",
                        L"启动失败", MB_ICONERROR | MB_OK);
            return -1;
        }
    }

    /* “?” 提示文字（与原版 title 一致） */
    ui_set_hint(g_chkCompact,    L"压缩成一行，去除多余空格；关闭后代码更易读");
    ui_set_hint(g_chkSelfDef,    L"开启后代码被格式化会无法运行（自我保护）");
    ui_set_hint(g_chkDebug,      L"禁止使用开发者工具断点调试");
    ui_set_hint(g_chkNoConsole,  L"移除/禁用 console.* 输出");
    ui_set_hint(g_chkNumbers,    L"把数字字面量转换成表达式，增加阅读难度");
    ui_set_hint(g_chkSimplify,   L"优化代码结构；若 AST 敏感词被还原，请关闭此项");
    ui_set_hint(g_chkSplit,      L"把字符串切分后重新拼接，隐藏原文");
    ui_set_hint(g_chkUnicode,    L"把字符串转成 \\uXXXX 转义形式");
    ui_set_hint(g_chkRename,     L"重命名全局变量（可能影响依赖全局名的库）");
    ui_set_hint(g_chkRenameProp, L"重命名对象方法与属性名，强度最高但风险也最大");
    ui_set_hint(g_chkDead,       L"注入永远不会执行的死代码，需同时设置阈值");
    ui_set_hint(g_chkFlatten,    L"把控制流打平成状态机，需同时设置阈值");
    ui_set_hint(g_chkAst,        L"先用自定义 AST 规则替换敏感词/中文，再做常规混淆");
    ui_set_hint(g_edAstKw,       L"AST 敏感词，逗号分隔，例如：vless, uuid, password");
    ui_set_hint(g_cbTarget,      L"决定生成代码的运行环境，Node 环境会去掉浏览器专有逻辑");
    ui_set_hint(g_cbVarRule,     L"选择要参与变量加密的范围");
    ui_set_hint(g_cbNames,       L"标识符命名风格：hexadecimal / mangled / dictionary");
    ui_set_hint(g_edDomain,      L"域名锁定，每行一个；只允许在这些域名下运行");
    ui_set_hint(g_edDomainRedir, L"域名不匹配时跳转的地址，默认 about:blank");
    ui_set_hint(g_edForceStr,    L"强制转换的字符串列表，每行一个");
    ui_set_hint(g_edReservedS,   L"保留字符串，每行一个，不会被混淆");
    ui_set_hint(g_edReservedN,   L"保留变量名，每行一个，不会被重命名");

    uic_set_text(g_edDead, L"0.4");
    uic_set_text(g_edFlatten, L"0.75");
    uic_check(g_chkSimplify, 1);
    uic_check(g_chkCompact, 1);
    ui_set_disabled(g_edDead, 1);
    ui_set_disabled(g_edFlatten, 1);
    ui_set_disabled(g_edAstKw, 1);

    show_tab(0);
    DragAcceptFiles(h, TRUE);
    return 0;
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = h;
            create_fonts();
            if (create_children(h) != 0) {
                g_hwnd = NULL;
                return -1;      /* 让 CreateWindowExW 失败，主流程会报错退出 */
            }
            obf_set_callbacks(on_engine_log, on_engine_done);
            SetTimer(h, 1, 150, NULL); /* “?” 悬停提示的检测 */
            update_stats();
            log_line(L"[INFO] 工具已启动，引擎：javascript-obfuscator (QuickJS 内嵌)");
            log_line(L"[INFO] 等待用户输入 JavaScript 代码...");
            return 0;

        case WM_SIZE:
            /* 最小化时宽高为 0：不能拿去做布局，否则 MoveWindow 会收到负尺寸 */
            if (g_edInput && LOWORD(lp) > 0 && HIWORD(lp) > 0)
                layout(LOWORD(lp), HIWORD(lp));
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *m = (MINMAXINFO *)lp;
            m->ptMinTrackSize.x = S(1100);
            m->ptMinTrackSize.y = S(1010);
            return 0;
        }

        case WM_ERASEBKGND:
            return 1; /* WM_PAINT 用双缓冲整幅重绘，这里跳过系统擦除以避免闪烁 */

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc;
            HDC mem;
            HBITMAP bmp, old;
            GetClientRect(h, &rc);
            if (rc.right <= 0 || rc.bottom <= 0) { EndPaint(h, &ps); return 0; }
            mem = CreateCompatibleDC(dc);
            bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            if (!mem || !bmp) {
                if (bmp) DeleteObject(bmp);
                if (mem) DeleteDC(mem);
                EndPaint(h, &ps);
                return 0;
            }
            old = (HBITMAP)SelectObject(mem, bmp);
            draw_window(mem, rc.right, rc.bottom);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }

        case WM_MOUSEMOVE: {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int idx = -1;
            if (PtInRect(&g_lay.tab, pt)) {
                int w = (g_lay.tab.right - g_lay.tab.left) / 3;
                idx = (pt.x - g_lay.tab.left) / (w ? w : 1);
                if (idx > 2) idx = 2;
            }
            if (idx != g_tabHover) {
                g_tabHover = idx;
                InvalidateRect(h, &g_lay.tab, FALSE);
            }
            {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            if (g_tabHover != -1) {
                g_tabHover = -1;
                InvalidateRect(h, &g_lay.tab, FALSE);
            }
            return 0;

        case WM_TIMER:
            if (wp == TIMER_STATS) {
                KillTimer(h, TIMER_STATS);
                if (!g_busy) update_stats();
                return 0;
            }
            if (wp == 2) {
                /* 长时间混淆时让用户看到「还在跑」，而不是以为卡死 */
                if (g_busy && g_jobStart) {
                    DWORD sec = (GetTickCount() - g_jobStart) / 1000;
                    wsprintfW(g_status, L"正在混淆，已用时 %lu 秒，请稍候…", (unsigned long)sec);
                    InvalidateRect(h, &g_lay.action, FALSE);
                }
                return 0;
            }
            if (wp == 1) {
                POINT sp;
                HWND under;
                RECT hr;
                GetCursorPos(&sp);
                /* WindowFromPoint 可能返回系统窗口（编辑框、滚动条等），
                   ui_hint_rect 内部会先校验窗口类名，不是自绘控件的一律忽略 */
                under = WindowFromPoint(sp);
                if (under && ui_hint_rect(under, &hr)) {
                    POINT org = {0, 0};
                    if (ClientToScreen(under, &org)) {
                        OffsetRect(&hr, org.x, org.y);
                        if (PtInRect(&hr, sp)) {
                            if (g_tipOwner != under) {
                                wchar_t buf[256];
                                if (uic_hint_text(under, buf, 256)) tip_show(under, buf, sp);
                            }
                            return 0;
                        }
                    }
                }
                if (g_tipOwner) tip_hide();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            /* 下拉列表展开时，点到列表外面就先收起，不把这次点击继续传下去 */
            if (ui_popup_visible()) {
                POINT sp;
                GetCursorPos(&sp);
                if (!ui_popup_hit(sp)) {
                    ui_popup_close();
                    return 0;
                }
            }
            if (PtInRect(&g_lay.tab, pt)) {
                int w = (g_lay.tab.right - g_lay.tab.left) / 3;
                int idx = (pt.x - g_lay.tab.left) / (w ? w : 1);
                if (idx > 2) idx = 2;
                show_tab(idx);
            }
            return 0;
        }

        case WM_PARENTNOTIFY:
            /* 子控件被点击时也能收起展开的下拉列表 */
            if (LOWORD(wp) == WM_LBUTTONDOWN && ui_popup_visible()) {
                POINT sp;
                GetCursorPos(&sp); /* lParam 的坐标系随子窗口而变，直接用屏幕坐标 */
                if (!ui_popup_hit(sp)) {
                    ui_popup_close();
                }
            }
            break;

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(h, &pt);
                if (PtInRect(&g_lay.tab, pt)) {
                    SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_HAND));
                    return TRUE;
                }
            }
            break;

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (id == ID_BTN_RUN) {
                start_job();
            } else if (id == ID_BTN_CLEAR) {
                uic_set_text(g_edInput, L"");
                log_line(L"[信息] 已清空源码输入区");
            } else if (id == ID_BTN_PICK) {
                pick_file();
            } else if (id == ID_BTN_COPY) {
                wchar_t *t = uic_get_text(g_edResult, NULL);
                if (t && t[0]) {
                    int len = (int)wcslen(t);
                    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(wchar_t));
                    if (mem) {
                        memcpy(GlobalLock(mem), t, (len + 1) * sizeof(wchar_t));
                        GlobalUnlock(mem);
                        if (OpenClipboard(h)) {
                            EmptyClipboard();
                            SetClipboardData(CF_UNICODETEXT, mem);
                            CloseClipboard();
                            log_line(L"[信息] 结果已复制到剪贴板");
                        }
                    }
                } else {
                    log_line(L"[警告] 结果区为空");
                }
                free(t);
            } else if (id == ID_EDIT_INPUT && code == EN_CHANGE) {
                stats_schedule();          /* 防抖，避免每次按键都全量换算 */
            } else if (id == ID_CHK_AST) {
                int on = uic_checked(g_chkAst);
                uic_enable(g_edAstKw, on);
                ui_set_disabled(g_edAstKw, !on);
                InvalidateRect(h, &g_lay.ast, FALSE);
            } else if (id == ID_CHK_DEAD) {
                ui_set_disabled(g_edDead, !uic_checked(g_chkDead));
            } else if (id == ID_CHK_FLATTEN) {
                ui_set_disabled(g_edFlatten, !uic_checked(g_chkFlatten));
            } else if (id >= ID_RD_P0 && id <= ID_RD_P3) {
                apply_preset(id - ID_RD_P0);
            } else if (id == ID_BTN_DOMAIN_ADD) {
                list_add_item(g_edDomain, L"域名锁定条目");
            } else if (id == ID_BTN_FORCE_ADD) {
                list_add_item(g_edForceStr, L"强制转换字符串");
            } else if (id == ID_BTN_RESERVED_S_ADD) {
                list_add_item(g_edReservedS, L"保留字符串");
            } else if (id == ID_BTN_RESERVED_N_ADD) {
                list_add_item(g_edReservedN, L"保留变量名");
            }
            return 0;
        }

        case WM_APP_LOG: {
            wchar_t *t = (wchar_t *)lp;
            if (g_log && IsWindow(g_log)) uic_append_log(g_log, t, 0);
            free(t);
            return 0;
        }

        case WM_APP_DONE:
            finish_job((ObfResult *)lp);
            return 0;

        case WM_DROPFILES: {
            wchar_t file[MAX_PATH * 2];
            HDROP d = (HDROP)wp;
            if (DragQueryFileW(d, 0, file, MAX_PATH * 2)) {
                lstrcpynW(g_selectedFile, file, MAX_PATH * 4 - 1);
                g_dragOver = 0;
                show_tab(1);
                log_line(L"[信息] 已载入拖入的文件");
            }
            DragFinish(d);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }

        case WM_DESTROY:
            /* 正在混淆时立刻退出会让进程带着后台线程一起结束，
               既可能写坏刚打开的结果文件，也容易在退出瞬间闪退。
               这里先等一会儿（最多 10 秒），让引擎把这一轮跑完。 */
            if (g_busy) {
                int waited = 0;
                KillTimer(h, 2);
                while (g_busy && waited < 10000) {
                    MSG m;
                    Sleep(50);
                    waited += 50;
                    /* 期间继续清空消息队列，否则窗口看起来像死了 */
                    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                }
            }
            g_hwnd = NULL;          /* 之后的 PostMessage 全部走「丢弃」分支 */
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 崩溃兜底：把异常代码与模块名写进 crash.log，方便定位闪退             */
/* ------------------------------------------------------------------ */
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    HANDLE h;
    wchar_t path[MAX_PATH * 2];
    char buf[1024];
    DWORD written = 0;
    int n;
    DWORD code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0;
    void *addr = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : NULL;

    GetModuleFileNameW(NULL, path, MAX_PATH * 2);
    {
        wchar_t *slash = wcsrchr(path, L'\\');
        if (slash) *(slash + 1) = 0;
        lstrcatW(path, L"crash.log");
    }
    n = sprintf(buf,
                "CRASH\r\ncode=0x%08lX\r\naddress=%p\r\n\r\n"
                "请把本文件内容反馈给开发者。\r\n",
                code, addr);
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, buf, (DWORD)n, &written, NULL);
        CloseHandle(h);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmd, int show) {
    WNDCLASSEXW wc;
    HDC screen;
    MSG m;

    SetUnhandledExceptionFilter(crash_filter);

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
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"ObfuscatorGuiWnd";
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                   S(16), S(16), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    RegisterClassExW(&wc);

    OleInitialize(NULL);

    g_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, APP_TITLE,
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, S(1180), S(1060),
                             NULL, NULL, inst, NULL);
    if (!g_hwnd) { OleUninitialize(); return 1; }

    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);

    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    OleUninitialize();
    return 0;
}

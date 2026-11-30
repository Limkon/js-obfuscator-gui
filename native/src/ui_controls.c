/* ------------------------------------------------------------------
 * ui_controls.c —— 自绘控件实现
 *
 * 每个控件都是一块子窗口，WM_PAINT 全部自己画：
 *   · 圆角卡片 / 1px 细边框 / 悬停高亮 / 按下位移
 *   · 复选框是 14x14 的圆角方块 + 勾
 *   · 下拉框点击后弹出无边框列表（自绘）
 *   · 多行编辑框承载真实 EDIT 子控件，但去掉 3D 边框，改由父级画边框
 * ------------------------------------------------------------------ */
#define _WIN32_WINNT 0x0601
#include "ui_controls.h"
#include "ui_draw.h"
#include <windowsx.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define UIC_CLASS L"ObfUiControl"
#define UIC_POPUP_CLASS L"ObfUiPopup"

static LRESULT CALLBACK PopupProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

typedef struct UiControl {
    int kind;
    int id;
    int style;
    int dpi;
    int hover, pressed, checked, focused, disabled;
    int sel;                 /* combo 当前项 */
    wchar_t text[512];       /* 按钮/复选框文字、单行编辑内容 */
    wchar_t cue[128];
    int multiline;
    HWND child;              /* 多行编辑框内部的真实 EDIT */
    wchar_t **items;
    int itemCount;
    /* 日志环形缓冲 */
    wchar_t *logBuf;
    int logLen, logCap;
    int *logTones;
    int logToneCap;
    int cellH, cellW;
    COLORREF bg;
    wchar_t hint[256];       /* “?” 气泡的提示文字（空则不画） */
} UiControl;

/* 安全取控件：先确认窗口类名，避免把别的窗口的 USERDATA 当 UiControl 解引用 */
static UiControl *ctl_of(HWND h) {
    wchar_t cls[64];
    if (!h || !IsWindow(h)) return NULL;
    if (GetClassNameW(h, cls, 64) <= 0) return NULL;
    if (lstrcmpW(cls, UIC_CLASS) != 0 && lstrcmpW(cls, UIC_POPUP_CLASS) != 0) return NULL;
    return (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);
}

static HFONT g_fontUi, g_fontBold, g_fontCode;
static int g_dpi = 96;
static int S(int v) { return MulDiv(v, g_dpi, 96); }

void ui_set_bg(HWND h, COLORREF bg) {
    UiControl *c = (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (c) {
        c->bg = bg;
        InvalidateRect(h, NULL, FALSE);
    }
}

void ui_set_fonts(HFONT fontUi, HFONT fontBold, HFONT fontCode) {
    g_fontUi = fontUi;
    g_fontBold = fontBold;
    g_fontCode = fontCode;
}

void ui_set_scale(int dpi) {
    g_dpi = dpi < 96 ? 96 : dpi;
}

/* ================================================================== */
/* 日志缓冲（纯数据，绘制时按行画）                                    */
/* ================================================================== */
static void log_reset(UiControl *c) {
    if (!c) return;
    c->logLen = 0;
    if (c->logCap < 4096 || !c->logBuf) {
        wchar_t *nb = (wchar_t *)realloc(c->logBuf, (size_t)65536 * sizeof(wchar_t));
        if (!nb) { c->logBuf = NULL; c->logCap = 0; c->logLen = 0; return; }
        c->logBuf = nb;
        c->logCap = 65536;
    }
    c->logBuf[0] = 0;
}

static UiControl *ctl_of(HWND h);
static void log_ensure(UiControl *c, int need) {
    if (!c) return;
    if (c->logCap == 0 || !c->logBuf) log_reset(c);
    if (need < 0) return;
    if (c->logLen + need + 2 > c->logCap) {
        /* 用 long long 计算：int 下 (logLen+need+2)*2 在接近 1G 时会回绕成负数，
           随后 realloc 收到巨大的 size_t，直接失败或行为未定义。 */
        long long want = (long long)c->logLen + need + 2;
        long long cap = want * 2;
        wchar_t *nb;
        if (cap > 8LL * 1024 * 1024) cap = 8LL * 1024 * 1024;   /* 日志上限 8M 字符 */
        if (want > cap) return;                                  /* 单条日志就超上限：丢弃 */
        nb = (wchar_t *)realloc(c->logBuf, (size_t)cap * sizeof(wchar_t));
        if (!nb) return;              /* 分配失败就丢弃这条日志，绝不越界写 */
        c->logBuf = nb;
        c->logCap = (int)cap;
    }
    /* 行数过多时丢掉前 1/3，防止越来越慢 */
    if (c->logLen > 120000) {
        int keep = c->logLen - 80000;
        int k = 0;
        while (k < keep && c->logBuf[k] != L'\n') k++;
        if (k < keep) k++;
        memmove(c->logBuf, c->logBuf + k, (size_t)(c->logLen - k + 1) * sizeof(wchar_t));
        c->logLen -= k;
    }
}

static void log_append(UiControl *c, const wchar_t *line, int tone) {
    int n;
    (void)tone;
    if (!c || !line) return;
    n = (int)wcslen(line);
    log_ensure(c, n + 2);
    if (!c->logBuf || c->logCap <= 0 || c->logLen + n + 2 > c->logCap) return;
    memcpy(c->logBuf + c->logLen, line, (size_t)n * sizeof(wchar_t));
    c->logLen += n;
    c->logBuf[c->logLen++] = L'\n';
    c->logBuf[c->logLen] = 0;
}

/* ================================================================== */
/* 绘制                                                                */
/* ================================================================== */
static wchar_t *edit_child_text(HWND child);
static wchar_t *soft_wrap(const wchar_t *src);
static wchar_t *soft_unwrap(const wchar_t *src);
static RECT draw_hint_bubble(HDC dc, UiControl *c, int textX, int textRight, RECT rc);

static void draw_checkbox(HDC dc, UiControl *c, RECT rc) {
    int box = S(14);
    int x = rc.left + S(2);
    int y = rc.top + (rc.bottom - rc.top - box) / 2;
    RECT boxRc = {x, y, x + box, y + box};
    COLORREF brd = c->disabled ? RGB(0xdd, 0xdd, 0xdd)
                               : (c->hover ? CLR_PRIMARY_DARK : RGB(0xcc, 0xd3, 0xd9));
    COLORREF fill = c->checked ? (c->disabled ? CLR_PRIMARY : CLR_PRIMARY) : RGB(0xff, 0xff, 0xff);
    int textX;

    ui_fill_round(dc, boxRc, S(3), fill, c->checked ? CLR_PRIMARY_DARK : brd);
    if (c->checked) {
        HPEN pen = CreatePen(PS_SOLID, S(2) > 1 ? S(2) : 1, RGB(0xff, 0xff, 0xff));
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, x + S(3), y + box / 2, NULL);
        LineTo(dc, x + S(6), y + box - S(4));
        LineTo(dc, x + box - S(3), y + S(4));
        SelectObject(dc, old);
        DeleteObject(pen);
    }
    textX = x + box + S(8);
    ui_text(dc, textX, rc.top + (rc.bottom - rc.top - S(16)) / 2, c->text,
            c->disabled ? CLR_TEXT_DIM : (c->hover ? CLR_TEXT_ACTIVE : CLR_TEXT), g_fontUi);
    draw_hint_bubble(dc, c, textX, textX + ui_text_width(dc, c->text, g_fontUi), rc);
}

/* 在文字末尾画一个小圆圈问号，返回它的矩形（局部坐标） */
static RECT draw_hint_bubble(HDC dc, UiControl *c, int textX, int textRight, RECT rc) {
    RECT none = {0, 0, 0, 0};
    int d = S(13);
    int y = rc.top + (rc.bottom - rc.top - d) / 2;
    int x;
    (void)textX;
    if (!c->hint[0]) return none;
    x = textRight + S(6);
    {
        HBRUSH br = CreateSolidBrush(CLR_PANEL);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0xbb, 0xbf, 0xc4));
        HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
        Ellipse(dc, x, y, x + d, y + d);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(br);
        DeleteObject(pen);
    }
    {
        SIZE sz;
        HGDIOBJ old = SelectObject(dc, g_fontUi);
        GetTextExtentPoint32W(dc, L"?", 1, &sz);
        SelectObject(dc, old);
        ui_text(dc, x + (d - sz.cx) / 2, y + (d - sz.cy) / 2, L"?",
                RGB(0x9a, 0x9f, 0xa5), g_fontUi);
    }
    none.left = x; none.top = y; none.right = x + d; none.bottom = y + d;
    return none;
}

/* 供 tooltip 计算热区（局部坐标） */
int ui_hint_rect(HWND h, RECT *out) {
    UiControl *c = ctl_of(h);
    RECT rc;
    int d, x, y, tw;
    if (!out) return 0;
    if (!c || !c->hint[0]) return 0;
    GetClientRect(h, &rc);
    {
        HDC hdc = GetDC(h);
        if (hdc) {
            tw = ui_text_width(hdc, c->text, c->kind == UIC_RADIO && c->checked ? g_fontBold : g_fontUi);
            ReleaseDC(h, hdc);
        } else {
            tw = S(60);
        }
    }
    d = S(13);
    x = rc.left + S(2) + S(14) + S(8) + tw + S(6);
    y = rc.top + (rc.bottom - rc.top - d) / 2;
    out->left = x; out->top = y; out->right = x + d; out->bottom = y + d;
    return 1;
}

int uic_hint_text(HWND h, wchar_t *out, int cap) {
    UiControl *c = ctl_of(h);
    if (!c || !c->hint[0] || !out) return 0;
    lstrcpynW(out, c->hint, cap);
    return 1;
}

void ui_set_hint(HWND h, const wchar_t *hint) {
    UiControl *c = ctl_of(h);
    if (!c) return;
    if (hint) lstrcpynW(c->hint, hint, 255);
    else c->hint[0] = 0;
    InvalidateRect(h, NULL, FALSE);
}

static void draw_radio(HDC dc, UiControl *c, RECT rc) {
    int d = S(14);
    int x = rc.left + S(2);
    int y = rc.top + (rc.bottom - rc.top - d) / 2;
    int cx = x + d / 2, cy = y + d / 2;
    int disabled = c->disabled;
    COLORREF ring = c->checked ? (disabled ? CLR_PRIMARY : CLR_PRIMARY_DARK)
                               : (c->hover && !disabled ? CLR_PRIMARY_DARK : RGB(0xcc, 0xd3, 0xd9));
    HGDIOBJ ob, op;
    HBRUSH fillBr = CreateSolidBrush(CLR_PANEL);
    HPEN pen = CreatePen(PS_SOLID, S(1) > 1 ? S(1) : 1, ring);
    ob = SelectObject(dc, fillBr);
    op = SelectObject(dc, pen);
    Ellipse(dc, x, y, x + d, y + d);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(fillBr);
    DeleteObject(pen);
    if (c->checked) {
        int r = S(3);
        HBRUSH dot = CreateSolidBrush(CLR_PRIMARY_DARK);
        HPEN np = CreatePen(PS_NULL, 0, RGB(0, 0, 0));
        ob = SelectObject(dc, dot);
        op = SelectObject(dc, np);
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(dot);
        DeleteObject(np);
    }
    ui_text(dc, x + d + S(8), rc.top + (rc.bottom - rc.top - S(16)) / 2, c->text,
            disabled ? CLR_TEXT_DIM : (c->checked ? CLR_TEXT_ACTIVE : CLR_TEXT),
            c->checked ? g_fontBold : g_fontUi);
    draw_hint_bubble(dc, c, x + d + S(8),
                     x + d + S(8) + ui_text_width(dc, c->text, c->checked ? g_fontBold : g_fontUi), rc);
}

static void draw_button(HDC dc, UiControl *c, RECT rc) {
    int primary = (c->style & UICBTN_PRIMARY) != 0;
    COLORREF fill, brd, txt;
    RECT r = rc;
    if (c->pressed) OffsetRect(&r, 0, S(1));


    if (primary) {
        fill = c->hover ? CLR_PRIMARY_DARK : CLR_PRIMARY;
        brd = c->hover ? CLR_TEXT_ACTIVE : CLR_PRIMARY_DARK;
        txt = RGB(0xff, 0xff, 0xff);
    } else {
        fill = c->hover ? CLR_HOVER : CLR_PANEL;
        brd = c->hover ? CLR_PRIMARY : CLR_BORDER;
        txt = c->hover ? CLR_TEXT_ACTIVE : CLR_TEXT;
    }
    ui_fill_round(dc, r, S(4), fill, brd);
    {
        HGDIOBJ old = SelectObject(dc, g_fontBold);
        SIZE sz;
        GetTextExtentPoint32W(dc, c->text, (int)wcslen(c->text), &sz);
        SelectObject(dc, old);
        ui_text(dc, r.left + (r.right - r.left - sz.cx) / 2,
                r.top + (r.bottom - r.top - sz.cy) / 2, c->text, txt, g_fontBold);
    }
}

static void draw_edit(HDC dc, UiControl *c, RECT rc) {
    RECT r = rc;
    COLORREF bg = c->disabled ? DISABLED_BG : (c->focused ? RGB(0xfa, 0xfa, 0xfa) : CLR_PANEL);
    ui_fill_round(dc, r, S(4), bg,
                  c->focused ? CLR_PRIMARY : CLR_BORDER);
    if (c->child) {
        /* 多行：真实 EDIT 子窗口负责滚动/选择，去掉边框只留我们画的圆角卡片 */
        MoveWindow(c->child, r.left + S(10), r.top + S(8),
                   r.right - r.left - S(20), r.bottom - r.top - S(16), TRUE);
        return;
    }
    if (c->text[0] == 0) {
        ui_text(dc, r.left + S(8), r.top + (r.bottom - r.top - S(17)) / 2, c->cue,
                c->disabled ? RGB(0xbb, 0xbb, 0xbb) : RGB(0xaa, 0xaa, 0xaa), g_fontUi);
    } else {
        ui_text(dc, r.left + S(8), r.top + (r.bottom - r.top - S(17)) / 2, c->text,
                c->disabled ? CLR_TEXT_DIM : CLR_TEXT_DARK, g_fontUi);
    }
}

static void draw_combo(HDC dc, UiControl *c, RECT rc) {
    RECT r = rc;
    COLORREF bg = c->disabled ? DISABLED_BG : (c->hover ? CLR_HOVER : CLR_PANEL);
    COLORREF brd = c->disabled ? CLR_BORDER : (c->hover ? CLR_PRIMARY : CLR_BORDER);
    ui_fill_round(dc, r, S(4), bg, brd);
    if (c->itemCount > 0 && c->sel >= 0 && c->sel < c->itemCount) {
        ui_text(dc, r.left + S(8), r.top + (r.bottom - r.top - S(17)) / 2,
                c->items[c->sel],
                c->sel == 0 && c->cue[0] ? RGB(0xaa, 0xaa, 0xaa)
                                         : (c->disabled ? CLR_TEXT_DIM : CLR_TEXT_DARK),
                g_fontUi);
    } else if (c->cue[0]) {
        ui_text(dc, r.left + S(8), r.top + (r.bottom - r.top - S(17)) / 2,
                c->cue, RGB(0xaa, 0xaa, 0xaa), g_fontUi);
    }
    {
        int ax = r.right - S(18);
        int ay = r.top + (r.bottom - r.top) / 2 - S(1);
        POINT pts[3];
        pts[0].x = ax;     pts[0].y = ay;
        pts[1].x = ax + S(8); pts[1].y = ay;
        pts[2].x = ax + S(4); pts[2].y = ay + S(5);
        {
            HBRUSH br = CreateSolidBrush(c->disabled ? RGB(0xbb, 0xbb, 0xbb)
                                                     : (c->hover ? CLR_TEXT_ACTIVE : RGB(0x99, 0x99, 0x99)));
            HPEN pen = CreatePen(PS_NULL, 0, RGB(0, 0, 0));
            HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
            Polygon(dc, pts, 3);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(br);
            DeleteObject(pen);
        }
    }
}

/* 在长度为 len 的行内查找子串，绝不越过行尾 */
static int wline_has(const wchar_t *p, int len, const wchar_t *needle) {
    int nlen = (int)wcslen(needle);
    int i;
    if (!p || !needle || nlen <= 0 || len < nlen) return 0;
    for (i = 0; i + nlen <= len; i++) {
        if (p[i] == needle[0] && wcsncmp(p + i, needle, (size_t)nlen) == 0) return 1;
    }
    return 0;
}

static void draw_log(HDC dc, UiControl *c, RECT rc) {
    RECT r = rc;
    HBRUSH br = CreateSolidBrush(CLR_LOG_BG);
    int lineH, maxLines, total, i, y;
    const wchar_t *p;

    FillRect(dc, &r, br);
    DeleteObject(br);

    if (!c || !c->logBuf || c->logLen <= 0) return;

    lineH = c->cellH > 0 ? c->cellH : S(17);
    if (lineH <= 0) lineH = S(17);
    maxLines = (r.bottom - r.top - S(12)) / lineH;
    if (maxLines <= 0) return;

    /* 日志块末尾一定以 '\n' 结尾，最后一段是空串 -> 实际行数 = 换行数 */
    total = 0;
    for (i = 0; i < c->logLen; i++)
        if (c->logBuf[i] == L'\n') total++;
    if (total <= 0) return;

    /* 只绘制最后 maxLines 行：从尾部往回数换行，不分配任何内存 */
    {
        int skip = total > maxLines ? total - maxLines : 0;
        int seen = 0;
        int begin = 0;
        /* 定位第 skip+1 行的起始下标 */
        for (i = 0; i < c->logLen; i++) {
            if (c->logBuf[i] == L'\n') {
                seen++;
                if (seen == skip) { begin = i + 1; break; }
            }
        }
        if (seen < skip) return;

        y = r.top + S(6);
        p = c->logBuf + begin;
        while (p < c->logBuf + c->logLen && y + lineH <= r.bottom) {
            const wchar_t *nl = wcschr(p, L'\n');
            int len = nl ? (int)(nl - p) : (int)(c->logBuf + c->logLen - p);
            if (len > 0) {
                COLORREF col = CLR_LOG_TEXT;
                /* 只在当前行的 len 个字符内找标记：用 wcsstr 会一直扫到整个
                   日志缓冲的结尾，甚至扫过 logLen（缓冲尾部虽有一个 NUL，
                   但后续日志随时可能被追加覆盖，属于读到了不该读的内容）。 */
                if (p[0] == L'[') {
                    if (wline_has(p, len, L"[错误]") || wline_has(p, len, L"!!!!")) col = CLR_LOG_ERR;
                    else if (wline_has(p, len, L"[警告]")) col = CLR_LOG_WARN;
                    else if (wline_has(p, len, L"[信息]") || wline_has(p, len, L"[成功]")) col = CLR_LOG_INFO;
                }
                if (len >= 3 && wcsncmp(p, L">>>", 3) == 0) col = CLR_LOG_INFO;
                /* 用 ui_text_sel 显式给长度：日志块不是 NUL 结尾，绝不能当 C 字符串用 */
                ui_text_sel(dc, r.left + S(10), y, p, len, col, g_fontCode);
            }
            if (!nl) break;
            p = nl + 1;
            y += lineH;
        }
    }
}

static void paint_control(HWND h, UiControl *c) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    HDC mem;
    HBITMAP bmp, oldBmp;
    GetClientRect(h, &rc);

    /* 双缓冲，避免自绘闪烁 */
    if (rc.right <= 0 || rc.bottom <= 0) { EndPaint(h, &ps); return; }
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        EndPaint(h, &ps);
        return;
    }
    oldBmp = (HBITMAP)SelectObject(mem, bmp);

    if (c->cellH == 0) {
        HGDIOBJ old = SelectObject(mem, g_fontUi);
        TEXTMETRICW tm;
        GetTextMetricsW(mem, &tm);
        c->cellH = tm.tmHeight + S(4);
        SelectObject(mem, old);
    }
    {
        HBRUSH bg = CreateSolidBrush(c->kind == UIC_LOG ? CLR_LOG_BG : c->bg);
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
    }

    switch (c->kind) {
        case UIC_CHECKBOX: draw_checkbox(mem, c, rc); break;
        case UIC_BUTTON:   draw_button(mem, c, rc); break;
        case UIC_EDIT:     draw_edit(mem, c, rc); break;
        case UIC_COMBO:    draw_combo(mem, c, rc); break;
        case UIC_RADIO:    draw_radio(mem, c, rc); break;
        case UIC_LOG:      draw_log(mem, c, rc); break;
    }

    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

/* ================================================================== */
/* 下拉弹出列表                                                        */
/* ================================================================== */
typedef struct {
    HWND owner;   /* 组合框控件本身 */
    HWND popup;   /* 弹出窗口 */
    UiControl *ctl;
    int sel, hover, itemH;
} PopupState;

static PopupState *g_popup = NULL;

static void popup_paint(HWND h, PopupState *ps) {
    PAINTSTRUCT p;
    HDC dc = BeginPaint(h, &p);
    RECT rc;
    int i, y;
    GetClientRect(h, &rc);
    {
        HBRUSH bg = CreateSolidBrush(CLR_PANEL);
        FillRect(dc, &rc, bg);
        DeleteObject(bg);
    }
    {
        HBRUSH br = CreateSolidBrush(CLR_BORDER);
        FrameRect(dc, &rc, br);
        DeleteObject(br);
    }
    y = 1;
    for (i = 0; i < ps->ctl->itemCount; i++) {
        RECT row = {1, y, rc.right - 1, y + ps->itemH};
        if (i == ps->hover) {
            HBRUSH br = CreateSolidBrush(CLR_HOVER);
            FillRect(dc, &row, br);
            DeleteObject(br);
        }
        ui_text(dc, S(10), y + (ps->itemH - S(17)) / 2, ps->ctl->items[i],
                i == ps->sel ? CLR_TEXT_ACTIVE : CLR_TEXT_DARK, g_fontUi);
        y += ps->itemH;
    }
    EndPaint(h, &p);
}

static void combo_commit(PopupState *ps, int idx);

static void combo_close(void) {
    PopupState *ps = g_popup;
    if (!ps) return;
    g_popup = NULL;
    if (ps->popup) {
        DestroyWindow(ps->popup); /* WM_DESTROY 只断开 GWLP_USERDATA */
        ps->popup = NULL;
    }
    if (ps->ctl) {
        ps->ctl->pressed = 0;
        if (ps->owner && IsWindow(ps->owner)) InvalidateRect(ps->owner, NULL, TRUE);
    }
    free(ps);
}

static LRESULT CALLBACK PopupProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    PopupState *ps = (PopupState *)GetWindowLongPtrW(h, GWLP_USERDATA);
    switch (msg) {
        case WM_MOUSEMOVE: {
            int y = GET_Y_LPARAM(lp);
            int idx = (y - 1) / (ps ? ps->itemH : 20);
            if (ps && idx >= 0 && idx < ps->ctl->itemCount && idx != ps->hover) {
                ps->hover = idx;
                InvalidateRect(h, NULL, FALSE);
            }
            {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
                TrackMouseEvent(&tme);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (ps) { ps->hover = -1; InvalidateRect(h, NULL, FALSE); }
            return 0;
        case WM_LBUTTONDOWN:
            if (ps) {
                int idx = (GET_Y_LPARAM(lp) - 1) / ps->itemH;
                if (idx >= 0 && idx < ps->ctl->itemCount) {
                    combo_commit(ps, idx);
                }
                combo_close();
            }
            return 0;
        case WM_KILLFOCUS:
            return 0;
        case WM_MOUSEWHEEL:
        case WM_KEYDOWN:
            if (ps) {
                if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                    combo_close();
                    return 0;
                }
                if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                    combo_commit(ps, ps->hover);
                    combo_close();
                    return 0;
                }
                if (wp == VK_UP) {
                    ps->hover = ps->hover > 0 ? ps->hover - 1 : 0;
                    InvalidateRect(h, NULL, FALSE);
                } else if (wp == VK_DOWN) {
                    ps->hover = ps->hover + 1 < ps->ctl->itemCount ? ps->hover + 1 : ps->hover;
                    InvalidateRect(h, NULL, FALSE);
                }
                return 0;
            }
            break;
        case WM_PAINT:
            if (ps) popup_paint(h, ps);
            return 0;
        case WM_DESTROY:
            if (ps) {
                if (ps->owner && IsWindow(ps->owner)) InvalidateRect(ps->owner, NULL, TRUE);
                if (g_popup == ps) g_popup = NULL;
            }
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void open_combo_popup(HWND owner, UiControl *c) {
    RECT rc;
    HWND pop;
    PopupState *ps;
    int itemH = S(26);
    int h;
    int x, y;

    if (g_popup) combo_close();
    if (!c->itemCount) return;

    GetWindowRect(owner, &rc);
    h = c->itemCount * itemH + 2;

    /* 用「主窗口的子窗口」而不是置顶 popup：
       Win7 上 popup + SetCapture 的组合很容易被别的窗口抢走捕获，
       表现就是列表一闪而过或干脆不出现。子窗口天然跟随主窗口，
       不需要焦点、不需要捕获、也不会被任务栏切换影响。 */
    {
        HWND parent = GetParent(owner);
        POINT pt = {rc.left, rc.bottom};
        ScreenToClient(parent, &pt);
        x = pt.x;
        y = pt.y + 2;

        /* 下方空间不足时向上展开 */
        {
            RECT prc;
            GetClientRect(parent, &prc);
            if (y + h > prc.bottom) {
                POINT up = {rc.left, rc.top};
                ScreenToClient(parent, &up);
                y = up.y - h - 2;
                if (y < 0) y = 0;
            }
            if (x + (rc.right - rc.left) > prc.right) x = prc.right - (rc.right - rc.left);
            if (x < 0) x = 0;
        }

        pop = CreateWindowExW(WS_EX_TOOLWINDOW, UIC_POPUP_CLASS, L"",
                              WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                              x, y, rc.right - rc.left, h, parent, NULL,
                              GetModuleHandleW(NULL), NULL);
    }
    if (!pop) return;

    ps = (PopupState *)calloc(1, sizeof(PopupState));
    ps->owner = owner;
    ps->popup = pop;
    ps->ctl = c;
    ps->sel = c->sel;
    ps->hover = c->sel;
    ps->itemH = itemH;
    SetWindowLongPtrW(pop, GWLP_USERDATA, (LONG_PTR)ps);

    c->pressed = 1;
    g_popup = ps;
    SetWindowPos(pop, HWND_TOP, x, y, rc.right - rc.left, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(pop, NULL, TRUE);
    UpdateWindow(pop);
}

/* 兜底：子窗口方案失败时用系统菜单弹出，保证一定能选 */
static int combo_popup_menu(HWND owner, UiControl *c) {
    HMENU menu;
    POINT pt;
    RECT rc;
    int i, cmd;

    if (!c->itemCount) return 0;
    menu = CreatePopupMenu();
    if (!menu) return 0;
    for (i = 0; i < c->itemCount; i++) {
        AppendMenuW(menu, MF_STRING | (i == c->sel ? MF_CHECKED : 0), (UINT_PTR)(i + 1), c->items[i]);
    }
    GetWindowRect(owner, &rc);
    pt.x = rc.left;
    pt.y = rc.bottom;
    SetForegroundWindow(GetParent(owner));
    cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON,
                              pt.x, pt.y, 0, GetParent(owner), NULL);
    DestroyMenu(menu);
    if (cmd > 0) {
        c->sel = cmd - 1;
        c->pressed = 0;
        InvalidateRect(owner, NULL, TRUE);
        SendMessageW(GetParent(owner), WM_COMMAND,
                     MAKEWPARAM(c->id, CBN_SELCHANGE), (LPARAM)owner);
        return 1;
    }
    c->pressed = 0;
    InvalidateRect(owner, NULL, TRUE);
    return 0;
}

/* 选中某一项：更新值、通知父窗口、立刻重绘组合框 */
static void combo_commit(PopupState *ps, int idx) {
    UiControl *c;
    if (!ps || !ps->ctl) return;
    c = ps->ctl;
    if (idx < 0 || idx >= c->itemCount) return;
    c->sel = idx;
    c->pressed = 0;
    if (ps->owner && IsWindow(ps->owner)) {
        InvalidateRect(ps->owner, NULL, TRUE);
        UpdateWindow(ps->owner);
        if (IsWindow(GetParent(ps->owner)))
            SendMessageW(GetParent(ps->owner), WM_COMMAND,
                         MAKEWPARAM(c->id, CBN_SELCHANGE), (LPARAM)ps->owner);
    }
}

/* ================================================================== */
/* 窗口过程                                                            */
/* ================================================================== */
static LRESULT CALLBACK UiProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    UiControl *c = (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);

    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
            c = (UiControl *)cs->lpCreateParams;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)c);
            return TRUE;
        }
        case WM_PAINT:
            if (c) paint_control(h, c);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_NCDESTROY:
            /* 窗口销毁：释放控件持有的一切，避免泄漏与悬空指针 */
            if (c) {
                int i;
                if (g_popup && g_popup->owner == h) combo_close();
                for (i = 0; i < c->itemCount; i++) free(c->items[i]);
                free(c->items);
                free(c->logBuf);
                free(c->logTones);
                free(c);
                SetWindowLongPtrW(h, GWLP_USERDATA, 0);
            }
            return DefWindowProcW(h, msg, wp, lp);
        case WM_MOUSEMOVE: {
            if (c && !c->hover) {
                c->hover = 1;
                InvalidateRect(h, NULL, FALSE);
                {
                    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
                    TrackMouseEvent(&tme);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            if (c) { c->hover = 0; c->pressed = 0; InvalidateRect(h, NULL, FALSE); }
            return 0;
        case WM_LBUTTONDOWN:
            if (c) {
                SetFocus(h);
                /* 点的是别的控件 -> 关掉展开中的列表 */
                if (g_popup && g_popup->owner != h) combo_close();
                if (c->disabled) {
                    /* 禁用时忽略点击 */
                } else if (c->kind == UIC_BUTTON || c->kind == UIC_CHECKBOX ||
                           c->kind == UIC_RADIO) {
                    c->pressed = 1;
                    InvalidateRect(h, NULL, FALSE);
                } else if (c->kind == UIC_COMBO) {
                    if (g_popup && g_popup->owner == h) {
                        combo_close();
                    } else {
                        c->pressed = 1;
                        InvalidateRect(h, NULL, FALSE);
                        UpdateWindow(h);
                        open_combo_popup(h, c);
                        if (!g_popup) combo_popup_menu(h, c); /* 兜底路径 */
                    }
                } else if (c->kind == UIC_EDIT && !c->child) {
                    SetFocus(h);
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (c) {
                int was = c->pressed;
                RECT rc;
                POINT pt;
                GetClientRect(h, &rc);
                pt.x = GET_X_LPARAM(lp);
                pt.y = GET_Y_LPARAM(lp);
                c->pressed = 0;
                InvalidateRect(h, NULL, FALSE);
                if (was && PtInRect(&rc, pt)) {
                    if (c->kind == UIC_CHECKBOX) {
                        c->checked = !c->checked;
                        InvalidateRect(h, NULL, FALSE);
                    } else if (c->kind == UIC_RADIO) {
                        c->checked = 1;
                        InvalidateRect(h, NULL, FALSE);
                    }
                    SendMessageW(GetParent(h), WM_COMMAND,
                                 MAKEWPARAM(c->id, BN_CLICKED), (LPARAM)h);
                }
            }
            return 0;
        case WM_CHAR:
            if (c && c->kind == UIC_EDIT && !c->child) {
                int n = (int)wcslen(c->text);
                if (wp == VK_BACK) {
                    if (n > 0) c->text[n - 1] = 0;
                } else if (wp == VK_RETURN) {
                    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(c->id, 0), (LPARAM)h);
                } else if (wp >= 32 && n < 500) {
                    c->text[n] = (wchar_t)wp;
                    c->text[n + 1] = 0;
                }
                InvalidateRect(h, NULL, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if (c && c->kind == UIC_COMBO) {
                if (wp == VK_RETURN || wp == VK_SPACE || wp == VK_F4) {
                    open_combo_popup(h, c);
                    return 0;
                }
                if (wp == VK_UP && c->sel > 0) {
                    c->sel--;
                    InvalidateRect(h, NULL, FALSE);
                    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(c->id, CBN_SELCHANGE), (LPARAM)h);
                    return 0;
                }
                if (wp == VK_DOWN && c->sel + 1 < c->itemCount) {
                    c->sel++;
                    InvalidateRect(h, NULL, FALSE);
                    SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(c->id, CBN_SELCHANGE), (LPARAM)h);
                    return 0;
                }
            }
            if (c && c->kind == UIC_EDIT && !c->child) {
                if (wp == VK_BACK) {
                    int n = (int)wcslen(c->text);
                    if (n > 0) c->text[n - 1] = 0;
                    InvalidateRect(h, NULL, FALSE);
                    return 0;
                }
            }
            return 0;
        case WM_LBUTTONDBLCLK:
            return 0;
        case WM_SETFOCUS:
            if (c) {
                c->focused = 1;
                InvalidateRect(h, NULL, FALSE);
                if (c->child) SetFocus(c->child);
            }
            return 0;
        case WM_KILLFOCUS:
            if (c) {
                c->focused = 0;
                InvalidateRect(h, NULL, FALSE);
            }
            return 0;
        case WM_COMMAND:
            /* 内部多行编辑框把 EN_CHANGE 转给宿主控件，再转发给窗口 */
            if (c && c->child && (HWND)lp == c->child) {
                SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(c->id, HIWORD(wp)), (LPARAM)h);
                return 0;
            }
            break;

        /* ------- 对外消息 ------- */
        case UICM_SETTEXT:
            if (c) {
                const wchar_t *src = (const wchar_t *)lp;
                if (c->child) {
                    /* 多行编辑框：内容必须整体交给真实 EDIT。
                       绝不能先截断到 c->text（512 字符），否则大段混淆结果会被
                       砍成几百字节 —— 这正是「输出只有 499 字节」的原因。
                       同时做软换行，避免 36 万字符单行导致 EDIT 布局卡死。 */
                    wchar_t *wrapped;
                    if (!src) src = L"";
                    c->text[0] = 0;              /* 单行镜像不再保存长文本 */
                    wrapped = soft_wrap(src);
                    /* 关掉重绘再灌入：否则 EDIT 会对 36 万字符逐次重排并刷新，
                       界面在这几秒内完全不响应（用户看到的就是「无响应」）。 */
                    SendMessageW(c->child, WM_SETREDRAW, FALSE, 0);
                    SetWindowTextW(c->child, wrapped ? wrapped : src);
                    SendMessageW(c->child, EM_SETSEL, 0, 0);   /* 光标回开头 */
                    SendMessageW(c->child, WM_SETREDRAW, TRUE, 0);
                    InvalidateRect(c->child, NULL, TRUE);
                    free(wrapped);
                    InvalidateRect(h, NULL, FALSE);
                    return 1;
                }
                lstrcpynW(c->text, src ? src : L"", 500);
                InvalidateRect(h, NULL, FALSE);
            }
            return 1;
        case UICM_GETTEXT:
            if (!c) return 0;
            if (c->child) {
                /* 从 EDIT 取当前内容（用户可能已编辑过），再把显示用的软换行剥掉 */
                return (LRESULT)soft_unwrap(edit_child_text(c->child));
            }
            return (LRESULT)_wcsdup(c->text);
        case UICM_SETCHECK:
            if (c) { c->checked = (int)wp ? 1 : 0; InvalidateRect(h, NULL, FALSE); }
            return 1;
        case UICM_GETCHECK:
            return c ? c->checked : 0;
        case UICM_APPENDLOG:
            if (c) {
                int n = (int)wcslen((const wchar_t *)lp);
                log_append(c, (const wchar_t *)lp, (int)wp);
                (void)n;
                InvalidateRect(h, NULL, FALSE);
            }
            return 1;
        case UICM_SETCURSEL:
            if (c) { c->sel = (int)wp; InvalidateRect(h, NULL, FALSE); }
            return 1;
        case UICM_GETCURSEL:
            return c ? c->sel : 0;
        case UICM_SETITEMS: {
            if (c) {
                int i;
                for (i = 0; i < c->itemCount; i++) free(c->items[i]);
                free(c->items);
                c->items = (wchar_t **)lp;
                c->itemCount = (int)wp;
                if (c->sel >= c->itemCount) c->sel = 0;
                InvalidateRect(h, NULL, FALSE);
            }
            return 1;
        }
        case WM_ENABLE:
            if (c) InvalidateRect(h, NULL, FALSE);
            return 0;
        case WM_SETCURSOR:
            if (c && (c->kind == UIC_BUTTON || c->kind == UIC_CHECKBOX || c->kind == UIC_COMBO)) {
                SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_HAND));
                return TRUE;
            }
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}


static void ensure_class(void) {
    static int done = 0;
    WNDCLASSEXW wc;
    if (done) return;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = UiProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = UIC_CLASS;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = PopupProc;
    wc.lpszClassName = UIC_POPUP_CLASS;
    RegisterClassExW(&wc);
    done = 1;
}

static HWND create(int kind, HWND parent, int id, const wchar_t *text) {
    UiControl *c;
    HWND h;
    ensure_class();
    c = (UiControl *)calloc(1, sizeof(UiControl));
    if (!c) return NULL;                  /* 内存耗尽：返回 NULL，调用方需检查 */
    c->kind = kind;
    c->id = id;
    c->dpi = g_dpi;
    c->sel = 0;
    c->bg = CLR_BG;
    if (text) lstrcpynW(c->text, text, 500);

    h = CreateWindowExW(0, UIC_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                        0, 0, 100, 24, parent, (HMENU)(INT_PTR)id,
                        GetModuleHandleW(NULL), c);
    if (!h) {
        /* 窗口创建失败：WM_NCDESTROY 不会触发，c 一定还没被接管，直接释放。
           成功情况下 c 的所有权已交给窗口过程，由 WM_NCDESTROY 释放。 */
        free(c);
        return NULL;
    }
    return h;
}

HWND ui_button(HWND parent, int id, const wchar_t *text, int style) {
    HWND h = create(UIC_BUTTON, parent, id, text);
    UiControl *c = (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    c->style = style;
    return h;
}

HWND ui_checkbox(HWND parent, int id, const wchar_t *text) {
    return create(UIC_CHECKBOX, parent, id, text);
}

HWND ui_edit(HWND parent, int id, int multiline, const wchar_t *cue) {
    HWND h = create(UIC_EDIT, parent, id, L"");
    UiControl *c;
    if (!h) return NULL;
    c = (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!c) return h;
    c->multiline = multiline;
    if (cue) lstrcpynW(c->cue, cue, 120);
    if (multiline) {
        c->child = CreateWindowExW(0, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                                       ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
                                       ES_WANTRETURN | ES_NOHIDESEL,
                                   0, 0, 10, 10, h, (HMENU)(INT_PTR)(id + 9000),
                                   GetModuleHandleW(NULL), NULL);
        SendMessageW(c->child, WM_SETFONT, (WPARAM)g_fontCode, TRUE);
        SendMessageW(c->child, EM_SETLIMITTEXT, 0x7FFFFFF0, 0);
        SendMessageW(c->child, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(4), S(4)));
    }
    return h;
}

HWND ui_combo(HWND parent, int id, const wchar_t *const *items, int count) {
    HWND h;
    UiControl *c;
    int i;
    if (count <= 0) return NULL;
    h = create(UIC_COMBO, parent, id, L"");
    if (!h) return NULL;
    c = (UiControl *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!c) return h;
    c->items = (wchar_t **)calloc((size_t)count, sizeof(wchar_t *));
    if (!c->items) return h;             /* 没有选项也不至于崩，只是列表为空 */
    for (i = 0; i < count; i++) c->items[i] = _wcsdup(items[i] ? items[i] : L"");
    c->itemCount = count;
    c->sel = 0;
    return h;
}

HWND ui_radio(HWND parent, int id, const wchar_t *text) {
    HWND h = create(UIC_RADIO, parent, id, text);
    return h;
}

void ui_set_disabled(HWND h, int on) {
    UiControl *c = ctl_of(h);
    if (!c) return;
    c->disabled = on ? 1 : 0;
    if (c->disabled) c->pressed = 0;
    if (c->child) EnableWindow(c->child, on ? FALSE : TRUE);
    InvalidateRect(h, NULL, FALSE);
}



HWND ui_log(HWND parent, int id) {
    HWND h = create(UIC_LOG, parent, id, L"");
    return h;
}

/* ================================================================== */
/* 便捷封装                                                            */
/* ================================================================== */
void uic_set_text(HWND h, const wchar_t *text) {
    SendMessageW(h, UICM_SETTEXT, 0, (LPARAM)text);
}

/* 超长单行会让 EDIT 的布局计算变得极慢甚至无响应。
   这里给「显示用」的文本插入软换行（只影响显示，不改语义），
   并把长度压到可控范围；真正的结果始终由引擎写盘/复制保持原样。 */
#define EDIT_SOFT_WRAP 4000
static wchar_t *soft_wrap(const wchar_t *src) {
    size_t n, i, o = 0, col = 0;
    wchar_t *out;
    size_t extra;
    if (!src) return NULL;
    n = wcslen(src);
    extra = n / EDIT_SOFT_WRAP + 2;
    out = (wchar_t *)malloc((n + extra + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        out[o++] = src[i];
        if (src[i] == L'\r') continue;          /* CRLF 里的 CR 不占列宽 */
        if (src[i] == L'\n') { col = 0; continue; }
        if (++col >= EDIT_SOFT_WRAP) { out[o++] = L'\n'; col = 0; }
    }
    out[o] = 0;
    return out;
}

/* soft_wrap 的逆操作：丢掉 wrap 时插入的那些换行。
   判据：行尾恰好是第 EDIT_SOFT_WRAP 个字符，且不是用户本来就有换行的地方。
   做法是重跑一遍 wrap 时用的列计数，凡是「正好满 4000 列时出现的换行」就删除；
   其余换行（用户自己敲的、源码原有的）全部保留。 */
static wchar_t *soft_unwrap(const wchar_t *src) {
    size_t n, i, o = 0, col = 0;
    wchar_t *out;
    if (!src) return NULL;
    n = wcslen(src);
    out = (wchar_t *)malloc((n + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        if (src[i] == L'\n') {
            if (col == EDIT_SOFT_WRAP) { col = 0; continue; }  /* 这就是 wrap 插的，丢掉 */
            out[o++] = L'\n';
            col = 0;
            continue;
        }
        /* 注意：\r 必须原样保留。EDIT 把 CRLF 当成一个换行显示，
           但它记录的仍是 \r\n；这里若丢弃 \r，用户复制出来的 CRLF 文件
           会整体变成 LF，属于内容被悄悄改动。 */
        out[o++] = src[i];
        if (src[i] != L'\r') col++;      /* CR 不占列宽，与 soft_wrap 保持一致 */
    }
    out[o] = 0;
    return out;
}

/* 从多行 EDIT 完整读取文本。
   GetWindowText 对「其他进程的窗口」有 32KB 限制，这里统一用 WM_GETTEXT
   显式给出缓冲区长度，避免大文件被悄悄截断。 */
static wchar_t *edit_child_text(HWND child) {
    LRESULT n;
    wchar_t *buf;
    if (!child || !IsWindow(child)) return NULL;
    n = SendMessageW(child, WM_GETTEXTLENGTH, 0, 0);
    if (n < 0) n = 0;
    buf = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    if (!buf) return NULL;
    if (n > 0) SendMessageW(child, WM_GETTEXT, (WPARAM)(n + 1), (LPARAM)buf);
    buf[n] = 0;
    return buf;
}

wchar_t *uic_get_text(HWND h, int *len) {
    wchar_t *s;
    UiControl *c = ctl_of(h);
    if (c && c->child) {
        s = soft_unwrap(edit_child_text(c->child));
    } else {
        s = _wcsdup(c ? c->text : L"");
    }
    if (!s) { if (len) *len = 0; return _wcsdup(L""); }
    if (len) *len = (int)wcslen(s);
    return s;
}

void uic_append_log(HWND h, const wchar_t *line, int tone) {
    SendMessageW(h, UICM_APPENDLOG, (WPARAM)tone, (LPARAM)line);
}

int uic_checked(HWND h) { return (int)SendMessageW(h, UICM_GETCHECK, 0, 0); }
void uic_check(HWND h, int on) { SendMessageW(h, UICM_SETCHECK, (WPARAM)(on ? 1 : 0), 0); }
int uic_sel(HWND h) { return (int)SendMessageW(h, UICM_GETCURSEL, 0, 0); }
void uic_sel_set(HWND h, int i) { SendMessageW(h, UICM_SETCURSEL, (WPARAM)i, 0); }
void uic_enable(HWND h, int on) { EnableWindow(h, on ? TRUE : FALSE); }

int ui_popup_visible(void) { return g_popup != NULL; }

void ui_popup_close(void) { combo_close(); }

int ui_popup_hit(POINT screenPt) {
    RECT rc;
    if (!g_popup || !g_popup->popup) return 0;
    GetWindowRect(g_popup->popup, &rc);
    return PtInRect(&rc, screenPt) ? 1 : 0;
}

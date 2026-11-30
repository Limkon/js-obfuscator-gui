/* ------------------------------------------------------------------
 * ui_draw.h / ui_draw.c 合并体 —— 自绘控件（模仿原版 index.html 的配色）
 *
 * 原 Electron 版配色：
 *   主色  #8ccf98 / 深主色 #6eb57a
 *   背景  #f9f9f9 面板 #ffffff 边框 #e1e4e8
 *   文字  #555555 高亮 #4a8a56
 *   日志 背景 #1e1e1e 文字 #00ff00
 *
 * 全部使用 GDI 手绘：圆角卡片、扁平按钮、自绘复选框、
 * 自绘下拉框、自绘 Tab、行内编辑框，避免系统老样式导致的“丑”。
 * ------------------------------------------------------------------ */
#ifndef UI_DRAW_H
#define UI_DRAW_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* 主题色（与 index.html 的 CSS 变量一致） */
#define CLR_PRIMARY      RGB(0x8c, 0xcf, 0x98)
#define CLR_PRIMARY_DARK RGB(0x6e, 0xb5, 0x7a)
#define CLR_TEXT_ACTIVE  RGB(0x4a, 0x8a, 0x56)
#define CLR_BG           RGB(0xf9, 0xf9, 0xf9)
#define CLR_PANEL        RGB(0xff, 0xff, 0xff)
#define CLR_BORDER       RGB(0xe1, 0xe4, 0xe8)
#define CLR_TEXT         RGB(0x55, 0x55, 0x55)
#define CLR_TEXT_DIM     RGB(0x99, 0x99, 0x99)
#define CLR_TEXT_DARK    RGB(0x33, 0x33, 0x33)
#define CLR_HOVER        RGB(0xf0, 0xf7, 0xf1)
#define CLR_LOG_BG       RGB(0x1e, 0x1e, 0x1e)
#define CLR_LOG_TEXT     RGB(0x3c, 0xd6, 0x6a)
#define CLR_LOG_TIME     RGB(0x88, 0x88, 0x88)
#define CLR_LOG_INFO     RGB(0x44, 0xaa, 0xff)
#define CLR_LOG_WARN     RGB(0xff, 0xaa, 0x00)
#define CLR_LOG_ERR      RGB(0xff, 0x55, 0x55)
#define CLR_DANGER       RGB(0xd9, 0x53, 0x4f)
#define DISABLED_BG      RGB(0xf7, 0xf8, 0xf9)
#define CLR_PLACEHOLDER  RGB(0xaa, 0xaa, 0xaa)

/* 圆角矩形 */
void ui_round_rect(HDC dc, RECT rc, int radius);
void ui_fill_round(HDC dc, RECT rc, int radius, COLORREF fill, COLORREF border);
/* 文字：不透明背景绘制，避免闪烁 */
void ui_text(HDC dc, int x, int y, const wchar_t *text, COLORREF color, HFONT font);
void ui_text_sel(HDC dc, int x, int y, const wchar_t *text, int len, COLORREF color, HFONT font);
int ui_text_width(HDC dc, const wchar_t *text, HFONT font);

#endif

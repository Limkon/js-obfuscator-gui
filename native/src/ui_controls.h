/* ------------------------------------------------------------------
 * ui_controls.h —— 自绘控件（全部 GDI 手绘，风格对齐原版 index.html）
 * ------------------------------------------------------------------ */
#ifndef UI_CONTROLS_H
#define UI_CONTROLS_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define UIC_BUTTON   1
#define UIC_CHECKBOX 2
#define UIC_EDIT     3
#define UIC_COMBO    4
#define UIC_LOG      5
#define UIC_RADIO    6

#define UICM_SETCHECK (WM_APP + 100)
#define UICM_GETCHECK (WM_APP + 101)
#define UICM_SETTEXT  (WM_APP + 102)
#define UICM_GETTEXT  (WM_APP + 103)
#define UICM_ADDTEXT  (WM_APP + 104)
#define UICM_APPENDLOG (WM_APP + 105)
#define UICM_SETCURSEL (WM_APP + 106)
#define UICM_GETCURSEL (WM_APP + 107)
#define UICM_SETITEMS (WM_APP + 108)
#define UICM_SETTONE  (WM_APP + 109)

/* 单选按钮的状态查询/设置沿用 uic_checked / uic_check */

/* 按钮样式 */
#define UICBTN_PRIMARY  0x01 /* 绿色主按钮 */
#define UICBTN_GHOST    0x02 /* 白底描边小按钮 */

typedef struct UiControl UiControl;

/* 控件构造：返回 HWND（内部是自绘子窗口） */
HWND ui_button(HWND parent, int id, const wchar_t *text, int style);
HWND ui_checkbox(HWND parent, int id, const wchar_t *text);
HWND ui_edit(HWND parent, int id, int multiline, const wchar_t *cue);
HWND ui_combo(HWND parent, int id, const wchar_t *const *items, int count);
HWND ui_log(HWND parent, int id);
HWND ui_radio(HWND parent, int id, const wchar_t *text);
/* “?” 帮助气泡：控件文字后画一个小圆圈问号，悬停时由 tooltip 显示 hint */
void ui_set_hint(HWND h, const wchar_t *hint);
int ui_hint_rect(HWND h, RECT *out);
/* 取 “?” 的提示文字 */
int uic_hint_text(HWND h, wchar_t *out, int cap);
/* 禁用外观（保持可读但灰掉，用于「阈值」这类依赖开关的输入） */
void ui_set_disabled(HWND h, int on);

void ui_set_fonts(HFONT fontUi, HFONT fontBold, HFONT fontCode);
/* 控件底色：放在白色卡片里的控件要设成 CLR_PANEL，否则看着像打了补丁 */
void ui_set_bg(HWND h, COLORREF bg);
void ui_set_scale(int dpi);

/* 便捷封装（界面层直接调用） */
void uic_set_text(HWND h, const wchar_t *text);
wchar_t *uic_get_text(HWND h, int *len);
void uic_append_log(HWND h, const wchar_t *line, int tone);
int uic_checked(HWND h);
void uic_check(HWND h, int on);
int uic_sel(HWND h);
void uic_sel_set(HWND h, int i);
void uic_enable(HWND h, int on);

/* 下拉列表状态（供主窗口做“点外部关闭”） */
int ui_popup_visible(void);
int ui_popup_hit(POINT screenPt); /* 屏幕坐标是否落在展开的列表上 */
void ui_popup_close(void);

#endif

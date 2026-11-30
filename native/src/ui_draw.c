/* ------------------------------------------------------------------
 * ui_draw.c —— GDI 绘制辅助（圆角、文字）
 * ------------------------------------------------------------------ */
#include "ui_draw.h"
#include <windowsx.h>
#include <string.h>

void ui_round_rect(HDC dc, RECT rc, int radius) {
    HBRUSH br = CreateSolidBrush(RGB(0, 0, 0));
    HPEN pen = CreatePen(PS_NULL, 0, RGB(0, 0, 0));
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void ui_fill_round(HDC dc, RECT rc, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = border ? CreatePen(PS_SOLID, 1, border) : CreatePen(PS_NULL, 0, fill);
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void ui_text(HDC dc, int x, int y, const wchar_t *text, COLORREF color, HFONT font) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, text, (int)wcslen(text));
    SelectObject(dc, old);
}

void ui_text_sel(HDC dc, int x, int y, const wchar_t *text, int len, COLORREF color, HFONT font) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, text, len);
    SelectObject(dc, old);
}

int ui_text_width(HDC dc, const wchar_t *text, HFONT font) {
    HGDIOBJ old = SelectObject(dc, font);
    SIZE s;
    GetTextExtentPoint32W(dc, text, (int)wcslen(text), &s);
    SelectObject(dc, old);
    return s.cx;
}

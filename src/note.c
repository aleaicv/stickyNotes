#include "lsn.h"

/* ---------------- Curated Minimalist Sticky Note Palette ---------------- */
const LsnColorPreset g_lsnPresets[LSN_PRESET_COUNT] = {
    { L"Sunbeam Yellow", RGB(255, 247, 177) },
    { L"Mint Leaf",      RGB(213, 245, 227) },
    { L"Sky Mist",       RGB(214, 234, 248) },
    { L"Blush Rose",     RGB(250, 219, 216) },
    { L"Lavender Cloud", RGB(232, 218, 239) },
    { L"Warm Peach",     RGB(253, 235, 208) },
    { L"Paper White",    RGB(250, 250, 250) },
    { L"Midnight Slate", RGB( 36,  39,  46) }
};

/* ---------------- Memory & DPI Utility Helpers ---------------- */
void *Lsn_Alloc(size_t bytes) {
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes ? bytes : 1);
}

void *Lsn_Realloc(void *ptr, size_t bytes) {
    if (!ptr) return Lsn_Alloc(bytes);
    return HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ptr, bytes ? bytes : 1);
}

void Lsn_Free(void *ptr) {
    if (ptr) HeapFree(GetProcessHeap(), 0, ptr);
}

wchar_t *Lsn_WcsDup(const wchar_t *src, size_t len) {
    wchar_t *out = (wchar_t *)Lsn_Alloc((len + 1) * sizeof(wchar_t));
    if (!out) return NULL;
    if (src && len > 0) CopyMemory(out, src, len * sizeof(wchar_t));
    out[len] = L'\0';
    return out;
}

void Lsn_SetNoteText(LsnNote *note, const wchar_t *text, size_t len) {
    if (!note) return;
    wchar_t *dup = Lsn_WcsDup(text ? text : L"", len);
    if (!dup) return;
    Lsn_Free(note->text);
    note->text = dup;
    note->textLen = len;
}

int Lsn_ScaleDpi(int val, UINT dpi) {
    if (dpi == 0) dpi = 96;
    return MulDiv(val, (int)dpi, 96);
}

typedef UINT (WINAPI *PFN_GetDpiForWindow)(HWND);
static PFN_GetDpiForWindow s_pGetDpiForWindow = NULL;
static BOOL s_dpiChecked = FALSE;

UINT Lsn_GetWindowDpi(HWND hwnd) {
    if (!s_dpiChecked) {
        s_dpiChecked = TRUE;
        HMODULE hUser = GetModuleHandleW(L"user32.dll");
        if (hUser) {
            s_pGetDpiForWindow = (PFN_GetDpiForWindow)(void *)GetProcAddress(hUser, "GetDpiForWindow");
        }
    }
    if (s_pGetDpiForWindow && hwnd) {
        UINT d = s_pGetDpiForWindow(hwnd);
        if (d >= 48) return d;
    }
    HDC hdc = GetDC(hwnd);
    UINT d = hdc ? (UINT)GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return d ? d : 96;
}

/* ---------------- Dynamic Theme & Color Contrast Math ---------------- */
COLORREF Lsn_BlendColor(COLORREF c1, COLORREF c2, int alpha255) {
    if (alpha255 < 0) alpha255 = 0;
    if (alpha255 > 255) alpha255 = 255;
    int inv = 255 - alpha255;
    int r = (GetRValue(c1) * alpha255 + GetRValue(c2) * inv) / 255;
    int g = (GetGValue(c1) * alpha255 + GetGValue(c2) * inv) / 255;
    int b = (GetBValue(c1) * alpha255 + GetBValue(c2) * inv) / 255;
    return RGB(r, g, b);
}

static COLORREF AdjustLuminance(COLORREF c, int delta) {
    int r = (int)GetRValue(c) + delta;
    int g = (int)GetGValue(c) + delta;
    int b = (int)GetBValue(c) + delta;
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return RGB(r, g, b);
}

void Lsn_ComputeTheme(COLORREF bg, LsnTheme *out) {
    int r = GetRValue(bg), g = GetGValue(bg), b = GetBValue(bg);
    int luma = 299 * r + 587 * g + 114 * b; /* 0..255000 */
    out->isDark = (luma < 128000);
    out->bg = bg;

    if (out->isDark) {
        out->headerBg    = AdjustLuminance(bg, -9);
        out->border      = AdjustLuminance(bg, 26);
        out->text        = RGB(236, 239, 244);
        out->textMuted   = Lsn_BlendColor(out->text, bg, 145);
        out->iconIdle    = Lsn_BlendColor(out->text, out->headerBg, 85);
        out->iconHoverBg = AdjustLuminance(out->headerBg, 24);
        out->codeBg      = AdjustLuminance(bg, 16);
        out->accent      = RGB(122, 188, 255);
        out->rule        = AdjustLuminance(bg, 32);
        out->quoteBar    = AdjustLuminance(bg, 56);
    } else {
        out->headerBg    = Lsn_BlendColor(RGB(0, 0, 0), bg, 16);
        out->border      = Lsn_BlendColor(RGB(0, 0, 0), bg, 46);
        out->text        = RGB(30, 32, 36);
        out->textMuted   = Lsn_BlendColor(out->text, bg, 130);
        out->iconIdle    = Lsn_BlendColor(out->text, out->headerBg, 78);
        out->iconHoverBg = Lsn_BlendColor(RGB(0, 0, 0), out->headerBg, 28);
        out->codeBg      = Lsn_BlendColor(RGB(0, 0, 0), bg, 18);
        out->accent      = RGB(11, 99, 206);
        out->rule        = Lsn_BlendColor(RGB(0, 0, 0), bg, 36);
        out->quoteBar    = Lsn_BlendColor(RGB(0, 0, 0), bg, 64);
    }
    out->dangerBg = RGB(224, 79, 95);
    out->dangerFg = RGB(255, 255, 255);
}

/* ---------------- Monitor Bounds Safety ---------------- */
void Note_ClampRectToMonitors(RECT *rc) {
    if (!rc) return;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w < LSN_MIN_W) w = LSN_MIN_W;
    if (h < LSN_MIN_H) h = LSN_MIN_H;

    HMONITOR hMon = MonitorFromRect(rc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    if (hMon && GetMonitorInfoW(hMon, &mi)) {
        RECT wa = mi.rcWork;
        int waW = wa.right - wa.left;
        int waH = wa.bottom - wa.top;
        if (w > waW) w = waW;
        if (h > waH) h = waH;
        /* Only clamp if note would be mostly off-screen */
        if (rc->left + 40 > wa.right) rc->left = wa.right - w - 16;
        if (rc->left + w - 40 < wa.left) rc->left = wa.left + 16;
        if (rc->top < wa.top) rc->top = wa.top + 16;
        if (rc->top + 32 > wa.bottom) rc->top = wa.bottom - h - 16;
    }
    rc->right = rc->left + w;
    rc->bottom = rc->top + h;
}

/* ---------------- Color Swatch Popup Window ---------------- */
typedef struct ColorPopupState {
    LsnNote *owner;
    int      hoverIdx; /* 0..7 preset, 8 = custom color */
    UINT     dpi;
} ColorPopupState;

static HWND s_hwndColorPopup = NULL;

static void ColorPopup_GetItemRect(int idx, UINT dpi, RECT *out) {
    int pad = Lsn_ScaleDpi(8, dpi);
    int cell = Lsn_ScaleDpi(24, dpi);
    int gap = Lsn_ScaleDpi(4, dpi);
    out->left = pad + idx * (cell + gap);
    out->top = pad;
    out->right = out->left + cell;
    out->bottom = out->top + cell;
}

static void ColorPopup_OpenCustomDialog(LsnNote *note) {
    if (!note) return;
    /* Lazy-load comdlg32.dll only when the user requests the Custom Color picker */
    HMODULE hComDlg = LoadLibraryW(L"comdlg32.dll");
    if (!hComDlg) return;
    typedef BOOL (WINAPI *PFN_ChooseColorW)(LPCHOOSECOLORW);
    PFN_ChooseColorW pChooseColor = (PFN_ChooseColorW)(void *)GetProcAddress(hComDlg, "ChooseColorW");
    if (pChooseColor) {
        CHOOSECOLORW cc = {0};
        cc.lStructSize = sizeof(cc);
        cc.hwndOwner = note->hwnd;
        cc.rgbResult = note->bgColor;
        cc.lpCustColors = g_app.customColors;
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (pChooseColor(&cc)) {
            Note_SetColor(note, cc.rgbResult, TRUE);
        }
    }
    FreeLibrary(hComDlg);
}

static LRESULT CALLBACK ColorPopup_WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ColorPopupState *st = (ColorPopupState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            st = (ColorPopupState *)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            LsnTheme popTheme;
            Lsn_ComputeTheme(st->owner ? st->owner->bgColor : g_lsnPresets[0].bg, &popTheme);
            Desktop_ApplyDwmStyling(hwnd, &popTheme, TRUE);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!st) break;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int found = -1;
            for (int i = 0; i <= LSN_PRESET_COUNT; i++) {
                RECT r;
                ColorPopup_GetItemRect(i, st->dpi, &r);
                if (PtInRect(&r, pt)) { found = i; break; }
            }
            if (found != st->hoverIdx) {
                st->hoverIdx = found;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (st && st->hoverIdx != -1) {
                st->hoverIdx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(NULL, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONUP: {
            if (!st || !st->owner) { DestroyWindow(hwnd); return 0; }
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int chosen = -1;
            for (int i = 0; i <= LSN_PRESET_COUNT; i++) {
                RECT r;
                ColorPopup_GetItemRect(i, st->dpi, &r);
                if (PtInRect(&r, pt)) { chosen = i; break; }
            }
            LsnNote *owner = st->owner;
            DestroyWindow(hwnd);
            if (chosen >= 0 && chosen < LSN_PRESET_COUNT) {
                Note_SetColor(owner, g_lsnPresets[chosen].bg, TRUE);
            } else if (chosen == LSN_PRESET_COUNT) {
                ColorPopup_OpenCustomDialog(owner);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT cr;
                GetClientRect(hwnd, &cr);
                LsnTheme th;
                Lsn_ComputeTheme(st->owner ? st->owner->bgColor : g_lsnPresets[0].bg, &th);
                COLORREF popBg = th.isDark ? RGB(38, 42, 50) : RGB(255, 255, 255);
                COLORREF popBorder = th.isDark ? RGB(72, 78, 92) : RGB(212, 216, 222);

                HBRUSH bgBr = CreateSolidBrush(popBg);
                FillRect(hdc, &cr, bgBr);
                DeleteObject(bgBr);

                HPEN bPen = CreatePen(PS_SOLID, 1, popBorder);
                HPEN oldP = (HPEN)SelectObject(hdc, bPen);
                HBRUSH oldB = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                Rectangle(hdc, cr.left, cr.top, cr.right, cr.bottom);
                SelectObject(hdc, oldP);
                SelectObject(hdc, oldB);
                DeleteObject(bPen);

                for (int i = 0; i <= LSN_PRESET_COUNT; i++) {
                    RECT r;
                    ColorPopup_GetItemRect(i, st->dpi, &r);
                    BOOL hovered = (i == st->hoverIdx);

                    if (hovered) {
                        HBRUSH hbr = CreateSolidBrush(th.isDark ? RGB(58, 64, 76) : RGB(236, 240, 245));
                        HBRUSH ob = (HBRUSH)SelectObject(hdc, hbr);
                        HPEN op = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
                        int rr = Lsn_ScaleDpi(6, st->dpi);
                        RoundRect(hdc, r.left, r.top, r.right + 1, r.bottom + 1, rr, rr);
                        SelectObject(hdc, ob);
                        SelectObject(hdc, op);
                        DeleteObject(hbr);
                    }

                    int inset = Lsn_ScaleDpi(3, st->dpi);
                    RECT cRc = { r.left + inset, r.top + inset, r.right - inset, r.bottom - inset };

                    if (i < LSN_PRESET_COUNT) {
                        COLORREF col = g_lsnPresets[i].bg;
                        BOOL active = (st->owner && st->owner->bgColor == col);
                        COLORREF ring = active ? th.accent : Lsn_BlendColor(RGB(0, 0, 0), col, 55);
                        HPEN pn = CreatePen(PS_SOLID, active ? Lsn_ScaleDpi(2, st->dpi) : 1, ring);
                        HBRUSH br = CreateSolidBrush(col);
                        HPEN op = (HPEN)SelectObject(hdc, pn);
                        HBRUSH ob = (HBRUSH)SelectObject(hdc, br);
                        Ellipse(hdc, cRc.left, cRc.top, cRc.right, cRc.bottom);
                        SelectObject(hdc, op);
                        SelectObject(hdc, ob);
                        DeleteObject(pn);
                        DeleteObject(br);
                    } else {
                        /* Custom color "+" wheel icon */
                        HPEN pn = CreatePen(PS_SOLID, 1, th.textMuted);
                        HPEN op = (HPEN)SelectObject(hdc, pn);
                        HBRUSH ob = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
                        Ellipse(hdc, cRc.left, cRc.top, cRc.right, cRc.bottom);
                        int cx = (cRc.left + cRc.right) / 2;
                        int cy = (cRc.top + cRc.bottom) / 2;
                        int arm = Lsn_ScaleDpi(4, st->dpi);
                        MoveToEx(hdc, cx - arm, cy, NULL); LineTo(hdc, cx + arm + 1, cy);
                        MoveToEx(hdc, cx, cy - arm, NULL); LineTo(hdc, cx, cy + arm + 1);
                        SelectObject(hdc, op);
                        SelectObject(hdc, ob);
                        DeleteObject(pn);
                    }
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            if (s_hwndColorPopup == hwnd) s_hwndColorPopup = NULL;
            Lsn_Free(st);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void ShowColorPopup(LsnNote *note, RECT anchorBtnClient) {
    if (s_hwndColorPopup && IsWindow(s_hwndColorPopup)) {
        DestroyWindow(s_hwndColorPopup);
    }
    ColorPopupState *st = (ColorPopupState *)Lsn_Alloc(sizeof(ColorPopupState));
    if (!st) return;
    st->owner = note;
    st->hoverIdx = -1;
    st->dpi = note->dpi;

    int count = LSN_PRESET_COUNT + 1;
    int pad = Lsn_ScaleDpi(8, note->dpi);
    int cell = Lsn_ScaleDpi(24, note->dpi);
    int gap = Lsn_ScaleDpi(4, note->dpi);
    int popW = pad * 2 + count * cell + (count - 1) * gap;
    int popH = pad * 2 + cell;

    POINT pt = { anchorBtnClient.right, anchorBtnClient.bottom + Lsn_ScaleDpi(2, note->dpi) };
    ClientToScreen(note->hwnd, &pt);
    int x = pt.x - popW;
    int y = pt.y;

    /* Clamp popup to monitor work area */
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {0};
    mi.cbSize = sizeof(mi);
    if (hMon && GetMonitorInfoW(hMon, &mi)) {
        if (x < mi.rcWork.left + 4) x = mi.rcWork.left + 4;
        if (x + popW > mi.rcWork.right - 4) x = mi.rcWork.right - popW - 4;
        if (y + popH > mi.rcWork.bottom - 4) y = pt.y - popH - (anchorBtnClient.bottom - anchorBtnClient.top) - 6;
    }

    s_hwndColorPopup = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        LSN_COLORPOP_CLASS, L"",
        WS_POPUP | WS_VISIBLE,
        x, y, popW, popH,
        note->hwnd, NULL, g_app.hInst, st
    );
    if (!s_hwndColorPopup) Lsn_Free(st);
}

/* ---------------- Header Geometry & Layout Helpers ---------------- */
static void Note_GetHeaderRects(const LsnNote *note, RECT *hdrRc, RECT btnRc[BTN_COUNT]) {
    RECT cr;
    GetClientRect(note->hwnd, &cr);
    int hdrH = Lsn_ScaleDpi(LSN_HEADER_H, note->dpi);
    int btnW = Lsn_ScaleDpi(26, note->dpi);
    int btnH = Lsn_ScaleDpi(22, note->dpi);
    int padX = Lsn_ScaleDpi(5, note->dpi);
    int padY = (hdrH - btnH) / 2;
    int gap  = Lsn_ScaleDpi(2, note->dpi);

    if (hdrRc) {
        hdrRc->left = 0; hdrRc->top = 0; hdrRc->right = cr.right; hdrRc->bottom = hdrH;
    }

    /* Left: + (New Note) */
    btnRc[BTN_ADD].left   = padX;
    btnRc[BTN_ADD].top    = padY;
    btnRc[BTN_ADD].right  = padX + btnW;
    btnRc[BTN_ADD].bottom = padY + btnH;

    /* Right-to-left: Close, Mode, Color, Pin */
    int rx = cr.right - padX;
    btnRc[BTN_CLOSE].right  = rx;
    btnRc[BTN_CLOSE].left   = rx - btnW;
    btnRc[BTN_CLOSE].top    = padY;
    btnRc[BTN_CLOSE].bottom = padY + btnH;
    rx -= btnW + gap;

    btnRc[BTN_MODE].right  = rx;
    btnRc[BTN_MODE].left   = rx - Lsn_ScaleDpi(28, note->dpi);
    btnRc[BTN_MODE].top    = padY;
    btnRc[BTN_MODE].bottom = padY + btnH;
    rx -= Lsn_ScaleDpi(28, note->dpi) + gap;

    btnRc[BTN_COLOR].right  = rx;
    btnRc[BTN_COLOR].left   = rx - btnW;
    btnRc[BTN_COLOR].top    = padY;
    btnRc[BTN_COLOR].bottom = padY + btnH;
    rx -= btnW + gap;

    btnRc[BTN_PIN].right  = rx;
    btnRc[BTN_PIN].left   = rx - btnW;
    btnRc[BTN_PIN].top    = padY;
    btnRc[BTN_PIN].bottom = padY + btnH;
}

static void Note_GetBodyRect(const LsnNote *note, RECT *bodyRc) {
    RECT cr;
    GetClientRect(note->hwnd, &cr);
    int hdrH = Lsn_ScaleDpi(LSN_HEADER_H, note->dpi);
    bodyRc->left   = 1;
    bodyRc->top    = hdrH;
    bodyRc->right  = cr.right - 1;
    bodyRc->bottom = cr.bottom - 1;
}

static void Note_UpdateTooltipRegions(LsnNote *note) {
    if (!note || !note->hwndTip) return;
    RECT btnRc[BTN_COUNT];
    Note_GetHeaderRects(note, NULL, btnRc);

    const wchar_t *pinTip =
        (note->pinMode == PIN_DESKTOP) ? L"Pinned to Desktop (Ctrl+P to unpin)" :
        (note->pinMode == PIN_TOPMOST) ? L"Pinned Always on Top (Ctrl+P to unpin)" :
                                         L"Pin to Desktop (Ctrl+P)";

    const wchar_t *tips[BTN_COUNT] = {
        L"New Note (Ctrl+N)",
        pinTip,
        L"Change Color",
        note->formattedMode ? L"Syntax Mode (Ctrl+E)" : L"Formatted Mode (Ctrl+E)",
        L"Delete Note"
    };

    for (int i = 0; i < BTN_COUNT; i++) {
        TTTOOLINFOW ti = {0};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = note->hwnd;
        ti.uId = (UINT_PTR)(i + 1);
        ti.rect = btnRc[i];
        ti.lpszText = (LPWSTR)tips[i];
        SendMessageW(note->hwndTip, TTM_DELTOOLW, 0, (LPARAM)&ti);
        SendMessageW(note->hwndTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    }
}

static void Note_LayoutChildren(LsnNote *note) {
    if (!note || !note->hwnd) return;
    RECT body;
    Note_GetBodyRect(note, &body);
    int padX = Lsn_ScaleDpi(LSN_BODY_PAD_X, note->dpi);
    int padY = Lsn_ScaleDpi(LSN_BODY_PAD_Y, note->dpi);
    int ew = (body.right - body.left) - padX * 2;
    int eh = (body.bottom - body.top) - padY * 2;
    if (ew < 20) ew = 20;
    if (eh < 20) eh = 20;

    if (note->hwndEdit) {
        MoveWindow(note->hwndEdit, body.left + padX, body.top + padY, ew, eh, TRUE);
    }
    Note_UpdateTooltipRegions(note);
}

static void Note_RebuildGdiResources(LsnNote *note) {
    if (!note) return;
    if (note->hbrBg) DeleteObject(note->hbrBg);
    note->hbrBg = CreateSolidBrush(note->bgColor);

    if (note->hFontEdit) DeleteObject(note->hFontEdit);
    int h = -MulDiv(100, (int)note->dpi, 720);
    note->hFontEdit = CreateFontW(
        h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI"
    );
    if (note->hwndEdit && note->hFontEdit) {
        SendMessageW(note->hwndEdit, WM_SETFONT, (WPARAM)note->hFontEdit, TRUE);
    }
}

/* ---------------- Subclassed Win32 EDIT Control (Syntax Mode) ---------------- */
static WNDPROC s_origEditProc = NULL;

static void Edit_WrapSelection(HWND hwndEdit, const wchar_t *wrap) {
    DWORD s = 0, e = 0;
    SendMessageW(hwndEdit, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    int len = GetWindowTextLengthW(hwndEdit);
    wchar_t *all = (wchar_t *)Lsn_Alloc(((size_t)len + 1) * sizeof(wchar_t));
    if (!all) return;
    GetWindowTextW(hwndEdit, all, len + 1);

    size_t wlen = (size_t)lstrlenW(wrap);
    size_t selLen = (e > s && e <= (DWORD)len) ? (size_t)(e - s) : 0;
    wchar_t *rep = (wchar_t *)Lsn_Alloc((selLen + wlen * 2 + 1) * sizeof(wchar_t));
    if (rep) {
        CopyMemory(rep, wrap, wlen * sizeof(wchar_t));
        if (selLen) CopyMemory(rep + wlen, all + s, selLen * sizeof(wchar_t));
        CopyMemory(rep + wlen + selLen, wrap, wlen * sizeof(wchar_t));
        rep[selLen + wlen * 2] = L'\0';
        SendMessageW(hwndEdit, EM_REPLACESEL, TRUE, (LPARAM)rep);
        if (selLen == 0) {
            DWORD caret = s + (DWORD)wlen;
            SendMessageW(hwndEdit, EM_SETSEL, caret, caret);
        } else {
            SendMessageW(hwndEdit, EM_SETSEL, s + (DWORD)wlen, s + (DWORD)wlen + (DWORD)selLen);
        }
        Lsn_Free(rep);
    }
    Lsn_Free(all);
}

static void Edit_DeletePrevWord(HWND hwndEdit) {
    DWORD s = 0, e = 0;
    SendMessageW(hwndEdit, EM_GETSEL, (WPARAM)&s, (LPARAM)&e);
    if (s != e) {
        SendMessageW(hwndEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
        return;
    }
    if (s == 0) return;
    int len = GetWindowTextLengthW(hwndEdit);
    if (len <= 0) return;
    wchar_t *buf = (wchar_t *)Lsn_Alloc(((size_t)len + 1) * sizeof(wchar_t));
    if (!buf) return;
    GetWindowTextW(hwndEdit, buf, len + 1);

    DWORD p = s;
    while (p > 0 && (buf[p - 1] == L' ' || buf[p - 1] == L'\t')) p--;
    if (p > 0 && (buf[p - 1] == L'\n' || buf[p - 1] == L'\r')) {
        p--;
        if (p > 0 && buf[p - 1] == L'\r') p--;
    } else {
        while (p > 0 && buf[p - 1] != L' ' && buf[p - 1] != L'\t' &&
               buf[p - 1] != L'\r' && buf[p - 1] != L'\n') {
            p--;
        }
    }
    Lsn_Free(buf);
    SendMessageW(hwndEdit, EM_SETSEL, p, s);
    SendMessageW(hwndEdit, EM_REPLACESEL, TRUE, (LPARAM)L"");
}

static LRESULT CALLBACK NoteEdit_SubProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LsnNote *note = (LsnNote *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int lines = -(delta / WHEEL_DELTA) * 3;
            if (lines == 0) lines = (delta > 0) ? -1 : 1;
            SendMessageW(hwnd, EM_LINESCROLL, 0, lines);
            return 0;
        }
        case WM_KEYDOWN: {
            BOOL ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl && wParam == 'A') {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            if (ctrl && wParam == VK_BACK) {
                Edit_DeletePrevWord(hwnd);
                return 0;
            }
            if (ctrl && wParam == 'E') {
                if (note) Note_SetMode(note, !note->formattedMode, TRUE);
                return 0;
            }
            if (ctrl && wParam == 'N') {
                if (note) Note_CreateNewCascaded(note);
                return 0;
            }
            if (ctrl && wParam == 'P') {
                if (note) {
                    Note_SetPinMode(note, (note->pinMode == PIN_NONE) ? PIN_DESKTOP : PIN_NONE, TRUE);
                }
                return 0;
            }
            if (ctrl && wParam == 'S') {
                if (note) { Note_SyncFromEdit(note); Storage_SaveAll(); }
                return 0;
            }
            if (ctrl && wParam == 'B') {
                Edit_WrapSelection(hwnd, L"**");
                return 0;
            }
            if (ctrl && wParam == 'I') {
                Edit_WrapSelection(hwnd, L"*");
                return 0;
            }
            if (wParam == VK_TAB && !ctrl) {
                SendMessageW(hwnd, EM_REPLACESEL, TRUE, (LPARAM)L"  ");
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                if (note) {
                    Note_SyncFromEdit(note);
                    if (note->textLen > 0) Note_SetMode(note, TRUE, TRUE);
                }
                return 0;
            }
            break;
        }
        case WM_CHAR: {
            /* Swallow control chars generated by our custom shortcuts */
            if (wParam == 0x7F || wParam == 0x01 || wParam == 0x05 ||
                wParam == 0x0E || wParam == 0x10 || wParam == 0x13 ||
                wParam == 0x02 || wParam == 0x09 || wParam == 0x1B) {
                return 0;
            }
            break;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT r = CallWindowProcW(s_origEditProc, hwnd, msg, wParam, lParam);
            if (note && note->hwnd) {
                if (msg == WM_KILLFOCUS) {
                    Note_SyncFromEdit(note);
                    Storage_FlushIfDirty();
                }
                InvalidateRect(note->hwnd, NULL, FALSE);
            }
            return r;
        }
    }
    return CallWindowProcW(s_origEditProc, hwnd, msg, wParam, lParam);
}

/* ---------------- Vector Chrome Drawing ---------------- */
static void DrawHeaderButton(HDC hdc, RECT r, int idx, const LsnNote *note,
                             const LsnTheme *theme, BOOL activeChrome)
{
    BOOL hovered = (note->hoverBtn == idx);
    BOOL isClose = (idx == BTN_CLOSE);
    UINT dpi = note->dpi;

    if (hovered) {
        COLORREF pillCol = isClose ? theme->dangerBg : theme->iconHoverBg;
        HBRUSH br = CreateSolidBrush(pillCol);
        HBRUSH oldBr = (HBRUSH)SelectObject(hdc, br);
        HPEN oldPn = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
        int rad = Lsn_ScaleDpi(5, dpi);
        RoundRect(hdc, r.left, r.top, r.right + 1, r.bottom + 1, rad, rad);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(br);
    }

    COLORREF fg = (hovered && isClose) ? theme->dangerFg : (activeChrome ? theme->text : theme->iconIdle);
    int cx = (r.left + r.right) / 2;
    int cy = (r.top + r.bottom) / 2;
    int penW = Lsn_ScaleDpi(1, dpi);
    if (dpi >= 144) penW = 2;

    if (idx == BTN_ADD) {
        int arm = Lsn_ScaleDpi(4, dpi);
        HPEN pn = CreatePen(PS_SOLID, penW, fg);
        HPEN op = (HPEN)SelectObject(hdc, pn);
        MoveToEx(hdc, cx - arm, cy, NULL); LineTo(hdc, cx + arm + 1, cy);
        MoveToEx(hdc, cx, cy - arm, NULL); LineTo(hdc, cx, cy + arm + 1);
        SelectObject(hdc, op);
        DeleteObject(pn);
    } else if (idx == BTN_CLOSE) {
        int arm = Lsn_ScaleDpi(4, dpi);
        HPEN pn = CreatePen(PS_SOLID, penW, fg);
        HPEN op = (HPEN)SelectObject(hdc, pn);
        MoveToEx(hdc, cx - arm, cy - arm, NULL); LineTo(hdc, cx + arm + 1, cy + arm + 1);
        MoveToEx(hdc, cx + arm, cy - arm, NULL); LineTo(hdc, cx - arm - 1, cy + arm + 1);
        SelectObject(hdc, op);
        DeleteObject(pn);
    } else if (idx == BTN_PIN) {
        BOOL pinned = (note->pinMode != PIN_NONE);
        COLORREF pinCol = pinned
            ? (activeChrome ? theme->accent : Lsn_BlendColor(theme->accent, theme->headerBg, 155))
            : fg;
        HPEN pn = CreatePen(PS_SOLID, penW, pinCol);
        HPEN op = (HPEN)SelectObject(hdc, pn);

        if (pinned) {
            /* Upright filled pushpin icon (active / pinned to desktop) */
            HBRUSH br = CreateSolidBrush(pinCol);
            HBRUSH ob = (HBRUSH)SelectObject(hdc, br);
            int s = Lsn_ScaleDpi(1, dpi);
            if (s < 1) s = 1;
            POINT head[6] = {
                { cx - 3 * s, cy - 5 * s },
                { cx + 3 * s, cy - 5 * s },
                { cx + 2 * s, cy - 1 * s },
                { cx + 4 * s, cy + 1 * s },
                { cx - 4 * s, cy + 1 * s },
                { cx - 2 * s, cy - 1 * s }
            };
            Polygon(hdc, head, 6);
            /* Needle straight down */
            MoveToEx(hdc, cx, cy + 1 * s, NULL);
            LineTo(hdc, cx, cy + 6 * s);
            if (note->pinMode == PIN_TOPMOST) {
                /* Extra top bar distinguishing Always on Top */
                MoveToEx(hdc, cx - 4 * s, cy - 7 * s, NULL);
                LineTo(hdc, cx + 5 * s, cy - 7 * s);
            }
            SelectObject(hdc, ob);
            DeleteObject(br);
        } else {
            /* Angled outlined pushpin icon (unpinned) */
            HBRUSH ob = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            int s = Lsn_ScaleDpi(1, dpi);
            if (s < 1) s = 1;
            POINT head[5] = {
                { cx + 1 * s, cy - 5 * s },
                { cx + 5 * s, cy - 1 * s },
                { cx + 1 * s, cy + 2 * s },
                { cx - 2 * s, cy - 1 * s },
                { cx + 1 * s, cy - 5 * s }
            };
            Polyline(hdc, head, 5);
            /* Angled flange + needle pointing bottom-left */
            MoveToEx(hdc, cx - 3 * s, cy - 2 * s, NULL);
            LineTo(hdc, cx + 2 * s, cy + 3 * s);
            MoveToEx(hdc, cx - 1 * s, cy + 1 * s, NULL);
            LineTo(hdc, cx - 5 * s, cy + 5 * s);
            SelectObject(hdc, ob);
        }

        SelectObject(hdc, op);
        DeleteObject(pn);
    } else if (idx == BTN_COLOR) {
        int rad = Lsn_ScaleDpi(5, dpi);
        COLORREF fillCol = Lsn_BlendColor(theme->bg, theme->accent, activeChrome ? 185 : 225);
        HPEN pn = CreatePen(PS_SOLID, 1, fg);
        HBRUSH br = CreateSolidBrush(fillCol);
        HPEN op = (HPEN)SelectObject(hdc, pn);
        HBRUSH ob = (HBRUSH)SelectObject(hdc, br);
        Ellipse(hdc, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(pn);
        DeleteObject(br);
    } else if (idx == BTN_MODE) {
        HFONT hf = CreateFontW(
            -MulDiv(85, (int)dpi, 720), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, note->formattedMode ? L"Consolas" : L"Segoe UI"
        );
        HFONT oldF = (HFONT)SelectObject(hdc, hf);
        SetTextColor(hdc, fg);
        SetBkMode(hdc, TRANSPARENT);
        /* Formatted mode -> "</>" to edit Markdown; Syntax mode -> "Aa" to view formatted */
        const wchar_t *glyph = note->formattedMode ? L"</>" : L"Aa";
        DrawTextW(hdc, glyph, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, oldF);
        DeleteObject(hf);
    }
}

static void Note_Paint(LsnNote *note, HDC hdcOut) {
    RECT cr;
    GetClientRect(note->hwnd, &cr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;

    /* Double-buffer to guarantee zero flicker during resize, scroll, and hover */
    HDC hdc = CreateCompatibleDC(hdcOut);
    HBITMAP hbm = CreateCompatibleBitmap(hdcOut, w, h);
    HBITMAP oldBm = (HBITMAP)SelectObject(hdc, hbm);

    LsnTheme theme;
    Lsn_ComputeTheme(note->bgColor, &theme);

    /* Body background */
    FillRect(hdc, &cr, note->hbrBg);

    /* Header strip */
    RECT hdrRc, btnRc[BTN_COUNT];
    Note_GetHeaderRects(note, &hdrRc, btnRc);
    HBRUSH hdrBr = CreateSolidBrush(theme.headerBg);
    FillRect(hdc, &hdrRc, hdrBr);
    DeleteObject(hdrBr);

    /* Subtle hairline separator under header */
    HPEN sepPen = CreatePen(PS_SOLID, 1, Lsn_BlendColor(theme.border, theme.bg, 110));
    HPEN oldPen = (HPEN)SelectObject(hdc, sepPen);
    MoveToEx(hdc, 0, hdrRc.bottom - 1, NULL);
    LineTo(hdc, cr.right, hdrRc.bottom - 1);
    SelectObject(hdc, oldPen);
    DeleteObject(sepPen);

    /* Header buttons */
    HWND hFocus = GetFocus();
    BOOL focused = (hFocus == note->hwnd || hFocus == note->hwndEdit);
    BOOL activeChrome = (note->mouseInside || focused);
    for (int i = 0; i < BTN_COUNT; i++) {
        DrawHeaderButton(hdc, btnRc[i], i, note, &theme, activeChrome);
    }

    /* Formatted Markdown view */
    if (note->formattedMode) {
        RECT bodyRc;
        Note_GetBodyRect(note, &bodyRc);
        Markdown_Render(hdc, note, &theme, &bodyRc);
    }

    /* Subtle resize grip dots in bottom-right corner on hover */
    if (note->mouseInside) {
        int d = Lsn_ScaleDpi(2, note->dpi);
        int step = Lsn_ScaleDpi(4, note->dpi);
        HBRUSH gbr = CreateSolidBrush(Lsn_BlendColor(theme.textMuted, theme.bg, 120));
        int bx = cr.right - Lsn_ScaleDpi(6, note->dpi);
        int by = cr.bottom - Lsn_ScaleDpi(6, note->dpi);
        RECT pts[3] = {
            { bx, by, bx + d, by + d },
            { bx - step, by, bx - step + d, by + d },
            { bx, by - step, bx + d, by - step + d }
        };
        for (int i = 0; i < 3; i++) FillRect(hdc, &pts[i], gbr);
        DeleteObject(gbr);
    }

    /* Crisp 1px outer frame (especially clean on Windows 10) */
    HPEN framePen = CreatePen(PS_SOLID, 1, theme.border);
    HPEN op2 = (HPEN)SelectObject(hdc, framePen);
    HBRUSH ob2 = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, 0, 0, w, h);
    SelectObject(hdc, op2);
    SelectObject(hdc, ob2);
    DeleteObject(framePen);

    BitBlt(hdcOut, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, oldBm);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

/* ---------------- Context Menu ---------------- */
static void Note_ShowContextMenu(LsnNote *note, POINT screenPt) {
    HMENU hMenu = CreatePopupMenu();
    HMENU hColors = CreatePopupMenu();

    for (int i = 0; i < LSN_PRESET_COUNT; i++) {
        UINT flags = MF_STRING | ((note->bgColor == g_lsnPresets[i].bg) ? MF_CHECKED : 0);
        AppendMenuW(hColors, flags, IDM_NOTE_COLOR_BASE + i, g_lsnPresets[i].name);
    }
    AppendMenuW(hColors, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hColors, MF_STRING, IDM_NOTE_COLOR_CUSTOM, L"Custom Color...");

    AppendMenuW(hMenu, MF_STRING, IDM_NOTE_NEW, L"New Note\tCtrl+N");
    AppendMenuW(hMenu, MF_STRING, IDM_NOTE_TOGGLE_MODE,
                note->formattedMode ? L"Switch to Syntax Mode\tCtrl+E"
                                    : L"Switch to Formatted Mode\tCtrl+E");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hColors, L"Color");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING | (note->pinMode == PIN_DESKTOP ? MF_CHECKED : 0),
                IDM_NOTE_PIN_DESKTOP, L"Pin to Desktop\tCtrl+P");
    AppendMenuW(hMenu, MF_STRING | (note->pinMode == PIN_TOPMOST ? MF_CHECKED : 0),
                IDM_NOTE_PIN_TOPMOST, L"Always on Top");
    AppendMenuW(hMenu, MF_STRING | (note->pinMode == PIN_NONE ? MF_CHECKED : 0),
                IDM_NOTE_PIN_NONE, L"Unpinned (Normal)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_NOTE_DELETE, L"Delete Note");

    SetForegroundWindow(note->hwnd);
    UINT cmd = TrackPopupMenuEx(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                screenPt.x, screenPt.y, note->hwnd, NULL);
    DestroyMenu(hMenu);

    if (cmd == IDM_NOTE_NEW) {
        Note_CreateNewCascaded(note);
    } else if (cmd == IDM_NOTE_TOGGLE_MODE) {
        Note_SetMode(note, !note->formattedMode, TRUE);
    } else if (cmd == IDM_NOTE_PIN_DESKTOP) {
        Note_SetPinMode(note, PIN_DESKTOP, TRUE);
    } else if (cmd == IDM_NOTE_PIN_TOPMOST) {
        Note_SetPinMode(note, PIN_TOPMOST, TRUE);
    } else if (cmd == IDM_NOTE_PIN_NONE) {
        Note_SetPinMode(note, PIN_NONE, TRUE);
    } else if (cmd == IDM_NOTE_COLOR_CUSTOM) {
        ColorPopup_OpenCustomDialog(note);
    } else if (cmd >= IDM_NOTE_COLOR_BASE && cmd < IDM_NOTE_COLOR_BASE + LSN_PRESET_COUNT) {
        Note_SetColor(note, g_lsnPresets[cmd - IDM_NOTE_COLOR_BASE].bg, TRUE);
    } else if (cmd == IDM_NOTE_DELETE) {
        Note_SyncFromEdit(note);
        if (note->textLen == 0 ||
            MessageBoxW(note->hwnd, L"Delete this sticky note permanently?",
                        L"Delete Note - LSN", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
            Note_Destroy(note, TRUE);
        }
    }
}

/* ---------------- Sticky Note Window Procedure ---------------- */
static int Note_HitTestButton(const LsnNote *note, POINT pt) {
    RECT btnRc[BTN_COUNT];
    Note_GetHeaderRects(note, NULL, btnRc);
    for (int i = 0; i < BTN_COUNT; i++) {
        if (PtInRect(&btnRc[i], pt)) return i;
    }
    return BTN_NONE;
}

static int Note_HitTestFormattedTarget(const LsnNote *note, POINT pt) {
    if (!note || !note->formattedMode) return -1;
    for (int i = 0; i < note->hitCount; i++) {
        if (PtInRect(&note->hits[i].rc, pt)) return i;
    }
    return -1;
}

static LRESULT CALLBACK Note_WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LsnNote *note = (LsnNote *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            note = (LsnNote *)cs->lpCreateParams;
            note->hwnd = hwnd;
            note->dpi = Lsn_GetWindowDpi(hwnd);
            note->hoverBtn = BTN_NONE;
            note->pressedBtn = BTN_NONE;
            note->hoverHit = -1;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)note);

            Note_RebuildGdiResources(note);

            note->hwndEdit = CreateWindowExW(
                0, L"EDIT", note->text ? note->text : L"",
                WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                0, 0, 100, 100,
                hwnd, (HMENU)101, g_app.hInst, NULL
            );
            if (note->hwndEdit) {
                SendMessageW(note->hwndEdit, EM_SETLIMITTEXT, 262144, 0);
                SendMessageW(note->hwndEdit, WM_SETFONT, (WPARAM)note->hFontEdit, FALSE);
                SetWindowLongPtrW(note->hwndEdit, GWLP_USERDATA, (LONG_PTR)note);
                WNDPROC prev = (WNDPROC)SetWindowLongPtrW(note->hwndEdit, GWLP_WNDPROC, (LONG_PTR)NoteEdit_SubProc);
                if (!s_origEditProc) s_origEditProc = prev;
                ShowWindow(note->hwndEdit, note->formattedMode ? SW_HIDE : SW_SHOW);
            }

            note->hwndTip = CreateWindowExW(
                WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                hwnd, NULL, g_app.hInst, NULL
            );
            if (note->hwndTip) {
                SendMessageW(note->hwndTip, TTM_SETMAXTIPWIDTH, 0, 300);
            }

            LsnTheme th;
            Lsn_ComputeTheme(note->bgColor, &th);
            Desktop_ApplyDwmStyling(hwnd, &th, note->pinMode != PIN_NONE);
            Note_LayoutChildren(note);
            return 0;
        }

        case WM_SYSCOMMAND:
            /* Immunity against Win+M / programmatic minimize commands when pinned */
            if (note && note->pinMode != PIN_NONE && (wParam & 0xFFF0) == SC_MINIMIZE) {
                return 0;
            }
            break;

        case WM_WINDOWPOSCHANGING: {
            if (note && note->pinMode == PIN_DESKTOP) {
                WINDOWPOS *wp = (WINDOWPOS *)lParam;
                /* Never lift our Progman/WorkerW owner above normal apps when clicked */
                wp->flags |= SWP_NOOWNERZORDER;
                if (!g_app.syncingZOrder && !g_app.peekActive && !(wp->flags & SWP_NOZORDER)) {
                    wp->hwndInsertAfter = Desktop_GetAnchorInsertAfter(hwnd);
                }
            }
            return 0;
        }

        case WM_DPICHANGED: {
            if (note) {
                note->dpi = HIWORD(wParam);
                RECT *suggested = (RECT *)lParam;
                SetWindowPos(hwnd, NULL,
                             suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                Note_RebuildGdiResources(note);
                Note_LayoutChildren(note);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_SIZE:
            if (note) {
                Note_LayoutChildren(note);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_EXITSIZEMOVE:
            if (note) {
                RECT rc;
                if (GetWindowRect(hwnd, &rc)) {
                    note->x = rc.left;
                    note->y = rc.top;
                    note->w = rc.right - rc.left;
                    note->h = rc.bottom - rc.top;
                    Storage_ScheduleSave();
                }
            }
            return 0;

        case WM_NCHITTEST: {
            if (!note) break;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            RECT cr;
            GetClientRect(hwnd, &cr);
            int b = Lsn_ScaleDpi(LSN_RESIZE_BORDER, note->dpi);

            BOOL left   = (pt.x < b);
            BOOL right  = (pt.x >= cr.right - b);
            BOOL top    = (pt.y < b);
            BOOL bottom = (pt.y >= cr.bottom - b);

            if (top && left)     return HTTOPLEFT;
            if (top && right)    return HTTOPRIGHT;
            if (bottom && left)  return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left)            return HTLEFT;
            if (right)           return HTRIGHT;
            if (top)             return HTTOP;
            if (bottom)          return HTBOTTOM;

            int hdrH = Lsn_ScaleDpi(LSN_HEADER_H, note->dpi);
            if (pt.y < hdrH) {
                if (Note_HitTestButton(note, pt) != BTN_NONE) {
                    return HTCLIENT;
                }
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_NCLBUTTONDOWN: {
            if (note && wParam >= HTLEFT && wParam <= HTBOTTOMRIGHT) {
                note->resizing = TRUE;
                note->resizeEdge = (int)wParam;
                GetCursorPos(&note->resizeStartPt);
                GetWindowRect(hwnd, &note->resizeStartRc);
                SetCapture(hwnd);
                return 0;
            }
            break;
        }

        case WM_NCLBUTTONDBLCLK:
            if (note && wParam == HTCAPTION) {
                Note_SetMode(note, !note->formattedMode, TRUE);
                return 0;
            }
            return 0;

        case WM_NCRBUTTONUP:
            if (note && wParam == HTCAPTION) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                Note_ShowContextMenu(note, pt);
                return 0;
            }
            break;

        case WM_CONTEXTMENU:
            if (note && (HWND)wParam == hwnd) {
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (pt.x == -1 && pt.y == -1) {
                    RECT rc; GetWindowRect(hwnd, &rc);
                    pt.x = rc.left + 20; pt.y = rc.top + 36;
                }
                Note_ShowContextMenu(note, pt);
                return 0;
            }
            break;

        case WM_NCMOUSEMOVE:
            if (note && !note->mouseInside) {
                note->mouseInside = TRUE;
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;

        case WM_MOUSEMOVE: {
            if (!note) break;
            if (note->resizing) {
                POINT cur;
                GetCursorPos(&cur);
                int dx = cur.x - note->resizeStartPt.x;
                int dy = cur.y - note->resizeStartPt.y;
                RECT nr = note->resizeStartRc;
                int minW = Lsn_ScaleDpi(LSN_MIN_W, note->dpi);
                int minH = Lsn_ScaleDpi(LSN_MIN_H, note->dpi);
                int edge = note->resizeEdge;

                if (edge == HTLEFT || edge == HTTOPLEFT || edge == HTBOTTOMLEFT) {
                    nr.left += dx;
                    if (nr.right - nr.left < minW) nr.left = nr.right - minW;
                }
                if (edge == HTRIGHT || edge == HTTOPRIGHT || edge == HTBOTTOMRIGHT) {
                    nr.right += dx;
                    if (nr.right - nr.left < minW) nr.right = nr.left + minW;
                }
                if (edge == HTTOP || edge == HTTOPLEFT || edge == HTTOPRIGHT) {
                    nr.top += dy;
                    if (nr.bottom - nr.top < minH) nr.top = nr.bottom - minH;
                }
                if (edge == HTBOTTOM || edge == HTBOTTOMLEFT || edge == HTBOTTOMRIGHT) {
                    nr.bottom += dy;
                    if (nr.bottom - nr.top < minH) nr.bottom = nr.top + minH;
                }

                SetWindowPos(hwnd, NULL, nr.left, nr.top, nr.right - nr.left, nr.bottom - nr.top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }

            if (!note->mouseInside) {
                note->mouseInside = TRUE;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);

            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int btn = Note_HitTestButton(note, pt);
            if (btn != note->hoverBtn) {
                note->hoverBtn = btn;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            note->hoverHit = Note_HitTestFormattedTarget(note, pt);
            return 0;
        }

        case WM_MOUSELEAVE:
        case WM_NCMOUSELEAVE: {
            if (note) {
                POINT pt;
                GetCursorPos(&pt);
                RECT wr;
                GetWindowRect(hwnd, &wr);
                if (!PtInRect(&wr, pt)) {
                    note->mouseInside = FALSE;
                    note->hoverBtn = BTN_NONE;
                    note->hoverHit = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                } else {
                    if (note->hoverBtn != BTN_NONE) {
                        note->hoverBtn = BTN_NONE;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
            }
            return 0;
        }

        case WM_SETCURSOR:
            if (note && LOWORD(lParam) == HTCLIENT) {
                if (note->hoverBtn != BTN_NONE || note->hoverHit >= 0) {
                    SetCursor(LoadCursorW(NULL, IDC_HAND));
                    return TRUE;
                }
            }
            break;

        case WM_LBUTTONDOWN: {
            if (!note) break;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int btn = Note_HitTestButton(note, pt);
            if (btn != BTN_NONE) {
                note->pressedBtn = btn;
                SetCapture(hwnd);
                return 0;
            }
            if (note->formattedMode) {
                SetFocus(hwnd);
                int hi = Note_HitTestFormattedTarget(note, pt);
                if (hi >= 0) {
                    LsnHitTarget t = note->hits[hi];
                    if (t.kind == HIT_CHECKBOX) {
                        if (Markdown_ToggleCheckboxAt(note, t.textOffset)) {
                            InvalidateRect(hwnd, NULL, FALSE);
                            Storage_ScheduleSave();
                        }
                        return 0;
                    } else if (t.kind == HIT_LINK) {
                        Markdown_OpenLink(note->text + t.textOffset, t.textLen);
                        return 0;
                    }
                }
            } else if (note->hwndEdit) {
                SetFocus(note->hwndEdit);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (!note) break;
            if (note->resizing) {
                note->resizing = FALSE;
                ReleaseCapture();
                RECT rc;
                if (GetWindowRect(hwnd, &rc)) {
                    note->x = rc.left; note->y = rc.top;
                    note->w = rc.right - rc.left; note->h = rc.bottom - rc.top;
                    Storage_ScheduleSave();
                }
                return 0;
            }
            if (note->pressedBtn != BTN_NONE) {
                int pressed = note->pressedBtn;
                note->pressedBtn = BTN_NONE;
                ReleaseCapture();
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                if (Note_HitTestButton(note, pt) == pressed) {
                    if (pressed == BTN_ADD) {
                        Note_CreateNewCascaded(note);
                    } else if (pressed == BTN_PIN) {
                        Note_SetPinMode(note, (note->pinMode == PIN_NONE) ? PIN_DESKTOP : PIN_NONE, TRUE);
                    } else if (pressed == BTN_COLOR) {
                        RECT btnRc[BTN_COUNT];
                        Note_GetHeaderRects(note, NULL, btnRc);
                        ShowColorPopup(note, btnRc[BTN_COLOR]);
                    } else if (pressed == BTN_MODE) {
                        Note_SetMode(note, !note->formattedMode, TRUE);
                    } else if (pressed == BTN_CLOSE) {
                        Note_SyncFromEdit(note);
                        if (note->textLen == 0 ||
                            MessageBoxW(hwnd, L"Delete this sticky note permanently?",
                                        L"Delete Note - LSN",
                                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
                            Note_Destroy(note, TRUE);
                        }
                    }
                }
                return 0;
            }
            break;
        }

        case WM_CAPTURECHANGED:
            if (note) {
                if (note->resizing) {
                    note->resizing = FALSE;
                    RECT rc;
                    if (GetWindowRect(hwnd, &rc)) {
                        note->x = rc.left; note->y = rc.top;
                        note->w = rc.right - rc.left; note->h = rc.bottom - rc.top;
                        Storage_ScheduleSave();
                    }
                }
                note->pressedBtn = BTN_NONE;
            }
            return 0;

        case WM_LBUTTONDBLCLK: {
            if (!note) break;
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            /* Double-clicking formatted content (outside checkbox/link) switches to Syntax Mode */
            if (note->formattedMode && Note_HitTestButton(note, pt) == BTN_NONE &&
                Note_HitTestFormattedTarget(note, pt) < 0) {
                Note_SetMode(note, FALSE, TRUE);
                return 0;
            }
            break;
        }

        case WM_MOUSEWHEEL: {
            if (note && note->formattedMode) {
                int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                int step = Lsn_ScaleDpi(36, note->dpi);
                note->scrollY -= (delta * step) / WHEEL_DELTA;
                RECT body;
                Note_GetBodyRect(note, &body);
                int maxScroll = note->contentHeight - (body.bottom - body.top);
                if (maxScroll < 0) maxScroll = 0;
                if (note->scrollY < 0) note->scrollY = 0;
                if (note->scrollY > maxScroll) note->scrollY = maxScroll;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        }

        case WM_KEYDOWN: {
            if (!note) break;
            BOOL ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if ((ctrl && wParam == 'E') || wParam == VK_F2) {
                Note_SetMode(note, !note->formattedMode, TRUE);
                return 0;
            }
            if (ctrl && wParam == 'N') {
                Note_CreateNewCascaded(note);
                return 0;
            }
            if (ctrl && wParam == 'P') {
                Note_SetPinMode(note, (note->pinMode == PIN_NONE) ? PIN_DESKTOP : PIN_NONE, TRUE);
                return 0;
            }
            if (ctrl && wParam == 'S') {
                Storage_SaveAll();
                return 0;
            }
            if (note->formattedMode) {
                int step = Lsn_ScaleDpi(36, note->dpi);
                if (wParam == VK_DOWN)  { note->scrollY += step; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (wParam == VK_UP)    { note->scrollY -= step; if (note->scrollY < 0) note->scrollY = 0; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (wParam == VK_NEXT)  { note->scrollY += step * 4; InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (wParam == VK_PRIOR) { note->scrollY -= step * 4; if (note->scrollY < 0) note->scrollY = 0; InvalidateRect(hwnd, NULL, FALSE); return 0; }
            }
            break;
        }

        case WM_COMMAND:
            if (note && HIWORD(wParam) == EN_CHANGE && (HWND)lParam == note->hwndEdit && !note->suppressEditNotify) {
                Note_SyncFromEdit(note);
                Storage_ScheduleSave();
                if (note->textLen == 0) InvalidateRect(note->hwndEdit, NULL, TRUE);
                return 0;
            }
            break;

        case WM_CTLCOLOREDIT:
            if (note && (HWND)lParam == note->hwndEdit) {
                HDC hdcEdit = (HDC)wParam;
                LsnTheme th;
                Lsn_ComputeTheme(note->bgColor, &th);
                SetTextColor(hdcEdit, th.text);
                SetBkColor(hdcEdit, th.bg);
                return (LRESULT)note->hbrBg;
            }
            break;

        case WM_ACTIVATE:
            if (note) {
                InvalidateRect(hwnd, NULL, FALSE);
                if (LOWORD(wParam) == WA_INACTIVE) {
                    Storage_FlushIfDirty();
                }
            }
            return 0;

        case WM_ERASEBKGND:
            return 1; /* Double-buffered in WM_PAINT */

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (note) Note_Paint(note, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_NCDESTROY:
            if (note) {
                /* Safely unlink even if destroyed externally (e.g. Explorer restart) */
                LsnNote **pp = &g_app.notes;
                while (*pp) {
                    if (*pp == note) { *pp = note->next; break; }
                    pp = &(*pp)->next;
                }
                if (note->hbrBg) DeleteObject(note->hbrBg);
                if (note->hFontEdit) DeleteObject(note->hFontEdit);
                Lsn_Free(note->hits);
                Lsn_Free(note->text);
                Lsn_Free(note);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- Public Note Management API ---------------- */
BOOL Note_RegisterClasses(HINSTANCE hInst) {
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS | CS_DROPSHADOW;
    wc.lpfnWndProc = Note_WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = LSN_NOTE_CLASS;
    if (!RegisterClassExW(&wc)) return FALSE;

    WNDCLASSEXW pc = {0};
    pc.cbSize = sizeof(pc);
    pc.style = CS_DROPSHADOW;
    pc.lpfnWndProc = ColorPopup_WndProc;
    pc.hInstance = hInst;
    pc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    pc.lpszClassName = LSN_COLORPOP_CLASS;
    return RegisterClassExW(&pc) != 0;
}

BOOL Note_IsNoteWindow(HWND hwnd) {
    if (!hwnd) return FALSE;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (n->hwnd == hwnd) return TRUE;
    }
    return FALSE;
}

int Note_Count(void) {
    int c = 0;
    for (LsnNote *n = g_app.notes; n; n = n->next) c++;
    return c;
}

void Note_SyncFromEdit(LsnNote *note) {
    if (!note || !note->hwndEdit || !IsWindow(note->hwndEdit)) return;
    int len = GetWindowTextLengthW(note->hwndEdit);
    if (len < 0) len = 0;
    wchar_t *buf = (wchar_t *)Lsn_Alloc(((size_t)len + 1) * sizeof(wchar_t));
    if (!buf) return;
    if (len > 0) GetWindowTextW(note->hwndEdit, buf, len + 1);
    buf[len] = L'\0';
    Lsn_Free(note->text);
    note->text = buf;
    note->textLen = (size_t)len;
}

LsnNote *Note_Create(int x, int y, int w, int h, COLORREF bg, BOOL formatted,
                     LsnPinMode pinMode, const wchar_t *text, uint32_t forcedId)
{
    LsnNote *note = (LsnNote *)Lsn_Alloc(sizeof(LsnNote));
    if (!note) return NULL;

    if (forcedId > 0) {
        note->id = forcedId;
        if (forcedId >= g_app.nextNoteId) g_app.nextNoteId = forcedId + 1;
    } else {
        if (g_app.nextNoteId == 0) g_app.nextNoteId = 1;
        note->id = g_app.nextNoteId++;
    }

    note->x = x;
    note->y = y;
    note->w = (w >= LSN_MIN_W) ? w : LSN_DEFAULT_W;
    note->h = (h >= LSN_MIN_H) ? h : LSN_DEFAULT_H;
    note->bgColor = bg;
    note->formattedMode = formatted;
    note->pinMode = pinMode;
    Lsn_SetNoteText(note, text ? text : L"", text ? (size_t)lstrlenW(text) : 0);

    /* Link into list before CreateWindowExW so Z-order checks recognize it immediately */
    note->next = g_app.notes;
    g_app.notes = note;

    DWORD exStyle = WS_EX_TOOLWINDOW | (pinMode == PIN_TOPMOST ? WS_EX_TOPMOST : 0);
    HWND hwnd = CreateWindowExW(
        exStyle,
        LSN_NOTE_CLASS,
        LSN_APP_NAME,
        WS_POPUP | WS_CLIPCHILDREN,
        note->x, note->y, note->w, note->h,
        NULL, NULL, g_app.hInst, note
    );
    if (!hwnd) {
        g_app.notes = note->next;
        Lsn_Free(note->text);
        Lsn_Free(note);
        return NULL;
    }

    Desktop_ApplyPinOwner(note);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    if (pinMode == PIN_DESKTOP) {
        Desktop_RequestSync(FALSE);
    }
    return note;
}

void Note_CreateNewCascaded(LsnNote *anchorNote) {
    int x = 0, y = 0;
    COLORREF bg = g_lsnPresets[0].bg;

    if (anchorNote && anchorNote->hwnd) {
        RECT r;
        GetWindowRect(anchorNote->hwnd, &r);
        int off = Lsn_ScaleDpi(28, anchorNote->dpi);
        x = r.left + off;
        y = r.top + off;
        /* Cycle gently through palette for visual distinction */
        int nextPreset = Note_Count() % (LSN_PRESET_COUNT - 1);
        bg = g_lsnPresets[nextPreset].bg;
    } else {
        RECT wa = { 0, 0, 1280, 720 };
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int count = Note_Count();
        x = wa.right - LSN_DEFAULT_W - 48 - (count % 5) * 26;
        y = wa.top + 48 + (count % 5) * 26;
        bg = g_lsnPresets[count % (LSN_PRESET_COUNT - 1)].bg;
    }

    RECT rc = { x, y, x + LSN_DEFAULT_W, y + LSN_DEFAULT_H };
    Note_ClampRectToMonitors(&rc);

    g_app.peekActive = TRUE;
    LsnNote *n = Note_Create(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                             bg, FALSE, PIN_DESKTOP, L"", 0);
    if (n && n->hwnd) {
        g_app.syncingZOrder = TRUE;
        SetWindowPos(n->hwnd, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
        SetForegroundWindow(n->hwnd);
        if (n->hwndEdit) SetFocus(n->hwndEdit);
        g_app.syncingZOrder = FALSE;
        Storage_SaveAll();
    }
}

void Note_Destroy(LsnNote *note, BOOL saveSession) {
    if (!note) return;

    /* Unlink from list first */
    LsnNote **pp = &g_app.notes;
    while (*pp) {
        if (*pp == note) {
            *pp = note->next;
            break;
        }
        pp = &(*pp)->next;
    }

    HWND hwnd = note->hwnd;
    if (hwnd && IsWindow(hwnd)) {
        DestroyWindow(hwnd);
    } else {
        Lsn_Free(note->hits);
        Lsn_Free(note->text);
        Lsn_Free(note);
    }

    if (saveSession) {
        Storage_SaveAll();
    }
}

void Note_SetMode(LsnNote *note, BOOL formatted, BOOL saveSession) {
    if (!note || note->formattedMode == formatted) return;

    if (formatted) {
        Note_SyncFromEdit(note);
        note->formattedMode = TRUE;
        note->scrollY = 0;
        if (note->hwndEdit) ShowWindow(note->hwndEdit, SW_HIDE);
        SetFocus(note->hwnd);
    } else {
        note->formattedMode = FALSE;
        if (note->hwndEdit) {
            note->suppressEditNotify = TRUE;
            SetWindowTextW(note->hwndEdit, note->text ? note->text : L"");
            note->suppressEditNotify = FALSE;
            ShowWindow(note->hwndEdit, SW_SHOW);
            SetFocus(note->hwndEdit);
            SendMessageW(note->hwndEdit, EM_SETSEL, (WPARAM)note->textLen, (LPARAM)note->textLen);
        }
    }

    Note_UpdateTooltipRegions(note);
    InvalidateRect(note->hwnd, NULL, FALSE);
    if (saveSession) Storage_SaveAll();
}

void Note_SetColor(LsnNote *note, COLORREF bg, BOOL saveSession) {
    if (!note) return;
    note->bgColor = bg;
    Note_RebuildGdiResources(note);
    LsnTheme th;
    Lsn_ComputeTheme(bg, &th);
    Desktop_ApplyDwmStyling(note->hwnd, &th, note->pinMode != PIN_NONE);
    InvalidateRect(note->hwnd, NULL, TRUE);
    if (note->hwndEdit) InvalidateRect(note->hwndEdit, NULL, TRUE);
    if (saveSession) Storage_SaveAll();
}

void Note_SetPinMode(LsnNote *note, LsnPinMode pinMode, BOOL saveSession) {
    if (!note || note->pinMode == pinMode) return;
    note->pinMode = pinMode;

    g_app.syncingZOrder = TRUE;
    Desktop_ApplyPinOwner(note);
    if (pinMode == PIN_TOPMOST) {
        SetWindowPos(note->hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    } else {
        SetWindowPos(note->hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    g_app.syncingZOrder = FALSE;

    if (pinMode == PIN_DESKTOP && !g_app.peekActive) {
        Desktop_SyncNotesZOrder();
    }
    Note_UpdateTooltipRegions(note);
    InvalidateRect(note->hwnd, NULL, FALSE);
    if (saveSession) Storage_SaveAll();
}

void Note_BringAllToView(void) {
    if (!g_app.notes) {
        Note_CreateNewCascaded(NULL);
        return;
    }
    g_app.peekActive = TRUE;
    g_app.syncingZOrder = TRUE;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (!n->hwnd || !IsWindow(n->hwnd)) continue;
        RECT rc;
        GetWindowRect(n->hwnd, &rc);
        Note_ClampRectToMonitors(&rc);
        SetWindowPos(n->hwnd, (n->pinMode == PIN_TOPMOST) ? HWND_TOPMOST : HWND_TOP,
                     rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                     SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    if (g_app.notes && g_app.notes->hwnd) {
        SetForegroundWindow(g_app.notes->hwnd);
    }
    g_app.syncingZOrder = FALSE;
}

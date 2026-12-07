#include "lsn.h"

/* ---------------- Hit-target tracking for interactive checkboxes & links ---------------- */
void Markdown_ResetHits(LsnNote *note) {
    if (!note) return;
    note->hitCount = 0;
}

static void Markdown_AddHit(LsnNote *note, LsnHitKind kind, RECT rc, size_t offset, size_t len) {
    if (!note) return;
    if (note->hitCount >= note->hitCap) {
        int newCap = note->hitCap ? note->hitCap * 2 : 16;
        LsnHitTarget *p = (LsnHitTarget *)Lsn_Realloc(note->hits, (size_t)newCap * sizeof(LsnHitTarget));
        if (!p) return;
        note->hits = p;
        note->hitCap = newCap;
    }
    note->hits[note->hitCount].kind = kind;
    note->hits[note->hitCount].rc = rc;
    note->hits[note->hitCount].textOffset = offset;
    note->hits[note->hitCount].textLen = len;
    note->hitCount++;
}

BOOL Markdown_ToggleCheckboxAt(LsnNote *note, size_t charOffset) {
    if (!note || !note->text || charOffset >= note->textLen) return FALSE;
    wchar_t ch = note->text[charOffset];
    if (ch == L' ') {
        note->text[charOffset] = L'x';
    } else if (ch == L'x' || ch == L'X') {
        note->text[charOffset] = L' ';
    } else {
        return FALSE;
    }
    if (note->hwndEdit && IsWindow(note->hwndEdit)) {
        note->suppressEditNotify = TRUE;
        SetWindowTextW(note->hwndEdit, note->text);
        note->suppressEditNotify = FALSE;
    }
    return TRUE;
}

static BOOL StartsWithCI(const wchar_t *s, size_t len, const wchar_t *prefix) {
    size_t i = 0;
    while (prefix[i]) {
        if (i >= len) return FALSE;
        wchar_t a = s[i];
        wchar_t b = prefix[i];
        if (a >= L'A' && a <= L'Z') a += (L'a' - L'A');
        if (b >= L'A' && b <= L'Z') b += (L'a' - L'A');
        if (a != b) return FALSE;
        i++;
    }
    return TRUE;
}

void Markdown_OpenLink(const wchar_t *url, size_t len) {
    if (!url || len == 0 || len > 2048) return;
    /* Security: only open http:// or https:// URLs */
    if (!StartsWithCI(url, len, L"http://") && !StartsWithCI(url, len, L"https://")) {
        return;
    }
    wchar_t *copy = Lsn_WcsDup(url, len);
    if (!copy) return;
    ShellExecuteW(NULL, L"open", copy, NULL, NULL, SW_SHOWNORMAL);
    Lsn_Free(copy);
}

/* ---------------- Inline span parser ---------------- */
#define STYLE_BOLD   0x01
#define STYLE_ITALIC 0x02
#define STYLE_STRIKE 0x04
#define STYLE_CODE   0x08
#define STYLE_LINK   0x10

typedef struct MdSpan {
    const wchar_t *text;
    size_t         len;
    unsigned int   style;
    size_t         urlOffset; /* Offset relative to note->text when STYLE_LINK is set */
    size_t         urlLen;
} MdSpan;

#define MAX_LINE_SPANS 128

static BOOL IsWordChar(wchar_t c) {
    return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}

static void PushSpan(MdSpan *spans, int *count, const wchar_t *text, size_t len,
                     unsigned int style, size_t urlOff, size_t urlLen)
{
    if (len == 0 || *count >= MAX_LINE_SPANS) return;
    /* Coalesce adjacent plain spans with identical style (not links or code) */
    if (*count > 0 && !(style & (STYLE_CODE | STYLE_LINK))) {
        MdSpan *prev = &spans[*count - 1];
        if (prev->style == style && prev->text + prev->len == text) {
            prev->len += len;
            return;
        }
    }
    spans[*count].text = text;
    spans[*count].len = len;
    spans[*count].style = style;
    spans[*count].urlOffset = urlOff;
    spans[*count].urlLen = urlLen;
    (*count)++;
}

static size_t FindClosing(const wchar_t *s, size_t start, size_t len, const wchar_t *delim, size_t dlen) {
    for (size_t i = start; i + dlen <= len; i++) {
        if (s[i] == L'\\' && i + 1 < len) { i++; continue; }
        BOOL match = TRUE;
        for (size_t k = 0; k < dlen; k++) {
            if (s[i + k] != delim[k]) { match = FALSE; break; }
        }
        if (match) {
            if (dlen == 1 && delim[0] == L'_' && i + 1 < len && IsWordChar(s[i + 1])) {
                continue;
            }
            return i;
        }
    }
    return (size_t)-1;
}

static void ParseInlineRecursive(const wchar_t *baseText, const wchar_t *s, size_t len,
                                 unsigned int curStyle, MdSpan *spans, int *count)
{
    size_t i = 0;
    while (i < len && *count < MAX_LINE_SPANS) {
        /* Backslash escape */
        if (s[i] == L'\\' && i + 1 < len) {
            wchar_t nx = s[i + 1];
            if (nx == L'*' || nx == L'_' || nx == L'`' || nx == L'~' || nx == L'[' || nx == L']' || nx == L'\\') {
                PushSpan(spans, count, s + i + 1, 1, curStyle, 0, 0);
                i += 2;
                continue;
            }
        }

        /* Inline code: `...` */
        if (s[i] == L'`') {
            size_t end = (size_t)-1;
            for (size_t j = i + 1; j < len; j++) {
                if (s[j] == L'`') { end = j; break; }
            }
            if (end != (size_t)-1 && end > i + 1) {
                PushSpan(spans, count, s + i + 1, end - (i + 1), curStyle | STYLE_CODE, 0, 0);
                i = end + 1;
                continue;
            }
        }

        /* Link: [label](url) */
        if (s[i] == L'[') {
            size_t closeBracket = (size_t)-1;
            for (size_t j = i + 1; j < len; j++) {
                if (s[j] == L'\\' && j + 1 < len) { j++; continue; }
                if (s[j] == L']') { closeBracket = j; break; }
            }
            if (closeBracket != (size_t)-1 && closeBracket + 1 < len && s[closeBracket + 1] == L'(') {
                size_t closeParen = (size_t)-1;
                for (size_t j = closeBracket + 2; j < len; j++) {
                    if (s[j] == L')') { closeParen = j; break; }
                }
                if (closeParen != (size_t)-1 && closeParen > closeBracket + 2) {
                    size_t labelLen = closeBracket - (i + 1);
                    size_t urlLen = closeParen - (closeBracket + 2);
                    size_t urlOff = (size_t)((s + closeBracket + 2) - baseText);
                    if (labelLen > 0) {
                        PushSpan(spans, count, s + i + 1, labelLen, curStyle | STYLE_LINK, urlOff, urlLen);
                        i = closeParen + 1;
                        continue;
                    }
                }
            }
        }

        /* Bold + Italic: ***...*** */
        if (i + 2 < len && s[i] == L'*' && s[i + 1] == L'*' && s[i + 2] == L'*') {
            size_t end = FindClosing(s, i + 3, len, L"***", 3);
            if (end != (size_t)-1 && end > i + 3) {
                ParseInlineRecursive(baseText, s + i + 3, end - (i + 3),
                                     curStyle | STYLE_BOLD | STYLE_ITALIC, spans, count);
                i = end + 3;
                continue;
            }
        }

        /* Bold: **...** or __...__ */
        if (i + 1 < len && ((s[i] == L'*' && s[i + 1] == L'*') || (s[i] == L'_' && s[i + 1] == L'_'))) {
            wchar_t d[2] = { s[i], s[i + 1] };
            size_t end = FindClosing(s, i + 2, len, d, 2);
            if (end != (size_t)-1 && end > i + 2) {
                ParseInlineRecursive(baseText, s + i + 2, end - (i + 2),
                                     curStyle | STYLE_BOLD, spans, count);
                i = end + 2;
                continue;
            }
        }

        /* Strikethrough: ~~...~~ */
        if (i + 1 < len && s[i] == L'~' && s[i + 1] == L'~') {
            size_t end = FindClosing(s, i + 2, len, L"~~", 2);
            if (end != (size_t)-1 && end > i + 2) {
                ParseInlineRecursive(baseText, s + i + 2, end - (i + 2),
                                     curStyle | STYLE_STRIKE, spans, count);
                i = end + 2;
                continue;
            }
        }

        /* Italic: *...* or _..._ (word-boundary guarded for '_') */
        if (s[i] == L'*' || (s[i] == L'_' && (i == 0 || !IsWordChar(s[i - 1])))) {
            if (i + 1 < len && s[i + 1] != L' ' && s[i + 1] != s[i]) {
                wchar_t d[1] = { s[i] };
                size_t end = FindClosing(s, i + 1, len, d, 1);
                if (end != (size_t)-1 && end > i + 1 && s[end - 1] != L' ') {
                    ParseInlineRecursive(baseText, s + i + 1, end - (i + 1),
                                         curStyle | STYLE_ITALIC, spans, count);
                    i = end + 1;
                    continue;
                }
            }
        }

        /* Regular character run up to next special delimiter */
        size_t start = i++;
        while (i < len) {
            wchar_t ch = s[i];
            if (ch == L'*' || ch == L'_' || ch == L'`' || ch == L'~' || ch == L'[' || ch == L'\\') break;
            i++;
        }
        PushSpan(spans, count, s + start, i - start, curStyle, 0, 0);
    }
}

/* ---------------- Font Set (temporary per render pass, cleanly destroyed) ---------------- */
typedef struct MdFonts {
    HFONT body;
    HFONT bold;
    HFONT italic;
    HFONT boldItalic;
    HFONT h1;
    HFONT h2;
    HFONT h3;
    HFONT mono;
    HFONT link;
    int   lineH;
    int   h1H;
    int   h2H;
    int   h3H;
    int   monoH;
} MdFonts;

static HFONT MakeFont(const wchar_t *face, int pt10, int weight, BOOL italic, BOOL underline, UINT dpi) {
    /* pt10 is tenths of a point (e.g., 100 = 10.0pt) */
    int height = -MulDiv(pt10, (int)dpi, 720);
    return CreateFontW(
        height, 0, 0, 0, weight, italic ? TRUE : FALSE, underline ? TRUE : FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, face
    );
}

static int MeasureFontHeight(HDC hdc, HFONT hf) {
    HFONT old = (HFONT)SelectObject(hdc, hf);
    TEXTMETRICW tm = {0};
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    return tm.tmHeight + tm.tmExternalLeading;
}

static void MdFonts_Create(HDC hdc, UINT dpi, MdFonts *f) {
    f->body       = MakeFont(L"Segoe UI",  100, FW_NORMAL,   FALSE, FALSE, dpi);
    f->bold       = MakeFont(L"Segoe UI",  100, FW_SEMIBOLD, FALSE, FALSE, dpi);
    f->italic     = MakeFont(L"Segoe UI",  100, FW_NORMAL,   TRUE,  FALSE, dpi);
    f->boldItalic = MakeFont(L"Segoe UI",  100, FW_SEMIBOLD, TRUE,  FALSE, dpi);
    f->h1         = MakeFont(L"Segoe UI",  145, FW_BOLD,     FALSE, FALSE, dpi);
    f->h2         = MakeFont(L"Segoe UI",  120, FW_SEMIBOLD, FALSE, FALSE, dpi);
    f->h3         = MakeFont(L"Segoe UI",  105, FW_SEMIBOLD, FALSE, FALSE, dpi);
    f->mono       = MakeFont(L"Consolas",   95, FW_NORMAL,   FALSE, FALSE, dpi);
    f->link       = MakeFont(L"Segoe UI",  100, FW_NORMAL,   FALSE, TRUE,  dpi);

    f->lineH = MeasureFontHeight(hdc, f->body) + Lsn_ScaleDpi(3, dpi);
    f->h1H   = MeasureFontHeight(hdc, f->h1)   + Lsn_ScaleDpi(4, dpi);
    f->h2H   = MeasureFontHeight(hdc, f->h2)   + Lsn_ScaleDpi(3, dpi);
    f->h3H   = MeasureFontHeight(hdc, f->h3)   + Lsn_ScaleDpi(3, dpi);
    f->monoH = MeasureFontHeight(hdc, f->mono) + Lsn_ScaleDpi(3, dpi);
}

static void MdFonts_Destroy(MdFonts *f) {
    if (f->body)       DeleteObject(f->body);
    if (f->bold)       DeleteObject(f->bold);
    if (f->italic)     DeleteObject(f->italic);
    if (f->boldItalic) DeleteObject(f->boldItalic);
    if (f->h1)         DeleteObject(f->h1);
    if (f->h2)         DeleteObject(f->h2);
    if (f->h3)         DeleteObject(f->h3);
    if (f->mono)       DeleteObject(f->mono);
    if (f->link)       DeleteObject(f->link);
}

static HFONT PickSpanFont(const MdFonts *f, int headingLevel, unsigned int style) {
    if (style & STYLE_CODE) return f->mono;
    if (headingLevel == 1) return f->h1;
    if (headingLevel == 2) return f->h2;
    if (headingLevel == 3) return f->h3;
    if (style & STYLE_LINK) return f->link;
    if ((style & STYLE_BOLD) && (style & STYLE_ITALIC)) return f->boldItalic;
    if (style & STYLE_BOLD) return f->bold;
    if (style & STYLE_ITALIC) return f->italic;
    return f->body;
}

/* Draw a wrapped sequence of styled inline spans, advancing *py. */
static void RenderWrappedSpans(HDC hdc, LsnNote *note, const LsnTheme *theme, const MdFonts *fonts,
                               const RECT *clipRc, int leftX, int rightX, int *py, int lineH,
                               int headingLevel, BOOL forceMuted, BOOL forceStrike,
                               const MdSpan *spans, int spanCount)
{
    int curX = leftX;
    int maxW = rightX - leftX;
    if (maxW < 24) maxW = 24;
    UINT dpi = note->dpi;
    int codePadX = Lsn_ScaleDpi(4, dpi);
    int codePadY = Lsn_ScaleDpi(1, dpi);

    HBRUSH hbrCode = NULL;
    HPEN   hpenStrike = NULL;

    for (int sIdx = 0; sIdx < spanCount; sIdx++) {
        const MdSpan *sp = &spans[sIdx];
        unsigned int st = sp->style;
        if (forceStrike) st |= STYLE_STRIKE;

        HFONT hf = PickSpanFont(fonts, headingLevel, st);
        SelectObject(hdc, hf);

        COLORREF fg = theme->text;
        if (st & STYLE_LINK) {
            fg = theme->accent;
        } else if (forceMuted || (st & STYLE_STRIKE)) {
            fg = theme->textMuted;
        }

        const wchar_t *p = sp->text;
        size_t rem = sp->len;
        BOOL isCode = (st & STYLE_CODE) != 0;

        while (rem > 0) {
            /* Skip leading spaces at the start of a wrapped line */
            if (curX == leftX && !isCode) {
                while (rem > 0 && *p == L' ') { p++; rem--; }
                if (rem == 0) break;
            }

            int avail = rightX - curX - (isCode ? codePadX * 2 : 0);
            if (avail < Lsn_ScaleDpi(16, dpi) && curX > leftX) {
                curX = leftX;
                *py += lineH;
                continue;
            }
            if (avail < 8) avail = 8;

            INT fit = 0;
            SIZE sz = {0};
            GetTextExtentExPointW(hdc, p, (int)rem, avail, &fit, NULL, &sz);

            size_t take = (size_t)fit;
            if (take < rem) {
                /* Try to break cleanly on a word boundary */
                size_t bp = take;
                while (bp > 0 && p[bp - 1] != L' ' && p[bp - 1] != L'\t') bp--;
                if (bp > 0) {
                    take = bp;
                } else if (curX > leftX) {
                    /* Move whole word onto next line */
                    curX = leftX;
                    *py += lineH;
                    continue;
                } else if (take == 0) {
                    take = 1;
                }
            }

            SIZE segSz = {0};
            GetTextExtentPoint32W(hdc, p, (int)take, &segSz);

            int drawY = *py;
            BOOL visible = (drawY + lineH >= clipRc->top && drawY <= clipRc->bottom);

            if (visible) {
                int drawX = curX;
                if (isCode) {
                    if (!hbrCode) hbrCode = CreateSolidBrush(theme->codeBg);
                    RECT pill = {
                        drawX, drawY + codePadY,
                        drawX + segSz.cx + codePadX * 2, drawY + segSz.cy + codePadY * 2
                    };
                    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, hbrCode);
                    HPEN oldPn = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
                    int r = Lsn_ScaleDpi(4, dpi);
                    RoundRect(hdc, pill.left, pill.top, pill.right + 1, pill.bottom + 1, r, r);
                    SelectObject(hdc, oldBr);
                    SelectObject(hdc, oldPn);
                    drawX += codePadX;
                }

                SetTextColor(hdc, fg);
                SetBkMode(hdc, TRANSPARENT);
                TextOutW(hdc, drawX, drawY, p, (int)take);

                if (st & STYLE_STRIKE) {
                    if (!hpenStrike) hpenStrike = CreatePen(PS_SOLID, 1, fg);
                    HPEN oldPn = (HPEN)SelectObject(hdc, hpenStrike);
                    int sy = drawY + (segSz.cy * 55) / 100;
                    MoveToEx(hdc, drawX, sy, NULL);
                    LineTo(hdc, drawX + segSz.cx, sy);
                    SelectObject(hdc, oldPn);
                }

                if (st & STYLE_LINK) {
                    RECT hitRc = { drawX, drawY, drawX + segSz.cx, drawY + segSz.cy };
                    if (hitRc.top < clipRc->top) hitRc.top = clipRc->top;
                    if (hitRc.bottom > clipRc->bottom) hitRc.bottom = clipRc->bottom;
                    if (hitRc.bottom > hitRc.top) {
                        Markdown_AddHit(note, HIT_LINK, hitRc, sp->urlOffset, sp->urlLen);
                    }
                }
            }

            curX += segSz.cx + (isCode ? codePadX * 2 : 0);
            p += take;
            rem -= take;

            if (rem > 0) {
                curX = leftX;
                *py += lineH;
            }
        }
    }

    if (hbrCode) DeleteObject(hbrCode);
    if (hpenStrike) DeleteObject(hpenStrike);
    *py += lineH;
}

/* ---------------- Block-level Markdown helpers ---------------- */
static BOOL IsHorizontalRule(const wchar_t *line, size_t len) {
    wchar_t marker = 0;
    int count = 0;
    for (size_t i = 0; i < len; i++) {
        wchar_t c = line[i];
        if (c == L' ' || c == L'\t') continue;
        if (c == L'-' || c == L'*' || c == L'_') {
            if (!marker) marker = c;
            else if (c != marker) return FALSE;
            count++;
        } else {
            return FALSE;
        }
    }
    return count >= 3;
}

static BOOL IsFenceLine(const wchar_t *line, size_t len) {
    size_t i = 0;
    while (i < len && (line[i] == L' ' || line[i] == L'\t')) i++;
    return (i + 3 <= len && line[i] == L'`' && line[i + 1] == L'`' && line[i + 2] == L'`');
}

static void DrawCheckbox(HDC hdc, RECT box, BOOL checked, const LsnTheme *theme, UINT dpi) {
    int r = Lsn_ScaleDpi(4, dpi);
    if (checked) {
        HBRUSH br = CreateSolidBrush(theme->accent);
        HPEN pn = CreatePen(PS_SOLID, 1, theme->accent);
        HBRUSH oldBr = (HBRUSH)SelectObject(hdc, br);
        HPEN oldPn = (HPEN)SelectObject(hdc, pn);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, r, r);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(br);
        DeleteObject(pn);

        /* Crisp checkmark polyline */
        int w = box.right - box.left;
        int h = box.bottom - box.top;
        int penW = Lsn_ScaleDpi(2, dpi);
        if (penW < 1) penW = 1;
        HPEN chkPen = CreatePen(PS_SOLID, penW, RGB(255, 255, 255));
        HPEN oldC = (HPEN)SelectObject(hdc, chkPen);
        POINT pts[3] = {
            { box.left + (w * 24) / 100, box.top + (h * 52) / 100 },
            { box.left + (w * 44) / 100, box.top + (h * 73) / 100 },
            { box.left + (w * 78) / 100, box.top + (h * 29) / 100 }
        };
        Polyline(hdc, pts, 3);
        SelectObject(hdc, oldC);
        DeleteObject(chkPen);
    } else {
        HPEN pn = CreatePen(PS_SOLID, 1, theme->textMuted);
        HBRUSH oldBr = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
        HPEN oldPn = (HPEN)SelectObject(hdc, pn);
        RoundRect(hdc, box.left, box.top, box.right, box.bottom, r, r);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(pn);
    }
}

void Markdown_Render(HDC hdc, LsnNote *note, const LsnTheme *theme, const RECT *bodyRc) {
    if (!hdc || !note || !theme || !bodyRc) return;

    Markdown_ResetHits(note);
    UINT dpi = note->dpi;

    int savedDC = SaveDC(hdc);
    IntersectClipRect(hdc, bodyRc->left, bodyRc->top, bodyRc->right, bodyRc->bottom);

    MdFonts fonts = {0};
    MdFonts_Create(hdc, dpi, &fonts);

    int padX = Lsn_ScaleDpi(LSN_BODY_PAD_X, dpi);
    int padY = Lsn_ScaleDpi(LSN_BODY_PAD_Y, dpi);
    int leftX = bodyRc->left + padX;
    int rightX = bodyRc->right - padX - Lsn_ScaleDpi(4, dpi);
    int y = bodyRc->top + padY - note->scrollY;
    int startY = y;

    if (!note->text || note->textLen == 0) {
        SelectObject(hdc, fonts.italic);
        SetTextColor(hdc, theme->textMuted);
        SetBkMode(hdc, TRANSPARENT);
        const wchar_t *hint = L"Empty note \x2014 double-click to edit";
        RECT hr = { leftX, bodyRc->top + padY, rightX, bodyRc->bottom - padY };
        DrawTextW(hdc, hint, -1, &hr, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
        note->contentHeight = fonts.lineH + padY * 2;
        MdFonts_Destroy(&fonts);
        RestoreDC(hdc, savedDC);
        return;
    }

    const wchar_t *text = note->text;
    size_t total = note->textLen;
    size_t pos = 0;
    BOOL inCodeBlock = FALSE;
    int codeBlockStartY = 0;

    while (pos < total) {
        size_t lineStart = pos;
        while (pos < total && text[pos] != L'\n' && text[pos] != L'\r') pos++;
        size_t lineLen = pos - lineStart;
        if (pos < total && text[pos] == L'\r') pos++;
        if (pos < total && text[pos] == L'\n') pos++;

        const wchar_t *line = text + lineStart;

        /* Fenced code block delimiter */
        if (IsFenceLine(line, lineLen)) {
            if (!inCodeBlock) {
                inCodeBlock = TRUE;
                y += Lsn_ScaleDpi(4, dpi);
                codeBlockStartY = y;
                y += Lsn_ScaleDpi(6, dpi);
            } else {
                inCodeBlock = FALSE;
                y += Lsn_ScaleDpi(10, dpi);
            }
            continue;
        }

        if (inCodeBlock) {
            /* Draw shaded code block band for this line */
            int padInner = Lsn_ScaleDpi(8, dpi);
            int codeLeft = leftX + padInner;
            int codeRight = rightX - padInner;
            int lineStartY = y;
            int boxTop = (y == codeBlockStartY + Lsn_ScaleDpi(6, dpi)) ? codeBlockStartY : y;

            /* Measure how many wrapped rows this code line takes */
            SelectObject(hdc, fonts.mono);
            int avail = codeRight - codeLeft;
            if (avail < 24) avail = 24;

            size_t rem = lineLen;
            const wchar_t *cp = line;
            int rows = 0;
            if (rem == 0) {
                rows = 1;
            } else {
                while (rem > 0) {
                    INT fit = 0; SIZE sz = {0};
                    GetTextExtentExPointW(hdc, cp, (int)rem, avail, &fit, NULL, &sz);
                    if (fit <= 0) fit = 1;
                    cp += fit; rem -= (size_t)fit; rows++;
                }
            }

            int bandH = rows * fonts.monoH;
            int boxBottom = lineStartY + bandH + Lsn_ScaleDpi(4, dpi);
            if (boxBottom >= bodyRc->top && boxTop <= bodyRc->bottom) {
                HBRUSH br = CreateSolidBrush(theme->codeBg);
                RECT bgRc = { leftX, boxTop, rightX, boxBottom };
                FillRect(hdc, &bgRc, br);
                DeleteObject(br);
            }

            /* Render wrapped mono text */
            SetTextColor(hdc, theme->text);
            SetBkMode(hdc, TRANSPARENT);
            cp = line; rem = lineLen;
            if (rem == 0) {
                y += fonts.monoH;
            } else {
                while (rem > 0) {
                    INT fit = 0; SIZE sz = {0};
                    GetTextExtentExPointW(hdc, cp, (int)rem, avail, &fit, NULL, &sz);
                    if (fit <= 0) fit = 1;
                    if (y + fonts.monoH >= bodyRc->top && y <= bodyRc->bottom) {
                        TextOutW(hdc, codeLeft, y, cp, fit);
                    }
                    cp += fit; rem -= (size_t)fit;
                    y += fonts.monoH;
                }
            }
            continue;
        }

        /* Trim leading whitespace to inspect block markers */
        size_t indentSpaces = 0;
        size_t t = 0;
        while (t < lineLen && (line[t] == L' ' || line[t] == L'\t')) {
            indentSpaces += (line[t] == L'\t') ? 4 : 1;
            t++;
        }

        /* Blank line */
        if (t == lineLen) {
            y += fonts.lineH / 2;
            continue;
        }

        /* Horizontal rule */
        if (IsHorizontalRule(line + t, lineLen - t)) {
            int ry = y + fonts.lineH / 2;
            if (ry >= bodyRc->top && ry <= bodyRc->bottom) {
                HPEN pn = CreatePen(PS_SOLID, 1, theme->rule);
                HPEN oldPn = (HPEN)SelectObject(hdc, pn);
                MoveToEx(hdc, leftX, ry, NULL);
                LineTo(hdc, rightX, ry);
                SelectObject(hdc, oldPn);
                DeleteObject(pn);
            }
            y += fonts.lineH;
            continue;
        }

        /* Headings: #, ##, ### */
        if (t < lineLen && line[t] == L'#') {
            int level = 0;
            size_t hpos = t;
            while (hpos < lineLen && line[hpos] == L'#' && level < 3) { level++; hpos++; }
            if (hpos < lineLen && line[hpos] == L' ') {
                while (hpos < lineLen && line[hpos] == L' ') hpos++;
                if (y > startY) y += Lsn_ScaleDpi(4, dpi);
                MdSpan spans[MAX_LINE_SPANS];
                int sc = 0;
                ParseInlineRecursive(text, line + hpos, lineLen - hpos, 0, spans, &sc);
                int lh = (level == 1) ? fonts.h1H : (level == 2 ? fonts.h2H : fonts.h3H);
                RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc, leftX, rightX, &y, lh,
                                   level, FALSE, FALSE, spans, sc);
                if (level == 1) {
                    int ry = y + Lsn_ScaleDpi(1, dpi);
                    if (ry >= bodyRc->top && ry <= bodyRc->bottom) {
                        HPEN pn = CreatePen(PS_SOLID, 1, theme->rule);
                        HPEN oldPn = (HPEN)SelectObject(hdc, pn);
                        MoveToEx(hdc, leftX, ry, NULL);
                        LineTo(hdc, rightX, ry);
                        SelectObject(hdc, oldPn);
                        DeleteObject(pn);
                    }
                    y += Lsn_ScaleDpi(6, dpi);
                } else {
                    y += Lsn_ScaleDpi(2, dpi);
                }
                continue;
            }
        }

        /* Blockquote: > ... */
        if (line[t] == L'>' && (t + 1 == lineLen || line[t + 1] == L' ')) {
            size_t qStart = t + 1;
            if (qStart < lineLen && line[qStart] == L' ') qStart++;
            int qLeft = leftX + Lsn_ScaleDpi(12, dpi);
            int qTop = y;
            MdSpan spans[MAX_LINE_SPANS];
            int sc = 0;
            ParseInlineRecursive(text, line + qStart, lineLen - qStart, STYLE_ITALIC, spans, &sc);
            RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc, qLeft, rightX, &y, fonts.lineH,
                               0, TRUE, FALSE, spans, sc);
            if (y >= bodyRc->top && qTop <= bodyRc->bottom) {
                HBRUSH br = CreateSolidBrush(theme->quoteBar);
                RECT bar = { leftX + Lsn_ScaleDpi(2, dpi), qTop + Lsn_ScaleDpi(2, dpi),
                             leftX + Lsn_ScaleDpi(5, dpi), y - Lsn_ScaleDpi(3, dpi) };
                FillRect(hdc, &bar, br);
                DeleteObject(br);
            }
            continue;
        }

        /* Unordered list or Task list checkbox: - / * / + */
        if ((line[t] == L'-' || line[t] == L'*' || line[t] == L'+') &&
            t + 1 < lineLen && line[t + 1] == L' ')
        {
            int nestLevel = (int)(indentSpaces / 2);
            if (nestLevel > 4) nestLevel = 4;
            int itemIndent = nestLevel * Lsn_ScaleDpi(14, dpi);

            /* Check for task checkbox: - [ ] or - [x] / - [X] */
            if (t + 5 <= lineLen && line[t + 2] == L'[' &&
                (line[t + 3] == L' ' || line[t + 3] == L'x' || line[t + 3] == L'X') &&
                line[t + 4] == L']' && (t + 5 == lineLen || line[t + 5] == L' '))
            {
                BOOL checked = (line[t + 3] == L'x' || line[t + 3] == L'X');
                size_t checkOffset = lineStart + t + 3;
                int boxSz = Lsn_ScaleDpi(13, dpi);
                int bx = leftX + itemIndent + Lsn_ScaleDpi(1, dpi);
                int by = y + (fonts.lineH - boxSz) / 2 - Lsn_ScaleDpi(1, dpi);
                RECT boxRc = { bx, by, bx + boxSz, by + boxSz };

                if (boxRc.bottom >= bodyRc->top && boxRc.top <= bodyRc->bottom) {
                    DrawCheckbox(hdc, boxRc, checked, theme, dpi);
                    RECT hitRc = { boxRc.left - 3, boxRc.top - 3, boxRc.right + 3, boxRc.bottom + 3 };
                    if (hitRc.top < bodyRc->top) hitRc.top = bodyRc->top;
                    if (hitRc.bottom > bodyRc->bottom) hitRc.bottom = bodyRc->bottom;
                    if (hitRc.bottom > hitRc.top) {
                        Markdown_AddHit(note, HIT_CHECKBOX, hitRc, checkOffset, 1);
                    }
                }

                size_t contentStart = (t + 5 < lineLen) ? (t + 6) : lineLen;
                MdSpan spans[MAX_LINE_SPANS];
                int sc = 0;
                ParseInlineRecursive(text, line + contentStart, lineLen - contentStart, 0, spans, &sc);
                RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc,
                                   bx + boxSz + Lsn_ScaleDpi(7, dpi), rightX, &y, fonts.lineH,
                                   0, checked, checked, spans, sc);
                y += Lsn_ScaleDpi(2, dpi);
                continue;
            }

            /* Standard bullet */
            int bulletX = leftX + itemIndent + Lsn_ScaleDpi(4, dpi);
            int bulletSz = Lsn_ScaleDpi(5, dpi);
            int bulletY = y + (fonts.lineH - bulletSz) / 2 - Lsn_ScaleDpi(1, dpi);
            if (bulletY + bulletSz >= bodyRc->top && bulletY <= bodyRc->bottom) {
                HPEN pn = CreatePen(PS_SOLID, 1, theme->textMuted);
                HBRUSH br = (nestLevel == 0) ? CreateSolidBrush(theme->textMuted) : (HBRUSH)GetStockObject(NULL_BRUSH);
                HPEN oldPn = (HPEN)SelectObject(hdc, pn);
                HBRUSH oldBr = (HBRUSH)SelectObject(hdc, br);
                Ellipse(hdc, bulletX, bulletY, bulletX + bulletSz, bulletY + bulletSz);
                SelectObject(hdc, oldPn);
                SelectObject(hdc, oldBr);
                DeleteObject(pn);
                if (nestLevel == 0) DeleteObject(br);
            }

            MdSpan spans[MAX_LINE_SPANS];
            int sc = 0;
            ParseInlineRecursive(text, line + t + 2, lineLen - (t + 2), 0, spans, &sc);
            RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc,
                               leftX + itemIndent + Lsn_ScaleDpi(16, dpi), rightX, &y, fonts.lineH,
                               0, FALSE, FALSE, spans, sc);
            y += Lsn_ScaleDpi(1, dpi);
            continue;
        }

        /* Ordered list: 1. item */
        if (line[t] >= L'0' && line[t] <= L'9') {
            size_t d = t;
            while (d < lineLen && line[d] >= L'0' && line[d] <= L'9' && (d - t) < 4) d++;
            if (d + 1 < lineLen && line[d] == L'.' && line[d + 1] == L' ') {
                int nestLevel = (int)(indentSpaces / 2);
                if (nestLevel > 4) nestLevel = 4;
                int itemIndent = nestLevel * Lsn_ScaleDpi(14, dpi);
                int numX = leftX + itemIndent;
                size_t numLen = (d - t) + 1; /* include '.' */

                SelectObject(hdc, fonts.body);
                SIZE numSz = {0};
                GetTextExtentPoint32W(hdc, line + t, (int)numLen, &numSz);
                if (y + fonts.lineH >= bodyRc->top && y <= bodyRc->bottom) {
                    SetTextColor(hdc, theme->textMuted);
                    SetBkMode(hdc, TRANSPARENT);
                    TextOutW(hdc, numX, y, line + t, (int)numLen);
                }

                int textLeft = numX + numSz.cx + Lsn_ScaleDpi(5, dpi);
                MdSpan spans[MAX_LINE_SPANS];
                int sc = 0;
                ParseInlineRecursive(text, line + d + 2, lineLen - (d + 2), 0, spans, &sc);
                RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc, textLeft, rightX, &y, fonts.lineH,
                                   0, FALSE, FALSE, spans, sc);
                y += Lsn_ScaleDpi(1, dpi);
                continue;
            }
        }

        /* Normal paragraph line */
        MdSpan spans[MAX_LINE_SPANS];
        int sc = 0;
        ParseInlineRecursive(text, line + t, lineLen - t, 0, spans, &sc);
        RenderWrappedSpans(hdc, note, theme, &fonts, bodyRc, leftX, rightX, &y, fonts.lineH,
                           0, FALSE, FALSE, spans, sc);
    }

    note->contentHeight = (y - startY) + padY * 2;

    /* Clamp scrollY if content shrank (e.g. window grew wider) */
    int viewH = bodyRc->bottom - bodyRc->top;
    int maxScroll = note->contentHeight - viewH;
    if (maxScroll < 0) maxScroll = 0;
    if (note->scrollY > maxScroll) note->scrollY = maxScroll;
    if (note->scrollY < 0) note->scrollY = 0;

    /* Draw minimal slim scrollbar thumb only when content overflows */
    if (maxScroll > 0 && viewH > Lsn_ScaleDpi(24, dpi)) {
        int trackTop = bodyRc->top + Lsn_ScaleDpi(4, dpi);
        int trackBot = bodyRc->bottom - Lsn_ScaleDpi(4, dpi);
        int trackH = trackBot - trackTop;
        int thumbH = MulDiv(trackH, viewH, note->contentHeight);
        int minThumb = Lsn_ScaleDpi(20, dpi);
        if (thumbH < minThumb) thumbH = minThumb;
        if (thumbH > trackH) thumbH = trackH;
        int thumbTop = trackTop + MulDiv(trackH - thumbH, note->scrollY, maxScroll);
        int thumbW = Lsn_ScaleDpi(4, dpi);
        int thumbX = bodyRc->right - thumbW - Lsn_ScaleDpi(3, dpi);

        HBRUSH br = CreateSolidBrush(Lsn_BlendColor(theme->textMuted, theme->bg, note->mouseInside ? 140 : 70));
        HBRUSH oldBr = (HBRUSH)SelectObject(hdc, br);
        HPEN oldPn = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
        RoundRect(hdc, thumbX, thumbTop, thumbX + thumbW + 1, thumbTop + thumbH + 1, thumbW, thumbW);
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(br);
    }

    MdFonts_Destroy(&fonts);
    RestoreDC(hdc, savedDC);
}

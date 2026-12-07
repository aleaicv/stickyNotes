#include "lsn.h"

/* ---------------- Dynamic byte buffer for zero-dependency UTF-8 JSON ---------------- */
typedef struct ByteBuf {
    char  *data;
    size_t len;
    size_t cap;
    BOOL   oom;
} ByteBuf;

static void Buf_Ensure(ByteBuf *b, size_t extra) {
    if (b->oom) return;
    if (b->len + extra + 1 <= b->cap) return;
    size_t newCap = b->cap ? b->cap * 2 : 1024;
    while (newCap < b->len + extra + 1) newCap *= 2;
    char *p = (char *)Lsn_Realloc(b->data, newCap);
    if (!p) { b->oom = TRUE; return; }
    b->data = p;
    b->cap = newCap;
}

static void Buf_AppendMem(ByteBuf *b, const char *s, size_t n) {
    if (!n || b->oom) return;
    Buf_Ensure(b, n);
    if (b->oom) return;
    CopyMemory(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void Buf_AppendStr(ByteBuf *b, const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    Buf_AppendMem(b, s, n);
}

static void Buf_AppendChar(ByteBuf *b, char c) {
    Buf_Ensure(b, 1);
    if (b->oom) return;
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

static void Buf_AppendInt(ByteBuf *b, int64_t val) {
    char tmp[32];
    int i = 0;
    uint64_t u;
    if (val < 0) {
        Buf_AppendChar(b, '-');
        u = (uint64_t)(-(val + 1)) + 1ULL;
    } else {
        u = (uint64_t)val;
    }
    if (u == 0) {
        Buf_AppendChar(b, '0');
        return;
    }
    while (u > 0) {
        tmp[i++] = (char)('0' + (u % 10));
        u /= 10;
    }
    while (i > 0) {
        Buf_AppendChar(b, tmp[--i]);
    }
}

static void Buf_AppendHexColor(ByteBuf *b, COLORREF c) {
    static const char hex[] = "0123456789ABCDEF";
    char out[10];
    int r = GetRValue(c), g = GetGValue(c), bl = GetBValue(c);
    out[0] = '"';
    out[1] = '#';
    out[2] = hex[(r >> 4) & 0xF];
    out[3] = hex[r & 0xF];
    out[4] = hex[(g >> 4) & 0xF];
    out[5] = hex[g & 0xF];
    out[6] = hex[(bl >> 4) & 0xF];
    out[7] = hex[bl & 0xF];
    out[8] = '"';
    Buf_AppendMem(b, out, 9);
}

static void Buf_AppendJsonUtf16String(ByteBuf *b, const wchar_t *ws, size_t wlen) {
    static const char hex[] = "0123456789abcdef";
    Buf_AppendChar(b, '"');
    if (ws && wlen > 0) {
        int u8Len = WideCharToMultiByte(CP_UTF8, 0, ws, (int)wlen, NULL, 0, NULL, NULL);
        if (u8Len > 0) {
            char *u8 = (char *)Lsn_Alloc((size_t)u8Len);
            if (u8) {
                WideCharToMultiByte(CP_UTF8, 0, ws, (int)wlen, u8, u8Len, NULL, NULL);
                for (int i = 0; i < u8Len; i++) {
                    unsigned char ch = (unsigned char)u8[i];
                    switch (ch) {
                        case '"':  Buf_AppendMem(b, "\\\"", 2); break;
                        case '\\': Buf_AppendMem(b, "\\\\", 2); break;
                        case '\b': Buf_AppendMem(b, "\\b", 2);  break;
                        case '\f': Buf_AppendMem(b, "\\f", 2);  break;
                        case '\n': Buf_AppendMem(b, "\\n", 2);  break;
                        case '\r': Buf_AppendMem(b, "\\r", 2);  break;
                        case '\t': Buf_AppendMem(b, "\\t", 2);  break;
                        default:
                            if (ch < 0x20) {
                                char esc[6] = { '\\', 'u', '0', '0', hex[(ch >> 4) & 0xF], hex[ch & 0xF] };
                                Buf_AppendMem(b, esc, 6);
                            } else {
                                Buf_AppendChar(b, (char)ch);
                            }
                            break;
                    }
                }
                Lsn_Free(u8);
            }
        }
    }
    Buf_AppendChar(b, '"');
}

char *Storage_SerializeNotesToUtf8(const LsnNote *head, size_t *outLen) {
    ByteBuf b = {0};
    Buf_AppendStr(&b, "{\n  \"version\": 1,\n  \"notes\": [");

    BOOL first = TRUE;
    for (const LsnNote *n = head; n; n = n->next) {
        if (!first) Buf_AppendChar(&b, ',');
        first = FALSE;
        Buf_AppendStr(&b, "\n    {\n");
        Buf_AppendStr(&b, "      \"id\": ");        Buf_AppendInt(&b, (int64_t)n->id); Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"x\": ");         Buf_AppendInt(&b, n->x);           Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"y\": ");         Buf_AppendInt(&b, n->y);           Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"w\": ");         Buf_AppendInt(&b, n->w);           Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"h\": ");         Buf_AppendInt(&b, n->h);           Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"color\": ");     Buf_AppendHexColor(&b, n->bgColor); Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"formatted\": "); Buf_AppendStr(&b, n->formattedMode ? "true" : "false"); Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"pinned\": ");    Buf_AppendStr(&b, (n->pinMode == PIN_DESKTOP) ? "true" : "false"); Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"topmost\": ");   Buf_AppendStr(&b, (n->pinMode == PIN_TOPMOST) ? "true" : "false"); Buf_AppendStr(&b, ",\n");
        Buf_AppendStr(&b, "      \"text\": ");      Buf_AppendJsonUtf16String(&b, n->text, n->textLen);
        Buf_AppendStr(&b, "\n    }");
    }

    Buf_AppendStr(&b, first ? "]\n}\n" : "\n  ]\n}\n");
    if (b.oom) {
        Lsn_Free(b.data);
        if (outLen) *outLen = 0;
        return NULL;
    }
    if (outLen) *outLen = b.len;
    return b.data;
}

/* ---------------- Minimal, strict UTF-8 JSON parser ---------------- */
typedef struct JsonCursor {
    const char *p;
    const char *end;
} JsonCursor;

static void J_SkipWs(JsonCursor *c) {
    while (c->p < c->end) {
        unsigned char ch = (unsigned char)*c->p;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') c->p++;
        else break;
    }
}

static BOOL J_Consume(JsonCursor *c, char expected) {
    J_SkipWs(c);
    if (c->p < c->end && *c->p == expected) {
        c->p++;
        return TRUE;
    }
    return FALSE;
}

static int J_HexVal(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static BOOL J_ReadHex4(JsonCursor *c, uint32_t *out) {
    if (c->end - c->p < 4) return FALSE;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = J_HexVal(c->p[i]);
        if (h < 0) return FALSE;
        v = (v << 4) | (uint32_t)h;
    }
    c->p += 4;
    *out = v;
    return TRUE;
}

static void Buf_AppendUtf8Codepoint(ByteBuf *b, uint32_t cp) {
    if (cp <= 0x7F) {
        Buf_AppendChar(b, (char)cp);
    } else if (cp <= 0x7FF) {
        char s[2] = { (char)(0xC0 | (cp >> 6)), (char)(0x80 | (cp & 0x3F)) };
        Buf_AppendMem(b, s, 2);
    } else if (cp <= 0xFFFF) {
        char s[3] = { (char)(0xE0 | (cp >> 12)), (char)(0x80 | ((cp >> 6) & 0x3F)), (char)(0x80 | (cp & 0x3F)) };
        Buf_AppendMem(b, s, 3);
    } else if (cp <= 0x10FFFF) {
        char s[4] = {
            (char)(0xF0 | (cp >> 18)),
            (char)(0x80 | ((cp >> 12) & 0x3F)),
            (char)(0x80 | ((cp >> 6) & 0x3F)),
            (char)(0x80 | (cp & 0x3F))
        };
        Buf_AppendMem(b, s, 4);
    }
}

static BOOL J_ReadStringUtf8(JsonCursor *c, char **outStr, size_t *outLen) {
    if (!J_Consume(c, '"')) return FALSE;
    ByteBuf b = {0};
    while (c->p < c->end) {
        char ch = *c->p++;
        if (ch == '"') {
            if (!b.data) {
                b.data = (char *)Lsn_Alloc(1);
                if (b.data) b.data[0] = '\0';
            }
            if (b.oom || !b.data) { Lsn_Free(b.data); return FALSE; }
            *outStr = b.data;
            if (outLen) *outLen = b.len;
            return TRUE;
        }
        if (ch == '\\') {
            if (c->p >= c->end) { Lsn_Free(b.data); return FALSE; }
            char esc = *c->p++;
            switch (esc) {
                case '"':  Buf_AppendChar(&b, '"');  break;
                case '\\': Buf_AppendChar(&b, '\\'); break;
                case '/':  Buf_AppendChar(&b, '/');  break;
                case 'b':  Buf_AppendChar(&b, '\b'); break;
                case 'f':  Buf_AppendChar(&b, '\f'); break;
                case 'n':  Buf_AppendChar(&b, '\n'); break;
                case 'r':  Buf_AppendChar(&b, '\r'); break;
                case 't':  Buf_AppendChar(&b, '\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!J_ReadHex4(c, &cp)) { Lsn_Free(b.data); return FALSE; }
                    if (cp >= 0xD800 && cp <= 0xDBFF && c->end - c->p >= 6 &&
                        c->p[0] == '\\' && c->p[1] == 'u') {
                        const char *saved = c->p;
                        c->p += 2;
                        uint32_t low = 0;
                        if (J_ReadHex4(c, &low) && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        } else {
                            c->p = saved;
                        }
                    }
                    Buf_AppendUtf8Codepoint(&b, cp);
                    break;
                }
                default:
                    Buf_AppendChar(&b, esc);
                    break;
            }
        } else {
            Buf_AppendChar(&b, ch);
        }
    }
    Lsn_Free(b.data);
    return FALSE;
}

static BOOL J_ReadInt(JsonCursor *c, int64_t *out) {
    J_SkipWs(c);
    if (c->p >= c->end) return FALSE;
    BOOL neg = FALSE;
    if (*c->p == '-') { neg = TRUE; c->p++; }
    if (c->p >= c->end || *c->p < '0' || *c->p > '9') return FALSE;
    int64_t v = 0;
    while (c->p < c->end && *c->p >= '0' && *c->p <= '9') {
        v = v * 10 + (*c->p - '0');
        c->p++;
    }
    /* Skip optional decimal fraction if hand-edited */
    if (c->p < c->end && *c->p == '.') {
        c->p++;
        while (c->p < c->end && *c->p >= '0' && *c->p <= '9') c->p++;
    }
    *out = neg ? -v : v;
    return TRUE;
}

static BOOL J_ReadBool(JsonCursor *c, BOOL *out) {
    J_SkipWs(c);
    if (c->end - c->p >= 4 && c->p[0]=='t' && c->p[1]=='r' && c->p[2]=='u' && c->p[3]=='e') {
        c->p += 4; *out = TRUE; return TRUE;
    }
    if (c->end - c->p >= 5 && c->p[0]=='f' && c->p[1]=='a' && c->p[2]=='l' && c->p[3]=='s' && c->p[4]=='e') {
        c->p += 5; *out = FALSE; return TRUE;
    }
    return FALSE;
}

static BOOL J_SkipValue(JsonCursor *c);

static BOOL J_SkipObjectOrArray(JsonCursor *c, char openCh, char closeCh) {
    if (!J_Consume(c, openCh)) return FALSE;
    if (J_Consume(c, closeCh)) return TRUE;
    for (;;) {
        if (openCh == '{') {
            char *k = NULL;
            if (!J_ReadStringUtf8(c, &k, NULL)) return FALSE;
            Lsn_Free(k);
            if (!J_Consume(c, ':')) return FALSE;
        }
        if (!J_SkipValue(c)) return FALSE;
        if (J_Consume(c, closeCh)) return TRUE;
        if (!J_Consume(c, ',')) return FALSE;
    }
}

static BOOL J_SkipValue(JsonCursor *c) {
    J_SkipWs(c);
    if (c->p >= c->end) return FALSE;
    char ch = *c->p;
    if (ch == '"') {
        char *s = NULL;
        if (!J_ReadStringUtf8(c, &s, NULL)) return FALSE;
        Lsn_Free(s);
        return TRUE;
    }
    if (ch == '{') return J_SkipObjectOrArray(c, '{', '}');
    if (ch == '[') return J_SkipObjectOrArray(c, '[', ']');
    if (ch == 't' || ch == 'f') { BOOL b; return J_ReadBool(c, &b); }
    if (ch == 'n' && c->end - c->p >= 4 && c->p[1]=='u' && c->p[2]=='l' && c->p[3]=='l') {
        c->p += 4; return TRUE;
    }
    int64_t n;
    return J_ReadInt(c, &n);
}

static BOOL J_StrEq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return FALSE;
        a++; b++;
    }
    return *a == *b;
}

static COLORREF ParseHexColor(const char *s, COLORREF fallback) {
    if (!s) return fallback;
    if (*s == '#') s++;
    int d[6];
    for (int i = 0; i < 6; i++) {
        if (!s[i]) return fallback;
        d[i] = J_HexVal(s[i]);
        if (d[i] < 0) return fallback;
    }
    return RGB((d[0] << 4) | d[1], (d[2] << 4) | d[3], (d[4] << 4) | d[5]);
}

static wchar_t *Utf8ToWide(const char *u8, size_t u8Len, size_t *outWLen) {
    if (!u8 || u8Len == 0) {
        wchar_t *empty = (wchar_t *)Lsn_Alloc(sizeof(wchar_t));
        if (empty) empty[0] = L'\0';
        if (outWLen) *outWLen = 0;
        return empty;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0, u8, (int)u8Len, NULL, 0);
    if (wlen <= 0) {
        wchar_t *empty = (wchar_t *)Lsn_Alloc(sizeof(wchar_t));
        if (empty) empty[0] = L'\0';
        if (outWLen) *outWLen = 0;
        return empty;
    }
    wchar_t *ws = (wchar_t *)Lsn_Alloc(((size_t)wlen + 1) * sizeof(wchar_t));
    if (!ws) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, u8, (int)u8Len, ws, wlen);
    ws[wlen] = L'\0';
    if (outWLen) *outWLen = (size_t)wlen;
    return ws;
}

BOOL Storage_ParseNotesFromUtf8(const char *json, size_t len,
                                BOOL (*onNote)(uint32_t id, int x, int y, int w, int h,
                                               COLORREF bg, BOOL formatted, LsnPinMode pinMode,
                                               const wchar_t *text, size_t textLen, void *ctx),
                                void *ctx)
{
    if (!json || len == 0 || !onNote) return FALSE;

    /* Skip optional UTF-8 BOM */
    if (len >= 3 && (unsigned char)json[0] == 0xEF &&
        (unsigned char)json[1] == 0xBB && (unsigned char)json[2] == 0xBF) {
        json += 3;
        len -= 3;
    }

    JsonCursor c = { json, json + len };
    if (!J_Consume(&c, '{')) return FALSE;
    if (J_Consume(&c, '}')) return TRUE;

    for (;;) {
        char *key = NULL;
        if (!J_ReadStringUtf8(&c, &key, NULL)) return FALSE;
        if (!J_Consume(&c, ':')) { Lsn_Free(key); return FALSE; }

        if (J_StrEq(key, "notes")) {
            Lsn_Free(key);
            if (!J_Consume(&c, '[')) return FALSE;
            if (!J_Consume(&c, ']')) {
                for (;;) {
                    if (!J_Consume(&c, '{')) return FALSE;
                    uint32_t id = 0;
                    int x = 120, y = 120, w = LSN_DEFAULT_W, h = LSN_DEFAULT_H;
                    COLORREF bg = g_lsnPresets[0].bg;
                    BOOL formatted = FALSE;
                    BOOL hasPinned = FALSE;
                    BOOL pinned = TRUE;
                    BOOL alwaysOnTop = FALSE;
                    char *textU8 = NULL;
                    size_t textU8Len = 0;

                    if (!J_Consume(&c, '}')) {
                        for (;;) {
                            char *nk = NULL;
                            if (!J_ReadStringUtf8(&c, &nk, NULL)) { Lsn_Free(textU8); return FALSE; }
                            if (!J_Consume(&c, ':')) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }

                            if (J_StrEq(nk, "id")) {
                                int64_t v = 0;
                                if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                id = (uint32_t)(v > 0 ? v : 0);
                            } else if (J_StrEq(nk, "x")) {
                                int64_t v = 0;
                                if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                x = (int)v;
                            } else if (J_StrEq(nk, "y")) {
                                int64_t v = 0;
                                if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                y = (int)v;
                            } else if (J_StrEq(nk, "w")) {
                                int64_t v = 0;
                                if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                w = (int)v;
                            } else if (J_StrEq(nk, "h")) {
                                int64_t v = 0;
                                if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                h = (int)v;
                            } else if (J_StrEq(nk, "color")) {
                                J_SkipWs(&c);
                                if (c.p < c.end && *c.p == '"') {
                                    char *colStr = NULL;
                                    if (!J_ReadStringUtf8(&c, &colStr, NULL)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                    bg = ParseHexColor(colStr, g_lsnPresets[0].bg);
                                    Lsn_Free(colStr);
                                } else {
                                    int64_t v = 0;
                                    if (!J_ReadInt(&c, &v)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                    bg = (COLORREF)(v & 0x00FFFFFF);
                                }
                            } else if (J_StrEq(nk, "formatted")) {
                                if (!J_ReadBool(&c, &formatted)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                            } else if (J_StrEq(nk, "pinned")) {
                                if (!J_ReadBool(&c, &pinned)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                                hasPinned = TRUE;
                            } else if (J_StrEq(nk, "topmost")) {
                                if (!J_ReadBool(&c, &alwaysOnTop)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                            } else if (J_StrEq(nk, "text")) {
                                Lsn_Free(textU8);
                                textU8 = NULL;
                                textU8Len = 0;
                                if (!J_ReadStringUtf8(&c, &textU8, &textU8Len)) { Lsn_Free(nk); return FALSE; }
                            } else {
                                if (!J_SkipValue(&c)) { Lsn_Free(nk); Lsn_Free(textU8); return FALSE; }
                            }

                            Lsn_Free(nk);
                            if (J_Consume(&c, '}')) break;
                            if (!J_Consume(&c, ',')) { Lsn_Free(textU8); return FALSE; }
                        }
                    }

                    size_t wlen = 0;
                    wchar_t *wtext = Utf8ToWide(textU8, textU8Len, &wlen);
                    Lsn_Free(textU8);
                    if (!wtext) return FALSE;
                    LsnPinMode pinMode = PIN_DESKTOP;
                    if (alwaysOnTop) {
                        pinMode = PIN_TOPMOST;
                    } else if (hasPinned) {
                        pinMode = pinned ? PIN_DESKTOP : PIN_NONE;
                    }
                    BOOL keepGoing = onNote(id, x, y, w, h, bg, formatted, pinMode, wtext, wlen, ctx);
                    Lsn_Free(wtext);
                    if (!keepGoing) return TRUE;

                    if (J_Consume(&c, ']')) break;
                    if (!J_Consume(&c, ',')) return FALSE;
                }
            }
        } else {
            Lsn_Free(key);
            if (!J_SkipValue(&c)) return FALSE;
        }

        if (J_Consume(&c, '}')) return TRUE;
        if (!J_Consume(&c, ',')) return FALSE;
    }
}

/* ---------------- File I/O & Atomic Persistence ---------------- */
static BOOL FileExistsW(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

void Storage_InitPaths(void) {
    wchar_t exePath[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    wchar_t *lastSlash = NULL;
    for (wchar_t *p = exePath; *p; p++) {
        if (*p == L'\\' || *p == L'/') lastSlash = p;
    }
    if (lastSlash) *lastSlash = L'\0';

    /* Portable mode if "portable" marker or "notes.json" sits beside LSN.exe */
    wchar_t marker[MAX_PATH] = {0};
    wchar_t localJson[MAX_PATH] = {0};
    wsprintfW(marker, L"%s\\portable", exePath);
    wsprintfW(localJson, L"%s\\notes.json", exePath);

    if (FileExistsW(marker) || FileExistsW(localJson)) {
        g_app.portableMode = TRUE;
        lstrcpynW(g_app.dataDir, exePath, MAX_PATH);
        lstrcpynW(g_app.dataFile, localJson, MAX_PATH);
        return;
    }

    g_app.portableMode = FALSE;
    wchar_t appData[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, appData))) {
        wsprintfW(g_app.dataDir, L"%s\\LSN", appData);
    } else {
        lstrcpynW(g_app.dataDir, exePath, MAX_PATH);
    }
    CreateDirectoryW(g_app.dataDir, NULL);
    wsprintfW(g_app.dataFile, L"%s\\notes.json", g_app.dataDir);
}

BOOL Storage_SaveAll(void) {
    if (!g_app.dataFile[0]) Storage_InitPaths();

    /* Sync live edit text & latest coordinates from every note */
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (n->hwnd && IsWindow(n->hwnd)) {
            if (!n->formattedMode && n->hwndEdit) {
                Note_SyncFromEdit(n);
            }
            RECT rc;
            if (GetWindowRect(n->hwnd, &rc) && !IsIconic(n->hwnd)) {
                n->x = rc.left;
                n->y = rc.top;
                n->w = rc.right - rc.left;
                n->h = rc.bottom - rc.top;
            }
        }
    }

    size_t len = 0;
    char *json = Storage_SerializeNotesToUtf8(g_app.notes, &len);
    if (!json) return FALSE;

    CreateDirectoryW(g_app.dataDir, NULL);

    wchar_t tmpFile[MAX_PATH] = {0};
    wsprintfW(tmpFile, L"%s.tmp", g_app.dataFile);

    HANDLE hf = CreateFileW(tmpFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        Lsn_Free(json);
        return FALSE;
    }

    BOOL ok = TRUE;
    size_t writtenTotal = 0;
    while (writtenTotal < len) {
        DWORD chunk = (len - writtenTotal > 65536) ? 65536 : (DWORD)(len - writtenTotal);
        DWORD written = 0;
        if (!WriteFile(hf, json + writtenTotal, chunk, &written, NULL) || written != chunk) {
            ok = FALSE;
            break;
        }
        writtenTotal += written;
    }
    if (ok) FlushFileBuffers(hf);
    CloseHandle(hf);
    Lsn_Free(json);

    if (!ok) {
        DeleteFileW(tmpFile);
        return FALSE;
    }

    if (!MoveFileExW(tmpFile, g_app.dataFile, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        /* Fallback copy if MoveFileExW fails on unusual filesystems */
        BOOL copied = CopyFileW(tmpFile, g_app.dataFile, FALSE);
        DeleteFileW(tmpFile);
        if (!copied) return FALSE;
    }

    g_app.dirty = FALSE;
    return TRUE;
}

typedef struct LoadCtx {
    int count;
} LoadCtx;

static BOOL OnLoadedNote(uint32_t id, int x, int y, int w, int h,
                         COLORREF bg, BOOL formatted, LsnPinMode pinMode,
                         const wchar_t *text, size_t textLen, void *ctx)
{
    (void)textLen;
    LoadCtx *lc = (LoadCtx *)ctx;
    if (w < LSN_MIN_W) w = LSN_MIN_W;
    if (h < LSN_MIN_H) h = LSN_MIN_H;
    RECT rc = { x, y, x + w, y + h };
    Note_ClampRectToMonitors(&rc);
    if (Note_Create(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                    bg, formatted, pinMode, text, id)) {
        lc->count++;
    }
    return TRUE;
}

BOOL Storage_LoadAll(void) {
    if (!g_app.dataFile[0]) Storage_InitPaths();

    HANDLE hf = CreateFileW(g_app.dataFile, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        return FALSE;
    }

    LARGE_INTEGER fsz = {0};
    if (!GetFileSizeEx(hf, &fsz) || fsz.QuadPart <= 0 || fsz.QuadPart > (16LL * 1024 * 1024)) {
        CloseHandle(hf);
        return FALSE;
    }

    size_t len = (size_t)fsz.QuadPart;
    char *buf = (char *)Lsn_Alloc(len + 1);
    if (!buf) {
        CloseHandle(hf);
        return FALSE;
    }

    size_t readTotal = 0;
    BOOL ok = TRUE;
    while (readTotal < len) {
        DWORD chunk = (len - readTotal > 65536) ? 65536 : (DWORD)(len - readTotal);
        DWORD got = 0;
        if (!ReadFile(hf, buf + readTotal, chunk, &got, NULL) || got == 0) {
            ok = FALSE;
            break;
        }
        readTotal += got;
    }
    CloseHandle(hf);

    if (!ok) {
        Lsn_Free(buf);
        return FALSE;
    }
    buf[readTotal] = '\0';

    LoadCtx lc = {0};
    BOOL parsed = Storage_ParseNotesFromUtf8(buf, readTotal, OnLoadedNote, &lc);
    Lsn_Free(buf);
    return parsed && lc.count > 0;
}

void Storage_ScheduleSave(void) {
    g_app.dirty = TRUE;
    if (g_app.hwndCtrl) {
        SetTimer(g_app.hwndCtrl, TIMER_AUTOSAVE, 400, NULL);
    }
}

void Storage_FlushIfDirty(void) {
    if (g_app.hwndCtrl) {
        KillTimer(g_app.hwndCtrl, TIMER_AUTOSAVE);
    }
    if (g_app.dirty) {
        Storage_SaveAll();
    }
}

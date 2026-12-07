#include "../src/lsn.h"
#include <stdio.h>
#include <string.h>

LsnApp g_app = {0};

static int g_testsRun = 0;
static int g_testsFailed = 0;

#define CHECK(cond, msg) do { \
    g_testsRun++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_testsFailed++; \
    } \
} while (0)

/* ---------------- 1. Theme & Contrast Tests ---------------- */
static void Test_ThemeContrast(void) {
    LsnTheme light, dark, black, white;
    Lsn_ComputeTheme(g_lsnPresets[0].bg, &light); /* Sunbeam Yellow */
    CHECK(!light.isDark, "Sunbeam Yellow must be light theme");
    CHECK(light.text == RGB(30, 32, 36), "Light theme should use dark ink");
    CHECK(light.headerBg != light.bg, "Header should be subtly distinct from body");

    Lsn_ComputeTheme(g_lsnPresets[7].bg, &dark);  /* Midnight Slate */
    CHECK(dark.isDark, "Midnight Slate must be dark theme");
    CHECK(dark.text == RGB(236, 239, 244), "Dark theme should use crisp light ink");

    Lsn_ComputeTheme(RGB(0, 0, 0), &black);
    CHECK(black.isDark, "Pure black must be dark theme");
    Lsn_ComputeTheme(RGB(255, 255, 255), &white);
    CHECK(!white.isDark, "Pure white must be light theme");
}

/* ---------------- 2. JSON Serialization & Parsing Round-Trip Tests ---------------- */
typedef struct ParsedNote {
    uint32_t   id;
    int        x, y, w, h;
    COLORREF   bg;
    BOOL       formatted;
    LsnPinMode pinMode;
    wchar_t   *text;
} ParsedNote;

typedef struct ParseCap {
    ParsedNote items[8];
    int        count;
} ParseCap;

static BOOL CaptureNote(uint32_t id, int x, int y, int w, int h,
                        COLORREF bg, BOOL formatted, LsnPinMode pinMode,
                        const wchar_t *text, size_t textLen, void *ctx)
{
    ParseCap *cap = (ParseCap *)ctx;
    if (cap->count >= 8) return FALSE;
    ParsedNote *p = &cap->items[cap->count++];
    p->id = id; p->x = x; p->y = y; p->w = w; p->h = h;
    p->bg = bg; p->formatted = formatted; p->pinMode = pinMode;
    p->text = Lsn_WcsDup(text, textLen);
    return TRUE;
}

static void Test_JsonRoundTrip(void) {
    LsnNote n1 = {0}, n2 = {0}, n3 = {0};
    n1.id = 42; n1.x = -350; n1.y = 120; n1.w = 310; n1.h = 280;
    n1.bgColor = RGB(0x1A, 0x2B, 0x3C);
    n1.formattedMode = TRUE;
    n1.pinMode = PIN_DESKTOP;
    const wchar_t *t1 = L"# T\x00EDtulo \x65E5\x672C\x8A9E \xD83D\xDCDD\r\n\"Quoted\" & \\slash\\\tTabbed\r\n- [ ] Item 1";
    Lsn_SetNoteText(&n1, t1, (size_t)lstrlenW(t1));

    n2.id = 43; n2.x = 500; n2.y = 40; n2.w = 270; n2.h = 260;
    n2.bgColor = g_lsnPresets[0].bg;
    n2.formattedMode = FALSE;
    n2.pinMode = PIN_TOPMOST;
    Lsn_SetNoteText(&n2, L"", 0);

    n3.id = 44; n3.x = 100; n3.y = 200; n3.w = 250; n3.h = 220;
    n3.bgColor = g_lsnPresets[2].bg;
    n3.formattedMode = FALSE;
    n3.pinMode = PIN_NONE;
    Lsn_SetNoteText(&n3, L"Unpinned", 8);

    n1.next = &n2;
    n2.next = &n3;

    size_t jsonLen = 0;
    char *json = Storage_SerializeNotesToUtf8(&n1, &jsonLen);
    CHECK(json != NULL && jsonLen > 20, "JSON serialization succeeded");

    ParseCap cap = {0};
    BOOL ok = Storage_ParseNotesFromUtf8(json, jsonLen, CaptureNote, &cap);
    CHECK(ok, "JSON deserialization succeeded");
    CHECK(cap.count == 3, "Parsed exactly 3 notes");

    if (cap.count == 3) {
        CHECK(cap.items[0].id == 42, "Note 1 id preserved");
        CHECK(cap.items[0].x == -350 && cap.items[0].y == 120, "Negative multi-monitor coords preserved");
        CHECK(cap.items[0].w == 310 && cap.items[0].h == 280, "Note 1 size preserved");
        CHECK(cap.items[0].bg == RGB(0x1A, 0x2B, 0x3C), "Custom RGB hex color preserved");
        CHECK(cap.items[0].formatted == TRUE && cap.items[0].pinMode == PIN_DESKTOP, "Note 1 PIN_DESKTOP preserved");
        CHECK(lstrcmpW(cap.items[0].text, t1) == 0, "Unicode + emoji + escapes exact round-trip");

        CHECK(cap.items[1].id == 43, "Note 2 id preserved");
        CHECK(cap.items[1].bg == g_lsnPresets[0].bg, "Preset color preserved");
        CHECK(cap.items[1].formatted == FALSE && cap.items[1].pinMode == PIN_TOPMOST, "Note 2 PIN_TOPMOST preserved");
        CHECK(cap.items[1].text[0] == L'\0', "Empty note text preserved");

        CHECK(cap.items[2].id == 44 && cap.items[2].pinMode == PIN_NONE, "Note 3 PIN_NONE preserved");
    }

    for (int i = 0; i < cap.count; i++) Lsn_Free(cap.items[i].text);
    Lsn_Free(json);
    Lsn_Free(n1.text);
    Lsn_Free(n2.text);
    Lsn_Free(n3.text);

    /* Malformed JSON must fail cleanly */
    ParseCap bad = {0};
    const char *broken = "{\"version\":1, \"notes\":[{\"id\":1, \"text\":\"unterminated";
    CHECK(!Storage_ParseNotesFromUtf8(broken, strlen(broken), CaptureNote, &bad),
          "Malformed JSON cleanly rejected");
    for (int i = 0; i < bad.count; i++) Lsn_Free(bad.items[i].text);

    /* UTF-8 BOM + JSON \uXXXX surrogate pair test */
    const char *bomJson = "\xEF\xBB\xBF{\"version\":1,\"notes\":[{\"id\":7,\"x\":10,\"y\":20,\"w\":200,\"h\":200,\"color\":\"#FFF7B1\",\"formatted\":true,\"topmost\":false,\"text\":\"\\uD83D\\uDE80 Go\"}]}";
    ParseCap bomCap = {0};
    CHECK(Storage_ParseNotesFromUtf8(bomJson, strlen(bomJson), CaptureNote, &bomCap),
          "BOM + \\uXXXX surrogate pair JSON parsed");
    CHECK(bomCap.count == 1 && lstrcmpW(bomCap.items[0].text, L"\xD83D\xDE80 Go") == 0,
          "Surrogate pair decoded accurately to UTF-16");
    CHECK(bomCap.count == 1 && bomCap.items[0].pinMode == PIN_DESKTOP,
          "Legacy JSON without 'pinned' defaults to PIN_DESKTOP");
    for (int i = 0; i < bomCap.count; i++) Lsn_Free(bomCap.items[i].text);
}

/* ---------------- 3. Markdown Renderer & Interactive Checkbox / Link Tests ---------------- */
static void Test_MarkdownRenderAndInteractive(void) {
    LsnNote note = {0};
    note.dpi = 96;
    note.bgColor = g_lsnPresets[0].bg;
    note.formattedMode = TRUE;

    const wchar_t *md =
        L"# Project Plan\r\n"
        L"## Details\r\n"
        L"### Subheader\r\n"
        L"Paragraph with **bold**, *italic*, ***both***, ~~old~~, `code_val`, and snake_case_var.\r\n"
        L"- [ ] First task\r\n"
        L"- [x] Completed task\r\n"
        L"- Bullet item\r\n"
        L"  - Nested bullet\r\n"
        L"1. Ordered item\r\n"
        L"> Blockquote line\r\n"
        L"---\r\n"
        L"Visit [Example](https://example.com/docs) today.\r\n"
        L"```\r\n"
        L"int main(void) { return 0; }\r\n"
        L"```";
    Lsn_SetNoteText(&note, md, (size_t)lstrlenW(md));

    HDC screenDc = GetDC(NULL);
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP bmp = CreateCompatibleBitmap(screenDc, 320, 600);
    HBITMAP oldBmp = (HBITMAP)SelectObject(memDc, bmp);

    LsnTheme th;
    Lsn_ComputeTheme(note.bgColor, &th);
    RECT body = { 0, 30, 320, 600 };

    Markdown_Render(memDc, &note, &th, &body);

    CHECK(note.contentHeight > 120, "Rendered Markdown produced non-trivial layout height");

    int chkCount = 0, linkCount = 0;
    size_t chk0Off = 0, chk1Off = 0;
    size_t linkOff = 0, linkLen = 0;
    for (int i = 0; i < note.hitCount; i++) {
        if (note.hits[i].kind == HIT_CHECKBOX) {
            if (chkCount == 0) chk0Off = note.hits[i].textOffset;
            if (chkCount == 1) chk1Off = note.hits[i].textOffset;
            chkCount++;
            CHECK(note.hits[i].rc.right > note.hits[i].rc.left &&
                  note.hits[i].rc.bottom > note.hits[i].rc.top,
                  "Checkbox hit rect is non-empty");
        } else if (note.hits[i].kind == HIT_LINK) {
            linkOff = note.hits[i].textOffset;
            linkLen = note.hits[i].textLen;
            linkCount++;
        }
    }

    CHECK(chkCount == 2, "Found exactly 2 interactive checkboxes");
    CHECK(linkCount == 1, "Found exactly 1 interactive link");

    if (linkCount == 1) {
        wchar_t *url = Lsn_WcsDup(note.text + linkOff, linkLen);
        CHECK(lstrcmpW(url, L"https://example.com/docs") == 0, "Link target URL slice matches exact URL");
        Lsn_Free(url);
    }

    if (chkCount == 2) {
        CHECK(note.text[chk0Off] == L' ', "First checkbox initially unchecked");
        CHECK(note.text[chk1Off] == L'x', "Second checkbox initially checked");
        CHECK(Markdown_ToggleCheckboxAt(&note, chk0Off), "Toggle checkbox 0 -> checked");
        CHECK(note.text[chk0Off] == L'x', "Checkbox 0 flipped to 'x'");
        CHECK(Markdown_ToggleCheckboxAt(&note, chk0Off), "Toggle checkbox 0 -> unchecked");
        CHECK(note.text[chk0Off] == L' ', "Checkbox 0 flipped back to ' '");
        CHECK(Markdown_ToggleCheckboxAt(&note, chk1Off), "Toggle checkbox 1 -> unchecked");
        CHECK(note.text[chk1Off] == L' ', "Checkbox 1 flipped to ' '");
    }

    SelectObject(memDc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDc);
    ReleaseDC(NULL, screenDc);
    Lsn_Free(note.hits);
    Lsn_Free(note.text);
}

/* ---------------- 4. Live Win32 Window & Atomic File Persistence Tests ---------------- */
static void Test_WindowAndFilePersistence(void) {
    g_app.hInst = GetModuleHandleW(NULL);
    g_app.nextNoteId = 1;
    CHECK(Note_RegisterClasses(g_app.hInst), "Registered note and color popup classes");

    /* Redirect storage to isolated temp directory */
    wchar_t tmpDir[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, tmpDir);
    wsprintfW(g_app.dataDir, L"%sLSN_UnitTest_%lu", tmpDir, (unsigned long)GetCurrentProcessId());
    CreateDirectoryW(g_app.dataDir, NULL);
    wsprintfW(g_app.dataFile, L"%s\\notes.json", g_app.dataDir);

    LsnNote *n1 = Note_Create(100, 110, 280, 240, g_lsnPresets[1].bg, FALSE, PIN_DESKTOP, L"", 0);
    LsnNote *n2 = Note_Create(420, 150, 260, 220, g_lsnPresets[7].bg, TRUE, PIN_TOPMOST, L"# Dark Note", 0);
    CHECK(n1 != NULL && n2 != NULL, "Created two live Win32 sticky note windows");
    CHECK(Note_Count() == 2, "Active note count is 2");

    if (n1 && n2) {
        /* Verify Win32 styles for desktop persistence & zero taskbar clutter */
        LONG_PTR ex1 = GetWindowLongPtrW(n1->hwnd, GWL_EXSTYLE);
        LONG_PTR st1 = GetWindowLongPtrW(n1->hwnd, GWL_STYLE);
        CHECK((ex1 & WS_EX_TOOLWINDOW) != 0, "Note has WS_EX_TOOLWINDOW (off taskbar)");
        CHECK((st1 & WS_MINIMIZEBOX) == 0, "Note omits WS_MINIMIZEBOX");

        /* Send SC_MINIMIZE (like Win+M) and verify pinned note refuses to minimize */
        SendMessageW(n1->hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        CHECK(!IsIconic(n1->hwnd), "Desktop-pinned note resists SC_MINIMIZE (Win+M immunity)");

        /* Toggle pin off and back on */
        Note_SetPinMode(n1, PIN_NONE, FALSE);
        CHECK(n1->pinMode == PIN_NONE, "Unpinned note state updated");
        Note_SetPinMode(n1, PIN_DESKTOP, FALSE);
        CHECK(n1->pinMode == PIN_DESKTOP, "Re-pinned note to desktop");

        /* Edit text in Syntax Mode and toggle to Formatted Mode */
        SetWindowTextW(n1->hwndEdit, L"# Updated\r\n- [ ] Save test");
        Note_SetMode(n1, TRUE, FALSE);
        CHECK(n1->formattedMode == TRUE, "Toggled note 1 to Formatted Mode");
        CHECK(lstrcmpW(n1->text, L"# Updated\r\n- [ ] Save test") == 0, "Edit control text synced on mode switch");

        /* Change color dynamically */
        Note_SetColor(n1, g_lsnPresets[2].bg, FALSE);
        CHECK(n1->bgColor == g_lsnPresets[2].bg, "Color updated");

        /* Save atomically to disk */
        CHECK(Storage_SaveAll(), "Atomic Storage_SaveAll succeeded");
    }

    /* Destroy all in-memory notes and reload from disk */
    while (g_app.notes) Note_Destroy(g_app.notes, FALSE);
    CHECK(Note_Count() == 0, "All notes destroyed cleanly");

    CHECK(Storage_LoadAll(), "Storage_LoadAll restored session from disk");
    CHECK(Note_Count() == 2, "Restored exact count of 2 notes");

    BOOL foundUpdated = FALSE, foundDark = FALSE;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (lstrcmpW(n->text, L"# Updated\r\n- [ ] Save test") == 0) {
            foundUpdated = (n->bgColor == g_lsnPresets[2].bg && n->formattedMode == TRUE && n->pinMode == PIN_DESKTOP);
        } else if (lstrcmpW(n->text, L"# Dark Note") == 0) {
            foundDark = (n->bgColor == g_lsnPresets[7].bg && n->formattedMode == TRUE && n->pinMode == PIN_TOPMOST);
        }
    }
    CHECK(foundUpdated, "Restored note 1 with exact text, color, mode, and PIN_DESKTOP state");
    CHECK(foundDark, "Restored note 2 with exact dark theme, text, and PIN_TOPMOST state");

    while (g_app.notes) Note_Destroy(g_app.notes, FALSE);
    DeleteFileW(g_app.dataFile);
    RemoveDirectoryW(g_app.dataDir);
}

int wmain(void) {
    Test_ThemeContrast();
    Test_JsonRoundTrip();
    Test_MarkdownRenderAndInteractive();
    Test_WindowAndFilePersistence();

    printf("LSN test suite complete: %d checks, %d failed.\n", g_testsRun, g_testsFailed);
    return g_testsFailed == 0 ? 0 : 1;
}

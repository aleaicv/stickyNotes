#ifndef LSN_H
#define LSN_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdint.h>
#include <stddef.h>

/* Application identity */
#define LSN_APP_NAME        L"LSN"
#define LSN_APP_TITLE       L"LSN - Lightweight Sticky Notes"
#define LSN_VERSION_STR     L"1.0.0"
#define LSN_MUTEX_NAME      L"Local\\LSN_LightweightStickyNotes_SingleInstance_v1"
#define LSN_CTRL_CLASS      L"LSN_ControllerWindow_v1"
#define LSN_NOTE_CLASS      L"LSN_StickyNoteWindow_v1"
#define LSN_COLORPOP_CLASS  L"LSN_ColorPopupWindow_v1"

/* Resource IDs */
#define IDI_LSN             101

/* Custom messages */
#define WM_APP_TRAY         (WM_APP + 1)
#define WM_APP_SYNC_DESKTOP (WM_APP + 2)
#define WM_APP_ACTIVATE_ALL (WM_APP + 3)
#define WM_APP_NEW_NOTE     (WM_APP + 4)

/* Timer IDs */
#define TIMER_AUTOSAVE          1
#define TIMER_DESKTOP_RECHECK   2

/* Menu / command IDs */
#define IDM_TRAY_NEW            1001
#define IDM_TRAY_SHOW_ALL       1002
#define IDM_TRAY_STARTUP        1003
#define IDM_TRAY_OPEN_DATA      1004
#define IDM_TRAY_ABOUT          1005
#define IDM_TRAY_EXIT           1006

#define IDM_NOTE_NEW            2001
#define IDM_NOTE_TOGGLE_MODE    2002
#define IDM_NOTE_PIN_DESKTOP    2003
#define IDM_NOTE_PIN_TOPMOST    2004
#define IDM_NOTE_PIN_NONE       2005
#define IDM_NOTE_COLOR_CUSTOM   2006
#define IDM_NOTE_DELETE         2007
#define IDM_NOTE_COLOR_BASE     2100

/* Geometry defaults (96 DPI logical pixels) */
#define LSN_DEFAULT_W           270
#define LSN_DEFAULT_H           260
#define LSN_MIN_W               180
#define LSN_MIN_H               140
#define LSN_HEADER_H            30
#define LSN_RESIZE_BORDER       6
#define LSN_BODY_PAD_X          12
#define LSN_BODY_PAD_Y          10

/* Header button indices */
#define BTN_NONE                (-1)
#define BTN_ADD                 0
#define BTN_PIN                 1
#define BTN_COLOR               2
#define BTN_MODE                3
#define BTN_CLOSE               4
#define BTN_COUNT               5

/* Per-note pin modes */
typedef enum LsnPinMode {
    PIN_NONE    = 0,  /* Regular unpinned window */
    PIN_DESKTOP = 1,  /* Pinned to desktop layer (survives Win+D / Win+M / Show Desktop) */
    PIN_TOPMOST = 2   /* Always on top above all apps (also survives Win+D / Win+M) */
} LsnPinMode;

/* Preset palette */
#define LSN_PRESET_COUNT        8

typedef struct LsnColorPreset {
    const wchar_t *name;
    COLORREF       bg;
} LsnColorPreset;

extern const LsnColorPreset g_lsnPresets[LSN_PRESET_COUNT];

/* Derived theme colors from any arbitrary background COLORREF */
typedef struct LsnTheme {
    BOOL     isDark;
    COLORREF bg;
    COLORREF headerBg;
    COLORREF border;
    COLORREF text;
    COLORREF textMuted;
    COLORREF iconIdle;
    COLORREF iconHoverBg;
    COLORREF codeBg;
    COLORREF accent;
    COLORREF rule;
    COLORREF quoteBar;
    COLORREF dangerBg;
    COLORREF dangerFg;
} LsnTheme;

/* Interactive hit targets in Formatted Mode */
typedef enum LsnHitKind {
    HIT_CHECKBOX = 1,
    HIT_LINK     = 2
} LsnHitKind;

typedef struct LsnHitTarget {
    LsnHitKind kind;
    RECT       rc;          /* Client coordinates in the note window */
    size_t     textOffset;  /* Offset into note->text */
    size_t     textLen;     /* Length (1 for checkbox, URL length for link) */
} LsnHitTarget;

/* Sticky Note instance */
typedef struct LsnNote {
    uint32_t       id;
    HWND           hwnd;
    HWND           hwndEdit;
    HWND           hwndTip;
    int            x, y, w, h;
    COLORREF       bgColor;
    BOOL           formattedMode;
    LsnPinMode     pinMode;
    wchar_t       *text;
    size_t         textLen;
    int            scrollY;
    int            contentHeight;
    UINT           dpi;
    BOOL           mouseInside;
    int            hoverBtn;
    int            pressedBtn;
    BOOL           resizing;
    int            resizeEdge;
    POINT          resizeStartPt;
    RECT           resizeStartRc;
    BOOL           suppressEditNotify;
    HBRUSH         hbrBg;
    HFONT          hFontEdit;
    LsnHitTarget  *hits;
    int            hitCount;
    int            hitCap;
    int            hoverHit;
    struct LsnNote *next;
} LsnNote;

/* Global application state */
typedef struct LsnApp {
    HINSTANCE hInst;
    HWND      hwndCtrl;
    HICON     hIconSmall;
    HICON     hIconLarge;
    UINT      wmTaskbarCreated;
    LsnNote  *notes;
    uint32_t  nextNoteId;
    COLORREF  customColors[16];
    BOOL      syncingZOrder;
    BOOL      peekActive;
    BOOL      dirty;
    BOOL      quitting;
    BOOL      portableMode;
    wchar_t   dataDir[MAX_PATH];
    wchar_t   dataFile[MAX_PATH];
} LsnApp;

extern LsnApp g_app;

/* ---------------- Utility / DPI / Theme helpers (note.c / utils) ---------------- */
void     Lsn_ComputeTheme(COLORREF bg, LsnTheme *out);
COLORREF Lsn_BlendColor(COLORREF c1, COLORREF c2, int alpha255);
int      Lsn_ScaleDpi(int val, UINT dpi);
UINT     Lsn_GetWindowDpi(HWND hwnd);
void    *Lsn_Alloc(size_t bytes);
void    *Lsn_Realloc(void *ptr, size_t bytes);
void     Lsn_Free(void *ptr);
wchar_t *Lsn_WcsDup(const wchar_t *src, size_t len);
void     Lsn_SetNoteText(LsnNote *note, const wchar_t *text, size_t len);

/* ---------------- Desktop Persistence (desktop.c) ---------------- */
void     Desktop_Init(void);
void     Desktop_Shutdown(void);
HWND     Desktop_FindHostWindow(void);
BOOL     Desktop_IsShellWindow(HWND hwnd);
void     Desktop_ApplyPinOwner(LsnNote *note);
HWND     Desktop_GetAnchorInsertAfter(HWND excludeNote);
void     Desktop_SyncNotesZOrder(void);
void     Desktop_RequestSync(BOOL scheduleRecheck);
void     Desktop_ApplyDwmStyling(HWND hwnd, const LsnTheme *theme, BOOL excludeFromPeek);

/* ---------------- Sticky Note Window (note.c) ---------------- */
BOOL     Note_RegisterClasses(HINSTANCE hInst);
LsnNote *Note_Create(int x, int y, int w, int h, COLORREF bg, BOOL formatted,
                     LsnPinMode pinMode, const wchar_t *text, uint32_t forcedId);
void     Note_CreateNewCascaded(LsnNote *anchorNote);
void     Note_Destroy(LsnNote *note, BOOL saveSession);
void     Note_SetMode(LsnNote *note, BOOL formatted, BOOL saveSession);
void     Note_SetColor(LsnNote *note, COLORREF bg, BOOL saveSession);
void     Note_SetPinMode(LsnNote *note, LsnPinMode pinMode, BOOL saveSession);
void     Note_SyncFromEdit(LsnNote *note);
void     Note_BringAllToView(void);
BOOL     Note_IsNoteWindow(HWND hwnd);
int      Note_Count(void);
void     Note_ClampRectToMonitors(RECT *rc);

/* ---------------- Markdown Renderer (markdown.c) ---------------- */
void     Markdown_Render(HDC hdc, LsnNote *note, const LsnTheme *theme, const RECT *bodyRc);
BOOL     Markdown_ToggleCheckboxAt(LsnNote *note, size_t charOffset);
void     Markdown_OpenLink(const wchar_t *url, size_t len);
void     Markdown_ResetHits(LsnNote *note);

/* ---------------- Session Storage (storage.c) ---------------- */
void     Storage_InitPaths(void);
BOOL     Storage_SaveAll(void);
BOOL     Storage_LoadAll(void);
void     Storage_ScheduleSave(void);
void     Storage_FlushIfDirty(void);
char    *Storage_SerializeNotesToUtf8(const LsnNote *head, size_t *outLen);
BOOL     Storage_ParseNotesFromUtf8(const char *json, size_t len,
                                    BOOL (*onNote)(uint32_t id, int x, int y, int w, int h,
                                                   COLORREF bg, BOOL formatted, LsnPinMode pinMode,
                                                   const wchar_t *text, size_t textLen, void *ctx),
                                    void *ctx);

#endif /* LSN_H */

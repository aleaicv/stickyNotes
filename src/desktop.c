#include "lsn.h"

/* Dynamically resolved DWM functions (zero hard link overhead, safe on all Windows builds) */
typedef HRESULT (WINAPI *PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
typedef HRESULT (WINAPI *PFN_DwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);

#ifndef DWMWA_EXCLUDED_FROM_PEEK
#define DWMWA_EXCLUDED_FROM_PEEK        12
#endif
#ifndef DWMWA_CLOAKED
#define DWMWA_CLOAKED                   14
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE   20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE  33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR              34
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND                    2
#endif

static HMODULE                   s_hDwmApi = NULL;
static PFN_DwmSetWindowAttribute s_pDwmSetAttr = NULL;
static PFN_DwmGetWindowAttribute s_pDwmGetAttr = NULL;

static HWINEVENTHOOK s_hookForeground = NULL;
static HWINEVENTHOOK s_hookMinimize   = NULL;
static HWINEVENTHOOK s_hookDesktop    = NULL;
static volatile LONG s_syncPending    = 0;

static void Desktop_EnsureDwm(void) {
    if (!s_hDwmApi) {
        s_hDwmApi = LoadLibraryW(L"dwmapi.dll");
        if (s_hDwmApi) {
            s_pDwmSetAttr = (PFN_DwmSetWindowAttribute)(void *)GetProcAddress(s_hDwmApi, "DwmSetWindowAttribute");
            s_pDwmGetAttr = (PFN_DwmGetWindowAttribute)(void *)GetProcAddress(s_hDwmApi, "DwmGetWindowAttribute");
        }
    }
}

static BOOL Desktop_IsWindowCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    if (s_pDwmGetAttr && SUCCEEDED(s_pDwmGetAttr(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
        return cloaked != 0;
    }
    return FALSE;
}

/* Identify Windows 10/11 shell, taskbar, hidden-icons overflow, and desktop windows
 * so clicking the taskbar or hidden icons never confuses desktop Z-order anchoring. */
BOOL Desktop_IsShellWindow(HWND hwnd) {
    if (!hwnd) return TRUE;
    wchar_t cls[96] = {0};
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) <= 0) return FALSE;

    static const wchar_t *const kShellClasses[] = {
        L"Progman",
        L"WorkerW",
        L"SHELLDLL_DefView",
        L"SysListView32",
        L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd",
        L"NotifyIconOverflowWindow",
        L"TopLevelWindowForOverflowXamlIsland",
        L"Windows.UI.Core.CoreWindow",
        L"Shell_InputSwitchTopLevelWindow",
        L"EdgeUiInputTopWndClass",
        L"MultitaskingViewFrame",
        L"TaskListThumbnailWnd",
        L"DummyDWMListenerWindow",
        L"ForegroundStaging",
        L"XamlExplorerHostIslandWindow",
        L"ControlCenterWindow"
    };

    for (size_t i = 0; i < ARRAYSIZE(kShellClasses); i++) {
        if (lstrcmpiW(cls, kShellClasses[i]) == 0) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL Desktop_IsRealVisibleAppWindow(HWND hwnd, DWORD ownPid, HWND excludeNote) {
    if (!hwnd || hwnd == excludeNote) return FALSE;
    if (Note_IsNoteWindow(hwnd)) return FALSE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ownPid) return FALSE;

    if (!IsWindowVisible(hwnd)) return FALSE;
    if (IsIconic(hwnd)) return FALSE;

    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TOPMOST) return FALSE;

    if (Desktop_IsShellWindow(hwnd)) return FALSE;
    if (Desktop_IsWindowCloaked(hwnd)) return FALSE;

    RECT rc;
    if (!GetWindowRect(hwnd, &rc)) return FALSE;
    if (rc.right <= rc.left || rc.bottom <= rc.top) return FALSE;

    return TRUE;
}

/* Locate whichever top-level desktop window currently hosts SHELLDLL_DefView.
 * Works across Windows 10, Windows 11 21H2-23H2 (WorkerW), and Windows 11 24H2+ (Progman). */
HWND Desktop_FindHostWindow(void) {
    HWND hProgman = FindWindowW(L"Progman", NULL);
    if (hProgman && FindWindowExW(hProgman, NULL, L"SHELLDLL_DefView", NULL)) {
        return hProgman;
    }

    HWND hWorker = NULL;
    while ((hWorker = FindWindowExW(NULL, hWorker, L"WorkerW", NULL)) != NULL) {
        if (FindWindowExW(hWorker, NULL, L"SHELLDLL_DefView", NULL)) {
            return hWorker;
        }
    }

    HWND hShell = GetShellWindow();
    if (hShell) return hShell;
    return hProgman;
}

/* Bind or unbind the desktop owner (GWLP_HWNDPARENT) for a note according to pinMode.
 * Owning a WS_POPUP | WS_EX_TOOLWINDOW note by the desktop host (Progman/WorkerW) makes
 * Windows Explorer natively exempt it from Win+D ("Show Desktop") and Win+M ("Minimize All")
 * while keeping full independent keyboard/mouse input and zero flicker. */
void Desktop_ApplyPinOwner(LsnNote *note) {
    if (!note || !note->hwnd || !IsWindow(note->hwnd)) return;

    HWND desiredOwner = NULL;
    if (note->pinMode == PIN_DESKTOP) {
        desiredOwner = Desktop_FindHostWindow();
    }

    HWND curOwner = GetWindow(note->hwnd, GW_OWNER);
    if (curOwner != desiredOwner) {
        SetWindowLongPtrW(note->hwnd, GWLP_HWNDPARENT, (LONG_PTR)desiredOwner);
    }

    LsnTheme th;
    Lsn_ComputeTheme(note->bgColor, &th);
    Desktop_ApplyDwmStyling(note->hwnd, &th, note->pinMode != PIN_NONE);
}

/* Returns the hwndInsertAfter target that places a desktop-pinned note directly ABOVE
 * the desktop host (Progman/WorkerW) and strictly BELOW any visible normal app windows.
 * When Win+D / Show Desktop raises the desktop host above normal apps, this returns HWND_TOP. */
HWND Desktop_GetAnchorInsertAfter(HWND excludeNote) {
    HWND hDesktopHost = Desktop_FindHostWindow();
    if (!hDesktopHost) {
        return HWND_BOTTOM;
    }

    DWORD ownPid = GetCurrentProcessId();
    HWND hCur = GetWindow(hDesktopHost, GW_HWNDPREV);
    int guard = 0;

    while (hCur && guard < 1024) {
        guard++;
        if (Desktop_IsRealVisibleAppWindow(hCur, ownPid, excludeNote)) {
            return hCur;
        }
        hCur = GetWindow(hCur, GW_HWNDPREV);
    }

    /* No visible normal application sits above the desktop host (Show Desktop active or clean desktop) */
    return HWND_TOP;
}

/* Verify whether desktop-pinned notes already satisfy the Golden Invariant:
 * every PIN_DESKTOP note is strictly above hDesktopHost and below hInsertAfter. */
static BOOL Desktop_NeedsZOrderSync(HWND hDesktopHost, HWND hInsertAfter) {
    BOOL hasDesktopNotes = FALSE;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (!n->hwnd || !IsWindow(n->hwnd)) continue;
        if (n->pinMode != PIN_NONE && (IsIconic(n->hwnd) || !IsWindowVisible(n->hwnd))) {
            return TRUE;
        }
        if (n->pinMode == PIN_DESKTOP) {
            hasDesktopNotes = TRUE;
        }
    }
    if (!hasDesktopNotes || !hDesktopHost) {
        return FALSE;
    }

    BOOL seenDesktopHost = FALSE;
    BOOL seenAnchor = (hInsertAfter == HWND_TOP);
    HWND hCur = GetTopWindow(NULL);
    int guard = 0;

    while (hCur && guard < 2048) {
        guard++;
        if (hCur == hInsertAfter) {
            seenAnchor = TRUE;
        }
        if (hCur == hDesktopHost) {
            seenDesktopHost = TRUE;
        }
        if (Note_IsNoteWindow(hCur)) {
            LsnNote *n = (LsnNote *)GetWindowLongPtrW(hCur, GWLP_USERDATA);
            if (n && n->pinMode == PIN_DESKTOP) {
                if (seenDesktopHost) return TRUE;
                if (!g_app.peekActive && !seenAnchor) return TRUE;
            }
        }
        hCur = GetWindow(hCur, GW_HWNDNEXT);
    }

    return FALSE;
}

void Desktop_SyncNotesZOrder(void) {
    InterlockedExchange(&s_syncPending, 0);
    if (g_app.syncingZOrder || g_app.quitting || !g_app.notes) {
        return;
    }

    Desktop_EnsureDwm();

    HWND hDesktopHost = Desktop_FindHostWindow();

    /* Ensure every PIN_DESKTOP note is attached to the current live desktop host
     * (handles SHELLDLL_DefView migrating between Progman and WorkerW seamlessly). */
    g_app.syncingZOrder = TRUE;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (!n->hwnd || !IsWindow(n->hwnd)) continue;
        if (n->pinMode == PIN_DESKTOP && hDesktopHost) {
            if (GetWindow(n->hwnd, GW_OWNER) != hDesktopHost) {
                SetWindowLongPtrW(n->hwnd, GWLP_HWNDPARENT, (LONG_PTR)hDesktopHost);
            }
        }
        if (n->pinMode != PIN_NONE) {
            if (IsIconic(n->hwnd) || !IsWindowVisible(n->hwnd)) {
                ShowWindow(n->hwnd, SW_SHOWNOACTIVATE);
            }
            if (n->pinMode == PIN_TOPMOST) {
                SetWindowPos(n->hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
        }
    }
    g_app.syncingZOrder = FALSE;

    HWND hInsertAfter = Desktop_GetAnchorInsertAfter(NULL);
    if (!Desktop_NeedsZOrderSync(hDesktopHost, hInsertAfter)) {
        return;
    }

    /* When user explicitly clicked the tray icon to peek notes (g_app.peekActive),
     * keep them raised above normal windows unless Show Desktop pushed them behind desktop. */
    if (g_app.peekActive && hInsertAfter != HWND_TOP) {
        hInsertAfter = HWND_TOP;
    }

    g_app.syncingZOrder = TRUE;

    int count = 0;
    for (LsnNote *n = g_app.notes; n; n = n->next) {
        if (n->hwnd && IsWindow(n->hwnd) && n->pinMode == PIN_DESKTOP) count++;
    }

    if (count > 0) {
        HDWP hdwp = BeginDeferWindowPos(count);
        HWND curAfter = hInsertAfter;

        for (LsnNote *n = g_app.notes; n; n = n->next) {
            if (!n->hwnd || !IsWindow(n->hwnd) || n->pinMode != PIN_DESKTOP) continue;
            if (hdwp) {
                HDWP nextHdwp = DeferWindowPos(
                    hdwp, n->hwnd, curAfter, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
                );
                if (nextHdwp) {
                    hdwp = nextHdwp;
                } else {
                    SetWindowPos(
                        n->hwnd, curAfter, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
                    );
                }
            } else {
                SetWindowPos(
                    n->hwnd, curAfter, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER
                );
            }
            curAfter = n->hwnd;
        }

        if (hdwp) {
            EndDeferWindowPos(hdwp);
        }
    }

    g_app.syncingZOrder = FALSE;
}

void Desktop_RequestSync(BOOL scheduleRecheck) {
    if (!g_app.hwndCtrl || g_app.quitting) return;
    if (InterlockedCompareExchange(&s_syncPending, 1, 0) == 0) {
        PostMessageW(g_app.hwndCtrl, WM_APP_SYNC_DESKTOP, (WPARAM)scheduleRecheck, 0);
    }
}

static void CALLBACK Desktop_WinEventProc(
    HWINEVENTHOOK hHook, DWORD event, HWND hwnd,
    LONG idObject, LONG idChild, DWORD dwEventThread, DWORD dwmsEventTime)
{
    (void)hHook; (void)idObject; (void)idChild;
    (void)dwEventThread; (void)dwmsEventTime;

    if (g_app.syncingZOrder || g_app.quitting || !g_app.notes) {
        return;
    }

    /* If a genuine user application (NOT our own note and NOT taskbar/hidden-icons shell)
     * takes foreground, end any temporary tray-peek raise so desktop-pinned notes settle
     * calmly back onto the desktop layer behind the active app. */
    if (event == EVENT_SYSTEM_FOREGROUND && hwnd) {
        DWORD ownPid = GetCurrentProcessId();
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != ownPid && !Desktop_IsShellWindow(hwnd)) {
            g_app.peekActive = FALSE;
        }
    }

    BOOL recheck = (event == EVENT_SYSTEM_FOREGROUND ||
                    event == EVENT_SYSTEM_MINIMIZESTART ||
                    event == EVENT_SYSTEM_MINIMIZEEND ||
                    event == EVENT_SYSTEM_DESKTOPSWITCH);
    Desktop_RequestSync(recheck);
}

void Desktop_Init(void) {
    Desktop_EnsureDwm();

    /* Out-of-context WinEvent hooks: zero DLL injection, zero idle CPU usage. */
    s_hookForeground = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        NULL, Desktop_WinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
    s_hookMinimize = SetWinEventHook(
        EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
        NULL, Desktop_WinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
    s_hookDesktop = SetWinEventHook(
        EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH,
        NULL, Desktop_WinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
}

void Desktop_Shutdown(void) {
    if (s_hookForeground) { UnhookWinEvent(s_hookForeground); s_hookForeground = NULL; }
    if (s_hookMinimize)   { UnhookWinEvent(s_hookMinimize);   s_hookMinimize   = NULL; }
    if (s_hookDesktop)    { UnhookWinEvent(s_hookDesktop);    s_hookDesktop    = NULL; }
    if (s_hDwmApi)        { FreeLibrary(s_hDwmApi); s_hDwmApi = NULL; s_pDwmSetAttr = NULL; s_pDwmGetAttr = NULL; }
}

void Desktop_ApplyDwmStyling(HWND hwnd, const LsnTheme *theme, BOOL excludeFromPeek) {
    if (!hwnd || !theme) return;
    Desktop_EnsureDwm();
    if (!s_pDwmSetAttr) return;

    /* Stay visible during Windows Aero Peek (hovering "Show Desktop" corner) when pinned */
    BOOL exPeek = excludeFromPeek ? TRUE : FALSE;
    s_pDwmSetAttr(hwnd, DWMWA_EXCLUDED_FROM_PEEK, &exPeek, sizeof(exPeek));

    /* Native Windows 11 rounded corners + soft hardware shadow (silently ignored on Win10) */
    DWORD cornerPref = DWMWCP_ROUND;
    s_pDwmSetAttr(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    /* Match 1px DWM border to note palette */
    COLORREF borderCol = theme->border;
    s_pDwmSetAttr(hwnd, DWMWA_BORDER_COLOR, &borderCol, sizeof(borderCol));

    /* Dark/light immersive chrome hint */
    BOOL darkMode = theme->isDark ? TRUE : FALSE;
    s_pDwmSetAttr(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
}

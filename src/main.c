#include "lsn.h"
#include <psapi.h>

LsnApp g_app = {0};

#define LSN_RUN_REG_PATH  L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define LSN_RUN_REG_VALUE L"LSN_StickyNotes"

/* ---------------- Start with Windows (HKCU Run Registry) ---------------- */
static BOOL Startup_IsEnabled(void) {
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, LSN_RUN_REG_PATH, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return FALSE;
    }
    DWORD type = 0, cb = 0;
    BOOL exists = (RegQueryValueExW(hKey, LSN_RUN_REG_VALUE, NULL, &type, NULL, &cb) == ERROR_SUCCESS &&
                   (type == REG_SZ || type == REG_EXPAND_SZ) && cb > sizeof(wchar_t));
    RegCloseKey(hKey);
    return exists;
}

static void Startup_Toggle(void) {
    HKEY hKey = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LSN_RUN_REG_PATH, 0, NULL, 0,
                        KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS) {
        return;
    }
    if (Startup_IsEnabled()) {
        RegDeleteValueW(hKey, LSN_RUN_REG_VALUE);
    } else {
        wchar_t exePath[MAX_PATH] = {0};
        wchar_t quoted[MAX_PATH + 4] = {0};
        if (GetModuleFileNameW(NULL, exePath, MAX_PATH) > 0) {
            wsprintfW(quoted, L"\"%s\"", exePath);
            DWORD cb = (DWORD)((lstrlenW(quoted) + 1) * sizeof(wchar_t));
            RegSetValueExW(hKey, LSN_RUN_REG_VALUE, 0, REG_SZ, (const BYTE *)quoted, cb);
        }
    }
    RegCloseKey(hKey);
}

/* ---------------- System Tray Icon ---------------- */
static void Tray_Add(HWND hwnd) {
    NOTIFYICONDATAW nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = g_app.hIconSmall ? g_app.hIconSmall : LoadIconW(NULL, IDI_APPLICATION);
    lstrcpynW(nid.szTip, LSN_APP_TITLE, ARRAYSIZE(nid.szTip));
    Shell_NotifyIconW(NIM_ADD, &nid);
}

static void Tray_Remove(HWND hwnd) {
    NOTIFYICONDATAW nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

static void Tray_ShowAbout(HWND hwnd) {
    PROCESS_MEMORY_COUNTERS_EX pmc = {0};
    pmc.cb = sizeof(pmc);
    DWORD kbWorking = 0, kbPrivate = 0;
    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    typedef BOOL (WINAPI *PFN_GetMemInfo)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
    PFN_GetMemInfo pGetMem = hK32 ? (PFN_GetMemInfo)(void *)GetProcAddress(hK32, "K32GetProcessMemoryInfo") : NULL;
    if (pGetMem && pGetMem(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) {
        kbWorking = (DWORD)(pmc.WorkingSetSize / 1024);
        kbPrivate = (DWORD)(pmc.PrivateUsage / 1024);
    }

    wchar_t msg[512];
    wsprintfW(
        msg,
        L"LSN (Lightweight Sticky Notes) v%s\n\n"
        L"Active notes: %d\n"
        L"Memory: %lu.%lu MB working set (%lu.%lu MB private)\n"
        L"Storage: %s\n\n"
        L"Shortcuts:\n"
        L"  Ctrl+N   New sticky note\n"
        L"  Ctrl+P   Pin / Unpin note to desktop\n"
        L"  Ctrl+E   Toggle Syntax / Formatted mode\n"
        L"  Ctrl+B/I Bold / Italic in Syntax mode\n"
        L"  Ctrl+S   Save now",
        LSN_VERSION_STR,
        Note_Count(),
        (unsigned long)(kbWorking / 1024), (unsigned long)((kbWorking % 1024) * 10 / 1024),
        (unsigned long)(kbPrivate / 1024), (unsigned long)((kbPrivate % 1024) * 10 / 1024),
        g_app.dataFile
    );
    MessageBoxW(hwnd, msg, LSN_APP_TITLE, MB_OK | MB_ICONINFORMATION);
}

static void Tray_ShowMenu(HWND hwnd) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_NEW, L"New Sticky Note");
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_SHOW_ALL, L"Show All Notes");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING | (Startup_IsEnabled() ? MF_CHECKED : 0),
                IDM_TRAY_STARTUP, L"Start with Windows");
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_OPEN_DATA, L"Open Notes Folder");
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_ABOUT, L"About LSN");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_EXIT, L"Exit LSN");
    SetMenuDefaultItem(hMenu, IDM_TRAY_NEW, FALSE);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenuEx(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(hMenu);

    switch (cmd) {
        case IDM_TRAY_NEW:
            Note_CreateNewCascaded(NULL);
            break;
        case IDM_TRAY_SHOW_ALL:
            Note_BringAllToView();
            break;
        case IDM_TRAY_STARTUP:
            Startup_Toggle();
            break;
        case IDM_TRAY_OPEN_DATA:
            Storage_FlushIfDirty();
            ShellExecuteW(NULL, L"open", g_app.dataDir, NULL, NULL, SW_SHOWNORMAL);
            break;
        case IDM_TRAY_ABOUT:
            Tray_ShowAbout(hwnd);
            break;
        case IDM_TRAY_EXIT:
            g_app.quitting = TRUE;
            Storage_SaveAll();
            DestroyWindow(hwnd);
            break;
    }
}

/* ---------------- Hidden Controller Window Procedure ---------------- */
static LRESULT CALLBACK Ctrl_WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_app.wmTaskbarCreated && msg == g_app.wmTaskbarCreated) {
        /* Explorer restarted: re-register tray icon, restore any notes whose desktop
         * owner was destroyed by Explorer, and re-bind desktop ownership. */
        Tray_Add(hwnd);
        if (!g_app.notes) {
            Storage_LoadAll();
        }
        for (LsnNote *n = g_app.notes; n; n = n->next) {
            Desktop_ApplyPinOwner(n);
        }
        Desktop_RequestSync(TRUE);
        return 0;
    }

    switch (msg) {
        case WM_APP_TRAY:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                Tray_ShowMenu(hwnd);
            } else if (lParam == WM_LBUTTONUP) {
                Note_BringAllToView();
            } else if (lParam == WM_LBUTTONDBLCLK) {
                Note_CreateNewCascaded(NULL);
            }
            return 0;

        case WM_APP_SYNC_DESKTOP:
            Desktop_SyncNotesZOrder();
            if (wParam) {
                /* Single one-shot recheck timer after DWM Show Desktop animation completes */
                SetTimer(hwnd, TIMER_DESKTOP_RECHECK, 75, NULL);
            }
            return 0;

        case WM_APP_ACTIVATE_ALL:
            Note_BringAllToView();
            return 0;

        case WM_APP_NEW_NOTE:
            Note_CreateNewCascaded(NULL);
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_AUTOSAVE) {
                KillTimer(hwnd, TIMER_AUTOSAVE);
                Storage_SaveAll();
                return 0;
            }
            if (wParam == TIMER_DESKTOP_RECHECK) {
                KillTimer(hwnd, TIMER_DESKTOP_RECHECK);
                Desktop_SyncNotesZOrder();
                return 0;
            }
            break;

        case WM_DISPLAYCHANGE:
            /* Re-clamp notes if monitor configuration changed */
            for (LsnNote *n = g_app.notes; n; n = n->next) {
                if (n->hwnd && IsWindow(n->hwnd)) {
                    RECT rc;
                    if (GetWindowRect(n->hwnd, &rc)) {
                        Note_ClampRectToMonitors(&rc);
                        SetWindowPos(n->hwnd, NULL, rc.left, rc.top,
                                     rc.right - rc.left, rc.bottom - rc.top,
                                     SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                }
            }
            Desktop_RequestSync(FALSE);
            return 0;

        case WM_QUERYENDSESSION:
            Storage_SaveAll();
            return TRUE;

        case WM_ENDSESSION:
            if (wParam) {
                g_app.quitting = TRUE;
                Storage_SaveAll();
            }
            return 0;

        case WM_DESTROY:
            g_app.quitting = TRUE;
            KillTimer(hwnd, TIMER_AUTOSAVE);
            KillTimer(hwnd, TIMER_DESKTOP_RECHECK);
            Desktop_Shutdown();
            Tray_Remove(hwnd);
            while (g_app.notes) {
                Note_Destroy(g_app.notes, FALSE);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- First-Launch Empty Note ---------------- */
static void CreateInitialEmptyNote(void) {
    RECT wa = { 0, 0, 1280, 720 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);

    UINT dpi = Lsn_GetWindowDpi(NULL);
    int w = Lsn_ScaleDpi(LSN_DEFAULT_W, dpi);
    int h = Lsn_ScaleDpi(LSN_DEFAULT_H, dpi);
    int x = wa.right - w - Lsn_ScaleDpi(44, dpi);
    int y = wa.top + Lsn_ScaleDpi(44, dpi);
    if (x < wa.left + 16) x = wa.left + 16;

    g_app.peekActive = TRUE;
    LsnNote *n = Note_Create(x, y, w, h, g_lsnPresets[0].bg, FALSE, PIN_DESKTOP, L"", 1);
    if (n && n->hwnd) {
        g_app.syncingZOrder = TRUE;
        SetWindowPos(n->hwnd, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
        SetForegroundWindow(n->hwnd);
        if (n->hwndEdit) SetFocus(n->hwndEdit);
        g_app.syncingZOrder = FALSE;
    }
    Storage_SaveAll();
}

/* ---------------- Entry Point ---------------- */
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShowCmd) {
    (void)hPrev; (void)nShowCmd;

    /* Single-instance check: activate existing instance instead of wasting RAM */
    HANDLE hMutex = CreateMutexW(NULL, TRUE, LSN_MUTEX_NAME);
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hExisting = FindWindowW(LSN_CTRL_CLASS, NULL);
        if (hExisting) {
            if (lpCmdLine && lstrcmpiW(lpCmdLine, L"--new") == 0) {
                PostMessageW(hExisting, WM_APP_NEW_NOTE, 0, 0);
            } else {
                PostMessageW(hExisting, WM_APP_ACTIVATE_ALL, 0, 0);
            }
        }
        CloseHandle(hMutex);
        return 0;
    }

    /* Ensure Per-Monitor V2 DPI awareness even if launched without embedded manifest */
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        typedef BOOL (WINAPI *PFN_SetDpiCtx)(DPI_AWARENESS_CONTEXT);
        PFN_SetDpiCtx pSetDpi = (PFN_SetDpiCtx)(void *)GetProcAddress(hUser, "SetProcessDpiAwarenessContext");
        if (pSetDpi) {
            pSetDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    g_app.hInst = hInst;
    g_app.nextNoteId = 1;
    g_app.wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    /* Seed custom color dialog with LSN's curated palette */
    for (int i = 0; i < LSN_PRESET_COUNT; i++) {
        g_app.customColors[i] = g_lsnPresets[i].bg;
    }
    for (int i = LSN_PRESET_COUNT; i < 16; i++) {
        g_app.customColors[i] = RGB(255, 255, 255);
    }

    g_app.hIconSmall = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_LSN), IMAGE_ICON,
                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    g_app.hIconLarge = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_LSN), IMAGE_ICON,
                                         GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);

    WNDCLASSEXW cwc = {0};
    cwc.cbSize = sizeof(cwc);
    cwc.lpfnWndProc = Ctrl_WndProc;
    cwc.hInstance = hInst;
    cwc.lpszClassName = LSN_CTRL_CLASS;
    if (!RegisterClassExW(&cwc) || !Note_RegisterClasses(hInst)) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    g_app.hwndCtrl = CreateWindowExW(
        0, LSN_CTRL_CLASS, LSN_APP_TITLE, 0,
        0, 0, 0, 0, NULL, NULL, hInst, NULL
    );
    if (!g_app.hwndCtrl) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    Storage_InitPaths();
    Tray_Add(g_app.hwndCtrl);
    Desktop_Init();

    if (!Storage_LoadAll()) {
        CreateInitialEmptyNote();
    }

    Desktop_SyncNotesZOrder();

    /* Trim initial startup working set slightly once loaded */
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_app.hIconSmall) DestroyIcon(g_app.hIconSmall);
    if (g_app.hIconLarge) DestroyIcon(g_app.hIconLarge);
    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }
    return (int)msg.wParam;
}

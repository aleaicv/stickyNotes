#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif

#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wchar.h>
#include <stdbool.h>

#define IDI_SETUP           101
#define IDR_LSN_EXE         201

#define APP_NAME            L"LSN"
#define APP_DISPLAY_NAME    L"LSN (Lightweight Sticky Notes)"
#define APP_VERSION         L"1.0.0"
#define APP_PUBLISHER       L"CodexFabrica"
#define LSN_CTRL_CLASS      L"LSN_ControllerWindow_v1"
#define RUN_REG_PATH        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_REG_VALUE       L"LSN_StickyNotes"
#define UNINST_REG_PATH     L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LSN"

/* Control IDs */
#define IDC_EDIT_DIR        1001
#define IDC_BTN_BROWSE      1002
#define IDC_CHK_STARTMENU   1003
#define IDC_CHK_DESKTOP     1004
#define IDC_CHK_AUTOSTART   1005
#define IDC_CHK_LAUNCH      1006
#define IDC_BTN_INSTALL     1007
#define IDC_BTN_CANCEL      1008

typedef struct SetupState {
    HINSTANCE hInst;
    HWND      hwndMain;
    HWND      hwndDir;
    HWND      hwndChkStartMenu;
    HWND      hwndChkDesktop;
    HWND      hwndChkAutostart;
    HWND      hwndChkLaunch;
    HFONT     hFontTitle;
    HFONT     hFontSub;
    HFONT     hFontBody;
    HICON     hIconLarge;
    HICON     hIconSmall;
    HBRUSH    hBrBanner;
    UINT      dpi;
    wchar_t   installDir[MAX_PATH];
} SetupState;

static SetupState g_st = {0};

static int ScaleDpi(int px, UINT dpi) {
    return MulDiv(px, (int)dpi, 96);
}

static UINT GetSystemDpiCompat(void) {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        typedef UINT (WINAPI *PFN_GetDpiForSystem)(void);
        PFN_GetDpiForSystem pGet = (PFN_GetDpiForSystem)(void *)GetProcAddress(hUser, "GetDpiForSystem");
        if (pGet) return pGet();
    }
    HDC hdc = GetDC(NULL);
    UINT dpi = hdc ? (UINT)GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(NULL, hdc);
    return dpi ? dpi : 96;
}

static void TrimTrailingSlashes(wchar_t *path) {
    size_t len = wcslen(path);
    while (len > 3 && (path[len - 1] == L'\\' || path[len - 1] == L'/')) {
        path[--len] = L'\0';
    }
}

static void GetDefaultInstallDir(wchar_t *out, size_t cap) {
    /* Reuse previous InstallLocation if upgrading */
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, UNINST_REG_PATH, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD cb = (DWORD)(cap * sizeof(wchar_t));
        if (RegQueryValueExW(hKey, L"InstallLocation", NULL, &type, (LPBYTE)out, &cb) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && out[0]) {
            out[cap - 1] = L'\0';
            TrimTrailingSlashes(out);
            RegCloseKey(hKey);
            return;
        }
        RegCloseKey(hKey);
    }

    wchar_t localAppData[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, localAppData))) {
        _snwprintf(out, cap, L"%s\\Programs\\LSN", localAppData);
        out[cap - 1] = L'\0';
    } else {
        wcsncpy(out, L"C:\\LSN", cap - 1);
        out[cap - 1] = L'\0';
    }
}

/* Gracefully save notes and close any running LSN instance */
static void CloseRunningLsn(void) {
    HWND hCtrl = FindWindowW(LSN_CTRL_CLASS, NULL);
    if (!hCtrl) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(hCtrl, &pid);
    HANDLE hProc = pid ? OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid) : NULL;

    /* Ask LSN to flush notes cleanly, then close */
    DWORD_PTR res = 0;
    SendMessageTimeoutW(hCtrl, WM_QUERYENDSESSION, 0, 0, SMTO_ABORTIFHUNG, 1500, &res);
    PostMessageW(hCtrl, WM_CLOSE, 0, 0);

    if (hProc) {
        if (WaitForSingleObject(hProc, 3000) == WAIT_TIMEOUT) {
            TerminateProcess(hProc, 0);
            WaitForSingleObject(hProc, 1000);
        }
        CloseHandle(hProc);
    } else {
        Sleep(400);
    }
}

static bool ExtractEmbeddedExe(const wchar_t *destPath, DWORD *outBytes) {
    HRSRC hRes = FindResourceW(g_st.hInst, MAKEINTRESOURCEW(IDR_LSN_EXE), RT_RCDATA);
    if (!hRes) return false;
    DWORD sz = SizeofResource(g_st.hInst, hRes);
    HGLOBAL hMem = LoadResource(g_st.hInst, hRes);
    if (!hMem || sz == 0) return false;
    const void *data = LockResource(hMem);
    if (!data) return false;

    HANDLE hf = CreateFileW(destPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    BOOL ok = WriteFile(hf, data, sz, &written, NULL) && (written == sz);
    CloseHandle(hf);
    if (outBytes) *outBytes = sz;
    return ok ? true : false;
}

static bool CreateShortcut(const wchar_t *lnkPath, const wchar_t *targetExe,
                           const wchar_t *workDir, const wchar_t *desc) {
    IShellLinkW *pLink = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IShellLinkW, (void **)&pLink);
    if (FAILED(hr) || !pLink) return false;

    IShellLinkW_SetPath(pLink, targetExe);
    IShellLinkW_SetWorkingDirectory(pLink, workDir);
    IShellLinkW_SetDescription(pLink, desc);
    IShellLinkW_SetIconLocation(pLink, targetExe, 0);

    IPersistFile *pFile = NULL;
    hr = IShellLinkW_QueryInterface(pLink, &IID_IPersistFile, (void **)&pFile);
    bool ok = false;
    if (SUCCEEDED(hr) && pFile) {
        hr = IPersistFile_Save(pFile, lnkPath, TRUE);
        ok = SUCCEEDED(hr);
        IPersistFile_Release(pFile);
    }
    IShellLinkW_Release(pLink);
    return ok;
}

static void GetShortcutPaths(wchar_t *startMenuLnk, size_t smCap,
                             wchar_t *desktopLnk, size_t dtCap) {
    wchar_t dir[MAX_PATH] = {0};
    startMenuLnk[0] = L'\0';
    desktopLnk[0] = L'\0';

    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROGRAMS, NULL, SHGFP_TYPE_CURRENT, dir))) {
        _snwprintf(startMenuLnk, smCap, L"%s\\LSN.lnk", dir);
        startMenuLnk[smCap - 1] = L'\0';
    }
    dir[0] = L'\0';
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, dir))) {
        _snwprintf(desktopLnk, dtCap, L"%s\\LSN.lnk", dir);
        desktopLnk[dtCap - 1] = L'\0';
    }
}

static void RegSetStr(HKEY hKey, const wchar_t *name, const wchar_t *val) {
    DWORD cb = (DWORD)((wcslen(val) + 1) * sizeof(wchar_t));
    RegSetValueExW(hKey, name, 0, REG_SZ, (const BYTE *)val, cb);
}

static void RegSetDword(HKEY hKey, const wchar_t *name, DWORD val) {
    RegSetValueExW(hKey, name, 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
}

static bool PerformInstall(const wchar_t *installDirIn,
                           bool createStartMenu,
                           bool createDesktop,
                           bool autoStart,
                           bool launchAfter,
                           bool silent,
                           wchar_t *errBuf,
                           size_t errCap) {
    wchar_t dir[MAX_PATH] = {0};
    wcsncpy(dir, installDirIn, MAX_PATH - 1);
    TrimTrailingSlashes(dir);
    if (!dir[0]) {
        wcsncpy(errBuf, L"Please specify a valid installation folder.", errCap - 1);
        return false;
    }

    CloseRunningLsn();

    int dirRes = SHCreateDirectoryExW(NULL, dir, NULL);
    if (dirRes != ERROR_SUCCESS && dirRes != ERROR_ALREADY_EXISTS && dirRes != ERROR_FILE_EXISTS) {
        _snwprintf(errBuf, errCap, L"Could not create installation folder:\n%s", dir);
        return false;
    }

    wchar_t exePath[MAX_PATH] = {0};
    wchar_t uninstPath[MAX_PATH] = {0};
    _snwprintf(exePath, MAX_PATH, L"%s\\LSN.exe", dir);
    _snwprintf(uninstPath, MAX_PATH, L"%s\\Uninstall.exe", dir);

    DWORD exeSize = 0;
    if (!ExtractEmbeddedExe(exePath, &exeSize)) {
        _snwprintf(errBuf, errCap,
                   L"Could not write LSN.exe to:\n%s\n\nMake sure LSN is not running and you have write permissions.",
                   exePath);
        return false;
    }

    /* Copy installer itself as Uninstall.exe */
    wchar_t selfPath[MAX_PATH] = {0};
    if (GetModuleFileNameW(NULL, selfPath, MAX_PATH) > 0) {
        if (_wcsicmp(selfPath, uninstPath) != 0) {
            CopyFileW(selfPath, uninstPath, FALSE);
        }
    }

    /* Shortcuts */
    wchar_t startMenuLnk[MAX_PATH] = {0};
    wchar_t desktopLnk[MAX_PATH] = {0};
    GetShortcutPaths(startMenuLnk, MAX_PATH, desktopLnk, MAX_PATH);

    if (createStartMenu && startMenuLnk[0]) {
        CreateShortcut(startMenuLnk, exePath, dir, APP_DISPLAY_NAME);
    }
    if (createDesktop && desktopLnk[0]) {
        CreateShortcut(desktopLnk, exePath, dir, APP_DISPLAY_NAME);
    }

    /* Autostart registry value (matches LSN's built-in toggle) */
    HKEY hRun = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RUN_REG_PATH, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &hRun, NULL) == ERROR_SUCCESS) {
        if (autoStart) {
            wchar_t quoted[MAX_PATH + 4] = {0};
            _snwprintf(quoted, MAX_PATH + 4, L"\"%s\"", exePath);
            RegSetStr(hRun, RUN_REG_VALUE, quoted);
        }
        RegCloseKey(hRun);
    }

    /* Register in Windows Installed Apps (per-user HKCU) */
    HKEY hUninst = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINST_REG_PATH, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &hUninst, NULL) == ERROR_SUCCESS) {
        wchar_t iconLoc[MAX_PATH + 8] = {0};
        wchar_t uninstCmd[MAX_PATH + 32] = {0};
        wchar_t quietCmd[MAX_PATH + 48] = {0};
        _snwprintf(iconLoc, MAX_PATH + 8, L"%s,0", exePath);
        _snwprintf(uninstCmd, MAX_PATH + 32, L"\"%s\" --uninstall", uninstPath);
        _snwprintf(quietCmd, MAX_PATH + 48, L"\"%s\" --uninstall --silent", uninstPath);

        DWORD estKb = (exeSize / 1024) + 120;
        RegSetStr(hUninst, L"DisplayName", APP_DISPLAY_NAME);
        RegSetStr(hUninst, L"DisplayVersion", APP_VERSION);
        RegSetStr(hUninst, L"Publisher", APP_PUBLISHER);
        RegSetStr(hUninst, L"InstallLocation", dir);
        RegSetStr(hUninst, L"DisplayIcon", iconLoc);
        RegSetStr(hUninst, L"UninstallString", uninstCmd);
        RegSetStr(hUninst, L"QuietUninstallString", quietCmd);
        RegSetDword(hUninst, L"NoModify", 1);
        RegSetDword(hUninst, L"NoRepair", 1);
        RegSetDword(hUninst, L"EstimatedSize", estKb);
        RegCloseKey(hUninst);
    }

    if (launchAfter && !silent) {
        ShellExecuteW(NULL, L"open", exePath, NULL, dir, SW_SHOWNORMAL);
    }

    return true;
}

static int RunUninstaller(bool silent) {
    if (!silent) {
        int ans = MessageBoxW(
            NULL,
            L"Are you sure you want to uninstall LSN (Lightweight Sticky Notes)?",
            L"Uninstall LSN",
            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
        );
        if (ans != IDYES) return 0;
    }

    CloseRunningLsn();

    /* Locate install directory from registry or own path */
    wchar_t dir[MAX_PATH] = {0};
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, UNINST_REG_PATH, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0, cb = sizeof(dir);
        RegQueryValueExW(hKey, L"InstallLocation", NULL, &type, (LPBYTE)dir, &cb);
        RegCloseKey(hKey);
    }
    wchar_t selfPath[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, selfPath, MAX_PATH);
    if (!dir[0]) {
        wcsncpy(dir, selfPath, MAX_PATH - 1);
        wchar_t *slash = wcsrchr(dir, L'\\');
        if (slash) *slash = L'\0';
    }
    TrimTrailingSlashes(dir);

    /* Remove LSN.exe */
    wchar_t exePath[MAX_PATH] = {0};
    _snwprintf(exePath, MAX_PATH, L"%s\\LSN.exe", dir);
    DeleteFileW(exePath);

    /* Remove shortcuts */
    wchar_t startMenuLnk[MAX_PATH] = {0};
    wchar_t desktopLnk[MAX_PATH] = {0};
    GetShortcutPaths(startMenuLnk, MAX_PATH, desktopLnk, MAX_PATH);
    if (startMenuLnk[0]) DeleteFileW(startMenuLnk);
    if (desktopLnk[0]) DeleteFileW(desktopLnk);

    /* Remove startup registry entry */
    HKEY hRun = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_REG_PATH, 0, KEY_SET_VALUE, &hRun) == ERROR_SUCCESS) {
        RegDeleteValueW(hRun, RUN_REG_VALUE);
        RegCloseKey(hRun);
    }

    /* Remove Uninstall registry key */
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINST_REG_PATH);

    /* Optionally ask to remove saved notes in %APPDATA%\LSN */
    if (!silent) {
        wchar_t appData[MAX_PATH] = {0};
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, appData))) {
            wchar_t dataDir[MAX_PATH] = {0};
            wchar_t notesFile[MAX_PATH] = {0};
            _snwprintf(dataDir, MAX_PATH, L"%s\\LSN", appData);
            _snwprintf(notesFile, MAX_PATH, L"%s\\notes.json", dataDir);
            if (GetFileAttributesW(notesFile) != INVALID_FILE_ATTRIBUTES) {
                int delNotes = MessageBoxW(
                    NULL,
                    L"Do you also want to delete your saved sticky notes?\n\n"
                    L"(Choose No to keep your notes for a future reinstallation.)",
                    L"Remove Saved Notes?",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
                );
                if (delNotes == IDYES) {
                    DeleteFileW(notesFile);
                    RemoveDirectoryW(dataDir);
                }
            }
        }
    }

    /* Schedule deletion of Uninstall.exe and empty install directory after exit */
    wchar_t uninstPath[MAX_PATH] = {0};
    _snwprintf(uninstPath, MAX_PATH, L"%s\\Uninstall.exe", dir);
    if (_wcsicmp(selfPath, uninstPath) == 0) {
        wchar_t cmd[1024] = {0};
        _snwprintf(cmd, 1024,
                   L"/c ping 127.0.0.1 -n 2 >nul & del /f /q \"%s\" & rmdir \"%s\"",
                   selfPath, dir);
        ShellExecuteW(NULL, L"open", L"cmd.exe", cmd, NULL, SW_HIDE);
    } else {
        DeleteFileW(uninstPath);
        RemoveDirectoryW(dir);
    }

    if (!silent) {
        MessageBoxW(NULL,
                    L"LSN (Lightweight Sticky Notes) has been uninstalled.",
                    L"Uninstall Complete",
                    MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}

static void BrowseForInstallDir(HWND hwnd) {
    BROWSEINFOW bi = {0};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = L"Select installation folder for LSN:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t chosen[MAX_PATH] = {0};
        if (SHGetPathFromIDListW(pidl, chosen)) {
            TrimTrailingSlashes(chosen);
            /* Append \LSN if user picked a parent folder like Programs */
            size_t len = wcslen(chosen);
            if (len < 4 || _wcsicmp(chosen + len - 4, L"\\LSN") != 0) {
                wchar_t withApp[MAX_PATH] = {0};
                _snwprintf(withApp, MAX_PATH, L"%s\\LSN", chosen);
                SetWindowTextW(g_st.hwndDir, withApp);
            } else {
                SetWindowTextW(g_st.hwndDir, chosen);
            }
        }
        CoTaskMemFree(pidl);
    }
}

static LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            UINT d = g_st.dpi;
            int pad = ScaleDpi(20, d);
            int bannerH = ScaleDpi(78, d);
            int clientW = ScaleDpi(460, d);

            g_st.hBrBanner = CreateSolidBrush(RGB(255, 250, 224));

            g_st.hFontTitle = CreateFontW(-ScaleDpi(17, d), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_st.hFontSub = CreateFontW(-ScaleDpi(12, d), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            g_st.hFontBody = CreateFontW(-ScaleDpi(13, d), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

            int y = bannerH + ScaleDpi(18, d);

            HWND hLbl = CreateWindowExW(0, L"STATIC", L"Installation folder:",
                                        WS_CHILD | WS_VISIBLE,
                                        pad, y, clientW - pad * 2, ScaleDpi(20, d),
                                        hwnd, NULL, g_st.hInst, NULL);
            SendMessageW(hLbl, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);
            y += ScaleDpi(22, d);

            int btnW = ScaleDpi(86, d);
            int editW = clientW - pad * 2 - btnW - ScaleDpi(8, d);
            int ctrlH = ScaleDpi(26, d);

            g_st.hwndDir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_st.installDir,
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                           pad, y, editW, ctrlH,
                                           hwnd, (HMENU)IDC_EDIT_DIR, g_st.hInst, NULL);
            SendMessageW(g_st.hwndDir, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);

            HWND hBrowse = CreateWindowExW(0, L"BUTTON", L"Browse...",
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           pad + editW + ScaleDpi(8, d), y, btnW, ctrlH,
                                           hwnd, (HMENU)IDC_BTN_BROWSE, g_st.hInst, NULL);
            SendMessageW(hBrowse, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);

            y += ctrlH + ScaleDpi(18, d);

            int chkH = ScaleDpi(22, d);
            int chkGap = ScaleDpi(26, d);

            g_st.hwndChkStartMenu = CreateWindowExW(0, L"BUTTON", L"Create Start Menu shortcut",
                                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                                    pad, y, clientW - pad * 2, chkH,
                                                    hwnd, (HMENU)IDC_CHK_STARTMENU, g_st.hInst, NULL);
            SendMessageW(g_st.hwndChkStartMenu, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);
            SendMessageW(g_st.hwndChkStartMenu, BM_SETCHECK, BST_CHECKED, 0);
            y += chkGap;

            g_st.hwndChkDesktop = CreateWindowExW(0, L"BUTTON", L"Create Desktop shortcut",
                                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                                  pad, y, clientW - pad * 2, chkH,
                                                  hwnd, (HMENU)IDC_CHK_DESKTOP, g_st.hInst, NULL);
            SendMessageW(g_st.hwndChkDesktop, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);
            SendMessageW(g_st.hwndChkDesktop, BM_SETCHECK, BST_CHECKED, 0);
            y += chkGap;

            g_st.hwndChkAutostart = CreateWindowExW(0, L"BUTTON", L"Start LSN automatically with Windows",
                                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                                    pad, y, clientW - pad * 2, chkH,
                                                    hwnd, (HMENU)IDC_CHK_AUTOSTART, g_st.hInst, NULL);
            SendMessageW(g_st.hwndChkAutostart, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);
            y += chkGap;

            g_st.hwndChkLaunch = CreateWindowExW(0, L"BUTTON", L"Launch LSN after installation",
                                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                                 pad, y, clientW - pad * 2, chkH,
                                                 hwnd, (HMENU)IDC_CHK_LAUNCH, g_st.hInst, NULL);
            SendMessageW(g_st.hwndChkLaunch, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);
            SendMessageW(g_st.hwndChkLaunch, BM_SETCHECK, BST_CHECKED, 0);
            y += chkGap + ScaleDpi(14, d);

            /* Footer buttons */
            int actBtnW = ScaleDpi(96, d);
            int actBtnH = ScaleDpi(30, d);
            int cancelX = clientW - pad - actBtnW;
            int installX = cancelX - ScaleDpi(10, d) - actBtnW;

            HWND hInstall = CreateWindowExW(0, L"BUTTON", L"Install",
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                            installX, y, actBtnW, actBtnH,
                                            hwnd, (HMENU)IDC_BTN_INSTALL, g_st.hInst, NULL);
            SendMessageW(hInstall, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);

            HWND hCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           cancelX, y, actBtnW, actBtnH,
                                           hwnd, (HMENU)IDC_BTN_CANCEL, g_st.hInst, NULL);
            SendMessageW(hCancel, WM_SETFONT, (WPARAM)g_st.hFontBody, TRUE);

            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);

            UINT d = g_st.dpi;
            int bannerH = ScaleDpi(78, d);
            RECT rcBanner = { 0, 0, rc.right, bannerH };
            FillRect(hdc, &rcBanner, g_st.hBrBanner);

            /* Subtle divider under banner */
            HPEN hPen = CreatePen(PS_SOLID, 1, RGB(224, 214, 172));
            HPEN hOldPen = (HPEN)SelectObject(hdc, hPen);
            MoveToEx(hdc, 0, bannerH - 1, NULL);
            LineTo(hdc, rc.right, bannerH - 1);
            SelectObject(hdc, hOldPen);
            DeleteObject(hPen);

            /* App icon in banner */
            int iconSz = ScaleDpi(44, d);
            int iconX = ScaleDpi(20, d);
            int iconY = (bannerH - iconSz) / 2;
            if (g_st.hIconLarge) {
                DrawIconEx(hdc, iconX, iconY, g_st.hIconLarge, iconSz, iconSz, 0, NULL, DI_NORMAL);
            }

            /* Title & subtitle */
            SetBkMode(hdc, TRANSPARENT);
            int textX = iconX + iconSz + ScaleDpi(14, d);

            HFONT hOldFont = (HFONT)SelectObject(hdc, g_st.hFontTitle);
            SetTextColor(hdc, RGB(30, 32, 36));
            RECT rcTitle = { textX, ScaleDpi(17, d), rc.right - ScaleDpi(16, d), ScaleDpi(44, d) };
            DrawTextW(hdc, APP_DISPLAY_NAME, -1, &rcTitle, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

            SelectObject(hdc, g_st.hFontSub);
            SetTextColor(hdc, RGB(92, 96, 104));
            RECT rcSub = { textX, ScaleDpi(44, d), rc.right - ScaleDpi(16, d), ScaleDpi(66, d) };
            DrawTextW(hdc, L"Version " APP_VERSION L"  \x2022  Ultra-lightweight desktop sticky notes",
                      -1, &rcSub, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

            SelectObject(hdc, hOldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case IDC_BTN_BROWSE:
                    BrowseForInstallDir(hwnd);
                    return 0;

                case IDC_BTN_INSTALL: {
                    wchar_t dir[MAX_PATH] = {0};
                    GetWindowTextW(g_st.hwndDir, dir, MAX_PATH);
                    bool sm = (SendMessageW(g_st.hwndChkStartMenu, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    bool dt = (SendMessageW(g_st.hwndChkDesktop, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    bool as = (SendMessageW(g_st.hwndChkAutostart, BM_GETCHECK, 0, 0) == BST_CHECKED);
                    bool la = (SendMessageW(g_st.hwndChkLaunch, BM_GETCHECK, 0, 0) == BST_CHECKED);

                    wchar_t err[512] = {0};
                    if (PerformInstall(dir, sm, dt, as, la, false, err, 512)) {
                        wchar_t msg[512] = {0};
                        _snwprintf(msg, 512,
                                   L"LSN (Lightweight Sticky Notes) v%s has been installed to:\n%s",
                                   APP_VERSION, dir);
                        MessageBoxW(hwnd, msg, L"Installation Complete", MB_OK | MB_ICONINFORMATION);
                        DestroyWindow(hwnd);
                    } else {
                        MessageBoxW(hwnd, err, L"Installation Failed", MB_OK | MB_ICONERROR);
                    }
                    return 0;
                }

                case IDC_BTN_CANCEL:
                    DestroyWindow(hwnd);
                    return 0;
            }
            break;
        }

        case WM_DESTROY:
            if (g_st.hFontTitle) DeleteObject(g_st.hFontTitle);
            if (g_st.hFontSub) DeleteObject(g_st.hFontSub);
            if (g_st.hFontBody) DeleteObject(g_st.hFontBody);
            if (g_st.hBrBanner) DeleteObject(g_st.hBrBanner);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShowCmd) {
    (void)hPrev; (void)lpCmdLine; (void)nShowCmd;

    /* Per-Monitor V2 DPI awareness */
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        typedef BOOL (WINAPI *PFN_SetDpiCtx)(DPI_AWARENESS_CONTEXT);
        PFN_SetDpiCtx pSetDpi = (PFN_SetDpiCtx)(void *)GetProcAddress(hUser, "SetProcessDpiAwarenessContext");
        if (pSetDpi) pSetDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    g_st.hInst = hInst;
    g_st.dpi = GetSystemDpiCompat();
    GetDefaultInstallDir(g_st.installDir, MAX_PATH);

    /* Parse CLI arguments */
    bool silent = false;
    bool uninstall = false;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        /* If invoked as Uninstall.exe directly, enter uninstall mode */
        const wchar_t *base = wcsrchr(argv[0], L'\\');
        base = base ? (base + 1) : argv[0];
        if (_wcsicmp(base, L"Uninstall.exe") == 0) {
            uninstall = true;
        }
        for (int i = 1; i < argc; i++) {
            if (_wcsicmp(argv[i], L"/S") == 0 || _wcsicmp(argv[i], L"--silent") == 0) {
                silent = true;
            } else if (_wcsicmp(argv[i], L"--uninstall") == 0 || _wcsicmp(argv[i], L"/U") == 0) {
                uninstall = true;
            } else if (_wcsnicmp(argv[i], L"/D=", 3) == 0) {
                wcsncpy(g_st.installDir, argv[i] + 3, MAX_PATH - 1);
            } else if (_wcsnicmp(argv[i], L"--dir=", 6) == 0) {
                wcsncpy(g_st.installDir, argv[i] + 6, MAX_PATH - 1);
            }
        }
        LocalFree(argv);
    }

    if (uninstall) {
        int rc = RunUninstaller(silent);
        CoUninitialize();
        return rc;
    }

    if (silent) {
        wchar_t err[512] = {0};
        bool ok = PerformInstall(g_st.installDir, true, false, false, false, true, err, 512);
        CoUninitialize();
        return ok ? 0 : 1;
    }

    g_st.hIconLarge = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_SETUP), IMAGE_ICON,
                                        ScaleDpi(48, g_st.dpi), ScaleDpi(48, g_st.dpi), 0);
    g_st.hIconSmall = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_SETUP), IMAGE_ICON,
                                        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SetupWndProc;
    wc.hInstance = hInst;
    wc.hIcon = g_st.hIconLarge;
    wc.hIconSm = g_st.hIconSmall;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"LSN_SetupWindow_v1";
    if (!RegisterClassExW(&wc)) {
        CoUninitialize();
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, ScaleDpi(460, g_st.dpi), ScaleDpi(322, g_st.dpi) };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;

    RECT wa = { 0, 0, 1280, 720 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = wa.left + ((wa.right - wa.left) - winW) / 2;
    int y = wa.top + ((wa.bottom - wa.top) - winH) / 2;

    g_st.hwndMain = CreateWindowExW(
        0, wc.lpszClassName, L"LSN Setup — v" APP_VERSION,
        style, x, y, winW, winH,
        NULL, NULL, hInst, NULL
    );
    if (!g_st.hwndMain) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(g_st.hwndMain, SW_SHOWNORMAL);
    UpdateWindow(g_st.hwndMain);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_st.hwndMain, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (g_st.hIconLarge) DestroyIcon(g_st.hIconLarge);
    if (g_st.hIconSmall) DestroyIcon(g_st.hIconSmall);
    CoUninitialize();
    return 0;
}

/* Minimal zero-CRT startup for ultra-lightweight native Win32 builds.
 * Eliminates C runtime DLL dependencies and startup overhead while remaining
 * 100% compliant with the Windows x64 ABI. */
#include "lsn.h"

#ifdef __GNUC__
#define LSN_CRT_FN __attribute__((used, optimize("no-tree-loop-distribute-patterns")))
#else
#define LSN_CRT_FN
#endif

LSN_CRT_FN void *memset(void *dst, int val, size_t n) {
    unsigned char *p = (unsigned char *)dst;
    unsigned char v = (unsigned char)val;
    while (n--) *p++ = v;
    return dst;
}

LSN_CRT_FN void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}

LSN_CRT_FN void *memmove(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else if (d > s) {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

LSN_CRT_FN size_t strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

extern int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nShowCmd);

void WINAPI LsnEntry(void) {
    LPWSTR cmd = GetCommandLineW();
    if (cmd) {
        if (*cmd == L'"') {
            cmd++;
            while (*cmd && *cmd != L'"') cmd++;
            if (*cmd == L'"') cmd++;
        } else {
            while (*cmd && *cmd != L' ' && *cmd != L'\t') cmd++;
        }
        while (*cmd == L' ' || *cmd == L'\t') cmd++;
    } else {
        cmd = (LPWSTR)L"";
    }

    int rc = wWinMain(GetModuleHandleW(NULL), NULL, cmd, SW_SHOWDEFAULT);
    ExitProcess((UINT)rc);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL: was Programme fuer Windows 95 ausserdem importieren
 * (docs/WIN32S.md "Stand C1"). Konsole gibt es nicht, asynchrone Dateien auch
 * nicht; Unicode-Funktionen gehen, wo Windows 95 sie hatte, sonst melden sie
 * wie dort "nicht vorhanden". Selten
 * gebrauchte Funktionen von GDI32 und USER32: k32lazy.c.
 */
#include "k32.h"
#include <winnls.h>

#define NOCON(n, args) K32 BOOL WINAPI n args { return fail(ERROR_INVALID_HANDLE); }
NOCON(GetConsoleCursorInfo, (HANDLE h, PCONSOLE_CURSOR_INFO i))
NOCON(SetConsoleCursorInfo, (HANDLE h, const CONSOLE_CURSOR_INFO *i))
NOCON(GetConsoleScreenBufferInfo, (HANDLE h, PCONSOLE_SCREEN_BUFFER_INFO i))
NOCON(SetConsoleCursorPosition, (HANDLE h, COORD c))
NOCON(FillConsoleOutputAttribute, (HANDLE h, WORD a, DWORD n, COORD c, LPDWORD k))
NOCON(FillConsoleOutputCharacterA, (HANDLE h, CHAR a, DWORD n, COORD c, LPDWORD k))
NOCON(SetConsoleScreenBufferSize, (HANDLE h, COORD c))
NOCON(SetConsoleWindowInfo, (HANDLE h, BOOL a, const SMALL_RECT *r))
NOCON(WriteConsoleOutputA, (HANDLE h, const CHAR_INFO *b, COORD s, COORD c, PSMALL_RECT r))
NOCON(ReadConsoleOutputA, (HANDLE h, PCHAR_INFO b, COORD s, COORD c, PSMALL_RECT r))
NOCON(ReadConsoleOutputAttribute, (HANDLE h, LPWORD b, DWORD n, COORD c, LPDWORD k))
NOCON(ReadConsoleOutputCharacterA, (HANDLE h, LPSTR b, DWORD n, COORD c, LPDWORD k))
NOCON(WriteConsoleOutputAttribute, (HANDLE h, const WORD *b, DWORD n, COORD c, LPDWORD k))
NOCON(WriteConsoleOutputCharacterA, (HANDLE h, LPCSTR b, DWORD n, COORD c, LPDWORD k))
NOCON(ScrollConsoleScreenBufferA, (HANDLE h, const SMALL_RECT *r, const SMALL_RECT *c, COORD d, const CHAR_INFO *f))
NOCON(GetNumberOfConsoleMouseButtons, (LPDWORD n))
NOCON(SetConsoleTextAttribute, (HANDLE h, WORD a))
NOCON(SetConsoleTitleA, (LPCSTR t))
K32 COORD WINAPI GetLargestConsoleWindowSize(HANDLE h)
{
    COORD c;
    (void)h;
    err(ERROR_INVALID_HANDLE);
    c.X = c.Y = 0;
    return c;
}

/* ---- Rohre, asynchrone Dateien ----------------------------------------------- */
K32 BOOL WINAPI PeekNamedPipe(HANDLE h, LPVOID b, DWORD n, LPDWORD k, LPDWORD all, LPDWORD left)
{
    (void)h; (void)b; (void)n; (void)k; (void)all; (void)left;
    return fail(ERROR_INVALID_HANDLE);
}
K32 BOOL WINAPI ReadFileEx(HANDLE h, LPVOID b, DWORD n, LPOVERLAPPED o, LPOVERLAPPED_COMPLETION_ROUTINE f)
{
    (void)h; (void)b; (void)n; (void)o; (void)f;
    return fail(ERROR_CALL_NOT_IMPLEMENTED);
}
K32 BOOL WINAPI WriteFileEx(HANDLE h, LPCVOID b, DWORD n, LPOVERLAPPED o, LPOVERLAPPED_COMPLETION_ROUTINE f)
{
    (void)h; (void)b; (void)n; (void)o; (void)f;
    return fail(ERROR_CALL_NOT_IMPLEMENTED);
}
/* ReadFile und WriteFile sind immer schon fertig */
K32 BOOL WINAPI GetOverlappedResult(HANDLE h, LPOVERLAPPED o, LPDWORD n, BOOL wait)
{
    (void)h; (void)wait;
    *n = o->InternalHigh;
    return TRUE;
}

/* ---- Warten, Prozesse ------------------------------------------------------------ */
K32 DWORD WINAPI SleepEx(DWORD ms, BOOL al) { (void)al; Sleep(ms); return 0; }
K32 DWORD WINAPI WaitForSingleObjectEx(HANDLE h, DWORD ms, BOOL al) { (void)al; return WaitForSingleObject(h, ms); }
K32 DWORD WINAPI WaitForMultipleObjectsEx(DWORD n, const HANDLE *h, BOOL all, DWORD ms, BOOL al)
{
    (void)al;
    return WaitForMultipleObjects(n, h, all, ms);
}
K32 BOOL WINAPI SetPriorityClass(HANDLE h, DWORD c) { (void)h; (void)c; return TRUE; }
K32 BOOL WINAPI FlushInstructionCache(HANDLE h, LPCVOID p, SIZE_T n) { (void)h; (void)p; (void)n; return TRUE; }
K32 BOOL WINAPI TerminateThread(HANDLE h, DWORD rc)
{
    if (h == GetCurrentThread())
        ExitThread(rc);
    return fail(ERROR_INVALID_HANDLE);
}
K32 BOOL WINAPI GetThreadContext(HANDLE h, LPCONTEXT c) { (void)h; (void)c; return fail(ERROR_INVALID_HANDLE); }
K32 HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES sa, BOOL man, BOOL set, LPCWSTR n)
{
    (void)n;
    return CreateEventA(sa, man, set, 0);
}

/* USER32: der Lader (k32ldr.c) nimmt die Namen auch fuer andere DLLs */
static FARPROC user(LPCSTR n)
{
    static HMODULE u;
    if (!u)
        u = LoadLibraryA("USER32");
    return u ? GetProcAddress(u, n) : 0;
}
/* wartet auch auf Eingaben und Nachrichten */
K32 DWORD WINAPI MsgWaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms, DWORD mask)
{
    DWORD (WINAPI *qs)(UINT) = (DWORD (WINAPI *)(UINT))user("GetQueueStatus");
    u32 t0 = GetTickCount(), r;
    if (n >= MAXIMUM_WAIT_OBJECTS || !qs) {
        err(ERROR_INVALID_PARAMETER);
        return WAIT_FAILED;
    }
    for (;;) {
        if (n && !all && (r = WaitForMultipleObjects(n, h, FALSE, 0)) != WAIT_TIMEOUT)
            return r;
        if (HIWORD(qs(mask)) && (!all || !n || WaitForMultipleObjects(n, h, TRUE, 0) != WAIT_TIMEOUT))
            return WAIT_OBJECT_0 + n;
        if (GetTickCount() - t0 >= ms)
            return WAIT_TIMEOUT;
        Sleep(ms > 60 ? 56 : 0);
    }
}
/* Programme starten hier erst, wenn der Rufer abgibt: ein paar Runden warten,
   dann hat das neue seine Fenster */
K32 DWORD WINAPI WaitForInputIdle(HANDLE h, DWORD ms)
{
    if (WaitForSingleObject(h, ms > 300 ? 300 : ms) == WAIT_FAILED)
        return WAIT_FAILED;
    return 0;
}

/* ---- Unicode ------------------------------------------------------------------------ */
#define W2A(w, b) (WideCharToMultiByte(CP_ACP, 0, w, -1, b, sizeof(b), 0, 0), (b)[sizeof(b) - 1] = 0, b)
static LPCSTR wres(LPCWSTR w, char *b, int n)   /* Name oder Nummer        */
{
    if ((u32)w < 0x10000)
        return (LPCSTR)w;
    WideCharToMultiByte(CP_ACP, 0, w, -1, b, n, 0, 0);
    b[n - 1] = 0;
    return b;
}
K32 HRSRC WINAPI FindResourceW(HMODULE h, LPCWSTR name, LPCWSTR type)
{
    char a[128], b[128];
    return FindResourceA(h, wres(name, a, sizeof(a)), wres(type, b, sizeof(b)));
}
K32 HMODULE WINAPI LoadLibraryW(LPCWSTR n)
{
    char b[MAX_PATH];
    return LoadLibraryA(W2A(n, b));
}
K32 ATOM WINAPI GlobalAddAtomW(LPCWSTR n)
{
    char b[256];
    return GlobalAddAtomA(wres(n, b, sizeof(b)));
}
K32 BOOL WINAPI IsBadStringPtrW(LPCWSTR s, UINT_PTR n)
{
    u32 a = (u32)s;
    for (; n; n--, a += 2) {
        if ((a == (u32)s || (a & 0xFFF) < 2) && IsBadReadPtr((void *)a, 2))
            return TRUE;
        if (!*(const WCHAR *)a)
            break;
    }
    return FALSE;
}
static int cmpw(LPCWSTR a, LPCWSTR b, u32 fl)
{
    if (!a || !b)
        return a ? 1 : b ? -1 : 0;
    return CompareStringW(LOCALE_USER_DEFAULT, fl, a, -1, b, -1) - 2;
}
K32 int WINAPI lstrcmpW(LPCWSTR a, LPCWSTR b) { return cmpw(a, b, 0); }
K32 int WINAPI lstrcmpiW(LPCWSTR a, LPCWSTR b) { return cmpw(a, b, NORM_IGNORECASE); }

#define NOWIDE(t, bad, n, args) K32 t WINAPI n args { err(ERROR_CALL_NOT_IMPLEMENTED); return (t)(bad); }
NOWIDE(DWORD, 0, GetProfileStringW, (LPCWSTR a, LPCWSTR b, LPCWSTR c, LPWSTR d, DWORD n))
NOWIDE(DWORD, 0, FormatMessageW, (DWORD f, LPCVOID s, DWORD i, DWORD l, LPWSTR b, DWORD n, va_list *a))
/* USER32 */
NOWIDE(u32, 0, LoadStringW, (HANDLE h, UINT i, LPWSTR b, int n))
NOWIDE(u32, 0, GetPropW, (HWND h, LPCWSTR s))
NOWIDE(u32, 0, SetPropW, (HWND h, LPCWSTR s, HANDLE v))
NOWIDE(u32, 0, RemovePropW, (HWND h, LPCWSTR s))
NOWIDE(u32, 0, SetWindowsHookExW, (int i, FARPROC f, HANDLE h, DWORD t))
NOWIDE(u32, 0, SendMessageW, (HWND h, UINT m, WPARAM w, LPARAM l))
NOWIDE(u32, 0, CallWindowProcW, (FARPROC f, HWND h, UINT m, WPARAM w, LPARAM l))
NOWIDE(u32, 0, DefWindowProcW, (HWND h, UINT m, WPARAM w, LPARAM l))
NOWIDE(u32, 0, GetClassNameW, (HWND h, LPWSTR b, int n))
NOWIDE(u32, 0, DrawTextW, (HANDLE h, LPCWSTR s, int n, LPRECT r, UINT f))
NOWIDE(u32, 0, GetWindowTextW, (HWND h, LPWSTR b, int n))
NOWIDE(u32, 0, SetWindowLongW, (HWND h, int i, LONG v))
NOWIDE(u32, 0, GetWindowLongW, (HWND h, int i))
NOWIDE(u32, 0, GetClassInfoW, (HANDLE h, LPCWSTR s, LPVOID c))
NOWIDE(u32, 0, wvsprintfW, (LPWSTR b, LPCWSTR f, va_list a))
NOWIDE(u32, 0, AppendMenuW, (HANDLE m, UINT f, UINT i, LPCWSTR s))
NOWIDE(u32, 0, SetDlgItemTextW, (HWND h, int i, LPCWSTR s))
NOWIDE(u32, 0, WinHelpW, (HWND h, LPCWSTR s, UINT c, DWORD d))
NOWIDE(u32, -1, DialogBoxParamW, (HANDLE h, LPCWSTR s, HWND p, FARPROC f, LPARAM l))
NOWIDE(u32, 0, FindWindowW, (LPCWSTR a, LPCWSTR b))
NOWIDE(SHORT, -1, VkKeyScanW, (WCHAR c))
NOWIDE(u32, 0, GetClipboardFormatNameW, (UINT f, LPWSTR b, int n))
K32 LPWSTR WINAPI CharNextW(LPCWSTR p) { return (LPWSTR)(*p ? p + 1 : p); }
K32 DWORD WINAPI CharLowerBuffW(LPWSTR s, DWORD n)
{
    return LCMapStringW(LOCALE_USER_DEFAULT, LCMAP_LOWERCASE, s, n, s, n);
}
K32 DWORD WINAPI CharUpperBuffW(LPWSTR s, DWORD n)
{
    return LCMapStringW(LOCALE_USER_DEFAULT, LCMAP_UPPERCASE, s, n, s, n);
}
/* cdecl, daher nicht als NOWIDE */
K32 int WINAPIV wsprintfW(LPWSTR out, LPCWSTR f, ...)
{
    (void)f;
    err(ERROR_CALL_NOT_IMPLEMENTED);
    *out = 0;
    return 0;
}

/* ---- andere DLLs: gibt es bei Windows 95 nicht oder hier nicht -------------------------- */
NOWIDE(BOOL, 0, RegisterHotKey, (HWND h, int i, UINT m, UINT v))
NOWIDE(BOOL, 0, AttachThreadInput, (DWORD a, DWORD b, BOOL c))
K32 BOOL WINAPI SetKeyboardState(LPBYTE k) { (void)k; return TRUE; }    /* wie die Win16-Seite */
/* SHELL32: kein Feld fuer Symbole in einer Leiste */
NOWIDE(BOOL, 0, Shell_NotifyIconA, (DWORD m, void *d))
K32 BOOL WINAPI SHGetPathFromIDListA(const void *id, LPSTR p);
K32 BOOL WINAPI SHGetPathFromIDList(const void *id, LPSTR p) { return SHGetPathFromIDListA(id, p); }
/* ADVAPI32 */
K32 BOOL WINAPI GetUserNameA(LPSTR b, LPDWORD n)
{
    char t[64];
    u32 k;
    if (!GetEnvironmentVariableA("USERNAME", t, sizeof(t)) && !GetEnvironmentVariableA("USER", t, sizeof(t)))
        scpy(t, "USER", sizeof(t));
    k = slen(t) + 1;
    if (*n < k) {
        *n = k;
        return fail(ERROR_MORE_DATA);
    }
    scpy(b, t, k);
    *n = k;
    return TRUE;
}
#define KEY u32 k, LPCWSTR s
NOWIDE(LONG, 120, RegCreateKeyW, (KEY, u32 *o))
NOWIDE(LONG, 120, RegOpenKeyW, (KEY, u32 *o))
NOWIDE(LONG, 120, RegOpenKeyExW, (KEY, DWORD r, DWORD a, u32 *o))
NOWIDE(LONG, 120, RegQueryValueW, (KEY, LPWSTR b, PLONG n))
NOWIDE(LONG, 120, RegQueryValueExW, (KEY, LPDWORD r, LPDWORD t, LPBYTE b, LPDWORD n))
NOWIDE(LONG, 120, RegSetValueW, (KEY, DWORD t, LPCWSTR b, DWORD n))
NOWIDE(LONG, 120, RegSetValueExW, (KEY, DWORD r, DWORD t, const BYTE *b, DWORD n))
NOWIDE(LONG, 120, RegEnumKeyW, (u32 k, DWORD i, LPWSTR b, DWORD n))
NOWIDE(LONG, 120, RegEnumKeyExW, (u32 k, DWORD i, LPWSTR b, LPDWORD n, LPDWORD r, LPWSTR c, LPDWORD m, PFILETIME t))
NOWIDE(LONG, 120, RegEnumValueW, (u32 k, DWORD i, LPWSTR b, LPDWORD n, LPDWORD r, LPDWORD t, LPBYTE d, LPDWORD m))
NOWIDE(LONG, 120, RegDeleteKeyW, (KEY))
NOWIDE(LONG, 120, RegDeleteValueW, (KEY))
NOWIDE(LONG, 120, RegConnectRegistryA, (LPCSTR m, u32 k, u32 *o))
NOWIDE(LONG, 120, RegLoadKeyA, (u32 k, LPCSTR s, LPCSTR f))
NOWIDE(LONG, 120, RegUnLoadKeyA, (u32 k, LPCSTR s))
NOWIDE(LONG, 120, RegSaveKeyA, (u32 k, LPCSTR f, void *a))
NOWIDE(LONG, 120, RegReplaceKeyA, (u32 k, LPCSTR s, LPCSTR n, LPCSTR o))
NOWIDE(LONG, 120, RegRestoreKeyA, (u32 k, LPCSTR f, DWORD fl))
NOWIDE(LONG, 120, RegGetKeySecurity, (u32 k, DWORD i, void *d, LPDWORD n))
NOWIDE(LONG, 120, RegSetKeySecurity, (u32 k, DWORD i, void *d))

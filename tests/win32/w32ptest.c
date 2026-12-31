/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s: Pipes und Textprogramme mit umgeleiteter Ausgabe (docs/WIN32S.md).
 * Schreibt W32PTEST.LOG; Sollwerte in tests/win32/soll-p.txt von Hand (die
 * gestarteten Programme gibt es nur unter AT-DOS, daher kein Wine-Lauf).
 */
#include <windows.h>

static HANDLE lf;
static void __cdecl val(const char *f, ...)
{
    char b[900];
    DWORD n;
    va_list a;
    va_start(a, f);
    wvsprintfA(b, f, a);
    va_end(a);
    lstrcatA(b, "\r\n");
    WriteFile(lf, b, lstrlenA(b), &n, 0);
}
static char big[20000];
static DWORD WINAPI t_write(LPVOID p)
{
    DWORD n = 0;
    WriteFile((HANDLE)p, big, sizeof(big), &n, 0);
    CloseHandle((HANDLE)p);
    return n;
}
static void own(void)
{
    HANDLE r, w, w2, t;
    DWORD n = 0, k, sum = 0, bad = 0, id, i;
    char b[600];
    k = CreatePipe(&r, &w, 0, 0);
    val("CreatePipe %d", k);
    val("Art %u %u", GetFileType(r), GetFileType(w));
    k = WriteFile(w, "Hallo", 5, &n, 0);
    val("Schreiben %d %u", k, n);
    i = PeekNamedPipe(r, 0, 0, 0, &k, 0);
    val("Peek %d %u", i, k);
    k = ReadFile(r, b, 3, &n, 0);
    val("Lesen %d %u %.3s", k, n, b);
    k = ReadFile(r, b, sizeof(b), &n, 0);
    val("Rest %d %u %.2s", k, n, b);
    k = ReadFile(w, b, 1, &n, 0);
    val("falsches Ende %d %u", k, GetLastError());
    k = DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), &w2, 0, TRUE, DUPLICATE_SAME_ACCESS);
    val("Kopie %d", k);
    CloseHandle(w);
    k = WriteFile(w2, "xy", 2, &n, 0);
    val("ueber die Kopie %d %u", k, n);
    CloseHandle(w2);
    k = ReadFile(r, b, sizeof(b), &n, 0);
    val("nach dem Schliessen %d %u", k, n);
    k = ReadFile(r, b, sizeof(b), &n, 0);
    val("Ende %d %u %u", k, n, GetLastError());
    CloseHandle(r);
    CreatePipe(&r, &w, 0, 0);
    CloseHandle(r);
    k = WriteFile(w, "a", 1, &n, 0);
    val("niemand liest %d", k);
    CloseHandle(w);
    for (i = 0; i < sizeof(big); i++)
        big[i] = (char)(i * 7 + i / 256);
    CreatePipe(&r, &w, 0, 0);
    t = CreateThread(0, 0, t_write, w, 0, &id);
    while (ReadFile(r, b, sizeof(b), &n, 0) && n) {
        for (i = 0; i < n; i++)
            bad += b[i] != big[sum + i];
        sum += n;
    }
    WaitForSingleObject(t, 10000);
    GetExitCodeThread(t, &k);
    val("Thread schreibt %u, gelesen %u, falsch %u", k, sum, bad);
    CloseHandle(r);
    CloseHandle(t);
}
/* mode 1: STARTF_USESTDHANDLES, 0: SetStdHandle */
static void run(const char *cmd, const char *in, int mode)
{
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    HANDLE r, w, ir = 0, iw = 0;
    char b[2000], c[200];
    DWORD n, o = 0, rc = 0, i;
    BOOL ok;
    CreatePipe(&r, &w, 0, 0);
    if (in)
        CreatePipe(&ir, &iw, 0, 0);
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (mode) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = ir;
        si.hStdOutput = si.hStdError = w;
    } else {
        SetStdHandle(STD_INPUT_HANDLE, ir);
        SetStdHandle(STD_OUTPUT_HANDLE, w);
        SetStdHandle(STD_ERROR_HANDLE, w);
    }
    lstrcpyA(c, cmd);
    ok = CreateProcess(0, c, 0, 0, TRUE, 0, 0, 0, &si, &pi);
    SetStdHandle(STD_INPUT_HANDLE, 0);
    SetStdHandle(STD_OUTPUT_HANDLE, 0);
    SetStdHandle(STD_ERROR_HANDLE, 0);
    CloseHandle(w);
    if (in) {
        CloseHandle(ir);
        WriteFile(iw, in, lstrlenA(in), &n, 0);
        CloseHandle(iw);
    }
    val("--- %s: %d", cmd, ok);
    if (!ok) {
        val("Fehler %u", GetLastError());
        CloseHandle(r);
        return;
    }
    while (o < sizeof(b) - 1 && ReadFile(r, b + o, sizeof(b) - 1 - o, &n, 0) && n)
        o += n;
    b[o] = 0;
    for (i = 0; i < o; i++)
        if (b[i] == '\r' || b[i] == '\n')
            b[i] = '|';
    val("%s", b);
    val("Warten %u", WaitForSingleObject(pi.hProcess, 20000));
    GetExitCodeProcess(pi.hProcess, &rc);
    val("Rueckgabewert %u", rc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(r);
}
static DWORD WINAPI t_zu(LPVOID p)
{
    Sleep(100);
    CloseHandle(*(HANDLE *)p);          /* der Griff, auf den main wartet */
    Sleep(100);
    return 0;
}
static int id_ok;
static void warten(void)
{
    static HANDLE t;
    DWORD id;
    t = CreateThread(0, 0, t_zu, &t, 0, &id);
    val("Griff beim Warten zu: %u", WaitForSingleObject(t, 5000));
}
/* ein Programm, das auf eine Eingabe wartet, von aussen beenden */
static void abbruch(int wie)
{
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    HANDLE r, w;
    DWORD rc;
    CreatePipe(&r, &w, 0, 0);
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = r;
    val("Abbruch %d: %d", wie, CreateProcess(0, "C:\\DOS\\COMMAND\\SORT.EXE", 0, 0, TRUE, 0, 0, 0, &si, &pi));
    val("laeuft %u", WaitForSingleObject(pi.hProcess, 500));
    if (wie)
        id_ok = GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pi.dwProcessId);
    else
        id_ok = TerminateProcess(pi.hProcess, 1);
    val("beenden %d", id_ok);
    rc = WaitForSingleObject(pi.hProcess, 5000);
    val("Warten %u", rc);
    GetExitCodeProcess(pi.hProcess, &rc);
    val("Rueckgabewert %u", rc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(r);
    CloseHandle(w);
}
int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cl, int show)
{
    HANDLE h;
    DWORD n;
    int i;
    lf = CreateFile("C:\\W32PTEST.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    own();
    h = CreateFile("C:\\W32PT.BAT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    lstrcpyA(big, "@ECHO OFF\r\nECHO Text %1 %W32PT%\r\nC:\\W32PT.COM\r\n");
    WriteFile(h, big, lstrlenA(big), &n, 0);
    CloseHandle(h);
    h = CreateFile("C:\\W32PT.COM", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    WriteFile(h, "\xB8\x03\x4C\xCD\x21", 5, &n, 0);     /* Rueckgabewert 3 */
    CloseHandle(h);
    SetEnvironmentVariable("W32PT", "50% gesetzt");
    run("C:\\W32PT.BAT eins", 0, 1);
    run("C:\\W32PT.BAT zwei", 0, 0);
    run("C:\\CMD.EXE /C ECHO %W32PT%", 0, 1);
    run("C:\\DOS\\COMMAND\\SORT.EXE", "drei\r\neins\r\nzwei\r\n", 1);
    run("C:\\GIBTS\\NICHT.EXE", 0, 1);
    for (i = 0; i < 10; i++)            /* Plaetze werden wieder frei     */
        run("C:\\CMD.EXE /C ECHO nochmal", 0, 1);
    /* Win32-Textprogramm, das selbst wieder eines startet; das Ereignis
       wird vererbt */
    {
        SECURITY_ATTRIBUTES sa = { sizeof(sa), 0, TRUE };
        char c[60];
        HANDLE ev = CreateEvent(&sa, TRUE, FALSE, 0);
        SetEvent(ev);
        wsprintf(c, "C:\\DEMO\\W32PCON.EXE %u", (DWORD)ev);
        run(c, 0, 1);
        CloseHandle(ev);
    }
    warten();
    abbruch(0);
    abbruch(1);
    DeleteFile("C:\\W32PT.BAT");
    DeleteFile("C:\\W32PT.COM");
    val("fertig");
    CloseHandle(lf);
    return 0;
}

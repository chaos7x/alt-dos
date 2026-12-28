/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Win32-Textprogramm ohne Fenster fuer W32PTEST: schreibt seine Befehlszeile
   und W32PT auf die geerbte Ausgabe, wartet auf das vererbte Ereignis, dessen
   Griff in der Befehlszeile steht, und endet mit 7. Dazu ein Programm, das ein
   DOS-Programm mit denselben Handles startet (wie NTSPAWN von Visual C++) */
#include <windows.h>

static void put(const char *s)
{
    DWORD n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, lstrlenA(s), &n, 0);
}
int main(void)
{
    char v[80], *p = GetCommandLine();
    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    DWORD h = 0;
    while (*p && *p != ' ')
        p++;
    while (*p == ' ')
        p++;
    while (*p >= '0' && *p <= '9')
        h = h * 10 + *p++ - '0';
    v[0] = 0;
    GetEnvironmentVariable("W32PT", v, sizeof(v));
    put("Kind: ");
    put(v);
    put("\r\n");
    put(WaitForSingleObject((HANDLE)h, 5000) == WAIT_OBJECT_0 ? "Ereignis\r\n" : "kein Ereignis\r\n");
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (CreateProcess(0, "CMD.EXE /C C:\\W32PT.BAT Enkel", 0, 0, TRUE, 0, 0, 0, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 20000);
        GetExitCodeProcess(pi.hProcess, &h);
        ExitProcess(h + 4);
    }
    return 1;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Pruef-DLL zu W32KTEST (docs/WIN32S.md): dieselbe Wunschadresse wie das
   EXE, muss also verschoben werden; Export nach Name und nach Nummer */
#include <windows.h>

static int wert = 41;
static int *zeiger = &wert;             /* braucht eine Relokation        */
static LONG (*melder)(DWORD);

BOOL WINAPI DllEntry(HINSTANCE h, DWORD why, LPVOID res)
{
    (void)h;
    if (why == DLL_PROCESS_ATTACH)
        wert++;
    if (why == DLL_PROCESS_DETACH && melder)
        melder(res ? 2 : 1);
    return TRUE;
}
int WINAPI DllWert(void) { return *zeiger; }
int WINAPI DllAdd(int a, int b) { return a + b; }       /* nur Nummer 7   */
void WINAPI DllMelder(LONG (*f)(DWORD)) { melder = f; }

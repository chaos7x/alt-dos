/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CPLTEST.CPL - Pruefmodul der Systemsteuerung (nur Platte, \DEMO): zum
 * Ausprobieren nach \DOS\SYSTEM kopieren. Bereich 0 meldet sich in der
 * alten Form (CPL_INQUIRE), Bereich 1 in der neuen (CPL_NEWINQUIRE).
 * Bereich 1 zeigt die Reihenfolge der Nachrichten bis dahin.
 */
#include <windows.h>
typedef struct { int idIcon, idName, idInfo; LONG lData; } CPLINFO;
typedef struct {
    DWORD dwSize, dwFlags, dwHelpContext;
    LONG  lData;
    HICON hIcon;
    char  szName[32], szInfo[64], szHelpFile[128];
} NEWCPLINFO;
static HINSTANCE inst;
static char spur[80];
static int ns;

int FAR PASCAL LibMain(HINSTANCE hi, WORD ds, WORD heap, LPSTR cmd)
{
    (void)ds; (void)heap; (void)cmd;
    inst = hi;
    return 1;
}
BOOL CALLBACK __export DlgProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)l;
    if (m == WM_INITDIALOG) {
        SetDlgItemText(h, 10, spur);
        return TRUE;
    }
    if (m == WM_COMMAND && (w == IDOK || w == IDCANCEL)) {
        EndDialog(h, w);
        return TRUE;
    }
    return FALSE;
}
LONG CALLBACK __export CPlApplet(HWND h, UINT m, LPARAM p1, LPARAM p2)
{
    if (ns < sizeof(spur) - 3) {
        spur[ns++] = (char)('0' + m);
        spur[ns++] = ' ';
    }
    switch (m) {
    case 1: return 1;                           /* CPL_INIT               */
    case 2: return 2;                           /* CPL_GETCOUNT           */
    case 3:                                     /* CPL_INQUIRE            */
        if (p1 == 0) {
            CPLINFO FAR *c = (CPLINFO FAR *)p2;
            c->idIcon = 20;
            c->idName = 1;
            c->idInfo = 2;
            c->lData = 0x12345678L;
        }
        break;
    case 8:                                     /* CPL_NEWINQUIRE         */
        if (p1 == 1) {
            NEWCPLINFO FAR *n = (NEWCPLINFO FAR *)p2;
            n->dwSize = sizeof(*n);
            n->lData = 0x87654321L;
            n->hIcon = LoadIcon(inst, MAKEINTRESOURCE(10));
            lstrcpy(n->szName, "&Nachrichten");
            lstrcpy(n->szInfo, "Zeigt die Nachrichten an das Modul.");
        }
        break;
    case 5:                                     /* CPL_DBLCLK             */
        if (p1 == 0)
            MessageBox(h, p2 == 0x12345678L ? "lData stimmt." : "lData FALSCH", "CPLTEST",
                       MB_OK | MB_ICONINFORMATION);
        else if (p2 == 0x87654321L)
            DialogBox(inst, "SPUR", h, (DLGPROC)DlgProc);
        break;
    }
    return 0;
}

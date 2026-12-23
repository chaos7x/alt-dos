/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CPLRUN - Helfer der Systemsteuerung fuer fremde Module (.CPL, Win16-DLL
 * mit CPlApplet). Win16-Programm ohne Laufzeitbibliothek (w16crt.asm);
 * gestartet nur von CONTROL.EXE (apps/ctl_cpl.c):
 *
 *   CPLRUN /L fenster stand datei   Bereiche abfragen -> CONTROL.INI
 *   CPLRUN /O fenster nummer datei  Bereich oeffnen (CPL_DBLCLK)
 *
 * Ablauf und Nachrichten nach dem Windows-3.1-SDK (CPL.H): INIT, GETCOUNT,
 * NEWINQUIRE/INQUIRE, DBLCLK, STOP je Bereich, EXIT. Eigener Code.
 */
#include <windows.h>

#define CPL_INIT        1
#define CPL_GETCOUNT    2
#define CPL_INQUIRE     3
#define CPL_DBLCLK      5
#define CPL_STOP        6
#define CPL_EXIT        7
#define CPL_NEWINQUIRE  8
#define WM_CPLRUN       (WM_USER + 100) /* wie apps/ctl_cpl.c             */
#define MAXAPP          17

typedef struct { int idIcon, idName, idInfo; LONG lData; } CPLINFO;
typedef struct {
    DWORD dwSize, dwFlags, dwHelpContext;
    LONG  lData;
    HICON hIcon;
    char  szName[32], szInfo[64], szHelpFile[128];
} NEWCPLINFO;
typedef LONG (CALLBACK *APPLET)(HWND, UINT, LPARAM, LPARAM);

static char cls[] = "AtCplRun", ini[] = "CONTROL.INI";
static char file[128], stand[24], title[40], sec[24], key[8], buf[200];
static CPLINFO ci;
static NEWCPLINFO ni;
static LONG data[MAXAPP];

/* naechstes Wort der Befehlszeile; rest: alles bis zum Ende */
static LPSTR word(LPSTR s, char *d, int n, int rest)
{
    while (*s == ' ') s++;
    while (*s && *s != '\r' && (rest || *s != ' ')) {
        if (n > 1) { *d++ = *s; n--; }
        s++;
    }
    *d = 0;
    return s;
}
static WORD zahl(const char *s)
{
    WORD v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return v;
}
static void putnum(char *d, WORD v)
{
    char t[6];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
}
/* ohne Kurzbefehl-Zeichen, Trenner und Steuerzeichen anhaengen */
static void add(char *d, const char *s, int max)
{
    int n = lstrlen(d);
    while (*s && n < max - 1) {
        if (*s != '&' && *s != '|')
            d[n++] = (BYTE)*s < ' ' ? ' ' : *s;
        s++;
    }
    d[n] = 0;
}

/* sichtbarer Dialog ueber dem unsichtbaren Besitzer o (auch verschachtelt) */
static HWND popup(HWND o)
{
    HWND w = GetWindow(o, GW_HWNDFIRST);
    int n = 0;
    while (w && n < 200) {
        if (GetWindow(w, GW_OWNER) == o && IsWindowVisible(w)) {
            o = w;
            w = GetWindow(o, GW_HWNDFIRST);
        } else
            w = GetWindow(w, GW_HWNDNEXT);
        n++;
    }
    return o;
}

/* Bereich i abfragen: ni.szName/szInfo, ci.idIcon, data[i] */
static int inquire(HWND h, APPLET ap, HINSTANCE lib, int i)
{
    BYTE *p = (BYTE *)&ni;
    int k;
    for (k = 0; k < sizeof(ni); k++) p[k] = 0;
    ci.idIcon = ci.idName = ci.idInfo = 0;
    ci.lData = 0;
    ap(h, CPL_NEWINQUIRE, i, (LPARAM)(LPSTR)&ni);
    ap(h, CPL_INQUIRE, i, (LPARAM)(LPSTR)&ci);
    if (ni.dwSize != sizeof(ni)) {              /* nur die alte Form      */
        ni.szName[0] = ni.szInfo[0] = 0;
        ni.lData = ci.lData;
    }
    data[i] = ni.lData;
    ni.szName[sizeof(ni.szName) - 1] = 0;
    ni.szInfo[sizeof(ni.szInfo) - 1] = 0;
    if (!ni.szName[0] && ci.idName)
        LoadString(lib, ci.idName, ni.szName, sizeof(ni.szName));
    if (!ni.szInfo[0] && ci.idInfo)
        LoadString(lib, ci.idInfo, ni.szInfo, sizeof(ni.szInfo));
    return ni.szName[0] != 0;
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HWND ctl, h, o;
    HINSTANCE lib;
    APPLET ap;
    RECT r;
    int list, n, i, k, nr, rc = 2;
    WORD id;
    char *b;
    (void)show;
    cmd = word(cmd, buf, sizeof(buf), 0);
    if (buf[0] != '/' || (buf[1] != 'L' && buf[1] != 'O')) {
        MessageBox(0, "CPLRUN geh\xF6rt zur Systemsteuerung (CONTROL.EXE).", "CPLRUN",
                   MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    list = buf[1] == 'L';
    cmd = word(cmd, buf, sizeof(buf), 0);
    ctl = (HWND)zahl(buf);
    cmd = word(cmd, stand, sizeof(stand), 0);   /* bzw. Nummer            */
    word(cmd, file, sizeof(file), 1);
    nr = zahl(stand);
    for (b = file, i = 0; file[i]; i++)
        if (file[i] == '\\' || file[i] == ':')
            b = file + i + 1;
    /* Kennung des Bereichs im Fensterwort: der Titel ist der der System-
       steuerung, denn Module (ODBC) nehmen ihn fuer ihre Meldungen */
    for (id = (WORD)nr + 1, i = 0; b[i]; i++)
        id = id * 31 + (BYTE)b[i];
    if (!list)                                  /* schon offen: nach vorn */
        for (o = GetWindow(ctl, GW_HWNDFIRST); o; o = GetWindow(o, GW_HWNDNEXT)) {
            GetClassName(o, buf, sizeof(buf));
            if (!lstrcmpi(buf, cls) && GetWindowWord(o, 0) == id) {
                BringWindowToTop(popup(o));
                return 0;
            }
        }
    if (!hp) {
        WNDCLASS wc;
        wc.style = 0;
        wc.lpfnWndProc = DefWindowProc;
        wc.cbClsExtra = 0;
        wc.cbWndExtra = 2;
        wc.hInstance = hi;
        wc.hIcon = 0;
        wc.hCursor = LoadCursor(0, IDC_ARROW);
        wc.hbrBackground = 0;
        wc.lpszMenuName = 0;
        wc.lpszClassName = cls;
        RegisterClass(&wc);
    }
    /* unsichtbarer Besitzer an der Stelle der Systemsteuerung: die Dialoge
       des Moduls erscheinen dort */
    r.left = r.top = 100;
    r.right = r.bottom = 300;
    if (IsWindow(ctl)) {
        GetWindowRect(ctl, &r);
        GetWindowText(ctl, title, sizeof(title));
    }
    h = CreateWindow(cls, title, WS_POPUP, r.left, r.top, r.right - r.left,
                     r.bottom - r.top, 0, 0, hi, 0);
    SetWindowWord(h, 0, list ? 0 : id);
    lib = LoadLibrary(file);
    if ((UINT)lib >= 32) {
        ap = (APPLET)GetProcAddress(lib, "CPlApplet");
        if (ap && ap(h, CPL_INIT, 0, 0)) {
            n = (int)ap(h, CPL_GETCOUNT, 0, 0);
            if (n > MAXAPP)
                n = MAXAPP;
            if (list) {
                lstrcpy(sec, "CPL ");
                lstrcat(sec, b);
                WritePrivateProfileString(sec, 0, 0, ini);
            }
            for (i = k = 0; i < n; i++) {
                if (!inquire(h, ap, lib, i) || !list)
                    continue;
                putnum(buf, ci.idIcon);
                lstrcat(buf, "|");
                add(buf, ni.szName, 40);
                lstrcat(buf, "|");
                add(buf, ni.szInfo, sizeof(buf));
                putnum(key, i);
                WritePrivateProfileString(sec, key, buf, ini);
                k = i + 1;
            }
            if (list) {                         /* zuletzt: Stand, Anzahl */
                lstrcpy(buf, stand);
                lstrcat(buf, ",");
                putnum(buf + lstrlen(buf), k);
                WritePrivateProfileString("AT-DOS CPL", b, buf, ini);
                rc = 0;
            } else if (nr < n) {
                ap(h, CPL_DBLCLK, nr, data[nr]);
                rc = 0;
            }
            for (i = 0; i < n; i++)
                ap(h, CPL_STOP, i, data[i]);
            ap(h, CPL_EXIT, 0, 0);
        }
        FreeLibrary(lib);
    }
    DestroyWindow(h);
    if ((list || rc) && IsWindow(ctl))
        PostMessage(ctl, WM_CPLRUN, list ? 1 : 2, 0);
    return rc;
}

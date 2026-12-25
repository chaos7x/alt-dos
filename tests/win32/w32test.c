/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Probe W0: Fenster, Eingaben und Kosten je Aufruf. Dieselbe
 * Quelle wird als 32-Bit-Programm (W32TEST.EXE) und als Win16-Programm
 * (W32TST16.EXE) gebaut, damit sich die Zeiten vergleichen lassen.
 *
 * Tasten: M = messen (Ergebnis im Fenster und ueber OutputDebugString im
 * GUI.LOG), N = Zugriff auf Adresse 0, G = Lesen bei 40000000h, weit
 * ueber dem Fenster im Kernelabbild (beide muessen genau dieses Programm
 * beenden, nichts anderes; QEMU prueft keine Segmentgrenzen und laesst G
 * durch, 86Box nicht), S = dasselbe Programm noch einmal, T = die Win16-
 * Fassung starten, F = SendMessage an das Fenster der Win16-Fassung,
 * sonst erscheint das Zeichen; Klick: Meldung mit der Stelle. Befehlszeile
 * /M misst gleich und beendet sich, /N, /G ... wie die Taste.
 */
#include <windows.h>

#ifdef __386__
#define TITEL "Win32-Probe (32 Bit)"
#define BITS  "32"
#define EXPORT
typedef HGDIOBJ GOBJ;
#else
#define TITEL "Win32-Probe (16 Bit)"
#define BITS  "16"
#define EXPORT __export
typedef HGDIOBJ GOBJ;
#endif
#define NZ 8

static char zeile[NZ][64];
static char taste[] = "Letzte Taste: ?";
static char klick[] = "Letzter Klick: 0000, 0000";
static unsigned long feld[256];
static HWND haupt;

static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char *cat(char *d, const char *s)
{
    d += len(d);
    while ((*d = *s++) != 0)
        d++;
    return d;
}
/* Zahl dezimal; nur Abziehen, damit Win16 keine Laufzeithilfen braucht */
static void num(char *d, unsigned long v)
{
    static const unsigned long z[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
        100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    int i, c, da = 0;
    d += len(d);
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= z[i]; c++)
            v -= z[i];
        if (c != '0' || da || i == 9) {
            *d++ = (char)c;
            da = 1;
        }
    }
    *d = 0;
}

/* ein Durchlauf der Messung a */
static void einmal(int a, HDC dc)
{
    RECT r;
    int i;
    switch (a) {
    case 0: IsWindow(haupt); break;
    case 1: GetClientRect(haupt, &r); break;
    case 2: SendMessage(haupt, WM_USER, 1, 2); break;
    case 3: TextOut(dc, 10, 180, "Zwanzig Zeichen Text", 20); break;
    case 4: Rectangle(dc, 10, 200, 60, 220); break;
    case 5: {                           /* reine Rechnung mit 32 Bit      */
        unsigned long v = feld[0];
        for (i = 0; i < 256; i++) {
            v = (v << 5) ^ (v >> 3) ^ (feld[i] + (unsigned)i);
            feld[i] = v;
        }
        break; }
    }
}
static const char *const mname[] = {
    "IsWindow", "GetClientRect", "SendMessage", "TextOut", "Rectangle", "Rechnen"
};

/* je Messung 2 s: Durchlaeufe je Sekunde (in Paketen, die Uhr kostet auch) */
static void messen(void)
{
    HDC dc = GetDC(haupt);
    int a, i, k;
    for (a = 0; a < 6; a++) {
        unsigned long n = 0;
        DWORD t0 = GetTickCount(), t;
        while ((t = GetTickCount()) == t0)
            ;
        t0 = t;
        k = a == 2 || a < 2 ? 100 : 10;
        do {
            for (i = 0; i < k; i++)
                einmal(a, dc);
            n += k;
        } while ((t = GetTickCount()) - t0 < 2000);
        zeile[a][0] = 0;
        cat(zeile[a], BITS " Bit ");
        cat(zeile[a], mname[a]);
        cat(zeile[a], ": ");
        num(zeile[a], n);
        cat(zeile[a], " in ");
        num(zeile[a], t - t0);
        cat(zeile[a], " ms");
        OutputDebugString(zeile[a]);
    }
    ReleaseDC(haupt, dc);
    InvalidateRect(haupt, NULL, TRUE);
}

static void hex4(char *d, unsigned v)
{
    int i;
    for (i = 3; i >= 0; i--, v >>= 4)
        d[i] = "0123456789ABCDEF"[v & 15];
}

LRESULT CALLBACK EXPORT WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    PAINTSTRUCT ps;
    HDC dc;
    RECT r;
    GOBJ alt, br;
    int i;
    switch (m) {
    case WM_USER:
        return 0x12345678L;
    case WM_CREATE:
#ifdef __386__
        /* CREATESTRUCT muss lesbar sein */
        if (((LPCREATESTRUCT)l)->cx != 420 || ((LPCREATESTRUCT)l)->lpCreateParams != (void *)0x55667788UL)
            OutputDebugString("W32TEST: CREATESTRUCT falsch");
#endif
        return 0;
    case WM_PAINT:
        dc = BeginPaint(h, &ps);
        GetClientRect(h, &r);
        TextOut(dc, 10, 8, "Hallo aus " BITS " Bit auf AT-DOS!", 28);
        TextOut(dc, 10, 28, "M misst, N greift auf Adresse 0 zu", 34);
        TextOut(dc, 10, 48, taste, len(taste));
        TextOut(dc, 10, 68, klick, len(klick));
        for (i = 0; i < NZ; i++)
            if (zeile[i][0])
                TextOut(dc, 10, 90 + 16 * i, zeile[i], len(zeile[i]));
        br = CreateSolidBrush(RGB(0, 128, 128));
        alt = SelectObject(dc, br);
        Rectangle(dc, r.right - 80, 10, r.right - 10, 60);
        SelectObject(dc, alt);
        DeleteObject(br);
        EndPaint(h, &ps);
        return 0;
    case WM_CHAR:
        if (w == 'm' || w == 'M') {
            messen();
            return 0;
        }
        if (w == 'n' || w == 'N')
            *(volatile int *)0 = 1;
#ifdef __386__
        if (w == 'g' || w == 'G')       /* Kernelabbild, ueber der Grenze */
            i = *(volatile int *)0x40000000UL;
        if (w == 's' || w == 'S')
            WinExec("C:\\DEMO\\W32TEST.EXE", SW_SHOW);
        if (w == 't' || w == 'T')
            WinExec("C:\\DEMO\\W32TST16.EXE", SW_SHOW);
        if (w == 'f' || w == 'F') {
            HWND z = FindWindow("W32Probe16", NULL);
            OutputDebugString(z && SendMessage(z, WM_USER, 0, 0) == 0x12345678L ?
                              "W32TEST: Antwort von Win16" : "W32TEST: keine Antwort");
        }
#endif
        taste[14] = (char)w;
        InvalidateRect(h, NULL, TRUE);
        return 0;
    case WM_LBUTTONDOWN:
        hex4(klick + 15, LOWORD(l));
        hex4(klick + 21, HIWORD(l));
        InvalidateRect(h, NULL, TRUE);
        MessageBox(h, klick, TITEL, MB_OK);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

static int lauf(HINSTANCE hi, LPSTR cmd, int show)
{
    WNDCLASS wc;
    MSG msg;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = (WNDPROC)WndProc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = NULL;
    wc.lpszClassName = "W32Probe" BITS;
    if (!RegisterClass(&wc))
        return 1;
    haupt = CreateWindow(wc.lpszClassName, TITEL, WS_OVERLAPPEDWINDOW, 40, 40, 420, 270,
                         NULL, NULL, hi, (void FAR *)0x55667788UL);
    if (!haupt)
        return 2;
    ShowWindow(haupt, show);
    UpdateWindow(haupt);
    if (SendMessage(haupt, WM_USER, 0, 0) != 0x12345678L)
        OutputDebugString("W32TEST: SendMessage falsch");
    for (; *cmd; cmd++)
        if (*cmd == '/' && (cmd[1] == 'M' || cmd[1] == 'm')) {
            messen();
            DestroyWindow(haupt);
            break;
        } else if (*cmd == '/' && cmd[1]) {     /* wie die Taste         */
            PostMessage(haupt, WM_CHAR, cmd[1], 1);
            break;
        }
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    OutputDebugString("W32TEST " BITS " Bit: Ende");
    return (int)msg.wParam;
}

#ifdef __386__
void __cdecl start(void)
{
    ExitProcess(lauf(GetModuleHandle(NULL), GetCommandLine(), SW_SHOWDEFAULT));
}
#else
int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    (void)hp;
    return lauf(hi, cmd, show);
}
#endif

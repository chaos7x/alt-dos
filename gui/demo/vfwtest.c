/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm VFWTEST.EXE fuer MSVIDEO: Dekompressoren
 * (IC*), DrawDib mit verdichteten Bildern, installierbare Treiber und
 * MCIWnd (docs/MULTIMEDIA.md Stufe 7). Braucht AVITEST.AVI und CVTEST.AVI
 * (tools/mkavi.py) im aktuellen Verzeichnis, schreibt VFWTEST.TXT und
 * beendet sich.
 *   VFWTEST D DATEI BIT  dekodiert ueber IC* und schreibt jedes zehnte
 *                        Bild unverdichtet nach VFWTEST.RAW
 *                        (Vergleich mit ffmpeg: tests/video/vergleich.py)
 *   VFWTEST S DATEI      zeigt die Datei mit DrawDib (Originalgroesse,
 *                        gestreckt, Ausschnitt) und bleibt stehen
 *   VFWTEST W DATEI      MCIWnd-Fenster zum Bedienen
 */
#include <windows.h>
#include <mmsystem.h>

typedef BITMAPINFOHEADER FAR *PBI;
WORD  FAR PASCAL ICOpen(DWORD type, DWORD hand, UINT mode);
WORD  FAR PASCAL ICLocate(DWORD type, DWORD hand, PBI in, PBI out, UINT mode);
BOOL  FAR PASCAL ICInfo(DWORD type, DWORD hand, LPVOID info);
DWORD FAR PASCAL ICClose(WORD h);
DWORD FAR PASCAL ICSendMessage(WORD h, UINT msg, DWORD a, DWORD b);
WORD  FAR PASCAL ICOpenFunction(DWORD type, DWORD hand, UINT mode, FARPROC fn);
WORD  FAR PASCAL ICGetDisplayFormat(WORD h, PBI in, PBI out, int bpp, int dx, int dy);
DWORD FAR CDECL  ICDecompress(WORD h, DWORD fl, PBI in, LPVOID din, PBI out, LPVOID dout);
WORD  FAR PASCAL DrawDibOpen(void);
BOOL  FAR PASCAL DrawDibClose(WORD h);
BOOL  FAR PASCAL DrawDibDraw(WORD h, HDC dc, int xd, int yd, int dxd, int dyd, PBI bi, LPVOID bits,
                             int xs, int ys, int dxs, int dys, UINT fl);
HWND  FAR CDECL  MCIWndCreate(HWND parent, HINSTANCE inst, DWORD style, LPCSTR file);

#define VIDC 0x63646976UL
#define FCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | \
                         ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#define ICM_GET_FORMAT 0x400A
#define ICM_QUERY      0x400B
#define ICM_BEGIN      0x400C
#define ICM_DECOMPRESS 0x400D
#define ICM_END        0x400E

static HFILE lf = HFILE_ERROR;
static char buf[256];
static int bad;
static HINSTANCE inst;

static void out(LPCSTR s) { _lwrite(lf, s, lstrlen(s)); }
static void res(LPCSTR what, int ok, long v)
{
    wsprintf(buf, "%s %s (%ld)\r\n", (LPSTR)(ok ? "OK" : "FEHLER"), what, v);
    out(buf);
    if (!ok)
        bad++;
}
static void pump(DWORD ms)
{
    MSG m;
    DWORD t = GetTickCount();
    while (GetTickCount() - t < ms)
        while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
}

/* ---- AVI der Reihe nach lesen ---------------------------------------- */
static struct { BITMAPINFOHEADER b; RGBQUAD c[256]; } vi, vo;
static HFILE af = HFILE_ERROR;
static HGLOBAL gin;
static LPSTR din;                       /* verdichtetes Bild (64 KB)      */
static DWORD ckid, cksz;
static int next_ck(void)                /* naechstes Stueck, in LIST hinein */
{
    DWORD h[2];
    if (_lread(af, h, 8) != 8)
        return 0;
    ckid = h[0];
    cksz = h[1];
    if (ckid == FCC('R', 'I', 'F', 'F') || ckid == FCC('L', 'I', 'S', 'T')) {
        _lread(af, h, 4);
        return next_ck();
    }
    return 1;
}
static int avi_open(LPCSTR f)
{
    int vid = 0;
    char h[8];
    if (!gin) {
        gin = GlobalAlloc(GMEM_MOVEABLE, 65000L);
        din = GlobalLock(gin);
    }
    if ((af = _lopen(f, 0)) == HFILE_ERROR)
        return 0;
    while (next_ck()) {
        if (ckid == FCC('s', 't', 'r', 'h')) {
            _lread(af, h, 8);
            vid = *(DWORD *)h == FCC('v', 'i', 'd', 's');
            _llseek(af, cksz - 8 + (cksz & 1), 1);
        } else if (ckid == FCC('s', 't', 'r', 'f') && vid) {
            _lread(af, &vi, (WORD)cksz);
            return 1;
        } else
            _llseek(af, cksz + (cksz & 1), 1);
    }
    return 0;
}
static int avi_frame(void)
{
    while (next_ck()) {
        if ((WORD)(ckid >> 16) == 0x6364 || (WORD)(ckid >> 16) == 0x6264) {     /* ..dc, ..db */
            if (cksz > 65000L)
                return 0;
            _lread(af, din, (WORD)cksz);
            if (cksz & 1)
                _llseek(af, 1, 1);
            vi.b.biSizeImage = cksz;
            return 1;
        }
        _llseek(af, cksz + (cksz & 1), 1);
    }
    return 0;
}

static void hwrite(HFILE f, LPSTR p, DWORD n)   /* ueber Segmentgrenzen     */
{
    while (n) {
        WORD k = 0 - LOWORD((DWORD)p);
        if (!k || k > 0x4000)
            k = 0x4000;
        if (k > n)
            k = (WORD)n;
        _lwrite(f, p, k);
        n -= k;
        p = (WORD)(LOWORD((DWORD)p) + k) ? p + k : (LPSTR)MAKELONG(0, HIWORD((DWORD)p) + 8);
    }
}
/* Datei ueber IC* dekodieren; jedes zehnte Bild nach f (0: keins) */
static void t_dec(LPCSTR name, int bpp, HFILE f)
{
    WORD ic;
    HGLOBAL g;
    LPSTR o;
    DWORD r = 0, sz;
    int n = 0;
    res(name, avi_open(name), bpp);
    ic = ICLocate(VIDC, 0, &vi.b, 0, 2);
    res("ICLocate", ic != 0, vi.b.biCompression);
    if (!ic)
        return;
    res("ICGetDisplayFormat", ICGetDisplayFormat(ic, &vi.b, &vo.b, bpp, 0, 0) == ic &&
        vo.b.biBitCount == (WORD)bpp, vo.b.biBitCount);
    sz = vo.b.biSizeImage;
    g = GlobalAlloc(GMEM_MOVEABLE, sz + 40);
    o = GlobalLock(g);
    o += 14;                            /* nicht an der Segmentgrenze     */
    res("DECOMPRESS_BEGIN", ICSendMessage(ic, ICM_BEGIN, (DWORD)(LPVOID)&vi, (DWORD)(LPVOID)&vo) == 0, sz);
    for (; !r && avi_frame(); n++) {
        r = ICDecompress(ic, 0, &vi.b, din, &vo.b, o);
        if (f && n % 10 == 0)
            hwrite(f, o, sz);
    }
    res("ICDecompress", r == 0 && n > 0, r ? (long)r : n);
    res("DECOMPRESS_END", ICSendMessage(ic, ICM_END, 0, 0) == 0, 0);
    res("ICClose", ICClose(ic) == 0, 0);
    GlobalUnlock(g);
    GlobalFree(g);
    _lclose(af);
}

/* ---- eigener Dekompressor als Funktion -------------------------------- */
static int fn_seen[8];
LRESULT CALLBACK CodecProc(DWORD id, HDRVR h, UINT msg, LPARAM a, LPARAM b)
{
    (void)h;
    if (msg >= 1 && msg <= 6)
        fn_seen[msg]++;
    switch (msg) {
    case DRV_LOAD:
    case DRV_ENABLE:
    case DRV_DISABLE:
    case DRV_FREE:
        return 1;
    case DRV_OPEN:
        return ((DWORD FAR *)b)[1] == VIDC && ((DWORD FAR *)b)[2] == FCC('T', 'S', 'T', '1') ? 4711 : 0;
    case DRV_CLOSE:
        return id == 4711;
    case ICM_QUERY:
        return ((PBI)a)->biCompression == FCC('T', 'S', 'T', '1') ? 0 : -2;
    case ICM_DECOMPRESS:
        return id == 4711 ? (LRESULT)((DWORD FAR *)a)[0] + 1 : -2;
    }
    return -1;
}
static void t_fn(void)
{
    WORD ic;
    BITMAPINFOHEADER b;
    ic = ICOpenFunction(VIDC, FCC('T', 'S', 'T', '1'), 2, MakeProcInstance((FARPROC)CodecProc, inst));
    res("ICOpenFunction", ic != 0 && fn_seen[1] == 1 && fn_seen[3] == 1, ic);
    b.biSize = 40;
    b.biCompression = FCC('T', 'S', 'T', '1');
    res("Funktion QUERY", ICSendMessage(ic, ICM_QUERY, (DWORD)(PBI)&b, 0) == 0, 0);
    res("Funktion DECOMPRESS", ICDecompress(ic, 41, &b, 0, &b, 0) == 42, 0);
    res("Funktion ICClose", ICClose(ic) == 0 && fn_seen[4] == 1 && fn_seen[6] == 1, 0);
}
static void t_info(void)
{
    static struct { DWORD d[6]; char name[16], desc[128], drv[128]; } i;
    int n;
    WORD ic;
    for (n = 0; ICInfo(VIDC, n, &i); n++) {
        wsprintf(buf, "   %.4s %s\r\n", (LPSTR)&i.d[2], (LPSTR)i.desc);
        out(buf);
    }
    res("ICInfo", n >= 3, n);
    res("ICOpen IV32 -> 0", ICOpen(VIDC, FCC('I', 'V', '3', '2'), 2) == 0, 0);
    ic = ICOpen(VIDC, FCC('C', 'V', 'I', 'D'), 2);
    res("ICOpen CVID", ic != 0, ic);
    res("falsches Format", ICSendMessage(ic, ICM_QUERY, (DWORD)(LPVOID)&vi, 0) != 0, vi.b.biCompression);
    ICClose(ic);
    res("ICOpen CVID zum Verdichten -> 0", ICOpen(VIDC, FCC('C', 'V', 'I', 'D'), 1) == 0, 0);
}
/* VFWDRV.DLL als Treiber "VIDC.TST2" in SYSTEM.INI */
static void t_drv(void)
{
    WORD ic;
    HDRVR d;
    BITMAPINFOHEADER b;
    WritePrivateProfileString("drivers", "VIDC.TST2", "VFWDRV.DLL eins zwei", "SYSTEM.INI");
    d = OpenDriver("VIDC.TST2", "drivers", 0);
    res("OpenDriver", d != 0, d);
    GetModuleFileName(GetDriverModuleHandle(d), buf + 100, 100);
    res("GetDriverModuleHandle", !lstrcmpi(buf + 100 + lstrlen(buf + 100) - 10, "VFWDRV.DLL"), 0);
    res("SendDriverMessage", SendDriverMessage(d, 0x4000, 20, 22) == 42, 0);
    res("Parameter", SendDriverMessage(d, 0x4001, 0, 0) == 9, SendDriverMessage(d, 0x4001, 0, 0));
    b.biSize = 40;
    b.biWidth = b.biHeight = 8;
    b.biBitCount = 24;
    b.biCompression = FCC('T', 'S', 'T', '2');
    ic = ICLocate(VIDC, 0, &b, 0, 2);
    res("ICLocate ueber SYSTEM.INI", ic != 0, ic);
    res("ICClose", ICClose(ic) == 0, 0);
    res("CloseDriver", CloseDriver(d, 0, 0) == 1, 0);
    res("DLL wieder frei", GetModuleHandle("VFWDRV") == 0, 0);
    WritePrivateProfileString("drivers", "VIDC.TST2", 0, "SYSTEM.INI");
}
static void t_dd(HWND w, LPCSTR name)
{
    WORD dd = DrawDibOpen();
    HDC dc = GetDC(w);
    int n = 0, ok = 1;
    if (avi_open(name)) {
        while (n < 30 && avi_frame()) {
            ok &= DrawDibDraw(dd, dc, 0, 0, -1, -1, &vi.b, din, 0, 0, -1, -1, 0);
            n++;
        }
        ok &= DrawDibDraw(dd, dc, 170, 0, 240, 180, &vi.b, 0, 0, 0, -1, -1, 2);  /* DDF_UPDATE */
        ok &= DrawDibDraw(dd, dc, 420, 0, 160, 120, &vi.b, 0, 40, 30, 80, 60, 2);
        _lclose(af);
    }
    res("DrawDibDraw verdichtet", ok && n, n);
    ReleaseDC(w, dc);
    res("DrawDibClose", DrawDibClose(dd), 0);
}

/* ---- MCIWnd ------------------------------------------------------------ */
#define MW(n) (WM_USER + (n))
static int n_mode, n_media, n_size, n_pos, n_err;
static void t_mciwnd(HWND w)
{
    HWND m = MCIWndCreate(w, inst, WS_CHILD | WS_VISIBLE | 0x5F00, 0);
    RECT r;
    static char s[128];
    LONG l;
    res("MCIWndCreate", m != 0, m);
    GetClassName(m, s, 32);
    res("Klasse", !lstrcmpi(s, "MCIWndClass"), 0);
    res("GetMode ohne Geraet", SendMessage(m, MW(106), sizeof(s), (LPARAM)(LPSTR)s) == 524, 0);
    res("Open", SendMessage(m, MW(153), 0, (LPARAM)(LPSTR)"AVITEST.AVI") == 0, 0);
    res("NOTIFYMEDIA", n_media >= 1, n_media);
    GetClientRect(m, &r);
    res("Groesse", r.right == 160 && r.bottom == 146, MAKELONG(r.right, r.bottom));
    l = SendMessage(m, MW(104), 0, 0);
    res("GetLength", l > 0, l);
    res("GetDest", SendMessage(m, MW(142), 0, (LPARAM)(LPRECT)&r) == 0 && r.right == 160 && r.bottom == 120, r.right);
    res("CanPlay", SendMessage(m, MW(144), 0, 0) != 0, 0);
    res("CanWindow", SendMessage(m, MW(145), 0, 0) != 0, 0);
    res("SetTimeFormat", SendMessage(m, MW(119), 0, (LPARAM)(LPSTR)"frames") == 0, 0);
    l = SendMessage(m, MW(104), 0, 0);
    res("GetLength Bilder", l == 90, l);
    res("GetTimeFormat", SendMessage(m, MW(120), sizeof(s), (LPARAM)(LPSTR)s) == 3 && !lstrcmpi(s, "frames"), 0);
    res("Seek", SendMessage(m, MCI_SEEK, 0, 30) == 0 && SendMessage(m, MW(102), 0, 0) == 30,
        SendMessage(m, MW(102), 0, 0));
    res("Step", SendMessage(m, MCI_STEP, 0, -1L) == 0 && SendMessage(m, MW(102), 0, 0) == 29,
        SendMessage(m, MW(102), 0, 0));
    res("SetZoom", SendMessage(m, MW(108), 0, 200) == 0 && SendMessage(m, MW(109), 0, 0) == 200, 0);
    GetClientRect(m, &r);
    res("Groesse 200", r.right == 320 && r.bottom == 266, MAKELONG(r.right, r.bottom));
    res("NOTIFYSIZE", n_size >= 1, n_size);
    n_mode = n_pos = 0;
    res("Play", SendMessage(m, MCI_PLAY, 0, 0) == 0, 0);
    pump(1500);
    res("spielt", SendMessage(m, MW(106), sizeof(s), (LPARAM)(LPSTR)s) == 526 && !lstrcmpi(s, "playing"), 0);
    res("NOTIFYMODE", n_mode >= 1, n_mode);
    res("NOTIFYPOS", n_pos >= 1, n_pos);
    res("Pause", SendMessage(m, MCI_PAUSE, 0, 0) == 0 && SendMessage(m, MW(106), 0, 0) == 529, 0);
    res("Resume", SendMessage(m, MCI_RESUME, 0, 0) == 0 && SendMessage(m, MW(106), 0, 0) == 526, 0);
    res("Stop", SendMessage(m, MCI_STOP, 0, 0) == 0 && SendMessage(m, MW(106), 0, 0) == 525, 0);
    res("PlayFrom 80", SendMessage(m, MW(122), 0, 80) == 0, 0);
    pump(2500);
    res("am Ende", SendMessage(m, MW(106), 0, 0) == 525 && SendMessage(m, MW(102), 0, 0) >= 89,
        SendMessage(m, MW(102), 0, 0));
    res("SendString", SendMessage(m, MW(101), 0, (LPARAM)(LPSTR)"status length") == 0, 0);
    s[0] = 0;
    SendMessage(m, MW(138), sizeof(s), (LPARAM)(LPSTR)s);
    res("ReturnString 90", !lstrcmp(s, "90"), 0);
    SendMessage(m, MW(124), sizeof(s), (LPARAM)(LPSTR)s);
    res("GetFileName", !lstrcmpi(s, "AVITEST.AVI"), 0);
    SendMessage(m, MW(125), sizeof(s), (LPARAM)(LPSTR)s);
    res("GetDevice", !lstrcmpi(s, "avivideo"), 0);
    out(s); out("\r\n");
    SendMessage(m, MW(135), 2, 2);      /* ohne Leiste                    */
    GetClientRect(m, &r);
    res("NOPLAYBAR", (SendMessage(m, MW(136), 0, 0) & 2) && r.bottom == 240, r.bottom);
    res("Close", SendMessage(m, MCI_CLOSE, 0, 0) == 0 && SendMessage(m, MW(100), 0, 0) == 0, 0);
    n_err = 0;
    res("Open fehlt", SendMessage(m, MW(153), 0, (LPARAM)(LPSTR)"GIBTSNET.AVI") != 0 && n_err >= 1, n_err);
    s[0] = 0;
    SendMessage(m, MW(128), sizeof(s), (LPARAM)(LPSTR)s);
    res("GetError", s[0] != 0, 0);
    DestroyWindow(m);
    res("DestroyWindow", !IsWindow(m), 0);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case MW(200): n_mode++; break;
    case MW(201): n_pos++; break;
    case MW(202): n_size++; break;
    case MW(203): n_media++; break;
    case MW(205): n_err++; break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProc(h, m, w, l);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static char f[100];
    WNDCLASS wc;
    HWND h;
    MSG m;
    int i, stay = 0;
    char c = (char)(cmd[0] & 0xDF);
    (void)show;
    inst = hi;
    if (!hp) {
        wc.style = 0;
        wc.lpfnWndProc = WndProc;
        wc.cbClsExtra = wc.cbWndExtra = 0;
        wc.hInstance = hi;
        wc.hIcon = 0;
        wc.hCursor = LoadCursor(0, IDC_ARROW);
        wc.hbrBackground = GetStockObject(WHITE_BRUSH);
        wc.lpszMenuName = 0;
        wc.lpszClassName = "VfwTest";
        RegisterClass(&wc);
    }
    for (i = 0; cmd[0] && cmd[1] && cmd[i + 2] && cmd[i + 2] != ' ' && i < 99; i++)
        f[i] = cmd[i + 2];
    f[i] = 0;
    if (c == 'W') {                     /* Fenster ohne Rahmenprogramm    */
        h = MCIWndCreate(0, hi, 0x20F0 & ~0x0080, f[0] ? f : 0);
        while (IsWindow(h) && GetMessage(&m, 0, 0, 0)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        return 0;
    }
    h = CreateWindow("VfwTest", "VFWTEST", WS_OVERLAPPEDWINDOW, 10, 10, 610, 330, 0, 0, hi, 0);
    ShowWindow(h, SW_SHOWNORMAL);
    UpdateWindow(h);
    lf = _lcreat("VFWTEST.TXT", 0);
    if (c == 'D') {
        HFILE o = _lcreat("VFWTEST.RAW", 0);
        int b = 0;
        for (i += 3; cmd[i - 1] && cmd[i] >= '0' && cmd[i] <= '9'; i++)
            b = b * 10 + cmd[i] - '0';
        t_dec(f, b ? b : 24, o);
        _lclose(o);
    } else if (c == 'S') {
        t_dd(h, f);
        stay = 1;
    } else {
        t_dec("AVITEST.AVI", 8, 0);
        t_dec("CVTEST.AVI", 24, 0);
        avi_open("AVITEST.AVI");
        _lclose(af);
        t_info();
        t_fn();
        t_drv();
        t_dd(h, "CVTEST.AVI");
        t_mciwnd(h);
    }
    wsprintf(buf, "Ende: %d Fehler\r\n", bad);
    out(buf);
    _lclose(lf);
    if (!stay)
        DestroyWindow(h);
    while (GetMessage(&m, 0, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessage(&m);
    }
    return 0;
}

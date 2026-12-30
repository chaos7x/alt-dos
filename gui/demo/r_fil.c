/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - R_FIL.EXE, Win16-Vergleichstest (docs/WIN16-TEST.md): offene
 * Dateien mit SHARE. Bereichssperren (INT 21h 5Ch) samt voller Tabelle,
 * Schreiben, nachdem ein zweites Handle die Datei gekuerzt hat, Dateien
 * eines Programms, das sie beim Ende offen laesst (startet sich dafuer mit
 * /K), und WinExec mit einer DLL, die eine weitere DLL einbindet.
 * /N (nur von Hand, A: leer): "Laufwerk nicht bereit" mit Wiederholen,
 * waehrend ein Zeitgeber desselben Programms INT 21h ruft.
 */
#include "w16log.h"

static WORD dosopen(LPCSTR n, BYTE mode);
#pragma aux dosopen = \
    "push ds" "mov ds, cx" "mov ah, 3Dh" "int 21h" "pop ds" \
    "jnc short l1" "mov ah, 80h" "l1:" \
    __parm [__cx __dx] [__al] __value [__ax] __modify [__bx __cx __dx]
/* 5Ch: AL 0 sperren, 1 freigeben, Stelle CX:DX, Laenge SI:DI -> 0/Fehler.
   Watcom nimmt fuer 32 Bit nur DI:SI (oben:unten), daher das xchg */
static WORD doslock(BYTE op, WORD h, DWORD o, DWORD n);
#pragma aux doslock = \
    "xchg si, di" "mov ah, 5Ch" "int 21h" "jc short l1" "xor ax, ax" "l1:" \
    __parm [__al] [__bx] [__cx __dx] [__di __si] __value [__ax] __modify [__bx __cx __dx __si __di]
static WORD doserr(void);
#pragma aux doserr = \
    "push ds" "push si" "push di" "push bp" "mov ah, 59h" "xor bx, bx" "int 21h" \
    "pop bp" "pop di" "pop si" "pop ds" \
    __value [__ax] __modify [__bx __cx __dx __es]
static WORD dosdate(void);
#pragma aux dosdate = "mov ah, 2Ah" "int 21h" __value [__cx] __modify [__ax __dx]

static char fn[144], ex[160], key[32];
static WORD ticks;

static void warten(DWORD ms)
{
    MSG m;
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < ms)
        if (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
}

static void sperren(void)
{
    static const struct { DWORD o, n; } r[] = {
        { 100, 10 }, { 50, 150 }, { 109, 1 }, { 110, 5 }, { 90, 10 }, { 90, 11 },
        { 100, 5 }, { 105, 100 }, { 0xFFFFFF00UL, 0x100 }, { 0xFFFFFFF0UL, 8 }, { 0, 0x7FFFFFFFUL }
    };
    WORD a = dosopen(fn, 0x42), b = dosopen(fn, 0x42), e, i;
    lg_group("FILE.Sperre");
    lg_num("frei", doslock(0, a, 100, 10));
    for (i = 0; i < sizeof(r) / sizeof(r[0]); i++) {
        e = doslock(0, b, r[i].o, r[i].n);
        if (!e)
            doslock(1, b, r[i].o, r[i].n);
        wsprintf(key, "neben.%lX.%lX", r[i].o, r[i].n);
        lg_num(key, e);
    }
    lg_num("weg", doslock(1, a, 100, 10));
    lg_num("danach", doslock(0, b, 100, 10));
    lg_num("danach.weg", doslock(1, b, 100, 10));
    lg_num("hinten", doslock(0, a, 0xFFFFFF00UL, 0x80));
    lg_num("hinten.neben", doslock(0, b, 0xFFFFFF7FUL, 0x10));
    lg_num("hinten.weg", doslock(1, a, 0xFFFFFF00UL, 0x80));
    for (i = 0; i < 3000; i++)                  /* Tabelle voll          */
        if ((e = doslock(0, a, i * 2, 1)) != 0)
            break;
    lg_env("sperren", i);
    lg_num("voll", e);
    lg_num("voll.59h", e ? doserr() : 0);
    lg_num("voll.neben", doslock(0, b, 0, 1));
    while (i--)
        doslock(1, a, i * 2, 1);
    lg_num("leer", doslock(0, b, 0, 1));
    doslock(1, b, 0, 1);
    _lclose(b);
    _lclose(a);
}

static void kuerzen(void)
{
    WORD a = dosopen(fn, 0x42), b = dosopen(fn, 0x42), i;
    static char z[100];
    lg_group("FILE.Kuerzen");
    _llseek(a, 0, 0);
    for (i = 0; i < 10; i++)
        _lwrite(a, z, 100);
    lg_num("Laenge.b", _llseek(b, 0, 2));
    _llseek(b, 20, 0);
    lg_num("kuerzen", _lwrite(b, z, 0));
    lg_num("schreiben", _lwrite(a, "Ende!", 5));
    lg_num("Laenge.a", _llseek(a, 0, 2));
    lg_num("Laenge.b2", _llseek(b, 0, 2));
    _llseek(b, 1000, 0);
    z[0] = 0;
    lg_num("lesen", _lread(b, z, 10));
    z[5] = 0;
    lg_str("Text", z);
    _lclose(b);
    _lclose(a);
}

static void ende(HINSTANCE hi)
{
    WORD h;
    HINSTANCE k;
    lg_group("FILE.Ende");
    GetModuleFileName(hi, ex, 144);
    lstrcat(ex, " /K");
    k = WinExec(ex, SW_SHOWNOACTIVATE);
    lg_yes("gestartet", (WORD)k >= 32);
    warten(1500);
    h = dosopen(fn, 0x12);
    lg_num("oeffnen", h & 0x8000 ? h & 255 : 0);
    if (h & 0x8000)
        return;
    lg_num("Laenge", _llseek(h, 0, 2));
    lg_num("sperren", doslock(0, h, 0, 10));
    doslock(1, h, 0, 10);
    _lclose(h);
}

static void starten(void)
{
    HINSTANCE h;
    LPSTR p, q;
    lg_group("FILE.WinExec");
    lg_dir(ex, "R_LIB1.DLL");
    h = WinExec(ex, SW_SHOWNOACTIVATE);
    lg_num("DLL", (WORD)h < 32 ? (WORD)h : 32);
    if ((WORD)h < 32)
        return;
    ex[0] = 0;
    GetModuleFileName(h, ex, 144);
    for (p = q = ex; *p; p++)
        if (*p == '\\')
            q = p + 1;
    lg_str("Name", q);
    FreeLibrary(h);
}

void CALLBACK __export Takt(HWND h, UINT m, UINT id, DWORD t)
{
    (void)h; (void)m; (void)id; (void)t;
    if (dosdate())
        ticks++;
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WORD h;
    (void)hp; (void)show;
    while (*cmd == ' ')
        cmd++;
    if (cmd[0] == '/' && (cmd[1] & 0xDF) == 'N') {
        FARPROC tp = MakeProcInstance((FARPROC)Takt, hi);
        WORD id;
        lg_open(hi, "R_FILN");
        lg_group("FILE.NichtBereit");
        id = SetTimer(0, 0, 100, (TIMERPROC)tp);
        lg_hex("oeffnen", dosopen("A:\\R_FIL.TXT", 0));
        KillTimer(0, id);
        lg_yes("Zeitgeber", ticks != 0);
        lg_close();
        return 0;
    }
    SetErrorMode(1);
    if (cmd[0] == '/' && (cmd[1] & 0xDF) == 'K') { /* Kind: laesst sie offen */
        int n = GetModuleFileName(hi, fn, 144);
        while (n > 0 && fn[n - 1] != '\\' && fn[n - 1] != ':')
            n--;
        lstrcpy(fn + n, "R_FIL.TMP");
        h = _lcreat(fn, 0);
        _lwrite(h, "abc", 3);
        _lclose(h);
        h = dosopen(fn, 0x12);
        _lwrite(h, "Hallo", 5);
        doslock(0, h, 0, 100);
        return 0;
    }
    lg_open(hi, "R_FIL");
    lg_dir(fn, "R_FIL.TMP");
    h = _lcreat(fn, 0);
    _lwrite(h, "Hallo", 5);
    _lclose(h);
    sperren();
    kuerzen();
    ende(hi);
    starten();
    {
        OFSTRUCT of;
        lg_group("FILE");
        lg_yes("loeschen", OpenFile(fn, &of, OF_DELETE) != HFILE_ERROR);
    }
    lg_close();
    return 0;
}

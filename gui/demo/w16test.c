/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Pruefprogramm W16TEST.EXE fuer die Win16-Ergaenzungen nach
 * dem Umfang von Wine (docs/GUI-WIN16.md "Win16 nach Wine"). Prueft
 * Selektoren, grosse Bloecke, Profile, Datei-Aufrufe von Windows 95,
 * Metadateien (aufzeichnen + abspielen), Pfade, Boegen, DrawEdge/
 * DrawFrameControl, FloodFill, DDEML, TOOLHELP, WINSOCK und das Drucken
 * (Standarddrucker, Seite nach W16TEST.PRN; Farbdrucker nach
 * W16TESTC.PRN; PostScript nach W16TESTP.PS, farbig W16TESTQ.PS); schreibt
 * W16TEST.TXT ins aktuelle Verzeichnis (Zeilen "OK ..."/"FEHLER ...")
 * und zeigt die Zeichnungen im Fenster. Ohne Laufzeitbibliothek wie
 * HELLOW (w16crt.asm, Importe aus gui/ordinals.txt).
 */
#include <windows.h>
#include <commdlg.h>

/* nicht in windows.h von Watcom (Windows 95 / intern) */
UINT  WINAPI AllocSelector(UINT);
UINT  WINAPI FreeSelector(UINT);
DWORD WINAPI GetSelectorBase(UINT);
UINT  WINAPI SetSelectorBase(UINT, DWORD);
DWORD WINAPI GetSelectorLimit(UINT);
UINT  WINAPI SetSelectorLimit(UINT, DWORD);
UINT  WINAPI AllocCStoDSAlias(UINT);
BOOL  WINAPI DrawEdge(HDC, RECT FAR *, UINT, UINT);
BOOL  WINAPI DrawFrameControl(HDC, RECT FAR *, UINT, UINT);
BOOL  WINAPI BeginPath(HDC);
BOOL  WINAPI EndPath(HDC);
BOOL  WINAPI StrokeAndFillPath(HDC);
BOOL  WINAPI CloseFigure(HDC);
int   WINAPI GetPath(HDC, POINT FAR *, BYTE FAR *, int);
BOOL  WINAPI PolyBezier(HDC, POINT FAR *, int);
int   WINAPI GetPrivateProfileSection(LPCSTR, LPSTR, UINT, LPCSTR);
BOOL  WINAPI WritePrivateProfileStruct(LPCSTR, LPCSTR, void FAR *, UINT, LPCSTR);
BOOL  WINAPI GetPrivateProfileStruct(LPCSTR, LPCSTR, void FAR *, UINT, LPCSTR);
BOOL  WINAPI CreateDirectory(LPCSTR, void FAR *);
BOOL  WINAPI RemoveDirectory(LPCSTR);
DWORD WINAPI GetFileAttributes(LPCSTR);
HANDLE WINAPI FindFirstFile(LPCSTR, void FAR *);
BOOL  WINAPI FindNextFile(HANDLE, void FAR *);
BOOL  WINAPI FindClose(HANDLE);
int   WINAPI ExtDeviceMode(HWND, HANDLE, void FAR *, LPSTR, LPSTR, void FAR *, LPSTR, WORD);
UINT  WINAPI LocalCountFree(void);
UINT  WINAPI GetExePtr(HANDLE);
BOOL  WINAPI SubtractRect(RECT FAR *, const RECT FAR *, const RECT FAR *);
int   WINAPI FormatMessage(DWORD, LPCSTR, UINT, UINT, LPSTR, UINT, DWORD FAR *);
/* Windows 95: Registry im KERNEL, Thunks */
LONG  WINAPI RegCreateKey(DWORD, LPCSTR, DWORD FAR *);
LONG  WINAPI RegCloseKey(DWORD);
LONG  WINAPI RegDeleteKey(DWORD, LPCSTR);
LONG  WINAPI RegSetValueEx(DWORD, LPCSTR, DWORD, DWORD, const BYTE FAR *, DWORD);
LONG  WINAPI RegQueryValueEx(DWORD, LPCSTR, DWORD FAR *, DWORD FAR *, BYTE FAR *, DWORD FAR *);
LONG  WINAPI RegEnumValue(DWORD, DWORD, LPSTR, DWORD FAR *, DWORD FAR *, DWORD FAR *, BYTE FAR *, DWORD FAR *);
LONG  WINAPI RegDeleteValue(DWORD, LPCSTR);
DWORD WINAPI MapSL(DWORD);
DWORD WINAPI MapLS(DWORD);
void  WINAPI UnMapLS(DWORD);
HWND  WINAPI WindowFromDC(HDC);
/* DDEML */
typedef DWORD (FAR PASCAL *DDECB)(UINT, UINT, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
UINT  WINAPI DdeInitialize(DWORD FAR *, DDECB, DWORD, DWORD);
BOOL  WINAPI DdeUninitialize(DWORD);
DWORD WINAPI DdeCreateStringHandle(DWORD, LPCSTR, int);
BOOL  WINAPI DdeFreeStringHandle(DWORD, DWORD);
DWORD WINAPI DdeNameService(DWORD, DWORD, DWORD, UINT);
DWORD WINAPI DdeConnect(DWORD, DWORD, DWORD, void FAR *);
BOOL  WINAPI DdeDisconnect(DWORD);
DWORD WINAPI DdeClientTransaction(const BYTE FAR *, DWORD, DWORD, DWORD, UINT, UINT, DWORD, DWORD FAR *);
DWORD WINAPI DdeCreateDataHandle(DWORD, const BYTE FAR *, DWORD, DWORD, DWORD, UINT, UINT);
DWORD WINAPI DdeGetData(DWORD, BYTE FAR *, DWORD, DWORD);
BOOL  WINAPI DdeFreeDataHandle(DWORD);
BOOL  WINAPI DdePostAdvise(DWORD, DWORD, DWORD);
int   WINAPI DdeCmpStringHandles(DWORD, DWORD);
/* TOOLHELP */
BOOL  WINAPI TaskFirst(void FAR *);
BOOL  WINAPI TaskNext(void FAR *);
BOOL  WINAPI ModuleFirst(void FAR *);
BOOL  WINAPI ModuleNext(void FAR *);
BOOL  WINAPI GlobalFirst(void FAR *, UINT);
BOOL  WINAPI GlobalNext(void FAR *, UINT);
BOOL  WINAPI LocalInfo(void FAR *, UINT);
DWORD WINAPI MemoryRead(UINT, DWORD, void FAR *, DWORD);
BOOL  WINAPI TimerCount(void FAR *);
BOOL  WINAPI NotifyRegister(HANDLE, FARPROC, UINT);
BOOL  WINAPI NotifyUnRegister(HANDLE);
/* SOUND, KEYBOARD, MMSYSTEM */
int   WINAPI OpenSound(void);
void  WINAPI CloseSound(void);
int   WINAPI SetVoiceAccent(int, int, int, int, int);
int   WINAPI SetVoiceNote(int, int, int, int);
int   WINAPI StartSound(void);
int   WINAPI CountVoiceNotes(int);
int   WINAPI GetKeyboardType(int);
DWORD WINAPI OemKeyScan(UINT);
UINT  WINAPI joyGetNumDevs(void);
UINT  WINAPI auxGetNumDevs(void);
BOOL  WINAPI DriverCallback(DWORD, UINT, UINT, UINT, DWORD, DWORD, DWORD);
/* WINSOCK */
int   WINAPI WSAStartup(UINT, void FAR *);
int   WINAPI WSACleanup(void);
int   WINAPI WSAGetLastError(void);
UINT  WINAPI socket(int, int, int);
int   WINAPI closesocket(UINT);
int   WINAPI bind(UINT, const void FAR *, int);
int   WINAPI listen(UINT, int);
int   WINAPI getsockname(UINT, void FAR *, int FAR *);
int   WINAPI connect(UINT, const void FAR *, int);
int   WINAPI send(UINT, const char FAR *, int, int);
int   WINAPI recv(UINT, char FAR *, int, int);
void FAR * WINAPI gethostbyname(LPCSTR);
DWORD WINAPI inet_addr(LPCSTR);
LPSTR WINAPI inet_ntoa(DWORD);
int   WINAPI gethostname(LPSTR, int);
void FAR * WINAPI getservbyname(LPCSTR, LPCSTR);
UINT  WINAPI htons(UINT);
HBITMAP WINAPI CreateDIBSection(HDC, void FAR *, UINT, DWORD FAR *, UINT, DWORD);
HDC   WINAPI GetDCState(HDC);
void  WINAPI SetDCState(HDC, HDC);

/* Register-Schnittstellen (Windows): Werte in AX, BX, CX, DX */
#pragma aux regcall "^" __parm [__ax] [__bx] [__cx] [__dx] __value [__ax] __modify []
void __far keybd_event(UINT ax, UINT bx);
void __far mouse_event(UINT ax, UINT bx, UINT cx, UINT dx);
void __far SwitchStackBack(void);
UINT __far NetBIOSCall(BYTE FAR *ncb);
#pragma aux nbcall "^" __parm [__es __bx] __value [__ax] __modify []
#pragma aux (regcall) keybd_event
#pragma aux (regcall) mouse_event
#pragma aux (regcall) SwitchStackBack
#pragma aux (nbcall) NetBIOSCall
void  WINAPI SwitchStackTo(UINT, UINT, UINT);
UINT get_ss(void);
#pragma aux get_ss = "mov ax, ss" __value [__ax]

static HFILE lf;
static int nok, nerr;
static char lb[120];
static int sl(const char FAR *s) { int n = 0; while (s[n]) n++; return n; }
static void out(const char FAR *s) { _lwrite(lf, s, sl(s)); }
static void res(int ok, const char FAR *what)
{
    out(ok ? "OK     " : "FEHLER ");
    out(what);
    out("\r\n");
    if (ok) nok++; else nerr++;
}
static void hex(const char FAR *what, DWORD v)
{
    static const char hx[] = "0123456789ABCDEF";
    int i, k = 0;
    for (i = 0; what[i] && k < 90; i++) lb[k++] = what[i];
    lb[k++] = ' ';
    for (i = 7; i >= 0; i--) lb[k++] = hx[(v >> (i * 4)) & 15];
    lb[k++] = '\r'; lb[k++] = '\n'; lb[k] = 0;
    out("       ");
    out(lb);
}

static void t_kernel(void)
{
    UINT s, a, h;
    DWORD b;
    char FAR *p;
    char FAR *q;
    long i;
    BYTE st[8], st2[8];
    static char buf[200];
    static BYTE fd[318];

    /* Selektoren */
    h = GlobalAlloc(GMEM_FIXED, 4096);
    p = (char FAR *)GlobalLock(h);
    p[100] = 0x5A;
    s = AllocSelector(SELECTOROF(p));
    res(s != 0, "AllocSelector");
    b = GetSelectorBase(SELECTOROF(p));
    hex("Basis", b);
    res(SetSelectorBase(s, b + 100) == s, "SetSelectorBase");
    res(GetSelectorLimit(s) >= 100, "GetSelectorLimit");
    q = (char FAR *)MAKELP(s, 0);
    res(q[0] == 0x5A, "Alias zeigt auf dieselben Daten");
    res(SetSelectorBase(s, 0x10000UL) == 0, "fremder Speicher abgelehnt");
    FreeSelector(s);
    a = AllocCStoDSAlias(SELECTOROF(p));
    res(a != 0 && ((char FAR *)MAKELP(a, 100))[0] == 0x5A, "AllocCStoDSAlias");
    FreeSelector(a);
    GlobalFree(h);

    /* grosser Block: 200 KB, ueber Kacheln (__AHINCR) */
    h = GlobalAlloc(GMEM_MOVEABLE, 200000UL);
    res(h != 0, "GlobalAlloc 200 KB");
    if (h) {
        UINT s0 = SELECTOROF(GlobalLock(h));
#define HB(i) (((char FAR *)MAKELP(s0 + (UINT)((i) >> 16) * 8, (UINT)(i)))[0])
        for (i = 0; i < 200000L; i += 997)
            HB(i) = (char)(i >> 3);
        for (i = 0; i < 200000L; i += 997)
            if (HB(i) != (char)(i >> 3))
                break;
        res(i >= 200000L, "grosser Block lesen/schreiben");
        res(GlobalSize(h) >= 200000UL, "GlobalSize grosser Block");
        GlobalFree(h);
    }

    /* Profile */
    WritePrivateProfileString("W16", "eins", "1", "W16TEST.INI");
    WritePrivateProfileString("W16", "zwei", "zwei", "W16TEST.INI");
    a = GetPrivateProfileSection("W16", buf, sizeof(buf), "W16TEST.INI");
    res(a == 17 && buf[0] == 'e' && buf[7] == 'z', "GetPrivateProfileSection");
    for (i = 0; i < 8; i++) st[(int)i] = (BYTE)(i * 31);
    WritePrivateProfileStruct("W16", "st", st, 8, "W16TEST.INI");
    res(GetPrivateProfileStruct("W16", "st", st2, 8, "W16TEST.INI") && st2[7] == st[7],
        "Get/WritePrivateProfileStruct");

    /* Dateien (Windows 95) */
    RemoveDirectory("W16TDIR");
    res(CreateDirectory("W16TDIR", 0), "CreateDirectory");
    res((GetFileAttributes("W16TDIR") & 0x10) != 0, "GetFileAttributes Verzeichnis");
    res(RemoveDirectory("W16TDIR"), "RemoveDirectory");
    h = FindFirstFile("*.*", fd);
    res(h != (UINT)-1 && fd[44] != 0, "FindFirstFile");
    if (h != (UINT)-1) {
        res(FindNextFile(h, fd), "FindNextFile");
        FindClose(h);
    }
    res(LocalCountFree() > 0, "LocalCountFree");
    res(GetExePtr(GetCurrentTask()) != 0, "GetExePtr");
    {
        DWORD args[2];
        args[0] = (DWORD)(LPSTR)"Welt";
        a = FormatMessage(0x2400, "Hallo %1!s!%n", 0, 0, buf, sizeof(buf), args);
        res(a == 12 && buf[6] == 'W', "FormatMessage");
    }
}

/* ---- DDEML: Server und Kunde in dieser Task ---- */
static DWORD d_srv, d_cli, h_svc, h_top, h_item;
static int d_exec, d_poke, d_adv;
DWORD FAR PASCAL __export ddecb(UINT type, UINT fmt, DWORD hc, DWORD s1, DWORD s2,
                                DWORD hd, DWORD x1, DWORD x2)
{
    static BYTE b[32];
    (void)fmt; (void)hc; (void)x1; (void)x2;
    switch (type) {
    case 0x1062:                                /* XTYP_CONNECT          */
        return DdeCmpStringHandles(s1, h_top) == 0;
    case 0x20B0:                                /* XTYP_REQUEST          */
        return DdeCreateDataHandle(d_srv, (const BYTE FAR *)"Antwort", 8, 0, s2, CF_TEXT, 0);
    case 0x4050:                                /* XTYP_EXECUTE          */
        DdeGetData(hd, b, sizeof(b), 0);
        d_exec = b[0] == '[' && b[1] == 'T';
        return 0x8000;
    case 0x4090:                                /* XTYP_POKE             */
        DdeGetData(hd, b, sizeof(b), 0);
        d_poke = b[0] == '4' && b[1] == '2';
        return 0x8000;
    case 0x1030:                                /* XTYP_ADVSTART         */
        return 1;
    case 0x2022:                                /* XTYP_ADVREQ           */
        return DdeCreateDataHandle(d_srv, (const BYTE FAR *)"Neu", 4, 0, s2, CF_TEXT, 0);
    case 0x4010:                                /* XTYP_ADVDATA          */
        DdeGetData(hd, b, sizeof(b), 0);
        d_adv = b[0] == 'N';
        return 0x8000;
    }
    return 0;
}

static void t_dde(void)
{
    DWORD hc, hd, r;
    static BYTE b[64];
    MSG m;
    int i;
    res(DdeInitialize(&d_srv, ddecb, 0, 0) == 0, "DdeInitialize Server");
    res(DdeInitialize(&d_cli, ddecb, 0x10, 0) == 0, "DdeInitialize Kunde");
    h_svc = DdeCreateStringHandle(d_srv, "W16SRV", 0);
    h_top = DdeCreateStringHandle(d_srv, "Thema", 0);
    h_item = DdeCreateStringHandle(d_srv, "Wert", 0);
    res(h_svc && h_top && h_item, "DdeCreateStringHandle");
    res(DdeNameService(d_srv, h_svc, 0, 1) != 0, "DdeNameService");
    hc = DdeConnect(d_cli, h_svc, h_top, 0);
    res(hc != 0, "DdeConnect");
    if (hc) {
        hd = DdeClientTransaction(0, 0, hc, h_item, CF_TEXT, 0x20B0, 3000, &r);
        b[0] = 0;
        if (hd) {
            DdeGetData(hd, b, sizeof(b), 0);
            DdeFreeDataHandle(hd);
        }
        res(b[0] == 'A' && b[6] == 't', "DDE REQUEST");
        res(DdeClientTransaction((const BYTE FAR *)"[Test]", 7, hc, 0, 0, 0x4050, 3000, &r)
            && d_exec, "DDE EXECUTE");
        res(DdeClientTransaction((const BYTE FAR *)"42", 3, hc, h_item, CF_TEXT, 0x4090, 3000, &r)
            && d_poke, "DDE POKE");
        res(DdeClientTransaction(0, 0, hc, h_item, CF_TEXT, 0x1030, 3000, &r) != 0,
            "DDE ADVSTART");
        DdePostAdvise(d_srv, h_top, h_item);
        for (i = 0; i < 50 && !d_adv; i++)
            if (PeekMessage(&m, 0, 0x3E0, 0x3E8, PM_REMOVE))
                DispatchMessage(&m);
        res(d_adv, "DDE Advise-Daten");
        res(DdeClientTransaction(0, 0, hc, h_item, CF_TEXT, 0x8040, 3000, &r) != 0,
            "DDE ADVSTOP");
        res(DdeDisconnect(hc), "DdeDisconnect");
    }
    /* mit dem eingebauten Programm-Manager (rohes DDE) */
    {
        DWORD a = DdeCreateStringHandle(d_cli, "PROGMAN", 0);
        hc = DdeConnect(d_cli, a, a, 0);
        res(hc != 0, "DdeConnect PROGMAN");
        if (hc) {
            hd = DdeClientTransaction(0, 0, hc, a, CF_TEXT, 0x20B0, 3000, &r);
            res(hd != 0, "DDE REQUEST PROGMAN (Gruppen)");
            if (hd)
                DdeFreeDataHandle(hd);
            DdeDisconnect(hc);
        }
        DdeFreeStringHandle(d_cli, a);
    }
    DdeFreeStringHandle(d_srv, h_svc);
    DdeFreeStringHandle(d_srv, h_top);
    DdeFreeStringHandle(d_srv, h_item);
    res(DdeUninitialize(d_cli) && DdeUninitialize(d_srv), "DdeUninitialize");
}

/* ---- SwitchStackTo/SwitchStackBack ---- */
static UINT ss_old, ss_new, ss_back;
static int ss_sum;
static int deep(int n) { return n ? n + deep(n - 1) : 0; }
static void t_stack(void)
{
    UINT h = GlobalAlloc(GMEM_FIXED, 8192);
    UINT s = SELECTOROF(GlobalLock(h));
    volatile int lokal = 1234;
    ss_old = get_ss();
    SwitchStackTo(s, 8000, 256);
    ss_new = get_ss();
    ss_sum = deep(100) + lokal;                 /* Lokale auf dem neuen Stapel */
    SwitchStackBack();
    ss_back = get_ss();
    res(ss_new == s && ss_old != s, "SwitchStackTo (SS gewechselt)");
    res(ss_sum == 5050 + 1234, "Rahmen auf dem neuen Stapel");
    res(ss_back == ss_old && lokal == 1234, "SwitchStackBack");
    GlobalFree(h);
    {
        static BYTE ncb[64];                    /* NCB, Rueckgabe bei +1 */
        res((NetBIOSCall(ncb) & 0xFF) == 0xFB && ncb[1] == 0xFB, "NetBIOSCall (kein NetBIOS)");
    }
}

/* ---- TOOLHELP, SOUND, KEYBOARD, MMSYSTEM, Registry, Thunks ---- */
static void t_drv(void)
{
    UINT c = GetDriveType(2), a = GetDriveType(0), z = GetDriveType(25);
    hex("GetDriveType C:", c); hex("GetDriveType A:", a); hex("GetDriveType Z:", z);
    res(c == DRIVE_FIXED, "GetDriveType C: fest");
    res(z == 0, "GetDriveType Z: fehlt");
}

static void t_misc(void)
{
    static BYTE te[40], me[276], ge[36], li[6], ti[12];
    static char nm[16];
    static BYTE dat[8];
    DWORD k, v, t, n, l, lin, sp;
    UINT h;
    char FAR *p;
    *(DWORD FAR *)te = 40;
    for (n = 0, h = TaskFirst(te); h && n < 20; h = TaskNext(te), n++)
        if (te[26] == 'W' && te[27] == '1')
            break;
    res(h, "TaskFirst/TaskNext (W16TEST gefunden)");
    *(DWORD FAR *)me = 276;
    res(ModuleFirst(me) && me[4] != 0, "ModuleFirst");
    *(DWORD FAR *)ge = 36;
    for (n = 0, h = GlobalFirst(ge, 0); h && n < 5000; h = GlobalNext(ge, 0))
        n++;
    res(n > 10, "GlobalFirst/GlobalNext");
    hex("Bloecke", n);
    *(DWORD FAR *)li = 6;
    res(LocalInfo(li, SELECTOROF((void FAR *)li)) &&
        *(WORD FAR *)(li + 4) > 0, "LocalInfo");
    *(DWORD FAR *)ti = 12;
    res(TimerCount(ti) && *(DWORD FAR *)(ti + 4) > 0, "TimerCount");
    h = GlobalAlloc(GMEM_FIXED, 64);
    p = (char FAR *)GlobalLock(h);
    p[5] = 'x';
    res(MemoryRead(SELECTOROF(p), 5, dat, 1) == 1 && dat[0] == 'x', "MemoryRead");
    /* Thunk-Hilfen */
    lin = MapSL((DWORD)(void FAR *)p);
    sp = MapLS(lin + 5);
    res(lin != 0 && sp != 0 && *(char FAR *)sp == 'x', "MapSL/MapLS");
    UnMapLS(sp);
    GlobalFree(h);

    res(OpenSound() == 1, "OpenSound");
    SetVoiceAccent(1, 240, 128, 0, 0);
    SetVoiceNote(1, 37, 32, 0);
    res(CountVoiceNotes(1) == 1, "SetVoiceNote");
    StartSound();
    CloseSound();
    res(GetKeyboardType(0) == 4, "GetKeyboardType");
    res((OemKeyScan('A') & 0xFF) == 0x1E, "OemKeyScan");
    hex("Joysticks", joyGetNumDevs());
    hex("AUX", auxGetNumDevs());

    /* Registry wie Windows 95 */
    res(RegCreateKey(1, "W16Test", &k) == 0, "RegCreateKey");
    v = 0x12345678UL;
    res(RegSetValueEx(k, "Zahl", 0, 4, (BYTE FAR *)&v, 4) == 0, "RegSetValueEx");
    v = 0; l = 4;
    res(RegQueryValueEx(k, "Zahl", 0, &t, (BYTE FAR *)&v, &l) == 0 && t == 4 &&
        v == 0x12345678UL, "RegQueryValueEx");
    n = sizeof(nm); l = 4;
    res(RegEnumValue(k, 0, nm, &n, 0, &t, (BYTE FAR *)&v, &l) == 0 && nm[0] == 'Z',
        "RegEnumValue");
    res(RegDeleteValue(k, "Zahl") == 0, "RegDeleteValue");
    RegCloseKey(k);
    RegDeleteKey(1, "W16Test");
}

/* ---- WINSOCK (ohne Netz nur die Hilfen) ---- */
static void t_sock(void)
{
    static BYTE wd[400], sa[16];
    static char hn[64];
    UINT s;
    int l;
    void FAR *se;
    res(WSAStartup(0x0101, wd) == 0 && *(UINT FAR *)wd == 0x0101, "WSAStartup");
    res(inet_addr("10.0.2.15") == 0x0F02000AUL, "inet_addr");
    res(inet_ntoa(0x0F02000AUL)[0] == '1' && inet_ntoa(0x0F02000AUL)[8] == '5', "inet_ntoa");
    res(gethostname(hn, sizeof(hn)) == 0 && hn[0], "gethostname");
    se = getservbyname("http", "tcp");
    res(se && ((short FAR *)se)[4] == (short)htons(80), "getservbyname");
    s = socket(2, 1, 0);
    if (s == (UINT)-1) {
        hex("socket ohne Netz, Fehler", WSAGetLastError());
    } else {
        sa[0] = 2; sa[1] = 0;
        *(UINT FAR *)(sa + 2) = htons(5557);
        res(bind(s, sa, 16) == 0, "bind");
        res(listen(s, 2) == 0, "listen");
        l = 16;
        res(getsockname(s, sa, &l) == 0 && sa[3] == (5557 & 255), "getsockname");
        res(closesocket(s) == 0, "closesocket");
        /* Echo-Dienst des Testrechners (10.0.2.2:7777), wenn er laeuft */
        se = gethostbyname("10.0.2.2");
        res(se != 0, "gethostbyname");
        s = socket(2, 1, 0);
        sa[0] = 2; sa[1] = 0;
        *(UINT FAR *)(sa + 2) = htons(7777);
        sa[4] = 10; sa[5] = 0; sa[6] = 2; sa[7] = 2;
        if (connect(s, sa, 16) == 0) {
            static char eb[16];
            int n = 0, k;
            res(send(s, "Hallo Welt", 10, 0) == 10, "send");
            while (n < 10 && (k = recv(s, eb + n, 10 - n, 0)) > 0)
                n += k;
            res(n == 10 && eb[0] == 'H' && eb[9] == 't', "recv (Echo)");
        } else
            hex("connect 10.0.2.2:7777, Fehler", WSAGetLastError());
        closesocket(s);
    }
    res(WSACleanup() == 0, "WSACleanup");
}

/* Metadatei: Rechteck, Linie, Text aufzeichnen, dann abspielen */
static HANDLE mf;
/* GetDCState/SetDCState, CreateDIBSection, GetDIBits */
static struct { BITMAPINFOHEADER h; RGBQUAD c[4]; } dbi;
static void t_dib(void)
{
    HDC m = CreateCompatibleDC(0), st, m2;
    HBITMAP hb, ob, b2, ob2;
    DWORD bp = 0, org;
    BYTE FAR *bits;
    HBRUSH k;
    MSG msg;
    BITMAP bmo;
    static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } gi;
    static BYTE row[64];
    int x, y, ok;
    /* DC-Zustand */
    SetTextColor(m, RGB(255, 0, 0));
    SetWindowOrg(m, 5, 7);
    st = GetDCState(m);
    res(st != 0, "GetDCState");
    SetTextColor(m, 0);
    SetWindowOrg(m, 0, 0);
    SetDCState(m, st);
    org = GetWindowOrg(m);
    res(GetTextColor(m) == RGB(255, 0, 0) && LOWORD(org) == 5 && HIWORD(org) == 7,
        "SetDCState (Farbe, Ursprung)");
    res(GetTextColor(st) == RGB(255, 0, 0), "GetDCState (Kopie)");
    DeleteDC(st);
    SetWindowOrg(m, 0, 0);
    /* DIB-Abschnitt 32x16x8, Farben schwarz, rot, eine Mischfarbe */
    dbi.h.biSize = sizeof(BITMAPINFOHEADER);
    dbi.h.biWidth = 32;
    dbi.h.biHeight = 16;
    dbi.h.biPlanes = 1;
    dbi.h.biBitCount = 8;
    dbi.h.biClrUsed = 3;
    dbi.c[1].rgbRed = 255;
    dbi.c[2].rgbRed = 37; dbi.c[2].rgbGreen = 91; dbi.c[2].rgbBlue = 140;
    hb = CreateDIBSection(m, &dbi, 0, &bp, 0, 0);
    res(hb != 0 && bp != 0, "CreateDIBSection");
    if (!hb || !bp)
        return;
    bits = (BYTE FAR *)bp;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 32; x++)
            bits[y * 32 + x] = (BYTE)(x < 16 ? 2 : 1);
    ob = SelectObject(m, hb);
    /* Zeile 0 der Bits ist die unterste */
    res(GetPixel(m, 20, 15) == RGB(255, 0, 0), "DIB-Abschnitt: Bits -> Bitmap");
    k = SelectObject(m, GetStockObject(BLACK_BRUSH));
    PatBlt(m, 0, 0, 8, 4, PATCOPY);             /* oben links schwarz */
    SelectObject(m, k);
    PeekMessage(&msg, 0, 0, 0, PM_NOREMOVE);    /* Abgleich           */
    ok = bits[15 * 32 + 0] == 0 && bits[15 * 32 + 7] == 0 && bits[12 * 32 + 7] == 0;
    res(ok, "DIB-Abschnitt: Gezeichnetes in den Bits");
    ok = bits[11 * 32 + 0] == 2 && bits[15 * 32 + 8] == 2 && bits[0] == 2 &&
         bits[15 * 32 + 20] == 1;
    res(ok, "DIB-Abschnitt: Mischfarbe unveraendert");
    /* Programm schreibt, BitBlt holt es */
    bits[0 * 32 + 3] = 1;
    m2 = CreateCompatibleDC(0);
    b2 = CreateCompatibleBitmap(m, 32, 16);
    ob2 = SelectObject(m2, b2);
    BitBlt(m2, 0, 0, 32, 16, m, 0, 0, SRCCOPY);
    res(GetPixel(m2, 3, 15) == RGB(255, 0, 0), "DIB-Abschnitt: BitBlt liest Bits");
    GetObject(hb, sizeof bmo, &bmo);
    res((DWORD)bmo.bmBits == bp, "GetObject bmBits");
    /* GetDIBits: Kopf und 24 Bit */
    gi.h.biSize = sizeof(BITMAPINFOHEADER);
    gi.h.biBitCount = 0;
    res(GetDIBits(m2, b2, 0, 16, 0, (BITMAPINFO FAR *)&gi, 0) != 0 &&
        gi.h.biWidth == 32 && gi.h.biHeight == 16 && gi.h.biBitCount != 0,
        "GetDIBits (Kopf)");
    SelectObject(m2, ob2);
    gi.h.biBitCount = 24;
    gi.h.biCompression = 0;
    ok = GetDIBits(m2, b2, 0, 1, row, (BITMAPINFO FAR *)&gi, 0) == 1;
    /* unterste Zeile (DIB-Zeile 0): Punkt 3 und 20 rot (BGR) */
    res(ok && row[9] == 0 && row[11] == 255 && row[60] == 0 && row[62] == 255,
        "GetDIBits (24 Bit)");
    hex("Punkt 3 BGR", ((DWORD)row[9] << 16) | ((DWORD)row[10] << 8) | row[11]);
    DeleteDC(m2);
    DeleteObject(b2);
    SelectObject(m, ob);
    DeleteDC(m);
    res(DeleteObject(hb), "DeleteObject(DIB-Abschnitt)");
}

/* RLE-DIBs: 640x120 in RLE8 (ungepackt 76.800 Byte, mehr als ein
   Segment), Sprung und Rohwerte, RLE4, SetDIBits in Baendern */
static struct { BITMAPINFOHEADER h; RGBQUAD c[16]; } rbi;
static BYTE rle[1400];
static void rbi_set(WORD w, WORD h, WORD bpp, DWORD comp, DWORD sz)
{
    rbi.h.biSize = sizeof(BITMAPINFOHEADER);
    rbi.h.biWidth = w;
    rbi.h.biHeight = h;
    rbi.h.biPlanes = 1;
    rbi.h.biBitCount = bpp;
    rbi.h.biCompression = comp;
    rbi.h.biSizeImage = sz;
    rbi.h.biClrUsed = 3;
    rbi.c[1].rgbRed = 255;                      /* 1 rot, 2 blau, 0 schwarz */
    rbi.c[2].rgbBlue = 255;
}
/* Musterpinsel: DIB-Muster (1 Bit, Schachbrett rot/blau), Ursprung,
   einfarbige Bitmap (Text-/Hintergrundfarbe), Schraffur */
static void t_pat(void)
{
    static struct { BITMAPINFOHEADER h; RGBQUAD c[2]; DWORD b[8]; } pi;
    static WORD mono[8] = { 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0 };
    HDC m = CreateCompatibleDC(0);
    HBITMAP hb = CreateCompatibleBitmap(GetDC(0), 16, 16), ob, mb;
    HGLOBAL g;
    HBRUSH br, k;
    LOGBRUSH lb;
    DWORD o;
    int y, ok;
    ob = SelectObject(m, hb);
    pi.h.biSize = sizeof(BITMAPINFOHEADER);
    pi.h.biWidth = 8; pi.h.biHeight = 8; pi.h.biPlanes = 1; pi.h.biBitCount = 1;
    pi.c[0].rgbRed = 255; pi.c[1].rgbBlue = 255;
    for (y = 0; y < 8; y++)
        pi.b[y] = y & 1 ? 0x55 : 0xAA;  /* oberste Zeile (y 7): 55h      */
    g = GlobalAlloc(GMEM_MOVEABLE, sizeof pi);
    hmemcpy(GlobalLock(g), &pi, sizeof pi);
    GlobalUnlock(g);
    br = CreateDIBPatternBrush(g, DIB_RGB_COLORS);
    k = SelectObject(m, br);
    PatBlt(m, 0, 0, 16, 16, PATCOPY);
    ok = GetPixel(m, 0, 0) == RGB(255, 0, 0) && GetPixel(m, 1, 0) == RGB(0, 0, 255) &&
         GetPixel(m, 0, 1) == RGB(0, 0, 255) && GetPixel(m, 9, 0) == RGB(0, 0, 255);
    res(ok, "CreateDIBPatternBrush: Schachbrett");
    GetObject(br, sizeof lb, &lb);
    res(lb.lbStyle == BS_DIBPATTERN, "GetObject: BS_DIBPATTERN");
    PatBlt(m, 0, 0, 16, 16, WHITENESS);     /* Weiss UND Muster = Muster */
    PatBlt(m, 0, 0, 16, 16, 0x00A000C9L);
    ok = GetPixel(m, 0, 0) == RGB(255, 0, 0) && GetPixel(m, 1, 0) == RGB(0, 0, 255);
    PatBlt(m, 0, 0, 16, 16, BLACKNESS);     /* Schwarz ODER Muster        */
    PatBlt(m, 0, 0, 16, 16, 0x00FA0089L);
    res(ok && GetPixel(m, 2, 0) == RGB(255, 0, 0) && GetPixel(m, 2, 1) == RGB(0, 0, 255),
        "PatBlt DPa/DPo mit Musterpinsel");
    o = SetBrushOrg(m, 1, 0);
    UnrealizeObject(br);
    PatBlt(m, 0, 0, 16, 16, PATCOPY);
    res(o == 0 && GetPixel(m, 0, 0) == RGB(0, 0, 255) && GetPixel(m, 1, 0) == RGB(255, 0, 0),
        "SetBrushOrg verschiebt das Muster");
    SetBrushOrg(m, 0, 0);
    SelectObject(m, k);
    {                                   /* auf dem Bildschirm (Ebenen)   */
        HDC sd = GetDC(0);
        k = SelectObject(sd, br);
        PatBlt(sd, 200, 200, 21, 5, PATCOPY);
        ok = GetPixel(sd, 200, 200) == RGB(255, 0, 0) && GetPixel(sd, 201, 200) == RGB(0, 0, 255) &&
             GetPixel(sd, 219, 201) == RGB(255, 0, 0);
        PatBlt(sd, 200, 200, 21, 5, WHITENESS);
        PatBlt(sd, 200, 200, 21, 5, 0x00A000C9L);
        ok = ok && GetPixel(sd, 203, 202) == RGB(0, 0, 255) && GetPixel(sd, 220, 204) == RGB(255, 0, 0);
        SelectObject(sd, k);
        ReleaseDC(0, sd);
        res(ok, "Musterpinsel auf dem Bildschirm");
    }
    DeleteObject(br);
    GlobalFree(g);
    /* einfarbige Bitmap, je Zeile F0h: 1 = Hintergrund-, 0 = Textfarbe */
    mb = CreateBitmap(16, 8, 1, 1, mono);
    br = CreatePatternBrush(mb);
    SetTextColor(m, RGB(0, 128, 0));
    SetBkColor(m, RGB(255, 255, 0));
    k = SelectObject(m, br);
    PatBlt(m, 0, 0, 16, 16, PATCOPY);
    ok = GetPixel(m, 0, 3) == RGB(255, 255, 0) && GetPixel(m, 4, 3) == RGB(0, 128, 0) &&
         GetPixel(m, 8, 3) == RGB(255, 255, 0);
    SelectObject(m, k);
    DeleteObject(br);
    DeleteObject(mb);
    res(ok, "CreatePatternBrush (einfarbig): Text-/Hintergrundfarbe");
    /* Schraffur waagerecht: Linie in Zeile 3, sonst Hintergrund */
    br = CreateHatchBrush(HS_HORIZONTAL, RGB(255, 0, 0));
    k = SelectObject(m, br);
    PatBlt(m, 0, 0, 16, 16, PATCOPY);
    GetObject(br, sizeof lb, &lb);
    ok = GetPixel(m, 5, 3) == RGB(255, 0, 0) && GetPixel(m, 5, 11) == RGB(255, 0, 0) &&
         GetPixel(m, 5, 4) == RGB(255, 255, 0) && lb.lbStyle == BS_HATCHED &&
         lb.lbHatch == HS_HORIZONTAL;
    res(ok, "CreateHatchBrush: Linien und Hintergrund");
    SelectObject(m, k);
    DeleteObject(br);
    SelectObject(m, ob);
    DeleteObject(hb);
    DeleteDC(m);
}
static void t_rle(void)
{
    HDC m = CreateCompatibleDC(0);
    HBITMAP hb, ob, b2;
    WORD n = 0, y;
    int ok;
    static BYTE band[3 * 16];
    /* DIB-Zeile 0 (unten): roh 1 2 1 2; Zeile 1: Sprung 10, 5 x rot */
    rle[n++] = 0; rle[n++] = 4; rle[n++] = 1; rle[n++] = 2; rle[n++] = 1; rle[n++] = 2;
    rle[n++] = 0; rle[n++] = 0;
    rle[n++] = 0; rle[n++] = 2; rle[n++] = 10; rle[n++] = 0;
    rle[n++] = 5; rle[n++] = 1; rle[n++] = 0; rle[n++] = 0;
    for (y = 2; y < 120; y++) {                 /* links rot, rechts blau */
        rle[n++] = 255; rle[n++] = 1; rle[n++] = 65; rle[n++] = 1;
        rle[n++] = 255; rle[n++] = 2; rle[n++] = 65; rle[n++] = 2;
        rle[n++] = 0; rle[n++] = 0;
    }
    rle[n++] = 0; rle[n++] = 1;
    rbi_set(640, 120, 8, BI_RLE8, n);
    hb = CreateDIBitmap(m, &rbi.h, CBM_INIT, rle, (BITMAPINFO FAR *)&rbi, DIB_RGB_COLORS);
    res(hb != 0, "CreateDIBitmap RLE8 640x120");
    if (hb) {
        ob = SelectObject(m, hb);
        ok = GetPixel(m, 10, 50) == RGB(255, 0, 0) && GetPixel(m, 600, 50) == RGB(0, 0, 255) &&
             GetPixel(m, 319, 2) == RGB(255, 0, 0) && GetPixel(m, 320, 2) == RGB(0, 0, 255);
        res(ok, "RLE8: Laeufe (links rot, rechts blau)");
        ok = GetPixel(m, 0, 119) == RGB(255, 0, 0) && GetPixel(m, 1, 119) == RGB(0, 0, 255) &&
             GetPixel(m, 4, 119) == RGB(0, 0, 0);
        res(ok, "RLE8: Rohwerte");
        ok = GetPixel(m, 9, 118) == RGB(0, 0, 0) && GetPixel(m, 10, 118) == RGB(255, 0, 0) &&
             GetPixel(m, 14, 118) == RGB(255, 0, 0) && GetPixel(m, 15, 118) == RGB(0, 0, 0);
        res(ok, "RLE8: Sprung");
        /* StretchDIBits auf die Haelfte */
        b2 = CreateCompatibleBitmap(m, 320, 60);
        SelectObject(m, b2);
        PatBlt(m, 0, 0, 320, 60, WHITENESS);
        ok = StretchDIBits(m, 0, 0, 320, 60, 0, 0, 640, 120, rle, (BITMAPINFO FAR *)&rbi,
                           DIB_RGB_COLORS, SRCCOPY) != 0;
        res(ok && GetPixel(m, 5, 30) == RGB(255, 0, 0) && GetPixel(m, 300, 30) == RGB(0, 0, 255),
            "StretchDIBits RLE8 verkleinert");
        SelectObject(m, ob);
        DeleteObject(b2);
        DeleteObject(hb);
    }
    /* RLE4 16x2: Lauf mit zwei Farben im Wechsel, roh 2 1 2 */
    n = 0;
    rle[n++] = 6; rle[n++] = 0x12; rle[n++] = 0; rle[n++] = 0;
    rle[n++] = 0; rle[n++] = 3; rle[n++] = 0x21; rle[n++] = 0x20; rle[n++] = 0; rle[n++] = 0;
    rle[n++] = 0; rle[n++] = 1;
    rbi_set(16, 2, 4, BI_RLE4, n);
    hb = CreateDIBitmap(m, &rbi.h, CBM_INIT, rle, (BITMAPINFO FAR *)&rbi, DIB_RGB_COLORS);
    if (hb) {
        ob = SelectObject(m, hb);
        ok = GetPixel(m, 0, 1) == RGB(255, 0, 0) && GetPixel(m, 1, 1) == RGB(0, 0, 255) &&
             GetPixel(m, 5, 1) == RGB(0, 0, 255) && GetPixel(m, 6, 1) == RGB(0, 0, 0) &&
             GetPixel(m, 0, 0) == RGB(0, 0, 255) && GetPixel(m, 1, 0) == RGB(255, 0, 0) &&
             GetPixel(m, 2, 0) == RGB(0, 0, 255) && GetPixel(m, 3, 0) == RGB(0, 0, 0);
        SelectObject(m, ob);
        DeleteObject(hb);
    } else
        ok = 0;
    res(ok, "CreateDIBitmap RLE4");
    /* SetDIBits: nur DIB-Zeilen 2..4 (Puffer mit drei Zeilen) */
    for (y = 0; y < sizeof band; y++)
        band[y] = 1;
    rbi_set(16, 8, 8, BI_RGB, 0);
    {                                           /* farbig wie der Schirm */
        HDC s = GetDC(0);
        hb = CreateCompatibleBitmap(s, 16, 8);
        ReleaseDC(0, s);
    }
    ob = SelectObject(m, hb);
    PatBlt(m, 0, 0, 16, 8, WHITENESS);
    SelectObject(m, ob);
    ok = SetDIBits(m, hb, 2, 3, band, (BITMAPINFO FAR *)&rbi, DIB_RGB_COLORS) == 3;
    SelectObject(m, hb);
    ok = ok && GetPixel(m, 0, 2) == RGB(255, 255, 255) && GetPixel(m, 0, 3) == RGB(255, 0, 0) &&
         GetPixel(m, 15, 5) == RGB(255, 0, 0) && GetPixel(m, 0, 6) == RGB(255, 255, 255);
    res(ok, "SetDIBits Band (Zeilen 2..4)");

    SelectObject(m, ob);
    DeleteObject(hb);
    DeleteDC(m);
}

static void t_meta(void)
{
    HDC m = CreateMetaFile(0);
    HBRUSH b = CreateSolidBrush(RGB(255, 0, 0));
    res(m != 0, "CreateMetaFile");
    SelectObject(m, b);
    Rectangle(m, 0, 0, 60, 30);
    MoveTo(m, 0, 40);
    LineTo(m, 60, 40);
    TextOut(m, 0, 45, "Meta", 4);
    mf = CloseMetaFile(m);
    DeleteObject(b);
    res(mf != 0, "CloseMetaFile");
    if (mf) {
        WORD FAR *w = (WORD FAR *)GlobalLock(mf);
        res(w[0] == 1 && w[1] == 9 && w[3] > 20, "Metadatei-Kopf");
        hex("Groesse (Worte)", w[3]);
        GlobalUnlock(mf);
    }
}

static void paint(HWND hw, HDC dc)
{
    RECT r;
    POINT bz[4];
    static POINT pp[16];
    static BYTE pt[16];
    int n;
    /* Metadatei abspielen bei (10,10) */
    SaveDC(dc);
    SetViewportOrg(dc, 10, 10);
    if (mf)
        PlayMetaFile(dc, mf);
    RestoreDC(dc, -1);
    /* Boegen */
    Arc(dc, 90, 10, 170, 70, 170, 40, 90, 40);
    Chord(dc, 180, 10, 260, 70, 260, 40, 180, 40);
    Pie(dc, 270, 10, 350, 70, 350, 40, 310, 10);
    RoundRect(dc, 360, 10, 440, 70, 20, 20);
    /* Pfad */
    BeginPath(dc);
    MoveTo(dc, 10, 90);
    LineTo(dc, 70, 90);
    LineTo(dc, 40, 140);
    CloseFigure(dc);
    EndPath(dc);
    n = GetPath(dc, pp, pt, 16);
    StrokeAndFillPath(dc);
    /* Bezier */
    bz[0].x = 90; bz[0].y = 140; bz[1].x = 110; bz[1].y = 80;
    bz[2].x = 150; bz[2].y = 160; bz[3].x = 170; bz[3].y = 90;
    PolyBezier(dc, bz, 4);
    /* Win95-Rahmen */
    SetRect(&r, 190, 90, 260, 130);
    DrawEdge(dc, &r, 5, 0x080F);                /* EDGE_RAISED, BF_RECT|MIDDLE */
    SetRect(&r, 270, 90, 300, 120);
    DrawFrameControl(dc, &r, 4, 0x0400);        /* Kontrollkaestchen, an */
    SetRect(&r, 310, 90, 340, 120);
    DrawFrameControl(dc, &r, 3, 1);             /* Pfeil runter          */
    /* FloodFill: Rahmen zeichnen, innen fuellen */
    Rectangle(dc, 360, 90, 440, 140);
    {
        HBRUSH g = CreateSolidBrush(RGB(0, 128, 0)), o = SelectObject(dc, g);
        FloodFill(dc, 400, 115, RGB(0, 0, 0));
        SelectObject(dc, o);
        DeleteObject(g);
    }
    if (lf) {
        res(n == 3, "GetPath (3 Punkte)");
        res(GetPixel(dc, 400, 115) == RGB(0, 128, 0), "FloodFill");
        res(GetPixel(dc, 30, 25) == RGB(255, 0, 0), "PlayMetaFile (rotes Rechteck)");
        res(IsGDIObject(dc) == 7, "IsGDIObject(DC)");
        res(WindowFromDC(dc) == hw, "WindowFromDC");
    }
}

/* Bildlauf und BitBlt auf dem Bildschirm (6.6 Stufe 2: Bits ueber die
   Latches bzw. gdi_move): Muster in A zeichnen, Block B Punkt fuer Punkt
   merken, verschieben, dann muss jeder Punkt (x, y) in B gleich dem
   gemerkten (x - dx, y - dy) sein */
#define SBX 40
#define SBY 30
#define SBW 64
#define SBH 48
static WORD snap[SBH][SBW];
static const COLORREF stab[8] = {
    RGB(0, 0, 0), RGB(255, 0, 0), RGB(0, 128, 0), RGB(0, 0, 255),
    RGB(255, 255, 0), RGB(0, 255, 255), RGB(255, 0, 255), RGB(255, 255, 255)
};
static WORD pk(COLORREF c) { return (WORD)(((c >> 4) & 0xF) | ((c >> 8) & 0xF0) | ((c >> 12) & 0xF00)); }
static void s_fill(HDC dc)
{
    int x, y;
    for (y = 0; y < 100; y++)
        for (x = 0; x < 160; x++)
            SetPixel(dc, x, y, stab[(x * 7 + y * 13 + (x >> 2) * (y >> 2)) & 7]);
    for (y = 0; y < SBH; y++)
        for (x = 0; x < SBW; x++)
            snap[y][x] = pk(GetPixel(dc, SBX + x, SBY + y));
}
static void s_check(HDC dc, int dx, int dy, const char FAR *what)
{
    int x, y, bad = 0;
    for (y = 0; y < SBH; y++)
        for (x = 0; x < SBW; x++)
            if (x - dx >= 0 && x - dx < SBW && y - dy >= 0 && y - dy < SBH &&
                pk(GetPixel(dc, SBX + x, SBY + y)) != snap[y - dy][x - dx])
                bad++;
    res(!bad, what);
    if (bad)
        hex("  falsche Punkte", bad);
}
static void t_scroll(HWND h)
{
    static const short sw[4][2] = { { 0, -5 }, { -5, 0 }, { 8, 3 }, { 3, 4 } };
    static const char FAR *sn[4] = { "ScrollWindow (0,-5)", "ScrollWindow (-5,0)",
                                     "ScrollWindow (8,3)", "ScrollWindow (3,4)" };
    HDC dc = GetDC(h);
    RECT a, u;
    int i;
    SetRect(&a, 0, 0, 160, 100);
    ValidateRect(h, 0);
    for (i = 0; i < 4; i++) {
        s_fill(dc);
        ScrollWindow(h, sw[i][0], sw[i][1], &a, 0);
        s_check(dc, sw[i][0], sw[i][1], sn[i]);
        if (i == 1) {
            GetUpdateRect(h, &u, 0);
            res(u.left == 155 && u.top == 0 && u.right == 160 && u.bottom == 100,
                "ScrollWindow: nur der Streifen ungueltig");
        }
        ValidateRect(h, 0);
    }
    s_fill(dc);
    ScrollDC(dc, 3, -2, &a, &a, 0, &u);
    s_check(dc, 3, -2, "ScrollDC (3,-2)");
    s_fill(dc);
    ScrollDC(dc, 0, 6, &a, &a, 0, &u);
    s_check(dc, 0, 6, "ScrollDC (0,6)");
    res(u.left == 0 && u.top == 0 && u.right == 160 && u.bottom == 6,
        "ScrollDC: nur der Streifen gemeldet");
    s_fill(dc);
    BitBlt(dc, 3, 3, 150, 90, dc, 0, 0, SRCCOPY);
    s_check(dc, 3, 3, "BitBlt Bildschirm (+3,+3)");
    s_fill(dc);
    BitBlt(dc, 0, 0, 150, 90, dc, 5, 2, SRCCOPY);
    s_check(dc, -5, -2, "BitBlt Bildschirm (-5,-2)");
    ReleaseDC(h, dc);
}

/* absolute Mauskoordinate (0..65535) fuer Punkt 50 bei Bildgroesse sz,
   aufgerundet - ohne 32-Bit-Division */
static UINT absk(UINT sz)
{
    UINT q = 65535u / sz, r = 65535u % sz + 1;
    return 50 * q + (50 * r + sz - 1) / sz;
}
static int done, n_kd, n_ku, n_ch, n_lb;
static POINT cpos;
LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    PAINTSTRUCT ps;
    switch (m) {
    case WM_USER:                               /* Eingabe einspeisen     */
        SetFocus(h);
        keybd_event('Q', 0);                    /* Q druecken             */
        keybd_event(0x8000 | 'Q', 0);           /* und los                */
        mouse_event(0x8001, absk(GetSystemMetrics(SM_CXSCREEN)),
                    absk(GetSystemMetrics(SM_CYSCREEN)), 0);
        GetCursorPos(&cpos);
        mouse_event(0x0002, 0, 0, 0);           /* links runter           */
        mouse_event(0x0004, 0, 0, 0);           /* links hoch             */
        PostMessage(h, WM_USER + 1, 0, 0);
        return 0;
    case WM_USER + 1:
        res(cpos.x == 50 && cpos.y == 50, "mouse_event (Position)");
        res(n_lb == 1, "mouse_event (Klick)");
        res(n_kd == 1 && n_ku == 1, "keybd_event (KEYDOWN/KEYUP)");
        res(n_ch == 1, "keybd_event (WM_CHAR q)");
        t_scroll(h);
        InvalidateRect(h, 0, TRUE);
        return 0;
    case WM_KEYDOWN: if (w == 'Q') n_kd++; return 0;
    case WM_KEYUP: if (w == 'Q') n_ku++; return 0;
    case WM_CHAR: if (w == 'q') n_ch++; return 0;
    case WM_LBUTTONDOWN: n_lb++; return 0;
    case WM_PAINT:
        BeginPaint(h, &ps);
        paint(h, ps.hdc);
        EndPaint(h, &ps);
        if (lf && !done && n_kd + n_ku + n_lb) {
            done = 1;
            wsprintf(lb, "Ende: %d OK, %d FEHLER\r\n", nok, nerr);
            out(lb);
            _lclose(lf);
            lf = 0;
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}

/* WinExec eines Programms, das sofort endet (wie WRKGADM im Setup von
   Access 2.0): der Aufrufer muss danach weiterlaufen */
/* Rueckruf aus der Task, die endet: DS ueber __loadds (Code und
   DGROUP-Bezug sind fuer beide Instanzen dieselben - die erste gilt) */
static int nf_exit, nf_code;
BOOL FAR PASCAL __export __loadds nfycb(WORD id, DWORD d)
{
    if (id == 5) {                              /* NFY_EXITTASK          */
        nf_exit++;
        nf_code = LOWORD(d) & 0xFF;
    }
    return 0;
}

static void t_exec(void)
{
    WORD r;
    NotifyRegister(0, (FARPROC)nfycb, 0);
    r = WinExec("W16TEST.EXE /X", SW_SHOWNORMAL);
    res(r > 32, "WinExec (Programm endet sofort)");
    res(nf_exit == 1 && nf_code == 7, "NotifyRegister (NFY_EXITTASK)");
    NotifyUnRegister(0);
}

/* Schutzverletzung in einem anderen Programm (6.6): die Kind-Instanz
   greift ueber einen Kernelselektor zu (GDT 10h, DPL 0: #GP beim Laden -
   QEMU prueft Zugriffe ueber den Nullselektor nicht), die GUI beendet nur sie, zeigt die
   Meldung "Anwendungsfehler" (Test: Eingabe) - diese Instanz laeuft
   weiter und sieht NFY_EXITTASK mit Code FFh */
static void t_fault(void)
{
    WORD r;
    nf_exit = nf_code = 0;
    NotifyRegister(0, (FARPROC)nfycb, 0);
    r = WinExec("W16TEST.EXE /F", SW_SHOWNORMAL);
    res(r > 32, "WinExec (Programm mit Schutzverletzung)");
    res(nf_exit == 1 && nf_code == 0xFF, "Schutzverletzung: nur das Programm beendet");
    NotifyUnRegister(0);
}
static void gp_now(volatile int FAR *p) { *p = 1; }

/* Drucken: Standarddrucker ueber PrintDlg, eine Seite in eine Datei */
BOOL FAR PASCAL __export __loadds prabort(HDC h, int code)
{
    (void)h; (void)code;
    return 1;
}
/* Druck Stufe 2: Weisse Punkte im 8x8-Feld ab x, y (Raster statt Schwelle) */
static int pwhite(HDC h, int x, int y)
{
    int i, j, n = 0;
    for (j = 0; j < 8; j++)
        for (i = 0; i < 8; i++)
            if ((GetPixel(h, x + i, y + j) & 0xFFFFFFUL) == 0xFFFFFFUL)
                n++;
    return n;
}
static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } gbi;
static BYTE gpx[64 * 8];

static void t_print(void)
{
    PRINTDLG pd;
    DOCINFO di;
    HFONT f, of;
    HDC h;
    HFILE fh;
    int i, dpi;
    char FAR *z = (char FAR *)&pd;
    for (i = 0; i < sizeof(pd); i++)
        z[i] = 0;
    pd.lStructSize = sizeof(pd);
    pd.Flags = PD_RETURNDEFAULT | PD_RETURNDC;
    res(PrintDlg(&pd) && pd.hDC && pd.hDevMode && pd.hDevNames, "PrintDlg (Standarddrucker)");
    if (!(h = pd.hDC))
        return;
    {   /* DEVNAMES = [windows] device= (Name, Anschluss), DN_DEFAULTPRN */
        static char dv[80];
        LPDEVNAMES dn = (LPDEVNAMES)GlobalLock(pd.hDevNames);
        int k, j;
        GetProfileString("windows", "device", "", dv, sizeof(dv));
        for (k = 0; dv[k] && dv[k] != ','; k++)
            ;
        for (j = k + 1; dv[k] && dv[j] && dv[j] != ','; j++)
            ;
        dv[k] = 0;
        res(dn && lstrcmp((LPSTR)dn + dn->wDeviceOffset, dv) == 0 &&
            (!dv[j] || lstrcmp((LPSTR)dn + dn->wOutputOffset, dv + j + 1) == 0) &&
            (dn->wDefault & DN_DEFAULTPRN), "PrintDlg: DEVNAMES wie [windows] device=");
        GlobalUnlock(pd.hDevNames);
    }
    dpi = GetDeviceCaps(h, LOGPIXELSY);
    res(GetDeviceCaps(h, TECHNOLOGY) == DT_RASPRINTER && dpi >= 75 &&
        GetDeviceCaps(h, HORZRES) > 4 * dpi, "GetDeviceCaps (Drucker)");
    SetAbortProc(h, (ABORTPROC)prabort);
    di.cbSize = sizeof(di);
    di.lpszDocName = "W16TEST";
    di.lpszOutput = "W16TEST.PRN";
    res(StartDoc(h, &di) > 0 && StartPage(h) > 0, "StartDoc/StartPage");
    f = CreateFont(-MulDiv(24, dpi, 72), 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0, "Arial");
    of = SelectObject(h, f);
    TextOut(h, dpi / 2, dpi / 2, "AT-DOS druckt", 13);
    SelectObject(h, of);
    DeleteObject(f);
    TextOut(h, dpi / 2, dpi, "Grundschrift des Druckers", 25);
    Rectangle(h, dpi / 2, dpi * 2, dpi * 4, dpi * 4);
    Ellipse(h, dpi, dpi * 2 + dpi / 4, dpi * 3, dpi * 4 - dpi / 4);
    MoveTo(h, dpi / 2, dpi * 5);
    LineTo(h, dpi * 7, dpi * 9);
    {   /* Graustufen: Flaechen und ein Bild als Raster */
        RECT r;
        HBRUSH g = CreateSolidBrush(RGB(128, 128, 128));
        int x, y, n1, n2, n3;
        r.left = dpi / 2; r.top = dpi * 5; r.right = dpi * 2; r.bottom = dpi * 6;
        FillRect(h, &r, g);
        DeleteObject(g);
        n1 = pwhite(h, dpi, dpi * 5 + dpi / 2);
        gbi.h.biSize = sizeof(BITMAPINFOHEADER);
        gbi.h.biWidth = 64; gbi.h.biHeight = 8; gbi.h.biPlanes = 1; gbi.h.biBitCount = 8;
        for (x = 0; x < 256; x++) {
            gbi.c[x].rgbRed = gbi.c[x].rgbGreen = gbi.c[x].rgbBlue = (BYTE)x;
            gbi.c[x].rgbReserved = 0;
        }
        for (y = 0; y < 8; y++)             /* hell links, dunkel rechts  */
            for (x = 0; x < 64; x++)
                gpx[y * 64 + x] = (BYTE)(255 - x * 4);
        StretchDIBits(h, dpi / 2, dpi * 7, dpi * 3, dpi / 2, 0, 0, 64, 8,
                      gpx, (BITMAPINFO FAR *)&gbi, DIB_RGB_COLORS, SRCCOPY);
        n2 = pwhite(h, dpi / 2 + dpi * 3 / 2, dpi * 7 + dpi / 4);  /* Mitte   */
        n3 = pwhite(h, dpi / 2 + dpi * 3 - 16, dpi * 7 + dpi / 4); /* rechts  */
        res(n1 > 16 && n1 < 48, "Drucker: graue Flaeche gerastert");
        res(n2 > 8 && n2 < 56 && n3 < 16, "Drucker: Bild gerastert, ueber 640 Punkte breit");
    }
    res(EndPage(h) > 0 && EndDoc(h) > 0, "EndPage/EndDoc");
    DeleteDC(h);
    GlobalFree(pd.hDevMode);
    GlobalFree(pd.hDevNames);
    fh = _lopen("W16TEST.PRN", 0);
    res(fh != HFILE_ERROR && _llseek(fh, 0, 2) > 1000, "Druckausgabe (PCL) geschrieben");
    if (fh != HFILE_ERROR)
        _lclose(fh);
}

/* Druck Stufe 2b: Farbdrucker (PCL 5c, drei Ebenen) */
static void t_printc(void)
{
    DOCINFO di;
    HBRUSH b;
    HDC h;
    HFILE fh;
    RECT r;
    int dpi, x, y;
    DWORD c1, c2;
    static BYTE dm[68];
    h = CreateDC("ATPCL", "AT-DOS Farbdrucker", "FILE:", 0);
    res(h && GetDeviceCaps(h, NUMCOLORS) == 8 && GetDeviceCaps(h, PLANES) == 3,
        "Farbdrucker: CreateDC, 8 Farben");
    if (!h)
        return;
    res(ExtDeviceMode(0, 0, dm, "AT-DOS Farbdrucker", "LPT1:", 0, 0, 2) == IDOK &&
        lstrcmp((LPSTR)dm, "AT-DOS Farbdrucker") == 0 && *(short FAR *)(dm + 60) == 2,
        "Farbdrucker: ExtDeviceMode (Name, dmColor)");
    dpi = GetDeviceCaps(h, LOGPIXELSY);
    di.cbSize = sizeof(di);
    di.lpszDocName = "W16TEST Farbe";
    di.lpszOutput = "W16TESTC.PRN";
    res(StartDoc(h, &di) > 0 && StartPage(h) > 0, "Farbdrucker: StartDoc/StartPage");
    for (x = 0; x < 6; x++) {           /* Rot, Gruen, Blau, Cyan, Magenta, Gelb */
        static const DWORD __far col[6] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255),
                                            RGB(0, 255, 255), RGB(255, 0, 255), RGB(255, 255, 0) };
        b = CreateSolidBrush(col[x]);
        r.left = dpi / 2 + x * dpi; r.top = dpi / 2; r.right = r.left + dpi * 3 / 4; r.bottom = dpi * 3 / 2;
        FillRect(h, &r, b);
        DeleteObject(b);
    }
    b = CreateSolidBrush(RGB(255, 128, 0));     /* Orange: Mischfarbe     */
    r.left = dpi / 2; r.top = dpi * 2; r.right = dpi * 3; r.bottom = dpi * 3;
    FillRect(h, &r, b);
    DeleteObject(b);
    c1 = GetPixel(h, dpi, dpi) & 0xFFFFFFUL;
    for (y = 0, x = 0; x < 8; x++)              /* zwei Farben im Raster  */
        if ((GetPixel(h, dpi + x, dpi * 5 / 2) & 0xFFFFFFUL) != (GetPixel(h, dpi, dpi * 5 / 2) & 0xFFFFFFUL))
            y++;
    c2 = GetPixel(h, dpi * 4, dpi * 4) & 0xFFFFFFUL;
    res(c1 == RGB(255, 0, 0) && c2 == RGB(255, 255, 255), "Farbdrucker: Flaeche rot, Rest weiss");
    res(y > 0, "Farbdrucker: Mischfarbe gerastert");
    gbi.h.biSize = sizeof(BITMAPINFOHEADER);
    gbi.h.biWidth = 64; gbi.h.biHeight = 8; gbi.h.biPlanes = 1; gbi.h.biBitCount = 8;
    for (x = 0; x < 256; x++) {                 /* Verlauf rot -> blau    */
        gbi.c[x].rgbRed = (BYTE)(255 - x); gbi.c[x].rgbGreen = 0;
        gbi.c[x].rgbBlue = (BYTE)x; gbi.c[x].rgbReserved = 0;
    }
    for (y = 0; y < 8; y++)
        for (x = 0; x < 64; x++)
            gpx[y * 64 + x] = (BYTE)(x * 4);
    StretchDIBits(h, dpi / 2, dpi * 4, dpi * 4, dpi / 2, 0, 0, 64, 8,
                  gpx, (BITMAPINFO FAR *)&gbi, DIB_RGB_COLORS, SRCCOPY);
    TextOut(h, dpi / 2, dpi * 5, "AT-DOS Farbdrucker", 18);
    res(EndPage(h) > 0 && EndDoc(h) > 0, "Farbdrucker: EndPage/EndDoc");
    DeleteDC(h);
    fh = _lopen("W16TESTC.PRN", 0);
    res(fh != HFILE_ERROR && _llseek(fh, 0, 2) > 1000, "Farbdrucker: PCL 5c geschrieben");
    if (fh != HFILE_ERROR)
        _lclose(fh);
}

#ifndef POSTSCRIPT_PASSTHROUGH
#define POSTSCRIPT_PASSTHROUGH 4115
#endif
/* Druck Stufe 3: PostScript-Drucker (einfarbig und farbig) */
static void t_printps1(int color)
{
    static BYTE dm[68];
    static char buf[96];
    static const char __far ps[] =
        "gsave 0 setgray 4 setlinewidth newpath 1500 500 200 0 360 arc stroke grestore\n";
    DOCINFO di;
    HBRUSH b;
    HDC h;
    HFILE fh;
    RECT r;
    int dpi, x, n;
    const char *nm = color ? "W16TESTQ.PS" : "W16TESTP.PS";
    if (ExtDeviceMode(0, 0, dm, "AT-DOS PostScript-Drucker", "FILE:", 0, 0, 2) != IDOK) {
        res(0, "PostScript: ExtDeviceMode");
        return;
    }
    *(DWORD FAR *)(dm + 40) |= 0x800;           /* dmColor               */
    *(short FAR *)(dm + 60) = color ? 2 : 1;
    if (color) {                        /* farbig zugleich quer   */
        *(DWORD FAR *)(dm + 40) |= 1;
        *(short FAR *)(dm + 44) = 2;
    }
    h = CreateDC("ATPCL", "AT-DOS PostScript-Drucker", "FILE:", dm);
    res(h && GetDeviceCaps(h, NUMCOLORS) == (color ? 8 : 2),
        color ? "PostScript farbig: CreateDC, 8 Farben" : "PostScript: CreateDC, 2 Farben");
    if (!h)
        return;
    if (!color) {
        x = POSTSCRIPT_PASSTHROUGH;
        n = Escape(h, QUERYESCSUPPORT, 2, (LPSTR)&x, 0);
        buf[0] = 0;
        Escape(h, GETTECHNOLOGY, 0, 0, buf);
        res(n == 1 && lstrcmp(buf, "PostScript") == 0,
            "PostScript: GETTECHNOLOGY, POSTSCRIPT_PASSTHROUGH");
    }
    dpi = GetDeviceCaps(h, LOGPIXELSY);
    di.cbSize = sizeof(di);
    di.lpszDocName = color ? "W16TEST PostScript farbig" : "W16TEST PostScript";
    di.lpszOutput = nm;
    res(StartDoc(h, &di) > 0 && StartPage(h) > 0, "PostScript: StartDoc/StartPage");
    if (!color) {                       /* Kreis um (1500,500) Geraetepunkte */
        *(WORD FAR *)buf = sizeof(ps) - 1;
        lstrcpy(buf + 2, ps);
        res(Escape(h, PASSTHROUGH, 0, buf, 0) > 0, "PostScript: PASSTHROUGH");
    }
    for (x = 0; x < 6; x++) {
        static const DWORD __far col[6] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255),
                                            RGB(0, 255, 255), RGB(255, 0, 255), RGB(255, 255, 0) };
        b = CreateSolidBrush(col[x]);
        r.left = dpi / 2 + x * dpi; r.top = dpi * 2; r.right = r.left + dpi * 3 / 4; r.bottom = dpi * 3;
        FillRect(h, &r, b);
        DeleteObject(b);
    }
    Rectangle(h, dpi / 2, dpi / 2, dpi * 3, dpi * 3 / 2);
    Ellipse(h, dpi * 3, dpi / 2, dpi * 4, dpi * 3 / 2);
    TextOut(h, dpi / 2, dpi * 4, "AT-DOS PostScript-Drucker", 25);
    res(EndPage(h) > 0, "PostScript: EndPage Seite 1");
    StartPage(h);                       /* Seite 2: nur Text     */
    TextOut(h, dpi / 2, dpi / 2, "Seite 2", 7);
    res(EndPage(h) > 0 && EndDoc(h) > 0, "PostScript: EndPage/EndDoc");
    DeleteDC(h);
    fh = _lopen(nm, 0);
    n = fh != HFILE_ERROR ? _lread(fh, buf, 11) : 0;
    if (fh != HFILE_ERROR)
        _lclose(fh);
    res(n == 11 && buf[0] == '%' && buf[1] == '!' && buf[2] == 'P' && buf[3] == 'S',
        color ? "PostScript farbig: Datei geschrieben" : "PostScript: Datei geschrieben");
}
static void t_printps(void)
{
    t_printps1(0);
    t_printps1(1);
}

/* Nadeldrucker (DOTMATRX.PDR, Druck-DDI 1.1): alle vier Geraete in jeder
   Aufloesung, dazu quer, farbig und zwei Kopien. Die Dateien wertet
   tools/nadelbild.py aus */
static void t_nadel1(const char *dev, int q, int quer, int color, int kop, const char *fn)
{
    static BYTE dm[68];
    DOCINFO di;
    HBRUSH b;
    HDC h;
    HFILE fh;
    HPEN pn;
    RECT r;
    int dpi, x, w, hh, ok;
    static const DWORD __far col[6] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255),
                                        RGB(0, 255, 255), RGB(255, 0, 255), RGB(255, 255, 0) };
    ok = ExtDeviceMode(0, 0, dm, (LPSTR)dev, "FILE:", 0, 0, 2) == IDOK;
    *(DWORD FAR *)(dm + 40) |= 0x800 | 0x400 | 0x100 | 1;
    *(short FAR *)(dm + 44) = quer ? 2 : 1;
    *(short FAR *)(dm + 54) = kop;
    *(short FAR *)(dm + 58) = q;
    *(short FAR *)(dm + 60) = color ? 2 : 1;
    h = CreateDC("ATPCL", dev, "FILE:", dm);
    dpi = h ? GetDeviceCaps(h, LOGPIXELSY) : 0;
    res(ok && dpi == q, fn);
    if (!h)
        return;
    di.cbSize = sizeof(di);
    di.lpszDocName = fn;
    di.lpszOutput = fn;
    ok = StartDoc(h, &di) > 0 && StartPage(h) > 0;
    w = GetDeviceCaps(h, HORZRES);
    hh = GetDeviceCaps(h, VERTRES);
    Rectangle(h, 0, 0, w, hh);                  /* bis an den Rand       */
    MoveTo(h, 0, 0);                            /* Schraege: jeder       */
    LineTo(h, w, hh);                           /* Versatz faellt auf    */
    for (x = 0; x < 6; x++) {
        b = CreateSolidBrush(col[x]);
        r.left = dpi / 2 + x * dpi; r.top = dpi * 2; r.right = r.left + dpi * 3 / 4; r.bottom = dpi * 3;
        FillRect(h, &r, b);
        DeleteObject(b);
    }
    pn = SelectObject(h, CreatePen(PS_SOLID, dpi / 20, RGB(0, 0, 0)));
    Ellipse(h, dpi * 4, dpi / 2, dpi * 5, dpi * 3 / 2);
    DeleteObject(SelectObject(h, pn));
    TextOut(h, dpi / 2, dpi / 2, dev, lstrlen(dev));
    TextOut(h, dpi / 2, dpi * 4, "Franz jagt im komplett verwahrlosten Taxi", 41);
    ok = ok && EndPage(h) > 0 && EndDoc(h) > 0;
    DeleteDC(h);
    fh = _lopen(fn, 0);
    res(ok && fh != HFILE_ERROR && _llseek(fh, 0, 2) > 5000, "Nadeldrucker: Seite geschrieben");
    if (fh != HFILE_ERROR)
        _lclose(fh);
}
static void t_nadel(void)
{
    static const char __far e24[] = "AT-DOS Epson 24 Nadeln", e9[] = "AT-DOS Epson 9 Nadeln";
    static const char __far i24[] = "AT-DOS IBM 24 Nadeln", i9[] = "AT-DOS IBM 9 Nadeln";
    static char d[4][32];
    lstrcpy(d[0], e24); lstrcpy(d[1], e9); lstrcpy(d[2], i24); lstrcpy(d[3], i9);
    t_nadel1(d[0], 180, 0, 0, 1, "NE24_180.PRN");
    t_nadel1(d[0], 90, 0, 0, 1, "NE24_90.PRN");
    t_nadel1(d[0], 180, 1, 0, 2, "NE24_Q2.PRN");
    t_nadel1(d[0], 180, 0, 1, 1, "NE24_F.PRN");
    t_nadel1(d[0], 90, 1, 1, 1, "NE24_QF.PRN");
    t_nadel1(d[1], 216, 0, 0, 1, "NE9_216.PRN");
    t_nadel1(d[1], 144, 0, 0, 1, "NE9_144.PRN");
    t_nadel1(d[1], 72, 0, 0, 1, "NE9_72.PRN");
    t_nadel1(d[1], 144, 1, 1, 1, "NE9_QF.PRN");
    t_nadel1(d[2], 180, 0, 0, 1, "NI24_180.PRN");
    t_nadel1(d[2], 90, 0, 0, 1, "NI24_90.PRN");
    t_nadel1(d[3], 216, 0, 0, 1, "NI9_216.PRN");
    t_nadel1(d[3], 144, 0, 0, 1, "NI9_144.PRN");
}

/* Druck Stufe 3b: Auftrag an LPT1 geht ueber den Spooler (PRINT) */
static void t_spool(void)
{
    DOCINFO di;
    HDC h;
    DWORD t0;
    h = CreateDC("ATPCL", "AT-DOS Laserdrucker", "LPT1:", 0);
    if (!h) {
        res(0, "Spooler: CreateDC LPT1");
        return;
    }
    di.cbSize = sizeof(di);
    di.lpszDocName = "W16TEST Spooler";
    di.lpszOutput = 0;
    t0 = GetTickCount();
    res(StartDoc(h, &di) > 0 && StartPage(h) > 0, "Spooler: StartDoc/StartPage an LPT1");
    TextOut(h, 300, 300, "AT-DOS Spooler", 14);
    res(EndPage(h) > 0 && EndDoc(h) > 0, "Spooler: EndPage/EndDoc");
    hex("Spooler: Auftrag in ms", GetTickCount() - t0);
    DeleteDC(h);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    WNDCLASS wc;
    HWND h;
    MSG msg;
    (void)hp;
    if (cmd[0] == '/' && cmd[1] == 'X')
        return 7;
    if (cmd[0] == '/' && cmd[1] == 'F') {
        gp_now((volatile int FAR *)MAKELP(0x10, 0));   /* #GP       */
        return 9;
    }
    lf = _lcreat("W16TEST.TXT", 0);
    if (cmd[0] == '/' && cmd[1] == 'P') {       /* Druckereinrichtung von Hand */
        PRINTDLG pd;
        char FAR *z = (char FAR *)&pd;
        int i;
        for (i = 0; i < sizeof(pd); i++)
            z[i] = 0;
        pd.lStructSize = sizeof(pd);
        pd.Flags = PD_PRINTSETUP;
        i = PrintDlg(&pd);
        res(i, "Druckereinrichtung OK");
        if (i && pd.hDevNames) {
            LPDEVNAMES dn = (LPDEVNAMES)GlobalLock(pd.hDevNames);
            out((LPSTR)dn + dn->wDeviceOffset);
            out(" an ");
            out((LPSTR)dn + dn->wOutputOffset);
            out(dn->wDefault & DN_DEFAULTPRN ? " (Standard)\r\n" : "\r\n");
        }
        _lclose(lf);
        return 0;
    }
    t_kernel();
    t_meta();
    t_dde();
    t_drv();
    t_misc();
    t_sock();
    t_stack();
    t_dib();
    t_pat();
    t_rle();
    t_exec();
    t_fault();
    t_print();
    t_printc();
    t_printps();
    t_nadel();
    t_spool();
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.cbClsExtra = wc.cbWndExtra = 0;
    wc.hInstance = hi;
    wc.hIcon = 0;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    wc.lpszMenuName = 0;
    wc.lpszClassName = "W16TEST";
    RegisterClass(&wc);
    h = CreateWindow("W16TEST", "Win16-Pruefung", WS_OVERLAPPEDWINDOW,
                     10, 10, 470, 220, 0, 0, hi, 0);
    ShowWindow(h, show);
    UpdateWindow(h);
    PostMessage(h, WM_USER, 0, 0);
    while (GetMessage(&msg, 0, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    return msg.wParam;
}

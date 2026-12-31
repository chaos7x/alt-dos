/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s-Schicht: Werte, deren Soll aus der Beschreibung der Win32-API folgt
 * (kein Lauf unter Windows noetig). Aufruf W32DUR n: Gruppe n, das Ergebnis
 * haengt W32DUR.LOG an. Je Zeile "ok" oder "FALSCH", Wert, Soll. Gebaut und
 * gestartet von w32.sh; jede Gruppe laeuft fuer sich, damit ein Absturz oder
 * ein Haenger die anderen nicht mitnimmt.
 */
#include <windows.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <richedit.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define CINTERFACE
#define COBJMACROS
#include <ole2.h>

static FILE *lg;
static HINSTANCE hi;
static HWND top;
static int falsch;
static void val(const char *n, long v, long s)
{
    fprintf(lg, "%-6s %-22s %ld (%ld)\n", v == s ? "ok" : "FALSCH", n, v, s);
    falsch += v != s;
    fflush(lg);
}
static void str(const char *n, const char *v, const char *s)
{
    fprintf(lg, "%-6s %-22s '%s' ('%s')\n", !strcmp(v, s) ? "ok" : "FALSCH", n, v, s);
    falsch += strcmp(v, s) != 0;
    fflush(lg);
}
static void put(const char *n, const void *p, DWORD l)
{
    DWORD k;
    HANDLE h = CreateFile(n, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    WriteFile(h, p, l, &k, 0);
    CloseHandle(h);
}

/* ---- 1: Dateien ------------------------------------------------------------- */
static void dateien(void)
{
    static BYTE b[1000];
    DWORD k, i;
    HANDLE h;
    OVERLAPPED o;
    char d[MAX_PATH];
    BOOL r;
    for (i = 0; i < sizeof(b); i++)
        b[i] = (BYTE)i;
    put("OV.DAT", b, sizeof(b));
    h = CreateFile("OV.DAT", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    memset(&o, 0, sizeof(o));
    o.hEvent = CreateEvent(0, TRUE, FALSE, 0);
    o.Offset = 100;
    memset(b, 0, 10);
    val("ov.lesen", ReadFile(h, b, 10, &k, &o), TRUE);
    val("ov.lesen.erstes", b[0], 100);
    val("ov.lesen.anzahl", o.InternalHigh, 10);
    val("ov.lesen.ereignis", WaitForSingleObject(o.hEvent, 0), WAIT_OBJECT_0);
    o.Offset = 1000;
    r = ReadFile(h, b, 10, &k, &o);
    k = GetLastError();                 /* val schreibt selbst eine Datei */
    val("ov.ende", r, FALSE);
    val("ov.ende.fehler", k, ERROR_HANDLE_EOF);
    o.Offset = 500;
    val("ov.schreiben", WriteFile(h, "\xEE", 1, &k, &o), TRUE);
    SetFilePointer(h, 500, 0, FILE_BEGIN);
    ReadFile(h, b, 1, &k, 0);
    val("ov.schreiben.wert", b[0], 0xEE);
    CloseHandle(h);

    h = CreateFile("RO.DAT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_READONLY, 0);
    val("ro.anlegen", h != INVALID_HANDLE_VALUE, TRUE);
    val("ro.schreiben", WriteFile(h, "abc", 3, &k, 0), TRUE);
    CloseHandle(h);
    val("ro.merkmal", GetFileAttributes("RO.DAT") & 7, FILE_ATTRIBUTE_READONLY);
    SetFileAttributes("RO.DAT", FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN);
    val("kopie", CopyFile("RO.DAT", "RO2.DAT", FALSE), TRUE);
    val("kopie.merkmal", GetFileAttributes("RO2.DAT") & 7, 3);
    SetFileAttributes("RO.DAT", 0);
    SetFileAttributes("RO2.DAT", 0);

    GetCurrentDirectory(sizeof(d), d);
    h = CreateFile("WEG.DAT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, 0);
    SetCurrentDirectory("C:\\DOS");
    CloseHandle(h);
    SetCurrentDirectory(d);
    val("weg.beim.schliessen", GetFileAttributes("WEG.DAT"), -1);
    SetLastError(0);
    r = RemoveDirectory("GIBTSNI");
    k = GetLastError();
    val("rmdir.fehlt", r, FALSE);
    val("rmdir.fehlt.nr", k, ERROR_FILE_NOT_FOUND);
    {
        SHFILEOPSTRUCT f;
        put("LOE.DAT", "x", 1);
        memset(&f, 0, sizeof(f));
        f.wFunc = FO_DELETE;
        f.pFrom = "LOE.DAT\0";
        f.fFlags = FOF_MULTIDESTFILES | FOF_NOCONFIRMATION | FOF_SILENT;
        val("sh.loeschen", SHFileOperation(&f), 0);
        val("sh.loeschen.weg", GetFileAttributes("LOE.DAT"), -1);
    }
}

/* ---- 2: Module, Prozesse, Abbilder, Umgebung ------------------------------------ */
static DWORD lauf(LPSTR cmd, LPCSTR dir)
{
    STARTUPINFO s;
    PROCESS_INFORMATION p;
    DWORD k;
    memset(&s, 0, sizeof(s));
    s.cb = sizeof(s);
    if (!CreateProcess(0, cmd, 0, 0, FALSE, 0, 0, dir, &s, &p))
        return GetLastError();
    k = WaitForSingleObject(p.hProcess, 20000);
    CloseHandle(p.hProcess);
    CloseHandle(p.hThread);
    return k ? 9000 + k : 0;
}
static void module(void)
{
    static char lang[] = "W32LANGERNAME16.DLL";
    static char b[2000], c[80];
    HINSTANCE a, z;
    HANDLE h, m;
    char *p;
    DWORD i;
    a = LoadLibrary(lang);
    z = LoadLibrary(lang);
    val("dll.lang.geladen", a != 0, TRUE);
    val("dll.lang.einmal", a == z, TRUE);
    val("dll.lang.gefunden", GetModuleHandle(lang) == a, TRUE);
    FreeLibrary(a);
    FreeLibrary(a);
    val("dll.lang.frei", (long)GetModuleHandle(lang), 0);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    val("dll.halb", (long)LoadLibrary("W32HALB.DLL"), 0);
    val("dll.halb.rest", (long)GetModuleHandle("W32KDLL.DLL"), 0);

    memset(b, '.', 1000);
    put("MAP.DAT", b, 1000);
    strcpy(c, "W32DUR.EXE K");
    val("abbild.lauf", lauf(c, 0), 0);
    h = CreateFile("MAP.DAT", GENERIC_READ, 0, 0, OPEN_EXISTING, 0, 0);
    ReadFile(h, b, 5, &i, 0);
    CloseHandle(h);
    b[5] = 0;
    str("abbild.am.ende", b, "NEU..");
    h = CreateFile("MAP.DAT", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    m = CreateFileMapping(h, 0, PAGE_READWRITE, 0, 5000, 0);
    val("abbild.groesser", m != 0, TRUE);
    CloseHandle(m);
    val("abbild.groesser.datei", GetFileSize(h, 0), 5000);
    CloseHandle(h);
    DeleteFile("C:\\DA.DAT");
    strcpy(c, "W32DUR.EXE D");
    val("start.verzeichnis", lauf(c, "C:\\"), 0);
    val("start.verz.dort", GetFileAttributes("C:\\DA.DAT") != -1, TRUE);

    b[0] = 0;
    val("umgebung.lang", GetEnvironmentVariable("LANGER", b, sizeof(b)), 244);      /* mehr laesst CMD in einer Zeile nicht zu */
    val("umgebung.danach", GetEnvironmentVariable("ZULETZT", b, sizeof(b)), 2);
    i = 0;
    for (p = b, i = 0; i < 300; i++) {
        sprintf(c, "Schluessel%03lu", i);
        WritePrivateProfileString("Viele", c, "1", "C:\\DU\\VIELE.INI");
    }
    {
        char *v = malloc(20000);
        val("ini.abschnitt", GetPrivateProfileSection("Viele", v, 20000, "C:\\DU\\VIELE.INI"), 300 * 16);
        val("ini.namen", GetPrivateProfileString("Viele", 0, "", v, 20000, "C:\\DU\\VIELE.INI"), 300 * 14 );
        free(v);
    }
}
static void kind_map(void)
{
    HANDLE h = CreateFile("MAP.DAT", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
    HANDLE m = CreateFileMapping(h, 0, PAGE_READWRITE, 0, 0, 0);
    char *p = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    memcpy(p, "NEU", 3);                /* Ende ohne UnmapViewOfFile      */
}

/* ---- 3: Sprache ------------------------------------------------------------------- */
static void zeit(const char *n, DWORD fl, const char *f, const char *s)
{
    SYSTEMTIME t;
    char b[80] = "";
    memset(&t, 0, sizeof(t));
    t.wYear = 1996; t.wMonth = 2; t.wDay = 3;
    t.wHour = 14; t.wMinute = 5; t.wSecond = 9;
    GetTimeFormat(LOCALE_USER_DEFAULT, fl, &t, f, b, sizeof(b));
    str(n, b, s);
}
static void info(const char *n, LCTYPE t, const char *s)
{
    char b[80] = "";
    GetLocaleInfo(LOCALE_USER_DEFAULT, t, b, sizeof(b));
    str(n, b, s);
}
static void sprache(void)
{
    static const char *const k[] = { "iTime", "iTLZero", "sTime", "s2359", "sShortDate" };
    char alt[5][40];
    int i;
    for (i = 0; i < 5; i++)
        GetProfileString("intl", k[i], "", alt[i], 40);
    WriteProfileString("intl", "iTime", "1");
    WriteProfileString("intl", "iTLZero", "1");
    WriteProfileString("intl", "sTime", ":");
    zeit("zeit", 0, 0, "14:05:09");
    zeit("zeit.ohne.s", TIME_NOSECONDS, 0, "14:05");
    zeit("zeit.nur.h", TIME_NOMINUTESORSECONDS, 0, "14");
    zeit("zeit.bild", TIME_NOSECONDS, "HH'Uhr'mm:ss", "14Uhr05");
    WriteProfileString("intl", "iTime", "0");
    WriteProfileString("intl", "iTLZero", "0");
    WriteProfileString("intl", "sTime", ".");
    WriteProfileString("intl", "s2359", "nachm");
    zeit("zeit12", 0, 0, "2.05.09 nachm");
    zeit("zeit12.ohne.s", TIME_NOSECONDS, 0, "2.05 nachm");
    zeit("zeit12.ohne.am", TIME_NOTIMEMARKER, 0, "2.05.09");
    zeit("zeit12.24", TIME_FORCE24HOURFORMAT | TIME_NOTIMEMARKER, 0, "14.05.09");
    info("bild.zeit", LOCALE_STIMEFORMAT, "h.mm.ss tt");
    WriteProfileString("intl", "sShortDate", "yyyy-MM-dd");
    info("datum.folge", LOCALE_IDATE, "2");
    info("datum.jahr4", LOCALE_ICENTURY, "1");
    info("datum.tag0", LOCALE_IDAYLZERO, "1");
    WriteProfileString("intl", "sShortDate", "M/d/yy");
    info("datum.us", LOCALE_IDATE, "0");
    info("datum.us.jahr4", LOCALE_ICENTURY, "0");
    info("datum.us.monat0", LOCALE_IMONLZERO, "0");
    for (i = 0; i < 5; i++)
        WriteProfileString("intl", k[i], alt[i][0] ? alt[i] : 0);
}

/* ---- 4: CRTDLL ----------------------------------------------------------------------- */
typedef struct { char d[32]; } CFILE;
static void laufzeit(void)
{
    HINSTANCE c = LoadLibrary("CRTDLL.DLL");
    CFILE *(__cdecl *open)(const char *, const char *) = (void *)GetProcAddress(c, "fopen");
    int (__cdecl *getc_)(CFILE *) = (void *)GetProcAddress(c, "fgetc");
    char *(__cdecl *gets_)(char *, int, CFILE *) = (void *)GetProcAddress(c, "fgets");
    long (__cdecl *tell)(CFILE *) = (void *)GetProcAddress(c, "ftell");
    int (__cdecl *close)(CFILE *) = (void *)GetProcAddress(c, "fclose");
    int (__cdecl *buf)(CFILE *, char *, int, unsigned) = (void *)GetProcAddress(c, "setvbuf");
    int (__cdecl *spawn)(int, const char *, const char *, ...) = (void *)GetProcAddress(c, "_spawnl");
    void (__cdecl *senv)(const char *, const char *, char *) = (void *)GetProcAddress(c, "_searchenv");
    static char t[20001], z[200];
    CFILE *f;
    DWORD i;
    int h;
    put("T1.TXT", "\nab\ncd\n", 7);
    f = open("T1.TXT", "r");
    getc_(f);
    val("ftell.lf", tell(f), 1);
    gets_(z, 80, f);
    val("ftell.lf.zeile", tell(f), 4);
    close(f);
    put("T2.TXT", "\r\nab\r\ncd\r\n", 10);
    f = open("T2.TXT", "r");
    getc_(f);
    val("ftell.crlf", tell(f), 2);
    gets_(z, 80, f);
    val("ftell.crlf.zeile", tell(f), 6);
    close(f);
    for (i = 0; i < 20000; i++)
        t[i] = i % 10 == 9 ? '\n' : 'x';
    put("T3.TXT", t, 20000);
    f = open("T3.TXT", "r");
    buf(f, 0, 0, 16384);
    gets_(z, 80, f);
    val("ftell.grosser.puffer", tell(f), 10);
    for (i = 0; i < 999; i++)
        gets_(z, 80, f);
    val("ftell.mitte", tell(f), 10000);
    close(f);
    /* CR als letztes Zeichen des Puffers (4096) */
    memset(t, 'y', 20000);
    t[4095] = '\r'; t[4096] = '\n';
    put("T4.TXT", t, 10000);
    f = open("T4.TXT", "r");
    for (i = 0; i < 4000; i++)
        getc_(f);
    val("ftell.cr.am.rand", tell(f), 4000);
    close(f);
    strcpy(z, "unberuehrt");
    senv("WIN.INI", "GIBTSNICHT", z);
    str("searchenv.ohne", z, "");
    i = GetTickCount();
    h = spawn(3, "W32DUR.EXE", "W32DUR.EXE", "S", (char *)0);
    i = GetTickCount() - i;
    val("spawn.nowaito", h != -1, TRUE);
    val("spawn.nowaito.wartet", i > 1900, FALSE);
    WaitForSingleObject((HANDLE)h, 5000);
}

/* ---- 5: Steuerelemente ------------------------------------------------------------------ */
static void elemente(void)
{
    HINSTANCE c = LoadLibrary("COMCTL32.DLL");
    HWND h, k;
    LVCOLUMN q;
    LVITEM it;
    HDITEM hd;
    RECT r;
    TBBUTTON b;
    char t[80];
    int i;
    DWORD z;
    ((void (WINAPI *)(void))GetProcAddress(c, "InitCommonControls"))();
    h = CreateWindow("SysListView32", "", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 300, 100, top, 0, hi, 0);
    memset(&q, 0, sizeof(q));
    q.mask = LVCF_WIDTH | LVCF_TEXT;
    q.cx = 50;
    q.pszText = "S";
    for (i = 0; i < 3; i++)
        SendMessage(h, LVM_INSERTCOLUMN, i, (LPARAM)&q);
    memset(&it, 0, sizeof(it));
    it.mask = LVIF_TEXT;
    it.pszText = "a";
    SendMessage(h, LVM_INSERTITEM, 0, (LPARAM)&it);
    SendMessage(h, WM_SETREDRAW, FALSE, 0);
    k = GetDlgItem(h, 0);
    k = GetWindow(h, GW_CHILD);
    memset(&hd, 0, sizeof(hd));
    hd.mask = HDI_WIDTH;
    hd.cxy = 120;
    SendMessage(k, HDM_SETITEM, 0, (LPARAM)&hd);
    SendMessage(h, WM_SETREDRAW, TRUE, 0);
    r.top = 1;
    r.left = LVIR_BOUNDS;
    SendMessage(h, LVM_GETSUBITEMRECT, 0, (LPARAM)&r);
    val("liste.spalte", r.left, 120);
    DestroyWindow(h);

    h = CreateWindow("ToolbarWindow32", "", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, top, 0, hi, 0);
    SendMessage(h, TB_BUTTONSTRUCTSIZE, sizeof(b), 0);
    memset(&b, 0, sizeof(b));
    b.idCommand = 7;
    b.fsState = TBSTATE_ENABLED;
    strcpy(t, "Oeffnen");
    b.iString = (int)t;
    SendMessage(h, TB_ADDBUTTONS, 1, (LPARAM)&b);
    strcpy(t, "ueberschrieben");
    memset(t, 0, 20);
    SendMessage(h, TB_GETBUTTONTEXT, 7, (LPARAM)t);
    str("leiste.text", t, "Oeffnen");
    DestroyWindow(h);

    k = CreateWindow("EDIT", "FF", WS_CHILD, 0, 0, 50, 20, top, 0, hi, 0);
    h = CreateWindow("msctls_updown32", "", WS_CHILD | UDS_SETBUDDYINT, 0, 0, 0, 0, top, 0, hi, 0);
    SendMessage(h, UDM_SETBUDDY, (WPARAM)k, 0);
    SendMessage(h, UDM_SETBASE, 16, 0);
    SendMessage(h, UDM_SETRANGE, 0, MAKELONG(1000, 0));
    SetWindowText(k, "FF");
    val("drehfeld.hex", LOWORD(SendMessage(h, UDM_GETPOS, 0, 0)), 255);
    DestroyWindow(h);
    DestroyWindow(k);
    h = CreateWindow("msctls_trackbar32", "", WS_CHILD, 0, 0, 100, 30, top, 0, hi, 0);
    SendMessage(h, TBM_SETRANGE, 0, MAKELONG(0, 3));
    SendMessage(h, WM_KEYDOWN, VK_NEXT, 0);
    val("regler.seite", SendMessage(h, TBM_GETPOS, 0, 0), 1);
    DestroyWindow(h);

    h = CreateWindow("SysTreeView32", "", WS_CHILD | WS_VISIBLE | TVS_HASLINES, 0, 0, 200, 200, top, 0, hi, 0);
    z = GetTickCount();
    for (i = 0; i < 400; i++) {
        TVINSERTSTRUCT v;
        memset(&v, 0, sizeof(v));
        v.hInsertAfter = TVI_LAST;
        v.item.mask = TVIF_TEXT;
        sprintf(t, "Eintrag %d", i);
        v.item.pszText = t;
        SendMessage(h, TVM_INSERTITEM, 0, (LPARAM)&v);
    }
    fprintf(lg, "#      baum 400 Eintraege: %lu ms\n", GetTickCount() - z);
    DestroyWindow(h);
}
/* ---- 9: Leiste mit Umbruch und verstecktem Knopf --------------------------------------- */
static void umbruch(void)
{
    HINSTANCE c = LoadLibrary("COMCTL32.DLL");
    TBBUTTON b[8];
    RECT r;
    int i;
    HWND h;
    ((void (WINAPI *)(void))GetProcAddress(c, "InitCommonControls"))();
    fprintf(lg, "#      leiste.umbruch: fehlt die naechste Zeile, haengt sie\n");
    fflush(lg);
    h = CreateWindow("ToolbarWindow32", "", WS_CHILD | WS_VISIBLE | TBSTYLE_WRAPABLE | CCS_NORESIZE, 0, 0, 80, 60,
                     top, 0, hi, 0);
    SendMessage(h, TB_BUTTONSTRUCTSIZE, sizeof(b[0]), 0);
    memset(b, 0, sizeof(b));
    for (i = 0; i < 6; i++) {
        b[i].idCommand = i + 1;
        b[i].fsState = TBSTATE_ENABLED;
    }
    b[1].fsStyle = TBSTYLE_SEP;
    b[2].fsState = TBSTATE_ENABLED | TBSTATE_HIDDEN;
    SendMessage(h, TB_ADDBUTTONS, 6, (LPARAM)b);
    SendMessage(h, TB_GETITEMRECT, 3, (LPARAM)&r);
    val("leiste.umbruch", r.left == 0 && r.top > 5, TRUE);
    DestroyWindow(h);
}

/* ---- 6: Zwischenablage, Metadatei, DrawState, Klang ------------------------------------- */
static POINT org;
static BOOL CALLBACK zeichne(HDC dc, LPARAM l, WPARAM w, int x, int y)
{
    GetViewportOrgEx(dc, &org);
    return TRUE;
}
static int saetze;
static int CALLBACK satz(HDC dc, HANDLETABLE *t, METARECORD *r, int n, LPARAM l)
{
    saetze++;
    return 1;
}
static void anzeige(void)
{
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, 150000), e;
    HWND h;
    BYTE *p = GlobalLock(g);
    DWORD i, n;
    HMETAFILE m;
    HDC dc;
    int (WINAPI *ds)(HDC, HBRUSH, void *, LPARAM, WPARAM, int, int, int, int, UINT);
    for (i = 0; i < 150000; i++)
        p[i] = (BYTE)(i * 7 + (i >> 8));
    GlobalUnlock(g);
    OpenClipboard(top);
    EmptyClipboard();
    val("ablage.gross", SetClipboardData(CF_PRIVATEFIRST + 1, g) != 0, TRUE);
    CloseClipboard();
    OpenClipboard(top);
    e = GetClipboardData(CF_PRIVATEFIRST + 1);
    p = e ? GlobalLock(e) : 0;
    val("ablage.gross.da", p != 0, TRUE);
    for (i = 0; p && i < 150000 && p[i] == (BYTE)(i * 7 + (i >> 8)); i++)
        ;
    val("ablage.gross.gleich", i, 150000);
    EmptyClipboard();
    CloseClipboard();

    h = CreateWindow("EDIT", "Hallo Welt", WS_CHILD | ES_MULTILINE, 0, 0, 50, 20, top, 0, hi, 0);
    SendMessage(h, EM_SETSEL, 0, 0x100000);
    n = SendMessage(h, EM_GETSEL, 0, 0);
    val("feld.alles", HIWORD(n), 10);
    DestroyWindow(h);

    dc = CreateMetaFile(0);
    for (i = 0; i < 4000; i++) {
        MoveToEx(dc, i, 0, 0);
        LineTo(dc, i, 9);
    }
    m = CloseMetaFile(dc);
    n = GetMetaFileBitsEx(m, 0, 0);
    val("meta.gross", n, 18 + 8000 * 10 + 6);
    if (n && (p = malloc(n)) != 0) {
        HMETAFILE q;
        val("meta.gross.lesen", GetMetaFileBitsEx(m, n, p), n);
        q = SetMetaFileBitsEx(n, p);
        val("meta.gross.setzen", q != 0, TRUE);
        EnumMetaFile(0, q, satz, 0);
        val("meta.gross.saetze", saetze, 8000);
        DeleteMetaFile(q);
        free(p);
    }
    DeleteMetaFile(m);

    dc = GetDC(top);
    ds = (void *)GetProcAddress(GetModuleHandle("USER32.DLL"), "DrawStateA");
    if (ds) {
        ds(dc, 0, (void *)zeichne, 0, 0, 30, 40, 16, 16, 0);
        val("drawstate.x", org.x, 30);
        val("drawstate.y", org.y, 40);
        GetViewportOrgEx(dc, &org);
        val("drawstate.danach", org.x, 0);
    }
    ReleaseDC(top, dc);
    val("klang.ressource", PlaySound("KLANG", hi, SND_RESOURCE | SND_SYNC | SND_NODEFAULT), TRUE);
    val("klang.nummer", PlaySound(MAKEINTRESOURCE(5), hi, SND_RESOURCE | SND_SYNC | SND_NODEFAULT), TRUE);
}

/* ---- 7: OLE-Stroeme ------------------------------------------------------------------------- */
static void strom(void)
{
    HINSTANCE c = LoadLibrary("OLE32.DLL");
    HRESULT (WINAPI *neu)(HGLOBAL, BOOL, IStream **) = (void *)GetProcAddress(c, "CreateStreamOnHGlobal");
    HRESULT (WINAPI *hg)(IStream *, HGLOBAL *) = (void *)GetProcAddress(c, "GetHGlobalFromStream");
    IStream *s;
    HGLOBAL g = 0;
    ULARGE_INTEGER z;
    static char b[1000];
    ULONG k;
    val("strom", neu(0, TRUE, &s), S_OK);
    z.QuadPart = 0;
    val("strom.leer", s->lpVtbl->SetSize(s, z), S_OK);
    memset(b, 'x', sizeof(b));
    val("strom.schreiben", s->lpVtbl->Write(s, b, 1000, &k), S_OK);
    val("strom.block", hg(s, &g), S_OK);
    val("strom.block.laenge", GlobalSize(g), 1000);
    val("strom.weiter", s->lpVtbl->Write(s, b, 500, &k), S_OK);
    hg(s, &g);
    val("strom.weiter.laenge", GlobalSize(g), 1500);
    s->lpVtbl->Release(s);
}

/* ---- 8: RICHED32 ------------------------------------------------------------------------------- */
static const char *rp;
static DWORD CALLBACK lies(DWORD ck, BYTE *b, LONG n, LONG *k)
{
    for (*k = 0; *k < n && *rp; ++*k)
        *b++ = *rp++;
    return 0;
}
static void rtf(HWND h, const char *n, const char *t, int s)
{
    EDITSTREAM e;
    PARAFORMAT p;
    memset(&e, 0, sizeof(e));
    e.pfnCallback = (EDITSTREAMCALLBACK)lies;
    rp = t;
    SendMessage(h, EM_STREAMIN, SF_RTF, (LPARAM)&e);
    memset(&p, 0, sizeof(p));
    p.cbSize = sizeof(p);
    SendMessage(h, EM_SETSEL, 0, 0);
    SendMessage(h, EM_GETPARAFORMAT, 0, (LPARAM)&p);
    val(n, p.wAlignment, s);
}
static void textfeld(void)
{
    HWND h;
    int i;
    char *t = malloc(4000);
    LoadLibrary("RICHED32.DLL");
    h = CreateWindow("RICHEDIT", "", WS_CHILD | WS_VISIBLE | ES_MULTILINE | WS_VSCROLL, 0, 0, 200, 100, top, 0, hi, 0);
    rtf(h, "rtf.mitte", "{\\rtf1\\ansi\\qc Hallo}", PFA_CENTER);
    rtf(h, "rtf.rechts.par", "{\\rtf1\\ansi\\qr Hallo\\par}", PFA_RIGHT);
    rtf(h, "rtf.gruppe", "{\\rtf1\\ansi{\\qc Hallo}\\pard Welt}", PFA_LEFT);
    rtf(h, "rtf.links", "{\\rtf1\\ansi Hallo}", PFA_LEFT);
    for (i = 0, *t = 0; i < 100; i++)
        strcat(t, "Zeile\r\n");
    SetWindowText(h, t);
    val("rollen.zeile", SendMessage(h, EM_SCROLL, SB_LINEDOWN, 0), MAKELONG(1, TRUE));
    val("rollen.zeile2", SendMessage(h, EM_SCROLL, SB_LINEDOWN, 0), MAKELONG(1, TRUE));
    val("rollen.hoch", (short)LOWORD(SendMessage(h, EM_SCROLL, SB_LINEUP, 0)), -1);
}

int PASCAL WinMain(HINSTANCE i, HINSTANCE v, LPSTR cmd, int show)
{
    hi = i;
    if (*cmd == 'K') { kind_map(); return 0; }
    if (*cmd == 'D') { put("DA.DAT", "da", 2); return 0; }
    if (*cmd == 'S') { Sleep(2000); return 0; }
    lg = fopen("C:\\DU\\W32DUR.LOG", "a");
    top = CreateWindow("STATIC", "W32DUR", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, 0, 0, hi, 0);
    fprintf(lg, "-- Gruppe %s\n", cmd);
    fflush(lg);
    switch (*cmd) {
    case '1': dateien(); break;
    case '2': module(); break;
    case '3': sprache(); break;
    case '4': laufzeit(); break;
    case '5': elemente(); break;
    case '6': anzeige(); break;
    case '7': strom(); break;
    case '8': textfeld(); break;
    case '9': umbruch(); break;
    }
    fprintf(lg, "-- fertig, falsch: %d\n", falsch);
    fclose(lg);
    return 0;
}

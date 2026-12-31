/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_KR2.EXE (docs/WIN16-TEST.md): Raender von
 * KERNEL, die R_KRNL und R_FIL nicht messen - lokale Halde bis zum
 * Anschlag, Bloecke genau 64 KB und verworfene Bloecke, Dateiattribute,
 * OpenFile mit "." und "..", geschachtelte Dateisuche (INT 21h), Datum je
 * Datei nach einem Verzeichniswechsel, Fehlernummern von INT 21h. Nur
 * Zahlen und Texte. Arbeitet in C:\RKR2 und raeumt es wieder weg.
 */
#include "w16log.h"

WORD WINAPI GetExpWinVer(HMODULE);
static HINSTANCE inst;
static char s[300], nm[60];

static void fill(LPSTR p, char c, unsigned n)
{
    while (n--)
        *p++ = c;
}

/* ---- INT 21h roh ---- */
static WORD rax, rbx, rcx, rdx, rcf, rsi, rdi, res_;
static WORD ids;                        /* DS fuer den Aufruf              */
static void i21(void)
{
    _asm {
        push ds
        push si
        push di
        push bp
        mov ax, rax
        mov bx, rbx
        mov cx, rcx
        mov dx, rdx
        mov si, rsi
        mov di, rdi
        push ds
        mov ds, ids
        int 21h
        pop ds
        mov rax, ax
        mov rbx, bx
        mov rcx, cx
        mov rdx, dx
        mov res_, es
        mov ax, 0
        adc ax, 0
        mov rcf, ax
        pop bp
        pop di
        pop si
        pop ds
    }
}
static WORD dos(WORD ax, WORD bx, WORD cx, LPCSTR p, WORD dx)
{
    rax = ax; rbx = bx; rcx = cx;
    if (p) {
        ids = SELECTOROF(p);
        rdx = OFFSETOF(p);
    } else {
        rdx = dx;
        _asm mov ids, ds
    }
    i21();
    return rcf ? 0x8000u | rax : rax;
}
/* Ergebnis: Fehler als "Fn", sonst "ok" */
static void erg(LPCSTR k)
{
    if (rcf)
        wsprintf(s, "F%u", rax);
    else
        lstrcpy(s, "ok");
    lg_raw(k, s);
}

/* ---- lokale Halde ---- */
static HLOCAL hl[80];
static void t_lokal(void)
{
    int i, n, m;
    HLOCAL h, h2, h3;
    NPSTR p;
    lg_group("Halde");
    lg_yes("Handle.FFFC", LocalAlloc(LMEM_MOVEABLE, 0xFFFC) != 0);
    lg_yes("Handle.FFFF", LocalAlloc(LMEM_MOVEABLE, 0xFFFF) != 0);
    lg_yes("Fest.FFFD", LocalAlloc(LMEM_FIXED, 0xFFFD) != 0);
    /* mehrmals voll und wieder leer: die Halde muss jedes Mal gleich gross
       werden */
    for (m = 0; m < 3; m++) {
        for (n = 0; n < 80 && (hl[n] = LocalAlloc(LMEM_MOVEABLE, 1000)) != 0; n++)
            ;
        wsprintf(nm, "voll.%d.ueber40", m);
        lg_yes(nm, n > 40);
        for (i = 0; i < n; i++)
            LocalFree(hl[i]);
        wsprintf(nm, "voll.%d.danach", m);
        h = LocalAlloc(LMEM_MOVEABLE, 2000);
        lg_yes(nm, h != 0);
        LocalFree(h);
        LocalCompact(0);
    }
    /* ein Block waechst: 40000 muessen neben einem kleinen gehen */
    h = LocalAlloc(LMEM_MOVEABLE, 20000);
    h2 = LocalAlloc(LMEM_MOVEABLE, 10);
    p = LocalLock(h);
    if (p) {
        fill(p, 'a', 20000);
        p[19999] = 'z';
        LocalUnlock(h);
    }
    h3 = LocalReAlloc(h, 40000u, LMEM_MOVEABLE);
    lg_yes("waechst.40000", h3 == h);
    if (h3) {
        p = LocalLock(h3);
        lg_yes("waechst.Inhalt", p[0] == 'a' && p[19999] == 'z');
        LocalUnlock(h3);
        lg_num("waechst.Groesse", (long)(LocalSize(h3) & ~3u));
        h = h3;
    }
    h3 = LocalReAlloc(h, 100, LMEM_MOVEABLE);
    lg_yes("kleiner", h3 == h);
    lg_num("kleiner.Groesse", (long)(LocalSize(h) & ~3u));
    h3 = LocalAlloc(LMEM_MOVEABLE, 40000u);
    lg_yes("kleiner.Platz.frei", h3 != 0);
    if (h3)
        LocalFree(h3);
    LocalFree(h2);
    LocalFree(h);
    /* schrittweise wachsen wie ein Textfeld */
    h = LocalAlloc(LMEM_MOVEABLE, 1000);
    h2 = LocalAlloc(LMEM_MOVEABLE, 10);
    for (n = 2000; n < 50000u && n > 0; n += 1000) {
        h3 = LocalReAlloc(h, n, LMEM_MOVEABLE);
        if (!h3)
            break;
        h = h3;
    }
    lg_yes("Schritte.ueber30000", n < 0 || n > 30000);
    LocalFree(h2);
    LocalFree(h);
    /* ReAlloc auf 0 und Flags */
    h = LocalAlloc(LMEM_MOVEABLE | LMEM_DISCARDABLE, 100);
    lg_hex("disc.Flags", LocalFlags(h));
    h3 = LocalReAlloc(h, 0, LMEM_MOVEABLE);
    lg_yes("Null.Griff", h3 == h);
    lg_hex("Null.Flags", LocalFlags(h));
    lg_yes("Null.Lock", LocalLock(h) != 0);
    lg_num("Null.Groesse", LocalSize(h));
    h3 = LocalReAlloc(h, 50, LMEM_MOVEABLE);
    lg_yes("Null.wieder", h3 == h);
    lg_hex("Null.wieder.Flags", LocalFlags(h));
    LocalFree(h);
    h = LocalAlloc(LMEM_MOVEABLE, 100);
    h3 = LocalReAlloc(h, 0, LMEM_MOVEABLE);
    lg_yes("Null2.Griff", h3 == h);
    lg_hex("Null2.Flags", LocalFlags(h));
    LocalFree(h);
    h = LocalAlloc(LMEM_MOVEABLE, 0);
    lg_yes("leer.Griff", h != 0);
    lg_hex("leer.Flags", LocalFlags(h));
    LocalFree(h);
    h = LocalAlloc(LMEM_MOVEABLE, 50);
    LocalReAlloc(h, 0, LMEM_MODIFY | LMEM_DISCARDABLE);
    lg_hex("Modify.Flags", LocalFlags(h));
    LocalFree(h);
    /* gesperrt: waechst nur mit LMEM_MOVEABLE an andere Stelle */
    h = LocalAlloc(LMEM_MOVEABLE | LMEM_ZEROINIT, 40);
    p = LocalLock(h);
    p[3] = 5;
    lg_num("gesperrt.frei", (long)(LocalFree(h) == h));
    lg_num("gesperrt.Flags", LocalFlags(h));
    h = LocalAlloc(LMEM_MOVEABLE | LMEM_ZEROINIT, 40);
    p = LocalLock(h);
    p[3] = 5;
    LocalUnlock(h);
    h3 = LocalReAlloc(h, 60, LMEM_MOVEABLE | LMEM_ZEROINIT);
    p = LocalLock(h3);
    lg_num("null.dahinter", p ? p[3] + p[41] + p[59] : -1);
    LocalUnlock(h3);
    LocalFree(h3);
    p = (NPSTR)LocalAlloc(LMEM_FIXED, 10);
    lg_yes("fest.Handle", LocalHandle((WORD)p) == (HLOCAL)p);
    lg_yes("fest.waechst", LocalReAlloc((HLOCAL)p, 30, LMEM_MOVEABLE) != 0);
}

/* ---- globale Bloecke ---- */
static void t_global(void)
{
    HGLOBAL h, h2;
    LPSTR p;
    int i, n;
    static HGLOBAL hd[40];
    lg_group("Global");
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 0x10000L);
    lg_yes("64K", h != 0);
    lg_hex("64K.Groesse", GlobalSize(h));
    p = GlobalLock(h);
    p[0xFFFF] = 7;
    lg_num("64K.Ende", p[0xFFFF]);
    GlobalUnlock(h);
    h2 = GlobalReAlloc(h, 0x100L, GMEM_MOVEABLE);
    lg_yes("64K.kleiner", h2 != 0);
    lg_hex("64K.kleiner.Groesse", GlobalSize(h2));
    h = GlobalReAlloc(h2, 0x10000L, GMEM_MOVEABLE | GMEM_ZEROINIT);
    lg_yes("64K.wieder", h != 0);
    lg_hex("64K.wieder.Groesse", GlobalSize(h));
    p = GlobalLock(h);
    lg_num("64K.wieder.Null", p[0xFFFF] + p[0x8000u]);
    GlobalUnlock(h);
    h2 = GlobalReAlloc(h, 0x30000L, GMEM_MOVEABLE | GMEM_ZEROINIT);
    lg_yes("192K", h2 != 0);
    lg_hex("192K.Groesse", GlobalSize(h2));
    h = GlobalReAlloc(h2, 0x18000L, GMEM_MOVEABLE);
    lg_yes("96K", h != 0);
    lg_hex("96K.Groesse", GlobalSize(h));
    lg_num("96K.frei", GlobalFree(h));
    /* verwerfen */
    h = GlobalAlloc(GMEM_MOVEABLE, 1000);
    h2 = GlobalReAlloc(h, 0, GMEM_MOVEABLE);
    lg_yes("Null.Griff", h2 == h);
    lg_hex("Null.Flags", GlobalFlags(h));
    lg_yes("Null.Lock", GlobalLock(h) != 0);
    lg_num("Null.Groesse", GlobalSize(h));
    h2 = GlobalReAlloc(h, 500, GMEM_MOVEABLE);
    lg_yes("Null.wieder", h2 == h);
    lg_hex("Null.wieder.Flags", GlobalFlags(h));
    lg_num("Null.wieder.Groesse", GlobalSize(h));
    GlobalFree(h);
    h = GlobalAlloc(GMEM_MOVEABLE, 100);
    GlobalReAlloc(h, 0, GMEM_MODIFY | GMEM_DISCARDABLE | GMEM_MOVEABLE);
    lg_hex("Modify.Flags", GlobalFlags(h));
    GlobalFree(h);
    /* viele verwerfbare Bloecke: jeder behaelt seine Art */
    for (n = 0; n < 40; n++)
        hd[n] = GlobalAlloc(GMEM_MOVEABLE | GMEM_DISCARDABLE, 64);
    for (i = n = 0; i < 40; i++)
        if (GlobalFlags(hd[i]) & GMEM_DISCARDABLE)
            n++;
    lg_num("viele.verwerfbar", n);
    for (i = n = 0; i < 40; i++)
        if (GlobalDiscard(hd[i]) && (GlobalFlags(hd[i]) & GMEM_DISCARDED))
            n++;
    lg_num("viele.verworfen", n);
    for (i = 0; i < 40; i++)
        GlobalFree(hd[i]);
    h = GlobalAlloc(GMEM_MOVEABLE, 100);
    GlobalLock(h);
    lg_yes("gesperrt.frei", GlobalFree(h) == 0);
    h = GlobalAlloc(GMEM_FIXED, 100);
    lg_yes("fest.Lock", GlobalLock(h) != 0);
    lg_yes("fest.Sel", (h & 1) != 0);
    GlobalFree(h);
    h = GlobalAlloc(GMEM_MOVEABLE, 5000000L);
    lg_yes("5MB", h != 0);
    if (h) {
        lg_num("5MB.Groesse", GlobalSize(h));
        GlobalFree(h);
    }
}

/* ---- Dateien ---- */
static void mk(LPCSTR n, int len)
{
    HFILE f = _lcreat(n, 0);
    fill(s, 'x', 100);
    if (len)
        _lwrite(f, s, len);
    _lclose(f);
}
static void attr(LPCSTR k, LPCSTR n)
{
    dos(0x4300, 0, 0, n, 0);
    if (rcf)
        wsprintf(s, "F%u", rax);
    else
        wsprintf(s, "%02X", rcx);
    lg_raw(k, s);
}
static void setattr(LPCSTR n, WORD a) { dos(0x4301, 0, a, n, 0); }

static void t_datei(void)
{
    static OFSTRUCT of;
    HFILE f;
    lg_group("Datei");
    f = _lcreat("RO.TXT", 1);
    lg_yes("_lcreat.1", f != HFILE_ERROR);
    lg_num("_lcreat.1.schreiben", _lwrite(f, "abc", 3));
    _lclose(f);
    attr("_lcreat.1.Attr", "RO.TXT");
    lg_yes("RO.oeffnen.RW", _lopen("RO.TXT", OF_READWRITE) != HFILE_ERROR);
    lg_yes("RO.neu", _lcreat("RO.TXT", 0) != HFILE_ERROR);
    f = OpenFile("RO.TXT", &of, OF_DELETE);
    lg_yes("RO.loeschen", f != HFILE_ERROR);
    lg_num("RO.loeschen.Fehler", of.nErrCode);
    setattr("RO.TXT", 0);
    f = _lcreat("HID.TXT", 2);
    _lclose(f);
    attr("_lcreat.2.Attr", "HID.TXT");
    f = OpenFile("HID.TXT", &of, OF_DELETE);
    lg_yes("HID.loeschen", f != HFILE_ERROR);
    dos(0x3C00, 0, 5, "SYS.TXT", 0);
    f = rax;
    erg("3Ch.5");
    if (!rcf)
        _lclose(f);
    attr("3Ch.5.Attr", "SYS.TXT");
    setattr("SYS.TXT", 0);
    attr("4301.0.Attr", "SYS.TXT");
    setattr("SYS.TXT", 0x23);
    attr("4301.23.Attr", "SYS.TXT");
    setattr("SYS.TXT", 0);
    dos(0x4100, 0, 0, "SYS.TXT", 0);
    erg("41h");
    dos(0x5B00, 0, 1, "NEU.TXT", 0);
    erg("5Bh");
    if (!rcf)
        _lclose(rax);
    attr("5Bh.Attr", "NEU.TXT");
    dos(0x5B00, 0, 0, "NEU.TXT", 0);
    erg("5Bh.wieder");
    setattr("NEU.TXT", 0);
    dos(0x4100, 0, 0, "NEU.TXT", 0);
}

static void of1(LPCSTR k, LPCSTR n, UINT st)
{
    static OFSTRUCT of;
    HFILE f;
    char b[200];
    fill((LPSTR)&of, 0, sizeof(of));
    f = OpenFile(n, &of, st);
    if (f != HFILE_ERROR && !(st & (OF_PARSE | OF_EXIST | OF_DELETE)))
        _lclose(f);
    wsprintf(b, "%s,%d,%s", f == HFILE_ERROR ? (LPSTR)"-" : (LPSTR)"ok", of.nErrCode, (LPSTR)of.szPathName);
    lg_raw(k, b);
}
static void t_open(void)
{
    static OFSTRUCT of;
    HFILE f;
    WORD d, t;
    lg_group("OpenFile");
    mk("U\\A.TXT", 5);
    of1("einfach", "U\\A.TXT", OF_READ);
    of1("Punkt", ".\\U\\A.TXT", OF_READ);
    of1("PunktPunkt", "U\\..\\U\\A.TXT", OF_READ);
    of1("PunktPunkt.Parse", "U\\..\\X.TXT", OF_PARSE);
    of1("LwRelativ", "C:U\\A.TXT", OF_READ);
    of1("Schraeg", "U/A.TXT", OF_READ);
    of1("Stamm", "\\RKR2\\U\\A.TXT", OF_READ);
    of1("fehlt", "NIX.TXT", OF_READ);
    of1("Pfadfehlt", "NIX\\A.TXT", OF_READ);
    of1("Exist", "U\\A.TXT", OF_EXIST);
    of1("Exist.Verz", "U", OF_EXIST);
    of1("Parse.lang", "ABCDEFGHIJKL.TEXT", OF_PARSE);
    of1("Parse.leer", "", OF_PARSE);
    /* Datum in OFSTRUCT wie INT 21h 5700h */
    f = OpenFile("U\\A.TXT", &of, OF_READ);
    dos(0x5700, f, 0, NULL, 0);
    d = rdx;
    t = rcx;
    _lclose(f);
    lg_num("cBytes", of.cBytes);
    lg_num("cBytes.klein", of.cBytes > 8 && of.cBytes < 100);
    lg_num("fFixedDisk", of.fFixedDisk != 0);
    lg_yes("Datum", *(WORD FAR *)of.reserved == d);
    lg_yes("Zeit", *(WORD FAR *)(of.reserved + 2) == t);
    lg_yes("Verify", OpenFile("U\\A.TXT", &of, OF_VERIFY | OF_READ) != HFILE_ERROR);
    /* OF_REOPEN mit NULL als Name: so oeffnet das Lernprogramm von Excel 5 */
    f = OpenFile(NULL, &of, OF_REOPEN | OF_READ);
    lg_yes("Reopen.NULL", f != HFILE_ERROR);
    if (f != HFILE_ERROR)
        _lclose(f);
    lg_num("Reopen.NULL.err", of.nErrCode);
    lg_num("Reopen.NULL.Exist", OpenFile(NULL, &of, OF_REOPEN | OF_EXIST) != HFILE_ERROR);
    lstrcpy(of.szPathName, "C:\\RKR2\\NIX.TXT");
    lg_num("Reopen.NULL.fehlt", OpenFile(NULL, &of, OF_REOPEN | OF_EXIST));
    lg_num("Reopen.NULL.fehlt.err", of.nErrCode);
}

/* Datum ueber den Griff, dazwischen das Verzeichnis gewechselt */
static void t_datum(void)
{
    HFILE f;
    lg_group("Datum");
    mk("D.TXT", 3);
    f = _lopen("D.TXT", OF_READWRITE);
    dos(0x3B00, 0, 0, "C:\\RKR2\\U", 0);
    erg("chdir");
    dos(0x5701, f, 0x6000, NULL, 0x1A21);       /* 1.1.1993, 12:00        */
    erg("setzen");
    dos(0x5700, f, 0, NULL, 0);
    wsprintf(s, "%04X %04X", rcf ? 0 : rdx, rcf ? 0 : rcx);
    lg_raw("lesen", s);
    _lclose(f);
    f = _lopen("C:\\RKR2\\D.TXT", OF_READ);
    dos(0x5700, f, 0, NULL, 0);
    wsprintf(s, "%04X %04X", rcf ? 0 : rdx, rcf ? 0 : rcx);
    lg_raw("danach", s);
    _lclose(f);
    dos(0x3B00, 0, 0, "C:\\RKR2", 0);
}

/* ---- Dateisuche ---- */
struct dta { BYTE r[21], attr; WORD time, date; DWORD size; char name[13]; };
static struct dta d1[6];
static void setdta(int i) { dos(0x1A00, 0, 0, (LPCSTR)&d1[i], 0); }
static int first(int i, LPCSTR p, WORD a)
{
    setdta(i);
    dos(0x4E00, 0, a, p, 0);
    return !rcf;
}
static int next(int i)
{
    setdta(i);
    dos(0x4F00, 0, 0, NULL, 0);
    return !rcf;
}
static int sn;
static char fl[200];
static void addn(LPCSTR t)
{
    while (*t && sn < 190)
        fl[sn++] = *t++;
    fl[sn] = 0;
}
/* Baum: je Ebene eine eigene DTA */
static void baum(int i, LPCSTR dir)
{
    char p[80];
    int ok;
    wsprintf(p, "%s\\*.*", dir);
    for (ok = first(i, p, 0x10); ok; ok = next(i)) {
        if (d1[i].name[0] == '.')
            continue;
        addn(d1[i].name);
        addn(" ");
        if (d1[i].attr & 0x10 && i < 5) {
            wsprintf(p, "%s\\%s", dir, (LPSTR)d1[i].name);
            baum(i + 1, p);
        }
    }
}
static void t_suche(void)
{
    int i, ok;
    static const char *dn[] = { "T", "T\\B", "T\\B\\C", "T\\B\\C\\D", "T\\B\\C\\D\\E" };
    char p[80];
    lg_group("Suche");
    for (i = 0; i < 5; i++) {
        dos(0x3900, 0, 0, dn[i], 0);
        wsprintf(p, "%s\\X%d", (LPSTR)dn[i], i);
        mk(p, 1);
        wsprintf(p, "%s\\Y%d", (LPSTR)dn[i], i);
        mk(p, 1);
    }
    sn = 0;
    fl[0] = 0;
    baum(0, "T");
    lg_raw("Baum", fl);
    /* aussen weitersuchen, innen viele einzelne Suchen */
    sn = 0;
    fl[0] = 0;
    for (ok = first(0, "T\\*.*", 0x10); ok; ok = next(0)) {
        addn(d1[0].name);
        addn(" ");
        for (i = 0; i < 6; i++)
            first(1, "T\\B\\X1", 0);
    }
    lg_raw("aussen", fl);
    /* Verzeichnis zwischendrin gewechselt */
    sn = 0;
    fl[0] = 0;
    ok = first(0, "T\\B\\*.*", 0);
    dos(0x3B00, 0, 0, "C:\\RKR2\\U", 0);
    for (; ok; ok = next(0)) {
        addn(d1[0].name);
        addn(" ");
    }
    dos(0x3B00, 0, 0, "C:\\RKR2", 0);
    lg_raw("chdir", fl);
    /* DTA umkopiert */
    sn = 0;
    fl[0] = 0;
    ok = first(0, "T\\B\\*.*", 0);
    d1[2] = d1[0];
    first(0, "U\\*.*", 0);
    for (; ok; ok = next(2)) {
        addn(d1[2].name);
        addn(" ");
    }
    lg_raw("kopiert", fl);
    setdta(0);
    for (i = 4; i >= 0; i--) {
        wsprintf(p, "%s\\X%d", (LPSTR)dn[i], i);
        dos(0x4100, 0, 0, p, 0);
        wsprintf(p, "%s\\Y%d", (LPSTR)dn[i], i);
        dos(0x4100, 0, 0, p, 0);
        dos(0x3A00, 0, 0, dn[i], 0);
    }
    erg("aufgeraeumt");
}

/* ---- Fehlernummern ---- */
static void t_fehler(void)
{
    lg_group("Fehler");
    dos(0x3D00, 0, 0, "NIX.TXT", 0); erg("3Dh.fehlt");
    dos(0x3D00, 0, 0, "NIX\\A.TXT", 0); erg("3Dh.Pfad");
    dos(0x3D00, 0, 0, "U", 0); erg("3Dh.Verz");
    dos(0x3D00, 0, 0, "Q:\\A.TXT", 0); erg("3Dh.Lw");
    dos(0x3C00, 0, 0, "NIX\\A.TXT", 0); erg("3Ch.Pfad");
    dos(0x3C00, 0, 0, "U", 0); erg("3Ch.Verz");
    dos(0x3E00, 99, 0, NULL, 0); erg("3Eh.Griff");
    dos(0x3F00, 99, 1, s, 0); erg("3Fh.Griff");
    dos(0x4000, 99, 1, s, 0); erg("40h.Griff");
    dos(0x4200, 99, 0, NULL, 0); erg("42h.Griff");
    dos(0x4400, 99, 0, NULL, 0); erg("4400h.Griff");
    dos(0x5700, 99, 0, NULL, 0); erg("5700h.Griff");
    dos(0x4500, 99, 0, NULL, 0); erg("45h.Griff");
    dos(0x4100, 0, 0, "NIX.TXT", 0); erg("41h.fehlt");
    dos(0x4100, 0, 0, "NIX\\A.TXT", 0); erg("41h.Pfad");
    dos(0x4100, 0, 0, "U", 0); erg("41h.Verz");
    dos(0x3900, 0, 0, "U", 0); erg("39h.da");
    dos(0x3900, 0, 0, "NIX\\A", 0); erg("39h.Pfad");
    dos(0x3A00, 0, 0, "NIX", 0); erg("3Ah.fehlt");
    dos(0x3A00, 0, 0, "U", 0); erg("3Ah.voll");
    dos(0x3B00, 0, 0, "NIX", 0); erg("3Bh.fehlt");
    dos(0x4301, 0, 0x01, "NIX.TXT", 0); erg("4301h.fehlt");
    {
        LPSTR n = "NIX2.TXT";
        rdi = OFFSETOF(n);
        _asm push ds
        _asm pop es
        dos(0x5600, 0, 0, "NIX.TXT", 0); erg("56h.fehlt");
        rdi = 0;
    }
    dos(0x4700, 0, 0, NULL, 30);                /* Laufwerk 30             */
    erg("47h.Lw");
    dos(0x3600, 0, 0, NULL, 30);
    lg_hex("36h.Lw", rax);
    dos(0x6200, 0, 0, NULL, 0);
    lg_yes("62h.PSP", rbx != 0 && *(WORD FAR *)MAKELP(rbx, 0) == 0x20CD);
    lg_yes("62h.gleich", rbx == GetCurrentPDB());
    dos(0x5100, 0, 0, NULL, 0);
    lg_yes("51h.gleich", rbx == GetCurrentPDB());
    dos(0x6700, 40, 0, NULL, 0); erg("67h");
    dos(0x5400, 0, 0, NULL, 0);
    lg_num("54h", rax & 0xFF);
    dos(0x3300, 0, 0, NULL, 0);
    lg_num("33h", rdx & 0xFF);
    dos(0x3700, 0, 0, NULL, 0);
    lg_hex("37h", (DWORD)(((rax & 0xFF) << 8) | (rdx & 0xFF)));
    dos(0x5900, 0, 0, NULL, 0);
    lg_yes("59h", !rcf);
    dos(0x3D00, 0, 0, "NIX.TXT", 0);
    dos(0x5900, 0, 0, NULL, 0);
    lg_num("59h.fehlt", rax);
    lg_hex("59h.Klasse", rbx);
    dos(0x3000, 0, 0, NULL, 0);
    lg_hex("30h", rax);
    fill(fl, 0, 60);
    dos(0x3800, 0, 0, fl, 0); erg("38h");
    lg_num("38h.BX", rbx);
    lg_bytes("38h.Daten", (BYTE FAR *)fl, 18);
}

static void t_sonst(void)
{
    char b[80];
    int i, t;
    HFILE f;
    HMODULE m;
    lg_group("Sonst");
    lg_hex("ExpWinVer", GetExpWinVer(inst));
    m = GetModuleHandle("USER");
    lg_hex("ExpWinVer.USER", GetExpWinVer(m));
    lg_num("SetHandleCount", SetHandleCount(40));
    for (i = 0; i < 30; i++) {
        wsprintf(b, "H%d.TMP", i);
        f = _lcreat(b, 0);
        if (f == HFILE_ERROR)
            break;
        hl[i] = f;
    }
    t = i;                              /* das Protokoll braucht eins   */
    while (i--) {
        _lclose(hl[i]);
        wsprintf(b, "H%d.TMP", i);
        dos(0x4100, 0, 0, b, 0);
    }
    lg_num("viele.Dateien", t);
    f = _lcreat("L.TMP", 0);
    lg_num("seek.hinter", _llseek(f, 1000, 0));
    lg_num("seek.hinter.schr", _lwrite(f, "a", 1));
    lg_num("seek.hinter.Laenge", _llseek(f, 0, 2));
    lg_num("seek.negativ", _llseek(f, -5000, 1));
    lg_num("seek.negativ.danach", _llseek(f, 0, 1));
    lg_num("schreiben.0", _lwrite(f, "a", 0));
    _llseek(f, 10, 0);
    dos(0x4000, f, 0, s, 0); erg("40h.0");
    lg_num("40h.0.Laenge", _llseek(f, 0, 2));
    _lclose(f);
    lg_num("zu.doppelt", _lclose(f));
    dos(0x4100, 0, 0, "L.TMP", 0);
}

/* Ablage: der Besitzer geht und liefert nur einen von zwei versprochenen */
LRESULT CALLBACK __export clip_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_RENDERALLFORMATS) {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 20);
        LPSTR p = GlobalLock(g);
        p[0] = 'A';
        GlobalUnlock(g);
        OpenClipboard(h);
        SetClipboardData(CF_TEXT, g);
        CloseClipboard();
        return 0;
    }
    return DefWindowProc(h, m, wp, lp);
}
static void t_ablage(void)
{
    WNDCLASS wc;
    HWND w;
    HGLOBAL g;
    UINT f;
    char b[80];
    lg_group("Ablage");
    fill((LPSTR)&wc, 0, sizeof(wc));
    wc.lpfnWndProc = clip_proc;
    wc.hInstance = inst;
    wc.lpszClassName = "RKR2C";
    RegisterClass(&wc);
    w = CreateWindow("RKR2C", "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, inst, NULL);
    OpenClipboard(w);
    EmptyClipboard();
    SetClipboardData(CF_TEXT, NULL);
    SetClipboardData(CF_DIB, NULL);
    CloseClipboard();
    DestroyWindow(w);
    lg_yes("Text", IsClipboardFormatAvailable(CF_TEXT));
    lg_yes("Dib", IsClipboardFormatAvailable(CF_DIB));
    b[0] = 0;
    OpenClipboard(NULL);
    for (f = 0; (f = EnumClipboardFormats(f)) != 0; )
        wsprintf(b + lstrlen(b), "%u ", f);
    lg_str("Formate", b);
    g = GetClipboardData(CF_DIB);
    lg_yes("Dib.Daten", g != 0);
    CloseClipboard();
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev; (void)show;
    inst = hi;
    SetErrorMode(0x8001);
    lg_open(hi, "R_KR2");
    dos(0x0E00, 0, 0, NULL, 2);
    dos(0x3900, 0, 0, "C:\\RKR2", 0);
    dos(0x3900, 0, 0, "C:\\RKR2\\U", 0);
    dos(0x3B00, 0, 0, "C:\\RKR2", 0);
    t_global();
    t_datei();
    t_open();
    t_datum();
    t_suche();
    t_fehler();
    t_sonst();
    t_lokal();
    t_ablage();
    dos(0x4100, 0, 0, "RO.TXT", 0);
    dos(0x4100, 0, 0, "D.TXT", 0);
    dos(0x4100, 0, 0, "U\\A.TXT", 0);
    dos(0x3B00, 0, 0, "C:\\", 0);
    dos(0x3A00, 0, 0, "C:\\RKR2\\U", 0);
    dos(0x3A00, 0, 0, "C:\\RKR2", 0);
    lg_note("Ende");
    lg_close();
    if (cmd[0] == '/' && (cmd[1] == 'X' || cmd[1] == 'x'))
        ExitWindows(0, 0);
    return 0;
}

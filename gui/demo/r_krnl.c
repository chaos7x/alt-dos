/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Vergleichstest R_KRNL.EXE (docs/WIN16-TEST.md, Teil B):
 * KERNEL - Atome, Zeichenketten, globaler und lokaler Speicher, Profile,
 * Dateien, Module/Tasks, Catch/Throw. Schreibt R_KRNL.LOG neben die EXE.
 * Randfaelle teils nach den Wine-Tests (dlls/kernel32/tests/profile.c,
 * atom.c, LGPL) ausgewaehlt, Code eigen.
 */
#include "w16log.h"
#include <toolhelp.h>

static char ini[144];
static char b[256];
static void t_tmpforce(void);
static void t_wild(void);
static void t_findax(void);
static void t_attr(void);

static void t_atom(void)
{
    ATOM a, a2, g;
    lg_group("KERNEL.Atom");
    a = AddAtom("R_Hallo");
    lg_yes("AddAtom.C000+", a >= 0xC000);
    a2 = AddAtom("R_HALLO");
    lg_yes("AddAtom.gross=klein", a2 == a);
    lg_yes("FindAtom.gleich", FindAtom("r_hallo") == a);
    lg_num("GetAtomName.len", GetAtomName(a, b, sizeof(b)));
    lg_str("GetAtomName.text", b);
    lg_num("GetAtomName.n4", GetAtomName(a, b, 4));
    lg_str("GetAtomName.n4text", b);
    lg_num("AddAtom.#123", AddAtom("#123"));
    lg_num("GetAtomName.int", GetAtomName(123, b, sizeof(b)));
    lg_str("GetAtomName.inttext", b);
    lg_num("DeleteAtom.1", DeleteAtom(a));
    lg_yes("FindAtom.nach1", FindAtom("R_Hallo") == a);
    lg_num("DeleteAtom.2", DeleteAtom(a));
    lg_num("FindAtom.weg", FindAtom("R_Hallo"));
    lg_num("DeleteAtom.int", DeleteAtom(123));
    lg_num("AddAtom.leer", AddAtom(""));
    g = GlobalAddAtom("R_Global");
    lg_yes("GlobalAddAtom.C000+", g >= 0xC000);
    lg_yes("GlobalFindAtom", GlobalFindAtom("R_GLOBAL") == g);
    lg_num("GlobalGetAtomName.len", GlobalGetAtomName(g, b, sizeof(b)));
    lg_str("GlobalGetAtomName.text", b);
    lg_num("GlobalDeleteAtom", GlobalDeleteAtom(g));
    lg_num("GlobalFindAtom.weg", GlobalFindAtom("R_Global"));
}

static void t_str(void)
{
    static char s[32];
    lg_group("KERNEL.Str");
    lg_num("lstrlen", lstrlen("abc"));
    lg_num("lstrlen.leer", lstrlen(""));
    lg_yes("lstrcpy.rueck", lstrcpy(s, "x1") == (LPSTR)s);
    lg_yes("lstrcat.rueck", lstrcat(s, "y2") == (LPSTR)s);
    lg_str("lstrcat.text", s);
}

static void t_global(void)
{
    HGLOBAL h, h2;
    void FAR *p;
    lg_group("KERNEL.Global");
    h = GlobalAlloc(GMEM_MOVEABLE, 1000);
    lg_yes("GlobalAlloc", h != 0);
    lg_num("GlobalSize.1000", GlobalSize(h));
    lg_hex("GlobalFlags.neu", GlobalFlags(h));
    p = GlobalLock(h);
    lg_yes("GlobalLock", p != 0);
    lg_num("GlobalLock.offset", OFFSETOF(p));
    GlobalLock(h);
    lg_hex("GlobalFlags.2x", GlobalFlags(h));
    lg_yes("GlobalHandle", LOWORD(GlobalHandle(SELECTOROF(p))) == (WORD)h);
    lg_num("GlobalUnlock.1", GlobalUnlock(h));
    lg_num("GlobalUnlock.2", GlobalUnlock(h));
    lg_num("GlobalUnlock.3", GlobalUnlock(h));
    h2 = GlobalReAlloc(h, 5000, GMEM_MOVEABLE);
    lg_yes("GlobalReAlloc", h2 != 0);
    lg_num("GlobalSize.5000", GlobalSize(h2));
    lg_num("GlobalFree", GlobalFree(h2));
    h = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, 16);
    p = GlobalLock(h);
    lg_num("Fixed.byte0", ((BYTE FAR *)p)[0]);
    lg_num("GlobalSize.16", GlobalSize(h));
    GlobalUnlock(h);
    GlobalFree(h);
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DISCARDABLE, 100);
    lg_hex("GlobalFlags.disc", GlobalFlags(h));
    h2 = GlobalDiscard(h);
    lg_yes("GlobalDiscard.gleich", h2 == h);
    lg_hex("GlobalFlags.verworfen", GlobalFlags(h));
    lg_num("GlobalSize.verworfen", GlobalSize(h));
    lg_yes("GlobalLock.verworfen", GlobalLock(h) != 0);
    GlobalFree(h);
    lg_num("GlobalAlloc.0", GlobalAlloc(GMEM_MOVEABLE, 0) != 0);
    lg_num("GlobalSize.0handle", GlobalSize(0));
}

static void t_local(void)
{
    HLOCAL h, h2;
    char NEAR *p;
    lg_group("KERNEL.Local");
    h = LocalAlloc(LMEM_FIXED, 100);
    lg_yes("LocalAlloc.fixed", h != 0);
    lg_yes("LocalSize.100+", LocalSize(h) >= 100);
    lg_num("LocalSize.100", LocalSize(h));
    lg_num("LocalFree", LocalFree(h) != 0);
    h = LocalAlloc(LMEM_MOVEABLE | LMEM_ZEROINIT, 50);
    lg_hex("LocalFlags.neu", LocalFlags(h));
    p = LocalLock(h);
    lg_num("LocalLock.byte0", p ? p[0] : -1);
    lg_hex("LocalFlags.lock", LocalFlags(h));
    lg_num("LocalUnlock", LocalUnlock(h));
    h2 = LocalReAlloc(h, 300, LMEM_MOVEABLE);
    lg_yes("LocalReAlloc", h2 != 0);
    lg_num("LocalSize.300", LocalSize(h2));
    LocalFree(h2);
}

static void t_prof(void)
{
    int n;
    lg_group("KERNEL.Profile");
    lg_dir(ini, "R_TEST.INI");
    OpenFile(ini, (OFSTRUCT FAR *)b, OF_DELETE);
    lg_yes("Write.neu", WritePrivateProfileString("Abschnitt", "Name", "Wert", ini));
    n = GetPrivateProfileString("Abschnitt", "Name", "vor", b, sizeof(b), ini);
    lg_num("Get.len", n);
    lg_str("Get.text", b);
    n = GetPrivateProfileString("ABSCHNITT", "NAME", "vor", b, sizeof(b), ini);
    lg_str("Get.gross", b);
    n = GetPrivateProfileString("Abschnitt", "Fehlt", "vorgabe", b, sizeof(b), ini);
    lg_num("Get.fehlt.len", n);
    lg_str("Get.fehlt.text", b);
    n = GetPrivateProfileString("Abschnitt", "Name", "vor", b, 3, ini);
    lg_num("Get.klein.len", n);
    lg_str("Get.klein.text", b);
    WritePrivateProfileString("Abschnitt", "Zweiter", "  mit Leer  ", ini);
    WritePrivateProfileString("Abschnitt", "Quote", "\"in Quotes\"", ini);
    WritePrivateProfileString("Abschnitt", "Zahl", "12abc", ini);
    WritePrivateProfileString("Abschnitt", "Neg", "-5", ini);
    WritePrivateProfileString("Abschnitt", "Hex", "0x10", ini);
    GetPrivateProfileString("Abschnitt", "Zweiter", "", b, sizeof(b), ini);
    lg_str("Get.leerzeichen", b);
    GetPrivateProfileString("Abschnitt", "Quote", "", b, sizeof(b), ini);
    lg_str("Get.quotes", b);
    lg_num("Int.12abc", GetPrivateProfileInt("Abschnitt", "Zahl", 7, ini));
    lg_num("Int.neg", GetPrivateProfileInt("Abschnitt", "Neg", 7, ini));
    lg_num("Int.hex", GetPrivateProfileInt("Abschnitt", "Hex", 7, ini));
    lg_num("Int.fehlt", GetPrivateProfileInt("Abschnitt", "Nix", 7, ini));
    lg_num("Int.text", GetPrivateProfileInt("Abschnitt", "Name", 7, ini));
    n = GetPrivateProfileString("Abschnitt", NULL, "", b, sizeof(b), ini);
    lg_num("Keys.len", n);
    lg_bytes("Keys.bytes", (BYTE FAR *)b, n + 1);
    n = GetPrivateProfileString("Abschnitt", NULL, "", b, 8, ini);
    lg_num("Keys.klein.len", n);
    lg_bytes("Keys.klein.bytes", (BYTE FAR *)b, 8);
    WritePrivateProfileString("Abschnitt", "Name", NULL, ini);
    GetPrivateProfileString("Abschnitt", "Name", "geloescht", b, sizeof(b), ini);
    lg_str("Delete.key", b);
    WritePrivateProfileString("Zwei", "A", "1", ini);
    WritePrivateProfileString("Zwei", NULL, NULL, ini);
    GetPrivateProfileString("Zwei", "A", "weg", b, sizeof(b), ini);
    lg_str("Delete.section", b);
    lg_num("Get.kein.ini", GetPrivateProfileString("A", "B", "x", b, sizeof(b), "Z:\\NIX\\NIX.INI"));
    WritePrivateProfileString(NULL, NULL, NULL, ini);   /* Puffer leeren */
    OpenFile(ini, (OFSTRUCT FAR *)b, OF_DELETE);
    {                                   /* von Hand geschriebene Zeilen   */
        static const char raw[] = "[Roh]\r\nA = eins\r\nB=  zwei\r\nC =drei  \r\n"
                                  " D = vier\r\nE\t=\tfuenf\r\nF =\r\nG=  sieben  \r\n"
                                  "H=\tacht\r\n";
        HFILE f = _lcreat(ini, 0);
        if (f != HFILE_ERROR) {
            _lwrite(f, raw, sizeof(raw) - 1);
            _lclose(f);
        }
        GetPrivateProfileString("Roh", "A", "?", b, sizeof(b), ini);
        lg_str("Roh.A", b);
        GetPrivateProfileString("Roh", "B", "?", b, sizeof(b), ini);
        lg_str("Roh.B", b);
        GetPrivateProfileString("Roh", "C", "?", b, sizeof(b), ini);
        lg_str("Roh.C", b);
        GetPrivateProfileString("Roh", "D", "?", b, sizeof(b), ini);
        lg_str("Roh.D", b);
        GetPrivateProfileString("Roh", "E", "?", b, sizeof(b), ini);
        lg_str("Roh.E", b);
        n = GetPrivateProfileString("Roh", "F", "?", b, sizeof(b), ini);
        lg_str("Roh.F", b);
        lg_num("Roh.F.len", n);
        n = GetPrivateProfileString("Roh", NULL, "", b, sizeof(b), ini);
        lg_bytes("Roh.Keys", (BYTE FAR *)b, n + 1);
        GetPrivateProfileString("Roh", "G", "?", b, sizeof(b), ini);
        lg_str("Roh.G", b);
        GetPrivateProfileString("Roh", "H", "?", b, sizeof(b), ini);
        lg_str("Roh.H", b);
        WritePrivateProfileString("Roh", "I", "  neun", ini);
        GetPrivateProfileString("Roh", "I", "?", b, sizeof(b), ini);
        lg_str("Roh.I.geschrieben", b);
        GetPrivateProfileString("Roh", "B", "?", b, sizeof(b), ini);
        lg_str("Roh.B.danach", b);
        WritePrivateProfileString(NULL, NULL, NULL, ini);
        {                               /* Zeile "I" in der Datei         */
            HFILE g = _lopen(ini, OF_READ);
            int k, m = 0;
            static char fb[200];
            if (g != HFILE_ERROR) {
                m = _lread(g, fb, sizeof(fb) - 1);
                _lclose(g);
            }
            fb[m > 0 ? m : 0] = 0;
            for (k = 0; k < m && !(fb[k] == 'I' && (k == 0 || fb[k - 1] == '\n')); k++)
                ;
            for (n = 0; k + n < m && fb[k + n] != '\r' && n < 20; n++)
                ;
            fb[k + n] = 0;
            lg_str("Roh.I.datei", fb + k);
        }
        GetPrivateProfileString("Roh", "I", "?", b, sizeof(b), ini);
        lg_str("Roh.I.neu", b);
        WritePrivateProfileString(NULL, NULL, NULL, ini);
        OpenFile(ini, (OFSTRUCT FAR *)b, OF_DELETE);
    }
}

static void t_file(void)
{
    static OFSTRUCT of;
    static char fn[144];
    HFILE f;
    int n;
    lg_group("KERNEL.File");
    lg_dir(fn, "R_TEST.DAT");
    f = _lcreat(fn, 0);
    lg_yes("_lcreat", f != HFILE_ERROR);
    lg_num("_lwrite", _lwrite(f, "0123456789", 10));
    lg_num("_llseek.cur", _llseek(f, 0, 1));
    lg_num("_llseek.set3", _llseek(f, 3, 0));
    lg_num("_llseek.end", _llseek(f, 0, 2));
    lg_num("_llseek.end-2", _llseek(f, -2, 2));
    _lclose(f);
    f = _lopen(fn, OF_READ);
    lg_yes("_lopen", f != HFILE_ERROR);
    n = _lread(f, b, 4);
    b[n > 0 ? n : 0] = 0;
    lg_num("_lread.4", n);
    lg_str("_lread.text", b);
    _llseek(f, 0, 2);
    lg_num("_lread.eof", _lread(f, b, 4));
    lg_num("_lwrite.ro", _lwrite(f, "x", 1));
    _lclose(f);
    {                                           /* ueber die 64-KB-Grenze */
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 0x20000L);
        BYTE FAR *q = (BYTE FAR *)GlobalLock(g);
        BYTE FAR *q2 = (BYTE FAR *)MAKELP(HIWORD((DWORD)q) + 8, 0);
        HFILE f2 = _lopen(fn, OF_READWRITE);
        lg_num("64K.lesen", _lread(f2, (LPSTR)MAKELP(HIWORD((DWORD)q), 0xFFFA), 10));
        lg_hex("64K.vor", *(DWORD FAR *)MAKELP(HIWORD((DWORD)q), 0xFFFA));
        lg_hex("64K.nach", *(DWORD FAR *)q2);
        q2[0] = 'Z';
        _llseek(f2, 0, 0);
        lg_num("64K.schreiben", _lwrite(f2, (LPSTR)MAKELP(HIWORD((DWORD)q), 0xFFFA), 10));
        _llseek(f2, 4, 0);
        n = _lread(f2, b, 6);
        b[n > 0 ? n : 0] = 0;
        lg_str("64K.datei", b);
        _lclose(f2);
        GlobalUnlock(g);
        GlobalFree(g);
    }
    lg_num("_lopen.fehlt", _lopen("Z:\\NIX\\NIX.DAT", OF_READ));
    f = OpenFile(fn, &of, OF_EXIST);
    lg_yes("OpenFile.exist", f != HFILE_ERROR);
    lg_num("OpenFile.exist.err", of.nErrCode);
    f = OpenFile("R_NIXDA.DAT", &of, OF_EXIST);
    lg_num("OpenFile.fehlt", f);
    lg_num("OpenFile.fehlt.err", of.nErrCode);
    f = OpenFile(fn, &of, OF_PARSE);
    n = lstrlen(of.szPathName);
    lg_yes("OpenFile.parse.endet", n >= 10 && !lstrcmpi(of.szPathName + n - 10, "R_TEST.DAT"));
    lg_yes("OpenFile.parse.gross", of.szPathName[1] == ':' && of.szPathName[0] >= 'A' && of.szPathName[0] <= 'Z');
    f = OpenFile(fn, &of, OF_DELETE);
    lg_num("OpenFile.delete", f != HFILE_ERROR);
    f = OpenFile(fn, &of, OF_EXIST);
    lg_num("OpenFile.nachdelete", f);
    n = GetTempFileName(0, "RTS", 0, b);
    lg_yes("GetTempFileName.ok", n != 0);
    n = lstrlen(b);
    lg_yes("GetTempFileName.tmp", n > 4 && !lstrcmpi(b + n - 4, ".TMP"));
    OpenFile(b, &of, OF_DELETE);
    n = GetTempFileName(0, "RTS", 0x1234, b);
    lg_num("GetTempFileName.fest", n);
    n = lstrlen(b);
    lg_str("GetTempFileName.fest.name", n > 12 ? b + n - 12 : b);
    t_tmpforce();
    t_wild();
    t_findax();
    t_attr();
}

/* INT 21h mit DS:DX = p (39h MKDIR, 3Ah RMDIR, 3Bh CHDIR); Rueckgabe AX,
   -1 bei Fehler. dos_drv: DL = Wert (0Eh Laufwerk waehlen, 19h holen) */
static int dos(BYTE fn, LPCSTR p)
{
    WORD s = SELECTOROF(p), o = OFFSETOF(p), r = 0;
    BYTE f = fn;
    _asm {
        push ds
        mov ah, f
        mov dx, o
        mov ds, s
        int 21h
        pop ds
        jnc ok
        mov ax, 0FFFFh
    ok: mov r, ax
    }
    return (int)r;
}
static int dos_drv(BYTE fn, BYTE d)
{
    WORD r = 0;
    BYTE f = fn, v = d;
    _asm {
        mov ah, f
        mov dl, v
        int 21h
        mov ah, 0
        mov r, ax
    }
    return (int)r;
}

/* Dateiname ohne Laufwerk und Pfad */
static LPSTR base_of(LPSTR s)
{
    LPSTR r = s;
    for (; *s; s++)
        if (*s == '\\' || *s == ':')
            r = s + 1;
    return r;
}

/* Name "X:~COMxxxx.TMP": die vier Ziffern (Zeit) durch xxxx ersetzen */
static void tmp_mask(LPSTR s)
{
    LPSTR t = s;
    for (; *t; t++)
        if (t[0] == '~' && t[1] == 'C' && t[2] == 'O' && t[3] == 'M' && lstrlen(t) >= 8) {
            t[4] = t[5] = t[6] = t[7] = 'x';
            return;
        }
}

/* GetTempFileName mit TF_FORCEDRIVE (80h | Laufwerk), nachdem das
   aktuelle Verzeichnis von C: per INT 21h 3Bh ein Unterverzeichnis ist
   (so ruft das Setup von Office 4.2c): Text, Rueckgabe, wo die Datei
   liegt; dazu Laufwerk 0 und C: als aktuelles Laufwerk */
static void t_tmpforce(void)
{
    static char nm[144], p2[144];
    OFSTRUCT of;
    WORD n;
    int cur, i;
    lg_note("GetTempFileName mit TF_FORCEDRIVE, C: steht in C:\\RTMPDIR");
    dos(0x39, "C:\\RTMPDIR");
    lg_num("TmpForce.chdir", dos(0x3B, "C:\\RTMPDIR") != -1);
    for (i = 0; i < 2; i++) {
        const char *k = i ? "TmpForce.LwC" : "TmpForce";
        cur = dos_drv(0x19, 0);
        if (i)
            dos_drv(0x0E, 2);                   /* C: aktuelles Laufwerk */
        n = GetTempFileName(0x80 | 'C', "COM", 0, nm);
        if (i)
            dos_drv(0x0E, (BYTE)cur);
        wsprintf(p2, "%s.rueck.ok", (LPSTR)k);
        lg_yes(p2, n != 0);
        lstrcpy(b, nm);
        tmp_mask(b);
        wsprintf(p2, "%s.name", (LPSTR)k);
        lg_str(p2, b);
        /* passt die Rueckgabe zu den vier Ziffern im Namen? */
        wsprintf(b, "%04X", n);
        wsprintf(p2, "%s.rueck.imNamen", (LPSTR)k);
        {
            LPSTR z = lstrlen(nm) >= 8 ? nm + lstrlen(nm) - 8 : nm;
            lg_yes(p2, z[0] == b[0] && z[1] == b[1] && z[2] == b[2] && z[3] == b[3]);
        }
        /* wo liegt die Datei? */
        wsprintf(p2, "C:\\RTMPDIR\\%s", base_of(nm));
        wsprintf(b, "%s.imUnterverz", (LPSTR)k);
        lg_yes(b, OpenFile(p2, &of, OF_EXIST) != HFILE_ERROR);
        if (OpenFile(p2, &of, OF_EXIST) != HFILE_ERROR)
            OpenFile(p2, &of, OF_DELETE);
        wsprintf(p2, "C:\\%s", base_of(nm));
        wsprintf(b, "%s.imStamm", (LPSTR)k);
        lg_yes(b, OpenFile(p2, &of, OF_EXIST) != HFILE_ERROR);
        if (OpenFile(p2, &of, OF_EXIST) != HFILE_ERROR)
            OpenFile(p2, &of, OF_DELETE);
    }
    /* fester Wert: legt nichts an */
    n = GetTempFileName(0x80 | 'C', "COM", 0x4321, nm);
    lg_num("TmpForce.fest.rueck", n);
    lg_str("TmpForce.fest.name", nm);
    /* Laufwerk 0: TEMP (Pfad haengt an der Einrichtung) */
    n = GetTempFileName(0, "COM", 0x4321, nm);
    lg_num("TmpForce.lw0.rueck", n);
    lg_yes("TmpForce.lw0.mitPfad", nm[1] == ':' && nm[2] == '\\');
    lg_str("TmpForce.lw0.ende", lstrlen(nm) > 12 ? nm + lstrlen(nm) - 12 : nm);
    dos(0x3B, "C:\\");
    dos(0x3A, "C:\\RTMPDIR");
}

/* INT 21h 4Eh/4Fh (Suche) mit CX = 0, DTA vorher per 1Ah; Rueckgabe 0
   oder -1 */
static BYTE dta[64];
static int dos_find(BYTE fn, LPCSTR p)
{
    WORD s = SELECTOROF(p), o = OFFSETOF(p), r = 0;
    WORD ds2 = SELECTOROF((LPSTR)dta), do2 = OFFSETOF((LPSTR)dta);
    BYTE f = fn;
    _asm {
        push ds
        mov ah, 1Ah
        mov dx, do2
        mov ds, ds2
        int 21h
        mov ah, f
        mov cx, 0
        mov dx, o
        mov ds, s
        int 21h
        pop ds
        mov ax, 0
        jnc ok
        mov ax, 0FFFFh
    ok: mov r, ax
    }
    return (int)r;
}

/* INT 21h 4Eh/4Fh roh: AX und Uebertrag (Bitte der Programmtest-Sitzung,
   PageMaker-Setup prueft AX = 0 nach Erfolg) - Wert CF * 10000h + AX */
static DWORD dos_findax(BYTE fn, LPCSTR p)
{
    WORD s = SELECTOROF(p), o = OFFSETOF(p), r = 0, cf = 0;
    WORD ds2 = SELECTOROF((LPSTR)dta), do2 = OFFSETOF((LPSTR)dta);
    BYTE f = fn;
    _asm {
        push ds
        mov ah, 1Ah
        mov dx, do2
        mov ds, ds2
        int 21h
        mov ah, f
        mov cx, 0
        mov dx, o
        mov ds, s
        int 21h
        pop ds
        mov r, ax
        jnc ok
        mov cf, 1
    ok:
    }
    return ((DWORD)cf << 16) | r;
}
static void t_findax(void)
{
    int n = 0;
    DWORD v;
    lg_hex("Find.AX.Treffer", dos_findax(0x4E, "A:\\R_KRNL.EXE"));
    lg_hex("Find.AX.Schraegstrich", dos_findax(0x4E, "A:/R_KRNL.EXE"));
    lg_hex("Find.AX.Next.Ende", dos_findax(0x4F, "A:\\R_KRNL.EXE"));
    lg_hex("Find.AX.keinTreffer", dos_findax(0x4E, "A:\\*.XYZ"));
    lg_hex("Find.AX.Pfadfehlt", dos_findax(0x4E, "A:\\NIXDA\\*.*"));
    v = dos_findax(0x4E, "A:\\R_*.EXE");
    lg_hex("Find.AX.Muster", v);
    while (!(v >> 16) && n < 50) {
        v = dos_findax(0x4F, "A:\\R_*.EXE");
        n++;
    }
    lg_hex("Find.AX.Muster.Ende", v);
}

/* INT 21h 4300h (Attribute lesen) roh: CF * 10000h + CX bzw. AX
   (Bitte der Sitzung mit den selbstladenden Programmen: Stammverzeichnis) */
static DWORD dos_attr(LPCSTR p)
{
    WORD s = SELECTOROF(p), o = OFFSETOF(p), r = 0, cf = 0;
    _asm {
        push ds
        mov ax, 4300h
        mov dx, o
        mov ds, s
        int 21h
        pop ds
        mov r, cx
        jnc ok
        mov r, ax
        mov cf, 1
    ok:
    }
    return ((DWORD)cf << 16) | r;
}
static void t_attr(void)
{
    lg_hex("Attr.C.Stamm", dos_attr("C:\\"));
    lg_hex("Attr.A.Stamm", dos_attr("A:\\"));
    lg_hex("Attr.C.ohneStrich", dos_attr("C:"));
    lg_hex("Attr.C.Punkt", dos_attr("C:\\."));
    lg_hex("Attr.C.DOS", dos_attr("C:\\DOS"));
    lg_hex("Attr.C.DOS.Strich", dos_attr("C:\\DOS\\"));
    lg_hex("Attr.A.Datei", dos_attr("A:\\R_KRNL.EXE"));
    lg_hex("Attr.A.Schraeg", dos_attr("A:/R_KRNL.EXE"));
    lg_hex("Attr.A.fehlt", dos_attr("A:\\NIXDA.XYZ"));
    lg_hex("Attr.A.Pfadfehlt", dos_attr("A:\\NIXDA\\X.Y"));
}

/* Platzhalter der Dateisuche (WinVN sucht mit "*." Dateien ohne Endung):
   je Muster die gefundenen Namen in Verzeichnisreihenfolge */
static void t_wild(void)
{
    static const char *const fn[] = { "OHNE", "MIT.TXT", "ZWEI.AB", "A", 0 };
    static const char *const pat[] = { "*.", "*.*", "*", "*.TXT", "?HNE.", "M*.", "A.", 0 };
    static char p[80], r[120];
    int i, n;
    HFILE f;
    dos(0x39, "C:\\RWILD");
    for (i = 0; fn[i]; i++) {
        wsprintf(p, "C:\\RWILD\\%s", (LPSTR)fn[i]);
        f = _lcreat(p, 0);
        if (f != HFILE_ERROR)
            _lclose(f);
    }
    for (i = 0; pat[i]; i++) {
        wsprintf(p, "C:\\RWILD\\%s", (LPSTR)pat[i]);
        r[0] = 0;
        for (n = 0; n < 8 && dos_find(n ? 0x4F : 0x4E, p) == 0; n++) {
            if (lstrlen(r) + 14 < (int)sizeof(r)) {
                if (r[0]) lstrcat(r, ",");
                lstrcat(r, (LPSTR)(dta + 30));
            }
        }
        wsprintf(p, "Suche.%s", (LPSTR)pat[i]);
        lg_str(p, r);
    }
    for (i = 0; fn[i]; i++) {
        wsprintf(p, "C:\\RWILD\\%s", (LPSTR)fn[i]);
        dos(0x41, p);
    }
    dos(0x3A, "C:\\RWILD");
}

static void t_mod(HINSTANCE hi)
{
    HMODULE k;
    HINSTANCE l;
    lg_group("KERNEL.Module");
    k = GetModuleHandle("KERNEL");
    lg_yes("GetModuleHandle.KERNEL", k != 0);
    lg_yes("GetModuleHandle.kernel", GetModuleHandle("kernel") == k);
    lg_num("GetModuleHandle.fehlt", GetModuleHandle("R_NIXDA"));
    /* OLE 2 ist noch nicht geladen (Setup von Visual Basic 4.0) */
    lg_num("GetModuleHandle.OLE2", GetModuleHandle("OLE2"));
    lg_num("GetModuleHandle.COMPOBJ", GetModuleHandle("COMPOBJ"));
    lg_yes("GetProcAddress.name", GetProcAddress(k, "GETVERSION") != 0);
    lg_yes("GetProcAddress.klein", GetProcAddress(k, "GetVersion") != 0);
    lg_yes("GetProcAddress.ord", GetProcAddress(k, MAKEINTRESOURCE(3)) ==
           GetProcAddress(k, "GETVERSION"));
    lg_yes("GetProcAddress.fehlt", GetProcAddress(k, "R_NIXDA") != 0);
    /* Konstanten des KERNEL (Eintraege im Segment FEh) */
    lg_hex("GetProcAddress.AHSHIFT", (DWORD)GetProcAddress(k, MAKEINTRESOURCE(113)));
    lg_hex("GetProcAddress.AHINCR", (DWORD)GetProcAddress(k, MAKEINTRESOURCE(114)));
    lg_hex("GetProcAddress.AHINCR.name", (DWORD)GetProcAddress(k, "__AHINCR"));
    lg_hex("GetProcAddress.0000H.seg", HIWORD((DWORD)GetProcAddress(k, MAKEINTRESOURCE(183))));
    lg_num("GetModuleUsage.self", GetModuleUsage(hi));
    /* SEM_NOOPENFILEERRORBOX: sonst zeigt Windows 3.1 einen Dateifehler-
       Dialog und der Lauf wartet auf eine Taste */
    lg_num("SetErrorMode.start", SetErrorMode(0x8000));
    l = LoadLibrary("R_NIXDA.DLL");
    lg_num("LoadLibrary.fehlt", (WORD)l);
    lg_yes("IsTask.cur", IsTask(GetCurrentTask()));
    lg_num("IsTask.0", IsTask(0));
    lg_num("SetErrorMode.alt", SetErrorMode(1));
    lg_num("SetErrorMode.neu", SetErrorMode(0));
    lg_env("GetNumTasks", GetNumTasks());
    lg_num("GetModuleFileName.len>0", GetModuleFileName(hi, b, sizeof(b)) > 0);
    lg_num("GetModuleFileName.n5", GetModuleFileName(hi, b, 5));
}

/* Gleitkomma-Befehle in Emulator-Form (INT 34h-3Dh, Microsoft C /FPi):
   mit WIN87EM und Koprozessor schreibt Windows sie in echte Befehle um
   (CorelDRAW 5). Gemessen werden die Bytes nach dem Ausfuehren. */
static DWORD fp_math;
static void fp_call(WORD f)
{
    _asm {
        mov bx, f
        call dword ptr fp_math
    }
}
static void fp_bytes(const char *name, const BYTE *code, int n)
{
    HGLOBAL g = GlobalAlloc(GMEM_FIXED, 16);
    BYTE FAR *p = (BYTE FAR *)GlobalLock(g);
    WORD cs;
    DWORD fn;
    char b[40];
    int i;
    for (i = 0; i < n; i++)
        p[i] = code[i];
    cs = AllocDStoCSAlias(SELECTOROF(p));
    fn = (DWORD)cs << 16;
    _asm {
        fninit
        call dword ptr fn
    }
    FreeSelector(cs);
    b[0] = 0;
    for (i = 0; i < n; i++)
        wsprintf(b + lstrlen(b), i ? " %02X" : "%02X", p[i]);
    lg_str(name, b);
    GlobalUnlock(g);
    GlobalFree(g);
}
static void t_fpemu(void)
{
    static const BYTE c3d[] = { 0xCD, 0x3D, 0xCB };
    static const BYTE c34[] = { 0xCD, 0x34, 0xC0, 0x9B, 0xCB };
    static const BYTE c3c[] = { 0xCD, 0x3C, 0x19, 0xC0, 0xCB };
    HINSTANCE h;
    lg_group("KERNEL.FpEmu");
    h = LoadLibrary("WIN87EM.DLL");
    lg_yes("WIN87EM", h >= (HINSTANCE)32);
    if (h < (HINSTANCE)32)
        return;
    fp_math = (DWORD)GetProcAddress(h, (LPCSTR)1L);
    if (!fp_math)
        return;
    fp_call(0);
    fp_bytes("INT3D", c3d, 3);
    fp_bytes("INT34", c34, 5);
    fp_bytes("INT3C", c3c, 5);
    fp_call(2);
    FreeLibrary(h);
}

static void t_misc(void)
{
    static CATCHBUF cb;
    static int phase;
    int r;
    lg_group("KERNEL.Misc");
    phase = 0;
    r = Catch(cb);
    if (phase == 0) {
        lg_num("Catch.erst", r);
        phase = 1;
        Throw(cb, 7);
    }
    lg_num("Catch.throw", r);
    lg_group("GDI.Misc");
    lg_num("MulDiv.10_3_2", MulDiv(10, 3, 2));
    lg_num("MulDiv.7_1_2", MulDiv(7, 1, 2));
    lg_num("MulDiv.-7_1_2", MulDiv(-7, 1, 2));
    lg_num("MulDiv.5_1_2", MulDiv(5, 1, 2));
    lg_num("MulDiv.-5_1_2", MulDiv(-5, 1, 2));
    lg_num("MulDiv.32767_2_1", MulDiv(32767, 2, 1));
    lg_num("MulDiv.1_1_0", MulDiv(1, 1, 0));
    lg_num("MulDiv.-1_1_0", MulDiv(-1, 1, 0));
}

/* fest geladener Selektor 0040h (BIOS-Datenbereich) und CMOS-Ports: bei
   AT-DOS bildet WIN16.DLL die Befehle nach (gui/w16gp.c) */
static WORD m40 = 0x40;
static struct { WORD off, sel; } p40 = { 0x13, 0x40 };
static WORD kb_ok(WORD kb) { return kb >= 512 && kb <= 640; }

static void t_bios(void)
{
    WORD a = 0, c = 0, d = 0, i0 = 0, i1 = 0;
    lg_group("KERNEL.Bios40");
    _asm {
        push es
        mov ax, 40h
        mov es, ax
        mov ax, es:[13h]
        mov a, ax
        pop es
    }
    lg_yes("MovEsAx", kb_ok(a));
    _asm {
        push es
        mov es, m40
        mov ax, es:[13h]
        mov a, ax
        pop es
    }
    lg_yes("MovEsMem", kb_ok(a));
    _asm {
        push es
        mov c, sp
        push 40h
        pop es
        mov d, sp
        mov ax, es:[13h]
        mov a, ax
        pop es
    }
    lg_yes("PopEs", kb_ok(a));
    lg_num("PopEs.SP", (int)(c - d));
    _asm {
        push ds
        push 40h
        pop ds
        mov ax, ds:[13h]
        pop ds
        mov a, ax
    }
    lg_yes("PopDs", kb_ok(a));
    _asm {
        push es
        push bx
        les bx, p40
        mov ax, es:[bx]
        mov a, ax
        mov d, bx
        pop bx
        pop es
    }
    lg_yes("Les", kb_ok(a));
    lg_num("Les.Reg", d);
    _asm {
        push es
        push bx
        push si
        lea si, p40
        mov bx, 2
        les di, [bx+si-2]
        mov ax, es:[di]
        mov a, ax
        pop si
        pop bx
        pop es
    }
    lg_yes("LesBxSi", kb_ok(a));
    _asm {
        push ds
        push bx
        lds bx, p40
        mov ax, [bx]
        pop bx
        pop ds
        mov a, ax
    }
    lg_yes("Lds", kb_ok(a));
    _asm {
        push es
        push 40h
        push 13h
        push bp
        push bx
        mov bp, sp
        les bx, [bp+4]
        mov ax, es:[bx]
        pop bx
        pop bp
        add sp, 4
        pop es
        mov a, ax
    }
    lg_yes("LesStapel", kb_ok(a));
    lg_group("KERNEL.Cmos");
    _asm {
        cli
        mov al, 17h
        out 70h, al
        in al, 71h
        mov ah, al
        mov al, 18h
        out 70h, al
        in al, 71h
        xchg al, ah
        mov a, ax
        mov dx, 70h
        mov al, 4
        out dx, al
        inc dx
        mov ax, 5500h
        in al, dx
        mov i0, ax
        mov al, 7
        out 70h, al
        in al, 71h
        mov ah, 0
        mov i1, ax
        sti
        mov ah, 2Ch
        int 21h
        mov c, cx
        mov ah, 2Ah
        int 21h
        mov d, dx
    }
    lg_yes("Erweitert", a >= 1024);
    lg_hex("AH.bleibt", i0 >> 8);
    lg_yes("Stunde", (i0 >> 4 & 15) * 10 + (i0 & 15) == c >> 8);
    lg_yes("Tag", (i1 >> 4) * 10 + (i1 & 15) == (d & 255));
}

/* TOOLHELP-Meldungen beim Start eines Programms (R_CLS2.EXE, zwei
   Segmente): Nummer, Art und Reihenfolge - danach setzt der Debugger in
   Borland C++ 4.52 seine Haltepunkte. L<Nummer><c|d> Segment geladen,
   S Start (in der neuen Task?), X<Code> Ende */
static char nf_s[80];
static HTASK nf_me;
static WORD nf_n, nf_cs, nf_x;
BOOL CALLBACK __export NfyProc(WORD id, DWORD d)
{
    static char t[8];
    if (id == NFY_LOADSEG) {
        NFYLOADSEG FAR *l = (NFYLOADSEG FAR *)d;
        if (lstrcmpi(l->lpstrModuleName, "R_CLS2"))
            return FALSE;
        wsprintf(t, "L%u%c ", l->wSegNum, (l->wType & 1) ? 'd' : 'c');
        if (!(l->wType & 1))
            nf_cs = l->wSelector;
    } else if (id == NFY_STARTTASK)
        wsprintf(t, "S%d%d ", GetCurrentTask() != nf_me, (HIWORD(d) | 1) == (nf_cs | 1));
    else if (id == NFY_EXITTASK) {
        wsprintf(t, "X%d ", (int)(BYTE)d);
        nf_x = 1;
    } else
        return FALSE;
    if (nf_n < sizeof(nf_s) - 8)
        nf_n += lstrlen(lstrcpy(nf_s + nf_n, t));
    return FALSE;
}
static void t_tool(HINSTANCE hi)
{
    static char p[128];
    static MSG m;
    FARPROC f = MakeProcInstance((FARPROC)NfyProc, hi);
    HMODULE h = GetModuleHandle("R_KRNL");
    DWORD t0;
    WORD w = 0;
    lg_group("TOOLHELP");
    lg_num("MemoryRead.Modul", MemoryRead((WORD)h, 0, &w, 2));
    lg_hex("MemoryRead.Kennung", w);
    nf_me = GetCurrentTask();
    lg_yes("NotifyRegister", NotifyRegister(nf_me, (LPFNNOTIFYCALLBACK)f, NF_NORMAL));
    lg_yes("NotifyRegister.doppelt", NotifyRegister(nf_me, (LPFNNOTIFYCALLBACK)f, NF_NORMAL));
    lg_dir(p, "R_CLS2.EXE");
    lg_yes("WinExec", (WORD)WinExec(p, SW_SHOWNOACTIVATE) >= 32);
    t0 = GetTickCount();
    while (!nf_x && GetTickCount() - t0 < 5000)
        if (PeekMessage(&m, 0, 0, 0, PM_REMOVE))
            DispatchMessage(&m);
    lg_yes("NotifyUnRegister", NotifyUnRegister(nf_me));
    lg_str("Folge", nf_s);
    FreeProcInstance(f);
}

/* HTASK ist unter Windows der Selektor der Task-Tabelle (TDB); COMPOBJ.DLL
   liest darin. Erst laden und lesen, dann aus dem Speicher (LES) */
static void t_tdb(HINSTANCE hi)
{
    static struct { WORD off, sel; } pt;
    WORD t = (WORD)GetCurrentTask(), a = 0, d = 0, i;
    BYTE FAR *p;
    char n[9];
    lg_group("KERNEL.Tdb");
    _asm {
        push es
        mov ax, t
        mov es, ax
        mov ax, es:[0FAh]
        mov a, ax
        pop es
    }
    lg_hex("Kennung", a);
    pt.sel = t;
    _asm {
        push es
        push bx
        les bx, dword ptr pt
        mov ax, es:[bx + 60h]
        mov d, ax
        pop bx
        pop es
    }
    lg_yes("PDB", d == GetCurrentPDB());
    p = (BYTE FAR *)MAKELP(t, 0);
    a = *(WORD FAR *)(p + 0x1C);
    lg_yes("Instanz", (a | 1) == ((WORD)hi | 1));
    a = *(WORD FAR *)(p + 0x1E);
    lg_yes("Modul", a == (WORD)GetModuleHandle("R_KRNL"));
    lg_hex("Version", *(WORD FAR *)(p + 0x1A));
    for (i = 0; i < 8; i++)
        n[i] = p[0xF2 + i];
    n[8] = 0;
    lg_str("Name", n);
    lg_hex("PSP", *(WORD FAR *)(p + 0x100));
}

/* Was ein Debugger fragt (Delphi 1.0): Art und Nummer eines Segments, Zahl
   der Segmente in der Moduldatenbank, Stapelablauf. Die Kette liegt in
   sk_st, die Ruecksprungstellen dahinter in sk_co: nah 0013h, fern 0025h,
   0035h ohne CALL davor */
static WORD NEAR *sk_st;                 /* auf dem Stapel: anderes lehnt TOOLHELP ab */
static BYTE sk_co[64];
static void sk_fr(int i, int next, int odd, WORD ip, WORD cs)
{
    sk_st[i] = next < 0 ? 0 : (WORD)(void NEAR *)&sk_st[next] | odd;
    sk_st[i + 1] = ip;
    sk_st[i + 2] = cs;
}
static void sk_lauf(LPCSTR k, WORD cs, WORD ip, int bp)
{
    static STACKTRACEENTRY e;
    static char t[200], x[40];
    int n = 0, r;
    WORD co = (WORD)(void NEAR *)sk_co, st = (WORD)(void NEAR *)sk_st;
    e.dwSize = sizeof(e);
    t[0] = 0;
    r = StackTraceCSIPFirst(&e, SELECTOROF((LPSTR)sk_co), cs, ip,
                            bp < 0 ? 0 : (WORD)(void NEAR *)&sk_st[bp]);
    while (r && n++ < 6) {
        wsprintf(x, "%c%d:%x/%d f%d m%d s%d ", e.wCS == cs ? '=' : '?',
                 e.wBP ? (int)(e.wBP - st) / 2 : -1,
                 e.wIP >= co && e.wIP < co + 64 ? e.wIP - co : 0xFFF,
                 e.wBP & 1, e.wFlags, e.hModule == GetModuleHandle("R_KRNL"),
                 e.wSegment);
        lstrcat(t, x);
        r = StackTraceNext(&e);
    }
    lg_str(k, t);
}
static void t_dbg(void)
{
    static GLOBALENTRY g;
    HMODULE h = GetModuleHandle("R_KRNL");
    WORD cs = HIWORD((DWORD)(FARPROC)t_dbg), ds = SELECTOROF((LPSTR)sk_co), w = 0;
    WORD al = AllocDStoCSAlias(ds), co = (WORD)(void NEAR *)sk_co, s, st[64];
    sk_st = (WORD NEAR *)st;
    lg_group("TOOLHELP");
    s = GlobalHandleToSel(h);
    lg_num("HandleToSel.Modul", MemoryRead(s, 0, &w, 2));
    lg_hex("HandleToSel.Kennung", w);
    MemoryRead(s, 0x1C, &w, 2);
    lg_num("HandleToSel.Segmente", w);
    g.dwSize = sizeof(g);
    lg_yes("GlobalEntryHandle.CS", GlobalEntryHandle(&g, (HGLOBAL)GlobalHandle(cs)));
    lg_num("GlobalEntryHandle.CS.Art", g.wType);
    lg_num("GlobalEntryHandle.CS.Nummer", g.wData);
    lg_yes("GlobalEntryHandle.CS.Besitzer", g.hOwner == h);
    lg_yes("GlobalEntryHandle.CS.Selektor", GlobalEntryHandle(&g, (HGLOBAL)cs) && g.wData == 1);
    lg_yes("GlobalEntryHandle.DS", GlobalEntryHandle(&g, (HGLOBAL)GlobalHandle(ds)));
    lg_num("GlobalEntryHandle.DS.Art", g.wType);
    lg_num("GlobalEntryHandle.DS.Nummer", g.wData);
    lg_yes("GlobalEntryHandle.Modul", GlobalEntryHandle(&g, (HGLOBAL)h));
    lg_num("GlobalEntryHandle.Modul.Art", g.wType);
    lg_num("GlobalEntryHandle.Modul.Nummer", g.wData);
    lg_yes("GlobalEntryModule.2", GlobalEntryModule(&g, h, 2));
    lg_num("GlobalEntryModule.2.Nummer", g.wData);
    sk_co[0x10] = 0xE8;                         /* CALL nah              */
    sk_co[0x20] = 0x9A;                         /* CALL fern             */
    sk_lauf("Stapel.ohneBP", al, co + 1, -1);
    sk_fr(0, -1, 0, 0, 0);
    sk_lauf("Stapel.Ende", al, co + 1, 0);
    sk_fr(0, 8, 1, co + 0x25, al);
    sk_fr(8, -1, 0, 0, 0);
    sk_lauf("Stapel.fern.ungerade", al, co + 1, 0);
    sk_fr(0, 8, 0, co + 0x25, al);
    sk_lauf("Stapel.fern.gerade", al, co + 1, 0);
    sk_fr(0, 8, 0, co + 0x13, 0x1234);
    sk_lauf("Stapel.nah", al, co + 1, 0);
    sk_fr(0, 8, 0, co + 0x35, al);
    sk_lauf("Stapel.ohneCALL", al, co + 1, 0);
    sk_fr(0, 8, 0, co + 0x13, al);
    sk_fr(8, 16, 1, co + 0x25, al);
    sk_fr(16, 24, 0, co + 0x25, al);
    sk_fr(24, -1, 0, 0, 0);
    sk_lauf("Stapel.gemischt", al, co + 1, 0);
    sk_fr(0, 0, 0, co + 0x13, al);              /* Schleife              */
    sk_lauf("Stapel.Schleife", al, co + 1, 0);
    sk_fr(0, -1, 0, 0, 0);
    sk_lauf("Stapel.Code", cs, 0x10, 0);
    FreeSelector(al);
}

/* Zeigerpruefungen in einem Block ueber 64 KB */
static void t_gross(void)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 70000UL);
    char FAR *p = h ? GlobalLock(h) : 0;
    lg_group("KERNEL.Gross");
    lg_yes("Alloc", p != 0);
    if (!p)
        return;
    lg_yes("IsBadHugeReadPtr", IsBadHugeReadPtr(p, 70000UL));
    lg_yes("IsBadHugeWritePtr", IsBadHugeWritePtr(p, 70000UL));
    lg_yes("IsBadHugeReadPtr.Rest", IsBadHugeReadPtr(p + 0x8000U, 70000UL - 0x8000U));
    lg_yes("IsBadHugeReadPtr.zuviel", IsBadHugeReadPtr(p, 200000UL));
    lg_yes("IsBadReadPtr", IsBadReadPtr(p + 0x5000, 100));
    lg_yes("IsBadWritePtr", IsBadWritePtr(p + 0xF000U, 100));
    lg_yes("IsBadStringPtr", IsBadStringPtr(p + 0x5000, 100));
    GlobalUnlock(h);
    GlobalFree(h);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    lg_open(hi, "R_KRNL");
    t_atom();
    t_str();
    t_global();
    t_local();
    t_prof();
    t_file();
    t_mod(hi);
    t_misc();
    t_fpemu();
    t_bios();
    t_tdb(hi);
    t_tool(hi);
    t_dbg();
    t_gross();
    lg_close();
    return 0;
}

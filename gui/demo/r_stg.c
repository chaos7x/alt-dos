/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_STG.EXE (docs/WIN16-TEST.md): Verbunddateien
 * und Speicherstroeme aus OLE 2 (STORAGE.DLL, OLE2.DLL, COMPOBJ.DLL).
 * Laedt die DLLs mit LoadLibrary/GetProcAddress, damit dieselbe EXE
 * unter Windows 3.1 mit OLE 2 von Microsoft laeuft (Sollwerte, sobald
 * eine solche Umgebung da ist) und ohne OLE 2 sauber endet.
 *
 * Teil 1 schreibt T1.STG (Stroeme klein/gross, Unterspeicher, Klasse,
 * "\1CompObj"), liest sie wieder, aendert sie (Loeschen, Umbenennen),
 * dazu Speicherstroeme und eine Verbunddatei auf ILockBytes. Teil 2
 * liest IN1.CFB .. IN4.CFB (fremde Verbunddateien) neben der EXE ganz
 * (Name, Art, Groesse, Pruefsumme je Element) und kopiert sie mit
 * IStorage::CopyTo nach OUTn.CFB. Die Dateien prueft man danach auf dem
 * Rechner, z. B. mit Python olefile (Inhalte gegen das Original).
 */
#include "w16log.h"

/* Methoden ueber Zeiger ohne Prototyp (cdecl, Argumente wie angegeben) */
#pragma disable_message(309)

static void zap(void FAR *p, WORD n)
{
    BYTE FAR *q = (BYTE FAR *)p;
    while (n--)
        *q++ = 0;
}

typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
#define REL(o)  do { if (o) M(o, 2)((void FAR *)(o)); (o) = 0; } while (0)
typedef void FAR *PU;

typedef DWORD (FAR PASCAL *T_INIT)(PU);
typedef void  (FAR PASCAL *T_UNINIT)(void);
typedef DWORD (FAR PASCAL *T_MALLOC)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_CREATE)(LPCSTR, DWORD, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_OPEN)(LPCSTR, PU, DWORD, PU, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_ISF)(LPCSTR);
typedef DWORD (FAR PASCAL *T_ISLB)(PU);
typedef DWORD (FAR PASCAL *T_CLB)(PU, DWORD, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_OLB)(PU, PU, DWORD, PU, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_HG)(HGLOBAL, BOOL, PU FAR *);
typedef DWORD (FAR PASCAL *T_GHG)(PU, HGLOBAL FAR *);
typedef DWORD (FAR PASCAL *T_CLS)(PU, void FAR *);
typedef DWORD (FAR PASCAL *T_WFUT)(PU, UINT, LPCSTR);
typedef DWORD (FAR PASCAL *T_RFUT)(PU, UINT FAR *, LPSTR FAR *);

static T_INIT pCoInit;
static T_UNINIT pCoUninit;
static T_MALLOC pCoGetMalloc;
static T_CREATE pCreate;
static T_OPEN pOpen;
static T_ISF pIsFile;
static T_ISLB pIsLB;
static T_CLB pCreateLB;
static T_OLB pOpenLB;
static T_HG pStmHG, pLbHG;
static T_GHG pGetHGStm;
static T_CLS pReadCls, pWriteCls;
static T_WFUT pWriteFut;
static T_RFUT pReadFut;
static PU mal;

static char s[300];
static char path[144];
static BYTE buf[2048];
static BYTE st[72];                             /* STATSTG               */

static const BYTE clsid[16] = { 0x78, 0x56, 0x34, 0x12, 0x34, 0x12, 0x78, 0x56,
                                0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44 };

static WORD sum(const BYTE FAR *p, WORD n, WORD s0)
{
    while (n--)
        s0 = s0 * 31 + *p++;
    return s0;
}
static void fill(WORD seed, WORD n)
{
    WORD i;
    for (i = 0; i < n; i++)
        buf[i] = (BYTE)(seed + i * 7 + (i >> 8));
}
static void mfree(void FAR *p)
{
    if (p && mal)
        M(mal, 5)(mal, p);
}

/* Strom: n Byte in Stuecken schreiben */
static DWORD wr(PU stm, WORD seed, DWORD n)
{
    DWORD done = 0, got, r = 0;
    WORD k;
    while (done < n) {
        k = n - done > sizeof(buf) ? sizeof(buf) : (WORD)(n - done);
        fill((WORD)(seed + done), k);
        got = 0;
        r = M(stm, 4)(stm, (void FAR *)buf, (DWORD)k, (DWORD FAR *)&got);
        if (r || got != k)
            break;
        done += k;
    }
    return r;
}
/* Strom ganz lesen: Pruefsumme, Laenge in *len */
static WORD rd(PU stm, DWORD FAR *len)
{
    DWORD got, tot = 0;
    WORD sm = 0;
    do {
        got = 0;
        if (M(stm, 3)(stm, (void FAR *)buf, (DWORD)sizeof(buf), (DWORD FAR *)&got))
            break;
        sm = sum(buf, (WORD)got, sm);
        tot += got;
    } while (got == sizeof(buf));
    *len = tot;
    return sm;
}
static void lg_stat(LPCSTR k, PU o, int noname, int ix)
{
    DWORD r;
    zap(st, sizeof(st));
    r = M(o, ix)(o, (void FAR *)st, (DWORD)noname);
    wsprintf(s, "%s.stat", k);
    lg_hex(s, r);
    if (r)
        return;
    wsprintf(lg_buf, "typ %ld groesse %ld modus %08lX", *(DWORD *)(st + 4), *(DWORD *)(st + 8),
             *(DWORD *)(st + 40));
    wsprintf(s, "%s.st", k);
    lg_raw(s, lg_buf);
    wsprintf(s, "%s.name", k);
    lg_str(s, *(LPSTR FAR *)st ? *(LPSTR FAR *)st : (LPSTR)"(keiner)");
    mfree(*(void FAR * FAR *)st);
}
static void lg_sstat(LPCSTR k, PU o)            /* IStorage::Stat (17)   */
{
    DWORD r;
    zap(st, sizeof(st));
    r = M(o, 17)(o, (void FAR *)st, 1L);
    wsprintf(s, "%s.stat", k);
    lg_hex(s, r);
    if (!r) {
        wsprintf(s, "%s.st", k);
        wsprintf(lg_buf, "typ %ld modus %08lX zustand %08lX", *(DWORD *)(st + 4),
                 *(DWORD *)(st + 40), *(DWORD *)(st + 64));
        lg_raw(s, lg_buf);
        wsprintf(s, "%s.clsid", k);
        lg_bytes(s, st + 48, 16);
    }
}

/* Speicher rekursiv auflisten: Name, Art, Groesse, Pruefsumme */
static void walk(PU stg, LPCSTR pre, int dep)
{
    PU en = 0, x;
    DWORD r, got, len;
    char nm[40], raw[40], k[80];
    BYTE e[72];
    int i, n = 0;
    r = M(stg, 11)(stg, 0L, (void FAR *)0, 0L, (PU FAR *)&en);
    if (r) {
        wsprintf(k, "%s.enum", pre);
        lg_hex(k, r);
        return;
    }
    for (;;) {
        got = 0;
        zap(e, sizeof(e));
        if (M(en, 3)(en, 1L, (void FAR *)e, (DWORD FAR *)&got) || got != 1)
            break;
        nm[0] = raw[0] = 0;
        if (*(LPSTR FAR *)e) {
            LPSTR p = *(LPSTR FAR *)e;
            for (i = 0; p[i] && i < 39; i++) {
                raw[i] = p[i];
                nm[i] = (BYTE)p[i] < 32 ? '#' : (BYTE)p[i] >= 128 ? '_' : p[i];
            }
            nm[i] = raw[i] = 0;
            mfree(p);
        }
        wsprintf(k, "%s/%s", pre, (LPSTR)nm);
        x = 0;
        if (*(DWORD *)(e + 4) == 2) {
            WORD sm;
            r = M(stg, 4)(stg, (LPCSTR)raw, (void FAR *)0, 0x10L, 0L, (PU FAR *)&x);
            if (r) {
                wsprintf(lg_buf, "strom %ld oeffnen %08lX", *(DWORD *)(e + 8), r);
            } else {
                sm = rd(x, (DWORD FAR *)&len);
                wsprintf(lg_buf, "strom %ld gelesen %ld summe %04X", *(DWORD *)(e + 8), len, sm);
                REL(x);
            }
            lg_raw(k, lg_buf);
        } else {
            lg_raw(k, "speicher");
            if (dep < 6) {
                r = M(stg, 6)(stg, (LPCSTR)raw, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&x);
                if (r) {
                    wsprintf(s, "%s.open", (LPSTR)k);
                    lg_hex(s, r);
                } else {
                    walk(x, k, dep + 1);
                    REL(x);
                }
            }
        }
        n++;
    }
    REL(en);
    wsprintf(k, "%s.anzahl", pre);
    lg_num(k, n);
}

static void teil1(void)
{
    PU root = 0, a = 0, b = 0, sub = 0, x = 0;
    DWORD r, got, len, pos[2];
    WORD sm;
    UINT cf;
    LPSTR ut;
    HGLOBAL hg;
    BYTE cl[16];

    lg_group("t1.");
    lg_dir(path, "T1.STG");
    r = pCreate(path, 0x1012L, 0L, (PU FAR *)&root);
    lg_hex("create", r);
    if (r)
        return;
    r = pCreate(path, 0x0012L, 0L, (PU FAR *)&x);
    lg_hex("create.vorhanden", r);
    REL(x);
    r = M(root, 3)(root, (LPCSTR)"Klein", 0x1012L, 0L, 0L, (PU FAR *)&a);
    lg_hex("klein.create", r);
    r = M(root, 3)(root, (LPCSTR)"Klein", 0x0012L, 0L, 0L, (PU FAR *)&x);
    lg_hex("klein.nochmal", r);
    REL(x);
    if (a) {
        lg_hex("klein.write", wr(a, 1, 100));
        r = M(a, 5)(a, 0L, 0L, 0L, (DWORD FAR *)pos);
        lg_hex("klein.seek", r);
        lg_num("klein.pos", pos[0]);
        r = M(a, 5)(a, -10L, -1L, 2L, (DWORD FAR *)pos);
        lg_hex("klein.seekend", r);
        lg_num("klein.pos2", pos[0]);
        got = 0;
        r = M(a, 3)(a, (void FAR *)buf, 200L, (DWORD FAR *)&got);
        lg_hex("klein.read", r);
        lg_num("klein.got", got);
        r = M(a, 5)(a, -1L, -1L, 0L, (DWORD FAR *)pos);
        lg_hex("klein.seekneg", r);
        lg_stat("klein", a, 0, 12);
        r = M(a, 10)(a, 0L, 0L, 10L, 0L, 1L);
        lg_hex("klein.lock", r);
        REL(a);
    }
    r = M(root, 3)(root, (LPCSTR)"Gross", 0x1012L, 0L, 0L, (PU FAR *)&b);
    lg_hex("gross.create", r);
    if (b) {
        lg_hex("gross.write", wr(b, 3, 10000));
        lg_hex("gross.setsize", M(b, 6)(b, 9000L, 0L));
        lg_stat("gross", b, 1, 12);
        r = M(b, 13)(b, (PU FAR *)&x);
        lg_hex("gross.clone", r);
        if (!r) {
            M(x, 5)(x, 0L, 0L, 0L, (DWORD FAR *)pos);
            sm = rd(x, (DWORD FAR *)&len);
            lg_num("gross.clone.len", len);
            lg_hex("gross.clone.sum", sm);
            REL(x);
        }
        REL(b);
    }
    r = M(root, 5)(root, (LPCSTR)"Unter", 0x1012L, 0L, 0L, (PU FAR *)&sub);
    lg_hex("unter.create", r);
    if (sub) {
        r = M(sub, 3)(sub, (LPCSTR)"Tief", 0x1012L, 0L, 0L, (PU FAR *)&a);
        lg_hex("tief.create", r);
        if (a) {
            lg_hex("tief.write", wr(a, 5, 300));
            REL(a);
        }
        lg_hex("unter.setclass", M(sub, 15)(sub, (void FAR *)clsid));
        lg_hex("unter.bits", M(sub, 16)(sub, 0x55L, 0xFFL));
        REL(sub);
    }
    r = M(root, 3)(root, (LPCSTR)"Schlecht\\Name", 0x1012L, 0L, 0L, (PU FAR *)&x);
    lg_hex("name.schraeg", r);
    REL(x);
    lg_hex("writeclass", pWriteCls(root, (void FAR *)clsid));
    lg_hex("writefut", pWriteFut(root, 1, (LPCSTR)"AT-DOS Testobjekt"));
    lg_hex("commit", M(root, 9)(root, 0L));
    REL(root);

    lg_hex("isfile", pIsFile(path));
    lg_dir(s, "R_STG.EXE");
    lg_hex("isfile.exe", pIsFile(s));
    lg_dir(s, "FEHLT.STG");
    lg_hex("isfile.fehlt", pIsFile(s));
    r = pOpen(s, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&x);
    lg_hex("open.fehlt", r);
    REL(x);
    lg_dir(s, "R_STG.EXE");
    r = pOpen(s, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&x);
    lg_hex("open.exe", r);
    REL(x);

    lg_group("t1.lesen.");
    r = pOpen(path, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&root);
    lg_hex("open", r);
    if (r)
        return;
    lg_sstat("wurzel", root);
    walk(root, "", 0);
    zap(cl, 16);
    lg_hex("readclass", pReadCls(root, (void FAR *)cl));
    lg_bytes("clsid", cl, 16);
    cf = 0;
    ut = 0;
    lg_hex("readfut", pReadFut(root, (UINT FAR *)&cf, (LPSTR FAR *)&ut));
    lg_num("cf", cf);
    lg_str("usertype", ut ? ut : (LPSTR)"(keiner)");
    mfree(ut);
    r = M(root, 4)(root, (LPCSTR)"Fehlt", (void FAR *)0, 0x10L, 0L, (PU FAR *)&x);
    lg_hex("fehlt", r);
    REL(x);
    r = M(root, 3)(root, (LPCSTR)"Neu", 0x1012L, 0L, 0L, (PU FAR *)&x);
    lg_hex("nurlesen.create", r);
    REL(x);
    r = M(root, 6)(root, (LPCSTR)"Unter", (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&sub);
    lg_hex("unter.open", r);
    if (sub) {
        lg_sstat("unter", sub);
        REL(sub);
    }
    REL(root);

    lg_group("t1.aendern.");
    r = pOpen(path, (PU)0, 0x12L, (PU)0, 0L, (PU FAR *)&root);
    lg_hex("open", r);
    if (r)
        return;
    lg_hex("destroy", M(root, 12)(root, (LPCSTR)"Klein"));
    lg_hex("destroy.fehlt", M(root, 12)(root, (LPCSTR)"Klein"));
    lg_hex("rename", M(root, 13)(root, (LPCSTR)"Gross", (LPCSTR)"Gross2"));
    lg_hex("rename.vorhanden", M(root, 13)(root, (LPCSTR)"Gross2", (LPCSTR)"Unter"));
    r = M(root, 3)(root, (LPCSTR)"Ersatz", 0x1012L, 0L, 0L, (PU FAR *)&a);
    lg_hex("ersatz.create", r);
    if (a) {
        lg_hex("ersatz.write", wr(a, 9, 5000));
        REL(a);
    }
    lg_hex("commit", M(root, 9)(root, 0L));
    REL(root);
    r = pOpen(path, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&root);
    lg_hex("wieder", r);
    if (!r) {
        walk(root, "", 0);
        REL(root);
    }

    lg_group("hglobal.");
    r = pStmHG(0, TRUE, (PU FAR *)&a);
    lg_hex("create", r);
    if (a) {
        lg_hex("write", wr(a, 11, 50));
        lg_stat("stm", a, 0, 12);
        hg = 0;
        lg_hex("gethg", pGetHGStm(a, (HGLOBAL FAR *)&hg));
        lg_yes("gethg.da", hg != 0);
        lg_yes("gethg.groesse", hg && GlobalSize(hg) >= 50);
        M(a, 5)(a, 0L, 0L, 0L, (DWORD FAR *)pos);
        sm = rd(a, (DWORD FAR *)&len);
        lg_num("len", len);
        lg_hex("sum", sm);
        REL(a);
    }
    hg = GlobalAlloc(GMEM_MOVEABLE, 64);
    r = pStmHG(hg, FALSE, (PU FAR *)&a);
    lg_hex("eigen.create", r);
    if (a) {
        lg_stat("eigen", a, 1, 12);
        REL(a);
    }
    lg_yes("eigen.bleibt", GlobalSize(hg) != 0);
    GlobalFree(hg);

    lg_group("lockbytes.");
    b = 0;
    r = pLbHG(0, TRUE, (PU FAR *)&b);
    lg_hex("create", r);
    if (!b)
        return;
    lg_hex("isstg.leer", pIsLB(b));
    r = pCreateLB(b, 0x1012L, 0L, (PU FAR *)&root);
    lg_hex("docfile", r);
    if (root) {
        r = M(root, 3)(root, (LPCSTR)"Inhalt", 0x1012L, 0L, 0L, (PU FAR *)&a);
        lg_hex("strom", r);
        if (a) {
            lg_hex("write", wr(a, 13, 20));
            REL(a);
        }
        lg_hex("commit", M(root, 9)(root, 0L));
        REL(root);
    }
    lg_hex("isstg", pIsLB(b));
    lg_stat("lb", b, 1, 9);
    r = pOpenLB(b, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&root);
    lg_hex("open", r);
    if (root) {
        walk(root, "", 0);
        REL(root);
    }
    REL(b);

    lg_group("temp.");
    r = pCreate((LPCSTR)0, 0x04001012L, 0L, (PU FAR *)&root);
    lg_hex("create", r);
    if (root) {
        zap(st, sizeof(st));
        M(root, 17)(root, (void FAR *)st, 0L);
        lg_yes("name", *(LPSTR FAR *)st != 0);
        if (*(LPSTR FAR *)st) {
            lstrcpy(s, *(LPSTR FAR *)st);
            mfree(*(void FAR * FAR *)st);
        }
        REL(root);
        if (*(LPSTR FAR *)st) {
            OFSTRUCT of;
            lg_yes("geloescht", OpenFile(s, &of, OF_EXIST) == HFILE_ERROR);
        }
    }
}

/* ---- Teil 3: Anmeldung der Klassen (HKEY_CLASSES_ROOT) ---- */
typedef LONG  (FAR PASCAL *T_RSV)(DWORD, LPCSTR, DWORD, LPCSTR, DWORD);
typedef LONG  (FAR PASCAL *T_RDK)(DWORD, LPCSTR);
typedef DWORD (FAR PASCAL *T_C2P)(void FAR *, LPSTR FAR *);
typedef DWORD (FAR PASCAL *T_P2C)(LPCSTR, void FAR *);
typedef DWORD (FAR PASCAL *T_UT)(void FAR *, DWORD, LPSTR FAR *);
typedef DWORD (FAR PASCAL *T_MS)(void FAR *, DWORD, DWORD FAR *);
typedef DWORD (FAR PASCAL *T_EV)(void FAR *, PU FAR *);
typedef DWORD (FAR PASCAL *T_GCF)(LPCSTR, void FAR *);
typedef DWORD (FAR PASCAL *T_TA)(void FAR *, void FAR *);
typedef BOOL  (FAR PASCAL *T_O1)(void FAR *);
#define CK "CLSID\\{12345678-1234-5678-9ABC-DEF011223344}"
static const BYTE clsid2[16] = { 1, 0, 0, 0, 2, 0, 3, 0, 4, 5, 6, 7, 8, 9, 10, 11 };
static int same(const BYTE FAR *a, const BYTE FAR *b, WORD n)
{
    while (n--)
        if (*a++ != *b++)
            return 0;
    return 1;
}
static void lg_guid(LPCSTR k, const BYTE FAR *g)
{
    wsprintf(s, "%08lX-%04X-%02X%02X", *(DWORD FAR *)g, *(WORD FAR *)(g + 4), g[8], g[15]);
    lg_str(k, s);
}
static void teil3(HINSTANCE hc, HINSTANCE ho)
{
    HINSTANCE hsh = LoadLibrary("SHELL.DLL");
    T_RSV pSet;
    T_RDK pDel;
    T_P2C pP2C = (T_P2C)GetProcAddress(hc, "CLSIDFromProgID");
    T_C2P pC2P = (T_C2P)GetProcAddress(hc, "ProgIDFromCLSID");
    T_TA pGetTA = (T_TA)GetProcAddress(hc, "CoGetTreatAsClass");
    T_TA pTA = (T_TA)GetProcAddress(hc, "CoTreatAsClass");
    T_O1 pO1 = (T_O1)GetProcAddress(hc, "CoIsOle1Class");
    T_GCF pGCF = (T_GCF)GetProcAddress(ho, "GetClassFile");
    T_UT pUT = (T_UT)GetProcAddress(ho, "OleRegGetUserType");
    T_MS pMS = (T_MS)GetProcAddress(ho, "OleRegGetMiscStatus");
    T_EV pEV = (T_EV)GetProcAddress(ho, "OleRegEnumVerbs");
    BYTE g[16], v[16 * 4];
    LPSTR str;
    DWORD st, got, r;
    PU en;
    int i;
    lg_group("reg.");
    if (hsh < 32)
        return;
    pSet = (T_RSV)GetProcAddress(hsh, "RegSetValue");
    pDel = (T_RDK)GetProcAddress(hsh, "RegDeleteKey");
    lg_yes("procs", pSet && pDel && pP2C && pC2P && pGetTA && pTA && pO1 && pGCF && pUT && pMS && pEV);
    if (!(pSet && pDel && pP2C && pC2P && pGetTA && pTA && pO1 && pGCF && pUT && pMS && pEV)) {
        FreeLibrary(hsh);
        return;
    }
    pSet(1L, "ATDOS.Test.1", 1L, "AT-DOS Testobjekt", 17L);
    pSet(1L, "ATDOS.Test.1\\CLSID", 1L, "{12345678-1234-5678-9ABC-DEF011223344}", 38L);
    pSet(1L, CK, 1L, "AT-DOS Testobjekt", 17L);
    pSet(1L, CK "\\ProgID", 1L, "ATDOS.Test.1", 12L);
    pSet(1L, CK "\\AuxUserType\\2", 1L, "Testobjekt", 10L);
    pSet(1L, CK "\\MiscStatus", 1L, "16", 2L);
    pSet(1L, CK "\\MiscStatus\\1", 1L, "17", 2L);
    pSet(1L, CK "\\Verb\\0", 1L, "&Bearbeiten,0,2", 15L);
    pSet(1L, CK "\\Verb\\1", 1L, "&Anzeigen,8,3", 13L);
    pSet(1L, ".atx", 1L, "ATDOS.Test.1", 12L);

    zap(g, 16);
    lg_hex("p2c", pP2C("ATDOS.Test.1", g));
    lg_yes("p2c.gleich", same(g, clsid, 16));
    lg_hex("p2c.fehlt", pP2C("ATDOS.Gibtsnicht", g));
    str = 0;
    lg_hex("c2p", pC2P((void FAR *)clsid, &str));
    lg_str("c2p.name", str ? str : (LPSTR)"(keiner)");
    mfree(str);
    str = 0;
    lg_hex("c2p.fehlt", pC2P((void FAR *)clsid2, &str));
    for (i = 1; i <= 3; i++) {
        str = 0;
        r = pUT((void FAR *)clsid, (DWORD)i, &str);
        wsprintf(s, "usertype%d", i);
        lg_hex(s, r);
        lg_str(s, str ? str : (LPSTR)"(keiner)");
        mfree(str);
    }
    st = 0;
    lg_hex("misc1", pMS((void FAR *)clsid, 1L, &st));
    lg_hex("misc1.wert", st);
    lg_hex("misc4", pMS((void FAR *)clsid, 4L, &st));
    lg_hex("misc4.wert", st);
    lg_hex("misc.fehlt", pMS((void FAR *)clsid2, 1L, &st));
    en = 0;
    lg_hex("verbs", pEV((void FAR *)clsid, &en));
    if (en) {
        zap(v, sizeof(v));
        got = 0;
        lg_hex("verbs.next", M(en, 3)(en, 4L, (void FAR *)v, (DWORD FAR *)&got));
        lg_hex("verbs.anzahl", got);
        for (i = 0; i < (int)got; i++) {
            wsprintf(s, "%ld %s %lX %lX", *(long FAR *)(v + i * 16),
                     *(LPSTR FAR *)(v + i * 16 + 4) ? *(LPSTR FAR *)(v + i * 16 + 4) : (LPSTR)"-",
                     *(DWORD FAR *)(v + i * 16 + 8), *(DWORD FAR *)(v + i * 16 + 12));
            lg_str("verb", s);
            mfree(*(void FAR * FAR *)(v + i * 16 + 4));
        }
        lg_hex("verbs.reset", M(en, 5)(en));
        lg_hex("verbs.skip", M(en, 4)(en, 1L));
        got = 0;
        M(en, 3)(en, 1L, (void FAR *)v, (DWORD FAR *)&got);
        lg_hex("verbs.nachskip", *(long FAR *)v);
        mfree(*(void FAR * FAR *)(v + 4));
        REL(en);
    }
    lg_hex("verbs.fehlt", pEV((void FAR *)clsid2, &en));
    lg_dir(path, "T1.STG");
    zap(g, 16);
    lg_hex("classfile.stg", pGCF(path, g));
    lg_guid("classfile.stg", g);
    zap(g, 16);
    lg_hex("classfile.ext", pGCF("C:\\X\\DOKU.ATX", g));
    lg_guid("classfile.ext", g);
    lg_hex("classfile.unbekannt", pGCF("C:\\X\\DOKU.QQQ", g));
    lg_hex("treatas.vorher", pGetTA((void FAR *)clsid, g));
    lg_hex("treatas.setzen", pTA((void FAR *)clsid, (void FAR *)clsid2));
    lg_hex("treatas.nachher", pGetTA((void FAR *)clsid, g));
    lg_guid("treatas.nachher", g);
    lg_hex("treatas.weg", pTA((void FAR *)clsid, (void FAR *)clsid));
    lg_hex("treatas.danach", pGetTA((void FAR *)clsid, g));
    lg_hex("treatas.fehlt", pTA((void FAR *)clsid2, (void FAR *)clsid));
    lg_yes("ole1", pO1((void FAR *)clsid));
    pSet(1L, CK "\\Ole1Class", 1L, "x", 1L);
    lg_yes("ole1.gesetzt", pO1((void FAR *)clsid));

    lg_hex("del.progid", pDel(1L, "ATDOS.Test.1"));
    lg_hex("del.ext", pDel(1L, ".atx"));
    lg_hex("del.clsid", pDel(1L, CK));
    lg_hex("p2c.geloescht", pP2C("ATDOS.Test.1", g));
    FreeLibrary(hsh);
}

static void teil2(void)
{
    char k[20], out[144];
    int i;
    DWORD r;
    PU in, o;
    for (i = 1; i <= 4; i++) {
        wsprintf(k, "IN%d.CFB", i);
        lg_dir(path, k);
        wsprintf(k, "in%d.", i);
        lg_group(k);
        in = 0;
        r = pOpen(path, (PU)0, 0x10L, (PU)0, 0L, (PU FAR *)&in);
        lg_hex("open", r);
        if (r)
            continue;
        walk(in, "", 0);
        wsprintf(k, "OUT%d.CFB", i);
        lg_dir(out, k);
        o = 0;
        r = pCreate(out, 0x1012L, 0L, (PU FAR *)&o);
        lg_hex("out.create", r);
        if (!r) {
            lg_hex("copyto", M(in, 7)(in, 0L, (void FAR *)0, (void FAR *)0, o));
            lg_hex("out.commit", M(o, 9)(o, 0L));
            REL(o);
        }
        REL(in);
    }
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HINSTANCE hc, ho, hs;
    (void)hp; (void)cmd; (void)show;
    lg_open(hi, "R_STG");
    hc = LoadLibrary("COMPOBJ.DLL");
    ho = LoadLibrary("OLE2.DLL");
    hs = LoadLibrary("STORAGE.DLL");
    lg_yes("dlls", hc >= 32 && ho >= 32 && hs >= 32);
    if (hc < 32 || ho < 32 || hs < 32) {
        lg_close();
        return 0;
    }
    pCoInit = (T_INIT)GetProcAddress(hc, "CoInitialize");
    pCoUninit = (T_UNINIT)GetProcAddress(hc, "CoUninitialize");
    pCoGetMalloc = (T_MALLOC)GetProcAddress(hc, "CoGetMalloc");
    pCreate = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
    pOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
    pIsFile = (T_ISF)GetProcAddress(hs, "StgIsStorageFile");
    pIsLB = (T_ISLB)GetProcAddress(hs, "StgIsStorageILockBytes");
    pCreateLB = (T_CLB)GetProcAddress(hs, "StgCreateDocfileOnILockBytes");
    pOpenLB = (T_OLB)GetProcAddress(hs, "StgOpenStorageOnILockBytes");
    pStmHG = (T_HG)GetProcAddress(ho, "CreateStreamOnHGlobal");
    pLbHG = (T_HG)GetProcAddress(ho, "CreateILockBytesOnHGlobal");
    pGetHGStm = (T_GHG)GetProcAddress(ho, "GetHGlobalFromStream");
    pReadCls = (T_CLS)GetProcAddress(ho, "ReadClassStg");
    pWriteCls = (T_CLS)GetProcAddress(ho, "WriteClassStg");
    pWriteFut = (T_WFUT)GetProcAddress(ho, "WriteFmtUserTypeStg");
    pReadFut = (T_RFUT)GetProcAddress(ho, "ReadFmtUserTypeStg");
    lg_yes("procs", pCoInit && pCoUninit && pCoGetMalloc && pCreate && pOpen && pIsFile && pIsLB
           && pCreateLB && pOpenLB && pStmHG && pLbHG && pGetHGStm && pReadCls && pWriteCls
           && pWriteFut && pReadFut);
    if (pCoInit && pCoGetMalloc && pCreate && pOpen && pIsFile && pIsLB && pCreateLB && pOpenLB
        && pStmHG && pLbHG && pGetHGStm && pReadCls && pWriteCls && pWriteFut && pReadFut) {
        lg_hex("coinit", pCoInit((PU)0));
        pCoGetMalloc(1L, (PU FAR *)&mal);
        teil1();
        teil3(hc, ho);
        teil2();
        REL(mal);
        pCoUninit();
    }
    FreeLibrary(hs);
    FreeLibrary(ho);
    FreeLibrary(hc);
    lg_group("");
    lg_note("ende");
    lg_close();
    return 0;
}

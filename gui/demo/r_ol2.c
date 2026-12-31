/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_OL2.EXE: OLE 2, zweite Reihe (docs/WIN16-TEST.md).
 * Verbunddateien im Transaktionsbetrieb, geloeschte und ersetzte Elemente mit
 * offenen Objekten, CopyTo mit Ausschluss, Datenspeicher (CreateDataCache),
 * Benachrichtigungen, STGMEDIUM, OleDuplicateData, TreatAs, Moniker,
 * Bindekontext, Datum und Zeit der Automatisierung. Ohne zweites Programm.
 * Unter Windows 3.1 mit den OLE-2-DLLs und SHARE (tests/durchsicht/README.md).
 * "/n" (Ziffer) auf der Befehlszeile: nur dieser Teil. Protokoll R_OL2.LOG
 */
#include <windows.h>
#include "w16log.h"

#pragma disable_message(309)

typedef DWORD (FAR __cdecl *MF)();
#define M(o, i) ((*(MF FAR * FAR *)(o))[i])
#define REL(o)  do { if (o) M(o, 2)((void FAR *)(o)); (o) = 0; } while (0)
typedef void FAR *PU;
#define METH FAR __cdecl __loadds
#define CP const void FAR *
#define PP(x) ((PU FAR *)&(x))

#define SM_CR  0x1012L                          /* CREATE|SHARE_EXCLUSIVE|RW */
#define SM_RW  0x0012L
#define SM_RD  0x0010L
#define SM_TR  0x10000L                         /* TRANSACTED            */

static HINSTANCE hc, ho, hs, hd, hsh;
static PU mal;
static char s[200], path[144], path2[144];
static BYTE med[16];

typedef DWORD (FAR PASCAL *T_PU)(PU);
typedef void  (FAR PASCAL *T_VOID)(void);
typedef DWORD (FAR PASCAL *T_MALLOC)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_CREATE)(LPCSTR, DWORD, DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_OPEN)(LPCSTR, PU, DWORD, PU, DWORD, PU FAR *);
typedef void  (FAR PASCAL *T_RSM)(void FAR *);
typedef HANDLE (FAR PASCAL *T_DUP)(HANDLE, WORD, WORD);
typedef DWORD (FAR PASCAL *T_CDC)(PU, CP, CP, PU FAR *);
typedef DWORD (FAR PASCAL *T_PPU)(PU FAR *);
typedef DWORD (FAR PASCAL *T_HG)(HGLOBAL, BOOL, PU FAR *);
typedef DWORD (FAR PASCAL *T_CREG)(CP, PU, DWORD, DWORD, DWORD FAR *);
typedef DWORD (FAR PASCAL *T_CREV)(DWORD);
typedef DWORD (FAR PASCAL *T_CGCO)(CP, DWORD, void FAR *, CP, PU FAR *);
typedef DWORD (FAR PASCAL *T_CCI)(CP, PU, DWORD, CP, PU FAR *);
typedef DWORD (FAR PASCAL *T_2CP)(CP, CP);
typedef DWORD (FAR PASCAL *T_PB)(PU, BOOL);
typedef DWORD (FAR PASCAL *T_FMK)(LPCSTR, PU FAR *);
typedef DWORD (FAR PASCAL *T_IMK)(LPCSTR, LPCSTR, PU FAR *);
typedef DWORD (FAR PASCAL *T_COMP)(PU, PU, PU FAR *);
typedef DWORD (FAR PASCAL *T_REL)(PU, PU, PU FAR *, BOOL);
typedef DWORD (FAR PASCAL *T_CBC)(DWORD, PU FAR *);
typedef DWORD (FAR PASCAL *T_VDFS)(LPCSTR, DWORD, DWORD, DWORD FAR *);
typedef short (FAR PASCAL *T_VT2D)(DWORD, DWORD, WORD FAR *, WORD FAR *);
typedef DWORD (FAR PASCAL *T_VCT)(void FAR *, void FAR *, WORD, WORD);
typedef DWORD (FAR PASCAL *T_VC)(void FAR *);
typedef LPSTR (FAR PASCAL *T_SASL)(LPCSTR, WORD);
typedef WORD  (FAR PASCAL *T_SSL)(LPSTR);
typedef LONG  (FAR PASCAL *T_RSV)(DWORD, LPCSTR, DWORD, LPCSTR, DWORD);
typedef LONG  (FAR PASCAL *T_RDK)(DWORD, LPCSTR);

static T_CREATE pCreate;
static T_OPEN pOpen;
static T_RSM pRSM;
static T_HG pStmHG;
static T_FMK pFMK;
static T_IMK pIMK;
static T_COMP pComp;

static BYTE iid[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static CP mkiid(WORD n)
{
    iid[0] = (BYTE)n;
    iid[1] = (BYTE)(n >> 8);
    return iid;
}
static void zap(void FAR *p, WORD n)
{
    BYTE FAR *q = (BYTE FAR *)p;
    while (n--)
        *q++ = 0;
}
static void mfree(void FAR *p)
{
    if (p && mal)
        M(mal, 5)(mal, p);
}
/* Strom name in stg anlegen und txt hineinschreiben */
static DWORD mk(PU stg, LPCSTR name, LPCSTR txt)
{
    PU a = 0;
    DWORD got, r = M(stg, 3)(stg, name, SM_CR, 0L, 0L, PP(a));
    if (!r)
        r = M(a, 4)(a, (CP)txt, (DWORD)lstrlen(txt), (DWORD FAR *)&got);
    REL(a);
    return r;
}
/* Inhalt eines Stroms als Text, sonst der Fehler */
static void show(LPCSTR k, PU stg, LPCSTR name)
{
    PU a = 0;
    DWORD got = 0, r = M(stg, 4)(stg, name, (void FAR *)0, SM_RD, 0L, PP(a));
    char b[60];
    if (r) {
        lg_hex(k, r);
        return;
    }
    M(a, 3)(a, (void FAR *)b, 59L, (DWORD FAR *)&got);
    b[(WORD)got] = 0;
    lg_str(k, b);
    REL(a);
}
/* Namen der Elemente, nach Groesse des Namens unveraendert */
static void names(LPCSTR k, PU stg)
{
    PU en = 0;
    DWORD got;
    BYTE e[72];
    char o[160];
    WORD n = 0;
    o[0] = 0;
    if (M(stg, 11)(stg, 0L, (void FAR *)0, 0L, PP(en))) {
        lg_str(k, "(kein Enum)");
        return;
    }
    for (;;) {
        zap(e, sizeof(e));
        got = 0;
        if (M(en, 3)(en, 1L, (void FAR *)e, (DWORD FAR *)&got) || got != 1)
            break;
        if (*(LPSTR FAR *)e) {
            if (lstrlen(o) < 120) {
                lstrcat(o, *(LPSTR FAR *)e);
                lstrcat(o, *(DWORD *)(e + 4) == 1 ? "/ " : " ");
            }
            mfree(*(void FAR * FAR *)e);
        }
        n++;
    }
    REL(en);
    lg_str(k, o);
}
static void bits(LPCSTR k, PU stg)
{
    BYTE st[72];
    DWORD r;
    zap(st, sizeof(st));
    r = M(stg, 17)(stg, (void FAR *)st, 1L);
    if (r) {
        lg_hex(k, r);
        return;
    }
    wsprintf(lg_buf, "modus %08lX klasse %02X bits %08lX", *(DWORD *)(st + 40), st[48],
             *(DWORD *)(st + 64));
    lg_raw(k, lg_buf);
}

/* ================= Teil 1: Verbunddateien ================================ */
static const BYTE cl1[16] = { 0x78, 0x56, 0x34, 0x12, 0x34, 0x12, 0x78, 0x56,
                              0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x44 };
static void teil1(void)
{
    PU root = 0, a = 0, b = 0, sub = 0, dst = 0, x = 0;
    DWORD r, got, pos[2];
    BYTE ex[32];
    LPSTR snb[3];
    OFSTRUCT of;
    char t[40];

    lg_dir(path, "OL2A.STG");
    lg_dir(path2, "OL2B.STG");

    /* ersetzte und geloeschte Elemente mit offenem Objekt */
    lg_group("stg.ersetzt");
    r = pCreate(path, SM_CR, 0L, PP(root));
    lg_hex("create", r);
    if (r)
        return;
    r = M(root, 3)(root, (LPCSTR)"Alt", SM_CR, 0L, 0L, PP(a));
    lg_hex("alt", r);
    M(a, 4)(a, (CP)"12345678", 8L, (DWORD FAR *)&got);
    lg_hex("destroy", M(root, 12)(root, (LPCSTR)"Alt"));
    lg_hex("neu", mk(root, "Neu", "neuer Inhalt"));
    got = 0;
    r = M(a, 4)(a, (CP)"XXXX", 4L, (DWORD FAR *)&got);
    lg_hex("alt.write", r);
    M(a, 5)(a, 0L, 0L, 0L, (DWORD FAR *)pos);
    got = 0;
    r = M(a, 3)(a, (void FAR *)t, 20L, (DWORD FAR *)&got);
    lg_hex("alt.read", r);
    lg_num("alt.gelesen", got);
    lg_hex("alt.setsize", M(a, 6)(a, 3L, 0L));
    zap(med, sizeof(med));
    REL(a);
    show("neu.inhalt", root, "Neu");
    r = M(root, 3)(root, (LPCSTR)"Doppelt", SM_CR, 0L, 0L, PP(a));
    M(a, 4)(a, (CP)"erste", 5L, (DWORD FAR *)&got);
    r = M(root, 3)(root, (LPCSTR)"Doppelt", SM_CR, 0L, 0L, PP(b));
    lg_hex("doppelt.create", r);
    if (b) {
        M(b, 4)(b, (CP)"zweite Fassung", 14L, (DWORD FAR *)&got);
        r = M(a, 4)(a, (CP)"alt", 3L, (DWORD FAR *)&got);
        lg_hex("doppelt.alt.write", r);
        REL(b);
    }
    REL(a);
    show("doppelt.inhalt", root, "Doppelt");
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, SM_RW, 0L, PP(a));
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, SM_RW, 0L, PP(b));
    lg_hex("zweimal.open", r);
    REL(b);
    REL(a);
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, 0x0002L, 0L, PP(a));
    lg_hex("modus.ohneshare", r);
    REL(a);
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, 0x0040L, 0L, PP(a));
    lg_hex("modus.denynone", r);
    REL(a);
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, 0x0011L, 0L, PP(a));
    lg_hex("nurschreiben.open", r);
    if (a) {
        got = 0;
        lg_hex("nurschreiben.read", M(a, 3)(a, (void FAR *)t, 5L, (DWORD FAR *)&got));
        REL(a);
    }
    r = M(root, 4)(root, (LPCSTR)"Neu", (void FAR *)0, SM_RD, 0L, PP(a));
    if (a) {
        lg_hex("nurlesen.write", M(a, 4)(a, (CP)"zz", 2L, (DWORD FAR *)&got));
        lg_hex("nurlesen.setsize", M(a, 6)(a, 1L, 0L));
        REL(a);
    }
    lg_hex("rename.gross", M(root, 13)(root, (LPCSTR)"Neu", (LPCSTR)"NEU"));
    names("rename.namen", root);
    lg_hex("rename.fehlt", M(root, 13)(root, (LPCSTR)"Fehlt", (LPCSTR)"Da"));
    r = M(root, 3)(root, (LPCSTR)"Ein Name mit genau einunddreis", SM_CR, 0L, 0L, PP(a));
    lg_hex("name.30", r);
    REL(a);
    r = M(root, 3)(root, (LPCSTR)"Ein Name mit zweiunddreissig Zei", SM_CR, 0L, 0L, PP(a));
    lg_hex("name.32", r);
    REL(a);
    r = M(root, 5)(root, (LPCSTR)"Unter", SM_CR, 0L, 0L, PP(sub));
    lg_hex("unter", r);
    if (sub) {
        mk(sub, "Kind", "Kind 1");
        lg_hex("unter.destroy", M(root, 12)(root, (LPCSTR)"Unter"));
        lg_hex("unter.danach", mk(sub, "Kind2", "Kind 2"));
        names("unter.namen", sub);
        REL(sub);
    }
    /* vorhandenes Element ohne CREATE, offen und zu */
    r = M(root, 3)(root, (LPCSTR)"Da", SM_CR, 0L, 0L, PP(a));
    M(a, 4)(a, (CP)"0123456789", 10L, (DWORD FAR *)&got);
    r = M(root, 3)(root, (LPCSTR)"Da", SM_RW, 0L, 0L, PP(b));
    lg_hex("vorhanden.offen", r);
    REL(b);
    r = M(a, 13)(a, PP(b));
    lg_hex("klon", r);
    REL(a);
    if (b) {
        got = 0;
        r = M(b, 3)(b, (void FAR *)t, 5L, (DWORD FAR *)&got);
        lg_hex("klon.read", r);
        r = M(root, 4)(root, (LPCSTR)"Da", (void FAR *)0, SM_RW, 0L, PP(a));
        lg_hex("klon.haelt.offen", r);
        REL(a);
        REL(b);
    }
    r = M(root, 3)(root, (LPCSTR)"Da", SM_RW, 0L, 0L, PP(b));
    lg_hex("vorhanden.zu", r);
    REL(b);
    r = M(root, 3)(root, (LPCSTR)"Da", 0x1002L, 0L, 0L, PP(b));
    lg_hex("create.ohneshare", r);
    REL(b);
    lg_hex("da.weg", M(root, 12)(root, (LPCSTR)"Da"));
    /* Unterspeicher zweimal offen, Strom ueberlebt seinen Speicher? */
    r = M(root, 5)(root, (LPCSTR)"Unter", SM_CR, 0L, 0L, PP(sub));
    r = M(root, 6)(root, (LPCSTR)"Unter", (PU)0, SM_RW, (void FAR *)0, 0L, PP(x));
    lg_hex("unter.zweimal", r);
    REL(x);
    r = M(root, 5)(root, (LPCSTR)"Unter", SM_RW, 0L, 0L, PP(x));
    lg_hex("unter.vorhanden", r);
    REL(x);
    if (sub) {
        r = M(sub, 3)(sub, (LPCSTR)"Kind", SM_CR, 0L, 0L, PP(a));
        M(a, 4)(a, (CP)"abc", 3L, (DWORD FAR *)&got);
        REL(sub);
        r = M(a, 4)(a, (CP)"def", 3L, (DWORD FAR *)&got);
        lg_hex("unter.frei.strom", r);
        REL(a);
    }
    r = M(root, 6)(root, (LPCSTR)"Unter", (PU)0, 0x0002L, (void FAR *)0, 0L, PP(x));
    lg_hex("unter.ohneshare", r);
    REL(x);
    r = M(root, 6)(root, (LPCSTR)"Unter", (PU)0, SM_RW | SM_TR, (void FAR *)0, 0L, PP(sub));
    lg_hex("unter.trans", r);
    if (sub) {
        bits("unter.trans.stat", sub);
        show("unter.trans.kind", sub, "Kind");
        r = M(sub, 4)(sub, (LPCSTR)"Kind", (void FAR *)0, SM_RW, 0L, PP(a));
        if (a) {
            M(a, 4)(a, (CP)"XYZ", 3L, (DWORD FAR *)&got);
            lg_hex("unter.trans.commit", M(sub, 9)(sub, 0L));
            M(a, 4)(a, (CP)"zzz", 3L, (DWORD FAR *)&got);
            REL(sub);
            r = M(a, 4)(a, (CP)"def", 3L, (DWORD FAR *)&got);
            lg_hex("unter.trans.frei.strom", r);
            REL(a);
        }
        REL(sub);
    }
    r = M(root, 6)(root, (LPCSTR)"Unter", (PU)0, SM_RW, (void FAR *)0, 0L, PP(sub));
    if (sub) {
        show("unter.trans.danach", sub, "Kind");
        REL(sub);
    }
    lg_hex("unter.weg", M(root, 12)(root, (LPCSTR)"Unter"));
    names("namen", root);
    REL(root);

    /* Rechte: Wurzel nur zum Lesen */
    lg_group("stg.nurlesen");
    r = pOpen(path, (PU)0, SM_RD, (PU)0, 0L, PP(root));
    lg_hex("open", r);
    if (root) {
        r = M(root, 4)(root, (LPCSTR)"NEU", (void FAR *)0, SM_RW, 0L, PP(a));
        lg_hex("strom.rw", r);
        REL(a);
        lg_hex("setclass", M(root, 15)(root, (CP)cl1));
        lg_hex("setbits", M(root, 16)(root, 1L, 1L));
        lg_hex("times", M(root, 14)(root, (LPCSTR)"NEU", (void FAR *)0, (void FAR *)0, (void FAR *)pos));
        lg_hex("destroy", M(root, 12)(root, (LPCSTR)"NEU"));
        lg_hex("rename", M(root, 13)(root, (LPCSTR)"NEU", (LPCSTR)"Ne"));
        lg_hex("commit", M(root, 9)(root, 0L));
        lg_hex("revert", M(root, 10)(root));
        REL(root);
    }

    /* Transaktionen: Wurzel */
    lg_group("stg.trans");
    r = pOpen(path, (PU)0, SM_RW | SM_TR, (PU)0, 0L, PP(root));
    lg_hex("open", r);
    if (root) {
        bits("stat", root);
        lg_hex("neu", mk(root, "Verworfen", "weg"));
        lg_hex("setclass", M(root, 15)(root, (CP)cl1));
        REL(root);                              /* ohne Commit           */
    }
    r = pOpen(path, (PU)0, SM_RW | SM_TR, (PU)0, 0L, PP(root));
    if (root) {
        names("ohne.commit", root);
        bits("ohne.commit.stat", root);
        mk(root, "Eins", "eins");
        lg_hex("commit", M(root, 9)(root, 0L));
        mk(root, "Zwei", "zwei");
        r = M(root, 4)(root, (LPCSTR)"Eins", (void FAR *)0, SM_RW, 0L, PP(a));
        lg_hex("revert", M(root, 10)(root));
        names("nach.revert", root);
        if (a) {
            got = 0;
            lg_hex("strom.nach.revert", M(a, 3)(a, (void FAR *)t, 4L, (DWORD FAR *)&got));
            REL(a);
        }
        mk(root, "Drei", "drei");
        REL(root);
    }
    r = pOpen(path, (PU)0, SM_RD, (PU)0, 0L, PP(root));
    if (root) {
        names("am.ende", root);
        REL(root);
    }
    /* neue Datei im Transaktionsbetrieb, kein Commit */
    OpenFile(path2, &of, OF_DELETE);
    r = pCreate(path2, SM_CR | SM_TR, 0L, PP(root));
    lg_hex("neu.create", r);
    if (root) {
        mk(root, "Strom", "abc");
        REL(root);
        r = pOpen(path2, (PU)0, SM_RD, (PU)0, 0L, PP(root));
        lg_hex("neu.wieder", r);
        if (root) {
            names("neu.namen", root);
            REL(root);
        }
    }
    OpenFile(path2, &of, OF_DELETE);
    r = pCreate(path2, SM_CR | SM_TR, 0L, PP(root));
    if (root) {
        mk(root, "Strom", "abc");
        lg_hex("neu.commit", M(root, 9)(root, 0L));
        REL(root);
        r = pOpen(path2, (PU)0, SM_RD, (PU)0, 0L, PP(root));
        lg_hex("neu.commit.wieder", r);
        if (root) {
            names("neu.commit.namen", root);
            REL(root);
        }
    }

    /* Transaktionen: Unterspeicher in direkter Wurzel */
    lg_group("stg.utrans");
    r = pCreate(path2, SM_CR, 0L, PP(root));
    if (root) {
        r = M(root, 5)(root, (LPCSTR)"U", SM_CR | SM_TR, 0L, 0L, PP(sub));
        lg_hex("create", r);
        if (sub) {
            mk(sub, "A", "a");
            REL(sub);                           /* ohne Commit           */
        }
        r = M(root, 6)(root, (LPCSTR)"U", (PU)0, SM_RW | SM_TR, (PU)0, 0L, PP(sub));
        lg_hex("open", r);
        if (sub) {
            names("ohne.commit", sub);
            mk(sub, "B", "b");
            lg_hex("commit", M(sub, 9)(sub, 0L));
            mk(sub, "C", "c");
            lg_hex("revert", M(sub, 10)(sub));
            names("revert.namen", sub);
            mk(sub, "D", "d");
            REL(sub);
        }
        r = M(root, 6)(root, (LPCSTR)"U", (PU)0, SM_RD, (PU)0, 0L, PP(sub));
        if (sub) {
            names("am.ende", sub);
            REL(sub);
        }
        REL(root);
    }

    /* CopyTo */
    lg_group("stg.copy");
    r = pCreate(path, SM_CR, 0L, PP(root));
    if (!root)
        return;
    mk(root, "S1", "eins");
    mk(root, "S2", "zwei");
    M(root, 15)(root, (CP)cl1);
    M(root, 16)(root, 0x12L, 0xFFL);
    M(root, 5)(root, (LPCSTR)"U1", SM_CR, 0L, 0L, PP(sub));
    if (sub) {
        mk(sub, "K1", "neu");
        REL(sub);
    }
    r = pCreate(path2, SM_CR, 0L, PP(dst));
    lg_hex("dst", r);
    if (dst) {
        mk(dst, "S1", "vorher");
        mk(dst, "Eigen", "bleibt");
        M(dst, 5)(dst, (LPCSTR)"U1", SM_CR, 0L, 0L, PP(sub));
        if (sub) {
            mk(sub, "K0", "alt");
            REL(sub);
        }
        lg_hex("alles", M(root, 7)(root, 0L, (void FAR *)0, (void FAR *)0, dst));
        names("alles.namen", dst);
        bits("alles.stat", dst);
        show("alles.s1", dst, "S1");
        M(dst, 6)(dst, (LPCSTR)"U1", (PU)0, SM_RD, (PU)0, 0L, PP(sub));
        if (sub) {
            names("alles.u1", sub);
            REL(sub);
        }
        REL(dst);
    }
    pCreate(path2, SM_CR, 0L, PP(dst));
    if (dst) {
        for (r = 0; r < 16; r++)
            ex[(WORD)r] = ((const BYTE FAR *)mkiid(0x0C))[(WORD)r];     /* IID_IStream */
        lg_hex("ohnestrom", M(root, 7)(root, 1L, (void FAR *)ex, (void FAR *)0, dst));
        names("ohnestrom.namen", dst);
        REL(dst);
    }
    pCreate(path2, SM_CR, 0L, PP(dst));
    if (dst) {
        for (r = 0; r < 16; r++)
            ex[(WORD)r] = ((const BYTE FAR *)mkiid(0x0B))[(WORD)r];     /* IID_IStorage */
        lg_hex("ohnespeicher", M(root, 7)(root, 1L, (void FAR *)ex, (void FAR *)0, dst));
        names("ohnespeicher.namen", dst);
        REL(dst);
    }
    pCreate(path2, SM_CR, 0L, PP(dst));
    if (dst) {
        snb[0] = "S2";
        snb[1] = "U1";
        snb[2] = 0;
        lg_hex("snb", M(root, 7)(root, 0L, (void FAR *)0, (void FAR *)snb, dst));
        names("snb.namen", dst);
        REL(dst);
    }
    pCreate(path2, SM_CR, 0L, PP(dst));
    if (dst) {
        lg_hex("move.kopie", M(root, 8)(root, (LPCSTR)"S1", dst, (LPCSTR)"M1", 1L));
        lg_hex("move", M(root, 8)(root, (LPCSTR)"S2", dst, (LPCSTR)"M2", 0L));
        lg_hex("move.nochmal", M(root, 8)(root, (LPCSTR)"S1", dst, (LPCSTR)"M2", 1L));
        lg_hex("move.speicher", M(root, 8)(root, (LPCSTR)"U1", dst, (LPCSTR)"U1", 1L));
        lg_hex("move.fehlt", M(root, 8)(root, (LPCSTR)"S9", dst, (LPCSTR)"M9", 1L));
        names("move.quelle", root);
        names("move.ziel", dst);
        show("move.m2", dst, "M2");
        REL(dst);
    }
    lg_hex("inssich", M(root, 7)(root, 0L, (void FAR *)0, (void FAR *)0, root));
    REL(root);

    /* Speicherstroeme: Clone teilt Inhalt und Groesse */
    lg_group("stg.clone");
    r = pStmHG(0, TRUE, PP(a));
    if (a) {
        M(a, 4)(a, (CP)"0123456789", 10L, (DWORD FAR *)&got);
        lg_hex("clone", M(a, 13)(a, PP(x)));
        if (x) {
            M(x, 5)(x, 0L, 0L, 1L, (DWORD FAR *)pos);
            lg_num("lage", pos[0]);
            M(a, 6)(a, 2000L, 0L);
            M(a, 5)(a, 1990L, 0L, 0L, (DWORD FAR *)pos);
            M(a, 4)(a, (CP)"ABCDEFGHIJKL", 12L, (DWORD FAR *)&got);
            M(x, 5)(x, 0L, 0L, 2L, (DWORD FAR *)pos);
            lg_num("ende", pos[0]);
            M(x, 5)(x, -4L, -1L, 2L, (DWORD FAR *)pos);
            zap(t, sizeof(t));
            got = 0;
            M(x, 3)(x, (void FAR *)t, 20L, (DWORD FAR *)&got);
            lg_str("rest", t);
        }
        REL(a);
        if (x) {                                /* Original weg          */
            M(x, 5)(x, 0L, 0L, 0L, (DWORD FAR *)pos);
            zap(t, sizeof(t));
            got = 0;
            lg_hex("nachrelease", M(x, 3)(x, (void FAR *)t, 10L, (DWORD FAR *)&got));
            lg_str("nachrelease.text", t);
            REL(x);
        }
    }
}

/* ================= Teil 2: STGMEDIUM, OleDuplicateData =================== */
static WORD ob_refs, ob_rel;
static DWORD METH ob_qi(PU t, CP r, PU FAR *pv) { (void)r; *pv = t; ob_refs++; return 0; }
static DWORD METH ob_add(PU t) { (void)t; return ++ob_refs; }
static DWORD METH ob_release(PU t) { (void)t; ob_rel++; return --ob_refs; }
static const MF vt_ob[] = { (MF)ob_qi, (MF)ob_add, (MF)ob_release };
static const void FAR *ob = vt_ob;

static DWORD refs_of(PU o) { M(o, 1)(o); return M(o, 2)(o); }
static void smed(DWORD ty, DWORD h, PU rel)
{
    zap(med, sizeof(med));
    *(DWORD *)med = ty;
    *(DWORD *)(med + 4) = h;
    *(PU *)(med + 8) = rel;
}
static HMETAFILE mfile(void)
{
    HDC d = CreateMetaFile(0);
    SetMapMode(d, MM_ANISOTROPIC);
    SetWindowExt(d, 100, 100);
    PatBlt(d, 0, 0, 50, 100, BLACKNESS);
    return CloseMetaFile(d);
}
static HGLOBAL mfpict(HMETAFILE m)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, 8);
    WORD FAR *p = (WORD FAR *)GlobalLock(h);
    p[0] = MM_ANISOTROPIC;
    p[1] = 2540;
    p[2] = 1270;
    p[3] = m;
    GlobalUnlock(h);
    return h;
}
static HBITMAP bmap(void)
{
    HDC sdc = GetDC(0), m = CreateCompatibleDC(sdc);
    HBITMAP b = CreateCompatibleBitmap(sdc, 40, 20), o = SelectObject(m, b);
    PatBlt(m, 0, 0, 40, 20, WHITENESS);
    PatBlt(m, 0, 0, 10, 20, BLACKNESS);
    SelectObject(m, o);
    DeleteDC(m);
    ReleaseDC(0, sdc);
    return b;
}
static void teil2(void)
{
    T_DUP pDup = (T_DUP)GetProcAddress(ho, "OleDuplicateData");
    HGLOBAL h, h2;
    HBITMAP b, b2;
    HMETAFILE m, m2;
    PU stm = 0, stg = 0;
    LPSTR p;
    OFSTRUCT of;
    BITMAP bi;
    int f;

    lg_group("med");
    h = GlobalAlloc(GMEM_MOVEABLE, 100);
    smed(1, h, 0);
    pRSM(med);
    lg_yes("hglobal.weg", GlobalSize(h) == 0);
    lg_num("hglobal.tymed", *(DWORD *)med);
    h = GlobalAlloc(GMEM_MOVEABLE, 100);
    ob_refs = 1; ob_rel = 0;
    smed(1, h, (PU)&ob);
    pRSM(med);
    lg_yes("hglobal.unk.bleibt", GlobalSize(h) != 0);
    lg_num("hglobal.unk.release", ob_rel);
    if (GlobalSize(h))
        GlobalFree(h);
    b = bmap();
    smed(16, b, 0);
    pRSM(med);
    lg_yes("gdi.weg", !IsGDIObject(b));
    b = bmap();
    ob_rel = 0;
    smed(16, b, (PU)&ob);
    pRSM(med);
    lg_yes("gdi.unk.bleibt", IsGDIObject(b));
    lg_num("gdi.unk.release", ob_rel);
    if (IsGDIObject(b))
        DeleteObject(b);
    m = mfile();
    h = mfpict(m);
    smed(32, h, 0);
    pRSM(med);
    lg_yes("mf.weg", GlobalSize(h) == 0);
    lg_yes("mf.meta.weg", GlobalSize(m) == 0);
    /* Datei: Name aus dem Vorrat (IMalloc) */
    for (f = 0; f < 2; f++) {
        HFILE fh;
        lg_dir(path, "OL2.TMP");
        fh = _lcreat(path, 0);
        _lwrite(fh, "x", 1);
        _lclose(fh);
        p = (LPSTR)M(mal, 3)(mal, 144L);
        lstrcpy(p, path);
        ob_rel = 0;
        smed(2, (DWORD)p, f ? (PU)&ob : 0);
        pRSM(med);
        lg_yes(f ? "datei.unk.weg" : "datei.weg", OpenFile(path, &of, OF_EXIST) == HFILE_ERROR);
        lg_num(f ? "datei.unk.release" : "datei.release", ob_rel);
        OpenFile(path, &of, OF_DELETE);
    }
    pStmHG(0, TRUE, PP(stm));
    M(stm, 1)(stm);
    ob_rel = 0;
    smed(4, (DWORD)stm, 0);
    pRSM(med);
    lg_num("strom.refs", refs_of(stm));
    M(stm, 1)(stm);
    smed(4, (DWORD)stm, (PU)&ob);
    pRSM(med);
    lg_num("strom.unk.refs", refs_of(stm));
    lg_num("strom.unk.release", ob_rel);

    lg_group("dup");
    h = GlobalAlloc(GMEM_MOVEABLE, 10);
    p = GlobalLock(h);
    lstrcpy(p, "Inhalt");
    GlobalUnlock(h);
    h2 = pDup(h, CF_TEXT, 0);
    lg_yes("text", h2 != 0 && h2 != h);
    if (h2) {
        lg_str("text.inhalt", GlobalLock(h2));
        GlobalUnlock(h2);
        lg_hex("text.flags", GlobalFlags(h2));
        GlobalFree(h2);
    }
    h2 = pDup(h, CF_TEXT, GMEM_MOVEABLE | GMEM_SHARE);
    lg_hex("text.flags2", h2 ? GlobalFlags(h2) : 0xFFFFUL);
    if (h2)
        GlobalFree(h2);
    GlobalFree(h);
    b = bmap();
    b2 = pDup(b, CF_BITMAP, 0);
    lg_yes("bitmap", b2 != 0 && b2 != b);
    if (b2) {
        zap(&bi, sizeof(bi));
        GetObject(b2, sizeof(bi), &bi);
        lg_num("bitmap.breite", bi.bmWidth);
        lg_num("bitmap.hoehe", bi.bmHeight);
        DeleteObject(b2);
    }
    DeleteObject(b);
    {
        LOGPALETTE lp;
        HPALETTE q, q2;
        lp.palVersion = 0x300;
        lp.palNumEntries = 1;
        *(DWORD *)&lp.palPalEntry[0] = 0x00332211UL;
        q = CreatePalette(&lp);
        q2 = pDup(q, CF_PALETTE, 0);
        lg_yes("palette", q2 != 0 && q2 != q);
        if (q2) {
            PALETTEENTRY e;
            lg_num("palette.anzahl", GetPaletteEntries(q2, 0, 1, &e));
            lg_hex("palette.wert", *(DWORD *)&e);
            DeleteObject(q2);
        }
        DeleteObject(q);
    }
    m = mfile();
    h = mfpict(m);
    h2 = pDup(h, CF_METAFILEPICT, 0);
    lg_yes("mf", h2 != 0 && h2 != h);
    if (h2) {
        WORD FAR *w = (WORD FAR *)GlobalLock(h2);
        m2 = w[3];
        lg_num("mf.breite", w[1]);
        lg_yes("mf.eigene", m2 != m);
        GlobalUnlock(h2);
        GlobalFree(h2);
        if (m2 && m2 != m)
            DeleteMetaFile(m2);
    }
    DeleteMetaFile(m);
    GlobalFree(h);
    (void)stg;
    REL(stm);
}

/* ================= Teil 3: Datenspeicher (CreateDataCache) =============== */
static struct { const void FAR *vt; WORD refs; } snk;
static WORD n_data, n_view, n_close;
static DWORD last_ty, last_asp;
static WORD last_cf;
static DWORD METH sk_qi(PU t, CP r, PU FAR *pv)
{
    const BYTE FAR *q = (const BYTE FAR *)r;
    if (q[1] == 0 && q[0] == 0 || q[1] == 1 && q[0] == 0x0F) {
        *pv = t;
        snk.refs++;
        return 0;
    }
    *pv = 0;
    return 0x80000004UL;
}
static DWORD METH sk_add(PU t) { (void)t; return ++snk.refs; }
static DWORD METH sk_rel(PU t) { (void)t; return --snk.refs; }
static DWORD METH sk_data(PU t, WORD FAR *fe, DWORD FAR *md)
{
    (void)t;
    n_data++;
    last_cf = fe ? fe[0] : 0;
    last_ty = md ? md[0] : 0xFFFFUL;
    return 0;
}
static DWORD METH sk_view(PU t, DWORD asp, long li) { (void)t; (void)li; n_view++; last_asp = asp; return 0; }
static DWORD METH sk_none(PU t) { (void)t; return 0; }
static DWORD METH sk_close(PU t) { (void)t; n_close++; return 0; }
static const MF vt_sink[] = { (MF)sk_qi, (MF)sk_add, (MF)sk_rel, (MF)sk_data, (MF)sk_view,
                              (MF)sk_none, (MF)sk_none, (MF)sk_close };
static WORD fe[9];
static void mkfe(WORD cf, WORD asp, WORD ty)
{
    fe[0] = cf;
    fe[1] = fe[2] = 0;
    fe[3] = asp; fe[4] = 0;
    fe[5] = fe[6] = 0xFFFF;
    fe[7] = ty; fe[8] = 0;
}
static HGLOBAL gtext(LPCSTR t)
{
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, lstrlen(t) + 1);
    lstrcpy(GlobalLock(h), t);
    GlobalUnlock(h);
    return h;
}
/* zeichnet mit Aspekt asp in 200x100, Farbe links/rechts */
static void vdraw(LPCSTR k, PU vo, DWORD asp)
{
    HDC sdc = GetDC(0), d = CreateCompatibleDC(sdc);
    HBITMAP bm = CreateCompatibleBitmap(sdc, 200, 100), o = SelectObject(d, bm);
    long rl[4];
    DWORD r;
    PatBlt(d, 0, 0, 200, 100, WHITENESS);
    rl[0] = rl[1] = 0;
    rl[2] = 200;
    rl[3] = 100;
    r = M(vo, 3)(vo, asp, -1L, (void FAR *)0, (void FAR *)0, (HDC)0, d, (void FAR *)rl,
                 (void FAR *)0, (void FAR *)0, 0L);
    wsprintf(lg_buf, "%08lX links %06lX rechts %06lX", r, GetPixel(d, 50, 50), GetPixel(d, 150, 50));
    lg_raw(k, lg_buf);
    SelectObject(d, o);
    DeleteObject(bm);
    DeleteDC(d);
    ReleaseDC(0, sdc);
}
static void ecache(LPCSTR k, PU ca)
{
    PU en = 0;
    DWORD r, got;
    BYTE e[32];
    char o[300], t[60];
    int n = 0;
    r = M(ca, 5)(ca, PP(en));
    if (r || !en) {
        lg_hex(k, r);
        return;
    }
    o[0] = 0;
    for (;;) {
        zap(e, sizeof(e));
        got = 0;
        if (M(en, 3)(en, 1L, (void FAR *)e, (DWORD FAR *)&got) || got != 1 || n++ > 5)
            break;
        wsprintf(t, "[%u asp %ld ty %ld advf %lX con %s] ", *(WORD *)e, *(DWORD *)(e + 6),
                 *(DWORD *)(e + 14), *(DWORD *)(e + 18), *(DWORD *)(e + 26) ? (LPSTR)"ja" : (LPSTR)"0");
        lstrcat(o, t);
    }
    REL(en);
    lg_str(k, o);
}
static void teil3(void)
{
    T_CDC pCDC = (T_CDC)GetProcAddress(ho, "CreateDataCache");
    PU un = 0, ca = 0, dt = 0, vo = 0, ps = 0, stg = 0, x = 0;
    DWORD r, c1 = 0, c2 = 0, c3 = 0, av, as;
    LPSTR p;
    int i;

    lg_group("cache");
    snk.vt = vt_sink;
    snk.refs = 1;
    r = pCDC((PU)0, (CP)cl1, (CP)mkiid(0), PP(un));
    lg_hex("create", r);
    if (!un)
        return;
    lg_hex("qi.cache", M(un, 0)(un, (CP)mkiid(0x11E), PP(ca)));
    lg_hex("qi.data", M(un, 0)(un, (CP)mkiid(0x10E), PP(dt)));
    lg_hex("qi.view", M(un, 0)(un, (CP)mkiid(0x10D), PP(vo)));
    lg_hex("qi.pstg", M(un, 0)(un, (CP)mkiid(0x10A), PP(ps)));
    lg_hex("qi.cache2", M(un, 0)(un, (CP)mkiid(0x128), PP(x)));
    REL(x);
    if (!ca || !vo || !ps)
        return;
    lg_dir(path, "OL2C.STG");
    pCreate(path, SM_CR, 0L, PP(stg));
    lg_hex("initnew", M(ps, 5)(ps, stg));
    vdraw("leer.draw", vo, 1);
    mkfe(CF_METAFILEPICT, 1, 32);
    lg_hex("mf.cache", M(ca, 3)(ca, (void FAR *)fe, 2L, (DWORD FAR *)&c1));
    lg_yes("mf.conn", c1 != 0);
    r = M(ca, 3)(ca, (void FAR *)fe, 2L, (DWORD FAR *)&c2);
    lg_hex("mf.nochmal", r);
    lg_yes("mf.nochmal.gleich", c1 == c2);
    mkfe(CF_METAFILEPICT, 4, 32);
    lg_hex("icon.cache", M(ca, 3)(ca, (void FAR *)fe, 1L, (DWORD FAR *)&c2));
    lg_yes("icon.conn", c2 != 0 && c2 != c1);
    mkfe(CF_TEXT, 1, 1);
    lg_hex("text.cache", M(ca, 3)(ca, (void FAR *)fe, 0L, (DWORD FAR *)&c3));
    ecache("enum", ca);
    lg_hex("dirty.vor", M(ps, 4)(ps));
    lg_hex("setadvise", M(vo, 7)(vo, 1L, 2L, (PU)&snk));    /* PRIMEFIRST */
    lg_num("prime.view", n_view);
    av = as = 0x99;
    x = 0;
    lg_hex("getadvise", M(vo, 8)(vo, (DWORD FAR *)&as, (DWORD FAR *)&av, PP(x)));
    lg_hex("getadvise.aspekt", as);
    lg_hex("getadvise.advf", av);
    lg_yes("getadvise.senke", x == (PU)&snk);
    REL(x);
    n_view = 0;
    /* Inhalt links schwarz, Symbol ganz schwarz */
    mkfe(CF_METAFILEPICT, 1, 32);
    smed(32, mfpict(mfile()), 0);
    lg_hex("mf.setdata", M(ca, 7)(ca, (void FAR *)fe, (void FAR *)med, (BOOL)TRUE));
    lg_num("mf.view", n_view);
    {
        HDC d = CreateMetaFile(0);
        SetMapMode(d, MM_ANISOTROPIC);
        SetWindowExt(d, 10, 10);
        PatBlt(d, 0, 0, 10, 10, BLACKNESS);
        mkfe(CF_METAFILEPICT, 4, 32);
        smed(32, mfpict(CloseMetaFile(d)), 0);
        lg_hex("icon.setdata", M(ca, 7)(ca, (void FAR *)fe, (void FAR *)med, (BOOL)TRUE));
    }
    lg_num("icon.view", n_view);
    vdraw("inhalt.draw", vo, 1);
    vdraw("icon.draw", vo, 4);
    vdraw("thumb.draw", vo, 2);
    mkfe(CF_TEXT, 1, 1);
    smed(1, gtext("Text im Speicher"), 0);
    lg_hex("text.setdata", M(ca, 7)(ca, (void FAR *)fe, (void FAR *)med, (BOOL)TRUE));
    mkfe(CF_DIB, 1, 1);
    smed(1, GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, 60), 0);
    r = M(ca, 7)(ca, (void FAR *)fe, (void FAR *)med, (BOOL)TRUE);
    lg_hex("dib.setdata.ohne", r);
    if (r)
        GlobalFree((HGLOBAL)*(WORD *)(med + 4));
    lg_hex("dirty.nach", M(ps, 4)(ps));
    mkfe(CF_METAFILEPICT, 1, 32);
    lg_hex("query.mf", M(dt, 5)(dt, (void FAR *)fe));
    mkfe(CF_METAFILEPICT, 4, 32);
    lg_hex("query.icon", M(dt, 5)(dt, (void FAR *)fe));
    mkfe(CF_BITMAP, 1, 16);
    lg_hex("query.bitmap", M(dt, 5)(dt, (void FAR *)fe));
    lg_hex("getdata.bitmap", M(dt, 3)(dt, (void FAR *)fe, (void FAR *)med));
    mkfe(CF_TEXT, 1, 1);
    r = M(dt, 3)(dt, (void FAR *)fe, (void FAR *)med);
    lg_hex("getdata.text", r);
    if (!r) {
        p = GlobalLock((HGLOBAL)*(WORD *)(med + 4));
        lg_str("getdata.text.wert", p ? p : (LPSTR)"(0)");
        GlobalUnlock((HGLOBAL)*(WORD *)(med + 4));
        pRSM(med);
    }
    lg_hex("save", M(ps, 7)(ps, stg, (BOOL)TRUE));
    lg_hex("savecompleted", M(ps, 8)(ps, (PU)0));
    names("save.namen", stg);
    lg_hex("dirty.gesichert", M(ps, 4)(ps));
    lg_hex("uncache.icon", M(ca, 4)(ca, c2));
    lg_hex("uncache.nochmal", M(ca, 4)(ca, c2));
    vdraw("uncache.draw", vo, 4);
    lg_hex("setadvise.weg", M(vo, 7)(vo, 0L, 0L, (PU)0));
    lg_num("senke.refs", snk.refs);
    REL(ps);
    REL(vo);
    REL(dt);
    REL(ca);
    REL(un);

    /* wieder laden */
    lg_group("cache.laden");
    pCDC((PU)0, (CP)cl1, (CP)mkiid(0), PP(un));
    if (un) {
        M(un, 0)(un, (CP)mkiid(0x11E), PP(ca));
        M(un, 0)(un, (CP)mkiid(0x10E), PP(dt));
        M(un, 0)(un, (CP)mkiid(0x10D), PP(vo));
        M(un, 0)(un, (CP)mkiid(0x10A), PP(ps));
        lg_hex("load", M(ps, 6)(ps, stg));
        ecache("enum", ca);
        vdraw("inhalt.draw", vo, 1);
        vdraw("icon.draw", vo, 4);
        mkfe(CF_TEXT, 1, 1);
        r = M(dt, 3)(dt, (void FAR *)fe, (void FAR *)med);
        lg_hex("getdata.text", r);
        if (!r)
            pRSM(med);
        REL(ps);
        REL(vo);
        REL(dt);
        REL(ca);
        REL(un);
    }
    REL(stg);

    /* grosses Metafile (ueber 64 KB Saetze) bleibt nach Speichern/Laden */
    lg_group("cache.gross");
    pCDC((PU)0, (CP)cl1, (CP)mkiid(0), PP(un));
    if (un) {
        HDC d;
        static BYTE dib[40 + 8 + 4 * 32];
        M(un, 0)(un, (CP)mkiid(0x11E), PP(ca));
        M(un, 0)(un, (CP)mkiid(0x10D), PP(vo));
        M(un, 0)(un, (CP)mkiid(0x10A), PP(ps));
        lg_dir(path, "OL2D.STG");
        pCreate(path, SM_CR, 0L, PP(stg));
        M(ps, 5)(ps, stg);
        mkfe(CF_METAFILEPICT, 1, 32);
        M(ca, 3)(ca, (void FAR *)fe, 0L, (DWORD FAR *)&c1);
        *(DWORD *)dib = 40;
        *(DWORD *)(dib + 4) = 32;
        *(DWORD *)(dib + 8) = 32;
        dib[12] = 1;
        dib[14] = 1;
        *(DWORD *)(dib + 44) = 0xFFFFFFUL;
        d = CreateMetaFile(0);
        SetMapMode(d, MM_ANISOTROPIC);
        SetWindowExt(d, 100, 100);
        for (i = 0; i < 400; i++)               /* je rund 200 Byte: 80 KB */
            StretchDIBits(d, 60, 0, 5, 5, 0, 0, 32, 32, dib + 48, (BITMAPINFO FAR *)dib, 0, SRCCOPY);
        PatBlt(d, 0, 0, 50, 100, BLACKNESS);
        smed(32, mfpict(CloseMetaFile(d)), 0);
        lg_hex("setdata", M(ca, 7)(ca, (void FAR *)fe, (void FAR *)med, (BOOL)TRUE));
        lg_hex("save", M(ps, 7)(ps, stg, (BOOL)TRUE));
        M(ps, 8)(ps, (PU)0);
        REL(ps);
        REL(vo);
        REL(ca);
        REL(un);
        pCDC((PU)0, (CP)cl1, (CP)mkiid(0), PP(un));
        M(un, 0)(un, (CP)mkiid(0x10D), PP(vo));
        M(un, 0)(un, (CP)mkiid(0x10A), PP(ps));
        lg_hex("load", M(ps, 6)(ps, stg));
        vdraw("draw", vo, 1);
        REL(ps);
        REL(vo);
        REL(un);
        REL(stg);
    }
}

/* ================= Teil 4: Benachrichtigungen ============================ */
static DWORD METH do_get(PU t, WORD FAR *f, DWORD FAR *md)
{
    (void)t;
    if (f[0] != CF_TEXT)
        return 0x80040064UL;
    md[0] = 1;
    md[1] = gtext("Daten");
    md[2] = 0;
    return 0;
}
static const MF vt_do[] = { (MF)ob_qi, (MF)ob_add, (MF)ob_release, (MF)do_get, (MF)sk_none, (MF)sk_none };
static const void FAR *dobj = vt_do;
static void teil4(void)
{
    T_PPU pCDA = (T_PPU)GetProcAddress(ho, "CreateDataAdviseHolder");
    T_PPU pCOA = (T_PPU)GetProcAddress(ho, "CreateOleAdviseHolder");
    PU h = 0, en = 0;
    DWORD c[4], r, got;
    BYTE sd[32];
    int i;
    static const DWORD fl[4] = { 0, 1, 2, 4 };  /* -, NODATA, PRIMEFIRST, ONLYONCE */

    lg_group("adv");
    snk.vt = vt_sink;
    snk.refs = 1;
    lg_hex("create", pCDA(PP(h)));
    if (!h)
        return;
    for (i = 0; i < 4; i++) {
        n_data = 0;
        last_ty = 0x77;
        mkfe(CF_TEXT, 1, 1);
        c[i] = 0;
        r = M(h, 3)(h, (PU)&dobj, (void FAR *)fe, fl[i], (PU)&snk, (DWORD FAR *)&c[i]);
        wsprintf(lg_buf, "%08lX conn %s meldungen %u art %lX", r, c[i] ? (LPSTR)"ja" : (LPSTR)"0",
                 n_data, last_ty);
        wsprintf(s, "advise%lX", fl[i]);
        lg_raw(s, lg_buf);
    }
    c[3] = 7;
    n_data = 0;
    r = M(h, 3)(h, (PU)&dobj, (void FAR *)fe, 6L, (PU)&snk, (DWORD FAR *)&c[3]);
    wsprintf(lg_buf, "%08lX conn %lX meldungen %u", r, c[3], n_data);
    lg_raw("advise6", lg_buf);
    n_data = 0;
    lg_hex("send", M(h, 6)(h, (PU)&dobj, 0L, 0L));
    lg_num("send.meldungen", n_data);
    n_data = 0;
    lg_hex("send2", M(h, 6)(h, (PU)&dobj, 0L, 0L));
    lg_num("send2.meldungen", n_data);
    M(h, 4)(h, c[1]);
    M(h, 4)(h, c[2]);
    n_data = 0;
    last_ty = 0x77;
    lg_hex("send.nodata", M(h, 6)(h, (PU)&dobj, 0L, 1L));
    lg_num("send.nodata.meldungen", n_data);
    lg_hex("send.nodata.art", last_ty);
    n_data = 0;
    last_ty = 0x77;
    lg_hex("send.stop", M(h, 6)(h, (PU)&dobj, 0L, 0x40L));
    lg_num("send.stop.meldungen", n_data);
    lg_hex("send.stop.art", last_ty);
    r = M(h, 5)(h, PP(en));
    lg_hex("enum", r);
    if (en) {
        i = 0;
        while (i < 9) {
            zap(sd, sizeof(sd));
            got = 0;
            if (M(en, 3)(en, 1L, (void FAR *)sd, (DWORD FAR *)&got) || got != 1)
                break;
            wsprintf(lg_buf, "cf %u advf %lX conn %s", *(WORD *)sd, *(DWORD *)(sd + 18),
                     *(DWORD *)(sd + 26) ? (LPSTR)"ja" : (LPSTR)"0");
            lg_raw("enum.wert", lg_buf);
            i++;
        }
        lg_num("enum.anzahl", i);
        REL(en);
    }
    lg_hex("unadvise", M(h, 4)(h, c[0]));
    lg_hex("unadvise.nochmal", M(h, 4)(h, c[0]));
    lg_hex("unadvise.fehlt", M(h, 4)(h, 99L));
    REL(h);
    lg_num("senke.refs", snk.refs);

    lg_group("oadv");
    lg_hex("create", pCOA(PP(h)));
    if (h) {
        lg_hex("advise", M(h, 3)(h, (PU)&snk, (DWORD FAR *)&c[0]));
        lg_hex("advise2", M(h, 3)(h, (PU)&snk, (DWORD FAR *)&c[1]));
        n_close = 0;
        lg_hex("close", M(h, 8)(h));
        lg_num("close.meldungen", n_close);
        en = 0;
        lg_hex("enum", M(h, 5)(h, PP(en)));
        lg_yes("enum.da", en != 0);
        REL(en);
        lg_hex("unadvise", M(h, 4)(h, c[0]));
        lg_hex("unadvise.nochmal", M(h, 4)(h, c[0]));
        REL(h);
    }
}

/* ================= Teil 5: Klassen, TreatAs, Konvertieren ================ */
#define CK1 "CLSID\\{414F2E31-5444-5345-9ABC-DEF011223366}"
#define CK2 "CLSID\\{414F2E31-5444-5345-9ABC-DEF011223377}"
static const BYTE k1[16] = { 0x31, 0x2E, 0x4F, 0x41, 0x44, 0x54, 0x45, 0x53,
                             0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x66 };
static const BYTE k2[16] = { 0x31, 0x2E, 0x4F, 0x41, 0x44, 0x54, 0x45, 0x53,
                             0x9A, 0xBC, 0xDE, 0xF0, 0x11, 0x22, 0x33, 0x77 };
static WORD n_ci;
static DWORD METH cf_ci(PU t, PU o, CP r, PU FAR *pv) { (void)t; (void)o; (void)r; n_ci++; *pv = (PU)&ob; ob_refs++; return 0; }
static const MF vt_cf[] = { (MF)ob_qi, (MF)ob_add, (MF)ob_release, (MF)cf_ci, (MF)sk_none };
static const void FAR *cfac = vt_cf;
static void teil5(void)
{
    T_RSV pSet = (T_RSV)GetProcAddress(hsh, "RegSetValue");
    T_RDK pDel = (T_RDK)GetProcAddress(hsh, "RegDeleteKey");
    T_CREG pReg = (T_CREG)GetProcAddress(hc, "CoRegisterClassObject");
    T_CREV pRev = (T_CREV)GetProcAddress(hc, "CoRevokeClassObject");
    T_CGCO pCO = (T_CGCO)GetProcAddress(hc, "CoGetClassObject");
    T_CCI pCI = (T_CCI)GetProcAddress(hc, "CoCreateInstance");
    T_2CP pTA = (T_2CP)GetProcAddress(hc, "CoTreatAsClass");
    T_PB pSC = (T_PB)GetProcAddress(ho, "SetConvertStg");
    T_PU pGC = (T_PU)GetProcAddress(ho, "GetConvertStg");
    PU x = 0, stg = 0;
    DWORD reg = 0, r;

    lg_group("klasse");
    ob_refs = 1;
    lg_hex("fehlt", pCO((CP)k2, 1L, (void FAR *)0, (CP)mkiid(0), PP(x)));
    lg_hex("register", pReg((CP)k2, (PU)&cfac, 1L, 1L, (DWORD FAR *)&reg));     /* INPROC, MULTIPLEUSE */
    r = pCO((CP)k2, 1L, (void FAR *)0, (CP)mkiid(0), PP(x));
    lg_hex("getclass", r);
    if (!r)
        REL(x);
    n_ci = 0;
    r = pCI((CP)k2, (PU)0, 1L, (CP)mkiid(0), PP(x));
    lg_hex("instanz", r);
    lg_num("instanz.ruf", n_ci);
    pSet(1L, CK1, 1L, "AT-DOS alt", 10L);
    pSet(1L, CK2, 1L, "AT-DOS neu", 10L);
    lg_hex("treatas.vor", pCI((CP)k1, (PU)0, 1L, (CP)mkiid(0), PP(x)));
    lg_hex("treatas", pTA((CP)k1, (CP)k2));
    n_ci = 0;
    r = pCI((CP)k1, (PU)0, 1L, (CP)mkiid(0), PP(x));
    lg_hex("treatas.instanz", r);
    lg_num("treatas.ruf", n_ci);
    r = pCO((CP)k1, 1L, (void FAR *)0, (CP)mkiid(0), PP(x));
    lg_hex("treatas.getclass", r);
    if (!r)
        REL(x);
    lg_hex("treatas.weg", pTA((CP)k1, (CP)k1));
    lg_hex("treatas.danach", pCI((CP)k1, (PU)0, 1L, (CP)mkiid(0), PP(x)));
    lg_hex("revoke", pRev(reg));
    lg_hex("revoke.danach", pCO((CP)k2, 1L, (void FAR *)0, (CP)mkiid(0), PP(x)));
    lg_hex("einmal.register", pReg((CP)k2, (PU)&cfac, 1L, 0L, (DWORD FAR *)&reg));  /* SINGLEUSE */
    r = pCO((CP)k2, 1L, (void FAR *)0, (CP)mkiid(0), PP(x));
    lg_hex("einmal.erstes", r);
    if (!r)
        REL(x);
    r = pCO((CP)k2, 1L, (void FAR *)0, (CP)mkiid(0), PP(x));
    lg_hex("einmal.zweites", r);
    if (!r)
        REL(x);
    lg_hex("einmal.revoke", pRev(reg));
    lg_hex("deinst", pDel(1L, CK1));
    pDel(1L, CK2);

    lg_group("convert");
    lg_dir(path, "OL2E.STG");
    pCreate(path, SM_CR, 0L, PP(stg));
    if (stg) {
        lg_hex("get.leer", pGC(stg));
        lg_hex("set", pSC(stg, TRUE));
        lg_hex("get", pGC(stg));
        names("namen", stg);
        lg_hex("weg", pSC(stg, FALSE));
        lg_hex("get.weg", pGC(stg));
        REL(stg);
    }
}

/* ================= Teil 6: Moniker, Bindekontext ========================= */
static PU bc;
static void dn(LPCSTR k, DWORD r, PU m)
{
    LPSTR p = 0;
    DWORD q;
    if (r || !m) {
        wsprintf(lg_buf, "%08lX%s", r, m ? (LPSTR)" (Objekt)" : (LPSTR)"");
        lg_raw(k, lg_buf);
        if (!m)
            return;
    }
    q = M(m, 20)(m, bc, (PU)0, (LPSTR FAR *)&p);
    if (q)
        wsprintf(lg_buf, "%08lX Name %08lX", r, q);
    else {
        wsprintf(lg_buf, "%08lX ", r);
        lstrcat(lg_buf, p ? p : (LPSTR)"(0)");
    }
    lg_str(k, lg_buf);
    mfree(p);
}
static PU fm(LPCSTR p) { PU m = 0; pFMK(p, PP(m)); return m; }
static PU im(LPCSTR p) { PU m = 0; pIMK("!", p, PP(m)); return m; }
static PU co(PU a, PU b)                        /* Verbund, a und b frei */
{
    PU m = 0;
    pComp(a, b, PP(m));
    REL(a);
    REL(b);
    return m;
}
static void prefix(LPCSTR k, PU a, PU b)
{
    PU p = 0;
    DWORD r = M(a, 18)(a, b, PP(p));
    wsprintf(s, "prefix.%s", k);
    dn(s, r, p);
    REL(p);
    r = M(a, 19)(a, b, PP(p));
    wsprintf(s, "relativ.%s", k);
    dn(s, r, p);
    REL(p);
    REL(a);
    REL(b);
}
static void compose(LPCSTR k, PU a, PU b, WORD only)
{
    PU p = 0;
    DWORD r = M(a, 11)(a, b, (BOOL)only, PP(p));
    wsprintf(s, "compose.%s", k);
    dn(s, r, p);
    REL(p);
    REL(a);
    REL(b);
}
static void inverse(LPCSTR k, PU a)
{
    PU p = 0, q = 0, e = 0;
    DWORD r = M(a, 17)(a, PP(p)), ty = 0, got = 0;
    int n = 0;
    wsprintf(s, "invers.%s", k);
    dn(s, r, p);
    if (p) {
        M(p, 22)(p, (DWORD FAR *)&ty);
        wsprintf(s, "invers.%s.art", k);
        lg_hex(s, ty);
        r = pComp(a, p, PP(q));
        wsprintf(s, "invers.%s.zusammen", k);
        dn(s, r, q);
        REL(q);
        (void)e; (void)got; (void)n;
    }
    REL(p);
    REL(a);
}
static void teil6(void)
{
    T_CBC pBC = (T_CBC)GetProcAddress(ho, "CreateBindCtx");
    T_PPU pAnti = (T_PPU)GetProcAddress(ho, "CreateAntiMoniker");
    T_REL pRel = (T_REL)GetProcAddress(ho, "MonikerRelativePathTo");
    T_COMP pCom = (T_COMP)GetProcAddress(ho, "MonikerCommonPrefixWith");
    PU a, b, m, e = 0, x = 0, y = 0;
    DWORD r, ty, sz[2], got, h1, h2;
    char t[12];
    int i, n;
    WORD bo[8];

    lg_group("mk");
    pBC(0L, PP(bc));
    dn("datei", 0L, m = fm("C:\\A\\B.TXT")); REL(m);
    dn("datei.rel", 0L, m = fm("..\\B.TXT")); REL(m);
    dn("datei.klein", 0L, m = fm("c:\\a\\b.txt")); REL(m);
    dn("eintrag", 0L, m = im("Teil")); REL(m);
    m = 0;
    r = pIMK((LPCSTR)"", "Teil", PP(m));
    dn("eintrag.leer", r, m); REL(m);
    compose("datei.eintrag", fm("C:\\A\\B.TXT"), im("Teil"), 0);
    compose("datei.eintrag.nur", fm("C:\\A\\B.TXT"), im("Teil"), 1);
    compose("eintrag.eintrag", im("X"), im("Y"), 0);
    compose("datei.datei", fm("C:\\A\\B.TXT"), fm("..\\C.TXT"), 0);
    compose("datei.datei.nur", fm("C:\\A\\B.TXT"), fm("..\\C.TXT"), 1);
    compose("datei.absolut", fm("C:\\A\\B.TXT"), fm("D:\\C.TXT"), 0);
    compose("datei.name", fm("C:\\A"), fm("C.TXT"), 0);
    a = 0; pAnti(PP(a));
    compose("eintrag.anti", im("X"), a, 0);
    a = 0; pAnti(PP(a));
    compose("eintrag.anti.nur", im("X"), a, 1);
    a = 0; pAnti(PP(a));
    compose("datei.anti", fm("C:\\A\\B.TXT"), a, 1);
    a = 0; pAnti(PP(a));
    compose("verbund.anti", co(fm("C:\\A\\B.TXT"), co(im("X"), im("Y"))), a, 0);
    a = b = 0; pAnti(PP(a)); pAnti(PP(b));
    a = co(a, b);                               /* zwei zusammen         */
    dn("anti2", 0L, a);
    compose("verbund.anti2", co(fm("C:\\A\\B.TXT"), co(im("X"), im("Y"))), a, 0);
    a = 0; pAnti(PP(a));
    compose("anti.eintrag", a, im("X"), 0);

    inverse("eintrag", im("X"));
    inverse("datei", fm("C:\\A\\B.TXT"));
    inverse("verbund", co(fm("C:\\A\\B.TXT"), im("X")));

    prefix("gleich", im("X"), im("X"));
    prefix("anders", im("X"), im("Y"));
    prefix("datei.gleich", fm("C:\\A\\B.TXT"), fm("C:\\A\\B.TXT"));
    prefix("datei.verz", fm("C:\\A\\B.TXT"), fm("C:\\A\\C.TXT"));
    prefix("datei.tief", fm("C:\\A\\B\\C.TXT"), fm("C:\\A\\D\\E.TXT"));
    prefix("datei.laufwerk", fm("C:\\A\\B.TXT"), fm("D:\\A\\B.TXT"));
    prefix("datei.kuerzer", fm("C:\\A"), fm("C:\\A\\B.TXT"));
    prefix("datei.laenger", fm("C:\\A\\B.TXT"), fm("C:\\A"));
    prefix("datei.halb", fm("C:\\AB\\X"), fm("C:\\AC\\X"));
    prefix("datei.eintrag", fm("C:\\A\\B.TXT"), im("X"));
    prefix("verbund", co(fm("C:\\A\\B.TXT"), im("X")), co(fm("C:\\A\\B.TXT"), im("Y")));
    prefix("verbund.gleich", co(fm("C:\\A\\B.TXT"), im("X")), co(fm("C:\\A\\B.TXT"), im("X")));
    prefix("verbund.datei", co(fm("C:\\A\\B.TXT"), im("X")), fm("C:\\A\\B.TXT"));
    prefix("datei.verbund", fm("C:\\A\\B.TXT"), co(fm("C:\\A\\B.TXT"), im("X")));
    prefix("verbund.anders", co(fm("C:\\A\\B.TXT"), im("X")), co(fm("C:\\A\\C.TXT"), im("X")));
    if (pRel && pCom) {
        a = fm("C:\\A\\B.TXT"); b = fm("C:\\A\\C.TXT"); m = 0;
        r = pRel(a, b, PP(m), TRUE);
        dn("fn.relativ", r, m); REL(m);
        r = pCom(a, b, PP(m));
        dn("fn.prefix", r, m); REL(m);
        REL(a); REL(b);
    }

    /* Gleichheit, Streuwert, Groesse */
    a = fm("C:\\A\\B.TXT"); b = fm("c:\\a\\b.txt");
    lg_hex("gleich.schreibweise", M(a, 13)(a, b));
    h1 = h2 = 0;
    M(a, 14)(a, (DWORD FAR *)&h1);
    M(b, 14)(b, (DWORD FAR *)&h2);
    lg_yes("hash.gleich", h1 == h2);
    REL(a); REL(b);
    a = im("Teil"); b = im("TEIL");
    lg_hex("gleich.eintrag", M(a, 13)(a, b));
    REL(a); REL(b);
    a = co(fm("C:\\A\\B.TXT"), im("X")); b = co(fm("C:\\A\\B.TXT"), im("X"));
    lg_hex("gleich.verbund", M(a, 13)(a, b));
    ty = 0;
    lg_hex("system", M(a, 22)(a, (DWORD FAR *)&ty));
    lg_hex("system.art", ty);
    /* GetSizeMax reicht fuer Save */
    sz[0] = 0;
    lg_hex("sizemax", M(a, 7)(a, (DWORD FAR *)sz));
    pStmHG(0, TRUE, PP(x));
    lg_hex("save", M(a, 6)(a, x, (BOOL)TRUE));
    got = sz[0];
    M(x, 5)(x, 0L, 0L, 1L, (DWORD FAR *)sz);
    lg_yes("sizemax.reicht", sz[0] <= got);
    REL(x);
    REL(a); REL(b);
    /* viele Teile: Aufzaehlung */
    m = fm("C:\\A\\B.TXT");
    for (i = 0; i < 12; i++) {
        wsprintf(t, "T%d", i);
        m = co(m, im(t));
    }
    dn("viele", 0L, m);
    if (m) {
        r = M(m, 12)(m, (BOOL)TRUE, PP(e));
        lg_hex("viele.enum", r);
        n = 0;
        if (e)
            while (n < 30) {
                x = 0;
                got = 0;
                if (M(e, 3)(e, 1L, PP(x), (DWORD FAR *)&got) || got != 1)
                    break;
                REL(x);
                n++;
            }
        lg_num("viele.anzahl", n);
        REL(e);
        r = M(m, 12)(m, (BOOL)FALSE, PP(e));
        x = 0;
        if (e && !M(e, 3)(e, 1L, PP(x), (DWORD FAR *)&got))
            dn("viele.letzter", 0L, x);
        REL(x);
        REL(e);
        REL(m);
    }

    /* Bindekontext */
    lg_group("bc");
    ob_refs = 1;
    lg_hex("param", M(bc, 9)(bc, (LPCSTR)"Eins", (PU)&ob));
    lg_num("param.refs", ob_refs);
    lg_hex("param.ersetzen", M(bc, 9)(bc, (LPCSTR)"Eins", (PU)&ob));
    lg_num("param.ersetzen.refs", ob_refs);
    y = 0;
    lg_hex("param.get", M(bc, 10)(bc, (LPCSTR)"Eins", PP(y)));
    lg_yes("param.get.gleich", y == (PU)&ob);
    if (y)
        ob_refs--;
    y = 0;
    lg_hex("param.get.klein", M(bc, 10)(bc, (LPCSTR)"eins", PP(y)));
    if (y)
        ob_refs--;
    lg_hex("param.fehlt", M(bc, 10)(bc, (LPCSTR)"Zwei", PP(y)));
    lg_hex("param.weg", M(bc, 12)(bc, (LPCSTR)"Eins"));
    lg_hex("param.weg.nochmal", M(bc, 12)(bc, (LPCSTR)"Eins"));
    lg_num("param.weg.refs", ob_refs);
    lg_hex("gebunden", M(bc, 3)(bc, (PU)&ob));
    lg_hex("gebunden2", M(bc, 3)(bc, (PU)&ob));
    lg_num("gebunden.refs", ob_refs);
    lg_hex("loesen", M(bc, 4)(bc, (PU)&ob));
    lg_num("loesen.refs", ob_refs);
    lg_hex("alle", M(bc, 5)(bc));
    lg_num("alle.refs", ob_refs);
    lg_hex("loesen.fehlt", M(bc, 4)(bc, (PU)&ob));
    zap(bo, sizeof(bo));
    bo[0] = 16;
    lg_hex("optionen", M(bc, 7)(bc, (void FAR *)bo));
    wsprintf(lg_buf, "%lu %lX %lX %lu", *(DWORD *)bo, *(DWORD *)(bo + 2), *(DWORD *)(bo + 4),
             *(DWORD *)(bo + 6));
    lg_raw("optionen.wert", lg_buf);
    REL(bc);
}

/* ================= Teil 7: Datum, Zeit, Zeichenketten ==================== */
static void teil7(void)
{
    T_VDFS pDS = (T_VDFS)GetProcAddress(hd, "VarDateFromStr");
    T_VT2D pT2D = (T_VT2D)GetProcAddress(hd, "VariantTimeToDosDateTime");
    T_VCT pCT = (T_VCT)GetProcAddress(hd, "VariantChangeType");
    T_VC pVC = (T_VC)GetProcAddress(hd, "VariantClear");
    T_SASL pSASL = (T_SASL)GetProcAddress(hd, "SysAllocStringLen");
    T_SSL pSSL = (T_SSL)GetProcAddress(hd, "SysStringLen");
    static const char *const ds[] = {
        "15.12.1994", "1994-12-15", "94-12-15", "1994 Dezember 15", "15 Dezember 1994",
        "Dezember 15 1994", "Dezember 15, 94", "15 Dez 94", "94 Dez 15", "1994 Dez 5", "5 Dez",
        "10:30 1.5.1994", "1.5.1994 10:30", "10:30:15 5.6.1994", "3 PM", "3:15 PM", "12:15 AM",
        "15:15 PM", "65537.1.1994", "1.65537.1994", "1.1.99999", "1.1.65600", "1.13.1994",
        "13.1.1994", "1.1.0", "1.1.29", "1.1.30", "1.1.100", "0.5.1994", "10:60", "24:00",
        "1.5", "1.5.94 3 PM", "10:30:15:20", "10:", "31.2.1994", "29.2.1996", "Mai 1994",
        "1/5/94", "1,5,94", "" };
    static const DWORD tm[][2] = {              /* {hoch, niedrig}       */
        { 0x40E10000UL, 0 },                    /* 34816: 26.4.1995      */
        { 0x40E1001FUL, 0xFFFFFF00UL },         /* 34816,99999..: Mitternacht */
        { 0x40E10010UL, 0 },                    /* 12:00                 */
        { 0x40E1001FUL, 0xFFF00000UL },
        { 0x40DC8480UL, 0 },                    /* 29202: 13.12.1979     */
        { 0x40F28540UL, 0 }, { 0, 0 }, { 0xC0000000UL, 0 } };
    DWORD d[2], r;
    WORD i, dd, dt;
    BYTE v[16], w[16];
    LPSTR p;

    lg_group("datum");
    for (i = 0; i < sizeof(ds) / sizeof(ds[0]); i++) {
        d[0] = d[1] = 0;
        r = pDS(ds[i], 0x0407L, 0L, d);
        wsprintf(s, "de.%s", (LPSTR)ds[i]);
        wsprintf(lg_buf, "%08lX %08lX%08lX", r, d[1], d[0]);
        lg_raw(s, lg_buf);
    }
    for (i = 0; i < sizeof(ds) / sizeof(ds[0]); i++) {
        d[0] = d[1] = 0;
        r = pDS(ds[i], 0x0409L, 0L, d);
        wsprintf(s, "en.%s", (LPSTR)ds[i]);
        wsprintf(lg_buf, "%08lX %08lX%08lX", r, d[1], d[0]);
        lg_raw(s, lg_buf);
    }
    lg_group("dosdatum");
    for (i = 0; i < sizeof(tm) / sizeof(tm[0]); i++) {
        dd = dt = 0x1111;
        r = pT2D(tm[i][0], tm[i][1], &dd, &dt);
        wsprintf(s, "%08lX", tm[i][0]);
        wsprintf(lg_buf, "%d %04X %04X", (int)r, dd, dt);
        lg_raw(s, lg_buf);
    }
    lg_group("bstr");
    p = pSASL("ab\0cd", 5);
    zap(v, 16);
    zap(w, 16);
    v[0] = 8;
    *(LPSTR *)(v + 8) = p;
    lg_hex("wandeln", pCT(w, v, 0, 8));
    p = *(LPSTR *)(w + 8);
    lg_num("wandeln.laenge", p ? pSSL(p) : 0xFFFFU);
    pVC(v);
    pVC(w);
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static void (*const teil[])(void) = { teil1, teil2, teil3, teil4, teil5, teil6, teil7 };
    T_PU pInit;
    T_VOID pUninit;
    T_MALLOC pGM;
    int nur = 0, i;
    (void)hp; (void)show;
    for (; *cmd; cmd++)
        if (*cmd == '/' && cmd[1] >= '1' && cmd[1] <= '7')
            nur = cmd[1] - '0';
    lg_open(hi, "R_OL2");
    hsh = LoadLibrary("SHELL.DLL");
    hc = LoadLibrary("COMPOBJ.DLL");
    ho = LoadLibrary("OLE2.DLL");
    hs = LoadLibrary("STORAGE.DLL");
    hd = LoadLibrary("OLE2DISP.DLL");
    lg_yes("dlls", hc >= 32 && ho >= 32 && hs >= 32 && hd >= 32);
    if (hc >= 32 && ho >= 32 && hs >= 32 && hd >= 32) {
        pInit = (T_PU)GetProcAddress(ho, "OleInitialize");
        pUninit = (T_VOID)GetProcAddress(ho, "OleUninitialize");
        pGM = (T_MALLOC)GetProcAddress(hc, "CoGetMalloc");
        pCreate = (T_CREATE)GetProcAddress(hs, "StgCreateDocfile");
        pOpen = (T_OPEN)GetProcAddress(hs, "StgOpenStorage");
        pStmHG = (T_HG)GetProcAddress(ho, "CreateStreamOnHGlobal");
        pRSM = (T_RSM)GetProcAddress(ho, "ReleaseStgMedium");
        pFMK = (T_FMK)GetProcAddress(ho, "CreateFileMoniker");
        pIMK = (T_IMK)GetProcAddress(ho, "CreateItemMoniker");
        pComp = (T_COMP)GetProcAddress(ho, "CreateGenericComposite");
        lg_yes("procs", pInit && pUninit && pGM && pCreate && pOpen && pStmHG && pRSM && pFMK && pIMK
               && pComp);
        lg_hex("init", pInit((PU)0));
        pGM(1L, PP(mal));
        for (i = 0; i < 7; i++)
            if (!nur || nur == i + 1)
                teil[i]();
        REL(mal);
        lg_group("");
        lg_note("uninit");
        pUninit();
    }
    lg_group("");
    lg_note("ende");
    lg_close();
    return 0;
}

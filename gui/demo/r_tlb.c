/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Win16-Test R_TLB.EXE (docs/WIN16-TEST.md): Typbibliotheken
 * aus TYPELIB.DLL. Laedt die Datei von der Befehlszeile mit LoadTypeLib
 * (GetProcAddress: unter Windows 3.1 die DLL von Microsoft, unter AT-DOS
 * die eingebaute) und schreibt Bibliothek, Typen, Funktionen, Variablen
 * und Namen ins Protokoll. Die Typbibliothek selbst kommt nicht mit (die
 * von Office sind nur Testdaten unter /tmp).
 */
#include "w16log.h"

#pragma disable_message(309)

typedef char FAR *BSTR;
typedef DWORD HR;
typedef HR (FAR PASCAL *T_LTL)(LPCSTR, void FAR * FAR *);
typedef DWORD (FAR PASCAL *T_HASH)(WORD, DWORD, LPCSTR);
typedef DWORD (FAR PASCAL *T_COINIT)(void FAR *);
typedef void (FAR PASCAL *T_SFS)(BSTR);
typedef HR (FAR __cdecl *T_N)(void FAR *);
typedef WORD (FAR __cdecl *T_CNT)(void FAR *);
typedef HR (FAR __cdecl *T_GTI)(void FAR *, WORD, void FAR * FAR *);
typedef HR (FAR __cdecl *T_GTT)(void FAR *, WORD, WORD FAR *);
typedef HR (FAR __cdecl *T_PP)(void FAR *, void FAR * FAR *);
typedef void (FAR __cdecl *T_REL)(void FAR *, void FAR *);
typedef HR (FAR __cdecl *T_LDOC)(void FAR *, short, BSTR FAR *, BSTR FAR *, DWORD FAR *,
                                 BSTR FAR *);
typedef HR (FAR __cdecl *T_TDOC)(void FAR *, long, BSTR FAR *, BSTR FAR *, DWORD FAR *,
                                 BSTR FAR *);
typedef HR (FAR __cdecl *T_IDX)(void FAR *, WORD, void FAR * FAR *);
typedef HR (FAR __cdecl *T_NAMES)(void FAR *, long, BSTR FAR *, WORD, WORD FAR *);
typedef HR (FAR __cdecl *T_RT)(void FAR *, WORD, DWORD FAR *);
typedef HR (FAR __cdecl *T_IF)(void FAR *, WORD, short FAR *);
typedef HR (FAR __cdecl *T_RTI)(void FAR *, DWORD, void FAR * FAR *);
typedef HR (FAR __cdecl *T_ISN)(void FAR *, LPSTR, DWORD, short FAR *);
typedef HR (FAR __cdecl *T_BIND)(void FAR *, LPSTR, DWORD, WORD, void FAR * FAR *, WORD FAR *,
                                 void FAR * FAR *);
typedef HR (FAR __cdecl *T_BT)(void FAR *, LPSTR, DWORD, void FAR * FAR *, void FAR * FAR *);
typedef HR (FAR __cdecl *T_IDS)(void FAR *, char FAR * FAR *, WORD, long FAR *);
typedef HR (FAR __cdecl *T_CTL)(void FAR *, void FAR * FAR *, WORD FAR *);
typedef HR (FAR __cdecl *T_FN)(void FAR *, LPSTR, DWORD, void FAR * FAR *, long FAR *,
                               WORD FAR *);
typedef HR (FAR __cdecl *T_DLE)(void FAR *, long, WORD, BSTR FAR *, BSTR FAR *, WORD FAR *);
typedef HR (FAR __cdecl *T_AOM)(void FAR *, long, WORD, void FAR * FAR *);
typedef HR (FAR PASCAL *T_QP)(const void FAR *, WORD, WORD, DWORD, BSTR FAR *);
typedef HR (FAR PASCAL *T_RTL)(void FAR *, LPCSTR, LPCSTR);
typedef HR (FAR PASCAL *T_LRT)(const void FAR *, WORD, WORD, DWORD, void FAR * FAR *);
#define VTF(o, k) (((void (FAR * FAR *)())*(void FAR * FAR *)(o))[k])

static T_SFS pSFS;
static char s[200];

static void lg_b(LPCSTR k, BSTR b)
{
    if (b) {
        lg_str(k, b);
        pSFS(b);
    } else
        lg_str(k, "(null)");
}
static void dump(LPCSTR k, const void FAR *p, int n)
{
    if (p)
        lg_bytes(k, (const BYTE FAR *)p, n);
    else
        lg_str(k, "(null)");
}
/* Speicherabzug mit Zeigern als 50 50 50 50: m = Bitmaske der Doppelworte
   (Bit i = Bytes 4i..4i+3 bzw. ab Versatz o[i]) */
static void dumpm(LPCSTR k, const void FAR *p, int n, const int *o, int no)
{
    BYTE t[80];
    int i;
    if (!p) {
        lg_str(k, "(null)");
        return;
    }
    for (i = 0; i < n && i < (int)sizeof(t); i++)
        t[i] = ((const BYTE FAR *)p)[i];
    for (i = 0; i < no; i++)
        if (o[i] >= 0)
            t[o[i]] = t[o[i] + 1] = t[o[i] + 2] = t[o[i] + 3] = 0x50;
    lg_bytes(k, t, n);
}
/* TYPEDESC (6 Byte: Zeiger/hreftype, vt) als Kette "vt>vt" */
static void lg_td(LPCSTR k, const BYTE FAR *td)
{
    char b[80];
    int n = 0, d;
    for (d = 0; d < 6 && td; d++) {
        WORD vt = *(const WORD FAR *)(td + 4);
        n += wsprintf(b + n, d ? ">%X" : "%X", vt);
        if (vt == 29) {                         /* VT_USERDEFINED: hreftype */
            n += wsprintf(b + n, ":%lX", *(const DWORD FAR *)td);
            break;
        }
        if (vt == 26 || vt == 27)               /* VT_PTR, VT_SAFEARRAY  */
            td = *(const BYTE FAR * FAR *)td;
        else if (vt == 28) {                    /* VT_CARRAY: ARRAYDESC  */
            const BYTE FAR *ad = *(const BYTE FAR * FAR *)td;
            WORD c = *(const WORD FAR *)(ad + 6), i;
            n += wsprintf(b + n, "[%u", c);
            for (i = 0; i < c && i < 4; i++)
                n += wsprintf(b + n, " %lu/%ld", *(const DWORD FAR *)(ad + 8 + 8 * i),
                              *(const long FAR *)(ad + 12 + 8 * i));
            n += wsprintf(b + n, "]");
            td = ad;                            /* tdescElem vorn        */
        } else
            break;
    }
    lg_raw(k, b);
}

/* Modulfunktion: GetDllEntry, AddressOfMember gegen GetProcAddress */
static void dll_tests(void FAR *ti, WORD f, BYTE FAR *fd)
{
    BSTR dl = 0, en = 0;
    WORD od = 0xEEEE;
    void FAR *pv = 0;
    long id = *(long FAR *)fd;
    WORD ik = *(WORD FAR *)(fd + 14);
    HR r = ((T_DLE)VTF(ti, 13))(ti, id, ik, &dl, &en, &od);
    wsprintf(s, "f%u.dll.rc", f);
    lg_hex(s, r);
    wsprintf(s, "f%u.dll", f);
    lg_b(s, dl);
    wsprintf(s, "f%u.dll.name", f);
    lg_b(s, en);
    wsprintf(s, "f%u.dll.ord", f);
    lg_hex(s, od);
    r = ((T_AOM)VTF(ti, 15))(ti, id, ik, &pv);
    wsprintf(s, "f%u.aom.rc", f);
    lg_hex(s, r);
    if (!r) {                                   /* Adresse selbst: Umgebung */
        wsprintf(s, "f%u.aom.da", f);           /* (VBA.DLL laedt in WfW ohne */
        lg_yes(s, pv != 0);                     /* Excel nicht vollstaendig)  */
    }
}
static void one_ti(void FAR *ti, WORD i)
{
    BYTE FAR *ta = 0;
    WORD f, v, nf, nv, ni;
    HR r;
    wsprintf(s, "ti%u", i);
    lg_group(s);
    r = ((T_PP)VTF(ti, 3))(ti, (void FAR * FAR *)&ta);
    lg_hex("attr.rc", r);
    if (r || !ta)
        return;
    {
        static const int o[] = { 32, 58, 64 };
        dumpm("attr", ta, 70, o, 3);
        lg_td("attr.alias", ta + 58);
    }
    nf = *(WORD FAR *)(ta + 42);
    nv = *(WORD FAR *)(ta + 44);
    ni = *(WORD FAR *)(ta + 46);
    for (f = 0; f < nf && f < 40; f++) {
        BYTE FAR *fd = 0;
        BSTR nm[8];
        WORD c = 0, j;
        wsprintf(s, "f%u.rc", f);
        r = ((T_IDX)VTF(ti, 5))(ti, f, (void FAR * FAR *)&fd);
        lg_hex(s, r);
        if (r || !fd)
            continue;
        {
            int o[3];
            o[0] = *(DWORD FAR *)(fd + 4) ? 4 : -1;
            o[1] = *(DWORD FAR *)(fd + 8) ? 8 : -1;
            o[2] = 26;
            wsprintf(s, "f%u", f);
            dumpm(s, fd, 40, o, 3);
            wsprintf(s, "f%u.ret", f);
            lg_td(s, fd + 26);
        }
        for (j = 0; j < *(short FAR *)(fd + 18) && j < 8; j++) {
            static const int o[] = { 0, 6 };
            BYTE FAR *pe = *(BYTE FAR * FAR *)(fd + 8) + 12 * j;
            int o2[2];
            o2[0] = o[0];
            o2[1] = *(DWORD FAR *)(pe + 6) ? o[1] : -1;
            wsprintf(s, "f%u.p%u", f, j);
            dumpm(s, pe, 12, o2, 2);
            wsprintf(s, "f%u.p%u.t", f, j);
            lg_td(s, pe);
        }
        r = ((T_NAMES)VTF(ti, 7))(ti, *(long FAR *)fd, nm, 8, &c);
        wsprintf(s, "f%u.names", f);
        lg_hex(s, r ? r : c);
        for (j = 0; !r && j < c; j++) {
            wsprintf(s, "f%u.n%u", f, j);
            lg_b(s, nm[j]);
        }
        {
            BSTR a = 0, b = 0;
            DWORD hc = 0xEEEEEEEEUL;
            wsprintf(s, "f%u.doc.rc", f);
            lg_hex(s, ((T_TDOC)VTF(ti, 12))(ti, *(long FAR *)fd, 0, &b, &hc, 0));
            wsprintf(s, "f%u.doc", f);
            lg_b(s, b);
            wsprintf(s, "f%u.hc", f);
            lg_hex(s, hc);
            (void)a;
        }
        if (*(WORD FAR *)(ta + 40) == 2 && f < 12)  /* Modul: DLL-Eintrag */
            dll_tests(ti, f, fd);
        ((T_REL)VTF(ti, 20))(ti, fd);
    }
    for (v = 0; v < nv && v < 40; v++) {
        BYTE FAR *vd = 0;
        wsprintf(s, "v%u.rc", v);
        r = ((T_IDX)VTF(ti, 6))(ti, v, (void FAR * FAR *)&vd);
        lg_hex(s, r);
        if (r || !vd)
            continue;
        {
            int o[3];
            o[0] = *(DWORD FAR *)(vd + 4) ? 4 : -1;
            o[1] = *(WORD FAR *)(vd + 26) == 2 ? 8 : -1;     /* VAR_CONST */
            o[2] = 12;
            wsprintf(s, "v%u", v);
            dumpm(s, vd, 28, o, 3);
            wsprintf(s, "v%u.t", v);
            lg_td(s, vd + 12);
            if (*(WORD FAR *)(vd + 26) == 2 && *(BYTE FAR * FAR *)(vd + 8)) {
                /* nur vt und Wert in seiner Groesse (Rest des VARIANT ist Muell) */
                const BYTE FAR *va = *(BYTE FAR * FAR *)(vd + 8);
                WORD vt = *(const WORD FAR *)va;
                wsprintf(s, "v%u.wert", v);
                if (vt == 8)
                    lg_b(s, *(BSTR FAR *)(va + 8));
                else {
                    BYTE t[10];
                    int n = (vt == 2 || vt == 11) ? 2 : (vt == 5 || vt == 6 || vt == 7) ? 8 : 4, i;
                    t[0] = va[0];
                    t[1] = va[1];
                    for (i = 0; i < n; i++)
                        t[2 + i] = va[8 + i];
                    lg_bytes(s, t, 2 + n);
                }
            }
        }
        {
            BSTR b = 0;
            DWORD hc = 0xEEEEEEEEUL;
            wsprintf(s, "v%u.doc.rc", v);
            lg_hex(s, ((T_TDOC)VTF(ti, 12))(ti, *(long FAR *)vd, 0, &b, &hc, 0));
            wsprintf(s, "v%u.doc", v);
            lg_b(s, b);
            wsprintf(s, "v%u.hc", v);
            lg_hex(s, hc);
        }
        ((T_REL)VTF(ti, 21))(ti, vd);
    }
    for (v = 0; v < ni; v++) {
        DWORD rt = 0xEEEEEEEEUL;
        short fl = -2;
        void FAR *t2 = 0;
        wsprintf(s, "impl%u.rc", v);
        lg_hex(s, ((T_RT)VTF(ti, 8))(ti, v, &rt));
        wsprintf(s, "impl%u.ref", v);
        lg_hex(s, rt);
        wsprintf(s, "impl%u.flags.rc", v);
        lg_hex(s, ((T_IF)VTF(ti, 9))(ti, v, &fl));
        wsprintf(s, "impl%u.flags", v);
        lg_hex(s, (WORD)fl);
        wsprintf(s, "impl%u.ti.rc", v);
        lg_hex(s, ((T_RTI)VTF(ti, 14))(ti, rt, &t2));
        if (t2) {
            BSTR n = 0;
            ((T_TDOC)VTF(t2, 12))(t2, -1, &n, 0, 0, 0);
            wsprintf(s, "impl%u.name", v);
            lg_b(s, n);
            ((T_N)VTF(t2, 2))(t2);
        }
    }
    ((T_REL)VTF(ti, 19))(ti, ta);
}

static T_HASH pH;
static DWORD lcid_lib;
/* Name eines ITypeInfo (GetDocumentation -1) */
static void lg_tiname(LPCSTR k, void FAR *ti)
{
    BSTR n = 0;
    if (!ti) {
        lg_str(k, "-");
        return;
    }
    ((T_TDOC)VTF(ti, 12))(ti, -1, &n, 0, 0, 0);
    lg_b(k, n);
}
/* ITypeComp::Bind: Art, Typ, Kennung des Gefundenen */
static void bind1(void FAR *tc, LPCSTR pre, LPSTR nm, WORD fl)
{
    void FAR *ti = 0;
    void FAR *bp = 0;
    WORD dk = 0xEEEE;
    HR r;
    r = ((T_BIND)VTF(tc, 3))(tc, nm, pH(0, lcid_lib, nm), fl, &ti, &dk, &bp);
    wsprintf(s, "%s.%s.rc", pre, nm);
    lg_hex(s, r);
    wsprintf(s, "%s.%s.dk", pre, nm);
    lg_hex(s, dk);
    wsprintf(s, "%s.%s.ti", pre, nm);
    lg_tiname(s, ti);
    if (!r && (dk == 1 || dk == 2) && bp && ti) {
        wsprintf(s, "%s.%s.id", pre, nm);
        lg_hex(s, *(DWORD FAR *)bp);
        ((T_REL)VTF(ti, dk == 1 ? 20 : 21))(ti, bp);
    } else if (!r && dk == 4) {                 /* Anwendungsobjekt: Beschreibung */
        wsprintf(s, "%s.%s.id", pre, nm);         /* des Mitglieds (nicht freigeben) */
        if (bp) {
            int o[3];
            lg_hex(s, *(DWORD FAR *)bp);
            o[0] = *(DWORD FAR *)((BYTE FAR *)bp + 4) ? 4 : -1;
            o[1] = *(DWORD FAR *)((BYTE FAR *)bp + 8) ? 8 : -1;
            o[2] = *(WORD FAR *)((BYTE FAR *)bp + 16) == 26 ? 12 : -1;
            wsprintf(s, "%s.%s.fd", pre, nm);   /* VARDESC ohne varkind  */
            dumpm(s, (BYTE FAR *)bp, 26, o, 3);
            wsprintf(s, "%s.%s.td", pre, nm);
            lg_td(s, (BYTE FAR *)bp + 12);
            wsprintf(s, "%s.%s.vk", pre, nm);
            lg_hex(s, *(WORD FAR *)((BYTE FAR *)bp + 26));
            if (ti) {                           /* Adresse der Variablen */
                WORD ik;
                void FAR *p1 = 0;
                for (ik = 1; ik <= 4; ik <<= 1) {
                    void FAR *pv = 0;
                    HR r3 = ((T_AOM)VTF(ti, 15))(ti, -2L, ik, &pv);
                    wsprintf(s, "%s.%s.aom%u.rc", pre, nm, ik);
                    lg_hex(s, r3);
                    if (!r3) {
                        wsprintf(s, "%s.%s.aom%u.platz", pre, nm, ik);
                        lg_yes(s, pv != 0);
                        wsprintf(s, "%s.%s.aom%u.wert", pre, nm, ik);
                        lg_yes(s, pv && *(void FAR * FAR *)pv);
                        if (ik == 1)
                            p1 = pv;
                        else {
                            wsprintf(s, "%s.%s.aom%u.gleich1", pre, nm, ik);
                            lg_yes(s, pv == p1);
                        }
                    }
                }
            }
            {                                   /* Typ hinter dem Zeiger */
                BYTE FAR *td = (BYTE FAR *)bp + 12;
                while (td && *(WORD FAR *)(td + 4) == 26)
                    td = *(BYTE FAR * FAR *)td;
                if (td && *(WORD FAR *)(td + 4) == 29 && ti) {
                    void FAR *r2 = 0;
                    wsprintf(s, "%s.%s.ref", pre, nm);
                    if (((T_RTI)VTF(ti, 14))(ti, *(DWORD FAR *)td, &r2) == 0 && r2) {
                        lg_tiname(s, r2);
                        ((T_N)VTF(r2, 2))(r2);
                    } else
                        lg_yes(s, 0);
                }
            }
        } else
            lg_yes(s, 0);
    } else if (!r && dk == 3 && bp) {
        wsprintf(s, "%s.%s.tc", pre, nm);
        lg_yes(s, 1);
        ((T_N)VTF(bp, 2))(bp);
    }
    if (ti)
        ((T_N)VTF(ti, 2))(ti);
}
/* Namen binden: Bibliothek, dann im ersten Typ, der BindType findet */
static void bind_tests(void FAR *tl)
{
    static char FAR *const nm[] = { "MsgBox", "asc", "vbOK", "Strings", "IUnknown", "GUID",
        "Data1", "Application", "Range", "xlAll", "Value", "QueryInterface", "Invoke",
        "Bereich", "Wert", "MeldungsDlg", "Anwendung", "nix", 0 };
    static char FAR *const ty[] = { "Strings", "IDispatch", "IUnknown", "Range", "Bereich", "_ExcelApplication", "Application", "nix", 0 };
    void FAR *tc = 0;
    WORD i;
    HR r;
    lg_group("bind");
    r = ((T_PP)VTF(tl, 8))(tl, &tc);
    lg_hex("libcomp.rc", r);
    if (r || !tc)
        return;
    for (i = 0; nm[i]; i++)
        bind1(tc, "lib", nm[i], 0);
    bind1(tc, "lib", "asc", 2);                 /* nur PROPERTYGET       */
    for (i = 0; ty[i]; i++) {
        void FAR *ti = 0, FAR *c2 = 0;
        r = ((T_BT)VTF(tc, 4))(tc, ty[i], pH(0, lcid_lib, ty[i]), &ti, &c2);
        wsprintf(s, "bt.%s.rc", (LPSTR)ty[i]);
        lg_hex(s, r);
        wsprintf(s, "bt.%s.ti", (LPSTR)ty[i]);
        lg_tiname(s, ti);
        wsprintf(s, "bt.%s.tc", (LPSTR)ty[i]);
        lg_yes(s, c2 != 0);
        if (c2)
            ((T_N)VTF(c2, 2))(c2);
        if (ti) {
            void FAR *tc2 = 0;
            WORD j;
            r = ((T_PP)VTF(ti, 4))(ti, &tc2);
            wsprintf(s, "bt.%s.comp.rc", (LPSTR)ty[i]);
            lg_hex(s, r);
            if (tc2) {
                char pre[24];
                wsprintf(pre, "ti.%s", (LPSTR)ty[i]);
                for (j = 0; nm[j]; j++)
                    bind1(tc2, pre, nm[j], 0);
                ((T_N)VTF(tc2, 2))(tc2);
            }
            {
                char FAR *a[2];
                long id[2];
                a[0] = "value";
                a[1] = "Index";
                id[0] = id[1] = 0x5555;
                wsprintf(s, "ids.%s.rc", (LPSTR)ty[i]);
                lg_hex(s, ((T_IDS)VTF(ti, 10))(ti, a, 2, id));
                wsprintf(s, "ids.%s", (LPSTR)ty[i]);
                lg_bytes(s, (BYTE FAR *)id, 8);
                a[0] = "queryinterface";
                id[0] = 0x5555;
                wsprintf(s, "ids2.%s.rc", (LPSTR)ty[i]);
                lg_hex(s, ((T_IDS)VTF(ti, 10))(ti, a, 1, id));
                wsprintf(s, "ids2.%s", (LPSTR)ty[i]);
                lg_hex(s, id[0]);
            }
            {
                void FAR *tl2 = 0;
                WORD ix = 0xEEEE;
                wsprintf(s, "ctl.%s.rc", (LPSTR)ty[i]);
                lg_hex(s, ((T_CTL)VTF(ti, 18))(ti, &tl2, &ix));
                wsprintf(s, "ctl.%s.ix", (LPSTR)ty[i]);
                lg_hex(s, ix);
                if (tl2)
                    ((T_N)VTF(tl2, 2))(tl2);
            }
            {
                BSTR a = 0, b = 0;
                DWORD hc = 0;
                BYTE FAR *fd = 0;
                if (!((T_IDX)VTF(ti, 5))(ti, 0, (void FAR * FAR *)&fd) && fd) {
                    wsprintf(s, "mdoc.%s.rc", (LPSTR)ty[i]);
                    lg_hex(s, ((T_TDOC)VTF(ti, 12))(ti, *(long FAR *)fd, &a, &b, &hc, 0));
                    wsprintf(s, "mdoc.%s.name", (LPSTR)ty[i]);
                    lg_b(s, a);
                    wsprintf(s, "mdoc.%s.doc", (LPSTR)ty[i]);
                    lg_b(s, b);
                    wsprintf(s, "mdoc.%s.hc", (LPSTR)ty[i]);
                    lg_hex(s, hc);
                    ((T_REL)VTF(ti, 20))(ti, fd);
                }
            }
            ((T_N)VTF(ti, 2))(ti);
        }
    }
    ((T_N)VTF(tc, 2))(tc);
    {
        void FAR *ta[4];
        long id[4];
        WORD c = 4, j;
        char b[20];
        lstrcpy(b, "value");
        r = ((T_FN)VTF(tl, 11))(tl, b, pH(0, lcid_lib, b), ta, id, &c);
        lg_hex("find.rc", r);
        lg_hex("find.n", c);
        lg_str("find.buf", b);
        for (j = 0; !r && j < c && j < 4; j++) {
            wsprintf(s, "find%u.id", j);
            lg_hex(s, id[j]);
            wsprintf(s, "find%u.ti", j);
            lg_tiname(s, ta[j]);
            ((T_N)VTF(ta[j], 2))(ta[j]);
        }
    }
}

int PASCAL WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    HINSTANCE ht, hd;
    T_LTL pLTL;
    void FAR *tl = 0;
    BYTE FAR *la = 0;
    WORD n, i;
    HR r;
    (void)hp; (void)show;
    SetErrorMode(0x8000);                       /* keine Meldung bei fehlender DLL */
    lg_open(hi, "R_TLB");
    {
        HINSTANCE hc = LoadLibrary("COMPOBJ.DLL");
        T_COINIT pCI = hc >= 32 ? (T_COINIT)GetProcAddress(hc, "CoInitialize") : 0;
        lg_hex("coinit", pCI ? pCI(0) : 0xFFFFFFFFUL);
    }
    hd = LoadLibrary("OLE2DISP.DLL");
    ht = LoadLibrary("TYPELIB.DLL");
    lg_yes("dlls", ht >= 32 && hd >= 32);
    if (ht < 32 || hd < 32) {
        lg_close();
        return 0;
    }
    pSFS = (T_SFS)GetProcAddress(hd, "SysFreeString");
    pLTL = (T_LTL)GetProcAddress(ht, "LoadTypeLib");
    pH = (T_HASH)GetProcAddress(ht, "LHashValOfNameSys");
    lg_hex("hash.a", pH(0, 0x409, "a"));
    lg_hex("hash.Excel", pH(0, 0x409, "Excel"));
    lg_hex("hash.excel", pH(0, 0x409, "excel"));
    lg_hex("hash.de", pH(0, 0x407, "Bl\xE4tter"));
    lg_hex("hash.w32", pH(1, 0x409, "Excel"));
    lg_hex("hash.wy", pH(0, 0x409, "Wy/x"));
    lg_hex("hash.9", pH(0, 9, "Excel"));
    lg_hex("hash.mac", pH(2, 0x409, "Excel"));
    {
        void FAR *t0 = 0;
        lg_hex("load.nix", pLTL("C:\\NIX.TLB", &t0));
        lg_hex("load.nix2", pLTL("NIX.TLB", &t0));
    }
    r = pLTL(cmd, &tl);
    lg_hex("load.rc", r);
    if (r || !tl) {
        lg_close();
        return 0;
    }
    {                                           /* zweites Laden: dasselbe Objekt? */
        void FAR *t2 = 0;
        HR r2 = pLTL(cmd, &t2);
        lg_hex("load2.rc", r2);
        lg_yes("load2.gleich", t2 == tl);
        if (t2)
            ((T_N)VTF(t2, 2))(t2);
    }
    n = ((T_CNT)VTF(tl, 3))(tl);
    lg_num("count", n);
    r = ((T_PP)VTF(tl, 7))(tl, (void FAR * FAR *)&la);
    lg_hex("libattr.rc", r);
    if (!r) {
        dump("libattr", la, 28);
        lcid_lib = *(DWORD FAR *)(la + 16);
        {   /* anmelden, dann ueber die Registrierung wiederfinden */
            T_QP pQP = (T_QP)GetProcAddress(ht, "QueryPathOfRegTypeLib");
            T_LRT pLRT = (T_LRT)GetProcAddress(ht, "LoadRegTypeLib");
            T_RTL pRTL = (T_RTL)GetProcAddress(ht, "RegisterTypeLib");
            BSTR b = 0;
            void FAR *t0 = 0;
            WORD maj = *(WORD FAR *)(la + 22), min = *(WORD FAR *)(la + 24);
            lg_hex("reg.rc", pRTL(tl, cmd, 0));
            lg_hex("qp.rc", pQP(la, maj, min, lcid_lib, &b));
            lg_yes("qp.pfad", b && !lstrcmpi(b, cmd));
            if (b)
                pSFS(b);
            lg_hex("lrt.rc", pLRT(la, maj, min, lcid_lib, &t0));
            if (t0) {
                WORD c2 = ((T_CNT)VTF(t0, 3))(t0);
                lg_hex("lrt.count", c2);
                ((T_N)VTF(t0, 2))(t0);
            }
            lg_hex("lrt2.rc", pLRT(la, maj + 1, min, lcid_lib, &t0));
        }
        ((T_REL)VTF(tl, 12))(tl, la);
    }
    {
        BSTR a = 0, b = 0, c = 0;
        DWORD hc = 0;
        r = ((T_LDOC)VTF(tl, 9))(tl, -1, &a, &b, &hc, &c);
        lg_hex("doc.rc", r);
        lg_b("doc.name", a); lg_b("doc.doc", b); lg_hex("doc.hc", hc); lg_b("doc.file", c);
    }
    for (i = 0; i < n; i = (i == 59 && n > 66) ? n - 6 : i + 1) {
        WORD k = 0xEEEE;
        BSTR a = 0, b = 0;
        DWORD hc = 0;
        void FAR *ti = 0;
        lg_group("");
        wsprintf(s, "t%u.kind.rc", i);
        lg_hex(s, ((T_GTT)VTF(tl, 5))(tl, i, &k));
        wsprintf(s, "t%u.kind", i);
        lg_hex(s, k);
        wsprintf(s, "t%u.doc.rc", i);
        lg_hex(s, ((T_LDOC)VTF(tl, 9))(tl, i, &a, &b, &hc, 0));
        wsprintf(s, "t%u.name", i);
        lg_b(s, a);
        wsprintf(s, "t%u.doc", i);
        lg_b(s, b);
        wsprintf(s, "t%u.hc", i);
        lg_hex(s, hc);
        wsprintf(s, "t%u.ti.rc", i);
        lg_hex(s, ((T_GTI)VTF(tl, 4))(tl, i, &ti));
        if (ti) {
            one_ti(ti, i);
            ((T_N)VTF(ti, 2))(ti);
        }
    }
    lg_group("");
    {
        short fnd = -1;
        char b[20];
        lstrcpy(b, "iunknown");
        lg_hex("isname.rc", ((T_ISN)VTF(tl, 10))(tl, b, 0, &fnd));
        lg_num("isname", fnd);
        lg_str("isname.buf", b);
        lstrcpy(b, "msgbox");
        lg_hex("isname2.rc", ((T_ISN)VTF(tl, 10))(tl, b, 0, &fnd));
        lg_num("isname2", fnd);
        lg_str("isname2.buf", b);
    }
    bind_tests(tl);
    lg_group("");
    lg_num("release", ((T_N)VTF(tl, 2))(tl));
    lg_close();
    return 0;
}

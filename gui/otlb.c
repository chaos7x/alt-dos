/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - TYPELIB.DLL eingebaut: Typbibliotheken von OLE 2.0 (16 Bit)
 * lesen. LoadTypeLib, LoadRegTypeLib, RegisterTypeLib,
 * QueryPathOfRegTypeLib, LHashValOfNameSys; ITypeLib, ITypeInfo und
 * ITypeComp ueber Bibliotheken im SLTG-Format (das schreibt MKTYPLIB 16
 * Bit; Office 4.x: STDOLE.TLB, VBAEN.OLB, XLEN50.OLB - die .OLB sind
 * NE-DLLs mit der Bibliothek als Ressource "TYPELIB"). Schreiben
 * (CreateTypeLib, ICreateTypeLib) nicht: das ruft kein Programm von
 * Office 4.3c.
 *
 * Verhalten und Strukturen wie Microsofts TYPELIB.DLL aus Office 4.3c in
 * WfW 3.11, gemessen mit gui/demo/r_tlb.c (16 Bit: TYPEATTR 70 Byte,
 * FUNCDESC 40, VARDESC 28, ELEMDESC 12 = TYPEDESC 6 + IDLDESC 6; Flags
 * der Typen nur bei Coclasses, optionale Parameter nur ueber cParamsOpt,
 * Verweise: hreftype 0 fuer den ersten, sonst 10000h + 4 * Nummer).
 * Aufbau von SLTG nach dem Lesen der Wine-Quellen (dlls/oleaut32/
 * typelib.c, nur gelesen, kein Code uebernommen) und eigenen Messungen.
 * Die Zeichentabelle fuer LHashValOfNameSys stammt aus Wine
 * (wine-20020228, dlls/oleaut32/hash.c, Lookup409, LGPL-2.1-or-later,
 * Copyright 1999 Corel Corporation, 2001 Jon Griffiths); sie gilt bei
 * Microsoft 16 Bit fuer alle Sprachen (gemessen 0407 und 0409).
 *
 * Jeder SLTG-Block liegt in einem eigenen Segment (alle unter 64 KB, die
 * Excel-Bibliothek hat 130 Bloecke); die Namenstabelle steht im Block der
 * Bibliothek.
 */
#include "gui.h"
#include "ole2.h"

typedef char FAR *BSTR;
WORD  API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
WORD  API f_shut(WORD h);
WORD  API _lread(WORD h, LPVOID p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
LONG  API RegQueryValue(DWORD key, LPCSTR sub, LPSTR val, LONG FAR *n);
LONG  API RegSetValue(DWORD key, LPCSTR sub, DWORD type, LPCSTR val, DWORD n);
BSTR  API SysAllocString(LPCSTR s);
WORD  API LoadLibrary(LPCSTR name);
DWORD API GetProcAddress(WORD hmod, LPCSTR name);
BSTR  API SysAllocStringLen(LPCSTR s, WORD n);
HRES  API VariantClear(void FAR *v);
void  API SysFreeString(BSTR b);
short APIC _wsprintf(LPSTR out, LPCSTR fmt, ...);

#define TYPE_E_ELEMENTNOTFOUND  0x8002802BUL
#define TYPE_E_UNSUPFORMAT      0x80028019UL
#define TYPE_E_INVDATAREAD      0x80028018UL
#define TYPE_E_LIBNOTREGISTERED 0x8002801DUL
#define TYPE_E_REGISTRYACCESS   0x8002801CUL
#define TYPE_E_CANTLOADLIBRARY  0x80029C4AUL
#define DISP_E_UNKNOWNNAME      0x80020006UL
#define DISP_E_MEMBERNOTFOUND   0x80020003UL
#define TYPE_E_TYPEMISMATCH     0x80028CA0UL
#define HREF_SELF 0x30004UL                     /* WfW, gemessen R_TLB   */
#define TYPE_E_BADMODULEKIND    0x800288BDUL
#define TYPE_E_DLLFUNCTIONNOTFOUND 0x8002802FUL

#define TK_ENUM 0
#define TK_RECORD 1
#define TK_MODULE 2
#define TK_INTERFACE 3
#define TK_DISPATCH 4
#define TK_COCLASS 5
#define TK_ALIAS 6

#define VT_PTR 26
#define VT_SAFEARRAY 27
#define VT_CARRAY 28
#define VT_USERDEFINED 29

static const char __far k_tl_ni[] = "TYPELIB: nicht eingebaut: ";
static const char __far k_tl_ld[] = "TYPELIB: LoadTypeLib ";
static const char __far k_tl_ldf[] = "TYPELIB: kein SLTG/zu gross: ";

typedef struct TL TL;
typedef struct {
    const void __far *vt;                       /* ITypeInfo             */
    const void __far *vc;                       /* ITypeComp (+4)        */
    WORD refs;
    TL FAR *tl;
    WORD ix;
    BYTE FAR *b;                                /* Typblock              */
    WORD base, tail;                            /* Versatz im Block      */
    WORD nf, nv, ni, fo, vo, io, kind;
    WORD href;                                  /* Verweistabelle, FFFF  */
} TI;
typedef TI FAR *PTI;
#define NEXT 4
struct TL {
    const void __far *vt;                       /* ITypeLib              */
    const void __far *vc;                       /* ITypeComp (+4)        */
    WORD refs;
    WORD n;                                     /* Typen                 */
    BYTE FAR *lb;                               /* Block der Bibliothek  */
    WORD lsel;                                  /* dessen Segment        */
    WORD nt;                                    /* Namenstabelle         */
    WORD ht;                                    /* Hilfetexte (0: keine) */
    WORD ldoc, lhf;                             /* Laenge + Zeichen      */
    DWORD lhc;
    GUID16 guid;
    WORD sysk, rlcid, flags, maj, min;
    WORD FAR *oti;                              /* [n] OTI im lb         */
    WORD FAR *tsel;                             /* [n] Segmente der Typen */
    PTI FAR *ti;                                /* [n] Typobjekte        */
    TL FAR *ext[NEXT];                          /* importierte Bibl.     */
    WORD exo[NEXT];                             /* deren Text in nt      */
    char hf[128];                               /* Hilfedatei mit Pfad   */
    char path[128];                             /* Datei (OpenFile)      */
    DWORD aobj;                                 /* Platz Anwendungsobjekt */
    TL FAR *nxt;                                /* offene Bibliotheken   */
};
typedef TL FAR *PTL;
/* Offene Bibliotheken: WfW liefert beim zweiten LoadTypeLib derselben
   Datei dasselbe Objekt (R_TLB load2), Excel und VBA teilen so den
   Platz des Anwendungsobjekts (AddressOfMember -2 der Coclass) */
static PTL tl_head;

static void FAR *t_alloc(DWORD n)
{
    WORD h = GlobalAlloc(0x2042, n);            /* teilbar, genullt      */
    return h ? (void FAR *)GlobalLock(h) : 0;
}
static void t_free(void FAR *p)
{
    if (p)
        GlobalFree(SELOF(p));
}
static WORD W(const BYTE FAR *b, WORD o) { return *(const WORD FAR *)(b + o); }
static DWORD D(const BYTE FAR *b, WORD o) { return *(const DWORD FAR *)(b + o); }
static int mcmp(const BYTE FAR *a, const char FAR *b, WORD n)
{
    while (n--)
        if (*a++ != (BYTE)*b++)
            return 1;
    return 0;
}
static int iid_is(const GUID16 FAR *r, DWORD n)
{
    return r && r->d1 == n && !r->d2 && !r->d3 && r->d4[0] == 0xC0 && !r->d4[1]
        && !r->d4[2] && !r->d4[3] && !r->d4[4] && !r->d4[5] && !r->d4[6] && r->d4[7] == 0x46;
}
#define IID_ITYPEINFO 0x00020401UL
#define IID_ITYPELIB  0x00020402UL
#define IID_ITYPECOMP 0x00020403UL

/* Name aus der Namenstabelle */
static LPSTR nm_of(PTL l, WORD o) { return (LPSTR)(l->lb + l->nt + o); }
/* BSTR aus Laenge (WORD) + Zeichen, FFFF = keiner */
static BSTR b_pfx(const BYTE FAR *p)
{
    WORD n = W(p, 0);
    return n == 0xFFFF ? 0 : SysAllocStringLen((LPCSTR)(p + 2), n);
}

/* ---- Hilfetexte: Huffman-Baum im Block der Bibliothek, Woerter mit
   Leerzeichen getrennt. Knoten 80h: Bit 1 -> folgender Knoten (p+3),
   Bit 0 -> Versatz (2 Byte, hoeherwertiges zuerst); sonst Blatt: ein
   Byte, dann das Wort (leer = Ende). Bits von vorn nach hinten. ---- */
static BSTR h_dec(PTL l, const BYTE FAR *st, WORD n)
{
    char buf[256];
    WORD k = 0, bi = 0, cur = 0;
    const BYTE FAR *tb;
    if (!n || !l->ht)
        return 0;
    tb = l->lb + l->ht + 6;
    for (;;) {
        const BYTE FAR *t = tb;
        LPCSTR w;
        while (*t == 0x80) {
            if (!(cur & 0xFF)) {
                if (bi >= n)
                    goto done;
                cur = (st[bi++] << 8) | 1;
            }
            t = (cur & 0x8000) ? t + 3 : tb + ((t[1] << 8) | t[2]);
            cur <<= 1;
        }
        w = (LPCSTR)(t + 1);
        if (!*w)
            break;
        if (k && k < sizeof(buf) - 1)
            buf[k++] = ' ';
        while (*w && k < sizeof(buf) - 1)
            buf[k++] = *w++;
    }
done:
    return SysAllocStringLen(buf, k);
}

/* ---- OTI (Eintrag je Typ im Block der Bibliothek) ---- */
typedef struct { WORD name, hs, hn; DWORD hc; GUID16 FAR *g; WORD kind; } OTI;
static WORD oti_rd(PTL l, WORD p, OTI *o)
{
    const BYTE FAR *b = l->lb;
    WORD ln = 0, w, ex;
    w = W(b, p);
    if (w != 0xFFFF)
        ln += w;
    w = W(b, p + 2 + ln);
    if (w != 0xFFFF)
        ln += w;
    o->name = W(b, p + ln + 6);
    ex = W(b, p + 8 + ln);
    o->hs = p + 10 + ln;
    o->hn = ex;
    ln += ex;
    o->hc = D(b, p + 12 + ln);
    o->g = (GUID16 FAR *)(b + p + 18 + ln);
    o->kind = W(b, p + 34 + ln);
    return p + ln + 36;
}

/* ===================== Laden ============================================ */
/* NE-Datei: Versatz der Ressource "TYPELIB" (erste ihrer Art), 0 = keine */
static DWORD ne_tlb(WORD h, const BYTE *hd)
{
    BYTE ne[0x40];
    BYTE FAR *rt;
    DWORD neo = *(const DWORD *)(hd + 0x3C), r = 0;
    WORD ro, rn, sh, p;
    if (_llseek(h, neo, 0) != neo || _lread(h, ne, sizeof(ne)) != sizeof(ne)
        || ne[0] != 'N' || ne[1] != 'E')
        return 0;
    ro = *(WORD *)(ne + 0x24);
    rn = *(WORD *)(ne + 0x26);
    if (rn <= ro || rn - ro > 0x8000U || !(rt = (BYTE FAR *)t_alloc(rn - ro)))
        return 0;
    if (_llseek(h, neo + ro, 0) == neo + ro && _lread(h, rt, rn - ro) == rn - ro) {
        sh = W(rt, 0);
        for (p = 2; p + 8 <= rn - ro && W(rt, p); p += 8 + 12 * W(rt, p + 2)) {
            WORD id = W(rt, p);
            if (!(id & 0x8000) && id < rn - ro && rt[id] == 7
                && !mcmp(rt + id + 1, "TYPELIB", 7)) {
                if (W(rt, p + 2))
                    r = (DWORD)W(rt, p + 8) << sh;
                break;
            }
        }
    }
    t_free(rt);
    return r;
}

static void tl_free(PTL l)
{
    WORD i, w[2];
    PTL FAR *pp;
    for (pp = &tl_head; *pp; pp = &(*pp)->nxt)
        if (*pp == l) {
            *pp = l->nxt;
            break;
        }
    for (i = 0; i < NEXT; i++)
        if (l->ext[i])
            ole_meth((PUNK)l->ext[i], 2, 2, w);
    for (i = 0; i < l->n; i++)
        if (l->tsel[i])
            GlobalFree(l->tsel[i]);
    if (l->lsel)
        GlobalFree(l->lsel);
    t_free(l);
}

static const void __far *const __far tl_vtp[2];
static PTL tl_open(LPCSTR file, HRES *pr)
{
    BYTE of[136], hd[64];
    BYTE FAR *hb = 0;
    WORD h, nb, first, fb, i, ord, cnt, p;
    DWORD base = 0, pos;
    PTL l = 0;
    OTI o;
    *pr = STG_E_FILENOTFOUND;                   /* wie Microsoft         */
    h = OpenFile(file, of, 0);
    if (h == 0xFFFF)
        return 0;
    for (l = tl_head; l; l = l->nxt)
        if (!fstricmp(l->path, (LPCSTR)(of + 8))) {
            f_shut(h);
            l->refs++;
            *pr = S_OK;
            return l;
        }
    if (_lread(h, hd, sizeof(hd)) != sizeof(hd))
        goto bad;
    if (hd[0] == 'M' && hd[1] == 'Z') {
        if (!(base = ne_tlb(h, hd)) || _llseek(h, base, 0) != base
            || _lread(h, hd, sizeof(hd)) != sizeof(hd))
            goto bad;
    }
    if (mcmp(hd, "SLTG", 4)) {
        glogfs(k_tl_ldf, file);
        *pr = TYPE_E_UNSUPFORMAT;
        goto out;
    }
    nb = *(WORD *)(hd + 4);
    first = *(WORD *)(hd + 0x0A);
    if (nb < 2 || nb > 2000)
        goto bad;
    fb = 0x24 + 8 * (nb - 1) + 13 + 11 * (nb - 2) + 9;
    if (!(hb = (BYTE FAR *)t_alloc(fb)))
        goto mem;
    if (_llseek(h, base, 0) != base || _lread(h, hb, fb) != fb)
        goto bad;
    cnt = nb - 2;                               /* Typen, letzter = Bibl. */
    l = (PTL)t_alloc(sizeof(TL) + (DWORD)cnt * 8);
    if (!l)
        goto mem;
    l->oti = (WORD FAR *)(l + 1);
    l->tsel = l->oti + cnt;
    l->ti = (PTI FAR *)(l->tsel + cnt);
    pos = base + fb;
    for (i = 0, ord = first; i <= cnt; i++) {
        DWORD len;
        WORD s, nx;
        if (!ord || ord >= nb)
            goto bad;
        len = D(hb, 0x24 + 8 * (ord - 1));
        nx = W(hb, 0x2A + 8 * (ord - 1));
        if (len >= 0xFFF0UL || !(s = GlobalAlloc(0x2042, len + 16)))
            goto mem;
        if (i < cnt)
            l->tsel[i] = s;
        else
            l->lsel = s;
        if (_llseek(h, pos, 0) != pos || _lread(h, MKFP(s, 0), (WORD)len) != (WORD)len)
            goto bad;
        pos += len;
        if (i < cnt && !nx)
            goto bad;
        ord = nx;
    }
    l->lb = (BYTE FAR *)MKFP(l->lsel, 0);
    /* Block der Bibliothek */
    p = 6;
    if (W(l->lb, p) != 0xFFFF)
        p += W(l->lb, p);
    p += 2;
    l->ldoc = p;
    if (W(l->lb, p) != 0xFFFF)
        p += W(l->lb, p);
    p += 2;
    l->lhf = p;
    if (W(l->lb, p) != 0xFFFF)
        p += W(l->lb, p);
    p += 2;
    l->lhc = D(l->lb, p);
    l->sysk = W(l->lb, p + 4);
    l->rlcid = W(l->lb, p + 6);
    l->flags = W(l->lb, p + 12);
    l->maj = W(l->lb, p + 14);
    l->min = W(l->lb, p + 16);
    fmemcpy(&l->guid, l->lb + p + 18, 16);
    p += 34 + 0x40;
    if (W(l->lb, p) != cnt)
        goto bad;
    p += 2;
    l->n = cnt;
    for (i = 0; i < cnt; i++) {
        l->oti[i] = p;
        p = oti_rd(l, p, &o);
    }
    l->ht = D(l->lb, p + 2 + 4) ? p + 4 : 0;  /* Groesse des Baums     */
    l->nt = (WORD)D(l->lb, p);
    if (W(l->lb, l->nt) == 0x0200)
        l->nt += 0x20;
    l->nt += 0x218;
    l->vt = tl_vtp[0];
    l->vc = tl_vtp[1];
    l->refs = 1;
    /* Hilfedatei: Verzeichnis aus der Registrierung (HELPDIR) davor */
    if (W(l->lb, l->lhf) != 0xFFFF) {
        char k[80];
        LONG n = 100;
        WORD m = W(l->lb, l->lhf), j;
        j = ole_gstr(&l->guid, k + 8);
        fmemcpy(k, "TypeLib\\", 8);
        _wsprintf(k + 8 + j, "\\%x.%x\\HELPDIR", l->maj, l->min);
        if (!RegQueryValue(1UL, k, l->hf, &n) && l->hf[0]) {
            j = fstrlen(l->hf);
            if (l->hf[j - 1] != '\\')
                l->hf[j++] = '\\';
        } else
            j = 0;
        if (j + m < sizeof(l->hf)) {
            fmemcpy(l->hf + j, l->lb + l->lhf + 2, m);
            l->hf[j + m] = 0;
        }
    }
    t_free(hb);
    f_shut(h);
    fmemcpy(l->path, of + 8, sizeof(l->path));
    l->path[sizeof(l->path) - 1] = 0;
    l->nxt = tl_head;
    tl_head = l;
    *pr = S_OK;
    return l;
mem:
    *pr = E_OUTOFMEMORY;
    goto out;
bad:
    *pr = TYPE_E_INVDATAREAD;
out:
    t_free(hb);
    if (l)
        tl_free(l);
    f_shut(h);
    return 0;
}

HRES API LoadTypeLib(LPCSTR file, PUNK FAR *pp)
{
    HRES r;
    PTL l;
    if (!pp || !file)
        return E_INVALIDARG;
    *pp = 0;
    l = tl_open(file, &r);
    glogfs(k_tl_ld, file);
    if (!l)
        return r;
    *pp = (PUNK)l;
    return S_OK;
}

/* ===================== LHashValOfNameSys ================================ */
/* Zeichen 80h-FFh fuer den Hashwert (aus Wine, siehe oben); 00h-7Fh:
   Grossbuchstaben, '/' zaehlt nicht, W -> V und Y -> U wie dort */
static const BYTE __far hs_hi[128] = {
    0x7F, 0x7F, 0x82, 0x46, 0x84, 0x85, 0x86, 0x87, 0x7F, 0x89, 0x53, 0x8B, 0x8C, 0x7F, 0x7F, 0x7F,
    0x7F, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x96, 0x98, 0x99, 0x53, 0x9B, 0x8C, 0x7F, 0x7F, 0x55,
    0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0x41, 0xAB, 0xAC, 0x96, 0xAE, 0xAF,
    0xB0, 0xB1, 0x32, 0x33, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0x31, 0x4F, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF,
    0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x43, 0x45, 0x45, 0x45, 0x45, 0x49, 0x49, 0x49, 0x49,
    0x44, 0x4E, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0xD7, 0x4F, 0x55, 0x55, 0x55, 0x55, 0x55, 0xDE, 0xDF,
    0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x43, 0x45, 0x45, 0x45, 0x45, 0x49, 0x49, 0x49, 0x49,
    0x44, 0x4E, 0x4F, 0x4F, 0x4F, 0x4F, 0x4F, 0xF7, 0x4F, 0x55, 0x55, 0x55, 0x55, 0x55, 0xDE, 0x55
};
static BYTE hs_ch(BYTE c)
{
    if (c >= 0x80)
        return hs_hi[c - 0x80];
    if (c >= 'a' && c <= 'z')
        c -= 32;
    return c == '/' ? 0 : c == 'W' ? 'V' : c == 'Y' ? 'U' : c;
}
DWORD API LHashValOfNameSys(WORD sk, DWORD lc, LPCSTR s)
{
    DWORD h = 0x0DEADBEEUL;
    (void)sk; (void)lc;
    if (!s)
        return 0;
    while (*s)
        h = h * 37 + hs_ch(*s++);
    return (sk == 2 ? 0x00110000UL : 0x00100000UL) | (WORD)(h % 65599UL);  /* SYS_MAC */
}

/* ===================== Registrierung ==================================== */
/* TypeLib\{guid}\maj.min\lcid\win16 */
static WORD rk_lib(char *k, const GUID16 FAR *g, WORD maj, WORD min)
{
    fmemcpy(k, "TypeLib\\", 8);
    return 8 + ole_gstr(g, k + 8) + _wsprintf(k + 8 + 38, "\\%x.%x", maj, min);
}
HRES API QueryPathOfRegTypeLib(const GUID16 FAR *g, WORD maj, WORD min, DWORD lc, BSTR FAR *pb)
{
    char k[100], v[128];
    WORD n, t;
    if (!g || !pb)
        return E_INVALIDARG;
    *pb = 0;
    n = rk_lib(k, g, maj, min);
    for (t = 0; t < 3; t++) {                   /* genau, Hauptsprache, 0 */
        DWORD c = t == 0 ? lc : t == 1 ? (lc & 0x3FF) : 0;
        LONG l = sizeof(v);
        if (t && c == lc)
            continue;
        _wsprintf(k + n, "\\%lx\\win16", c);
        if (!RegQueryValue(1UL, k, v, &l) && v[0]) {
            *pb = SysAllocString(v);
            return *pb ? S_OK : E_OUTOFMEMORY;
        }
    }
    return TYPE_E_LIBNOTREGISTERED;
}
HRES API LoadRegTypeLib(const GUID16 FAR *g, WORD maj, WORD min, DWORD lc, PUNK FAR *pp)
{
    BSTR b = 0;
    HRES r;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((r = QueryPathOfRegTypeLib(g, maj, min, lc, &b)) != S_OK)
        return r;
    r = LoadTypeLib(b, pp);
    SysFreeString(b);
    return r;
}

static HRES tl_doc(PUNK t, short ix, BSTR FAR *pn, BSTR FAR *pd, DWORD FAR *ph, BSTR FAR *pf);
static HRES APIC tl_attr(PUNK t, void FAR * FAR *pp);
HRES API RegisterTypeLib(PUNK tl, LPCSTR path, LPCSTR hdir)
{
    char k[100], v[80];
    PTL l = (PTL)tl;
    WORD n, i;
    BSTR d = 0;
    if (!tl || !path)
        return E_INVALIDARG;
    if (l->vt != tl_vtp[0])                     /* fremde Bibliothek     */
        return E_NOTIMPL;
    n = rk_lib(k, &l->guid, l->maj, l->min);
    k[n] = 0;
    tl_doc(tl, -1, 0, &d, 0, 0);
    if (RegSetValue(1UL, k, 1, d ? d : "", 0))
        return TYPE_E_REGISTRYACCESS;
    if (d)
        SysFreeString(d);
    _wsprintf(k + n, "\\%lx\\win16", (DWORD)((l->rlcid >> 10) ? 0 : l->rlcid));
    RegSetValue(1UL, k, 1, path, 0);
    _wsprintf(k + n, "\\FLAGS");
    _wsprintf(v, "%u", l->flags);
    RegSetValue(1UL, k, 1, v, 0);
    if (hdir) {
        _wsprintf(k + n, "\\HELPDIR");
        RegSetValue(1UL, k, 1, hdir, 0);
    }
    /* Schnittstellen: Interface\{iid} = Name, ProxyStubClsid, TypeLib */
    for (i = 0; i < l->n; i++) {
        OTI o;
        WORD m;
        oti_rd(l, l->oti[i], &o);
        if (o.kind != TK_INTERFACE && o.kind != TK_DISPATCH)
            continue;
        fmemcpy(k, "Interface\\", 10);
        m = 10 + ole_gstr(o.g, k + 10);
        k[m] = 0;
        RegSetValue(1UL, k, 1, nm_of(l, o.name), 0);
        fstrncpy(k + m, "\\ProxyStubClsid", 20);
        RegSetValue(1UL, k, 1, "{00020420-0000-0000-C000-000000000046}", 0);
        fstrncpy(k + m, "\\TypeLib", 20);
        ole_gstr(&l->guid, v);
        RegSetValue(1UL, k, 1, v, 0);
    }
    return S_OK;
}
HRES API CreateTypeLib(WORD sk, LPCSTR file, PUNK FAR *pp)
{
    (void)sk; (void)file;
    glogfn(k_tl_ni, 2);
    if (pp)
        *pp = 0;
    return E_NOTIMPL;
}

/* ===================== Typbeschreibungen ================================ */
/* Typ ab Versatz o im Block (b, base) nach td (6 Byte); weitere Knoten
   aus *hp (0: nur zaehlen, Bytes in *pn). Liefert den Versatz dahinter. */
static WORD td_dec(PTI p, WORD o, BYTE FAR *td, BYTE FAR * FAR *hp, WORD *pn)
{
    const BYTE FAR *b = p->b;
    int ext = 0;
    for (;;) {
        WORD w = W(b, o), vt = w & 0x3F;
        BYTE FAR *nx;
        if ((w & 0xE00) == 0xE00 && !ext) {     /* zusaetzlicher Zeiger  */
            ext = 1;
            vt = VT_PTR;
        } else if (vt == VT_PTR || vt == VT_SAFEARRAY) {
            o += vt == VT_PTR ? 2 : 4;
            ext = 0;
        } else if (vt == VT_USERDEFINED) {
            WORD r = W(b, o + 2) / 4;
            if (td) {
                *(DWORD FAR *)td = r ? 0x10000UL + 4 * r : 0;
                *(WORD FAR *)(td + 4) = vt;
            }
            return o + 4;
        } else if (vt == VT_CARRAY) {
            WORD sa = p->base + W(b, o + 2), nd = W(b, sa), i;
            if (nd > 8)
                nd = 8;
            *pn += 8 + 8 * nd;
            nx = 0;
            if (hp) {
                nx = *hp;
                *hp += 8 + 8 * nd;
                *(WORD FAR *)(nx + 6) = nd;
                for (i = 0; i < nd; i++) {
                    *(DWORD FAR *)(nx + 8 + 8 * i) = D(b, sa + 16 + 8 * i);
                    *(DWORD FAR *)(nx + 12 + 8 * i) = D(b, sa + 20 + 8 * i);
                }
            }
            if (td) {
                *(BYTE FAR * FAR *)td = nx;
                *(WORD FAR *)(td + 4) = vt;
            }
            td = nx;
            o += 4;
            ext = 0;
            continue;
        } else {
            if (td) {
                *(DWORD FAR *)td = 0;
                *(WORD FAR *)(td + 4) = vt;
            }
            return o + 2;
        }
        /* Zeiger oder SAFEARRAY: Knoten fuer das Ziel */
        *pn += 6;
        nx = 0;
        if (hp) {
            nx = *hp;
            *hp += 6;
        }
        if (td) {
            *(BYTE FAR * FAR *)td = nx;
            *(WORD FAR *)(td + 4) = vt;
        }
        td = nx;
    }
}
/* IDL-Flags aus dem ersten Typwort eines Parameters */
static WORD td_fl(WORD w)
{
    WORD f;
    if ((w & 0xC000) == 0xC000)
        f = 0;
    else if (w & 0x8000)
        f = 3;
    else if (w & 0x4000)
        f = 2;
    else
        f = 1;
    if (w & 0x2000)
        f |= 4;
    if (w & 0x80)
        f |= 8;
    return f;
}

/* Die Eintraege sind verkettet und werden meist der Reihe nach gefragt
   (die Konstanten von Excel: ueber tausend): zuletzt gefundene Stelle
   merken, eine fuer Funktionen, eine fuer Variablen (6.9, B31). Gilt bis
   zum Anlegen der naechsten Typbeschreibung */
static struct { PTI p; WORD k, o; } __far ta_l[2];
static WORD ta_from(PTI p, WORD i, WORD *k, WORD o)
{
    if (ta_l[i].p == p && ta_l[i].k <= *k) {
        *k -= ta_l[i].k;
        return ta_l[i].o;
    }
    return o;
}
static void ta_note(PTI p, WORD i, WORD k, WORD o)
{
    ta_l[i].p = p;
    ta_l[i].k = k;
    ta_l[i].o = o;
}
/* Funktion k: Versatz im Block, FFFF = keine */
static WORD fn_at(PTI p, WORD k)
{
    WORD f, k0 = k;
    if (k >= p->nf || p->fo == 0xFFFF)
        return 0xFFFF;
    f = ta_from(p, 0, &k, p->base + p->fo);
    while (k--) {
        WORD nx = W(p->b, f + 2);
        if (nx == 0xFFFF)
            return 0xFFFF;
        f = p->base + nx;
    }
    ta_note(p, 0, k0, f);
    return f;
}
static WORD var_at(PTI p, WORD k)
{
    WORD v, k0 = k;
    if (k >= p->nv || p->vo == 0xFFFF)
        return 0xFFFF;
    v = ta_from(p, 1, &k, p->base + p->vo);
    while (k--) {
        WORD nx = W(p->b, v + 2);
        if (nx == 0xFFFF)
            return 0xFFFF;
        v = p->base + nx;
    }
    ta_note(p, 1, k0, v);
    return v;
}
/* Rueckgabetyp einer Funktion (Versatz des Typworts) */
static WORD fn_rt(PTI p, WORD f)
{
    return (p->b[f + 0x11] & 0x80) ? f + 0x12 : p->base + W(p->b, f + 0x12);
}
/* Parameter: Name (Versatz in nt, FFFE = keiner) und Typversatz;
   liefert den Versatz des naechsten */
static WORD fn_par(PTI p, WORD a, WORD *pnm, WORD *pty)
{
    WORD pw = W(p->b, a), n = 0;
    *pnm = pw & ~1;
    a += 2;
    if (!(pw & 1)) {
        *pty = p->base + W(p->b, a);
        return a + 2;
    }
    *pty = a;
    return td_dec(p, a, 0, 0, &n);
}

static HRES APIC ti_fdesc(PUNK t, WORD k, void FAR * FAR *pp)
{
    PTI p = (PTI)t;
    const BYTE FAR *b = p->b;
    WORD f, cp, a, j, nm, ty, sz;
    BYTE FAR *fd, FAR *pe, FAR *hp;
    BYTE mg, inv, nacc, rno;
    short opt;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((f = fn_at(p, k)) == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    mg = b[f];
    inv = b[f + 1];
    nacc = b[f + 0x10];
    rno = b[f + 0x11];
    cp = nacc >> 3;
    opt = (rno & 0x7E) >> 1;
    if (opt == 0x3F)
        opt = -1;
    sz = 40 + 12 * cp;
    td_dec(p, fn_rt(p, f), 0, 0, &sz);
    for (j = 0, a = p->base + W(b, f + 0x0E); j < cp; j++) {
        a = fn_par(p, a, &nm, &ty);
        td_dec(p, ty, 0, 0, &sz);
    }
    if (!(fd = (BYTE FAR *)t_alloc(sz)))
        return E_OUTOFMEMORY;
    pe = fd + 40;
    hp = pe + 12 * cp;
    *(DWORD FAR *)fd = D(b, f + 6);                     /* memid         */
    *(BYTE FAR * FAR *)(fd + 8) = cp ? pe : 0;
    mg &= ~0x20;
    *(WORD FAR *)(fd + 12) = mg == 0xCB ? 4 : mg == 0x8B ? 3 : 1;  /* funckind */
    *(WORD FAR *)(fd + 14) = inv >> 4;
    *(WORD FAR *)(fd + 16) = nacc & 7;
    *(WORD FAR *)(fd + 18) = cp;
    *(short FAR *)(fd + 20) = opt;
    *(WORD FAR *)(fd + 22) = (mg == 0xCB || mg == 0x8B) ? 0 : W(b, f + 0x14);
    td_dec(p, fn_rt(p, f), fd + 26, &hp, &sz);
    *(WORD FAR *)(fd + 38) = ((b[f] & 0x20) ? W(b, f + 0x16) : 0) | (inv & 8 ? 1 : 0);
    for (j = 0, a = p->base + W(b, f + 0x0E); j < cp; j++) {
        a = fn_par(p, a, &nm, &ty);
        td_dec(p, ty, pe + 12 * j, &hp, &sz);
        *(WORD FAR *)(pe + 12 * j + 10) = td_fl(W(b, ty));
    }
    *pp = fd;
    return S_OK;
}
static HRES APIC ti_vdesc(PUNK t, WORD k, void FAR * FAR *pp)
{
    PTI p = (PTI)t;
    const BYTE FAR *b = p->b;
    WORD v, ty, sz = 28 + 16, vk;
    BYTE fl;
    BYTE FAR *vd, FAR *hp;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((v = var_at(p, k)) == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    fl = b[v + 1];
    ty = (fl & 2) ? v + 8 : p->base + W(b, v + 8);
    td_dec(p, ty, 0, 0, &sz);
    if (!(vd = (BYTE FAR *)t_alloc(sz)))
        return E_OUTOFMEMORY;
    hp = vd + 28 + 16;
    vk = (fl & 0x40) ? 3 : (fl & 0x10) ? 2 : 0;
    *(DWORD FAR *)vd = D(b, v + 10);
    td_dec(p, ty, vd + 12, &hp, &sz);
    *(WORD FAR *)(vd + 24) = (b[v] & 0x20) ? W(b, v + 0x12) : 0;
    *(WORD FAR *)(vd + 26) = vk;
    if (vk == 0)
        *(DWORD FAR *)(vd + 8) = W(b, v + 6);
    else if (vk == 2) {                         /* Konstante: VARIANT    */
        BYTE FAR *va = vd + 28;
        WORD vt = *(WORD FAR *)(vd + 16), bo = W(b, v + 6);
        if (vt == 0x16 || vt == 0x17)           /* INT/UINT -> I2/UI2? MS: 2 */
            vt = 2;
        *(BYTE FAR * FAR *)(vd + 8) = va;
        if (fl & 0x08) {                        /* Wert steht im Eintrag */
            *(WORD FAR *)va = vt;
            *(WORD FAR *)(va + 8) = bo;
            if (vt == 3 || vt == 4)
                *(long FAR *)(va + 8) = (short)bo;
        } else if (vt == 8) {
            *(WORD FAR *)va = 8;
            *(BSTR FAR *)(va + 8) = b_pfx(b + p->base + bo);
        } else {
            *(WORD FAR *)va = vt;
            fmemcpy(va + 8, b + p->base + bo, vt == 5 || vt == 6 || vt == 7 ? 8 : 4);
        }
    }
    *pp = vd;
    return S_OK;
}
static void APIC ti_relf(PUNK t, void FAR *x) { (void)t; t_free(x); }
static void APIC ti_relv(PUNK t, void FAR *x)
{
    (void)t;
    if (x && *(WORD FAR *)((BYTE FAR *)x + 26) == 2 && *(void FAR * FAR *)((BYTE FAR *)x + 8))
        VariantClear(*(void FAR * FAR *)((BYTE FAR *)x + 8));
    t_free(x);
}


/* GUITRACE: Namenssuchen der Typbibliothek ins GUI.LOG */
static void tl_tr(char c, LPCSTR nm, DWORD r, WORD dk)
{
    static const char __far s_n[] = "TYPELIB-Suche ", __far s_r[] = "  Ergebnis (oben) ",
        __far s_k[] = "  Art/Nummer ";
    char k[2];
    if (!w16_trace)
        return;
    k[0] = c; k[1] = 0;
    glogfs(s_n, (LPCSTR)k);
    glogfs(s_n, nm);
    glogfn(s_r, HIWORD(r));
    glogfn(s_k, dk);
}

/* ===================== ITypeInfo ======================================== */
static const void __far *const __far ti_vtp[2];
static HRES ti_get(PTL l, WORD i, PUNK FAR *pp)
{
    PTI p;
    const BYTE FAR *b;
    WORD mh;
    DWORD hr;
    OTI o;
    if (i >= l->n)
        return TYPE_E_ELEMENTNOTFOUND;
    if ((p = l->ti[i]) != 0) {
        p->refs++;
        *pp = (PUNK)p;
        return S_OK;
    }
    if (!(p = (PTI)t_alloc(sizeof(TI))))
        return E_OUTOFMEMORY;
    p->vt = ti_vtp[0];
    p->vc = ti_vtp[1];
    p->refs = 1;
    p->tl = l;
    l->refs++;
    p->ix = i;
    p->b = (BYTE FAR *)MKFP(l->tsel[i], 0);
    b = p->b;
    hr = D(b, 2);
    p->href = hr == 0xFFFFFFFFUL ? 0xFFFF : (WORD)hr;
    mh = (WORD)D(b, 0x0A);
    p->base = mh + 9;
    p->tail = p->base + (WORD)D(b, mh + 5);
    p->nf = W(b, p->tail);
    p->nv = W(b, p->tail + 2);
    p->ni = W(b, p->tail + 4);
    p->fo = W(b, p->tail + 8);
    p->vo = W(b, p->tail + 10);
    p->io = W(b, p->tail + 12);
    ta_l[0].p = ta_l[1].p = 0;          /* p lag vielleicht schon einmal da */
    oti_rd(l, l->oti[i], &o);
    p->kind = o.kind;
    l->ti[i] = p;
    *pp = (PUNK)p;
    return S_OK;
}
static PTI ti_of(PUNK t) { return (PTI)t; }
static PTI tc_ti(PUNK t) { return (PTI)((BYTE FAR *)t - 4); }

static HRES APIC ti_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    PTI p = ti_of(t);
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || iid_is(r, IID_ITYPEINFO))
        *pv = p;
    else if (iid_is(r, IID_ITYPECOMP))
        *pv = &p->vc;
    else {
        *pv = 0;
        return E_NOINTERFACE;
    }
    p->refs++;
    return S_OK;
}
static DWORD APIC ti_add(PUNK t) { return ++ti_of(t)->refs; }
static DWORD APIC ti_rel(PUNK t)
{
    PTI p = ti_of(t);
    PTL l;
    WORD w[2];
    if (--p->refs)
        return p->refs;
    l = p->tl;
    l->ti[p->ix] = 0;
    t_free(p);
    ole_meth((PUNK)l, 2, 2, w);
    return 0;
}
static HRES APIC ti_attr(PUNK t, void FAR * FAR *pp)
{
    PTI p = ti_of(t);
    const BYTE FAR *b = p->b;
    BYTE FAR *a, FAR *hp;
    WORD sz = 72;
    int al = p->kind == TK_ALIAS;
    OTI o;
    WORD ao = 0;
    if (!pp)
        return E_INVALIDARG;
    if (al) {
        ao = W(b, p->tail + 0x1C) ? 0 : p->base + W(b, p->tail + 0x14);
        if (ao)
            td_dec(p, ao, 0, 0, &sz);
    }
    if (!(a = (BYTE FAR *)t_alloc(sz)))
        return E_OUTOFMEMORY;
    hp = a + 72;
    oti_rd(p->tl, p->tl->oti[p->ix], &o);
    fmemcpy(a, o.g, 16);
    *(DWORD FAR *)(a + 16) = p->tl->rlcid;
    *(long FAR *)(a + 24) = -1L;
    *(long FAR *)(a + 28) = -1L;
    *(DWORD FAR *)(a + 36) = W(b, p->tail + 0x20);
    *(WORD FAR *)(a + 40) = b[0x1D];
    *(WORD FAR *)(a + 42) = p->nf;
    *(WORD FAR *)(a + 44) = p->nv;
    *(WORD FAR *)(a + 46) = p->ni;
    *(WORD FAR *)(a + 48) = W(b, p->tail + 0x28);
    *(WORD FAR *)(a + 50) = W(b, p->tail + 0x22);
    if (p->kind == TK_COCLASS)                  /* Flags meldet MS nur hier, */
        *(WORD FAR *)(a + 52) = (b[0x1A] >> 3) & 3; /* nur APPOBJECT/CANCREATE; */
                                                /* Rest Muell (XLDE50: FA 8D) */
    *(WORD FAR *)(a + 54) = W(b, 0x12);
    *(WORD FAR *)(a + 56) = W(b, 0x14);
    if (al) {
        if (ao)
            td_dec(p, ao, a + 58, &hp, &sz);
        else
            *(WORD FAR *)(a + 62) = W(b, p->tail + 0x14);
    }
    *pp = a;
    return S_OK;
}

/* Name einer Funktion/Variablen mit Kennung id (FFFF: keine) */
static WORD mem_find(PTI p, long id, WORD *pf)
{
    WORD k, o;
    for (k = 0; k < p->nf; k++)
        if ((o = fn_at(p, k)) != 0xFFFF && (long)D(p->b, o + 6) == id) {
            *pf = 1;
            return o;
        }
    for (k = 0; k < p->nv; k++)
        if ((o = var_at(p, k)) != 0xFFFF && (long)D(p->b, o + 10) == id) {
            *pf = 0;
            return o;
        }
    return 0xFFFF;
}
static HRES APIC ti_names(PUNK t, long id, BSTR FAR *nm, WORD max, WORD FAR *pc)
{
    PTI p = ti_of(t);
    WORD o, isf, c = 0, j, a, n, ty;
    if (!pc || !nm)
        return E_INVALIDARG;
    *pc = 0;
    if ((o = mem_find(p, id, &isf)) == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    if (max)
        nm[c++] = SysAllocString(nm_of(p->tl, W(p->b, o + 4)));
    if (isf)
        for (j = 0, a = p->base + W(p->b, o + 0x0E); j < (WORD)(p->b[o + 0x10] >> 3); j++) {
            a = fn_par(p, a, &n, &ty);
            if (n != 0xFFFE && c < max)
                nm[c++] = SysAllocString(nm_of(p->tl, n));
        }
    *pc = c;
    return S_OK;
}
static HRES APIC ti_reftype(PUNK t, WORD k, DWORD FAR *ph)
{
    PTI p = ti_of(t);
    WORD q, r;
    if (!ph)
        return E_INVALIDARG;
    if (k >= p->ni || p->io == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    q = p->base + p->io;
    while (k--)
        q = p->base + W(p->b, q + 2);
    r = W(p->b, q + 0x0A) / 4;
    *ph = r ? 0x10000UL + 4 * r : 0;
    return S_OK;
}
static HRES APIC ti_implfl(PUNK t, WORD k, short FAR *pf)
{
    PTI p = ti_of(t);
    WORD q;
    if (!pf)
        return E_INVALIDARG;
    if (k >= p->ni || p->io == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    q = p->base + p->io;
    while (k--)
        q = p->base + W(p->b, q + 2);
    *pf = p->b[q + 6];
    return S_OK;
}
static HRES ti_reftinfo(PTI p, DWORD h, PUNK FAR *pp);
/* Basis k (Schnittstelle, von der geerbt wird) als ITypeInfo */
static PTI ti_base(PTI p, WORD k)
{
    DWORD h;
    PUNK b = 0;
    if (ti_reftype((PUNK)p, k, &h) || ti_reftinfo(p, h, &b))
        return 0;
    return (PTI)b;
}
static void ti_put(PUNK u)
{
    WORD w[2];
    if (u)
        ole_meth(u, 2, 2, w);
}
static HRES ti_ids2(PUNK t, char FAR * FAR *nm, WORD n, long FAR *ids)
{
    PTI p = ti_of(t);
    WORD k, o, i, j, a, pn, ty, cp;
    HRES r = S_OK;
    if (!nm || !ids || !n)
        return E_INVALIDARG;
    for (i = 0; i < n; i++)
        ids[i] = -1L;
    for (k = 0; k < p->nf; k++) {
        o = fn_at(p, k);
        if (o == 0xFFFF || fstricmp(nm_of(p->tl, W(p->b, o + 4)), nm[0]))
            continue;
        ids[0] = D(p->b, o + 6);
        cp = p->b[o + 0x10] >> 3;
        for (i = 1; i < n; i++) {
            for (j = 0, a = p->base + W(p->b, o + 0x0E); j < cp; j++) {
                a = fn_par(p, a, &pn, &ty);
                if (pn != 0xFFFE && !fstricmp(nm_of(p->tl, pn), nm[i]))
                    break;
            }
            if (j < cp)
                ids[i] = j;
            else
                r = DISP_E_UNKNOWNNAME;
        }
        return r;
    }
    for (k = 0; k < p->nv; k++) {
        o = var_at(p, k);
        if (o != 0xFFFF && !fstricmp(nm_of(p->tl, W(p->b, o + 4)), nm[0])) {
            ids[0] = D(p->b, o + 10);
            return S_OK;                        /* weitere Namen: -1 (WfW) */
        }
    }
    for (k = 0; k < p->ni; k++) {               /* geerbte Schnittstellen */
        PTI q = ti_base(p, k);
        if (q) {
            WORD w[8];
            w[2] = OFFOF(nm); w[3] = SELOF(nm);
            w[4] = n;
            w[5] = OFFOF(ids); w[6] = SELOF(ids);
            r = ole_meth((PUNK)q, 10, 7, w);
            ti_put((PUNK)q);
            if (r != TYPE_E_ELEMENTNOTFOUND)
                return r;
        }
    }
    return TYPE_E_ELEMENTNOTFOUND;
}
static HRES APIC ti_ids(PUNK t, char FAR * FAR *nm, WORD n, long FAR *ids)
{
    HRES r = ti_ids2(t, nm, n, ids);
    if (nm && n)
        tl_tr('g', nm[0], r, ids ? (WORD)ids[0] : 0xFFFF);
    return r;
}

/* Invoke: Funktionen mit Kennung id ueber die vtable von inst (cdecl),
   Ablauf wie DispInvoke (gui/odisp.c, od_call) */
static WORD vt_of(PTI p, WORD ty, WORD tief);
/* benannter Typ h: Aufzaehlung ist eine 16-Bit-Zahl, ein Alias sein Ziel,
   alles andere ein Objekt */
static WORD vt_ref(PTI p, DWORD h, WORD tief)
{
    PUNK u = 0;
    PTI q;
    WORD vt = 9;                                /* VT_DISPATCH           */
    if (tief > 4 || ti_reftinfo(p, h, &u))
        return vt;
    q = (PTI)u;
    if (q->kind == TK_ENUM)
        vt = 2;
    else if (q->kind == TK_ALIAS)
        vt = W(q->b, q->tail + 0x1C) ? W(q->b, q->tail + 0x14)
                                     : vt_of(q, q->base + W(q->b, q->tail + 0x14), tief + 1);
    ti_put(u);
    return vt;
}
static WORD vt_of(PTI p, WORD ty, WORD tief)
{
    BYTE td[6];
    BYTE hb[128];                               /* Feld mit 8 Grenzen: 72 */
    BYTE FAR *hp = hb;
    WORD n = 0, vt;
    if (td_dec(p, ty, 0, 0, &n) && n > sizeof(hb))
        return 0xFFFF;
    td_dec(p, ty, (BYTE FAR *)td, &hp, &n);
    vt = *(WORD *)(td + 4);
    if (vt == VT_PTR) {                         /* Zeiger auf einfachen Typ */
        BYTE FAR *z = *(BYTE FAR * FAR *)td;
        WORD v2 = *(WORD FAR *)(z + 4);
        if (v2 == VT_USERDEFINED) {             /* oder auf ein Objekt   */
            v2 = vt_ref(p, *(DWORD FAR *)z, tief);
            if (v2 == 9)
                return v2;
        }
        return v2 < VT_PTR ? (v2 | 0x4000) : 0xFFFF;
    }
    if (vt == VT_USERDEFINED)
        vt = vt_ref(p, *(DWORD *)td, tief);
    return vt == 0x16 ? 2 : vt == 0x17 ? 2 : vt;     /* INT/UINT: 2 Byte */
}
static HRES ti_inv2(PUNK t, void FAR *inst, long id, WORD fl, void FAR *dp, void FAR *res,
                        void FAR *ex, WORD FAR *perr)
{
    PTI p = ti_of(t);
    WORD k, o, j, a, pn, ty, cp;
    OD_PD pd[16];
    OD_MD m;
    (void)ex;
    for (k = 0; k < p->nf; k++) {
        o = fn_at(p, k);
        if (o == 0xFFFF || (long)D(p->b, o + 6) != id || !((p->b[o + 1] >> 4) & fl))
            continue;
        cp = p->b[o + 0x10] >> 3;
        if (cp > 16 || (p->b[o] & ~0x20) != 0x4C)
            return E_NOTIMPL;
        for (j = 0, a = p->base + W(p->b, o + 0x0E); j < cp; j++) {
            a = fn_par(p, a, &pn, &ty);
            pd[j].nm = 0;
            pd[j].vt = vt_of(p, ty, 0);
        }
        m.nm = nm_of(p->tl, W(p->b, o + 4));
        m.pd = pd;
        m.id = id;
        m.im = W(p->b, o + 0x14) / 4;
        m.cc = p->b[o + 0x10] & 7;
        m.na = cp;
        m.fl = p->b[o + 1] >> 4;
        m.vr = vt_of(p, fn_rt(p, o), 0);
        if (m.vr == 0x18)
            m.vr = 0;
        return od_call(inst, &m, fl, dp, res, perr);
    }
    for (k = 0; k < p->ni; k++) {
        PTI q = ti_base(p, k);
        if (q) {
            WORD w[16];
            HRES r;
            w[2] = OFFOF(inst); w[3] = SELOF(inst);
            w[4] = (WORD)id; w[5] = (WORD)(id >> 16);
            w[6] = fl;
            w[7] = OFFOF(dp); w[8] = SELOF(dp);
            w[9] = OFFOF(res); w[10] = SELOF(res);
            w[11] = OFFOF(ex); w[12] = SELOF(ex);
            w[13] = OFFOF(perr); w[14] = SELOF(perr);
            r = ole_meth((PUNK)q, 11, 15, w);
            ti_put((PUNK)q);
            if (r != DISP_E_MEMBERNOTFOUND)
                return r;
        }
    }
    return DISP_E_MEMBERNOTFOUND;
}
static HRES APIC ti_inv(PUNK t, void FAR *inst, long id, WORD fl, void FAR *dp, void FAR *res,
                        void FAR *ex, WORD FAR *perr)
{
    static const char __far s_e[] = "";
    HRES r = ti_inv2(t, inst, id, fl, dp, res, ex, perr);
    tl_tr('v', s_e, r, (WORD)id);
    return r;
}
static HRES APIC ti_doc(PUNK t, long id, BSTR FAR *pn, BSTR FAR *pd, DWORD FAR *ph, BSTR FAR *pf)
{
    PTI p = ti_of(t);
    WORD o, isf;
    if (id == -1L)
        return tl_doc((PUNK)p->tl, p->ix, pn, pd, ph, pf);
    if ((o = mem_find(p, id, &isf)) == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    if (pn)
        *pn = SysAllocString(nm_of(p->tl, W(p->b, o + 4)));
    if (pd) {                                   /* Hilfetext: Versatz im Block */
        WORD hs = W(p->b, o + (isf ? 0x0C : 0x10));
        *pd = 0;
        if (hs != 0xFFFF)
            *pd = h_dec(p->tl, p->b + p->base + hs, 0xFFFF);
    }
    if (ph) {                                   /* Hilfekontext: Basis im */
        WORD hc = W(p->b, o + (isf ? 0x0A : 0x0E));  /* Typ +- Abstand */
        DWORD hb = D(p->b, p->tail + 0x18);
        *ph = hc == 0xFFFE ? 0 : (hc & 3) == 1 ? hb + (hc >> 2) : (hc & 3) == 3 ? hb - (hc >> 2)
              : D(p->b, p->base + hc);          /* gerade: DWORD im Block */
    }
    if (pf)
        *pf = p->tl->hf[0] ? SysAllocString(p->tl->hf) : 0;
    return S_OK;
}
/* Verweis h: n-ter Eintrag der Verweistabelle "*\Rxxxx*#n" */
static HRES ti_reftinfo(PTI p, DWORD h, PUNK FAR *pp)
{
    const BYTE FAR *b = p->b;
    WORD r = (WORD)h / 4, q, cnt, i, lo = 0xFFFF, tn = 0;
    LPCSTR s;
    *pp = 0;
    if (h == HREF_SELF) {                       /* Anwendungsobjekt: sich selbst */
        p->refs++;
        *pp = (PUNK)p;
        return S_OK;
    }
    if (h == 0xFFFFFFFFUL || p->href == 0xFFFF)
        return TYPE_E_ELEMENTNOTFOUND;
    q = p->href;
    cnt = (WORD)D(b, q + 0x44) / 8;
    if (r >= cnt)
        return TYPE_E_ELEMENTNOTFOUND;
    q += 0x48 + cnt * 8 + 7;
    for (i = 0; i < r; i++)
        q += 2 + W(b, q);
    s = (LPCSTR)(b + q + 2);
    if (s[0] != '*' || s[1] != '\\' || s[2] != 'R')
        return TYPE_E_ELEMENTNOTFOUND;
    for (s += 3; *s && *s != '*'; s++) {
        BYTE c = *s | 32;
        lo = (lo == 0xFFFF && c != 'f' ? 0 : lo) << 4;
        lo |= c >= 'a' ? c - 'a' + 10 : c - '0';
    }
    if (s[0] != '*' || s[1] != '#')
        return TYPE_E_ELEMENTNOTFOUND;
    for (s += 2; *s >= '0' && *s <= '9' || (*s | 32) >= 'a' && (*s | 32) <= 'f'; s++) {
        BYTE c = *s | 32;
        tn = tn * 16 + (c >= 'a' ? c - 'a' + 10 : c - '0');
    }
    if (lo == 0xFFFF)                           /* eigene Bibliothek     */
        return ti_get(p->tl, tn, pp);
    {                                           /* "*\G{guid}#maj.min#lcid#Pfad#Name" */
        PTL l = p->tl;
        LPCSTR g = nm_of(l, lo);
        WORD k;
        for (k = 0; k < NEXT && l->ext[k] && l->exo[k] != lo; k++)
            ;
        if (k == NEXT)
            return TYPE_E_LIBNOTREGISTERED;
        if (!l->ext[k]) {
            GUID16 id;
            char tmp[40], path[128];
            WORD maj = 0, min = 0, j, z;
            PUNK x = 0;
            if (g[0] != '*' || g[1] != '\\' || g[2] != 'G')
                return TYPE_E_LIBNOTREGISTERED;
            fmemcpy(tmp, g + 3, 38);
            tmp[38] = 0;
            if (CLSIDFromString(tmp, &id))
                return TYPE_E_LIBNOTREGISTERED;
            g += 3 + 38;
            if (*g == '#')
                g++;
            while (*g >= '0' && *g <= '9')
                maj = maj * 10 + *g++ - '0';
            if (*g == '.')
                g++;
            while (*g >= '0' && *g <= '9')
                min = min * 10 + *g++ - '0';
            while (*g && *g != '#')
                g++;
            if (*g)
                g++;
            while (*g && *g != '#')             /* lcid                  */
                g++;
            if (*g)
                g++;
            for (j = 0; *g && *g != '#' && j < sizeof(path) - 1; j++)
                path[j] = *g++;
            path[j] = 0;
            if (LoadRegTypeLib(&id, maj, min, 0, &x)) {
                for (z = j; z && path[z - 1] != '\\'; z--)
                    ;
                if (LoadTypeLib(path + z, &x))
                    return TYPE_E_LIBNOTREGISTERED;
            }
            l->ext[k] = (PTL)x;
            l->exo[k] = lo;
        }
        {
            WORD w[6];
            w[2] = tn;
            w[3] = OFFOF(pp); w[4] = SELOF(pp);
            return ole_meth((PUNK)l->ext[k], 4, 5, w);
        }
    }
}
static HRES APIC ti_reftinf(PUNK t, DWORD h, PUNK FAR *pp)
{
    if (!pp)
        return E_INVALIDARG;
    return ti_reftinfo(ti_of(t), h, pp);
}
static HRES APIC ti_ctl(PUNK t, PUNK FAR *pp, WORD FAR *pi)
{
    PTI p = ti_of(t);
    if (pp) {
        *pp = (PUNK)p->tl;
        p->tl->refs++;
    }
    if (pi)
        *pi = p->ix;
    return S_OK;
}
static HRES APIC ti_comp(PUNK t, PUNK FAR *pp)
{
    PTI p = ti_of(t);
    if (!pp)
        return E_INVALIDARG;
    p->refs++;
    *pp = (PUNK)&p->vc;
    return S_OK;
}
static HRES APIC ti_ni(PUNK t)
{
    (void)t;
    glogfn(k_tl_ni, 0x101);
    return E_NOTIMPL;
}
/* DLL-Eintrag einer Modulfunktion (SLTG, an VBADE.OLB gegen WfW gemessen):
   hinter dem Tail (0x36 Byte) ein Kopf "ME" (0x15 Byte), danach je Funktion
   16 Byte an der Stelle vtblpos: WORD 1 (nach Nummer), WORD DLL-Name in der
   Namenstabelle, WORD Nummer. Eintraege nach Namen kennt keine Office-Bibliothek. */
static WORD dll_ent(PTI p, long id, WORD ik, WORD FAR *pdll, WORD FAR *pord)
{
    const BYTE FAR *b = p->b;
    WORD k, o, e;
    if (p->kind != TK_MODULE)
        return 1;
    for (k = 0; k < p->nf; k++) {
        o = fn_at(p, k);
        if (o == 0xFFFF || (long)D(b, o + 6) != id || ((b[o + 1] >> 4) & ik) == 0)
            continue;
        if (W(b, p->tail + 0x36) != 0x454D)     /* "ME"                  */
            return 2;
        e = p->tail + 0x4B + W(b, o + 0x14);
        if (W(b, e) != 1)
            return 2;
        *pdll = W(b, e + 2);
        *pord = W(b, e + 4);
        return 0;
    }
    return 2;
}
static HRES APIC ti_dllent(PUNK t, long id, WORD ik, BSTR FAR *pdll, BSTR FAR *pnm,
                           WORD FAR *pord)
{
    PTI p = ti_of(t);
    WORD dl, od, f = dll_ent(p, id, ik, &dl, &od);
    if (f == 1)
        return TYPE_E_BADMODULEKIND;
    if (f)
        return TYPE_E_ELEMENTNOTFOUND;
    if (pdll)
        *pdll = SysAllocString(nm_of(p->tl, dl));
    if (pnm)
        *pnm = 0;
    if (pord)
        *pord = od;
    tl_tr('e', nm_of(p->tl, dl), 0, od);
    return S_OK;
}
static HRES APIC ti_addr(PUNK t, long id, WORD ik, void FAR * FAR *pv)
{
    PTI p = ti_of(t);
    WORD dl, od, h, f;
    DWORD a;
    if (!pv)
        return E_INVALIDARG;
    *pv = 0;
    if (p->kind == TK_COCLASS && id == -2L) {   /* Anwendungsobjekt: fester */
        *pv = &p->tl->aobj;                     /* Platz je Bibliothek (WfW) */
        return S_OK;
    }
    f = dll_ent(p, id, ik, &dl, &od);
    if (f == 1)
        return TYPE_E_BADMODULEKIND;
    if (f)
        return TYPE_E_ELEMENTNOTFOUND;
    if ((h = LoadLibrary(nm_of(p->tl, dl))) < 32)
        return STG_E_FILENOTFOUND;              /* WfW: 80030002         */
    if ((a = GetProcAddress(h, (LPCSTR)MAKELONG(od, 0))) == 0)
        return TYPE_E_DLLFUNCTIONNOTFOUND;
    *pv = (void FAR *)a;
    tl_tr('a', nm_of(p->tl, dl), a, od);
    return S_OK;
}
static HRES APIC ti_inst(PUNK t)
{
    (void)t;
    glogfn(k_tl_ni, 0x116);
    return E_NOTIMPL;
}
static void APIC ti_rela(PUNK t, void FAR *x) { (void)t; t_free(x); }

/* ---- ITypeComp eines Typs: Funktionen, Variablen, dann die Basen ---- */
static HRES tc_tqi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    return ti_qi((PUNK)tc_ti(t), r, pv);
}
static HRES APIC tc_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    return tc_tqi(t, r, pv);
}
static DWORD APIC tc_add(PUNK t) { return ti_add((PUNK)tc_ti(t)); }
static DWORD APIC tc_rel(PUNK t) { return ti_rel((PUNK)tc_ti(t)); }
/* Bind in einem Typ: 1 = gefunden */
static int ti_bind(PTI p, LPCSTR nm, WORD fl, PUNK FAR *pti, WORD FAR *pdk, void FAR * FAR *pbp,
                   HRES *pr)
{
    WORD k, o;
    for (k = 0; k < p->nf; k++) {
        o = fn_at(p, k);
        if (o == 0xFFFF || fstricmp(nm_of(p->tl, W(p->b, o + 4)), nm))
            continue;
        if (fl && !((p->b[o + 1] >> 4) & fl)) {
            *pr = TYPE_E_TYPEMISMATCH;          /* Ausgaben unberuehrt   */
            return 1;
        }
        if ((*pr = ti_fdesc((PUNK)p, k, pbp)) == S_OK) {
            *pdk = 1;                           /* DESCKIND_FUNCDESC     */
            p->refs++;
            *pti = (PUNK)p;
        }
        return 1;
    }
    for (k = 0; k < p->nv; k++) {
        o = var_at(p, k);
        if (o == 0xFFFF || fstricmp(nm_of(p->tl, W(p->b, o + 4)), nm))
            continue;
        if ((*pr = ti_vdesc((PUNK)p, k, pbp)) == S_OK) {
            *pdk = 2;                           /* DESCKIND_VARDESC      */
            p->refs++;
            *pti = (PUNK)p;
        }
        return 1;
    }
    for (k = 0; k < p->ni; k++) {
        PTI q = ti_base(p, k);
        int f = 0;
        if (q && q->vt == ti_vtp[0])
            f = ti_bind(q, nm, fl, pti, pdk, pbp, pr);
        ti_put((PUNK)q);
        if (f)
            return 1;
    }
    return 0;
}
static HRES APIC tc_bind(PUNK t, LPSTR nm, DWORD hash, WORD fl, PUNK FAR *pti, WORD FAR *pdk,
                         void FAR * FAR *pbp)
{
    HRES r = S_OK;
    PUNK u = 0;
    WORD dk = 0;
    void FAR *bp = 0;
    (void)hash;
    if (!nm || !pti || !pdk || !pbp)
        return E_INVALIDARG;
    ti_bind(tc_ti(t), nm, fl, &u, &dk, &bp, &r);
    tl_tr('t', nm, r, dk);
    if (r == TYPE_E_TYPEMISMATCH)
        return r;
    *pti = u;
    *pdk = dk;
    *pbp = bp;
    return r;
}
static HRES APIC tc_bindt(PUNK t, LPSTR nm, DWORD hash, PUNK FAR *pti, PUNK FAR *ptc)
{
    (void)t; (void)nm; (void)hash;
    if (pti)
        *pti = 0;
    if (ptc)
        *ptc = 0;
    return S_OK;
}

static void (__far * const __far ti_vt[])() = {
    (void (__far *)())ti_qi, (void (__far *)())ti_add, (void (__far *)())ti_rel,
    (void (__far *)())ti_attr,      /* 3 GetTypeAttr          */
    (void (__far *)())ti_comp,      /* 4 GetTypeComp          */
    (void (__far *)())ti_fdesc,     /* 5 GetFuncDesc          */
    (void (__far *)())ti_vdesc,     /* 6 GetVarDesc           */
    (void (__far *)())ti_names,     /* 7 GetNames             */
    (void (__far *)())ti_reftype,   /* 8 GetRefTypeOfImplType */
    (void (__far *)())ti_implfl,    /* 9 GetImplTypeFlags     */
    (void (__far *)())ti_ids,       /* 10 GetIDsOfNames       */
    (void (__far *)())ti_inv,       /* 11 Invoke              */
    (void (__far *)())ti_doc,       /* 12 GetDocumentation    */
    (void (__far *)())ti_dllent,    /* 13 GetDllEntry         */
    (void (__far *)())ti_reftinf,   /* 14 GetRefTypeInfo      */
    (void (__far *)())ti_addr,      /* 15 AddressOfMember     */
    (void (__far *)())ti_inst,      /* 16 CreateInstance      */
    (void (__far *)())ti_ni,        /* 17 GetMops             */
    (void (__far *)())ti_ctl,       /* 18 GetContainingTypeLib */
    (void (__far *)())ti_rela,      /* 19 ReleaseTypeAttr     */
    (void (__far *)())ti_relf,      /* 20 ReleaseFuncDesc     */
    (void (__far *)())ti_relv       /* 21 ReleaseVarDesc      */
};
static void (__far * const __far tc_vt[])() = {
    (void (__far *)())tc_qi, (void (__far *)())tc_add, (void (__far *)())tc_rel,
    (void (__far *)())tc_bind, (void (__far *)())tc_bindt
};
static const void __far *const __far ti_vtp[2] = { ti_vt, tc_vt };

/* ===================== ITypeLib ========================================= */
static PTL tl_of(PUNK t) { return (PTL)t; }
static PTL lc_tl(PUNK t) { return (PTL)((BYTE FAR *)t - 4); }
static HRES APIC tl_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    PTL l = tl_of(t);
    if (!pv)
        return E_INVALIDARG;
    if (ole_isiid(r, IID_IUNKNOWN) || iid_is(r, IID_ITYPELIB))
        *pv = l;
    else if (iid_is(r, IID_ITYPECOMP))
        *pv = &l->vc;
    else {
        *pv = 0;
        return E_NOINTERFACE;
    }
    l->refs++;
    return S_OK;
}
static DWORD APIC tl_add(PUNK t) { return ++tl_of(t)->refs; }
static DWORD APIC tl_rel(PUNK t)
{
    PTL l = tl_of(t);
    if (--l->refs)
        return l->refs;
    tl_free(l);
    return 0;
}
static WORD APIC tl_cnt(PUNK t) { return tl_of(t)->n; }
static HRES APIC tl_gti(PUNK t, WORD i, PUNK FAR *pp)
{
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    return ti_get(tl_of(t), i, pp);
}
static HRES APIC tl_gtt(PUNK t, WORD i, WORD FAR *pk)
{
    PTL l = tl_of(t);
    OTI o;
    if (!pk)
        return E_INVALIDARG;
    if (i >= l->n)
        return TYPE_E_ELEMENTNOTFOUND;
    oti_rd(l, l->oti[i], &o);
    *pk = o.kind;
    return S_OK;
}
static HRES APIC tl_gtig(PUNK t, const GUID16 FAR *g, PUNK FAR *pp)
{
    PTL l = tl_of(t);
    WORD i;
    OTI o;
    if (!pp || !g)
        return E_INVALIDARG;
    *pp = 0;
    for (i = 0; i < l->n; i++) {
        oti_rd(l, l->oti[i], &o);
        if (!ole_gcmp(o.g, g))
            return ti_get(l, i, pp);
    }
    return TYPE_E_ELEMENTNOTFOUND;
}
static HRES APIC tl_attr(PUNK t, void FAR * FAR *pp)
{
    PTL l = tl_of(t);
    BYTE FAR *a;
    if (!pp)
        return E_INVALIDARG;
    if (!(a = (BYTE FAR *)t_alloc(28)))
        return E_OUTOFMEMORY;
    fmemcpy(a, &l->guid, 16);
    /* Sprache nur, wenn neutral (Untersprache 0), sonst 0 */
    *(DWORD FAR *)(a + 16) = (l->rlcid >> 10) ? 0 : l->rlcid;
    *(WORD FAR *)(a + 20) = l->sysk;
    *(WORD FAR *)(a + 22) = l->maj;
    *(WORD FAR *)(a + 24) = l->min;
    *(WORD FAR *)(a + 26) = l->flags;
    *pp = a;
    return S_OK;
}
static HRES APIC tl_comp(PUNK t, PUNK FAR *pp)
{
    PTL l = tl_of(t);
    if (!pp)
        return E_INVALIDARG;
    l->refs++;
    *pp = (PUNK)&l->vc;
    return S_OK;
}
static HRES tl_doc(PUNK t, short ix, BSTR FAR *pn, BSTR FAR *pd, DWORD FAR *ph, BSTR FAR *pf)
{
    PTL l = tl_of(t);
    if (ix == -1) {
        if (pn)
            *pn = SysAllocString(nm_of(l, W(l->lb, 4)));
        if (pd)
            *pd = b_pfx(l->lb + l->ldoc);
        if (ph)
            *ph = l->lhc;
    } else {
        OTI o;
        if ((WORD)ix >= l->n)
            return TYPE_E_ELEMENTNOTFOUND;
        oti_rd(l, l->oti[ix], &o);
        if (pn)
            *pn = SysAllocString(nm_of(l, o.name));
        if (pd)
            *pd = h_dec(l, l->lb + o.hs, o.hn);
        if (ph)
            *ph = o.hc;
    }
    if (pf)
        *pf = l->hf[0] ? SysAllocString(l->hf) : 0;
    return S_OK;
}
static HRES APIC tl_gdoc(PUNK t, short ix, BSTR FAR *pn, BSTR FAR *pd, DWORD FAR *ph,
                         BSTR FAR *pf)
{
    return tl_doc(t, ix, pn, pd, ph, pf);
}
/* Name in der Bibliothek (Typ oder Mitglied)? Schreibt die Schreibweise
   der Bibliothek zurueck. Bei Typ: *pt = Index, *pm = FFFF; bei
   Mitglied: Typ und Nummer (Funktionen, dann Variablen) */
static int tl_look(PTL l, LPSTR nm, WORD from, WORD *pt, WORD *pm)
{
    WORD i, k, o;
    for (i = from; i < l->n; i++) {
        OTI ot;
        PUNK u = 0;
        PTI p;
        oti_rd(l, l->oti[i], &ot);
        if (!fstricmp(nm_of(l, ot.name), nm)) {
            *pt = i;
            *pm = 0xFFFF;
            fstrncpy(nm, nm_of(l, ot.name), fstrlen(nm) + 1);
            return 1;
        }
        if (ti_get(l, i, &u))
            continue;
        p = (PTI)u;
        for (k = 0; k < p->nf + p->nv; k++) {
            o = k < p->nf ? fn_at(p, k) : var_at(p, k - p->nf);
            if (o != 0xFFFF && !fstricmp(nm_of(l, W(p->b, o + 4)), nm)) {
                fstrncpy(nm, nm_of(l, W(p->b, o + 4)), fstrlen(nm) + 1);
                *pt = i;
                *pm = k;
                ti_put(u);
                return 1;
            }
        }
        ti_put(u);
    }
    return 0;
}
static HRES APIC tl_isname(PUNK t, LPSTR nm, DWORD hash, short FAR *pf)
{
    WORD ti, m;
    (void)hash;
    if (!nm || !pf)
        return E_INVALIDARG;
    *pf = (short)tl_look(tl_of(t), nm, 0, &ti, &m);
    tl_tr('i', nm, 0, *pf);
    return S_OK;
}
static HRES APIC tl_find(PUNK t, LPSTR nm, DWORD hash, PUNK FAR *pti, long FAR *pid,
                         WORD FAR *pc)
{
    PTL l = tl_of(t);
    WORD c = 0, i = 0, ty, m;
    (void)hash;
    if (!nm || !pti || !pid || !pc)
        return E_INVALIDARG;
    while (c < *pc && tl_look(l, nm, i, &ty, &m)) {
        PUNK u = 0;
        PTI p;
        if (ti_get(l, ty, &u))
            break;
        p = (PTI)u;
        pti[c] = u;
        if (m == 0xFFFF)
            pid[c] = -1L;
        else if (m < p->nf)
            pid[c] = D(p->b, fn_at(p, m) + 6);
        else
            pid[c] = D(p->b, var_at(p, m - p->nf) + 10);
        c++;
        i = ty + 1;
    }
    *pc = c;
    tl_tr('f', nm, 0, c);
    return S_OK;
}
static void APIC tl_rela(PUNK t, void FAR *x) { (void)t; t_free(x); }

/* ---- ITypeComp der Bibliothek: Mitglieder von Modulen und Aufzaehlungen,
   dann Typnamen ---- */
static HRES APIC lc_qi(PUNK t, const GUID16 FAR *r, void FAR * FAR *pv)
{
    return tl_qi((PUNK)lc_tl(t), r, pv);
}
static DWORD APIC lc_add(PUNK t) { return tl_add((PUNK)lc_tl(t)); }
static DWORD APIC lc_rel(PUNK t) { return tl_rel((PUNK)lc_tl(t)); }
/* Objekt der Anwendung (Coclass mit TYPEFLAG_FAPPOBJECT): Nummer, FFFF */
static WORD tl_appobj(PTL l)
{
    WORD i;
    for (i = 0; i < l->n; i++) {
        OTI o;
        oti_rd(l, l->oti[i], &o);
        if (o.kind == TK_COCLASS && (((BYTE FAR *)MKFP(l->tsel[i], 0))[0x1A] & 0x08))
            return i;
    }
    return 0xFFFF;
}
static HRES APIC lc_bind(PUNK t, LPSTR nm, DWORD hash, WORD fl, PUNK FAR *pti, WORD FAR *pdk,
                         void FAR * FAR *pbp)
{
    PTL l = lc_tl(t);
    WORD i;
    HRES r = S_OK;
    PUNK u = 0;
    WORD dk = 0;
    void FAR *bp = 0;
    (void)hash;
    if (!nm || !pti || !pdk || !pbp)
        return E_INVALIDARG;
    /* Mitglieder von Modulen und Aufzaehlungen */
    for (i = 0; i < l->n; i++) {
        OTI o;
        PUNK v = 0;
        int f;
        oti_rd(l, l->oti[i], &o);
        if (o.kind != TK_MODULE && o.kind != TK_ENUM)
            continue;
        if (ti_get(l, i, &v))
            continue;
        f = ti_bind((PTI)v, nm, fl, &u, &dk, &bp, &r);
        ti_put(v);
        if (f)
            goto done;
    }
    /* Mitglieder des Anwendungsobjekts: DESCKIND_IMPLICITAPPOBJ mit der
       Coclass (Excel: "Range" -> _ExcelApplication) */
    if ((i = tl_appobj(l)) != 0xFFFF && !ti_get(l, i, &u)) {
        PTI c = (PTI)u, q = ti_base(c, 0);
        PUNK x = 0;
        WORD d2 = 0;
        void FAR *b2 = 0;
        int f = q && q->vt == ti_vtp[0] && ti_bind(q, nm, fl, &x, &d2, &b2, &r);
        if (f && r == S_OK) {
            ti_put(x);
            if (b2)
                (d2 == 1 ? ti_relf : ti_relv)((PUNK)q, b2);
        }
        ti_put((PUNK)q);
        if (f) {
            if (r != S_OK) {
                ti_put(u);
                u = 0;
                goto done;
            }
            /* WfW: die Beschreibung ist nicht die des Mitglieds, sondern
               eine statische Variable (Kennung -2) vom Typ Zeiger auf die
               Coclass selbst (hreftype 30004h) - VBA holt darueber das
               Anwendungsobjekt */
            if ((bp = t_alloc(28 + 6)) == 0) {
                ti_put(u);
                u = 0;
                r = E_OUTOFMEMORY;
                goto done;
            }
            {
                BYTE FAR *vd = (BYTE FAR *)bp;
                *(long FAR *)vd = -2L;
                *(BYTE FAR * FAR *)(vd + 12) = vd + 28;
                *(WORD FAR *)(vd + 16) = VT_PTR;
                *(WORD FAR *)(vd + 26) = 1;     /* VAR_STATIC            */
                *(DWORD FAR *)(vd + 28) = HREF_SELF;
                *(WORD FAR *)(vd + 32) = VT_USERDEFINED;
            }
            dk = 4;
            goto done;
        }
        ti_put(u);
        u = 0;
    }
    /* Namen von Modulen: DESCKIND_TYPECOMP */
    for (i = 0; i < l->n; i++) {
        OTI o;
        PUNK v = 0;
        oti_rd(l, l->oti[i], &o);
        if ((o.kind != TK_MODULE && o.kind != TK_ENUM) || fstricmp(nm_of(l, o.name), nm))
            continue;
        if (!ti_get(l, i, &v)) {
            dk = 3;
            bp = &((PTI)v)->vc;
        }
        break;
    }
done:
    tl_tr('l', nm, r, dk);
    if (r == TYPE_E_TYPEMISMATCH)
        return r;
    *pti = u;
    *pdk = dk;
    *pbp = bp;
    return r;
}
static HRES APIC lc_bindt(PUNK t, LPSTR nm, DWORD hash, PUNK FAR *pti, PUNK FAR *ptc)
{
    PTL l = lc_tl(t);
    WORD i;
    (void)hash;
    if (!nm || !pti || !ptc)
        return E_INVALIDARG;
    *pti = 0;
    *ptc = 0;
    for (i = 0; i < l->n; i++) {
        OTI o;
        oti_rd(l, l->oti[i], &o);
        if (!fstricmp(nm_of(l, o.name), nm)) {
            tl_tr('T', nm, 0, i);
            return ti_get(l, i, pti);
        }
    }
    tl_tr('T', nm, 0, 0xFFFF);
    return S_OK;
}
static HRES APIC tl_ni(PUNK t)
{
    (void)t;
    glogfn(k_tl_ni, 0x200);
    return E_NOTIMPL;
}

static void (__far * const __far tl_vt[])() = {
    (void (__far *)())tl_qi, (void (__far *)())tl_add, (void (__far *)())tl_rel,
    (void (__far *)())tl_cnt,       /* 3 GetTypeInfoCount     */
    (void (__far *)())tl_gti,       /* 4 GetTypeInfo          */
    (void (__far *)())tl_gtt,       /* 5 GetTypeInfoType      */
    (void (__far *)())tl_gtig,      /* 6 GetTypeInfoOfGuid    */
    (void (__far *)())tl_attr,      /* 7 GetLibAttr           */
    (void (__far *)())tl_comp,      /* 8 GetTypeComp          */
    (void (__far *)())tl_gdoc,      /* 9 GetDocumentation     */
    (void (__far *)())tl_isname,    /* 10 IsName              */
    (void (__far *)())tl_find,      /* 11 FindName            */
    (void (__far *)())tl_rela,      /* 12 ReleaseTLibAttr     */
    (void (__far *)())tl_ni
};
static void (__far * const __far lc_vt[])() = {
    (void (__far *)())lc_qi, (void (__far *)())lc_add, (void (__far *)())lc_rel,
    (void (__far *)())lc_bind, (void (__far *)())lc_bindt
};
static const void __far *const __far tl_vtp[2] = { tl_vt, lc_vt };

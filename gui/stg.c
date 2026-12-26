/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE 2 Stufe 2: STORAGE.DLL (Verbunddateien, IStorage,
 * IStream, IEnumSTATSTG) und die Speicherstroeme aus OLE2.DLL
 * (CreateStreamOnHGlobal, CreateILockBytesOnHGlobal), dazu die kleinen
 * Helfer ReadClassStg & Co. und Read/WriteFmtUserTypeStg.
 * docs/GUI-WIN16.md "OLE 2 Stufe 2".
 *
 * Herkunft: Dateiformat nach der offenen Beschreibung von Microsoft
 * ([MS-CFB] Compound File Binary File Format, Version 3 mit 512-Byte-
 * Sektoren; lesen auch Version 4) und [MS-OLEDS] 2.3.8 fuer den Strom
 * "\1CompObj"; Ablauf beim Lesen und die Kopfwerte nachgelesen in
 * Wine-20020228 dlls/ole32/storage.c und storage32.c (X11-Lizenz). Der
 * Code ist eigen.
 *
 * Bauart (bewusst einfach): die ganze Datei liegt im Speicher. Beim
 * Oeffnen wird sie gelesen (ein Knoten je Element, Daten je Strom in
 * einem globalen Block der Task), beim Commit der Wurzel und bei ihrem
 * letzten Release neu und zusammenhaengend geschrieben (Rot-Schwarz-Baum
 * je Speicher ausgeglichen, Stroeme unter 4096 Byte im Ministrom).
 * Direkt- und Transaktionsmodus unterscheiden sich nur bei Revert der
 * Wurzel (Transaktion: neu laden). Freigabemodi (STGM_SHARE_*) siehe
 * sh_open; STGM_CONVERT wird nicht nachgebildet.
 *
 * 16 Bit: Namen sind ANSI (char), Methoden FAR CDECL mit dem Objekt
 * zuerst, (U)LARGE_INTEGER als Wert = zwei DWORD auf dem Stapel.
 */
#include "gui.h"
#include "ole2.h"

WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lcreat(LPCSTR name, WORD attr);
WORD  API f_shut(WORD h);
WORD  API f_own(WORD h);                /* krnl.c: haelt die GUI offen */
WORD  API _lwrite(WORD h, LPCSTR p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);
DWORD API _hread(WORD h, void FAR *p, DWORD n);
DWORD API _hwrite(WORD h, const void FAR *p, DWORD n);
WORD  API OpenFile(LPCSTR name, BYTE FAR *of, WORD st);
WORD  API GetTempFileName(BYTE drv, LPCSTR pre, WORD uniq, LPSTR buf);
WORD  API RegisterClipboardFormat(LPCSTR s);
short API GetClipboardFormatName(WORD f, LPSTR s, short n);

#define ENDCHAIN 0xFFFFFFFEUL
#define FATSECT  0xFFFFFFFDUL
#define DIFSECT  0xFFFFFFFCUL
#define FREESECT 0xFFFFFFFFUL
#define NOSTREAM 0xFFFFFFFFUL
#define NONE     0xFFFFu
#define BADSECT(s) ((s) >= 0xFFFFFFFAUL)

#define STGM_RW(m)      (((WORD)(m) & 3) != 0)
#define STGM_CREATE     0x00001000UL
#define STGM_TRANSACTED 0x00010000UL
/* Speicher aenderbar? Lesend mit Transaktion geoeffnet: ja, nur im
   Speicher, erst Commit scheitert (R_SHR; Excel 5 holt _VBA_PROJECT einer
   schreibgeschuetzten Mappe mit Schreibrecht) */
#define STGM_CHG(m)     (STGM_RW(m) || ((m) & STGM_TRANSACTED))
#define STGM_DELREL     0x04000000UL

/* ---- Knoten: ein Element der Datei (Wurzel 0, Speicher, Strom) ---- */
struct nd {
    char  name[32];
    BYTE  type, x;                      /* 0 frei, 1 Speicher, 2 Strom, 5 Wurzel */
    WORD  parent, child, next;          /* Kinder als Liste             */
    GUID16 clsid;
    DWORD state;
    DWORD ct[2], mt[2];                 /* FILETIME                     */
    DWORD size, cap;                    /* Strom: Laenge, Platz in h    */
    WORD  h;                            /* Daten (globaler Block)       */
    WORD  dx;
};
#define NDMAX 700

/* ---- geoeffnete Verbunddatei ---- */
struct df {
    BYTE  used, dirty;
    WORD  refs, gen;                    /* gen: neu bei Revert          */
    WORD  fh;                           /* Datei oder FFFFh             */
    PUNK  lb;                           /* oder ILockBytes              */
    WORD  hn, cap;                      /* Knotentabelle                */
    DWORD mode;
    WORD  hpath;                        /* voller Name                  */
    int   task;
    WORD  hinst;
};
#define NDF 16
static struct df __far dft[NDF];

/* ---- Objekte (Schnittstellen), ein Vorrat fuer alle Tasks ---- */
struct ob {
    void FAR *vt;
    BYTE  kind, fl;                     /* fl 1: Block beim Release frei */
    WORD  refs;
    WORD  d, n, gen;                    /* Datei, Knoten                */
    DWORD pos;                          /* Strom: Stelle; Aufz.: Knoten */
    WORD  h;                            /* Speicherstrom: Block         */
    DWORD size, cap;
    DWORD mode;
    int   task;
    WORD  hinst;
};
#define K_STG  1
#define K_STM  2
#define K_ENUM 3
#define K_HSTM 4
#define K_HLB  5
#define NOB 400
static WORD ob_sel;
static void FAR *vt_of[6];
static void vt_init(void);
typedef struct ob FAR *OB;

static int stale(int t, WORD hi)                /* Task beendet?         */
{
    return t < 0 || t >= NWT || !wt[t].used || wt[t].hinst != hi;
}
static WORD cur_hinst(void) { return cur_task >= 0 ? wt[cur_task].hinst : 0; }

/* ---- Speicher: grosse Bloecke liegen in Kacheln im Abstand 8 ---- */
static BYTE FAR *hp(WORD h, DWORD off)
{
    return (BYTE FAR *)MKFP(SELOF((void FAR *)GlobalLock(h)) + (WORD)(off >> 16) * 8,
                            (WORD)off);
}
static void hzero(WORD h, DWORD off, DWORD n)
{
    while (n) {
        DWORD k = 0x10000UL - (WORD)off;
        if (k > 0x8000UL)
            k = 0x8000UL;
        if (k > n)
            k = n;
        fmemset(hp(h, off), 0, (WORD)k);
        off += k;
        n -= k;
    }
}
static WORD grow(WORD h, DWORD FAR *cap, DWORD need)    /* 0: kein Speicher */
{
    DWORD c = *cap;
    if (h && need <= c)
        return h;
    if (c < 512)
        c = 512;
    while (c < need)
        c <<= 1;
    h = h ? GlobalReAlloc(h, c, 0x42) : GlobalAlloc(0x42, c);
    if (h)
        *cap = c;
    return h;
}

/* ---- Knotentabelle ---- */
static struct nd FAR *ND(WORD d, WORD i)
{
    return (struct nd FAR *)MKFP(SELOF((void FAR *)GlobalLock(dft[d].hn)),
                                 i * sizeof(struct nd));
}
static WORD nd_new(WORD d, WORD par, LPCSTR name, BYTE type)
{
    struct df FAR *f = &dft[d];
    struct nd FAR *n;
    WORD i;
    for (i = 0; i < f->cap; i++)
        if (!ND(d, i)->type)
            break;
    if (i == f->cap) {
        WORD nc = f->cap ? f->cap * 2 : 16, h;
        if (nc > NDMAX)
            nc = NDMAX;
        if (i >= nc)
            return NONE;
        h = f->hn ? GlobalReAlloc(f->hn, (DWORD)nc * sizeof(struct nd), 0x42)
                  : GlobalAlloc(0x42, (DWORD)nc * sizeof(struct nd));
        if (!h)
            return NONE;
        f->hn = h;
        fmemset(ND(d, f->cap), 0, (nc - f->cap) * sizeof(struct nd));
        f->cap = nc;
    }
    n = ND(d, i);
    fmemset(n, 0, sizeof(struct nd));
    fstrncpy(n->name, name, 32);
    n->type = type;
    n->parent = par;
    n->child = n->next = NONE;
    if (type != 2) {
        CoFileTimeNow(n->ct);
        n->mt[0] = n->ct[0];
        n->mt[1] = n->ct[1];
    }
    if (par != NONE) {                          /* hinten anhaengen      */
        WORD FAR *pp = &ND(d, par)->child;
        while (*pp != NONE)
            pp = &ND(d, *pp)->next;
        *pp = i;
    }
    return i;
}
static void nd_unlink(WORD d, WORD i)
{
    WORD FAR *pp = &ND(d, ND(d, i)->parent)->child;
    while (*pp != NONE && *pp != i)
        pp = &ND(d, *pp)->next;
    if (*pp == i)
        *pp = ND(d, i)->next;
}
static void nd_free(WORD d, WORD i)             /* Teilbaum              */
{
    WORD c = ND(d, i)->child, nx;
    while (c != NONE) {
        nx = ND(d, c)->next;
        nd_free(d, c);
        c = nx;
    }
    if (ND(d, i)->h)
        GlobalFree(ND(d, i)->h);
    ND(d, i)->h = 0;
    ND(d, i)->type = 0;
}
static WORD nd_find(WORD d, WORD par, LPCSTR name)
{
    WORD c = ND(d, par)->child;
    while (c != NONE && fstricmp(ND(d, c)->name, name))
        c = ND(d, c)->next;
    return c;
}
static void nd_all_free(WORD d)
{
    struct df FAR *f = &dft[d];
    WORD i;
    for (i = 0; i < f->cap; i++)
        if (ND(d, i)->type && ND(d, i)->h)
            GlobalFree(ND(d, i)->h);
    if (f->hn)
        GlobalFree(f->hn);
    f->hn = 0;
    f->cap = 0;
}

/* ---- Quelle: Datei oder ILockBytes ---- */
static HRES src_rd(WORD d, DWORD off, void FAR *p, WORD n)
{
    struct df FAR *f = &dft[d];
    if (f->lb) {
        WORD w[12];
        DWORD got = 0;
        HRES r;
        w[2] = (WORD)off; w[3] = (WORD)(off >> 16); w[4] = 0; w[5] = 0;
        w[6] = OFFOF(p); w[7] = SELOF(p); w[8] = n; w[9] = 0;
        w[10] = OFFOF(&got); w[11] = SELOF(&got);
        r = ole_meth(f->lb, 3, 12, w);
        return r & 0x80000000UL ? r : got == n ? S_OK : STG_E_READFAULT;
    }
    if (_llseek(f->fh, off, 0) != off || _hread(f->fh, p, n) != n)
        return STG_E_READFAULT;
    return S_OK;
}
static HRES src_wr(WORD d, DWORD off, const void FAR *p, WORD n)
{
    struct df FAR *f = &dft[d];
    if (f->lb) {
        WORD w[12];
        DWORD got = 0;
        HRES r;
        w[2] = (WORD)off; w[3] = (WORD)(off >> 16); w[4] = 0; w[5] = 0;
        w[6] = OFFOF(p); w[7] = SELOF(p); w[8] = n; w[9] = 0;
        w[10] = OFFOF(&got); w[11] = SELOF(&got);
        r = ole_meth(f->lb, 4, 12, w);
        return r & 0x80000000UL ? r : got == n ? S_OK : STG_E_WRITEFAULT;
    }
    if (_llseek(f->fh, off, 0) != off || _hwrite(f->fh, p, n) != n)
        return STG_E_MEDIUMFULL;
    return S_OK;
}
static HRES src_trunc(WORD d, DWORD n)
{
    struct df FAR *f = &dft[d];
    if (f->lb) {
        WORD w[6];
        w[2] = (WORD)n; w[3] = (WORD)(n >> 16); w[4] = 0; w[5] = 0;
        return ole_meth(f->lb, 6, 6, w);
    }
    if (_llseek(f->fh, n, 0) != n || _lwrite(f->fh, (LPCSTR)&n, 0))
        return STG_E_WRITEFAULT;
    return S_OK;
}
static DWORD src_len(WORD d)
{
    struct df FAR *f = &dft[d];
    if (f->lb) {
        BYTE st[72];
        WORD w[5];
        fmemset(st, 0, sizeof(st));
        w[2] = OFFOF(st); w[3] = SELOF(st); w[4] = 1;   /* STATFLAG_NONAME */
        ole_meth(f->lb, 9, 5, w);
        return *(DWORD FAR *)(st + 8);
    }
    return _llseek(f->fh, 0, 2);
}

/* ---- Datei lesen ---- */
static const BYTE __far sig[8] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
static BYTE __far hb[512];                      /* Kopf                  */
static WORD hfat;
static DWORD fat_n, ssz;
static BYTE shift;
#define HD(o) (*(DWORD FAR *)(hb + (o)))
#define ED(e, o) (*(DWORD FAR *)((e) + (o)))
#define EW(e, o) (*(WORD FAR *)((e) + (o)))

static DWORD fat_at(DWORD i) { return i < fat_n ? *(DWORD FAR *)hp(hfat, i << 2) : ENDCHAIN; }
static DWORD sec_off(DWORD s) { return (s + 1) << shift; }
static DWORD ch_len(DWORD s, DWORD lim)         /* Sektoren, FFFFFFFFh Fehler */
{
    DWORD k = 0;
    while (!BADSECT(s)) {
        if (++k > lim)
            return 0xFFFFFFFFUL;
        s = fat_at(s);
    }
    return k;
}
static HRES ch_read(WORD d, DWORD s, WORD h, DWORD n)
{
    DWORD off = 0, k;
    HRES r;
    while (off < n) {
        if (BADSECT(s))
            return STG_E_INVALIDHEADER;
        k = n - off;
        if (k > ssz)
            k = ssz;
        if ((r = src_rd(d, sec_off(s), hp(h, off), (WORD)k)) != 0)
            return r;
        off += k;
        s = fat_at(s);
    }
    return S_OK;
}

static HRES df_load(WORD d)
{
    DWORD nfat, dir1, cut, mf1, nmf, dif1, flen, nsec, k, x, dl, mfn = 0, mssz, nde, j;
    WORD hdir = 0, hmf = 0, hms = 0, htmp = 0, hwk = 0, sp, qh, qt, i, ni;
    WORD FAR *stk, FAR *q;
    BYTE FAR *vis, FAR *e;
    struct nd FAR *n;
    HRES r = STG_E_INVALIDHEADER;
    hfat = 0;
    flen = src_len(d);
    if (flen < 512)
        return STG_E_FILEALREADYEXISTS;
    if ((r = src_rd(d, 0, hb, 512)) != 0)
        return r;
    for (i = 0; i < 8; i++)
        if (hb[i] != sig[i])
            return STG_E_FILEALREADYEXISTS;
    r = STG_E_INVALIDHEADER;
    shift = hb[0x1E];
    if ((shift != 9 && shift != 12) || hb[0x20] != 6)
        return r;
    ssz = 1UL << shift;
    nfat = HD(0x2C); dir1 = HD(0x30); cut = HD(0x38);
    mf1 = HD(0x3C); nmf = HD(0x40); dif1 = HD(0x44);
    nsec = (flen + ssz - 1) >> shift;
    if (!nfat || nfat > nsec)
        return r;
    fat_n = nfat << (shift - 2);
    hfat = GlobalAlloc(0x42, nfat << shift);
    htmp = GlobalAlloc(0x42, ssz);
    if (!hfat || !htmp) {
        r = STG_E_INSUFFICIENTMEMORY;
        goto out;
    }
    for (k = 0; k < nfat && k < 109; k++)
        if ((r = src_rd(d, sec_off(HD(0x4C + (WORD)k * 4)), hp(hfat, k << shift), (WORD)ssz)) != 0)
            goto out;
    x = dif1;
    for (j = 0; k < nfat; j++) {                /* DIFAT-Kette           */
        DWORD FAR *dv = (DWORD FAR *)hp(htmp, 0);
        WORD m;
        r = STG_E_INVALIDHEADER;
        if (BADSECT(x) || j > nsec || src_rd(d, sec_off(x), dv, (WORD)ssz))
            goto out;
        for (m = 0; m < (WORD)(ssz >> 2) - 1 && k < nfat; m++, k++)
            if ((r = src_rd(d, sec_off(dv[m]), hp(hfat, k << shift), (WORD)ssz)) != 0)
                goto out;
        x = dv[(WORD)(ssz >> 2) - 1];
    }
    r = STG_E_INVALIDHEADER;
    dl = ch_len(dir1, nsec);
    if (!dl || dl == 0xFFFFFFFFUL)
        goto out;
    if ((hdir = GlobalAlloc(0x42, dl << shift)) == 0) {
        r = STG_E_INSUFFICIENTMEMORY;
        goto out;
    }
    if ((r = ch_read(d, dir1, hdir, dl << shift)) != 0)
        goto out;
    nde = (dl << shift) >> 7;
    if (nde > 9000)
        nde = 9000;
    if (nmf && !BADSECT(mf1)) {                 /* Mini-FAT              */
        k = ch_len(mf1, nsec);
        r = STG_E_INVALIDHEADER;
        if (k == 0xFFFFFFFFUL)
            goto out;
        if (k) {
            if ((hmf = GlobalAlloc(0x42, k << shift)) == 0) {
                r = STG_E_INSUFFICIENTMEMORY;
                goto out;
            }
            if ((r = ch_read(d, mf1, hmf, k << shift)) != 0)
                goto out;
            mfn = (k << shift) >> 2;
        }
    }
    e = hp(hdir, 0);                            /* Wurzel                */
    r = STG_E_INVALIDHEADER;
    if (e[0x42] != 5)
        goto out;
    mssz = ED(e, 0x78);
    if (mssz) {
        if (mssz > flen)
            goto out;
        if ((hms = GlobalAlloc(0x42, mssz)) == 0) {
            r = STG_E_INSUFFICIENTMEMORY;
            goto out;
        }
        if ((r = ch_read(d, ED(e, 0x74), hms, mssz)) != 0)
            goto out;
    }
    r = STG_E_INSUFFICIENTMEMORY;
    if (nd_new(d, NONE, "Root Entry", 5) != 0)
        goto out;
    n = ND(d, 0);
    e = hp(hdir, 0);
    fmemcpy(&n->clsid, e + 0x50, 16);
    n->state = ED(e, 0x60);
    fmemcpy(n->ct, e + 0x64, 16);
    if ((hwk = GlobalAlloc(0x42, nde * 7)) == 0)
        goto out;
    stk = (WORD FAR *)hp(hwk, 0);
    q = stk + (WORD)nde;
    vis = (BYTE FAR *)(q + 2 * (WORD)nde);
    q[0] = 0; q[1] = 0; qh = 0; qt = 1; vis[0] = 1;
    while (qh < qt) {
        WORD de = q[2 * qh], nx = q[2 * qh + 1];
        qh++;
        sp = 0;
        x = ED(hp(hdir, (DWORD)de << 7), 0x4C);
        if (x < nde)
            stk[sp++] = (WORD)x;
        while (sp) {
            BYTE ty;
            WORD l, c;
            char nm[32];
            i = stk[--sp];
            if (vis[i])
                continue;
            vis[i] = 1;
            e = hp(hdir, (DWORD)i << 7);
            ty = e[0x42];
            for (c = 0x44; c <= 0x48; c += 4) {
                x = ED(e, c);
                if (x < nde && !vis[(WORD)x] && sp < (WORD)nde)
                    stk[sp++] = (WORD)x;
            }
            if (ty != 1 && ty != 2)
                continue;
            l = EW(e, 0x40) / 2;
            l = l ? l - 1 : 0;
            if (l > 31)
                l = 31;
            for (c = 0; c < l; c++) {
                WORD u = EW(e, c * 2);
                nm[c] = (char)(u < 256 ? u : '_');
            }
            nm[l] = 0;
            r = STG_E_INSUFFICIENTMEMORY;
            if ((ni = nd_new(d, nx, nm, ty)) == NONE)
                goto out;
            n = ND(d, ni);
            e = hp(hdir, (DWORD)i << 7);
            fmemcpy(&n->clsid, e + 0x50, 16);
            n->state = ED(e, 0x60);
            fmemcpy(n->ct, e + 0x64, 16);
            if (ty == 1) {
                q[2 * qt] = i;
                q[2 * qt + 1] = ni;
                qt++;
                continue;
            }
            k = ED(e, 0x78);                    /* Strom laden           */
            x = ED(e, 0x74);
            if (!k)
                continue;
            r = STG_E_INVALIDHEADER;
            if (k > flen)
                goto out;
            n->h = GlobalAlloc(0x42, k);
            if (!n->h) {
                r = STG_E_INSUFFICIENTMEMORY;
                goto out;
            }
            n->size = n->cap = k;
            if (k < cut) {                      /* im Ministrom          */
                DWORD off = 0, m;
                WORD h = n->h;
                while (off < k) {
                    if (x >= mfn || (x << 6) >= mssz)
                        goto out;
                    m = k - off;
                    if (m > 64)
                        m = 64;
                    if ((x << 6) + m > mssz)
                        goto out;
                    fmemcpy(hp(h, off), hp(hms, x << 6), (WORD)m);
                    off += m;
                    x = *(DWORD FAR *)hp(hmf, x << 2);
                }
            } else if ((r = ch_read(d, x, n->h, k)) != 0)
                goto out;
        }
    }
    r = S_OK;
out:
    if (hfat) GlobalFree(hfat);
    if (htmp) GlobalFree(htmp);
    if (hdir) GlobalFree(hdir);
    if (hmf) GlobalFree(hmf);
    if (hms) GlobalFree(hms);
    if (hwk) GlobalFree(hwk);
    hfat = 0;
    return r;
}

/* ---- Datei schreiben (ganz, zusammenhaengend) ---- */
static BYTE __far wbuf[4096];
static WORD wfill, wd;
static DWORD wpos;
static HRES werr;
static const BYTE __far zero64[64];
static void wflush(void)
{
    if (wfill && !werr)
        werr = src_wr(wd, wpos, wbuf, wfill);
    wpos += wfill;
    wfill = 0;
}
static void wput(const void FAR *p, WORD n)
{
    const BYTE FAR *s = (const BYTE FAR *)p;
    while (n) {
        WORD k = 4096 - wfill;
        if (k > n)
            k = n;
        fmemcpy(wbuf + wfill, s, k);
        wfill += k;
        s += k;
        n -= k;
        if (wfill == 4096)
            wflush();
    }
}
static void wpad(WORD al)
{
    WORD k;
    while ((k = (WORD)(wpos + wfill) & (al - 1)) != 0)
        wput(zero64, al - k > 64 ? 64 : al - k);
}
static void wdw(DWORD v) { wput(&v, 4); }
static void whuge(WORD h, DWORD n)
{
    DWORD off = 0, k;
    while (off < n) {
        k = n - off;
        if (k > 0x10000UL - (WORD)off)
            k = 0x10000UL - (WORD)off;
        if (k > 4096)
            k = 4096;
        wput(hp(h, off), (WORD)k);
        off += k;
    }
}
static void wchain(DWORD start, DWORD cnt)
{
    DWORD j;
    for (j = 0; j < cnt; j++)
        wdw(j + 1 < cnt ? start + j + 1 : ENDCHAIN);
}

static BYTE upc(BYTE c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c != 0xF7 && c != 0xFF) ? c - 0x20 : c;
}
static short cfb_cmp(LPCSTR a, LPCSTR b)        /* erst Laenge, dann gross */
{
    WORD la = fstrlen(a), lb = fstrlen(b), i;
    if (la != lb)
        return la < lb ? -1 : 1;
    for (i = 0; i < la; i++)
        if (upc(a[i]) != upc(b[i]))
            return upc(a[i]) < upc(b[i]) ? -1 : 1;
    return 0;
}
static WORD FAR *s_ord, FAR *s_lt, FAR *s_rt, FAR *s_chd;
static BYTE FAR *s_col;
static WORD build(WORD lo, WORD hi, WORD dep, WORD lv)  /* Positionen lo..hi-1 */
{
    WORD m;
    if (lo >= hi)
        return NONE;
    m = lo + (hi - lo) / 2;
    s_lt[m] = build(lo, m, dep + 1, lv);
    s_rt[m] = build(m + 1, hi, dep + 1, lv);
    s_col[m] = dep >= lv ? 0 : 1;               /* unterste Reihe rot    */
    return m;
}

static HRES df_save(WORD d)
{
    WORD cnt = 1, qi, ht, a, i, j, c, lv;
    DWORD FAR *stt;
    DWORD B = 0, msec = 0, MS, MF, DS, S, F, X, k;
    struct nd FAR *n;
    WORD cap = dft[d].cap;
    if ((ht = GlobalAlloc(0x42, (DWORD)cap * 13)) == 0)
        return STG_E_INSUFFICIENTMEMORY;
    s_ord = (WORD FAR *)hp(ht, 0);
    s_lt = s_ord + cap; s_rt = s_lt + cap; s_chd = s_rt + cap;
    stt = (DWORD FAR *)(s_chd + cap);
    s_col = (BYTE FAR *)(stt + cap);
    s_ord[0] = 0;
    for (qi = 0; qi < cnt; qi++) {              /* Breite zuerst         */
        a = cnt;
        for (c = ND(d, s_ord[qi])->child; c != NONE && cnt < cap; c = ND(d, c)->next)
            s_ord[cnt++] = c;
        for (i = a + 1; i < cnt; i++)           /* sortieren wie [MS-CFB] */
            for (j = i; j > a && cfb_cmp(ND(d, s_ord[j - 1])->name, ND(d, s_ord[j])->name) > 0; j--) {
                c = s_ord[j]; s_ord[j] = s_ord[j - 1]; s_ord[j - 1] = c;
            }
        for (lv = 0; (2u << lv) - 1 <= cnt - a; lv++)
            ;
        s_chd[qi] = build(a, cnt, 0, lv);
    }
    s_col[0] = 1;
    s_lt[0] = s_rt[0] = NONE;
    for (i = 0; i < cnt; i++) {                 /* Platz der Daten       */
        n = ND(d, s_ord[i]);
        stt[i] = n->type == 2 && n->size ? 0 : ENDCHAIN;
        if (n->type != 2 || !n->size)
            continue;
        if (n->size >= 4096) {
            stt[i] = B;
            B += (n->size + 511) >> 9;
        } else {
            stt[i] = msec;
            msec += (n->size + 63) >> 6;
        }
    }
    MS = (msec + 7) >> 3;
    MF = (msec + 127) >> 7;
    DS = (cnt + 3) >> 2;
    S = B + MS + MF + DS;
    for (F = 1;; F++) {
        X = F > 109 ? (F - 109 + 126) / 127 : 0;
        if (F * 128 >= S + F + X)
            break;
    }
    fmemset(hb, 0, 512);                        /* Kopf                  */
    fmemcpy(hb, sig, 8);
    *(WORD FAR *)(hb + 0x18) = 0x3E;
    *(WORD FAR *)(hb + 0x1A) = 3;
    *(WORD FAR *)(hb + 0x1C) = 0xFFFE;
    *(WORD FAR *)(hb + 0x1E) = 9;
    *(WORD FAR *)(hb + 0x20) = 6;
    HD(0x2C) = F;
    HD(0x30) = B + MS + MF;
    HD(0x38) = 4096;
    HD(0x3C) = MF ? B + MS : ENDCHAIN;
    HD(0x40) = MF;
    HD(0x44) = X ? S + F : ENDCHAIN;
    HD(0x48) = X;
    for (i = 0; i < 109; i++)
        HD(0x4C + i * 4) = i < F ? S + i : FREESECT;
    wd = d; wpos = 0; wfill = 0; werr = 0;
    wput(hb, 512);
    for (i = 0; i < cnt; i++) {                 /* grosse Stroeme        */
        n = ND(d, s_ord[i]);
        if (n->type == 2 && n->size >= 4096) {
            whuge(n->h, n->size);
            wpad(512);
        }
    }
    for (i = 0; i < cnt; i++) {                 /* Ministrom             */
        n = ND(d, s_ord[i]);
        if (n->type == 2 && n->size && n->size < 4096) {
            whuge(n->h, n->size);
            wpad(64);
        }
    }
    wpad(512);
    for (i = 0; i < cnt; i++) {                 /* Mini-FAT              */
        n = ND(d, s_ord[i]);
        if (n->type == 2 && n->size && n->size < 4096)
            wchain(stt[i], (n->size + 63) >> 6);
    }
    while ((wpos + wfill) & 511)
        wdw(FREESECT);
    for (i = 0; i < cnt; i++) {                 /* Verzeichnis           */
        BYTE e[128];
        WORD l;
        n = ND(d, s_ord[i]);
        fmemset(e, 0, 128);
        l = fstrlen(n->name);
        for (j = 0; j < l; j++)
            e[j * 2] = n->name[j];
        EW(e, 0x40) = (l + 1) * 2;
        e[0x42] = n->type;
        e[0x43] = s_col[i];
        ED(e, 0x44) = s_lt[i] == NONE ? NOSTREAM : s_lt[i];
        ED(e, 0x48) = s_rt[i] == NONE ? NOSTREAM : s_rt[i];
        ED(e, 0x4C) = n->type == 2 || s_chd[i] == NONE ? NOSTREAM : s_chd[i];
        fmemcpy(e + 0x50, &n->clsid, 16);
        ED(e, 0x60) = n->state;
        if (n->type != 2)
            fmemcpy(e + 0x64, n->ct, 16);
        if (n->type == 2) {
            ED(e, 0x74) = stt[i];
            ED(e, 0x78) = n->size;
        } else if (i == 0) {
            ED(e, 0x74) = MS ? B : ENDCHAIN;
            ED(e, 0x78) = msec << 6;
        }
        wput(e, 128);
    }
    for (i = cnt; i & 3; i++) {                 /* leere Eintraege       */
        BYTE e[128];
        fmemset(e, 0, 128);
        ED(e, 0x44) = ED(e, 0x48) = ED(e, 0x4C) = NOSTREAM;
        wput(e, 128);
    }
    for (i = 0; i < cnt; i++) {                 /* FAT                   */
        n = ND(d, s_ord[i]);
        if (n->type == 2 && n->size >= 4096)
            wchain(stt[i], (n->size + 511) >> 9);
    }
    wchain(B, MS);
    wchain(B + MS, MF);
    wchain(B + MS + MF, DS);
    for (k = 0; k < F; k++)
        wdw(FATSECT);
    for (k = 0; k < X; k++)
        wdw(DIFSECT);
    for (k = S + F + X; k < F * 128; k++)
        wdw(FREESECT);
    for (k = 0; k < X; k++) {                   /* DIFAT                 */
        DWORD m, ix;
        for (m = 0; m < 127; m++) {
            ix = 109 + k * 127 + m;
            wdw(ix < F ? S + ix : FREESECT);
        }
        wdw(k + 1 < X ? S + F + k + 1 : ENDCHAIN);
    }
    wflush();
    if (!werr)
        werr = src_trunc(d, wpos);
    GlobalFree(ht);
    if (!werr)
        dft[d].dirty = 0;
    return werr;
}

/* ---- Dateien und Objekte verwalten ---- */
static WORD df_new(void)
{
    WORD i;
    for (i = 0; i < NDF; i++)
        if (!dft[i].used || stale(dft[i].task, dft[i].hinst))
            break;
    if (i == NDF)
        return NONE;
    fmemset(&dft[i], 0, sizeof(struct df));
    dft[i].used = 1;
    dft[i].fh = 0xFFFF;
    dft[i].task = own_task();
    dft[i].hinst = cur_hinst();
    return i;
}
static BYTE __far ofb[136];
/* Schreiben und Datei schliessen. Das geschieht wie bei OLE mit dem Ende
   der Wurzel, nicht erst mit dem letzten Unterspeicher: Word 6 benennt
   die Datei gleich danach um, waehrend ein Objektserver noch einen
   Unterspeicher haelt (vorher Fehler 5, "Berechtigungsfehler" beim
   Speichern). Was noch offen ist, meldet STG_E_REVERTED. */
static void df_shut(WORD d)
{
    struct df FAR *f = &dft[d];
    if (f->dirty == 0xFF)
        return;
    if (f->dirty && STGM_RW(f->mode) && !(f->mode & STGM_DELREL) && f->hn)
        df_save(d);
    nd_all_free(d);
    if (f->fh != 0xFFFF)
        f_shut(f->fh);
    f->fh = 0xFFFF;
    f->gen++;
    f->dirty = 0xFF;                            /* zu                    */
    if (f->lb) {
        WORD w[2];
        PUNK lb = f->lb;
        f->lb = 0;
        ole_meth(lb, 2, 2, w);
    }
    if (f->hpath) {
        if (f->mode & STGM_DELREL)
            OpenFile((LPCSTR)hp(f->hpath, 0), ofb, 0x0200);     /* OF_DELETE */
        GlobalFree(f->hpath);
        f->hpath = 0;
    }
}
static void df_release(WORD d)
{
    if (dft[d].refs > 1) {
        dft[d].refs--;
        return;
    }
    df_shut(d);
    dft[d].refs = 0;
    dft[d].used = 0;
}
static OB ob_new(BYTE kind)
{
    OB o;
    WORD i;
    if (!vt_of[K_STG])
        vt_init();
    if (!ob_sel && (ob_sel = seg_new(NOB * sizeof(struct ob))) == 0)
        return 0;
    for (i = 0; i < NOB; i++) {
        o = (OB)MKFP(ob_sel, i * sizeof(struct ob));
        if (!o->kind || stale(o->task, o->hinst))
            break;
    }
    if (i == NOB)
        return 0;
    fmemset(o, 0, sizeof(struct ob));
    o->vt = vt_of[kind];
    o->kind = kind;
    o->refs = 1;
    o->task = own_task();
    o->hinst = cur_hinst();
    return o;
}
static OB ob_for(WORD d, WORD n, BYTE kind, DWORD mode)
{
    OB o = ob_new(kind);
    if (!o)
        return 0;
    o->d = d;
    o->n = n;
    o->gen = dft[d].gen;
    o->mode = mode;
    dft[d].refs++;
    return o;
}
static struct nd FAR *s_nd(OB o)                /* 0: verworfen          */
{
    struct nd FAR *n;
    if (o->gen != dft[o->d].gen || !dft[o->d].used)
        return 0;
    n = ND(o->d, o->n);
    return n->type ? n : 0;
}
static HRES nm_ok(LPCSTR s)
{
    WORD i;
    if (!s || !*s)
        return STG_E_INVALIDNAME;
    for (i = 0; s[i]; i++)
        if (i >= 31 || s[i] == '\\' || s[i] == '/' || s[i] == ':' || s[i] == '!')
            return STG_E_INVALIDNAME;
    return S_OK;
}
/* STATSTG (16 Bit, 72 Byte): Name, Typ, Groesse, mtime, ctime, atime,
   Modus, Sperren, CLSID, Zustandsbits */
static void st_fill(BYTE FAR *ps, WORD d, WORD i, WORD flag, DWORD mode)
{
    char FAR *nm = 0;
    struct nd FAR *n;
    fmemset(ps, 0, 72);
    if (!(flag & 1)) {
        LPCSTR s = i == 0 && dft[d].hpath ? (LPCSTR)hp(dft[d].hpath, 0) : ND(d, i)->name;
        WORD l = fstrlen(s) + 1;
        nm = (char FAR *)ole_malloc(l);
        if (nm) {
            s = i == 0 && dft[d].hpath ? (LPCSTR)hp(dft[d].hpath, 0) : ND(d, i)->name;
            fstrncpy(nm, s, l);
        }
    }
    n = ND(d, i);
    *(char FAR * FAR *)ps = nm;
    *(DWORD FAR *)(ps + 4) = n->type == 2 ? 2 : 1;
    *(DWORD FAR *)(ps + 8) = n->type == 2 ? n->size : 0;
    fmemcpy(ps + 16, n->mt, 8);
    fmemcpy(ps + 24, n->ct, 8);
    *(DWORD FAR *)(ps + 40) = mode;
    fmemcpy(ps + 48, &n->clsid, 16);
    *(DWORD FAR *)(ps + 64) = n->state;
}

/* ---- gemeinsame Methoden ---- */
static void ob_drop(OB o)
{
    BYTE k = o->kind;
    if ((k == K_HSTM || k == K_HLB) && (o->fl & 1) && o->h)
        GlobalFree(o->h);
    o->kind = 0;
    if (k == K_STG && o->n == 0 && dft[o->d].used)
        df_shut(o->d);
    if (k == K_STG || k == K_STM || k == K_ENUM)
        df_release(o->d);
}
static HRES APIC o_qi(OB o, const GUID16 FAR *r, void FAR * FAR *pv)
{
    WORD want = o->kind == K_STG ? IID_ISTORAGE : o->kind == K_ENUM ? IID_IENUMSTATSTG
              : o->kind == K_HLB ? IID_ILOCKBYTES : IID_ISTREAM;
    if (ole_isiid(r, IID_IUNKNOWN) || ole_isiid(r, want)) {
        o->refs++;
        *pv = o;
        return S_OK;
    }
    *pv = 0;
    return E_NOINTERFACE;
}
static DWORD APIC o_addref(OB o) { return ++o->refs; }
static DWORD APIC o_release(OB o)
{
    if (o->refs > 1)
        return --o->refs;
    o->refs = 0;
    ob_drop(o);
    return 0;
}
static HRES APIC o_ok(OB o) { (void)o; return S_OK; }
static HRES APIC o_ok4(OB o, DWORD f) { (void)o; (void)f; return S_OK; }
static HRES APIC o_nolock(OB o, DWORD a, DWORD b, DWORD c, DWORD e, DWORD t)
{
    (void)o; (void)a; (void)b; (void)c; (void)e; (void)t;
    return STG_E_INVALIDFUNCTION;
}

/* ---- IStorage ---- */
static HRES s_new(OB o, LPCSTR name, DWORD mode, BYTE ty, void FAR * FAR *pp)
{
    struct nd FAR *n = s_nd(o);
    WORD d = o->d, c;
    HRES r;
    OB x;
    if (pp)
        *pp = 0;
    if (!n)
        return STG_E_REVERTED;
    if (!pp)
        return STG_E_INVALIDPOINTER;
    if ((r = nm_ok(name)) != 0)
        return r;
    if (!STGM_CHG(o->mode) || !STGM_RW(mode))
        return STG_E_ACCESSDENIED;
    c = nd_find(d, o->n, name);
    if (c != NONE) {
        if (!(mode & STGM_CREATE))
            return STG_E_FILEALREADYEXISTS;
        nd_unlink(d, c);
        nd_free(d, c);
    }
    if ((c = nd_new(d, o->n, name, ty)) == NONE)
        return STG_E_INSUFFICIENTMEMORY;
    dft[d].dirty = 1;
    if ((x = ob_for(d, c, ty == 2 ? K_STM : K_STG, mode)) == 0)
        return STG_E_INSUFFICIENTMEMORY;
    *pp = x;
    return S_OK;
}
static HRES s_open(OB o, LPCSTR name, DWORD mode, BYTE ty, void FAR * FAR *pp)
{
    WORD c;
    OB x;
    if (pp)
        *pp = 0;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!pp)
        return STG_E_INVALIDPOINTER;
    if (!name)
        return STG_E_INVALIDNAME;
    c = nd_find(o->d, o->n, name);
    if (c == NONE || ND(o->d, c)->type != ty)
        return STG_E_FILENOTFOUND;
    if (STGM_RW(mode) && !STGM_CHG(o->mode))
        return STG_E_INVALIDFLAG;
    if ((x = ob_for(o->d, c, ty == 2 ? K_STM : K_STG, mode)) == 0)
        return STG_E_INSUFFICIENTMEMORY;
    *pp = x;
    return S_OK;
}
static HRES APIC s_cstm(OB o, LPCSTR nm, DWORD mode, DWORD r1, DWORD r2, void FAR * FAR *pp)
{ (void)r1; (void)r2; return s_new(o, nm, mode, 2, pp); }
static HRES APIC s_ostm(OB o, LPCSTR nm, void FAR *r1, DWORD mode, DWORD r2, void FAR * FAR *pp)
{ (void)r1; (void)r2; return s_open(o, nm, mode, 2, pp); }
static HRES APIC s_cstg(OB o, LPCSTR nm, DWORD mode, DWORD r1, DWORD r2, void FAR * FAR *pp)
{ (void)r1; (void)r2; return s_new(o, nm, mode, 1, pp); }
static HRES APIC s_ostg(OB o, LPCSTR nm, PUNK pri, DWORD mode, void FAR *snb, DWORD r,
                        void FAR * FAR *pp)
{ (void)pri; (void)snb; (void)r; return s_open(o, nm, mode, 1, pp); }

/* Element c (Strom oder Speicher) als nm nach dest kopieren (ueber die
   Schnittstelle von dest - eigene oder fremde Objekte) */
static HRES stg_copy(WORD d, WORD n, PUNK dest);
static HRES el_copy(WORD d, WORD c, PUNK dest, LPCSTR nm)
{
    WORD w[12];
    PUNK x = 0;
    HRES r;
    BYTE ty = ND(d, c)->type;
    w[2] = OFFOF(nm); w[3] = SELOF(nm);
    w[4] = 0x1012; w[5] = 0;                    /* READWRITE|CREATE|SHARE_EXCLUSIVE */
    w[6] = w[7] = w[8] = w[9] = 0;
    w[10] = OFFOF(&x); w[11] = SELOF(&x);
    r = ole_meth(dest, ty == 2 ? 3 : 5, 12, w);
    if (r & 0x80000000UL)
        return r;
    if (ty == 2) {
        DWORD off = 0, size = ND(d, c)->size, k, got;
        while (off < size && !(r & 0x80000000UL)) {
            k = size - off;
            if (k > 0x10000UL - (WORD)off)
                k = 0x10000UL - (WORD)off;
            if (k > 0x4000)
                k = 0x4000;
            {
                BYTE FAR *p = hp(ND(d, c)->h, off);
                w[2] = OFFOF(p); w[3] = SELOF(p);
            }
            w[4] = (WORD)k; w[5] = 0;
            w[6] = OFFOF(&got); w[7] = SELOF(&got);
            r = ole_meth(x, 4, 8, w);
            off += k;
        }
    } else
        r = stg_copy(d, c, x);
    ole_meth(x, 2, 2, w);
    return r;
}
static HRES stg_copy(WORD d, WORD n, PUNK dest)
{
    WORD w[4], c;
    GUID16 id;
    HRES r;
    char nm[32];
    fmemcpy(&id, &ND(d, n)->clsid, 16);
    w[2] = OFFOF(&id); w[3] = SELOF(&id);
    ole_meth(dest, 15, 4, w);                   /* SetClass              */
    for (c = ND(d, n)->child; c != NONE; c = ND(d, c)->next) {
        fstrncpy(nm, ND(d, c)->name, 32);
        if ((r = el_copy(d, c, dest, nm)) & 0x80000000UL)
            return r;
    }
    return S_OK;
}
static HRES APIC s_copyto(OB o, DWORD ci, void FAR *rgi, void FAR *snb, PUNK dest)
{
    (void)ci; (void)rgi; (void)snb;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!dest)
        return STG_E_INVALIDPOINTER;
    return stg_copy(o->d, o->n, dest);
}
static HRES APIC s_destroy(OB o, LPCSTR nm);
static HRES APIC s_moveto(OB o, LPCSTR nm, PUNK dest, LPCSTR nn, DWORD fl)
{
    WORD c;
    HRES r;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!nm || !dest || !nn)
        return STG_E_INVALIDPOINTER;
    if ((c = nd_find(o->d, o->n, nm)) == NONE)
        return STG_E_FILENOTFOUND;
    r = el_copy(o->d, c, dest, nn);
    if (!(r & 0x80000000UL) && !fl)             /* STGMOVE_MOVE          */
        r = s_destroy(o, nm);
    return r;
}
static HRES APIC s_commit(OB o, DWORD fl)
{
    (void)fl;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (o->n == 0 && !STGM_RW(o->mode))
        return STG_E_ACCESSDENIED;
    if (o->n == 0 && dft[o->d].dirty && STGM_RW(dft[o->d].mode) && !(dft[o->d].mode & STGM_DELREL))
        return df_save(o->d);
    return S_OK;
}
static HRES APIC s_revert(OB o)
{
    struct df FAR *f = &dft[o->d];
    HRES r;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (o->n || !(f->mode & STGM_TRANSACTED))
        return S_OK;
    nd_all_free(o->d);
    f->gen++;
    o->gen = f->gen;
    f->dirty = 0;
    r = df_load(o->d);
    if (r && nd_new(o->d, NONE, "Root Entry", 5) == 0)
        f->dirty = 1;                           /* leer geschaffen       */
    return r;
}
/* naechstes Element in der Reihenfolge der Verbunddatei (cfb_cmp: kurze
   Namen zuerst), a = NONE: das erste - so zaehlt auch OLE auf */
static WORD nd_after(WORD d, WORD up, WORD a)
{
    WORD i, b = NONE;
    for (i = ND(d, up)->child; i != NONE; i = ND(d, i)->next)
        if ((a == NONE || cfb_cmp(ND(d, i)->name, ND(d, a)->name) > 0) &&
            (b == NONE || cfb_cmp(ND(d, i)->name, ND(d, b)->name) < 0))
            b = i;
    return b;
}
static HRES APIC s_enum(OB o, DWORD r1, void FAR *r2, DWORD r3, void FAR * FAR *pp)
{
    struct nd FAR *n = s_nd(o);
    OB x;
    (void)r1; (void)r2; (void)r3;
    if (pp)
        *pp = 0;
    if (!n)
        return STG_E_REVERTED;
    if ((x = ob_for(o->d, o->n, K_ENUM, 0)) == 0)
        return STG_E_INSUFFICIENTMEMORY;
    x->pos = nd_after(o->d, o->n, NONE);
    *pp = x;
    return S_OK;
}
static HRES APIC s_destroy(OB o, LPCSTR nm)
{
    WORD c;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!STGM_CHG(o->mode))
        return STG_E_ACCESSDENIED;
    if (!nm || (c = nd_find(o->d, o->n, nm)) == NONE)
        return STG_E_FILENOTFOUND;
    nd_unlink(o->d, c);
    nd_free(o->d, c);
    dft[o->d].dirty = 1;
    return S_OK;
}
static HRES APIC s_rename(OB o, LPCSTR old, LPCSTR nn)
{
    WORD c;
    HRES r;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!STGM_CHG(o->mode))
        return STG_E_ACCESSDENIED;
    if ((r = nm_ok(nn)) != 0)
        return r;
    if (!old || (c = nd_find(o->d, o->n, old)) == NONE)
        return STG_E_FILENOTFOUND;
    if (nd_find(o->d, o->n, nn) != NONE)
        return STG_E_FILEALREADYEXISTS;
    fstrncpy(ND(o->d, c)->name, nn, 32);
    dft[o->d].dirty = 1;
    return S_OK;
}
static HRES APIC s_times(OB o, LPCSTR nm, const DWORD FAR *ct, const DWORD FAR *at,
                         const DWORD FAR *mt)
{
    WORD c;
    struct nd FAR *n;
    (void)at;
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!nm || (c = nd_find(o->d, o->n, nm)) == NONE)
        return STG_E_FILENOTFOUND;
    n = ND(o->d, c);
    if (ct)
        fmemcpy(n->ct, ct, 8);
    if (mt)
        fmemcpy(n->mt, mt, 8);
    dft[o->d].dirty = 1;
    return S_OK;
}
static HRES APIC s_setclass(OB o, const GUID16 FAR *id)
{
    struct nd FAR *n = s_nd(o);
    if (!n)
        return STG_E_REVERTED;
    if (!STGM_CHG(o->mode))
        return STG_E_ACCESSDENIED;
    if (id)
        fmemcpy(&n->clsid, id, 16);
    else
        fmemset(&n->clsid, 0, 16);
    dft[o->d].dirty = 1;
    return S_OK;
}
static HRES APIC s_setbits(OB o, DWORD bits, DWORD mask)
{
    struct nd FAR *n = s_nd(o);
    if (!n)
        return STG_E_REVERTED;
    n->state = (n->state & ~mask) | (bits & mask);
    dft[o->d].dirty = 1;
    return S_OK;
}
static HRES APIC s_stat(OB o, BYTE FAR *ps, DWORD fl)
{
    if (!s_nd(o))
        return STG_E_REVERTED;
    if (!ps)
        return STG_E_INVALIDPOINTER;
    st_fill(ps, o->d, o->n, (WORD)fl, o->mode);
    return S_OK;
}
#define FP(f) ((void (__far *)())(f))
static void (__far * const __far stg_vt[])() = {
    FP(o_qi), FP(o_addref), FP(o_release), FP(s_cstm), FP(s_ostm), FP(s_cstg), FP(s_ostg),
    FP(s_copyto), FP(s_moveto), FP(s_commit), FP(s_revert), FP(s_enum), FP(s_destroy),
    FP(s_rename), FP(s_times), FP(s_setclass), FP(s_setbits), FP(s_stat)
};

/* ---- IStream (Strom der Datei oder Speicherstrom) ---- */
static HRES d_ptrs(OB o, WORD FAR * FAR *ph, DWORD FAR * FAR *ps, DWORD FAR * FAR *pc)
{
    if (o->kind == K_STM) {
        struct nd FAR *n = s_nd(o);
        if (!n)
            return STG_E_REVERTED;
        *ph = &n->h; *ps = &n->size; *pc = &n->cap;
    } else {
        *ph = &o->h; *ps = &o->size; *pc = &o->cap;
    }
    return S_OK;
}
static DWORD d_read(OB o, DWORD pos, void FAR *p, DWORD cb)
{
    WORD FAR *ph;
    DWORD FAR *ps, FAR *pc;
    if (d_ptrs(o, &ph, &ps, &pc) || pos >= *ps)
        return 0;
    if (cb > *ps - pos)
        cb = *ps - pos;
    if (cb)
        hmemcpy(p, hp(*ph, pos), cb);
    return cb;
}
static HRES d_write(OB o, DWORD pos, const void FAR *p, DWORD cb)
{
    WORD FAR *ph, h;
    DWORD FAR *ps, FAR *pc;
    HRES r;
    if ((r = d_ptrs(o, &ph, &ps, &pc)) != 0)
        return r;
    if (o->kind == K_STM && !STGM_RW(o->mode))
        return STG_E_ACCESSDENIED;
    if (!cb)
        return S_OK;
    if ((h = grow(*ph, pc, pos + cb)) == 0)
        return STG_E_MEDIUMFULL;
    *ph = h;
    if (pos > *ps)
        hzero(h, *ps, pos - *ps);
    hmemcpy(hp(h, pos), p, cb);
    if (pos + cb > *ps)
        *ps = pos + cb;
    if (o->kind == K_STM)
        dft[o->d].dirty = 1;
    return S_OK;
}
static HRES d_setsize(OB o, DWORD sz)
{
    WORD FAR *ph, h;
    DWORD FAR *ps, FAR *pc;
    HRES r;
    if ((r = d_ptrs(o, &ph, &ps, &pc)) != 0)
        return r;
    if (o->kind == K_STM && !STGM_RW(o->mode))
        return STG_E_ACCESSDENIED;
    if (sz > *ps) {
        if ((h = grow(*ph, pc, sz)) == 0)
            return STG_E_MEDIUMFULL;
        *ph = h;
        hzero(h, *ps, sz - *ps);
    }
    *ps = sz;
    if (o->kind == K_STM)
        dft[o->d].dirty = 1;
    return S_OK;
}
static DWORD d_size(OB o)
{
    WORD FAR *ph;
    DWORD FAR *ps, FAR *pc;
    return d_ptrs(o, &ph, &ps, &pc) ? 0 : *ps;
}
static HRES APIC m_read(OB o, void FAR *p, DWORD cb, DWORD FAR *got)
{
    DWORD n;
    if (o->kind == K_STM && !s_nd(o))
        return STG_E_REVERTED;
    n = d_read(o, o->pos, p, cb);
    o->pos += n;
    if (got)
        *got = n;
    return S_OK;
}
static HRES APIC m_write(OB o, const void FAR *p, DWORD cb, DWORD FAR *got)
{
    HRES r = d_write(o, o->pos, p, cb);
    if (got)
        *got = r ? 0 : cb;
    if (!r)
        o->pos += cb;
    return r;
}
static HRES APIC m_seek(OB o, DWORD lo, DWORD hi, DWORD org, DWORD FAR *np)
{
    long b = org == 0 ? 0 : org == 1 ? (long)o->pos : (long)d_size(o);
    (void)hi;
    if (org > 2)
        return STG_E_INVALIDFUNCTION;
    if (o->kind == K_STM && !s_nd(o))
        return STG_E_REVERTED;
    b += (long)lo;
    if (b < 0)
        return STG_E_INVALIDFUNCTION;
    o->pos = (DWORD)b;
    if (np) {
        np[0] = o->pos;
        np[1] = 0;
    }
    return S_OK;
}
static HRES APIC m_setsize(OB o, DWORD lo, DWORD hi) { (void)hi; return d_setsize(o, lo); }
static HRES APIC m_copyto(OB o, PUNK dest, DWORD lo, DWORD hi, DWORD FAR *rd, DWORD FAR *wr)
{
    DWORD done = 0, k, got, sz;
    WORD w[8];
    HRES r = S_OK;
    WORD FAR *ph;
    DWORD FAR *ps, FAR *pc;
    if (hi)
        lo = 0xFFFFFFFFUL;
    if ((r = d_ptrs(o, &ph, &ps, &pc)) != 0)
        return r;
    sz = *ps;
    if (o->pos < sz && lo > sz - o->pos)
        lo = sz - o->pos;
    if (o->pos >= sz)
        lo = 0;
    while (done < lo) {
        DWORD p = o->pos + done;
        BYTE FAR *src;
        k = lo - done;
        if (k > 0x10000UL - (WORD)p)
            k = 0x10000UL - (WORD)p;
        if (k > 0x4000)
            k = 0x4000;
        d_ptrs(o, &ph, &ps, &pc);
        src = hp(*ph, p);
        w[2] = OFFOF(src); w[3] = SELOF(src);
        w[4] = (WORD)k; w[5] = 0;
        got = 0;
        w[6] = OFFOF(&got); w[7] = SELOF(&got);
        r = ole_meth(dest, 4, 8, w);
        done += k;
        if (r & 0x80000000UL)
            break;
    }
    o->pos += done;
    if (rd) { rd[0] = done; rd[1] = 0; }
    if (wr) { wr[0] = done; wr[1] = 0; }
    return r;
}
static HRES APIC m_stat(OB o, BYTE FAR *ps, DWORD fl)
{
    if (!ps)
        return STG_E_INVALIDPOINTER;
    if (o->kind == K_STM) {
        if (!s_nd(o))
            return STG_E_REVERTED;
        st_fill(ps, o->d, o->n, (WORD)fl, o->mode);
        return S_OK;
    }
    fmemset(ps, 0, 72);
    *(DWORD FAR *)(ps + 4) = o->kind == K_HLB ? 3 : 2;  /* STGTY_LOCKBYTES/STREAM */
    *(DWORD FAR *)(ps + 8) = o->size;
    *(DWORD FAR *)(ps + 40) = 2;                /* STGM_READWRITE        */
    return S_OK;
}
static HRES APIC m_clone(OB o, void FAR * FAR *pp)
{
    OB x;
    if (pp)
        *pp = 0;
    if ((x = ob_new(o->kind)) == 0)
        return STG_E_INSUFFICIENTMEMORY;
    fmemcpy(x, o, sizeof(struct ob));
    x->refs = 1;
    x->fl &= ~1;
    if (o->kind == K_STM || o->kind == K_ENUM)
        dft[o->d].refs++;
    *pp = x;
    return S_OK;
}
static void (__far * const __far stm_vt[])() = {
    FP(o_qi), FP(o_addref), FP(o_release), FP(m_read), FP(m_write), FP(m_seek), FP(m_setsize),
    FP(m_copyto), FP(o_ok4), FP(o_ok), FP(o_nolock), FP(o_nolock), FP(m_stat), FP(m_clone)
};

/* ---- IEnumSTATSTG ---- */
static HRES APIC e_next(OB o, DWORD celt, BYTE FAR *rg, DWORD FAR *got)
{
    DWORD k = 0;
    if (got)
        *got = 0;
    if (o->gen != dft[o->d].gen)
        return STG_E_REVERTED;
    while (k < celt && (WORD)o->pos != NONE && ND(o->d, (WORD)o->pos)->type) {
        st_fill(rg, o->d, (WORD)o->pos, 0, 0);
        o->pos = nd_after(o->d, o->n, (WORD)o->pos);
        rg += 72;
        k++;
    }
    if (got)
        *got = k;
    return k == celt ? S_OK : S_FALSE;
}
static HRES APIC e_skip(OB o, DWORD celt)
{
    while (celt && (WORD)o->pos != NONE) {
        o->pos = nd_after(o->d, o->n, (WORD)o->pos);
        celt--;
    }
    return celt ? S_FALSE : S_OK;
}
static HRES APIC e_reset(OB o)
{
    if (o->gen != dft[o->d].gen)
        return STG_E_REVERTED;
    o->pos = nd_after(o->d, o->n, NONE);
    return S_OK;
}
static void (__far * const __far enum_vt[])() = {
    FP(o_qi), FP(o_addref), FP(o_release), FP(e_next), FP(e_skip), FP(e_reset), FP(m_clone)
};

/* ---- ILockBytes auf einem globalen Block ---- */
static HRES APIC l_readat(OB o, DWORD lo, DWORD hi, void FAR *p, DWORD cb, DWORD FAR *got)
{
    DWORD n = hi ? 0 : d_read(o, lo, p, cb);
    if (got)
        *got = n;
    return S_OK;
}
static HRES APIC l_writeat(OB o, DWORD lo, DWORD hi, const void FAR *p, DWORD cb, DWORD FAR *got)
{
    HRES r = hi ? STG_E_MEDIUMFULL : d_write(o, lo, p, cb);
    if (got)
        *got = r ? 0 : cb;
    return r;
}
static void (__far * const __far lb_vt[])() = {
    FP(o_qi), FP(o_addref), FP(o_release), FP(l_readat), FP(l_writeat), FP(o_ok),
    FP(m_setsize), FP(o_nolock), FP(o_nolock), FP(m_stat)
};

static void vt_init(void)
{
    vt_of[K_STG] = (void FAR *)stg_vt;
    vt_of[K_STM] = (void FAR *)stm_vt;
    vt_of[K_ENUM] = (void FAR *)enum_vt;
    vt_of[K_HSTM] = (void FAR *)stm_vt;
    vt_of[K_HLB] = (void FAR *)lb_vt;
}
static OB our(PUNK p, BYTE kind)                /* eigenes Objekt dieser Art? */
{
    OB o = (OB)p;
    if (!p || SELOF(p) != (ob_sel | 7) && SELOF(p) != ob_sel)
        return 0;
    return o->kind == kind ? o : 0;
}

/* ======================= STORAGE.DLL ================================= */
static HRES df_open(WORD d, DWORD mode, int create, void FAR * FAR *pp)
{
    HRES r;
    OB o;
    dft[d].mode = mode;
    if (create) {
        if (nd_new(d, NONE, "Root Entry", 5) != 0)
            r = STG_E_INSUFFICIENTMEMORY;
        else {
            dft[d].dirty = 1;
            r = mode & STGM_DELREL ? S_OK : df_save(d);
        }
    } else
        r = df_load(d);
    if (!r) {
        if ((o = ob_for(d, 0, K_STG, mode)) == 0)
            r = STG_E_INSUFFICIENTMEMORY;
        else
            *pp = o;
    }
    if (r) {
        dft[d].dirty = 0;
        dft[d].refs = 1;
        df_release(d);
    }
    return r;
}
static void df_path(WORD d, LPCSTR fn)
{
    char full[128];
    WORD l;
    full_path(fn, full, sizeof(full));
    l = fstrlen(full) + 1;
    if ((dft[d].hpath = GlobalAlloc(0x42, l)) != 0)
        fstrncpy((char FAR *)hp(dft[d].hpath, 0), full, l);
}
/* Freigabe wie STORAGE.DLL (gemessen mit R_SHR unter Windows 3.1 mit
   SHARE): die Datei selbst oeffnet sie schreibend immer mit "alle duerfen
   alles" (42h), lesend mit 20h, wenn andere nicht schreiben sollen, sonst
   40h - passt das nicht, 80030020h. Die Freigabe aus grfMode prueft sie
   danach selbst: 80030021h. Excel 5 bietet darauf an, die Mappe
   schreibgeschuetzt zu oeffnen */
WORD f_share(LPCSTR name, WORD mode, WORD how, WORD FAR *e);     /* krnl.c */
static WORD sh_raw(DWORD m)
{
    WORD s = (WORD)m & 0x70;
    return STGM_RW(m) ? 0x42 : s == 0x10 || s == 0x20 ? 0x20 : 0x40;
}
static int sh_deny(DWORD a, DWORD b)            /* a verbietet b         */
{
    WORD s = (WORD)a & 0x70;
    return ((s == 0x10 || s == 0x20) && STGM_RW(b)) ||
           ((s == 0x10 || s == 0x30) && ((WORD)b & 3) != 1);
}
static HRES sh_open(LPCSTR fn, DWORD mode, WORD how, WORD FAR *fh)
{
    char full[128];
    WORD e, i, raw = sh_raw(mode);
    full_path(fn, full, sizeof(full));
    for (i = 0; !how && i < NDF; i++)
        if (dft[i].used && dft[i].hpath && dft[i].fh != 0xFFFF &&
            !stale(dft[i].task, dft[i].hinst) &&
            !fstricmp((LPCSTR)hp(dft[i].hpath, 0), full)) {
            e = sh_raw(dft[i].mode);
            if ((raw == 0x20 && e == 0x42) || (raw == 0x42 && e == 0x20))
                return STG_E_SHAREVIOLATION;
            if (sh_deny(dft[i].mode, mode) || sh_deny(mode, dft[i].mode))
                return STG_E_LOCKVIOLATION;
        }
    if ((*fh = f_share(full, raw, how, &e)) != 0xFFFF)
        return S_OK;
    return e == 32 ? STG_E_SHAREVIOLATION : e == 2 || e == 3 ? 0x80030000UL | e
                   : STG_E_ACCESSDENIED;
}
HRES API StgCreateDocfile(LPCSTR fn, DWORD mode, DWORD r, void FAR * FAR *pp)
{
    char tmp[144];
    WORD d, fh;
    if (!pp)
        return STG_E_INVALIDPOINTER;
    *pp = 0;
    if (!fn) {
        GetTempFileName(0, "~DF", 0, tmp);
        fn = tmp;
        mode |= STGM_DELREL;
    } else if (!(mode & (STGM_CREATE | 0x00020000UL))) {
        fh = _lopen(fn, 0);
        if (fh != 0xFFFF) {
            f_shut(fh);
            return STG_E_FILEALREADYEXISTS;
        }
    }
    if (!STGM_RW(mode))
        return STG_E_INVALIDFLAG;
    if ((r = sh_open(fn, mode, 1, &fh)) != 0)
        return r;
    if ((d = df_new()) == NONE) {
        f_shut(fh);
        return STG_E_INSUFFICIENTMEMORY;
    }
    dft[d].fh = f_own(fh);
    df_path(d, fn);
    return df_open(d, mode, 1, pp);
}
HRES API StgOpenStorage(LPCSTR fn, PUNK pri, DWORD mode, void FAR *snb, DWORD r, void FAR * FAR *pp)
{
    WORD d, fh;
    (void)pri; (void)snb;
    if (!pp)
        return STG_E_INVALIDPOINTER;
    *pp = 0;
    if (!fn)
        return STG_E_INVALIDNAME;
    if ((r = sh_open(fn, mode, 0, &fh)) != 0)
        return r;
    if ((d = df_new()) == NONE) {
        f_shut(fh);
        return STG_E_INSUFFICIENTMEMORY;
    }
    dft[d].fh = f_own(fh);
    df_path(d, fn);
    return df_open(d, mode & ~STGM_DELREL, 0, pp);
}
static HRES on_lb(PUNK lb, DWORD mode, int create, void FAR * FAR *pp)
{
    WORD d, w[2];
    if (!pp)
        return STG_E_INVALIDPOINTER;
    *pp = 0;
    if (!lb)
        return STG_E_INVALIDPOINTER;
    if ((d = df_new()) == NONE)
        return STG_E_INSUFFICIENTMEMORY;
    ole_meth(lb, 1, 2, w);                      /* AddRef                */
    dft[d].lb = lb;
    return df_open(d, mode & ~STGM_DELREL, create, pp);
}
HRES API StgCreateDocfileOnILockBytes(PUNK lb, DWORD mode, DWORD r, void FAR * FAR *pp)
{ (void)r; return on_lb(lb, mode, 1, pp); }
HRES API StgOpenStorageOnILockBytes(PUNK lb, PUNK pri, DWORD mode, void FAR *snb, DWORD r,
                                    void FAR * FAR *pp)
{ (void)pri; (void)snb; (void)r; return on_lb(lb, mode, 0, pp); }
HRES API StgIsStorageFile(LPCSTR fn)
{
    BYTE b[8];
    WORD fh, i;
    if (!fn || (fh = _lopen(fn, 0)) == 0xFFFF)
        return STG_E_FILENOTFOUND;
    i = _hread(fh, b, 8) == 8;
    f_shut(fh);
    if (i)
        for (i = 0; i < 8 && b[i] == sig[i]; i++)
            ;
    return i == 8 ? S_OK : S_FALSE;
}
HRES API StgIsStorageILockBytes(PUNK lb)
{
    BYTE b[8];
    WORD w[12], i;
    DWORD got = 0;
    w[2] = w[3] = w[4] = w[5] = 0;
    w[6] = OFFOF(b); w[7] = SELOF(b); w[8] = 8; w[9] = 0;
    w[10] = OFFOF(&got); w[11] = SELOF(&got);
    if (!lb || (ole_meth(lb, 3, 12, w) & 0x80000000UL) || got != 8)
        return S_FALSE;
    for (i = 0; i < 8 && b[i] == sig[i]; i++)
        ;
    return i == 8 ? S_OK : S_FALSE;
}
HRES API StgSetTimes(LPCSTR fn, const DWORD FAR *ct, const DWORD FAR *at, const DWORD FAR *mt)
{
    PUNK p = 0;
    HRES r = StgOpenStorage(fn, 0, 0x12, 0, 0, &p);
    OB o = (OB)p;
    (void)at;
    if (r)
        return r;
    if (ct)
        fmemcpy(ND(o->d, 0)->ct, ct, 8);
    if (mt)
        fmemcpy(ND(o->d, 0)->mt, mt, 8);
    dft[o->d].dirty = 1;
    o_release(o);
    return S_OK;
}

/* ======================= OLE2.DLL: Speicherstroeme ===================== */
static HRES on_hglobal(WORD h, BOOL del, BYTE kind, void FAR * FAR *pp)
{
    OB o;
    if (!pp)
        return E_INVALIDARG;
    *pp = 0;
    if ((o = ob_new(kind)) == 0)
        return E_OUTOFMEMORY;
    if (!h) {
        if ((h = GlobalAlloc(0x42, 0)) == 0) {
            o->kind = 0;
            return E_OUTOFMEMORY;
        }
        o->size = 0;
    } else
        o->size = GlobalSize(h);
    o->h = h;
    o->cap = GlobalSize(h);
    o->fl = del ? 1 : 0;
    *pp = o;
    return S_OK;
}
HRES API CreateStreamOnHGlobal(WORD h, BOOL del, void FAR * FAR *pp) { return on_hglobal(h, del, K_HSTM, pp); }
HRES API CreateILockBytesOnHGlobal(WORD h, BOOL del, void FAR * FAR *pp) { return on_hglobal(h, del, K_HLB, pp); }
HRES API GetHGlobalFromStream(PUNK p, WORD FAR *h)
{
    OB o = our(p, K_HSTM);
    if (h)
        *h = o ? o->h : 0;
    return o ? S_OK : E_INVALIDARG;
}
HRES API GetHGlobalFromILockBytes(PUNK p, WORD FAR *h)
{
    OB o = our(p, K_HLB);
    if (h)
        *h = o ? o->h : 0;
    return o ? S_OK : E_INVALIDARG;
}

/* ======================= OLE2.DLL: Klassen und CompObj ================= */
HRES API ReadClassStg(PUNK st, GUID16 FAR *c)
{
    BYTE s[72];
    WORD w[5];
    HRES r;
    if (!c)
        return E_INVALIDARG;
    fmemset(c, 0, 16);
    if (!st)
        return E_INVALIDARG;
    w[2] = OFFOF(s); w[3] = SELOF(s); w[4] = 1;  /* STATFLAG_NONAME */
    fmemset(s, 0, 72);
    r = ole_meth(st, 17, 5, w);
    if (!(r & 0x80000000UL))
        fmemcpy(c, s + 48, 16);
    return r;
}
HRES API WriteClassStg(PUNK st, const GUID16 FAR *c)
{
    WORD w[4];
    if (!st || !c)
        return E_INVALIDARG;
    w[2] = OFFOF(c); w[3] = SELOF(c);
    return ole_meth(st, 15, 4, w);
}
static HRES stm_io(PUNK st, WORD k, const void FAR *p, DWORD n)   /* 3 lesen, 4 schreiben */
{
    WORD w[8];
    DWORD got = 0;
    HRES r;
    w[2] = OFFOF(p); w[3] = SELOF(p); w[4] = (WORD)n; w[5] = (WORD)(n >> 16);
    w[6] = OFFOF(&got); w[7] = SELOF(&got);
    r = ole_meth(st, k, 8, w);
    if (r & 0x80000000UL)
        return r;
    return got == n ? S_OK : k == 3 ? STG_E_READFAULT : STG_E_WRITEFAULT;
}
HRES API ReadClassStm(PUNK st, GUID16 FAR *c)
{
    if (!st || !c)
        return E_INVALIDARG;
    return stm_io(st, 3, c, 16);
}
HRES API WriteClassStm(PUNK st, const GUID16 FAR *c)
{
    if (!st || !c)
        return E_INVALIDARG;
    return stm_io(st, 4, c, 16);
}
static const char __far k_compobj[] = "\1CompObj";
/* "\1CompObj" nach [MS-OLEDS] 2.3.8: Kopf (1, FFFEh, Version 0A03h,
   FFFFFFFFh, CLSID), Benutzertyp, Zwischenablageformat, leere ProgID */
static const BYTE __far co_head[12] = { 1, 0, 0xFE, 0xFF, 3, 0x0A, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF };
HRES API WriteFmtUserTypeStg(PUNK stg, WORD cf, LPCSTR ut)
{
    PUNK s = 0;
    WORD w[12];
    GUID16 id;
    HRES r;
    DWORD l;
    char nm[80];
    if (!stg)
        return E_INVALIDARG;
    ReadClassStg(stg, &id);
    w[2] = OFFOF(k_compobj); w[3] = SELOF(k_compobj);
    w[4] = 0x1012; w[5] = 0; w[6] = w[7] = w[8] = w[9] = 0;
    w[10] = OFFOF(&s); w[11] = SELOF(&s);
    r = ole_meth(stg, 3, 12, w);                /* CreateStream          */
    if (r & 0x80000000UL)
        return r;
    r = stm_io(s, 4, co_head, 12);
    if (!r) r = stm_io(s, 4, &id, 16);
    l = ut ? fstrlen(ut) + 1 : 0;
    if (!r) r = stm_io(s, 4, &l, 4);
    if (!r && l) r = stm_io(s, 4, ut, l);
    if (!r) {
        if (!cf) {
            l = 0;
            r = stm_io(s, 4, &l, 4);
        } else if (cf < 0xC000 || GetClipboardFormatName(cf, nm, sizeof(nm)) <= 0) {
            l = 0xFFFFFFFFUL;
            r = stm_io(s, 4, &l, 4);
            l = cf;
            if (!r) r = stm_io(s, 4, &l, 4);
        } else {
            l = fstrlen(nm) + 1;
            r = stm_io(s, 4, &l, 4);
            if (!r) r = stm_io(s, 4, nm, l);
        }
    }
    l = 0;
    if (!r) r = stm_io(s, 4, &l, 4);           /* ProgID (leer)         */
    ole_meth(s, 2, 2, w);
    return r;
}
HRES API ReadFmtUserTypeStg(PUNK stg, WORD FAR *pcf, char FAR * FAR *put)
{
    PUNK s = 0;
    WORD w[12];
    BYTE hd[28];
    HRES r;
    DWORD l;
    char FAR *ut = 0;
    char nm[80];
    if (pcf) *pcf = 0;
    if (put) *put = 0;
    if (!stg)
        return E_INVALIDARG;
    w[2] = OFFOF(k_compobj); w[3] = SELOF(k_compobj);
    w[4] = w[5] = 0;
    w[6] = 0x10; w[7] = 0; w[8] = w[9] = 0;    /* READ|SHARE_EXCLUSIVE  */
    w[10] = OFFOF(&s); w[11] = SELOF(&s);
    r = ole_meth(stg, 4, 12, w);                /* OpenStream            */
    if (r & 0x80000000UL)
        return r;
    r = stm_io(s, 3, hd, 28);
    if (!r) r = stm_io(s, 3, &l, 4);
    if (!r && l) {
        if (l > 4096 || (ut = (char FAR *)ole_malloc(l)) == 0)
            r = E_OUTOFMEMORY;
        else if ((r = stm_io(s, 3, ut, l)) == 0)
            ut[l - 1] = 0;
    }
    if (!r && pcf && !stm_io(s, 3, &l, 4)) {
        if (l == 0xFFFFFFFFUL || l == 0xFFFFFFFEUL) {
            if (!stm_io(s, 3, &l, 4))
                *pcf = (WORD)l;
        } else if (l && l < sizeof(nm) && !stm_io(s, 3, nm, l)) {
            nm[l - 1] = 0;
            *pcf = RegisterClipboardFormat(nm);
        }
    }
    ole_meth(s, 2, 2, w);
    if (r) {
        if (ut)
            ole_mfree(ut);
        return r;
    }
    if (put)
        *put = ut;
    else if (ut)
        ole_mfree(ut);
    return S_OK;
}
HRES API SetConvertStg(PUNK st, BOOL c) { (void)st; (void)c; return S_OK; }

/* OleSave: Klasse eintragen, IPersistStorage::Save (Wine-20020228
   ole2.c OleSave: GetClassID, WriteClassStg, Save, Commit) */
HRES API OleSave(PUNK ps, PUNK stg, BOOL same)
{
    WORD w[5];
    GUID16 id;
    HRES r;
    if (!ps || !stg)
        return E_INVALIDARG;
    w[2] = OFFOF(&id); w[3] = SELOF(&id);
    r = ole_meth(ps, 3, 4, w);                  /* GetClassID            */
    if (r & 0x80000000UL)
        return r;
    if ((r = WriteClassStg(stg, &id)) & 0x80000000UL)
        return r;
    w[2] = OFFOF(stg); w[3] = SELOF(stg); w[4] = same;
    r = ole_meth(ps, 7, 5, w);                  /* Save                  */
    if (r & 0x80000000UL)
        return r;
    w[2] = w[3] = 0;
    return ole_meth(stg, 9, 4, w);              /* Commit(STGC_DEFAULT)  */
}

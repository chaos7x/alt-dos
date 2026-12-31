/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * hlpfile.c - Hilfedateien von Windows 3.1 lesen (docs/WINHELP.md)
 *
 * Eigene Umsetzung nach den Beschreibungen des Formats (helpfile.txt zu
 * helpdeco, "Windows Undocumented File Formats"); Wines winhlp32 nur zum
 * Nachschlagen gelesen, kein Code uebernommen.
 *
 * Aufbau: Kopf (00035F3Fh) -> Verzeichnis als B+-Baum -> interne Dateien
 * (|SYSTEM, |TOPIC, |FONT, |Phrases, |CONTEXT, |CTXOMAP, |KWBTREE, |KWDATA,
 * |TTLBTREE, |bmN), jede mit 9-Byte-Kopf (Reserviert, Benutzt, Flags).
 * Keine 32-Bit-Multiplikation/Division (kein Laufzeitsystem): Schieben.
 */
#define FAPI_NO_IMPL                    /* puts usw. stehen in util.c */
#include "fapi.h"
#include "hlpfile.h"

#define FP(s, o) ((HB __far *)MK_FP((s), (HW)(o)))
#define GW(p, o) (*(HW __far *)((HB __far *)(p) + (o)))
#define GD(p, o) (*(HD __far *)((HB __far *)(p) + (o)))
#define NW(p, o) (*(HW *)((HB *)(p) + (o)))
#define ND(p, o) (*(HD *)((HB *)(p) + (o)))

#define NCACHE   3
#define BLKMAX   0x4000         /* entpackter Block                        */
#define BIGSEG   0xFFF0u        /* Satz-, Text- und Lesepuffer             */
#ifdef FAPI32
#define BIGFILE  0x800000UL     /* ganze interne Datei (Bild)              */
#else
#define BIGFILE  BIGSEG
#endif

struct hlpinfo hlp;

static HS fh = 0xFFFF;
static HB pg[2048];             /* Seite eines B+-Baums / Lesepuffer       */
static HB io[2048];

/* interne Datei: Daten ab pos (hinter dem 9-Byte-Kopf), len Byte */
struct ifile { HD pos, len; };
static struct ifile f_topic, f_ctx, f_kwbt, f_kwdat, f_ttl;

static HW tbsize;               /* Blockgroesse in |TOPIC                    */
static HB lzc;                  /* LZ77                                   */
static HW nblk;

static HS phr_sel;
static HW nphr;                 /* Phrasen: HW off[nphr+1], dann Text      */
static HS font_sel;             /* |FONT ganz                             */
static HW face_off, dscr_off;
static HS map_sel, tomap_sel;
static HW nmap;                 /* |CTXOMAP: HD id, HD off                 */
static HW ntomap;               /* 3.0 |TOMAP: Themennummer -> pos         */

static HS link_sel, text_sel;   /* Satz zusammengesetzt, Text entpackt     */
static HS csel[NCACHE];
static HW cblk[NCACHE], clen[NCACHE], cage[NCACHE];
static HD chdr[NCACHE][3];      /* Blockkopf: LastLink, FirstLink, LastHdr */
static HW age;

static void fcpy(HB __far *d, const HB __far *s, HN n)
{
    while (n--)
        *d++ = *s++;
}
/* ---- Lesen -------------------------------------------------------------- */
static int rd(HD pos, void *buf, HW n)
{
    HD p = pos;
    HS r;
    if (FAPI_FAILED(DosSeek(fh, &p)))
        return 0;
    r = DosRead(fh, buf, n);
    return !FAPI_FAILED(r) && r == n;
}
/* bis n Byte ins Fernsegment, -> gelesen */
static HN rdfar(HD pos, HB __far *d, HN n)
{
    HN got = 0, k;
    HS r;
    HD p = pos;
    if (FAPI_FAILED(DosSeek(fh, &p)))
        return 0;
    while (got < n) {
        k = n - got > sizeof(io) ? sizeof(io) : n - got;
        r = DosRead(fh, io, k);
        if (FAPI_FAILED(r) || !r)
            break;
        fcpy(d + got, io, r);
        got += r;
        if (r < k)
            break;
    }
    return got;
}

/* LZ77 (Kennbyte, je Bit 1 = Wort: 12 Bit Abstand - 1, 4 Bit Laenge - 3) */
static HN lz77(const HB __far *s, HN n, HB __far *d, HN max)
{
    HN i = 0, o = 0, k, c, len, dist;
    HB m;
    while (i < n && o < max) {
        m = s[i++];
        for (k = 0; k < 8 && i < n && o < max; k++, m >>= 1) {
            if (m & 1) {
                if (i + 1 >= n)
                    return o;
                c = s[i] | (s[i + 1] << 8);
                i += 2;
                len = (c >> 12) + 3;
                dist = (c & 0x0FFF) + 1;
                while (len-- && o < max) {
                    d[o] = dist <= o ? d[o - dist] : 0;
                    o++;
                }
            } else
                d[o++] = s[i++];
        }
    }
    return o;
}

HN hlp_lz77(const HB __far *s, HN n, HB __far *d, HN max)
{
    return lz77(s, n, d, max);
}

/* ---- B+-Baeume -------------------------------------------------------------- */
struct bt { HD pages; HW psize, root, levels; };

static int bt_open(HD pos, struct bt *t)
{
    if (!rd(pos, pg, 38) || NW(pg, 0) != 0x293B)
        return 0;
    t->psize = NW(pg, 4);
    t->root = NW(pg, 26);
    t->levels = NW(pg, 32);
    t->pages = pos + 38;
    return t->psize && t->psize <= sizeof(pg);
}
static int bt_page(struct bt *t, HW n)
{
    HD p = t->pages, k = n;
    HW s = t->psize;
    while (s > 1) {                     /* n * psize ohne Multiplikation */
        k <<= 1;
        s >>= 1;
    }
    return rd(p + k, pg, t->psize);
}

/* Vergleich: <0 Eintrag kleiner, 0 gleich, >0 groesser; *len = Eintragsgroesse */
typedef int (*bt_cmp)(HB *e, const void *key, int leaf, HW *len);

/* -> Zeiger auf den Blatteintrag in pg oder 0 */
static HB *bt_find(struct bt *t, bt_cmp cmp, const void *key)
{
    HW cur = t->root, lev = t->levels, i, n, len;
    HB *e;
    while (lev-- > 1) {
        if (!bt_page(t, cur))
            return 0;
        n = NW(pg, 2);
        e = pg + 6;
        cur = NW(pg, 4);                /* links vom ersten Schluessel  */
        for (i = 0; i < n && e < pg + t->psize; i++) {
            if (cmp(e, key, 0, &len) > 0)
                break;
            cur = NW(e + len - 2, 0);
            e += len;
        }
    }
    if (!bt_page(t, cur))
        return 0;
    n = NW(pg, 2);
    e = pg + 8;
    for (i = 0; i < n && e < pg + t->psize; i++) {
        int r = cmp(e, key, 1, &len);
        if (!r)
            return e;
        if (r > 0)
            return 0;
        e += len;
    }
    return 0;
}

static HW zlen(HB *s, HB *end)
{
    HW n = 0;
    while (s + n < end && s[n])
        n++;
    return n;
}

static int cmp_dir(HB *e, const void *key, int leaf, HW *len)
{
    const char *k = key;
    HW n = zlen(e, pg + sizeof(pg));
    HB *a = e;
    *len = n + 1 + (leaf ? 4 : 2);
    while (*a && *a == (HB)*k)
        a++, k++;
    return (int)*a - (int)(HB)*k;
}

static int find_file(const char *name, struct ifile *f)
{
    struct bt t;
    HB *e;
    HD dir;
    if (!rd(4, &dir, 4) || !bt_open(dir + 9, &t))
        return 0;
    e = bt_find(&t, cmp_dir, name);
    if (!e)
        return 0;
    e += zlen(e, pg + sizeof(pg)) + 1;
    f->pos = ND(e, 0);
    if (!rd(f->pos, io, 9))
        return 0;
    f->len = ND(io, 4);                 /* benutzt                       */
    f->pos += 9;
    return 1;
}

/* ---- |SYSTEM ------------------------------------------------------------- */
static void sys_read(struct ifile *f)
{
    HW n = f->len > BIGSEG ? BIGSEG : (HW)f->len, o, t, l, mo = 0;
    HB __far *m;
    HB __far *q = FP(link_sel, 0);      /* oft ueber 2 KB (viele Makros) */
    if (n < 12 || rdfar(f->pos, q, n) != n)
        return;
    hlp.minor = GW(q, 2);
    if (hlp.minor <= 16) {
        tbsize = 0x800;
        lzc = 0;
        for (o = 12; o < n && q[o] && o - 12 < sizeof(hlp.title) - 1; o++)
            hlp.title[o - 12] = q[o];
        return;
    }
    t = GW(q, 10);
    tbsize = (t == 0 || t == 4) ? 0x1000 : 0x800;
    lzc = t != 0;
    hlp.macro_sel = DosAllocSeg(4096);
    if (FAPI_FAILED(hlp.macro_sel))
        hlp.macro_sel = 0;
    m = hlp.macro_sel ? FP(hlp.macro_sel, 0) : 0;
    for (o = 12; o + 4 <= n; o += 4 + l) {
        t = GW(q, o);
        l = GW(q, o + 2);
        if (l > n - o - 4)
            break;
        if (t == 1) {                   /* Titel                         */
            HW i;
            for (i = 0; i < l && i < sizeof(hlp.title) - 1 && q[o + 4 + i]; i++)
                hlp.title[i] = q[o + 4 + i];
            hlp.title[i] = 0;
        } else if (t == 3 && l >= 4)    /* Inhalt                        */
            hlp.contents = GD(q, o + 4);
        else if (t == 4 && m && l && l < 4094 - mo) {    /* Makro         */
            fcpy(m + mo, q + o + 4, l);
            for (mo += l; mo && !m[mo - 1]; mo--)
                ;
            if (mo)                     /* alle nacheinander, wie im Thema */
                m[mo++] = ';';
        } else if (t == 6)
            hlp.nwin++;
    }
    if (m)
        m[mo] = 0;
}

/* ---- |Phrases ------------------------------------------------------------- */
static void phr_read(void)
{
    struct ifile f;
    HW hs, i, tab, csize, dsize;
    HB __far *p;
    if (!find_file("|Phrases", &f) || f.len < 8 || f.len > BIGSEG)
        return;
    if (!rd(f.pos, io, 8))
        return;
    nphr = NW(io, 0);
    hs = hlp.minor <= 16 ? 4 : 8;
    tab = (nphr + 1) * 2;
    if (hs + tab > f.len)
        return;
    dsize = hlp.minor <= 16 ? (HW)f.len - hs - tab : (HW)ND(io, 4);
    if ((HD)tab + dsize > BIGSEG)
        return;
    phr_sel = DosAllocSeg(tab + dsize + 16);
    if (FAPI_FAILED(phr_sel)) {
        phr_sel = 0;
        return;
    }
    p = FP(phr_sel, 0);
    if (rdfar(f.pos + hs, p, tab) != tab)
        goto bad;
    for (i = 0; i <= nphr; i++)          /* Abstaende ab Textanfang      */
        GW(p, i * 2) -= tab;
    csize = (HW)f.len - hs - tab;
    if (hlp.minor <= 16) {
        if (rdfar(f.pos + hs + tab, p + tab, csize) != csize)
            goto bad;
    } else {
        HB __far *s = FP(link_sel, 0);  /* gepackt in den Satzpuffer   */
        if (rdfar(f.pos + hs + tab, s, csize) != csize)
            goto bad;
        lz77(s, csize, p + tab, dsize);
    }
    return;
bad:
    DosFreeSeg(phr_sel);
    phr_sel = 0;
    nphr = 0;
}

/* Phrasen aufloesen: Bytes 1..0Fh + Folgebyte = Phrase (Nummer/2, ungerade:
   Leerzeichen dahinter) */
static HW unphrase(const HB __far *s, HW n, char __far *d, HW max)
{
    HW i = 0, o = 0, code, idx, a, b;
    HB __far *p = FP(phr_sel, 0);
    HW tab = (nphr + 1) * 2;
    while (i < n && o < max) {
        HB c = s[i];
        if (!phr_sel || !c || c >= 0x10 || i + 1 >= n) {
            d[o++] = c;
            i++;
            continue;
        }
        code = (c << 8) | s[i + 1];
        idx = (code - 0x100) >> 1;
        i += 2;
        if (idx >= nphr)
            continue;
        a = GW(p, idx * 2);
        b = GW(p, idx * 2 + 2);
        while (a < b && o < max)
            d[o++] = p[tab + a++];
        if ((code & 1) && o < max)
            d[o++] = ' ';
    }
    return o;
}

/* ---- Oeffnen ---------------------------------------------------------------- */
static HS seg(HN n)
{
    HS s = DosAllocSeg(n);
    return FAPI_FAILED(s) ? 0 : s;
}

const char *hlp_open(const char *name)
{
    struct ifile f;
    HD magic;
    HW i;
    hlp_close();
    for (i = 0; i < sizeof(hlp.name) - 1 && name[i]; i++)
        hlp.name[i] = name[i];
    hlp.name[i] = 0;
    fh = DosOpen(name);
    if (FAPI_FAILED(fh)) {
        fh = 0xFFFF;
        return "Die Hilfedatei l\xE4\xDF" "t sich nicht \xF6" "ffnen.";
    }
    if (!rd(0, &magic, 4) || magic != 0x00035F3FUL) {
        hlp_close();
        return "Das ist keine Hilfedatei von Windows.";
    }
    if (!link_sel && !(link_sel = seg(BIGSEG)))
        goto mem;
    if (!text_sel && !(text_sel = seg(BIGSEG)))
        goto mem;
    for (i = 0; i < NCACHE; i++) {
        if (!csel[i] && !(csel[i] = seg(BLKMAX)))
            goto mem;
        cblk[i] = 0xFFFF;
    }
    if (!find_file("|SYSTEM", &f) || !find_file("|TOPIC", &f_topic)) {
        hlp_close();
        return "Die Hilfedatei ist besch\xE4" "digt (|SYSTEM/|TOPIC fehlt).";
    }
    hlp.contents = HLP_NONE;
    sys_read(&f);
    if (hlp.minor <= 16 && find_file("|TOMAP", &f) && f.len >= 4 && f.len < BIGSEG &&
        (tomap_sel = seg((HW)f.len))) {         /* 3.0: Themennummern   */
        rdfar(f.pos, FP(tomap_sel, 0), (HW)f.len);
        ntomap = (HW)(f.len >> 2);
        hlp.contents = GD(FP(tomap_sel, 0), 0);  /* Thema 0 = Inhalt     */
        if (hlp.contents < 12)
            hlp.contents = HLP_NONE;
    }
    nblk = (HW)((f_topic.len + tbsize - 1) >> (tbsize == 0x1000 ? 12 : 11));
    phr_read();
    if (find_file("|FONT", &f) && f.len >= 8 && f.len < BIGSEG && (font_sel = seg((HW)f.len))) {
        HB __far *p = FP(font_sel, 0);
        rdfar(f.pos, p, (HW)f.len);
        hlp.nface = GW(p, 0);
        hlp.nfont = GW(p, 2);
        face_off = GW(p, 4);
        dscr_off = GW(p, 6);
        if (face_off >= 12 || !hlp.nface || dscr_off < face_off ||
            dscr_off + ((HD)hlp.nfont << 3) + ((HD)hlp.nfont << 1) + hlp.nfont > f.len) {
            hlp.nfont = 0;                      /* neues Format: Vorgabe */
            hlp.nface = 0;
        } else
            hlp.facelen = (dscr_off - face_off) / hlp.nface;
    }
    if (find_file("|CTXOMAP", &f) && f.len >= 2 && f.len < BIGSEG && (map_sel = seg((HW)f.len))) {
        rdfar(f.pos, FP(map_sel, 0), (HW)f.len);
        nmap = GW(FP(map_sel, 0), 0);
        if (((HD)nmap << 3) + 2 > f.len)
            nmap = (HW)((f.len - 2) >> 3);
    }
    hlp.has_ctx = find_file("|CONTEXT", &f_ctx);
    hlp.has_kw = find_file("|KWBTREE", &f_kwbt) && find_file("|KWDATA", &f_kwdat);
    hlp.has_ttl = find_file("|TTLBTREE", &f_ttl);
    if (hlp.contents == HLP_NONE)
        hlp.contents = hlp.minor <= 16 ? 12 : 0;
    return 0;
mem:
    hlp_close();
    return "Zu wenig Speicher f\xFCr die Hilfe.";
}

static void sfree(HS *s)
{
    if (*s) {
        DosFreeSeg(*s);
        *s = 0;
    }
}

void hlp_close(void)
{
    HW i;
    if (fh != 0xFFFF)
        DosClose(fh);
    fh = 0xFFFF;
    sfree(&phr_sel);
    sfree(&font_sel);
    sfree(&map_sel);
    sfree(&tomap_sel);
    sfree(&hlp.macro_sel);
    nphr = nmap = ntomap = 0;
    for (i = 0; i < NCACHE; i++)
        cblk[i] = 0xFFFF;
    {
        char *p = (char *)&hlp;
        for (i = 0; i < sizeof(hlp); i++)
            p[i] = 0;
    }
}

int hlp_isopen(void)
{
    return fh != 0xFFFF;
}

/* ---- Schriften --------------------------------------------------------------- */
static const struct hlpfont defont = { 0, 20, 3, 0, { 0, 0, 0 }, { 255, 255, 255 } };

const struct hlpfont __far *hlp_font(HW i)
{
    if (!font_sel || i >= hlp.nfont)
        return (const struct hlpfont __far *)&defont;
    return (const struct hlpfont __far *)(FP(font_sel, dscr_off) + i * 11);
}
const char __far *hlp_face(HW i)
{
    static char def[] = "Helv";
    if (!font_sel || i >= hlp.nface)
        return def;
    return (const char __far *)FP(font_sel, face_off + i * hlp.facelen);
}

/* ---- |TOPIC ------------------------------------------------------------------- */
/* entpackter Block b -> Index im Zwischenspeicher, -1 = Fehler */
static int block(HW b)
{
    HW i, best = 0, n;
    HD pos;
    HB __far *d;
    if (b >= nblk)
        return -1;
    for (i = 0; i < NCACHE; i++)
        if (cblk[i] == b) {
            cage[i] = ++age;
            return i;
        }
    for (i = 1; i < NCACHE; i++)
        if (cage[i] < cage[best])
            best = i;
    pos = f_topic.pos + ((HD)b << (tbsize == 0x1000 ? 12 : 11));
    n = tbsize;
    if (pos + n > f_topic.pos + f_topic.len)
        n = (HW)(f_topic.pos + f_topic.len - pos);
    d = FP(csel[best], 0);
    if (n < 12)
        return -1;
    if (lzc) {
        HB __far *s = FP(text_sel, 0);          /* gepackt: Textpuffer   */
        if (rdfar(pos, s, n) != n)
            return -1;
        fcpy((HB __far *)chdr[best], s, 12);
        clen[best] = lz77(s + 12, n - 12, d, BLKMAX);
    } else {
        if (rdfar(pos, FP(text_sel, 0), n) != n)
            return -1;
        fcpy((HB __far *)chdr[best], FP(text_sel, 0), 12);
        fcpy(d, FP(text_sel, 12), n - 12);
        clen[best] = n - 12;
    }
    cblk[best] = b;
    cage[best] = ++age;
    return best;
}

/* 3.0: Themennummer -> pos */
static HD topic30(HD n)
{
    HD v;
    if (n >= ntomap || !tomap_sel)
        return HLP_NONE;
    v = GD(FP(tomap_sel, 0), (HW)n << 2);
    return v >= 12 ? v : HLP_NONE;
}

/* 3.0: Verweise des Satzes sind Abstaende in Bytes (Blockkoepfe
   mitgezaehlt), Blaettern im Themenkopf Themennummern - beides auf
   Positionen wie in 3.1 umschreiben, damit die Anzeige nichts merkt */
static void fix30(HB __far *d, HD pos)
{
    HD n = GD(d, 12), p = GD(d, 8);
    GD(d, 12) = n && n != HLP_NONE && pos + n < f_topic.len ? pos + n : HLP_NONE;
    GD(d, 8) = p && p != HLP_NONE && p <= pos ? pos - p : HLP_NONE;
    if (d[20] == TL_TOPICHDR && GD(d, 16) >= 33) {
        HD a = GD(d, 25), z = GD(d, 29);
        GD(d, 25) = (a & 0xFFFF) == 0xFFFF ? HLP_NONE : topic30(a);
        GD(d, 29) = (z & 0xFFFF) == 0xFFFF ? HLP_NONE : topic30(z);
    }
}

HB __far *hlp_link(HD pos)
{
    HW b, off, got = 0, need = 21, k;
    HB __far *d = FP(link_sel, 0);
    int c;
    if (pos == HLP_NONE || pos < 12)
        return 0;
    if (hlp.minor <= 16) {                      /* 3.0: Abstand in |TOPIC */
        b = (HW)(pos >> 11);
        off = (HW)pos & 0x7FF;
        if (off < 12)
            return 0;
        off -= 12;
    } else {
        b = (HW)((pos - 12) >> 14);
        off = (HW)((pos - 12) & 0x3FFF);
    }
    while (got < need) {
        if ((c = block(b)) < 0 || off > clen[c])
            return 0;
        k = clen[c] - off;
        if (k > need - got)
            k = need - got;
        fcpy(d + got, FP(csel[c], off), k);
        got += k;
        off += k;
        if (got >= 21 && need == 21) {
            HD s = GD(d, 0);
            if (s < 21 || s > BIGSEG)
                return 0;
            need = (HW)s;
        }
        if (got < need && off >= clen[c]) {
            b++;                                /* geht im naechsten weiter */
            off = 0;
        }
    }
    if (hlp.minor <= 16)
        fix30(d, pos);
    return d;
}

HW hlp_text(HB __far *l, char __far **text)
{
    struct hlplink __far *h = (struct hlplink __far *)l;
    HW avail, n;
    char __far *t = (char __far *)FP(text_sel, 0);
    *text = t;
    if (h->len1 > h->size)
        return 0;
    avail = (HW)(h->size - h->len1);
    n = h->len2 > BIGSEG - 16 ? BIGSEG - 16 : (HW)h->len2;
    if (n > avail && phr_sel)
        n = unphrase(l + (HW)h->len1, avail, t, n);
    else {
        if (n > avail)
            n = avail;
        fcpy((HB __far *)t, l + (HW)h->len1, n);
    }
    t[n] = 0;
    return n;
}

/* gepackte Zahlen */
HW hlp_uword(HB __far **p)
{
    HB __far *q = *p;
    if (q[0] & 1) {
        *p += 2;
        return ((HW)q[0] | ((HW)q[1] << 8)) >> 1;
    }
    *p += 1;
    return q[0] >> 1;
}
short hlp_sword(HB __far **p)
{
    HB __far *q = *p;
    if (q[0] & 1) {
        *p += 2;
        return (short)((((HW)q[0] | ((HW)q[1] << 8)) >> 1) - 0x4000);
    }
    *p += 1;
    return (short)((q[0] >> 1) - 0x40);
}
HD hlp_ulong(HB __far **p)
{
    HB __far *q = *p;
    if (q[0] & 1) {
        *p += 4;
        return GD(q, 0) >> 1;
    }
    *p += 2;
    return (HD)(GW(q, 0) >> 1);
}
long hlp_slong(HB __far **p)
{
    HB __far *q = *p;
    if (q[0] & 1) {
        *p += 4;
        return (long)(GD(q, 0) >> 1) - 0x40000000L;
    }
    *p += 2;
    return (long)(GW(q, 0) >> 1) - 0x4000L;
}

/* Laenge eines Satzes fuer die Zeichenzaehlung (Themenoffset) */
static HW link_chars(HB __far *l)
{
    HB __far *p = l + 21;
    HB t = l[20];
    if (t == TL_DISPLAY || t == TL_TABLE) {
        hlp_slong(&p);
        return hlp_uword(&p);
    }
    return 0;
}

int hlp_find(HD off, HD *topic, HD *para)
{
    HW b = (HW)(off >> 15), cnt = 0, want = (HW)(off & 0x7FFF), len;
    HD pos;
    HB __far *l;
    int c;
    if (hlp.minor <= 16) {                      /* 3.0: off = Themenkopf */
        *topic = *para = off;
        return off != HLP_NONE && (l = hlp_link(off)) != 0 && l[20] == TL_TOPICHDR;
    }
    c = block(b);
    if (c < 0)
        return 0;
    *topic = chdr[c][2];
    pos = chdr[c][1];
    *para = HLP_NONE;
    if (b == 0 && *topic == 0)
        *topic = HLP_NONE;
    while (pos != HLP_NONE && pos >= 12 && (HW)((pos - 12) >> 14) == b) {
        l = hlp_link(pos);
        if (!l)
            break;
        if (l[20] == TL_TOPICHDR) {
            if (cnt > want)
                break;
            *topic = pos;
            *para = pos;
        } else {
            len = link_chars(l);
            if (want >= cnt && want < cnt + len)
                *para = pos;
            if (cnt + len > want && *para == pos)
                break;
            cnt += len;
        }
        pos = GD(l, 12);
    }
    if (*topic == HLP_NONE && b == 0)
        *topic = 12;
    return *topic != HLP_NONE;
}

/* ---- Kontext ------------------------------------------------------------------- */
HD hlp_hash(const char __far *s)
{
    HD h = 0;
    HB x;
    for (; *s; s++) {
        char c = *s;
        x = 0;
        if (c >= 'A' && c <= 'Z') x = c - 'A' + 17;
        else if (c >= 'a' && c <= 'z') x = c - 'a' + 17;
        else if (c >= '1' && c <= '9') x = c - '0';
        else if (c == '0') x = 10;
        else if (c == '.') x = 12;
        else if (c == '_') x = 13;
        if (x)
            h = (h << 5) + (h << 3) + (h << 1) + h + x;    /* * 43       */
    }
    return h;
}

static int cmp_ctx(HB *e, const void *key, int leaf, HW *len)
{
    long a = (long)ND(e, 0), k = *(const long *)key;
    *len = leaf ? 8 : 6;
    return a < k ? -1 : a > k ? 1 : 0;
}

HD hlp_ctx(HD hash)
{
    struct bt t;
    HB *e;
    if (!hash)
        return hlp.contents;
    if (hlp.minor <= 16)                        /* 3.0: Themennummer    */
        return topic30(hash);
    if (!hlp.has_ctx || !bt_open(f_ctx.pos, &t))
        return HLP_NONE;
    e = bt_find(&t, cmp_ctx, &hash);
    return e ? ND(e, 4) : HLP_NONE;
}

HD hlp_map(HD id)
{
    HW i;
    HB __far *p;
    if (!map_sel)
        return HLP_NONE;
    p = FP(map_sel, 2);
    for (i = 0; i < nmap; i++, p += 8)
        if (GD(p, 0) == id)
            return GD(p, 4);
    return HLP_NONE;
}

static int cmp_ttl(HB *e, const void *key, int leaf, HW *len)
{
    HD a = ND(e, 0), k = *(const HD *)key;
    *len = leaf ? 4 + zlen(e + 4, pg + sizeof(pg)) + 1 : 6;
    if (!leaf)
        return a < k ? -1 : a > k ? 1 : 0;
    return a < k ? -1 : a > k ? 1 : 0;
}

void hlp_title(HD off, char *buf, HW n)
{
    HD tp, pp;
    HB __far *l;
    char __far *t;
    HW i, k;
    buf[0] = 0;
    if (hlp.has_ttl) {
        struct bt bt;
        HB *e;
        if (bt_open(f_ttl.pos, &bt) && (e = bt_find(&bt, cmp_ttl, &off)) != 0) {
            for (i = 0; i < n - 1 && e[4 + i]; i++)
                buf[i] = e[4 + i];
            buf[i] = 0;
            if (i)
                return;
        }
    }
    if (!hlp_find(off, &tp, &pp) || !(l = hlp_link(tp)) || l[20] != TL_TOPICHDR)
        return;
    k = hlp_text(l, &t);
    for (i = 0; i < n - 1 && i < k && t[i]; i++)
        buf[i] = t[i];
    buf[i] = 0;
}

/* ---- Stichwoerter --------------------------------------------------------------- */
static int kwcmp(const HB *e, const char *k);

/* Stichwoerter ab Blattseite cur aufzaehlen */
static void kw_leaves(struct bt *t, HW cur, hlp_kwfn fn, void *arg)
{
    HW i, n, l;
    HB *e;
    static char key[256];
    while (cur != 0xFFFF) {
        static HB kp[2048];             /* Rueckruf darf pg benutzen      */
        HW next, j;
        if (!bt_page(t, cur))
            return;
        for (j = 0; j < t->psize; j++)
            kp[j] = pg[j];
        n = NW(kp, 2);
        next = NW(kp, 6);
        e = kp + 8;
        for (i = 0; i < n; i++) {
            HW cnt, kl;
            HD data;
            kl = zlen(e, kp + t->psize);
            if (e + kl + 7 > kp + t->psize)
                break;
            l = kl > 255 ? 255 : kl;
            for (j = 0; j < l; j++)
                key[j] = e[j];
            key[l] = 0;
            e += kl + 1;
            cnt = NW(e, 0);
            data = ND(e, 2);
            e += 6;
            if (fn(key, cnt, data, arg))
                return;
        }
        cur = next;
    }
}

void hlp_kw_enum(hlp_kwfn fn, void *arg)
{
    struct bt t;
    HW cur, lev;
    if (!hlp.has_kw || !bt_open(f_kwbt.pos, &t))
        return;
    cur = t.root;
    for (lev = t.levels; lev > 1; lev--) {
        if (!bt_page(&t, cur))
            return;
        cur = NW(pg, 4);
    }
    kw_leaves(&t, cur, fn, arg);
}

/* Aufzaehlen ab der Blattseite, in der key stehen muesste, back Seiten davor
   (fuer das Suchen-Fenster: Listenfelder fassen nur 500 Eintraege) */
void hlp_kw_enum_at(const char *key, HW back, hlp_kwfn fn, void *arg)
{
    struct bt t;
    HW cur, lev, i, n, len;
    HB *e;
    if (!hlp.has_kw || !bt_open(f_kwbt.pos, &t))
        return;
    cur = t.root;
    for (lev = t.levels; lev > 1; lev--) {
        if (!bt_page(&t, cur))
            return;
        n = NW(pg, 2);
        e = pg + 6;
        cur = NW(pg, 4);
        for (i = 0; i < n && e < pg + t.psize; i++) {
            len = zlen(e, pg + t.psize);
            if (kwcmp(e, key) > 0)
                break;
            cur = NW(e + len + 1, 0);
            e += len + 3;
        }
    }
    while (back--) {
        HW prev;
        if (!bt_page(&t, cur))
            return;
        prev = NW(pg, 4);
        if (prev == 0xFFFF)
            break;
        cur = prev;
    }
    kw_leaves(&t, cur, fn, arg);
}

HD hlp_kw_topic(HD data, HW i)
{
    HD v;
    if (!rd(f_kwdat.pos + data + ((HD)i << 2), &v, 4))
        return HLP_NONE;
    return v;
}

static char lowc(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c + 32;
    if ((HB)c >= 0xC0 && (HB)c <= 0xDE && (HB)c != 0xD7)    /* ANSI */
        return c + 32;
    return c;
}

/* ungefaehr wie lstrcmpi: Umlaute zaehlen als Grundbuchstabe */
static HB fold(char c)
{
    HB b = (HB)lowc(c);
    if (b < 0xDF)
        return b;
    if (b == 0xDF) return 's';
    if (b <= 0xE6) return 'a';
    if (b == 0xE7) return 'c';
    if (b <= 0xEB) return 'e';
    if (b <= 0xEF) return 'i';
    if (b == 0xF1) return 'n';
    if (b <= 0xF6 || b == 0xF8) return 'o';
    if (b >= 0xF9 && b <= 0xFC) return 'u';
    return b;
}

/* Vergleich fuer die Suche in der Stichwortliste (ungefaehr genuegt: das
   Fenster reicht Seiten vor und hinter die Fundstelle) */
static int kwcmp(const HB *e, const char *k)
{
    for (;; e++, k++) {
        HB a = fold((char)*e), b = fold(*k);
        if (a != b)
            return a < b ? -1 : 1;
        if (!a)
            return 0;
    }
}

struct kwf { const char *key; int partial; HW cnt; HD data; HW left; };

static int kw_match(const char __far *k, HW cnt, HD data, void *arg)
{
    struct kwf *f = arg;
    const char *a = f->key;
    if (!f->left--)                     /* weit hinter der Fundstelle   */
        return 1;
    while (*a && *k && lowc(*a) == lowc(*k))
        a++, k++;
    if (*a || (!f->partial && *k))
        return 0;
    f->cnt = cnt;
    f->data = data;
    return 1;
}

HW hlp_kw_find(const char *key, int partial, HD *data)
{
    struct kwf f;
    f.key = key;
    f.partial = partial;
    f.cnt = 0;
    f.data = 0;
    f.left = 1000;
    hlp_kw_enum_at(key, 1, kw_match, &f);
    *data = f.data;
    return f.cnt;
}

/* ---- interne Datei lesen (Bilder) ------------------------------------------------ */
HS hlp_readfile(const char *name, HD *len)
{
    struct ifile f;
    HS s;
    if (!find_file(name, &f) || f.len > BIGFILE || !(s = seg((HN)f.len + 16)))
        return 0;
    *len = rdfar(f.pos, FP(s, 0), (HN)f.len);
    return s;
}

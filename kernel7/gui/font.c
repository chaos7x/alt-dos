/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Fenster der FAPI32: Schriften in jeder Groesse
 *
 * Nur wer GuiFontList oder GuiChooseFont ruft, bekommt diesen Teil dazu (draw.c kennt
 * ihn ueber schwache Namen); alle anderen bleiben bei den zwei Schriften des Dienstes.
 *
 * Das Programm liest \DOS\FONTS\*.TTF selbst und schickt fertige Punkte: der Dienst
 * lernt keine Dateiformate, eine kaputte Schrift trifft nur ihr Programm. Umrisse,
 * Rastern und Tabellen wie gui/ttf.c der 6.x (dort auch die Begruendungen), das Hinten
 * ist dieselbe Datei gui/ttint.c.
 *
 * Eine verwirklichte Schrift (Gesicht, Groesse, nachgebildet fett/kursiv) belegt einen
 * von NSLOT Plaetzen, der aelteste wird neu vergeben. */
#include "gi.h"
#define FAR
#define WORD    uint16_t                /* dort 16 Bit, in atgui.h 32 */
#include "../../gui/ttint.h"
#undef WORD

#define NFACE   240
#define NSLOT   16
#define FC_STEP 16
#define EMMAX   200                     /* Breite und Hoehe eines Zeichens unter 256 */

struct face {
    char fam[32];
    char path[80];
    uint8_t style, sym, pitch, gone;/* style: 1 fett, 2 kursiv */
    uint16_t upem, nhm, ngl, locl;
    int16_t ya, yd, avg, mx;            /* oben, unten, Breiten in Schrifteinheiten */
    uint32_t loca, glyf, hmtx;
};
static struct face *fc;
static unsigned nfc, cfc, scanned;

struct glyph { uint32_t at; int16_t xo, yo; uint8_t w, h, adv, ok; };  /* ok: 1 Breite, 2 Bild */
struct slot {
    uint8_t used, bold, ital, mul, hinted, wide;     /* wide: Breiten aus ATwd in ti_hdmx */
    uint16_t face, ppem;
    uint32_t stamp;
    int asc, desc, avgw, maxw, intl;
    uint16_t gid[224];
    struct glyph g[224];
    uint8_t *bits;
    unsigned top, cap;
};
static struct slot *sl[NSLOT];
static uint32_t clk;
uint8_t *tt_block[NSLOT + 1];           /* Nummer 0 nimmt ttint.c fuer "keine" */

/* --- Datei --------------------------------------------------------------------- */

static unsigned fh;                     /* offen: Schrift fh_face - 1 */
static unsigned fh_face;
static uint8_t fb[512];
static uint32_t fb_at;
static unsigned fb_n;

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)be16(p) << 16 | be16(p + 2); }
static int sbe16(const uint8_t *p) { return (int16_t)be16(p); }

static void f_shut(void)
{
    if (fh_face)
        DosClose(fh);
    fh_face = fb_n = 0;
}
static int f_open(unsigned i)
{
    if (fh_face == i + 1)
        return 1;
    f_shut();
    fh = DosOpen(fc[i].path);
    if (FAPI_FAILED(fh))
        return 0;
    fh_face = i + 1;
    return 1;
}
static int f_rd(uint32_t pos, void *p, unsigned n)      /* 1 = ganz gelesen */
{
    unsigned long at = pos;
    if (n <= sizeof fb) {
        if (pos < fb_at || pos + n > fb_at + fb_n) {
            unsigned r;
            fb_n = 0;
            if (DosSeek(fh, &at) || at != pos)
                return 0;
            r = DosRead(fh, fb, sizeof fb);
            if (FAPI_FAILED(r))
                return 0;
            fb_at = pos;
            fb_n = r;
            if (r < n)
                return 0;
        }
        memcpy(p, fb + (pos - fb_at), n);
        return 1;
    }
    return !DosSeek(fh, &at) && at == pos && DosRead(fh, p, n) == n;
}
static unsigned rd16(uint32_t pos)
{
    uint8_t b[2];
    return f_rd(pos, b, 2) ? be16(b) : 0;
}
/* Tabelle der offenen Schrift, 0 = fehlt */
static uint32_t table(const char *tag, uint32_t *len)
{
    uint8_t e[16];
    unsigned i, n = rd16(4);
    for (i = 0; i < n && i < 64; i++)
        if (f_rd(12 + i * 16, e, 16) && !memcmp(e, tag, 4)) {
            if (len)
                *len = be32(e + 12);
            return be32(e + 8);
        }
    if (len)
        *len = 0;
    return 0;
}

/* --- Liste ----------------------------------------------------------------------- */

static void family(struct face *f)      /* name 1, Windows zuerst */
{
    uint32_t t = table("name", 0), at = 0;
    unsigned n = t ? rd16(t + 2) : 0, so = t ? rd16(t + 4) : 0, i, k, len = 0, wide = 0;
    for (i = 0; i < n && i < 100; i++) {
        uint8_t e[12];
        if (!f_rd(t + 6 + i * 12, e, 12) || be16(e + 6) != 1)
            continue;
        if (be16(e) == 3 || !at) {
            wide = be16(e) != 1;
            len = be16(e + 8);
            at = t + so + be16(e + 10);
            if (be16(e) == 3 && be16(e + 4) == 0x409)
                break;
        }
    }
    for (i = k = 0; at && i < len && k < sizeof f->fam - 1; i += 1 + wide)
        f->fam[k++] = (char)(wide ? rd16(at + i) & 0xFF : rd16(at + i) >> 8);
    f->fam[k] = 0;
}
static void add(const char *dir, const char *name)
{
    struct face *f;
    uint32_t h, hh, os, mx, po, cm;
    unsigned i, n = (unsigned)s_len(dir);
    for (i = 0; i < nfc; i++)           /* beim zweiten Durchsehen */
        if (!s_icmp(fc[i].path + n, name)) {
            fc[i].gone = 0;
            return;
        }
    if (nfc == NFACE)
        return;
    if (nfc == cfc) {
        f = GuiRealloc(fc, (cfc + FC_STEP) * sizeof *fc);
        if (!f)
            return;
        fc = f;
        cfc += FC_STEP;
    }
    f = &fc[nfc];
    memset(f, 0, sizeof *f);
    s_cpy(f->path, dir, sizeof f->path);
    s_cpy(f->path + n, name, (int)(sizeof f->path - n));
    if (!f_open(nfc))
        return;
    h = table("head", 0); hh = table("hhea", 0); os = table("OS/2", 0);
    mx = table("maxp", 0); po = table("post", 0); cm = table("cmap", 0);
    f->loca = table("loca", 0); f->glyf = table("glyf", 0); f->hmtx = table("hmtx", 0);
    if (h && hh && mx && cm && f->loca && f->glyf && f->hmtx) {
        f->upem = (uint16_t)rd16(h + 18);
        f->style = rd16(h + 44) & 3;
        f->locl = (uint16_t)rd16(h + 50);
        f->nhm = (uint16_t)rd16(hh + 34);
        f->ngl = (uint16_t)rd16(mx + 4);
        f->mx = (int16_t)rd16(hh + 10);
        f->ya = (int16_t)rd16(os ? os + 74 : hh + 4);
        f->yd = (int16_t)rd16(os ? os + 76 : hh + 6);
        if (f->yd < 0)
            f->yd = -f->yd;
        f->avg = (int16_t)(os ? rd16(os + 2) : f->upem / 2);
        f->pitch = po && (rd16(po + 12) || rd16(po + 14));
        for (i = 0, n = rd16(cm + 2); i < n && i < 16; i++)
            if (rd16(cm + 4 + i * 8) == 3) {
                f->sym = !rd16(cm + 6 + i * 8);
                if (!f->sym)
                    break;
            }
        family(f);
    }
    f_shut();
    if (f->upem && f->nhm && f->fam[0])
        nfc++;
}
static void scan(void)
{
    struct fapi_dirent *e;
    char dir[80];
    unsigned h, r;
    if (scanned)
        return;
    scanned = 1;
    e = GuiAlloc(sizeof *e);
    if (!e)
        return;
    GuiGetWindowsDirectory(dir, sizeof dir - 8);
    s_cpy(dir + s_len(dir), "\\FONTS", 7);
    for (r = DosFindFirst(dir, &h, e); !FAPI_FAILED(r); r = DosFindNext(h, e)) {
        int n = s_len(e->name);
        if (!(e->attr & 0x18) && n > 4 && !s_icmp(e->name + n - 4, ".TTF")) {
            char p[82];
            s_cpy(p, dir, sizeof p);
            s_cpy(p + s_len(p), "\\", 2);
            if (s_len(p) + n < (int)sizeof fc->path)
                add(p, e->name);
        }
    }
    DosFindClose(h);
    GuiFree(e);
}
static int best(const char *fam, unsigned style)        /* -1 = Familie fehlt */
{
    int i, hit = -1, q, top = -1;
    for (i = 0; i < (int)nfc; i++)
        if (!fc[i].gone && !s_icmp(fc[i].fam, fam)) {
            q = fc[i].style == style ? 3 : fc[i].style & ~style ? 0 : fc[i].style ? 2 : 1;
            if (q > top) {
                top = q;
                hit = i;
            }
        }
    return hit;
}
/* Name und Stil -> Gesicht; -1: Schrift des Dienstes nehmen */
static int find(const LOGFONT *lf, unsigned style)
{
    static const char *const as[][2] = {
        { "Arial", "AT Sans" }, { "Helvetica", "AT Sans" }, { "Helv", "AT Sans" },
        { "MS Sans Serif", "AT Sans" }, { "Times New Roman", "AT Serif" },
        { "Times", "AT Serif" }, { "Tms Rmn", "AT Serif" }, { "MS Serif", "AT Serif" },
        { "Roman", "AT Serif" }, { "Courier New", "AT Mono" }, { "Courier", "AT Mono" },
        { "Modern", "AT Mono" } };
    static const char *const own[] = { "Terminal", "Fixedsys", "System", "OEM_FIXED_FONT", "" };
    const char *n = lf->lfFaceName;
    unsigned i;
    int r, h = lf->lfHeight < 0 ? -lf->lfHeight : lf->lfHeight;
    scan();
    if (!nfc)
        return -1;
    r = best(n, style);
    if (r >= 0)
        return r;
    for (i = 0; i < sizeof own / sizeof *own; i++)
        if (!s_icmp(n, own[i]))
            return -1;
    /* die Schrift der Dialoge gibt es genauso gut im Dienst */
    if ((!s_icmp(n, "Helv") || !s_icmp(n, "MS Sans Serif")) && h >= 11 && h <= 15 && !(style & 2) &&
        !lf->lfUnderline)
        return -1;
    for (i = 0; i < sizeof as / sizeof *as; i++)
        if (!s_icmp(n, as[i][0]))
            return best(as[i][1], style);
    i = lf->lfPitchAndFamily & 0xF0;
    return best(i == 0x10 ? "AT Serif" : i == 0x30 || (lf->lfPitchAndFamily & 3) == 1 ? "AT Mono"
                : "AT Sans", style);
}
void GuiFontRescan(void)
{
    unsigned i;
    f_shut();
    for (i = 0; i < nfc; i++)
        fc[i].gone = 1;
    scanned = 0;
}
const char *tt_face(const struct ttspec *s) { return fc[s->face].fam; }
unsigned tt_style(const struct ttspec *s) { return fc[s->face].style | s->bold | (unsigned)s->ital << 1; }
WORD GuiFontList(char *b, WORD n)
{
    static const char base[] = "\x04" "Terminal\0\x40" "Helv\0";
    unsigned i, k, at = 0, c = 0;
    scan();
    for (i = 0; i < nfc; i++) {
        unsigned l = (unsigned)s_len(fc[i].fam);
        for (k = 0; k < i && s_icmp(fc[k].fam, fc[i].fam); k++)
            ;
        if (k < i || fc[i].gone || at + l + 3 > n)
            continue;
        b[at++] = (char)(GFL_TRUETYPE | (fc[i].sym ? GFL_SYMBOL : 0) | (fc[i].pitch ? GFL_FIXED : 0));
        memcpy(b + at, fc[i].fam, l + 1);
        at += l + 1;
        c++;
    }
    if (at + sizeof base <= n) {
        memcpy(b + at, base, sizeof base);
        return (WORD)(c + 2);
    }
    if (at < n)
        b[at] = 0;
    return (WORD)c;
}

/* --- Arbeitsbereich ---------------------------------------------------------------- */

#define NPT     1200
#define NEDGE   2400
#define ROWMAX  (32 * 256)
static struct work {                    /* der Kernel gibt nur die benutzten Seiten */
    short px[NPT], py[NPT];             /* so breit, wie ttint.c sie will */
    uint8_t fl[NPT];
    uint16_t ends[256], rel[256];
    int e[NEDGE][4];
    uint8_t buf[8192], map[8192], row[ROWMAX];
} *w;
static unsigned npt, nedge;

static int scale(const struct slot *r, int v)   /* Schrifteinheiten -> Punkte */
{
    int t = v * r->ppem, u = fc[r->face].upem;
    return (t >= 0 ? t + u / 2 : t - u / 2) / u;
}

/* --- Zeichen -> Glyphe, Hoehen, Breiten ----------------------------------------------- */

static unsigned lookup(unsigned ch)     /* Format 4 in w->map */
{
    const uint8_t *t = w->map;
    unsigned x2 = be16(t + 6), i, s, dl, ro, st = 14 + x2 + 2;
    if (st + 3 * x2 > sizeof w->map)
        return 0;
    for (i = 0; i < x2; i += 2) {
        if (be16(t + 14 + i) < ch)
            continue;
        s = be16(t + st + i);
        if (s > ch)
            return 0;
        dl = be16(t + st + x2 + i);
        ro = be16(t + st + 2 * x2 + i);
        if (!ro)
            return (ch + dl) & 0xFFFF;
        ro += st + 2 * x2 + i + 2 * (ch - s);
        s = ro + 2 <= sizeof w->map ? be16(t + ro) : 0;
        return s ? (s + dl) & 0xFFFF : 0;
    }
    return 0;
}
static int map_load(const struct face *f)
{
    uint32_t cm = table("cmap", 0), so = 0;
    unsigned i, n = rd16(cm + 2);
    for (i = 0; i < n && i < 16; i++) {
        uint8_t e[8];
        if (f_rd(cm + 4 + i * 8, e, 8) && be16(e) == 3 && be16(e + 2) == !f->sym &&
            rd16(cm + be32(e + 4)) == 4)
            so = cm + be32(e + 4);
    }
    n = so ? rd16(so + 2) : 0;
    return n >= 16 && n <= sizeof w->map && f_rd(so, w->map, n);
}
int tt_ansi = -1;
static unsigned unicode(unsigned c)
{
    static const uint16_t a[32] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039,
        0x0152, 0, 0x017D, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC,
        0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
    return !(tt_ansi < 0 ? IS_ANSI : tt_ansi) ? cp437_uni((uint8_t)c) : c >= 128 && c < 160 ? a[c - 128] : c;
}
/* Hoehen je Groesse aus VDMX oder unserer ATht nach w->buf: je 6 Byte Groesse, oben,
 * unten (negativ); Ergebnis: Anzahl */
static unsigned heights(struct slot *r)
{
    uint8_t *b = w->buf, *d;
    const struct face *f = &fc[r->face];
    uint32_t t = table("VDMX", 0);
    unsigned n, i, k, was = r->ppem;
    if (t) {
        n = rd16(t + 4);
        for (i = 0; i < n && i < 64; i++) {
            unsigned x = rd16(t + 6 + i * 4) & 0xFF, y = rd16(t + 8 + i * 4);
            if (!x || (x >= y >> 8 && x <= (y & 0xFF)))
                break;
        }
        if (i >= n || i == 64)
            return 0;
        t += rd16(t + 6 + n * 4 + i * 2);
        k = rd16(t);
        return k <= 256 && f_rd(t + 4, b, k * 6) ? k : 0;
    }
    t = table("ATht", 0);
    if (!t)
        return 0;
    n = rd16(t);
    k = n & 0xFF;
    n >>= 8;
    d = b + 256 * 6;
    if (!k || !f_rd(t + 2, d, k))
        return 0;
    for (i = 0; i < k; i++, d++, b += 6) {
        int up, dn;
        r->ppem = (uint16_t)(n + i);
        up = scale(r, f->ya) + (*d >> 4) - 8;
        dn = -(scale(r, f->yd) + (*d & 15) - 8);
        b[0] = (uint8_t)(r->ppem >> 8); b[1] = (uint8_t)r->ppem;
        b[2] = (uint8_t)(up >> 8); b[3] = (uint8_t)up;
        b[4] = (uint8_t)(dn >> 8); b[5] = (uint8_t)dn;
    }
    r->ppem = (uint16_t)was;
    return k;
}
static unsigned em_of(unsigned face, int h)     /* Zellenhoehe -> Groesse */
{
    static struct { uint16_t face, h, em; } was[16];
    unsigned z = (face * 7 + (unsigned)h) & 15, n, i, p = 0;
    const struct face *f = &fc[face];
    struct slot t;
    if (was[z].face == face + 1 && was[z].h == h)
        return was[z].em;
    t.face = (uint16_t)face;
    t.ppem = 0;
    if (f_open(face)) {
        for (n = heights(&t), i = 0; i < n; i++) {
            int c = sbe16(w->buf + i * 6 + 2) - sbe16(w->buf + i * 6 + 4);
            if (c > h)
                break;
            p = be16(w->buf + i * 6);
            if (c == h)
                break;
        }
        if (i == n)
            p = 0;
    }
    if (!p)
        p = (unsigned)((h * f->upem + (f->ya + f->yd) / 2) / (f->ya + f->yd ? f->ya + f->yd : 1));
    was[z].face = (uint16_t)(face + 1);
    was[z].h = (uint16_t)h;
    was[z].em = (uint16_t)p;
    return p;
}
/* Tabelle ATwd der eigenen Schriften: Abweichungen der gehinteten Breiten */
static void widths(struct slot *r, unsigned no)
{
    const struct face *f = &fc[r->face];
    uint32_t t = table("ATwd", 0);
    uint8_t *d = w->map, *rec = w->buf, *o;
    unsigned n, i, k, len, at, g = 0;
    if (!t || rd16(t) != 1 || f->ngl > sizeof w->map)
        return;
    n = rd16(t + 2);
    for (i = 0; i < n; i++) {
        k = rd16(t + 4 + i * 6);
        if (!k || k == r->ppem)
            break;
    }
    if (i == n)
        return;
    at = rd16(t + 6 + i * 6);
    len = rd16(t + 8 + i * 6);
    if (len > 1024 || (len && !f_rd(t + at, rec, len)))
        return;
    memset(d, 128, f->ngl);
    for (i = 0; i < len; i++) {
        unsigned b = rec[i];
        g += b >> 2;
        if ((b & 3) == 3)
            continue;
        if (g >= f->ngl)
            return;
        d[g++] = (uint8_t)((b & 3) == 0 ? 127 : (b & 3) == 1 ? 129 : rec[++i] + 128);
    }
    o = ti_hdmx((uint16_t)no);
    for (k = 0; k < 224; k++)
        o[k] = r->gid[k] < f->ngl ? d[r->gid[k]] : 128;
    r->wide = 1;
}
/* scheitert etwas, bleibt die Schrift ungehintet */
static void hint(struct slot *r, unsigned no)
{
    uint32_t fp, pp, cv, mx, hd, lf, lp, lc, rs;
    unsigned np, i, k, a[5];
    r->hinted = 0;
    if (!f_open(r->face))
        return;
    fp = table("fpgm", &lf); pp = table("prep", &lp); cv = table("cvt ", &lc);
    mx = table("maxp", 0);
    if (lf > 0x4000 || lp > 0x4000 || lc > 0x4000)
        return;
    np = rd16(mx + 6) > rd16(mx + 10) ? rd16(mx + 6) : rd16(mx + 10);
    for (k = 0; k < 5; k++)
        a[k] = rd16(mx + 16 + 2 * k);
    k = ti_size((uint16_t)lf, (uint16_t)lp, (uint16_t)(lc / 2), (uint16_t)np, (uint16_t)a[0], (uint16_t)a[1], (uint16_t)a[2],
                (uint16_t)a[3], (uint16_t)a[4]) + 0x100;
    if (k > 0xFFF0 || !(tt_block[no] = GuiAlloc(k)))
        return;
    if (ti_layout((uint16_t)no, (uint16_t)lf, (uint16_t)lp, (uint16_t)(lc / 2), (uint16_t)np, (uint16_t)a[0], (uint16_t)a[1],
                  (uint16_t)a[2], (uint16_t)a[3], (uint16_t)a[4]) ||
        (lf && !f_rd(fp, ti_fpgm((uint16_t)no), lf)) || (lp && !f_rd(pp, ti_prep((uint16_t)no), lp)) ||
        (lc && !f_rd(cv, ti_cvtraw((uint16_t)no), lc)) ||
        ti_init((uint16_t)no, r->ppem, fc[r->face].upem)) {
        GuiFree(tt_block[no]);
        tt_block[no] = 0;
        return;
    }
    r->hinted = 1;
    hd = table("hdmx", 0);
    if (!hd || rd16(hd)) {
        widths(r, no);
        return;
    }
    rs = (uint32_t)rd16(hd + 4) << 16 | rd16(hd + 6);
    for (i = 0, np = rd16(hd + 2), hd += 8; i < np && rs; i++, hd += rs)
        if (rd16(hd) >> 8 == r->ppem) {
            uint8_t *o = ti_hdmx((uint16_t)no);
            for (k = 0; k < 224; k++)
                if (r->gid[k])
                    o[k] = (uint8_t)(rd16(hd + 2 + r->gid[k]) >> 8);
            break;
        }
}

/* --- Umrisse ------------------------------------------------------------------------- */

static uint32_t glyph_at(const struct face *f, unsigned g, unsigned *len)
{
    uint8_t b[8];
    uint32_t a, e;
    if (g >= f->ngl || !f_rd(f->loca + g * (f->locl ? 4 : 2), b, f->locl ? 8 : 4))
        return 0;
    a = f->locl ? be32(b) : be16(b) * 2;
    e = f->locl ? be32(b + 4) : be16(b + 2) * 2;
    *len = e > a ? e - a > sizeof w->buf ? sizeof w->buf : e - a : 0;
    return f->glyf + a;
}
static int hm_adv(const struct face *f, unsigned g)
{
    return (int)rd16(f->hmtx + (g < f->nhm ? g : f->nhm - 1U) * 4);
}
static int hm_lsb(const struct face *f, unsigned g)
{
    return (int16_t)rd16(g < f->nhm ? f->hmtx + g * 4 + 2 : f->hmtx + f->nhm * 4 + (g - f->nhm) * 2);
}
static struct slot *cur;                /* daran arbeiten wir gerade */
static uint16_t cur_no;
static long ph[2];                      /* Phantompunkte: Ursprung, Vorschub */
static int ph_ok;
static int sc26(int v)
{
    int t = v * cur->ppem * 64, u = fc[cur->face].upem;
    if (cur->hinted)
        return (int)ti_scale(cur_no, v);
    return (t >= 0 ? t + u / 2 : t - u / 2) / u;
}
#define NEED(n) do { if (p + (n) > len) return 0; } while (0)
static int load(unsigned g, unsigned *nc, unsigned depth)       /* 0 = kaputt */
{
    const struct face *f = &fc[cur->face];
    uint8_t *b = w->buf;
    unsigned len, i, n, k, p, ninst, base = npt;
    uint32_t at = glyph_at(f, g, &len);
    int nct, v, lsb, adv, xmin;
    ph_ok = 0;
    if (!at || len < 10 || depth > 8)
        return 1;
    if (!f_rd(at, b, len))
        return 0;
    nct = sbe16(b);
    xmin = sbe16(b + 2);
    lsb = hm_lsb(f, g);
    adv = hm_adv(f, g);
    if (nct < 0) {                      /* zusammengesetzt */
        unsigned fl, cnt = 0, nc0 = *nc;
        long own0 = sc26(xmin - lsb), own1 = sc26(xmin - lsb + adv);
        int own_ok = 1;
        p = 10;
        do {
            unsigned cg, cb = npt;
            int a1, a2, ox = 0, oy = 0, m[4] = { 0x4000, 0, 0, 0x4000 };        /* 2.14: xx yx xy yy */
            NEED(8);
            fl = be16(b + p);
            cg = be16(b + p + 2);
            p += 4;
            if (fl & 1) { a1 = sbe16(b + p); a2 = sbe16(b + p + 2); p += 4; }
            else if (fl & 2) { a1 = (int8_t)b[p]; a2 = (int8_t)b[p + 1]; p += 2; }
            else { a1 = b[p]; a2 = b[p + 1]; p += 2; }
            if (fl & 0xC8) {            /* Massstab, je Richtung, oder Matrix */
                k = fl & 8 ? 1 : fl & 0x40 ? 2 : 4;
                NEED(2 * k);
                m[0] = sbe16(b + p);
                m[3] = sbe16(b + p + 2 * (k - 1));
                if (k == 4) { m[1] = sbe16(b + p + 2); m[2] = sbe16(b + p + 4); }
                p += 2 * k;
            }
            if (!load(cg, nc, depth + 1))
                return 0;
            if (fl & 0xC8)              /* y zeigt hier nach unten */
                for (k = cb; k < npt; k++) {
                    int x = w->px[k], y = w->py[k];
                    w->px[k] = (short)((x * m[0] - y * m[2] + 0x2000) >> 14);
                    w->py[k] = (short)((y * m[3] - x * m[1] + 0x2000) >> 14);
                }
            if (fl & 0x200) {           /* USE_MY_METRICS */
                own0 = ph[0]; own1 = ph[1]; own_ok = ph_ok;
            }
            if (fl & 2) {
                ox = sc26(a1);
                oy = -sc26(a2);
                if (fl & 4 && cur->hinted) { ox = (ox + 32) & ~63; oy = (oy + 32) & ~63; }
            } else if (base + (unsigned)a1 < cb && cb + (unsigned)a2 < npt) {
                ox = w->px[base + (unsigned)a1] - w->px[cb + (unsigned)a2];
                oy = w->py[base + (unsigned)a1] - w->py[cb + (unsigned)a2];
            }
            for (k = cb; k < npt; k++) {
                w->px[k] = (short)(w->px[k] + ox);
                w->py[k] = (short)(w->py[k] + oy);
            }
            if (!f_rd(at, b, len))      /* der Puffer gehoerte der Komponente */
                return 0;
        } while (fl & 0x20 && ++cnt < 64);
        ph[0] = own0; ph[1] = own1; ph_ok = own_ok;
        if (fl & 0x100 && cur->hinted && npt > base && p + 2 <= len && p + 2 + be16(b + p) <= len) {
            n = npt - base;
            for (k = 0; k < *nc - nc0; k++)
                w->rel[k] = (uint16_t)(w->ends[nc0 + k] - base);
            for (k = base; k < npt; k++)        /* y nach oben */
                w->py[k] = -w->py[k];
            ti_comp(cur_no, w->px + base, w->py + base, w->fl + base, (uint16_t)n, w->rel,
                    (uint16_t)(*nc - nc0), b + p + 2, (uint16_t)be16(b + p), ph);
            for (k = base; k < npt; k++)
                w->py[k] = -w->py[k];
            ph_ok = 1;
        }
        return 1;
    }
    if (*nc + (unsigned)nct > 255)
        return 1;
    p = 10;
    NEED((unsigned)nct * 2 + 2);
    for (i = n = 0; i < (unsigned)nct; i++, p += 2) {
        w->rel[i] = (uint16_t)be16(b + p);
        if (i && w->rel[i] < n)
            return 0;
        n = w->rel[i] + 1U;
        w->ends[*nc + i] = (uint16_t)(base + n - 1);
    }
    if (base + n > NPT)
        return 1;
    ninst = be16(b + p);
    p += 2 + ninst;
    for (i = 0; i < n;) {
        unsigned rep = 0, x;
        NEED(2);
        x = b[p++];
        if (x & 8)
            rep = b[p++];
        w->fl[base + i++] = (uint8_t)x;
        while (rep-- && i < n)
            w->fl[base + i++] = (uint8_t)x;
    }
    for (k = 0; k < 2; k++) {           /* erst alle x, dann alle y */
        unsigned one = k ? 4 : 2, same = k ? 32 : 16;
        short *o = (k ? w->py : w->px) + base;
        for (v = 0, i = 0; i < n; i++) {
            unsigned x = w->fl[base + i];
            if (x & one) { NEED(1); v += x & same ? b[p] : -b[p]; p++; }
            else if (!(x & same)) { NEED(2); v += sbe16(b + p); p += 2; }
            o[i] = (short)v;
        }
    }
    if (cur->hinted && n) {
        ti_glyph(cur_no, w->px + base, w->py + base, w->fl + base, (uint16_t)n, w->rel, (uint16_t)nct,
                 b + 12 + nct * 2, (uint16_t)ninst, (short)lsb, (uint16_t)adv, (short)xmin, ph);
        for (i = base; i < base + n; i++)       /* y nach unten */
            w->py[i] = -w->py[i];
    } else {
        for (i = base; i < base + n; i++) {
            w->px[i] = (short)sc26(w->px[i]);
            w->py[i] = (short)-sc26(w->py[i]);
        }
        ph[0] = sc26(xmin - lsb);
        ph[1] = sc26(xmin - lsb + adv);
    }
    ph_ok = 1;
    npt = base + n;
    *nc += (unsigned)nct;
    return 1;
}

/* --- Rastern -------------------------------------------------------------------------- */

static void edge(int x0, int y0, int x1, int y1)
{
    int *e = w->e[nedge];
    if ((y0 == y1 && x0 == x1) || nedge >= NEDGE)
        return;
    nedge++;
    e[0] = x0; e[1] = y0; e[2] = x1; e[3] = y1;
}
static void quad(int x0, int y0, int cx, int cy, int x1, int y1)
{
    int dx = x1 < x0 ? x0 - x1 : x1 - x0, dy = y1 < y0 ? y0 - y1 : y1 - y0;
    int n = (dx + dy) / 128 + 2, i, px = x0, py = y0;
    n = n > 12 ? 12 : n;
    for (i = 1; i < n; i++) {
        int t = i * 64 / n, u = 64 - t;
        int x = (u * u * x0 + 2 * u * t * cx + t * t * x1) / 4096;
        int y = (u * u * y0 + 2 * u * t * cy + t * t * y1) / 4096;
        edge(px, py, x, y);
        px = x;
        py = y;
    }
    edge(px, py, x1, y1);
}
static void outline(unsigned nc)
{
    unsigned c, s = 0;
    const short *px = w->px, *py = w->py;
    const uint8_t *fl = w->fl;
    nedge = 0;
    for (c = 0; c < nc; c++) {
        unsigned e = w->ends[c], i, n = e - s + 1, k, st;
        int sx, sy, lx, ly;
        if (e < s || e >= npt) {
            s = e + 1;
            continue;
        }
        for (st = 0; st < n && !(fl[s + st] & 1); st++)
            ;
        if (st == n) {                  /* nur Stuetzpunkte */
            k = n > 1 ? s + 1 : s;
            sx = (px[s] + px[k]) / 2;
            sy = (py[s] + py[k]) / 2;
            st = 0;
        } else {
            sx = px[s + st];
            sy = py[s + st];
        }
        lx = sx;
        ly = sy;
        for (k = 1; k <= n; k++) {
            i = s + (st + k) % n;
            if (fl[i] & 1) {
                edge(lx, ly, px[i], py[i]);
                lx = px[i];
                ly = py[i];
            } else {
                unsigned j = s + (st + k + 1) % n;
                int nx, ny;
                if (fl[j] & 1) { nx = px[j]; ny = py[j]; k++; }
                else { nx = (px[i] + px[j]) / 2; ny = (py[i] + py[j]) / 2; }
                if (k > n) { nx = sx; ny = sy; }
                quad(lx, ly, px[i], py[i], nx, ny);
                lx = nx;
                ly = ny;
            }
        }
        if (lx != sx || ly != sy)
            edge(lx, ly, sx, sy);
        s = e + 1;
    }
}
/* Schnittpunkte der Mitte c (Zeile v = 0, Spalte v = 1), sortiert. Kanten liegen je
 * Zeile in Listen (w->buf ist dann frei); passen sie nicht, sucht jede Zeile selbst */
static int xs[64];
static int8_t ds[64];
struct hit { int16_t at; int8_t d; uint16_t next; };
#define NHIT ((sizeof w->buf - 512) / sizeof(struct hit))
static int listed;
static void cross(int v, int o, int n)
{
    uint16_t *head = (uint16_t *)(void *)w->buf;
    struct hit *k = (struct hit *)(void *)(w->buf + 512);
    unsigned i, m = 0;
    memset(head, 0, 512);
    listed = 0;
    for (i = nedge; i--;) {
        const int *e = w->e[i];
        int pa = e[1 - v], pb = e[3 - v], qa = e[v], qb = e[2 + v];
        int r = (pa + 31) >> 6, r1 = (pb + 31) >> 6, d = 1, t;
        if (r == r1)
            continue;
        if (r > r1) { t = r; r = r1; r1 = t; d = -1; }
        r -= o;
        r1 -= o;
        r = r < 0 ? 0 : r;
        r1 = r1 > n ? n : r1;
        for (; r < r1; r++) {
            if (m == NHIT)
                return;
            k[m].at = (int16_t)(qa + ((o + r) * 64 + 32 - pa) * (qb - qa) / (pb - pa));
            k[m].d = (int8_t)d;
            k[m].next = head[r];
            head[r] = (uint16_t)++m;
        }
    }
    listed = 1;
}
static int hits(int v, int r, int c)
{
    const struct hit *h = (const struct hit *)(void *)(w->buf + 512);
    unsigned m = listed ? ((uint16_t *)(void *)w->buf)[r] : 0, i;
    int n = 0, k;
    for (i = 0; n < 64; i++) {
        int x, d;
        if (listed) {
            if (!m)
                break;
            x = h[m - 1].at;
            d = h[m - 1].d;
            m = h[m - 1].next;
        } else {
            const int *e = w->e[i];
            int pa, pb;
            if (i >= nedge)
                break;
            pa = e[1 - v];
            pb = e[3 - v];
            if ((pa > c) == (pb > c))
                continue;
            d = pa > c ? -1 : 1;
            x = e[v] + (c - pa) * (e[2 + v] - e[v]) / (pb - pa);
        }
        for (k = n++; k && xs[k - 1] > x; k--) {
            xs[k] = xs[k - 1];
            ds[k] = ds[k - 1];
        }
        xs[k] = x;
        ds[k] = (int8_t)d;
    }
    return n;
}
static void fill(int x0, int y0, int wd, int h, int pitch)
{
    uint8_t *z = w->row;
    int r, k, n;
    memset(z, 0, (unsigned)(pitch * h));
    cross(0, y0, h);
    for (r = 0; r < h; r++, z += pitch) {
        int wind = 0;
        n = hits(0, r, (y0 + r) * 64 + 32);
        for (k = 0; k + 1 < n; k++) {
            int a, b, pa, pb;
            wind += ds[k];
            if (!wind)
                continue;
            a = xs[k] - x0 * 64;
            b = xs[k + 1] - x0 * 64;
            pa = (a + 31) >> 6;
            pb = (b + 31) >> 6;
            if (pa >= pb && b > a) {    /* duenner Strich faellt nicht aus */
                pa = (a + b) / 128;
                pb = pa + 1;
            }
            pa = pa < 0 ? 0 : pa;
            pb = pb > wd ? wd : pb;
            for (; pa < pb && pa & 7; pa++)
                z[pa >> 3] |= (uint8_t)(0x80 >> (pa & 7));
            for (; pa + 8 <= pb; pa += 8)
                z[pa >> 3] = 0xFF;
            for (; pa < pb; pa++)
                z[pa >> 3] |= (uint8_t)(0x80 >> (pa & 7));
        }
    }
    cross(1, x0, wd);                   /* duenne waagerechte Striche */
    for (r = 0; r < wd; r++) {
        int wind = 0;
        n = hits(1, r, (x0 + r) * 64 + 32);
        for (k = 0; k + 1 < n; k++) {
            int a, b, q;
            wind += ds[k];
            if (!wind)
                continue;
            a = xs[k] - y0 * 64;
            b = xs[k + 1] - y0 * 64;
            if (b <= a || (a + 31) >> 6 < (b + 31) >> 6)
                continue;
            q = (a + b) >> 7;
            if (q >= 0 && q < h)
                w->row[q * pitch + (r >> 3)] |= (uint8_t)(0x80 >> (r & 7));
        }
    }
}

/* --- Zeichen -------------------------------------------------------------------------- */

#define G(c) ((c) < 32 ? 0U : (unsigned)(c) - 32)
static void draw_glyph(struct slot *r, unsigned no, unsigned c)
{
    struct glyph *g = &r->g[c];
    unsigned nc = 0, i, sz, gid = r->gid[c];
    int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768, adv, wd, h, pitch;
    g->ok = 2;
    g->w = g->h = 0;
    cur = r;
    cur_no = (uint16_t)no;
    if (!f_open(r->face))
        return;
    npt = 0;
    adv = scale(r, hm_adv(&fc[r->face], gid)) + r->bold;
    if (gid && !load(gid, &nc, 0))
        nc = 0, npt = 0;
    if (gid && ph_ok)
        for (i = 0; i < npt; i++)
            w->px[i] = (short)(w->px[i] - ph[0]);
    if (r->hinted) {
        unsigned hw = r->wide ? 0 : ti_hdmx((uint16_t)no)[c];
        if (hw)
            adv = (int)hw + r->bold;
        else if (gid && ph_ok)
            adv = (int)((ph[1] - ph[0] + 32) >> 6) + r->bold;
    }
    g->adv = (uint8_t)(adv > 255 ? 255 : adv < 0 ? 0 : adv);
    if (!nc)
        return;
    if (r->ital)                        /* kursiv nachbilden */
        for (i = 0; i < npt; i++)
            w->px[i] = (short)(w->px[i] + (-w->py[i] * 54 >> 8));
    outline(nc);
    for (i = 0; i < npt; i++) {
        x0 = w->px[i] < x0 ? w->px[i] : x0;
        x1 = w->px[i] > x1 ? w->px[i] : x1;
        y0 = w->py[i] < y0 ? w->py[i] : y0;
        y1 = w->py[i] > y1 ? w->py[i] : y1;
    }
    if (!nedge || x1 <= x0)
        return;
    x0 >>= 6;
    y0 >>= 6;
    wd = ((x1 + 63) >> 6) - x0 + r->bold;
    h = ((y1 + 63) >> 6) - y0;
    wd = wd > 255 ? 255 : wd;
    h = h > 255 ? 255 : h < 1 ? 1 : h;
    pitch = (wd + 7) >> 3;
    fill(x0, y0, wd, h, pitch);
    if (r->bold)                        /* fett nachbilden */
        for (i = 0; i < (unsigned)h; i++) {
            uint8_t *p = w->row + i * (unsigned)pitch, more = 0;
            int k;
            for (k = 0; k < pitch; k++) {
                uint8_t v = p[k];
                p[k] = (uint8_t)(v | v >> 1 | more);
                more = (uint8_t)(v << 7);
            }
        }
    sz = (unsigned)(pitch * h);
    if (r->top + sz > r->cap) {
        uint8_t *b = GuiRealloc(r->bits, (r->top + sz + 2047) & ~1023U);
        if (!b)
            return;
        r->bits = b;
        r->cap = (r->top + sz + 2047) & ~1023U;
    }
    memcpy(r->bits + r->top, w->row, sz);
    g->at = r->top;
    r->top += sz;
    g->w = (uint8_t)wd;
    g->h = (uint8_t)h;
    g->xo = (int16_t)x0;
    g->yo = (int16_t)y0;
}
#define S(f) (sl[((f) - FT) >> 2])
#define NO(f) ((((f) - FT) >> 2) + 1)
static const struct glyph *glyph(unsigned f, uint8_t ch)
{
    struct slot *r = S(f);
    struct glyph *g = &r->g[G(ch)];
    if (g->ok != 2)
        draw_glyph(r, NO(f), G(ch));
    return g;
}
static int adv(unsigned f, uint8_t ch)
{
    struct slot *r = S(f);
    unsigned c = G(ch);
    struct glyph *g = &r->g[c];
    if (!g->ok) {
        if (r->wide && f_open(r->face)) {       /* ohne Rastern */
            int a = scale(r, hm_adv(&fc[r->face], r->gid[c])) + r->bold +
                    ti_hdmx((uint16_t)NO(f))[c] - 128;
            g->adv = (uint8_t)(a > 255 ? 255 : a < 0 ? 0 : a);
            g->ok = 1;
        } else
            draw_glyph(r, NO(f), c);
    }
    return g->adv;
}
int tt_width(unsigned f, const char *s, int n)
{
    int x = 0;
    while (n-- > 0)
        x += adv(f, (uint8_t)*s++);
    return x * S(f)->mul;
}
int tt_height(unsigned f) { return (S(f)->asc + S(f)->desc) * S(f)->mul; }
int tt_ascent(unsigned f) { return S(f)->asc * S(f)->mul; }
void tt_metrics(unsigned f, TEXTMETRIC *tm)
{
    const struct slot *r = S(f);
    const struct face *c = &fc[r->face];
    tm->tmHeight = (r->asc + r->desc) * r->mul;
    tm->tmAscent = r->asc * r->mul;
    tm->tmDescent = r->desc * r->mul;
    tm->tmInternalLeading = r->intl * r->mul;
    tm->tmAveCharWidth = r->avgw * r->mul;
    tm->tmMaxCharWidth = r->maxw * r->mul;
    tm->tmWeight = r->bold || c->style & 1 ? FW_BOLD : FW_NORMAL;
    tm->tmItalic = r->ital || c->style & 2;
    tm->tmUnderlined = (f - FT) & 1;
    tm->tmStruckOut = (f - FT) >> 1 & 1;
    tm->tmCharSet = c->sym ? 2 : 0;
    tm->tmPitchAndFamily = (BYTE)(c->pitch ? 0x36 : 0x27);
}

/* --- Verwirklichen ---------------------------------------------------------------------- */

int tt_spec(const LOGFONT *lf, struct ttspec *s)
{
    unsigned style = (lf->lfWeight > 550) | (lf->lfItalic ? 2 : 0);
    int f = find(lf, style), h = lf->lfHeight;
    if (f < 0)
        return 0;
    if (!w && !(w = GuiAlloc(sizeof *w)))
        return 0;
    h = !h ? 13 : h < 0 ? -h : (int)em_of((unsigned)f, h);
    /* groesser als EMMAX: kleiner rastern und beim Schreiben vergroessern */
    h = h < 4 ? 4 : h > 8 * EMMAX ? 8 * EMMAX : h;
    s->mul = (uint8_t)((h + EMMAX - 1) / EMMAX);
    s->ppem = (uint16_t)((h + s->mul - 1) / s->mul);
    s->face = (uint16_t)f;
    style &= ~(unsigned)fc[f].style;
    s->bold = style & 1;
    s->ital = style >> 1;
    s->line = (uint8_t)((lf->lfUnderline != 0) | (lf->lfStrikeOut != 0) << 1);
    return 1;
}
unsigned tt_use(const struct ttspec *s)         /* DF_* oder ab FT */
{
    struct slot *r;
    unsigned i, k, old = 0;
    const struct face *f = &fc[s->face];
    for (i = 0; i < NSLOT; i++) {
        r = sl[i];
        if (r && r->used && r->face == s->face && r->ppem == s->ppem && r->bold == s->bold &&
            r->ital == s->ital && r->mul == s->mul) {
            r->stamp = ++clk;
            return FT + (i << 2) + s->line;
        }
        if (sl[old] && sl[old]->used && (!r || !r->used || r->stamp < sl[old]->stamp))
            old = i;
    }
    if (!sl[old] && !(sl[old] = GuiAlloc(sizeof *r)))
        return DF_UI;
    r = sl[old];
    GuiFree(r->bits);
    GuiFree(tt_block[old + 1]);
    tt_block[old + 1] = 0;
    memset(r, 0, sizeof *r);
    r->face = s->face;
    r->ppem = s->ppem;
    r->bold = s->bold;
    r->ital = s->ital;
    r->mul = s->mul;
    if (!f_open(s->face))
        return DF_UI;
    r->asc = scale(r, f->ya);
    r->desc = scale(r, f->yd);
    for (k = heights(r), i = 0; i < k; i++)
        if (be16(w->buf + i * 6) == r->ppem) {
            r->asc = sbe16(w->buf + i * 6 + 2);
            r->desc = -sbe16(w->buf + i * 6 + 4);
            break;
        }
    r->intl = r->asc + r->desc > r->ppem ? r->asc + r->desc - r->ppem : 0;
    r->avgw = scale(r, f->avg) + r->bold;
    r->maxw = scale(r, f->mx) + r->bold;
    if (map_load(f))
        for (i = 0; i < 224; i++) {
            k = f->sym ? 0xF020 + i : unicode(i + 32);
            r->gid[i] = (uint16_t)(k ? lookup(k) : 0);
        }
    hint(r, old + 1);
    r->used = 1;
    r->stamp = ++clk;
    return FT + (old << 2) + s->line;
}

void tt_get(unsigned f, struct ttspec *s)
{
    const struct slot *r = S(f);
    *s = (struct ttspec){ r->face, r->ppem, r->bold, r->ital, (uint8_t)((f - FT) & 3), r->mul };
}

/* --- Schreiben --------------------------------------------------------------------------- */

#define STRIP   256                     /* Punkte je Stueck */
static uint8_t *strip;
static unsigned strip_n;
/* Spalten lo bis hi, Zeilen t bis b von strip, jeder Punkt m mal m gross */
static void enlarged(struct dc *d, int x, int y, int lo, int hi, int t, int b, int pitch, int m,
                     uint32_t fg)
{
    for (; t < b; t++) {
        const uint8_t *q = strip + t * pitch;
        int i, k;
        for (i = lo; i < hi; i = k) {
            for (; i < hi && !(q[i >> 3] & 0x80 >> (i & 7)); i++)
                ;
            for (k = i; k < hi && q[k >> 3] & 0x80 >> (k & 7); k++)
                ;
            if (k > i)
                d_fill(d, x + i * m, y + t * m, (k - i) * m, m, fg);
        }
    }
}
void tt_text(struct dc *d, int x, int y, const char *s, int n, unsigned f, uint32_t fg, uint32_t bg)
{
    const struct slot *r = S(f);
    int m = r->mul, h = r->asc + r->desc, end = x + (n > 0 ? tt_width(f, s, n) : 0), from = x;
    unsigned need;
    if (n <= 0)
        return;
    if (bg != DC_NONE)
        d_fill(d, x, y, end - x, h * m, bg);
    /* ein Rand oben und unten fuer Zeichen, die ueber die Zelle ragen, links und
     * rechts fuer kursive */
    need = (STRIP + 512) / 8 * (unsigned)(h + 64);
    if (need > strip_n) {
        GuiFree(strip);
        strip = GuiAlloc(need);
        strip_n = strip ? need : 0;
        if (!strip)
            return;
    }
    while (n > 0) {
        const int pitch = (STRIP + 512) / 8, left = 64, up = 32, max = STRIP + 512;
        int at = 0, lo = max, hi = 0, t = h + 64, b = 0, i;
        memset(strip, 0, (unsigned)(pitch * (h + 64)));
        while (n > 0 && at < STRIP) {
            const struct glyph *g = glyph(f, (uint8_t)*s++);
            int gx = left + at + g->xo, gy = up + r->asc + g->yo, gp = (g->w + 7) >> 3, k;
            const uint8_t *q = r->bits + g->at;
            n--;
            at += g->adv;
            if (!g->w || gx < 0 || gx + g->w > max)
                continue;
            for (k = 0; k < g->h; k++, q += gp) {
                uint8_t *o;
                if (gy + k < 0 || gy + k >= h + 64)
                    continue;
                o = strip + (gy + k) * pitch + (gx >> 3);
                for (i = 0; i < gp; i++) {
                    o[i] |= (uint8_t)(q[i] >> (gx & 7));
                    if (gx & 7 && q[i] << (8 - (gx & 7)) & 0xFF)
                        o[i + 1] |= (uint8_t)(q[i] << (8 - (gx & 7)));
                }
            }
            lo = gx < lo ? gx : lo;
            hi = gx + g->w > hi ? gx + g->w : hi;
            t = gy < t ? gy : t;
            b = gy + g->h > b ? gy + g->h : b;
        }
        t = t < 0 ? 0 : t;
        b = b > h + 64 ? h + 64 : b;
        lo &= ~7;
        if (m > 1)
            enlarged(d, x - left * m, y - up * m, lo, hi, t, b, pitch, m, fg);
        else if (hi > lo && b > t)
            d_mono(d, x + lo - left, y + t - up, hi - lo, b - t, strip + t * pitch + (lo >> 3), pitch, fg);
        x += at * m;
    }
    if ((f - FT) & 1)
        d_fill(d, from, y + (r->asc + 1 + r->ppem / 24) * m, end - from, (1 + r->ppem / 24) * m, fg);
    if ((f - FT) & 2)
        d_fill(d, from, y + (r->asc - r->ppem * 5 / 16) * m, end - from, (1 + r->ppem / 24) * m, fg);
}

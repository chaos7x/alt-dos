/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WRITE - Schreibprogramm der Oberflaeche (docs/GUI-NATIV.md "Zubehoer")
 *
 * Eigener Entwurf nach dem Vorbild von Write aus Windows 3.1: Zeichen- und
 * Absatzformate, Tabulatoren, Bilder, Kopf-/Fusszeile, Drucken. Dateiformat
 * .WRI nach dem Windows-SDK 3.1 (Programmer's Reference, Band 4, Kapitel 8).
 *
 * Text (tx) und Formatnummern (at) liegen in zwei gleich langen Segmenten.
 * Ein Absatz endet mit CR LF; at[] ist beim LF die Nummer des Absatzformats
 * (pft[]), beim Bildzeichen C_PIC die des Bildes (pic[]), sonst die des
 * Zeichenformats (cft[]). Kopf- und Fusszeile stehen vor bs, der Text ab bs.
 * Bilder und OLE-Objekte bleiben Byte fuer Byte in einer Arbeitsdatei.
 *
 * ln[] sind die Bildschirmzeilen (Anfang, Hoehe). fmtline() setzt eine Zeile
 * fuer das gerade gewaehlte Geraet (Bildschirm oder Drucker) und hinterlaesst
 * xp[] (Lage je Zeichen); Zeichnen, Maus und Drucken benutzen dasselbe.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"

/* 16 Bit in der Datei und in den Ablagen: WORD hat in der 7.x 32 */
typedef unsigned short W16;
#ifdef FAPI32
typedef int CW;                         /* Breiten: atgui.h hat dort int  */
#define MK_FP(s, o) ((void *)((s) + (WORD)(o)))
#else
typedef short CW;
#define MK_FP(s, o) ((void __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))
#define SEG(p) ((WORD)((unsigned long)(void __far *)(p) >> 16))
#endif

#define ID_NEW   1
#define ID_OPEN  2
#define ID_SAVE  3
#define ID_SAVEAS 4
#define ID_PRINT 5
#define ID_PAGES 6
#define ID_EXIT  7
#define ID_UNDO  10
#define ID_CUT   11
#define ID_COPY  12
#define ID_PASTE 13
#define ID_PIC   14
#define ID_ALL   15
#define ID_FIND  20
#define ID_NEXT  21
#define ID_REPL  22
#define ID_GOTO  23
#define ID_PLAIN 30
#define ID_BOLD  31
#define ID_ITAL  32
#define ID_UNDER 33
#define ID_SUPER 34
#define ID_SUB   35
#define ID_SMALL 36
#define ID_BIG   37
#define ID_FONT  38
#define ID_PNORM 40
#define ID_JC    41                     /* 41..44 links, Mitte, rechts, Block */
#define ID_LINE  45                     /* 45..47 ein-, anderthalb-, zweizeilig */
#define ID_IND   48
#define ID_HEAD  50
#define ID_FOOT  51
#define ID_RULER 52
#define ID_TABS  53
#define ID_PAGE  54
#define ID_INFO  60
#define ID_VBAR  100
#define ID_HBAR  101

#define TMAX   64000U                   /* Zeichen im Dokument            */
#define NLMAX  16000                    /* Bildschirmzeilen               */
#define NCF    240
#define NPF    100
#define NPIC   40
#define NFT    32
#define NFC    14                       /* geoeffnete Schriften           */
#define MAXL   400                      /* Zeichen je Zeile               */
#define NTAB   14
#define NPG    300
#define C_PAGE 1                        /* Seitenzahl (Kopf-/Fusszeile)   */
#define C_PIC  2
#define C_FF   12
#define C_HYP  31                       /* bedingter Trennstrich          */
#define LM     20                       /* Rand links vom Text            */
#define SBW    17
#define LBH    72                       /* Hoehe der Zeilenbitmap         */

#define F_B 1
#define F_I 2
#define F_U 4
struct cf { BYTE ft, hps, fl, pos; };
struct pf { BYTE jc, rhc; short le, ri, le1; WORD line; BYTE nt, x;
            struct { WORD x; BYTE jc, r; } t[NTAB]; };
struct ln { WORD cp, h; };
struct pic { BYTE hd[40]; unsigned long off, len;       /* in der Arbeitsdatei */
             unsigned long doff;        /* Bilddaten                      */
             BYTE kind, planes, bpp;    /* 0 keine, 1 Bitmap, 2 DIB       */
             short bw, bh, wb; };
#define PW(p, o) (*(W16 *)((p)->hd + (o)))

static char __far *tx;
static BYTE __far *at;
static struct ln __far *ln;
static WORD tn, bs;
static short nl;
static struct cf cft[NCF];
static struct pf pft[NPF];
static BYTE cfu[NCF], pfu[NPF];
static struct pic pic[NPIC];
static WORD npic;
static struct { BYTE fam, cs; char name[32]; } ftab[NFT];
static WORD nft;
static WORD th = 0xFFFF;                /* Arbeitsdatei fuer Bilder       */
static unsigned long tpos;
static char tname[80];

/* Seite in Zwanzigstelpunkt */
struct sep { W16 ymac, xmac, pgn, top, dya, left, dxa, x, head, foot; };
static struct sep sp;
#define NSEP 10
static const W16 sepdef[NSEP] = { 15840, 12240, 0xFFFF, 1440, 12960, 1800, 8640, 0x100, 1080, 14760 };
static WORD pg[NPG], npg;               /* Seitenanfaenge                 */

static HWND hmain, hvb, hhb;
static HMENU mb;
static short W, H, top, toff, hx, rulh = 38; /* toff: hohe Zeile oben angeschnitten */
static WORD ca, sa;                     /* Schreibmarke, Anker            */
static short goalx = -1;
static BYTE cfi;                        /* Format fuer neu Getipptes      */
static BYTE con, focus, dirty, astext, drag, inch;
static short cx_, cy_, chh;             /* Schreibmarke auf dem Schirm    */
static char file[FAPI_PATHLEN], ofile[FAPI_PATHLEN], line[300];
static BYTE tpl[1400];
static HBITMAP lbm;
static HDC ldc;
static short lbw;
static WORD rseg;                       /* innere Zwischenablage, Bildstreifen */
static WORD clseg, cln;

static void err(const char *t)
{
    GuiMessageBox(hmain, t, "Schreibprogramm", MB_OK | MB_ICONEXCLAMATION);
}

/* ---- Speicher ----------------------------------------------------------- */
#ifndef FAPI32
void mvup(WORD seg, WORD d, WORD s, WORD n);
#pragma aux mvup = "push ds" "mov ds,ax" "mov es,ax" "cld" "shr cx,1" "rep movsw" \
    "adc cx,cx" "rep movsb" "pop ds" parm [ax] [di] [si] [cx] modify [si di cx es];
void mvdn(WORD seg, WORD d, WORD s, WORD n);
#pragma aux mvdn = "push ds" "mov ds,ax" "mov es,ax" "std" "rep movsb" "cld" "pop ds" \
    parm [ax] [di] [si] [cx] modify [si di cx es];
#endif
static void fcpy(void __far *d, const void __far *s, WORD n)
{
    BYTE __far *a = d;
    const BYTE __far *b = s;
    while (n--) *a++ = *b++;
}
/* Luecke bei a von dn auf n Byte bringen */
static void shift(void __far *p, WORD a, WORD dn, WORD n)
{
    WORD k = tn - a - dn;
#ifdef FAPI32
    if (n != dn) memmove((char *)p + a + n, (char *)p + a + dn, k);
#else
    if (n < dn) mvup(SEG(p), a + n, a + dn, k);
    else if (n > dn && k) mvdn(SEG(p), a + n + k - 1, a + dn + k - 1, k);
#endif
}

/* ---- Formattabellen ------------------------------------------------------ */
static WORD useg, un, unew, ucp, ucap;  /* Rueckgaengig                   */
static BYTE uon, utyp;
#define UP ((W16 __far *)MK_FP(useg, 0))
#define CP_ ((W16 __far *)MK_FP(clseg, 0))

static BOOL eqb(const void *a, const void *b, WORD n)
{
    const BYTE *x = a, *y = b;
    while (n--)
        if (*x++ != *y++) return 0;
    return 1;
}
static void mark(BYTE c, BYTE a)
{
    if (c == '\n') pfu[a] = 1;
    else if (c != C_PIC) cfu[a] = 1;
}
static void gc(void)
{
    WORD i;
    for (i = 0; i < NCF; i++) cfu[i] = 0;
    for (i = 0; i < NPF; i++) pfu[i] = 0;
    for (i = 0; i < tn; i++) mark(tx[i], at[i]);
    for (i = 0; uon && i < un; i++) mark((BYTE)UP[i], UP[i] >> 8);
    for (i = 0; i < cln; i++) mark((BYTE)CP_[i], CP_[i] >> 8);
    cfu[cfi] = cfu[0] = pfu[0] = 1;
}
static BYTE newcf(const struct cf *c)
{
    short i, k, f = -1;
    for (k = 0; k < 2; k++) {
        for (i = 0; i < NCF; i++) {
            if (!cfu[i]) { if (f < 0) f = i; continue; }
            if (*(DWORD *)&cft[i] == *(const DWORD *)c) return (BYTE)i;
        }
        if (f >= 0) {
            *(DWORD *)&cft[f] = *(const DWORD *)c;
            cfu[f] = 1;
            return (BYTE)f;
        }
        gc();
    }
    return 0;
}
static BYTE newpf(const struct pf *c)
{
    short i, k, f = -1;
    for (k = 0; k < 2; k++) {
        for (i = 0; i < NPF; i++) {
            if (!pfu[i]) { if (f < 0) f = i; continue; }
            if (eqb(&pft[i], c, sizeof(*c))) return (BYTE)i;
        }
        if (f >= 0) {
            for (i = 0; i < sizeof(*c); i++) ((BYTE *)&pft[f])[i] = ((const BYTE *)c)[i];
            pfu[f] = 1;
            return (BYTE)f;
        }
        gc();
    }
    return 0;
}
static void pfdef(struct pf *p)
{
    WORD i;
    for (i = 0; i < sizeof(*p); i++) ((BYTE *)p)[i] = 0;
    p->line = 240;
}

/* Schrift eintragen -> Nummer */
static BYTE addfont(const char *name, BYTE fam)
{
    static char fl[4096];
    WORD i, k;
    for (i = 0; i < nft; i++)
        if (same_full(ftab[i].name, name)) return (BYTE)i;
    if (nft == NFT) return 0;
    scopy(ftab[nft].name, name, 32);
    ftab[nft].fam = fam;
    ftab[nft].cs = 0;
    GuiFontList(fl, sizeof(fl));
    for (k = 0; fl[k]; ) {
        if (same_full(fl + k + 1, name)) {
            if (fl[k] & GFL_SYMBOL) ftab[nft].cs = 2;
            if (fl[k] & GFL_OEM) ftab[nft].cs = 255;
            break;
        }
        for (k++; fl[k]; k++)
            ;
        k++;
    }
    return (BYTE)nft++;
}

/* ---- Geraet und Schriften -------------------------------------------------- */
static struct fc { struct cf k; HFONT h; WORD use; short asc, desc; CW w[256]; } fcs[NFC];
static HDC dv;                          /* zum Messen                     */
static short dpix, dpiy;
static WORD fuse;

static void flushfonts(void)
{
    short i;
    if (dv) GuiSelectObjectB(dv, GuiGetStockObject(SYSTEM_FONT));
    for (i = 0; i < NFC; i++) {
        if (fcs[i].h) GuiDeleteObject(fcs[i].h);
        fcs[i].h = 0;
        fcs[i].use = 0;
    }
    fuse = 0;
}
static void setdev(HDC dc, short x, short y)
{
    flushfonts();
    dv = dc;
    dpix = x;
    dpiy = y;
}
static short tw(short v, short dpi)
{
    long l = (long)v * dpi;
    return (short)((l < 0 ? l - 720 : l + 720) / 1440);
}
static struct fc *font(BYTE ci)
{
    static LOGFONT lf;
    static TEXTMETRIC tm;
    struct cf k;
    short i, o = 0;
    k = cft[ci];
    if (k.pos) {
        k.pos = 1;
        k.hps = k.hps > 12 ? (BYTE)((WORD)k.hps * 2 / 3) : 8;
    }
    if (++fuse > 60000U) {
        fuse = 1;
        for (i = 0; i < NFC; i++) fcs[i].use = 0;
    }
    for (i = 0; i < NFC; i++) {
        if (fcs[i].h && *(DWORD *)&fcs[i].k == *(DWORD *)&k) {
            fcs[i].use = fuse;
            return &fcs[i];
        }
        if (fcs[i].use < fcs[o].use) o = i;
    }
    if (fcs[o].h) {
        GuiSelectObjectB(dv, GuiGetStockObject(SYSTEM_FONT));
        if (ldc) GuiSelectObjectB(ldc, GuiGetStockObject(SYSTEM_FONT));
        GuiDeleteObject(fcs[o].h);
    }
    lf.lfHeight = -(short)(((DWORD)k.hps * (WORD)dpiy + 72) / 144);
    lf.lfWeight = k.fl & F_B ? 700 : 400;
    lf.lfItalic = (k.fl & F_I) != 0;
    lf.lfUnderline = (k.fl & F_U) != 0;
    lf.lfCharSet = ftab[k.ft].cs;
    lf.lfPitchAndFamily = ftab[k.ft].fam & 0xF0;
    scopy(lf.lfFaceName, ftab[k.ft].name, 32);
    fcs[o].k = k;
    fcs[o].use = fuse;
    fcs[o].h = GuiCreateFontIndirect(&lf);
    GuiSelectObjectB(dv, fcs[o].h);
    GuiGetTextMetrics(dv, &tm);
    fcs[o].asc = tm.tmAscent;
    fcs[o].desc = tm.tmDescent + tm.tmExternalLeading;
    GuiGetCharWidth(dv, 0, 255, fcs[o].w);
    return &fcs[o];
}

/* ---- Zeile setzen ------------------------------------------------------------ */
static char lc[MAXL + 2];
static BYTE la[MAXL + 2];
static short xp[MAXL + 2], fn, fh, fa;  /* Zeichen, Hoehe, Grundlinie     */
static WORD fe, curpg = 1, pgn1 = 1;    /* Anfang der naechsten Zeile     */
static BYTE fjust;
static struct pf *fp;
static WORD pcs = 1, pce;               /* Absatz, zu dem fp gehoert      */

static WORD pstart(WORD cp) { while (cp && tx[cp - 1] != '\n') cp--; return cp; }
static WORD pend(WORD cp) { while (cp < tn - 1 && tx[cp] != '\n') cp++; return cp; }

static short offs(BYTE pos)             /* Hoch-/Tiefstellung in Punkten  */
{
    short v = pos < 128 ? pos : (short)pos - 256;
    return (short)((long)v * dpiy / 144);
}
static short picw(struct pic *p)
{
    WORD m = PW(p, 36);
    return tw((short)((DWORD)PW(p, 10) * (m ? m : 1000) / 1000), dpix);
}
static short pich(struct pic *p)
{
    WORD m = PW(p, 38);
    return tw((short)((DWORD)PW(p, 12) * (m ? m : 1000) / 1000), dpiy);
}
static short pgwidth(struct fc *f)
{
    static char t[8];
    short w = 0;
    char *p = t;
    acc_num(t, curpg, 0);
    while (*p) w += f->w[(BYTE)*p++];
    return w;
}

static void fmtline(WORD cp)
{
    short i, x, w, right, asc = 0, desc = 0, brk = 0, bi, o, k, lasttab = 0, s, e;
    short tx0 = 0, tdec = -1, tpos_ = 0;
    BYTE c, cl = 0, hard = 0;
    struct fc *f = 0;
    struct pic *pp = 0;
    if (cp < pcs || cp > pce) {
        pcs = pstart(cp);
        pce = pend(cp);
        fp = &pft[at[pce]];
    }
    x = tw(fp->le + (cp == pcs ? fp->le1 : 0), dpix);
    if (x < -LM) x = -LM;
    right = tw((short)(sp.dxa - fp->ri), dpix);
    if (right < x + 24) right = x + 24;
    fjust = 0;
    for (i = 0; ; i++) {
        if (i == MAXL || cp + i > pce) break;
        c = lc[i] = tx[cp + i];
        la[i] = at[cp + i];
        xp[i] = x;
        if (c == C_PIC) {
            if (i) break;
            pp = &pic[la[0]];
            x += picw(pp) + tw(PW(pp, 8), dpix);
            i = 1;
            xp[1] = x;
            if (tx[cp + 1] == '\r') {   /* Absatzende gehoert dazu        */
                lc[1] = '\r';
                la[1] = at[cp + 1];
                hard = 1;
            }
            break;
        }
        if (!f || la[i] != cl) {
            cl = la[i];
            f = font(cl);
            o = offs(cft[cl].pos);
            if (f->asc + o > asc) asc = f->asc + o;
            if (f->desc - o > desc) desc = f->desc - o;
        }
        if (c == '\r') { hard = 1; break; }
        if (c == C_FF) { i++; xp[i] = x; hard = 2; break; }
        if (c == '\t') {
            s = x;
            for (k = 0; k < fp->nt; k++) {
                s = tw(fp->t[k].x, dpix);
                if (s > x) break;
            }
            tdec = -1;
            if (k == fp->nt) {
                /* Vorgabe jeden halben Zoll; vorher der haengende Einzug  */
                s = tw(fp->le, dpix);
                if (!(cp == pcs && fp->le1 < 0 && s > x)) {
                    w = dpix / 2;
                    s = (x < 0 ? 0 : x / w + 1) * w;
                }
            } else if (fp->t[k].jc) {
                tdec = i + 1;           /* folgender Text rueckt nach links */
                tpos_ = s;
                tx0 = x;
            }
            if (s > right && i) goto wrap;
            x = tdec >= 0 ? tx0 : s;
            lasttab = i + 1;
            brk = i + 1;
            if (tdec >= 0) {            /* Breite bis zum Komma vorab     */
                WORD q = cp + i + 1;
                struct fc *g;
                for (w = 0; q < pce; q++) {
                    c = tx[q];
                    if (c < ' ' || c == ' ' || ((c == ',' || c == '.') && (tx[q + 1] < '0' || tx[q + 1] > '9' || w))) break;
                    g = font(at[q]);
                    w += g->w[c];
                }
                f = font(cl);
                x = tpos_ - w > tx0 ? tpos_ - w : tx0;
            }
            continue;
        }
        w = c == C_HYP ? 0 : c == C_PAGE ? pgwidth(f) : f->w[c];
        if (x + w > right && c != ' ')
            goto wrap;
        x += w;
        if (c == ' ' || c == '-' || c == C_HYP) brk = i + 1;
        continue;
    wrap:
        if (brk > 0) i = brk;
        else if (!i) {                  /* wenigstens ein Zeichen         */
            x += w;
            i = 1;
        }
        xp[i] = i < MAXL && brk > 0 ? xp[i] : x;
        if (lc[i - 1] == C_HYP) xp[i] = xp[i - 1] + font(la[i - 1])->w['-'];
        fjust = fp->jc == 3;
        break;
    }
    if (i > 0 && !hard && !pp) xp[i] = xp[i] ? xp[i] : x;
    if (hard) xp[i] = x;
    fn = i;
    fe = cp + i + (hard == 1 ? 2 : 0);
    if (pp) {
        k = tw(PW(pp, 8), dpix);
        xp[0] += k;
        asc = pich(pp);
        desc = 0;
        if (asc < 4) asc = 4;
    }
    if (!asc) {                         /* leer oder nur Bild             */
        f = font(la[0]);
        asc = f->asc;
        desc = f->desc;
    }
    fa = asc;
    fh = asc + desc;
    if (fp->line > 240 && !pp) {
        k = (short)((DWORD)(WORD)fh * fp->line / 240);
        fa += k - fh;
        fh = k;
    }
    /* Ausrichtung: Leerzeichen am Ende zaehlen nicht */
    for (e = fn; e > 0 && lc[e - 1] == ' '; e--)
        ;
    o = right - xp[e];
    if (o <= 0 || lasttab && fp->jc != 3) o = o > 0 && !lasttab ? o : 0;
    if (fp->jc == 1) o /= 2;
    if (fp->jc == 1 || fp->jc == 2) {
        for (k = 0; k <= fn; k++) xp[k] += o;
    } else if (fjust && o > 0) {
        for (s = 0, k = lasttab; k < e; k++) s += lc[k] == ' ';
        if (!s) { fjust = 0; return; }
        for (bi = 0, k = lasttab; k <= fn; k++) {
            xp[k] += (short)((long)o * bi / s);
            if (k < e && lc[k] == ' ') bi++;
        }
    } else
        fjust = 0;
}

/* ---- Bilder --------------------------------------------------------------------- */
static BYTE rb[1200];
static BOOL trd(unsigned long pos, void *p, WORD n)
{
    return !DosSeek(th, &pos) && DosRead(th, p, n) == n;
}
static BOOL tmpopen(void)
{
    static char d[80];
    if (th != 0xFFFF) return 1;
    if (FAPI_FAILED(DosGetEnv("TEMP", d, sizeof(d) - 14)) || !d[0])
        if (FAPI_FAILED(DosGetEnv("TMP", d, sizeof(d) - 14)) || !d[0])
            scopy(d, ".", sizeof(d));
    join(tname, d, "~WR", sizeof(tname));
    acc_num(tname + slen(tname), GuiInstance() % 10000, 0);
    scat(tname, ".TMP", sizeof(tname));
    th = DosCreate(tname);
    if (FAPI_FAILED(th)) {
        th = 0xFFFF;
        err("Die Arbeitsdatei f\xFCr Bilder l\xE4\xDFt sich nicht anlegen.");
        return 0;
    }
    tpos = 0;
    return 1;
}
static BOOL tadd(const void *p, WORD n)
{
    if (DosSeek(th, &tpos) || DosWrite(th, p, n) != n) return 0;
    tpos += n;
    return 1;
}
static void tmpclose(void)
{
    if (th == 0xFFFF) return;
    DosClose(th);
    DosDelete(tname);
    th = 0xFFFF;
}

/* Kopf einer alten Bitmap (Typ, Breite, Hoehe, Byte je Zeile, Ebenen, Bit) */
static void setddb(struct pic *p, const BYTE *b, unsigned long bits)
{
    const W16 *w = (const W16 *)b;
    p->bw = w[1];
    p->bh = w[2];
    p->wb = w[3];
    p->planes = b[8];
    p->bpp = b[9];
    p->doff = bits;
    p->kind = p->bw > 0 && p->bh > 0 && p->wb > 0 && p->wb <= 6400;
}
/* erstes Bild einer Metadatei suchen */
static void scanmf(struct pic *p, unsigned long o, unsigned long end)
{
    static BYTE r[40];
    unsigned long n;
    WORD f, k, lim = 2000;
    if (!trd(o, r, 18)) return;
    if (*(W16 *)r > 2) return;
    o += 18;
    while (o + 6 <= end && lim-- && trd(o, r, 6)) {
        n = *(DWORD *)r;
        f = *(W16 *)(r + 4);
        if (!f || n < 3) return;
        k = f == 0x0F43 ? 28 : f == 0x0B41 || f == 0x0B23 ? 26 : f == 0x0940 || f == 0x0922 ? 22 : f == 0x0D33 ? 24 : 0;
        if (k && n * 2 > k + 12) {
            if (f == 0x0B23 || f == 0x0922) {
                if (trd(o + k, r, 10)) setddb(p, r, o + k + 10);
            } else {
                p->doff = o + k;
                p->kind = 2;
            }
            return;
        }
        o += n * 2;
    }
}
/* Laenge + Zeichenkette ueberspringen; z = erste Zeichen */
static unsigned long olestr(unsigned long o, char *z, WORD n)
{
    unsigned long l;
    z[0] = 0;
    if (!trd(o, &l, 4) || l > 1000) return 0;
    if (l) {
        if (l < n) n = (WORD)l;
        trd(o + 4, z, n);
        z[n - 1] = 0;
    }
    return o + 4 + l;
}
/* OLE 1: Kopf, Klasse, Thema, Objekt, Daten, dahinter die Darstellung */
static void scanole(struct pic *p, unsigned long o, unsigned long end)
{
    static char z[20];
    DWORD d[2], l;
    short k;
    if (!trd(o, d, 8)) return;
    o += 8;
    if (d[1] != 5) {
        for (k = 0; k < 3; k++)
            if (!(o = olestr(o, z, sizeof(z)))) return;
        if (d[1] == 1) {                /* verknuepft: Netz, Art, Fassung */
            if (!(o = olestr(o, z, sizeof(z)))) return;
            o += 4;
        } else {
            if (!trd(o, &l, 4)) return;
            o += 4 + l;
        }
        if (o + 8 > end || !trd(o, d, 8) || d[1] != 5) return;
        o += 8;
    }
    if (!(o = olestr(o, z, sizeof(z)))) return;
    if (!trd(o + 8, &l, 4)) return;
    o += 12;
    if (same(z, "METAFILEPICT")) scanmf(p, o + 8, end);
    else if (same(z, "DIB")) { p->doff = o; p->kind = 2; }
    else if (same(z, "BITMAP")) { if (trd(o, rb, 14)) setddb(p, rb, o + 14); }
}
/* Kopf lesen und Bilddaten suchen */
static void picinfo(struct pic *p)
{
    unsigned long o, end = p->off + p->len;
    WORD i, mm;
    for (i = 0; i < 40; i++) p->hd[i] = 0;
    p->kind = 0;
    trd(p->off, p->hd, p->len < 40 ? (WORD)p->len : 40);
    mm = PW(p, 0);
    o = p->off + (PW(p, 30) >= 32 && PW(p, 30) < 200 ? PW(p, 30) : 40);
    if (mm == 0xE3) setddb(p, p->hd + 16, o);
    else if (mm == 0xE4) scanole(p, o, end);
    else scanmf(p, o, end);
    if (!PW(p, 10)) PW(p, 10) = 1440;
    if (!PW(p, 12)) PW(p, 12) = 1440;
}

static const BYTE vga[16][3] = { {0,0,0}, {0,0,128}, {0,128,0}, {0,128,128}, {128,0,0}, {128,0,128}, {128,128,0}, {192,192,192},
    {128,128,128}, {0,0,255}, {0,255,0}, {0,255,255}, {255,0,0}, {255,0,255}, {255,255,0}, {255,255,255} };

/* Bild in Streifen zeichnen; 0 = keine Bilddaten */
static BOOL drawdata(HDC dc, struct pic *p, short x, short y, short w, short h)
{
    static BYTE bi[40 + 1024];
    BYTE __far *b = (BYTE __far *)MK_FP(rseg, 0);
    WORD bw, bh, rowb, pal, r, k, n, m, i, j, col, src;
    unsigned long o, comp = 0;
    short y0, y1;
    BYTE bpp;
    for (i = 0; i < sizeof(bi); i++) bi[i] = 0;
    if (p->kind == 2) {
        if (!trd(p->doff, bi, 40)) return 0;
        o = p->doff + 40;
        if (*(DWORD *)bi == 12) {
            W16 *q = (W16 *)bi;
            WORD a = q[2], c = q[3], d = q[5];
            for (i = 0; i < 40; i++) bi[i] = 0;
            *(DWORD *)(bi + 4) = a;
            *(DWORD *)(bi + 8) = c;
            *(W16 *)(bi + 14) = d;
            pal = d <= 8 ? 1 << d : 0;
            if (!trd(p->doff + 12, rb, pal * 3)) return 0;
            for (i = 0; i < pal; i++)
                for (j = 0; j < 3; j++) bi[40 + i * 4 + j] = rb[i * 3 + j];
            o = p->doff + 12 + pal * 3;
        } else {
            if (*(DWORD *)bi != 40) return 0;
            comp = *(DWORD *)(bi + 16);
            bpp = bi[14];
            pal = (WORD)*(DWORD *)(bi + 32);
            if (bpp > 8) pal = 0;
            else if (!pal || pal > (1U << bpp)) pal = 1 << bpp;
            if (pal && !trd(o, bi + 40, pal * 4)) return 0;
            o += pal * 4;
        }
        bpp = bi[14];
        bw = *(W16 *)(bi + 4);
        bh = *(W16 *)(bi + 8);
        if (comp) return 0;
    } else {
        if (p->kind != 1) return 0;
        bw = p->bw;
        bh = p->bh;
        o = p->doff;
        bpp = p->planes * p->bpp;
        if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24) return 0;
        pal = bpp <= 8 ? 1 << bpp : 0;
        for (i = 0; i < pal; i++)
            for (j = 0; j < 3; j++)
                bi[40 + i * 4 + j] = bpp == 1 ? (i ? 255 : 0) : bpp == 4 ? vga[i][2 - j] : (BYTE)i;
        *(DWORD *)(bi + 4) = bw;
    }
    if (!bw || !bh || bw > 4000) return 0;
    *(DWORD *)bi = 40;
    *(W16 *)(bi + 12) = 1;
    *(W16 *)(bi + 14) = bpp;
    *(DWORD *)(bi + 16) = *(DWORD *)(bi + 20) = 0;
    rowb = (WORD)((((DWORD)bw * bpp + 31) >> 5) << 2);
    n = 12000 / rowb;
    if (!n) return 0;
    for (r = 0; r < bh; r += k) {
        k = bh - r < n ? bh - r : n;
        y0 = y + (short)((DWORD)r * (WORD)h / bh);
        y1 = y + (short)((DWORD)(r + k) * (WORD)h / bh);
        if (p->kind == 2) {
            unsigned long q = o + (DWORD)(bh - r - k) * rowb;
            if (DosSeek(th, &q)) return 1;
            for (i = 0; i < k * rowb; i += m) {
                m = k * rowb - i;
                if (m > sizeof(rb)) m = sizeof(rb);
                if (DosRead(th, rb, m) != m) return 1;
                fcpy(b + i, rb, m);
            }
        } else {
            src = p->wb;
            for (i = 0; i < k; i++) {
                BYTE __far *d = b + (k - 1 - i) * rowb;
                for (j = 0; j < rowb; j++) d[j] = 0;
                for (m = 0; m < p->planes; m++) {
                    col = src < sizeof(rb) ? src : sizeof(rb);
                    if (!trd(o + (DWORD)(r + i) * p->planes * src + m * src, rb, col)) return 1;
                    if (p->planes == 1)
                        fcpy(d, rb, rowb < col ? rowb : col);
                    else
                        for (j = 0; j < bw && (j >> 3) < col; j++)
                            if (rb[j >> 3] & (0x80 >> (j & 7)))
                                d[j >> 1] |= (j & 1 ? 1 : 16) << m;
                }
            }
        }
        *(DWORD *)(bi + 8) = k;
        if (y1 > y0)
            GuiStretchDIBits(dc, x, y0, w, y1 - y0, 0, 0, bw, k, b, k * rowb, bi, 40 + pal * 4, SRCCOPY);
    }
    return 1;
}
static void drawpic(HDC dc, struct pic *p, short x, short y, short w, short h)
{
    RECT r;
    if (drawdata(dc, p, x, y, w, h)) return;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    GuiFrameRect(dc, &r, GuiGetStockObject(GRAY_BRUSH));
    GuiSelectObjectB(dc, GuiGetStockObject(dv == ldc ? ANSI_VAR_FONT : SYSTEM_FONT));
    GuiDrawTextB(dc, PW(p, 0) == 0xE4 ? "OLE-Objekt" : "Grafik", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---- Zeile zeichnen ---------------------------------------------------------------- */
static WORD s1, s2;                     /* Markierung sortiert            */
static void sel(void)
{
    s1 = ca < sa ? ca : sa;
    s2 = ca < sa ? sa : ca;
}
/* gesetzte Zeile (fmtline) nach ox, y; mark: Markierung zeigen */
static void drawline(HDC dc, WORD cp, short ox, short y, BOOL mk)
{
    short i, j, k;
    struct fc *f;
    static char t[8];
    BOOL s;
    RECT r;
    HFONT last = 0;
    DWORD ct = 0, cs = 0;
    if (mk) {
        ct = GuiGetSysColor(COLOR_WINDOWTEXT);
        cs = GuiGetSysColor(COLOR_HIGHLIGHTTEXT);
    }
    for (i = 0; i < fn; i = j) {
        s = mk && cp + i >= s1 && cp + i < s2;
        for (j = i + 1; j < fn && la[j] == la[i] && s == (mk && cp + j >= s1 && cp + j < s2); j++) {
            BYTE c = lc[j], b = lc[j - 1];
            if (c < ' ' || b < ' ' || (fjust && b == ' ')) break;
        }
        if (s) {
            r.left = ox + xp[i]; r.right = ox + xp[j]; r.top = y; r.bottom = y + fh;
            GuiFillRect(dc, &r, COLOR_HIGHLIGHT + 1);
        }
        if (lc[i] == C_PIC) {
            struct pic *p = &pic[la[i]];
            drawpic(dc, p, ox + xp[0], y, picw(p), pich(p));
            if (s) GuiInvertRect(dc, &r);
            continue;
        }
        if (mk) GuiSetTextColor(dc, s ? cs : ct);
        f = font(la[i]);
        k = y + fa - f->asc - offs(cft[la[i]].pos);
        if (f->h != last) GuiSelectObjectB(dc, last = f->h);
        if (lc[i] == C_PAGE) {
            acc_num(t, curpg, 0);
            GuiTextOut(dc, ox + xp[i], k, t, slen(t));
        } else if (lc[i] == C_HYP) {
            if (i == fn - 1) GuiTextOut(dc, ox + xp[i], k, "-", 1);
        } else if (lc[i] == C_FF) {
            if (mk)
                for (k = ox; k < W; k += 8) {
                    GuiMoveTo(dc, k, y + fh / 2);
                    GuiLineTo(dc, k + 4, y + fh / 2);
                }
        } else if (lc[i] == '\t') {
            if (cft[la[i]].fl & F_U) {
                GuiMoveTo(dc, ox + xp[i], y + fa + 1);
                GuiLineTo(dc, ox + xp[j], y + fa + 1);
            }
        } else
            GuiTextOut(dc, ox + xp[i], k, lc + i, j - i);
    }
    if (mk && cp + fn >= s1 && cp + fn < s2 && lc[fn] == '\r') {
        r.left = ox + xp[fn]; r.right = r.left + 5; r.top = y; r.bottom = y + fh;
        GuiFillRect(dc, &r, COLOR_HIGHLIGHT + 1);
    }
}

/* ---- Bildschirmzeilen ---------------------------------------------------------------- */
static short lineof(WORD cp)
{
    short a = 0, b = nl - 1, m;
    while (a < b) {
        m = (a + b + 1) >> 1;
        if (ln[m].cp <= cp) a = m; else b = m - 1;
    }
    return a;
}
/* ab Zeile l alles neu setzen */
static void rebuild(short l)
{
    WORD cp = l ? ln[l].cp : bs;
    pcs = 1;
    pce = 0;
    for (nl = l; cp < tn && nl < NLMAX; nl++) {
        fmtline(cp);
        ln[nl].cp = cp;
        ln[nl].h = fh;
        cp = fe;
    }
    ln[nl].cp = tn;
}
#define NNEW 64
static short ch1, ch2;                  /* geaenderte Zeilen, ch2 -1 = bis Ende */
/* nach einer Aenderung: bei a wurden dn Zeichen durch n ersetzt; soft: kein
   Absatzende dabei */
static void relay(WORD a, WORD dn, WORD n, BOOL soft)
{
    static struct ln nb[NNEW];
    short l = lineof(a), k = 0, o, i, m;
    WORD cp, d = n - dn;
    BOOL sameh = 1;
    if (l && tx[ln[l].cp - 1] != '\n') l--;
    cp = ln[l].cp;
    pcs = 1;
    pce = 0;
    o = l;
    for (;;) {
        fmtline(cp);
        nb[k].cp = cp;
        nb[k++].h = fh;
        cp = fe;
        if (cp >= tn) { o = nl; break; }
        if (cp > a + n && (soft || tx[cp - 1] == '\n')) {
            while (o < nl && ln[o].cp + d < cp && ln[o].cp < cp - d) o++;
            if (o < nl && ln[o].cp > a + dn && ln[o].cp + d == cp) break;
        }
        if (k == NNEW) {
            for (i = 0; i < k; i++) ln[l + i] = nb[i];
            ln[l + k].cp = cp;
            nl = l + k;
            rebuild(nl);
            ch1 = l;
            ch2 = -1;
            return;
        }
    }
    m = nl - o;                         /* Zeilen dahinter                */
    if (k != o - l) {
        sameh = 0;
        if (k < o - l)
            for (i = 0; i <= m; i++) ln[l + k + i] = ln[o + i];
        else {
            if (nl + k > NLMAX) m = NLMAX - l - k;
            for (i = m; i >= 0; i--) ln[l + k + i] = ln[o + i];
        }
    }
    for (i = 0; i < k; i++) {
        if (sameh && ln[l + i].h != nb[i].h) sameh = 0;
        ln[l + i] = nb[i];
    }
    nl = l + k + m;
    if (d)
        for (i = l + k; i < nl; i++) ln[i].cp += d;
    ln[nl].cp = tn;
    ch1 = l;
    ch2 = sameh ? l + k - 1 : -1;
}

/* ---- Fenster ---------------------------------------------------------------------------- */
#define VT rulh                         /* Textbereich                    */
#define VB (H - SBW)
#define VR (W - SBW)

static void caret(BOOL on)
{
    HDC dc;
    RECT r;
    if (on == con) return;
    if (on && (!focus || ca != sa || cy_ < VT || cy_ + chh > VB + chh - 1)) return;
    con = (BYTE)on;
    r.left = cx_; r.right = cx_ + 2; r.top = cy_; r.bottom = cy_ + chh;
    if (r.bottom > VB) r.bottom = VB;
    if (r.left >= VR) return;
    dc = GuiGetDC(hmain);
    GuiInvertRect(dc, &r);
    GuiReleaseDC(hmain, dc);
}
static short liney(short l)
{
    short i, y = VT - toff;
    if (l < top) return -1000;
    for (i = top; i < l; i++) {
        y += ln[i].h;
        if (y > VB) return y;
    }
    return y;
}
static void drawone(HDC dc, short l, short y)
{
    WORD cp = ln[l].cp;
    RECT r;
    HDC t;
    short h, i, y0 = y;
    fmtline(cp);
    h = fh;
    r.left = 0; r.right = VR;
    if (h <= LBH && ldc) {
        t = ldc;
        y0 = 0;
    } else
        t = dc;
    r.top = y0; r.bottom = y0 + h;
    GuiFillRect(t, &r, COLOR_WINDOW + 1);
    for (i = 1; i < npg; i++)
        if (pg[i] >= cp && pg[i] < fe) {
            GuiSetTextColor(t, GuiGetSysColor(COLOR_WINDOWTEXT));
            GuiSelectObjectB(t, GuiGetStockObject(ANSI_VAR_FONT));
            GuiTextOut(t, 4, y0 + h / 2 - 7, "\xBB", 1);
            break;
        }
    drawline(t, cp, LM - hx, y0, 1);
    if (t != dc) {
        if (y + h > VB) h = VB - y;
        GuiBitBlt(dc, 0, y, VR, h, ldc, 0, 0, SRCCOPY);
    }
}
static void paint_ruler(HDC dc);
/* Zeilen a..b neu zeichnen, b = -1 bis unten */
static void draw(short a, short b)
{
    HDC dc;
    RECT r;
    short l, y;
    GuiGetClientRect(hmain, &r);
    if (!r.right || !nl) return;
    caret(0);
    sel();
    if (a < top) a = top;
    y = liney(a);
    dc = GuiGetDC(hmain);
    GuiSetBkMode(dc, TRANSPARENT);
    for (l = a; l < nl && y < VB && (b < 0 || l <= b); l++) {
        drawone(dc, l, y);
        y += ln[l].h;
    }
    if (b < 0 && y < VB) {
        r.left = 0; r.right = VR; r.top = y; r.bottom = VB;
        GuiFillRect(dc, &r, COLOR_WINDOW + 1);
    }
    if (toff && a == top) paint_ruler(dc);
    GuiSelectObjectB(dc, GuiGetStockObject(SYSTEM_FONT));
    GuiReleaseDC(hmain, dc);
    if (b < 0 || b == nl - 1) {         /* hohe Zeilen ragen in die Leiste */
        r.left = 0; r.right = W; r.top = VB; r.bottom = H;
        GuiInvalidateRect(hmain, &r, 0);
    }
}

static WORD pageof(WORD cp)
{
    WORD i;
    for (i = 1; i < npg && pg[i] <= cp; i++)
        ;
    return i;
}
static void status(void)
{
    RECT r;
    r.left = 0; r.right = 90; r.top = VB; r.bottom = H;
    GuiInvalidateRect(hmain, &r, 0);
}
static short oldpg;
static void bars(void)
{
    short t = tw(sp.dxa, dpix) + LM * 2 - VR, p;
    GuiSetScrollRange(hvb, SB_CTL, 0, nl > 1 ? nl - 1 : 1, 0);
    GuiSetScrollPos(hvb, SB_CTL, top, 1);
    if (t < 0) t = 0;
    if (hx > t && hx > 0) hx = t;
    GuiSetScrollRange(hhb, SB_CTL, 0, t ? t : 1, 0);
    GuiSetScrollPos(hhb, SB_CTL, hx, 1);
    p = pageof(ln[top].cp);
    if (p != oldpg) {
        oldpg = p;
        status();
    }
}
#define TALL(l) (ln[l].h > LBH)
static void scrollto(short t)
{
    short d = 0, i;
    RECT r;
    if (t > nl - 1) t = nl - 1;
    if (t < 0) t = 0;
    if (t == top && !toff) return;
    caret(0);
    if (toff) {
        toff = 0;
        top = t;
        draw(top, -1);
        bars();
        return;
    }
    if (t > top) for (i = top; i < t && d < H; i++) d += ln[i].h;
    else for (i = t; i < top && d < H; i++) d += ln[i].h;
    i = top;
    top = t;
    if (d < VB - VT) {
        r.left = 0; r.top = VT; r.right = VR; r.bottom = VB;
        GuiUpdateWindow(hmain);
        GuiScrollWindow(hmain, 0, t > i ? -d : d, &r, &r);
        GuiUpdateWindow(hmain);
    } else
        draw(top, -1);
    GuiSetScrollPos(hvb, SB_CTL, top, 1);
    if (pageof(ln[top].cp) != oldpg) {
        oldpg = pageof(ln[top].cp);
        status();
    }
}
static void ruler(void)
{
    RECT r;
    r.left = 0; r.top = 0; r.right = W; r.bottom = rulh;
    if (rulh) GuiInvalidateRect(hmain, &r, 0);
}
/* eine Zeile weiter (d = 1) oder zurueck, hohe Bilder in Schritten */
static void scroll1(short d)
{
    short o = toff, t = top;
    if (d > 0) {
        if (TALL(t) && (short)ln[t].h - o > 64) o += 64;
        else { t++; o = 0; }
    } else if (o)
        o -= 64;
    else {
        t--;
        if (t >= 0 && TALL(t)) o = (ln[t].h - 1) / 64 * 64;
    }
    if (t < 0 || t > nl - 1) return;
    if (!o && !toff) { scrollto(t); return; }
    caret(0);
    top = t;
    toff = o;
    draw(top, -1);
    bars();
}
/* Lage der Schreibmarke bestimmen; show: in den sichtbaren Bereich holen */
static void place(BOOL show)
{
    short l = lineof(ca), y, x, h;
    struct fc *f;
    BYTE c;
    caret(0);
    if (show) {
        if (l < top || (l == top && toff && tx[ca] != C_PIC)) scrollto(l);
        else if (liney(l) + (short)ln[l].h > VB && l > top || liney(l) > VB) {
            h = ln[l].h > VB - VT ? VB - VT : ln[l].h;
            for (y = 0, x = l; x > top; x--) {
                y += ln[x - 1].h;
                if (y + h > VB - VT) break;
            }
            if (x > top && TALL(x - 1) && (y = (y + h - (VB - VT) + 63) & ~63) < (short)ln[x - 1].h) {
                top = x - 1;            /* hohes Bild davor: angeschnitten */
                toff = y;
                draw(top, -1);
                bars();
            } else if (x > top) scrollto(x);
        }
    }
    fmtline(ln[l].cp);
    x = xp[ca - ln[l].cp];
    if (show) {
        y = hx;
        if (x + LM - hx > VR - 8) hx = x + LM - VR + 60;
        else if (x + LM - hx < 4) hx = x > 60 ? x - 60 : 0;
        if (y != hx) {
            draw(top, -1);
            bars();
            ruler();
            fmtline(ln[l].cp);
        }
    }
    cx_ = LM - hx + x;
    y = liney(l);
    c = tx[ca];
    if (c == C_PIC) {
        cy_ = y;
        chh = fh;
        return;
    }
    f = font(cfi);
    chh = f->asc + f->desc;
    if (chh > fh) chh = fh;
    cy_ = y + fa - f->asc - offs(cft[cfi].pos);
    if (cy_ < y) cy_ = y;
}
/* Format fuer Getipptes: wie das Zeichen davor im selben Absatz */
static void take_cf(void)
{
    if (ca > bs && tx[ca - 1] != '\n' && tx[ca - 1] != C_PIC) cfi = at[ca - 1];
    else if (tx[ca] != C_PIC && tx[ca] != '\n') cfi = at[ca];
}
static WORD lastpf;
/* Schreibmarke setzen; ext: Markierung erweitern */
static void setcaret(WORD cp, BOOL ext)
{
    WORD o1, o2, oc = ca, p;
    short a, b;
    if (cp < bs) cp = bs;
    if (cp > tn - 2) cp = tn - 2;
    if (cp > bs && tx[cp] == '\n') cp--;
    sel();
    o1 = s1; o2 = s2;
    caret(0);
    ca = cp;
    if (!ext) sa = cp;
    if (o1 != o2 || ca != sa) {         /* nur geaenderte Zeilen          */
        if (ext) {
            a = lineof(oc < ca ? oc : ca);
            b = lineof(oc < ca ? ca : oc);
        } else {
            a = lineof(o1);
            b = lineof(o2);
        }
        draw(a, b);
    }
    if (!ext || ca == sa) take_cf();
    place(1);
    p = at[pend(ca)];
    if (p != lastpf) {
        lastpf = p;
        ruler();
    }
    caret(1);
}

/* ---- Aendern ------------------------------------------------------------------------------- */
static void undo_clear(void)
{
    if (useg) DosFreeSeg(useg);
    useg = 0;
    uon = 0;
}
static BOOL has_nl(const W16 __far *p, WORD n)
{
    for (; n--; p++)
        if ((BYTE)*p == '\n') return 1;
    return 0;
}
/* alten Zustand von a, dn merken; n neue Zeichen */
static void snap(WORD a, WORD dn, WORD n, BYTE typ)
{
    WORD i;
    if (uon && typ == 1 && utyp == 1 && !dn && a == ucp + unew) { unew += n; return; }
    if (uon && typ == 1 && !n && unew >= dn && a + dn == ucp + unew) { unew -= dn; return; }
    if (uon && typ == 1 && !n && !unew && a + dn == ucp && un + dn <= ucap) {
        for (i = un; i--; ) UP[i + dn] = UP[i];
        for (i = 0; i < dn; i++) UP[i] = (BYTE)tx[a + i] | at[a + i] << 8;
        un += dn;
        ucp = a;
        return;
    }
    undo_clear();
    if (dn > 32700) return;
    ucap = dn < 1000 ? 1000 : dn;
    useg = DosAllocSeg(ucap * 2);
    if (FAPI_FAILED(useg)) { useg = 0; return; }
    for (i = 0; i < dn; i++) UP[i] = (BYTE)tx[a + i] | at[a + i] << 8;
    un = dn;
    unew = n;
    ucp = a;
    utyp = typ;
    uon = 1;
}
/* a, dn Zeichen durch n aus p (Zeichen | Format << 8) ersetzen */
static BOOL edit(WORD a, WORD dn, const W16 __far *p, WORD n, BYTE typ)
{
    WORD i, d = n - dn;
    BOOL soft;
    if (n > dn && (tn > TMAX - (n - dn) || nl > NLMAX - 100)) {
        err("Das Dokument ist zu gro\xDF.");
        return 0;
    }
    caret(0);
    snap(a, dn, n, typ);
    soft = !has_nl(p, n);
    for (i = 0; i < dn && soft; i++)
        if (tx[a + i] == '\n') soft = 0;
    shift(tx, a, dn, n);
    shift(at, a, dn, n);
    tn += d;
    for (i = 0; i < n; i++) {
        tx[a + i] = (char)p[i];
        at[a + i] = p[i] >> 8;
    }
    for (i = 1; i < npg; i++)
        if (pg[i] >= a + dn) pg[i] += d;
        else if (pg[i] > a) pg[i] = a;
    dirty = 1;
    relay(a, dn, n, soft);
    if (top > nl - 1) { top = nl - 1; toff = 0; }
    if (!TALL(top)) toff = 0;
    ca = sa = a + n;
    draw(ch1, ch2);
    if (ch2 < 0) bars();
    return 1;
}
static void after(void)
{
    place(1);
    goalx = -1;
    caret(1);
}
static void undo(void)
{
    WORD s, n, a = ucp, o = unew;
    if (!uon) return;
    s = useg;
    n = un;
    useg = 0;
    uon = 0;
    edit(a, o, (W16 __far *)MK_FP(s, 0), n, 2);
    DosFreeSeg(s);
    take_cf();
    after();
}
static BOOL delsel(void)
{
    sel();
    if (s1 == s2) return 0;
    edit(s1, s2 - s1, 0, 0, 0);
    return 1;
}
/* Getipptes einsetzen (ersetzt die Markierung) */
static void type(BYTE c)
{
    static W16 b[2];
    WORD n = 1;
    BYTE f = cfi;
    sel();
    b[0] = c | cfi << 8;
    if (c == '\r') {
        b[1] = '\n' | at[pend(s1)] << 8;
        n = 2;
    }
    edit(s1, s2 - s1, b, n, s1 == s2);
    cfi = f;
    after();
}

/* ---- Zwischenablage -------------------------------------------------------------------------- */
static BOOL copy(void)                  /* 0 = nicht in der Ablage        */
{
    WORD i, n, s, k = 0;
    BOOL ok = 0;
    char __far *d;
    sel();
    n = s2 - s1;
    if (!n) return 0;
    if (clseg) DosFreeSeg(clseg);
    clseg = cln = 0;
    if (n <= 32700) {
        clseg = DosAllocSeg(n * 2);
        if (FAPI_FAILED(clseg)) clseg = 0;
        else {
            for (i = 0; i < n; i++) CP_[i] = (BYTE)tx[s1 + i] | at[s1 + i] << 8;
            cln = n;
        }
    }
    s = DosAllocSeg(n + 1);
    if (FAPI_FAILED(s)) { err("Zu wenig Speicher."); return 0; }
    d = (char __far *)MK_FP(s, 0);
    for (i = 0; i < n; i++)
        if (tx[s1 + i] != C_PIC && tx[s1 + i] != C_HYP) d[k++] = tx[s1 + i];
    d[k++] = 0;
    if (GuiOpenClipboard(hmain)) {
        GuiEmptyClipboard();
        ok = GuiSetClipboardData(CF_TEXT, d, k) != 0;
        GuiCloseClipboard();
    }
    DosFreeSeg(s);
    if (!ok) GuiMessageBeep(0);
    return ok;
}

static void addrec(BYTE *b, WORD *o, WORD fnr, WORD n, const W16 *v)
{
    *(DWORD *)(b + *o) = 3UL + n;
    *(W16 *)(b + *o + 4) = fnr;
    *o += 6;
    while (n--) { *(W16 *)(b + *o) = *v++; *o += 2; }
}
/* DIB der Ablage als Metadatei wie Write ablegen */
static BOOL paste_dib(void)
{
    static BYTE b[120];
    WORD i, o, n, w, h, pw;
    W16 v[13];
    DWORD len = GuiGetClipboardSize(CF_DIB), k, rec;
    struct pic *p;
    if (npic == NPIC) { err("Zu viele Bilder im Dokument."); return 0; }
    if (!tmpopen() || GuiGetClipboardData(CF_DIB, 0, rb, 40) != 40) return 0;
    w = *(W16 *)(rb + 4);
    h = *(W16 *)(rb + 8);
    if (!w || !h || w > 2100 || h > 2100) return 0;
    len = (len + 1) & ~1UL;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;
    rec = 14 + len / 2;                 /* Worte des Satzes               */
    *(W16 *)b = 0x88;                  /* MM_ANISOTROPIC, 80h = Kopf mit 40 Byte (sonst liest Write 30) */
    *(W16 *)(b + 2) = (WORD)((DWORD)w * 2540 / 96);
    *(W16 *)(b + 4) = (WORD)((DWORD)h * 2540 / 96);
    *(W16 *)(b + 10) = w * 15;
    *(W16 *)(b + 12) = h * 15;
    *(W16 *)(b + 30) = 40;
    *(W16 *)(b + 36) = *(W16 *)(b + 38) = 1000;
    o = 40;
    *(W16 *)(b + o) = 1;
    *(W16 *)(b + o + 2) = 9;
    *(W16 *)(b + o + 4) = 0x300;
    *(DWORD *)(b + o + 6) = 9 + 5 + 5 + rec + 3;
    *(DWORD *)(b + o + 12) = rec;
    *(DWORD *)(b + 32) = *(DWORD *)(b + o + 6) * 2;
    o += 18;
    v[0] = v[1] = 0;
    addrec(b, &o, 0x020B, 2, v);
    v[0] = h; v[1] = w;
    addrec(b, &o, 0x020C, 2, v);
    pw = o;
    v[0] = 0x0020; v[1] = 0x00CC; v[2] = 0;
    v[3] = h; v[4] = w; v[5] = v[6] = 0; v[7] = h; v[8] = w; v[9] = v[10] = 0;
    addrec(b, &o, 0x0F43, 11, v);
    *(DWORD *)(b + pw) = rec;
    p = &pic[npic];
    p->off = tpos;
    if (!tadd(b, o)) return 0;
    for (k = 0; k < len; k += n) {
        n = len - k > sizeof(rb) ? sizeof(rb) : (WORD)(len - k);
        for (i = 0; i < n; i++) rb[i] = 0;
        GuiGetClipboardData(CF_DIB, k, rb, n);
        if (!tadd(rb, n)) return 0;
    }
    for (i = 0; i < 6; i++) rb[i] = 0;
    rb[0] = 3;
    if (!tadd(rb, 6)) return 0;
    p->len = tpos - p->off;
    picinfo(p);
    npic++;
    return 1;
}

/* CF_DIB bildet die Oberflaeche aus CF_BITMAP */
#define HASPIC (GuiIsClipboardFormatAvailable(CF_DIB) || GuiIsClipboardFormatAvailable(CF_BITMAP))
static void paste(void)
{
    static char b[512];
    static W16 o3[3];
    DWORD len, o;
    WORD n, i, s, k, a, d;
    W16 __far *w;
    char last = 0;
    BYTE pfn, f = cfi, pic_ = 0;
    if (!GuiOpenClipboard(hmain)) return;
    if (cln && GuiGetClipboardOwner() == hmain) {
        GuiCloseClipboard();
        sel();
        if (edit(s1, s2 - s1, CP_, cln, 0)) take_cf();
        after();
        return;
    }
    sel();
    a = s1;
    d = s2 - s1;
    pfn = at[pend(a)];
    if (HASPIC && !GuiIsClipboardFormatAvailable(CF_TEXT)) {
        GuiSetCursor(GuiLoadCursor(IDC_WAIT));
        pic_ = (BYTE)paste_dib();
        GuiSetCursor(GuiLoadCursor(IDC_ARROW));
        GuiCloseClipboard();
        if (!pic_) { GuiMessageBeep(0); return; }
        o3[0] = C_PIC | (npic - 1) << 8;
        o3[1] = '\r' | cfi << 8;
        o3[2] = '\n' | pfn << 8;
        edit(a, d, o3, 3, 0);
        after();
        return;
    }
    len = GuiGetClipboardSize(CF_TEXT);
    s = len ? DosAllocSeg(8192) : 0xFFFF;
    if (!len || FAPI_FAILED(s)) {
        GuiCloseClipboard();
        GuiMessageBeep(0);
        return;
    }
    w = (W16 __far *)MK_FP(s, 0);
    k = 0;
    for (o = 0; o < len; o += n) {
        n = GuiGetClipboardData(CF_TEXT, o, b, sizeof(b));
        for (i = 0; i < n && b[i]; i++) {
            char c = b[i];
            if (c == '\n' && last == '\r') { last = 0; continue; }
            last = c;
            if (c == '\r' || c == '\n') {
                w[k++] = '\r' | f << 8;
                w[k++] = '\n' | pfn << 8;
            } else if ((BYTE)c >= ' ' || c == '\t' || c == C_FF)
                w[k++] = (BYTE)c | f << 8;
        }
        if (k > 3000 || i < n || o + n >= len || !n) {
            if ((k || d) && !edit(a, d, w, k, d || !uon || utyp == 0 ? 0 : 1)) break;
            utyp = 1;
            a += k;
            d = k = 0;
            if (i < n || !n) break;
        }
    }
    GuiCloseClipboard();
    DosFreeSeg(s);
    utyp = 0;
    cfi = f;
    after();
}

/* ---- Bewegen ----------------------------------------------------------------------------------- */
static WORD xtocp(short l, short x)
{
    short i;
    WORD cp = ln[l].cp;
    fmtline(cp);
    x -= LM - hx;
    for (i = 0; i < fn && x >= (xp[i] + xp[i + 1]) / 2; i++)
        ;
    if (i == fn && fn && lc[fn] != '\r' && ln[l].cp + i >= ln[l + 1].cp) i--;     /* Umbruch: davor bleiben */
    return cp + i;
}
static BOOL wordch(BYTE c) { return c >= 0xC0 || (c >= '0' && c <= '9') || (up(c) >= 'A' && up(c) <= 'Z') || c == '_'; }
static WORD wleft(WORD c)
{
    while (c > bs && !wordch(tx[c - 1])) c--;
    while (c > bs && wordch(tx[c - 1])) c--;
    return c;
}
static WORD wright(WORD c)
{
    while (c < tn - 2 && wordch(tx[c])) c++;
    while (c < tn - 2 && !wordch(tx[c])) c++;
    return c;
}
static WORD left1(WORD c)
{
    if (c <= bs) return bs;
    c--;
    if (tx[c] == '\n' && c > bs) c--;
    return c;
}
static WORD right1(WORD c)
{
    return tx[c] == '\r' ? (c + 2 < tn ? c + 2 : c) : c + 1;
}
static void updown(short d, BOOL ext)
{
    short l = lineof(ca), g;
    if (goalx < 0) goalx = cx_;
    g = goalx;
    l += d;
    if (l < 0) l = 0;
    if (l > nl - 1) l = nl - 1;
    setcaret(xtocp(l, g), ext);
    goalx = g;
}
static short hit(short y)
{
    short l, yy = VT - toff;
    for (l = top; l < nl - 1; l++) {
        yy += ln[l].h;
        if (y < yy) break;
    }
    return l;
}
static short pagelines(short d)
{
    short y = 0, l = top, n = 0;
    while (l >= 0 && l < nl) {
        y += ln[l].h;
        if (y > VB - VT) break;
        l += d;
        n++;
    }
    return n > 1 ? n - 1 : 1;
}

/* ---- Formatieren --------------------------------------------------------------------------------- */
static void applied(WORD a, WORD b)
{
    WORD oc = ca, os = sa;
    dirty = 1;
    relay(a, b - a, b - a, 0);
    ca = oc;
    sa = os;
    if (top > nl - 1) { top = nl - 1; toff = 0; }
    if (!TALL(top)) toff = 0;
    draw(ch1, ch2);
    if (ch2 < 0) bars();
    ruler();
    after();
}
#define OP_PLAIN 0
#define OP_TOG   1
#define OP_POS   2
#define OP_SIZE  3
#define OP_FONT  4
static BYTE of_ft, of_hps, of_fl;
static BYTE chop(BYTE i, BYTE op, short v)
{
    struct cf c;
    static const BYTE sz[] = { 12, 16, 20, 24, 28, 36, 48, 60, 72, 96, 144 };
    short k;
    c = cft[i];
    if (op == OP_PLAIN) c.fl = c.pos = 0;
    if (op == OP_TOG) c.fl = v > 0 ? c.fl | v : c.fl & ~-v;
    if (op == OP_POS) c.pos = (BYTE)v;
    if (op == OP_SIZE) {
        if (v > 0) {
            for (k = 0; k < 10 && sz[k] <= c.hps; k++)
                ;
            if (sz[k] > c.hps) c.hps = sz[k];
        } else {
            for (k = 10; k > 0 && sz[k] >= c.hps; k--)
                ;
            if (sz[k] < c.hps) c.hps = sz[k];
        }
    }
    if (op == OP_FONT) {
        c.ft = of_ft;
        c.hps = of_hps;
        c.fl = c.fl & F_U | of_fl;
    }
    return newcf(&c);
}
static BYTE fmtat(void)                 /* Format fuer die Haekchen       */
{
    WORD i;
    sel();
    if (s1 == s2) return cfi;
    for (i = s1; i < s2 && (tx[i] == '\n' || tx[i] == C_PIC); i++)
        ;
    return i < s2 ? at[i] : cfi;
}
static void charfmt(BYTE op, short v)
{
    static BYTE map[256], hav[256];
    WORD i;
    BYTE a;
    sel();
    if (op == OP_TOG && (cft[fmtat()].fl & v)) v = -v;
    if (op == OP_POS && cft[fmtat()].pos && (cft[fmtat()].pos < 128) == (v < 128)) v = 0;
    if (s1 == s2) {
        cfi = chop(cfi, op, v);
        place(1);
        caret(1);
        return;
    }
    gc();
    snap(s1, s2 - s1, s2 - s1, 0);
    for (i = 0; i < 256; i++) hav[i] = 0;
    for (i = s1; i < s2; i++) {
        if (tx[i] == '\n' || tx[i] == C_PIC) continue;
        a = at[i];
        if (!hav[a]) {
            hav[a] = 1;
            map[a] = chop(a, op, v);
        }
        at[i] = map[a];
    }
    cfi = chop(cfi, op, v);
    applied(s1, s2);
}
/* Absatzformate von a bis b durch f aendern */
typedef void (*pffn)(struct pf *p);
static void parafmt(pffn f, BOOL all)
{
    static BYTE map[NPF], hav[NPF];
    static struct pf q;
    WORD a, b, i;
    BYTE k;
    sel();
    a = all ? bs : pstart(s1);
    b = all ? tn : pend(s2 > s1 ? s2 - 1 : s2) + 1;
    if (a < bs) a = bs;
    gc();
    snap(a, b - a, b - a, 0);
    for (i = 0; i < NPF; i++) hav[i] = 0;
    for (i = a; i < b; i++)
        if (tx[i] == '\n') {
            k = at[i];
            if (!hav[k]) {
                hav[k] = 1;
                q = pft[k];
                f(&q);
                map[k] = newpf(&q);
            }
            at[i] = map[k];
        }
    lastpf = 0xFFFF;
    applied(a, b);
}
static struct pf vf;                    /* Vorgabewerte                   */
static void f_norm(struct pf *p) { p->jc = 0; p->le = p->ri = p->le1 = 0; p->line = 240; }
static void f_jc(struct pf *p) { p->jc = vf.jc; }
static void f_line(struct pf *p) { p->line = vf.line; }
static void f_ind(struct pf *p) { p->le = vf.le; p->ri = vf.ri; p->le1 = vf.le1; }
static void f_tabs(struct pf *p)
{
    short i;
    p->nt = vf.nt;
    for (i = 0; i < NTAB; i++) p->t[i] = vf.t[i];
}

/* ---- Lineal ------------------------------------------------------------------------------------------ */
#define RB_N 7
static short twx(short v) { return LM - hx + tw(v, dpix); }
static short xtw(short x)               /* Punkte -> Zwanzigstel, 1/16 Zoll bzw. 1/4 cm */
{
    long t = (long)(x - LM + hx) * 1440 / dpix;
    short g = inch ? 90 : 142;
    if (t < 0) t = 0;
    t = (t + g / 2) / g;
    return inch ? (short)(t * 90) : (short)(t * 5669 / 40);
}
static void btn(HDC dc, short i, BOOL on)
{
    RECT r;
    short x = 6 + i * 24 + (i > 3 ? 10 : 0), k, w, y, l;
    static const BYTE sp_[3] = { 3, 4, 6 };
    r.left = x; r.right = x + 22; r.top = 2; r.bottom = 18;
    GuiFillRect(dc, &r, on ? GuiGetStockObject(WHITE_BRUSH) : COLOR_BTNFACE + 1);
    GuiFrameRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    for (k = 0; k < 4; k++) {
        y = i < 4 ? 5 + k * 3 : 4 + k * sp_[i - 4];
        if (y > 15) break;
        w = i == 3 || i > 3 || !(k & 1) ? 14 : 8;
        l = i == 1 ? (14 - w) / 2 : i == 2 ? 14 - w : 0;
        GuiMoveTo(dc, x + 4 + l, y);
        GuiLineTo(dc, x + 4 + l + w, y);
    }
}
static void tri(HDC dc, short x, short y, short d)
{
    short i;
    for (i = 0; i < 5; i++) {
        GuiMoveTo(dc, d ? x : x - i, y + i);
        GuiLineTo(dc, d ? x + i + 1 : x + 1, y + i);
    }
}
static void paint_ruler(HDC dc)
{
    RECT r;
    struct pf *p = &pft[at[pend(ca)]];
    short i, x, n, v;
    static char t[6];
    if (!rulh) return;
    r.left = 0; r.top = 0; r.right = W; r.bottom = 20;
    GuiFillRect(dc, &r, COLOR_BTNFACE + 1);
    for (i = 0; i < 4; i++) btn(dc, i, p->jc == i);
    for (i = 0; i < 3; i++) btn(dc, 4 + i, p->line == 240 + i * 120);
    r.top = 20; r.bottom = rulh;
    GuiFillRect(dc, &r, COLOR_WINDOW + 1);
    GuiSelectObjectB(dc, GuiGetStockObject(ANSI_VAR_FONT));
    GuiSetTextColor(dc, GuiGetSysColor(COLOR_WINDOWTEXT));
    n = inch ? 8 : 2;
    for (i = 0; i < 400; i++) {
        v = inch ? i * 180 : (short)((long)i * 5669 / 20);
        if (v > (short)sp.dxa) break;
        x = twx(v);
        GuiMoveTo(dc, x, 20);
        GuiLineTo(dc, x, i % n ? 23 : 27);
        if (!(i % n) && i) {
            acc_num(t, i / n, 0);
            GuiTextOut(dc, x + 2, 21, t, slen(t));
        }
    }
    r.left = 0; r.top = rulh - 1; r.right = W; r.bottom = rulh;
    GuiFillRect(dc, &r, GuiGetStockObject(BLACK_BRUSH));
    tri(dc, twx(p->le + p->le1), 21, 1);
    tri(dc, twx(p->le), 31, 1);
    tri(dc, twx(sp.dxa - p->ri), 31, 0);
    for (i = 0; i < p->nt; i++) {
        x = twx(p->t[i].x);
        GuiMoveTo(dc, x, 30); GuiLineTo(dc, x, 36);
        GuiMoveTo(dc, x + 1, 30); GuiLineTo(dc, x + 1, 36);
        GuiMoveTo(dc, x, 35); GuiLineTo(dc, x + 6, 35);
        if (p->t[i].jc) { GuiMoveTo(dc, x + 4, 31); GuiLineTo(dc, x + 6, 31); GuiMoveTo(dc, x + 4, 32); GuiLineTo(dc, x + 6, 32); }
    }
}
static BYTE rdrag;                      /* 1 links, 2 erste Zeile, 3 rechts */
static void addtab(struct pf *p, WORD x, BYTE jc)
{
    short i, k;
    if (p->nt == NTAB) return;
    for (i = 0; i < p->nt && p->t[i].x < x; i++)
        ;
    for (k = p->nt; k > i; k--) p->t[k] = p->t[k - 1];
    p->t[i].x = x;
    p->t[i].jc = jc;
    p->t[i].r = 0;
    p->nt++;
}
static BOOL near_(short a, short b) { return a - b < 5 && b - a < 5; }
static void ruler_down(short x, short y)
{
    short i, k;
    vf = pft[at[pend(ca)]];
    if (y < 20) {
        for (i = 0; i < RB_N; i++) {
            k = 6 + i * 24 + (i > 3 ? 10 : 0);
            if (x < k || x >= k + 22) continue;
            if (i < 4) { vf.jc = i; parafmt(f_jc, 0); }
            else { vf.line = 240 + (i - 4) * 120; parafmt(f_line, 0); }
        }
        return;
    }
    if (near_(x, twx(sp.dxa - vf.ri))) rdrag = 3;
    else if (y < 28 && near_(x, twx(vf.le + vf.le1))) rdrag = 2;
    else if (near_(x, twx(vf.le))) rdrag = y < 28 ? 2 : 1;
    if (rdrag) { GuiSetCapture(hmain); return; }
    for (i = 0; i < vf.nt; i++)
        if (near_(x, twx(vf.t[i].x))) {
            for (; i < vf.nt - 1; i++) vf.t[i] = vf.t[i + 1];
            vf.nt--;
            vf.t[vf.nt].x = vf.t[vf.nt].jc = 0;
            parafmt(f_tabs, 1);
            return;
        }
    i = xtw(x);
    if (i > 0 && i < (short)sp.dxa) {
        addtab(&vf, i, 0);
        parafmt(f_tabs, 1);
    }
}
static void ruler_up(short x)
{
    short v = xtw(x);
    BYTE d = rdrag;
    rdrag = 0;
    GuiReleaseCapture();
    if (v > (short)sp.dxa) v = sp.dxa;
    if (d == 3) vf.ri = sp.dxa - v;
    if (d == 2) vf.le1 = v - vf.le;
    if (d == 1) vf.le = v;              /* erste Zeile geht mit           */
    if (vf.le + vf.le1 < 0) vf.le1 = -vf.le;
    parafmt(f_ind, 0);
}

/* ---- Datei: allgemein ---------------------------------------------------------------------------------- */
static BYTE fb[512];
static WORD fbn;
static BYTE ferr;
static void fput(WORD h, const void __far *p, WORD n)
{
    const BYTE __far *s = p;
    while (n--) {
        fb[fbn++] = *s++;
        if (fbn == sizeof(fb)) {
            if (DosWrite(h, fb, sizeof(fb)) != sizeof(fb)) ferr = 1;
            fbn = 0;
        }
    }
}
static BOOL rd(WORD h, unsigned long pos, void *p, WORD n)
{
    return !DosSeek(h, &pos) && DosRead(h, p, n) == n;
}
static void pagedef(void)
{
    sp.ymac = inch ? 15840 : 16838;
    sp.xmac = inch ? 12240 : 11906;
    sp.pgn = 0xFFFF;
    sp.top = 1440;
    sp.dya = sp.ymac - 2880;
    sp.left = inch ? 1800 : 1701;       /* 3 cm                           */
    sp.dxa = sp.xmac - 2 * sp.left;
    sp.x = 0x100;
    sp.head = 1080;
    sp.foot = sp.ymac - 1080;
}
static void clear(void)
{
    WORD i;
    undo_clear();
    if (clseg) DosFreeSeg(clseg);
    clseg = cln = 0;
    tmpclose();
    npic = nft = 0;
    for (i = 0; i < NCF; i++) cfu[i] = 0;
    for (i = 0; i < NPF; i++) pfu[i] = 0;
    addfont("Arial", 0x20);
    cft[0].ft = 0;
    cft[0].hps = 20;
    cft[0].fl = cft[0].pos = 0;
    cfu[0] = 1;
    cfi = 0;
    pfdef(&pft[0]);
    pfu[0] = 1;
    pagedef();
    flushfonts();
    tn = bs = 0;
    npg = 0;
    astext = 0;
}
static void endpara(BYTE c, BYTE p)
{
    tx[tn] = '\r'; at[tn++] = c;
    tx[tn] = '\n'; at[tn++] = p;
}

/* ---- .WRI lesen --------------------------------------------------------------------------------------------- */
static unsigned long pfc[NPIC];         /* Dateilage der Bilder           */
static WORD pcp[NPIC];
static WORD fc2cp(unsigned long fc)
{
    unsigned long c = fc - 128;
    WORD i;
    for (i = 0; i < npic; i++) {
        if (pfc[i] >= fc) break;
        if (pfc[i] + pic[i].len > fc) return pcp[i];
        c = c + 3 - pic[i].len;
    }
    return (WORD)c;
}
/* eine Seite Formate (128 Byte) auswerten: ruft je Eintrag f auf */
static BYTE fkp[128];
#define FODN fkp[127]
static BYTE *fprop(WORD i, unsigned long *lim)
{
    BYTE *e = fkp + 4 + i * 6;
    WORD o = *(W16 *)(e + 4);
    *lim = *(DWORD *)e;
    return o == 0xFFFF || o > 122 ? 0 : fkp + 4 + o;
}
static BYTE rd_pap(const BYTE *f, BYTE *gfx)
{
    static struct pf p;
    static BYTE b[80];
    WORD i, n = f ? f[0] : 0;
    for (i = 0; i < sizeof(b); i++) b[i] = i < n ? f[1 + i] : 0;
    if (n < 11) b[10] = 240;
    if (n == 11) b[11] = 0;
    pfdef(&p);
    p.jc = b[1] & 3;
    p.ri = *(short *)(b + 4);
    p.le = *(short *)(b + 6);
    p.le1 = *(short *)(b + 8);
    p.line = *(W16 *)(b + 10);
    if (p.line < 300) p.line = 240;
    else if (p.line < 420) p.line = 360;
    else p.line = 480;
    p.rhc = b[16] & 0x0F;
    if (!(p.rhc & 6)) p.rhc = 0;
    *gfx = (b[16] & 0x10) != 0;
    for (i = 0; i < NTAB && 22 + i * 4 < n; i++) {
        WORD x = *(W16 *)(b + 22 + i * 4);
        if (!x || x > 31000) break;
        p.t[i].x = x;
        p.t[i].jc = (b[24 + i * 4] & 7) == 3;
        p.nt++;
    }
    return newpf(&p);
}
static BYTE rd_chp(const BYTE *f)
{
    struct cf c;
    static BYTE b[6];
    WORD i, n = f ? f[0] : 0;
    b[0] = 1; b[1] = 0; b[2] = 24; b[3] = b[4] = b[5] = 0;
    for (i = 0; i < n && i < 6; i++) b[i] = f[1 + i];
    c.fl = b[1] & 3 | (b[3] & 1 ? F_U : 0);
    i = b[1] >> 2 | (b[4] & 7) << 6;
    c.ft = i < nft ? (BYTE)i : 0;
    c.hps = b[2] < 8 ? 24 : b[2];
    c.pos = b[5];
    return newcf(&c);
}
/* -> 0 gelesen, 2 kein WRI, 3 zu gross, 4 beschaedigt */
static WORD rd_wri(WORD h)
{
    static BYTE hd[128];
    unsigned long mac, fc, lim, o;
    WORD pn, i, k, n, m, cp, cp2, z;
    BYTE g, p, *q, end = 0;
    if (!rd(h, 0, hd, 128)) return 2;
    if ((*(W16 *)hd != 0xBE31 && *(W16 *)hd != 0xBE32) || *(W16 *)(hd + 4) != 0xAB00) return 2;
    if (!*(W16 *)(hd + 96)) return 2;  /* von Word                       */
    mac = *(DWORD *)(hd + 14);
    if (mac < 128) return 4;
    for (i = 0; i < NSEP; i++) ((W16 *)&sp)[i] = sepdef[i];
    nft = 0;
    pn = *(W16 *)(hd + 28);            /* Schriften                      */
    if (pn != *(W16 *)(hd + 96) && rd(h, (DWORD)pn << 7, fkp, 128)) {
        n = *(W16 *)fkp;
        for (i = 2, k = 0; k < n && k < NFT; k++) {
            m = i > 126 ? 0xFFFF : *(W16 *)(fkp + i);
            if (m == 0xFFFF) {
                pn++;
                if (!rd(h, (DWORD)pn << 7, fkp, 128)) break;
                i = 0;
                m = *(W16 *)fkp;
            }
            if (!m || i + 2 + m > 128) break;
            fkp[i + 1 + m] = 0;
            /* gleiche Namen duerfen vorkommen: die Nummer zaehlt */
            z = nft;
            if (addfont((char *)fkp + i + 3, fkp[i + 2]) != z && nft == z) {
                scopy(ftab[nft].name, (char *)fkp + i + 3, 32);
                ftab[nft].fam = fkp[i + 2];
                ftab[nft].cs = 0;
                nft++;
            }
            i += 2 + m;
        }
    }
    if (!nft) addfont("Arial", 0x20);
    if (*(W16 *)(hd + 22) != *(W16 *)(hd + 24) && rd(h, (DWORD)*(W16 *)(hd + 22) << 7, fkp, 128)) {
        for (i = 0; i < NSEP; i++)
            if (fkp[0] >= 4 + i * 2) ((W16 *)&sp)[i] = *(W16 *)(fkp + 3 + i * 2);
    }
    if (sp.dxa < 720 || sp.dxa > 31000) sp.dxa = 8640;
    if (sp.dya < 720) sp.dya = 12960;
    /* Absaetze: Text und Bilder */
    fc = 128;
    p = 0;
    for (pn = *(W16 *)(hd + 18); !end; pn++) {
        if (!rd(h, (DWORD)pn << 7, fkp, 128) || !FODN || FODN > 20) {
            if (fc < mac) return 4;
            break;
        }
        for (i = 0; i < FODN && !end; i++) {
            q = fprop(i, &lim);
            if (lim <= fc) return 4;
            p = rd_pap(q, &g);
            if (lim > mac) {            /* der letzte Absatz endet hinter dem Text */
                lim = mac;
                end = 1;
            }
            if (g && lim > fc) {
                if (npic == NPIC || !tmpopen()) return 3;
                pfc[npic] = fc;
                pcp[npic] = tn;
                pic[npic].off = tpos;
                pic[npic].len = lim - fc;
                o = fc;
                if (lim - fc > 40 && rd(h, fc, rb, 40) && !(rb[0] & 0x80)) {
                    /* alter Kopf (Write 2.x/3.0, nur Metadateien): 30 Byte,
                       Laenge in cbOldSize -> neuer Kopf mit 40 Byte       */
                    *(W16 *)(rb + 32) = *(W16 *)(rb + 14);
                    *(W16 *)(rb + 34) = *(W16 *)(rb + 14) = 0;
                    rb[0] |= 0x80;
                    *(W16 *)(rb + 30) = 40;
                    *(W16 *)(rb + 36) = *(W16 *)(rb + 38) = 1000;
                    if (!tadd(rb, 40)) return 4;
                    pic[npic].len += 10;
                    o += 30;
                }
                for (; o < lim; o += n) {
                    n = lim - o > sizeof(rb) ? sizeof(rb) : (WORD)(lim - o);
                    if (!rd(h, o, rb, n) || !tadd(rb, n)) return 4;
                }
                if (tn > TMAX) return 3;
                picinfo(&pic[npic]);
                tx[tn] = C_PIC;
                at[tn++] = (BYTE)npic++;
                endpara(0, p);
            } else {
                if (tn >= TMAX || lim - fc > TMAX - tn) return 3;
                for (o = fc; o < lim; o += n) {
                    n = lim - o > sizeof(rb) ? sizeof(rb) : (WORD)(lim - o);
                    if (!rd(h, o, rb, n)) return 4;
                    for (k = 0; k < n; k++) {
                        BYTE c = rb[k];
                        if (c == C_PIC) c = ' ';
                        tx[tn] = c;
                        at[tn++] = c == '\n' ? p : 0;
                    }
                }
            }
            fc = lim;
        }
    }
    endpara(0, p);
    for (cp = 0; cp < tn; cp++) {       /* nur ganze Paare CR LF          */
        if (tx[cp] == '\r' && tx[cp + 1] != '\n') tx[cp] = ' ';
        if (tx[cp] == '\n' && (!cp || tx[cp - 1] != '\r')) {
            tx[cp] = tx[cp + 1] == '\n' ? '\r' : ' ';
            at[cp] = 0;
        }
    }
    /* Zeichen */
    fc = 128;
    for (pn = (WORD)((mac + 127) >> 7); fc < mac; pn++) {
        if (!rd(h, (DWORD)pn << 7, fkp, 128) || !FODN || FODN > 20) return 4;
        for (i = 0; i < FODN && fc < mac; i++) {
            q = fprop(i, &lim);
            if (lim <= fc) return 4;
            if (lim > mac) lim = mac;
            g = rd_chp(q);
            cp2 = fc2cp(lim);
            for (cp = fc2cp(fc); cp < cp2; cp++)
                if (tx[cp] != '\n' && tx[cp] != C_PIC) at[cp] = g;
            fc = lim;
        }
    }
    /* Kopf- und Fusszeilen stehen vorn */
    for (bs = 0; bs < tn; bs = k + 1) {
        k = pend(bs);
        if (!pft[at[k]].rhc) break;
    }
    if (bs >= tn) {
        bs = tn;
        endpara(0, 0);
    }
    return 0;
}
/* reiner Text, OEM an den Umlauten erkannt */
static WORD rd_txt(WORD h)
{
    unsigned long o = 0;
    WORD n, i, oem = 0, ansi = 0;
    static char z[2];
    char last = 0;
    if (DosSeek(h, &o)) return 4;
    while ((n = DosRead(h, rb, sizeof(rb))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            BYTE c = rb[i];
            if (c == 0x84 || c == 0x94 || c == 0x81 || c == 0x8E || c == 0x99 || c == 0x9A || c == 0xE1) oem++;
            else if (c >= 0xC0) ansi++;
        }
    if (DosSeek(h, &o)) return 4;
    oem = oem > ansi;
    while ((n = DosRead(h, rb, sizeof(rb))) != 0 && !FAPI_FAILED(n))
        for (i = 0; i < n; i++) {
            BYTE c = rb[i];
            if (tn > TMAX - 2) return 3;
            if (c == '\n' && last == '\r') { last = 0; continue; }
            last = c;
            if (c == '\r' || c == '\n') endpara(0, 0);
            else if (c >= ' ' || c == '\t' || c == C_FF) {
                if (oem && c > 127) {
                    z[0] = c;
                    GuiOemToAnsi(z, z);
                    c = z[0];
                }
                tx[tn] = c;
                at[tn++] = 0;
            }
        }
    if (tn < 2 || tx[tn - 1] != '\n') endpara(0, 0);
    astext = 1;
    return 0;
}

/* ---- .WRI schreiben ------------------------------------------------------------------------------------------- */
/* naechster Absatz der Datei ab cp: Bilder sind eigene Absaetze */
struct fpar { WORD a, b; BYTE pic, crlf, pf; unsigned long len; };
static WORD nextpar(WORD cp, struct fpar *f)
{
    f->a = cp;
    f->crlf = f->pic = 0;
    f->pf = at[pend(cp)];
    if (tx[cp] == C_PIC) {
        f->pic = 1;
        f->b = cp + 1;
        f->len = pic[at[cp]].len;
        cp++;
        return tx[cp] == '\r' && cp + 2 < tn ? cp + 2 : cp;
    }
    while (tx[cp] != '\n' && tx[cp] != C_PIC) cp++;
    if (tx[cp] == '\n') cp++; else f->crlf = 2;
    f->b = cp;
    f->len = cp - f->a + f->crlf;
    return cp;
}
static WORD wh, wlow, wpn;              /* Seitenbau                      */
static unsigned long wfc;
static void pg_flush(void)
{
    if (!FODN) return;
    fput(wh, fkp, 128);
    wpn++;
    FODN = 0;
}
static void fod(unsigned long lim, const BYTE *p, WORD n)
{
    WORD i, o, k;
    for (;;) {
        if (!FODN) {
            for (i = 0; i < 128; i++) fkp[i] = 0;
            *(DWORD *)fkp = wfc;
            wlow = 127;
        }
        o = 0;
        for (i = 0; i < FODN && !o; i++) {      /* gleiche Eigenschaft teilen */
            k = *(W16 *)(fkp + 4 + i * 6 + 4) + 4;
            if (fkp[k] == n && eqb(fkp + k + 1, p, n)) o = k;
        }
        k = 4 + (FODN + 1) * 6;
        if (o ? k <= wlow : k + n + 1 <= wlow) break;
        pg_flush();
    }
    if (!o) {
        wlow -= n + 1;
        o = wlow;
        fkp[o] = (BYTE)n;
        for (i = 0; i < n; i++) fkp[o + 1 + i] = p[i];
    }
    *(DWORD *)(fkp + 4 + FODN * 6) = lim;
    *(W16 *)(fkp + 4 + FODN * 6 + 4) = o - 4;
    FODN++;
    wfc = lim;
}
static void put_chp(unsigned long lim, short ci, BYTE spec)
{
    static BYTE b[6];
    struct cf c;
    WORD n;
    c = cft[ci < 0 ? 0 : ci];
    b[0] = 1;
    b[1] = c.fl & 3 | (c.ft & 63) << 2;
    b[2] = c.hps;
    b[3] = (c.fl & F_U ? 1 : 0) | (spec ? 0x40 : 0);
    b[4] = 0;
    b[5] = c.pos;
    for (n = 6; n > 3 && !b[n - 1]; n--)
        ;
    if (n == 3 && b[2] == 24) n = b[1] ? 2 : 1;
    if (n > 1) b[0] = 0;                /* wie Write; mit 1 nimmt es fett die falsche Schrift */
    fod(lim, b, n);
}
static void put_pap(unsigned long lim, BYTE pi, BYTE gfx)
{
    static BYTE b[80];
    struct pf *p = &pft[pi];
    WORD i, n;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;
    b[0] = 61;
    b[1] = p->jc;
    b[2] = 30;
    *(short *)(b + 4) = p->ri;
    *(short *)(b + 6) = p->le;
    *(short *)(b + 8) = p->le1;
    *(W16 *)(b + 10) = p->line;
    b[16] = p->rhc | (gfx ? 0x10 : 0);
    for (i = 0; i < p->nt; i++) {
        *(W16 *)(b + 22 + i * 4) = p->t[i].x;
        b[24 + i * 4] = p->t[i].jc ? 3 : 0;
    }
    n = 22 + p->nt * 4;
    if (!p->nt) for (n = 17; n > 12 && !b[n - 1]; n--)
        ;
    if (n == 12 && p->line == 240) for (n = 10; n > 1 && (!b[n - 1] || n == 3); n--)
        ;
    fod(lim, b, n);
}
static void padpage(unsigned long n)
{
    static const BYTE z = 0;
    for (; n & 127; n++) fput(wh, &z, 1);
}
static BOOL wr_wri(WORD h)
{
    static BYTE hd[128];
    static struct fpar f;
    unsigned long mac = 128, fc, o, zero = 0;
    WORD cp, i, n, any = 0, k;
    short cur, c;
    BYTE spec, sc;
    static const BYTE pad2[2] = { '\r', '\n' };
    wh = h;
    fbn = ferr = 0;
    for (i = 0; i < 128; i++) hd[i] = 0;
    fput(h, hd, 128);
    for (cp = 0; cp < tn; ) {           /* Text                           */
        n = nextpar(cp, &f);
        if (f.pic) {
            struct pic *p = &pic[at[f.a]];
            if (PW(p, 0) == 0xE4) any = 1;
            fput(h, p->hd, p->len < 40 ? (WORD)p->len : 40);
            for (o = 40; o < p->len; o += k) {
                k = p->len - o > sizeof(rb) ? sizeof(rb) : (WORD)(p->len - o);
                if (!trd(p->off + o, rb, k)) ferr = 1;
                fput(h, rb, k);
            }
        } else {
            fput(h, tx + f.a, f.b - f.a - (n == tn ? 2 : 0));
            if (f.crlf) fput(h, pad2, 2);
        }
        mac += f.len;
        cp = n;
    }
    mac -= 2;                           /* das letzte CR LF steht nicht in der Datei */
    padpage(mac);
    wpn = (WORD)((mac + 127) >> 7);
    /* Zeichenformate */
    wfc = fc = 128;
    FODN = 0;
    cur = -1;
    spec = 0;
    for (cp = 0; cp < tn; cp = n) {
        n = nextpar(cp, &f);
        if (f.pic) {
            if (cur > 0 || spec) { put_chp(fc, cur, spec); }
            cur = 0;
            spec = 0;
            fc += f.len;
            continue;
        }
        for (i = f.a; i < f.b; i++, fc++) {
            if (tx[i] == '\n' || i >= tn - 2) continue;
            c = at[i];
            sc = tx[i] == C_PAGE;
            if (cur >= 0 && (c != cur || sc != spec)) put_chp(fc, cur, spec);
            cur = c;
            spec = sc;
        }
        fc += f.crlf;
    }
    put_chp(mac > 128 ? mac : 130, cur, spec);
    pg_flush();
    *(W16 *)(hd + 18) = wpn;
    /* Absatzformate */
    wfc = fc = 128;
    for (cp = 0; cp < tn; cp = n) {
        n = nextpar(cp, &f);
        fc += f.len;
        put_pap(fc, f.pf, f.pic);
    }
    pg_flush();
    *(W16 *)(hd + 20) = *(W16 *)(hd + 22) = wpn;
    if (!eqb(&sp, sepdef, sizeof(sepdef))) {
        for (i = 0; i < 128; i++) fkp[i] = 0;
        fkp[0] = 2 + NSEP * 2;
        for (i = 0; i < NSEP; i++) *(W16 *)(fkp + 3 + i * 2) = ((W16 *)&sp)[i];
        fput(h, fkp, 128);
        o = (DWORD)wpn << 7;
        wpn++;
        *(W16 *)(hd + 24) = wpn;
        for (i = 0; i < 128; i++) fkp[i] = 0;
        fkp[0] = fkp[2] = 2;
        *(DWORD *)(fkp + 4) = mac - 128;
        *(DWORD *)(fkp + 10) = o;
        *(DWORD *)(fkp + 14) = mac - 127;
        *(DWORD *)(fkp + 20) = 0xFFFFFFFFUL;
        fput(h, fkp, 128);
        wpn++;
    } else
        *(W16 *)(hd + 24) = wpn;
    *(W16 *)(hd + 26) = *(W16 *)(hd + 28) = wpn;
    /* Schriften */
    for (i = 0; i < 128; i++) fkp[i] = 0;
    *(W16 *)fkp = nft;
    for (cp = 2, i = 0; i < nft; i++) {
        n = slen(ftab[i].name) + 2;
        if (cp + 2 + n + 2 > 128) {
            *(W16 *)(fkp + cp) = 0xFFFF;
            fput(h, fkp, 128);
            wpn++;
            for (k = 0; k < 128; k++) fkp[k] = 0;
            cp = 0;
        }
        *(W16 *)(fkp + cp) = n;
        fkp[cp + 2] = ftab[i].fam;
        scopy((char *)fkp + cp + 3, ftab[i].name, n);
        cp += 2 + n;
    }
    fput(h, fkp, 128);
    wpn++;
    FODN = 0;
    if (fbn && DosWrite(h, fb, fbn) != fbn) ferr = 1;
    *(W16 *)hd = any ? 0xBE32 : 0xBE31;
    *(W16 *)(hd + 4) = 0xAB00;
    *(DWORD *)(hd + 14) = mac;
    *(W16 *)(hd + 96) = wpn;
    if (DosSeek(h, &zero) || DosWrite(h, hd, 128) != 128) ferr = 1;
    return !ferr;
}
static BOOL wr_txt(WORD h)
{
    WORD i;
    fbn = ferr = 0;
    for (i = bs; i < tn; i++)
        if (tx[i] != C_PIC && tx[i] != C_HYP && tx[i] != C_PAGE) fput(h, tx + i, 1);
    if (fbn && DosWrite(h, fb, fbn) != fbn) ferr = 1;
    return !ferr;
}

/* ---- Seiten und Drucken ----------------------------------------------------------------------------------------- */
/* Seitenanfaenge fuer das gewaehlte Geraet bestimmen */
static void paginate(void)
{
    WORD cp = bs;
    short y = 0, max = tw(sp.dya, dpiy);
    BOOL ff = 0;
    pg[0] = bs;
    npg = 1;
    pcs = 1;
    pce = 0;
    while (cp < tn) {
        fmtline(cp);
        if (ff || (y && y + fh > max)) {
            if (npg == NPG) break;
            pg[npg++] = cp;
            y = 0;
        }
        y += fh;
        ff = fn && lc[fn - 1] == C_FF;
        cp = fe;
        if (cp >= tn && ff) break;
    }
}
static void screen(void)
{
    pcs = 1;
    pce = 0;
    setdev(ldc, 96, 96);
}
static void repage(void)
{
    HDC dc;
    short x, y;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    dc = GuiCreateDC("", "", "");
    if (dc) {
        x = GuiGetDeviceCaps(dc, LOGPIXELSX);
        y = GuiGetDeviceCaps(dc, LOGPIXELSY);
        setdev(dc, x < 50 ? 300 : x, y < 50 ? 300 : y);
    }
    paginate();
    if (dc) {
        screen();
        GuiDeleteDC(dc);
    }
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    pcs = 1;
    pce = 0;
    oldpg = 0;
    draw(top, -1);
    bars();
}
static WORD p_from, p_to, p_cop;
static void printhf(struct accpr *p, BYTE foot, short ox)
{
    WORD cp, k, c;
    short y;
    y = tw(foot ? sp.foot : sp.head, dpiy);
    y -= (tw(sp.ymac, dpiy) - p->h) / 2;
    for (cp = 0; cp < bs; cp = k + 1) {
        k = pend(cp);
        if ((pft[at[k]].rhc & 1) != foot) continue;
        if (curpg == pgn1 && !(pft[at[k]].rhc & 8)) continue;
        for (c = cp; c <= k; c = fe) {
            fmtline(c);
            drawline(p->dc, c, ox, y, 0);
            y += fh;
        }
    }
}
static void print(void)
{
    static struct accpr p;
    WORD cp, i, c, e;
    short y, ox;
    if (!acc_popen(&p, hmain, file[0] ? file : "Schreibprogramm")) return;
    setdev(p.dc, p.dpix, p.dpiy);
    paginate();
    pgn1 = sp.pgn == 0xFFFF ? 1 : sp.pgn;
    ox = tw(sp.left, dpix) - (tw(sp.xmac, dpix) - p.w) / 2;
    for (c = 0; c < p_cop && !p.err; c++)
        for (i = 0; i < npg && !p.err; i++) {
            curpg = pgn1 + i;
            if (curpg < p_from || curpg > p_to) continue;
            acc_ppage(&p);
            GuiSetBkMode(p.dc, TRANSPARENT);
            printhf(&p, 0, ox);
            y = tw(sp.top, dpiy) - (tw(sp.ymac, dpiy) - p.h) / 2;
            e = i + 1 < npg ? pg[i + 1] : tn;
            for (cp = pg[i]; cp < e; cp = fe) {
                fmtline(cp);
                drawline(p.dc, cp, ox, y, 0);
                y += fh;
            }
            printhf(&p, 1, ox);
            acc_pend(&p);
        }
    curpg = 1;
    screen();
    acc_pclose(&p, hmain);
    oldpg = 0;
    draw(top, -1);
    bars();
    after();
}

/* ---- Oeffnen und Speichern ------------------------------------------------------------------------------------------ */
static void title(void)
{
    const char *b = file, *p;
    static char t[90];
    for (p = file; *p; p++)
        if (*p == '\\' || *p == ':') b = p + 1;
    scopy(t, "Schreibprogramm - ", 80);
    scat(t, *b ? b : "Unbenannt", 80);
    GuiSetWindowText(hmain, t);
}
static void show_all(void)
{
    top = hx = toff = 0;
    ca = sa = bs;
    npg = 0;
    oldpg = 0;
    lastpf = 0xFFFF;
    con = 0;
    rebuild(0);
    take_cf();
    bars();
    GuiInvalidateRect(hmain, 0, 0);
    GuiUpdateWindow(hmain);
    place(1);
    caret(1);
}
static void new_doc(void)
{
    clear();
    endpara(0, 0);
    file[0] = 0;
    dirty = 0;
    title();
    show_all();
}
static void open_file(const char *f)
{
    static char g[FAPI_PATHLEN];
    WORD h, e;
    scopy(g, f, sizeof(g));
    GuiAnsiToOem(g, ofile);
    h = DosOpen(ofile);
    if (FAPI_FAILED(h)) {
        err("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.");
        return;
    }
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    clear();
    e = rd_wri(h);
    if (e == 2) {
        clear();
        e = rd_txt(h);
    }
    DosClose(h);
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (e) {
        new_doc();
        err(e == 3 ? "Das Dokument ist zu gro\xDF." : "Die Datei ist besch\xE4" "digt.");
        return;
    }
    scopy(file, g, sizeof(file));
    dirty = 0;
    title();
    show_all();
}
static BOOL ext_is(const char *f, const char *e)
{
    const char *p = 0;
    for (; *f; f++) {
        if (*f == '.') p = f + 1;
        if (*f == '\\') p = 0;
    }
    return p && same(p, e);
}
static BOOL formatted(void)
{
    WORD i;
    BYTE c = 0, p = 0;
    if (npic || bs) return 1;
    for (i = 0; i < tn; i++)
        if (tx[i] == '\n') p |= at[i]; else c |= at[i];
    return c || p;
}
static BOOL save_file(BYTE as)
{
    static char f[FAPI_PATHLEN];
    WORD h;
    BOOL ok, txt = astext;
    scopy(f, file, sizeof(f));
    if (as || !f[0]) {
        if (!GuiFileDialog(hmain, 1, "Dokument speichern", "Schreibprogramm|*.WRI|Text|*.TXT|Alle Dateien|*.*", f, sizeof(f)))
            return 0;
        txt = ext_is(f, "TXT") || (astext && !ext_is(f, "WRI"));
    }
    if (txt && formatted()) {
        h = GuiMessageBox(hmain, "Eine Textdatei enth\xE4lt keine Formate und Bilder. Trotzdem als Text speichern?",
                          "Schreibprogramm", MB_OKCANCEL | MB_ICONQUESTION);
        if (h != IDOK) return 0;
    }
    GuiAnsiToOem(f, ofile);
    h = DosCreate(ofile);
    if (FAPI_FAILED(h)) {
        err("Die Datei l\xE4\xDFt sich nicht schreiben.");
        return 0;
    }
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    ok = txt ? wr_txt(h) : wr_wri(h);
    if (FAPI_FAILED(DosClose(h))) ok = 0;
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    if (!ok) {
        err("Fehler beim Schreiben. Bitte unter anderem Namen speichern.");
        return 0;
    }
    scopy(file, f, sizeof(file));
    astext = (BYTE)txt;
    dirty = 0;
    title();
    return 1;
}
static BOOL ask_save(void)              /* 0 = Abbrechen                  */
{
    short k;
    if (!dirty) return 1;
    k = GuiMessageBox(hmain, "Die \xC4nderungen speichern?", "Schreibprogramm", MB_YESNOCANCEL | MB_ICONQUESTION);
    return k == IDNO || (k == IDYES && save_file(0));
}

/* ---- Dialoge ------------------------------------------------------------------------------------------------------------ */
#define DLG (WS_POPUP | WS_CAPTION | WS_SYSMENU)
#define CK (BS_AUTOCHECKBOX | WS_TABSTOP)
#define RB BS_AUTORADIOBUTTON
static struct dlgb D;
static void okcancel(short x, short y)
{
    DlgItem(&D, x, y, 44, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(&D, x, y + 18, 44, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
}
static void lab(short x, short y, short w, const char *t) { DlgItem(&D, x, y + 2, w, 9, 0xFFFF, SS_LEFT, "STATIC", t); }
static void ed(short x, short y, short w, WORD id) { DlgItem(&D, x, y, w, 12, id, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, "EDIT", ""); }
static void beepsel(HWND h, WORD id)
{
    GuiMessageBeep(0);
    GuiSetFocus(GuiGetDlgItem(h, id));
    GuiSendMessage(GuiGetDlgItem(h, id), EM_SETSEL, 0, 0x7FFF0000UL);
}
/* Masse: Zwanzigstelpunkt <-> cm bzw. Zoll mit zwei Stellen */
static void put_ms(HWND h, WORD id, short v)
{
    static char t[14];
    char *p = t;
    long l;
    if (v < 0) { *p++ = '-'; v = -v; }
    l = inch ? ((long)v * 100 + 720) / 1440 : ((long)v * 254 + 720) / 1440;
    p = acc_num(p, (WORD)l / 100, 0);
    *p++ = inch ? '.' : ',';
    p = acc_num(p, (WORD)l % 100, 1);
    *p = 0;
    GuiSetDlgItemText(h, id, t);
}
static BOOL get_ms(HWND h, WORD id, short *v)
{
    static char t[14];
    char *p = t;
    long l = 0;
    short d = 0, neg = 0, any = 0;
    GuiGetDlgItemText(h, id, t, sizeof(t));
    while (*p == ' ') p++;
    if (*p == '-') { neg = 1; p++; }
    for (; *p && *p != ' '; p++) {
        if ((*p == ',' || *p == '.') && !d) { d = 1; continue; }
        if (*p < '0' || *p > '9') break;
        any = 1;
        if (d && d > 2) continue;
        l = l * 10 + *p - '0';
        if (d) d++;
        if (l > 9999) break;
    }
    for (d = d ? d - 1 : 0; d < 2; d++) l *= 10;
    if (l > 5500) { beepsel(h, id); return 0; }
    l = inch ? l * 1440 / 100 : (l * 1440 + 127) / 254;
    if (l > 31000) { beepsel(h, id); return 0; }
    *v = neg ? -(short)l : (short)l;
    (void)any;
    return 1;
}
static BOOL get_n(HWND h, WORD id, WORD *v)
{
    static char t[8];
    char *p = t;
    WORD n = 0;
    GuiGetDlgItemText(h, id, t, sizeof(t));
    while (*p >= '0' && *p <= '9' && n < 3000) n = n * 10 + *p++ - '0';
    *v = n;
    return p != t;
}
#define UNIT(a) (inch ? a " (Zoll):" : a " (cm):")

static long indproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        put_ms(h, 20, vf.le);
        put_ms(h, 21, vf.le1);
        put_ms(h, 22, vf.ri);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        if (!get_ms(h, 20, &vf.le) || !get_ms(h, 21, &vf.le1) || !get_ms(h, 22, &vf.ri)) return 1;
        if (vf.le + vf.le1 < 0) { beepsel(h, 21); return 1; }
        if (vf.le < 0) { beepsel(h, 20); return 1; }
        if (vf.ri < 0 || vf.le + vf.ri > (short)sp.dxa - 360) { beepsel(h, 22); return 1; }
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_ind(void)
{
    vf = pft[at[pend(ca)]];
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 30, 30, 170, 66, "Einz\xFCge");
    lab(8, 9, 68, UNIT("&Links"));
    ed(78, 9, 34, 20);
    lab(8, 27, 68, UNIT("&Erste Zeile"));
    ed(78, 27, 34, 21);
    lab(8, 45, 68, UNIT("&Rechts"));
    ed(78, 45, 34, 22);
    okcancel(120, 8);
    if (GuiDialogBox(tpl, D.n, hmain, indproc, 0) == 1) parafmt(f_ind, 0);
}

#define DT_N 12
static long tabproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static struct pf q;
    static char t[4];
    short i, v;
    (void)lp;
    if (m == WM_INITDIALOG) {
        for (i = 0; i < DT_N && i < vf.nt; i++) {
            put_ms(h, 20 + i, vf.t[i].x);
            GuiCheckDlgButton(h, 40 + i, vf.t[i].jc);
        }
        return 1;
    }
    if (m == WM_COMMAND && wp == 60) {
        for (i = 0; i < DT_N; i++) {
            GuiSetDlgItemText(h, 20 + i, "");
            GuiCheckDlgButton(h, 40 + i, 0);
        }
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        pfdef(&q);
        for (i = 0; i < DT_N; i++) {
            GuiGetDlgItemText(h, 20 + i, t, sizeof(t));
            if (!t[0]) continue;
            if (!get_ms(h, 20 + i, &v)) return 1;
            if (v <= 0) { beepsel(h, 20 + i); return 1; }
            addtab(&q, v, GuiIsDlgButtonChecked(h, 40 + i) != 0);
        }
        vf = q;
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_tabs(void)
{
    short i, x, y;
    vf = pft[at[pend(ca)]];
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 20, 30, 274, 84, "Tabulatoren");
    for (i = 0; i < DT_N; i++) {
        x = 48 + i % 6 * 28;
        y = i < 6 ? 6 : 38;
        if (!(i % 6)) {
            lab(6, y, 40, UNIT("&Lage"));
            lab(6, y + 14, 40, "&Dezimal:");
        }
        ed(x, y, 25, 20 + i);
        DlgItem(&D, x + 7, y + 15, 12, 10, 40 + i, CK, "BUTTON", "");
    }
    okcancel(222, 5);
    DlgItem(&D, 222, 44, 44, 14, 60, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Alle weg");
    lab(6, 68, 210, "Sie gelten f\xFCr das ganze Dokument.");
    if (GuiDialogBox(tpl, D.n, hmain, tabproc, 0) == 1) parafmt(f_tabs, 1);
}

static long pageproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short l, r, t, b;
    WORD n, us;
    static char z[8];
    (void)lp;
    if (m == WM_INITDIALOG) {
        put_ms(h, 20, sp.left);
        put_ms(h, 21, sp.xmac - sp.left - sp.dxa);
        put_ms(h, 22, sp.top);
        put_ms(h, 23, sp.ymac - sp.top - sp.dya);
        acc_num(z, sp.pgn == 0xFFFF ? 1 : sp.pgn, 0);
        GuiSetDlgItemText(h, 24, z);
        GuiCheckDlgButton(h, sp.xmac == 12240 ? 31 : 30, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        us = GuiIsDlgButtonChecked(h, 31);
        if (!get_ms(h, 20, &l) || !get_ms(h, 21, &r) || !get_ms(h, 22, &t) || !get_ms(h, 23, &b)) return 1;
        if (!get_n(h, 24, &n) || !n) { beepsel(h, 24); return 1; }
        if (l < 0 || r < 0 || l + r > 10000) { beepsel(h, 20); return 1; }
        if (t < 0 || b < 0 || t + b > 13000) { beepsel(h, 22); return 1; }
        sp.xmac = us ? 12240 : 11906;
        sp.ymac = us ? 15840 : 16838;
        sp.left = l;
        sp.dxa = sp.xmac - l - r;
        sp.top = t;
        sp.dya = sp.ymac - t - b;
        sp.pgn = n == 1 ? 0xFFFF : n;
        sp.foot = sp.ymac - sp.head;
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_page(void)
{
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 24, 30, 236, 88, "Seite einrichten");
    DlgItem(&D, 6, 3, 166, 46, 0xFFFF, BS_GROUPBOX, "BUTTON", inch ? "R\xE4nder (Zoll)" : "R\xE4nder (cm)");
    lab(12, 14, 32, "&Links:");
    ed(46, 14, 34, 20);
    lab(90, 14, 32, "&Rechts:");
    ed(130, 14, 34, 21);
    lab(12, 31, 32, "&Oben:");
    ed(46, 31, 34, 22);
    lab(90, 31, 32, "&Unten:");
    ed(130, 31, 34, 23);
    lab(12, 55, 90, "&Seitenzahlen ab:");
    ed(130, 55, 34, 24);
    DlgItem(&D, 12, 72, 60, 11, 30, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "Papier &A4");
    DlgItem(&D, 90, 72, 74, 11, 31, RB, "BUTTON", "US &Letter");
    okcancel(184, 8);
    if (GuiDialogBox(tpl, D.n, hmain, pageproc, 0) == 1) {
        WORD c = ca;
        dirty = 1;
        rebuild(0);
        top = toff = 0;
        npg = 0;
        GuiInvalidateRect(hmain, 0, 0);
        GuiUpdateWindow(hmain);
        bars();
        ca = sa = c;
        after();
    }
}

/* Kopf- und Fusszeile */
static char hf_t[160];
static BYTE hf_jc, hf_first;
static long hfproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 20, hf_t);
        GuiCheckDlgButton(h, 30 + (hf_jc > 2 ? 0 : hf_jc), 1);
        GuiCheckDlgButton(h, 21, hf_first);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        GuiGetDlgItemText(h, 20, hf_t, sizeof(hf_t));
        for (i = 0; i < 3; i++)
            if (GuiIsDlgButtonChecked(h, 30 + i)) hf_jc = (BYTE)i;
        hf_first = GuiIsDlgButtonChecked(h, 21) != 0;
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_hf(BYTE foot)
{
    static struct pf q;
    static struct cf c0;
    WORD cp, k, i, a, b, n;
    BYTE ci = 0, pi;
    hf_t[0] = 0;
    hf_jc = 1;
    hf_first = 0;
    a = b = 0xFFFF;
    for (cp = 0; cp < bs; cp = k + 1) {
        k = pend(cp);
        if ((pft[at[k]].rhc & 1) != foot) continue;
        if (a == 0xFFFF) {
            a = cp;
            hf_jc = pft[at[k]].jc;
            hf_first = (pft[at[k]].rhc & 8) != 0;
            ci = at[cp];
            for (i = cp, n = 0; i < k - 1 && n < sizeof(hf_t) - 3; i++)
                if (tx[i] == C_PAGE) { hf_t[n++] = '&'; hf_t[n++] = 'p'; }
                else if (tx[i] != C_PIC) hf_t[n++] = tx[i];
            hf_t[n] = 0;
        }
        b = k + 1;
    }
    if (a == 0xFFFF) a = b = foot ? bs : 0;
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 24, 40, 236, 62, foot ? "Fu\xDFzeile" : "Kopfzeile\0");
    lab(6, 6, 24, "&Text:");
    ed(32, 6, 142, 20);
    lab(32, 20, 142, "&&p = Seitenzahl");
    DlgItem(&D, 6, 34, 40, 11, 30, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&Links");
    DlgItem(&D, 50, 34, 40, 11, 31, RB, "BUTTON", "&Mitte\0");
    DlgItem(&D, 94, 34, 46, 11, 32, RB, "BUTTON", "&Rechts");
    DlgItem(&D, 6, 47, 160, 11, 21, CK | WS_GROUP, "BUTTON", "Auch auf der &ersten Seite");
    okcancel(184, 6);
    if (GuiDialogBox(tpl, D.n, hmain, hfproc, 0) != 1) return;
    if (tn > TMAX - 200) { err("Das Dokument ist zu gro\xDF."); return; }
    caret(0);
    undo_clear();
    n = slen(hf_t);
    for (i = k = 0; i < n; k++)         /* Laenge mit &p als einem Zeichen */
        i += hf_t[i] == '&' && hf_t[i + 1] == 'p' ? 2 : 1;
    n = k ? k + 2 : 0;
    pfdef(&q);
    q.jc = hf_jc;
    q.rhc = 6 | foot | (hf_first ? 8 : 0);
    pi = newpf(&q);
    c0 = cft[ci];
    ci = newcf(&c0);
    cp = ca - (b - a);
    shift(tx, a, b - a, n);
    shift(at, a, b - a, n);
    tn += n - (b - a);
    bs += n - (b - a);
    ca = sa = cp + n;
    for (i = 0; k && *(hf_t + i); a++) {
        at[a] = ci;
        if (hf_t[i] == '&' && hf_t[i + 1] == 'p') { tx[a] = C_PAGE; i += 2; }
        else tx[a] = hf_t[i++];
    }
    if (n) {
        tx[a] = '\r'; at[a++] = ci;
        tx[a] = '\n'; at[a] = pi;
    }
    npg = 0;
    dirty = 1;
    rebuild(0);
    if (top > nl - 1) { top = nl - 1; toff = 0; }
    if (!TALL(top)) toff = 0;
    draw(top, -1);
    bars();
    after();
}

/* Drucken, Gehe zu */
static long prproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    static char t[8];
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiCheckDlgButton(h, 30, 1);
        GuiSetDlgItemText(h, 22, "1");
        return 1;
    }
    if (m == WM_COMMAND && (wp == 20 || wp == 21) && HIWORD(lp) == EN_CHANGE) {
        GuiCheckDlgButton(h, 30, 0);
        GuiCheckDlgButton(h, 31, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        if (!get_n(h, 22, &p_cop) || !p_cop || p_cop > 99) { beepsel(h, 22); return 1; }
        p_from = 1;
        p_to = 0xFFFF;
        if (GuiIsDlgButtonChecked(h, 31)) {
            if (!get_n(h, 20, &p_from)) { beepsel(h, 20); return 1; }
            GuiGetDlgItemText(h, 21, t, sizeof(t));
            if (!t[0]) p_to = p_from;
            else if (!get_n(h, 21, &p_to) || p_to < p_from) { beepsel(h, 21); return 1; }
        }
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_print(void)
{
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 30, 30, 196, 64, "Drucken");
    DlgItem(&D, 6, 6, 60, 11, 30, RB | WS_GROUP | WS_TABSTOP, "BUTTON", "&Alles\0");
    DlgItem(&D, 6, 22, 52, 11, 31, RB, "BUTTON", "&Seiten:");
    ed(60, 21, 24, 20);
    lab(88, 21, 14, "bis");
    ed(104, 21, 24, 21);
    lab(6, 42, 52, "&Exemplare:");
    ed(60, 42, 24, 22);
    okcancel(144, 6);
    if (GuiDialogBox(tpl, D.n, hmain, prproc, 0) == 1) print();
}
static WORD g_pg;
static long goproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) return 1;
    if (m == WM_COMMAND && wp == IDOK) {
        if (!get_n(h, 20, &g_pg) || !g_pg) { beepsel(h, 20); return 1; }
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_goto(void)
{
    WORD b = sp.pgn == 0xFFFF ? 1 : sp.pgn;
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 30, 30, 150, 44, "Gehe zu Seite");
    lab(8, 12, 44, "&Seite:");
    ed(54, 12, 32, 20);
    okcancel(98, 6);
    if (GuiDialogBox(tpl, D.n, hmain, goproc, 0) != 1) return;
    if (!npg) repage();
    g_pg = g_pg > b ? g_pg - b : 0;
    if (g_pg >= npg) g_pg = npg - 1;
    setcaret(pg[g_pg], 0);
    scrollto(lineof(ca));
    place(0);
    caret(1);
}

/* Bildgroesse und Abstand */
static struct pic *curpic(void)
{
    sel();
    if (tx[s1] == C_PIC && s2 <= s1 + 1) return &pic[at[s1]];
    if (s1 == s2 && s1 > bs && tx[s1 - 1] == C_PIC) return &pic[at[s1 - 1]];
    return 0;
}
static struct pic *dp;
static long picproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short o, w, y;
    WORD mx = PW(dp, 36) ? PW(dp, 36) : 1000, my = PW(dp, 38) ? PW(dp, 38) : 1000;
    (void)lp;
    if (m == WM_INITDIALOG || (m == WM_COMMAND && wp == 23)) {
        if (m == WM_COMMAND) mx = my = 1000;
        else put_ms(h, 20, PW(dp, 8));
        put_ms(h, 21, (short)((DWORD)PW(dp, 10) * mx / 1000));
        put_ms(h, 22, (short)((DWORD)PW(dp, 12) * my / 1000));
        return 1;
    }
    if (m == WM_COMMAND && wp == IDOK) {
        if (!get_ms(h, 20, &o) || !get_ms(h, 21, &w) || !get_ms(h, 22, &y)) return 1;
        if (o < 0) { beepsel(h, 20); return 1; }
        if (w < 60) { beepsel(h, 21); return 1; }
        if (y < 60) { beepsel(h, 22); return 1; }
        PW(dp, 8) = o;
        PW(dp, 36) = (WORD)((DWORD)w * 1000 / PW(dp, 10));
        PW(dp, 38) = (WORD)((DWORD)y * 1000 / PW(dp, 12));
        GuiEndDialog(h, 1);
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_pic(void)
{
    WORD c = ca;
    dp = curpic();
    if (!dp) { err("Bitte erst ein Bild markieren."); return; }
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 30, 30, 176, 66, "Bild");
    lab(8, 9, 72, UNIT("&Abstand links"));
    ed(82, 9, 36, 20);
    lab(8, 27, 72, UNIT("&Breite"));
    ed(82, 27, 36, 21);
    lab(8, 45, 72, UNIT("&H\xF6he"));
    ed(82, 45, 36, 22);
    okcancel(126, 6);
    DlgItem(&D, 126, 44, 44, 14, 23, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Original");
    if (GuiDialogBox(tpl, D.n, hmain, picproc, 0) == 1) applied(c, c);
}

/* Suchen und Ersetzen */
static char f_txt[64], f_rep[64];
static BYTE f_case, f_word;
static BYTE lo(BYTE c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; }
static BOOL at_match(WORD p, WORD n)
{
    WORD i;
    if (p + n > tn - 2) return 0;
    for (i = 0; i < n; i++)
        if (f_case ? tx[p + i] != f_txt[i] : lo(tx[p + i]) != lo(f_txt[i])) return 0;
    return !f_word || ((p == bs || !wordch(tx[p - 1])) && !wordch(tx[p + n]));
}
static BOOL find(BOOL quiet)            /* ab der Markierung, einmal herum */
{
    WORD n = slen(f_txt), p, k;
    if (!n) return 0;
    sel();
    p = s1 == s2 ? s1 : s2;
    for (k = tn - bs; k--; p++) {
        if (p >= tn - 2) p = bs;
        if (at_match(p, n)) {
            setcaret(p, 0);
            setcaret(p + n, 1);
            return 1;
        }
    }
    if (!quiet) GuiMessageBox(GuiGetActiveWindow(), "Der Text kommt nicht vor.", "Suchen", MB_OK | MB_ICONINFORMATION);
    return 0;
}
static void put_rep(void)
{
    static W16 b[64];
    WORD i, n = slen(f_rep);
    BYTE a;
    sel();
    a = at[s1];
    for (i = 0; i < n; i++) b[i] = (BYTE)f_rep[i] | a << 8;
    edit(s1, s2 - s1, b, n, 0);
}
/* alles auf einmal ersetzen, damit ein Rueckgaengig alles zurueckholt;
   zu lange Stellen einzeln */
static void rep_all(HWND h)
{
    WORD n = slen(f_txt), m = slen(f_rep), p, a = 0, z = 0, c = 0, o, s, i;
    DWORD l;
    W16 __far *q;
    static char t[40];
    if (!n) return;
    GuiSetCursor(GuiLoadCursor(IDC_WAIT));
    for (p = bs; p < tn - 2; )
        if (at_match(p, n)) {
            if (!c++) a = p;
            z = p += n;
        } else
            p++;
    l = (DWORD)(z - a) + (DWORD)c * m - (DWORD)c * n;
    s = c && l && l < 32000 && z - a < 32000 ? DosAllocSeg((WORD)l * 2) : 0;
    if (s && !FAPI_FAILED(s)) {
        q = (W16 __far *)MK_FP(s, 0);
        for (p = a, o = 0; p < z; )
            if (at_match(p, n)) {
                for (i = 0; i < m; i++) q[o++] = (BYTE)f_rep[i] | at[p] << 8;
                p += n;
            } else {
                q[o++] = (BYTE)tx[p] | at[p] << 8;
                p++;
            }
        if (!edit(a, z - a, q, o, 0)) c = 0;
        DosFreeSeg(s);
    } else if (c) {
        for (c = 0, p = bs; p < tn - 2; )
            if (at_match(p, n)) {
                sa = p;
                ca = p + n;
                put_rep();
                if (ca != p + m) break;     /* Dokument voll                 */
                p = ca;
                c++;
            } else
                p++;
    }
    GuiSetCursor(GuiLoadCursor(IDC_ARROW));
    after();
    acc_num(t, c, 0);
    scat(t, " mal ersetzt.", sizeof(t));
    GuiMessageBox(h, t, "Ersetzen", MB_OK | MB_ICONINFORMATION);
}
static BYTE f_mode;
static void clearof(HWND h)             /* Dialog nicht auf der Fundstelle */
{
    RECT r;
    POINT p;
    short l, n;
    sel();
    l = lineof(s1);
    p.x = 0;
    p.y = liney(l);
    GuiClientToScreen(hmain, &p);
    GuiGetWindowRect(h, &r);
    if (p.y + ln[l].h <= r.top || p.y >= r.bottom) return;
    n = r.bottom - r.top;
    r.top = p.y - n >= 4 ? p.y - n - 4 : p.y + ln[l].h + 4;
    GuiMoveWindow(h, r.left, r.top, r.right - r.left, n, 1);
}
static long findproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    WORD n;
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 20, f_txt);
        if (f_mode) GuiSetDlgItemText(h, 21, f_rep);
        GuiCheckDlgButton(h, 22, f_word);
        GuiCheckDlgButton(h, 23, f_case);
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == 30 || wp == 31)) {
        GuiGetDlgItemText(h, 20, f_txt, sizeof(f_txt));
        if (f_mode) GuiGetDlgItemText(h, 21, f_rep, sizeof(f_rep));
        f_word = GuiIsDlgButtonChecked(h, 22) != 0;
        f_case = GuiIsDlgButtonChecked(h, 23) != 0;
        if (!f_txt[0]) { beepsel(h, 20); return 1; }
        if (wp == 31) rep_all(h);
        else {
            if (wp == 30) {
                sel();
                n = slen(f_txt);
                if (s2 - s1 == n && at_match(s1, n)) put_rep();
            }
            if (find(0)) clearof(h);
        }
        return 1;
    }
    if (m == WM_COMMAND && wp == IDCANCEL) { GuiEndDialog(h, 0); return 1; }
    return 0;
}
static void dlg_find(BYTE rep)
{
    WORD i, n;
    short y = rep ? 18 : 0;
    f_mode = rep;
    sel();
    if (s2 > s1 && s2 - s1 < sizeof(f_txt)) {   /* Markiertes vorschlagen */
        for (i = s1; i < s2 && (BYTE)tx[i] >= ' '; i++)
            ;
        if (i == s2) {
            for (n = 0; n < s2 - s1; n++) f_txt[n] = tx[s1 + n];
            f_txt[n] = 0;
        }
    }
    DlgBegin(&D, tpl, sizeof(tpl), DLG, 30, rep ? 90 : 100, 240, 52 + y, rep ? "Ersetzen" : "Suchen");
    lab(6, 7, 48, "&Suchen nach:");
    ed(66, 7, 104, 20);
    if (rep) {
        lab(6, 25, 60, "&Ersetzen durch:");
        ed(66, 25, 104, 21);
    }
    DlgItem(&D, 6, 24 + y, 140, 11, 22, CK, "BUTTON", "Nur &ganzes Wort");
    DlgItem(&D, 6, 37 + y, 140, 11, 23, CK, "BUTTON", "&Gro\xDF/klein beachten");
    DlgItem(&D, 178, 6, 56, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "&Weitersuchen");
    if (rep) {
        DlgItem(&D, 178, 22, 56, 14, 30, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "E&rsetzen");
        DlgItem(&D, 178, 38, 56, 14, 31, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "&Alle ersetzen");
    }
    DlgItem(&D, 178, rep ? 54 : 24, 56, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Schlie\xDF" "en");
    GuiDialogBox(tpl, D.n, hmain, findproc, 0);
}

static void dlg_font(void)
{
    static LOGFONT lf;
    struct cf c;
    WORD i;
    c = cft[fmtat()];
    for (i = 0; i < sizeof(lf); i++) ((BYTE *)&lf)[i] = 0;
    lf.lfHeight = -(short)(((WORD)c.hps * 96 + 72) / 144);
    lf.lfWeight = c.fl & F_B ? 700 : 400;
    lf.lfItalic = (c.fl & F_I) != 0;
    lf.lfPitchAndFamily = ftab[c.ft].fam;
    lf.lfCharSet = ftab[c.ft].cs;
    scopy(lf.lfFaceName, ftab[c.ft].name, 32);
    if (!GuiChooseFont(hmain, &lf, 0)) return;
    of_ft = addfont(lf.lfFaceName, lf.lfPitchAndFamily & 0xF0);
    i = lf.lfHeight < 0 ? -lf.lfHeight : lf.lfHeight;
    i = (i * 3 + 2) / 4 * 2;            /* ganze Punkte                   */
    of_hps = i < 8 ? 8 : i > 254 ? 254 : (BYTE)i;
    of_fl = (lf.lfWeight >= 600 ? F_B : 0) | (lf.lfItalic ? F_I : 0);
    charfmt(OP_FONT, 0);
}

/* ---- Befehle ---------------------------------------------------------------------------------------------------------- */
static void layout(void)
{
    RECT r;
    HDC dc;
    GuiGetClientRect(hmain, &r);
    if (!r.right) return;
    W = r.right;
    H = r.bottom;
    if (W > lbw) {                      /* Zeilenbitmap                   */
        HBITMAP b;
        dc = GuiGetDC(hmain);
        b = GuiCreateCompatibleBitmap(dc, W + 32, LBH);
        if (b) {
            GuiSelectObjectB(ldc, b);
            if (lbm) GuiDeleteObject(lbm);
            lbm = b;
            lbw = W + 32;
        }
        GuiReleaseDC(hmain, dc);
        GuiSetBkMode(ldc, TRANSPARENT);
    }
    GuiMoveWindow(hvb, W - SBW, rulh, SBW, H - SBW - rulh + 1, 1);
    GuiMoveWindow(hhb, 90, H - SBW, W - SBW - 90 + 1, SBW, 1);
    con = 0;
    bars();
    GuiInvalidateRect(hmain, 0, 0);
}
static void menus(void)
{
    struct cf *c = &cft[fmtat()];
    struct pf *p = &pft[at[pend(ca)]];
    short i;
    #define CHK(id, on) GuiCheckMenuItem(mb, id, (on) ? MF_CHECKED : MF_UNCHECKED)
    #define ENA(id, on) GuiEnableMenuItem(mb, id, (on) ? MF_ENABLED : MF_GRAYED)
    CHK(ID_PLAIN, !c->fl && !c->pos);
    CHK(ID_BOLD, c->fl & F_B);
    CHK(ID_ITAL, c->fl & F_I);
    CHK(ID_UNDER, c->fl & F_U);
    CHK(ID_SUPER, c->pos && c->pos < 128);
    CHK(ID_SUB, c->pos > 127);
    for (i = 0; i < 4; i++) CHK(ID_JC + i, p->jc == i);
    for (i = 0; i < 3; i++) CHK(ID_LINE + i, p->line == 240 + i * 120);
    CHK(ID_RULER, rulh);
    ENA(ID_UNDO, uon);
    ENA(ID_CUT, ca != sa);
    ENA(ID_COPY, ca != sa);
    ENA(ID_PASTE, GuiIsClipboardFormatAvailable(CF_TEXT) || HASPIC);
    ENA(ID_PIC, curpic() != 0);
    ENA(ID_NEXT, f_txt[0]);
}
static void cmd(WORD id)
{
    static char f[FAPI_PATHLEN];
    goalx = -1;
    switch (id) {
    case ID_NEW: if (ask_save()) new_doc(); break;
    case ID_OPEN:
        if (!ask_save()) break;
        f[0] = 0;
        if (GuiFileDialog(hmain, 0, "Dokument \xF6" "ffnen", "Schreibprogramm|*.WRI|Text|*.TXT|Alle Dateien|*.*", f, sizeof(f)))
            open_file(f);
        break;
    case ID_SAVE: save_file(0); break;
    case ID_SAVEAS: save_file(1); break;
    case ID_PRINT: dlg_print(); break;
    case ID_PAGES: repage(); after(); break;
    case ID_EXIT: GuiPostMessage(hmain, WM_CLOSE, 0, 0); break;
    case ID_UNDO: undo(); break;
    case ID_CUT: if (copy() && delsel()) { take_cf(); after(); } break;
    case ID_COPY: copy(); break;
    case ID_PASTE: paste(); break;
    case ID_PIC: dlg_pic(); break;
    case ID_ALL: setcaret(bs, 0); setcaret(tn - 2, 1); break;
    case ID_FIND: dlg_find(0); break;
    case ID_NEXT: if (f_txt[0]) find(0); else dlg_find(0); break;
    case ID_REPL: dlg_find(1); break;
    case ID_GOTO: dlg_goto(); break;
    case ID_PLAIN: charfmt(OP_PLAIN, 0); break;
    case ID_BOLD: charfmt(OP_TOG, F_B); break;
    case ID_ITAL: charfmt(OP_TOG, F_I); break;
    case ID_UNDER: charfmt(OP_TOG, F_U); break;
    case ID_SUPER: charfmt(OP_POS, 12); break;
    case ID_SUB: charfmt(OP_POS, 256 - 6); break;
    case ID_SMALL: charfmt(OP_SIZE, -1); break;
    case ID_BIG: charfmt(OP_SIZE, 1); break;
    case ID_FONT: dlg_font(); break;
    case ID_PNORM: parafmt(f_norm, 0); break;
    case ID_JC: case ID_JC + 1: case ID_JC + 2: case ID_JC + 3:
        vf.jc = (BYTE)(id - ID_JC);
        parafmt(f_jc, 0);
        break;
    case ID_LINE: case ID_LINE + 1: case ID_LINE + 2:
        vf.line = 240 + (id - ID_LINE) * 120;
        parafmt(f_line, 0);
        break;
    case ID_IND: dlg_ind(); break;
    case ID_HEAD: dlg_hf(0); break;
    case ID_FOOT: dlg_hf(1); break;
    case ID_RULER: rulh = rulh ? 0 : 38; layout(); GuiUpdateWindow(hmain); after(); break;
    case ID_TABS: dlg_tabs(); break;
    case ID_PAGE: dlg_page(); break;
    case ID_INFO:
        GuiAbout(hmain, "Schreibprogramm", "Texte gestalten und drucken", GuiExtractIcon("\\DOS\\WRITE.EXE", 0));
        break;
    }
}
static short key(MSG *m)
{
    WORD k = m->wParam;
    BOOL s = GuiGetKeyState(VK_SHIFT) < 0, c = GuiGetKeyState(VK_CONTROL) < 0;
    short n, l;
    if (k != VK_UP && k != VK_DOWN && k != VK_PRIOR && k != VK_NEXT && k != VK_SHIFT) goalx = -1;
    switch (k) {
    case VK_LEFT:
        if (ca != sa && !s && !c) { sel(); setcaret(s1, 0); }
        else setcaret(c ? wleft(ca) : left1(ca), s);
        return 1;
    case VK_RIGHT:
        if (ca != sa && !s && !c) { sel(); setcaret(s2, 0); }
        else setcaret(c ? wright(ca) : right1(ca), s);
        return 1;
    case VK_UP: updown(-1, s); return 1;
    case VK_DOWN: updown(1, s); return 1;
    case VK_PRIOR: case VK_NEXT:
        n = pagelines(k == VK_NEXT ? 1 : -1);
        if (k == VK_PRIOR) n = -n;
        l = lineof(ca) - top;
        if (l < 0 || l > 60) l = 0;
        if (goalx < 0) goalx = cx_;
        scrollto(top + n);
        updown(n, s);
        return 1;
    case VK_HOME: setcaret(c ? bs : ln[lineof(ca)].cp, s); return 1;
    case VK_END:
        if (c) setcaret(tn - 2, s);
        else {
            WORD e;
            l = lineof(ca);
            e = ln[l + 1].cp;
            setcaret(e > bs && tx[e - 1] == '\n' ? e - 2 : e - 1, s);
        }
        return 1;
    case VK_DELETE:
        if (s) { cmd(ID_CUT); return 1; }
        if (!delsel() && ca < tn - 2) {
            WORD p = ca;
            edit(ca, right1(ca) - ca, 0, 0, 0);
            ca = sa = p;
        }
        after();
        return 1;
    case VK_BACK:
        if (!delsel() && ca > bs) {
            WORD p = left1(ca);
            take_cf();
            edit(p, ca - p, 0, 0, 1);
        }
        after();
        return 1;
    case 0x2D:
        if (s) { cmd(ID_PASTE); return 1; }
        if (c) cmd(ID_COPY);
        return 1;
    case VK_RETURN: type(c ? C_FF : '\r'); return 1;
    case VK_TAB: if (!c) type('\t'); return 1;
    case VK_F3: cmd(ID_NEXT); return 1;
    case VK_F4: cmd(ID_GOTO); return 1;
    case VK_F5: cmd(ID_PLAIN); return 1;
    }
    if (c && GuiGetKeyState(0x12) >= 0) {
        switch (k) {
        case 'X': cmd(ID_CUT); return 1;
        case 'C': cmd(ID_COPY); return 1;
        case 'V': cmd(ID_PASTE); return 1;
        case 'Z': cmd(ID_UNDO); return 1;
        case 'A': cmd(ID_ALL); return 1;
        case 'S': cmd(ID_SAVE); return 1;
        case 'F': case 'B': cmd(ID_BOLD); return 1;
        case 'K': case 'I': cmd(ID_ITAL); return 1;
        case 'U': cmd(ID_UNDER); return 1;
        case 0xBD: if (s) type(C_HYP); return 1;
        }
    }
    return 0;
}

static void paint(HWND h)
{
    static PAINTSTRUCT ps;
    static char t[16];
    HDC dc;
    RECT r, u;
    short l, y;
    WORD b = sp.pgn == 0xFFFF ? 1 : sp.pgn;
    caret(0);
    dc = GuiBeginPaint(h, &ps);
    u = ps.rcPaint;
    GuiSetBkMode(dc, TRANSPARENT);
    sel();
    if (u.bottom > VT && nl) {
        for (l = top, y = VT - toff; l < nl && y < VB && y < u.bottom; l++) {
            if (y + (short)ln[l].h > u.top) drawone(dc, l, y);
            y += ln[l].h;
        }
        if (y < VB) {
            r.left = 0; r.right = VR; r.top = y; r.bottom = VB;
            GuiFillRect(dc, &r, COLOR_WINDOW + 1);
        }
    }
    if (u.top < rulh || toff) paint_ruler(dc);
    if (u.bottom > VB) {
        r.left = 0; r.right = 90; r.top = VB; r.bottom = H;
        GuiFillRect(dc, &r, COLOR_BTNFACE + 1);
        GuiMoveTo(dc, 0, VB);
        GuiLineTo(dc, 90, VB);
        GuiSelectObjectB(dc, GuiGetStockObject(ANSI_VAR_FONT));
        GuiSetTextColor(dc, GuiGetSysColor(COLOR_BTNTEXT));
        scopy(t, "Seite ", sizeof(t));
        acc_num(t + slen(t), pageof(ln[top].cp) + b - 1, 0);
        GuiTextOut(dc, 6, VB + 2, t, slen(t));
        r.left = VR + 1; r.right = W; r.top = VB + 1;
        GuiFillRect(dc, &r, COLOR_BTNFACE + 1);
    }
    GuiSelectObjectB(dc, GuiGetStockObject(SYSTEM_FONT));
    GuiEndPaint(h, &ps);
}
static void vscroll(WORD wp, WORD pos)
{
    short t = top;
    switch (wp) {
    case SB_LINEUP: case SB_LINEDOWN:
        scroll1(wp == SB_LINEUP ? -1 : 1);
        place(0);
        caret(1);
        return;
    case SB_PAGEUP: t -= pagelines(-1); break;
    case SB_PAGEDOWN: t += pagelines(1); break;
    case SB_THUMBPOSITION: t = pos; break;
    case SB_TOP: t = 0; break;
    case SB_BOTTOM: t = nl - 1; break;
    default: return;
    }
    scrollto(t);
    place(0);
    caret(1);
}
static void hscroll(WORD wp, WORD pos)
{
    short t = hx, m = tw(sp.dxa, dpix) + LM * 2 - VR;
    switch (wp) {
    case SB_LINEUP: t -= 32; break;
    case SB_LINEDOWN: t += 32; break;
    case SB_PAGEUP: t -= VR / 2; break;
    case SB_PAGEDOWN: t += VR / 2; break;
    case SB_THUMBPOSITION: t = pos; break;
    default: return;
    }
    if (t > m) t = m;
    if (t < 0) t = 0;
    if (t == hx) return;
    caret(0);
    hx = t;
    draw(top, -1);
    ruler();
    bars();
    place(0);
    caret(1);
}
static short mx, my;
static WORD wa, wb;                     /* Wort beim Doppelklick          */
static void dragto(void)
{
    WORD c;
    if (my < VT) scroll1(-1);
    if (my >= VB) scroll1(1);
    c = xtocp(hit(my < VT ? VT : my >= VB ? VB - 1 : my), mx);
    if (drag == 2) {                    /* wortweise                      */
        if (c < wa) { sa = wb; c = wleft(c + 1); }
        else { sa = wa; if (c > wb) c = wright(c); else c = wb; }
    }
    if (drag == 3) {                    /* zeilenweise                    */
        short l = hit(my < VT ? VT : my);
        if (ln[l].cp < wa) { sa = wb; c = ln[l].cp; }
        else { sa = wa; c = ln[l + 1].cp; }
    }
    if (c != ca) setcaret(c, 1);
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short x = (short)LOWORD(lp), y = (short)HIWORD(lp), l;
    static BYTE blink;
    switch (m) {
    case WM_PAINT: paint(h); caret(1); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (wp != 1 && ldc) { layout(); place(0); }
        return 0;
    case WM_SETFOCUS: focus = 1; place(0); caret(1); return 0;
    case WM_KILLFOCUS: caret(0); focus = 0; return 0;
    case WM_TIMER:
        blink ^= 1;
        if (drag) { if (my < VT || my >= VB) dragto(); }
        else caret(blink);
        return 0;
    case WM_CHAR:
        if (wp >= ' ' && wp != 127) type((BYTE)wp);
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_BACK) { undo(); return 0; }
        break;
    case WM_SETCURSOR:
        if (wp == h && LOWORD(lp) == 1) {
            POINT p;
            GuiGetCursorPos(&p);
            GuiScreenToClient(h, &p);
            GuiSetCursor(GuiLoadCursor(p.y < VT || p.y >= VB || p.x < LM - 6 ? IDC_ARROW : 32513));
            return 1;
        }
        break;
    case WM_RBUTTONDOWN:                /* daneben: Schreibmarke dorthin  */
        if (y < VT || y >= VB) break;
        {
            WORD c = xtocp(hit(y), x);
            sel();
            if (c < s1 || c >= s2) setcaret(c, 0);
        }
        break;
    case WM_CONTEXTMENU:                /* Lineal: Absatz, Text: Bearbeiten */
        {
            POINT p;
            p.x = LOWORD(lp);
            p.y = HIWORD(lp);
            GuiScreenToClient(h, &p);
            GuiContextMenu(h, p.y < VT ? 4 : 1, lp);
        }
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (y < VT) { if (m == WM_LBUTTONDOWN) ruler_down(x, y); return 0; }
        if (y >= VB) return 0;
        goalx = -1;
        mx = x; my = y;
        l = hit(y);
        if (x < LM - 6 && hx == 0) {
            wa = ln[l].cp;
            wb = ln[l + 1].cp;
            drag = 3;
            setcaret(wa, 0);
            setcaret(wb, 1);
        } else {
            WORD c = xtocp(l, x);
            if (m == WM_LBUTTONDBLCLK) {
                wa = c;
                while (wa > bs && wordch(tx[wa - 1])) wa--;
                for (wb = c; wb < tn - 2 && wordch(tx[wb]); wb++)
                    ;
                if (wa == wb && wb < tn - 2) wb = right1(wb);
                drag = 2;
                setcaret(wa, 0);
                setcaret(wb, 1);
            } else {
                drag = 1;
                fmtline(ln[l].cp);
                if (fn && lc[0] == C_PIC && x < LM - hx + xp[1]) {      /* Bild anklicken */
                    c = ln[l].cp;
                    setcaret(c, 0);
                    setcaret(c + 1, 1);
                    drag = 0;
                    return 0;
                }
                setcaret(c, GuiGetKeyState(VK_SHIFT) < 0);
            }
        }
        GuiSetCapture(h);
        return 0;
    case WM_MOUSEMOVE:
        if (!drag || (x == mx && y == my)) return 0;
        mx = x; my = y;
        dragto();
        return 0;
    case WM_LBUTTONUP:
        if (rdrag) ruler_up(x);
        if (drag) { drag = 0; GuiReleaseCapture(); }
        return 0;
    case WM_VSCROLL: vscroll(wp, LOWORD(lp)); return 0;
    case WM_HSCROLL: hscroll(wp, LOWORD(lp)); return 0;
    case WM_INITMENU: menus(); return 0;
    case WM_COMMAND: cmd(wp); return 0;
    case WM_QUERYENDSESSION: return ask_save();
    case WM_DROPFILES: {                        /* aus dem Datei-Manager */
        static char nm[300], an[300];
        if (GuiDropGet(wp, nm, sizeof(nm)) && ask_save()) {
            GuiSetFocus(hmain);                 /* nach vorn             */
            GuiOemToAnsi(nm, an);
            open_file(an);
        }
        return 0;
    }
    case WM_CLOSE:
        if (ask_save()) GuiDestroyWindow(h);
        return 0;
    case WM_DESTROY:
        tmpclose();
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

static HMENU popup(const char *t)
{
    HMENU m = GuiCreatePopupMenu();
    GuiAppendMenu(mb, MF_POPUP, m, t);
    return m;
}
#define MI(m, id, t) GuiAppendMenu(m, MF_STRING, id, t)
#define MS(m) GuiAppendMenu(m, MF_SEPARATOR, 0, "")

void main(void)
{
    static char args[FAPI_ARGLEN], a1[128];
    HMENU m;
    MSG msg;
    WORD s[4], i;
    HDC dc;
    if (!GuiInit("WRITE")) {
        puts("WRITE l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    s[0] = DosAllocSeg(TMAX + 600);
    s[1] = DosAllocSeg(TMAX + 600);
    s[2] = DosAllocSeg((NLMAX + 100) * 4U);
    s[3] = DosAllocSeg(12288);
    for (i = 0; i < 4; i++)
        if (FAPI_FAILED(s[i])) {
            err("Zu wenig Speicher.");
            DosExit(1);
        }
    tx = (char __far *)MK_FP(s[0], 0);
    at = (BYTE __far *)MK_FP(s[1], 0);
    ln = (struct ln __far *)MK_FP(s[2], 0);
    rseg = s[3];
    inch = GuiGetProfileInt("WIN.INI", "intl", "iMeasure", 0) == 1;
    DosGetArgs(args);
    if (*skip(args) == '"')
        word(skip(args), a1, sizeof(a1));
    else                                /* ein Name, auch mit Leerzeichen */
        scopy(a1, skip(args), sizeof(a1));
    GuiRegisterClass("Schreiben", mainproc, CS_DBLCLKS, 0, 0, 0);
    mb = GuiCreateMenu();
    m = popup("&Datei");
    MI(m, ID_NEW, "&Neu");
    MI(m, ID_OPEN, "&\xD6" "ffnen...");
    MI(m, ID_SAVE, "&Speichern\tStrg+S");
    MI(m, ID_SAVEAS, "Speichern &unter...");
    MI(m, ID_PRINT, "&Drucken...");
    MI(m, ID_PAGES, "Seiten&umbruch");
    MS(m);
    MI(m, ID_EXIT, "&Beenden");
    m = popup("&Bearbeiten");
    MI(m, ID_UNDO, "&R\xFC" "ckg\xE4ngig\tStrg+Z");
    MS(m);
    MI(m, ID_CUT, "&Ausschneiden\tStrg+X");
    MI(m, ID_COPY, "&Kopieren\tStrg+C");
    MI(m, ID_PASTE, "&Einf\xFCgen\tStrg+V");
    MI(m, ID_ALL, "A&lles markieren\tStrg+A");
    MS(m);
    MI(m, ID_PIC, "&Bildgr\xF6\xDF" "e...");
    m = popup("&Suchen");
    MI(m, ID_FIND, "&Suchen...");
    MI(m, ID_NEXT, "&Weitersuchen\tF3");
    MI(m, ID_REPL, "&Ersetzen...");
    MI(m, ID_GOTO, "&Gehe zu Seite...\tF4");
    m = popup("&Zeichen");
    MI(m, ID_PLAIN, "&Normal\tF5");
    MI(m, ID_BOLD, "&Fett\tStrg+F");
    MI(m, ID_ITAL, "&Kursiv\tStrg+K");
    MI(m, ID_UNDER, "&Unterstrichen\tStrg+U");
    MI(m, ID_SUPER, "&Hochgestellt");
    MI(m, ID_SUB, "&Tiefgestellt");
    MS(m);
    MI(m, ID_SMALL, "Schrift &verkleinern");
    MI(m, ID_BIG, "Schrift ver&gr\xF6\xDF" "ern");
    MI(m, ID_FONT, "&Schriftart...");
    m = popup("&Absatz");
    MI(m, ID_PNORM, "&Normal");
    MS(m);
    MI(m, ID_JC, "&Linksb\xFCndig");
    MI(m, ID_JC + 1, "&Zentriert");
    MI(m, ID_JC + 2, "&Rechtsb\xFCndig");
    MI(m, ID_JC + 3, "&Blocksatz");
    MS(m);
    MI(m, ID_LINE, "&Einzeilig");
    MI(m, ID_LINE + 1, "&1\xBD-zeilig");
    MI(m, ID_LINE + 2, "Z&weizeilig");
    MS(m);
    MI(m, ID_IND, "E&inz\xFCge...");
    m = popup("D&okument");
    MI(m, ID_HEAD, "&Kopfzeile...");
    MI(m, ID_FOOT, "&Fu\xDFzeile...");
    MI(m, ID_RULER, "&Lineal");
    MI(m, ID_TABS, "&Tabulatoren...");
    MI(m, ID_PAGE, "&Seite einrichten...");
    m = popup("&Hilfe");
    GuiHelpMenu(m, HLP_WRITE, 1);
    GuiAppendMenu(m, MF_SEPARATOR, 0, 0);
    MI(m, ID_INFO, "I&nfo...\0");
    hmain = GuiCreateWindow(0, "Schreiben", "Schreibprogramm", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            10, 10, 620, 420, 0, mb, 0);
    GuiDropAccept(hmain, 1);
    dc = GuiGetDC(hmain);
    ldc = GuiCreateCompatibleDC(dc);
    GuiReleaseDC(hmain, dc);
    setdev(ldc, 96, 96);
    hvb = GuiCreateWindow(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE | 1L, 0, 0, SBW, 100, hmain, ID_VBAR, 0);
    hhb = GuiCreateWindow(0, "SCROLLBAR", "", WS_CHILD | WS_VISIBLE, 0, 0, 100, SBW, hmain, ID_HBAR, 0);
    clear();
    endpara(0, 0);
    rebuild(0);
    layout();
    title();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    if (a1[0]) {
        GuiOemToAnsi(a1, line);
        open_file(line);
    }
    GuiSetFocus(hmain);
    GuiSetTimer(hmain, 1, 500);
    while (GuiGetMessage(&msg, 0, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.hwnd == hmain && key(&msg))
            continue;
        GuiTranslateMessage(&msg);
        GuiDispatchMessage(&msg);
    }
    GuiTerm();
    DosExit(0);
}

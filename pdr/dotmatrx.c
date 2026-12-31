/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS Druckmodul DOTMATRX.PDR (Druck-DDI 1.1, include/pdi.h):
 * Nadeldrucker.
 *
 * Geraet 0 "AT-DOS Epson 24 Nadeln": ESC/P der LQ-Reihe, ESC * 39
 *          (180 x 180) bzw. ESC * 38 (90 dpi, jede Zeile zwei Nadeln).
 * Geraet 1 "AT-DOS Epson 9 Nadeln":  ESC/P der FX-Reihe (ab FX-80).
 * Geraet 2 "AT-DOS IBM 24 Nadeln":   Proprinter X24/XL24, ESC [ g.
 * Geraet 3 "AT-DOS IBM 9 Nadeln":    Proprinter, Grafikdrucker.
 *
 * Neun Nadeln stehen 1/72 Zoll auseinander, das Papier laesst sich um
 * 1/216 Zoll schieben. Feiner als 72 dpi geht also nur in mehreren
 * Durchgaengen: 144 dpi in zweien, 216 dpi in dreien, jeder druckt jede
 * zweite bzw. dritte Zeile. Waagerecht kennen diese Drucker 60, 120 und
 * 240 Punkte je Zoll; jeder Punkt der Seite kommt auf die naechste Spalte
 * dieses Rasters (Fehler hoechstens 1/480 Zoll, ein Nadelpunkt ist 1/72
 * Zoll breit). ESC L und ESC Z verstehen alle Neunnadler beider Sprachen.
 *
 * Farbe (nur Epson, WIN.INI Color=1 bzw. dmColor): Farbband mit ESC r,
 * hell zuerst (Gelb, Magenta, Cyan, Schwarz), damit das dunkle Band das
 * helle nicht verschmutzt; Schwarz ist, was in allen drei Ebenen steht.
 *
 * Gemessen wird die Seite ab der Blattkante (oy), waagerecht ab der
 * Grundstellung des Kopfes - die liegt beim Traktorpapier von selbst etwa
 * 1/4 Zoll neben dem Rand. Querseiten dreht die GUI (PDC_PORTRAIT), der
 * Kopf kommt nur 8 Zoll weit.
 *
 * Quellen: Epson ESC/P Reference Manual; Befehle des Proprinters nach den
 * Programmierhandbuechern der Nachbauten (Compuprint SP40, 4247).
 */
#include "pdrlib.h"

#define ROWMAX  220             /* Byte je Zeile: 8 Zoll bei 216 dpi     */
#define BANDMAX 24              /* Zeilen je Streifen                    */
#define COLMAX  (1440U * 3 + 8) /* 24 Nadeln: 8 Zoll * 180 * 3 Byte      */

/* Papiervorschub der Drucker: 24 Nadeln 1/180, 9 Nadeln 1/216 Zoll */
#define IBM(d)  ((d) >= 2)
#define P24(d)  (!((d) & 1))

struct work {
    WORD y;                     /* naechste Zeile der Seite              */
    WORD y0;                    /* erste Zeile des Streifens             */
    WORD paper;                 /* Blattlaenge, die der Drucker kennt    */
    WORD pos;                   /* Papier: Vorschub seit der Blattkante  */
    BYTE nr;                    /* Zeilen im Streifen                    */
    BYTE band;                  /* Zeilen je Streifen                    */
    BYTE step;                  /* Durchgaenge (9 Nadeln)                */
    BYTE dbl;                   /* jede Zeile zwei Nadeln (90 dpi)       */
    BYTE planes;
    BYTE num, den;              /* Punkt -> Spalte                       */
    BYTE mode;                  /* Grafikart (ESC *, ESC [ g) bzw. L/Z   */
    BYTE bpc;                   /* Byte je Spalte                        */
    BYTE color;                 /* eingelegte Farbe (ESC r)              */
    /* Ausgabe eines Streifens, ueber mehrere Aufrufe (PDI_MORE) */
    BYTE busy, more;            /* laeuft; letzter Aufruf blieb stehen   */
    BYTE pass, ink;             /* Durchgang, Farbe                      */
    BYTE have;                  /* col[] gefuellt                        */
    WORD ri;                    /* PDI_ROWS: Zeilen schon uebernommen    */
    WORD bpr;
    WORD at, ncol;              /* naechste, letzte Spalte + 1           */
    BYTE col[COLMAX];
    BYTE buf[3][BANDMAX * ROWMAX];  /* zuletzt: einfarbig nur buf[0]     */
};
#define WORK1   (sizeof(struct work) - 2U * BANDMAX * ROWMAX)

static void pb(RQ r, BYTE v)
{
    if (!r->outmax || r->outn >= r->outmax) {
        r->outmax = 0;
        return;
    }
    r->out[r->outn++] = v;
}
static void esc(RQ r, char c)
{
    pb(r, 27);
    pb(r, (BYTE)c);
}

static short info(RQ r)
{
    struct pdi_info i;
    WORD n = sizeof(i), d = r->dev;
    if (d > 3)
        return PDI_ERR_PARM;
    p_zero(&i, sizeof(i));
    i.version = PDI_VERSION;
    i.size = sizeof(i);
    i.ndev = 4;
    i.work = IBM(d) ? WORK1 : sizeof(struct work);
    i.caps = PDC_PORTRAIT | PDC_FANFOLD | (IBM(d) ? 0 : PDC_COLOROPT);
    if (P24(d)) {
        i.dpi = i.defdpi = i.res[0] = 180;
        i.res[1] = 90;
    } else {
        i.dpi = i.res[0] = 216;
        i.defdpi = i.res[1] = 144;
        i.res[2] = 72;
    }
    p_cpy(i.name, d == 0 ? "AT-DOS Epson 24 Nadeln" : d == 1 ? "AT-DOS Epson 9 Nadeln" :
                  d == 2 ? "AT-DOS IBM 24 Nadeln" : "AT-DOS IBM 9 Nadeln", sizeof(i.name));
    p_cpy(i.tech, IBM(d) ? "IBM Proprinter" : "ESC/P", sizeof(i.tech));
    if (n > r->outmax)
        n = r->outmax;
    if (n < 4)
        return PDI_ERR_PARM;
    p_copy(r->out, (const BYTE __far *)&i, n);
    r->outn = n;
    return PDI_OK;
}

/* Blattlaenge, auch zwischen den Seiten (ResetDC) */
static void form_len(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    w->paper = j->paper;
    if (j->paper == 9) {        /* A4 hat keine ganzen Zoll: 11,69 Zoll  */
        esc(r, '3');            /* 81 * 26/180 bzw. 101 * 25/216         */
        pb(r, (BYTE)(P24(r->dev) ? 26 : 25));
        esc(r, 'C');
        pb(r, (BYTE)(P24(r->dev) ? 81 : 101));
    } else {
        esc(r, 'C');
        pb(r, 0);
        pb(r, (BYTE)(j->paper == 40 ? 12 : 11));
    }
}
/* Kopf des Auftrags: Grundstellung, Masseinheit, Blattlaenge */
static void job_head(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    if (!IBM(r->dev))
        esc(r, '@');
    else if (P24(r->dev)) {     /* ESC J und ESC 3 in 1/180 statt 1/216  */
        esc(r, '[');
        pb(r, '\\');
        pb(r, 4); pb(r, 0); pb(r, 0); pb(r, 0); pb(r, 0); pb(r, 180);
    }
    form_len(r, w, j);
    esc(r, 'O');                /* nicht ueber den Falz springen         */
}
static void job_tail(RQ r)
{
    if (!IBM(r->dev)) {
        esc(r, '@');
        return;
    }
    if (P24(r->dev)) {
        esc(r, '[');
        pb(r, '\\');
        pb(r, 4); pb(r, 0); pb(r, 0); pb(r, 0); pb(r, 0); pb(r, 216);
    }
    esc(r, 'A');                /* wieder 6 Zeilen je Zoll               */
    pb(r, 12);
    esc(r, '2');
}

/* Zeile der Seite -> Papiervorschub in Einheiten des Druckers */
static WORD vpos(const struct pdi_job __far *j, WORD y)
{
    y += j->oy;                                 /* hoechstens 2600       */
    switch (j->dpi) {
    case 90:  return y * 2;
    case 72:  return y * 3;
    case 144: return y + (y >> 1);
    }
    return y;                                   /* 180, 216              */
}

static short page_head(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    WORD d = r->dev;
    if (w->paper != j->paper)
        form_len(r, w, j);
    w->y = w->pos = 0;
    w->nr = w->busy = w->more = 0;
    w->step = w->num = w->den = 1;
    w->dbl = 0;
    w->planes = (BYTE)(j->color && !IBM(d) ? 3 : 1);
    if (P24(d)) {
        w->bpc = 3;
        w->band = 24;
        if (j->dpi == 180)
            w->mode = (BYTE)(IBM(d) ? 11 : 39);
        else if (j->dpi == 90) {
            w->band = 12;
            w->dbl = 1;
            w->mode = (BYTE)(IBM(d) ? 9 : 38);  /* 120 bzw. 90 Spalten   */
            if (IBM(d)) {
                w->num = 4;
                w->den = 3;
            }
        } else
            return PDI_ERR_PARM;
    } else {
        w->bpc = 1;
        w->mode = 'Z';                          /* 240 Spalten je Zoll   */
        if (j->dpi == 216) {
            w->step = 3;
            w->num = 10;
            w->den = 9;
        } else if (j->dpi == 144) {
            w->step = 2;
            w->num = 5;
            w->den = 3;
        } else if (j->dpi == 72) {
            w->mode = 'L';                      /* 120                   */
            w->num = 5;
            w->den = 3;
        } else
            return PDI_ERR_PARM;
        w->band = (BYTE)(8 * w->step);
    }
    return PDI_OK;
}

/* Spalten eines Durchgangs in einer Farbe nach col[]; ncol = 0: leer.
   Farbe 0 Gelb, 1 Magenta, 2 Cyan, 3 Schwarz (einfarbig nur 3) */
static void cols(struct work __far *w)
{
    WORD i, k, x, c, row, pin = 0;
    const BYTE __far *s;
    BYTE v, m, pm;
    p_zero(w->col, COLMAX);
    w->ncol = w->at = 0;
    w->have = 1;
    for (row = w->pass; row < w->nr; row += w->step, pin += 1 + w->dbl) {
        s = w->buf[0] + row * ROWMAX;
        pm = (BYTE)(0x80 >> (pin & 7));
        if (w->dbl)
            pm |= pm >> 1;
        for (i = 0; i < w->bpr; i++) {
            v = s[i];
            if (w->planes == 3) {               /* 0 = C, 1 = M, 2 = Y   */
                BYTE cc = v, mm = w->buf[1][row * ROWMAX + i],
                     yy = w->buf[2][row * ROWMAX + i];
                v = (BYTE)(cc & mm & yy);
                if (w->ink != 3)
                    v = (BYTE)((w->ink == 0 ? yy : w->ink == 1 ? mm : cc) & ~v);
            }
            if (!v)
                continue;
            x = i << 3;
            for (m = 0x80; m; m >>= 1, x++) {
                if (!(v & m))
                    continue;
                c = w->den == 1 ? x : (x * w->num + (w->den >> 1)) / w->den;
                k = w->bpc == 1 ? c : 3 * c + (pin >> 3);
                if (k >= COLMAX)
                    continue;
                w->col[k] |= pm;
                if (c >= w->ncol)
                    w->ncol = c + 1;
            }
        }
    }
}

/* Papier bis Einheit v schieben */
static void feed(RQ r, struct work __far *w, WORD v)
{
    while (w->pos < v) {
        WORD k = v - w->pos;
        if (k > 255)
            k = 255;
        esc(r, 'J');
        pb(r, (BYTE)k);
        w->pos += k;
    }
}

/* Streifen ausgeben, soweit der Puffer reicht -> 1 = fertig */
static int pump(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    WORD n, k;
    for (; w->pass < w->step; w->pass++) {
        for (; w->ink < 4; w->ink++, w->have = 0) {
            if (!w->have)
                cols(w);
            if (!w->ncol)
                continue;
            while (w->at < w->ncol) {
                if (r->outmax - r->outn < 256)  /* reicht fuer Vorschub  */
                    return 0;                   /* und Kopf bei weitem   */
                if (!w->at) {
                    feed(r, w, vpos(j, w->y0 + w->pass));
                    if (w->planes == 3 && w->color != w->ink) {
                        esc(r, 'r');            /* 4 Gelb, 1 Magenta, 2 Cyan, 0 */
                        pb(r, (BYTE)(w->ink == 0 ? 4 : w->ink == 3 ? 0 : w->ink));
                        w->color = w->ink;
                    }
                }
                n = (r->outmax - r->outn - 32) / w->bpc;
                if (n > w->ncol - w->at)
                    n = w->ncol - w->at;
                k = n;
                if (w->bpc == 1)
                    esc(r, w->mode);            /* ESC L / ESC Z         */
                else if (IBM(r->dev)) {         /* Zahl der Byte + 1     */
                    esc(r, '[');
                    pb(r, 'g');
                    k = 3 * n + 1;
                } else {
                    esc(r, '*');
                    pb(r, w->mode);
                }
                pb(r, (BYTE)k);
                pb(r, (BYTE)(k >> 8));
                if (w->bpc == 3 && IBM(r->dev))
                    pb(r, w->mode);
                put(r, w->col + w->at * w->bpc, n * w->bpc);
                w->at += n;                     /* der naechste Teil     */
            }                                   /* schliesst rechts an   */
            pb(r, '\r');
        }
        w->ink = (BYTE)(w->planes == 3 ? 0 : 3);
    }
    w->busy = w->nr = 0;
    return 1;
}
static void band_go(struct work __far *w)
{
    w->busy = 1;
    w->pass = w->have = 0;
    w->ink = (BYTE)(w->planes == 3 ? 0 : 3);
}

/* Zeile uebernehmen; leere Zeilen vor einem Streifen nur zaehlen */
static void row_in(RQ r, struct work __far *w, WORD i)
{
    WORD k, pl, o = i * r->bpr;
    if (!w->nr) {
        for (pl = 0; pl < w->planes; pl++) {
            for (k = 0; k < r->bpr && !r->row[pl][o + k]; k++)
                ;
            if (k < r->bpr)
                break;
        }
        if (pl == w->planes) {
            w->y++;
            return;
        }
        w->y0 = w->y;
    }
    for (pl = 0; pl < w->planes; pl++)
        p_copy(w->buf[pl] + w->nr * ROWMAX, r->row[pl] + o, r->bpr);
    w->bpr = r->bpr;
    w->y++;
    if (++w->nr == w->band)
        band_go(w);
}

PDIENTRY_DECL
{
    struct work __far *w = (struct work __far *)r->work;
    const struct pdi_job __far *j = r->job;
    short e;
    if (r->cmd == PDI_INFO)
        return info(r);
    r->outn = 0;
    switch (r->cmd) {
    case PDI_START:
        w->color = 3;                           /* Schwarz               */
        job_head(r, w, j);
        break;
    case PDI_PAGE:
        if ((e = page_head(r, w, j)) != PDI_OK)
            return e;
        break;
    case PDI_ROWS:
        if (r->bpr > ROWMAX || r->planes != w->planes)
            return PDI_ERR_PARM;
        if (!w->more)
            w->ri = 0;
        for (;;) {
            if (w->busy && !pump(r, w, j)) {
                w->more = 1;
                return PDI_MORE;
            }
            if (w->ri >= r->n)
                break;
            row_in(r, w, w->ri++);
        }
        w->more = 0;
        break;
    case PDI_ENDPAGE:
        if (w->nr && !w->busy)
            band_go(w);
        if (w->busy && !pump(r, w, j))
            return PDI_MORE;
        pb(r, '\f');
        break;
    case PDI_END:
        job_tail(r);
        break;
    case PDI_ABORT:
        break;
    case PDI_ESCAPE:
        if (r->esc != 19)                       /* PASSTHROUGH           */
            return PDI_ERR_CMD;
        r->rc = PDIR_RAW;
        break;
    default:
        return PDI_ERR_CMD;
    }
    return r->outmax ? PDI_OK : PDI_ERR_SPACE;
}

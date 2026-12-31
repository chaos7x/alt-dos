/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS Druckmodul PS.PDR (Druck-DDI 1.0, include/pdi.h): PostScript.
 *
 * Geraet 0 "AT-DOS PostScript-Drucker": PostScript Level 2 (DSC 3.0),
 * die Seite als Bild - einfarbig als imagemask, farbig (WIN.INI Color=1
 * bzw. dmColor) als DeviceRGB-Bild mit 1 Bit je Kanal; Daten
 * RunLengthDecode (= PackBits) unter ASCII85. PASSTHROUGH,
 * POSTSCRIPT_DATA und POSTSCRIPT_PASSTHROUGH gehen roh in die Seite, im
 * Koordinatensystem wie bei PSCRIPT.DRV (Geraetepunkte, oben links, y nach
 * unten). An LPT/COM endet der Auftrag mit Strg+D.
 *
 * Bis 17.12.2026 stand das in gui/print.c (ps_head, ps_page, ps_trail);
 * die Ausgabe ist Byte fuer Byte dieselbe.
 */
#include "pdrlib.h"

struct work {
    WORD  npage;
    WORD  paper, copies;        /* zuletzt mit setpagedevice             */
    BYTE  pgh;                  /* Seitenkopf schon geschrieben          */
    BYTE  a85n, a85c;           /* ASCII85: Bytes in a85b, Zeichen in der Zeile */
    BYTE  a85b[4];
    BYTE  init;
    DWORD spr[256];             /* Bit k eines Bytes an Stelle 3k (RGB)  */
    BYTE  crow[3 * PDI_BPRMAX];
    BYTE  cpk[3 * PDI_BPRMAX + 3 * PDI_BPRMAX / 128 + 8];
};

static void pnum(RQ r, WORD v)
{
    char t[8];
    numtxt(t, v);
    pstr(r, t);
    put(r, (const BYTE __far *)" ", 1);
}
/* Papier in Punkten (1/72 Zoll), hochkant */
static WORD ps_pw(const struct pdi_job __far *j) { return j->paper == 1 ? 612 : 595; }
static WORD ps_ph(const struct pdi_job __far *j) { return j->paper == 1 ? 792 : 842; }

/* ASCII85: 4 Byte -> 5 Zeichen, 0 -> z, Zeilen bis 75 Zeichen. Teilen
   durch 85 Byte fuer Byte (kein 32-Bit-Teilen ohne Laufzeitbibliothek) */
static void a85_tuple(RQ r, struct work __far *w, WORD n)
{
    BYTE b[4];
    char c[5];
    short i, k;
    for (k = 0; k < 4; k++)
        b[k] = w->a85b[k];
    if (n == 4 && !b[0] && !b[1] && !b[2] && !b[3]) {
        put(r, (const BYTE __far *)"z", 1);
        w->a85c++;
    } else {
        for (i = 4; i >= 0; i--) {
            WORD rest = 0;
            for (k = 0; k < 4; k++) {
                WORD v = (rest << 8) | b[k];
                b[k] = (BYTE)(v / 85);
                rest = v % 85;
            }
            c[i] = (char)('!' + rest);
        }
        put(r, (const BYTE __far *)c, n + 1);
        w->a85c += n + 1;
    }
    if (w->a85c >= 75) {
        put(r, (const BYTE __far *)"\n", 1);
        w->a85c = 0;
    }
}
static void a85(RQ r, struct work __far *w, const BYTE __far *s, WORD n)
{
    while (n--) {
        w->a85b[w->a85n++] = *s++;
        if (w->a85n == 4) {
            a85_tuple(r, w, 4);
            w->a85n = 0;
        }
    }
}
static void a85_end(RQ r, struct work __far *w)
{
    BYTE eod = 128;                             /* Ende RunLengthDecode  */
    a85(r, w, (const BYTE __far *)&eod, 1);
    if (w->a85n) {
        WORD k = w->a85n;
        while (w->a85n < 4)
            w->a85b[w->a85n++] = 0;
        a85_tuple(r, w, k);
    }
    w->a85n = 0;
    pstr(r, "~>\n");
    w->a85c = 0;
}

static void ps_dev(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    w->paper = j->paper;
    w->copies = j->copies;
    pstr(r, "[{ << /PageSize [");
    pnum(r, ps_pw(j));
    pnum(r, ps_ph(j));
    pstr(r, "] /NumCopies ");
    pnum(r, j->copies);
    pstr(r, ">> setpagedevice } stopped cleartomark\n");
}
/* Kopf des Auftrags (DSC 3.0) */
static void ps_head(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    WORD i;
    pstr(r, "%!PS-Adobe-3.0\n%%Creator: AT-DOS ATPCL\n%%Title: ");
    if (!j->title[0])
        pstr(r, "Dokument");
    for (i = 0; i < sizeof(j->title) && j->title[i]; i++) {  /* Clean7Bit */
        char c = j->title[i];
        if ((BYTE)c < 32 || (BYTE)c > 126)
            c = '?';
        put(r, (const BYTE __far *)&c, 1);
    }
    pstr(r, "\n%%LanguageLevel: 2\n%%DocumentData: Clean7Bit\n%%Pages: (atend)\n%%BoundingBox: 0 0 ");
    pnum(r, ps_pw(j));
    pnum(r, ps_ph(j));
    pstr(r, "\n%%Orientation: ");
    pstr(r, j->orient == 2 ? "Landscape" : "Portrait");
    pstr(r, "\n%%EndComments\n%%BeginProlog\n%%EndProlog\n%%BeginSetup\n");
    ps_dev(r, w, j);
    pstr(r, "%%EndSetup\n");
}
/* Seitenkopf: Koordinaten wie das Geraet (Punkte der Seitenbitmap, oben
   links im bedruckbaren Bereich, y nach unten) - so liegen auch
   PASSTHROUGH-Daten der Programme wie unter PSCRIPT.DRV */
static void ps_pghead(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    if (w->pgh)
        return;
    w->pgh = 1;
    pstr(r, "%%Page: ");
    pnum(r, w->npage + 1);
    pnum(r, w->npage + 1);
    pstr(r, "\n%%BeginPageSetup\n");
    if (w->paper != j->paper || w->copies != j->copies)
        ps_dev(r, w, j);                        /* ResetDC zwischen den Seiten */
    pstr(r, "/ATpgsave save def\n");
    if (j->orient == 2)                         /* quer: x laengs nach oben */
        pstr(r, "[0 1 1 0 0 0] concat 72 ");
    else {
        pstr(r, "0 ");
        pnum(r, ps_ph(j));
        pstr(r, "translate 72 ");
    }
    pnum(r, j->dpi);
    pstr(r, j->orient == 2 ? "div dup scale\n" : "div dup neg scale\n");
    pnum(r, j->ox);
    pnum(r, j->oy);
    pstr(r, "translate\n%%EndPageSetup\n");
}
static void spr_init(struct work __far *w)
{
    WORD v, k;
    if (w->init)
        return;
    w->init = 1;
    for (v = 0; v < 256; v++) {
        DWORD x = 0, m = 0x800000UL;
        for (k = 0; k < 8; k++) {
            if (v & (0x80 >> k))
                x |= m;
            m >>= 3;
        }
        w->spr[v] = x;
    }
}
static void page_head(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    ps_pghead(r, w, j);
    if (j->color) {
        spr_init(w);
        pstr(r, "gsave /DeviceRGB setcolorspace ");
    } else
        pstr(r, "gsave 0 setgray ");
    pnum(r, j->w);
    pnum(r, j->h);
    pstr(r, "scale\n<< /ImageType 1 /Width ");
    pnum(r, j->w);
    pstr(r, "/Height ");
    pnum(r, j->h);
    pstr(r, j->color ? "/BitsPerComponent 1 /Decode [0 1 0 1 0 1]\n"
                     : "/BitsPerComponent 1 /Decode [0 1]\n");
    pstr(r, "/ImageMatrix [");
    pnum(r, j->w);
    pstr(r, "0 0 ");
    pnum(r, j->h);
    pstr(r, "0 0] /DataSource currentfile /ASCII85Decode filter /RunLengthDecode filter\n>> ");
    pstr(r, j->color ? "image\n" : "imagemask\n");
    w->a85n = w->a85c = 0;
}
/* eine Zeile: farbig drei Ebenen (1 = Farbe) -> RGB mit 1 Bit je Kanal;
   einfarbig 1 = schwarz -> imagemask malt die Nullen */
static void row_out(RQ r, struct work __far *w, const BYTE __far *const __far *e,
                    WORD planes, WORD n, WORD wd)
{
    WORD k;
    if (planes == 3) {
        WORD nb = (wd * 3 + 7) >> 3;              /* wd <= 4096 */
        for (k = 0; k < n; k++) {
            DWORD v = ~(w->spr[e[0][k]] | (w->spr[e[1][k]] >> 1) | (w->spr[e[2][k]] >> 2));
            w->crow[3 * k] = (BYTE)(v >> 16);
            w->crow[3 * k + 1] = (BYTE)(v >> 8);
            w->crow[3 * k + 2] = (BYTE)v;
        }
        k = packbits(w->cpk, w->crow, nb);
    } else {
        for (k = 0; k < n; k++)
            w->crow[k] = (BYTE)~e[0][k];
        k = packbits(w->cpk, w->crow, n);
    }
    a85(r, w, w->cpk, k);
}
static void ps_trail(RQ r, struct work __far *w, const struct pdi_job __far *j)
{
    if (w->pgh) {                               /* nur PASSTHROUGH       */
        pstr(r, "ATpgsave restore showpage\n");
        w->pgh = 0;
        w->npage++;
    }
    pstr(r, "%%Trailer\n%%Pages: ");
    pnum(r, w->npage);
    pstr(r, "\n%%EOF\n");
    if (j->port)                                /* wie PSCRIPT.DRV       */
        put(r, (const BYTE __far *)"\x04", 1);
}

PDIENTRY_DECL
{
    struct work __far *w = (struct work __far *)r->work;
    const struct pdi_job __far *j = r->job;
    const BYTE __far *e[4];
    WORD i, k;
    if (r->cmd == PDI_INFO)
        return r->dev == 0 ? info_put(r, 1, sizeof(struct work),
                                      PDC_COLOROPT | PDC_PS | PDC_COPIES, 300,
                                      "AT-DOS PostScript-Drucker", "PostScript") :
               PDI_ERR_PARM;
    r->outn = 0;
    switch (r->cmd) {
    case PDI_START:
        w->npage = 0;
        w->pgh = 0;
        ps_head(r, w, j);
        break;
    case PDI_PAGE:
        page_head(r, w, j);
        break;
    case PDI_ROWS:
        if (r->bpr > PDI_BPRMAX || (r->planes != 1 && r->planes != 3) ||
            (r->planes == 3 && !w->init))
            return PDI_ERR_PARM;
        for (k = 0; k < r->planes; k++)
            e[k] = r->row[k];
        for (i = 0; i < r->n; i++) {
            row_out(r, w, e, r->planes, r->bpr, j->w);
            for (k = 0; k < r->planes; k++)
                e[k] += r->bpr;
        }
        break;
    case PDI_ENDPAGE:
        a85_end(r, w);
        pstr(r, "grestore\nATpgsave restore showpage\n");
        w->pgh = 0;
        w->npage++;
        break;
    case PDI_END:
        ps_trail(r, w, j);
        break;
    case PDI_ABORT:
        break;
    case PDI_ESCAPE:
        if (r->esc != 19 && r->esc != 37 && r->esc != 4115)
            return PDI_ERR_CMD;                 /* PASSTHROUGH, POSTSCRIPT_DATA/_PASSTHROUGH */
        ps_pghead(r, w, j);                     /* in die Seite          */
        r->rc = PDIR_RAW;
        break;
    default:
        return PDI_ERR_CMD;
    }
    return r->outmax ? PDI_OK : PDI_ERR_SPACE;
}

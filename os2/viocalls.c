/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * VIOCALLS.DLL der OS/2-1.x-Schicht (docs/OS2-1X.md, Stufe 1): Vio* von
 * OS/2 1.x ueber den logischen Bildschirmpuffer der Sitzung (FAPI
 * VioGetBuf/VioShowBuf, 160 Byte je Zeile) und VioWrtTTY. Eigener Code
 * nach der veroeffentlichten Schnittstelle (os2/ordinals.txt).
 * Bildschirmkoordinaten wie OS/2: Zeile 0 = erste Zeile, die das
 * Programm beschreiben darf (FAPI VioGetRows), 80 Spalten.
 */
#include "os2dll.h"

const char os2_mod[] = "VIOCALLS";

#define ERROR_VIO_MODE   355
#define ERROR_VIO_COL    357
#define ERROR_VIO_ROW    358

static SEL lvb;                         /* Puffer der Sitzung (Alias)      */
static unsigned rows;

/* Puffer holen (einmal je Prozess) -> 0 = keiner */
static unsigned char __far *buf(void)
{
    if (!lvb) {
        unsigned s = F(NKD_VIOGETBUF, 0, 0, 0);
        if (s >= NK_E_FIRST)
            return 0;
        lvb = s;
    }
    rows = F(NKD_VIOGETROWS, 0, 0, 0);
    if (!rows || rows > 50)
        rows = 25;
    return (unsigned char __far *)MK_FP(lvb, 0);
}

static void show(unsigned from, unsigned to)
{
    if (to >= rows)
        to = rows - 1;
    F(NKD_VIOSHOWBUF, from, to, 0);
}

/* Lage pruefen -> Offset im Puffer oder FFFFh */
static unsigned at(unsigned row, unsigned col, USHORT __far *err)
{
    if (!buf()) {
        *err = ERROR_VIO_MODE;
        return 0xFFFF;
    }
    if (row >= rows) {
        *err = ERROR_VIO_ROW;
        return 0xFFFF;
    }
    if (col >= 80) {
        *err = ERROR_VIO_COL;
        return 0xFFFF;
    }
    return row * 160 + col * 2;
}

/* n Zellen ab (row, col) schreiben; was: 1 Zeichen, 2 Attribut, 3 beides.
   Quelle s (Schritt step) bzw. wiederholt (rep). Ende am Bildschirmende */
static USHORT put(unsigned row, unsigned col, const unsigned char __far *s,
                  unsigned n, int what, int rep)
{
    USHORT err = 0;
    unsigned o = at(row, col, &err), end, i;
    unsigned char __far *b = (unsigned char __far *)MK_FP(lvb, 0);
    if (o == 0xFFFF)
        return err;
    end = rows * 160;
    for (i = 0; i < n && o < end; i++, o += 2) {
        const unsigned char __far *c = rep ? s : s + i * (what == 3 ? 2 : 1);
        if (what == 3) {
            b[o] = c[0];
            b[o + 1] = c[1];
        } else if (what == 1)
            b[o] = c[0];
        else
            b[o + 1] = c[0];
    }
    if (i)
        show(row, (o - 2) / 160);
    return NO_ERROR;
}

USHORT API VIOWRTTTY(PSZ s, USHORT n, USHORT h)
{
    unsigned off = FP_OFF(s), k;
    (void)h;
    while (n) {                         /* FAPI nimmt bis 7FFFh            */
        k = n > 0x4000 ? 0x4000 : n;
        fx(NKD_VIOWRTTTY, FP_SEG(s), off, k, 0);
        off += k;
        n -= k;
    }
    return NO_ERROR;
}

USHORT API VIOWRTCHARSTR(PSZ s, USHORT n, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return put(row, col, (const unsigned char __far *)s, n, 1, 0);
}

USHORT API VIOWRTCELLSTR(PSZ s, USHORT n, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return put(row, col, (const unsigned char __far *)s, n / 2, 3, 0);
}

USHORT API VIOWRTCHARSTRATT(PSZ s, USHORT n, USHORT row, USHORT col,
                            PBYTE attr, USHORT h)
{
    USHORT r;
    (void)h;
    r = put(row, col, (const unsigned char __far *)s, n, 1, 0);
    return r ? r : put(row, col, attr, n, 2, 1);
}

USHORT API VIOWRTNCHAR(PBYTE c, USHORT n, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return put(row, col, c, n, 1, 1);
}

USHORT API VIOWRTNATTR(PBYTE a, USHORT n, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return put(row, col, a, n, 2, 1);
}

USHORT API VIOWRTNCELL(PBYTE c, USHORT n, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return put(row, col, c, n, 3, 1);
}

/* Lesen: Zellen bzw. Zeichen ab (row, col), *pcb Bytes */
static USHORT rd(PBYTE d, PUSHORT pcb, unsigned row, unsigned col, int cells)
{
    USHORT err = 0;
    unsigned o = at(row, col, &err), end, i;
    unsigned char __far *b = (unsigned char __far *)MK_FP(lvb, 0);
    if (o == 0xFFFF)
        return err;
    end = rows * 160;
    for (i = 0; i < *pcb && o < end; o += 2) {
        d[i++] = b[o];
        if (cells && i < *pcb)
            d[i++] = b[o + 1];
    }
    *pcb = i;
    return NO_ERROR;
}

USHORT API VIOREADCELLSTR(PBYTE d, PUSHORT pcb, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return rd(d, pcb, row, col, 1);
}

USHORT API VIOREADCHARSTR(PBYTE d, PUSHORT pcb, USHORT row, USHORT col, USHORT h)
{
    (void)h;
    return rd(d, pcb, row, col, 0);
}

/* Rollen im Rechteck top..bot, left..right um n (FFFFh/zu gross =
   leeren) in Richtung dir: 0 hoch, 1 runter, 2 links, 3 rechts */
static USHORT scroll(unsigned top, unsigned left, unsigned bot, unsigned right,
                     unsigned n, PBYTE cell, int dir)
{
    unsigned char __far *b;
    unsigned r, c, w, hgt;
    if (!(b = buf()))
        return ERROR_VIO_MODE;
    if (bot >= rows)
        bot = rows - 1;
    if (right >= 80)
        right = 79;
    if (top > bot || left > right)
        return NO_ERROR;
    if (!n)
        return NO_ERROR;
    hgt = bot - top + 1;
    w = right - left + 1;
    if (dir < 2 && n > hgt)
        n = hgt;
    if (dir >= 2 && n > w)
        n = w;
    for (r = 0; r < hgt; r++)
        for (c = 0; c < w; c++) {
            unsigned rr = dir == 1 ? bot - r : top + r;
            unsigned cc = dir == 3 ? right - c : left + c;
            unsigned d = rr * 160 + cc * 2, sr = rr, sc = cc, in;
            if (dir == 0) { sr = rr + n; in = sr <= bot; }
            else if (dir == 1) { sr = rr - n; in = rr >= top + n; }
            else if (dir == 2) { sc = cc + n; in = sc <= right; }
            else { sc = cc - n; in = cc >= left + n; }
            if (in) {
                unsigned s = sr * 160 + sc * 2;
                b[d] = b[s];
                b[d + 1] = b[s + 1];
            } else {
                b[d] = cell[0];
                b[d + 1] = cell[1];
            }
        }
    show(top, bot);
    return NO_ERROR;
}

USHORT API VIOSCROLLUP(USHORT t, USHORT l, USHORT b, USHORT r, USHORT n,
                       PBYTE cell, USHORT h)
{
    (void)h;
    return scroll(t, l, b, r, n, cell, 0);
}

USHORT API VIOSCROLLDN(USHORT t, USHORT l, USHORT b, USHORT r, USHORT n,
                       PBYTE cell, USHORT h)
{
    (void)h;
    return scroll(t, l, b, r, n, cell, 1);
}

USHORT API VIOSCROLLLF(USHORT t, USHORT l, USHORT b, USHORT r, USHORT n,
                       PBYTE cell, USHORT h)
{
    (void)h;
    return scroll(t, l, b, r, n, cell, 2);
}

USHORT API VIOSCROLLRT(USHORT t, USHORT l, USHORT b, USHORT r, USHORT n,
                       PBYTE cell, USHORT h)
{
    (void)h;
    return scroll(t, l, b, r, n, cell, 3);
}

/* ---- Cursor ----------------------------------------------------------- */

static unsigned char cur_off;           /* VioSetCurType attr = -1         */

USHORT API VIOGETCURPOS(PUSHORT row, PUSHORT col, USHORT h)
{
    unsigned p = F(NKD_VIOSETCURPOS, 0xFFFE, 0, 0);
    (void)h;
    *row = (p >> 8) & 0x7F;
    *col = p & 0xFF;
    return NO_ERROR;
}

USHORT API VIOSETCURPOS(USHORT row, USHORT col, USHORT h)
{
    USHORT err = 0;
    (void)h;
    if (at(row, col, &err) == 0xFFFF)
        return err;
    F(NKD_VIOSETCURPOS, (row << 8) | col, 0, 0);
    if (cur_off)                        /* Lage merken, Cursor bleibt aus  */
        F(NKD_VIOSETCURPOS, 0xFF00, 0, 0);
    return NO_ERROR;
}

/* VIOCURSORINFO: yStart, cEnd, cx, attr (-1 = unsichtbar) */
USHORT API VIOGETCURTYPE(PUSHORT ci, USHORT h)
{
    (void)h;
    ci[0] = 14;
    ci[1] = 15;
    ci[2] = 1;
    ci[3] = cur_off ? 0xFFFF : 0;
    return NO_ERROR;
}

USHORT API VIOSETCURTYPE(PUSHORT ci, USHORT h)
{
    unsigned p;
    (void)h;
    cur_off = ci[3] == 0xFFFF;
    p = F(NKD_VIOSETCURPOS, 0xFFFE, 0, 0) & 0x7FFF;
    F(NKD_VIOSETCURPOS, cur_off ? 0xFF00 : p, 0, 0);
    return NO_ERROR;
}

/* ---- Modus, Puffer ---------------------------------------------------- */

/* VIOMODEINFO: cb, fbType, color, col, row, hres, vres (bis 12 Byte) */
USHORT API VIOGETMODE(PBYTE m, USHORT h)
{
    static unsigned char mi[12];
    unsigned cb = *(PUSHORT)m, i;
    (void)h;
    buf();
    mi[2] = 1;                          /* VGMT_OTHER: Farbe, Text         */
    mi[3] = 4;                          /* 16 Farben                       */
    *(unsigned short *)(mi + 4) = 80;
    *(unsigned short *)(mi + 6) = rows;
    *(unsigned short *)(mi + 8) = 720;
    *(unsigned short *)(mi + 10) = rows == 43 ? 350 : 400;
    if (cb > 12)
        cb = 12;
    if (cb < 2)
        return ERROR_VIO_INVALID_PARMS;
    for (i = 2; i < cb; i++)
        m[i] = mi[i];
    *(PUSHORT)m = cb;
    return NO_ERROR;
}

/* Nur Textmodus mit 80 Spalten. Verlangt ein Programm 25, 43 oder 50 Zeilen
   (Programmer's WorkBench), bekommt es das Vollbild ohne Titel- und
   Statusleiste, mit zwei Zeilen weniger wieder das normale; am Ende des
   Programms stellt der Kernel beides selbst zurueck.                      */
static USHORT set_rows(unsigned r)
{
    static unsigned n0;                 /* Zeilenzahl beim ersten Wechsel  */
    unsigned n = F(NKD_VIOSETLINES, 0, 0, 0), want = r;
    if (r == rows)
        return NO_ERROR;
    if (!n0)
        n0 = n;
    if (r == n0 - 2)
        want = n0;
    else if (r != 25 && r != 43 && r != 50)
        return ERROR_VIO_MODE;
    if (want != n) {                    /* geht nur ausserhalb des Vollbilds */
        F(NKD_VIOSETMODE, VIOSM_KEEP, 0, 0);
        if (F(NKD_VIOSETLINES, want, 0, 0) != want) {
            if (rows == n)
                F(NKD_VIOSETMODE, VIOSM_KEEP | 1, 0, 0);
            return ERROR_VIO_MODE;      /* keine VGA                       */
        }
    }
    F(NKD_VIOSETMODE, VIOSM_KEEP | (r == want), 0, 0);
    return NO_ERROR;
}

USHORT API VIOSETMODE(PBYTE m, USHORT h)
{
    unsigned cb = *(PUSHORT)m;
    (void)h;
    buf();
    if (cb >= 3 && (m[2] & 2))          /* Grafik                          */
        return ERROR_VIO_MODE;
    if (cb >= 6 && *(PUSHORT)(m + 4) != 80)
        return ERROR_VIO_MODE;
    return cb >= 8 ? set_rows(*(PUSHORT)(m + 6)) : NO_ERROR;
}

/* Direkt in den Bildspeicher schreibt hier niemand; die Programme nehmen
   dann VioWrt* bzw. den logischen Puffer */
USHORT API VIOGETPHYSBUF(PVOID p, USHORT rsv)
{
    (void)p; (void)rsv;
    return ERROR_VIO_MODE;
}

USHORT API VIOGETBUF(PULONG p, PUSHORT cb, USHORT h)
{
    (void)h;
    if (!buf())
        return ERROR_VIO_MODE;
    *p = (unsigned long)lvb << 16;
    *cb = rows * 160;
    return NO_ERROR;
}

USHORT API VIOSHOWBUF(USHORT off, USHORT cb, USHORT h)
{
    (void)h;
    if (!buf() || !cb)
        return NO_ERROR;
    cb = off + cb - 1 < off ? 0xFFFF : off + cb - 1;        /* letztes Byte */
    show(off / 160, cb / 160);
    return NO_ERROR;
}

/* VIOCONFIGINFO: cb, adapter, display, cbMemory (bis 10 Byte) */
USHORT API VIOGETCONFIG(USHORT rsv, PUSHORT ci, USHORT h)
{
    unsigned cb = ci[0];
    (void)rsv; (void)h;
    if (cb >= 4)
        ci[1] = 3;                      /* DISPLAY_VGA                     */
    if (cb >= 6)
        ci[2] = 3;                      /* Farbmonitor 8513                */
    if (cb >= 10)
        *(PULONG)(ci + 3) = 262144UL;
    if (cb > 10)
        ci[0] = 10;
    return NO_ERROR;
}

USHORT API VIOGETANSI(PUSHORT on, USHORT h)
{
    (void)h;
    *on = F(NKD_VIOSETANSI, 2, 0, 0) != 0;      /* 2 = nur abfragen        */
    return NO_ERROR;
}

USHORT API VIOSETANSI(USHORT on, USHORT h)
{
    (void)h;
    F(NKD_VIOSETANSI, on ? 1 : 0, 0, 0);
    return NO_ERROR;
}

USHORT API VIOGETCP(USHORT rsv, PUSHORT cp, USHORT h)
{
    (void)rsv; (void)h;
    *cp = F(FAPI_CODEPAGE, 0, 0, 0);
    return NO_ERROR;
}

USHORT API VIOSETCP(USHORT rsv, USHORT cp, USHORT h)
{
    (void)rsv; (void)h;
    return F(FAPI_CODEPAGE, cp, 0, 0) ? 355 : NO_ERROR;
}

/* Bildschirm sperren: eine Sitzung gehoert dem Programm ohnehin */
USHORT API VIOSCRLOCK(USHORT wait, PBYTE st, USHORT h)
{
    (void)wait; (void)h;
    *st = 0;
    return NO_ERROR;
}

USHORT API VIOSCRUNLOCK(USHORT h)
{
    (void)h;
    return NO_ERROR;
}

/* VioGetState/VioSetState: Palette, Rand, Blinken - gelesen kommt die
   Vorgabe, Setzen wird angenommen, aendert aber nichts (Stufe 1) */
USHORT API VIOGETSTATE(PUSHORT st, USHORT h)
{
    static const UCHAR ega[16] = { 0, 1, 2, 3, 4, 5, 0x14, 7,
                                   0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F };
    unsigned i, k;
    (void)h;
    if (st[0] >= 8 && st[1] == 0)       /* VIOPALSTATE: ab iFirst          */
        for (i = 3, k = st[2]; i < st[0] / 2 && k < 16; i++, k++)
            st[i] = ega[k];
    if (st[0] >= 6 && st[1] == 1)       /* VIOOVERSCAN: schwarz            */
        st[2] = 0;
    if (st[0] >= 6 && st[1] == 2)       /* VIOINTENSITY: blinken           */
        st[2] = 0;
    return NO_ERROR;
}

USHORT API VIOSETSTATE(PUSHORT st, USHORT h)
{
    (void)st; (void)h;
    return NO_ERROR;
}

/* ---- Meldung ueber dem Bild, Umschalten -------------------------------- */

/* VioPopUp: Bild merken und loeschen, VioEndPopUp stellt es wieder her. Die
   Sitzung bleibt dieselbe (OS/2 nimmt eine eigene fuer alle Programme) */
static SEL psave;
static unsigned pcur, prow;            /* Cursor, Zeilen des gemerkten Bilds */

USHORT API VIOPOPUP(PUSHORT opt, USHORT h)
{
    unsigned i, s;
    unsigned char __far *b = buf();
    (void)opt; (void)h;
    if (!b)
        return ERROR_VIO_MODE;
    if (psave)
        return 406;                     /* ERROR_VIO_EXISTING_POPUP        */
    s = F(NK_ALLOCSEG, rows * 160, 0, 0);
    if (!s || s >= NK_E_FIRST)
        return ERROR_NOT_ENOUGH_MEMORY;
    psave = s;
    prow = rows;
    pcur = F(NKD_VIOSETCURPOS, 0xFFFE, 0, 0);
    for (i = 0; i < rows * 160; i++)
        ((PBYTE)MK_FP(psave, 0))[i] = b[i];
    for (i = 0; i < rows * 160; i += 2) {
        b[i] = ' ';
        b[i + 1] = 7;
    }
    show(0, rows - 1);
    F(NKD_VIOSETCURPOS, 0, 0, 0);
    return NO_ERROR;
}

USHORT API VIOENDPOPUP(USHORT h)
{
    unsigned i;
    unsigned char __far *b = buf();
    (void)h;
    if (!psave || !b)
        return 405;                     /* ERROR_VIO_NO_POPUP              */
    for (i = 0; i < rows * 160 && i < prow * 160; i++)  /* MODE dazwischen? */
        b[i] = ((PBYTE)MK_FP(psave, 0))[i];
    F(NK_FREESEG, psave, 0, 0);
    psave = 0;
    show(0, rows - 1);
    F(NKD_VIOSETCURPOS, pcur & 0x8000 ? 0xFF00 : pcur, 0, 0);
    return NO_ERROR;
}

/* Threads, die auf das Umschalten der Sitzung warten, um Grafik zu retten:
   das Bild rettet AT-DOS selbst, sie werden nie geweckt */
static USHORT never(void)
{
    while (F(NK_SLEEP, 30000, 0, 0) != NK_E_INTR)
        ;
    return ERROR_INTERRUPT;
}

USHORT API VIOSAVREDRAWWAIT(USHORT what, PUSHORT note, USHORT h)
{
    (void)what; (void)note; (void)h;
    return never();
}

USHORT API VIOMODEWAIT(USHORT what, PUSHORT note, USHORT rsv)
{
    (void)what; (void)note; (void)rsv;
    return never();
}

USHORT API VIOSAVREDRAWUNDO(USHORT own, USHORT kill, USHORT h)
{
    (void)own; (void)kill; (void)h;
    return NO_ERROR;
}

USHORT API VIOMODEUNDO(USHORT own, USHORT kill, USHORT rsv)
{
    (void)own; (void)kill; (void)rsv;
    return NO_ERROR;
}

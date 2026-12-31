/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SOL - Solitaer (Klondike) der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf nach dem Vorbild des Spiels von Windows 3.1: eine oder
 * drei Karten geben, Wertung Standard, Vegas oder keine, Zeit, Rueckseiten,
 * Rueckgaengig, Doppelklick legt auf die Ablage, rechte Taste legt alles ab,
 * was geht. Karten aus tools/mkcards.py (eigene Zeichnungen).
 *
 * Der Tisch entsteht im eigenen Speicher als Bild mit 4 Bit je Punkt (zwei
 * Segmente, 116 KB) und geht in Ausschnitten zur Oberflaeche. So kostet ein
 * Stapel einen Aufruf statt vieler, und nichts flackert beim Ziehen. Karten
 * liegen immer auf geraden Punkten: Kopieren geht byteweise.
 */
#include "fapi.h"
#include "util.h"
#include "atgui.h"
#include "../include/athelp.h"
#include "acc.h"
#include "../build/icons/cards.h"

#define CW     72                       /* Karte                          */
#define CH     96
#define CB     (CW / 2)                 /* Byte je Zeile                  */
#define SW     592                      /* Tisch                          */
#define SH     392
#define SB     (SW / 2)
#define SEGR   196                      /* Zeilen je Segment              */
#define STH    20                       /* Statuszeile                    */
#define TY     (8 + CH + 12)            /* Reihen                         */
#define GREEN  2

#define STOCK  0
#define WASTE  1
#define FOUND  2                        /* 4 Ablagen                      */
#define TABL   6                        /* 7 Reihen                       */
#define NPILE  13
#define DOWN   0x80                     /* verdeckt                       */

#define ID_DEAL 1
#define ID_UNDO 2
#define ID_BACK 3
#define ID_OPT  4
#define ID_EXIT 5
#define ID_RULE 6
#define ID_INFO 7

static struct state {
    BYTE c[NPILE][24], n[NPILE];
    BYTE shown;                         /* vom letzten Geben offen (1-3)  */
    BYTE pass;
    long score;
} st;
#define NUNDO 20
static struct state un[NUNDO];
static BYTE nun, uhead;

static HWND hmain;
static unsigned scene[2];              /* 7.x: Adressen                  */
static BYTE cimg[CH][CB];               /* zuletzt gezeichnete Karte      */
static BYTE cimg_c = 0xFF;
static BYTE tmp[8192];
static BYTE opt3 = 1, optscore, opttime = 1, optstat = 1, back;
static BYTE french;                     /* 1 = J Q K                      */
static WORD secs;
static BYTE running, won;

/* gezogene Karten */
static BYTE drag, dn, dc[13], dfrom, dmoved;
static BYTE dimg[13 * 17 + CH][CB];
static short dx, dy, dh, dox, doy;

static struct {
    struct {                            /* BITMAPINFOHEADER               */
        DWORD biSize;
        long biWidth, biHeight;
        unsigned short biPlanes, biBitCount;
        DWORD biCompression, biSizeImage;
        long biXPelsPerMeter, biYPelsPerMeter;
        DWORD biClrUsed, biClrImportant;
    } h;
    BYTE pal[16][4];
} bi;

/* ---- Bild ------------------------------------------------------------------ */
static BYTE __far *row(short y)
{
#ifdef FAPI32
    return (BYTE *)scene[y >= SEGR] + (y >= SEGR ? y - SEGR : y) * SB;
#else
    return (BYTE __far *)(((DWORD)scene[y >= SEGR] << 16) | (WORD)((WORD)(y >= SEGR ? y - SEGR : y) * SB));
#endif
}

static void bi_init(void)
{
    static const BYTE rgb[16][3] = {
        { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 }, { 0, 0, 128 }, { 128, 0, 128 },
        { 0, 128, 128 }, { 192, 192, 192 }, { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 },
        { 255, 255, 0 }, { 0, 0, 255 }, { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 } };
    WORD i;
    bi.h.biSize = sizeof(bi.h);
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 4;
    for (i = 0; i < 16; i++) {
        bi.pal[i][0] = rgb[i][2];
        bi.pal[i][1] = rgb[i][1];
        bi.pal[i][2] = rgb[i][0];
    }
}

/* Rechteck des Tischs (mit den gezogenen Karten darueber) zeigen */
static void show(HDC dc0, short x0, short y0, short x1, short y1)
{
    HDC dc = dc0 ? dc0 : GuiGetDC(hmain);
    short bw, h, k, y, i;
    x0 &= ~7;
    x1 = (x1 + 7) & ~7;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SW) x1 = SW;
    if (y1 > SH) y1 = SH;
    bw = (x1 - x0) / 2;
    if (bw > 0)
        for (y = y0; y < y1; y += h) {
            h = sizeof(tmp) / bw;
            if (h > y1 - y) h = y1 - y;
            for (k = 0; k < h; k++) {
                BYTE *d = tmp + (h - 1 - k) * bw;       /* DIB: unten zuerst */
                BYTE __far *s = row(y + k) + x0 / 2;
                short r = y + k - dy;
                for (i = 0; i < bw; i++)
                    d[i] = s[i];
                if (drag && r >= 0 && r < dh) {
                    BYTE *q = dimg[r];
                    short o = (dx - x0) / 2, e = r < dh - 1 - r ? r : dh - 1 - r;
                    for (i = 0; i < CB; i++) {
                        BYTE v = q[i];
                        if (o + i < 0 || o + i >= bw || (e == 0 && (i == 0 || i == CB - 1)))
                            continue;
                        if (e == 1 && i == 0) v = (d[o] & 0xF0) | (v & 15);
                        if (e == 1 && i == CB - 1) v = (d[o + i] & 15) | (v & 0xF0);
                        d[o + i] = v;
                    }
                }
            }
            bi.h.biWidth = x1 - x0;
            bi.h.biHeight = h;
            GuiSetDIBitsToDevice(dc, x0, y, x1 - x0, h, 0, 0, 0, h, tmp, (WORD)h * bw, &bi, sizeof(bi));
        }
    if (!dc0)
        GuiReleaseDC(hmain, dc);
}

static void px(short x, short y, BYTE c)
{
    BYTE *p = &cimg[y][x >> 1];
    *p = x & 1 ? (*p & 0xF0) | c : (*p & 15) | (c << 4);
}

/* 1-Bit-Zeichen, auf Wunsch um 180 Grad gedreht (Punktspiegelung der Karte) */
static void mono(const unsigned short *g, short w, short h, short x, short y, BYTE c, BYTE rot)
{
    short i, j;
    WORD v;
    for (j = 0; j < h; j++)
        for (v = g[j], i = 0; v && i < w; i++, v <<= 1)
            if (v & 0x8000) {
                if (rot)
                    px(CW - 1 - x - i, CH - 1 - y - j, c);
                else
                    px(x + i, y + j, c);
            }
}

static void card(BYTE c)
{
    /* Lage der Zeichen: Spalte 0-2, Zeile in 1/12 der Hoehe von oben; die
       untere Haelfte entsteht durch Drehen */
    static const BYTE pos[10][6] = {            /* Wert, je Haelfte: Spalte << 4 | Zeile */
        { 0 }, { 0x10 }, { 0x10 }, { 0x00, 0x20 }, { 0x00, 0x20 }, { 0x00, 0x20 },
        { 0x00, 0x20 }, { 0x00, 0x20, 0x13 }, { 0x00, 0x20, 0x04, 0x24 },
        { 0x00, 0x20, 0x04, 0x24, 0x12 } };
    static const BYTE cx[3] = { 14, 29, 44 };
    BYTE s, r, col;
    short i, j;
    if (c & DOWN)
        c = DOWN | back;
    if (c == cimg_c)
        return;
    cimg_c = c;
    for (j = 0; j < CH; j++)
        for (i = 0; i < CB; i++)
            cimg[j][i] = 0xFF;
    if (c & DOWN)
        for (j = 3; j < CH - 3; j++) {
            for (i = 2; i < CB - 2; i++)
                cimg[j][i] = backs[back][j & 15][i & 7];
            cimg[j][1] = 0xF0 | (backs[back][j & 15][1] & 15);
            cimg[j][CB - 2] = (backs[back][j & 15][(CB - 2) & 7] & 0xF0) | 15;
        }
    for (i = 2; i < CW - 2; i++) {              /* Rand, runde Ecken      */
        px(i, 0, 0);
        px(i, CH - 1, 0);
    }
    for (j = 2; j < CH - 2; j++) {
        px(0, j, 0);
        px(CW - 1, j, 0);
    }
    px(1, 1, 0); px(CW - 2, 1, 0); px(1, CH - 2, 0); px(CW - 2, CH - 2, 0);
    if (c & DOWN)
        return;
    s = c / 13;
    r = c % 13;
    col = s == 1 || s == 2 ? 9 : 0;
    for (i = 0; i < 2; i++) {
        mono(rank_gl[french && (r == 10 || r == 11) ? r + 3 : r], 9, 10, 3, 4, col, (BYTE)i);
        mono(pip_small[s], 9, 10, 3, 16, col, (BYTE)i);
    }
    if (r >= 10) {
        const BYTE *f = &figure[r - 10][0][0];
        for (j = 0; j < FIGH; j++)
            for (i = 0; i < FIGW; i++) {
                BYTE v = f[i >> 1];
                v = i & 1 ? v & 15 : v >> 4;
                px(13 + i, 11 + j, v);
                px(CW - 14 - i, CH - 12 - j, v);
                if (i == FIGW - 1)
                    f += FIGW / 2;
            }
        for (j = 10; j < CH - 10; j++) {
            px(12, j, 4);
            px(CW - 13, j, 4);
        }
        for (i = 12; i < CW - 12; i++) {
            px(i, 10, 4);
            px(i, CH - 11, 4);
        }
        mono(pip_small[s], 9, 10, 15, 13, col, 0);
        mono(pip_small[s], 9, 10, 15, 13, col, 1);
        return;
    }
    for (i = 0; i < 6 && (pos[r][i] || (i == 0 && r > 2)); i++) {
        BYTE p = pos[r][i];
        for (j = 0; j < 2; j++)
            mono(pip_big[s], 15, 16, cx[p >> 4], 9 + (p & 15) * 5, col, (BYTE)j);
    }
    if (r == 0 || r == 2 || r == 4 || r == 8)   /* As, 3, 5, 9: Mitte     */
        mono(pip_big[s], 15, 16, 29, 40, col, 0);
    if (r == 5 || r == 6 || r == 7) {
        mono(pip_big[s], 15, 16, 14, 40, col, 0);
        mono(pip_big[s], 15, 16, 44, 40, col, 0);
    }
    if (r == 6)
        mono(pip_big[s], 15, 16, 29, 24, col, 0);
}

/* cimg auf den Tisch, hoechstens h Zeilen */
static void put(short x, short y, short h)
{
    short j, i;
    x /= 2;
    if (x < 0 || x > SB - CB)
        return;
    for (j = 0; j < h && j < CH; j++) {
        BYTE __far *d;
        BYTE *s = cimg[j];
        short e = j < CH - 1 - j ? j : CH - 1 - j;
        if (y + j < 0 || y + j >= SH)
            continue;
        d = row(y + j) + x;
        if (e == 1) {
            d[0] = (d[0] & 0xF0) | (s[0] & 15);
            d[CB - 1] = (d[CB - 1] & 15) | (s[CB - 1] & 0xF0);
        }
        for (i = e < 2; i < CB - (e < 2); i++)
            d[i] = s[i];
    }
}

static void clear(short x, short y, short w, short h)
{
    short j, i;
    for (j = y; j < y + h && j < SH; j++) {
        BYTE __far *d = row(j) + x / 2;
        for (i = 0; i < w / 2; i++)
            d[i] = GREEN * 17;
    }
}

/* ---- Tisch ------------------------------------------------------------------ */
static short px_of(BYTE p)
{
    if (p < FOUND) return 10 + p * 82;
    if (p < TABL) return 10 + (p + 1) * 82;
    return 10 + (p - TABL) * 82;
}

/* Abstand der offenen Karten einer Reihe */
static short fan(BYTE p, BYTE extra)
{
    short i, d = 0, u = extra, a;
    for (i = 0; i < st.n[p]; i++)
        if (st.c[p][i] & DOWN) d++; else u++;
    a = u > 1 ? (SH - 6 - TY - CH - d * 4) / (u - 1) : 17;
    return a > 17 ? 17 : a;
}

static short card_y(BYTE p, short i)
{
    short k, y = TY, f = fan(p, 0);
    for (k = 0; k < i; k++)
        y += st.c[p][k] & DOWN ? 4 : f;
    return y;
}

/* von der Ablage neben dem Stapel sind die letzten offen aufgefaechert */
static short waste_x(short i)
{
    short a = st.n[WASTE] - st.shown;
    if (st.shown < 2 || i <= a)
        return px_of(WASTE);
    return px_of(WASTE) + (i - a) * 14;
}

static void empty(short x, short y, BYTE mark)
{
    short i, j;
    clear(x, y, CW, CH);
    for (j = 0; j < CH; j++)
        for (i = 0; i < CB; i++) {
            BYTE v = GREEN * 17;
            if (j == 0 || j == CH - 1) v = 0;
            else if (i == 0) v = GREEN;
            else if (i == CB - 1) v = GREEN << 4;
            cimg[j][i] = v;
        }
    cimg_c = 0xFF;
    if (mark) {                                 /* Kreis bzw. Kreuz       */
        short a, b;
        for (j = -17; j <= 17; j++)
            for (i = -17; i <= 17; i++) {
                a = i * i + j * j;
                b = i > j ? i - j : j - i;
                if (mark == 1 ? a >= 196 && a <= 289 : (b < 3 || (i + j < 3 && i + j > -3)) && a < 330)
                    px(CW / 2 + i, CH / 2 + j, mark == 1 ? 10 : 9);
            }
    }
    put(x, y, CH);
}

static BYTE can_recycle(void)
{
    return !(optscore == 1 && st.pass >= (opt3 ? 3 : 1));
}

static void pile(BYTE p, BYTE sh)
{
    short x = px_of(p), i, y, f, w = p == WASTE ? CW + 28 : CW, n = st.n[p];
    if (p < TABL) {
        clear(x, 8, w, CH);
        if (p == WASTE) {
            for (i = n > st.shown ? n - st.shown - (n > st.shown) : 0; i < n; i++) {
                card(st.c[p][i]);
                put(waste_x(i), 8, CH);
            }
        } else if (!n)
            empty(x, 8, p == STOCK ? (can_recycle() ? 1 : 2) : 0);
        else {
            card(st.c[p][n - 1]);
            put(x, 8, CH);
        }
        if (sh)
            show(0, x, 8, x + w, 8 + CH);
        return;
    }
    clear(x, TY, CW, SH - TY);
    if (!n)
        empty(x, TY, 0);
    f = fan(p, 0);
    for (i = 0, y = TY; i < n; i++) {
        short d = st.c[p][i] & DOWN ? 4 : f;
        card(st.c[p][i]);
        put(x, y, i + 1 < n ? d + 2 : CH);
        y += d;
    }
    if (sh)
        show(0, x, TY, x + CW, SH);
}

static void table(void)
{
    BYTE i;
    clear(0, 0, SW, SH);
    for (i = 0; i < NPILE; i++)
        pile(i, 0);
}

static void status(HDC dc0)
{
    static char t[80];
    RECT r;
    HDC dc;
    char *p = t;
    long v = st.score;
    if (!optstat)
        return;
    dc = dc0 ? dc0 : GuiGetDC(hmain);
    r.left = 0; r.top = SH; r.right = SW; r.bottom = SH + STH;
    GuiFillRect(dc, &r, GuiGetStockObject(LTGRAY_BRUSH));
    GuiSelectObjectB(dc, GuiGetStockObject(BLACK_PEN));
    GuiMoveTo(dc, 0, SH);
    GuiLineTo(dc, SW, SH);
    *p = 0;
    if (optscore < 2) {
        scopy(t, "Punkte: ", 20);
        p = t + slen(t);
        if (v < 0) {
            *p++ = '-';
            v = -v;
        }
        if (optscore == 1) *p++ = '$';
        if (v > 60000L) {                       /* Zeitbonus              */
            p = acc_num(p, (WORD)(v / 1000), 0);
            v %= 1000;
            *p++ = (char)('0' + (WORD)v / 100);
            v %= 100;
            p = acc_num(p, (WORD)v, 1);
        } else
            p = acc_num(p, (WORD)v, 0);
    }
    if (opttime) {
        scopy(p, p == t ? "Zeit: " : "   Zeit: ", 16);
        p += slen(p);
        p = acc_num(p, secs, 0);
    }
    GuiSetBkMode(dc, TRANSPARENT);
    r.right -= 8;
    GuiDrawTextB(dc, t, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (!dc0)
        GuiReleaseDC(hmain, dc);
}

/* ---- Regeln ------------------------------------------------------------------- */
static void scpy(struct state *d, const struct state *s)
{
    WORD i;
    for (i = 0; i < sizeof(*d); i++)
        ((BYTE *)d)[i] = ((const BYTE *)s)[i];
}

static void remember(void)
{
    scpy(&un[uhead], &st);
    uhead = (uhead + 1) % NUNDO;
    if (nun < NUNDO) nun++;
    running = 1;
}

static void undo(void)
{
    if (!nun || won || drag)
        return;
    nun--;
    uhead = (uhead + NUNDO - 1) % NUNDO;
    scpy(&st, &un[uhead]);
    table();
    show(0, 0, 0, SW, SH);
    status(0);
}

static void points(short std, short veg)
{
    if (optscore == 0) {
        st.score += std;
        if (st.score < 0) st.score = 0;
    } else if (optscore == 1)
        st.score += veg;
}

/* passt eine Folge ab Karte c (n Stueck) auf Stapel p? */
static BYTE fits(BYTE c, BYTE n, BYTE p)
{
    BYTE t = st.n[p] ? st.c[p][st.n[p] - 1] : 0xFF, s = c / 13, r = c % 13;
    if (p >= TABL) {
        if (t == 0xFF)
            return r == 12;
        if (t & DOWN)
            return 0;
        return t % 13 == r + 1 && ((t / 13 == 1 || t / 13 == 2) != (s == 1 || s == 2));
    }
    if (p < FOUND || n != 1)
        return 0;
    if (t == 0xFF)
        return r == 0;
    return t / 13 == s && t % 13 + 1 == r;
}

static void turn_top(BYTE p)
{
    if (p >= TABL && st.n[p] && (st.c[p][st.n[p] - 1] & DOWN)) {
        st.c[p][st.n[p] - 1] &= ~DOWN;
        points(5, 0);
    }
}

static void scored(BYTE from, BYTE to)
{
    if (to >= FOUND && to < TABL) {
        if (from < FOUND || from >= TABL) points(10, 5);
    } else if (from >= FOUND && from < TABL)
        points(-15, -5);
    else if (from == WASTE)
        points(5, 0);
}

static void party_start(void);
static void check_win(void)
{
    BYTE i;
    for (i = FOUND; i < TABL; i++)
        if (st.n[i] != 13)
            return;
    if (optscore == 0 && opttime && secs > 30)
        st.score += 700000L / secs;
    won = 1;
    running = 0;
    status(0);
    party_start();
}

/* oberste Karte von p auf eine Ablage */
static BYTE to_found(BYTE p, BYTE rem)
{
    BYTE c, i;
    if (!st.n[p] || won || (p >= FOUND && p < TABL) || p == STOCK)
        return 0;
    c = st.c[p][st.n[p] - 1];
    if (c & DOWN)
        return 0;
    for (i = FOUND; i < TABL; i++)
        if (fits(c, 1, i)) {
            if (rem) remember();
            st.n[p]--;
            if (p == WASTE && st.shown > 1) st.shown--;
            st.c[i][st.n[i]++] = c;
            scored(p, i);
            turn_top(p);
            pile(p, 1);
            pile(i, 1);
            status(0);
            return 1;
        }
    return 0;
}

static void all_found(void)
{
    BYTE p, any, first = 1;
    do {
        any = 0;
        for (p = WASTE; p < NPILE; p++)
            if (to_found(p, first)) {
                any = 1;
                first = 0;
            }
    } while (any);
    if (!first)
        check_win();
}

static void deal_stock(void)
{
    BYTE k;
    if (won)
        return;
    if (!st.n[STOCK]) {
        if (!st.n[WASTE] || !can_recycle())
            return;
        remember();
        while (st.n[WASTE])
            st.c[STOCK][st.n[STOCK]++] = st.c[WASTE][--st.n[WASTE]] | DOWN;
        st.shown = 0;
        if (st.pass < 250) st.pass++;
        if (!opt3) points(-100, 0);
        else if (st.pass > 3) points(-20, 0);
    } else {
        remember();
        st.shown = 0;
        for (k = 0; k < (opt3 ? 3 : 1) && st.n[STOCK]; k++) {
            st.c[WASTE][st.n[WASTE]++] = st.c[STOCK][--st.n[STOCK]] & ~DOWN;
            st.shown++;
        }
    }
    pile(STOCK, 1);
    pile(WASTE, 1);
    status(0);
}

/* Zufall: Vorrat des Kernels als Anfangswert (er gibt oft nur wenige Byte) */
static DWORD seed;

static WORD rnd(void)
{
    seed = seed * 69069UL + 1;
    return (WORD)(seed >> 16);
}

static void new_game(void)
{
    static BYTE d[52];
    static DWORD rn[4];
    static WORD dt[8];
    WORD i, j, k = 0;
    BYTE t, p;
    static BYTE vegas;                  /* st.score zaehlt nach Vegas    */
    long old = st.score;
    fapi_call(FAPI_RANDOM, (WORD)rn, sizeof(rn), 0);
    seed ^= rn[0] ^ rn[1] ^ rn[2] ^ rn[3];
    DosGetDateTime(dt);
    seed ^= *(DWORD *)dt ^ *(DWORD *)(dt + 2);
    rnd();
    for (i = 0; i < 52; i++)
        d[i] = (BYTE)i;
    for (i = 51; i > 0; i--) {
        j = rnd() % (i + 1);
        t = d[i]; d[i] = d[j]; d[j] = t;
    }
    for (i = 0; i < NPILE; i++)
        st.n[i] = 0;
    for (p = 0; p < 7; p++)
        for (i = 0; i <= p; i++)
            st.c[TABL + p][st.n[TABL + p]++] = d[k++] | (i < p ? DOWN : 0);
    while (k < 52)
        st.c[STOCK][st.n[STOCK]++] = d[k++] | DOWN;
#ifdef SOLTEST                          /* fast fertiges Spiel            */
    for (i = 0; i < NPILE; i++)
        st.n[i] = 0;
    for (i = 0; i < 52; i++)
        if (i % 13 == 12) st.c[TABL + i / 13][st.n[TABL + i / 13]++] = (BYTE)i;
        else st.c[FOUND + i / 13][st.n[FOUND + i / 13]++] = (BYTE)i;
#endif
    st.shown = 0;
    st.pass = 1;
    if (optscore != 1) st.score = 0;
    else if (!vegas) st.score = -52;    /* erstes Spiel nach Vegas       */
    else st.score = won || running ? old - 52 : old;    /* nicht gespielt: */
    vegas = optscore == 1;                              /* Einsatz gilt weiter */
    if (vegas && st.score < -30000L) st.score = -52;
    secs = 0;
    nun = 0;
    running = won = drag = 0;
    table();
    show(0, 0, 0, SW, SH);
    status(0);
}

/* ---- Ziehen --------------------------------------------------------------------- */
static short hit(short x, short y, short *idx)
{
    short p, i, x0;
    for (p = 0; p < NPILE; p++) {
        x0 = px_of((BYTE)p);
        if (p == WASTE && st.n[p])
            x0 = waste_x(st.n[p] - 1);
        if (x < x0 || x >= x0 + CW)
            continue;
        if (p < TABL) {
            if (y >= 8 && y < 8 + CH) {
                *idx = st.n[p] - 1;
                return p;
            }
            continue;
        }
        for (i = st.n[p] - 1; i >= 0; i--) {
            short y0 = card_y((BYTE)p, i);
            if (y >= y0 && y < y0 + CH) {
                *idx = i;
                return p;
            }
        }
    }
    return -1;
}

static void grab(short x, short y)
{
    short i, k, j, p = hit(x, y, &i), f, x0, y0;
    if (p < 0 || won)
        return;
    if (p == STOCK) {
        deal_stock();
        return;
    }
    if (i < 0 || (st.c[p][i] & DOWN))
        return;
    f = p >= TABL ? fan((BYTE)p, 0) : 0;
    x0 = p == WASTE ? waste_x(i) : px_of((BYTE)p);
    y0 = p >= TABL ? card_y((BYTE)p, i) : 8;
    dfrom = (BYTE)p;
    for (dn = 0, dh = 0; i + dn < st.n[p]; dn++) {
        dc[dn] = st.c[p][i + dn];
        card(dc[dn]);
        for (j = 0; j < CH; j++) {              /* Bild der Folge         */
            BYTE *d = dimg[dh + j], *s = cimg[j];
            short e = j < 2 ? j : 2;
            for (k = 0; k < CB; k++)
                if (!dn || e == 2 || (k && k < CB - 1))
                    d[k] = s[k];
        }
        dh += f;
    }
    dh += CH - f;
    st.n[p] -= dn;
    drag = 1;
    dmoved = 0;
    dx = x0;
    dy = y0;
    dox = x - x0;
    doy = y - y0;
    if (p == WASTE && st.shown > 1)
        st.shown--;
    else if (p == WASTE)
        st.shown = 0;
    pile((BYTE)p, 0);
    GuiSetCapture(hmain);
}

static void move(short x, short y)
{
    short ox = dx, oy = dy;
    x = (x - dox) & ~1;
    y -= doy;
    if (x < 0) x = 0;
    if (x > SW - CW) x = SW - CW;
    if (y < 0) y = 0;
    if (y > SH - 40) y = SH - 40;
    if (x == dx && y == dy)
        return;
    dx = x;
    dy = y;
    dmoved = 1;
    if (ox - dx > CW || dx - ox > CW || oy - dy > dh || dy - oy > dh) {
        show(0, ox, oy, ox + CW, oy + dh);      /* weit weg: zwei Teile   */
        show(0, dx, dy, dx + CW, dy + dh);
    } else
        show(0, ox < dx ? ox : dx, oy < dy ? oy : dy, (ox > dx ? ox : dx) + CW,
             (oy > dy ? oy : dy) + dh);
}

static void drop(BYTE cancel)
{
    BYTE p, best = dfrom, i;
    long a, amax = 0;
    short ox = dx, oy = dy, k;
    for (p = FOUND; p < NPILE && !cancel && dmoved; p++) {
        short x0 = px_of(p), y0 = p < TABL ? 8 : st.n[p] ? card_y(p, st.n[p] - 1) : TY;
        short w = CW - (dx > x0 ? dx - x0 : x0 - dx), h = CH - (dy > y0 ? dy - y0 : y0 - dy);
        if (p == dfrom || w <= 0 || h <= 0 || !fits(dc[0], dn, p))
            continue;
        a = (long)w * h;
        if (a > amax) {
            amax = a;
            best = p;
        }
    }
    k = st.shown;
    if (dfrom == WASTE) {                       /* Stand vor dem Griff    */
        if (st.shown || !opt3) k = st.shown + 1;
        else k = 1;
    }
    drag = 0;
    if (best != dfrom) {                        /* fuer Rueckgaengig kurz zurueck */
        BYTE sh = st.shown;
        for (i = 0; i < dn; i++)
            st.c[dfrom][st.n[dfrom]++] = dc[i];
        st.shown = (BYTE)k;
        remember();
        st.shown = sh;
        st.n[dfrom] -= dn;
        if (dfrom == WASTE && !st.shown && st.n[WASTE])
            st.shown = 1;
    } else if (dfrom == WASTE)
        st.shown = (BYTE)k;
    for (i = 0; i < dn; i++)
        st.c[best][st.n[best]++] = dc[i];
    if (best != dfrom) {
        scored(dfrom, best);
        turn_top(dfrom);
        pile(dfrom, 0);
    }
    pile(best, 0);
    show(0, ox, oy, ox + CW, oy + dh);
    pile(best, 1);
    if (best != dfrom) {
        pile(dfrom, 1);
        status(0);
        check_win();
    }
}

/* ---- Feier: die Karten springen von den Ablagen -------------------------------------- */
static short fx, fy, fvx, fvy;
static BYTE fcard, party;

static void party_next(void)
{
    BYTE p = FOUND + fcard % 4, r = 12 - fcard / 4;
    WORD r2;
    if (fcard >= 52) {
        party = 0;
        GuiKillTimer(hmain, 2);
        if (GuiMessageBox(hmain, "Gewonnen! Neues Spiel?", "Solit\xE4r\0\0", MB_YESNO | MB_ICONQUESTION) == IDYES)
            new_game();
        else {
            table();
            show(0, 0, 0, SW, SH);
        }
        return;
    }
    r2 = rnd();
    card(st.c[p][r]);
    fx = px_of(p);
    fy = 8;
    fvx = (short)(r2 % 13) * 2 - 14;
    if (fvx > -4 && fvx < 4) fvx = -6;
    fvy = -(short)(r2 >> 8 & 7);
    fcard++;
}

static void party_step(void)
{
    short ox = fx, oy = fy;
    fx += fvx;
    fy += fvy;
    fvy += 3;
    if (fy > SH - CH) {
        fy = SH - CH;
        fvy = -(fvy * 4 / 5);
    }
    if (fx < 0 || fx > SW - CW) {
        party_next();
        return;
    }
    put(fx, fy, CH);
    show(0, ox < fx ? ox : fx, oy < fy ? oy : fy, (ox > fx ? ox : fx) + CW, (oy > fy ? oy : fy) + CH);
}

static void party_start(void)
{
    fcard = 0;
    party = 1;
    party_next();
    GuiSetTimer(hmain, 2, 55);
}

static void party_stop(void)
{
    fcard = 52;
    party_next();
}

/* ---- Dialoge -------------------------------------------------------------------------- */
static BYTE tpl[900];

static long optproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiCheckDlgButton(h, 20 + opt3, 1);
        GuiCheckDlgButton(h, 30 + optscore, 1);
        GuiCheckDlgButton(h, 40, opttime);
        GuiCheckDlgButton(h, 41, optstat);
        return 1;
    }
    if (m == WM_CTLCOLOR)               /* grau wie die Kartenrueckseiten */
        return HIWORD(lp) == 4 ? GuiGetStockObject(LTGRAY_BRUSH) : acc_gray(wp, lp);
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        BYTE o3 = opt3, os = optscore, ot = opttime;
        if (wp == IDOK) {
            opt3 = GuiIsDlgButtonChecked(h, 21) != 0;
            optscore = GuiIsDlgButtonChecked(h, 31) ? 1 : GuiIsDlgButtonChecked(h, 32) ? 2 : 0;
            opttime = GuiIsDlgButtonChecked(h, 40) != 0;
            optstat = GuiIsDlgButtonChecked(h, 41) != 0;
        }
        GuiEndDialog(h, wp == IDOK ? 1 + (o3 != opt3 || os != optscore || ot != opttime) : 0);
        return 1;
    }
    return 0;
}

static void save_opt(void)
{
    static char t[4];
    acc_num(t, opt3 | optscore << 1 | opttime << 3 | optstat << 4, 0);
    GuiWriteProfile("WIN.INI", "Solitaire", "Options", t);
    acc_num(t, back, 0);
    GuiWriteProfile("WIN.INI", "Solitaire", "Back", t);
}

static void fit(void)
{
    RECT w, c;
    GuiGetWindowRect(hmain, &w);
    GuiGetClientRect(hmain, &c);
    GuiSetWindowPos(hmain, 0, 0, 0, w.right - w.left - c.right + SW,
                    w.bottom - w.top - c.bottom + SH + (optstat ? STH : 0),
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

#define RB (BS_AUTORADIOBUTTON | WS_TABSTOP)
static void options(void)
{
    struct dlgb d;
    short r;
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_3DLOOK, 40, 30, 190, 112, "Optionen");
    DlgItem(&d, 6, 4, 86, 36, 0xFFFF, BS_GROUPBOX, "BUTTON", "Geben\0\0");
    DlgItem(&d, 12, 14, 76, 11, 20, RB | WS_GROUP, "BUTTON", "&Eine Karte");
    DlgItem(&d, 12, 26, 76, 11, 21, BS_AUTORADIOBUTTON, "BUTTON", "&Drei Karten");
    DlgItem(&d, 98, 4, 86, 48, 0xFFFF, BS_GROUPBOX | WS_GROUP, "BUTTON", "Wertung");
    DlgItem(&d, 104, 14, 76, 11, 30, RB | WS_GROUP, "BUTTON", "&Standard");
    DlgItem(&d, 104, 26, 76, 11, 31, BS_AUTORADIOBUTTON, "BUTTON", "&Vegas");
    DlgItem(&d, 104, 38, 76, 11, 32, BS_AUTORADIOBUTTON, "BUTTON", "&Keine");
    DlgItem(&d, 12, 58, 120, 11, 40, BS_AUTOCHECKBOX | WS_TABSTOP | WS_GROUP, "BUTTON", "Spiel mit &Zeit");
    DlgItem(&d, 12, 71, 120, 11, 41, BS_AUTOCHECKBOX | WS_TABSTOP, "BUTTON", "Status&zeile");
    DlgItem(&d, 41, 91, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, "BUTTON", "OK");
    DlgItem(&d, 99, 91, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    r = GuiDialogBox(tpl, d.n, hmain, optproc, 0);
    if (!r)
        return;
    save_opt();
    fit();
    if (r == 2)
        new_game();
    GuiInvalidateRect(hmain, 0, 0);
}

/* Rueckseiten: sechs Karten nebeneinander, Klick waehlt */
static BYTE bsel;

static void backs_paint(HWND h, HDC dc)
{
    BYTE i, o = back;
    short k, j;
    RECT r;
    for (i = 0; i < NBACK; i++) {
        back = i;
        cimg_c = 0xFF;
        card(DOWN);
        for (j = 0; j < CH; j++)
            for (k = 0; k < CB; k++) {
                BYTE v = cimg[CH - 1 - j][k];
                short e = j < CH - 1 - j ? j : CH - 1 - j;
                if (!e && !k) v = 0x77;
                if (!e && k == CB - 1) v = 0x77;
                if (e == 1 && !k) v = 0x70 | (v & 15);
                if (e == 1 && k == CB - 1) v = (v & 0xF0) | 7;
                tmp[(WORD)j * CB + k] = v;
            }
        bi.h.biWidth = CW;
        bi.h.biHeight = CH;
        r.left = 14 + i % 3 * 88;
        r.top = 12 + i / 3 * 112;
        GuiSetDIBitsToDevice(dc, r.left, r.top, CW, CH, 0, 0, 0, CH, tmp, CH * CB, &bi, sizeof(bi));
        r.right = r.left + CW + 4;
        r.bottom = r.top + CH + 4;
        r.left -= 4;
        r.top -= 4;
        for (j = 0; j < 2; j++) {
            GuiFrameRect(dc, &r, GuiGetStockObject(i == bsel ? BLACK_BRUSH : LTGRAY_BRUSH));
            r.left++; r.top++; r.right--; r.bottom--;
        }
    }
    back = o;
    cimg_c = 0xFF;
    (void)h;
}

static long backproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    short i;
    switch (m) {
    case WM_INITDIALOG:
        bsel = back;
        return 1;
    case WM_PAINT:
        backs_paint(h, GuiBeginPaint(h, &ps));
        GuiEndPaint(h, &ps);
        return 1;
    case WM_CTLCOLOR:
        if (HIWORD(lp) == 4) return GuiGetStockObject(LTGRAY_BRUSH);
        return acc_gray(wp, lp);
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        i = (short)(LOWORD(lp) - 14) / 88 + (short)(HIWORD(lp) - 12) / 112 * 3;
        if ((short)LOWORD(lp) >= 14 && (short)LOWORD(lp) < 14 + 3 * 88 && i >= 0 && i < NBACK) {
            HDC dc;
            bsel = (BYTE)i;
            if (m == WM_LBUTTONDBLCLK) {
                GuiPostMessage(h, WM_COMMAND, IDOK, 0);
                return 1;
            }
            dc = GuiGetDC(h);
            backs_paint(h, dc);
            GuiReleaseDC(h, dc);
        }
        return 1;
    case WM_COMMAND:
        if (wp == IDOK)
            back = bsel;
        if (wp == IDOK || wp == IDCANCEL)
            GuiEndDialog(h, wp == IDOK);
        return 1;
    }
    return 0;
}

static void choose_back(void)
{
    struct dlgb d;
    /* Dialogeinheiten: 2 Punkte breit, 2 hoch (Schrift 8 x 16) */
    DlgBegin(&d, tpl, sizeof(tpl), WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_3DLOOK, 20, 4, 138, 140,
             "Kartenr\xFC" "ckseite");
    DlgItem(&d, 15, 120, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 73, 120, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON", "Abbrechen");
    if (GuiDialogBox(tpl, d.n, hmain, backproc, 0)) {
        cimg_c = 0xFF;
        save_opt();
        table();
        show(0, 0, 0, SW, SH);
    }
}

/* ---- Fenster ---------------------------------------------------------------------------- */
static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    short i;
    switch (m) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        show(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right, ps.rcPaint.bottom);
        if (ps.rcPaint.bottom > SH)
            status(dc);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_LBUTTONDOWN:
        if (party) party_stop();
        else if (!drag) grab((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_LBUTTONDBLCLK:
        if (drag || won)
            return 0;
        i = -1;
        if (hit((short)LOWORD(lp), (short)HIWORD(lp), &i) == STOCK)
            deal_stock();
        else {
            BYTE p = (BYTE)hit((short)LOWORD(lp), (short)HIWORD(lp), &i);
            if (p < NPILE && i == st.n[p] - 1 && to_found(p, 1))
                check_win();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (drag) move((short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
    case WM_LBUTTONUP:
        if (drag) {
            GuiReleaseCapture();
            drop(0);
        }
        return 0;
    case WM_RBUTTONDOWN:
        if (drag) {
            GuiReleaseCapture();
            drop(1);
        } else if (!won)
            all_found();
        return 0;
    case WM_KEYDOWN:
        if (party) party_stop();
        else if (drag) {
            if (wp == VK_ESCAPE) {
                GuiReleaseCapture();
                drop(1);
            }
        } else if (wp == VK_F2) new_game();
        else if (wp == VK_SPACE || wp == VK_RETURN) deal_stock();
        else if (wp == 'Z' && GuiGetKeyState(VK_CONTROL) < 0) undo();
        else if (wp == 'A') all_found();
        return 0;
    case WM_TIMER:
        if (wp == 2) {
            if (party) party_step();
        } else if (running && opttime && !GuiIsIconic(h)) {
            if (secs < 65000U) secs++;
            if (secs % 10 == 0) points(-2, 0);
            status(0);
        }
        return 0;
    case WM_COMMAND:
        if (drag)
            return 0;
        if (party) party_stop();
        switch (wp) {
        case ID_DEAL: new_game(); return 0;
        case ID_UNDO: undo(); return 0;
        case ID_BACK: choose_back(); return 0;
        case ID_OPT: options(); return 0;
        case ID_EXIT: GuiPostMessage(h, WM_CLOSE, 0, 0); return 0;
        case ID_RULE:
            GuiMessageBox(h, "Alle Karten kommen auf die vier Ablagen oben, je Farbe\n"
                          "vom As bis zum K\xF6nig. In den Reihen liegen Rot und Schwarz\n"
                          "abwechselnd und absteigend, auf leere Pl\xE4tze passt ein K\xF6nig.\n\n"
                          "Klick auf den Stapel (Leertaste) gibt neue Karten.\n"
                          "Doppelklick legt eine Karte ab, die rechte Maustaste alle,\n"
                          "die passen. Strg+Z nimmt Z\xFCge zur\xFC" "ck, F2 gibt neu.",
                          "Spielregeln", MB_OK);
            return 0;
        case ID_INFO:
            GuiAbout(h, "Solit\xE4r\0\0", "Karten und Spiel: AT-DOS, GPL", GuiExtractIcon("SOL.EXE", 0));
            return 0;
        }
        break;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    static const char buben[] = "Buben";        /* Uebersetzung: "Jacks"  */
    HMENU mb, m1, m2;
    WORD o;
    if (!GuiInit("SOL")) {
        puts("SOL l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    french = buben[0] == 'J';
    for (o = 0; o < 2; o++) {
        scene[o] = DosAllocSeg(SEGR * SB);
        if (FAPI_FAILED(scene[o])) {
            GuiMessageBox(0, "Zu wenig Speicher.", "Solit\xE4r\0\0", MB_OK | MB_ICONEXCLAMATION);
            DosExit(1);
        }
    }
    bi_init();
    o = GuiGetProfileInt("WIN.INI", "Solitaire", "Options", 25);
    opt3 = o & 1;
    optscore = o >> 1 & 3;
    if (optscore > 2) optscore = 0;
    opttime = o >> 3 & 1;
    optstat = o >> 4 & 1;
    back = (BYTE)GuiGetProfileInt("WIN.INI", "Solitaire", "Back", 0) % NBACK;
    GuiRegisterClass("Solitaire", mainproc, CS_DBLCLKS, 0, 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_DEAL, "&Neu geben\tF2");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_UNDO, "&R\xFC" "ckg\xE4ngig\tStrg+Z");
    GuiAppendMenu(m1, MF_STRING, ID_BACK, "&Kartenr\xFC" "ckseite...");
    GuiAppendMenu(m1, MF_STRING, ID_OPT, "&Optionen...");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_EXIT, "&Beenden");
    m2 = GuiCreatePopupMenu();
    GuiHelpMenu(m2, HLP_SOL, 1);
    GuiAppendMenu(m2, MF_STRING, ID_RULE, "&Spielregeln...");
    GuiAppendMenu(m2, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m2, MF_STRING, ID_INFO, "I&nfo...\0");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Spiel");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Hilfe");
    hmain = GuiCreateWindow(0, "Solitaire", "Solit\xE4r\0\0", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 14, 4, SW + 10, SH + 70, 0, mb, 0);
    fit();
    new_game();
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetTimer(hmain, 1, 1000);
    GuiRun();
    GuiTerm();
    DosExit(0);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COMCTL32.DLL - Bilder fuer HINST_COMMCTRL (IDB_STD_*, IDB_VIEW_*), eigene
   Zeichnungen als kurze Anweisungen statt fremder Bitmaps:
     rFXYWH  Rechteck, lFXYxy  Linie von XY bis einschliesslich xy
   F Farbe (k w g s b B r Y y c), Zahlen hexadezimal, Feld 16 x 15 */
#include "cc.h"

static const char *const std[15] = {
    /* Ausschneiden */ "lk5197lkA167rbA833rbA833rw9911rb4833rw5911rbA833rwB911",
    /* Kopieren     */ "rk2189rw3267lk3454lk3636lk3858rk658Arw7667lk8898lk8ABAlk8CAC",
    /* Einfuegen    */ "rk13BBry2499rk4263rs5241rb7688rw8766lb99C9lb9BBB",
    /* Rueckgaengig */ "lb2529lb2969lb2966lb3857lb5686lb86A8lbA8AAlbAA8C",
    /* Wiederholen  */ "lbD5D9lbD999lbD996lbC8A7lbA676lb7658lb585Alb5A7C",
    /* Loeschen     */ "lr33BBlr43CBlrB33BlrC34B",
    /* Neu          */ "rk31ACrw428Alk9195lk95C5rwA222",
    /* Oeffnen      */ "rk1488rY2577rk35B8rY4696lk8292lkA2C4lkC2C4",
    /* Speichern    */ "rk11DCrB22BArw4275rw5391rg5975rw6A23",
    /* Seitenansicht*/ "rk129Brw2379rk7666rw8744lkCBEDlkCCDD",
    /* Eigenschaften*/ "rk128Brw2369lk3565lk3767lk3969rYA224rkA626",
    /* Hilfe        */ "rb5262rb3422rbA433rb8722rb7922rb7C22",
    /* Suchen       */ "rk2355rk9355rk1756rkA756rk6532rc2844rcB844",
    /* Ersetzen     */ "rk1254rw2332rk9A54rwAB32lb8494lb94C4lbC4C8lbA7C9lbE7C9",
    /* Drucken      */ "rk4185rw5264rk16D6rs27B2rYB811rw3A92",
};
static const char *const view[12] = {
    "rk2255rB3333rk9255rBA333rk2855rB3933rk9855rBA933lg2858",
    "rk2233rB3311lg7383rk9233rBA311rk2833rB3911rk9833rBA911",
    "rk2222lk5373rk9222lkC3E3rk2622lk5777rk9622lkC7E7rk2A22lk5B7Brk9A22lkCBEB",
    "rk1222lk4363lk8393lkB3D3rk1622lk4767lk8797lkB7D7rk1A22lk4B6Blk8B9BlkBBDB",
    "lb2131lb2646lb1512lb4542lb1444lkB1BClk9ABClkDABC",
    "rg1A22rb4825rk7528lkC1CClkAACClkEACC",
    "rk1288rw2466lk4759lkC1CClkAACClkEACC",
    "rk1255rB2333rr3854lkC1CClkAACClkEACC",
    "rk13E9rY24C7lk5659lk4767lk5989",
    "rk1455rs2533rk9455rsA533lb6797rY3B92",
    "rk1455rs2533rk9455rsA533lr598Dlr895D",
    "rk1488rY2566rk5598rY6676lrC1C5lrA3E3lrB2D4lrD2B4",
};
static int hx(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }
static COLORREF farbe(char c)
{
    static const char n[] = "kwgsbBrYyc";
    static const COLORREF f[10] = {
        RGB(0, 0, 0), RGB(255, 255, 255), RGB(128, 128, 128), RGB(192, 192, 192), RGB(0, 0, 128),
        RGB(0, 0, 255), RGB(128, 0, 0), RGB(255, 255, 0), RGB(128, 128, 0), RGB(0, 128, 128)
    };
    int i;
    for (i = 0; i < 9 && n[i] != c; i++)
        ;
    return f[i];
}
HBITMAP cc_stdbmp(int id, int *n)
{
    const char *const *t = id < 4 ? std : view, *s;
    int k = id < 4 ? 15 : 12, big = id & 1, w = big ? 24 : 16, h = big ? 24 : 15, i, x, y, a, b;
    HDC sc, dc;
    HBITMAP bm;
    HGDIOBJ o;
    RECT r;
    if (id > 5 || id == 2 || id == 3)
        return 0;
    sc = GetDC(0);
    dc = CreateCompatibleDC(sc);
    bm = CreateCompatibleBitmap(sc, k * w, h);
    ReleaseDC(0, sc);
    o = SelectObject(dc, bm);
    SetRect(&r, 0, 0, k * w, h);
    FillRect(dc, &r, GetStockObject(LTGRAY_BRUSH));
#define Z(v) (big ? (v) * 3 / 2 : (v))
    for (i = 0; i < k; i++)
        for (s = t[i]; *s; s += 6) {
            HBRUSH q = CreateSolidBrush(farbe(s[1]));
            x = hx(s[2]);
            y = hx(s[3]);
            a = hx(s[4]);
            b = hx(s[5]);
            if (*s == 'r') {
                SetRect(&r, i * w + Z(x), Z(y), i * w + Z(x + a), Z(y + b));
                FillRect(dc, &r, q);
            } else {
                int dx = a - x, dy = b - y, m, j;
                m = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
                for (j = 0; j <= m; j++) {
                    int u = x + (m ? dx * j / m : 0), v = y + (m ? dy * j / m : 0);
                    SetRect(&r, i * w + Z(u), Z(v), i * w + Z(u + 1), Z(v + 1));
                    FillRect(dc, &r, q);
                }
            }
            DeleteObject(q);
        }
    SelectObject(dc, o);
    DeleteDC(dc);
    *n = k;
    return bm;
}

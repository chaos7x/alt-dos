/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RECHNER - Taschenrechner der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Grundrechenarten mit Vorzeichen, Komma, C/CE,
 * Ruecktaste, Bedienung mit Maus und Tastatur (Ziffern, + - * /, Eingabe
 * oder =, Esc, Entf, Komma oder Punkt). Ohne Gleitkomma (kein Laufzeit-
 * system, nicht jeder Rechner hat einen Koprozessor): Dezimalzahlen als
 * Ziffernfelder mit 36 Stellen, 12 davon hinter dem Komma. FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"

#define ND   36                         /* Stellen insgesamt            */
#define SC   12                         /* davon hinter dem Komma       */

struct num { BYTE neg; BYTE d[ND]; };   /* d[0] hoechste Stelle         */

static HWND hmain, hdisp;
static struct num acc, cur;
static char entry[40];                  /* Eingabe als Text             */
static BYTE op, fresh = 1, err;

/* ---- Dezimalarithmetik ------------------------------------------------- */
static void nzero(struct num *a)
{
    WORD i;
    a->neg = 0;
    for (i = 0; i < ND; i++)
        a->d[i] = 0;
}
static void ncopy(struct num *a, const struct num *b)
{
    WORD i;
    a->neg = b->neg;
    for (i = 0; i < ND; i++)
        a->d[i] = b->d[i];
}
static int iszero(const struct num *a)
{
    WORD i;
    for (i = 0; i < ND; i++)
        if (a->d[i])
            return 0;
    return 1;
}
static int ucmp(const struct num *a, const struct num *b)   /* Betraege */
{
    WORD i;
    for (i = 0; i < ND; i++)
        if (a->d[i] != b->d[i])
            return a->d[i] < b->d[i] ? -1 : 1;
    return 0;
}
static int uadd(struct num *r, const struct num *a, const struct num *b)
{
    short i, c = 0;
    for (i = ND - 1; i >= 0; i--) {
        short s = a->d[i] + b->d[i] + c;
        c = s >= 10;
        r->d[i] = (BYTE)(s - (c ? 10 : 0));
    }
    return c;                                   /* Ueberlauf             */
}
static void usub(struct num *r, const struct num *a, const struct num *b)  /* a >= b */
{
    short i, c = 0;
    for (i = ND - 1; i >= 0; i--) {
        short s = a->d[i] - b->d[i] - c;
        c = s < 0;
        r->d[i] = (BYTE)(s + (c ? 10 : 0));
    }
}
static void nadd(struct num *r, const struct num *a, const struct num *b, BYTE neg_b)
{
    static struct num t;
    BYTE bn = (BYTE)(b->neg ^ neg_b);
    if (a->neg == bn) {
        if (uadd(&t, a, b)) err = 1;
        t.neg = a->neg;
    } else if (ucmp(a, b) >= 0) {
        usub(&t, a, b);
        t.neg = a->neg;
    } else {
        usub(&t, b, a);
        t.neg = bn;
    }
    if (iszero(&t)) t.neg = 0;
    ncopy(r, &t);
}
static void nmul(struct num *r, const struct num *a, const struct num *b)
{
    static WORD p[2 * ND];
    short i, j;
    WORD c;
    for (i = 0; i < 2 * ND; i++)
        p[i] = 0;
    for (i = ND - 1; i >= 0; i--)
        if (a->d[i])
            for (j = ND - 1; j >= 0; j--)
                p[i + j + 1] += a->d[i] * b->d[j];
    for (i = 2 * ND - 1, c = 0; i >= 0; i--) {  /* Uebertraege          */
        WORD v = p[i] + c;
        p[i] = v % 10;
        c = v / 10;
    }
    /* Ergebnis hat 2*SC Nachkommastellen: SC wegschneiden (gerundet) */
    for (i = 0; i < ND - SC; i++)               /* oben ueber ND?        */
        if (p[i]) err = 1;
    for (i = 0; i < ND; i++)
        r->d[i] = (BYTE)p[i + ND - SC];
    if (p[2 * ND - SC] >= 5) {                  /* runden                */
        static struct num one;
        nzero(&one);
        one.d[ND - 1] = 1;
        uadd(r, r, &one);
    }
    r->neg = (BYTE)(a->neg ^ b->neg);
    if (iszero(r)) r->neg = 0;
}
static void ndiv(struct num *r, const struct num *a, const struct num *b)
{
    static struct num rem, q, bb;
    short i, k;
    if (iszero(b)) {
        err = 1;
        return;
    }
    /* q = a * 10^SC / b: Stelle fuer Stelle; rem laeuft mit */
    nzero(&rem);
    nzero(&q);
    ncopy(&bb, b);
    bb.neg = 0;
    for (i = 0; i < ND + SC; i++) {
        for (k = 0; k < ND - 1; k++)            /* rem = rem * 10 + Ziffer */
            rem.d[k] = rem.d[k + 1];
        rem.d[ND - 1] = (BYTE)(i < ND ? a->d[i] : 0);
        k = 0;
        while (ucmp(&rem, &bb) >= 0) {
            usub(&rem, &rem, &bb);
            k++;
        }
        if (i < SC) {
            if (k) err = 1;                     /* zu gross              */
        } else
            q.d[i - SC] = (BYTE)k;
    }
    q.neg = (BYTE)(a->neg ^ b->neg);
    if (iszero(&q)) q.neg = 0;
    ncopy(r, &q);
}

/* Text (Ziffern, ',' oder '.', '-' vorn) -> Zahl */
static void parse(struct num *a, const char *s)
{
    WORD i, k = 0, dot = 0xFFFF, n = 0;
    static char dg[ND + 4];
    nzero(a);
    if (*s == '-') { a->neg = 1; s++; }
    for (i = 0; s[i]; i++) {
        if (s[i] == ',' || s[i] == '.') { dot = n; continue; }
        if (n < ND) dg[n++] = s[i] - '0';
    }
    if (dot == 0xFFFF) dot = n;
    /* Ganzzahlteil an Stelle ND-SC-1 ausrichten */
    for (i = 0; i < n; i++) {
        short pos = (short)(ND - SC) - (short)dot + (short)i;
        if (pos >= 0 && pos < ND)
            a->d[pos] = dg[i];
        else if (pos < 0)
            err = 1;
    }
    (void)k;
    if (iszero(a)) a->neg = 0;
}

/* Zahl -> Text mit Komma und Punkten, Nullen hinten weg */
static void format(const struct num *a, char *o)
{
    short i, first = -1, last = ND - SC - 1, k = 0, g;
    for (i = 0; i < ND - SC; i++)
        if (a->d[i]) { first = i; break; }
    if (first < 0) first = ND - SC - 1;
    for (i = ND - 1; i >= ND - SC; i--)
        if (a->d[i]) { last = i; break; }
    if (a->neg) o[k++] = '-';
    for (i = first; i < ND - SC; i++) {
        g = (ND - SC) - i;                      /* Stellen bis zum Komma */
        if (i > first && g % 3 == 0)
            o[k++] = '.';
        o[k++] = (char)('0' + a->d[i]);
    }
    if (last >= ND - SC) {
        o[k++] = ',';
        for (i = ND - SC; i <= last; i++)
            o[k++] = (char)('0' + a->d[i]);
    }
    o[k] = 0;
}

/* ---- Bedienung ----------------------------------------------------------- */
static void show(void)
{
    static char t[60];
    if (err) {
        GuiSetWindowText(hdisp, "Fehler  ");
        return;
    }
    if (entry[0] && !fresh) {
        WORD i, k = 0;
        for (i = 0; entry[i]; i++)
            t[k++] = entry[i] == '.' ? ',' : entry[i];
        t[k] = 0;
    } else
        format(&cur, t);
    {
        WORD n = 0;
        while (t[n]) n++;
        t[n] = ' '; t[n + 1] = ' '; t[n + 2] = 0;
    }
    GuiSetWindowText(hdisp, t);
}

static void calc(void)
{
    if (op == '+') nadd(&acc, &acc, &cur, 0);
    else if (op == '-') nadd(&acc, &acc, &cur, 1);
    else if (op == '*') nmul(&acc, &acc, &cur);
    else if (op == '/') ndiv(&acc, &acc, &cur);
    else ncopy(&acc, &cur);
}

static void key(char c)
{
    WORD n = 0;
    while (entry[n]) n++;
    if (err && c != 'C')
        return;
    if ((c >= '0' && c <= '9') || c == ',' || c == '.') {
        if (fresh) { n = 0; entry[0] = 0; fresh = 0; }
        if (c == '.') c = ',';
        if (c == ',') {
            WORD i;
            for (i = 0; i < n; i++)
                if (entry[i] == ',') return;
            if (!n) entry[n++] = '0';
        }
        if (n < 20) {
            if (n == 1 && entry[0] == '0' && c != ',') n = 0;
            entry[n++] = c;
            entry[n] = 0;
        }
        parse(&cur, entry);
    } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '=') {
        if (!fresh || op == 0 || c == '=') {
            calc();
            ncopy(&cur, &acc);
        }
        op = c == '=' ? 0 : (BYTE)c;
        fresh = 1;
    } else if (c == 'C') {                      /* alles                */
        nzero(&acc); nzero(&cur); op = 0; err = 0; fresh = 1; entry[0] = 0;
    } else if (c == 'E') {                      /* Eingabe              */
        nzero(&cur); entry[0] = 0; fresh = 1;
    } else if (c == 'B') {                      /* Ruecktaste           */
        if (!fresh && n) {
            entry[n - 1] = 0;
            parse(&cur, entry);
        }
    } else if (c == 'N') {                      /* Vorzeichen           */
        if (!iszero(&cur)) cur.neg ^= 1;
        if (!fresh) {
            if (entry[0] == '-') {
                WORD i;
                for (i = 0; entry[i]; i++) entry[i] = entry[i + 1];
            } else if (n < 21) {
                WORD i;
                for (i = n + 1; i > 0; i--) entry[i] = entry[i - 1];
                entry[0] = '-';
            }
        }
    }
    show();
}

static const char *lab[20] = { "C", "CE", "\xAB", "/",  "7", "8", "9", "*",  "4", "5", "6", "-",
                               "1", "2", "3", "+",  "\xB1", "0", ",", "=" };
static const char codes[20] = { 'C', 'E', 'B', '/',  '7', '8', '9', '*',  '4', '5', '6', '-',
                                '1', '2', '3', '+',  'N', '0', ',', '=' };

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    switch (m) {
    case WM_CREATE:
        hdisp = GuiCreateWindow(0, "STATIC", "0  ", WS_CHILD | WS_VISIBLE | WS_BORDER | SS_RIGHT,
                                8, 8, 196, 22, h, 1, 0);
        for (i = 0; i < 20; i++)
            GuiCreateWindow(0, "BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                            8 + (i % 4) * 50, 40 + (i / 4) * 34, 46, 30, h, 100 + i, 0);
        return 0;
    case WM_COMMAND:
        if (wp >= 100 && wp < 120) {
            key(codes[wp - 100]);
            GuiSetFocus(h);                     /* Tasten wieder zum Fenster */
        }
        return 0;
    case WM_CHAR:
        if (wp == '\r') key('=');
        else if (wp == 8) key('B');
        else if (wp == 27) key('C');
        else key((char)wp);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_DELETE) key('E');
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    if (!GuiInit("RECHNER")) {
        puts("RECHNER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Rechner", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "Rechner", "Rechner", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 200, 60, 220, 250, 0, 0, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}

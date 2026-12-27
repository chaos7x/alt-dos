/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CALC - Taschenrechner der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Grundrechenarten mit Punkt vor Strich und Klammern
 * (Optionen: abschaltbar, dann Schritt fuer Schritt wie der Taschenrechner
 * von Windows), Potenz, Wurzel, Prozent, 1/x, Vorzeichen, Speicher
 * (MC MR MS M+), Zwischenablage. Bedienung mit Maus und Tastatur (Ziffern,
 * + - * / ^ ( ), Eingabe oder =, Esc, Entf, Ruecktaste, % , @ Wurzel,
 * R 1/x, F9 Vorzeichen, Strg+L/R/M/P Speicher wie Windows). Ohne Gleit-
 * komma (kein Laufzeitsystem, nicht jeder Rechner hat einen Koprozessor):
 * Dezimalzahlen als Ziffernfelder mit 36 Stellen, 12 davon hinter dem
 * Komma. FX-Prozess.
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
    short i, k, top;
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
        top = rem.d[0];                         /* faellt links heraus   */
        for (k = 0; k < ND - 1; k++)            /* rem = rem * 10 + Ziffer */
            rem.d[k] = rem.d[k + 1];
        rem.d[ND - 1] = (BYTE)(i < ND ? a->d[i] : 0);
        k = 0;
        while (top || ucmp(&rem, &bb) >= 0) {
            if (ucmp(&rem, &bb) < 0)
                top--;                          /* geborgt               */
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

/* Potenz mit ganzzahligem Exponenten (sonst Fehler) */
static void npow(struct num *r, const struct num *a, const struct num *b)
{
    static struct num x, y;
    WORD e = 0, i;
    for (i = ND - SC; i < ND; i++)              /* nur ganze Zahlen      */
        if (b->d[i]) { err = 1; return; }
    for (i = 0; i < ND - SC; i++) {
        if (e > 99) { err = 1; return; }
        e = e * 10 + b->d[i];
    }
    if (e > 999) { err = 1; return; }
    ncopy(&x, a);
    nzero(&y);
    y.d[ND - SC - 1] = 1;                       /* 1                     */
    while (e && !err) {                         /* Quadrieren und Multiplizieren */
        if (e & 1) nmul(&y, &y, &x);
        e >>= 1;
        if (e) nmul(&x, &x, &x);
    }
    if (b->neg && !err) {
        nzero(&x);
        x.d[ND - SC - 1] = 1;
        ndiv(&y, &x, &y);
    }
    ncopy(r, &y);
}
/* Wurzel nach Heron: x = (x + a/x) / 2, bis nichts mehr aendert */
static void nsqrt(struct num *r, const struct num *a)
{
    static struct num x, t, h;
    WORD i;
    if (a->neg) { err = 1; return; }
    if (iszero(a)) { nzero(r); return; }
    nzero(&h);
    h.d[ND - SC] = 5;                           /* 0,5                   */
    ncopy(&x, a);
    if (ucmp(&x, &h) < 0) {                     /* kleine Zahlen: mit 1  */
        nzero(&x);
        x.d[ND - SC - 1] = 1;
    }
    for (i = 0; i < 200 && !err; i++) {
        ndiv(&t, a, &x);
        nadd(&t, &t, &x, 0);
        nmul(&t, &t, &h);
        if (!ucmp(&t, &x))
            break;
        ncopy(&x, &t);
    }
    ncopy(r, &x);
}

/* ---- Rechenwerk mit Vorrang (Stapel fuer Werte und Operatoren) ---------- */
#define NST 24
static struct num vst[NST], mem;
static char ost[NST];
static short nv, no;
static BYTE have = 1;                   /* cur ist ein fertiger Operand  */
static BYTE prec_on = 1;                /* Punkt vor Strich              */
static BYTE memset_;                    /* Speicher belegt               */
static HWND hmem;
static HMENU hopt;

static short prec(char o)
{
    if (!prec_on)
        return 1;                       /* Schritt fuer Schritt          */
    return o == '^' ? 3 : (o == '*' || o == '/') ? 2 : 1;
}
static void apply(char o, struct num *a, const struct num *b)
{
    if (o == '+') nadd(a, a, b, 0);
    else if (o == '-') nadd(a, a, b, 1);
    else if (o == '*') nmul(a, a, b);
    else if (o == '/') ndiv(a, a, b);
    else if (o == '^') npow(a, a, b);
}
/* zusammenfassen, solange oben ein Operator mit Vorrang >= p steht
   (p = 0: alles bis zur Klammer) */
static void reduce(short p, char nw)
{
    while (no && ost[no - 1] != '(' && nv >= 2 && !err) {
        char o = ost[no - 1];
        short q = prec(o);
        if (q < p || (q == p && o == '^' && nw == '^'))
            break;
        no--;
        nv--;
        apply(o, &vst[nv - 1], &vst[nv]);
    }
}
static void push_cur(void)
{
    if (nv >= NST) { err = 1; return; }
    ncopy(&vst[nv++], &cur);
}
static void clear_all(void)
{
    nzero(&acc); nzero(&cur); nv = no = 0; op = 0; err = 0; fresh = 1; have = 1;
    entry[0] = 0;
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
    if (hmem)
        GuiShowWindow(hmem, memset_ ? SW_SHOW : SW_HIDE);
}

static void binop(char c)
{
    if (!have) {                                /* zwei Operatoren: ersetzen */
        if (no && ost[no - 1] != '(')
            ost[no - 1] = c;
        return;
    }
    push_cur();
    have = 0;
    reduce(prec(c), c);
    if (no >= NST) { err = 1; return; }
    ost[no++] = c;
    if (nv)
        ncopy(&cur, &vst[nv - 1]);              /* Zwischenergebnis zeigen */
    fresh = 1;
}

static void key(char c)
{
    WORD n = 0;
    while (entry[n]) n++;
    if (err && c != 'C' && c != 'E')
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
        have = 1;
    } else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') {
        binop(c);
    } else if (c == '(') {
        if (no >= NST) { err = 1; show(); return; }
        ost[no++] = '(';
        have = 0;
        nzero(&cur);
        fresh = 1;
    } else if (c == ')') {
        short k, open = 0;
        for (k = 0; k < no; k++)
            if (ost[k] == '(') open = 1;
        if (!open)
            return;
        push_cur();                             /* letzter Operand       */
        reduce(0, 0);
        if (no && ost[no - 1] == '(')
            no--;
        ncopy(&cur, &vst[--nv]);
        have = 1;
        fresh = 1;
    } else if (c == '=') {
        if (have || !nv)
            push_cur();
        else if (no && ost[no - 1] != '(')       /* 3 + = : Operator weg   */
            no--;
        while (no && !err) {
            reduce(0, 0);
            if (no)                             /* '(' oder Operator ohne    */
                no--;                           /* zweite Zahl: 3 + ( =      */
        }
        if (nv)
            ncopy(&cur, &vst[0]);
        nv = no = 0;
        have = 1;
        fresh = 1;
    } else if (c == 'C') {                      /* alles                */
        clear_all();
    } else if (c == 'E') {                      /* Eingabe              */
        nzero(&cur); entry[0] = 0; fresh = 1; have = 1; err = 0;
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
        have = 1;
    } else if (c == 'Q' || c == 'R' || c == '%') {  /* Wurzel, 1/x, Prozent */
        static struct num t;
        if (c == 'Q')
            nsqrt(&cur, &cur);
        else if (c == 'R') {
            nzero(&t);
            t.d[ND - SC - 1] = 1;
            ndiv(&cur, &t, &cur);
        } else {                                /* a + b %: b % von a    */
            nzero(&t);
            t.d[ND - SC - 3] = 1;               /* 100                   */
            if (nv && no && (ost[no - 1] == '+' || ost[no - 1] == '-'))
                nmul(&cur, &cur, &vst[nv - 1]);
            ndiv(&cur, &cur, &t);
        }
        have = 1;
        fresh = 1;
    } else if (c == 'l') { nzero(&mem); memset_ = 0; }          /* MC */
    else if (c == 'r') { ncopy(&cur, &mem); have = 1; fresh = 1; } /* MR */
    else if (c == 'm') { ncopy(&mem, &cur); memset_ = !iszero(&mem); fresh = 1; } /* MS */
    else if (c == 'p') { nadd(&mem, &mem, &cur, 0); memset_ = !iszero(&mem); fresh = 1; } /* M+ */
    show();
}

/* Tasten wie im Windows-Rechner (nach Zeilen, 5 Spalten) */
#define NB 30
static const char *lab[NB] = {
    "C", "CE", "\xAB", "sqrt", "%",
    "MC", "7", "8", "9", "/",
    "MR", "4", "5", "6", "*",
    "MS", "1", "2", "3", "-",
    "M+", "0", "\xB1", ",", "+",
    "(", ")", "x^y", "1/x", "=" };
static const char codes[NB] = {
    'C', 'E', 'B', 'Q', '%',
    'l', '7', '8', '9', '/',
    'r', '4', '5', '6', '*',
    'm', '1', '2', '3', '-',
    'p', '0', 'N', ',', '+',
    '(', ')', '^', 'R', '=' };

#define ID_KOPIEREN 200
#define ID_EINFUEGEN 201
#define ID_VORRANG 202
#define ID_INFO 203
#define ID_ENDE 204

static void copy_disp(void)
{
    static char t[60];
    WORD n = 0;
    if (err) return;
    format(&cur, t);
    while (t[n]) n++;
    DosClipPut(0, t, n);
}
static void paste(void)
{
    static char t[200];
    WORD n = DosClipGet(0, t, sizeof(t) - 1), i;
    if (FAPI_FAILED(n)) return;
    if (n > sizeof(t) - 1) n = sizeof(t) - 1;
    for (i = 0; i < n; i++) {                   /* Zeichen wie getippt   */
        char c = t[i];
        if (c == '.') continue;                 /* Tausenderpunkte       */
        if (c == '\r' || c == '\n') { key('='); continue; }
        if ((c >= '0' && c <= '9') || c == ',' || c == '+' || c == '-' ||
            c == '*' || c == '/' || c == '^' || c == '(' || c == ')' || c == '=' || c == '%')
            key(c);
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    short i;
    switch (m) {
    case WM_CREATE:
        hdisp = GuiCreateWindow(0, "STATIC", "0  ", WS_CHILD | WS_VISIBLE | WS_BORDER | SS_RIGHT,
                                8, 8, 246, 22, h, 1, 0);
        hmem = GuiCreateWindow(0, "STATIC", "M", WS_CHILD | SS_CENTER,
                               8, 34, 24, 16, h, 2, 0);
        for (i = 0; i < NB; i++)
            GuiCreateChild("BUTTON", lab[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                           8 + (i % 5) * 50, 54 + (i / 5) * 32, 46, 28, h, 100 + i);
        return 0;
    case WM_COMMAND:
        if (wp >= 100 && wp < 100 + NB) {
            key(codes[wp - 100]);
            GuiSetFocus(h);                     /* Tasten wieder zum Fenster */
        } else if (wp == ID_KOPIEREN) copy_disp();
        else if (wp == ID_EINFUEGEN) paste();
        else if (wp == ID_VORRANG) {
            prec_on = !prec_on;
            GuiCheckMenuItem(hopt, ID_VORRANG, prec_on ? MF_CHECKED : MF_UNCHECKED);
            key('C');
        } else if (wp == ID_ENDE) GuiDestroyWindow(h);
        else if (wp == ID_INFO)
            GuiMessageBox(h, "Rechner - Taschenrechner der AT-DOS-Oberfl\xE4" "che\n\n"
                          "Punkt vor Strich und Klammern (Optionen),\n"
                          "36 Stellen, davon 12 hinter dem Komma.\n\n"
                          "Tasten: + - * / ^ ( ) = Eingabe Esc Entf\n"
                          "% Prozent, @ Wurzel, R 1/x, F9 Vorzeichen,\n"
                          "Strg+L/R/M/P Speicher l\xF6schen/abrufen/\n"
                          "speichern/addieren.", "Info", MB_OK | MB_ICONINFORMATION);
        return 0;
    case WM_CHAR:
        if (GuiGetKeyState(VK_CONTROL) < 0)     /* Strg+Taste: KEYDOWN   */
            return 0;
        if (wp == '\r') key('=');
        else if (wp == 8) key('B');
        else if (wp == 27) key('C');
        else if (wp == '@') key('Q');
        else if (wp == 'r' || wp == 'R') key('R');
        else if (wp >= ' ' && wp != 'l' && wp != 'm' && wp != 'p') key((char)wp);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_DELETE) key('E');
        else if (wp == 0x78) key('N');          /* F9                    */
        else if (GuiGetKeyState(VK_CONTROL) < 0) {
            if (wp == 'L') key('l');
            else if (wp == 'R') key('r');
            else if (wp == 'M') key('m');
            else if (wp == 'P') key('p');
            else if (wp == 'C') copy_disp();
            else if (wp == 'V') paste();
        }
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HMENU mb, m1, m2, m3;
    if (!GuiInit("RECHNER")) {
        puts("RECHNER l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Rechner", mainproc, 0, GuiGetStockObject(LTGRAY_BRUSH), 0, 0);
    mb = GuiCreateMenu();
    m1 = GuiCreatePopupMenu();
    GuiAppendMenu(m1, MF_STRING, ID_KOPIEREN, "&Kopieren\tStrg+C");
    GuiAppendMenu(m1, MF_STRING, ID_EINFUEGEN, "&Einf\xFCgen\tStrg+V");
    GuiAppendMenu(m1, MF_SEPARATOR, 0, 0);
    GuiAppendMenu(m1, MF_STRING, ID_ENDE, "&Beenden");
    hopt = m2 = GuiCreatePopupMenu();
    GuiAppendMenu(m2, MF_STRING | MF_CHECKED, ID_VORRANG, "&Punkt vor Strich");
    m3 = GuiCreatePopupMenu();
    GuiAppendMenu(m3, MF_STRING, ID_INFO, "&Info...");
    GuiAppendMenu(mb, MF_POPUP, m1, "&Bearbeiten");
    GuiAppendMenu(mb, MF_POPUP, m2, "&Optionen");
    GuiAppendMenu(mb, MF_POPUP, m3, "&Hilfe");
    hmain = GuiCreateWindow(0, "Rechner", "Rechner", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                            WS_MINIMIZEBOX, 190, 40, 270, 304, 0, mb, 0);
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiSetFocus(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}

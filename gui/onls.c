/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - OLE2NLS.DLL eingebaut: Landeseinstellungen der
 * OLE-Automatisierung (GetUserDefaultLCID, GetLocaleInfoA,
 * CompareStringA, LCMapStringA). Benutzt von OLE2DISP (gui/odisp.c),
 * TYPELIB, VBA, Excel 5 und Graph 5.
 *
 * Werte (bis auf EUR statt DM/DEM) wie Microsofts OLE2NLS.DLL aus Office 4.3c in WfW 3.11 gemessen
 * (R_DISP Teil 6, tests/win16/soll/R_DISP.LOG): Tabellen fuer Deutsch
 * (0407) und Englisch/USA (0409); andere Sprachen nehmen die Tabelle
 * der Benutzervorgabe. Die Vorgabe kommt aus WIN.INI [intl] sLanguage.
 * Vergleich in Stufen wie Windows: Buchstaben, Akzente, Gross/Klein,
 * zuletzt Bindestrich/Apostroph ("Wortsortierung"); Sortierschluessel
 * nach demselben Schema, aber nicht Byte fuer Byte wie Microsoft.
 */
#include "gui.h"

short API GetProfileString(LPCSTR sec, LPCSTR key, LPCSTR def, LPSTR buf, short n);
WORD  API AnsiUpperBuff(LPSTR s, WORD n);
WORD  API AnsiLowerBuff(LPSTR s, WORD n);

/* ---- Tabellen ------------------------------------------------------- */
#define LT_N 0x58
static const char __far *const __far nls_de[LT_N] = {
    0, "0407", "German", "DEU", "Deutsch", "49", "Deutschland", "DEU", "Deutschland",
    "0407", "49", "850", ";", "0", ",", ".", "3;0", "2", "1", "0123456789", "EUR", "EUR",
    ",", ".", "3;0", "2", "2", "3", "8", ".", ":", "dd.MM.yyyy", "dddd, d. MMMM yyyy",
    "1", "1", "1", "0", "1", "1", "1", "", "",
    "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag", "Sonntag",
    "Mo", "Di", "Mi", "Do", "Fr", "Sa", "So",
    "Januar", "Februar", "M\xE4rz", "April", "Mai", "Juni", "Juli", "August",
    "September", "Oktober", "November", "Dezember",
    "Jan", "Feb", "M\xE4r", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez",
    "", "-", "1", "1", "0", "1", "0", "1"
};
static const char __far *const __far nls_us[LT_N] = {
    0, "0409", "U.S. English", "ENU", "English", "1", "United States", "USA",
    "United States", "0409", "1", "437", ",", "1", ".", ",", "3;0", "2", "1",
    "0123456789", "$", "USD", ".", ",", "3;0", "2", "2", "0", "0", "/", ":", "M/d/yy",
    "dddd, MMMM dd, yyyy", "0", "0", "0", "0", "0", "0", "0", "AM", "PM",
    "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday",
    "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun",
    "January", "February", "March", "April", "May", "June", "July", "August",
    "September", "October", "November", "December",
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    "", "-", "3", "0", "1", "0", "1", "0"
};
static const char __far *const __far nls_en2[2][2] = {
    { "German", "Germany" }, { "English", "United States" }
};

static const char __far k_intl[] = "intl";
static const char __far k_slang[] = "sLanguage";
static WORD nls_lcid;                           /* 0 = noch nicht gelesen */

/* Vorgabe aus WIN.INI [intl] sLanguage (wie Windows: dreibuchstabig) */
static const struct { char n[4]; WORD id; } __far nls_lang[] = {
    { "deu", 0x0407 }, { "des", 0x0807 }, { "dea", 0x0C07 }, { "enu", 0x0409 },
    { "eng", 0x0809 }, { "fra", 0x040C }, { "ita", 0x0410 }, { "esp", 0x040A },
    { "nld", 0x0413 }, { "sve", 0x041D }, { "dan", 0x0406 }, { "nor", 0x0414 },
    { "fin", 0x040B }, { "ptg", 0x0816 }, { "ptb", 0x0416 }, { "", 0 }
};
DWORD API GetUserDefaultLCID(void)
{
    if (!nls_lcid) {
        char b[8];
        WORD i;
        GetProfileString(k_intl, k_slang, "deu", b, sizeof(b));
        AnsiLowerBuff(b, fstrlen(b));
        nls_lcid = 0x0407;
        for (i = 0; nls_lang[i].id; i++)
            if (!fstrcmp(b, nls_lang[i].n))
                nls_lcid = nls_lang[i].id;
    }
    return nls_lcid;
}
DWORD API GetSystemDefaultLCID(void) { return GetUserDefaultLCID(); }
WORD API GetUserDefaultLangID(void) { return (WORD)GetUserDefaultLCID(); }
WORD API GetSystemDefaultLangID(void) { return (WORD)GetUserDefaultLCID(); }

/* Tabelle zu einer Kennung: Englisch fuer Sprache 09, sonst die der
   Vorgabe, wenn sie Englisch ist, sonst Deutsch */
static int nls_isus(DWORD lc)
{
    WORD l = (WORD)lc;
    if (!l || l == 0x0400 || l == 0x0800)       /* LOCALE_USER/SYSTEM_DEFAULT */
        l = (WORD)GetUserDefaultLCID();
    if ((l & 0x3FF) == 0x09)
        return 1;
    if ((l & 0x3FF) == 0x07)
        return 0;
    return (GetUserDefaultLCID() & 0x3FF) == 0x09;
}
/* Text eines Eintrags (fuer odisp.c), 0 = keiner */
const char __far *nls_str(DWORD lc, WORD t)
{
    t &= 0x7FFF;
    if (t >= 0x1001 && t <= 0x1002)
        return nls_en2[nls_isus(lc)][t - 0x1001];
    if (t >= LT_N)
        return 0;
    return (nls_isus(lc) ? nls_us : nls_de)[t];
}
short API GetLocaleInfoA(DWORD lc, DWORD t, LPSTR buf, short n)
{
    const char __far *s = nls_str(lc, (WORD)t);
    WORD l;
    if (!s)
        return 0;
    l = fstrlen(s) + 1;
    if (!n)
        return l;
    if (!buf || (WORD)n < l)
        return 0;
    fmemcpy(buf, s, l);
    return l;
}

/* ---- Vergleich ------------------------------------------------------- */
/* Gewicht eines Zeichens: Klasse/Wert (1. Stufe), Akzent (2.), Gross (3.)
   und Zweitbuchstabe bei Ligaturen (ss, ae, oe, th) */
#define W_IGN   0                               /* Bindestrich, Apostroph */
struct cw { BYTE p, p2, acc, up; };
static const char __far acc_base[] =            /* C0..FF: Grundbuchstabe */
    "aaaaaa\x01" "ceeeeiiiidnooooo\x00" "ouuuuy\x03\x02" "aaaaaa\x01" "ceeeeiiiidnooooo\x00" "ouuuuy\x03y";
static const BYTE __far acc_kind[] =            /* C0..FF: Akzentart     */
    { 2, 1, 3, 4, 5, 6, 0, 7, 2, 1, 3, 5, 2, 1, 3, 5, 8, 4, 2, 1, 3, 4, 5, 0,
      9, 2, 1, 3, 5, 1, 0, 0,
      2, 1, 3, 4, 5, 6, 0, 7, 2, 1, 3, 5, 2, 1, 3, 5, 8, 4, 2, 1, 3, 4, 5, 0,
      9, 2, 1, 3, 5, 1, 0, 5 };
static void cweight(BYTE c, struct cw *w)
{
    w->p2 = 0; w->acc = 0; w->up = 0;
    if (c >= 'a' && c <= 'z') { w->p = 0x80 + c - 'a'; return; }
    if (c >= 'A' && c <= 'Z') { w->p = 0x80 + c - 'A'; w->up = 1; return; }
    if (c >= '0' && c <= '9') { w->p = 0x60 + c - '0'; return; }
    if (c == '-' || c == '\'') { w->p = W_IGN; return; }
    if (c >= 0xC0 && c != 0xD7 && c != 0xF7) {
        char b = acc_base[c - 0xC0];
        w->up = c < 0xDF;
        w->acc = acc_kind[c - 0xC0];
        if (b == 1) { w->p = 0x80; w->p2 = 0x80 + 'e' - 'a'; return; }    /* ae */
        if (b == 2) { w->p = w->p2 = 0x80 + 's' - 'a'; w->up = 0; return; }  /* ss */
        if (b == 3) { w->p = 0x80 + 't' - 'a'; w->p2 = 0x80 + 'h' - 'a'; return; }
        w->p = 0x80 + b - 'a';
        return;
    }
    w->p = c < 0x80 ? 1 + c : 0x20 + (c & 0x3F);   /* Zeichen < Ziffern */
}
#define NF_CASE  1
#define NF_NONSP 2
#define NF_SYMB  4
/* Folge der Gewichte einer Stufe: lv 1..3, n Zeichen (wird gestutzt) */
static WORD keyseq(LPCSTR s, short n, DWORD fl, int lv, BYTE *o, WORD max)
{
    WORD k = 0;
    struct cw w;
    while (n-- > 0 && k < max) {
        cweight((BYTE)*s++, &w);
        if (w.p == W_IGN || ((fl & NF_SYMB) && w.p < 0x60))
            continue;
        if (lv == 1) {
            o[k++] = w.p;
            if (w.p2 && k < max)
                o[k++] = w.p2;
        } else {                                /* Ligatur: zwei Stellen */
            o[k++] = lv == 2 ? w.acc : w.up;
            if (w.p2 && k < max)
                o[k++] = lv == 2 ? w.acc : w.up;
        }
    }
    return k;
}
static short slen(LPCSTR s, short n)
{
    return n < 0 ? (short)fstrlen(s) : n;
}
short API CompareStringA(DWORD lc, DWORD fl, LPCSTR a, short na, LPCSTR b, short nb)
{
    static BYTE ka[256], kb[256];
    WORD la, lb, i;
    int lv;
    (void)lc;
    if (!a || !b)
        return 0;
    na = slen(a, na); nb = slen(b, nb);
    for (lv = 1; lv <= 4; lv++) {
        if ((lv == 2 && (fl & NF_NONSP)) || (lv == 3 && (fl & NF_CASE)))
            continue;
        if (lv == 4) {                          /* Bindestrich/Apostroph */
            if (fl & NF_SYMB)
                break;
            la = lb = 0;
            for (i = 0; i < (WORD)na; i++) if (a[i] == '-' || a[i] == '\'') la++;
            for (i = 0; i < (WORD)nb; i++) if (b[i] == '-' || b[i] == '\'') lb++;
            if (la != lb)
                return la < lb ? 1 : 3;
            break;
        }
        la = keyseq(a, na, fl, lv, ka, sizeof(ka));
        lb = keyseq(b, nb, fl, lv, kb, sizeof(kb));
        for (i = 0; i < la && i < lb; i++)
            if (ka[i] != kb[i])
                return ka[i] < kb[i] ? 1 : 3;
        if (la != lb)
            return la < lb ? 1 : 3;
    }
    return 2;
}

/* ---- Abbilden --------------------------------------------------------- */
#define LCMAP_LOWERCASE 0x100
#define LCMAP_UPPERCASE 0x200
#define LCMAP_SORTKEY   0x400
short API LCMapStringA(DWORD lc, DWORD fl, LPCSTR s, short n, LPSTR d, short nd)
{
    static BYTE k[256];
    WORD l, i;
    int lv;
    (void)lc;
    if (!s || n == 0)
        return 0;
    if (fl & LCMAP_SORTKEY) {                   /* Stufen, je mit 01 getrennt */
        if (n < 0)
            n = fstrlen(s);                     /* ohne die Null         */
        if (!nd)
            return 0;                           /* wie Microsoft: keine Groesse */
        l = 0;
        for (lv = 1; lv <= 3; lv++) {
            if (lv > 1)
                k[l++] = 1;
            if ((lv == 2 && (fl & NF_NONSP)) || (lv == 3 && (fl & NF_CASE)))
                continue;
            l += keyseq(s, n, fl, lv, k + l, (WORD)(sizeof(k) - 4 - l));
        }
        k[l++] = 0;
        if ((WORD)nd < l || !d)
            return 0;
        fmemcpy(d, k, l);
        return l;
    }
    if (n < 0)
        n = fstrlen(s) + 1;
    if (!nd)
        return n;
    if (nd < n || !d)
        return 0;
    for (i = 0; i < (WORD)n; i++)
        d[i] = s[i];
    if (fl & LCMAP_UPPERCASE)
        AnsiUpperBuff(d, n);
    else if (fl & LCMAP_LOWERCASE)
        AnsiLowerBuff(d, n);
    return n;
}

/* GetStringTypeA (7): Zeichenart wie CT_CTYPE1 */
BOOL API GetStringTypeA(DWORD lc, DWORD t, LPCSTR s, short n, WORD FAR *o)
{
    short i;
    (void)lc;
    if (!s || !o || t != 1)
        return 0;
    n = slen(s, n);
    for (i = 0; i < n; i++) {
        BYTE c = (BYTE)s[i];
        WORD v = 0;
        struct cw w;
        cweight(c, &w);
        if (c >= '0' && c <= '9') v |= 0x04 | 0x80;              /* DIGIT, XDIGIT */
        if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) v |= 0x80;
        if (w.p >= 0x80) { v |= 0x100 | (w.up ? 0x01 : 0x02); }  /* ALPHA, UPPER/LOWER */
        if (c == ' ' || (c >= 9 && c <= 13)) v |= 0x08 | (c == ' ' || c == 9 ? 0x40 : 0);
        if (c < 0x20 || c == 0x7F) v |= 0x20;                     /* CNTRL */
        if (!(v & 0x12D) && c > 0x20 && c != 0x7F) v |= 0x10;     /* PUNCT */
        o[i] = v;
    }
    return 1;
}

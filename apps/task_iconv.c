/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ICONV.EXE - Zeichensatz von Texten umsetzen, Bedienung wie iconv von
 * Linux (eigene Umsetzung):
 *   ICONV [-f von] [-t nach] [-c] [-u|-d] [-o Ausgabe] [Datei...]
 * Ohne -f wird die Art erkannt (txtkind.h), ohne -t gilt die Codepage des
 * Systems. Was es dort nicht gibt, bekommt einen aehnlichen Ersatz ("..."
 * statt des Auslassungszeichens), sonst "?". -u/-d setzen die Zeilenenden.
 * Codepages 437 und 850 sind eingebaut, die uebrigen stehen in den
 * Zeichensaetzen \DOS\SYSTEM\CPnnn.FNT (tools/mkcp.py: ab 6144 128 Worte).
 */
#include "fapi.h"
#include "util.h"
#define PROG "ICONV"
#define TA_FILES
#include "targ.h"
#include "textin.h"
#include "txtkind.h"

#define E_UTF8   1                      /* sonst Codepage in tab[]       */
#define E_UTF16  2                      /* mit Kennung am Anfang         */
#define E_UTF16L 3
#define E_UTF16B 4
#define E_ASCII  5
#define E_CP     6

struct enc {
    int kind;
    unsigned short tab[128];            /* Unicode der Zeichen 80h-FFh   */
};
static struct enc from, to;
static unsigned hout = STDOUT, badn;
static int o_c, eol, rc, auto_f = 1, werr, last_cr;
static char oname[FAPI_PATHLEN];

static const unsigned short cp437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

static const unsigned short cp850u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00F8, 0x00A3, 0x00D8, 0x00D7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x00AE, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x00C1, 0x00C2, 0x00C0,
    0x00A9, 0x2563, 0x2551, 0x2557, 0x255D, 0x00A2, 0x00A5, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x00E3, 0x00C3,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x00A4,
    0x00F0, 0x00D0, 0x00CA, 0x00CB, 0x00C8, 0x0131, 0x00CD, 0x00CE,
    0x00CF, 0x2518, 0x250C, 0x2588, 0x2584, 0x00A6, 0x00CC, 0x2580,
    0x00D3, 0x00DF, 0x00D4, 0x00D2, 0x00F5, 0x00D5, 0x00B5, 0x00FE,
    0x00DE, 0x00DA, 0x00DB, 0x00D9, 0x00FD, 0x00DD, 0x00AF, 0x00B4,
    0x00AD, 0x00B1, 0x2017, 0x00BE, 0x00B6, 0x00A7, 0x00F7, 0x00B8,
    0x00B0, 0x00A8, 0x00B7, 0x00B9, 0x00B3, 0x00B2, 0x25A0, 0x00A0
};

/* Windows-1252, 80h-9Fh; der Rest ist gleich Unicode */
static const unsigned short w1252u[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
};

static void usage(void)
{
    puts("Setzt den Zeichensatz von Texten um (wie iconv von Linux).\r\n\r\n"
         "ICONV [-f von] [-t nach] [-c] [-u|-d] [-o Ausgabe] [Datei...]\r\n\r\n"
         "  -f  Zeichensatz der Eingabe (sonst wird er erkannt)\r\n"
         "  -t  Zeichensatz der Ausgabe (Vorgabe: Codepage des Systems)\r\n"
         "  -c  Zeichen ohne Entsprechung weglassen statt ersetzen\r\n"
         "  -u  Zeilenenden LF (Unix)      -d  Zeilenenden CR LF (DOS)\r\n"
         "  -l  Zeichens\x84tze zeigen\r\n\r\n"
         "Beispiele: ICONV LIESMICH.TXT > LIES.TXT     ICONV -t UTF-8 -u BRIEF.TXT -o B.TXT\r\n");
}

static void list(void)
{
    puts("UTF-8  UTF-16 (LE, BE)  ASCII\r\n"
         "ISO-8859-1 (LATIN1)  ISO-8859-15  WINDOWS-1252 (ANSI)\r\n"
         "CP437  CP737  CP850  CP852  CP857  CP858  CP860  CP863  CP865  CP866\r\n");
}

/* s beginnt mit k (ohne Gross/klein, ohne - und _)? -> Rest */
static const char *pre(const char *s, const char *k)
{
    while (*k) {
        while (*s == '-' || *s == '_')
            s++;
        if (up(*s++) != *k++)
            return 0;
    }
    while (*s == '-' || *s == '_')
        s++;
    return s;
}

static int cp_table(struct enc *e, unsigned cp)
{
    static char fn[24];
    static const char nm[] = "?:\\DOS\\SYSTEM\\CP";
    unsigned i, h, d, k;
    unsigned long at = 6144;

    e->kind = E_CP;
    if (cp == 437 || cp == 850 || cp == 1252 || cp == 28591 || cp == 28605) {
        for (i = 0; i < 128; i++)
            e->tab[i] = cp == 437 ? cp437u[i] : cp == 850 ? cp850u[i] :
                        cp == 1252 && i < 32 ? w1252u[i] : 0x80 + i;
        if (cp == 28605) {
            e->tab[0x24] = 0x20AC; e->tab[0x26] = 0x160; e->tab[0x28] = 0x161;
            e->tab[0x34] = 0x17D; e->tab[0x38] = 0x17E; e->tab[0x3C] = 0x152;
            e->tab[0x3D] = 0x153; e->tab[0x3E] = 0x178;
        }
        return 0;
    }
    for (i = 0; nm[i]; i++)
        fn[i] = nm[i];
    k = i;
    if (cp < 100 || cp > 999)
        return 1;
    for (d = 100; d; d = d == 100 ? 10 : d == 10 ? 1 : 0)
        fn[k++] = (char)('0' + cp / d % 10);
    fn[k] = 0;
    scat(fn, ".FNT", sizeof(fn));
    fn[0] = 'C';                        /* Startlaufwerk steht in COMSPEC */
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", ta_v, sizeof(ta_v))) && ta_v[1] == ':')
        fn[0] = ta_v[0];
    h = DosOpen(fn);
    if (FAPI_FAILED(h))
        return 1;
    i = DosSeek(h, &at) || DosRead(h, e->tab, 256) != 256;
    DosClose(h);
    return i;
}

static void choose(struct enc *e, const char *s)
{
    const char *r = s;
    unsigned v = 0;
    int bad = 0;
    if ((r = pre(s, "UTF")) != 0) {
        bad = 1;
        if (r[0] == '8' && !r[1])
            e->kind = E_UTF8, bad = 0;
        else if (r[0] == '1' && r[1] == '6') {
            r += 2;
            while (*r == '-')
                r++;
            bad = *r && !same(r, "LE") && !same(r, "BE");
            e->kind = !*r ? E_UTF16 : up(*r) == 'L' ? E_UTF16L : E_UTF16B;
        }
    } else if (pre(s, "ASCII") || pre(s, "USASCII"))
        e->kind = E_ASCII;
    else if (pre(s, "ANSI"))
        bad = cp_table(e, 1252);
    else if (pre(s, "LATIN1") || ((r = pre(s, "ISO8859")) != 0 && r[0] == '1' && !r[1]))
        bad = cp_table(e, 28591);
    else if (r && r[0] == '1' && r[1] == '5' && !r[2])
        bad = cp_table(e, 28605);
    else {
        r = pre(s, "CP");
        if (!r) r = pre(s, "WINDOWS");
        if (!r) r = pre(s, "IBM");
        if (!r) r = s;
        while (*r >= '0' && *r <= '9' && v < 6000)
            v = v * 10 + (*r++ - '0');
        bad = *r || !v || cp_table(e, v);
    }
    if (bad) {
        fail("unbekannter Zeichensatz (-l zeigt die Liste): ", s);
        DosExit(1);
    }
}

/* ---- Ausgabe ------------------------------------------------------------- */
static void obyte(unsigned c)
{
    to_buf[to_pos++] = (unsigned char)c;
    if (to_pos == sizeof(to_buf)) {
        if (DosWrite(hout, to_buf, to_pos) != to_pos)
            werr = 1;
        to_pos = 0;
    }
}

static void o16(unsigned v)
{
    if (to.kind == E_UTF16B) {
        obyte(v >> 8);
        obyte(v & 255);
    } else {
        obyte(v & 255);
        obyte(v >> 8);
    }
}

static int emit(unsigned long u)        /* 0 = gibt es dort nicht        */
{
    unsigned i, v = (unsigned)u;
    if (to.kind == E_UTF8) {
        if (u < 0x80)
            obyte(v);
        else if (u < 0x800) {
            obyte(0xC0 | (v >> 6));
            obyte(0x80 | (v & 63));
        } else if (u < 0x10000UL) {
            obyte(0xE0 | (v >> 12));
            obyte(0x80 | ((v >> 6) & 63));
            obyte(0x80 | (v & 63));
        } else {
            obyte(0xF0 | (unsigned)(u >> 18));
            obyte(0x80 | ((unsigned)(u >> 12) & 63));
            obyte(0x80 | ((v >> 6) & 63));
            obyte(0x80 | (v & 63));
        }
        return 1;
    }
    if (to.kind >= E_UTF16 && to.kind <= E_UTF16B) {
        if (u >= 0x10000UL) {
            u -= 0x10000UL;
            o16(0xD800U | (unsigned)(u >> 10));
            o16(0xDC00U | ((unsigned)u & 0x3FF));
        } else
            o16(v);
        return 1;
    }
    if (u < 0x80) {
        obyte(v);
        return 1;
    }
    if (to.kind == E_CP && u < 0x10000UL)
        for (i = 0; i < 128; i++)
            if (to.tab[i] == v) {
                obyte(0x80 + i);
                return 1;
            }
    return 0;
}

static const struct { unsigned short u; char s[6]; } subst[] = {
    { 0x00A0, " " }, { 0x00A9, "(C)" }, { 0x00AE, "(R)" }, { 0x00B7, "*" }, { 0x00D7, "x" },
    { 0x00C4, "Ae" }, { 0x00D6, "Oe" }, { 0x00DC, "Ue" }, { 0x00E4, "ae" }, { 0x00F6, "oe" },
    { 0x00FC, "ue" }, { 0x00DF, "ss" }, { 0x1E9E, "SS" }, { 0x0152, "OE" }, { 0x0153, "oe" },
    { 0x2010, "-" }, { 0x2011, "-" }, { 0x2012, "-" }, { 0x2013, "-" }, { 0x2014, "-" },
    { 0x2018, "'" }, { 0x2019, "'" }, { 0x201A, "," }, { 0x201C, "\"" }, { 0x201D, "\"" },
    { 0x201E, "\"" }, { 0x2022, "*" }, { 0x2026, "..." }, { 0x2039, "<" }, { 0x203A, ">" },
    { 0x00AB, "\"" }, { 0x00BB, "\"" }, { 0x20AC, "EUR" }, { 0x2122, "(TM)" }, { 0x2190, "<-" },
    { 0x2192, "->" }, { 0x2194, "<->" }, { 0x2212, "-" }, { 0x2260, "!=" }, { 0x2264, "<=" },
    { 0x2265, ">=" }, { 0x202F, " " }, { 0x2009, " " }, { 0x200B, "" }, { 0xFEFF, "" }
};

static void out(unsigned long u)
{
    unsigned i;
    const char *s;
    if (eol) {                          /* CR LF, LF, CR -> eine Art     */
        if (u == '\n' || u == '\r') {
            if (u == '\n' && last_cr) {
                last_cr = 0;
                return;
            }
            last_cr = u == '\r';
            if (eol == 'd')
                emit('\r');
            emit('\n');
            return;
        }
        last_cr = 0;
    }
    if (emit(u))
        return;
    if (u < 0x10000UL)
        for (i = 0; i < sizeof(subst) / sizeof(subst[0]); i++)
            if (subst[i].u == (unsigned)u) {
                if (!o_c)
                    for (s = subst[i].s; *s; s++)
                        emit((unsigned char)*s);
                return;
            }
    badn++;
    if (!o_c)
        emit('?');
}

/* ---- Eingabe ------------------------------------------------------------- */
static unsigned wv;
static int get16(int be)                /* 0 = Ende; Ergebnis in wv      */
{
    int a = ti_get(), b = ti_get();
    if (a < 0 || b < 0)
        return 0;
    wv = be ? (unsigned)a << 8 | (unsigned)b : (unsigned)b << 8 | (unsigned)a;
    return 1;
}

static void utf16(int kind)
{
    unsigned hi = 0;
    int be = kind == E_UTF16B, first = 1;
    while (get16(be)) {
        if (first) {
            first = 0;
            if (wv == 0xFFFEU) {        /* andere Reihenfolge            */
                be = !be;
                continue;
            }
            if (wv == 0xFEFFU)
                continue;
        }
        if (wv >= 0xD800U && wv < 0xDC00U) {
            if (hi)
                out(0xFFFD);
            hi = wv;
        } else if (wv >= 0xDC00U && wv < 0xE000U) {
            if (hi)
                out(0x10000UL + ((unsigned long)(hi & 0x3FF) << 10) + (wv & 0x3FF));
            else
                out(0xFFFD);
            hi = 0;
        } else {
            if (hi)
                out(0xFFFD);
            hi = 0;
            out(wv);
        }
    }
}

static void utf8(void)
{
    int c = ti_get(), n, first = 1;
    unsigned long u, min;
    while (c >= 0) {
        if (c < 0x80) {
            out((unsigned long)c);
            c = ti_get();
            first = 0;
            continue;
        }
        n = c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 0;
        u = (unsigned)c & (0x3F >> n);
        min = n == 2 ? 0x800 : n == 3 ? 0x10000UL : 0;
        if (!n) {
            out(0xFFFD);
            c = ti_get();
            continue;
        }
        while (n && (c = ti_get()) >= 0 && (c & 0xC0) == 0x80) {
            u = (u << 6) | ((unsigned)c & 63);
            n--;
        }
        if (n || u < min || u > 0x10FFFFUL || (u >= 0xD800U && u < 0xE000U)) {
            out(0xFFFD);
            if (n)
                continue;               /* c gehoert schon zum naechsten */
        } else if (!(first && u == 0xFEFFU))
            out(u);
        first = 0;
        c = ti_get();
    }
}

static void one(const char *name)
{
    unsigned h = open_in(name);
    int c, k;
    if (FAPI_FAILED(h)) {
        rc = 1;
        return;
    }
    ti_open(h);
    if (auto_f) {
        if (ti_get() >= 0)
            ti_pos = 0;                 /* der Puffer steht wieder am Anfang */
        k = txt_kind(ti_buf, ti_len, ti_len < sizeof(ti_buf));
        if (k == TK_UTF8)
            from.kind = E_UTF8;
        else if (k == TK_UTF16L || k == TK_UTF16B)
            from.kind = E_UTF16;
        else
            cp_table(&from, k == TK_ANSI ? 1252 : DosGetCp());
    }
    last_cr = 0;
    if (from.kind == E_UTF8)
        utf8();
    else if (from.kind >= E_UTF16 && from.kind <= E_UTF16B)
        utf16(from.kind);
    else
        while ((c = ti_get()) >= 0)
            out(c < 0x80 ? (unsigned long)c : from.kind == E_ASCII ? 0xFFFDUL : from.tab[c - 0x80]);
    if (h != STDIN)
        DosClose(h);
}

/* oname auch als Eingabe genannt? DosCreate wuerde sie leeren */
static int is_input(void)
{
    static char a[FAPI_PATHLEN], b[FAPI_PATHLEN];
    unsigned i, k;
    char *p, *q;
    if (abs_path(oname, a))
        return 0;
    p = base_name(a);
    for (i = 0; i < nops; i++) {
        if (abs_path(op(i), b))
            continue;
        q = base_name(b);
        if (p - a != q - b || !(has_wild(q) ? match(p, q) : same(p, q)))
            continue;
        for (q = a, k = 0; q < p && up(*q) == up(b[k]); q++, k++)
            ;
        if (q == p)                     /* auch der Ordner ist derselbe  */
            return 1;
    }
    return 0;
}

void main(void)
{
    char o;
    int have_t = 0;

    ta_open();
    while ((o = opt_next("f:t:cudo:l")) != 0)
        switch (o) {
        case 'f': choose(&from, opt_arg); auto_f = 0; break;
        case 't': choose(&to, opt_arg); have_t = 1; break;
        case 'c': o_c = 1; break;
        case 'u': case 'd': eol = o; break;
        case 'o': scopy(oname, opt_arg, sizeof(oname)); break;
        case 'l': list(); return;
        }
    if (!have_t && cp_table(&to, DosGetCp()))
        cp_table(&to, 437);
    if (oname[0] && is_input()) {
        fail("Ausgabe ist zugleich Eingabe: ", oname);
        DosExit(1);
    }
    if (oname[0]) {
        hout = DosCreate(oname);
        if (FAPI_FAILED(hout)) {
            fail("kann nicht angelegt werden: ", oname);
            DosExit(1);
        }
    }
    if (to.kind == E_UTF16)
        o16(0xFEFFU);
    each_file(one);
    if (to_pos && DosWrite(hout, to_buf, to_pos) != to_pos)
        werr = 1;
    if (hout != STDOUT && FAPI_FAILED(DosClose(hout)))
        werr = 1;
    if (werr) {
        fail("Schreibfehler (Datentr\x84ger voll?)", "");
        rc = 1;
    }
    if (badn) {
        fail("Zeichen ohne Entsprechung in der Ausgabe", "");
        rc = 1;
    }
    DosExit(rc);
}

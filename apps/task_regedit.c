/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * REGEDIT.EXE - Registrierungs-Editor (docs/REGEDIT.md), eigener Code.
 *
 *   REGEDIT                       Baum ansehen und bearbeiten: in der
 *                                 Oberflaeche als Fenster (regedit_g.c),
 *                                 sonst im Textmodus (/T erzwingt ihn)
 *   REGEDIT [/S] Datei.REG [...]  Dateien eintragen (/S ohne Meldung)
 *   REGEDIT /E Datei.REG [Pfad]   ausgeben, ohne Pfad alles
 *   REGEDIT /D Pfad               Schluessel samt Inhalt loeschen
 *   /V (Windows 3.1) wird angenommen und wirkt wie ohne Schalter.
 *
 * Alles geht ueber apps/regcli.c an den Dienst REGSRV.EXE; REGEDIT hat
 * keinen eigenen Baum. Gruppenrichtlinie DisableRegistryTools wie NT:
 * 1 sperrt alles, 2 laesst /S zu.
 *
 * Diese Datei: gemeinsamer Kern (regedit.h), Kommandozeile, Textmodus.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"
#include "regedit.h"

typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef unsigned long  DWORD;
#define FAR __far

WORD rc_to_u(BYTE c);
BYTE rc_from_u(WORD c);
short GuiInit(const char *name);        /* atgui.h (Typen dort doppelt) */

/* ======================================================================
   Kern
   ====================================================================== */
struct rn FAR *re_node;
char FAR *re_npool;
unsigned re_nn;
static unsigned npfill;
#define NPOOL   60000u

struct rv_ FAR *re_val;
char FAR *re_vpool;
unsigned re_nv;
static unsigned vpfill;
#define VPOOL   60000u
#define VTEXT   100                     /* Daten als Text in der Liste    */
WORD re_dsel, re_esel;
int re_gui;

static char nbuf[RE_NAME], pbuf[RE_PATH], tbuf[160];

static const char *const rlong[NROOT] = {
    "HKEY_CLASSES_ROOT", "HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE",
    "HKEY_USERS", "HKEY_CURRENT_CONFIG"
};
static const HKEY_T rkey[NROOT] = {
    HKEY_CLASSES_ROOT, HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE,
    HKEY_USERS, HKEY_CURRENT_CONFIG
};
const char *const re_tname[12] = {
    "REG_NONE", "REG_SZ", "REG_EXPAND_SZ", "REG_BINARY", "REG_DWORD",
    "REG_DWORD_BIG_ENDIAN", "REG_LINK", "REG_MULTI_SZ", 0, 0, 0, "REG_QWORD"
};

/* Texte stehen in CP437; in der Oberflaeche (ANSI) Umlaute umsetzen */
static const char *lit(const char *s)
{
    static char b[64];
    unsigned i;
    if (!re_gui)
        return s;
    for (i = 0; s[i] && i < sizeof(b) - 1; i++) {
        BYTE c = (BYTE)s[i];
        b[i] = (char)(c == 0x84 ? 0xE4 : c == 0x94 ? 0xF6 : c == 0x81 ? 0xFC :
                      c == 0x8E ? 0xC4 : c == 0x99 ? 0xD6 : c == 0x9A ? 0xDC :
                      c == 0xE1 ? 0xDF : c);
    }
    b[i] = 0;
    return b;
}

static void fmove(void FAR *d, const void FAR *s, unsigned n)
{
    char FAR *dd = (char FAR *)d;
    const char FAR *ss = (const char FAR *)s;
    if (dd < ss)
        while (n--)
            *dd++ = *ss++;
    else
        while (n--)
            dd[n] = ss[n];
}

static unsigned fslen(const char FAR *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

void re_fname(char FAR *s, char *d, unsigned max)
{
    unsigned i;
    for (i = 0; s[i] && i + 1 < max; i++)
        d[i] = s[i];
    d[i] = 0;
}

static int fsame(const char FAR *a, const char *b)  /* ganz, ohne Gross/klein */
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return !*a && !*b;
}

/* Zahlen ohne 32-Bit-Division */
static char *u2s(DWORD v, char *o)
{
    static const DWORD pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, d, any = 0;
    for (i = 0; i < 10; i++) {
        for (d = 0; v >= pw[i]; d++)
            v -= pw[i];
        if (d || any || i == 9) {
            *o++ = (char)('0' + d);
            any = 1;
        }
    }
    *o = 0;
    return o;
}

static char *hx(DWORD v, int dig, char *o)
{
    int i;
    for (i = dig - 1; i >= 0; i--, v >>= 4)
        o[i] = "0123456789abcdef"[(WORD)v & 15];
    o[dig] = 0;
    return o + dig;
}

/* ---- Speicher und Namenspool ----------------------------------------- */
static WORD seg(unsigned n)
{
    WORD s = DosAllocSeg(n);
    return FAPI_FAILED(s) ? 0 : s;
}

int re_init(void)
{
    WORD a = seg(RE_NNODE * sizeof(struct rn)), b = seg(NPOOL),
         c = seg(RE_NVAL * sizeof(struct rv_)), d = seg(VPOOL),
         e = seg(0), f = seg(RE_EMAX + 16);
    if (!a || !b || !c || !d || !e || !f)
        return -1;
    re_node = (struct rn FAR *)MK_FP(a, 0);
    re_npool = (char FAR *)MK_FP(b, 0);
    re_val = (struct rv_ FAR *)MK_FP(c, 0);
    re_vpool = (char FAR *)MK_FP(d, 0);
    re_dsel = e;
    re_esel = f;
    re_roots();
    return 0;
}

/* Pool voll: Namen der sichtbaren Knoten neu ablegen. Beim Aufklappen
   (re_expand) ist hinter den schon gelesenen Kindern eine Luecke, die
   Knoten dahinter liegen um sie verschoben */
static unsigned gap_a, gap_e, gap_n;
static void np_compact(void)
{
    WORD s = seg(NPOOL), i, n1 = re_nn;
    char FAR *n;
    unsigned f = 0, l;
    if (!s)
        return;
    n = (char FAR *)MK_FP(s, 0);
    if (gap_e)
        n1 = gap_n;
    for (i = 0; i < n1; i++) {
        if (i >= gap_a && i < gap_e)
            continue;
        l = fslen(re_npool + re_node[i].name) + 1;
        fmove(n + f, re_npool + re_node[i].name, l);
        re_node[i].name = f;
        f += l;
    }
    DosFreeSeg(FP_SEG(re_npool));
    re_npool = n;
    npfill = f;
}

static WORD np_add(const char *s)       /* -> Stelle, 0xFFFF voll        */
{
    unsigned l = slen(s) + 1, at;
    if (npfill + l > NPOOL)
        np_compact();
    if (npfill + l > NPOOL)
        return 0xFFFF;
    at = npfill;
    fmove(re_npool + at, s, l);
    npfill += l;
    return at;
}

const char FAR *re_nm(unsigned i) { return re_npool + re_node[i].name; }

void re_roots(void)
{
    unsigned i;
    npfill = 0;
    for (i = 0; i < NROOT; i++) {
        re_node[i].name = (WORD)np_add(rlong[i]);
        re_node[i].depth = 0;
        re_node[i].fl = RN_KIDS;
    }
    re_nn = NROOT;
    re_nv = 0;
}

unsigned re_parent(unsigned i)
{
    BYTE d = re_node[i].depth;
    if (!d)
        return 0xFFFF;
    while (i && re_node[i].depth >= d)
        i--;
    return i;
}

static unsigned rootof(unsigned i)       /* Nummer des Hauptschluessels  */
{
    unsigned r;
    while (re_node[i].depth)
        i = re_parent(i);
    for (r = 0; r < NROOT; r++)
        if (fsame(re_nm(i), rlong[r]))
            return r;
    return 0;
}

void re_path(unsigned i, char *buf)
{
    WORD st[64], n = 0, l = 0, k;
    for (;;) {
        if (n < 64)
            st[n++] = i;
        if (!re_node[i].depth)
            break;
        i = re_parent(i);
    }
    while (n--) {
        const char FAR *s = re_nm(st[n]);
        if (l && l + 1 < RE_PATH)
            buf[l++] = '\\';
        for (k = 0; s[k] && l + 1 < RE_PATH; k++)
            buf[l++] = s[k];
    }
    buf[l] = 0;
}

/* Pfad ohne Hauptschluessel (alles hinter dem ersten \) */
static const char *rest_of(const char *p)
{
    while (*p && *p != '\\')
        p++;
    return *p ? p + 1 : p;
}

long re_open(unsigned i, DWORD opt, HKEY_T *h)
{
    re_path(i, pbuf);
    return rc_open(rkey[rootof(i)], rest_of(pbuf), opt, h);
}

int re_expand(unsigned i)
{
    HKEY_T h;
    struct rc_info ri;
    DWORD k, n;
    unsigned at = i + 1, got = 0;
    long e;
    if (re_node[i].fl & RN_OPEN)
        return 0;
    if ((e = re_open(i, 0, &h)) != 0)
        return (int)e;
    if ((e = rc_info(h, &ri)) != 0)
        return (int)e;
    n = ri.nsub;
    if (n + re_nn > RE_NNODE)
        return (int)ERROR_OUTOFMEMORY;
    fmove(&re_node[at + (unsigned)n], &re_node[at], (re_nn - at) * sizeof(struct rn));
    gap_e = at + (unsigned)n;
    gap_n = re_nn + (unsigned)n;
    for (k = 0; k < n; k++) {
        WORD o;
        BYTE fl = 0;
        if (rc_enumkey(h, k, nbuf, sizeof(nbuf), 0))
            break;
        gap_a = at + got;
        if ((o = np_add(nbuf)) == 0xFFFF)
            break;
        if (rc_kflags & 0x100)
            fl |= RN_KIDS;
        if (rc_kflags & 4)
            fl |= RN_LINK | RN_KIDS;
        if (rc_kflags & 2)
            fl |= RN_VOL;
        re_node[at + got].name = (WORD)o;
        re_node[at + got].depth = (BYTE)(re_node[i].depth + 1);
        re_node[at + got].fl = fl;
        got++;
    }
    gap_a = gap_e = 0;
    if (got < (unsigned)n)              /* weniger als gemeldet           */
        fmove(&re_node[at + got], &re_node[at + (unsigned)n],
              (re_nn - at) * sizeof(struct rn));
    re_nn += got;
    re_node[i].fl |= RN_OPEN;
    if (!got)
        re_node[i].fl &= ~RN_KIDS;
    else
        re_node[i].fl |= RN_KIDS;
    return 0;
}

void re_collapse(unsigned i)
{
    unsigned j = i + 1;
    BYTE d = re_node[i].depth;
    while (j < re_nn && re_node[j].depth > d)
        j++;
    fmove(&re_node[i + 1], &re_node[j], (re_nn - j) * sizeof(struct rn));
    re_nn -= j - i - 1;
    re_node[i].fl &= ~RN_OPEN;
}

void re_reload(unsigned i)
{
    if (re_node[i].fl & RN_OPEN) {
        re_collapse(i);
        re_expand(i);
    } else {
        HKEY_T h;
        struct rc_info ri;
        re_node[i].fl &= ~RN_KIDS;
        if (!re_open(i, 0, &h) && !rc_info(h, &ri) && ri.nsub)
            re_node[i].fl |= RN_KIDS;
    }
}

/* Kind von i mit Namen nm (i muss aufgeklappt sein) */
static unsigned child_named(unsigned i, const char *nm)
{
    unsigned j;
    BYTE d = re_node[i].depth;
    for (j = i + 1; j < re_nn && re_node[j].depth > d; j++)
        if (re_node[j].depth == d + 1 && fsame(re_nm(j), nm))
            return j;
    return 0xFFFF;
}

unsigned re_goto(const char *path)
{
    HKEY_T rk;
    const char FAR *rest;
    unsigned r, i, cur = 0, n;
    char part[RE_NAME];
    if (rc_root(path, &rk, &rest) < 0)
        return 0;
    for (r = 0; r < NROOT && rkey[r] != rk; r++)
        ;
    for (i = 0, n = 0; i < re_nn; i++)  /* r-te Wurzel                   */
        if (!re_node[i].depth && n++ == r) {
            cur = i;
            break;
        }
    while (*rest == '\\')
        rest++;
    while (*rest) {
        unsigned k = 0, c;
        while (*rest && *rest != '\\') {
            if (k + 1 < sizeof(part))
                part[k++] = *rest;
            rest++;
        }
        part[k] = 0;
        while (*rest == '\\')
            rest++;
        if (re_expand(cur))
            break;
        c = child_named(cur, part);
        if (c == 0xFFFF)
            break;
        cur = c;
    }
    return cur;
}

/* ---- Werte als Text -------------------------------------------------- */
void re_type(DWORD t, char *d)
{
    if (t < 12 && re_tname[(WORD)t])
        scopy(d, re_tname[(WORD)t], 24);
    else {
        d[0] = '0'; d[1] = 'x';
        hx(t, 8, d + 2);
    }
}

static int is_str(DWORD t)
{
    return t == REG_SZ || t == REG_EXPAND_SZ || t == REG_MULTI_SZ || t == REG_LINK;
}

/* kurze Anzeige wie Regedit von NT */
static void short_text(DWORD t, unsigned n, char *o, unsigned max)
{
    const BYTE FAR *d = RE_DATA;
    unsigned i, k = 0;
    if (is_str(t)) {
        const WORD FAR *w = (const WORD FAR *)d;
        for (i = 0; i < n / 2 && k + 1 < max; i++) {
            if (!w[i]) {
                if (t != REG_MULTI_SZ || i + 1 >= n / 2 || !w[i + 1])
                    break;
                o[k++] = ' ';
                continue;
            }
            o[k++] = (char)rc_from_u(w[i]);
        }
        o[k] = 0;
    } else if ((t == REG_DWORD || t == REG_DWORD_BIG_ENDIAN) && n == 4) {
        DWORD v = *(const DWORD FAR *)d;
        char *p = o;
        if (t == REG_DWORD_BIG_ENDIAN)
            v = (v >> 24) | ((v >> 8) & 0xFF00UL) | ((v << 8) & 0xFF0000UL) | (v << 24);
        *p++ = '0'; *p++ = 'x';
        p = hx(v, 8, p);
        *p++ = ' '; *p++ = '(';
        p = u2s(v, p);
        *p++ = ')';
        *p = 0;
    } else if (t == REG_QWORD && n == 8) {
        char *p = o;
        *p++ = '0'; *p++ = 'x';
        p = hx(((const DWORD FAR *)d)[1], 8, p);
        hx(((const DWORD FAR *)d)[0], 8, p);
    } else if (!n) {
        scopy(o, lit("(Bin\x84rwert der L\x84nge Null)"), max);
    } else {
        for (i = 0; i < n && k + 4 < max; i++) {
            hx(d[i], 2, o + k);
            k += 2;
            o[k++] = ' ';
        }
        if (k)
            k--;
        o[k] = 0;
    }
}

static WORD vp_add(const char *s)       /* 0xFFFF = voll                 */
{
    unsigned l = slen(s) + 1, at = vpfill;
    if (vpfill + l > VPOOL)
        return 0xFFFF;
    fmove(re_vpool + at, s, l);
    vpfill += l;
    return at;
}

const char FAR *re_vn(unsigned v) { return re_vpool + re_val[v].name; }
const char FAR *re_vt(unsigned v) { return re_vpool + re_val[v].text; }

long re_vload(unsigned i)
{
    HKEY_T h;
    DWORD k, t, nl, dl;
    long e;
    re_nv = 0;
    vpfill = 0;
    re_val[0].name = (WORD)vp_add("");
    re_val[0].type = REG_SZ;
    re_val[0].len = 0;
    re_val[0].set = 0;
    re_val[0].text = (WORD)vp_add(lit("(Wert nicht gesetzt)"));
    re_nv = 1;
    if ((e = re_open(i, 0, &h)) != 0)
        return e;
    for (k = 0; re_nv < RE_NVAL; k++) {
        WORD a, b;
        unsigned slot;
        nl = sizeof(nbuf);
        dl = 0xFFFFUL;
        e = rc_enumval(h, k, nbuf, &nl, &t, RE_DATA, &dl);
        if (e && e != ERROR_MORE_DATA)
            break;
        if (e == ERROR_MORE_DATA)
            scopy(tbuf, lit("(zu gro\xE1)"), sizeof(tbuf));
        else
            short_text(t, (unsigned)dl, tbuf, VTEXT);
        slot = nbuf[0] ? re_nv : 0;
        if ((a = nbuf[0] ? vp_add(nbuf) : 0) == 0xFFFF || (b = vp_add(tbuf)) == 0xFFFF)
            break;
        re_val[slot].name = (WORD)a;
        re_val[slot].text = (WORD)b;
        re_val[slot].type = t;
        re_val[slot].len = dl;
        re_val[slot].set = 1;
        if (slot)
            re_nv++;
    }
    return 0;
}

int re_vfind(const char *vname)
{
    unsigned i;
    for (i = 0; i < re_nv; i++)
        if (fsame(re_vn(i), vname))
            return (int)i;
    return -1;
}

/* ---- Daten <-> Text zum Bearbeiten ----------------------------------- */
static int crlf;                        /* REG_SZ mit \r\n: so zurueck    */

/* passt der Wert ganz ins Textfeld? Sonst schnitte das Bearbeiten ihn ab */
int re_fits(DWORD t, unsigned n)
{
    return is_str(t) ? n / 2 < RE_EMAX - 2 : n < RE_EMAX / 3 - 2;
}

int re_lines(void)                      /* mehrere Zeilen in RE_EDIT?    */
{
    char FAR *p = RE_EDIT;
    while (*p && *p != '\n')
        p++;
    return *p;
}

unsigned re_d2t(DWORD t, unsigned n, char FAR *o, unsigned max)
{
    const BYTE FAR *d = RE_DATA;
    unsigned i, k = 0;
    crlf = 0;
    if (is_str(t)) {
        const WORD FAR *w = (const WORD FAR *)d;
        for (i = 0; i < n / 2 && k + 2 < max; i++) {
            if (w[i] == '\r' && i + 1 < n / 2 && w[i + 1] == '\n') {
                crlf = 1;
                continue;
            }
            if (!w[i]) {
                if (t != REG_MULTI_SZ || i + 1 >= n / 2 || !w[i + 1])
                    break;
                o[k++] = '\n';
                continue;
            }
            o[k++] = (char)rc_from_u(w[i]);
        }
    } else if ((t == REG_DWORD && n == 4) || (t == REG_QWORD && n == 8)) {
        char b[20], *p = b;
        *p++ = '0'; *p++ = 'x';
        if (t == REG_QWORD)
            p = hx(((const DWORD FAR *)d)[1], 8, p);
        hx(((const DWORD FAR *)d)[0], 8, p);
        for (i = 0; b[i] && k + 1 < max; i++)
            o[k++] = b[i];
    } else
        for (i = 0; i < n && k + 4 < max; i++) {
            hx(d[i], 2, tbuf);
            o[k++] = tbuf[0];
            o[k++] = tbuf[1];
            o[k++] = (i & 15) == 15 ? '\n' : ' ';
        }
    while (k && !is_str(t) && (o[k - 1] == ' ' || o[k - 1] == '\n'))
        k--;
    o[k] = 0;
    return k;
}

static int hexd(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = up(c);
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Zahl (0x.. hex, sonst dezimal) nach 64 Bit (lo, hi) -> 0 ok */
static int num64(const char FAR *s, DWORD *lo, DWORD *hi)
{
    WORD w[4] = {0, 0, 0, 0};
    int hex = 0, any = 0, d, i;
    while (*s == ' ')
        s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        hex = 1, s += 2;
    for (; *s && *s != ' ' && *s != '\n' && *s != '\r'; s++) {
        DWORD c;
        d = hexd(*s);
        if (d < 0 || (!hex && d > 9))
            return -1;
        if (hex) {
            if (w[3] & 0xF000)
                return -1;
            for (i = 3; i > 0; i--)
                w[i] = (WORD)((w[i] << 4) | (w[i - 1] >> 12));
            w[0] = (WORD)((w[0] << 4) | d);
        } else {                        /* * 10 + d, wortweise           */
            c = d;
            for (i = 0; i < 4; i++) {
                DWORD x = ((DWORD)w[i] << 3) + ((DWORD)w[i] << 1) + c;
                w[i] = (WORD)x;
                c = x >> 16;
            }
            if (c)
                return -1;
        }
        any = 1;
    }
    while (*s == ' ' || *s == '\r' || *s == '\n')
        s++;
    if (!any || *s)
        return -1;
    *lo = w[0] | ((DWORD)w[1] << 16);
    *hi = w[2] | ((DWORD)w[3] << 16);
    return 0;
}

long re_t2d(DWORD t, const char FAR *s, unsigned *dlen)
{
    BYTE FAR *d = RE_DATA;
    unsigned k = 0;
    if (is_str(t)) {
        WORD FAR *w = (WORD FAR *)d;
        int bol = 1;                    /* Zeilenanfang (MULTI_SZ)       */
        for (; *s; s++) {
            if (*s == '\r')
                continue;
            if (*s == '\n' && t == REG_MULTI_SZ) {
                if (!bol)               /* leere Zeilen fallen weg (NT)  */
                    w[k++] = 0;
                bol = 1;
                continue;
            }
            if (k >= 32000u)
                return ERROR_OUTOFMEMORY;
            if (*s == '\n' && crlf)
                w[k++] = '\r';
            w[k++] = rc_to_u((BYTE)*s);
            bol = 0;
        }
        w[k++] = 0;
        if (t == REG_MULTI_SZ) {
            if (k == 1)
                k = 0;                  /* leer: nur zwei Nullen         */
            w[k++] = 0;
            if (k == 1)
                w[k++] = 0;
        }
        *dlen = k * 2;
        return 0;
    }
    if (t == REG_DWORD || t == REG_QWORD) {
        DWORD lo, hi;
        if (num64(s, &lo, &hi) || (t == REG_DWORD && hi))
            return ERROR_INVALID_PARAMETER;
        ((DWORD FAR *)d)[0] = lo;
        if (t == REG_QWORD)
            ((DWORD FAR *)d)[1] = hi;
        *dlen = t == REG_QWORD ? 8 : 4;
        return 0;
    }
    for (;;) {                          /* Hexbytes, Trenner beliebig     */
        int a, b;
        while (*s == ' ' || *s == ',' || *s == '\r' || *s == '\n' || *s == '\t')
            s++;
        if (!*s)
            break;
        a = hexd(s[0]);
        b = a < 0 ? -1 : hexd(s[1]);
        if (b < 0 || k >= 65000u)
            return ERROR_INVALID_PARAMETER;
        d[k++] = (BYTE)(a << 4 | b);
        s += 2;
    }
    *dlen = k;
    return 0;
}

long re_load_val(unsigned node, const char *vname, DWORD *t, unsigned *dlen)
{
    HKEY_T h;
    DWORD l = 0xFFFFUL;
    long e = re_open(node, 0, &h);
    if (!e)
        e = rc_query(h, vname, t, RE_DATA, &l);
    *dlen = e ? 0 : (unsigned)l;
    return e;
}

long re_store_val(unsigned node, const char *vname, DWORD t, unsigned dlen)
{
    HKEY_T h;
    long e = re_open(node, 0, &h);
    if (!e)
        e = rc_set(h, vname, t, RE_DATA, dlen);
    return e;
}

/* Schluessel mit allem darunter loeschen (Unterschluessel zuerst) */
#define DMAX 40
static long del_tree(HKEY_T h)
{
    HKEY_T hs[DMAX];
    WORD d = 0;
    long e;
    hs[0] = h;
    for (;;) {
        HKEY_T c;
        if (!rc_enumkey(hs[d], 0, nbuf, sizeof(nbuf), 0)) {
            if (d + 1 >= DMAX || (e = rc_open(hs[d], nbuf, REG_OPTION_OPEN_LINK, &c)) != 0)
                return ERROR_ACCESS_DENIED;
            hs[++d] = c;
            continue;
        }
        if (!d)
            break;
        if ((e = rc_delkey(hs[d], "")) != 0)
            return e;
        d--;
    }
    return 0;
}

long re_del_key(unsigned i)
{
    HKEY_T h;
    long e;
    if (!re_node[i].depth)
        return ERROR_ACCESS_DENIED;
    if ((e = re_open(i, REG_OPTION_OPEN_LINK, &h)) != 0)
        return e;
    if (!(re_node[i].fl & RN_LINK) && (e = del_tree(h)) != 0)
        return e;
    return rc_delkey(h, "");
}

long re_ren_val(unsigned node, const char *old, const char *nw)
{
    HKEY_T h;
    DWORD t, l = 0xFFFFUL;
    long e = re_open(node, 0, &h);
    if (e)
        return e;
    if (!rc_query(h, nw, &t, 0, 0))
        return ERROR_ALREADY_EXISTS;
    if ((e = rc_query(h, old, &t, RE_DATA, &l)) != 0 ||
        (e = rc_set(h, nw, t, RE_DATA, l)) != 0)
        return e;
    return rc_delval(h, old);
}

void re_newname(unsigned node, int key, char *buf)
{
    HKEY_T h, c;
    DWORD t;
    unsigned n;
    char *p;
    if (re_open(node, 0, &h))
        h = 0;
    for (n = 1; n < 1000; n++) {
        scopy(buf, lit(key ? "Neuer Schl\x81ssel #" : "Neuer Wert #"), RE_NAME);
        p = buf + slen(buf);
        u2s(n, p);
        if (!h || (key ? rc_open(h, buf, 0, &c) : rc_query(h, buf, &t, 0, 0)) != 0)
            return;
    }
}

/* ---- Suchen ----------------------------------------------------------- */
static const char *s_what;
static char s_name[RE_NAME];

static int has_sub(const char *s)       /* s_what in s, ohne Gross/klein */
{
    unsigned i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; s_what[j] && s[i + j] && up(s[i + j]) == up(s_what[j]); j++)
            ;
        if (!s_what[j])
            return 1;
    }
    return 0;
}

static int has_sub_w(const WORD FAR *w, unsigned n)
{
    unsigned i, j;
    for (i = 0; i < n; i++) {
        for (j = 0; s_what[j] && i + j < n && w[i + j] &&
             up((char)rc_from_u(w[i + j])) == up(s_what[j]); j++)
            ;
        if (!s_what[j])
            return 1;
    }
    return 0;
}

/* Werte eines Schluessels ab Nummer k pruefen -> 1 Treffer (s_name) */
static int s_vals(HKEY_T h, DWORD k)
{
    DWORD t, nl, dl;
    long e;
    for (;; k++) {
        nl = sizeof(s_name);
        dl = 0xFFFFUL;
        e = rc_enumval(h, k, s_name, &nl, &t, RE_DATA, &dl);
        if (e && e != ERROR_MORE_DATA)
            return 0;
        if (s_name[0] && has_sub(s_name))
            return 1;
        if (!e && is_str(t) && has_sub_w((const WORD FAR *)RE_DATA, (unsigned)dl / 2))
            return 1;
    }
}

static struct sst { HKEY_T h; DWORD idx; WORD plen; } sst[DMAX];

int re_search(const char *what, const char *from, const char *fromval,
              char *path, char *vname, int (*brk)(void))
{
    int d = 0;
    unsigned r;
    HKEY_T rk, h;
    const char FAR *rest;
    DWORD k;
    WORD l;
    static char fv[RE_NAME];            /* der Rufer nimmt oft denselben
                                           Puffer fuer fromval und vname */
    s_what = what;
    if (fromval) {
        scopy(fv, fromval, sizeof(fv));
        fromval = fv;
    }
    vname[0] = 0;
    if (!*what)
        return 0;
    /* Stapel vom Hauptschluessel bis zum Startschluessel aufbauen */
    if (rc_root(from, &rk, &rest) < 0)
        return 0;
    for (r = 0; r < NROOT && rkey[r] != rk; r++)
        ;
    sst[0].idx = r + 1;
    scopy(path, rlong[r], RE_PATH);
    l = slen(path);
    if (rc_open(rk, "", 0, &h))
        return 0;
    d = 1;
    sst[1].h = h;
    sst[1].plen = l;
    while (*rest == '\\')
        rest++;
    while (*rest && d + 1 < DMAX) {
        unsigned n = 0;
        HKEY_T c;
        while (*rest && *rest != '\\' && n + 1 < sizeof(s_name))
            s_name[n++] = *rest++;
        s_name[n] = 0;
        while (*rest == '\\')
            rest++;
        for (k = 0; !rc_enumkey(sst[d].h, k, nbuf, sizeof(nbuf), 0); k++)
            if (fsame(nbuf, s_name))
                break;
        if (rc_open(sst[d].h, s_name, 0, &c))
            break;
        sst[d].idx = k + 1;
        if (l + 1 + n < RE_PATH) {
            path[l++] = '\\';
            scopy(path + l, s_name, RE_PATH - l);
            l += n;
        }
        d++;
        sst[d].h = c;
        sst[d].plen = l;
    }
    sst[d].idx = 0;
    k = 0;                              /* Werte des Startschluessels    */
    if (fromval) {
        DWORD nl;
        DWORD t;
        for (k = 0; ; k++) {
            nl = sizeof(s_name);
            if (rc_enumval(sst[d].h, k, s_name, &nl, &t, 0, 0))
                break;
            if (fsame(s_name, fromval)) {
                k++;
                break;
            }
        }
    }
    if (s_vals(sst[d].h, k)) {
        scopy(vname, s_name, RE_NAME);
        return 1;
    }
    for (;;) {
        unsigned n;
        HKEY_T c;
        if (brk && brk())
            return -1;
        if (!d) {
            if (sst[0].idx >= NROOT)
                return 0;
            r = (unsigned)sst[0].idx++;
            if (rc_open(rkey[r], "", 0, &c))
                continue;
            scopy(path, rlong[r], RE_PATH);
            d = 1;
            sst[1].h = c;
            sst[1].idx = 0;
            sst[1].plen = slen(path);
            if (s_vals(c, 0)) {
                scopy(vname, s_name, RE_NAME);
                return 1;
            }
            continue;
        }
        if (rc_enumkey(sst[d].h, sst[d].idx, nbuf, sizeof(nbuf), 0)) {
            d--;
            continue;
        }
        sst[d].idx++;
        l = sst[d].plen;
        n = slen(nbuf);
        if (l + 1 + n >= RE_PATH)
            continue;
        path[l] = '\\';
        scopy(path + l + 1, nbuf, RE_PATH - l - 1);
        if (has_sub(nbuf))
            return 1;
        if (d + 1 >= DMAX || rc_open(sst[d].h, nbuf, 0, &c))
            continue;
        d++;
        sst[d].h = c;
        sst[d].idx = 0;
        sst[d].plen = l + 1 + n;
        if (s_vals(c, 0)) {
            scopy(vname, s_name, RE_NAME);
            return 1;
        }
    }
}

/* ======================================================================
   Kommandozeile
   ====================================================================== */
#define POL_CV "Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System"

int re_policy(void)
{
    DWORD d;
    d = rc_get_dword("HKCU\\" POL_CV, "DisableRegistryTools", 0);
    if (!d)
        d = rc_get_dword("HKLM\\" POL_CV, "DisableRegistryTools", 0);
    return (int)d;
}

static int o_silent;

static void msg(const char *a, const char *b)
{
    if (o_silent)
        return;
    puts(a);
    if (b)
        puts(b);
    puts("\r\n");
}

static void err_msg(long e, const char *what)
{
    if (o_silent)
        return;
    puts("REGEDIT: ");
    puts(what);
    puts(e == ERROR_SERVICE_NOT_ACTIVE ? " - der Dienst REGSRV l\x84\xE1t sich nicht starten.\r\n" :
         e == ERROR_FILE_NOT_FOUND ? " - nicht gefunden.\r\n" :
         e == ERROR_ACCESS_DENIED ? " - Zugriff verweigert.\r\n" :
         e == ERROR_BADKEY ? " - ung\x81ltiger Schl\x81ssel (HKLM, HKCU, HKCR, HKU, HKCC vorn).\r\n" :
         " - Fehler.\r\n");
}

/* Wort, auch in "..." */
static char *qword(char *p, char *out, unsigned max)
{
    unsigned n = 0;
    p = skip(p);
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++)
            if (n + 1 < max)
                out[n++] = *p;
        if (*p == '"')
            p++;
    } else
        for (; *p && *p != ' '; p++)
            if (n + 1 < max)
                out[n++] = *p;
    out[n] = 0;
    return skip(p);
}

static void usage(void)
{
    puts("REGEDIT - Registrierungs-Editor (Dienst REGSRV)\r\n\r\n"
         "  REGEDIT [/T]                  ansehen und bearbeiten (/T: Textmodus)\r\n"
         "  REGEDIT [/S] Datei.REG [...]  Dateien eintragen (/S: ohne Meldung)\r\n"
         "  REGEDIT /E Datei.REG [Pfad]   ausgeben (ohne Pfad: alles)\r\n"
         "  REGEDIT /D Pfad               Schl\x81ssel samt Inhalt l\x94schen\r\n\r\n"
         "Pfad: HKLM, HKCU, HKCR, HKU, HKCC (auch ausgeschrieben), z. B.\r\n"
         "HKEY_LOCAL_MACHINE\\SOFTWARE\\Classes. Formate: REGEDIT4, REGEDIT (3.1).\r\n");
}

int re_cmdline(char *args)
{
    static char w[FAPI_PATHLEN], file[FAPI_PATHLEN], keyp[RE_PATH];
    char *p = args;
    int o_e = 0, o_d = 0, nfile = 0, pol, rc = 0;
    long e;
    for (;;) {                          /* Schalter vorn                  */
        p = skip(p);
        if (*p != '/' && *p != '-')
            break;
        p = qword(p, w, sizeof(w));
        if (same(w, "/S") || same(w, "-S")) o_silent = 1;
        else if (same(w, "/E") || same(w, "-E")) o_e = 1;
        else if (same(w, "/D") || same(w, "-D")) o_d = 1;
        else if (same(w, "/?")) { usage(); return 0; }
        else if (same(w, "/V") || same(w, "/T") || same(w, "-V") || same(w, "-T"))
            ;
        else if (up(w[1]) == 'L' || up(w[1]) == 'R')
            ;                           /* Windows 95 /L: /R: - ohne Wirkung */
        else {
            usage();
            return 1;
        }
    }
    if (!*p && !o_e && !o_d)
        return -1;                      /* Oberflaeche bzw. Textmodus     */
    rc_oem(1);
    pol = re_policy();
    if (pol == 1 || (pol == 2 && (o_e || o_d || !o_silent))) {
        o_silent = 0;
        msg("Die Bearbeitung der Registrierung wurde vom Administrator deaktiviert.", 0);
        return 1;
    }
    if (o_e) {
        HKEY_T h = HKEY_ROOT_NT, rk;
        const char FAR *rest;
        p = qword(p, file, sizeof(file));
        if (!file[0]) {
            usage();
            return 1;
        }
        abs_path(file, w);
        scopy(keyp, p, sizeof(keyp));   /* Pfad darf Leerzeichen haben    */
        if (keyp[0] == '"') {
            qword(p, keyp, sizeof(keyp));
        }
        if (keyp[0]) {
            if (rc_root(keyp, &rk, &rest) < 0) {
                err_msg(ERROR_BADKEY, keyp);
                return 1;
            }
            if ((e = rc_open(rk, rest, 0, &h)) != 0) {
                err_msg(e, keyp);
                return 1;
            }
        }
        if ((e = rc_export(h, w)) != 0) {
            err_msg(e, w);
            return 1;
        }
        msg("Ausgegeben nach ", w);
        return 0;
    }
    if (o_d) {
        HKEY_T rk, h;
        const char FAR *rest;
        scopy(keyp, p, sizeof(keyp));
        if (keyp[0] == '"')
            qword(p, keyp, sizeof(keyp));
        if (rc_root(keyp, &rk, &rest) < 0 || !*rest) {
            err_msg(ERROR_BADKEY, keyp);
            return 1;
        }
        if ((e = rc_open(rk, rest, REG_OPTION_OPEN_LINK, &h)) != 0 ||
            (e = del_tree(h)) != 0 || (e = rc_delkey(h, "")) != 0) {
            err_msg(e, keyp);
            return 1;
        }
        msg("Gel\x94scht: ", keyp);
        return 0;
    }
    while (*p) {                        /* Dateien eintragen              */
        DWORD n;
        p = qword(p, file, sizeof(file));
        if (!file[0])
            break;
        if (abs_path(file, w))
            scopy(w, file, sizeof(w));
        nfile++;
        if ((e = rc_import(w, &n)) != 0) {
            err_msg(e, w);
            rc = 1;
            continue;
        }
        if (!o_silent) {
            puts("Die Daten aus ");
            puts(w);
            puts(" wurden in die Registrierung eingetragen.\r\n");
        }
    }
    return nfile ? rc : -1;
}

/* ======================================================================
   Textmodus
   ====================================================================== */
#define A_BAR       0x70
#define A_BARHOT    0x74
#define A_PANE      0x17
#define A_FRAME     0x1B
#define A_HEAD      0x1E
#define A_LINK      0x1B
#define A_CUR       0x30            /* Balken, aktive Seite            */
#define A_CURNF     0x70            /* Balken, andere Seite            */
#define A_STAT      0x30
#define A_KEYNUM    0x07
#define A_KEYTXT    0x30
#define A_DLG       0x70
#define A_FIELD     0x07
#define A_BSEL      0x1F

#define K_UP        0x48
#define K_DOWN      0x50
#define K_LEFT      0x4B
#define K_RIGHT     0x4D
#define K_HOME      0x47
#define K_END       0x4F
#define K_PGUP      0x49
#define K_PGDN      0x51
#define K_INS       0x52
#define K_DEL       0x53
#define K_F1        0x3B
#define K_F10       0x44
#define K_GPLUS     0x4E
#define K_GMINUS    0x4A
#define K_MOUSE     0xFE00

#define LW          30              /* Breite des Baums mit Rahmen     */

static unsigned R = 25;
static WORD lvb;
static BYTE dlo = 0xFF, dhi;
static int mouse, quit, act;
static volatile int shut_req;
static struct fapi_mouevent mev;
static BYTE mprev;
static unsigned tcur, ttop, vcur, vtop, vnode = 0xFFFF;
static char ttl[58];                    /* Titel (line nutzt das Zeichnen) */
static char line[82], ib[RE_PATH], ib2[RE_NAME], fnd[80];

#define CR()        (R - 5)         /* Zeilen in den Fenstern          */

static void put(int r, int c, const char *s, BYTE a, int w)
{
    WORD FAR *p;
    if (r < 0 || r >= (int)R || c >= 80)
        return;
    p = MK_FP(lvb, (r * 80 + c) * 2);
    while (w-- > 0 && c++ < 80)
        *p++ = (BYTE)(*s ? *s++ : ' ') | ((WORD)a << 8);
    if (dlo == 0xFF)
        dlo = dhi = (BYTE)r;
    else if (r < dlo)
        dlo = (BYTE)r;
    else if (r > dhi)
        dhi = (BYTE)r;
}

static void putf(int r, int c, const char FAR *s, BYTE a, int w)
{
    char b[82];
    unsigned i;
    for (i = 0; s[i] && i < 81; i++)
        b[i] = s[i];
    b[i] = 0;
    put(r, c, b, a, w);
}

static void show(void)
{
    if (dlo != 0xFF) {
        VioShowBuf(dlo, dhi);
        dlo = 0xFF;
        dhi = 0;
    }
}

static int wheel_n;                     /* Mausrad: Zeilen, die noch fehlen */
static unsigned getkey(void)
{
    unsigned k;
    show();
    for (;;) {
        if (wheel_n) {                  /* je Zeile ein Pfeil           */
            k = wheel_n < 0 ? K_UP << 8 : K_DOWN << 8;
            wheel_n += wheel_n < 0 ? 1 : -1;
            return k;
        }
        if (shut_req)
            DosExit(0);
        if (!mouse || KbdPeek()) {
            k = KbdCharIn();
            if (k || !shut_req)
                return k;
            continue;
        }
        if (MouReadEvent(&mev, 0) == 0) {
            wheel_n += mev.wheel * 3;
            if (mev.buttons != mprev)
                return K_MOUSE;
            continue;
        }
        DosSleep(20);
    }
}

static void on_signal(unsigned sig)
{
    if (sig == SIG_SHUTDOWN)
        shut_req = 1;
}

/* ---- Dialoge (wie FM) ------------------------------------------------ */
static void box(int r, int h, const char *title)
{
    static char bl[62];
    int i, c, w = 60;
    for (i = 0; i < h; i++) {
        bl[0] = i == 0 ? '\xC9' : i == h - 1 ? '\xC8' : '\xBA';
        for (c = 1; c < w - 1; c++)
            bl[c] = (i == 0 || i == h - 1) ? '\xCD' : ' ';
        bl[w - 1] = i == 0 ? '\xBB' : i == h - 1 ? '\xBC' : '\xBA';
        bl[w] = 0;
        put(r + i, 10, bl, A_DLG, w);
    }
    i = slen(title);
    put(r, 40 - i / 2 - 1, " ", A_DLG, 1);
    put(r, 40 - i / 2, title, A_DLG, i);
    put(r, 40 - i / 2 + i, " ", A_DLG, 1);
}

static int btn_row, btn_n, btn_x[4], btn_w[4], btn_sel;
static const char *const *btn_lab;

static void btn_draw(void)
{
    int i;
    BYTE a;
    for (i = 0; i < btn_n; i++) {
        a = i == btn_sel ? A_BSEL : A_DLG;
        put(btn_row, btn_x[i], "< ", a, 2);
        put(btn_row, btn_x[i] + 2, btn_lab[i], a, btn_w[i] - 4);
        put(btn_row, btn_x[i] + btn_w[i] - 2, " >", a, 2);
    }
}

static void buttons(int r, const char *const *lab, int n)
{
    int i, w = 0, x;
    for (i = 0; i < n; i++)
        w += (int)slen(lab[i]) + 4 + (i ? 3 : 0);
    x = 40 - w / 2;
    btn_row = r;
    btn_n = n;
    btn_lab = lab;
    btn_sel = 0;
    for (i = 0; i < n; i++) {
        btn_x[i] = x;
        btn_w[i] = (int)slen(lab[i]) + 4;
        x += btn_w[i] + 3;
    }
    btn_draw();
}

static int btn_key(unsigned k)
{
    BYTE c = (BYTE)k, sc = (BYTE)(k >> 8);
    if (k == K_MOUSE)
        return -1;
    if (c == 13)
        return btn_sel;
    if (c == 9 || (KEY_EXT(c, sc) && sc == K_RIGHT))
        btn_sel = (btn_sel + 1) % btn_n;
    else if ((c == 0 && sc == 0x0F) || (KEY_EXT(c, sc) && sc == K_LEFT))
        btn_sel = (btn_sel + btn_n - 1) % btn_n;
    else
        return -1;
    btn_draw();
    show();
    return -2;
}

static int button_hit(void)
{
    int i, press = (mev.buttons & MOU_LEFT) && !(mprev & MOU_LEFT);
    mprev = mev.buttons;
    if (!press || mev.row != (BYTE)btn_row)
        return -1;
    for (i = 0; i < btn_n; i++)
        if (mev.col >= btn_x[i] && mev.col < btn_x[i] + btn_w[i])
            return i;
    return -1;
}

static void draw_all(void);

static int ask(const char *title, const char *l1, const char *l2, int ok_only)
{
    static const char *const yn[2] = { "Ja\0", "Nein" };
    static const char *const ok[1] = { "OK" };
    unsigned k;
    int r = (int)R / 2 - 3, b;
    box(r, 7, title);
    put(r + 2, 12, l1, A_DLG, 56);
    put(r + 3, 12, l2 ? l2 : "", A_DLG, 56);
    buttons(r + 5, ok_only ? ok : yn, ok_only ? 1 : 2);
    VioSetCurPos(0xFF, 0);
    for (;;) {
        k = getkey();
        if (k == K_MOUSE) {
            if ((b = button_hit()) >= 0)
                goto done_b;
            continue;
        }
        if ((b = btn_key(k)) == -2)
            continue;
        if (b >= 0)
            goto done_b;
        if (ok_only) {
            b = 0;
            goto done_b;
        }
        k = up((char)k);
        if (k == 'J' || k == 'Y') { b = 0; goto done_b; }
        if (k == 'N' || k == 27)  { b = 1; goto done_b; }
    }
done_b:
    draw_all();
    return ok_only ? 1 : b == 0;
}

static void error(long e, const char *what)
{
    const char *t = e == ERROR_SERVICE_NOT_ACTIVE ? "Der Dienst REGSRV antwortet nicht." :
                    e == ERROR_FILE_NOT_FOUND ? "Nicht gefunden." :
                    e == ERROR_ACCESS_DENIED ? "Zugriff verweigert." :
                    e == ERROR_ALREADY_EXISTS ? "Der Name ist schon vergeben." :
                    e == ERROR_BADKEY ? "Ung\x81ltiger Name." :
                    e == ERROR_OUTOFMEMORY ? "Zu wenig Speicher." :
                    e == ERROR_INVALID_PARAMETER ? "Ung\x81ltige Eingabe." : "Fehler.";
    ask("Registrierungs-Editor", what, t, 1);
}

/* Eingabefeld; -> 1 OK, 0 Esc */
static int input(const char *title, const char *prompt, char *b, unsigned max)
{
    unsigned k, pos = slen(b), view, n, i;
    int fresh = pos != 0;               /* Vorgabe markiert: Tippen ersetzt */
    BYTE c, sc;
    static const char *const oc[2] = { "OK", "Abbrechen" };
    int r = (int)R / 2 - 3, bt;
    box(r, 7, title);
    put(r + 2, 12, prompt, A_DLG, 56);
    buttons(r + 5, oc, 2);
    for (;;) {
        n = slen(b);
        view = pos > 54 ? pos - 54 : 0;
        put(r + 3, 12, b + view, A_FIELD, 56);
        if (fresh)
            put(r + 3, 12, b + view, A_BSEL, n - view < 56 ? n - view : 56);
        VioSetCurPos(r + 3, 12 + pos - view);
        k = getkey();
        if (k == K_MOUSE) {
            if (mev.row == (BYTE)(r + 3) && mev.col >= 12 && mev.col < 68 &&
                (mev.buttons & MOU_LEFT) && !(mprev & MOU_LEFT)) {
                pos = view + mev.col - 12;
                if (pos > n)
                    pos = n;
            }
            if ((bt = button_hit()) >= 0) {
                VioSetCurPos(0xFF, 0);
                draw_all();
                return bt == 0;
            }
            continue;
        }
        c = (BYTE)k;
        sc = (BYTE)(k >> 8);
        if (c == 9 || (c == 0 && sc == 0x0F)) {
            btn_key(k);
            continue;
        }
        if (c == 13 || c == 27) {
            VioSetCurPos(0xFF, 0);
            draw_all();
            return c == 13 && btn_sel == 0;
        }
        if (fresh) {                    /* wie Windows: erste Eingabe     */
            fresh = 0;                  /* ersetzt die markierte Vorgabe  */
            if (c == 8 || (c >= ' ' && !KEY_EXT(c, sc)) ||
                (KEY_EXT(c, sc) && sc == K_DEL)) {
                b[0] = 0;
                n = pos = 0;
                if (c == 8 || KEY_EXT(c, sc))
                    continue;
            }
        }
        if KEY_EXT(c, sc) {
            if (sc == K_LEFT && pos) pos--;
            else if (sc == K_RIGHT && pos < n) pos++;
            else if (sc == K_HOME) pos = 0;
            else if (sc == K_END) pos = n;
            else if (sc == K_DEL && pos < n)
                for (i = pos; i < n; i++)
                    b[i] = b[i + 1];
        } else if (c == 8) {
            if (pos) {
                for (i = pos - 1; i < n; i++)
                    b[i] = b[i + 1];
                pos--;
            }
        } else if (c >= ' ' && n < max - 1) {
            for (i = n + 1; i > pos; i--)
                b[i] = b[i - 1];
            b[pos++] = (char)c;
        }
    }
}

/* ---- Mehrzeiliges Feld (MULTI_SZ, Hexbytes, lange Texte) ----------- */
static unsigned ed_n;

static unsigned l_start(unsigned o)
{
    while (o && RE_EDIT[o - 1] != '\n')
        o--;
    return o;
}

static unsigned l_end(unsigned o)
{
    while (o < ed_n && RE_EDIT[o] != '\n')
        o++;
    return o;
}

static unsigned l_go(unsigned o, int down, unsigned col)  /* Zeile weiter */
{
    unsigned s, e;
    if (down) {
        e = l_end(o);
        if (e >= ed_n)
            return o;
        s = e + 1;
    } else {
        s = l_start(o);
        if (!s)
            return o;
        s = l_start(s - 1);
    }
    e = l_end(s);
    return s + col < e ? s + col : e;
}

static int medit(const char *title, const char *hint)
{
    unsigned k, cur = 0, top = 0, i, row, col, hcol = 0, s, H = R - 8;
    BYTE c, sc;
    ed_n = fslen(RE_EDIT);
    for (;;) {
        unsigned o, ln;
        /* Rahmen 2..R-3, innen 3..R-4: Zeile 3 Hinweis, ab 4 Text */
        for (i = 2; i < R - 2; i++) {
            line[0] = i == 2 ? '\xC9' : i == R - 3 ? '\xC8' : '\xBA';
            for (k = 1; k < 73; k++)
                line[k] = (i == 2 || i == R - 3) ? '\xCD' : ' ';
            line[73] = i == 2 ? '\xBB' : i == R - 3 ? '\xBC' : '\xBA';
            line[74] = 0;
            put(i, 3, line, A_DLG, 74);
        }
        put(2, 40 - slen(title) / 2, title, A_DLG, slen(title));
        put(3, 5, hint, A_DLG, 70);
        put(R - 3, 6, " F2 = OK   Esc = Abbrechen ", A_DLG, 27);
        /* Lage des Cursors */
        s = l_start(cur);
        col = cur - s;
        for (o = 0, row = 0; o < s; o++)
            if (RE_EDIT[o] == '\n')
                row++;
        if (row < top)
            top = row;
        if (row >= top + H)
            top = row - H + 1;
        if (col < hcol)
            hcol = col;
        if (col >= hcol + 69)
            hcol = col - 68;
        for (o = 0, ln = 0; ln < top && o < ed_n; o++)
            if (RE_EDIT[o] == '\n')
                ln++;
        for (i = 0; i < H; i++) {
            unsigned e = l_end(o), j, m = 0;
            if (o > ed_n || (o == ed_n && i && RE_EDIT[o - 1] != '\n')) {
                put(4 + i, 5, "", A_FIELD, 69);
                continue;
            }
            for (j = o + hcol; j < e && m < 69; j++)
                line[m++] = RE_EDIT[j];
            line[m] = 0;
            put(4 + i, 5, line, A_FIELD, 69);
            o = e + 1;
        }
        VioSetCurPos(4 + row - top, 5 + col - hcol);
        k = getkey();
        if (k == K_MOUSE) {
            mprev = mev.buttons;
            continue;
        }
        c = (BYTE)k;
        sc = (BYTE)(k >> 8);
        if (c == 27 || (KEY_EXT(c, sc) && sc == K_F1 + 1) || c == 10) {
            VioSetCurPos(0xFF, 0);
            RE_EDIT[ed_n] = 0;
            draw_all();
            return c != 27;
        }
        if KEY_EXT(c, sc) {
            switch (sc) {
            case K_LEFT:  if (cur) cur--; break;
            case K_RIGHT: if (cur < ed_n) cur++; break;
            case K_UP:    cur = l_go(cur, 0, col); break;
            case K_DOWN:  cur = l_go(cur, 1, col); break;
            case K_PGUP:  for (i = 0; i < H; i++) cur = l_go(cur, 0, col); break;
            case K_PGDN:  for (i = 0; i < H; i++) cur = l_go(cur, 1, col); break;
            case K_HOME:  cur = s; break;
            case K_END:   cur = l_end(cur); break;
            case K_DEL:
                if (cur < ed_n) {
                    fmove(RE_EDIT + cur, RE_EDIT + cur + 1, ed_n - cur);
                    ed_n--;
                }
                break;
            }
        } else if (c == 8) {
            if (cur) {
                fmove(RE_EDIT + cur - 1, RE_EDIT + cur, ed_n - cur + 1);
                cur--;
                ed_n--;
            }
        } else if ((c >= ' ' || c == 13) && ed_n + 2 < RE_EMAX) {
            fmove(RE_EDIT + cur + 1, RE_EDIT + cur, ed_n - cur + 1);
            RE_EDIT[cur++] = c == 13 ? '\n' : (char)c;
            ed_n++;
        }
    }
}

/* ---- Bild -------------------------------------------------------------- */
static void frame(int r, int x, int w, char l, char m, char rr)
{
    int i;
    line[0] = l;
    for (i = 1; i < w - 1; i++)
        line[i] = m;
    line[w - 1] = rr;
    line[w] = 0;
    put(r, x, line, A_FRAME, w);
}

static const char *const mbar[5] = { "Registrierung", "Bearbeiten", "Ansicht", "Suchen", "?" };
static int mbx[5];

static void draw_bar(void)
{
    int i, x = 1;
    put(0, 0, "", A_BAR, 80);
    for (i = 0; i < 5; i++) {
        mbx[i] = x;
        put(0, x + 1, mbar[i], A_BAR, slen(mbar[i]));
        put(0, x + 1, mbar[i], A_BARHOT, 1);
        x += slen(mbar[i]) + 2;
    }
    put(0, 57, "Registrierungs-Editor", A_BAR, 22);
}

static void fix_tree(void)
{
    unsigned rows = CR();
    if (tcur >= re_nn)
        tcur = re_nn - 1;
    if (tcur < ttop)
        ttop = tcur;
    if (tcur >= ttop + rows)
        ttop = tcur - rows + 1;
}

static void fix_vals(void)
{
    unsigned rows = CR() - 1;
    if (vnode != tcur) {
        re_vload(tcur);
        vnode = tcur;
        vcur = vtop = 0;
    }
    if (vcur >= re_nv)
        vcur = re_nv ? re_nv - 1 : 0;
    if (vcur < vtop)
        vtop = vcur;
    if (vcur >= vtop + rows)
        vtop = vcur - rows + 1;
}

static void draw_tree(void)
{
    unsigned i, rows = CR();
    for (i = 0; i < rows; i++) {
        unsigned n = ttop + i, k = 0, d, j;
        BYTE a = A_PANE;
        line[0] = 0;
        if (n < re_nn) {
            const char FAR *s = re_nm(n);
            d = re_node[n].depth * 2;
            if (d > 18)
                d = 18;
            for (j = 0; j < d; j++)
                line[k++] = ' ';
            line[k++] = re_node[n].fl & RN_OPEN ? '-' : re_node[n].fl & RN_KIDS ? '+' : ' ';
            line[k++] = ' ';
            for (j = 0; s[j] && k < LW - 3; j++)
                line[k++] = s[j];
            if (re_node[n].fl & RN_LINK && k < LW - 3)
                line[k++] = '\x1A';
            line[k] = 0;
            if (n == tcur)
                a = act == 0 ? A_CUR : A_CURNF;
        }
        put(2 + i, 1, line, a, LW - 2);
    }
}

static void draw_vals(void)
{
    unsigned i, rows = CR() - 1;
    put(2, LW + 1, "Name            Typ           Daten", A_HEAD, 78 - LW);
    for (i = 0; i < rows; i++) {
        unsigned v = vtop + i;
        BYTE a = A_PANE;
        put(3 + i, LW + 1, "", A_PANE, 78 - LW);
        if (v >= re_nv)
            continue;
        if (v == vcur)
            a = act == 1 ? A_CUR : A_CURNF;
        put(3 + i, LW + 1, "", a, 78 - LW);
        if (!v)
            put(3 + i, LW + 1, "(Standard)", a, 15);
        else
            putf(3 + i, LW + 1, re_vn(v), a, 15);
        re_type(re_val[v].type, line);
        put(3 + i, LW + 17, line, a, 13);
        putf(3 + i, LW + 31, re_vt(v), a, 78 - LW - 30);
    }
}

static void draw_all(void)
{
    unsigned l;
    fix_tree();
    fix_vals();
    draw_bar();
    frame(1, 0, LW, '\xC9', '\xCD', '\xBB');
    put(1, 2, " Schl\x81ssel ", A_FRAME, 10);
    frame(1, LW, 80 - LW, '\xC9', '\xCD', '\xBB');
    put(1, LW + 2, " Werte ", A_FRAME, 7);
    for (l = 2; l < R - 3; l++) {
        put(l, 0, "\xBA", A_FRAME, 1);
        put(l, LW - 1, "\xBA", A_FRAME, 1);
        put(l, LW, "\xBA", A_FRAME, 1);
        put(l, 79, "\xBA", A_FRAME, 1);
    }
    frame(R - 3, 0, LW, '\xC8', '\xCD', '\xBC');
    frame(R - 3, LW, 80 - LW, '\xC8', '\xCD', '\xBC');
    draw_tree();
    draw_vals();
    re_path(tcur, pbuf);
    l = slen(pbuf);
    put(R - 2, 0, "", A_STAT, 80);
    put(R - 2, 1, l > 78 ? pbuf + l - 78 : pbuf, A_STAT, 78);
    {
        static const char *const kl[10] = { "Hilfe", "Umbenn", "Weiter", "\x8Endern",
                                            "Neu", "Wert", "Schl\x81s", "L\x94sch",
                                            "Men\x81", "Ende" };
        int i;
        char num[3];
        for (i = 0; i < 10; i++) {
            num[0] = i == 9 ? '1' : (char)('1' + i);
            num[1] = i == 9 ? '0' : 0;
            num[2] = 0;
            put(R - 1, i * 8, num, A_KEYNUM, i == 9 ? 2 : 1);
            put(R - 1, i * 8 + (i == 9 ? 2 : 1), kl[i], A_KEYTXT, i == 9 ? 6 : 7);
        }
    }
}

/* ---- Menues -------------------------------------------------------------- */
enum { C_NONE, C_IMPORT, C_EXPORT, C_EXPALL, C_QUIT, C_EDIT, C_NEWKEY,
       C_NEWSZ, C_NEWEXP, C_NEWMULTI, C_NEWDW, C_NEWQW, C_NEWBIN, C_DEL,
       C_REN, C_RELOAD, C_TAB, C_FIND, C_NEXT, C_HELP, C_ABOUT };

struct mi { const char *t; int c; };
static const struct mi m0[] = {
    {"Importieren...", C_IMPORT}, {"Zweig exportieren...", C_EXPORT},
    {"Alles exportieren...", C_EXPALL}, {"Beenden          F10", C_QUIT}, {0, 0} };
static const struct mi m1[] = {
    {"\x8Endern           F4", C_EDIT}, {"Neuer Schl\x81ssel   F7", C_NEWKEY},
    {"Neue Zeichenfolge  F6", C_NEWSZ}, {"Neue erweiterb. Zf.", C_NEWEXP},
    {"Neue mehrteil. Zf.", C_NEWMULTI}, {"Neuer DWORD-Wert", C_NEWDW},
    {"Neuer QWORD-Wert", C_NEWQW}, {"Neuer Bin\x84rwert", C_NEWBIN},
    {"L\x94schen          F8", C_DEL}, {"Umbenennen       F2", C_REN}, {0, 0} };
static const struct mi m2[] = {
    {"Aktualisieren    F5", C_RELOAD}, {"Seite wechseln  Tab", C_TAB}, {0, 0} };
static const struct mi m3[] = {
    {"Suchen...    Strg+F", C_FIND}, {"Weitersuchen     F3", C_NEXT}, {0, 0} };
static const struct mi m4[] = {
    {"Tasten           F1", C_HELP}, {"Info", C_ABOUT}, {0, 0} };
static const struct mi *const menus[5] = { m0, m1, m2, m3, m4 };

static int menu(int m)
{
    int sel = 0, n, i, w = 22;
    unsigned k;
    for (;;) {
        const struct mi *mm = menus[m];
        int x = mbx[m];
        draw_all();
        put(0, x, " ", A_CUR, 1);
        put(0, x + 1, mbar[m], A_CUR, slen(mbar[m]));
        put(0, x + 1 + slen(mbar[m]), " ", A_CUR, 1);
        if (x + w > 80)
            x = 80 - w;
        for (n = 0; mm[n].t; n++)
            ;
        if (sel >= n)
            sel = n - 1;
        line[0] = '\xDA';
        for (i = 1; i < w - 1; i++) line[i] = '\xC4';
        line[w - 1] = '\xBF'; line[w] = 0;
        put(1, x, line, A_DLG, w);
        for (i = 0; i < n; i++) {
            put(2 + i, x, "\xB3", A_DLG, 1);
            put(2 + i, x + 1, " ", i == sel ? A_CUR : A_DLG, 1);
            put(2 + i, x + 2, mm[i].t, i == sel ? A_CUR : A_DLG, w - 3);
            put(2 + i, x + w - 1, "\xB3", A_DLG, 1);
        }
        line[0] = '\xC0';
        for (i = 1; i < w - 1; i++) line[i] = '\xC4';
        line[w - 1] = '\xD9';
        put(2 + n, x, line, A_DLG, w);
        k = getkey();
        if (k == K_MOUSE) {
            int press = (mev.buttons & MOU_LEFT) && !(mprev & MOU_LEFT);
            mprev = mev.buttons;
            if (!press)
                continue;
            if (mev.row >= 2 && mev.row < 2 + n && mev.col >= x && mev.col < x + w) {
                draw_all();
                return mm[mev.row - 2].c;
            }
            if (mev.row == 0)
                for (i = 0; i < 5; i++)
                    if (mev.col >= mbx[i] && mev.col < mbx[i] + (int)slen(mbar[i]) + 2) {
                        m = i;
                        sel = 0;
                        break;
                    }
            if (mev.row != 0) {
                draw_all();
                return C_NONE;
            }
            continue;
        }
        if ((BYTE)k == 27) {
            draw_all();
            return C_NONE;
        }
        if ((BYTE)k == 13) {
            draw_all();
            return mm[sel].c;
        }
        if (KEY_EXT((BYTE)k, (BYTE)(k >> 8))) {
            switch ((BYTE)(k >> 8)) {
            case K_UP:    sel = sel ? sel - 1 : n - 1; break;
            case K_DOWN:  sel = (sel + 1) % n; break;
            case K_LEFT:  m = (m + 4) % 5; sel = 0; break;
            case K_RIGHT: m = (m + 1) % 5; sel = 0; break;
            }
        }
    }
}

/* ---- Befehle -------------------------------------------------------------- */
static void set_tcur(unsigned n)
{
    tcur = n;
    vnode = 0xFFFF;
}

/* Baum neu lesen, aufgeklappte Schluessel und Auswahl behalten */
static void refresh(void)
{
    unsigned i, o = 0, n, l;
    char cur[RE_PATH];
    re_path(tcur, cur);
    for (i = 0; i < re_nn; i++)         /* aufgeklappte Pfade merken    */
        if (re_node[i].fl & RN_OPEN) {
            re_path(i, pbuf);
            l = slen(pbuf) + 1;
            if (o + l >= RE_EMAX)
                break;
            fmove(RE_EDIT + o, pbuf, l);
            o += l;
        }
    re_roots();
    for (i = 0; i < o; i += l) {
        re_fname(RE_EDIT + i, ib, sizeof(ib));
        l = slen(ib) + 1;
        n = re_goto(ib);
        re_expand(n);
    }
    set_tcur(re_goto(cur));
}

static int is_file(const char *p)
{
    WORD h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}

static void do_import(void)
{
    DWORD n;
    long e;
    static char f[FAPI_PATHLEN];        /* pbuf und ib nutzt refresh     */
    ib[0] = 0;
    if (!input("Registrierung importieren", "Datei (.REG):", ib, FAPI_PATHLEN) || !ib[0])
        return;
    if (abs_path(ib, f))
        scopy(f, ib, sizeof(f));
    if ((e = rc_import(f, &n)) != 0) {
        error(e, f);
        return;
    }
    refresh();
    u2s(n, line);
    scat(line, " Schl\x81ssel eingetragen.", sizeof(line));
    ask("Importieren", f, line, 1);
}

static void do_export(int all)
{
    HKEY_T h = HKEY_ROOT_NT;
    long e;
    scopy(ib, "\\EXPORT.REG", sizeof(ib));
    if (!input(all ? "Alles exportieren" : "Zweig exportieren", "Datei (.REG):", ib,
               FAPI_PATHLEN) || !ib[0])
        return;
    if (abs_path(ib, line))
        scopy(line, ib, sizeof(line));
    scopy(ib, line, sizeof(ib));
    if (is_file(ib) && !ask("Exportieren", ib, "Die Datei gibt es schon. \x9A" "berschreiben?", 0))
        return;
    if (!all && (e = re_open(tcur, 0, &h)) != 0) {
        error(e, "Exportieren");
        return;
    }
    if ((e = rc_export(h, ib)) != 0)
        error(e, ib);
}

/* Wert bearbeiten; v = Index, neu = Typ fuer einen neuen Wert (sonst 0xFF) */
static void edit_val(unsigned v)
{
    DWORD t;
    unsigned n;
    long e;
    char vn[RE_NAME];
    if (v >= re_nv)
        return;
    re_fname((char FAR *)re_vn(v), vn, sizeof(vn));
    if (!re_val[v].set) {               /* Standardwert anlegen          */
        t = REG_SZ;
        n = 0;
    } else if ((e = re_load_val(tcur, vn, &t, &n)) != 0) {
        error(e, v ? vn : "(Standard)");
        return;
    }
    if (t == REG_LINK) {
        ask("Wert \x84ndern", "Verweise lassen sich hier nicht \x84ndern.", 0, 1);
        return;
    }
    scopy(ttl, v ? vn : "(Standard)", 57);
    if (!re_fits(t, n)) {
        ask("Wert \x84ndern", ttl, "Der Wert ist zu lang zum Bearbeiten.", 1);
        return;
    }
    re_d2t(t, n, RE_EDIT, RE_EMAX);
    if ((t == REG_SZ || t == REG_EXPAND_SZ) && fslen(RE_EDIT) < RE_PATH - 1 && !re_lines()) {
        re_fname(RE_EDIT, ib, sizeof(ib));
        if (!input(ttl, "Wert:", ib, sizeof(ib)))
            return;
        fmove(RE_EDIT, ib, slen(ib) + 1);
    } else if (t == REG_DWORD || t == REG_QWORD) {
        re_fname(RE_EDIT, ib, sizeof(ib));
        for (;;) {
            if (!input(ttl, "Wert (0x... hexadezimal, sonst dezimal):", ib, 24))
                return;
            fmove(RE_EDIT, ib, slen(ib) + 1);
            if (!re_t2d(t, RE_EDIT, &n))
                break;
            error(ERROR_INVALID_PARAMETER, ib);
        }
    } else {
        const char *hint = t == REG_MULTI_SZ ? "Eine Zeichenfolge je Zeile:" :
                           is_str(t) ? "Wert:" :
                           "Bytes hexadezimal (00 1F A0 ...):";
        for (;;) {
            if (!medit(ttl, hint))
                return;
            if (!re_t2d(t, RE_EDIT, &n))
                break;
            error(ERROR_INVALID_PARAMETER, "Die Eingabe ist keine Folge von Hexbytes.");
        }
    }
    if (re_t2d(t, RE_EDIT, &n)) {
        error(ERROR_INVALID_PARAMETER, ttl);
        return;
    }
    if ((e = re_store_val(tcur, vn, t, n)) != 0)
        error(e, ttl);
    vnode = 0xFFFF;
    fix_vals();
    if (re_vfind(vn) >= 0)
        vcur = re_vfind(vn);
}

static void new_val(DWORD t)
{
    long e;
    unsigned n;
    re_newname(tcur, 0, ib2);
    if (!input("Neuer Wert", "Name:", ib2, sizeof(ib2)) || !ib2[0])
        return;
    re_t2d(t, (t == REG_DWORD || t == REG_QWORD) ? "0" : "", &n);
    {
        HKEY_T h;
        DWORD tt;
        if (!re_open(tcur, 0, &h) && !rc_query(h, ib2, &tt, 0, 0)) {
            error(ERROR_ALREADY_EXISTS, ib2);
            return;
        }
    }
    if ((e = re_store_val(tcur, ib2, t, n)) != 0) {
        error(e, ib2);
        return;
    }
    vnode = 0xFFFF;
    fix_vals();
    act = 1;
    if (re_vfind(ib2) >= 0) {
        vcur = re_vfind(ib2);
        edit_val(vcur);
    }
}

static void new_key(void)
{
    HKEY_T h, c;
    long e;
    re_newname(tcur, 1, ib2);
    if (!input("Neuer Schl\x81ssel", "Name:", ib2, sizeof(ib2)) || !ib2[0])
        return;
    if ((e = re_open(tcur, 0, &h)) != 0 || (e = rc_create(h, ib2, 0, 0, &c, 0)) != 0) {
        error(e, ib2);
        return;
    }
    re_path(tcur, ib);
    scat(ib, "\\", sizeof(ib));
    scat(ib, ib2, sizeof(ib));
    re_reload(tcur);
    set_tcur(re_goto(ib));
    act = 0;
}

static void do_delete(void)
{
    long e;
    if (act == 0) {
        unsigned p;
        if (!re_node[tcur].depth) {
            ask("L\x94schen", "Hauptschl\x81ssel lassen sich nicht l\x94schen.", 0, 1);
            return;
        }
        re_fname((char FAR *)re_nm(tcur), ib2, sizeof(ib2));
        if (!ask("Schl\x81ssel l\x94schen", ib2, "Samt allen Unterschl\x81sseln l\x94schen?", 0))
            return;
        if ((e = re_del_key(tcur)) != 0) {
            error(e, ib2);
            return;
        }
        p = re_parent(tcur);
        re_reload(p);
        set_tcur(p);
    } else {
        HKEY_T h;
        if (!re_val[vcur].set)
            return;
        re_fname((char FAR *)re_vn(vcur), ib2, sizeof(ib2));
        if (!ask("Wert l\x94schen", vcur ? ib2 : "(Standard)", "Wirklich l\x94schen?", 0))
            return;
        if ((e = re_open(tcur, 0, &h)) != 0 || (e = rc_delval(h, ib2)) != 0)
            error(e, ib2);
        vnode = 0xFFFF;
    }
}

static void do_rename(void)
{
    long e;
    if (act == 0) {
        HKEY_T rk;
        const char FAR *rest;
        unsigned p;
        if (!re_node[tcur].depth)
            return;
        re_fname((char FAR *)re_nm(tcur), ib2, sizeof(ib2));
        if (!input("Schl\x81ssel umbenennen", "Neuer Name:", ib2, sizeof(ib2)) || !ib2[0])
            return;
        re_path(tcur, ib);
        rc_root(ib, &rk, &rest);
        if ((e = rc_rename(rk, rest, ib2)) != 0) {
            error(e, ib2);
            return;
        }
        p = re_parent(tcur);
        re_path(p, ib);
        scat(ib, "\\", sizeof(ib));
        scat(ib, ib2, sizeof(ib));
        re_reload(p);
        set_tcur(re_goto(ib));
    } else {
        char old[RE_NAME];
        if (!vcur || !re_val[vcur].set)
            return;
        re_fname((char FAR *)re_vn(vcur), old, sizeof(old));
        scopy(ib2, old, sizeof(ib2));
        if (!input("Wert umbenennen", "Neuer Name:", ib2, sizeof(ib2)) || !ib2[0] ||
            fsame(ib2, old))
            return;
        if ((e = re_ren_val(tcur, old, ib2)) != 0) {
            error(e, ib2);
            return;
        }
        vnode = 0xFFFF;
        fix_vals();
        if (re_vfind(ib2) >= 0)
            vcur = re_vfind(ib2);
    }
}

static int s_brk(void)
{
    if (KbdPeek() && (BYTE)KbdCharIn() == 27)
        return 1;
    return 0;
}

static void do_find(int again)
{
    char vn[RE_NAME];
    int r;
    if (!again || !fnd[0]) {
        if (!input("Suchen", "Suchen nach (Schl\x81ssel, Wertnamen, Zeichenfolgen):", fnd,
                   sizeof(fnd)) || !fnd[0])
            return;
    }
    box((int)R / 2 - 2, 5, "Suchen");
    put((int)R / 2, 12, "Suche l\x84uft ... (Esc bricht ab)", A_DLG, 56);
    show();
    re_path(tcur, ib);
    if (act == 1 && re_nv)
        re_fname((char FAR *)re_vn(vcur), vn, sizeof(vn));
    r = re_search(fnd, ib, act == 1 && re_nv ? vn : 0, pbuf, vn, s_brk);
    if (r <= 0) {
        draw_all();
        if (!r)
            ask("Suchen", "Die Suche ist am Ende der Registrierung angekommen.", fnd, 1);
        return;
    }
    scopy(ib, pbuf, sizeof(ib));
    set_tcur(re_goto(ib));
    fix_vals();
    act = 0;
    if (vn[0] && re_vfind(vn) >= 0) {
        vcur = re_vfind(vn);
        act = 1;
    }
}

static void help(void)
{
    static const char *const hl[] = {
        "Pfeile, Bild, Pos1, Ende  bewegen      Tab  Seite wechseln",
        "+ / Pfeil rechts   aufklappen      - / Pfeil links  zuklappen",
        "Eingabe, F4        Wert \x84ndern (Baum: auf-/zuklappen)",
        "F2  umbenennen     F3  weitersuchen     Strg+F  suchen",
        "F5  aktualisieren  F6  neue Zeichenfolge  F7  neuer Schl\x81ssel",
        "F8, Entf  l\x94schen   Einfg  neuer Wert   F9, Alt  Men\x81",
        "F10, Alt+X  Ende   Weitere Typen und Import/Export im Men\x81", 0 };
    int r = (int)R / 2 - 6, i;
    static const char *const ok[1] = { "OK" };
    unsigned k;
    box(r, 12, "Tasten");
    for (i = 0; hl[i]; i++)
        put(r + 2 + i, 12, hl[i], A_DLG, 56);
    buttons(r + 10, ok, 1);
    for (;;) {
        k = getkey();
        if (k != K_MOUSE || button_hit() >= 0)
            break;
    }
    draw_all();
}

static void command(int c)
{
    switch (c) {
    case C_IMPORT: do_import(); break;
    case C_EXPORT: do_export(0); break;
    case C_EXPALL: do_export(1); break;
    case C_QUIT:   quit = 1; break;
    case C_EDIT:
        if (act == 0) {
            if (re_node[tcur].fl & RN_OPEN)
                re_collapse(tcur);
            else if (re_expand(tcur))
                error(ERROR_FILE_NOT_FOUND, "Aufklappen");
            vnode = 0xFFFF;
        } else
            edit_val(vcur);
        break;
    case C_NEWKEY: new_key(); break;
    case C_NEWSZ:  new_val(REG_SZ); break;
    case C_NEWEXP: new_val(REG_EXPAND_SZ); break;
    case C_NEWMULTI: new_val(REG_MULTI_SZ); break;
    case C_NEWDW:  new_val(REG_DWORD); break;
    case C_NEWQW:  new_val(REG_QWORD); break;
    case C_NEWBIN: new_val(REG_BINARY); break;
    case C_DEL:    do_delete(); break;
    case C_REN:    do_rename(); break;
    case C_RELOAD: refresh(); break;
    case C_TAB:    act = !act; break;
    case C_FIND:   do_find(0); break;
    case C_NEXT:   do_find(1); break;
    case C_HELP:   help(); break;
    case C_ABOUT:
        ask("Registrierungs-Editor", "AT-DOS REGEDIT - Registrierung \x81" "ber den Dienst REGSRV",
            "Textmodus; in der Oberfl\x84" "che als Fenster.", 1);
        break;
    }
    draw_all();
}

static void mouse_event(void)
{
    static unsigned last_r = 0xFFFF, last_c;
    int press = (mev.buttons & MOU_LEFT) && !(mprev & MOU_LEFT);
    unsigned r = mev.row, c = mev.col, i;
    mprev = mev.buttons;
    if (!press)
        return;
    if (r == 0) {
        for (i = 0; i < 5; i++)
            if ((int)c >= mbx[i] && (int)c < mbx[i] + (int)slen(mbar[i]) + 2) {
                command(menu(i));
                return;
            }
        return;
    }
    if (r == R - 1) {
        static const int kc[10] = { C_HELP, C_REN, C_NEXT, C_EDIT, C_RELOAD, C_NEWSZ,
                                    C_NEWKEY, C_DEL, C_NONE, C_QUIT };
        if (c / 8 == 8)
            command(menu(0));
        else
            command(kc[c / 8]);
        return;
    }
    if (r >= 2 && r < 2 + CR()) {
        int again = last_r == r && last_c / LW == c / LW && (last_c < LW) == (c < LW);
        if (c < LW) {
            unsigned n = ttop + r - 2;
            if (n < re_nn) {
                act = 0;
                if (n != tcur)
                    set_tcur(n), again = 0;
                if (again || c == 1 + re_node[n].depth * 2 || (re_node[n].depth * 2 > 18 && c == 19))
                    command(C_EDIT);
            }
        } else if (r >= 3) {
            unsigned v = vtop + r - 3;
            if (v < re_nv) {
                if (act == 1 && v == vcur && again)
                    command(C_EDIT);
                act = 1;
                vcur = v;
            }
        }
        last_r = r;
        last_c = c;
        draw_all();
    }
}

static void key(unsigned k)
{
    BYTE c = (BYTE)k, sc = (BYTE)(k >> 8);
    unsigned rows = CR(), *cur = act ? &vcur : &tcur, n = act ? re_nv : re_nn;
    unsigned old = tcur;
    if (k == K_MOUSE) {
        mouse_event();
        return;
    }
    if (c == 0 && (KbdShift() & KBDSHIFT_ALT)) {    /* Alt+Buchstabe     */
        int i;
        if (sc == 0x2D) {                           /* Alt+X              */
            quit = 1;
            return;
        }
        for (i = 0; i < 5; i++) {
            static const BYTE scan[5] = { 0x13, 0x30, 0x1E, 0x1F, 0x0C };  /* R B A S ? */
            if (sc == scan[i]) {
                command(menu(i));
                return;
            }
        }
    }
    if (c == 9 || (c == 0 && sc == 0x0F)) {
        act = !act;
        draw_all();
        return;
    }
    if (c == 6) {                       /* Strg+F                        */
        command(C_FIND);
        return;
    }
    if (c == 13) {
        command(C_EDIT);
        return;
    }
    if (c == 27)
        return;
    if (act == 0 && (c == '+' || c == '-' || c == '*')) {
        if (c == '-' && (re_node[tcur].fl & RN_OPEN))
            re_collapse(tcur);
        else if (c != '-')
            re_expand(tcur);
        draw_all();
        return;
    }
    if (KEY_EXT(c, sc)) {
        switch (sc) {
        case K_UP:    if (*cur) (*cur)--; break;
        case K_DOWN:  if (*cur + 1 < n) (*cur)++; break;
        case K_PGUP:  *cur = *cur > rows ? *cur - rows : 0; break;
        case K_PGDN:  *cur = *cur + rows < n ? *cur + rows : (n ? n - 1 : 0); break;
        case K_HOME:  *cur = 0; break;
        case K_END:   *cur = n ? n - 1 : 0; break;
        case K_RIGHT:
            if (act == 0) {
                if (!(re_node[tcur].fl & RN_OPEN))
                    re_expand(tcur);
                else if (tcur + 1 < re_nn && re_node[tcur + 1].depth > re_node[tcur].depth)
                    tcur++;
            }
            break;
        case K_LEFT:
            if (act == 0) {
                if (re_node[tcur].fl & RN_OPEN)
                    re_collapse(tcur);
                else if (re_node[tcur].depth)
                    tcur = re_parent(tcur);
            } else
                act = 0;
            break;
        case K_INS:   command(C_NEWSZ); return;
        case K_DEL:   command(C_DEL); return;
        case K_F1:    command(C_HELP); return;
        case K_F1 + 1: command(C_REN); return;
        case K_F1 + 2: command(C_NEXT); return;
        case K_F1 + 3: command(C_EDIT); return;
        case K_F1 + 4: command(C_RELOAD); return;
        case K_F1 + 5: command(C_NEWSZ); return;
        case K_F1 + 6: command(C_NEWKEY); return;
        case K_F1 + 7: command(C_DEL); return;
        case K_F1 + 8: command(menu(0)); return;
        case K_F10:   quit = 1; return;
        }
        if (tcur != old)
            vnode = 0xFFFF;
        draw_all();
    }
}

#define LASTKEY "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit"

static int text_main(void)
{
    unsigned k = VioSetMode(1);
    if (FAPI_FAILED(k) || k < 25) {
        puts("Vollbild nicht verf\x81gbar.\r\n");
        return 1;
    }
    R = k;
    lvb = VioGetBuf();
    if (FAPI_FAILED(lvb) || !lvb) {
        VioSetMode(0);
        puts("Bildschirmpuffer nicht verf\x81gbar.\r\n");
        return 1;
    }
    if (MouOpen()) {
        mouse = 1;
        MouShowPtr(1);
    }
    DosSetSigHandler(on_signal, SIG_BREAK | SIG_SHUTDOWN);
    ib[0] = 0;
    if (!rc_get_str(LASTKEY, "LastKey", ib, sizeof(ib)) && ib[0]) {
        char *p = ib;                   /* NT: "Arbeitsplatz\HKEY_..."  */
        while (*p && *p != '\\')
            p++;
        if (!(ib[0] == 'H' && ib[1] == 'K') && *p)
            scopy(ib, p + 1, sizeof(ib));
        set_tcur(re_goto(ib));
    }
    draw_all();
    while (!quit)
        key(getkey());
    re_path(tcur, ib);
    rc_set_str(LASTKEY, "LastKey", ib);
    VioSetCurPos(0xFF, 0);
    VioSetMode(0);
    return 0;
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *p;
    int rc, text = 0;
    DosGetArgs(args);
    rc = re_cmdline(args);
    if (rc >= 0)
        DosExit(rc);
    for (p = skip(args); *p == '/' || *p == '-'; p = skip(next_word(p)))
        if (up(p[1]) == 'T')
            text = 1;
    rc_oem(1);
    rc = re_policy();
    if (rc) {
        puts("Die Bearbeitung der Registrierung wurde vom Administrator deaktiviert.\r\n");
        DosExit(1);
    }
    if (re_init()) {
        puts("REGEDIT: zu wenig Speicher.\r\n");
        DosExit(1);
    }
    {
        HKEY_T h;                       /* Dienst starten, sonst Meldung */
        long e = rc_open(HKEY_LOCAL_MACHINE, "", 0, &h);
        if (e == ERROR_SERVICE_NOT_ACTIVE) {
            puts("REGEDIT: der Dienst REGSRV l\x84\xE1t sich nicht starten.\r\n");
            DosExit(1);
        }
    }
    if (!text && GuiInit("REGEDIT")) {
        re_gui = 1;
        rc_oem(0);
        re_roots();
        DosExit(re_gui_main(0));
    }
    DosExit(text_main());
}

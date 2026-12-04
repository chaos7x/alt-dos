/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Type-1-Schriften (Adobe, wie ATM unter Windows 3.x),
 * docs/GUI-WIN16.md "Type 1".
 * Eigene Umsetzung nach der Formatbeschreibung "Adobe Type 1 Font Format"
 * (Adobe, oeffentlich): .PFB (Abschnitte 80h 01/02/03) oder .PFA (Hex),
 * eexec-Verschluesselung (55665), Zeichenbefehle (4330, lenIV), Befehle
 * hsbw/sbw, Strecken, Kurven, Unterprogramme, Flex ueber OtherSubrs 0-2,
 * seac (Akzente). Hinweise (hstem/vstem, Hint-Austausch) werden
 * uebergangen. Die Umrisse gehen als Kanten (26.6) an den Rasterer in
 * ttf.c (tt_edge), gefuellt wird dort.
 *
 * Gesicht (t1_face): Klartextteil (FamilyName, Weight, ItalicAngle,
 * isFixedPitch, FontMatrix, FontBBox, Encoding), Name und Stil aus der
 * .PFM, wenn es eine gibt (wie ATM). Laden (t1_load): je Schrift ein
 * Segment mit Kopf (Zustand des Deuters), Tabelle der Unterprogramme und
 * den entschluesselten Zeichenbefehlen der Zeichen 32..255 (Windows-ANSI
 * ueber Glyphennamen; Symbolschriften mit eigener Kodierung nach dieser).
 */
#include "gui.h"
#include "t1.h"

WORD  API _lopen(LPCSTR name, WORD mode);
WORD  API _lclose(WORD h);
WORD  API _lread(WORD h, LPVOID p, WORD n);
DWORD API _llseek(WORD h, DWORD pos, short how);

/* ---- Glyphennamen ----------------------------------------------------- */
/* Windows-ANSI (1252), Zeichen 32..255, "-" = keins */
static const char __far nm1252[] =
    "space exclam quotedbl numbersign dollar percent ampersand quotesingle "
    "parenleft parenright asterisk plus comma hyphen period slash "
    "zero one two three four five six seven eight nine colon semicolon "
    "less equal greater question at A B C D E F G H I J K L M N O P Q R S T "
    "U V W X Y Z bracketleft backslash bracketright asciicircum underscore "
    "grave a b c d e f g h i j k l m n o p q r s t u v w x y z braceleft bar "
    "braceright asciitilde - Euro - quotesinglbase florin quotedblbase "
    "ellipsis dagger daggerdbl circumflex perthousand Scaron guilsinglleft "
    "OE - Zcaron - - quoteleft quoteright quotedblleft quotedblright bullet "
    "endash emdash tilde trademark scaron guilsinglright oe - zcaron "
    "Ydieresis space exclamdown cent sterling currency yen brokenbar section "
    "dieresis copyright ordfeminine guillemotleft logicalnot hyphen "
    "registered macron degree plusminus twosuperior threesuperior acute mu "
    "paragraph periodcentered cedilla onesuperior ordmasculine "
    "guillemotright onequarter onehalf threequarters questiondown Agrave "
    "Aacute Acircumflex Atilde Adieresis Aring AE Ccedilla Egrave Eacute "
    "Ecircumflex Edieresis Igrave Iacute Icircumflex Idieresis Eth Ntilde "
    "Ograve Oacute Ocircumflex Otilde Odieresis multiply Oslash Ugrave "
    "Uacute Ucircumflex Udieresis Yacute Thorn germandbls agrave aacute "
    "acircumflex atilde adieresis aring ae ccedilla egrave eacute "
    "ecircumflex edieresis igrave iacute icircumflex idieresis eth ntilde "
    "ograve oacute ocircumflex otilde odieresis divide oslash ugrave uacute "
    "ucircumflex udieresis yacute thorn ydieresis ";
/* zusaetzlich fuer seac (StandardEncoding C1..CF, F5) und als Ersatz
   fuer 27h/60h: Stelle in ex[] */
static const char __far nmex[] =
    "grave acute circumflex tilde macron breve dotaccent dieresis - ring "
    "cedilla - hungarumlaut ogonek caron dotlessi quoteright quoteleft ";
#define NEX     18
#define EX_QR   16
#define EX_QL   17

/* Schluesselwoerter */
static const char __far K_EEXEC[] = "eexec";
static const char __far K_FAM[] = "/FamilyName";
static const char __far K_FONTN[] = "/FontName";
static const char __far K_WGT[] = "/Weight";
static const char __far K_ITA[] = "/ItalicAngle";
static const char __far K_FIX[] = "/isFixedPitch";
static const char __far K_TRUE[] = "true";
static const char __far K_MAT[] = "/FontMatrix";
static const char __far K_BBOX[] = "/FontBBox";
static const char __far K_ENC[] = "/Encoding";
static const char __far K_STD[] = "StandardEncoding";
static const char __far K_DEF[] = "def";
static const char __far K_READONLY[] = "readonly";
static const char __far K_LENIV[] = "/lenIV";
static const char __far K_SUBRS[] = "/Subrs";
static const char __far K_CS[] = "/CharStrings";
static const char __far K_RD[] = "RD";
static const char __far K_RD2[] = "-|";
static const char __far K_A[] = "/A";
static const char __far W_BOLD[] = "BOLD";
static const char __far W_BLACK[] = "BLACK";
static const char __far W_HEAVY[] = "HEAVY";
static const char __far W_DEMI[] = "DEMI";
static const char __far W_SEMI[] = "SEMIBOLD";
static const char __far E_PFM[] = ".PFM";
static const char __far D_PFM[] = "PFM\\";

/* ---- Leser (Arbeitsbereich: 8 KB Puffer, dahinter der Zustand) -------- */
#define RBUF    8192
struct rd {
    WORD  fh, bpos, blen;
    DWORD segleft;
    BYTE  pfb, segtype, eex, hex, eof, bin;
    WORD  r;                    /* eexec-Schluessel                     */
    short back;                 /* zurueckgelegtes Zeichen              */
    char  tok[80];
    WORD  tl;
    char  str[64];              /* letzte Zeichenkette (...)            */
    char  last[32];             /* Glyphenname vor RD                   */
    char  p[80];                /* Pfad der PFM                         */
    BYTE  cust;                 /* 1 eigene Kodierung, 2 dabei /A bei 65 */
};
static BYTE FAR *rb_buf;
static struct rd FAR *R;

static short rb(void)                   /* rohes Byte                   */
{
    for (;;) {
        if (R->eof)
            return -1;
        if (R->bpos >= R->blen) {
            R->blen = _lread(R->fh, (LPVOID)rb_buf, RBUF);
            R->bpos = 0;
            if (!R->blen || R->blen == 0xFFFF) {
                R->eof = 1;
                return -1;
            }
        }
        if (R->pfb && !R->segleft) {    /* Abschnittskopf 80h t len32   */
            BYTE h[6];
            WORD k;
            for (k = 0; k < 6; k++) {
                if (R->bpos >= R->blen) {
                    R->blen = _lread(R->fh, (LPVOID)rb_buf, RBUF);
                    R->bpos = 0;
                    if (!R->blen || R->blen == 0xFFFF) { R->eof = 1; return -1; }
                }
                h[k] = rb_buf[R->bpos++];
            }
            if (h[0] != 0x80 || h[1] < 1 || h[1] > 2) { R->eof = 1; return -1; }
            if (R->eex && h[1] != 2) { R->eof = 1; return -1; }    /* Ende */
            R->segtype = h[1];
            R->segleft = (DWORD)h[2] | (DWORD)h[3] << 8 | (DWORD)h[4] << 16 |
                         (DWORD)h[5] << 24;
            continue;
        }
        if (R->pfb)
            R->segleft--;
        return rb_buf[R->bpos++];
    }
}

static short hexv(short c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static short nb(void)                   /* naechstes Klartext-Byte      */
{
    short c, h, l;
    if (R->back >= 0) {
        c = R->back;
        R->back = -1;
        return c;
    }
    if (!R->eex)
        return rb();
    if (R->hex) {
        do { c = rb(); } while (c == ' ' || c == '\r' || c == '\n' || c == '\t');
        if ((h = hexv(c)) < 0)
            return -1;
        if ((l = hexv(rb())) < 0)
            return -1;
        c = h << 4 | l;
    } else if ((c = rb()) < 0)
        return -1;
    h = (short)(c ^ (R->r >> 8));
    R->r = (WORD)((c + R->r) * 52845u + 22719u);
    return h & 0xFF;
}

static int is_ws(short c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == 0 || c == 12; }
static int is_dl(short c)
{
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' ||
           c == '{' || c == '}' || c == '/' || c == '%';
}

/* naechstes Wort in R->tok; 0 = Ende. Nach einem gewoehnlichen Wort ist
   genau ein trennendes Leerzeichen verbraucht (RD-Daten folgen dahinter) */
static int gt(void)
{
    short c;
    WORD n = 0;
    for (;;) {
        if ((c = nb()) < 0)
            return 0;
        if (c == '%') {                         /* Kommentar            */
            while ((c = nb()) >= 0 && c != '\r' && c != '\n')
                ;
            continue;
        }
        if (!is_ws(c))
            break;
    }
    if (c == '(') {                             /* Zeichenkette         */
        short d = 1;
        while ((c = nb()) >= 0) {
            if (c == '\\') { c = nb(); if (c < 0) break; }
            else if (c == '(') d++;
            else if (c == ')' && !--d) break;
            if (n < sizeof(R->str) - 1)
                R->str[n++] = (char)c;
        }
        R->str[n] = 0;
        R->tok[0] = '('; R->tok[1] = 0; R->tl = 1;
        return 1;
    }
    if (c == '[' || c == ']' || c == '{' || c == '}') {
        R->tok[0] = (char)c; R->tok[1] = 0; R->tl = 1;
        return 1;
    }
    R->tok[n++] = (char)c;                      /* auch '/' vorn        */
    for (;;) {
        if ((c = nb()) < 0)
            break;
        if (is_ws(c))
            break;
        if (is_dl(c)) {
            R->back = c;
            break;
        }
        if (n < sizeof(R->tok) - 1)
            R->tok[n++] = (char)c;
    }
    R->tok[n] = 0;
    R->tl = n;
    return 1;
}

static int teq(LPCSTR k)
{
    WORD i;
    for (i = 0; k[i]; i++)
        if (R->tok[i] != k[i])
            return 0;
    return R->tok[i] == 0;
}

static int isnum(void)
{
    char c = R->tok[0];
    return (c >= '0' && c <= '9') || ((c == '-' || c == '+' || c == '.') && R->tok[1] &&
           R->tok[1] != '|');
}
static long tnum(void)
{
    long v = 0;
    WORD i = 0;
    int neg = 0;
    if (R->tok[0] == '-') { neg = 1; i = 1; }
    else if (R->tok[0] == '+') i = 1;
    for (; R->tok[i] >= '0' && R->tok[i] <= '9'; i++)
        v = v * 10 + (R->tok[i] - '0');
    return neg ? -v : v;
}
/* reelle Zahl * 1e8 (FontMatrix) */
static long tnum8(void)
{
    long v = 0;
    WORD i = 0, d = 0, dot = 0;
    int neg = 0;
    if (R->tok[0] == '-') { neg = 1; i = 1; }
    for (; R->tok[i]; i++) {
        char c = R->tok[i];
        if (c == '.') { dot = 1; continue; }
        if (c < '0' || c > '9') break;
        if (dot) { if (d >= 8) continue; d++; }
        v = v * 10 + (c - '0');
        if (v > 100000000L) break;
    }
    for (; d < 8; d++)
        v *= 10;
    return neg ? -v : v;
}

/* Gross/klein egal: enthaelt s das Wort w (gross geschrieben)? */
static int has_w(LPCSTR s, LPCSTR w)
{
    WORD i, k;
    for (i = 0; s[i]; i++) {
        for (k = 0; w[k]; k++) {
            char c = s[i + k];
            if (c >= 'a' && c <= 'z') c -= 32;
            if (c != w[k]) break;
        }
        if (!w[k])
            return 1;
    }
    return 0;
}

static int rd_open(LPCSTR path, BYTE FAR *wk)
{
    short c;
    rb_buf = wk;
    R = (struct rd FAR *)(wk + RBUF);
    fmemset((void FAR *)R, 0, sizeof(*R));
    R->back = -1;
    R->fh = _lopen(path, 0);
    if (R->fh == 0xFFFF)
        return -1;
    c = rb();                                   /* 80h = PFB            */
    if (c == 0x80) {
        R->pfb = 1;
        _llseek(R->fh, 0, 0);
        R->blen = R->bpos = 0;
    } else
        R->back = c;
    return 0;
}
static void rd_close(void)
{
    if (R && R->fh != 0xFFFF)
        _lclose(R->fh);
}

/* nach "eexec": Schluessel ansetzen, 4 Zufallsbytes weg */
static void rd_eexec(void)
{
    short c, k;
    R->back = -1;
    if (R->pfb) {
        while (!R->eof && R->segtype == 1)      /* Rest des Klartexts   */
            if (rb() < 0)
                break;
        R->back = -1;
        if (R->segtype != 2) {                  /* erstes Byte nachholen */
            R->eof = 1;
            return;
        }
        /* rb hat das erste Byte des Abschnitts 2 gelesen: zurueck */
        R->bpos--;
        R->segleft++;
    } else {
        do { c = rb(); } while (is_ws(c));
        R->hex = hexv(c) >= 0;
        if (R->bpos) { R->bpos--; }             /* Zeichen zurueck      */
    }
    R->eex = 1;
    R->r = 55665u;
    for (k = 0; k < 4; k++)
        nb();
}

/* ---- Klartextteil ------------------------------------------------------ */
/* Ergebnis in t1info; names (falls nicht 0): Kodierung 32..255, je 24 Byte */
static void clear_part(struct t1info FAR *fi, char FAR *names)
{
    R->cust = 0;
    while (gt()) {
        if (teq(K_EEXEC))
            break;
        if (teq(K_FAM) && gt() && R->tok[0] == '(')
            fstrncpy(fi->fam, R->str, sizeof(fi->fam));
        else if (teq(K_FONTN) && gt() && !fi->fam[0] && R->tok[0] == '/')
            fstrncpy(fi->fam, R->tok + 1, sizeof(fi->fam));
        else if (teq(K_WGT) && gt() && R->tok[0] == '(') {
            if (has_w(R->str, W_BOLD) || has_w(R->str, W_BLACK) || has_w(R->str, W_HEAVY) ||
                has_w(R->str, W_DEMI) || has_w(R->str, W_SEMI))
                fi->style |= 1;
        } else if (teq(K_ITA) && gt() && isnum()) {
            if (tnum8())
                fi->style |= 2;
        } else if (teq(K_FIX) && gt())
            fi->pitch = teq(K_TRUE);
        else if (teq(K_MAT) && gt() && gt() && isnum()) {
            long v = tnum8();
            if (v > 0)
                fi->upem = (WORD)((100000000L + v / 2) / v);
        } else if (teq(K_BBOX) && gt()) {
            WORD k;
            for (k = 0; k < 4 && gt() && isnum(); k++)
                fi->bbox[k] = (short)tnum();
        } else if (teq(K_ENC) && gt()) {
            long code = -1;
            if (teq(K_STD))
                continue;
            R->cust = 1;                            /* eigene Kodierung   */
            while (gt()) {
                if (teq(K_DEF) || teq(K_READONLY))
                    break;
                if (isnum())
                    code = tnum();
                else if (R->tok[0] == '/' && code >= 32 && code <= 255) {
                    if (code == 'A' && teq(K_A))
                        R->cust = 2;                /* doch lateinisch   */
                    if (names)
                        fstrncpy(names + (WORD)(code - 32) * 24, R->tok + 1, 24);
                    code = -1;
                }
            }
        }
    }
    if (!fi->upem)
        fi->upem = 1000;
}

/* PFM neben der PFB: X\NAME.PFM oder X\PFM\NAME.PFM -> Name, Stil */
static int pfm_info(LPCSTR pfm, struct t1info FAR *fi, BYTE FAR *b)
{
    WORD h = _lopen(pfm, 0), n;
    DWORD fo;
    if (h == 0xFFFF)
        return -1;
    n = _lread(h, (LPVOID)b, 512);
    if (n < 117 || n == 0xFFFF || *(WORD FAR *)b != 0x100) {
        _lclose(h);
        return -1;
    }
    fi->style = (BYTE)((*(WORD FAR *)(b + 83) >= 600 ? 1 : 0) | (b[80] ? 2 : 0));
    fi->pitch = (b[90] & 1) ? 0 : 1;
    fo = *(DWORD FAR *)(b + 105);
    if (fo && _llseek(h, fo, 0) == fo && _lread(h, (LPVOID)(b + 512), 32) != 0xFFFF) {
        b[512 + 31] = 0;
        if (b[512])
            fstrncpy(fi->fam, (LPCSTR)(b + 512), sizeof(fi->fam));
    }
    _lclose(h);
    return 0;
}

int t1_face(LPCSTR pfb, LPCSTR pfm, struct t1info FAR *fi, BYTE FAR *wk)
{
    char FAR *p;
    WORD l, k;
    fmemset((void FAR *)fi, 0, sizeof(*fi));
    if (rd_open(pfb, wk))
        return -1;
    clear_part(fi, 0);
    rd_close();
    p = R->p;
    fi->sym = R->cust == 1;
    if (!fi->fam[0] || fi->bbox[3] <= fi->bbox[1])
        return -1;
    /* PFM: angegeben oder daneben suchen */
    if (pfm && pfm[0])
        pfm_info(pfm, fi, wk);
    else if ((l = fstrlen(pfb)) > 4 && l < 74) {
        for (k = 0; k < l - 4; k++)
            p[k] = pfb[k];
        for (k = 0; k < 5; k++)
            p[l - 4 + k] = E_PFM[k];
        if (pfm_info(p, fi, wk)) {
            WORD s = l;                         /* ..\PFM\NAME.PFM      */
            while (s && pfb[s - 1] != '\\')
                s--;
            if (s && l + 4 < sizeof(R->p)) {
                for (k = 0; k < s; k++)
                    p[k] = pfb[k];
                for (k = 0; k < 4; k++)
                    p[s + k] = D_PFM[k];
                for (k = s; k < l - 4; k++)
                    p[k + 4] = pfb[k];
                for (k = 0; k < 5; k++)
                    p[l + k] = E_PFM[k];
                pfm_info(p, fi, wk);
            }
        }
    }
    return 0;
}

/* ---- Laden ------------------------------------------------------------- */
#define XS_SUB   sizeof(struct t1x)
#define NSUB     1600
#define XS_NAMES (XS_SUB + 2 * NSUB)
#define XS_DATA  (XS_NAMES + 224 * 24)
#define XS_END   0xFFE0u

#define X       ((struct t1x FAR *)MKFP(xs, 0))
#define SUBR(i) (((WORD FAR *)MKFP(xs, XS_SUB))[i])

/* Wort ab Stelle pos einer Namensliste mit n vergleichen -> Stelle des
   naechsten Worts, Bit 15 = gleich */
static WORD name_eq(LPCSTR lst, WORD pos, LPCSTR n)
{
    WORD i = pos, k = 0;
    int eq = 1;
    while (lst[i] && lst[i] != ' ') {
        if (eq && lst[i] != n[k]) eq = 0;
        if (eq) k++;
        i++;
    }
    if (eq && n[k])
        eq = 0;
    return (i + 1) | (eq ? 0x8000u : 0);
}

static WORD store(WORD xs, WORD len)            /* Daten lesen, entschl. */
{
    WORD top = X->dtop, k, iv = X->leniv < 0 ? 0 : (WORD)X->leniv, n = 0;
    BYTE FAR *d;
    WORD r = 4330u;
    if (len <= iv || (DWORD)top + 2 + len > XS_END) {
        for (k = 0; k < len; k++)                 /* ueberlesen          */
            nb();
        return 0;
    }
    d = (BYTE FAR *)MKFP(xs, top + 2);
    for (k = 0; k < len; k++) {
        short c = nb();
        BYTE p;
        if (c < 0)
            return 0;
        if (X->leniv < 0)
            p = (BYTE)c;
        else {
            p = (BYTE)(c ^ (r >> 8));
            r = (WORD)((c + r) * 52845u + 22719u);
        }
        if (k >= iv)
            d[n++] = p;
    }
    *(WORD FAR *)MKFP(xs, top) = n;
    X->dtop = top + 2 + n;
    if (X->dtop & 1)
        X->dtop++;
    return top;
}

int t1_load(LPCSTR pfb, WORD xs, WORD FAR *gid, struct t1info FAR *fi, BYTE FAR *wk)
{
    WORD mode = 0, k;
    long n1 = 0, n2 = 0, cs_n = 0, cs_seen = 0;
    fmemset(MKFP(xs, 0), 0, XS_DATA);
    for (k = 0; k < 224; k++)
        gid[k] = 0;
    X->leniv = 4;
    X->dtop = XS_DATA;
    if (rd_open(pfb, wk))
        return -1;
    fmemset((void FAR *)fi, 0, sizeof(*fi));
    clear_part(fi, (char FAR *)MKFP(xs, XS_NAMES));
    X->sym = R->cust == 1;
    fi->sym = X->sym;
    if (R->eof) {
        rd_close();
        return -1;
    }
    rd_eexec();
    while (!(mode == 2 && cs_seen >= cs_n) && gt()) {
        if (isnum()) {
            n2 = n1; n1 = tnum();
        } else if (teq(K_LENIV) && gt() && isnum())
            X->leniv = (short)tnum();
        else if (teq(K_SUBRS) && gt() && isnum()) {
            X->nsub = (WORD)(tnum() > NSUB ? NSUB : tnum());
            mode = 1;
        } else if (teq(K_CS) && gt() && isnum()) {
            cs_n = tnum();
            mode = 2;
        } else if (teq(K_RD) || teq(K_RD2)) {
            WORD len = (WORD)n1;
            if (mode == 1) {
                WORD off = store(xs, len);
                if (n2 >= 0 && n2 < X->nsub)
                    SUBR((WORD)n2) = off;
            } else if (mode == 2) {
                WORD off = store(xs, len), pos;
                cs_seen++;
                if (!off || !R->last[0])
                    continue;
                if (X->sym) {
                    for (k = 0; k < 224; k++)
                        if (!fstrcmp((LPCSTR)MKFP(xs, XS_NAMES + k * 24), (LPCSTR)R->last))
                            gid[k] = off;
                } else {
                    for (k = 0, pos = 0; k < 224; k++) {
                        pos = name_eq(nm1252, pos, (LPCSTR)R->last);
                        if (pos & 0x8000u)
                            gid[k] = off;
                        pos &= 0x7FFF;
                    }
                }
                for (k = 0, pos = 0; k < NEX; k++) {
                    pos = name_eq(nmex, pos, (LPCSTR)R->last);
                    if (pos & 0x8000u)
                        X->ex[k] = off;
                    pos &= 0x7FFF;
                }
            } else {
                for (k = 0; k < len; k++)
                    nb();
            }
            R->last[0] = 0;
        } else if (R->tok[0] == '/' && mode == 2) {
            fstrncpy(R->last, R->tok + 1, sizeof(R->last));
        }
    }
    rd_close();
    if (!X->sym) {                              /* Ersatz ' und `       */
        if (!gid[39 - 32]) gid[39 - 32] = X->ex[EX_QR];
        if (!gid[96 - 32]) gid[96 - 32] = X->ex[EX_QL];
    }
    return cs_seen ? 0 : -1;
}

/* ---- Zeichenbefehle deuten ---------------------------------------------- */
static WORD ppm, upm;

static WORD xs0;
#define XX ((struct t1x FAR *)MKFP(xs0, 0))

static short tx(long x) { x += XX->ox; return (short)(x * ppm / (long)upm); }
static short ty(long y) { y += XX->oy; return (short)-(y * ppm / (long)upm); }

static void line_to(long x, long y)
{
    tt_edge(tx(XX->cx), ty(XX->cy), tx(x), ty(y));
    XX->cx = x; XX->cy = y;
    XX->open = 1;
}

static void cubic(long x1, long y1, long x2, long y2, long x3, long y3)
{
    short a0 = tx(XX->cx), b0 = ty(XX->cy), a1 = tx(x1), b1 = ty(y1);
    short a2 = tx(x2), b2 = ty(y2), a3 = tx(x3), b3 = ty(y3);
    short la, lb, n, i;
    long l = 0;
    la = a1 - a0; l += la < 0 ? -la : la; lb = b1 - b0; l += lb < 0 ? -lb : lb;
    la = a2 - a1; l += la < 0 ? -la : la; lb = b2 - b1; l += lb < 0 ? -lb : lb;
    la = a3 - a2; l += la < 0 ? -la : la; lb = b3 - b2; l += lb < 0 ? -lb : lb;
    n = l > 2048 ? 16 : l > 1024 ? 12 : l > 512 ? 8 : l > 192 ? 4 : 2;
    la = a0; lb = b0;
    for (i = 1; i <= n; i++) {
        long t = i, u = n - i, n3 = (long)n * n * n;
        short x = (short)((u * u * u * a0 + 3 * u * u * t * a1 + 3 * u * t * t * a2 +
                           t * t * t * a3) / n3);
        short y = (short)((u * u * u * b0 + 3 * u * u * t * b1 + 3 * u * t * t * b2 +
                           t * t * t * b3) / n3);
        tt_edge(la, lb, x, y);
        la = x; lb = y;
    }
    XX->cx = x3; XX->cy = y3;
    XX->open = 1;
}

static void close_sub(void)
{
    if (XX->open && (XX->cx != XX->sx || XX->cy != XX->sy))
        tt_edge(tx(XX->cx), ty(XX->cy), tx(XX->sx), ty(XX->sy));
    XX->open = 0;
}

static void move_to(long x, long y)
{
    if (XX->flex) {                             /* Flex-Punkt merken    */
        XX->cx = x; XX->cy = y;
        if (XX->fn < 8) { XX->fx[XX->fn] = x; XX->fy[XX->fn] = y; XX->fn++; }
        return;
    }
    close_sub();
    XX->cx = XX->sx = x;
    XX->cy = XX->sy = y;
}

#define ST(i)   (XX->st[i])
#define POP()   (XX->sp ? XX->st[--XX->sp] : 0L)

/* 0 weiter, 1 return, 2 endchar/Fehler */
static int run(WORD off, WORD depth)
{
    BYTE FAR *p;
    WORD len, i = 0;
    if (!off || depth > 10)
        return 2;
    len = *(WORD FAR *)MKFP(xs0, off);
    p = (BYTE FAR *)MKFP(xs0, off + 2);
    while (i < len) {
        BYTE v = p[i++];
        long a;
        if (v >= 32) {                          /* Zahlen               */
            if (v <= 246) a = (long)v - 139;
            else if (v <= 250) { a = ((long)v - 247) * 256 + p[i++] + 108; }
            else if (v <= 254) { a = -((long)v - 251) * 256 - p[i++] - 108; }
            else {
                a = (long)p[i] << 24 | (long)p[i + 1] << 16 | (long)p[i + 2] << 8 | p[i + 3];
                i += 4;
            }
            if (XX->sp < 24)
                XX->st[XX->sp++] = a << 6;
            continue;
        }
        switch (v) {
        case 1: case 3:                         /* hstem, vstem         */
            XX->sp = 0;
            break;
        case 4:                                 /* vmoveto              */
            move_to(XX->cx, XX->cy + ST(0)); XX->sp = 0;
            break;
        case 5:                                 /* rlineto              */
            line_to(XX->cx + ST(0), XX->cy + ST(1)); XX->sp = 0;
            break;
        case 6:                                 /* hlineto              */
            line_to(XX->cx + ST(0), XX->cy); XX->sp = 0;
            break;
        case 7:                                 /* vlineto              */
            line_to(XX->cx, XX->cy + ST(0)); XX->sp = 0;
            break;
        case 8: {                               /* rrcurveto            */
            long x1 = XX->cx + ST(0), y1 = XX->cy + ST(1);
            long x2 = x1 + ST(2), y2 = y1 + ST(3);
            cubic(x1, y1, x2, y2, x2 + ST(4), y2 + ST(5));
            XX->sp = 0;
            break;
        }
        case 9:                                 /* closepath            */
            close_sub(); XX->sp = 0;
            break;
        case 10: {                              /* callsubr             */
            WORD s = (WORD)(POP() >> 6);
            int r;
            if (s >= XX->nsub)
                return 2;
            r = run(((WORD FAR *)MKFP(xs0, XS_SUB))[s], depth + 1);
            if (r == 2)
                return 2;
            break;
        }
        case 11:                                /* return               */
            return 1;
        case 13:                                /* hsbw                 */
            XX->cx = XX->sx = ST(0); XX->cy = XX->sy = 0;
            if (!XX->inseac)
                XX->wx = ST(1);
            XX->sbx = ST(0);
            XX->sp = 0;
            break;
        case 14:                                /* endchar              */
            close_sub();
            return 2;
        case 21:                                /* rmoveto              */
            move_to(XX->cx + ST(0), XX->cy + ST(1)); XX->sp = 0;
            break;
        case 22:                                /* hmoveto              */
            move_to(XX->cx + ST(0), XX->cy); XX->sp = 0;
            break;
        case 30: {                              /* vhcurveto            */
            long x1 = XX->cx, y1 = XX->cy + ST(0);
            long x2 = x1 + ST(1), y2 = y1 + ST(2);
            cubic(x1, y1, x2, y2, x2 + ST(3), y2);
            XX->sp = 0;
            break;
        }
        case 31: {                              /* hvcurveto            */
            long x1 = XX->cx + ST(0), y1 = XX->cy;
            long x2 = x1 + ST(1), y2 = y1 + ST(2);
            cubic(x1, y1, x2, y2, x2, y2 + ST(3));
            XX->sp = 0;
            break;
        }
        case 12:
            if (i >= len)
                return 2;
            v = p[i++];
            switch (v) {
            case 6: {                           /* seac                 */
                long asb = ST(0), adx = ST(1), ady = ST(2);
                WORD bc = (WORD)(ST(3) >> 6), ac = (WORD)(ST(4) >> 6), bo, ao;
                long sbx = XX->sbx;
                if (XX->inseac)
                    return 2;
                bo = t1_stdglyph(xs0, bc);
                ao = t1_stdglyph(xs0, ac);
                XX->sp = 0;
                XX->inseac = 1;
                if (bo)
                    run(bo, depth + 1);
                close_sub();
                XX->sp = 0;
                XX->ox = adx + sbx - asb;
                XX->oy = ady;
                if (ao)
                    run(ao, depth + 1);
                close_sub();
                XX->ox = XX->oy = 0;
                XX->inseac = 0;
                return 2;
            }
            case 7:                             /* sbw                  */
                XX->cx = XX->sx = ST(0); XX->cy = XX->sy = ST(1);
                if (!XX->inseac)
                    XX->wx = ST(2);
                XX->sbx = ST(0);
                XX->sp = 0;
                break;
            case 12: {                          /* div                  */
                long b = POP(), a2 = POP();
                if (XX->sp < 24)
                    XX->st[XX->sp++] = b ? a2 * 64 / b : 0;
                break;
            }
            case 16: {                          /* callothersubr        */
                WORD os = (WORD)(POP() >> 6), n = (WORD)(POP() >> 6), k;
                XX->pp = 0;
                for (k = 0; k < n && XX->sp; k++)
                    if (XX->pp < 8)
                        XX->ps[XX->pp++] = POP();
                if (os == 1) {                  /* Flex beginnen        */
                    XX->flex = 1; XX->fn = 0;
                    XX->f0x = XX->cx; XX->f0y = XX->cy;
                } else if (os == 0 && XX->flex) {   /* Flex: zwei Kurven */
                    XX->flex = 0;
                    if (XX->fn >= 7) {
                        XX->cx = XX->f0x; XX->cy = XX->f0y;
                        cubic(XX->fx[1], XX->fy[1], XX->fx[2], XX->fy[2], XX->fx[3], XX->fy[3]);
                        cubic(XX->fx[4], XX->fy[4], XX->fx[5], XX->fy[5], XX->fx[6], XX->fy[6]);
                    }
                }
                break;
            }
            case 17:                            /* pop                  */
                if (XX->sp < 24)
                    XX->st[XX->sp++] = XX->pp ? XX->ps[--XX->pp] : 0;
                break;
            case 33:                            /* setcurrentpoint      */
                XX->sp = 0;                     /* Flex hat ihn gesetzt */
                break;
            default:                            /* dotsection, vstem3.. */
                XX->sp = 0;
                break;
            }
            break;
        default:
            XX->sp = 0;
            break;
        }
    }
    return 0;
}

/* Glyphe der StandardEncoding (seac) */
WORD t1_stdglyph(WORD xs, WORD c)
{
    if (c == 0x27) return X->ex[EX_QR];
    if (c == 0x60) return X->ex[EX_QL];
    if (c >= 0x21 && c < 0x7F) return X->glyph[c - 32];
    if (c >= 0xC1 && c <= 0xCF) return X->ex[c - 0xC1];
    if (c == 0xF5) return X->ex[15];
    return 0;
}

/* Umriss einer Glyphe als Kanten (tt_edge); -> Vorschub in 26.6 */
long t1_glyph(WORD xs, WORD off, WORD ppem, WORD upem)
{
    xs0 = xs; ppm = ppem; upm = upem ? upem : 1000;
    XX->sp = XX->pp = 0;
    XX->cx = XX->cy = XX->sx = XX->sy = 0;
    XX->ox = XX->oy = 0;
    XX->open = XX->flex = XX->inseac = 0;
    XX->wx = 0;
    if (off)
        run(off, 0);
    close_sub();
    return XX->wx * ppem / (long)upm;
}

/* Zeichen fuer seac: die gid-Tabelle der Schrift im Kopf mitfuehren */
void t1_setglyphs(WORD xs, const WORD FAR *gid)
{
    WORD k;
    for (k = 0; k < 224; k++)
        X->glyph[k] = gid[k];
}

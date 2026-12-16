/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Type-1-Schriften (Adobe, wie ATM unter Windows 3.x),
 * docs/GUI-WIN16.md "Type 1".
 * Eigene Umsetzung nach der Formatbeschreibung "Adobe Type 1 Font Format"
 * (Adobe, oeffentlich): .PFB (Abschnitte 80h 01/02/03) oder .PFA (Hex),
 * eexec-Verschluesselung (55665), Zeichenbefehle (4330, lenIV), Befehle
 * hsbw/sbw, Strecken, Kurven, Unterprogramme, Flex ueber OtherSubrs 0-2,
 * seac (Akzente). Waagerechte Stiele (hstem) und Blue Zones richten die
 * Umrisse senkrecht am Pixelraster aus ("leichte" Ausrichtung wie die
 * Hinter der Zeit, nur y; Abschnitt "Ausrichtung" unten). Die Umrisse gehen als Kanten (26.6) an den Rasterer in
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
static const char __far K_WV[] = "/WeightVector";
static const char __far K_BLUE[] = "/BlueValues";
static const char __far K_OBLUE[] = "/OtherBlues";
static const char __far K_BSC[] = "/BlueScale";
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
        } else if (teq(K_WV) && !fi->nm && gt() && R->tok[0] == '[') {
            /* Multiple Master: Gewichte der Standardinstanz, 16.16 */
            while (gt() && isnum() && fi->nm < 16)
                fi->wv[fi->nm++] = tnum8() / 10000 * 65536L / 10000;
        } else if (teq(K_BBOX) && gt()) {
            WORD k;
            for (k = 0; k < 4 && gt() && isnum(); k++)
                fi->bbox[k] = (short)tnum();
        } else if (teq(K_ENC) && gt()) {
            long code = -1;
            if (teq(K_STD) || !isnum() || R->cust)  /* nur "/Encoding n   */
                continue;                           /* array": eigene     */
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
#define NSUB     T1_NSUB
#define XS_NAMES (XS_SUB + 2 * NSUB)
#define XS_DATA  (XS_NAMES + 224 * 24)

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

/* Platz in den Datensegmenten (bis NDS zu 64 KB): Adresse als WORD =
   Segment << 13 | Stelle / 8; 0 = keine (jedes Segment beginnt bei 8) */
static WORD dalloc(WORD xs, WORD n)
{
    WORD top, k;
    if (n > 0xFFF0u - 16)
        return 0;
    k = X->dk;
    if (!X->dsel[k] || (DWORD)X->dtop + n > 0xFFF0u) {
        if (X->dsel[k])
            k++;
        if (k >= NDS || !(X->dsel[k] = seg_new(0xFFF0u)))
            return 0;
        X->dk = (BYTE)k;
        X->dtop = 8;
    }
    top = X->dtop;
    X->dtop = (top + n + 7) & ~7u;
    return k << 13 | top >> 3;
}
static BYTE FAR *dptr(WORD xs, WORD a)
{
    return (BYTE FAR *)MKFP(X->dsel[a >> 13], (a & 0x1FFF) << 3);
}
void t1_free(WORD xs)
{
    WORD k;
    for (k = 0; k < NDS; k++)
        if (X->dsel[k])
            seg_del(X->dsel[k]);
}

static WORD store(WORD xs, WORD len)            /* Daten lesen, entschl. */
{
    WORD k, iv = X->leniv < 0 ? 0 : (WORD)X->leniv, n = 0, a;
    BYTE FAR *d;
    WORD r = 4330u;
    if (len <= iv || !(a = dalloc(xs, len + 2))) {
        for (k = 0; k < len; k++)                 /* ueberlesen          */
            nb();
        return 0;
    }
    d = dptr(xs, a) + 2;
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
    *(WORD FAR *)(d - 2) = n;
    return a;
}

/* /BlueValues bzw. /OtherBlues [ ... ]: Zahlen der obersten Ebene */
static void rd_blues(WORD xs, int other)
{
    WORD d = 0, n = 0, mx = other ? 10 : 14, b = other ? 14 : 0;
    BYTE seen = other ? X->nob : X->nbl;
    while (gt()) {
        if (R->tok[0] == '[' || R->tok[0] == '{') { d++; continue; }
        if (R->tok[0] == ']' || R->tok[0] == '}') { if (d <= 1) break; d--; continue; }
        if (!d)
            break;
        if (d == 1 && isnum() && n < mx && !seen)
            X->bl[b + n++] = (short)tnum();
    }
    if (seen)
        return;
    n &= ~1;
    if (other) X->nob = (BYTE)n; else X->nbl = (BYTE)n;
}

int t1_load(LPCSTR pfb, WORD xs, WORD FAR *gid, struct t1info FAR *fi, BYTE FAR *wk)
{
    WORD mode = 0, k;
    long n1 = 0, n2 = 0, cs_n = 0, cs_seen = 0;
    fmemset(MKFP(xs, 0), 0, XS_DATA);
    for (k = 0; k < 224; k++)
        gid[k] = 0;
    X->leniv = 4;
    X->bsc = 3962;
    if (rd_open(pfb, wk))
        return -1;
    fmemset((void FAR *)fi, 0, sizeof(*fi));
    clear_part(fi, (char FAR *)MKFP(xs, XS_NAMES));
    X->sym = R->cust == 1;
    X->nm = fi->nm;
    for (k = 0; k < fi->nm; k++)
        X->wv[k] = fi->wv[k];
    fi->sym = X->sym;
    if (R->eof) {
        rd_close();
        return -1;
    }
    rd_eexec();
    while (!(mode == 2 && cs_seen >= cs_n) && gt()) {
        if (isnum()) {
            n2 = n1; n1 = tnum();
        } else if (teq(K_BLUE) || teq(K_OBLUE))
            rd_blues(xs, teq(K_OBLUE));
        else if (teq(K_BSC) && gt() && isnum())
            X->bsc = (WORD)(tnum8() / 1000);
        else if (teq(K_LENIV) && gt() && isnum())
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

/* ---- Ausrichtung (senkrecht) ------------------------------------------
 * Eigene, einfache Fassung nach der Beschreibung der Hinweise in "Adobe
 * Type 1 Font Format" Kap. 5/8 und TN 5177: Blue Zones (BlueValues: erstes
 * Paar unten, weitere oben; OtherBlues unten) bekommen ihre flache Kante
 * auf ganze Pixel, Ueberhaenge unter BlueScale fallen weg. Jeder
 * waagerechte Stiel bekommt eine ganze Pixelbreite (mindestens 1) und
 * liegt an seiner Zone bzw. mittig auf dem Raster; Geisterstiele (-20 oben,
 * -21 unten) nur die Kante. CFF-hintmask schaltet die aktiven Stiele
 * um (die Abbildung wird neu gebaut; Kanten beginnen am schon abgebildeten
 * Punkt), Type-1-Hint-Austausch (OtherSubr 3) faengt neu an; CID-Schriften
 * haben je Font-DICT eigene Blue Zones. Alle Punkte dazwischen werden stueckweise
 * linear zwischen den Kanten verschoben, darueber/darunter wie die
 * naechste Kante. Waagerecht bleibt alles, wie es ist (wie "leicht").
 */
int t1_hinton = 1;
static long sc(long v) { return v * ppm / (long)upm; }
static long rnd(long v) { return (v + 32) & ~63L; }

/* Kante e (Einheiten * 64) in einer Zone? unten = 1: untere Zonen.
   -> ausgerichtete Kante (26.6) in *h; 0 = keine Zone */
static int zone(long e, int unten, long FAR *h)
{
    WORD k, n = unten ? 1 : XX->nbl / 2, a = unten ? 0 : 1;
    WORD pass;
    for (pass = 0; pass < 2; pass++) {
        const short FAR *z = pass ? XX->bl + 14 : XX->bl;
        if (pass) { if (!unten) break; a = 0; n = XX->nob / 2; }
        else if (!XX->nbl) continue;
        for (k = a; k < n; k++) {
            long lo = ((long)z[2 * k] - 1) << 6, hi = ((long)z[2 * k + 1] + 1) << 6;
            long ref = (long)(unten ? z[2 * k + 1] : z[2 * k]) << 6, r;
            if (e < lo || e > hi)
                continue;
            r = rnd(sc(ref));
            if ((WORD)ppm * 100u < XX->bsc)     /* Ueberhang weg     */
                *h = r;
            else
                *h = r + rnd(sc(e) - sc(ref));
            return 1;
        }
    }
    return 0;
}

static void hpair(long o, long h)
{
    WORD i, j;
    if (XX->hn >= 32)
        return;
    for (i = 0; i < XX->hn && XX->ho[i] < o; i++)
        ;
    if (i < XX->hn && XX->ho[i] == o)
        return;
    for (j = XX->hn; j > i; j--) {
        XX->ho[j] = XX->ho[j - 1]; XX->hh[j] = XX->hh[j - 1];
    }
    XX->ho[i] = o; XX->hh[i] = h;
    XX->hn++;
}

static void hbuild(void)
{
    WORD i, k;
    XX->hn = 0;
    XX->hdirty = 0;
    for (i = 0; i < XX->ns; i++)
        XX->sa[i] &= 1;
    for (i = 0; i < XX->ns; i++) {
        long lo = XX->sl[i], hi = XX->sh[i], w = hi - lo, hl, hh, el;
        int ghost = 0;
        if (!(XX->sa[i] & 1))                   /* per hintmask aus      */
            continue;
        if (w == -21 * 64L) { ghost = 2; lo = hi = lo + w; }      /* unten */
        else if (w == -20 * 64L) { ghost = 1; hi = lo; }         /* oben  */
        else if (w < 0) { el = lo; lo = hi; hi = el; }
        for (k = 0; k < i; k++)                 /* ueberlappt einen genommenen: weg */
            if ((XX->sa[k] & 2) &&
                !(hi < XX->sl[k] && hi < XX->sh[k]) && !(lo > XX->sl[k] && lo > XX->sh[k]))
                break;
        if (k < i)
            continue;
        XX->sa[i] |= 2;
        if (ghost) {
            if (!zone(lo, ghost == 2, (long FAR *)&hl))
                hl = rnd(sc(lo));
            hpair(sc(lo), hl);
            continue;
        }
        w = rnd(sc(hi) - sc(lo));
        if (w < 64)
            w = 64;
        if (zone(lo, 1, (long FAR *)&hl))
            hh = hl + w;
        else if (zone(hi, 0, (long FAR *)&hh))
            hl = hh - w;
        else {
            hl = rnd((sc(lo) + sc(hi) - w) / 2);
            hh = hl + w;
        }
        hpair(sc(lo), hl);
        hpair(sc(hi), hh);
    }
    for (i = 1; i < XX->hn; i++)                /* Reihenfolge halten   */
        if (XX->hh[i] < XX->hh[i - 1])
            XX->hh[i] = XX->hh[i - 1];
}

static long hmap(long v)
{
    WORD i;
    long a, b;
    if (XX->hdirty)
        hbuild();
    if (!XX->hn)
        return v;
    if (v <= XX->ho[0])
        return v + XX->hh[0] - XX->ho[0];
    for (i = 1; i < XX->hn && v > XX->ho[i]; i++)
        ;
    if (i == XX->hn)
        return v + XX->hh[i - 1] - XX->ho[i - 1];
    a = XX->ho[i - 1]; b = XX->ho[i];
    return XX->hh[i - 1] + (v - a) * (XX->hh[i] - XX->hh[i - 1]) / (b - a);
}

/* waagerechter Stiel (absolut, Einheiten * 64) merken */
static void hstem_add(long lo, long w, WORD idx)
{
    if (!t1_hinton || XX->ns >= 16)
        return;
    XX->sl[XX->ns] = lo;
    XX->sh[XX->ns] = lo + w;
    XX->sidx[XX->ns] = (BYTE)idx;         /* Nummer fuer hintmask         */
    XX->sa[XX->ns] = 1;                 /* aktiv, bis hintmask anders sagt */
    XX->ns++;
    XX->hdirty = 1;
}

static short tx(long x) { x += XX->ox; return (short)(x * ppm / (long)upm); }
static short ty(long y)
{
    long v = sc(y + XX->oy);
    if (XX->ns)
        v = hmap(v);
    return (short)-v;
}

/* Kanten beginnen am schon abgebildeten Punkt (pcx/pcy): wechseln die
   Hinweise mitten im Umriss, bleibt er geschlossen */
static void line_to(long x, long y)
{
    short a = tx(x), b = ty(y);
    tt_edge(XX->pcx, XX->pcy, a, b);
    XX->pcx = a; XX->pcy = b;
    XX->cx = x; XX->cy = y;
    XX->open = 1;
}

static void cubic(long x1, long y1, long x2, long y2, long x3, long y3)
{
    short a0 = XX->pcx, b0 = XX->pcy, a1 = tx(x1), b1 = ty(y1);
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
    XX->pcx = a3; XX->pcy = b3;
    XX->cx = x3; XX->cy = y3;
    XX->open = 1;
}

static void close_sub(void)
{
    if (XX->open && (XX->pcx != XX->psx || XX->pcy != XX->psy))
        tt_edge(XX->pcx, XX->pcy, XX->psx, XX->psy);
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
    XX->pcx = XX->psx = tx(x);
    XX->pcy = XX->psy = ty(y);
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
    p = dptr(xs0, off);
    len = *(WORD FAR *)p;
    p += 2;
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
        case 1:                                 /* hstem                */
            if (XX->sp >= 2)
                hstem_add(ST(0) + XX->sby + XX->oy, ST(1), 0);
            XX->sp = 0;
            break;
        case 3:                                 /* vstem                */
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
            XX->sby = 0;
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
                XX->ns = 0; XX->hn = 0; XX->hdirty = 0;   /* Akzent: eigene */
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
                XX->sby = ST(1);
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
                if (os >= 14 && os <= 18 && XX->nm > 1) {
                    /* Multiple Master: n = r * Master Werte; r Ergebnisse
                       = Wert des ersten Masters + Summe w[j] * Abstand j */
                    WORD r = os == 18 ? 6 : os - 13, m = XX->nm, j, b;
                    if (n != r * m || n > XX->sp || r > 8)
                        return 2;
                    b = XX->sp - n;
                    for (k = 0; k < r; k++) {
                        long v = XX->st[b + k];
                        for (j = 1; j < m; j++)
                            v += (XX->st[b + r + k * (m - 1) + j - 1] * (XX->wv[j] >> 4)) >> 12;
                        XX->ps[r - 1 - k] = v;      /* pop liefert r0 zuerst */
                    }
                    XX->pp = r;
                    XX->sp = b;
                    break;
                }
                for (k = 0; k < n && XX->sp; k++)
                    if (XX->pp < 8)
                        XX->ps[XX->pp++] = POP();
                if (os == 3) {                  /* Hint-Austausch       */
                    XX->ns = 0; XX->hn = 0; XX->hdirty = 0;
                } else if (os == 1) {           /* Flex beginnen        */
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
    XX->ns = XX->hn = XX->hdirty = 0;
    XX->sby = 0;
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

/* ======================================================================
 * OpenType mit CFF-Umrissen (Compact Font Format, Type-2-Zeichenbefehle;
 * eigene Umsetzung nach Adobe TN 5176 und TN 5177). Zuordnung Zeichen ->
 * Glyphe kommt aus cmap (ttf.c), die Vorschuebe aus hmtx; hier nur die
 * Umrisse. Kopf wie Type 1 (struct t1x); globale Unterprogramme in
 * Datensegment 0, lokale in 1..3 (CID: je Font-DICT, hoechstens drei),
 * die Zeichenbefehle der Zeichen 32..255 ab Segment 4 ([Laenge][Daten],
 * Adresse in X->glyph[], Font-DICT in X->gfd[]).
 * ==================================================================== */
static WORD cfh;
static int cf_rd(DWORD pos, void FAR *p, WORD n)
{
    if (_llseek(cfh, pos, 0) != pos)
        return -1;
    return _lread(cfh, p, n) == n ? 0 : -1;
}
static DWORD cf_off(BYTE FAR *b, WORD sz)
{
    DWORD v = 0;
    while (sz--)
        v = v << 8 | *b++;
    return v;
}

/* INDEX ab pos: Zahl, Groesse der Stellen; -> Ende des INDEX, 0 = Fehler */
static DWORD idx_end(DWORD pos, BYTE FAR *wk, WORD FAR *cnt, BYTE FAR *osz)
{
    WORD n;
    if (cf_rd(pos, wk, 3))
        return 0;
    n = (WORD)wk[0] << 8 | wk[1];
    *cnt = n;
    if (!n)
        return pos + 2;
    *osz = wk[2];
    if (*osz < 1 || *osz > 4 || cf_rd(pos + 3 + (DWORD)n * *osz, wk, *osz))
        return 0;
    return pos + 3 + (DWORD)(n + 1) * *osz - 1 + cf_off(wk, *osz);
}

/* INDEX ganz in ein eigenes Datensegment (Platz slot): ab Stelle 8 die
   Tabelle (n+1 Stellen im Segment), dahinter die Daten */
static int idx_load(WORD xs, WORD slot, DWORD pos, BYTE FAR *wk, WORD FAR *cnt)
{
    WORD n, k, sg;
    BYTE osz;
    DWORD dat, len, o;
    if (!idx_end(pos, wk, &n, &osz))
        return -1;
    *cnt = n;
    if (!n)
        return 0;
    if ((DWORD)(n + 1) * osz > RBUF || cf_rd(pos + 3, wk, (n + 1) * osz))
        return -1;
    dat = 8 + 2UL * (n + 1);
    len = cf_off(wk + (DWORD)n * osz, osz) - 1;
    if (dat + len > 0xFFF0u || !(sg = seg_new(0xFFF0u)))
        return -1;                              /* (zu gross: weglassen) */
    X->dsel[slot] = sg;
    for (k = 0; k <= n; k++) {
        o = cf_off(wk + (DWORD)k * osz, osz) - 1;
        ((WORD FAR *)MKFP(sg, 8))[k] = (WORD)(dat + o);
    }
    for (o = 0; o < len; ) {                    /* Daten am Stueck      */
        WORD c = len - o > RBUF ? RBUF : (WORD)(len - o);
        if (cf_rd(pos + 3 + (DWORD)(n + 1) * osz + o, MKFP(sg, (WORD)(dat + o)), c))
            return -1;
        o += c;
    }
    return 0;
}

/* DICT: Werte der Schluessel 17 (CharStrings), 18 (Private), 19 (Subrs),
   12 6 (CharstringType), 12 30 (ROS), 12 36 (FDArray), 12 37 (FDSelect) */
static void dict(BYTE FAR *b, WORD n, long FAR *out)
{
    long op[48];
    WORD i = 0, sp = 0;
    while (i < n) {
        BYTE v = b[i];
        if (v <= 21) {
            WORD key = v;
            i++;
            if (v == 12 && i < n)
                key = 0x100 | b[i++];
            if (key == 17 && sp) out[0] = op[sp - 1];
            else if (key == 18 && sp >= 2) { out[1] = op[sp - 2]; out[2] = op[sp - 1]; }
            else if (key == 19 && sp) out[3] = op[sp - 1];
            else if (key == 0x106 && sp) out[4] = op[sp - 1];
            else if (key == 0x11E) out[5] = 1;
            else if (key == 0x124 && sp) out[6] = op[sp - 1];   /* FDArray  */
            else if (key == 0x125 && sp) out[7] = op[sp - 1];   /* FDSelect */
            sp = 0;
            continue;
        }
        if (sp >= 48)
            sp = 0;
        if (v == 28 && i + 2 < n) { op[sp++] = (short)((WORD)b[i + 1] << 8 | b[i + 2]); i += 3; }
        else if (v == 29 && i + 4 < n) { op[sp++] = (long)cf_off(b + i + 1, 4); i += 5; }
        else if (v == 30) {                     /* Realzahl: ueberlesen  */
            i++;
            while (i < n && (b[i] & 15) != 15 && (b[i] >> 4) != 15)
                i++;
            i++;
            op[sp++] = 0;
        } else if (v >= 32 && v <= 246) { op[sp++] = (long)v - 139; i++; }
        else if (v >= 247 && v <= 250 && i + 1 < n) { op[sp++] = ((long)v - 247) * 256 + b[i + 1] + 108; i += 2; }
        else if (v >= 251 && v <= 254 && i + 1 < n) { op[sp++] = -((long)v - 251) * 256 - b[i + 1] - 108; i += 2; }
        else i++;
    }
}

/* Realzahl (Nibbles) -> Wert * 1e5 */
static long creal(BYTE FAR *b, WORD FAR *pi, WORD n)
{
    long m = 0;
    short dec = 0, ex = 0, exs = 0, inex = 0, dot = 0, neg = 0, sh;
    WORD i = *pi + 1;
    for (; i < n; i++) {
        WORD h;
        for (h = 0; h < 2; h++) {
            BYTE d = h ? b[i] & 15 : b[i] >> 4;
            if (d == 15) { i++; goto fin; }
            if (d <= 9) {
                if (inex) ex = ex * 10 + d;
                else if (m < 100000000L) { m = m * 10 + d; if (dot) dec++; }
                else if (!dot) dec--;
            } else if (d == 10) dot = 1;
            else if (d == 11) inex = 1;
            else if (d == 12) { inex = 1; exs = 1; }
            else if (d == 14) neg = 1;
        }
    }
fin:
    *pi = i;
    sh = 5 - dec + (exs ? -ex : ex);
    for (; sh > 0; sh--) m *= 10;
    for (; sh < 0; sh++) m /= 10;
    return neg ? -m : m;
}

/* Blue Zones und BlueScale aus dem Private DICT von Font-DICT f (0..2) */
static void cff_blues(WORD xs, WORD f, BYTE FAR *b, WORD n)
{
    long op[48];
    WORD i = 0, sp = 0, k;
    while (i < n) {
        BYTE v = b[i];
        if (v <= 21) {
            WORD key = v;
            i++;
            if (v == 12 && i < n)
                key = 0x100 | b[i++];
            if (key == 6 || key == 7) {         /* Deltas               */
                short FAR *d = X->fbl[f] + (key == 7 ? 14 : 0);
                WORD mx = key == 7 ? 10 : 14;
                long a = 0;
                for (k = 0; k < sp && k < mx; k++) {
                    a += op[k];
                    d[k] = (short)a;
                }
                k &= ~1;
                if (key == 7) X->fnob[f] = (BYTE)k; else X->fnbl[f] = (BYTE)k;
            } else if (key == 0x109 && sp)
                X->fbsc[f] = (WORD)op[sp - 1];
            sp = 0;
            continue;
        }
        if (sp >= 48)
            sp = 0;
        if (v == 28 && i + 2 < n) { op[sp++] = (short)((WORD)b[i + 1] << 8 | b[i + 2]); i += 3; }
        else if (v == 29 && i + 4 < n) { op[sp++] = (long)cf_off(b + i + 1, 4); i += 5; }
        else if (v == 30) op[sp++] = creal(b, (WORD FAR *)&i, n);
        else if (v >= 32 && v <= 246) { op[sp++] = (long)v - 139; i++; }
        else if (v >= 247 && v <= 250 && i + 1 < n) { op[sp++] = ((long)v - 247) * 256 + b[i + 1] + 108; i += 2; }
        else if (v >= 251 && v <= 254 && i + 1 < n) { op[sp++] = -((long)v - 251) * 256 - b[i + 1] - 108; i += 2; }
        else i++;
    }
}

/* Private DICT (Groesse, Stelle) -> lokale Unterprogramme in Platz slot */
static int priv_load(WORD xs, WORD slot, DWORD cff, long psz, long poff, BYTE FAR *wk)
{
    long pv[8];
    WORD k;
    if (psz <= 0 || psz > 1024 || cf_rd(cff + poff, wk, (WORD)psz))
        return 0;                               /* ohne Private: nichts */
    for (k = 0; k < 8; k++)
        pv[k] = 0;
    dict(wk, (WORD)psz, (long FAR *)pv);
    if (slot >= 1 && slot <= 3)
        cff_blues(xs, slot - 1, wk, (WORD)psz);
    if (pv[3])
        return idx_load(xs, slot, cff + poff + pv[3], wk, &X->nl[slot]);
    return 0;
}

/* FDSelect: Font-DICT der Glyphe g (Format 0 und 3) */
static int fd_of(DWORD fs, WORD g, BYTE FAR *wk)
{
    WORD nr, k;
    if (cf_rd(fs, wk, 1))
        return -1;
    if (!wk[0])
        return cf_rd(fs + 1 + g, wk, 1) ? -1 : wk[0];
    if (wk[0] != 3 || cf_rd(fs + 1, wk, 2))
        return -1;
    nr = (WORD)wk[0] << 8 | wk[1];
    if ((DWORD)nr * 3 + 2 > RBUF || cf_rd(fs + 3, wk, nr * 3 + 2))
        return -1;
    for (k = 0; k < nr; k++) {
        WORD f = (WORD)wk[k * 3] << 8 | wk[k * 3 + 1];
        WORD l = (WORD)wk[k * 3 + 3] << 8 | wk[k * 3 + 4];     /* naechster */
        if (g >= f && g < l)
            return wk[k * 3 + 2];
    }
    return -1;
}

/* Laden: Platz 0 globale Unterprogramme, 1..3 lokale (je Font-DICT bei
   CID, sonst 1), ab 4 die Zeichenbefehle (dalloc) */
int cff_load(LPCSTR path, DWORD cff, WORD xs, const WORD FAR *gids, BYTE FAR *wk)
{
    long dv[8];
    WORD n, k, j;
    BYTE osz, nfd = 0;
    DWORD p, e, csx;
    int rc = -1;
    fmemset(MKFP(xs, 0), 0, XS_SUB);
    X->fbsc[0] = X->fbsc[1] = X->fbsc[2] = 3962;
    cfh = _lopen(path, 0);
    if (cfh == 0xFFFF)
        return -1;
    for (k = 0; k < 8; k++)
        dv[k] = 0;
    dv[4] = 2;
    if (cf_rd(cff, wk, 4))
        goto out;
    p = cff + wk[2];                            /* hdrSize              */
    if (!(p = idx_end(p, wk, &n, &osz)))        /* Name INDEX           */
        goto out;
    /* Top DICT INDEX: erster Eintrag */
    if (!(e = idx_end(p, wk, &n, &osz)) || !n)
        goto out;
    {
        DWORD a, b;
        if (cf_rd(p + 3, wk, 2 * osz))
            goto out;
        a = cf_off(wk, osz); b = cf_off(wk + osz, osz);
        if (b <= a || b - a > 1024 || cf_rd(p + 3 + 2 * osz + a - 1, wk, (WORD)(b - a)))
            goto out;
        dict(wk, (WORD)(b - a), (long FAR *)dv);
    }
    if (dv[4] != 2 || !dv[0] || (dv[5] && (!dv[6] || !dv[7])))
        goto out;                               /* nicht Typ 2 / CID ohne FD */
    if (!(p = idx_end(e, wk, &n, &osz)))        /* String INDEX         */
        goto out;
    if (idx_load(xs, 0, p, wk, &X->ng))         /* Global Subrs         */
        goto out;
    if (!dv[5] && priv_load(xs, 1, cff, dv[1], dv[2], wk))
        goto out;
    /* CharStrings: nur die gebrauchten Glyphen */
    csx = cff + dv[0];
    if (!idx_end(csx, wk, &n, &osz))
        goto out;
    X->dk = 4;
    for (k = 0; k < 224; k++) {
        WORD g = gids[k], a, cn;
        DWORD ga, gb;
        BYTE fs = 1;
        X->glyph[k] = 0;
        if (!g || g >= n)
            continue;
        if (dv[5]) {                            /* CID: Font-DICT holen  */
            int fd = fd_of(cff + dv[7], g, wk);
            if (fd < 0)
                continue;
            for (j = 0; j < nfd && X->fdn[j] != fd; j++)
                ;
            if (j == nfd) {
                long fv[8];
                WORD fc;
                BYTE fo;
                DWORD fe, fa, fb;
                if (nfd >= 3)
                    continue;                   /* mehr als 3: weglassen */
                if (!(fe = idx_end(cff + dv[6], wk, &fc, &fo)) || fd >= fc ||
                    cf_rd(cff + dv[6] + 3 + (DWORD)fd * fo, wk, 2 * fo))
                    continue;
                fa = cf_off(wk, fo); fb = cf_off(wk + fo, fo);
                if (fb <= fa || fb - fa > 512 ||
                    cf_rd(cff + dv[6] + 3 + (DWORD)(fc + 1) * fo - 1 + fa, wk, (WORD)(fb - fa)))
                    continue;
                for (j = 0; j < 8; j++)
                    fv[j] = 0;
                dict(wk, (WORD)(fb - fa), (long FAR *)fv);
                j = nfd++;
                X->fdn[j] = (BYTE)fd;
                priv_load(xs, 1 + j, cff, fv[1], fv[2], wk);
            }
            fs = (BYTE)(1 + j);
        }
        if (cf_rd(csx + 3 + (DWORD)g * osz, wk, 2 * osz))
            continue;
        ga = cf_off(wk, osz); gb = cf_off(wk + osz, osz);
        if (gb <= ga || gb - ga > 8192)
            continue;
        cn = (WORD)(gb - ga);
        if (!(a = dalloc(xs, cn + 2)))
            continue;
        if (cf_rd(csx + 3 + (DWORD)(n + 1) * osz - 1 + ga, dptr(xs, a) + 2, cn))
            continue;
        *(WORD FAR *)dptr(xs, a) = cn;
        X->glyph[k] = a;
        X->gfd[k] = fs;
    }
    rc = 0;
out:
    _lclose(cfh);
    return rc;
}

/* ---- Type-2-Zeichenbefehle ------------------------------------------- */
static WORD bias(WORD n) { return n < 1240 ? 107 : n < 33900u ? 1131 : 32768u; }

#define S2(i)   (XX->st[i])

static void rcurve(long dx1, long dy1, long dx2, long dy2, long dx3, long dy3)
{
    long x1 = XX->cx + dx1, y1 = XX->cy + dy1, x2 = x1 + dx2, y2 = y1 + dy2;
    cubic(x1, y1, x2, y2, x2 + dx3, y2 + dy3);
}

/* Stiele zaehlen, Breite (erstes Argument) wegwerfen; waagerechte merken */
static void stems(int h)
{
    if (XX->sp & 1 && !XX->wdone) {
        WORD k;
        for (k = 1; k < XX->sp; k++)
            XX->st[k - 1] = XX->st[k];
        XX->sp--;
    }
    if (h) {
        WORD k;
        long y = 0;
        for (k = 0; k + 1 < XX->sp; k += 2) {
            y += XX->st[k];
            hstem_add(y, XX->st[k + 1], XX->nstem + k / 2);
            y += XX->st[k + 1];
        }
    }
    XX->wdone = 1;
    XX->nstem += XX->sp / 2;
    XX->sp = 0;
}
static WORD base0(WORD want)                    /* Breite vorn? -> Start */
{
    WORD b = (!XX->wdone && XX->sp > want) ? 1 : 0;
    XX->wdone = 1;
    return b;
}

static int run2(WORD sg, WORD s, WORD e, WORD depth)
{
    BYTE FAR *p = (BYTE FAR *)MKFP(sg, 0);
    if (depth > 10)
        return 2;
    while (s < e) {
        BYTE v = p[s++];
        WORD i, b;
        if (v >= 32 || v == 28) {               /* Zahlen               */
            long a;
            if (v == 28) { a = (short)((WORD)p[s] << 8 | p[s + 1]) * 64L; s += 2; }
            else if (v <= 246) a = ((long)v - 139) << 6;
            else if (v <= 250) { a = (((long)v - 247) * 256 + p[s++] + 108) << 6; }
            else if (v <= 254) { a = (-((long)v - 251) * 256 - p[s++] - 108) << 6; }
            else {                              /* 16.16                */
                a = (long)cf_off(p + s, 4) >> 10;
                s += 4;
            }
            if (XX->sp < 48)
                XX->st[XX->sp++] = a;
            continue;
        }
        switch (v) {
        case 1: case 3: case 18: case 23:       /* Stiele               */
            stems(v == 1 || v == 18);
            break;
        case 19: case 20:                       /* hintmask, cntrmask   */
            stems(0);
            if (v == 19) {                      /* aktive Stiele umschalten */
                WORD k;
                for (k = 0; k < XX->ns; k++) {
                    WORD n = XX->sidx[k];
                    XX->sa[k] = (BYTE)((n >> 3) < ((XX->nstem + 7) >> 3) &&
                                       (p[s + (n >> 3)] & (0x80 >> (n & 7))) ? 1 : 0);
                }
                XX->hdirty = 1;
            }
            s += (XX->nstem + 7) >> 3;
            break;
        case 21:                                /* rmoveto              */
            b = base0(2);
            move_to(XX->cx + S2(b), XX->cy + S2(b + 1));
            XX->sp = 0;
            break;
        case 22:                                /* hmoveto              */
            b = base0(1);
            move_to(XX->cx + S2(b), XX->cy);
            XX->sp = 0;
            break;
        case 4:                                 /* vmoveto              */
            b = base0(1);
            move_to(XX->cx, XX->cy + S2(b));
            XX->sp = 0;
            break;
        case 5:                                 /* rlineto              */
            for (i = 0; i + 1 < XX->sp; i += 2)
                line_to(XX->cx + S2(i), XX->cy + S2(i + 1));
            XX->sp = 0;
            break;
        case 6: case 7:                         /* hlineto, vlineto     */
            for (i = 0; i < XX->sp; i++) {
                if ((i & 1) == (v == 7))
                    line_to(XX->cx + S2(i), XX->cy);
                else
                    line_to(XX->cx, XX->cy + S2(i));
            }
            XX->sp = 0;
            break;
        case 8:                                 /* rrcurveto            */
            for (i = 0; i + 5 < XX->sp; i += 6)
                rcurve(S2(i), S2(i + 1), S2(i + 2), S2(i + 3), S2(i + 4), S2(i + 5));
            XX->sp = 0;
            break;
        case 24:                                /* rcurveline           */
            for (i = 0; i + 7 < XX->sp; i += 6)
                rcurve(S2(i), S2(i + 1), S2(i + 2), S2(i + 3), S2(i + 4), S2(i + 5));
            if (i + 1 < XX->sp)
                line_to(XX->cx + S2(i), XX->cy + S2(i + 1));
            XX->sp = 0;
            break;
        case 25:                                /* rlinecurve           */
            for (i = 0; i + 7 < XX->sp; i += 2)
                line_to(XX->cx + S2(i), XX->cy + S2(i + 1));
            if (i + 5 < XX->sp)
                rcurve(S2(i), S2(i + 1), S2(i + 2), S2(i + 3), S2(i + 4), S2(i + 5));
            XX->sp = 0;
            break;
        case 26:                                /* vvcurveto            */
            i = 0;
            {
                long dx1 = 0;
                if (XX->sp & 1) dx1 = S2(i++);
                for (; i + 3 < XX->sp; i += 4) {
                    rcurve(dx1, S2(i), S2(i + 1), S2(i + 2), 0, S2(i + 3));
                    dx1 = 0;
                }
            }
            XX->sp = 0;
            break;
        case 27:                                /* hhcurveto            */
            i = 0;
            {
                long dy1 = 0;
                if (XX->sp & 1) dy1 = S2(i++);
                for (; i + 3 < XX->sp; i += 4) {
                    rcurve(S2(i), dy1, S2(i + 1), S2(i + 2), S2(i + 3), 0);
                    dy1 = 0;
                }
            }
            XX->sp = 0;
            break;
        case 30: case 31: {                     /* vhcurveto, hvcurveto */
            WORD h = v == 31;
            for (i = 0; i + 3 < XX->sp; i += 4) {
                long last = (i + 5 == XX->sp) ? S2(i + 4) : 0;
                if (h)
                    rcurve(S2(i), 0, S2(i + 1), S2(i + 2), last, S2(i + 3));
                else
                    rcurve(0, S2(i), S2(i + 1), S2(i + 2), S2(i + 3), last);
                h = !h;
            }
            XX->sp = 0;
            break;
        }
        case 10: case 29: {                     /* callsubr, callgsubr  */
            WORD sl = v == 10 ? XX->cfd : 0, n = v == 10 ? XX->nl[XX->cfd] : XX->ng;
            WORD su = XX->dsel[sl];
            long k = (XX->sp ? (XX->st[--XX->sp] >> 6) : 0) + bias(n);
            WORD FAR *t = (WORD FAR *)MKFP(su, 8);
            if (!su || k < 0 || k >= (long)n)
                return 2;
            if (run2(su, t[(WORD)k], t[(WORD)k + 1], depth + 1) == 2)
                return 2;
            break;
        }
        case 11:                                /* return               */
            return 1;
        case 14:                                /* endchar              */
            close_sub();
            return 2;
        case 12:
            if (s >= e)
                return 2;
            v = p[s++];
            switch (v) {
            case 35:                            /* flex                 */
                if (XX->sp >= 12) {
                    rcurve(S2(0), S2(1), S2(2), S2(3), S2(4), S2(5));
                    rcurve(S2(6), S2(7), S2(8), S2(9), S2(10), S2(11));
                }
                break;
            case 34:                            /* hflex                */
                if (XX->sp >= 7) {
                    rcurve(S2(0), 0, S2(1), S2(2), S2(3), 0);
                    rcurve(S2(4), 0, S2(5), -S2(2), S2(6), 0);
                }
                break;
            case 36:                            /* hflex1               */
                if (XX->sp >= 9) {
                    rcurve(S2(0), S2(1), S2(2), S2(3), S2(4), 0);
                    rcurve(S2(5), 0, S2(6), S2(7), S2(8), -(S2(1) + S2(3) + S2(7)));
                }
                break;
            case 37:                            /* flex1                */
                if (XX->sp >= 11) {
                    long dx = S2(0) + S2(2) + S2(4) + S2(6) + S2(8);
                    long dy = S2(1) + S2(3) + S2(5) + S2(7) + S2(9);
                    long ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
                    rcurve(S2(0), S2(1), S2(2), S2(3), S2(4), S2(5));
                    if (ax > ay)
                        rcurve(S2(6), S2(7), S2(8), S2(9), S2(10), -dy);
                    else
                        rcurve(S2(6), S2(7), S2(8), S2(9), -dx, S2(10));
                }
                break;
            case 9:                             /* abs                  */
                if (XX->sp && S2(XX->sp - 1) < 0) S2(XX->sp - 1) = -S2(XX->sp - 1);
                continue;
            case 10:                            /* add                  */
                if (XX->sp >= 2) { XX->sp--; S2(XX->sp - 1) += S2(XX->sp); }
                continue;
            case 11:                            /* sub                  */
                if (XX->sp >= 2) { XX->sp--; S2(XX->sp - 1) -= S2(XX->sp); }
                continue;
            case 12:                            /* div                  */
                if (XX->sp >= 2) {
                    XX->sp--;
                    S2(XX->sp - 1) = S2(XX->sp) ? S2(XX->sp - 1) * 64 / S2(XX->sp) : 0;
                }
                continue;
            case 14:                            /* neg                  */
                if (XX->sp) S2(XX->sp - 1) = -S2(XX->sp - 1);
                continue;
            case 18:                            /* drop                 */
                if (XX->sp) XX->sp--;
                continue;
            case 27:                            /* dup                  */
                if (XX->sp && XX->sp < 48) { S2(XX->sp) = S2(XX->sp - 1); XX->sp++; }
                continue;
            case 28:                            /* exch                 */
                if (XX->sp >= 2) {
                    long t = S2(XX->sp - 1);
                    S2(XX->sp - 1) = S2(XX->sp - 2); S2(XX->sp - 2) = t;
                }
                continue;
            default:
                break;
            }
            XX->sp = 0;
            break;
        default:
            XX->sp = 0;
            break;
        }
    }
    return 0;
}

/* Umriss des Zeichens c (32..255) als Kanten */
void cff_glyph(WORD xs, WORD c, WORD ppem, WORD upem)
{
    WORD off;
    xs0 = xs; ppm = ppem; upm = upem ? upem : 1000;
    XX->sp = 0; XX->nstem = 0; XX->wdone = 0;
    XX->ns = XX->hn = XX->hdirty = 0;
    XX->cx = XX->cy = XX->sx = XX->sy = 0;
    XX->ox = XX->oy = 0;
    XX->open = XX->flex = 0;
    off = c < 224 ? XX->glyph[c] : 0;
    if (off) {
        BYTE FAR *d = dptr(xs, off);
        WORD o = (off & 0x1FFF) << 3;
        XX->cfd = XX->gfd[c];
        if (XX->cfd >= 1 && XX->cfd <= 3) {     /* Blue Zones des Font-DICT */
            WORD f = XX->cfd - 1, k;
            for (k = 0; k < 24; k++)
                XX->bl[k] = XX->fbl[f][k];
            XX->nbl = XX->fnbl[f]; XX->nob = XX->fnob[f]; XX->bsc = XX->fbsc[f];
        }
        run2(XX->dsel[off >> 13], o + 2, o + 2 + *(WORD FAR *)d, 0);
    }
    close_sub();
}

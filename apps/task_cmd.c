/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CMD.EXE - Befehlsinterpreter fuer AT-DOS (bis 6.0: COMMAND.EXE; umbenannt
 * wie bei OS/2 und NT, damit er nicht mit COMMAND.COM der DOS-Box
 * verwechselt wird)
 *
 * Nachfolger von COMMAND.COM fuer den Protected Mode: spricht das System
 * nur ueber die FAPI an. Interne Befehle: DIR, CD, Laufwerk:, TYPE, COPY,
 * DEL, MD, RD, REN, CLS, VER, ECHO, START, DOSKEY, HILFE, EXIT. Zeilen-
 * editor und Befehlsspeicher wie DOSKEY sind eingebaut. Alles andere wird
 * als Programm gestartet. COPY und DEL verstehen * und ? wie MS-DOS.
 *
 * CMD.EXE /P  -  permanent, EXIT ist dann gesperrt (erste Sitzung).
 */
#include <i86.h>
#include "fapi.h"
#ifdef FAPI32                           /* 7.x: dieselbe Quelle (kernel7/) */
#include "atver.h"
#define CPU_TXT "ab 80486, 32 Bit"
#else
#include "../build/version.h"
#define CPU_TXT "80386, 16-Bit Protected Mode"
#define FAPI_ERR_NOFS FAPI_ERR_NOTREADY /* kennt nur die 7.x */
#endif
#include "country.h"
#include "polcli.h"
#include "pif.h"
#include "mnt.h"
#include "../include/fx.h"
#include "../include/guiproto.h"

#define LINE 126                        /* wie MS-DOS 127 mit Nullbyte */
#define CMDLEN 256

static char line[LINE + 1];
static char buf[256];
static int  permanent;
static unsigned char dis_cmd;           /* Richtlinie DisableCMD (1/2)    */
#define POL_SYS "HKCU\\Software\\Policies\\Microsoft\\Windows\\System"
static const char dis_txt[] =
    "Die Eingabeaufforderung wurde vom Administrator deaktiviert.\n";
static unsigned errorlevel;             /* Rueckgabewert des letzten Programms */
static unsigned char exit_n;          /* EXIT n: Wert an den Aufrufer */
static int  break_on, verify_on, keys_on = 1, ctty; /* BREAK, VERIFY, KEYS, CTTY */
static int  ran_prog;                   /* letzte Zeile startete ein Programm */

/* ---- Hilfen ------------------------------------------------------------ */
static void putc(char c)
{
    static char b;
    b = c;
    DosWrite(STDOUT, &b, 1);
}

/* Fehlermeldungen auf STDERR (2>NUL), alles andere auf STDOUT */
static void eputs(const char *t)
{
    unsigned n = 0;
    while (t[n])
        n++;
    DosWrite(STDERR, t, n);
}

static char up(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

static int same(const char *a, const char *b)       /* b in Grossbuchstaben */
{
    while (*b)
        if (up(*a++) != *b++)
            return 0;
    return *a == 0 || *a == ' ';
}

static char *skip(char *p)
{
    while (*p == ' ')
        p++;
    return p;
}

/* "..." haelt lange Namen mit Leerzeichen zusammen */
static char *next_word(char *p)
{
    int q = 0;
    while (*p && (q || *p != ' ')) {
        if (*p == '"')
            q = !q;
        p++;
    }
    return skip(p);
}

/* Ziffern d[0..n-1] rechtsbuendig in w Zeichen, mit Tausenderpunkten */
static void put_dig(const char *d, int n, int w, int dots)
{
    char o[28];
    int i, k = 0;
    for (i = 0; i < n; i++) {
        o[k++] = d[i];
        if (dots && (n - i - 1) % 3 == 0 && i != n - 1)
            o[k++] = ctry.th;               /* Tausender nach COUNTRY=  */
    }
    o[k] = 0;
    for (i = k; i < w; i++)
        putc(' ');
    puts(o);
}

/* Zahl rechtsbuendig in w Zeichen ausgeben, mit oder ohne Tausenderpunkte */
static void put_numx(unsigned long v, int w, int dots)
{
    static const unsigned long pw[10] = {
        1000000000UL, 100000000UL, 10000000UL, 1000000UL, 100000UL,
        10000UL, 1000UL, 100UL, 10UL, 1UL
    };
    char d[10];
    int i, n = 0, started = 0;

    for (i = 0; i < 10; i++) {               /* ohne Langdivision    */
        char c = '0';
        while (v >= pw[i]) {
            v -= pw[i];
            c++;
        }
        if (c != '0' || started || i == 9) {
            d[n++] = c;
            started = 1;
        }
    }
    put_dig(d, n, w, dots);
}

/* dasselbe mit 64 Bit: Dateien ueber 4 GB */
static void put_num2(unsigned long hi, unsigned long lo, int w)
{
    char d[20], c;
    int i, b;
    if (!hi) {
        put_numx(lo, w, 1);
        return;
    }
    for (i = 0; i < 20; i++)
        d[i] = 0;
    for (b = 0; b < 64; b++) {              /* d = d * 2 + oberstes Bit */
        c = (char)((hi & 0x80000000UL) != 0);
        hi = hi << 1 | (lo >> 31);
        lo <<= 1;
        for (i = 19; i >= 0; i--) {
            d[i] = (char)(d[i] * 2 + c);
            c = (char)(d[i] > 9);
            if (c)
                d[i] -= 10;
        }
    }
    for (i = 0; !d[i]; i++)
        ;
    for (b = i; b < 20; b++)
        d[b] += '0';
    put_dig(d + i, 20 - i, w, 1);
}

#define put_num(v, w) put_numx((v), (w), 1)

static void put2(unsigned v)
{
    putc((char)('0' + v / 10 % 10));
    putc((char)('0' + v % 10));
}

/* ---- Eingabezeile ------------------------------------------------------
   Eingebaut wie DOSKEY: Pfeil auf/ab blaettert in den letzten Befehlen,
   Pfeil links/rechts, Pos1, Ende, Entf, Einfg (Einfuegen/Ueberschreiben),
   Esc loescht die Zeile, F3 holt den Rest des letzten Befehls. Steht schon
   Text da, holt Pfeil auf nur Befehle, die so anfangen (wie 4DOS); Bild auf
   zeigt sie als Liste. Der Cursor wird nur mit \b
   bewegt - die Zeile bleibt deshalb in einer Bildschirmzeile. */
#define NCAND 64                        /* Tab-Ergaenzung, siehe unten     */
#define CANDLEN 64                      /* laengere Namen ergaenzt Tab nicht */
#define HISTSZ 8192                     /* Verlauf: "BEFEHL\0"..., alt vorn */
#define HNONE 0xFFFF
static unsigned x_sel;                  /* Verlauf, dahinter Tab-Liste (die
                                           DGROUP ist voll)                */
static unsigned hist_len;
static char     hb[LINE + 1];           /* ein Befehl daraus               */
static int      overwrite;              /* Einfg: Ueberschreiben (je Zeile) */

static char     ob[3 * LINE + 8];       /* Ausgabe sammeln: ein DosWrite   */
static unsigned on;

static void oc(char c)
{
    if (on == sizeof(ob)) {             /* zwei lange Zeilen: set_line   */
        DosWrite(STDOUT, ob, on);
        on = 0;
    }
    ob[on++] = c;
}

static void oflush(void)
{
    if (on)
        DosWrite(STDOUT, ob, on);
    on = 0;
}

/* erst an der Eingabe, nicht fuer CMD /C */
static void x_init(void)
{
    if (!x_sel) {
        x_sel = DosAllocSeg(HISTSZ + NCAND * CANDLEN);
        if (FAPI_FAILED(x_sel))
            x_sel = 0;
    }
}

/* Befehl vor bzw. hinter o; hist_len = Eingabezeile, HNONE = keiner */
static unsigned hprev(unsigned o)
{
    char __far *h = MK_FP(x_sel, 0);
    if (!o)
        return HNONE;
    for (o--; o && h[o - 1]; o--)
        ;
    return o;
}

static unsigned hnext(unsigned o)
{
    char __far *h = MK_FP(x_sel, 0);
    while (h[o])
        o++;
    return o + 1;
}

static char *hist_get(unsigned o)
{
    char __far *h = MK_FP(x_sel, o);
    unsigned k;
    for (k = 0; k < LINE && h[k]; k++)
        hb[k] = h[k];
    hb[k] = 0;
    return hb;
}

/* naechster Befehl ab o (dir 1 = juenger), der mit p beginnt */
static unsigned hfind(unsigned o, const char *p, int dir)
{
    char __far *h = MK_FP(x_sel, 0);
    unsigned i;
    for (;;) {
        if (dir) {
            if (o >= hist_len || (o = hnext(o)) >= hist_len)
                return HNONE;
        } else if ((o = hprev(o)) == HNONE)
            return HNONE;
        for (i = 0; p[i] && up(h[o + i]) == up(p[i]); i++)
            ;
        if (!p[i])
            return o;
    }
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

static void hist_add(const char *l, unsigned n)
{
    char __far *h = MK_FP(x_sel, 0);
    unsigned k, o;
    if (n == 0 || !x_sel)
        return;
    if (hist_len && streq(hist_get(hprev(hist_len)), l))
        return;                         /* gleiche Zeile nicht doppelt  */
    if (hist_len + n + 1 > HISTSZ) {    /* aelteste weg                 */
        for (o = 0; hist_len - o + n + 1 > HISTSZ; )
            o = hnext(o);
        for (k = o; k < hist_len; k++)
            h[k - o] = h[k];
        hist_len -= o;
    }
    for (k = 0; k <= n; k++)
        h[hist_len++] = l[k];
}

/* die letzten n Befehle (0 = alle) ohne diesen Aufruf selbst */
static void hist_show(unsigned n)
{
    unsigned o = hist_len, e, i;
    if (!o)
        return;
    e = o = hprev(o);
    for (i = 0; o && (!n || i < n); i++)
        o = hprev(o);
    for (; o < e; o = hnext(o)) {
        puts(hist_get(o));
        puts("\n");
    }
}

/* ab pos neu ausgeben, extra alte Zeichen loeschen, Cursor nach pos */
static void redraw(unsigned pos, unsigned n, unsigned extra)
{
    unsigned i;
    for (i = pos; i < n; i++)
        oc(line[i]);
    for (i = 0; i < extra; i++)
        oc(' ');
    for (i = pos; i < n + extra; i++)
        oc('\b');
}

/* ganze Zeile ersetzen; Cursor ans Ende */
static unsigned set_line(const char *src, unsigned *pos, unsigned n)
{
    unsigned k, old = n;
    for (k = 0; k < *pos; k++)
        oc('\b');
    for (k = 0; src[k] && k < LINE; k++)
        line[k] = src[k];
    n = k;
    redraw(0, n, old > n ? old - n : 0);
    for (k = 0; k < n; k++)
        oc(line[k]);
    *pos = n;
    return n;
}

/* ---- Vervollstaendigen mit Tab (wie bash) ------------------------------
   Das Wort vor dem Cursor wird ergaenzt: erstes Wort aus internen Befehlen
   und Programmen (.COM/.EXE/.CMD/.BAT) im aktuellen Verzeichnis und im PATH,
   sonst aus Dateien und Verzeichnissen. Eindeutig: ganz einsetzen
   (Verzeichnis mit "\", Datei mit Leerzeichen); mehrdeutig: gemeinsamen
   Anfang einsetzen, zweites Tab listet die Moeglichkeiten. */
static unsigned ncand;
static unsigned char cand_dir[NCAND];
#define CAND(i) ((char __far *)MK_FP(x_sel, HISTSZ + (i) * CANDLEN))
static const char *const builtin[] = {
    "ALIAS", "BEEP", "BREAK", "CALL", "CD", "CDD", "CHCP", "CHDIR", "CLS", "COPY",
    "CTTY", "DATE", "DEL", "DETACH", "DIR", "DIRS", "DOSKEY", "ECHO", "ENDLOCAL",
    "ERASE", "EXEC", "EXIT", "FOR", "GOTO", "HILFE", "HISTORY", "IF", "KEYS", "LH",
    "LOADHIGH", "MD", "MKDIR", "PATH", "PAUSE", "POPD", "POWEROFF", "PROMPT",
    "PUSHD", "RD", "REBOOT", "REM", "REN", "RENAME", "RMDIR", "SET", "SETLOCAL",
    "SHIFT", "SHUTDOWN", "START", "TIME", "TITLE", "TRUENAME", "TYPE", "VER",
    "VERIFY", "VOL", "WHICH", 0
};

static void show_prompt(void);
static unsigned slen(const char *s);

static int pfx(const char *name, const char *p, unsigned pl)
{
    unsigned i;
    for (i = 0; i < pl; i++)
        if (up(name[i]) != up(p[i]))
            return 0;
    return 1;
}

static void add_cand(const char *name, int dir)
{
    char __far *c;
    unsigned i, k;
    if (slen(name) >= CANDLEN || !x_sel)
        return;
    for (i = 0; i < ncand; i++) {       /* doppelt (PATH)?               */
        for (c = CAND(i), k = 0; name[k] && up(name[k]) == up(c[k]); k++)
            ;
        if (!name[k] && !c[k])
            return;
    }
    if (ncand < NCAND) {
        for (c = CAND(ncand), i = 0; (c[i] = name[i]) != 0; i++)
            ;
        cand_dir[ncand++] = (unsigned char)dir;
    }
}

/* Eintraege von dir (0 = aktuelles), die mit p beginnen; progs: nur
   Programme, Endung weg */
static void scan_dir(const char *dir, const char *p, unsigned pl, int progs)
{
    static struct fapi_dirent e;
    static char nm[CANDLEN];
    unsigned n, k;

    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dir)); n++) {
        if ((e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2]))) || (e.attr & 0x0E) || !pfx(e.name, p, pl))
            continue;
        if (progs) {
            if (e.attr & 0x10)
                continue;
            for (k = 0; e.name[k] && e.name[k] != '.' && k < CANDLEN - 1; k++)
                nm[k] = e.name[k];
            nm[k] = 0;
            if (!same(e.name + k, ".COM") && !same(e.name + k, ".EXE") &&
                !same(e.name + k, ".CMD") && !same(e.name + k, ".BAT"))
                continue;
            add_cand(nm, 0);
        } else
            add_cand(e.name, (e.attr & 0x10) != 0);
    }
}

static void collect(char *w, unsigned wl, int first, unsigned *plen)
{
    static char dir[FAPI_PATHLEN], pv[256];
    unsigned i, k, d = 0;

    ncand = 0;
    for (i = 0; i < wl; i++)            /* Verzeichnisteil abtrennen     */
        if (w[i] == '\\' || w[i] == ':')
            d = i + 1;
    *plen = wl - d;
    if (first && d == 0) {
        for (i = 0; builtin[i]; i++)
            if (pfx(builtin[i], w, wl))
                add_cand(builtin[i], 0);
        scan_dir(0, w, wl, 1);
        if (!FAPI_FAILED(DosGetEnv("PATH", pv, sizeof(pv))))
            for (i = 0; pv[i]; ) {
                for (k = 0; pv[i] && pv[i] != ';' && k < sizeof(dir) - 1; )
                    dir[k++] = pv[i++];
                dir[k] = 0;
                if (pv[i])
                    i++;
                if (k)
                    scan_dir(dir, w, wl, 1);
            }
        return;
    }
    for (i = 0; i < d && i < sizeof(dir) - 2; i++)
        dir[i] = w[i];
    if (d && dir[d - 1] == '\\' && d > 1 && dir[d - 2] != ':')
        d--;                            /* "\DOS\" -> "\DOS", "\" bleibt */
    dir[d] = 0;
    scan_dir(d ? dir : 0, w + (wl - *plen), *plen, 0);
}

/* line[ws..*pos) durch s ersetzen, Cursor dahinter; 0 = zu lang */
static int put_word(unsigned ws, const char *s, unsigned *n, unsigned *pos)
{
    unsigned k, sl = slen(s), old = *pos - ws, nn;
    if (*n - old + sl > LINE) {
        oc('\a');
        return 0;
    }
    for (k = ws; k < *pos; k++)
        oc('\b');
    if (sl > old)
        for (k = *n; k > *pos; k--)
            line[k - 1 + sl - old] = line[k - 1];
    else
        for (k = *pos; k < *n; k++)
            line[k - old + sl] = line[k];
    for (k = 0; k < sl; k++)
        line[ws + k] = s[k];
    nn = *n - old + sl;
    redraw(ws, nn, old > sl ? old - sl : 0);
    for (k = 0; k < sl; k++)
        oc(line[ws + k]);
    *n = nn;
    *pos = ws + sl;
    return 1;
}

/* Tab gedrueckt; again: direkt davor schon Tab ohne Fortschritt.
   Namen mit Leerzeichen kommen wie bei bash gequotet ins Wort: es
   beginnt dann mit '"', eine eindeutige Datei schliesst mit '"' ab,
   ein Verzeichnis bleibt offen (Tab danach ergaenzt darin weiter). */
static int complete(unsigned *n, unsigned *pos, int again)
{
    static char w[LINE + 1], nw[LINE + 1];
    unsigned ws = 0, pl, i, k, common, wl = 0, d;
    char __far *c0 = CAND(0);
    int first = 1, inq = 0, q = 0;

    for (i = 0; i < *pos; i++)          /* Wortanfang: Leerzeichen ausser-
                                           halb von Anfuehrungszeichen   */
        if (line[i] == '"')
            inq = !inq;
        else if (line[i] == ' ' && !inq)
            ws = i + 1;
    for (i = 0; i < ws; i++)
        if (line[i] != ' ')
            first = 0;                  /* es gibt ein Wort davor        */
    for (i = ws; i < *pos; i++)
        if (line[i] == '"')
            q = 1;
        else
            w[wl++] = line[i];
    w[wl] = 0;
    collect(w, wl, first, &pl);
    if (!ncand || wl - pl > LINE - 4) {
        oc('\a');
        return 0;
    }
    common = CANDLEN;                   /* gemeinsamer Anfang            */
    for (i = 1; i < ncand; i++) {
        char __far *c = CAND(i);
        for (k = 0; k < common && c0[k] && up(c0[k]) == up(c[k]); k++)
            ;
        common = k;
    }
    if (ncand == 1)
        for (common = 0; c0[common]; common++)
            ;
    if (common < pl)
        common = pl;
    d = wl - pl;                        /* Verzeichnisteil, wie getippt  */
    for (i = 0; i < common; i++)
        if (c0[i] == ' ')
            q = 1;
    for (i = 0; i < d; i++)
        if (w[i] == ' ')
            q = 1;
    k = 0;                              /* Wort neu: Getipptes in der
                                           Schreibweise des Treffers     */
    if (q)
        nw[k++] = '"';
    for (i = 0; i < d; i++)
        nw[k++] = w[i];
    for (i = 0; i < common && k < LINE - 2; i++)
        nw[k++] = c0[i];
    if (ncand == 1) {
        if (cand_dir[0])
            nw[k++] = '\\';
        else {
            if (q)
                nw[k++] = '"';
            nw[k++] = ' ';
        }
    }
    nw[k] = 0;
    if (!put_word(ws, nw, n, pos))
        return 0;
    if (common > pl || ncand == 1)
        return 1;
    if (!again) {
        oc('\a');
        return 0;
    }
    oc('\n');                           /* Moeglichkeiten zeigen         */
    oflush();
    for (i = 0; i < ncand; i++) {
        static char cn[CANDLEN];
        for (k = 0; (cn[k] = CAND(i)[k]) != 0; k++)
            ;
        puts(cn);
        if (cand_dir[i]) {
            putc('\\');
            k++;
        }
        do
            putc(' ');
        while (++k < 15);
        if (i % 5 == 4 || i == ncand - 1)
            puts("\n");
    }
    show_prompt();
    for (k = 0; k < *n; k++)
        oc(line[k]);
    for (k = *pos; k < *n; k++)
        oc('\b');
    return 0;
}

/* Strg+D in leerer Zeile (wie unter Linux): EXIT zeigen und melden */
static int line_eof(void)
{
    puts("EXIT\n");
    return 0;
}

/* CTTY: Zeile ueber die Standardeingabe (z. B. COM1), mit Echo */
static int read_line_tty(void)
{
    unsigned n = 0;
    char c;
    for (;;) {
        if (DosRead(STDIN, &c, 1) != 1) {
            if (!n)
                continue;
            break;
        }
        if (c == '\r' || c == '\n')
            break;
        if (c == 4 && !n)
            return line_eof();
        if ((c == 8 || c == 127) && n) {
            n--;
            puts("\b \b");
        } else if ((unsigned char)c >= ' ' && n < LINE) {
            line[n++] = c;
            putc(c);
        }
    }
    line[n] = 0;
    puts("\r\n");
    return 1;
}

static int bdepth, echo_on;
static volatile int break_req;
static void on_break(unsigned sig);

/* Bild auf: Verlauf als Liste ueber den ganzen Schirm (die Sitzung bekommt
   ihren Inhalt danach zurueck); nur Befehle, die mit p beginnen */
#define PICK_REV 0x70
static unsigned hist_pick(const char *p)
{
    static char r[81];
    unsigned cur, top, o, t, k, y, rows, sc;
    char c, *h;

    if (!x_sel || (cur = hfind(hist_len, p, 0)) == HNONE) {
        oc('\a');
        return HNONE;
    }
    oflush();
    rows = VioSetMode(1) - 2;           /* ohne Kopf- und Fusszeile      */
    top = cur;
    for (;;) {
        if (cur < top)
            top = cur;
        for (o = top, k = 1; o != cur; k++)     /* cur sichtbar halten   */
            o = hfind(o, p, 1);
        for (; k > rows; k--)
            top = hfind(top, p, 1);
        while (k < rows && (t = hfind(top, p, 0)) != HNONE &&
               hfind(cur, p, 1) == HNONE) {     /* unten aufgefuellt     */
            top = t;
            k++;
        }
        for (y = 0, o = top; y < rows + 2; y++) {
            h = y == 0 ? " Letzte Befehle" :
                y == rows + 1 ? " Enter: in die Eingabezeile   Esc: zur\x81" "ck" :
                o == HNONE ? "" : hist_get(o);
            for (k = 0; k < 80; k++)
                r[k] = ' ';
            for (k = 0; h[k] && k < 79; k++)
                r[k + (y > 0 && y <= rows)] = h[k];
            VioWrtStrAtt(y, 0, r, y == 0 || y == rows + 1 ||
                         (o == cur && y <= rows) ? PICK_REV : 0x07);
            if (y && y <= rows && o != HNONE)
                o = hfind(o, p, 1);
        }
        VioSetCurPos(rows + 1, 79);
        k = KbdCharIn();
        c = (char)k;
        sc = k >> 8;
        if (break_req || c == 27) {
            break_req = 0;
            cur = HNONE;
            break;
        }
        if (c == 13)
            break;
        if (!(KEY_EXT((unsigned char)c, sc)))
            continue;
        t = sc == 0x48 || sc == 0x49 || sc == 0x47 ? 0 : 1;     /* Richtung */
        if (sc != 0x48 && sc != 0x50 && sc != 0x49 && sc != 0x51 && sc != 0x47 && sc != 0x4F)
            continue;
        k = sc == 0x48 || sc == 0x50 ? 1 : sc == 0x49 || sc == 0x51 ? rows - 1 : HNONE;
        for (; k && (o = hfind(cur, p, t)) != HNONE; k--)
            cur = o;
    }
    VioSetMode(0);
    return cur;
}

/* Eingabezeile nach line[]; 0 = Strg+D in leerer Zeile */
static int read_line(void)
{
    static char hpre[LINE + 1];         /* Getipptes, das Pfeil auf sucht */
    unsigned n = 0, pos = 0, k, key, br;
    unsigned char c, sc;
    int tabbed = 0, top = !bdepth;

    if (ctty)
        return read_line_tty();
    overwrite = 0;
    x_init();
    br = hist_len;                      /* Platz im Verlauf              */
    if (top) {                          /* Strg+C bricht die Zeile ab    */
        break_req = 0;                  /* (wie COMMAND.COM), statt dass */
        DosSetSigHandler(on_break, SIG_BREAK);  /* der Kernel CMD beendet */
    }
    for (;;) {
        oflush();
        key = KbdCharIn();
        if (break_req) {                /* ^C: Zeile verwerfen, neu      */
            break_req = 0;
            while (pos < n)
                oc(line[pos++]);
            oc('^');
            oc('C');
            oc('\n');
            oflush();
            n = pos = 0;
            br = hist_len;
            tabbed = 0;
            overwrite = 0;
            if (echo_on)
                show_prompt();
            continue;
        }
        c = (unsigned char)key;
        sc = (unsigned char)(key >> 8);
        if (c != 9)
            tabbed = 0;
        if (c == 13) {
            break;
        } else if (c == 4) {                /* Strg+D: nur leere Zeile */
            if (n)
                continue;
            if (top)
                F2(FAPI_SETSIGHANDLER, 0, 0);
            return line_eof();
        } else if KEY_EXT(c, sc) {   /* Sondertasten         */
            switch (sc) {
            case 0x4B:                      /* links                */
                if (pos) {
                    pos--;
                    oc('\b');
                }
                break;
            case 0x4D:                      /* rechts               */
                if (pos < n)
                    oc(line[pos++]);
                break;
            case 0x47:                      /* Pos1                 */
                while (pos) {
                    pos--;
                    oc('\b');
                }
                break;
            case 0x4F:                      /* Ende                 */
                while (pos < n)
                    oc(line[pos++]);
                break;
            case 0x53:                      /* Entf                 */
                br = hist_len;
                if (pos < n) {
                    for (k = pos; k + 1 < n; k++)
                        line[k] = line[k + 1];
                    n--;
                    redraw(pos, n, 1);
                }
                break;
            case 0x52:                      /* Einfg                */
                overwrite = !overwrite;
                break;
            case 0x48:                      /* auf: aelterer Befehl */
                if (!keys_on)
                    break;
                line[n] = 0;
                if (br == hist_len)
                    for (k = 0; k <= n; k++)
                        hpre[k] = line[k];
                for (k = br; (k = hfind(k, hpre, 0)) != HNONE; )
                    if (!streq(hist_get(k), line)) {
                        br = k;
                        n = set_line(hb, &pos, n);
                        break;
                    }
                if (k == HNONE && *hpre)
                    oc('\a');
                break;
            case 0x50:                      /* ab: neuerer Befehl   */
                if (br == hist_len)
                    break;
                line[n] = 0;
                for (k = br; (k = hfind(k, hpre, 1)) != HNONE; )
                    if (!streq(hist_get(k), line))
                        break;
                br = k == HNONE ? hist_len : k;
                n = set_line(k == HNONE ? hpre : hb, &pos, n);
                break;
            case 0x49:                      /* Bild auf/ab: Liste   */
            case 0x51:
                line[n] = 0;
                if ((k = hist_pick(line)) != HNONE) {
                    n = set_line(hist_get(k), &pos, n);
                    br = hist_len;
                }
                break;
            case 0x3D:                      /* F3: Rest des letzten */
                if (hist_len) {
                    char *l = hist_get(hprev(hist_len));
                    br = hist_len;
                    for (k = 0; l[k] && k < n; k++)
                        ;
                    while (l[k] && n < LINE) {
                        line[n++] = l[k++];
                        oc(line[n - 1]);
                    }
                    pos = n;
                }
                break;
            }
        } else if (c == 9) {                /* Tab: vervollstaendigen */
            br = hist_len;
            tabbed = complete(&n, &pos, tabbed) ? 0 : 1;
            continue;
        } else if (c == 8) {                /* Rueckschritt         */
            br = hist_len;
            if (pos) {
                pos--;
                oc('\b');
                for (k = pos; k + 1 < n; k++)
                    line[k] = line[k + 1];
                n--;
                redraw(pos, n, 1);
            }
        } else if (c == 27) {               /* Esc: Zeile leeren    */
            br = hist_len;
            n = set_line("", &pos, n);
        } else if (c >= 32) {
            br = hist_len;
            if (overwrite && pos < n) {
                line[pos++] = (char)c;
                oc((char)c);
            } else if (n < LINE) {
                for (k = n; k > pos; k--)
                    line[k] = line[k - 1];
                line[pos] = (char)c;
                n++;
                redraw(pos, n, 0);
                oc(line[pos++]);
            }
        }
    }
    oc('\n');
    oflush();
    if (top)
        F2(FAPI_SETSIGHANDLER, 0, 0);
    line[n] = 0;
    hist_add(line, n);
    return 1;
}

/* ein Wort aus der Eingabe als eigene Zeichenkette */
static char *word(char *p, char *out, int max)
{
    int i = 0, q = 0;
    while (*p && (q || *p != ' ')) {
        if (*p == '"')
            q = !q;
        else if (i < max - 1)
            out[i++] = *p;
        p++;
    }
    out[i] = 0;
    return out;
}

/* ---- interne Befehle --------------------------------------------------- */
static char *base_name(char *path);
static int has_wild(const char *s);
static int is_dir(char *p);
static int match(const char *name, const char *pat);
static unsigned slen(const char *s);

static void hex4(unsigned v);
static void no_dots(char *out);

static void scopy(char *d, const char *src, unsigned max)
{
    unsigned i;
    for (i = 0; src[i] && i + 1 < max; i++)
        d[i] = src[i];
    d[i] = 0;
}

static void scat(char *d, const char *src, unsigned max)
{
    unsigned n = slen(d);
    if (n < max)
        scopy(d + n, src, max - n);
}

/* ---- DOSKEY-Makros (wie MS-DOS 6 / NT) ----------------------------------
   DOSKEY name=text legt an, name= loescht, /MACROS listet, /MACROFILE=datei
   laedt Zeilen "name=text". Im Text: $1-$9, $* (Argumente), $T (naechster
   Befehl), $G $G$G $L $B (> >> < |), $$ ($). Nur getippte Zeilen werden
   ersetzt (nicht in Stapeldateien, nicht mit CMD /C), ein Leerzeichen vor
   dem Befehl umgeht das Makro. Speicher erst beim ersten Makro (DosAllocSeg);
   je CMD-Sitzung eigene Makros, eine von hier gestartete CMD-Sitzung erbt sie
   ueber eine kurzlebige Datei in %TEMP% (Variable DOSKEYF). */
#define MACSZ 4096
static unsigned mac_sel, mac_len;       /* Eintraege "NAME\0TEXT\0"...   */
static void set_var(const char *name, const char *arg);

static unsigned mac_find(const char *n, unsigned nl)
{
    char __far *m = MK_FP(mac_sel, 0);
    unsigned o = 0, i;
    while (o < mac_len) {
        for (i = 0; i < nl && m[o + i] == up(n[i]); i++)
            ;
        if (i == nl && m[o + i] == 0)
            return o;
        while (m[o++])
            ;
        while (m[o++])
            ;
    }
    return 0xFFFF;
}

/* "name=text" (name ohne Leerzeichen); 0 gut, 1 Syntax, 2 voll, 3 kein Speicher */
static int mac_def(const char *s)
{
    char __far *m;
    const char *n, *t;
    unsigned nl, tl, o, e, i;

    while (*s == ' ')
        s++;
    for (n = s, nl = 0; n[nl] && n[nl] != '=' && n[nl] != ' '; nl++)
        ;
    for (t = n + nl; *t == ' '; t++)
        ;
    if (!nl || *t != '=')
        return 1;
    for (t++; *t == ' '; t++)
        ;
    tl = slen(t);
    while (tl && (t[tl - 1] == '\r' || t[tl - 1] == '\n'))
        tl--;
    if (!mac_sel) {
        if (!tl)
            return 0;
        mac_sel = DosAllocSeg(MACSZ);
        if (FAPI_FAILED(mac_sel)) {
            mac_sel = 0;
            return 3;
        }
    }
    m = MK_FP(mac_sel, 0);
    if ((o = mac_find(n, nl)) != 0xFFFF) {     /* alten Eintrag entfernen */
        for (e = o; m[e++]; )
            ;
        while (m[e++])
            ;
        for (i = 0; e + i < mac_len; i++)
            m[o + i] = m[e + i];
        mac_len -= e - o;
    }
    if (!tl)
        return 0;
    if (mac_len + nl + tl + 2 > MACSZ)
        return 2;
    for (i = 0; i < nl; i++)
        m[mac_len++] = up(n[i]);
    m[mac_len++] = 0;
    for (i = 0; i < tl; i++)
        m[mac_len++] = t[i];
    m[mac_len++] = 0;
    return 0;
}

/* alle Makros als "NAME=text\r\n" nach h */
static void mac_write(unsigned h)
{
    static char l[LINE + 40];
    char __far *m = MK_FP(mac_sel, 0);
    unsigned o = 0, k;
    while (o < mac_len) {
        k = 0;
        while (m[o] && k < sizeof(l) - 3)
            l[k++] = m[o++];
        o++;
        l[k++] = '=';
        while (m[o] && k < sizeof(l) - 3)
            l[k++] = m[o++];
        o++;
        l[k++] = '\r';
        l[k++] = '\n';
        DosWrite(h, l, k);
    }
}

/* Datei mit Zeilen "name=text" laden; 0 = nicht lesbar */
/* eine Zeile der Makrodatei: name=text; geduldet wie bei Stapeldateien
   ein vorangestelltes [@]DOSKEY und Leerzeichen, ; und REM = Kommentar.
   1 = Fehler */
static int mac_line(char *l)
{
    static const char dk[] = "DOSKEY";
    unsigned i;
    while (*l == ' ' || *l == '\t' || *l == '@')
        l++;
    for (i = 0; i < 6 && (l[i] & 0xDF) == dk[i]; i++)
        ;
    if (i == 6 && (l[6] == ' ' || l[6] == '\t'))
        for (l += 6; *l == ' ' || *l == '\t'; l++)
            ;
    if (!*l || *l == ';' || ((l[0] & 0xDF) == 'R' && (l[1] & 0xDF) == 'E'
            && (l[2] & 0xDF) == 'M' && (!l[3] || l[3] == ' ')))
        return 0;
    return mac_def(l);
}

static int mac_load(const char *f)
{
    static char rb[256], l[LINE + 40];
    unsigned h = DosOpen(f), n, i, k = 0, bad = 0;
    if (FAPI_FAILED(h))
        return 0;
    for (;;) {
        n = DosRead(h, rb, sizeof(rb));
        if (FAPI_FAILED(n) || n == 0)
            break;
        for (i = 0; i < n; i++) {
            if (rb[i] == '\n' || rb[i] == '\r' || rb[i] == 0x1A) {
                l[k] = 0;
                if (mac_line(l))
                    bad++;
                k = 0;
            } else if (k < sizeof(l) - 1)
                l[k++] = rb[i];
        }
    }
    l[k] = 0;
    if (mac_line(l))
        bad++;
    DosClose(h);
    if (bad)
        puts("Einige Makros wurden nicht \x81" "bernommen (Syntax oder kein Platz).\n");
    return 1;
}

/* getippte Zeile: erstes Wort ein Makro? Dann ersetzt nach out (1) */
static int mac_expand(const char *in, char *out, unsigned max)
{
    char __far *m;
    const char *a[9], *rest, *p;
    unsigned al[9], na = 0, nl, o, k = 0, i;
    char c;

    if (!mac_len || in[0] == ' ')
        return 0;
    for (nl = 0; in[nl] && in[nl] != ' '; nl++)
        ;
    if ((o = mac_find(in, nl)) == 0xFFFF)
        return 0;
    for (rest = in + nl; *rest == ' '; rest++)
        ;
    for (p = rest; *p && na < 9; ) {          /* Argumente $1-$9         */
        a[na] = p;
        if (*p == '"') {
            for (p++; *p && *p != '"'; p++)
                ;
            if (*p)
                p++;
        } else
            while (*p && *p != ' ')
                p++;
        al[na] = (unsigned)(p - a[na]);
        na++;
        while (*p == ' ')
            p++;
    }
    m = MK_FP(mac_sel, 0);
    while (m[o++])
        ;
    for (; m[o]; o++) {
        c = m[o];
        if (c == '$' && m[o + 1]) {
            c = up(m[++o]);
            if (c >= '1' && c <= '9') {
                i = (unsigned)(c - '1');
                if (i < na) {
                    for (p = a[i]; p < a[i] + al[i] && k < max - 1; )
                        out[k++] = *p++;
                }
                continue;
            } else if (c == '*') {
                for (p = rest; *p && k < max - 1; )
                    out[k++] = *p++;
                continue;
            } else if (c == 'T')
                c = '&';
            else if (c == 'G') {
                if (m[o + 1] == '$' && up(m[o + 2]) == 'G') {
                    o += 2;
                    if (k < max - 1)
                        out[k++] = '>';
                }
                c = '>';
            } else if (c == 'L')
                c = '<';
            else if (c == 'B')
                c = '|';
            else if (c != '$') {
                if (k < max - 1)
                    out[k++] = '$';
            }
        }
        if (k < max - 1)
            out[k++] = c;
        else
            break;
    }
    if (m[o]) {
        puts("Das Makro ist zu lang.\n");
        out[0] = 0;
        return 1;
    }
    out[k] = 0;
    return 1;
}

/* Vererbung: vor dem Start einer CMD-Sitzung die Makros in %TEMP% legen */
static int mac_pass(const char *prog, const char *args)
{
    static char fn[FAPI_PATHLEN];
    static const char hx[] = "0123456789ABCDEF";
    const char *b = prog;
    unsigned h, t, k;

    if (!mac_len || (args[0] == '/' && up(args[1]) == 'C'))
        return 0;
    for (; *prog; prog++)
        if (*prog == '\\' || *prog == ':')
            b = prog + 1;
    if (!same(b, "CMD.EXE") && !same(b, "CMD"))
        return 0;
    if (FAPI_FAILED(DosGetEnv("TEMP", fn, sizeof(fn) - 16)) || !fn[0])
        return 0;
    k = slen(fn);
    if (fn[k - 1] != '\\')
        fn[k++] = '\\';
    t = DosQTicks();
    fn[k++] = 'D'; fn[k++] = 'K';
    fn[k++] = hx[t >> 12 & 15]; fn[k++] = hx[t >> 8 & 15];
    fn[k++] = hx[t >> 4 & 15]; fn[k++] = hx[t & 15];
    scopy(fn + k, ".MAC", 5);
    h = DosCreate(fn);
    if (FAPI_FAILED(h))
        return 0;
    mac_write(h);
    DosClose(h);
    set_var("DOSKEYF", fn);
    return 1;
}

/* beim Start: von der Elternsitzung geerbte Makros */
static void mac_inherit(void)
{
    static char fn[FAPI_PATHLEN];
    if (FAPI_FAILED(DosGetEnv("DOSKEYF", fn, sizeof(fn))) || !fn[0])
        return;
    mac_load(fn);
    DosDelete(fn);
    set_var("DOSKEYF", "");
}

/* DOSKEY [/HISTORY] [/MACROS] [/MACROFILE=datei] [name=[text]] */
static void cmd_doskey(char *arg)
{
    unsigned i;
    int r;

    if (!*arg || (arg[0] == '/' && arg[1] == '?')) {
        puts("DOSKEY ist eingebaut: Pfeiltasten, Pos1/Ende, Einfg/Entf, F3, Esc, Tab.\n"
             "DOSKEY /HISTORY        zeigt die letzten Befehle\n"
             "DOSKEY name=text       legt ein Makro an ($1-$9, $*, $T, $G, $L, $B, $$)\n"
             "DOSKEY name=           l\x94scht es\n"
             "DOSKEY /MACROS         zeigt alle Makros\n"
             "DOSKEY /MACROFILE=d    l\x84" "dt Makros aus einer Datei (Zeilen name=text)\n");
        return;
    }
    while (*arg == '/') {
        char *o = arg + 1;
        if (same(o, "H") || same(o, "HISTORY")) {
            hist_show(0);
        } else if (same(o, "M") || same(o, "MACROS")) {
            if (mac_len)
                mac_write(STDOUT);
        } else if (up(o[0]) == 'M' && up(o[1]) == 'A' && up(o[5]) == 'F') {
            char *f = o;                        /* /MACROFILE=datei     */
            static char fn[FAPI_PATHLEN];
            while (*f && *f != '=')
                f++;
            if (*f)
                f++;
            for (i = 0; f[i] && f[i] != ' ' && i < sizeof(fn) - 1; i++)
                fn[i] = f[i];
            fn[i] = 0;
            if (!fn[0] || !mac_load(fn)) {
                eputs("Makrodatei nicht gefunden - ");
                eputs(fn);
                eputs("\n");
            }
        } else if (!same(o, "REINSTALL") && !same(o, "INSERT") &&
                   !same(o, "OVERSTRIKE")) {
            eputs("Ung\x81ltiger Schalter - ");
            eputs(arg);
            eputs("\n");
            return;
        }
        arg = skip(next_word(arg));
    }
    if (!*arg)
        return;
    r = mac_def(arg);
    if (r == 1)
        eputs("Syntax: DOSKEY name=text\n");
    else if (r == 2)
        eputs("Kein Platz mehr f\x81r Makros (4 KB).\n");
    else if (r == 3)
        eputs("Nicht gen\x81gend Speicher f\x81r Makros.\n");
}

/* JOIN-Verzeichnisse fuer DIR: wie Windows "<JUNCTION>" mit Ziel */
static unsigned long join_mask;         /* Bit d: Laufwerk d eingehaengt */

static void dir_abs(const char *dir, char *out)    /* "C:\\X\\Y"       */
{
    if (dir[0] && dir[1] == ':' && dir[2] == '\\') {
        scopy(out, dir, FAPI_PATHLEN);
        out[0] = up(out[0]);
        return;
    }
    if (dir[0] && dir[1] == ':' && (unsigned)(up(dir[0]) - 'A') != DosQCurDisk()) {
        if (DosQCurDirD(up(dir[0]) - 'A', out)) {   /* dessen Verzeichnis */
            out[0] = up(dir[0]);
            out[1] = ':';
            out[2] = '\\';
            out[3] = 0;
        }
    } else
        DosQCurDir(out);
    if (dir[0] && dir[1] == ':')
        dir += 2;
    if (dir[0] == '\\')
        out[2] = 0;
    else if (dir[0] && slen(out) > 3)
        scat(out, "\\", FAPI_PATHLEN);
    scat(out, dir, FAPI_PATHLEN);
}

/* ist adir\name ein JOIN-Verzeichnis? -> Laufwerk + 1, sonst 0 */
static unsigned join_at(const char *adir, const char *name)
{
    static char p[FAPI_PATHLEN], q[FAPI_CURDIRLEN];
    unsigned d, i;
    if (!join_mask)
        return 0;
    scopy(p, adir, sizeof(p));
    if (slen(p) > 3)
        scat(p, "\\", sizeof(p));
    scat(p, name, sizeof(p));
    for (d = 0; d < 32; d++)
        if ((join_mask >> d) & 1 && DosQJoin(d, q) == 0) {
            for (i = 0; p[i] && up(p[i]) == up(q[i]); i++)
                ;
            if (!p[i] && !q[i])
                return d + 1;
        }
    return 0;
}

static char cbuf[4096];

/* Ziel eines symbolischen Links (ext2/ext3) -> cbuf */
static int link_at(const char *adir, const char *name)
{
    char *p = cbuf + FAPI_PATHLEN;
    scopy(p, adir, FAPI_PATHLEN);
    if (slen(p) > 3)
        scat(p, "\\", FAPI_PATHLEN);
    scat(p, name, FAPI_PATHLEN);
    return DosReadLink(p, cbuf) == 0;
}

static unsigned long fs2[2];                /* Groesse, mal 4 GB       */

#ifndef FAPI32
/* Der Eintrag sagt FFFFFFFFh (ueber 4 GB): die echte Groesse nennt die
   offene Datei, wo das Dateisystem sie kennt (Netzlaufwerke) -> fs2 */
static void size2(const char *adir, const char *name)
{
    char *p = cbuf + FAPI_PATHLEN;
    static unsigned long q[2];
    unsigned h;
    scopy(p, adir, FAPI_PATHLEN);
    if (slen(p) > 3)
        scat(p, "\\", FAPI_PATHLEN);
    scat(p, name, FAPI_PATHLEN);
    h = DosOpen(p);
    if (FAPI_FAILED(h))
        return;
    q[0] = q[1] = 0;
    if (!FAPI_FAILED(DosSetFilePtrL(h, q, 2))) {
        fs2[0] = q[0];
        fs2[1] = q[1];
    }
    DosClose(h);
}
#endif

/* "nicht bereit": Diskette, CD oder Wechselplatte? (Laufwerk d) */
static void not_ready_d(unsigned d)
{
    static struct fapi_fsinfo nf;
#ifdef FAPI32
    if (!DosQFSInfo(d, &nf) && same(nf.fsname, "RAW")) {
        eputs("Der Datentr\x84ger ist nicht formatiert (FORMAT).\n");
        return;
    }
#endif
    if (!FAPI_FAILED(DosQFSInfo(d, &nf)) && nf.bsize == 2048)
        eputs("Laufwerk nicht bereit - keine CD eingelegt.\n");
    else if (d >= 2)                    /* ZIP, MO: Wechselplatte      */
        eputs("Laufwerk nicht bereit - kein Medium eingelegt.\n");
    else
        eputs("Laufwerk nicht bereit - keine Diskette eingelegt.\n");
}

static void not_ready(const char *p)
{
    not_ready_d(p[0] && p[1] == ':' ? (unsigned)(up(p[0]) - 'A') : DosQCurDisk());
}

/* DIR /O: Eintraege sammeln und sortieren (wie MS-DOS: N Name, E Endung,
   S Groesse, D Datum/Zeit, G Verzeichnisse zuerst, - davor kehrt um; /O
   allein = GN). Saetze zu 64 Byte in einem DosAllocSeg-Segment: Nummer
   fuer DosFindEntry, Attribut, Datum, Zeit, Groesse, Name bis 51 Zeichen
   (laenger: beim Ausgeben neu holen); dahinter die Reihenfolge. */
#define DS_MAX  980
#define DS_REC  64
#define DS_IDX  (DS_MAX * DS_REC)
static unsigned ds_sel, ds_n;
static char ds_ord[8];

static unsigned char __far *ds_rec(unsigned i)
{
    return (unsigned char __far *)MK_FP(ds_sel, i * DS_REC);
}

static unsigned short __far *ds_ix(unsigned i)
{
    return (unsigned short __far *)MK_FP(ds_sel, DS_IDX + i * 2);
}

/* Name (ext = 0) bzw. Endung (ext = 1) ohne Gross/klein vergleichen */
static int ds_namecmp(const unsigned char __far *a, const unsigned char __far *b, int ext)
{
    unsigned la = a[11], lb = b[11], pa = la, pb = lb, i;
    const unsigned char __far *x = a + 12, __far *y = b + 12;
    for (i = la; i; i--)
        if (x[i - 1] == '.') { pa = i - 1; break; }
    for (i = lb; i; i--)
        if (y[i - 1] == '.') { pb = i - 1; break; }
    if (ext) {                          /* Endung hinter dem letzten Punkt */
        x += pa < la ? pa + 1 : la;
        y += pb < lb ? pb + 1 : lb;
        la = la > pa ? la - pa - 1 : 0;
        lb = lb > pb ? lb - pb - 1 : 0;
    } else {
        la = pa;
        lb = pb;
    }
    for (i = 0; i < la && i < lb; i++) {
        char c = up((char)x[i]), d = up((char)y[i]);
        if (c != d)
            return (unsigned char)c < (unsigned char)d ? -1 : 1;
    }
    return la < lb ? -1 : la > lb ? 1 : 0;
}

static unsigned long ds_l(const unsigned char __far *r)
{
    return r[7] | ((unsigned)r[8] << 8) | ((unsigned long)r[9] << 16) |
           ((unsigned long)r[10] << 24);
}

static int ds_cmp(unsigned i, unsigned j)
{
    const unsigned char __far *a = ds_rec(i), __far *b = ds_rec(j);
    const char *o;
    int c, neg;
    for (o = ds_ord; *o; o++) {
        neg = *o == '-';
        if (neg && !*++o)
            break;
        c = 0;
        switch (up(*o)) {
        case 'N': c = ds_namecmp(a, b, 0); if (!c) c = ds_namecmp(a, b, 1); break;
        case 'E': c = ds_namecmp(a, b, 1); break;
        case 'S': c = ds_l(a) < ds_l(b) ? -1 : ds_l(a) > ds_l(b) ? 1 : 0; break;
        case 'D': {
            unsigned long x = ((unsigned long)(a[3] | (a[4] << 8)) << 16) | a[5] | ((unsigned)a[6] << 8);
            unsigned long y = ((unsigned long)(b[3] | (b[4] << 8)) << 16) | b[5] | ((unsigned)b[6] << 8);
            c = x < y ? -1 : x > y ? 1 : 0;
            break;
        }
        case 'G': c = ((b[2] & 0x10) != 0) - ((a[2] & 0x10) != 0); break;
        }
        if (c)
            return neg ? -c : c;
    }
    return i < j ? -1 : 1;              /* sonst Reihenfolge der Platte    */
}

static void ds_put(unsigned i, const struct fapi_dirent *e, unsigned n)
{
    unsigned char __far *r = ds_rec(i);
    unsigned k, l = slen(e->name);
    r[0] = (unsigned char)n;
    r[1] = (unsigned char)(n >> 8);
    r[2] = e->attr;
    r[3] = (unsigned char)e->date;
    r[4] = (unsigned char)(e->date >> 8);
    r[5] = (unsigned char)e->time;
    r[6] = (unsigned char)(e->time >> 8);
    r[7] = (unsigned char)e->size;
    r[8] = (unsigned char)(e->size >> 8);
    r[9] = (unsigned char)(e->size >> 16);
    r[10] = (unsigned char)(e->size >> 24);
    r[11] = (unsigned char)(l > DS_REC - 13 ? 0xFF : l);
    for (k = 0; k < l && k < DS_REC - 13; k++)
        r[12 + k] = e->name[k];
    if (l > DS_REC - 13)                /* fuer den Vergleich gekuerzt     */
        r[11] = DS_REC - 13;
    r[DS_REC - 1] = (unsigned char)(l > DS_REC - 13);
    *ds_ix(i) = i;
}

static void ds_sort(void)
{
    unsigned gap, i, j, t;
    for (gap = ds_n / 2; gap; gap /= 2)
        for (i = gap; i < ds_n; i++)
            for (j = i; j >= gap && ds_cmp(*ds_ix(j - gap), *ds_ix(j)) > 0; j -= gap) {
                t = *ds_ix(j);
                *ds_ix(j) = *ds_ix(j - gap);
                *ds_ix(j - gap) = t;
            }
}

/* k-ter Eintrag der sortierten Liste nach e */
static void ds_get(unsigned k, struct fapi_dirent *e, const char *dir)
{
    unsigned char __far *r = ds_rec(*ds_ix(k));
    unsigned i;
    if (r[DS_REC - 1]) {                /* langer Name: neu holen          */
        DosFindEntry(e, r[0] | (r[1] << 8), dir[0] ? dir : 0);
        return;
    }
    e->attr = r[2];
    e->date = r[3] | (r[4] << 8);
    e->time = r[5] | (r[6] << 8);
    e->size = ds_l(r);
    for (i = 0; i < r[11]; i++)
        e->name[i] = r[12 + i];
    e->name[i] = 0;
}

/* DIR: Eintraege eines Verzeichnisses d ausgeben (DIR /S: je Verzeichnis,
   Kopf erst beim ersten Treffer); zaehlt in dl_files/dl_dirs/dl_total */
static struct fapi_dirent e;
static char pat[FAPI_PATHLEN], adir[FAPI_PATHLEN];
static unsigned want, nowant, wcol, dl_files, dl_dirs;
static unsigned long dl_total, dl_toth;     /* Bytes, mal 4 GB         */
static int all, page, lines, bare, wide, dl_sub, lower;

#ifdef FAPI32
static unsigned dl_err;                 /* DIR: Verzeichnis nicht lesbar  */
static unsigned dir_get(unsigned n, const char *d)
{
    unsigned r = DosFindEntry(&e, n, d[0] ? d : 0);
    if (FAPI_FAILED(r) && r != FAPI_ERR_NOMORE && r != FAPI_ERR_NOPATH)
        dl_err = 1;                     /* z. B. Server weg: nicht "leer" */
    return r;
}
#else
#define dir_get(n, d)   DosFindEntry(&e, n, (d)[0] ? (d) : 0)
#endif

#ifdef FAPI32
/* Farben der Namen, wenn DIR auf den Bildschirm schreibt (Idee aus 4DOS). Farbe wie
   bei COLOR von NT: zwei Hexziffern, Hintergrund und Schrift.
   SET COLORDIR=DIRS:0B;EXE COM:0A;TXT:0E ersetzt die Vorgabe, OFF schaltet ab */
static char dc_set[256];                /* leer: ohne Farben              */
static void dc_init(void)
{
    if (FAPI_FAILED(DosGetEnv("COLORDIR", dc_set, sizeof(dc_set))) || !dc_set[0])
        scopy(dc_set, "DIRS:0B;LINKS:0D;HIDDEN:08;EXE COM CMD BAT:0A;"
              "ZIP 7Z ARJ LZH LHA ZOO CAB TAR GZ TGZ BZ2 TBZ XZ TXZ:0C", sizeof(dc_set));
    if (same(dc_set, "OFF") || DosQHandType(STDOUT) != HT_CONSOLE)
        dc_set[0] = 0;
}
static unsigned dc_hex(char h)
{
    h = up(h);
    return h >= '0' && h <= '9' ? (unsigned)(h - '0') : h >= 'A' && h <= 'F' ? (unsigned)(h - 'A' + 10) : 16;
}
static int same_n(const char *a, const char *b, unsigned n)
{
    while (n && up(*a) == up(*b))
        a++, b++, n--;
    return !n;
}
static unsigned dc_of(void)             /* Farbe des Eintrags e, 0: keine */
{
    const char *p = dc_set, *q, *x = e.name + slen(e.name);
    unsigned k, hit, a, b;
    while (x > e.name && *x != '.')
        x--;
    x = *x == '.' ? x + 1 : "";
    while (*p) {
        for (hit = 0; *p && *p != ':' && *p != ';'; p = q) {
            while (*p == ' ')
                p++;
            for (q = p; *q && *q != ' ' && *q != ':' && *q != ';'; q++)
                ;
            k = (unsigned)(q - p);
            if (!k)
                continue;
            if (e.attr & DIRA_LINK)
                hit |= k == 5 && same_n(p, "LINKS", 5);
            else if (e.attr & 0x10)
                hit |= k == 4 && same_n(p, "DIRS", 4);
            else {
                hit |= (e.attr & 0x06) && k == 6 && same_n(p, "HIDDEN", 6);
                hit |= k == slen(x) && same_n(p, x, k);
            }
        }
        if (*p == ':') {
            a = dc_hex(p[1]);
            b = a < 16 ? dc_hex(p[2]) : 16;
            if (hit && b < 16)
                return a << 4 | b;
        }
        while (*p && *p++ != ';')
            ;
    }
    return 0;
}
static void put_name(void)
{
    unsigned a = dc_set[0] ? dc_of() : 0;
    if (a)
        VioWrtTTYAtt(e.name, slen(e.name), a);
    else
        puts(e.name);
}
#else
#define dc_init()
#define put_name() puts(e.name)
#endif

/* Zeilenende; DIR /P haelt nach jeder Bildschirmseite an */
static void dl_nl(void)
{
    puts("\n");
    if (page && ++lines >= VioGetRows() - 1) {
        puts("Weiter mit beliebiger Taste . . .");
        KbdCharIn();
        puts("\n");
        lines = 0;
    }
}

static void dir_one(const char *d)
{
    unsigned n, pass, jd;
    int sorted = 0, shown = 0;
    dl_files = dl_dirs = 0;
    dl_total = dl_toth = 0;
    dir_abs(d, adir);
    if (ds_ord[0]) {                    /* DIR /O: sammeln, sortieren     */
        if (!ds_sel) {
            ds_sel = DosAllocSeg(0);
            if (FAPI_FAILED(ds_sel))
                ds_sel = 0;
        }
        ds_n = 0;
        for (n = 0; ds_sel && !FAPI_FAILED(dir_get(n, d)); n++) {
            if (!all && (e.attr & 0x06) && !(e.name[0] == '.' &&
                (!e.name[1] || (e.name[1] == '.' && !e.name[2]))))
                continue;
            if ((e.attr & want) != want || (e.attr & nowant))
                continue;
            if (pat[0] && !match(e.name, pat))
                continue;
            if (ds_n == DS_MAX) {       /* zu viele: unsortiert           */
                ds_n = 0xFFFF;
                break;
            }
            ds_put(ds_n++, &e, n);
        }
        if (ds_sel && ds_n != 0xFFFF) {
            ds_sort();
            sorted = 1;
        }
    }
    for (pass = 0; pass < 2; pass++)            /* Verzeichnisse zuerst */
    for (n = 0; ; n++) {
        if (sorted) {
            if (pass || n >= ds_n)
                break;
            ds_get(n, &e, d);
        } else {
            if (FAPI_FAILED(dir_get(n, d)))
                break;
            if (((e.attr & 0x10) != 0) != (pass == 0))
                continue;
        }
        if (!all && (e.attr & 0x06) && !(e.name[0] == '.' &&
            (!e.name[1] || (e.name[1] == '.' && !e.name[2]))))
            continue;                           /* versteckt, System - "."
                                                   und ".." immer (macOS
                                                   legt sie versteckt an) */
        if ((e.attr & want) != want || (e.attr & nowant))
            continue;
        if (pat[0] && !match(e.name, pat))
            continue;
        if (dl_sub && e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
            continue;                           /* /S: . und .. nicht    */
        if (lower) {                            /* DIR /L                */
            unsigned li;
            for (li = 0; e.name[li]; li++)
                if (e.name[li] >= 'A' && e.name[li] <= 'Z')
                    e.name[li] += 'a' - 'A';
        }
        if (e.attr & 0x10)
            dl_dirs++;
        else {
            dl_files++;
            fs2[0] = e.size;
            fs2[1] = 0;
#ifndef FAPI32                          /* 7.x: FAPI_SEEKL gibt es noch nicht */
            if (e.size == 0xFFFFFFFFUL && !(e.attr & DIRA_LINK))
                size2(adir, e.name);
#endif
            if (!(e.attr & DIRA_LINK)) {
                dl_total += fs2[0];
                dl_toth += fs2[1] + (dl_total < fs2[0]);
            }
        }
        if (bare) {                             /* DIR /B                */
            if (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2])))
                continue;
            if (dl_sub) {                       /* /B /S: voller Pfad    */
                puts(d);
                if (d[slen(d) - 1] != '\\')
                    putc('\\');
            }
            put_name();
            dl_nl();
            continue;
        }
        if (dl_sub && !shown) {                 /* /S: Kopf beim ersten  */
            shown = 1;                          /* Treffer               */
            puts("\n Verzeichnis von ");
            puts(d);
            puts("\n\n");
            lines += 3;
        }
        if (wide) {                             /* DIR /W: Spalten zu 16 */
            unsigned l = slen(e.name) + ((e.attr & 0x10) ? 2 : 0);
            if (wcol && wcol + l > 79) {
                dl_nl();
                wcol = 0;
            }
            if (e.attr & 0x10)
                putc('[');
            put_name();
            if (e.attr & 0x10)
                putc(']');
            wcol += l;
            for (; wcol % 16; wcol++)
                putc(' ');
            if (wcol >= 80) {
                dl_nl();
                wcol = 0;
            }
            continue;
        }
        {
            static char dt_[12];
            ctry_date(dt_, e.date);
            puts(dt_);
            puts("  ");
            ctry_time(dt_, e.time, 0);
            puts(dt_);
            if (!ctry.h12)
                putc(' ');                  /* gleiche Spalte wie 12 h  */
        }
        jd = (e.attr & 0x10) ? join_at(adir, e.name) : 0;
        if (jd)
            puts("    <JUNCTION>    ");
        else if (e.attr & 0x10)
            puts("    <DIR>         ");
        else if (e.attr & DIRA_LINK)
            puts("    <SYMLINK>     ");
        else
            put_num2(fs2[1], fs2[0], 18);
        putc(' ');
        put_name();
        if (jd) {                               /* Ziel wie bei Windows  */
            if (jd > 26)                        /* verdeckt: 26 PROCFS,    */
                puts(jd == 27 ? " [PROCFS]" : " [MOUNT]");  /* dann MOUNT= */
            else {
                puts(" [");
                putc((char)('A' + jd - 1));
                puts(":\\]");
            }
        } else if ((e.attr & DIRA_LINK) && link_at(adir, e.name)) {
            puts(" [");
            puts(cbuf);
            putc(']');
        }
        dl_nl();
    }
    if (wcol) {
        puts("\n");
        wcol = 0;
    }
#ifdef FAPI32
    if (dl_err)
        puts("Lesefehler.\n");
    dl_err = 0;
#endif
    if (dl_sub && shown) {                      /* Summe je Verzeichnis  */
        if (wide)
            puts("\n");
        put_num(dl_files, 16);
        puts(" Datei(en),");
        put_num2(dl_toth, dl_total, 15);
        puts(" Bytes\n");
        lines += 2;
    }
}

/* "/S/P" -> "/S /P" (nur in Woertern, die mit einem Schalter anfangen);
   die Kopie steht in cbuf */
static char *sw_split(const char *a)
{
    unsigned i, k;
    char f = ' ';                       /* erstes Zeichen des Worts      */
    for (i = k = 0; a[i]; i++) {
        if (a[i] == '/' && f == '/' && a[i - 1] != ' ')
            cbuf[k++] = ' ';
        if (!i || a[i - 1] == ' ')
            f = a[i];
        cbuf[k++] = a[i];
    }
    cbuf[k] = 0;
    return cbuf;
}

static void cmd_dir(char *arg)
{
    static char dir[FAPI_PATHLEN], cur[FAPI_CURDIRLEN + 2];
    unsigned n;
    static char dcmd[64], *src;
    int pass2, subs = 0;
    want = nowant = wcol = 0;
    all = page = bare = wide = lower = 0;
    lines = 4;
    ctry_init();
    dir[0] = 0;
    ds_ord[0] = 0;
    if (FAPI_FAILED(DosGetEnv("DIRCMD", dcmd, sizeof(dcmd))))
        dcmd[0] = 0;                    /* wie MS-DOS: erst DIRCMD        */
    for (pass2 = 0; pass2 < 2; pass2++)
    for (src = sw_split(pass2 ? arg : dcmd); *src; src = next_word(src)) {
        char *arg = src;
        if (arg[0] == '/' && up(arg[1]) == 'O') {   /* /O, /O:-D, /ON ... */
            char *q = arg + 2;
            unsigned k = 0;
            if (*q == ':')
                q++;
            for (; *q && *q != ' ' && *q != '/' && k < sizeof(ds_ord) - 1; q++)
                ds_ord[k++] = *q;
            ds_ord[k] = 0;
            if (!k)
                scopy(ds_ord, "GN", sizeof(ds_ord));
            continue;
        }
        if (arg[0] == '/' && up(arg[1]) == '-' && up(arg[2]) == 'O') {
            ds_ord[0] = 0;              /* /-O hebt DIRCMD auf            */
            continue;
        }
        if (arg[0] == '/' && up(arg[1]) == 'A') {   /* /A, /A:H, /A-D ...  */
            char *q = arg + 2;
            int neg = 0;
            all = 1;
            if (*q == ':')
                q++;
            for (; *q && *q != ' '; q++) {
                unsigned b = up(*q) == 'H' ? 0x02 : up(*q) == 'S' ? 0x04 :
                             up(*q) == 'D' ? 0x10 : up(*q) == 'R' ? 0x01 :
                             up(*q) == 'A' ? 0x20 : 0;
                if (*q == '-')
                    neg = 1;
                else if (b) {
                    if (neg)
                        nowant |= b;
                    else
                        want |= b;
                    neg = 0;
                }
            }
        } else if (same(arg, "/P"))
            page = 1;
        else if (same(arg, "/B"))
            bare = 1;                   /* nur Namen                     */
        else if (same(arg, "/W"))
            wide = 1;                   /* breit, Verzeichnisse in [ ]   */
        else if (same(arg, "/S"))
            subs = 1;                   /* mit Unterverzeichnissen       */
        else if (same(arg, "/L"))
            lower = 1;                  /* Namen klein (wie MS-DOS 5)    */
        else if (arg[0] == '/' && arg[1] == '?') {
            puts("Zeigt Dateien und Unterverzeichnisse eines Verzeichnisses an.\n\n"
                 "DIR [Laufwerk:][Pfad][Dateiname] [/P] [/W] [/B] [/S] [/L] [/A[[:]Attribute]]\n"
                 "    [/O[[:]Sortierfolge]]\n\n"
                 "  /P  h\x84lt nach jeder Bildschirmseite an\n"
                 "  /W  breites Format (Verzeichnisse in [ ])\n"
                 "  /B  nur Namen (mit /S: volle Pfade)\n"
                 "  /S  auch alle Unterverzeichnisse\n"
                 "  /L  Namen in Kleinbuchstaben\n"
                 "  /A  auch versteckte und Systemdateien; Attribute: H versteckt,\n"
                 "      S System, D Verzeichnis, R schreibgesch\x81tzt, A Archiv,\n"
                 "      - davor = nicht\n"
                 "  /O  sortiert: N Name, E Endung, S Gr\x94\xE1" "e, D Datum/Zeit,\n"
                 "      G Verzeichnisse zuerst, - davor kehrt um; /O allein = GN\n\n"
                 "Schalter lassen sich in der Umgebungsvariablen DIRCMD voreinstellen;\n"
                 "/-O hebt die Sortierung wieder auf.\n");
#ifdef FAPI32
            puts("COLORDIR w\x84hlt die Farben der Namen, z. B. SET COLORDIR=DIRS:0B;EXE COM:0A\n"
                 "(Hintergrund und Schrift, 0 bis F), SET COLORDIR=OFF schaltet sie ab.\n");
#endif
            return;
        } else if (arg[0] == '/') {
            static char sw[16];
            word(arg, sw, sizeof(sw));
            eputs("Ung\x81ltiger Schalter - ");
            eputs(sw);
            eputs("\n");
            return;
        } else
            word(arg, dir, sizeof(dir));
    }
    dc_init();
    pat[0] = 0;
    if (dir[0] && (has_wild(dir) || !is_dir(dir))) {    /* DIR \DOS\*.EXE */
        char *b = base_name(dir);
        for (n = 0; b[n] && n < sizeof(pat) - 1; n++)
            pat[n] = b[n];
        pat[n] = 0;
        {                               /* wie MS-DOS: C* = C*.*, CMD = CMD.* */
            unsigned k;
            for (k = 0; pat[k] && pat[k] != '.'; k++)
                ;
            if (!pat[k] && n < sizeof(pat) - 3) {
                pat[n] = '.';
                pat[n + 1] = '*';
                pat[n + 2] = 0;
            }
        }
        *b = 0;
        n = slen(dir);                          /* "\DOS\" -> "\DOS"   */
        if (n > 1 && dir[n - 1] == '\\' && dir[n - 2] != ':')
            dir[n - 1] = 0;
    }
    /* erst lesen: ein abgezogener USB-Stick verliert dabei den Buchstaben */
    n = DosFindEntry(&e, 0, dir);
    if (n == FAPI_ERR_NOTREADY || n == FAPI_ERR_NOFS) {
        not_ready(dir);
        return;
    }
    if (dir[0] && dir[1] == ':') {          /* Laufwerk gibt es?         */
        static struct fapi_fsinfo fi;
        static char sb[FAPI_CURDIRLEN];
        unsigned dv = (unsigned)(up(dir[0]) - 'A');
        if (dv >= 26 || (FAPI_FAILED(DosQFSInfo(dv, &fi)) && DosQSubst(dv, sb) != 0)) {
            eputs("Ung\x81ltiges Laufwerk.\n");
            return;
        }
    }
    n = slen(dir);                          /* Stamm ("D:", "D:\\", "\\")
                                               gibt es immer, auch leer */
    if (dir[0] && !(n <= 3 && (dir[n - 1] == ':' || dir[n - 1] == '\\')) &&
        !is_dir(dir)) {
        eputs("Verzeichnis nicht gefunden.\n");
        return;
    }
    if (!bare)
    {                                       /* Kopf wie MS-DOS          */
        static struct fapi_label lb;
        unsigned dv = (dir[0] && dir[1] == ':') ? (unsigned)(up(dir[0]) - 'A') : DosQCurDisk();
        if (DosLabel(dv, &lb, 0) == 0) {
            puts("\n Datentr\x84ger in Laufwerk ");
            putc((char)('A' + dv));
            puts(lb.label[0] ? " ist " : " hat keine Bezeichnung");
            puts(lb.label);
            if (lb.serial) {
                puts("\n Datentr\x84gernummer: ");
                hex4((unsigned)(lb.serial >> 16));
                putc('-');
                hex4((unsigned)lb.serial);
            }
        }
    }
    if (!bare && !subs) {
    puts("\n Verzeichnis von ");
    dir_abs(dir, cur);
    no_dots(cur);
    puts(cur);
    puts("\n\n");
    }
    {
        static char q[FAPI_CURDIRLEN];
        join_mask = 0;
        for (n = 0; n < 32; n++)            /* ab 26: verdeckte Plaetze  */
            if (DosQJoin(n, q) == 0)        /* ohne Buchstaben (PROCFS)  */
                join_mask |= 1UL << n;
    }
    dl_sub = subs;
    if (subs) {                                 /* DIR /S: Baum ohne Rekursion */
        static unsigned fr[32], fn[32];         /* Stapel: Pfad im Segment, Index */
        static char sp[FAPI_PATHLEN];
        static unsigned stk;
        unsigned depth = 0, top = 0, k;
        unsigned long tf = 0, td = 0, tb = 0, th;
        char __far *m;
        if (!stk) {
            stk = DosAllocSeg(0);
            if (FAPI_FAILED(stk))
                stk = 0;
        }
        dir_abs(dir, sp);
        if (!stk)
            return;
        m = MK_FP(stk, 0);
        dir_one(sp);                            /* Anfang                 */
        tf = dl_files;
        tb = dl_total;
        th = dl_toth;
        td = dl_dirs;
        for (k = 0; sp[k]; k++)
            m[k] = sp[k];
        m[k] = 0;
        fr[0] = fn[0] = 0;
        top = k + 1;
        depth = 1;
        while (depth) {
            for (k = 0; m[fr[depth - 1] + k]; k++)     /* Pfad der Ebene */
                sp[k] = m[fr[depth - 1] + k];
            sp[k] = 0;
            for (n = fn[depth - 1]; !FAPI_FAILED(DosFindEntry(&e, n, sp)); n++)
                if ((e.attr & 0x10) && !(e.name[0] == '.' && (!e.name[1] ||
                     (e.name[1] == '.' && !e.name[2]))) && (all || !(e.attr & 0x06)))
                    break;
            if (FAPI_FAILED(DosFindEntry(&e, n, sp))) {   /* Ebene fertig */
                top = fr[--depth];
                continue;
            }
            fn[depth - 1] = n + 1;
            if (sp[k - 1] != '\\')
                sp[k++] = '\\';
            sp[k] = 0;
            scat(sp, e.name, sizeof(sp));
            k = slen(sp);
            if (depth == 32 || top + k + 1 > 0xFFF0)
                continue;                       /* zu tief: nicht hinein  */
            dir_one(sp);
            tf += dl_files;
            tb += dl_total;
            th += dl_toth + (tb < dl_total);
            td += dl_dirs;
            fr[depth] = top;
            fn[depth] = 0;
            for (n = 0; n <= k; n++)
                m[top + n] = sp[n];
            top += k + 1;
            depth++;
        }
        if (bare)
            return;
        if (!tf && !td) {
            eputs("Datei nicht gefunden.\n\n");
            return;
        }
        puts("\n     Anzahl angezeigter Dateien:\n");
        dl_files = (unsigned)tf;
        dl_total = tb;
        dl_toth = th;
        dl_dirs = (unsigned)td;
    } else {
        dir_one(dir[0] ? dir : "");
        if (pat[0] && !dl_files && !dl_dirs) {
            if (!bare)
                eputs("Datei nicht gefunden.\n\n");
            return;
        }
        if (bare)
            return;
        if (wide)
            puts("\n");
    }
    put_num(dl_files, 16);
    puts(" Datei(en),");
    put_num2(dl_toth, dl_total, 15);
    puts(" Bytes\n");
    put_num(dl_dirs, 16);
    puts(" Verzeichnis(se),");
    {
        static unsigned long fb[2];     /* Bytes, KB (ab 2 GB in MB)     */
        unsigned drv = (dir[0] && dir[1] == ':') ? (unsigned)(up(dir[0]) - 'A') : DosQCurDisk();
        if (DosFreeSpaceKB(drv, fb) == 0 && fb[1] >= 0x200000UL) {
            put_num(fb[1] >> 10, 15);
            puts(" MB frei\n\n");
            return;
        }
        if (fb[1] < 0x200000UL && DosFreeSpace(drv, fb) == 0)
            put_num(fb[0], 15);         /* (alter Kernel: ohne KB)       */
        else
            puts("               ?");
    }
    puts(" Bytes frei\n\n");
}

static int cd_drive;                    /* CD /D, CDD: Laufwerk mitwechseln */

/* 1 = gewechselt */
/* Verzeichnis wechseln (drive: samt Laufwerk), voriges fuer CD - merken */
static char old_dir[FAPI_CURDIRLEN], was_dir[FAPI_CURDIRLEN];
static void cd_was(void)
{
    DosQCurDir(was_dir);
}

static void cd_note(void)
{
    static char now[FAPI_CURDIRLEN];
    DosQCurDir(now);
    if (!streq(now, was_dir))
        scopy(old_dir, was_dir, sizeof(old_dir));
}

static int go_dir(char *p, int drive)
{
    cd_was();
    if (FAPI_FAILED(DosChDir(p))) {
        eputs("Ung\x81ltiges Verzeichnis.\n");
        return 0;
    }
    if (drive && p[0] && p[1] == ':')
        DosSelectDisk(up(p[0]) - 'A');
    cd_note();
    return 1;
}

static int cmd_cd(char *arg)
{
    static char p[FAPI_PATHLEN], cur[FAPI_CURDIRLEN];

    if (arg[0] == '/' && up(arg[1]) == 'D' && (arg[2] == ' ' || !arg[2])) {
        cd_drive = 1;                   /* wie NT: CD /D C:\X           */
        arg = skip(arg + 2);
    }

    if (!*arg || (arg[1] == ':' && !*skip(arg + 2))) {    /* CD, CD A:   */
        if (*arg ? DosQCurDirD(up(arg[0]) - 'A', cur) != 0 : DosQCurDir(cur) != 0) {
            eputs("Ung\x81ltiges Laufwerk.\n");
            return 0;
        }
        puts(cur);
        puts("\n");
        return 0;
    }
    if (*arg == '"')
        word(arg, p, sizeof(p));
    else {                              /* wie Windows: CD Neuer Ordner  */
        unsigned n;                     /* nimmt den Rest der Zeile      */
        for (n = 0; arg[n] && n < sizeof(p) - 1; n++)
            p[n] = arg[n];
        while (n && p[n - 1] == ' ')
            n--;
        p[n] = 0;
    }
    if (p[0] == '-' && !p[1]) {         /* CD -: zurueck ins vorige      */
        if (!old_dir[0]) {
            eputs("Kein voriges Verzeichnis.\n");
            return 0;
        }
        return go_dir(old_dir, 1);
    }
    return go_dir(p, cd_drive);
}

static void cmd_type(char *arg)
{
    static char name[FAPI_PATHLEN];
    unsigned h, n;
    char last = '\n';

    if (!*arg) {
        eputs("Syntax: TYPE Dateiname\n");
        return;
    }
    h = DosOpen(word(arg, name, sizeof(name)));
    if (FAPI_FAILED(h)) {
        if (h == FAPI_ERR_NOTREADY)
            not_ready(name);
        else
            puts(h == FAPI_ERR_INUSE ? "Datei wird gerade von einem anderen Programm benutzt.\n"
                                     : "Datei nicht gefunden.\n");
        return;
    }
    while ((n = DosRead(h, buf, sizeof(buf))) != 0) {
        if (FAPI_FAILED(n)) {
            eputs("Lesefehler.\n");
            break;
        }
        DosWrite(STDOUT, buf, n);
        last = buf[n - 1];
    }
    DosClose(h);
    if (last != '\n' && DosQHandType(STDOUT) == HT_CONSOLE)
        puts("\n");
}

static char *base_name(char *path);

static void exec_error(unsigned r)
{
    switch (r) {
    case EXEC_ERR_NOTFOUND: eputs("Befehl oder Dateiname nicht gefunden.\n"); break;
    case EXEC_ERR_NOMEM:    eputs("Nicht gen\x81gend Arbeitsspeicher.\n"); break;
    case EXEC_ERR_FORMAT:   eputs("Kein FAPI-Programm.\n"); break;
    case EXEC_ERR_NOSLOT:   eputs("Zu viele Programme gleichzeitig.\n"); break;
    case EXEC_ERR_DLL:      eputs("Bibliothek (DLL) fehlt oder passt nicht - siehe DMESG.\n"); break;
    case EXEC_ERR_BOX:      eputs("\\DOS\\SYSTEM\\BOXCODE.BIN fehlt oder passt nicht zur ATDOS.SYS\n"
                                 "(Setup-Diskette 7, danach neu starten).\n"); break;
    default:                eputs("Programm konnte nicht gestartet werden.\n");
    }
}

/* ---- Dateien schreiben ------------------------------------------------- */
static const char m_werr[] = "Schreibfehler: Daten sind nicht auf dem Datentr\x84ger.\n";

static void file_error(unsigned r)
{
    switch (r) {
    case FAPI_ERR_WP:     eputs("Datentr\x84ger ist schreibgesch\x81tzt.\n"); break;
    case FAPI_ERR_FULL:   eputs("Datentr\x84ger oder Verzeichnis voll.\n"); break;
    case FAPI_ERR_EXIST:  eputs("Datei oder Verzeichnis existiert bereits.\n"); break;
    case FAPI_ERR_DENIED: eputs("Zugriff verweigert.\n"); break;
    case FAPI_ERR_INUSE:  eputs("Datei oder Verzeichnis wird gerade benutzt.\n"); break;
#ifdef FAPI32
    case FAPI_ERR_NOFS: eputs("Der Datentr\x84ger ist nicht formatiert (FORMAT).\n"); break;
#endif
    case FAPI_ERR_NOTREADY: eputs("Laufwerk oder Ger\x84t nicht bereit (keine Diskette oder CD, Drucker aus?).\n"); break;
    case FAPI_ERR_WRITE:  eputs(m_werr); break;
    default:              eputs("Datei oder Pfad nicht gefunden.\n");
    }
}

static int has_wild(const char *s)
{
    for (; *s; s++)
        if (*s == '*' || *s == '?')
            return 1;
    return 0;
}

/* ein Teil (Name oder Endung) gegen ein Muster mit * und ? */
static int match_part(const char *n, unsigned nl, const char *p, unsigned pl)
{
    unsigned i, k;
    for (i = 0, k = 0; k < pl; k++) {
        if (p[k] == '*')
            return 1;
        if (i >= nl) {                  /* ? darf wie bei MS-DOS hinter   */
            if (p[k] != '?')            /* dem Namen stehen: T?.* = T.TXT */
                return 0;
            continue;
        }
        if (p[k] != '?' && up(p[k]) != up(n[i]))
            return 0;
        i++;
    }
    return i == nl;
}

/* "NAME.EXT" gegen Muster wie MS-DOS: Name und Endung getrennt */
static int match(const char *name, const char *pat)
{
    const char *nd = name, *pd = pat;
    unsigned nl, pl;

    if (pat[0] == '*' && pat[1] == 0)
        return 1;
    {                                   /* Endung: nach dem letzten Punkt */
        const char *x;
        for (x = name; *x; x++)
            if (*x == '.')
                nd = x;
        if (*nd != '.')
            nd = x;
    }
    {                                   /* Muster ebenso am letzten Punkt */
        const char *x;
        for (x = pat; *x; x++)
            if (*x == '.')
                pd = x;
        if (*pd != '.')
            pd = x;
    }
    nl = (unsigned)(nd - name);
    pl = (unsigned)(pd - pat);
    if (!match_part(name, nl, pat, pl))
        return 0;
    if (*nd) nd++;
    if (*pd) pd++;
    for (nl = 0; nd[nl]; nl++) ;
    for (pl = 0; pd[pl]; pl++) ;
    return match_part(nd, nl, pd, pl);
}

/* Pfad in Verzeichnisteil (mit \ oder :) und Namen zerlegen */
static char *base_name(char *path)
{
    char *b = path, *p;
    for (p = path; *p; p++)
        if (*p == '\\' || *p == ':')
            b = p + 1;
    return b;
}

/* dir + name -> out */
static void join(char *out, const char *dir, unsigned dl, const char *name)
{
    unsigned i = 0;
    while (i < dl && i < FAPI_PATHLEN - 14) {
        out[i] = dir[i];
        i++;
    }
    if (i && out[i - 1] != '\\' && out[i - 1] != ':')
        out[i++] = '\\';
    while (*name && i < FAPI_PATHLEN - 1)
        out[i++] = *name++;
    out[i] = 0;
}

static int same_path(const char *a, const char *b)
{
    while (*a && up(*a) == up(*b))
        a++, b++;
    return *a == 0 && *b == 0;
}

/* ist p ein vorhandenes Verzeichnis? */
static int is_dir(char *p)
{
    static struct fapi_dirent e;
    static char cur[FAPI_CURDIRLEN];
    unsigned n = 0;
    while (*p == ' ') p++;
    for (; p[n]; n++) ;
    if (n == 0 || p[n - 1] == '\\' || p[n - 1] == ':' || (p[0] == '.' && p[1] == 0))
        return 1;
    if (!FAPI_FAILED(DosFindEntry(&e, 0, p)))
        return 1;
    /* leeres Stammverzeichnis oder leeres Unterverzeichnis: ueber CD pruefen;
       zurueck auf das Verzeichnis des Laufwerks von p (nicht des aktuellen,
       sonst blieb "DIR D:\\X" auf D:\\X stehen) */
    if (p[1] == ':' ? DosQCurDirD(up(p[0]) - 'A', cur) : DosQCurDir(cur))
        return 0;
    if (!FAPI_FAILED(DosChDir(p))) {
        DosChDir(cur);
        return 1;
    }
    return 0;
}

static char cbuf[4096];                 /* Kopieren, Stapeldatei laden */

/* Datum/Uhrzeit einer Datei (Eintrag im Verzeichnis); 0 = gefunden */
static int file_stamp(const char *path, unsigned short *date, unsigned short *time)
{
    static struct fapi_dirent e;
    static char dir[FAPI_PATHLEN];
    char *nm = base_name((char *)path);
    unsigned dl = (unsigned)(nm - path), n;
    for (n = 0; n < dl; n++)
        dir[n] = path[n];
    dir[dl] = 0;
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dl ? dir : 0)); n++)
        if (same_path(nm, e.name)) {
            *date = e.date;
            *time = e.time;
            return 0;
        }
    return -1;
}

/* Antwort auf eine Frage: Taste, bei "ECHO J| DEL *.*" oder "< DATEI" aus
   der Eingabe (am Ende der Eingabe Esc) */
static char key_in(void)
{
    char c;
    if (DosQHandType(STDIN) == HT_CONSOLE)
        return up((char)KbdCharIn());
    do
        if (DosRead(STDIN, &c, 1) != 1)
            return 27;
    while (c == '\r' || c == '\n' || c == ' ');
    return up(c);
}

/* Liste von Dateinamen: wer beim Durchgehen eines Verzeichnisses Dateien
   loescht, umbenennt oder anlegt, verschiebt die Nummern fuer DosFindEntry
   (FOR %F IN (*.TMP) DO DEL %F liess jede zweite stehen). Segmente zu
   4 KB, vorn der Selektor des naechsten, hinten ein leerer Name */
#define NLSZ 4096
struct nlist {
    unsigned sel, pos;
};

static int nl_next(struct nlist *l, char *out)
{
    char __far *s;
    unsigned n;
    while (l->sel) {
        s = MK_FP(l->sel, 0);
        for (n = 0; (out[n] = s[l->pos + n]) != 0; n++)
            ;
        if (n) {
            l->pos += n + 1;
            return 1;
        }
        n = *(unsigned __far *)s;
        DosFreeSeg(l->sel);
        l->sel = n;
        l->pos = sizeof(unsigned);
    }
    return 0;
}

/* Eintraege in dir, die zu pat passen, ohne Attribute no, mit allen aus
   need, nie . und ..; 0 = kein Speicher (gemeldet, Liste leer) */
static int nl_make(struct nlist *l, const char *dir, const char *pat,
                   unsigned no, unsigned need)
{
    static struct fapi_dirent e;
    char __far *s = 0;
    unsigned n, k, o = NLSZ, sel, len;

    l->sel = 0;
    l->pos = sizeof(unsigned);
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, *dir ? dir : 0)); n++) {
        if ((e.attr & no) || (e.attr & need) != need || !match(e.name, pat) ||
            (e.name[0] == '.' && (!e.name[1] || (e.name[1] == '.' && !e.name[2]))))
            continue;
        len = slen(e.name) + 1;
        if (o + len >= NLSZ) {
            sel = DosAllocSeg(NLSZ);
            if (FAPI_FAILED(sel) || !sel) {
                eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
                while (nl_next(l, e.name))
                    ;
                return 0;
            }
            if (s)
                *(unsigned __far *)s = sel;
            else
                l->sel = sel;
            s = MK_FP(sel, 0);
            *(unsigned __far *)s = 0;
            o = sizeof(unsigned);
        }
        for (k = 0; k < len; k++)
            s[o++] = e.name[k];
        s[o] = 0;
    }
    return 1;
}

static int copy_data(unsigned hs, unsigned hd);
static int exists(const char *p);
static unsigned char cp_ask, cp_all, cp_verify, cp_asrc, cp_adst;
static unsigned char cp_sync;           /* erst fertig, wenn die Kopie auf der
                                           Platte ist                       */

#ifdef FAPI32                           /* 6.x: kein Platz mehr in CMD.EXE */
/* COPY x NUL: ein Geraet laesst sich nicht ueberschreiben */
static int is_device(const char *p)
{
    char b[5];
    unsigned n;
    p = base_name((char *)p);
    for (n = 0; p[n] && p[n] != '.' && p[n] != ':'; n++) {
        if (n == 4)
            return 0;
        b[n] = p[n];
    }
    b[n] = 0;
    if (n == 4 && b[3] >= '1' && b[3] <= '9') {
        b[3] = 0;
        return same(b, "COM") || same(b, "LPT");
    }
    return same(b, "NUL") || same(b, "CON") || same(b, "PRN") || same(b, "AUX");
}
#else
#define is_device(p) 0
#endif

/* eine Datei kopieren, Datum/Uhrzeit wie die Quelle (MS-DOS);
   0 = ok, 1 = uebersprungen (Rueckfrage), -1 = Fehler */
#ifndef FAPI32
/* FAPI-Aufruf mit DS = sel, wie in util.c copy_file */
unsigned fapi_far(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux fapi_far = \
    0x1E 0xFF 0x36 0x04 0x00 0xFF 0x36 0x02 0x00 0x8E 0xDE 0x89 0xE6 \
    0x36 0xFF 0x1C 0x83 0xC4 0x04 0x1F \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] __value [__ax] \
    __modify [__bx __cx __dx __si];
#define XBIG 16384U                     /* ein Auftrag ans Netzlaufwerk    */
#else
#define fapi_far(f, s, a, b, c) 0       /* seg bleibt 0 */
#endif

static int copy_one(const char *src, const char *dst)
{
    static struct fapi_finfo fi;
    unsigned hs, hd, n, w, k, m = 0, seg = 0;

    if (same_path(src, dst)) {
        eputs("Datei kann nicht auf sich selbst kopiert werden.\n");
        return -1;
    }
    if (cp_ask && !cp_all && !is_device(dst) && exists(dst)) {  /* wie MS-DOS 6.2         */
        char c;
        puts("\x9A" "berschreiben von ");
        puts(dst);
        puts(" (Ja/Nein/Alle)? ");
        do
            c = key_in();
        while (c != 'J' && c != 'Y' && c != 'N' && c != 'A' && c != 27);
        putc(c == 27 ? 'N' : c);
        puts("\n");
        if (c == 'A')
            cp_all = 1;
        else if (c != 'J' && c != 'Y')
            return 1;
    }
    hs = DosOpen(src);
    if (FAPI_FAILED(hs)) {
        file_error(hs == FAPI_ERR_NOTREADY ? hs : FAPI_ERROR);
        return -1;
    }
    hd = DosCreate(dst);
    if (FAPI_FAILED(hd)) {
        DosClose(hs);
        file_error(hd);
        return -1;
    }
    while ((n = seg ? fapi_far(FAPI_READ, seg, hs, 0, m) :
                DosRead(hs, cbuf, sizeof(cbuf))) != 0) {
        int eof = 0;
        if (FAPI_FAILED(n)) {
            eputs("Lesefehler.\n");
            n = FAPI_ERROR;
            break;
        }
        if (cp_asrc)                            /* /A: Text bis ^Z       */
            for (k = 0; k < n; k++)
                if (cbuf[k] == 0x1A) {
                    n = k;
                    eof = 1;
                    break;
                }
        w = seg ? fapi_far(FAPI_WRITE, seg, hd, 0, n) : n ? DosWrite(hd, cbuf, n) : 0;
        if (FAPI_FAILED(w) || w != n) {
            file_error(FAPI_FAILED(w) ? w : FAPI_ERR_FULL);
            n = FAPI_ERROR;
            break;
        }
        if (eof) {
            n = 0;
            break;
        }
#ifndef FAPI32
        if (seg)
            m = XBIG;
        else if (!m && !cp_asrc && n == sizeof(cbuf)) {
            m = XBIG - sizeof(cbuf);
            seg = DosAllocSeg(XBIG);
            if (FAPI_FAILED(seg))
                seg = 0;
        }
#endif
    }
    if (seg)
        DosFreeSeg(seg);
    if (!FAPI_FAILED(n) && cp_adst) {           /* Ziel /A: ^Z anhaengen  */
        cbuf[0] = 0x1A;
        DosWrite(hd, cbuf, 1);
    }
    DosClose(hs);
    k = cp_sync && !FAPI_FAILED(n) ? DosBufReset(hd) : 0;
    w = DosClose(hd);
    if (FAPI_FAILED(k))
        w = k;
    if (FAPI_FAILED(w) && !FAPI_FAILED(n))
        file_error(w);
    if (FAPI_FAILED(n) || FAPI_FAILED(w)) {
        DosDelete(dst);                         /* halbe Datei weg      */
        return -1;
    }
    if (file_stamp(src, &fi.date, &fi.time) == 0) {
        fi.mask = 2;
        DosSetFInfo((char *)dst, &fi);
    }
    if (cp_verify && !cp_asrc && !cp_adst) {    /* /V: zuruecklesen       */
        unsigned m, bad = 0;
        hs = DosOpen(src);
        hd = DosOpen(dst);
        if (FAPI_FAILED(hs) || FAPI_FAILED(hd))
            bad = 1;
        while (!bad) {
            n = DosRead(hs, cbuf, 2048);
            m = DosRead(hd, cbuf + 2048, 2048);
            if (n != m || FAPI_FAILED(n)) {
                bad = 1;
                break;
            }
            if (!n)
                break;
            for (k = 0; k < n; k++)
                if (cbuf[k] != cbuf[2048 + k]) {
                    bad = 1;
                    break;
                }
        }
        if (!FAPI_FAILED(hs))
            DosClose(hs);
        if (!FAPI_FAILED(hd))
            DosClose(hd);
        if (bad) {
            puts(dst);
            puts(": \x9A" "berpr\x81" "fung fehlgeschlagen.\n");
            return -1;
        }
    }
    return 0;
}

/* Inhalt von hs an hd anhaengen; 0 = ok */
static int copy_data(unsigned hs, unsigned hd)
{
    unsigned n, w;
    while ((n = DosRead(hs, cbuf, sizeof(cbuf))) != 0) {
        if (FAPI_FAILED(n)) {
            eputs("Lesefehler.\n");
            return -1;
        }
        w = DosWrite(hd, cbuf, n);
        if (FAPI_FAILED(w) || w != n) {
            file_error(FAPI_FAILED(w) ? w : FAPI_ERR_FULL);
            return -1;
        }
    }
    return 0;
}

/* COPY A+B[+C] [Ziel]: ohne Ziel wird an A angehaengt (wie MS-DOS) */
static void copy_concat(char *list, char *dst)
{
    static char part[FAPI_PATHLEN];
    char *p = list, *q;
    unsigned hd, hs, k, n = 0;

    for (q = list; *q && *q != '+'; q++)
        ;
    k = (unsigned)(q - list);
    if (dst[0] && is_dir(dst)) {                /* Ziel X: = X:\erste     */
        for (n = 0; n < k; n++)
            part[n] = list[n];
        part[k] = 0;
        scopy(cbuf, dst, FAPI_PATHLEN);
        join(dst, cbuf, slen(cbuf), base_name(part));
    }
    if (dst[0]) {                               /* A+B A = anhaengen      */
        for (n = 0; n < k && up(list[n]) == up(dst[n]); n++)
            ;
        if (n == k && !dst[n])
            dst[0] = 0;
    }
    if (!dst[0]) {                              /* an die erste anhaengen */
        for (n = 0; n < k; n++)
            dst[n] = list[n];
        dst[k] = 0;
        hd = DosAppend(dst);
        p = *q ? q + 1 : q;
    } else {
        for (q = list; *q; ) {                  /* A+B B: B waere weg     */
            for (k = 0; *q && *q != '+'; q++)
                if (k < sizeof(part) - 1)
                    part[k++] = *q;
            part[k] = 0;
            if (*q)
                q++;
            if (same_path(part, dst)) {
                eputs("Datei kann nicht auf sich selbst kopiert werden.\n");
                errorlevel = 1;
                return;
            }
        }
        hd = DosCreate(dst);
    }
    if (FAPI_FAILED(hd)) {
        file_error(hd);
        return;
    }
    n = 0;
    while (*p) {
        for (q = p, k = 0; *q && *q != '+' && k < sizeof(part) - 1; q++)
            part[k++] = *q;
        part[k] = 0;
        p = *q ? q + 1 : q;
        if (!k)
            continue;
        if (same_path(part, dst)) {
            eputs("Datei kann nicht auf sich selbst kopiert werden.\n");
            continue;
        }
        hs = DosOpen(part);
        if (FAPI_FAILED(hs)) {
            puts(part);
            eputs(": Datei nicht gefunden.\n");
            continue;
        }
        puts(part);
        puts("\n");
        k = copy_data(hs, hd);
        DosClose(hs);
        if (k)
            break;
        n++;
    }
    DosClose(hd);
    put_numx(n ? 1 : 0, 8, 0);
    puts(" Datei(en) kopiert\n");
}

static unsigned slen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}


/* ---- Hilfen fuer FOR /R, DEL /S, FOR /F, SET /A, SET /E --------------- */
static int execute_line(char *l);
static unsigned char dir_s_show;        /* DEL /S: Geloeschtes melden    */

static char cbuf[4096];
#ifndef FAPI32
#define MNT_BUF cbuf
#include "mnt.c"
#endif

/* Haengt an p ein Laufwerk (MOUNT=, JOIN)? Melden; DEL /S laesst es aus */
static int at_mount(const char *p)
{
    if (mounted(p) != 1)
        return 0;
    puts(p);
    puts(": Laufwerk eingeh\x84ngt, bleibt erhalten.\n");
    return 1;
}

/* alle Verzeichnisse ab root (root zuerst, dann Tiefe zuerst in der
   Reihenfolge des Verzeichnisses); cb(dir) == 0 bricht ab. Eigener
   Stapel je Aufruf (cb darf selbst wieder einen Baum ablaufen). */
#define TW_SLOT FAPI_PATHLEN
#define TW_MAX  (65535U / TW_SLOT - 1)          /* letzter Platz: aktuell */
static int tree_walk(const char *root, int (*cb)(const char *dir))
{
    static struct fapi_dirent e;
    static char cur[FAPI_PATHLEN];
    unsigned sel, n = 1, i, k, a, b, rc = 1, n0 = 0;
    char __far *s, __far *c;

    sel = DosAllocSeg(0);
    if (FAPI_FAILED(sel) || !sel) {
        eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
        return 0;
    }
    s = MK_FP(sel, 0);
    c = MK_FP(sel, TW_MAX * TW_SLOT);
    for (k = 0; root[k] && k < TW_SLOT - 1; k++)
        s[k] = root[k];
    s[k] = 0;
    while (n) {
        n--;
        for (k = 0; (c[k] = s[n * TW_SLOT + k]) != 0; k++)
            ;
        for (k = 0; (cur[k] = c[k]) != 0; k++)
            ;
        if (dir_s_show && n0 && at_mount(cur))
            continue;                           /* DEL /S: Laufwerk bleibt */
        n0 = 1;
        if (!cb(cur)) {
            rc = 0;
            break;
        }
        for (k = 0; (cur[k] = c[k]) != 0; k++)    /* cb kann cur aendern */
            ;
        a = n;
        for (i = 0; !FAPI_FAILED(DosFindEntry(&e, i, cur[0] ? cur : 0)); i++) {
            char __far *d;
            if (!(e.attr & 0x10) || (e.attr & 0x06) || (e.name[0] == '.' &&
                (!e.name[1] || (e.name[1] == '.' && !e.name[2]))))
                continue;
            if (n >= TW_MAX)
                break;
            d = s + n * TW_SLOT;
            for (k = 0; cur[k] && k < TW_SLOT - 2; k++)
                d[k] = cur[k];
            if (k && cur[k - 1] != '\\' && cur[k - 1] != ':')
                d[k++] = '\\';
            for (b = 0; e.name[b] && k < TW_SLOT - 1; b++)
                d[k++] = e.name[b];
            d[k] = 0;
            n++;
        }
        for (b = n ? n - 1 : 0; a < b; a++, b--)  /* umdrehen: erstes zuerst */
            for (k = 0; k < TW_SLOT; k++) {
                char x = s[a * TW_SLOT + k];
                s[a * TW_SLOT + k] = s[b * TW_SLOT + k];
                s[b * TW_SLOT + k] = x;
            }
    }
    DosFreeSeg(sel);
    return rc;
}

/* Befehl ausfuehren, Ausgabe in eine Datei in %TEMP% (name: FAPI_PATHLEN,
   l: Zeilenpuffer CMDLEN); 0 = keine Ausgabedatei */
static int capture(const char *cmd, char *name, char *l)
{
    static unsigned cap_n;
    unsigned k, i;
    if (FAPI_FAILED(DosGetEnv("TEMP", name, FAPI_PATHLEN - 16)) || !name[0])
        scopy(name, "C:\\", FAPI_PATHLEN);
    k = slen(name);
    if (k && name[k - 1] != '\\')
        name[k++] = '\\';
    scopy(name + k, "CMDCAP0.TMP", FAPI_PATHLEN - k);
    name[k + 6] = (char)('0' + cap_n++ % 10);
    for (i = 0; cmd[i] && i + slen(name) < CMDLEN - 4; i++)
        l[i] = cmd[i];
    l[i++] = ' ';
    l[i++] = '>';
    l[i++] = ' ';
    for (k = 0; name[k]; k++)
        l[i++] = name[k];
    l[i] = 0;
    execute_line(l);
    return exists(name);
}

/* 32 Bit ohne Hilfsroutinen der Laufzeit (__I4M/__U4D) */
static unsigned long umul32(unsigned long a, unsigned long b)
{
    unsigned long r = 0;
    while (b) {
        if (b & 1)
            r += a;
        a <<= 1;
        b >>= 1;
    }
    return r;
}

static unsigned long udiv32(unsigned long a, unsigned long b, unsigned long *rem)
{
    unsigned long q = 0, r = 0, bit = 0x80000000UL;
    while (bit) {
        r = (r << 1) | ((a & bit) ? 1 : 0);
        if (r >= b) {
            r -= b;
            q |= bit;
        }
        bit >>= 1;
    }
    if (rem)
        *rem = r;
    return q;
}

static void ltostr(long v, char *o)
{
    static const unsigned long pw[] = { 1000000000UL, 100000000UL, 10000000UL,
        1000000UL, 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned long u = (unsigned long)v;
    unsigned i, d, started = 0;
    if (v < 0) {
        *o++ = '-';
        u = 0UL - u;
    }
    for (i = 0; i < 10; i++) {
        for (d = 0; u >= pw[i]; d++)
            u -= pw[i];
        if (d || started || i == 9) {
            *o++ = (char)('0' + d);
            started = 1;
        }
    }
    *o = 0;
}

/* Zahl wie NT: 0x.. hex, 0.. oktal, sonst dezimal; *pp hinter die Zahl */
static long strtol_(const char **pp)
{
    const char *p = *pp;
    unsigned long v = 0;
    int neg = 0;
    if (*p == '-' || *p == '+')
        neg = *p++ == '-';
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        for (p += 2; ; p++) {
            unsigned d = *p >= '0' && *p <= '9' ? *p - '0' :
                         up(*p) >= 'A' && up(*p) <= 'F' ? up(*p) - 'A' + 10 : 99;
            if (d > 15)
                break;
            v = (v << 4) | d;
        }
    } else if (p[0] == '0')
        for (; *p >= '0' && *p <= '7'; p++)
            v = (v << 3) | (unsigned)(*p - '0');
    else
        for (; *p >= '0' && *p <= '9'; p++)
            v = (v << 3) + (v << 1) + (unsigned)(*p - '0');
    *pp = p;
    return neg ? -(long)v : (long)v;
}

static int is_num(const char *s)
{
    const char *p = s;
    if (*p == '-' || *p == '+')
        p++;
    if (*p < '0' || *p > '9')
        return 0;
    strtol_(&s);
    return *s == 0;
}

static void ren_pat(const char *name, const char *pat, char *o);
static void cmd_copy(char *arg)
{
    static char name[FAPI_PATHLEN], nname[FAPI_PATHLEN], npat[FAPI_PATHLEN];
    static char src[FAPI_PATHLEN], dst[FAPI_PATHLEN], from[FAPI_PATHLEN],
                to[FAPI_PATHLEN], sdir[FAPI_PATHLEN];
    char *pat;
    unsigned n, count = 0, dl, werr;
    int r;
    struct nlist l;
    char *dp;                                   /* Zielmuster (*.BAK)       */

    {                                           /* "A + B" -> "A+B"     */
        char *r = arg, *w = arg;
        for (; *r; r++) {
            if (*r == ' ' && (r[1] == '+' || (w > arg && w[-1] == '+')))
                continue;
            *w++ = *r;
        }
        *w = 0;
    }
    {                                           /* Schalter, zwei Namen  */
        static char cc[64];
        char *w;
        int nf = 0, asc = 0, pass;
        cp_ask = bdepth == 0;                   /* MS-DOS 6.2: in Stapel-
                                                   dateien ohne Rueckfrage */
        cp_all = cp_verify = cp_asrc = cp_adst = 0;
        src[0] = dst[0] = 0;
        if (FAPI_FAILED(DosGetEnv("COPYCMD", cc, sizeof(cc))))
            cc[0] = 0;
        for (pass = 0; pass < 2; pass++)
        for (w = sw_split(pass ? arg : cc); *w; w = next_word(w)) {
            if (*w == '/') {
                if (same(w, "/Y"))
                    cp_ask = 0;
                else if (same(w, "/-Y"))
                    cp_ask = 1;
                else if (same(w, "/V"))
                    cp_verify = 1;
                else if (same(w, "/A"))
                    asc = 1;
                else if (same(w, "/B"))
                    asc = 0;
                else if (pass) {
                    static char sw[16];
                    word(w, sw, sizeof(sw));
                    eputs("Ung\x81ltiger Schalter - ");
                    eputs(sw);
                    eputs("\n");
                    return;
                }
                if (nf == 1)
                    cp_asrc = (unsigned char)asc;
                else if (nf == 2)
                    cp_adst = (unsigned char)asc;
                continue;
            }
            if (!pass)
                continue;
            if (nf == 0) {
                word(w, src, sizeof(src));
                cp_asrc = (unsigned char)asc;
            } else if (nf == 1) {
                word(w, dst, sizeof(dst));
                cp_adst = (unsigned char)asc;
            }
            nf++;
        }
    }
    if (!src[0]) {
        eputs("Syntax: COPY [/Y|/-Y] [/V] [/A|/B] Quelle [/A|/B] [Ziel [/A|/B]]\n"
             "        COPY A+B [Ziel]\n");
        return;
    }
    for (n = 0; src[n] && src[n] != '+'; n++)
        ;
    /* Platten beschreibt der Kernel verzoegert: am Ende alles schreiben und
       nachsehen, ob etwas verloren ging */
    werr = DosBufReset(BUFR_COUNT);
    if (src[n]) {                               /* Verketten            */
        copy_concat(src, dst);
        if (DosBufReset(BUFR_COUNT) != werr) {
            file_error(FAPI_ERR_WRITE);
            errorlevel = 1;
        }
        return;
    }
    pat = base_name(src);
    dl = (unsigned)(pat - src);
    if (!has_wild(pat) && is_dir(src)) {        /* COPY VERZ = VERZ\*.* */
        dl = slen(src);
        pat = "*.*";
    }
    for (n = 0; n < dl; n++)
        sdir[n] = src[n];
    sdir[dl] = 0;

    dp = 0;                                     /* COPY *.TXT *.BAK, wie REN */
    if (has_wild(dst)) {
        dp = base_name(dst);
        scopy(npat, dp, sizeof(npat));
        *dp = 0;
        dp = npat;
    }
    if (has_wild(pat)) {
        if (!is_dir(dst)) {
            puts("Bei mehreren Dateien muss das Ziel ein Verzeichnis sein.\n");
            return;
        }
        nl_make(&l, sdir, pat, 0x16, 0);        /* ohne Ordner, versteckte   */
        while (nl_next(&l, name)) {
            join(from, sdir, dl, name);
            puts(name);
            puts("\n");
            if (dp)
                ren_pat(name, dp, nname);
            join(to, dst, slen(dst), dp ? nname : name);
            r = copy_one(from, to);
            if (r < 0)
                break;
            if (r == 0)
                count++;
        }
        while (nl_next(&l, name))               /* nach einem Fehler: Rest   */
            ;
    } else {
        if (dp) {
            ren_pat(pat, dp, name);
            join(to, dst, slen(dst), name);
        } else if (is_dir(dst))
            join(to, dst, slen(dst), pat);
        else
            join(to, "", 0, dst);
        cp_sync = 1;                            /* nur eine: fehlt etwas, */
        if (copy_one(src, to) == 0)             /* loescht copy_one sie   */
            count = 1;
        cp_sync = 0;
    }
    if (DosBufReset(BUFR_COUNT) != werr) {
        if (count)                              /* 0: schon gemeldet      */
            file_error(FAPI_ERR_WRITE);
        errorlevel = 1;
    }
    put_numx(count, 8, 0);
    puts(" Datei(en) kopiert\n");
}

static int confirm(const char *q)
{
    char c;
    puts(q);
    c = key_in();
    putc(c == 27 ? 'N' : c);
    puts("\n");
    return c == 'J' || c == 'Y';
}

static unsigned char del_p;             /* DEL /P: je Datei fragen       */
static char del_pat[FAPI_PATHLEN];
static unsigned del_count;

/* alle zum Muster passenden Dateien in dir loeschen (Baumgang: immer 1) */
static int del_in(const char *dir)
{
    static struct fapi_dirent e;
    static char f[FAPI_PATHLEN];
    unsigned n, r, dl = slen(dir);
    for (n = 0; !FAPI_FAILED(DosFindEntry(&e, n, dl ? dir : 0)); ) {
        if ((e.attr & 0x16) || !match(e.name, del_pat)) {
            n++;
            continue;
        }
        join(f, dir, dl, e.name);
        if (del_p) {
            puts(f);
            if (!confirm(", L\x94schen (J/N)? ")) {
                n++;
                continue;
            }
        }
        r = DosDelete(f);
        if (r) {
            puts(f);
            puts(": ");
            file_error(r);
            n++;
        } else {
            del_count++;                        /* Eintrag ist weg: n bleibt */
            if (dir_s_show) {
                puts("Gel\x94scht: ");
                puts(f);
                puts("\n");
            }
        }
    }
    return 1;
}

/* DEL/ERASE [/P] [/Q] [/S] Datei - /P fragt je Datei, /Q ohne Rueckfrage
   bei *.*, /S auch in allen Unterverzeichnissen (wie NT) */
static void cmd_del(char *arg)
{
    static char p[FAPI_PATHLEN], dir[FAPI_PATHLEN], f[FAPI_PATHLEN];
    char *pat, *w;
    unsigned n, dl, r;
    int q = 0, s = 0;

    p[0] = 0;
    del_p = 0;
    for (w = sw_split(arg); *w; w = next_word(w)) {
        if (same(w, "/P"))
            del_p = 1;
        else if (same(w, "/Q"))
            q = 1;
        else if (same(w, "/S"))
            s = 1;
        else if (*w == '/') {
            static char sw[16];
            word(w, sw, sizeof(sw));
            eputs("Ung\x81ltiger Schalter - ");
            eputs(sw);
            eputs("\n");
            return;
        } else if (!p[0])
            word(w, p, sizeof(p));
    }
    if (!p[0]) {
        eputs("Syntax: DEL [/P] [/Q] [/S] Datei (auch * und ?)\n");
        return;
    }
    if (!has_wild(p) && DosReadLink(p, dir) == 0)
        s = 0;                                  /* Link: nur er selbst   */
    else if (!has_wild(p) && is_dir(p)) {       /* DEL VERZ = VERZ\*.*  */
        join(f, p, slen(p), "*.*");
        join(p, "", 0, f);
    }
    pat = base_name(p);
    dl = (unsigned)(pat - p);
    for (n = 0; n < dl; n++)
        dir[n] = p[n];
    dir[dl] = 0;
    if (dl > 1 && dir[dl - 1] == '\\' && dir[dl - 2] != ':')
        dir[dl - 1] = 0;                        /* "X\" -> "X" (Baumgang)   */
    if (!has_wild(pat) && !s && !del_p) {
        r = DosDelete(p);
        if (r)
            file_error(r);
        return;
    }
    if (!q && !del_p && match("A.B", pat) && match("XYZ.Q", pat) && match("Z", pat) &&
        !confirm("Alle Dateien im Verzeichnis werden gel\x94scht! Sind Sie sicher (J/N)? "))
        return;
    scopy(del_pat, pat, sizeof(del_pat));
    del_count = 0;
    dir_s_show = (unsigned char)s;
    if (s)
        tree_walk(dir, del_in);
    else
        del_in(dir);
    dir_s_show = 0;
    if (!del_count && !del_p)
        puts("Keine Datei gefunden.\n");
}

static void cmd_md(char *arg, int rd)
{
    static char p[FAPI_PATHLEN];
    unsigned r;
    if (!*arg) {
        puts(rd ? "Syntax: RD Verzeichnis\n" : "Syntax: MD Verzeichnis\n");
        return;
    }
    word(arg, p, sizeof(p));
    r = rd ? DosRmDir(p) : DosMkDir(p);
    if (r == FAPI_ERR_DENIED && rd)
        eputs("Verzeichnis ist nicht leer.\n");
    else if (r && !rd && r != FAPI_ERR_NOTREADY)
        eputs("Verzeichnis kann nicht erstellt werden.\n");  /* wie MS-DOS */
    else if (r)
        file_error(r);
}

/* Muster des neuen Namens auf einen Namen anwenden (REN *.TXT *.BAK,
   wie MS-DOS: ? nimmt das Zeichen an der Stelle, * den Rest des Teils) */
static void ren_part(const char *n, unsigned nl, const char *p, unsigned pl,
                     char *o, unsigned *k)
{
    unsigned i;
    for (i = 0; i < pl && p[i] != '*'; i++)
        if (*k >= FAPI_PATHLEN - 2)
            return;
        else if (p[i] != '?')
            o[(*k)++] = p[i];
        else if (i < nl)
            o[(*k)++] = n[i];
    if (i < pl)
        for (; i < nl && *k < FAPI_PATHLEN - 2; i++)
            o[(*k)++] = n[i];
}

static void ren_pat(const char *name, const char *pat, char *o)
{
    unsigned nd = slen(name), pd = slen(pat), nl = nd, pl = pd, k = 0, i;
    for (i = 0; name[i]; i++)
        if (name[i] == '.')
            nd = i;
    for (i = 0; pat[i]; i++)
        if (pat[i] == '.')
            pd = i;
    ren_part(name, nd, pat, pd, o, &k);
    if (pd < pl) {
        o[k++] = '.';
        ren_part(nd < nl ? name + nd + 1 : "", nd < nl ? nl - nd - 1 : 0,
                 pat + pd + 1, pl - pd - 1, o, &k);
    }
    o[k] = 0;
}

static void cmd_ren(char *arg)
{
    static char from[FAPI_PATHLEN], name[FAPI_PATHLEN], to[FAPI_PATHLEN];
    static char nn[FAPI_PATHLEN], dst[FAPI_PATHLEN], pt[FAPI_PATHLEN], old[FAPI_PATHLEN];
    struct nlist l;
    unsigned r, dl, used = 0, k;
    char *pat;
    word(arg, from, sizeof(from));
    word(next_word(arg), name, sizeof(name));
    if (!from[0] || !name[0]) {
        eputs("Syntax: REN Datei Neuer_Name (auch * und ?)\n");
        return;
    }
    if (base_name(name) != name) {
        puts("Der neue Name darf keinen Pfad enthalten.\n");
        return;
    }
    pat = base_name(from);
    dl = (unsigned)(pat - from);
    if (!has_wild(pat)) {
        ren_pat(pat, name, nn);                 /* auch REN A.TXT *.BAK      */
        join(to, from, dl, nn);
        r = DosMove(from, to);
        if (r)
            file_error(r);
        return;
    }
    for (k = 0; pat[k] && k < sizeof(pt) - 1; k++)
        pt[k] = pat[k];                 /* Muster sichern, from = Verzeichnis */
    pt[k] = 0;
    pat = pt;
    from[dl] = 0;
    if (!nl_make(&l, from, pat, 0x0E, 0))
        return;
    while (nl_next(&l, old)) {
        used = 1;
        ren_pat(old, name, nn);
        join(to, from, dl, old);
        join(dst, from, dl, nn);
        r = DosMove(to, dst);
        if (r) {
            puts(old);
            puts(": ");
            file_error(r);
        }
    }
    if (!used)
        puts("Keine Datei gefunden.\n");
}

/* Der Text steht in CMDHELP.EXE (CMD.EXE ist fast voll); ohne PATH, z. B.
   im Notstart, auf dem aktuellen Laufwerk */
static int run_program(char *cmd, int sync, int call);
static int exists(const char *p);
static void cmd_help(void)
{
    static char h1[] = "\\DOS\\" CMD_SUB "CMDHELP.EXE", h2[] = "CMDHELP";
    run_program(exists(h1) ? h1 : h2, 1, 0);
}

/* ---- VOL, DATE, TIME -------------------------------------------------- */
static void hex4(unsigned v)
{
    int i;
    for (i = 12; i >= 0; i -= 4)
        putc("0123456789ABCDEF"[(v >> i) & 15]);
}

static void cmd_vol(char *arg)
{
    static struct fapi_label lb;
    unsigned d = DosQCurDisk(), n;
    if (arg[0] && arg[1] == ':')
        d = (unsigned)(up(arg[0]) - 'A');
    if ((n = DosLabel(d, &lb, 0)) != 0) {
        if (n == FAPI_ERR_NOTREADY || n == FAPI_ERR_NOFS)
            not_ready_d(d);
        else
            eputs("Ung\x81ltiges Laufwerk.\n");
        return;
    }
    puts(" Datentr\x84ger in Laufwerk ");
    putc((char)('A' + d));
    puts(lb.label[0] ? " ist " : " hat keine Bezeichnung");
    puts(lb.label);
    puts("\n");
    if (lb.serial) {
        puts(" Datentr\x84gernummer: ");
        hex4((unsigned)(lb.serial >> 16));
        putc('-');
        hex4((unsigned)lb.serial);
        puts("\n");
    }
}

/* Zahlen aus "12.10.26" oder "16:05:30" -> v[0..2]; -> Anzahl */
static int nums(const char *p, unsigned *v)
{
    int n = 0;
    while (*p == ' ')
        p++;
    while (n < 3 && *p >= '0' && *p <= '9') {
        v[n] = 0;
        while (*p >= '0' && *p <= '9')
            v[n] = v[n] * 10 + (unsigned)(*p++ - '0');
        n++;
        if (*p == '.' || *p == ':' || *p == '-' || *p == '/' || *p == ',')
            p++;
        else
            break;
    }
    return n;
}

static char *ask_line(const char *prompt)
{
    unsigned n;
    puts(prompt);
    n = DosRead(STDIN, buf, sizeof(buf) - 1);
    if (FAPI_FAILED(n))
        n = 0;
    buf[n] = 0;
    for (n = 0; buf[n] && buf[n] != '\r' && buf[n] != '\n'; n++)
        ;
    buf[n] = 0;
    return buf;
}

static void cmd_date(char *arg)
{
    static unsigned short dt[2];
    static const char *wd[] = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
    unsigned v[3], y, m, d, k, j;
    int w;
    char *p = arg;

    ctry_init();
    DosGetDateTime(dt);
    if (p[0] == '/' && up(p[1]) == 'T') {       /* DATE /T: nur ausgeben */
        static char ds_[24];
        d = dt[0] & 31; m = (dt[0] >> 5) & 15; y = 1980 + (dt[0] >> 9);
        k = m < 3 ? y - 1 : y;
        j = m < 3 ? m + 12 : m;
        w = (int)((d + (13 * (j + 1)) / 5 + k % 100 + (k % 100) / 4 + (k / 100) / 4 + 5 * (k / 100)) % 7);
        puts(wd[(w + 6) % 7]);
        putc(' ');
        ctry_date(ds_, dt[0]);
        puts(ds_);
        puts("\n");
        return;
    }
    if (!*p) {
        static char ds_[24];
        d = dt[0] & 31; m = (dt[0] >> 5) & 15; y = 1980 + (dt[0] >> 9);
        k = m < 3 ? y - 1 : y;          /* Wochentag (Zeller)          */
        j = m < 3 ? m + 12 : m;
        w = (int)((d + (13 * (j + 1)) / 5 + k % 100 + (k % 100) / 4 + (k / 100) / 4 + 5 * (k / 100)) % 7);
        puts("Aktuelles Datum: ");
        puts(wd[(w + 6) % 7]);
        putc(' ');
        ctry_date(ds_, dt[0]);
        puts(ds_);
        puts("\nNeues Datum eingeben (");
        ctry_dpat(ds_);
        puts(ds_);
        p = ask_line("): ");
        if (!*p)
            return;
    }
    k = nums(p, v);
    if (k == 3 && ctry.dfmt == 0) {             /* M T J -> T M J        */
        j = v[0]; v[0] = v[1]; v[1] = j;
    } else if (k == 3 && ctry.dfmt == 2) {      /* J M T -> T M J        */
        j = v[0]; v[0] = v[2]; v[2] = j;
    }
    if (k != 3 || v[0] < 1 || v[0] > 31 || v[1] < 1 || v[1] > 12) {
        eputs("Ung\x81ltiges Datum\n");
        return;
    }
    y = v[2] < 100 ? (v[2] < 80 ? 2000 + v[2] : 1900 + v[2]) : v[2];
    if (y < 1980 || y > 2099) {
        eputs("Ung\x81ltiges Datum\n");
        return;
    }
    DosGetDateTime(dt);
    dt[0] = (unsigned short)(((y - 1980) << 9) | (v[1] << 5) | v[0]);
    if (DosSetDateTime(dt))
        eputs("Ung\x81ltiges Datum\n");
}

static void cmd_time(char *arg)
{
    static unsigned short dt[2];
    unsigned v[3];
    int n;
    char *p = arg;

    ctry_init();
    DosGetDateTime(dt);
    if (p[0] == '/' && up(p[1]) == 'T') {       /* TIME /T: nur ausgeben */
        static char ts_[12];
        ctry_time(ts_, dt[1], 0);
        puts(ts_);
        puts("\n");
        return;
    }
    if (!*p) {
        static char ts_[12];
        puts("Aktuelle Uhrzeit: ");
        ctry_time(ts_, dt[1], 1);
        puts(ts_);
        p = ask_line("\nNeue Uhrzeit eingeben: ");
        if (!*p)
            return;
    }
    v[2] = 0;
    n = nums(p, v);
    if (n < 2 || v[0] > 23 || v[1] > 59 || v[2] > 59) {
        eputs("Ung\x81ltige Uhrzeit\n");
        return;
    }
    DosGetDateTime(dt);
    dt[1] = (unsigned short)((v[0] << 11) | (v[1] << 5) | (v[2] >> 1));
    if (DosSetDateTime(dt))
        eputs("Ung\x81ltige Uhrzeit\n");
}

static void cmd_ver(void)
{
    unsigned v = DosGetVersion();
    puts("\nAT-DOS " ATDOS_VER " (alternative Zeitlinie), " CPU_TXT "\n"
         "Build " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE "), FAPI-Version ");
    putc((char)('0' + (v >> 8)));
    putc('.');
    v &= 0xFF;
    if (v >= 100)                       /* 6.10 -> 6.100 (Neben * 10)     */
        putc((char)('0' + v / 100));
    put2(v);
    puts("\n\n");
}

/* ---- Umgebung, Prompt, Programmsuche, Stapeldateien -------------------- */
static int echo_on = 1;
static char pbuf[FAPI_PATHLEN], ebuf[CMDLEN];

static int execute(char *l);
static int execute_line(char *l);
/* Standardausgabe vor der Umleitung der laufenden Zeile (DETACH-Meldung) */
static unsigned con_out = STDOUT;

/* 1 = Datei, 2 = Geraet (NUL, PRN, CON), 0 = fehlt */
static int exists(const char *p)
{
    unsigned h = DosOpen(p), t;
    if (h == FAPI_ERR_INUSE)
        return 1;                       /* da, ein anderer schreibt sie */
    if (FAPI_FAILED(h))
        return 0;
    t = DosQHandType(h);
    DosClose(h);
    return t == HT_FILE ? 1 : 2;
}

/* ---- SET /A: Rechnen wie NT (32 Bit mit Vorzeichen) -------------------
   Vorrang: () ; ! ~ - ; * / % ; + - ; << >> ; & ; ^ ; | ; = *= /= %= += -=
   &= ^= |= <<= >>= ; Komma. Namen sind Umgebungsvariablen (fehlt: 0). */
static const char *sa_p;
static int sa_err;
static long sa_assign(void);

static void sa_sp(void)
{
    while (*sa_p == ' ' || *sa_p == '\t')
        sa_p++;
}

static int sa_isid(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
           (c >= '0' && c <= '9') || (unsigned char)c >= 0x80;
}

static long sa_getvar(const char *n, unsigned nl)
{
    static char nm[64], v[32];
    const char *q = v;
    unsigned i;
    for (i = 0; i < nl && i < sizeof(nm) - 1; i++)
        nm[i] = up(n[i]);
    nm[i] = 0;
    if (FAPI_FAILED(DosGetEnv(nm, v, sizeof(v))))
        return 0;
    while (*q == ' ')
        q++;
    return strtol_(&q);
}

static void sa_setvar(const char *n, unsigned nl, long val)
{
    static char e[96];
    unsigned i;
    for (i = 0; i < nl && i < 60; i++)
        e[i] = up(n[i]);
    e[i++] = '=';
    ltostr(val, e + i);
    if (DosSetEnv(e) == FAPI_ERR_FULL)
        eputs("Kein Platz mehr in der Umgebung.\n");
}

static long sa_mul(long a, long b)
{
    int neg = (a < 0) != (b < 0);
    unsigned long r = umul32(a < 0 ? 0UL - (unsigned long)a : (unsigned long)a,
                             b < 0 ? 0UL - (unsigned long)b : (unsigned long)b);
    return neg ? -(long)r : (long)r;
}

static long sa_div(long a, long b, int mod)
{
    unsigned long q, r;
    if (!b) {
        sa_err = 2;
        return 0;
    }
    q = udiv32(a < 0 ? 0UL - (unsigned long)a : (unsigned long)a,
               b < 0 ? 0UL - (unsigned long)b : (unsigned long)b, &r);
    if (mod)                                    /* Rest: Vorzeichen von a */
        return a < 0 ? -(long)r : (long)r;
    return (a < 0) != (b < 0) ? -(long)q : (long)q;
}

static long sa_unary(void)
{
    long v;
    sa_sp();
    if (*sa_p == '-') {
        sa_p++;
        return -sa_unary();
    }
    if (*sa_p == '+') {
        sa_p++;
        return sa_unary();
    }
    if (*sa_p == '!') {
        sa_p++;
        return !sa_unary();
    }
    if (*sa_p == '~') {
        sa_p++;
        return ~sa_unary();
    }
    if (*sa_p == '(') {
        sa_p++;
        v = sa_assign();
        sa_sp();
        while (*sa_p == ',') {
            sa_p++;
            v = sa_assign();
            sa_sp();
        }
        if (*sa_p != ')')
            sa_err = 1;
        else
            sa_p++;
        return v;
    }
    if (*sa_p >= '0' && *sa_p <= '9')
        return strtol_(&sa_p);
    if (sa_isid(*sa_p)) {
        const char *n = sa_p;
        while (sa_isid(*sa_p))
            sa_p++;
        return sa_getvar(n, (unsigned)(sa_p - n));
    }
    sa_err = 1;
    return 0;
}

static long sa_term(void)
{
    long v = sa_unary(), w;
    for (;;) {
        sa_sp();
        if ((*sa_p == '*' || *sa_p == '/' || *sa_p == '%') && sa_p[1] != '=') {
            char op = *sa_p++;
            w = sa_unary();
            v = op == '*' ? sa_mul(v, w) : sa_div(v, w, op == '%');
        } else
            return v;
    }
}

static long sa_sum(void)
{
    long v = sa_term();
    for (;;) {
        sa_sp();
        if ((*sa_p == '+' || *sa_p == '-') && sa_p[1] != '=') {
            char op = *sa_p++;
            long w = sa_term();
            v = op == '+' ? v + w : v - w;
        } else
            return v;
    }
}

static long sa_shl(long v, long w)
{
    if (w < 0 || w > 31)
        return 0;
    return (long)((unsigned long)v << (unsigned)w);
}

static long sa_shr(long v, long w)
{
    if (w < 0 || w > 31)
        return v < 0 ? -1 : 0;
    return v >> (unsigned)w;
}

static long sa_shift(void)
{
    long v = sa_sum();
    for (;;) {
        sa_sp();
        if ((sa_p[0] == '<' || sa_p[0] == '>') && sa_p[1] == sa_p[0] && sa_p[2] != '=') {
            char op = *sa_p;
            long w;
            sa_p += 2;
            w = sa_sum();
            v = op == '<' ? sa_shl(v, w) : sa_shr(v, w);
        } else
            return v;
    }
}

static long sa_bits(int lvl)                    /* 0 |, 1 ^, 2 & */
{
    static const char ops[3] = { '|', '^', '&' };
    long v = lvl < 2 ? sa_bits(lvl + 1) : sa_shift(), w;
    for (;;) {
        sa_sp();
        if (*sa_p == ops[lvl] && sa_p[1] != '=') {
            sa_p++;
            w = lvl < 2 ? sa_bits(lvl + 1) : sa_shift();
            v = lvl == 0 ? (v | w) : lvl == 1 ? (v ^ w) : (v & w);
        } else
            return v;
    }
}

static long sa_assign(void)
{
    const char *s, *n;
    unsigned nl;
    char op = 0;
    long v, w;
    sa_sp();
    s = sa_p;
    if (sa_isid(*sa_p) && !(*sa_p >= '0' && *sa_p <= '9')) {
        n = sa_p;
        while (sa_isid(*sa_p))
            sa_p++;
        nl = (unsigned)(sa_p - n);
        sa_sp();
        if (sa_p[0] == '=' && sa_p[1] != '=') {
            op = '=';
            sa_p++;
        } else if (sa_p[1] == '=' && (sa_p[0] == '*' || sa_p[0] == '/' ||
                   sa_p[0] == '%' || sa_p[0] == '+' || sa_p[0] == '-' ||
                   sa_p[0] == '&' || sa_p[0] == '^' || sa_p[0] == '|')) {
            op = sa_p[0];
            sa_p += 2;
        } else if ((sa_p[0] == '<' || sa_p[0] == '>') && sa_p[1] == sa_p[0] &&
                   sa_p[2] == '=') {
            op = sa_p[0];
            sa_p += 3;
        }
        if (op) {
            w = sa_assign();
            v = sa_getvar(n, nl);
            switch (op) {
            case '=': v = w; break;
            case '*': v = sa_mul(v, w); break;
            case '/': v = sa_div(v, w, 0); break;
            case '%': v = sa_div(v, w, 1); break;
            case '+': v += w; break;
            case '-': v -= w; break;
            case '&': v &= w; break;
            case '^': v ^= w; break;
            case '|': v |= w; break;
            case '<': v = sa_shl(v, w); break;
            case '>': v = sa_shr(v, w); break;
            }
            if (!sa_err)
                sa_setvar(n, nl, v);
            return v;
        }
        sa_p = s;
    }
    return sa_bits(0);
}

/* SET /A Ausdruck - Ergebnis des letzten Teils (nur an der Eingabe) */
static void set_a(char *x)
{
    static char e[CMDLEN], o[16];
    unsigned i, k;
    long v = 0;
    for (i = k = 0; x[i] && k < sizeof(e) - 1; i++)
        if (x[i] != '"')
            e[k++] = x[i];
    e[k] = 0;
    sa_p = e;
    sa_err = 0;
    for (;;) {
        v = sa_assign();
        sa_sp();
        if (sa_err || *sa_p != ',')
            break;
        sa_p++;
    }
    sa_sp();
    if (!sa_err && *sa_p)
        sa_err = 1;
    if (sa_err) {
        puts(sa_err == 2 ? "Division durch null.\n" : "Ung\x81ltiger Ausdruck.\n");
        errorlevel = 1;
        return;
    }
    errorlevel = 0;
    if (!bdepth) {
        ltostr(v, o);
        puts(o);
        puts("\n");
    }
}

static void cmd_set(char *arg)
{
    static char e[FAPI_ENVSIZE];
    unsigned i, r;
    char *q;

    if (!*arg) {
        for (i = 0; !FAPI_FAILED(DosEnvEntry(i, e, sizeof(e))); i++) {
            puts(e);
            puts("\n");
        }
        return;
    }
    if (same(arg, "/A")) {                      /* SET /A Ausdruck (NT)   */
        set_a(next_word(arg));
        return;
    }
    if (same(arg, "/P") || same(arg, "/E")) {   /* /P Name=Frage, /E Name=Befehl */
        int pe = up(arg[1]) == 'P';
        char *a = next_word(arg), *v;
        for (q = a; *q && *q != '='; q++)
            ;
        if (!*q || q == a) {
            puts(pe ? "Syntax: SET /P Name=[Frage]\n" : "Syntax: SET /E Name=Befehl\n");
            return;
        }
        for (i = 0; a + i <= q && i < sizeof(e) - 2; i++)
            e[i] = a[i];                        /* "NAME="              */
        if (pe) {
            v = ask_line(q + 1);
            if (!*v)
                return;                         /* leer: wie NT unveraendert */
        } else {
            static char tmp[FAPI_PATHLEN], cl[CMDLEN];
            unsigned h, n;
            v = buf;
            buf[0] = 0;
            if (capture(q + 1, tmp, cl)) {
                h = DosOpen(tmp);
                if (!FAPI_FAILED(h)) {
                    n = DosRead(h, buf, sizeof(buf) - 1);
                    DosClose(h);
                    if (FAPI_FAILED(n))
                        n = 0;
                    buf[n] = 0;
                    while (*v == '\r' || *v == '\n')
                        v++;                    /* erste nicht leere Zeile */
                    for (n = 0; v[n] && v[n] != '\r' && v[n] != '\n'; n++)
                        ;
                    v[n] = 0;
                }
                DosDelete(tmp);
            }
        }
        for (r = 0; v[r] && i < sizeof(e) - 1; r++)
            e[i++] = v[r];
        e[i] = 0;
        r = DosSetEnv(e);
        if (r == FAPI_ERR_FULL)
            eputs("Kein Platz mehr in der Umgebung.\n");
        return;
    }
    for (q = arg; *q && *q != '='; q++)
        ;
    if (!*q) {
        eputs("Syntaxfehler.\n");
        return;
    }
    r = DosSetEnv(arg);
    if (r == FAPI_ERR_FULL)
        eputs("Kein Platz mehr in der Umgebung.\n");
    else if (r)
        eputs("Syntaxfehler.\n");
}

/* NAME=arg setzen (PATH, PROMPT); leeres arg loescht */
static void set_var(const char *name, const char *arg)
{
    unsigned i = 0;
    while (*name)
        ebuf[i++] = *name++;
    ebuf[i++] = '=';
    while (*arg && i < CMDLEN - 1)
        ebuf[i++] = *arg++;
    ebuf[i] = 0;
    if (DosSetEnv(ebuf) == FAPI_ERR_FULL)
        eputs("Kein Platz mehr in der Umgebung.\n");
}

static void show_prompt(void)
{
    static char pr[128], cur[FAPI_CURDIRLEN];
    static unsigned short dt[2];
    char *p;

    if (FAPI_FAILED(DosGetEnv("PROMPT", pr, sizeof(pr))))
        pr[0] = 0;
    if (!pr[0]) {
        pr[0] = '$'; pr[1] = 'P'; pr[2] = '$'; pr[3] = 'G'; pr[4] = 0;
    }
    for (p = pr; *p; p++) {
        if (*p != '$' || !p[1]) {
            putc(*p);
            continue;
        }
        switch (up(*++p)) {
        case 'P': DosQCurDir(cur); puts(cur); break;
        case 'N': putc((char)('A' + DosQCurDisk())); break;
        case 'G': putc('>'); break;
        case 'L': putc('<'); break;
        case 'B': putc('|'); break;
        case 'Q': putc('='); break;
        case '$': putc('$'); break;
        case '_': puts("\n"); break;
        case 'H': puts("\b \b"); break;
        case 'V': puts("AT-DOS " ATDOS_VER); break;
        case 'E': putc(27); break;      /* ESC, fuer ANSI-Folgen        */
        case 'D': case 'T': {
            static char pd_[12];
            ctry_init();
            DosGetDateTime(dt);
            if (up(*p) == 'D')
                ctry_date(pd_, dt[0]);
            else
                ctry_time(pd_, dt[1], 1);
            puts(pd_);
            break;
        }
        }
    }
}

/* Programm suchen wie COMMAND.COM: aktuelles Verzeichnis, dann PATH; je
   Verzeichnis .COM, .EXE, .CMD, .BAT (.COM vor .EXE wie bei MS-DOS und
   OS/2: LW.COM startet Lotus Works, nicht LW.EXE). -> 0 nicht gefunden, 1 EXE,
   2 Stapeldatei (.CMD, laeuft hier), 3 COM, 4 .BAT (gehoert ab 6.0 der
   DOS-Box: der Kernel startet sie wie .COM und DOS-.EXE dort) */
static int find_program(const char *w, unsigned wl, char *out)
{
    static const char *const ext[5] = { ".COM", ".EXE", ".CMD", ".BAT", ".PIF" };
    static const char type[5] = { 3, 1, 2, 4, 5 };
    static char dir[FAPI_PATHLEN];
    const char *pp = 0;
    unsigned i, k, n, dl = 0;
    int has_ext = 0, has_path = 0, e;

    for (i = 0; i < wl; i++) {
        if (w[i] == '\\' || w[i] == ':') {
            has_path = 1;
            has_ext = 0;
        } else if (w[i] == '.')
            has_ext = 1;
    }
    if (!has_path && !FAPI_FAILED(DosGetEnv("PATH", pbuf, sizeof(pbuf))))
        pp = pbuf;
    for (;;) {                          /* erst "", dann PATH-Eintraege */
        for (k = 0; k < dl; k++)
            out[k] = dir[k];
        if (dl && out[dl - 1] != '\\' && out[dl - 1] != ':')
            out[k++] = '\\';
        for (i = 0; i < wl && k < FAPI_PATHLEN - 5; i++)
            if (w[i] != '"')            /* "C:\X Y\PROG.EXE"            */
                out[k++] = w[i];
        out[k] = 0;
        if (has_ext) {
            if (exists(out)) {
                for (e = 0; e < 5; e++) {
                    for (i = 0; k > 4 && i < 4 && up(out[k - 4 + i]) == ext[e][i]; i++)
                        ;
                    if (i == 4)
                        return type[e];
                }
                return 1;               /* andere Endung: als EXE versuchen */
            }
        } else
            for (e = 0; e < 5; e++) {
                for (i = 0; i < 4; i++)
                    out[k + i] = ext[e][i];
                out[k + 4] = 0;
                if (exists(out))
                    return type[e];
            }
        if (!pp || !*pp)
            return 0;
        for (n = 0; *pp && *pp != ';' && n < FAPI_PATHLEN - 14; n++)
            dir[n] = *pp++;
        while (*pp == ';')
            pp++;
        dl = n;
        if (dl == 0)
            continue;
    }
}

/* ---- Stapeldateien ----------------------------------------------------- */
#define BMAX 8                          /* CALL x.cmd und CALL :Marke   */
#define NOPOS 0xFFFF
#define BTAIL (FAPI_PATHLEN + BMAX * CMDLEN)
static struct batch {
    unsigned sel, len, pos;
    char     argbuf[FAPI_ARGLEN + FAPI_PATHLEN];
    int      argc, shift;               /* %0..: hintereinander in argbuf */
    unsigned ls;                        /* Anfang der letzten Zeile      */
    unsigned char blk, shared;          /* offene Bloecke; CALL :Marke   */
    char     line[CMDLEN];              /* laufende Zeile                */
} bat[BMAX];                            /* sel: Text, dahinter (BTAIL) voller
                                           Pfad und je Ebene die Argumente */

/* Argument k (0 = Name), auch hinter dem neunten fuer SHIFT */
static const char *b_arg(struct batch *b, unsigned k)
{
    const char *p = b->argbuf;
    if (k >= (unsigned)b->argc)
        return "";
    while (k--)
        p += slen(p) + 1;
    return p;
}

static int batch_stop, batch_abort;
static unsigned char jump;              /* GOTO, EXIT /B: Rest der Zeile und
                                           offene Bloecke verlassen      */
static void line_expand(struct batch *b, const char *in);
static char *blk_T;                     /* Block fuer execute("\4")      */
static int run_chain(char *l);
static int run_program(char *cmd, int sync, int call);
static int confirm(const char *q);
static void endlocal(void);
static unsigned char step;              /* /STEP: AUTOEXEC.CMD zeilenweise (F8) */
static int step_lvl = 1;                /* Stapelebene dafuer (CALL /Y: tiefer) */

/* F8: "Text [J,N]?" - J/Eingabe ja, N nein, Esc ja und keine Fragen mehr */
static int step_ask(const char *t)
{
    unsigned c;
    puts(t);
    puts(" [J,N]? ");
    do
        c = KbdCharIn() & 0xFF;
    while (c != 'j' && c != 'J' && c != 'y' && c != 'Y' && c != 'n' &&
           c != 'N' && c != '\r' && c != 27);
    if (c == 27)
        step = 0;
    c = c == 'n' || c == 'N';
    puts(c ? "N\n" : "J\n");
    return !c;
}
static int nlocal, local_lvl[8];

static void on_break(unsigned sig)
{
    (void)sig;
    break_req = 1;
}

static char __far *bdata(struct batch *b)
{
    return MK_FP(b->sel, 0);
}

/* naechste Zeile nach out; 0 = Ende */
static int batch_line(struct batch *b, char *out)
{
    char __far *d = bdata(b);
    unsigned n = 0;
    b->ls = b->pos;
    if (b->pos >= b->len)
        return 0;
    while (b->pos < b->len && d[b->pos] != '\n' && d[b->pos] != 0x1A) {
        if (d[b->pos] != '\r' && n < CMDLEN - 1)
            out[n++] = d[b->pos];
        b->pos++;
    }
    if (b->pos < b->len && d[b->pos] == 0x1A)
        b->pos = b->len;
    else
        b->pos++;
    out[n] = 0;
    return 1;
}

/* %~nx1 bzw. %~dpi: in steht auf "~", die Variable ist eine von v..v+nv-1.
   -> Text dahinter, m = Zeichen dazwischen als Bits, w = Variable; 0 = nein */
static const char md_ch[] = "FDPNXSZ";
static const char *tilde(const char *in, char v, unsigned nv, unsigned *m, unsigned *w)
{
    const char *k = 0;
    unsigned i, bits = 0;
    for (in++; ; in++) {                /* die letzte moegliche gilt     */
        if (*in >= v && (unsigned)(*in - v) < nv) {
            k = in;
            *m = bits;
            *w = (unsigned)(*in - v);
        }
        for (i = 0; md_ch[i] && md_ch[i] != up(*in); i++)
            ;
        if (!md_ch[i])
            break;
        bits |= 1U << i;
    }
    return k ? k + 1 : 0;
}

static void no_dots(char *out);
static int if_text(const char *a, const char *b, int nocase);
/* Wert ohne Anfuehrungszeichen: f voller Pfad, d Laufwerk, p Ordner, n Name,
   x Endung, z Groesse (s: kurze Namen kennt die FAPI nicht, wie f) */
static const char *tilde_val(const char *v, unsigned m)
{
    static char in[FAPI_PATHLEN], full[FAPI_PATHLEN], o[FAPI_PATHLEN + 14];
    static struct fapi_dirent e;
    unsigned i, b, d, n, k = 0;

    if (*v == '"')
        v++;
    scopy(in, v, sizeof(in));
    n = slen(in);
    if (n && in[n - 1] == '"')
        in[n - 1] = 0;
    if (!m || !in[0])
        return in;
    dir_abs(in, full);
    no_dots(full);
    for (i = b = 0; full[i]; i++)
        if (full[i] == '\\')
            b = i + 1;
    n = i;
    for (d = n; d > b && full[d] != '.'; d--)
        ;
    if (d == b)
        d = n;                          /* keine Endung                  */
    if (m & 0x40) {                     /* z                             */
        i = full[b];
        full[b] = 0;
        scopy(o, full, sizeof(o));
        full[b] = (char)i;
        if (b > 3)
            o[b - 1] = 0;
        for (i = 0; !FAPI_FAILED(DosFindEntry(&e, i, o)); i++)
            if (slen(e.name) == n - b && if_text(e.name, full + b, 1) == 0) {
                ltostr((long)e.size, o);
                k = slen(o);
                break;
            }
        if (k && (m & 0x3F))
            o[k++] = ' ';
        m &= 0x3F;
    }
    if ((m & 0x21) && !(m & 0x1E))
        m |= 0x1E;
    for (i = 0; i < n; i++)
        if (m & (i < 2 ? 2 : i < b ? 4 : i < d ? 8 : 0x10))
            o[k++] = full[i];
    o[k] = 0;
    return o;
}

/* %0..%9, %*, %~nx1, %NAME%, %% ersetzen: in -> ebuf. b = 0: Eingabezeile,
   dort wie bei OS/2 und NT nur %NAME%, Unbekanntes und %% bleiben stehen
   (URLs). ERRORLEVEL und CD, wenn es keine Variablen dieses Namens gibt */
static void expand(struct batch *b, const char *in)
{
    static char val[FAPI_PATHLEN], nm[64];
    unsigned o = 0, k, m;
    const char *s, *q;
    char __far *f;

    while (*in && o < CMDLEN - 1) {
        if (*in != '%') {
            ebuf[o++] = *in++;
            continue;
        }
        in++;
        if (b && *in == '%') {
            ebuf[o++] = '%';
            in++;
        } else if (b && *in >= '0' && *in <= '9') {
            k = (unsigned)(*in++ - '0') + (unsigned)b->shift;
            for (s = b_arg(b, k); *s && o < CMDLEN - 1; )
                ebuf[o++] = *s++;
        } else if (b && *in == '*') {   /* alle, SHIFT aendert nichts (NT) */
            in++;
            f = MK_FP(b->sel, b->len + FAPI_PATHLEN + (unsigned)(b - bat) * CMDLEN);
            while (*f && o < CMDLEN - 1)
                ebuf[o++] = *f++;
        } else if (b && *in == '~' && (q = tilde(in, '0', 10, &m, &k)) != 0) {
            in = q;
            k += (unsigned)b->shift;
            if (!k) {                   /* %~dp0: Datei, wie sie beim Start
                                           hiess, auch nach CD           */
                f = MK_FP(b->sel, b->len);
                for (k = 0; (val[k] = f[k]) != 0; k++)
                    ;
                s = val;
            } else
                s = b_arg(b, k);
            for (s = tilde_val(s, m); *s && o < CMDLEN - 1; )
                ebuf[o++] = *s++;
        } else {
            for (q = in; *q && *q != '%' && *q != ' '; q++)
                ;
            if (*q != '%' || q == in || q - in >= (int)sizeof(nm)) {
                ebuf[o++] = '%';        /* kein Variablenname: so lassen */
                continue;
            }
            for (k = 0; in + k < q; k++)
                nm[k] = in[k];
            nm[k] = 0;
            if (FAPI_FAILED(DosGetEnv(nm, val, sizeof(val)))) {
                if (same(nm, "ERRORLEVEL"))
                    ltostr((long)errorlevel, val);
                else if (same(nm, "CD"))
                    DosQCurDir(val);
                else {
                    if (!b) {
                        ebuf[o++] = '%';
                        continue;
                    }
                    val[0] = 0;
                }
            }
            for (s = val; *s && o < CMDLEN - 1; )
                ebuf[o++] = *s++;
            in = q + 1;
        }
    }
    ebuf[o] = 0;
}

static int find_label(struct batch *b, const char *label)
{
    static char l[CMDLEN];
    char *p;
    unsigned i;

    if (*label == ':')
        label++;
    if (same(label, "EOF")) {           /* wie NT: an das Dateiende     */
        b->pos = b->len;
        return 1;
    }
    b->pos = 0;
    while (batch_line(b, l)) {
        p = skip(l);
        if (*p != ':')
            continue;
        p++;
        for (i = 0; label[i] && label[i] != ' ' && up(label[i]) == up(p[i]); i++)
            ;
        if ((!label[i] || label[i] == ' ') && (!p[i] || p[i] == ' '))
            return 1;
    }
    eputs("Sprungmarke nicht gefunden.\n");
    return 0;
}

static void cmd_goto(struct batch *b, const char *label)
{
    if (!find_label(b, label))
        batch_stop = 1;
    jump = 1;
}

/* Vergleichswert von IF: "..." samt Anfuehrungszeichen oder bis zum
   Leerzeichen bzw. "==" */
static char *if_operand(char *p, char *o, unsigned max)
{
    unsigned n = 0;
    if (*p == '"') {
        o[n++] = *p++;
        while (*p && *p != '"' && n < max - 2)
            o[n++] = *p++;
        if (*p == '"')
            o[n++] = *p++;
    } else
        while (*p && *p != ' ' && *p != '\t' && !(p[0] == '=' && p[1] == '=') &&
               n < max - 1)
            o[n++] = *p++;
    o[n] = 0;
    return p;
}

static int if_text(const char *a, const char *b, int ic)
{
    for (;; a++, b++) {
        char c = ic ? up(*a) : *a, d = ic ? up(*b) : *b;
        if (c != d)
            return (unsigned char)c < (unsigned char)d ? -1 : 1;
        if (!c)
            return 0;
    }
}

/* EQU & Co.: Zahlen als Zahl, sonst Text (/I ohne Gross/klein) */
static int if_cmp(const char *a, const char *b, int ic)
{
    if (is_num(a) && is_num(b)) {
        const char *x = a, *y = b;
        long u = strtol_(&x), v = strtol_(&y);
        return u < v ? -1 : u > v;
    }
    return if_text(a, b, ic);
}

/* IF [/I] [NOT] ERRORLEVEL n | EXIST datei | DEFINED name | a==b |
   a EQU|NEQ|LSS|LEQ|GTR|GEQ b  befehl (wie NT) -> befehl, 0 = Fehler */
/* IF EXIST: Datei, Muster (*.BAK), Verzeichnis (X, X\, X\NUL). Geraete-
   namen gibt es nur in Verzeichnissen, die es gibt; p wird veraendert */
static int if_exist(char *p)
{
    struct fapi_dirent *e = (struct fapi_dirent *)cbuf;     /* DGROUP ist voll */
    char *cur = cbuf + sizeof(*e), *b = base_name(p);
    unsigned n;
    int r;

    if (p[1] == ':' && FAPI_FAILED(DosQCurDirD(up(p[0]) - 'A', cur)))
        return 0;                               /* Laufwerk fehlt        */
    if (has_wild(b)) {
        scopy(cur, b, FAPI_PATHLEN);
        n = (unsigned)(b - p);
        *b = 0;
        if (n > 1 && p[n - 1] == '\\' && p[n - 2] != ':')
            p[n - 1] = 0;
        for (n = 0; !FAPI_FAILED(DosFindEntry(e, n, *p ? p : 0)); n++)
            if (!(e->attr & 0x1E) && match(e->name, cur))
                return 1;
        return 0;
    }
    if (*b) {
        r = exists(p);
        if (r == 1 || (r && b == p))
            return 1;
        if (r)
            *b = 0;
    }
    n = slen(p);
    if (n > 1 && p[n - 1] == '\\' && p[n - 2] != ':')
        p[n - 1] = 0;
    return is_dir(p);
}

static char *if_cond(char *arg, int *res)
{
    static char w[FAPI_PATHLEN], a[CMDLEN], b[CMDLEN];
    static const char *const ops[6] = { "EQU", "NEQ", "LSS", "LEQ", "GTR", "GEQ" };
    int neg = 0, cond, ic = 0, k, c;
    char *p = arg;
    unsigned n;

    if (same(p, "/I")) {
        ic = 1;
        p = next_word(p);
    }
    if (same(p, "NOT")) {
        neg = 1;
        p = next_word(p);
    }
    if (same(p, "ERRORLEVEL")) {
        p = next_word(p);
        for (n = 0; *p >= '0' && *p <= '9'; p++)
            n = n * 10 + (unsigned)(*p - '0');
        cond = errorlevel >= n;         /* wie MS-DOS: n oder groesser  */
        p = skip(p);
    } else if (same(p, "EXIST")) {
        p = next_word(p);
        word(p, w, sizeof(w));
        cond = if_exist(w);
        p = next_word(p);
    } else if (same(p, "DEFINED")) {
        p = next_word(p);
        word(p, w, sizeof(w));
        for (n = 0; w[n]; n++)
            w[n] = up(w[n]);
        cond = !FAPI_FAILED(DosGetEnv(w, b, sizeof(b)));
        p = next_word(p);
    } else {
        p = if_operand(p, a, sizeof(a));
        while (*p == ' ' || *p == '\t')
            p++;
        if (p[0] == '=' && p[1] == '=') {       /* a==b: immer als Text  */
            p += 2;
            while (*p == ' ' || *p == '\t')
                p++;
            p = if_operand(p, b, sizeof(b));
            cond = if_text(a, b, ic) == 0;
        } else {
            for (k = 0; k < 6 && !same(p, ops[k]); k++)
                ;
            if (k == 6) {
                eputs("Syntaxfehler.\n");
                return 0;
            }
            p = skip(next_word(p));
            p = if_operand(p, b, sizeof(b));
            c = if_cmp(a, b, ic);
            cond = k == 0 ? c == 0 : k == 1 ? c != 0 : k == 2 ? c < 0 :
                   k == 3 ? c <= 0 : k == 4 ? c > 0 : c >= 0;
        }
        p = skip(p);
    }
    *res = cond != neg;
    return p;
}

/* Argumente nach %1..%9 zerlegen und als %* merken; %0 = name */
static void set_args(struct batch *b, const char *name, const char *args)
{
    char *p = b->argbuf;
    char __far *f = MK_FP(b->sel, b->len + FAPI_PATHLEN + (unsigned)(b - bat) * CMDLEN);
    unsigned i;

    args = skip((char *)args);
    for (i = 0; args[i] && i < CMDLEN - 1; i++)
        f[i] = args[i];
    f[i] = 0;
    b->argc = b->shift = 0;
    b->blk = 0;
    for (i = 0; name[i] && i < FAPI_PATHLEN - 1; i++)
        *p++ = name[i];
    *p++ = 0;
    b->argc = 1;
    for (; *args && p < b->argbuf + sizeof(b->argbuf) - 1;
         args = skip((char *)args)) {
        int q = 0;                      /* "Lange Namen" bleiben ein Wort */
        b->argc++;
        while (*args && (q || *args != ' ') && p < b->argbuf + sizeof(b->argbuf) - 1) {
            if (*args == '"')
                q = !q;
            *p++ = *args++;
        }
        *p++ = 0;
    }
}

/* eine Zeile der Stapeldatei (in in b->line) zeigen und ausfuehren; 0 = EXIT */
static int line_exec(struct batch *b, char *p)
{
    int quiet;
    unsigned i;

    if (break_req || ran_prog) {
        break_req = 0;
        ran_prog = 0;
        if (confirm("Stapelverarbeitung abbrechen (J/N)? ")) {
            batch_abort = 1;
            return 1;
        }
    }
    while (*p == ' ' || *p == '\t')
        p++;
    quiet = *p == '@';
    if (quiet)
        p = skip(p + 1);
    if (!*p || *p == ':')
        return 1;                       /* Leerzeile, Sprungmarke       */
    line_expand(b, p);
    if (echo_on && !quiet && !(step && bdepth == step_lvl && !same(ebuf, "REM"))) {
        show_prompt();
        puts(ebuf);
        puts("\n");
    }
    if (step && bdepth == step_lvl && !same(ebuf, "REM") && !step_ask(ebuf))
        return 1;                       /* F8: jede Zeile fragen        */
    for (i = 0; (b->line[i] = ebuf[i]) != 0; i++)
        ;
    ran_prog = 0;
    return run_chain(b->line);
}

/* Ebene bat[bdepth] ab ihrer Stelle ausfuehren; 0 = EXIT */
static int batch_run(struct batch *b)
{
    int rc = 1;

    if (bdepth == 0) {
        break_req = 0;
        DosSetSigHandler(on_break, SIG_BREAK);
    }
    bdepth++;
    ran_prog = 0;                       /* Rest eines frueheren Aufrufs */
    jump = 0;
    while (rc && !batch_stop && !batch_abort && batch_line(b, b->line)) {
        rc = line_exec(b, b->line);
        jump = 0;
    }
    batch_stop = 0;
    ran_prog = 0;                       /* letzte Zeile abgebrochen: nichts
                                           mehr zu fragen (wie MS-DOS) */
    bdepth--;
    if (!b->shared)
        DosFreeSeg(b->sel);
    while (nlocal && local_lvl[nlocal - 1] > bdepth)
        endlocal();                     /* wie OS/2: am Dateiende       */
    if (bdepth == 0) {
        echo_on = 1;                    /* wie MS-DOS: an der Eingabe wieder an */
        batch_abort = 0;
        F2(FAPI_SETSIGHANDLER, 0, 0);
    }
    return rc;
}

/* CALL :Marke Argumente - Unterprogramm in derselben Datei, zurueck mit
   GOTO :EOF, EXIT /B oder am Dateiende */
static int call_label(char *arg)
{
    static char nm[64];
    struct batch *b = &bat[bdepth], *o = b - 1;

    if (!bdepth) {
        eputs("CALL :Marke geht nur in Stapeldateien.\n");
        return 1;
    }
    if (bdepth == BMAX) {
        eputs("Zu viele verschachtelte Stapeldateien.\n");
        batch_abort = 1;
        return 1;
    }
    b->sel = o->sel;
    b->len = o->len;
    b->shared = 1;
    word(arg, nm, sizeof(nm));
    if (!find_label(b, nm)) {
        errorlevel = 1;
        return 1;
    }
    set_args(b, nm, next_word(arg));
    return batch_run(b);
}

static int run_batch(const char *path, const char *args)
{
    struct batch *b;
    unsigned h, n, sel, i;
    unsigned long total = 0;
    char __far *d;

    if (dis_cmd == 1) {                 /* auch Stapeldateien gesperrt  */
        puts(dis_txt);
        return 1;
    }
    if (bdepth == BMAX) {
        eputs("Zu viele verschachtelte Stapeldateien.\n");
        return 1;
    }
    h = DosOpen(path);                  /* Laenge bestimmen             */
    if (FAPI_FAILED(h)) {
        eputs("Stapeldatei nicht gefunden.\n");
        return 1;
    }
    while ((n = DosRead(h, cbuf, sizeof(cbuf))) != 0 && !FAPI_FAILED(n))
        total += n;
    DosClose(h);
    sel = total > 0xFF00U - BTAIL ? 0 : DosAllocSeg((unsigned)total + BTAIL);
    if (FAPI_FAILED(sel) || sel == 0) {
        eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
        return 1;
    }
    b = &bat[bdepth];
    b->sel = sel;
    b->len = (unsigned)total;
    b->pos = 0;
    b->shared = 0;
    d = bdata(b);
    h = DosOpen(path);
    for (total = 0; !FAPI_FAILED(h) &&
         (n = DosRead(h, cbuf, sizeof(cbuf))) != 0 && !FAPI_FAILED(n); total += n)
        for (i = 0; i < n && total + i < b->len; i++)
            d[(unsigned)total + i] = cbuf[i];
    if (!FAPI_FAILED(h))
        DosClose(h);
    dir_abs(path, cbuf);                /* fuer %~dp0                    */
    no_dots(cbuf);
    for (i = 0; (d[b->len + i] = cbuf[i]) != 0; i++)
        ;
    set_args(b, path, args);
    /* OS/2: EXTPROC prog in der ersten Zeile - prog bearbeitet die Datei */
    if (batch_line(b, b->line) && same(skip(b->line), "EXTPROC")) {
        static char xc[CMDLEN];
        unsigned k = 0;
        char *x = next_word(skip(b->line));
        const char *nm;
        DosFreeSeg(sel);
        for (; *x && k < CMDLEN - 2; )
            xc[k++] = *x++;
        xc[k++] = ' ';
        for (i = 0; path[i] && k < CMDLEN - 2; i++)
            xc[k++] = path[i];
        for (i = 1; (int)i < b->argc && k < CMDLEN - 1; i++) {
            xc[k++] = ' ';
            for (nm = b_arg(b, i); *nm && k < CMDLEN - 1; )
                xc[k++] = *nm++;
        }
        xc[k] = 0;
        return run_program(xc, 1, 1);
    }
    b->pos = 0;
    return batch_run(b);
}

/* ---- Befehlsketten, Klammern, IF ... ELSE -------------------------------
   a & b, a && b, a || b, (a & b), ^ maskiert. Der Rumpf von IF und FOR
   reicht wie bei NT bis zum Zeilenende bzw. bis ELSE hinter einer Klammer.
   Fehlt die schliessende Klammer in der Zeile, geht der Block in der Stapel-
   datei weiter: er laeuft Zeile fuer Zeile aus der Datei (b->pos), also ohne
   Grenze fuer seine Laenge; %NAME% wird dabei anders als bei NT erst ersetzt,
   wenn die Zeile dran ist. */
#define C_BLOCK 4
static const char enc_c[] = "|<> ^&";    /* ^| als 1 usw. bis execute()    */

static int is_rem(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '@')
        p++;
    return same(p, "REM") || *p == ':';
}

/* Klammertiefe nach s, Beginn mit d; -1: ")" zu viel an *cut */
static int par_scan(const char *s, int d, unsigned *cut)
{
    unsigned i;
    int q = 0;
    if (is_rem(s))
        return d;
    for (i = 0; s[i]; i++) {
        if (s[i] == '"')
            q = !q;
        else if (q)
            ;
        else if (s[i] == '^' && s[i + 1])
            i++;
        else if (s[i] == '(')
            d++;
        else if (s[i] == ')' && d-- == 0) {
            *cut = i;
            return -1;
        }
    }
    return d;
}

/* p steht auf "(" -> die passende ")" in der Zeile oder 0 */
static char *match_par(char *p)
{
    unsigned c;
    return par_scan(p + 1, 0, &c) < 0 ? p + 1 + c : 0;
}

/* Ende des Blocks, der in der Tiefe d ab b->pos weitergeht: Stelle hinter
   seiner ")", NOPOS = fehlt */
static unsigned blk_end(struct batch *b, int d)
{
    char __far *t = bdata(b);
    static char w[5];
    unsigned p = b->pos, i;
    int q, sk;

    while (p < b->len && t[p] != 0x1A) {
        while (p < b->len && (t[p] == ' ' || t[p] == '\t' || t[p] == '@'))
            p++;
        for (i = 0; i < 4; i++)
            w[i] = p + i < b->len && t[p + i] >= ' ' ? t[p + i] : 0;
        sk = is_rem(w);
        for (q = 0; p < b->len && t[p] != '\n' && t[p] != 0x1A; p++) {
            if (sk)
                continue;
            if (t[p] == '"')
                q = !q;
            else if (q)
                ;
            else if (t[p] == '^' && p + 1 < b->len && t[p + 1] >= ' ')
                p++;
            else if (t[p] == '(')
                d++;
            else if (t[p] == ')' && --d == 0)
                return p + 1;
        }
        if (p < b->len && t[p] == '\n')
            p++;
    }
    return NOPOS;
}

static int is_else(const char *p)
{
    return up(p[0]) == 'E' && up(p[1]) == 'L' && up(p[2]) == 'S' && up(p[3]) == 'E' &&
           (!p[4] || p[4] == ' ' || p[4] == '\t' || p[4] == '(');
}

/* p hinter einer Klammer: Umleitung und Pipe gehoeren noch dazu, bis
   &, ||, ELSE oder Zeilenende */
static char *piece_end(char *p)
{
    int q = 0, d = 0;
    char last = ' ';
    for (; *p; last = *p++) {
        if (*p == '"')
            q = !q;
        if (q)
            continue;
        if (*p == '^' && p[1])
            p++;
        else if (*p == '(')
            d++;
        else if (*p == ')')
            d--;
        else if (d <= 0 && ((*p == '&' && last != '>') || (*p == '|' && p[1] == '|') ||
                 ((last == ' ' || last == ')') && is_else(p))))
            break;
    }
    return p;
}

/* Block ab T (Rest der Zeile hinter der Klammer) und b->pos ausfuehren */
static int blk_exec(char *T)
{
    struct batch *b = &bat[bdepth - 1];
    int rc = 1;
    unsigned c;

    b->blk++;
    if (*skip(T))
        rc = run_chain(T);
    while (rc && !jump && !batch_stop && !batch_abort && batch_line(b, b->line)) {
        if (par_scan(b->line, 0, &c) < 0) {
            b->pos = b->ls + c;         /* bis zur Klammer, sie kommt als
                                           naechste "Zeile"              */
            b->line[c] = 0;
            if (!*skip(b->line)) {
                b->pos++;
                break;
            }
        }
        rc = line_exec(b, b->line);
    }
    b->blk--;
    return rc;
}

/* Rest der Zeile hinter einem Block holen; die Klammer eines aeusseren
   Blocks bleibt in der Datei stehen */
static char *rest_line(struct batch *b)
{
    unsigned i;
    if (!batch_line(b, b->line))
        b->line[0] = 0;
    if (b->blk && par_scan(b->line, 0, &i) < 0) {
        b->line[i] = 0;
        b->pos = b->ls + i;
    }
    line_expand(b, b->line);
    for (i = 0; (b->line[i] = ebuf[i]) != 0; i++)
        ;
    return skip(b->line);
}

/* offener Block hinter "(" ausfuehren (run) oder uebergehen -> Rest der
   Zeile hinter der schliessenden Klammer, 0 = Schluss */
static char *open_group(char *T, int run, int *rc)
{
    static char tl[CMDLEN];
    struct batch *b = &bat[bdepth - 1];
    char __far *t = bdata(b);
    unsigned end, c, i;

    end = blk_end(b, par_scan(T, 1, &c));
    if (end == NOPOS) {
        eputs("Schlie\xE1" "ende Klammer fehlt.\n");
        batch_stop = 1;
        return 0;
    }
    if (run) {
        /* ") > Datei": Umleitung schon vor dem Block einrichten */
        for (c = end; c < b->len && t[c] == ' '; c++)
            ;
        for (i = 0; c < b->len && t[c] >= ' ' && i < CMDLEN - 1; )
            tl[i++] = t[c++];
        tl[i] = 0;
        *piece_end(tl) = 0;
        if (tl[0] == '>' || tl[0] == '<' || tl[0] == '|' || (tl[0] && tl[1] == '>')) {
            line_expand(b, tl);
            tl[0] = C_BLOCK;
            tl[1] = ' ';
            scopy(tl + 2, ebuf, sizeof(tl) - 2);
            blk_T = T;
            *rc = execute_line(tl);
        } else
            *rc = blk_exec(T);
    }
    if (jump || !*rc || batch_stop || batch_abort)
        return 0;
    b->pos = end;
    return rest_line(b);
}

static int for_stmt(char *l);

/* Kette ausfuehren (run) oder nur uebergehen; *rc = 0: EXIT.
   -> "ELSE ..." hinter einer Klammer oder 0 = alles erledigt */
static char *chain(char *l, int run, int *rc)
{
    unsigned op = 0;
    char *s, *d, *next, c;
    int ok, q, i;

    for (;;) {
        while (*l == ' ' || *l == '\t' || *l == '@')
            l++;
        ok = run && *rc && !jump &&
             (op < 2 || (op == 2) == (errorlevel == 0));
        if (!*l)
            return 0;
        if (same(l, "IF")) {
            if ((s = if_cond(skip(l + 2), &q)) == 0 || !*(s = skip(s)))
                return 0;
            s = chain(s, ok && q, rc);
            if (!s)
                return 0;
            return chain(s + 4, ok && !q, rc);
        }
        if (same(l, "FOR")) {
            if (ok) {
                *rc = for_stmt(l);
                return 0;
            }
            for (s = l; *s && !(s[0] == ')' && same(skip(s + 1), "DO")); s++)
                ;
            return *s ? chain(next_word(skip(s + 1)), 0, rc) : 0;
        }
        if (*l == '(') {
            if ((d = match_par(l)) != 0) {
                s = piece_end(d + 1);
                c = *s;
                *s = 0;
                if (ok)
                    *rc = execute_line(l);
                *s = c;
            } else if (!bdepth) {
                eputs("Schlie\xE1" "ende Klammer fehlt.\n");
                return 0;
            } else {
                if ((l = open_group(l + 1, ok, rc)) == 0)
                    return 0;
                s = piece_end(l);
            }
            if (is_else(s))
                return s;
            next = s;
            c = *s;
        } else if (same(l, "REM")) {
            if (ok)
                *rc = execute_line(l);
            return 0;
        } else {
            for (s = d = l, q = 0; (c = *s) != 0; ) {
                if (c == '"')
                    q = !q;
                else if (!q && c == '^' && s[1]) {
                    c = s[1];
                    for (i = 0; i < 6; i++)
                        if (c != ' ' && enc_c[i] == c)
                            c = (char)(i + 1);
                    *d++ = c;
                    s += 2;
                    continue;
                } else if (!q && ((c == '&' && (s == l || s[-1] != '>')) ||
                                  (c == '|' && s[1] == '|')))
                    break;
                *d++ = c;
                s++;
            }
            next = s;
            q = c ? s[1] : 0;           /* d kann auf s stehen          */
            *d = 0;
            if (ok && *skip(l))
                *rc = execute_line(l);
            if (!c)
                return 0;
            op = c == '|' ? 3 : q == '&' ? 2 : 1;
            l = next + (op == 1 ? 1 : 2);
            continue;
        }
        if (c != '&' && c != '|')
            return 0;
        op = c == '|' ? 3 : next[1] == '&' ? 2 : 1;
        l = next + (op == 1 ? 1 : 2);
    }
}

static int run_chain(char *l)
{
    int rc = 1;
    chain(l, 1, &rc);
    return rc;
}

/* ---- FOR wie NT: FOR [/D] [/R [Pfad]] [/L] [/F "Optionen"] %v IN (Satz)
   DO Befehl (in Stapeldateien %%v). Bis drei Ebenen geschachtelt, jede
   Ebene mit eigenen Puffern. */
#define FMAX 3
#define FTOK 31
static struct forlv {
    char set[CMDLEN], body[CMDLEN], run[CMDLEN], ln[CMDLEN], tk[CMDLEN];
    char item[FAPI_PATHLEN], full[FAPI_PATHLEN], dir[FAPI_PATHLEN];
    char opts[80], delims[24];
    char nm[FAPI_PATHLEN];
    const char *val[FTOK + 1];
    char v, eol;
    unsigned char d, nv, star, maxtok, backq;
    unsigned skip;
    unsigned long tmask;
    unsigned start, ran;                /* Rumpf offen: Stelle der naechsten
                                           Zeile in der Stapeldatei      */
    int lvl;
} flv[FMAX];
static unsigned for_open = NOPOS;       /* start fuer das naechste cmd_for */
static int for_depth;
static struct forlv *fr_lv;             /* FOR /R: Ebene im Baumgang     */

/* %v und %~nv durch die Werte der Variablen v .. v+nv-1 ersetzen */
static void for_sub(struct forlv *L, const char *b, char *out)
{
    const char *val, *q;
    unsigned o = 0, k, m;
    while (*b && o < CMDLEN - 1) {
        if (b[0] == '%' && b[1] >= L->v && b[1] < L->v + L->nv) {
            val = L->val[b[1] - L->v];
            b += 2;
        } else if (b[0] == '%' && b[1] == '~' &&
                   (q = tilde(b + 1, L->v, L->nv, &m, &k)) != 0) {
            val = L->val[k] ? tilde_val(L->val[k], m) : 0;
            b = q;
        } else {
            out[o++] = *b++;
            continue;
        }
        while (val && *val && o < CMDLEN - 1)
            out[o++] = *val++;
    }
    out[o] = 0;
}

/* Zeile der Stapeldatei -> ebuf, samt Variablen der FOR-Bloecke um sie */
static void line_expand(struct batch *b, const char *in)
{
    static char xl[CMDLEN];
    int i;
    expand(b, in);
    for (i = 0; i < for_depth; i++)
        if (flv[i].start != NOPOS && flv[i].lvl == bdepth) {
            for_sub(&flv[i], ebuf, xl);
            scopy(ebuf, xl, sizeof(ebuf));
        }
}

/* Rumpf ausfuehren; 0 = Schleife verlassen (EXIT, GOTO, Abbruch) */
static int for_run(struct forlv *L)
{
    if (L->start != NOPOS)
        bat[bdepth - 1].pos = L->start;
    L->ran = 1;
    for_sub(L, L->body, L->run);
    return run_chain(L->run) && !jump && !batch_abort && !batch_stop;
}

static int for_val(struct forlv *L, const char *s)
{
    L->val[0] = s;
    L->nv = 1;
    return for_run(L);
}

/* Satz abarbeiten; dir != 0: FOR /R in diesem Verzeichnis */
static int for_items(struct forlv *L, const char *dir)
{
    char *p, *b;
    unsigned i, k, dl;
    int rc = 1;
    struct nlist l;

    if (dir)
        scopy(L->dir, dir, sizeof(L->dir));
    for (p = L->set; rc; ) {
        while (*p == ' ' || *p == ',' || *p == ';' || *p == '=' || *p == '\t')
            p++;
        if (!*p)
            break;
        if (*p == '"') {                        /* "Name mit Leerzeichen" */
            for (i = 0, p++; *p && *p != '"' && i < sizeof(L->item) - 1; )
                L->item[i++] = *p++;
            if (*p)
                p++;
        } else
            for (i = 0; *p && *p != ' ' && *p != ',' && *p != ';' && *p != '=' &&
                 *p != '\t' && i < sizeof(L->item) - 1; )
                L->item[i++] = *p++;
        L->item[i] = 0;
        if (!has_wild(L->item)) {
            if (dir) {
                join(L->full, L->dir, slen(L->dir), L->item);
                rc = for_val(L, L->full);
            } else
                rc = for_val(L, L->item);
            continue;
        }
        if (dir) {
            b = L->item;                        /* Muster gilt in dir      */
            dl = slen(L->dir);
            for (k = 0; k < dl; k++)
                L->full[k] = L->dir[k];
        } else {
            b = base_name(L->item);
            dl = (unsigned)(b - L->item);
            for (k = 0; k < dl; k++)
                L->full[k] = L->item[k];
        }
        L->full[dl] = 0;
        if (dl > 1 && L->full[dl - 1] == '\\' && L->full[dl - 2] != ':')
            L->full[--dl] = 0;
        scopy(L->ln, L->full, sizeof(L->ln));   /* Suchverzeichnis        */
        /* wie MS-DOS nur sichtbare Dateien, /D: sichtbare Ordner */
        if (!nl_make(&l, L->ln, b, L->d ? 0x06 : 0x16, L->d ? 0x10 : 0))
            return rc;
        while (nl_next(&l, L->nm))
            if (rc) {                   /* sonst nur noch freigeben      */
                join(L->full, L->ln, slen(L->ln), L->nm);
                rc = for_val(L, L->full);
            }
    }
    return rc;
}

static int for_rcb(const char *dir)
{
    return for_items(fr_lv, dir);
}

/* ---- FOR /F ------------------------------------------------------------ */
static int f_key(const char *o, const char *k)
{
    while (*k && up(*o) == *k)
        o++, k++;
    return *k == 0;
}

/* "tokens=1,2* delims=, skip=1 eol=; usebackq"; 0 = Fehler */
static int forf_opts(struct forlv *L)
{
    const char *o = L->opts;
    unsigned k, a, b;
    L->eol = ';';
    L->skip = 0;
    L->delims[0] = ' ';
    L->delims[1] = '\t';
    L->delims[2] = 0;
    L->tmask = 2;                               /* tokens=1               */
    L->star = 0;
    L->maxtok = 1;
    L->backq = 0;
    while (*o) {
        while (*o == ' ')
            o++;
        if (!*o)
            break;
        if (f_key(o, "TOKENS=")) {
            L->tmask = 0;
            L->maxtok = 0;
            for (o += 7; *o && *o != ' '; ) {
                if (*o == '*') {
                    L->star = 1;
                    o++;
                    continue;
                }
                if (*o < '0' || *o > '9')
                    return 0;
                for (a = 0; *o >= '0' && *o <= '9'; o++)
                    a = a * 10 + (unsigned)(*o - '0');
                b = a;
                if (*o == '-')
                    for (b = 0, o++; *o >= '0' && *o <= '9'; o++)
                        b = b * 10 + (unsigned)(*o - '0');
                if (!a || b < a || b > FTOK)
                    return 0;
                for (k = a; k <= b; k++)
                    L->tmask |= 1UL << k;
                if (b > L->maxtok)
                    L->maxtok = (unsigned char)b;
                if (*o == ',')
                    o++;
            }
        } else if (f_key(o, "DELIMS=")) {       /* bis zum naechsten Wort */
            for (o += 7, k = 0; *o && k < sizeof(L->delims) - 1; o++) {
                if (*o == ' ' && (f_key(o + 1, "TOKENS=") || f_key(o + 1, "EOL=") ||
                    f_key(o + 1, "SKIP=") || f_key(o + 1, "USEBACKQ")))
                    break;
                L->delims[k++] = *o;
            }
            L->delims[k] = 0;
        } else if (f_key(o, "EOL=")) {
            L->eol = o[4];
            o += o[4] ? 5 : 4;
        } else if (f_key(o, "SKIP=")) {
            for (o += 5, L->skip = 0; *o >= '0' && *o <= '9'; o++)
                L->skip = L->skip * 10 + (unsigned)(*o - '0');
        } else if (f_key(o, "USEBACKQ")) {
            L->backq = 1;
            o += 8;
        } else
            return 0;
    }
    return 1;
}

static int f_delim(struct forlv *L, char c)
{
    const char *d;
    for (d = L->delims; *d; d++)
        if (*d == c)
            return 1;
    return 0;
}

/* eine Zeile (in L->ln) zerlegen und den Rumpf ausfuehren */
static int forf_line(struct forlv *L)
{
    static unsigned st[FTOK + 2];
    unsigned nt = 0, i, k = 0, last = 0;
    char *t = L->tk;

    if (!L->ln[0] || L->ln[0] == L->eol)
        return 1;
    scopy(L->tk, L->ln, sizeof(L->tk));
    for (i = 0; t[i] && nt <= FTOK; ) {         /* Woerter, Trenner -> 0  */
        while (t[i] && f_delim(L, t[i]))
            i++;
        if (!t[i])
            break;
        st[++nt] = i;
        while (t[i] && !f_delim(L, t[i]))
            i++;
        if (t[i])
            t[i++] = 0;
    }
    if (!nt && !(L->star && !L->tmask))
        return 1;
    for (i = 1; i <= FTOK; i++)
        if (L->tmask & (1UL << i)) {
            L->val[k++] = i <= nt ? t + st[i] : 0;
            last = i;
        }
    if (L->star) {                              /* Rest der Zeile         */
        const char *r = 0;
        if (last + 1 <= nt)
            r = L->ln + st[last + 1];
        else if (!last) {
            for (r = L->ln; *r && f_delim(L, *r); r++)
                ;
        }
        L->val[k++] = r;
    }
    if (!k || !L->val[0])
        return 1;
    L->nv = (unsigned char)k;
    return for_run(L);
}

/* Zeilen einer Datei (bis 64 KB) */
static int forf_file(struct forlv *L, const char *name)
{
    unsigned h, sel, len = 0, n, pos, k, sk = L->skip;
    char __far *s;
    int rc = 1;

    h = DosOpen(name);
    if (FAPI_FAILED(h)) {
        eputs("Datei nicht gefunden - ");
        eputs(name);
        eputs("\n");
        return 1;
    }
    sel = DosAllocSeg(0);
    if (FAPI_FAILED(sel) || !sel) {
        DosClose(h);
        eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
        return 1;
    }
    s = MK_FP(sel, 0);
    while (len < 0xFF00U && (n = DosRead(h, L->tk, sizeof(L->tk))) != 0 && !FAPI_FAILED(n))
        for (k = 0; k < n; k++)
            s[len++] = L->tk[k];
    DosClose(h);
    for (pos = 0; pos < len && rc; ) {
        for (k = 0; pos < len && s[pos] != '\n' && s[pos] != 0x1A; pos++)
            if (s[pos] != '\r' && k < sizeof(L->ln) - 1)
                L->ln[k++] = s[pos];
        L->ln[k] = 0;
        if (pos < len && s[pos] == 0x1A)
            pos = len;
        pos++;
        if (sk) {
            sk--;
            continue;
        }
        rc = forf_line(L);
    }
    DosFreeSeg(sel);
    return rc;
}

static int for_f(struct forlv *L)
{
    char *p = L->set, q;
    unsigned i;
    int rc = 1;
    char cq = L->backq ? '`' : '\'', sq = L->backq ? '\'' : '"';

    while (*p == ' ')
        p++;
    q = *p;
    if (q == cq || q == sq) {                   /* 'Befehl' / "Text"      */
        for (i = slen(p); i > 1 && p[i - 1] != q; i--)
            ;
        if (i < 2)
            goto syntax;
        p[i - 1] = 0;
        p++;
        if (q == sq) {
            scopy(L->ln, p, sizeof(L->ln));
            return forf_line(L);
        }
        if (!capture(p, L->item, L->run))
            return 1;
        rc = forf_file(L, L->item);
        DosDelete(L->item);
        return rc;
    }
    while (rc && *p) {                          /* Dateien                */
        while (*p == ' ' || *p == ',')
            p++;
        if (!*p)
            break;
        if (*p == '"') {
            for (i = 0, p++; *p && *p != '"' && i < sizeof(L->full) - 1; )
                L->full[i++] = *p++;
            if (*p)
                p++;
        } else
            for (i = 0; *p && *p != ' ' && *p != ',' && i < sizeof(L->full) - 1; )
                L->full[i++] = *p++;
        L->full[i] = 0;
        rc = forf_file(L, L->full);
    }
    return rc;
syntax:
    eputs("Syntaxfehler.\n");
    return 1;
}

static int cmd_for(char *arg)
{
    static char root[FAPI_PATHLEN];
    struct forlv *L;
    char *p = arg;
    unsigned i;
    int rc = 1, r = 0, l = 0, f = 0, dep;

    if (for_depth == FMAX) {
        eputs("FOR zu tief geschachtelt (3).\n");
        return 1;
    }
    L = &flv[for_depth];
    L->start = for_open;
    for_open = NOPOS;
    L->lvl = bdepth;
    L->ran = 0;
    L->d = 0;
    L->opts[0] = 0;
    root[0] = 0;
    while (*p == '/') {
        if (same(p, "/D"))
            L->d = 1;
        else if (same(p, "/L"))
            l = 1;
        else if (same(p, "/R")) {
            r = 1;
            p = next_word(p);
            if (*p && *p != '%' && *p != '/') {
                word(p, root, sizeof(root));
                p = next_word(p);
            }
            continue;
        } else if (same(p, "/F")) {
            f = 1;
            p = skip(next_word(p));
            if (*p == '"') {
                for (i = 0, p++; *p && *p != '"' && i < sizeof(L->opts) - 1; )
                    L->opts[i++] = *p++;
                L->opts[i] = 0;
                if (*p)
                    p++;
                p = skip(p);
            }
            continue;
        } else
            goto syntax;
        p = next_word(p);
    }
    if (p[0] != '%' || !p[1] || (p[2] && p[2] != ' '))
        goto syntax;
    L->v = p[1];
    p = next_word(p);
    if (!same(p, "IN"))
        goto syntax;
    p = skip(p + 2);
    if (*p != '(')
        goto syntax;
    {                                           /* bis zur passenden ")"  */
        int depth = 1, q = 0;
        for (i = 0, p++; *p && i < CMDLEN - 1; p++) {
            if (*p == '"' || *p == '\'' || *p == '`')
                q = q == *p ? 0 : q ? q : *p;
            else if (!q && *p == '(')
                depth++;
            else if (!q && *p == ')' && --depth == 0)
                break;
            L->set[i++] = *p;
        }
        L->set[i] = 0;
    }
    if (*p != ')')
        goto syntax;
    p = skip(p + 1);
    if (!same(p, "DO"))
        goto syntax;
    p = next_word(p);
    if (!*p)
        goto syntax;
    for (i = 0; p[i] && i < CMDLEN - 1; i++)
        L->body[i] = p[i];
    L->body[i] = 0;
    if (f && !forf_opts(L)) {
        eputs("Ung\x81ltige FOR /F-Optionen.\n");
        return 1;
    }
    dep = for_depth++;
    if (l) {                                    /* /L (Start,Schritt,Ende) */
        const char *s = L->set;
        long a, st, e;
        while (*s == ' ')
            s++;
        a = strtol_(&s);
        while (*s == ' ' || *s == ',')
            s++;
        st = strtol_(&s);
        while (*s == ' ' || *s == ',')
            s++;
        e = strtol_(&s);
        for (; rc && st && (st > 0 ? a <= e : a >= e); a += st) {
            ltostr(a, L->item);
            rc = for_val(L, L->item);
        }
    } else if (f)
        rc = for_f(L);
    else if (r) {                               /* /R: alle Verzeichnisse */
        struct forlv *old = fr_lv;
        if (!root[0])
            DosQCurDir(root);
        fr_lv = L;
        rc = tree_walk(root, for_rcb);
        fr_lv = old;
    } else
        rc = for_items(L, 0);
    for_depth = dep;
    return rc || jump || batch_abort || batch_stop;
syntax:
    eputs("Syntaxfehler (FOR [/D] [/R [Pfad]] [/L] [/F \"Optionen\"] %v IN (Satz) DO Befehl).\n");
    return 1;
}

/* FOR-Befehl aus chain(); 0 = EXIT */
static int for_stmt(char *l)
{
    struct batch *b = &bat[bdepth - 1];
    char *s, *d, *e, *body;
    unsigned start, c;
    int q = 0, rc = 1;

    for (e = l; *e && !(e[0] == ')' && same(skip(e + 1), "DO")); e++)
        ;
    if (!*e)
        return execute(l);              /* meldet den Fehler            */
    body = next_word(skip(e + 1));
    for (s = d = l; s < e; ) {          /* Kopf: 'dir ^| find "x"' */
        if (*s == '"')
            q = !q;
        else if (*s == '^' && !q)
            s++;
        *d = *s++;
        for (c = 0; c < 3; c++)         /* execute() macht wieder | daraus */
            if (*d == enc_c[c])
                *d = (char)(c + 1);
        d++;
    }
    while (d < e)
        *d++ = ' ';
    if (bdepth && par_scan(body, 0, &c) > 0) {  /* Block in den naechsten Zeilen */
        start = for_open = b->pos;
        flv[for_depth < FMAX ? for_depth : 0].ran = 0;
        rc = execute(l);
        for_open = NOPOS;
        if (rc && !jump && !batch_stop && !batch_abort &&
            (for_depth == FMAX || !flv[for_depth].ran)) {
            b->pos = start;             /* kein Durchlauf: uebergehen   */
            chain(body, 0, &rc);
        }
        return rc;
    }
    /* Umleitung hinter einem einfachen Rumpf gilt wie bisher fuer die ganze
       Schleife, sonst gehoert sie zum Teil des Rumpfs, bei dem sie steht */
    if (*body == '(' || same(body, "IF") || same(body, "FOR") || *piece_end(body))
        return execute(l);
    return execute_line(l);
}

/* ---- SETLOCAL/ENDLOCAL wie OS/2: Umgebung, Laufwerk, Verzeichnis ------- */
static unsigned local_sel[8];

static void setlocal(void)
{
    static char e[FAPI_ENVSIZE];
    char __far *d;
    unsigned sel, i, o = 0, k;

    if (nlocal == 8) {
        eputs("Zu viele verschachtelte SETLOCAL.\n");
        return;
    }
    sel = DosAllocSeg(FAPI_ENVSIZE + FAPI_CURDIRLEN + 4);
    if (FAPI_FAILED(sel) || !sel) {
        eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
        return;
    }
    d = MK_FP(sel, 0);
    DosQCurDir(e);                              /* "C:\\DOS" zuerst        */
    for (k = 0; e[k]; k++)
        d[o++] = e[k];
    d[o++] = 0;
    for (i = 0; !FAPI_FAILED(DosEnvEntry(i, e, sizeof(e))); i++) {
        for (k = 0; e[k] && o < FAPI_ENVSIZE + FAPI_CURDIRLEN; k++)
            d[o++] = e[k];
        d[o++] = 0;
    }
    d[o] = 0;
    local_sel[nlocal] = sel;
    local_lvl[nlocal++] = bdepth;
}

static void endlocal(void)
{
    static char e[FAPI_ENVSIZE];
    char __far *d;
    unsigned o = 0, k;

    if (!nlocal)
        return;
    d = MK_FP(local_sel[--nlocal], 0);
    while (!FAPI_FAILED(DosEnvEntry(0, e, sizeof(e)))) {   /* alles weg */
        for (k = 0; e[k] && e[k] != '='; k++)
            ;
        e[k] = '=';
        e[k + 1] = 0;
        if (DosSetEnv(e))
            break;
    }
    for (k = 0; d[o]; )                         /* Verzeichnis            */
        e[k++] = d[o++];
    e[k] = 0;
    o++;
    if (e[0] && e[1] == ':') {
        DosSelectDisk(up(e[0]) - 'A');
        DosChDir(e);
    }
    while (d[o]) {                              /* Umgebung zurueck       */
        for (k = 0; d[o] && k < sizeof(e) - 1; )
            e[k++] = d[o++];
        e[k] = 0;
        o++;
        DosSetEnv(e);
    }
    DosFreeSeg(local_sel[nlocal]);
}

/* ---- TRUENAME: echter Pfad hinter SUBST und JOIN ---------------------- */
/* "C:\\A\\..\\B" -> "C:\\B" */
static void no_dots(char *out)
{
    unsigned i, o;
    for (i = 3, o = 3; out[i]; ) {              /* . und .. auflösen     */
        if (out[i] == '.' && (out[i + 1] == '\\' || !out[i + 1])) {
            i += out[i + 1] ? 2 : 1;
        } else if (out[i] == '.' && out[i + 1] == '.' &&
                   (out[i + 2] == '\\' || !out[i + 2])) {
            i += out[i + 2] ? 3 : 2;
            if (o > 3)
                o--;
            while (o > 3 && out[o - 1] != '\\')
                o--;
        } else {
            while (out[i] && out[i] != '\\')
                out[o++] = out[i++];
            if (out[i])
                out[o++] = out[i++];
        }
    }
    if (o > 3 && out[o - 1] == '\\')
        o--;
    out[o] = 0;
}

static void cmd_truename(char *arg)
{
    static char in[FAPI_PATHLEN], out[FAPI_PATHLEN], t[FAPI_CURDIRLEN];
    unsigned i, k, d;

    word(arg, in, sizeof(in));
    dir_abs(in, out);                           /* "C:\\A\\..\\B" */
    no_dots(out);
    for (i = 0; out[i]; i++)
        out[i] = up(out[i]);
    d = (unsigned)(out[0] - 'A');
    if (DosQSubst(d, t) == 0) {                 /* X:\\REST -> ZIEL\\REST */
        for (k = 0; t[k]; k++)
            ;
        if (k > 3 && out[3])
            t[k++] = '\\';
        for (i = 3; out[i] && k < sizeof(t) - 1; i++)
            t[k++] = out[i];
        t[k] = 0;
        scopy(out, t, sizeof(out));
    }
    for (d = 0; d < 26; d++) {                  /* C:\\CDROM\\X -> D:\\X  */
        if (DosQJoin(d, t) != 0)
            continue;
        for (k = 0; t[k] && up(t[k]) == out[k]; k++)
            ;
        if (t[k] || (out[k] && out[k] != '\\'))
            continue;
        in[0] = (char)('A' + d);
        in[1] = ':';
        in[2] = '\\';
        for (i = 3, k += out[k] ? 1 : 0; out[k] && i < sizeof(in) - 1; )
            in[i++] = out[k++];
        in[i] = 0;
        scopy(out, in, sizeof(out));
        break;
    }
    puts(out);
    puts("\n");
}

static void on_off(const char *name, int *flag, char *arg)
{
    if (same(arg, "ON"))
        *flag = 1;
    else if (same(arg, "OFF"))
        *flag = 0;
    else if (*arg) {
        eputs("Ung\x81ltiger Parameter - ");
        eputs(arg);
        eputs("\n");
        return;
    } else {
        puts(name);
        puts(*flag ? " ist eingeschaltet.\n" : " ist ausgeschaltet.\n");
    }
}

/* CTTY CON | COM1..9 | AUX: Ein-/Ausgabe ueber ein anderes Geraet */
static void cmd_ctty(char *arg)
{
    static char nm[16];
    unsigned h;
    word(arg, nm, sizeof(nm));
    if (same(nm, "CON")) {
        DosDup2(0xFFFF, STDIN);
        DosDup2(0xFFFF, STDOUT);
        DosDup2(0xFFFF, 2);
        ctty = 0;
        return;
    }
    if (!nm[0]) {
        eputs("Syntax: CTTY CON | COM1 ... COM9 | AUX\n");
        return;
    }
    h = DosOpen(nm);
    if (FAPI_FAILED(h)) {
        eputs("Ung\x81ltiges Ger\x84t.\n");
        return;
    }
    DosDup2(h, STDIN);
    DosDup2(h, STDOUT);
    DosDup2(h, 2);
    DosClose(h);
    ctty = 1;
}

/* Programm oder Stapeldatei starten; sync: 1 warten, 0 eigene Sitzung.
   call: Stapeldatei als Unterprogramm (CALL) statt als Fortsetzung. */
static int run_program(char *cmd, int sync, int call);

/* Beim Start (COMMAND /P), wie autochk bei Windows NT: geprueft werden
   die Laufwerke, die CHKDSK in \AUTOCHK.LST vorgemerkt hat, und die
   Festplatten, die beim letzten Mal nicht sauber abgemeldet wurden
   (DosQFSInfo: FSI_DIRTY). Welche Platten automatisch geprueft werden,
   legt AUTOCHECK= in der CONFIG.SYS fest (Vorgabe: alle; "AUTOCHECK=" ohne
   Buchstaben: keine). Die Liste wird vorher geloescht, damit ein Absturz
   beim Pruefen nicht bei jedem Start wiederkommt. */
/* Notstart (F5): nur melden - eine vorgemerkte Pruefung oder Umwandlung
   soll nicht ausgerechnet im Notstart laufen */
static void notstart(void)
{
    static struct fapi_fsinfo fi;
    unsigned d;
    puts("Notstart (F5): ohne CONFIG.SYS (nur BASEDEV=) und ohne AUTOEXEC.CMD.\n"
         "Startdateien bearbeiten, z. B. EDIT C:\\CONFIG.SYS, dann neu starten.\n");
    if (exists("\\AUTOCHK.LST"))
        puts("Vorgemerkte Pr\x81" "fung/Umwandlung (AUTOCHK.LST) l\x84uft erst beim "
             "n\x84" "chsten normalen Start.\n");
    for (d = 2; d < 26; d++)
        if (!FAPI_FAILED(DosQFSInfo(d, &fi)) && (fi.flags & FSI_DIRTY)) {
            puts("Laufwerk ");
            putc((char)('A' + d));
            puts(": wurde nicht ordnungsgem\x84\xE1 abgemeldet - CHKDSK ");
            putc((char)('A' + d));
            puts(": /F\n");
        }
    puts("\n");
}

/* RUN= aus CONFIG.SYS nach der Pruefung: der Kernel startet die Dienste
   dann nicht selbst, weil ihre offenen Dateien das Sperren des Laufwerks
   verhindern. Suche wie dort: Stamm, \DOS\COMMAND, \DOS,
   \DOS\SYSTEM */
static void run_late(void)
{
    static const char *const dirs[] = { "", "\\DOS\\" CMD_SUB, "\\DOS\\", "\\DOS\\SYSTEM\\" };
    static char nm[] = "RUN1", v[FAPI_ARGLEN], cl[FAPI_ARGLEN + 16];
    unsigned k, r, path;

    for (; nm[3] <= '8'; nm[3]++) {
        if (FAPI_FAILED(DosGetEnv(nm, v, sizeof(v))) || !v[0])
            continue;
        puts("\xFE RUN=");
        puts(v);
        for (k = path = 0; v[k] && v[k] != ' '; k++)
            if (v[k] == '\\' || v[k] == ':')
                path = 1;
        puts("\n");
        k = DosOpen("NUL");             /* Ausgaben des Dienstes         */
        if (!FAPI_FAILED(k)) {
            DosDup2(k, 1);
            DosDup2(k, 2);
            DosClose(k);
        }
        r = EXEC_ERR_NOTFOUND;
        for (k = 0; k < 4 && r == EXEC_ERR_NOTFOUND && (!k || !path); k++) {
            scopy(cl, dirs[k], sizeof(cl));
            scat(cl, v, sizeof(cl));
            r = DosExecPgm(cl, EXEC_DETACH);
        }
        DosDup2(0xFFFF, 1);             /* wieder Konsole                */
        DosDup2(0xFFFF, 2);
        if (r)
            exec_error(r);
    }
}

/* neue PCI-Karte seit dem letzten Start? NEWHW.EXE fragt, ob der Treiber in
   die CONFIG.SYS soll, und laedt ihn; ohne PCI-Bus wird es gar nicht erst
   geladen. ERRORLEVEL 4: neue Laufwerke, auch die pruefen (FSI_DIRTY) */
static void autochk(void);
static void newhw(void)
{
    static struct fapi_pcidev pd;
    if (DosBusInfo(BUS_PCI, 0, &pd) == 0 && exists("\\DOS\\SYSTEM\\NEWHW.EXE"))
        run_program("\\DOS\\SYSTEM\\NEWHW.EXE", 1, 0);
    else
        return;
    if (errorlevel == 4)
        autochk();
    errorlevel = 0;
}

static void autochk(void)
{
    static char lst[256], cl[40], ac[32], todo[26], conv[4][56];
    static struct fapi_fsinfo fi;
    unsigned h, n, i, k, d, nconv = 0;

    h = DosOpen("\\AUTOCHK.LST");
    if (!FAPI_FAILED(h)) {
        n = DosRead(h, lst, sizeof(lst) - 1);
        DosClose(h);
        DosDelete("\\AUTOCHK.LST");
        if (FAPI_FAILED(n))
            n = 0;
        lst[n] = 0;
        for (i = 0; lst[i]; i++)
            if (lst[i + 1] == ':' && up(lst[i]) >= 'A' && up(lst[i]) <= 'Z' &&
                (i == 0 || lst[i - 1] == '\n')) {
                for (k = i + 2; lst[k] && lst[k] != '\r' && lst[k] != '\n' &&
                     !(lst[k] == '/' && up(lst[k + 1]) == 'C' && up(lst[k + 2]) == 'O'); k++)
                    ;
                if (lst[k] != '/' || nconv >= 4) {
                    todo[up(lst[i]) - 'A'] = 1;
                    continue;
                }
                /* "X: /CONVERT /FS:.. /LFN:.." -> "CONVERT X: /FS:.. /AUTO"
                   (vorgemerkt von CONVERT, wie autoconv bei NT) */
                scopy(conv[nconv], "CONVERT ", sizeof(conv[0]));
                n = slen(conv[nconv]);
                conv[nconv][n++] = up(lst[i]);
                conv[nconv][n++] = ':';
                for (k += 8; lst[k] && lst[k] != '\r' && lst[k] != '\n' &&
                     n < sizeof(conv[0]) - 8; k++)
                    conv[nconv][n++] = lst[k];
                conv[nconv][n] = 0;
                scat(conv[nconv++], " /AUTO", sizeof(conv[0]));
            }
    }
    for (i = 0; i < nconv; i++) {       /* zuerst umwandeln, dann neu    */
        puts("Umwandlung beim Start: ");  /* starten (Auslagerungsdatei   */
        puts(conv[i]);                  /* und LOOP= hat der Kernel     */
        puts("\n");                     /* dafuer ausgelassen)          */
        run_program(conv[i], 1, 0);
        puts("\n");
    }
    if (nconv) {
        puts("Neustart ...\n");
        DosSleep(2000);
        DosShutdown(1);
    }
    if (FAPI_FAILED(DosGetEnv("AUTOCHECK", ac, sizeof(ac))))
        ac[0] = 0;                          /* nicht gesetzt: alle      */
    for (d = 2; d < 26; d++) {
        if (FAPI_FAILED(DosQFSInfo(d, &fi)) || !(fi.flags & FSI_DIRTY))
            continue;
        if (ac[0]) {
            for (k = 0; ac[k] && up(ac[k]) != (char)('A' + d); k++)
                ;
            if (!ac[k])
                continue;
        }
        puts("Laufwerk ");
        putc((char)('A' + d));
        puts(": wurde nicht ordnungsgem\x84\xE1 abgemeldet.\n");
        todo[d] = 1;
    }
    for (d = 0; d < 26; d++) {
        if (!todo[d])
            continue;
        for (k = 0; "CHKDSK "[k]; k++)
            cl[k] = "CHKDSK "[k];
        cl[k++] = (char)('A' + d);
        cl[k++] = ':';
        for (n = 0; " /F /AUTO"[n]; n++)
            cl[k++] = " /F /AUTO"[n];
        cl[k] = 0;
        puts("Pr\x81" "fung beim Start: ");
        puts(cl);
        puts("\n");
        run_program(cl, 1, 0);
        puts("\n");
    }
    /* Auslagerungsdatei und LOOP= hat der Kernel wegen der Pruefung
       ausgelassen - jetzt nachholen (FAPI_ERROR: nichts ausgelassen) */
    if (!FAPI_FAILED(DosLoop(LOOP_BOOTLATE, 0, 0)))
        run_late();
}

/* Programm der Oberflaeche? -> GK_WIN (eigene mit FX_FLAG_GUI, Win16, auch
   Win32: das DOS-Programm darin meldet nur "braucht Windows"), GK_FX (kann
   auch Textmodus, FX_FLAG_GUITEXT: selbst starten), sonst 0. Bibliotheken, OS/2- und DPMI-Programme laedt der
   Kernel selbst (kernel/progkind.c, gui/gsrv.c fx_kind) */
#define GK_FX   1
#define GK_WIN  2
static int gui_kind(const char *path)
{
    unsigned char *b = (unsigned char *)cbuf;
    unsigned h = DosOpen(path), k;
    int r = 0;
    if (FAPI_FAILED(h))
        return 0;
    k = DosRead(h, b, 64);
#ifndef FAPI32                          /* die 7.x startet ihre eigenen selbst */
    if (k == 64 && *(unsigned long *)b == 0x464C457FUL && b[46] == 40) {
        /* FAPI32 (7.x): mit Fenstern, wenn ein Abschnitt "ATS1", 1 enthaelt */
        unsigned long at = *(unsigned long *)(b + 32) + 16, pos;
        for (k = b[48]; k && !r; k--, at += 40) {
            pos = at;
            if (FAPI_FAILED(DosSeek(h, &pos)) || DosRead(h, b, 4) != 4)
                break;
            pos = *(unsigned long *)b;
            if (pos && !FAPI_FAILED(DosSeek(h, &pos)) && DosRead(h, b, 8) == 8 &&
                *(unsigned long *)b == 0x31535441UL && b[4] == 1)
                r = GK_WIN;
        }
    } else
#endif
    if (k == 64 && b[0] == 'M' && b[1] == 'Z') {
        unsigned long pos = *(unsigned long *)(b + 0x3C);
        unsigned n = FAPI_FAILED(DosSeek(h, &pos)) ? 0 : DosRead(h, b, 96);
        if (FAPI_FAILED(n) || n < 16)
            ;
        else if (b[0] == 'C' && b[1] == 'H')
            r = !(b[14] & FX_FLAG_GUI) ? 0 : b[14] & FX_FLAG_GUITEXT ? GK_FX : GK_WIN;
        else if (n >= 64 && b[0] == 'N' && b[1] == 'E')
            r = b[0x36] == 2 && !(b[0x0D] & 0x80) ? GK_WIN : 0;
        else if (n == 96 && b[0] == 'P' && b[1] == 'E' && !b[2])
            r = b[0x5C] == 2 && !(b[0x17] & 0x20) ? GK_WIN : 0;
    }
    DosClose(h);
    return r;
}

static struct fapi_queue gq;            /* Schlange der Oberflaeche      */
static int gui_open(void)               /* laeuft sie?                   */
{
    gq.hq = 0;
    return !DosQueue(QUEUE_OPEN, &gq, GN_QUEUE);
}

/* ueber SSH angemeldet (SSHSRV setzt die Variable): den Bildschirm dieses
   Rechners sieht der Benutzer nicht */
static int remote(void)
{
    return DosGetEnv("SSH_CLIENT", cbuf, 80) != FAPI_ERROR;
}

/* START gaebe einem FX-Programm der laufenden Oberflaeche sonst eine
   eigene Textsitzung, die leer nach vorn kommt */
static int gui_prog(int kind)
{
    if (kind != GK_FX || remote() || !gui_open())
        return 0;
    DosQueue(QUEUE_CLOSE, &gq, 0);
    return 1;
}

/* Programm der laufenden Oberflaeche geben (gq offen) und
   warten, bis es geladen ist. cl: voller Pfad und Argumente.
   -> Ergebnis wie WinExec (> 31 = gestartet), 0 = keine Antwort,
   3 = kein Speicher fuer die Uebergabe */
static unsigned gui_exec(const char *cl)
{
    char *cur = cbuf + 512;             /* vorn arbeitet run_win          */
    struct gnexec __far *e;
    unsigned sel, gs, i, r = 3;

    sel = DosAllocShrSeg(sizeof(struct gnexec), 0);
    if (FAPI_FAILED(sel))
        goto out;
    e = (struct gnexec __far *)MK_FP(sel, 0);
    if (DosQCurDir(cur))
        cur[0] = 0;
    do {
        gs = DosGiveSeg(sel, gq.pid);
        if (FAPI_FAILED(gs)) {
            r = 3;
            break;
        }
        e->magic = GN_MAGIC;
        e->version = GN_VERSION;
        e->res = 0;
        for (i = 0; (e->dir[i] = cur[i]) != 0; i++)
            ;
        for (i = 0; (e->cmd[i] = cl[i]) != 0; i++)
            ;
        gq.request = GQ_EXEC;
        gq.len = sizeof(struct gnexec);
        gq.data = (unsigned long)gs << 16;
        gq.prty = 0;
        if (DosQueue(QUEUE_WRITE, &gq, 0)) {
            r = 0;
            break;
        }
        while ((r = e->res) == 0) {
            DosSleep(20);
            if (FAPI_FAILED(DosQueue(QUEUE_QUERY, &gq, 0)))
                break;                  /* Oberflaeche beendet           */
        }
    } while (r == 1);                   /* sie startet gerade ein anderes */
    DosFreeSeg(sel);
out:
    DosQueue(QUEUE_CLOSE, &gq, 0);
    return r;
}

/* Grafisches Programm: laeuft die Oberflaeche, startet sie es, und CMD ist
   gleich wieder bereit; sonst startet GUI.EXE mit dem Programm (wie
   "GUI Programm": CMD wartet auf ihr Ende, START nimmt eine Sitzung) */
#define CLSZ (FAPI_PATHLEN + FAPI_ARGLEN)       /* cl in run_program     */
static int run_win(char *path, char *args, int sync, char *cl)
{
    char *in = cbuf;                    /* DGROUP ist fast voll           */
    unsigned r, k;

    if (remote()) {
        eputs("Grafische Programme laufen nicht \x81" "ber SSH.\n");
        errorlevel = 1;
        return 1;
    }
    if (path[0] && path[1] == ':' && path[2] != '\\' &&
        !DosQCurDirD(up(path[0]) - 'A', in)) {
        if (slen(in) > 3)               /* D:PROG.EXE: Verzeichnis von D: */
            scat(in, "\\", FAPI_PATHLEN);
        scat(in, path + 2, FAPI_PATHLEN);
    } else
        scopy(in, path, FAPI_PATHLEN);
    dir_abs(in, cl);
    no_dots(cl);
    for (k = 0; cl[k] && cl[k] != ' '; k++)
        ;
    if (cl[k]) {                        /* Leerzeichen im Pfad: "..."     */
        scopy(in, cl, FAPI_PATHLEN);
        cl[0] = '"';
        scopy(cl + 1, in, CLSZ - 1);
        scat(cl, "\"", CLSZ);
    }
    k = slen(cl);
    if (gui_open()) {
        if (*args) {
            scat(cl, " ", CLSZ);
            scat(cl, args, CLSZ);
        }
        r = gui_exec(cl);
        if (r > 31) {
            errorlevel = 0;
            return 1;
        }
        if (r == 3)                     /* WinExec kennt keine 3         */
            exec_error(EXEC_ERR_NOMEM);
        else
            puts("Die Oberfl\x84" "che konnte das Programm nicht starten - siehe GUI.LOG.\n");
        errorlevel = 1;
        return 1;
    }
    if (k + slen(args) + 2 > FAPI_ARGLEN) {
        puts("Befehlszeile zu lang.\n");
        errorlevel = 1;
        return 1;
    }
    scopy(in, cl, FAPI_PATHLEN + 2);
    if (FAPI_FAILED(DosGetEnv("COMSPEC", cl, CLSZ)) || cl[1] != ':')
        scopy(cl, "C:", CLSZ);
    scopy(cl + 2, "\\DOS\\GUI.EXE", CLSZ - 2);
    if (!exists(cl)) {
        puts("Grafische Programme brauchen die Oberfl\x84" "che (\\DOS\\GUI.EXE).\n");
        errorlevel = 1;
        return 1;
    }
    scat(cl, " ", CLSZ);
    scat(cl, in, CLSZ);
    if (*args) {
        scat(cl, " ", CLSZ);
        scat(cl, args, CLSZ);
    }
    r = DosExecPgm(cl, sync == 3 ? EXEC_REPLACE : sync == 1 ? EXEC_SYNC : EXEC_ASYNC);
    if (r) {
        exec_error(r);
        errorlevel = 1;
    } else if (sync == 1)
        errorlevel = F2(FAPI_QCHILDRC, 1, 0) & 0xFF;
    return 1;
}

/* PIF-Datei (PIFEDIT, pif.h): Verzeichnis, Parameter und Einstellungen der
   DOS-Box daraus, das Programm laeuft in dieser Sitzung. Alles in cbuf
   hinter dem, was run_program und run_win benutzen (DGROUP ist fast voll) */
static char pif_busy;
static int run_pif(const char *path, const char *args, int sync, int call)
{
    struct pif *p = (struct pif *)(cbuf + 1024);
    char *cl = cbuf + 1536, *old = cbuf + 2048, *box = cbuf + 2560;
    unsigned n;
    if (pif_busy || pif_load(path, (unsigned char *)cbuf, p) <= 1) {
        puts("Das ist keine g\x81ltige PIF-Datei.\n");
        errorlevel = 1;
        return 1;
    }
    pif_home(path, p);
    scopy(cl, p->prog, 400);
    if (*args || (p->par[0] && !same(p->par, "?"))) {
        scat(cl, " ", 400);
        scat(cl, *args ? args : p->par, 400);
    }
    if (DosQCurDir(old))
        old[0] = 0;
    n = p->dir[0] && !FAPI_FAILED(DosChDir(p->dir));
    if (n && p->dir[1] == ':')
        DosSelectDisk(up(p->dir[0]) - 'A');
    scopy(box, "BOXINI=", 8);
    pif_box(p, box + 7);
    DosSetEnv(box);
    pif_busy = 1;
    run_program(cl, sync, call);
    pif_busy = 0;
    DosSetEnv("BOXINI=");
    if (n && old[0]) {
        DosSelectDisk(up(old[0]) - 'A');
        DosChDir(old);
    }
    return 1;
}

static int run_program(char *cmd, int sync, int call)
{
    static char path[FAPI_PATHLEN], cl[CLSZ];
    char *args = next_word(cmd);
    unsigned wl, i, k, r;
    int type, kind;

    for (wl = k = 0; cmd[wl] && (k || cmd[wl] != ' '); wl++)
        if (cmd[wl] == '"')
            k = !k;
    type = find_program(cmd, wl, path);
#ifdef FAPI32
    if (type == 0 && (same(cmd, "COMMAND") || same(cmd, "COMMAND.COM"))) {
        type = find_program("DOSBOX", 6, path);         /* docs/BOX-7X.md  */
        if (args[0] == '/' && up(args[1]) == 'C' && args[2] == ' ')
            args = skip(args + 3);
    }
#endif
    if (type == 0 && (same(cmd, "COMMAND") || same(cmd, "COMMAND.COM")) &&
        !FAPI_FAILED(DosGetEnv("MDOS", path, sizeof(path)))) {
        scat(path, "\\FREEDOS.IMG", sizeof(path));    /* steht im Kernel   */
        type = 1;                       /* fuer COMMAND in der Box mit  */
                                        /* dem eingestellten DOS-Kern   */
        if (args[0] == '/' && up(args[1]) == 'C' && args[2] == ' ')
            args = skip(args + 3);      /* COMMAND /C x = Box mit x     */
    }
    if (type == 2 && pif_busy)          /* .CMD braucht cbuf selbst        */
        type = 0;
    if (type == 0) {
        eputs("Befehl oder Dateiname nicht gefunden.\n");
        errorlevel = 1;                 /* fuer ||                      */
        return 1;
    }
    /* type 3/4 (.COM, .BAT) und DOS-.EXE: der Kernel startet sie in
       einer DOS-Box (6.0) */
    if (type == 2 && sync == 1) {
        r = run_batch(path, args);
        if (bdepth > 0 && !call)
            batch_stop = 1;             /* ohne CALL: Kette, nicht zurueck */
        return r;
    }
    if (type == 5)
        return run_pif(path, args, sync, call);
    kind = type == 1 ? gui_kind(path) : 0;
    if (kind == GK_WIN || (!*args && gui_prog(kind)))   /* REGEDIT, POPUP: */
        return run_win(path, args, sync, cl);           /* mit Schaltern hier */
    k = 0;
    if (type == 2) {                    /* START x.BAT: CMD /C x.BAT */
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", cl, sizeof(cl))))
            for (; cl[k]; k++)
                ;
        else
            for (; "CMD.EXE"[k]; k++)
                cl[k] = "CMD.EXE"[k];
        cl[k++] = ' '; cl[k++] = '/'; cl[k++] = 'C'; cl[k++] = ' ';
    }
    for (i = 0; path[i] && path[i] != ' '; i++)
        ;
    wl = path[i];                       /* Leerzeichen: der Kernel nimmt */
    if (wl)                             /* den Namen in "..."            */
        cl[k++] = '"';
    for (i = 0; path[i] && k < sizeof(cl) - 3; i++)
        cl[k++] = path[i];
    if (wl)
        cl[k++] = '"';
    if (slen(args) >= FAPI_ARGLEN) {        /* Argumente, ohne Programmpfad */
        puts("Befehlszeile zu lang.\n");
        return 1;
    }
    if (*args) {
        cl[k++] = ' ';
        for (i = 0; args[i] && k < sizeof(cl) - 1; i++)
            cl[k++] = args[i];
    }
    cl[k] = 0;
    if (k >= FAPI_PATHLEN) {
        puts("Befehlszeile zu lang.\n");
        return 1;
    }
    k = sync != 2 && mac_pass(path, args);   /* CMD erbt die Makros   */
    r = DosExecPgm(cl, sync == 3 ? EXEC_REPLACE : sync == 2 ? EXEC_DETACH :
                       sync ? EXEC_SYNC :
                       gui_prog(kind) ? EXEC_DETACH : EXEC_ASYNC);
    if (k)
        set_var("DOSKEYF", "");
    if (r) {
        exec_error(r);
        errorlevel = 1;
    } else if (sync == 1) {
        r = F2(FAPI_QCHILDRC, 1, 0);    /* Bit 8: abgebrochen          */
        errorlevel = r & 0xFF;          /* fuer IF ERRORLEVEL          */
        ran_prog = r >> 8;              /* nur dann die Rueckfrage (ein */
        r = 0;                          /* exit(-1) ist kein Strg+C)    */
    } else if (sync == 2) {             /* Meldung nicht in die Umleitung */
        static const char m[] = "Das Programm l\x84uft im Hintergrund (DETACH).\n";
        DosWrite(con_out, m, sizeof(m) - 1);    /* (gehoert dem Programm) */
    }
    return 1;
}

/* ---- Hauptschleife ----------------------------------------------------- */
/* SHUTDOWN/POWEROFF/REBOOT [/R] [/H] [/NOW] [/T:n]: ohne Schalter mit
   Rueckfrage; /NOW sofort; /T:n zaehlt n Sekunden herunter, Esc bricht ab */
static void cmd_shutdown(int r, char *arg)
{
    char w[16];
    char *p;
    int now = 0, t = -1, k = 0;

    for (p = arg; *p; p = next_word(p)) {
        word(p, w, sizeof(w));
        if (same(w, "/R"))
            r = 1;
        else if (same(w, "/NOW"))
            now = 1;
        else if (w[0] == '/' && up(w[1]) == 'T' && w[2] == ':') {
            t = 0;
            for (k = 3; w[k] >= '0' && w[k] <= '9' && t < 3600; k++)
                t = t * 10 + (w[k] - '0');
        } else if (!same(w, "/H")) {
            eputs("Ung\x81ltiger Schalter - ");
            eputs(w);
            eputs("\n");
            return;
        }
    }
    if (t < 0 && !now &&
        !confirm(r ? "Alle Programme beenden und neu starten (J/N)? "
                   : "Alle Programme beenden und herunterfahren (J/N)? "))
        return;
    for (; t > 0; t--) {
        puts(r ? "\rNeustart in " : "\rHerunterfahren in ");
        put_numx((unsigned long)t, 0, 0);
        puts(" s - Esc bricht ab ");
        for (k = 0; k < 10; k++) {
            DosSleep(100);
            if ((KbdPeek() & 0xFF) == 0x1B) {
                KbdCharIn();
                puts("\rAbgebrochen.                                  \n");
                return;
            }
        }
    }
    if (k == 10)                        /* nach dem Zaehler: neue Zeile    */
        puts("\n");
    DosShutdown(r);
}

/* ---- PUSHD/POPD/DIRS, HISTORY, WHICH (wie FreeCOM/NT) -----------------
   Verzeichnisstapel je Sitzung, Segment erst beim ersten PUSHD. */
#define NPUSH 8
#define PUSHSZ FAPI_CURDIRLEN
static unsigned push_sel, push_n;

static void cmd_dirs(void)
{
    char __far *d;
    unsigned i, k;
    char c[2];

    c[1] = 0;
    for (i = push_n; i > 0; i--) {      /* oben zuerst                  */
        d = MK_FP(push_sel, (i - 1) * PUSHSZ);
        for (k = 0; d[k]; k++) {
            c[0] = d[k];
            puts(c);
        }
        puts("\n");
    }
}

static void cmd_pushd(char *arg)
{
    static char cur[FAPI_CURDIRLEN];
    char __far *d;
    unsigned k;

    if (!*arg) {                        /* wie NT: ohne Ziel = DIRS     */
        cmd_dirs();
        return;
    }
    if (push_n == NPUSH) {
        puts("Verzeichnisstapel voll (8).\n");
        return;
    }
    if (!push_sel) {
        push_sel = DosAllocSeg(NPUSH * PUSHSZ);
        if (FAPI_FAILED(push_sel) || !push_sel) {
            push_sel = 0;
            eputs("Nicht gen\x81gend Arbeitsspeicher.\n");
            return;
        }
    }
    if (DosQCurDir(cur) != 0)
        return;
    d = MK_FP(push_sel, push_n * PUSHSZ);
    for (k = 0; cur[k]; k++)
        d[k] = cur[k];
    d[k] = 0;
    cd_drive = 1;
    if (arg[1] == ':' && !*skip(arg + 2)) {         /* PUSHD A:          */
        if (DosSelectDisk(up(arg[0]) - 'A') == 0)
            push_n++;
        else
            eputs("Ung\x81ltiges Laufwerk.\n");
    } else if (cmd_cd(arg))             /* nur merken, wenn gewechselt   */
        push_n++;
}

static void cmd_popd(void)
{
    static char p[FAPI_CURDIRLEN];
    char __far *d;
    unsigned k;

    if (!push_n) {
        puts("Verzeichnisstapel leer.\n");
        return;
    }
    d = MK_FP(push_sel, --push_n * PUSHSZ);
    for (k = 0; d[k] && k < sizeof(p) - 1; k++)
        p[k] = d[k];
    p[k] = 0;
    go_dir(p, 1);
}

/* HISTORY [n]: letzte Befehle (ohne diesen Aufruf), n = nur die letzten n */
static void cmd_history(char *arg)
{
    unsigned n = 0;
    while (*arg >= '0' && *arg <= '9')
        n = n * 10 + (unsigned)(*arg++ - '0');
    hist_show(n);
}

/* WHICH Name...: Makro, interner Befehl oder Programm (wie es CMD startet) */
static int cmd_which(char *arg)
{
    static char w[80], out[FAPI_PATHLEN];
    unsigned i, wl;
    int r = 0, ty;

    if (!*arg) {
        eputs("Syntax: WHICH Name [...]\n");
        return 1;
    }
    while (*arg) {
        word(arg, w, sizeof(w));
        arg = next_word(arg);
        wl = slen(w);
        puts(w);
        if (mac_sel && mac_find(w, wl) != 0xFFFF)
            puts(": Makro (DOSKEY/ALIAS)\n");
        else {
            for (i = 0; builtin[i] && !same(w, builtin[i]); i++)
                ;
            if (builtin[i])
                puts(": interner Befehl\n");
            else if ((ty = find_program(w, wl, out)) != 0) {
                puts(": ");
                puts(out);
                puts(ty == 2 ? " (Stapeldatei)\n" : ty == 4 ? " (DOS-Stapeldatei, DOS-Box)\n" :
                     ty == 3 ? " (DOS-Programm, DOS-Box)\n" :
                     ty == 5 ? " (PIF-Datei, DOS-Box)\n" : "\n");
            } else {
                puts(": nicht gefunden\n");
                r = 1;
            }
        }
    }
    errorlevel = r;
    return 1;
}

static int execute(char *l)
{
    char *cmd = skip(l), *arg;

    if (!*cmd)
        return 1;
    if (*cmd == C_BLOCK)
        return blk_exec(blk_T);
    if (*cmd == '(' && (arg = match_par(cmd)) != 0) {
        *arg = 0;
        return run_chain(cmd + 1);
    }
    for (arg = cmd; *arg; arg++)        /* ^| ^< ^> ^^ sind jetzt Text    */
        if (*arg > 0 && *arg < 7)
            *arg = enc_c[*arg - 1];
    arg = next_word(cmd);
    {                                   /* "CD..", "CD\DOS", "DIR/W": wie bei
                                           MS-DOS endet ein interner Befehl
                                           auch an . \ / (ECHO. siehe unten) */
        static char cw[12];
        unsigned n, i, wl;
        for (wl = 0; cmd[wl] && cmd[wl] != ' '; wl++)
            ;
        for (n = 0; cmd[n] && cmd[n] != ' ' && cmd[n] != '.' && cmd[n] != '\\' &&
             cmd[n] != '/' && n < sizeof(cw) - 1; n++)
            cw[n] = cmd[n];
        cw[n] = 0;
        if (n && cmd[n] && cmd[n] != ' ' && !same(cw, "ECHO")) {
            for (i = 0; builtin[i] && !same(cw, builtin[i]); i++)
                ;
            if (builtin[i] && !find_program(cmd, wl, cbuf)) {
                arg = cmd + n;
                cmd = cw;
            }
        }
    }

    if (cmd[0] && cmd[1] == ':' && (cmd[2] == 0 || cmd[2] == ' ')) {
        unsigned r;
        cd_was();
        r = DosSelectDisk(up(cmd[0]) - 'A');
        cd_note();
        if (r == FAPI_ERR_NOTREADY)
            not_ready_d(up(cmd[0]) - 'A');
        else if (r == FAPI_ERROR)
            eputs("Ung\x81ltiges Laufwerk.\n");
    } else if (same(cmd, "CLS"))
        VioCls();
    else if (same(cmd, "DIR"))
        cmd_dir(arg);
    else if (same(cmd, "TYPE"))
        cmd_type(arg);
    else if (same(cmd, "COPY"))
        cmd_copy(arg);
    else if (same(cmd, "DEL") || same(cmd, "ERASE"))
        cmd_del(arg);
    else if (same(cmd, "MD") || same(cmd, "MKDIR"))
        cmd_md(arg, 0);
    else if (same(cmd, "RD") || same(cmd, "RMDIR"))
        cmd_md(arg, 1);
    else if (same(cmd, "REN") || same(cmd, "RENAME"))
        cmd_ren(arg);
    else if (same(cmd, "SHUTDOWN") || same(cmd, "POWEROFF") || same(cmd, "REBOOT"))
        cmd_shutdown(same(cmd, "REBOOT"), arg);
    else if (same(cmd, "CD") || same(cmd, "CHDIR") || same(cmd, "CDD")) {
        cd_drive = same(cmd, "CDD");
        cmd_cd(arg);
    } else if (same(cmd, "PUSHD"))
        cmd_pushd(arg);
    else if (same(cmd, "POPD"))
        cmd_popd();
    else if (same(cmd, "DIRS"))
        cmd_dirs();
    else if (same(cmd, "HISTORY"))
        cmd_history(arg);
    else if (same(cmd, "WHICH"))
        return cmd_which(arg);
    else if (same(cmd, "BEEP")) {               /* BEEP [Hz [ms]]          */
        const char *q = arg;
        long hz = 880, ms = 150;
        if (*q) {
            hz = strtol_(&q);
            q = skip((char *)q);
            if (*q)
                ms = strtol_(&q);
        }
        if (hz < 37 || hz > 32767 || ms < 0 || ms > 10000 ||
            DosBeep((unsigned)hz, (unsigned)ms))
            eputs("Syntax: BEEP [Hz (37-32767) [ms]]\n");
    } else if (same(cmd, "TITLE"))              /* wie NT                  */
        VioSetTitle(*arg ? (unsigned)arg : 0);
    else if (same(cmd, "ALIAS")) {              /* FreeCOM: = DOSKEY-Makros */
        if (!*arg) {
            if (mac_len)
                mac_write(STDOUT);
        } else
            cmd_doskey(arg);
    }
    else if (same(cmd, "VER"))
        cmd_ver();
    else if (same(cmd, "VOL"))
        cmd_vol(arg);
    else if (same(cmd, "DATE"))
        cmd_date(arg);
    else if (same(cmd, "TIME"))
        cmd_time(arg);
    else if (same(cmd, "DOSKEY"))
        cmd_doskey(arg);
    else if (same(cmd, "ECHO")) {
        if (same(arg, "OFF"))
            echo_on = 0;
        else if (same(arg, "ON"))
            echo_on = 1;
        else if (!*arg)
            puts(echo_on ? "ECHO ist eingeschaltet.\n" : "ECHO ist ausgeschaltet.\n");
        else {
            puts(arg);
            puts("\n");
        }
    } else if (up(cmd[0]) == 'E' && up(cmd[1]) == 'C' && up(cmd[2]) == 'H' &&
               up(cmd[3]) == 'O' && (cmd[4] == '.' || cmd[4] == ':')) {
        puts(cmd + 5);                  /* ECHO. = Leerzeile            */
        puts("\n");
    } else if (same(cmd, "SET"))
        cmd_set(arg);
    else if (same(cmd, "PATH")) {
        if (!*arg) {
            if (FAPI_FAILED(DosGetEnv("PATH", pbuf, sizeof(pbuf))) || !pbuf[0])
                puts("Kein Pfad\n");
            else {
                puts("PATH=");
                puts(pbuf);
                puts("\n");
            }
        } else
            set_var("PATH", arg[0] == ';' && !arg[1] ? "" : arg);
    } else if (same(cmd, "PROMPT"))
        set_var("PROMPT", arg);
    else if (same(cmd, "REM"))
        ;
    else if (same(cmd, "PAUSE")) {
        puts("Eine beliebige Taste dr\x81\x63ken . . .");
        key_in();
        puts("\n");
    } else if (same(cmd, "GOTO")) {
        if (bdepth)
            cmd_goto(&bat[bdepth - 1], arg);
    } else if (same(cmd, "SHIFT")) {
        if (bdepth)
            bat[bdepth - 1].shift++;
    } else if (same(cmd, "IF"))
        return run_chain(cmd);
    else if (same(cmd, "FOR"))
        return cmd_for(arg);
    else if (same(cmd, "BREAK"))
        on_off("BREAK", &break_on, arg);
    else if (same(cmd, "VERIFY"))
        on_off("VERIFY", &verify_on, arg);
    else if (same(cmd, "KEYS")) {               /* OS/2: Befehlsspeicher */
        if (same(arg, "LIST"))
            cmd_doskey("/HISTORY");
        else
            on_off("KEYS", &keys_on, arg);
    } else if (same(cmd, "TRUENAME"))
        cmd_truename(arg);
    else if (same(cmd, "CHCP")) {               /* wie OS/2: CODEPAGE=   */
        unsigned n = 0, i, c;
        for (; *arg >= '0' && *arg <= '9'; arg++)
            n = n * 10 + (unsigned)(*arg - '0');
        if (n && FAPI_FAILED(DosSetCp(n))) {
            puts("Codeseite ");
            put_numx(n, 0, 0);
            puts(" ist nicht vorbereitet (CODEPAGE= in der CONFIG.SYS).\n");
        } else if (!n) {
            puts("Aktive Codeseite: ");
            put_numx(DosGetCp(), 0, 0);
            puts("\nVorbereitete Codeseiten:");
            for (i = 0; (c = DosCpList(i)) != 0; i++) {
                putc(' ');
                put_numx(c, 0, 0);
            }
            puts(i ? "\n" : " 437\n");
        }
    } else if (same(cmd, "CTTY"))
        cmd_ctty(arg);
    else if (same(cmd, "LH") || same(cmd, "LOADHIGH")) {
        while (*arg == '/')                     /* /L:... /S: ohne Wirkung */
            arg = next_word(arg);
        if (*arg)
            return run_program(arg, 1, 0);
    } else if (same(cmd, "EXEC")) {             /* wie bash: CMD wird ersetzt */
        if (*arg)
            run_program(arg, 3, 0);             /* kehrt nur mit Fehler zurueck */
        else
            eputs("Syntax: EXEC Programm [Argumente]\n");
    } else if (same(cmd, "DETACH")) {
        if (*arg)
            run_program(arg, 2, 0);
        else
            eputs("Syntax: DETACH Programm [Argumente]\n");
    } else if (same(cmd, "SETLOCAL"))
        setlocal();
    else if (same(cmd, "ENDLOCAL"))
        endlocal();
    else if (same(cmd, "CALL")) {
        if (same(arg, "/Y")) {                  /* Stapeldatei schrittweise */
            unsigned char os = step;
            int ol = step_lvl, r;
            arg = next_word(arg);
            step = 1;
            step_lvl = bdepth + 1;
            r = *arg ? run_program(arg, 1, 1) : 1;
            step = os;
            step_lvl = ol;
            return r;
        }
        if (*arg == ':' && arg[1])
            return call_label(arg);
        if (*arg)
            return run_program(arg, 1, 1);
    } else if (same(cmd, "HILFE") || same(cmd, "HELP") || same(cmd, "?")) {
        static char hb[80];
        unsigned bi;
        if (*arg) {                     /* HELP Befehl = Befehl /?       */
            word(arg, hb, sizeof(hb) - 4);
            for (bi = 0; builtin[bi] && !same(hb, builtin[bi]); bi++)
                ;
            if (!builtin[bi]) {         /* intern: Liste unten           */
                bi = slen(hb);
                hb[bi] = ' '; hb[bi + 1] = '/'; hb[bi + 2] = '?'; hb[bi + 3] = 0;
                return run_program(hb, 1, 0);
            }
        }
        cmd_help();
    }
    else if (same(cmd, "START")) {
        if (!*arg)
            eputs("Syntax: START Programm [Argumente]\n");
        else
            run_program(arg, 0, 0);
    } else if (same(cmd, "EXIT")) {
        if (same(arg, "/B")) {                  /* EXIT /B [n]: Stapeldatei */
            unsigned v[3];
            arg = next_word(arg);
            if (bdepth) {                       /* bzw. Unterprogramm       */
                if (nums(arg, v))
                    errorlevel = v[0] & 0xFF;
                bat[bdepth - 1].pos = bat[bdepth - 1].len;
                jump = 1;
                return 1;
            }
        }
        if (!permanent) {
            unsigned v[3];
            if (nums(arg, v)) {                 /* EXIT n wie NT: Rueck-  */
                errorlevel = v[0] & 0xFF;       /* gabewert der Sitzung   */
                exit_n = 1;
            }
            return 0;
        }
        puts("Dieser Befehlsinterpreter ist permanent (/P) und kann nicht beendet werden.\n");
    } else {
        unsigned n;                             /* "TEXTE\" = CD /D (4DOS)  */
        if (!*arg && !bdepth) {
            word(cmd, pbuf, sizeof(pbuf));
            n = slen(pbuf);
            if (n && pbuf[n - 1] == '\\') {
                if (n > 1 && pbuf[n - 2] != ':')
                    pbuf[n - 1] = 0;
                go_dir(pbuf, 1);
                return 1;
            }
        }
        return run_program(cmd, 1, 0);
    }
    return 1;
}

/* ---- Umleitung und Pipes ----------------------------------------------
   befehl < ein > aus, >> anhaengen, 2> fehler, 2>&1, 1>&2, a | b | c. Wie COMMAND.COM biegt der
   Befehlsinterpreter seine eigenen Standard-Handles um; gestartete Programme
   erben sie. Linke Teile einer Pipe laufen gleichzeitig im Hintergrund
   (COMMAND /C), der Kernel puffert dazwischen. */
#define NSEG 4
static struct seg {
    char *cmd, *in, *out, *err;
    unsigned char append, eapp;
    unsigned char edup;                 /* 2>&1: 1 vor > Datei, 2 dahinter */
    unsigned char odup;                 /* 1>&2                          */
} sg[NSEG];
static int sg_err;                      /* STDERR kommt vor              */
static unsigned char joined;            /* STDERR = Eintrag von STDOUT: DosDup
                                           gibt der Kopie eine eigene Stelle
                                           in der Datei, beide muessen also
                                           zusammen umziehen             */

/* Dateinamen hinter < oder > herausloesen: in eigenen Puffer kopieren und
   in der Zeile durch Leerzeichen ersetzen */
static char *take_name(char **pp)
{
    static char nb[NSEG * 2][FAPI_PATHLEN];
    static int ni;
    char *p = *pp, *d = nb[ni++ % (NSEG * 2)];
    unsigned k = 0;

    int q = 0;

    while (*p == ' ')
        p++;
    while (*p && (q || (*p != ' ' && *p != '<' && *p != '>' && *p != '|'))) {
        if (*p == '"')                  /* "Name mit Leerzeichen" wie NT */
            q = !q;
        else if (k < FAPI_PATHLEN - 1)
            d[k++] = *p;
        *p++ = ' ';
    }
    d[k] = 0;
    *pp = p;
    return d;
}

static int parse_line(char *l)
{
    static const struct seg none;
    int n = 0, q = 0, h, app;
    char *p;

    sg_err = 0;
    sg[0] = none;
    sg[0].cmd = p = l;
    for (;;) {
        if (p == sg[n].cmd) {                   /* (a > b) bleibt ganz    */
            p = skip(p);
            if (*p == '(' && match_par(p))
                p = match_par(p) + 1;
        }
        if (!*p)
            break;
        if (*p == '"') {
            q = !q;
            p++;
        } else if (q) {
            p++;
        } else if (*p == '^' && p[1]) {
            p += 2;
        } else if (*p == '|') {
            *p++ = 0;
            if (++n == NSEG)
                return -1;
            sg[n] = none;
            sg[n].cmd = p;
        } else if (*p == '<') {
            *p++ = ' ';
            sg[n].in = take_name(&p);
        } else if (*p == '>') {
            h = 1;                              /* 1> und 2> nur einzeln  */
            if (p > sg[n].cmd && (p[-1] == '1' || p[-1] == '2') &&
                (p - 1 == sg[n].cmd || p[-2] == ' ' || p[-2] == ')')) {
                h = p[-1] - '0';
                p[-1] = ' ';
            }
            *p++ = ' ';
            app = *p == '>';
            if (app)
                *p++ = ' ';
            if (h == 2)
                sg_err = 1;
            if (*p == '&' && (p[1] == '1' || p[1] == '2')) {
                if (h == 2 && p[1] == '1')
                    sg[n].edup = sg[n].out ? 2 : 1;
                else if (h == 1 && p[1] == '2')
                    sg[n].odup = 1;
                *p++ = ' ';
                *p++ = ' ';
            } else if (h == 2) {
                sg[n].eapp = (unsigned char)app;
                sg[n].err = take_name(&p);
            } else {
                sg[n].append = (unsigned char)app;
                sg[n].out = take_name(&p);
            }
        } else
            p++;
    }
    for (q = 0; q <= n; q++)                    /* "ECHO x> D": Platz der  */
        if (sg[q].in || sg[q].out || sg[q].err || sg[q].edup || sg[q].odup) {
            for (p = sg[q].cmd; *p; p++)        /* ausgeben                */
                ;
            while (p > sg[q].cmd && p[-1] == ' ')
                *--p = 0;
        }
    return n + 1;
}

static unsigned slen2(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

/* Teil einer Pipe im Hintergrund: COMMAND /C teil */
static void run_bg(char *cmd)
{
    static char cl[FAPI_PATHLEN + FAPI_ARGLEN];
    unsigned k = 0, i;

    if (FAPI_FAILED(DosGetEnv("COMSPEC", cl, sizeof(cl))))
        for (; "CMD.EXE"[k]; k++)
            cl[k] = "CMD.EXE"[k];
    else
        k = slen2(cl);
    cl[k++] = ' '; cl[k++] = '/'; cl[k++] = 'C'; cl[k++] = ' ';
    cmd = skip(cmd);
    if (*cmd == C_BLOCK) {
        eputs("Hinter einem Block \x81" "ber mehrere Zeilen geht keine Pipe.\n");
        return;
    }
    for (i = 0; cmd[i] && k < sizeof(cl) - 2; i++) {
        if (cmd[i] > 0 && cmd[i] < 7) {
            cl[k++] = '^';
            cl[k++] = enc_c[cmd[i] - 1];
        } else
            cl[k++] = cmd[i];
    }
    cl[k] = 0;
    if (k >= FAPI_PATHLEN) {
        puts("Befehlszeile zu lang.\n");
        return;
    }
    i = DosExecPgm(cl, EXEC_BG);
    if (i)
        exec_error(i);
}

/* FOR %v ... DO Befehl > %v.TXT: steht %v hinter dem ersten Umleitungs-
   zeichen des Befehls, gehoert der ganze Rest zum Befehl und wird erst je
   Durchlauf zerlegt (wie NT; sonst entstand eine Datei "%v.TXT") */
static int for_redir(const char *l)
{
    const char *p = skip((char *)l), *b;
    char v;
    int q = 0;
    if (!same(p, "FOR"))
        return 0;
    while (*p && *p != '%')
        p++;
    if (!*p || !(v = p[1]))
        return 0;
    for (b = p + 2; *b && !(b[0] == ')' && same(skip((char *)b + 1), "DO")); b++)
        ;
    for (; *b; b++) {
        if (*b == '"')
            q ^= 1;
        if (!q && (*b == '|' || *b == '<' || *b == '>'))
            break;
    }
    for (; *b; b++)
        if (*b == '%' && b[1] == v)
            return 1;
    return 0;
}

/* eine Eingabezeile mit Umleitungen und Pipes ausfuehren; 0 = EXIT */
static int execute_line(char *l)
{
    static unsigned hh[2];
    unsigned save_in, save_out, save_err = 0, h, prev = 0, old_con;
    int n, i, rc = 1, simple = 1, w;
    unsigned char jo = joined;
    char *p = skip(l);

    if (*p == '(' && match_par(p))
        p = match_par(p) + 1;
    for (; *p; p++)
        if (*p == '|' || *p == '<' || *p == '>')
            simple = 0;
    if (simple || for_redir(l))
        return execute(l);
    n = parse_line(l);
    if (n < 0) {
        eputs("Zu viele Teile in der Pipe.\n");
        return 1;
    }
    save_in = DosDup(STDIN);
    save_out = DosDup(STDOUT);
    if (FAPI_FAILED(save_in) || FAPI_FAILED(save_out)) {
        eputs("Zu viele offene Dateien (FILES=).\n");
        return 1;
    }
    if (jo) {
        save_err = save_out;
        DosDup2(save_out, STDERR);
    } else if (sg_err) {
        save_err = DosDup(STDERR);
        if (FAPI_FAILED(save_err))
            save_err = 0;
    }
    old_con = con_out;                  /* Ausgabe vor der Umleitung     */
    con_out = save_out;
    for (i = 0; i < n; i++) {
        if (prev) {                             /* Eingabe aus der Pipe */
            DosDup2(prev, STDIN);
            DosClose(prev);
            prev = 0;
        }
        if (sg[i].in) {
            h = DosOpen(sg[i].in);
            if (FAPI_FAILED(h)) {
                eputs("Datei nicht gefunden.\n");
                break;
            }
            DosDup2(h, STDIN);
            DosClose(h);
        }
        if (i < n - 1) {
            /* alle Pipes belegt: der vordere Teil frueherer Zeilen laeuft
               im Hintergrund noch aus ("A | gibtsnicht" kehrt sofort
               zurueck) - bis 5 s warten statt den Befehl auszulassen */
            for (w = 0; (h = DosPipe(hh)) != 0 && w < 100; w++)
                DosSleep(50);
            if (h) {
                eputs("Keine Pipe mehr frei.\n");
                break;
            }
            DosDup2(hh[1], STDOUT);
            DosClose(hh[1]);
            prev = hh[0];
        } else
            DosDup2(save_out, STDOUT);
        if (save_err)
            DosDup2(save_err, STDERR);
        if (sg[i].edup == 1)
            DosDup2(STDOUT, STDERR);
        if (sg[i].odup)
            DosDup2(STDERR, STDOUT);
        if (sg[i].err) {
            h = sg[i].eapp ? DosAppend(sg[i].err) : DosCreate(sg[i].err);
            if (FAPI_FAILED(h)) {
                DosDup2(save_out, STDOUT);
                file_error(h);
                break;
            }
            DosDup2(h, STDERR);
            DosClose(h);
        }
        if (sg[i].out) {
            h = sg[i].append ? DosAppend(sg[i].out) : DosCreate(sg[i].out);
            if (FAPI_FAILED(h)) {
                DosDup2(save_out, STDOUT);
                file_error(h);
                break;
            }
            DosDup2(h, STDOUT);
            DosClose(h);
        }
        if (sg[i].edup == 2)
            DosDup2(STDOUT, STDERR);
        joined = sg[i].edup == 2 || sg[i].odup || (sg[i].edup && !sg[i].out) ||
                 (jo && !sg[i].edup && !sg[i].err && !sg[i].out && i == n - 1);
        if (i < n - 1)
            run_bg(sg[i].cmd);
        else
            rc = execute(sg[i].cmd);
        DosDup2(save_out, STDOUT);              /* eigene Ausgabe zurueck */
        DosDup2(save_in, STDIN);
    }
    if (prev)
        DosClose(prev);
    DosDup2(save_in, STDIN);
    DosDup2(save_out, STDOUT);
    if (save_err) {
        DosDup2(save_err, STDERR);
        if (!jo)
            DosClose(save_err);
    }
    joined = jo;
    con_out = old_con;
    DosClose(save_in);
    DosClose(save_out);
    return rc;
}

#ifdef FAPI32
#define join_test()                     /* DosDup teilt die Stelle ohnehin */
#else
/* CMD /C x > DATEI 2>&1: haben STDOUT und STDERR denselben Eintrag geerbt?
   Dann bewegt sich die Stelle des einen mit der des anderen */
static void join_test(void)
{
    static unsigned long o, e, w;
    if (DosQHandType(STDOUT) != HT_FILE || DosQHandType(STDERR) != HT_FILE)
        return;
    o = e = 0;
    fapi_call(FAPI_SEEK, STDOUT, (unsigned)&o, 1);
    fapi_call(FAPI_SEEK, STDERR, (unsigned)&e, 1);
    if (o != e)
        return;
    if (o) {
        w = o - 1;
        DosSeek(STDOUT, &w);
    } else if (DosWrite(STDOUT, "\n", 1) != 1)  /* noch leer             */
        return;
    w = 0;
    fapi_call(FAPI_SEEK, STDERR, (unsigned)&w, 1);
    joined = w != o;
    w = o;
    DosSeek(STDOUT, &w);
    if (!o)
        DosNewSize(STDOUT, &o);
}
#endif

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *p;

    ctry_init();
    join_test();
    DosGetArgs(args);
    for (p = args; *p && !same(p, "/C"); p = next_word(p))
        if (same(p, "/P"))              /* nicht das /P in /C DEL /P ...  */
            permanent = 1;
    /* Gruppenrichtlinie wie NT (docs/REGISTRY.md): 2 sperrt die Eingabe-
       aufforderung, 1 dazu Stapeldateien. Die Start-Shell (/P) bleibt,
       CMD /C mit einem Befehl auch (Umleitungen, Pipes, GPUPDATE). */
    if (!permanent)
        dis_cmd = (unsigned char)pol_dword(POL_SYS, "DisableCMD", 0);
    for (p = args; *p; p = next_word(p)) {
        if (same(p, "/STEP"))           /* vom Kernel nach F8 beim Start */
            step = 1;
        else if (p[0] == '/') {
            if (up(p[1]) == 'C' && (p[2] == ' ' || !p[2])) {
                run_chain(next_word(p));    /* COMMAND /C befehl: ausfuehren, Ende */
                DosExit(errorlevel);        /* Rueckgabewert durchreichen */
            }
        }
    }

    if (dis_cmd) {
        puts(dis_txt);
        puts("Weiter mit einer Taste ...");
        KbdCharIn();
        DosExit(1);
    }
    puts("CMD.EXE - Befehlsinterpreter f\x81r AT-DOS " ATDOS_VER "\n"
         "HILFE zeigt die verf\x81gbaren Befehle.\n\n");
    if (permanent && !FAPI_FAILED(DosGetEnv("NOTSTART", pbuf, sizeof(pbuf))) &&
        pbuf[0] == '1') {               /* F5 beim Start (docs/NOTSTART.md) */
        notstart();
        permanent = 2;                  /* AUTOEXEC.CMD auslassen        */
    } else if (permanent) {
        autochk();
        if (!step)                      /* F8: Treiber evtl. ausgelassen */
            newhw();
    }
    if (permanent) {
        if (!FAPI_FAILED(DosGetEnv("TEMP", pbuf, sizeof(pbuf))) && pbuf[0])
            DosMkDir(pbuf);             /* fehlt %TEMP%: anlegen        */
    }
    /* AUTOEXEC.CMD ist die native Startdatei; AUTOEXEC.BAT gehoert (wie bei
       OS/2) der DOS-Box und bleibt unangetastet */
    if (permanent == 1 && exists("\\AUTOEXEC.CMD") &&
        (!step || step_ask("AUTOEXEC.CMD ausf\x81hren"))) {
        if (!run_batch("\\AUTOEXEC.CMD", ""))
            return;
        echo_on = 1;
        puts("\n");
    }
    step = 0;                           /* F8 gilt nur fuer den Start    */
    mac_inherit();                      /* Makros der Elternsitzung     */
    for (;;) {
        static char mx[CMDLEN];
        unsigned i;
        if (echo_on)
            show_prompt();
        if (!read_line()) {             /* Strg+D = EXIT (/P bleibt)     */
            if (!execute("EXIT"))
                break;
            continue;
        }
        expand(0, mac_expand(line, mx, sizeof(mx)) ? mx : line);
        for (i = 0; (mx[i] = ebuf[i]) != 0; i++)
            ;                           /* ebuf braucht run_chain selbst */
        if (!run_chain(mx))
            break;
    }
    if (exit_n)
        DosExit(errorlevel);
}

/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - kleine Befehlszeile zum Ausprobieren
 *
 * Steckt im Kernelabbild, damit auch eine Diskette ohne Platte bedienbar
 * ist. Kein CMD: das wird ein FAPI32-Programm (docs/KERNEL-7X.md). */
#include "nk.h"

#define LINE    76
#define NHIST   8
#define ROWS    22
#define BLOCK   32768                   /* COPY */

uint16_t cp437_uni(uint8_t c);          /* utf.c, wie im Kernel */
uint32_t utf8_put(char *d, uint16_t u);
uint16_t utf8_get(const char **s, uint32_t *len);
uint16_t uni_up(uint16_t u);

static char cwd[NK_PATHMAX] = "C:\\";   /* UTF-8, Wurzel mit \ am Ende */
static char hist[NHIST][LINE + 1];
static unsigned nhist;
static int32_t brk;
static unsigned rows;                   /* seit der letzten Pause */
static int stop;                        /* Strg+C: Ausgabe abbrechen */

void *memset(void *d, int c, uint32_t n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}
void *memcpy(void *d, const void *s, uint32_t n)
{
    char *p = d;
    const char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

static uint32_t len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static int32_t outh = 1;                /* > Datei: deren Handle */
static int32_t outerr;
static void outn(const char *s, uint32_t n)
{
    int32_t r = nk_write(outh, s, n);
    if (r < (int32_t)n && !outerr)
        outerr = r < 0 ? r : NK_E_FULL;
}
static void out(const char *s) { outn(s, len(s)); }

/* rechtsbuendig in w Stellen */
static void num(uint32_t v, unsigned w, char fill)
{
    char b[12];
    unsigned i = sizeof b;
    do
        b[--i] = (char)('0' + v % 10);
    while (v /= 10);
    while (i && sizeof b - i < w)
        b[--i] = fill;
    outn(b + i, sizeof b - i);
}

static void out8(const char *s)         /* UTF-8 -> CP437 */
{
    uint32_t n = len(s), k = 0;
    char b[128];
    while (n) {
        uint16_t u = utf8_get(&s, &n);
        unsigned c;
        for (c = u < 128 ? u : 128; c < 256 && cp437_uni((uint8_t)c) != u; c++)
            ;
        b[k++] = (char)(c < 256 ? c : '?');
        if (k == sizeof b || !n) {
            outn(b, k);
            k = 0;
        }
    }
}

static uint16_t key(void)               /* 0 = Strg+C */
{
    int32_t h[2] = { 0, brk };
    uint16_t k;
    for (;;) {
        int32_t r = nk4(NK_WAIT, h, 2, NKW_ANY, NK_FOREVER);
        if (r == 1 || r < 0)
            return 0;
        if (nk5(NK_READ, 0, NK_U(&k), 2, NK_POS, NK_POS) == 2)
            return k;
    }
}

static void newline(void)
{
    out("\n");
    if (nk_wait1(brk, 0) == 0)
        stop = 1;
    if (outh != 1 || ++rows < ROWS || stop)
        return;
    out("-- weiter mit einer Taste --");
    if (!key())
        stop = 1;
    out("\r                            \r");
    rows = 0;
}

static void error(int32_t r)
{
    int32_t alt = outh;
    outh = 1;                           /* Fehler immer auf den Schirm */
    switch (r) {
    case NK_E_NOTFOUND: out("Nicht gefunden"); break;
    case NK_E_IO:       out("Datenträger nicht lesbar"); break;
    case NK_E_EXISTS:   out("Gibt es schon"); break;
    case NK_E_FULL:     out("Datenträger voll"); break;
    case NK_E_DENIED:   out("Zugriff verweigert"); break;
    case NK_E_BUSY:     out("Wird gerade benutzt"); break;
    case NK_E_NOTEMPTY: out("Verzeichnis ist nicht leer"); break;
    case NK_E_VOLUME:   out("Geht nur innerhalb eines Laufwerks"); break;
    case NK_E_NOMEM:    out("Kein Speicher frei"); break;
    case NK_E_FORMAT:   out("Das ist kein Programm für AT-DOS 7"); break;
    case NK_E_ARG:      out("Ungültige Angabe"); break;
    default:            out("Fehler "); num((uint32_t)-r, 1, ' ');
    }
    out("\n");
    outh = alt;
}

/* --- Pfade -------------------------------------------------------------- */

/* Eingabe (CP437) an cwd: d wird ein ganzer Pfad in UTF-8. 0 = zu lang */
static int full(char *d, const char *s)
{
    uint32_t n;
    char *const max = d + NK_PATHMAX - 4;

    if (s[0] && s[1] == ':') {
        d[0] = (char)uni_up((uint8_t)s[0]);
        d[1] = ':';
        d[2] = '\\';
        n = 3;
        s += 2;
    } else if (*s == '\\' || *s == '/') {
        memcpy(d, cwd, n = 3);
    } else
        memcpy(d, cwd, n = len(cwd));
    while (*s) {
        const char *from;
        while (*s == '\\' || *s == '/')
            s++;
        for (from = s; *s && *s != '\\' && *s != '/'; s++)
            ;
        if (s == from || (s - from == 1 && *from == '.'))
            continue;
        if (s - from == 2 && from[0] == '.' && from[1] == '.') {
            while (n > 3 && d[--n] != '\\')
                ;
            continue;
        }
        if (n > 3)
            d[n++] = '\\';
        for (; from < s; from++) {
            if (d + n >= max)
                return 0;
            n += utf8_put(d + n, cp437_uni((uint8_t)*from));
        }
    }
    d[n] = 0;
    return 1;
}

static char path[NK_PATHMAX], path2[NK_PATHMAX];

static int32_t open(const char *arg, struct nk_fileinfo *i)
{
    int32_t h = full(path, arg) ? nk3(NK_OPEN, path, len(path), 0) : NK_E_ARG;
    if (h >= 0)
        nk2(NK_FILEINFO, h, i);
    return h;
}

/* --- Befehle ------------------------------------------------------------ */

static void date(uint32_t t)            /* Sekunden seit 1970 */
{
    static const uint8_t tage[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31,
                                    30, 31 };
    uint32_t d = t / 86400, y = 1970, m = 0, n;
    while (d >= (n = y & 3 || y == 2100 ? 365 : 366)) {
        d -= n;
        y++;
    }
    for (; d >= (n = tage[m] + (m == 1 && !(y & 3) && y != 2100)); m++)
        d -= n;
    num(d + 1, 2, '0'); out("."); num(m + 1, 2, '0'); out("."); num(y, 4, '0');
    out("  "); num(t / 3600 % 24, 2, '0'); out(":"); num(t / 60 % 60, 2, '0');
}

static void dir(const char *arg)
{
    static struct nk_dirent d;
    struct nk_fileinfo i;
    uint32_t files = 0, dirs = 0, kb = 0;
    int32_t h = open(arg, &i), r;

    if (h < 0) {
        error(h);
        return;
    }
    if (!(i.attr & NKA_DIR)) {
        out("Das ist kein Verzeichnis\n");
        nk1(NK_CLOSE, h);
        return;
    }
    out("Verzeichnis von ");
    out8(path);
    newline();
    while (!stop && !(r = nk2(NK_READDIR, h, &d))) {
        if (d.i.mtime)
            date(d.i.mtime);
        else
            out("                 ");
        if (d.i.attr & NKA_DIR) {
            dirs++;
            out("  <DIR>       ");
        } else {
            files++;
            kb += (d.i.size_lo + 1023) >> 10;
            out("  ");
            num(d.i.size_lo, 10, ' ');
            out("  ");
        }
        out8(d.name);
        newline();
    }
    nk1(NK_CLOSE, h);
    if (stop)
        return;
    if (r != NK_E_NOTFOUND)
        error(r);
    num(files, 7, ' '); out(" Dateien, "); num(kb, 1, ' '); out(" KB, ");
    num(dirs, 1, ' '); out(" Verzeichnisse\n");
}

static void cd(const char *arg)
{
    struct nk_fileinfo i;
    int32_t h;

    if (!*arg) {
        out8(cwd);
        out("\n");
        return;
    }
    h = open(arg, &i);
    if (h < 0) {
        error(h);
        return;
    }
    nk1(NK_CLOSE, h);
    if (i.attr & NKA_DIR)
        memcpy(cwd, path, len(path) + 1);
    else
        out("Das ist kein Verzeichnis\n");
}

static void type(const char *arg)
{
    static char b[512];
    struct nk_fileinfo i;
    int32_t h = open(arg, &i), n, k, from;
    unsigned col = 0;

    if (h < 0) {
        error(h);
        return;
    }
    while (!stop && (n = nk5(NK_READ, h, NK_U(b), sizeof b, NK_POS, NK_POS)) > 0)
        for (k = from = 0; k < n && !stop; k++) {
            if (b[k] == 26)             /* Strg+Z: Textende wie bei DOS */
                goto ende;
            if (b[k] == '\r' || b[k] == '\b' || b[k] == '\f' || b[k] == '\t')
                b[k] = ' ';
            if (b[k] != '\n' && ++col < 80 && k + 1 < n)
                continue;
            outn(b + from, (uint32_t)(k - from + (b[k] != '\n')));
            from = k + 1;
            if (b[k] == '\n' || col == 80) {
                col = 0;
                newline();
            }
        }
    if (!stop && n < 0)
        error(n);
ende:
    if (col)
        out("\n");
    nk1(NK_CLOSE, h);
}

/* --- Dateien aendern ---------------------------------------------------- */

static int32_t open2(uint32_t flags)
{
    return nk3(NK_OPEN, path2, len(path2), flags);
}

/* path2 = Ziel; ist es ein Verzeichnis, kommt der Name aus path dazu */
static int32_t target(const char *arg)
{
    struct nk_fileinfo i;
    uint32_t n, k;
    int32_t h;

    if (!full(path2, *arg ? arg : "."))
        return NK_E_ARG;
    h = open2(0);
    if (h < 0)
        return h == NK_E_NOTFOUND ? 0 : h;
    nk2(NK_FILEINFO, h, &i);
    nk1(NK_CLOSE, h);
    if (!(i.attr & NKA_DIR))
        return 0;
    n = len(path2);
    if (path2[n - 1] != '\\')
        path2[n++] = '\\';
    for (k = len(path); path[k - 1] != '\\'; k--)
        ;
    if (n + len(path + k) >= NK_PATHMAX)
        return NK_E_ARG;
    memcpy(path2 + n, path + k, len(path + k) + 1);
    return 0;
}

static void copy(const char *von, const char *nach)
{
    static char ziel[NK_PATHMAX];
    char *b = 0;                        /* nur geliehen */
    struct nk_fileinfo i;
    int32_t h = open(von, &i), z = -1, r, n = 0;
    uint32_t k;
    int ersetzen = 0;

    if (h < 0) {
        error(h);
        return;
    }
    r = i.attr & NKA_DIR ? NK_E_ARG : target(nach);
    if (!r) {
        z = r = open2(NKF_CREATE | NKF_EXCL | NKF_WRITE);
        if (r == NK_E_EXISTS) {
            /* Erst daneben, dann in einem Schritt tauschen: bricht es ab,
             * ist die alte Datei noch da */
            ersetzen = 1;
            memcpy(ziel, path2, len(path2) + 1);
            for (k = len(path2); path2[k - 1] != '\\'; k--)
                ;
            memcpy(path2 + k, "~COPY.TMP", 10);
            z = r = open2(NKF_CREATE | NKF_TRUNC | NKF_WRITE);
        }
    }
    if (z >= 0) {
        r = nk3(NK_MEM_ALLOC, 0, BLOCK, NKP_R | NKP_W);
        b = r < 0 ? 0 : (char *)r;
        while (r >= 0 && !stop && (n = nk5(NK_READ, h, NK_U(b), BLOCK,
                                           NK_POS, NK_POS)) > 0) {
            r = nk_write(z, b, (uint32_t)n);
            if (r < n) {                /* halb geschrieben: voll */
                r = r < 0 ? r : NK_E_FULL;
                break;
            }
            if (!nk_wait1(brk, 0))
                stop = 1;
        }
        if (n < 0)
            r = n;
        i.attr &= NKA_READONLY | NKA_HIDDEN | NKA_SYSTEM | NKA_ARCHIVE;
        if (r >= 0 && !stop)
            r = nk3(NK_SETINFO, z, &i, NKI_ATTR | NKI_TIME);
        nk1(NK_CLOSE, z);
        if (r >= 0 && !stop && ersetzen)
            r = nk5(NK_RENAME, NK_U(path2), len(path2), NK_U(ziel), len(ziel),
                    NKR_REPLACE);
        if (r < 0 || stop)
            nk2(NK_REMOVE, path2, len(path2));
        if (b)
            nk2(NK_MEM_FREE, b, BLOCK);
    }
    nk1(NK_CLOSE, h);
    if (r < 0)
        error(r);
    else
        out(stop ? "^C, nichts kopiert\n" : "Kopiert\n");
}

/* REN alt neu: neu ohne Pfad bleibt im Verzeichnis, mit Pfad zieht es um */
static void ren(const char *von, const char *nach)
{
    int32_t r = NK_E_ARG;
    uint32_t k;

    for (k = 0; nach[k] && nach[k] != '\\' && nach[k] != '/' &&
                nach[k] != ':'; k++)
        ;
    if (*nach && full(path, von)) {
        if (nach[k])
            r = target(nach);
        else {
            uint32_t n = len(path);
            memcpy(path2, path, n);
            while (path2[n - 1] != '\\')
                n--;
            for (k = 0; nach[k] && n < NK_PATHMAX - 4; k++)
                n += utf8_put(path2 + n, cp437_uni((uint8_t)nach[k]));
            path2[n] = 0;
            r = 0;
        }
    }
    if (!r)
        r = nk5(NK_RENAME, NK_U(path), len(path), NK_U(path2), len(path2), 0);
    if (r)
        error(r);
}

static void del(const char *arg, int dir)       /* DEL, RD */
{
    struct nk_fileinfo i;
    int32_t h = *arg ? open(arg, &i) : NK_E_ARG;
    if (h >= 0) {
        nk1(NK_CLOSE, h);
        h = !(i.attr & NKA_DIR) == !dir ? nk2(NK_REMOVE, path, len(path))
                                        : NK_E_ARG;
    }
    if (h < 0)
        error(h);
}

static void md(const char *arg)
{
    int32_t h = *arg && full(path, arg)
                ? nk3(NK_OPEN, path, len(path),
                      NKF_CREATE | NKF_EXCL | NKF_DIR) : NK_E_ARG;
    if (h < 0)
        error(h);
    else
        nk1(NK_CLOSE, h);
}

static void vol(void)
{
    struct nk_volinfo v;
    unsigned c, n = 0;
    char name[4] = "C: ";
    for (c = 'A'; c <= 'Z'; c++)
        if (!nk2(NK_VOLINFO, c, &v)) {
            name[0] = (char)c;
            out(name);
            num(v.total_kb >> 10, 6, ' ');
            out(" MB, ");
            num(v.free_kb >> 10, 5, ' ');
            out(" MB frei  ");
            out(v.fs);
            out("  ");
            out(v.label);
            out("\n");
            n++;
        }
    if (!n)
        out("Keine lesbare Festplatte gefunden\n");
}

static void mem(void)
{
    struct nk_sysinfo s;
    nk1(NK_SYSINFO, &s);
    num(s.total_pages * 4, 8, ' '); out(" KB Speicher ab 1 MB\n");
    num(s.free_pages * 4, 8, ' '); out(" KB frei, davon ");
    num(s.cache_pages * 4, 1, ' ');
    out(" KB als Zwischenspeicher genutzt\n");
    num(s.dirty_pages * 4, 8, ' '); out(" KB noch nicht auf der Platte\n");
    num(s.procs, 8, ' '); out(" Prozesse, ");
    num(s.threads, 1, ' '); out(" Threads\n");
}

static void help(void)
{
    out("DIR [Pfad]   Verzeichnis zeigen        CD [Pfad]   wechseln\n"
        "TYPE Datei   Text zeigen               D:          Laufwerk wechseln\n"
        "COPY von nach                          DEL Datei   löschen\n"
        "REN alt neu  umbenennen, verschieben   MD, RD      Verzeichnis anlegen, "
        "löschen\n"
        "VOL          Laufwerke                 MEM         Speicher\n"
        "CLS          Bild löschen              HELP        diese Übersicht\n"
        "Befehl > Datei schreibt die Ausgabe in eine Datei, >> hängt sie an. "
        "Namen mit\nLeerzeichen bei zwei Angaben in \"...\".\n"
        "Alles andere startet ein Programm (.EXE), aus dem Verzeichnis oder "
        "aus C:\\\n"
        "Strg+C beendet das laufende Programm, Strg+Alt+Entf startet neu.\n");
}

/* --- Programme ---------------------------------------------------------- */

static int32_t start(const char *name, const char *args)
{
    struct nk_start s = { .std = { 0, outh, -1 }, .filter = NK_ALLCALLS };
    static char file[LINE + 8], utf[3 * LINE];
    uint32_t n = len(name), k;
    int32_t h = NK_E_NOTFOUND;

    for (k = n; k && name[k - 1] != '.' && name[k - 1] != '\\'; k--)
        ;
    memcpy(file, name, n + 1);
    if (!k || name[k - 1] != '.')
        memcpy(file + n, ".EXE", 5);
    s.args = utf;
    for (; *args; args++)
        s.args_len += utf8_put(utf + s.args_len, cp437_uni((uint8_t)*args));
    s.name = path;
    if (full(path, file)) {
        s.name_len = len(path);
        h = nk1(NK_PROC_START, &s);
    }
    for (k = 0; file[k] && file[k] != '\\' && file[k] != ':'; k++)
        ;
    if (h == NK_E_NOTFOUND && !file[k]) {       /* nur ein Name: C:\ */
        memcpy(path, "C:\\", 4);
        for (n = 3, k = 0; file[k]; k++)
            n += utf8_put(path + n, cp437_uni((uint8_t)file[k]));
        s.name_len = n;
        h = nk1(NK_PROC_START, &s);
    }
    return h;
}

static void run(const char *name, const char *args)
{
    struct nk_procinfo i;
    int32_t w[2];

    w[0] = start(name, args);
    w[1] = brk;
    if (w[0] == NK_E_NOTFOUND) {
        out("Befehl oder Programm nicht gefunden, HELP zeigt die Befehle\n");
        return;
    }
    if (w[0] < 0) {
        error(w[0]);
        return;
    }
    while (nk4(NK_WAIT, w, 2, NKW_ANY, NK_FOREVER) == 1) {
        nk2(NK_PROC_KILL, w[0], 255);
        nk_wait1(w[0], NK_FOREVER);
        out("^C\n");
    }
    if (!nk2(NK_PROC_INFO, w[0], &i) && i.state == NKS_EXIT && i.rc) {
        out("Rückgabewert ");
        if (i.rc < 0)
            out("-");
        num((uint32_t)(i.rc < 0 ? -i.rc : i.rc), 1, ' ');
        out("\n");
    }
    nk1(NK_CLOSE, w[0]);
}

/* --- Eingabezeile ------------------------------------------------------- */

static void back(unsigned n)
{
    while (n--)
        out("\b");
}

static void input(char *b, unsigned max)
{
    unsigned n = 0, at = 0, h = nhist, old;

    for (;;) {
        uint16_t k = key();
        const char *neu = 0;

        old = n;
        switch (k) {
        case 0:                         /* Strg+C: Zeile verwerfen */
            out("^C\n");
            *b = 0;
            return;
        case 13:
            outn(b + at, n - at);
            out("\n");
            b[n] = 0;
            return;
        case 27: neu = ""; break;
        case NKK_LEFT: if (at) { at--; back(1); } continue;
        case NKK_RIGHT: if (at < n) outn(b + at++, 1); continue;
        case NKK_HOME: back(at); at = 0; continue;
        case NKK_END: outn(b + at, n - at); at = n; continue;
        case NKK_UP:
            if (h && nhist - h < NHIST)
                neu = hist[--h % NHIST];
            break;
        case NKK_DOWN:
            if (h < nhist)
                neu = ++h < nhist ? hist[h % NHIST] : "";
            break;
        case 8:
            if (!at)
                continue;
            at--;
            back(1);
            /* fallthrough */
        case NKK_DEL:
            if (at == n)
                continue;
            for (n--, old = at; old < n; old++)
                b[old] = b[old + 1];
            outn(b + at, n - at);
            out(" ");
            back(n - at + 1);
            continue;
        default:
            if (k < 32 || k > 255 || n == max)
                continue;
            for (old = n++; old > at; old--)
                b[old] = b[old - 1];
            b[at] = (char)k;
            outn(b + at, n - at);
            at++;
            back(n - at);
            continue;
        }
        if (!neu)
            continue;
        back(at);                       /* ganze Zeile ersetzen */
        n = at = len(neu);
        memcpy(b, neu, n);
        outn(b, n);
        for (k = 0; at < old; at++, k++)        /* Rest der alten */
            out(" ");
        back(k);
        at = n;
    }
}

static int is(const char *a, const char *b)
{
    while (*a && uni_up((uint8_t)*a) == (uint8_t)*b)
        a++, b++;
    return !*a && !*b;
}

/* Anfuehrungszeichen weg. zwei: ab dem ersten Leerzeichen ausserhalb beginnt
 * die zweite Angabe */
static char *angabe(char *s, int zwei)
{
    char *d = s;
    int in = 0;
    for (; *s && (in || !zwei || *s != ' '); s++)
        if (*s == '"')
            in = !in;
        else
            *d++ = *s;
    while (*s == ' ')
        s++;
    *d = 0;
    return s;                           /* d <= s: steht noch da */
}

/* "> Datei" oder ">> Datei" abtrennen und oeffnen */
static int32_t umleiten(char *p)
{
    uint32_t fl = NKF_CREATE | NKF_WRITE | NKF_APPEND, n;
    int in = 0;

    for (; *p && (in || *p != '>'); p++)
        if (*p == '"')
            in = !in;
    if (!*p)
        return 1;
    *p++ = 0;
    if (*p == '>')
        p++;
    else
        fl |= NKF_TRUNC;
    while (*p == ' ')
        p++;
    angabe(p, 0);
    for (n = len(p); n && p[n - 1] == ' '; n--)
        p[n - 1] = 0;
    return *p && full(path2, p) ? open2(fl) : NK_E_ARG;
}

void _start(const char *args)
{
    static char line[LINE + 1];
    char *p, *arg, *arg2;
    uint32_t n;

    (void)args;
    brk = nk2(NK_CREATE, NKO_BREAK, 0);
    out("\nHELP zeigt die Befehle.\n");
    for (;;) {
        out("\n");
        out8(cwd);
        out(">");
        n = len(cwd);
        input(line, n < 40 ? LINE - n : 36);
        for (p = line; *p == ' '; p++)
            ;
        if (!*p)
            continue;
        memcpy(hist[nhist++ % NHIST], line, len(line) + 1);
        outerr = 0;
        outh = umleiten(p);
        if (outh < 0) {
            error(outh);
            outh = 1;
            continue;
        }
        for (arg = p; *arg && *arg != ' '; arg++)
            ;
        while (*arg == ' ')
            *arg++ = 0;
        for (n = len(arg); n && arg[n - 1] == ' '; n--)
            arg[n - 1] = 0;
        rows = 1;
        stop = 0;
        nk_wait1(brk, 0);               /* altes Strg+C vergessen */
        arg2 = 0;
        if (is(p, "COPY") || is(p, "REN"))
            arg2 = angabe(arg, 1);
        if (arg2)
            angabe(arg2, 0);
        else if (is(p, "DIR") || is(p, "CD") || is(p, "TYPE") || is(p, "DEL") ||
                 is(p, "MD") || is(p, "RD"))
            angabe(arg, 0);
        if (is(p, "DIR"))
            dir(arg);
        else if (is(p, "CD"))
            cd(arg);
        else if (is(p, "TYPE"))
            type(arg);
        else if (is(p, "COPY"))
            copy(arg, arg2);
        else if (is(p, "REN"))
            ren(arg, arg2);
        else if (is(p, "DEL") || is(p, "RD"))
            del(arg, is(p, "RD"));
        else if (is(p, "MD"))
            md(arg);
        else if (is(p, "VOL"))
            vol();
        else if (is(p, "MEM"))
            mem();
        else if (is(p, "CLS"))
            out("\f");
        else if (is(p, "HELP"))
            help();
        else if (p[1] == ':' && !p[2])
            cd(p);
        else
            run(p, arg);
        if (outh != 1) {
            nk1(NK_CLOSE, outh);
            outh = 1;
            if (outerr)
                error(outerr);
        }
    }
}

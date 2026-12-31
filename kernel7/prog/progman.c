/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PROGMAN: Programm-Manager, die erste Oberflaeche der 7.x
 *
 * Gruppen mit Symbolen wie der Programm-Manager der 6.x (apps/task_progman.c)
 * und dieselbe Datei \DOS\ATPROG.INI (in der Codepage von Windows):
 *   [Gruppen]   1=Name|x|y|b|h|Zustand (0 normal, 1 Symbol, 2 gross)[|x|y] ...
 *               (hinten das mit der Maus verschobene Symbol: von links, von unten)
 *   [Gruppe n]  1=Titel|Befehl|Symboldatei|Nummer|Verzeichnis|Taste|Als Symbol[|x|y]
 *   [Settings]  Window=, SaveSettings=, MinOnRun=, Startup=, Order=,
 *               AutoArrange=, Look= (Platz in look.h)
 *   [Restrictions] NoRun=, NoClose=, NoSaveSettings=, NoFileMenu=, EditLevel=
 *               wie Windows 3.1; fehlt etwas, gilt \DOS\PROGMAN.INI
 * Andere Abschnitte bleiben, wie sie sind.
 *
 * Fenster in Fenstern kennt der Anzeigedienst nicht: die Gruppen zeichnet und
 * verdeckt dieses Programm selbst (paint), ihr Verschieben macht die Karte. */
#include "fapi32.h"
#include "ui.h"
#include "uifile.h"
#include "run.h"
#include "grpfile.h"
#include "../gui/help.h"
#include "sounds.h"

int memcmp(const void *a, const void *b, size_t n);
uint16_t cp437_uni(uint8_t c);          /* utf.c */
uint8_t uni_cp437(uint16_t u);

#define NGRP    20                      /* wie in der 6.x */
#define NITEM   50
#define CW      100                     /* Platz eines Symbols */
#define CH      76
#define EDGE    4                       /* Rand einer Gruppe */
#define TITLE   19
#define MINW    140
#define MINH    80
#define ME      1

struct item {
    char title[40], cmd[128], icon[80], dir[80];
    uint16_t hot;                       /* 100h Umschalt, 200h Strg, 400h Alt + Taste */
    uint8_t idx, small;
    uint8_t known;                      /* sym ist gesucht */
    int16_t px, py;                     /* frei hingelegt: Punkte ab der Ecke + 1; 0 = Raster */
    const struct symbol *sym;
    uint32_t proc;                      /* zuletzt gestartet, 0 = nie */
};
struct group {
    char name[32];
    int x, y, w, h, st;                 /* im Bereich unter dem Menue */
    int ix, iy;                         /* gezogenes Symbol: von links, von unten; -1 = Reihe */
    int n, sel, top;                    /* top: Bildlauf in Punkten */
    struct item *it;                    /* NITEM Stueck, erst bei Bedarf */
};
struct r { int x0, y0, x1, y1; };

static struct group g[NGRP];
static int ng, z[NGRP];                 /* z[0] = vorn */
static struct ui_win me;
static int want_look = -1;              /* Look= */
static uint8_t active, save_end = 1, small_run, auto_on = 1;
static char startup[32] = "Autostart";
static char *rest;                      /* fremde Abschnitte der INI */
static unsigned nrest;
static int frame_x = 40, frame_y = 30, frame_w = 700, frame_h = 480, frame_st = DS_NORMAL,
           placed;
static int leaving;                     /* 1 + Auswahl im Dialog Beenden */
static uint8_t no_run, no_close, no_save, no_file, level;       /* [Restrictions] */

static const char INI[] = "C:\\DOS\\ATPROG.INI", NEW[] = "C:\\DOS\\ATPROG.NEW";
static const char WIN_INI[] = "C:\\DOS\\PROGMAN.INI";     /* von Windows */
static const char ME_TITLE[] = "Programm-Manager";

/* --- Hilfen ------------------------------------------------------------------ */

static int upper(char c) { return (uint8_t)(c >= 'a' && c <= 'z' ? c - 32 : c); }
static int equal(const char *a, const char *b)
{
    while (*a && upper(*a) == upper(*b))
        a++, b++;
    return upper(*a) == upper(*b);
}
static int ends(const char *s, const char *e)
{
    unsigned n = ui_len(s), k = ui_len(e);
    return n >= k && equal(s + n - k, e);
}
static void number(char *d, int v)
{
    char b[12];
    unsigned i = 0, u = v < 0 ? (unsigned)-v : (unsigned)v;
    if (v < 0)
        *d++ = '-';
    do
        b[i++] = (char)('0' + u % 10);
    while (u /= 10);
    while (i)
        *d++ = b[--i];
    *d = 0;
}
static int value(const char *s)
{
    int v = 0, neg = *s == '-';
    for (s += neg; *s >= '0' && *s <= '9' && v < 100000; s++)
        v = v * 10 + *s - '0';
    return neg ? -v : v;
}
static int cut(struct r *a, const struct r *b)
{
    a->x0 = a->x0 < b->x0 ? b->x0 : a->x0;
    a->y0 = a->y0 < b->y0 ? b->y0 : a->y0;
    a->x1 = a->x1 > b->x1 ? b->x1 : a->x1;
    a->y1 = a->y1 > b->y1 ? b->y1 : a->y1;
    return a->x0 < a->x1 && a->y0 < a->y1;
}
static int inside(const struct r *a, int x, int y)
{
    return x >= a->x0 && x < a->x1 && y >= a->y0 && y < a->y1;
}
static void complain(const char *a, const char *b)
{
    char t[320];
    ui_copy(t, a, sizeof t);
    ui_add(t, b, sizeof t);
    ui_message(&me, ME_TITLE, t, UM_OK);
}

/* --- Symbole der Programme (run.c) -------------------------------------------- */

/* Symbole werden einmal gelesen */
static struct pic {
    char file[128];
    unsigned nr;
    struct symbol s;
} *pic;
static unsigned npic;
#define NPIC    160
static const struct symbol *symbol(const char *path, unsigned nr)
{
    unsigned i;
    uint32_t f;
    for (i = 0; i < npic; i++)
        if (pic[i].nr == nr && equal(pic[i].file, path))
            return &pic[i].s;
    if (!pic) {
        unsigned a = DosAllocMem(NPIC * sizeof *pic);
        if (FAPI_FAILED(a))
            return &dsp_about.sym[2];
        pic = (struct pic *)a;
    }
    if (npic == NPIC || ui_len(path) >= sizeof pic->file ||
        run_about(path, nr, &pic[npic].s, &f) <= (int)nr)
        return &dsp_about.sym[2];
    ui_copy(pic[npic].file, path, sizeof pic->file);
    pic[npic].nr = nr;
    return &pic[npic++].s;
}
/* cmd ist eine Befehlszeile oder (file) der Name einer Datei, der Leerzeichen haben darf */
static int find_icon(const char *cmd, int file, const char *dir, char *p, unsigned max)
{
    char q[132];
    if (!file || *cmd == '"')
        return run_find(cmd, dir, p, max);
    ui_copy(q, "\"", sizeof q);
    ui_add(q, cmd, sizeof q - 1);
    ui_add(q, "\"", sizeof q);
    return run_find(q, dir, p, max);
}
static const struct symbol *icon_of(const char *cmd, const char *icon, unsigned nr,
                                    const char *dir)
{
    char p[260];
    if (find_icon(*icon ? icon : cmd, *icon != 0, dir, p, sizeof p)) {
        if (ends(p, ".EXE"))
            return symbol(p, *icon ? nr : 0);
        if (ends(p, ".CMD"))
            return &dsp_about.sym[4];
    }
    return &dsp_about.sym[2];
}
static const struct symbol *sym(struct item *t)
{
    if (!t->known) {
        t->sym = icon_of(t->cmd, t->icon, t->idx, t->dir);
        t->known = 1;
    }
    return t->sym;
}

static uint32_t newest(void)            /* mein juengstes Programm */
{
    struct nk_procstat p;
    uint32_t id, self = 0, r = 0;
    for (id = 0; !nk2(NK_PROC_NEXT, id, &p); id = p.id)
        if (p.flags & NKQ_SELF)
            self = p.id;
        else if (self && p.parent == self)
            r = p.id;
    return r;
}
/* liefert die Nummer des Programms, 0 = ging nicht */
static uint32_t start(const char *title, const char *cmd, const char *dir, int small)
{
    if (!run_start(&me, ME_TITLE, title, cmd, dir, small))
        return 0;
    if (small_run)
        dsp_state(ME, DS_SYMBOL);
    return newest();
}

/* --- ATPROG.INI ---------------------------------------------------------------- */

static char *out;                       /* wird geschrieben */
static unsigned nout;
#define OUT_MAX 65536
static void put(const char *s)          /* CP437 -> Windows */
{
    for (; *s && nout < OUT_MAX; s++) {
        uint16_t u = cp437_uni((uint8_t)*s);
        out[nout++] = (char)(u < 256 ? u : '?');
    }
}
/* Feld: ein | darin ("CMD /C DIR | MORE") steht als 01h in der Datei, wie in der 6.x */
static void put_fld(const char *s)
{
    char b[2] = "";
    for (; *s; s++) {
        *b = *s == '|' ? 1 : *s;
        put(b);
    }
}
static void put_num(const char *a, int v)
{
    char b[12];
    number(b, v);
    put(a);
    put(b);
}
static void keys(void);
static int save(void)
{
    unsigned a = DosAllocMem(OUT_MAX), h, bad = 1, i;
    int k, t;
    char b[12];
    keys();
    if (FAPI_FAILED(a))
        return 0;
    out = (char *)a;
    nout = 0;
    put("[Settings]\r\n");
    put_num("Window=", frame_x);
    put_num(" ", frame_y);
    put_num(" ", frame_x + frame_w);
    put_num(" ", frame_y + frame_h);
    put_num(" ", frame_st == DS_BIG ? 3 : 1);
    put_num("\r\nSaveSettings=", save_end);
    put_num("\r\nMinOnRun=", small_run);
    put_num("\r\nAutoArrange=", auto_on);
    put_num("\r\nLook=", want_look < 0 ? 0 : want_look);
    put("\r\nStartup=");
    put(startup);
    put("\r\nOrder=");
    for (k = ng; k--; ) {               /* von hinten nach vorn */
        number(b, z[k] + 1);
        put(b);
        put(k ? " " : "\r\n\r\n[Gruppen]\r\n");
    }
    if (!ng)
        put("\r\n\r\n[Gruppen]\r\n");
    for (k = 0; k < ng; k++) {
        struct group *q = &g[k];
        number(b, k + 1);
        put(b);
        put("=");
        put_fld(q->name);
        put_num("|", q->x);
        put_num("|", q->y);
        put_num("|", q->w);
        put_num("|", q->h);
        put_num("|", q->st);
        if (q->ix >= 0) {
            put_num("|", q->ix);
            put_num("|", q->iy);
        }
        put("\r\n");
    }
    for (k = 0; k < ng; k++) {
        put_num("\r\n[Gruppe ", k + 1);
        put("]\r\n");
        for (t = 0; t < g[k].n; t++) {
            struct item *q = &g[k].it[t];
            number(b, t + 1);
            put(b);
            put("=");
            put_fld(q->title);
            put("|");
            put_fld(q->cmd);
            put("|");
            put_fld(q->icon);
            put_num("|", q->idx);
            put("|");
            put_fld(q->dir);
            put_num("|", q->hot);
            put_num("|", q->small);
            if (q->px) {
                put_num("|", q->px);
                put_num("|", q->py);
            }
            put("\r\n");
        }
    }
    if (nrest)
        put("\r\n");
    for (i = 0; i < nrest && nout < OUT_MAX; i++)
        out[nout++] = rest[i];
    /* erst ganz daneben, dann tauschen: nie eine halbe Datei */
    h = DosCreate(NEW);
    if (!FAPI_FAILED(h) && nout < OUT_MAX) {
        bad = DosWrite(h, out, nout) != nout;
        bad |= DosClose(h) != 0;
        if (!bad) {
            DosDelete(INI);
            bad = DosMove(NEW, INI) != 0;
        }
    }
    DosFreeMem(a);
    if (bad)
        complain("Das l\x84" "\xE1t sich nicht speichern: ", INI);
    return !bad;
}

static struct item *items(struct group *q)
{
    if (!q->it) {
        unsigned a = DosAllocMem(NITEM * sizeof *q->it);
        if (FAPI_FAILED(a))
            return 0;
        q->it = (struct item *)a;
    }
    return q->it;
}
static struct item *new_item(struct group *q)
{
    if (q->n == NITEM || !items(q))
        return 0;
    memset(&q->it[q->n], 0, sizeof *q->it);
    return &q->it[q->n++];
}
static struct group *new_group(const char *name)
{
    struct group *q = &g[ng];
    int i;
    if (ng == NGRP)
        return 0;
    memset(q, 0, sizeof *q);
    ui_copy(q->name, name, sizeof q->name);
    q->x = q->y = 16 + ng % 8 * 22;
    q->ix = -1;
    q->w = 4 * CW + 2 * EDGE + 8;
    q->h = 2 * CH + 2 * EDGE + TITLE + 8;
    for (i = ng; i; i--)
        z[i] = z[i - 1];
    z[0] = ng++;
    return q;
}
static const char *field(const char *s, char *d, unsigned max)
{
    unsigned n = 0;
    for (; *s && *s != '|'; s++)
        if (n + 1 < max)
            d[n++] = *s == 1 ? '|' : *s;
    d[n] = 0;
    return *s ? s + 1 : s;
}
static const char *numbers(const char *s, int *v)
{
    char b[16];
    s = field(s, b, sizeof b);
    *v = value(b);
    return s;
}
static void order(const char *s)        /* Order=: von hinten nach vorn */
{
    int i, k;
    while (*s) {
        k = value(s) - 1;
        while (*s && *s != ' ')
            s++;
        while (*s == ' ')
            s++;
        for (i = 0; i < ng && z[i] != k; i++)
            ;
        if (i == ng)
            continue;
        for (; i; i--)
            z[i] = z[i - 1];
        z[0] = k;
    }
}
/* ganze Datei, 0 = geht nicht; DosFreeMem gibt sie frei */
static char *slurp(const char *path, unsigned *size)
{
    unsigned h = DosOpen(path), a, n;
    *size = 0;
    if (FAPI_FAILED(h))
        return 0;
    a = DosAllocMem(OUT_MAX);
    if (!FAPI_FAILED(a))
        while (*size < OUT_MAX && (n = DosRead(h, (char *)a + *size, OUT_MAX - *size)) != 0 &&
               !FAPI_FAILED(n))
            *size += n;
    DosClose(h);
    return FAPI_FAILED(a) ? 0 : (char *)a;
}
/* Wert aus einer INI-Datei nach d; 0 = steht nicht darin */
static int ini_get(const char *t, unsigned size, const char *part, const char *name,
                   char *d, unsigned max)
{
    char line[160];
    unsigned i = 0, k, in = 0, m = ui_len(name);
    while (i < size) {
        for (k = 0; i < size && t[i] != '\n'; i++)
            if (t[i] != '\r' && k + 1 < sizeof line)
                line[k++] = (uint8_t)t[i] < 128 ? t[i] : (char)(uni_cp437((uint8_t)t[i]) ?: '?');
        i++;
        while (k && line[k - 1] == ' ')
            k--;
        line[k] = 0;
        if (*line == '[')
            in = (unsigned)equal(line, part);
        else if (in && k > m && line[m] == '=') {
            line[m] = 0;
            if (equal(line, name)) {
                for (k = m + 1; line[k] == ' '; k++)
                    ;
                ui_copy(d, line + k, max);
                return 1;
            }
        }
    }
    return 0;
}
static void restrictions(void)
{
    static const char *const name[] = { "NoRun", "NoClose", "NoSaveSettings", "NoFileMenu",
                                        "EditLevel" };
    static uint8_t *const to[] = { &no_run, &no_close, &no_save, &no_file, &level };
    unsigned n, i;
    char *t = slurp(WIN_INI, &n), b[8];
    for (i = 0; i < sizeof to / sizeof *to; i++)
        if ((nrest && ini_get(rest, nrest, "[Restrictions]", name[i], b, sizeof b)) ||
            (t && ini_get(t, n, "[Restrictions]", name[i], b, sizeof b))) {
            int v = value(b);
            *to[i] = (uint8_t)(v < 0 ? 0 : v > 9 ? 9 : v);
        }
    if (t)
        DosFreeMem((unsigned)t);
}
static int load(void)
{
    static char line[600], ord[80];
    unsigned i, k, size;
    char *t = slurp(INI, &size) ?: slurp(NEW, &size);   /* beim Tauschen ausgegangen */
    enum { OTHER, SET, LIST, ITEMS } in = OTHER;
    struct group *q = 0;
    int keep = 0;
    if (!t)
        return 0;
    for (i = 0; i < size; ) {
        unsigned from = i;
        const char *s;
        for (k = 0; i < size && t[i] != '\n'; i++)
            if (t[i] != '\r' && k + 1 < sizeof line) {
                uint8_t c = (uint8_t)t[i];
                line[k++] = c < 128 ? (char)c : (char)(uni_cp437(c) ?: '?');
            }
        line[k] = 0;
        i++;
        if (*line == '[') {
            keep = 0;
            q = 0;
            if (equal(line, "[Settings]"))
                in = SET;
            else if (equal(line, "[Gruppen]"))
                in = LIST;
            else if (!memcmp(line, "[Gruppe ", 8)) {
                in = ITEMS;
                k = (unsigned)value(line + 8);
                q = k && k <= (unsigned)ng ? &g[k - 1] : 0;
            } else {
                in = OTHER;
                keep = 1;
            }
        }
        if (keep) {                     /* t wird dabei nur kuerzer */
            if (!rest) {
                unsigned m = DosAllocMem(OUT_MAX);
                rest = FAPI_FAILED(m) ? 0 : (char *)m;
            }
            for (; rest && from < i && from < size; from++)
                rest[nrest++] = t[from];
            continue;
        }
        for (s = line; *s && *s != '='; s++)
            ;
        if (!*s || *line == ';')
            continue;
        line[s++ - line] = 0;
        if (in == SET) {
            if (equal(line, "Window")) {
                int v[5] = { 0, 0, 0, 0, 0 };
                for (k = 0; k < 5 && *s; k++) {
                    v[k] = value(s);
                    while (*s && *s != ' ')
                        s++;
                    while (*s == ' ')
                        s++;
                }
                if (k == 5 && v[2] - v[0] >= 200 && v[3] - v[1] >= 150) {
                    frame_x = v[0];
                    frame_y = v[1];
                    frame_w = v[2] - v[0];
                    frame_h = v[3] - v[1];
                    frame_st = v[4] == 3 ? DS_BIG : DS_NORMAL;
                    placed = 1;
                }
            } else if (equal(line, "SaveSettings"))
                save_end = value(s) != 0;
            else if (equal(line, "MinOnRun"))
                small_run = value(s) != 0;
            else if (equal(line, "AutoArrange"))
                auto_on = value(s) != 0;
            else if (equal(line, "Look"))
                want_look = value(s) >= 0 && value(s) < NLOOK ? value(s) : 0;
            else if (equal(line, "Startup"))
                ui_copy(startup, s, sizeof startup);
            else if (equal(line, "Order"))
                ui_copy(ord, s, sizeof ord);
        } else if (in == LIST) {
            char name[32];
            struct group *p;
            s = field(s, name, sizeof name);
            p = new_group(name);
            if (!p)
                continue;
            s = numbers(s, &p->x);
            s = numbers(s, &p->y);
            s = numbers(s, &p->w);
            s = numbers(s, &p->h);
            s = numbers(s, &p->st);
            if (*s) {
                s = numbers(s, &p->ix);
                numbers(s, &p->iy);
            }
            p->w = p->w < MINW ? MINW : p->w;
            p->h = p->h < MINH ? MINH : p->h;
        } else if (in == ITEMS && q) {
            struct item *p = new_item(q);
            int v;
            if (!p)
                continue;
            s = field(s, p->title, sizeof p->title);
            s = field(s, p->cmd, sizeof p->cmd);
            s = field(s, p->icon, sizeof p->icon);
            s = numbers(s, &v);
            p->idx = (uint8_t)v;
            s = field(s, p->dir, sizeof p->dir);
            s = numbers(s, &v);
            p->hot = (uint16_t)v;
            s = numbers(s, &v);
            p->small = v != 0;
            if (*s) {
                s = numbers(s, &v);
                p->px = (int16_t)v;
                numbers(s, &v);
                p->py = (int16_t)v;
                if (p->px < 1 || p->py < 1)
                    p->px = p->py = 0;
            }
        }
    }
    DosFreeMem((unsigned)t);
    order(ord);
    return ng > 0;
}

static int new_g, new_i, full;          /* so viel kam dazu; war kein Platz */
/* Grundausstattung; was schon da ist, bleibt */
static struct group *def_group(const char *name, int x, int y, int w, int h, int st)
{
    int i;
    struct group *q;
    for (i = 0; i < ng; i++)
        if (equal(g[i].name, name))
            return &g[i];
    q = new_group(name);
    if (q) {
        q->x = x;
        q->y = y;
        q->w = w;
        q->h = h;
        q->st = st;
        new_g++;
    } else
        full = 1;
    return q;
}
static void def_item(struct group *q, const char *title, const char *cmd,
                     const char *icon, unsigned nr)
{
    struct item *p;
    int i;
    for (i = 0; q && i < q->n; i++)
        if (equal(q->it[i].cmd, cmd))
            return;
    p = q ? new_item(q) : 0;
    if (!p) {
        full = 1;
        return;
    }
    new_i++;
    ui_copy(p->title, title, sizeof p->title);
    ui_copy(p->cmd, cmd, sizeof p->cmd);
    ui_copy(p->icon, icon, sizeof p->icon);
    p->idx = (uint8_t)nr;
}
static void defaults(void)
{
    struct group *q;
    new_g = new_i = full = 0;
    def_group("Autostart", 30, 250, 320, 130, 1);
    q = def_group("Verwaltung", 60, 90, 420, 210, 1);
    def_item(q, "Festplatten", "DISKMAN.EXE", "", 0);
    def_item(q, "Laufwerk C: pr\x81" "fen", "CHKDSK.EXE C:", "FDISK.EXE", 0);
    def_item(q, "CONFIG.SYS", "CFGEDIT.EXE", "", 0);
    def_item(q, "Netzwerk", "IPCONFIG.EXE", "", 0);
    def_item(q, "PIF-Editor", "PIFEDIT.EXE", "", 0);
    q = def_group("Zubeh\x94r", 290, 130, 420, 270, 0);
    def_item(q, "Uhr", "CLOCK.EXE", "", 0);
    def_item(q, "Kalender", "CALENDAR.EXE", "", 0);
    def_item(q, "Rechner", "CALC.EXE", "", 0);
    def_item(q, "CD-Spieler", "CDPLAYER.EXE", "", 0);
    def_item(q, "Terminal", "TERMINAL.EXE", "", 0);
    def_item(q, "Medienwiedergabe", "MEDIA.EXE", "", 0);       /* breit: nie neben "Schreibprogramm" */
    def_item(q, "Klangrecorder", "SOUNDREC.EXE", "", 0);
    def_item(q, "Zeichentabelle", "CHARMAP.EXE", "", 0);
    def_item(q, "Speicher", "MEM.EXE", "", 0);
    def_item(q, "Schreibprogramm", "WRITE.EXE", "", 0);
    def_item(q, "Paintbrush", "PBRUSH.EXE", "", 0);
    def_item(q, "Kartei", "CARDFILE.EXE", "", 0);
    def_item(q, "Nachrichten", "POPUP.EXE", "", 0);
    def_item(q, "Makrorecorder", "RECORDER.EXE", "", 0);
    q = def_group("Spiele", 190, 170, 420, 130, 1);
    def_item(q, "Solit\x84r", "SOL.EXE", "", 0);
    def_item(q, "Minesweeper", "WINMINE.EXE", "", 0);
    def_item(q, "Reversi", "REVERSI.EXE", "", 0);
    q = def_group("Hauptgruppe", 12, 12, 420, 180, 0);
    def_item(q, "Befehlszeile", "CMD.EXE", "TERM.EXE", 0);
    def_item(q, "Datei-Manager", "WINFILE.EXE", "", 0);
    def_item(q, "Editor", "NOTEPAD.EXE", "", 0);
    def_item(q, "Druck-Manager", "PRINTMAN.EXE", "", 0);
    def_item(q, "Task-Manager", "TASKMGR.EXE", "", 0);
    def_item(q, "Systemsteuerung", "CONTROL.EXE", "", 0);
    def_item(q, "Diagnose", "SYSINFO.EXE", "", 0);
    def_item(q, "Ger\x84te-Manager", "DEVMGR.EXE", "", 0);
    def_item(q, "DOS-Eingabe", "DOSBOX.EXE", "TERM.EXE", 0);
}

/* --- Gruppen von Windows 3.x -------------------------------------------------------- */

static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
/* "WRITE.EXE brief.wri" ohne Pfad: liegt die Datei im Verzeichnis der Quelle, dem von
 * Windows, kommt es davor. Sonst faende sie hier niemand */
static void with_dir(char *s, unsigned max, const char *dir)
{
    char w[128], p[260];
    const char *args = run_word(s, w, sizeof w);
    unsigned i;
    for (i = 0; w[i] && w[i] != '\\' && w[i] != ':'; i++)
        ;
    if (!*w || w[i] || equal(dir, "C:\\DOS\\"))
        return;
    ui_copy(p, dir, sizeof p);
    ui_add(p, w, sizeof p);
    if (ui_len(p) + 1 + ui_len(args) >= max || !exists(p))
        return;
    if (*args) {
        ui_add(p, " ", sizeof p);
        ui_add(p, args, sizeof p);
    }
    ui_copy(s, p, max);
}
/* gleicher Befehl, der Pfad zaehlt nicht */
static int same_cmd(const char *a, const char *b)
{
    char v[128], w[128];
    const char *x = run_word(a, v, sizeof v), *y = run_word(b, w, sizeof w);
    unsigned i, k = 0, m = 0;
    for (i = 0; v[i]; i++)
        k = v[i] == '\\' || v[i] == ':' ? i + 1 : k;
    for (i = 0; w[i]; i++)
        m = w[i] == '\\' || w[i] == ':' ? i + 1 : m;
    return equal(v + k, w + m) && equal(x, y);
}
static int take_grp(const char *path, const char *dir)
{
    unsigned size, a = DosAllocMem(sizeof(struct grp_file)), i;
    struct grp_file *f = (struct grp_file *)a;
    char *t = FAPI_FAILED(a) ? 0 : slurp(path, &size);
    struct group *q = 0;
    int k, ok = t && grp_read((const uint8_t *)t, size, f);
    for (k = 0; ok && k < ng && !q; k++)
        if (equal(g[k].name, f->name))
            q = &g[k];
    if (ok && !q) {
        q = new_group(f->name);
        if (q) {
            q->st = f->symbol;
            new_g++;
        } else
            full = 1;
    }
    for (i = 0; ok && q && i < f->n; i++) {
        struct grp_item *o = &f->it[i];
        struct item *p;
        with_dir(o->cmd, sizeof o->cmd, dir);
        with_dir(o->icon, sizeof o->icon, dir);
        for (k = 0; k < q->n && !same_cmd(q->it[k].cmd, o->cmd); k++)
            ;
        if (k < q->n)
            continue;
        p = new_item(q);
        if (!p) {
            full = 1;
            break;
        }
        ui_copy(p->title, *o->title ? o->title : o->cmd, sizeof p->title);
        ui_copy(p->cmd, o->cmd, sizeof p->cmd);
        ui_copy(p->icon, o->icon, sizeof p->icon);
        ui_copy(p->dir, o->dir, sizeof p->dir);
        p->hot = o->hot;
        p->idx = o->idx;
        p->small = o->small;
        new_i++;
    }
    if (t)
        DosFreeMem((unsigned)t);
    if (!FAPI_FAILED(a))
        DosFreeMem(a);
    return ok;
}
/* eine .GRP oder alle aus [Groups] einer PROGMAN.INI; Zahl der gelesenen */
static int take(const char *path)
{
    char dir[260], p[260], key[16], file[128], *t;
    unsigned i, at = 0, size;
    int n = 0;
    new_g = new_i = full = 0;
    for (i = 0; path[i]; i++)
        at = path[i] == '\\' || path[i] == ':' ? i + 1 : at;
    ui_copy(dir, path, at + 1 < sizeof dir ? at + 1 : sizeof dir);
    if (ends(path, ".GRP"))
        return take_grp(path, dir);
    t = slurp(path, &size);
    if (!t)
        return 0;
    for (i = 1; i <= 40; i++) {
        ui_copy(key, "Group", sizeof key);
        number(key + 5, (int)i);
        if (!ini_get(t, size, "[Groups]", key, file, sizeof file) || !*file)
            continue;
        *p = 0;
        if (file[1] != ':' && *file != '\\')
            ui_copy(p, dir, sizeof p);
        ui_add(p, file, sizeof p);
        n += take_grp(p, dir);
    }
    DosFreeMem((unsigned)t);
    return n;
}

/* --- Zeichnen ------------------------------------------------------------------- */

static struct r field_r(void)           /* Bereich der Gruppen */
{
    return (struct r){ 0, UI_BAR, me.w, me.h };
}
#define ICON_H  70
static struct r rect(int i)             /* Gruppe im Fenster */
{
    struct group *q = &g[i];
    int k, slot = 0, row = me.w / CW > 0 ? me.w / CW : 1;
    if (q->st == 2)
        return field_r();
    if (q->st == 1 && q->ix >= 0) {     /* verschoben; bleibt immer erreichbar */
        int x = q->ix > me.w - 60 ? me.w - 60 : q->ix, y = me.h - q->iy;
        x = x < 0 ? 0 : x;
        y = y < UI_BAR ? UI_BAR : y;
        return (struct r){ x, y, x + CW, y + ICON_H };
    }
    if (q->st == 1) {                   /* Symbole unten, der Reihe nach */
        for (k = 0; k < i; k++)
            slot += g[k].st == 1;
        return (struct r){ slot % row * CW, me.h - (slot / row + 1) * ICON_H,
                           slot % row * CW + CW, me.h - slot / row * ICON_H };
    }
    return (struct r){ q->x, q->y + UI_BAR, q->x + q->w, q->y + UI_BAR + q->h };
}
static struct r inner(int i)            /* weisse Flaeche samt Bildlaufleiste */
{
    struct r a = rect(i);
    return (struct r){ a.x0 + EDGE, a.y0 + EDGE + TITLE, a.x1 - EDGE, a.y1 - EDGE };
}
/* Wer keinen Platz hat, waehrend andere frei liegen, kommt auf den ersten freien im
 * Raster (c Spalten). Ergebnis: Hoehe bis unter das letzte Symbol, 0 = alle im Raster */
static int settle(int i, int c)
{
    struct item *q = g[i].it;
    int t, k, n = g[i].n, placed = 0, low = 0;
    for (t = 0; t < n; t++)
        placed += q[t].px != 0;
    if (auto_on || !placed)
        return 0;
    for (t = 0; t < n && placed < n; t++) {
        int at = 0, x = 1, y = 1;
        if (q[t].px)
            continue;
        do {
            x = at % c * CW + 1;
            y = at / c * CH + 1;
            at++;
            for (k = 0; k < n; k++)
                if (q[k].px && q[k].px < x + CW && q[k].px > x - CW && q[k].py < y + CH &&
                    q[k].py > y - CH)
                    break;
        } while (k < n);
        q[t].px = (int16_t)x;
        q[t].py = (int16_t)y;
    }
    for (t = 0; t < n; t++)
        low = q[t].py + CH > low ? q[t].py + CH : low;
    return low;
}
static int columns(int i, struct ui_scroll *s)
{
    struct r a = inner(i);
    int w = a.x1 - a.x0, h = a.y1 - a.y0, c = w / CW, rows, low;
    c = c < 1 ? 1 : c;
    rows = (g[i].n + c - 1) / c;
    s->max = 0;
    s->across = 0;
    low = settle(i, c);
    if (low ? low > h : rows * CH > h) {
        c = (w - UI_SB) / CW;
        c = c < 1 ? 1 : c;
        rows = (g[i].n + c - 1) / c;
        s->x = a.x1 - UI_SB;
        s->y = a.y0;
        s->h = h;
        low = low ? low : rows * CH;
        s->max = low - h > 0 ? low - h : 1;
        s->page = h;
        s->line = CH / 2;
    }
    if (g[i].top > s->max)
        g[i].top = s->max;
    s->pos = g[i].top;
    return c;
}
static struct r cell(int i, int t, int c)
{
    struct r a = inner(i);
    const struct item *p = &g[i].it[t];
    int x = a.x0 + t % c * CW, y = a.y0 + 2 + t / c * CH - g[i].top;
    if (!auto_on && p->px) {            /* bleibt auch im schmalen Fenster erreichbar */
        x = a.x1 - a.x0 - 70;
        x = a.x0 + (p->px - 1 < x ? p->px - 1 : x < 0 ? 0 : x);
        y = a.y0 + 1 + p->py - g[i].top;
    }
    return (struct r){ x, y, x + CW, y + CH };
}

/* Titel mitten in b Punkte, hoechstens max Zeilen, geteilt am Leerzeichen */
static void caption(int x, int y, int b, const char *s, int max, uint32_t fg, uint32_t bg)
{
    int line;
    for (line = 0; line < max && *s; line++) {
        char t[44];
        unsigned n = 0, at = 0, i;
        int w = 0;
        while (s[n] && n < 43 && w + ui_width[0][(uint8_t)s[n]] <= b) {
            w += ui_width[0][(uint8_t)s[n]];
            n++;
            if (s[n] == ' ' || s[n - 1] == '-')
                at = n;
        }
        if (s[n] && at)
            n = at;
        else if (s[n]) {                /* ein langes Wort darf etwas ueberstehen */
            for (i = n; s[i] && s[i] != ' ' && i < 43; i++)
                w += ui_width[0][(uint8_t)s[i]];
            n = w <= b + 16 ? i : n;
        }
        for (i = 0; i < n; i++)
            t[i] = s[i];
        t[n] = 0;
        w = dsp_width(t, DF_UI);
        if (bg != DC_NONE)
            dsp_fill(ME, w + 4 > b ? x : x + (b - w) / 2 - 2, y + line * 13,
                     (unsigned)(w + 4 > b ? b : w + 4), 15, bg);
        s += n;
        while (*s == ' ')
            s++;
        dsp_label(ME, x + (b - w) / 2, y + line * 13, t, fg, DC_NONE, DF_UI);
    }
}
static void draw_item(int i, int t, int c)
{
    struct r a = cell(i, t, c);
    int sel = g[i].sel == t, on = sel && z[0] == i && active;
    dsp_icon(ME, a.x0 + (CW - 32) / 2, a.y0 + 2, sym(&g[i].it[t]));
    caption(a.x0, a.y0 + 35, CW, g[i].it[t].title, 3, on ? look->pick_text : look->text,
            on ? look->pick : sel ? look->face : DC_NONE);
}

#define NBTN    2
static struct r button(int i, int k)    /* 0 vergroessern, 1 Symbol */
{
    struct r a = rect(i);
    return (struct r){ a.x1 - EDGE - (k + 1) * (TITLE - 1), a.y0 + EDGE,
                       a.x1 - EDGE - k * (TITLE - 1), a.y0 + EDGE + TITLE - 1 };
}
static void draw_group(int i, const struct r *p)
{
    struct group *q = &g[i];
    struct r a = rect(i), n = inner(i);
    int w = a.x1 - a.x0, h = a.y1 - a.y0, on = z[0] == i && active, t, c;
    struct ui_scroll s;
    char b[128];

    if (q->st == 1) {
        dsp_fill(ME, a.x0, a.y0, CW, ICON_H, look->work);
        dsp_icon(ME, a.x0 + (CW - 32) / 2, a.y0 + 2, &dsp_about.sym[1]);
        caption(a.x0, a.y0 + 37, CW, q->name, 2, on ? look->pick_text : look->text,
                on ? look->pick : DC_NONE);
        return;
    }
    if (p->y0 < n.y0 || p->x0 < n.x0 || p->x1 > n.x1 || p->y1 > n.y1) {
        static const uint8_t pics[][8] = LOOK_PICS;
        int l = n.x0, r = n.x1 - NBTN * (TITLE - 1);
        ui_edge(ME, a.x0, a.y0, w, h, look->frame);
        if (look->nt) {
            uint32_t v = on ? look->edge : look->edge_off;
            ui_edge(ME, a.x0 + 1, a.y0 + 1, w - 2, h - 2, v);
            ui_edge(ME, a.x0 + 2, a.y0 + 2, w - 4, h - 4, v);
            for (t = 0; t < 2; t++) {   /* Ecken */
                int k = EDGE + TITLE - 1, u = t ? a.x1 - k - 1 : a.x0 + k,
                    q1 = t ? a.y1 - k - 1 : a.y0 + k;
                dsp_fill(ME, u, a.y0 + 1, 1, 2, look->frame);
                dsp_fill(ME, u, a.y1 - 3, 1, 2, look->frame);
                dsp_fill(ME, a.x0 + 1, q1, 2, 1, look->frame);
                dsp_fill(ME, a.x1 - 3, q1, 2, 1, look->frame);
            }
        } else {
            ui_box(ME, a.x0 + 1, a.y0 + 1, w - 2, h - 2, 0);
            ui_edge(ME, a.x0 + 2, a.y0 + 2, w - 4, h - 4, look->face);
        }
        ui_edge(ME, a.x0 + 3, a.y0 + 3, w - 6, h - 6, look->frame);
        dsp_fill(ME, n.x0, a.y0 + EDGE, (unsigned)(n.x1 - n.x0), TITLE - 1,
                 on ? look->on : look->off);
        dsp_fill(ME, n.x0, n.y0 - 1, (unsigned)(n.x1 - n.x0), 1, look->frame);
        if (look->nt) {                 /* Systemmenue */
            dsp_fill(ME, l, a.y0 + EDGE, TITLE - 2, TITLE - 1, look->face);
            dsp_fill(ME, l + 6, a.y0 + EDGE + 9, 7, 3, look->shadow);
            dsp_fill(ME, l + 5, a.y0 + EDGE + 8, 7, 3, look->frame);
            dsp_fill(ME, l + 6, a.y0 + EDGE + 9, 5, 1, look->light);
            dsp_fill(ME, l + TITLE - 2, a.y0 + EDGE, 1, TITLE - 1, look->frame);
            l += TITLE - 1;
        }
        for (t = 0; t < NBTN; t++) {
            struct r k = button(i, t);
            dsp_fill(ME, k.x0, k.y0, 1, TITLE - 1, look->frame);
            dsp_fill(ME, k.x0 + 1, k.y0, TITLE - 2, TITLE - 1, look->face);
            ui_box(ME, k.x0 + 1, k.y0, TITLE - 2, TITLE - 1, 0);
            dsp_mono(ME, k.x0 + 6, k.y0 + 5, 8, 8,
                     pics[!look->nt ? t + LP_ZOOM : !t && q->st == 2 ? LP_BACK
                          : LP_NT + t + LP_ZOOM], 1, look->face_text, DC_NONE);
        }
        ui_fit(b, q->name, r - l - 12, DF_BOLD);
        dsp_label(ME, l + 6 + (look->nt ? (r - l - 12 - dsp_width(b, DF_BOLD)) / 2 : 0),
                  a.y0 + EDGE + 1, b, on ? look->on_text : look->off_text, DC_NONE, DF_BOLD);
    }
    c = columns(i, &s);
    if (s.max && p->x1 > s.x)
        ui_scroll_paint(ME, &s);
    n.x1 -= s.max ? UI_SB : 0;
    if (!cut(&n, p))
        return;
    dsp_clip(ME, n.x0, n.y0, (unsigned)(n.x1 - n.x0), (unsigned)(n.y1 - n.y0));
    dsp_fill(ME, n.x0, n.y0, (unsigned)(n.x1 - n.x0), (unsigned)(n.y1 - n.y0), look->window);
    for (t = 0; t < q->n; t++) {
        struct r k = cell(i, t, c);
        if (cut(&k, &n))
            draw_item(i, t, c);
    }
}

/* a ohne b: hoechstens vier Stuecke */
static int without(const struct r *a, const struct r *b, struct r *o)
{
    struct r m = *a;
    int n = 0;
    if (!cut(&m, b)) {
        o[0] = *a;
        return 1;
    }
    if (a->y0 < m.y0)
        o[n++] = (struct r){ a->x0, a->y0, a->x1, m.y0 };
    if (a->x0 < m.x0)
        o[n++] = (struct r){ a->x0, m.y0, m.x0, m.y1 };
    if (m.x1 < a->x1)
        o[n++] = (struct r){ m.x1, m.y0, a->x1, m.y1 };
    if (m.y1 < a->y1)
        o[n++] = (struct r){ a->x0, m.y1, a->x1, a->y1 };
    return n;
}
/* a neu: von vorn nach hinten, jede Stelle nur einmal */
static void paint(const struct r *what, int clean)
{
    static struct r l[256];
    struct r f = field_r();
    int n = 1, i, k, j, m;
    l[0] = *what;
    if (!cut(&l[0], &f))
        return;
    for (i = 0; i < ng && n; i++) {
        struct r a = rect(z[i]);
        for (k = 0, m = n; k < n; ) {
            struct r p = l[k], o[4];
            int c;
            if (!cut(&p, &a)) {
                k++;
                continue;
            }
            dsp_clip(ME, p.x0, p.y0, (unsigned)(p.x1 - p.x0), (unsigned)(p.y1 - p.y0));
            draw_group(z[i], &p);
            c = without(&l[k], &a, o);
            if (!c) {                   /* das letzte rueckt nach */
                l[k] = l[--m];
                if (m < n)
                    n = m;
                continue;
            }
            l[k++] = o[0];
            for (j = 1; j < c && m < 256; j++)
                l[m++] = o[j];
        }
        n = m;
    }
    dsp_clip(ME, 0, 0, 0, 0);
    for (k = 0; k < n && !clean; k++)
        dsp_fill(ME, l[k].x0, l[k].y0, (unsigned)(l[k].x1 - l[k].x0),
                 (unsigned)(l[k].y1 - l[k].y0), look->work);
}
static void expose(struct ui_win *u, int x, int y, int w, int h)
{
    struct r a = { x, y, x + w, y + h };
    (void)u;
    paint(&a, 1);    /* der Grund ist schon da */
}
static void all(void)
{
    struct r a = field_r();
    paint(&a, 0);
}
static void redo(int i)
{
    struct r a = rect(i);
    paint(&a, 0);
}
static void redo_item(int i, int t)
{
    struct ui_scroll s;
    struct r a, b = inner(i);
    int c;
    if (i < 0 || t < 0 || g[i].st == 1)
        return;
    c = columns(i, &s);
    a = cell(i, t, c);
    if (cut(&a, &b))
        paint(&a, 0);
}
static void titles(int i)               /* nur Titel und Auswahl */
{
    struct r a = rect(i);
    if (g[i].st != 1) {
        struct r n = inner(i), o[4];
        int k = look->nt ? without(&a, &n, o) : 0;
        redo_item(i, g[i].sel);
        while (k-- > 1)                 /* der Rahmen wechselt auch die Farbe */
            paint(&o[k], 0);
        a.y1 = n.y0;
    }
    paint(&a, 0);
}

/* --- Gruppen bedienen -------------------------------------------------------------- */

static void to_front(int i)
{
    int k, was = ng ? z[0] : -1, hidden = 0;
    struct r a = rect(i);
    for (k = 0; k < ng && z[k] != i; k++) {
        struct r b = rect(z[k]);
        hidden |= cut(&b, &a);
    }
    if (!k)
        return;
    for (; k; k--)
        z[k] = z[k - 1];
    z[0] = i;
    if (was >= 0)
        titles(was);
    if (hidden)
        redo(i);
    else
        titles(i);
}
static void set_state(int i, int st)
{
    if (g[i].st == st)
        return;
    g[i].st = st;
    if (st == 1) {                      /* die naechste offene kommt nach vorn */
        int k;
        for (k = 1; k < ng && g[z[k]].st == 1; k++)
            ;
        if (k < ng && z[0] == i) {
            int t = z[k];
            for (; k; k--)
                z[k] = z[k - 1];
            z[0] = t;
        }
    }
    all();
}
static void select_item(int i, int t)
{
    int was = g[i].sel;
    struct ui_scroll s;
    struct r a, b = inner(i);
    int c = columns(i, &s), top = g[i].top;
    if (t < 0 || t >= g[i].n)
        return;
    g[i].sel = t;
    a = cell(i, t, c);
    if (a.y0 < b.y0 + 2)
        g[i].top -= b.y0 + 2 - a.y0;
    else if (a.y1 > b.y1)
        g[i].top += a.y1 - b.y1;
    if (g[i].top != top) {
        redo(i);
        return;
    }
    if (was != t) {
        redo_item(i, was);
        redo_item(i, t);
    }
}
static int item_at(int i, int x, int y)
{
    struct ui_scroll s;
    struct r b = inner(i);
    int c = columns(i, &s), t;
    if (!inside(&b, x, y))
        return -1;
    for (t = g[i].n; t--; ) {           /* das obere zuerst */
        struct r a = cell(i, t, c);
        if (inside(&a, x, y))
            return t;
    }
    return -1;
}
static int group_at(int x, int y)       /* Stelle in z oder -1 */
{
    int k;
    for (k = 0; k < ng; k++) {
        struct r a = rect(z[k]);
        if (inside(&a, x, y))
            return z[k];
    }
    return -1;
}

static void pin(void)                   /* die anderen Symbole ruecken nicht nach */
{
    struct r a[NGRP];
    int i;
    for (i = 0; i < ng; i++)
        a[i] = rect(i);
    for (i = 0; i < ng; i++)
        if (g[i].st == 1) {
            g[i].ix = a[i].x0;
            g[i].iy = me.h - a[i].y0;
        }
}
static void in_rows(int i)              /* Symbole einer Gruppe: zurueck ins Raster */
{
    int t, k;
    for (t = 1; t < g[i].n; t++)        /* in der Reihenfolge, in der sie liegen */
        for (k = t; k && g[i].it[k].px && g[i].it[k - 1].px; k--) {
            struct item *a = &g[i].it[k - 1], *b = a + 1, c;
            int ra = (a->py + CH / 2) / CH, rb = (b->py + CH / 2) / CH;
            if (ra < rb || (ra == rb && a->px <= b->px))
                break;
            memcpy(&c, a, sizeof c);
            memcpy(a, b, sizeof c);
            memcpy(b, &c, sizeof c);
            g[i].sel = g[i].sel == k ? k - 1 : g[i].sel == k - 1 ? k : g[i].sel;
        }
    for (t = 0; t < g[i].n; t++)
        g[i].it[t].px = g[i].it[t].py = 0;
    g[i].top = 0;
}
/* wie Windows: in der offenen Gruppe vorn die Programme, sonst die Gruppensymbole */
static void line_up(void)
{
    int i;
    if (ng && g[z[0]].st != 1)
        in_rows(z[0]);
    else
        for (i = 0; i < ng; i++)
            g[i].ix = -1;
    all();
    save();
}
static void drag_group(int i, struct de *e)
{
    struct r f = field_r(), first = rect(i), old = first;
    int gx = e->x - first.x0, gy = e->y - first.y0, bw = first.x1 - first.x0,
        px = e->x, py = e->y, far = g[i].st != 1;
    while (ui_track(&me, e)) {
        struct r now, from, to, o[4];
        int nx = e->x - gx, ny = e->y - gy, dx, dy, n;
        ny = ny < f.y0 ? f.y0 : ny > f.y1 - 12 ? f.y1 - 12 : ny;
        nx = nx < f.x0 - bw + 60 ? f.x0 - bw + 60 : nx > f.x1 - 60 ? f.x1 - 60 : nx;
        if (g[i].st == 1) {             /* erst ab ein paar Punkten, sonst war es ein Klick */
            if (!far && e->x - px < 4 && px - e->x < 4 && e->y - py < 4 && py - e->y < 4)
                continue;
            if (!far)
                pin();
            far = 1;
            nx = nx < 0 ? 0 : nx;
            ny = ny > f.y1 - 40 ? f.y1 - 40 : ny;
        }
        if (dsp_more() || (nx == old.x0 && ny == old.y0))
            continue;
        dx = nx - old.x0;
        dy = ny - old.y0;
        if (g[i].st == 1) {
            g[i].ix = nx;
            g[i].iy = me.h - ny;
        } else {
            g[i].x = nx;
            g[i].y = ny - UI_BAR;
        }
        now = rect(i);
        from = old;                     /* was zu sehen ist, schiebt die Karte */
        cut(&from, &f);
        to = (struct r){ from.x0 + dx, from.y0 + dy, from.x1 + dx, from.y1 + dy };
        if (cut(&to, &f))
            dsp_copy(ME, to.x0 - dx, to.y0 - dy, to.x0, to.y0,
                     (unsigned)(to.x1 - to.x0), (unsigned)(to.y1 - to.y0));
        else
            to = (struct r){ 0, 0, 0, 0 };
        for (n = without(&now, &to, o); n--; )
            paint(&o[n], 0);
        for (n = without(&old, &now, o); n--; )
            paint(&o[n], 0);
        old = now;
    }
}
static void size_group(int i, struct de *e, int edges)
{
    struct group *q = &g[i];
    struct r a = rect(i);
    int x = e->x, y = e->y, more = 1;
    while (more) {
        struct r n = a, old = rect(i), o[4];
        int k;
        more = ui_track(&me, e);
        if (more && dsp_more())
            continue;
        if (edges & 1)
            n.x0 = a.x0 + e->x - x > a.x1 - MINW ? a.x1 - MINW : a.x0 + e->x - x;
        if (edges & 4)
            n.x1 = a.x1 + e->x - x < a.x0 + MINW ? a.x0 + MINW : a.x1 + e->x - x;
        if (edges & 2)
            n.y0 = a.y0 + e->y - y > a.y1 - MINH ? a.y1 - MINH : a.y0 + e->y - y;
        if (edges & 8)
            n.y1 = a.y1 + e->y - y < a.y0 + MINH ? a.y0 + MINH : a.y1 + e->y - y;
        n.y0 = n.y0 < UI_BAR ? UI_BAR : n.y0;
        if (n.x0 == old.x0 && n.y0 == old.y0 && n.x1 == old.x1 && n.y1 == old.y1)
            continue;
        q->x = n.x0;
        q->y = n.y0 - UI_BAR;
        q->w = n.x1 - n.x0;
        q->h = n.y1 - n.y0;
        redo(i);
        for (k = without(&old, &n, o); k--; )
            paint(&o[k], 0);
    }
}

static void remove_item(int i, int t)
{
    for (; t + 1 < g[i].n; t++)
        memcpy(&g[i].it[t], &g[i].it[t + 1], sizeof *g[i].it);
    g[i].n--;
    if (g[i].sel >= g[i].n)
        g[i].sel = g[i].n ? g[i].n - 1 : 0;
}
static void pin_items(int i)            /* frei anordnen: alle bleiben, wo sie sind */
{
    struct ui_scroll s;
    struct r b = inner(i);
    int t, c = columns(i, &s);
    for (t = 0; t < g[i].n; t++) {
        struct item *p = &g[i].it[t];
        struct r a = cell(i, t, c);
        if (p->px)
            continue;
        p->px = (int16_t)(a.x0 - b.x0 + 1);
        p->py = (int16_t)(a.y0 - b.y0 - 1 + g[i].top);
    }
}
static int drop_x, drop_y;              /* dorthin hat die Maus es gelegt, 0 = egal */
static int transfer(int from, int t, int to, int copy)
{
    struct item *p = new_item(&g[to]);
    if (!p) {
        complain("Diese Gruppe ist voll: ", g[to].name);
        return 0;
    }
    memcpy(p, &g[from].it[t], sizeof *p);
    p->px = p->py = 0;
    if (!auto_on && drop_x && g[to].st != 1) {
        struct r b = inner(to);
        g[to].n--;                      /* erst die anderen festhalten */
        pin_items(to);
        g[to].n++;
        p->px = (int16_t)(drop_x - b.x0 < 1 ? 1 : drop_x - b.x0);
        p->py = (int16_t)(drop_y - b.y0 + g[to].top < 1 ? 1 : drop_y - b.y0 + g[to].top);
    }
    g[to].sel = g[to].n - 1;
    if (!copy)
        remove_item(from, t);
    redo(from);
    redo(to);
    save();
    return 1;
}
static void open_item(int i, int t)
{
    struct item *p = &g[i].it[t];
    uint32_t id;
    if (t < 0 || t >= g[i].n)
        return;
    id = start(p->title, p->cmd, p->dir, p->small);
    if (id)
        p->proc = id;
}

/* --- Tastenkombinationen ------------------------------------------------------------- */

/* Tasten von Windows (A bis Z, 0 bis 9, 70h = F1) und ihre Nummern; Y und Z wie auf
 * der deutschen Tastatur, eine andere Belegung hat der Kernel noch nicht */
static const char rows[] = "1234567890\0\0\0\0QWERTZUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0YXCVBNM";
static unsigned code_of(unsigned vk)
{
    unsigned i;
    if (vk >= 0x70 && vk < 0x7A)
        return 0x3B + vk - 0x70;
    if (vk == 0x7A || vk == 0x7B)
        return 0x57 + vk - 0x7A;
    for (i = 0; vk && i < sizeof rows - 1; i++)
        if ((uint8_t)rows[i] == vk)
            return i + 2;
    return 0;
}
static unsigned vk_of(unsigned code)
{
    if (code >= 0x3B && code < 0x45)
        return 0x70 + code - 0x3B;
    if (code == 0x57 || code == 0x58)
        return 0x7A + code - 0x57;
    return code >= 2 && code < 1 + sizeof rows ? (uint8_t)rows[code - 2] : 0;
}
static void hot_text(unsigned k, char *d, unsigned max)
{
    char b[4] = { (char)k, 0, 0, 0 };
    ui_copy(d, code_of(k & 0xFF) ? "" : "Keine", max);
    if (*d)
        return;
    if (k & 0x200)
        ui_add(d, "Strg+", max);
    if (k & 0x400)
        ui_add(d, "Alt+", max);
    if (k & 0x100)
        ui_add(d, "Umschalt+", max);
    if ((uint8_t)k >= 0x70) {
        *b = 'F';
        number(b + 1, (uint8_t)k - 0x6F);
    }
    ui_add(d, b, max);
}
static void keys(void)                  /* dem Dienst sagen, welche es gibt */
{
    struct dm_key k[NHOT];
    unsigned n = 0;
    int i, t;
    for (i = 0; i < ng; i++)
        for (t = 0; t < g[i].n && n < NHOT; t++) {
            unsigned h = g[i].it[t].hot;
            if (!(h & 0x600) || !code_of(h & 0xFF))
                continue;
            k[n].code = (uint8_t)code_of(h & 0xFF);
            k[n].mods = (uint8_t)((h & 0x100 ? NKM_SHIFT : 0) | (h & 0x200 ? NKM_CTRL : 0) |
                                  (h & 0x400 ? NKM_ALT : 0));
            k[n++].id = (uint16_t)(i * NITEM + t);
        }
    dsp_keys(ME, k, n);
}
/* laeuft das Programm schon? Das zuletzt von hier gestartete, sonst eins, das so
 * heisst (nur ohne Argumente: NOTEPAD mit einer anderen Datei ist nicht gemeint) */
static int bring(const struct item *p)
{
    static struct dm_task t[32];
    unsigned n = dsp_tasks(t, sizeof t / sizeof *t), i, k, b = 0;
    char w[128];
    struct nk_procstat s;
    uint32_t id;
    for (i = 0; i < n; i++)
        if (p->proc && t[i].proc == p->proc) {
            dsp_task(t[i].key, DS_FRONT);
            return 1;
        }
    if (*run_word(p->cmd, w, sizeof w))
        return 0;
    for (k = 0; w[k]; k++)
        b = w[k] == '\\' || w[k] == ':' ? k + 1 : b;
    for (k = b; w[k] && w[k] != '.'; k++)
        ;
    w[k] = 0;
    for (id = 0; !nk2(NK_PROC_NEXT, id, &s); id = s.id) {
        char name[sizeof s.name + 1];
        memcpy(name, s.name, sizeof s.name);
        name[sizeof s.name] = 0;
        for (k = 0; name[k] && name[k] != '.'; k++)
            ;
        name[k] = 0;
        for (i = 0; i < n && equal(name, w + b); i++)
            if (t[i].proc == s.id) {
                dsp_task(t[i].key, DS_FRONT);
                return 1;
            }
    }
    return 0;
}
static void hot(unsigned id)
{
    int i = (int)(id / NITEM), t = (int)(id % NITEM);
    if (i < ng && t < g[i].n && !leaving && !bring(&g[i].it[t]))
        open_item(i, t);
}

static void next_group(void)
{
    if (ng > 1)                         /* die hinterste kommt nach vorn */
        to_front(z[ng - 1]);
}

struct scrolling {
    int i;
    struct ui_scroll s;
};
static void scrolled(void *a)
{
    struct scrolling *o = a;
    struct r b = inner(o->i), top = b;
    int d = o->s.pos - g[o->i].top, h = b.y1 - b.y0;
    b.x1 -= UI_SB;
    g[o->i].top = o->s.pos;
    top = b;
    if (d > -h && d < h && b.y1 <= me.h && b.x0 >= 0 && b.x1 <= me.w) {
        int up = d > 0;                 /* nur den Streifen neu */
        d = up ? d : -d;
        dsp_copy(ME, b.x0, up ? b.y0 + d : b.y0, b.x0, up ? b.y0 : b.y0 + d,
                 (unsigned)(b.x1 - b.x0), (unsigned)(h - d));
        if (up)
            top.y0 = b.y1 - d;
        else
            top.y1 = b.y0 + d;
    }
    paint(&top, 0);
}

/* Symbol folgt der Maus in seiner Gruppe; Ergebnis: es hat sich bewegt */
static int drag_item(int i, int t, const struct de *e, int gx, int gy, int x, int y, int far)
{
    struct r b = inner(i);
    struct item *p = &g[i].it[t];
    struct ui_scroll s;
    int nx = e->x - gx - b.x0, ny = e->y - gy - b.y0, was;
    if (!far && e->x - x < 4 && x - e->x < 4 && e->y - y < 4 && y - e->y < 4)
        return 0;
    if (!far)
        pin_items(i);
    if (!inside(&b, e->x, e->y) || dsp_more())
        return 1;
    columns(i, &s);
    was = s.max;
    nx = nx > b.x1 - b.x0 - 70 ? b.x1 - b.x0 - 70 : nx;
    ny = (ny > b.y1 - b.y0 - 40 ? b.y1 - b.y0 - 40 : ny) + g[i].top;
    nx = nx < 0 ? 1 : nx + 1;
    ny = ny < 1 ? 1 : ny;
    if (nx == p->px && ny == p->py)
        return 1;
    {
        struct r a = cell(i, t, 1), n, o[4];
        int k;
        p->px = (int16_t)nx;
        p->py = (int16_t)ny;
        columns(i, &s);
        if (s.max != was) {
            redo(i);
            return 1;
        }
        n = cell(i, t, 1);
        cut(&n, &b);
        paint(&n, 0);
        if (cut(&a, &b))
            for (k = without(&a, &n, o); k--; )
                paint(&o[k], 0);
    }
    return 1;
}
/* automatisch anordnen: an der Stelle einreihen, an der die Maus losliess */
static void sort_in(int i, int t, int x, int y)
{
    struct r b = inner(i);
    struct ui_scroll s;
    struct item v;
    int c = columns(i, &s), k = (x - b.x0) / CW, to = (y - b.y0 - 2 + g[i].top) / CH;
    to = to * c + (k < c ? k : c - 1);
    to = to < g[i].n ? to : g[i].n - 1;
    if (to == t || to < 0)
        return;
    memcpy(&v, &g[i].it[t], sizeof v);
    for (; t < to; t++)
        memcpy(&g[i].it[t], &g[i].it[t + 1], sizeof v);
    for (; t > to; t--)
        memcpy(&g[i].it[t], &g[i].it[t - 1], sizeof v);
    memcpy(&g[i].it[to], &v, sizeof v);
    g[i].sel = to;
    redo(i);
    save();
}

/* Systemmenue einer Gruppe */
static void group_menu(int i, int keys)
{
    static struct ui_item m[] = { { "&Wiederherstellen", 1, 0 }, { "S&ymbol\tStrg+F4", 2, 0 },
        { "Vo&llbild", 3, 0 }, { 0, 0, 0 }, { "&N\x84" "chste Gruppe\tStrg+F6", 4, 0 } };
    static const struct ui_menu all_m = { "", m, sizeof m / sizeof *m };
    struct r a = g[i].st == 1 ? rect(i) : inner(i);
    unsigned id;
    m[0].flags = g[i].st ? 0 : UI_GRAY;
    m[1].flags = g[i].st == 1 ? UI_GRAY : 0;
    m[2].flags = g[i].st == 2 ? UI_GRAY : 0;
    m[4].flags = ng > 1 ? 0 : UI_GRAY;
    id = ui_menu_at(&me, a.x0, g[i].st == 1 ? a.y0 - 84 : a.y0 - 1, &all_m, keys);
    if (id == 4)
        next_group();
    else if (id)
        set_state(i, id == 1 ? 0 : id == 2 ? 1 : 2);
}

static void mouse(struct de *e)
{
    int i = group_at(e->x, e->y), t, k, wheel = (int16_t)e->w;
    struct r a, n;
    struct scrolling s;
    if (i < 0)
        return;
    s.i = i;
    columns(i, &s.s);
    if (wheel && g[i].st != 1 && s.s.max && i == z[0]) {
        t = s.s.pos - wheel * CH / 2;
        s.s.pos = t < 0 ? 0 : t > s.s.max ? s.s.max : t;
        if (s.s.pos != g[i].top) {
            scrolled(&s);
            ui_scroll_paint(ME, &s.s);
        }
    }
    if (!(e->h & 1))
        return;
    k = ui_double(e);
    to_front(i);
    if (g[i].st == 1) {
        if (k)
            set_state(i, 0);
        else
            drag_group(i, e);
        return;
    }
    for (t = 0; t < NBTN; t++) {
        a = button(i, t);
        if (!inside(&a, e->x, e->y))
            continue;
        while (ui_track(&me, e))
            ;
        if (inside(&a, e->x, e->y))
            set_state(i, t ? 1 : g[i].st == 2 ? 0 : 2);
        return;
    }
    a = rect(i);
    n = inner(i);
    if (inside(&n, e->x, e->y)) {
        if (s.s.max && e->x >= s.s.x) {
            ui_scroll_mouse(&me, &s.s, e, scrolled, &s);
            return;
        }
        t = item_at(i, e->x, e->y);
        if (t < 0)
            return;
        select_item(i, t);
        if (k)
            open_item(i, t);
        else {                          /* in eine andere Gruppe ziehen */
            int x = e->x, y = e->y;
            struct r c = cell(i, t, columns(i, &s.s));
            int gx = x - c.x0, gy = y - c.y0, px, py, far = 0;
            px = g[i].it[t].px;
            py = g[i].it[t].py;
            while (ui_track(&me, e))
                if (!auto_on)
                    far = drag_item(i, t, e, gx, gy, x, y, far);
            k = group_at(e->x, e->y);
            x -= e->x;
            y -= e->y;
            if (k >= 0 && k != i && (x > 8 || x < -8 || y > 8 || y < -8)) {
                if (far && px) {        /* eine Kopie laesst es liegen, wo es war */
                    g[i].it[t].px = (int16_t)px;
                    g[i].it[t].py = (int16_t)py;
                }
                drop_x = e->x - gx > 1 ? e->x - gx : 1;
                drop_y = e->y - gy;
                transfer(i, t, k, e->mods & NKM_CTRL);
                drop_x = 0;
            } else if (far)
                save();
            else if (k == i && auto_on && (x > 8 || x < -8 || y > 8 || y < -8))
                sort_in(i, t, e->x, e->y);
        }
        return;
    }
    if (e->y >= a.y0 + EDGE && e->y < n.y0 && e->x >= n.x0 && e->x < n.x1) {
        if (look->nt && e->x < n.x0 + TITLE - 1) {
            if (k)                      /* doppelt: weg damit */
                set_state(i, 1);
            else
                group_menu(i, 0);
        } else if (k)
            set_state(i, g[i].st == 2 ? 0 : 2);
        else if (!g[i].st)
            drag_group(i, e);
        return;
    }
    if (!g[i].st) {
        t = (e->x < a.x0 + 14) | (e->y < a.y0 + 14) << 1 | (e->x >= a.x1 - 14) << 2 |
            (e->y >= a.y1 - 14) << 3;
        if (e->x >= n.x0 && e->x < n.x1 && (e->y < a.y0 + EDGE || e->y >= n.y1) &&
            e->x >= a.x0 + 14 && e->x < a.x1 - 14)
            t &= 10;
        size_group(i, e, t);
    }
}

/* --- Dialoge ------------------------------------------------------------------------- */

static int cur(void) { return ng ? z[0] : -1; }
static int has_item(void) { return ng && g[z[0]].st != 1 && g[z[0]].n; }

static char f_title[40], f_cmd[128], f_dir[80], f_icon[80], f_name[32], f_keys[32];
static unsigned f_nr, f_hot;
static const struct item *f_item;       /* wird bearbeitet, 0 = neu */

#define OKCANCEL(px, py) \
    { .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END, .id = UI_OK, .x = px, .y = py, \
      .w = 110, .h = 26, .text = "OK" }, \
    { .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL, .x = px, .y = (py) + 32, \
      .w = 110, .h = 26, .text = "Abbrechen" }
#define LABEL(px, py, pw, t) { .type = UT_LABEL, .x = px, .y = py, .w = pw, .h = 16, .text = t }

/* Symbol aussuchen */
static struct symbol f_sym;
static int f_count;
static void f_look(void);
static int icon_hook(struct ui_ctl *c, unsigned what);
static struct ui_ctl icon_c[] = {
    LABEL(12, 16, 60, "&Datei:"),
    { .type = UT_EDIT, .id = 10, .x = 76, .y = 12, .w = 200, .h = 23, .text = f_icon,
      .n = sizeof f_icon },
    LABEL(12, 62, 60, "Symbol:"),
    { .type = UT_BUTTON, .id = 11, .x = 76, .y = 58, .w = 30, .h = 26, .text = "<" },
    { .type = UT_ICON, .x = 122, .y = 54, .w = 32, .h = 32 },
    { .type = UT_BUTTON, .id = 12, .x = 170, .y = 58, .w = 30, .h = 26, .text = ">" },
    OKCANCEL(292, 12),
    { .type = UT_BUTTON, .id = 13, .x = 292, .y = 76, .w = 110, .h = 26,
      .text = "D&urchsuchen..." },
};
static void f_look(void)
{
    char p[260];
    uint32_t fl;
    f_count = -1;
    if (find_icon(f_icon, 1, f_dir, p, sizeof p)) {
        f_count = run_about(p, f_nr, &f_sym, &fl);
        if (f_count > 0 && (int)f_nr >= f_count) {
            f_nr = 0;
            run_about(p, 0, &f_sym, &fl);
        }
    }
    icon_c[4].sym = f_count > 0 ? &f_sym : &dsp_about.sym[2];
}
static int icon_hook(struct ui_ctl *c, unsigned what)
{
    if (c->id == 13 && ui_file(&me, "Symbol aus Datei", ".EXE", f_icon, sizeof f_icon)) {
        f_nr = 0;
        ui_refresh(&icon_c[1]);
    } else if (c->id == 11 || c->id == 12) {
        if (f_count > 1)
            f_nr = (f_nr + (c->id == 11 ? (unsigned)f_count - 1 : 1)) % (unsigned)f_count;
    } else if (!(what & UI_CHANGED))
        return 0;
    f_look();
    ui_refresh(&icon_c[4]);
    return 0;
}

static int item_hook(struct ui_ctl *c, unsigned what);
static struct ui_ctl item_c[] = {
    LABEL(12, 16, 120, "&Beschreibung:"),
    { .type = UT_EDIT, .id = 10, .x = 138, .y = 12, .w = 210, .h = 23, .text = f_title,
      .n = sizeof f_title },
    LABEL(12, 46, 120, "Befehls&zeile:"),
    { .type = UT_EDIT, .id = 11, .x = 138, .y = 42, .w = 210, .h = 23, .text = f_cmd,
      .n = sizeof f_cmd },
    LABEL(12, 76, 120, "&Arbeitsverzeichnis:"),
    { .type = UT_EDIT, .id = 12, .x = 138, .y = 72, .w = 210, .h = 23, .text = f_dir,
      .n = sizeof f_dir },
    { .type = UT_CHECK, .id = 13, .x = 138, .y = 136, .w = 180, .h = 16,
      .text = "Als &Symbol starten" },
    { .type = UT_ICON, .id = 14, .x = 40, .y = 134, .w = 32, .h = 32 },
    OKCANCEL(364, 12),
    { .type = UT_BUTTON, .id = 15, .x = 364, .y = 76, .w = 110, .h = 26,
      .text = "D&urchsuchen..." },
    { .type = UT_BUTTON, .id = 16, .x = 364, .y = 108, .w = 110, .h = 26,
      .text = "A&nderes Symbol..." },
    LABEL(12, 106, 120, "&Tastenkombination:"),
    { .type = UT_EDIT, .flags = UF_KEYS, .id = 17, .x = 138, .y = 102, .w = 210, .h = 23,
      .text = f_keys, .n = sizeof f_keys },
};
static void press_keys(const struct de *e)
{
    unsigned k = UI_CODE(e), vk = vk_of(e->h & 0x7F);
    if (!UI_DOWN(e))
        return;
    if (k == UK_BACK || k == UK_DEL)
        f_hot = 0;
    else if (vk) {                      /* Strg+Umschalt oder mit Alt, wie bei Windows */
        f_hot = vk | (e->mods & NKM_SHIFT ? 0x100 : 0) | 0x200;
        if (e->mods & NKM_ALT || (e->mods & (NKM_CTRL | NKM_SHIFT)) != (NKM_CTRL | NKM_SHIFT))
            f_hot |= 0x400;
    }
    hot_text(f_hot, f_keys, sizeof f_keys);
    item_c[13].caret = 0;
    item_c[13].all = 1;
}
static const struct item *taken(void)   /* wer dieselbe Taste hat */
{
    int i, t;
    for (i = 0; f_hot && i < ng; i++)
        for (t = 0; t < g[i].n; t++)
            if (g[i].it[t].hot == f_hot && &g[i].it[t] != f_item)
                return &g[i].it[t];
    return 0;
}
static int item_hook(struct ui_ctl *c, unsigned what)
{
    if (c->id == 15) {
        char w[sizeof f_cmd];
        const char *s;
        if (!ui_file(&me, "Programm w\x84hlen", ".EXE.CMD", f_cmd, sizeof f_cmd))
            return 0;
        for (s = f_cmd; *s && *s != ' '; s++)
            ;
        if (*s && *f_cmd != '"' && ui_len(f_cmd) + 3 <= sizeof f_cmd) {
            ui_copy(w, f_cmd, sizeof w);
            ui_copy(f_cmd, "\"", sizeof f_cmd);
            ui_add(f_cmd, w, sizeof f_cmd);
            ui_add(f_cmd, "\"", sizeof f_cmd);
        }
        *f_icon = 0;
        f_nr = 0;
        ui_refresh(&item_c[3]);
    } else if (c->id == 16) {
        char was[80];
        unsigned nr = f_nr;
        ui_copy(was, f_icon, sizeof was);
        if (!*f_icon)
            run_find(f_cmd, f_dir, f_icon, sizeof f_icon);
        f_look();
        if (ui_dialog(&me, "Anderes Symbol", 414, 116, icon_c,
                      sizeof icon_c / sizeof *icon_c, icon_hook) != UI_OK) {
            ui_copy(f_icon, was, sizeof f_icon);
            f_nr = nr;
        }
    } else if (c->id == UI_OK && !*f_cmd) {
        complain("Bitte eine Befehlszeile angeben.", "");
        return -1;
    } else if (c->id == UI_OK && taken()) {
        complain("Diese Tastenkombination hat schon: ", taken()->title);
        return -1;
    } else if (c->id == 17) {
        press_keys(ui_key);
        return 0;
    } else if (!(what & UI_CHANGED) || c->id == 10 || c->id == 13)
        return 0;
    item_c[7].sym = icon_of(f_cmd, f_icon, f_nr, f_dir);
    ui_refresh(&item_c[7]);
    return 0;
}
static void edit_item(struct item *p, int i)    /* p = 0: neu in Gruppe i */
{
    static const struct item none;
    const struct item *q = p ? p : &none;
    unsigned k;
    char w[128];
    ui_copy(f_title, q->title, sizeof f_title);
    ui_copy(f_cmd, q->cmd, sizeof f_cmd);
    ui_copy(f_dir, q->dir, sizeof f_dir);
    ui_copy(f_icon, q->icon, sizeof f_icon);
    f_nr = q->idx;
    f_item = p;
    f_hot = q->hot;
    hot_text(f_hot, f_keys, sizeof f_keys);
    item_c[6].value = q->small;
    item_c[7].sym = icon_of(f_cmd, f_icon, f_nr, f_dir);
    for (k = 0; k < sizeof item_c / sizeof *item_c; k++) {      /* EditLevel */
        struct ui_ctl *c = &item_c[k];
        int fixed = level >= 4 ? c->id != UI_CANCEL : level == 3 && (c->id == 11 || c->id == 15);
        if (c->type != UT_LABEL && c->type != UT_ICON)
            c->flags = (uint8_t)((c->flags & ~(UF_GRAY | UF_FIXED)) |
                                 (!fixed ? 0 : c->type == UT_EDIT && c->id != 17 ? UF_FIXED
                                  : UF_GRAY));
    }
    dsp_keys(ME, 0, 0);                 /* sonst startet, was man eintragen will */
    k = (unsigned)ui_dialog(&me, p ? "Programmeigenschaften" : "Neues Programm", 486, 178,
                            item_c, sizeof item_c / sizeof *item_c, item_hook);
    keys();
    if (k != UI_OK)
        return;
    if (!p && !(p = new_item(&g[i]))) {
        complain("Diese Gruppe ist voll: ", g[i].name);
        return;
    }
    if (!*f_title) {                    /* wie die Datei, ohne Pfad und Endung */
        const char *s = w;
        run_word(f_cmd, w, sizeof w);
        for (k = 0; w[k]; k++)
            if (w[k] == '\\' || w[k] == ':')
                s = w + k + 1;
        ui_copy(f_title, s, sizeof f_title);
        for (k = 0; f_title[k] && f_title[k] != '.'; k++)
            ;
        f_title[k] = 0;
    }
    ui_copy(p->title, f_title, sizeof p->title);
    ui_copy(p->cmd, f_cmd, sizeof p->cmd);
    ui_copy(p->dir, f_dir, sizeof p->dir);
    ui_copy(p->icon, f_icon, sizeof p->icon);
    p->idx = (uint8_t)f_nr;
    p->small = item_c[6].value != 0;
    p->hot = (uint16_t)f_hot;
    p->known = 0;
    g[i].sel = (int)(p - g[i].it);
    redo(i);
    if (g[i].st != 1)
        select_item(i, g[i].sel);       /* rollt sie ins Bild */
    save();
}

static struct ui_ctl name_c[] = {
    LABEL(12, 20, 60, "&Name:"),
    { .type = UT_EDIT, .id = 10, .x = 72, .y = 16, .w = 200, .h = 23, .text = f_name,
      .n = sizeof f_name },
    OKCANCEL(288, 12),
};
static void edit_group(int i)           /* i < 0: neu */
{
    ui_copy(f_name, i < 0 ? "" : g[i].name, sizeof f_name);
    if (ui_dialog(&me, i < 0 ? "Neue Gruppe" : "Eigenschaften der Gruppe", 410, 82, name_c,
                  sizeof name_c / sizeof *name_c, 0) != UI_OK || !*f_name)
        return;
    if (i < 0) {
        if (!new_group(f_name)) {
            complain("Mehr Gruppen gehen nicht.", "");
            return;
        }
        i = ng - 1;
        all();
    } else {
        ui_copy(g[i].name, f_name, sizeof g[i].name);
        redo(i);
    }
    save();
}

static struct ui_ctl new_c[] = {
    { .type = UT_RADIO, .id = 10, .x = 20, .y = 18, .w = 160, .h = 16, .text = "&Gruppe" },
    { .type = UT_RADIO, .id = 11, .x = 20, .y = 44, .w = 160, .h = 16, .value = 1,
      .text = "&Programm" },
    OKCANCEL(196, 12),
};

static const char *group_row(unsigned i) { return g[i].name; }
static struct ui_ctl move_c[] = {
    LABEL(12, 12, 200, "&In Gruppe:"),
    { .type = UT_LIST, .id = 10, .x = 12, .y = 32, .w = 210, .h = 116, .row = group_row },
    OKCANCEL(236, 12),
};
static int move_hook(struct ui_ctl *c, unsigned what)
{
    return c->id == 10 && !(what & UI_CHANGED) ? UI_OK : 0;
}

static struct ui_ctl run_c[] = {
    LABEL(12, 18, 90, "&Befehlszeile:"),
    { .type = UT_EDIT, .id = 10, .x = 104, .y = 14, .w = 230, .h = 23, .text = f_cmd,
      .n = sizeof f_cmd },
    { .type = UT_CHECK, .id = 11, .x = 104, .y = 50, .w = 180, .h = 16,
      .text = "Als &Symbol starten" },
    OKCANCEL(350, 12),
    { .type = UT_BUTTON, .id = 12, .x = 350, .y = 76, .w = 110, .h = 26,
      .text = "D&urchsuchen..." },
};
static int run_hook(struct ui_ctl *c, unsigned what)
{
    (void)what;
    if (c->id == 12 && ui_file(&me, "Programm w\x84hlen", ".EXE.CMD", f_cmd, sizeof f_cmd))
        ui_refresh(&run_c[1]);
    return 0;
}
static void run_dialog(void)
{
    *f_cmd = 0;
    run_c[2].value = 0;
    if (ui_dialog(&me, "Ausf\x81hren", 472, 114, run_c, sizeof run_c / sizeof *run_c,
                  run_hook) == UI_OK && *f_cmd) {
        char w[128];
        const char *s = w;
        unsigned k;
        run_word(f_cmd, w, sizeof w);
        for (k = 0; w[k]; k++)
            if (w[k] == '\\' || w[k] == ':')
                s = w + k + 1;
        start(s, f_cmd, "", run_c[2].value);
    }
}

static struct ui_ctl end_c[] = {
    { .type = UT_RADIO, .id = 10, .x = 20, .y = 16, .w = 220, .h = 16, .value = 1,
      .text = "&Zur\x81" "ck zur Textoberfl\x84" "che" },
    { .type = UT_RADIO, .id = 11, .x = 20, .y = 40, .w = 220, .h = 16,
      .text = "&Rechner ausschalten" },
    { .type = UT_RADIO, .id = 12, .x = 20, .y = 64, .w = 220, .h = 16,
      .text = "&Neu starten" },
    OKCANCEL(256, 12),
};
static void remember(void)              /* Lage des eigenen Fensters */
{
    frame_x = me.x;
    frame_y = me.y;
    if (me.state == DS_NORMAL) {
        frame_w = me.w + 8;
        frame_h = me.h + 28;
    }
    if (me.state != DS_SYMBOL)
        frame_st = me.state;
}
static void leave(void)
{
    unsigned k;
    if (no_close)
        return;
    if (ui_dialog(&me, "Oberfl\x84" "che beenden", 378, 94, end_c,
                  sizeof end_c / sizeof *end_c, 0) != UI_OK)
        return;
    for (k = 0; k < 3 && !end_c[k].value; k++)
        ;
    leaving = 1 + (int)k;
    dsp_end(ME, 0);                     /* DE_END, wenn alle fort sind */
}
static void ended(void)
{
    if (save_end && !no_save) {
        remember();
        if (!save() && leaving > 1 &&
            ui_message(&me, ME_TITLE, "Trotzdem ausschalten?", UM_YESNO) != UI_YES) {
            leaving = 0;
            return;
        }
    }
    GuiPlaySound("SystemExit", SND_SYNC | SND_NODEFAULT);
    if (leaving > 1)
        DosShutdown(leaving == 3);
    DosExit(0);
}

/* --- Menue ------------------------------------------------------------------------------ */

enum { M_NEW = 1, M_OPEN, M_MOVE, M_COPY, M_DEL, M_PROP, M_RUN, M_DEF, M_END, M_SMALL, M_SAVE,
       M_NOW, M_WIN, M_CASC, M_TILE, M_ICONS, M_AUTO, M_INFO, M_HELP, M_HFIND, M_HUSE, M_LOOK = 80, M_GROUP = 100 };
static struct ui_item file_m[] = {
    { "&Neu...", M_NEW, 0 }, { "&\x99" "ffnen\tEingabe", M_OPEN, 0 },
    { "&Verschieben...\tF7", M_MOVE, 0 }, { "&Kopieren...\tF8", M_COPY, 0 },
    { "&L\x94schen\tEntf", M_DEL, 0 }, { "&Eigenschaften...\tAlt+Eingabe", M_PROP, 0 },
    { 0, 0, 0 }, { "&Ausf\x81hren...", M_RUN, 0 },
    { "&Windows-Gruppen \x81" "bernehmen...", M_WIN, 0 },
    { "&Standardgruppen wiederherstellen", M_DEF, 0 },
    { 0, 0, 0 }, { "&Beenden...\tAlt+F4", M_END, 0 },
}, opt_m[5 + NLOOK] = {
    { "&Automatisch anordnen", M_AUTO, 0 },
    { "&Symbol nach Programmstart", M_SMALL, 0 },
    { "&Lage beim Beenden speichern", M_SAVE, 0 },
    { "Lage &jetzt speichern", M_NOW, 0 },
    { 0, 0, 0 },
}, win_m[5 + NGRP] = {
    { "&\x9A" "berlappend\tUmschalt+F5", M_CASC, 0 },
    { "&Nebeneinander\tUmschalt+F4", M_TILE, 0 },
    { "&Symbole anordnen", M_ICONS, 0 }, { 0, 0, 0 },
}, help_m[] = {
    { "&Inhalt\tF1", M_HELP, 0 }, { "&Suchen...", M_HFIND, 0 },
    { "&Hilfe benutzen", M_HUSE, 0 }, { 0, 0, 0 }, { "I&nfo...", M_INFO, 0 },
};
static struct ui_menu menu[] = {
    { "&Datei", file_m, sizeof file_m / sizeof *file_m },
    { "&Optionen", opt_m, sizeof opt_m / sizeof *opt_m },
    { "&Fenster", win_m, 4 },
    { "&Hilfe", help_m, sizeof help_m / sizeof *help_m },
};
static int locked(unsigned id)          /* [Restrictions] */
{
    switch (id) {
    case M_NEW:
    case M_MOVE:
    case M_COPY: return level >= 2;
    case M_DEL: return level >= (has_item() ? 2 : 1);
    case M_PROP: return !has_item() && level;
    case M_WIN:
    case M_DEF: return level >= 1;
    case M_RUN: return no_run;
    case M_END: return no_close;
    case M_SAVE:
    case M_NOW: return no_save;
    }
    return 0;
}
static void menus(void)                 /* an den Zustand anpassen */
{
    static char t[NGRP][40], l[NLOOK][32];
    static const struct look looks[NLOOK] = LOOK_TABLE;
    int i, it = has_item();
    unsigned k;
    for (k = 0; k < sizeof file_m / sizeof *file_m; k++)
        file_m[k].flags = locked(file_m[k].id) || ((k == 2 || k == 3) && !it) ||
                          ((k == 1 || k == 4 || k == 5) && !ng) ? UI_GRAY : 0;
    opt_m[0].flags = auto_on ? UI_CHECK : 0;
    opt_m[1].flags = small_run ? UI_CHECK : 0;
    opt_m[2].flags = no_save ? UI_GRAY : save_end ? UI_CHECK : 0;
    opt_m[3].flags = no_save ? UI_GRAY : 0;
    for (i = 0; i < NLOOK; i++) {
        ui_copy(l[i], "Aussehen & : ", sizeof l[i]);
        l[i][10] = (char)('1' + i);
        ui_add(l[i], looks[i].name, sizeof l[i]);
        opt_m[5 + i] = (struct ui_item){ l[i], (uint16_t)(M_LOOK + i),
                                         i == (want_look < 0 ? 0 : want_look) ? UI_CHECK : 0 };
    }
    for (i = 0; i < ng; i++) {
        t[i][0] = 0;
        if (i < 9) {
            t[i][0] = '&';
            t[i][1] = (char)('1' + i);
            t[i][2] = ' ';
            t[i][3] = 0;
        }
        ui_add(t[i], g[i].name, sizeof t[i]);
        win_m[4 + i] = (struct ui_item){ t[i], (uint16_t)(M_GROUP + i),
                                         i == cur() ? UI_CHECK : 0 };
    }
    menu[2].n = ng ? 4 + (unsigned)ng : 3;
}

static void arrange(int tile)
{
    int i, n = 0, k, w = me.w, h = me.h - UI_BAR, c, r, at = 0;
    for (i = 0; i < ng; i++)
        n += g[i].st != 1;
    if (n < ng)
        h -= ICON_H;
    if (!n || h < MINH)
        return;
    for (c = 1; c * c < n; c++)
        ;
    r = (n + c - 1) / c;
    if (tile && (w / c < MINW || h / r < MINH))
        tile = 0;
    for (k = ng; k--; ) {               /* die vordere zuletzt */
        struct group *q = &g[z[k]];
        if (q->st == 1)
            continue;
        q->st = 0;
        if (tile) {
            q->x = at % c * w / c;
            q->y = at / c * h / r;
            q->w = (at % c + 1) * w / c - q->x;
            q->h = (at / c + 1) * h / r - q->y;
        } else {
            q->x = q->y = at % 8 * 23;
            q->w = w * 2 / 3 < MINW ? MINW : w * 2 / 3;
            q->h = h * 2 / 3 < MINH ? MINH : h * 2 / 3;
        }
        at++;
    }
    all();
}

static void help(unsigned topic)
{
    if (!help_topic(topic))
        ui_message(&me, ME_TITLE, "Die Hilfe (WINHELP.EXE) startet nicht.", UM_OK);
}
static void info(void)
{
    struct fapi_meminfo m;
    char t[320], b[12];
    memset(&m, 0, sizeof m);
    DosMemInfo(&m);
    ui_copy(t, "AT-DOS " ATDOS_VER ", Build " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE ")\n"
            "Programm-Manager\n\nArbeitsspeicher: ", sizeof t);
    number(b, (int)m.total_kb);
    ui_add(t, b, sizeof t);
    ui_add(t, " KB, davon frei: ", sizeof t);
    number(b, (int)m.free_kb);
    ui_add(t, b, sizeof t);
    ui_add(t, " KB", sizeof t);
    ui_message(&me, "Info", t, UM_OK);
}

static void added(const char *none)     /* new_g, new_i melden */
{
    char t[200], b[12];
    all();
    save();
    ui_copy(t, "Dazugekommen: ", sizeof t);
    number(b, new_g);
    ui_add(t, b, sizeof t);
    ui_add(t, " Gruppen, ", sizeof t);
    number(b, new_i);
    ui_add(t, b, sizeof t);
    ui_add(t, " Programme.", sizeof t);
    if (!new_g && !new_i)
        ui_copy(t, none, sizeof t);
    if (full)
        ui_add(t, "\nMehr passt nicht: 20 Gruppen, in jeder 50 Programme.", sizeof t);
    ui_message(&me, ME_TITLE, t, UM_OK);
}
static void windows_groups(void)
{
    char p[260];
    if (!ui_file(&me, "Windows-Gruppen \x81" "bernehmen", ".INI.GRP", p, sizeof p))
        return;
    if (!take(p))
        complain("Darin sind keine Gruppen: ", p);
    else
        added("Alles aus diesen Gruppen ist schon da.");
}

/* Beim verzoegerten Schreiben ist kein Programm mehr da, das den Fehler melden
 * koennte. Der Kernel zaehlt mit; alle paar Sekunden ein Aufruf */
#define LOST_MS 5000
static void lost_check(void)
{
    static uint32_t seen, ruhe;         /* nach einer Meldung eine Minute */
    static char t[] = "Laufwerk ?: Daten konnten nicht geschrieben werden und\ngingen "
        "verloren.\n\nPr\x81" "fen Sie das Laufwerk mit CHKDSK /F und speichern Sie\n"
        "zuletzt gesicherte Dateien neu.";
    struct nk_sysinfo s;
    if (ruhe) {
        ruhe--;
        return;
    }
    if (nk1(NK_SYSINFO, &s) || s.lost == seen)
        return;
    seen = s.lost;
    ruhe = 60000 / LOST_MS;
    t[9] = (char)(s.lost & 255);
    ui_message(&me, "Schreibfehler", t, UM_OK);
}

static void command(struct ui_win *u, unsigned id)
{
    int i = cur(), t = i >= 0 ? g[i].sel : -1;
    char b[128];
    (void)u;
    if (locked(id)) {
        complain("Diese Funktion ist vom Systemverwalter gesperrt.", "");
        return;
    }
    switch (id) {
    case M_NEW:
        if (!ng && !level) {
            edit_group(-1);
            break;
        }
        new_c[0].flags = level ? UF_GRAY : 0;
        new_c[0].value = 0;
        new_c[1].value = 1;
        if (ng && ui_dialog(&me, "Neu", 318, 82, new_c, sizeof new_c / sizeof *new_c, 0) == UI_OK) {
            if (new_c[0].value)
                edit_group(-1);
            else
                edit_item(0, i);
        }
        break;
    case M_OPEN:
        if (i >= 0 && g[i].st == 1)
            set_state(i, 0);
        else if (has_item())
            open_item(i, t);
        break;
    case M_MOVE:
    case M_COPY:
        if (!has_item())
            break;
        move_c[1].n = (unsigned)ng;
        move_c[1].value = i;
        if (ui_dialog(&me, id == M_MOVE ? "Programm verschieben" : "Programm kopieren", 358,
                      160, move_c, sizeof move_c / sizeof *move_c, move_hook) == UI_OK &&
            move_c[1].value >= 0 && (id == M_COPY || move_c[1].value != i))
            transfer(i, t, move_c[1].value, id == M_COPY);
        break;
    case M_DEL:
        if (i < 0)
            break;
        ui_copy(b, has_item() ? "Dieses Programm aus der Gruppe nehmen?\n\n"
                              : "Diese Gruppe l\x94schen?\n\n", sizeof b);
        ui_add(b, has_item() ? g[i].it[t].title : g[i].name, sizeof b);
        if (ui_message(&me, "L\x94schen", b, UM_YESNO) != UI_YES)
            break;
        if (has_item()) {
            remove_item(i, t);
            redo(i);
        } else {
            int k, m;
            if (g[i].it)
                DosFreeMem((unsigned)g[i].it);
            for (k = i; k + 1 < ng; k++)
                memcpy(&g[k], &g[k + 1], sizeof g[k]);
            ng--;
            for (k = m = 0; k <= ng; k++)
                if (z[k] != i)
                    z[m++] = z[k] - (z[k] > i);
            all();
        }
        save();
        break;
    case M_PROP:
        if (has_item())
            edit_item(&g[i].it[t], i);
        else if (i >= 0)
            edit_group(i);
        break;
    case M_RUN:
        run_dialog();
        break;
    case M_DEF:
        defaults();
        added("Die Standardgruppen sind vollst\x84ndig.");
        break;
    case M_WIN:
        windows_groups();
        break;
    case M_END:
        leave();
        break;
    case M_SMALL:
        small_run = !small_run;
        save();
        break;
    case M_SAVE:
        save_end = !save_end;
        save();
        break;
    case M_NOW:
        remember();
        save();
        break;
    case M_CASC:
    case M_TILE:
        arrange(id == M_TILE);
        break;
    case M_ICONS:
        line_up();
        break;
    case M_AUTO:                        /* ein: alle Gruppen gleich ordnen */
        for (i = 0; !auto_on && i < ng; i++)
            in_rows(i);
        auto_on = !auto_on;
        all();
        save();
        break;
    case M_INFO:
        info();
        break;
    case M_HELP:
        help(HLP_PROGMAN);
        break;
    case M_HFIND:
        help(0);
        break;
    case M_HUSE:
        help(HLP_WINHELP);
        break;
    case M_LOOK:
    case M_LOOK + 1:
        want_look = (int)id - M_LOOK;
        dsp_look((uint32_t)want_look);
        save();
        break;
    default:
        if (id >= M_GROUP && id < M_GROUP + (unsigned)ng) {
            i = (int)id - M_GROUP;
            to_front(i);
            if (g[i].st == 1)
                set_state(i, 0);
        }
    }
    menus();
}

static void key(const struct de *e)
{
    int k = UI_CODE(e), i = cur(), t, c, n;
    struct ui_scroll s;
    if (!UI_DOWN(e))
        return;
    if (e->mods & NKM_CTRL) {
        if (k == UK_TAB || k == UK_F(6))
            next_group();
        else if (k == UK_F(4) && i >= 0)
            set_state(i, 1);
        return;
    }
    switch (k) {
    case UK_F(1):
        command(&me, M_HELP);
        return;
    case UK_ENTER:
        command(&me, e->mods & NKM_ALT ? M_PROP : M_OPEN);
        return;
    case UK_F(7):
        command(&me, M_MOVE);
        return;
    case UK_F(8):
        command(&me, M_COPY);
        return;
    case UK_DEL:
        command(&me, M_DEL);
        return;
    case UK_F(4):
    case UK_F(5):
        if (e->mods & NKM_SHIFT)
            command(&me, k == UK_F(4) ? M_TILE : M_CASC);
        return;
    }
    if (e->mods & NKM_ALT && k == 0x35 && i >= 0)       /* Alt+- */
        group_menu(i, 1);
    if (!has_item() || e->mods & NKM_ALT)
        return;
    c = columns(i, &s);
    t = g[i].sel;
    if (!auto_on && g[i].it[t].px &&
        (k == UK_LEFT || k == UK_RIGHT || k == UK_UP || k == UK_DOWN)) {
        const struct item *p = g[i].it;
        int best = -1, far = 0;
        for (n = 0; n < g[i].n; n++) {  /* frei hingelegt: das naechste in der Richtung */
            int dx = p[n].px - p[t].px, dy = p[n].py - p[t].py, d;
            int v = k == UK_LEFT ? -dx : k == UK_RIGHT ? dx : k == UK_UP ? -dy : dy;
            int q = k == UK_LEFT || k == UK_RIGHT ? dy : dx;
            d = v + 2 * (q < 0 ? -q : q);
            if (v > 0 && v >= (q < 0 ? -q : q) && (best < 0 || d < far)) {
                best = n;
                far = d;
            }
        }
        select_item(i, best);
        return;
    }
    switch (k) {
    case UK_LEFT: t--; break;
    case UK_RIGHT: t++; break;
    case UK_UP: t -= c; break;
    case UK_DOWN: t += c; break;
    case UK_HOME: t = 0; break;
    case UK_END: t = g[i].n - 1; break;
    default:                            /* naechstes mit diesem Buchstaben */
        for (n = 1; UI_CHAR(e) > 32 && n <= g[i].n; n++)
            if (upper(g[i].it[(t + n) % g[i].n].title[0]) == upper((char)UI_CHAR(e))) {
                select_item(i, (t + n) % g[i].n);
                break;
            }
        return;
    }
    select_item(i, t);
}

static void event(struct ui_win *u, struct de *e)
{
    (void)u;
    switch (e->type) {
    case DE_FOCUS:
        active = (uint8_t)e->w;
        if (ng)
            titles(z[0]);
        break;
    case DE_KEY:
        key(e);
        menus();
        break;
    case DE_MOUSE:
        mouse(e);
        menus();
        break;
    case DE_HOT:
        hot(e->w);
        break;
    case DE_CLOSE:
        leave();
        break;
    case DE_END:
        if (e->w > 2) {                 /* ein Programm moechte es */
            leaving = e->w == 5 ? 1 : (int)e->w - 1; /* wie im Dialog */
            dsp_end(ME, 0);
        } else if (e->w)
            leaving = 0;
        else
            ended();
    }
}

void main(void)
{
    struct de e;
    int i, t, first = 1, fresh = 0;

    dsp_start();
    ui_next(&e, NK_FOREVER);            /* DE_SCREEN */
    if (!load()) {                      /* das erste Mal */
        fresh = 1;
        defaults();
        take(WIN_INI);
    }
    restrictions();
    if (!placed) {
        frame_w = e.w * 7 / 8;
        frame_h = e.h * 3 / 4;
        frame_x = (e.w - frame_w) / 2;
        frame_y = (e.h - frame_h) / 3;
    }
    if (frame_x > e.w - 100 || frame_x < 0)
        frame_x = 0;
    if (frame_y > e.h - 100 || frame_y < 0)
        frame_y = 0;
    me.id = ME;
    me.w = (frame_w > e.w ? e.w : frame_w) - 8;
    me.h = (frame_h > e.h ? e.h : frame_h) - 28;
    me.menu = menu + (no_file != 0);
    me.nmenu = sizeof menu / sizeof *menu - (no_file != 0);
    me.paint = expose;
    me.command = command;
    me.event = event;
    menus();
    if (want_look >= 0)
        dsp_look((uint32_t)want_look);
    ui_open(&me, DC_ROLE + 12, DW_SIZEABLE | DW_PLACE | (frame_st == DS_BIG ? DW_BIG : 0),
            ME_TITLE, frame_x, frame_y, 0);
    if (fresh)
        save();
    keys();                             /* auch ohne Tasten: so kennt uns der Dienst */
    for (;;) {
        if (first) {
            if (ui_next(&e, 200)) {
                ui_dispatch(&e);
                continue;
            }
            first = 0;                  /* erst das Bild, dann der Autostart */
            GuiPlaySound("SystemStart", SND_ASYNC | SND_NODEFAULT);
            for (i = 0; i < ng; i++)
                if (equal(g[i].name, startup))
                    for (t = 0; t < g[i].n; t++)
                        open_item(i, t);
            continue;
        }
        if (!ui_next(&e, leaving ? 15000 : LOST_MS)) {
            if (!leaving) {
                lost_check();
                continue;
            }
            leaving = ui_message(&me, "Oberfl\x84" "che beenden",
                "Ein Programm ist noch offen.\nTrotzdem beenden? Was darin nicht "
                "gespeichert ist, geht verloren.", UM_YESNO) == UI_YES ? leaving : 0;
            dsp_end(ME, leaving ? 1 : 2);
            continue;
        }
        ui_dispatch(&e);
    }
}

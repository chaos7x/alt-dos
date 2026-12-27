/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - PROGMAN: Programm-Manager, die erste Oberflaeche der 7.x
 *
 * Gruppen mit Symbolen wie der Programm-Manager der 6.x (apps/task_progman.c)
 * und dieselbe Datei \DOS\ATPROG.INI (in der Codepage von Windows):
 *   [Gruppen]   1=Name|x|y|b|h|Zustand (0 normal, 1 Symbol, 2 gross) ...
 *   [Gruppe n]  1=Titel|Befehl|Symboldatei|Nummer|Verzeichnis|Taste|Als Symbol
 *   [Settings]  Window=, SaveSettings=, MinOnRun=, Startup=, Order=
 * Andere Abschnitte bleiben, wie sie sind.
 *
 * Fenster in Fenstern kennt der Anzeigedienst nicht: die Gruppen zeichnet und
 * verdeckt dieses Programm selbst (paint), ihr Verschieben macht die Karte. */
#include "fapi32.h"
#include "ui.h"
#include "uifile.h"

int memcmp(const void *a, const void *b, size_t n);
uint16_t cp437_uni(uint8_t c);          /* utf.c */
uint8_t uni_cp437(uint16_t u);

#define NGRP    16
#define NITEM   48
#define CW      100                     /* Platz eines Symbols */
#define CH      76
#define EDGE    4                       /* Rand einer Gruppe */
#define TITLE   19
#define MINW    140
#define MINH    80
#define GROUND  0xA0A0A4                /* hinter den Gruppen */
#define ME      1

struct item {
    char title[40], cmd[128], icon[80], dir[80];
    uint16_t hot;                       /* nur gemerkt */
    uint8_t idx, small;
    uint8_t known;                      /* sym ist gesucht */
    const struct symbol *sym;
};
struct group {
    char name[32];
    int x, y, w, h, st;                 /* im Bereich unter dem Menue */
    int n, sel, top;                    /* top: Bildlauf in Punkten */
    struct item *it;                    /* NITEM Stueck, erst bei Bedarf */
};
struct r { int x0, y0, x1, y1; };

static struct group g[NGRP];
static int ng, z[NGRP];                 /* z[0] = vorn */
static struct ui_win me;
static uint8_t active, save_end = 1, small_run;
static char startup[32] = "Autostart";
static char *rest;                      /* fremde Abschnitte der INI */
static unsigned nrest;
static int frame_x = 40, frame_y = 30, frame_w = 700, frame_h = 480, frame_st = DS_NORMAL,
           placed;
static int leaving;                     /* 1 + Auswahl im Dialog Beenden */

static const char INI[] = "C:\\DOS\\ATPROG.INI", NEW[] = "C:\\DOS\\ATPROG.NEW";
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

/* --- Programme finden und ansehen -------------------------------------------- */

/* erstes Wort der Befehlszeile, auch in "..."; liefert, was danach kommt */
static const char *word(const char *s, char *d, unsigned max)
{
    unsigned n = 0;
    int q = 0;
    while (*s == ' ')
        s++;
    for (; *s && (*s != ' ' || q); s++)
        if (*s == '"')
            q = !q;
        else if (n + 1 < max)
            d[n++] = *s;
    d[n] = 0;
    while (*s == ' ')
        s++;
    return s;
}
static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
static int with_ending(char *p, unsigned max)
{
    static const char *const e[] = { "", ".EXE", ".CMD" };
    unsigned i, n = ui_len(p), dot = 0;
    for (i = 0; i < n; i++)
        dot = p[i] == '.' ? 1 : p[i] == '\\' ? 0 : dot;
    for (i = dot ? 0 : 1; i < (dot ? 1U : 3U); i++) {
        ui_copy(p + n, e[i], max - n);
        if (exists(p))
            return 1;
    }
    p[n] = 0;
    return 0;
}
/* ganzer Name des Programms: Arbeitsverzeichnis, dann PATH */
static int find(const char *cmd, const char *dir, char *p, unsigned max)
{
    char w[128], path[512], *s = path;
    unsigned i;
    word(cmd, w, sizeof w);
    if (!*w)
        return 0;
    for (i = 0; w[i] && w[i] != ':' && w[i] != '\\'; i++)
        ;
    if (w[i]) {
        ui_copy(p, w, max);
        return with_ending(p, max);
    }
    if (FAPI_FAILED(DosGetEnv("PATH", path, sizeof path)))
        ui_copy(path, "C:\\DOS;C:\\", sizeof path);
    for (;;) {
        ui_copy(p, dir, max);
        if (*p) {
            if (p[ui_len(p) - 1] != '\\')
                ui_add(p, "\\", max);
            ui_add(p, w, max);
            if (with_ending(p, max))
                return 1;
        }
        if (!*s)
            return 0;
        dir = s;
        while (*s && *s != ';')
            s++;
        if (*s)
            *s++ = 0;
    }
}

struct elf {
    uint8_t id[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};
struct section { uint32_t name, type, flags, addr, off, size, link, info, align, entsize; };

static int read_at(unsigned h, uint32_t at, void *b, unsigned n)
{
    unsigned long p = at;
    return !DosSeek(h, &p) && DosRead(h, b, n) == n;
}
/* Abschnitt .atdos: Anzahl der Symbole oder -1; Symbol nr nach s */
static int about(const char *path, unsigned nr, struct symbol *s, uint32_t *flags)
{
    unsigned h = DosOpen(path), i;
    struct elf e;
    struct section names, k;
    char n[8];
    int r = -1;
    *flags = 0;
    if (FAPI_FAILED(h))
        return -1;
    if (read_at(h, 0, &e, sizeof e) && e.id[0] == 127 && e.id[1] == 'E' &&
        e.shentsize == sizeof k && e.shnum < 64 &&
        read_at(h, e.shoff + e.shstrndx * sizeof k, &names, sizeof names))
        for (i = 1; i < e.shnum && r < 0; i++) {
            struct { char magic[4]; uint32_t flags; } a;
            if (!read_at(h, e.shoff + i * sizeof k, &k, sizeof k) ||
                !read_at(h, names.off + k.name, n, 7) || memcmp(n, DA_SECTION, 7) ||
                !read_at(h, k.off, &a, sizeof a) || memcmp(a.magic, "ATS1", 4))
                continue;
            *flags = a.flags;
            r = (int)((k.size - sizeof a) / sizeof *s);
            if (s && nr < (unsigned)r &&
                !read_at(h, k.off + sizeof a + nr * sizeof *s, s, sizeof *s))
                r = 0;
        }
    DosClose(h);
    return r;
}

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
        about(path, nr, &pic[npic].s, &f) <= (int)nr)
        return &dsp_about.sym[2];
    ui_copy(pic[npic].file, path, sizeof pic->file);
    pic[npic].nr = nr;
    return &pic[npic++].s;
}
static const struct symbol *icon_of(const char *cmd, const char *icon, unsigned nr,
                                    const char *dir)
{
    char p[260];
    if (find(*icon ? icon : cmd, dir, p, sizeof p)) {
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

/* Programme mit Fenster laufen selbst, andere in einem Textfenster */
static int start(const char *title, const char *cmd, const char *dir, int small)
{
    char p[260], w[128], line[FAPI_ARGLEN], was[FAPI_PATHLEN + 4];
    const char *args = word(cmd, w, sizeof w);
    uint32_t flags = 0;
    unsigned r, disk = DosQCurDisk();
    if (!find(cmd, dir, p, sizeof p)) {
        complain("Nicht gefunden: ", w);
        return 0;
    }
    if (ends(p, ".EXE"))
        about(p, 0, 0, &flags);
    *line = 0;
    if (!(flags & DA_WINDOW)) {
        ui_copy(line, "C:\\DOS\\TERM.EXE /T\"", sizeof line);
        ui_add(line, title, sizeof line);
        ui_add(line, "\" ", sizeof line);
    }
    if (flags & DA_WINDOW || !ends(p, "\\CMD.EXE") || *args) {
        const char *q = p;
        while (*q && *q != ' ')
            q++;
        q = *q ? "\"" : "";              /* sonst sucht CMD danach */
        ui_add(line, q, sizeof line);
        ui_add(line, p, sizeof line);
        ui_add(line, q, sizeof line);
        if (*args) {
            ui_add(line, " ", sizeof line);
            ui_add(line, args, sizeof line);
        }
    }
    if (*dir) {
        if (dir[1] == ':')
            DosSelectDisk((unsigned)(upper(*dir) - 'A'));
        DosQCurDir(was);
        if (DosChDir(dir)) {
            DosSelectDisk(disk);
            complain("Das Arbeitsverzeichnis gibt es nicht: ", dir);
            return 0;
        }
    }
    if (small) {
        dsp_state(ME, DS_NEXT);
        dsp_flush();
    }
    r = DosExecPgm(line, EXEC_DETACH);
    if (*dir) {
        DosChDir(was);
        DosSelectDisk(disk);
    }
    if (FAPI_FAILED(r)) {
        complain("Startet nicht: ", p);
        return 0;
    }
    if (small_run)
        dsp_state(ME, DS_SYMBOL);
    return 1;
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
static void put_num(const char *a, int v)
{
    char b[12];
    number(b, v);
    put(a);
    put(b);
}
static int save(void)
{
    unsigned a = DosAllocMem(OUT_MAX), h, bad = 1, i;
    int k, t;
    char b[12];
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
        put(q->name);
        put_num("|", q->x);
        put_num("|", q->y);
        put_num("|", q->w);
        put_num("|", q->h);
        put_num("|", q->st);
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
            put(q->title);
            put("|");
            put(q->cmd);
            put("|");
            put(q->icon);
            put_num("|", q->idx);
            put("|");
            put(q->dir);
            put_num("|", q->hot);
            put_num("|", q->small);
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
            d[n++] = *s;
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
static int load(void)
{
    static char line[600], ord[80];
    unsigned h = DosOpen(INI), a, i, k, n = 0;
    unsigned long size = 0;
    char *t;
    enum { OTHER, SET, LIST, ITEMS } in = OTHER;
    struct group *q = 0;
    int keep = 0;
    if (FAPI_FAILED(h))
        return 0;
    a = DosAllocMem(OUT_MAX);
    if (FAPI_FAILED(a)) {
        DosClose(h);
        return 0;
    }
    t = (char *)a;
    while (size < OUT_MAX && (n = DosRead(h, t + size, OUT_MAX - (unsigned)size)) != 0 &&
           !FAPI_FAILED(n))
        size += n;
    DosClose(h);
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
            numbers(s, &p->st);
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
            numbers(s, &v);
            p->small = v != 0;
        }
    }
    DosFreeMem(a);
    order(ord);
    return ng > 0;
}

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
    }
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
    if (!p)
        return;
    ui_copy(p->title, title, sizeof p->title);
    ui_copy(p->cmd, cmd, sizeof p->cmd);
    ui_copy(p->icon, icon, sizeof p->icon);
    p->idx = (uint8_t)nr;
}
static void defaults(void)
{
    struct group *q;
    def_group("Autostart", 30, 250, 320, 130, 1);
    q = def_group("Verwaltung", 60, 90, 420, 210, 1);
    def_item(q, "Partitionen", "FDISK.EXE", "", 0);
    def_item(q, "Laufwerk C: pr\x81" "fen", "CHKDSK.EXE C:", "FDISK.EXE", 0);
    def_item(q, "CONFIG.SYS", "EDIT.EXE C:\\CONFIG.SYS", "", 0);
    def_item(q, "Netzwerk", "IPCONFIG.EXE", "", 0);
    q = def_group("Zubeh\x94r", 250, 210, 420, 170, 0);
    def_item(q, "Uhr", "CLOCK.EXE", "", 0);
    def_item(q, "Speicher", "MEM.EXE", "", 0);
    q = def_group("Hauptgruppe", 12, 12, 420, 180, 0);
    def_item(q, "Befehlszeile", "CMD.EXE", "TERM.EXE", 0);
    def_item(q, "Editor", "EDIT.EXE", "", 0);
    def_item(q, "Task-Manager", "TASKMAN.EXE", "", 0);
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
static int columns(int i, struct ui_scroll *s)
{
    struct r a = inner(i);
    int w = a.x1 - a.x0, h = a.y1 - a.y0, c = w / CW, rows;
    c = c < 1 ? 1 : c;
    rows = (g[i].n + c - 1) / c;
    s->max = 0;
    if (rows * CH > h) {
        c = (w - UI_SB) / CW;
        c = c < 1 ? 1 : c;
        rows = (g[i].n + c - 1) / c;
        s->x = a.x1 - UI_SB;
        s->y = a.y0;
        s->h = h;
        s->max = rows * CH - h > 0 ? rows * CH - h : 1;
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
    int x = a.x0 + t % c * CW, y = a.y0 + 2 + t / c * CH - g[i].top;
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
        while (s[n] && n < 43 && w + ui_width[0][(uint8_t)s[n]] <= b - 4) {
            w += ui_width[0][(uint8_t)s[n]];
            n++;
            if (s[n] == ' ' || s[n - 1] == '-')
                at = n;
        }
        if (s[n] && at)
            n = at;
        for (i = 0; i < n; i++)
            t[i] = s[i];
        t[n] = 0;
        w = dsp_width(t, DF_UI);
        if (bg != DC_NONE)
            dsp_fill(ME, x + (b - w) / 2 - 2, y + line * 13, (unsigned)w + 4, 15, bg);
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
    caption(a.x0, a.y0 + 35, CW, g[i].it[t].title, 3, on ? UC_WHITE : UC_BLACK,
            on ? UC_BLUE : sel ? UC_FACE : DC_NONE);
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
        dsp_fill(ME, a.x0, a.y0, CW, ICON_H, GROUND);
        dsp_icon(ME, a.x0 + (CW - 32) / 2, a.y0 + 2, &dsp_about.sym[1]);
        caption(a.x0, a.y0 + 37, CW, q->name, 2, on ? UC_WHITE : UC_BLACK,
                on ? UC_BLUE : DC_NONE);
        return;
    }
    if (p->y0 < n.y0 || p->x0 < n.x0 || p->x1 > n.x1 || p->y1 > n.y1) {
        static const uint8_t box[2][8] = {
            { 0xFF, 0xFF, 0x81, 0x81, 0x81, 0x81, 0x81, 0xFF },
            { 0, 0, 0, 0, 0, 0, 0x7E, 0x7E } };
        ui_edge(ME, a.x0, a.y0, w, h, UC_BLACK);
        ui_box(ME, a.x0 + 1, a.y0 + 1, w - 2, h - 2, 0);
        ui_edge(ME, a.x0 + 2, a.y0 + 2, w - 4, h - 4, UC_FACE);
        ui_edge(ME, a.x0 + 3, a.y0 + 3, w - 6, h - 6, UC_BLACK);
        dsp_fill(ME, n.x0, a.y0 + EDGE, (unsigned)(n.x1 - n.x0), TITLE - 1,
                 on ? UC_BLUE : UC_DARK);
        dsp_fill(ME, n.x0, n.y0 - 1, (unsigned)(n.x1 - n.x0), 1, UC_BLACK);
        for (t = 0; t < NBTN; t++) {
            struct r k = button(i, t);
            dsp_fill(ME, k.x0, k.y0, 1, TITLE - 1, UC_BLACK);
            dsp_fill(ME, k.x0 + 1, k.y0, TITLE - 2, TITLE - 1, UC_FACE);
            ui_box(ME, k.x0 + 1, k.y0, TITLE - 2, TITLE - 1, 0);
            dsp_mono(ME, k.x0 + 6, k.y0 + 5, 8, 8, box[t], 1, UC_BLACK, DC_NONE);
        }
        ui_fit(b, q->name, n.x1 - n.x0 - NBTN * TITLE - 12, DF_BOLD);
        dsp_label(ME, n.x0 + 6, a.y0 + EDGE + 1, b, on ? UC_WHITE : UC_FACE, DC_NONE,
                  DF_BOLD);
    }
    c = columns(i, &s);
    if (s.max && p->x1 > s.x)
        ui_scroll_paint(ME, &s);
    n.x1 -= s.max ? UI_SB : 0;
    if (!cut(&n, p))
        return;
    dsp_clip(ME, n.x0, n.y0, (unsigned)(n.x1 - n.x0), (unsigned)(n.y1 - n.y0));
    dsp_fill(ME, n.x0, n.y0, (unsigned)(n.x1 - n.x0), (unsigned)(n.y1 - n.y0), UC_WHITE);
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
                 (unsigned)(l[k].y1 - l[k].y0), GROUND);
}
static void expose(struct ui_win *u, int x, int y, int w, int h)
{
    struct r a = { x, y, x + w, y + h };
    (void)u;
    paint(&a, 1);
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
        a.y1 = a.y0 + EDGE + TITLE;
        redo_item(i, g[i].sel);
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
    for (t = 0; t < g[i].n; t++) {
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

static void drag_group(int i, struct de *e)
{
    struct r f = field_r(), first = rect(i), old = first;
    int gx = e->x - first.x0, gy = e->y - first.y0, bw = first.x1 - first.x0;
    while (ui_track(&me, e)) {
        struct r now, from, to, o[4];
        int nx = e->x - gx, ny = e->y - gy, dx, dy, n;
        ny = ny < f.y0 ? f.y0 : ny > f.y1 - 12 ? f.y1 - 12 : ny;
        nx = nx < f.x0 - bw + 60 ? f.x0 - bw + 60 : nx > f.x1 - 60 ? f.x1 - 60 : nx;
        if (dsp_more() || (nx == old.x0 && ny == old.y0))
            continue;
        dx = nx - old.x0;
        dy = ny - old.y0;
        g[i].x = nx;
        g[i].y = ny - UI_BAR;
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
static int transfer(int from, int t, int to, int copy)
{
    struct item *p = new_item(&g[to]);
    if (!p) {
        complain("Diese Gruppe ist voll: ", g[to].name);
        return 0;
    }
    memcpy(p, &g[from].it[t], sizeof *p);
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
    if (t >= 0 && t < g[i].n)
        start(p->title, p->cmd, p->dir, p->small);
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
            while (ui_track(&me, e))
                ;
            k = group_at(e->x, e->y);
            x -= e->x;
            y -= e->y;
            if (k >= 0 && k != i && (x > 8 || x < -8 || y > 8 || y < -8))
                transfer(i, t, k, e->mods & NKM_CTRL);
        }
        return;
    }
    if (e->y >= a.y0 + EDGE && e->y < n.y0 && e->x >= n.x0 && e->x < n.x1) {
        if (k)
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

static char f_title[40], f_cmd[128], f_dir[80], f_icon[80], f_name[32];
static unsigned f_nr;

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
    if (find(f_icon, f_dir, p, sizeof p)) {
        f_count = about(p, f_nr, &f_sym, &fl);
        if (f_count > 0 && (int)f_nr >= f_count) {
            f_nr = 0;
            about(p, 0, &f_sym, &fl);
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
    { .type = UT_CHECK, .id = 13, .x = 138, .y = 106, .w = 180, .h = 16,
      .text = "Als &Symbol starten" },
    { .type = UT_ICON, .id = 14, .x = 40, .y = 104, .w = 32, .h = 32 },
    OKCANCEL(364, 12),
    { .type = UT_BUTTON, .id = 15, .x = 364, .y = 76, .w = 110, .h = 26,
      .text = "D&urchsuchen..." },
    { .type = UT_BUTTON, .id = 16, .x = 364, .y = 108, .w = 110, .h = 26,
      .text = "A&nderes Symbol..." },
};
static int item_hook(struct ui_ctl *c, unsigned what)
{
    if (c->id == 15) {
        if (!ui_file(&me, "Programm w\x84hlen", ".EXE.CMD", f_cmd, sizeof f_cmd))
            return 0;
        *f_icon = 0;
        f_nr = 0;
        ui_refresh(&item_c[3]);
    } else if (c->id == 16) {
        char was[80];
        unsigned nr = f_nr;
        ui_copy(was, f_icon, sizeof was);
        if (!*f_icon)
            find(f_cmd, f_dir, f_icon, sizeof f_icon);
        f_look();
        if (ui_dialog(&me, "Anderes Symbol", 414, 116, icon_c,
                      sizeof icon_c / sizeof *icon_c, icon_hook) != UI_OK) {
            ui_copy(f_icon, was, sizeof f_icon);
            f_nr = nr;
        }
    } else if (c->id == UI_OK && !*f_cmd) {
        complain("Bitte eine Befehlszeile angeben.", "");
        return -1;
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
    item_c[6].value = q->small;
    item_c[7].sym = icon_of(f_cmd, f_icon, f_nr, f_dir);
    if (ui_dialog(&me, p ? "Programmeigenschaften" : "Neues Programm", 486, 148, item_c,
                  sizeof item_c / sizeof *item_c, item_hook) != UI_OK)
        return;
    if (!p && !(p = new_item(&g[i]))) {
        complain("Diese Gruppe ist voll: ", g[i].name);
        return;
    }
    if (!*f_title) {                    /* wie die Datei, ohne Pfad und Endung */
        const char *s = w;
        word(f_cmd, w, sizeof w);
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
    p->known = 0;
    g[i].sel = (int)(p - g[i].it);
    redo(i);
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
        word(f_cmd, w, sizeof w);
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
    if (save_end) {
        remember();
        if (!save() && leaving > 1 &&
            ui_message(&me, ME_TITLE, "Trotzdem ausschalten?", UM_YESNO) != UI_YES) {
            leaving = 0;
            return;
        }
    }
    if (leaving > 1)
        DosShutdown(leaving == 3);
    DosExit(0);
}

/* --- Menue ------------------------------------------------------------------------------ */

enum { M_NEW = 1, M_OPEN, M_MOVE, M_COPY, M_DEL, M_PROP, M_RUN, M_DEF, M_END, M_SMALL, M_SAVE,
       M_NOW, M_CASC, M_TILE, M_INFO, M_GROUP = 100 };
static struct ui_item file_m[] = {
    { "&Neu...", M_NEW, 0 }, { "&\x99" "ffnen\tEingabe", M_OPEN, 0 },
    { "&Verschieben...\tF7", M_MOVE, 0 }, { "&Kopieren...\tF8", M_COPY, 0 },
    { "&L\x94schen\tEntf", M_DEL, 0 }, { "&Eigenschaften...\tAlt+Eingabe", M_PROP, 0 },
    { 0, 0, 0 }, { "&Ausf\x81hren...", M_RUN, 0 },
    { "&Standardgruppen wiederherstellen", M_DEF, 0 },
    { 0, 0, 0 }, { "&Beenden...\tAlt+F4", M_END, 0 },
}, opt_m[] = {
    { "&Symbol nach Programmstart", M_SMALL, 0 },
    { "&Lage beim Beenden speichern", M_SAVE, 0 },
    { "Lage &jetzt speichern", M_NOW, 0 },
}, win_m[4 + NGRP] = {
    { "&\x9A" "berlappend\tUmschalt+F5", M_CASC, 0 },
    { "&Nebeneinander\tUmschalt+F4", M_TILE, 0 }, { 0, 0, 0 },
}, help_m[] = {
    { "&Info...", M_INFO, 0 },
};
static struct ui_menu menu[] = {
    { "&Datei", file_m, sizeof file_m / sizeof *file_m },
    { "&Optionen", opt_m, sizeof opt_m / sizeof *opt_m },
    { "&Fenster", win_m, 3 },
    { "&Hilfe", help_m, 1 },
};
static void menus(void)                 /* an den Zustand anpassen */
{
    static char t[NGRP][40];
    int i, it = has_item();
    static const uint8_t need_item[] = { 2, 3 };
    for (i = 0; i < 2; i++)
        file_m[need_item[i]].flags = it ? 0 : UI_GRAY;
    file_m[1].flags = file_m[4].flags = file_m[5].flags = ng ? 0 : UI_GRAY;
    opt_m[0].flags = small_run ? UI_CHECK : 0;
    opt_m[1].flags = save_end ? UI_CHECK : 0;
    for (i = 0; i < ng; i++) {
        t[i][0] = 0;
        if (i < 9) {
            t[i][0] = '&';
            t[i][1] = (char)('1' + i);
            t[i][2] = ' ';
            t[i][3] = 0;
        }
        ui_add(t[i], g[i].name, sizeof t[i]);
        win_m[3 + i] = (struct ui_item){ t[i], (uint16_t)(M_GROUP + i),
                                         i == cur() ? UI_CHECK : 0 };
    }
    menu[2].n = ng ? 3 + (unsigned)ng : 2;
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

static void command(struct ui_win *u, unsigned id)
{
    int i = cur(), t = i >= 0 ? g[i].sel : -1;
    char b[128];
    (void)u;
    switch (id) {
    case M_NEW:
        if (!ng) {
            edit_group(-1);
            break;
        }
        if (ui_dialog(&me, "Neu", 318, 82, new_c, sizeof new_c / sizeof *new_c, 0) == UI_OK) {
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
        all();
        save();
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
    case M_INFO:
        info();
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

static void next_group(void)
{
    if (ng > 1)                         /* die hinterste kommt nach vorn */
        to_front(z[ng - 1]);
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
    if (!has_item() || e->mods & NKM_ALT)
        return;
    c = columns(i, &s);
    t = g[i].sel;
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
    case DE_CLOSE:
        leave();
        break;
    case DE_END:
        if (e->w)
            leaving = 0;
        else
            ended();
    }
}

void main(void)
{
    struct de e;
    int i, t, first = 1;

    dsp_start();
    ui_next(&e, NK_FOREVER);            /* DE_SCREEN */
    if (!load()) {
        defaults();
        save();
    }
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
    me.menu = menu;
    me.nmenu = sizeof menu / sizeof *menu;
    me.paint = expose;
    me.command = command;
    me.event = event;
    menus();
    ui_open(&me, GROUND, DW_SIZEABLE | DW_PLACE | (frame_st == DS_BIG ? DW_BIG : 0),
            ME_TITLE, frame_x, frame_y, 0);
    for (;;) {
        if (first) {
            if (ui_next(&e, 200)) {
                ui_dispatch(&e);
                continue;
            }
            first = 0;                  /* erst das Bild, dann der Autostart */
            for (i = 0; i < ng; i++)
                if (equal(g[i].name, startup))
                    for (t = 0; t < g[i].n; t++)
                        open_item(i, t);
            continue;
        }
        if (!ui_next(&e, leaving ? 15000 : NK_FOREVER)) {
            leaving = ui_message(&me, "Oberfl\x84" "che beenden",
                "Ein Programm ist noch offen.\nTrotzdem beenden? Was darin nicht "
                "gespeichert ist, geht verloren.", UM_YESNO) == UI_YES ? leaving : 0;
            dsp_end(ME, leaving ? 1 : 2);
            continue;
        }
        ui_dispatch(&e);
    }
}

/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - WINFILE: Datei-Manager
 *
 *   WINFILE [VERZEICHNIS]
 *
 * Aufbau und Tasten wie WINFILE der 6.x (apps/task_winfile.c) und der Datei-Manager
 * von Windows: oben die Laufwerke, links der Verzeichnisbaum, rechts der Inhalt.
 * F7 verschiebt, F8 kopiert, Entf loescht, Eingabe oeffnet; Ziehen mit der Maus
 * verschiebt auf demselben Laufwerk und kopiert auf ein anderes, mit Strg immer
 * kopieren, mit Umschalt immer verschieben. Ein Verzeichnis je Fenster, "Neues
 * Fenster" startet das Programm noch einmal.
 *
 * Was es schon gibt, wird erst ersetzt, wenn die Kopie fertig ist. Gelesen wird
 * nur, was zu sehen ist: im Baum die aufgeklappten Zweige, rechts ein Verzeichnis. */
#include "fapi32.h"
#include "ui.h"
#include "run.h"

#define ME      1
#define PW      40                      /* Fortschritt */
#define ROW     18
#define BAR     26                      /* Laufwerke */
#define FOOT    22                      /* Statuszeile */
#define YELLOW  0xFFFF80
static const char TITLE[] = "Datei-Manager", INI[] = "C:\\DOS\\WINFILE.INI";

struct buffer { char *b; unsigned n, cap; };    /* waechst, Stellen statt Zeiger */
struct node {
    unsigned name;                      /* in tnames */
    uint8_t depth, open;
};
struct ent {
    unsigned long size;
    unsigned name;                      /* in lnames */
    uint16_t date, time, w;             /* w: Breite des Namens */
    uint8_t attr, sel;
};
static struct buffer tbuf, tnames, lbuf, lnames;
#define T       ((struct node *)tbuf.b)
#define L       ((struct ent *)lbuf.b)
static int nt, nl;                      /* Zeilen im Baum, Eintraege rechts */
static int tsel, cur, anchor, up;       /* up: Eintrag 0 ist ".." */
static int nsel, late;                  /* late: rechts noch nicht gelesen */
static unsigned long skb, tkb;          /* KB ausgewaehlt, alle */
static char dir[FAPI_PATHLEN + 4];
static struct ui_win me;
static struct ui_scroll ts, ls;
enum { P_TREE, P_LIST };
static uint8_t pane = P_LIST, active;
static uint8_t details, sort, hidden, changed;
enum { S_NAME, S_TYPE, S_SIZE, S_DATE };
static int split = 200, lx, ly, lw, lh, colw = 100, namew = 60, foot_y, body_y;
static struct { char c; uint8_t kind; } drive[26];
static int nd;
static char foot_l[80], foot_r[80];

/* --- Hilfen ------------------------------------------------------------------ */

static int upper(char c)
{
    return (uint8_t)(c >= 'a' && c <= 'z' ? c - 32 : c);
}
static int compare(const char *a, const char *b)
{
    while (*a && upper(*a) == upper(*b))
        a++, b++;
    return upper(*a) - upper(*b);
}
static int ends(const char *s, const char *e)
{
    unsigned n = ui_len(s), k = ui_len(e);
    return n >= k && !compare(s + n - k, e);
}
static int dots(const char *s) { return s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2])); }
/* d darf a sein. Zu lang: "?", das gibt es nie (nie ein gekuerzter Pfad) */
static void join(char *d, const char *a, const char *b)
{
    if (ui_len(a) + ui_len(b) + 2 > FAPI_PATHLEN) {
        ui_copy(d, "?", 2);
        return;
    }
    if (d != a)
        ui_copy(d, a, FAPI_PATHLEN);
    if (*d && d[ui_len(d) - 1] != '\\')
        ui_add(d, "\\", FAPI_PATHLEN);
    ui_add(d, b, FAPI_PATHLEN);
}
static const char *base(const char *p)
{
    const char *s = p;
    for (; *p; p++)
        if ((*p == '\\' || *p == ':') && p[1])
            s = p + 1;
    return s;
}
static void parent(char *d, const char *p)
{
    unsigned n = (unsigned)(base(p) - p);
    ui_copy(d, p, n + 1);
    if (n > 3)
        d[n - 1] = 0;
}
/* a liegt in b oder ist b */
static int within(const char *a, const char *b)
{
    while (*b && upper(*a) == upper(*b))
        a++, b++;
    return !*b && (!*a || *a == '\\' || a[-1] == '\\');
}
static int number(char *d, unsigned long v)     /* mit Punkten: 1.234.567 */
{
    char t[16];
    int n = 0, k = 0, i;
    do {
        if (k && k % 3 == 0)
            t[n++] = '.';
        t[n++] = (char)('0' + v % 10);
        k++;
    } while (v /= 10);
    for (i = 0; i < n; i++)
        d[i] = t[n - 1 - i];
    d[n] = 0;
    return n;
}
static void add_number(char *d, unsigned long v, unsigned max)
{
    char t[16];
    number(t, v);
    ui_add(d, t, max);
}
static void two(char *d, unsigned v)
{
    d[0] = (char)('0' + v / 10 % 10);
    d[1] = (char)('0' + v % 10);
}
static void date_text(char *d, const struct ent *e)     /* TT.MM.JJJJ SS:MM */
{
    unsigned y = 1980U + (e->date >> 9);
    ui_copy(d, "00.00.0000 00:00", 17);
    if (!e->date) {
        *d = 0;
        return;
    }
    two(d, e->date & 31);
    two(d + 3, e->date >> 5 & 15);
    two(d + 6, y / 100);
    two(d + 8, y % 100);
    two(d + 11, e->time >> 11);
    two(d + 14, e->time >> 5 & 63);
}
static int grow(struct buffer *b, unsigned n)   /* n Byte mehr */
{
    unsigned a, want = b->cap ? b->cap : 4096;
    if (b->n + n <= b->cap)
        return 1;
    while (want < b->n + n)
        want *= 2;
    a = DosAllocMem(want);
    if (FAPI_FAILED(a))
        return 0;
    if (b->b) {
        memcpy((char *)a, b->b, b->n);
        DosFreeMem((unsigned)b->b);
    }
    b->b = (char *)a;
    b->cap = want;
    return 1;
}
static int keep(struct buffer *b, const char *s, unsigned *at)
{
    unsigned n = ui_len(s) + 1;
    if (!grow(b, n))
        return 0;
    memcpy(b->b + b->n, s, n);
    *at = b->n;
    b->n += n;
    return 1;
}
static int is_dir(const char *p)
{
    struct fapi_dirent e;
    unsigned r = DosFindEntry(&e, 0, p);
    return !r || r == FAPI_ERR_NOMORE;
}
static int exists(const char *p)
{
    unsigned h = DosOpen(p);
    if (h == FAPI_ERR_INUSE)
        return 1;
    if (FAPI_FAILED(h))
        return 0;
    DosClose(h);
    return 1;
}
static const char *reason(unsigned r)
{
    static const struct { unsigned r; const char *s; } t[] = {
        { FAPI_ERR_NOFILE, "nicht gefunden" }, { FAPI_ERR_NOPATH, "den Weg gibt es nicht" },
        { FAPI_ERR_DENIED, "Zugriff verweigert" }, { FAPI_ERR_WP, "schreibgesch\x81tzt" },
        { FAPI_ERR_INUSE, "wird gerade benutzt" }, { FAPI_ERR_EXIST, "gibt es schon" },
        { FAPI_ERR_FULL, "das Laufwerk ist voll" }, { FAPI_ERR_NOTREADY, "nicht bereit" },
        { FAPI_ERR_READ, "Lesefehler" }, { FAPI_ERR_ARG, "der Name geht nicht" },
        { FAPI_ERR_NOFS, "nicht formatiert" }, { FAPI_ERR_NOMEM, "zu wenig Speicher" },
    };
    static char n[24];
    unsigned i;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (t[i].r == r)
            return t[i].s;
    ui_copy(n, "Fehler ", sizeof n);
    add_number(n, r & 0xFFFF, sizeof n);
    return n;
}
static void complain(const char *a, const char *b, unsigned r)
{
    char t[FAPI_PATHLEN + 120];
    ui_copy(t, a, sizeof t);
    ui_add(t, b, sizeof t);
    if (r) {
        ui_add(t, "\n\n(", sizeof t);
        ui_add(t, reason(r), sizeof t);
        ui_add(t, ")", sizeof t);
    }
    ui_message(&me, TITLE, t, UM_OK);
}

/* --- Baum --------------------------------------------------------------------- */

static const char *tname(int i) { return tnames.b + T[i].name; }
static void path_of(int i, char *d)
{
    int k, at;
    ui_copy(d, tname(0), FAPI_PATHLEN);
    for (k = 1; k <= T[i].depth; k++) {
        for (at = i; T[at].depth != k; at--)
            ;
        join(d, d, tname(at));
    }
}
static int below(int i)                 /* erste Zeile hinter dem Zweig */
{
    int k = i + 1;
    while (k < nt && T[k].depth > T[i].depth)
        k++;
    return k;
}
static int insert(int at, const char *name, int depth)
{
    unsigned n;
    int i;
    if (!keep(&tnames, name, &n) || !grow(&tbuf, sizeof(struct node)))
        return 0;
    for (i = nt; i > at; i--)
        T[i] = T[i - 1];
    T[at] = (struct node){ n, (uint8_t)depth, 0 };
    tbuf.n += sizeof(struct node);
    nt++;
    return 1;
}
static void close_node(int i)
{
    int k = below(i), n = k - i - 1;
    T[i].open = 0;
    if (!n)
        return;
    for (; k < nt; k++)
        T[k - n] = T[k];
    nt -= n;
    tbuf.n -= (unsigned)n * sizeof(struct node);
    if (tsel > i)
        tsel = tsel <= i + n ? i : tsel - n;
}
static unsigned open_node(int i)
{
    struct fapi_dirent e;
    char p[FAPI_PATHLEN];
    unsigned k, r;
    int end = i + 1, at;
    if (T[i].open || T[i].depth > 60)
        return 0;
    path_of(i, p);
    for (k = 0; !(r = DosFindEntry(&e, k, p)); k++) {
        if (!(e.attr & 0x10) || dots(e.name) || (e.attr & 6 && !hidden))
            continue;
        for (at = end; at > i + 1 && compare(tname(at - 1), e.name) > 0; at--)
            ;
        if (!insert(at, e.name, T[i].depth + 1))
            return FAPI_ERR_NOMEM;
        if (tsel >= at)
            tsel++;
        end++;
    }
    T[i].open = 1;
    return r == FAPI_ERR_NOMORE ? 0 : r;
}
/* Zeile von p, klappt den Weg dorthin auf; endet beim letzten, das es gibt */
static int reveal(const char *p)
{
    int i = 0, k, end;
    char n[256];
    unsigned j;
    for (p += 3; *p; ) {
        for (j = 0; *p && *p != '\\'; p++)
            if (j + 1 < sizeof n)
                n[j++] = *p;
        n[j] = 0;
        while (*p == '\\')
            p++;
        open_node(i);
        end = below(i);
        for (k = i + 1; k < end && (T[k].depth != T[i].depth + 1 || compare(tname(k), n)); k++)
            ;
        if (k == end) {                 /* versteckt: trotzdem zeigen */
            char d[FAPI_PATHLEN];
            path_of(i, d);
            join(d, d, n);
            if (!is_dir(d) || !insert(k, n, T[i].depth + 1))
                break;
            if (tsel >= k)
                tsel++;
        }
        i = k;
    }
    return i;
}
static void root(char letter)
{
    char r[4] = "C:\\";
    r[0] = letter;
    nt = tsel = 0;
    tbuf.n = tnames.n = 0;
    insert(0, r, 0);
}

/* --- Inhalt ------------------------------------------------------------------- */

static const char *lname(int i) { return lnames.b + L[i].name; }
static const char *ending(const char *s)
{
    const char *e = "";
    for (; *s; s++)
        if (*s == '.')
            e = s;
    return e;
}
static int before(const struct ent *a, const struct ent *b)
{
    int d = !(a->attr & 0x10) - !(b->attr & 0x10);
    const char *x = lnames.b + a->name, *y = lnames.b + b->name;
    if (d)
        return d < 0;
    if (sort == S_TYPE)
        d = compare(ending(x), ending(y));
    else if (sort == S_SIZE)
        d = a->size == b->size ? 0 : a->size > b->size ? -1 : 1;
    else if (sort == S_DATE)
        d = a->date != b->date ? b->date - a->date : b->time - a->time;
    return (d ? d : compare(x, y)) < 0;
}
static void order(void)
{
    int gap, i, k;
    struct ent t;
    for (gap = nl / 2; gap; gap /= 2)
        for (i = up + gap; i < nl; i++) {
            t = L[i];
            for (k = i; k - gap >= up && before(&t, &L[k - gap]); k -= gap)
                L[k] = L[k - gap];
            L[k] = t;
        }
}
static void count(void)
{
    int i;
    nsel = 0;
    skb = tkb = 0;
    for (i = up; i < nl; i++) {
        unsigned long k = (L[i].size + 1023) / 1024;
        tkb += k;
        if (L[i].sel) {
            nsel++;
            skb += k;
        }
    }
}
static int add(const char *name, const struct fapi_dirent *e)
{
    struct ent t = { .attr = 0x10 };
    int w = dsp_width(name, DF_UI);
    if (!keep(&lnames, name, &t.name) || !grow(&lbuf, sizeof t))
        return 0;
    if (e) {
        t.size = e->size;
        t.date = e->date;
        t.time = e->time;
        t.attr = e->attr;
    }
    t.w = (uint16_t)w;
    namew = w > namew ? w : namew;
    L[nl++] = t;
    lbuf.n += sizeof t;
    return 1;
}
static void layout(void);
static void read_list(const char *mark)         /* mark: dort steht die Marke */
{
    struct fapi_dirent e;
    unsigned k, r = 0;
    int i;
    lbuf.n = lnames.n = 0;
    nl = cur = anchor = late = 0;
    namew = 60;
    up = dir[3] != 0;
    if (up)
        add("..", 0);
    for (k = 0; !(r = DosFindEntry(&e, k, dir)); k++)
        if (!(e.attr & 8) && !dots(e.name) && (!(e.attr & 6) || hidden))
            if (!add(e.name, &e)) {
                r = FAPI_ERR_NOMEM;
                break;
            }
    order();
    for (i = up; mark && i < nl; i++)
        if (!compare(lname(i), mark))
            cur = anchor = i;
    if (cur >= up && nl > up && mark)
        L[cur].sel = 1;
    count();
    ls.pos = 0;
    layout();
    if (r != FAPI_ERR_NOMORE)
        complain("Das l\x84\xE1t sich nicht ganz lesen: ", dir, r);
}

/* --- Zeichnen ------------------------------------------------------------------- */

static int cols(void)                   /* Spalten nebeneinander, die ganz passen */
{
    int n = lw / colw;
    return details || !n ? 1 : n;
}
static int rows(void) { return lh / ROW > 0 ? lh / ROW : 1; }
static void layout(void)
{
    int r;
    body_y = UI_BAR + BAR;
    foot_y = me.h - FOOT;
    if (split > me.w - 120)
        split = me.w - 120;
    if (split < 60)
        split = 60;
    ts = (struct ui_scroll){ .x = split - UI_SB, .y = body_y, .h = foot_y - body_y,
                             .pos = ts.pos, .line = 1 };
    ts.page = ts.h / ROW > 0 ? ts.h / ROW : 1;
    ts.max = nt > ts.page ? nt - ts.page : 0;
    ts.pos = ts.pos > ts.max ? ts.max : ts.pos;
    lx = split + 4;
    ly = body_y;
    lw = me.w - lx;
    lh = foot_y - body_y;
    if (details) {
        lw -= UI_SB;
        colw = lw;
        ls = (struct ui_scroll){ .x = lx + lw, .y = ly, .h = lh, .pos = ls.pos, .line = 1,
                                 .page = rows() };
        ls.max = nl - rows();
    } else {
        lh -= UI_SB;
        colw = namew + 34;
        colw = colw > lw && lw > 60 ? lw : colw;
        r = rows();
        ls = (struct ui_scroll){ .x = lx, .y = ly + lh, .h = lw, .pos = ls.pos, .line = 1,
                                 .page = cols(), .across = 1 };
        ls.max = (nl + r - 1) / r - cols();
    }
    ls.max = ls.max < 0 ? 0 : ls.max;
    ls.pos = ls.pos > ls.max ? ls.max : ls.pos;
}

enum { I_CLOSED, I_OPEN, I_UP, I_PROG, I_DOC, I_FILE };
static void icon(int x, int y, int kind)        /* 16 x 13, der Grund ist weiss */
{
    static const uint8_t pic[6][26] = {
        { 0x3C,0x00, 0x42,0x00, 0x81,0xFE, 0x80,0x01, 0x80,0x01, 0x80,0x01, 0x80,0x01,
          0x80,0x01, 0x80,0x01, 0x80,0x01, 0x80,0x01, 0x7F,0xFE, 0,0 },
        { 0x3C,0x00, 0x42,0x00, 0x81,0xF8, 0x80,0x04, 0x87,0xFF, 0x88,0x01, 0x90,0x01,
          0x90,0x02, 0xA0,0x02, 0xA0,0x04, 0xC0,0x04, 0x7F,0xF8, 0,0 },
        { 0x00,0x00, 0x04,0x00, 0x0E,0x00, 0x1F,0x00, 0x3F,0x80, 0x0E,0x00, 0x0E,0x00,
          0x0E,0x00, 0x0F,0xF0, 0x0F,0xF0, 0x00,0x00, 0,0, 0,0 },
        { 0xFF,0xFE, 0xFF,0xFE, 0xFF,0xFE, 0x80,0x02, 0x80,0x02, 0x80,0x02, 0x80,0x02,
          0x80,0x02, 0x80,0x02, 0x80,0x02, 0xFF,0xFE, 0,0, 0,0 },
        { 0x3F,0xC0, 0x20,0x60, 0x2F,0x50, 0x20,0x78, 0x2F,0xC8, 0x20,0x08, 0x2F,0xE8,
          0x20,0x08, 0x2F,0xE8, 0x20,0x08, 0x2F,0xE8, 0x20,0x08, 0x3F,0xF8 },
        { 0x3F,0xC0, 0x20,0x60, 0x20,0x50, 0x20,0x78, 0x20,0x08, 0x20,0x08, 0x20,0x08,
          0x20,0x08, 0x20,0x08, 0x20,0x08, 0x20,0x08, 0x20,0x08, 0x3F,0xF8 },
    };
    if (kind <= I_OPEN) {
        dsp_fill(ME, x + 2, y + 1, 5, 2, YELLOW);
        dsp_fill(ME, x + 1, y + 3, kind ? 12 : 14, 8, YELLOW);
    }
    dsp_mono(ME, x, y, 16, 13, pic[kind], 2, kind == I_PROG ? UC_BLUE : UC_BLACK, DC_NONE);
}
static void mark(int x, int y, int w, int on, int focus)        /* Grund eines Namens */
{
    dsp_fill(ME, x, y, (unsigned)w, ROW, !on ? UC_WHITE : focus ? look->on : UC_FACE);
}
static void tree_row(int r)
{
    int i = ts.pos + r, y = body_y + r * ROW, w = split - UI_SB, x, k, j, h = ROW, on;
    char t[128];
    if (y >= foot_y)
        return;
    if (y + h > foot_y)
        h = foot_y - y;
    dsp_clip(ME, 0, y, (unsigned)w, (unsigned)h);
    dsp_fill(ME, 0, y, (unsigned)w, ROW, UC_WHITE);
    if (i < nt) {
        for (k = 1; k <= T[i].depth; k++) {     /* Linien zu den Nachbarn */
            for (j = i + 1; j < nt && T[j].depth > k; j++)
                ;
            x = 4 + (k - 1) * 18 + 8;
            if (k == T[i].depth) {
                dsp_fill(ME, x, y, 1, j < nt && T[j].depth == k ? ROW : ROW / 2, UC_DARK);
                dsp_fill(ME, x, y + ROW / 2, 10, 1, UC_DARK);
            } else if (j < nt && T[j].depth == k)
                dsp_fill(ME, x, y, 1, ROW, UC_DARK);
        }
        x = 4 + T[i].depth * 18;
        icon(x, y + 2, i == tsel ? I_OPEN : I_CLOSED);
        ui_fit(t, tname(i), w - x - 24 > 20 ? w - x - 24 : 20, DF_UI);
        on = i == tsel;
        k = dsp_width(t, DF_UI) + 6;
        if (on)
            mark(x + 19, y, k, 1, active && pane == P_TREE);
        dsp_label(ME, x + 22, y + 1, t, on && active && pane == P_TREE ? look->on_text : UC_BLACK,
                  DC_NONE, DF_UI);
    }
    dsp_clip(ME, 0, 0, 0, 0);
}
static int place(int i, int *x, int *y)         /* Ecke eines Eintrags, 0 = nicht zu sehen */
{
    int r = rows();
    if (details) {
        *x = lx;
        *y = ly + (i - ls.pos) * ROW;
    } else {
        *x = lx + (i / r - ls.pos) * colw;
        *y = ly + i % r * ROW;
    }
    return *x >= lx && *x < lx + lw && *y >= ly && *y < ly + lh;
}
static void right(int x, int y, const char *s, uint32_t c)
{
    dsp_label(ME, x - dsp_width(s, DF_UI), y, s, c, DC_NONE, DF_UI);
}
static void item(int i)
{
    int x, y, w, k, col = 0, on, h;
    char t[128], d[24];
    const struct ent *e;
    uint32_t fg;
    if (i < 0 || i >= nl || !place(i, &x, &y))
        return;
    e = &L[i];
    w = x + colw > lx + lw ? lx + lw - x : colw;
    h = y + ROW > ly + lh ? ly + lh - y : ROW;
    on = active && pane == P_LIST;
    fg = e->sel && on ? look->on_text : UC_BLACK;
    dsp_clip(ME, x, y, (unsigned)w, (unsigned)h);
    dsp_fill(ME, x, y, 22, ROW, UC_WHITE);
    icon(x + 3, y + 2, up && !i ? I_UP : e->attr & 0x10 ? I_CLOSED :
         ends(lname(i), ".EXE") || ends(lname(i), ".CMD") ? I_PROG :
         ends(lname(i), ".TXT") || ends(lname(i), ".INI") || ends(lname(i), ".SYS") ?
         I_DOC : I_FILE);
    col = details ? colw - 270 : colw - 26;     /* Platz fuer den Namen */
    col = col > namew + 8 ? namew + 8 : col < 60 ? 60 : col;
    ui_fit(t, lname(i), col - 6, DF_UI);
    k = details ? w - 22 : (dsp_width(t, DF_UI)) + 6;
    mark(x + 22, y, k, e->sel, on);
    if (!details)
        dsp_fill(ME, x + 22 + k, y, (unsigned)(w > 22 + k ? w - 22 - k : 0), ROW, UC_WHITE);
    dsp_label(ME, x + 25, y + 1, t, fg, DC_NONE, DF_UI);
    if (details && !(up && !i)) {
        int a = x + 22 + col;
        if (!(e->attr & 0x10)) {
            number(d, e->size);
            right(a + 76, y + 1, d, fg);
        }
        date_text(d, e);
        if (*d) {
            char s[8];
            ui_copy(s, d + 11, sizeof s);
            d[10] = 0;
            right(a + 152, y + 1, d, fg);
            right(a + 192, y + 1, s, fg);
        }
        for (k = 0; k < 4; k++) {
            static const uint8_t bit[4] = { 1, 2, 4, 0x20 };
            static const char *const l[4] = { "R", "H", "S", "A" };
            if (e->attr & bit[k])
                dsp_label(ME, a + 200 + k * 11, y + 1, l[k], fg, DC_NONE, DF_UI);
        }
    }
    if (i == cur && on)
        ui_edge(ME, x + 22, y, details ? w - 22 : k > w - 22 ? w - 22 : k, ROW,
                e->sel ? YELLOW : UC_BLACK);
    dsp_clip(ME, 0, 0, 0, 0);
}
static void list_rest(void)             /* weisse Flaeche hinter dem letzten Eintrag */
{
    int r = rows(), n = nl - ls.pos * (details ? 1 : r), c, k, w;
    n = n < 0 ? 0 : n;
    if (details) {
        if (n * ROW < lh)
            dsp_fill(ME, lx, ly + n * ROW, (unsigned)lw, (unsigned)(lh - n * ROW), UC_WHITE);
        return;
    }
    for (c = 0; c * colw < lw; c++) {
        k = n - c * r;
        k = k < 0 ? 0 : k > r ? r : k;
        w = (c + 1) * colw > lw ? lw - c * colw : colw;
        if (k * ROW < lh)
            dsp_fill(ME, lx + c * colw, ly + k * ROW, (unsigned)w, (unsigned)(lh - k * ROW),
                     UC_WHITE);
    }
}
static void list_paint(void)
{
    int i = ls.pos * (details ? 1 : rows()), x, y, n = details ? rows() + 1 :
        rows() * (cols() + 1);
    for (; n-- && i < nl; i++)
        if (place(i, &x, &y))
            item(i);
    list_rest();
}
static void tree_paint(void)
{
    int r;
    for (r = 0; r * ROW < foot_y - body_y; r++)
        tree_row(r);
}
static int drive_x(int i) { return 6 + i * 46; }
static void drives_paint(void)
{
    static const uint8_t pic[4][24] = {
        { 0x7F,0xFC, 0x7F,0xFC, 0x70,0x1C, 0x70,0x1C, 0x7F,0xFC, 0x7F,0xFC, 0x78,0x3C,
          0x7B,0x3C, 0x7B,0x3C, 0x78,0x3C, 0x3F,0xFC, 0,0 },               /* Diskette */
        { 0,0, 0,0, 0xFF,0xFE, 0x80,0x02, 0xBF,0xE2, 0x80,0x02, 0x80,0x1A, 0x80,0x02,
          0xFF,0xFE, 0,0, 0,0, 0,0 },                                      /* Platte */
        { 0x0F,0xC0, 0x30,0x30, 0x40,0x08, 0x40,0x08, 0x83,0x04, 0x84,0x84, 0x84,0x84,
          0x83,0x04, 0x40,0x08, 0x40,0x08, 0x30,0x30, 0x0F,0xC0 },         /* CD */
        { 0xFF,0xFE, 0x80,0x02, 0xBF,0xE2, 0x80,0x1A, 0xFF,0xFE, 0x01,0x00, 0x01,0x00,
          0x01,0x00, 0xFF,0xFE, 0xFF,0xFE, 0,0, 0,0 },                     /* Netz */
    };
    int i;
    dsp_fill(ME, 0, UI_BAR, (unsigned)me.w, BAR - 1, UC_FACE);
    dsp_fill(ME, 0, UI_BAR + BAR - 1, (unsigned)me.w, 1, UC_BLACK);
    for (i = 0; i < nd; i++) {
        int x = drive_x(i), on = upper(drive[i].c) == upper(*dir);
        char s[3] = " ";
        s[0] = drive[i].c;
        dsp_mono(ME, x + 4, UI_BAR + 7, 16, 12, pic[drive[i].kind], 2, UC_BLACK, DC_NONE);
        dsp_label(ME, x + 25, UI_BAR + 5, s, UC_BLACK, DC_NONE, on ? DF_BOLD : DF_UI);
        if (on)
            ui_edge(ME, x, UI_BAR + 2, 42, BAR - 6, UC_BLACK);
    }
}
static void foot_paint(void)
{
    int half = me.w / 2;
    dsp_fill(ME, 0, foot_y, (unsigned)me.w, FOOT, UC_FACE);
    dsp_fill(ME, 0, foot_y, (unsigned)me.w, 1, UC_BLACK);
    ui_box(ME, 3, foot_y + 2, half - 5, FOOT - 3, 1);
    ui_box(ME, half + 1, foot_y + 2, me.w - half - 4, FOOT - 3, 1);
    dsp_fill(ME, 5, foot_y + 4, (unsigned)(half - 9), FOOT - 7, UC_FACE);
    dsp_fill(ME, half + 3, foot_y + 4, (unsigned)(me.w - half - 8), FOOT - 7, UC_FACE);
    dsp_label(ME, 8, foot_y + 4, foot_l, UC_BLACK, DC_NONE, DF_UI);
    dsp_label(ME, half + 6, foot_y + 4, foot_r, UC_BLACK, DC_NONE, DF_UI);
}
static void foot_part(int part, const char *s)  /* nur, wenn es sich aendert */
{
    char *d = part ? foot_r : foot_l;
    int half = me.w / 2;
    if (!compare(d, s))
        return;
    ui_copy(d, s, sizeof foot_l);
    dsp_fill(ME, part ? half + 3 : 5, foot_y + 4, (unsigned)(part ? me.w - half - 8 : half - 9),
             FOOT - 7, UC_FACE);
    dsp_label(ME, part ? half + 6 : 8, foot_y + 4, d, UC_BLACK, DC_NONE, DF_UI);
}
static void size_text(char *d, unsigned long kb, unsigned max)
{
    if (kb >= 10240) {
        add_number(d, kb / 1024, max);
        ui_add(d, " MB", max);
    } else {
        add_number(d, kb, max);
        ui_add(d, " KB", max);
    }
}
static void foot_counts(void)
{
    char t[80] = "";
    if (nsel) {
        add_number(t, (unsigned)nsel, sizeof t);
        ui_add(t, nsel == 1 ? " Eintrag gew\x84hlt (" : " Eintr\x84ge gew\x84hlt (", sizeof t);
        size_text(t, skb, sizeof t);
    } else {
        add_number(t, (unsigned)(nl - up), sizeof t);
        ui_add(t, nl - up == 1 ? " Eintrag (" : " Eintr\x84ge (", sizeof t);
        size_text(t, tkb, sizeof t);
    }
    ui_add(t, ")", sizeof t);
    foot_part(1, t);
}
static void foot_space(void)
{
    unsigned long f[2];
    struct fapi_fsinfo fi;
    unsigned d = (unsigned)(upper(*dir) - 'A');
    char t[80] = "";
    t[0] = *dir;
    ui_copy(t + 1, ": ", sizeof t - 1);
    if (!DosFreeSpaceKB(d, f)) {
        size_text(t, f[1], sizeof t);
        ui_add(t, " frei", sizeof t);
        if (!DosQFSInfo(d, &fi)) {
            ui_add(t, " von ", sizeof t);
            size_text(t, fi.bsize == 2048 ? fi.sectors * 2 : fi.sectors / 2, sizeof t);
        }
    }
    foot_part(0, t);
}
static void paint(struct ui_win *u, int x, int y, int w, int h)
{
    (void)u;
    if (y < UI_BAR + BAR)
        drives_paint();
    if (y + h > foot_y)
        foot_paint();
    if (y + h <= body_y || y >= foot_y)
        return;
    if (x < split) {
        tree_paint();
        ui_scroll_paint(ME, &ts);
    }
    if (x < split + 4 && x + w > split) {
        dsp_fill(ME, split, body_y, 4, (unsigned)(foot_y - body_y), UC_FACE);
        dsp_fill(ME, split, body_y, 1, (unsigned)(foot_y - body_y), UC_BLACK);
        dsp_fill(ME, split + 3, body_y, 1, (unsigned)(foot_y - body_y), UC_BLACK);
    }
    if (x + w > lx) {
        list_paint();
        ui_scroll_paint(ME, &ls);
    }
}
static void body(void) { paint(&me, 0, body_y, me.w, foot_y - body_y); }
static void list_all(void)
{
    list_paint();
    ui_scroll_paint(ME, &ls);
}
static void tree_all(void)
{
    layout();
    tree_paint();
    ui_scroll_paint(ME, &ts);
}
static void list_seen(void)             /* die Marke ins Bild holen */
{
    int r = rows(), at = details ? cur : cur / r, page = details ? r : cols(), was = ls.pos;
    if (at < ls.pos)
        ls.pos = at;
    if (at >= ls.pos + page)
        ls.pos = at - page + 1;
    if (ls.pos != was)
        list_all();
}
static void tree_seen(void)
{
    int was = ts.pos;
    if (tsel < ts.pos)
        ts.pos = tsel;
    if (tsel >= ts.pos + ts.page)
        ts.pos = tsel - ts.page + 1;
    if (ts.pos != was)
        tree_all();
}

/* --- Wege ------------------------------------------------------------------------ */

static void menus(void);
static void titled(void)
{
    char t[FAPI_PATHLEN + 40];
    struct fapi_label l;
    ui_copy(t, TITLE, sizeof t);
    ui_add(t, " - ", sizeof t);
    ui_add(t, dir, sizeof t);
    if (!DosLabel((unsigned)(upper(*dir) - 'A'), &l, 0) && l.label[0]) {
        ui_add(t, " [", sizeof t);
        ui_add(t, l.label, sizeof t);
        ui_add(t, "]", sizeof t);
    }
    dsp_title(ME, t);
}
/* p oder das letzte davon, das es noch gibt. again: alles neu lesen */
static void go(const char *p, const char *mark_it, int again)
{
    char want[FAPI_PATHLEN + 4], old[4];
    int other = !nt || upper(*p) != upper(*dir), i, k;
    static struct buffer was;
    unsigned at;
    ui_copy(want, p, sizeof want);
    ui_copy(old, dir, 2);
    if (again && !other) {              /* aufgeklappt bleibt aufgeklappt */
        char d[FAPI_PATHLEN];
        was.n = 0;
        for (i = 0; i < nt; i++)
            if (T[i].open) {
                path_of(i, d);
                keep(&was, d, &at);
            }
        root(*want);
        open_node(0);
        for (at = 0; at < was.n; at += ui_len(was.b + at) + 1) {
            if (!is_dir(was.b + at))
                continue;
            i = reveal(was.b + at);
            path_of(i, d);
            if (!compare(d, was.b + at))
                open_node(i);
        }
    } else if (other) {
        root((char)upper(*want));
        ts.pos = 0;
        open_node(0);
    }
    tsel = 0;
    k = reveal(want);
    tsel = k;
    path_of(tsel, dir);
    read_list(mark_it);
    if (upper(*old) != upper(*dir))
        drives_paint();
    layout();
    tree_seen();
    list_seen();
    body();
    titled();
    foot_counts();
    foot_space();
    menus();
}
static void refresh(const char *mark_it) { go(dir, mark_it, 1); }
static void drives(void)
{
    struct fapi_fsinfo f;
    unsigned i;
    nd = 0;
    for (i = 0; i < 26; i++)
        if (!DosQFSInfo(i, &f)) {
            drive[nd].c = (char)('A' + i);
            drive[nd++].kind = f.bsize == 2048 ? 2 : f.flags & FSI_REMOTE ? 3 :
                               f.flags & FSI_REMOVABLE ? 0 : 1;
        }
}
static void to_drive(char c)
{
    char p[4] = "C:\\";
    p[0] = c;
    if (!is_dir(p)) {
        struct fapi_dirent e;
        complain("Das Laufwerk l\x84\xE1t sich nicht lesen: ", p, DosFindEntry(&e, 0, p));
        return;
    }
    go(p, 0, 0);
}
static void focus(int p)
{
    if (pane == p)
        return;
    pane = (uint8_t)p;
    if (tsel >= ts.pos)
        tree_row(tsel - ts.pos);
    list_paint();
    menus();
}
static void tree_to(int i)              /* Marke im Baum, rechts folgt spaeter */
{
    int was = tsel;
    i = i < 0 ? 0 : i >= nt ? nt - 1 : i;
    if (i == was)
        return;
    tsel = i;
    if (was >= ts.pos)
        tree_row(was - ts.pos);
    tree_seen();
    tree_row(tsel - ts.pos);
    path_of(tsel, dir);
    late = 1;
}
static void catch_up(void)              /* rechts lesen, wenn keine Taste wartet */
{
    if (!late)
        return;
    read_list(0);
    list_all();
    titled();
    foot_counts();
    menus();
}
static void toggle(int i, int want)
{
    unsigned r = 0;
    if (want == T[i].open)
        return;
    if (want)
        r = open_node(i);
    else {
        int inside = tsel > i && tsel < below(i);
        close_node(i);
        if (inside) {
            path_of(tsel, dir);
            late = 1;
        }
    }
    tree_all();
    if (r)
        complain("Das l\x84\xE1t sich nicht lesen: ", tname(i), r);
}
static void open_all(int i)             /* den ganzen Zweig */
{
    int k;
    for (k = i; k < below(i) && nt < 2000; k++)
        open_node(k);
    tree_all();
}
static void cursor(int i, int keep_sel, int range)
{
    int was = cur, k;
    i = i < 0 ? 0 : i >= nl ? nl - 1 : i;
    if (i < 0)
        return;
    cur = i;
    if (range || !keep_sel) {
        int a = range ? anchor : cur, b = cur;
        if (a > b) {
            k = a;
            a = b;
            b = k;
        }
        for (k = up; k < nl; k++) {
            int on = k >= a && k <= b;
            if (L[k].sel != on) {
                L[k].sel = (uint8_t)on;
                if (k != cur && k != was)
                    item(k);
            }
        }
        if (!range)
            anchor = cur;
    }
    if (was != cur)
        item(was);
    list_seen();
    item(cur);
    count();
    foot_counts();
    menus();
}
static void flip(int i)
{
    if (i < up || i >= nl)
        return;
    L[i].sel = !L[i].sel;
    anchor = i;
    cursor(i, 1, 0);
}
static void select_all(int on)
{
    int i;
    for (i = up; i < nl; i++)
        L[i].sel = (uint8_t)on;
    count();
    list_paint();
    foot_counts();
    menus();
}
static void open_entry(void)
{
    char p[FAPI_PATHLEN], c[FAPI_PATHLEN + 20];
    if (cur < 0 || cur >= nl)
        return;
    if (up && !cur) {
        char was[256];
        ui_copy(was, base(dir), sizeof was);
        parent(p, dir);
        go(p, was, 0);
        return;
    }
    join(p, dir, lname(cur));
    if (L[cur].attr & 0x10) {
        go(p, 0, 0);
        return;
    }
    ui_copy(c, ends(p, ".EXE") || ends(p, ".CMD") ? "\"" : "NOTEPAD.EXE \"", sizeof c);
    ui_add(c, p, sizeof c);
    ui_add(c, "\"", sizeof c);
    run_start(&me, TITLE, lname(cur), c, dir, 0);
}

/* --- Kopieren, Verschieben, Loeschen ---------------------------------------------- */

static struct {
    const char *title;
    uint8_t move, stop, over_all, ro_all, shown;
    unsigned start, last;               /* DosQTicks */
    char what[FAPI_PATHLEN];
    int failed;
} op;
static struct ui_win pw;
static char xfer[32768];

static void pw_text(void)
{
    char t[128];
    ui_fit(t, op.what, 330, DF_UI);
    dsp_fill(PW, 12, 14, 340, DF_UI_H, UC_FACE);
    dsp_label(PW, 12, 14, t, UC_BLACK, DC_NONE, DF_UI);
}
static void pw_paint(struct ui_win *u, int x, int y, int w, int h)
{
    static const char *const s = "Abbrechen";
    (void)u, (void)x, (void)y, (void)w, (void)h;
    pw_text();
    ui_edge(PW, 137, 40, 90, 26, UC_BLACK);
    ui_box(PW, 138, 41, 88, 24, 0);
    dsp_label(PW, 182 - dsp_width(s, DF_BOLD) / 2, 46, s, UC_BLACK, DC_NONE, DF_BOLD);
}
static void pw_event(struct ui_win *u, struct de *e)
{
    (void)u;
    if (e->type == DE_CLOSE ||
        (e->type == DE_KEY && UI_DOWN(e) && (UI_CODE(e) == UK_ESC || UI_CODE(e) == UK_ENTER ||
                                             UI_CHAR(e) == 27 || UI_CHAR(e) == 13)) ||
        (e->type == DE_MOUSE && e->h & 1 && e->x >= 137 && e->x < 227 && e->y >= 40 && e->y < 66))
        op.stop = 1;
}
static void begin(const char *title, int move)
{
    memset(&op, 0, sizeof op);
    op.title = title;
    op.move = (uint8_t)move;
    op.start = op.last = DosQTicks();
}
static struct ui_win *owner(void) { return op.shown ? &pw : &me; }
static void step(const char *what)      /* zwischendurch: zeigen, Abbrechen fragen */
{
    struct de e;
    unsigned t = DosQTicks();
    if (what)
        ui_copy(op.what, what, sizeof op.what);
    if (!op.shown) {                    /* erst, wenn es dauert */
        if (t - op.start < 9)
            return;
        op.shown = 1;
        pw = (struct ui_win){ .id = PW, .w = 364, .h = 76, .paint = pw_paint,
                              .event = pw_event };
        ui_open(&pw, UC_FACE, DW_MODAL, op.title, 0, 0, &me);
    } else if (t - op.last < 3)
        return;
    else
        pw_text();
    op.last = t;
    while (ui_next(&e, 0))
        ui_dispatch(&e);
}
static void finish(void)
{
    if (op.shown)
        ui_close(&pw);
    op.shown = 0;
}
enum { A_YES = 10, A_ALL, A_NO };
static int ask(const char *title, const char *text, const char *name)  /* A_* */
{
    static char t[FAPI_PATHLEN + 80];
    static struct ui_ctl c[] = {
        { .type = UT_LABEL, .x = 16, .y = 14, .w = 396, .h = 62, .text = t },
        { .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END, .id = A_YES, .x = 16, .y = 84,
          .w = 90, .h = 26, .text = "&Ja" },
        { .type = UT_BUTTON, .flags = UF_END, .id = A_ALL, .x = 118, .y = 84, .w = 90, .h = 26,
          .text = "Ja, &alle" },
        { .type = UT_BUTTON, .flags = UF_END, .id = A_NO, .x = 220, .y = 84, .w = 90, .h = 26,
          .text = "&Nein" },
        { .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL, .x = 322, .y = 84, .w = 90,
          .h = 26, .text = "Abbrechen" },
    };
    char n[128];
    int r;
    ui_fit(n, name, 390, DF_UI);
    ui_copy(t, text, sizeof t);
    ui_add(t, "\n", sizeof t);
    ui_add(t, n, sizeof t);
    r = ui_dialog(owner(), title, 428, 122, c, sizeof c / sizeof *c, 0);
    if (r != A_YES && r != A_ALL && r != A_NO)
        op.stop = 1;
    op.start = DosQTicks();
    return r;
}
/* meldet; 0 = es geht mit dem naechsten weiter */
static int failed(const char *what, const char *name, unsigned r)
{
    char t[FAPI_PATHLEN + 160];
    op.failed++;
    ui_copy(t, what, sizeof t);
    ui_add(t, "\n", sizeof t);
    ui_add(t, name, sizeof t);
    ui_add(t, "\n(", sizeof t);
    ui_add(t, reason(r), sizeof t);
    ui_add(t, ")\n\nMit dem Rest weitermachen?", sizeof t);
    if (ui_message(owner(), TITLE, t, UM_YESNO) != UI_YES)
        op.stop = 1;
    op.start = DosQTicks();
    return 0;
}
/* 1 = weg, 0 = noch da */
static int erase(const char *p, unsigned attr)
{
    unsigned r;
    if (attr & 5 && !op.ro_all) {
        int a = ask("L\x94schen", "Diese Datei ist gesch\x81tzt. Trotzdem l\x94schen?", p);
        if (a == A_ALL)
            op.ro_all = 1;
        else if (a != A_YES)
            return 0;
    }
    if (attr & 7) {
        struct fapi_finfo f = { .mask = 1, .attr = 0 };
        DosSetFInfo(p, &f);
    }
    r = DosDelete(p);
    if (r) {
        if (attr & 7) {
            struct fapi_finfo f = { .mask = 1, .attr = (unsigned short)(attr & 0x27) };
            DosSetFInfo(p, &f);
        }
        return failed("Das l\x84\xE1t sich nicht l\x94schen:", p, r);
    }
    return 1;
}
static int erase_dir(const char *p, unsigned attr)
{
    struct fapi_dirent e;
    char n[FAPI_PATHLEN];
    unsigned k = 0, r, left = 0;
    while (!op.stop && !(r = DosFindEntry(&e, k, p))) {
        if (e.attr & 8 || dots(e.name)) {
            k++;
            continue;
        }
        join(n, p, e.name);
        step(n);
        if (op.stop)
            return 0;
        if (e.attr & 0x10 ? erase_dir(n, e.attr) : erase(n, e.attr))
            continue;
        k++;
        left = 1;
    }
    if (left || op.stop)
        return 0;
    if (r != FAPI_ERR_NOMORE)
        return failed("Das l\x84\xE1t sich nicht lesen:", p, r);
    if (attr & 7) {
        struct fapi_finfo f = { .mask = 1, .attr = 0 };
        DosSetFInfo(p, &f);
    }
    r = DosRmDir(p);
    return r ? failed("Das l\x84\xE1t sich nicht l\x94schen:", p, r) : 1;
}
/* 1 = ist jetzt am Ziel */
static int copy(const char *from, const char *to, const struct fapi_dirent *e)
{
    char tmp[FAPI_PATHLEN], up_dir[FAPI_PATHLEN];
    const char *out = to;
    struct fapi_finfo f = { .mask = 3, .attr = (unsigned short)(e->attr & 0x27),
                            .date = e->date, .time = e->time };
    unsigned a, b, n = 0, k, r = 0, x;
    if (is_dir(to))
        return failed("Dort gibt es ein Verzeichnis mit diesem Namen:", to, FAPI_ERR_EXIST);
    if (exists(to)) {
        if (!op.over_all) {
            x = (unsigned)ask(op.title,
                              "Diese Datei gibt es dort schon. Ersetzen?", to);
            if (x == A_ALL)
                op.over_all = 1;
            else if (x != A_YES)
                return 0;
        }
        parent(up_dir, to);
        join(tmp, up_dir, "$WINFILE.TMP");
        out = tmp;
    }
    a = DosOpen(from);
    if (FAPI_FAILED(a))
        return failed("Das l\x84\xE1t sich nicht lesen:", from, a);
    b = DosCreate(out);
    if (FAPI_FAILED(b)) {
        DosClose(a);
        return failed("Das l\x84\xE1t sich nicht anlegen:", to, b);
    }
    while (!op.stop && (n = DosRead(a, xfer, sizeof xfer)) != 0 && !FAPI_FAILED(n)) {
        k = DosWrite(b, xfer, n);
        if (k != n) {
            r = FAPI_FAILED(k) ? k : FAPI_ERR_FULL;
            break;
        }
        step(0);
    }
    DosClose(a);
    k = DosClose(b);
    if (!r && FAPI_FAILED(n))
        r = n;
    if (!r)
        r = k;
    if (r || op.stop) {
        DosDelete(out);
        return r ? failed("Das l\x84\xE1t sich nicht kopieren:", from, r) : 0;
    }
    if (out == tmp) {                   /* erst jetzt faellt die alte weg */
        struct fapi_finfo z = { .mask = 1, .attr = 0 };
        DosSetFInfo(to, &z);
        r = DosDelete(to);
        if (!r)
            r = DosMove(tmp, to);
        if (r) {
            DosDelete(tmp);
            return failed("Das l\x84\xE1t sich nicht ersetzen:", to, r);
        }
    }
    if (!f.date)
        f.mask = 1;
    DosSetFInfo(to, &f);
    return 1;
}
/* Datei oder Baum. 1 = die Quelle ist weg (nur beim Verschieben) */
static int transfer(const char *from, const char *to, const struct fapi_dirent *e)
{
    struct fapi_dirent c;
    char a[FAPI_PATHLEN], b[FAPI_PATHLEN];
    unsigned k = 0, r;
    step(from);
    if (op.stop)
        return 0;
    if (!compare(from, to)) {
        if (from[0] == '?')
            return failed("Der Pfad ist zu lang:", e->name, FAPI_ERR_ARG);
        return failed("Quelle und Ziel sind dasselbe:", from, FAPI_ERR_EXIST);
    }
    if (e->attr & 0x10 && within(to, from))
        return failed("Das Ziel liegt im Verzeichnis selbst:", to, FAPI_ERR_ARG);
    if (op.move && upper(*from) == upper(*to) && !exists(to) && !is_dir(to)) {
        r = DosMove(from, to);
        return r ? failed("Das l\x84\xE1t sich nicht verschieben:", from, r) : 1;
    }
    if (!(e->attr & 0x10)) {
        if (!copy(from, to, e) || !op.move)
            return 0;
        op.ro_all = 1;                  /* die Kopie steht: nicht mehr fragen */
        return erase(from, e->attr);
    }
    if (!is_dir(to) && (r = DosMkDir(to)) != 0)
        return failed("Das Verzeichnis l\x84\xE1t sich nicht anlegen:", to, r);
    while (!op.stop && !(r = DosFindEntry(&c, k, from))) {
        if (!(c.attr & 8) && !dots(c.name)) {
            join(a, from, c.name);
            join(b, to, c.name);
            if (transfer(a, b, &c))
                continue;               /* die naechste rueckt nach */
        }
        k++;
    }
    if (op.stop)
        return 0;
    if (r != FAPI_ERR_NOMORE)
        return failed("Das l\x84\xE1t sich nicht lesen:", from, r);
    if (!op.move)
        return 0;
    if (e->attr & 7) {
        struct fapi_finfo f = { .mask = 1, .attr = 0 };
        DosSetFInfo(from, &f);
    }
    return !DosRmDir(from);             /* bleibt, wenn etwas uebersprungen wurde */
}

/* Womit ein Befehl arbeitet: im Baum das Verzeichnis, rechts die Auswahl */
static int targets(void) { return pane == P_TREE ? tsel != 0 : nsel; }
static int target(int *at, char *p, struct fapi_dirent *e)      /* 0 = keins mehr */
{
    memset(e, 0, sizeof *e);
    if (pane == P_TREE) {
        if ((*at)++)
            return 0;
        ui_copy(p, dir, FAPI_PATHLEN);
        ui_copy(e->name, base(dir), sizeof e->name);
        e->attr = 0x10;
        return 1;
    }
    for (; *at < nl; ++*at)
        if (*at >= up && L[*at].sel) {
            const struct ent *l = &L[(*at)++];
            ui_copy(e->name, lnames.b + l->name, sizeof e->name);
            e->attr = l->attr;
            e->size = l->size;
            e->date = l->date;
            e->time = l->time;
            join(p, dir, e->name);
            return 1;
        }
    return 0;
}
/* ganzer Pfad ohne "." und ".." */
static void full(char *d, const char *s)
{
    char t[FAPI_PATHLEN], n[256];
    unsigned i, j;
    if (s[0] && s[1] == ':')
        ui_copy(t, s, sizeof t);
    else if (*s == '\\') {
        ui_copy(t, dir, 3);
        ui_add(t, s, sizeof t);
    } else
        join(t, dir, s);
    ui_copy(d, "C:\\", 4);
    d[0] = (char)upper(t[0]);
    for (i = t[1] == ':' ? 2 : 0; t[i]; ) {
        while (t[i] == '\\')
            i++;
        for (j = 0; t[i] && t[i] != '\\'; i++)
            if (j + 1 < sizeof n)
                n[j++] = t[i];
        n[j] = 0;
        if (n[0] == '.' && n[1] == '.' && !n[2]) {
            char q[FAPI_PATHLEN];
            parent(q, d);
            ui_copy(d, q, FAPI_PATHLEN);
        } else if (j && !dots(n))
            join(d, d, n);
    }
}
static void run_op(const char *to, int move)    /* to: aus full() */
{
    struct fapi_dirent e;
    char p[FAPI_PATHLEN], d[FAPI_PATHLEN], mark_it[256] = "", at_dir[FAPI_PATHLEN + 4];
    int at = 0, into = is_dir(to), n = targets();
    if (!into && n > 1) {
        complain("Das Verzeichnis gibt es nicht: ", to, 0);
        return;
    }
    ui_copy(at_dir, dir, sizeof at_dir);
    begin(move ? "Verschieben" : "Kopieren", move);
    while (!op.stop && target(&at, p, &e)) {
        if (into)
            join(d, to, e.name);
        else
            ui_copy(d, to, sizeof d);
        if (!transfer(p, d, &e) && !*mark_it)
            ui_copy(mark_it, e.name, sizeof mark_it);
        else if (pane == P_TREE && move)        /* mitgehen */
            ui_copy(at_dir, d, sizeof at_dir);
    }
    finish();
    go(at_dir, *mark_it && !(pane == P_TREE) ? mark_it : 0, 1);
}

/* --- Dialoge ------------------------------------------------------------------- */

static char f_from[200], f_to[FAPI_PATHLEN];
#define BUTTONS(px) \
    { .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END, .id = UI_OK, .x = px, .y = 12, .w = 90, \
      .h = 26, .text = "OK" }, \
    { .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL, .x = px, .y = 44, .w = 90, .h = 26, \
      .text = "Abbrechen" }
static int two_lines(const char *title, const char *a, const char *b)   /* f_from, f_to */
{
    static struct ui_ctl c[] = {
        { .type = UT_LABEL, .x = 14, .y = 14, .w = 330, .h = 16 },
        { .type = UT_LABEL, .x = 14, .y = 38, .w = 330, .h = 16 },
        { .type = UT_EDIT, .id = 10, .x = 14, .y = 56, .w = 330, .h = 23, .text = f_to,
          .n = sizeof f_to },
        BUTTONS(360),
    };
    char l[200];
    ui_copy(l, a, sizeof l);
    ui_fit(l + ui_len(l), f_from, 320 - dsp_width(a, DF_BOLD), look->bold ? DF_BOLD : DF_UI);
    c[0].text = l;
    c[1].text = (char *)b;
    c[2].all = 1;
    return ui_dialog(&me, title, 464, 94, c, sizeof c / sizeof *c, 0) == UI_OK && *f_to;
}
static void sources(void)               /* f_from: was gewaehlt ist */
{
    struct fapi_dirent e;
    char p[FAPI_PATHLEN];
    int at = 0;
    *f_from = 0;
    if (targets() > 1) {
        add_number(f_from, (unsigned)targets(), sizeof f_from);
        ui_add(f_from, " Eintr\x84ge", sizeof f_from);
    } else if (target(&at, p, &e))
        ui_copy(f_from, e.name, sizeof f_from);
}
static void d_copy(int move)
{
    char to[FAPI_PATHLEN];
    if (!targets())
        return;
    sources();
    ui_copy(f_to, dir, sizeof f_to);
    if (pane == P_TREE)
        parent(f_to, dir);
    if (two_lines(move ? "Verschieben" : "Kopieren", "Von: ", "&Nach:")) {
        full(to, f_to);
        run_op(to, move);
    }
}
static void d_delete(void)
{
    struct fapi_dirent e;
    char p[FAPI_PATHLEN], t[FAPI_PATHLEN + 120], at_dir[FAPI_PATHLEN + 4];
    int at = 0, dirs = 0, n = targets(), next = cur;
    if (!n)
        return;
    sources();
    while (target(&at, p, &e))
        dirs += e.attr & 0x10 ? 1 : 0;
    ui_copy(t, n == 1 && dirs ? "Das Verzeichnis mit allem, was darin ist, l\x94schen?\n" :
            n == 1 ? "Diese Datei l\x94schen?\n" : "Diese Auswahl l\x94schen?\n", sizeof t);
    ui_add(t, f_from, sizeof t);
    if (n > 1 && dirs) {
        ui_add(t, "\n\nVerzeichnisse sind dabei: ", sizeof t);
        add_number(t, (unsigned)dirs, sizeof t);
        ui_add(t, ". Ihr ganzer Inhalt geht mit.", sizeof t);
    }
    if (ui_message(&me, "L\x94schen", t, UM_YESNO) != UI_YES)
        return;
    ui_copy(at_dir, dir, sizeof at_dir);
    begin("L\x94schen", 0);
    for (at = 0; !op.stop && target(&at, p, &e); ) {
        step(p);
        if ((e.attr & 0x10 ? erase_dir(p, e.attr) : erase(p, e.attr)) && pane == P_TREE)
            parent(at_dir, p);
    }
    finish();
    go(at_dir, 0, 1);
    if (pane == P_LIST && next < nl)
        cursor(next, 0, 0);
    else if (pane == P_LIST && nl)
        cursor(nl - 1, 0, 0);
}
static int bad_name(const char *s)
{
    for (; *s; s++)
        if (*s == '\\' || *s == ':' || *s == '/' || *s == '*' || *s == '?')
            return 1;
    return 0;
}
static void d_rename(void)
{
    struct fapi_dirent e;
    char p[FAPI_PATHLEN], up_dir[FAPI_PATHLEN], to[FAPI_PATHLEN];
    int at = 0;
    unsigned r;
    if (targets() != 1 || !target(&at, p, &e))
        return;
    sources();
    ui_copy(f_to, e.name, sizeof f_to);
    if (!two_lines("Umbenennen", "Von: ", "&Neuer Name:"))
        return;
    parent(up_dir, p);
    join(to, up_dir, f_to);
    r = bad_name(f_to) ? FAPI_ERR_ARG : DosMove(p, to);
    if (r) {
        complain("Das l\x84\xE1t sich nicht umbenennen: ", e.name, r);
        return;
    }
    if (pane == P_TREE)
        go(to, 0, 1);
    else
        refresh(f_to);
}
static void d_mkdir(void)
{
    char to[FAPI_PATHLEN];
    unsigned r;
    ui_copy(f_from, dir, sizeof f_from);
    *f_to = 0;
    if (!two_lines("Verzeichnis erstellen", "In: ", "&Name:"))
        return;
    full(to, f_to);
    r = DosMkDir(to);
    if (r)
        complain("Das l\x84\xE1t sich nicht anlegen: ", to, r);
    else
        refresh(base(to));
}
static void d_run(void)
{
    static struct ui_ctl c[] = {
        { .type = UT_LABEL, .x = 14, .y = 14, .w = 330, .h = 16, .text = "&Befehlszeile:" },
        { .type = UT_EDIT, .id = 10, .x = 14, .y = 32, .w = 330, .h = 23, .text = f_to,
          .n = sizeof f_to },
        BUTTONS(360),
    };
    char w[128];
    *f_to = 0;
    if (pane == P_LIST && nsel == 1 && L[cur].sel)
        ui_copy(f_to, lname(cur), sizeof f_to);
    c[1].all = 1;
    if (ui_dialog(&me, "Ausf\x81hren", 464, 84, c, sizeof c / sizeof *c, 0) == UI_OK && *f_to) {
        run_word(f_to, w, sizeof w);
        run_start(&me, TITLE, base(w), f_to, dir, 0);
    }
}
static void d_info(void)                /* Eigenschaften */
{
    static char t[4][100];
    static struct ui_ctl c[] = {
        { .type = UT_LABEL, .x = 14, .y = 14, .w = 300, .h = 16, .text = t[0] },
        { .type = UT_LABEL, .x = 14, .y = 34, .w = 300, .h = 16, .text = t[1] },
        { .type = UT_LABEL, .x = 14, .y = 54, .w = 300, .h = 16, .text = t[2] },
        { .type = UT_LABEL, .x = 14, .y = 74, .w = 300, .h = 16, .text = t[3] },
        { .type = UT_GROUP, .x = 14, .y = 98, .w = 300, .h = 66, .text = "Attribute" },
        { .type = UT_CHECK, .id = 10, .x = 26, .y = 118, .w = 134, .h = 16,
          .text = "&Schreibgesch\x81tzt" },
        { .type = UT_CHECK, .id = 11, .x = 170, .y = 118, .w = 130, .h = 16, .text = "&Archiv" },
        { .type = UT_CHECK, .id = 12, .x = 26, .y = 140, .w = 134, .h = 16, .text = "&Versteckt" },
        { .type = UT_CHECK, .id = 13, .x = 170, .y = 140, .w = 130, .h = 16, .text = "S&ystem" },
        BUTTONS(330),
    };
    static const uint8_t bit[4] = { 1, 0x20, 2, 4 };
    struct fapi_dirent e;
    char p[FAPI_PATHLEN], d[24];
    int at = 0, i;
    struct fapi_finfo f = { .mask = 1 };
    unsigned r;
    if (pane != P_LIST || nsel != 1 || !target(&at, p, &e))
        return;
    ui_copy(t[0], "Name: ", 100);
    ui_fit(t[0] + 6, e.name, 240, DF_BOLD);
    ui_copy(t[1], "Ort: ", 100);
    ui_fit(t[1] + 5, dir, 240, DF_BOLD);
    *t[2] = *t[3] = 0;
    if (e.attr & 0x10)
        ui_copy(t[2], "Verzeichnis", 100);
    else {
        ui_copy(t[2], "Gr\x94\xE1" "e: ", 100);
        add_number(t[2], e.size, 100);
        ui_add(t[2], " Byte", 100);
    }
    date_text(d, &L[at - 1]);
    if (*d) {
        ui_copy(t[3], "Ge\x84ndert: ", 100);
        ui_add(t[3], d, 100);
    }
    for (i = 0; i < 4; i++)
        c[5 + i].value = (e.attr & bit[i]) != 0;
    if (ui_dialog(&me, "Eigenschaften", 434, 178, c, sizeof c / sizeof *c, 0) != UI_OK)
        return;
    for (i = 0; i < 4; i++)
        f.attr |= c[5 + i].value ? bit[i] : 0;
    if (f.attr == (e.attr & 0x27))
        return;
    r = DosSetFInfo(p, &f);
    if (r)
        complain("Die Attribute lassen sich nicht \x84ndern: ", e.name, r);
    else
        refresh(e.name);
}

/* --- Einstellungen ------------------------------------------------------------------ */

static void load_ini(void)              /* vier Zahlen hinter "Ansicht=" */
{
    static char b[256];
    unsigned h = DosOpen(INI), n, i, v[4] = { 0, 0, 0, 200 }, k = 0;
    if (FAPI_FAILED(h))
        return;
    n = DosRead(h, b, sizeof b - 1);
    DosClose(h);
    n = FAPI_FAILED(n) ? 0 : n;
    for (i = 0; i + 8 < n && !(b[i] == 'A' && b[i + 7] == '='); i++)
        ;
    for (i += 8; i < n && k < 4; k++) {
        for (v[k] = 0; i < n && b[i] >= '0' && b[i] <= '9'; i++)
            v[k] = v[k] * 10 + (unsigned)(b[i] - '0');
        while (i < n && b[i] == ' ')
            i++;
    }
    details = v[0] == 1;
    sort = (uint8_t)(v[1] > S_DATE ? 0 : v[1]);
    hidden = v[2] == 1;
    split = v[3] < 60 || v[3] > 1000 ? 200 : (int)v[3];
}
static void save_ini(void)
{
    char t[128] = "; Datei-Manager: Angaben, Sortierung, Verstecktes, Teiler\r\n[WINFILE]\r\n"
                  "Ansicht=";
    unsigned v[4] = { details, sort, hidden, (unsigned)split }, h, i;
    if (!changed)
        return;
    for (i = 0; i < 4; i++) {
        char n[16], *s = n, *d = n;
        number(n, v[i]);
        do                              /* ohne Punkte */
            if (*s != '.')
                *d++ = *s;
        while (*s++);
        ui_add(t, n, sizeof t);
        ui_add(t, i < 3 ? " " : "\r\n", sizeof t);
    }
    h = DosCreate(INI);                 /* CD, Schreibschutz: dann eben nicht */
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, t, ui_len(t));
    DosClose(h);
}

/* --- Menue ------------------------------------------------------------------------- */

enum { M_OPEN = 1, M_MOVE, M_COPY, M_DEL, M_REN, M_INFO, M_RUN, M_MKDIR, M_ALL, M_NONE, M_NEW,
       M_END, M_EXPAND, M_BRANCH, M_CLOSE, M_NAMES, M_DETAILS, M_HIDDEN, M_REFRESH, M_ABOUT,
       M_SORT };
static struct ui_item file_m[] = {
    { "\x99&ffnen\tEingabe", M_OPEN, 0 }, { "&Verschieben...\tF7", M_MOVE, 0 },
    { "&Kopieren...\tF8", M_COPY, 0 }, { "&L\x94schen...\tEntf", M_DEL, 0 },
    { "&Umbenennen...\tF2", M_REN, 0 }, { "&Eigenschaften...\tAlt+Eingabe", M_INFO, 0 },
    { 0, 0, 0 }, { "&Ausf\x81hren...", M_RUN, 0 },
    { "Verzeichnis e&rstellen...", M_MKDIR, 0 }, { 0, 0, 0 },
    { "Alles &markieren\tStrg+A", M_ALL, 0 }, { "Markierung auf&heben", M_NONE, 0 },
    { 0, 0, 0 }, { "&Neues Fenster", M_NEW, 0 }, { "&Beenden\tAlt+F4", M_END, 0 },
}, tree_m[] = {
    { "&N\x84" "chste Ebene einblenden\t+", M_EXPAND, 0 },
    { "&Zweig einblenden\t*", M_BRANCH, 0 }, { "Zweig &ausblenden\t-", M_CLOSE, 0 },
}, view_m[] = {
    { "&Name", M_NAMES, 0 }, { "&Alle Angaben", M_DETAILS, 0 }, { 0, 0, 0 },
    { "Nach N&amen sortieren", M_SORT + S_NAME, 0 }, { "Nach &Typ sortieren", M_SORT + S_TYPE, 0 },
    { "Nach &Gr\x94\xE1" "e sortieren", M_SORT + S_SIZE, 0 },
    { "Nach &Datum sortieren", M_SORT + S_DATE, 0 }, { 0, 0, 0 },
    { "&Verstecktes und System", M_HIDDEN, 0 }, { "Akt&ualisieren\tF5", M_REFRESH, 0 },
}, help_m[] = {
    { "&Info...", M_ABOUT, 0 },
};
static struct ui_menu menu[] = {
    { "&Datei", file_m, 15 }, { "&Verzeichnisse", tree_m, 3 }, { "&Ansicht", view_m, 10 },
    { "&Hilfe", help_m, 1 },
};
static void menus(void)
{
    int n = targets(), i;
    file_m[0].flags = pane == P_LIST && nl ? 0 : UI_GRAY;
    for (i = 1; i < 4; i++)
        file_m[i].flags = n ? 0 : UI_GRAY;
    file_m[4].flags = n == 1 ? 0 : UI_GRAY;
    file_m[5].flags = n == 1 && pane == P_LIST ? 0 : UI_GRAY;
    view_m[0].flags = details ? 0 : UI_CHECK;
    view_m[1].flags = details ? UI_CHECK : 0;
    for (i = 0; i < 4; i++)
        view_m[3 + i].flags = i == sort ? UI_CHECK : 0;
    view_m[8].flags = hidden ? UI_CHECK : 0;
}
static void command(struct ui_win *u, unsigned id)
{
    char c[FAPI_PATHLEN + 20];
    (void)u;
    catch_up();
    switch (id) {
    case M_OPEN: open_entry(); break;
    case M_MOVE: d_copy(1); break;
    case M_COPY: d_copy(0); break;
    case M_DEL: d_delete(); break;
    case M_REN: d_rename(); break;
    case M_INFO: d_info(); break;
    case M_RUN: d_run(); break;
    case M_MKDIR: d_mkdir(); break;
    case M_ALL: select_all(1); break;
    case M_NONE: select_all(0); break;
    case M_NEW:
        ui_copy(c, "WINFILE.EXE \"", sizeof c);
        ui_add(c, dir, sizeof c);
        ui_add(c, "\"", sizeof c);
        run_start(&me, TITLE, TITLE, c, "", 0);
        break;
    case M_END:
        save_ini();
        DosExit(0);
    case M_EXPAND: toggle(tsel, 1); break;
    case M_BRANCH: open_all(tsel); break;
    case M_CLOSE: toggle(tsel, 0); break;
    case M_REFRESH:
        drives();
        drives_paint();
        refresh(cur >= up && cur < nl ? lname(cur) : 0);
        break;
    case M_ABOUT:
        ui_message(&me, "Info", "Datei-Manager von AT-DOS " ATDOS_VER "\n\nZiehen verschiebt auf "
                   "demselben Laufwerk\nund kopiert auf ein anderes. Mit Strg wird\nimmer kopiert, "
                   "mit Umschalt immer verschoben.", UM_OK);
        break;
    case M_NAMES:
    case M_DETAILS:
        details = id == M_DETAILS;
        changed = 1;
        ls.pos = 0;
        layout();
        list_seen();
        list_all();
        break;
    case M_HIDDEN:
        hidden = !hidden;
        changed = 1;
        refresh(0);
        break;
    default:
        if (id >= M_SORT && id <= M_SORT + S_DATE) {
            sort = (uint8_t)(id - M_SORT);
            changed = 1;
            refresh(cur >= up && cur < nl ? lname(cur) : 0);
        }
    }
    menus();
}

/* --- Tasten und Maus ----------------------------------------------------------------- */

static int parent_row(int i)
{
    int k = i;
    while (k && T[k].depth >= T[i].depth)
        k--;
    return k;
}
static void letter(int c)               /* naechster Name mit diesem Anfang */
{
    int i, n = pane == P_TREE ? nt : nl, at = pane == P_TREE ? tsel : cur;
    for (i = 1; i <= n; i++) {
        int k = (at + i) % n;
        if (upper(*(pane == P_TREE ? tname(k) : lname(k))) == upper((char)c)) {
            if (pane == P_TREE)
                tree_to(k);
            else
                cursor(k, 0, 0);
            return;
        }
    }
}
static void tree_key(int k, int c)
{
    switch (k) {
    case UK_UP: tree_to(tsel - 1); break;
    case UK_DOWN: tree_to(tsel + 1); break;
    case UK_PGUP: tree_to(tsel - ts.page); break;
    case UK_PGDN: tree_to(tsel + ts.page); break;
    case UK_HOME: tree_to(0); break;
    case UK_END: tree_to(nt - 1); break;
    case UK_LEFT:
        if (T[tsel].open && below(tsel) > tsel + 1)
            toggle(tsel, 0);
        else
            tree_to(parent_row(tsel));
        break;
    case UK_RIGHT:
        if (!T[tsel].open)
            toggle(tsel, 1);
        else if (below(tsel) > tsel + 1)
            tree_to(tsel + 1);
        break;
    case UK_ENTER: toggle(tsel, !T[tsel].open); break;
    case UK_BACK: tree_to(parent_row(tsel)); break;
    default:
        if (c == '+')
            toggle(tsel, 1);
        else if (c == '-')
            toggle(tsel, 0);
        else if (c == '*')
            open_all(tsel);
        else if (c > 32)
            letter(c);
    }
}
static void list_key(int k, int c, int shift, int ctrl)
{
    int r = rows(), to = cur;
    switch (k) {
    case UK_UP: to--; break;
    case UK_DOWN: to++; break;
    case UK_LEFT: to -= details ? 1 : r; break;
    case UK_RIGHT: to += details ? 1 : r; break;
    case UK_PGUP: to -= details ? r : r * cols(); break;
    case UK_PGDN: to += details ? r : r * cols(); break;
    case UK_HOME: to = 0; break;
    case UK_END: to = nl - 1; break;
    case UK_ENTER: open_entry(); return;
    case UK_BACK:
        if (up) {
            cur = 0;
            open_entry();
        }
        return;
    default:
        if (c == ' ')
            flip(cur);
        else if (c > 32)
            letter(c);
        return;
    }
    cursor(to, ctrl, shift);
}
static void key(const struct de *e)
{
    int k = UI_CODE(e), c = UI_CHAR(e), ctrl = e->mods & NKM_CTRL && !(e->mods & NKM_ALTGR);
    if (!UI_DOWN(e))
        return;
    if (e->mods & NKM_ALT && !(e->mods & NKM_ALTGR)) {
        if (k == UK_ENTER || c == 13)
            command(&me, M_INFO);
        return;
    }
    if (c == 13)
        k = UK_ENTER;
    if (c == 8)
        k = UK_BACK;
    if (ctrl && c == 1) {
        command(&me, M_ALL);
        return;
    }
    switch (k) {
    case UK_F(2): command(&me, M_REN); return;
    case UK_F(5): command(&me, M_REFRESH); return;
    case UK_F(7): command(&me, M_MOVE); return;
    case UK_F(8): command(&me, M_COPY); return;
    case UK_DEL: command(&me, M_DEL); return;
    case UK_TAB:
        catch_up();
        focus(pane == P_TREE ? P_LIST : P_TREE);
        return;
    }
    if (ctrl && c)
        return;
    if (pane == P_TREE)
        tree_key(k, c);
    else
        list_key(k, c, e->mods & NKM_SHIFT, ctrl);
}

static void tree_moved(void *p)
{
    (void)p;
    tree_paint();
}
static void list_moved(void *p)
{
    (void)p;
    list_paint();
}
static int entry_at(int x, int y)
{
    int i;
    if (x < lx || x >= lx + lw || y < ly || y >= ly + lh)
        return -1;
    if (details)
        i = ls.pos + (y - ly) / ROW;
    else {
        if ((y - ly) / ROW >= rows())
            return -1;
        i = (ls.pos + (x - lx) / colw) * rows() + (y - ly) / ROW;
        if (i < nl && (x - lx) % colw > L[i].w + 30)
            return -1;
    }
    return i < nl ? i : -1;
}
static int node_at(int x, int y)
{
    int i = ts.pos + (y - body_y) / ROW;
    return x >= 0 && x < ts.x && y >= body_y && y < foot_y && i < nt ? i : -1;
}
static int drive_at(int x, int y)
{
    int i = (x - 6) / 46;
    return y >= UI_BAR && y < body_y && x >= 6 && i < nd && (x - 6) % 46 < 42 ? i : -1;
}
static int drop_at(int x, int y, char *p)       /* Ziel unter dem Zeiger */
{
    int i;
    if ((i = drive_at(x, y)) >= 0) {
        ui_copy(p, "C:\\", 4);
        *p = drive[i].c;
        return 1;
    }
    if ((i = node_at(x, y)) >= 0) {
        path_of(i, p);
        return 1;
    }
    i = entry_at(x, y);
    if (i < 0 || !(L[i].attr & 0x10) || L[i].sel)
        return 0;
    if (up && !i)
        parent(p, dir);
    else
        join(p, dir, lname(i));
    return 1;
}
static int drag(struct de *e)           /* bis die Taste oben ist; 0 = nur geklickt */
{
    char p[FAPI_PATHLEN] = "", from[FAPI_PATHLEN], t[FAPI_PATHLEN + 80];
    int x0 = e->x, y0 = e->y, on = 0, move = 0, ok = 0, mods = e->mods;
    ui_copy(from, dir, sizeof from);
    if (pane == P_TREE)
        parent(from, dir);
    while (ui_track(&me, e)) {
        if (!on && e->x - x0 < 5 && x0 - e->x < 5 && e->y - y0 < 5 && y0 - e->y < 5)
            continue;
        on = 1;
        mods = e->mods;
        ok = drop_at(e->x, e->y, p) && compare(p, from);
        move = mods & NKM_CTRL ? 0 : mods & NKM_SHIFT ? 1 : upper(*p) == upper(*dir);
        ui_copy(t, !ok ? "Wohin?" : move ? "Verschieben nach " : "Kopieren nach ", sizeof t);
        if (ok)
            ui_add(t, p, sizeof t);
        foot_part(1, t);
    }
    if (!on)
        return 0;
    foot_counts();
    if (!ok || !targets())
        return 1;
    sources();
    ui_copy(t, f_from, sizeof t);
    ui_add(t, move ? "\nverschieben nach\n" : "\nkopieren nach\n", sizeof t);
    ui_add(t, p, sizeof t);
    ui_add(t, "?", sizeof t);
    if (ui_message(&me, move ? "Verschieben" : "Kopieren", t, UM_YESNO) == UI_YES)
        run_op(p, move);
    return 1;
}
static void context(int x, int y)
{
    static struct ui_item m[8];
    static const struct ui_menu all = { "", m, 8 };
    unsigned id;
    int i;
    menus();
    for (i = 0; i < 6; i++)
        m[i] = file_m[i];
    m[6] = file_m[6];
    m[7] = file_m[8];
    id = ui_menu_at(&me, x, y, &all, 0);
    if (id)
        command(&me, id);
}
static void mouse(struct de *e)
{
    int wheel = (int16_t)e->w, i, twice;
    catch_up();
    if (wheel) {
        struct ui_scroll *s = e->x < split ? &ts : &ls;
        i = s->pos - (s->across ? 1 : 3) * wheel;
        i = i < 0 ? 0 : i > s->max ? s->max : i;
        if (i != s->pos) {
            s->pos = i;
            ui_scroll_paint(ME, s);
            if (s == &ts)
                tree_paint();
            else
                list_paint();
        }
    }
    if (!e->h)
        return;
    if (e->h & 1 && (i = drive_at(e->x, e->y)) >= 0) {
        to_drive(drive[i].c);
        return;
    }
    if (e->y < body_y || e->y >= foot_y)
        return;
    if (e->x >= split && e->x < lx) {   /* Teiler */
        int was = split;
        while (e->h & 1 && ui_track(&me, e))
            if (!dsp_more() && e->x != split) {
                split = e->x;
                layout();
                body();
            }
        changed |= was != split;
        return;
    }
    if (e->x >= ts.x && e->x < split) {
        if (e->h & 1)
            ui_scroll_mouse(&me, &ts, e, tree_moved, 0);
        return;
    }
    if (details ? e->x >= ls.x : e->x >= lx && e->y >= ls.y) {
        if (e->h & 1)
            ui_scroll_mouse(&me, &ls, e, list_moved, 0);
        return;
    }
    twice = e->h & 1 && ui_double(e);
    if (e->x < split) {
        focus(P_TREE);
        i = node_at(e->x, e->y);
        if (i < 0)
            return;
        tree_to(i);
        catch_up();
        if (twice)
            toggle(i, !T[i].open);
        else if (e->h & 2)
            context(e->x, e->y);
        else if (e->h & 1 && i)
            drag(e);
        menus();
        return;
    }
    focus(P_LIST);
    i = entry_at(e->x, e->y);
    if (twice && i >= 0) {
        cursor(i, 0, 0);
        open_entry();
        return;
    }
    if (e->h & 2) {
        if (i >= 0 && !L[i].sel)
            cursor(i, 0, 0);
        context(e->x, e->y);
        return;
    }
    if (!(e->h & 1))
        return;
    if (i < 0)
        select_all(0);
    else if (e->mods & NKM_CTRL) {      /* dazu oder weg, oder die Auswahl ziehen */
        int had = L[i].sel;
        if (!had)
            flip(i);
        if (i >= up && !drag(e) && had)
            flip(i);
    } else if (e->mods & NKM_SHIFT)
        cursor(i, 0, 1);
    else {
        int had = L[i].sel && nsel > 1;
        cursor(i, had, 0);
        if (!(up && !i))
            had &= !drag(e);
        if (had && i < nl && L[i].sel)
            cursor(i, 0, 0);
    }
}
static void event(struct ui_win *u, struct de *e)
{
    (void)u;
    switch (e->type) {
    case DE_FOCUS:
        active = (uint8_t)e->w;
        if (tsel >= ts.pos)
            tree_row(tsel - ts.pos);
        list_paint();
        break;
    case DE_SIZE:
        layout();
        break;
    case DE_KEY:
        key(e);
        break;
    case DE_MOUSE:
        mouse(e);
        break;
    case DE_CLOSE:
        save_ini();
        DosExit(0);
    }
    if (!dsp_more())
        catch_up();
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *a = args, p[FAPI_PATHLEN + 4];
    struct de e;
    unsigned n;

    dsp_start();
    ui_next(&e, NK_FOREVER);            /* DE_SCREEN */
    load_ini();
    DosQCurDir(dir);
    DosGetArgs(args);
    while (*a == ' ' || *a == '"')
        a++;
    for (n = ui_len(a); n && (a[n - 1] == ' ' || a[n - 1] == '"'); n--)
        a[n - 1] = 0;
    if (*a)
        full(p, a);
    else
        ui_copy(p, "C:\\", sizeof p);
    me.id = ME;
    me.w = 600;
    me.h = 380;
    if (me.w + 40 > e.w)
        me.w = e.w - 40;
    if (me.h + 60 > e.h)
        me.h = e.h - 60;
    me.menu = menu;
    me.nmenu = sizeof menu / sizeof *menu;
    me.paint = paint;
    me.command = command;
    me.event = event;
    drives();
    root('C');
    layout();
    menus();
    ui_open(&me, UC_WHITE, DW_SIZEABLE, TITLE, 0, 0, 0);
    ui_copy(dir, "?", 2);
    nt = 0;
    go(p, 0, 0);
    for (;;) {
        ui_next(&e, NK_FOREVER);
        ui_dispatch(&e);
    }
}

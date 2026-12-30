/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - TERM: Textprogramme im Fenster
 *
 *   TERM [/T"TITEL"] [PROGRAMM ...]      ohne: CMD
 *
 * Hat ein genanntes Programm etwas ausgegeben, bleibt das Fenster nach seinem
 * Ende bis zu einer Taste offen.
 *
 * Der Kernel fuehrt den Bildschirm der Sitzung (NKO_VIEW), TERM malt ihn. Es
 * merkt sich, was schon zu sehen ist, und schickt nur Geaendertes.
 *
 * Markieren: ziehen (ein Rechteck), doppelt klicken (ein Wort). Rechte Taste: Menue.
 * Eingabe, Strg+C oder Strg+Umschalt+C kopieren, Strg+Umschalt+V fuegt ein; die
 * anderen Tasten bekommt immer das Programm. */
#include "ui.h"
#include "../include/ini.h"

#define COLS 80
#define ROWS 25

static uint32_t box[NK_VIEWMAX / 4 + 1];
static uint16_t cell[ROWS][COLS], seen[ROWS][COLS];
static struct nk_view v;                /* Stand des letzten Lesens */
static int cr = -1, cc;                 /* wo der Cursor gemalt ist */
static uint8_t focus, over, named;       /* over: das Programm ist fertig */
static struct ui_win me = { .id = 1, .w = COLS * 8, .h = ROWS * 16 };
static int32_t view;
static const uint32_t color[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};
/* Seite "Konsole" der Systemsteuerung: Farben fuer Grau auf Schwarz, Cursor, Rueckfrage */
static uint8_t text = 7, back, block, ask = 1;
static uint32_t ink(unsigned at) { return color[(at & 0xFF) == 7 ? text : at & 15]; }
static uint32_t paper(unsigned at) { return color[(at & 0xFF) == 7 ? back : at >> 4 & 7]; }
static void settings(void)
{
    static const char win[] = "C:/DOS/WIN.INI", *const key[4] = {
        "TextColor", "BackColor", "BlockCursor", "AskClose" };
    static uint8_t *const to[4] = { &text, &back, &block, &ask };
    uint32_t n, v, i;
    char t[16], *b = load(win, sizeof win - 1, &n);
    if (!b)
        return;
    for (i = 0; i < 4; i++)
        if (get(b, b + n, "Conhost", key[i], t, sizeof t) && numbers(t, &v, 1) && v < 16)
            *to[i] = (uint8_t)v;
    nk2(NK_MEM_FREE, b, 0);
}

/* markiertes Rechteck, einschliesslich; m0 ist die Ecke, an der es begann */
static struct { int r, c; } m0, m1;
static uint8_t marked;
static void corners(int *r0, int *c0, int *r1, int *c1)
{
    *r0 = m0.r < m1.r ? m0.r : m1.r;
    *r1 = m0.r < m1.r ? m1.r : m0.r;
    *c0 = m0.c < m1.c ? m0.c : m1.c;
    *c1 = m0.c < m1.c ? m1.c : m0.c;
}
static unsigned look_of(unsigned r, unsigned c)         /* Farben, 100h: markiert */
{
    int r0, c0, r1, c1;
    corners(&r0, &c0, &r1, &c1);
    return cell[r][c] >> 8 | (marked && (int)r >= r0 && (int)r <= r1 && (int)c >= c0 &&
                              (int)c <= c1 ? 0x100U : 0);
}
static void run(unsigned r, unsigned a, unsigned b)     /* Zellen a bis b - 1 */
{
    char t[COLS + 1];
    while (a < b) {
        unsigned n = 0, at = look_of(r, a);
        uint32_t fg = ink(at), bg = paper(at);
        while (a + n < b && look_of(r, a + n) == at) {
            char c = (char)cell[r][a + n];
            t[n++] = c ? c : ' ';
        }
        t[n] = 0;
        dsp_text(1, (int)a * 8, (int)r * 16, t, at & 0x100 ? bg : fg, at & 0x100 ? fg : bg);
        a += n;
    }
}
static void cursor(void)
{
    int r = focus && !over && !(v.flags & NKC_HIDDEN) ? v.row : -1, c = v.col;
    if (cr >= 0 && (r != cr || c != cc))
        run((unsigned)cr, (unsigned)cc, (unsigned)cc + 1);
    cr = r;
    cc = c;
    if (r >= 0)
        {
        unsigned at = cell[r][c] >> 8;
        char t[2] = { (char)cell[r][c], 0 };
        if (block)
            dsp_text(1, c * 8, r * 16, t[0] ? t : " ", paper(at), ink(at));
        else
            dsp_fill(1, c * 8, r * 16 + 13, 8, 2, ink(at));
    }
}
static void expose(const struct de *e)
{
    unsigned r;
    int x1 = (e->x + e->w + 7) / 8, y1 = (e->y + e->h + 15) / 16;
    for (r = (unsigned)e->y / 16; r < (unsigned)y1 && r < ROWS; r++)
        run(r, (unsigned)e->x / 8, x1 > COLS ? COLS : (unsigned)x1);
}
/* anders markieren (on = 0: gar nicht) und zeichnen, was sich dadurch aendert */
static void mark(int on, int r, int c)
{
    int a[4] = { 0, 0, -1, -1 }, b[4], i;
    if (marked)
        corners(&a[0], &a[1], &a[2], &a[3]);
    if (on) {
        m1.r = r;
        m1.c = c;
    }
    marked = (uint8_t)on;
    corners(&b[0], &b[1], &b[2], &b[3]);
    for (i = 0; i < ROWS; i++) {
        int was = i >= a[0] && i <= a[2], now = on && i >= b[0] && i <= b[2],
            x = !was || (now && b[1] < a[1]) ? b[1] : a[1],
            y = !was || (now && b[3] > a[3]) ? b[3] : a[3];
        if ((was || now) && (was != now || a[1] != b[1] || a[3] != b[3]))
            run((unsigned)i, (unsigned)x, (unsigned)y + 1);
    }
    cr = -1;
    cursor();
}
static void update(void)
{
    const uint16_t *p;
    unsigned r, a, b;
    int r0, c0, r1, c1, hit = 0;
    char was[NK_TITLE];
    corners(&r0, &c0, &r1, &c1);
    memcpy(was, v.title, sizeof was);
    if (nk5(NK_READ, NK_U(view), NK_U(box), sizeof box, NK_POS, NK_POS) <
        (int32_t)sizeof v)
        nk_exit(1);
    memcpy(&v, box, sizeof v);
    p = (const uint16_t *)((const uint8_t *)box + sizeof v);
    for (r = 0; r < ROWS; r++) {
        if (!(v.rows >> r & 1))
            continue;
        memcpy(cell[r], p, sizeof cell[r]);
        p += COLS;
        for (a = 0; a < COLS && cell[r][a] == seen[r][a]; a++)
            ;
        for (b = COLS; b > a && cell[r][b - 1] == seen[r][b - 1]; b--)
            ;
        run(r, a, b);
        hit |= marked && a < b && (int)r >= r0 && (int)r <= r1 && (int)a <= c1 && (int)b > c0;
        memcpy(seen[r], cell[r], sizeof seen[r]);
        if ((int)r == cr && (unsigned)cc >= a && (unsigned)cc < b)
            cr = -1;                    /* uebermalt */
    }
    if (hit)                            /* darin steht jetzt etwas anderes */
        mark(0, 0, 0);
    cursor();
    for (a = 0; a < NK_TITLE && was[a] == v.title[a]; a++)
        ;
    if (a < NK_TITLE && !named)
        dsp_title(1, v.title);
}

static int blank(void)
{
    unsigned i;
    for (i = 0; i < ROWS * COLS; i++)
        if ((uint8_t)(cell[0][i]) > 32)
            return 0;
    return 1;
}

/* laeuft unter CMD noch etwas? Sein Name nach s */
static int busy(char *s)
{
    struct nk_procstat p;
    uint32_t self = 0, shell = 0, id;
    int turn;
    for (turn = 0; turn < 3; turn++)
        for (id = 0; !nk2(NK_PROC_NEXT, id, &p); id = p.id) {
            if (!turn && p.flags & NKQ_SELF)
                self = p.id;
            if (turn == 1 && p.parent == self)
                shell = p.id;
            if (turn == 2 && shell && p.parent == shell) {
                memcpy(s, p.name, sizeof p.name);
                return 1;
            }
        }
    return 0;
}
static void shut(void)
{
    char t[96] = "In diesem Fenster l\x84uft noch ", n[17] = "";
    if (ask && !over && busy(n)) {
        ui_add(t, n, sizeof t);
        ui_add(t, ".\nTrotzdem schlie\xE1" "en?", sizeof t);
        if (ui_message(&me, "Textfenster", t, UM_YESNO) != UI_YES) {
            dsp_stay(1);
            return;
        }
    }
    nk_exit(0);                         /* damit endet alles darin */
}

static void start(const char *args, const char *env, uint32_t env_len, int32_t con)
{
    static const char shell[] = "C:/CMD.EXE";
    static char b[NK_ARGMAX];
    struct nk_start p;
    unsigned n = 0;
    int32_t h;

    while (*args == ' ')
        args++;
    if (*args) {                        /* CMD sucht es und kennt auch .CMD */
        b[n++] = '/';
        b[n++] = 'C';
        b[n++] = ' ';
        while (*args && n < sizeof b)
            b[n++] = *args++;
    }
    memset(&p, 0, sizeof p);
    p.name = shell;
    p.name_len = sizeof shell - 1;
    p.args = b;
    p.args_len = n;
    p.std[0] = p.std[1] = p.std[2] = con;
    p.filter = NK_ALLCALLS;
    p.env = env;
    p.env_len = env_len;
    p.flags = NKB_CONSOLE;
    p.con = con;
    h = nk1(NK_PROC_START, &p);
    if (h < 0) {
        static const char t[] = "C:\\CMD.EXE startet nicht.\n";
        nk_write(1, t, sizeof t - 1);
        nk_exit(1);
    }
    nk1(NK_CLOSE, h);
}

/* --- Kopieren und Einfuegen ---------------------------------------------------- */

static char *paste;                     /* muss das Programm noch lesen */
static uint32_t npaste, at_paste, pause;
static uint16_t later[32];              /* getippt, waehrend noch eingefuegt wird */
static uint32_t nlater;
static void copy(void)
{
    static char t[ROWS * (COLS + 2)];
    int r0, c0, r1, c1, r, c;
    uint32_t n = 0;
    if (!marked)
        return;
    corners(&r0, &c0, &r1, &c1);
    for (r = r0; r <= r1; r++) {
        uint32_t end = n;
        for (c = c0; c <= c1; c++) {
            uint8_t k = (uint8_t)cell[r][c];
            t[n++] = k < 32 ? ' ' : (char)k;
            if (k > 32)
                end = n;
        }
        n = end;                        /* ohne die Leerzeichen am Ende */
        if (r < r1) {
            t[n++] = '\r';
            t[n++] = '\n';
        }
    }
    if (!dsp_put_text(t, n))
        ui_message(&me, "Textfenster", "Das l\x84\xE1t sich nicht kopieren.", UM_OK);
    mark(0, 0, 0);
}
static void paste_end(void)
{
    if (paste)
        nk1(NK_MEM_FREE, NK_U(paste));
    paste = 0;
    nlater = 0;
}
static void paste_start(void)
{
    uint32_t n = dsp_get_text(0, 0);
    int32_t m;
    paste_end();
    if (!n || over)
        return;
    m = nk3(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W);
    if (m < 0 && m > -4096) {
        ui_message(&me, "Textfenster", "F\x81r diesen Text reicht der Speicher nicht.", UM_OK);
        return;
    }
    paste = (char *)m;
    npaste = dsp_get_text(paste, n);
    at_paste = 0;
    pause = 10;
}
/* so viel, wie das Programm gerade nimmt; pause: wann wieder fragen */
static void feed(void)
{
    uint32_t from = at_paste;
    while (paste && at_paste < npaste) {
        uint8_t c = (uint8_t)paste[at_paste];
        uint16_t k = c == '\n' ? 13 : c;
        if ((c == '\n' && at_paste && paste[at_paste - 1] == '\r') ||
            (c < 32 && c != '\r' && c != '\n' && c != '\t')) {
            at_paste++;
            continue;
        }
        if (nk5(NK_WRITE, NK_U(view), NK_U(&k), 2, NK_POS, NK_POS) != 2)
            break;
        at_paste++;
    }
    pause = at_paste != from ? 10 : pause < 100 ? pause * 2 : pause;
    if (paste && at_paste < npaste)
        return;
    while (nlater && nk5(NK_WRITE, NK_U(view), NK_U(later), 2, NK_POS, NK_POS) == 2) {
        uint32_t i;
        for (i = 1; i < nlater; i++)
            later[i - 1] = later[i];
        nlater--;
    }
    if (!nlater)
        paste_end();
}

static int in(int v, int max) { return v < 0 ? 0 : v >= max ? max - 1 : v; }
static void mouse(struct de *e)
{
    enum { COPY = 1, PASTE, ALL };
    static struct ui_item item[] = { { "&Kopieren\tStrg+Umschalt+C", COPY, 0 },
        { "&Einf\x81gen\tStrg+Umschalt+V", PASTE, 0 }, { 0, 0, 0 },
        { "&Alles markieren", ALL, 0 } };
    static const struct ui_menu menu = { "", item, sizeof item / sizeof *item };
    int r = in(e->y / 16, ROWS), c = in(e->x / 8, COLS);
    if (e->h & 1) {
        if (ui_double(e) && (uint8_t)cell[r][c] > 32) {
            int a = c, b = c;
            while (a && (uint8_t)cell[r][a - 1] > 32)
                a--;
            while (b + 1 < COLS && (uint8_t)cell[r][b + 1] > 32)
                b++;
            mark(0, 0, 0);
            m0.r = r;
            m0.c = a;
            mark(1, r, b);
            return;
        }
        mark(0, 0, 0);
        m0.r = r;
        m0.c = c;
        while (ui_track(&me, e)) {
            int y = in(e->y / 16, ROWS), x = in(e->x / 8, COLS);
            if (marked ? y != m1.r || x != m1.c : y != r || x != c)
                mark(1, y, x);
        }
    } else if (e->h & 2) {
        while (ui_track(&me, e))        /* erst beim Loslassen, sonst waehlt es gleich */
            ;
        item[0].flags = marked ? 0 : UI_GRAY;
        item[1].flags = !over && dsp_get_text(0, 0) ? 0 : UI_GRAY;
        switch (ui_menu_at(&me, e->x, e->y, &menu, 0)) {
        case COPY:
            copy();
            break;
        case PASTE:
            paste_start();
            break;
        case ALL:
            mark(0, 0, 0);
            m0.r = m0.c = 0;
            mark(1, ROWS - 1, COLS - 1);
        }
    }
}
/* 1: die Taste war fuer das Fenster */
static int own_key(const struct de *e)
{
    int k = UI_CODE(e), both = (e->mods & (NKM_CTRL | NKM_SHIFT | NKM_ALT)) ==
                               (NKM_CTRL | NKM_SHIFT);
    unsigned code = e->h & 0x7F;
    if (both && code == 0x2F) {
        paste_start();
        return 1;
    }
    if (both && code == 0x2E) {
        copy();
        return 1;
    }
    if (paste && (k == UK_ESC || e->w == NKK_BREAK)) {
        paste_end();
        return k == UK_ESC;
    }
    if (marked && (k == UK_ENTER || e->w == NKK_BREAK)) {
        copy();
        return 1;
    }
    if (marked) {
        mark(0, 0, 0);
        return k == UK_ESC;
    }
    return 0;
}

static void event(struct ui_win *u, struct de *e)
{
    (void)u;
    switch (e->type) {
    case DE_FOCUS:
        focus = (uint8_t)e->w;
        cursor();
        break;
    case DE_KEY:
        if (e->w && (UI_DOWN(e) || e->w == NKK_ALT)) {
            if (UI_DOWN(e) && own_key(e))
                break;
            if (over)
                nk_exit(0);
            if (paste) {                /* kommt hinter dem Eingefuegten */
                if (nlater < sizeof later / sizeof *later)
                    later[nlater++] = e->w;
            } else
                nk5(NK_WRITE, NK_U(view), NK_U(&e->w), 2, NK_POS, NK_POS);
        }
        break;
    case DE_MOUSE:
        mouse(e);
        break;
    case DE_CLOSE:
        shut();
    }
}
static void paint(struct ui_win *u, int x, int y, int w, int h)
{
    struct de e = { .x = (int16_t)x, .y = (int16_t)y, .w = (uint16_t)w, .h = (uint16_t)h };
    (void)u;
    expose(&e);
    cursor();
}

void _start(const char *args, const char *env, uint32_t env_len)
{
    int32_t con, h[2];
    struct de e;
    char title[64] = "CMD";
    unsigned n = 0;

    while (*args == ' ')
        args++;
    if (args[0] == '/' && args[1] == 'T' && args[2] == '"') {
        for (args += 3; *args && *args != '"'; args++)
            if (n + 1 < sizeof title)
                title[n++] = *args;
        title[n] = 0;
        args += *args == '"';
        named = 1;
        while (*args == ' ')
            args++;
    }
    settings();
    dsp_start();
    con = nk2(NK_CREATE, NKO_CONSOLE, NKC_VIEW);
    view = con < 0 ? con : nk2(NK_CREATE, NKO_VIEW, con);
    if (view < 0)
        nk_exit(1);
    h[0] = dsp_in;
    h[1] = view;
    me.paint = paint;
    me.event = event;
    ui_open(&me, color[back], 0, title, 0, 0, 0);
    start(args, env, env_len, con);
    nk1(NK_CLOSE, con);
    for (;;) {
        if (!dsp_more()) {
            dsp_idle();
            dsp_flush();
        }
        if (!dsp_more() && nk4(NK_WAIT, h, over ? 1 : 2, NKW_ANY,
                               paste ? pause : NK_FOREVER) == 1) {
            update();
            if (v.flags & NKC_ENDED) {
                if (!*args || blank())
                    nk_exit(0);
                over = 1;
                paste_end();
                cursor();
                ui_add(title, " - fertig, weiter mit einer Taste", sizeof title);
                dsp_title(1, title);
            }
            continue;
        }
        if (ui_next(&e, 0))
            ui_dispatch(&e);
        else
            feed();
    }
}

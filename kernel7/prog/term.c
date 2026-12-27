/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - TERM: Textprogramme im Fenster
 *
 *   TERM [/T"TITEL"] [PROGRAMM ...]      ohne: CMD
 *
 * Hat ein genanntes Programm etwas ausgegeben, bleibt das Fenster nach seinem
 * Ende bis zu einer Taste offen.
 *
 * Der Kernel fuehrt den Bildschirm der Sitzung (NKO_VIEW), TERM malt ihn. Es
 * merkt sich, was schon zu sehen ist, und schickt nur Geaendertes. */
#include "ui.h"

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

static void run(unsigned r, unsigned a, unsigned b)     /* Zellen a bis b - 1 */
{
    char t[COLS + 1];
    while (a < b) {
        unsigned n = 0, at = cell[r][a] >> 8;
        while (a + n < b && cell[r][a + n] >> 8 == at) {
            char c = (char)cell[r][a + n];
            t[n++] = c ? c : ' ';
        }
        t[n] = 0;
        dsp_text(1, (int)a * 8, (int)r * 16, t, color[at & 15], color[at >> 4 & 7]);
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
        dsp_fill(1, c * 8, r * 16 + 13, 8, 2, color[cell[r][c] >> 8 & 15]);
}
static void expose(const struct de *e)
{
    unsigned r;
    int x1 = (e->x + e->w + 7) / 8, y1 = (e->y + e->h + 15) / 16;
    for (r = (unsigned)e->y / 16; r < (unsigned)y1 && r < ROWS; r++)
        run(r, (unsigned)e->x / 8, x1 > COLS ? COLS : (unsigned)x1);
}
static void update(void)
{
    const uint16_t *p;
    unsigned r, a, b;
    char was[NK_TITLE];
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
        memcpy(seen[r], cell[r], sizeof seen[r]);
        if ((int)r == cr && (unsigned)cc >= a && (unsigned)cc < b)
            cr = -1;                    /* uebermalt */
    }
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
    if (!over && busy(n)) {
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
            if (over)
                nk_exit(0);
            nk5(NK_WRITE, NK_U(view), NK_U(&e->w), 2, NK_POS, NK_POS);
        }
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
    dsp_start();
    con = nk2(NK_CREATE, NKO_CONSOLE, NKC_VIEW);
    view = con < 0 ? con : nk2(NK_CREATE, NKO_VIEW, con);
    if (view < 0)
        nk_exit(1);
    h[0] = dsp_in;
    h[1] = view;
    me.paint = paint;
    me.event = event;
    ui_open(&me, color[0], 0, title, 0, 0, 0);
    start(args, env, env_len, con);
    nk1(NK_CLOSE, con);
    for (;;) {
        if (!dsp_more())
            dsp_flush();
        if (!dsp_more() && nk4(NK_WAIT, h, over ? 1 : 2, NKW_ANY, NK_FOREVER) == 1) {
            update();
            if (v.flags & NKC_ENDED) {
                if (!*args || blank())
                    nk_exit(0);
                over = 1;
                cursor();
                ui_add(title, " - fertig, weiter mit einer Taste", sizeof title);
                dsp_title(1, title);
            }
            continue;
        }
        if (ui_next(&e, 0))
            ui_dispatch(&e);
    }
}

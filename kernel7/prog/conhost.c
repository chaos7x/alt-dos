/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Konsolendienst: Titelzeile, Statuszeile, Liste der Sitzungen
 *
 * Kennt nur Sitzungen, kein Subsystem: ob darin FAPI32-, spaeter Win32- oder
 * POSIX-Programme laufen, ist hier gleich. Bilder, Tasten und das Umschalten
 * mit Alt+Esc fuehrt der Kernel (cons.c), damit eine Ausgabe keinen
 * Prozesswechsel kostet. Handle 0 ist der Bildschirm (NK_SCREEN).
 *
 * Er schlaeft, bis sich etwas aendert oder die Minute um ist. */
#include "nk.h"

#define COLS    80
#define SHOW    14                      /* Zeilen der Liste */
#define BAR     0x1F
#define BOX     0x70
#define SEL     0x1F

static uint16_t line[COLS];
static int32_t list = -1;               /* Konsole der Liste */
static uint32_t sel_id, sel_nr;

void *memset(void *d, int c, uint32_t n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}

static void fill(uint16_t a)
{
    unsigned i;
    for (i = 0; i < COLS; i++)
        line[i] = (uint16_t)(a << 8 | ' ');
}

/* ab Spalte c; Ergebnis: die danach */
static unsigned text(unsigned c, const char *s)
{
    for (; *s && c < COLS; c++)
        line[c] = (uint16_t)((line[c] & 0xFF00) | (uint8_t)*s++);
    return c;
}
static unsigned num(unsigned c, uint32_t v)
{
    char b[11];
    unsigned i = sizeof b - 1;
    b[i] = 0;
    do
        b[--i] = (char)('0' + v % 10);
    while (v /= 10);
    return text(c, b + i);
}

static int32_t next(uint32_t nr, struct nk_session *s)
{
    return nk4(NK_SCREEN, 0, NKG_NEXT, nr, s);
}

static void title(void)
{
    struct nk_session s;
    unsigned c;
    fill(BAR);
    text(1, "AT-DOS " ATDOS_VER);
    for (s.nr = 0; !next(s.nr, &s);)
        if (s.flags & NKC_FRONT) {
            c = text(sizeof "AT-DOS " ATDOS_VER + 1, "│ Sitzung ");
            text(num(c, s.nr) + 1, s.title);
        }
    if (list >= 0)
        text(sizeof "AT-DOS " ATDOS_VER + 1, "│ Liste der Sitzungen");
    nk4(NK_SCREEN, 0, NKG_BAR, 0, line);
}

/* Laufzeit wie in der 6.x; Ergebnis: ms bis zur naechsten Minute */
static uint32_t status(void)
{
    uint64_t t;
    uint32_t s, m, h, d;
    unsigned c;

    nk1(NK_CLOCK, &t);
    s = (uint32_t)(t / 1000000);
    m = s / 60;
    h = m / 60;
    d = h / 24;
    fill(BAR);
    text(1, "Alt+Esc: Sitzung wechseln │ Strg+Esc: Liste │ Strg+C: Abbruch");
    c = text(63, "│ ");
    if (d)
        c = text(num(c, d), " T ");
    if (h)
        c = text(num(c, h % 24), " Std ");
    text(num(c, m % 60), " Min");
    nk4(NK_SCREEN, 0, NKG_BAR, 1, line);
    return (60 - s % 60) * 1000;
}

/* --- Liste (Strg+Esc) --------------------------------------------------- */

static void row(unsigned r)
{
    nk4(NK_CON_DRAW, list, line, COLS, r * COLS);
}

/* zeichnet und haelt die Auswahl fest; dir: -1, 1 eine weiter */
static void draw(int dir)
{
    struct nk_session s, prev;
    uint32_t n = 0, pos = 0, first, last = 0;
    int found = 0, take = 0;

    prev.id = 0;
    for (s.nr = 0; !next(s.nr, &s); n++) {
        if (take || (!found && s.nr > sel_nr)) {        /* beendet: naechste */
            sel_id = s.id;
            sel_nr = s.nr;
            take = 0;
            found = 1;
            pos = n;
        } else if (s.id == sel_id) {
            found = 1;
            pos = n;
            take = dir > 0;
            if (dir < 0 && prev.id) {
                sel_id = prev.id;
                sel_nr = prev.nr;
                pos--;
            }
        }
        prev = s;
    }
    if (!found && prev.id) {
        sel_id = prev.id;
        sel_nr = prev.nr;
        pos = n - 1;
    }
    first = pos < SHOW ? 0 : pos - SHOW + 1;
    fill(BOX);
    row(1);
    text(3, "Sitzungen");
    row(0);
    n = 0;
    for (s.nr = 0; !next(s.nr, &s); n++) {
        if (n < first || n >= first + SHOW)
            continue;
        fill(s.id == sel_id ? SEL : 0x07);
        num(s.nr < 10 ? 4 : s.nr < 100 ? 3 : 2, s.nr);
        text(7, s.title);
        last = n - first + 1;
        row(1 + last);
    }
    fill(0x07);
    while (last < SHOW + 5)
        row(1 + ++last);
    fill(BOX);
    text(3, "Pfeile: wählen   Eingabe: nach vorn   Entf: beenden   Esc: zurück");
    row(22);
}

static void close_list(void)
{
    nk1(NK_CLOSE, list);                /* die vorige kommt wieder */
    list = -1;
}

static void open_list(void)
{
    struct nk_session s;
    struct nk_coninfo i;
    if (list >= 0) {
        close_list();
        return;
    }
    list = nk2(NK_CREATE, NKO_CONSOLE, NKC_NEW);
    if (list < 0)
        return;
    sel_id = sel_nr = 0;
    for (s.nr = 0; !next(s.nr, &s);)
        if (s.flags & NKC_FRONT) {
            sel_id = s.id;
            sel_nr = s.nr;
        }
    memset(&i, 0, sizeof i);
    i.flags = NKC_HIDDEN;
    nk3(NK_CON_SET, list, &i, NKC_SET_CURSOR);
    draw(0);
    nk3(NK_SCREEN, 0, NKG_POPUP, list);
}

static void list_key(void)
{
    uint16_t k = 0;
    if (nk5(NK_READ, NK_U(list), NK_U(&k), 2, NK_POS, NK_POS) != 2 || k == 27) {
        close_list();
        return;
    }
    if (k == '\r') {
        nk3(NK_SCREEN, 0, NKG_SHOW, sel_id);
        close_list();
    } else if (k == NKK_DEL)
        nk3(NK_SCREEN, 0, NKG_END, sel_id);     /* NKE_CHANGED folgt */
    else if (k == NKK_UP || k == NKK_DOWN)
        draw(k == NKK_UP ? -1 : 1);
}

void _start(const char *args)
{
    (void)args;
    for (title();;) {
        struct nk_coninfo i;
        int32_t w[2] = { 0, list };
        uint32_t e = 0, ms = status();
        int32_t r = nk4(NK_WAIT, w, list < 0 ? 1 : 2, NKW_ANY, ms);
        if (r == 1) {
            list_key();
            continue;
        }
        if (r)                          /* Minute um */
            continue;
        nk5(NK_READ, 0, NK_U(&e), sizeof e, NK_POS, NK_POS);
        if (e & NKE_LIST)
            open_list();
        if (e & NKE_CHANGED) {
            title();
            if (list >= 0) {            /* mit Alt+Esc verlassen? */
                nk2(NK_CON_INFO, list, &i);
                if (i.flags & NKC_FRONT)
                    draw(0);
                else {
                    close_list();
                    title();
                }
            }
        }
    }
}

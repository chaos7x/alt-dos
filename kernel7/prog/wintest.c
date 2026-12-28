/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - WINTEST: alle Auftraege des Anzeigedienstes, das Bild ist auf
 * jeder Karte Punkt fuer Punkt dasselbe (wintest.py)
 *
 *   WINTEST         das Bild; K zeichnet es noch einmal, zum Teil mit DM_COPY
 *   WINTEST TEMPO   misst, Ergebnis im Fenster und am Debugport
 *   WINTEST HAENGT  das Bild, dann antwortet es nicht mehr (apptest.py)
 *   WINTEST FALSCH  schickt Unsinn: der Dienst muss es ueberstehen */
#include "dsp.h"

static uint32_t px[128 * 64];
static uint8_t mo[64 * 8];

static void small(int x, int y, unsigned n)     /* alle Lagen in einem Byte */
{
    unsigned i;
    for (i = 0; i < n; i++)
        dsp_mono(1, x + (int)i * 25, y, 17 + i, 40, mo, 8, 0x000080,
                 i & 1 ? DC_NONE : 0xC0FFFF);
}

/* Bild mit Farbtafel (Laeufe und einzelne Punkte), davon ein Stueck umgekehrt */
static void colors(void)
{
    static uint8_t p[96 * 40];
    static uint32_t pal[256];
    unsigned x, y;
    for (x = 0; x < 256; x++)
        pal[x] = x * 0x030507 & 0xFFFFFF;
    for (y = 0; y < 40; y++)
        for (x = 0; x < 96; x++)
            p[y * 96 + x] = (uint8_t)(x < 40 ? y * 6 : x < 70 ? x * y : x & 4 ? 9 : 200);
    dsp_runs(1, 203, 140, 96, 40, p, 96, pal);
    dsp_runs(1, 440, 140, 96, 40, p, 96, pal);          /* ragt hinaus */
    dsp_runs(1, 310, 150, 55, 23, p + 5 * 96 + 21, 96, pal);
    dsp_text(1, 210, 190, "Umgekehrt \x84\x94\x81", 0x800000, 0xFFFFC0);
    dsp_invert(1, 211, 147, 77, 21);
    dsp_invert(1, 207, 192, 93, 11);
    dsp_invert(1, 301, 185, 3, 9);
    dsp_invert(1, 450, 170, 90, 30);
}

/* copy: denselben Rest mit DM_COPY. Nicht als Antwort auf DE_EXPOSE, denn was
 * dabei verdeckt ist, kommt als DE_EXPOSE zurueck */
static void picture(int copy)
{
    static const int16_t at[3][2] = { { 260, 230 }, { 253, 227 }, { 253, 231 } };
    unsigned i, x, y;
    dsp_fill(1, 0, 0, 480, 360, 0xFFFFFF);
    for (i = 0; i < 16; i++)            /* Farben, eine ragt hinaus */
        dsp_fill(1, (int)i * 30 - 5, 4, 28, 20, i * 0x111111);
    dsp_fill(1, 10, 30, 1, 40, 0xFF0000);
    dsp_fill(1, 12, 30, 40, 1, 0x00FF00);
    dsp_text(1, 60, 30, "Text deckend \x84\x94\x81 \xB3\xC4\xC5", 0x0000FF, 0xFFFF00);
    dsp_fill(1, 60, 50, 200, 16, 0x80FF80);
    dsp_text(1, 63, 50, "Text durchsichtig", 0x800000, DC_NONE);
    dsp_text(1, -3, 70, "links abgeschnitten, rechts auch: 0123456789 0123456789 0123456789",
             0, 0xE0E0E0);
    dsp_text(1, 10, 352, "unten abgeschnitten", 0, DC_NONE);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 128; x++)
            px[y * 128 + x] = x * 2 << 16 | y * 4 << 8 | ((x ^ y) & 8 ? 255 : 0);
    dsp_image(1, 10, 90, 128, 64, px, 128);
    dsp_image(1, 151, 91, 33, 31, px, 128);     /* ungerade Breite */
    dsp_image(1, 440, 90, 128, 64, px, 128);    /* ragt hinaus */
    dsp_image(1, -101, 160, 128, 64, px, 128);
    for (i = 0; i < sizeof mo; i++)
        mo[i] = (uint8_t)(i * 37 ^ i >> 3);
    small(200, 90, 9);
    colors();
    dsp_mono(1, -13, 230, 64, 60, mo, 8, 0, 0xFFFFFF);
    if (copy) {
        dsp_copy(1, 10, 90, 60, 230, 128, 64);
        dsp_copy(1, 60, 230, 67, 235, 128, 64); /* ueberlappt, alle Richtungen */
        dsp_copy(1, 200, 90, 260, 230, 100, 40);
        dsp_copy(1, 260, 230, 253, 227, 100, 40);
        dsp_copy(1, 253, 227, 253, 231, 100, 40);
        return;
    }
    dsp_image(1, 60, 230, 128, 64, px, 128);
    dsp_image(1, 67, 235, 128, 64, px, 128);
    for (i = 0; i < 3; i++) {
        dsp_fill(1, at[i][0], at[i][1], 100, 40, 0xFFFFFF);
        small(at[i][0], at[i][1], 4);
    }
}

/* wartet, bis der Dienst alles bis hier gezeichnet hat: er antwortet auf eine
 * Kopie von etwas, das ausserhalb liegt, nicht, deshalb auf ein neues Fenster */
static void sync(void)
{
    struct de e;
    dsp_open(2, 10, 10, 0, 0, "");
    while (dsp_event(&e, 5000) && !(e.type == DE_EXPOSE && e.win == 2))
        ;
    dsp_close(2);
}
static unsigned len(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}
static void debug(const char *s) { nk_write(1, s, len(s)); }

static char *num(char *p, uint32_t v)
{
    char b[10];
    int i = 0;
    do
        b[i++] = (char)('0' + v % 10);
    while (v /= 10);
    while (i)
        *p++ = b[--i];
    return p;
}
static void speed(void)
{
    static const char *const what[] = {
        "1000 Flaechen 480 x 360: ", "2000 Textzeilen zu 60: ",
        "400 Verschiebungen 480 x 344: ", "200 Bilder 128 x 64: " };
    uint64_t a, b;
    unsigned k, i;
    static const uint16_t count[] = { 1000, 2000, 400, 200 };
    char s[80], *p;
    const char *q;
    for (k = 0; k < 4; k++) {
        sync();
        nk1(NK_CLOCK, &a);
        for (i = 0; i < count[k]; i++)
            if (k == 0)
                dsp_fill(1, 0, 0, 480, 360, i * 0x10203);
            else if (k == 1)
                dsp_text(1, 0, (int)(i % 22) * 16,
                         "Die Heizoelruecksto\xE1" "abdaempfung, 60 Zeichen in jeder Zeile.",
                         0, 0xFFFFFF);
            else if (k == 2)
                dsp_copy(1, 0, 16, 0, 0, 480, 344);
            else
                dsp_image(1, (int)(i % 11) * 32, (int)(i % 5) * 64, 128, 64, px, 128);
        sync();
        nk1(NK_CLOCK, &b);
        for (p = s, q = what[k]; *q;)
            *p++ = *q++;
        p = num(p, (uint32_t)((uint32_t)(b - a) / 1000));
        *p++ = ' ', *p++ = 'm', *p++ = 's', *p = 0;
        debug("WINTEST ");
        debug(s);
        debug("\n");
        dsp_text(1, 8, 100 + (int)k * 20, s, 0, 0xFFFFFF);
        nk_sleep(1500);
    }
}

static void wrong(void)
{
    static uint8_t b[300];
    unsigned i, k;
    uint32_t r = 12345;
    for (k = 0; k < 200; k++) {         /* jede Verbindung einmal */
        int32_t h[2];
        struct dm *m = (struct dm *)b;
        if (nk3(NK_CONNECT, DSP_PORT, sizeof DSP_PORT - 1, h)) {
            nk_sleep(20);
            continue;
        }
        for (i = 0; i < 20; i++) {
            unsigned j;
            for (j = 0; j < sizeof b; j++) {
                r = r * 1103515245 + 12345;
                b[j] = (uint8_t)(r >> 16);
            }
            if (k & 1) {                /* Laenge richtig, Inhalt Unsinn */
                m->len = (uint16_t)((8 + (r >> 20) % 290) & ~3U);
                m->op = (uint8_t)(1 + (r >> 8) % DM_PONG);
                if (m->op == DM_LOOK)   /* gilt fuer alle */
                    m->op = DM_RUNS;
                m->win = (uint8_t)(1 + (r >> 24) % 3);
                b[m->len - 1] = 0;
                if (m->op == DM_OPEN) { /* sonst meist abgelehnt */
                    struct dm_open *o = (struct dm_open *)(m + 1);
                    b[5] = b[7] = 0;
                    o->flags &= DW_SIZEABLE | DW_PLACE | DW_POPUP | DW_MODAL |
                                DW_SYMBOL | DW_BIG;
                    o->owner &= 3;
                }
                if (m->op == DM_STATE)
                    m[1].win = 0, m[1].op = 0, m[1].len %= DS_NEXT + 1;
                if (m->op == DM_END)    /* 0 und 1 raeumen alle anderen weg */
                    m[1].len = 2, m[1].op = m[1].win = 0;
            } else
                m->len = 300;
            if (nk5(NK_WRITE, NK_U(h[1]), NK_U(b), m->len, NK_TRY, NK_TRY) < 0)
                break;
        }
        nk1(NK_CLOSE, h[0]);
        nk1(NK_CLOSE, h[1]);
    }
    debug("WINTEST FALSCH fertig\n");
}

void _start(const char *args)
{
    struct de e;
    int first = 1;
    while (*args == ' ')
        args++;
    dsp_start();
    if (*args == 'F' || *args == 'f')
        wrong();
    dsp_open(1, 480, 360, 0xFFFFFF, 0, "Pr\x81" "fbild");
    picture(0);
    if (*args == 'T' || *args == 't')
        speed();
    if (*args == 'H' || *args == 'h') {
        dsp_flush();
        for (;;)
            ;
    }
    while (dsp_event(&e, NK_FOREVER)) {
        if (e.type == DE_CLOSE)
            nk_exit(0);
        if (*args || (e.type != DE_EXPOSE && (e.type != DE_KEY || e.w != 'k')))
            continue;
        picture(e.type == DE_KEY);
        dsp_flush();
        if (first || e.type == DE_KEY)
            debug("WINTEST Bild\n");
        first = 0;
    }
}

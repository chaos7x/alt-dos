/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Eingaben aufzeichnen und abspielen, Tastenkuerzel (GuiJournal*,
 * GuiSetHotKey aus apps/atgui.h) fuer den Makrorecorder
 *
 * Das macht der Anzeigedienst (DM_JOURNAL, DM_PLAY, DM_KEYS), hier wird nur
 * umgesetzt: Tasten stehen in den Dateien des Recorders wie bei KbdCharIn der
 * 6.x, damit Makros von dort laufen. Fenster sind die Nummern des Dienstes. */
#include "gi.h"
#include "../include/nkapi.h"

#define NRING 128                       /* 2er-Potenz */
static GUIJOURNAL *ring;
static unsigned rw, rr;
static uint8_t note;                    /* WM_JOURNAL steht noch aus */
static HWND rh, ph;                     /* wer aufzeichnet, wer abspielt */
static uint32_t top, ms;
static int tx, ty;
static unsigned btn;

/* Taste der 7.x <-> 6.x: dort Zeichen | Scancode << 8, Sondertasten mit 0 oder
 * E0h statt des Zeichens */
static unsigned key6(unsigned w, unsigned code)
{
    if (w == NKK_ALT)
        return KEY_ALT;
    return (code & 0x7F) << 8 | (w && w < 0x100 ? w : code & 0x80 ? 0xE0 : 0);
}
static void key7(unsigned k, struct dm_play *p)
{
    unsigned c = k & 0xFF, sc = k >> 8 & 0x7F;
    p->code = (uint8_t)sc;
    if (k == KEY_ALT)
        p->key = NKK_ALT;
    else if (KEY_EXT(c, sc)) {
        p->code |= c ? 0x80 : 0;
        p->key = (uint16_t)(0x100 | sc);
    } else
        p->key = (uint16_t)c;
}

static void put(GUIJOURNAL *g)
{
    if (rw - rr == NRING)
        return;
    g->t = ms;
    g->top = top;
    g->ox = (short)tx;
    g->oy = (short)ty;
    ring[rw++ % NRING] = *g;
    if (!note)
        post(W(rh), WM_JOURNAL, JN_DATA, 0, 0);
    note = 1;
}
static BOOL take(struct wnd *w, const struct de *e)
{
    GUIJOURNAL g;
    unsigned d, i;
    memset(&g, 0, sizeof g);
    switch (e->type) {
    case DE_HOT:
        post(w, WM_HOTKEY, e->w, 0, 0);
        break;
    case DE_JTOP:
        top = e->w | (uint32_t)e->h << 16;
        tx = e->x;
        ty = e->y;
        break;
    case DE_JMOUSE:
        ms += e->w;
        if (!W(rh))
            break;
        d = e->buttons ^ btn;
        btn = e->buttons;
        for (i = 0; i < 3 && !(d >> i & 1); i++)
            ;
        g.msg = i == 3 ? WM_MOUSEMOVE : WM_LBUTTONDOWN + 3 * i + !(btn >> i & 1);
        g.pl = (uint16_t)e->x;
        g.ph = (uint16_t)e->y;
        g.k = btn;
        g.sh = e->mods;                 /* NKM_* sind die KBDSHIFT_* der 6.x */
        put(&g);
        break;
    case DE_JKEY:
        ms += (uint16_t)e->x;
        if (!W(rh))
            break;
        g.msg = WM_KEYDOWN;
        g.k = key6(e->w, e->h);
        g.sh = e->mods;
        put(&g);
        break;
    case DE_JEND:
        /* JR_BUSY: ein anderer Recorder ist dran, also gleich zu Ende */
        post(w, WM_JOURNAL, e->w == JR_EMPTY ? JN_EMPTY : e->w == JR_BREAK ||
             (e->w == JR_BUSY && W(ph)) ? JN_BREAK : JN_STOP, 0, 0);
        break;
    default:
        return 0;
    }
    return 1;
}

BOOL GuiJournalRecord(HWND h)
{
    struct wnd *w = W(h ? h : rh);
    if (!w)
        return !h;
    if (h && !ring && !(ring = GuiAlloc(NRING * sizeof *ring)))
        return 0;
    gui_journal = take;
    rh = h;
    rw = rr = 0;
    note = 0;
    btn = 0;
    dsp_journal(top_of(w)->wid, h != 0);
    return 1;
}
WORD GuiJournalRead(GUIJOURNAL *ev, WORD n)
{
    WORD i;
    for (i = 0; i < n && rr != rw; i++)
        ev[i] = ring[rr++ % NRING];
    if (rr == rw)
        note = 0;
    return i;
}
WORD GuiJournalPlay(HWND h, const GUIJOURNAL *ev, WORD n)
{
    struct dm_play p[NPLAY];
    struct wnd *w = W(h ? h : ph);
    WORD i;
    if (!w)
        return 0;
    gui_journal = take;
    ph = n ? h : 0;
    if (n > NPLAY)
        n = NPLAY;
    memset(p, 0, sizeof p);
    for (i = 0; i < n; i++) {
        p[i].wait = (uint16_t)ev[i].t;
        p[i].mods = (uint8_t)(ev[i].sh & 0x7F);
        p[i].top = ev[i].top;
        if (ev[i].msg == WM_KEYDOWN)
            key7(ev[i].k, &p[i]);
        else {
            p[i].what = ev[i].sh & GJE_REL ? DP_WINDOW : DP_MOUSE;
            p[i].x = (int16_t)ev[i].pl;
            p[i].y = (int16_t)ev[i].ph;
            p[i].key = (uint16_t)(ev[i].k & 7);
        }
    }
    dsp_play(top_of(w)->wid, p, n);
    dsp_flush();
    return n;
}

/* --- Fenster beschreiben und wiederfinden: Programm, Klasse, Titel, je mit 0. Die
 * Klasse kennt der Dienst nicht, sie bleibt leer und zaehlt beim Suchen nicht. --- */

#define NTOP 24
static struct dm_task *list;
static unsigned get_list(void)
{
    if (!list && !(list = GuiAlloc(NTOP * sizeof *list)))
        return 0;
    return dsp_tasks(list, NTOP);
}
static int name_of(uint32_t proc, char *b)
{
    struct nk_procstat ps;
    unsigned k;
    b[0] = 0;
    if (nk2(NK_PROC_NEXT, proc - 1, &ps) || ps.id != proc)
        return 0;
    for (k = 0; k < 8 && ps.name[k] && ps.name[k] != '.'; k++)
        b[k] = (char)upc((uint8_t)ps.name[k]);
    b[k] = 0;
    return (int)k;
}
static int title_of(const struct dm_task *t, char *b)
{
    unsigned k;
    for (k = 0; k < sizeof t->title - 1 && t->title[k]; k++)
        b[k] = (char)CHAR_IN(t->title[k]);
    b[k] = 0;
    return (int)k;
}
WORD GuiJournalWindow(HWND h, char *b, WORD n)
{
    unsigned i, c = get_list(), o;
    for (i = 0; i < c && list[i].key != h; i++)
        ;
    if (i == c || n < 60)
        return 0;
    o = (unsigned)name_of(list[i].proc, b) + 1;
    b[o++] = 0;
    return o + (unsigned)title_of(&list[i], b + o) + 1;
}
HWND GuiJournalFind(const char *b, WORD n)
{
    char s[48];
    const char *t;
    unsigned i, c, k, best = 0;
    if (n < 3 || b[n - 1])
        return 0;
    t = b + s_len(b) + 1;
    t = t < b + n ? t + s_len(t) + 1 : t;
    if (t >= b + n)
        t = "";
    c = get_list();
    for (i = 0; i < c; i++) {
        name_of(list[i].proc, s);
        if (s_icmp(s, b))
            continue;
        title_of(&list[i], s);
        for (k = 0; s[k] && s[k] == t[k]; k++)
            ;
        if (!s[k] && (!t[k] || k == sizeof s - 1)) {    /* Titel gleich */
            best = i + 1;
            break;
        }
        if (!best)                      /* sonst das vorderste */
            best = i + 1;
    }
    if (!best)
        return 0;
    if (best > 1 || (list[0].state & 3) == DS_SYMBOL)
        dsp_task(list[best - 1].key, DS_FRONT);
    return list[best - 1].key;
}

/* --- Tastenkuerzel -------------------------------------------------------------------- */

static int code_of(unsigned vk)
{
    static const char row[] = "QWERTZUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0YXCVBNM";
    static const uint8_t t[][2] = {
        { VK_BACK, 0x0E }, { VK_TAB, 0x0F }, { VK_RETURN, 0x1C }, { VK_SPACE, 0x39 },
        { VK_HOME, 0x47 }, { VK_UP, 0x48 }, { VK_PRIOR, 0x49 }, { VK_LEFT, 0x4B },
        { VK_RIGHT, 0x4D }, { VK_END, 0x4F }, { VK_DOWN, 0x50 }, { VK_NEXT, 0x51 },
        { VK_INSERT, 0x52 }, { VK_DELETE, 0x53 }, { VK_F11, 0x57 }, { VK_F12, 0x58 },
    };
    unsigned i;
    if (vk >= 'A' && vk <= 'Z')
        for (i = 0; i < sizeof row - 1; i++)
            if (row[i] == (char)vk)
                return (int)i + 0x10;
    if (vk >= '0' && vk <= '9')
        return vk == '0' ? 11 : (int)(vk - '1') + 2;
    if (vk >= VK_F1 && vk < VK_F11)
        return (int)(vk - VK_F1) + 0x3B;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (t[i][0] == vk)
            return t[i][1];
    return 0;
}
BOOL GuiSetHotKey(HWND h, WORD id, WORD key)
{
    static struct dm_key k[NHOT];
    static unsigned n;
    unsigned i, m;
    struct wnd *w = W(h);
    if (!w)
        return 0;
    for (i = m = 0; i < n; i++)
        if (k[i].id != id && !(id == 0xFFFF && !key))
            k[m++] = k[i];
    n = m;
    if (key) {
        if (n == NHOT || !code_of(key & 0xFF))
            return 0;
        k[n].code = (uint8_t)code_of(key & 0xFF);
        k[n].mods = (uint8_t)((key & 0x100 ? NKM_SHIFT : 0) | (key & 0x200 ? NKM_CTRL : 0) |
                              (key & 0x400 ? NKM_ALT : 0));
        k[n++].id = (uint16_t)id;
    }
    gui_journal = take;
    dsp_keys(top_of(w)->wid, k, n);
    return 1;
}

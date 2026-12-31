/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NOTEPAD: Editor im Fenster
 *
 *   NOTEPAD [DATEI]
 *
 * Texte bis 1 MB. Der Zeichensatz (DOS, Windows, UTF-8) und die Zeilenenden werden
 * beim Laden erkannt und beim Speichern beibehalten; steht etwas in der Datei, das
 * CP437 nicht kennt, laesst sie sich nur ansehen, damit nichts verlorengeht.
 *
 * Der Text liegt in einem Stueck mit einer Luecke an der letzten Aenderung. Was zu
 * sehen ist, steht Zelle fuer Zelle in cell[]; gezeichnet wird nur, was sich dort
 * aendert, beim Rollen schiebt die Karte. */
#include "fapi32.h"
#include "ui.h"
#include "uifile.h"
#include "../print/prn.h"
#include "../gui/help.h"

uint16_t cp437_uni(uint8_t c);          /* utf.c */
uint8_t uni_cp437(uint16_t u);

#define ME      1
#define MAXTEXT (1024 * 1024)
#define MAXR    100
#define MAXC    256
#define NONE    (-1)
static const char TITLE[] = "Editor";

static struct ui_win me;
static char *buf;                       /* Text, darin die Luecke */
static int cap, gap, gapn, len, nlines = 1;     /* nlines: Zeilen */
static int caret, anchor, goal = NONE;  /* anchor: anderes Ende der Auswahl */
static int top, top_pos, left, wide;    /* erste Zeile, ihre Stelle, erste Spalte */
static uint16_t cell[MAXR][MAXC];       /* Zeichen, 100h = ausgewaehlt */
static int cur_x = NONE, cur_y;         /* gemalte Schreibmarke */
static uint8_t active, dirty, locked, over;
static char file[FAPI_PATHLEN];
static struct ui_scroll sv, sh;
enum { DOS, WINDOWS, UTF8 };
static uint8_t set, lf_only;

/* --- Text ------------------------------------------------------------------- */

static char at(int i) { return buf[i < gap ? i : i + gapn]; }
static void gap_to(int p)
{
    while (gap > p) {
        gap--;
        buf[gap + gapn] = buf[gap];
    }
    while (gap < p) {
        buf[gap] = buf[gap + gapn];
        gap++;
    }
}
static int room(int n)                  /* Luecke mindestens n */
{
    unsigned a;
    int want = len + n + 16384 + len / 4;
    char *b;
    if (gapn >= n)
        return 1;
    a = DosAllocMem((unsigned)want);
    if (FAPI_FAILED(a))
        return 0;
    b = (char *)a;
    if (buf) {
        gap_to(len);
        memcpy(b, buf, (unsigned)len);
        DosFreeMem((unsigned)buf);
    }
    buf = b;
    cap = want;
    gap = len;
    gapn = cap - len;
    return 1;
}
static int line_start(int p)
{
    while (p && at(p - 1) != '\n')
        p--;
    return p;
}
static int line_end(int p)
{
    while (p < len && at(p) != '\n')
        p++;
    return p;
}
static int line_next(int p)             /* NONE = es gibt keine */
{
    p = line_end(p);
    return p < len ? p + 1 : NONE;
}
static int step(int col, char c) { return c == '\t' ? (col | 7) + 1 : col + 1; }
static int column(int p)
{
    int i, c = 0;
    for (i = line_start(p); i < p; i++)
        c = step(c, at(i));
    return c;
}
static int in_line(int p, int col)      /* Stelle in der Zeile ab p */
{
    int c = 0;
    for (; p < len && at(p) != '\n'; p++) {
        int n = step(c, at(p));
        if (n > col)
            return n - col < col - c ? p + 1 : p;
        c = n;
    }
    return p;
}

/* --- Rueckgaengig: was weg ist und wieviel dafuer kam, das Neueste hinten ------- */

#define LOG 65536
struct step_ { int pos, ins, del; uint8_t typed; };
static uint8_t *undo_log;
static int nlog;
static void remember(int pos, int del, int ins, int typed)
{
    struct step_ s;
    unsigned a;
    int i;
    if (!undo_log) {
        a = DosAllocMem(LOG);
        if (FAPI_FAILED(a))
            return;
        undo_log = (uint8_t *)a;
    }
    if (typed && !del && nlog) {        /* getippt: ein Wort ist ein Schritt */
        memcpy(&s, undo_log + nlog - sizeof s, sizeof s);
        if (s.typed && s.pos + s.ins == pos && at(pos - 1) > ' ') {
            s.ins += ins;
            memcpy(undo_log + nlog - sizeof s, &s, sizeof s);
            return;
        }
    }
    if (nlog + del + (int)sizeof s > LOG)
        nlog = 0;
    if (del + (int)sizeof s > LOG)
        return;                         /* zu gross: laesst sich nicht zuruecknehmen */
    for (i = 0; i < del; i++)
        undo_log[nlog++] = (uint8_t)at(pos + i);
    s = (struct step_){ pos, ins, del, (uint8_t)typed };
    memcpy(undo_log + nlog, &s, sizeof s);
    nlog += (int)sizeof s;
}

/* del Zeichen ab pos durch s ersetzen */
static int change(int pos, int del, const char *s, int n)
{
    int i;
    if (len - del + n > MAXTEXT || !room(n))
        return 0;
    gap_to(pos);
    for (i = 0; i < del; i++)
        nlines -= buf[gap + gapn + i] == '\n';
    gapn += del;
    len -= del;
    for (i = 0; i < n; i++) {
        nlines += s[i] == '\n';
        buf[gap++] = s[i];
    }
    gapn -= n;
    len += n;
    if (pos < top_pos)
        top = top_pos = 0;
    caret = anchor = pos + n;
    goal = NONE;
    return 1;
}
static void titled(void);
static int edit(int pos, int del, const char *s, int n, int typed)
{
    if (locked) {
        ui_message(&me, TITLE, "Diese Datei l\x84\xE1t sich nur ansehen.", UM_OK);
        return 0;
    }
    if (!del && !n)
        return 1;
    if (len - del + n > MAXTEXT || !room(n)) {
        ui_message(&me, TITLE, "Der Text wird zu gro\xE1.", UM_OK);
        return 0;
    }
    remember(pos, del, n, typed);
    change(pos, del, s, n);
    if (!dirty) {
        dirty = 1;
        titled();
    }
    return 1;
}
static void undo(void)
{
    struct step_ s;
    if (!nlog)
        return;
    memcpy(&s, undo_log + nlog - sizeof s, sizeof s);
    nlog -= (int)sizeof s + s.del;
    change(s.pos, s.ins, (const char *)undo_log + nlog, s.del);
}

/* --- Zeichnen ------------------------------------------------------------------- */

static int rows(void) { int r = sv.h / 16; return r > MAXR - 1 ? MAXR - 1 : r < 1 ? 1 : r; }
static int cols(void) { int c = sh.h / 8; return c > MAXC - 1 ? MAXC - 1 : c < 1 ? 1 : c; }

static void run(int r, int a, int b)    /* Zellen a bis b - 1 */
{
    char t[MAXC + 1];
    dsp_clip(ME, 0, UI_BAR, (unsigned)sh.h, (unsigned)sv.h);
    while (a < b) {
        int n = 0, sel = cell[r][a] & 0x100;
        while (a + n < b && (cell[r][a + n] & 0x100) == sel) {
            t[n] = (char)cell[r][a + n];
            n++;
        }
        t[n] = 0;
        dsp_text(ME, 4 + a * 8, UI_BAR + r * 16, t, sel ? look->pick_text : look->text,
                 sel ? look->pick : look->window);
        a += n;
    }
    dsp_clip(ME, 0, 0, 0, 0);
}
static void mark_off(void)              /* sie steht auf der Grenze zweier Zellen */
{
    int c = (cur_x - 3) / 8;
    if (cur_x == NONE)
        return;
    if (!c)
        dsp_fill(ME, 3, cur_y, 1, 16, look->window);
    run((cur_y - UI_BAR) / 16, c ? c - 1 : 0, c + 1);
    cur_x = NONE;
}
static void bars(int force)
{
    static struct ui_scroll wv, wh;
    int r = rows(), c = cols() - 1;
    sv.pos = top;
    sv.max = nlines - r > top ? nlines - r : top;
    sv.page = r;
    sv.line = 1;
    sh.across = 1;
    sh.pos = left;
    sh.max = wide - c > left ? wide - c : left;
    sh.page = c;
    sh.line = 8;
    if (force || wv.pos != sv.pos || wv.max != sv.max)
        ui_scroll_paint(ME, &sv);
    if (force || wh.pos != sh.pos || wh.max != sh.max)
        ui_scroll_paint(ME, &sh);
    if (force)
        dsp_fill(ME, sv.x, sh.y, UI_SB, UI_SB, look->face);
    wv = sv;
    wh = sh;
}
/* cell[] nachfuehren, Geaendertes malen */
static void update(int quiet)
{
    static uint16_t t[MAXC];
    int r, p = top_pos, a = caret < anchor ? caret : anchor, b = caret + anchor - a,
        n = cols() + 1, y = NONE, x = 0;
    if (!quiet)
        mark_off();
    for (r = 0; r <= rows(); r++) {
        int c = 0, i, k;
        for (i = 0; i < n; i++)
            t[i] = ' ';
        while (p != NONE && p <= len) {
            char ch = p < len ? at(p) : '\n';
            int to = ch == '\n' ? c + 1 : step(c, ch), s = p >= a && p < b ? 0x100 : 0;
            if (p == caret && r < rows()) {
                y = r;
                x = c - left;
            }
            for (i = c - left; i < to - left; i++)
                if (i >= 0 && i < n)
                    t[i] = (uint16_t)(s | (i > c - left || (uint8_t)ch < 32 ? ' ' : (uint8_t)ch));
            if (ch == '\n') {
                wide = c > wide ? c : wide;
                p = p < len ? p + 1 : NONE;
                break;
            }
            c = to;
            p++;
        }
        for (i = 0; i < n && t[i] == cell[r][i]; i++)
            ;
        for (k = n; k > i && t[k - 1] == cell[r][k - 1]; k--)
            ;
        if (i < k) {
            memcpy(cell[r] + i, t + i, (unsigned)(k - i) * 2);
            if (!quiet)
                run(r, i, k);
        }
    }
    if (quiet)
        return;
    bars(0);
    if (y != NONE && active && x >= 0 && x < n && a == b) {
        cur_x = 3 + x * 8;
        cur_y = UI_BAR + y * 16;
        dsp_fill(ME, cur_x, cur_y, 2, 16, look->text);
    }
}

/* Zeile n nach oben */
static void roll(int n)
{
    int was = top, d, r = rows(), i;
    n = n > nlines - 1 ? nlines - 1 : n;
    n = n < 0 ? 0 : n;
    if (n == was)
        return;
    if (n < was / 2)
        top = top_pos = 0;
    else if (nlines - n < n - top) {
        top = nlines - 1;
        top_pos = line_start(len);
    }
    for (; top < n; top++)
        top_pos = line_next(top_pos);
    for (; top > n; top--)
        top_pos = line_start(top_pos - 1);
    d = n - was;
    if (d >= r || d <= -r || dsp_more())
        return;
    mark_off();                         /* die Karte schiebt, was bleibt */
    if (d > 0) {
        dsp_copy(ME, 0, UI_BAR + d * 16, 0, UI_BAR, (unsigned)sh.h, (unsigned)((r - d) * 16));
        for (i = 0; i < r - d; i++)
            memcpy(cell[i], cell[i + d], sizeof cell[i]);
    } else {
        dsp_copy(ME, 0, UI_BAR, 0, UI_BAR - d * 16, (unsigned)sh.h, (unsigned)((r + d) * 16));
        for (i = r - 1; i >= -d; i--)
            memcpy(cell[i], cell[i + d], sizeof cell[i]);
    }
}
static void show(void)                  /* die Schreibmarke ins Bild */
{
    int n = top, p, c, w = cols() - 1;
    for (p = top_pos; p < caret; p++)
        n += at(p) == '\n';
    for (p = caret; p < top_pos; p++)
        n -= at(p) == '\n';
    if (n < top)
        roll(top - n > rows() ? n - rows() / 2 : n);
    else if (n >= top + rows())
        roll(n - top - rows() > rows() ? n - rows() / 2 : n - rows() + 1);
    c = column(caret);
    if (c < left)
        left = c > 8 ? c - 8 : 0;
    else if (c >= left + w)
        left = c - w + 8;
    update(0);
}
static void layout(void)
{
    sv.x = me.w - UI_SB;
    sv.y = UI_BAR;
    sv.h = me.h - UI_BAR - UI_SB;
    sh.y = me.h - UI_SB;
    sh.h = me.w - UI_SB;
}
static void paint(struct ui_win *u, int x, int y, int w, int h)
{
    int r, a = (x - 4) / 8, b = (x + w + 3) / 8 + 1, n;
    (void)u;
    layout();
    n = cols() + 1;
    cur_x = NONE;
    update(1);
    a = a < 0 ? 0 : a;
    b = b > n ? n : b;
    for (r = (y - UI_BAR) / 16 < 0 ? 0 : (y - UI_BAR) / 16; r <= rows() &&
         UI_BAR + r * 16 < y + h; r++)
        run(r, a, b);
    if (x + w > sv.x || y + h > sh.y)
        bars(1);
    update(0);
}

static void titled(void)
{
    char t[64];
    const char *n = file, *p;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == ':')
            n = p + 1;
    ui_copy(t, "Editor - ", sizeof t);
    ui_add(t, *n ? n : "Unbenannt", sizeof t);
    if (locked)
        ui_add(t, " (nur ansehen)", sizeof t);
    else if (dirty)
        ui_add(t, " *", sizeof t);
    dsp_title(ME, t);
}

/* --- Laden, Speichern -------------------------------------------------------------- */

static void complain(const char *a, const char *b)
{
    char t[FAPI_PATHLEN + 100];
    ui_copy(t, a, sizeof t);
    ui_add(t, b, sizeof t);
    ui_message(&me, TITLE, t, UM_OK);
}
static void fresh(void)
{
    gap = len = caret = anchor = top = top_pos = left = wide = nlog = 0;
    gapn = cap;
    nlines = 1;
    dirty = locked = lf_only = 0;
    set = DOS;
    goal = NONE;
}

/* ein Zeichen aus UTF-8: Laenge, 0 = kein UTF-8 */
static int utf8(const uint8_t *p, int n, uint32_t *u)
{
    int k = *p < 0xC2 ? 0 : *p < 0xE0 ? 1 : *p < 0xF0 ? 2 : *p < 0xF5 ? 3 : 0, i;
    if (*p < 0x80) {
        *u = *p;
        return 1;
    }
    if (!k || k >= n)
        return 0;
    *u = *p & (0x3F >> k);
    for (i = 1; i <= k; i++) {
        if ((p[i] & 0xC0) != 0x80)
            return 0;
        *u = *u << 6 | (p[i] & 0x3F);
    }
    return k + 1;
}
/* DOS oder Windows: wo liegen die Umlaute? */
static int guess(const uint8_t *p, int n)
{
    static const uint8_t dos[] = { 0x84, 0x94, 0x81, 0x8E, 0x99, 0x9A, 0xE1 },
                         win[] = { 0xE4, 0xF6, 0xFC, 0xC4, 0xD6, 0xDC, 0xDF };
    int i, k, d = 0, w = 0, high = 0, good = 1;
    uint32_t u;
    for (i = 0; i < n && good; i += k) {
        k = utf8(p + i, n - i, &u);
        good = k;
        high += k > 1;
    }
    if (good && high)
        return UTF8;
    for (i = 0; i < n; i++)
        for (k = 0; k < 7; k++) {
            d += p[i] == dos[k];
            w += p[i] == win[k];
        }
    return w > d ? WINDOWS : DOS;
}
static int load(const char *name)
{
    unsigned h = DosOpen(name), a, k;
    unsigned long size = 0, zero = 0;
    uint8_t *p, *d;
    int i, n, bad = 0, lf = 0, crlf = 0;
    uint32_t u;
    if (FAPI_FAILED(h)) {
        if (h != FAPI_ERR_NOFILE) {
            complain("Die Datei l\x84\xE1t sich nicht \x94" "ffnen:\n", name);
            return 0;
        }
        fresh();                        /* wie Notepad: anlegen beim Speichern */
        ui_copy(file, name, sizeof file);
        return 1;
    }
    size = 0xFFFFFFFFUL;
    if (DosSeek(h, &size) || DosSeek(h, &zero) || size > MAXTEXT) {
        DosClose(h);
        complain("Die Datei ist zu gro\xE1, der Editor nimmt bis 1 MB:\n", name);
        return 0;
    }
    a = DosAllocMem((unsigned)size + 1);
    if (FAPI_FAILED(a)) {
        DosClose(h);
        complain("Zu wenig Speicher f\x81r ", name);
        return 0;
    }
    p = d = (uint8_t *)a;
    for (n = 0; n < (int)size; n += (int)k) {
        k = DosRead(h, p + n, (unsigned)size - (unsigned)n);
        if (FAPI_FAILED(k) || !k)
            break;
    }
    DosClose(h);
    if (n < (int)size) {
        DosFreeMem(a);
        complain("Die Datei l\x84\xE1t sich nicht lesen:\n", name);
        return 0;
    }
    fresh();
    set = (uint8_t)guess(p, n);
    i = set == UTF8 && n > 2 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF ? 3 : 0;
    bad |= i;                           /* die Marke ginge beim Speichern verloren */
    while (i < n) {                     /* an Ort und Stelle, es wird nie laenger */
        uint8_t c = p[i];
        if (c == '\r' && i + 1 < n && p[i + 1] == '\n') {
            crlf++;
            i++;
            continue;
        }
        lf += c == '\n' && (!i || p[i - 1] != '\r');
        bad |= c == '\r' || !c;
        if (c == 26 && i == n - 1)      /* Strg+Z am Ende alter Dateien */
            break;
        if (c < 128 || set == DOS) {
            *d++ = c;
            i++;
            continue;
        }
        u = c;
        i += set == UTF8 ? utf8(p + i, n - i, &u) : 1;
        c = u < 0x10000 ? uni_cp437((uint16_t)u) : 0;
        bad |= !c || cp437_uni(c) != u;
        *d++ = c && cp437_uni(c) == u ? c : '?';
    }
    lf_only = lf && !crlf;
    bad |= lf && crlf ? 2 : 0;
    k = (unsigned)(d - p);
    if (!room((int)k + 1)) {
        DosFreeMem(a);
        complain("Zu wenig Speicher f\x81r ", name);
        *file = 0;
        return 0;
    }
    change(0, 0, (const char *)p, (int)k);
    DosFreeMem(a);
    caret = anchor = 0;
    ui_copy(file, name, sizeof file);
    if (bad & ~2) {
        locked = 1;
        ui_message(&me, TITLE, "Diese Datei enth\x84lt Zeichen, die der Editor nicht kennt.\n"
                   "Damit nichts verlorengeht, l\x84\xE1t sie sich nur ansehen.", UM_OK);
    }
    return 1;
}

static int put(unsigned h, uint8_t *b, int *n, int max)
{
    int k = *n;
    if (k < max)
        return 1;
    *n = 0;
    return !k || DosWrite(h, b, (unsigned)k) == (unsigned)k;
}
static int write_all(unsigned h)
{
    static uint8_t b[4096 + 8];
    int i, n = 0, good = 1;
    for (i = 0; i < len && good; i++) {
        uint8_t c = (uint8_t)at(i);
        uint16_t u = set == DOS ? c : cp437_uni(c);
        if (c == '\n' && !lf_only)
            b[n++] = '\r';
        if (u < 128 || set != UTF8)
            b[n++] = (uint8_t)(u < 256 ? u : '?');
        else if (u < 0x800) {
            b[n++] = (uint8_t)(0xC0 | u >> 6);
            b[n++] = (uint8_t)(0x80 | (u & 63));
        } else {
            b[n++] = (uint8_t)(0xE0 | u >> 12);
            b[n++] = (uint8_t)(0x80 | (u >> 6 & 63));
            b[n++] = (uint8_t)(0x80 | (u & 63));
        }
        good = put(h, b, &n, 4096);
    }
    return good && put(h, b, &n, 0);
}
/* erst daneben schreiben, dann tauschen: es gibt immer eine ganze Datei */
static int save_to(const char *name)
{
    char t[FAPI_PATHLEN];
    unsigned i, e = 0, h, r;
    int k;
    for (i = 0; name[i]; i++)
        if (name[i] == '\\' || name[i] == ':')
            e = i + 1;
    if (e + 13 > sizeof t) {
        complain("Der Name ist zu lang:\n", name);
        return 0;
    }
    if (set == WINDOWS)
        for (k = 0; k < len; k++)
            if (cp437_uni((uint8_t)at(k)) > 255) {
                if (ui_message(&me, TITLE, "Im Text sind Zeichen, die es im Zeichensatz\n"
                               "Windows nicht gibt. Als UTF-8 speichern?", UM_OKCANCEL) != UI_OK)
                    return 0;
                set = UTF8;
            }
    ui_copy(t, name, e + 1);
    ui_add(t, "$NOTEPAD.TMP", sizeof t);
    h = DosCreate(t);
    if (FAPI_FAILED(h)) {
        complain(h == FAPI_ERR_WP ? "Der Datentr\x84ger ist schreibgesch\x81tzt:\n"
                 : "Hier l\x84\xE1t sich nichts speichern:\n", name);
        return 0;
    }
    k = write_all(h);
    r = DosClose(h);
    if (!k || r) {
        DosDelete(t);
        complain("Nicht gespeichert, der Datentr\x84ger ist voll oder defekt:\n", name);
        return 0;
    }
    r = DosDelete(name);
    if (!r || r == FAPI_ERR_NOFILE) {
        r = DosMove(t, name);
        if (r) {                        /* der Text steht dann nur noch dort */
            complain("Der Text ist gesichert, aber unter diesem Namen:\n", t);
            return 0;
        }
    }
    if (r) {
        DosDelete(t);
        complain("Die Datei ist schreibgesch\x81tzt oder in Benutzung:\n", name);
        return 0;
    }
    if (file != name)
        ui_copy(file, name, sizeof file);
    dirty = locked = 0;
    titled();
    return 1;
}
static int save_as(void)
{
    char t[FAPI_PATHLEN];
    ui_copy(t, file, sizeof t);
    return ui_file_save(&me, t, sizeof t) && save_to(t);
}
static int save(void) { return *file && !locked ? save_to(file) : save_as(); }
static int may_go(void)                 /* 0 = abgebrochen */
{
    char t[FAPI_PATHLEN + 60];
    int r;
    if (!dirty)
        return 1;
    ui_copy(t, "Der Text ist ge\x84ndert:\n", sizeof t);
    ui_add(t, *file ? file : "Unbenannt", sizeof t);
    ui_add(t, "\n\nSpeichern?", sizeof t);
    r = ui_message(&me, TITLE, t, UM_YESNOCANCEL);
    return r == UI_NO || (r == UI_YES && save());
}

/* --- Bearbeiten ----------------------------------------------------------------------- */

static int sel_at(void) { return caret < anchor ? caret : anchor; }
static int sel_len(void) { return caret < anchor ? anchor - caret : caret - anchor; }

static int copy(void)                   /* Zeilenenden als CR LF; 0 = ging nicht */
{
    int i, n = 0, k = sel_at(), e = k + sel_len();
    unsigned a;
    char *d;
    if (k == e)
        return 1;
    for (i = k; i < e; i++)
        n += at(i) == '\n' ? 2 : 1;
    a = DosAllocMem((unsigned)n);
    if (!FAPI_FAILED(a)) {
        for (d = (char *)a, i = k; i < e; i++) {
            if (at(i) == '\n')
                *d++ = '\r';
            *d++ = at(i);
        }
        i = dsp_put_text((char *)a, (uint32_t)n);
        DosFreeMem(a);
        if (i)
            return 1;
    }
    complain("F\x81r die Zwischenablage ist das zu viel.", "");
    return 0;
}
static void paste(void)
{
    uint32_t n = dsp_get_text(0, 0), i, k = 0;
    unsigned a = n ? DosAllocMem(n) : 0;
    char *d = (char *)a;
    if (!n || FAPI_FAILED(a))
        return;
    n = dsp_get_text(d, n);
    for (i = 0; i < n; i++)
        if (d[i] != '\r' && d[i])
            d[k++] = d[i];
    edit(sel_at(), sel_len(), d, (int)k, 0);
    DosFreeMem(a);
}

static int out;                         /* Drucken: naechste Zeile, NONE = fertig */
static int out_line(char *b, int max)
{
    int i, e, n = 0;
    if (out == NONE)
        return -1;
    e = line_end(out);
    for (i = out; i < e && n < max; i++)
        if (at(i) != '\r')
            b[n++] = at(i);
    out = i < e ? i : line_next(out);   /* ueberlange Zeilen in Stuecken */
    if (out == len && len && at(len - 1) == '\n')
        out = NONE;                     /* hinter dem letzten Zeilenende steht nichts */
    return n;
}
static void print(void)
{
    out = 0;
    if (!prn_text(*file ? file : "Unbenannt", 0, out_line))
        complain("Drucken geht nicht. Ist der Drucker angeschlossen und auf der\nPlatte noch Platz?", "");
}

static int upper(char c)
{
    uint8_t u = (uint8_t)c;
    return u >= 'a' && u <= 'z' ? u - 32 : u == 0x84 ? 0x8E : u == 0x94 ? 0x99
           : u == 0x81 ? 0x9A : u;
}
static char what[80];
static struct ui_ctl find_c[] = {
    { .type = UT_LABEL, .x = 12, .y = 18, .w = 100, .h = 16, .text = "S&uchen nach:" },
    { .type = UT_EDIT, .id = 10, .x = 112, .y = 14, .w = 200, .h = 23, .text = what,
      .n = sizeof what },
    { .type = UT_CHECK, .id = 11, .x = 112, .y = 48, .w = 200, .h = 16,
      .text = "&Gro\xE1/klein beachten" },
    { .type = UT_BUTTON, .flags = UF_DEFAULT | UF_END, .id = UI_OK, .x = 328, .y = 12,
      .w = 110, .h = 26, .text = "Weitersuchen" },
    { .type = UT_BUTTON, .flags = UF_END, .id = UI_CANCEL, .x = 328, .y = 44, .w = 110,
      .h = 26, .text = "Abbrechen" },
};
static void find(int ask)
{
    int i, k, n, exact, from;
    if ((ask || !*what) && (ui_dialog(&me, "Suchen", 450, 82, find_c,
                                      sizeof find_c / sizeof *find_c, 0) != UI_OK))
        return;
    n = (int)ui_len(what);
    exact = find_c[2].value;
    from = sel_at() + sel_len();
    for (i = 0; n && i < len; i++) {    /* einmal herum */
        int p = from + i < len ? from + i : from + i - len;
        for (k = 0; k < n && p + k < len && (exact ? at(p + k) == what[k]
                                             : upper(at(p + k)) == upper(what[k])); k++)
            ;
        if (k == n) {
            anchor = p;
            caret = p + n;
            goal = NONE;
            return;
        }
    }
    if (n)
        complain("Nicht gefunden: ", what);
}
static void now(void)
{
    uint16_t v[2];
    char t[24], *p = t;
    int i;
    unsigned k[5];
    static const char sep[] = ": ..";
    DosGetDateTime(v);
    k[0] = v[1] >> 11;
    k[1] = v[1] >> 5 & 63;
    k[2] = v[0] & 31;
    k[3] = v[0] >> 5 & 15;
    k[4] = 1980U + (v[0] >> 9);
    for (i = 0; i < 5; i++) {
        if (i == 4) {
            *p++ = (char)('0' + k[4] / 1000);
            *p++ = (char)('0' + k[4] / 100 % 10);
        }
        *p++ = (char)('0' + k[i] / 10 % 10);
        *p++ = (char)('0' + k[i] % 10);
        if (i < 4)
            *p++ = sep[i];
    }
    edit(sel_at(), sel_len(), t, (int)(p - t), 0);
}

/* --- Menue ------------------------------------------------------------------------------- */

enum { M_NEW = 1, M_OPEN, M_SAVE, M_SAVEAS, M_END, M_UNDO, M_CUT, M_COPY, M_PASTE, M_DEL,
       M_ALL, M_TIME, M_FIND, M_NEXT, M_INFO, M_PRINT, M_PRSET, M_HELP, M_SET };
static struct ui_item file_m[] = {
    { "&Neu", M_NEW, 0 }, { "&\x99" "ffnen...\tStrg+O", M_OPEN, 0 },
    { "&Speichern\tStrg+S", M_SAVE, 0 }, { "Speichern &unter...", M_SAVEAS, 0 }, { 0, 0, 0 },
    { "&Drucken\tStrg+P", M_PRINT, 0 }, { "Drucker &einrichten...", M_PRSET, 0 }, { 0, 0, 0 },
    { "&Beenden\tAlt+F4", M_END, 0 },
}, edit_m[] = {
    { "&R\x81" "ckg\x84ngig\tStrg+Z", M_UNDO, 0 }, { 0, 0, 0 },
    { "&Ausschneiden\tStrg+X", M_CUT, 0 }, { "&Kopieren\tStrg+C", M_COPY, 0 },
    { "&Einf\x81gen\tStrg+V", M_PASTE, 0 }, { "&L\x94schen\tEntf", M_DEL, 0 }, { 0, 0, 0 },
    { "Alles &markieren\tStrg+A", M_ALL, 0 }, { "Uhrzeit/&Datum\tF5", M_TIME, 0 },
}, find_m[] = {
    { "&Suchen...\tStrg+F", M_FIND, 0 }, { "&Weitersuchen\tF3", M_NEXT, 0 },
}, set_m[] = {
    { "&DOS", M_SET + DOS, 0 }, { "&Windows", M_SET + WINDOWS, 0 }, { "&UTF-8", M_SET + UTF8, 0 },
}, help_m[] = {
    { "&Inhalt\tF1", M_HELP, 0 }, { 0, 0, 0 }, { "I&nfo...", M_INFO, 0 },
};
static struct ui_menu menu[] = {
    { "&Datei", file_m, 9 }, { "&Bearbeiten", edit_m, 9 }, { "&Suchen", find_m, 2 },
    { "&Zeichensatz", set_m, 3 }, { "&Hilfe", help_m, 3 },
};
static void menus(void)
{
    int s = sel_len() ? 0 : UI_GRAY, i;
    edit_m[0].flags = nlog && !locked ? 0 : UI_GRAY;
    edit_m[2].flags = edit_m[5].flags = locked ? UI_GRAY : (uint8_t)s;
    edit_m[3].flags = (uint8_t)s;
    edit_m[4].flags = locked ? UI_GRAY : 0;
    for (i = 0; i < 3; i++)
        set_m[i].flags = i == set ? UI_CHECK : 0;
}
static void command(struct ui_win *u, unsigned id)
{
    char t[FAPI_PATHLEN] = "";
    (void)u;
    switch (id) {
    case M_NEW:
        if (may_go()) {
            fresh();
            *file = 0;
        }
        break;
    case M_OPEN:
        if (may_go() && ui_file(&me, "\x99" "ffnen", "", t, sizeof t))
            load(t);
        break;
    case M_SAVE: save(); break;
    case M_SAVEAS: save_as(); break;
    case M_PRINT: print(); break;
    case M_PRSET:
        if (FAPI_FAILED(DosExecPgm("C:\\DOS\\CONTROL.EXE DRUCKER", EXEC_DETACH)))
            complain("Die Systemsteuerung startet nicht.", "");
        break;
    case M_END:
        if (may_go())
            DosExit(0);
        break;
    case M_UNDO: undo(); break;
    case M_CUT:
        if (copy())
            edit(sel_at(), sel_len(), "", 0, 0);
        break;
    case M_COPY: copy(); break;
    case M_PASTE: paste(); break;
    case M_DEL: edit(sel_at(), sel_len(), "", 0, 0); break;
    case M_ALL:
        anchor = 0;
        caret = len;
        break;
    case M_TIME: now(); break;
    case M_FIND: find(1); break;
    case M_NEXT: find(0); break;
    case M_HELP:
        if (!help_topic(HLP_NOTEPAD))
            complain("Die Hilfe (WINHELP.EXE) startet nicht.", "");
        break;
    case M_INFO:
        ui_message(&me, "Info", "Editor von AT-DOS " ATDOS_VER "\n\nTexte bis 1 MB. Den "
                   "Zeichensatz erkennt er beim \x99" "ffnen selbst.", UM_OK);
        break;
    default:
        if (id >= M_SET && id <= M_SET + UTF8 && set != id - M_SET && !locked) {
            set = (uint8_t)(id - M_SET);        /* so wird gespeichert */
            dirty = 1;
        }
    }
    titled();
    show();
    menus();
}

/* --- Tasten und Maus ------------------------------------------------------------------------ */

static int word_char(char c) { return (uint8_t)c >= 128 || c == '_' || (c >= '0' && c <= '9') ||
                                      (upper(c) >= 'A' && upper(c) <= 'Z'); }
static void to(int p, int keep)
{
    caret = p < 0 ? 0 : p > len ? len : p;
    if (!keep)
        anchor = caret;
}
static void vertical(int n, int keep)   /* n Zeilen weiter, Spalte bleibt */
{
    int p = line_start(caret), q = NONE;
    if (goal == NONE)
        goal = column(caret);
    for (; n < 0 && p; n++)
        p = line_start(p - 1);
    for (; n > 0 && (q = line_next(p)) != NONE; n--)
        p = q;
    to(in_line(p, goal), keep);
}
static void key(const struct de *e)
{
    int k = UI_CODE(e), c = UI_CHAR(e), shift = e->mods & NKM_SHIFT, ctrl = e->mods & NKM_CTRL,
        p = caret, g = NONE;
    char ch;
    if (!UI_DOWN(e))
        return;
    if (e->mods & NKM_ALT) {
        if (k == UK_BACK)
            command(&me, M_UNDO);
        return;
    }
    if (ctrl && !(e->mods & NKM_ALTGR)) {
        static const struct { uint8_t c, id; } t[] = { { 26, M_UNDO }, { 24, M_CUT },
            { 3, M_COPY }, { 22, M_PASTE }, { 1, M_ALL }, { 15, M_OPEN }, { 19, M_SAVE },
            { 6, M_FIND }, { 16, M_PRINT } };
        unsigned i;
        if (e->w == NKK_BREAK)
            c = 3;
        for (i = 0; i < sizeof t / sizeof *t; i++)
            if (c == t[i].c) {
                command(&me, t[i].id);
                return;
            }
    }
    switch (k) {
    case UK_F(1):
        command(&me, M_HELP);
        return;
    case UK_LEFT:
        if (sel_len() && !shift)
            p = sel_at();
        else {
            p -= p > 0;
            while (ctrl && p && !word_char(at(p)))
                p--;
            while (ctrl && p && word_char(at(p - 1)))
                p--;
        }
        to(p, shift);
        break;
    case UK_RIGHT:
        if (sel_len() && !shift)
            p = sel_at() + sel_len();
        else {
            while (ctrl && p < len && word_char(at(p)))
                p++;
            p++;
            while (ctrl && p < len && !word_char(at(p)))
                p++;
        }
        to(p, shift);
        break;
    case UK_UP: case UK_DOWN: case UK_PGUP: case UK_PGDN: {
        int n = k == UK_UP ? -1 : k == UK_DOWN ? 1 : k == UK_PGUP ? 1 - rows() : rows() - 1;
        vertical(n, shift);
        g = goal;
        break;
    }
    case UK_HOME: to(ctrl ? 0 : line_start(p), shift); break;
    case UK_END: to(ctrl ? len : line_end(p), shift); break;
    case UK_BACK:
        if (sel_len())
            edit(sel_at(), sel_len(), "", 0, 0);
        else if (p)
            edit(p - 1, 1, "", 0, 0);
        break;
    case UK_DEL:
        if (sel_len()) {
            if (shift)
                copy();
            edit(sel_at(), sel_len(), "", 0, 0);
        } else if (p < len)
            edit(p, 1, "", 0, 0);
        break;
    case 0x52:                          /* Einfg */
        command(&me, shift ? M_PASTE : ctrl ? M_COPY : 0);
        return;
    case UK_ENTER: edit(sel_at(), sel_len(), "\n", 1, 0); break;
    case UK_F(3): command(&me, M_NEXT); return;
    case UK_F(5): command(&me, M_TIME); return;
    default:
        if (k == UK_TAB)
            c = 9;
        if ((c < 32 && c != 9) || c == 127 || (ctrl && !(e->mods & NKM_ALTGR)))
            return;
        ch = (char)c;
        edit(sel_at(), sel_len(), &ch, 1, 1);
    }
    goal = g;
    if (!dsp_more())                    /* Tasten in Folge: nur das letzte Bild */
        show();
    else
        over = 1;
    menus();
}

static void moved(void *p)
{
    (void)p;
    left = sh.pos;
    roll(sv.pos);
    update(0);
}
static int hit(int x, int y)
{
    int r = y < UI_BAR ? 0 : (y - UI_BAR) / 16, p = top_pos, q;
    r = r > rows() ? rows() : r;
    for (; r && (q = line_next(p)) != NONE; r--)
        p = q;
    if (r)                              /* unter der letzten Zeile */
        return len;
    return in_line(p, left + (x < 4 ? 0 : (x - 4) / 8));
}
static void context(int x, int y)
{
    static struct ui_item m[4];
    static const struct ui_menu all = { "", m, 4 };
    unsigned i, id;
    for (i = 0; i < 4; i++)
        m[i] = edit_m[2 + i];
    id = ui_menu_at(&me, x, y, &all, 0);
    if (id)
        command(&me, id);
}
static void mouse(struct de *e)
{
    int wheel = (int16_t)e->w, p;
    if (wheel) {
        p = top - 3 * wheel;
        p = p > nlines - rows() ? nlines - rows() : p;
        if (p > top || wheel > 0)
            roll(p);
        update(0);
    }
    if (!e->h)
        return;
    if (e->x >= sv.x && e->y < sh.y) {
        if (e->h & 1)
            ui_scroll_mouse(&me, &sv, e, moved, 0);
        return;
    }
    if (e->y >= sh.y) {
        if (e->h & 1 && e->x < sv.x)
            ui_scroll_mouse(&me, &sh, e, moved, 0);
        return;
    }
    goal = NONE;
    p = hit(e->x, e->y);
    if (e->h & 2) {
        if (p < sel_at() || p > sel_at() + sel_len())
            to(p, 0);
        update(0);
        menus();
        context(e->x, e->y);
        return;
    }
    if (!(e->h & 1))
        return;
    if (ui_double(e)) {                 /* ein Wort */
        int a = p, b = p;
        while (a && word_char(at(a - 1)))
            a--;
        while (b < len && word_char(at(b)))
            b++;
        anchor = a;
        caret = b;
        update(0);
        return;
    }
    to(p, e->mods & NKM_SHIFT);
    update(0);
    while (ui_track(&me, e)) {
        if (dsp_more())
            continue;
        if (e->y < UI_BAR)
            roll(top - 1);
        else if (e->y >= sh.y && top + rows() < nlines)
            roll(top + 1);
        to(hit(e->x, e->y), 1);
        update(0);
    }
    menus();
}

static void event(struct ui_win *u, struct de *e)
{
    (void)u;
    switch (e->type) {
    case DE_FOCUS:
        active = (uint8_t)e->w;
        update(0);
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
        if (may_go())
            DosExit(0);
        dsp_stay(ME);
        show();
    }
    if (over && !dsp_more()) {
        over = 0;
        show();
    }
}

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *a = args;
    struct de e;
    unsigned n;

    dsp_start();
    ui_next(&e, NK_FOREVER);            /* DE_SCREEN */
    if (!room(1))
        DosExit(1);
    DosGetArgs(args);
    while (*a == ' ')
        a++;
    if (*a == '"')
        a++;
    for (n = ui_len(a); n && (a[n - 1] == ' ' || a[n - 1] == '"'); n--)
        a[n - 1] = 0;
    me.id = ME;
    me.w = 80 * 8 + UI_SB + 8;
    me.h = UI_BAR + 25 * 16 + UI_SB;
    if (me.w + 20 > e.w)
        me.w = e.w - 20;
    if (me.h + 48 > e.h)
        me.h = e.h - 48;
    me.menu = menu;
    me.nmenu = sizeof menu / sizeof *menu;
    me.paint = paint;
    me.command = command;
    me.event = event;
    layout();
    menus();
    update(1);
    ui_open(&me, DC_ROLE + 5, DW_SIZEABLE, TITLE, 0, 0, 0);
    if (*a)
        load(a);
    titled();
    menus();
    for (;;) {
        ui_next(&e, NK_FOREVER);
        ui_dispatch(&e);
    }
}

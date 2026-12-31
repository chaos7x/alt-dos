/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Seitendatei schreiben und einreihen (include/page.h) */
#include "../gui/gi.h"
#include "prn.h"

static char path[FAPI_PATHLEN], port[32], title[64];
static uint8_t buf[4096];
static unsigned fh, n;
static uint8_t is_open, bad;

static void flush(void)
{
    if (n && !bad && DosWrite(fh, buf, n) != n)
        bad = 1;
    n = 0;
}
void pg_more(const void *p, unsigned len)
{
    const uint8_t *s = p;
    while (len) {
        unsigned k = sizeof buf - n;
        k = k > len ? len : k;
        memcpy(buf + n, s, k);
        n += k;
        s += k;
        len -= k;
        if (n == sizeof buf)
            flush();
    }
}
void pg_rec(unsigned type, unsigned a, int x, int y, int w, int h, uint32_t fg, uint32_t bg,
            const void *p, unsigned len)
{
    static const uint8_t zero[4];
    struct pgf_rec r = { (uint16_t)type, (uint16_t)a, len, x, y, w, h, fg, bg };
    if (!is_open)
        return;
    pg_more(&r, sizeof r);
    if (p) {
        pg_more(p, len);
        pg_more(zero, -len & 3);
    }
}
void pg_font(const char *face, unsigned em, unsigned bold, unsigned ital, unsigned line)
{
    struct pgf_font f;
    memset(&f, 0, sizeof f);
    s_cpy(f.face, face, sizeof f.face);
    f.em = (uint16_t)em;
    f.bold = bold != 0;
    f.ital = ital != 0;
    f.line = (uint8_t)line;
    pg_rec(PGF_FONT, 0, 0, 0, 0, 0, 0, 0, &f, sizeof f);
}
/* wo PRINT und die Warteschlange liegen (apps/printq.h) */
static void sys_path(char *d, const char *name)
{
    char c[FAPI_PATHLEN];
    s_cpy(d, "C:\\DOS\\", FAPI_PATHLEN);
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", c, sizeof c)) && c[1] == ':')
        d[0] = lib_up(c[0]);
    s_cpy(d + 7, name, FAPI_PATHLEN - 7);
}
/* Gibt es den Anschluss? LPT und COM oeffnet lib_com_open, alles andere ist eine Datei;
 * belegt heisst, dass PRINT gerade darauf druckt. Sonst verschwaende der
 * Auftrag still, weil PRINT im Hintergrund niemandem Bescheid geben kann. */
static int there(const char *name)
{
    extern int lib_com_open(const char *name, unsigned *h);
    char t[16];
    unsigned i, h;
    for (i = 0; name[i] && name[i] != ':' && i < sizeof t - 1; i++)
        t[i] = name[i];
    t[i] = 0;
    if (!lib_com_open(t, &h))
        return 1;
    if (!FAPI_FAILED(h))
        DosClose(h);
    return !FAPI_FAILED(h) || h == FAPI_ERR_INUSE;
}

int pg_open(const struct prn_set *s, const char *t, int ansi)
{
    struct pgf_head h;
    unsigned i, k;
    if (is_open || !there(s->port))
        return 0;
    sys_path(path, "SYSTEM\\SPOOL");
    DosMkDir(path);                     /* gibt es meistens schon */
    k = (unsigned)s_len(path);
    s_cpy(path + k, "\\~SPL0000.TMP", (int)(sizeof path - k));
    for (i = 1; i < 10000; i++) {       /* eine, die es nicht gibt */
        path[k + 5] = (char)('0' + i / 1000);
        path[k + 6] = (char)('0' + i / 100 % 10);
        path[k + 7] = (char)('0' + i / 10 % 10);
        path[k + 8] = (char)('0' + i % 10);
        fh = DosOpen(path);
        if (!FAPI_FAILED(fh))
            DosClose(fh);
        else if (fh == FAPI_ERR_NOFILE) {
            fh = DosCreate(path);
            if (!FAPI_FAILED(fh))
                break;
            if (fh != FAPI_ERR_INUSE)
                return 0;
        } else if (fh != FAPI_ERR_INUSE)
            return 0;
    }
    if (i == 10000)
        return 0;
    is_open = 1;
    bad = 0;
    n = 0;
    s_cpy(port, s->port, sizeof port);
    memset(&h, 0, sizeof h);
    memcpy(h.magic, PGF_MAGIC, sizeof h.magic);
    h.size = sizeof h;
    s_cpy(h.printer, s->d->name, sizeof h.printer);
    s_cpy(h.title, t && *t ? t : "Dokument", sizeof h.title);
    if (ansi)
        s_cpy(h.title, plain(h.title), sizeof h.title);
    for (i = 0; h.title[i]; i++)        /* trennt in PRINT.QUE und der Befehlszeile */
        if (h.title[i] == '|' || h.title[i] == '"')
            h.title[i] = '\'';
    s_cpy(title, h.title, sizeof title);
    h.orient = (uint16_t)s->orient;
    h.paper = (uint16_t)s->paper;
    h.dpi = (uint16_t)s->dpi;
    h.copies = (uint16_t)s->copies;
    h.color = (uint16_t)s->color;
    h.ansi = ansi != 0;
    pg_more(&h, sizeof h);
    return 1;
}
int pg_bad(void) { return bad; }
int pg_close(int ok)
{
    char cmd[2 * FAPI_PATHLEN];
    unsigned i;
    if (!is_open)
        return 0;
    if (ok)
        pg_rec(PGF_END, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    flush();
    is_open = 0;
    if (DosClose(fh))                   /* Platte voll zeigt sich manchmal erst hier */
        bad = 1;
    if (ok && !bad) {
        /* PRINT /D:LPT1 /N:"Titel" Datei; den Rest weiss es */
        sys_path(cmd, "PRINT.EXE /D:");
        i = (unsigned)s_len(cmd);
        s_cpy(cmd + i, port, 32);
        i = (unsigned)s_len(cmd);
        if (cmd[i - 1] == ':')
            i--;
        s_cpy(cmd + i, " /N:\"", 8);
        s_cpy(cmd + s_len(cmd), title, sizeof title);
        s_cpy(cmd + s_len(cmd), "\" ", 4);
        s_cpy(cmd + s_len(cmd), path, sizeof path);
        if (!DosExecPgm(cmd, EXEC_DETACH))
            return 1;
    }
    DosDelete(path);
    return 0;
}

/* --- Fliesstext --- */

static struct {
    int cw, lh, x, top, foot, y, page;  /* y: naechste Zeile */
    int w;
    const char *name;
} tx;

static void put(int x, int y, const char *s, int k)
{
    if (k > 0)
        pg_rec(PGF_TEXT, 0, x, y, k * tx.cw, tx.lh, 0, PGF_NONE, s, (unsigned)k);
}
static void mid(int y, const char *s)
{
    int k = s_len(s);
    put((tx.w - k * tx.cw) / 2, y, s, k);
}
static void page_end(void)
{
    char b[20] = "Seite ", d[8];
    int i = 0, k = 6, v = tx.page;
    if (!v)
        return;
    do
        d[i++] = (char)('0' + v % 10);
    while (v /= 10);
    while (i)
        b[k++] = d[--i];
    b[k] = 0;
    mid(tx.foot, b);
    pg_rec(PGF_ENDPAGE, 0, 0, 0, 0, 0, 0, 0, 0, 0);
}
static void line(const char *s, int k, unsigned em)
{
    if (!tx.page || tx.y + tx.lh > tx.foot - tx.lh) {
        page_end();
        tx.page++;
        pg_rec(PGF_PAGE, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        pg_font("AT Mono", em, 0, 0, 0);
        mid(tx.top, tx.name);
        tx.y = tx.top + 2 * tx.lh;
    }
    put(tx.x, tx.y, s, k);
    tx.y += tx.lh;
}
int prn_text(const char *t, int ansi, int (*next)(char *b, int max))
{
    struct prn_set s;
    static char in[1024], l[256];
    const char *p;
    int len, i, j, k, col, max;
    unsigned em;

    prn_load(&s, 0);
    if (!pg_open(&s, t, ansi))
        return 0;
    memset(&tx, 0, sizeof tx);
    for (p = tx.name = t; *p; p++)
        if (*p == '\\' || *p == ':')
            tx.name = p + 1;
    em = (s.dpi * 10 + 36) / 72;
    tx.cw = (int)(em * 3 + 2) / 5;      /* so breit ist dort jedes Zeichen */
    tx.lh = (int)em * 23 / 20;
    tx.w = (int)s.w;
    tx.x = (int)(s.dpi * 3 / 4 - s.ox);         /* 3/4 Zoll vom Blattrand */
    tx.top = (int)(s.dpi * 3 / 4 - s.oy);
    tx.foot = (int)s.h - tx.top - tx.lh;
    max = (tx.w - 2 * tx.x) / tx.cw;
    max = max > (int)sizeof l ? (int)sizeof l : max;
    while (!bad && (len = next(in, sizeof in)) >= 0) {
        for (i = col = 0; i < len; i++) {
            if (col == max) {           /* passt nicht: hinter einem Wort trennen */
                for (k = in[i] == ' ' ? max : max - 1; k > max / 2 && l[k - 1] != ' '; k--)
                    ;
                k = k > max / 2 ? k : max;
                line(l, k, em);
                col = max - k;
                for (j = 0; j < col; j++)
                    l[j] = l[k + j];
                if (!col && in[i] == ' ')
                    continue;           /* das Leerzeichen steht fuer den Umbruch */
            }
            if (in[i] != '\t')
                l[col++] = in[i];
            else
                do
                    l[col++] = ' ';
                while (col & 7 && col < max);
        }
        line(l, col, em);
    }
    page_end();
    return pg_close(tx.page != 0);
}

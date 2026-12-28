/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: INI-Dateien, Zwischenablage, Programme starten */
#include "gi.h"
#include "../prog/run.h"

/* --- INI-Dateien (C:\DOS, CP437) --------------------------------------------------------- */

WORD GuiGetWindowsDirectory(char *buf, WORD n)
{
    if (FAPI_FAILED(DosGetEnv("WINDIR", buf, n)) || !*buf)
        s_cpy(buf, "C:\\DOS", (int)n);
    return (WORD)s_len(buf);
}
static void ini_name(char *p, const char *file, int max)
{
    const char *s;
    int n;
    for (s = file; *s && *s != '\\' && *s != ':'; s++)
        ;
    if (*s) {
        s_cpy(p, file, max);
        return;
    }
    GuiGetWindowsDirectory(p, (WORD)max);
    n = s_len(p);
    p[n++] = '\\';
    s_cpy(p + n, file, max - n);
}
static char *ini_read(const char *file, int more, int *len)
{
    char p[260];
    unsigned h, n, max = 4096;
    char *b, *t;
    ini_name(p, file, sizeof p);
    *len = 0;
    b = GuiAlloc(max + (unsigned)more + 1);
    h = DosOpen(p);
    if (FAPI_FAILED(h) || !b)
        return b;
    for (;;) {
        n = DosRead(h, b + *len, max - (unsigned)*len);
        if (FAPI_FAILED(n) || !n)
            break;
        *len += (int)n;
        if ((unsigned)*len == max) {
            max *= 2;
            t = max > 1024 * 1024 ? 0 : GuiRealloc(b, max + (unsigned)more + 1);
            if (!t)
                break;
            b = t;
        }
    }
    DosClose(h);
    b[*len] = 0;
    return b;
}
static int same(const char *a, int n, const char *b)    /* ohne Gross und klein */
{
    int i;
    while (n && (a[n - 1] == ' ' || a[n - 1] == '\t'))
        n--;
    for (i = 0; i < n && b[i] && upc(a[i]) == upc(b[i]); i++)
        ;
    return i == n && !b[i];
}
/* Zeile ab p: Ende ohne CR LF, *next = die naechste */
static int line(const char *b, int len, int p, int *next)
{
    int e = p;
    while (e < len && b[e] != '\r' && b[e] != '\n')
        e++;
    *next = e;
    while (*next < len && (b[*next] == '\r' || b[*next] == '\n'))
        if (b[(*next)++] == '\n')
            break;
    return e;
}
/* Abschnitt: *from = erste Zeile darin, *to = Ende; 0 = keiner */
static int section(const char *b, int len, const char *sec, int *from, int *to)
{
    int p = 0, n, e, in = 0;
    while (p < len) {
        e = line(b, len, p, &n);
        if (b[p] == '[') {
            int k = p + 1;
            if (in) {
                *to = p;
                return 1;
            }
            while (k < e && b[k] != ']')
                k++;
            if (same(b + p + 1, k - p - 1, sec)) {
                in = 1;
                *from = n;
            }
        }
        p = n;
    }
    *to = len;
    return in;
}
int GuiGetProfile(const char *file, const char *sec, const char *key, const char *def, char *buf, int n)
{
    int len, a, z, e, nx, o = 0;
    char *b = ini_read(file, 0, &len);
    if (n <= 0) {
        GuiFree(b);
        return 0;
    }
    s_cpy(buf, def, n);
    if (b && section(b, len, sec, &a, &z)) {
        if (!key)
            *buf = 0;
        for (; a < z; a = nx) {
            int q;
            e = line(b, len, a, &nx);
            for (q = a; q < e && b[q] != '='; q++)
                ;
            if (q == e || b[a] == ';')
                continue;
            if (!key) {                 /* Liste der Namen */
                if (o + q - a + 2 > n)
                    break;
                memcpy(buf + o, b + a, (unsigned)(q - a));
                o += q - a;
                buf[o++] = 0;
            } else if (same(b + a, q - a, key)) {
                q++;
                while (q < e && b[q] == ' ')
                    q++;
                b[e] = 0;
                if (e - q > 1 && (b[q] == '"' || b[q] == '\'') && b[e - 1] == b[q]) {
                    b[e - 1] = 0;
                    q++;
                }
                s_cpy(buf, b + q, n);
                break;
            }
        }
        if (!key)
            buf[o] = 0;
    }
    GuiFree(b);
    return key ? s_len(buf) : o;
}
WORD GuiGetProfileInt(const char *file, const char *sec, const char *key, int def)
{
    char b[24], *s = b;
    int v = 0, neg = 0;
    if (!GuiGetProfile(file, sec, key, "", b, sizeof b))
        return (WORD)def;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + *s++ - '0';
    return (WORD)(neg ? -v : v);
}
BOOL GuiWriteProfile(const char *file, const char *sec, const char *key, const char *val)
{
    char p[260], *b, *t;
    int len, a, z, e, nx, o = 0, more = s_len(sec) + s_len(key) + s_len(val) + 16, cut_a = -1, cut_z = 0;
    unsigned h, n;
    b = ini_read(file, 0, &len);
    t = b ? GuiAlloc((unsigned)(len + more)) : 0;
    if (!t) {
        GuiFree(b);
        return 0;
    }
#define ADD(s, k) (memcpy(t + o, s, (unsigned)(k)), o += (int)(k))
    if (!section(b, len, sec, &a, &z)) {
        ADD(b, len);
        if (key && val) {
            if (len && b[len - 1] != '\n')
                ADD("\r\n", 2);
            ADD("[", 1);
            ADD(sec, s_len(sec));
            ADD("]\r\n", 3);
            a = z = len;
            cut_a = cut_z = len;
        }
    } else if (!key) {                  /* ganzer Abschnitt weg */
        while (a > 0 && b[a - 1] != '[')
            a--;
        ADD(b, a - 1);
        ADD(b + z, len - z);
    } else {
        for (; a < z; a = nx) {
            int q;
            e = line(b, len, a, &nx);
            for (q = a; q < e && b[q] != '='; q++)
                ;
            if (q < e && same(b + a, q - a, key)) {
                cut_a = a;
                cut_z = nx;
                break;
            }
        }
        if (cut_a < 0) {                /* ans Ende, vor Leerzeilen */
            for (cut_a = z; cut_a > 1 && b[cut_a - 1] == '\n' &&
                 (b[cut_a - 2] == '\n' || (cut_a > 2 && b[cut_a - 2] == '\r' && b[cut_a - 3] == '\n'));)
                cut_a -= b[cut_a - 2] == '\r' ? 2 : 1;
            cut_z = cut_a;
        }
        ADD(b, cut_a);
        if (val && cut_a && b[cut_a - 1] != '\n')
            ADD("\r\n", 2);
    }
    if (key && val && cut_a >= 0) {
        ADD(key, s_len(key));
        ADD("=", 1);
        ADD(val, s_len(val));
        ADD("\r\n", 2);
    }
    if (cut_a >= 0)
        ADD(b + cut_z, len - cut_z);
#undef ADD
    a = o == len;
    for (e = 0; a && e < len; e++)
        a = t[e] == b[e];
    n = (unsigned)o;
    if (!a) {                           /* nur schreiben, was neu ist */
        ini_name(p, file, sizeof p);
        h = DosCreate(p);
        if (!FAPI_FAILED(h)) {
            n = DosWrite(h, t, (unsigned)o);
            DosClose(h);
        } else
            n = ~0U;
    }
    GuiFree(b);
    GuiFree(t);
    return n == (unsigned)o;
}

/* --- Zwischenablage: Text ------------------------------------------------------------------ */

BOOL GuiOpenClipboard(HWND h) { (void)h; return 1; }
BOOL GuiCloseClipboard(void) { return 1; }
BOOL GuiEmptyClipboard(void) { return 1; }
BOOL GuiSetClipboardData(WORD fmt, const void *p, WORD n)
{
    const char *s = p;
    unsigned k;
    if (fmt != CF_TEXT && fmt != CF_OEMTEXT)
        return 0;
    for (k = 0; k < n && s[k]; k++)
        ;
    return dsp_put_text(s, k);
}
DWORD GuiGetClipboardSize(WORD fmt)
{
    uint32_t n = fmt == CF_TEXT || fmt == CF_OEMTEXT ? dsp_get_text(0, 0) : 0;
    return n ? n + 1 : 0;
}
BOOL GuiIsClipboardFormatAvailable(WORD fmt) { return GuiGetClipboardSize(fmt) != 0; }

/* --- Programme ------------------------------------------------------------------------------- */

/* run.c spricht mit prog/ui.c; hier genuegen vier kleine Teile davon */
unsigned ui_len(const char *s) { return (unsigned)s_len(s); }
void ui_copy(char *d, const char *s, unsigned max) { s_cpy(d, s, (int)max); }
void ui_add(char *d, const char *s, unsigned max)
{
    unsigned n = (unsigned)s_len(d);
    s_cpy(d + n, s, (int)(max - n));
}
int ui_message(struct ui_win *o, const char *title, const char *text, int kind)
{
    (void)kind;
    GuiMessageBox(h_active, text, title, MB_OK | MB_ICONEXCLAMATION);
    (void)o;
    return UI_OK;
}
WORD GuiExecDir(const char *cmd, WORD show, const char *dir)
{
    struct ui_win u;
    char t[64];
    memset(&u, 0, sizeof u);
    u.id = W(h_active) ? top_of(W(h_active))->wid : 0;
    run_word(cmd, t, sizeof t);
    /* Fehler hat run_start schon gemeldet */
    return run_start(&u, "Programm starten", t, cmd, dir ? dir : "",
                     show == SW_SHOWMINIMIZED || show == SW_MINIMIZE || show == 7) ? 33 : 0;
}
WORD GuiWinExec(const char *cmd, WORD show) { return GuiExecDir(cmd, show, ""); }
void GuiMessageBeep(WORD type) { (void)type; }
BOOL GuiExitWindows(void)
{
    dsp_end(0, 0);
    return 1;
}

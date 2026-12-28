/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: INI-Dateien, Zwischenablage, Programme starten */
#include "gi.h"
#include "../prog/run.h"

/* --- Zeichensatz: Programme der 6.x rechnen mit ANSI (CP1252), alles andere mit CP437 ------- */

const uint8_t ansi_oem[128] = {
    63, 63, 39, 159, 34, 46, 63, 63, 94, 63, 83, 60, 79, 63, 63, 63, 63, 39, 39, 34, 34, 249, 45,
    45, 63, 63, 115, 62, 111, 63, 63, 89, 255, 173, 155, 156, 42, 157, 124, 63, 34, 99, 166, 174,
    170, 45, 114, 45, 248, 241, 253, 51, 39, 230, 63, 250, 44, 49, 167, 175, 172, 171, 51, 168, 65,
    65, 65, 65, 142, 143, 146, 128, 69, 144, 69, 69, 73, 73, 73, 73, 68, 165, 79, 79, 79, 79, 153,
    120, 79, 85, 85, 85, 154, 89, 80, 225, 133, 160, 131, 97, 132, 134, 145, 135, 138, 130, 136,
    137, 141, 161, 140, 139, 100, 164, 149, 162, 147, 111, 148, 246, 111, 151, 163, 150, 129, 121,
    112, 152 };
const uint8_t oem_ansi[128] = {
    199, 252, 233, 226, 228, 224, 229, 231, 234, 235, 232, 239, 238, 236, 196, 197, 201, 230, 198,
    244, 246, 242, 251, 249, 255, 214, 220, 162, 163, 165, 80, 131, 225, 237, 243, 250, 241, 209,
    170, 186, 191, 63, 172, 189, 188, 161, 171, 187, 35, 35, 35, 124, 43, 63, 63, 63, 63, 43, 124,
    43, 43, 63, 63, 43, 43, 43, 43, 43, 45, 43, 63, 63, 43, 43, 43, 43, 43, 61, 43, 63, 63, 63, 63,
    63, 63, 63, 63, 63, 63, 43, 43, 35, 35, 35, 35, 35, 63, 223, 63, 63, 63, 63, 181, 63, 63, 63,
    63, 63, 63, 63, 63, 63, 63, 177, 62, 60, 63, 63, 247, 126, 176, 183, 183, 118, 110, 178, 183,
    160 };
void GuiOemToAnsi(const char *s, char *d)
{
    for (; (*d = (char)CHAR_IN(*s)) != 0; s++, d++)
        ;
}
void GuiAnsiToOem(const char *s, char *d)
{
    for (; (*d = (char)GLYPH(*s)) != 0; s++, d++)
        ;
}
static char *turn(const char *s, void (*f)(const char *, char *))
{
    static char b[4][512];
    static unsigned n;
    char *d = b[n++ & 3];
    s_cpy(d, s, sizeof b[0]);
    f(d, d);
    return d;
}
char *own(const char *s) { return IS_ANSI && s ? turn(s, GuiOemToAnsi) : (char *)s; }
char *plain(const char *s) { return IS_ANSI && s ? turn(s, GuiAnsiToOem) : (char *)s; }

/* --- INI-Dateien (C:\\DOS, CP437) --------------------------------------------------------- */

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
    if (IS_ANSI)
        for (n = 0; n < (unsigned)*len; n++)
            b[n] = (char)CHAR_IN(b[n]);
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
            for (e = 0; IS_ANSI && e < o; e++)
                t[e] = (char)GLYPH(t[e]);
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

/* Der Dienst merkt sich nicht, von wem der Text ist. Wer eigene Formate daneben haelt,
 * erkennt seinen Text an der Pruefsumme wieder */
static HWND clip_win, clip_own;
static uint32_t clip_sum;
static uint32_t sum(const char *p, unsigned n)
{
    uint32_t h = n;
    while (n--)
        h = (h << 5 | h >> 27) ^ (uint8_t)*p++;
    return h;
}
static BOOL put(const char *p, unsigned n)
{
    int ok = dsp_put_text(p, n);
    clip_own = ok ? clip_win : 0;
    clip_sum = sum(p, n);
    return ok;
}
HWND GuiGetClipboardOwner(void)
{
    uint32_t n = clip_own ? dsp_get_text(0, 0) : 0;
    char *t = n ? GuiAlloc(n + 1) : 0;
    HWND h = t && dsp_get_text(t, n) == n && sum(t, n) == clip_sum ? clip_own : 0;
    GuiFree(t);
    return h;
}
BOOL GuiOpenClipboard(HWND h) { clip_win = h; return 1; }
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
    if (IS_ANSI && fmt == CF_TEXT) {    /* die Ablage hat CP437 */
        char *t = GuiAlloc(k + 1);
        BOOL r;
        unsigned i;
        if (!t)
            return 0;
        for (i = 0; i < k; i++)
            t[i] = (char)GLYPH(s[i]);
        r = put(t, k);
        GuiFree(t);
        return r;
    }
    return put(s, k);
}
DWORD GuiGetClipboardSize(WORD fmt)
{
    uint32_t n = fmt == CF_TEXT || fmt == CF_OEMTEXT ? dsp_get_text(0, 0) : 0;
    return n ? n + 1 : 0;
}
WORD GuiGetClipboardData(WORD fmt, DWORD off, void *buf, WORD n)
{
    uint32_t have = GuiGetClipboardSize(fmt), k;
    char *t = have ? GuiAlloc(have) : 0;
    if (!t)
        return 0;
    have = dsp_get_text(t, have - 1) + 1;
    if (IS_ANSI && fmt == CF_TEXT)
        GuiOemToAnsi(t, t);
    k = off < have ? have - off : 0;
    k = k > n ? n : k;
    memcpy(buf, t + off, k);
    GuiFree(t);
    return k;
}
unsigned gui_clip_get(char *p, unsigned n)
{
    unsigned k = GuiGetClipboardSize(CF_OEMTEXT);
    if (!k)
        return FAPI_ERROR;
    if (p)
        GuiGetClipboardData(CF_OEMTEXT, 0, p, n);
    return k - 1;
}
BOOL GuiIsClipboardFormatAvailable(WORD fmt) { return GuiGetClipboardSize(fmt) != 0; }

/* Dateien aus dem Datei-Manager hereinziehen: kann der Dienst noch nicht */
void GuiDropAccept(HWND h, BOOL on) { (void)h, (void)on; }
WORD GuiDropGet(WORD drop, char *buf, WORD n) { (void)drop, (void)buf, (void)n; return 0; }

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
    GuiMessageBox(h_active, own(text), own(title), MB_OK | MB_ICONEXCLAMATION);
    (void)o;
    return UI_OK;
}
WORD GuiExecDir(const char *cmd, WORD show, const char *dir)
{
    struct ui_win u;
    char t[64];
    cmd = plain(cmd);
    dir = plain(dir);
    memset(&u, 0, sizeof u);
    u.id = W(h_active) ? top_of(W(h_active))->wid : 0;
    run_word(cmd, t, sizeof t);
    /* Fehler hat run_start schon gemeldet */
    return run_start(&u, "Programm starten", t, cmd, dir ? dir : "",
                     show == SW_SHOWMINIMIZED || show == SW_MINIMIZE || show == 7) ? 33 : 0;
}
WORD GuiWinExec(const char *cmd, WORD show) { return GuiExecDir(cmd, show, ""); }
void GuiMessageBeep(WORD type) { (void)type; }
/* --- Fenster aller Programme (Task-Manager) --------------------------------------------------- */

/* Aufbau wie in der 6.x (include/guiproto.h); main ist nur die Nummer der Zeile + 1 */
struct gtask {
    uint8_t used, kind, hung, rsv;
    uint16_t pid, main;
    char name[9];
    uint8_t rsv2;
    char title[48];
};
#define NTASKS 24
static struct dm_task *tasks;
static unsigned ntasks;

/* i = 0 holt die Liste neu; das vorderste Fenster ist das erste */
BOOL GuiTaskInfo(WORD i, void *p)
{
    struct gtask *g = p;
    struct nk_procstat ps;
    unsigned k;
    if (!tasks && !(tasks = GuiAlloc(NTASKS * sizeof *tasks)))
        return 0;
    if (!i)
        ntasks = dsp_tasks(tasks, NTASKS);
    if (i >= NTASKS)
        return 0;
    memset(g, 0, sizeof *g);
    if (i >= ntasks)
        return 1;
    g->used = 1;
    g->kind = 1;
    g->hung = (tasks[i].state & DT_HUNG) != 0;
    g->pid = (uint16_t)tasks[i].proc;
    g->main = (uint16_t)(i + 1);
    if (!nk2(NK_PROC_NEXT, tasks[i].proc - 1, &ps) && ps.id == tasks[i].proc)
        for (k = 0; k < 8 && ps.name[k] && ps.name[k] != '.'; k++)
            g->name[k] = (char)upc((uint8_t)ps.name[k]);
    for (k = 0; k < sizeof g->title - 1 && tasks[i].title[k]; k++)
        g->title[k] = (char)CHAR_IN(tasks[i].title[k]);
    return 1;
}
/* hart: das Programm beenden, sonst wie ueber das Systemmenue schliessen */
BOOL GuiEndTask(WORD i, BOOL hart)
{
    int32_t h, r;
    if (i >= ntasks)
        return 0;
    if (!hart) {
        dsp_task(tasks[i].key, DT_CLOSE);
        return 1;
    }
    h = nk1(NK_PROC_OPEN, tasks[i].proc);
    if (h < 0)
        return 0;
    r = nk2(NK_PROC_KILL, h, 255);
    nk1(NK_CLOSE, h);
    return !r;
}
void GuiTaskSwitch(WORD i)
{
    if (i < ntasks)
        dsp_task(tasks[i].key, DS_FRONT);
}
BOOL GuiExitWindows(void)
{
    dsp_end(0, 0);
    return 1;
}

/* --- Hilfe: WINHELP gibt es in der 7.x noch nicht ----------------------------------------- */

BOOL GuiWinHelp(HWND h, const char *file, WORD cmd, DWORD data)
{
    (void)h, (void)file, (void)cmd, (void)data;
    return 0;
}
BOOL GuiHelp(HWND h, WORD t) { return GuiWinHelp(h, "", HELP_CONTEXT, t); }
void GuiHelpMenu(HMENU m, WORD t, BOOL f1) { (void)m, (void)t, (void)f1; }
void GuiHelpKey(WORD t) { (void)t; }

/* --- Drucker: noch keiner ------------------------------------------------------------------ */

HDC GuiCreateDC(const char *drv, const char *dev, const char *port)
{
    (void)drv, (void)dev, (void)port;
    return 0;
}
int GuiStartDoc(HDC dc, const char *title) { (void)dc, (void)title; return -1; }
int GuiStartPage(HDC dc) { (void)dc; return -1; }
int GuiEndPage(HDC dc) { (void)dc; return -1; }
int GuiEndDoc(HDC dc) { (void)dc; return -1; }

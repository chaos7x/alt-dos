/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Zwischenablage, Programme starten */
#include "gi.h"
#include "../prog/run.h"

/* --- Zwischenablage: Text und Bilder --------------------------------------------------------- */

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
static char *pic;                       /* zwischen Open und Close: das Bild */
static uint32_t npic;
static void pic_free(void) { GuiFree(pic); pic = 0; }
BOOL GuiOpenClipboard(HWND h) { pic_free(); clip_win = h; return 1; }
BOOL GuiCloseClipboard(void) { pic_free(); return 1; }
BOOL GuiEmptyClipboard(void) { return 1; }
BOOL GuiSetClipboardData(WORD fmt, const void *p, WORD n)
{
    const char *s = p;
    unsigned k;
    if (fmt == CF_DIB) {
        clip_own = 0;
        return dsp_put_clip(DK_DIB, p, n);
    }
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
    if (fmt == CF_DIB)
        return dsp_get_clip(DK_DIB, 0, 0);
    uint32_t n = fmt == CF_TEXT || fmt == CF_OEMTEXT ? dsp_get_text(0, 0) : 0;
    return n ? n + 1 : 0;
}
WORD GuiGetClipboardData(WORD fmt, DWORD off, void *buf, WORD n)
{
    if (fmt == CF_DIB) {                /* kommt oft in Stuecken: nur einmal holen */
        if (!pic && (npic = GuiGetClipboardSize(CF_DIB)) != 0 && (pic = GuiAlloc(npic)) != 0)
            npic = dsp_get_clip(DK_DIB, pic, npic);
        if (!pic || off >= npic)
            return 0;
        n = n < npic - off ? n : npic - off;
        memcpy(buf, pic + off, n);
        return n;
    }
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
BOOL gui_leaving;                       /* dieses Programm hat es verlangt */
BOOL GuiExitWindows(void)
{
    gui_leaving = 1;
    dsp_end(0, 5);
    dsp_flush();
    return 1;
}
/* Neustart, Ausschalten: der Programm-Manager bittet dann auch uns zu gehen */
#define EW_REBOOTSYSTEM   0x43           /* wie include/guiproto.h */
#define EW_ATDOS_POWEROFF 0x44
BOOL GuiExitWindowsRc(WORD rc)
{
    if (rc == EW_REBOOTSYSTEM || rc == EW_ATDOS_POWEROFF) {
        dsp_end(0, rc == EW_REBOOTSYSTEM ? 4 : 3);
        dsp_flush();
        return 1;
    }
    return GuiExitWindows();
}

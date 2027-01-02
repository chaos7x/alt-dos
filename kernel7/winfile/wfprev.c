/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Vorschaubilder von Filmen in WINFILE (docs/MEDIEN.md "Vorschaubilder")
 *
 * Liegt ein Film im Verzeichnis, gibt es unter dem Baum ein Feld dafuer. Das Bild holt
 * THUMB.EXE (apps/task_thumb.c) und schickt es durch eine Leitung; gewartet wird hier nie,
 * ein Zeitgeber sieht nach. Er laeuft nur, solange etwas zu tun ist. Die letzten Bilder
 * bleiben im Speicher, je hoechstens 47 KB. */
#include "winfile.h"
#include "../fapi/lib.h"
#include "../../include/thumb.h"

#define NPIC    8
#define TEXT_H  20
#define PREV_H  (TH_H + TEXT_H + 10)
#define WAITS   400                     /* ms, bis THUMB anfaengt */
#define LOOKS   150                     /* ms zwischen zwei Blicken in die Leitung */
static const char exts[] = " MPG MPEG MPE M1V DAT AVI DIVX MP4 MOV M4V MKV WEBM QT 3GP F4V "
                           "FLV TS M2TS MTS WMV ASF OGV OGM VOB M2V RM RMVB RA MXF ";
static struct pic {
    char path[MAXPATHLEN];              /* leer = frei */
    FILETIME time;
    LARGE_INTEGER size;
    struct thumb t;
    uint8_t *bits;
    unsigned used;
} pics[NPIC];
static unsigned tick;
static struct pic *job;                 /* daran arbeitet THUMB */
static int32_t line = -1, proc = -1;    /* Leitung, THUMB; proc auch noch, bis es weg ist */
static unsigned got;                    /* so viel ist da */
static uint8_t fresh;                   /* seit dem letzten Blick neu ausgewaehlt */

static int is_film(LPXDTA d)
{
    char e[8];
    const char *s, *p = 0;
    unsigned n = 1, i;
    if (!d || d->dwAttrs & (ATTR_DIR | ATTR_PARENT))
        return 0;
    for (s = MemGetFileName(d); *s; s++)
        if (*s == '.')
            p = s + 1;
    if (!p)
        return 0;
    e[0] = ' ';
    while (*p && n < sizeof e - 1)
        e[n++] = (char)lib_up(*p++);
    if (*p)
        return 0;
    e[n++] = ' ';
    for (s = exts; *s; s++) {
        for (i = 0; i < n && s[i] == e[i]; i++)
            ;
        if (i == n)
            return n > 2;
    }
    return 0;
}
/* ausgewaehlter Film dieses Fensters, sein Pfad nach path */
static LPXDTA chosen(HWND mdi, char *path)
{
    HWND dir = HasDirWindow(mdi), lb = dir ? GetDlgItem(dir, IDCW_LISTBOX) : 0;
    LPXDTA d = 0;
    int i;
    if (!lb || (i = (int)SendMessage(lb, LB_GETCURSEL, 0, 0L)) < 0 ||
        SendMessage(lb, LB_GETSEL, (WPARAM)i, 0L) <= 0)
        return 0;
    SendMessage(lb, LB_GETTEXT, (WPARAM)i, (LPARAM)&d);
    if (!is_film(d))
        return 0;
    SendMessage(mdi, FS_GETDIRECTORY, MAXPATHLEN, (LPARAM)path);
    if (lstrlen(path) + lstrlen(MemGetFileName(d)) >= MAXPATHLEN)
        return 0;
    lstrcat(path, MemGetFileName(d));
    return d;
}
static struct pic *find(const char *path, LPXDTA d)
{
    int i;
    for (i = 0; i < NPIC; i++)
        if (pics[i].path[0] && !lstrcmp(pics[i].path, path) &&
            !memcmp(&pics[i].time, &d->ftLastWriteTime, sizeof pics[i].time) &&
            !memcmp(&pics[i].size, &d->qFileSize, sizeof pics[i].size))
            return &pics[i];
    return 0;
}
static void drop(struct pic *p)
{
    GuiFree(p->bits);
    p->bits = 0;
    p->path[0] = 0;
}
static int gone(void)                   /* ist das letzte THUMB wirklich weg? */
{
    if (proc >= 0 && nk4(NK_WAIT, &proc, 1, NKW_ANY, 0) == 0) {
        nk1(NK_CLOSE, proc);
        proc = -1;
    }
    return proc < 0;
}
static void stop(void)
{
    if (!job)
        return;
    nk1(NK_CLOSE, line);
    line = -1;
    if (!gone())                        /* es endet erst nach seinem laufenden Aufruf */
        nk2(NK_PROC_KILL, proc, 255);
    drop(job);
    job = 0;
}
static void start(const char *path, LPXDTA d)
{
    static char env[NK_ENVMAX];
    static const char exe[] = "\\SYSTEM\\THUMB.EXE";
    char prog[FAPI_PATHLEN];
    struct pic *p = pics;
    struct nk_start s;
    int32_t h[2];
    unsigned n, k;
    int i;
    for (i = 0; i < NPIC; i++) {        /* frei oder am laengsten nicht gebraucht */
        if (!pics[i].path[0]) {
            p = &pics[i];
            break;
        }
        if (tick - pics[i].used > tick - p->used)
            p = &pics[i];
    }
    drop(p);
    lstrcpy(p->path, path);
    p->time = d->ftLastWriteTime;
    p->size = d->qFileSize;
    p->used = ++tick;
    memset(&p->t, 0, sizeof p->t);
    p->t.state = TH_FAIL;               /* falls nichts daraus wird */
    n = (unsigned)GuiGetWindowsDirectory(prog, sizeof prog - sizeof exe);
    memcpy(prog + n - (n && prog[n - 1] == '\\'), exe, sizeof exe);
    memset(&s, 0, sizeof s);
    s.args = lib_path(path, 0, &k);
    s.args_len = k;
    if (!s.args || nk1(NK_PIPE, h))
        return;
    s.name = prog;
    s.name_len = lib_len(prog);
    s.std[0] = s.std[2] = -1;
    s.std[1] = h[1];
    s.filter = NK_ALLCALLS;
    s.env = env;
    s.env_len = lib_env_pack(env);
    s.flags = NKB_TIED | NKB_NOCONSOLE;
    s.prio = 2;                         /* nur, was sonst keiner braucht */
    proc = nk1(NK_PROC_START, &s);
    nk1(NK_CLOSE, h[1]);
    if (proc < 0) {
        nk1(NK_CLOSE, h[0]);
        return;
    }
    line = h[0];
    got = 0;
    p->t.state = TH_WAIT;
    job = p;
}
/* lesen, was da ist; 1 = Auftrag erledigt, so oder so */
static int fetch(void)
{
    struct pic *p = job;
    for (;;) {
        unsigned all = sizeof p->t + (p->bits ? (unsigned)p->t.h * p->t.pitch : 0);
        int32_t r;
        if (nk4(NK_WAIT, &line, 1, NKW_ANY, 0) != 0)
            return 0;
        if (got < sizeof p->t)          /* solange unfertig, gilt TH_WAIT */
            r = nk5(NK_READ, line, NK_U((char *)&p->t + got), sizeof p->t - got, NK_POS, NK_POS);
        else
            r = nk5(NK_READ, line, NK_U(p->bits + got - sizeof p->t), all - got, NK_POS, NK_POS);
        if (r <= 0) {
            p->t.state = TH_FAIL;
            break;
        }
        got += (unsigned)r;
        if (got == sizeof p->t) {
            if (p->t.state != TH_OK)
                break;
            if (!p->t.w || !p->t.h || p->t.w > TH_W || p->t.h > TH_H ||
                p->t.pitch != ((p->t.w * 3U + 3) & ~3U) ||
                !(p->bits = GuiAlloc((unsigned)p->t.h * p->t.pitch))) {
                p->t.state = TH_FAIL;
                break;
            }
            p->t.state = TH_WAIT;
        } else if (p->bits && got == all) {
            p->t.state = TH_OK;
            break;
        } else if (got < sizeof p->t)
            p->t.state = TH_WAIT;
    }
    nk1(NK_CLOSE, line);
    line = -1;
    job = 0;
    return 1;
}
static void look(HWND h)
{
    char path[MAXPATHLEN];
    HWND mdi = GetParent(h);
    LPXDTA d = mdi == wf_active() ? chosen(mdi, path) : 0;
    struct pic *p = d ? find(path, d) : 0;
    int paint = fresh;
    if (job && p != job)
        stop();                         /* inzwischen woanders */
    else if (job)
        paint |= fetch();
    if (p && fresh && p != job && p->t.state != TH_OK) {
        drop(p);                        /* wieder ausgewaehlt: noch ein Versuch */
        p = 0;
    }
    fresh = 0;
    if (d && !p) {
        if (!gone()) {                  /* nie zwei nebeneinander */
            fresh = 1;
            SetTimer(h, 1, LOOKS, NULL);
            return;
        }
        start(path, d);
        paint = 1;
    } else if (p)
        p->used = ++tick;
    gone();
    if (paint)
        InvalidateRect(h, NULL, TRUE);
    if (job || proc >= 0)
        SetTimer(h, 1, LOOKS, NULL);
    else
        KillTimer(h, 1);
}
static void paint(HWND h)
{
    char path[MAXPATHLEN], s[48] = "";
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    LPXDTA d = chosen(GetParent(h), path);
    struct pic *p = d ? find(path, d) : 0;
    HGDIOBJ old;
    RECT r;
    SIZE z;
    GetClientRect(h, &r);
    if (p && p->t.state == TH_OK) {
        uint32_t bi[10] = { 40, p->t.w, p->t.h, 1 | 24 << 16 };
        unsigned sec = p->t.ms / 1000;
        GuiSetDIBitsToDevice(dc, (r.right - p->t.w) / 2, 5 + (TH_H - p->t.h) / 2, p->t.w, p->t.h, 0, 0, 0,
                             p->t.h, p->bits, p->t.h * p->t.pitch, bi, sizeof bi);
        if (sec >= 3600)
            wsprintf(s, "%u x %u  %u:%02u:%02u", p->t.vw, p->t.vh, sec / 3600, sec / 60 % 60, sec % 60);
        else if (p->t.ms)
            wsprintf(s, "%u x %u  %u:%02u", p->t.vw, p->t.vh, sec / 60, sec % 60);
        else
            wsprintf(s, "%u x %u", p->t.vw, p->t.vh);
    } else if (p && p->t.state == TH_FAIL) {
        if (p->t.err)                   /* Grund: medlib.h, codstr.h */
            wsprintf(s, "Keine Vorschau (%u)", p->t.err);
        else
            lstrcpy(s, "Keine Vorschau");
    } else if (p)
        lstrcpy(s, "Vorschau...");
    old = SelectObject(dc, hFont);
    SetBkMode(dc, TRANSPARENT);
    GetTextExtentPoint32(dc, s, lstrlen(s), &z);
    TextOut(dc, z.cx < r.right ? (r.right - z.cx) / 2 : 2, TH_H + 8, s, lstrlen(s));
    SelectObject(dc, old);
    EndPaint(h, &ps);
}
static LRESULT PrevWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_TIMER:
        look(h);
        return 0;
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_DESTROY:
        stop();
        break;
    }
    return DefWindowProc(h, m, wp, lp);
}
void PrevInit(void)
{
    GuiRegisterClass("WFS_Preview", (GUIPROC)PrevWndProc, 0, COLOR_WINDOW + 1, 0, 0);
}

static void again(HWND mdi)
{
    RECT r;
    GetClientRect(mdi, &r);
    if (!IsIconic(mdi) && r.bottom > 0)
        ResizeWindows(mdi, r.right, r.bottom);
}
/* Das Feld gibt es nur, solange ein Film im Verzeichnis liegt */
void PrevScan(HWND mdi, LPXDTA *list, unsigned n)
{
    HWND h = GetDlgItem(mdi, IDCW_PREVIEW);
    unsigned i = 0;
    if (list && bPreview)
        while (i < n && !is_film(list[i]))
            i++;
    else
        n = 0;
    if (i < n && !h)
        CreateWindowEx(0L, "WFS_Preview", NULL, WS_CHILD, 0, 0, 0, 0, mdi, (HMENU)IDCW_PREVIEW, hAppInstance, NULL);
    else if (i == n && h)
        DestroyWindow(h);
    else
        return;
    again(mdi);
}
void PrevKick(HWND mdi)
{
    HWND h = GetDlgItem(mdi, IDCW_PREVIEW);
    if (!h || mdi != wf_active())
        return;
    fresh = 1;
    SetTimer(h, 1, WAITS, NULL);        /* erst, wenn die Auswahl dort bleibt */
}
/* Das Programm soll das Laufwerk fuer sich haben; die Vorschau faengt spaeter neu an */
void PrevHold(void)
{
    HWND h = GetDlgItem(wf_active(), IDCW_PREVIEW);
    if (!job || !h)
        return;
    stop();
    fresh = 1;
    SetTimer(h, 1, 3000, NULL);
}
void PrevOption(void)
{
    HWND mdi, lb;
    LPXDTA d;
    int i, n;
    for (mdi = GetWindow(hwndMDIClient, GW_CHILD); mdi; mdi = GetWindow(mdi, GW_HWNDNEXT)) {
        lb = HasDirWindow(mdi) ? GetDlgItem(HasDirWindow(mdi), IDCW_LISTBOX) : 0;
        if (!lb)
            continue;
        n = (int)SendMessage(lb, LB_GETCOUNT, 0, 0L);
        for (i = 0, d = 0; i < n && !is_film(d); i++)
            SendMessage(lb, LB_GETTEXT, (WPARAM)i, (LPARAM)&d);
        PrevScan(mdi, &d, 1);
        PrevKick(mdi);
    }
    if (!bPreview)
        for (i = 0; i < NPIC; i++)
            drop(&pics[i]);
}
/* w = Breite des Baums (0 = er fehlt oder steht allein), h = Hoehe des Fensters */
int PrevPlace(HWND mdi, int w, int h)
{
    HWND p = GetDlgItem(mdi, IDCW_PREVIEW);
    if (!p)
        return 0;
    if (w < (int)TH_W / 2 || h < 2 * (int)PREV_H) {
        ShowWindow(p, SW_HIDE);
        return 0;
    }
    MoveWindow(p, 0, h - PREV_H, w, PREV_H, TRUE);
    ShowWindow(p, SW_SHOW);
    return PREV_H;
}

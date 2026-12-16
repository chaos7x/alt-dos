/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Protokollschicht der Win16-Vergleichstests (w16log.h).
 */
#include "w16log.h"

char lg_buf[256];
static char grp[24];
static char dir[144];
static char logn[144];

/* Jede Zeile wird gesammelt und mit Oeffnen/Anhaengen/Schliessen
   geschrieben: haengt oder stirbt ein Test, steht im Protokoll alles bis
   zum letzten Fall. */
static char pend[400];
static int npend;
static void out(LPCSTR s)
{
    while (*s && npend < (int)sizeof(pend) - 1)
        pend[npend++] = *s++;
}
static void flush(void)
{
    HFILE f;
    if (!npend || !logn[0])
        return;
    f = _lopen(logn, OF_WRITE);
    if (f != HFILE_ERROR) {
        _llseek(f, 0, 2);
        _lwrite(f, pend, npend);
        _lclose(f);
    }
    npend = 0;
}

void lg_dir(LPSTR buf, LPCSTR file)
{
    lstrcpy(buf, dir);
    lstrcat(buf, file);
}

void lg_open(HINSTANCE hi, LPCSTR name)
{
    int n;
    DWORD v;
    n = GetModuleFileName(hi, dir, sizeof(dir));
    while (n > 0 && dir[n - 1] != '\\' && dir[n - 1] != ':')
        n--;
    dir[n] = 0;
    lg_dir(logn, name);
    lstrcat(logn, ".LOG");
    _lclose(_lcreat(logn, 0));
    v = GetVersion();
    wsprintf(lg_buf, "# %s, Windows %d.%02d, DOS %d.%02d, WinFlags %04X\r\n",
             (LPSTR)name, (int)(v & 0xFF), (int)((v >> 8) & 0xFF),
             (int)((v >> 24) & 0xFF), (int)((v >> 16) & 0xFF),
             (unsigned)GetWinFlags());
    out(lg_buf);
    flush();
}

void lg_close(void)
{
    out("# Ende\r\n");
    flush();
    logn[0] = 0;
}

void lg_group(LPCSTR g) { lstrcpy(grp, g); }

static void line(LPCSTR k, LPCSTR v)
{
    out(grp);
    out(".");
    out(k);
    out(" ");
    out(v);
    out("\r\n");
    flush();
}

void lg_num(LPCSTR k, long v)
{
    char b[16];
    wsprintf(b, "%ld", v);
    line(k, b);
}

void lg_hex(LPCSTR k, DWORD v)
{
    char b[16];
    wsprintf(b, "%lX", v);
    line(k, b);
}

void lg_yes(LPCSTR k, int c) { line(k, c ? "ja" : "nein"); }
void lg_raw(LPCSTR k, LPCSTR v) { line(k, v); }

void lg_str(LPCSTR k, LPCSTR s)
{
    static char b[200];
    int i = 0;
    b[i++] = '"';
    while (*s && i < (int)sizeof(b) - 6) {
        BYTE c = (BYTE)*s++;
        if (c < 0x20 || c == '"' || c == '\\' || c >= 0x7F) {
            wsprintf(b + i, "\\%02X", c);
            i += 3;
        } else
            b[i++] = c;
    }
    b[i++] = '"';
    b[i] = 0;
    line(k, b);
}

void lg_bytes(LPCSTR k, const BYTE FAR *p, int n)
{
    static char b[200];
    int i;
    b[0] = 0;
    for (i = 0; i < n && i < 60; i++)
        wsprintf(b + 3 * i, "%02X ", p[i]);
    if (n > 0)
        b[3 * i - 1] = 0;
    line(k, b);
}

void lg_rect(LPCSTR k, const RECT FAR *r)
{
    char b[48];
    wsprintf(b, "%d,%d,%d,%d", r->left, r->top, r->right, r->bottom);
    line(k, b);
}

void lg_env(LPCSTR k, long v)
{
    char b[16];
    wsprintf(b, "%ld", v);
    out("env.");
    line(k, b);
}

void lg_note(LPCSTR s)
{
    out("# ");
    out(s);
    out("\r\n");
    flush();
}

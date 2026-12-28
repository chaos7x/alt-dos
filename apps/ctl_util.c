/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ctl_util.c - Hilfen der Systemsteuerung, per #include in task_control.c,
 * task_ctldesk.c, task_ctlsys.c und task_sysinfo.c (CTL_NODLG: ohne die
 * Dialoghilfen). Erwartet line[] und tmp[] der Quelle.
 */
/* ---- kleine Hilfen ------------------------------------------------------ */
static short slen(const char *s) { short n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, short n)
{
    while (--n > 0 && *s)
        *d++ = *s++;
    *d = 0;
}
static void scat(char *d, const char *s) { scpy(d + slen(d), s, 300); }
static char *num(char *d, WORD v)
{
    char t[6];
    short n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}
#ifndef CTL_NODLG
static WORD atou(const char *s)
{
    WORD v = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return v;
}
#endif
static short upc(char c) { return c >= 'a' && c <= 'z' ? c - 32 : (BYTE)c; }

#ifndef CTL_NODLG
static void okcancel(struct dlgb *d, short y, short w)
{
    DlgItem(d, w / 2 - 54, y, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(d, w / 2 + 4, y, 50, 14, IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP, "BUTTON",
            "Abbrechen");
}
#endif
#ifndef CTL_SMALL                       /* CONTROL.EXE, CTLDESK.EXE       */
static void lb_add(HWND h, short id, const char *s)
{
    GuiSendMessageStr(GuiGetDlgItem(h, id), LB_ADDSTRING, 0, s);
}
static short lb_cur(HWND h, short id)
{
    return (short)GuiSendDlgItemMessage(h, id, LB_GETCURSEL, 0, 0);
}
/* Regler (waagerechte Bildlaufleiste) */
static void sb_init(HWND h, short id, short lo, short hi, short v)
{
    HWND c = GuiGetDlgItem(h, id);
    GuiSetScrollRange(c, SB_CTL, lo, hi, 0);
    GuiSetScrollPos(c, SB_CTL, v, 1);
}
/* WM_HSCROLL im Dialog: neue Stellung des Reglers (lo..hi), -1 = keiner */
static short sb_move(HWND h, WORD wp, DWORD lp, short lo, short hi, short page)
{
    HWND c = HIWORD(lp);
    short v = GuiGetScrollPos(c, SB_CTL);
    (void)h;
    switch (wp) {
    case SB_LINEUP: v--; break;
    case SB_LINEDOWN: v++; break;
    case SB_PAGEUP: v -= page; break;
    case SB_PAGEDOWN: v += page; break;
    case SB_THUMBPOSITION: case SB_THUMBTRACK: v = (short)LOWORD(lp); break;
    case SB_LEFT: v = lo; break;
    case SB_RIGHT: v = hi; break;
    default: return -1;
    }
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    GuiSetScrollPos(c, SB_CTL, v, 1);
    return v;
}
static void win_int(const char *key, WORD v)
{
    num(tmp, v);
    GuiWriteProfile("WIN.INI", "windows", key, tmp);
}

/* a * b / c ohne Bibliothek (Ergebnis < 65536) und a * b als DWORD */
#ifdef FAPI32
static WORD muldiv(WORD a, WORD b, WORD c) { return a * b / c; }
static DWORD mulw(WORD a, WORD b) { return a * b; }
#else
WORD muldiv(WORD a, WORD b, WORD c);
#pragma aux muldiv = "mul dx" "div cx" parm [ax] [dx] [cx] value [ax] modify [dx];
DWORD mulw(WORD a, WORD b);
#pragma aux mulw = "mul dx" parm [ax] [dx] value [dx ax];
#endif

static void fill(HDC dc, short l, short t, short r, short b, DWORD c)
{
    RECT q;
    HBRUSH br = GuiCreateSolidBrush(c);
    q.left = l; q.top = t; q.right = r; q.bottom = b;
    GuiFillRect(dc, &q, br);
    GuiDeleteObject(br);
}
#endif
#if (defined(CTL_SMALL) || defined(CTL_OWN)) && !defined(CTL_NODLG)    /* eigenes Programm */
static void center(HWND h)              /* ohne Besitzer: Bildmitte       */
{
    RECT r;
    GuiGetWindowRect(h, &r);
    GuiSetWindowPos(h, 0, (GuiGetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) >> 1,
                    (GuiGetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) >> 1, 0, 0,
                    SWP_NOSIZE | SWP_NOZORDER);
}
#endif

#ifndef CTL_NODLG
/* Kombinationsfelder, Beschriftungen */
static long cb_add(HWND h, short id, const char *s)
{
    return GuiSendMessageStr(GuiGetDlgItem(h, id), CB_ADDSTRING, 0, s);
}
static short cb_cur(HWND h, short id)
{
    return (short)GuiSendDlgItemMessage(h, id, CB_GETCURSEL, 0, 0);
}
static void cb_set(HWND h, short id, short i)
{
    GuiSendDlgItemMessage(h, id, CB_SETCURSEL, (WORD)i, 0);
}
#endif
#ifndef CTL_SMALL
static void cb_text(HWND h, short id, short i, char *out)
{
    out[0] = 0;
    GuiSendMessageBuf(GuiGetDlgItem(h, id), CB_GETLBTEXT, i, out, 80, 1);
}
#endif
static short s_eq(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return !*a && !*b;
}
#define LBL(x, y, w, t) DlgItem(&d, x, y, w, 10, 0xFFFF, SS_LEFT, "STATIC", t)

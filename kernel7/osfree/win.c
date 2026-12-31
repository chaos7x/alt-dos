/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Laufzeit fuer die Win16-Programme aus osfree/ (windows.h)
 *
 * Eigener Code. Gelinkt wird je Funktion (-ffunction-sections), jedes Programm hat
 * nur, was es ruft. */
#include "gi.h"
#include "windows.h"
#include "clib.h"
#include "win.h"

/* --- Ressourcen ----------------------------------------------------------------------- */

static const uint8_t *res(int kind, LPCSTR name)
{
    const struct w_res *r;
    for (r = w_res; r->kind; r++)
        if (r->kind == kind && ((uintptr_t)name < 0x10000 ? r->id && r->id == (int)(uintptr_t)name
                                : r->name && !s_icmp(r->name, name)))
            return r->data;
    return 0;
}
int LoadString(HINSTANCE i, UINT id, LPSTR b, int n)
{
    const uint8_t *s = res(W_STR, MAKEINTRESOURCE(id));
    (void)i;
    s_cpy(b, s ? (const char *)s : "", n);
    return s_len(b);
}
HBITMAP LoadBitmap(HINSTANCE i, LPCSTR name)
{
    const uint8_t *p = res(W_BMP, name);
    (void)i;
    return p ? GuiLoadDIB(p, 0, 0) : 0;
}
HMENU LoadMenu(HINSTANCE i, LPCSTR name)
{
    const uint8_t *p = name ? res(W_MENU, name) : 0;
    (void)i;
    return p ? GuiLoadMenu(p) : 0;
}
static const struct gui_accel *accel;
HACCEL LoadAccelerators(HINSTANCE i, LPCSTR name)
{
    (void)i;
    accel = (const struct gui_accel *)res(W_ACC, name);
    return accel != 0;
}
BOOL TranslateAccelerator(HWND h, HACCEL a, MSG *m)
{
    return a && GuiTranslateAccelerator(h, accel, m);
}
int w_dialog(LPCSTR name, HWND owner, GUIPROC f, int modal)
{
    const uint8_t *p = res(W_DLG, name);
    return !p ? modal ? -1 : 0 : modal ? GuiDialogBox(p, 0, owner, f, 0)
                                       : (int)GuiCreateDialog(p, owner, f, 0);
}

/* --- Fenster -------------------------------------------------------------------------- */

static struct { char name[32]; LPCSTR menu; } menus[4]; /* Klassen mit Menue */
ATOM RegisterClass(const WNDCLASS *c)
{
    unsigned i;
    for (i = 0; c->lpszMenuName && i < 4; i++)
        if (!menus[i].menu) {
            s_cpy(menus[i].name, c->lpszClassName, sizeof menus[i].name);
            menus[i].menu = c->lpszMenuName;
            break;
        }
    return GuiRegisterClass(c->lpszClassName, (GUIPROC)c->lpfnWndProc, c->style, c->hbrBackground,
                            0, (unsigned)c->cbWndExtra);
}
HWND w_create(LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND parent,
              unsigned menu, DWORD param)
{
    unsigned i;
    for (i = 0; !(style & WS_CHILD) && !menu && i < 4; i++)
        if (menus[i].menu && !s_icmp(menus[i].name, cls))
            menu = LoadMenu(0, menus[i].menu);
    return GuiCreateWindow(0, cls, title ? title : "", style, x, y, w, h, parent, menu, param);
}
void AdjustWindowRect(RECT *r, DWORD style, BOOL menu)
{
    int f = style & (WS_CAPTION | WS_THICKFRAME) ? FRW : 0;
    r->left -= f;
    r->right += f;
    r->bottom += f;
    r->top -= f + (f ? GuiGetSystemMetrics(SM_CYCAPTION) : 0) + (menu ? BARH : 0);
}
HBRUSH GetClassWord(HWND h, int i)
{
    return i == GCW_HBRBACKGROUND && W(h) ? W(h)->cls->bg : 0;
}
HBRUSH SetClassWord(HWND h, int i, HBRUSH b)
{
    HBRUSH was = GetClassWord(h, i);
    if (i == GCW_HBRBACKGROUND && W(h))
        W(h)->cls->bg = b;
    return was;
}
void SetDlgItemInt(HWND h, int id, UINT v, BOOL sign)
{
    char b[16];
    sprintf(b, sign ? "%d" : "%u", v);
    GuiSetDlgItemText(h, id, b);
}
UINT GetDlgItemInt(HWND h, int id, BOOL *ok, BOOL sign)
{
    char b[16], *p = b;
    int v;
    GuiGetDlgItemText(h, id, b, sizeof b);
    while (*p == ' ')
        p++;
    v = atoi(p);
    if (*p == '-' && sign)
        p++;
    if (ok)
        *ok = *p >= '0' && *p <= '9';
    while (*p >= '0' && *p <= '9')
        p++;
    while (*p == ' ')
        p++;
    if (*p) {
        if (ok)
            *ok = 0;
        return 0;
    }
    return (UINT)v;
}

void AtHelp(HWND h, WORD topic) { GuiHelp(h, topic); }     /* osfree/athelp16.h */

/* --- Rechtecke ------------------------------------------------------------------------ */

void SetRect(RECT *r, int l, int t, int rr, int b)
{
    r->left = l;
    r->top = t;
    r->right = rr;
    r->bottom = b;
}
void SetRectEmpty(RECT *r) { SetRect(r, 0, 0, 0, 0); }
void OffsetRect(RECT *r, int x, int y) { SetRect(r, r->left + x, r->top + y, r->right + x, r->bottom + y); }
void InflateRect(RECT *r, int x, int y) { SetRect(r, r->left - x, r->top - y, r->right + x, r->bottom + y); }
BOOL IsRectEmpty(const RECT *r) { return r->left >= r->right || r->top >= r->bottom; }
BOOL IntersectRect(RECT *d, const RECT *a, const RECT *b)
{
    RECT r = { max(a->left, b->left), max(a->top, b->top), min(a->right, b->right), min(a->bottom, b->bottom) };
    if (IsRectEmpty(&r)) {
        SetRectEmpty(d);
        return 0;
    }
    *d = r;
    return 1;
}
BOOL PtInRect(const RECT *r, POINT p)
{
    return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}

/* --- Speicher, Dateien, Umgebung -------------------------------------------------------- */

DWORD GetTickCount(void) { return ms_now(); }
HGLOBAL GlobalAlloc(UINT fl, DWORD n) { (void)fl; return GuiAlloc(n ? n : 1); }
HGLOBAL GlobalFree(HGLOBAL h) { GuiFree(h); return 0; }
void *malloc(size_t n) { return GuiAlloc(n ? n : 1); }
void free(void *p)
{
    if (p)
        GuiFree(p);
}
HFILE OpenFile(LPCSTR name, OFSTRUCT *of, UINT mode)
{
    unsigned h;
    char *p = plain(name);              /* ANSI -> CP437 */
    memset(of, 0, sizeof *of);
    of->cBytes = sizeof *of;
    s_cpy(of->szPathName, name, sizeof of->szPathName);
    if (mode & OF_EXIST) {              /* nur nachsehen; Name dann ganz und in OEM wie bei Windows */
        char d[300];
        if (FAPI_FAILED(h = DosOpen(p)))
            return -1;
        DosClose(h);
        d[0] = 0;
        if (p[0] && p[1] != ':' && !DosQCurDir(d)) {
            if (p[0] == '\\')
                d[2] = 0;               /* nur "X:" */
            else if (d[strlen(d) - 1] != '\\')
                memcpy(d + strlen(d), "\\", 2);
        }
        if (strlen(d) + strlen(p) >= sizeof of->szPathName)
            return -1;
        s_cpy(of->szPathName, d, sizeof of->szPathName);
        s_cpy(of->szPathName + strlen(of->szPathName), p, sizeof of->szPathName - strlen(of->szPathName));
        return 0;
    }
    h = mode & OF_CREATE ? DosCreate(p) : mode & 3 ? DosOpenRW(p) : DosOpen(p);
    return FAPI_FAILED(h) ? -1 : (int)h;
}
UINT _lread(HFILE h, void *p, UINT n)
{
    unsigned r = DosRead((unsigned)h, p, n);
    return FAPI_FAILED(r) ? 0 : r;
}
UINT _lwrite(HFILE h, const void *p, UINT n)
{
    unsigned r = DosWrite((unsigned)h, p, n);
    return FAPI_FAILED(r) ? 0 : r;
}
LONG _llseek(HFILE h, LONG at, int from)        /* 0 Anfang, 2 Ende */
{
    static const char zero[64];
    unsigned long v = (unsigned long)at, end;
    struct nk_fileinfo i;
    if (nk2(NK_FILEINFO, h, &i) < 0)
        return -1;
    end = i.size_lo;
    if (from == 2)
        v += end;
    if (v > end) {                      /* DosSeek geht nur bis zum Ende, Windows weiter */
        unsigned long e = end;
        if (FAPI_FAILED(DosSeek((unsigned)h, &e)))
            return -1;
        for (; end < v; end += e) {
            e = v - end < sizeof zero ? v - end : sizeof zero;
            if (_lwrite(h, zero, e) != e)
                return -1;
        }
        return (LONG)v;
    }
    return FAPI_FAILED(DosSeek((unsigned)h, &v)) ? -1 : (LONG)v;
}
HFILE _lclose(HFILE h) { return FAPI_FAILED(DosClose((unsigned)h)) ? -1 : 0; }
LPSTR GetDOSEnvironment(void)           /* die Programme fragen nur nach LANG= */
{
    static char e[24] = "LANG=";
    e[5] = 0;
    if (FAPI_FAILED(DosGetEnv("LANG", e + 5, 16)))
        e[5] = 0;
    return e;
}

/* --- Texte ---------------------------------------------------------------------------- */

size_t strlen(const char *s) { return (size_t)s_len(s); }
char *strcpy(char *d, const char *s)
{
    char *a = d;
    while ((*a++ = *s++) != 0)
        ;
    return d;
}
LPSTR lstrcpyn(LPSTR d, LPCSTR s, int n) { s_cpy(d, s, n); return d; }
int strcmp(const char *a, const char *b)
{
    for (; *a && *a == *b; a++, b++)
        ;
    return (uint8_t)*a - (uint8_t)*b;
}
char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (; *s; s++)
        if (*s == (char)c)
            r = s;
    return (char *)r;
}
char *strstr(const char *s, const char *w)
{
    size_t n = strlen(w), k = strlen(s);
    for (; k >= n; k--, s++)
        if (!memcmp(s, w, n))
            return (char *)s;
    return 0;
}
int toupper(int c)                      /* CP1252 */
{
    return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c;
}
LPSTR AnsiUpper(LPSTR s)
{
    LPSTR p;
    if ((uintptr_t)s < 0x10000)         /* ein einzelnes Zeichen */
        return (LPSTR)(uintptr_t)toupper((int)(uintptr_t)s);
    for (p = s; *p; p++)
        *p = (char)toupper((uint8_t)*p);
    return s;
}
int abs(int v) { return v < 0 ? -v : v; }
int atoi(const char *s)
{
    int v = 0, neg;
    while (*s == ' ')
        s++;
    neg = *s == '-';
    for (s += neg; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + *s - '0';
    return neg ? -v : v;
}
int sscanf(const char *s, const char *f, void *p)
{
    uint32_t v = 0;
    if (f[1] == 'd') {
        *(int *)p = atoi(s);
        return 1;
    }
    if (*s == '0' && (s[1] | 32) == 'x')
        s += 2;
    for (;; s++) {
        int c = *s | 32;
        if (c >= '0' && c <= '9')
            c -= '0';
        else if (c >= 'a' && c <= 'f')
            c -= 'a' - 10;
        else
            break;
        v = v << 4 | (uint32_t)c;
    }
    *(DWORD *)p = v;
    return 1;
}
static uint32_t seed = 1;
void srand(unsigned v) { seed = v; }
int rand(void)
{
    seed = seed * 1103515245 + 12345;
    return (int)(seed >> 16 & 0x7FFF);
}
int vsprintf(char *d, const char *f, va_list ap)        /* %[-0][n][l]{d u x c s} */
{
    char *o = d, b[12];
    for (; *f; f++) {
        int left = 0, zero = 0, wd = 0, n = 0, neg = 0, i;
        const char *s = b;
        uint32_t v, base;
        if (*f != '%' || !*++f) {
            if (!*f)
                break;
            *o++ = *f;
            continue;
        }
        for (; *f == '-' || *f == '0'; f++)
            *(*f == '-' ? &left : &zero) = 1;
        for (; *f >= '0' && *f <= '9'; f++)
            wd = wd * 10 + *f - '0';
        while (*f == 'l')
            f++;
        switch (*f) {
        case 's':
            s = va_arg(ap, const char *);
            n = s_len(s);
            break;
        case 'c':
            b[0] = (char)va_arg(ap, int);
            n = 1;
            break;
        case 'd': case 'i': case 'u': case 'x': case 'X':
            v = va_arg(ap, uint32_t);
            base = (*f | 32) == 'x' ? 16 : 10;
            if ((*f == 'd' || *f == 'i') && (int32_t)v < 0) {
                neg = 1;
                v = 0 - v;
            }
            for (i = sizeof b; !n || v; v /= base, n++)
                b[--i] = (*f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base];
            if (neg && !zero)
                b[--i] = '-', n++, neg = 0;
            s = b + i;
            break;
        default:
            b[0] = *f;
            n = 1;
        }
        if (neg)
            *o++ = '-', wd--;
        for (i = n; i < wd && !left; i++)
            *o++ = zero ? '0' : ' ';
        for (i = 0; i < n; i++)
            *o++ = s[i];
        for (; i < wd; i++)
            *o++ = ' ';
    }
    *o = 0;
    return (int)(o - d);
}
int sprintf(char *d, const char *f, ...)
{
    va_list ap;
    int n;
    va_start(ap, f);
    n = vsprintf(d, f, ap);
    va_end(ap);
    return n;
}

/* --- Start ---------------------------------------------------------------------------- */

void main(void)
{
    static char args[FAPI_ARGLEN];
    char *a = args;
    if (!GuiInit(W_NAME)) {
        puts(W_NAME);
        puts(" l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    DosGetArgs(args);
    while (*a == ' ')
        a++;
    if (*a == '"') {                    /* so kommt ein Doppelklick auf eine Datei an */
        char *e = ++a;
        while (*e && *e != '"')
            e++;
        *e = 0;
    }
    GuiOemToAnsi(a, a);
    a = (char *)(uintptr_t)WinMain(1, 0, a, SW_SHOW);
    GuiTerm();
    DosExit((unsigned)(uintptr_t)a);
}

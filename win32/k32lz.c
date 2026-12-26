/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): LZ32 (Dateien von COMPRESS.EXE, "SZDD") und die
 * Ordnerwahl aus SHELL32 - der Lader nimmt sie auch fuer diese DLLs
 * (k32ldr.c export). Setup-Programme brauchen beides. docs/WIN32S.md
 */
#include "k32.h"
#include <winuser.h>

/* ---- LZ32 ------------------------------------------------------------------------- */
/* Kopf: "SZDD" 88h F0h 27h 33h, 'A', letztes Zeichen des Namens, Laenge; danach
   Steuerbyte mit 8 Bits: 1 = Zeichen, 0 = Stelle (12 Bit) und Laenge - 3 (4 Bit)
   in einem Ring von 4 KB, der bei FF0h beginnt und mit Leerzeichen gefuellt ist */
#define NLZ  16
#define LZ_1 0x400                      /* Griffe wie Windows ab 400h     */
struct lz {
    HFILE f;
    u32 len, pos, ringpos, bits, left, from, n, inp;    /* n: Rest Kopie  */
    u8 ring[4096], in[512];
};
static struct lz *lz[NLZ];

static int lz_byte(struct lz *z)
{
    if (z->inp == z->n) {
        z->n = _lread(z->f, z->in, sizeof(z->in));
        z->inp = 0;
        if (!z->n || z->n > sizeof(z->in)) {
            z->n = 0;
            return -1;
        }
    }
    return z->in[z->inp++];
}
static void lz_start(struct lz *z)
{
    _llseek(z->f, 14, 0);
    mset(z->ring, ' ', sizeof(z->ring));
    z->pos = z->left = z->n = z->inp = 0;
    z->ringpos = 0xFF0;
    z->bits = 1;
}
static int lz_get(struct lz *z)
{
    int a, b, c;
    if (z->pos >= z->len)
        return -1;
    if (!z->left) {
        if (z->bits == 1) {
            if ((a = lz_byte(z)) < 0)
                return -1;
            z->bits = a | 0x100;
        }
        a = z->bits & 1;
        z->bits >>= 1;
        if (a) {
            if ((c = lz_byte(z)) < 0)
                return -1;
            goto out;
        }
        if ((a = lz_byte(z)) < 0 || (b = lz_byte(z)) < 0)
            return -1;
        z->from = a | (b & 0xF0) << 4;
        z->left = (b & 0x0F) + 3;
    }
    z->left--;
    c = z->ring[z->from++ & 0xFFF];
out:
    z->ring[z->ringpos++ & 0xFFF] = (u8)c;
    z->pos++;
    return c;
}
static struct lz *lz_of(INT h) { return h >= LZ_1 && h < LZ_1 + NLZ ? lz[h - LZ_1] : 0; }

K32 INT WINAPI LZStart(void) { return 1; }
K32 VOID WINAPI LZDone(void) { }
K32 INT WINAPI LZInit(INT f)
{
    static const u8 sig[8] = { 'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33 };
    u8 b[14];
    u32 i, k;
    struct lz *z;
    if (_llseek(f, 0, 0) != 0)
        return -1;                      /* LZERROR_BADINHANDLE            */
    k = _lread(f, b, 14);
    for (i = 0; i < 8 && k == 14 && b[i] == sig[i]; i++)
        ;
    if (i < 8) {
        _llseek(f, 0, 0);
        return f;                       /* nicht gepackt                  */
    }
    if (b[8] != 'A')
        return -8;                      /* LZERROR_UNKNOWNALG             */
    for (i = 0; i < NLZ && lz[i]; i++)
        ;
    if (i == NLZ || !(z = HeapAlloc(heap0, HEAP_ZERO_MEMORY, sizeof(*z))))
        return -5;                      /* LZERROR_GLOBALLOC              */
    z->f = f;
    z->len = *(u32 *)(b + 10);
    lz_start(z);
    lz[i] = z;
    return LZ_1 + i;
}
K32 INT WINAPI LZRead(INT h, LPSTR p, INT n)
{
    struct lz *z = lz_of(h);
    INT i;
    int c;
    if (!z)
        return _lread(h, p, n);
    for (i = 0; i < n && (c = lz_get(z)) >= 0; i++)
        p[i] = (char)c;
    return i || !n || z->pos >= z->len ? i : -3;        /* LZERROR_READ   */
}
K32 LONG WINAPI LZSeek(INT h, LONG d, INT how)
{
    struct lz *z = lz_of(h);
    if (!z)
        return _llseek(h, d, how);
    if (how == 1)
        d += z->pos;
    else if (how == 2)
        d += z->len;
    if (d < 0 || (u32)d > z->len)
        return -7;                      /* LZERROR_BADVALUE               */
    if ((u32)d < z->pos)
        lz_start(z);
    while (z->pos < (u32)d && lz_get(z) >= 0)
        ;
    return z->pos;
}
K32 VOID WINAPI LZClose(INT h)
{
    struct lz *z = lz_of(h);
    if (!z) {
        _lclose(h);
        return;
    }
    _lclose(z->f);
    HeapFree(heap0, 0, z);
    lz[h - LZ_1] = 0;
}
K32 LONG WINAPI LZCopy(INT a, INT b)
{
    char *p = HeapAlloc(heap0, 0, 4096);
    LONG sum = 0;
    INT n, own = lz_of(a) ? a : LZInit(a), f = lz_of(b) ? lz_of(b)->f : b;
    FILETIME t;
    if (!p)
        return -5;
    if (own < 0) {
        HeapFree(heap0, 0, p);
        return own;
    }
    while ((n = LZRead(own, p, 4096)) > 0) {
        if (_lwrite(f, p, n) != (UINT)n) {
            sum = -4;                   /* LZERROR_WRITE                  */
            break;
        }
        sum += n;
    }
    if (n < 0)
        sum = n;
    if (GetFileTime((HANDLE)(lz_of(own) ? lz_of(own)->f : own), 0, 0, &t))
        SetFileTime((HANDLE)f, 0, 0, &t);
    if (own != a) {                     /* a selbst bleibt offen          */
        HeapFree(heap0, 0, lz[own - LZ_1]);
        lz[own - LZ_1] = 0;
    }
    HeapFree(heap0, 0, p);
    return sum;
}
K32 LONG WINAPI CopyLZFile(INT a, INT b) { return LZCopy(a, b); }
/* NAME.EXE -> NAME.EX_ */
static void packed(char *d, const char *s)
{
    u32 n, i;
    scpy(d, s, MAX_PATH - 3);
    n = slen(d);
    for (i = n; i && d[i - 1] != '.' && d[i - 1] != '\\' && d[i - 1] != ':'; i--)
        ;
    if (!i || d[i - 1] != '.')
        scpy(d + n, "._", 3);
    else if (n - i >= 3)
        d[n - 1] = '_';
    else
        scpy(d + n, "_", 2);
}
K32 INT WINAPI LZOpenFileA(LPSTR n, LPOFSTRUCT o, WORD m)
{
    char b[MAX_PATH];
    HFILE f = OpenFile(n, o, m);
    if (f == HFILE_ERROR && !(m & 3) && !(m & OF_CREATE)) {
        packed(b, n);
        f = OpenFile(b, o, m);
    }
    if (f == HFILE_ERROR)
        return -1;
    return (m & 3) || (m & (OF_CREATE | OF_EXIST | OF_DELETE)) ? f : LZInit(f);
}
K32 INT WINAPI GetExpandedNameA(LPSTR s, LPSTR d)
{
    u8 b[10];
    HFILE f = _lopen(s, 0);
    u32 n;
    if (f == HFILE_ERROR)
        return -1;
    n = _lread(f, b, 10);
    _lclose(f);
    scpy(d, s, MAX_PATH);
    if (n == 10 && *(u32 *)b == 0x44445A53UL && (n = slen(d)) != 0 && d[n - 1] == '_')
        d[n - 1] = b[9] >= 'A' && b[9] <= 'Z' ? (char)(b[9] + 32) : (char)b[9];
    return 1;
}

/* ---- SHELL32: Speicher und Ordnerwahl ------------------------------------------------
   ITEMIDLIST: { u16 Laenge; u8 Art; Name, 0 } ..., Arten 'C' Arbeitsplatz,
   'D' Laufwerk "C:\\", 'F' Datei oder Verzeichnis; den Namensraum dazu gibt
   win32/gdi/gdishell.c */
typedef struct imal { const void *const *v; } IMAL;
static HRESULT WINAPI im_qi(IMAL *t, const GUID *g, void **p) { (void)g; *p = t; return 0; }
static DWORD WINAPI im_ref(IMAL *t) { (void)t; return 1; }
static void *WINAPI im_alloc(IMAL *t, u32 n) { (void)t; return HeapAlloc(heap0, 0, n); }
static void *WINAPI im_realloc(IMAL *t, void *p, u32 n)
{
    (void)t;
    if (p && !n) {
        HeapFree(heap0, 0, p);
        return 0;
    }
    return p ? HeapReAlloc(heap0, 0, p, n) : HeapAlloc(heap0, 0, n);
}
static void WINAPI im_free(IMAL *t, void *p) { (void)t; if (p) HeapFree(heap0, 0, p); }
static u32 WINAPI im_size(IMAL *t, void *p) { (void)t; return p ? HeapSize(heap0, 0, p) : 0xFFFFFFFFUL; }
static int WINAPI im_did(IMAL *t, void *p) { (void)t; (void)p; return -1; }
static void WINAPI im_min(IMAL *t) { (void)t; }
static const void *const im_v[9] = {
    (void *)im_qi, (void *)im_ref, (void *)im_ref, (void *)im_alloc, (void *)im_realloc, (void *)im_free,
    (void *)im_size, (void *)im_did, (void *)im_min
};
static IMAL im = { im_v };
K32 HRESULT WINAPI SHGetMalloc(IMAL **p) { *p = &im; return 0; }

K32 BOOL WINAPI SHGetPathFromIDListA(const u8 *id, LPSTR p)
{
    u32 n = 0;
    BOOL ok = FALSE;
    p[0] = 0;
    for (; id && *(const u16 *)id; id += *(const u16 *)id) {
        if (id[2] == 'D')
            n = 0, ok = TRUE;
        else if (id[2] != 'F' || !ok)
            continue;
        if (n && p[n - 1] != '\\' && n < MAX_PATH - 1)
            p[n++] = '\\';
        scpy(p + n, (const char *)id + 3, MAX_PATH - n);
        n += slen(p + n);
    }
    return ok;
}
static u8 *id_add(u8 *o, char art, const char *s, u32 n)
{
    *(u16 *)o = (u16)(n + 4);
    o[2] = art;
    scpy((char *)o + 3, s, n + 1);
    return o + n + 4;
}
/* Arbeitsplatz, Laufwerk und Verzeichnisse zu einem vollen Pfad */
static void *id_of(const char *s)
{
    u8 *id = HeapAlloc(heap0, HEAP_ZERO_MEMORY, 4 * slen(s) + 24), *o = id;
    char d[4];
    u32 n;
    if (!id)
        return 0;
    o = id_add(o, 'C', "", 0);
    if (s[0] && s[1] == ':') {
        d[0] = s[0];
        d[1] = ':';
        d[2] = '\\';
        d[3] = 0;
        o = id_add(o, 'D', d, 3);
        s += 2;
        while (*s) {
            while (*s == '\\')
                s++;
            for (n = 0; s[n] && s[n] != '\\'; n++)
                ;
            if (n)
                o = id_add(o, 'F', s, n);
            s += n;
        }
    }
    return id;
}

struct browse {                         /* BROWSEINFOA                    */
    HWND own;
    const void *root;
    LPSTR name;
    LPCSTR title;
    UINT fl;
    int (CALLBACK *fn)(HWND, UINT, LPARAM, LPARAM);
    LPARAM lp;
    int img;
};
/* USER32 erst, wenn der Dialog kommt: KERNEL32 selbst laedt ohne */
static LRESULT (WINAPI *u_send)(HWND, int, UINT, WPARAM, LPARAM);
static BOOL (WINAPI *u_text)(HWND, int, LPCSTR);
static BOOL (WINAPI *u_end)(HWND, int);
static char br_dir[MAX_PATH];
static struct browse *br;

/* Eintraege: "..", Verzeichnisse, "[C:]" */
static void br_fill(HWND h)
{
    char b[MAX_PATH + 4];
    WIN32_FIND_DATAA f;
    HANDLE s;
    u32 n = slen(br_dir), d, i;
    u_send(h, 101, LB_RESETCONTENT, 0, 0);
    if (n > 3)
        u_send(h, 101, LB_ADDSTRING, 0, (LPARAM)"..");
    scpy(b, br_dir, sizeof(b));
    scpy(b + n, b[n - 1] == '\\' ? "*.*" : "\\*.*", 5);
    if ((s = FindFirstFileA(b, &f)) != INVALID_HANDLE_VALUE) {
        do
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && f.cFileName[0] != '.')
                u_send(h, 101, LB_ADDSTRING, 0, (LPARAM)f.cFileName);
        while (FindNextFileA(s, &f));
        FindClose(s);
    }
    d = GetLogicalDrives();
    for (i = 0; i < 26; i++)
        if (d >> i & 1) {
            scpy(b, "[A:]", 5);
            b[1] = (char)('A' + i);
            u_send(h, 101, LB_ADDSTRING, 0, (LPARAM)b);
        }
    u_text(h, 100, br_dir);
}
static void br_go(HWND h)
{
    char b[MAX_PATH], old[MAX_PATH];
    int i = u_send(h, 101, LB_GETCURSEL, 0, 0);
    u32 n = slen(br_dir);
    if (i < 0)
        return;
    u_send(h, 101, LB_GETTEXT, i, (LPARAM)b);
    scpy(old, br_dir, sizeof(old));
    if (b[0] == '[') {
        scpy(br_dir, "C:\\", 4);
        br_dir[0] = b[1];
        if (GetFileAttributesA(br_dir) == 0xFFFFFFFFUL && !SetCurrentDirectoryA(br_dir))
            scpy(br_dir, old, sizeof(br_dir));
    } else if (b[0] == '.') {
        while (n && br_dir[n - 1] != '\\')
            n--;
        br_dir[n > 3 ? n - 1 : 3] = 0;
    } else if (n + slen(b) + 2 < MAX_PATH) {
        if (br_dir[n - 1] != '\\')
            br_dir[n++] = '\\';
        scpy(br_dir + n, b, sizeof(br_dir) - n);
    }
    br_fill(h);
}
static INT_PTR CALLBACK br_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)l;
    if (m == WM_INITDIALOG) {
        if (br->title)
            u_text(h, 102, br->title);
        br_fill(h);
        if (br->fn)
            br->fn(h, 1, 0, br->lp);    /* BFFM_INITIALIZED               */
        return TRUE;
    }
    if (m != WM_COMMAND)
        return FALSE;
    if (LOWORD(w) == 101 && HIWORD(w) == LBN_DBLCLK)
        br_go(h);
    if (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)
        u_end(h, LOWORD(w) == IDOK);
    return TRUE;
}
static u16 *br_str(u16 *q, const char *s)
{
    do
        *q++ = (u8)*s;
    while (*s++);
    return q;
}
static u16 *br_item(u16 *q, u32 st, int x, int y, int cx, int cy, int id, u16 cls, const char *s)
{
    q = (u16 *)(((u32)q + 3) & ~3UL);
    *(u32 *)q = st | WS_CHILD | WS_VISIBLE;
    *(u32 *)(q + 2) = 0;
    q[4] = x; q[5] = y; q[6] = cx; q[7] = cy; q[8] = id;
    q[9] = 0xFFFF;
    q[10] = cls;
    q = br_str(q + 11, s);
    *q++ = 0;
    return q;
}
K32 void *WINAPI SHBrowseForFolderA(struct browse *p)
{
    static u32 buf[96];
    u16 *q = (u16 *)buf;
    HMODULE u = GetModuleHandleA("USER32");
    INT_PTR (WINAPI *dlg)(HINSTANCE, const void *, HWND, DLGPROC, LPARAM);
    char cur[MAX_PATH];
    u32 n;
    if (br || (!u && !(u = LoadLibraryA("USER32"))))
        return 0;
    *(FARPROC *)&dlg = GetProcAddress(u, "DialogBoxIndirectParamA");
    *(FARPROC *)&u_send = GetProcAddress(u, "SendDlgItemMessageA");
    *(FARPROC *)&u_text = GetProcAddress(u, "SetDlgItemTextA");
    *(FARPROC *)&u_end = GetProcAddress(u, "EndDialog");
    if (!dlg || !u_send || !u_text || !u_end)
        return 0;
    mset(buf, 0, sizeof(buf));
    *(u32 *)q = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    q[4] = 5;
    q[5] = 40; q[6] = 30; q[7] = 160; q[8] = 140;
    q = br_str(q + 11, "Verzeichnis ausw\xE4hlen");
    q = br_item(q, SS_LEFT | SS_NOPREFIX, 6, 4, 148, 18, 102, 0x82, "");
    q = br_item(q, SS_LEFT | SS_NOPREFIX, 6, 24, 148, 9, 100, 0x82, "");
    q = br_item(q, LBS_NOTIFY | LBS_SORT | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 6, 35, 148, 80, 101, 0x83, "");
    q = br_item(q, BS_DEFPUSHBUTTON | WS_TABSTOP, 30, 121, 46, 14, IDOK, 0x80, "OK");
    br_item(q, BS_PUSHBUTTON | WS_TABSTOP, 84, 121, 46, 14, IDCANCEL, 0x80, "Abbrechen");
    GetCurrentDirectoryA(sizeof(cur), cur);
    scpy(br_dir, cur, sizeof(br_dir));
    br = p;
    n = dlg(GetModuleHandleA(0), buf, p->own, br_proc, 0) == 1;
    br = 0;
    SetCurrentDirectoryA(cur);
    if (!n)
        return 0;
    n = slen(br_dir);
    if (p->name) {
        for (; n && br_dir[n - 1] != '\\'; n--)
            ;
        scpy(p->name, br_dir + n, MAX_PATH);
    }
    return id_of(br_dir);
}

/* besondere Ordner: Desktop, Arbeitsplatz, Schriften */
K32 HRESULT WINAPI SHGetSpecialFolderLocation(HWND h, int n, void **p)
{
    char b[MAX_PATH];
    (void)h;
    *p = 0;
    if (!(n & 0xFF))                    /* Desktop: leere Liste           */
        return (*p = HeapAlloc(heap0, HEAP_ZERO_MEMORY, 2)) != 0 ? 0 : 0x8007000EL;
    if ((n & 0xFF) == 0x11)             /* Arbeitsplatz                   */
        return (*p = id_of("")) != 0 ? 0 : 0x8007000EL;
    if ((n & 0xFF) != 0x14)
        return 0x80070057L;             /* E_INVALIDARG                   */
    GetWindowsDirectoryA(b, sizeof(b));
    scpy(b + slen(b), "\\FONTS", 8);
    return (*p = id_of(b)) != 0 ? 0 : 0x8007000EL;
}
K32 VOID WINAPI SHChangeNotify(LONG ev, UINT fl, const void *a, const void *b) { (void)ev; (void)fl; (void)a; (void)b; }
K32 VOID WINAPI SHAddToRecentDocs(UINT fl, const void *p) { (void)fl; (void)p; }

/* ---- SHFileOperation: ohne Fortschrittsanzeige und Rueckfragen ------------------------
   pFrom: mehrere Namen, auch mit Platzhaltern, am Ende zwei Nullen */
#pragma pack(push, 1)
struct fop {
    HWND h;
    UINT fn;                            /* 1 verschieben, 2 kopieren, 3 loeschen, 4 umbenennen */
    const char *from, *to;
    WORD fl;                            /* 1 mehrere Ziele, 80h nur Dateien */
    BOOL abort;
    void *map;
    LPCSTR title;
};
#pragma pack(pop)
static void fo_join(char *o, const char *d, const char *f)
{
    u32 n;
    scpy(o, d, MAX_PATH);
    n = slen(o);
    if (n && o[n - 1] != '\\' && o[n - 1] != ':' && n < MAX_PATH - 1)
        o[n++] = '\\';
    scpy(o + n, f, MAX_PATH - n);
}
static DWORD fo_one(UINT fn, const char *a, const char *b);
/* alles, was auf dir\mask passt, nach b (Verzeichnis) */
static DWORD fo_all(UINT fn, const char *dir, const char *mask, const char *b, WORD fl)
{
    WIN32_FIND_DATAA *d = HeapAlloc(heap0, 0, sizeof(*d) + 2 * MAX_PATH);
    char *x = (char *)(d + 1), *y = x + MAX_PATH;
    HANDLE h;
    DWORD e = 0;
    if (!d)
        return ERROR_NOT_ENOUGH_MEMORY;
    fo_join(x, dir, mask);
    if ((h = FindFirstFileA(x, d)) == INVALID_HANDLE_VALUE)
        e = GetLastError();
    else {
        do {
            if (d->cFileName[0] == '.' && (!d->cFileName[1] || (d->cFileName[1] == '.' && !d->cFileName[2])))
                continue;
            if ((fl & 0x80) && (d->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                continue;
            fo_join(x, dir, d->cFileName);
            if (b)
                fo_join(y, b, d->cFileName);
            e = fo_one(fn, x, b ? y : 0);
        } while (!e && FindNextFileA(h, d));
        FindClose(h);
    }
    HeapFree(heap0, 0, d);
    return e;
}
static DWORD fo_one(UINT fn, const char *a, const char *b)
{
    DWORD at = GetFileAttributesA(a), e;
    BOOL dir = at != 0xFFFFFFFFUL && (at & FILE_ATTRIBUTE_DIRECTORY);
    if (at == 0xFFFFFFFFUL)
        return GetLastError();
    if ((fn == 1 || fn == 4) && MoveFileA(a, b))
        return 0;
    if (fn == 4)
        return GetLastError();
    if (dir) {
        if (b) {                        /* nicht in sich selbst hinein    */
            u32 n = slen(a), i;
            for (i = 0; i < n && (a[i] == b[i] || ((a[i] ^ b[i]) == 32 && (a[i] | 32) >= 'a')); i++)
                ;
            if (i == n && (!b[n] || b[n] == '\\'))
                return ERROR_ACCESS_DENIED;
            if (!CreateDirectoryA(b, 0) && GetFileAttributesA(b) == 0xFFFFFFFFUL)
                return GetLastError();
        }
        e = fo_all(fn, a, "*", b, 0);
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_NO_MORE_FILES)
            e = 0;
        return e || fn == 2 || RemoveDirectoryA(a) ? e : GetLastError();
    }
    if (b && !CopyFileA(a, b, FALSE))
        return GetLastError();
    return fn == 2 || DeleteFileA(a) ? 0 : GetLastError();
}
K32 int WINAPI SHFileOperationA(struct fop *f)
{
    const char *a, *b = f->to, *q;
    char d[MAX_PATH], t[MAX_PATH];
    DWORD e = 0, at;
    u32 k;
    BOOL viele, joker;
    f->abort = FALSE;
    if (!f->from || f->fn < 1 || f->fn > 4 || (f->fn != 3 && !b))
        return ERROR_INVALID_PARAMETER;
    viele = f->from[slen(f->from) + 1] != 0;
    for (a = f->from; *a && !e; a += slen(a) + 1) {
        GetFullPathNameA(a, sizeof(d), d, 0);   /* absolut: sonst loescht ein leerer Name zu viel */
        for (k = 0, joker = FALSE, q = d; *q; q++) {
            if (*q == '*' || *q == '?')
                joker = TRUE;
            if (*q == '\\')
                k = (u32)(q - d) + 1;
        }
        if (joker) {
            char m[MAX_PATH];
            scpy(m, d + k, sizeof(m));
            d[k > 3 ? k - 1 : k] = 0;
            e = fo_all(f->fn, d, m, f->fn == 3 ? 0 : b, f->fl);
        } else if (f->fn == 3)
            e = d[k] ? fo_one(3, d, 0) : ERROR_ACCESS_DENIED;   /* nie ein ganzes Laufwerk */
        else {
            at = GetFileAttributesA(b);
            if (!(f->fl & 1) && f->fn != 4 && (viele || (at != 0xFFFFFFFFUL && (at & FILE_ATTRIBUTE_DIRECTORY))))
                fo_join(t, b, d + k);
            else
                GetFullPathNameA(b, sizeof(t), t, 0);
            e = fo_one(f->fn, d, t);
        }
        if (f->fl & 1)
            b += slen(b) + 1;
    }
    return (int)e;
}
K32 int WINAPI SHFileOperation(struct fop *f) { return SHFileOperationA(f); }

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL (Win32s): Dateien, Verzeichnisse, Laufwerke und Zeit ueber
 * INT 21h der Win16-Schicht (SysDos) - so gelten deren Regeln (SHARE, "nicht
 * bereit"-Dialog, Freigabe beim Programmende) auch hier. docs/WIN32S.md.
 */
#include "k32.h"

static u32 cur_drive(void);

/* ---- INT 21h ---------------------------------------------------------------- */
BOOL dos(u32 ax, u32 bx, u32 cx, u32 dx)
{
    struct w32regs *r = REGS;
    r->ax = (u16)ax;
    r->bx = (u16)bx;
    r->cx = (u16)cx;
    r->dx = (u16)dx;
    if (!SysDos(r))
        return TRUE;
    return fail(r->ax ? r->ax : ERROR_GEN_FAILURE);     /* Nummern gleich */
}
void a2o(char *d, const char *s, u32 max)
{
    const u16 *t = cp_tab(CP_OEMCP);
    while (--max && *s) {
        *d++ = (u8)*s < 0x80 ? *s : (char)w2a(a2w(*s), t);
        s++;
    }
    *d = 0;
}
void o2a(char *s)
{
    const u16 *t = cp_tab(CP_OEMCP), *a = cp_tab(CP_ACP);
    for (; *s; s++)
        if ((u8)*s >= 0x80)
            *s = (char)w2a(t[(u8)*s - 0x80], a);
}
char *path_in(const char *p, u32 ofs)
{
    char *b = IOBUF + ofs, *q;
    a2o(b, p, MAX_PATH);
    for (q = b; *q; q++)
        if (*q == '/')
            *q = '\\';
    return b;
}
#define P0 W32E_IO
#define P1 (W32E_IO + 0x200)

/* ---- Eintraege mit langen Namen (gui/w32file.c) ------------------------------ */
#define ENT     ((struct w32ent *)IOBUF)
#define EDIR    (IOBUF + 0x400)
#define EPAT    (IOBUF + 0x600)
/* Pfad zerlegen: Verzeichnis nach EDIR, letzter Teil nach EPAT (OEM) */
static void split(const char *p)
{
    char *b = path_in(p, 0x400), *q, *l = 0;
    for (q = b; *q; q++)
        if (*q == '\\' || *q == ':')
            l = q;
    q = l ? l + 1 : b;
    mcpy(EPAT, q, slen(q) + 1);
    *q = 0;
    if (l && *l == '\\' && l > b && l[-1] != ':')
        *l = 0;
}
/* Datei oder Verzeichnis p -> Eintrag in ENT; sonst 0 mit Fehler 2, 3, 21 */
static struct w32ent *look(const char *p)
{
    char t[MAX_PATH], *q;
    u32 n, r;
    scpy(t, p, sizeof(t));
    for (q = t; *q; q++)
        if (*q == '/')
            *q = '\\';
    for (n = slen(t); n > 1 && t[n - 1] == '\\' && t[n - 2] != ':'; )
        t[--n] = 0;
    for (q = t; *q; q++)
        if (*q == '*' || *q == '?') {
            err(ERROR_INVALID_NAME);
            return 0;
        }
    if (n && t[n - 1] == '.' && (n == 1 || t[n - 2] == '\\' || t[n - 2] == ':' || t[n - 2] == '.')) {
        scpy(t, p, sizeof(t));          /* "." und "..": voller Pfad      */
        GetFullPathNameA(t, sizeof(t), t, 0);
        n = slen(t);
    }
    if (!n || t[n - 1] == '\\' || t[n - 1] == ':') {
        u32 d = t[0] && t[1] == ':' ? (u32)((t[0] | 32) - 'a') : cur_drive();
        if (!n || !SysDriveType(d)) {
            err(ERROR_PATH_NOT_FOUND);
            return 0;
        }
        mset(ENT, 0, sizeof(struct w32ent));    /* Stamm                  */
        ENT->attr = 0x10;
        return ENT;
    }
    split(t);
    r = SysEnt(0);
    if (!(r & 0x80000000UL))
        return ENT;
    r &= 0xFFFF;
    if (r == 18) {
        r = ERROR_FILE_NOT_FOUND;       /* oder fehlt das Verzeichnis?    */
        for (q = t + n; q > t && q[-1] != '\\' && q[-1] != ':'; q--)
            ;
        if (q > t + 1 && q[-1] == '\\' && q[-2] != ':') {
            q[-1] = 0;
            if (!look(t) || !(ENT->attr & 0x10))
                r = ERROR_PATH_NOT_FOUND;
        }
    }
    err(r);
    return 0;
}
static BOOL is_dev(const char *n)       /* NUL, PRN, COM1 ...             */
{
    static const char dev[] = "NUL\0PRN\0AUX\0COM1\0COM2\0COM3\0COM4\0LPT1\0LPT2\0LPT3\0";
    const char *d;
    for (d = dev; *d; d += slen(d) + 1)
        if (!sicmp(n, d))
            return TRUE;
    return FALSE;
}

/* ---- Oeffnen, Lesen, Schreiben --------------------------------------------- */
#define FL_DEL 1                        /* beim Schliessen loeschen       */

K32 HANDLE WINAPI CreateFileA(LPCSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa,
                              DWORD disp, DWORD fl, HANDLE tmpl)
{
    HANDLE h;
    struct hnd *p;
    u32 mode, attr = fl & 0x27, dh, exist, n;
    char full[MAX_PATH];
    (void)sa; (void)tmpl;
    if (!name || !*name || disp < CREATE_NEW || disp > TRUNCATE_EXISTING) {
        err(name ? ERROR_PATH_NOT_FOUND : ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (!sicmp(name, "CONIN$") || !sicmp(name, "CONOUT$") || !sicmp(name, "CON")) {
        err(ERROR_FILE_NOT_FOUND);      /* Win32s hat keine Konsole       */
        return INVALID_HANDLE_VALUE;
    }
    mode = acc & GENERIC_WRITE ? (acc & GENERIC_READ ? 2 : 1) : 0;
    mode |= share & FILE_SHARE_WRITE ? (share & FILE_SHARE_READ ? 0x40 : 0x30) :
            share & FILE_SHARE_READ ? 0x20 : 0x10;
    exist = is_dev(name) || look(name) != 0;
    if (exist && !is_dev(name) && (ENT->attr & 0x10)) {
        err(ERROR_ACCESS_DENIED);       /* Verzeichnis                    */
        return INVALID_HANDLE_VALUE;
    }
    if (disp == CREATE_NEW && exist) {
        err(ERROR_FILE_EXISTS);
        return INVALID_HANDLE_VALUE;
    }
    if ((disp == OPEN_EXISTING || disp == TRUNCATE_EXISTING) && !exist && GetLastError() != ERROR_FILE_NOT_FOUND
        && GetLastError() != ERROR_PATH_NOT_FOUND)
        exist = 1;                      /* nicht bereit: DOS fragt nach   */
    path_in(name, 0);
    if (exist && (disp != CREATE_ALWAYS || is_dev(name))) {
        if (!dos(0x3D00 | mode, 0, 0, P0))
            return INVALID_HANDLE_VALUE;
        dh = REGS->ax;
        if (disp == TRUNCATE_EXISTING && !dos(0x4000, dh, 0, P0)) {
            dos(0x3E00, dh, 0, 0);
            return INVALID_HANDLE_VALUE;
        }
    } else if (disp == OPEN_EXISTING || disp == TRUNCATE_EXISTING) {
        if (GetLastError() != ERROR_PATH_NOT_FOUND)
            err(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    } else {
        if (exist) {                    /* CREATE_ALWAYS: oeffnen prueft,
                                           ob sie jemand anders benutzt   */
            if (!dos(0x3D12, 0, 0, P0))
                return INVALID_HANDLE_VALUE;
            dos(0x3E00, REGS->ax, 0, 0);
        }
        if (!dos(0x3C00, 0, attr, P0))
            return INVALID_HANDLE_VALUE;
        dh = REGS->ax;
    }
    if (!(h = h_new(H_FILE, dh))) {
        dos(0x3E00, dh, 0, 0);
        return INVALID_HANDLE_VALUE;
    }
    p = h_get(h, H_FILE);
    if (fl & FILE_FLAG_DELETE_ON_CLOSE)
        p->fl |= FL_DEL;
    /* voller Pfad: das Verzeichnis kann sich bis zum Schliessen aendern  */
    if (!is_dev(name) && (n = GetFullPathNameA(name, sizeof(full), full, 0)) != 0 && n < sizeof(full))
        name = full;
    if ((p->p = HeapAlloc(heap0, 0, slen(name) + 1)) != 0)
        scpy(p->p, name, MAX_PATH);
    err((disp == CREATE_ALWAYS || disp == OPEN_ALWAYS) && exist ? ERROR_ALREADY_EXISTS : 0);
    return h;
}
void file_close(struct hnd *p)
{
    dos(0x3E00, p->v, 0, 0);
    if ((p->fl & FL_DEL) && p->p)
        DeleteFileA(p->p);
    if (p->p)
        HeapFree(heap0, 0, p->p);
}
static struct hnd *fh(HANDLE h) { return h_get(h, H_FILE); }
/* mit OVERLAPPED: die Stelle steht dort, fertig ist der Auftrag sofort   */
static BOOL ov_begin(HANDLE h, LPOVERLAPPED ov)
{
    if (!ov)
        return TRUE;
    ov->Internal = ov->InternalHigh = 0;
    if (ov->hEvent)
        ResetEvent(ov->hEvent);
    if (GetFileType(h) != FILE_TYPE_DISK)
        return TRUE;
    if (ov->OffsetHigh)
        return fail(ERROR_INVALID_PARAMETER);
    return dos(0x4200, fh(h)->v, ov->Offset >> 16, ov->Offset);
}
static BOOL ov_end(LPOVERLAPPED ov, u32 n)
{
    if (ov) {
        ov->InternalHigh = n;
        if (ov->hEvent)
            SetEvent(ov->hEvent);
    }
    return TRUE;
}

K32 BOOL WINAPI ReadFile(HANDLE h, LPVOID p, DWORD n, LPDWORD done, LPOVERLAPPED ov)
{
    struct hnd *f = h_get(h, 0);
    u32 k, r = 0, want = n;
    if (done)
        *done = 0;
    if (!f)
        return FALSE;
    if (f->type == H_PIPE)
        return pipe_read(h, p, n, done);
    if (f->type != H_FILE)
        return fail(ERROR_INVALID_HANDLE);
    if (!ov_begin(h, ov))
        return FALSE;
    while (n) {
        k = n > W32E_IOSZ ? W32E_IOSZ : n;
        if (!dos(0x3F00, f->v, k, P0))
            return FALSE;
        k = REGS->ax;
        mcpy((u8 *)p + r, IOBUF, k);
        r += k;
        n -= k;
        if (done)
            *done = r;
        if (k < W32E_IOSZ)
            break;
    }
    if (ov && !r && want)               /* so meldet NT hier das Ende      */
        return fail(ERROR_HANDLE_EOF);
    return ov_end(ov, r);
}
K32 BOOL WINAPI WriteFile(HANDLE h, LPCVOID p, DWORD n, LPDWORD done, LPOVERLAPPED ov)
{
    struct hnd *f = h_get(h, 0);
    u32 k, r = 0;
    if (done)
        *done = 0;
    if (!f)
        return FALSE;
    if (f->type == H_PIPE)
        return pipe_write(h, p, n, done);
    if (f->type != H_FILE)
        return fail(ERROR_INVALID_HANDLE);
    if (!ov_begin(h, ov))
        return FALSE;
    while (n) {
        k = n > W32E_IOSZ ? W32E_IOSZ : n;
        mcpy(IOBUF, (const u8 *)p + r, k);
        if (!dos(0x4000, f->v, k, P0))
            return FALSE;
        r += REGS->ax;
        if (done)
            *done = r;
        if (REGS->ax < k)
            return fail(ERROR_DISK_FULL);
        n -= k;
    }
    return ov_end(ov, r);
}
K32 DWORD WINAPI SetFilePointer(HANDLE h, LONG d, PLONG hi, DWORD how)
{
    struct hnd *f = fh(h);
    if (!f)
        return 0xFFFFFFFFUL;
    if (how > 2 || (hi && *hi && *hi != -1)) {
        err(ERROR_INVALID_PARAMETER);
        return 0xFFFFFFFFUL;
    }
    if (how == 1 && d < 0) {            /* vor den Anfang: Fehler         */
        if (!dos(0x4201, f->v, 0, 0))
            return 0xFFFFFFFFUL;
        if ((u32)-d > (REGS->ax | (u32)REGS->dx << 16)) {
            err(ERROR_NEGATIVE_SEEK);
            return 0xFFFFFFFFUL;
        }
    } else if (how == 0 && d < 0 && !hi) {
        err(ERROR_NEGATIVE_SEEK);
        return 0xFFFFFFFFUL;
    }
    if (!dos(0x4200 | how, f->v, (u32)d >> 16, d))
        return 0xFFFFFFFFUL;
    if (hi)
        *hi = 0;
    err(0);
    return REGS->ax | (u32)REGS->dx << 16;
}
K32 BOOL WINAPI SetEndOfFile(HANDLE h)
{
    struct hnd *f = fh(h);
    return f && dos(0x4000, f->v, 0, P0);
}
K32 BOOL WINAPI FlushFileBuffers(HANDLE h)
{
    struct hnd *f = fh(h);
    return f && dos(0x6800, f->v, 0, 0);
}
K32 DWORD WINAPI GetFileSize(HANDLE h, LPDWORD hi)
{
    u32 pos, n;
    struct hnd *f = fh(h);
    if (!f || !dos(0x4201, f->v, 0, 0))
        return 0xFFFFFFFFUL;
    pos = REGS->ax | (u32)REGS->dx << 16;
    if (!dos(0x4202, f->v, 0, 0))
        return 0xFFFFFFFFUL;
    n = REGS->ax | (u32)REGS->dx << 16;
    dos(0x4200, f->v, pos >> 16, pos);
    if (hi)
        *hi = 0;
    return n;
}
K32 DWORD WINAPI GetFileType(HANDLE h)
{
    struct hnd *f = h_get(h, 0);
    if (f && f->type == H_PIPE)
        return FILE_TYPE_PIPE;
    if (!(f = fh(h)))
        return FILE_TYPE_UNKNOWN;
    return dos(0x4400, f->v, 0, 0) && (REGS->dx & 0x80) ? FILE_TYPE_CHAR : FILE_TYPE_DISK;
}
static BOOL lock(HANDLE h, u32 ax, u32 off, u32 n)
{
    struct hnd *f = fh(h);
    if (!f)
        return FALSE;
    REGS->si = (u16)(n >> 16);
    REGS->di = (u16)n;
    return dos(ax, f->v, off >> 16, off);
}
K32 BOOL WINAPI LockFile(HANDLE h, DWORD lo, DWORD hi, DWORD n, DWORD nh)
{
    (void)hi; (void)nh;
    return lock(h, 0x5C00, lo, n);
}
K32 BOOL WINAPI UnlockFile(HANDLE h, DWORD lo, DWORD hi, DWORD n, DWORD nh)
{
    (void)hi; (void)nh;
    return lock(h, 0x5C01, lo, n);
}

/* _lopen ...: HFILE ist wie bei Win32 derselbe Griff */
K32 HFILE WINAPI _lopen(LPCSTR n, int m)
{
    static const u8 sh[] = { 3, 0, 1, 2, 3, 3, 3, 3 };  /* 0: Kompatibel  */
    int a = m & 3;
    return (HFILE)CreateFileA(n, a == 0 ? GENERIC_READ : a == 1 ? GENERIC_WRITE :
                              GENERIC_READ | GENERIC_WRITE, sh[m >> 4 & 7], 0, OPEN_EXISTING, 0, 0);
}
K32 HFILE WINAPI _lcreat(LPCSTR n, int attr)
{
    return (HFILE)CreateFileA(n, GENERIC_READ | GENERIC_WRITE, 3, 0, CREATE_ALWAYS, attr & 7, 0);
}
K32 UINT WINAPI _lread(HFILE h, LPVOID p, UINT n)
{
    DWORD k;
    return ReadFile((HANDLE)h, p, n, &k, 0) ? k : HFILE_ERROR;
}
K32 UINT WINAPI _lwrite(HFILE h, LPCCH p, UINT n)
{
    DWORD k;
    if (!n)
        return SetEndOfFile((HANDLE)h) ? 0 : HFILE_ERROR;
    return WriteFile((HANDLE)h, p, n, &k, 0) || k ? k : HFILE_ERROR;
}
K32 long WINAPI _hread(HFILE h, LPVOID p, long n) { return _lread(h, p, n); }
K32 long WINAPI _hwrite(HFILE h, LPCCH p, long n) { return _lwrite(h, p, n); }
K32 LONG WINAPI _llseek(HFILE h, LONG d, int how) { return SetFilePointer((HANDLE)h, d, 0, how); }
K32 HFILE WINAPI _lclose(HFILE h) { return CloseHandle((HANDLE)h) ? 0 : HFILE_ERROR; }

#define HINF ((struct w32hinfo *)IOBUF)
K32 HFILE WINAPI OpenFile(LPCSTR n, LPOFSTRUCT o, UINT m)
{
    HANDLE h;
    char *f;
    if (m & OF_REOPEN)
        n = (LPCSTR)o->szPathName;
    mset(o, 0, 8);
    o->cBytes = sizeof(*o);
    if (!(m & OF_REOPEN)) {
        char b[MAX_PATH];
        if ((m & (OF_CREATE | OF_PARSE)) || !SearchPathA(0, n, 0, sizeof(b), b, &f))
            GetFullPathNameA(n, sizeof(b), b, &f);
        scpy((char *)o->szPathName, b, OFS_MAXPATHNAME);
    }
    n = (LPCSTR)o->szPathName;
    if (m & OF_PARSE)
        return 0;
    if (m & OF_DELETE) {
        if (DeleteFileA(n))
            return 1;
        o->nErrCode = (WORD)GetLastError();
        return HFILE_ERROR;
    }
    h = m & OF_CREATE ? (HANDLE)_lcreat(n, 0) : (HANDLE)_lopen(n, m & 0x73);
    if (h == INVALID_HANDLE_VALUE) {
        o->nErrCode = (WORD)GetLastError();
        return HFILE_ERROR;
    }
    o->fFixedDisk = 1;
    if (SysHInfo(fh(h)->v, 0)) {
        o->Reserved1 = HINF->date;
        o->Reserved2 = HINF->time;
    }
    if (m & OF_EXIST) {
        CloseHandle(h);
        return 1;
    }
    return (HFILE)h;
}

/* ---- Verzeichnisse und Namen ------------------------------------------------ */
static u32 del_gen;                     /* zaehlt Loeschen (FindNextFile)  */
K32 BOOL WINAPI DeleteFileA(LPCSTR n) { path_in(n, 0); del_gen++; return dos(0x4100, 0, 0, P0); }
K32 BOOL WINAPI RemoveDirectoryA(LPCSTR n)
{
    if (!look(n))                       /* DOS meldet hier immer 3 (Pfad) */
        return FALSE;
    path_in(n, 0);
    del_gen++;
    return dos(0x3A00, 0, 0, P0);
}
K32 BOOL WINAPI CreateDirectoryA(LPCSTR n, LPSECURITY_ATTRIBUTES sa)
{
    (void)sa;
    if (look(n))
        return fail(ERROR_ALREADY_EXISTS);
    path_in(n, 0);
    return dos(0x3900, 0, 0, P0);
}
static BOOL copy(LPCSTR a, LPCSTR b, BOOL excl, BOOL sync)
{
    HANDLE s, d;
    char *buf;
    DWORD n, w;
    FILETIME t;
    BOOL ok = FALSE;
    s = CreateFileA(a, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (s == INVALID_HANDLE_VALUE)
        return FALSE;
    d = CreateFileA(b, GENERIC_WRITE, 0, 0, excl ? CREATE_NEW : CREATE_ALWAYS, 0, 0);
    if (d != INVALID_HANDLE_VALUE && (buf = HeapAlloc(heap0, 0, 0x8000)) != 0) {
        while ((ok = ReadFile(s, buf, 0x8000, &n, 0)) != 0 && n)
            if ((ok = WriteFile(d, buf, n, &w, 0)) == 0)
                break;
        HeapFree(heap0, 0, buf);
        if (ok && sync)                 /* die Quelle wird gleich geloescht */
            ok = FlushFileBuffers(d);
        n = GetLastError();
        if (ok && GetFileTime(s, 0, 0, &t))
            SetFileTime(d, 0, 0, &t);
        err(n);
    }
    n = GetLastError();
    CloseHandle(s);
    if (d != INVALID_HANDLE_VALUE) {
        CloseHandle(d);
        if (!ok)
            DeleteFileA(b);
        else if ((w = GetFileAttributesA(a)) != 0xFFFFFFFFUL && (w & 7))
            SetFileAttributesA(b, w & 0x27);
    }
    err(n);
    return ok;
}
K32 BOOL WINAPI CopyFileA(LPCSTR a, LPCSTR b, BOOL excl) { return copy(a, b, excl, FALSE); }
K32 BOOL WINAPI MoveFileA(LPCSTR a, LPCSTR b)
{
    path_in(a, 0);
    path_in(b, 0x200);
    REGS->di = P1;
    del_gen++;
    if (dos(0x5600, 0, 0, P0))
        return TRUE;
    if (GetLastError() == ERROR_FILE_EXISTS)
        return fail(ERROR_ALREADY_EXISTS);
    if (GetLastError() != ERROR_NOT_SAME_DEVICE)
        return FALSE;
    return copy(a, b, TRUE, TRUE) && DeleteFileA(a);
}
K32 BOOL WINAPI MoveFileExA(LPCSTR a, LPCSTR b, DWORD fl)
{
    if (!b || (fl & MOVEFILE_DELAY_UNTIL_REBOOT))
        return fail(ERROR_CALL_NOT_IMPLEMENTED);        /* wie Windows 95 */
    if ((fl & MOVEFILE_REPLACE_EXISTING) && sicmp(a, b) && look(a) && look(b)) {
        if (ENT->attr & 0x11)
            return fail(ERROR_ACCESS_DENIED);
        if (!DeleteFileA(b))
            return FALSE;
    }
    return MoveFileA(a, b);
}
K32 DWORD WINAPI GetFileAttributesA(LPCSTR n)
{
    u32 e, k = slen(sys_dir);
    char c;
    if (n && look(n))
        return ENT->attr & 0x3F ? ENT->attr & 0x3F : FILE_ATTRIBUTE_NORMAL;
    e = n ? GetLastError() : ERROR_PATH_NOT_FOUND;
    /* eingebaute Module (COMMDLG.DLL ...) sieht nur INT 21h; nicht bereit:
       dort fragt der Dialog nach */
    if (n && slen(n) > k && k && (n[k] == '\\' || e == ERROR_NOT_READY)) {
        c = n[k];
        path_in(n, 0);
        IOBUF[k] = 0;
        if (e == ERROR_NOT_READY || !sicmp(IOBUF, sys_dir)) {
            IOBUF[k] = c;
            if (dos(0x4300, 0, 0, P0))
                return REGS->cx & 0x3F ? REGS->cx & 0x3F : FILE_ATTRIBUTE_NORMAL;
        }
    }
    err(e);
    return 0xFFFFFFFFUL;
}
K32 BOOL WINAPI SetFileAttributesA(LPCSTR n, DWORD a)
{
    path_in(n, 0);
    return dos(0x4301, 0, a & 0x27, P0);
}
static u32 cur_drive(void) { dos(0x1900, 0, 0, 0); return REGS->ax & 0xFF; }
/* aktuelles Verzeichnis von Laufwerk d (0 = A) mit "X:\" -> b */
static BOOL cur_dir(u32 d, char *b)
{
    if (!SysCurDir(d))
        return FALSE;
    scpy(b, IOBUF, MAX_PATH);
    o2a(b);
    return TRUE;
}
static DWORD give(LPSTR d, u32 n, const char *s)        /* Laenge oder Bedarf */
{
    u32 k = slen(s);
    if (k >= n)
        return k + 1;
    scpy(d, s, n);
    return k;
}
K32 DWORD WINAPI GetCurrentDirectoryA(DWORD n, LPSTR p)
{
    char b[MAX_PATH];
    u32 k;
    if (!cur_dir(cur_drive(), b))
        return 0;
    if ((k = slen(b)) > 3 && b[k - 1] == '\\')  /* nur der Stamm endet mit \ */
        b[k - 1] = 0;
    return give(p, n, b);
}
K32 BOOL WINAPI SetCurrentDirectoryA(LPCSTR n)
{
    char *p = path_in(n, 0);
    u32 d = 26, k = slen(p);
    if (p[0] && p[1] == ':')
        d = (p[0] | 32) - 'a';
    if (k > 1 && p[k - 1] == '\\' && !(k == 3 && p[1] == ':'))
        p[k - 1] = 0;
    if (!(k == 2 && d < 26) && !dos(0x3B00, 0, 0, P0))
        return FALSE;
    if (d < 26) {
        dos(0x0E00, 0, 0, d);
        if (cur_drive() != d)
            return fail(ERROR_PATH_NOT_FOUND);
    }
    return TRUE;
}
K32 DWORD WINAPI GetFullPathNameA(LPCSTR n, DWORD max, LPSTR out, LPSTR *file)
{
    char b[MAX_PATH * 2];
    u32 o, k, r, start = 3, weg;
    if (!n || !*n)
        return 0;
    if ((n[0] == '\\' || n[0] == '/') && (n[1] == '\\' || n[1] == '/')) {
        b[0] = b[1] = '\\';             /* UNC                            */
        o = start = 2;
        n += 2;
    } else {
        u32 d = n[1] == ':' ? (u32)((n[0] | 32) - 'a') : cur_drive();
        if (n[1] == ':')
            n += 2;
        if (*n == '\\' || *n == '/') {
            b[0] = (char)('A' + d);
            b[1] = ':';
            b[2] = '\\';
            b[3] = 0;
        } else if (!cur_dir(d, b)) {
            b[0] = (char)('A' + d);
            scpy(b + 1, ":\\", 3);
        }
        o = slen(b);
        if (b[o - 1] != '\\')
            b[o++] = '\\';
    }
    weg = !*n;                          /* endet auf ".": ohne \ hinten   */
    while (*n && o < MAX_PATH) {
        while (*n == '\\' || *n == '/')
            n++;
        for (k = 0; n[k] && n[k] != '\\' && n[k] != '/'; k++)
            ;
        if (!k)
            break;
        weg = n[0] == '.' && (k == 1 || k == 2 && n[1] == '.') && !n[k];
        if (k == 1 && n[0] == '.')
            ;
        else if (k == 2 && n[0] == '.' && n[1] == '.') {
            if (o > start)
                for (o--; o > start && b[o - 1] != '\\'; o--)
                    ;
        } else {
            if (k > MAX_PATH - o)
                k = MAX_PATH - o;
            mcpy(b + o, n, k);
            o += k;
            if (n[k])
                b[o++] = '\\';
        }
        n += k;
    }
    if (weg && o > start && b[o - 1] == '\\')
        o--;
    b[o] = 0;
    r = give(out, max, b);
    if (r < max && file) {
        for (k = r; k && out[k - 1] != '\\'; k--)
            ;
        *file = out[k] ? out + k : 0;
    }
    return r;
}
K32 DWORD WINAPI GetShortPathNameA(LPCSTR n, LPSTR p, DWORD max)
{
    char b[MAX_PATH], o[MAX_PATH];
    u32 i = 0, k = 0, e, l;
    char c;
    if (!n || GetFileAttributesA(n) == 0xFFFFFFFFUL)
        return 0;
    scpy(b, n, sizeof(b));
    while (b[i]) {
        for (e = i; b[e] && b[e] != '\\' && b[e] != '/' && b[e] != ':'; e++)
            ;
        c = b[e];
        b[e] = 0;
        l = e - i;
        if (l && !(b[i] == '.' && (l == 1 || l == 2 && b[i + 1] == '.')) &&
            look(b) && ENT->sname[0]) {
            scpy(o + k, (char *)ENT->sname, sizeof(o) - k);
            o2a(o + k);
        } else
            scpy(o + k, b + i, sizeof(o) - k);
        k = slen(o);
        b[e] = c;
        if (c && k + 1 < sizeof(o))
            o[k++] = c;
        o[k] = 0;
        i = c ? e + 1 : e;
    }
    return give(p, max, o);
}
K32 DWORD WINAPI SearchPathA(LPCSTR path, LPCSTR n, LPCSTR ext, DWORD max, LPSTR out, LPSTR *file)
{
    char f[MAX_PATH], b[MAX_PATH], t[MAX_PATH];
    const char *q, *dot = 0;
    u32 i, k;
    BOOL dir = FALSE;
    for (q = n; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':')
            dir = TRUE, dot = 0;
        else if (*q == '.')
            dot = q;
    scpy(f, n, sizeof(f) - 4);
    if (!dot && ext)
        scpy(f + slen(f), ext, 5);
    if (dir) {
        if (GetFileAttributesA(f) != 0xFFFFFFFFUL)
            return GetFullPathNameA(f, max, out, file);
        err(ERROR_FILE_NOT_FOUND);
        return 0;
    }
    /* Verzeichnis des Programms, aktuelles, System, Windows, PATH */
    for (i = path ? 4 : 0; ; i++) {
        b[0] = 0;
        if (i == 0) {
            scpy(b, SPATH, sizeof(b));
            for (k = slen(b); k && b[k - 1] != '\\'; k--)
                ;
            b[k] = 0;
        } else if (i == 2)
            scpy(b, sys_dir, sizeof(b));
        else if (i == 3)
            scpy(b, win_dir, sizeof(b));
        else if (i >= 4) {
            if (i == 4 && !path && !(path = env_get("PATH")))
                break;
            while (*path == ';')
                path++;
            if (!*path)
                break;
            for (k = 0; *path && *path != ';'; path++)
                if (k < sizeof(b) - 14)
                    b[k++] = *path;
            b[k] = 0;
        }
        k = slen(b);
        if (k && b[k - 1] != '\\' && b[k - 1] != ':')
            b[k++] = '\\';
        scpy(b + k, f, sizeof(b) - k);
        if (GetFileAttributesA(b) != 0xFFFFFFFFUL) {
            GetFullPathNameA(b, sizeof(t), t, 0);
            return GetFullPathNameA(t, max, out, file);
        }
    }
    err(ERROR_FILE_NOT_FOUND);
    return 0;
}
K32 DWORD WINAPI GetTempPathA(DWORD n, LPSTR p)
{
    char b[MAX_PATH];
    const char *t = env_get("TMP");
    u32 k;
    if (!t)
        t = env_get("TEMP");
    if (t)
        scpy(b, t, sizeof(b) - 1);
    else
        cur_dir(cur_drive(), b);
    k = slen(b);
    if (k && b[k - 1] != '\\')
        scpy(b + k, "\\", 2);
    return give(p, n, b);
}
K32 UINT WINAPI GetTempFileNameA(LPCSTR dir, LPCSTR pre, UINT u, LPSTR out)
{
    static const char hex[] = "0123456789ABCDEF";
    u32 v = u ? u : GetTickCount(), k, i, t;
    HANDLE h;
    scpy(out, dir, MAX_PATH - 14);
    k = slen(out);
    if (k && out[k - 1] != '\\')
        out[k++] = '\\';
    for (i = 0; pre && pre[i] && i < 3; i++)
        out[k++] = pre[i];
    for (t = 0; t < 0x10000; t++, v++) {
        if (!(v & 0xFFFF))
            v++;
        for (i = 0; i < 4; i++)
            out[k + i] = hex[v >> (12 - 4 * i) & 15];
        scpy(out + k + 4, ".TMP", 5);
        if (u)
            return v & 0xFFFF;
        h = CreateFileA(out, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return v & 0xFFFF;
        }
        if (GetLastError() != ERROR_FILE_EXISTS)
            return 0;
    }
    return 0;
}

/* ---- Zeit -------------------------------------------------------------------- */
static LONG tz_bias;                    /* UTC = Ortszeit + tz_bias Minuten */
static char tz_name[4];
extern unsigned __int64 mul32(u32, u32);
#pragma aux mul32 = "mul edx" __parm [__eax] [__edx] __value [__edx __eax];

static u32 days(u32 y, u32 m, u32 d)    /* seit 1.1.1601                  */
{
    static const u16 md[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    u32 n = y - 1601, r = n * 365 + n / 4 - n / 100 + n / 400 + md[m - 1] + d - 1;
    if (m > 2 && !(y & 3) && (y % 100 || !(y % 400)))
        r++;
    return r;
}
static u8 mdays(u32 y, u32 m)
{
    static const u8 t[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && !(y & 3) && (y % 100 || !(y % 400)) ? 29 : t[m - 1];
}
static void ft_set(FILETIME *f, unsigned __int64 v)
{
    f->dwLowDateTime = (u32)v;
    f->dwHighDateTime = ((u32 *)&v)[1];
}
static unsigned __int64 ft_get(const FILETIME *f)
{
    unsigned __int64 v;
    ((u32 *)&v)[0] = f->dwLowDateTime;
    ((u32 *)&v)[1] = f->dwHighDateTime;
    return v;
}
K32 BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *s, LPFILETIME f)
{
    unsigned __int64 ms, r;
    if (s->wYear < 1601 || !s->wMonth || s->wMonth > 12 || !s->wDay ||
        s->wDay > mdays(s->wYear, s->wMonth) || s->wHour > 23 || s->wMinute > 59 ||
        s->wSecond > 59 || s->wMilliseconds > 999)
        return fail(ERROR_INVALID_PARAMETER);
    ms = mul32(days(s->wYear, s->wMonth, s->wDay), 86400000UL) +
         ((s->wHour * 60UL + s->wMinute) * 60UL + s->wSecond) * 1000UL + s->wMilliseconds;
    r = mul32((u32)ms, 10000);          /* in 100 ns                      */
    ((u32 *)&r)[1] += ((u32 *)&ms)[1] * 10000UL;
    ft_set(f, r);
    return TRUE;
}
K32 BOOL WINAPI FileTimeToSystemTime(const FILETIME *f, LPSYSTEMTIME s)
{
    u32 h = f->dwHighDateTime, l = f->dwLowDateTime, d, t, y, m;
    if (h & 0x80000000UL)
        return fail(ERROR_INVALID_PARAMETER);
    div64(&h, &l, 10000);
    t = div64(&h, &l, 86400000UL);
    d = l;
    s->wMilliseconds = (WORD)(t % 1000);
    t /= 1000;
    s->wSecond = (WORD)(t % 60);
    t /= 60;
    s->wMinute = (WORD)(t % 60);
    s->wHour = (WORD)(t / 60);
    s->wDayOfWeek = (WORD)((d + 1) % 7);        /* 1.1.1601: Montag       */
    y = 1601 + d / 366;
    while (days(y + 1, 1, 1) <= d)
        y++;
    for (m = 12; days(y, m, 1) > d; m--)
        ;
    s->wYear = (WORD)y;
    s->wMonth = (WORD)m;
    s->wDay = (WORD)(d - days(y, m, 1) + 1);
    return TRUE;
}
static void shift(FILETIME *o, const FILETIME *i, LONG min)
{
    unsigned __int64 v = ft_get(i), d = mul32(min < 0 ? -min : min, 600000000UL);
    ft_set(o, min < 0 ? v - d : v + d);
}
K32 BOOL WINAPI FileTimeToLocalFileTime(const FILETIME *f, LPFILETIME l) { shift(l, f, -tz_bias); return TRUE; }
K32 BOOL WINAPI LocalFileTimeToFileTime(const FILETIME *l, LPFILETIME f) { shift(f, l, tz_bias); return TRUE; }
K32 LONG WINAPI CompareFileTime(const FILETIME *a, const FILETIME *b)
{
    if (a->dwHighDateTime != b->dwHighDateTime)
        return a->dwHighDateTime < b->dwHighDateTime ? -1 : 1;
    return a->dwLowDateTime < b->dwLowDateTime ? -1 : a->dwLowDateTime > b->dwLowDateTime;
}
K32 BOOL WINAPI DosDateTimeToFileTime(WORD d, WORD t, LPFILETIME f)
{
    SYSTEMTIME s;
    s.wYear = (d >> 9) + 1980;
    s.wMonth = d >> 5 & 15;
    s.wDay = d & 31;
    s.wHour = t >> 11;
    s.wMinute = t >> 5 & 63;
    s.wSecond = (t & 31) * 2;
    s.wMilliseconds = 0;
    return SystemTimeToFileTime(&s, f);
}
K32 BOOL WINAPI FileTimeToDosDateTime(const FILETIME *f, LPWORD d, LPWORD t)
{
    SYSTEMTIME s;
    if (!FileTimeToSystemTime(f, &s) || s.wYear < 1980 || s.wYear > 2107)
        return fail(ERROR_INVALID_PARAMETER);
    *d = (WORD)((s.wYear - 1980) << 9 | s.wMonth << 5 | s.wDay);
    *t = (WORD)(s.wHour << 11 | s.wMinute << 5 | s.wSecond >> 1);
    return TRUE;
}
K32 VOID WINAPI GetLocalTime(LPSYSTEMTIME s)
{
    u16 h, c;
    dos(0x2A00, 0, 0, 0);
    do {                                /* Mitternacht dazwischen: noch einmal */
        s->wYear = REGS->cx;
        s->wMonth = REGS->dx >> 8;
        s->wDay = REGS->dx & 0xFF;
        s->wDayOfWeek = REGS->ax & 0xFF;
        dos(0x2C00, 0, 0, 0);
        h = REGS->cx;
        c = REGS->dx;
        dos(0x2A00, 0, 0, 0);
    } while (s->wDay != (REGS->dx & 0xFF));
    REGS->cx = h;
    REGS->dx = c;
    s->wHour = REGS->cx >> 8;
    s->wMinute = REGS->cx & 0xFF;
    s->wSecond = REGS->dx >> 8;
    s->wMilliseconds = (REGS->dx & 0xFF) * 10;
}
K32 BOOL WINAPI SetLocalTime(const SYSTEMTIME *s)
{
    if (!dos(0x2B00, 0, s->wYear, s->wMonth << 8 | s->wDay) || (REGS->ax & 0xFF) ||
        !dos(0x2D00, 0, s->wHour << 8 | s->wMinute, s->wSecond << 8 | s->wMilliseconds / 10) ||
        (REGS->ax & 0xFF))
        return fail(ERROR_INVALID_PARAMETER);
    return TRUE;
}
K32 VOID WINAPI GetSystemTime(LPSYSTEMTIME s)
{
    FILETIME f;
    GetLocalTime(s);
    if (tz_bias) {
        SystemTimeToFileTime(s, &f);
        LocalFileTimeToFileTime(&f, &f);
        FileTimeToSystemTime(&f, s);
    }
}
K32 BOOL WINAPI SetSystemTime(const SYSTEMTIME *s)
{
    FILETIME f;
    SYSTEMTIME l;
    return SystemTimeToFileTime(s, &f) && FileTimeToLocalFileTime(&f, &f) &&
           FileTimeToSystemTime(&f, &l) && SetLocalTime(&l);
}
K32 VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME f)
{
    SYSTEMTIME s;
    GetSystemTime(&s);
    SystemTimeToFileTime(&s, f);
}
K32 DWORD WINAPI GetTimeZoneInformation(LPTIME_ZONE_INFORMATION t)
{
    int i;
    mset(t, 0, sizeof(*t));
    t->Bias = tz_bias;
    for (i = 0; i < 3; i++)
        t->StandardName[i] = tz_name[i];
    return TIME_ZONE_ID_UNKNOWN;
}

/* Dateizeiten: DOS kennt nur die letzte Aenderung, in Ortszeit */
static BOOL dos_ft(u16 d, u16 t, FILETIME *f)
{
    f->dwLowDateTime = f->dwHighDateTime = 0;
    return DosDateTimeToFileTime(d, t, f) && LocalFileTimeToFileTime(f, f);
}
K32 BOOL WINAPI GetFileTime(HANDLE h, LPFILETIME c, LPFILETIME a, LPFILETIME w)
{
    struct hnd *f = fh(h);
    FILETIME t;
    if (!f || !SysHInfo(f->v, 0))
        return FALSE;
    dos_ft(HINF->date, HINF->time, &t);
    if (c)
        c->dwLowDateTime = c->dwHighDateTime = 0;
    if (a)
        a->dwLowDateTime = a->dwHighDateTime = 0;
    if (w)
        *w = t;
    return TRUE;
}
K32 BOOL WINAPI SetFileTime(HANDLE h, const FILETIME *c, const FILETIME *a, const FILETIME *w)
{
    struct hnd *f = fh(h);
    FILETIME l;
    WORD d, t;
    (void)c; (void)a;
    if (!f)
        return FALSE;
    if (!w)
        return TRUE;
    if (!FileTimeToLocalFileTime(w, &l) || !FileTimeToDosDateTime(&l, &d, &t))
        return FALSE;
    HINF->mask = 2;
    HINF->date = d;
    HINF->time = t;
    return SysHInfo(f->v, 1) || dos(0x5701, f->v, t, d);
}
K32 BOOL WINAPI GetFileInformationByHandle(HANDLE h, LPBY_HANDLE_FILE_INFORMATION i)
{
    struct hnd *f = fh(h);
    if (!f)
        return FALSE;
    mset(i, 0, sizeof(*i));
    i->dwFileAttributes = f->p ? GetFileAttributesA(f->p) : FILE_ATTRIBUTE_NORMAL;
    GetFileTime(h, 0, 0, &i->ftLastWriteTime);
    i->nFileSizeLow = GetFileSize(h, 0);
    i->nNumberOfLinks = 1;
    i->nFileIndexLow = (u32)h;
    return TRUE;
}

/* ---- Suchen -------------------------------------------------------------------- */
struct find { u32 n, gen; char dir[MAX_PATH], pat[MAX_PATH], last[256]; };
static BOOL find_next(struct find *f, WIN32_FIND_DATAA *d, BOOL first)
{
    u32 r;
    /* seither etwas geloescht: war es der letzte Treffer, rueckt der
       naechste Eintrag auf seine Nummer (wie find in gui/krnl.c) */
    if (!first && f->n && f->gen != del_gen) {
        scpy(EDIR, f->dir, MAX_PATH);
        scpy(EPAT, "*", 2);
        r = SysEnt(f->n - 1);
        if (r != f->n || sicmp((char *)ENT->name, f->last))
            f->n--;
    }
    f->gen = del_gen;
    scpy(EDIR, f->dir, MAX_PATH);
    scpy(EPAT, f->pat, MAX_PATH);
    r = SysEnt(f->n);
    if (r & 0x80000000UL)
        return fail(r & 0xFFFF);
    f->n = r;
    scpy(f->last, (char *)ENT->name, sizeof(f->last));
    mset(d, 0, sizeof(*d));
    d->dwFileAttributes = ENT->attr & 0x3F ? ENT->attr & 0x3F : FILE_ATTRIBUTE_NORMAL;
    dos_ft(ENT->date, ENT->time, &d->ftLastWriteTime);
    d->nFileSizeLow = ENT->size;
    scpy(d->cFileName, (char *)ENT->name, MAX_PATH);
    o2a(d->cFileName);
    if (ENT->sname[0]) {
        scpy(d->cAlternateFileName, (char *)ENT->sname, 14);
        o2a(d->cAlternateFileName);
    }
    return TRUE;
}
K32 HANDLE WINAPI FindFirstFileA(LPCSTR n, LPWIN32_FIND_DATAA d)
{
    HANDLE h;
    struct find *f;
    u32 e;
    if (!(f = HeapAlloc(heap0, HEAP_ZERO_MEMORY, sizeof(*f))))
        return INVALID_HANDLE_VALUE;
    split(n);
    scpy(f->dir, EDIR, MAX_PATH);
    scpy(f->pat, EPAT, MAX_PATH);
    if (find_next(f, d, TRUE)) {
        if ((h = h_new(H_FIND, 0)) != 0) {
            h_get(h, H_FIND)->p = f;
            return h;
        }
        e = ERROR_NO_MORE_FILES;
    } else {
        e = GetLastError();
        if (e == ERROR_NOT_READY) {     /* "nicht bereit"-Dialog          */
            path_in(n, 0);
            if (dos(0x4E00, 0, 0x16, P0) && find_next(f, d, TRUE) && (h = h_new(H_FIND, 0)) != 0) {
                h_get(h, H_FIND)->p = f;
                return h;
            }
        } else {
            o2a(f->dir);
            e = f->dir[0] && !look(f->dir) ? ERROR_PATH_NOT_FOUND : ERROR_FILE_NOT_FOUND;
        }
    }
    HeapFree(heap0, 0, f);
    err(e);
    return INVALID_HANDLE_VALUE;
}
K32 BOOL WINAPI FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA d)
{
    struct hnd *p = h_get(h, H_FIND);
    return p && find_next(p->p, d, FALSE);
}
K32 BOOL WINAPI FindClose(HANDLE h) { return h_get(h, H_FIND) && CloseHandle(h); }

/* ---- Laufwerke ------------------------------------------------------------------- */
static int drv(LPCSTR r) { return r && r[0] ? (r[0] | 32) - 'a' : (int)cur_drive(); }
K32 UINT WINAPI GetDriveTypeA(LPCSTR r)
{
    int d = drv(r);
    u32 t = d >= 0 && d < 26 ? SysDriveType(d) : 0;
    return t ? t : DRIVE_NO_ROOT_DIR;
}
K32 DWORD WINAPI GetLogicalDrives(void) { SysInfo(); return INFO->drives; }
K32 DWORD WINAPI GetLogicalDriveStringsA(DWORD n, LPSTR p)
{
    u32 m = GetLogicalDrives(), i, k = 0;
    for (i = 0; i < 26; i++)
        k += m >> i & 1 ? 4 : 0;
    if (k + 1 > n)
        return k + 1;
    for (i = 0; i < 26; i++)
        if (m >> i & 1) {
            *p++ = (char)('A' + i);
            *p++ = ':';
            *p++ = '\\';
            *p++ = 0;
        }
    *p = 0;
    return k;
}
K32 BOOL WINAPI GetDiskFreeSpaceA(LPCSTR r, LPDWORD spc, LPDWORD bps, LPDWORD fr, LPDWORD tot)
{
    if (!dos(0x3600, 0, 0, drv(r) + 1) || REGS->ax == 0xFFFF)
        return fail(ERROR_INVALID_DRIVE);
    if (spc)
        *spc = REGS->ax;
    if (bps)
        *bps = REGS->cx;
    if (fr)
        *fr = REGS->bx;
    if (tot)
        *tot = REGS->dx;
    return TRUE;
}
K32 BOOL WINAPI GetVolumeInformationA(LPCSTR r, LPSTR name, DWORD n, LPDWORD ser, LPDWORD len,
                                      LPDWORD fl, LPSTR fs, DWORD nfs)
{
    struct w32vol *v = (struct w32vol *)IOBUF;
    u32 d = drv(r), i, k;
    if (d > 25 || !SysDriveType(d))
        return fail(ERROR_INVALID_DRIVE);
    if (!SysVol(d))
        return fail(ERROR_NOT_READY);
    if (name && n) {
        for (i = k = 0; v->label[i] && i < 12 && k + 1 < n; i++)
            name[k++] = v->label[i];
        name[k] = 0;
        o2a(name);
    }
    if (ser)
        *ser = v->serial;
    if (len)
        *len = 255;
    if (fl)
        *fl = FILE_CASE_PRESERVED_NAMES;
    if (fs && nfs)
        scpy(fs, sicmp(v->fs, "ISO9660") ? v->fs : "CDFS", nfs);
    return TRUE;
}

void file_init(void)
{
    /* TZ=CET-1CEST: Stunden westlich von Greenwich */
    const char *t = env_get("TZ");
    int neg = 0;
    if (!t)
        return;
    scpy(tz_name, t, 4);
    for (; (*t | 32) >= 'a' && (*t | 32) <= 'z'; t++)
        ;
    if (*t == '-' || *t == '+')
        neg = *t++ == '-';
    for (; *t >= '0' && *t <= '9'; t++)
        tz_bias = tz_bias * 10 + (*t - '0');
    tz_bias *= 60;
    if (*t == ':')
        tz_bias += (t[1] - '0') * 10 + (t[2] - '0');
    if (neg)
        tz_bias = -tz_bias;
}
K32 BOOL WINAPI SetVolumeLabelA(LPCSTR r, LPCSTR name)
{
    u32 d = drv(r);
    char *b = (char *)IOBUF + 0x60;
    if (d > 25 || !SysDriveType(d))
        return fail(ERROR_INVALID_DRIVE);
    a2o(b, name ? name : "", 12);
    return SysVol(d | 0x100) || fail(ERROR_ACCESS_DENIED);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CRTDLL.DLL (Win32s): Dateien (Nummern und FILE) - crt.h. Textmodus wie
   dort in _read/_write: CR LF <-> LF, Strg+Z am Ende */
#include "crt.h"

/* ---- Dateinummern --------------------------------------------------------------------- */
#define NFD 128
#define FO   1
#define FEOF_ 2                         /* Strg+Z gelesen                 */
#define FAPP 0x20
#define FDEV 0x40
#define FTXT 0x80
static struct { HANDLE h; u8 fl; } fd[NFD];
static int umask_;
extern int _fmode_dll;

static int fd_ok(int n)
{
    if ((unsigned)n < NFD && (fd[n].fl & FO))
        return 1;
    crt_errno = EBADF;
    crt_doserr = 0;
    return 0;
}
static int fd_new(HANDLE h, u8 fl)
{
    int i;
    for (i = 0; i < NFD; i++)
        if (!(fd[i].fl & FO)) {
            fd[i].h = h;
            fd[i].fl = fl | FO;
            if (GetFileType(h) != FILE_TYPE_DISK)
                fd[i].fl |= FDEV;
            return i;
        }
    crt_errno = EMFILE;
    return -1;
}
#define O_WRONLY 1
#define O_RDWR   2
#define O_APPEND 8
#define O_TEMPORARY 0x40
#define O_CREAT  0x100
#define O_TRUNC  0x200
#define O_EXCL   0x400
#define O_TEXT   0x4000
#define O_BINARY 0x8000
static int op(const char *name, int fl, int sh, int mode)
{
    static const u32 acc[] = { GENERIC_READ, GENERIC_WRITE, GENERIC_READ | GENERIC_WRITE, GENERIC_READ };
    u32 share = sh == 0x10 ? 0 : sh == 0x20 ? FILE_SHARE_READ : sh == 0x30 ? FILE_SHARE_WRITE :
                FILE_SHARE_READ | FILE_SHARE_WRITE;
    u32 how = fl & O_CREAT ? fl & O_EXCL ? CREATE_NEW : fl & O_TRUNC ? CREATE_ALWAYS : OPEN_ALWAYS :
              fl & O_TRUNC ? TRUNCATE_EXISTING : OPEN_EXISTING;
    u32 at = FILE_ATTRIBUTE_NORMAL;
    HANDLE h;
    int n;
    if ((fl & O_CREAT) && !(mode & ~umask_ & 0x80))
        at = FILE_ATTRIBUTE_READONLY;
    if (fl & O_TEMPORARY)
        at |= FILE_FLAG_DELETE_ON_CLOSE;
    h = CreateFileA(name, acc[fl & 3], share, 0, how, at, 0);
    if (h == INVALID_HANDLE_VALUE)
        return oserr();
    if (!(fl & (O_TEXT | O_BINARY)))
        fl |= _fmode_dll & O_BINARY ? O_BINARY : O_TEXT;
    n = fd_new(h, (u8)((fl & O_TEXT ? FTXT : 0) | (fl & O_APPEND ? FAPP : 0)));
    if (n < 0) {
        CloseHandle(h);
        return -1;
    }
    /* Text zum Lesen und Schreiben: ein Strg+Z am Ende verschwindet */
    if ((fd[n].fl & (FTXT | FDEV)) == FTXT && (fl & 3) == O_RDWR) {
        DWORD e = SetFilePointer(h, 0, 0, FILE_END), k;
        char c = 0;
        if (e && e != 0xFFFFFFFFUL) {
            SetFilePointer(h, e - 1, 0, FILE_BEGIN);
            if (ReadFile(h, &c, 1, &k, 0) && c == 26) {
                SetFilePointer(h, e - 1, 0, FILE_BEGIN);
                SetEndOfFile(h);
            }
        }
        SetFilePointer(h, 0, 0, FILE_BEGIN);
    }
    return n;
}
CRT int C _open(const char *name, int fl, ...)
{
    va_list a;
    va_start(a, fl);
    return op(name, fl, 0x40, fl & O_CREAT ? va_arg(a, int) : 0x180);
}
CRT int C _sopen(const char *name, int fl, int sh, ...)
{
    va_list a;
    va_start(a, sh);
    return op(name, fl, sh, fl & O_CREAT ? va_arg(a, int) : 0x180);
}
CRT int C _creat(const char *name, int mode) { return op(name, O_CREAT | O_TRUNC | O_RDWR, 0x40, mode); }
CRT int C _close(int n)
{
    if (!fd_ok(n))
        return -1;
    fd[n].fl = 0;
    return CloseHandle(fd[n].h) ? 0 : oserr();
}
CRT long C _lseek(int n, long o, int w)
{
    u32 r;
    if (!fd_ok(n))
        return -1;
    if ((unsigned)w > 2) {
        crt_errno = EINVAL;
        return -1;
    }
    SetLastError(0);
    r = SetFilePointer(fd[n].h, o, 0, w);
    if (r == 0xFFFFFFFFUL && GetLastError())
        return oserr();
    fd[n].fl &= ~FEOF_;
    return r;
}
CRT long C _tell(int n) { return _lseek(n, 0, 1); }
CRT int C _read(int n, void *p, unsigned k)
{
    DWORD got;
    char *b = p;
    u32 i, o = 0;
    if (!fd_ok(n))
        return -1;
    if (!k || (fd[n].fl & FEOF_))
        return 0;
    for (; ; ) {
        if (!ReadFile(fd[n].h, p, k, &got, 0))
            return GetLastError() == ERROR_BROKEN_PIPE ? 0 : oserr();
        if (!(fd[n].fl & FTXT) || !got)
            return got;
        for (i = 0; i < got; i++) {
            char c = b[i];
            if (c == 26) {
                if (!(fd[n].fl & FDEV)) {
                    SetFilePointer(fd[n].h, (long)(i - got), 0, FILE_CURRENT);
                    fd[n].fl |= FEOF_;
                }
                break;
            }
            if (c == '\r') {
                char x = 0;
                if (i + 1 < got)
                    x = b[i + 1];
                else {                  /* CR am Ende: eins vorauslesen   */
                    DWORD g1;
                    if (!ReadFile(fd[n].h, &x, 1, &g1, 0) || !g1)
                        x = 0;
                    else if (x != '\n' || o)
                        SetFilePointer(fd[n].h, -1, 0, FILE_CURRENT);
                    if (g1 && x == '\n') {
                        if (o)          /* LF kommt beim naechsten Mal    */
                            continue;
                        c = '\n';
                    }
                    b[o++] = c;
                    continue;
                }
                if (x == '\n')
                    continue;
            }
            b[o++] = c;
        }
        if (o || i < got)
            return o;
        /* nur ein CR vor LF: weiterlesen, 0 hiesse Ende */
    }
}
CRT int C _write(int n, const void *p, unsigned k)
{
    const char *s = p;
    char b[1024];
    DWORD got;
    u32 i = 0, m;
    if (!fd_ok(n))
        return -1;
    if (!k)
        return 0;
    if (fd[n].fl & FAPP)
        SetFilePointer(fd[n].h, 0, 0, FILE_END);
    if (!(fd[n].fl & FTXT)) {
        if (!WriteFile(fd[n].h, p, k, &got, 0))
            return oserr();
        if (!got) {
            crt_errno = ENOSPC;
            return -1;
        }
        return got;
    }
    while (i < k) {
        for (m = 0; i < k && m < sizeof(b) - 1; i++) {
            if (s[i] == '\n')
                b[m++] = '\r';
            b[m++] = s[i];
        }
        if (!WriteFile(fd[n].h, b, m, &got, 0))
            return oserr();
        if (got < m) {
            crt_errno = ENOSPC;
            return -1;
        }
    }
    return k;
}
CRT int C _setmode(int n, int m)
{
    int o;
    if (!fd_ok(n))
        return -1;
    o = fd[n].fl & FTXT ? O_TEXT : O_BINARY;
    if (m == O_TEXT)
        fd[n].fl |= FTXT;
    else if (m == O_BINARY)
        fd[n].fl &= ~FTXT;
    else {
        crt_errno = EINVAL;
        return -1;
    }
    return o;
}
CRT int C _isatty(int n) { return fd_ok(n) ? fd[n].fl & FDEV : 0; }
CRT long C _get_osfhandle(int n) { return fd_ok(n) ? (long)fd[n].h : -1; }
CRT int C _open_osfhandle(long h, int fl)
{
    return fd_new((HANDLE)h, (u8)((fl & O_TEXT ? FTXT : 0) | (fl & O_APPEND ? FAPP : 0)));
}
CRT int C _dup(int n)
{
    HANDLE h;
    if (!fd_ok(n))
        return -1;
    if (!DuplicateHandle(GetCurrentProcess(), fd[n].h, GetCurrentProcess(), &h, 0, TRUE, DUPLICATE_SAME_ACCESS))
        return oserr();
    return fd_new(h, fd[n].fl);
}
CRT int C _dup2(int n, int m)
{
    HANDLE h;
    if (!fd_ok(n))
        return -1;
    if ((unsigned)m >= NFD) {
        crt_errno = EBADF;
        return -1;
    }
    if (n == m)
        return 0;
    if (!DuplicateHandle(GetCurrentProcess(), fd[n].h, GetCurrentProcess(), &h, 0, TRUE, DUPLICATE_SAME_ACCESS))
        return oserr();
    if (fd[m].fl & FO)
        _close(m);
    fd[m].h = h;
    fd[m].fl = fd[n].fl;
    return 0;
}
CRT long C _filelength(int n)
{
    u32 r;
    if (!fd_ok(n))
        return -1;
    r = GetFileSize(fd[n].h, 0);
    return r == 0xFFFFFFFFUL ? oserr() : r;
}
CRT int C _eof(int n)
{
    long p;
    if (!fd_ok(n))
        return -1;
    if (fd[n].fl & FEOF_)
        return 1;
    p = _tell(n);
    return p < 0 ? -1 : p >= _filelength(n);
}
CRT int C _chsize(int n, long len)
{
    long p, e;
    if (!fd_ok(n) || (p = _tell(n)) < 0)
        return -1;
    e = _filelength(n);
    if (len > e) {                      /* mit Nullen auffuellen          */
        static const char z[512];
        DWORD k;
        SetFilePointer(fd[n].h, 0, 0, FILE_END);
        for (; e < len; e += k)
            if (!WriteFile(fd[n].h, z, len - e > 512 ? 512 : len - e, &k, 0) || !k)
                return oserr();
    } else {
        SetFilePointer(fd[n].h, len, 0, FILE_BEGIN);
        if (!SetEndOfFile(fd[n].h))
            return oserr();
    }
    SetFilePointer(fd[n].h, p, 0, FILE_BEGIN);
    return 0;
}
CRT int C _commit(int n) { return fd_ok(n) && FlushFileBuffers(fd[n].h) ? 0 : -1; }
CRT int C _locking(int n, int m, long k)
{
    u32 p = _tell(n);
    if (!fd_ok(n))
        return -1;
    if (m == 0 ? UnlockFile(fd[n].h, p, 0, k, 0) : LockFile(fd[n].h, p, 0, k, 0))
        return 0;
    oserr();
    crt_errno = EACCES;
    return -1;
}

/* ---- FILE ------------------------------------------------------------------------------- */
#define NIOB 40
CRTD FILE _iob[NIOB];
static FILE *more[NFD];                 /* weitere, bei Bedarf            */
#define FILES_ NFD
static FILE *fp_at(int i) { return i < NIOB ? &_iob[i] : more[i]; }
static FILE *fp_new(void)
{
    int i;
    for (i = 0; i < FILES_; i++) {
        FILE *f = fp_at(i);
        if (!f && !(f = more[i] = calloc(1, sizeof(FILE))))
            return 0;
        if (!(f->_flag & (_IOREAD | _IOWRT | _IORW))) {
            memset(f, 0, sizeof(*f));
            f->_file = -1;
            return f;
        }
    }
    crt_errno = EMFILE;
    return 0;
}
#define BUFSZ 4096
static void buf(FILE *f)
{
    if (f->_base || (f->_flag & (_IONBF | _IOSTRG)))
        return;
    if ((f == stdout || f == stderr) && _isatty(f->_file))
        ;
    else if ((f->_base = malloc(BUFSZ)) != 0) {
        f->_flag |= _IOMYBUF;
        f->_bufsiz = BUFSZ;
        f->_ptr = f->_base;
        f->_cnt = 0;
        return;
    }
    f->_flag |= _IONBF;
}
CRT int C _filbuf(FILE *f)
{
    if (!(f->_flag & (_IOREAD | _IOWRT | _IORW)) || (f->_flag & _IOSTRG)) {
        f->_cnt = 0;
        return EOF;
    }
    if (f->_flag & _IOWRT) {
        f->_flag |= _IOERR;
        f->_cnt = 0;
        return EOF;
    }
    f->_flag |= _IOREAD;
    buf(f);
    if (!f->_base) {                    /* ohne Puffer: ein Zeichen       */
        f->_base = (char *)&f->_charbuf;
        f->_bufsiz = 1;
    }
    f->_ptr = f->_base;
    f->_cnt = _read(f->_file, f->_base, f->_bufsiz);
    if (f->_cnt <= 0) {
        f->_flag |= f->_cnt ? _IOERR : _IOEOF;
        f->_cnt = 0;
        return EOF;
    }
    f->_cnt--;
    return (u8)*f->_ptr++;
}
CRT int C fflush(FILE *f)
{
    int i, r = 0;
    if (!f) {
        for (i = 0; i < FILES_; i++)
            if ((f = fp_at(i)) != 0 && (f->_flag & _IOWRT) && fflush(f))
                r = EOF;
        return r;
    }
    if ((f->_flag & (_IOREAD | _IOWRT)) == _IOWRT && f->_base && f->_ptr > f->_base) {
        int n = f->_ptr - f->_base;
        if (_write(f->_file, f->_base, n) != n) {
            f->_flag |= _IOERR;
            r = EOF;
        } else if (f->_flag & _IORW)
            f->_flag &= ~_IOWRT;
    }
    f->_ptr = f->_base;
    f->_cnt = 0;
    return r;
}
CRT int C _flushall(void)
{
    int i, n = 0;
    for (i = 0; i < FILES_; i++) {
        FILE *f = fp_at(i);
        if (f && (f->_flag & (_IOREAD | _IOWRT | _IORW))) {
            fflush(f);
            n++;
        }
    }
    return n;
}
CRT int C _flsbuf(int c, FILE *f)
{
    char ch = (char)c;
    if (!(f->_flag & (_IOWRT | _IORW)) || (f->_flag & _IOSTRG)) {
        f->_flag |= _IOERR;
        f->_cnt = 0;
        return EOF;
    }
    if (f->_flag & _IOREAD) {
        if (!(f->_flag & _IOEOF)) {
            f->_flag |= _IOERR;
            f->_cnt = 0;
            return EOF;
        }
        f->_flag &= ~_IOREAD;
        f->_ptr = f->_base;
    }
    f->_flag |= _IOWRT;
    f->_flag &= ~_IOEOF;
    buf(f);
    f->_cnt = 0;
    if (!f->_base || (f->_flag & _IONBF)) {
        if (_write(f->_file, &ch, 1) != 1) {
            f->_flag |= _IOERR;
            return EOF;
        }
        return (u8)ch;
    }
    if (f->_ptr > f->_base) {
        int n = f->_ptr - f->_base;
        if (_write(f->_file, f->_base, n) != n) {
            f->_flag |= _IOERR;
            return EOF;
        }
    }
    f->_ptr = f->_base;
    *f->_ptr++ = ch;
    f->_cnt = f->_bufsiz - 1;
    return (u8)ch;
}
static FILE *opf(FILE *f, const char *name, const char *mode, int sh)
{
    int fl, m = 0, rw = 0, n;
    switch (*mode) {
    case 'r': fl = 0; m = _IOREAD; break;
    case 'w': fl = O_WRONLY | O_CREAT | O_TRUNC; m = _IOWRT; break;
    case 'a': fl = O_WRONLY | O_CREAT | O_APPEND; m = _IOWRT; break;
    default: crt_errno = EINVAL; return 0;
    }
    while (*++mode)
        if (*mode == '+') rw = 1;
        else if (*mode == 'b') fl |= O_BINARY;
        else if (*mode == 't') fl |= O_TEXT;
    if (rw) {
        fl = (fl & ~3) | O_RDWR;
        m = _IORW;
    }
    if (!f && !(f = fp_new()))
        return 0;
    if ((n = op(name, fl, sh, 0x180)) < 0)
        return 0;
    f->_flag = m;
    f->_file = n;
    return f;
}
CRT FILE *C fopen(const char *n, const char *m) { return opf(0, n, m, 0x40); }
CRT FILE *C _fsopen(const char *n, const char *m, int sh) { return opf(0, n, m, sh); }
CRT FILE *C _fdopen(int n, const char *mode)
{
    FILE *f;
    if (!fd_ok(n) || !(f = fp_new()))
        return 0;
    f->_file = n;
    f->_flag = strchr(mode, '+') ? _IORW : *mode == 'r' ? _IOREAD : _IOWRT;
    if (strchr(mode, 'b'))
        fd[n].fl &= ~FTXT;
    return f;
}
static void unbuf(FILE *f)
{
    if (f->_flag & _IOMYBUF)
        free(f->_base);
    f->_base = f->_ptr = 0;
    f->_cnt = f->_bufsiz = 0;
    f->_flag &= ~(_IOMYBUF | _IONBF | _IOYOUR);
}
CRT int C fclose(FILE *f)
{
    int r;
    if (!f || !(f->_flag & (_IOREAD | _IOWRT | _IORW)))
        return EOF;
    r = fflush(f);
    unbuf(f);
    if (_close(f->_file))
        r = EOF;
    f->_flag = 0;
    f->_file = -1;
    if (f->_tmpfname) {
        DeleteFileA(f->_tmpfname);
        free(f->_tmpfname);
        f->_tmpfname = 0;
    }
    return r;
}
CRT FILE *C freopen(const char *n, const char *m, FILE *f)
{
    fclose(f);
    return opf(f, n, m, 0x40);
}
CRT int C _fcloseall(void)
{
    int i, n = 0;
    for (i = 3; i < FILES_; i++) {
        FILE *f = fp_at(i);
        if (f && !fclose(f))
            n++;
    }
    return n;
}
void io_exit(void)
{
    int i;
    _flushall();
    for (i = 3; i < FILES_; i++) {      /* tmpfile                        */
        FILE *f = fp_at(i);
        if (f && f->_tmpfname)
            fclose(f);
    }
}
CRT int C fgetc(FILE *f) { return GETC(f); }
CRT int C getc(FILE *f) { return GETC(f); }
CRT int C getchar(void) { return GETC(stdin); }
CRT int C _fgetchar(void) { return GETC(stdin); }
CRT int C fputc(int c, FILE *f) { return PUTC(c, f); }
CRT int C putc(int c, FILE *f) { return PUTC(c, f); }
CRT int C putchar(int c) { return PUTC(c, stdout); }
CRT int C _fputchar(int c) { return PUTC(c, stdout); }
CRT int C ungetc(int c, FILE *f)
{
    if (c == EOF || !(f->_flag & (_IOREAD | _IORW)) || (f->_flag & _IOWRT))
        return EOF;
    buf(f);
    if (!f->_base) {
        f->_base = (char *)&f->_charbuf;
        f->_bufsiz = 1;
        f->_ptr = f->_base;
    }
    if (f->_ptr == f->_base) {
        if (f->_cnt)
            return EOF;
        f->_ptr++;
    }
    *--f->_ptr = (char)c;
    f->_cnt++;
    f->_flag = (f->_flag & ~_IOEOF) | _IOREAD;
    return (u8)c;
}
CRT char *C fgets(char *s, int n, FILE *f)
{
    char *p = s;
    int c;
    if (n <= 0)
        return 0;
    while (--n) {
        if ((c = GETC(f)) == EOF) {
            if (p == s)
                return 0;
            break;
        }
        if ((*p++ = (char)c) == '\n')
            break;
    }
    *p = 0;
    return s;
}
CRT char *C gets(char *s)
{
    char *p = s;
    int c;
    while ((c = GETC(stdin)) != '\n') {
        if (c == EOF) {
            if (p == s)
                return 0;
            break;
        }
        *p++ = (char)c;
    }
    *p = 0;
    return s;
}
CRT int C fputs(const char *s, FILE *f)
{
    while (*s)
        if (PUTC(*s++, f) == EOF)
            return EOF;
    return 0;
}
CRT int C puts(const char *s) { return fputs(s, stdout) || PUTC('\n', stdout) == EOF ? EOF : 0; }
CRT int C _getw(FILE *f)
{
    int v = 0, i, c;
    for (i = 0; i < 4; i++) {
        if ((c = GETC(f)) == EOF)
            return EOF;
        ((u8 *)&v)[i] = (u8)c;
    }
    return v;
}
CRT int C _putw(int v, FILE *f)
{
    int i;
    for (i = 0; i < 4; i++)
        if (PUTC(((u8 *)&v)[i], f) == EOF)
            return EOF;
    return v;
}
CRT unsigned C fread(void *p, unsigned w, unsigned n, FILE *f)
{
    u32 all = w * n, left = all, k;
    char *d = p;
    if (!all)
        return 0;
    while (left) {
        if (f->_cnt > 0) {
            k = (u32)f->_cnt < left ? f->_cnt : left;
            memcpy(d, f->_ptr, k);
            f->_ptr += k;
            f->_cnt -= k;
        } else if (left >= BUFSZ && (f->_flag & (_IOREAD | _IOWRT | _IOSTRG)) == _IOREAD && f->_base) {
            int r = _read(f->_file, d, left & ~(BUFSZ - 1));    /* direkt */
            if (r <= 0) {
                f->_flag |= r ? _IOERR : _IOEOF;
                break;
            }
            k = r;
        } else {
            int c = _filbuf(f);
            if (c == EOF)
                break;
            *d = (char)c;
            k = 1;
        }
        d += k;
        left -= k;
    }
    return left ? (all - left) / w : n;
}
CRT unsigned C fwrite(const void *p, unsigned w, unsigned n, FILE *f)
{
    u32 all = w * n, left = all, k;
    const char *s = p;
    if (!all)
        return 0;
    while (left) {
        if ((f->_flag & _IOWRT) && f->_cnt > 0) {
            k = (u32)f->_cnt < left ? f->_cnt : left;
            memcpy(f->_ptr, s, k);
            f->_ptr += k;
            f->_cnt -= k;
        } else if (left >= BUFSZ && (f->_flag & (_IOREAD | _IOWRT | _IOSTRG)) == _IOWRT && f->_base) {
            k = left & ~(BUFSZ - 1);
            if (fflush(f) || (f->_flag |= f->_flag & _IORW ? _IOWRT : 0, _write(f->_file, s, k) != (int)k)) {
                f->_flag |= _IOERR;
                break;
            }
        } else {
            if (_flsbuf((u8)*s, f) == EOF)
                break;
            k = 1;
        }
        s += k;
        left -= k;
    }
    return left ? (all - left) / w : n;
}
CRT long C ftell(FILE *f)
{
    long p;
    if (!(f->_flag & (_IOREAD | _IOWRT | _IORW)) || (p = _tell(f->_file)) < 0)
        return -1;
    if (!f->_base)
        return p;
    if (f->_flag & _IOWRT) {
        long n = f->_ptr - f->_base;
        if (fd[f->_file].fl & FTXT) {
            char *q = f->_base;
            for (; q < f->_ptr; q++)
                n += *q == '\n';
        }
        return p + n;
    }
    if (!f->_cnt || !(f->_flag & _IOREAD))
        return p;
    if (!(fd[f->_file].fl & FTXT))
        return p - f->_cnt;
    /* Text: Laenge des Rests in der Datei. Der Puffer kennt die CR nicht
       mehr - vom Anfang des Puffers aus noch einmal lesen */
    {
        long want = f->_ptr - f->_base, all = want + f->_cnt, i, o;
        char *b = malloc(2 * BUFSZ);
        DWORD k, back = all > BUFSZ ? BUFSZ : all;
        long start;
        if (!b)
            return -1;
        /* so weit zurueck, dass genau `all` Zeichen herauskommen */
        for (start = p - (long)back; start > 0 && p - start < 2 * BUFSZ; start--) {
            SetFilePointer(fd[f->_file].h, start, 0, FILE_BEGIN);
            ReadFile(fd[f->_file].h, b, p - start, &k, 0);
            for (i = o = 0; i < (long)k; i++)
                o += !(b[i] == '\r' && i + 1 < (long)k && b[i + 1] == '\n');
            if (o >= all && !(start && b[0] == '\n'))
                break;
            start -= all > o ? all - o - 1 : 0;
            if (start < 1)
                start = 1;
        }
        if (start < 0)
            start = 0;
        SetFilePointer(fd[f->_file].h, start, 0, FILE_BEGIN);
        ReadFile(fd[f->_file].h, b, p - start > 2 * BUFSZ ? 2 * BUFSZ : p - start, &k, 0);
        SetFilePointer(fd[f->_file].h, p, 0, FILE_BEGIN);
        for (i = o = 0; i < (long)k && o < want; i++)
            o += !(b[i] == '\r' && i + 1 < (long)k && b[i + 1] == '\n');
        free(b);
        return start + i;
    }
}
CRT int C fseek(FILE *f, long o, int w)
{
    if (!(f->_flag & (_IOREAD | _IOWRT | _IORW)) || (unsigned)w > 2) {
        crt_errno = EINVAL;
        return -1;
    }
    f->_flag &= ~_IOEOF;
    if (w == 1) {
        o += ftell(f);
        w = 0;
    }
    fflush(f);
    if (f->_flag & _IORW)
        f->_flag &= ~(_IOREAD | _IOWRT);
    return _lseek(f->_file, o, w) < 0 ? -1 : 0;
}
CRT void C rewind(FILE *f) { fseek(f, 0, 0); f->_flag &= ~(_IOERR | _IOEOF); }
CRT int C fgetpos(FILE *f, long *p) { return (*p = ftell(f)) < 0 ? -1 : 0; }
CRT int C fsetpos(FILE *f, const long *p) { return fseek(f, *p, 0); }
CRT int C feof(FILE *f) { return f->_flag & _IOEOF; }
CRT int C ferror(FILE *f) { return f->_flag & _IOERR; }
CRT void C clearerr(FILE *f) { f->_flag &= ~(_IOEOF | _IOERR); fd[f->_file].fl &= ~FEOF_; }
CRT int C _fileno(FILE *f) { return f->_file; }
CRT int C setvbuf(FILE *f, char *b, int m, unsigned n)
{
    if (m != _IONBF && (n < 2 || n > 0x7FFFFFFF))
        return -1;
    fflush(f);
    unbuf(f);
    if (m == _IONBF) {
        f->_flag |= _IONBF;
        return 0;
    }
    if (!b) {
        if (!(b = malloc(n)))
            return -1;
        f->_flag |= _IOMYBUF;
    } else
        f->_flag |= _IOYOUR;
    f->_base = f->_ptr = b;
    f->_bufsiz = n;
    return 0;
}
CRT void C setbuf(FILE *f, char *b) { setvbuf(f, b, b ? 0 : _IONBF, 512); }
CRT int C vfprintf(FILE *f, const char *s, va_list a) { return fmt_out(f, s, a); }
CRT int C vprintf(const char *s, va_list a) { return fmt_out(stdout, s, a); }
CRT int C fprintf(FILE *f, const char *s, ...)
{
    va_list a;
    va_start(a, s);
    return fmt_out(f, s, a);
}
CRT int C printf(const char *s, ...)
{
    va_list a;
    va_start(a, s);
    return fmt_out(stdout, s, a);
}

/* ---- Konsole ------------------------------------------------------------------------------ */
CRT int C _putch(int c) { char b = (char)c; return _write(1, &b, 1) == 1 ? c : EOF; }
CRT int C _cputs(const char *s) { return _write(1, s, strlen(s)) < 0 ? EOF : 0; }
CRT int C _cprintf(const char *s, ...)
{
    char b[1024];
    va_list a;
    int n;
    va_start(a, s);
    n = _vsnprintf(b, sizeof(b), s, a);
    b[sizeof(b) - 1] = 0;
    _cputs(b);
    return n;
}
CRT int C _getch(void) { char c; return _read(0, &c, 1) == 1 ? (u8)c : EOF; }
CRT int C _getche(void) { return _getch(); }
CRT int C _kbhit(void) { return 0; }

/* ---- Dateien, Namen ------------------------------------------------------------------------- */
CRT int C remove(const char *n) { return DeleteFileA(n) ? 0 : oserr(); }
CRT int C _unlink(const char *n) { return remove(n); }
CRT int C rename(const char *a, const char *b) { return MoveFileA(a, b) ? 0 : oserr(); }
CRT int C _umask(int m) { int o = umask_; umask_ = m & 0x180; return o; }
CRT int C _access(const char *n, int m)
{
    u32 a = GetFileAttributesA(n);
    if (a == 0xFFFFFFFFUL)
        return oserr();
    if ((m & 2) && (a & FILE_ATTRIBUTE_READONLY)) {
        crt_errno = EACCES;
        crt_doserr = ERROR_ACCESS_DENIED;
        return -1;
    }
    return 0;
}
CRT int C _chmod(const char *n, int m)
{
    u32 a = GetFileAttributesA(n);
    if (a == 0xFFFFFFFFUL)
        return oserr();
    a = m & 0x80 ? a & ~FILE_ATTRIBUTE_READONLY : a | FILE_ATTRIBUTE_READONLY;
    return SetFileAttributesA(n, a) ? 0 : oserr();
}
CRT char *C _mktemp(char *t)
{
    char *p = t + strlen(t), c;
    u32 id = GetCurrentProcessId();
    if (p - t < 6)
        return 0;
    while (p > t && p[-1] == 'X')
        p--;
    if (strlen(p) < 6)
        return 0;
    {
        char *q = p + strlen(p);
        for (; --q > p; id /= 10)
            *q = (char)('0' + id % 10);
    }
    for (c = 'a'; c <= 'z'; c++) {
        *p = c;
        if (GetFileAttributesA(t) == 0xFFFFFFFFUL)
            return t;
    }
    return 0;
}
static unsigned tmpno;
CRT char *C tmpnam(char *d)
{
    static char b[20];
    char x[12];
    if (!d)
        d = b;
    do {
        _ultoa(GetCurrentProcessId() & 0x7FFF, x, 32);
        sprintf(d, "\\s%s.", x);
        _ultoa(++tmpno, x, 32);
        strcat(d, x);
    } while (GetFileAttributesA(d) != 0xFFFFFFFFUL);
    return d;
}
CRT FILE *C tmpfile(void)
{
    char d[260], n[260];
    FILE *f;
    GetTempPathA(sizeof(d), d);
    if (!GetTempFileNameA(d, "t", 0, n) || !(f = opf(0, n, "w+b", 0x40)))
        return 0;
    f->_tmpfname = _strdup(n);
    return f;
}
CRT int C _rmtmp(void)
{
    int i, n = 0;
    for (i = 3; i < FILES_; i++) {
        FILE *f = fp_at(i);
        if (f && f->_tmpfname) {
            fclose(f);
            n++;
        }
    }
    return n;
}
CRT char *C _tempnam(const char *dir, const char *pre)
{
    char d[260], *t = getenv("TMP"), *r;
    u32 a;
    int l;
    if (!t || (a = GetFileAttributesA(t)) == 0xFFFFFFFFUL || !(a & FILE_ATTRIBUTE_DIRECTORY))
        t = (char *)dir;
    if (!t || (a = GetFileAttributesA(t)) == 0xFFFFFFFFUL || !(a & FILE_ATTRIBUTE_DIRECTORY))
        t = "\\";
    _snprintf(d, 240, "%s", t);
    d[240] = 0;
    l = strlen(d);
    if (l && d[l - 1] != '\\' && d[l - 1] != '/')
        d[l++] = '\\';
    do
        sprintf(d + l, "%.5s%u", pre ? pre : "", ++tmpno + 1);
    while (GetFileAttributesA(d) != 0xFFFFFFFFUL);
    r = _strdup(d);
    return r;
}
void io_init(void)
{
    static const u32 std[] = { (u32)STD_INPUT_HANDLE, (u32)STD_OUTPUT_HANDLE, (u32)STD_ERROR_HANDLE };
    int i;
    for (i = 0; i < 3; i++) {
        HANDLE h = GetStdHandle(std[i]);
        fd[i].h = h;
        fd[i].fl = FO | FTXT;
        if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) != FILE_TYPE_DISK)
            fd[i].fl |= FDEV;
        _iob[i]._file = i;
        _iob[i]._flag = i ? _IOWRT : _IOREAD;
    }
    _iob[2]._flag |= _IONBF;
}

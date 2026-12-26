/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * CRTDLL.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand W3"): die
 * C-Laufzeit, die Win32-Programme der Zeit voraussetzen. Eigener Code nach
 * ANSI C und der veroeffentlichten Beschreibung der Bibliothek von Visual
 * C++; braucht nur KERNEL32.DLL.
 *
 * CRT vor einer Funktion und CRTD vor einer Variablen: Export
 * (tools/w32exp.py --crt). Aufrufe sind cdecl, Gleitkomma kommt in ST(0):
 * solche Funktionen stehen in crtasm.asm.
 */
#ifndef CRT_H
#define CRT_H

#define STRICT 1
#include <stdarg.h>
#include <stddef.h>
#define _STRING_H_INCLUDED              /* winnt.h zieht sonst beide herein   */
#define _CTYPE_H_INCLUDED
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincon.h>
#undef EOF
#undef DELETE
#define MB_OK          0                /* sonst winuser.h, excpt.h           */
#define MB_ICONHAND    0x10
#define MB_TASKMODAL   0x2000
#define EXCEPTION_CONTINUE_EXECUTION (-1)

#define CRT
#define CRTD
#define C __cdecl
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned long  u32;
typedef unsigned __int64 u64;
/* Verschieben von 64 Bit riefe die Bibliothek von Watcom */
extern u64 mk64(u32 hi, u32 lo);
#pragma aux mk64 = "" __parm [__edx] [__eax] __value [__edx __eax];
extern u32 hi64(u64 v);
#pragma aux hi64 = "" __parm [__edx __eax] __value [__edx];

#define EOF (-1)
#define ENOENT 2
#define E2BIG  7
#define ENOEXEC 8
#define EBADF  9
#define ECHILD 10
#define EAGAIN 11
#define ENOMEM 12
#define EACCES 13
#define EEXIST 17
#define EXDEV  18
#define EINVAL 22
#define EMFILE 24
#define ENOSPC 28
#define EDOM   33
#define ERANGE 34
#define ENOTEMPTY 41

/* crtstd.c */
struct per {                            /* je Thread                      */
    int  err;
    u32  doserr, seed;
    char *tok;
};
struct per *per(void);
#define crt_errno  (per()->err)
#define crt_doserr (per()->doserr)
int  oserr(void);                       /* GetLastError -> errno, -1      */
extern int os_ver, os_major, os_minor;
void std_init(void);
void run_exit(int full);                /* atexit, Dateien schreiben      */
void *C malloc(unsigned n);
void *C calloc(unsigned n, unsigned m);
void *C realloc(void *p, unsigned n);
void C free(void *p);
char *C getenv(const char *n);
void C exit(int rc);
void C _exit(int rc);
void C abort(void);
long C strtol(const char *s, char **e, int base);
void C _amsg_exit(int n);

/* crtstr.c */
unsigned C strlen(const char *s);
char *C strcpy(char *d, const char *s);
char *C strcat(char *d, const char *s);
char *C strncpy(char *d, const char *s, unsigned n);
char *C strchr(const char *s, int c);
char *C strrchr(const char *s, int c);
int  C strcmp(const char *a, const char *b);
int  C strncmp(const char *a, const char *b, unsigned n);
int  C _stricmp(const char *a, const char *b);
void *C memcpy(void *d, const void *s, unsigned n);
void *C memmove(void *d, const void *s, unsigned n);
void *C memset(void *d, int c, unsigned n);
int  C memcmp(const void *a, const void *b, unsigned n);
int  C _strnicmp(const char *a, const char *b, unsigned n);
char *C _strdup(const char *s);
int  C isspace(int c);
int  C isdigit(int c);
int  C isxdigit(int c);
int  C isalpha(int c);
int  C mbtowc(u16 *w, const char *s, unsigned n);
int  C wctomb(char *s, u16 w);
unsigned C wcstombs(char *d, const u16 *s, unsigned n);
int  C toupper(int c);
int  C tolower(int c);
unsigned C wcslen(const u16 *s);
extern u16 _ctype[];                    /* ctab[c + 1], EOF = -1 erlaubt  */
#define ctab _ctype
#define _UP 1
#define _LO 2
#define _DI 4
#define _SP 8
#define _PU 16
#define _CN 32
#define _BL 64
#define _HX 128
#define _AL 0x100
#define IS(c, m) (ctab[(u8)(c) + 1] & (m))
void str_init(void);

/* crtio.c */
typedef struct {
    char *_ptr;
    int   _cnt;
    char *_base;
    int   _flag, _file, _charbuf, _bufsiz;
    char *_tmpfname;
} FILE;
#define _IOREAD 1
#define _IOWRT  2
#define _IONBF  4
#define _IOMYBUF 8
#define _IOEOF  0x10
#define _IOERR  0x20
#define _IOSTRG 0x40
#define _IORW   0x80
#define _IOYOUR 0x100
extern FILE _iob[];
#define stdin  (&_iob[0])
#define stdout (&_iob[1])
#define stderr (&_iob[2])
int  C _filbuf(FILE *f);
int  C _flsbuf(int c, FILE *f);
#define GETC(f)    (--(f)->_cnt >= 0 ? (u8)*(f)->_ptr++ : _filbuf(f))
#define PUTC(c, f) (--(f)->_cnt >= 0 ? (u8)(*(f)->_ptr++ = (char)(c)) : _flsbuf(c, f))
int  C fputs(const char *s, FILE *f);
int  C fflush(FILE *f);
int  C _write(int fd, const void *p, unsigned n);
int  C _read(int fd, void *p, unsigned n);
int  C _close(int fd);
long C _lseek(int fd, long o, int w);
void io_init(void);
void io_exit(void);                     /* Dateien schreiben und zu       */
int  C sprintf(char *d, const char *f, ...);

/* crtfmt.c */
int  C _snprintf(char *d, unsigned n, const char *f, ...);
char *C _ultoa(unsigned long v, char *d, int base);
int  C _vsnprintf(char *d, unsigned n, const char *f, va_list a);
int  fmt_out(FILE *f, const char *fm, va_list a);

/* crttime.c */
typedef long time_t;
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
time_t ft2time(const FILETIME *f);      /* UTC                            */
void time2ft(time_t t, FILETIME *f);
void C _tzset(void);

/* crtasm.asm */
void C scale10to(u32 lo, u32 hi, int e, double *d);     /* m * 10^e       */
void C _fpreset(void);
#endif

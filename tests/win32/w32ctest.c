/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s, Stufe W3 (docs/WIN32S.md): CRTDLL.DLL. Ohne eigene Laufzeit,
 * alles kommt aus CRTDLL. Schreibt W32CTEST.LOG ins aktuelle Verzeichnis,
 * eine Zeile je Ergebnis; tests/win32/soll-c.txt ist dieselbe Datei aus
 * Wine 9.0 (vergleich.py). Zeilen mit # davor haengen vom System ab.
 */
#include <stdarg.h>
#define _STRING_H_INCLUDED
#define _CTYPE_H_INCLUDED
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>

#define C __cdecl
typedef struct { char *ptr; int cnt; char *base; int flag, file, charbuf, bufsiz; char *tmp; } FILE;
struct tm { int sec, min, hour, mday, mon, year, wday, yday, isdst; };
struct stat { short dev; WORD ino, mode; short nlink, uid, gid, rdev; long size, at, mt, ct; };
struct fdata { unsigned attrib; long create, access, write; DWORD size; char name[260]; };

extern int C sprintf(char *d, const char *f, ...);
extern int C _snprintf(char *d, unsigned n, const char *f, ...);
extern int C vsprintf(char *d, const char *f, va_list a);
extern int C swprintf(WORD *, const WORD *, ...);
extern int C sscanf(const char *s, const char *f, ...);
extern int C fprintf(FILE *f, const char *s, ...);
extern int C fscanf(FILE *f, const char *s, ...);
extern double C sin(double), C cos(double), C tan(double);
extern double C asin(double), C acos(double), C atan(double);
extern double C atan2(double, double), C exp(double), C log(double);
extern double C log10(double), C pow(double, double), C sqrt(double);
extern double C fmod(double, double), C sinh(double), C cosh(double);
extern double C tanh(double), C fabs(double), C floor(double), C ceil(double);
extern double C ldexp(double, int), C frexp(double, int *);
extern double C modf(double, double *), C _hypot(double, double);
extern double C atof(const char *), C strtod(const char *, char **);
extern double C difftime(long, long), C _copysign(double, double);
extern double C _chgsign(double), C _logb(double);
extern int C _isnan(double), C _finite(double);
extern unsigned C _control87(unsigned, unsigned);
extern char *C _ecvt(double, int, int *, int *);
extern char *C _fcvt(double, int, int *, int *);
extern char *C _gcvt(double, int, char *);
extern int *C _errno(void);
#define errno (*_errno())
extern long C strtol(const char *, char **, int), C atol(const char *);
extern unsigned long C strtoul(const char *, char **, int);
extern char *C _itoa(int, char *, int), *C _ltoa(long, char *, int);
extern char *C _ultoa(unsigned long, char *, int);
extern unsigned C strlen(const char *);
extern unsigned C strspn(const char *, const char *);
extern unsigned C strcspn(const char *, const char *);
extern char *C strcpy(char *, const char *), *C strcat(char *, const char *);
extern char *C strncpy(char *, const char *, unsigned);
extern char *C strncat(char *, const char *, unsigned);
extern char *C strchr(const char *, int), *C strrchr(const char *, int);
extern char *C strstr(const char *, const char *);
extern char *C strtok(char *, const char *);
extern char *C strpbrk(const char *, const char *);
extern int C strcmp(const char *, const char *);
extern int C strncmp(const char *, const char *, unsigned);
extern int C _stricmp(const char *, const char *);
extern int C _strnicmp(const char *, const char *, unsigned);
extern int C memcmp(const void *, const void *, unsigned);
extern int C _memicmp(const void *, const void *, unsigned);
extern void *C memmove(void *, const void *, unsigned);
extern void *C memset(void *, int, unsigned);
extern void *C memchr(const void *, int, unsigned);
extern void *C _memccpy(void *, const void *, int, unsigned);
extern char *C _strlwr(char *), *C _strupr(char *), *C _strrev(char *);
extern char *C _strset(char *, int), *C _strnset(char *, int, unsigned);
extern char *C strerror(int);
extern int C isalpha(int), C isdigit(int), C isspace(int), C ispunct(int);
extern int C isprint(int), C iscntrl(int), C isalnum(int), C isxdigit(int);
extern int C isgraph(int), C isupper(int), C islower(int);
extern int C toupper(int), C tolower(int);
extern int C rand(void);
extern void C srand(unsigned);
typedef int (C *CMPF)(const void *, const void *);
extern void C qsort(void *, unsigned, unsigned, CMPF);
extern void *C bsearch(const void *, const void *, unsigned, unsigned, CMPF);
extern __int64 C div(int, int);
extern unsigned long C _lrotl(unsigned long, int);
extern unsigned long C _lrotr(unsigned long, int);
extern void *C malloc(unsigned), *C calloc(unsigned, unsigned);
extern void *C realloc(void *, unsigned);
extern void C free(void *);
extern unsigned C _msize(void *);
extern FILE *C fopen(const char *, const char *), *C tmpfile(void);
extern int C fclose(FILE *), C fgetc(FILE *), C fputc(int, FILE *);
extern int C ungetc(int, FILE *), C fputs(const char *, FILE *);
extern char *C fgets(char *, int, FILE *);
extern unsigned C fread(void *, unsigned, unsigned, FILE *);
extern unsigned C fwrite(const void *, unsigned, unsigned, FILE *);
extern long C ftell(FILE *);
extern int C fseek(FILE *, long, int);
extern int C setvbuf(FILE *, char *, int, unsigned);
extern int C _filbuf(FILE *);
#define feof(f) ((f)->flag & 0x10)
extern int C _open(const char *, int, ...), C _close(int);
extern int C _read(int, void *, unsigned);
extern int C _write(int, const void *, unsigned);
extern long C _lseek(int, long, int), C _tell(int), C _filelength(int);
extern int C _eof(int), C _chsize(int, long), C _setmode(int, int);
extern int C _access(const char *, int), C _chmod(const char *, int);
extern int C remove(const char *), C rename(const char *, const char *);
extern int C _mkdir(const char *), C _rmdir(const char *);
extern int C _chdir(const char *), C _getdrive(void), C _chdrive(int);
extern char *C _getcwd(char *, int);
extern char *C _fullpath(char *, const char *, unsigned);
extern void C _splitpath(const char *, char *, char *, char *, char *);
extern void C _makepath(char *, const char *, const char *, const char *,
                        const char *);
extern long C _findfirst(const char *, struct fdata *);
extern int C _findnext(long, struct fdata *), C _findclose(long);
extern int C _stat(const char *, struct stat *);
extern struct tm *C gmtime(const long *), *C localtime(const long *);
extern long C mktime(struct tm *), C time(long *);
extern char *C asctime(const struct tm *);
extern unsigned C strftime(char *, unsigned, const char *, const struct tm *);
extern int C _putenv(const char *);
extern char *C getenv(const char *);
extern void C _tzset(void);
extern unsigned C mbstowcs(WORD *, const char *, unsigned);
extern unsigned C wcslen(const WORD *);
extern unsigned C wcstombs(char *, const WORD *, unsigned);
extern int C _setjmp(int *);
extern void C longjmp(int *, int);
extern int C atexit(void (C *)(void));
extern void C exit(int);
extern void C __GetMainArgs(int *, char ***, char ***, int);
extern void C _initterm(void (C **)(void), void (C **)(void));

static HANDLE lg;

static void line(const char *n, const char *v)
{
    char b[1400];
    DWORD k;

    lstrcpyA(b, n);
    lstrcatA(b, " = ");
    lstrcatA(b, v);
    lstrcatA(b, "\r\n");
    WriteFile(lg, b, lstrlenA(b), &k, 0);
}
static void f(const char *n, const char *fm, ...)
{
    char b[1300];
    va_list a;

    va_start(a, fm);
    vsprintf(b, fm, a);
    line(n, b);
}
/* auf 14 Stellen, die letzte rechnet jeder anders */
static void d(const char *n, double x)
{
    f(n, "%.14g", x);
}
static void dx(const char *n, double x)
{
    f(n, "%08lX%08lX", ((DWORD *)&x)[1], ((DWORD *)&x)[0]);
}
static double bits(DWORD h, DWORD l)
{
    double x;

    ((DWORD *)&x)[0] = l;
    ((DWORD *)&x)[1] = h;
    return x;
}
#define ANZ(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define INF bits(0x7FF00000, 0)

static void t_printf(void)
{
    static const double v[] = {
        0.0, 1.0, -1.5, 0.1, 123456.789, 1e10, 1e-5, 9.9995, 0.5, 2.5, 1e100,
        1.7976931348623157e308, 3.14159265358979, 999999.5, 0.0001, 0.00001234
    };
    static const char *const fm[] = {
        "%f", "%e", "%g", "%.0f", "%.3e", "%#g", "%12.2f|", "%-12.2f|",
        "%+.1f", "%012.3f", "%G", "%.15g", "%.0e", "%#.0f", "% g"
    };
    int i, k, n = 0;
    char b[1300], t[40], u[40];

    for (i = 0; i < ANZ(v); i++)
        for (k = 0; k < ANZ(fm); k++) {
            lstrcpyA(t, "pf.");
            lstrcatA(t, fm[k]);
            wsprintfA(t + lstrlenA(t), ".%d", i);
            f(t, fm[k], v[i]);
        }
    f("pf.inf", "%f %e %.2f", INF, -INF, INF);
    f("pf.nan", "%f %g", bits(0x7FF80000, 0), bits(0xFFF80000, 0));
    f("pf.int", "%d %i %u %x %X %o", -5, 7, -1, 48879, 48879, 511);
    f("pf.lang", "%ld %lu %lx %hd %hu", 2147483647L, 4000000000UL,
      0xABCDEF12UL, 70000, 70000);
    f("pf.breite", "[%5d][%-5d][%05d][%+d][% d][%.4d][%8.4d][%-8.4d]",
      42, 42, 42, 42, 42, 42, 42, 42);
    f("pf.minus", "[%05d][%+05d][%.0d][%5.0d]", -42, 42, 0, 0);
    f("pf.alt", "[%#x][%#X][%#o][%#x][%#o]", 255, 255, 8, 0, 0);
    f("pf.stern", "[%*d][%-*d][%.*f]", 6, 1, 6, 2, 2, 3.14159);
    f("pf.text", "[%s][%10s][%-10s][%.2s][%c][%5c][%%]",
      "abc", "abc", "abc", "abc", 'x', 'y');
    f("pf.p", "%p", 0x1234AB);
    f("pf.S", "[%S][%ls]", L"weit", L"lang");
    f("pf.n", "abc%nxyz", &n);
    f("pf.nwert", "%d", n);
    f("pf.null", "%s", (char *)0);
    memset(b, '#', 20);
    i = _snprintf(b, 5, "%s", "1234567");
    b[8] = 0;
    f("pf.snp.lang", "%d %s", i, b);
    memset(b, '#', 20);
    i = _snprintf(b, 5, "%s", "12345");
    b[8] = 0;
    f("pf.snp.genau", "%d %s", i, b);
    f("pf.swp", "%d", swprintf((WORD *)b, L"%d %s %S", 5, L"xy", "ab"));
    wcstombs(u, (WORD *)b, 40);
    line("pf.swp.text", u);
    line("cvt.gcvt", _gcvt(1234.5678, 6, t));
    line("cvt.gcvt2", _gcvt(1e-7, 4, t));
    i = k = 9;
    line("cvt.ecvt", _ecvt(-3.14159, 4, &i, &k));
    f("cvt.ecvt2", "%d %d", i, k);
    line("cvt.fcvt", _fcvt(1234.5678, 2, &i, &k));
    f("cvt.fcvt2", "%d %d", i, k);
    line("cvt.fcvt.kl", _fcvt(0.00123, 5, &i, &k));
    f("cvt.fcvt.kl2", "%d %d", i, k);
}

static void t_zahl(void)
{
    static const char *const s[] = {
        "0", "12.5", "-1e3", "  +.5x", "1e", "1e+", "abc",
        "3.14159265358979323846", "1e400", "1e-400",
        "123456789012345678901234567890", "0.1", "1e22", "1e23", "4.35",
        "2.2250738585072014e-308", "1d3", "-0"
    };
    static const char *const l[] = {
        "0", "12", "-12x", "0x1F", "010", "2147483648", "-2147483649",
        "4294967296", " \t+7", "0x", "z", "99999999999"
    };
    int i;
    char t[40], *e, b[40];
    double x;
    long v;

    for (i = 0; i < ANZ(s); i++) {
        errno = 0;
        x = strtod(s[i], &e);
        wsprintfA(t, "strtod.%d", i);
        dx(t, x);
        wsprintfA(t, "strtod.%d.rest", i);
        f(t, "[%s] %d", e, errno);
    }
    dx("atof", atof("2.71828"));
    for (i = 0; i < ANZ(l); i++) {
        errno = 0;
        v = strtol(l[i], &e, 0);
        wsprintfA(t, "strtol.%d", i);
        f(t, "%ld [%s] %d", v, e, errno);
        errno = 0;
        v = strtoul(l[i], &e, 10);
        wsprintfA(t, "strtoul.%d", i);
        f(t, "%lu [%s] %d", v, e, errno);
    }
    f("strtol.36", "%ld", strtol("zZ", 0, 36));
    f("atol", "%ld %ld", atol("  -123abc"), atol("+5"));
    line("itoa.10", _itoa(-123, b, 10));
    line("itoa.16", _itoa(-1, b, 16));
    line("ltoa.2", _ltoa(10, b, 2));
    line("ultoa.36", _ultoa(4000000000UL, b, 36));
}

static void t_scanf(void)
{
    int a = 0, b = 0, c = 0, n;
    char s[40], u[40], k = 0;
    double x = 0;
    float y = 0;
    short h = 0;

    n = sscanf("12 abc 0x1F", "%d %s %i", &a, s, &b);
    f("sf.1", "%d %d %s %d", n, a, s, b);
    n = sscanf("3.5e2,-7.25", "%lf,%f", &x, &y);
    f("sf.2", "%d %g %g", n, x, (double)y);
    n = sscanf("abc123", "%[a-z]%d", s, &a);
    f("sf.3", "%d %s %d", n, s, a);
    f("sf.4", "%d", sscanf("x=5", "y=%d", &a));
    f("sf.leer", "%d", sscanf("", "%d", &a));
    n = sscanf("12345678", "%3d%2d%c", &a, &b, &k);
    f("sf.5", "%d %d %d %c", n, a, b, k);
    n = sscanf("a b", "%*s %s", s);
    f("sf.6", "%d %s", n, s);
    n = sscanf("ff 17 99", "%x %o %hd%n", &a, &b, &h, &c);
    f("sf.7", "%d %d %d %d %d", n, a, b, h, c);
    n = sscanf("a]b-c", "%[]a]%[^c]", s, u);
    f("sf.8", "%d %s %s", n, s, u);
    f("# sf.9", "%d", sscanf("  ", "%d", &a));
    f("sf.10", "%d", sscanf("5 x", "%d %d", &a, &b));
}

/* Ausdruck mit errno davor auf 0: NaN bzw. unendlich und Fehlernummer */
#define E(n, a) { errno = 0; x = a; e = errno; \
                  f(n, "%d %d %d", _isnan(x) != 0, _finite(x) != 0, e); }

static void t_math(void)
{
    static const double v[] = {
        0.0, 0.5, -0.5, 1.0, 2.0, -3.7, 10.0, 0.001, 100.25, 1e-10
    };
    int i, e;
    char t[40];
    double x, y;

#define M(fn) { wsprintfA(t, #fn ".%d", i); d(t, fn(v[i])); }
    for (i = 0; i < ANZ(v); i++) {
        M(sin) M(cos) M(tan) M(atan) M(exp) M(sinh) M(cosh) M(tanh)
        M(floor) M(ceil) M(fabs)
        if (v[i] >= -1 && v[i] <= 1) {
            M(asin) M(acos)
        }
        if (v[i] >= 0)
            M(sqrt)
        if (v[i] > 0) {
            M(log) M(log10)
        }
        x = frexp(v[i], &e);
        wsprintfA(t, "frexp.%d", i);
        f(t, "%g %d", x, e);
        x = modf(v[i], &y);
        wsprintfA(t, "modf.%d", i);
        f(t, "%.10g %g", x, y);
    }
    d("sin.gross", sin(1e6));
    dx("pow.1", pow(2, 10));
    dx("pow.2", pow(10, 2));
    dx("pow.3", pow(10, 15));
    dx("pow.4", pow(-2, 3));
    dx("pow.5", pow(-2, 4));
    dx("pow.6", pow(0, 0));
    dx("pow.7", pow(0, 3));
    d("pow.8", pow(2, 0.5));
    f("pow.9", "%.9g", pow(1.0000001, 1e7));
    E("pow.ueber", pow(10, 400))
    E("pow.dom", pow(-2, 0.5))
    E("sqrt.dom", sqrt(-1))
    E("log.null", log(0))
    E("log.dom", log(-1))
    E("exp.ueber", exp(1000))
    E("exp.unter", exp(-1000))
    E("asin.dom", asin(2))
    d("fmod.1", fmod(10.5, 3));
    d("fmod.2", fmod(-10.5, 3));
    d("fmod.3", fmod(1e17, 7));
    d("atan2.1", atan2(1, -1));
    d("atan2.2", atan2(-1, -1));
    d("hypot", _hypot(3, 4));
    dx("ldexp", ldexp(0.75, 4));
    d("copysign", _copysign(3, -1));
    d("chgsign", _chgsign(3));
    d("logb", _logb(1000));
    d("difftime", difftime(100, 250));
    f("isnan", "%d %d %d", _isnan(bits(0x7FF80000, 0)) != 0, _isnan(1),
      _isnan(INF));
    f("finite", "%d %d %d", _finite(bits(0x7FF80000, 0)), _finite(1) != 0,
      _finite(INF));
    f("cw", "%05X", _control87(0, 0) & 0xF0FFF);
    f("cw.ab", "%05X", _control87(0x100, 0x300) & 0xF0FFF);
    f("cw.zurueck", "%05X", _control87(0, 0x300) & 0xF0FFF);
}

static int C icmp(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}
static int C scmp(const void *a, const void *b)
{
    return strcmp(a, b);
}

static void t_str(void)
{
    char a[80], b[80], t[20], *p;
    int i, v[200], ok = 1, k, m;
    static char w[6][5] = { "delt", "alfa", "echo", "beta", "gamm", "foxt" };
    WORD x[20];
    __int64 q;

    f("str.cmp", "%d %d %d %d", strcmp("a", "b"), strcmp("b", "a"),
      strcmp("a", "a"), strcmp("\xE4", "z"));
    f("str.ncmp", "%d %d", strncmp("abcx", "abcy", 3),
      strncmp("abcx", "abcy", 4) < 0);
    f("str.icmp", "%d %d %d", _stricmp("ABC", "abc"),
      _stricmp("abd", "ABC") > 0, _strnicmp("ABX", "aby", 2));
    f("str.icmp_", "%d", _stricmp("_", "a") < 0);
    memset(a, 'x', 10);
    strncpy(a, "abc", 6);
    f("str.ncpy", "%d %d %d", a[3], a[5], a[6]);
    strcpy(a, "abc");
    line("str.ncat", strncat(a, "defgh", 2));
    f("str.chr", "%s %s %d", strchr("hallo", 'l'), strrchr("hallo", 'l'),
      strchr("x", 'y') == 0);
    f("str.spn", "%u %u", strspn("aabbc", "ab"), strcspn("aabbc", "c"));
    f("str.str", "%s %d", strstr("ein test", "te"), strstr("abc", "x") == 0);
    line("str.pbrk", strpbrk("ein test", "st"));
    strcpy(a, ",a,,b;c,");
    b[0] = 0;
    for (p = strtok(a, ",;"); p; p = strtok(0, ",;")) {
        strcat(b, p);
        strcat(b, "|");
    }
    line("str.tok", b);
    strcpy(a, "Abc \xC4\xE4");
    f("str.lwr", "%02X", (BYTE)_strlwr(a)[4]);
    line("str.upr", _strupr(strcpy(a, "abcXyz1")));
    line("str.rev", _strrev(strcpy(a, "abcde")));
    line("str.set", _strset(strcpy(a, "abc"), 'x'));
    line("# str.nset", _strnset(strcpy(a, "abc"), 'y', 2));
    strcpy(a, "0123456789");
    memmove(a + 2, a, 6);
    line("mem.move.hoch", a);
    strcpy(a, "0123456789");
    memmove(a, a + 2, 6);
    line("mem.move.runter", a);
    f("mem.cmp", "%d %d", memcmp("abc", "abd", 3), _memicmp("ABC", "abc", 3));
    f("mem.chr", "%s", memchr("abcdef", 'd', 6));
    f("mem.ccpy", "%d", (char *)_memccpy(b, "abcdef", 'c', 6) - b);
    for (i = k = m = 0; i < 128; i++) {
        k = k * 31 + (!!isalpha(i) | !!isdigit(i) << 1 | !!isspace(i) << 2 |
                      !!ispunct(i) << 3 | !!isprint(i) << 4 |
                      !!iscntrl(i) << 5 | !!isalnum(i) << 6 |
                      !!isxdigit(i) << 7 | !!isgraph(i) << 8 |
                      !!isupper(i) << 9 | !!islower(i) << 10);
        m = m * 31 + toupper(i) * 256 + tolower(i);
    }
    f("ctype", "%08X %08X", k, m);
    srand(1);
    i = rand();
    k = rand();
    f("rand", "%d %d %d", i, k, rand());
    for (i = 0; i < 200; i++)
        v[i] = rand();
    qsort(v, 200, sizeof(int), icmp);
    for (i = 1; i < 200; i++)
        if (v[i] < v[i - 1])
            ok = 0;
    f("qsort", "%d %d %d", ok, v[0], v[199]);
    qsort(w, 6, 5, scmp);
    f("qsort.text", "%s %s %s %s %s %s", w[0], w[1], w[2], w[3], w[4], w[5]);
    p = bsearch("echo", w, 6, 5, scmp);
    f("bsearch", "%d %d", (p - w[0]) / 5,
      bsearch("zzzz", w, 6, 5, scmp) == 0);
    q = div(-17, 5);
    f("div", "%d %d", ((int *)&q)[0], ((int *)&q)[1]);
    f("rot", "%lx %lx", _lrotl(0x80000001UL, 4), _lrotr(0x80000001UL, 4));
    p = malloc(10);
    strcpy(p, "123456789");
    p = realloc(p, 5000);
    f("malloc", "%s %u %d", p, _msize(p), ((char *)calloc(10, 10))[99]);
    free(p);
    for (i = 0; i < 45; i++) {
        wsprintfA(t, "# strerror.%d", i);
        line(t, strerror(i));
    }
    i = mbstowcs(x, "abc", 20);
    f("mbs", "%d %u %u", i, wcslen(x), x[2]);
}

/* wie das Makro getc() der Programme */
static int getc_(FILE *x)
{
    return --x->cnt >= 0 ? (BYTE)*x->ptr++ : _filbuf(x);
}

static void t_datei(void)
{
    FILE *x;
    char b[300], c[260], g[260];
    char dr[4], di[100], nm[100], ex[100];
    int h, i, k, n, e;
    static char big[9000];
    struct stat st;
    struct fdata fd;
    long l;

    x = fopen("CT1.TMP", "w");
    f("f.open", "%d", x != 0);
    f("f.printf", "%d", fprintf(x, "eins %d\nzwei\n", 1));
    fputs("drei\n", x);
    fputc('4', x);
    f("f.tell.text", "%ld", ftell(x));
    f("f.close", "%d", fclose(x));
    h = _open("CT1.TMP", 0x8000);
    f("io.laenge", "%ld", _filelength(h));
    n = _read(h, b, 100);
    f("io.lesen", "%d %02X%02X %d", n, b[6], b[7], _eof(h));
    l = _lseek(h, 6, 0);
    f("io.seek", "%ld %ld", l, _tell(h));
    f("io.mode", "%X", _setmode(h, 0x4000));
    n = _read(h, b, 3);
    f("io.text", "%d %d %d", n, b[0], b[1]);
    f("io.close", "%d", _close(h));
    x = fopen("CT1.TMP", "r");
    f("f.gets", "%s", fgets(b, 100, x));
    f("f.tell.lesen", "%ld", ftell(x));
    f("f.getc", "%c", getc_(x));
    i = ungetc('Q', x);
    f("f.ungetc", "%c%c", i, fgetc(x));
    i = fscanf(x, "%s", c);
    f("f.scanf", "%d %s", i, c);
    i = fseek(x, -1, 2);
    k = fgetc(x);
    f("f.seek", "%d %c", i, k);
    i = feof(x) != 0;
    k = fgetc(x);
    f("f.eof", "%d %d %d", i, k, feof(x) != 0);
    fseek(x, 0, 0);
    f("f.eof.seek", "%d", feof(x) != 0);
    fclose(x);
    x = fopen("CT1.TMP", "a");
    fputs("mehr", x);
    fclose(x);
    x = fopen("CT1.TMP", "r+b");
    fseek(x, 2, 0);
    fputc('X', x);
    fseek(x, 0, 0);
    n = fread(b, 1, 100, x);
    b[n] = 0;
    f("f.rplus", "%d %.4s %s", n, b, b + n - 4);
    fclose(x);
    x = fopen("GIBTS.NIC", "r");
    f("f.fehlt", "%d %d", x == 0, errno);
    for (i = 0; i < ANZ(big); i++)
        big[i] = (char)(i * 7 + (i >> 8));
    x = fopen("CT2.TMP", "wb");
    setvbuf(x, 0, 0, 1000);
    n = fwrite(big, 9, 1000, x);
    f("f.gross", "%d %ld", n, ftell(x));
    fclose(x);
    memset(big, 0, sizeof(big));
    x = fopen("CT2.TMP", "rb");
    n = fread(big, 1, 5, x);
    n += fread(big + 5, 1, sizeof(big) - 5, x);
    for (i = 0; i < n && big[i] == (char)(i * 7 + (i >> 8)); i++)
        ;
    k = fgetc(x);
    f("f.gross.lesen", "%d %d %d %d", n, i, k, feof(x) != 0);
    fclose(x);
    /* O_RDWR | O_CREAT | O_TRUNC | O_BINARY */
    h = _open("CT3.TMP", 0x8302, 0x180);
    _write(h, "a\r\nb\rc\n\x1A" "d", 9);
    i = _chsize(h, 20);
    f("io.chsize", "%d %ld", i, _filelength(h));
    _close(h);
    h = _open("CT3.TMP", 0x4000);
    n = _read(h, b, 50);
    k = _read(h, c, 5);
    f("io.ctrlz", "%d %02X%02X%02X%02X%02X%02X %d", n, b[0], b[1], b[2],
      b[3], b[4], b[5], k);
    _close(h);
    i = _open("CT3.TMP", 0x8502, 0x180);
    f("io.excl", "%d %d", i, errno);
    f("access", "%d %d %d", _access("CT3.TMP", 0), _access("CT3.TMP", 6),
      _access("NIX", 0));
    i = _chmod("CT3.TMP", 0x100);
    k = _access("CT3.TMP", 2);
    f("chmod", "%d %d %d", i, k, errno);
    _chmod("CT3.TMP", 0x180);
    f("stat", "%d", _stat("CT2.TMP", &st));
    f("stat.wert", "%04X %d %ld %d", st.mode, st.nlink, st.size,
      st.mt > 800000000);
    i = _stat("\\", &st);
    f("stat.dir", "%d %04X", i, st.mode & 0xF000);
    i = _stat("NIX.NIX", &st);
    f("stat.fehlt", "%d %d", i, errno);
    n = i = 0;
    l = _findfirst("CT?.TMP", &fd);
    if (l != -1)
        do {
            n++;
            i += fd.size;
        } while (!_findnext(l, &fd));
    f("find", "%d %d %d", n, i, errno);
    f("find.zu", "%d", _findclose(l));
    i = rename("CT3.TMP", "CT4.TMP");
    k = rename("NIX", "NIX2");
    f("rename", "%d %d %d", i, k, errno);
    i = _mkdir("CTDIR");
    k = _mkdir("CTDIR");
    f("mkdir", "%d %d %d", i, k, errno);
    _getcwd(c, 260);
    _chdir("CTDIR");
    _getcwd(g, 260);
    line("chdir", g + strlen(g) - 5);
    _chdir("..");
    _getcwd(g, 260);
    f("chdir.zurueck", "%d %d", _stricmp(c, g), _getdrive() == (c[0] & 31));
    f("chdrive", "%d", _chdrive(_getdrive()));
    i = _rmdir("CTDIR");
    k = _rmdir("CTDIR");
    f("rmdir", "%d %d %d", i, k, errno);
    _fullpath(b, "x\\..\\y.txt", 260);
    line("fullpath", strrchr(b, '\\'));
    i = remove("CT1.TMP");
    k = remove("CT2.TMP");
    n = remove("CT4.TMP");
    e = remove("CT4.TMP");
    f("remove", "%d %d %d %d %d", i, k, n, e, errno);
    x = tmpfile();
    f("tmpfile", "%d", x != 0);
    if (x) {
        fputs("abc", x);
        fseek(x, 0, 0);
        i = fgetc(x);
        f("tmpfile.lesen", "%c%c", i, fgetc(x));
        fclose(x);
    }
    _splitpath("c:\\a.b\\c\\name.tar.gz", dr, di, nm, ex);
    f("splitpath", "%s|%s|%s|%s", dr, di, nm, ex);
    _splitpath("datei", dr, di, nm, ex);
    f("splitpath2", "%s|%s|%s|%s", dr, di, nm, ex);
    _makepath(b, "d", "\\x\\y", "n", "ext");
    line("makepath", b);
}

static void t_zeit(void)
{
    static const long v[] = {
        0, 86399, 951782400, 978307199, 1000000000, 2147483647, 68169600
    };
    int i;
    char t[30], b[200];
    struct tm m, *p;
    long z;

    for (i = 0; i < ANZ(v); i++) {
        p = gmtime(&v[i]);
        wsprintfA(t, "gmtime.%d", i);
        f(t, "%d %d %d %d %d %d %d %d %d", p->sec, p->min, p->hour, p->mday,
          p->mon, p->year, p->wday, p->yday, p->isdst);
        wsprintfA(t, "asctime.%d", i);
        f(t, "%.24s", asctime(p));
    }
    _putenv("TZ=EST5EDT");
    _tzset();
    line("putenv", getenv("TZ"));
    for (i = 1; i < 5; i++) {
        p = localtime(&v[i]);
        if (!p)
            continue;
        m = *p;
        wsprintfA(t, "# localtime.%d", i);
        f(t, "%d %d %d %d %d", m.hour, m.mday, m.mon, m.year, m.isdst);
        wsprintfA(t, "mktime.%d", i);
        f(t, "%ld", mktime(&m) - v[i]);
    }
    _putenv("TZ=UTC0");
    _tzset();
    memset(&m, 0, sizeof(m));
    m.year = 99;
    m.mon = 13;
    m.mday = 31;
    m.hour = 25;
    z = mktime(&m);
    f("# mktime.norm", "%ld", z);
    f("mktime.norm.tm", "%d %d %d %d", m.mday, m.mon, m.year, m.wday);
    p = gmtime(&v[4]);
    i = strftime(b, 200, "%a %A %b %B %d %H %I %j %m %M %p %S %U %w %W "
                 "%y %Y %%", p);
    f("strftime", "%d %s", i, b);
    strftime(b, 200, "%x %X", p);
    line("# strftime.lokal", b);
    f("strftime.kurz", "%u", strftime(b, 5, "%Y%Y", p));
    f("time", "%d", time(0) > 800000000);
}

static char spur[100];
static int jb[16];
static void springt(int n)
{
    if (!n)
        longjmp(jb, 7);
    springt(n - 1);
    strcat(spur, "nie ");
}
static void t_sprung(void)
{
    volatile int r;

    r = _setjmp(jb);
    if (!r)
        springt(5);
    f("longjmp", "%d%s", r, spur);
}
static void C ende1(void)
{
    line("atexit.1", "ja");
    CloseHandle(lg);
}
static void C ende2(void)
{
    line("atexit.2", "ja");
}
static void C init1(void)
{
    strcat(spur, "i ");
}
static void (C *ini[3])(void) = { init1, 0, init1 };

void __stdcall start(void)
{
    int ac, i;
    char **av, **en, t[20];

    lg = CreateFileA("W32CTEST.LOG", GENERIC_WRITE, FILE_SHARE_READ, 0,
                     CREATE_ALWAYS, 0, 0);
    line("# W32CTEST", "CRTDLL");
    __GetMainArgs(&ac, &av, &en, 0);
    f("args", "%d %d", ac, av[ac] == 0);
    for (i = 1; i < ac; i++) {
        wsprintfA(t, "args.%d", i);
        line(t, av[i]);
    }
    f("getenv", "%d %d", getenv("PATH") != 0, getenv("GIBTSNICHT") == 0);
    t_printf();
    t_zahl();
    t_scanf();
    t_math();
    t_str();
    t_datei();
    t_zeit();
    t_sprung();
    _initterm(ini, ini + 3);
    line("initterm", spur);
    atexit(ende1);
    atexit(ende2);
    exit(0);
}

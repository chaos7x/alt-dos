/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CRTDLL.DLL (Win32s): Zeit, Verzeichnisse, Dateidaten - crt.h */
#include "crt.h"

/* ---- Zeit ---------------------------------------------------------------------------- */
CRTD long _timezone_dll = 28800;
CRTD int  _daylight_dll = 1;
static char tzs[2][64] = { "PST", "PDT" };
CRTD char *_tzname[2] = { tzs[0], tzs[1] };
static TIME_ZONE_INFORMATION tzi;
static int tz_api, tz_set;              /* Regeln aus Windows, TZ gelesen */

static int leap(int y) { return !(y & 3) && (y % 100 || !(y % 400)); }
static long days(int y, int m)          /* 1.1.1970 bis Anfang des Monats, m ab 0 */
{
    static const u16 t[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    long d = (y - 1970) * 365L + (y - 1969) / 4 - (y - 1901) / 100 + (y - 1601) / 400;
    return d + t[m] + (m > 1 && leap(y));
}
CRT void C _tzset(void)
{
    const char *t = getenv("TZ");
    int i, neg = 0;
    long v[3];
    tz_set = 1;
    if (!t || !*t) {
        if (GetTimeZoneInformation(&tzi) == 0xFFFFFFFFUL)
            return;
        tz_api = 1;
        _timezone_dll = tzi.Bias * 60;
        if (tzi.StandardDate.wMonth)
            _timezone_dll += tzi.StandardBias * 60;
        _daylight_dll = tzi.DaylightDate.wMonth && tzi.DaylightBias ? 1 : 0;
        wcstombs(tzs[0], tzi.StandardName, 63);
        wcstombs(tzs[1], tzi.DaylightName, 63);
        return;
    }
    tz_api = 0;
    strncpy(tzs[0], t, 3);
    tzs[0][3] = 0;
    for (i = 0; i < 3 && *t; i++)
        t++;
    if (*t == '-' || *t == '+')
        neg = *t++ == '-';
    v[0] = v[1] = v[2] = 0;
    for (i = 0; i < 3; i++) {
        while (*t >= '0' && *t <= '9')
            v[i] = v[i] * 10 + *t++ - '0';
        if (*t != ':')
            break;
        t++;
    }
    _timezone_dll = v[0] * 3600 + v[1] * 60 + v[2];
    if (neg)
        _timezone_dll = -_timezone_dll;
    _daylight_dll = *t != 0;
    strncpy(tzs[1], t, 3);
    tzs[1][3] = 0;
}
CRT struct tm *C gmtime(const time_t *t)
{
    static struct tm r;
    long d, s;
    int y;
    if (!t || *t < 0)
        return 0;
    d = *t / 86400L;
    s = *t % 86400L;
    r.tm_hour = s / 3600;
    r.tm_min = s / 60 % 60;
    r.tm_sec = s % 60;
    r.tm_wday = (d + 4) % 7;
    y = 1970 + d / 366;
    while (days(y + 1, 0) <= d)
        y++;
    r.tm_yday = d - days(y, 0);
    r.tm_year = y - 1900;
    for (r.tm_mon = 11; days(y, r.tm_mon) > d; r.tm_mon--)
        ;
    r.tm_mday = d - days(y, r.tm_mon) + 1;
    r.tm_isdst = 0;
    return &r;
}
/* Tag des Wechsels als Sekunden im Jahr (Ortszeit); m ab 1, w 1..5 */
static long change(int y, int m, int w, int wd, int h, int min)
{
    long d = days(y, m - 1);
    int len = (m == 12 ? days(y + 1, 0) : days(y, m)) - d;
    int k = (wd - (int)((d + 4) % 7) + 7) % 7 + 1 + (w - 1) * 7;
    if (k > len)
        k -= 7;
    return (d - days(y, 0) + k - 1) * 86400L + h * 3600L + min * 60;
}
static int is_dst(const struct tm *t)   /* t in Normalzeit                */
{
    long a, b, s = t->tm_yday * 86400L + t->tm_hour * 3600L + t->tm_min * 60 + t->tm_sec;
    int y = t->tm_year + 1900;
    if (!_daylight_dll)
        return 0;
    if (tz_api) {
        SYSTEMTIME *d = &tzi.DaylightDate, *e = &tzi.StandardDate;
        if (!d->wMonth || d->wYear || e->wYear)
            return 0;
        a = change(y, d->wMonth, d->wDay, d->wDayOfWeek, d->wHour, d->wMinute);
        b = change(y, e->wMonth, e->wDay, e->wDayOfWeek, e->wHour, e->wMinute) + tzi.DaylightBias * 60;
    } else {                            /* USA: 1. So im April, letzter im Oktober */
        a = change(y, 4, 1, 0, 2, 0);
        b = change(y, 10, 5, 0, 2, 0) - 3600;
    }
    return a < b ? s >= a && s < b : s >= a || s < b;
}
static long dst_sec(void) { return tz_api ? -tzi.DaylightBias * 60 : 3600; }
CRT struct tm *C localtime(const time_t *t)
{
    struct tm *r;
    time_t v;
    if (!t || *t < 0)
        return 0;
    if (!tz_set)
        _tzset();
    v = *t - _timezone_dll;
    if (!(r = gmtime(&v)))
        return 0;
    if (is_dst(r)) {
        v += dst_sec();
        r = gmtime(&v);
        r->tm_isdst = 1;
    }
    return r;
}
CRT time_t C mktime(struct tm *t)
{
    long y = t->tm_year + 1900 + t->tm_mon / 12, m = t->tm_mon % 12;
    time_t v;
    struct tm *r;
    if (m < 0) {
        m += 12;
        y--;
    }
    if (y < 1969 || y > 2039)
        return -1;
    if (!tz_set)
        _tzset();
    v = (days(y, m) + t->tm_mday - 1) * 86400L + t->tm_hour * 3600L + t->tm_min * 60L + t->tm_sec + _timezone_dll;
    if (t->tm_isdst > 0)
        v -= dst_sec();
    else if (t->tm_isdst < 0 && (r = localtime(&v)) != 0 && r->tm_isdst)
        v -= dst_sec();
    if (v < 0 || !(r = localtime(&v)))
        return -1;
    *t = *r;
    return v;
}
extern u32 divs(u32 hi, u32 lo, u32 d);
#pragma aux divs = "div ecx" __parm [__edx] [__eax] [__ecx] __value [__eax] __modify [__edx];
/* 100 ns seit 1601 <-> Sekunden seit 1970 */
time_t ft2time(const FILETIME *f)
{
    u64 v = mk64(f->dwHighDateTime, f->dwLowDateTime);
    v -= 116444736000000000ui64;
    if (hi64(v) >= 10000000UL)
        return -1;
    return divs(hi64(v), (u32)v, 10000000UL);
}
extern u64 mul32(u32 a, u32 b);
#pragma aux mul32 = "mul edx" __parm [__eax] [__edx] __value [__edx __eax];
void time2ft(time_t t, FILETIME *f)
{
    u64 v = mul32(t, 10000000UL) + 116444736000000000ui64;
    f->dwLowDateTime = (u32)v;
    f->dwHighDateTime = hi64(v);
}
CRT time_t C time(time_t *t)
{
    FILETIME f;
    time_t v;
    GetSystemTimeAsFileTime(&f);
    v = ft2time(&f);
    if (t)
        *t = v;
    return v;
}
static u32 t0;
CRT long C clock(void) { return GetTickCount() - t0; }
static const char wd[] = "SunMonTueWedThuFriSat", mn[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
CRT char *C asctime(const struct tm *t)
{
    static char b[32];
    sprintf(b, "%.3s %.3s %02d %02d:%02d:%02d %d\n", wd + t->tm_wday * 3, mn + t->tm_mon * 3, t->tm_mday,
            t->tm_hour, t->tm_min, t->tm_sec, t->tm_year + 1900);
    return b;
}
CRT char *C ctime(const time_t *t)
{
    struct tm *r = localtime(t);
    return r ? asctime(r) : 0;
}
CRT unsigned C strftime(char *d, unsigned n, const char *f, const struct tm *t)
{
    static const char *const wl[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char *const ml[] = { "January", "February", "March", "April", "May", "June", "July",
        "August", "September", "October", "November", "December" };
    unsigned o = 0, k;
    char b[64];
    for (; *f; f++) {
        const char *s = b;
        if (*f != '%') {
            b[0] = *f;
            b[1] = 0;
        } else {
            if (*++f == '#')
                f++;
            switch (*f) {
            case 'a': sprintf(b, "%.3s", wd + t->tm_wday * 3); break;
            case 'A': s = wl[t->tm_wday]; break;
            case 'b': sprintf(b, "%.3s", mn + t->tm_mon * 3); break;
            case 'B': s = ml[t->tm_mon]; break;
            case 'c': strftime(b, sizeof(b), "%m/%d/%y %H:%M:%S", t); break;
            case 'd': sprintf(b, "%02d", t->tm_mday); break;
            case 'H': sprintf(b, "%02d", t->tm_hour); break;
            case 'I': sprintf(b, "%02d", t->tm_hour % 12 ? t->tm_hour % 12 : 12); break;
            case 'j': sprintf(b, "%03d", t->tm_yday + 1); break;
            case 'm': sprintf(b, "%02d", t->tm_mon + 1); break;
            case 'M': sprintf(b, "%02d", t->tm_min); break;
            case 'p': s = t->tm_hour < 12 ? "AM" : "PM"; break;
            case 'S': sprintf(b, "%02d", t->tm_sec); break;
            case 'U': sprintf(b, "%02d", (t->tm_yday + 7 - t->tm_wday) / 7); break;
            case 'w': sprintf(b, "%d", t->tm_wday); break;
            case 'W': sprintf(b, "%02d", (t->tm_yday + 7 - (t->tm_wday + 6) % 7) / 7); break;
            case 'x': strftime(b, sizeof(b), "%m/%d/%y", t); break;
            case 'X': strftime(b, sizeof(b), "%H:%M:%S", t); break;
            case 'y': sprintf(b, "%02d", t->tm_year % 100); break;
            case 'Y': sprintf(b, "%d", t->tm_year + 1900); break;
            case 'z': case 'Z': _tzset(); s = tzs[t->tm_isdst > 0]; break;
            case '%': s = "%"; break;
            default: return 0;
            }
        }
        k = strlen(s);
        if (o + k >= n)
            return 0;
        memcpy(d + o, s, k);
        o += k;
    }
    if (o >= n)
        return 0;
    d[o] = 0;
    return o;
}
CRT char *C _strdate(char *d)
{
    SYSTEMTIME s;
    GetLocalTime(&s);
    sprintf(d, "%02d/%02d/%02d", s.wMonth, s.wDay, s.wYear % 100);
    return d;
}
CRT char *C _strtime(char *d)
{
    SYSTEMTIME s;
    GetLocalTime(&s);
    sprintf(d, "%02d:%02d:%02d", s.wHour, s.wMinute, s.wSecond);
    return d;
}
struct timeb { time_t time; u16 ms; short tz, dst; };
CRT void C _ftime(struct timeb *b)
{
    SYSTEMTIME s;
    FILETIME f;
    struct tm *t;
    GetSystemTime(&s);                  /* beides aus derselben Ablesung  */
    SystemTimeToFileTime(&s, &f);
    b->time = ft2time(&f);
    b->ms = s.wMilliseconds;
    t = localtime(&b->time);
    b->tz = (short)(_timezone_dll / 60);
    b->dst = (short)(t ? t->tm_isdst : 0);
}

/* ---- Verzeichnisse ------------------------------------------------------------------------ */
CRT int C _chdir(const char *d) { return SetCurrentDirectoryA(d) ? 0 : oserr(); }
CRT int C _mkdir(const char *d) { return CreateDirectoryA(d, 0) ? 0 : oserr(); }
CRT int C _rmdir(const char *d) { return RemoveDirectoryA(d) ? 0 : oserr(); }
CRT int C _getdrive(void)
{
    char b[260];
    b[0] = 0;
    GetCurrentDirectoryA(sizeof(b), b);
    return b[0] && b[1] == ':' ? toupper((u8)b[0]) - '@' : 0;
}
CRT int C _chdrive(int d)
{
    char b[4];
    if (d < 1 || d > 26) {
        crt_errno = EACCES;
        crt_doserr = ERROR_INVALID_DRIVE;
        return -1;
    }
    b[0] = (char)('@' + d);
    b[1] = ':';
    b[2] = 0;
    return SetCurrentDirectoryA(b) ? 0 : oserr();
}
CRT unsigned long C _getdrives(void) { return GetLogicalDrives(); }
CRT char *C _getdcwd(int d, char *b, int n)
{
    char t[260], dr[4], *p;
    if (!d)
        d = _getdrive();
    dr[0] = (char)('@' + d);
    dr[1] = ':';
    dr[2] = '.';
    dr[3] = 0;
    if (!GetFullPathNameA(dr, sizeof(t), t, &p)) {
        oserr();
        return 0;
    }
    if (!b) {
        if (n < (int)strlen(t) + 1)
            n = strlen(t) + 1;
        if (!(b = malloc(n)))
            return 0;
    } else if ((int)strlen(t) + 1 > n) {
        crt_errno = ERANGE;
        return 0;
    }
    return strcpy(b, t);
}
CRT char *C _getcwd(char *b, int n) { return _getdcwd(0, b, n); }
CRT char *C _fullpath(char *d, const char *s, unsigned n)
{
    char *p;
    u32 k;
    if (!s || !*s)
        return _getcwd(d, n);
    if (!d) {
        if (n < 260)
            n = 260;
        if (!(d = malloc(n)))
            return 0;
    }
    k = GetFullPathNameA(s, n, d, &p);
    if (k && k < n)
        return d;
    if (k)
        crt_errno = ERANGE;
    else
        oserr();
    return 0;
}
struct df { unsigned total, avail, spc, bps; };
CRT unsigned C _getdiskfree(unsigned d, struct df *p)
{
    char r[4];
    r[0] = (char)('@' + d);
    r[1] = ':';
    r[2] = '\\';
    r[3] = 0;
    if (GetDiskFreeSpaceA(d ? r : 0, (LPDWORD)&p->spc, (LPDWORD)&p->bps, (LPDWORD)&p->avail, (LPDWORD)&p->total))
        return 0;
    oserr();
    return GetLastError();
}
/* ohne Auffuellen: Programme geben oft kuerzere Puffer als 256 Byte an */
static void teil(char *d, const char *s, unsigned n)
{
    if (!d)
        return;
    if (n > 255)
        n = 255;
    memcpy(d, s, n);
    d[n] = 0;
}
CRT void C _splitpath(const char *s, char *dr, char *dir, char *nm, char *ext)
{
    const char *p, *b, *e = 0;
    if (dr)
        *dr = 0;
    if (s[0] && s[1] == ':') {
        if (dr) {
            dr[0] = s[0];
            dr[1] = ':';
            dr[2] = 0;
        }
        s += 2;
    }
    for (p = b = s; *p; p++)
        if (*p == '\\' || *p == '/') {
            b = p + 1;
            e = 0;
        } else if (*p == '.')
            e = p;
    if (!e)
        e = p;
    teil(dir, s, b - s);
    teil(nm, b, e - b);
    teil(ext, e, p - e);
}
CRT void C _makepath(char *d, const char *dr, const char *dir, const char *nm, const char *ext)
{
    if (dr && *dr) {
        *d++ = *dr;
        *d++ = ':';
    }
    if (dir && *dir) {
        while (*dir)
            *d++ = *dir++;
        if (d[-1] != '\\' && d[-1] != '/')
            *d++ = '\\';
    }
    if (nm)
        while (*nm)
            *d++ = *nm++;
    if (ext && *ext) {
        if (*ext != '.')
            *d++ = '.';
        while (*ext)
            *d++ = *ext++;
    }
    *d = 0;
}
struct fdata { unsigned attrib; time_t create, access, write; u32 size; char name[260]; };
static void f_out(struct fdata *d, const WIN32_FIND_DATAA *f)
{
    d->attrib = f->dwFileAttributes == FILE_ATTRIBUTE_NORMAL ? 0 : f->dwFileAttributes;
    d->create = ft2time(&f->ftCreationTime);
    d->access = ft2time(&f->ftLastAccessTime);
    d->write = ft2time(&f->ftLastWriteTime);
    d->size = f->nFileSizeLow;
    strcpy(d->name, f->cFileName);
}
CRT long C _findfirst(const char *n, struct fdata *d)
{
    WIN32_FIND_DATAA f;
    HANDLE h = FindFirstFileA(n, &f);
    if (h == INVALID_HANDLE_VALUE)
        return oserr();
    f_out(d, &f);
    return (long)h;
}
CRT int C _findnext(long h, struct fdata *d)
{
    WIN32_FIND_DATAA f;
    if (!FindNextFileA((HANDLE)h, &f))
        return oserr();
    f_out(d, &f);
    return 0;
}
CRT int C _findclose(long h) { return FindClose((HANDLE)h) ? 0 : oserr(); }

/* ---- _stat ------------------------------------------------------------------------------------ */
struct stat { short dev; u16 ino, mode; short nlink, uid, gid, rdev; long size; time_t at, mt, ct; };
CRT int C _stat(const char *n, struct stat *s)
{
    WIN32_FIND_DATAA f;
    HANDLE h;
    int d, l = strlen(n), x = 0;
    char full[260], *p;
    memset(s, 0, sizeof(*s));
    d = n[0] && n[1] == ':' ? toupper((u8)n[0]) - '@' : _getdrive();
    if (strchr(n, '*') || strchr(n, '?')) {
        crt_errno = ENOENT;
        return -1;
    }
    h = FindFirstFileA(n, &f);
    if (h != INVALID_HANDLE_VALUE)
        FindClose(h);
    else {                              /* Stammverzeichnis?              */
        if (!GetFullPathNameA(n, sizeof(full), full, &p) || strlen(full) != 3 ||
            GetFileAttributesA(full) == 0xFFFFFFFFUL) {
            crt_errno = ENOENT;
            crt_doserr = ERROR_FILE_NOT_FOUND;
            return -1;
        }
        memset(&f, 0, sizeof(f));
        f.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        time2ft(315532800, &f.ftLastWriteTime);         /* 1.1.1980       */
    }
    s->dev = s->rdev = (short)(d - 1);
    s->nlink = 1;
    if (l > 4)
        x = !_stricmp(n + l - 4, ".exe") || !_stricmp(n + l - 4, ".com") ||
            !_stricmp(n + l - 4, ".bat") || !_stricmp(n + l - 4, ".cmd");
    if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        x = 1;
    s->mode = (u16)((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? 0x4000 : 0x8000) |
                    (f.dwFileAttributes & FILE_ATTRIBUTE_READONLY ? 0x124 : 0x1B6) | (x ? 0x49 : 0));
    s->size = f.nFileSizeLow;
    s->mt = ft2time(&f.ftLastWriteTime);
    s->at = f.ftLastAccessTime.dwHighDateTime ? ft2time(&f.ftLastAccessTime) : s->mt;
    s->ct = f.ftCreationTime.dwHighDateTime ? ft2time(&f.ftCreationTime) : s->mt;
    return 0;
}
CRT long C _get_osfhandle(int n);
CRT int C _fstat(int n, struct stat *s)
{
    BY_HANDLE_FILE_INFORMATION f;
    HANDLE h = (HANDLE)_get_osfhandle(n);
    memset(s, 0, sizeof(*s));
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    s->nlink = 1;
    s->dev = s->rdev = (short)n;
    if (GetFileType(h) != FILE_TYPE_DISK) {
        s->mode = 0x2000;
        return 0;
    }
    s->dev = s->rdev = 0;
    if (!GetFileInformationByHandle(h, &f))
        return oserr();
    s->mode = (u16)(0x8000 | (f.dwFileAttributes & FILE_ATTRIBUTE_READONLY ? 0x124 : 0x1B6));
    s->size = f.nFileSizeLow;
    s->mt = ft2time(&f.ftLastWriteTime);
    s->at = f.ftLastAccessTime.dwHighDateTime ? ft2time(&f.ftLastAccessTime) : s->mt;
    s->ct = f.ftCreationTime.dwHighDateTime ? ft2time(&f.ftCreationTime) : s->mt;
    return 0;
}
CRT int C _futime(int n, const time_t *t)
{
    FILETIME a, m;
    time_t now[2];
    if (!t) {
        now[0] = now[1] = time(0);
        t = now;
    }
    time2ft(t[0], &a);
    time2ft(t[1], &m);
    return SetFileTime((HANDLE)_get_osfhandle(n), 0, &a, &m) ? 0 : oserr();
}
CRT int C _open(const char *n, int fl, ...);
CRT int C _utime(const char *n, const time_t *t)
{
    int f = _open(n, 0x8002), r;
    if (f < 0)
        return -1;
    r = _futime(f, t);
    _close(f);
    return r;
}

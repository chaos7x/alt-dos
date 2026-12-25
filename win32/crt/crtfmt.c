/* SPDX-License-Identifier: GPL-2.0-or-later */
/* CRTDLL.DLL (Win32s): printf, scanf, Zahlen <-> Text - crt.h */
#include "crt.h"

/* ---- double -> Ziffern, genau ----------------------------------------------------- */
#define G  1000000000UL
#define NI 36                           /* Worte (je 9 Ziffern) vor dem Komma */
#define NW (NI + 124)
extern u32 mul_step(u32 w, u32 m, u32 c, u32 *hi);      /* (w*m+c) mod G  */
#pragma aux mul_step = "mul edx" "add eax,ecx" "adc edx,0" "mov ecx,1000000000" "div ecx" "mov [ebx],eax" \
    __parm [__eax] [__edx] [__ecx] [__ebx] __value [__edx] __modify [__eax __ecx __edx];

/* Ziffern von |x| nach d (max. 9 * NW), *point = Stellen davor; -> Anzahl.
   Fuehrende Nullen fehlen, bei 0: eine '0', *point = 1 */
static int digits(const u32 *x, char *d, int *point)
{
    u32 w[NW], lo = x[0], hi = x[1] & 0xFFFFF, c;
    int e = (int)(x[1] >> 20 & 0x7FF), a = NI, z = NI, i, k, n = 0;
    if (e)
        hi |= 0x100000;
    else
        e = 1;
    e -= 1075;
    if (!lo && !hi) {
        d[0] = '0';
        *point = 1;
        return 1;
    }
    /* (hi:lo) in Worte: hi < 2^21, also zwei */
    {
        u32 q;
        w[NI - 1] = mul_step(hi, 0x10000, lo >> 16, &q);        /* hi*2^16 + ... */
        w[NI - 2] = q;
        w[NI - 1] = mul_step(w[NI - 1], 0x10000, lo & 0xFFFF, &c);
        w[NI - 2] = mul_step(w[NI - 2], 0x10000, c, &q);
        w[NI - 3] = q;
        a = NI - 3;
    }
    while (e > 0) {
        k = e > 29 ? 29 : e;
        e -= k;
        for (c = 0, i = NI - 1; i >= a; i--)
            w[i] = mul_step(w[i], 1UL << k, c, &c);
        if (c)
            w[--a] = c;
    }
    while (e < 0) {
        k = e < -9 ? 9 : -e;
        e += k;
        while (a < z && !w[a])
            a++;
        for (c = 0, i = a; i < z; i++) {
            u32 t = w[i];
            w[i] = (t >> k) + c;
            c = (G >> k) * (t & ((1UL << k) - 1));
        }
        if (c)
            w[z++] = c;
    }
    while (a < z && !w[a])
        a++;
    for (i = a; i < z; i++) {
        u32 t = w[i];
        for (k = 9; k--; t /= 10)
            d[n + k] = (char)('0' + t % 10);
        n += 9;
    }
    *point = (NI - a) * 9;
    for (k = 0; d[k] == '0' && k < n - 1; k++)
        ;
    *point -= k;
    memmove(d, d + k, n - k);
    return n - k;
}
/* auf m Ziffern runden (m darf <= 0 sein); -> neue Anzahl, d mit Platz davor
   nicht noetig: ein Uebertrag schiebt */
static int round_to(char *d, int n, int m, int *point)
{
    int up, i;
    if (m >= n)
        return n;
    if (m < 0) {
        d[0] = '0';
        return 0;
    }
    up = d[m] >= '5';
    n = m;
    if (up) {
        for (i = n - 1; i >= 0 && d[i] == '9'; i--)
            d[i] = '0';
        if (i >= 0)
            d[i]++;
        else {
            memmove(d + 1, d, n);
            d[0] = '1';
            ++*point;
            if (!n || m)
                n = m + 1;
        }
    }
    return n;
}
#define DBUF (9 * NW + 8)

/* ---- Ausgabe ------------------------------------------------------------------------ */
struct out { char *p; unsigned left; FILE *f; int n; };
static void put(struct out *o, int c)
{
    if (o->n < 0)
        return;
    if (o->f) {
        if (PUTC(c, o->f) == EOF) {
            o->n = -1;
            return;
        }
    } else if (o->left) {
        *o->p++ = (char)c;
        o->left--;
    }
    o->n++;
}
static void fillc(struct out *o, int c, int n) { while (n-- > 0) put(o, c); }

#define F_LEFT 1
#define F_PLUS 2
#define F_SPC  4
#define F_ALT  8
#define F_ZERO 16

/* e/f/g -> b (mit Vorzeichen separat), -> Laenge */
static int fmt_dbl(char *b, const u32 *x, int conv, int prec, int fl)
{
    char d[DBUF], *p = b;
    int n, pt, i, low = conv | 32, ex, strip = 0;
    if ((x[1] & 0x7FF00000UL) == 0x7FF00000UL) {
        const char *s = !x[0] && !(x[1] & 0xFFFFF) ? "1.#INF" :
                        x[1] == 0xFFF80000UL && !x[0] ? "1.#IND" : x[1] & 0x80000 ? "1.#QNAN" : "1.#SNAN";
        strcpy(b, s);
        n = strlen(b);
        /* wie das Vorbild: "#INF" wird als Ziffernfolge gerundet, aus
           %.2f wird 1.#J */
        i = low == 'g' ? prec - 1 : prec;
        if (i < 0)
            i = 0;
        if (i < n - 2) {
            n = i ? i + 2 : 1;
            if (i && b[n] >= '5')
                b[n - 1]++;
            b[n] = 0;
        }
        for (i = n - 2; i < prec && low != 'g'; i++)
            b[n++] = '0';
        if (low == 'e') {
            strcpy(b + n, conv == 'E' ? "E+000" : "e+000");
            n += 5;
        }
        return n;
    }
    n = digits(x, d + 4, &pt);
    memmove(d, d + 4, n);
    if (low == 'g') {
        if (!prec)
            prec = 1;
        n = round_to(d, n, prec, &pt);
        if (n > prec)
            n = prec;
        strip = !(fl & F_ALT);
        ex = d[0] == '0' ? 0 : pt - 1;
        if (ex < -4 || ex >= prec) {
            low = 'e';
            prec--;
        } else
            prec -= ex + 1;
        if (strip)
            while (n > 1 && d[n - 1] == '0')
                n--;
    } else {
        n = round_to(d, n, low == 'e' ? prec + 1 : pt + prec, &pt);
        if (low == 'e' && n > prec + 1)
            n = prec + 1;
    }
    if (low == 'e') {
        int z = d[0] == '0';
        *p++ = d[0];
        if (strip && prec > n - 1)
            prec = n - 1;
        if (prec > 0 || (fl & F_ALT))
            *p++ = '.';
        for (i = 1; i <= prec; i++)
            *p++ = i < n ? d[i] : '0';
        ex = z ? 0 : pt - 1;
        *p++ = conv == 'G' || conv == 'E' ? 'E' : 'e';
        *p++ = ex < 0 ? '-' : '+';
        if (ex < 0)
            ex = -ex;
        *p++ = (char)('0' + ex / 100);
        *p++ = (char)('0' + ex / 10 % 10);
        *p++ = (char)('0' + ex % 10);
    } else {
        if (pt <= 0)
            *p++ = '0';
        else
            for (i = 0; i < pt; i++)
                *p++ = i < n ? d[i] : '0';
        if (strip) {
            i = n - pt;
            if (prec > i)
                prec = i < 0 ? 0 : i;
        }
        if (prec > 0 || (fl & F_ALT))
            *p++ = '.';
        for (i = pt; prec-- > 0; i++)
            *p++ = i >= 0 && i < n ? d[i] : '0';
    }
    return p - b;
}

static void fmt(struct out *o, const char *f, va_list a, int wide)
{
    static const char lowd[] = "0123456789abcdef", upd[] = "0123456789ABCDEF";
    char nb[16];
    const u16 *wf = (const u16 *)f;
#define NX() (wide ? *wf++ : (u8)*f++)
    int c;
    while ((c = NX()) != 0) {
        int fl = 0, width = 0, prec = -1, size = 0, len, pad, conv, zeros = 0;
        const char *s = nb, *pre = "";
        const u16 *ws = 0;
        char *big = 0;
        if (c != '%') {
            put(o, c);
            continue;
        }
        for (; ; ) {
            c = NX();
            if (c == '-') fl |= F_LEFT;
            else if (c == '+') fl |= F_PLUS;
            else if (c == ' ') fl |= F_SPC;
            else if (c == '#') fl |= F_ALT;
            else if (c == '0') fl |= F_ZERO;
            else break;
        }
        if (c == '*') {
            if ((width = va_arg(a, int)) < 0) {
                fl |= F_LEFT;
                width = -width;
            }
            c = NX();
        } else
            for (; c >= '0' && c <= '9'; c = NX())
                width = width * 10 + c - '0';
        if (c == '.') {
            prec = 0;
            c = NX();
            if (c == '*') {
                prec = va_arg(a, int);
                c = NX();
            } else
                for (; c >= '0' && c <= '9'; c = NX())
                    prec = prec * 10 + c - '0';
        }
        for (; c == 'h' || c == 'l' || c == 'L' || c == 'w' || c == 'N' || c == 'F'; c = NX())
            if (c != 'N' && c != 'F')
                size = c;
        if (!c)
            break;
        len = 0;
        switch (conv = c) {
        case 'c': case 'C':
            c = va_arg(a, int);
            if (((conv == 'C') != wide && size != 'h') || size == 'l' || size == 'w')
                wctomb(nb, (u16)c);
            else
                nb[0] = (char)c;
            len = 1;
            break;
        case 's': case 'S':
            s = va_arg(a, char *);
            if (!s)
                s = "(null)";
            else if (((conv == 'S') != wide && size != 'h') || size == 'l' || size == 'w')
                ws = (const u16 *)s;
            if (ws)
                for (; (prec < 0 || len < prec) && ws[len]; len++)
                    ;
            else
                for (; (prec < 0 || len < prec) && s[len]; len++)
                    ;
            break;
        case 'n':
            if (size == 'h')
                *va_arg(a, short *) = (short)o->n;
            else
                *va_arg(a, int *) = o->n;
            continue;
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            u32 v = va_arg(a, u32), b = 10;
            char *q = nb + sizeof(nb);
            const char *dg = conv == 'x' ? lowd : upd;
            if (conv == 'p') {
                prec = 8;
                b = 16;
            }
            if (conv == 'd' || conv == 'i') {
                if (size == 'h')
                    v = (long)(short)v;
                if ((long)v < 0) {
                    v = 0 - v;
                    pre = "-";
                } else if (fl & F_PLUS)
                    pre = "+";
                else if (fl & F_SPC)
                    pre = " ";
            } else {
                if (size == 'h')
                    v &= 0xFFFF;
                if (conv == 'x' || conv == 'X') {
                    b = 16;
                    if ((fl & F_ALT) && v)
                        pre = conv == 'x' ? "0x" : "0X";
                } else if (conv == 'o') {
                    b = 8;
                    if (fl & F_ALT)
                        pre = "0";
                }
            }
            while (v) {
                *--q = dg[v % b];
                v /= b;
            }
            len = nb + sizeof(nb) - q;
            s = q;
            if (prec >= 0)
                fl &= ~F_ZERO;
            else
                prec = 1;
            if (conv == 'o' && *pre == '0') {
                pre = "";
                if (prec <= len)
                    prec = len + 1;
            }
            if (prec > len)
                zeros = prec - len;
            break; }
        case 'e': case 'E': case 'f': case 'g': case 'G': {
            u32 x[2];
            x[0] = va_arg(a, u32);
            x[1] = va_arg(a, u32);
            if (prec < 0)
                prec = 6;
            if (x[1] & 0x80000000UL)
                pre = "-";
            else if (fl & F_PLUS)
                pre = "+";
            else if (fl & F_SPC)
                pre = " ";
            if (!(big = malloc(prec + 340)))
                break;
            len = fmt_dbl(big, x, conv, prec, fl);
            s = big;
            break; }
        default:
            put(o, conv);
            continue;
        }
        pad = width - len - zeros - (int)strlen(pre);
        if (!(fl & F_LEFT)) {
            if (fl & F_ZERO)
                zeros += pad > 0 ? pad : 0;
            else
                fillc(o, ' ', pad);
        }
        while (*pre)
            put(o, *pre++);
        fillc(o, '0', zeros);
        if (ws)
            for (; len--; ws++) {
                char m[2];
                m[0] = '?';
                wctomb(m, *ws);
                put(o, (u8)m[0]);
            }
        else
            while (len--)
                put(o, (u8)*s++);
        if (fl & F_LEFT)
            fillc(o, ' ', pad);
        if (big)
            free(big);
    }
#undef NX
}
int fmt_out(FILE *f, const char *fm, va_list a)
{
    struct out o;
    o.p = 0;
    o.left = 0;
    o.f = f;
    o.n = 0;
    fmt(&o, fm, a, 0);
    return o.n;
}
CRT int C _vsnprintf(char *d, unsigned n, const char *f, va_list a)
{
    struct out o;
    o.p = d;
    o.left = n;
    o.f = 0;
    o.n = 0;
    fmt(&o, f, a, 0);
    if (o.left)
        *o.p = 0;
    return (unsigned)o.n > n ? -1 : o.n;
}
CRT int C vsprintf(char *d, const char *f, va_list a) { return _vsnprintf(d, 0x7FFFFFFFUL, f, a); }
CRT int C sprintf(char *d, const char *f, ...)
{
    va_list a;
    va_start(a, f);
    return vsprintf(d, f, a);
}
CRT int C _snprintf(char *d, unsigned n, const char *f, ...)
{
    va_list a;
    va_start(a, f);
    return _vsnprintf(d, n, f, a);
}
/* 16 Bit: ueber 8 Bit, Zeichen ausserhalb der Codepage gehen verloren */
CRT int C _vsnwprintf(u16 *d, unsigned n, const u16 *f, va_list a)
{
    struct out o;
    char *b = malloc(4096);
    unsigned i;
    if (!b)
        return -1;
    o.p = b;
    o.left = n < 4095 ? n : 4095;
    o.f = 0;
    o.n = 0;
    fmt(&o, (const char *)f, a, 1);
    *o.p = 0;
    for (i = 0; b[i]; i++)
        mbtowc(d + i, b + i, 1);
    if (i < n)
        d[i] = 0;
    free(b);
    return (unsigned)o.n > n ? -1 : o.n;
}
CRT int C vswprintf(u16 *d, const u16 *f, va_list a) { return _vsnwprintf(d, 0x7FFFFFFFUL, f, a); }
CRT int C swprintf(u16 *d, const u16 *f, ...)
{
    va_list a;
    va_start(a, f);
    return vswprintf(d, f, a);
}
CRT int C _snwprintf(u16 *d, unsigned n, const u16 *f, ...)
{
    va_list a;
    va_start(a, f);
    return _vsnwprintf(d, n, f, a);
}

/* _ecvt, _fcvt: nur Ziffern; _gcvt wie %g */
static char cvt[DBUF];
static char *cvt_(u32 lo, u32 hi, int nd, int *dec, int *sign, int f)
{
    u32 x[2];
    int n;
    x[0] = lo;
    x[1] = hi;
    *sign = hi >> 31;
    n = digits(x, cvt, dec);
    if (cvt[0] == '0')
        *dec = 0;
    if (f)
        nd += *dec;
    n = round_to(cvt, n, nd, dec);
    if (nd > (int)sizeof(cvt) - 1)
        nd = sizeof(cvt) - 1;
    if (nd < 0)
        nd = 0;
    if (!f && n > nd)
        n = nd;
    while (n < nd)
        cvt[n++] = '0';
    cvt[n] = 0;
    return cvt;
}
CRT char *C _ecvt(u32 lo, u32 hi, int n, int *dec, int *sign) { return cvt_(lo, hi, n, dec, sign, 0); }
CRT char *C _fcvt(u32 lo, u32 hi, int n, int *dec, int *sign) { return cvt_(lo, hi, n, dec, sign, 1); }
CRT char *C _gcvt(u32 lo, u32 hi, int n, char *b) { sprintf(b, "%.*g", n, lo, hi); return b; }

/* ---- Text -> Zahl ---------------------------------------------------------------------- */
int C crt_strtod(const char *s, char **end, u32 *d)
{
    const char *p = s, *ok;
    u32 lo = 0, hi = 0;
    int neg = 0, e = 0, n = 0, any = 0, dot = 0, over = 0;
    while (isspace((u8)*p))
        p++;
    if (*p == '-' || *p == '+')
        neg = *p++ == '-';
    for (; ; p++) {
        if (*p == '.' && !dot) {
            dot = 1;
            continue;
        }
        if (*p < '0' || *p > '9')
            break;
        any = 1;
        if (dot)
            e--;
        if (n < 19) {                   /* * 10 + Ziffer in 64 Bit        */
            u64 v = mk64(hi, lo), w;
            v += v;
            w = v + v;                  /* * 4                            */
            v = w + w + v + (u32)(*p - '0');
            lo = (u32)v;
            hi = hi64(v);
            if (lo || hi)
                n++;
        } else {
            e++;
            if (*p != '0')
                over = 1;
        }
    }
    (void)over;
    ok = any ? p : s;
    if (any && ((*p | 32) == 'e' || (*p | 32) == 'd')) {
        int en = 0, x = 0;
        p++;
        if (*p == '-' || *p == '+')
            en = *p++ == '-';
        if (*p >= '0' && *p <= '9') {
            for (; *p >= '0' && *p <= '9'; p++)
                if (x < 20000)
                    x = x * 10 + *p - '0';
            e += en ? -x : x;
            ok = p;
        }
    }
    if (!lo && !hi)
        d[0] = d[1] = 0;
    else {
        if (e > 400)
            e = 400;
        if (e < -400)
            e = -400;
        scale10to(lo, hi, e, (double *)d);
        if ((d[1] & 0x7FF00000UL) == 0x7FF00000UL || (!d[0] && !d[1]))
            crt_errno = ERANGE;
    }
    if (neg)
        d[1] |= 0x80000000UL;
    if (end)
        *end = (char *)ok;
    return 0;
}
static u32 str2l(const char *s, char **end, int base, int sgn)
{
    const char *p = s, *q;
    u32 v = 0;
    int neg = 0, over = 0, c;
    while (isspace((u8)*p))
        p++;
    if (*p == '-' || *p == '+')
        neg = *p++ == '-';
    if ((!base || base == 16) && p[0] == '0' && (p[1] | 32) == 'x') {
        p += 2;
        base = 16;
    }
    if (!base)
        base = *p == '0' ? 8 : 10;
    for (q = p; ; p++) {
        u32 h, l;
        c = (u8)*p;
        c = isdigit(c) ? c - '0' : isalpha(c) ? (c | 32) - 'a' + 10 : 99;
        if (c >= base)
            break;
        l = (v & 0xFFFF) * base + c;
        h = (v >> 16) * base + (l >> 16);
        if (h > 0xFFFF)
            over = 1;
        v = h << 16 | (l & 0xFFFF);
    }
    if (end)
        *end = (char *)(p == q ? s : p);
    if (sgn && !over && (neg ? v > 0x80000000UL : v > 0x7FFFFFFFUL))
        over = 1;
    if (over) {
        crt_errno = ERANGE;
        return !sgn ? 0xFFFFFFFFUL : neg ? 0x80000000UL : 0x7FFFFFFFUL;
    }
    return neg ? 0 - v : v;
}
CRT long C strtol(const char *s, char **e, int base) { return str2l(s, e, base, 1); }
CRT unsigned long C strtoul(const char *s, char **e, int base) { return str2l(s, e, base, 0); }
/* atoi laeuft ueber, ohne zu begrenzen */
CRT long C atol(const char *s)
{
    u32 v = 0;
    int neg = 0;
    while (isspace((u8)*s))
        s++;
    if (*s == '-' || *s == '+')
        neg = *s++ == '-';
    for (; *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (*s - '0');
    return neg ? 0 - v : v;
}
CRT int C atoi(const char *s) { return atol(s); }
CRT long C _wtol(const u16 *s)
{
    char b[40];
    int i;
    for (i = 0; i < 39 && s[i] && s[i] < 128; i++)
        b[i] = (char)s[i];
    b[i] = 0;
    return atol(b);
}
CRT int C _wtoi(const u16 *s) { return _wtol(s); }
static u32 wcs2l(const u16 *s, u16 **e, int base, int sgn)
{
    char b[80], *q;
    int i;
    u32 v;
    for (i = 0; i < 79 && s[i] && s[i] < 128; i++)
        b[i] = (char)s[i];
    b[i] = 0;
    v = str2l(b, &q, base, sgn);
    if (e)
        *e = (u16 *)s + (q - b);
    return v;
}
CRT long C wcstol(const u16 *s, u16 **e, int base) { return wcs2l(s, e, base, 1); }
CRT unsigned long C wcstoul(const u16 *s, u16 **e, int base) { return wcs2l(s, e, base, 0); }

CRT char *C _ultoa(unsigned long v, char *d, int base)
{
    char b[34], *q = b + sizeof(b);
    if (base < 2 || base > 36) {
        *d = 0;
        return d;
    }
    *--q = 0;
    do {
        int c = v % base;
        *--q = (char)(c < 10 ? '0' + c : 'a' + c - 10);
    } while ((v /= base) != 0);
    return strcpy(d, q);
}
CRT char *C _ltoa(long v, char *d, int base)
{
    if (base == 10 && v < 0) {
        *d = '-';
        _ultoa(0 - (u32)v, d + 1, 10);
    } else
        _ultoa(v, d, base);
    return d;
}
CRT char *C _itoa(int v, char *d, int base) { return _ltoa(v, d, base); }
CRT u16 *C _ltow(long v, u16 *d, int base)
{
    char b[40];
    int i = 0;
    _ltoa(v, b, base);
    do
        d[i] = (u8)b[i];
    while (b[i++]);
    return d;
}
CRT u16 *C _itow(int v, u16 *d, int base) { return _ltow(v, d, base); }

/* ---- scanf -------------------------------------------------------------------------------- */
struct in { const char *s; FILE *f; int n, back; };
CRT int C ungetc(int c, FILE *f);
static int get(struct in *i)
{
    int c;
    i->n++;
    if (i->f)
        return GETC(i->f);
    c = (u8)*i->s;
    if (!c)
        return EOF;
    i->s++;
    return c;
}
static void unget(struct in *i, int c)
{
    i->n--;
    if (c == EOF)
        return;
    if (i->f)
        ungetc(c, i->f);
    else
        i->s--;
}
static int scan(struct in *in, const char *f, va_list a)
{
    int done = 0, c, first = 1;
    for (; *f; f++) {
        char b[350];
        int star = 0, width = 0x7FFFFFFF, size = 0, n = 0, conv;
        void *p = 0;
        if (isspace((u8)*f)) {
            do
                c = get(in);
            while (c != EOF && isspace(c));
            unget(in, c);
            continue;
        }
        if (*f != '%' || *++f == '%') {
            c = get(in);
            if (c != (u8)*f) {
                unget(in, c);
                return !done && c == EOF && first ? EOF : done;
            }
            continue;
        }
        if (*f == '*') {
            star = 1;
            f++;
        }
        if (*f >= '0' && *f <= '9')
            for (width = 0; *f >= '0' && *f <= '9'; f++)
                width = width * 10 + *f - '0';
        for (; *f == 'h' || *f == 'l' || *f == 'L'; f++)
            size = *f;
        if (!(conv = *f))
            break;
        if (!star)
            p = va_arg(a, void *);
        if (conv == 'n') {
            if (!star)
                *(int *)p = in->n;
            continue;
        }
        if (conv != 'c' && conv != '[') {
            do
                c = get(in);
            while (c != EOF && isspace(c));
        } else
            c = get(in);
        if (c == EOF) {
            unget(in, c);
            return !done && first ? EOF : done;
        }
        first = 0;
        switch (conv) {
        case 'c':
            if (width == 0x7FFFFFFF)
                width = 1;
            for (; n < width && c != EOF; n++) {
                if (!star)
                    ((char *)p)[n] = (char)c;
                c = n + 1 < width ? get(in) : 0;
            }
            if (n < width)
                return done;
            break;
        case 's': case '[': {
            u8 set[32];
            int neg = 0;
            memset(set, 0, sizeof(set));
            if (conv == '[') {
                const u8 *q = (const u8 *)f + 1;
                if (*q == '^') {
                    neg = 1;
                    q++;
                }
                do {
                    int lo = *q, hi = *q;
                    if (!lo)
                        return done;
                    if (q[1] == '-' && q[2] != ']' && q[2]) {
                        hi = q[2];
                        q += 2;
                    }
                    for (; lo <= hi; lo++)
                        set[lo >> 3] |= 1 << (lo & 7);
                } while (*++q != ']');
                f = (const char *)q;
            }
            for (; n < width && c != EOF; n++) {
                if (conv == 's' ? isspace(c) : !(set[c >> 3] & 1 << (c & 7)) != neg)
                    break;
                if (!star)
                    ((char *)p)[n] = (char)c;
                if (n + 1 < width)
                    c = get(in);
                else {
                    n++;
                    c = -2;
                    break;
                }
            }
            if (c != -2)
                unget(in, c);
            if (!n)
                return done;
            if (!star)
                ((char *)p)[n] = 0;
            break; }
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            int base = conv == 'd' || conv == 'u' ? 10 : conv == 'o' ? 8 : conv == 'i' ? 0 : 16, dg = 0;
            u32 v;
            if (width > 40)
                width = 40;
            while (c != EOF && n < width) {
                if ((c == '-' || c == '+') && !n)
                    ;
                else if ((c | 32) == 'x' && dg == 1 && b[n - 1] == '0' && (base == 16 || !base))
                    base = 16;
                else {
                    if (!base)
                        base = c == '0' ? 8 : 10;
                    if (!(isdigit(c) ? c - '0' < base : base == 16 && isxdigit(c)))
                        break;
                    dg++;
                    if (conv == 'i' && base == 8 && dg == 1)
                        base = 0, dg = 1;
                }
                if (base == 0 && dg == 2)
                    base = 8;
                b[n++] = (char)c;
                c = get(in);
            }
            unget(in, c);
            if (!dg)
                return done;
            b[n] = 0;
            v = str2l(b, 0, base, 0);
            if (!star) {
                if (size == 'h')
                    *(short *)p = (short)v;
                else
                    *(u32 *)p = v;
            }
            break; }
        case 'e': case 'E': case 'f': case 'g': case 'G': {
            int dg = 0, st = 0;         /* 1 Punkt, 2 e, 3 Ziffer danach  */
            u32 x[2];
            if (width > 340)
                width = 340;
            for (; c != EOF && n < width; c = get(in)) {
                if (isdigit(c)) {
                    dg++;
                    if (st >= 2)
                        st = 3;
                } else if (c == '.' && !st)
                    st = 1;
                else if ((c | 32) == 'e' && dg && st < 2)
                    st = 2;
                else if (!((c == '-' || c == '+') && (!n || (st == 2 && (b[n - 1] | 32) == 'e'))))
                    break;
                b[n++] = (char)c;
            }
            unget(in, c);
            b[n] = 0;
            if (!dg)
                return done;
            crt_strtod(b, 0, x);
            if (!star) {
                if (size == 'l' || size == 'L') {
                    ((u32 *)p)[0] = x[0];
                    ((u32 *)p)[1] = x[1];
                } else
                    *(float *)p = (float)*(double *)x;
            }
            break; }
        default:
            return done;
        }
        if (!star)
            done++;
    }
    return done;
}
CRT int C sscanf(const char *s, const char *f, ...)
{
    struct in i;
    va_list a;
    va_start(a, f);
    i.s = s;
    i.f = 0;
    i.n = 0;
    return scan(&i, f, a);
}
CRT int C fscanf(FILE *fp, const char *f, ...)
{
    struct in i;
    va_list a;
    va_start(a, f);
    i.f = fp;
    i.n = 0;
    return scan(&i, f, a);
}
CRT int C scanf(const char *f, ...)
{
    struct in i;
    va_list a;
    va_start(a, f);
    i.f = stdin;
    i.n = 0;
    return scan(&i, f, a);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Dateien, Benutzer und Kennwoerter des SSH-Servers, siehe sshcfg.h */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "util.h"
#include "sshcfg.h"

char cf_l[CF_LINE];

char cf_drive(void)
{
    char cs[FAPI_ARGLEN];
    return !FAPI_FAILED(DosGetEnv("COMSPEC", cs, sizeof(cs))) && cs[1] == ':' ? up(cs[0]) : 'C';
}

const char *cf_path(const char *name)
{
    static char p[48];
    scopy(p, "C:\\DOS\\SYSTEM\\", sizeof(p));
    p[0] = cf_drive();
    scat(p, name, sizeof(p));
    return p;
}

/* ---- Zeilen lesen (eine Datei zur Zeit) ---------------------------------- */
static char lb[256];
static unsigned ln, lo;

void cf_reset(void)
{
    ln = lo = 0;
}

unsigned cf_open(const char *name)
{
    cf_reset();
    return DosOpen(cf_path(name));
}

int cf_line(unsigned h)
{
    unsigned n = 0;
    char c;
    for (;;) {
        if (lo >= ln) {
            lo = 0;
            ln = DosRead(h, lb, sizeof(lb));
            if (!ln || FAPI_FAILED(ln)) {
                ln = 0;
                break;
            }
        }
        c = lb[lo++];
        if (c == '\n') {
            if (!n)
                continue;
            break;
        }
        if (c != '\r' && c != 26 && n < CF_LINE - 1)
            cf_l[n++] = c == '\t' ? ' ' : c;
    }
    cf_l[n] = 0;
    return n != 0;
}

void cf_done(unsigned h)
{
    DosClose(h);
    cr_zero(lb, sizeof(lb));
}

char *cf_word(char *p, char *d, unsigned max)
{
    unsigned n = 0;
    while (*p == ' ')
        p++;
    for (; *p && *p != ' '; p++)
        if (n < max - 1)
            d[n++] = *p;
    d[n] = 0;
    while (*p == ' ')
        p++;
    return p;
}

static unsigned long num(const char *p)
{
    unsigned long v = 0;
    for (; *p >= '0' && *p <= '9'; p++)
        v = (v << 3) + (v << 1) + (unsigned)(*p - '0');
    return v;
}

unsigned cf_num(const char *key, unsigned def)
{
    unsigned h = cf_open("SSHD.INI"), k;
    char *p, *q;
    if (FAPI_FAILED(h))
        return def;
    while (cf_line(h)) {
        for (p = cf_l; *p == ' '; p++)
            ;
        for (q = p; *q && *q != '='; q++)
            ;
        if (!*q || *p == ';')
            continue;
        *q++ = 0;
        for (k = slen(p); k && p[k - 1] == ' '; )
            p[--k] = 0;
        while (*q == ' ')
            q++;
        if (same(p, key) && *q >= '0' && *q <= '9')
            def = (unsigned)num(q);
    }
    cf_done(h);
    return def;
}

/* ---- Zahlen und Text ------------------------------------------------------ */
char *cf_hex(char *o, const u8 *d, unsigned n)
{
    static const char hx[] = "0123456789abcdef";
    while (n--) {
        *o++ = hx[*d >> 4];
        *o++ = hx[*d++ & 15];
    }
    *o = 0;
    return o;
}

static int unhex(const char *s, u8 *d, unsigned n)
{
    unsigned i, v;
    char c;
    for (i = 0; i < 2 * n; i++) {
        c = s[i];
        v = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ?
            (c | 32) - 'a' + 10 : 99;
        if (v > 15)
            return -1;
        d[i >> 1] = (u8)(i & 1 ? d[i >> 1] | v : v << 4);
    }
    return 0;
}

char *cf_dec(char *o, unsigned long v)
{
    static const unsigned long z[10] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                         100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    unsigned i, any = 0;
    char c;
    for (i = 0; i < 10; i++) {
        for (c = '0'; v >= z[i]; v -= z[i])
            c++;
        if (c != '0' || any || i == 9) {
            *o++ = c;
            any = 1;
        }
    }
    *o = 0;
    return o;
}

static const char b64t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

char *cf_b64e(char *o, const u8 *d, unsigned n)
{
    unsigned a, b, c;
    while (n) {
        a = d[0];
        b = n > 1 ? d[1] : 0;
        c = n > 2 ? d[2] : 0;
        *o++ = b64t[a >> 2];
        *o++ = b64t[(a & 3) << 4 | b >> 4];
        *o++ = (char)(n > 1 ? b64t[(b & 15) << 2 | c >> 6] : '=');
        *o++ = (char)(n > 2 ? b64t[c & 63] : '=');
        d += 3;
        n = n > 3 ? n - 3 : 0;
    }
    *o = 0;
    return o;
}

int cf_b64d(const char *s, u8 *d, unsigned max)
{
    unsigned v = 0, bits = 0, n = 0, k;
    for (; *s && *s != ' ' && *s != '='; s++) {
        for (k = 0; k < 64 && b64t[k] != *s; k++)
            ;
        if (k == 64)
            return -1;
        v = (v << 6 | k) & 0x3FFF;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= max)
                return -1;
            d[n++] = (u8)(v >> bits);
        }
    }
    return (int)n;
}

/* ---- Benutzer ------------------------------------------------------------- */
int cf_parse(char *l, struct cf_user *u)
{
    char *f[4];
    unsigned i, n = 1;
    f[0] = l;
    for (i = 0; l[i]; i++)
        if (l[i] == ':' && n < 4) {
            l[i] = 0;
            f[n++] = l + i + 1;
        }
    if (*l == ';' || n < 2 || !*f[0] || slen(f[0]) >= sizeof(u->name))
        return -1;
    scopy(u->name, f[0], sizeof(u->name));
    u->lock = *f[1] == '@' ? CF_DOM : CF_KEY;
    if (n < 4)
        return *f[1] == '*' || *f[1] == '@' ? 0 : -1;
    if (slen(f[1]) != 32 || unhex(f[1], u->salt, 16) || slen(f[3]) != 64 ||
        unhex(f[3], u->hash, 32) || !(u->iter = num(f[2])))
        return -1;
    u->lock = 0;
    return 0;
}

int cf_user(const char *name, struct cf_user *u)
{
    unsigned h = cf_open("SSHD.USR");
    int r = -1;
    if (FAPI_FAILED(h))
        return -1;
    while (r && cf_line(h))
        if (!cf_parse(cf_l, u) && (!name || same(u->name, name)))
            r = 0;
    cf_done(h);
    return r;
}

int cf_hostkey(u8 *seed, u8 *pub)
{
    unsigned h = cf_open("SSHD.KEY");
    int r = -1;
    char *p;
    static char w[8];
    if (FAPI_FAILED(h))
        return -1;
    while (r && cf_line(h)) {           /* "ed25519 <geheim> <oeffentlich>" */
        p = cf_word(cf_l, w, sizeof(w));
        if (same(w, "ed25519") && slen(p) >= 129 && !unhex(p, seed, 32) &&
            p[64] == ' ' && !unhex(p + 65, pub, 32))
            r = 0;
    }
    cf_done(h);
    cr_zero(cf_l, sizeof(cf_l));
    return r;
}

/* ---- Protokoll ------------------------------------------------------------- */
static char *two(char *p, unsigned v)
{
    *p++ = (char)('0' + v / 10);
    *p++ = (char)('0' + v % 10);
    return p;
}

void cf_log(const char *a, const char *b, const char *c)
{
    static char l[180], old[48];
    static struct fapi_fhinfo fi;
    unsigned short dt[2];
    unsigned h, i;
    char *p = l;
    DosGetDateTime(dt);
    p = cf_dec(p, 1980 + (dt[0] >> 9));
    *p++ = '-';
    p = two(p, (dt[0] >> 5) & 15);
    *p++ = '-';
    p = two(p, dt[0] & 31);
    *p++ = ' ';
    p = two(p, dt[1] >> 11);
    *p++ = ':';
    p = two(p, (dt[1] >> 5) & 63);
    *p++ = ':';
    p = two(p, (dt[1] & 31) << 1);
    *p++ = ' ';
    *p = 0;
    scat(l, a, sizeof(l) - 2);
    scat(l, b, sizeof(l) - 2);
    scat(l, c, sizeof(l) - 2);
    for (i = 20; l[i]; i++)             /* Namen von aussen: keine        */
        if ((u8)l[i] < 32)              /* Steuerzeichen                  */
            l[i] = '?';
    scat(l, "\r\n", sizeof(l));
    h = DosOpen(cf_path("SSHD.LOG"));
    if (!FAPI_FAILED(h)) {              /* ab 64 KB von vorn, die alte    */
        fapi_call(FAPI_FHINFO, h, (unsigned)&fi, 0);    /* bleibt als .OLD */
        DosClose(h);
        if (fi.size > 0xFFFFUL) {
            scopy(old, cf_path("SSHD.OLD"), sizeof(old));
            DosDelete(old);
            DosMove(cf_path("SSHD.LOG"), old);
        }
    }
    h = DosAppend(cf_path("SSHD.LOG"));
    if (FAPI_FAILED(h))
        return;
    DosWrite(h, l, slen(l));
    DosClose(h);
}

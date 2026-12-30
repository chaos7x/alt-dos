/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DMESG.EXE - Meldungen des Kernels zeigen (nach dem Vorbild von dmesg):
 *
 *   DMESG [-c] [-C] [-d] [-t] [-T] [-r] [-x] [-w] [-W] [-l Stufen] [-n Zeilen]
 *
 * Der Kernel schreibt alles, was er auf dem Bildschirm meldet (Start,
 * Treiber, CONFIG.SYS, abgebrochene Programme und DOS-Boxen, Herunter-
 * fahren), und einiges nur dorthin (Rechner, PCI, Platten, Lesefehler,
 * Schlaf) mit Zeit seit dem Start und Stufe in einen Ring von 8 bis 32 KB
 * (FAPI_KLOG, kernel/klog.c). Am Zeilenanfang steht '[' fuer die Stufe
 * info, sonst das Byte 10h + Stufe.
 *
 * Wie bei Linux: -c zeigt und loescht danach, -C loescht nur, -d Abstand
 * zur vorigen Zeile, -t ohne Zeit, -T Datum und Uhrzeit, -r mit <Stufe>,
 * -x Stufe als Wort, -w wartet auf neue Meldungen (Strg+C), -W zeigt nur
 * neue, -l nur diese Stufen (err,warn). Anders: -n sind die letzten
 * Zeilen (bei Linux die Stufe der Konsole).
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];
static char in[1024], out[1024];
static unsigned on;
static unsigned char o_d, o_t, o_T, o_r, o_x, mask = 0xFF;
static struct fapi_proc2 pt;
static unsigned long base, day0;        /* -T: Sekunde des Starts am Tag  */
static unsigned long prev;
static unsigned char have_prev;
static unsigned skipl;                  /* noch so viele Zeilen auslassen */
static unsigned nlines;
static const char *const lv[8] = {
    "emerg", "alert", "crit", "err", "warn", "notice", "info", "debug"
};
static const unsigned char mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

#define DosKlog(buf, len, pos) fapi_call(FAPI_KLOG, (unsigned)(buf), (len), (pos))

static void flush(void)
{
    if (on)
        DosWrite(STDOUT, out, on);
    on = 0;
}

static void oc(char c)
{
    if (on == sizeof(out))
        flush();
    out[on++] = c;
}

static void os(const char *s) { while (*s) oc(*s++); }

/* *v durch d (hoechstens 15 Bit) -> Rest */
static unsigned divs(unsigned long *v, unsigned d)
{
    unsigned long r = 0, a = *v, q = 0;
    int i;
    for (i = 0; i < 32; i++) {
        r = (r << 1) | (a >> 31);
        a <<= 1;
        q <<= 1;
        if (r >= d) { r -= d; q |= 1; }
    }
    *v = q;
    return (unsigned)r;
}

static void onum(unsigned long v, unsigned w, char pad)
{
    char b[12];
    unsigned n = 0;
    do
        b[n++] = (char)('0' + divs(&v, 10));
    while (v);
    for (; w > n; w--)
        oc(pad);
    while (n)
        oc(b[--n]);
}

static void two(unsigned v) { onum(v, 2, '0'); }

static unsigned long mul60(unsigned long v) { return (v << 6) - (v << 2); }

static int leap(unsigned y) { return !(y & 3); }        /* 1980-2099      */

/* in der DOS-Box (gebundener Stub) kennt nur der Monitor die Laufzeit */
unsigned long b_up(void);
#pragma aux b_up = "mov ax,3401h" "int 0E0h" __value [__dx __ax] __modify [__bx __cx __si __di];

/* Startzeitpunkt: jetzt - Laufzeit, als Tag seit 1980 und Sekunde */
static void boot_time(void)
{
    unsigned dt[2], y, m, i;
    unsigned long s, up = 0;
    for (i = 0; i < 96; i++)
        if (DosProc(PROC_INFO2, i, &pt) == 0 && pt.p.state) {
            up = pt.now;
            break;
        }
    if (i == 96)                        /* nur in der Box, main() prueft  */
        up = b_up();
    divs(&up, 100);
    DosGetDateTime(dt);
    day0 = (dt[0] & 31) - 1;
    y = dt[0] >> 9;
    m = (dt[0] >> 5) & 15;
    for (i = 0; i < y; i++)
        day0 += leap(i) ? 366 : 365;
    for (i = 1; i < m && i < 13; i++)
        day0 += mdays[i - 1] + (i == 2 && leap(y));
    s = mul60(mul60(dt[1] >> 11) + ((dt[1] >> 5) & 63)) + (dt[1] & 31) * 2;
    while (s < up) {
        s += 86400UL;
        day0--;
    }
    base = s - up;
}

static void otime(unsigned long cs)     /* JJJJ-MM-TT hh:mm:ss            */
{
    unsigned y = 0, m = 0, n, sec, min, h;
    unsigned long d = day0;
    divs(&cs, 100);
    cs += base;
    sec = divs(&cs, 60);
    min = divs(&cs, 60);
    h = divs(&cs, 24);
    d += cs;
    while (d >= (n = leap(y) ? 366 : 365)) {
        d -= n;
        y++;
    }
    while (d >= (n = mdays[m] + (m == 1 && leap(y)))) {
        d -= n;
        m++;
    }
    onum(1980 + y, 4, '0'); oc('-');
    two(m + 1); oc('-');
    two((unsigned)d + 1); oc(' ');
    two(h); oc(':');
    two(min); oc(':');
    two(sec);
}

/* Zustand ueber Stuecke hinweg: 0 Anfang des Rings (angeschnittene Zeile
   auslassen), 1 Zeilenanfang, 2 in der Zeit, 3 im Text, 4 Zeile weg */
static unsigned char st;
static unsigned long tm;

static void head(unsigned l)            /* Zeit gelesen: Kopf der Zeile   */
{
    unsigned long d = have_prev ? tm - prev : 0;
    prev = tm;
    have_prev = 1;
    if (o_r) {
        oc('<'); oc((char)('0' + l)); oc('>');
    } else if (o_x) {
        os("kern  :");
        os(lv[l]);
        for (l = slen(lv[l]); l < 6; l++)
            oc(' ');
        os(": ");
    }
    if (o_t && !o_r)
        return;
    oc('[');
    if (o_T && !o_r)
        otime(tm);
    else {
        unsigned long s = o_d && !o_r ? d : tm;
        unsigned c = divs(&s, 100);
        if (o_d && !o_r)
            oc('<');
        onum(s, 5, ' ');
        oc('.');
        two(c);
        if (o_d && !o_r)
            oc('>');
    }
    os("] ");
}

static void feed(const char *p, unsigned n, int count)
{
    static unsigned char l;
    char c;
    while (n--) {
        c = *p++;
        if (st == 0 && c != '[' && (c & 0xF8) != 0x10)
            st = 4;
        if (st <= 1) {
            if (c == '\r' || c == '\n') {
                if (!count && !skipl && mask == 0xFF)
                    oc(c);
                continue;
            }
            l = (unsigned char)(c == '[' ? 6 : c & 7);
            tm = 0;
            st = 2;
        } else if (st == 2) {
            if (c >= '0' && c <= '9')
                tm = (tm << 3) + (tm << 1) + (unsigned)(c - '0');
            else if (c == ']') {
                if (!(mask & (1 << l)))
                    st = 4;
                else if (count) {
                    nlines++;
                    st = 4;
                } else if (skipl) {
                    skipl--;
                    prev = tm;
                    have_prev = 1;
                    st = 4;
                } else {
                    head(l);
                    st = 5;             /* Leerzeichen hinter ]           */
                }
            }
        } else if (st == 5)
            st = 3;
        else {
            if (st == 3)
                oc(c);
            if (c == '\n')
                st = 1;
        }
    }
}

static unsigned pass(int count)         /* ganzer Ring -> Ende            */
{
    unsigned n, pos = 0;
    st = 0;
    while ((n = DosKlog(in, sizeof(in), pos)) != 0 && n != FAPI_ERROR) {
        feed(in, n, count);
        pos += n;
    }
    return pos;
}

static int levels(char **pp)            /* err,warn oder 3,4; err+ = und hoeher */
{
    char *p = *pp, w[8];
    unsigned i, k;
    mask = 0;
    for (;;) {
        for (k = 0; *p && *p != ' ' && *p != ',' && *p != '+' && k < sizeof(w) - 1; )
            w[k++] = *p++;
        w[k] = 0;
        if (k == 1 && w[0] >= '0' && w[0] <= '7')
            i = (unsigned)(w[0] - '0');
        else
            for (i = 0; i < 8 && !same(w, lv[i]); i++)
                ;
        if (i == 8)
            return 0;
        mask |= (unsigned char)(1 << i);
        if (*p == '+') {                /* wie util-linux: schwerer als   */
            mask |= (unsigned char)((1 << i) - 1);
            p++;
        }
        if (*p != ',')
            break;
        p++;
    }
    *pp = p;
    return !*p || *p == ' ';
}

void main(void)
{
    char *a, *o;
    unsigned n, tail = 0, o_c = 0, o_C = 0, o_w = 0, sq, now;

    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[0] == '/' && a[1] == '?') {
            puts("Zeigt die Meldungen des Kernels (nach dem Vorbild von dmesg).\r\n\r\n"
                 "DMESG [-c] [-C] [-d] [-t] [-T] [-r] [-x] [-w] [-W] [-l Stufen] [-n Zeilen]\r\n\r\n"
                 "  -c  zeigen, danach l\x94schen     -C  nur l\x94schen\r\n"
                 "  -T  Datum und Uhrzeit         -t  ohne Zeit\r\n"
                 "  -d  Abstand zur Zeile davor   -r  mit <Stufe> wie im Ring\r\n"
                 "  -x  Stufe als Wort            -n  nur die letzten n Zeilen\r\n"
                 "  -w  auf neue Meldungen warten (Strg+C beendet)  -W  nur neue\r\n"
                 "  -l  nur diese Stufen: emerg,alert,crit,err,warn,notice,info,debug\r\n"
                 "      (warn+ = warn und schwerer)\r\n\r\n"
                 "Der Kernel h\x84lt die letzten 8 bis 32 KB seiner Meldungen (Start, Treiber,\r\n"
                 "Ger\x84te, Lesefehler, abgebrochene Programme und DOS-Boxen) mit der Zeit\r\n"
                 "seit dem Start in Sekunden.\r\n");
            return;
        }
        if (a[0] != '-' || !a[1] || a[1] == ' ')
            goto bad;
        for (o = a + 1; *o && *o != ' '; o++)
            switch (*o) {
            case 'c': o_c = 1; break;
            case 'C': o_C = 1; break;
            case 'd': o_d = 1; break;
            case 't': o_t = 1; break;
            case 'T': o_T = 1; break;
            case 'r': o_r = 1; break;
            case 'x': o_x = 1; break;
            case 'w': o_w = 1; break;
            case 'W': o_w = 2; break;
            case 'l':
            case 'n': {
                char c = *o;
                if (o[1] && o[1] != ' ')
                    o++;
                else {
                    a = next_word(a);
                    o = a;
                }
                if (c == 'l') {
                    if (!levels(&o))
                        goto bad;
                } else {
                    for (tail = 0; *o >= '0' && *o <= '9'; o++)
                        tail = tail * 10 + (*o - '0');
                    if (!tail || (*o && *o != ' '))
                        goto bad;
                }
                o--;
                break;
            }
            default:
                goto bad;
            }
    }
    if (DosKlog(in, 1, 0) == FAPI_ERROR) {      /* MS-DOS statt AT-DOS    */
        puts("dmesg: Kernelmeldungen gibt es nur unter AT-DOS und in seinen DOS-Boxen.\r\n");
        DosExit(1);
    }
    if (o_T)
        boot_time();
    if (!o_C) {
        sq = DosKlog(0, 0, KLOG_SEQ);
        if (o_w == 2)
            st = 1;
        else {
            if (tail) {                 /* erst zaehlen, dann zeigen      */
                pass(1);
                skipl = nlines > tail ? nlines - tail : 0;
            }
            sq = DosKlog(0, 0, KLOG_SEQ);
            pass(0);
        }
        flush();
        if (o_c)
            DosKlog(0, 0, 0xFFFF);
        while (o_w) {
            DosSleep(250);
            for (;;) {
                now = DosKlog(0, 0, KLOG_SEQ) - sq;     /* neue Bytes     */
                n = DosKlog(0, 0, 0);
                if (!now)
                    break;
                if (now > n) {          /* verpasst oder geloescht        */
                    sq += now - n;
                    st = 0;
                    now = n;
                    if (!now)
                        break;
                }
                n = DosKlog(in, now < sizeof(in) ? now : sizeof(in), n - now);
                if (!n || n == FAPI_ERROR)
                    break;
                feed(in, n, 0);
                sq += n;
            }
            flush();
        }
    } else
        DosKlog(0, 0, 0xFFFF);
    DosExit(0);
bad:
    puts("dmesg: ung\x81ltiger Schalter - ");
    puts(a);
    puts("\r\n");
    DosExit(1);
}

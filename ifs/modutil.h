/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - gemeinsame Hilfen der nur lesenden Plattenmodule
 * (EXT.IFS, EXFAT.IFS). Wird per #include in das Modul gezogen (jedes
 * Modul ist ein eigenes Segment, also keine gemeinsame Bibliothek).
 *
 * Namen: die Module halten Namen als UCS-2 (exFAT hat UTF-16, ext UTF-8)
 * und setzen sie fuer Programme in die Codepage der Sitzung um
 * (DH_CPTAB, bei jedem Auftrag geholt); was dort fehlt, wird '_' und das
 * Original geht per DH_UNINOTE an den Kernel (Kopie auf FAT/HPFS behaelt
 * es). Verglichen wird in Unicode ohne Gross/Klein (uniup). Kurznamen
 * fuer alte Programme und die Box wie bei HPFS.IFS: bis 3 Zeichen,
 * "~", 4 Hexziffern einer Pruefsumme, bis 3 Zeichen der Endung.
 */
#ifndef MODUTIL_H
#define MODUTIL_H
#include "../drivers/drvlib.h"
#include "../include/ifsmod.h"

void far_cpy(void __far *dst, const void __far *src, unsigned n);
#pragma aux far_cpy = "push ds" "mov ds,dx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__di __si __cx];

static unsigned dmasel;
static unsigned char __far *dma(void) { return MK_FP(dmasel, 0); }

#ifndef MU_FARONLY                      /* ext.c: nur ferne Fassungen */
static unsigned long le32(const unsigned char *p)
{
    return (p[0] | ((unsigned)p[1] << 8)) |
           ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

static unsigned le16(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}
#endif

#ifdef MU_FARONLY
static unsigned le16f(const unsigned char __far *p)
{
    return p[0] | ((unsigned)p[1] << 8);
}
#endif

static unsigned long le32f(const unsigned char __far *p)
{
    return (p[0] | ((unsigned)p[1] << 8)) |
           ((unsigned long)(p[2] | ((unsigned)p[3] << 8)) << 16);
}

/* ---- Codepage ----------------------------------------------------------- */
static const unsigned short cp437u[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

static unsigned short __far *ctab;      /* Codepage des Aufrufers, 0 = 437 */

static void cp_fetch(void)
{
    unsigned k = devhlp(DH_CPTAB, 0, 0, 0);
    ctab = k ? MK_FP(k, devhlp(DH_CPTAB, 0, 1, 0)) : 0;
}

static unsigned cp2uni(unsigned char c)
{
    return c < 0x80 ? c : ctab ? ctab[c - 0x80] : cp437u[c - 0x80];
}

static unsigned char uni2cp(unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (unsigned char)u;
    for (i = 0; i < 128; i++)
        if ((ctab ? ctab[i] : cp437u[i]) == u)
            return (unsigned char)(0x80 + i);
    return 0;
}

/* Grossbuchstabe in Unicode (Latin-1, Latin Extended-A, griechisch,
   kyrillisch) - fuer Vergleiche ohne Gross/Klein */
static unsigned uniup(unsigned u)
{
    if (u >= 'a' && u <= 'z')
        return u - 32;
    if (u < 0xE0)
        return u;
    if (u <= 0xFE)
        return u == 0xF7 ? u : u - 32;
    if (u == 0xFF)
        return 0x178;
    if (u >= 0x100 && u <= 0x17F)
        return (u >= 0x139 && u <= 0x148) || u >= 0x179 ? ((u & 1) ? u : u - 1)
                                                           : (u & 1) ? u - 1 : u;
    if (u >= 0x3B1 && u <= 0x3C9 && u != 0x3C2)
        return u - 32;
    if (u >= 0x430 && u <= 0x44F)
        return u - 32;
    if (u >= 0x450 && u <= 0x45F)
        return u - 80;
    return u;
}

/* ---- Namen -------------------------------------------------------------- */
static int dos_char(unsigned char c)
{
    return c > ' ' && c != '"' && c != '*' && c != '+' && c != ',' && c != '/' &&
           c != ':' && c != ';' && c != '<' && c != '=' && c != '>' && c != '?' &&
           c != '[' && c != '\\' && c != ']' && c != '|' && c != '.';
}

static unsigned char upcp(unsigned char c)
{
    unsigned char u;
    if (c < 0x80)
        return c >= 'a' && c <= 'z' ? (unsigned char)(c - 32) : c;
    u = uni2cp(uniup(cp2uni(c)));
    return u ? u : c;
}

static int is83(const unsigned char *n, unsigned l)
{
    unsigned i, b = 0, e = 0, dot = 0;
    for (i = 0; i < l; i++) {
        if (n[i] == '.') {
            if (dot++ || !b)
                return 0;
            continue;
        }
        if (!dos_char(n[i]))
            return 0;
        if (dot)
            e++;
        else
            b++;
    }
    return b && b <= 8 && e <= 3 && !(dot && !e);
}

/* Kurzname zum Namen n (Codepage, Laenge l) nach out (13 Byte): "" = Name
   ist schon 8.3 und gross; sonst XXX~HHHH.EEE (Pruefsumme ueber Unicode,
   damit sie nicht von der Codepage abhaengt: u = UCS-2 des Namens) */
static void make_alias(const unsigned char *n, unsigned l, const unsigned short *u,
                       char *out)
{
    unsigned i, k = 0, h = 0, ld = l, lower = 0;
    static const char hx[] = "0123456789ABCDEF";
    if (is83(n, l)) {
        for (i = 0; i < l; i++) {
            if (upcp(n[i]) != n[i])
                lower = 1;
            out[i] = (char)upcp(n[i]);
        }
        out[lower ? l : 0] = 0;
        return;
    }
    for (i = 0; i < l; i++) {
        h = (h << 5) + h + uniup(u[i]);
        if (n[i] == '.')
            ld = i;
    }
    for (i = 0; i < ld && k < 3; i++)
        if (dos_char(n[i]))
            out[k++] = (char)upcp(n[i]);
    if (!k)
        out[k++] = '_';
    out[k++] = '~';
    for (i = 4; i--; )
        out[k++] = hx[(h >> (i * 4)) & 15];
    if (ld < l) {
        unsigned e = 0;
        for (i = ld + 1; i < l && e < 3; i++)
            if (dos_char(n[i])) {
                if (!e)
                    out[k++] = '.';
                out[k++] = (char)upcp(n[i]);
                e++;
            }
    }
    out[k] = 0;
}

/* UCS-2 (u, l) -> Codepage nach n (0-terminiert); -> 1, wenn etwas fehlte */
static int uni_to_cp(const unsigned short *u, unsigned l, char *n)
{
    unsigned i;
    int lossy = 0;
    unsigned char c;
    for (i = 0; i < l; i++) {
        c = u[i] < ' ' ? 0 : uni2cp(u[i]);
        if (!c || c == '\\' || c == '/') {
            c = '_';
            lossy = 1;
        }
        n[i] = (char)c;
    }
    n[l] = 0;
    return lossy;
}

/* Pfadteil c (Codepage, Laenge cl) gleich dem Namen u (UCS-2, ul), ohne
   Gross/Klein? */
static int name_eq(const char *c, unsigned cl, const unsigned short *u, unsigned ul)
{
    unsigned i;
    if (cl != ul)
        return 0;
    for (i = 0; i < cl; i++)
        if (uniup(cp2uni((unsigned char)c[i])) != uniup(u[i]))
            return 0;
    return 1;
}

/* dasselbe gegen den Namen in der Codepage (n, nl): so findet man auch
   Namen, in denen Zeichen der Codepage fehlen ('_') */
static int cp_eq(const char *c, unsigned cl, const char *n, unsigned nl)
{
    unsigned i;
    if (cl != nl)
        return 0;
    for (i = 0; i < cl; i++)
        if (upcp((unsigned char)c[i]) != upcp((unsigned char)n[i]))
            return 0;
    return 1;
}

static void copy_name(char __far *d, const char *s, unsigned max)
{
    unsigned k;
    for (k = 0; s[k] && k < max - 1; k++)
        d[k] = s[k];
    d[k] = 0;
}

#ifndef MU_NO_TIME
/* ---- Zeit: Sekunden seit 1970 -> FAT-Datum/-Zeit ------------------------ */
static unsigned long dm_rem;
static unsigned long udivmod(unsigned long a, unsigned long b)
{
    unsigned long q = 0, r = 0;
    int i;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((a >> i) & 1);
        if (r >= b) {
            r -= b;
            q |= 1UL << i;
        }
    }
    dm_rem = r;
    return q;
}

static const unsigned char mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static unsigned short g_date, g_time;   /* Ergebnis von to_fat (SS != DS)  */

/* Schaltjahr im Bereich 1970-2106 (unsigned 32 Bit): 2100 ist keins */
#define MU_LEAP(y)  (!((y) & 3) && (y) != 2100)

static void to_fat(unsigned long t)
{
    unsigned long days, rem, r2;
    unsigned y = 1970, m = 0, yl, ml, h, mi;
    days = udivmod(t, 86400UL);
    rem = dm_rem;
    for (;;) {
        yl = MU_LEAP(y) ? 366 : 365;
        if (days < yl)
            break;
        days -= yl;
        y++;
    }
    for (;;) {
        ml = mdays[m] + (m == 1 && MU_LEAP(y));
        if (days < ml)
            break;
        days -= ml;
        m++;
    }
    h = (unsigned)udivmod(rem, 3600);
    r2 = dm_rem;
    mi = (unsigned)r2 / 60;
    if (y < 1980 || y > 2107) {
        g_date = (1 << 5) | 1;
        g_time = 0;
        return;
    }
    g_date = (unsigned short)(((y - 1980) << 9) | ((m + 1) << 5) | ((unsigned)days + 1));
    g_time = (unsigned short)((h << 11) | (mi << 5) | (((unsigned)r2 % 60) >> 1));
}

#endif /* MU_NO_TIME */

#endif

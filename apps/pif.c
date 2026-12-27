/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * pif.c - PIF-Dateien lesen und schreiben (pif.h)
 *
 * Aufbau nachgelesen in Wine (programs/winevdm) und an Dateien von
 * Windows 3.1 geprueft; eigener Code.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "pif.h"

#define H_MAX   0x20                    /* KB erwuenscht                  */
#define H_MIN   0x22
#define H_PROG  0x24
#define H_FLAGS 0x63                    /* 10h: am Ende schliessen        */
#define H_DIR   0x65
#define H_PAR   0xA5
#define H_LEN   0x171
#define S_HEAD  22                      /* Name 16, naechster, Daten, Laenge */
#define S_386   0x68

static const char s_ex[16] = "MICROSOFT PIFEX", s_386[16] = "WINDOWS 386 3.0",
                  s_286[16] = "WINDOWS 286 3.0", s_box[16] = "AT-DOS BOX";

#define W(b, o) (*(unsigned short *)((b) + (o)))

static void get(char *d, const unsigned char *s, unsigned n)    /* n Zeichen, 0 */
{
    unsigned i;
    for (i = 0; i < n && s[i]; i++)
        d[i] = s[i];
    while (i && d[i - 1] == ' ')
        i--;
    d[i] = 0;
}
static void put(unsigned char *d, const char *s, unsigned n, char fill)
{
    for (; n && *s; n--)
        *d++ = *s++;
    for (; n; n--)
        *d++ = fill;
}

/* Abschnitt suchen -> Stelle seines Kopfs, 0 = fehlt; *last = letzter Kopf */
static unsigned sect(const unsigned char *b, unsigned n, const char *name, unsigned *last)
{
    unsigned o = H_LEN, i, k;
    for (k = 0; k < 16 && o >= H_LEN && o <= n - S_HEAD; k++) {
        *last = o;
        for (i = 0; i < 15 && b[o + i] == (unsigned char)name[i] && name[i]; i++)
            ;
        if (b[o + i] == (unsigned char)name[i] &&
            W(b, o + 18) <= n && W(b, o + 20) <= n - W(b, o + 18))
            return o;
        o = W(b, o + 16);
    }
    return 0;
}

void pif_new(struct pif *p)
{
    unsigned i;
    for (i = 0; i < sizeof(*p); i++)
        ((char *)p)[i] = 0;
    p->kb = PIF_NOLIM;
    p->ems = p->xms = 2048;             /* wie die DOSBOX.INI             */
    p->fl = PF_EXIT | PF_IDLE | PF_386;
}

unsigned pif_load(const char *path, unsigned char *b, struct pif *p)
{
    unsigned h = DosOpen(path), n, o, l, f;
    pif_new(p);
    if (FAPI_FAILED(h))
        return 0;
    n = DosRead(h, b, PIF_MAX);
    DosClose(h);
    if (FAPI_FAILED(n) || n < H_LEN)
        return 1;
    get(p->title, b + 2, 30);
    get(p->prog, b + H_PROG, 63);
    get(p->dir, b + H_DIR, 64);
    get(p->par, b + H_PAR, 64);
    p->fl = b[H_FLAGS] & 0x10 ? PF_EXIT | PF_IDLE : PF_IDLE;
    if (!p->prog[0])
        return 1;
    if (n < H_LEN + S_HEAD || !sect(b, n, s_ex, &l))
        return n;                       /* nur der Kopf (Windows 2.x)     */
    if ((o = sect(b, n, s_386, &l)) != 0 && W(b, o + 20) >= S_386) {
        o = W(b, o + 18);
        p->kb = W(b, o);
        p->ems = W(b, o + 8);
        p->xms = W(b, o + 12);
        f = W(b, o + 16);
        p->fl = (p->fl & PF_EXIT) | PF_386 | (f & 0x0008 ? PF_FULL : 0) |
                (f & 0x0001 ? PF_ACTIVE : 0) | (f & 0x1000 ? PF_IDLE : 0);
        if (b[o + 40])                  /* eigene Parameter im erweiterten */
            get(p->par, b + o + 40, 64);        /* Modus                  */
    }
    if ((o = sect(b, n, s_box, &l)) != 0) {
        l = W(b, o + 20);
        get(p->x, b + W(b, o + 18), l < PIF_XLEN - 1 ? l : PIF_XLEN - 1);
    }
    return n;
}

/* Abschnitt anhaengen -> Stelle der Daten (genullt), 0 = kein Platz */
static unsigned add(unsigned char *b, unsigned *n, const char *name, unsigned len)
{
    unsigned l = 0, o = *n, i;
    if (o + S_HEAD + len > PIF_MAX)
        return 0;
    if (o > H_LEN)
        sect(b, o, "?", &l);
    for (i = 0; i < S_HEAD + len; i++)
        b[o + i] = 0;
    put(b + o, name, 16, 0);
    if (l)
        W(b, l + 16) = o;
    W(b, o + 16) = 0xFFFF;
    W(b, o + 18) = o + S_HEAD;
    W(b, o + 20) = len;
    *n = o + S_HEAD + len;
    return o + S_HEAD;
}

unsigned pif_build(const struct pif *p, unsigned char *b, unsigned n)
{
    unsigned o, l, i;
    unsigned char s;
    if (n < H_LEN) {
        for (i = 0; i < PIF_MAX; i++)
            b[i] = 0;
        W(b, H_MAX) = 640;
        W(b, H_MIN) = 128;
        b[H_FLAGS] = 0x02;
        b[0xE5] = 0x7F;                 /* Bildschirm: wie Windows 3.1    */
        b[0xE6] = 1;
        b[0xE8] = 0xFF;
        b[0xE9] = 25;
        b[0xEA] = 80;
        b[0xED] = 0x17;
        b[0x16F] = 0xE0;
        b[0x170] = 0x60;
        n = H_LEN;
    }
    if (n < H_LEN + S_HEAD || !sect(b, n, s_ex, &l)) {
        n = H_LEN;                      /* nur ein Kopf: Kette beginnen   */
        o = add(b, &n, s_ex, 0);
        W(b, o - 4) = 0;                /* er beschreibt den Kopf selbst  */
        W(b, o - 2) = H_LEN;
    }
    put(b + 2, p->title, 30, ' ');
    put(b + H_PROG, p->prog, 63, 0);
    put(b + H_DIR, p->dir, 64, 0);
    put(b + H_PAR, p->par, 64, 0);
    b[H_FLAGS] = b[H_FLAGS] & ~0x10 | (p->fl & PF_EXIT ? 0x10 : 0);
    o = sect(b, n, s_386, &l);
    if (o && W(b, o + 20) >= S_386)
        o = W(b, o + 18);
    else {
        if (!(o = add(b, &n, s_386, S_386)))
            return 0;
        W(b, o + 2) = 128;
        W(b, o + 4) = 100;              /* Vorrang vorn, hinten           */
        W(b, o + 6) = 50;
        W(b, o + 18) = 0x0002;          /* schnelles Einfuegen            */
        W(b, o + 20) = 0x0017;          /* Bildschirm: Textmodus          */
    }
    W(b, o) = p->kb;
    if (W(b, o + 2) > p->kb)
        W(b, o + 2) = p->kb;            /* nie mehr verlangt als erlaubt  */
    W(b, o + 8) = p->ems;
    if (W(b, o + 10) > p->ems)
        W(b, o + 10) = p->ems;
    W(b, o + 12) = p->xms;
    if (W(b, o + 14) > p->xms)
        W(b, o + 14) = p->xms;
    W(b, o + 16) = W(b, o + 16) & ~0x1009 | (p->fl & PF_FULL ? 0x0008 : 0) |
                   (p->fl & PF_ACTIVE ? 0x0001 : 0) | (p->fl & PF_IDLE ? 0x1000 : 0);
    put(b + o + 40, p->par, 64, 0);
    if (!sect(b, n, s_286, &l) && !add(b, &n, s_286, 6))
        return 0;
    o = sect(b, n, s_box, &l);
    if (o && W(b, o + 20) >= PIF_XLEN)
        o = W(b, o + 18);
    else if (p->x[0]) {
        if (o)
            b[o] = '-';                 /* zu kurzer von anderer Hand     */
        if (!(o = add(b, &n, s_box, PIF_XLEN)))
            return 0;
    }
    if (o)
        put(b + o, p->x, PIF_XLEN - 1, 0);
    for (s = 0, i = 2; i < H_LEN; i++)
        s += b[i];
    b[1] = s;
    return n;
}

static char *app(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}
static char *lim(char *d, const char *key, unsigned v)
{
    char t[6];
    int i = 5;
    d = app(d, key);
    if (v == PIF_NOLIM)
        return app(d, "-1 ");
    t[5] = 0;
    do
        t[--i] = (char)('0' + v % 10);
    while ((v /= 10) != 0);
    return app(app(d, t + i), " ");
}

void pif_box(const struct pif *p, char *d)
{
    *d = 0;
    if (p->fl & PF_386) {
        if (p->kb < 640)                /* der Kernel nimmt mindestens 256 */
            d = lim(d, "RMSIZE=", p->kb < 256 ? 256 : p->kb);
        d = lim(d, "EMS_MEMORY_LIMIT=", p->ems);
        d = lim(d, "XMS_MEMORY_LIMIT=", p->xms);
        if (!(p->fl & PF_IDLE))
            d = app(d, "IDLE_SENSITIVITY=100 ");
    }
    app(d, p->x);
}

/* Programm ohne Verzeichnis, das neben der PIF-Datei liegt: von dort
   (Windows nimmt nur Anfangsverzeichnis, aktuelles Verzeichnis und PATH) */
void pif_home(const char *path, struct pif *p)
{
    char b[132];
    unsigned i, k = 0, n;
    for (i = 0; p->prog[i]; i++)
        if (p->prog[i] == '\\' || p->prog[i] == ':')
            return;
    n = i;
    for (i = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == ':')
            k = i + 1;
    if (!k || k + n > 63)
        return;
    for (i = 0; i < k; i++)
        b[i] = path[i];
    for (i = 0; i <= n; i++)
        b[k + i] = p->prog[i];
    i = DosOpen(b);
    if (FAPI_FAILED(i))
        return;
    DosClose(i);
    for (i = 0; i <= k + n; i++)
        p->prog[i] = b[i];
}

int pif_name(const char *s)
{
    unsigned n;
    for (n = 0; s[n]; n++)
        ;
    return n > 4 && s[n - 4] == '.' && (s[n - 3] & 0xDF) == 'P' &&
           (s[n - 2] & 0xDF) == 'I' && (s[n - 1] & 0xDF) == 'F';
}

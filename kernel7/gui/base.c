/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Speicher, Texte, INI-Dateien
 *
 * Braucht weder Fenster noch den Anzeigedienst: auch PRINT und der Editor nehmen es. */
#include "gi.h"

/* --- Speicher -------------------------------------------------------------- */

/* Bloecke liegen lueckenlos in Stuecken von 64 KB: Kopf mit Laenge (Vielfaches
 * von 16) und Bit 0 = belegt. Freie Nachbarn werden beim Suchen vereint. */
struct blk { uint32_t len, user, rsv[2]; };
struct arena { struct arena *next; uint32_t size, free, rsv; };
#define ARENA   65536U
#define BIG     (ARENA / 2)
static struct arena *arenas;

static struct blk *blk_next(struct blk *b)
{
    return (struct blk *)((uint8_t *)b + (b->len & ~1U));
}
static struct blk *take(struct arena *a, uint32_t n)
{
    struct blk *b = (struct blk *)(a + 1), *k;
    for (; b->len; b = blk_next(b)) {
        if (b->len & 1)
            continue;
        while (k = blk_next(b), k->len && !(k->len & 1))
            b->len += k->len;
        if (b->len < n)
            continue;
        if (b->len - n >= 48) {
            k = (struct blk *)((uint8_t *)b + n);
            k->len = b->len - n;
            b->len = n;
        }
        a->free -= b->len;
        b->len |= 1;
        return b;
    }
    return 0;
}
void *GuiAlloc(unsigned n)
{
    uint32_t want = (n + sizeof(struct blk) + 15) & ~15U;
    struct arena *a;
    struct blk *b = 0;
    if (want < n)
        return 0;
    if (want >= BIG) {                  /* eigener Bereich, der Kernel nullt ihn */
        unsigned r = DosAllocMem(want);
        if (FAPI_FAILED(r))
            return 0;
        b = GUI_PTR(r);
        b->len = 0;
        b->user = n;
        return b + 1;
    }
    for (a = arenas; a && !b; a = a->next)
        if (a->free >= want)
            b = take(a, want);
    if (!b) {
        unsigned r = DosAllocMem(ARENA);
        if (FAPI_FAILED(r))
            return 0;
        a = GUI_PTR(r);
        a->next = arenas;
        a->size = ARENA;
        a->free = ARENA - sizeof *a - sizeof *b;
        arenas = a;
        b = (struct blk *)(a + 1);
        b->len = a->free;
        blk_next(b)->len = 0;
        b = take(a, want);
    }
    b->user = n;
    return memset(b + 1, 0, n);
}
void GuiFree(void *p)
{
    struct blk *b = (struct blk *)p - 1;
    struct arena *a;
    if (!p)
        return;
    if (!b->len) {
        DosFreeMem((unsigned)(uintptr_t)b);
        return;
    }
    for (a = arenas; a; a = a->next)
        if ((uint8_t *)b > (uint8_t *)a && (uint8_t *)b < (uint8_t *)a + a->size) {
            b->len &= ~1U;
            a->free += b->len;
            return;
        }
}
unsigned GuiMemSize(const void *p) { return p ? ((const struct blk *)p - 1)->user : 0; }
void *GuiRealloc(void *p, unsigned n)
{
    struct blk *b = (struct blk *)p - 1;
    void *q;
    if (!p)
        return GuiAlloc(n);
    if (b->len && n + sizeof *b <= (b->len & ~1U)) {
        if (n > b->user)
            memset((uint8_t *)p + b->user, 0, n - b->user);
        b->user = n;
        return p;
    }
    q = GuiAlloc(n);
    if (q) {
        memcpy(q, p, b->user < n ? b->user : n);
        GuiFree(p);
    }
    return q;
}

/* --- Zeichensatz: Programme der 6.x rechnen mit ANSI (CP1252), alles andere mit CP437 ------- */

const uint8_t ansi_oem[128] = {
    63, 63, 39, 159, 34, 46, 63, 63, 94, 63, 83, 60, 79, 63, 63, 63, 63, 39, 39, 34, 34, 249, 45,
    45, 63, 63, 115, 62, 111, 63, 63, 89, 255, 173, 155, 156, 42, 157, 124, 63, 34, 99, 166, 174,
    170, 45, 114, 45, 248, 241, 253, 51, 39, 230, 63, 250, 44, 49, 167, 175, 172, 171, 51, 168, 65,
    65, 65, 65, 142, 143, 146, 128, 69, 144, 69, 69, 73, 73, 73, 73, 68, 165, 79, 79, 79, 79, 153,
    120, 79, 85, 85, 85, 154, 89, 80, 225, 133, 160, 131, 97, 132, 134, 145, 135, 138, 130, 136,
    137, 141, 161, 140, 139, 100, 164, 149, 162, 147, 111, 148, 246, 111, 151, 163, 150, 129, 121,
    112, 152 };
const uint8_t oem_ansi[128] = {
    199, 252, 233, 226, 228, 224, 229, 231, 234, 235, 232, 239, 238, 236, 196, 197, 201, 230, 198,
    244, 246, 242, 251, 249, 255, 214, 220, 162, 163, 165, 80, 131, 225, 237, 243, 250, 241, 209,
    170, 186, 191, 63, 172, 189, 188, 161, 171, 187, 35, 35, 35, 124, 43, 63, 63, 63, 63, 43, 124,
    43, 43, 63, 63, 43, 43, 43, 43, 43, 45, 43, 63, 63, 43, 43, 43, 43, 43, 61, 43, 63, 63, 63, 63,
    63, 63, 63, 63, 63, 63, 43, 43, 35, 35, 35, 35, 35, 63, 223, 63, 63, 63, 63, 181, 63, 63, 63,
    63, 63, 63, 63, 63, 63, 63, 177, 62, 60, 63, 63, 247, 126, 176, 183, 183, 118, 110, 178, 183,
    160 };
void GuiOemToAnsi(const char *s, char *d)
{
    for (; (*d = (char)CHAR_IN(*s)) != 0; s++, d++)
        ;
}
void GuiAnsiToOem(const char *s, char *d)
{
    for (; (*d = (char)GLYPH(*s)) != 0; s++, d++)
        ;
}
/* --- Texte ------------------------------------------------------------------ */

int s_len(const char *s) { return s ? (int)lib_len(s) : 0; }
void s_cpy(char *d, const char *s, int max)
{
    if (max <= 0)
        return;
    while (--max && s && *s)
        *d++ = *s++;
    *d = 0;
}
char *dup(const char *s)
{
    unsigned n = (unsigned)s_len(s) + 1;
    char *d = GuiAlloc(n);
    if (d)
        s_cpy(d, s, (int)n);
    return d;
}
int upc(int c) { return CHAR_IN(lib_up((char)GLYPH(c))); }
int s_icmp(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return upc(*a) - upc(*b);
}

/* --- INI-Dateien (C:\\DOS, CP437) --------------------------------------------------------- */

WORD GuiGetWindowsDirectory(char *buf, WORD n)
{
    if (FAPI_FAILED(DosGetEnv("WINDIR", buf, n)) || !*buf)
        s_cpy(buf, "C:\\DOS", (int)n);
    return (WORD)s_len(buf);
}
static void ini_name(char *p, const char *file, int max)
{
    const char *s;
    int n;
    for (s = file; *s && *s != '\\' && *s != ':'; s++)
        ;
    if (*s) {
        s_cpy(p, file, max);
        return;
    }
    GuiGetWindowsDirectory(p, (WORD)max);
    n = s_len(p);
    p[n++] = '\\';
    s_cpy(p + n, file, max - n);
}
static char *ini_read(const char *file, int more, int *len)
{
    char p[260];
    unsigned h, n, max = 4096;
    char *b, *t;
    ini_name(p, file, sizeof p);
    *len = 0;
    b = GuiAlloc(max + (unsigned)more + 1);
    h = DosOpen(p);
    if (FAPI_FAILED(h) || !b)
        return b;
    for (;;) {
        n = DosRead(h, b + *len, max - (unsigned)*len);
        if (FAPI_FAILED(n) || !n)
            break;
        *len += (int)n;
        if ((unsigned)*len == max) {
            max *= 2;
            t = max > 1024 * 1024 ? 0 : GuiRealloc(b, max + (unsigned)more + 1);
            if (!t)
                break;
            b = t;
        }
    }
    DosClose(h);
    b[*len] = 0;
    if (IS_ANSI)
        for (n = 0; n < (unsigned)*len; n++)
            b[n] = (char)CHAR_IN(b[n]);
    return b;
}
static int same(const char *a, int n, const char *b)    /* ohne Gross und klein */
{
    int i;
    while (n && (a[n - 1] == ' ' || a[n - 1] == '\t'))
        n--;
    for (i = 0; i < n && b[i] && upc(a[i]) == upc(b[i]); i++)
        ;
    return i == n && !b[i];
}
/* Zeile ab p: Ende ohne CR LF, *next = die naechste */
static int line(const char *b, int len, int p, int *next)
{
    int e = p;
    while (e < len && b[e] != '\r' && b[e] != '\n')
        e++;
    *next = e;
    while (*next < len && (b[*next] == '\r' || b[*next] == '\n'))
        if (b[(*next)++] == '\n')
            break;
    return e;
}
/* Abschnitt: *from = erste Zeile darin, *to = Ende; 0 = keiner */
static int section(const char *b, int len, const char *sec, int *from, int *to)
{
    int p = 0, n, e, in = 0;
    while (p < len) {
        e = line(b, len, p, &n);
        if (b[p] == '[') {
            int k = p + 1;
            if (in) {
                *to = p;
                return 1;
            }
            while (k < e && b[k] != ']')
                k++;
            if (same(b + p + 1, k - p - 1, sec)) {
                in = 1;
                *from = n;
            }
        }
        p = n;
    }
    *to = len;
    return in;
}
int GuiGetProfile(const char *file, const char *sec, const char *key, const char *def, char *buf, int n)
{
    int len, a, z, e, nx, o = 0;
    char *b = ini_read(file, 0, &len);
    if (n <= 0) {
        GuiFree(b);
        return 0;
    }
    s_cpy(buf, def, n);
    if (b && section(b, len, sec, &a, &z)) {
        if (!key)
            *buf = 0;
        for (; a < z; a = nx) {
            int q;
            e = line(b, len, a, &nx);
            for (q = a; q < e && b[q] != '='; q++)
                ;
            if (q == e || b[a] == ';')
                continue;
            if (!key) {                 /* Liste der Namen */
                if (o + q - a + 2 > n)
                    break;
                memcpy(buf + o, b + a, (unsigned)(q - a));
                o += q - a;
                buf[o++] = 0;
            } else if (same(b + a, q - a, key)) {
                q++;
                while (q < e && b[q] == ' ')
                    q++;
                b[e] = 0;
                if (e - q > 1 && (b[q] == '"' || b[q] == '\'') && b[e - 1] == b[q]) {
                    b[e - 1] = 0;
                    q++;
                }
                s_cpy(buf, b + q, n);
                break;
            }
        }
        if (!key)
            buf[o] = 0;
    }
    GuiFree(b);
    return key ? s_len(buf) : o;
}
WORD GuiGetProfileInt(const char *file, const char *sec, const char *key, int def)
{
    char b[24], *s = b;
    int v = 0, neg = 0;
    if (!GuiGetProfile(file, sec, key, "", b, sizeof b))
        return (WORD)def;
    if (*s == '-') {
        neg = 1;
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + *s++ - '0';
    return (WORD)(neg ? -v : v);
}
BOOL GuiWriteProfile(const char *file, const char *sec, const char *key, const char *val)
{
    char p[260], *b, *t;
    int len, a, z, e, nx, o = 0, more = s_len(sec) + s_len(key) + s_len(val) + 16, cut_a = -1, cut_z = 0;
    unsigned h, n;
    b = ini_read(file, 0, &len);
    t = b ? GuiAlloc((unsigned)(len + more)) : 0;
    if (!t) {
        GuiFree(b);
        return 0;
    }
#define ADD(s, k) (memcpy(t + o, s, (unsigned)(k)), o += (int)(k))
    if (!section(b, len, sec, &a, &z)) {
        ADD(b, len);
        if (key && val) {
            if (len && b[len - 1] != '\n')
                ADD("\r\n", 2);
            ADD("[", 1);
            ADD(sec, s_len(sec));
            ADD("]\r\n", 3);
            a = z = len;
            cut_a = cut_z = len;
        }
    } else if (!key) {                  /* ganzer Abschnitt weg */
        while (a > 0 && b[a - 1] != '[')
            a--;
        ADD(b, a - 1);
        ADD(b + z, len - z);
    } else {
        for (; a < z; a = nx) {
            int q;
            e = line(b, len, a, &nx);
            for (q = a; q < e && b[q] != '='; q++)
                ;
            if (q < e && same(b + a, q - a, key)) {
                cut_a = a;
                cut_z = nx;
                break;
            }
        }
        if (cut_a < 0) {                /* ans Ende, vor Leerzeilen */
            for (cut_a = z; cut_a > 1 && b[cut_a - 1] == '\n' &&
                 (b[cut_a - 2] == '\n' || (cut_a > 2 && b[cut_a - 2] == '\r' && b[cut_a - 3] == '\n'));)
                cut_a -= b[cut_a - 2] == '\r' ? 2 : 1;
            cut_z = cut_a;
        }
        ADD(b, cut_a);
        if (val && cut_a && b[cut_a - 1] != '\n')
            ADD("\r\n", 2);
    }
    if (key && val && cut_a >= 0) {
        ADD(key, s_len(key));
        ADD("=", 1);
        ADD(val, s_len(val));
        ADD("\r\n", 2);
    }
    if (cut_a >= 0)
        ADD(b + cut_z, len - cut_z);
#undef ADD
    a = o == len;
    for (e = 0; a && e < len; e++)
        a = t[e] == b[e];
    n = (unsigned)o;
    if (!a) {                           /* nur schreiben, was neu ist */
        ini_name(p, file, sizeof p);
        h = DosCreate(p);
        if (!FAPI_FAILED(h)) {
            for (e = 0; IS_ANSI && e < o; e++)
                t[e] = (char)GLYPH(t[e]);
            n = DosWrite(h, t, (unsigned)o);
            DosClose(h);
        } else
            n = ~0U;
    }
    GuiFree(b);
    GuiFree(t);
    return n == (unsigned)o;
}

/* Texte zwischen Programm und Dienst */
static char *turn(const char *s, void (*f)(const char *, char *))
{
    static char b[4][512];
    static unsigned n;
    char *d = b[n++ & 3];
    s_cpy(d, s, sizeof b[0]);
    f(d, d);
    return d;
}
char *own(const char *s) { return IS_ANSI && s ? turn(s, GuiOemToAnsi) : (char *)s; }
char *plain(const char *s) { return IS_ANSI && s ? turn(s, GuiAnsiToOem) : (char *)s; }

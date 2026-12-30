/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - NTFS anlegen, fuer FORMAT.EXE und (host.c) den Baurechner
 *
 * Eigener Code; Aufbau nachgelesen in ntfs-3g (GPLv2+), Microsofts Doku und an
 * Laufwerken, die Windows NT 3.51 angelegt hat. Version 1.2 wie dort: die liest jedes
 * Windows, ab 2000 hebt es sie beim ersten Benutzen selbst auf 3.x.
 *
 * Vorn $Boot und $MFT, dahinter bleibt ein Achtel frei, damit $MFT am Stueck waechst;
 * dann die uebrige Verwaltung, in der Mitte nur die Kopie der ersten Saetze. Den
 * Bootsektor gibt es dreimal: NT 3.51 sucht seine Kopie im mittleren Cluster (der
 * gehoert zu $Boot), alle spaeteren im letzten Sektor, der nicht mitzaehlt.
 *
 * Der alte Bootsektor geht zuerst, der neue kommt zuletzt (wie mkfat.c). */
#include "mkfat.h"

#define NREC   64                       /* Saetze am Anfang */
#define NBAD   60
#define ADEF   2560                     /* $AttrDef wie ab Windows 2000; NT 3.51 legt 36000
                                         * an, das lehnt ntfs3 von Linux ab */
#define SYSF   6                        /* versteckt, System */

static uint8_t *const rec = fmt_buf, *const work = fmt_buf + 4096;
static uint8_t *at;                     /* Ende der Attribute in rec */
static uint32_t csh, rsize, isize, nclus, mbit, mid, nbad, lbad[NBAD];
static uint64_t now;

static void wr16(uint8_t *p, uint32_t n) { *(uint16_t *)p = (uint16_t)n; }
static void wr32(uint8_t *p, uint32_t n) { *(uint32_t *)p = n; }
static void wr64(uint8_t *p, uint64_t n) { *(uint64_t *)p = n; }
static uint32_t clus(uint32_t bytes) { return (bytes + (512UL << csh) - 1) >> (9 + csh); }

/* Grossbuchstaben wie Windows NT 3.51 (Unicode 1.1): ab, wie viele, jeder zweite? und
 * der Abstand. Danach sind Verzeichnisse sortiert; es gilt immer die Tabelle auf dem
 * Laufwerk */
static const struct { uint16_t from; uint8_t n, step; int16_t d; } ups[] = {
    { 0x61, 26, 1, -32 }, { 0xE0, 23, 1, -32 }, { 0xF8, 7, 1, -32 }, { 0xFF, 1, 1, 121 },
    { 0x101, 24, 2, -1 }, { 0x131, 1, 1, -232 }, { 0x133, 3, 2, -1 }, { 0x13A, 8, 2, -1 },
    { 0x14B, 23, 2, -1 }, { 0x17A, 3, 2, -1 }, { 0x183, 2, 2, -1 }, { 0x188, 1, 1, -1 },
    { 0x18C, 1, 1, -1 }, { 0x192, 1, 1, -1 }, { 0x199, 1, 1, -1 }, { 0x1A1, 3, 2, -1 },
    { 0x1A8, 1, 1, -1 }, { 0x1AD, 1, 1, -1 }, { 0x1B0, 1, 1, -1 }, { 0x1B4, 2, 2, -1 },
    { 0x1B9, 1, 1, -1 }, { 0x1BD, 1, 1, -1 }, { 0x1C5, 1, 1, -1 }, { 0x1C6, 1, 1, -2 },
    { 0x1C8, 1, 1, -1 }, { 0x1C9, 1, 1, -2 }, { 0x1CB, 1, 1, -1 }, { 0x1CC, 1, 1, -2 },
    { 0x1CE, 8, 2, -1 }, { 0x1DD, 1, 1, -79 }, { 0x1DF, 9, 2, -1 }, { 0x1F2, 1, 1, -1 },
    { 0x1F3, 1, 1, -2 }, { 0x1F5, 1, 1, -1 }, { 0x1FB, 15, 2, -1 }, { 0x253, 1, 1, -210 },
    { 0x254, 1, 1, -206 }, { 0x256, 2, 1, -205 }, { 0x259, 1, 1, -202 }, { 0x25B, 1, 1, -203 },
    { 0x260, 1, 1, -205 }, { 0x263, 1, 1, -207 }, { 0x268, 1, 1, -209 }, { 0x269, 1, 1, -211 },
    { 0x26F, 1, 1, -211 }, { 0x272, 1, 1, -213 }, { 0x275, 1, 1, -214 }, { 0x283, 1, 1, -218 },
    { 0x288, 1, 1, -218 }, { 0x28A, 2, 1, -217 }, { 0x292, 1, 1, -219 }, { 0x3AC, 1, 1, -38 },
    { 0x3AD, 3, 1, -37 }, { 0x3B1, 17, 1, -32 }, { 0x3C2, 1, 1, -31 }, { 0x3C3, 9, 1, -32 },
    { 0x3CC, 1, 1, -64 }, { 0x3CD, 2, 1, -63 }, { 0x3D0, 1, 1, -62 }, { 0x3D1, 1, 1, -57 },
    { 0x3D5, 1, 1, -47 }, { 0x3D6, 1, 1, -54 }, { 0x3E3, 7, 2, -1 }, { 0x3F0, 1, 1, -86 },
    { 0x3F1, 1, 1, -80 }, { 0x430, 32, 1, -32 }, { 0x451, 12, 1, -80 }, { 0x45E, 2, 1, -80 },
    { 0x461, 17, 2, -1 }, { 0x491, 24, 2, -1 }, { 0x4C2, 2, 2, -1 }, { 0x4C8, 1, 1, -1 },
    { 0x4CC, 1, 1, -1 }, { 0x4D1, 14, 2, -1 }, { 0x4EF, 4, 2, -1 }, { 0x4F9, 1, 1, -1 },
    { 0x561, 38, 1, -48 }, { 0x10D0, 38, 1, -48 }, { 0x1E01, 75, 2, -1 }, { 0x1EA1, 45, 2, -1 },
    { 0x1F00, 8, 1, 8 }, { 0x1F10, 6, 1, 8 }, { 0x1F20, 8, 1, 8 }, { 0x1F30, 8, 1, 8 },
    { 0x1F40, 6, 1, 8 }, { 0x1F51, 4, 2, 8 }, { 0x1F60, 8, 1, 8 }, { 0x1F70, 2, 1, 74 },
    { 0x1F72, 4, 1, 86 }, { 0x1F76, 2, 1, 100 }, { 0x1F78, 2, 1, 128 }, { 0x1F7A, 2, 1, 112 },
    { 0x1F7C, 2, 1, 126 }, { 0x1FB0, 2, 1, 8 }, { 0x1FD0, 2, 1, 8 }, { 0x1FE0, 2, 1, 8 },
    { 0x1FE5, 1, 1, 7 }, { 0x2170, 16, 1, -16 }, { 0x24D0, 26, 1, -26 }, { 0xFF41, 26, 1, -32 },
};

/* Art, Regel fuers Sortieren, Kennzeichen, kleinste und groesste Laenge */
static const struct { char name[24]; uint8_t type, rule, flags, min; uint32_t max; } defs[] = {
    { "$STANDARD_INFORMATION", 0x10, 0, 0x40, 0x30, 0x30 },
    { "$ATTRIBUTE_LIST", 0x20, 0, 0x80, 0, ~0U },
    { "$FILE_NAME", 0x30, 0, 0x42, 0x44, 0x242 },
    { "$VOLUME_VERSION", 0x40, 0, 0x40, 8, 8 },
    { "$SECURITY_DESCRIPTOR", 0x50, 0, 0x80, 0, ~0U },
    { "$VOLUME_NAME", 0x60, 0, 0x40, 2, 0x100 },
    { "$VOLUME_INFORMATION", 0x70, 0, 0x40, 12, 12 },
    { "$DATA", 0x80, 0, 0, 0, ~0U },
    { "$INDEX_ROOT", 0x90, 0, 0x40, 0, ~0U },
    { "$INDEX_ALLOCATION", 0xA0, 0, 0x80, 0, ~0U },
    { "$BITMAP", 0xB0, 0, 0x80, 0, ~0U },
    { "$SYMBOLIC_LINK", 0xC0, 0, 0x80, 0, ~0U },
    { "$EA_INFORMATION", 0xD0, 0, 0x40, 8, 8 },
    { "$EA", 0xE0, 0, 0, 0, 0x10000 },
};

/* Rechte: Besitzer Administratoren. Die Verwaltung liest nur das System und wer
 * Administrator ist, im Stammverzeichnis darf jeder alles */
#define SID_ADMIN 1, 2, 0, 0, 0, 0, 0, 5, 0x20, 0, 0, 0, 0x20, 2, 0, 0
static const uint8_t sd_sys[] = {
    1, 0, 4, 0x80, 0x48, 0, 0, 0, 0x58, 0, 0, 0, 0, 0, 0, 0, 0x14, 0, 0, 0,
    2, 0, 0x34, 0, 2, 0, 0, 0,
    0, 0, 0x14, 0, 0x89, 0, 0x12, 0, 1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0,
    0, 0, 0x18, 0, 0x89, 0, 0x12, 0, SID_ADMIN, SID_ADMIN, SID_ADMIN
}, sd_root[] = {
    1, 0, 4, 0x80, 0x30, 0, 0, 0, 0x40, 0, 0, 0, 0, 0, 0, 0, 0x14, 0, 0, 0,
    2, 0, 0x1C, 0, 1, 0, 0, 0,
    0, 3, 0x14, 0, 0xFF, 1, 0x1F, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    SID_ADMIN, SID_ADMIN
};

/* --- Attribute, der Reihe nach in rec --- */

static void a_end(uint8_t *a, uint32_t len)
{
    len = (len + 7) & ~7U;
    wr32(a + 4, len);
    wr16(a + 14, rec[40]);
    wr16(rec + 40, rec[40] + 1U);
    at = a + len;
}

static uint8_t *res(uint32_t type, const void *v, uint32_t n)
{
    uint8_t *a = at;
    wr32(a, type);
    wr16(a + 10, 24);
    wr32(a + 16, n);
    wr16(a + 20, 24);
    if (v)
        memcpy(a + 24, v, n);
    a_end(a, 24 + n);
    return a + 24;
}

static uint32_t pack(uint8_t *d, uint32_t n, uint32_t lcn, uint32_t base, int hole)
{
    uint32_t l = 1, k = 0, i;
    int64_t x = (int64_t)lcn - base;
    while (l < 5 && (uint64_t)n >> (8 * l - 1))
        l++;
    if (!hole)
        for (k = 1; x < -((int64_t)1 << (8 * k - 1)) || x >= (int64_t)1 << (8 * k - 1); k++)
            ;
    *d++ = (uint8_t)(k << 4 | l);
    for (i = 0; i < l; i++)
        *d++ = i < 4 ? (uint8_t)(n >> (8 * i)) : 0;
    for (i = 0; i < k; i++)
        *d++ = (uint8_t)(x >> (8 * i));
    return 1 + l + k;
}

/* Attribut mit n Clustern; name: UTF-16 aus nn Zeichen. -> Stelle fuer die Stuecke */
static uint8_t *runs(uint32_t type, const char *name, uint32_t nn, uint32_t n, uint64_t size,
                     uint64_t init)
{
    uint8_t *a = at;
    uint32_t i, o = (64 + 2 * nn + 7) & ~7U;
    wr32(a, type);
    a[8] = 1;
    a[9] = (uint8_t)nn;
    wr16(a + 10, 64);
    wr64(a + 24, (uint64_t)n - 1);
    wr16(a + 32, o);
    wr64(a + 40, (uint64_t)n << (9 + csh));
    wr64(a + 48, size);
    wr64(a + 56, init);
    for (i = 0; i < nn; i++)
        a[64 + 2 * i] = (uint8_t)name[i];
    return a + o;
}

static void run1(uint32_t type, const char *name, uint32_t nn, uint32_t lcn, uint32_t n,
                 uint32_t size)
{
    uint8_t *a = at, *p = runs(type, name, nn, n, size, size);
    a_end(a, (uint32_t)(p - a) + pack(p, n, lcn, 0, 0) + 1);
}

static void index_root(void)
{
    uint8_t *a = at, *p = a + 32;
    wr32(a, 0x90);
    a[9] = 4;
    wr16(a + 10, 24);
    wr32(a + 16, 56);
    wr16(a + 20, 32);
    memcpy(a + 24, "$\0I\0003\0000\0", 8);
    wr32(p, 0x30);
    wr32(p + 4, 1);
    wr32(p + 8, isize);
    p[12] = (uint8_t)(512UL << csh <= isize ? isize >> 9 >> csh : isize >> 9);
    wr32(p + 16, 16);
    wr32(p + 20, 40);
    wr32(p + 24, 40);
    p[28] = 1;
    wr16(p + 40, 24);
    p[44] = 3;                          /* nur das Ende, darunter der Block */
    a_end(a, 32 + 56);
}

/* --- Saetze --- */

/* Pruefnummern nach vorn (wie store in ntfsw.h) */
static void seal(uint8_t *b, uint32_t n)
{
    uint32_t i, o = *(uint16_t *)(b + 4);
    wr16(b + o, 1);
    for (i = 1; i <= n >> 9; i++) {
        uint8_t *e = b + 512 * i - 2;
        memcpy(b + o + 2 * i, e, 2);
        wr16(e, 1);
    }
}

/* --- Dateien --- */

/* Die Verwaltung; die Reihenfolge im Stammverzeichnis steht in order */
static const char *const names[11] = { "$MFT", "$MFTMirr", "$LogFile", "$Volume", "$AttrDef", ".",
                                       "$Bitmap", "$Boot", "$BadClus", "$Quota", "$UpCase" };
static struct { uint32_t lcn, n; uint64_t size; } file[11];
enum { MFT, MIRR, LOG, VOLUME, ADEFS, ROOT, BITMAP, BOOT, BAD, QUOTA, UPCASE };
static const uint8_t order[] = { ADEFS, BAD, BITMAP, BOOT, LOG, MFT, MIRR, QUOTA, UPCASE, VOLUME, ROOT };

/* Inhalt von $FILE_NAME fuer Satz no nach p, Laenge */
static uint32_t name(uint8_t *p, uint32_t no)
{
    const char *s = names[no];
    uint32_t n, i;
    wr32(p, ROOT);
    wr16(p + 6, ROOT);
    for (i = 8; i < 40; i += 8)
        wr64(p + i, now);
    n = file[no].n + (no == BOOT);
    wr64(p + 40, (uint64_t)n << (9 + csh));
    wr64(p + 48, no == BOOT ? (uint64_t)n << (9 + csh) : file[no].size);
    wr32(p + 56, SYSF | (no == ROOT ? 0x10000000UL : 0));
    for (n = 0; s[n]; n++)
        p[66 + 2 * n] = (uint8_t)s[n];
    p[64] = (uint8_t)n;
    p[65] = 3;                          /* gilt auch als DOS-Name */
    return 66 + 2 * n;
}

static int put(uint32_t lcn, uint32_t sec, uint32_t n, const void *b)
{
    return fmt_write((lcn << csh) + sec, n, b);
}

/* n Cluster ab lcn: size Byte, die fill in Haeppchen nach fmt_buf legt */
static int stream(uint32_t no, void (*fill)(uint32_t from, uint32_t n))
{
    uint32_t end = file[no].n << csh, s, n;
    for (s = 0; s < end; s += n) {
        n = end - s < FMT_BUF ? end - s : FMT_BUF;
        fill(s << 9, n << 9);
        if (put(file[no].lcn, s, n, fmt_buf))
            return -1;
    }
    return 0;
}

static void f_log(uint32_t from, uint32_t n)
{
    (void)from;
    memset(fmt_buf, 0xFF, n);           /* leer: Windows legt es neu an */
}

static void f_adef(uint32_t from, uint32_t n)
{
    uint32_t i, k;
    memset(fmt_buf, 0, n);
    for (i = 0; !from && i < sizeof defs / sizeof *defs; i++) {
        uint8_t *p = fmt_buf + 160 * i;
        for (k = 0; defs[i].name[k]; k++)
            p[2 * k] = (uint8_t)defs[i].name[k];
        wr32(p + 128, defs[i].type);
        wr32(p + 140, defs[i].flags);
        wr32(p + 144, defs[i].min);
        wr64(p + 152, defs[i].max == ~0U ? ~0ULL : defs[i].max);
    }
}

static void f_upcase(uint32_t from, uint32_t n)
{
    uint32_t i, k, c;
    for (i = 0; i < n / 2; i++)
        wr16(fmt_buf + 2 * i, from / 2 + i);
    for (i = 0; i < sizeof ups / sizeof *ups; i++)
        for (k = 0; k < ups[i].n; k++) {
            c = ups[i].from + k * ups[i].step;
            if (c - from / 2 < n / 2)
                wr16(fmt_buf + 2 * (c - from / 2), c + (uint32_t)ups[i].d);
        }
}

static void bits(uint32_t from, uint32_t lcn, uint32_t n)
{
    uint32_t i;
    for (i = lcn < from ? from : lcn; i - from < FMT_BUF * 4096UL && i - lcn < n; i++)
        fmt_buf[(i - from) >> 3] |= (uint8_t)(1 << (i & 7));
}

static void f_bitmap(uint32_t from, uint32_t n)
{
    uint32_t i, first = from << 3;
    memset(fmt_buf, 0, n);
    for (i = 0; i < 11; i++)
        bits(first, file[i].lcn, file[i].n);
    bits(first, mbit, 1);
    bits(first, mid, 1);
    for (i = 0; i < nbad; i++)
        bits(first, lbad[i], 1);
    /* was hinter dem Ende noch in die Bitmap passt, gilt als belegt */
    bits(first, nclus, (uint32_t)(((file[BITMAP].size + 511) & ~511ULL) * 8 - nclus));
}

/* Lage der Teile; 0 oder warum es nicht geht */
const char *ntfs_plan(struct fmt *f)
{
    uint32_t mb = f->sectors >> 11, at = 0, n, i, log;
    static const uint8_t seq[] = { LOG, ADEFS, UPCASE, ROOT, BITMAP };

    if (f->floppy)
        return "NTFS geht nicht auf Disketten.\n";
    if (f->sectors < 6000)
        return "NTFS braucht mindestens 3 MB.\n";
    /* Ab 2 GB wie NT 4 KB: weniger Verwaltung, und Seiten passen genau */
    if (!f->spc)
        f->spc = mb < 512 && !f->ss ? 1 : mb < 2048 && f->ss < 2 ? 2 : 8;
    for (csh = 0; 1UL << csh < f->spc; csh++)
        ;
    /* NT 3.51 kennt nur Saetze, in die mindestens ein Cluster passt, sonst heisst das
     * Laufwerk dort RAW; es legt sie selbst so gross wie den Cluster an */
    rsize = csh > 1 && csh <= 3 ? 512UL << csh : 1024;
    isize = csh == 3 ? 4096 : 2048;
    f->nclus = nclus = (f->sectors - (1UL << f->ss)) >> csh;
    log = f->sectors >> 6 & ~127UL;            /* in Sektoren, 256 KB bis 4 MB */
    log = log < 512 ? 512 : log > 8192 ? 8192 : log;

    file[BOOT].size = 8192;
    file[MFT].size = NREC * rsize;
    file[MIRR].size = 4 * rsize > 512UL << csh ? 4 * rsize : 512UL << csh;
    file[LOG].size = log << 9;
    file[ADEFS].size = ADEF;
    file[UPCASE].size = 131072;
    file[ROOT].size = isize;
    file[BITMAP].size = ((uint64_t)nclus + 63) >> 6 << 3;
    file[BAD].size = file[VOLUME].size = file[QUOTA].size = 0;
    for (i = 0, f->data = 2; i < 11; i++)
        f->data += file[i].n = clus((uint32_t)file[i].size);
    file[BOOT].lcn = 0;
    file[MFT].lcn = at = file[BOOT].n;
    mbit = at += file[MFT].n;
    at += 1 + (nclus >> 3);
    for (i = 0; i < sizeof seq; i++) {
        n = seq[i];
        file[n].lcn = at;
        at += file[n].n;
    }
    mid = nclus >> 1;
    if (mid < at)
        return "Das Laufwerk ist zu klein.\n";
    file[MIRR].lcn = mid + 1;
    if (file[MIRR].lcn + file[MIRR].n + 64 > nclus)
        return "Das Laufwerk ist zu klein.\n";
    return 0;
}

/* Lesen, was nicht geht, kommt nach $BadClus */
static const char *surface(struct fmt *f)
{
    uint32_t end = f->sectors, s, n, i, c, pct = 0, teil = end / 100 + 1;
    for (s = 0; s < end; s += n) {
        n = end - s < FMT_BUF ? end - s : FMT_BUF;
        for (i = fmt_read(s, n, fmt_buf) ? 0 : n; i < n; i++) {
            c = (s + i) >> csh;
            if ((nbad && lbad[nbad - 1] == c) || !fmt_read(s + i, 1, fmt_buf))
                continue;
            for (uint32_t k = 0; k < 11; k++)
                if (c - file[k].lcn < file[k].n)
                    nbad = NBAD;
            if (nbad == NBAD || c == mbit || c == mid || c >= nclus)
                return "Fehlerhafte Sektoren an wichtiger Stelle oder zu viele,\n"
                       "das Laufwerk ist f\x81r NTFS nicht verwendbar.\n";
            lbad[nbad++] = c;
        }
        if ((s + n) / teil != pct)
            fmt_progress(pct = (s + n) / teil);
    }
    f->bad = nbad;
    fmt_progress(100);
    return 0;
}

/* Satz no in rec aufbauen */
static void record(const struct fmt *f, uint32_t no)
{
    static const uint8_t vinfo[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 2 };
    uint8_t v[72], *p, *a;
    uint32_t i, n, base;

    memset(rec, 0, rsize);
    memcpy(rec, "FILE", 4);
    wr16(rec + 4, 42);
    wr16(rec + 6, rsize / 512 + 1);
    wr16(rec + 16, no < 16 ? no + !no : 0);
    wr16(rec + 18, no < 11);
    at = rec + ((42 + 2 * (rsize / 512 + 1) + 7) & ~7U);
    wr16(rec + 20, (uint32_t)(at - rec));
    wr16(rec + 22, no < 16 ? no == ROOT ? 3 : 1 : 0);
    wr32(rec + 28, rsize);
    if (no < 16) {
        memset(v, 0, sizeof v);
        for (i = 0; i < 32; i += 8)
            wr64(v + i, now);
        wr32(v + 32, SYSF);
        res(0x10, v, 48);
        if (no < 11) {
            p = res(0x30, 0, name(work, no));
            p[-2] = 1;                  /* steht in einem Verzeichnis */
            name(p, no);
        }
        res(0x50, no == ROOT ? sd_root : sd_sys, no == ROOT ? sizeof sd_root : sizeof sd_sys);
        if (no == VOLUME) {
            for (n = 0; f->label[n]; n++)
                wr16(v + 2 * n, cp437_uni((uint8_t)f->label[n]));
            if (n)
                res(0x60, v, 2 * n);
            res(0x70, vinfo, 12);
        }
        if (no == ROOT) {
            index_root();
            run1(0xA0, "$I30", 4, file[no].lcn, file[no].n, isize);
            a = res(0xB0, "\1\0\0\0\0\0\0", 8);
            /* sein Name kommt vor den Inhalt */
            memmove(a + 8, a, 8);
            a -= 24;
            a[9] = 4;
            wr16(a + 20, 32);
            wr32(a + 4, 40);
            memcpy(a + 24, "$\0I\0003\0000\0", 8);
            at += 8;
        } else if (no == BOOT) {
            a = at;
            n = file[no].n;
            p = runs(0x80, "", 0, n + 1, (uint64_t)(n + 1) << (9 + csh), (uint64_t)(n + 1) << (9 + csh));
            p += pack(p, n, 0, 0, 0);
            p += pack(p, 1, mid, 0, 0);
            a_end(a, (uint32_t)(p - a) + 1);
        } else if (file[no < 11 ? no : VOLUME].n)
            run1(0x80, "", 0, file[no].lcn, file[no].n, (uint32_t)file[no].size);
        else
            res(0x80, 0, 0);
        if (no == MFT)
            run1(0xB0, "", 0, mbit, 1, NREC / 8);
        if (no == BAD) {                /* so lang wie das Laufwerk, belegt sind nur sie */
            a = at;
            p = runs(0x80, "$Bad", 4, nclus, (uint64_t)nclus << (9 + csh), 0);
            for (i = n = base = 0; i < nbad; i++) {
                if (lbad[i] > n)
                    p += pack(p, lbad[i] - n, 0, 0, 1);
                p += pack(p, 1, lbad[i], base, 0);
                base = lbad[i];
                n = base + 1;
            }
            p += pack(p, nclus - n, 0, 0, 1);
            a_end(a, (uint32_t)(p - a) + 1);
        }
    }
    wr32(at, ~0U);
    wr32(rec + 24, (uint32_t)(at - rec) + 8);
}

/* Das Stammverzeichnis: ein Block mit allen Namen */
static void directory(void)
{
    uint32_t i, n, o = 24 + ((16 + 2 * (isize / 512 + 1) + 7) & ~7U);
    uint8_t *b = work, *e;
    memset(b, 0, isize);
    memcpy(b, "INDX", 4);
    wr16(b + 4, 40);
    wr16(b + 6, isize / 512 + 1);
    wr32(b + 24, o - 24);
    e = b + o;
    for (i = 0; i < sizeof order; i++) {
        n = name(e + 16, order[i]);
        wr32(e, order[i]);
        wr16(e + 6, order[i] + !order[i]);
        wr16(e + 8, (16 + n + 7) & ~7U);
        wr16(e + 10, n);
        e += (16 + n + 7) & ~7U;
    }
    wr16(e + 8, 16);
    e[12] = 2;
    wr32(b + 28, (uint32_t)(e + 16 - b) - 24);
    wr32(b + 32, isize - 24);
    seal(b, isize);
}

/* Programm im Bootsektor, bis SYS ein System uebertraegt, wie mkfat.c */
static void boot_sector(const struct fmt *f)
{
    uint8_t *b = rec;
    memset(b, 0, 512);
    b[0] = 0xEB;                        /* jmp 5Ah */
    b[1] = 0x58;
    b[2] = 0x90;
    memcpy(b + 3, "NTFS    ", 8);
    wr16(b + 11, 512UL << f->ss);       /* Clusternummern gelten ohnehin */
    b[13] = (uint8_t)(f->spc >> f->ss);
    b[21] = 0xF8;
    wr16(b + 24, f->spt);
    wr16(b + 26, f->heads);
    wr32(b + 28, f->hidden >> f->ss);
    b[36] = b[38] = 0x80;
    wr32(b + 40, (f->sectors >> f->ss) - 1);
    wr32(b + 48, file[MFT].lcn);
    wr32(b + 56, file[MIRR].lcn);
    b[64] = (uint8_t)(512UL << csh > rsize ? 256 - 10 : rsize / 512 >> csh);
    b[68] = (uint8_t)(isize / 512 >> csh);
    wr32(b + 72, f->serial);
    wr32(b + 76, f->serial * 0x9E3779B1UL ^ f->stamp);
    fmt_nosys(b);
}

/* Sekunden seit 1970 aus FAT-Datum << 16 | Zeit, als Weltzeit genommen */
static uint32_t seconds(uint32_t s)
{
    static const uint16_t ab[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    uint32_t y = (s >> 25) + 10, m = (s >> 21 & 15) - 1, d;
    if (m > 11)
        return 0;
    d = y * 365 + (y + 1) / 4 + ab[m] + ((y & 3) == 2 && m > 1) + (s >> 16 & 31) - 1;
    return d * 86400 + (s >> 11 & 31) * 3600 + (s >> 5 & 63) * 60 + (s & 31) * 2;
}

/* 0 oder Meldung; nach ntfs_plan */
const char *fmt_ntfs(struct fmt *f)
{
    static const char wr[] = "Schreibfehler bei der Verwaltung, das Laufwerk ist nicht verwendbar.\n";
    const char *e;
    uint32_t i, n;

    nbad = 0;
    now = (uint64_t)seconds(f->stamp) * 10000000UL + 116444736000000000ULL;
    memset(fmt_buf, 0, 16 * 512);
    if (fmt_write(0, 16, fmt_buf) || fmt_write(f->sectors - (1UL << f->ss), 1, fmt_buf) || fmt_sync())
        return wr;
    e = f->quick ? 0 : surface(f);
    if (e)
        return e;
    if (stream(LOG, f_log) || stream(ADEFS, f_adef) || stream(UPCASE, f_upcase) ||
        stream(BITMAP, f_bitmap))
        return wr;
    directory();
    if (put(file[ROOT].lcn, 0, isize / 512, work))
        return wr;
    memset(work, 0, 512UL << csh);
    work[0] = work[1] = 0xFF;           /* Saetze 0 bis 15 */
    if (put(mbit, 0, 1UL << csh, work))
        return wr;
    for (i = 0, n = rsize / 512; i < NREC; i++) {
        record(f, i);
        seal(rec, rsize);
        if (put(file[MFT].lcn, i * n, n, rec) || (i < 4 && put(file[MIRR].lcn, i * n, n, rec)))
            return wr;
    }
    boot_sector(f);
    if (fmt_write(f->sectors - (1UL << f->ss), 1, rec) || put(mid, 0, 1, rec) || fmt_sync() || fmt_write(0, 1, rec) || fmt_sync())
        return wr;
    return 0;
}

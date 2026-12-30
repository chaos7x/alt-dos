/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - FAT anlegen, Aufbau wie FORMAT der 6.x (apps/ufat_fmt.c,
 * apps/ufat32_fmt.c): Clustergroessen wie MS-DOS 6 und Windows 98.
 *
 * Der alte Bootsektor geht zuerst, der neue kommt zuletzt. Wer mittendrin
 * abbricht, hat ein unformatiertes Laufwerk, nie ein halbes. */
#include "mkfat.h"

static uint8_t sec[512];

static void wr16(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}
static void wr32(uint8_t *p, uint32_t n)
{
    wr16(p, n);
    wr16(p + 2, n >> 16);
}

/* Disketten: danach gehen auch Systeme, die den BPB nicht lesen */
static const struct {
    uint16_t sectors;
    uint8_t spc, root, media;           /* root: Sektoren */
} disks[] = {
    { 720, 2, 7, 0xFD }, { 1440, 2, 7, 0xF9 }, { 2400, 1, 14, 0xF9 },
    { 2880, 1, 14, 0xF0 }, { 5760, 2, 15, 0xF0 },
};

/* Lage der Teile fuer f->bits und f->spc; 0 = passt nicht */
static int layout(struct fmt *f)
{
    uint32_t n, need, meta;
    unsigned sh = (unsigned)__builtin_ctzl(f->spc);
    uint32_t up = (1UL << f->ss) - 1;           /* Teile fangen mit einem Sektor der Platte an */
    f->res = (f->bits == 32 ? 32UL : 1UL) << f->ss;
    if (!f->floppy)
        f->root_n = f->bits == 32 ? 0 : 32;     /* 512 Eintraege */
    for (f->per = up + 1;; f->per = need) {
        meta = f->res + f->root_n + 2 * f->per;
        if (meta >= f->sectors)
            return 0;
        n = ((f->sectors - meta) >> sh) + 2;    /* Eintraege der FAT */
        need = f->bits == 32 ? (n + 127) >> 7 : f->bits == 16 ? (n + 255) >> 8 :
               ((n * 3 + 1) / 2 + 511) >> 9;
        need = (need + up) & ~up;
        if (need <= f->per)
            break;
    }
    /* FAT32: Cluster beginnen auf der Platte an einer 4-KB-Grenze */
    if (f->bits == 32 || f->mod) {      /* mit f->ss passt es schon */
        need = f->mod ? (f->phase - meta) & (f->mod - 1U) : -(f->hidden + meta) & 7;
        f->res += need;
        meta += need;
        if (meta >= f->sectors)
            return 0;
    }
    f->data = meta;
    f->nclus = (f->sectors - meta) >> sh;
    return f->nclus != 0;
}

static int plan(struct fmt *f)
{
    uint32_t mb = f->sectors >> 11;
    if (f->want) {                      /* CONVERT */
        f->spc = f->want;
        return layout(f) && (f->bits == 32 ? f->nclus >= 65525 && f->nclus <= 0x0FFFFFF4 :
                             f->bits == 16 ? f->nclus >= 4085 && f->nclus < 65525 : f->nclus < 4085);
    }
    if (f->bits == 32) {
        f->spc = mb < 260 && !f->ss ? 1 : mb <= 8192 ? 8 : mb <= 16384 ? 16 :
                 mb <= 32768 ? 32 : 64;
        while (layout(f) && f->nclus < 65525 && f->spc > 1UL << f->ss)
            f->spc >>= 1;
        return f->nclus >= 65525 && f->nclus <= 0x0FFFFFF4;
    }
    if (f->bits == 16) {
        f->spc = mb <= 128 && f->ss < 3 ? 4 : mb <= 256 ? 8 : mb <= 512 ? 16 :
                 mb <= 1024 ? 32 : 64;
        while (layout(f) && f->nclus < 4085 && f->spc > 1UL << f->ss)
            f->spc >>= 1;
        /* genau 2 GB sind ein paar Cluster zu viel: die bleiben ungenutzt */
        if (f->nclus > 65524 && f->nclus < 65524 + 32) {
            f->nclus = 65524;
            f->sectors = f->data + f->nclus * f->spc;
        }
        return f->nclus >= 4085 && f->nclus < 65525;
    }
    for (f->spc = 1UL << f->ss; f->spc <= 64; f->spc <<= 1)
        if (!layout(f))
            return 0;
        else if (f->nclus < 4085)
            return 1;
    return 0;
}

const char *fmt_plan(struct fmt *f)
{
    unsigned want = f->bits;
    f->nclus = 0;
    f->media = 0xF8;
    if (f->floppy) {
        unsigned i;
        for (i = 0; i < sizeof disks / sizeof *disks; i++)
            if (disks[i].sectors == f->sectors && (!want || want == 12)) {
                f->bits = 12;
                f->spc = disks[i].spc;
                f->root_n = disks[i].root;
                f->media = disks[i].media;
                layout(f);
                return 0;
            }
        return "Auf Disketten geht nur FAT12.\n";
    }
    if (!want) {
        f->bits = 16;                   /* bis 2 GB */
        if (plan(f))
            return 0;
        f->bits = f->sectors > 1UL << 20 ? 32 : 12;
    }
    if (plan(f))
        return 0;
    return f->bits == 32 ? f->ss ? "FAT32 braucht auf dieser Platte mindestens etwa 260 MB.\n" :
               "FAT32 braucht mindestens etwa 33 MB.\n" :
           f->bits == 16 ? f->sectors > 1UL << 20 ?
               "FAT16 geht nur bis 2 GB, dar\x81" "ber FAT32 (/FS:FAT32).\n" :
               "FAT16 braucht mindestens etwa 2 MB.\n" :
           f->sectors > 1UL << 16 ? "FAT12 geht nur bis etwa 128 MB.\n" :
               "Das Laufwerk ist zu klein.\n";
}

/* Eintrag c in beiden FATs auf "fehlerhaft" */
static int mark_bad(const struct fmt *f, uint32_t c)
{
    uint32_t off = f->bits == 12 ? c + (c >> 1) : c * (f->bits / 8U), k, i;
    uint32_t len = f->bits == 32 ? 4 : 2, v = 0x0FFFFFF7;
    uint32_t mask = f->bits == 12 ? 0xFFF : f->bits == 16 ? 0xFFFF : 0x0FFFFFFF;
    v &= mask;
    if (f->bits == 12 && c & 1) {
        v <<= 4;
        mask <<= 4;
    }
    for (k = 0; k < 2; k++)
        for (i = 0; i < len; i++) {     /* kann ueber den Sektor gehen */
            uint32_t s = f->res + k * f->per + ((off + i) >> 9);
            uint8_t *p = sec + ((off + i) & 511);
            if (fmt_read(s, 1, sec))
                return -1;
            *p = (uint8_t)((*p & ~(mask >> i * 8)) | (v >> i * 8));
            if (fmt_write(s, 1, sec))
                return -1;
        }
    return 0;
}

/* Alle Cluster lesen, was nicht geht, sperren */
static int surface(struct fmt *f)
{
    uint32_t end = f->data + f->nclus * f->spc, at, n, i, last = 0;
    uint32_t teil = (end - f->data) / 100 + 1, pct = 0;

    for (at = f->data; at < end; at += n) {
        n = end - at < FMT_BUF ? end - at : FMT_BUF;
        if (fmt_read(at, n, fmt_buf))
            for (i = 0; i < n; i++) {
                uint32_t c = (at + i - f->data) / f->spc + 2;
                if (c == last || !fmt_read(at + i, 1, fmt_buf))
                    continue;
                last = c;
                if (f->bits == 32 && c == 2)
                    return -1;          /* dort liegt das Stammverzeichnis */
                if (mark_bad(f, c))
                    return -1;
                f->bad++;
            }
        if ((at + n - f->data) / teil != pct)
            fmt_progress(pct = (at + n - f->data) / teil);
    }
    fmt_progress(100);
    return 0;
}

/* Programm im Bootsektor, bis SYS ein System uebertraegt: Text bei 1C0h, auf
 * eine Taste warten, INT 19h. Liegt hinter jedem BPB, ab 5Ah. */
static const uint8_t code[] = {
    0xFA, 0x31, 0xC0, 0x8E, 0xD8, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0xFB, 0xFC,
                                        /* cli; ds = ss = 0; sp; sti; cld */
    0xBE, 0xC0, 0x7D,                   /* mov si, 7DC0h */
    0xAC, 0x08, 0xC0, 0x74, 0x09,       /* lodsb; or al, al; jz +9 */
    0xB4, 0x0E, 0xBB, 0x07, 0x00, 0xCD, 0x10,   /* int 10h, AH = 0Eh */
    0xEB, 0xF2,                         /* jmp lodsb */
    0x31, 0xC0, 0xCD, 0x16, 0xCD, 0x19  /* Taste, int 19h */
};
static const char text[] = "\r\nKein Systemdatentr\x84ger - Taste dr\x81" "cken\r\n";

void fmt_nosys(uint8_t *b)
{
    memcpy(b + 0x5A, code, sizeof code);
    memcpy(b + 0x1C0, text, sizeof text);
    b[510] = 0x55;
    b[511] = 0xAA;
}

static void name(uint8_t *d, const char *s)
{
    unsigned i;
    memset(d, ' ', 11);
    for (i = 0; i < 11 && s[i]; i++)
        d[i] = (uint8_t)s[i];
}

static void boot_sector(const struct fmt *f)
{
    unsigned ss = f->ss;                /* Zahlen im BPB: Sektoren der Platte */
    uint8_t *b = sec, *x = b + (f->bits == 32 ? 64 : 36);
    memset(b, 0, 512);
    b[0] = 0xEB;                        /* jmp 5Ah */
    b[1] = 0x58;
    b[2] = 0x90;
    memcpy(b + 3, "MSDOS5.0", 8);       /* manche pruefen darauf */
    wr16(b + 11, 512UL << ss);
    b[13] = (uint8_t)(f->spc >> ss);
    wr16(b + 14, f->res >> ss);
    b[16] = 2;
    wr16(b + 17, f->root_n * 16);
    if (f->bits != 32 && f->sectors >> ss < 65536)
        wr16(b + 19, f->sectors >> ss);
    else
        wr32(b + 32, f->sectors >> ss);
    b[21] = f->media;
    wr16(b + 24, f->spt);
    wr16(b + 26, f->heads);
    wr32(b + 28, f->hidden >> ss);
    if (f->bits == 32) {
        wr32(b + 36, f->per >> ss);
        b[44] = 2;                      /* Stammverzeichnis */
        b[48] = 1;                      /* FSInfo */
        b[50] = 6;                      /* Kopie des Bootsektors */
    } else
        wr16(b + 22, f->per >> ss);
    x[0] = f->floppy ? 0 : 0x80;
    x[2] = 0x29;
    wr32(x + 3, f->serial);
    name(x + 7, *f->label ? f->label : "NO NAME");
    memcpy(x + 18, f->bits == 12 ? "FAT12   " : f->bits == 16 ? "FAT16   " :
                   "FAT32   ", 8);
    fmt_nosys(b);
}

const char *fmt_fat(struct fmt *f)
{
    static const char wr[] = "Schreibfehler am Anfang des Laufwerks, es ist nicht verwendbar.\n";
    uint32_t i, n, end = f->data + (f->bits == 32 ? f->spc : 0);

    f->bad = 0;
    memset(fmt_buf, 0, sizeof fmt_buf);
    if (fmt_write(0, 1, fmt_buf) || fmt_sync())
        return wr;
    for (i = 1; i < end; i += n) {      /* FATs und Stammverzeichnis */
        n = end - i < FMT_BUF ? end - i : FMT_BUF;
        if (fmt_write(i, n, fmt_buf))
            return wr;
    }
    memset(sec, 0, 512);                /* sauber abgemeldet */
    if (f->bits == 32) {
        wr32(sec, 0x0FFFFF00 | f->media);
        wr32(sec + 4, 0x0FFFFFFF);
        wr32(sec + 8, 0x0FFFFFFF);
    } else
        wr32(sec, (f->bits == 16 ? 0xFFFFFF00 : 0x00FFFF00) | f->media);
    if (fmt_write(f->res, 1, sec) || fmt_write(f->res + f->per, 1, sec))
        return wr;
    if (!f->quick && surface(f))
        return wr;
    if (*f->label) {
        memset(sec, 0, 512);
        name(sec, f->label);
        if (sec[0] == 0xE5)
            sec[0] = 5;
        sec[11] = 8;
        wr32(sec + 22, f->stamp);       /* Zeit, Datum */
        if (fmt_write(f->data - f->root_n, 1, sec))
            return wr;
    }
    if (f->bits == 32) {
        memset(sec, 0, 512);
        wr32(sec, 0x41615252);
        wr32(sec + 484, 0x61417272);
        wr32(sec + 488, f->nclus - 1 - f->bad);
        wr32(sec + 492, 3);
        wr32(sec + 508, 0xAA550000);
        if (fmt_write(1UL << f->ss, 1, sec) || fmt_write(7UL << f->ss, 1, sec))
            return wr;
    }
    boot_sector(f);
    if ((f->bits == 32 && fmt_write(6UL << f->ss, 1, sec)) || fmt_sync() ||
        fmt_write(0, 1, sec) || fmt_sync())
        return wr;
    return 0;
}

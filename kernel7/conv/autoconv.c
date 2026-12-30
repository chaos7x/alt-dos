/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - AUTOCONV.EXE: Laufwerke umwandeln (conv.c), Huelle in Ring 3
 *
 *   AUTOCONV X: /FS:Art [/NOEA] [/V] [Y: ...]
 *
 * CONVERT.EXE startet es fuer ein Laufwerk, das gerade niemand benutzt. Ohne Argumente kommt
 * es vom Kernel, beim Start und vor allem anderen, wenn C:\AUTOCONV.LST wartet (je Zeile
 * dasselbe, von CONVERT); der Kernel laedt es dazu ganz in den Speicher, damit auch C: frei
 * ist. Danach startet der Rechner neu. Nur native API. Ende mit cv_main. */
#include "nk.h"
#include "cvt.h"
#include "../../include/gpt.h"
#include "../../apps/gptlib.h"

extern void *memcpy(void *d, const void *s, __SIZE_TYPE__ n);
extern void *memset(void *d, int c, __SIZE_TYPE__ n);
extern char __data_lo[], __data_hi[], __bss_lo[], __bss_hi[];

/* Was io_run ueberlebt: eigener Speicher, den Zeiger rettet reset */
#define NMEM 400
struct hull {
    int32_t  hd;                        /* das Laufwerk, gesperrt */
    uint32_t disk;                      /* Platte, ~0 = keine Partition */
    uint32_t disk_sec;
    uint32_t heads, spt;
    void    *keep;                      /* Kopie von .data vor dem ersten Lauf */
    uint32_t nmem;
    void    *mem[NMEM];
};
static struct hull *H;

void io_out(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    nk_write(1, s, n);
}
void *io_mem(uint32_t n)
{
    int32_t a = nk3(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W);
    return a < 0 && a > -100 ? 0 : (void *)a;
}
void *chk_mem(uint32_t n)
{
    uint32_t i;
    void *p;
    for (i = 0; i < H->nmem && H->mem[i]; i++)
        ;
    if (i == NMEM || (p = io_mem(n)) == 0)
        return 0;
    H->mem[i] = p;
    if (i == H->nmem)
        H->nmem++;
    return p;
}
void chk_free(void *p)
{
    uint32_t i;
    for (i = 0; p && i < H->nmem; i++)
        if (H->mem[i] == p) {
            nk2(NK_MEM_FREE, p, 0);
            H->mem[i] = 0;
            return;
        }
}
int io_read(uint32_t sec, uint32_t n, void *b)
{
    return nk5(NK_READ, NK_U(H->hd), NK_U(b), n * 512, sec << 9, sec >> 23) != (int32_t)(n * 512);
}
int io_write(uint32_t sec, uint32_t n, const void *b)
{
    return nk5(NK_WRITE, NK_U(H->hd), NK_U(b), n * 512, sec << 9, sec >> 23) != (int32_t)(n * 512);
}
int io_sync(void) { return nk1(NK_SYNC, -1) < 0; }

/* Alle Variablen zurueck auf den Stand nach dem Laden, wie AUTOCHK vor dem naechsten Laufwerk */
static __attribute__((noinline)) void reset(void)
{
    struct hull *h = H;
    struct cv *c = cv_state;
    memcpy(__data_lo, h->keep, (uint32_t)(__data_hi - __data_lo));
    memset(__bss_lo, 0, (uint32_t)(__bss_hi - __bss_lo));
    asm volatile("" : : : "memory");
    H = h;
    cv_state = c;
}
int io_run(int (*fn)(void))
{
    int r;
    reset();
    r = fn();
    while (H->nmem)
        if (H->mem[--H->nmem])
            nk2(NK_MEM_FREE, H->mem[H->nmem], 0);
    reset();
    return r;
}

/* --- Partitionstabelle --- */

int dos_disk(uint32_t sec, uint32_t n, void *b, int write)
{
    static int32_t h;
    char t[2] = { '#', (char)('0' + H->disk) };
    if (!n) {                           /* auf oder zu */
        if (write) {
            h = nk3(NK_OPEN, t, 2, NKF_VOLUME | NKF_WRITE);
            return h < 0;
        }
        nk1(NK_CLOSE, h);
        return 0;
    }
    return nk5(write ? NK_WRITE : NK_READ, NK_U(h), NK_U(b), n * 512, sec << 9, sec >> 23) !=
           (int32_t)(n * 512);
}
uint32_t dos_disk_size(void) { return H->disk_sec; }

static void chs(uint8_t *p, uint32_t lba)
{
    uint32_t c;
    if (!H->heads || !H->spt || (p[0] == 0xFE && p[1] == 0xFF && p[2] == 0xFF))
        return;                         /* stand schon ausser Reichweite */
    c = lba / (H->heads * H->spt);
    if (c > 1023)
        return;
    p[0] = (uint8_t)(lba / H->spt % H->heads);
    p[1] = (uint8_t)((lba % H->spt + 1) | c >> 2 & 0xC0);
    p[2] = (uint8_t)c;
}

static int mbr(uint32_t start, uint32_t nstart, uint8_t type, uint8_t *b)
{
    uint32_t ebr = 0, first = 0, next, i, k, s, *w;
    for (k = 0; k < 64; k++) {
        if (dos_disk(ebr, 1, b, 0) || b[510] != 0x55 || b[511] != 0xAA)
            return -1;
        for (i = 0, next = 0; i < 4; i++) {
            uint8_t *t = b + 446 + 16 * i;
            w = (uint32_t *)(void *)(t + 8);
            s = w[0];
            if (t[4] == 5 || t[4] == 0x0F || t[4] == 0x85)
                next = first + s;
            else if (t[4] && ebr + s == start) {
                t[4] = type;
                w[0] = nstart - ebr;
                w[1] -= nstart - start;
                if (nstart != start)
                    chs(t + 1, nstart);
                return dos_disk(ebr, 1, b, 1);
            }
        }
        if (!next)
            break;
        if (!first)
            first = next;
        ebr = next;
    }
    return -1;
}

int io_table(uint32_t start, uint32_t nstart, uint8_t type)
{
    static uint8_t b[512] __attribute__((aligned(4)));
    int r, i, gpt = 0;
    if (H->disk == ~0UL || !start)      /* Diskette, Stick ohne Partitionen */
        return 0;
    if (dos_disk(0, 0, 0, 1))
        return -1;
    r = dos_disk(0, 1, b, 0);
    for (i = 0; i < 4; i++)
        gpt |= b[446 + 16 * i + 4] == 0xEE;
    if (!r && !gpt)
        r = mbr(start, nstart, type, b);
    dos_disk(0, 0, 0, 0);
    if (!r && gpt)
        r = gpt_settype(H->disk + 1, start, nstart, type == 0x83 ? GT_LINUX : GT_DATA, b);
    return r;
}

/* --- Programm --- */

/* Sekunden seit 1970 -> FAT-Datum << 16 | Zeit (wie in chk/autochk.c) */
static uint32_t stamp(uint32_t t)
{
    static const uint16_t ab[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 999 };
    uint32_t d = t / 86400, s = t % 86400, y = 1970, m = 0, n, lang;
    for (;; y++, d -= n) {
        lang = !(y & 3) && y != 2100;
        n = 365 + lang;
        if (d < n)
            break;
    }
    if (y < 1980)
        return 0x210000;                /* 1.1.1980 */
    while (d >= ab[m + 1] + (m && lang ? 1U : 0))
        m++;
    d -= ab[m] + (m > 1 && lang ? 1U : 0);
    return ((y - 1980) << 9 | (m + 1) << 5 | (d + 1)) << 16 |
           s / 3600 << 11 | s / 60 % 60 << 5 | s % 60 / 2;
}

static int uefi(void)
{
    static struct nk_devinfo d;
    return !nk2(NK_DEV_NEXT, NKDV_BIOS - 1, &d) && d.name[0] == 'U' && d.name[1] == 'E' && d.name[2] == 'F';
}

static int convert(struct job *j)
{
    static const char efi[] = "X:/EFI/BOOT/BOOTX64.EFI";
    struct nk_volinfo v;                /* nicht static: io_run raeumt die weg */
    struct nk_sysinfo s;
    struct nk_diskinfo di;
    char n[sizeof efi];
    int32_t h;
    int r;

    memcpy(n, efi, sizeof efi);
    n[0] = j->drive;
    if (nk2(NK_VOLINFO, j->drive, &v) || v.flags & NKV_NOMEDIA) {
        io_out("Das Laufwerk gibt es nicht.\n");
        return 1;
    }
    if (v.flags & (NKV_CD | NKV_SERVED | NKV_FLOPPY)) {
        io_out("Nur Festplatten und Sticks lassen sich umwandeln.\n");
        return 1;
    }
    if (v.type == GT_EFI ||
        (j->kind != K_FAT && uefi() && (h = nk3(NK_OPEN, n, sizeof efi - 1, 0)) >= 0)) {
        if (v.type != GT_EFI)
            nk1(NK_CLOSE, h);
        io_out("Von diesem Laufwerk startet der Rechner mit UEFI, es mu\xE1 FAT bleiben.\n");
        return 1;
    }
    h = nk3(NK_OPEN, n, 2, NKF_VOLUME | NKF_WRITE);
    if (h < 0) {
        io_out(h == NK_E_DENIED ? "Der Datentr\x84ger ist schreibgesch\x81tzt.\n" :
               "Das Laufwerk kann nicht gesperrt werden, Dateien darauf sind offen.\n");
        return 1;
    }
    H->hd = h;
    H->disk = v.disk;
    H->heads = v.heads;
    H->spt = v.spt;
    H->disk_sec = nk2(NK_DISKINFO, v.disk, &di) ? 0 : di.sectors_hi ? ~0UL : di.sectors_lo;
    nk1(NK_SYSINFO, &s);
    j->sectors = v.sectors_lo;
    j->hidden = v.start_lo;
    j->heads = v.heads;
    j->spt = v.spt;
    j->time = s.time;
    j->stamp = stamp(s.time);
    j->free_kb = s.free_pages * 4;
    j->pages = s.free_pages / 3;
    j->pages = j->pages > 2048 ? 2048 : j->pages;
    if (v.start_hi || v.sectors_hi || !v.sectors_lo) {
        io_out("Das Laufwerk ist zu gro\xE1.\n");
        r = 1;
    } else
        r = cv_main(j);
    nk1(NK_CLOSE, h);
    if (!r && v.disk != ~0UL && v.start_lo) {   /* Art der Partition neu lesen */
        char t[2] = { '#', (char)('0' + v.disk) };
        h = nk3(NK_OPEN, t, 2, NKF_VOLUME | NKF_WRITE);
        if (h >= 0) {
            nk1(NK_DISKSCAN, h);
            nk1(NK_CLOSE, h);
        }
    }
    return r;
}

static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int word(const char **s, const char *w)
{
    const char *p = *s;
    while (*w)
        if (up(*p++) != *w++)
            return 0;
    if (*p > ' ')
        return 0;
    *s = p;
    return 1;
}

/* Die Liste ist danach weg, damit eine Umwandlung, die scheitert, nicht jeden Start aufhaelt */
static char *read_list(void)
{
    static const char name[] = "C:/AUTOCONV.LST";
    char *b = io_mem(4096);
    int32_t h = nk3(NK_OPEN, name, sizeof name - 1, 0), n;
    if (h < 0 || !b)
        return 0;
    n = nk5(NK_READ, NK_U(h), NK_U(b), 4095, 0, 0);
    nk1(NK_CLOSE, h);
    nk2(NK_REMOVE, name, sizeof name - 1);
    nk1(NK_SYNC, -1);
    return n > 0 ? b : 0;
}

void _start(const char *a)
{
    static const struct { char t[11]; uint8_t kind, bits; } fs[] = {
        { "/FS:FAT", K_FAT, 0 }, { "/FS:FAT12", K_FAT, 12 }, { "/FS:FAT16", K_FAT, 16 },
        { "/FS:FAT32", K_FAT, 32 }, { "/FS:NTFS", K_NTFS, 0 }, { "/FS:HPFS", K_HPFS, 0 },
        { "/FS:EXT2", K_EXT2, 0 }, { "/FS:EXT3", K_EXT3, 0 }, { "/FS:EXT4", K_EXT4, 0 },
    };
    struct job j;
    struct hull *h;
    uint32_t i, n = (uint32_t)(__data_hi - __data_lo);
    int r = 0, k, boot = !*a, done = 0, have;
    char t[] = "Umwandeln beim Start: Laufwerk X:\n";

    h = io_mem(sizeof *h);
    if (!h || (h->keep = io_mem(n + 1)) == 0)
        nk_exit(1);
    memcpy(h->keep, __data_lo, n);
    H = h;
    if (boot && (a = read_list()) == 0)
        nk_exit(1);
    for (;;) {
        while (*a && *a <= ' ')
            a++;
        if (!*a)
            break;
        memset(&j, 0, sizeof j);
        have = 0;
        if (up(*a) >= 'A' && up(*a) <= 'Z' && a[1] == ':') {
            j.drive = up(*a);
            a += 2;
        }
        for (;;) {
            while (*a && *a <= ' ')
                a++;
            if (word(&a, "/NOEA"))
                j.noea = 1;
            else if (word(&a, "/V"))
                j.verbose = 1;
            else {
                for (i = 0; i < sizeof fs / sizeof *fs && !word(&a, fs[i].t); i++)
                    ;
                if (i == sizeof fs / sizeof *fs)
                    break;
                j.kind = fs[i].kind;
                j.bits = fs[i].bits;
                have = 1;
            }
        }
        if (!j.drive || !have) {
            io_out("Ung\x81ltige Angabe.\n");
            r = 1;
            break;
        }
        t[31] = j.drive;
        if (boot)
            io_out(t);
        reset();
        k = convert(&j);
        done |= k != 1;
        r = k > r ? k : r;
        io_out(boot ? "\n" : "");
    }
    if (boot && done) {
        io_out("Der Rechner startet neu ...\n");
        nk_sleep(3000);
        nk1(NK_SHUTDOWN, NKD_REBOOT);
        nk_sleep(60000);
    }
    nk_exit(r);
}

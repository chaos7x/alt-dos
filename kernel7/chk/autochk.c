/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - AUTOCHK.EXE: Laufwerke beim Start pruefen und reparieren
 *
 * Der Kernel startet es nach der CONFIG.SYS und vor allem anderen, aber nur,
 * wenn ein Laufwerk nicht sauber abgemeldet wurde (dessen Buchstaben sind das
 * Argument) oder C:\AUTOCHK.LST wartet (von CHKDSK, je Zeile "X: /F" oder "X: /F /R"). Er laedt
 * es ganz in den Speicher, damit auch C: frei ist. Nur native API. */
#include "nk.h"
#include "chk.h"
#include "mini.h"

static int32_t hd;

void *memset(void *d, int c, __SIZE_TYPE__ n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}
void *memcpy(void *d, const void *s, __SIZE_TYPE__ n)
{
    char *p = d;
    const char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

/* --- fuer den Pruefkern --- */

int chk_read(uint32_t sec, uint32_t n, void *buf)
{
    return nk5(NK_READ, NK_U(hd), NK_U(buf), n * 512, sec << 9, sec >> 23) !=
           (int32_t)(n * 512);
}
int chk_write(uint32_t sec, uint32_t n, const void *buf)
{
    return nk5(NK_WRITE, NK_U(hd), NK_U(buf), n * 512, sec << 9, sec >> 23) !=
           (int32_t)(n * 512);
}
int  chk_sync(void) { return nk1(NK_SYNC, -1) < 0; }
void chk_out(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    nk_write(1, s, n);
}
void *chk_mem(uint32_t n)
{
    int32_t a = nk3(NK_MEM_ALLOC, 0, n, NKP_R | NKP_W);
    return a < 0 && a > -100 ? 0 : (void *)a;
}
void chk_free(void *p)
{
    if (p)
        nk2(NK_MEM_FREE, p, 0);
}
int chk_yes(void)                       /* niemand muss dabei sein */
{
    chk_out("J\n");
    return 1;
}

/* Sekunden seit 1970 -> FAT-Datum << 16 | Zeit */
static uint32_t stamp(uint32_t t)
{
    static const uint16_t ab[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273,
                                   304, 334, 999 };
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

/* Vorgemerkte Laufwerke; die Liste ist danach weg, damit eine Pruefung, die
 * scheitert, nicht jeden Start aufhaelt */
static uint32_t read_list(uint32_t *scan)
{
    static const char name[] = "C:/AUTOCHK.LST";
    static char b[512];
    uint32_t todo = 0;
    int32_t h = nk3(NK_OPEN, name, sizeof name - 1, 0), n, i, k;
    if (h < 0)
        return 0;
    n = nk5(NK_READ, NK_U(h), NK_U(b), sizeof b, 0, 0);
    nk1(NK_CLOSE, h);
    nk2(NK_REMOVE, name, sizeof name - 1);
    for (i = 0; i + 1 < n; i++)
        if (b[i + 1] == ':' && (!i || b[i - 1] == '\n') &&
            (b[i] | 32) >= 'a' && (b[i] | 32) <= 'z') {
            todo |= 1UL << ((b[i] | 32) - 'a');
            for (k = i + 2; k + 1 < n && b[k] != '\n'; k++)
                if (b[k] == '/' && (b[k + 1] | 32) == 'r')
                    *scan |= 1UL << ((b[i] | 32) - 'a');
        }
    return todo;
}

static int check(char drive, uint8_t scan, uint32_t now, uint32_t free_kb)
{
    char name[4] = { drive, ':', 0, 0 };
    struct nk_fileinfo i;
    struct chk c = { .drive = drive, .fix = 1, .scan = scan, .stamp = now, .free_kb = free_kb };
    int r;

    chk_out("Pr\x81" "fung beim Start: Laufwerk ");
    chk_out(name);
    chk_out("\n");
    hd = nk3(NK_OPEN, name, 2, NKF_VOLUME | NKF_WRITE);
    if (hd < 0) {
        chk_out(hd == NK_E_NOTFOUND ? "Das Laufwerk gibt es nicht.\n" :
                hd == NK_E_DENIED ? "Der Datentr\x84ger ist schreibgesch\x81tzt.\n" :
                "Das Laufwerk kann nicht gesperrt werden - keine Pr\x81" "fung.\n");
        return 3;
    }
    nk2(NK_FILEINFO, hd, &i);
    c.sectors = i.size_lo >> 9 | i.size_hi << 23;
    mini_start(&c, 0);
    r = chk_any(&c);
    mini_end();
    nk1(NK_CLOSE, hd);
    chk_out("\n");
    return r;
}

/* Die Pruefkerne rechnen mit frisch geladenen Variablen. Vor dem zweiten Laufwerk
 * deshalb alle zurueck auf den Anfang; was AUTOCHK selbst braucht, liegt auf dem
 * Stapel. keep: Kopie von .data oder 0 (dann erst anlegen) */
static __attribute__((noinline)) void *reset(void *keep)
{
    extern char __data_lo[], __data_hi[], __bss_lo[], __bss_hi[];
    uint32_t n = (uint32_t)(__data_hi - __data_lo);
    if (keep) {
        memcpy(__data_lo, keep, n);
        memset(__bss_lo, 0, (uint32_t)(__bss_hi - __bss_lo));
    } else if ((keep = chk_mem(n + 1)) != 0)
        memcpy(keep, __data_lo, n);
    return keep;
}

void _start(const char *args)
{
    struct nk_sysinfo s;
    uint32_t todo = 0, scan = 0, d;
    char t[] = "Laufwerk C: wurde nicht ordnungsgem\x84\xE1 abgemeldet.\n";
    int r = 0, k;
    void *keep = 0;

    for (; *args; args++) {
        todo |= 1UL << (*args - 'A');
        t[9] = *args;
        chk_out(t);
    }
    todo |= read_list(&scan);
    nk1(NK_SYSINFO, &s);
    for (d = 0; d < 26; d++)
        if (todo >> d & 1) {
            if (todo & (todo - 1) || keep)
                keep = reset(keep);
            asm volatile("" : : : "memory");
            k = check((char)('A' + d), scan >> d & 1, stamp(s.time), s.free_pages * 4);
            r = k > r ? k : r;
        }
    nk_exit(r);
}

/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prueft Platte, FAT und Cache von Ring 3 aus
 *
 * C:\LISTE.TXT nennt je Zeile Pfad, Groesse und CRC-32 (hex) von Dateien auf
 * allen Laufwerken, geschrieben von mkdisk.py mit fremden Werkzeugen.
 * Endzeile: "TEST DISK: n Fehler, OK". */
#include "nk.h"

static int bad;
static uint32_t crc_tab[256];
static uint8_t buf[65536], buf2[4096];
static char liste[65536];
static struct nk_dirent de;

void *memset(void *d, int c, uint32_t n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}
void *memcpy(void *d, const void *s, uint32_t n)
{
    char *p = d;
    const char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}
static uint32_t len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static void out(const char *s) { nk3(NK_WRITE, 1, s, len(s)); }
static void num(uint32_t v)
{
    char b[12], *p = b + sizeof b;
    *--p = 0;
    do
        *--p = (char)('0' + v % 10);
    while (v /= 10);
    out(p);
}
static void check(const char *name, int ok)
{
    out(ok ? "  ok     " : "  FEHLER ");
    out(name);
    out("\n");
    bad += !ok;
}
static uint32_t us(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return (uint32_t)t;
}

static uint32_t crc(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--)
        c = crc_tab[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

static int32_t open(const char *p, uint32_t n) { return nk3(NK_OPEN, p, n, 0); }

struct zeile { const char *path; uint32_t n, size, crc; };

static const char *lies(const char *p, struct zeile *z)
{
    z->path = p;
    for (z->n = 0; p[z->n] != '\t'; z->n++)
        ;
    p += z->n + 1;
    for (z->size = 0; *p != '\t'; p++)
        z->size = z->size * 10 + (uint32_t)(*p - '0');
    for (p++, z->crc = 0; *p != '\n'; p++)
        z->crc = z->crc << 4 | (uint32_t)(*p <= '9' ? *p - '0' : *p - 'a' + 10);
    return p + 1;
}

/* Summe der ganzen Datei; unerwartete Laenge -> 0 */
static int gleich(const struct zeile *z, uint8_t *b, uint32_t size)
{
    int32_t h = open(z->path, z->n), n;
    uint32_t c = ~0U, got = 0;
    struct nk_fileinfo i;

    if (h < 0)
        return 0;
    while ((n = nk5(NK_READ, h, NK_U(b), size, NK_POS, NK_POS)) > 0) {
        c = crc(c, b, (uint32_t)n);
        got += (uint32_t)n;
    }
    nk2(NK_FILEINFO, h, &i);
    nk1(NK_CLOSE, h);
    return !n && got == z->size && i.size_lo == z->size && ~c == z->crc;
}

static int alle(uint8_t *b, uint32_t size, int laut)
{
    const char *p = liste;
    struct zeile z;
    int ok = 1;
    while (*p) {
        p = lies(p, &z);
        if (!gleich(&z, b, size)) {
            ok = 0;
            if (laut) {
                out("    falsch: ");
                nk3(NK_WRITE, 1, z.path, z.n);
                out("\n");
            }
        }
    }
    return ok;
}

static uint8_t stapel[3][4096] __attribute__((aligned(16)));
static uint8_t tbuf[3][3000];
static volatile int tgut;
static void leser(void *arg)
{
    int nr = (int)arg;
    if (alle(tbuf[nr], 1000 + 1000U * (unsigned)nr, 0))
        __asm__ volatile("lock incl %0" : "+m"(tgut));
    nk0(NK_THREAD_EXIT);
}

static int32_t child(const char *path, const char *args)
{
    struct nk_start s = { path, len(path), args, len(args), { -1, 1, -1 },
                          NK_ALLCALLS, 0, 0, 0, 0, 0 };
    return nk1(NK_PROC_START, &s);
}

/* Verzeichnis zaehlen, Namen suchen */
static int zaehle(const char *path, const char *such, uint32_t *n)
{
    int32_t h = open(path, len(path)), r;
    int da = 0;
    uint32_t i;
    *n = 0;
    if (h < 0)
        return 0;
    while (!(r = nk2(NK_READDIR, h, &de))) {
        for (i = 0; such[i] && such[i] == de.name[i]; i++)
            ;
        da |= !such[i] && !de.name[i];
        ++*n;
    }
    nk1(NK_CLOSE, h);
    return da && r == NK_E_NOTFOUND;
}

static void sprung(void)                /* beliebige Stellen gegen Ganzes */
{
    struct zeile z;
    const char *p = liste;
    uint32_t seed = 1, i, k;
    int32_t h;
    int ok = 1;

    do
        p = lies(p, &z);
    while (*p && (z.size > sizeof buf || z.size < 50000));
    h = open(z.path, z.n);
    nk5(NK_READ, h, NK_U(buf), sizeof buf, 0, 0);
    for (i = 0; i < 500; i++) {
        uint32_t at, n;
        int32_t r;
        seed = seed * 1103515245 + 12345;
        at = (seed >> 8) % (z.size + 100);
        n = (seed >> 5) % sizeof buf2;
        r = nk5(NK_READ, h, NK_U(buf2), n, at, 0);
        if (at >= z.size)
            ok &= r == 0;
        else {
            if (n > z.size - at)
                n = z.size - at;
            ok &= r == (int32_t)n;
            for (k = 0; k < n; k++)
                ok &= buf2[k] == buf[at + k];
        }
    }
    nk1(NK_CLOSE, h);
    check("500-mal an beliebiger Stelle lesen", ok);
}

static void fehler(void)
{
    static const char *const falsch[] = {
        "C:\\GIBTES.NIC", "C:\\LISTE.TXT\\X", "Q:\\X", "C:X", "C", "C:\\..",
        "C:\\UNTER\\GIBTES\\NICHT",
    };
    unsigned i;
    int ok = 1;
    int32_t h;
    for (i = 0; i < sizeof falsch / sizeof *falsch; i++)
        ok &= open(falsch[i], len(falsch[i])) < 0;
    ok &= nk3(NK_OPEN, 0x80100000, 20, 0) == NK_E_PTR;
    ok &= nk3(NK_OPEN, "C:\\", 5000, 0) == NK_E_ARG;
    h = open("C:\\", 3);
    ok &= h >= 0 && nk5(NK_READ, h, NK_U(buf), 100, 0, 0) == NK_E_HANDLE;
    nk1(NK_CLOSE, h);
    h = open("c:/liste.txt", 12);
    ok &= h >= 0 && nk2(NK_READDIR, h, &de) == NK_E_HANDLE &&
          nk5(NK_READ, h, 0x80100000, 100, 0, 0) == NK_E_PTR &&
          nk5(NK_READ, h, NK_U(buf), 100, 0, 1) == 0;
    nk1(NK_CLOSE, h);
    ok &= child("C:\\LISTE.TXT", "") == NK_E_FORMAT &&
          child("C:\\", "") == NK_E_FORMAT;
    check("falsche Pfade und Aufrufe", ok);
}

static void tempo(const char *was, const struct zeile *z)
{
    uint32_t t = us();
    int32_t h = open(z->path, z->n);
    while (nk5(NK_READ, h, NK_U(buf), 32768, NK_POS, NK_POS) > 0)
        ;
    nk1(NK_CLOSE, h);
    t = us() - t;
    out("  Zeit   ");
    out(was);
    out(": ");
    num(z->size / 1024 * 1000 / (t / 1000 ? t / 1000 : 1));
    out(" KB/s\n");
}

static void verdraengen(void)           /* Cache muss Programmen weichen */
{
    struct nk_sysinfo v, n;
    char *p;
    uint32_t i, want;
    nk1(NK_SYSINFO, &v);
    want = v.free_pages > 200 ? v.free_pages - 100 : v.free_pages / 2;
    p = (char *)nk3(NK_MEM_ALLOC, 0, want * 4096, NKP_R | NKP_W);
    for (i = 0; i < want; i++)
        p[i * 4096] = (char)i;
    nk1(NK_SYSINFO, &n);
    for (i = 0; i < want && p[i * 4096] == (char)i; i++)
        ;
    check("der Cache macht Platz", i == want && n.cache_pages <= 150);
    out("    Seiten im Cache: "); num(v.cache_pages); out(", danach ");
    num(n.cache_pages); out("\n");
    check("Lesen mit wenig Speicher", alle(buf, sizeof buf, 1));
    nk2(NK_MEM_FREE, p, want * 4096);
}

void _start(const char *args)
{
    struct nk_procinfo pi;
    struct zeile z, gross = { 0, 0, 0, 0 };
    uint32_t i, k, n;
    int32_t h, w[3];
    const char *p;

    if (*args == 'k')
        nk_exit((int32_t)crc_tab[0] + 42);
    for (i = 0; i < 256; i++) {
        uint32_t c = i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xEDB88320UL : c >> 1;
        crc_tab[i] = c;
    }
    h = open("C:\\LISTE.TXT", 12);
    n = h < 0 ? 0 : (uint32_t)nk5(NK_READ, h, NK_U(liste), sizeof liste - 1,
                                  NK_POS, NK_POS);
    nk1(NK_CLOSE, h);
    check("C:\\LISTE.TXT lesen", (int32_t)n > 0);
    if ((int32_t)n <= 0)
        nk_exit(1);
    for (p = liste, i = 0; *p; i++) {
        p = lies(p, &z);
        if (z.size > gross.size)
            gross = z;
    }
    tempo("große Datei von der Platte", &gross);
    tempo("dieselbe aus dem Cache", &gross);
    out("  "); num(i); out(" Dateien auf allen Laufwerken\n");
    check("Inhalt aller Dateien", alle(buf, sizeof buf, 1));
    check("noch einmal, in krummen Stücken", alle(buf, 777, 1));
    h = zaehle("C:\\UNTER", u8"Ein langer Name mit Umlauten äöüß.txt", &n);
    check("Verzeichnis mit langen Namen", h && n == 303);
    if (n != 303) {
        out("    Einträge: "); num(n); out("\n");
    }
    sprung();
    fehler();
    for (i = 0; i < 3; i++)
        w[i] = nk4(NK_THREAD_START, leser, stapel[i] + sizeof stapel[i], i, 8);
    nk4(NK_WAIT, w, 3, NKW_ALL, NK_FOREVER);
    check("drei Threads lesen zugleich", tgut == 3);
    h = child("c:/dtest.exe", "k");
    nk_wait1(h, 20000);
    check("Programm von der Platte starten",
          !nk2(NK_PROC_INFO, h, &pi) && pi.state == NKS_EXIT && pi.rc == 42);
    nk1(NK_CLOSE, h);
    verdraengen();
    out("TEST DISK: ");
    num((uint32_t)bad);
    out(bad ? " Fehler, FEHLER\n" : " Fehler, OK\n");
    nk_exit(bad);
}

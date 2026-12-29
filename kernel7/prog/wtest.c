/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prueft das Schreiben auf FAT von Ring 3 aus
 *
 * Ohne Argument: alle Laufwerke ab C:. Nennt am Ende je Datei Pfad, Groesse
 * und CRC-32 ("DATEI ..."); wtest.py vergleicht das mit fremden Werkzeugen.
 * "k": schreibt und sichert endlos, bis jemand den Strom abstellt; was als
 * "SICHER n" gemeldet ist, muss danach vollstaendig da sein.
 * Endzeile: "TEST WRITE: n Fehler, OK". */
#include "nk.h"

#define NF     8                        /* Dateien der Zufallspruefung */
#define FMAX   40000

static int bad;
static char lw;
static uint8_t cp;                      /* HPFS: Namen in Codepage 437, bis 254 */
static uint8_t ganz;                    /* HPFS, NTFS: schon die leere Datei braucht Platz */
static uint32_t seed = 1;
static uint32_t crc_tab[256];
static uint8_t soll[NF][FMAX], buf[65536];
static uint32_t gr[NF];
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
static char *dez(char *p, uint32_t v)
{
    char b[12], *q = b + sizeof b;
    *--q = 0;
    do
        *--q = (char)('0' + v % 10);
    while (v /= 10);
    while (*q)
        *p++ = *q++;
    *p = 0;
    return p;
}
static void num(int32_t v)
{
    char b[12];
    if (v < 0)
        out("-");
    dez(b, (uint32_t)(v < 0 ? -v : v));
    out(b);
}
static void check(const char *name, int ok)
{
    char l[5] = { ' ', lw, ':', ' ', 0 };
    out(ok ? "  ok    " : "  FEHLER");
    out(l);
    out(name);
    out("\n");
    bad += !ok;
}
static uint32_t rnd(uint32_t n)
{
    seed = seed * 1103515245 + 12345;
    return (seed >> 8) % n;
}
static uint32_t crc(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--)
        c = crc_tab[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

/* Pfade ohne Laufwerk; vier Puffer reihum */
static const char *pf(const char *p)
{
    static char b[4][300];
    static unsigned i;
    char *d = b[i++ & 3];
    d[0] = lw;
    d[1] = ':';
    memcpy(d + 2, p, len(p) + 1);
    return d;
}
static const char *pn(const char *vorn, uint32_t n, const char *hinten)
{
    static char b[4][300];
    static unsigned i;
    char *d = b[i++ & 3], *p = d;
    memcpy(p, vorn, len(vorn));
    p = dez(p + len(vorn), n);
    memcpy(p, hinten, len(hinten) + 1);
    return d;
}
static int32_t op(const char *p, uint32_t fl)
{
    p = pf(p);
    return nk3(NK_OPEN, p, len(p), fl);
}
static int32_t rm(const char *p)
{
    p = pf(p);
    return nk2(NK_REMOVE, p, len(p));
}
static int32_t mv(const char *a, const char *b, uint32_t fl)
{
    a = pf(a);
    b = pf(b);
    return nk5(NK_RENAME, NK_U(a), len(a), NK_U(b), len(b), fl);
}
static int32_t zu(int32_t h) { return nk1(NK_CLOSE, h); }
static int32_t md(const char *p)
{
    int32_t h = op(p, NKF_CREATE | NKF_EXCL | NKF_DIR);
    return h < 0 ? h : zu(h);
}
static int32_t wr(int32_t h, const void *b, uint32_t n)
{
    return nk5(NK_WRITE, h, NK_U(b), n, NK_POS, NK_POS);
}
static int32_t neu(const char *p, const char *text)
{
    int32_t h = op(p, NKF_CREATE | NKF_WRITE | NKF_TRUNC), r;
    if (h < 0)
        return h;
    r = wr(h, text, len(text));
    zu(h);
    return r;
}
static int hat(const char *p, const char *text)
{
    int32_t h = op(p, 0), n;
    uint32_t i;
    if (h < 0)
        return 0;
    n = nk5(NK_READ, h, NK_U(buf), sizeof buf, 0, 0);
    zu(h);
    if (n != (int32_t)len(text))
        return 0;
    for (i = 0; i < (uint32_t)n && buf[i] == (uint8_t)text[i]; i++)
        ;
    return i == (uint32_t)n;
}
static uint32_t frei(void)
{
    struct nk_volinfo v;
    nk1(NK_SYNC, -1);                   /* Geloeschtes wird erst so frei */
    nk2(NK_VOLINFO, lw, &v);
    return v.free_kb;
}
static uint32_t us(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return (uint32_t)t;
}

/* --- einzelne Pruefungen ------------------------------------------------ */

static void namen(void)
{
    static const char *const gut[] = {
        "KURZ.TXT", "klein.txt", "Gross.klein", "ohne", ".profile", "a.b.c.d",
        u8"Ünicode äöüß €.txt", "mit Leerzeichen im Namen", "PLUS+[1].TXT",
        "genau13zeich.x", "KURZ.txt2", "a", u8"Ελληνικά", "~1", "A~1.TXT",
        "Gr\xC3\xBC\xC3\x9F" "e.txt",
    };
    static const char *const schlecht[] = {
        "a*b", "a?b", "a:b", "a<b", "a|b", "punkt.", "leer ", "a\"b", "\x01",
        "\xFF\xFF",
    };
    static char l[260];
    unsigned i;
    int ok = md("\\W") == 0;
    for (i = 0; i < sizeof gut / sizeof *gut; i++) {
        char b[80] = "\\W\\";
        if (cp && gut[i][0] & 0x80)
            continue;
        memcpy(b + 3, gut[i], len(gut[i]) + 1);
        ok &= neu(b, gut[i]) == (int32_t)len(gut[i]);
    }
    for (i = 0; i < sizeof gut / sizeof *gut; i++) {
        char b[80] = "\\w\\";
        if (cp && gut[i][0] & 0x80)
            continue;
        memcpy(b + 3, gut[i], len(gut[i]) + 1);
        ok &= hat(b, gut[i]);
        ok &= op(b, NKF_CREATE | NKF_EXCL) == NK_E_EXISTS;
    }
    check("Namen aller Art", ok);
    ok = 1;
    for (i = 0; i < sizeof schlecht / sizeof *schlecht; i++) {
        char b[80] = "\\W\\";
        memcpy(b + 3, schlecht[i], len(schlecht[i]) + 1);
        ok &= op(b, NKF_CREATE) == NK_E_ARG;
    }
    memcpy(l, "\\W\\", 3);
    memset(l + 3, 'x', 255);
    l[258 - cp] = 0;
    ok &= neu(l, "lang") == 4 && hat(l, "lang");
    l[258 - cp] = 'x';
    l[259] = 0;
    ok &= op(l, NKF_CREATE) < 0;
    check("verbotene und sehr lange Namen", ok);
}

static void einfach(void)
{
    struct nk_fileinfo i;
    struct nk_sysinfo s;
    int32_t h, k;
    int ok;

    nk1(NK_SYSINFO, &s);
    ok = neu("\\W\\T1", "eins") == 4 && hat("\\W\\T1", "eins");
    h = op("\\W\\T1", NKF_WRITE | NKF_APPEND);
    ok &= wr(h, "zwei", 4) == 4 && hat("\\W\\T1", "einszwei");
    ok &= nk5(NK_WRITE, h, NK_U("XX"), 2, 1, 0) == 2 &&
          hat("\\W\\T1", "eXXszwei");
    ok &= !nk2(NK_FILEINFO, h, &i) && i.size_lo == 8 && i.attr == NKA_ARCHIVE &&
          i.mtime - s.time < 60;
    i.size_lo = 3;
    ok &= !nk3(NK_SETINFO, h, &i, NKI_SIZE) && hat("\\W\\T1", "eXX");
    zu(h);
    check("anlegen, anhaengen, aendern, kuerzen", ok);

    h = op("\\W\\T2", NKF_CREATE | NKF_WRITE);
    ok = nk5(NK_WRITE, h, NK_U("E"), 1, 30000, 0) == 1;
    ok &= nk5(NK_READ, h, NK_U(buf), sizeof buf, 0, 0) == 30001;
    for (k = 0; k < 30000; k++)
        ok &= !buf[k];
    ok &= buf[30000] == 'E';
    memset(buf, 'M', 10000);
    ok &= nk5(NK_WRITE, h, NK_U(buf), 10000, 0, 0) == 10000;
    i.size_lo = 5000;
    ok &= !nk3(NK_SETINFO, h, &i, NKI_SIZE);
    i.size_lo = 9000;
    ok &= !nk3(NK_SETINFO, h, &i, NKI_SIZE);
    ok &= nk5(NK_READ, h, NK_U(buf), sizeof buf, 0, 0) == 9000;
    for (k = 0; k < 9000; k++)
        ok &= buf[k] == (k < 5000 ? 'M' : 0);
    zu(h);
    check("Luecken und Verlaengern geben Nullen", ok);

    /* falsche Zeiger duerfen nichts hinterlassen */
    h = op("\\W\\T2", NKF_WRITE | NKF_APPEND);
    ok = wr(h, (void *)0x80100000, 5000) == NK_E_PTR;
    ok &= wr(h, (void *)0x1000, 5000) == NK_E_PTR;
    nk2(NK_FILEINFO, h, &i);
    ok &= i.size_lo == 9000;
    i.size_lo = 1;
    k = op("\\W\\T2", 0);
    ok &= wr(k, "x", 1) == NK_E_DENIED &&
          nk3(NK_SETINFO, k, &i, NKI_SIZE) == NK_E_DENIED;
    zu(k);
    ok &= rm("\\W\\T2") == NK_E_BUSY;
    zu(h);
    ok &= op("\\W", NKF_WRITE) == NK_E_DENIED && op("\\W", NKF_TRUNC) == NK_E_ARG;
    ok &= rm("\\") < 0 && rm("\\W") == NK_E_NOTEMPTY &&
          rm("\\W\\GIBTESNICHT") == NK_E_NOTFOUND &&
          neu("\\GIBTESNICHT\\X", "") == NK_E_NOTFOUND;
    /* nur lesen */
    h = op("\\W\\T2", 0);
    i.attr = NKA_READONLY | NKA_HIDDEN;
    ok &= !nk3(NK_SETINFO, h, &i, NKI_ATTR);
    ok &= op("\\W\\T2", NKF_WRITE) == NK_E_DENIED;
    zu(h);
    ok &= rm("\\W\\T2") == NK_E_DENIED;
    h = op("\\W\\T2", 0);
    i.attr = 0;
    i.mtime = 951782400 + 3600;         /* 29.02.2000, 01:00 */
    ok &= !nk3(NK_SETINFO, h, &i, NKI_ATTR | NKI_TIME);
    zu(h);
    nk1(NK_SYNC, -1);
    ok &= rm("\\W\\T1") == 0 && op("\\W\\T1", 0) == NK_E_NOTFOUND;
    check("Fehler, Attribute, Loeschen", ok);
}

static void umbenennen(void)
{
    int32_t h;
    int ok = !md("\\W\\DA") && !md("\\W\\DA\\Unter") && !md("\\W\\DB");
    ok &= md("\\W\\DA") == NK_E_EXISTS;
    ok &= neu("\\W\\DA\\x", "inhalt x") > 0 && neu("\\W\\DB\\y", "inhalt y") > 0;
    ok &= !mv("\\W\\DA\\x", "\\W\\DA\\Ein neuer langer Name", 0) &&
          hat("\\W\\DA\\Ein neuer langer Name", "inhalt x");
    ok &= !mv("\\W\\DA\\ein neuer langer name", "\\W\\DB\\x", 0) &&
          op("\\W\\DA\\Ein neuer langer Name", 0) == NK_E_NOTFOUND;
    ok &= mv("\\W\\DB\\x", "\\W\\DB\\y", 0) == NK_E_EXISTS;
    ok &= !mv("\\W\\DB\\x", "\\W\\DB\\y", NKR_REPLACE) &&
          hat("\\W\\DB\\y", "inhalt x") && op("\\W\\DB\\x", 0) == NK_E_NOTFOUND;
    ok &= !mv("\\W\\DB\\y", "\\W\\DB\\Y", 0) && hat("\\W\\DB\\y", "inhalt x");
    check("Dateien umbenennen, verschieben, ersetzen", ok);
    ok = !mv("\\W\\DA\\Unter", "\\W\\DB\\Woanders", 0);
    ok &= neu("\\W\\DB\\Woanders\\z", "zz") == 2;
    ok &= mv("\\W\\DB", "\\W\\DB\\Woanders\\B", 0) == NK_E_ARG;
    ok &= mv("\\W\\DB", "\\W\\DA", NKR_REPLACE) == NK_E_EXISTS;
    ok &= mv("\\", "\\W\\Q", 0) == NK_E_DENIED;
    ok &= mv("\\W\\DB\\Woanders\\z", "\\W\\DB\\a?b", 0) == NK_E_ARG;
    /* ein offenes Handle geht mit */
    h = op("\\W\\DB\\Woanders\\z", NKF_WRITE | NKF_APPEND);
    ok &= !mv("\\W\\DB\\Woanders\\z", "\\W\\DA\\mit", 0) && wr(h, "!", 1) == 1;
    zu(h);
    ok &= hat("\\W\\DA\\mit", "zz!") && !rm("\\W\\DB\\Woanders") && !rm("\\W\\DA\\mit")
          && !rm("\\W\\DA");
    check("Verzeichnisse verschieben, offene Dateien", ok);
}

static void viele(void)
{
    uint32_t i, n = 0;
    int32_t h;
    int ok = !md("\\W\\VIELE");
    for (i = 0; i < 300; i++)
        ok &= neu(pn("\\W\\VIELE\\Datei mit Nummer ", i, ".text"),
                  pn("", i, "")) > 0;
    for (i = 0; i < 300; i += 2)
        ok &= !rm(pn("\\W\\VIELE\\Datei mit Nummer ", i, ".text"));
    for (i = 0; i < 100; i++)
        ok &= neu(pn("\\W\\VIELE\\", i, ""), "") == 0;
    for (i = 1; i < 300; i += 2)
        ok &= hat(pn("\\W\\VIELE\\Datei mit Nummer ", i, ".text"), pn("", i, ""));
    h = op("\\W\\VIELE", 0);
    while (!nk2(NK_READDIR, h, &de))
        n++;
    zu(h);
    check("300 Dateien in einem Verzeichnis", ok && n == 250);
    ok = 1;
    for (i = 0; i < 100; i++)
        ok &= !rm(pn("\\W\\VIELE\\", i, ""));
    check("wieder loeschen", ok);
}

/* Grosse Verzeichnisse mit Baum (HPFS, ext): Namen kommen und gehen zufaellig */
static const char *bn(uint32_t n)
{
    static const char x[] = "\\W\\BAUM\\";
    static char b[300];
    uint32_t i, s = n * 2654435761U, l = 3 + (s >> 9) % (s >> 5 & 7 ? 40 : 200);
    memcpy(b, x, 8);
    for (i = 8; i < 8 + l; i++) {
        s = s * 1103515245 + 12345;
        b[i] = (char)('a' + (s >> 16) % 26);
    }
    dez(b + i, n);
    return b;
}
static void baum(void)
{
    static uint8_t da[2500];
    uint32_t i, k, n = 0, m = 0, phase;
    int32_t h;
    int ok = !md("\\W\\BAUM");
    memset(da, 0, sizeof da);
    for (phase = 0; phase < 3; phase++) {
        for (i = 0; i < 4000; i++) {
            k = rnd(sizeof da);
            /* erst mehr anlegen, dann mehr loeschen */
            if (!da[k] && rnd(4) >= phase) {
                ok &= (h = op(bn(k), NKF_CREATE | NKF_EXCL)) >= 0;
                zu(h);
                da[k] = 1;
                n++;
            } else if (da[k] && rnd(4) <= phase) {
                ok &= !rm(bn(k));
                da[k] = 0;
                n--;
            }
        }
        nk1(NK_SYNC, -1);
        h = op("\\W\\BAUM", 0);
        for (m = 0; !nk2(NK_READDIR, h, &de); m++)
            ;
        zu(h);
        ok &= m == n;
        for (k = 0; k < sizeof da; k += 7) {
            h = op(bn(k), 0);
            ok &= da[k] ? h >= 0 : h == NK_E_NOTFOUND;
            zu(h);
        }
    }
    check("grosses Verzeichnis, Zufall", ok);
    /* loeschen, waehrend das Verzeichnis offen ist: jeder kommt einmal. Ein paar
     * bleiben fuer das Pruefprogramm */
    ok = 1;
    h = op("\\W\\BAUM", 0);
    for (m = 0; !nk2(NK_READDIR, h, &de); m++) {
        char b[300];
        memcpy(b, "\\W\\BAUM\\", 8);
        memcpy(b + 8, de.name, de.name_len + 1);
        if (m % 3)
            ok &= !rm(b);
    }
    zu(h);
    check("beim Durchgehen loeschen", ok && m == n);
}

/* Zufall gegen eine Kopie im Speicher */
static int vergleiche(uint32_t f, int32_t h)
{
    int32_t n = nk5(NK_READ, h, NK_U(buf), sizeof buf, 0, 0);
    uint32_t i;
    if (n != (int32_t)gr[f])
        return 0;
    for (i = 0; i < gr[f]; i++)
        if (buf[i] != soll[f][i])
            return 0;
    return 1;
}

static void zufall(uint32_t runden)
{
    int32_t h[NF];
    uint32_t r, i, at, n, f;
    struct nk_fileinfo inf;
    int ok = 1;

    for (f = 0; f < NF; f++) {
        h[f] = op(pn("\\W\\Z", f, ".BIN"), NKF_CREATE | NKF_WRITE);
        gr[f] = 0;
        memset(soll[f], 0, FMAX);
    }
    for (r = 0; r < runden && ok; r++) {
        f = rnd(NF);
        switch (rnd(8)) {
        case 0:                         /* Groesse */
            n = rnd(FMAX);
            inf.size_lo = n;
            inf.size_hi = 0;
            inf.attr = 0;
            ok &= !nk3(NK_SETINFO, h[f], &inf, NKI_SIZE);
            for (i = n; i < gr[f]; i++)
                soll[f][i] = 0;
            gr[f] = n;
            break;
        case 1:
            ok &= vergleiche(f, h[f]);
            break;
        case 2:
            if (!rnd(4))
                nk1(NK_SYNC, h[f]);
            break;
        default:
            at = rnd(gr[f] + 1000);
            if (at >= FMAX - 1)
                at = 0;
            n = 1 + rnd(rnd(3) ? 600 : 12000);
            if (n > FMAX - at)
                n = FMAX - at;
            for (i = 0; i < n; i++)
                soll[f][at + i] = (uint8_t)(rnd(256));
            ok &= nk5(NK_WRITE, h[f], NK_U(soll[f] + at), n, at, 0) == (int32_t)n;
            if (at + n > gr[f])
                gr[f] = at + n;
        }
    }
    for (f = 0; f < NF; f++) {
        ok &= vergleiche(f, h[f]);
        zu(h[f]);
    }
    check("Zufall gegen Kopie im Speicher", ok);
}

static void voll(void)
{
    uint32_t vor = frei(), nach, i, kb = 0;
    int32_t h = op("\\W\\VOLL", NKF_CREATE | NKF_WRITE), r;
    int ok;

    memset(buf, 0x5A, sizeof buf);
    while ((r = wr(h, buf, sizeof buf)) == sizeof buf)
        kb += 64;
    /* der Rest in kleinen Stuecken: passt nicht einmal die erste Seite eines
     * grossen, wird es ganz abgelehnt */
    for (i = r > 0 ? (uint32_t)r : 0; (r = wr(h, buf, 512)) > 0; )
        i += (uint32_t)r;
    kb += i >> 10;
    ok = r == NK_E_FULL && frei() == 0 && vor - kb < 40 + (kb >> 7);     /* ext: Zeigerbloecke */
    ok &= neu("\\W\\T3", "geht nicht") == NK_E_FULL;
    r = rm("\\W\\T3");
    ok &= !r || (ganz && r == NK_E_NOTFOUND);
    ok &= md("\\W\\T4") == NK_E_FULL && op("\\W\\T4", 0) == NK_E_NOTFOUND;
    if (!ok) {
        num((int32_t)kb); out(" KB, frei "); num((int32_t)frei()); out("\n");
    }
    zu(h);
    ok &= !rm("\\W\\VOLL");
    ok &= neu("\\W\\T3", "geht wieder") == 11 && !rm("\\W\\T3");
    nach = frei();
    if (nach != vor) {
        out("  vorher "); num((int32_t)vor); out(", nachher "); num((int32_t)nach); out(" KB\n");
    }
    check("Laufwerk voll und wieder frei", ok && nach == vor);
    if (nach != vor) {
        out("    frei vorher "); num((int32_t)vor); out(", nachher ");
        num((int32_t)nach); out("\n");
    }
    /* Stammverzeichnis fester Groesse (FAT12/16) */
    for (i = 0; (h = op(pn("\\R", i, ""), NKF_CREATE)) >= 0 && i < 600; i++)
        zu(h);
    ok = i < 600 ? h == NK_E_FULL : 1;
    while (i--)
        ok &= !rm(pn("\\R", i, ""));
    check("volles Stammverzeichnis", ok);
}

static uint8_t stapel[3][4096] __attribute__((aligned(16)));
static volatile int gut;
static volatile int32_t warum[3];
static void schreiber(void *arg)
{
    int32_t h = -1;
    uint32_t nr = (uint32_t)arg, i, k;
    static uint8_t b[3][3000];
    int32_t r;
    int ok = 1;
    char name[] = "C:\\W\\FADEN0";
    name[0] = lw;
    name[10] = (char)('0' + nr);
    for (k = 0; k < 3; k++) {
        h = nk3(NK_OPEN, name, 11, NKF_CREATE | NKF_TRUNC | NKF_WRITE);
        for (i = 0; i < 60; i++) {
            memset(b[nr], (int)(nr * 60 + i), 3000);
            if ((r = wr(h, b[nr], 3000)) != 3000 && ok) {
                ok = 0;
                warum[0] = r;           /* fuer die Meldung */
                warum[1] = (int32_t)(k * 1000 + i);
            }
        }
        for (i = 0; i < 60; i++) {
            r = nk5(NK_READ, h, NK_U(b[nr]), 3000, i * 3000, 0);
            if (ok && (r != 3000 || b[nr][0] != (uint8_t)(nr * 60 + i) ||
                       b[nr][2999] != b[nr][0])) {
                ok = 0;
                warum[0] = r;
                warum[1] = (int32_t)(k * 1000 + 100 + i);
                warum[2] = b[nr][0];
            }
        }
        nk1(NK_CLOSE, h);
    }
    if (ok)
        __asm__ volatile("lock incl %0" : "+m"(gut));
    nk0(NK_THREAD_EXIT);
}

static void faeden(void)
{
    int32_t w[3], r;
    uint32_t i, g;
    gut = 0;
    for (i = 0; i < 3; i++)
        w[i] = nk4(NK_THREAD_START, schreiber, stapel[i] + sizeof stapel[i], i, 8);
    r = nk4(NK_WAIT, w, 3, NKW_ALL, NK_FOREVER);
    g = (uint32_t)gut;
    if (r < 0 || g != 3) {              /* sagen, woran es lag */
        num(r);
        out(" Warten, ");
        num((int32_t)g);
        out(" gut; ");
        for (i = 0; i < 3; i++) {
            num(warum[i]);
            out(i < 2 ? " " : " (Ergebnis, Stelle, Byte)\n");
        }
    }
    for (i = 0; i < 3; i++)
        zu(w[i]);
    check("drei Threads schreiben zugleich", r >= 0 && g == 3);
}

static void laufend(void)               /* das laufende Programm selbst */
{
    int ok = nk3(NK_OPEN, "C:\\WTEST.EXE", 12, NKF_WRITE) == NK_E_BUSY &&
             nk2(NK_REMOVE, "C:\\WTEST.EXE", 12) == NK_E_BUSY &&
             nk5(NK_RENAME, NK_U("C:\\WTEST.EXE"), 12, NK_U("D:\\X"), 4, 0) < 0;
    check("laufendes Programm ist geschuetzt", ok);
}

static void tempo(void)
{
    uint32_t t, k, i, n;
    int32_t h;
    struct nk_volinfo v;
    nk2(NK_VOLINFO, lw, &v);
    n = v.free_kb > 5000 ? 64 : 16;
    memset(buf, 0x33, sizeof buf);
    for (k = 0; k < 2; k++) {
        nk1(NK_SYNC, -1);
        t = us();
        h = op("\\W\\TEMPO", NKF_CREATE | NKF_WRITE);
        for (i = 0; i < n; i++)
            wr(h, buf, sizeof buf);
        nk1(NK_SYNC, -1);
        zu(h);
        t = us() - t;
        out(k ? "  Zeit   ueberschreiben: " : "  Zeit   neu schreiben: ");
        num((int32_t)(n * 64000 / (t / 1000 ? t / 1000 : 1)));
        out(" KB/s\n");
    }
    rm("\\W\\TEMPO");
    t = us();
    for (i = 0; i < 50; i++)
        neu(pn("\\W\\K", i, ""), "kurz");
    t = us() - t;
    out("  Zeit   kleine Datei anlegen: ");
    num((int32_t)(t / 50));
    out(" us\n");
    for (i = 0; i < 50; i++)
        rm(pn("\\W\\K", i, ""));
}

static void liste(const char *verz)
{
    int32_t h = op(verz, 0), d, n;
    while (!nk2(NK_READDIR, h, &de)) {
        char p[300], z[12];
        uint32_t c = ~0U, k;
        const char *q;
        memcpy(p, verz, k = len(verz));
        p[k++] = '\\';
        memcpy(p + k, de.name, de.name_len + 1);
        if (de.i.attr & NKA_DIR)
            continue;
        d = op(p, 0);
        while ((n = nk5(NK_READ, d, NK_U(buf), sizeof buf, NK_POS, NK_POS)) > 0)
            c = crc(c, buf, (uint32_t)n);
        zu(d);
        out("DATEI ");
        for (q = pf(p); *q; q++) {      /* UTF-8 als hex: Bild ist CP437 */
            z[0] = "0123456789abcdef"[(uint8_t)*q >> 4];
            z[1] = "0123456789abcdef"[*q & 15];
            nk3(NK_WRITE, 1, z, 2);
        }
        out(" ");
        num((int32_t)de.i.size_lo);
        out(" ");
        for (c = ~c, k = 0; k < 8; k++, c <<= 4)
            z[k] = "0123456789abcdef"[c >> 28];
        nk3(NK_WRITE, 1, z, 8);
        out("\n");
    }
    zu(h);
}

/* Dateien, deren Inhalt sich aus der Nummer ergibt; daneben Unruhe */
static void absturz(void)
{
    uint32_t n, i;
    int32_t h;
    md("\\K");
    neu("\\K\\TAUSCH", "Stand 0");
    nk1(NK_SYNC, -1);
    out("START\n");
    for (n = 0; n < 100000; n++) {
        uint32_t size = 1 + n * 7919 % 30000;
        for (i = 0; i < size; i++)
            buf[i] = (uint8_t)(n * 31 + i * 7 + (i >> 8));
        h = op(pn("\\K\\Datei Nummer ", n, ".dat"), NKF_CREATE | NKF_WRITE);
        wr(h, buf, size);
        zu(h);
        /* Ersetzen in einem Schritt: immer ein ganzer Stand */
        neu("\\K\\NEU", pn("Stand ", n + 1, ""));
        mv("\\K\\NEU", "\\K\\TAUSCH", NKR_REPLACE);
        neu("\\K\\UNRUHE", pn("", n, "")); /* wird staendig frei und belegt */
        if (n >= 40)
            rm(pn("\\K\\Datei Nummer ", n - 40, ".dat"));
        rm("\\K\\UNRUHE");
        if (n % 3 == 2) {
            if (nk1(NK_SYNC, -1))
                break;
            out("SICHER ");
            num((int32_t)n);
            out("\n");
        }
    }
    out("Schreiben ging schief\n");
}

void _start(const char *args)
{
    struct nk_volinfo v;
    uint32_t i, k;

    for (i = 0; i < 256; i++) {
        uint32_t c = i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xEDB88320UL : c >> 1;
        crc_tab[i] = c;
    }
    lw = 'C';
    if (*args == 'k')
        absturz();
    laufend();
    for (; lw <= 'Z' && !nk2(NK_VOLINFO, lw, &v) && !(v.flags & NKV_CD); lw++) {
        cp = v.fs[0] == 'H';
        ganz = cp || v.fs[0] == 'N';
        namen();
        einfach();
        umbenennen();
        viele();
        if (v.fs[0] != 'F')
            baum();
        zufall(1500);
        faeden();
        tempo();
        if (v.total_kb < 100000)
            voll();
        liste("\\W");
        liste("\\W\\DB");
    }
    i = (uint32_t)nk1(NK_SYNC, -1);
    lw = ' ';
    check("alles gesichert", !i);
    out("TEST WRITE: ");
    num(bad);
    out(bad ? " Fehler, FEHLER\n" : " Fehler, OK\n");
    nk_exit(bad);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UGROW.EXE - Dateisystem auf die Groesse seiner Partition wachsen lassen
 * (6.7), gestartet von CONVERT /GROW und vom Festplatten-Manager:
 *
 *   UGROW Laufwerk: [/AUTO]     wachsen lassen bzw. Unterbrochenes beenden
 *   UGROW Laufwerk: /TEST       nur sagen, ob und wie weit es geht
 *
 * Voraussetzung: die Partition ist schon groesser als das Dateisystem
 * darin (Partitionstabelle: partlib.c); ihr Anfang bleibt, wo er ist.
 * FAT12/16/32 (ugrow_fat.c), HPFS (ugrow_hpfs.c), ext2/ext3 (ugrow_ext.c).
 *
 * Unterbrechungsfest: im alten Dateisystem wird zuerst nichts geaendert.
 * Verlegte Daten und alle neuen Verwaltungssektoren kommen in den neuen
 * Platz dahinter, die Verwaltungssektoren als Protokoll: Bloecke aus
 * einem Verzeichnissektor (Kennung, Anzahl, naechster Block, Ziele) und
 * bis zu 120 Datensektoren. Dann ersetzt ein einziger Schreibzugriff den
 * Bootsektor durch den Kopf des Protokolls ("ATGROW1"): ab da gilt das
 * Neue, das Laufwerk erscheint bis zum Schluss als nicht formatiert.
 * Uebertragen wird nur aus dem Protokoll, der echte Bootsektor kommt als
 * Letzter. Bleibt der Rechner dabei stehen, beendet ein zweiter Aufruf
 * die Arbeit. HPFS braucht das nicht (ein Sektor schaltet um).
 *
 * ERRORLEVEL: 0 gewachsen, 1 schon so gross wie moeglich, 2 unterbrochene
 * Arbeit offen (/TEST), 3 Fehler, 4 falscher Aufruf.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

static unsigned hd, drive, autom, testonly;
static unsigned long psize;             /* Sektoren der Partition        */
static struct fapi_fsinfo fi;
static char args[FAPI_ARGLEN];
static unsigned char boot[512], nboot[512], hdr[512];
static unsigned char zb[4096];          /* bleibt Null                   */
static unsigned char cb[4096];          /* Kopierpuffer                  */

/* ---- Hilfen ------------------------------------------------------------ */
static unsigned rd16(const unsigned char *p) { return p[0] | ((unsigned)p[1] << 8); }
static unsigned long rd32(const unsigned char *p)
{
    return rd16(p) | ((unsigned long)rd16(p + 2) << 16);
}
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char *p, unsigned long v) { wr16(p, (unsigned)v); wr16(p + 2, (unsigned)(v >> 16)); }
static unsigned long shl(unsigned long v, unsigned n) { while (n--) v <<= 1; return v; }
static unsigned long shr(unsigned long v, unsigned n) { while (n--) v >>= 1; return v; }
static void copy(unsigned char *d, const unsigned char *s, unsigned n) { while (n--) *d++ = *s++; }
static void zero(unsigned char *d, unsigned n) { while (n--) *d++ = 0; }
static unsigned log2of(unsigned v) { unsigned n = 0; while (n < 15 && (1U << n) < v) n++; return n; }

static unsigned long udiv(unsigned long a, unsigned long b)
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
    return q;
}

static unsigned long umul(unsigned long a, unsigned long b)
{
    unsigned long r = 0;
    for (; b; b >>= 1, a <<= 1)
        if (b & 1)
            r += a;
    return r;
}

static int rd_secs(unsigned long lba, void *buf, unsigned n)
{
    static unsigned long pos;
    if (lba >= psize || n > psize - lba)
        return -1;
    pos = lba;
    if (DosSeek(hd, &pos))
        return -1;
    return DosRead(hd, buf, n << 9) == (n << 9) ? 0 : -1;
}

static int wr_secs(unsigned long lba, const void *buf, unsigned n)
{
    static unsigned long pos;
    if (lba >= psize || n > psize - lba)
        return -1;
    pos = lba;
    if (DosSeek(hd, &pos))
        return -1;
    return DosWrite(hd, (void *)buf, n << 9) == (n << 9) ? 0 : -1;
}

/* Cache auf die Platte: der Kernel schreibt verzoegert und in beliebiger
   Reihenfolge, was hier vorher kam, muss aber vor dem Folgenden dort sein
   (DosWrite mit 0 Byte auf ein gesperrtes Laufwerk, 6.7) */
/* alles auf die Platte; -1: verzoegert Geschriebenes ging verloren */
static int flush(void)
{
    DosWrite(hd, zb, 0);
    return DosBufReset(hd) == FAPI_ERR_WRITE ? -1 : 0;
}

static int copy_secs(unsigned long from, unsigned long to, unsigned long n)
{
    unsigned k;
    for (; n; n -= k, from += k, to += k) {
        k = n > 8 ? 8 : (unsigned)n;
        if (rd_secs(from, cb, k) || wr_secs(to, cb, k))
            return -1;
    }
    return 0;
}

static int zero_secs(unsigned long lba, unsigned long n)
{
    unsigned k;
    for (; n; n -= k, lba += k) {
        k = n > 8 ? 8 : (unsigned)n;
        if (wr_secs(lba, zb, k))
            return -1;
    }
    return 0;
}

/* Fortschritt in Prozent, eine Zeile */
static void percent(unsigned long at, unsigned long all)
{
    static unsigned last = 0xFFFF;
    unsigned p;
    while (all > 0xFFFFFFUL) {
        all >>= 1;
        at >>= 1;
    }
    p = all ? (unsigned)udiv(umul(at, 100), all) : 100;
    if (p == last)
        return;
    last = p;
    putc('\r');
    put_num(p, 3, 0);
    puts(" Prozent");
}

/* ---- Protokoll --------------------------------------------------------- */
#define JMAGIC  0x574F5247UL            /* "GROW"                        */
#define JN      120                     /* Datensektoren je Block        */
/* Kopf (Bootsektor): 0 EB xx 90, 3 "ATGROW1", dann ab 0x100: */
#define H_FIRST 0x100                   /* erster Verzeichnissektor      */
#define H_COUNT 0x104                   /* Datensektoren insgesamt       */
#define H_DUPA  0x108                   /* Ziele hier auch bei + H_DUPO  */
#define H_DUPN  0x10C
#define H_DUPO  0x110
#define H_ZERO  0x114                   /* Sektoren mit Nullen (auch dup) */
#define H_ZERN  0x118
#define H_INV   0x11C                   /* zuerst ungueltig machen, 0 = - */
#define H_SUM   0x120

static unsigned char jx[512];
static unsigned jn;
static unsigned long jat, jfirst, jcount;
static unsigned long dupa, dupn, dupo, zfrom, zcnt, jinv;
/* Anfang fuer n zusammenhaengende Sektoren ab lba (ext: hinter die
   Verwaltung der neuen Gruppen), 0 = kein Platz */
static unsigned long (*jroom)(unsigned long lba, unsigned n);

static int j_open(unsigned long at)
{
    if (jroom)
        at = jroom(at, JN + 1);
    if (!at || at >= psize || psize - at < JN + 1)
        return -1;
    jat = at;
    jn = 0;
    zero(jx, 512);
    wr32(jx, JMAGIC);
    return 0;
}

static int j_begin(unsigned long at)
{
    jcount = 0;
    if (j_open(at))
        return -1;
    jfirst = jat;
    return 0;
}

static int j_put(unsigned long target, const unsigned char *buf)
{
    unsigned long at = jat;
    if (jn == JN) {                     /* voll: weiter hinten           */
        static unsigned char old[512];
        copy(old, jx, 512);
        if (j_open(at + JN + 1))
            return -1;
        wr32(old + 8, jat);
        if (wr_secs(at, old, 1))
            return -1;
    }
    if (wr_secs(jat + 1 + jn, buf, 1))
        return -1;
    wr32(jx + 16 + jn * 4, target);
    jn++;
    jcount++;
    wr16(jx + 4, jn);
    return 0;
}

static unsigned long h_sum(void)
{
    unsigned long s = 0x41544752UL;
    unsigned i;
    for (i = 0; i < H_SUM; i += 4)
        s = ((s << 5) | (s >> 27)) ^ rd32(hdr + i);
    return s;
}

static int h_ok(void)
{
    static const char id[] = "ATGROW1";
    unsigned i;
    for (i = 0; i < 7; i++)
        if (hdr[3 + i] != (unsigned char)id[i])
            return 0;
    return hdr[510] == 0x55 && hdr[511] == 0xAA && h_sum() == rd32(hdr + H_SUM);
}

/* Meldung beim Startversuch, Taste, INT 19h (wie UFAT32) */
static const unsigned char h_code[] = {
    0xFA, 0x31, 0xC0, 0x8E, 0xD8, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0xFB,
    0xBE, 0x80, 0x7C,
    0xAC, 0x08, 0xC0, 0x74, 0x09,
    0xB4, 0x0E, 0xBB, 0x07, 0x00, 0xCD, 0x10,
    0xEB, 0xF2,
    0x31, 0xC0, 0xCD, 0x16, 0xCD, 0x19
};
static const char h_msg[] = "\r\nVergr\x94\xE1" "ern unterbrochen. Von Diskette starten, UGROW C: aufrufen.\r\n";

/* Ziel t schreiben, im Bereich dupa auch die Kopie */
static int w_dup(unsigned long t, const unsigned char *buf, unsigned n)
{
    if (wr_secs(t, buf, n))
        return -1;
    return dupo && t >= dupa && t < dupa + dupn ? wr_secs(t + dupo, buf, n) : 0;
}

/* Protokoll uebertragen (beliebig oft wiederholbar); der letzte Satz ist
   der Bootsektor -> 0 fertig */
static int j_apply(void)
{
    unsigned long at = rd32(hdr + H_FIRST), all = rd32(hdr + H_COUNT), done = 0, next, z;
    unsigned i, k, n;

    dupa = rd32(hdr + H_DUPA);
    dupn = rd32(hdr + H_DUPN);
    dupo = rd32(hdr + H_DUPO);
    zfrom = rd32(hdr + H_ZERO);
    zcnt = rd32(hdr + H_ZERN);
    if (rd32(hdr + H_INV) && wr_secs(rd32(hdr + H_INV), zb, 1))
        return -1;
    if (flush())
        return -1;
    for (z = 0; z < zcnt; z += k) {
        k = zcnt - z > 8 ? 8 : (unsigned)(zcnt - z);
        if (w_dup(zfrom + z, zb, k))
            return -1;
    }
    while (done < all) {
        if (rd_secs(at, jx, 1) || rd32(jx) != JMAGIC)
            return -1;
        n = rd16(jx + 4);
        next = rd32(jx + 8);
        if (!n || n > JN)
            return -1;
        for (i = 0; i < n; i += k) {
            unsigned long t = rd32(jx + 16 + i * 4);
            for (k = 1; k < 8 && i + k < n && rd32(jx + 16 + (i + k) * 4) == t + k; k++)
                ;
            if (dupo && t < dupa + dupn && t + k > dupa && (t < dupa || t + k > dupa + dupn))
                k = 1;                  /* Rand des doppelten Bereichs    */
            if (!t && flush())          /* Bootsektor: alles andere steht */
                return -1;
            if (rd_secs(at + 1 + i, cb, k) || w_dup(t, cb, k))
                return -1;
            done += k;
        }
        percent(done, all);
        at = next;
    }
    puts("\r\n");
    return flush();
}

/* Protokoll abschliessen und scharf schalten: Bootsektor nb als letzter
   Satz, dann der Kopf an seine Stelle, dann uebertragen */
static int j_commit(const unsigned char *nb)
{
    unsigned i;
    if (j_put(0, nb) || wr_secs(jat, jx, 1))
        return -1;
    zero(hdr, 512);
    hdr[0] = 0xEB; hdr[1] = 0x3C; hdr[2] = 0x90;
    for (i = 0; i < 7; i++)
        hdr[3 + i] = (unsigned char)"ATGROW1"[i];
    for (i = 0; i < sizeof(h_code); i++)
        hdr[0x3E + i] = h_code[i];
    for (i = 0; h_msg[i]; i++)
        hdr[0x80 + i] = (unsigned char)h_msg[i];
    wr32(hdr + H_FIRST, jfirst);
    wr32(hdr + H_COUNT, jcount);
    wr32(hdr + H_DUPA, dupa);
    wr32(hdr + H_DUPN, dupn);
    wr32(hdr + H_DUPO, dupo);
    wr32(hdr + H_ZERO, zfrom);
    wr32(hdr + H_ZERN, zcnt);
    wr32(hdr + H_INV, jinv);
    hdr[510] = 0x55; hdr[511] = 0xAA;
    wr32(hdr + H_SUM, h_sum());
    if (flush() || wr_secs(0, hdr, 1))
        return -1;
    flush();
    puts("\r\x9A" "bertrage das neue Dateisystem ...\r\n");
    if (j_apply()) {
        puts("\r\nSchreibfehler. Bitte UGROW noch einmal aufrufen, es setzt hier fort.\r\n");
        DosClose(hd);
        DosExit(3);
    }
    return 0;
}

static void put_mb(unsigned long s) { put_num(s >> 11, 0, 1); puts(" MB"); }

/* Meldungen der drei Teile; -> ERRORLEVEL */
static int fail(const char *msg)
{
    puts(msg);
    puts("\r\n");
    return 3;
}
static int broken(void)
{
    return fail("Das Dateisystem ist fehlerhaft, zuerst CHKDSK /F. Nichts ge\x84ndert.");
}
static int ioerr(void)
{
    return fail("Lese-/Schreibfehler. Nichts ge\x84ndert.");
}
static int noroom(void)
{
    return fail("Der neue Platz ist zu klein f\x81r die Umstellung. Bitte weiter vergr\x94\xE1" "ern.");
}
static int full(void)
{
    puts("Das Dateisystem ist schon so gro\xE1 wie m\x94glich.\r\n");
    return 1;
}
static int say(const char *name, unsigned long from, unsigned long to)
{
    puts(name);
    puts(": ");
    put_mb(from);
    puts(" -> ");
    put_mb(to);
    puts("\r\n");
    return testonly;
}

#include "ugrow_fat.c"
#include "ugrow_hpfs.c"
#include "ugrow_ext.c"

void main(void)
{
    char *a;
    int r;

    drive = 0xFFFF;
    DosGetArgs(args);
    for (a = skip(args); *a; a = next_word(a)) {
        if (a[1] == ':' && a[0] != '/')
            drive = (unsigned)(up(a[0]) - 'A');
        else if (a[0] == '/' && up(a[1]) == 'A')
            autom = 1;
        else if (a[0] == '/' && up(a[1]) == 'T')
            testonly = 1;
        else {
            drive = 0xFFFF;
            break;
        }
    }
    if (drive == 0xFFFF) {
        puts("L\x84sst ein Dateisystem auf die Gr\x94\xE1" "e seiner Partition wachsen.\r\n\r\n"
             "UGROW Laufwerk: [/TEST]\r\n\r\n"
             "  /TEST  nur anzeigen, nichts \x84ndern\r\n\r\n"
             "Vorher pr\x81" "fen: CONVERT Laufwerk: /GROW macht beides.\r\n");
        DosExit(4);
    }
    if (DosQFSInfo(drive | QFS_HIDDEN, &fi) ||
        (fi.flags & (FSI_READONLY | FSI_REMOVABLE | FSI_REMOTE)) || fi.bsize != 512)
        DosExit(fail("Das geht nur mit Festplatten-Partitionen."));
    psize = fi.sectors;
    hd = DosOpenDrive(drive, (testonly ? DRV_OPEN_READ : DRV_OPEN_LOCK) | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd))
        DosExit(fail("Das Laufwerk kann nicht gesperrt werden (Dateien ge\x94" "ffnet?)."));
    if (rd_secs(0, boot, 1))
        DosExit(ioerr());
    copy(hdr, boot, 512);
    if (h_ok()) {
        puts("Das Vergr\x94\xE1" "ern wurde unterbrochen");
        if (testonly) {
            puts(".\r\n");
            DosExit(2);
        }
        puts(" und wird jetzt beendet ...\r\n");
        r = j_apply() ? ioerr() : 0;
    } else if ((r = grow_hpfs()) < 0 && (r = grow_ext()) < 0 && (r = grow_fat()) < 0)
        r = fail("Kein FAT, HPFS, ext2 oder ext3 - nichts ge\x84ndert.");
    DosClose(hd);                       /* der Kernel haengt neu ein     */
    if (!r && !testonly)
        puts("Fertig.\r\n");
    DosExit(r);
}

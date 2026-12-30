/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Partitionstabellen lesen, aendern, schreiben (bis 23.12.2026 Teil von
 * task_fdisk.c, seitdem gemeinsam fuer FDISK und CFDISK).
 *
 * Aufbau wie bei MS-DOS: MBR mit bis zu vier Eintraegen, eine erweiterte
 * Partition mit einer Kette von EBRs fuer die logischen Laufwerke. Erste
 * Partition ab Spur 1, alles weitere an Zylindergrenzen. Ein EBR liegt
 * eine Spur vor seinem Laufwerk; bei vorhandenen Laufwerken bleibt er, wo
 * er ist (Linux und neue Windows-Versionen richten an 1 MB aus). Eintraege,
 * die sich nicht aendern, behalten auch ihre CHS-Felder.
 *
 * GPT-Platten (6.7): Tabelle ueber gptlib.c, Partitionen an 1 MB
 * ausgerichtet; keine erweiterte Partition, keine EBRs.
 * 32-Bit-Rechnen ohne Watcom-Hilfsroutinen (mul/div als Inline).
 */
#define FAPI_NO_IMPL                    /* Hilfsroutinen stehen im Programm */
#include "fapi.h"
#include "util.h"
#include "partlib.h"
#ifdef FAPI32                           /* 7.x: dieselbe Quelle (kernel7/) */
#include "mbrcode.h"
#else
#include "../build/mbrcode.h"
#endif

/* ab 440 stehen die Datentraegerkennung von Windows NT und die Tabelle */
#define MBR_LEN 440U

struct part pt[4], lg[MAXLOG];
unsigned nlg, ext = 4, disk, hd, heads, spt, cylsz;
int lg_more, changed, hd_lock_state;
unsigned char sec[512];
unsigned long vol_serial;
struct fapi_diskinfo di;
struct fapi_fsinfo fsi;
char nb[12];
int nopart;
int gpt;
struct gpt gp;
unsigned long gfirst, glast, mbr_secs, raw_secs;
unsigned gnum;

#ifdef FAPI32
unsigned long div32(unsigned long x, unsigned d, unsigned *rem)
{
    if (rem)
        *rem = x % d;
    return x / d;
}
unsigned long mul32(unsigned long a, unsigned b) { return a * b; }
#else
/* 32 Bit durch 16 Bit (x >> 16 < d) -> Rest << 16 | Quotient */
unsigned long divstep(unsigned long x, unsigned d);
#pragma aux divstep = "div bx" __parm [__dx __ax] [__bx] __value [__dx __ax];
/* 16 x 16 -> 32 Bit */
unsigned long mul16(unsigned a, unsigned b);
#pragma aux mul16 = "mul bx" __parm [__ax] [__bx] __value [__dx __ax] __modify [__dx];

unsigned long div32(unsigned long x, unsigned d, unsigned *rem)
{
    unsigned hi = (unsigned)(x >> 16);
    unsigned long t = divstep(((unsigned long)(hi % d) << 16) | (unsigned)x, d);
    if (rem)
        *rem = (unsigned)(t >> 16);
    return ((unsigned long)(hi / d) << 16) | (unsigned)t;
}

unsigned long mul32(unsigned long a, unsigned b)
{
    return (mul16((unsigned)(a >> 16), b) << 16) + mul16((unsigned)a, b);
}
#endif

/* Partition, die AT-DOS selbst nutzt: FAT12/16/32 und HPFS (07h); 5.x
   kennt kein FAT32 */
int is_fat(unsigned char t)
{
    return t == 1 || t == 4 || t == 6 || t == 0x0E || t == 0x07
#if defined(CPU386) || defined(FAPI32)
           || t == 0x0B || t == 0x0C
#endif
           ;
}

int is_ext(unsigned char t) { return t == 5 || t == 0x0F; }

static unsigned long get32(const unsigned char *p)
{
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[3] << 24);
}

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* ---- Platte lesen/schreiben -------------------------------------------- */
int rw(unsigned long lba, int write)
{
    static unsigned long pos;
    pos = lba;                          /* DRV_OPEN_LBA: in Sektoren    */
    if (FAPI_FAILED(DosSeek(hd, &pos)))
        return -1;
    return (write ? DosWrite(hd, sec, 512) : DosRead(hd, sec, 512)) == 512 ? 0 : -1;
}

/* neue Linux-Partition (83h): Anfang, Superblock und 64 KB leeren - nur
   eine leere 83h bekommt beim Start einen Buchstaben fuer FORMAT /FS:EXT2 */
void wipe83(unsigned long start, unsigned char type)
{
    unsigned i;
    if (type != 0x83)
        return;
    for (i = 0; i < 512; i++)
        sec[i] = 0;
    rw(start, 1);
    rw(start + 2, 1);
    rw(start + 128, 1);
}

/* In den Tabellen stehen Sektoren der Platte, hier zaehlt alles zu 512 */
#ifdef FAPI32
#define IN(v)     ((unsigned long)(v) << gpt_ss)
#define OUT(v)    ((unsigned long)(v) >> gpt_ss)
#else
#define gpt_ss    0
#define IN(v)     (v)
#define OUT(v)    (v)
#endif

/* LBA -> CHS-Feld (3 Byte); ueber 1023 Zylindern die Grenzwerte */
static void chs(unsigned char *p, unsigned long lba)
{
    unsigned s, h;
    unsigned long c = div32(div32(lba, spt, &s), heads, &h);
    if (c > 1023) {
        c = 1023;
        h = heads - 1;
        s = spt - 1;
    }
    p[0] = (unsigned char)h;
    p[1] = (unsigned char)((s + 1) | ((c >> 2) & 0xC0));
    p[2] = (unsigned char)c;
}

static void set_entry(unsigned char *e, unsigned char boot, unsigned char type,
                      unsigned long rel, unsigned long abs, unsigned long size)
{
    unsigned i;
    if (type && e[4] == type && get32(e + 8) == OUT(rel) && get32(e + 12) == OUT(size)) {
        e[0] = boot;                    /* unveraendert: CHS bleibt      */
        return;
    }
    for (i = 0; i < 16; i++)
        e[i] = 0;
    if (!type)
        return;
    e[0] = boot;
    chs(e + 1, abs);
    e[4] = type;
    chs(e + 5, abs + size - 1);
    put32(e + 8, OUT(rel));
    put32(e + 12, OUT(size));
}

/* Beginnt das Medium gleich mit einem Dateisystem (viele Sticks), stehen
   an der Stelle der Partitionstabelle Code, Text oder Nullen */
static int no_table(void)
{
    static const char ex[] = "EXFAT   ", nt[] = "NTFS    ";
    unsigned i, x = 0, n = 0;
    unsigned char *e, any = 0;
    if (sec[0] != 0xEB && sec[0] != 0xE9)
        return 0;
    for (i = 0; i < 8; i++) {
        x += sec[3 + i] == ex[i];
        n += sec[3 + i] == nt[i];
    }
    if (x == 8 || n == 8)
        return 1;
    if (sec[11] || sec[12] != 2 << gpt_ss || !sec[13] || !sec[16] || sec[16] > 2 || sec[21] < 0xF0)
        return 0;
    for (i = 0, e = sec + 0x1BE; i < 4; i++, e += 16) {
        if (e[0] & 0x7F)
            return 1;
        if (e[4] && (!get32(e + 8) || !get32(e + 12) || get32(e + 8) >= raw_secs))
            return 1;
        any |= e[4];
    }
    return !any;
}

int load_disk(void)
{
    unsigned i, mh = 0, ms = 0, empty = 0;
    unsigned long ebr, next;
    unsigned char *e;

    nlg = 0;
    ext = 4;
    lg_more = 0;
    for (i = 0; i < 4; i++)             /* unlesbar: nicht die der vorigen */
        pt[i].type = pt[i].boot = 0;
    gpt = GPT_NONE;
    raw_secs = di.sectors;
    if (rw(0, 0))
        return -1;
    nopart = no_table();
    for (i = 0; i < 4; i++) {
        e = sec + 0x1BE + 16 * i;
        if (nopart || sec[510] != 0x55 || sec[511] != 0xAA) {
            pt[i].type = 0;
            continue;
        }
        pt[i].boot = e[0];
        pt[i].type = e[4];
        pt[i].start = IN(get32(e + 8));
        pt[i].size = IN(get32(e + 12));
        if (!pt[i].type)
            continue;
        if (e[5] != 0xFF) {             /* Geometrie aus den Endwerten, */
            if (e[5] > mh) mh = e[5];   /* FFh = "nicht angegeben"      */
            if ((e[6] & 0x3F) > ms) ms = e[6] & 0x3F;
        }
        if (is_ext(pt[i].type) && ext == 4)
            ext = i;
    }
#ifdef FAPI32
    if (gpt_ss) {                       /* dort muss jede Spur passen   */
        heads = 64;
        spt = 32;
    } else
#endif
    if (di.heads && di.spt) {           /* Geometrie des BIOS (wie FreeDOS
                                           und MS-DOS per INT 13h/08h)  */
        heads = di.heads;
        spt = di.spt;
    } else if (ms && mh) {              /* sonst aus vorhandenen Eintraegen */
        heads = mh + 1;
        spt = ms;
    } else if (di.sectors <= 1032192UL) {   /* 1024 x 16 x 63           */
        heads = 16;
        spt = 63;
    } else {
        heads = 255;
        spt = 63;
    }
    cylsz = heads * spt;
    if (di.heads && !gpt_ss) {          /* wie MS-DOS nur ganze Zylinder
                                           bis zum letzten des BIOS -
                                           dahinter liest MS-DOS per INT 13h
                                           nicht (angebrochener Zylinder am
                                           Ende, rsv = fehlende ganze)    */
        unsigned long c = 0;
        while (di.sectors - c >= cylsz)
            c += cylsz;
        for (i = 0; i < di.rsv && c >= cylsz; i++)
            c -= cylsz;
        di.sectors = c;
    }
    mbr_secs = di.sectors;
    if (rw(0, 0))
        return -1;
    gpt = gpt_open(&gp, hd, sec, raw_secs);
    if (gpt == GPT_OK || gpt == GPT_BIG) {
        di.sectors = raw_secs;
        cylsz = 2048;                   /* Ausrichtung an 1 MB           */
        gfirst = gp.first;
        glast = gp.last;
        gnum = gp.n;
        for (i = 0; i < 4; i++)
            pt[i].type = pt[i].boot = 0;
        ext = 4;
        for (i = 0; i < gp.n; i++) {
            if (!gpt_get(&gp, i))
                continue;
            if (!gp.size)               /* hinter 2 TB                   */
                gpt = GPT_BIG;
            else if (nlg == MAXLOG)
                lg_more = 1;
            else {
                lg[nlg].ebr = i;
                lg[nlg].boot = gp.boot;
                lg[nlg].type = gp.type;
                lg[nlg].start = gp.start;
                lg[nlg].size = gp.size;
                nlg++;
            }
        }
        return 0;
    }
    if (ext < 4) {                      /* Kette der logischen Laufwerke */
        ebr = pt[ext].start;
        while (!rw(ebr, 0) && sec[510] == 0x55 && sec[511] == 0xAA) {
            e = sec + 0x1BE;
            if (e[4] && get32(e + 12)) {
                if (nlg == MAXLOG) {
                    lg_more = 1;
                    break;
                }
                lg[nlg].ebr = ebr;
                lg[nlg].boot = e[0];
                lg[nlg].type = e[4];
                lg[nlg].start = ebr + IN(get32(e + 8));
                lg[nlg].size = IN(get32(e + 12));
                /* der erste EBR liegt fest am Anfang der erweiterten
                   Partition; rueckt das Laufwerk in der Kette nach hinten,
                   kommt sein EBR eine Spur davor */
                if (!nlg && lg[nlg].start >= ebr + spt)
                    lg[nlg].ebr = lg[nlg].start - spt;
                nlg++;
            } else if (++empty > 64) {  /* Kette im Kreis ohne Laufwerk */
                lg_more = 1;
                break;
            }
            e += 16;
            next = IN(get32(e + 8));
            if (!is_ext(e[4]) || !next || pt[ext].start + next == ebr)
                break;
            ebr = pt[ext].start + next;
        }
    }
    return 0;
}

int write_mbr(void)
{
    unsigned i;
    if (lg_more || nopart || rw(0, 0))
        return -1;
    if (sec[510] != 0x55 || sec[511] != 0xAA)   /* leere Platte: Startcode */
        for (i = 0; i < 510; i++)
            sec[i] = i < MBR_LEN ? mbr_code[i] : 0;
    for (i = 0; i < 4; i++)
        set_entry(sec + 0x1BE + 16 * i, pt[i].boot, pt[i].type, pt[i].start,
                  pt[i].start, pt[i].size);
    sec[510] = 0x55;
    sec[511] = 0xAA;
    changed = 1;
    return rw(0, 1);
}

/* Eintrag i der GPT nach lg[]; Unveraendertes bleibt samt Name, Kennung
   und Merkmalen, wer Anfang oder Groesse wechselt, ist eine neue Partition */
static void gpt_entry(unsigned i, unsigned char *e)
{
    unsigned k, n;
    for (k = 0; k < nlg && lg[k].ebr != i; k++)
        ;
    if (k == nlg || get32(e + GE_START) != OUT(lg[k].start) ||
        get32(e + GE_END) != OUT(lg[k].start + lg[k].size) - 1) {
        for (n = 0; n < gp.esize; n++)
            e[n] = 0;
        if (k == nlg)
            return;
        gpt_guid(e + GE_GUID);
        gpt_put32(e + GE_START, OUT(lg[k].start));
        gpt_put32(e + GE_END, OUT(lg[k].start + lg[k].size) - 1);
    }
    gpt_kind(e, lg[k].type);            /* GT_OTHER laesst die Art stehen */
    e[GE_ATTR] = (unsigned char)((e[GE_ATTR] & ~GA_BOOT) | (lg[k].boot ? GA_BOOT : 0));
}

int write_gpt(void)
{
    unsigned i;
    unsigned char *e = sec + 0x1BE;
    if (lg_more)
        return -1;
    changed = 1;
    if (gp.state != GPT_OK) {           /* bisher MBR: neue Tabelle      */
        if (gpt_make(&gp, hd, sec, raw_secs) || gpt_put(&gp, gpt_entry) || rw(0, 0))
            return -1;
        for (i = 0; i < 512; i++)       /* Schutz-MBR: ein Eintrag EEh    */
            if (i < 440 || i >= 0x1BE)  /* ueber die ganze Platte         */
                sec[i] = i < 440 ? gpt_code[i] : 0;
        e[2] = 2;
        e[4] = GPT_PROT;
        e[5] = e[6] = e[7] = 0xFF;
        e[8] = 1;
        put32(e + 12, OUT(raw_secs) - 1);
        sec[510] = 0x55;
        sec[511] = 0xAA;
        return rw(0, 1);
    }
    return gpt_put(&gp, gpt_entry);
}

int leave_gpt(void)
{
    return gp.state == GPT_NONE ? 0 : gpt_kill(&gp);
}

/* EBR-Kette aus lg[] neu schreiben; der erste EBR liegt immer am Anfang
   der erweiterten Partition */
int write_ebrs(void)
{
    unsigned i, k;
    unsigned long e;
    if (ext == 4)
        return 0;
    if (lg_more)
        return -1;
    for (i = 0; i == 0 || i < nlg; i++) {
        e = i == 0 ? pt[ext].start : lg[i].ebr;
        if (rw(e, 0) || sec[510] != 0x55 || sec[511] != 0xAA)
            for (k = 0; k < 512; k++)
                sec[k] = 0;
        for (k = 0; k < 510; k++)       /* Eintraege 1 und 2 bleiben zum */
            if (k < 0x1BE || k >= 0x1DE)        /* Vergleich (set_entry) */
                sec[k] = 0;
        if (i < nlg)
            set_entry(sec + 0x1BE, lg[i].boot, lg[i].type, lg[i].start - e, lg[i].start, lg[i].size);
        else
            set_entry(sec + 0x1BE, 0, 0, 0, 0, 0);
        if (i + 1 < nlg)
            set_entry(sec + 0x1CE, 0, 5, lg[i + 1].ebr - pt[ext].start, lg[i + 1].ebr,
                      lg[i + 1].start + lg[i + 1].size - lg[i + 1].ebr);
        else
            set_entry(sec + 0x1CE, 0, 0, 0, 0, 0);
        sec[510] = 0x55;
        sec[511] = 0xAA;
        if (rw(e, 1))
            return -1;
    }
    changed = 1;
    return 0;
}

/* Zahl rechtsbuendig in w Stellen nach nb */
char *ns(unsigned long v, int w)
{
    char t[11];
    int n = 0, i = 0;
    do {
        unsigned r;
        v = div32(v, 10, &r);
        t[n++] = (char)('0' + r);
    } while (v && n < 10);
    while (w > n && i < 10) {
        nb[i++] = ' ';
        w--;
    }
    while (n)
        nb[i++] = t[--n];
    nb[i] = 0;
    return nb;
}

/* Bezeichnung und Dateisystem aus dem Bootsektor der Partition */
void vol_info(unsigned long start, char *label, char *sys)
{
    unsigned i, o;
    vol_serial = 0;
    scopy(label, "", 12);
    scopy(sys, "UNBEKANNT", 10);
    if (rw(start, 0) || sec[510] != 0x55 || sec[511] != 0xAA ||
        sec[11] != 0 || sec[12] != 2)   /* 512 Byte je Sektor           */
        return;
    if (sec[0x26] == 0x28 && sec[0x36] == 'H' && sec[0x37] == 'P') {
        vol_serial = get32(sec + 0x27);
        for (i = 0; i < 11; i++)        /* HPFS: Kennung 28h wie OS/2   */
            label[i] = sec[0x2B + i];
        label[11] = 0;
        for (i = 11; i > 0 && label[i - 1] == ' '; i--)
            label[i - 1] = 0;
        if (label[0] == 'N' && label[1] == 'O' && label[2] == ' ')
            label[0] = 0;               /* "NO NAME"                    */
        scopy(sys, "HPFS", 10);
        return;
    }
    if (sec[0x36] == 'E' && sec[0x37] == 'X')   /* Startblock auf ext2: */
        return;                         /* zaehlt der Superblock        */
    /* erweiterter BPB: FAT12/16 bei 26h, FAT32 (Sektoren je FAT 16 Bit
       = 0) bei 42h - Bezeichnung und Dateisystem liegen dort 1Ch weiter */
    o = !sec[0x16] && !sec[0x17] && sec[0x42] == 0x29 ? 0x1C : 0;
    if (sec[0x26 + o] == 0x29) {
        vol_serial = get32(sec + 0x27 + o);
        for (i = 0; i < 11; i++)
            label[i] = sec[0x2B + o + i];
        label[11] = 0;
        for (i = 11; i > 0 && label[i - 1] == ' '; i--)
            label[i - 1] = 0;
        if (label[0] == 'N' && label[1] == 'O' && label[2] == ' ')
            label[0] = 0;               /* "NO NAME"                    */
        for (i = 0; i < 8 && sec[0x36 + o + i] != ' '; i++)
            sys[i] = sec[0x36 + o + i];
        sys[i] = 0;
    } else if (sec[3] == 'N' && sec[4] == 'T' && sec[5] == 'F' && sec[6] == 'S')
        scopy(sys, "NTFS", 10);         /* hat dort auch keine FAT        */
    else if (o == 0 && !sec[0x16] && !sec[0x17])
        scopy(sys, "FAT32", 10);
    else
        scopy(sys, "FAT", 10);
}

/* Laufwerksbuchstabe der Partition auf der Platte in Arbeit (Startsektor
   und Groesse wie bei DosQFSInfo), 0 = keiner */
char letter(unsigned long start, unsigned long size)
{
    unsigned d;
    for (d = 2; d < 25; d++)
        if (DosQFSInfo(d, &fsi) == 0 && fsi.hidden == start && fsi.sectors == size &&
            (!fsi.disk || fsi.disk == disk + 1))
            return (char)('A' + d);
    return 0;
}

/* ---- Freier Platz ------------------------------------------------------ */
unsigned long align_up(unsigned long lba)
{
    unsigned r;
    unsigned long q = div32(lba, cylsz, &r);
    if (!r)
        return lba;
    q = mul32(q + 1, cylsz);
    return q < lba ? lba : q;           /* ueber 2 TB hinaus             */
}

/* Ende einer Partition fuer fs: FAT darf durch das Runden auf den Zylinder
   nicht ueber seine 2 GB kommen, sonst lehnt FORMAT sie ab */
unsigned long fat_end(int fs, unsigned long start, unsigned long end)
{
    while (fs == FS_FAT && end - start > FAT_MAX)
        end -= cylsz;
    return end;
}

/* Bereich i als belegt: MBR-Eintrag bzw. logisches Laufwerk samt EBR */
static int used(int log, unsigned i, unsigned long *a, unsigned long *b)
{
    if (i >= (log || gpt ? nlg : 4U))
        return 0;
    if (gpt) {
        *a = lg[i].start;
        *b = lg[i].start + lg[i].size;
    } else if (log) {
        *a = lg[i].ebr;
        *b = lg[i].start + lg[i].size;
    } else {
        *a = pt[i].type ? pt[i].start : 0;
        *b = pt[i].type ? pt[i].start + pt[i].size : 0;
    }
    return 1;
}

unsigned long next_gap(int log, unsigned long *pos, unsigned long *start)
{
    unsigned long lo = spt, hi = di.sectors, p, nx, a, b;   /* ab Spur 1  */
    unsigned i;
    if (log) {
        if (ext == 4)
            return 0;
        lo = pt[ext].start;
        hi = lo + pt[ext].size;
    } else if (gpt) {
        lo = gfirst;
        hi = glast + 1;
    }
    p = *pos > lo ? *pos : lo;
    while (p < hi) {
        for (i = 0; used(log, i, &a, &b); i++)
            if (a <= p && b > p) {      /* belegt: dahinter weiter      */
                p = b;
                i = (unsigned)-1;       /* noch einmal von vorn         */
            }
        nx = hi;                        /* naechster belegter Anfang    */
        for (i = 0; used(log, i, &a, &b); i++)
            if (a > p && b > a && a < nx)
                nx = a;
        a = p == lo && !gpt ? p : align_up(p);
        p = nx;
        if (nx > a && nx - a >= (log ? spt + cylsz : cylsz)) {
            *pos = p;
            *start = a;
            return nx - a;
        }
    }
    *pos = hi;
    return 0;
}

unsigned long best_gap(int log, unsigned long *start)
{
    unsigned long pos = 0, best = 0, n, a;
    *start = 0;
    while ((n = next_gap(log, &pos, &a)) != 0)
        if (n > best) {
            best = n;
            *start = a;
        }
    return best;
}

static void cp_part(struct part *d, const struct part *s)
{
    unsigned i;
    for (i = 0; i < sizeof(*d); i++)
        ((char *)d)[i] = ((const char *)s)[i];
}

int add_logical(unsigned long e, unsigned long end, unsigned char type)
{
    unsigned i, k;
    if (nlg == MAXLOG)
        return -1;
    for (i = 0; i < nlg && lg[i].start < e; i++)
        ;                               /* Reihenfolge wie auf der Platte */
    for (k = nlg++; k > i; k--)
        cp_part(&lg[k], &lg[k - 1]);
    lg[i].boot = 0;
    lg[i].type = type;
    lg[i].ebr = e;
    lg[i].start = e + spt;
    lg[i].size = end - lg[i].start;
    return (int)i;
}

int add_gpt(unsigned long a, unsigned long n, unsigned char type)
{
    unsigned i, k;
    if (nlg == MAXLOG)
        return -1;
    for (i = 0; i < gnum; i++) {        /* erster freier Platz           */
        for (k = 0; k < nlg && lg[k].ebr != i; k++)
            ;
        if (k == nlg)
            break;
    }
    if (i == gnum)
        return -1;
    lg[nlg].boot = 0;
    lg[nlg].type = type;
    lg[nlg].ebr = i;
    lg[nlg].start = a;
    lg[nlg].size = n;
    return (int)nlg++;
}

void del_logical(unsigned n)
{
    for (nlg--; n < nlg; n++)
        cp_part(&lg[n], &lg[n + 1]);
}

/* Typ nach gewaehltem Dateisystem: HPFS 07h, FAT32 wie Windows 98 (0Bh
   innerhalb der ersten 1024 Zylinder, sonst 0Ch = LBA), FAT nach Groesse */
unsigned char fat_type(int fs, unsigned long size, unsigned long end)
{
    if (gpt)                            /* Dateisystem: Bootsektor       */
        return fs == FS_EXT2 ? GT_LINUX : GT_DATA;
    if (fs == FS_HPFS)
        return 0x07;
    if (fs == FS_EXT2)
        return 0x83;
    if (fs == FS_FAT32)
        return end > ((unsigned long)cylsz << 10) ? 0x0C : 0x0B;
    return size < 32680UL ? 0x01 : size < 65536UL ? 0x04 : 0x06;
}

unsigned char ext_type(unsigned long end)
{
#if defined(CPU386) || defined(FAPI32)
    if (end > ((unsigned long)cylsz << 10))
        return 0x0F;
#endif
    end = end;
    return 0x05;
}

/* Startcode im MBR ist der von AT-DOS (kennt logische Laufwerke; GPT-
   Platten haben ihren eigenen, boot/gptmbr.asm)? */
int own_mbr(void)
{
    unsigned i;
    if (rw(0, 0))
        return 0;
    for (i = 0; i < MBR_LEN; i++)
        if (sec[i] != (gpt ? gpt_code[i] : mbr_code[i]))
            return 0;
    return 1;
}

int put_code(void)
{
    unsigned i;
    if (nopart || rw(0, 0))
        return -1;
    if (sec[510] != 0x55 || sec[511] != 0xAA)
        for (i = 446; i < 510; i++)     /* leere Platte: leere Tabelle  */
            sec[i] = 0;
    for (i = 0; i < MBR_LEN; i++)
        sec[i] = gpt ? gpt_code[i] : mbr_code[i];
    sec[510] = 0x55;
    sec[511] = 0xAA;
    changed = 1;
    return rw(0, 1);
}

/* Zahl der Festplatten. USBSTOR.SYS haelt Plaetze fuer Sticks frei; sie
   stehen hinter den Platten und zaehlen erst, wenn ein Stick steckt. */
unsigned count_disks(void)
{
    unsigned n, k = 0;

    for (n = 2; n < 26; n++)            /* neue Sticks bemerken (hot_scan) */
        DosQFSInfo(n, &fsi);
    for (n = 0; DosDiskInfo(n, &di) == 0; n++)
        if (di.sectors)
            k = n + 1;
    return k;
}

void close_disk(void)
{
    if (hd)
        DosClose(hd);
    hd = 0;
}

int open_disk(unsigned n, int lock)
{
    close_disk();
    if (DosDiskInfo(n, &di) != 0)
        return -1;
#ifdef FAPI32
    for (gpt_ss = 0; di.bsize > 512U << gpt_ss; gpt_ss++)
        ;
#endif
    hd = DosOpenDisk(n, (lock == 2 ? DRV_OPEN_TABLE : lock ? DRV_OPEN_LOCK :
                         DRV_OPEN_READ) | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd)) {
        hd = 0;
        return -2;
    }
    hd_lock_state = lock;
    disk = n;
    return load_disk() ? -3 : 0;
}

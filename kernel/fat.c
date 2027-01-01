/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - IFS-Treiber FAT (12 und 16 Bit) und IFS-Verteiler
 *
 * Seit 6.0 im zweiten Codesegment (KTEXT2, Platz fuer FAT32): Einspruenge
 * fern, Kernelhilfen ueber k2.h.
 *
 * Wie bei OS/2 steckt FAT fest im Kernel. Ein Laufwerk ist eine Partition
 * (oder eine Diskette ab Sektor 0) auf einem Blockgeraet. Sektornummern
 * sind 32 Bit breit, Multiplikationen mit der Clustergroesse laufen ueber
 * Schiebeoperationen, damit Watcom keine 32-Bit-Hilfsroutinen braucht.
 *
 * Schreiben: Daten und Verzeichniseintraege gehen sofort auf den
 * Datentraeger. Nur die FAT liegt waehrend einer Operation im Cache
 * (2 Sektoren) und wird am Ende jeder Operation in alle FAT-Kopien
 * geschrieben (fat_flush). Nach jedem FAPI-Aufruf ist das Dateisystem
 * damit in sich stimmig; die Dateigroesse im Verzeichnis kommt wie bei
 * MS-DOS erst beim Schliessen.
 *
 * Achtung DMABUF: Zeiger auf Verzeichniseintraege (dir_entry) zeigen in den
 * gemeinsamen Sektorpuffer und gelten nur bis zum naechsten Plattenzugriff.
 */
#include "kern.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "task.h"                       /* cp_tab: Sitzung des Tasks     */
#include "k2.h"                         /* zuletzt: lenkt Kernelhilfen um */

struct volume vol[NDRIVE];
char ifs_orig[IFS_NAMELEN];             /* siehe ifs.h                    */
unsigned char lfn_cfg;                  /* LONGNAMES=                     */

static unsigned char __far *dma(void)
{
    return MK_FP(DMABUF, 0);
}

static unsigned rd16(unsigned off)
{
    unsigned char __far *b = dma();
    return b[off] | ((unsigned)b[off + 1] << 8);
}

static unsigned long rd32(unsigned off)
{
    return rd16(off) | ((unsigned long)rd16(off + 2) << 16);
}

static unsigned long shl(unsigned long v, unsigned n)
{
    while (n--)
        v <<= 1;
    return v;
}

static unsigned long shr(unsigned long v, unsigned n)
{
    while (n--)
        v >>= 1;
    return v;
}

/* ---- FAT: zwei aufeinanderfolgende Sektoren im Cache, weil ein
        12-Bit-Eintrag ueber die Sektorgrenze reichen kann; Aenderungen
        bleiben bis fat_flush() im Cache ------------------------------------ */
#define FAT_END 0xFFFF
static unsigned char fcache[1024];
static int           fc_drive = -1;
static unsigned      fc_sec;            /* Sektor relativ zum FAT-Anfang  */
static unsigned char fc_dirty;
static int           ferr;              /* erster Schreibfehler der Operation */

/* geaenderte FAT-Sektoren in alle Kopien schreiben */
static int fat_flush_fat(void)
{
    struct volume *v;
    unsigned long lba;
    unsigned k, i;
    int rc;

    if (fc_drive < 0 || !fc_dirty)
        return 0;
    v = &vol[fc_drive];
    fc_dirty = 0;
    for (k = 0, lba = v->fat_lba + fc_sec; k < v->nfats; k++, lba += v->spf)
        for (i = 0; i < 2 && fc_sec + i < v->spf; i++) {
            far_copy(DMABUF, 0, KDATA, (unsigned)fcache + (i << 9), 512);
            rc = blk_write(v->blk, lba + i);
            if (rc) {
                if (!ferr)
                    ferr = rc < -1 ? rc : IFS_ERR;  /* -2 WP, -3 voll (Loop) */
                fc_drive = -1;          /* Cache stimmt nicht mehr      */
                return -1;
            }
        }
    return 0;
}

/* ... und den Spurpuffer der Diskette: nach jeder Operation stimmig */
static int fat_flush(void)
{
    int rc = fat_flush_fat(), r2 = fd_sync();
    if (r2) {
        if (!ferr)
            ferr = r2 == -2 ? IFS_WP : IFS_ERR;
        rc = -1;
    }
    return rc;
}

static int fat_load(int d, unsigned sec)
{
    struct volume *v = &vol[d];
    if (fc_drive == d && fc_sec == sec)
        return 0;
    if (fat_flush())
        return -1;
    fc_drive = -1;
    if (blk_read(v->blk, v->fat_lba + sec))
        return -1;
    far_copy(KDATA, (unsigned)fcache, DMABUF, 0, 512);
    if (sec + 1 < v->spf) {
        if (blk_read(v->blk, v->fat_lba + sec + 1))
            return -1;
        far_copy(KDATA, (unsigned)fcache + 512, DMABUF, 0, 512);
    }
    fc_drive = d;
    fc_sec = sec;
    return 0;
}

static int valid(struct volume *v, unsigned c)
{
    return c >= 2 && c < v->clusters + 2;
}

/* Lage eines Eintrags: Sektor relativ zur FAT, Byte im Cache */
static void fat_pos(struct volume *v, unsigned c, unsigned *sec, unsigned *off)
{
    unsigned o;
    if (v->fat16) {
        *sec = c >> 8;
        *off = (c & 255) * 2;
    } else {
        o = c + (c >> 1);
        *sec = o >> 9;
        *off = o & 511;
    }
}

/* roher FAT-Eintrag; bei Lesefehler ein "defekt"-Wert, nie 0 */
static unsigned fat_raw(int d, unsigned c)
{
    struct volume *v = &vol[d];
    unsigned sec, off, val;

    fat_pos(v, c, &sec, &off);
    if (fat_load(d, sec))
        return 0xFFF7;
    val = fcache[off] | ((unsigned)fcache[off + 1] << 8);
    if (!v->fat16)
        val = (c & 1) ? val >> 4 : val & 0xFFF;
    return val;
}

static unsigned next_cluster(int d, unsigned c)
{
    unsigned val = fat_raw(d, c);
    return valid(&vol[d], val) ? val : FAT_END;
}

/* n Schritte in der Kette weiter; bei FAT16 innerhalb eines FAT-Sektors
   ohne Umweg ueber next_cluster (Programme laden heisst vor allem:
   Dateizeiger kreuz und quer, auf dem 286 ein Viertel der Startzeit) */
static unsigned fat_walk(int d, unsigned c, unsigned n)
{
    struct volume *v = &vol[d];
    unsigned top = v->clusters + 2, s;
    while (n) {
        if (!valid(v, c))
            return FAT_END;
        if (!v->fat16) {
            c = next_cluster(d, c);
            n--;
            continue;
        }
        s = c >> 8;
        if (fat_load(d, s))
            return FAT_END;
        do {
            c = ((unsigned *)fcache)[c & 255];
        } while (--n && (c >> 8) == s && c >= 2 && c < top);
    }
    return valid(v, c) ? c : FAT_END;
}

static void fat_set(int d, unsigned c, unsigned val)
{
    struct volume *v = &vol[d];
    unsigned sec, off, old;

    if (v->nfree_ok) {                  /* Zaehler freier Cluster mitfuehren */
        old = fat_raw(d, c);
        if (old == 0 && val != 0)
            v->nfree--;
        else if (old != 0 && val == 0)
            v->nfree++;
    }
    fat_pos(v, c, &sec, &off);
    if (fat_load(d, sec)) {
        if (!ferr)
            ferr = IFS_ERR;
        return;
    }
    if (v->fat16) {
        fcache[off] = (unsigned char)val;
        fcache[off + 1] = (unsigned char)(val >> 8);
    } else if (c & 1) {
        fcache[off] = (unsigned char)((fcache[off] & 0x0F) | ((val & 0x0F) << 4));
        fcache[off + 1] = (unsigned char)(val >> 4);
    } else {
        fcache[off] = (unsigned char)val;
        fcache[off + 1] = (unsigned char)((fcache[off + 1] & 0xF0) | ((val >> 8) & 0x0F));
    }
    fc_dirty = 1;
}

/* belegte Cluster ab c (gueltig) am Stueck, soweit die geladenen FAT-
   Sektoren reichen, hoechstens max. Ueber fat_raw kostete jeder rund 250
   Takte: Setups schreiben eine INI-Datei hundertmal neu, und jedes Mal lief
   die Suche von der eben freigegebenen Stelle durch alles Belegte dahinter
   (386DX/40, 80 MB belegt: 0,1 s je Schreiben, 31.12.2026). 0 = c ist frei,
   FAT12 oder nicht lesbar: der Rufer sieht selbst nach */
static unsigned fat_belegt(int d, unsigned c, unsigned max)
{
    struct volume *v = &vol[d];
    unsigned __far *q;
    unsigned sec, off, n, k;

    if (!v->fat16)
        return 0;
    fat_pos(v, c, &sec, &off);
    if (fat_load(d, sec))
        return 0;
    n = (sec + 1 < v->spf ? 1024 : 512) - off;  /* zwei Sektoren geladen */
    n >>= 1;
    if (max > v->clusters + 2 - c)
        max = v->clusters + 2 - c;
    if (n > max)
        n = max;
    q = (unsigned __far *)(fcache + off);
    for (k = 0; k < n && q[k]; k++)
        ;
    return k;
}

/* freien Cluster belegen und an prev haengen (0 = neue Kette); 0 = voll */
static unsigned alloc_cluster(int d, unsigned prev)
{
    struct volume *v = &vol[d];
    unsigned n, c = v->hint;
    unsigned k;

    if (ferr || !loop_room(v->blk))     /* DriveSpace: Container voll    */
        return 0;
    for (n = 0; n < v->clusters; n++, c++) {
        if (!valid(v, c))
            c = 2;
        if ((k = fat_belegt(d, c, v->clusters - n)) != 0) {
            n += k - 1;
            c += k - 1;
            continue;
        }
        if (fat_raw(d, c) == 0) {
            fat_set(d, c, v->fat16 ? 0xFFFF : 0x0FFF);
            if (prev)
                fat_set(d, prev, c);
            v->hint = c + 1;
            return ferr ? 0 : c;
        }
    }
    return 0;
}

static void dir_cache_reset(void);

/* Kette ab c freigeben */
static void free_chain(int d, unsigned c)
{
    struct volume *v = &vol[d];
    unsigned n, guard = 0;

    while (valid(v, c) && guard++ < v->clusters) {
        n = fat_raw(d, c);
        fat_set(d, c, 0);
        if (c < v->hint)
            v->hint = c;
        c = n;
    }
    dir_cache_reset();
}

static unsigned long clus_lba(struct volume *v, unsigned c)
{
    return v->data_lba + shl((unsigned long)(c - 2), v->spc_shift);
}

/* ---- Einhaengen -------------------------------------------------------- */
/* FAT16: FAT[1] Bit 15 = sauber abgemeldet (wie Windows 95/NT; MS-DOS
   ignoriert es). Beim ersten Schreiben loeschen, beim Herunterfahren
   setzen. Beim Start prueft COMMAND /P Laufwerke ohne das Bit. */
#define CLEAN_BIT 0x8000

static const char ea_n83[11];
static void lfn_mode(int d);
static int __far fat_mount(int d)
{
    struct volume *v = &vol[d];
    unsigned bps, reserved, nfats, spf, spc, n;
    unsigned long total, cl;

    if (blk_read(v->blk, v->start))
        return -1;
    if (rd16(510) != 0xAA55 && dma()[0] != 0xEB && dma()[0] != 0xE9)
        return -1;                      /* wie MS-DOS: Sprung genuegt (alte
                                           Kopierprogramme wie DUPLICAT
                                           schreiben kein 55AAh)          */
    bps      = rd16(11);
    spc      = dma()[13];
    reserved = rd16(14);
    nfats    = dma()[16];
    v->rootents = rd16(17);
    total    = rd16(19);
    spf      = rd16(22);
    if (total == 0)
        total = rd32(32);
    if (bps != 512 || spf == 0 || nfats == 0 || nfats > 2 || spc == 0 || spc > 64)
        return -1;                              /* FAT32 hat spf == 0   */
    for (n = 0; (1U << n) < spc; n++)
        ;
    if ((1U << n) != spc)
        return -1;
    v->spc = (unsigned char)spc;
    v->nfats = (unsigned char)nfats;
    v->spf = spf;
    v->hint = 2;
    v->nfree_ok = 0;
    v->spc_shift = (unsigned char)n;
    v->sectors  = total;
    v->fat_lba  = v->start + reserved;
    v->root_lba = v->fat_lba + nfats * spf;
    v->data_lba = v->root_lba + (v->rootents + 15) / 16;
    cl = shr(total - (v->data_lba - v->start), n);
    if (cl >= 65525UL)
        return -1;                              /* waere FAT32          */
    v->clusters = (unsigned)cl;
    v->fat16 = cl >= 4085;
    v->in_use = 0;
    v->was_dirty = 0;
    if (v->fat16 && !IS_FLOPPY(v->blk) && !IS_REM(v->blk) &&
        blk_read(v->blk, v->fat_lba) == 0)
        v->was_dirty = !(rd16(2) & CLEAN_BIT);  /* FAT[1] Bit 15        */
    lfn_mode(d);
    return 0;
}

/* ---- Verzeichnisse ----------------------------------------------------- */
/* zuletzt benutzter Cluster beim fortlaufenden Lesen eines Verzeichnisses */
static int lc_drive = -1;
static unsigned lc_dir, lc_n, lc_clus;
static unsigned long de_lba;            /* Sektor des letzten dir_entry()  */
static unsigned char de_err;            /* ... war nicht lesbar (kein Ende) */

static void ea_forget(int d);
static void dn_change(void);
static signed char rd_drive;
static void dir_cache_reset(void)
{
    int d;
    dn_change();
    rd_drive = -1;
    lc_drive = -1;
    for (d = 0; d < NDRIVE; d++)        /* EA-Datei/Namen neu lesen       */
        ea_forget(d);
}

/* i-ter Eintrag des Verzeichnisses ab Cluster dc (0 = Stamm) im DMA-Puffer */
static unsigned char __far *dir_entry(int d, unsigned dc, unsigned i)
{
    struct volume *v = &vol[d];
    unsigned epc, n, c, k;

    de_err = 0;
    if (dc == 0) {
        if (i >= v->rootents)
            return 0;
        de_lba = v->root_lba + (i >> 4);
        if (blk_read(v->blk, de_lba)) {
            de_err = 1;
            return 0;
        }
        return dma() + ((i & 15) << 5);
    }
    if (!valid(v, dc) || i >= 0xFFF0)   /* kaputter Eintrag: laege ausser-
                                           halb der Partition; FFF0h: Kette
                                           im Kreis, sonst liefe i um     */
        return 0;
    epc = (unsigned)v->spc * 16;
    n = i / epc;
    if (lc_drive == d && lc_dir == dc && lc_n <= n) {
        c = lc_clus;                            /* fortlaufend weiter   */
        k = lc_n;
    } else {
        c = dc;
        k = 0;
    }
    for (; k < n; k++) {
        c = next_cluster(d, c);
        if (c == FAT_END)
            return 0;
    }
    lc_drive = d; lc_dir = dc; lc_n = n; lc_clus = c;
    de_lba = clus_lba(v, c) + ((i % epc) >> 4);
    if (blk_read(v->blk, de_lba)) {
        de_err = 1;
        return 0;
    }
    return dma() + ((i & 15) << 5);
}

/* 0 = Ende, 1 = Datei/Ordner, 2 = ueberspringen */
static int kind(unsigned char __far *e)
{
    if (e[0] == 0)
        return 0;
    if (e[0] == 0xE5 || e[11] == 0x0F || (e[11] & 0x08))
        return 2;                       /* geloescht, langer Name, Label */
    return 1;
}

/* Pfadteil -> 11 Zeichen "NAME    EXT"; -1, wenn kein 8.3-Name */
static int to83(const char *s, unsigned len, char *n)
{
    unsigned i, k = 0, dot = 0;

    for (i = 0; i < 11; i++)
        n[i] = ' ';
    if (len == 1 && s[0] == '.') { n[0] = '.'; return 0; }
    if (len == 2 && s[0] == '.' && s[1] == '.') { n[0] = n[1] = '.'; return 0; }
    for (i = 0; i < len; i++) {
        char c = s[i];
        if (c == '.') {
            if (dot++ || k == 0)
                return -1;
            k = 8;
            continue;
        }
        if (c <= ' ' || c == '"' || c == '*' || c == '?' || c == '/' ||
            c == ':' || c == '<' || c == '>' || c == '|' || c == '+' ||
            c == ',' || c == ';' || c == '=' || c == '[' || c == ']')
            return -1;
        if ((!dot && k >= 8) || (dot && k >= 11))
            return -1;                  /* zu lang fuer 8.3 */
        n[k++] = c;
    }
    if ((unsigned char)n[0] == 0xE5)    /* E5h heisst geloescht: wie MS-DOS */
        n[0] = 0x05;                    /* als 05h ablegen                */
    return k ? 0 : -1;
}

struct found {
    unsigned first;
    unsigned char attr;
    unsigned long size;
    unsigned dc, idx;                   /* Lage des Eintrags            */
};

/* ---- Lange Namen (VFAT, Windows 95) lesen --------------------------------
   Vor dem 8.3-Eintrag stehen Eintraege mit Attribut 0Fh, letzter Teil
   zuerst (Ordnungszahl | 40h), je 13 UCS-2-Zeichen an den Stellen 1-10,
   14-25, 28-31, dazu die Pruefsumme des 8.3-Namens (Byte 13). Zeichen
   ausserhalb von CP437 werden fuer Programme zu '_' - das Original merkt
   sich das Namensgedaechtnis (Unicode Stufe 1, weiter unten). */
static char lfn[IFS_NAMELEN];
static unsigned char lfn_sum, lfn_next; /* naechste erwartete Ordnungszahl */
static unsigned char lfn_have;          /* Teile gesammelt                */
static const unsigned char lfn_pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
/* CP437 80h-FFh -> Unicode (ganze Codepage, nicht nur Latin-1) */
static const unsigned short cp_uni[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

/* Codepage (CHCP, kernel.c): Programme sehen Namen in der Codepage
   ihrer Sitzung (cp_ses, Index + 1); cp_utab = deren Tabelle 80h-FFh,
   0 = CP437 (cp_uni). Saetze 'L' in EA DATA. SF sind immer CP437 und
   werden umgerechnet. Die Tasten (cp_from_uni) folgen der Sitzung vorn
   (cp_ktab). */
extern unsigned short __far *cp_ktab;
extern unsigned cp_sel;
extern unsigned char cp_ses[NTASK], cp_defi;
extern int current;                     /* kernel.c: laufender Task      */
#define CP_SZ    6400                   /* wie kernel.c                  */
#define CP_UNI   6144

/* Tabelle der Sitzung des laufenden Tasks (auch DH_CPTAB) */
unsigned short __far * __far cp_tab(void)
{
    unsigned i = current >= 0 && current < NTASK ?
                 cp_ses[task[current].session] : cp_defi;
    return i ? MK_FP(cp_sel, (i - 1) * CP_SZ + CP_UNI) : 0;
}
#define cp_utab  cp_tab()

static unsigned cp2uni(unsigned char c)
{
    const unsigned short __far *t;
    if (c < 0x80)
        return c;
    t = cp_utab;
    return t ? t[c - 0x80] : cp_uni[c - 0x80];
}

/* Byte ueber 7Fh im Namen: darf es so in einen 8.3-Eintrag? Nur, wenn es
   dort dasselbe Zeichen ist wie in CP437 (andere Systeme lesen Kurznamen
   so) und kein Kleinbuchstabe (8.3 ist gross). Sonst bekommt der Name
   einen langen Eintrag bzw. EA-Satz mit dem Unicode-Original. */
static int oem83(unsigned char c)
{
    unsigned u = cp2uni(c);
    if (u != cp_uni[c - 0x80])
        return 0;
    if ((u >= 0xDF && u <= 0xFF && u != 0xF7) || u == 0x192 ||
        (u >= 0x3B1 && u <= 0x3C9))     /* Latin-1, f, griechisch klein */
        return 0;
    return 1;
}

/* Unicode -> Codepage mit Tabelle t (0 = CP437), 0 = keins */
static unsigned char uni2cp_t(const unsigned short __far *t, unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (unsigned char)u;
    for (i = 0; i < 128; i++)
        if ((t ? t[i] : cp_uni[i]) == u)
            return (unsigned char)(0x80 + i);
    return 0;
}
#define uni2cp(u) uni2cp_t(cp_utab, u)

/* fuer die Tastatur (kbd.c, erstes Codesegment): Sitzung vorn */
unsigned __far cp_from_uni(unsigned u)
{
    return uni2cp_t(cp_ktab, u);
}

unsigned __far cp437_uni(unsigned c)
{
    return c < 0x80 ? c : cp_uni[(c - 0x80) & 0x7F];
}

/* Unicode -> CP437 (Saetze 'L'), 0 = keins */
static unsigned char uni437(unsigned u)
{
    unsigned i;
    if (u < 0x80)
        return (unsigned char)u;
    for (i = 0; i < 128; i++)
        if (cp_uni[i] == u)
            return (unsigned char)(0x80 + i);
    return 0;
}

/* ---- Namensgedaechtnis (Unicode Stufe 1) ----------------------------------
   Programme sehen Namen in CP437; was dort fehlt, wird '_'. Bekommt ein
   Task einen solchen Namen (Verzeichnis lesen, Pfadteil gefunden), merkt
   sich der Kernel CP437-Fassung -> UCS-2-Original. Legt derselbe Task
   danach einen Eintrag mit genau dieser CP437-Fassung an (COPY, XCOPY,
   MOVE, FM, Redirector der Box), schreibt fat.c das Original (VFAT-Eintraege
   bzw. Satz 'W' in EA DATA. SF). Ablage im Kernelsegment von fat.c:
   je Task (+1 fuer den Start) eine Mitschrift des gerade gelesenen langen
   Namens (512 Byte) und ein Puffer fuer einen W-Satz (544), dazu zwei
   Haelften zu 15 KB mit Eintraegen [Task+1][Laenge][CP437][UCS-2]; ist die
   laufende voll, wird die andere geleert und benutzt. */
#define EA_CSIZE  16384U                /* EA-Namen eines Verzeichnisses  */
#define UNI_OFF   EA_CSIZE                /* dahinter das Gedaechtnis       */
#define UNI_TS    1056U
#define UNI_SLOT  ((unsigned)(current < 0 || current >= NTASK ? NTASK : current))
#define UNI_CAP   (UNI_OFF + UNI_SLOT * UNI_TS)
#define UNI_WB    (UNI_CAP + 512U)
#define UNI_MEM   (UNI_OFF + (NTASK + 1) * UNI_TS)
#define UNI_HALF  15360U                /* alles zusammen hoechstens 64 KB */
#define DN_OFF    (UNI_MEM + 2 * UNI_HALF)        /* Namenscache, siehe dn_look */
#define DN_N      64
#define UNI_KSIZE (UNI_MEM + 2UL * UNI_HALF + DN_N * sizeof(struct dnc))
struct dnc {                    /* gemerkte Suche: 8.3-Name in dc        */
    unsigned char n[11], drv;   /* Laufwerk + 1, 0 = frei                */
    unsigned dc, idx, gen;      /* idx FFFFh = gibt es nicht             */
};
/* sonst legt kseg_alloc das Segment nicht an (NTASK erhoeht?) */
typedef char uni_passt[UNI_KSIZE <= 0x10000UL ? 1 : -1];
extern int current;                     /* kernel.c: laufender Task      */
static unsigned ea_csel, ea_cused;
static unsigned fat_ksel(void);
static unsigned uni_fill[2];
static unsigned char uni_cur;
static unsigned char lfn_lossy;         /* Kontext: Name hat '_' fuer Fremdes */

static unsigned char __far *ufp(unsigned off)
{
    return (unsigned char __far *)MK_FP(fat_ksel(), off);
}

/* Eintrag des laufenden Tasks zu name -> Offset der UCS-2-Zeichen, 0 = keiner */
static unsigned uni_find(const char __far *name, unsigned len)
{
    unsigned h, w, o, k, n, base, sl = UNI_SLOT + 1;
    unsigned char __far *p;
    if (!len || len > 255 || !fat_ksel())
        return 0;
    for (h = 0; h < 2; h++) {           /* juengere Haelfte zuerst       */
        w = (uni_cur + h) & 1;
        base = UNI_MEM + w * UNI_HALF;
        for (o = 0; o < uni_fill[w]; o += 2 + 3 * n) {
            p = ufp(base + o);
            n = p[1];
            if (p[0] != sl || n != len)
                continue;
            for (k = 0; k < len && p[2 + k] == (unsigned char)name[k]; k++)
                ;
            if (k == len)
                return base + o + 2 + len;
        }
    }
    return 0;
}

/* name (CP437, len Zeichen) <- UCS-2 bei usel:uoff merken */
static void uni_note(const char __far *name, unsigned len, unsigned usel, unsigned uoff)
{
    unsigned o, k, w, need = 2 + 3 * len;
    unsigned char __far *p;
    const unsigned char __far *u = (const unsigned char __far *)MK_FP(usel, uoff);
    if (!len || len > 255 || !fat_ksel())
        return;
    if ((o = uni_find(name, len)) != 0) {       /* schon da: erneuern    */
        p = ufp(o);
        for (k = 0; k < 2 * len; k++)
            p[k] = u[k];
        return;
    }
    w = uni_cur;
    if (uni_fill[w] + need > UNI_HALF) {
        w ^= 1;
        uni_cur = (unsigned char)w;
        uni_fill[w] = 0;
    }
    p = ufp(UNI_MEM + w * UNI_HALF + uni_fill[w]);
    p[0] = (unsigned char)(UNI_SLOT + 1);
    p[1] = (unsigned char)len;
    for (k = 0; k < len; k++)
        p[2 + k] = (unsigned char)name[k];
    for (k = 0; k < 2 * len; k++)
        p[2 + len + k] = u[k];
    uni_fill[w] += need;
}

/* von aussen (DevHlp DH_UNINOTE, IFS-Module wie Joliet) */
void __far uni_note_ext(unsigned sel, unsigned name, unsigned ucs, unsigned len)
{
    uni_note((const char __far *)MK_FP(sel, name), len, sel, ucs);
}

static unsigned slen_f(const char __far *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

/* FAPI_UNINAME (kernel.c): op 0 = Original zu name (laufender Task) nach
   usel:uoff -> Zeichen, 0 = keins; op 1 = usel:uoff als Original merken */
int __far uni_fapi(int op, const char *name, unsigned usel, unsigned uoff)
{
    unsigned len = slen_f(name), o, k;
    unsigned char __far *u = (unsigned char __far *)MK_FP(usel, uoff);
    unsigned char __far *p;
    if (!len || len > 255)
        return op ? -1 : 0;
    if (op == 0) {
        if ((o = uni_find(name, len)) == 0)
            return 0;
        p = ufp(o);
        for (k = 0; k < 2 * len; k++)
            u[k] = p[k];
        u[2 * len] = u[2 * len + 1] = 0;
        return (int)len;
    }
    for (k = 0; k < len && (u[2 * k] || u[2 * k + 1]); k++)
        ;
    if (k != len)                       /* gleich viele Zeichen          */
        return -1;
    uni_note(name, len, usel, uoff);
    return (int)len;
}

static unsigned char sum83(const unsigned char __far *e)
{
    unsigned char s = 0;
    unsigned i;
    for (i = 0; i < 11; i++)
        s = (unsigned char)(((s & 1) << 7) + (s >> 1) + e[i]);
    return s;
}

/* einen Verzeichniseintrag mitlesen; 1 = Teil eines langen Namens */
static int lfn_feed(const unsigned char __far *e)
{
    unsigned ord, i, c, p;
    if (e[11] != 0x0F || e[0] == 0xE5) {
        return 0;
    }
    ord = e[0] & 0x3F;
    if (e[0] & 0x40) {                  /* letzter Teil kommt zuerst    */
        if (ord == 0 || ord > 20) {
            lfn_have = 0;
            return 1;
        }
        lfn_sum = e[13];
        lfn[ord * 13 < IFS_NAMELEN ? ord * 13 : IFS_NAMELEN - 1] = 0;
        lfn_have = 1;
        lfn_lossy = 0;
    } else if (!lfn_have || ord != lfn_next - 1 || e[13] != lfn_sum) {
        lfn_have = 0;
        return 1;
    }
    lfn_next = (unsigned char)ord;
    p = (ord - 1) * 13;
    for (i = 0; i < 13 && p + i < IFS_NAMELEN - 1; i++) {
        unsigned char b;
        c = e[lfn_pos[i]] | ((unsigned)e[lfn_pos[i] + 1] << 8);
        if (fat_ksel())                 /* Original mitschreiben         */
            ((unsigned short __far *)ufp(UNI_CAP))[p + i] = (unsigned short)c;
        if (c == 0) {
            lfn[p + i] = 0;
            break;
        }
        b = uni2cp(c);
        if (!b) {
            b = '_';
            lfn_lossy = 1;
        }
        lfn[p + i] = (char)b;
    }
    return 1;
}

/* der eben gueltige VFAT-Name geht an das Programm: Original merken */
static void uni_take_lfn(void)
{
    if (lfn_lossy && fat_ksel())
        uni_note(lfn, slen_f(lfn), fat_ksel(), UNI_CAP);
}

/* eigenes Format (Stufe 3), weiter unten */
static void ea_load(int d, unsigned dc);
static int  ea_find(const unsigned char __far *e, char *out);
static void uni_take_ea(const char *name);
static char ea_tmp[IFS_NAMELEN];

/* gehoert der gesammelte lange Name zu diesem 8.3-Eintrag? */
static int lfn_valid(const unsigned char __far *e)
{
    int ok = lfn_have && lfn_next == 1 && sum83(e) == lfn_sum;
    lfn_have = 0;
    return ok;
}

static char upc(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

/* Pfadteil (kanonisch, gross) gleich dem langen Namen? */
static int lfn_eq(const char *s, unsigned len)
{
    unsigned i;
    for (i = 0; i < len; i++)
        if (!lfn[i] || upc(lfn[i]) != s[i])
            return 0;
    return lfn[len] == 0;
}

/* Eintrag als 8.3-Text "NAME.EXT" */
static void name83(const unsigned char __far *e, char *out)
{
    unsigned j = 0, k, n, x;
    for (n = 8; n && e[n - 1] == ' '; n--)  /* nur Leerzeichen am Ende weg */
        ;                                   /* ("EA DATA. SF")            */
    for (x = 11; x > 8 && e[x - 1] == ' '; x--)
        ;
    for (k = 0; k < n; k++)
        out[j++] = (char)(!k && e[0] == 0x05 ? 0xE5 : e[k]);
    if (x > 8) {
        out[j++] = '.';
        for (k = 8; k < x; k++)
            out[j++] = (char)e[k];
    }
    out[j] = 0;
}

/* lange Namen vor Eintrag idx entfernen (beim Loeschen, Umbenennen) */
static void wr(int d, unsigned long lba);
static void drop_lfn(int d, unsigned dc, unsigned idx)
{
    unsigned char __far *e;
    unsigned char s, last;
    if (!idx || dc == 0xFFFF)
        return;
    e = dir_entry(d, dc, idx);
    if (!e)
        return;
    s = sum83(e);
    while (idx--) {
        e = dir_entry(d, dc, idx);
        if (!e || e[11] != 0x0F || e[0] == 0xE5 || e[13] != s)
            return;
        last = e[0] & 0x40;
        e[0] = 0xE5;
        wr(d, de_lba);
        if (last)
            return;
    }
}

/* Tunneling wie Windows 95/NT: Programme ohne lange Namen (Win16, DOS)
   speichern ueber eine Zwischendatei - Original loeschen bzw. wegbenennen,
   Zwischendatei auf den Kurznamen umbenennen. Der lange Name ging dabei
   verloren. Wer einen Eintrag mit langem Namen loescht oder wegbenennt,
   hinterlaesst ihn hier; bekommt im selben Verzeichnis binnen 15 s ein
   neuer Eintrag genau diesen Kurznamen (ohne eigenen langen Namen), erbt
   er den langen Namen. Gemeinsamer Zwischenspeicher, kein Kontext. */
#define TUN_TICKS 1500UL                /* 15 s bei 100 Hz               */
static char tun_name[IFS_NAMELEN];
static unsigned char tun_n83[11], tun_ok;
static signed char tun_d = -1;
static unsigned tun_dc;
static unsigned long tun_t;
static void tun_note(int d, unsigned dc, unsigned idx)
{
    unsigned char __far *x = 0;
    const char *nm = lfn;
    unsigned i = idx > 20 ? idx - 20 : 0, k;
    if (dc == 0xFFFF)
        return;
    if (!vol[d].vfat) {                 /* EA-Laufwerk: Satz in EA DATA. SF */
        ea_load(d, dc);
        if ((x = dir_entry(d, dc, idx)) == 0 || !ea_find(x, ea_tmp))
            return;
        x = dir_entry(d, dc, idx);      /* ea_load las ggf. anderes       */
        nm = ea_tmp;
    } else {
        if (!idx)
            return;
        lfn_have = 0;
        for (; i <= idx && (x = dir_entry(d, dc, i)) != 0; i++)
            if (!lfn_feed(x) && i < idx)
                lfn_have = 0;
        if (!x || !lfn_valid(x))
            return;
    }
    if (!x)
        return;
    for (k = 0; k < 11; k++)
        tun_n83[k] = x[k];
    for (k = 0; nm[k] && k < IFS_NAMELEN - 1; k++)
        tun_name[k] = nm[k];
    tun_name[k] = 0;
    tun_d = (signed char)d;
    tun_dc = dc;
    tun_t = get_ticks();
    tun_ok = 1;
}
/* neuer Eintrag n83 in dc ohne langen Namen: geerbten Namen nach ln */
static int tun_take(int d, unsigned dc, const char *n83, char *ln)
{
    unsigned k;
    if (!tun_ok || ln[0] || tun_d != d || tun_dc != dc)
        return 0;
    for (k = 0; k < 11; k++)
        if ((unsigned char)n83[k] != tun_n83[k])
            return 0;
    tun_ok = 0;
    if (get_ticks() - tun_t > TUN_TICKS)
        return 0;
    for (k = 0; tun_name[k]; k++)
        ln[k] = tun_name[k];
    ln[k] = 0;
    return 1;
}

/* Pfadteil suchen: 8.3-Name oder langer Name; n11 = 0, wenn der Teil
   kein 8.3-Name ist */
/* Gemerkte Suchen. Office oeffnet beim Start 340 Dateien und fragt 1.100
   Verzeichniseintraege; jedes Mal lief der ganze Pfad neu, Verzeichnis fuer
   Verzeichnis Eintrag fuer Eintrag. Gemerkt wird nur, was ueber den
   8.3-Namen gefunden wurde (oder fehlt). Ein Treffer prueft sich selbst: der
   Name muss am gemerkten Platz stehen. "Gibt es nicht" gilt nur, solange
   nichts in ein Verzeichnis geschrieben wurde (dn_gen, wr) */
static unsigned dn_gen = 1;
static void dn_change(void)
{
    unsigned i;
    if (++dn_gen == 0) {
        dn_gen = 1;
        if (ea_csel)
            for (i = 0; i < DN_N; i++)
                ((struct dnc __far *)ufp(DN_OFF))[i].drv = 0;
    }
}
/* Platz fuer Laufwerk, Verzeichnis, Name; der Aufrufer vergleicht */
static struct dnc __far *dn_slot(int d, unsigned dc, const char *n)
{
    unsigned h = dc + d, i;
    if (!fat_ksel())
        return 0;
    for (i = 0; i < 11; i++)
        h = (h << 1 | h >> 15) + (unsigned char)n[i];
    return (struct dnc __far *)ufp(DN_OFF) + ((h ^ h >> 6) & (DN_N - 1));
}
static int eq11(const unsigned char __far *e, const char *n)
{
    unsigned k;
    for (k = 0; k < 11; k++)
        if (e[k] != (unsigned char)n[k])
            return 0;
    return 1;
}
static void dn_put(struct dnc __far *h, int d, unsigned dc, const char *n, unsigned idx)
{
    unsigned k;
    if (!h)
        return;
    for (k = 0; k < 11; k++)
        h->n[k] = (unsigned char)n[k];
    h->drv = (unsigned char)(d + 1);
    h->dc = dc;
    h->idx = idx;
    h->gen = dn_gen;
}
static void found_set(struct found *f, unsigned dc, unsigned i,
                      const unsigned char __far *e)
{
    f->dc = dc;
    f->idx = i;
    f->first = *(const unsigned __far *)(e + 26);
    f->attr  = e[11];
    f->size  = *(const unsigned long __far *)(e + 28);
}

static int lookup_name(int d, unsigned dc, const char *s, unsigned len,
                       const char *n11, struct found *f)
{
    unsigned char __far *e;
    struct dnc __far *h = 0;
    unsigned i, k;
    unsigned char a, ea;
    int ok;

    lfn_have = 0;
    de_err = 0;
    if (n11 && s[len - 1] != '.' && (h = dn_slot(d, dc, n11)) != 0 &&
        h->drv == d + 1 && h->dc == dc && eq11(h->n, n11)) {
        i = h->idx;
        if (i == 0xFFFF) {
            if (h->gen == dn_gen)
                return -1;
        } else if ((e = dir_entry(d, dc, i)) != 0 && eq11(e, n11) && kind(e) == 1) {
            found_set(f, dc, i, e);
            return 0;
        }
    }
    if (!vol[d].vfat)
        ea_load(d, dc);                 /* lange Namen dieses Verzeichnisses */
    ea = !vol[d].vfat && ea_cused;
    for (i = 0; ; i++) {
        /* im selben Sektor einfach weiter: seit dem letzten dir_entry
           liest hier niemand etwas anderes */
        if (i & 15)
            e += 32;
        else if ((e = dir_entry(d, dc, i)) == 0)
            break;
        if (e[0] == 0)
            break;
        a = e[11];
        if (a != 0x0F) {                /* ohne langen Namen schnell weiter */
            if (e[0] == 0xE5 || (a & 0x08)) {
                lfn_have = 0;
                continue;
            }
            if (!lfn_have && !ea && (!n11 || e[0] != (unsigned char)n11[0]))
                continue;
        } else if (lfn_feed(e))
            continue;
        if (kind(e) != 1) {
            lfn_have = 0;
            continue;
        }
        ok = lfn_valid(e) && lfn_eq(s, len);
        if (ok)
            uni_take_lfn();
        if (!ok && ea && ea_find(e, ea_tmp)) {  /* EA-Name               */
            for (k = 0; k < len && ea_tmp[k] && upc(ea_tmp[k]) == s[k]; k++)
                ;
            ok = k == len && !ea_tmp[k];
            if (ok)
                uni_take_ea(ea_tmp);
        }
        if (!ok && n11 && eq11(e, n11)) {
            ok = 1;
            dn_put(h, d, dc, n11, i);
        }
        if (ok) {
            found_set(f, dc, i, e);
            return 0;
        }
    }
    if (e)                              /* Ende erreicht, kein Lesefehler */
        dn_put(h, d, dc, n11, 0xFFFF);
    return -1;
}

static int lookup(int d, unsigned dc, const char *n, struct found *f)
{
    unsigned char __far *e;
    unsigned i;

    for (i = 0; ; i++) {
        if (i & 15)                     /* wie lookup_name               */
            e += 32;
        else if ((e = dir_entry(d, dc, i)) == 0)
            break;
        if (e[0] == 0)
            return -1;
        if (e[0] == (unsigned char)n[0] && kind(e) == 1 && eq11(e, n)) {
            found_set(f, dc, i, e);
            return 0;
        }
    }
    return -1;
}

/* kanonischen Pfad ablaufen; "\" ist das Stammverzeichnis (first = 0) */
static int walk(int d, const char *path, struct found *f)
{
    char n[11];
    const char *p = path, *q;

    f->first = 0;
    f->attr = ATTR_DIR;
    f->size = 0;
    f->dc = 0xFFFF;                     /* Stamm hat keinen Eintrag     */
    f->idx = 0;
    while (*p == '\\')
        p++;
    while (*p) {
        for (q = p; *q && *q != '\\'; q++)
            ;
        if (!(f->attr & ATTR_DIR))
            return -1;                  /* Zwischenstueck ist eine Datei */
        if (lookup_name(d, f->first, p, (unsigned)(q - p),
                        to83(p, (unsigned)(q - p), n) ? 0 : n, f))
            return -1;
        p = q;
        while (*p == '\\')
            p++;
    }
    return 0;
}

static int revalidate(int d);

static int __far fat_open(int d, const char *path, struct ifs_file __far *fl)
{
    struct found f;
    if (revalidate(d) || walk(d, path, &f) || (f.attr & ATTR_DIR))
        return -1;
    fl->drive = (unsigned char)d;
    fl->attr = f.attr;
    fl->first = f.first;
    fl->size = f.size;
    fl->cache_clus = 0;
    fl->cache_pos = 0;
    fl->dir_clus = f.dc;
    fl->dir_idx = f.idx;
    fl->flags = 0;
    return 0;
}

static int __far fat_isdir(int d, const char *path)
{
    struct found f;
    return walk(d, path, &f) == 0 && (f.attr & ATTR_DIR);
}

/* Lesemerker: Programme lesen Verzeichnisse Eintrag fuer Eintrag (want =
   0, 1, 2 ...), der Redirector der DOS-Box fragt dazu jedesmal want - 1
   nach. Ohne Merker lief jede Abfrage ab Eintrag 0 - DIR ueber n Dateien
   kostete n*n/2 Eintraege (vom Nutzer gemeldet: altes Windows-Verzeichnis
   in der Box auf dem 386 sehr langsam). rd_i0 = Rohindex, ab dem Eintrag
   rd_want gesucht wurde, rd_i1 = Rohindex hinter ihm. Jede Aenderung
   (MARK) und dir_cache_reset vergessen ihn. */
static signed char rd_drive = -1;
static unsigned rd_dir;
static unsigned rd_want, rd_i0, rd_i1;

static int __far fat_readdir(int d, const char *dir, unsigned want, struct ifs_dirent *de)
{
    struct found f;
    unsigned char __far *e;
    unsigned i = 0, k, n = 0, i0;

    if ((want == 0 && revalidate(d)) || walk(d, dir, &f) || !(f.attr & ATTR_DIR))
        return -1;
    lfn_have = 0;
    if (!vol[d].vfat)
        ea_load(d, f.first);
    if (rd_drive == d && rd_dir == f.first && want) {
        if (want == rd_want)
            i = rd_i0, n = want;
        else if (want == rd_want + 1)
            i = rd_i1, n = want;
    }
    for (i0 = i; (e = dir_entry(d, f.first, i)) != 0; i++) {
        if (e[0] == 0)
            return -1;
        if (lfn_feed(e))
            continue;
        switch (kind(e)) {
        case 0: return -1;
        case 2: lfn_have = 0; continue;
        }
        if (n++ != want) {
            lfn_have = 0;
            i0 = i + 1;
            continue;
        }
        rd_drive = (signed char)d;
        rd_dir = f.first;
        rd_want = want;
        rd_i0 = i0;
        rd_i1 = i + 1;
        name83(e, de->sname);
        if (lfn_valid(e)) {             /* langer Name                  */
            for (k = 0; lfn[k] && k < IFS_NAMELEN - 1; k++)
                de->name[k] = lfn[k];
            de->name[k] = 0;
            uni_take_lfn();
        } else if (!vol[d].vfat && ea_find(e, de->name)) {
            uni_take_ea(de->name);      /* langer Name aus EA DATA. SF  */
        } else {
            unsigned dot = 0, low = 0;
            for (k = 0; de->sname[k]; k++) {    /* NT: Byte 12 Bit 3/4 =   */
                char c = de->sname[k];          /* Name/Endung klein       */
                if (c == '.')
                    dot = 1;
                else if (c >= 'A' && c <= 'Z' && (e[12] & (dot ? 0x10 : 0x08)))
                    c = (char)(c + 32), low = 1;
                de->name[k] = c;
            }
            de->name[k] = 0;
            if (!low)                   /* schon 8.3; mit Kleinschrift */
                de->sname[0] = 0;       /* bleibt der Kurzname gross fuer */
        }                               /* alte Programme                */
        de->attr = e[11];
        de->time = e[22] | ((unsigned)e[23] << 8);
        de->date = e[24] | ((unsigned)e[25] << 8);
        de->size = (e[28] | ((unsigned)e[29] << 8)) |
                   ((unsigned long)(e[30] | ((unsigned)e[31] << 8)) << 16);
        return 0;
    }
    return -1;
}

static int __far fat_read(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                    unsigned off, unsigned len)
{
    int d = f->drive;
    struct volume *v = &vol[d];
    unsigned csz = (unsigned)v->spc * 512, c, so, b, n, ra, done = 0, kend = 0, k;
    unsigned long cpos;

    if (pos >= f->size)
        return 0;
    if (f->size - pos < len)
        len = (unsigned)(f->size - pos);

    if (f->cache_clus && pos >= f->cache_pos) {
        c = f->cache_clus;                      /* weiter, wo wir waren */
        cpos = f->cache_pos;
    } else {
        c = f->first;
        cpos = 0;
    }
    if (pos - cpos >= csz) {                    /* zum Cluster vorlaufen */
        unsigned long s = pos - cpos;
        unsigned sh = 9;
        for (b = v->spc; b > 1; b >>= 1)
            sh++;
        n = (unsigned)(s >> sh);
        c = fat_walk(d, c, n);
        cpos += (unsigned long)n << sh;
        if (!valid(v, c))
            return -1;
    }
    while (done < len) {
        if (!valid(v, c))
            return -1;                          /* kaputte Kette        */
        f->cache_clus = c;
        f->cache_pos  = cpos;
        so = (unsigned)(pos - cpos);
        b = so & 511;
        ra = (unsigned)(csz - so + 511) >> 9;   /* voraus bis Clusterende */
        if (ra < 16 && len - done > csz - so) { /* und ueber folgende Cluster
                                                   am Stueck (main 8530906) */
            unsigned need = (unsigned)((b + (unsigned long)(len - done) + 511) >> 9);
            k = c;
            while (ra < need && ra < 16) {
                if (k >= kend) {                /* k..kend hintereinander */
                    if (next_cluster(d, k) != k + 1)
                        break;
                    kend = k + 1;
                }
                k++;
                ra += v->spc;
            }
        }
        n = csz - so;
        if (n > len - done)
            n = len - done;
        n = kf_blk_copy(v->blk, clus_lba(v, c) + (so >> 9), sel, off + done, b, n, ra == 1);
        if (!n) {
            if (blk_read_n(v->blk, clus_lba(v, c) + (so >> 9), ra))
                return -1;
            n = 512 - b;
            if (n > len - done)
                n = len - done;
            far_copy(sel, off + done, DMABUF, b, n);
        }
        done += n;
        pos  += n;
        if (pos - cpos >= csz) {
            k = next_cluster(d, c);
            if (k != c + 1)
                kend = 0;                       /* neues Stueck         */
            c = k;
            cpos += csz;
        }
    }
    return done;
}


/* ======================================================================== */
/* ---- Schreiben ---------------------------------------------------------- */

static void put16(unsigned char __far *e, unsigned o, unsigned v)
{
    e[o] = (unsigned char)v;
    e[o + 1] = (unsigned char)(v >> 8);
}

static void stamp(unsigned char __far *e)
{
    unsigned long t = rtc_stamp();
    put16(e, 22, (unsigned)t);
    put16(e, 24, (unsigned)(t >> 16));
}

/* Sektor in DMABUF (vorher per dir_entry/blk_read geholt) zurueckschreiben */
static void wr(int d, unsigned long lba)
{
    int rc = blk_write(vol[d].blk, lba);
    dn_change();
    if (rc && !ferr)
        ferr = rc < -1 ? rc : IFS_ERR;  /* -2 WP, -3 voll (Loop) */
}

/* Ende einer Operation: FAT schreiben, Fehler melden */
static int done_op(int rc)
{
    fat_flush();
    if (ferr)
        return ferr;
    return rc;
}

static void zero_cluster(int d, unsigned c)
{
    struct volume *v = &vol[d];
    unsigned long lba = clus_lba(v, c);
    unsigned i;
    for (i = 0; i < v->spc && !ferr; i++) {
        zero_seg(DMABUF, 256);
        wr(d, lba + i);
    }
}

/* kanonischen Pfad in Elternverzeichnis und 8.3-Namen zerlegen */
static int name_for(int d, unsigned dc, const char *comp, unsigned clen, char *n83);
static const char *sp_comp;             /* letzter Pfadteil nach split()  */
static unsigned sp_len;

/* Eltern suchen, Namen fuer den neuen Eintrag bestimmen (name_for) */
static int split(int d, const char *path, struct found *par, char *n83)
{
    static char pbuf[IFS_PATHLEN];
    const char *last = path, *p;
    unsigned k;

    for (p = path; *p; p++)
        if (*p == '\\')
            last = p;
    for (k = 0; path + k < last && k < IFS_PATHLEN - 1; k++)
        pbuf[k] = path[k];
    pbuf[k] = 0;
    if (k == 0) {
        pbuf[0] = '\\';
        pbuf[1] = 0;
    }
    if (*last == '\\')
        last++;
    for (p = last; *p; p++)
        ;
    if (walk(d, pbuf, par) || !(par->attr & ATTR_DIR) || p == last)
        return IFS_ERR;
    sp_comp = last;
    sp_len = (unsigned)(p - last);
    return name_for(d, par->first, last, sp_len, n83);
}

/* gibt es den Namen (8.3 oder lang) im Verzeichnis schon? */
static int exists(int d, unsigned dc, struct found *f)
{
    char n[11];
    return lookup_name(d, dc, sp_comp, sp_len,
                       to83(sp_comp, sp_len, n) ? 0 : n, f) == 0;
}

/* freien Eintrag im Verzeichnis dc; erweitert Unterverzeichnisse */
static int dir_slot(int d, unsigned dc, unsigned *idx)
{
    unsigned char __far *e;
    unsigned i, c, n;

    for (i = 0; (e = dir_entry(d, dc, i)) != 0; i++)
        if (e[0] == 0 || e[0] == 0xE5) {
            *idx = i;
            return 0;
        }
    if (de_err)
        return IFS_ERR;
    if (dc == 0 || i >= 0xFFF0)
        return IFS_FULL;                /* Stammverzeichnis hat feste Groesse */
    if (!valid(&vol[d], dc))
        return IFS_ERR;
    for (c = dc; (n = next_cluster(d, c)) != FAT_END; c = n)
        ;
    n = alloc_cluster(d, c);
    if (!n)
        return ferr ? ferr : IFS_FULL;
    zero_cluster(d, n);
    *idx = i;
    return 0;
}

/* neuen Eintrag anlegen: Name, Attribut, erster Cluster */
static unsigned char nt_case;            /* Byte 12 fuer den naechsten Eintrag */

static int new_entry(int d, unsigned dc, const char *n83, unsigned char attr,
                     unsigned first, unsigned *idx)
{
    unsigned char __far *e;
    unsigned k;
    int rc = dir_slot(d, dc, idx);

    if (rc)
        return rc;
    e = dir_entry(d, dc, *idx);
    if (!e)
        return IFS_ERR;
    for (k = 0; k < 32; k++)
        e[k] = 0;
    for (k = 0; k < 11; k++)
        e[k] = (unsigned char)n83[k];
    e[11] = attr;
    e[12] = nt_case;
    stamp(e);
    put16(e, 26, first);
    wr(d, de_lba);
    return 0;
}

/* ---- Lange Namen schreiben (VFAT, Stufe 2) --------------------------------
   Nur auf Laufwerken mit vol[].vfat (LONGNAMES=VFAT oder AUTO mit langen
   Eintraegen im Stamm). Name in 8.3 und nur Klein- oder nur Grossbuch-
   staben je Teil: NT-Kleinschreibungsbits (Byte 12), kein langer Eintrag.
   Sonst lange Eintraege + Kurzname NAME~n.EXT wie Windows 95. */
static char ln_buf[IFS_NAMELEN];        /* zu schreibender langer Name    */

/* n freie Eintraege am Stueck (Unterverzeichnis wird verlaengert) */
static int dir_slots(int d, unsigned dc, unsigned n, unsigned *idx)
{
    unsigned char __far *e;
    unsigned i, run = 0, start = 0, c, nx;

    for (i = 0;; i++) {
        e = dir_entry(d, dc, i);
        if (!e) {
            if (de_err)
                return IFS_ERR;
            if (dc == 0 || i >= 0xFFF0)
                return IFS_FULL;
            if (!valid(&vol[d], dc))
                return IFS_ERR;
            for (c = dc; (nx = next_cluster(d, c)) != FAT_END; c = nx)
                ;
            nx = alloc_cluster(d, c);
            if (!nx)
                return ferr ? ferr : IFS_FULL;
            zero_cluster(d, nx);
            e = dir_entry(d, dc, i);
            if (!e)
                return IFS_ERR;
        }
        if (e[0] == 0 || e[0] == 0xE5) {
            if (!run)
                start = i;
            if (++run == n) {
                *idx = start;
                return 0;
            }
        } else
            run = 0;
    }
}

/* langen Namen + 8.3-Eintrag anlegen; *idx = Lage des 8.3-Eintrags */
static int new_entry_lfn(int d, unsigned dc, const char *ln, const char *n83,
                         unsigned char attr, unsigned first, unsigned *idx)
{
    unsigned char __far *e;
    unsigned len, k, j, i, pos, ord, start, ch;
    unsigned char sum;
    int rc;

    unsigned uo;
    for (len = 0; ln[len]; len++)
        ;
    k = (len + 12) / 13;
    rc = dir_slots(d, dc, k + 1, &start);
    uo = uni_find(ln, len);             /* Original aus dem Gedaechtnis  */
    if (rc)
        return rc;
    {                                   /* Pruefsumme des Kurznamens      */
        unsigned char s = 0;
        for (i = 0; i < 11; i++)
            s = (unsigned char)(((s & 1) << 7) + (s >> 1) + (unsigned char)n83[i]);
        sum = s;
    }
    for (j = 0; j < k; j++) {           /* letzter Teil zuerst            */
        ord = k - j;
        e = dir_entry(d, dc, start + j);
        if (!e)
            return IFS_ERR;
        for (i = 0; i < 32; i++)
            e[i] = 0;
        e[0] = (unsigned char)(ord | (j == 0 ? 0x40 : 0));
        e[11] = 0x0F;
        e[13] = sum;
        for (i = 0; i < 13; i++) {
            pos = (ord - 1) * 13 + i;
            ch = pos < len ? (uo ? ((unsigned short __far *)ufp(uo))[pos]
                                 : cp2uni((unsigned char)ln[pos]))
                           : pos == len ? 0 : 0xFFFF;
            e[lfn_pos[i]] = (unsigned char)ch;
            e[lfn_pos[i] + 1] = (unsigned char)(ch >> 8);
        }
        wr(d, de_lba);
    }
    e = dir_entry(d, dc, start + k);
    if (!e)
        return IFS_ERR;
    for (i = 0; i < 32; i++)
        e[i] = 0;
    for (i = 0; i < 11; i++)
        e[i] = (unsigned char)n83[i];
    e[11] = attr;
    stamp(e);
    put16(e, 26, first);
    wr(d, de_lba);
    *idx = start + k;
    return 0;
}

/* Kurzname zum langen Namen: NAME~n.EXT, im Verzeichnis eindeutig; sind
   999 vergeben, NAxxxx~n.EXT mit einer Pruefzahl des Namens wie NT (vorher
   bekam ab da jede Datei ~999). -> 0 oder IFS_FULL */
static int gen_short(int d, unsigned dc, const char *ln, char *n83)
{
    static const char bad[] = "\"*+,/:;<=>?[\\]|";
    struct found f;
    char base[8], ext[3];
    const char *dot = 0, *p;
    unsigned nb = 0, ne = 0, i, n, k, w;
    char c;

    for (p = ln; *p; p++)
        if (*p == '.')
            dot = p;
    for (p = ln; *p && p != dot; p++) {
        c = upc(*p);
        if (c == ' ' || c == '.')
            continue;
        for (i = 0; bad[i] && bad[i] != c; i++)
            ;
        if (bad[i] || (unsigned char)c < ' ')
            c = '_';
        if (nb < 8)
            base[nb++] = c;
    }
    if (!nb || (unsigned char)base[0] == 0xE5)  /* E5h = geloescht        */
        base[0] = '_', nb += !nb;
    if (dot)
        for (p = dot + 1; *p && ne < 3; p++) {
            c = upc(*p);
            if (c == ' ')
                continue;
            for (i = 0; bad[i] && bad[i] != c; i++)
                ;
            ext[ne++] = (bad[i] || (unsigned char)c < ' ') ? '_' : c;
        }
    for (n = 1; n < 1000; n++) {
        w = n < 10 ? 1 : n < 100 ? 2 : 3;   /* Ziffern                  */
        k = nb < 7 - w ? nb : 7 - w;        /* ~n + Ziffern in 8 Zeichen */
        for (i = 0; i < 11; i++)
            n83[i] = ' ';
        for (i = 0; i < k; i++)
            n83[i] = base[i];
        n83[k] = '~';
        for (i = w; i > 0; i--) {
            unsigned v = n, j;
            for (j = 1; j < i; j++)
                v /= 10;
            n83[k + 1 + (w - i)] = (char)('0' + v % 10);
        }
        for (i = 0; i < ne; i++)
            n83[8 + i] = ext[i];
        if (lookup(d, dc, n83, &f))
            return 0;                   /* frei                           */
    }
    for (w = 0, p = ln; *p; p++)
        w = (w << 5) + (w >> 11) + (unsigned char)upc(*p);
    k = nb < 2 ? nb : 2;
    n83[k + 4] = '~';
    if (k < 2)
        n83[7] = ' ';
    for (n = 0; n < 2304; n++) {        /* 256 Pruefzahlen, je ~1 bis ~9  */
        for (i = 0; i < 4; i++)
            n83[k + i] = "0123456789ABCDEF"[(w >> (12 - 4 * i)) & 15];
        n83[k + 5] = (char)('1' + n % 9);
        if (n % 9 == 8)
            w++;
        if (lookup(d, dc, n83, &f))
            return 0;
    }
    return IFS_FULL;
}

/* Namen fuer einen neuen Eintrag bestimmen: n83, ln_buf ("" = kein langer
   Name), nt_case. comp/clen = letzter Pfadteil (kanonisch gross). Lange
   Namen nur mit vol[].vfat (EA-Weg: Stufe 3). -> 0 oder IFS_ERR */
static int name_for(int d, unsigned dc, const char *comp, unsigned clen, char *n83)
{
    const char *o = comp;
    unsigned i, lo = 0, up = 0, dot = 0, mixed = 0, partlo[2], partup[2];

    nt_case = 0;
    ln_buf[0] = 0;
    for (i = 0; ifs_orig[i] && i < clen && upc(ifs_orig[i]) == comp[i]; i++)
        ;
    if (i == clen && !ifs_orig[i])
        o = ifs_orig;                   /* Originalschreibung passt       */
    if (to83(comp, clen, n83) == 0 && n83[0] != '.') {
        partlo[0] = partlo[1] = partup[0] = partup[1] = 0;
        for (i = 0; i < clen; i++) {
            if (o[i] == '.')
                dot = 1;
            else if (o[i] >= 'a' && o[i] <= 'z')
                partlo[dot] = 1, lo = 1;
            else if (o[i] >= 'A' && o[i] <= 'Z')
                partup[dot] = 1, up = 1;
        }
        mixed = (partlo[0] && partup[0]) || (partlo[1] && partup[1]);
        for (i = 0; i < clen; i++)      /* Zeichen ueber 7Fh: 8.3 nur mit  */
            if ((unsigned char)o[i] >= 0x80 && !oem83((unsigned char)o[i]))
                mixed = 1;              /* Grossbuchstaben wie in CP437   */
        if (!uni_find(o, clen) && !mixed) {       /* Original bekannt (___.txt aus
                                           Japanisch): langer Eintrag    */
            if (!lo)
                return 0;               /* alles gross: nur 8.3           */
            if (!mixed) {               /* NT: Name/Endung ganz klein     */
                nt_case = (unsigned char)((partlo[0] ? 0x08 : 0) | (partlo[1] ? 0x10 : 0));
                return 0;
            }
        }
        /* gemischt: VFAT-Eintrag bzw. EA-Satz bewahrt die Schreibung */
    } else {
        if (clen >= IFS_NAMELEN)
            return IFS_ERR;
        for (i = 0; i < clen; i++)      /* in langen Namen verboten       */
            if ((unsigned char)o[i] < ' ' || o[i] == '"' || o[i] == '*' ||
                o[i] == '?' || o[i] == '/' || o[i] == ':' || o[i] == '<' ||
                o[i] == '>' || o[i] == '|' || o[i] == '\\')
                return IFS_ERR;
        if (gen_short(d, dc, o, n83))   /* VFAT und EA: Kurzname NAME~n   */
            return IFS_FULL;
    }
    for (i = 0; i < clen; i++)
        ln_buf[i] = o[i];
    ln_buf[i] = 0;
    (void)up;
    return 0;
}

/* Eintrag anlegen: mit langem Namen, wenn name_for einen bestimmt hat */
static int ea_add(int d, unsigned dc, const char *n83, const char *name);
static void ea_del(int d, unsigned dc, const unsigned char *n83);

static int new_entry_n(int d, unsigned dc, const char *n83, unsigned char attr,
                       unsigned first, unsigned *idx)
{
    int rc;
    tun_take(d, dc, n83, ln_buf);       /* Tunneling (s. tun_note)        */
    if (ln_buf[0] && vol[d].vfat)
        return new_entry_lfn(d, dc, ln_buf, n83, attr, first, idx);
    rc = new_entry(d, dc, n83, attr, first, idx);
    if (rc == 0 && ln_buf[0])           /* EA-Laufwerk: Satz anlegen      */
        rc = ea_add(d, dc, n83, ln_buf);
    else
        return rc;
    if (rc) {                           /* kein Platz fuer den Satz: auch */
        unsigned char __far *e;         /* keinen Eintrag (fat_mkdir gibt */
        if ((e = dir_entry(d, dc, *idx)) != 0) {    /* den Cluster frei)  */
            e[0] = 0xE5;
            wr(d, de_lba);
        }
    }
    return rc;
}

/* Wechselplatte: Partition auf dem eingelegten Medium suchen - ohne
   Partitionstabelle (Bootsektor mit BPB, "Superfloppy") das ganze Medium,
   sonst die erste FAT-Partition (ZIP-Disketten von Iomega: Nr. 4) */
static int rem_locate(int d)
{
    int dev = vol[d].blk, i;
    unsigned char __far *b;
    unsigned char t;

    if (blk_read(dev, 0))
        return -1;
    b = MK_FP(DMABUF, 0);
    if (b[510] != 0x55 || b[511] != 0xAA)
        return -1;
    if ((b[0] == 0xEB || b[0] == 0xE9) && b[11] == 0 && b[12] == 2 && b[13] &&
        !(b[13] & (b[13] - 1)) && (b[16] == 1 || b[16] == 2)) {
        vol[d].start = 0;
        vol[d].psize = blk[dev].blocks;
        vol[d].ptype = 0;
        vol[d].part = 0;
        return 0;
    }
    for (i = 0; i < 4; i++) {
        t = b[0x1BE + 16 * i + 4];
        if (t == 0x01 || t == 0x04 || t == 0x06 || t == 0x0E || t == 0x0B || t == 0x0C) {
            vol[d].start = *(unsigned long __far *)(b + 0x1BE + 16 * i + 8);
            vol[d].psize = *(unsigned long __far *)(b + 0x1BE + 16 * i + 12);
            vol[d].ptype = t;
            vol[d].part = (unsigned char)(i + 1);
            return 0;
        }
    }
    return -1;
}

/* Wie schreibt Laufwerk d lange Namen? VFAT, wenn LONGNAMES= es sagt oder
   wenn der Stamm schon lange Eintraege hat (Windows 95); mit
   EA DATA. SF im Stamm immer dort - ihre Namen saehe sonst niemand mehr */
static void lfn_mode(int d)
{
    struct volume *v = &vol[d];
    struct found ef;
    unsigned char __far *e;
    unsigned i;

    v->vfat = lfn_cfg == 1;
    if (lfn_cfg == 2)
        return;
    dir_cache_reset();
    if (lookup(d, 0, ea_n83, &ef) == 0) {
        v->vfat = 0;
        return;
    }
    for (i = 0; !v->vfat && (e = dir_entry(d, 0, i)) != 0 && e[0]; i++)
        if (e[11] == 0x0F && e[0] != 0xE5)
            v->vfat = 1;
}
/* LONGNAMES= gelesen (kmain): die Platten aus BASEDEV= sind da schon
   eingehaengt, auf ihnen wirkte die Zeile sonst nie */
void __far fat_lfncfg(void)
{
    int d;
    if (lfn_cfg)
        for (d = 0; d < NDRIVE; d++)
            if (vol[d].used && vol[d].drv == &fat_driver)
                lfn_mode(d);
}

/* Diskette und Wechselplatte: vor jeder Operation neu einhaengen, sie
   koennte gewechselt sein */
static int revalidate(int d)
{
    int b = vol[d].blk;
    if (!IS_FLOPPY(b) && !IS_REM(b))
        return 0;
    if (blk_media(b) == 0 && vol[d].used && !(IS_REM(b) && blk_nomedia(b)))
        return 0;                       /* nicht gewechselt: alles gilt */
    fc_drive = -1;
    fc_dirty = 0;
    dir_cache_reset();
    blk_invalidate();
    if (blk_nomedia(b)) {
        ifs_notready = 1;               /* FAPI meldet "nicht bereit"   */
        return IFS_ERR;
    }
    if (IS_REM(b)) {
        vol[d].used = 0;
        vol[d].wbad = 0;                /* galt dem Medium davor        */
        if (rem_locate(d) || fat_mount(d))
            return IFS_ERR;
        vol[d].used = 1;
        vol[d].locked = 0;
        return 0;
    }
    return fat_mount(d) ? IFS_ERR : 0;
}

static int __far fat_create(int d, const char *path, struct ifs_file __far *fl)
{
    struct found par, f;
    char n[11];
    unsigned char __far *e;
    unsigned idx;
    int rc;

    ferr = 0;
    if (revalidate(d) || split(d, path, &par, n))
        return IFS_ERR;
    if (exists(d, par.first, &f)) {
        /* vorhandene Datei: auf Laenge 0 kuerzen */
        if (f.attr & (ATTR_DIR | ATTR_RO | ATTR_SYSTEM | ATTR_HIDDEN | 0x08))
            return IFS_DENIED;
        free_chain(d, f.first);
        e = dir_entry(d, par.first, f.idx);
        if (!e)
            return done_op(IFS_ERR);
        put16(e, 26, 0);
        put16(e, 28, 0);
        put16(e, 30, 0);
        e[11] |= 0x20;                  /* Archiv                       */
        stamp(e);
        wr(d, de_lba);
        idx = f.idx;
    } else if (de_err)                  /* Verzeichnis nicht ganz lesbar: */
        return IFS_ERR;                 /* den Namen gibt es vielleicht   */
    else {
        rc = new_entry_n(d, par.first, n, 0x20, 0, &idx);
        if (rc)
            return done_op(rc);
    }
    fl->drive = (unsigned char)d;
    fl->attr = 0x20;
    fl->first = 0;
    fl->size = 0;
    fl->cache_clus = 0;
    fl->cache_pos = 0;
    fl->dir_clus = par.first;
    fl->dir_idx = idx;
    fl->flags = IFS_F_WRITE;
    return done_op(0);
}

/* Cluster fuer Position cpos+csz holen, notfalls anhaengen; 0 = voll */
static unsigned next_or_alloc(int d, unsigned c)
{
    unsigned n = next_cluster(d, c);
    return n != FAT_END ? n : alloc_cluster(d, c);
}

static int __far fat_write(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                     unsigned off, unsigned len)
{
    int d = f->drive;
    struct volume *v = &vol[d];
    unsigned csz = (unsigned)v->spc * 512, c, so, b, n, done = 0;
    unsigned long cpos, lba;

    ferr = 0;
    if (!(f->flags & IFS_F_WRITE) || pos > f->size)
        return IFS_ERR;
    if (len == 0)
        return 0;
    if (f->first == 0) {
        c = alloc_cluster(d, 0);
        if (!c)
            return done_op(IFS_FULL);
        f->first = c;
        f->flags |= IFS_F_DIRTY;
        f->cache_clus = 0;
    }
    if (f->cache_clus && pos >= f->cache_pos) {
        c = f->cache_clus;
        cpos = f->cache_pos;
    } else {
        c = f->first;
        cpos = 0;
    }
    while (pos - cpos >= csz) {
        c = next_or_alloc(d, c);
        if (!c)
            return done_op(IFS_FULL);
        cpos += csz;
    }
    if (!valid(v, c))                   /* kaputter Eintrag: laege ausser- */
        return done_op(IFS_ERR);        /* halb der Partition             */
    while (done < len && !ferr) {
        so = (unsigned)(pos - cpos);
        lba = clus_lba(v, c) + (so >> 9);
        b = so & 511;
        n = 512 - b;
        if (n > len - done)
            n = len - done;
        if (b != 0 || n < 512) {
            /* Teil eines Sektors: vorhandene Daten erhalten */
            if (pos - b < f->size) {
                if (blk_read(v->blk, lba)) {
                    ferr = IFS_ERR;
                    break;
                }
            } else
                zero_seg(DMABUF, 256);
        }
        far_copy(DMABUF, b, sel, off + done, n);
        wr(d, lba);
        if (ferr)
            break;
        done += n;
        pos += n;
        if (pos > f->size) {
            f->size = pos;
            f->flags |= IFS_F_DIRTY;
        }
        f->cache_clus = c;
        f->cache_pos = cpos;
        if (pos - cpos >= csz && done < len) {
            c = next_or_alloc(d, c);
            if (!c)
                break;                  /* voll (done ist nicht 0)        */
            cpos += csz;
        }
    }
    /* scheitert das Ende (FAT, Spurpuffer der Diskette), sind auch die
       schon gezaehlten Byte nicht sicher auf dem Datentraeger - vorher
       meldete DosWrite sie trotzdem als geschrieben */
    if (fat_flush() || (ferr && done == 0))
        return ferr ? ferr : IFS_ERR;
    return (int)done;
}

static int __far fat_close(struct ifs_file __far *f)
{
    unsigned char __far *e;
    int d = f->drive;

    ferr = 0;
    if (!(f->flags & (IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR)))
        return 0;
    e = dir_entry(d, f->dir_clus, f->dir_idx);
    if (!e)
        return IFS_ERR;
    if (f->flags & IFS_F_DIRTY) {
        put16(e, 26, f->first);
        put16(e, 28, (unsigned)f->size);
        put16(e, 30, (unsigned)(f->size >> 16));
        e[11] |= 0x20;
        stamp(e);
    }
    if (f->flags & IFS_F_TIME) {            /* FAPI_FHINFO (5.7)         */
        put16(e, 22, (unsigned)f->fsdata);
        put16(e, 24, (unsigned)(f->fsdata >> 16));
    }
    if (f->flags & IFS_F_ATTR)
        e[11] = (e[11] & 0x10) | (f->attr & 0x27);
    wr(d, de_lba);
    f->flags &= ~(IFS_F_DIRTY | IFS_F_TIME | IFS_F_ATTR);
    return done_op(0);
}

/* Datei kuerzen (DosNewSize): Kette hinter dem Cluster mit Byte size-1
   freigeben, Groesse und Eintrag beim Schliessen */
static int __far fat_truncate(struct ifs_file __far *f, unsigned long size)
{
    int d = f->drive;
    struct volume *v = &vol[d];
    unsigned long csz = 512UL << v->spc_shift, p;
    unsigned c, nx;

    ferr = 0;
    if (!(f->flags & IFS_F_WRITE) || size > f->size)
        return IFS_ERR;
    if (size == 0) {
        if (f->first)
            free_chain(d, f->first);
        f->first = 0;
    } else {
        c = f->first;
        for (p = csz; p < size && valid(v, c); p += csz)
            c = next_cluster(d, c);
        if (!valid(v, c))
            return done_op(IFS_ERR);
        nx = fat_raw(d, c);
        fat_set(d, c, v->fat16 ? 0xFFFF : 0x0FFF);
        if (valid(v, nx))
            free_chain(d, nx);
    }
    f->size = size;
    f->flags |= IFS_F_DIRTY;
    f->cache_clus = 0;
    return done_op(0);
}

/* ---- Lange Namen im eigenen Format (Stufe 3, Entscheidung des Nutzers) ---
   "EA DATA. SF" im Stamm (versteckt, System; MS-DOS-Werkzeuge sehen eine
   normale Datei). Saetze in Einheiten zu 32 Byte:
     0  'L' = langer Name, 'W' = langer Name in UTF-16, 0 = frei
     1  Laenge in Einheiten
     2  Startcluster des Verzeichnisses (32 Bit, 0 = Stamm; FAT32-fest)
     6  8.3-Name (11 Byte) - der Rueckverweis auf die Datei
     17 Laenge des Namens in Zeichen, ab 18 der Name (L: CP437, W: UTF-16
        little endian, 2 Byte je Zeichen - nur wenn der Name Zeichen
        ausserhalb von CP437 hat, Unicode Stufe 1)
   Im Verzeichniseintrag steht nichts (OS/2 nimmt Offset 14h, bei FAT32 die
   oberen Clusterbits). Zwischenspeicher: die Namen eines Verzeichnisses
   (das zuletzt gelesene) in einem Kernelsegment, sonst kostete jede Suche
   Lesezugriffe; reicht er nicht (16 KB), fehlen die uebrigen Namen. */
#define EA_HDR   18
static struct ifs_file ea_f;            /* EA DATA. SF von ea_drv         */
static int ea_drv = -1;
static signed char ea_no = -1;          /* auf ea_no gibt es keine (Stand ea_nog) */
static unsigned ea_nog;
static const char ea_n83[11] = { 'E', 'A', ' ', 'D', 'A', 'T', 'A', ' ', 'S', 'F', ' ' };
static unsigned ea_uoff;                /* ea_find: UCS-2 des Treffers, 0 = keins */

/* ein Kernelsegment fuer fat.c: Namenspuffer (EA_CSIZE) + Sprungindex
   (die GDT-Plaetze fuer Kernelsegmente sind knapp) */
static unsigned fat_ksel(void)
{
    if (!ea_csel)
        ea_csel = kseg_alloc(UNI_KSIZE);    /* + Namensgedaechtnis    */
    return ea_csel;
}
static unsigned ea_cdc;
static int ea_cdrv = -1;
static unsigned short __far *ea_ctab;    /* Codepage beim Laden        */
static unsigned char ea_rec[EA_HDR + IFS_NAMELEN + 32];

#define EAF ((struct ifs_file __far *)&ea_f)

static void ea_forget(int d)            /* Laufwerk neu/gewechselt        */
{
    if (ea_drv == d)
        ea_drv = -1;
    if (ea_cdrv == d)
        ea_cdrv = -1;
}

/* EA-Datei oeffnen; create = anlegen, wenn sie fehlt. 0 = ok */
static int ea_open(int d, int create)
{
    struct found f;
    unsigned idx;
    unsigned char save = nt_case;
    if (ea_drv == d)
        return 0;
    if (!create && ea_no == d && ea_nog == dn_gen)
        return -1;                      /* gerade erst gesucht           */
    ea_drv = -1;
    if (lookup(d, 0, ea_n83, &f) == 0) {
        ea_f.first = f.first;
        ea_f.size = f.size;
        ea_f.dir_idx = f.idx;
    } else {
        if (!create) {
            ea_no = (signed char)d;
            ea_nog = dn_gen;
            return -1;
        }
        nt_case = 0;
        idx = (unsigned)new_entry(d, 0, ea_n83, ATTR_HIDDEN | ATTR_SYSTEM, 0, &idx) ? 0xFFFF : idx;
        nt_case = save;
        if (idx == 0xFFFF)
            return -1;
        ea_f.first = 0;
        ea_f.size = 0;
        ea_f.dir_idx = idx;
    }
    ea_f.drive = (unsigned char)d;
    ea_f.attr = ATTR_HIDDEN | ATTR_SYSTEM;
    ea_f.dir_clus = 0;
    ea_f.cache_clus = 0;
    ea_f.cache_pos = 0;
    ea_f.flags = IFS_F_WRITE;
    ea_drv = d;
    return 0;
}

static unsigned ea_rd(unsigned long pos, void *buf, unsigned n)
{
    int r = fat_read(EAF, pos, KDATA, (unsigned)buf, n);
    return r < 0 ? 0 : (unsigned)r;
}

static unsigned long ea_dc(void)
{
    return ea_rec[2] | ((unsigned)ea_rec[3] << 8) |
           ((unsigned long)(ea_rec[4] | ((unsigned)ea_rec[5] << 8)) << 16);
}

/* Namen des Verzeichnisses dc in den Zwischenspeicher */
static void ea_load(int d, unsigned dc)
{
    unsigned long pos;
    unsigned u, len, k;
    unsigned char __far *c;

    if (ea_cdrv == d && ea_cdc == dc && ea_ctab == cp_utab)
        return;                         /* (CHCP: Namen neu umrechnen)    */
    ea_ctab = cp_utab;
    ea_cdrv = d;
    ea_cdc = dc;
    ea_cused = 0;
    if (!fat_ksel())
        return;
    if (ea_open(d, 0))
        return;                         /* keine EA-Datei: keine Namen    */
    c = MK_FP(ea_csel, 0);
    for (pos = 0; pos + EA_HDR <= ea_f.size; pos += (unsigned long)u << 5) {
        if (ea_rd(pos, ea_rec, EA_HDR) != EA_HDR || !(u = ea_rec[1]))
            break;
        if ((ea_rec[0] != 'L' && ea_rec[0] != 'W') || ea_dc() != dc)
            continue;
        len = ea_rec[17];
        if (ea_cused + 13 + 3 * len > EA_CSIZE)
            break;                      /* voll: Rest ohne lange Namen    */
        for (k = 0; k < 11; k++)
            c[ea_cused + k] = ea_rec[6 + k];
        c[ea_cused + 11] = (unsigned char)len;
        c[ea_cused + 12] = 0;
        if (ea_rec[0] == 'W') {         /* UTF-16 (Unicode Stufe 1)      */
            unsigned short __far *u = (unsigned short __far *)(c + ea_cused + 13 + len);
            unsigned char b;
            if (fat_read(EAF, pos + EA_HDR, ea_csel, ea_cused + 13 + len, 2 * len) != (int)(2 * len))
                break;
            for (k = 0; k < len; k++) {
                b = uni2cp(u[k]);
                if (!b)
                    b = '_', c[ea_cused + 12] = 1;
                c[ea_cused + 13 + k] = b;
            }
        } else {
            if (ea_rd(pos + EA_HDR, ea_rec + EA_HDR, len) != len)
                break;
            for (k = 0; k < len; k++) {
                unsigned char b = ea_rec[EA_HDR + k];
                if (b >= 0x80 && cp_utab) { /* CP437 -> aktive Codepage   */
                    unsigned uc = cp_uni[b - 0x80];
                    ((unsigned short __far *)(c + ea_cused + 13 + len))[k] = uc;
                    if ((b = uni2cp(uc)) == 0)
                        b = '_', c[ea_cused + 12] = 1;
                } else
                    ((unsigned short __far *)(c + ea_cused + 13 + len))[k] = b;
                c[ea_cused + 13 + k] = b;
            }
        }
        ea_cused += 13 + len + (c[ea_cused + 12] ? 2 * len : 0);
    }
}

/* langer Name zum 8.3-Eintrag e (aus dem Zwischenspeicher); 1 = gefunden */
static int ea_find(const unsigned char __far *e, char *out)
{
    unsigned char __far *c;
    unsigned o, k, len;
    if (!ea_csel || ea_cdrv < 0)
        return 0;
    c = MK_FP(ea_csel, 0);
    for (o = 0; o < ea_cused; o += 13 + len + (c[o + 12] ? 2 * len : 0)) {
        len = c[o + 11];
        for (k = 0; k < 11 && c[o + k] == e[k]; k++)
            ;
        if (k == 11) {
            for (k = 0; k < len; k++)
                out[k] = (char)c[o + 13 + k];
            out[k] = 0;
            ea_uoff = c[o + 12] ? o + 13 + len : 0;
            return 1;
        }
    }
    return 0;
}

/* der eben gefundene EA-Name geht an das Programm: Original merken */
static void uni_take_ea(const char *name)
{
    if (ea_uoff && ea_csel)
        uni_note(name, slen_f(name), ea_csel, ea_uoff);
}

/* Satz zu (dc, n83) freigeben */
static void ea_del(int d, unsigned dc, const unsigned char *n83)
{
    unsigned long pos;
    unsigned u, k;
    int fe = ferr;                      /* fat_write/fat_close loeschen ihn */
    if (ea_open(d, 0))
        return;
    for (pos = 0; pos + EA_HDR <= ea_f.size; pos += (unsigned long)u << 5) {
        if (ea_rd(pos, ea_rec, EA_HDR) != EA_HDR || !(u = ea_rec[1]))
            break;
        if ((ea_rec[0] != 'L' && ea_rec[0] != 'W') || ea_dc() != dc)
            continue;
        for (k = 0; k < 11 && ea_rec[6 + k] == n83[k]; k++)
            ;
        if (k == 11) {
            ea_rec[0] = 0;              /* frei, Laenge bleibt            */
            fat_write(EAF, pos, KDATA, (unsigned)ea_rec, 1);
        }
    }
    fat_close(EAF);
    if (fe)
        ferr = fe;
    if (ea_cdrv == d && ea_cdc == dc)
        ea_cdrv = -1;
}

/* Satz anlegen (vorher gleichnamigen freigeben); freier Satz, der gross
   genug ist, sonst ans Ende. 0 oder IFS_* */
static int ea_add(int d, unsigned dc, const char *n83, const char *name)
{
    unsigned long pos, at = 0xFFFFFFFFUL, old;
    unsigned u, len, need, k, use, uo, w437 = 0, want;
    int rc, fe = ferr;

    ea_del(d, dc, (const unsigned char *)n83);
    if (ea_open(d, 1))
        return IFS_FULL;
    for (len = 0; name[len] && len < 255; len++)
        ;
    uo = uni_find(name, len);           /* Original bekannt: Satz 'W'    */
    if (!uo && cp_utab)                 /* andere Codepage: geht es in   */
        for (k = 0; k < len; k++)       /* CP437 ('L'), sonst 'W'        */
            if ((unsigned char)name[k] >= 0x80 &&
                !uni437(cp2uni((unsigned char)name[k])))
                w437 = 1;
    need = (EA_HDR + ((uo || w437) ? 2 * len : len) + 31) >> 5;
    use = need;
    for (pos = 0; pos + EA_HDR <= ea_f.size; pos += (unsigned long)u << 5) {
        if (ea_rd(pos, ea_rec, EA_HDR) != EA_HDR || !(u = ea_rec[1]))
            break;
        if (ea_rec[0] == 0 && u >= need) {
            at = pos;                   /* freien Satz nehmen             */
            use = u;
            break;
        }
    }
    old = ea_f.size;
    if (at == 0xFFFFFFFFUL)
        at = old;
    /* am Ende ganze Einheiten schreiben, damit der naechste Satz passt */
    want = at == old ? need << 5 : EA_HDR + (uo || w437 ? 2 * len : len);
    for (k = 0; k < sizeof(ea_rec); k++)
        ea_rec[k] = 0;
    ea_rec[0] = 'L';
    ea_rec[1] = (unsigned char)use;
    ea_rec[2] = (unsigned char)dc;
    ea_rec[3] = (unsigned char)(dc >> 8);
    for (k = 0; k < 11; k++)
        ea_rec[6 + k] = (unsigned char)n83[k];
    ea_rec[17] = (unsigned char)len;
    if (uo) {                           /* W-Satz im Puffer des Tasks    */
        unsigned char __far *w = ufp(UNI_WB);
        const unsigned char __far *src = ufp(uo);
        ea_rec[0] = 'W';
        for (k = 0; k < (need << 5); k++)
            w[k] = k < EA_HDR ? ea_rec[k] : k < EA_HDR + 2 * len ? src[k - EA_HDR] : 0;
        rc = fat_write(EAF, at, ea_csel, UNI_WB, want);
    } else if (w437) {                  /* W-Satz aus der Codepage       */
        unsigned char __far *w = ufp(UNI_WB);
        ea_rec[0] = 'W';
        for (k = 0; k < (need << 5); k++)
            w[k] = k < EA_HDR ? ea_rec[k] : 0;
        for (k = 0; k < len; k++) {
            u = cp2uni((unsigned char)name[k]);
            w[EA_HDR + 2 * k] = (unsigned char)u;
            w[EA_HDR + 2 * k + 1] = (unsigned char)(u >> 8);
        }
        rc = fat_write(EAF, at, ea_csel, UNI_WB, want);
    } else {
        for (k = 0; k < len; k++) {     /* 'L' immer in CP437            */
            unsigned char b = (unsigned char)name[k];
            ea_rec[EA_HDR + k] = b >= 0x80 && cp_utab ? uni437(cp2uni(b)) : b;
        }
        rc = fat_write(EAF, at, KDATA, (unsigned)ea_rec, want);
    }
    /* Datentraeger voll: den halben Satz am Ende wieder weg. Er blieb
       stehen, und alle spaeteren Saetze lagen neben dem Raster und wurden
       nie mehr gefunden */
    if (rc != (int)want) {
        if (at == old)
            fat_truncate(EAF, at);
        if (rc >= 0)
            rc = IFS_FULL;
    }
    k = fat_close(EAF);
    if (fe)
        ferr = fe;
    if (ea_cdrv == d && ea_cdc == dc)
        ea_cdrv = -1;
    return rc < 0 ? rc : (int)k;
}

static int __far fat_remove(int d, const char *path)
{
    struct found f;
    unsigned char __far *e;

    ferr = 0;
    if (revalidate(d) || walk(d, path, &f) || f.dc == 0xFFFF)
        return IFS_ERR;
    if (f.attr & (ATTR_DIR | 0x08))
        return IFS_ERR;
    if (f.attr & (ATTR_RO | ATTR_SYSTEM | ATTR_HIDDEN))
        return IFS_DENIED;
    tun_note(d, f.dc, f.idx);           /* langen Namen merken          */
    drop_lfn(d, f.dc, f.idx);           /* lange Namen mit entfernen    */
    e = dir_entry(d, f.dc, f.idx);
    if (!e)
        return IFS_ERR;
    {
        static unsigned char on[11];
        unsigned k;
        for (k = 0; k < 11; k++)
            on[k] = e[k];
        e[0] = 0xE5;
        wr(d, de_lba);
        if (!ferr)
            free_chain(d, f.first);
        if (!vol[d].vfat)
            ea_del(d, f.dc, on);        /* EA-Satz mit entfernen         */
    }
    return done_op(0);
}

static int __far fat_mkdir(int d, const char *path)
{
    struct found par, f;
    char n[11];
    unsigned char __far *e;
    unsigned c, idx, k;
    int rc;

    ferr = 0;
    if (revalidate(d) || split(d, path, &par, n))
        return IFS_ERR;
    if (exists(d, par.first, &f))
        return IFS_EXIST;
    if (de_err)
        return IFS_ERR;
    c = alloc_cluster(d, 0);
    if (!c)
        return done_op(IFS_FULL);
    zero_cluster(d, c);
    rc = new_entry_n(d, par.first, n, ATTR_DIR, c, &idx);
    if (rc) {
        free_chain(d, c);
        return done_op(rc);
    }
    /* "." und ".." */
    if (blk_read(vol[d].blk, clus_lba(&vol[d], c)))
        return done_op(IFS_ERR);
    e = dma();
    for (k = 0; k < 11; k++)
        e[k] = e[32 + k] = ' ';
    e[0] = e[32] = e[33] = '.';
    e[11] = e[32 + 11] = ATTR_DIR;
    stamp(e);
    stamp(e + 32);
    put16(e, 26, c);
    put16(e, 32 + 26, par.first);
    wr(d, clus_lba(&vol[d], c));
    return done_op(0);
}

static int __far fat_rmdir(int d, const char *path)
{
    struct found f;
    unsigned char __far *e;
    unsigned i;

    ferr = 0;
    if (revalidate(d) || walk(d, path, &f) || f.first == 0 || !(f.attr & ATTR_DIR))
        return IFS_ERR;
    for (i = 0; (e = dir_entry(d, f.first, i)) != 0; i++) {
        if (e[0] == 0)
            break;
        if (kind(e) == 1 && e[0] != '.')
            return IFS_DENIED;          /* nicht leer                   */
    }
    if (de_err)                         /* unlesbar ist nicht leer      */
        return IFS_ERR;
    drop_lfn(d, f.dc, f.idx);
    e = dir_entry(d, f.dc, f.idx);
    if (!e)
        return IFS_ERR;
    {
        static unsigned char on[11];
        unsigned k;
        for (k = 0; k < 11; k++)
            on[k] = e[k];
        e[0] = 0xE5;
        wr(d, de_lba);
        if (!ferr)
            free_chain(d, f.first);
        if (!vol[d].vfat)
            ea_del(d, f.dc, on);
    }
    return done_op(0);
}

/* umbenennen oder verschieben (gleiches Laufwerk) */
static int __far fat_move(int d, const char *from, const char *to)
{
    static unsigned char ent[32];
    struct found f, par, g;
    char n[11];
    unsigned char __far *e;
    unsigned idx, k;
    unsigned c;
    int rc;

    ferr = 0;
    if (revalidate(d) || walk(d, from, &f) || (f.attr & ATTR_DIR && f.first == 0))
        return IFS_ERR;
    if (f.attr & 0x08)
        return IFS_ERR;
    if (split(d, to, &par, n))
        return IFS_ERR;
    if (exists(d, par.first, &g) && !(g.dc == f.dc && g.idx == f.idx))
        return IFS_EXIST;               /* (nur Schreibung aendern geht) */
    if (de_err)
        return IFS_ERR;
    /* in sich selbst? Der Kernel vergleicht nur die Namen, LANGER~1 und
       "Langer Name" sind aber dasselbe Verzeichnis: von unten nachsehen */
    if (f.attr & ATTR_DIR)
        for (c = par.first, k = 0; c && k < 256; k++) {
            if (c == f.first)
                return IFS_ERR;
            e = dir_entry(d, c, 1);
            if (!e || e[0] != '.' || e[1] != '.')
                break;
            c = e[26] | ((unsigned)e[27] << 8);
        }
    if (walk(d, from, &f))              /* lookup hat DMABUF benutzt    */
        return IFS_ERR;
    tun_note(d, f.dc, f.idx);           /* langen Namen merken          */
    drop_lfn(d, f.dc, f.idx);           /* alter langer Name passt nicht mehr */
    tun_take(d, par.first, n, ln_buf);  /* Ziel erbt ihn ggf. (Tunneling) */
    if (par.first == f.dc && !ln_buf[0]) {  /* gleiches Verzeichnis, 8.3 */
        e = dir_entry(d, f.dc, f.idx);
        if (!e)
            return IFS_ERR;
        for (k = 0; k < 11; k++)
            ent[k] = e[k], e[k] = (unsigned char)n[k];
        e[12] = nt_case;
        wr(d, de_lba);
        if (!vol[d].vfat)
            ea_del(d, f.dc, ent);
        return done_op(0);
    }
    e = dir_entry(d, f.dc, f.idx);
    if (!e)
        return IFS_ERR;
    far_copy(KDATA, (unsigned)ent, DMABUF, FP_OFF(e), 32);
    e[0] = 0xE5;                        /* alten Platz frei, damit ein    */
    wr(d, de_lba);                      /* langer Name ihn nutzen kann    */
    if (ln_buf[0] && vol[d].vfat)
        rc = new_entry_lfn(d, par.first, ln_buf, n, ent[11], 0, &idx);
    else
        rc = dir_slot(d, par.first, &idx);
    if (rc) {                           /* kein Platz: Eintrag zurueck    */
        e = dir_entry(d, f.dc, f.idx);
        if (e) {
            e[0] = ent[0];
            wr(d, de_lba);
        }
        return done_op(rc);
    }
    e = dir_entry(d, par.first, idx);
    if (!e)
        return done_op(IFS_ERR);
    far_copy(DMABUF, FP_OFF(e), KDATA, (unsigned)ent, 32);
    for (k = 0; k < 11; k++)
        e[k] = (unsigned char)n[k];
    e[12] = ln_buf[0] ? 0 : nt_case;
    wr(d, de_lba);                      /* (alter Platz ist schon frei)   */
    if (!vol[d].vfat) {                 /* EA: Satz umziehen              */
        ea_del(d, f.dc, ent);
        if (ln_buf[0])
            ea_add(d, par.first, n, ln_buf);
    }
    if ((f.attr & ATTR_DIR) && !ferr && par.first != f.dc) { /* ".." zeigt auf das neue Elternverzeichnis */
        e = dir_entry(d, f.first, 1);
        if (e && e[0] == '.' && e[1] == '.') {
            put16(e, 26, par.first);
            wr(d, de_lba);
        }
    }
    return done_op(0);
}

/* freier Platz in Bytes */
/* freie Cluster: einmal zaehlen, danach fuehrt fat_set() den Zaehler mit.
   FAT16 sektorweise direkt im Cache - 65536 Einzelaufrufe kosten auf dem
   286 spuerbar Zeit. */
static int __far fat_space(int d, unsigned long *r)
{
    struct volume *v = &vol[d];
    unsigned c, n = 0, end = v->clusters + 2, k, last;

    if (revalidate(d))
        return IFS_ERR;
    if (!v->nfree_ok) {
        if (v->fat16) {
            for (c = 2; c < end && c >= 2; c = last + 1) {
                if (fat_load(d, c >> 8))
                    return IFS_ERR;
                last = c | 255;
                if (last >= end)
                    last = end - 1;
                for (k = c; ; k++) {
                    if (fcache[(k & 255) * 2] == 0 && fcache[(k & 255) * 2 + 1] == 0)
                        n++;
                    if (k == last)
                        break;
                }
                if (last == 0xFFFF)
                    break;
            }
        } else {
            for (c = 2; c < end; c++)
                if (fat_raw(d, c) == 0)
                    n++;
        }
        v->nfree = n;
        v->nfree_ok = 1;
    }
    {                                   /* Bytes (FAT16: unter 4 GB), KB */
        unsigned sh = v->spc_shift + 9;
        r[0] = shl((unsigned long)v->nfree, sh);
        r[1] = sh >= 10 ? shl((unsigned long)v->nfree, sh - 10) : v->nfree >> 1;
    }
    return 0;
}

/* Attribute und/oder Zeitstempel eines Eintrags setzen */
static int __far fat_setinfo(int d, const char *path, unsigned mask, unsigned attr,
                       unsigned date, unsigned time)
{
    struct found f;
    unsigned char __far *e;

    ferr = 0;
    if (revalidate(d) || walk(d, path, &f) || f.dc == 0xFFFF)
        return IFS_ERR;
    e = dir_entry(d, f.dc, f.idx);
    if (!e)
        return IFS_ERR;
    if (mask & 1)
        e[11] = (unsigned char)((e[11] & (ATTR_DIR | 0x08)) |
                                (attr & (ATTR_RO | ATTR_HIDDEN | ATTR_SYSTEM | 0x20)));
    if (mask & 2) {
        put16(e, 22, time);
        put16(e, 24, date);
    }
    wr(d, de_lba);
    return done_op(0);
}

/* Datentraegerbezeichnung: Eintrag mit Attribut 08h im Stamm, dazu die
   Kopie im erweiterten BPB (ab 2Bh, wenn Signatur 29h) */
static int __far fat_label(int d, char *lbl, unsigned long *serial, const char *nl)
{
    unsigned char __far *e;
    unsigned i, k, found = 0xFFFF;
    char n[11];

    ferr = 0;
    if (revalidate(d))
        return IFS_ERR;
    lbl[0] = 0;
    for (i = 0; (e = dir_entry(d, 0, i)) != 0 && e[0]; i++)
        if (e[0] != 0xE5 && e[11] != 0x0F && (e[11] & 0x08)) {
            for (k = 0; k < 11; k++)
                lbl[k] = (char)e[k];
            for (k = 11; k && lbl[k - 1] == ' '; k--)
                ;
            lbl[k] = 0;
            found = i;
            break;
        }
    *serial = 0;
    if (blk_read(vol[d].blk, vol[d].start) == 0 && dma()[38] == 0x29)
        *serial = rd32(39);
    if (!nl)
        return 0;
    for (k = 0; k < 11; k++)
        n[k] = *nl ? *nl++ : ' ';
    if (found != 0xFFFF) {
        e = dir_entry(d, 0, found);
        if (!e)
            return IFS_ERR;
        if (n[0] == ' ')
            e[0] = 0xE5;                /* Bezeichnung loeschen        */
        else
            for (k = 0; k < 11; k++)
                e[k] = (unsigned char)n[k];
        stamp(e);
        wr(d, de_lba);
    } else if (n[0] != ' ') {
        int rc = new_entry(d, 0, n, 0x08, 0, &i);
        if (rc)
            return rc;
    }
    if (!ferr && blk_read(vol[d].blk, vol[d].start) == 0 && dma()[38] == 0x29) {
        for (k = 0; k < 11; k++)
            dma()[43 + k] = n[0] == ' ' ? "NO NAME    "[k] : n[k];
        wr(d, vol[d].start);
    }
    return done_op(0);
}

/* Pfad -> 8.3-Namen (shortn) oder Namen in Originalschreibung */
static int __far fat_namepath(int d, const char *path, char *out, int shortn)
{
    struct found f;
    char n[11], s[IFS_NAMELEN];
    const char *p = path, *q;
    unsigned o = 0, k;
    unsigned char __far *e;

    f.first = 0;
    f.attr = ATTR_DIR;
    while (*p == '\\')
        p++;
    out[0] = 0;
    while (*p) {
        for (q = p; *q && *q != '\\'; q++)
            ;
        if (!(f.attr & ATTR_DIR) ||
            lookup_name(d, f.first, p, (unsigned)(q - p),
                        to83(p, (unsigned)(q - p), n) ? 0 : n, &f) ||
            !(e = dir_entry(d, f.dc, f.idx)))
            return -1;
        name83(e, s);
        if (!shortn && !vol[d].vfat) {  /* EA: Name aus dem Zwischenspeicher */
            ea_load(d, f.dc);
            e = dir_entry(d, f.dc, f.idx);
            if (e && ea_find(e, ea_tmp)) {
                uni_take_ea(ea_tmp);
                for (k = 0; ea_tmp[k] && k < IFS_NAMELEN - 1; k++)
                    s[k] = ea_tmp[k], s[k + 1] = 0;
            }
        } else if (!shortn) {           /* langen Namen dazu suchen      */
            unsigned i = f.idx;
            unsigned char __far *x;
            lfn_have = 0;
            if (i > 20)
                i -= 20;
            else
                i = 0;
            for (; i <= f.idx && (x = dir_entry(d, f.dc, i)) != 0; i++)
                if (!lfn_feed(x) && i < f.idx)
                    lfn_have = 0;
            if (x && lfn_valid(x)) {
                uni_take_lfn();
                for (k = 0; lfn[k] && k < IFS_NAMELEN - 1; k++)
                    s[k] = lfn[k], s[k + 1] = 0;
            }
            else if (x) {               /* NT-Kleinschreibung            */
                unsigned dot = 0;
                for (k = 0; s[k]; k++)
                    if (s[k] == '.')
                        dot = 1;
                    else if (s[k] >= 'A' && s[k] <= 'Z' && (x[12] & (dot ? 0x10 : 0x08)))
                        s[k] = (char)(s[k] + 32);
            }
        }
        for (k = 0; s[k]; k++)
            ;
        if (o + 1 + k >= IFS_PATHLEN)
            return -1;
        out[o++] = '\\';
        for (k = 0; s[k]; k++)
            out[o++] = s[k];
        out[o] = 0;
        p = q;
        while (*p == '\\')
            p++;
    }
    if (!o) {
        out[0] = '\\';
        out[1] = 0;
    }
    return 0;
}

struct ifs_driver fat_driver = {
    "FAT", fat_mount, fat_open, fat_read, fat_readdir, fat_isdir,
    fat_create, fat_write, fat_close, fat_remove, fat_mkdir, fat_rmdir,
    fat_move, fat_space, fat_setinfo, fat_label, fat_namepath, fat_truncate
};

/* ---- IFS-Verteiler ----------------------------------------------------- */
int __far ifs_mount(int drive, int blk, unsigned long start, struct ifs_driver *drv)
{
    struct volume *v = &vol[drive];
    v->blk = blk;
    v->start = start;
    v->drv = drv;
    v->locked = 0;
    if (drv->mount(drive))
        return -1;
    v->used = 1;
    return 0;
}

unsigned char ifs_notready;

/* Diskette A: beim Start von Festplatte erst beim ersten Zugriff */
int floppy_lazy;

/* Ist die Datei canon schon unter ihrem anderen Namen (LANGER~1.TXT statt
   "Langer Name.txt") offen - zum Schreiben, mit wr ueberhaupt? in_use
   (kernel.c) vergleicht nur Pfade: DOS-Programme kennen aber nur den
   Kurznamen, und DEL gab die Cluster einer offenen Datei frei. Ohne '~'
   in einem der Pfade gibt es keinen zweiten Namen. */
static int tilde(const char __far *p)
{
    while (*p && *p != '~')
        p++;
    return *p;
}
int __far fat_same(int d, const char *canon, int wr)
{
    struct found f;
    unsigned k, n = 0, pass;
    if (d < 0 || d >= NDRIVE || !vol[d].used || vol[d].drv != &fat_driver)
        return 0;
    for (pass = 0; pass < 2; pass++) {
        for (k = 1; k < nfiles; k++)
            if (files[k].refs && files[k].kind == OF_FILE && files[k].f.drive == d &&
                (wr || (files[k].f.flags & IFS_F_WRITE))) {
                if (!pass)
                    n |= tilde(files[k].path) ? 3 : 1;
                else if (files[k].f.dir_idx == f.idx && files[k].f.dir_clus == f.dc)
                    return 1;
            }
        if (!n || (n == 1 && !tilde(canon)))
            return 0;
        if (!pass) {
            if (revalidate(d) || walk(d, canon, &f) || f.dc == 0xFFFF)
                return 0;
        }
    }
    return 0;
}

/* Laufwerk vorhanden (auch unformatiert: FORMAT, DosOpenDrive) */
int __far vol_present(int d)
{
    if ((unsigned)d >= NDRIVE)
        return 0;
    if (d < 2 && !vol[d].used && (floppy_lazy & (1 << d))) {
        blk_media(vol[d].blk);          /* Format erkennen            */
        if (blk_nomedia(vol[d].blk))
            ifs_notready = 1;           /* leer: FAPI meldet "nicht bereit" */
        else
            ifs_mount(d, vol[d].blk, 0, &fat_driver);
    }
    if (d >= 2 && !vol[d].used && vol[d].present && IS_REM(vol[d].blk))
        revalidate(d);                  /* Wechselplatte: Medium da?   */
    return vol[d].used || vol[d].present;
}

/* Wechselplatte/Diskette jetzt pruefen (SELECTDISK, QFSInfo) */
int __far vol_check(int d)
{
    return revalidate(d);
}

/* Dateisystem eingehaengt; gesperrte Laufwerke (CHKDSK /F, FORMAT) sind zu */
static int vol_ok(int d)
{
    return vol_present(d) && vol[d].used && !vol[d].locked;
}
#define VOL_OK(d) vol_ok(d)

int __far ifs_open(int drive, const char *path, struct ifs_file __far *f)
{
    return VOL_OK(drive) ? vol[drive].drv->open(drive, path, f) : -1;
}

int __far ifs_read(struct ifs_file __far *f, unsigned long pos, unsigned sel,
             unsigned off, unsigned len)
{
    return VOL_OK(f->drive) ? vol[f->drive].drv->read(f, pos, sel, off, len) : -1;
}

int __far ifs_readdir(int drive, const char *dir, unsigned n, struct ifs_dirent *d)
{
    return VOL_OK(drive) ? vol[drive].drv->readdir(drive, dir, n, d) : -1;
}

int __far ifs_namepath(int drive, const char *path, char *out, int shortn)
{
    if (VOL_OK(drive) && vol[drive].drv->namepath)
        return vol[drive].drv->namepath(drive, path, out, shortn);
    return -1;
}

int __far ifs_isdir(int drive, const char *path)
{
    return VOL_OK(drive) ? vol[drive].drv->isdir(drive, path) : 0;
}

#define HAS(d, fn) (VOL_OK(d) && vol[d].drv->fn)

/* vor jedem Schreiben: Laufwerk als "in Benutzung" markieren */
static void mark_in_use(int d)
{
    struct volume *v = &vol[d];
    unsigned val;

    if (!v->in_use && v->drv == &mod_driver && v->start && !v->locked) {
        v->in_use = 1;                  /* Partition eines Moduls (HPFS) */
        mod_state(d, 1);
        return;
    }
    if (v->in_use || v->drv != &fat_driver || !v->fat16 || IS_FLOPPY(v->blk) ||
        v->locked)
        return;
    v->in_use = 1;
    val = fat_raw(d, 1);
    if (IS_REM(v->blk)) {               /* Wechselplatte: Merker bleibt
                                           "sauber" (ScanDisk von MS-DOS
                                           6.22 haelt 7FFFh fuer ein
                                           fehlendes Datentraegerbyte) */
        if (!(val & CLEAN_BIT)) {       /* alter Merker: zuruecksetzen  */
            fat_set(d, 1, val | CLEAN_BIT);
            bc_sync = 1;
            fat_flush();
            bc_sync = 0;
        }
        return;
    }
    if (val & CLEAN_BIT) {              /* sofort auf die Platte, vor   */
        fat_set(d, 1, val & ~CLEAN_BIT);    /* allen verzoegerten Daten */
        bc_sync = 1;
        fat_flush();
        bc_sync = 0;
    }
}

/* Laufwerk sauber abmelden (Sauber-Bit) - beim Herunterfahren und vor
   dem Auswerfen einer Wechselplatte */
void __far ifs_clean(int d)
{
    unsigned val;

    if (vol[d].wbad)                    /* Daten verloren: CHKDSK soll   */
        return;                         /* beim naechsten Start pruefen  */
    if (vol[d].used && vol[d].in_use && !vol[d].locked && vol[d].drv == &mod_driver) {
        mod_state(d, 0);                /* Modul (HPFS) meldet sauber ab */
        vol[d].in_use = 0;
        return;
    }
    if (vol[d].used && vol[d].in_use && !vol[d].locked) {
        val = fat_raw(d, 1);
        fat_set(d, 1, val | CLEAN_BIT);
        bc_sync = 1;
        fat_flush();
        bc_sync = 0;
        vol[d].in_use = 0;
    }
}

void __far ifs_shutdown(void)
{
    int d;

    for (d = 0; d < NDRIVE; d++)
        ifs_clean(d);
}

#define MARK(d) do { rd_drive = -1; if (VOL_OK(d)) mark_in_use(d); } while (0)

int __far ifs_create(int drive, const char *path, struct ifs_file __far *f)
{
    MARK(drive);
    return HAS(drive, create) ? vol[drive].drv->create(drive, path, f) : IFS_WP;
}

int __far ifs_write(struct ifs_file __far *f, unsigned long pos, unsigned sel,
              unsigned off, unsigned len)
{
    MARK(f->drive);
    if (len > 0xFFFFFFFFUL - pos) {     /* 4 GB sind voll: die Stelle liefe */
        len = (unsigned)(0xFFFFFFFFUL - pos);   /* um, und der Rest kaeme */
        if (!len)                       /* ueber den Anfang der Datei     */
            return IFS_FULL;
    }
    return HAS(f->drive, write) ? vol[f->drive].drv->write(f, pos, sel, off, len) : IFS_WP;
}

/* Groesse setzen: kuerzen ueber den Treiber, verlaengern mit Nullen */
/* Lage einer Datei auf dem Geraet (5.4, aus 6.1 fuer die Auslagerungs-
   datei): Bereiche aus je 8 Byte (Stelle in der Datei, Sektor auf dem
   Geraet, beide in 512er-Einheiten) nach sel:off, hoechstens max ->
   Anzahl der Bereiche, -1 = kein FAT-Laufwerk oder kaputte Kette */
int __far ifs_bmap(struct ifs_file __far *f, unsigned sel, unsigned off, unsigned max)
{
    int d = f->drive;
    struct volume *v = &vol[d];
    unsigned long need, u = 0, lba, nl = 0;
    unsigned n = 0, k, c;

    if (d >= 0 && d < NDRIVE && v->used && v->drv == &mod_driver && v->start)
        return mod_bmap(f, sel, off, max);      /* Partition eines Moduls */
    if (d < 0 || d >= NDRIVE || !v->used || v->drv != &fat_driver)
        return -1;
    need = (f->size + 511) >> 9;
    for (c = (unsigned)f->first; u < need; c = next_cluster(d, c)) {
        if (!valid(v, c))
            return -1;
        lba = clus_lba(v, c);
        if (!n || lba != nl) {          /* neuer Bereich                 */
            if (n < max) {
                k = off + n * 8;
                *(unsigned long __far *)MK_FP(sel, k) = u;
                *(unsigned long __far *)MK_FP(sel, k + 4) = lba;
            }
            if (n < 0x7FFF)
                n++;
        }
        u += v->spc;
        nl = lba + v->spc;
    }
    return (int)n;
}

/* leere Datei soll size Byte bekommen: Belegungszeiger (hint) auf einen
   freien Lauf passender Laenge stellen - fat_write haengt dann Cluster fuer
   Cluster dahinter an, die Datei liegt am Stueck (SYS: ATDOS.SYS, wie OS/2
   OS2KRNL; main 31d2244, 18.12.2026). Kein Lauf: alles wie bisher */
static void fat_prealloc(int d, unsigned long size)
{
    struct volume *v = &vol[d];
    unsigned long kl = (((size + 511) >> 9) + v->spc - 1) >> v->spc_shift;
    unsigned c = v->hint, run = 0, beg = 0, k, b;
    unsigned long n;

    if (kl > v->clusters)
        return;
    k = (unsigned)kl;
    for (n = 0; n < (unsigned long)v->clusters + k; n++, c++) {
        if (!valid(v, c)) {
            c = 2;
            run = 0;
        }
        if (!run) {
            unsigned long rest = (unsigned long)v->clusters + k - n;
            b = fat_belegt(d, c, rest > 0xFFFFUL ? 0xFFFFU : (unsigned)rest);
            if (b) {
                n += b - 1;
                c += b - 1;
                continue;
            }
        }
        if (fat_raw(d, c) != 0) {
            run = 0;
            continue;
        }
        if (!run++)
            beg = c;
        if (run >= k) {
            v->hint = beg;
            return;
        }
    }
}

int __far ifs_setsize(struct ifs_file __far *f, unsigned long size)
{
    static char zero[512];
    unsigned n;
    int r;
    MARK(f->drive);
    if (!HAS(f->drive, write) || !(f->flags & IFS_F_WRITE))
        return IFS_WP;
    if (size < f->size)
        return HAS(f->drive, truncate) ? vol[f->drive].drv->truncate(f, size) : IFS_DENIED;
    if (!f->size && size > 512) {       /* leer: Platz am Stueck suchen  */
        if (vol[f->drive].drv == &mod_driver)
            mod_prealloc(f, size);
        else if (vol[f->drive].drv == &fat_driver)
            fat_prealloc(f->drive, size);
    }
    while (f->size < size) {
        n = size - f->size > sizeof(zero) ? sizeof(zero) : (unsigned)(size - f->size);
        r = vol[f->drive].drv->write(f, f->size, KDATA, (unsigned)zero, n);
        if (r < 0)
            return r;
        if (r == 0)
            return IFS_FULL;
    }
    return 0;
}

int __far ifs_close(struct ifs_file __far *f)
{
    return HAS(f->drive, close) ? vol[f->drive].drv->close(f) : 0;
}

int __far ifs_remove(int drive, const char *path)
{
    MARK(drive);
    return HAS(drive, remove) ? vol[drive].drv->remove(drive, path) : IFS_WP;
}

int __far ifs_mkdir(int drive, const char *path)
{
    MARK(drive);
    return HAS(drive, mkdir) ? vol[drive].drv->mkdir(drive, path) : IFS_WP;
}

int __far ifs_rmdir(int drive, const char *path)
{
    MARK(drive);
    return HAS(drive, rmdir) ? vol[drive].drv->rmdir(drive, path) : IFS_WP;
}

int __far ifs_move(int drive, const char *from, const char *to)
{
    MARK(drive);
    return HAS(drive, move) ? vol[drive].drv->move(drive, from, to) : IFS_WP;
}

int __far ifs_setinfo(int d, const char *path, unsigned mask, unsigned attr,
                unsigned date, unsigned time)
{
    MARK(d);
    return HAS(d, setinfo) ? vol[d].drv->setinfo(d, path, mask, attr, date, time) : IFS_WP;
}

int __far ifs_label(int d, char *lbl, unsigned long *serial, const char *newlbl)
{
    if (newlbl)
        MARK(d);
    if (!HAS(d, label)) {
        if (ifs_notready)
            return IFS_ERR;
        lbl[0] = 0;
        *serial = 0;
        return newlbl ? IFS_WP : 0;
    }
    return vol[d].drv->label(d, lbl, serial, newlbl);
}

int __far ifs_space(int drive, unsigned long *r)
{
    if (!VOL_OK(drive))
        return IFS_ERR;
    r[0] = r[1] = 0;
    if (!vol[drive].drv->space)
        return 0;                       /* nur lesbar (CD): nichts frei */
    return vol[drive].drv->space(drive, r);
}

/* Laufwerk from nach to verschieben, die dazwischen rutschen eins nach
   hinten (from > to). Nur beim Start, solange keine Datei offen ist. */
void __far vol_move(int from, int to)
{
    static struct volume tmp;
    int d;

    if (from <= to)
        return;
    fat_flush();
    fc_drive = -1;
    fc_dirty = 0;
    dir_cache_reset();
    tmp = vol[from];
    for (d = from; d > to; d--)
        vol[d] = vol[d - 1];
    vol[to] = tmp;
}

/* nach DosOpenDrive (Sperre aufgehoben): alles Zwischengespeicherte des
   Laufwerks verwerfen und neu einhaengen - CHKDSK /F kann FAT und
   Verzeichnisse geaendert haben */
/* Laufwerk ganz abmelden (Treiber wird entladen): Caches weg, Eintrag leer */
void __far vol_drop(int d)
{
    unsigned char *p = (unsigned char *)&vol[d];
    unsigned i;
    fat_flush();
    if (fc_drive == d) {
        fc_drive = -1;
        fc_dirty = 0;
    }
    dir_cache_reset();
    for (i = 0; i < sizeof(vol[d]); i++)
        p[i] = 0;
}

void __far vol_reset(int d)
{
    int m;
    fat_flush();
    if (fc_drive == d) {
        fc_drive = -1;
        fc_dirty = 0;
    }
    dir_cache_reset();
    m = vol[d].drv == &mod_driver && vol[d].start;
    if (m) {
        vol[d].used = mod_remount(d) == 0;  /* Modul: alles neu einlesen */
        if (!vol[d].used) {             /* FORMAT /FS:FAT auf HPFS      */
            vol[d].drv = &fat_driver;
            vol[d].used = fat_mount(d) == 0;
        }
    } else if (vol[d].drv)              /* FORMAT: jetzt evtl. lesbar  */
        vol[d].used = vol[d].drv->mount(d) == 0;
    mod_refit(d, m);                    /* FORMAT: Module fragen (modfs) */
}

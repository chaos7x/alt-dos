/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * TARFS.IFS - Vorlage fuer ein nur lesendes Dateisystem: ein tar-Archiv
 * (USTAR), das ohne alles auf einer Partition liegt
 *
 * CONFIG.SYS: IFS=TARFS.IFS. Datentraeger anlegen, z. B. unter Linux:
 *   tar --format=ustar -cf /dev/sdX1 -C Verzeichnis .
 * Der Typ der Partition darf alles ausser FAT und "erweitert" sein (83h).
 *
 * Ein IFS-Modul ist aufgebaut wie ein Treiber (FX 2: Code und Daten in
 * eigenen Segmenten). Nach DRV_INIT bekommt es nur noch struct ifs_req
 * (ifsmod.h). Regeln:
 *   - SS != DS: keine Adressen lokaler Variablen weitergeben.
 *   - DH_BLKREAD kann schlafen, waehrenddessen darf ein Auftrag fuer ein
 *     ANDERES Laufwerk kommen. Was ueber einen Lesezugriff hinweg gilt,
 *     gehoert deshalb in einen Zustand je Datentraeger (iso9660.c zeigt
 *     das mit mehreren Plaetzen). Diese Vorlage macht es sich einfach und
 *     bedient genau eine Partition.
 *   - Der Block liegt im DMA-Puffer des Kernels nur bis zum naechsten
 *     Lesen: gleich auswerten oder kopieren.
 *   - Unbekannte Auftraege: status und result nicht anfassen.
 */
#include "drvlib.h"
#include "ifsmod.h"

#define IREQ ((struct ifs_req __far *)MK_FP(req_sel, req_off))

static unsigned dmasel;                 /* DMA-Puffer des Kernels         */
static unsigned dev = 0xFFFF;           /* unsere Partition               */
static unsigned long start, ende;

/* Eintrag, den such() gefunden hat */
static struct {
    unsigned long kopf, laenge;         /* Block des Kopfs, Dateigroesse  */
    unsigned char dir;
    char name[101], alias[13];          /* letzter Teil des Pfads         */
    unsigned date, time;
} e;
static char pfad[101];                  /* Name aus dem Kopf              */

static char gross(char c)
{
    return (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
}

static unsigned char __far *lies(unsigned long blk)     /* 0 = Fehler     */
{
    unsigned long l = start + blk;
    if (blk >= ende || devhlp(DH_BLKREAD, (unsigned)(l >> 16), dev, (unsigned)l))
        return 0;
    return MK_FP(dmasel, 0);
}

static unsigned long oktal(const unsigned char __far *p, unsigned n)
{
    unsigned long v = 0;
    for (; n && *p == ' '; p++, n--)
        ;
    for (; n && *p >= '0' && *p <= '7'; p++, n--)
        v = (v << 3) | (*p & 7);
    return v;
}

static int ist_tar(const unsigned char __far *b)
{
    return b[257] == 'u' && b[258] == 's' && b[259] == 't' && b[260] == 'a' && b[261] == 'r';
}

/* Sekunden seit 1970 (UTC) -> FAT-Datum und -Uhrzeit. 32-Bit-Division
   gibt es ohne Laufzeitbibliothek nicht: abziehen und zaehlen. */
static void zeit(unsigned long t)
{
    static const unsigned char mt[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    unsigned j = 1970, tag, m, s, n;
    for (; t >= 366UL * 86400UL || (t >= 365UL * 86400UL && (j & 3)); j++)
        t -= (j & 3) ? 365UL * 86400UL : 366UL * 86400UL;
    for (tag = 0; t >= 86400UL; tag++)
        t -= 86400UL;
    for (s = 0; t >= 3600UL; s++)       /* s = Stunde, t = Rest           */
        t -= 3600UL;
    for (m = 0; m < 11; m++) {
        n = mt[m] + (m == 1 && !(j & 3));
        if (tag < n)
            break;
        tag -= n;
    }
    n = (unsigned)t;
    e.time = s << 11 | n / 60 << 5 | n % 60 / 2;
    e.date = j < 1980 ? 0x21 : (j - 1980) << 9 | (m + 1) << 5 | (tag + 1);
}

static int gueltig83(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '~';
}

/* 8.3-Ersatzname fuer Programme ohne lange Namen: NAME~n.EXT mit n =
   Nummer im Verzeichnis, also eindeutig und immer gleich. Leer, wenn der
   Name schon 8.3 ist. */
static void kurzname(unsigned nr)
{
    static char z[6];
    unsigned i, k, punkt = 0xFFFF, gut = 1, max;
    char c;
    for (i = 0; e.name[i]; i++)
        if (e.name[i] == '.')
            punkt = i;
    if (punkt == 0)                     /* .profile: keine Endung         */
        punkt = 0xFFFF;
    for (k = 0; e.name[k]; k++)
        if (k != punkt && !gueltig83(gross(e.name[k])))
            gut = 0;
    if (punkt == 0xFFFF)
        punkt = k;
    e.alias[0] = 0;
    if (gut && punkt <= 8 && k <= punkt + 4 && k != punkt + 1)
        return;
    udec(z, nr + 1);
    for (max = 7; z[7 - max]; max--)    /* Platz vor ~n                   */
        ;
    for (i = k = 0; i < punkt && k < max; i++) {
        c = gross(e.name[i]);
        if (gueltig83(c))
            e.alias[k++] = c;
    }
    e.alias[k++] = '~';
    for (i = 0; z[i]; i++)
        e.alias[k++] = z[i];
    if (e.name[punkt]) {
        e.alias[k++] = '.';
        for (i = punkt + 1, max = k + 3; e.name[i] && k < max; i++) {
            c = gross(e.name[i]);
            if (gueltig83(c))
                e.alias[k++] = c;
        }
    }
    e.alias[k] = 0;
}

static int gleich(const char *a, const char __far *b, unsigned n)
{
    while (n && *a && gross(*a) == gross(*b)) {
        a++;
        b++;
        n--;
    }
    return !n && !*a;
}

/* Eintrag im Verzeichnis dir (Pfad im Archiv ohne "/" vorn und hinten, ""
   = Stamm) suchen: nach Nummer (name = 0) oder Name (n Zeichen)
   -> 0 gefunden (e gefuellt), 1 nicht, 2 Lesefehler */
static char dir[101];
static int such(unsigned nummer, const char __far *name, unsigned n)
{
    unsigned char __far *b;
    unsigned long k = 0, g;
    unsigned i, d, nr = 0;
    unsigned char typ;

    for (;;) {
        if (!(b = lies(k)))
            return 2;
        if (!ist_tar(b))                /* Nullblock: Ende des Archivs    */
            return 1;
        g = oktal(b + 124, 12);
        typ = b[156];
        d = b[0] == '.' && b[1] == '/' ? 2 : 0;
        for (i = 0; i < 100 && b[d + i] && d + i < 100; i++)
            pfad[i] = b[d + i];
        if (i && pfad[i - 1] == '/')    /* Verzeichnisse enden mit /      */
            i--;
        pfad[i] = 0;
        for (d = 0; dir[d] && gross(pfad[d]) == gross(dir[d]); d++)
            ;
        if (!dir[d] && (!d || pfad[d++] == '/') && pfad[d] && !b[345] &&
            (typ == '0' || typ == 0 || typ == '5')) {
            for (i = d; pfad[i] && pfad[i] != '/'; i++)
                ;
            if (!pfad[i]) {             /* direkt in dir, nicht tiefer    */
                for (i = 0; pfad[d + i]; i++)   /* ohne Umlaute aus UTF-8 */
                    e.name[i] = (pfad[d + i] & 0x80) || pfad[d + i] < ' ' ? '_' : pfad[d + i];
                e.name[i] = 0;
                kurzname(nr);
                if (name ? gleich(e.name, name, n) || gleich(e.alias, name, n) : nr == nummer) {
                    e.kopf = k;
                    e.laenge = typ == '5' ? 0 : g;
                    e.dir = typ == '5';
                    zeit(oktal(b + 136, 12));
                    return 0;
                }
                nr++;
            }
        }
        k += 1 + ((g + 511) >> 9);
    }
}

/* kanonischen Pfad (\DIR\DATEI) ablaufen; dir = Pfad des Eintrags im
   Archiv -> 0 gefunden; der Stamm ist ein Verzeichnis ohne Eintrag */
static int lauf(const char __far *p)
{
    unsigned i, k = 0;
    dir[0] = 0;
    e.dir = 1;
    e.laenge = 0;
    while (*p == '\\')
        p++;
    while (*p) {
        for (i = 0; p[i] && p[i] != '\\'; i++)
            ;
        if (!e.dir || such(0, p, i))
            return 1;
        for (k = 0; pfad[k]; k++)       /* Schreibung des Archivs         */
            dir[k] = pfad[k];
        dir[k] = 0;
        p += i;
        while (*p == '\\')
            p++;
    }
    return 0;
}

static void lesen(struct ifs_req __far *r)
{
    unsigned char __far *b, __far *z = MK_FP(r->sel, r->off);
    unsigned len = r->len, fertig = 0, o, n, i;

    r->result = 0;
    if (r->pos < r->f.size && r->f.size - r->pos < len)
        len = (unsigned)(r->f.size - r->pos);
    if (r->pos >= r->f.size)
        len = 0;
    while (fertig < len) {
        if (!(b = lies(r->f.fsdata + ((r->pos + fertig) >> 9))))
            break;
        o = ((unsigned)r->pos + fertig) & 511;
        n = 512 - o;
        if (n > len - fertig)
            n = len - fertig;
        for (i = 0; i < n; i++)
            z[fertig + i] = b[o + i];
        fertig += n;
    }
    r->result = fertig;
    r->status = fertig < len && !fertig;        /* ein Teil zaehlt        */
}

static void auftrag(struct ifs_req __far *r)
{
    unsigned char __far *b;
    unsigned i;

    if (r->cmd == IFSM_PROBE) {         /* gehoert die Partition uns?     */
        if (dev != 0xFFFF && (dev != r->dev || start != r->start))
            return;                     /* nur eine                       */
        dev = r->dev;
        start = r->start;
        ende = r->psize;
        if ((b = lies(0)) != 0 && ist_tar(b))
            r->status = 0;
        else
            dev = 0xFFFF;
        return;
    }
    if (r->dev != dev || r->start != start)
        return;
    switch (r->cmd) {
    case IFSM_MOUNT:                    /* vor jedem Oeffnen: noch da?    */
        if ((b = lies(0)) != 0 && ist_tar(b))
            r->status = 0;
        break;
    case IFSM_OPEN:
        if (lauf(r->path) || e.dir)
            break;
        r->f.attr = ATTR_RO;
        r->f.first = 0;
        r->f.size = e.laenge;
        r->f.fsdata = e.kopf + 1;       /* gehoert dem Modul: 1. Block    */
        r->status = 0;
        break;
    case IFSM_READ:
        lesen(r);
        break;
    case IFSM_READDIR:                  /* Eintrag Nummer n               */
        if (lauf(r->path) || !e.dir || such(r->n, 0, 0))
            break;
        for (i = 0; (r->de.name[i] = e.name[i]) != 0; i++)
            ;
        for (i = 0; (r->de.sname[i] = e.alias[i]) != 0; i++)
            ;
        r->de.attr = (unsigned char)(ATTR_RO | (e.dir ? ATTR_DIR : 0));
        r->de.size = e.laenge;
        r->de.date = e.date;
        r->de.time = e.time;
        r->status = 0;
        break;
    case IFSM_ISDIR:
        if (lauf(r->path) == 0 && e.dir)
            r->status = 0;
        break;
    case IFSM_LABEL:                    /* n = 1 (setzen) geht nicht      */
        if (r->n)
            break;
        for (i = 0; (r->de.name[i] = "TAR"[i]) != 0; i++)
            ;
        r->status = 0;
        break;
    }
}

void strategy(void)
{
    struct drv_req __far *r = REQ;

    if (r->cmd != DRV_INIT) {
        auftrag(IREQ);
        return;
    }
    devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
    dmasel = r->buf_sel;
    r->units = IFS_CLASS_DISK;          /* Partitionen auf Platten        */
    r->status = DRV_OK;
    dputs("  tar-Archive auf Partitionen, nur lesend\n");
}

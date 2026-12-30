/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUID-Partitionstabelle (GPT) lesen und schreiben (6.7).
 *
 * Geschrieben wird so, dass zu jeder Zeit eine gueltige Kopie auf der
 * Platte steht: erst die Kopie, aus der gerade nicht gelesen wurde
 * (Eintraege, dann Kopf), dann die andere. Der hintere Kopf gehoert in den
 * letzten Sektor. Liegt er davor - die Platte einer VM wurde vergroessert -,
 * wandert er beim naechsten Schreiben ans Ende, und der neue Platz ist
 * nutzbar. Der alte wird danach geloescht.
 *
 * Eintraege, die AT-DOS nicht aendert, bleiben Byte fuer Byte, auch Art,
 * Name und Merkmale, die es nicht kennt.
 */
#define FAPI_NO_IMPL
#include "fapi.h"
#include "gptlib.h"

static const unsigned char kind[GPT_NKIND][17] = { GPT_KINDS };

static const unsigned long crct[16] = {
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL,
    0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL,
    0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL
};

#ifdef FAPI32
/* Sektoren der Platte: 512 << gpt_ss Byte. In den Tabellen stehen deren Nummern, hier
   zaehlt alles zu 512 (PartLib setzt es, gpt_settype selbst) */
unsigned char gpt_ss;
#else
#define gpt_ss 0
#endif
#define IN(v)     ((unsigned long)(v) << gpt_ss)
#define OUT(v)    ((unsigned long)(v) >> gpt_ss)
#define INEND(v)  (IN((v) + 1) - 1)     /* letzter Sektor                */
#define OUTEND(v) (OUT((v) + 1) - 1)

static unsigned long crc(unsigned long c, const unsigned char *p, unsigned n)
{
    while (n--) {
        c = crct[((unsigned char)c ^ *p) & 15] ^ (c >> 4);
        c = crct[((unsigned char)c ^ (*p++ >> 4)) & 15] ^ (c >> 4);
    }
    return c;
}

static unsigned long g32(const unsigned char *p)
{
    return *(const unsigned long *)p;
}

void gpt_put32(unsigned char *p, unsigned long v)
{
    ((unsigned long *)p)[0] = v;
    ((unsigned long *)p)[1] = 0;
}

static int rw(struct gpt *g, unsigned long lba, int write)
{
    static unsigned long pos;
    pos = lba;
    if (FAPI_FAILED(DosSeek(g->h, &pos)))
        return -1;
    return (write ? DosWrite(g->h, g->b, 512) : DosRead(g->h, g->b, 512)) == 512 ? 0 : -1;
}

static void clr(unsigned char *p, unsigned n)
{
    while (n--)
        *p++ = 0;
}

/* Kopf in Sektor lba samt Eintraegen pruefen -> 1 = gueltig */
static int head(struct gpt *g, unsigned long lba)
{
    unsigned char *b = g->b;
    unsigned long c, want, num, i;
    unsigned hs, k;

    if (!lba || lba >= g->total || rw(g, lba, 0) || g32(b) != 0x20494645UL ||
        g32(b + 4) != 0x54524150UL || g32(b + GH_SIZE) < 92 || g32(b + GH_SIZE) > 512)
        return 0;
    hs = (unsigned)g32(b + GH_SIZE);
    c = g32(b + GH_CRC);
    *(unsigned long *)(b + GH_CRC) = 0;
    num = g32(b + GH_NUM);
    if (~crc(0xFFFFFFFFUL, b, hs) != c || IN(g32(b + GH_MY)) != lba || g32(b + GH_MY + 4) ||
        g32(b + GH_ENT + 4) || !num || num > 1024 ||
        (g32(b + GH_ESIZE) != 128 && g32(b + GH_ESIZE) != 256 && g32(b + GH_ESIZE) != 512))
        return 0;
    g->my = lba;
    g->ent = IN(g32(b + GH_ENT));
    g->alt = g32(b + GH_ALT + 4) ? 0xFFFFFFFFUL : IN(g32(b + GH_ALT));
    g->first = IN(g32(b + GH_FIRST));
    g->last = g32(b + GH_LAST + 4) ? 0xFFFFFFFFUL : INEND(g32(b + GH_LAST));
    g->n = (unsigned)num;
    g->esize = (unsigned)g32(b + GH_ESIZE);
    k = 512 / g->esize;
    g->nsec = IN(OUT((g->n + k - 1) / k + IN(1) - 1));
    want = g32(b + GH_ECRC);
    c = 0xFFFFFFFFUL;
    for (i = 0; i < g->nsec; i++) {
        if (rw(g, g->ent + i, 0))
            return 0;
        c = crc(c, b, num < k ? (unsigned)num * g->esize : 512);
        num -= num < k ? num : k;
    }
    return ~c == want;
}

int gpt_open(struct gpt *g, unsigned h, unsigned char *b, unsigned long total)
{
    static struct gpt o;
    unsigned i;
    unsigned long end;

    g->h = h;
    g->b = b;
    g->total = total;
    g->alt = total - IN(1);
    g->fix = 0;
    g->state = GPT_NONE;
    if (b[510] != 0x55 || b[511] != 0xAA)
        return GPT_NONE;
    for (i = 0; b[0x1BE + 4 + i] != GPT_PROT; )
        if ((i += 16) == 64)
            return GPT_NONE;
    o.h = h;
    o.b = b;
    o.total = total;
    if (head(g, IN(1))) {
        if (!head(&o, g->alt))          /* Kopie da und dieselbe?        */
            g->fix = 1;
        end = g->alt;
    } else if (head(g, total - IN(1))) {
        g->fix = 1;
        end = g->my;
        g->alt = g->my;
    } else
        return g->state = GPT_BAD;
    if (end >= total || g->last >= total)
        return g->state = GPT_BIG;
    /* Platz hinter der letzten Partition nach heutiger Groesse; die
       hintere Kopie braucht ihre Sektoren am Ende */
    if (end != total - IN(1))
        g->fix = 1;
    end = total - IN(1) - 1 - g->nsec;
    if (end > g->last)
        g->last = end;
    return g->state = GPT_OK;
}

int gpt_get(struct gpt *g, unsigned i)
{
    unsigned char *e;
    unsigned k, t, per = 512 / g->esize;
    if (i >= g->n || rw(g, g->ent + i / per, 0))
        return 0;
    e = g->b + i % per * g->esize;
    for (k = 0; k < 16 && !e[k]; k++)
        ;
    if (k == 16)
        return 0;
    g->type = GT_OTHER;
    for (t = 0; t < GPT_NKIND; t++) {
        for (k = 0; k < 16 && e[k] == kind[t][k + 1]; k++)
            ;
        if (k == 16)
            g->type = kind[t][0];
    }
    g->boot = (unsigned char)(e[GE_ATTR] & GA_BOOT ? 0x80 : 0);
    g->start = IN(g32(e + GE_START));
    g->size = INEND(g32(e + GE_END)) - g->start + 1;
    if (g32(e + GE_START + 4) || g32(e + GE_END + 4) || INEND(g32(e + GE_END)) < g->start)
        g->size = 0;
    return 1;
}

/* Kopie schreiben: Eintraege von Sektor from nach to (fn aendert sie),
   dann den Kopf in Sektor my; hdr = der alte Kopf zum Ableiten */
static unsigned char hdr[512];
static int copy(struct gpt *g, unsigned long from, unsigned long to, unsigned long my,
                unsigned long alt, void (*fn)(unsigned, unsigned char *))
{
    unsigned long i, c = 0xFFFFFFFFUL;
    unsigned k, n = 0, per = 512 / g->esize;
    for (i = 0; i < g->nsec; i++) {
        if (rw(g, from + i, 0))
            return -1;
        for (k = 0; k < per && n < g->n; k++, n++)
            if (fn)
                fn(n, g->b + k * g->esize);
        c = crc(c, g->b, k * g->esize);
        if (rw(g, to + i, 1))
            return -1;
    }
    gpt_put32(hdr + GH_MY, OUT(my));
    gpt_put32(hdr + GH_ALT, OUT(alt));
    gpt_put32(hdr + GH_ENT, OUT(to));
    gpt_put32(hdr + GH_LAST, OUTEND(g->last));
    *(unsigned long *)(hdr + GH_ECRC) = ~c;
    *(unsigned long *)(hdr + GH_CRC) = 0;
    *(unsigned long *)(hdr + GH_CRC) = ~crc(0xFFFFFFFFUL, hdr, (unsigned)g32(hdr + GH_SIZE));
    for (k = 0; k < 512; k++)
        g->b[k] = hdr[k];
    return rw(g, my, 1);
}

int gpt_put(struct gpt *g, void (*fn)(unsigned i, unsigned char *e))
{
    unsigned long tail = g->total - IN(1), tent = tail - g->nsec, fent = IN(2), old = g->alt;
    unsigned k;

    if (g->state != GPT_OK || g->last >= tent || rw(g, g->my, 0))
        return -1;
    for (k = 0; k < 512; k++)
        hdr[k] = g->b[k];
    if (g->my == IN(1)) {                   /* vorn gelesen: erst hinten     */
        fent = g->ent;
        if (copy(g, g->ent, tent, tail, IN(1), fn) || copy(g, tent, fent, IN(1), tail, 0))
            return -1;
    } else if (copy(g, g->ent, fent, IN(1), tail, fn) || copy(g, fent, tent, tail, IN(1), 0))
        return -1;
    if (old != tail && old > g->first && old < g->total && !rw(g, old, 0) &&
        g32(g->b) == 0x20494645UL && g32(g->b + 4) == 0x54524150UL) {
        clr(g->b, 512);                 /* alte Kopie liegt im freien Platz */
        rw(g, old, 1);
    }
    g->my = IN(1);
    g->ent = fent;
    g->alt = tail;
    g->fix = 0;
    return 0;
}

int gpt_make(struct gpt *g, unsigned h, unsigned char *b, unsigned long total)
{
    unsigned i;
    if (total < 4096)
        return -1;
    g->h = h;
    g->b = b;
    g->total = total;
    g->n = GPT_MAXENT;
    g->esize = 128;
    g->nsec = 32;
    g->ent = IN(2);
    g->my = IN(1);
    g->alt = total - IN(1);
    g->first = IN(2) + 32;
    g->last = total - IN(1) - 33;
    g->fix = 0;
    g->state = GPT_OK;
    clr(b, 512);
    for (i = 0; i < 32; i++)
        if (rw(g, IN(2) + i, 1))
            return -1;
    clr(hdr, 512);
    *(unsigned long *)hdr = 0x20494645UL;       /* "EFI PART"            */
    *(unsigned long *)(hdr + 4) = 0x54524150UL;
    *(unsigned long *)(hdr + GH_REV) = 0x00010000UL;
    hdr[GH_SIZE] = 92;
    gpt_put32(hdr + GH_FIRST, OUT(g->first));
    gpt_guid(hdr + GH_GUID);
    hdr[GH_NUM] = GPT_MAXENT;
    hdr[GH_ESIZE] = 128;
    return copy(g, IN(2), total - IN(1) - 32, total - IN(1), IN(1), 0) ||
           copy(g, IN(2), IN(2), IN(1), total - IN(1), 0) ? -1 : 0;
}

int gpt_kill(struct gpt *g)
{
    clr(g->b, 512);
    return rw(g, IN(1), 1) || (g->alt > 1 && g->alt < g->total && rw(g, g->alt, 1)) ? -1 : 0;
}

void gpt_kind(unsigned char *e, unsigned char type)
{
    unsigned t, k;
    for (t = 0; t < GPT_NKIND; t++)
        if (kind[t][0] == type)
            for (k = 0; k < 16; k++)
                e[k] = kind[t][k + 1];
}

/* Version 4 (Zufall). Der Pool aendert sich nur mit Interrupts, zwei
   Kennungen gleich hintereinander saehen denselben: jede der vier CRCs
   laeuft deshalb von ihrem letzten Stand weiter */
void gpt_guid(unsigned char *p)
{
    static unsigned long s[4] = { 0x9E3779B9UL, 0x3C6EF372UL, 0xDAA66D2BUL, 0x78DDE6E4UL };
    static unsigned char pool[36];
    unsigned i;
    DosRandom(pool, 34);
    for (i = 0; i < 4; i++) {
        pool[34] = (unsigned char)(i + 1);
        s[i] = crc(s[i], pool, sizeof(pool));
        ((unsigned long *)p)[i] = s[i];
    }
    p[7] = (unsigned char)((p[7] & 0x0F) | 0x40);
    p[8] = (unsigned char)((p[8] & 0x3F) | 0x80);
}

static unsigned long st_from, st_to;
static unsigned char st_type;
static void st_fn(unsigned i, unsigned char *e)
{
    i = i;
    if (IN(g32(e + GE_START)) == st_from && !g32(e + GE_START + 4) && g32(e + GE_END)) {
        gpt_kind(e, st_type);
        gpt_put32(e + GE_START, OUT(st_to));
    }
}

int gpt_settype(unsigned disk, unsigned long start, unsigned long nstart,
                unsigned char type, unsigned char *b)
{
    static struct gpt g;
    static struct fapi_diskinfo di;
    unsigned h, i;
    int r = -1;

    if (!disk || DosDiskInfo(disk - 1, &di))
        return -1;
#ifdef FAPI32
    for (gpt_ss = 0; di.bsize > 512U << gpt_ss; gpt_ss++)
        ;
#endif
    h = DosOpenDisk(disk - 1, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (FAPI_FAILED(h))                 /* andere Laufwerke der Platte benutzt */
        h = DosOpenDisk(disk - 1, DRV_OPEN_TABLE | DRV_OPEN_LBA);
    if (FAPI_FAILED(h))
        return -1;
    g.h = h;
    g.b = b;
    if (!rw(&g, 0, 0) && gpt_open(&g, h, b, di.sectors) == GPT_OK)
        for (i = 0; i < g.n; i++)
            if (gpt_get(&g, i) && g.start == start) {
                r = 0;
                if (g.type != type || start != nstart) {
                    st_from = start;
                    st_to = nstart;
                    st_type = type;
                    r = gpt_put(&g, st_fn);
                }
                break;
            }
    DosClose(h);
    return r;
}

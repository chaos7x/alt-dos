/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - GUID-Partitionstabelle (GPT) lesen (KTEXT5)
 *
 * Gilt fuer Platten, deren MBR einen Eintrag EEh hat (auch neben anderen,
 * wie Linux) und bei denen Kopf und Eintraege zu ihren Pruefsummen
 * passen. Ist die vordere Tabelle beschaedigt, zaehlt die Kopie am
 * Plattenende; stimmt auch die nicht, bleibt es beim MBR. Aendern koennen
 * die Tabelle nur Programme (apps/gptlib.c). Das Format steht in
 * include/gpt.h.
 */
#include "kern.h"
#include "ifs.h"
#include "gpt.h"
#include "k2.h"

#define KS      __based(__segname("_CODE"))

static const unsigned char KS kind[GPT_NKIND][17] = { GPT_KINDS };

/* CRC-32 (Polynom EDB88320h) in Halbbyte-Schritten */
static const unsigned long KS crct[16] = {
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL,
    0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL,
    0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL
};

/* n Byte aus DMABUF ab off; die 4 Byte ab skip zaehlen als 0 */
static unsigned long crc_buf(unsigned long c, unsigned n, unsigned skip)
{
    const unsigned char __far *p = MK_FP(DMABUF, 0);
    unsigned i;
    unsigned char b;
    for (i = 0; i < n; i++) {
        b = i - skip < 4 ? 0 : p[i];
        c = crct[((unsigned char)c ^ b) & 15] ^ (c >> 4);
        c = crct[((unsigned char)c ^ (b >> 4)) & 15] ^ (c >> 4);
    }
    return c;
}

static unsigned long d32(unsigned off)
{
    return *(unsigned long __far *)MK_FP(DMABUF, off);
}

/* Kopf in Sektor lba pruefen, samt den Eintraegen -> 1 = gueltig */
static int head(int dev, unsigned long lba, struct gpt *g)
{
    unsigned hs, i, ns;
    unsigned long c, want, num;

    if (!lba || blk_read(dev, lba) || d32(GH_SIG) != 0x20494645UL ||
        d32(GH_SIG + 4) != 0x54524150UL)
        return 0;
    hs = (unsigned)d32(GH_SIZE);
    num = d32(GH_NUM);
    g->esize = (unsigned)d32(GH_ESIZE);
    g->ent = d32(GH_ENT);
    if (hs < 92 || d32(GH_SIZE) > 512 || d32(GH_MY) != lba ||
        d32(GH_MY + 4) || d32(GH_ENT + 4) || !num || num > 1024 ||
        d32(GH_ESIZE) > 512 ||
        (g->esize != 128 && g->esize != 256 && g->esize != 512) ||
        ~crc_buf(0xFFFFFFFFUL, hs, GH_CRC) != d32(GH_CRC))
        return 0;
    g->dev = dev;
    g->n = num > GPT_MAXENT ? GPT_MAXENT : (unsigned)num;
    want = d32(GH_ECRC);
    c = 0xFFFFFFFFUL;
    i = (unsigned)num;                  /* Eintraege noch                */
    hs = 512 / g->esize;
    for (ns = 0; i; ns++) {
        if (blk_read(dev, g->ent + ns))
            return 0;
        if (hs > i)
            hs = i;
        c = crc_buf(c, hs * g->esize, 0xFFF0);
        i -= hs;
    }
    return ~c == want;
}

int __far gpt_open(int dev, struct gpt *g)
{
    unsigned char __far *b = MK_FP(DMABUF, 0);
    unsigned i;
    if (blk_read(dev, 0) || b[510] != 0x55 || b[511] != 0xAA)
        return 0;
    for (i = 0; b[0x1BE + 4 + i] != GPT_PROT; )
        if ((i += 16) == 64)
            return 0;
    return head(dev, 1, g) || head(dev, blk[dev].blocks - 1, g);
}

int __far gpt_entry(struct gpt *g, unsigned i)
{
    unsigned char __far *e;
    unsigned k, t;
    unsigned long end;

    if (i >= g->n || blk_read(g->dev, g->ent + i / (512 / g->esize)))
        return 0;
    e = MK_FP(DMABUF, i % (512 / g->esize) * g->esize);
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
    g->start = *(unsigned long __far *)(e + GE_START);
    end = *(unsigned long __far *)(e + GE_END);
    if (*(unsigned long __far *)(e + GE_START + 4) ||
        *(unsigned long __far *)(e + GE_END + 4) || g->start < 2 || end < g->start ||
        end >= blk[g->dev].blocks)
        return 0;
    g->size = end - g->start + 1;
    return 1;
}

/* USB-Stick und Wechselplatte: die erste Datenpartition, sonst die erste
   andere (ext); die EFI-Systempartition nur, wenn sie allein steht (sie
   liegt oft vor der eigentlichen). -> wie rem_locate: 0 FAT, 1 eher ein
   Modul, -1 nichts, -2 keine GPT */
int __far gpt_rem(int d)
{
    struct gpt g;
    struct volume *v = &vol[d];
    unsigned char __far *b = MK_FP(DMABUF, 0);
    unsigned i, r, best = 0;

    if (!gpt_open(v->blk, &g))
        return -2;
    for (i = 0; i < g.n; i++) {
        if (!gpt_entry(&g, i))
            continue;
        r = g.type == GT_DATA ? 3 : g.type == GT_LINUX || g.type == GT_OTHER ? 2 :
            g.type == GT_EFI ? 1 : 0;
        if (r <= best)
            continue;
        best = r;
        v->start = g.start;
        v->psize = g.size;
        v->ptype = g.type;
        v->part = (unsigned char)(GPT_PART + i);
    }
    if (!best || blk_read(v->blk, v->start))
        return -1;
    return b[510] == 0x55 && b[511] == 0xAA && b[11] == 0 && b[12] == 2 && b[13] &&
           !(b[13] & (b[13] - 1)) && (b[16] == 1 || b[16] == 2) ? 0 : 1;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Gemerkte Suchen in FAT-Verzeichnissen (6.9, docs/OPTIMIERUNG.md B31).
   Word 6 fragt beim Start mehrere Hundert Mal nach denselben Namen, viele
   gibt es nicht, und jede Suche ging das Verzeichnis von vorn durch.

   Ein Eintrag gilt, solange kein Verzeichnis beschrieben wurde: fat.c
   zaehlt dn_gen in wr (jeder Verzeichnissektor), beim Einhaengen, beim
   Freigeben von Clustern und bei jeder Aenderung an EA DATA. SF, werr.c
   nach dem Rohschreiben auf ein Laufwerk. Eine Suche merkt sich den Stand
   von ihrem Beginn - schlief sie zwischendurch und jemand schrieb, gilt
   das Ergebnis schon beim Eintragen nicht mehr. Hier selbst schlaeft
   nichts, eine eigene Sperre braucht es nicht. */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "dncache.h"

unsigned long dn_gen = 1;
unsigned dn_off;                        /* Tabelle im Segment von fat_ksel */

static struct dnc __far *dn_slot(unsigned sel, int d, unsigned long dc, const char *n)
{
    unsigned h = (unsigned)dc * 5 + (unsigned)d, i;
    for (i = 0; i < 11; i++)
        h = (h << 3) + (h >> 13) + (unsigned char)n[i];
    return (struct dnc __far *)MK_FP(sel, dn_off) + ((h ^ (h >> 7)) & (DN_N - 1));
}

int __far dn_get(unsigned sel, int d, unsigned long dc, const char *n11, unsigned *idx)
{
    struct dnc __far *p;
    unsigned i;
    if (!sel)
        return 0;
    p = dn_slot(sel, d, dc, n11);
    if (p->gen != dn_gen || p->dc != dc || p->drv != (unsigned char)(d + 1))
        return 0;
    for (i = 0; i < 11; i++)
        if (p->n[i] != n11[i])
            return 0;
    *idx = p->idx;
    return p->idx == 0xFFFF ? 2 : 1;
}

void __far dn_put(unsigned sel, int d, unsigned long dc, const char *n11,
                  unsigned idx, unsigned long gen)
{
    struct dnc __far *p;
    unsigned i;
    if (!sel)
        return;
    for (i = 0; i < 11; i++)
        if ((unsigned char)n11[i] >= 0x80)
            return;                     /* haengt an der Codepage         */
    p = dn_slot(sel, d, dc, n11);
    for (i = 0; i < 11; i++)
        p->n[i] = n11[i];
    p->drv = (unsigned char)(d + 1);
    p->dc = dc;
    p->gen = gen;
    p->idx = idx;
}

/* ---- Sprungindex -------------------------------------------------------
   Anlass: DOTT liest Sprache kreuz und quer aus der 200-MB-Datei
   MONSTER.SOU - jeder Sprung zurueck lief die FAT-Kette von vorn durch.
   Merkpunkte je Datei: Cluster Nr. i << shift, beim Vorlaufen
   eingesammelt. Jede FAT-Aenderung (fat_set) und jedes Neueinhaengen
   verwirft alle (skx_n = 0). Seit 6.9 vier Dateien statt einer: Word laedt
   abwechselnd Segmente aus WINWORD.EXE und seinen DLLs, der eine Index
   entstand jedes Mal neu. Schlaeft fat_read und vergibt jemand den Platz
   neu, findet skx_find die Datei nicht mehr - dann eben ohne. */
static struct skf {
    unsigned long first;                /* Startcluster                   */
    unsigned n;                         /* gueltige Merkpunkte (von vorn) */
    unsigned char drive, shift;
} skf[SKX_F];
unsigned char skx_n;                    /* belegte Plaetze                */
static unsigned char skx_next;
#define SKP(sel, k, i) (((unsigned long __far *)MK_FP(sel, 0))[(k) * SKX_N + (i)])

static int skx_find(int d, struct ifs_file __far *f)
{
    unsigned k;
    for (k = 0; k < skx_n; k++)
        if (skf[k].first == f->first && skf[k].drive == (unsigned char)d)
            return (int)k;
    return -1;
}

/* pos liegt weit hinter cpos: naeheren Merkpunkt nehmen; sonst Platz fuer
   die Datei anlegen, wenn sie noch keinen hat */
void __far skx_seek(unsigned sel, int d, struct ifs_file __far *f, unsigned long pos,
                    unsigned sh, unsigned long *c, unsigned long *cpos)
{
    int s = skx_find(d, f);
    unsigned long k, kp;
    if (!sel || !f->first)
        return;
    if (s < 0) {
        s = skx_n < SKX_F ? skx_n++ : (skx_next = (unsigned char)((skx_next + 1) % SKX_F));
        skf[s].first = f->first;
        skf[s].drive = (unsigned char)d;
        for (skf[s].shift = 0; (f->size >> sh) >> skf[s].shift >= SKX_N; skf[s].shift++)
            ;
        skf[s].n = 1;
        SKP(sel, s, 0) = f->first;
    }
    k = (pos >> sh) >> skf[s].shift;
    if (k >= skf[s].n)
        k = skf[s].n - 1;
    kp = (k << skf[s].shift) << sh;
    if (kp > *cpos) {                   /* naeher dran als bisher         */
        *c = SKP(sel, s, (unsigned)k);
        *cpos = kp;
    }
}

/* hoechstens so viele Cluster vorlaufen, dass kein Merkpunkt ausfaellt */
unsigned __far skx_step(int d, struct ifs_file __far *f, unsigned long cpos,
                        unsigned sh, unsigned k)
{
    int s = skx_find(d, f);
    unsigned n;
    if (s >= 0) {
        n = 1U << skf[s].shift;
        n -= (unsigned)(cpos >> sh) & (n - 1);
        if (k > n)
            k = n;
    }
    return k;
}

/* beim Vorlaufen: Cluster c beginnt bei Byte cpos */
void __far skx_note(unsigned sel, int d, struct ifs_file __far *f, unsigned long c,
                    unsigned long cpos, unsigned sh)
{
    int s = skx_find(d, f);
    unsigned long i = cpos >> sh;
    if (s >= 0 && !((unsigned)i & ((1U << skf[s].shift) - 1)) &&
        (i >> skf[s].shift) == skf[s].n && skf[s].n < SKX_N)
        SKP(sel, s, skf[s].n++) = c;
}

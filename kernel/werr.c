/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.8 - Schreibfehler bis zum Programm (KTEXT4)
 *
 * Platten werden verzoegert beschrieben: DosWrite meldet Erfolg, sobald die
 * Daten im Cache liegen. Scheitert das Schreiben spaeter, ist der Aufruf
 * laengst zurueck. Bis 6.7 stand dann nur eine Zeile auf dem Startbild-
 * schirm, das Programm erfuhr nichts, und beim Herunterfahren galt das
 * Laufwerk trotzdem als sauber.
 *
 * Jedes Laufwerk zaehlt seine verlorenen Schreibvorgaenge (vol[].werr),
 * jede offene Datei merkt sich den Stand, den ihr Programm kennt (files[]
 * .werr). Weichen sie ab, meldet das naechste DosWrite, DosClose oder
 * DosBufReset FAPI_ERR_WRITE - jeder offenen, zum Schreiben geoeffneten
 * Datei genau einmal je Stand, auch wenn der verlorene Sektor zum
 * Verzeichnis oder zur FAT gehoerte. Wer schon geschlossen hat, fragt mit
 * DosBufReset(BUFR_COUNT). vol[].wbad haelt fest, dass das Laufwerk nicht
 * mehr sauber abgemeldet werden darf, bis ein Werkzeug (CHKDSK /F, FORMAT)
 * es mit Sperre beschrieben hat. docs/KERNEL.md "Schreibfehler".
 */
#include "../include/fapi_abi.h"
#include "k2.h"
#include "ifs.h"
#include "task.h"
#include "klog.h"

void __far kf_blk_flush(void);          /* kernel.c                          */
int __far kf_h2e(unsigned h);
void __far of_sync(int k);              /* shrseg.c                          */
extern int boot_session, current;

static unsigned char dev_werr[NBLK];    /* wie vol[].werr, fuers ganze Geraet */

/* Zaehler in 8 Bit: weitergezaehlt wird nur, wenn seit dem letzten Fehler
   jemand den Stand gelesen hat (Bit 7, wie ERRSEQ_SEEN in Linux). Sonst
   liefe er bei 256 verlorenen Sektoren einmal um, und wer danach fragt,
   saehe keinen Unterschied */
#define SEEN 0x80
static void bump(unsigned char *p)
{
    if (*p & SEEN)
        *p = (unsigned char)((*p + 1) & 0x7F);
}
static unsigned char look(unsigned char *p)
{
    return *p |= SEEN;
}
static unsigned      werr_n;            /* alle (BUFR_COUNT)                 */
static unsigned char werr_drv;          /* letztes Laufwerk + 1 (BUFR_LAST)  */

/* liegt Sektor lba von Geraet dev im Laufwerk d? */
static int in_vol(int d, int dev, unsigned long lba)
{
    struct volume *v = &vol[d];
    return v->present && v->blk == dev &&
           (lba == WERR_ALL || !v->psize || lba - v->start < v->psize);
}

/* melden und zaehlen: first = Laufwerk + 1, 0 = keines */
static void say(int first)
{
    static char msg[] = "\n\xFE Schreibfehler auf Laufwerk ?:, Daten verloren!\n";
    static unsigned char last;          /* Laufwerk der letzten Zeile    */
    static unsigned long last_t;
    int i;

    werr_n = (werr_n + 1) & 0x7FFF;
    if (first)
        werr_drv = (unsigned char)first;
    /* eine Zeile je Laufwerk und Sekunde, nicht je Sektor */
    if (first == last && last_t && get_ticks() - last_t < 100)
        return;
    last = (unsigned char)first;
    last_t = get_ticks() | 1;
    for (i = 0; msg[i] && msg[i + 1] != ':'; i++)
        ;
    if (msg[i])
        msg[i] = first && first <= NDRIVE ? (char)('A' + first - 1) : '?';
    klog_lvl = KL_CRIT;
    vio_kputs(boot_session, msg);
}

/* Sektor lba (WERR_ALL: unbekannt, welche) ging verloren */
void __far werr_lost(int dev, unsigned long lba)
{
    int d, first = 0;
    bump(&dev_werr[dev]);
    for (d = 0; d < NVOL; d++) {
        if (!in_vol(d, dev, lba))
            continue;
        bump(&vol[d].werr);
        vol[d].wbad = vol[d].locked ? 2 : 1;
        vol[d].wsync = 1;
        if (!first)
            first = d + 1;
        loop_werr(d);
    }
    say(first);
}

/* Netzlaufwerk d: was sein Dienst angenommen hatte, kam nicht beim Server an.
   Die Datei, die es betrifft, bekommt ihren Fehler vom Dienst selbst */
void __far werr_net(int d)
{
    say(d + 1);
}

/* sofort geschriebener Sektor misslungen: der Rufer weiss es, aber sauber
   ist das Dateisystem danach nicht */
void __far werr_bad(int dev, unsigned long lba)
{
    int d;
    for (d = 0; d < NVOL; d++)
        if (in_vol(d, dev, lba))
            vol[d].wbad = vol[d].locked ? 2 : 1;
}

/* DRV_FLUSH misslungen: was die Platte schon angenommen hatte, ist
   vielleicht nicht auf ihr. devs = beschriebene Geraete des Treibers, units
   = Einheiten, die er nennt (0 = keine Angabe) */
void __far werr_flush(unsigned devs, unsigned long units)
{
    int dev;
    for (dev = 0; dev < NBLK; dev++)
        if ((devs & (1U << dev)) && (!units || (units & (1UL << blk[dev].unit))))
            werr_lost(dev, WERR_ALL);
}

/* DH_BLKSYNC BX = 2: ging in dem Laufwerk, das bei start beginnt, seit der
   letzten Frage etwas verloren? */
int __far werr_sync(int dev, unsigned long start)
{
    int d, r = 0;
    for (d = 0; d < NVOL; d++)
        if (vol[d].present && vol[d].blk == dev && vol[d].start == start) {
            r |= vol[d].wsync;
            vol[d].wsync = 0;
        }
    return r;
}

/* Sperre von Laufwerk d (CHKDSK, FORMAT) endet: alles schreiben. Hat das
   Werkzeug geschrieben und kam alles an, auch was waehrend der Sperre
   schon verzoegert hinausging (wbad 2), zaehlt das Alte nicht mehr */
extern unsigned long dn_gen;            /* dncache.c                      */
void __far werr_rel(int d, int wrote)
{
    unsigned char c = look(&vol[d].werr);
    dn_gen++;
    kf_blk_flush();
    if (wrote && c == vol[d].werr && vol[d].wbad != 2)
        vol[d].wbad = 0;
    else if (vol[d].wbad)
        vol[d].wbad = 1;
}

static unsigned char *wcount(unsigned k)
{
    return files[k].kind == OF_DASD && files[k].f.attr == DASD_DISK ?
           &dev_werr[files[k].f.drive] : &vol[files[k].f.drive].werr;
}

/* Eintrag k ist gerade geoeffnet: was vorher verloren ging, meint ihn nicht */
void __far of_wsee(unsigned k)
{
    files[k].werr = look(wcount(k));
}

/* Ergebnis t eines Aufrufs mit Eintrag k: gibt es fuer ihn einen neuen
   Schreibfehler, dann den */
int __far of_werr(unsigned k, int t)
{
    unsigned char c;
    if (t < 0 || (files[k].kind == OF_FILE && !(files[k].f.flags & IFS_F_WRITE)))
        return t;
    c = look(wcount(k));
    if (c == files[k].werr)
        return t;
    files[k].werr = c;
    return IFS_WERR;
}

/* Groesse und Datum ins Verzeichnis, wie beim Schliessen; die Datei bleibt
   offen. Bei Netzlaufwerken hiesse close wirklich zu, dort schreibt der
   Dienst, was er angenommen hat */
static int commit(unsigned k)
{
    struct volume *v;
    if (files[k].kind != OF_FILE)
        return 0;
    v = &vol[files[k].f.drive];
    if (v->drv == &ufs_driver)
        return files[k].f.flags & IFS_F_WRITE ? ufs_sync(&files[k].f) : 0;
    if (v->drv != &fat_driver && v->drv != &mod_driver)
        return 0;
    if (ifs_close(&files[k].f))
        return IFS_ERR;
    of_sync(k);
    return 0;
}

unsigned __far buf_reset(unsigned h)
{
    unsigned k, r = 0;

    if (h == BUFR_LAST) {
        r = werr_drv;
        werr_drv = 0;
        return r;
    }
    if (h == BUFR_COUNT) {
        kf_blk_flush();
        return werr_n;
    }
    if (h != BUFR_ALL) {
        int e = kf_h2e(h);
        if (e < 0)
            return FAPI_ERROR;
        k = (unsigned)e;
        if (files[k].kind != OF_FILE && files[k].kind != OF_DASD)
            return 0;                   /* Konsole, Pipe: nichts zu tun  */
        e = commit(k);
        if (e)
            r = e == IFS_FULL ? FAPI_ERR_FULL : FAPI_ERR_WRITE;
        kf_blk_flush();
        return of_werr(k, 0) ? FAPI_ERR_WRITE : r;
    }
    for (k = 1; k < nfiles; k++)
        if (files[k].refs && files[k].owner == PR(current) && commit(k))
            r = FAPI_ERR_WRITE;
    kf_blk_flush();
    for (k = 1; k < nfiles; k++)
        if (files[k].refs && files[k].owner == PR(current) &&
            (files[k].kind == OF_FILE || files[k].kind == OF_DASD) && of_werr(k, 0))
            r = FAPI_ERR_WRITE;
    return r;
}

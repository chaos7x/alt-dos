/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Fehlerbehandlung beim Lesen und Schreiben, gemeinsam fuer alle Treiber mit
 * SCSI-Befehlen (6.9, Abgleich mit Linux 6.12, docs/TREIBER.md "Wenn ein
 * Laufwerk haengt oder Fehler meldet"):
 *
 *  - Frist 30 s: Platten suchen einen schwachen Sektor lange selbst, wer
 *    frueher abbricht, verliert ihn. Hat eine Einheit einen Auftrag gar
 *    nicht beantwortet, gelten fuer sie 5 s, bis wieder einer gelingt.
 *  - BUSY und QUEUE FULL: gleich noch einmal, bis zu 30 s lang.
 *  - Sense Key 1 (Recovered Error): die Daten sind gut; nur ins Protokoll
 *    (DMESG), denn die Platte altert.
 */
#ifndef SCSIERR_H
#define SCSIERR_H

#define SE_FLUSH    6000                /* SYNCHRONIZE CACHE              */

static unsigned char se_slow[DRV_MAXUNITS];
#define SE_TMO(u)   (se_slow[u] ? 500 : 3000)

#ifndef SE_NOBUSY                       /* AHCI: kein BUSY                */
/* n-te Antwort BUSY: eine Zehntelsekunde warten, 0 = es reicht */
static int se_busy(unsigned n)
{
    if (n >= 300)
        return 0;
    cli();
    proc_block(0xFFFE, 10);
    return 1;
}
#endif

static void se_recov(unsigned u, unsigned sk, unsigned long l)
{
    static char t[72];
    char *p = scat(t, "SCSI: Einheit ");
    p = udec(p, u);
    p = scat(p, " hat Sektor ");
    p = hex(p, l, 8);
    p = scat(p, "h selbst berichtigt (ASC ");
    p = hex(p, sk & 0xFF, 2);
    p = scat(p, "h)\n");
    devhlp(DH_KLOG, 0, (unsigned)t, (unsigned)(p - t));
}
#endif

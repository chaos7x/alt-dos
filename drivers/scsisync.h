/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * DRV_FLUSH fuer SCSI-Platten: SYNCHRONIZE CACHE(10) an jede Platte und das
 * Ergebnis auswerten (6.8). Als letztes einbinden, davor definieren:
 *
 *   SYNC_RUN(u)    Befehl aus cdb[] ohne Daten an Einheit u, 0 = gut
 *   SYNC_CHECK     Ergebnis "Check Condition"
 *   SYNC_SENSE(u)  Sense Key << 8 | ASC dazu
 *
 * und nunits, bsz[], cdb[12]. Kein Fehler ist, wenn die Platte den Befehl
 * nicht kennt (Schluessel 5) oder kein Medium da ist (2) - dann hat sie
 * nichts im Cache. 6 (gewechselt, Bus-Reset) und BUSY: noch einmal fragen.
 * Antwortet sie nicht, ist offen, was auf ihr steht: Fehler.
 */
#ifndef SCSISYNC_H
#define SCSISYNC_H

static void sync_units(struct drv_req __far *r)
{
    unsigned u, i, key, bad = 0;
    unsigned char tries;
    int rc;

    for (u = 0; u < nunits; u++) {
        if (bsz[u] != 512)
            continue;
        for (tries = 0; tries < 3; tries++) {
            for (i = 0; i < 12; i++)
                cdb[i] = 0;
            cdb[0] = 0x35;
            rc = SYNC_RUN(u);
            if (!rc)
                break;
            if (rc == SYNC_CHECK) {
                key = (SYNC_SENSE(u)) >> 8;
                if (key == 6)
                    continue;
                if (key != 3 && key != 4 && key != 0x0B)
                    break;              /* 3 Medium, 4 Geraet, Bh Abbruch */
            } else if (!tries) {
                delay(20);
                continue;
            }
            tries = 3;
        }
        if (tries >= 3)
            bad |= 1U << u;
    }
    r->lba = bad;                       /* welche Einheiten (drv.h)      */
    r->status = bad ? DRV_ERR_IO : DRV_OK;
}
#endif

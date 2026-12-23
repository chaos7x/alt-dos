/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * KOPIE - Datei kopieren: oeffnen, anlegen, lesen, schreiben, Fehler
 *
 *   KOPIE Quelle Ziel
 *
 * ERRORLEVEL 0 = kopiert, 1 = Aufruf falsch, 2 = Fehler. (util.h hat dafuer
 * auch copy_file(); hier steht der Weg von Hand.)
 */
#include "fapi.h"
#include "util.h"

static char args[FAPI_ARGLEN];
static char von[FAPI_PATHLEN], nach[FAPI_PATHLEN];
static char buf[4096];

/* Fehler melden: r ist das Ergebnis des Aufrufs (FAPI_ERR_*, fapi_abi.h) */
static void fehler(const char *was, const char *name, unsigned r)
{
    puts("KOPIE: ");
    puts(was);
    puts(" ");
    puts(name);
    puts(r == FAPI_ERR_FULL ? ": Datentr\x84ger voll" :
         r == FAPI_ERR_DENIED ? ": Zugriff verweigert" :
         r == FAPI_ERR_NOTREADY ? ": Laufwerk nicht bereit" : ": geht nicht");
    puts("\r\n");
    DosExit(2);
}

void main(void)
{
    unsigned q, z, n, r;
    unsigned long summe = 0;
    char *p;

    DosGetArgs(args);
    p = word(args, von, sizeof(von));
    word(p, nach, sizeof(nach));
    if (!von[0] || !nach[0]) {
        puts("Aufruf: KOPIE Quelle Ziel\r\n");
        DosExit(1);
    }
    q = DosOpen(von);                   /* -> Handle oder FAPI_ERR_*      */
    if (FAPI_FAILED(q))
        fehler("\x99" "ffnen von", von, q);
    z = DosCreate(nach);                /* neu oder auf 0 gekuerzt        */
    if (FAPI_FAILED(z))
        fehler("Anlegen von", nach, z);
    for (;;) {
        n = DosRead(q, buf, sizeof(buf));
        if (FAPI_FAILED(n))
            fehler("Lesen von", von, n);
        if (n == 0)                     /* Dateiende                      */
            break;
        r = DosWrite(z, buf, n);
        if (FAPI_FAILED(r))
            fehler("Schreiben von", nach, r);
        if (r < n)                      /* weniger geschrieben: voll      */
            fehler("Schreiben von", nach, FAPI_ERR_FULL);
        summe += n;
    }
    DosClose(q);
    r = DosClose(z);                    /* erst hier ist alles auf der    */
    if (FAPI_FAILED(r))                 /* Platte: Ergebnis pruefen       */
        fehler("Schlie\xE1" "en von", nach, r);
    put_num(summe, 0, 1);
    puts(" Byte kopiert\r\n");
}

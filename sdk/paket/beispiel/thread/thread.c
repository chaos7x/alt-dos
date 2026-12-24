/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * THREAD - Erzeuger und Verbraucher mit Semaphoren
 *
 * Ein Thread liefert Zahlen in einen Ring, der erste Thread holt sie ab.
 * RAM-Semaphoren sind ein Doppelwort im eigenen Speicher (0 = frei) und
 * brauchen kein Anlegen. Ein Thread teilt alles mit seinem Prozess, nur
 * Register und Stapel sind eigen. AT-DOS 5.x (286) kennt keine Threads,
 * dort endet das Beispiel mit einer Meldung.
 */
#include <i86.h>
#include "fapi.h"
#include "util.h"

#define RING    8
#define ANZAHL  200U

static unsigned stapel[512];            /* Stapel des zweiten Threads     */
static unsigned ring[RING];
static volatile unsigned rein, raus;    /* Zaehler, laufen ueber          */
static unsigned long sperre;            /* schuetzt ring, rein, raus      */
static unsigned long gibtwas;           /* frei: der Ring ist nicht leer  */
static unsigned long platz;             /* frei: der Ring ist nicht voll  */

/* Semaphore s mit Auftrag SEM_* bearbeiten, warten ohne Frist. Die
   Struktur steht auf dem Stapel, also hat jeder Thread seine eigene. */
static void sem(unsigned op, unsigned long *s)
{
    struct fapi_sem p;
    p.sem = (unsigned long)(void __far *)s;
    p.ms = 0xFFFFFFFFUL;
    fapi_call(FAPI_SEM, op, (unsigned)&p, 0);
}

static void ablegen(unsigned v)
{
    for (;;) {
        sem(SEM_REQUEST, &sperre);
        if (rein - raus < RING)
            break;
        sem(SEM_SET, &platz);           /* voll: erst setzen, dann die    */
        sem(SEM_CLEAR, &sperre);        /* Sperre abgeben, dann warten    */
        sem(SEM_WAIT, &platz);
    }
    ring[rein++ % RING] = v;
    sem(SEM_CLEAR, &gibtwas);
    sem(SEM_CLEAR, &sperre);
}

static unsigned holen(void)
{
    unsigned v;
    for (;;) {
        sem(SEM_REQUEST, &sperre);
        if (rein != raus)
            break;
        sem(SEM_SET, &gibtwas);
        sem(SEM_CLEAR, &sperre);
        sem(SEM_WAIT, &gibtwas);
    }
    v = ring[raus++ % RING];
    sem(SEM_CLEAR, &platz);
    sem(SEM_CLEAR, &sperre);
    return v;
}

static void erzeuger(void)
{
    unsigned i;
    for (i = 1; i <= ANZAHL; i++)
        ablegen(i);
    ablegen(0);                         /* 0 = fertig                     */
    DosExitThread(0);                   /* nie einfach zurueckkehren      */
}

void main(void)
{
    static struct fapi_thread t;
    unsigned v, n = 0, summe = 0;

    t.ip = (unsigned)erzeuger;
    t.sp = (unsigned)(stapel + 512);    /* oberes Ende; cs, ss, ds = 0:   */
    if (FAPI_FAILED(DosCreateThread(&t))) {     /* wie der Aufrufer       */
        puts(DosGetVersion() < 0x0600 ? "Threads gibt es erst ab AT-DOS 6.x\r\n"
                                      : "Kein Thread frei\r\n");
        DosExit(1);
    }
    while ((v = holen()) != 0) {
        n++;
        summe += v;
    }
    put_num(n, 0, 0);
    puts(" Zahlen, Summe ");
    put_num(summe, 0, 0);
    puts(summe == ANZAHL * (ANZAHL + 1) / 2 ? " (stimmt)\r\n" : " (FALSCH)\r\n");
    DosExit(summe != ANZAHL * (ANZAHL + 1) / 2);
}

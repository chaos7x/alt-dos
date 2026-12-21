/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * NetBIOS fuer Win16-Programme (Stufe N2e, docs/NETBIOS-BOX.md):
 * Absprache zwischen dem Dienst NETBIOS.EXE und GUI.EXE (NetBIOSCall,
 * KERNEL.103) ueber ein gemeinsames Segment - ohne Kernel, beide Seiten
 * in Ring 3.
 *
 * Der Dienst legt das Segment beim Start an. GUI.EXE kopiert ein NCB in
 * einen freien Platz, Daten in den Bereich dahinter (NCB_BUFFER zeigt dann
 * als 0:Versatz in das Segment), setzt die Semaphore des Platzes und
 * st = NBWS_POST. Der Dienst fuehrt den Befehl aus wie fuer eine Box
 * (Kunde NBW_CLIENT), schreibt das NCB zurueck, setzt st = NBWS_DONE und
 * gibt die Semaphore des Platzes frei, bei Befehlen ohne Warten statt
 * dessen sem_done (die Hauptschleife der GUI holt sie ab und ruft POST).
 * Der Dienst nimmt Auftraege in der Reihenfolge von seq (sonst kaeme ein
 * SEND vor dem RECEIVE an, das das Programm vorher abgeschickt hat).
 * Erhoeht die GUI gen (Neustart), vergisst der Dienst Namen, Sitzungen
 * und offene Befehle des Kunden.
 */
#ifndef NBW_H
#define NBW_H

#define NBW_NAME        "\\SHAREMEM\\NETBIOS"
#define NBW_MAGIC       0x574E          /* "NW"                           */
#define NBW_SLOTS       16
#define NBW_SIZE        0xF000          /* Segmentgroesse                 */
#define NBW_ARENA       0x0500          /* Daten ab hier                  */

#define NBWS_FREE       0
#define NBWS_POST       1               /* GUI -> Dienst                  */
#define NBWS_BUSY       2               /* beim Dienst                    */
#define NBWS_DONE       3               /* Dienst -> GUI                  */

struct nbw_slot {
    unsigned char  st;                  /* NBWS_*                         */
    unsigned char  nowait;              /* Befehl ohne Warten (sem_done)  */
    unsigned short seq;                 /* Reihenfolge der Auftraege      */
    unsigned long  sem;                 /* RAM-Semaphore des Platzes      */
    unsigned char  ncb[64];
};

struct nbw_hdr {
    unsigned short magic;               /* NBW_MAGIC: Dienst laeuft       */
    unsigned short gen;                 /* GUI-Start (Dienst raeumt auf)  */
    unsigned short res[2];
    unsigned long  sem_done;            /* Befehl ohne Warten fertig      */
    struct nbw_slot s[NBW_SLOTS];
};

#endif

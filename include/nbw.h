/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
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
 *
 * Seit der FAPI-Schnittstelle NetBios* (apps/nbapi.c, OS/2 NETAPI.DLL)
 * gibt es bis zu 7 weitere Kunden (Prozesse, c[1..7]): jeder hat eigene
 * gen und sem_done, der Dienst fuehrt sie als Box 8 + Kunde. Plaetze und
 * Datenbereiche (ao/al) sind gemeinsam; belegt werden sie unter lock.
 * Die Kundenseite steht einmal in include/nbwcli.h.
 */
#ifndef NBW_H
#define NBW_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define NBW_NAME        "\\SHAREMEM\\NETBIOS"
#define NBW_MAGIC       0x574E          /* "NW"                           */
#define NBW_SLOTS       16
#define NBW_NCLI        8               /* Kunden: 0 GUI, 1..7 Programme  */
#define NBW_SIZE        0xF000          /* Segmentgroesse                 */
#define NBW_ARENA       0x0600          /* Daten ab hier                  */

#define NBWS_FREE       0
#define NBWS_POST       1               /* Kunde -> Dienst                */
#define NBWS_BUSY       2               /* beim Dienst                    */
#define NBWS_DONE       3               /* Dienst -> Kunde                */

struct nbw_slot {
    unsigned char  st;                  /* NBWS_*                         */
    unsigned char  nowait;              /* Befehl ohne Warten (sem_done)  */
    unsigned short seq;                 /* Reihenfolge der Auftraege      */
    unsigned char  cli;                 /* Kunde (0 = GUI)                */
    unsigned char  res;
    unsigned short ao, al;              /* Datenbereich des Auftrags      */
    unsigned long  sem;                 /* RAM-Semaphore des Platzes      */
    unsigned char  ncb[64];
};

struct nbw_cli {                        /* Kunden 1..7 (FAPI, OS/2)       */
    unsigned short pid;                 /* 0 = frei                       */
    unsigned short gen;                 /* + 1: Dienst vergisst alles     */
    unsigned long  sem_done;            /* Befehl ohne Warten fertig      */
};

struct nbw_hdr {
    unsigned short magic;               /* NBW_MAGIC: Dienst laeuft       */
    unsigned short gen;                 /* GUI-Start (Dienst raeumt auf)  */
    unsigned long  lock;                /* RAM-Semaphore: Plaetze/Kunden  */
    unsigned long  sem_done;            /* GUI: Befehl ohne Warten fertig */
    struct nbw_cli c[NBW_NCLI];         /* c[0] ungenutzt (GUI: oben)     */
    struct nbw_slot s[NBW_SLOTS];
};

#pragma pack(pop)

#endif

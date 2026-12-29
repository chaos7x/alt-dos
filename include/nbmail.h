/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * Mailslots und Kurznachrichten (NET SEND, WinPopup) ueber den Dienst
 * NETBIOS.EXE (6.9, docs/NETBIOS-BOX.md "Mailslots und Nachrichten").
 *
 * Der Weg ist derselbe wie fuer jeden NetBIOS-Befehl (INT 5Ch der Box ueber
 * VNETBIOS.SYS, gemeinsames Segment fuer Programme): ein eigener NCB-Befehl
 * 5Ah (DAh ohne Warten), den es bei IBM nicht gibt. Damit er nie mit etwas
 * anderem verwechselt wird, steht bei NBM_SIG die Kennung "ATMS"; ohne sie
 * antwortet der Dienst wie bisher mit 03h (unbekannter Befehl).
 *
 * Aufbau im NCB (Versaetze):
 *    3  NBM_*: was zu tun ist       4  Puffer (fern), 8 Laenge
 *   10  zweiter Puffer: Laenge, 12 Adresse (Name bzw. Empfaenger), wie bei
 *       CHAIN SEND
 *   26  P0 .. 36 P5 (Worte), 38 Kennung, 42 Fehler (LAN-Manager-Nummer)
 * NCB_RETCODE ist 0, sobald der Dienst den Auftrag verstanden hat; ob er
 * gelungen ist, steht bei NBM_ERR.
 */
#ifndef NBMAIL_H
#define NBMAIL_H

#define NBM_CMD         0x5A
#define NBM_P0          26
#define NBM_P1          28
#define NBM_P2          30
#define NBM_P3          32
#define NBM_P4          34
#define NBM_P5          36
#define NBM_SIG         38
#define NBM_ERR         42
#define NBM_MAGIC       0x534D5441UL    /* "ATMS"                         */

/* ein: Name im zweiten Puffer (\MAILSLOT\...), P1 groesste Nachricht,
   P2 Groesse des Mailslots -> P0 Handle                                  */
#define NBM_MAKE        1
#define NBM_DELETE      2               /* P0 Handle                      */
/* P0 Handle -> P0 groesste Nachricht, P1 Groesse, P2 Laenge der naechsten
   (FFFFh keine), P3 ihr Vorrang, P4 Anzahl                               */
#define NBM_INFO        3
/* P0 Handle, Puffer; READ: P4/P5 Frist in ms (FFFFFFFFh ewig) -> P0 Byte,
   P1 Laenge der naechsten (FFFFh keine), P2 ihr Vorrang                  */
#define NBM_READ        4
#define NBM_PEEK        5
/* Nachricht im Puffer, Ziel im zweiten (\\NAME\MAILSLOT\..., \\*\...,
   \MAILSLOT\...), P2 Klasse (1 zugestellt, 2 so gut es geht), P3 Vorrang */
#define NBM_WRITE       6
/* Kurznachricht: Text im Puffer, Empfaenger im zweiten: NAME, * (eigene
   Arbeitsgruppe), NAME* (Gruppe oder Domaene)                            */
#define NBM_SEND        7
/* -> Puffer: Namen, die Nachrichten bekommen, je 16 Byte (15 Zeichen +
   Art: 0 Rechner, 1 weiterer Name, 2 Arbeitsgruppe); P0 Anzahl, P1 1 =
   Empfang ist an                                                        */
#define NBM_NAMES       8
#define NBM_ALIAS       9               /* zweiter Puffer: Name, P1 1 dazu, 0 weg */
#define NBM_LAST        9

#define NBM_SLOT        "\\MAILSLOT\\MESSNGR"   /* Kurznachrichten: Von, An,
                                           Text, je mit 0 am Ende         */
#define NBM_MSGMAX      1700            /* groesste Kurznachricht         */

/* Fehler (Nummern von OS/2 und LAN Manager) */
#define NBME_NOSLOT     2               /* Mailslot gibt es nicht         */
#define NBME_HANDLE     6
#define NBME_MEMORY     8
#define NBME_BADNET     53              /* Rechner nicht gefunden         */
#define NBME_PARAM      87
#define NBME_TIMEOUT    121             /* nichts da                      */
#define NBME_NAME       123
#define NBME_EXISTS     183
#define NBME_BUFSIZE    2123            /* Puffer zu klein / Text zu lang */
#define NBME_NETDOWN    2102            /* Dienst laeuft nicht            */
#define NBME_SENDERR    2136            /* Uebertragung gescheitert       */
#define NBME_NONAME     2273            /* Empfaenger nicht gefunden      */
#define NBME_DUPNAME    2276            /* Name schon vorhanden           */
#define NBME_MANYNAMES  2277
#define NBME_DELCOMP    2278            /* Rechnername bleibt             */
#define NBME_REFUSED    2282            /* Empfaenger nimmt nichts an     */
#define NBME_NAMEUSED   2283            /* Name gehoert einem anderen Rechner */
#define NBME_NOMSG      2284            /* Nachrichtendienst ist aus      */
#define NBME_NOTLOCAL   2285            /* Name ist hier nicht angemeldet */
#endif

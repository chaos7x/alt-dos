/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Registrierungsdatenbank (docs/REGISTRY.md): Protokoll zwischen dem Dienst
 * REGSRV.EXE und seinen Kunden ueber \PIPE\REGISTRY (Nachrichtenbetrieb).
 * Je Aufruf eine Nachricht (DosCallNmPipe: oeffnen, senden, Antwort lesen,
 * schliessen); der Dienst haelt keinen Zustand je Kunde. Befehle nach den
 * Nt*Key-Aufrufen von NT, Antwort mit NTSTATUS. Namen und Zeichenketten
 * als UTF-16 (ohne abschliessende Null, Laenge in Zeichen).
 *
 * Handles: die festen Hauptschluessel wie Win32 (80000000h ...), sonst
 * Knotennummer | Generation << 16 (Bit 31 frei). Ein Handle gilt, bis der
 * Schluessel geloescht wird; Schliessen ist im Dienst ohne Wirkung.
 */
#ifndef REGPROTO_H
#define REGPROTO_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define REG_PIPE            "\\PIPE\\REGISTRY"
#define REG_MSGMAX          2046        /* Nachricht der Pipe (NP_MSG)      */
#define REG_CHUNK           1024        /* Daten je Nachricht                */
#define REG_NAMEMAX         255         /* Schluesselname (Zeichen)          */
#define REG_VNAMEMAX        255         /* Wertname in einer Nachricht       */

/* feste Hauptschluessel (Win32) */
#define HKEY_CLASSES_ROOT       0x80000000UL
#define HKEY_CURRENT_USER       0x80000001UL
#define HKEY_LOCAL_MACHINE      0x80000002UL
#define HKEY_USERS              0x80000003UL
#define HKEY_PERFORMANCE_DATA   0x80000004UL
#define HKEY_CURRENT_CONFIG     0x80000005UL
#define HKEY_ROOT_NT            0x8000000FUL   /* \Registry (nur intern/REG)   */

/* Typen (wie NT) */
#define REG_NONE                0
#define REG_SZ                  1
#define REG_EXPAND_SZ           2
#define REG_BINARY              3
#define REG_DWORD               4
#define REG_DWORD_BIG_ENDIAN    5
#define REG_LINK                6
#define REG_MULTI_SZ            7
#define REG_QWORD               11

/* Optionen beim Anlegen (NtCreateKey) */
#define REG_OPTION_VOLATILE     0x0001
#define REG_OPTION_CREATE_LINK  0x0002
#define REG_OPTION_OPEN_LINK    0x0008
#define REG_CREATED_NEW_KEY     1
#define REG_OPENED_EXISTING_KEY 2

/* NTSTATUS */
#define STATUS_SUCCESS                  0x00000000UL
#define STATUS_BUFFER_OVERFLOW          0x80000005UL
#define STATUS_NO_MORE_ENTRIES          0x8000001AUL
#define STATUS_INVALID_HANDLE           0xC0000008UL
#define STATUS_INVALID_PARAMETER        0xC000000DUL
#define STATUS_NO_MEMORY                0xC0000017UL
#define STATUS_BUFFER_TOO_SMALL         0xC0000023UL
#define STATUS_ACCESS_DENIED            0xC0000022UL
#define STATUS_OBJECT_NAME_INVALID      0xC0000033UL
#define STATUS_OBJECT_NAME_NOT_FOUND    0xC0000034UL
#define STATUS_OBJECT_NAME_COLLISION    0xC0000035UL
#define STATUS_CANNOT_DELETE            0xC0000121UL
#define STATUS_KEY_DELETED              0xC000017CUL
#define STATUS_CHILD_MUST_BE_VOLATILE   0xC0000181UL
#define STATUS_NOT_SUPPORTED            0xC00000BBUL
#define STATUS_UNSUCCESSFUL             0xC0000001UL

/* Befehle */
#define RQ_OPEN         1   /* key, name -> handle; key 0: Name ist ein voller
                               Pfad mit Hauptschluessel (HKEY_..., HKLM ...) */
#define RQ_CREATE       2   /* key, name, a = Optionen, Klasse hinter dem
                               Namen (n2 Zeichen) -> handle, a = Ergebnis   */
#define RQ_QUERYVAL     3   /* key, name (Wert), a = Stelle, c = Puffer des
                               Kunden (0 = REG_MSGMAX) -> type, len (gesamt),
                               Daten ab a (bis REG_CHUNK)                   */
#define RQ_SETVAL       4   /* key, name, a = Stelle, b = Typ, c = gesamt;
                               Daten hinter dem Namen (n2 Byte). Stelle 0
                               legt neu an (Nullen), weitere Stuecke fuellen */
#define RQ_DELVAL       5   /* key, name                                     */
#define RQ_DELKEY       6   /* key (der Schluessel selbst, ohne Unterschl.) */
#define RQ_ENUMKEY      7   /* key, a = Nummer -> Name, Zeit, Klasse         */
#define RQ_ENUMVAL      8   /* key, a = Nummer, b = Stelle -> Name, Typ,
                               Laenge, Daten ab b                            */
#define RQ_QUERYKEY     9   /* key -> struct reg_keyinfo                     */
#define RQ_FLUSH        10  /* alles sofort schreiben                        */
#define RQ_IMPORT       11  /* Name = Dateipfad (ANSI-Bytes) -> a = Schluessel */
#define RQ_EXPORT       12  /* key, Name = Dateipfad -> REGEDIT4             */
#define RQ_PING         13  /* -> a = Version, b = Schluessel, c = Werte     */
#define RQ_NOTIFY       14  /* Stufe 2 (STATUS_NOT_SUPPORTED)                */
#define RQ_RENAME       15  /* key, name = neuer Name (wie NtRenameKey,
                               REGEDIT 15.12.2026)                           */

#define REGSRV_VERSION  1

/* Anfrage (danach Name: n1 Zeichen UTF-16, dann n2 Zeichen/Byte) */
struct reg_rq {
    unsigned short op;
    unsigned short n1, n2;
    unsigned long  key;
    unsigned long  a, b, c;
};

/* Antwort (danach Name/Daten je Befehl) */
struct reg_rp {
    unsigned long  status;
    unsigned long  handle;
    unsigned long  a, b, c;     /* je Befehl: Typ, Laenge, Ergebnis ...   */
    unsigned short n1, n2;      /* Name (Zeichen), Daten (Byte)           */
    unsigned long  time_lo, time_hi;    /* FILETIME (ENUMKEY, QUERYKEY)   */
};

/* RQ_QUERYKEY: Daten der Antwort */
struct reg_keyinfo {
    unsigned long nsub, maxsub, maxclass;
    unsigned long nval, maxvname, maxvdata;
    unsigned short nclass;      /* Klasse folgt (Zeichen)                 */
};

#pragma pack(pop)

#endif

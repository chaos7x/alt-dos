/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - native API, gemeinsam fuer Kernel und Subsysteme
 *
 * Neutral: kein Name, kein Fehler und keine Regel gehoert Win32, FAPI oder
 * POSIX (docs/KERNEL-7X.md, "Schichten"). Programme rufen sie nicht selbst,
 * nur die Bibliotheken der Subsysteme.
 *
 * VERSUCH, aber: Text- und Fensterprogramme der 7.x laufen unveraendert auf
 * der 6.10 (dort apps/f32.h und docs/FAPI32S.md, Stand a71e9c00). Was die FAPI32
 * davon benutzt, aendert weder Nummer noch Argumente, Strukturen oder
 * Fehlerwerte: Aufrufe 0-35, 37-39, 54 ("DISPLAY": Handle zum Schreiben,
 * dann zum Lesen), 57 und 62, dazu der Einsprung, die Ladeadresse 400000h
 * und die Kennung .atdos ("ATS1", 1 = Fensterprogramm). Neues bekommt
 * neue Nummern oder haengt in Strukturen hinten an, mit Laenge oder Merker.
 * Der Rest ist noch nicht festgeschrieben.
 *
 * Aufruf: INT C0h, EAX = Nummer, EBX ECX EDX ESI EDI = Argumente. Ergebnis in
 * EAX, alle anderen Register bleiben. Negativ (-1 bis -4095) = NK_E_*.
 * Nummer: Bits 13:12 waehlen die Tabelle (bisher nur 0), 11:0 den Platz. */
#ifndef NKAPI_H
#define NKAPI_H

#include <stdint.h>

#define NK_VECTOR       0xC0

/*                      Nr     EBX, ECX, ...                    Ergebnis    */
#define NK_EXIT          0  /* rc                               -           */
#define NK_WRITE         1  /* Handle, Puffer, Laenge, Stelle lo, hi  Laenge */
#define NK_CLOSE         2  /* Handle                           0           */
#define NK_CREATE        3  /* NKO_*, Anfangswert               Handle      */
#define NK_SIGNAL        4  /* Handle, Anzahl (nur Zaehler)     0           */
#define NK_RESET         5  /* Handle (Ereignis)                0           */
#define NK_WAIT          6  /* Handles, Anzahl, NKW_*, ms       siehe unten */
#define NK_PROC_START    7  /* struct nk_start *                Handle      */
#define NK_PROC_KILL     8  /* Handle, rc                       0           */
#define NK_PROC_INFO     9  /* Handle, struct nk_procinfo *     0           */
#define NK_THREAD_START 10  /* Einsprung, Stapelende, Argument, Prio  Handle */
#define NK_THREAD_EXIT  11  /* -                                -           */
#define NK_YIELD        12  /* -                                0           */
#define NK_MEM_ALLOC    13  /* Adresse oder 0, Groesse, NKP_*   Adresse     */
#define NK_MEM_FREE     14  /* Adresse, Groesse; 0 = Bereich     0           */
#define NK_MEM_PROTECT  15  /* Adresse, Groesse, NKP_*          0           */
#define NK_CLOCK        16  /* uint64_t * (Mikrosekunden)       0           */
#define NK_FILTER       17  /* erlaubte Aufrufe: 0-31, 32-63    0           */
#define NK_SYSINFO      18  /* struct nk_sysinfo *              0           */
#define NK_OPEN         19  /* Pfad, Laenge, NKF_*              Handle      */
#define NK_READ         20  /* Handle, Puffer, Laenge, Stelle lo, hi  Laenge */
#define NK_READDIR      21  /* Handle, struct nk_dirent *       0           */
#define NK_FILEINFO     22  /* Handle, struct nk_fileinfo *     0           */
#define NK_VOLINFO      23  /* Buchstabe, struct nk_volinfo *   0           */
#define NK_REMOVE       24  /* Pfad, Laenge                     0           */
#define NK_RENAME       25  /* alt, Laenge, neu, Laenge, NKR_*  0           */
#define NK_SETINFO      26  /* Handle, struct nk_fileinfo *, NKI_*  0       */
#define NK_SYNC         27  /* Handle oder -1 = alle Laufwerke  0           */
#define NK_PIPE         28  /* int32_t[2]: Lese-, Schreibende   0           */
#define NK_DUP          29  /* Handle, Platz oder -1            Handle      */
#define NK_SETTIME      30  /* Sekunden seit 1970, Ortszeit     0           */
#define NK_SHUTDOWN     31  /* NKD_*                            0           */
#define NK_CON_INFO     32  /* Konsole, struct nk_coninfo *     0           */
#define NK_CON_SET      33  /* Konsole, struct nk_coninfo *, NKC_SET_*  0   */
#define NK_CON_DRAW     34  /* Konsole, Zellen, Anzahl, ab Zelle  0         */
#define NK_PROC_NEXT    35  /* Nummer, struct nk_procstat *     0           */
#define NK_SCREEN       36  /* Bildschirm, NKG_*, Argumente    0           */
#define NK_PROC_OPEN    37  /* Nummer aus NK_PROC_NEXT          Handle      */
#define NK_VOLSET       38  /* Buchstabe, struct nk_volinfo *, NKVI_*  0    */
#define NK_DISKINFO     39  /* Platte ab 0, struct nk_diskinfo *  0         */
#define NK_DISKSCAN     40  /* Handle einer Platte (NKF_WRITE)  0           */
#define NK_SOCKET       41  /* NKN_TCP, _UDP, _PING              Handle      */
#define NK_SOCKCTL      42  /* Handle, NKN_*, struct nk_addr *, Wert  siehe unten */
#define NK_SENDTO       43  /* Handle, Puffer, Laenge, struct nk_addr *  Laenge */
#define NK_RECVFROM     44  /* Handle, Puffer, Laenge, struct nk_addr *, ms  Laenge */
#define NK_NETINFO      45  /* Karte ab 0, struct nk_netif *    0           */
#define NK_NETSET       46  /* Karte ab 0, struct nk_netcfg *   0           */
#define NK_RANDOM       47  /* Puffer, Laenge                   0           */
#define NK_FS_ATTACH    48  /* Buchstabe, struct nk_fsreg *     Handle      */
#define NK_FS_GET       49  /* Handle, struct nk_fsreq *, Puffer, ms  0     */
#define NK_FS_PUT       50  /* Handle, struct nk_fsreq *, Puffer  0         */
#define NK_FS_CTL       51  /* Buchstabe, NKFC_*, struct nk_fsreg *  0      */
#define NK_DISPLAY      52  /* Anzeige, NKDI_*, Argumente       siehe unten */
#define NK_PORT         53  /* Name, Laenge                     Handle      */
#define NK_CONNECT      54  /* Name, Laenge, int32_t[2]         0           */
#define NK_ACCEPT       55  /* Port, int32_t[2]                 Programm    */
#define NK_SERIAL       56  /* Handle, struct nk_serial *, NKL_*  0          */
#define NK_KEYRATE      57  /* Tastenwiederholung wie Tastaturbefehl F3h (Bit 0-4
                             * Rate, 5-6 Verzoegerung), -1 = nur fragen  bisher */
#define NK_SOUND        58  /* Handle, NKS_*, zwei Argumente    siehe unten */
#define NK_CD           59  /* Buchstabe, NKCD_*, zwei Argumente 0           */
#define NK_DEV_NEXT     60  /* Nummer, struct nk_devinfo *      0           */
#define NK_VCPU         61  /* NKVC_*                           siehe unten */
#define NK_CON_READ     62  /* Konsole, Zellen, Anzahl, ab Zelle  Anzahl     */
#define NK_CON_IMAGE    63  /* Konsole, struct nk_picture *  Stand siehe unten */
#define NK_NCALLS       64

/* NK_CREATE */
#define NKO_EVENT        0  /* bleibt gesetzt bis NK_RESET */
#define NKO_EVENT_AUTO   1  /* weckt einen, ist dann wieder aus */
#define NKO_SEM          2
#define NKO_MUTEX        3  /* Freigabe mit NK_SIGNAL */
#define NKO_BREAK        4  /* Strg+C der eigenen Sitzung: gesetzt wird immer
                             * das zuletzt angelegte, das es noch gibt. Gibt
                             * es keins, endet die Sitzung, nur die erste nicht */
#define NKO_CONSOLE      5  /* Anfangswert 0: die der eigenen Sitzung, auch wenn
                             * 0 bis 2 umgeleitet sind (NK_E_NOTFOUND: keine);
                             * NKC_NEW, NKC_NEWFRONT: eine neue */
#define NKC_NEW          1  /* wird mit NKB_CONSOLE zur Sitzung ... */
#define NKC_NEWFRONT     2  /* ... und kommt nach vorn, wenn die eigene es ist
                             * oder es keine eigene und vorn keine Grafik gibt */
#define NKO_NULL         6  /* liest nichts, verschluckt alles */
#define NKO_DISPLAY      7  /* Grafikkarte, Tasten und Maus der eigenen
                             * Sitzung, siehe NK_DISPLAY */
#define NKO_VIEW         8  /* Handle einer Konsole mit NKC_VIEW: ihr
                             * Bildschirm, siehe struct nk_view */
#define NKC_VIEW         3  /* NKO_CONSOLE: eine fuer NKO_VIEW */
#define NKO_SERIAL       9  /* serieller Anschluss ab 0, siehe NK_SERIAL */
#define NKO_PARALLEL    10  /* Druckeranschluss ab 0 (LPT1 bis LPT3), nur schreiben:
                             * wartet, bis alles draussen ist; an der Stelle
                             * NK_TRY nimmt er, was der Drucker ohne Pause
                             * annimmt, auch 0. NK_E_BUSY = schon offen */

#define NKO_SOUND       11  /* Soundkarte, Anfangswert NKSO_*, siehe NK_SOUND */

/* NK_PIPE: Lesen wartet auf das erste Byte und liefert, was da ist; 0 =
 * niemand schreibt mehr. Schreiben wartet, bis alles untergebracht ist;
 * NK_E_PIPE = niemand liest mehr. Auf beide Enden kann man warten.
 * NK_WRITE an der Stelle NK_TRY, NK_TRY wartet nicht: passt nicht alles, wird
 * nichts geschrieben, NK_E_FULL.
 * NK_WRITE auf eine Konsole an der Stelle Farbe, NK_COLOR schreibt in dieser Farbe
 * (1 bis FFh, wie die Zellen von NK_CON_DRAW), sonst grau auf schwarz.
 * NK_DUP: zweites Handle auf dasselbe Objekt, die Stelle in der Datei ist
 * gemeinsam. Ein Platz unter NK_NSTD wird vorher frei gemacht. */

/* NK_SHUTDOWN: erst alles sichern. Kehrt sofort zurueck. */
#define NKD_HALT         0
#define NKD_REBOOT       1

/* NK_WAIT: auf 0 bis 64 Handles (0 = nur schlafen). Ergebnis: Nummer in der
 * Liste, + NK_ABANDONED bei verwaistem Mutex, oder NK_E_TIMEOUT. */
#define NKW_ANY          0
#define NKW_ALL          1
#define NK_FOREVER       0xFFFFFFFFUL
#define NK_ABANDONED     0x80

/* Rechte je Seite; 0 = nur reserviert. Speicher belegt erst der Zugriff. */
#define NKP_R            1
#define NKP_W            2
#define NKP_X            4  /* ohne NX-Bit nur zur Kenntnis */
/* Nur NK_MEM_ALLOC: Speicher, den sich Programme teilen koennen. Mit zwei weiteren
 * Argumenten (Nummer des Programms wie nk_procstat.id, Adresse dort) statt neuem den
 * Bereich, den jenes ebenso angelegt hat; Groesse hoechstens seine, sonst NK_E_ARG. Wer
 * die Adresse kennt, darf. Die Seiten bleiben, bis der letzte sie freigibt. */
#define NKP_SHARE        8

/* NK_OPEN: "C:\DIR\DATEI", auch mit /, in UTF-8; immer ab dem Laufwerk, das
 * aktuelle Verzeichnis fuehrt die Bibliothek. Oeffnet Dateien und
 * Verzeichnisse; ohne NKF_WRITE nur zum Lesen. */
#define NK_PATHMAX       1024
#define NKF_WRITE        0x01
#define NKF_CREATE       0x02   /* anlegen, falls es sie nicht gibt */
#define NKF_EXCL         0x04   /* mit CREATE: gibt es sie, NK_E_EXISTS */
#define NKF_TRUNC        0x08   /* auf 0 kuerzen, verlangt WRITE */
#define NKF_DIR          0x10   /* mit CREATE: ein Verzeichnis anlegen */
#define NKF_APPEND       0x20   /* ab dem Dateizeiger heisst: am Ende */
#define NKF_VOLUME       0x40   /* "C:" = das ganze Laufwerk, Sektor fuer Sektor.
     * Gelesen wird, was gerade gilt, auch wenn es noch nicht auf der Platte
     * steht. Mit NKF_WRITE gesperrt: niemand darf etwas darauf offen haben,
     * andere bekommen bis zum Schliessen NK_E_BUSY, danach wird es neu
     * eingehaengt. Einen Dateizeiger gibt es nicht, NK_READ und NK_WRITE
     * brauchen die Stelle; geschrieben werden ganze Sektoren zu 512 Byte,
     * sofort und in dieser Reihenfolge (sicher nach NK_SYNC).
     * "#0" ist die ganze Platte 0 samt Partitionstabelle, auch gelesen wird
     * dort sektorweise. Mit NKF_WRITE darf sie nur einer offen haben, ihre
     * Laufwerke bleiben benutzbar; in deren Bereich schreibt sie nur, solange
     * dort nichts eingehaengt ist, sonst NK_E_BUSY. */
#define NKF_ALONE        0x80   /* wer schreibt, hat die Datei allein: NK_E_BUSY, wenn
     * schon jemand schreibt, mit NKF_WRITE auch, wenn sie jemand liest. Gilt nur
     * unter denen, die es angeben (alle Programme der FAPI) */

/* NK_DISKSCAN liest die Partitionen neu ein: unveraenderte und verlaengerte
 * behalten Laufwerk und offene Dateien, geloeschte verlieren es, neue bekommen
 * den naechsten freien Buchstaben. NK_E_BUSY: auf einem, das wegfiele, ist
 * etwas offen; NK_E_DENIED: das Startlaufwerk fiele weg. Beide Male bleibt
 * alles, wie es war. */
struct nk_diskinfo {        /* NK_DISKINFO; NK_E_NOTFOUND = keine solche */
    uint32_t sectors_lo, sectors_hi;    /* zu 512 Byte */
    char name[12];          /* Anschluss, "IDE 0" */
    uint32_t flags;         /* NKDF_* */
    uint32_t volumes;       /* Laufwerke mit Buchstaben darauf */
    uint16_t cyls, heads, spt;          /* wie das BIOS sie sieht, 0 = nicht;
                                         * cyls hoechstens 1024 */
    uint16_t sector;        /* Byte je Sektor der Platte; danach zaehlen die
                             * Partitionstabellen und Bootsektoren darauf */
};
#define NKDF_READONLY    1
#define NKDF_SYSTEM      2  /* das Startlaufwerk liegt darauf */

/* NK_REMOVE: Datei oder leeres Verzeichnis. Was noch offen ist oder laeuft:
 * NK_E_BUSY. NK_RENAME: auch in ein anderes Verzeichnis desselben Laufwerks,
 * offene Handles gelten weiter. */
#define NKR_REPLACE      1      /* vorhandene Datei in einem Schritt ersetzen */

/* NK_SETINFO: was gilt. Groesser wird mit Nullen gefuellt. */
#define NKI_SIZE         1
#define NKI_ATTR         2      /* ohne NKA_DIR */
#define NKI_TIME         4
#define NKI_POS          8      /* Dateizeiger, die Datei bleibt gleich */

/* NK_WRITE auf Dateien: Stelle wie bei NK_READ. Geschriebenes sehen alle
 * sofort, auf der Platte steht es spaetestens nach einigen Sekunden, sicher
 * nach NK_SYNC. */

/* NK_READ. Datei: ab der angegebenen Stelle, beide Haelften -1 = ab dem
 * Dateizeiger, der dann weitergeht; 0 = Dateiende. Konsole: wartet auf
 * Tasten und liefert uint16_t, Laenge in Byte: Zeichen in CP437 oder NKK_*.
 * Auf die Konsole kann man auch mit NK_WAIT warten. */
#define NK_POS           0xFFFFFFFFUL
#define NKK_F1           0x13B  /* bis F10 144h, F11 157h, F12 158h */
#define NKK_HOME         0x147
#define NKK_UP           0x148
#define NKK_PGUP         0x149
#define NKK_LEFT         0x14B
#define NKK_RIGHT        0x14D
#define NKK_END          0x14F
#define NKK_DOWN         0x150
#define NKK_PGDN         0x151
#define NKK_INS          0x152
#define NKK_DEL          0x153
#define NKK_ALT          0x138  /* Alt allein gedrueckt und losgelassen */
/* Ergibt eine Taste kein Zeichen (Alt+D, Strg+1), kommt 100h + Scancode. */

#define NKA_READONLY     0x01
#define NKA_HIDDEN       0x02
#define NKA_SYSTEM       0x04
#define NKA_DIR          0x10
#define NKA_ARCHIVE      0x20

struct nk_fileinfo {
    uint32_t size_lo, size_hi;
    uint32_t attr;          /* NKA_* */
    uint32_t mtime;         /* Sekunden seit 1970, bisher Ortszeit */
    uint32_t kind;          /* NKH_*, nur NK_FILEINFO */
    uint32_t pos_lo, pos_hi;    /* Dateizeiger, ebenso */
};
#define NKH_FILE         0
#define NKH_CONSOLE      1
#define NKH_PIPE         2
#define NKH_NULL         3
#define NKH_VOLUME       4
#define NKH_SERIAL       5
#define NKH_PARALLEL     6
#define NKH_SOUND        7
struct nk_dirent {          /* NK_READDIR; am Ende NK_E_NOTFOUND */
    struct nk_fileinfo i;
    uint32_t name_len;
    char name[768];         /* UTF-8, mit 0 am Ende. Dahinter der kurze Name in
                             * CP437, falls das Dateisystem einen anderen als den
                             * langen kennt, sonst eine weitere 0 */
};
/* NK_VOLINFO. Ein Laufwerk, das noch kein Dateisystem hat, liefert NKV_RAW
 * und fs = ""; Dateien gibt es dort nicht (NK_E_FORMAT), NKF_VOLUME geht. */
struct nk_volinfo {
    uint32_t total_kb, free_kb;
    char fs[8];             /* "FAT12", "FAT16", "FAT32", "ISO9660", "HPFS",
                             * "EXT2" .. "EXT4", "EXFAT" */
    char label[36];         /* UTF-8, mit 0 am Ende */
    uint32_t serial;
    uint32_t flags;         /* NKV_* */
    uint32_t start_lo, start_hi;        /* erster Sektor auf der Platte */
    uint32_t sectors_lo, sectors_hi;    /* zu 512 Byte */
    uint8_t  type;          /* aus der Partitionstabelle */
    uint8_t  spt;           /* Geometrie von dort, fuer den Bootsektor */
    uint16_t heads;
    uint32_t disk;          /* Nummer wie bei NK_DISKINFO, ~0 = keine */
};
#define NKVI_LABEL       1  /* NK_VOLSET: "" = keine */

#define NKV_DIRTY        1  /* war beim Start nicht sauber abgemeldet */
#define NKV_FAILED       2  /* Schreibfehler, nimmt nichts mehr an */
#define NKV_RAW          4  /* nicht formatiert */
#define NKV_READONLY     8  /* die Platte nimmt nichts an */
#define NKV_NOMEDIA     16  /* Laufwerk leer: nur flags gilt */
#define NKV_FLOPPY      32  /* Diskettenlaufwerk */
#define NKV_CD          64
#define NKV_SERVED     128  /* ein Programm bedient es (NK_FS_ATTACH) */
#define NKV_LOST       256  /* Schreibfehler, einzelne Daten gingen verloren */
#define NKV_EJECT     2048  /* NKCD_EJECT geht: CD oder USB-Stick */
#define NKV_GPT       1024  /* steht in einer GUID-Tabelle, type nennt nur die Art */
#define NKV_FSRO       512  /* dieses Dateisystem wird nur gelesen; formatieren geht */

/* Einsprung eines Programms: _start(args, env, env_len), beides auf seinem
 * Stapel, args endet mit 0. env reicht der Kernel durch, ohne hineinzusehen.
 * Vereinbart ist "NAME=WERT" in UTF-8, je mit 0 am Ende; "=C:=C:\DIR" ist das
 * Verzeichnis auf C:, "=:=C" das aktuelle Laufwerk. So versteht jedes
 * Subsystem die Umgebung des anderen. */
#define NK_NSTD          3
struct nk_start {
    const char *name;       /* Pfad, oder Name eines mitgeladenen Programms */
    uint32_t    name_len;
    const char *args;
    uint32_t    args_len;   /* bis NK_ARGMAX */
    int32_t     std[NK_NSTD];   /* werden Handle 0-2 des neuen, -1 = keins */
    uint64_t    filter;     /* wird mit dem eigenen Filter verknuepft */
    const char *env;
    uint32_t    env_len;    /* bis NK_ENVMAX */
    uint32_t    flags;      /* NKB_* */
    int32_t     con;        /* nur mit NKB_CONSOLE */
    uint32_t    prio;       /* wie NK_THREAD_START, 0 = normal */
};
#define NK_ARGMAX        512
#define NK_ENVMAX        3072
#define NKB_TIED         1  /* endet spaetestens mit dem, der es startet */
#define NKB_CONSOLE      2  /* gehoert zur Sitzung von con, sonst zur eigenen */
#define NKB_NOCONSOLE    4  /* zu keiner: keine Tasten, kein Strg+C */
#define NK_ALLCALLS      (~0ULL)

struct nk_procinfo {
    uint32_t state;         /* NKS_* */
    int32_t  rc;
    uint32_t fault;         /* bei NKS_FAULT: Ausnahme, bei Speichermangel */
    uint32_t fault_addr;    /* NK_FAULT_NOMEM; Adresse bei Seitenfehler */
    uint32_t fault_ip;
};
#define NKS_RUN          0
#define NKS_EXIT         1
#define NKS_KILLED       2
#define NKS_FAULT        3
#define NK_FAULT_NOMEM   0x100
#define NK_FAULT_IO      0x101  /* Seite nicht von der Platte zu lesen */

struct nk_sysinfo {
    uint32_t free_pages, threads, procs, switches;  /* frei: samt Cache */
    uint32_t cache_pages, total_pages;
    uint32_t dirty_pages;   /* davon noch nicht auf der Platte */
    uint32_t time;          /* Sekunden seit 1970, bisher Ortszeit */
    uint32_t idle_pages;    /* Seiten des Caches, die in "frei" stecken */
    uint32_t cache_hits, cache_misses;
    uint32_t kernel_pages;  /* Code und Daten samt Belegungsliste */
    uint32_t object_pages;  /* kleine Kernelobjekte */
    uint32_t stack_pages;   /* Kernelstapel samt ihren Tabellen */
    uint32_t table_pages;   /* Seitentabellen des Kernels ... */
    uint32_t space_pages;   /* ... und der Prozesse */
    uint32_t low_kb;        /* RAM unter 1 MB, vergibt der Kernel nicht */
    uint32_t lost;          /* Schreibfehler: Zaehler << 8 | letztes Laufwerk */
};

/* NK_PROC_OPEN: Handle auf einen beliebigen laufenden Prozess, als haette man
 * ihn selbst gestartet; NK_E_NOTFOUND = inzwischen beendet. NK_PROC_KILL kehrt
 * sofort zurueck, das Ende zeigt NK_WAIT. Alle mit NKB_TIED daran enden mit.
 * NK_E_DENIED bei denen mit NKQ_FIXED: das System braucht sie.
 *
 * NK_PROC_NEXT: der Prozess mit der naechsten Nummer nach der angegebenen,
 * 0 = der erste; NK_E_NOTFOUND = keiner mehr. Nummern steigen und werden nicht
 * wiederverwendet; sie dienen nur zum Aufzaehlen, Rechte gibt nur ein Handle.
 * Seiten: gemeint sind belegte. */
#define NK_ARGSHOW       64
struct nk_procstat {
    uint32_t id, parent;    /* parent 0: vom Kernel gestartet */
    uint32_t threads, handles;
    uint32_t code_pages;    /* gemeinsam mit dem Cache */
    uint32_t data_pages;    /* eigene des Programmabbilds */
    uint32_t stack_pages;
    uint32_t alloc_pages;   /* NK_MEM_ALLOC */
    uint32_t file, volume;  /* gleiche Programmdatei = beides gleich */
    uint32_t session;       /* Nummer der Sitzung, 0 = keine */
    uint32_t flags;         /* NKQ_* */
    uint64_t cpu_us;        /* Rechenzeit aller Threads, auch im Kernel */
    uint64_t age_us;        /* seit dem Start */
    char name[16];
    char args[NK_ARGSHOW];  /* Anfang der Argumente, UTF-8 */
};
#define NKQ_SELF         1  /* der Aufrufer selbst */
#define NKQ_FIXED        2  /* nicht zu beenden */
#define NKQ_TIED         4  /* haengt an parent (NKB_TIED) */
#define NKQ_READY        8  /* rechnet oder will rechnen, sonst wartet er */

/* Konsole als Bild. Zelle = Zeichen in CP437 | Farbe << 8, gezaehlt ab links
 * oben, zeilenweise. NK_CON_DRAW zeigt alles in einem Zug, was hinter dem Bild
 * laege, faellt weg; NK_CON_READ liest es. NKC_FULL gibt dem Programm alle Zeilen, auch Titel und
 * Status; das Bild darunter kommt zurueck, wenn es sie abgibt oder endet. Hat
 * sie schon ein anderer: NK_E_BUSY. */
struct nk_coninfo {
    uint32_t cols, rows;    /* nur NK_CON_INFO */
    uint32_t row, col;      /* Cursor */
    uint32_t flags;         /* NKC_* */
    uint32_t mods;          /* NKM_*: gerade gedrueckt, nur NK_CON_INFO */
    char title[32];         /* CP437, mit 0 am Ende */
};
#define NK_TITLE         32
#define NKC_FULL         1
#define NKC_HIDDEN       2  /* Cursor aus */
#define NKC_RAW          8  /* mit NKC_FULL: NK_READ liefert je Taste zwei uint16_t,
                             * auch beim Loslassen: wie sonst (0 = nichts davon,
                             * NKK_BREAK bei Strg+C) und Satz 1 der Tastatur, Bit 7:
                             * mit E0h davor, Bit 8: losgelassen; 0: unbekannt */
#define NKC_MOUSE        16 /* mit NKC_RAW: auch die Maus. Ihre Saetze haben NKC_M_IS im
                             * zweiten Wort: dort Bit 12-14 Tasten, Bit 8-11 Rad
                             * (-8 bis 7), im ersten je 8 Bit Weg rechts, unten.
                             * In NK_CON_INFO: es gibt eine */
#define NKC_M_IS         0x8000
#define NKC_FRONT        4  /* auf dem Bildschirm, nur NK_CON_INFO */
#define NKC_SET_CURSOR   1  /* NK_CON_SET: row, col und NKC_HIDDEN gelten */
#define NKC_SET_FULL     2  /* ... NKC_FULL gilt, nur in der eigenen Sitzung */
#define NKC_SET_TITLE    4  /* ... title gilt, leer = Name des Programms */
#define NKM_SHIFT        0x01
#define NKM_CTRL         0x02
#define NKM_ALT          0x04
#define NKM_ALTGR        0x08
#define NKM_NUM          0x20
#define NKM_CAPS         0x40

/* Bildschirm: bekommt nur der Konsolendienst, vom Kernel als Handle 0. NK_READ
 * liefert ein uint32_t mit NKE_*, NK_WAIT wartet darauf. Eine Sitzung endet mit
 * ihrem letzten Prozess, dann kommt die zuletzt gezeigte nach vorn. Alt+Esc
 * wechselt der Kernel selbst. */
#define NKE_LIST         1  /* Strg+Esc */
#define NKE_TASKS        4  /* Strg+Umschalt+Esc */
#define NKE_CHANGED      2  /* andere Sitzung vorn, neue, beendete, Titel */
#define NKG_NEXT         0  /* Nummer, struct nk_session *: die danach */
#define NKG_SHOW         1  /* id */
#define NKG_POPUP        2  /* Konsole: vor alle Sitzungen, bis zum Schliessen */
#define NKG_END          3  /* id: alle ihre Prozesse beenden */
#define NKG_BAR          4  /* 0 = Titel, 1 = Status; 80 Zellen */
struct nk_session {
    uint32_t id;            /* wird nicht wiederverwendet */
    uint32_t nr;            /* ab 1, kleinste freie */
    uint32_t flags;         /* NKC_FRONT */
    char title[NK_TITLE];
};

/* --- Dienste --------------------------------------------------------------
 * NK_PORT meldet einen Dienst unter einem Namen an (bis 31 Byte, beliebig, aber
 * genau so geschrieben; vergeben: NK_E_EXISTS), bis das Handle geschlossen
 * wird. NK_CONNECT verbindet: zwei Pipes, [0] zum Lesen, [1] zum Schreiben;
 * NK_E_NOTFOUND = den Dienst gibt es nicht. Der Dienst wartet auf sein Handle
 * und holt seine Enden mit NK_ACCEPT (NK_E_TIMEOUT: niemand da). Was der
 * Rufer schon hineinschreibt, bevor er dran ist, geht nicht verloren. Das
 * Ergebnis ist die Nummer des Programms (wie nk_procstat.id). */
#define NK_PORTNAME      32
#define NK_TRY           0xFFFFFFFEUL
#define NK_COLOR         0xFFFFFFFDUL

/* --- Punkte statt Text ------------------------------------------------------
 * Wer seine Konsole im ganzen Bild hat (NKC_FULL), darf dort auch Punkte zeigen. Das
 * Ergebnis sagt, was gerade geht: 0 = nichts, eine andere Sitzung ist vorn; sonst NKCI_VGA oder NKCI_PIXELS in den unteren vier
 * Bit, darueber ein Zaehler. Hat er sich geaendert, ist vom Bild nichts mehr da und es
 * muss ganz kommen. NKCI_ASK fragt nur, Zeiger 0 kehrt zum Text zurueck; das geschieht
 * auch mit dem Ende von NKC_FULL. Eine Konsole im Fenster wird solange eine eigene
 * Sitzung und kommt nach vorn.
 *
 * NKCI_VGA: die Karte ist eine VGA im Textmodus und bekommt Register und Speicher so,
 * wie sie das Programm hat; geschrieben wird nur, was sich geaendert hat. NKCI_RUNS
 * bringt nur Speicher. NKCI_PIXELS: ein Byte je Punkt samt Palette, der Kernel
 * vergroessert es auf 4:3. */
#define NKCI_ASK         0
#define NKCI_VGA         1
#define NKCI_PIXELS      2
#define NKCI_RUNS        3
#define NKCI_NEW         6  /* wie _VGA, vorher wird der Bildspeicher leer */
#define NKCI_CHAIN       4  /* nk_vgarun.how: 0-3 = Ebene, vier Punkte je vier Byte */
#define NKCI_B800        5  /* ... oder die Bildspeicher der CGA */
#define NKCI_MAXRUN      64
struct nk_vga {
    uint8_t  misc, seq[5], crtc[25], gc[9], attr[21];
    uint8_t  pal[768];      /* je 6 Bit */
};
struct nk_vgarun {
    const void *src;
    uint16_t off, len;      /* off + len bis 64 KB */
    uint32_t how;
};
struct nk_picture {
    uint32_t kind;          /* NKCI_* */
    const struct nk_vgarun *run;
    uint32_t nrun;
    const struct nk_vga *vga;
    uint32_t width, height; /* bis 800 x 600 */
    uint32_t first, lines, pitch;       /* nur diese Zeilen, bits zeigt auf first */
    const uint8_t *bits;
    const uint32_t *colour; /* 256 mal RRGGBBh, 0 = wie beim letzten Mal */
};

/* --- Prozessor fuer Real-Mode-Programme (DOS-Box) ---------------------------
 * Fuehrt Code im Real Mode aus, bis etwas zu tun ist, das zu einem Rechner
 * gehoert und nicht zum Prozessor. Wie er das macht (V86, spaeter VT-x oder
 * ein Emulator), sieht man von aussen nicht. Von DOS, BIOS und Geraeten weiss
 * der Kernel nichts.
 *
 * NKVC_NEW legt ihn an, je Prozess einen: Ergebnis ist die Adresse von struct
 * nk_vcpu, sein Speicher (NK_VCPU_MEM Byte, erst leer) beginnt bei Adresse 0
 * des Prozesses. Vorher darf dort nichts liegen, also als Erstes aufrufen.
 * NKVC_RUN laesst ihn mit den Registern aus struct nk_vcpu laufen und liefert
 * NKVX_*, die Register sind dann nachgetragen.
 *
 * Interrupts, CLI, STI, PUSHF, POPF, INT und IRET erledigt der Kernel selbst,
 * das Interruptflag gilt nur im Programm. Mit kick holt ein anderer Thread ihn
 * heraus, sobald das Flag es erlaubt (NKVK_IRQ) oder sofort (NKVK_NOW). */
#define NKVC_NEW         0
#define NKVC_RUN         1
#define NKVC_MAP         2  /* Ziel, Quelle, Seiten (4 KB): zeigt eigenen Speicher
                             * auch im oberen der Box (A0000h bis 10FFFFh), bis
                             * etwas anderes dorthin kommt oder er frei wird.
                             * Quelle: NK_MEM_ALLOC oder unter A0000h, 1 = leerer
                             * Speicher, 2 = jeder Zugriff kommt als NKVX_PAGE */
#define NKVC_LDT         3  /* erster Eintrag, Anzahl, uint64_t *: Deskriptoren
                             * setzen, nicht waehrend er laeuft. Geht auch ohne
                             * NKVC_NEW, dann gehoeren sie dem Prozess (FAPI16) */
#define NK_LDT_MAX       8192
#define NK_VCPU_MEM      0x110000
#define NKVX_OP          1  /* CS:IP zeigt auf einen Befehl, den der Aufrufer
                             * nachbildet: IN, OUT, HLT, unbekannte */
#define NKVX_PAGE        2  /* CS:IP greift auf addr zu, dort ist nichts */
#define NKVX_KICK        3  /* wegen kick; loeschen muss es der Aufrufer */
#define NKVX_FPU         4  /* Gleitkommafehler (IRQ 13) */
#define NKVK_IRQ         1
#define NKVK_NOW         2
/* pm: der Code laeuft im Protected Mode, die Segmente sind Selektoren aus
 * NKVC_LDT (nur Code und Daten, stets Ring 3). Alle Adressen des Prozesses sind
 * dann zu sehen. Der Kernel erledigt CLI und STI samt PUSHF, POPF und IRET
 * dazwischen; jede andere Ausnahme und jedes INT n kommt als NKVX_OP heraus, mit
 * der Nummer in addr und dem Fehlercode der CPU in write.
 *
 * bank: Umschalten von Speicher ueber einen Port, ohne dass es herauskommt.
 * OUT DX, AL (AX, EAX) mit einem Wert aus der Liste wirkt dann wie NKVC_MAP
 * (bank_at, from, bank_pages). bank_hit nennt danach den letzten Treffer,
 * Nummer + 1; loeschen muss es der Aufrufer. bank_left zaehlt herunter, bei 0
 * kommt der Befehl wieder als NKVX_OP. */
#define NK_NBANK         8
struct nk_bank {
    uint16_t port, size;                /* 1, 2, 4 Byte */
    uint32_t val, from;
};
struct nk_vcpu {
    uint32_t edi, esi, ebp, pm, ebx, edx, ecx, eax;
    uint32_t eip, cs, eflags, esp, ss, es, ds, fs, gs;
    uint32_t addr, write;               /* NKVX_PAGE */
    volatile uint32_t kick;             /* NKVK_* */
    uint32_t exits;                     /* zaehlt mit, wie oft er herauskam */
    uint32_t lost;                      /* Interrupts wieder an, weil kein POPF zu sehen war */
    uint32_t bank_n, bank_at, bank_pages, bank_left, bank_hit;
    struct nk_bank bank[NK_NBANK];
};

/* --- Serielle Anschluesse --------------------------------------------------
 * NK_CREATE(NKO_SERIAL, 0-3) oeffnet COM1 bis COM4: NK_E_NOTFOUND = den gibt es
 * nicht, NK_E_BUSY = ein anderes Handle hat ihn. Lesen wartet auf das erste
 * Zeichen, Schreiben, bis alles im Puffer steht; an der Stelle NK_TRY wartet
 * beides nicht und meldet, wie viel es war (auch 0). Auf das Handle kann man
 * warten: es ist gesetzt, solange Zeichen da sind. Nach dem Schliessen geht der
 * Rest noch hinaus, DTR faellt. NK_SERIAL stellt ein, was NKL_* nennt (0:
 * nichts), und liefert den Stand; Fehler in lsr meldet es einmal. */
struct nk_serial {
    uint32_t baud;          /* bis 115200; zurueck kommt die wirkliche */
    uint8_t  lcr;           /* Datenbits - 5 | 4 = 2 Stoppbits | Paritaet, wie
                             * im Register des 8250 */
    uint8_t  flow;          /* NKL_CTS, _XON */
    uint8_t  wires;         /* NKL_DTR, _RTS, _BREAK */
    uint8_t  fifo;          /* -> hat eine Warteschlange (16550) */
    uint8_t  lsr, msr;      /* -> wie beim 8250; Bit 5, 6: alles gesendet */
    uint16_t base;          /* -> Portadresse */
    uint32_t in, out;       /* -> Zeichen in den Puffern */
};
#define NKL_LINE         1  /* baud, lcr, flow */
#define NKL_WIRES        2  /* wires */
#define NKL_CTS          1  /* RTS und CTS halten an, beide Richtungen */
#define NKL_XON          2  /* XOFF haelt das Senden an, XON gibt es frei;
                             * gelesen werden sie trotzdem */
#define NKL_DTR          1
#define NKL_RTS          2
#define NKL_BREAK        4

/* --- Ton -------------------------------------------------------------------
 * NK_CREATE(NKO_SOUND, NKSO_PCM) oeffnet einen Strom, so viele man will: der
 * Kernel mischt sie und rechnet die Abtastraten um. NK_E_NOTFOUND = keine Karte.
 * Nach NKS_FORMAT nimmt NK_WRITE die Werte, wartet, bis alle im Puffer sind, und
 * liefert ihre Zahl; an der Stelle NK_TRY nimmt es, was gleich passt. Zu hoeren ist
 * er, sobald der Puffer halb voll ist oder NKS_DRAIN kommt. Auf das Handle kann man
 * warten: gesetzt, solange ein Viertel des Puffers frei ist. Schliessen verwirft
 * den Rest. Ohne NKSC_PCM nennt NKS_FORMAT NK_E_NOTFOUND; INFO und MIXER gehen.
 *
 * NKSO_FM und NKSO_MIDI hat je nur einer (NK_E_BUSY). FM nimmt Registerpaare
 * (struct nk_fmreg), MIDI Bytes; Schliessen macht alles still.
 *
 * NKSO_REC nimmt auf, NKSO_MIDIIN empfaengt MIDI, auch je nur einer. Die Aufnahme
 * laeuft ab NKS_FORMAT, der Kernel rechnet um. NK_READ wartet auf die ersten Bytes und
 * liefert, was da ist (NK_TRY: wartet nie); auf das Handle kann man warten: gesetzt,
 * solange etwas da ist. Wer zu langsam liest, verliert das Neueste (NKS_LOST). Nach
 * NKS_STOP bleibt der Rest lesbar, dann kommt 0. NK_E_IO = die Karte liefert nichts.
 * NKSC_HALF: solange aufgenommen wird, ist nichts zu hoeren, Stroeme laufen stumm. */
#define NKSO_PCM         0
#define NKSO_FM          1  /* OPL2/OPL3 */
#define NKSO_MIDI        2  /* MPU-401 */
#define NKSO_REC         3
#define NKSO_MIDIIN      4
#define NKSO_SPEAKER     5  /* Lautsprecher des Rechners, hat nur einer: NKS_TONE */
#define NKS_INFO         0  /* struct nk_sndinfo * */
#define NKS_FORMAT       1  /* struct nk_sndfmt *; NK_E_BUSY: es spielt noch */
#define NKS_DRAIN        2  /* wartet, bis alles zu hoeren war */
#define NKS_STOP         3  /* verwirft, was noch nicht zu hoeren war */
#define NKS_LEFT         4  /* -> Byte, die noch nicht zu hoeren waren */
#define NKS_MIXER        5  /* NKSM_*, 0-100 oder -1 = nur fragen -> Stand;
                             * NK_E_NOTFOUND: hat die Karte nicht */
#define NKS_BEEP         6  /* Handle egal; Hz (0 = Pause), ms: Lautsprecher des
                             * Rechners, wartet */
#define NKS_LOST         7  /* -> Byte, die verloren gingen (NKSO_REC, NKSO_MIDIIN) */
#define NKS_TONE         8  /* NKSO_SPEAKER: Hz (0 = still), haelt an bis zum naechsten */
#define NKSM_MASTER      0
#define NKSM_WAVE        1
#define NKSM_FM          2
#define NKSM_CD          3
#define NKSM_LINE        4  /* bei der Aufnahme: wie laut */
#define NKSM_MIC         5
#define NKSM_SOURCE      6  /* was aufgenommen wird: 0 Mikrofon, 1 Line */
struct nk_sndfmt {
    uint32_t rate;          /* 4000 bis 192000 */
    uint8_t  channels;      /* 1, 2 */
    uint8_t  bits;          /* 8 (ohne Vorzeichen), 16 (mit) */
    uint16_t buffer;        /* ms, 0 = 500; unter 100 auch kurzer Vorlauf */
};
struct nk_sndinfo {
    char     name[48];
    uint32_t caps;          /* NKSC_* */
    uint32_t rate;          /* laeuft gerade so, 0 = steht */
    uint32_t streams;       /* offene Stroeme */
    uint32_t gaps;          /* wie oft einem Strom die Werte ausgingen */
};
#define NKSC_PCM         1
#define NKSC_OPL2        2
#define NKSC_OPL3        4
#define NKSC_MIDI        8
#define NKSC_REC         0x20
#define NKSC_MIDIIN      0x40
#define NKSC_HALF        0x100  /* aufnehmen oder spielen, nicht beides */
struct nk_fmreg {
    uint16_t reg;           /* OPL3 bis 1FFh */
    uint8_t  val, rsv;
};

/* --- Ton-CDs ----------------------------------------------------------------
 * NK_CD, ohne CD: NK_E_NOMEDIA, kein CD-Laufwerk: NK_E_DENIED. Stellen in Rahmen zu
 * 1/75 s, 0 = Anfang des ersten. Die CD spielt neben den Programmen und ueber ihr Ende
 * hinaus; der Kernel liest sie und mischt sie wie einen Strom (Regler NKSM_CD), oder
 * das Laufwerk spielt selbst, wenn es anders nicht geht. Zugleich spielt eine. */
#define NKCD_TOC         0  /* struct nk_cdtoc * */
#define NKCD_STATE       1  /* struct nk_cdstate * */
#define NKCD_PLAY        2  /* ab, bis (ausschliesslich); eine andere hoert auf */
#define NKCD_PAUSE       3
#define NKCD_RESUME      4
#define NKCD_STOP        5
#define NKCD_EJECT       6  /* NK_E_BUSY: Dateien offen. Auch fuer USB-Sticks: danach
                             * sind alle ihre Buchstaben frei */
#define NKCD_LOAD        7  /* Lade einziehen */
struct nk_cdtoc {
    uint8_t  first, last;   /* Spuren, 1 bis 99 */
    uint16_t rsv;
    uint32_t end;           /* Ende der letzten */
    uint32_t start[99];     /* ab first */
    uint8_t  data[100];     /* 1 = Daten statt Ton */
};
struct nk_cdstate {
    uint32_t state;         /* NKCD_IDLE ... */
    uint32_t flags;         /* NKCD_DIGITAL */
    uint32_t track, pos;    /* was zu hoeren ist */
    uint32_t rel;           /* Rahmen in der Spur */
};
#define NKCD_IDLE        0
#define NKCD_PLAYING     1
#define NKCD_PAUSED      2
#define NKCD_DONE        3  /* bis zum Ende gespielt */
#define NKCD_FAILED      4
#define NKCD_DIGITAL     1  /* der Kernel spielt, nicht das Laufwerk */

/* --- Geraete ----------------------------------------------------------------
 * NK_DEV_NEXT: das Geraet mit der naechsten Nummer nach der angegebenen, 0 = das
 * erste; NK_E_NOTFOUND = keins mehr. Nummern steigen und werden nicht
 * wiederverwendet; was an USB steckt, kommt und geht. driver = "" heisst: niemand
 * bedient es. Die Angaben sind nur zur Auskunft, Zugriff gibt keine davon. */
#define NK_DEVNAME       64
struct nk_devinfo {
    uint32_t id, parent;    /* parent: daran haengt es, 0 = am Rechner */
    uint8_t  bus, cls;      /* NKDB_*, NKDC_* */
    uint8_t  irq;           /* 0 = keiner */
    uint8_t  dma;           /* ISA-Kanal, FFh = keiner */
    uint16_t loc;           /* PCI: Bus << 8 | Geraet << 3 | Funktion; USB: Anschluss
                             * ab 1 << 8 | Tempo (0 full, 1 low, 2 high, 3 super) */
    uint16_t vendor, device;    /* PCI, USB; NKDC_FIRMWARE: device = Modellbyte */
    uint8_t  ports;         /* Bit n: res[n] sind Ports, sonst Speicher */
    uint8_t  rsv;
    uint8_t  type[4];       /* PCI, USB: Klasse, Unterklasse, Schnittstelle, Revision;
                             * Laufwerke: 0 Platte, 1 Diskette, 2 CD;
                             * Prozessor: 1 = mit FPU, 2 = dazu SSE, der
                             * Kernel sichert XMM je Thread */
    uint32_t res[6];        /* Adressen, 0 = unbenutzt; Speicher nur unter 4 GB */
    uint32_t len0;          /* Laenge von res[0], 0 = unbekannt */
    uint32_t volumes;       /* NKDC_DRIVE: Laufwerke darauf, Bit 0 = A: */
    char driver[16];        /* des Kernels */
    char unit[12];          /* Laufwerke: wie nk_diskinfo.name; BIOS: Datum */
    char name[NK_DEVNAME];  /* wie es sich selbst nennt, UTF-8, oder "" */
};
#define NKDV_CPU         1  /* diese Nummern sind fest */
#define NKDV_BIOS        2
#define NKDV_VBIOS       3
#define NKDV_FIRST       4
#define NKDB_NONE        0
#define NKDB_ISA         1  /* auch, was fest auf dem Board sitzt */
#define NKDB_PCI         2
#define NKDB_USB         3
#define NKDC_OTHER       0
#define NKDC_DISK        1  /* Controller; NKDC_DRIVE: was daran haengt */
#define NKDC_NET         2
#define NKDC_DISPLAY     3
#define NKDC_SOUND       4
#define NKDC_KEYBOARD    5
#define NKDC_MOUSE       6
#define NKDC_SERIAL      7
#define NKDC_PARALLEL    8
#define NKDC_USB         9  /* Controller */
#define NKDC_BRIDGE     10
#define NKDC_DRIVE      11
#define NKDC_FLOPPY     12  /* Controller */
#define NKDC_CPU        13
#define NKDC_FIRMWARE   14
#define NKDC_HUB        15

/* --- Anzeige ---------------------------------------------------------------
 * NK_CREATE(NKO_DISPLAY) gibt die Grafikkarte einem Programm, dem
 * Anzeigedienst: NK_E_NOTFOUND = keine da, NK_E_BUSY = schon vergeben. Seine
 * Sitzung zeigt ab dann sein Bild statt ihres Texts. Den Grafikmodus stellt es
 * selbst ein, ueber die Register, die es sich einblendet; Ports gibt es nicht.
 *
 * NK_READ liefert ganze struct nk_input, so viele da sind (0 = keine), NK_WAIT
 * wartet darauf. Erst nach NKIN_SHOW darf es die Karte anfassen. NKIN_HIDE:
 * eine andere Sitzung will nach vorn; es wartet, bis die Karte fertig ist, und
 * antwortet mit NKDI_HIDDEN (nach 1 s geht es ohne). Der Kernel schreibt deren
 * Text in das Bild, das NKDI_MODE genannt hat; nach dem naechsten NKIN_SHOW ist
 * alles neu zu zeichnen. */
#define NKDI_INFO        0  /* struct nk_display * fuellen */
#define NKDI_MAP         1  /* BAR | NKDI_WC, ab, Laenge (ganze Seiten)  Adresse;
                             * bleibt bis zum Ende des Programms */
#define NKDI_MODE        2  /* struct nk_display *: Grafik steht, es gelten
                             * image und keep */
#define NKDI_TEXT        3  /* Karte ist zurueckgestellt: der Kernel macht den
                             * Textmodus fertig. Danach nur noch schliessen */
#define NKDI_HIDDEN      4
#define NKDI_PORTS       5  /* 1: das Programm darf IN und OUT auf 3C0h-3DFh (VGA)
                             * und xxE8h-xxEBh ab 42E8h (2D-Einheit der S3),
                             * dazu auf 16 Ports ab der ersten Port-BAR der Karte;
                             * fuer Karten, die ihre Register nicht im Speicher
                             * zeigen. 0: nicht mehr; NKDI_TEXT und das
                             * Schliessen nehmen es auch zurueck */
#define NKDI_WC          0x100  /* Bildspeicher: Schreiben darf warten */
#define NKDI_IMAGE       7      /* statt einer BAR: das Bild aus image */
struct nk_image {               /* lineares Bild */
    uint32_t bar, off;          /* wo; bar 7: hat die Firmware eingerichtet */
    uint32_t width, height, pitch;      /* pitch in Byte */
    uint8_t  bits;              /* 16 (5:6:5) oder 32 */
    uint8_t  red, green, blue;  /* bei 32: Lage der je 8 Bit */
};
struct nk_display {
    uint16_t vendor, device;    /* PCI, 0 = keine PCI-Karte */
    uint8_t  rev, flags;        /* NKDF_G* */
    uint16_t rsv;
    uint32_t option;            /* PCI-Register 40h */
    struct {
        uint32_t base, size;    /* size 0: keine; dabei base = Ports */
    } bar[6];
    struct nk_image image;
    uint8_t  keep[64];          /* was der Treiber fuer NKDI_TEXT braucht: ueber-
                                 * lebt ihn, wenn er vorher abstuerzt */
};
#define NKDF_GRAPHICS    1      /* image gilt, die Karte steht schon so */
#define NKDF_FIRMWARE    2      /* ... und bleibt so: kein Textmodus (UEFI) */

struct nk_input {
    uint8_t  type;              /* NKIN_* */
    uint8_t  mods;              /* NKM_* */
    union {
        struct {
            uint16_t key;       /* wie NK_READ der Konsole, 0 = nichts davon;
                                 * NKK_BREAK bei Strg+C */
            uint8_t  code;      /* Satz 1, Bit 7: mit E0h davor */
            uint8_t  up;        /* losgelassen */
        } k;
        struct {
            uint8_t  buttons;   /* 1 links, 2 rechts, 4 Mitte */
            int8_t   wheel;     /* + = vom Benutzer weg */
            int16_t  x, y;      /* MOVE: Schritte, y nach unten; AT: 0-7FFFh */
        } m;
    };
};
#define NKIN_SHOW        1
#define NKIN_HIDE        2
#define NKIN_KEY         3
#define NKIN_MOVE        4
#define NKIN_AT          5
#define NKK_BREAK        0x1FF

/* Konsole im Fenster: 80 x 25 Zellen, die nie auf den Bildschirm kommen.
 * c = NK_CREATE(NKO_CONSOLE, NKC_VIEW) bekommen die Programme wie jede andere
 * (std, con mit NKB_CONSOLE); v = NK_CREATE(NKO_VIEW, c) ist ihr Bildschirm und
 * ihre Tastatur. NK_READ(v) wartet nicht und liefert, was sich seit dem letzten
 * Mal geaendert hat: struct nk_view und dahinter je gesetztem Bit in rows eine
 * Zeile; der Puffer muss NK_VIEWMAX fassen. NK_WAIT(v): bis sich etwas aendert.
 * NK_WRITE(v): Tasten, uint16_t wie NK_READ einer Konsole, dazu NKK_BREAK fuer
 * Strg+C; ist der Vorrat voll, sind es weniger Byte als verlangt. Mit dem
 * letzten Handle auf v enden alle Programme darin. */
struct nk_view {
    uint32_t rows;              /* Bit 0 = oben */
    uint8_t  row, col;
    uint8_t  flags;             /* NKC_HIDDEN, NKC_ENDED */
    uint8_t  rsv;
    char title[NK_TITLE];
};
#define NKC_ENDED        8      /* der letzte Prozess darin ist beendet */
#define NK_VIEWMAX       (sizeof(struct nk_view) + 80 * 25 * 2)

/* --- Netz ---------------------------------------------------------------
 * Adressen haben immer 16 Byte, IPv4 als ::ffff:a.b.c.d (RFC 4291), Ports
 * stehen in der Bytefolge des Rechners. Bisher nur IPv4. Ohne Netzkarte
 * liefert alles NK_E_NONET.
 *
 * Ein Socket ist ein Handle wie jedes andere: NK_READ, NK_WRITE und NK_CLOSE
 * gehen (UDP und PING nach NKN_CONNECT), NK_WAIT wartet, bis Lesen nicht mehr
 * warten wuerde. Daten von TCP sind ein Strom; 0 = die Gegenseite sendet nichts
 * mehr. UDP und PING liefern je Aufruf ein Datagramm, was nicht in den Puffer
 * passt, geht verloren. Schreiben auf TCP wartet, bis alles untergebracht ist. */
#define NKN_TCP          1
#define NKN_UDP          2
#define NKN_PING         3  /* ICMP-Echo: port ist die laufende Nummer */
struct nk_addr {
    uint8_t  ip[16];
    uint16_t port;
    uint8_t  ttl;           /* Senden: 0 = Vorgabe; Empfang: wie angekommen */
    uint8_t  ifc;           /* Karte + 1, 0 = nach der Adresse */
    uint8_t  type, code;    /* PING, Empfang: 0 = Antwort, sonst die ICMP-
                             * Meldung (3 unerreichbar, 11 TTL abgelaufen) */
    uint16_t rsv;
};
#define NK_NOWAIT        0  /* Frist: nichts da = NK_E_TIMEOUT */
/* NK_SOCKCTL */
#define NKN_BIND         0  /* eigener Port, 0 = irgendeiner; ifc: nur diese
                             * Karte, auch solange sie keine Adresse hat */
#define NKN_CONNECT      1  /* Gegenseite; TCP wartet hoechstens Wert ms */
#define NKN_SHUTDOWN     2  /* nichts mehr senden */
#define NKN_LOCAL        3  /* -> eigene Adresse */
#define NKN_PEER         4  /* -> Gegenseite */
#define NKN_STATE        5  /* Ergebnis: NKN_CAN_* */
#define NKN_LISTEN       6  /* Wert Anrufe duerfen warten (1-8), nach NKN_BIND.
                             * NK_WAIT und NKN_CAN_READ: einer ist da */
#define NKN_ACCEPT       7  /* Wert ms warten; Ergebnis: Handle der Verbindung */
#define NKN_CAN_READ     1
#define NKN_CAN_WRITE    2
#define NKN_CAN_ERR      4  /* abgebrochen */

/* Einstellungen einer Karte. Der Kernel benutzt ip, plen und gw, den Rest
 * bewahrt er fuer die Programme auf. ip 0 = keine Adresse. */
struct nk_netcfg {
    uint8_t  ip[16], gw[16], dns[2][16], dhcp[16];
    uint8_t  plen;          /* Praefixlaenge, IPv4: 96 + n */
    uint8_t  kind;          /* NKN_FIXED, NKN_DHCP */
    uint16_t rsv;
    uint32_t lease;         /* Sekunden; NK_NETINFO: was noch uebrig ist */
    char     domain[64];
};
#define NKN_FIXED        1
#define NKN_DHCP         2
struct nk_netif {
    char     name[16];
    uint8_t  mac[6];
    uint16_t mtu;
    uint32_t irq, io;       /* 0 = keiner */
    uint32_t mbit;
    uint32_t flags;         /* NKNF_* */
    uint32_t rx_ok, tx_ok, rx_err, tx_err, rx_drop;
    struct nk_netcfg cfg;
};
#define NKNF_LINK        1  /* Kabel steckt */
#define NKNF_FULL        2  /* Vollduplex */

/* --- Laufwerke, die ein Programm bedient --------------------------------
 * NK_FS_ATTACH meldet ein Laufwerk an, dessen Inhalt das Programm kennt, etwa
 * eine Freigabe im Netz. Es lebt, solange es das Handle gibt. Danach holt das
 * Programm mit NK_FS_GET Auftraege, einen nach dem anderen, und beantwortet
 * jeden mit NK_FS_PUT: status, dazu die Felder rechts. Auf das Handle kann man
 * warten: gesetzt, solange ein Auftrag daliegt. Der Kernel merkt sich Gelesenes
 * und Geschriebenes im Cache; geoeffnet wird immer mit einer Frage an das
 * Programm, geschlossen erst, wenn alles geschrieben ist.
 *
 * Pfade beginnen mit \, UTF-8, stehen im Puffer, der zweite direkt hinter dem
 * ersten. Dauert eine Antwort ueber 30 s, gibt der Kernel auf: NK_FS_PUT
 * liefert dann NK_E_NOTFOUND, was der Auftrag geoeffnet hat, schliesst das
 * Programm selbst. Auf sein eigenes Laufwerk darf es nicht zugreifen.
 *
 * NKFS_LPT + n statt des Buchstabens (auch bei NK_FS_CTL): der Drucker LPTn+1.
 * Er geht einem Anschluss dieses Namens vor. Es kommen nur NKFS_WRITE (file =
 * Nummer des Auftrags; len darf kleiner sein, auch 0), NKFS_CLOSE und NKFS_QUIT. */
#define NKFS_LPT     0x100
struct nk_fsreg {
    char     fs[8];         /* wie nk_volinfo.fs */
    char     label[12];     /* CP437 */
    char     source[128];   /* woher, UTF-8, "\\\\RECHNER\\FREIGABE" */
    uint32_t max;           /* Daten je Auftrag, Vielfaches von 4096, bis 64 KB;
                             * so gross ist der Puffer, mindestens 4096 */
};
struct nk_fsreq {
    uint32_t seq;           /* unveraendert zurueck */
    uint32_t op;            /* NKFS_* */
    int32_t  status;        /* Antwort: 0 oder NK_E_* */
    uint32_t file;          /* vergibt das Programm, nie 0 */
    uint32_t flags;
    uint32_t len;           /* Daten im Puffer; READ, READDIR: hoechstens */
    uint32_t pos_lo, pos_hi;
    uint32_t size_lo, size_hi;
    uint32_t attr;          /* NKA_* */
    uint32_t mtime;         /* wie nk_fileinfo */
    uint32_t tag;           /* andere Zahl = Inhalt kann anders sein */
    uint32_t path_len, path2_len;
};
/* "Angaben" sind size, attr, mtime und tag */
#define NKFS_QUIT        0  /* Ende erbeten; keine Antwort */
#define NKFS_LOOKUP      1  /* Pfad                           Angaben */
#define NKFS_OPEN        2  /* Pfad, NKFO_*                   file, Angaben */
#define NKFS_CREATE      3  /* Pfad, attr; mit NKA_DIR ein Verzeichnis: file 0;
                             * gibt es sie doch: NK_E_EXISTS  file */
#define NKFS_READ        4  /* file, pos, len                 len, Daten */
#define NKFS_WRITE       5  /* file, pos, len, Daten          len */
#define NKFS_CLOSE       6  /* file              Angaben, wenn flags NKFO_INFO */
#define NKFS_READDIR     7  /* Pfad, ab Eintrag pos_lo        len, struct
                             * nk_fsent hintereinander; 0 = keine mehr */
#define NKFS_REMOVE      8  /* Pfad, attr: NKA_DIR oder nicht */
#define NKFS_RENAME      9  /* zwei Pfade, NKFO_REPLACE */
#define NKFS_RESIZE     10  /* file, size */
#define NKFS_SETINFO    11  /* Pfad, NKI_ATTR | NKI_TIME, Werte    wie CLOSE */
#define NKFS_SPACE      12  /*                      pos frei, size gesamt, Byte */
#define NKFS_SYNC       13  /* file: Angenommenes schreiben, Fehler von vorhin
                             * melden; nur nach einem NKFO_LAZY */
#define NKFO_WRITE       1
#define NKFO_NOWRITERS   2  /* andere duerfen nur lesen */
#define NKFO_REPLACE     4
#define NKFO_INFO      0x100
#define NKFO_LAZY      0x200  /* Antwort auf WRITE: erst angenommen. Geschrieben
                               * ist es nach SYNC, CLOSE und vor allem anderen */
struct nk_fsent {
    uint32_t next;          /* Byte bis zum naechsten, Vielfaches von 4 */
    uint32_t size_lo, size_hi;
    uint32_t attr, mtime;
    uint32_t name_len;      /* bis 767 */
    char     name[];
};
/* NK_FS_CTL; NK_E_NOTFOUND: kein solches Laufwerk */
#define NKFC_INFO        0  /* struct nk_fsreg fuellen */
#define NKFC_STOP        1  /* alles schreiben, dann NKFS_QUIT; NK_E_BUSY: es
                             * ist noch etwas offen */

#define NK_E_NOCALL     (-1)    /* Nummer nicht belegt */
#define NK_E_ARG        (-2)
#define NK_E_PTR        (-3)    /* Zeiger zeigt nicht auf eigenen Speicher */
#define NK_E_HANDLE     (-4)    /* kein oder falsches Handle */
#define NK_E_NOMEM      (-5)
#define NK_E_TIMEOUT    (-6)
#define NK_E_NOTFOUND   (-7)
#define NK_E_FORMAT     (-8)    /* kein ausfuehrbares Programm */
#define NK_E_DENIED     (-9)
#define NK_E_INTR       (-10)
#define NK_E_IO         (-11)   /* Datentraeger nicht lesbar oder defekt */
#define NK_E_EXISTS     (-12)
#define NK_E_FULL       (-13)   /* Datentraeger oder Verzeichnis voll */
#define NK_E_BUSY       (-14)   /* offen, oder das Programm laeuft */
#define NK_E_NOTEMPTY   (-15)
#define NK_E_VOLUME     (-16)   /* geht nur innerhalb eines Laufwerks */
#define NK_E_PIPE       (-17)   /* niemand liest mehr */
#define NK_E_NOMEDIA    (-18)   /* kein Datentraeger im Laufwerk */
#define NK_E_NONET      (-19)   /* keine Karte, keine Adresse oder kein Weg */
#define NK_E_RESET      (-20)   /* Verbindung abgelehnt oder abgebrochen */

#endif

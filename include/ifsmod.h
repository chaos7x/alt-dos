/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - gemeinsame Definitionen fuer Dateisysteme
 *
 * Wird vom Kernel (kernel/ifs.h) und von nachladbaren Dateisystemen
 * (IFS=, z. B. ISO9660.IFS) benutzt. Ein IFS-Modul ist eine FX-Datei mit
 * Treiber-Flag und Treiberkopf "DRV1" wie ein Geraetetreiber. Initialisiert
 * wird es mit struct drv_req (DRV_INIT, Rueckgabe units = Medienklassen,
 * IFS_CLASS_*), danach ruft der Kernel es mit struct ifs_req auf. Bloecke
 * liest es ueber DevHlp DH_BLKREAD in den DMA-Puffer (buf_sel aus INIT).
 * Seit 6.6 (HPFS, docs/HPFS-NTFS.md) duerfen Module auch schreiben und
 * Plattenpartitionen bedienen (IFS_CLASS_DISK): der Kernel fragt sie mit
 * IFSM_PROBE nach Partitionen, die kein FAT sind, und ruft danach alle
 * Funktionen von struct ifs_driver ueber ifs_req auf (IFSM_CREATE ff.).
 * Bloecke schreibt ein Modul ueber DH_BLKWRITE aus dem DMA-Puffer.
 * Zustand haelt ein Modul je (dev, start) - Laufwerksbuchstaben koennen
 * beim Start wandern (vol_move).
 */
#ifndef IFSMOD_H
#define IFSMOD_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define IFS_PATHLEN 261             /* kanonischer Pfad intern (260 + 0)  */
#define IFS_NAMELEN 256             /* Name in Verzeichniseintraegen      */

#define ATTR_RO     0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_DIR    0x10
#define ATTR_LINK   0x40                /* nur READDIR (6.8): symbolischer Link.
                                           Zeigt er auf ein Verzeichnis, ohne
                                           ATTR_DIR und mit Groesse 0: wer
                                           Baeume durchlaeuft, bleibt draussen */

struct ifs_file {
    unsigned char  drive;
    unsigned char  attr;
    unsigned long  first;               /* treiberspezifisch (FAT: Cluster) */
    unsigned long  size;
    unsigned long  cache_clus;          /* zuletzt gelesene Stelle, damit   */
    unsigned long  cache_pos;           /* fortlaufendes Lesen schnell ist  */
    unsigned long  dir_clus;            /* Verzeichniseintrag (FAT)         */
    unsigned       dir_idx;
    unsigned char  flags;               /* IFS_F_*                          */
    unsigned long  fsdata;              /* frei fuer das Dateisystem (ISO: Extent) */
};
#define IFS_F_WRITE  0x01               /* zum Schreiben geoeffnet          */
#define IFS_F_DIRTY  0x02               /* Eintrag beim Schliessen schreiben */
#define IFS_F_TIME   0x04               /* beim Schliessen Datum/Uhrzeit aus
                                           fsdata (Datum << 16 | Uhrzeit) */
#define IFS_F_ATTR   0x08               /* beim Schliessen Attribut aus attr */

/* Fehler der schreibenden Funktionen (negativ) */
#define IFS_ERR      (-1)               /* nicht gefunden, E/A-Fehler       */
#define IFS_WP       (-2)               /* schreibgeschuetzt                */
#define IFS_FULL     (-3)               /* Datentraeger/Verzeichnis voll    */
#define IFS_EXIST    (-4)               /* Ziel gibt es schon               */
#define IFS_DENIED   (-5)               /* Schreibschutzattribut, nicht leer */
#define IFS_LOCKED   (-6)               /* Bereich gesperrt (Netz)          */
#define IFS_INUSE    (-7)               /* Freigabekonflikt (Netz)          */

struct ifs_dirent {
    char           name[IFS_NAMELEN];   /* langer Name oder "NAME.EXT"      */
    unsigned char  attr;
    unsigned long  size;
    unsigned short date, time;          /* FAT-Format                       */
    /* bis hier wie struct fapi_dirent (geht so an die Programme) */
    char           sname[13];           /* 8.3-Name, "" = name ist schon 8.3 */
};

/* ---- Aufrufe an ein IFS-Modul ------------------------------------------ */
#define IFS_CLASS_CD    0x01        /* Geraete mit 2048-Byte-Bloecken      */
#define IFS_CLASS_DISK  0x02        /* Partitionen auf 512er-Geraeten (PROBE) */

#define IFSM_MOUNT      0x10        /* Datentraeger pruefen (bei jedem Zugriff);
                                       n = 1: alles neu einlesen (6.6)     */
#define IFSM_OPEN       0x11        /* path -> f                           */
#define IFSM_READ       0x12        /* f, pos, sel:off, len -> result      */
#define IFSM_READDIR    0x13        /* path, n -> de                       */
#define IFSM_ISDIR      0x14        /* path -> status 0 = Verzeichnis      */
#define IFSM_LABEL      0x15        /* -> de.name = Bezeichnung (11 Zeichen) */
#define IFSM_NAMEPATH   0x16        /* path (gross) -> path in Schreibung des
                                       Datentraegers; n = 1: 8.3-Namen    */
/* ab 6.6: Partitionen und Schreiben. Bei Fehler status != 0 und result =
   IFS_* (negativ); der Kernel setzt result vorher auf die Antwort fuer
   "kennt das Modul nicht" (nur lesbare Module wie ISO9660.IFS). */
#define IFSM_PROBE      0x17        /* dev, start, psize, n = Partitionstyp
                                       -> status 0: gehoert mir; result
                                       Bit 0: nicht sauber abgemeldet    */
#define IFSM_CREATE     0x18        /* path -> f (neu, leer, zum Schreiben);
                                       CREATE/MKDIR/MOVE: de.name = letzter
                                       Teil des (Ziel-)Pfads in Original-
                                       schreibung ("" = unbekannt)        */
#define IFSM_WRITE      0x19        /* f, pos, sel:off, len -> result Bytes */
#define IFSM_CLOSE      0x1A        /* f (IFS_F_DIRTY/TIME/ATTR auswerten)  */
#define IFSM_REMOVE     0x1B        /* path                                */
#define IFSM_MKDIR      0x1C        /* path                                */
#define IFSM_RMDIR      0x1D        /* path                                */
#define IFSM_MOVE       0x1E        /* path -> path2 (selbes Laufwerk)     */
#define IFSM_SPACE      0x1F        /* -> pos = freie Bytes (bei 4 GB gekappt),
                                       f.size = freie KB                   */
#define IFSM_SETINFO    0x20        /* path, n = Maske (1 Attribut, 2 Zeit),
                                       f.attr, de.date, de.time            */
#define IFSM_TRUNCATE   0x21        /* f, pos = neue Groesse (kuerzer)     */
#define IFSM_BMAP       0x22        /* f, sel:off, n = max -> result Anzahl
                                       (je 8 Byte: Stelle in der Datei,
                                       Sektor auf dem Geraet, in 512-Byte-
                                       Einheiten; wie ifs_bmap in fat.c)  */
#define IFSM_STATE      0x23        /* n = 1: Datentraeger "in Benutzung"
                                       markieren, 0: sauber abmelden      */
#define IFSM_PREALLOC   0x24        /* f (leer), pos = kuenftige Groesse:
                                       Platz dafuer moeglichst am Stueck
                                       vorbereiten (18.12.2026). Nur ein
                                       Hinweis: die Groesse bleibt, der
                                       Kernel schreibt danach Nullen bis
                                       pos (DosNewSize); belegt das Modul
                                       schon, gehoert es zur Datei.
                                       Unbekannt -> Fehler, wird ignoriert */
#define IFSM_LINK       0x25        /* n = IFSL_* (6.8, ext2/ext3)         */
#define IFSL_HARD       1           /* path = neuer Name (de.name wie bei
                                       CREATE), path2 = vorhandene Datei   */
#define IFSL_SYM        2           /* path = neuer Name, path2 = Text des
                                       Links ("..\\X", "\\X" = ab Stamm)   */
#define IFSL_READ       3           /* path -> path2 = Text des Links      */
#define IFSL_CAPS       4           /* -> result: 1 harte, 2 symbolische
                                       Links lassen sich anlegen           */

struct ifs_req {
    unsigned char  cmd;             /* IFSM_*                              */
    unsigned char  rsv;
    unsigned short status;          /* 0 = ok                              */
    unsigned short dev;             /* Blockgeraet fuer DH_BLKREAD         */
    unsigned short sel, off, len;   /* READ: Ziel                          */
    unsigned long  pos;             /* READ: Position in der Datei         */
    unsigned short n;               /* READDIR: Nummer des Eintrags;
                                       READ (6.10): so viele Sektoren ab pos
                                       darf es am Stueck holen, auch ueber len
                                       hinaus (wird der Reihe nach gelesen),
                                       0 = nur len. Ein Hinweis            */
    unsigned short result;          /* READ: gelesene Bytes                */
    struct ifs_file   f;
    struct ifs_dirent de;
    char           path[IFS_PATHLEN];   /* kanonisch, "\\DIR\\DATEI"       */
    /* ab 6.6 */
    unsigned long  start;           /* erster Sektor der Partition (0: CD) */
    unsigned long  psize;           /* PROBE: Sektoren der Partition       */
    char           path2[IFS_PATHLEN];  /* MOVE: Ziel, LINK: siehe dort    */
    unsigned long  ftime;           /* schreibende Auftraege: jetzt, FAT-
                                       Datum << 16 | Uhrzeit             */
};

#pragma pack(pop)

#endif

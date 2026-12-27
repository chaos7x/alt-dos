/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Uebergabeblock Startlader -> Kernel (docs/KERNEL7-START.md)
 *
 * BIOS-Lader (loader.asm) und UEFI-Lader (efi/) fuellen denselben Block. Regeln wie docs/DDI.md: nichts aendert seine Bedeutung, Neues nur
 * hinten im Kopf (hdr_size waechst, Unterversion + 1). Der Kernel prueft
 * Kennung, Hauptversion, Groesse und Pruefsumme, bevor er etwas liest. Der
 * UEFI-Lader liegt getrennt vom Kernel und kann aelter sein: Felder hinter
 * BOOT_HDR_MIN nur lesen, wenn BI_HAS sie bestaetigt. Bis dorthin bleibt
 * der Kopf auch in einer neuen Hauptversion gleich.
 * Alle Adressen sind physisch, der ganze Block liegt unter 4 MB.
 *
 * loader.asm benutzt dieselben Lagen als BI_*-Konstanten; die Pruefungen
 * unten halten die C-Seite daran fest.
 */
#ifndef BOOTINFO_H
#define BOOTINFO_H

#include <stdint.h>

#define BOOT_MAGIC   0x42375441UL       /* "AT7B", auch in EAX beim Einsprung */
#define BOOT_VERSION 0x0104             /* Haupt << 8 | Neben */

#define BOOT_F_BIOS  1                  /* ueber das BIOS gestartet */
#define BOOT_F_UEFI  2
#define BOOT_F_CD    4                  /* von einer CD; ab 1.4, boot_serial = iso_serial */

/* Speicherkarte: Aufbau und Arten wie INT 15h E820h */
#define MEM_RAM      1
#define MEM_RESERVED 2
#define MEM_ACPI     3                  /* ACPI-Tabellen */
#define MEM_NVS      4

struct boot_mem {
    uint32_t base_lo, base_hi;
    uint32_t len_lo, len_hi;
    uint32_t type;
};

#define VID_NONE     0
#define VID_TEXT     1                  /* Zeichen + Attribut, CP437 */
#define VID_LINEAR   2                  /* linearer Bildspeicher (GOP, VBE) */

struct boot_geo {                       /* INT 13h/08h; spt 0 = keine Platte */
    uint16_t cyls;
    uint8_t last_head, spt;
};

struct bootinfo {
    uint32_t magic;                     /*  0 */
    uint16_t version;                   /*  4 */
    uint16_t hdr_size;                  /*  6 Groesse dieses Kopfes */
    uint32_t total_size;                /*  8 Kopf samt Karte und Befehlszeile */
    uint32_t checksum;                  /* 12 Summe aller 32-Bit-Worte = 0 */
    uint32_t flags;                     /* 16 BOOT_F_* */
    uint32_t boot_drive;                /* 20 BIOS-Laufwerk */
    uint32_t kernel_lo, kernel_hi;      /* 24 belegt vom Kernel [lo, hi) */
    uint32_t mem_off;                   /* 32 Speicherkarte, ab Blockanfang */
    uint16_t mem_count, mem_entsize;    /* 36 */
    uint32_t cmd_off;                   /* 40 Befehlszeile (0-Ende), 0 = keine */
    uint32_t vid_addr_lo, vid_addr_hi;  /* 44 Bildspeicher */
    uint16_t vid_type, vid_bpp;         /* 52 VID_*, Bit je Punkt bzw. Zelle */
    uint16_t vid_width, vid_height;     /* 56 Punkte bzw. Spalten/Zeilen */
    uint32_t vid_pitch;                 /* 60 Byte je Zeile */
    /* ab 1.1 */
    uint32_t acpi_rsdp;                 /* 64 0 = unbekannt */
    uint32_t font_off;                  /* 68 Zeichensatz CP437 fuer VID_LINEAR,
                                         *    256 Zeichen, 8 Punkte breit */
    uint8_t vid_red, vid_green, vid_blue;       /* 72 Lage der je 8 Bit */
    uint8_t font_h;                     /* 75 Zeilen je Zeichen */
    /* ab 1.2 */
    uint32_t boot_serial;               /* 76 Seriennummer des Startlaufwerks
                                         *    aus dem Bootsektor, 0 = keine */
    /* ab 1.3 */
    struct boot_geo bios[4];            /* 80 Platten 80h bis 83h */
};

_Static_assert(sizeof(struct boot_mem) == 20, "boot_mem");
_Static_assert(__builtin_offsetof(struct bootinfo, kernel_lo) == 24, "kernel_lo");
_Static_assert(__builtin_offsetof(struct bootinfo, mem_off) == 32, "mem_off");
_Static_assert(__builtin_offsetof(struct bootinfo, vid_addr_lo) == 44, "vid_addr");
_Static_assert(__builtin_offsetof(struct bootinfo, acpi_rsdp) == 64, "acpi_rsdp");
_Static_assert(sizeof(struct bootinfo) == 96, "bootinfo");

#define BOOT_HDR_MIN 64
#define BI_HAS(bi, feld) ((bi)->hdr_size >= \
    __builtin_offsetof(struct bootinfo, feld) + sizeof (bi)->feld)

/* Kopf von ATDOS.SYS ab Byte 4 (loader.asm): der UEFI-Lader liest dieselbe
 * Datei und findet hier den Kernel und die Befehlszeile. */
#define SYS_MAGIC    0x4C375441UL       /* "AT7L" */
struct sys_head {
    uint32_t magic;
    uint32_t elf_off, elf_size;         /* ab Dateianfang */
    uint32_t cmd_off;
};

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Uebergabeblock Startlader -> Kernel (docs/KERNEL7-START.md)
 *
 * BIOS-Lader (loader.asm) und spaeter der UEFI-Lader fuellen denselben
 * Block. Regeln wie docs/DDI.md: nichts aendert seine Bedeutung, Neues nur
 * hinten im Kopf (hdr_size waechst, Unterversion + 1). Der Kernel prueft
 * Kennung, Hauptversion, Groesse und Pruefsumme, bevor er etwas liest.
 * Alle Adressen sind physisch, der ganze Block liegt unter 4 MB.
 *
 * loader.asm benutzt dieselben Lagen als BI_*-Konstanten; die Pruefungen
 * unten halten die C-Seite daran fest.
 */
#ifndef BOOTINFO_H
#define BOOTINFO_H

#include <stdint.h>

#define BOOT_MAGIC   0x42375441UL       /* "AT7B", auch in EAX beim Einsprung */
#define BOOT_VERSION 0x0100             /* Haupt << 8 | Neben */

#define BOOT_F_BIOS  1                  /* ueber das BIOS gestartet */
#define BOOT_F_UEFI  2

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
};

_Static_assert(sizeof(struct boot_mem) == 20, "boot_mem");
_Static_assert(__builtin_offsetof(struct bootinfo, kernel_lo) == 24, "kernel_lo");
_Static_assert(__builtin_offsetof(struct bootinfo, mem_off) == 32, "mem_off");
_Static_assert(__builtin_offsetof(struct bootinfo, vid_addr_lo) == 44, "vid_addr");
_Static_assert(sizeof(struct bootinfo) == 64, "bootinfo");

#endif

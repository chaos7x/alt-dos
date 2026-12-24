/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GUID-Partitionstabelle (GPT) auf der Platte, nach der UEFI-Spezifikation
 * 2.10, Kapitel 5. Gemeinsam fuer Kernel (kernel/gpt.c) und Programme
 * (apps/gptlib.c); nur Offsets und Konstanten, damit 7.x sie uebernehmen
 * kann (UEFI-Start, docs/KERNEL-7X.md).
 *
 * Sektor 0 ist ein Schutz-MBR mit einem Eintrag EEh, Sektor 1 der Kopf,
 * ab Sektor 2 stehen die Eintraege (128 zu 128 Byte = 32 Sektoren). Am
 * Plattenende liegt dasselbe noch einmal: erst die Eintraege, im letzten
 * Sektor der Kopf. Kopf und Eintraege haben je eine CRC-32.
 *
 * Sektornummern sind auf der Platte 64 Bit; AT-DOS 6.x rechnet mit 32 Bit
 * (2 TB) und laesst aus, was dahinter liegt.
 */
#ifndef GPT_H
#define GPT_H

#define GPT_PROT    0xEE                /* Typ im Schutz-MBR             */

/* Kopf */
#define GH_SIG      0                   /* "EFI PART"                    */
#define GH_REV      8                   /* 00010000h                     */
#define GH_SIZE     12                  /* Laenge des Kopfs, 92          */
#define GH_CRC      16                  /* CRC-32 des Kopfs (Feld = 0)   */
#define GH_MY       24                  /* eigener Sektor                */
#define GH_ALT      32                  /* Sektor des anderen Kopfs      */
#define GH_FIRST    40                  /* erster nutzbarer Sektor       */
#define GH_LAST     48                  /* letzter nutzbarer Sektor      */
#define GH_GUID     56                  /* Kennung der Platte            */
#define GH_ENT      72                  /* erster Sektor der Eintraege   */
#define GH_NUM      80                  /* Zahl der Eintraege            */
#define GH_ESIZE    84                  /* Bytes je Eintrag              */
#define GH_ECRC     88                  /* CRC-32 aller Eintraege        */

/* Eintrag; leer = Typ nur Nullen */
#define GE_TYPE     0                   /* Kennung der Art               */
#define GE_GUID     16                  /* Kennung der Partition         */
#define GE_START    32                  /* erster Sektor                 */
#define GE_END      40                  /* letzter Sektor (einschl.)     */
#define GE_ATTR     48
#define GA_BOOT     0x04                /* "Legacy BIOS Bootable": davon
                                           startet ein BIOS (boot/gptmbr.asm) */
#define GE_NAME     56                  /* 36 Zeichen UTF-16             */

#define GPT_MAXENT  128                 /* so viele beachtet AT-DOS      */

/* Arten, die AT-DOS kennt, und die MBR-Typen, unter denen es sie fuehrt.
   Daten = FAT, HPFS, NTFS, exFAT: das Dateisystem steht nur im Bootsektor,
   daher ueberall 07h. 27h, FCh, FDh, FEh gibt es so nur bei GPT-Platten. */
#define GT_DATA     0x07                /* Windows "Basic Data"          */
#define GT_LINUX    0x83
#define GT_SWAP     0x82
#define GT_EFI      0xEF                /* EFI-Systempartition           */
#define GT_RECOV    0x27                /* Windows-Wiederherstellung     */
#define GT_MSR      0xFC                /* Microsoft reserviert          */
#define GT_BIOS     0xFD                /* BIOS-Startcode von GRUB       */
#define GT_OTHER    0xFE                /* alles andere                  */

#define GPT_NKIND   7
#define GPT_KINDS \
    { GT_DATA,  0xA2,0xA0,0xD0,0xEB, 0xE5,0xB9, 0x33,0x44, 0x87,0xC0, 0x68,0xB6,0xB7,0x26,0x99,0xC7 }, \
    { GT_LINUX, 0xAF,0x3D,0xC6,0x0F, 0x83,0x84, 0x72,0x47, 0x8E,0x79, 0x3D,0x69,0xD8,0x47,0x7D,0xE4 }, \
    { GT_SWAP,  0x6D,0xFD,0x57,0x06, 0xAB,0xA4, 0xC4,0x43, 0x84,0xE5, 0x09,0x33,0xC8,0x4B,0x4F,0x4F }, \
    { GT_EFI,   0x28,0x73,0x2A,0xC1, 0x1F,0xF8, 0xD2,0x11, 0xBA,0x4B, 0x00,0xA0,0xC9,0x3E,0xC9,0x3B }, \
    { GT_RECOV, 0xA4,0xBB,0x94,0xDE, 0xD1,0x06, 0x4D,0x4D, 0xA1,0x6A, 0xBF,0xD5,0x01,0x79,0xD6,0xAC }, \
    { GT_MSR,   0x16,0xE3,0xC9,0xE3, 0x5C,0x0B, 0xB8,0x4D, 0x81,0x7D, 0xF9,0x2D,0xF0,0x02,0x15,0xAE }, \
    { GT_BIOS,  0x48,0x61,0x68,0x21, 0x49,0x64, 0x6F,0x6E, 0x74,0x4E, 0x65,0x65,0x64,0x45,0x46,0x49 }

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXTCV.EXE - Umwandeln FAT -> ext2/ext3 (uext_conv.c) und zurueck
 * (uext_tofat.c), gestartet von CONVERT:
 *
 *   UEXTCV Laufwerk: /CONVERT [/FS:EXT3] [/BOOT:EXTBOOT.BIN]
 *   UEXTCV Laufwerk: /TO16 | /TO32 [/NOEA]
 *
 * Eigenes Programm aus der Quelle von UEXT.EXE (ohne die Pruefung, die
 * macht CHKDSK vorher mit UEXT), weil UEXT.EXE auf Diskette 1 liegt und
 * dort kein Platz mehr ist; UEXTCV liegt auf Diskette 5 und der Platte.
 */
#define UEXT_CV 1
#include "task_uext.c"

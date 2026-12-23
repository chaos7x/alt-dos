/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 */
/*
 * NetBios* fuer FAPI-Programme (apps/nbapi.c, Kern include/nbapi.h):
 * Namen, Parameter und Fehlernummern wie NETAPI.DLL des LAN Manager fuer
 * OS/2. Das NCB ist das der DOS-Box (64 Byte, INT 5Ch), docs/NETBIOS-BOX.md
 * "FAPI und OS/2: NetBios*". Ergebnis 0 oder Fehler (2102 = NETBIOS.EXE
 * laeuft nicht); was das NCB selbst ergibt, steht in dessen Rueckgabebyte.
 */
#ifndef APPS_NBAPI_H
#define APPS_NBAPI_H

#define NERR_NetNotStarted      2102
#define NERR_BufTooSmall        2123

unsigned NetBiosOpen(const char __far *dev, char __far *res, unsigned opt,
                     unsigned short __far *ph);
unsigned NetBiosClose(unsigned h, unsigned res);
unsigned NetBiosSubmit(unsigned h, unsigned opt, unsigned char __far *ncb);
unsigned NetBiosEnum(const char __far *srv, int level, char __far *buf,
                     unsigned cb, unsigned short __far *rd,
                     unsigned short __far *tot);
unsigned NetBiosGetInfo(const char __far *srv, const char __far *dev,
                        int level, char __far *buf, unsigned cb,
                        unsigned short __far *avail);
#endif

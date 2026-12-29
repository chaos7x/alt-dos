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

/* Mailslots und Kurznachrichten (6.9), Namen und Reihenfolge wie im LAN
   Manager; Ergebnis 0 oder Fehlernummer (NBME_* in ../include/nbmail.h) */
unsigned DosMakeMailslot(const char __far *name, unsigned msgsize,
                         unsigned slotsize, unsigned short __far *ph);
unsigned DosDeleteMailslot(unsigned h);
unsigned DosMailslotInfo(unsigned h, unsigned short __far *msgsize,
                         unsigned short __far *slotsize,
                         unsigned short __far *next, unsigned short __far *prio,
                         unsigned short __far *count);
unsigned DosReadMailslot(unsigned h, char __far *buf, unsigned short __far *ret,
                         unsigned short __far *next, unsigned short __far *prio,
                         unsigned long ms);
unsigned DosPeekMailslot(unsigned h, char __far *buf, unsigned short __far *ret,
                         unsigned short __far *next, unsigned short __far *prio);
unsigned DosWriteMailslot(const char __far *name, const char __far *msg,
                          unsigned len, unsigned prio, unsigned cls,
                          unsigned long ms);
unsigned NetMessageBufferSend(const char __far *srv, const char __far *to,
                              const char __far *text, unsigned len);
unsigned NetMessageNameAdd(const char __far *srv, const char __far *name, int fwd);
unsigned NetMessageNameDel(const char __far *srv, const char __far *name, int fwd);
/* Namen dieses Rechners: je 16 Byte (15 Zeichen + 0 Rechner, 1 weiterer
   Name, 2 Arbeitsgruppe); *on = 1, wenn der Empfang an ist */
unsigned NbMessageNames(char __far *buf, unsigned len, unsigned short __far *n,
                        unsigned short __far *on);
#endif

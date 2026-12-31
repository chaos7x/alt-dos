/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vmtools.h - Auftraege an VMTOOLS.SYS (FAPI_DEVIOCTL, struct fapi_devioctl),
 * nur zwischen dem Treiber und VMTOOLS.EXE; docs/VMWARE.md "Werkzeuge".
 *
 * fn = VMT_* | Kanal << 4. Eine Nachricht geht in Stuecken: VMT_SIZE, dann
 * VMT_PUT, bis alles geschrieben ist; lesen: VMT_NEXT, VMT_GET, VMT_DONE.
 * Stuecke sind Vielfache von 4 Byte, nur das letzte darf kuerzer sein.
 * FAPI_ERR_NOTREADY = Wirt unterbrochen (Schnappschuss, Kanal weg): Kanal
 * schliessen, die ganze Nachricht noch einmal.
 */
#ifndef VMTOOLS_H
#define VMTOOLS_H
#define VMT_OPEN    0                   /* buf: long VMT_P_* -> len = Kanal */
#define VMT_CLOSE   1
#define VMT_SIZE    2                   /* buf: long Laenge                */
#define VMT_PUT     3                   /* buf, len                        */
#define VMT_NEXT    4                   /* -> buf: long Laenge, len = 4;
                                           len = 0: keine Nachricht        */
#define VMT_GET     5                   /* buf, len -> gelesen             */
#define VMT_DONE    6                   /* Nachricht ganz gelesen          */
#define VMT_TIME    7                   /* -> struct vmt_time              */
#define VMT_TIMESET 8                   /* Uhr des Gastes ist gestellt     */
#define VMT_ALT     9                   /* statt des Kanals die Nummer 4,
                                           6-9 (VMR_PTRPOS ... VMR_SELPUT);
                                           je 4 Byte in buf ein Auftrag,
                                           das Ergebnis steht danach dort */

#define VMT_NCHAN   4                   /* Kanaele je Treiber              */
#define VMT_P_RPCI  0x49435052UL        /* Gast fragt, Wirt antwortet      */
#define VMT_P_TCLO  0x4F4C4354UL        /* Wirt fragt, Gast antwortet      */

#pragma pack(push, 1)
struct vmt_time {
    unsigned long  utc;                 /* Sekunden seit 1970              */
    unsigned short ms;
};
#pragma pack(pop)

/* VMSVGA.SYS neben der Grafik-DDI: Aufloesung nach Mass. buf = struct
   vmt_fit; der Treiber rundet, begrenzt und nennt, was daraus wurde.
   DRV_ERR_CMD: die Karte kann die Groesse nicht */
#define VMSVGA_FIT  64
struct vmt_fit { unsigned short w, h; };
#endif

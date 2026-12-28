/* SPDX-License-Identifier: GPL-2.0-or-later */
/* AT-DOS GUI - Grafikmodul in Ring 3 (gui/gdr.c, include/gdr.h) */
extern BYTE gdr_on;                     /* Modul zeichnet                 */
void gdr_open(const WORD *setup);       /* nach DDI_SETUP/DDI_INFO        */
int  gdr_arm(void);                     /* DDI_MAP neu: 1 = eingeblendet  */
int  gdr_call(BYTE fn, WORD len, void *buf);  /* 0, -1 Fehler, 1 verloren */
int  acc_ring0(BYTE fn, WORD len, void *buf); /* gdi.c: DISPLAY$          */

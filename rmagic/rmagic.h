/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ReelMagic-Nachbildung (docs/REELMAGIC.md): was sich FMPDRV.EXE (in der
 * DOS-Box), VRMAGIC.SYS (Box-Modul) und RMAGIC.EXE (Spieler) teilen.
 */
#ifndef RMAGIC_H
#define RMAGIC_H

#pragma pack(push, 1)

/* ---- FMPDRV.EXE <-> VRMAGIC.SYS ----
   OUT RM_PORT + 2, AX = Segment; OUT RM_PORT, AX = Offset des Blocks: das
   Modul fuehrt ihn aus. IN AX, RM_PORT = 524Dh ("RM"), wenn es da ist.
   Aufbau auch in fmpdrv.asm. */
#define RM_PORT     0x9800
#define RM_SIGN     0x524D
#define RM_NCB      4
struct rm_cb {                          /* Rueckruf an das Programm       */
    unsigned short cmd, handle, p1, p2;
};
struct rm_blk {
    unsigned char  cmd, handle;         /* BH, BL                         */
    unsigned short sub, p1, p2;         /* CX, AX, DX                     */
    unsigned short rlo, rhi;            /* Ergebnis AX, DX                */
    unsigned char  st;                  /* 1 = noch nicht fertig: mit
                                           RMC_POLL weiter fragen         */
    unsigned char  ncb;                 /* so viele Rueckrufe, in dieser
                                           Reihenfolge                    */
    struct rm_cb   cb[RM_NCB];
    char           path[80];            /* Befehl 01h: ganzer Dateiname   */
    char           exe[80];             /* RMAGIC.EXE                     */
};
#define RMC_POLL    0xFE                /* Stand des laufenden Oeffnens   */
#define RMC_ABORT   0xFD                /* Oeffnen aufgeben (Zeit um)     */
#define RMC_RESET   0xFC                /* alles schliessen (981Eh, 98FFh) */
#define RMC_VOL     0xFB                /* p1 = links, p2 = rechts, 0-100 */

/* ---- VRMAGIC.SYS <-> RMAGIC.EXE (DosDevIOCtl) ---- */
#define RM_DRIVER   "VRMAGIC.SYS"
#define RMI_GET     1                   /* struct rm_state abholen        */
#define RMI_SET     2                   /* struct rm_answer melden        */

#define RM_NPLAY    4                   /* offene Filme gleichzeitig      */
struct rm_play {
    unsigned char  used;                /* 0 frei, 1 wird geoeffnet, 2 offen */
    unsigned char  gen;                 /* zaehlt jedes Oeffnen           */
    unsigned char  flags;               /* RMF_*                          */
    unsigned char  play;                /* 1 = laeuft (vom Programm aus)  */
    unsigned char  mode;                /* RMM_*                          */
    unsigned char  cgen;                /* zaehlt jedes Abspielen         */
    unsigned char  sgen;                /* zaehlt jedes Springen          */
    unsigned char  zorder;              /* 1 unsichtbar, 2 ueber, 4 unter
                                           dem VGA-Bild                   */
    unsigned char  h[3];                /* Handles: Strom, Video, Ton     */
    unsigned char  alpha;               /* durchsichtige Farbe der VGA    */
    unsigned short order;               /* zuletzt gestartet = groesste   */
    unsigned long  key, seek, user;
    unsigned short dw, dh, dx, dy;      /* Anzeige (1409h, 2408h), 0 = ganz */
    unsigned short w, h_;               /* Bildgroesse                    */
    unsigned long  bytes;               /* gelesen                        */
    char           path[80];
};
#define RMF_AUDIO   1
#define RMF_VIDEO   2
#define RMF_SYSTEM  4                   /* gemischter Strom (Ton + Bild)  */
#define RMM_STOP    0                   /* am Ende: Bild weg              */
#define RMM_PAUSE   1                   /* am Ende: letztes Bild bleibt   */
#define RMM_LOOP    4

struct rm_state {
    unsigned short box;                 /* Task der Box, FFFFh = Ende     */
    unsigned char  vol[2];              /* 0-100                          */
    struct rm_play p[RM_NPLAY];
    char           exe[80];             /* RMAGIC.EXE mit Pfad            */
};
struct rm_answer {                      /* zu einem Film                  */
    unsigned char  slot, gen;
    unsigned char  op;                  /* RMA_*                          */
    unsigned char  flags;               /* RMA_OPEN: RMF_*, 0 = Fehler    */
    unsigned char  cgen, rsv;           /* RMA_END: welches Abspielen     */
    unsigned short w, h;
    unsigned long  bytes;
};
#define RMA_OPEN    1
#define RMA_POS     2                   /* nur bytes                      */
#define RMA_END     3                   /* zu Ende gespielt               */

#pragma pack(pop)
#endif

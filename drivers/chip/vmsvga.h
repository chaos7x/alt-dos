/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Kartenkern VMware SVGA II (PCI 15AD:0405), die Grafikkarte jeder
 * VMware-VM (Fusion, Workstation, ESXi; auch QEMU -vga vmware), gemeinsam fuer
 * 6.x und 7.x. Regeln fuer Kerne: hw.h.
 *
 * Nummern der Register und Auftraege nach svga_reg.h von VMware (Linux
 * drivers/gpu/drm/vmwgfx/device_include, GPL-2.0 OR MIT, Copyright 1998-2021
 * VMware, Inc.), Ablauf nachgelesen im X.Org-Treiber xf86-video-vmware (MIT)
 * und in der Nachbildung von QEMU (hw/display/vmware_vga.c, MIT); eigene
 * Umsetzung.
 *
 * BAR 0 = zwei Ports zu 32 Bit (Nummer bei +0, Wert bei +1), BAR 1 = Bild-
 * speicher, BAR 2 = Auftragsring ("FIFO"). Vom Ring genuegen die ersten
 * VMS_RING Byte.
 *
 * Die Karte zeigt den Bildspeicher entweder selbst laufend an (ohne Ring, so
 * stellt sie das VESA-BIOS ein) oder nur, was ihr mit VMS_C_UPDATE gemeldet
 * wird. Mit Ring bleibt es nur beim ersten, wenn sie VMS_CAP_TRACES hat
 * (k->traces); sonst meldet die Huelle, was sich geaendert hat (vms_upd).
 *
 * Ein neuer Modus gilt in QEMU erst, wenn es das naechste Bild ausgibt: vorher
 * verwirft es Auftraege. Ob es soweit ist, sieht man daran, dass die Karte die
 * erste Meldung von selbst abholt (vms_live); so lange stoesst sie niemand an.
 */
#ifndef VMSVGA_H
#define VMSVGA_H
#include "hw.h"

/* Register */
#define VMS_ID              0
#define VMS_ENABLE          1
#define VMS_WIDTH           2
#define VMS_HEIGHT          3
#define VMS_MAX_WIDTH       4
#define VMS_MAX_HEIGHT      5
#define VMS_BPP             7
#define VMS_PITCH           12
#define VMS_FB_OFFSET       14
#define VMS_CAPS            17
#define VMS_CONFIG          20              /* 1 = Ring gilt              */
#define VMS_SYNC            21
#define VMS_BUSY            22
#define VMS_CUR_ID          24
#define VMS_CUR_X           25
#define VMS_CUR_Y           26
#define VMS_CUR_ON          27
#define VMS_MEM_REGS        30              /* Worte vor dem Ring         */
#define VMS_PITCHLOCK       32
#define VMS_TRACES          45

#define VMS_ID_2            0x90000002UL
#define VMS_CAP_FILL        0x00000001UL    /* nur alte Karten und QEMU   */
#define VMS_CAP_COPY        0x00000002UL
#define VMS_CAP_CURSOR      0x00000020UL
#define VMS_CAP_BYPASS2     0x00000080UL    /* Zeigerstelle ueber Register */
#define VMS_CAP_EXTFIFO     0x00008000UL
#define VMS_CAP_PITCHLOCK   0x00020000UL
#define VMS_CAP_TRACES      0x00200000UL

/* Worte am Anfang des Rings */
#define VMS_F_MIN           0x00
#define VMS_F_MAX           0x04
#define VMS_F_NEXT          0x08            /* schreiben wir              */
#define VMS_F_STOP          0x0C            /* schreibt die Karte         */
#define VMS_F_CAPS          0x10
#define VMS_F_CUR_ON        0x24
#define VMS_F_CUR_X         0x28
#define VMS_F_CUR_Y         0x2C
#define VMS_F_CUR_COUNT     0x30
#define VMS_F_CUR_SCREEN    0x3C
#define VMS_FCAP_BYPASS3    0x10            /* Zeigerstelle im Ring       */
#define VMS_FCAP_SCREEN     0x0280

#define VMS_C_UPDATE        1
#define VMS_C_FILL          2
#define VMS_C_COPY          3
#define VMS_C_CURSOR        19

#define VMS_RING            0x5000          /* eingeblendet und benutzt   */
#define VMS_RMIN            0x1000          /* dahinter die Auftraege     */

struct vmsvga {
    hwreg_t io;
    HWREGS f;
    uint32_t caps;
    uint16_t fcaps;
    uint16_t next;                      /* Schreibstelle im Ring          */
    uint16_t w, h, pitch;
    uint8_t bpp;
    uint8_t on;                         /* vms_enter ist gelaufen         */
    uint8_t was;                        /* ENABLE davor                   */
    uint8_t traces;
    uint8_t live;                       /* 2 = der Modus gilt, 1 = Meldung
                                           unterwegs (nur ohne traces)    */
};

static uint32_t vms_rd(struct vmsvga *k, uint16_t r)
{
    hw_wr32(k->io, 0, (uint32_t)r);
    return hw_rd32(k->io, 1);
}
static void vms_wr(struct vmsvga *k, uint16_t r, uint32_t v)
{
    hw_wr32(k->io, 0, (uint32_t)r);
    hw_wr32(k->io, 1, v);
}

/* Ports stehen in k->io -> 1 = SVGA II antwortet */
static int vms_id(struct vmsvga *k)
{
    vms_wr(k, VMS_ID, VMS_ID_2);
    if (vms_rd(k, VMS_ID) != VMS_ID_2)
        return 0;
    k->caps = vms_rd(k, VMS_CAPS);
    k->on = 0;
    return 1;
}

/* n Worte frei? Ein Wort bleibt immer leer (NEXT == STOP heisst: leer) */
static int vms_room(struct vmsvga *k, uint16_t n)
{
    uint16_t s = (uint16_t)hm_rd32(k->f, VMS_F_STOP);
    uint16_t u = k->next >= s ? k->next - s : k->next - s + (VMS_RING - VMS_RMIN);
    return ((VMS_RING - VMS_RMIN - u) >> 2) > n;
}
/* ein Wort eines Auftrags; er gilt erst mit vms_go */
static void vms_put(struct vmsvga *k, uint32_t v)
{
    hm_wr32(k->f, k->next, v);
    k->next += 4;
    if (k->next >= VMS_RING)
        k->next = VMS_RMIN;
}
static void vms_go(struct vmsvga *k)
{
    hm_wr32(k->f, VMS_F_NEXT, (uint32_t)k->next);
}
/* hat die Karte alles geholt? */
static int vms_empty(struct vmsvga *k)
{
    return (uint16_t)hm_rd32(k->f, VMS_F_STOP) == k->next;
}
/* 1 = der Modus gilt; vorher kein vms_rect, vms_blit */
static int vms_live(struct vmsvga *k)
{
    if (k->live == 1 && vms_empty(k))
        k->live = 2;
    return k->live == 2;
}
/* Karte soll jetzt nachsehen; fertig ist sie, wenn vms_busy 0 liefert */
static void vms_kick(struct vmsvga *k)
{
    if (vms_live(k))
        vms_wr(k, VMS_SYNC, 1UL);
}
static int vms_busy(struct vmsvga *k)
{
    return vms_rd(k, VMS_BUSY) != 0;
}

/* Ring abschalten: danach zeigt die Karte den Bildspeicher wieder selbst.
   ENABLE bleibt, wie es das BIOS gelassen hat - es schaltet auch selbst ab */
static void vms_leave(struct vmsvga *k)
{
    if (!k->on)
        return;
    k->on = 0;
    vms_wr(k, VMS_CONFIG, 0UL);
    if (!k->was)
        vms_wr(k, VMS_ENABLE, 0UL);
}

/* Modus mit genau diesen Massen und Ring einschalten, auch wenn ihn das BIOS
   schon eingestellt hat -> 1. 0: die Karte kann es nicht, alles wie vorher */
static int vms_enter(struct vmsvga *k, uint16_t w, uint16_t h, uint16_t pitch, uint8_t bpp)
{
    uint16_t lo;
    vms_leave(k);
    k->was = (uint8_t)vms_rd(k, VMS_ENABLE) & 1;
    if (!w || !h || w > vms_rd(k, VMS_MAX_WIDTH) || h > vms_rd(k, VMS_MAX_HEIGHT))
        return 0;
    vms_wr(k, VMS_CONFIG, 0UL);
    vms_wr(k, VMS_WIDTH, (uint32_t)w);
    vms_wr(k, VMS_HEIGHT, (uint32_t)h);
    vms_wr(k, VMS_BPP, (uint32_t)bpp);
    if (k->caps & VMS_CAP_PITCHLOCK)
        vms_wr(k, VMS_PITCHLOCK, (uint32_t)pitch);
    vms_wr(k, VMS_ENABLE, 1UL);
    k->on = 1;
    if (vms_rd(k, VMS_BPP) != bpp || vms_rd(k, VMS_PITCH) != pitch ||
        vms_rd(k, VMS_FB_OFFSET) || vms_rd(k, VMS_WIDTH) != w || vms_rd(k, VMS_HEIGHT) != h) {
        vms_leave(k);
        return 0;
    }
    lo = VMS_RMIN;
    hm_wr32(k->f, VMS_F_MIN, (uint32_t)lo);
    hm_wr32(k->f, VMS_F_MAX, (uint32_t)VMS_RING);
    hm_wr32(k->f, VMS_F_NEXT, (uint32_t)lo);
    hm_wr32(k->f, VMS_F_STOP, (uint32_t)lo);
    k->next = lo;
    vms_wr(k, VMS_CONFIG, 1UL);
    k->fcaps = k->caps & VMS_CAP_EXTFIFO ? (uint16_t)hm_rd32(k->f, VMS_F_CAPS) : 0;
    if (k->fcaps & VMS_FCAP_SCREEN)     /* Zeiger ohne eigenen Bildschirm */
        hm_wr32(k->f, VMS_F_CUR_SCREEN, 0xFFFFFFFFUL);
    k->traces = 0;
    if (k->caps & VMS_CAP_TRACES) {
        vms_wr(k, VMS_TRACES, 1UL);
        k->traces = vms_rd(k, VMS_TRACES) != 0;
    }
    k->live = k->traces ? 2 : 0;
    k->w = w;
    k->h = h;
    k->pitch = pitch;
    k->bpp = bpp;
    return 1;
}

/* Auftraege: vorher vms_room(k, VMS_ROOM), danach irgendwann vms_kick */
#define VMS_ROOM            80              /* so viele Worte hoechstens  */
static void vms_xywh(struct vmsvga *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    vms_put(k, (uint32_t)x);
    vms_put(k, (uint32_t)y);
    vms_put(k, (uint32_t)w);
    vms_put(k, (uint32_t)h);
    vms_go(k);
}
/* CPU hat den Bildspeicher beschrieben (nur ohne traces noetig) */
static void vms_upd(struct vmsvga *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    vms_put(k, (uint32_t)VMS_C_UPDATE);
    vms_xywh(k, x, y, w, h);
    if (!k->live)
        k->live = 1;
}
static void vms_rect(struct vmsvga *k, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint32_t c)
{
    vms_put(k, (uint32_t)VMS_C_FILL);
    vms_put(k, c);
    vms_xywh(k, x, y, w, h);
}
/* Bereiche duerfen sich ueberlappen */
static void vms_blit(struct vmsvga *k, uint16_t sx, uint16_t sy, uint16_t dx, uint16_t dy,
                     uint16_t w, uint16_t h)
{
    vms_put(k, (uint32_t)VMS_C_COPY);
    vms_put(k, (uint32_t)sx);
    vms_put(k, (uint32_t)sy);
    vms_xywh(k, dx, dy, w, h);
}

/* Zeigerform 32 x 32 zu 1 Bit: je 128 Byte UND- und XOR-Bild (Bit 7 links),
   hx, hy = Stelle, auf die er zeigt */
static uint32_t vms_dw(const uint8_t HWPTR p)
{
    return (uint32_t)(p[2] | (uint16_t)p[3] << 8) << 16 | (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}
static void vms_cursor(struct vmsvga *k, const uint8_t HWPTR a, const uint8_t HWPTR x,
                       uint16_t hx, uint16_t hy)
{
    uint8_t i;
    vms_put(k, (uint32_t)VMS_C_CURSOR);
    vms_put(k, 1UL);                        /* Nummer des Zeigers         */
    vms_put(k, (uint32_t)hx);
    vms_put(k, (uint32_t)hy);
    vms_put(k, 32UL);
    vms_put(k, 32UL);
    vms_put(k, 1UL);                        /* Bit je Punkt: UND, XOR     */
    vms_put(k, 1UL);
    for (i = 0; i < 128; i += 4)
        vms_put(k, vms_dw(a + i));
    for (i = 0; i < 128; i += 4)
        vms_put(k, vms_dw(x + i));
    vms_go(k);
}
/* Zeiger nach x, y (Stelle, auf die er zeigt), on = sichtbar */
static void vms_curpos(struct vmsvga *k, uint16_t x, uint16_t y, uint8_t on)
{
    if (k->on && (k->fcaps & VMS_FCAP_BYPASS3)) {   /* ohne Ausstieg aus der VM */
        hm_wr32(k->f, VMS_F_CUR_ON, (uint32_t)on);
        hm_wr32(k->f, VMS_F_CUR_X, (uint32_t)x);
        hm_wr32(k->f, VMS_F_CUR_Y, (uint32_t)y);
        hm_wr32(k->f, VMS_F_CUR_COUNT, hm_rd32(k->f, VMS_F_CUR_COUNT) + 1);
        return;
    }
    vms_wr(k, VMS_CUR_ID, 1UL);
    vms_wr(k, VMS_CUR_X, (uint32_t)x);
    vms_wr(k, VMS_CUR_Y, (uint32_t)y);
    vms_wr(k, VMS_CUR_ON, (uint32_t)on);
}

#endif

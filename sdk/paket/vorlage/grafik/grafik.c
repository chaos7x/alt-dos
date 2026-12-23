/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * GRAFIK.SYS - Geruest eines Treibers fuer eine 2D-Einheit (Grafik-DDI)
 *
 * CONFIG.SYS: DEVICE=GRAFIK.SYS
 *
 * Die Oberflaeche ruft den Treiber ueber den festen Namen DISPLAY$; den
 * Dateinamen kennt sie nicht. Sie fragt DDI_INFO nach den Faehigkeiten und
 * laesst dann nur machen, was der Treiber kann. Kann er einen Auftrag
 * nicht, antwortet er DRV_ERR_CMD, und die CPU zeichnet selbst.
 *
 * Das Geruest sucht keine echte Karte und meldet deshalb "nicht gefunden".
 * Auszufuellen sind die Stellen mit TODO; fertig geht es mit DDIC_FILL
 * allein schon los, COPY, Zeiger und DDI_SYNC koennen spaeter dazukommen.
 * Auftraege und Strukturen: fapi_abi.h ab DDI_DISPLAY.
 */
#include "drvlib.h"
#include "drvinfo.h"
#include "gfxddi.h"

static unsigned ort = 0xFFFF;           /* PCI-Ort der Karte              */
static unsigned bereit, vorn;           /* DDI_SETUP da; Sitzung vorn     */
static unsigned sitzung;                /* Sitzung der Oberflaeche        */
static struct ddi_setup modus;
static union {                          /* Auftrag, aus dem Programm      */
    struct ddi_fill fill;               /* kopiert (DS, nicht Stapel)     */
    struct ddi_copy copy;
    struct ddi_setup setup;
    unsigned char b[32];
} auf;

static void warten(void)                /* bis die 2D-Einheit fertig ist  */
{
    /* TODO: Statusregister abfragen, mit Obergrenze: haengt die Karte,
       darf der Rechner nicht mithaengen */
}

/* Rechteck im sichtbaren Bild? Die Oberflaeche schneidet selbst zu, aber
   eine falsche Zahl darf nie fremden Speicher treffen */
static int im_bild(unsigned x, unsigned y, unsigned w, unsigned h)
{
    return w && h && x < modus.w && w <= modus.w - x && y < modus.h && h <= modus.h - y;
}

static unsigned fuellen(void)           /* auf.fill: x, y, w, h, Farbe c  */
{
    if (!im_bild(auf.fill.x, auf.fill.y, auf.fill.w, auf.fill.h))
        return DRV_ERR_CMD;
    warten();
    /* TODO: Ziel, Groesse, Farbe setzen, Auftrag starten */
    warten();
    return DRV_OK;
}

static unsigned kopieren(void)          /* auf.copy, darf ueberlappen     */
{
    if (!im_bild(auf.copy.sx, auf.copy.sy, auf.copy.w, auf.copy.h) ||
        !im_bild(auf.copy.dx, auf.copy.dy, auf.copy.w, auf.copy.h))
        return DRV_ERR_CMD;
    warten();
    /* TODO: Richtung aus der Lage waehlen (liegt das Ziel tiefer oder
       weiter rechts, rueckwaerts kopieren), Auftrag starten */
    warten();
    return DRV_OK;
}

static unsigned einstellen(void)        /* auf.setup: Aufloesung, Farben  */
{
    bereit = 0;
    if (auf.setup.bpp != 8 && auf.setup.bpp != 16)
        return DRV_ERR_CMD;             /* TODO: was die Einheit kann     */
    modus.w = auf.setup.w;
    modus.h = auf.setup.h;
    modus.pitch = auf.setup.pitch;
    modus.bpp = auf.setup.bpp;
    sitzung = devhlp(DH_GFXFG, 0, 0, 0);        /* 0: nicht im Grafikmodus */
    if (!sitzung)
        return DRV_ERR_NOTREADY;
    bereit = vorn = 1;
    return DRV_OK;
}

static void ioctl(struct drv_ioc __far *q)
{
    unsigned char __far *u = MK_FP(q->sel, q->off);
    unsigned i, n = q->len < sizeof(auf) ? q->len : sizeof(auf);

    q->status = DRV_ERR_CMD;
    for (i = 0; i < n; i++)
        auf.b[i] = u[i];
    switch (q->fn) {
    case DDI_INFO:                      /* Chip, Faehigkeiten, Farbtiefen */
        ddi_info_put(q, 0x1234, 0, DDIC_FILL | DDIC_COPY | DDIC_ROWS, DDIB_8 | DDIB_16,
                     0x1234, "GRAFIK.SYS");
        return;
    case DDI_SETUP:
        if (n >= sizeof(struct ddi_setup))
            q->status = einstellen();
        return;
    case DDI_FILL:
    case DDI_COPY:
    case DDI_ROWS:
        if (!bereit || !vorn || devhlp(DH_GFXFG, 0, 0, 0) != sitzung) {
            q->status = DRV_ERR_NOTREADY;       /* Bild gehoert gerade    */
            return;                             /* jemand anderem         */
        }
        if (q->fn == DDI_ROWS)          /* gfxddi.h: Zeile fuer Zeile     */
            ddi_rows_do(q, &auf.copy, kopieren);
        else if (q->fn == DDI_FILL && n >= sizeof(struct ddi_fill))
            q->status = fuellen();
        else if (q->fn == DDI_COPY && n >= sizeof(struct ddi_copy))
            q->status = kopieren();
        return;
    }
}

#pragma code_seg("ITEXT", "ICODE")      /* nur beim INIT                  */
static void init(void)
{
    struct drv_req __far *r = REQ;

    r->units = 0;
    r->status = DRV_ERR_NODEV;
    ort = pci_find(0x1234, 0xFFFE, 0);  /* TODO: Hersteller, Geraet       */
    if (ort == 0xFFFF) {
        dputs("  GRAFIK.SYS: keine passende Karte gefunden\n");
        return;
    }
    /* TODO: Register einblenden (DH_PHYSMAP), Einheit einschalten */
    if (devhlp(DH_GFXREG, 0, 1, 0)) {   /* wir sind DISPLAY$              */
        dputs("  GRAFIK.SYS: Anmeldung gescheitert\n");
        return;
    }
    dputs("  2D-Einheit f\x81r die Oberfl\x84" "che\n");
    r->status = DRV_OK;
}
#pragma code_seg("_TEXT", "CODE")

void strategy(void)
{
    struct drv_req __far *r = REQ;

    switch (r->cmd) {
    case DRV_INIT:
        devhlp_ptr = MK_FP(r->devhlp_sel, r->devhlp_off);
        init();
        break;
    case DRV_INFO:
        drv_info_put(r, DRVC_DISPLAY, DRVB_PCI, DRVF_IOCTL | DRVF_SUSPEND | DRVF_DEINIT,
                     "Grafik (Vorlage)", 0, 0, 0xFF, ort);
        break;
    case DRV_IOCTL:
        ioctl((struct drv_ioc __far *)r);
        break;
    case DRV_GFX:                       /* das Bild wechselt: unit 1 =    */
        warten();                       /* Sitzung count - 1 steht vorn   */
        vorn = r->unit && r->count == sitzung;
        /* TODO: nach dem Zurueckholen die Einheit neu einstellen, das BIOS
           hat den Modus eben gesetzt */
        r->status = DRV_OK;
        break;
    case DRV_SUSPEND:
        warten();
        r->status = DRV_OK;
        break;
    case DRV_RESUME:                    /* TODO: Einheit neu aufsetzen    */
        r->status = DRV_OK;
        break;
    case DRV_DEINIT:
        warten();
        devhlp(DH_GFXREG, 0, 0, 0);
        r->status = DRV_OK;
        break;
    default:
        r->status = DRV_ERR_CMD;
    }
}

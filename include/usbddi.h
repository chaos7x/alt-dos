/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.7 - USB-DDI 1.0: Host-Treiber <-> USBD.SYS <-> Klassentreiber
 * (docs/USB.md, Regeln docs/DDI.md)
 *
 * Aufteilung wie OS/2 (USBD.SYS, USBUHCD.SYS, USBMSD.ADD, USBHID.SYS):
 *
 *   Host-Treiber (UHCI.SYS, OHCI.SYS, EHCI.SYS, XHCI.SYS) kennen nur ihren
 *     Controller: Uebertragungen und die Anschluesse des Root-Hubs. Je
 *     Controller melden sie sich bei USBD mit UD_HCREG an.
 *   USBD.SYS ist der USB-Kern: bemerkt Ein-/Ausstecken (Root-Hub und
 *     Hubs, Hubs bedient er selbst), vergibt Adressen, liest die
 *     Deskriptoren, fuehrt die Datenumschaltbits und teilt Schnittstellen
 *     den Klassentreibern zu.
 *   Klassentreiber (USBSTOR.SYS Massenspeicher, USBHID.SYS Tastatur/Maus)
 *     melden sich mit UD_CLREG fuer Klasse/Unterklasse/Protokoll an und
 *     bekommen passende Geraete mit CL_ATTACH, auch die schon gesteckten.
 *
 * Verbindung ueber IDC (DH_ATTACHDD "USBD$   "): ferne Aufrufe mit DS =
 * Daten des Gerufenen, ES:BX = struct usb_call, Rueckgabe in AX. Jede
 * Struktur hat vorn version/size; Neues nur hinten (DDI-Regeln). Alles
 * 286-tauglich (nur 16-Bit-Felder und unsigned long).
 *
 * Wo gerufen wird:
 *   - aus Aufgaben (Treiberauftrag, INIT): darf schlafen
 *   - aus dem Nachlauf (DH_POLL, UF_NOSLEEP): darf nicht schlafen, ein
 *     belegter Controller meldet US_BUSY, USBD versucht es spaeter
 *   - aus dem Interrupt (Fertigmeldung von UT_INTR): IF aus, kurz halten
 * Steuer- und Massenuebertragungen sind synchron: der Aufruf kehrt
 * zurueck, wenn sie fertig sind. Interrupt-Uebertragungen sind
 * Dauerauftraege: der Host-Treiber fragt den Endpunkt regelmaessig,
 * ruft je Bericht die Fertigmeldung und stellt den Auftrag neu, bis
 * UD_CANCEL.
 */
#ifndef USBDDI_H
#define USBDDI_H
#include "drv.h"

#define USB_DDI_VER     0x0100      /* 1.0; 1.1 (6.10, xHCI) hat nur dazu-
                                       bekommen: USB_SUPER, UP_SUPER,
                                       HCS_OPEN, HC_OPEN/CLOSE/HUB. Treiber
                                       fuer 1.0 laufen weiter             */
#define USBD_IDC        "USBD$   "  /* Name fuer DH_ATTACHDD (8 Zeichen) */

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

/* Gemeinsamer Aufrufblock (ES:BX bei jedem IDC-Aufruf) */
struct usb_call {
    unsigned short fn;              /* UD_*, HC_* bzw. CL_*               */
    unsigned char  hc;              /* Controller im Host-Treiber         */
    unsigned char  port;            /* Anschluss des Root-Hubs (0..)      */
    unsigned short arg;             /* je Aufruf                          */
    unsigned short res;             /* <- Zusatzergebnis                  */
    void __far    *p;               /* Struktur je Aufruf                 */
};

/* Geschwindigkeit */
#define USB_FULL        0
#define USB_LOW         1
#define USB_HIGH        2
#define USB_SUPER       3           /* USB 3 (seit 6.10, nur xHCI)       */

/* Uebertragungsarten (= Endpunktart im Deskriptor) */
#define UT_CTRL         0
#define UT_BULK         2
#define UT_INTR         3

/* Ergebnis (usb_req.status, AX) */
#define US_OK           0
#define US_STALL        1           /* Endpunkt angehalten               */
#define US_ERR          2           /* CRC, Zeit, Babble ...             */
#define US_TIMEOUT      3
#define US_BUSY         4           /* Controller belegt (UF_NOSLEEP)    */
#define US_GONE         5           /* Geraet abgezogen/unbekannt        */
#define US_PENDING      6           /* UT_INTR laeuft                    */
#define US_NOMEM        7           /* keine Deskriptoren frei           */
#define US_BAD          8           /* Auftrag ungueltig                 */

/* usb_req.flags */
#define UF_NOSLEEP      0x0001      /* nicht schlafen (Nachlauf)         */
#define UF_SHORTOK      0x0002      /* kurzes Paket ist kein Fehler       */

/* Ein Auftrag (Klassentreiber -> USBD -> Host-Treiber). Puffer immer
   physisch (Busmaster), unter 4 GB, beim Host-Treiber am Stueck. */
struct usb_req {
    unsigned short version;         /* USB_DDI_VER                        */
    unsigned short size;            /* sizeof(struct usb_req)             */
    unsigned short dev;             /* Geraet (von CL_ATTACH)             */
    unsigned char  type;            /* UT_*                               */
    unsigned char  ep;              /* Endpunkt | 80h = IN (Steuer: 0/80h) */
    unsigned short flags;           /* UF_*                               */
    unsigned short len;             /* Bytes (Steuer: Datenstufe)         */
    unsigned long  buf;             /* physische Adresse                  */
    unsigned char  setup[8];        /* UT_CTRL                            */
    unsigned short actual;          /* <- uebertragen                     */
    unsigned short status;          /* <- US_*                            */
    unsigned short timeout;         /* Takte (100 Hz), 0 = Vorgabe        */
    unsigned short interval;        /* UT_INTR: ms                        */
    struct idc_ent done;            /* UT_INTR: Fertigmeldung im IRQ,
                                       ES:BX = dieser Auftrag             */
    unsigned short user;            /* frei fuer den Klassentreiber       */
    /* von USBD gesetzt, der Host-Treiber liest sie */
    unsigned char  addr;            /* Geraeteadresse                     */
    unsigned char  speed;           /* USB_*                              */
    unsigned short mps;             /* Paketgroesse des Endpunkts         */
    unsigned char  toggle;          /* Datenumschaltbit, <- danach        */
    unsigned char  tt_hub, tt_port; /* seit 6.9 von USBD fuer EHCI: Adresse
                                       des USB-2.0-Hubs, ueber dessen Umsetzer
                                       es geht (0 = keiner), sein Anschluss
                                       (ab 0)                             */
    unsigned char  burst;           /* seit 6.10 von USBD (vorher 0): USB 3,
                                       Pakete je Zug - 1                  */
    unsigned short hc[4];           /* frei fuer den Host-Treiber         */
};

/* --- Host-Treiber -> USBD ------------------------------------------- */
#define UD_HCREG        1           /* p = usb_hcreg -> AX = Bus, FFFFh   */
#define UD_HCRESET      2           /* arg = Bus: Controller neu (Aufwachen),
                                       alle Geraete daran sind weg        */
/* --- Klassentreiber -> USBD ----------------------------------------- */
#define UD_CLREG        3           /* p = usb_clreg -> AX = 0            */
#define UD_XFER         4           /* p = usb_req -> AX = US_*           */
#define UD_CANCEL       5           /* p = usb_req (UT_INTR beenden)      */
#define UD_SCAN         6           /* Anschluesse jetzt pruefen (Aufgabe,
                                       darf schlafen) -> AX = Zahl der
                                       Aenderungen                         */
#define UD_PORTOFF      7           /* arg = Geraet: Anschluss abschalten
                                       ("sicher entfernen"), bis neu gesteckt */
#define UD_RELEASE      8           /* arg = Geraet: Klassentreiber gibt es
                                       ab (CL_DETACH kommt nicht mehr)    */
#define UD_INFO         9           /* arg = Geraet, p = usb_dev -> AX = 0 */
#define UD_RESET        10          /* arg = Geraet: Anschluss zuruecksetzen
                                       und dasselbe Geraet neu einrichten
                                       (Adresse, Konfiguration); die Kennung
                                       bleibt -> AX = 0, sonst ist es weg
                                       (Aufgabe, darf schlafen; seit 6.9).
                                       p: 0 oder URF_* (6.10)             */
#define URF_QUIET       ((void __far *)1)   /* ohne Meldung               */
#define URF_ALT         ((void __far *)2)   /* danach Konfiguration 0, wieder
                                       die eigene und Fassung 0 (SET_INTERFACE)
                                       waehlen; sonst bleibt es dabei, was
                                       der Reset einstellt: Fassung 0     */

struct usb_hcreg {                  /* UD_HCREG                           */
    unsigned short version, size;
    struct idc_ent ent;             /* Einsprung des Host-Treibers (HC_*) */
    unsigned char  hc;              /* Controller im Treiber              */
    unsigned char  nports;          /* Anschluesse des Root-Hubs          */
    unsigned char  kind;            /* HCK_*                              */
    unsigned char  speeds;          /* Bit je USB_* (1 << speed), HCS_*   */
    unsigned short irq;             /* zur Anzeige (0 = Abfrage)          */
    unsigned short io;              /* Basisport bzw. 0 (MMIO)            */
    unsigned short pci;             /* PCI-Ort                            */
};
#define HCK_UHCI        1
#define HCK_OHCI        2
#define HCK_EHCI        3
#define HCK_XHCI        4
#define HCS_OPEN        0x80        /* in speeds, seit 6.10: der Controller
                                       vergibt die Adressen selbst. USBD ruft
                                       fuer jedes Geraet HC_OPEN statt
                                       SET_ADDRESS, dazu HC_CLOSE, HC_HUB  */

/* Anmeldung eines Klassentreibers: passt, wenn alle Felder ungleich FFh
   bzw. FFFFh gleich sind (Schnittstelle bzw. Geraet) */
struct usb_clreg {                  /* UD_CLREG                           */
    unsigned short version, size;
    struct idc_ent ent;             /* Einsprung des Klassentreibers (CL_*) */
    unsigned char  cls, sub, proto; /* Schnittstelle, FFh = jede          */
    unsigned char  res;
    unsigned short vid, pid;        /* FFFFh = jede                       */
};

/* Ein Geraet bzw. eine Schnittstelle (CL_ATTACH, UD_INFO) */
#define USB_NEP         6
struct usb_ep {
    unsigned char  addr;            /* Endpunkt | 80h = IN                */
    unsigned char  attr;            /* Art (UT_*)                         */
    unsigned short mps;
    unsigned char  interval;        /* bInterval                          */
};
struct usb_dev {
    unsigned short version, size;
    unsigned short dev;             /* Kennung fuer UD_XFER usw.          */
    unsigned char  bus, addr, speed;
    unsigned char  hub;             /* Geraet des Hubs davor, 0 = Root-Hub */
    unsigned char  port;            /* Anschluss am Hub (ab 0)            */
    unsigned char  iface;           /* Schnittstellennummer               */
    unsigned char  cls, sub, proto; /* der Schnittstelle                  */
    unsigned char  nep;
    struct usb_ep  ep[USB_NEP];
    unsigned short vid, pid, rel;
    unsigned char  cfg;             /* aktive Konfiguration               */
    unsigned char  level;           /* Tiefe (1 = am Root-Hub)            */
};

/* --- Programm -> USBD.SYS (DosDevIOCtl, DRV_IOCTL) ------------------ */
#define UQ_LIST         1           /* Puffer = usb_item, index gesetzt:
                                       die index-te Schnittstelle aller
                                       gesteckten Geraete -> 0; laeuft das
                                       Geraet, fehlen Schnittstellen ohne
                                       Treiber (Sondertasten);
                                       FAPI_ERR_NOTREADY hinter der letzten */
struct usb_item {
    unsigned short index;           /* -> ab 0                            */
    unsigned short vid, pid;
    unsigned char  cls, sub, proto; /* der Schnittstelle                  */
    unsigned char  owned;           /* 1 = ein Treiber (Hubs: USBD)
                                       bedient sie                        */
};

/* --- USBD -> Host-Treiber (hc, port in usb_call) ------------------- */
#define HC_XFER         1           /* p = usb_req -> AX = US_*           */
#define HC_CANCEL       2           /* p = usb_req (UT_INTR)              */
#define HC_PORT         3           /* arg = PO_* -> AX = UP_* (Zustand
                                       nach dem Befehl)                   */
#define HC_POLL         4           /* ohne IRQ: fertige UT_INTR melden   */
/* nur mit HCS_OPEN, seit 6.10; duerfen nicht schlafen, p = usb_hcdev      */
#define HC_OPEN         5           /* Geraet ist zurueckgesetzt: Adresse
                                       vergeben -> AX = Adresse, 0 = nein  */
#define HC_CLOSE        6           /* arg = Adresse: abgezogen           */
#define HC_HUB          7           /* addr ist ein Hub mit nports Anschluessen
                                       -> AX = 0                           */
struct usb_hcdev {
    unsigned short version, size;
    unsigned char  addr;            /* HC_HUB                             */
    unsigned char  speed;           /* USB_*                              */
    unsigned char  root;            /* Anschluss des Root-Hubs (ab 0)     */
    unsigned char  hub;             /* Adresse des Hubs davor, 0 = keiner */
    unsigned char  tt_hub, tt_port; /* wie in usb_req                     */
    unsigned short mps0;            /* Paketgroesse, mit der es losgeht   */
    unsigned long  route;           /* Anschluesse der Hubs (ab 1), je 4 Bit,
                                       der erste Hub unten                */
    unsigned char  nports, ttt;     /* HC_HUB; ttt: Bedenkzeit des Umsetzers
                                       (Hub-Deskriptor, 0 bis 3)          */
};
#define PO_GET          0           /* nur abfragen                       */
#define PO_RESET        1           /* Reset beginnen; fertig, wenn PO_GET
                                       UP_RESET nicht mehr meldet (der
                                       Host-Treiber haelt die Zeit selbst) */
#define PO_DISABLE      2           /* abschalten                         */
#define PO_CLRCHG       3           /* Wechselmerker loeschen             */
#define UP_CONN         0x0001      /* Geraet steckt                      */
#define UP_ENABLE       0x0002      /* Anschluss an                       */
#define UP_CHG          0x0004      /* Stecker gewechselt seit PO_CLRCHG  */
#define UP_LOW          0x0008      /* Low-Speed                          */
#define UP_HIGH         0x0010      /* High-Speed                         */
#define UP_RESET        0x0020      /* Reset laeuft                       */
#define UP_OVERCUR      0x0040      /* Ueberstrom                         */
#define UP_OTHER        0x0080      /* EHCI: an den Begleit-Controller
                                       abgegeben (Full/Low-Speed)         */
#define UP_SUPER        0x0100      /* USB 3 (seit 6.10)                  */

/* --- USBD -> Klassentreiber ---------------------------------------- */
#define CL_ATTACH       1           /* p = usb_dev -> AX = 0 uebernommen,
                                       1 = nicht meins                    */
#define CL_DETACH       2           /* arg = Geraet: abgezogen            */

#pragma pack(pop)

#endif

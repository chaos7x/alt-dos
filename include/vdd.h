/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - Module fuer die DOS-Box (nach dem Vorbild der VDDs von
 * OS/2 2.0, Entwurf docs/VDD.md)
 *
 * Ein Modul ist ein gewoehnlicher Ring-0-Treiber (Kopf "DRV1", geladen mit
 * DEVICE= oder DEVLOAD), der sich in INIT mit DH_VDDREG anmeldet. Der
 * Monitor der Box (v86.c) behandelt erst seine eigenen Faelle (Basis wie
 * die Basis-VDDs von OS/2: PIC, Zeitgeber, CMOS, Tastatur, BIOS-Grundlage)
 * und fragt dann die Module. Aufrufe gehen fern an die Einspruenge des
 * Moduls (fent0..4 aus dcrt0.asm) mit DS = Moduldaten, ES:BX = struct
 * vdd_call; Rueckgabe in AX.
 */
#ifndef VDD_H
#define VDD_H

#pragma pack(push, 1)               /* unabhaengig von -zp (docs/SDK-DDK.md) */

#define DH_VDDREG       32          /* BX = struct vdd_reg (DS) -> 0 ok   */
#define DH_VDDSVC       33          /* BX = struct vdd_svc (DS) -> AX     */

/* Adresse im DS des Moduls. Die 7.x uebersetzt dieselben Module als Teil ihrer
   Box (kernel7/box/vdd.c): flacher Speicher, eine Box je Programm */
#ifdef VDD_FLAT
#define vdd_ptr         unsigned long
#else
#define vdd_ptr         unsigned short
#endif

#define VDD_VERSION     1
#define NVDD            8           /* Module gleichzeitig               */
#ifdef VDD_FLAT
#define VDD_NTASK       1
#else
#define VDD_NTASK       8           /* Boxen hoechstens (= NTASK, vdd.c prueft) */
#endif
#define VDD_NINT        4           /* Interrupts je Modul               */

/* Anmeldung */
struct vdd_reg {
    unsigned short version;         /* VDD_VERSION                       */
    unsigned short size;            /* sizeof(struct vdd_reg)            */
    char           name[9];         /* "VCOM"                            */
    unsigned char  flags;           /* VDDF_*                            */
    vdd_ptr        io_off;          /* Ports: VDD_IN/VDD_OUT, 0 = keine   */
    vdd_ptr        int_off;         /* Interrupts aus ints[]             */
    vdd_ptr        ev_off;          /* Ereignisse VDD_EV_*               */
    unsigned char  ints[VDD_NINT];  /* Vektoren (0 = frei)               */
    vdd_ptr        tick_off;        /* Takt (VS_TICK), 0 = keiner         */
};
#define VDDF_ANYPORT    0x01        /* io_off fuer jeden Port, den der
                                       Kernel nicht selbst behandelt (das
                                       Modul prueft und meldet VDD_NOTMINE) */
#define VDDF_VCGA       0x02        /* Grafikmodul fuer CGA (VCGA.SYS)    */
#define VDDF_VEGA       0x04        /* Grafikmodul fuer EGA (VEGA.SYS)    */
#define VDDF_WORDIO     0x08        /* 6.7: Wortzugriffe auf Ports unter
                                       400h als VDD_INW/VDD_OUTW (statt
                                       zweier Bytes) und INS/OUTS der Box
                                       als VDD_INSB..VDD_OUTSW an io_off
                                       (Datenport der NE2000)            */
/* Grafikmodul: die Register von CGA und EGA kann man nicht lesen. Hat
   eine Box Rohgrafik (eigener BIOS-Modus), bleiben die Ports 3B0h-3DFh
   gesperrt; jeder Zugriff kommt an io_off (flags Bit 0 = vorn: an die
   Karte durchreichen, sonst nur mitschreiben). Beim Wegschalten fragt
   der Kernel den Stand ab (VDD_EV_VSAVE -> VS_VREGS), beim Zurueckholen
   schreibt das Modul ihn in die Karte (VDD_EV_VREST). Die VGA bleibt
   Sache des Kernels. */

/* Aufruf des Kernels an das Modul */
struct vdd_call {
    unsigned short fn;              /* VDD_IN, VDD_OUT, VDD_INT, VDD_EV_* */
    unsigned short task;            /* Box (Task)                        */
    unsigned short port;            /* IN/OUT: Port; INT: Vektor         */
    unsigned short val;             /* OUT: Wert; Rueckgabe IN: Wert     */
    unsigned short ax, bx, cx, dx;  /* INT: Register der Box (ein/aus)   */
    unsigned short si, di, ds, es;
    unsigned short flags;           /* INT: FLAGS der Box (CF = Bit 0);
                                       IN/OUT: Bit 0 = Box vorn, Bit 1 =
                                       Grafikport einer Box mit Rohgrafik */
    unsigned short cs, ip, ss, sp;  /* INT: Ruecksprung bzw. Stapel der
                                       Box (ein/aus; EMS 55h/56h)        */
};
#define VDD_IN          1           /* -> AX = Wert, VDD_NOTMINE        */
#define VDD_OUT         2           /* -> 0, VDD_NOTMINE                */
#define VDD_INT         3           /* -> 0 erledigt (Register in der
                                          Struktur), VDD_NOTMINE weiter  */
#define VDD_INW         4           /* Port ueber 3FFh als Wort (EMU8000) */
#define VDD_OUTW        5
#define VDD_TICK        6           /* Takt: mit IF an, im Zusammenhang
                                       der Box (current), vor der Rueckkehr */
#define VDD_CBQ         7           /* Rueckruf (VS_CBARM) an int_off: val 0
                                       nachsehen, 1 nehmen -> 0 mit den
                                       Registern ax..di, VDD_NOTMINE nichts */
#define VDD_INSB        8           /* 6.7, VDDF_WORDIO: REP INS/OUTS der */
#define VDD_INSW        9           /* Box, val = Anzahl Bytes bzw. Worte, */
#define VDD_OUTSB       10          /* Puffer ds:si (Kernelstapel) -> 0,  */
#define VDD_OUTSW       11          /* VDD_NOTMINE: einzeln weiter       */
#define VDD_EV_DESTROY  0x10        /* Box endet (Handles schliessen)    */
#define VDD_EV_PARK     0x11        /* Box wird geparkt (Programmende)   */
#define VDD_EV_CREATE   0x12        /* Box angelegt (Zustand zuruecksetzen) */
#define VDD_EV_BG       0x13        /* Box nicht mehr vorn: Hardware, die
                                       das Modul ihr gab (VS_FGRES), zurueck */
#define VDD_EV_RESUME   0x14        /* Box war eingefroren und laeuft
                                       weiter (Pause nicht nachholen)    */
#define VDD_EV_PMHOOK   0x15        /* DPMI 0205h: val = Vektor          */
#define VDD_EV_PMEND    0x16        /* DPMI-Programm zu Ende             */
#define VDD_EV_VSAVE    0x17        /* Grafikmodul: Stand per VS_VREGS    */
#define VDD_EV_VREST    0x18        /* Grafikmodul: Stand in die Karte    */
#define VDD_EV_PROG     0x19        /* neues Programm in der Box (BOXSHELL
                                       INT E0h 00h): Treiber zuruecksetzen */
/* VDD_INT: val Bit 0 = Aufruf kam aus dem PM ohne Uebersetzung (ES ist
   der Host-Bereich des DPMI-Programms, keine Real-Mode-Adresse) */
#define VDD_NOTMINE     0xFFFF

/* Dienste des Kernels fuer das Modul (DH_VDDSVC) */
struct vdd_svc {
    unsigned short fn;              /* VS_*                              */
    unsigned short task;
    unsigned long  lin;             /* VS_RD/VS_WR: Adresse in der Box   */
    unsigned short ffn;             /* VS_FAPI: FAPI-Funktion            */
    vdd_ptr        a1, a2, a3;      /* VS_FAPI: Argumente (BX, CX, DX)   */
    vdd_ptr        buf;             /* Puffer im DS des Moduls           */
    unsigned short len;             /* seine Laenge (VS_FAPI hoechstens  */
                                    /* VDD_FBUF)                         */
    unsigned short pa;              /* VS_FAPI: welches Argument (1-3)
                                       auf den Puffer zeigt, 0 = keins  */
    unsigned long  lin2;            /* VS_COPY: Ziel                     */
    unsigned short ty1, ty2;        /* VS_COPY: Art von lin/lin2 (VA_*)  */
};
#define VA_BOX          0           /* lineare Adresse der Box (< 4 MB)  */
#define VA_PHYS         1           /* physische Adresse (Seiten aus VS_PGALLOC) */
#define VA_MOD          2           /* Offset im DS des Moduls           */
#define VA_VMEM         3           /* 6.7: Byte im Modulbereich (VS_VRES) */
#define VS_RD           1           /* len Byte Box-Speicher -> buf      */
#define VS_WR           2           /* buf -> Box-Speicher               */
#define VS_FAPI         3           /* FAPI ffn(a1..a3) im Namen der Box, mit
                                       Kernelsperre; Zeiger-Argument =
                                       buf (len Byte, kopiert hin und
                                       zurueck) -> AX wie die FAPI      */
#define VDD_FBUF        128
/* nur im Zusammenhang der Box (task = current; Ports, Takt):          */
#define VS_IRQ          4           /* a1 = Leitung 2-7: virtueller IRQ  ->
                                       0, 1 = ruht (kein Handler, verworfen) */
#define VS_VECDEF       5           /* -> Bit n: Vektor von IRQ n (0-7)
                                       steht im Real Mode auf dem Stummel;
                                       Bit 8+n: im PM eingehaengt (DPMI) */
#define VS_TICK         6           /* a1 = 0 aus, 1 je Takt, 2 je Takt und
                                       beim naechsten Ruecksprung        */
#define VS_IOPERM       7           /* Ports a1..a1+a2-1 (unter 3E0h) in der
                                       I/O-Bitmap: a3 = 1 frei, 0 Falle  */
#define VS_FGRES        8           /* Modul gab der Box Hardware: beim
                                       Wechsel nach hinten kommt VDD_EV_BG */
#define VS_AUD          9           /* Audio-FAPI ffn(a1, a2), Puffer im DS
                                       des Moduls (a1 Offset) -> AX; ffn
                                       FFh/FEh: Box nimmt/gibt den OPL,
                                       FAPI-Programme mit FM (auch ohne
                                       current) */
#define VS_HK           10          /* -> Schalter aus DOSBOX.INI (HK_*)  */
/* Speicher (wie VDHAllocPages/VDHMapPages bei OS/2):                  */
#define VS_PGALLOC      11          /* a1 Seiten am Stueck (4 KB) -> lin =
                                       erste Seitennummer, AX 0/FFFFh;
                                       zaehlt als Speicher der Boxen     */
#define VS_PGFREE       12          /* lin = erste Seite, a1 Seiten       */
#define VS_MAP          13          /* Box-Seiten a1..a1+a2-1 (nur C0h-EFh,
                                       nie eigene Seiten der Box) -> Seiten
                                       ab lin, lin = 0: Ersatzseite       */
#define VS_COPY         14          /* len Byte lin (ty1) -> lin2 (ty2)   */
#define VS_INFO         15          /* a1 = VI_*                          */
#define VI_EMSFRAME     0           /* -> erste Seite des EMS-Rahmens, 0 */
#define VI_EMSLIM       1           /* -> EMS_MEMORY_LIMIT (16 KB) + 1, 0 */
#define VI_FREE16       2           /* -> verfuegbarer Speicher in 16 KB  */
#define VI_ROOM16       4           /* 6.7: -> was VS_VRES noch zusagt, in
                                       16 KB (RAM + freie Auslagerungsdatei) */
#define VI_VIDEO        3           /* -> Grafikklasse: 0 MDA, 1 CGA, 2 EGA,
                                          3 VGA (task beliebig)          */
#define VS_VREGS        16          /* VDD_EV_VSAVE: len (bis 64) Byte buf
                                       = Register wie die VGA-Tabellen (Misc,
                                       SEQ 0-4, CRTC 0-24, GC 0-8, ATC 0-20) */
#define VS_MOUSE        17          /* Maus der Sitzung der Box, a1 = VM_*: */
#define VM_OPEN         0           /* -> Tasten (0 = keine Maus)        */
#define VM_CLOSE        1
#define VM_DELTA        2           /* -> buf: int dx, dy (Mickeys); 6.10:
                                       mit len >= 8 und AX = 1 dahinter x, y:
                                       der Zeiger steht dort (Text: 8 je Spalte,
                                       16 je Zeile der Sitzung), sonst AX = 0 */
#define VM_READ         3           /* -> buf: Ereignis (8 Byte), AX 1/0  */
#define VM_SHOW         4           /* a2 = 1 Zeiger an, 0 aus           */
#define VM_POS          5           /* Zeiger im Text: a2 Zeile, a3 Spalte */
#define VM_GPOS         7           /* Zeiger in der Grafik: a2, a3 wie INT 33h
                                     * (nur 7.x)                         */
#define VM_INFO         6           /* -> Art << 8 | IRQ (INT 33h 24h), 0 */
#define VS_CBARM        18          /* Rueckruf a1:a2 (Segment:Offset) setzen,
                                       0:0 aus. Der Kernel ruft ihn, wenn die
                                       Box ihn annehmen kann (V86 mit IF an,
                                       aus dem Takt, auch waehrend eines
                                       DPMI-Programms im PM), fragt vorher
                                       das Modul (VDD_CBQ) und kehrt mit RETF
                                       zurueck (wie VDHPushFarCall bei OS/2);
                                       a3 = 1: Art PS/2-BIOS (INT 15h C207h)
                                       - statt der Register ax, bx, cx, dx
                                       als vier Worte auf dem Stapel (ax
                                       zuerst), der Kernel nimmt sie nach
                                       dem RETF wieder herunter         */
#define VS_NBQ          19          /* NetBIOS-Dienst (kernel/nbq.c): a1 =
                                       NBQ_POST: NCB bei lin an den Dienst
                                       (a2 = 1: Box wartet) -> Auftrag,
                                       FFFFh ohne Dienst/voll; NBQ_WAIT:
                                       Auftrag a2 abwarten -> Rueckgabe
                                       (NCB schon zurueckgeschrieben),
                                       FFFFh abgebrochen; NBQ_GONE: Box
                                       endet; NBQ_PROG: neues Programm,
                                       keine POST-Rueckrufe mehr fuer die
                                       Auftraege davor. NBQ_POST: a3 = BX
                                       des Aufrufs (ES:BX fuer POST): ein
                                       Auftrag ohne Warten mit NCB_POST
                                       ruft nach dem Ende die POST-Routine
                                       (ES:BX = NCB, AL = NCB_RETCODE, IF
                                       aus, Ende mit IRET; v86.c, nur aus
                                       dem V86-Modus)                    */
#define NBQ_POST        0
#define NBQ_WAIT        1
#define NBQ_GONE        2
#define NBQ_PROG        3
/* Auslagerbarer Speicher (6.7, kernel/vmem.c): jede Box hat dafuer einen
   eigenen Bereich von 32 MB (8192 Seiten), den nur das Modul sieht. Seiten
   liegen einzeln im Speicher oder in der Auslagerungsdatei; nur was im
   Oberen Speicher eingeblendet ist, wird festgehalten. */
#define VS_VRES         20          /* a1 Seiten ab Seite lin des Bereichs
                                       zusagen -> 0, FFFFh kein Speicher  */
#define VS_VFREE        21          /* a1 Seiten ab lin zurueck          */
#define VS_VMAP         22          /* Box-Seiten a1..a1+a2-1 (wie VS_MAP):
                                       a3 Bit 0: Seiten ab lin des Bereichs
                                       einblenden und festhalten (sonst
                                       Ersatzseite), Bit 1: Seiten ab lin2
                                       loslassen -> 0, FFFFh nicht lesbar
                                       (dann steht dort die Ersatzseite).
                                       Kann schlafen                     */
#define VDD_HK_ADLIB    16          /* ADLIB_COPY=ON                     */

#pragma pack(pop)

#endif

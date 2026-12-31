/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Nachrichten zwischen Gast und VMware (Fusion, Workstation, ESXi)
 * ueber die "Hintertuer" Port 5658h (siehe vmmouse.h), dazu die Uhr des Wirts;
 * gemeinsam fuer 6.x und 7.x. Regeln: hw.h.
 *
 * Ein Kanal hat eine Richtung: RPCI = der Gast schickt einen Befehl und liest
 * die Antwort ("1 ..." gut, "0 ..." nicht), TCLO = der Gast schickt die
 * Antwort auf den letzten Befehl (anfangs nichts) und liest dann den naechsten.
 * Eine Nachricht ist die Laenge und danach je 4 Byte im Register. Der Kanal
 * hat eine Nummer und zwei Geheimzahlen, die bei jedem Auftrag dabei sind.
 * Nach einem Schnappschuss kennt der Wirt den Stand nicht mehr
 * (VMR_CHECKPOINT): die Nachricht von vorn.
 *
 * Nummern und Ablauf nachgelesen in den open-vm-tools (lib/message,
 * lib/rpcIn, services/plugins/timeSync; LGPL-2.1, VMware); eigene Umsetzung.
 * Braucht 32-Bit-Register, auf 5.x (286) bleibt die Datei leer.
 */
#ifndef CHIP_VMRPC_H
#define CHIP_VMRPC_H
#include "hw.h"
#include "vmmouse.h"

#if !defined(__WATCOMC__) || defined(CPU386)

#define VMR_MESSAGE     30              /* Auftrag, oben in ECX die Art   */
#define VMR_OPEN        0
#define VMR_SENDSIZE    1
#define VMR_SENDDATA    2
#define VMR_RECVSIZE    3
#define VMR_RECVDATA    4
#define VMR_RECVDONE    5
#define VMR_CLOSE       6
#define VMR_COOKIE      0x80000000UL    /* bei OPEN: Geheimzahlen nehmen  */

#define VMR_TIME        46              /* -> ESI:EDX Sekunden seit 1970
                                           (UTC), EBX Mikrosekunden       */
/* Zwischenablage nach alter Art, ohne Kanal: je Auftrag ein Wert in EBX, das
   Ergebnis in EAX (Fassung 1, vor den Kanaelen)                            */
#define VMR_PTRPOS      4               /* oben x, unten y; x = -100: die
                                           Maus gehoert dem Wirt          */
#define VMR_SELLEN      6               /* Laenge des Textes vom Wirt     */
#define VMR_SELGET      7               /* die naechsten 4 Byte davon     */
#define VMR_SETLEN      8               /* Laenge des eigenen Textes      */
#define VMR_SELPUT      9               /* die naechsten 4 Byte davon     */

#define VMR_TIMESET     24              /* Uhr steht wieder richtig: der
                                           Wirt holt nichts mehr nach     */
/* oben in ECX danach */
#define VMR_SUCCESS     0x0001
#define VMR_DORECV      0x0002          /* es liegt etwas bereit          */
#define VMR_CHECKPOINT  0x0010

struct vmrpc {
    uint32_t r[6];                      /* EAX, EBX, ECX, EDX, ESI, EDI   */
    uint32_t c1, c2;
    uint16_t id;
    uint8_t  open;
    uint8_t  again;                     /* letzter Fehler: Schnappschuss  */
};

#ifdef __WATCOMC__
void vmr_io(uint32_t *r);
#pragma aux vmr_io = "pushad" "push si" "mov eax,564D5868h" \
    "mov ebx,[si+4]" "mov ecx,[si+8]" "mov edx,[si+12]" "mov edi,[si+20]" \
    "mov esi,[si+16]" "in eax,dx" "push esi" "mov bp,sp" "mov si,[bp+4]" \
    "mov [si],eax" "mov [si+4],ebx" "mov [si+8],ecx" "mov [si+12],edx" \
    "mov [si+20],edi" "pop eax" "mov [si+16],eax" "pop si" "popad" \
    __parm [__si] __modify __exact [];
#else
static inline void vmr_io(uint32_t *r)
{
    __asm__ volatile("inl %%dx, %%eax"
                     : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]), "=S"(r[4]), "=D"(r[5])
                     : "a"(VMM_MAGIC), "b"(r[1]), "c"(r[2]), "d"(r[3]), "S"(r[4]), "D"(r[5])
                     : "memory");
}
#endif

/* ein Schritt auf dem Kanal -> Stand (VMR_*), 0 = abgelehnt              */
static uint16_t vmr_step(struct vmrpc *k, uint8_t art, uint32_t v)
{
    uint16_t st;
    k->r[1] = v;
    k->r[2] = (uint32_t)art << 16 | VMR_MESSAGE;
    k->r[3] = (uint32_t)k->id << 16 | 0x5658;
    k->r[4] = k->c1;
    k->r[5] = k->c2;
    vmr_io(k->r);
    st = (uint16_t)(k->r[2] >> 16);
    k->again = (st & VMR_CHECKPOINT) != 0;
    return (st & VMR_SUCCESS) && !k->again ? st : 0;
}

/* -> 1 = offen. Nur fragen, wenn vmm_here geantwortet hat                 */
static int vmr_open(struct vmrpc *k, uint32_t proto)
{
    k->id = 0;
    k->c1 = k->c2 = 0;
    k->open = 0;
    if (!vmr_step(k, VMR_OPEN, proto | VMR_COOKIE) && !vmr_step(k, VMR_OPEN, proto))
        return 0;
    k->id = (uint16_t)(k->r[3] >> 16);
    k->c1 = k->r[4];
    k->c2 = k->r[5];
    k->open = 1;
    return 1;
}
static void vmr_close(struct vmrpc *k)
{
    if (k->open)
        vmr_step(k, VMR_CLOSE, 0);
    k->open = 0;
}

static int vmr_size(struct vmrpc *k, uint32_t n)
{
    return vmr_step(k, VMR_SENDSIZE, n) != 0;
}
static int vmr_put(struct vmrpc *k, uint32_t v)
{
    return vmr_step(k, VMR_SENDDATA, v) != 0;
}
/* -> 1 = Nachricht, Laenge in k->r[1]; 0 = keine; -1 = Fehler             */
static int vmr_next(struct vmrpc *k)
{
    uint16_t st = vmr_step(k, VMR_RECVSIZE, 0);
    if (!st)
        return -1;
    if (!(st & VMR_DORECV))
        return 0;
    return (uint16_t)(k->r[3] >> 16) == VMR_SENDSIZE ? 1 : -1;
}
/* -> 1 = 4 Byte in k->r[1]                                                */
static int vmr_get(struct vmrpc *k)
{
    return vmr_step(k, VMR_RECVDATA, 1) && (uint16_t)(k->r[3] >> 16) == VMR_SENDDATA;
}
static int vmr_done(struct vmrpc *k)
{
    return vmr_step(k, VMR_RECVDONE, 1) != 0;
}

/* Uhr des Wirts -> 1 = k->r[3] Sekunden (UTC), k->r[1] Mikrosekunden      */
static int vmr_time(struct vmrpc *k)
{
    k->r[1] = k->r[4] = k->r[5] = 0;
    k->r[2] = VMR_TIME;
    k->r[3] = 0x5658;
    vmr_io(k->r);
    return k->r[0] == VMM_MAGIC && !k->r[4] && k->r[3] > 0x5658;
}
static uint32_t vmr_cmd(struct vmrpc *k, uint8_t c, uint32_t v)
{
    k->r[1] = v;
    k->r[4] = k->r[5] = 0;
    k->r[2] = c;
    k->r[3] = 0x5658;
    vmr_io(k->r);
    return k->r[0];
}
static void vmr_timeset(struct vmrpc *k)
{
    k->r[1] = k->r[4] = k->r[5] = 0;
    k->r[2] = VMR_TIMESET;
    k->r[3] = 0x5658;
    vmr_io(k->r);
}

#endif
#endif

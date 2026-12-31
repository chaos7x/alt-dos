/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Mauszeiger einer virtuellen Maschine, der Stellen statt Schritten
 * nennt ("vmmouse": VMware Fusion/Workstation/ESXi, ebenso QEMU und Proxmox),
 * gemeinsam fuer 6.x und 7.x. Regeln: hw.h.
 *
 * Weg: die "Hintertuer" von VMware. Wer im Ring 0 mit EAX = VMXh von Port
 * 5658h liest, spricht mit dem Wirt; ECX ist der Auftrag, alle Register sind
 * Ein- und Ausgabe. Auf einem echten Rechner ist es ein gewoehnliches Lesen
 * von einem Port, den es nicht gibt. Die Maus bleibt am Tastaturcontroller
 * angemeldet: Jedes neue Ereignis kuendigt der Wirt mit einem PS/2-Paket an,
 * dessen Inhalt nicht zaehlt, die Huelle holt die Ereignisse dann mit
 * vmm_next aus der Schlange des Wirts. Solange Stellen gemeldet werden,
 * faengt der Wirt den Zeiger nicht; vmm_off macht daraus wieder eine
 * gewoehnliche PS/2-Maus.
 *
 * Nummern und Ablauf nachgelesen in Linux drivers/input/mouse/vmmouse.c
 * (GPLv2, VMware) und in der Nachbildung von QEMU (hw/i386/vmmouse.c, MIT);
 * eigene Umsetzung. Braucht 32-Bit-Register, auf 5.x (286) bleibt die Datei
 * leer.
 */
#ifndef CHIP_VMMOUSE_H
#define CHIP_VMMOUSE_H
#include "hw.h"

#if !defined(__WATCOMC__) || defined(CPU386)

#define VMM_MAGIC       0x564D5868UL    /* "VMXh"                         */
#define VMM_VERSION     10              /* -> EBX = VMM_MAGIC             */
#define VMM_DATA        39              /* EBX = Worte (hoechstens 4)     */
#define VMM_STATUS      40              /* -> unten Worte in der Schlange,
                                           oben FFFFh = Fehler            */
#define VMM_COMMAND     41
#define VMM_RESTRICT    86              /* 1 = nur Ring 0 darf lesen      */

#define VMM_C_ENABLE    0x45414552UL
#define VMM_C_DISABLE   0x000000F5UL
#define VMM_C_ABS       0x53424152UL
#define VMM_ID          0x3442554AUL    /* erstes Wort nach VMM_C_ENABLE  */

#define VMM_RELATIVE    0x0001          /* obere Haelfte: Schritte        */
#define VMM_LEFT        0x20
#define VMM_RIGHT       0x10
#define VMM_MIDDLE      0x08

struct vmmouse {
    uint32_t r[4];                      /* EAX, EBX, ECX, EDX             */
    /* nach vmm_next */
    uint16_t x, y;                      /* 0-FFFFh vom Bild, bei rel
                                           Schritte (y > 0 nach oben)     */
    int8_t   wheel;                     /* > 0 zum Benutzer hin           */
    uint8_t  buttons;                   /* Bit 0 links, 1 rechts, 2 Mitte */
    uint8_t  rel;
    uint8_t  on;
};

#ifdef __WATCOMC__
/* r im Datensegment (nie auf dem Stapel); PUSHAD: der Uebersetzer weiss
   nichts von den oberen Haelften, der Wirt darf jedes Register aendern   */
void vmm_io(uint32_t *r);
#pragma aux vmm_io = "pushad" "push si" \
    "mov eax,564D5868h" "mov ebx,[si+4]" "mov ecx,[si+8]" "mov edx,5658h" \
    "in eax,dx" "pop si" "mov [si],eax" "mov [si+4],ebx" "mov [si+8],ecx" \
    "mov [si+12],edx" "popad" __parm [__si] __modify __exact [];
/* CPUID 1, ECX Bit 31: laeuft unter einem Hypervisor (sagen alle; echte
   Prozessoren nie). Ohne CPUID (386, frueher 486) 0                      */
uint16_t vmm_guest(void);
#pragma aux vmm_guest = "pushad" "xor si,si" "pushfd" "pop eax" "mov ecx,eax" \
    "xor eax,200000h" "push eax" "popfd" "pushfd" "pop eax" "push ecx" "popfd" \
    "xor eax,ecx" "test eax,200000h" "jz L1" "mov eax,1" 0x0F 0xA2 \
    "shr ecx,31" "mov si,cx" "L1: mov bp,sp" "mov [bp+28],si" "popad" \
    __value [__ax] __modify __exact [__ax];
#else
static inline void vmm_io(uint32_t *r)
{
    __asm__ volatile("inl %%dx, %%eax" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3])
                     : "a"(VMM_MAGIC), "b"(r[1]), "c"(r[2]), "d"(0x5658)
                     : "esi", "edi", "memory");
}
#endif

static uint32_t vmm_cmd(struct vmmouse *k, uint16_t cmd, uint32_t arg)
{
    k->r[1] = arg;
    k->r[2] = cmd;
    vmm_io(k->r);
    return k->r[0];
}

static void vmm_off(struct vmmouse *k)
{
    vmm_cmd(k, VMM_COMMAND, VMM_C_DISABLE);
    k->on = 0;
}

/* Antwortet der Wirt? Nur fragen, wo einer sein kann (vmm_guest, Karten von
   VMware am PCI): auf ISA hoeren manche Karten nur auf zehn Adressbits    */
static int vmm_here(struct vmmouse *k)
{
    uint32_t v = vmm_cmd(k, VMM_VERSION, ~VMM_MAGIC);
    return k->r[1] == VMM_MAGIC && v != 0xFFFFFFFFUL;
}

/* Stellen melden -> 1 = laeuft                                            */
static int vmm_on(struct vmmouse *k)
{
    uint32_t v;
    vmm_cmd(k, VMM_COMMAND, VMM_C_ENABLE);
    v = vmm_cmd(k, VMM_STATUS, 0);
    if (!(uint16_t)v || (uint16_t)(v >> 16) == 0xFFFF ||
        vmm_cmd(k, VMM_DATA, 1) != VMM_ID) {
        vmm_off(k);
        return 0;
    }
    vmm_cmd(k, VMM_RESTRICT, 1);
    vmm_cmd(k, VMM_COMMAND, VMM_C_ABS);
    k->on = 1;
    return 1;
}

/* naechstes Ereignis -> 1 = steht in k, 0 = keins mehr, -1 = Fehler       */
static int vmm_next(struct vmmouse *k)
{
    uint32_t v = vmm_cmd(k, VMM_STATUS, 0);
    uint16_t b;
    if ((uint16_t)(v >> 16) == 0xFFFF || ((uint16_t)v & 3))
        return -1;
    if (!(uint16_t)v)
        return 0;
    v = vmm_cmd(k, VMM_DATA, 4);
    b = (uint16_t)v;
    k->rel = (uint8_t)((uint16_t)(v >> 16) & VMM_RELATIVE);
    k->buttons = (uint8_t)((b & VMM_LEFT ? 1 : 0) | (b & VMM_RIGHT ? 2 : 0) |
                           (b & VMM_MIDDLE ? 4 : 0));
    k->x = (uint16_t)k->r[1];
    k->y = (uint16_t)k->r[2];
    k->wheel = (int8_t)k->r[3];
    return 1;
}

#endif
#endif

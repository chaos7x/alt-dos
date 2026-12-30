/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: gemeinsam fuer ihre Teile (docs/BOX-7X.md)
 *
 * Alles hier laeuft in Ring 3. Was Real-Mode-Code ausfuehrt, steckt allein
 * hinter NK_VCPU und den Registern in struct nk_vcpu. */
#ifndef BOX_H
#define BOX_H
#include "../fapi/lib.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

extern struct nk_vcpu *cpu;
/* Speicher der Box. Er beginnt bei Adresse 0; ueber die Variable haelt der
 * Compiler Zugriffe dort nicht fuer Fehler, und ein anderer Ausfuehrer darf
 * ihn woanders haben. */
extern u8 *volatile box_mem;

static inline u8 *mp(u32 seg, u32 off)
{
    return box_mem + ((seg & 0xFFFF) << 4) + (off & 0xFFFF);
}
#define M8(s, o)    (*mp((s), (o)))
#define M16(s, o)   (*(u16 *)(void *)mp((s), (o)))
#define M32(s, o)   (*(u32 *)(void *)mp((s), (o)))
#define BDA         0x40
#define VBIOS       0xF000

#define REG16(r)    (*(u16 *)(void *)&cpu->r)
#define REG8(r, n)  (((u8 *)(void *)&cpu->r)[n])
#define AX  REG16(eax)
#define AL  REG8(eax, 0)
#define AH  REG8(eax, 1)
#define BX  REG16(ebx)
#define BL  REG8(ebx, 0)
#define BH  REG8(ebx, 1)
#define CX  REG16(ecx)
#define CL  REG8(ecx, 0)
#define CH  REG8(ecx, 1)
#define DX  REG16(edx)
#define DL  REG8(edx, 0)
#define DH  REG8(edx, 1)
#define SI  REG16(esi)
#define DI  REG16(edi)
#define BP  REG16(ebp)
#define DS  ((u16)cpu->ds)
#define ES  ((u16)cpu->es)
#define FL_CF   0x0001UL
#define FL_ZF   0x0040UL
#define FL_IF   0x0200UL

/* main.c */
extern int32_t con;                     /* Konsole */
extern u8 sys_drive;                    /* 0 = A: */
extern char box_args[];                 /* Befehlszeile, CP437 */
extern int box_redir;                   /* Bit i: Handle i umgeleitet */
void box_exit(unsigned rc) __attribute__((noreturn));
void box_int(unsigned n);               /* INT n in der Box ausloesen */
void box_sleep(unsigned ms);            /* bis etwas geschieht, hoechstens ms */
void box_poll(void);                    /* Tasten und Zeit nachsehen */
int  vec_def(unsigned n);               /* Vektor n zeigt noch aufs BIOS */
u32  box_us(void);                      /* laeuft um */
uint64_t box_us64(void);
void box_wantirq(void);                 /* melden, sobald die Box Interrupts erlaubt */

/* bios.c: Ergebnis in den Flags des Aufrufers, FFh = unveraendert */
extern u8 svc_cf, svc_zf;
void bios_init(unsigned kb);
void bios_int(unsigned n);
void scr_update(int all);               /* geaenderte Zeilen zeigen */
void scr_leave(void);                   /* am Ende: Text an CMD */
void scr_enter(void);                   /* und wieder zurueck */
void box_full(int on);
void bda_ticks(unsigned n);
u16  bios_shift(void);
void kb_put(u16 k);                     /* Taste in den BIOS-Puffer */

/* dev.c: Zeitgeber, Interruptcontroller, Tastaturport, Uhr */
void dev_init(void);
u8   port_in(unsigned p);
void port_out(unsigned p, u8 v);
void dev_time(void);                    /* Zeit fortschreiben */
void dev_irqs(void);                    /* faelligen Interrupt zustellen */
int  dev_due(void);                     /* einer wartet */
int  dev_next(int idle);                /* ms bis zum naechsten Takt, -1 = egal */
void dev_eoi(unsigned irq);
void dev_key(u8 sc);                    /* Byte der Tastatur */
int  kbd_room(void);
extern u8 kbd_last;
extern u16 crt_cur;                     /* Cursor der Karte: Zelle */
u32  fat_now(void);                     /* Datum << 16 | Zeit */

/* host.c: INT E0h, dem.c: Dateien */
void box_call(void);
int  mscdex(void);
void path_short(const char *in, char *o, unsigned max);
struct dem_req;
unsigned dem_call(int t, struct dem_req *q);
int  dem_box_init(int t);
unsigned dem_host(unsigned long h);
#endif

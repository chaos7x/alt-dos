/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - kleine HAL: alles, was Prozessor, Interruptsteuerung,
 * Zeitgeber und Seitentabellen kennt, steht hinter diesen Aufrufen
 * (docs/KERNEL-7X.md, "HAL von der ersten Zeile an"). */
#ifndef HAL_H
#define HAL_H

#include <stdint.h>
#include "bootinfo.h"
#include "nkapi.h"
#include "hal_inline.h"
#include "list.h"

/* Prozessor */
void        hal_cpu_init(void);         /* Deskriptoren, Ausnahmen, FPU */
const char *hal_cpu_name(void);         /* fuer die Startmeldung */
void        hal_halt(void) __attribute__((noreturn));
/* In hal_inline.h je Prozessorart, weil jeder kurze Weg sie braucht:
 *   uint32_t hal_irq_save(void)        Interrupts aus, alter Stand
 *   void     hal_irq_restore(uint32_t)
 *   void     hal_irq_enable(void)
 *   int      hal_irqs_on(uint32_t)     waren sie im alten Stand an? */

/* Threads: Stapel mit Schutzseite darunter, Umschalten */
#define HAL_KSTACK  4096
void       *hal_kstack_alloc(void);     /* unterste Adresse, 0 = nichts frei */
void        hal_kstack_free(void *stack);
uint32_t    hal_kstack_tables(void);    /* Seitentabellen dafuer */
uint32_t    hal_thread_init(void *stack, void (*entry)(void));
void        hal_switch(uint32_t *save_sp, uint32_t new_sp);

/* Speicher: RAM liegt linear bei P2V(phys), solange phys < hal_ram_limit() */
void       *hal_p2v(uint32_t phys);
uint32_t    hal_v2p(const void *v);     /* nur fuer Adressen aus hal_p2v */
uint32_t    hal_ram_limit(void);
void        hal_map_ram(const struct bootinfo *bi);  /* nach pmem_init */
void        hal_free_init(void);        /* Startcode an pmem geben */
void        hal_free_image(const void *lo, const void *hi);
uint32_t    hal_table_pages(void);      /* belegte Seitentabellen */

/* Adressraeume der Programme: die unteren 2 GB, darueber ueberall derselbe
 * Kernel. Aufrufe zu einem Adressraum ordnet der Rufer (vm.c). */
struct hal_as {
    struct list node;
    uint32_t dir;
    uint64_t *ldt;                      /* eigene Selektoren oder 0 */
    uint32_t ldt_n;
};
#define HP_W        1                   /* beschreibbar */
#define HP_SHARED   2                   /* gehoert nicht dem Prozess */
#define HP_HIDDEN   4                   /* behalten, aber jeder Zugriff faellt */
#define HP_DEV      8                   /* Register: nichts puffern */
#define HP_WC       16                  /* Bildspeicher: Schreiben sammeln */
uint32_t    hal_as_pages(void);         /* ihre Verzeichnisse und Tabellen */
int         hal_as_init(struct hal_as *as);         /* 0 = kein Speicher */
void        hal_as_free(struct hal_as *as);
void        hal_as_load(struct hal_as *as);         /* 0 = nur Kernel */
int         hal_as_map(struct hal_as *as, uint32_t lin, uint32_t phys,
                       unsigned fl);                /* 0 = kein Speicher */
void        hal_as_trim(struct hal_as *as, uint32_t lin, uint32_t end);
                                        /* leeren Bereich: Tabellen zurueck */
void        hal_as_clear(struct hal_as *as, uint32_t lin);
uint32_t    hal_as_get(struct hal_as *as, uint32_t lin, unsigned *fl);
uint32_t    hal_as_next(struct hal_as *as, uint32_t lin, uint32_t end);
                                        /* naechste belegte Seite oder end */

/* Ring 3 */
struct vcpu;
void        hal_user_switch(struct hal_as *as, void *stack, void *fpu, int v86);
int32_t     hal_vcpu(const uint32_t *a);                 /* NK_VCPU [T] */
void        hal_vcpu_free(struct vcpu *v);
void        hal_enter_user(uint32_t ip, uint32_t sp) __attribute__((noreturn));
int         hal_ucopy(void *d, const void *s, uint32_t n);  /* 0 = gut */
void        hal_fpu_drop(void *fpu);
const char *hal_trap_name(uint32_t vec);
extern uint8_t hal_fpu;                 /* der Prozessor hat eine */

/* Interrupts und Uhr */
void        hal_irq_init(void);         /* Steuerung und Zeitgeber an */
/* Leitung irq gehoert ab jetzt (auch) h. fn laeuft im Interrupt, muss das
 * Geraet zum Schweigen bringen und darf nie warten. Fuer immer. */
struct irqh {
    struct irqh *next;
    void (*fn)(void *arg);
    void *arg;
};
void        hal_irq_attach(unsigned irq, struct irqh *h);
int         hal_irq_mask(unsigned irq, int on);     /* 1 = sperren; vorher gesperrt? */
void        hal_beep(unsigned hz);      /* Lautsprecher, 0 = still */
void        hal_reboot(void) __attribute__((noreturn));
void        hal_acpi_init(uint32_t rsdp);       /* nach hal_map_ram, 0 = suchen */
void        hal_poweroff(void);         /* kehrt zurueck, wenn es nicht geht */
uint32_t    hal_irq_count(void);
uint32_t    hal_timer_loss(void);       /* gemessen, siehe irq.c */

/* Uhr: Schritte seit hal_irq_init, HAL_CLOCK_HZ je Sekunde. hal_timer_set
 * verlangt einen Interrupt (timer_irq) spaetestens zu diesem Zeitpunkt; er
 * darf frueher kommen, und mit ~0 kommt er so selten wie moeglich. */
#define HAL_CLOCK_HZ 1193182UL
uint64_t    hal_clock(void);
/* Rechenzeit messen: nur Unterschiede zaehlen, die Einheit ist die des
 * billigsten Zaehlers, den der Prozessor hat */
uint64_t    hal_cycles(void);           /* Interrupts aus */
uint64_t    hal_cycles_us(uint64_t c);
uint32_t    hal_random(void);           /* RDRAND, 0 = gibt es nicht */
void        hal_timer_set(uint64_t when);
uint32_t    hal_rtc_time(void);         /* Sekunden seit 1970, wie eingestellt */
void        hal_rtc_set(uint32_t t);
unsigned    hal_rtc_second(void);       /* Sekunde der CMOS-Uhr, 0-59 */
static inline uint64_t hal_ms(uint32_t ms)      /* Dauer in Schritten */
{
    return (uint64_t)ms * HAL_CLOCK_HZ / 1000;
}
void        hal_idle(void);             /* bis zum naechsten Interrupt */

/* Bild: Bildspeicher fuer den Kernel einblenden, 0 = geht nicht. Immer nur
 * einer; auch im Startweg vor hal_map_ram */
void       *hal_map_screen(uint32_t phys, uint32_t len);
void        hal_unmap_screen(void);
/* Textmodus der VGA merken und wiederherstellen (x86/vga.c). [T] */
struct hal_vga {
    uint8_t misc, seq[5], crtc[25], gc[9], attr[21], font_h;
    uint8_t pal[768];
};
void        hal_vga_save(struct hal_vga *v, uint8_t *font);
                                        /* 8 KB, je Zeichen 32 Zeilen */
/* Bild eines Programms (NKCI_VGA): Register, neu gegen now, all: alle
 * und den Speicher leeren; ein Stueck Speicher, src
 * im Programm. Interrupts laufen weiter */
void        hal_vga_regs(const struct nk_vga *v, struct nk_vga *now, int all);
int32_t     hal_vga_run(const struct nk_vgarun *r, const struct nk_vga *now);
void        hal_vga_restore(const struct hal_vga *v, const uint8_t *font);
/* Ports der Grafikkarte (NKDI_PORTS) fuer Ring 3: nur dieser Adressraum, 0 =
 * keiner mehr; own = die 16 Ports ab ihrer eigenen BAR, 0 = keine.
 * 0 = kein Speicher. [T] */
int         hal_ports(struct hal_as *as, uint32_t own);
/* Register eines Geraets einblenden, ungepuffert und fuer immer. [T]
 * 0 = kein Platz oder von diesem Prozessor aus nicht erreichbar */
volatile void *hal_map_io(uint64_t phys, uint32_t len);
void        hal_cursor(unsigned pos);
void        hal_debug_write(const char *s, uint32_t n); /* Port E9h, falls da */

#endif

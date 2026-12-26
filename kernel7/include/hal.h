/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - kleine HAL: alles, was Prozessor, Interruptsteuerung,
 * Zeitgeber und Seitentabellen kennt, steht hinter diesen Aufrufen
 * (docs/KERNEL-7X.md, "HAL von der ersten Zeile an"). */
#ifndef HAL_H
#define HAL_H

#include <stdint.h>
#include "bootinfo.h"
#include "hal_inline.h"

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
uint32_t    hal_table_pages(void);      /* belegte Seitentabellen */

/* Interrupts und Uhr */
void        hal_irq_init(void);         /* Steuerung und Zeitgeber an */
uint32_t    hal_irq_count(void);
uint32_t    hal_timer_loss(void);       /* gemessen, siehe irq.c */

/* Uhr: Schritte seit hal_irq_init, HAL_CLOCK_HZ je Sekunde. hal_timer_set
 * verlangt einen Interrupt (timer_irq) spaetestens zu diesem Zeitpunkt; er
 * darf frueher kommen, und mit ~0 kommt er so selten wie moeglich. */
#define HAL_CLOCK_HZ 1193182UL
uint64_t    hal_clock(void);
void        hal_timer_set(uint64_t when);
unsigned    hal_rtc_second(void);       /* Sekunde der CMOS-Uhr, 0-59 */
static inline uint64_t hal_ms(uint32_t ms)      /* Dauer in Schritten */
{
    return (uint64_t)ms * HAL_CLOCK_HZ / 1000;
}
void        hal_idle(void);             /* bis zum naechsten Interrupt */

/* Textbild */
void        hal_cursor(unsigned pos);
void        hal_debug_write(const char *s, uint32_t n); /* Port E9h, falls da */

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - kleine HAL: alles, was Prozessor, Interruptsteuerung,
 * Zeitgeber und Seitentabellen kennt, steht hinter diesen Aufrufen
 * (docs/KERNEL-7X.md, "HAL von der ersten Zeile an"). */
#ifndef HAL_H
#define HAL_H

#include <stdint.h>
#include "bootinfo.h"

/* Prozessor */
void        hal_cpu_init(void);         /* Deskriptoren, Ausnahmen, FPU */
const char *hal_cpu_name(void);         /* fuer die Startmeldung */
void        hal_halt(void) __attribute__((noreturn));
uint32_t    hal_irq_save(void);         /* Interrupts aus, alter Stand */
void        hal_irq_restore(uint32_t);

/* Speicher: RAM liegt linear bei P2V(phys), solange phys < hal_ram_limit() */
void       *hal_p2v(uint32_t phys);
uint32_t    hal_ram_limit(void);
void        hal_map_ram(const struct bootinfo *bi);  /* nach pmem_init */
void        hal_free_init(void);        /* Startcode an pmem geben */
uint32_t    hal_table_pages(void);      /* belegte Seitentabellen */

/* Interrupts und Uhr */
void        hal_irq_init(void);         /* Steuerung und Zeitgeber an */
uint32_t    hal_seconds(void);          /* seit hal_irq_init */
uint32_t    hal_irq_count(void);
void        hal_idle(void);             /* bis zum naechsten Interrupt */

/* Textbild */
void        hal_cursor(unsigned pos);
void        hal_debug_write(const char *s, uint32_t n); /* Port E9h, falls da */

#endif

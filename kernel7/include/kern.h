/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - gemeinsame Definitionen des Kernels. Hier steht nichts, was
 * den Prozessor oder den Rechner kennt: das liegt hinter hal.h. */
#ifndef KERN_H
#define KERN_H

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include "bootinfo.h"
#include "list.h"
#include "atver.h"

/* Startcode: der Speicher geht nach dem Start an die Seitenverwaltung.
 * Danach darf nichts mehr dorthin springen. */
#define __init      __attribute__((section(".init.text"), noinline))
#define __noreturn  __attribute__((noreturn))
#define __printf(a, b) __attribute__((format(printf, a, b)))

/* print.c */
int  kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int  ksnprintf(char *buf, size_t size, const char *fmt, ...) __printf(3, 4);
void kprintf(const char *fmt, ...) __printf(1, 2);

/* cons.c - Textbild: Titelzeile, 23 Zeilen Ausgabe, Statuszeile; oder ein
 * Programm hat alle 25 (NK_CON_SET) */
struct nk_coninfo;
void cons_init(const struct bootinfo *bi);
void cons_write(const char *s, size_t n);
void cons_attr(uint8_t attr);
void cons_status(const char *s);
void cons_print(const char *s, size_t n);       /* Programme: sichtbares Bild */
void cons_info(struct nk_coninfo *i);
void cons_cursor(uint32_t row, uint32_t col, int hidden);
void cons_cells(uint32_t pos, const uint16_t *c, uint32_t n);
void cons_show(void);
int  cons_full(const void *owner, int on);      /* 0 oder NK_E_BUSY, _NOMEM */
void cons_panic(void);          /* Sperren uebergehen: wir halten gleich an */

/* pmem.c - Speicher in 4-KB-Seiten, Adressen physisch */
#define PAGE_SIZE   4096UL
#define PAGE_SHIFT  12
#define NOPAGE      0xFFFFFFFFUL
void     pmem_init(const struct bootinfo *bi, uint32_t limit);
uint32_t page_alloc(void);              /* NOPAGE = nichts mehr frei */
void     page_free(uint32_t phys);
uint32_t pmem_free_pages(void);
uint32_t pmem_total_pages(void);
uint32_t pmem_low_kb(void);             /* RAM im ersten MB, unbenutzt */
uint32_t pmem_map_bytes(void);

/* kmem.c - kleine Objekte, auch aus Interrupts. 0 = kein Speicher. */
struct kcache {                         /* nur .size setzen, Rest 0 */
    uint16_t size;
    uint16_t empty;                     /* Seiten ohne belegtes Stueck */
    struct list partial;                /* Seiten mit freiem Platz */
};
void    *kcache_alloc(struct kcache *c);
void    *kmalloc(size_t n);             /* bis 2.032 Byte */
void     kfree(void *p);                /* fuer beide */
uint32_t kmem_pages(void);

/* main.c */
void kmain(uint32_t magic, uint32_t bi_phys) __noreturn;
void panic(const char *fmt, ...) __printf(1, 2) __noreturn;

/* selftest.c, testsched.c */
void selftest(const char *cmdline);
void test_sched(void);
int32_t program(const char *name, const char *args);

/* Hilfen, die GCC auch von sich aus ruft */
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int   memcmp(const void *a, const void *b, size_t n);
void *memmove(void *d, const void *s, size_t n);
size_t strlen(const char *s);

#endif

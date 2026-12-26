/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pruefungen, nur mit TEST=... in der Befehlszeile (test.sh).
 * MEM und SCHED (testsched.c) laufen durch, die uebrigen enden absichtlich in einer Ausnahme und
 * zeigen, dass der Schutz greift. */
#include "kern.h"
#include "hal.h"
#include "fs.h"

extern char __text[];

/* jede freie Seite belegen, mit ihrer eigenen Adresse fuellen, pruefen */
static void test_mem(void)
{
    uint32_t list = NOPAGE, p, n = 0, bad = 0, before = pmem_free_pages();

    while ((p = page_alloc()) != NOPAGE) {
        uint32_t *v = hal_p2v(p), i;
        v[0] = list;
        for (i = 1; i < 1024; i++)
            v[i] = p + i;
        list = p;
        n++;
    }
    while (list != NOPAGE) {
        uint32_t *v = hal_p2v(list), next = v[0], i;
        for (i = 1; i < 1024; i++)
            if (v[i] != list + i)
                bad++;
        page_free(list);
        list = next;
    }
    kprintf("TEST MEM: %u Seiten, %u Fehler, %s\n", (unsigned)n, (unsigned)bad,
            n == before && pmem_free_pages() == before && !bad
                ? "OK" : "FEHLER");
}

static __attribute__((noinline)) uint32_t dig(uint32_t n)
{
    volatile uint32_t a[64];
    a[n & 63] = n;
    if (n == ~0UL)
        return 0;
    return dig(n + 1) + a[(n + 1) & 63];
}

static int is(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return !*a && !*b;
}

void selftest(const char *cmd)
{
    if (!cmd || memcmp(cmd, "TEST=", 5))
        return;
    cmd += 5;
    if (is(cmd, "MEM"))
        test_mem();
    else if (is(cmd, "BREAK"))
        __asm__ volatile("int3");
    else if (is(cmd, "NULL"))           /* unten ist nichts abgebildet */
        (void)*(volatile uint32_t *)0x1234;
    else if (is(cmd, "TEXT"))           /* Kernelcode ist nur lesbar */
        *(volatile uint8_t *)__text = 0;
    else if (is(cmd, "UD"))
        __asm__ volatile("ud2");
    else if (is(cmd, "STACK"))          /* Schutzseite -> Doppelfehler */
        kprintf("%u", (unsigned)dig(0));
    else if (is(cmd, "SCHED"))
        test_sched();
    else if (is(cmd, "PROC"))
        program("PTEST", "");
    else if (is(cmd, "DISK")) {
        blk_init();
        file_init();
        program("C:/DTEST.ELF", "");
    } else if (is(cmd, "WRITE") || is(cmd, "CRASH")) {
        blk_init();
        file_init();
        program("C:/WTEST.ELF", *cmd == 'C' ? "k" : "");
    }
    kprintf("TEST %s: Ende\n", cmd);
}

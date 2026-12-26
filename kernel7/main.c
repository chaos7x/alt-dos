/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Startweg des Kernels (docs/KERNEL7-START.md)
 *
 * Startet, richtet Schutz und Speicher ein, schreibt Text und startet die
 * ersten Threads und ein Programm in Ring 3. Danach die
 * CMD.EXE von C:, ersatzweise die Befehlszeile prog/shell.c. */
#include "proc.h"
#include "fs.h"

extern char __text[], __init_start[], __init_end[], __end[];

void panic(const char *fmt, ...)
{
    char buf[120];
    va_list ap;
    hal_irq_save();
    va_start(ap, fmt);
    kvsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    cons_panic();
    kprintf("\n*** %s\nSystem angehalten.", buf);
    hal_halt();
}

/* Fehler im Block, bevor es ein Bild gibt: Textbild an der ueblichen Stelle
 * annehmen. Der BIOS-Lader hat es eingestellt, ein UEFI-Lader mit falscher
 * Version waere ohnehin unser eigener. */
static __init const struct bootinfo *check_boot(uint32_t magic, uint32_t phys)
{
    static const struct bootinfo fallback = {
        .vid_addr_lo = 0xB8000, .vid_type = VID_TEXT,
        .vid_width = 80, .vid_height = 25,
    };
    const struct bootinfo *bi = hal_p2v(phys);
    const char *why = 0;
    uint32_t sum = 0, i;

    if (magic != BOOT_MAGIC || (phys & 3) || phys > 0x3F0000 ||
        bi->magic != BOOT_MAGIC)
        why = "kein Übergabeblock";
    else if (bi->version >> 8 != BOOT_VERSION >> 8 ||
             bi->hdr_size < sizeof *bi)
        why = "andere Version des Startladers";
    else if (bi->total_size > 0x10000 || (bi->total_size & 3) ||
             bi->mem_entsize != sizeof(struct boot_mem) ||
             bi->mem_off > bi->total_size || bi->cmd_off >= bi->total_size ||
             bi->mem_off + bi->mem_count * sizeof(struct boot_mem) >
                 bi->total_size)
        why = "Größe stimmt nicht";
    else {
        for (i = 0; i < bi->total_size / 4; i++)
            sum += ((const uint32_t *)bi)[i];
        if (sum)
            why = "Prüfsumme stimmt nicht";
    }
    if (why) {
        cons_init(&fallback);
        panic("Übergabe vom Startlader: %s", why);
    }
    return bi;
}

static __init void show_map(const struct bootinfo *bi)
{
    static const char *const art[] = {
        "?", "RAM", "belegt", "ACPI", "ACPI NVS"
    };
    const struct boot_mem *m =
        (const struct boot_mem *)((const char *)bi + bi->mem_off);
    unsigned n;

    kprintf("Speicherkarte des BIOS:\n");
    for (n = 0; n < bi->mem_count; n++, m++) {
        uint64_t end = (((uint64_t)m->base_hi << 32) | m->base_lo) +
                       (((uint64_t)m->len_hi << 32) | m->len_lo) - 1;
        kprintf("  %02x%08x - %02x%08x  %s\n", (unsigned)m->base_hi,
                (unsigned)m->base_lo, (unsigned)(end >> 32), (unsigned)end,
                art[m->type <= 4 ? m->type : 0]);
    }
}

static __init const char *start(uint32_t magic, uint32_t bi_phys)
{
    const struct bootinfo *bi = check_boot(magic, bi_phys);

    cons_init(bi);
    hal_cpu_init();
    cons_attr(0x0F);
    kprintf("AT-DOS " ATDOS_VER " Kernel, Build " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE
            ")\n");
    cons_attr(0);
    kprintf("Prozessor: %s\n", hal_cpu_name());
    show_map(bi);
    pmem_init(bi, hal_ram_limit());
    hal_map_ram(bi);
    hal_irq_init();
    return bi->cmd_off ? (const char *)bi + bi->cmd_off : 0;
}

/* Statuszeile, einmal je Sekunde */
static void status_thread(void *arg)
{
    (void)arg;
    for (;;) {
        uint64_t now = hal_clock();
        uint32_t s = (uint32_t)(now / HAL_CLOCK_HZ);
        char b[81];
        ksnprintf(b, sizeof b, " Läuft seit %02u:%02u:%02u   %u KB frei  "
                  "%u Threads  %u Wechsel  %u IRQs",
                  (unsigned)(s / 3600), (unsigned)(s / 60 % 60),
                  (unsigned)(s % 60), (unsigned)(pmem_free_pages() * 4),
                  (unsigned)sched_threads, (unsigned)sched_switches,
                  (unsigned)hal_irq_count());
        cons_status(b);
        thread_sleep(1000 - (uint32_t)(now % HAL_CLOCK_HZ * 1000 /
                                       HAL_CLOCK_HZ));
    }
}

/* Mitgeladenes Programm starten und sein Ende abwarten. Liefert den
 * Rueckgabewert, NK_E_*, wenn es nicht startet, -1 nach einem Absturz. */
static int32_t run(const char *name, const char *args, const char *env,
                   uint32_t env_len, void (*started)(void))
{
    struct start s;
    struct process *p;
    int32_t r;

    memset(&s, 0, sizeof s);
    s.name = name;
    s.name_len = strlen(name);
    s.args = args;
    s.args_len = strlen(args);
    s.env = env;
    s.env_len = env_len;
    s.filter = NK_ALLCALLS;
    s.std[0] = &console;
    s.std[1] = &console;
    r = proc_start(&s, &p);
    if (r < 0) {
        kprintf("Programm \"%s\" startet nicht (Fehler %d)\n", name, (int)r);
        return r;
    }
    if (started)
        started();
    wait_one(&p->done, WAIT_FOREVER);
    r = p->info.rc;
    kobj_put(&p->k);
    return r;
}

int32_t program(const char *name, const char *args)
{
    return run(name, args, 0, 0, 0);
}

/* CMD von der Platte. Gibt es keins, die kleine Befehlszeile aus dem
 * Kernelabbild (prog/shell.c); sonst wird deren Speicher frei. Die Umgebung
 * kommt spaeter aus der CONFIG.SYS. */
static void command(void)
{
    static const char env[] = "AUTOCHECK=-\0COMSPEC=C:\\CMD.EXE\0PATH=C:\\DOS;C:\\\0=:=C";
    struct vnode *vn;
    int cmd = !path_open("C:/CMD.EXE", 10, 0, &vn);

    if (cmd)
        file_close(vn, 0);
    for (;;) {
        int32_t r = !cmd ? program("SHELL", "")
            : run("C:/CMD.EXE", "/P", env, sizeof env, proc_free_programs);
        if (r == NK_E_FORMAT)
            cmd = 0;                    /* gehoert zu einer anderen Version */
        else
            kprintf("Der Befehlsinterpreter ist beendet, er startet neu.\n");
        thread_sleep(1000);             /* falls er sofort wieder endet */
    }
}

static void kernel_thread(void *arg)
{
    const char *cmd = arg;
    struct thread *t = thread_create(status_thread, 0, PRIO_LOW, "Status");
    if (t)
        thread_put(t);
    kbd_init();
    if (cmd && *cmd)
        selftest(cmd);
    else {
        blk_init();
        file_init();
        command();
    }
    kprintf("\nBereit. Mehr kann dieser Versuch noch nicht.\n");
}

void kmain(uint32_t magic, uint32_t bi_phys)
{
    const char *cmd = start(magic, bi_phys);

    hal_free_init();
    kprintf("Speicher: %u KB ab 1 MB, davon %u KB frei\n",
            (unsigned)(pmem_total_pages() * 4),
            (unsigned)(pmem_free_pages() * 4));
    kprintf("Kernel: %u KB Code (nur lesbar), %u KB Daten, "
            "%u KB Startcode freigegeben\n",
            (unsigned)(__init_start - __text) >> 10,
            (unsigned)(__end - __init_end) >> 10,
            (unsigned)(__init_end - __init_start) >> 10);
    kprintf("Tabellen: %u KB Seitentabellen, %u Byte Speicherverwaltung\n",
            (unsigned)(hal_table_pages() * 4), (unsigned)pmem_map_bytes());
    kprintf("Kernel ab 80000000h, Paging und Schreibschutz an, "
            "Interrupts laufen.\n");
    kprintf("Uhr: 8254 ohne festen Takt, %u/16 Schritt je Neustart\n",
            (unsigned)hal_timer_loss());
    if (!thread_create(kernel_thread, (void *)cmd, PRIO_NORMAL, "Kernel"))
        panic("Kein Speicher für den ersten Thread");
    /* ab hier ist der Startweg der Leerlauf-Thread */
    for (;;)
        hal_idle();
}

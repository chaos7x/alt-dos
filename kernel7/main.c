/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Startweg des Kernels (docs/KERNEL7-START.md)
 *
 * Startet, richtet Schutz und Speicher ein, schreibt Text und startet die
 * ersten Threads und ein Programm in Ring 3. Danach die
 * CMD.EXE von C:, ersatzweise die Befehlszeile prog/shell.c. */
#include "proc.h"
#include "fs.h"
#include "dev.h"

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
 * annehmen, wenn der Kopf nichts anderes sagt. */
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
             bi->hdr_size < BOOT_HDR_MIN)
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
        cons_init(magic == BOOT_MAGIC && bi->magic == BOOT_MAGIC &&
                  bi->vid_type == VID_LINEAR && bi->total_size <= 0x10000 ?
                  bi : &fallback);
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

    kprintf("Speicherkarte (%s):\n", bi->flags & BOOT_F_UEFI ? "UEFI" : "BIOS");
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
    const struct bootinfo *bi;

    hal_cpu_init();                     /* fb.c fragt, was die CPU kann */
    bi = check_boot(magic, bi_phys);
    cons_init(bi);
    cons_attr(0x0F);
    kprintf("AT-DOS " ATDOS_VER " Kernel, Build " ATDOS_BUILD " (" ATDOS_REV ", " ATDOS_DATE
            ")\n");
    cons_attr(0);
    kprintf("Prozessor: %s\n", hal_cpu_name());
    show_map(bi);
    pmem_init(bi, hal_ram_limit());
    hal_map_ram(bi);
    cons_cache();
    hal_acpi_init(BI_HAS(bi, acpi_rsdp) ? bi->acpi_rsdp : 0);
    hal_irq_init();
    boot_serial = BI_HAS(bi, boot_serial) ? bi->boot_serial : 0;
    boot_cd = (bi->flags & BOOT_F_CD) != 0;
    if (BI_HAS(bi, bios))
        memcpy(boot_geo, bi->bios, sizeof boot_geo);
    if (bi->flags & BOOT_F_BIOS) {
        boot_bios = 1;
        memcpy(bios_port, hal_p2v(0x400), sizeof bios_port);
        kbd_locks(*(volatile uint8_t *)hal_p2v(0x417));     /* NumLock wie im BIOS */
    }
    return bi->cmd_off ? (const char *)bi + bi->cmd_off : 0;
}

#define CONSOLE ((struct kobj *)&cons_first)

/* Programm starten; std: die erste Sitzung, nichts oder der Bildschirm */
static int32_t begin_image(const char *name, const char *args,
                           struct kobj *std, const void *image, uint32_t size,
                           struct process **p)
{
    struct start s;

    memset(&s, 0, sizeof s);
    s.name = name;
    s.name_len = strlen(name);
    s.args = args;
    s.args_len = strlen(args);
    s.env = boot_env;
    s.env_len = boot_env_len;
    s.filter = NK_ALLCALLS;
    s.image = image;
    s.image_size = size;
    s.std[0] = std;
    s.std[1] = std;
    s.std[2] = std;
    if (std == CONSOLE)
        s.con = &cons_first;
    else if (std == &screen)
        s.prio = PRIO_RT - 1;           /* schlaeft fast immer, muss aber */
    s.fixed = std != &nulldev;          /* an die Reihe kommen */
    return proc_start(&s, p);
}
static int32_t begin(const char *name, const char *args, struct kobj *std,
                     struct process **p)
{
    return begin_image(name, args, std, 0, 0, p);
}

/* Konsolendienst: Titel, Status, Liste der Sitzungen. Ohne ihn geht alles
 * andere weiter; stuerzt er ab, kommt er hoechstens dreimal wieder. */
static struct process *host;
static uint8_t host_tries;
static int32_t launch(const char *cmd, int utf, struct kobj *std,
                      struct process **p);
static void start_host(void)
{
    if (host)
        kobj_put(&host->k);
    host = 0;
    if (host_tries++ < 4 && launch("CONHOST.EXE", 0, &screen, &host))
        kprintf("CONHOST.EXE startet nicht: ohne Titel und Sitzungsliste\n");
}

static int32_t finish(struct process *p)
{
    int32_t r;
    for (;;) {
        struct waitobj *o[2] = { &p->done, host ? &host->done : 0 };
        if (!wait_many(o, host ? 2 : 1, 0, WAIT_FOREVER))
            break;
        start_host();
    }
    r = p->info.rc;
    kobj_put(&p->k);
    return r;
}

/* Mitgeladenes Programm starten und sein Ende abwarten. Liefert den
 * Rueckgabewert, NK_E_*, wenn es nicht startet, -1 nach einem Absturz. */
int32_t program(const char *name, const char *args)
{
    struct process *p;
    int32_t r = begin(name, args, CONSOLE, &p);
    if (r < 0) {
        kprintf("Programm \"%s\" startet nicht (Fehler %d)\n", name, (int)r);
        return r;
    }
    return finish(p);
}

int32_t run_image(const char *name, const char *args, const void *lo,
                  uint32_t size)
{
    struct process *p;
    int32_t r = begin_image(name, args, CONSOLE, lo, size, &p);
    return r < 0 ? r : finish(p);
}

/* Befehl aus der CONFIG.SYS (utf: schon UTF-8). Ohne Pfad gesucht wie in der
 * 6.x: Stamm, \DOS, \DOS\SYSTEM */
static int32_t launch(const char *cmd, int utf, struct kobj *std,
                      struct process **p)
{
    static const char *const dir[] = { "C:/", "C:/DOS/", "C:/DOS/SYSTEM/" };
    char *b = kmalloc(1016), *args;
    uint32_t n = 0, i, k;
    int32_t r = NK_E_NOTFOUND;
    int pfad = 0;

    if (!b)
        return NK_E_NOMEM;
    while (cmd[n] && cmd[n] != ' ') {
        pfad |= cmd[n] == '\\' || cmd[n] == '/' || cmd[n] == ':';
        n++;
    }
    for (i = 0; r == NK_E_NOTFOUND && i < (pfad ? 1 : 3); i++) {
        const char *q = pfad && cmd[1] == ':' ? "" : pfad ? "C:" : dir[i];
        k = strlen(q);
        memcpy(b, q, k);
        for (q = cmd; q < cmd + n && k < 400; q++)
            k += utf ? (b[k] = *q, 1) : utf8_put(b + k, cp437_uni((uint8_t)*q));
        b[k++] = 0;
        args = b + k;
        while (*q == ' ')
            q++;
        for (k = 0; *q && k < NK_ARGMAX - 3; q++)
            k += utf ? (args[k] = *q, 1)
                     : utf8_put(args + k, cp437_uni((uint8_t)*q));
        args[k] = 0;
        r = begin(b, args, std, p);
    }
    kfree(b);
    return r;
}

/* Start zu Ende bringen: CONFIG.SYS, Dienste, Befehlsinterpreter. Startet
 * der eingetragene nicht, CMD.EXE; ohne Platte die kleine Befehlszeile aus dem
 * Kernelabbild (prog/shell.c), sonst wird deren Speicher frei. */
static void command(void)
{
    static const char cmd[] = "CMD.EXE /P";
    struct bootcfg *c = volumes[2] ? kmalloc(sizeof *c) : 0;
    struct process *p;
    const char *sh, *q;
    unsigned i;
    int32_t r;

    if (!c || !config_sys(c)) {
        for (;; thread_sleep(1000))
            program("SHELL", "");
    }
    config_check(c);
    start_host();
    for (i = 0; (q = config_run(i)) != 0; i++) {
        r = launch(q, 1, &nulldev, &p);
        kprintf("RUN=%s%s\n", q, r ? ": startet nicht" : "");
        if (!r)
            kobj_put(&p->k);
    }
    quiet = 1;
    for (sh = c->shell;;) {
        r = launch(sh, 0, CONSOLE, &p);
        if (!r) {
            proc_free_programs();
            finish(p);
            kprintf("Der Befehlsinterpreter ist beendet, er startet neu.\n");
        } else if (sh != cmd) {
            kprintf("PROTSHELL=%s startet nicht (Fehler %d)\n", sh, (int)r);
            sh = cmd;
            continue;
        } else
            program("SHELL", "");       /* gibt es nur, wenn CMD nie lief */
        thread_sleep(1000);             /* falls er sofort wieder endet */
    }
}

static void kernel_thread(void *arg)
{
    const char *cmd = arg;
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

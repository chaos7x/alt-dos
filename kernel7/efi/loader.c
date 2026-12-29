/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Startlader fuer Rechner mit UEFI (\EFI\BOOT\BOOTX64.EFI)
 *
 * Holt denselben Kernel wie der BIOS-Start aus ATDOS.SYS: zuerst von der
 * Partition, auf der er selbst liegt, sonst von der ersten, die eine hat.
 * Er fuellt den Uebergabeblock (include/bootinfo.h), solange die Dienste
 * der Firmware laufen, beendet sie und wechselt nach 32 Bit (jump.asm).
 * Danach ist nichts mehr von ihm im Speicher belegt: Block und jump.asm
 * liegen unter 1 MB (vergibt der Kernel nicht), alles andere ist als RAM
 * gemeldet. */
#include "efi.h"
#include "bootinfo.h"

#define MB          0x100000ULL
#define LOW_PAGES   6                   /* struct jump und Stapel, jump.asm, Block */
#define BLOCK_MAX   (4 * 4096)

struct copy { uint32_t to, from, bytes, zero; };
struct jump {                           /* wie J_* in jump.asm */
    uint16_t gdt_limit, gdt_base[4], pad[3];
    uint32_t stack, entry, block, pad2;
    struct copy copy[8];
    uint64_t gdt[3];
};
_Static_assert(__builtin_offsetof(struct jump, stack) == 16, "jump");
_Static_assert(__builtin_offsetof(struct jump, copy) == 32, "jump");

struct elf {
    uint8_t id[16];
    uint16_t type, machine;
    uint32_t ver, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum;
};
struct phdr { uint32_t type, off, va, pa, filesz, memsz, flags, packed; };
#define ELF_PACK 0x4B434150U            /* e_flags: "PACK", mkpack.c */
#define RAW_MAX  (4 * MB)               /* Kernel ausgepackt, ohne BSS */

extern const uint8_t font[256 * 16];
extern const char jump_start[], jump_end[];

static efi_system *st;
static efi_boot *bs;

void *memcpy(void *d, const void *s, uint64_t n)
{
    char *a = d;
    const char *b = s;
    while (n--)
        *a++ = *b++;
    return d;
}

void *memset(void *d, int c, uint64_t n)
{
    char *a = d;
    while (n--)
        *a++ = (char)c;
    return d;
}

static efi_status fail(const uint16_t *why)
{
    st->out->print(st->out, u"AT-DOS 7: ");
    st->out->print(st->out, why);
    st->out->print(st->out, u"\r\n");
    bs->stall(8000000);                 /* lesen lassen, dann macht die */
    return EFI_LOAD_ERROR;              /* Firmware mit dem naechsten weiter */
}

/* Ein Segment auspacken (Aufbau in mkpack.c), 0 = beschaedigt */
static int unpack(const uint8_t *s, uint32_t n, uint8_t *d, uint32_t max)
{
    const uint8_t *e = s + n;
    uint32_t at = 0, l, t, w;

    while (s < e) {
        t = *s++;
        l = t >> 4;
        if (l == 15)
            do {
                if (s >= e)
                    return 0;
                l += w = *s++;
            } while (w == 255);
        if (l > max - at || l > (uint32_t)(e - s))
            return 0;
        while (l--)
            d[at++] = *s++;
        if (s == e)
            return at == max;
        if (e - s < 2)
            return 0;
        w = s[0] | (uint32_t)s[1] << 8;
        s += 2;
        l = t & 15;
        t = w;
        if (l == 15)
            do {
                if (s >= e)
                    return 0;
                l += w = *s++;
            } while (w == 255);
        l += 4;
        if (!t || t > at || l > max - at)
            return 0;
        for (; l; l--, at++)
            d[at] = d[at - t];
    }
    return 0;
}

static int overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m)
{
    return a < b + m && b < a + n;
}

/* Seriennummer aus dem Bootsektor (FAT), 0 = keine */
static uint32_t serial(void *dev, uint32_t *flags)
{
    static const efi_guid g = GUID_BLOCK, gp = GUID_PATH;
    efi_blockio *b;
    uint8_t *p;
    uint32_t r = 0, n;

    if (bs->protocol(dev, &g, (void **)&b) || b->media->block < 512 ||
        bs->alloc_pool(EFI_LOADER_DATA, b->media->block, (void **)&p))
        return 0;
    if (!b->read(b, b->media->id, 0, b->media->block, p))
        memcpy(&r, p + (p[22] | p[23] ? 39 : 67), 4);
    /* von CD: mkiso.py gibt dem Abbild darin die Nummer der ganzen CD. Seine
     * Blockgroesse sagt nichts, manche Firmware zeigt es mit 512 Byte */
    if (!bs->protocol(dev, &gp, (void **)&p))
        for (; p[0] != 0x7F && (n = p[2] | p[3] << 8) >= 4; p += n)
            if (p[0] == 4 && p[1] == 2)
                *flags |= BOOT_F_CD;
    return r;
}

/* ATDOS.SYS von einer Partition lesen; 0 = dort keine */
static const uint8_t *load(void *dev, uint32_t *len, uint32_t *ser,
                           uint32_t *flags)
{
    static const efi_guid g = GUID_FS;
    efi_fs *fs;
    efi_file *root, *f;
    struct sys_head h;
    uint64_t n, at, size;
    const uint8_t *r = 0;

    if (bs->protocol(dev, &g, (void **)&fs) || fs->root(fs, &root))
        return 0;
    if (!root->open(root, &f, u"\\ATDOS.SYS", 1, 0)) {
        n = sizeof h;
        if (!f->seek(f, 4) && !f->read(f, &n, &h) && n == sizeof h &&
            h.magic == SYS_MAGIC && h.elf_off < 0x100000 &&
            h.elf_size < 0x1000000 && h.cmd_off < h.elf_off) {
            size = h.elf_off + h.elf_size;
            at = 4096 * MB - 1;         /* der 32-Bit-Teil liest von hier */
            if (!bs->alloc_pages(EFI_MAX_ADDRESS, EFI_LOADER_DATA,
                                 (size + 4095) >> 12, &at)) {
                n = size;
                if (!f->seek(f, 0) &&
                    !f->read(f, &n, (void *)at) && n == size) {
                    r = (const uint8_t *)at;
                    *len = (uint32_t)size;
                    *ser = serial(dev, flags);
                }
            }
        }
        f->close(f);
    }
    root->close(root);
    return r;
}

/* Lage der 8 Bit einer Farbe in der Maske, 0xFF = kein ganzes Byte */
static uint8_t mask_pos(uint32_t m)
{
    unsigned p = 0;
    while (p < 32 && !(m >> p & 1))
        p++;
    return p <= 24 && m >> p == 0xFF ? (uint8_t)p : 0xFF;
}

/* Bild: die Einstellung der Firmware bleibt, sie passt zum Bildschirm */
static const uint16_t *video(struct bootinfo *bi)
{
    static const efi_guid g = GUID_GOP;
    efi_gop *gop;
    const efi_gop_info *i;

    if (bs->locate(&g, 0, (void **)&gop))
        return u"Die Firmware bietet keine Grafik (GOP).";
    i = gop->mode->info;
    bi->vid_red = 0; bi->vid_green = 8; bi->vid_blue = 16;
    if (i->format == GOP_BGRX) {
        bi->vid_red = 16; bi->vid_blue = 0;
    } else if (i->format == GOP_MASK) {
        bi->vid_red = mask_pos(i->red);
        bi->vid_green = mask_pos(i->green);
        bi->vid_blue = mask_pos(i->blue);
    }
    if (i->format > GOP_MASK || bi->vid_red == 0xFF ||
        bi->vid_green == 0xFF || bi->vid_blue == 0xFF)
        return u"Die Grafik hat keinen linearen Bildspeicher mit 32 Bit je "
               u"Punkt.\r\nIn einer VM hilft die Standard-VGA.";
    if (gop->mode->fb + (uint64_t)i->line * 4 * i->height > 4096 * MB)
        return u"Der Bildspeicher liegt \u00FCber 4 GB, dort kommt der "
               u"32-Bit-Kernel nicht hin.";
    if (i->width < 640 || i->height < 400 || i->width > 0xFFFF ||
        i->height > 0xFFFF)
        return u"Die Grafik braucht mindestens 640 x 400 Punkte.";
    bi->vid_type = VID_LINEAR;
    bi->vid_bpp = 32;
    bi->vid_addr_lo = (uint32_t)gop->mode->fb;
    bi->vid_width = (uint16_t)i->width;
    bi->vid_height = (uint16_t)i->height;
    bi->vid_pitch = i->line * 4;
    return 0;
}

static uint32_t acpi(void)
{
    static const efi_guid g[2] = { GUID_ACPI2, GUID_ACPI1 };
    unsigned k, n;
    for (k = 0; k < 2; k++)
        for (n = 0; n < st->ntables; n++) {
            const uint64_t *a = (const uint64_t *)&st->tables[n].g;
            const uint64_t *b = (const uint64_t *)&g[k];
            uint64_t p = (uint64_t)st->tables[n].p;
            if (a[0] == b[0] && a[1] == b[1] && p < 4096 * MB)
                return (uint32_t)p;
        }
    return 0;
}

/* Speicherkarte wie E820h: sortiert, Nachbarn gleicher Art zusammengefasst,
 * 0 = zu viele Eintraege. Mit den Diensten der Firmware enden auch ihre
 * Boot-Bereiche und werden RAM. */
static unsigned mem_map(struct boot_mem *m, unsigned max, const char *map,
                        uint64_t size, uint64_t entry)
{
    uint64_t at = 0, best = 0, end = 0, b, e;
    unsigned n = 0, last = 0;

    for (;;) {
        const efi_mem *d = 0, *x;
        uint32_t t;
        uint64_t i;
        for (i = 0; i + entry <= size; i += entry) {
            x = (const efi_mem *)(map + i);
            if (x->pages && x->phys >= at && (!d || x->phys < best)) {
                d = x;
                best = x->phys;
            }
        }
        if (!d)
            return n;
        b = d->phys;
        e = b + (d->pages << 12);
        at = b + 1;
        t = d->type == EFI_LOADER_CODE || d->type == EFI_LOADER_DATA ||
            d->type == EFI_BOOT_CODE || d->type == EFI_BOOT_DATA ||
            d->type == EFI_FREE ? MEM_RAM :
            d->type == EFI_ACPI ? MEM_ACPI :
            d->type == EFI_ACPI_NVS ? MEM_NVS : MEM_RESERVED;
        if (n && t == last && b == end) {
            m--;
            b = (uint64_t)m->base_hi << 32 | m->base_lo;
        } else if (n++ == max)
            return 0;
        m->base_lo = (uint32_t)b;
        m->base_hi = (uint32_t)(b >> 32);
        m->len_lo = (uint32_t)(e - b);
        m->len_hi = (uint32_t)((e - b) >> 32);
        m->type = last = t;
        m++;
        end = e;
    }
}

efi_status efi_main(void *image, efi_system *sys)
{
    static const efi_guid gi = GUID_IMAGE, gf = GUID_FS;
    efi_image *me;
    const uint8_t *sysf = 0;
    const struct elf *elf;
    const struct phdr *ph;
    struct bootinfo *bi;
    struct jump *j;
    struct boot_mem *m;
    const uint16_t *why;
    const char *cmd;
    char *map, *p;
    void **h;
    uint64_t low, n, i, key, entry, size, cap;
    uint8_t *raw;
    uint32_t used = 0, len = 0, ser = 0, flags = BOOT_F_UEFI, lo = ~0U, hi = 0, sum, ver, segs = 0, max;

    st = sys;
    bs = sys->boot;

    if (!bs->protocol(image, &gi, (void **)&me))
        sysf = load(me->device, &len, &ser, &flags);
    /* Die Firmware hat oft nur das Geraet angebunden, von dem sie startet */
    if (!sysf && !bs->handles(EFI_ALL_HANDLES, 0, 0, &n, &h))
        for (i = 0; i < n; i++)
            bs->connect(h[i], 0, 0, 1);
    if (!sysf && !bs->handles(EFI_BY_PROTOCOL, &gf, 0, &n, &h))
        for (i = 0; i < n && !sysf; i++)
            sysf = load(h[i], &len, &ser, &flags);
    if (!sysf)
        return fail(u"ATDOS.SYS (Version 7) fehlt oder ist nicht lesbar.");

    /* alles, was bis zum Kernel lebt, in einem Stueck unter 1 MB */
    low = 0x9FFFF;
    if (bs->alloc_pages(EFI_MAX_ADDRESS, EFI_LOADER_CODE, LOW_PAGES, &low))
        return fail(u"Kein Speicher unter 1 MB frei.");
    memset((void *)low, 0, LOW_PAGES * 4096);
    j = (struct jump *)low;
    memcpy((void *)(low + 4096), jump_start, (uint64_t)(jump_end - jump_start));
    bi = (struct bootinfo *)(low + 2 * 4096);

    /* Kernel pruefen und die Kopierliste anlegen */
    elf = (const struct elf *)(sysf + ((const struct sys_head *)(sysf + 4))->elf_off);
    max = len - (uint32_t)((const uint8_t *)elf - sysf);
    if (*(const uint32_t *)elf->id != 0x464C457F || elf->type != 2 ||
        elf->machine != 3 || elf->flags != ELF_PACK || elf->phentsize != sizeof *ph ||
        elf->phoff + elf->phnum * sizeof *ph > max)
        return fail(u"ATDOS.SYS: Der Kernel ist besch\u00E4digt.");
    /* ausgepackt wird hier, an seinen Platz kommt er erst ohne die Firmware */
    n = 4096 * MB - 1;
    if (bs->alloc_pages(EFI_MAX_ADDRESS, EFI_LOADER_DATA, RAW_MAX >> 12, &n))
        return fail(u"Kein Speicher zum Auspacken von ATDOS.SYS.");
    raw = (uint8_t *)n;
    ph = (const struct phdr *)((const uint8_t *)elf + elf->phoff);
    for (i = 0; i < elf->phnum; i++, ph++) {
        struct copy *c = &j->copy[segs];
        if (ph->type != 1 || !ph->memsz)
            continue;
        if (ph->pa < MB || ph->memsz > 3 * MB || ph->filesz > ph->memsz ||
            ph->off > max || ph->packed > max - ph->off || ++segs > 7 ||
            ph->filesz > RAW_MAX - used ||
            (ph->filesz && !unpack((const uint8_t *)elf + ph->off, ph->packed,
                                   raw + used, ph->filesz)))
            return fail(u"ATDOS.SYS: Der Kernel ist besch\u00E4digt.");
        c->to = ph->pa;
        c->from = (uint32_t)(uint64_t)raw + used;
        used += ph->filesz;
        c->bytes = ph->filesz;
        c->zero = ph->memsz - ph->filesz;
        if (ph->pa < lo)
            lo = ph->pa;
        if (ph->pa + ph->memsz > hi)
            hi = ph->pa + ph->memsz;
    }
    if (overlap((uint64_t)raw, RAW_MAX, lo, hi - lo))
        return fail(u"Kein Platz zum Laden von ATDOS.SYS.");

    j->gdt[1] = 0x00CF9A000000FFFFULL;  /* 08h Code, 10h Daten: flach, 4 GB */
    j->gdt[2] = 0x00CF92000000FFFFULL;
    j->gdt_limit = sizeof j->gdt - 1;
    entry = (uint64_t)j->gdt;
    memcpy(j->gdt_base, &entry, sizeof entry);
    j->stack = (uint32_t)low + 4096;
    j->entry = elf->entry;
    j->block = (uint32_t)(uint64_t)bi;

    bi->magic = BOOT_MAGIC;
    bi->version = BOOT_VERSION;
    bi->hdr_size = sizeof *bi;
    bi->flags = flags;
    bi->kernel_lo = lo;
    bi->kernel_hi = hi;
    bi->acpi_rsdp = acpi();
    bi->boot_serial = ser;
    if ((why = video(bi)))
        return fail(why);
    p = (char *)(bi + 1);
    bi->font_off = sizeof *bi;
    bi->font_h = 16;
    memcpy(p, font, sizeof font);
    p += sizeof font;
    cmd = (const char *)sysf + ((const struct sys_head *)(sysf + 4))->cmd_off;
    bi->cmd_off = (uint32_t)(p - (char *)bi);
    for (i = 0; i < 255 && cmd[i]; i++)
        *p++ = cmd[i];
    p = (char *)(((uint64_t)p + 4) & ~3ULL);    /* mit der 0 am Ende */
    bi->mem_off = (uint32_t)(p - (char *)bi);
    bi->mem_entsize = sizeof *m;
    m = (struct boot_mem *)p;

    /* Die Karte gilt nur, bis jemand Speicher belegt: Platz mit Reserve,
     * danach nichts mehr aufrufen. Kommt etwas dazwischen, noch einmal. */
    size = 0;
    bs->memory_map(&size, 0, &key, &entry, &ver);
    cap = size + 16 * entry;
    if (bs->alloc_pool(EFI_LOADER_DATA, cap, (void **)&map))
        return fail(u"Kein Speicher f\u00FCr die Speicherkarte.");
    for (i = 0; ; i++) {
        size = cap;
        if (i == 8 || bs->memory_map(&size, map, &key, &entry, &ver))
            return fail(u"Die Firmware gibt den Rechner nicht frei.");
        bi->mem_count = (uint16_t)mem_map(m,
            (unsigned)((BLOCK_MAX - bi->mem_off) / sizeof *m), map, size, entry);
        if (!bi->mem_count)
            return fail(u"Die Speicherkarte ist zu lang.");
        for (n = 0; n < bi->mem_count; n++)
            if (m[n].type == MEM_RAM && !m[n].base_hi && m[n].base_lo <= lo &&
                (m[n].len_hi || m[n].len_lo >= hi - m[n].base_lo))
                break;
        if (n == bi->mem_count)
            return fail(u"Der Speicher ab 1 MB ist belegt.");
        if (!bs->exit_boot(image, key))
            break;
    }

    bi->total_size = bi->mem_off + bi->mem_count * (uint32_t)sizeof *m;
    for (sum = 0, i = 0; i < bi->total_size / 4; i++)
        sum += ((const uint32_t *)bi)[i];
    bi->checksum = 0 - sum;
    ((void (*)(struct jump *))(low + 4096))(j);
    return EFI_LOAD_ERROR;              /* kommt nie hierher */
}

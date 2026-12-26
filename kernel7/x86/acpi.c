/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ausschalten ueber ACPI
 *
 * Gelesen werden nur feste Tabellen: RSDP -> RSDT -> FADT (Ports) und aus
 * der DSDT das Paket \_S5 (was "aus" bei diesem Rechner heisst). Den
 * Bytecode fuehrt niemand aus. Der ACPI-Betrieb wird erst beim Ausschalten
 * eingeschaltet: bis dahin bleibt der Rechner, wie die Firmware ihn liess.
 * Fehlt etwas oder passt eine Pruefsumme nicht, bleibt es bei "kann
 * ausgeschaltet werden". */
#include "kern.h"
#include "hal_x86.h"

#define SCI_EN  1
#define SLP_EN  0x2000

static uint16_t pm1a, pm1b, smi;        /* pm1a 0 = nicht moeglich */
static uint8_t enable, typ_a, typ_b;

/* Physischen Speicher lesen, auch ausserhalb der RAM-Abbildung: ueber den
 * Platz der ersten Seite */
static __init void peek(uint32_t phys, void *to, uint32_t n)
{
    extern uint32_t boot_pt[];
    uint32_t old = boot_pt[0], k;
    char *d = to;

    for (; n; n -= k, d += k, phys += k) {
        k = PAGE_SIZE - (phys & (PAGE_SIZE - 1));
        if (k > n)
            k = n;
        boot_pt[0] = (phys & ~(PAGE_SIZE - 1)) | PTE_P;
        invlpg(KBASE);
        memcpy(d, (const char *)P2V(phys & (PAGE_SIZE - 1)), k);
    }
    boot_pt[0] = old;
    invlpg(KBASE);
}

static __init int sum_ok(uint32_t phys, uint32_t n)
{
    uint8_t b[64], s = 0;
    uint32_t k, i;
    for (; n; n -= k, phys += k) {
        k = n < sizeof b ? n : sizeof b;
        peek(phys, b, k);
        for (i = 0; i < k; i++)
            s = (uint8_t)(s + b[i]);
    }
    return s == 0;
}

static __init int is_rsdp(uint32_t p)
{
    uint32_t b[2];
    peek(p, b, 8);
    return b[0] == 0x20445352 && b[1] == 0x20525450 && sum_ok(p, 20);
}                                       /* "RSD PTR " */

/* Laenge der Tabelle, wenn Kennung und Pruefsumme stimmen, sonst 0 */
static __init uint32_t table(uint32_t p, uint32_t sig)
{
    uint32_t h[2];
    peek(p, h, 8);
    return p && h[0] == sig && h[1] >= 36 && h[1] < 0x400000 &&
           sum_ok(p, h[1]) ? h[1] : 0;
}

/* Verfahren wie acpi_off der 6.x (kernel/vesa.c). _S5_, PackageOp, PkgLength, Anzahl, dann zwei Zahlen */
static __init int find_s5(uint32_t dsdt, uint32_t len)
{
    uint8_t b[256 + 16], *q, v[2];
    uint32_t at, i, n;
    unsigned k;

    for (at = 36; at < len; at += 256) {
        n = len - at < sizeof b ? len - at : sizeof b;
        memset(b, 0, sizeof b);
        peek(dsdt + at, b, n);
        for (i = 0; i < 256; i++) {
            q = b + i;
            if (q[0] != '_' || q[1] != 'S' || q[2] != '5' || q[3] != '_' ||
                q[4] != 0x12)
                continue;
            q += 5;
            q += 1 + (*q >> 6);         /* PkgLength */
            if (*q++ < 2)
                continue;
            for (k = 0; k < 2; k++) {
                if (*q == 0x0A)         /* BytePrefix */
                    q++;
                else if (*q > 1)        /* ZeroOp, OneOp */
                    break;
                v[k] = *q++ & 7;
            }
            if (k < 2)
                continue;
            typ_a = v[0];
            typ_b = v[1];
            return 1;
        }
    }
    return 0;
}

__init void hal_acpi_init(uint32_t rsdp)
{
    uint32_t p[2], rsdt[2], n, i, fadt = 0, dsdt[2], v[4], a, b, w = 4;
    uint16_t ebda;

    if (!rsdp) {                        /* BIOS: EBDA, dann ROM */
        peek(0x40E, &ebda, 2);
        a = (uint32_t)ebda << 4;
        if (a >= 0x80000 && a < 0xA0000)
            for (i = 0; i < 1024 && !rsdp; i += 16)
                if (is_rsdp(a + i))
                    rsdp = a + i;
        for (a = 0xE0000; a < 0x100000 && !rsdp; a += 16)
            if (is_rsdp(a))
                rsdp = a;
    } else if (!is_rsdp(rsdp))
        rsdp = 0;
    if (!rsdp)
        return;
    peek(rsdp + 15, v, 1);              /* Fassung */
    peek(rsdp + 16, rsdt, 4);
    n = table(rsdt[0], 0x54445352);     /* "RSDT" */
    if (!n && (v[0] & 0xFF) >= 2) {     /* neue Rechner: nur noch die mit */
        peek(rsdp + 24, rsdt, 8);       /* 64-Bit-Adressen */
        n = rsdt[1] ? 0 : table(rsdt[0], 0x54445358);   /* "XSDT" */
        w = 8;
    }
    p[1] = 0;
    for (i = 36; i + w <= n && !fadt; i += w) {
        peek(rsdt[0] + i, p, w);
        if (!p[1] && table(p[0], 0x50434146))   /* "FACP" */
            fadt = p[0];
    }
    if (!fadt)
        return;
    peek(fadt + 4, &n, 4);
    peek(fadt + 40, dsdt, 4);
    if (!dsdt[0] && n >= 148) {         /* X_DSDT */
        peek(fadt + 140, dsdt, 8);
        if (dsdt[1])
            return;
    }
    peek(fadt + 48, v, 8);              /* SMI_CMD, ACPI_ENABLE */
    peek(fadt + 64, &a, 4);             /* PM1a_CNT_BLK */
    peek(fadt + 68, &b, 4);
    if (!a && n >= 184) {               /* X_PM1a_CNT_BLK, X_PM1b_CNT_BLK */
        peek(fadt + 172, v + 2, 8);     /* Art (1 = Port), Adresse */
        a = (v[2] & 0xFF) == 1 ? v[3] : 0;
        peek(fadt + 184, v + 2, 8);
        b = n >= 196 && (v[2] & 0xFF) == 1 ? v[3] : 0;
    }
    if (!a || a > 0xFFFF || b > 0xFFFF ||
        !(n = table(dsdt[0], 0x54445344)) || !find_s5(dsdt[0], n))    /* "DSDT" */
        return;
    smi = (uint16_t)v[0];
    enable = (uint8_t)v[1];
    pm1b = (uint16_t)b;
    pm1a = (uint16_t)a;
}

void hal_poweroff(void)
{
    uint32_t i;

    if (!pm1a)
        return;
    hal_irq_save();
    if (!(inw(pm1a) & SCI_EN) && smi && enable) {
        outb(smi, enable);
        for (i = 0; i < 3000000 && !(inw(pm1a) & SCI_EN); i++)
            outb(0x80, 0);              /* rund 1 us, zusammen 3 s */
    }
    outw(pm1a, (uint16_t)((inw(pm1a) & ~0x1C00) | typ_a << 10 | SLP_EN));
    if (pm1b)
        outw(pm1b, (uint16_t)((inw(pm1b) & ~0x1C00) | typ_b << 10 | SLP_EN));
    for (i = 0; i < 1000000; i++)
        outb(0x80, 0);
    hal_irq_enable();
}

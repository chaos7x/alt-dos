/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.10 - oberer Speicher der DOS-Boxen: welche Seiten zwischen C8000
 * und EFFFF sind frei (UMB), wo liegt der EMS-Seitenrahmen
 *
 * Bis 6.9 in v86.c (KTEXT3), dort war kein Platz mehr. Liegt mit dem
 * uebrigen Box-Code in KTEXT6 und laeuft einmal mit der ersten Box.
 *
 * Was eine Box ab C8000 sieht, bestimmt allein ihre Seitentabelle. Die ROMs
 * der Steckkarten (Startcode fuer SCSI, Netzstart ...) braucht dort niemand:
 * INT 13h und die uebrigen Vektoren beantwortet der Kernel, seine Treiber
 * sehen den Bereich weiter unveraendert. Passt kein Rahmen in eine freie
 * Luecke (VMware: Karten-ROMs bis CCFF, BIOS ab DC00), liegt er deshalb
 * ueber solchen Seiten (docs/DOSBOX.md „EMS-Rahmen ohne freie Luecke“).
 */
#include "kern.h"
#include "k2.h"

extern unsigned char umb_ok, umb_free[6], ems_frame;    /* v86.c         */
extern unsigned char ems_none;          /* kernel.c: EMS_FRAME_LOCATION= */

#define P0  0xC8                        /* erste Seite ...               */
#define P1  0xF0                        /* ... und die hinter der letzten */
/* Arten der Seiten */
#define U_FREE  0                       /* frei: UMB oder Rahmen         */
#define U_CARD  1                       /* ROM einer Karte (bzw. die leere
                                           Seite dahinter): Rahmen ja     */
#define U_UNK   2                       /* unter E0000, kein ROM, nicht leer */
#define U_HAND  3                       /* BIOS-Bereich ab E0000: nur, wenn
                                           die CONFIG.SYS es verlangt     */
#define U_NEVER 4                       /* Video-BIOS, Daten des SeaBIOS */
#define U_TAIL  9                       /* beim Suchen: hinter einem ROM */

#define rd8_k(i)  (*(unsigned char __far *)MK_FP(SCRATCH, (i)))
#define rd16_k(i) (*(unsigned __far *)MK_FP(SCRATCH, (i)))

static char *hx2(char *o, unsigned v)   /* zwei Hexziffern               */
{
    o[0] = "0123456789ABCDEF"[(v >> 4) & 15];
    o[1] = "0123456789ABCDEF"[v & 15];
    return o + 2;
}

static char *tx(char *o, const char *s)
{
    while (*s)
        *o++ = *s++;
    return o;
}

/* Seiten der Arten lo..hi in [a, e) als Bereiche " C800-CDFF" */
static char *ranges(char *o, char *end, const unsigned char *u, unsigned a,
                    unsigned e, unsigned lo, unsigned hi)
{
    unsigned p, i;
    for (p = a; p < e && o < end; p = i) {
        i = p + 1;
        if (u[p - P0] < lo || u[p - P0] > hi)
            continue;
        while (i < e && u[i - P0] >= lo && u[i - P0] <= hi)
            i++;
        *o++ = ' ';
        o = tx(hx2(o, p), "00-");
        o = tx(hx2(o, i - 1), "FF");
    }
    return o;
}

/* Gehoert das ROM ab a (n * 512 Byte) zur Grafikkarte? SCRATCH steht auf a */
static int is_video(unsigned long a, unsigned n, const unsigned long *vec)
{
    unsigned i;
    if (a < 0xC8000UL)
        return 1;
    i = rd16_k(0x18);                           /* PCI: Klasse 03        */
    if (i && i < 0xFFF0 && rd16_k(i) == 0x4350 && rd16_k(i + 2) == 0x5249 &&
        rd8_k(i + 15) == 3)
        return 1;
    for (i = 0; i < 5; i++)                     /* Vektoren darauf       */
        if (vec[i] >= a && vec[i] < a + ((unsigned long)n << 9))
            return 1;
    return 0;
}

/* Rahmen: eine freie 64-KB-Luecke wie immer, sonst die Lage mit den
   wenigsten unbekannten Seiten und darunter die, die am meisten Karten-ROM
   ueberdeckt (so bleibt am meisten UMB). want = feste Lage, 0 = keine */
static unsigned pick(const unsigned char *u, unsigned want)
{
    unsigned p, i, c, n1, n2, k, best = 0xFFFF, at = 0;
    for (p = P0; p + 16 <= P1; p += 4) {
        if (want && p != want)
            continue;
        for (i = n1 = n2 = 0; i < 16; i++) {
            c = u[p - P0 + i];
            if (c == U_NEVER || (c == U_HAND && !want))
                break;
            if (c == U_CARD)
                n1++;
            else if (c != U_FREE)
                n2++;
        }
        if (i < 16)
            continue;
        k = n1 || n2 ? 100 + n2 * 32 - n1 : 0;
        if (k < best) {
            best = k;
            at = p;
        }
    }
    return at;
}

void __far umb_scan(void)               /* einmal, v86_create bzw. XMS   */
{
    static const unsigned char vn[5] = { 0x10, 0x1F, 0x42, 0x43, 0x6D };
    unsigned char u[P1 - P0];
    unsigned long vec[5], a;
    unsigned p, k, n, i, e, art;
    unsigned char c;
    char m[150], *o = m;

    scratch_map(0, 0x3FF);
    for (i = 0; i < 5; i++)
        vec[i] = ((unsigned long)rd16_k(vn[i] * 4 + 2) << 4) + rd16_k(vn[i] * 4);
    for (i = 0; i < P1 - P0; i++)
        u[i] = U_FREE;
    /* ROMs: 55AA, Groesse * 512, ab C0000 in 2-KB-Schritten */
    for (a = 0xC0000UL; a < 0xF0000UL; a += 2048) {
        scratch_map(a, 0xFFFF);
        if (rd8_k(0) != 0x55 || rd8_k(1) != 0xAA)
            continue;
        n = rd8_k(2);
        art = is_video(a, n, vec) ? U_NEVER : U_CARD;
        p = (unsigned)(a >> 12);
        e = (unsigned)((a + ((unsigned long)n << 9) + 4095) >> 12);
        for (k = 0; k < (n + 7) / 8 + 1; k++, p++) {
            if (p < P0 || p >= P1)
                continue;
            i = p - P0;
            c = (unsigned char)(p >= e ? U_TAIL :
                                art == U_CARD && p >= 0xE0 ? U_HAND : art);
            if (!u[i] || (c != U_TAIL && (u[i] == U_TAIL || u[i] < c)))
                u[i] = c;
        }
    }
    /* SeaBIOS (QEMU, Proxmox) haelt Daten im E-Segment (zonelow, auch
       das SeaVGABIOS beim Moduswechsel) - dort keine UMBs, sonst
       ueberschreiben sich DOS und BIOS gegenseitig */
    scratch_map(0xF0000UL, 0xFFFF);
    for (i = 0; i < 0xFFF8; i++)
        if (rd8_k(i) == 'S' && rd8_k(i + 1) == 'e' && rd8_k(i + 2) == 'a' &&
            rd8_k(i + 3) == 'B' && rd8_k(i + 4) == 'I' && rd8_k(i + 5) == 'O') {
            for (p = 0xE0; p < P1; p++)
                u[p - P0] = U_NEVER;
            break;
        }
    /* der Rest: einfoermige Seiten (00 oder FF) sind leer */
    for (p = P0; p < P1; p++) {
        c = u[p - P0];
        if (c != U_FREE && c != U_TAIL)
            continue;
        scratch_map(PG_LIN(p), 4095);
        n = rd8_k(0);
        i = 0;
        if (n == 0 || n == 0xFF)
            for (; i < 4096 && rd8_k(i) == n; i++)
                ;
        if (i == 4096)
            u[p - P0] = (unsigned char)(c == U_TAIL ? U_CARD : U_FREE);
        else
            u[p - P0] = (unsigned char)(p < 0xE0 ? U_UNK : U_HAND);
        if (!u[p - P0])
            umb_free[(p - P0) >> 3] |= (unsigned char)(1 << ((p - P0) & 7));
    }
    for (i = 0; i < 5; i++)             /* Video-BIOS ohne ROM-Kopf      */
        if (vec[i] >= 0xC8000UL && vec[i] < 0xF0000UL &&
            u[(unsigned)(vec[i] >> 12) - P0] != U_FREE)
            u[(unsigned)(vec[i] >> 12) - P0] = U_NEVER;
    umb_ok = 1;
    if (ems_none == 1)                  /* EMS_FRAME_LOCATION=NONE       */
        return;
    if (ems_none && !(ems_frame = (unsigned char)pick(u, ems_none)))
        o = tx(o, "EMS_FRAME_LOCATION: dort nicht m\x94glich. ");
    if (!ems_frame)
        ems_frame = (unsigned char)pick(u, 0);
    /* DMESG: Lage des Rahmens bzw. warum keiner passt */
    if (ems_frame) {
        o = tx(hx2(tx(o, "EMS-Rahmen "), ems_frame), "00h");
        for (n = i = 0; i < 16; i++)
            n |= u[ems_frame - P0 + i];
        if (n)
            o = ranges(tx(o, ", \x81" "berdeckt"), m + sizeof(m) - 12, u,
                       ems_frame, ems_frame + 16, U_CARD, U_HAND);
    } else
        o = ranges(tx(o, "EMS: kein 64-KB-Rahmen frei, oberer Speicher frei:"),
                   m + sizeof(m) - 12, u, P0, P1, U_FREE, U_FREE);
    *o++ = '\n';
    klog(KDATA, (unsigned)m, (unsigned)(o - m));
}

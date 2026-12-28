/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS - Berichte von USB-Tastaturen und -Maeusen (HID 1.11, HID Usage
 * Tables), fuer 6.x und 7.x. Nur Rechnen, kein Port; Regeln: hw.h,
 * docs/TREIBERKERN.md.
 *
 * Maus: Die Beschreibung (GET_DESCRIPTOR 22h) sagt, an welcher Stelle der
 *   Berichte Tasten, Weg und Rad stehen: hid_parse. So gehen das Rad,
 *   Funkempfaenger, die sich als mehrere Geraete melden, und Zeiger, die
 *   Stellen statt Schritten nennen (usb-tablet von QEMU). hid_report wertet
 *   einen Bericht aus, das Ergebnis steht in m (x, y, wheel, buttons).
 *   Kennt hid_parse nichts: SET_PROTOCOL 0 und hid_boot.
 * Tastatur (Boot-Protokoll, Anhang B): Jeder Bericht nennt alle gedrueckten
 *   Tasten. hid_kput nimmt ihn, hid_knext liefert der Reihe nach, was sich
 *   geaendert hat, als Code Satz 1 wie am 8042.
 */
#ifndef CHIP_HID_H
#define CHIP_HID_H
#include "hw.h"

#define HR_MAX  64                      /* Bytes je Bericht, die zaehlen  */

/* --- Maus --------------------------------------------------------------- */

#define HF_X        0
#define HF_Y        1
#define HF_WHEEL    2
#define HF_B1       3                   /* links, rechts, Mitte           */
#define HF_N        6

struct hid_fld {
    int32_t  min, max;
    uint16_t pos;                       /* erstes Bit im Bericht          */
    uint8_t  size;                      /* Bits, 0 = gibt es nicht        */
    uint8_t  id;                        /* Nummer des Berichts            */
};

struct hid_mouse {
    struct hid_fld f[HF_N];
    uint8_t  ids;                       /* Byte 0 ist die Nummer          */
    uint8_t  at;                        /* meldet Stellen statt Schritten */
    uint8_t  ok;                        /* Feld stand im Bericht          */
    /* nach hid_report */
    uint8_t  buttons;                   /* Bit 0 links, 1 rechts, 2 Mitte */
    int16_t  x, y, wheel;               /* bei at: 0-7FFFh vom Bild       */
};

#define HID_IDS     16                  /* Berichte je Schnittstelle      */
#define HID_STACK   4                   /* Push/Pop                       */
#define HID_USES    16                  /* Nutzungen vor einem Feld       */

struct hid_glob {
    int32_t  min, max;
    uint32_t umax, page, size, count;
    uint8_t  id;
};

/* Platz zum Lesen einer Beschreibung, danach wieder frei */
struct hid_work {
    struct hid_glob g, st[HID_STACK];
    uint32_t lo[HID_USES], hi[HID_USES];
    uint16_t pos[HID_IDS];
    uint8_t  id[HID_IDS];
    uint8_t  nu;
};

static void hid_copy(struct hid_glob *d, const struct hid_glob *s)
{
    uint8_t *a = (uint8_t *)d;
    const uint8_t *b = (const uint8_t *)s;
    uint16_t i;
    for (i = 0; i < sizeof *d; i++)
        a[i] = b[i];
}

/* Nutzung des k-ten Elements; sind es weniger, gilt die letzte weiter */
static uint32_t hid_usage(const struct hid_work *w, uint16_t k)
{
    uint8_t i;
    uint32_t n = k, c;
    for (i = 0; i < w->nu; i++) {
        c = w->hi[i] - w->lo[i];
        if (n <= c)
            return w->lo[i] + n;
        n -= c + 1;
    }
    return i ? w->hi[i - 1] : 0;
}

static uint8_t hid_which(uint32_t u)
{
    return u == 0x10030UL ? HF_X : u == 0x10031UL ? HF_Y :
           u == 0x10038UL ? HF_WHEEL :
           u >= 0x90001UL && u <= 0x90003UL ? (uint8_t)(HF_B1 - 1 + (uint8_t)u) : HF_N;
}

/* Beschreibung d (n Byte) lesen. 1 = ein Zeigegeraet, m ist gefuellt */
static uint8_t hid_parse(struct hid_mouse *m, struct hid_work *w,
                         const HWMEM d, uint16_t n)
{
    struct hid_fld *f;
    uint8_t nst = 0, nrep = 0, depth = 0, mouse = 0, rel = 0, abs = 0;
    uint8_t t, len, r, h;
    uint16_t i = 0, k, pos, size, count;
    uint32_t lo = 0, v;

    for (k = 0; k < sizeof *m; k++)
        ((uint8_t *)m)[k] = 0;
    for (k = 0; k < sizeof *w; k++)
        ((uint8_t *)w)[k] = 0;
    while (i < n) {
        t = d[i++];
        if (t == 0xFE) {                /* langes Element: ueberspringen  */
            if (i < n)
                i += d[i] + 2U;
            continue;
        }
        len = (uint8_t)((t & 3) + ((t & 3) == 3));
        if (len > n - i)
            break;
        for (v = 0, k = len; k; k--)
            v = v << 8 | d[i + k - 1];
        i += len;
        switch (t & 0xFC) {
        case 0x04: w->g.page = v << 16; break;
        case 0x14: case 0x24:           /* kleinster, groesster Wert      */
            if ((t & 0xFC) == 0x24)
                w->g.umax = v;
            if (len == 1 && v & 0x80)
                v |= 0xFFFFFF00UL;
            if (len == 2 && v & 0x8000UL)
                v |= 0xFFFF0000UL;
            if ((t & 0xFC) == 0x24)
                w->g.max = (int32_t)v;
            else
                w->g.min = (int32_t)v;
            break;
        case 0x74: w->g.size = v; break;
        case 0x94: w->g.count = v; break;
        case 0x84: w->g.id = (uint8_t)v; m->ids = 1; break;
        case 0xA4:                      /* Push                           */
            if (nst == HID_STACK)
                return 0;
            hid_copy(&w->st[nst++], &w->g);
            break;
        case 0xB4:                      /* Pop                            */
            if (!nst)
                return 0;
            hid_copy(&w->g, &w->st[--nst]);
            break;
        case 0x08: case 0x18: case 0x28:        /* Nutzung, von, bis      */
            if (len < 4)
                v |= w->g.page;
            if ((t & 0xFC) == 0x18)
                lo = v;
            else if (w->nu < HID_USES) {
                w->lo[w->nu] = (t & 0xFC) == 0x28 && lo <= v ? lo : v;
                w->hi[w->nu++] = v;
            }
            break;
        case 0xA0:                      /* Collection: gilt nur in einer Maus */
            v = hid_usage(w, 0);
            if (!depth++)
                mouse = v == 0x10002UL || v == 0x10001UL;
            w->nu = 0;
            break;
        case 0xC0:
            depth -= depth != 0;
            w->nu = 0;
            break;
        case 0x80:                      /* Input                          */
            for (r = 0; r < nrep && w->id[r] != w->g.id; r++)
                ;
            if (r == nrep) {
                if (r == HID_IDS)
                    return 0;
                w->id[r] = w->g.id;
                nrep++;
            }
            pos = w->pos[r];
            /* ab HR_MAX zaehlt nichts mehr, genauer muss es dann nicht sein */
            size = w->g.size > HR_MAX * 8 ? HR_MAX * 8 + 1 : (uint16_t)w->g.size;
            count = w->g.count > HR_MAX * 8 ? HR_MAX * 8 + 1 : (uint16_t)w->g.count;
            for (k = 0; k < count && pos + size <= HR_MAX * 8; k++, pos += size) {
                if (!mouse || ((uint8_t)v & 3) != 2 || !size || size > 32)
                    continue;
                h = hid_which(hid_usage(w, k));
                f = &m->f[h];
                if (h == HF_N || f->size)
                    continue;
                if (h <= HF_Y) {
                    if ((uint8_t)v & 4)
                        rel++;
                    else
                        abs++;
                }
                f->id = w->g.id;
                f->pos = pos;
                f->size = (uint8_t)size;
                f->min = w->g.min;
                /* 25 FF meint 255, wenn das Kleinste nicht negativ ist */
                f->max = w->g.max < w->g.min && w->g.umax <= 0x7FFFFFFFUL ?
                         (int32_t)w->g.umax : w->g.max;
            }
            w->pos[r] = k < count ? HR_MAX * 8 + 1 : pos;
            w->nu = 0;
            break;
        case 0x90: case 0xB0:           /* Output, Feature                */
            w->nu = 0;
            break;
        }
    }
    m->at = abs == 2;
    return (rel == 2 || abs == 2) && m->f[HF_X].id == m->f[HF_Y].id &&
           m->f[HF_B1].size &&
           (rel || (m->f[HF_X].max > m->f[HF_X].min && m->f[HF_X].min >= 0 &&
                    m->f[HF_Y].max > m->f[HF_Y].min && m->f[HF_Y].min >= 0));
}

/* Feld f aus Bericht b (n Bit); m->ok = 0, wenn es nicht darin steht */
static int32_t hid_get(struct hid_mouse *m, const struct hid_fld *f,
                       const HWMEM b, uint16_t n)
{
    uint32_t v = 0;
    uint16_t p = f->pos + f->size;
    uint8_t i;

    m->ok = f->size && p <= n;
    if (!m->ok)
        return 0;
    for (i = f->size; i; i--) {
        p--;
        v = v << 1 | (b[p >> 3] >> (p & 7) & 1);
        if (i == f->size && v && f->min < 0)
            v = 0xFFFFFFFFUL;           /* Vorzeichen                     */
    }
    return (int32_t)v;
}

static int16_t hid_clip(int32_t v)
{
    return v > 32767 ? 32767 : v < -32767 - 1 ? -32767 - 1 : (int16_t)v;
}

/* Stelle auf 0-7FFFh umrechnen: w * 7FFFh / r, von Hand geteilt */
static int16_t hid_scale(const struct hid_fld *f, int32_t v)
{
    uint32_t w, r = (uint32_t)(f->max - f->min), a = 0;
    uint16_t q = 0;
    uint8_t i;

    if (v < f->min)
        v = f->min;
    if (v > f->max)
        v = f->max;
    w = (uint32_t)(v - f->min);
    if (r == 0x7FFF)
        return (int16_t)w;
    for (; r > 0xFFFF; r >>= 1)
        w >>= 1;
    w = (w << 15) - w;
    for (i = 0; i < 32; i++) {
        a = a << 1 | w >> 31;
        w <<= 1;
        q <<= 1;
        if (a >= r) {
            a -= r;
            q |= 1;
        }
    }
    return (int16_t)q;
}

/* Bericht b (n Byte) auswerten. 0 = geht den Zeiger nichts an */
static uint8_t hid_report(struct hid_mouse *m, const HWMEM b, uint16_t n)
{
    struct hid_fld *f;
    uint8_t id = 0, i, any = 0;
    int32_t v;
    int16_t s;

    if (n > HR_MAX)
        n = HR_MAX;
    if (m->ids) {
        if (!n)
            return 0;
        id = *b++;
        n--;
    }
    m->x = m->y = m->wheel = 0;
    for (i = 0; i < HF_N; i++) {
        f = &m->f[i];
        if (f->id != id)
            continue;
        v = hid_get(m, f, b, n << 3);
        if (!m->ok) {
            if (i <= HF_Y)              /* abgeschnitten, andere Nummer   */
                return 0;
            continue;
        }
        any = 1;
        if (i < HF_B1) {
            s = m->at && i <= HF_Y ? hid_scale(f, v) : hid_clip(v);
            if (i == HF_X)
                m->x = s;
            else if (i == HF_Y)
                m->y = s;
            else
                m->wheel = s;
        } else {
            m->buttons &= (uint8_t)~(1 << (i - HF_B1));
            if (v)
                m->buttons |= (uint8_t)(1 << (i - HF_B1));
        }
    }
    /* Ein Bericht ohne Stelle (nur Tasten) wuerde den Zeiger verschieben */
    return any && !(m->at && m->f[HF_X].id != id);
}

/* Boot-Bericht (HID 1.11, B.2); ein viertes Byte ist bei vielen das Rad */
static uint8_t hid_boot(struct hid_mouse *m, const HWMEM b, uint16_t n)
{
    if (n < 3)
        return 0;
    m->buttons = b[0] & 7;
    m->x = (int8_t)b[1];
    m->y = (int8_t)b[2];
    m->wheel = n == 4 ? (int8_t)b[3] : 0;
    return 1;
}

/* --- Tastatur ----------------------------------------------------------- */

#define HK_UP       0x100               /* losgelassen                    */
#define HK_PAUSE    0x200               /* Pause: E1 1D 45 E1 9D C5       */

struct hid_kbd {
    uint8_t  last[8], now[8];
    uint8_t  step;
    uint8_t  rep;                       /* Code, der wiederholt wird, 0 = keiner */
};

/* Nutzung 04h-65h -> Code Satz 1, Bit 7 = mit E0h davor */
static const uint8_t hid_code[0x62] = {
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23,     /* a-h            */
    0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19,     /* i-p            */
    0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D,     /* q-x            */
    0x15, 0x2C,                                         /* y z            */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,     /* 1-0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39,       /* Enter Esc BS Tab Leer          */
    0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27, 0x28, 0x29, 0x33, 0x34, 0x35,
    0x3A,                               /* Feststell                      */
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, /* F1-F12 */
    0xB7, 0x46, 0x00,                   /* Druck Rollen Pause             */
    0xD2, 0xC7, 0xC9, 0xD3, 0xCF, 0xD1, /* Einfg Pos1 BildAuf Entf Ende BildAb */
    0xCD, 0xCB, 0xD0, 0xC8,             /* rechts links runter hoch       */
    0x45, 0xB5, 0x37, 0x4A, 0x4E, 0x9C, /* Num / * - + Enter              */
    0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x52, 0x53,   /* 1-9 0 , */
    0x56, 0xDD                          /* <> Anwendung                   */
};
/* Umschalttasten (Byte 0, Bit 0..7): Strg Umsch Alt Win links, rechts */
static const uint8_t hid_mod[8] = { 0x1D, 0x2A, 0x38, 0xDB, 0x9D, 0x36, 0xB8, 0xDC };

/* Bericht nehmen (8 Byte). 0 = unbrauchbar, zu viele Tasten auf einmal */
static uint8_t hid_kput(struct hid_kbd *k, const HWMEM r)
{
    uint8_t i;
    if (r[2] == 1)
        return 0;
    for (i = 0; i < 8; i++)
        k->now[i] = r[i];
    k->step = 0;
    return 1;
}

/* als waere alles losgelassen (abgezogen) */
static void hid_knone(struct hid_kbd *k)
{
    uint8_t i;
    for (i = 0; i < 8; i++)
        k->now[i] = 0;
    k->step = 0;
}

static uint8_t hid_khas(const uint8_t *r, uint8_t u)
{
    uint8_t i;
    for (i = 2; i < 8; i++)
        if (r[i] == u)
            return 1;
    return 0;
}

/* naechste Aenderung: Code | HK_UP, HK_PAUSE, 0 = fertig. Danach steht in
   rep, welche Taste wiederholt gehoert (Umschalter nie); bei USB macht das
   der Rechner. IF aus, wenn hid_kput aus einem Interrupt kommen kann */
static uint16_t hid_knext(struct hid_kbd *k)
{
    uint8_t i, u, c;

    while ((i = k->step) < 20) {
        k->step++;
        if (i < 8) {                    /* Umschalttasten                 */
            if ((k->now[0] ^ k->last[0]) >> i & 1)
                return hid_mod[i] | (k->now[0] >> i & 1 ? 0 : HK_UP);
            continue;
        }
        u = i < 14 ? k->last[i - 6] : k->now[i - 12];
        if (u < 4 || u >= 0x66)
            continue;
        c = hid_code[u - 4];
        if (i < 14) {                   /* losgelassen                    */
            if (!c || hid_khas(k->now, u))
                continue;
            if (k->rep == c)
                k->rep = 0;
            return c | HK_UP;
        }
        if (hid_khas(k->last, u))
            continue;
        if (!c)
            return HK_PAUSE;
        if (c != 0x3A && c != 0x45 && c != 0x46)
            k->rep = c;
        return c;
    }
    for (i = 0; i < 8; i++)
        k->last[i] = k->now[i];
    return 0;
}

/* Wiederholung wie an der AT-Tastatur, r = Wert des Befehls F3h: ms bis zur
   ersten und zwischen den naechsten */
static uint16_t hid_kdelay(uint8_t r)
{
    return ((r >> 5 & 3) + 1) * 250;
}

static uint16_t hid_kperiod(uint8_t r)
{
    return (uint16_t)((8 + (r & 7)) << (r >> 3 & 3)) * 25U / 6U;
}

/* Lampen: der 8042 zaehlt Rollen, Num, Feststell, HID Num, Feststell, Rollen */
static uint8_t hid_kleds(uint8_t v)
{
    return (uint8_t)((v >> 1 & 3) | (v & 1) << 2);
}

#endif

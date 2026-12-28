/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Berichte von Maeusen und Zeigegeraeten, siehe hidrep.h */
#include "hidrep.h"

#define IDS     16                      /* Berichte je Schnittstelle */
#define STACK   4                       /* Push/Pop */
#define USES    16                      /* Nutzungen vor einem Feld */

struct glob { int32_t min, max; uint32_t umax, page, size, count, id; };
struct use { uint32_t lo, hi; };

/* Nutzung des k-ten Elements; sind es weniger, gilt die letzte weiter */
static uint32_t usage(const struct use *u, unsigned n, uint32_t k)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        uint32_t c = u[i].hi - u[i].lo;
        if (k <= c)
            return u[i].lo + k;
        k -= c + 1;
    }
    return n ? u[n - 1].hi : 0;
}

static int which(uint32_t u)
{
    return u == 0x10030 ? HF_X : u == 0x10031 ? HF_Y : u == 0x10038 ? HF_WHEEL :
           u >= 0x90001 && u <= 0x90003 ? HF_B1 + (int)(u - 0x90001) : HF_N;
}

int hid_parse(struct hidmouse *m, const uint8_t *d, unsigned n)
{
    struct glob g = { 0 }, st[STACK];
    struct use u[USES];
    struct { uint8_t id; uint16_t pos; } rep[IDS];
    unsigned nst = 0, nu = 0, nrep = 0, depth = 0, mouse = 0, i = 0, k, r, len;
    int rel = 0, abs = 0;
    uint32_t lo = 0, v, pos;

    for (k = 0; k < sizeof *m; k++)
        ((uint8_t *)m)[k] = 0;
    while (i < n) {
        unsigned t = d[i++];
        int32_t s;
        if (t == 0xFE) {                /* langes Element: ueberspringen */
            i += i < n ? d[i] + 2U : 0;
            continue;
        }
        len = (t & 3) + ((t & 3) == 3);
        if (len > n - i)
            break;
        for (v = k = 0; k < len; k++)
            v |= (uint32_t)d[i + k] << (k * 8);
        i += len;
        s = len == 1 ? (int8_t)v : len == 2 ? (int16_t)v : (int32_t)v;
        switch (t & 0xFC) {
        case 0x04: g.page = v << 16; break;
        case 0x14: g.min = s; break;
        case 0x24: g.max = s; g.umax = v; break;
        case 0x74: g.size = v; break;
        case 0x94: g.count = v; break;
        case 0x84: g.id = v & 0xFF; m->ids = 1; break;
        case 0xA4:                      /* Push */
            if (nst == STACK)
                return 0;
            st[nst++] = g;
            break;
        case 0xB4:                      /* Pop */
            if (!nst)
                return 0;
            g = st[--nst];
            break;
        case 0x08: case 0x18: case 0x28:        /* Nutzung, von, bis */
            if (len < 4)
                v |= g.page;
            if ((t & 0xFC) == 0x18)
                lo = v;
            else if (nu < USES) {
                u[nu].lo = (t & 0xFC) == 0x28 && lo <= v ? lo : v;
                u[nu++].hi = v;
            }
            break;
        case 0xA0:                      /* Collection: gilt nur in einer Maus */
            v = usage(u, nu, 0);
            if (!depth++)
                mouse = v == 0x10002 || v == 0x10001;
            nu = 0;
            break;
        case 0xC0:
            depth -= depth != 0;
            nu = 0;
            break;
        case 0x80:                      /* Input */
            for (r = 0; r < nrep && rep[r].id != g.id; r++)
                ;
            if (r == nrep) {
                if (r == IDS)
                    return 0;
                rep[r].id = (uint8_t)g.id;
                rep[r].pos = 0;
                nrep++;
            }
            pos = rep[r].pos;
            for (k = 0; mouse && (v & 3) == 2 && k < g.count &&
                        g.size && g.size <= 32 &&
                        pos + (k + 1) * g.size <= HR_MAX * 8; k++) {
                int w = which(usage(u, nu, k));
                struct hidfld *f = &m->f[w];
                if (w == HF_N || f->size)
                    continue;
                if (w <= HF_Y)
                    v & 4 ? rel++ : abs++;
                f->id = (uint8_t)g.id;
                f->pos = (uint16_t)(pos + k * g.size);
                f->size = (uint8_t)g.size;
                f->min = g.min;
                /* 25 FF meint 255, wenn das Kleinste nicht negativ ist */
                f->max = g.max < g.min && g.umax <= 0x7FFFFFFF ? (int32_t)g.umax
                                                               : g.max;
            }
            /* ab HR_MAX zaehlt nichts mehr, genauer muss es dann nicht sein */
            if (g.count > HR_MAX * 8 || g.size > HR_MAX * 8 ||
                (pos += g.count * g.size) > HR_MAX * 8)
                pos = HR_MAX * 8 + 1;
            rep[r].pos = (uint16_t)pos;
            nu = 0;
            break;
        case 0x90: case 0xB0:           /* Output, Feature */
            nu = 0;
            break;
        }
    }
    m->at = abs == 2;
    return (rel == 2 || abs == 2) && m->f[HF_X].id == m->f[HF_Y].id &&
           m->f[HF_B1].size &&
           (rel || (m->f[HF_X].max > m->f[HF_X].min && m->f[HF_X].min >= 0 &&
                    m->f[HF_Y].max > m->f[HF_Y].min && m->f[HF_Y].min >= 0));
}

/* Feld f aus Bericht b (n Bit); ok = 0, wenn es nicht darin steht */
static int32_t get(const struct hidfld *f, const uint8_t *b, unsigned n, int *ok)
{
    uint32_t v = 0;
    unsigned i, p;
    *ok = f->size && f->pos + f->size <= n;
    if (!*ok)
        return 0;
    for (i = 0, p = f->pos; i < f->size; ) {
        unsigned k = 8 - (p & 7);       /* so viele aus diesem Byte */
        if (k > f->size - i)
            k = f->size - i;
        v |= ((uint32_t)b[p >> 3] >> (p & 7) & ((1U << k) - 1)) << i;
        i += k;
        p += k;
    }
    if (f->min < 0 && f->size < 32 && v >> (f->size - 1))
        v |= ~0UL << f->size;
    return (int32_t)v;
}

/* Stelle auf 0-7FFFh umrechnen */
static int scale(const struct hidfld *f, int32_t v)
{
    uint32_t w, r = (uint32_t)(f->max - f->min);
    if (v < f->min)
        v = f->min;
    if (v > f->max)
        v = f->max;
    w = (uint32_t)(v - f->min);
    for (; r > 0xFFFF; r >>= 1)
        w >>= 1;
    return r == 0x7FFF ? (int)w : (int)(w * 0x7FFF / r);
}

int hid_report(struct hidmouse *m, const uint8_t *b, unsigned n,
               struct hidmove *r)
{
    unsigned id = 0, i;
    int32_t v, val[3] = { 0, 0, 0 };
    int ok, any = 0;

    if (n > HR_MAX)
        n = HR_MAX;
    if (m->ids) {
        if (!n)
            return 0;
        id = *b++;
        n--;
    }
    for (i = 0; i < HF_N; i++) {
        if (m->f[i].id != id)
            continue;
        v = get(&m->f[i], b, n * 8, &ok);
        if (!ok) {
            if (i <= HF_Y)              /* abgeschnitten, oder andere Nummer */
                return 0;
            continue;
        }
        any = 1;
        if (i < HF_B1)
            val[i] = m->at && i <= HF_Y ? scale(&m->f[i], v) : v;
        else
            m->buttons = (uint8_t)((m->buttons & ~(1U << (i - HF_B1))) |
                                   (unsigned)(v != 0) << (i - HF_B1));
    }
    /* Ein Bericht ohne Stelle (nur Tasten) wuerde den Zeiger verschieben */
    if (!any || (m->at && m->f[HF_X].id != id))
        return 0;
    r->x = val[0];
    r->y = val[1];
    r->wheel = val[2];
    return 1;
}

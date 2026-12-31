/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - FAPI16: DosLoadModule fuer die Module der 6.x mit einem einzigen
 * Codesegment ohne Daten und Bezuege nach aussen (Dateileser *.RDR, codec/reader.h).
 * Gewoehnliche DLLs (NE mit Daten, Importen, Startroutine) laedt es nicht. */
#include "f16.h"

#define NMOD    8
static struct mod {
    u8 *head;                           /* NE-Kopf bis Ende der Namen, 0 = frei */
    u16 sel, refs;
    char path[FAPI_PATHLEN];
} mods[NMOD];

#define W(b, o) (*(const u16 *)((b) + (o)))
#define HEAD    8192                    /* so viel vom Kopf wird gelesen */

static int up(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int same(const char *a, const char *b, unsigned n)
{
    while (n && up(*a) == up(*b) && *a)
        a++, b++, n--;
    return !n || (!*a && !*b);
}

static int find(char *d, const char *n)     /* n -> d, geoeffnet */
{
    static const char *const dir[] = { "C:\\DOS\\SYSTEM\\", "C:\\DOS\\", 0 };
    unsigned i, k, h, l = lib_len(n);
    for (i = 0; i < l; i++)
        if (n[i] == ':' || n[i] == '\\') {
            if (l >= FAPI_PATHLEN)
                return -1;
            memcpy(d, n, l + 1);
            h = DosOpen(d);
            return FAPI_FAILED(h) ? -1 : (int)h;
        }
    for (i = 0; i < 3 && l; i++) {
        const char *p = i ? dir[i - 1] : f16_name;
        k = lib_len(p);
        while (k && p[k - 1] != '\\')
            k--;
        if (k + l + 5 > FAPI_PATHLEN)
            continue;
        memcpy(d, p, k);
        memcpy(d + k, n, l);
        memcpy(d + k + l, ".DLL", 5);
        h = DosOpen(d);
        if (!FAPI_FAILED(h))
            return (int)h;
    }
    return -1;
}

static unsigned load(const char *n, u16 *id)
{
    struct mod *m = 0;
    unsigned i, r = FAPI_ERROR, a = 0, len, got;
    static char path[FAPI_PATHLEN];
    u32 at;
    u16 mz[32];
    u8 *b;
    int h = find(path, n);

    if (h < 0)
        return FAPI_ERROR;
    for (i = NMOD; i--; )
        if (!mods[i].head)
            m = &mods[i];
        else if (same(mods[i].path, path, FAPI_PATHLEN)) {
            DosClose((unsigned)h);
            mods[i].refs++;
            *id = (u16)(i + 1);
            return 0;
        }
    i = m ? DosAllocMem(HEAD) : FAPI_ERROR;
    b = FAPI_FAILED(i) ? 0 : (u8 *)i;
    if (!b) {
        DosClose((unsigned)h);
        return FAPI_ERR_FULL;
    }
    if (DosRead((unsigned)h, mz, 64) != 64 || mz[0] != 0x5A4D)
        goto bad;
    at = mz[30] | (u32)mz[31] << 16;
    DosSeek((unsigned)h, (unsigned long *)&at);
    got = DosRead((unsigned)h, b, HEAD);
    /* genau ein Codesegment, keine Module, kein Start, keine Bezuege */
    if (FAPI_FAILED(got) || got < 64 || W(b, 0) != 0x454E || !(W(b, 12) & 0x8000) || W(b, 0x1C) != 1 ||
        W(b, 0x1E) || W(b, 0x16) || W(b, 0x22) + 8u > got || W(b, 0x26) >= got ||
        W(b, 4) + (u32)W(b, 6) > got || W(b, W(b, 0x22) + 4u) & 0x101 || W(b, 0x32) > 15)
        goto bad;
    i = W(b, 0x22);
    at = (u32)W(b, i) << (W(b, 0x32) ? W(b, 0x32) : 9);
    len = W(b, i + 2) ? W(b, i + 2) : 0x10000;
    a = DosAllocMem(len);
    r = FAPI_ERR_FULL;
    if (FAPI_FAILED(a))
        goto bad;
    DosSeek((unsigned)h, (unsigned long *)&at);
    if (DosRead((unsigned)h, (void *)a, len) != len) {
        r = FAPI_ERROR;
        goto bad2;
    }
    /* Module rufen das Gate der 6.x fest: CALL 0023:0000 */
    for (i = 0; i + 5 <= len; i++) {
        u8 *p = (u8 *)a + i;
        if (p[0] == 0x9A && !W(p, 1) && W(p, 3) == 0x23)
            *(u16 *)(p + 3) = SEL(SEG_GATE);
    }
    m->sel = seg_new(a, len, SK_OWN);
    if (!m->sel || !seg_set(m->sel >> 3, a, len, SK_OWN, 1))
        goto bad2;
    DosClose((unsigned)h);
    m->head = b;
    m->refs = 1;
    memcpy(m->path, path, FAPI_PATHLEN);
    *id = (u16)(m - mods + 1);
    return 0;
bad2:
    DosFreeMem(a);
bad:
    DosFreeMem((unsigned)b);
    DosClose((unsigned)h);
    return r;
}

/* Name (gross und klein gleich) -> Ordinalzahl */
static unsigned ordinal(const u8 *b, const char *n)
{
    unsigned o = W(b, 0x26), end = HEAD, l = lib_len(n);
    while (o + 3 < end && b[o]) {
        if (b[o] == l && same((const char *)b + o + 1, n, l) && o + l + 3 <= end)
            return W(b, o + 1 + l);
        o += b[o] + 3u;
    }
    return 0;
}

static unsigned entry(const struct mod *m, struct fapi_procaddr *q)
{
    const u8 *b = m->head, *p = b + W(b, 4), *end = p + W(b, 6);
    unsigned n, at = 1, k;
    q->name[sizeof q->name - 1] = 0;
    n = q->ord ? q->ord : ordinal(b, q->name);
    while (n && p + 2 <= end && p[0]) {
        k = !p[1] ? 0 : p[1] == 0xFF ? 6 : 3;
        if (n < at + p[0]) {
            p += 2 + (n - at) * k;
            if (!k || p + k > end || !(p[0] & 1))
                return FAPI_ERROR;
            q->off = k == 6 ? W(p, 4) : W(p, 1);
            q->sel = m->sel;
            return 0;
        }
        at += p[0];
        p += 2 + p[0] * k;
    }
    return FAPI_ERROR;
}

unsigned f16_mod(unsigned fn, unsigned c, unsigned d, struct fr *f)
{
    struct mod *m = c - 1 < NMOD && mods[c - 1].head ? &mods[c - 1] : 0;
    void *p;
    switch (fn) {
    case MODULE_LOAD:
        if (!(p = near_ptr(f, d, 2)) || !near_ptr(f, c, 1))
            return FAPI_ERROR;
        return load((char *)near_ptr(f, c, 1), p);
    case MODULE_FREE:
        if (!m)
            return FAPI_ERROR;
        if (!--m->refs) {
            seg_free(m->sel);
            DosFreeMem((unsigned)m->head);
            m->head = 0;
        }
        return 0;
    case MODULE_PROCADDR:
        p = near_ptr(f, c, sizeof(struct fapi_procaddr));
        if (!p)
            return FAPI_ERROR;
        c = ((struct fapi_procaddr *)p)->mod;
        return c - 1 < NMOD && mods[c - 1].head ? entry(&mods[c - 1], p) : FAPI_ERROR;
    case MODULE_NAME:
        p = near_ptr(f, d, FAPI_PATHLEN);
        if (!m || !p)
            return FAPI_ERROR;
        memcpy(p, m->path, lib_len(m->path) + 1);
        return 0;
    }
    return FAPI_ERROR;
}

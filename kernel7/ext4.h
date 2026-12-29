/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - was ext4 zum Schreiben mehr braucht als ext3, Teil von ext.c
 *
 * Eigener Code; Aufbau nachgelesen in der Doku von Linux (Documentation/filesystems/
 * ext4) und an Laufwerken, die mke2fs angelegt hat.
 *
 * Pruefsummen: wer einen Metablock aendert, meldet ihn mit note an. Gerechnet wird erst,
 * wenn die Liste voll ist oder geschrieben wird (seal), denn dieselben Bloecke aendern sich
 * meist mehrmals hintereinander. */

#define INC_EXTENTS 0x40UL
#define INC_NOWR    0x2C500UL           /* MMP EA_INODE INLINE_DATA CASEFOLD: nur lesen */
#define INC_SEED    0x2000UL
/* SPARSE LARGE HUGE_FILE GDT_CSUM DIR_NLINK EXTRA_ISIZE METADATA_CSUM ORPHAN_PRESENT */
#define RO_WR       0x1047BUL
#define RO_GDSUM    0x10UL
#define RO_SUM      0x400UL
#define RO_ORPHANS  0x10000UL
#define CMP_SPARSE2 0x200UL
#define IF_HUGE     0x40000UL

#define GD_FLAGS  18
#define GD_BSUM   24
#define GD_ISUM   26
#define GD_UNUSED 28
#define GD_SUM    30
#define GF_INO_UNINIT 1
#define GF_BLK_UNINIT 2

#define I_SUM     124
#define I_SUMHI   130

static int alloc(struct volume *v, uint32_t goal, uint32_t want, uint32_t *out, uint32_t *got);
static int release(struct volume *v, uint32_t b, uint32_t n, int meta);
static int add_blocks(struct volume *v, uint32_t ino, int n);

/* --- Pruefsummen ---------------------------------------------------------------------- */

static int sum_table(struct ext *e)
{
    uint32_t i, c, k;
    if (e->crc)
        return 0;
    e->crc = kmalloc(1024);
    if (!e->crc)
        return NK_E_NOMEM;
    for (i = 0; i < 256; i++) {
        for (c = i, k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0x82F63B78 : c >> 1;
        e->crc[i] = c;
    }
    return 0;
}

static uint32_t crc32c(const struct ext *e, uint32_t c, const void *q, uint32_t n)
{
    const uint8_t *p = q;
    const uint32_t *t = e->crc;
    while (n--)
        c = t[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

/* n Byte ab p, darin gelten l Byte ab hole als 0 */
static uint32_t crc_hole(const struct ext *e, uint32_t c, const uint8_t *p, uint32_t n,
                         uint32_t hole, uint32_t l)
{
    static const uint8_t null[4];
    c = crc32c(e, c, p, hole);
    c = crc32c(e, c, null, l);
    return crc32c(e, c, p + hole + l, n - hole - l);
}

static uint32_t crc16(uint32_t c, const uint8_t *p, uint32_t n)
{
    int k;
    while (n--)
        for (c ^= *p++, k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xA001 : c >> 1;
    return c;
}

/* Startwert fuer alles, was zu einem Inode gehoert */
static uint32_t inode_seed(const struct ext *e, const uint8_t *p, uint32_t ino)
{
    return crc32c(e, crc32c(e, e->seed, &ino, 4), p + I_GEN, 4);
}

static void sum_group(const struct ext *e, uint8_t *p, uint32_t g)
{
    uint32_t c, n = 1UL << e->dshift;
    if (e->sum == 1) {
        c = crc16(crc16(e->seed, (uint8_t *)&g, 4), p, GD_SUM);
        c = crc16(c, p + 32, n - 32);
    } else
        c = crc_hole(e, crc32c(e, e->seed, &g, 4), p, n, GD_SUM, 2);
    wr16(p + GD_SUM, c);
}

static int is_tail(const struct ext *e, const uint8_t *p)      /* p: Blockanfang */
{
    p += (1UL << e->bshift) - 12;
    return e->sum > 1 && !rd32(p) && rd32(p + 4) == 0xDE00000CUL;
}

/* Verzeichnisblock: Namen haben hinten einen Eintrag fuer die Summe, Indexbloecke
 * einen Platz hinter der Tabelle */
static void sum_dir(const struct ext *e, uint8_t *p, uint32_t c)
{
    static const uint8_t null[4];
    uint32_t bs = 1UL << e->bshift, o, n;
    /* zuerst der Index: hinter seiner Tabelle kann Altes stehen, das passt */
    o = rd16(p + 4) == bs && !rd32(p) ? 8 : rd16(p + 4) == 12 && rd16(p + 16) == bs - 12 ? 32 : 0;
    if (!o && is_tail(e, p)) {
        wr32(p + bs - 4, crc32c(e, c, p, bs - 12));
        return;
    }
    n = o ? rd16(p + o) : 0;
    if (!n || o + 8 * n + 8 > bs || rd16(p + o + 2) > n)
        return;
    c = crc32c(e, c, p, o + 8 * rd16(p + o + 2));
    p += o + 8 * n;
    wr32(p + 4, crc32c(e, crc32c(e, c, p, 4), null, 4));
}

/* Der Block b mit Rechten gehoert noch refs Dateien */
static void sum_xattr(const struct ext *e, uint8_t *p, uint32_t b, uint32_t refs)
{
    uint32_t t[2] = { b, 0 };
    wr32(p + 4, refs);
    if (e->sum > 1)
        wr32(p + 16, crc_hole(e, crc32c(e, e->seed, t, 8), p, 1UL << e->bshift, 16, 4));
}

/* Alles Angemeldete rechnen. Danach gelten keine Zeiger mehr */
static void seal(struct volume *v)
{
    struct ext *e = EX(v);
    uint32_t i, j, k, n = e->nfin, c;
    uint8_t *p;
    e->nfin = 0;
    for (k = 0; k < 2; k++)             /* die Bitmaps zuerst: ihre Summen stehen in der Gruppe */
        for (i = 0; i < n; i++) {
            uint32_t kind = e->fkind[i], id = e->fin[i].id, b = e->fin[i].b;
            if ((kind == F_BBM || kind == F_IBM) == k)
                continue;
            c = 0;
            if (kind == F_DIR || kind == F_NODE) {
                p = inode(v, id, 0);
                if (!p)
                    continue;
                c = inode_seed(e, p, id);
            }
            p = blk_w(v, b);
            if (!p)
                continue;
            switch (kind) {
            case F_BBM:
            case F_IBM:
                c = crc32c(e, e->seed, p, (kind == F_BBM ? e->bpg : e->ipg) >> 3);
                p = blk_w(v, e->first + 1 + (id << e->dshift >> e->bshift));
                if (!p)
                    continue;
                p += (id << e->dshift) & ((1UL << e->bshift) - 1);
                wr16(p + (kind == F_BBM ? GD_BSUM : GD_ISUM), c);
                if (e->dshift == 6)
                    wr16(p + (kind == F_BBM ? 0x38 : 0x3A), c >> 16);
                sum_group(e, p, id);
                break;
            case F_GROUP:
                sum_group(e, p + ((id << e->dshift) & ((1UL << e->bshift) - 1)), id);
                break;
            case F_INODE:
                p += ((id - 1) % e->ipg << e->ishift) & ((1UL << e->bshift) - 1);
                wr16(p + I_SUM, 0);
                j = e->isize > 128 && rd16(p + I_XSIZE) >= 4;
                if (j)
                    wr16(p + I_SUMHI, 0);
                c = crc32c(e, inode_seed(e, p, id), p, e->isize);
                wr16(p + I_SUM, c);
                if (j)
                    wr16(p + I_SUMHI, c >> 16);
                break;
            case F_DIR:
                sum_dir(e, p, c);
                break;
            case F_NODE:
                j = 12 + 12 * rd16(p + 4);
                if (j + 4 <= 1UL << e->bshift)
                    wr32(p + j, crc32c(e, c, p, j));
                break;
            case F_SB:
                p += 1024 & ((1UL << e->bshift) - 1);
                wr32(p + 0x3FC, crc32c(e, ~0UL, p, 0x3FC));
            }
        }
}

/* Block b wird gleich geaendert; id: Inode oder Gruppe */
static void note(struct volume *v, uint32_t b, uint32_t kind, uint32_t id)
{
    struct ext *e = EX(v);
    uint32_t i;
    if (!e->sum || (e->sum == 1 && kind != F_GROUP))
        return;
    for (i = e->nfin; i--; )
        if (e->fin[i].b == b && e->fin[i].id == id)
            return;
    if (e->nfin == NFIN)
        seal(v);
    e->fkind[e->nfin] = (uint8_t)kind;
    e->fin[e->nfin].b = b;
    e->fin[e->nfin++].id = id;
}

/* Bloecke ab b werden frei: nichts mehr hineinschreiben */
static void unnote(struct ext *e, uint32_t b)
{
    uint32_t i, n;
    for (i = n = 0; i < e->nfin; i++)
        if (e->fin[i].b != b) {
            e->fin[n] = e->fin[i];
            e->fkind[n++] = e->fkind[i];
        }
    e->nfin = n;
}

/* --- Gruppen, die mke2fs nicht eingerichtet hat ------------------------------------------ */

static void set_bits(uint8_t *p, uint32_t i, uint32_t n)
{
    while (n--) {
        p[i >> 3] |= (uint8_t)(1 << (i & 7));
        i++;
    }
}

static int has_super(struct volume *v, uint32_t g, uint32_t *rsv)
{
    const uint8_t *p = fs_sector(v, &EX(v)->m, 2);
    uint32_t k, n;
    if (!p)
        return EX(v)->m.err;
    *rsv = rd16(p + 0xCE);
    if (!g)
        return 1;
    if (rd32(p + SB_COMPAT) & CMP_SPARSE2) {
        p = fs_sector(v, &EX(v)->m, 3);
        return p ? g == rd32(p + 0x4C) || g == rd32(p + 0x50) : EX(v)->m.err;
    }
    if (!(rd32(p + SB_ROCOMPAT) & RO_SPARSE) || g == 1)
        return 1;
    for (k = 3; k < 8; k += 2)
        for (n = k; n <= g; n *= k)
            if (n == g)
                return 1;
    return 0;
}

/* Blockbitmap der Gruppe g anlegen */
static int init_blocks(struct volume *v, uint32_t g)
{
    struct ext *e = EX(v);
    uint32_t at[3], n[3] = { 1, 1, (e->ipg << e->ishift) >> e->bshift }, first, max, rsv = 0, i, k;
    uint32_t bits = 8UL << e->bshift;
    int s;
    uint8_t *p;

    s = has_super(v, g, &rsv);
    p = s < 0 ? 0 : group(v, g, 1);
    if (!p)
        return e->m.err;
    at[0] = rd32(p + GD_BBM);
    at[1] = rd32(p + GD_IBM);
    at[2] = rd32(p + GD_ITAB);
    wr16(p + GD_FLAGS, rd16(p + GD_FLAGS) & ~(uint32_t)GF_BLK_UNINIT);
    note(v, at[0], F_BBM, g);
    p = blk_w(v, at[0]);
    if (!p)
        return e->m.err;
    first = e->first + g * e->bpg;
    max = e->nblk - first < e->bpg ? e->nblk - first : e->bpg;
    memset(p, 0, 1UL << e->bshift);
    if (s)
        set_bits(p, 0, 1 + (((e->ngrp << e->dshift) + (1UL << e->bshift) - 1) >> e->bshift) + rsv);
    for (i = 0; i < 3; i++)             /* mit flex_bg liegen sie meist woanders */
        for (k = 0; k < n[i]; k++)
            if (at[i] + k - first < max)
                set_bits(p, at[i] + k - first, 1);
    set_bits(p, max, bits - max);
    return 0;
}

static int init_inodes(struct volume *v, uint32_t g)
{
    struct ext *e = EX(v);
    uint8_t *p = group(v, g, 1);
    uint32_t b;
    if (!p)
        return e->m.err;
    b = rd32(p + GD_IBM);
    wr16(p + GD_FLAGS, rd16(p + GD_FLAGS) & ~(uint32_t)GF_INO_UNINIT);
    note(v, b, F_IBM, g);
    p = blk_w(v, b);
    if (!p)
        return e->m.err;
    memset(p, 0, 1UL << e->bshift);
    set_bits(p, e->ipg, (8UL << e->bshift) - e->ipg);
    return 0;
}

/* --- Extents -------------------------------------------------------------------------------
 *
 * Baum aus Knoten zu 12 + 12 * n Byte, die Wurzel steht im Inode (n = 4). Beim Eintragen
 * wird auf dem Weg nach unten geteilt, was voll ist, danach ist ueberall Platz. */

#define XLEN(x) (rd16((x) + 4) > 32768 ? rd16((x) + 4) - 32768 : rd16((x) + 4))
#define XNEW(x) (rd16((x) + 4) > 32768)         /* belegt, aber nie geschrieben */

static void x_head(uint8_t *p, uint32_t n, uint32_t max, uint32_t depth)
{
    wr16(p, EXTENT_MAGIC);
    wr16(p + 2, n);
    wr16(p + 4, max);
    wr16(p + 6, depth);
    wr32(p + 8, 0);
}

static void x_put(uint8_t *x, uint32_t fb, uint32_t len, uint32_t b)
{
    wr32(x, fb);
    wr32(x + 4, len);                   /* und die oberen 16 Bit von b: 0 */
    wr32(x + 8, b);
}

/* Knoten b, 0 = Wurzel im Inode */
static uint8_t *node(struct volume *v, uint32_t ino, uint32_t b, int write)
{
    struct ext *e = EX(v);
    uint8_t *p;
    if (write && b)
        note(v, b, F_NODE, ino);
    if (write)
        e->ib_ino = 0;
    p = !b ? inode(v, ino, write) : write ? blk_w(v, b) : (uint8_t *)blk(v, b);
    if (p && !b)
        p += I_BLOCK;
    if (p && (rd16(p) != EXTENT_MAGIC || rd16(p + 2) > rd16(p + 4) ||
              12 + 12UL * rd16(p + 4) > (b ? 1UL << e->bshift : 60))) {
        e->m.err = NK_E_IO;
        return 0;
    }
    return p;
}

/* Eintrag mit dem groessten Anfang <= fb, -1 = keiner */
static int x_find(const uint8_t *p, uint32_t fb)
{
    int lo = 0, hi = (int)rd16(p + 2), m;
    while (lo < hi) {
        m = (lo + hi) / 2;
        if (rd32(p + 12 + 12 * m) <= fb)
            lo = m + 1;
        else
            hi = m;
    }
    return lo - 1;
}

/* Die Wurzel ist voll: ihr Inhalt wandert in einen Block */
static int x_grow(struct volume *v, uint32_t ino, uint32_t goal)
{
    struct ext *e = EX(v);
    uint32_t nb, g, bs = 1UL << e->bshift;
    uint8_t t[60], *p;
    int r = alloc(v, goal, 1, &nb, &g);
    if (r)
        return r;
    p = node(v, ino, 0, 0);
    if (!p)
        return e->m.err;
    memcpy(t, p, 60);
    note(v, nb, F_NODE, ino);
    p = blk_w(v, nb);
    if (!p)
        return e->m.err;
    memset(p, 0, bs);
    memcpy(p, t, 60);
    wr16(p + 4, (bs - 12) / 12);
    p = node(v, ino, 0, 1);
    if (!p)
        return e->m.err;
    memset(p, 0, 60);
    x_head(p, 1, 4, rd16(t + 6) + 1);
    wr32(p + 12, rd32(t + 12));
    wr32(p + 16, nb);
    return add_blocks(v, ino, 1);
}

/* Knoten b teilen; er steht in Knoten up an Stelle i */
static int x_split(struct volume *v, uint32_t ino, uint32_t up, int i, uint32_t b, uint32_t fb)
{
    struct ext *e = EX(v);
    uint32_t nb, g, n, m, max, depth, first;
    uint8_t *p, *t;
    int r = alloc(v, b, 1, &nb, &g);
    if (r)
        return r;
    t = kmalloc(160 * 12);
    p = t ? node(v, ino, b, 1) : 0;
    if (!p) {
        release(v, nb, 1, 1);
        kfree(t);
        return t ? e->m.err : NK_E_NOMEM;
    }
    n = rd16(p + 2);
    max = rd16(p + 4);
    depth = rd16(p + 6);
    /* waechst die Datei hinten, bleibt der alte Knoten voll */
    m = rd32(p + 12 * n) <= fb ? 1 : n / 2 > 160 ? 160 : n / 2;
    first = rd32(p + 12 + 12 * (n - m));
    memcpy(t, p + 12 + 12 * (n - m), 12 * m);
    memset(p + 12 + 12 * (n - m), 0, 12 * m);
    wr16(p + 2, n - m);
    note(v, nb, F_NODE, ino);
    p = blk_w(v, nb);
    if (p) {
        memset(p, 0, 1UL << e->bshift);
        x_head(p, m, max, depth);
        memcpy(p + 12, t, 12 * m);
        p = node(v, ino, up, 1);
    }
    kfree(t);
    if (!p)
        return e->m.err;
    n = rd16(p + 2);
    p += 12 + 12 * (i + 1);
    memmove(p + 12, p, 12 * (n - (uint32_t)i - 1));
    wr32(p, first);
    wr32(p + 4, nb);
    wr32(p + 8, 0);
    p -= 12 + 12 * (i + 1);
    wr16(p + 2, n + 1);
    return add_blocks(v, ino, 1);
}

/* Blatt, in das fb gehoert, mit Platz fuer need weitere Eintraege */
static int x_leaf(struct volume *v, uint32_t ino, uint32_t fb, uint32_t need, uint32_t goal,
                  uint32_t *out)
{
    struct ext *e = EX(v);
    uint32_t b = 0, c, depth;
    uint8_t *p = node(v, ino, 0, 0);
    int r, i;

    if (p && need && rd16(p + 2) + (rd16(p + 6) ? 1 : need) > rd16(p + 4)) {
        r = x_grow(v, ino, goal);
        if (r)
            return r;
        p = node(v, ino, 0, 0);
    }
    for (depth = p ? rd16(p + 6) : 0; p && depth; ) {
        if (!rd16(p + 2) || depth > 5)
            return NK_E_IO;
        i = x_find(p, fb);
        if (i < 0)
            i = 0;
        c = rd32(p + 12 + 12 * i + 4);
        p = node(v, ino, c, 0);
        if (!p || rd16(p + 6) != depth - 1)
            return NK_E_IO;
        if (need && rd16(p + 2) + (depth > 1 ? 1 : need) > rd16(p + 4)) {
            r = x_split(v, ino, b, i, c, fb);
            if (r)
                return r;
            p = node(v, ino, b, 0);
            continue;
        }
        b = c;
        depth--;
    }
    *out = b;
    return p ? 0 : e->m.err;
}

/* Das Blatt faengt jetzt bei fb an: so muss es auch darueber stehen */
static int x_lower(struct volume *v, uint32_t ino, uint32_t fb)
{
    uint32_t b = 0;
    uint8_t *p;
    while ((p = node(v, ino, b, 0)) != 0 && rd16(p + 6)) {
        if (rd32(p + 12) > fb) {
            p = node(v, ino, b, 1);
            if (!p)
                break;
            wr32(p + 12, fb);
        }
        b = rd32(p + 12 + 12 * x_find(p, fb) + 4);
    }
    return p ? 0 : EX(v)->m.err;
}

/* n Bloecke der Datei ab fb liegen ab b. Bisher ist dort eine Luecke oder ein Stueck, das
 * nie geschrieben wurde (dann gehoert b schon dazu) */
static int x_point(struct volume *v, uint32_t ino, uint32_t fb, uint32_t b, uint32_t n)
{
    struct ext *e = EX(v);
    uint32_t lf, need, a, c, s, l, ph, cnt, neu;
    uint8_t *p, *x;
    int r, i, k;

    for (need = 0;;) {
        r = x_leaf(v, ino, fb, need, b, &lf);
        p = r ? 0 : node(v, ino, lf, 1);
        if (!p)
            return r ? r : e->m.err;
        cnt = rd16(p + 2);
        i = x_find(p, fb);
        x = p + 12 + 12 * i;            /* bei -1 der Kopf */
        l = i < 0 ? 0 : XLEN(x);
        s = i < 0 ? 0 : rd32(x);
        neu = i >= 0 && XNEW(x) && fb - s < l;
        if (i >= 0 && fb - s < l && !neu)
            return NK_E_IO;
        if (!neu) {
            if (i >= 0 && !XNEW(x) && s + l == fb && rd32(x + 8) + l == b && l + n <= 32768) {
                wr16(x + 4, l + n);
                return add_blocks(v, ino, (int)n);
            }
            x += 12;
            if ((uint32_t)(i + 1) < cnt && !XNEW(x) && rd32(x) == fb + n && rd32(x + 8) == b + n &&
                XLEN(x) + n <= 32768) {
                x_put(x, fb, XLEN(x) + n, b);
                r = add_blocks(v, ino, (int)n);
                return r || i >= 0 ? r : x_lower(v, ino, fb);
            }
            if (need) {
                memmove(x + 12, x, 12 * (cnt - (uint32_t)(i + 1)));
                x_put(x, fb, n, b);
                wr16(p + 2, cnt + 1);
                r = add_blocks(v, ino, (int)n);
                return r || i >= 0 ? r : x_lower(v, ino, fb);
            }
            need = 1;
            continue;
        }
        a = fb - s;                     /* davor und dahinter bleibt es ungeschrieben */
        c = l - a - n;
        ph = rd32(x + 8);
        if (!a && i && !XNEW(x - 12) && rd32(x - 12) + XLEN(x - 12) == fb &&
            rd32(x - 4) + XLEN(x - 12) == ph && XLEN(x - 12) + n <= 32768) {
            wr16(x - 8, XLEN(x - 12) + n);
            if (c)
                x_put(x, fb + n, 32768 + c, ph + n);
            else {
                memmove(x, x + 12, 12 * (cnt - (uint32_t)i - 1));
                memset(p + 12 * cnt, 0, 12);
                wr16(p + 2, cnt - 1);
            }
            return 0;
        }
        k = (a != 0) + (c != 0);
        if (need < (uint32_t)k) {
            need = (uint32_t)k;
            continue;
        }
        memmove(x + 12 + 12 * k, x + 12, 12 * (cnt - (uint32_t)i - 1));
        wr16(p + 2, cnt + (uint32_t)k);
        if (a) {
            x_put(x, s, 32768 + a, ph);
            x += 12;
        }
        x_put(x, fb, n, ph + a);
        if (c)
            x_put(x + 12, fb + n, 32768 + c, ph + a + n);
        return 0;
    }
}

static int settle(struct volume *v, uint32_t ino);
static int must_tx(struct volume *v);

/* Bloecke ab keep frei, von hinten */
static int x_shrink(struct volume *v, uint32_t ino, uint32_t keep, int waise)
{
    struct ext *e = EX(v);
    uint32_t path[6], k, n, s, l, ph;
    uint8_t *p, *x;
    int r = 0, neu;

    e->gone = 0;
    while (!r) {
        for (k = 0, path[0] = 0; (p = node(v, ino, path[k], 0)) != 0 && rd16(p + 6); ) {
            if (k == 5 || !rd16(p + 2))
                return NK_E_IO;
            path[++k] = rd32(p + 12 * rd16(p + 2) + 4);
        }
        if (!p)
            return e->m.err;
        n = rd16(p + 2);
        x = p + 12 * n;
        if (!n) {
            if (k)
                return NK_E_IO;
            break;
        }
        s = rd32(x);
        l = XLEN(x);
        ph = rd32(x + 8);
        neu = XNEW(x);
        if (s + l <= keep)
            break;
        p = node(v, ino, path[k], 1);
        if (!p)
            return e->m.err;
        x = p + 12 * n;
        if (s < keep) {
            wr16(x + 4, keep - s + (neu ? 32768 : 0));
            r = release(v, ph + keep - s, s + l - keep, 0);
            e->gone += s + l - keep;
            break;
        }
        memset(x, 0, 12);
        wr16(p + 2, --n);
        r = release(v, ph, l, 0);
        e->gone += l;
        while (!r && !n && k) {         /* leere Knoten auch */
            r = release(v, path[k], 1, 1);
            e->gone++;
            p = r ? 0 : node(v, ino, path[--k], 1);
            if (!p)
                return r ? r : e->m.err;
            n = rd16(p + 2);
            memset(p + 12 * n, 0, 12);
            wr16(p + 2, --n);
        }
        if (!r && !n && !k) {
            p = node(v, ino, 0, 1);
            if (!p)
                return e->m.err;
            x_head(p, 0, 4, 0);
        }
        if (!r)
            r = settle(v, ino);
        if (!r && waise)
            r = must_tx(v);
    }
    return r ? r : settle(v, ino);
}

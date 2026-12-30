/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXT.EXE /FORMAT - ext2/ext3 anlegen (eingebunden in task_uext.c)
 *
 *   FORMAT X: /FS:EXT2 [/Q] [/V:Bezeichnung]  ->  UEXT X: /FORMAT ...
 *   FORMAT X: /FS:EXT3 ...                    ->  ... /FS:EXT3
 *   ext4 nur in der 7.x (FAPI32): Extents und Pruefsummen, die Inode-Tabellen
 *   werden nicht geleert, sondern als unbenutzt gekennzeichnet
 *
 * Aufbau wie mke2fs (eigener Code, Werte aus der Beschreibung des
 * Formats und aus Vergleichen mit mke2fs/dumpe2fs):
 *   - Bloecke 1 KB unter 512 MB, sonst 4 KB; Inodes 256 Byte, einer je
 *     4 KB (unter 3 MB je 8 KB, ab 512 MB je 16 KB); 5 % reserviert
 *   - Merkmale filetype, dir_index, sparse_super, large_file; ext3 dazu
 *     has_journal (Inode 8, Groesse wie mke2fs, Kopie der Zeiger in
 *     s_jnl_blocks). Kein resize_inode, keine Pruefsummen, kein ext4.
 *   - je Gruppe: (Superblock + Deskriptoren, wo sparse_super sie will),
 *     Block-Bitmap, Inode-Bitmap, Inode-Tabelle, dahinter Daten. Belegt
 *     wird der Reihe nach, daher ist jede Bitmap ein belegter Anfang.
 *   - Stamm (Inode 2) und lost+found (Inode 11, 16 KB bzw. 12 Bloecke
 *     wie mke2fs), die Inodes 1-10 reserviert.
 * Ohne /Q wird erst jeder Sektor gelesen; ext2 mit Schadliste (Inode 1)
 * legt nur Linux an (mke2fs -c). Danach Partitionstyp 83h.
 */

#define ZB      ((unsigned char *)ib)           /* 12 KB Nullen          */
#define ZSEC    (3 * MAXBS / 512)

static char flabel[17];
static int f_ext3;                              /* 0 ext2, 1 ext3, 2 ext4 */
#ifdef FAPI32
#define F_EXT4  (f_ext3 == 2)
#define F_NAME  (F_EXT4 ? "ext4" : f_ext3 ? "ext3" : "ext2")
#else
#define F_EXT4  0
#define F_NAME  (f_ext3 ? "ext3" : "ext2")
#endif
static unsigned long f_cur, f_g, jblocks, j_nind;
static unsigned long zr_s, zr_n;
static unsigned char jib[60];                   /* i_block des Journals  */
static struct fapi_fsinfo ffi;

static void fzero(unsigned char *p, unsigned k)
{
    while (k--)
        *p++ = 0;
}

static void gd_put16(unsigned long g, unsigned o, unsigned v)
{
    unsigned char __far *p = gd(g) + o;
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void gd_put32(unsigned long g, unsigned o, unsigned long v)
{
    gd_put16(g, o, (unsigned)v);
    gd_put16(g, o + 2, (unsigned)(v >> 16));
}

static unsigned long g_start(unsigned long g) { return first_data + (g << bpgsh); }
static unsigned long g_len(unsigned long g)
{
    return g + 1 == ngrp ? nblk - g_start(g) : bpg;
}
static unsigned long g_meta(unsigned long g)
{
    return (has_super(g) ? 1 + gdt_blocks : 0) + 2 + itb_blocks;
}

/* Bits from..to-1 setzen (to <= 8 * bs) */
static void bits_on(unsigned char *b, unsigned from, unsigned to)
{
    while (from < to && (from & 7)) {
        b[from >> 3] |= (unsigned char)(1 << (from & 7));
        from++;
    }
    while (from < to && to - from >= 8) {
        b[from >> 3] = 0xFF;
        from += 8;
    }
    while (from < to) {
        b[from >> 3] |= (unsigned char)(1 << (from & 7));
        from++;
    }
}

/* cnt Bloecke ab blk mit Nullen beschreiben */
static int zero_blks(unsigned long blk, unsigned long cnt)
{
    unsigned long s = blk << sh, k = cnt << sh;
    unsigned m;
    while (k) {
        m = k > ZSEC ? ZSEC : (unsigned)k;
        if (wr_secs(s, ZB, m))
            return -1;
        s += m;
        k -= m;
    }
    return 0;
}

/* zusammenhaengende Nullbloecke sammeln */
static int zr_flush(void)
{
    int r = zr_n ? zero_blks(zr_s, zr_n) : 0;
    zr_n = 0;
    return r;
}

static int zr_add(unsigned long b)
{
    if (zr_n && zr_s + zr_n == b) {
        zr_n++;
        return 0;
    }
    if (zr_flush())
        return -1;
    zr_s = b;
    zr_n = 1;
    return 0;
}

/* naechster freier Datenblock (der Reihe nach) -> Block, 0 = voll */
static unsigned long (*f_hook)(void);           /* UEXTCV: eigene Wahl   */

static unsigned long f_alloc(void)
{
    unsigned long gs;
    if (f_hook)
        return f_hook();
    while (f_g < ngrp) {
        gs = g_start(f_g);
        if (f_cur < gs + g_meta(f_g))
            f_cur = gs + g_meta(f_g);
        if (f_cur < gs + g_len(f_g)) {
            gd_put16(f_g, 12, gd16(f_g, 12) - 1);
            return f_cur++;
        }
        f_g++;
    }
    return 0;
}

#ifdef FAPI32
/* cnt Bloecke ab b hinten an die Extents in p (i_block) -> 0 ok */
static int x_add(unsigned char *p, unsigned long b)
{
    unsigned e = rd16(p + 2);
    unsigned char *x = p + 12 * e;
    if (!rd16(p)) {
        wr16(p, 0xF30A);
        wr16(p + 4, 4);
    }
    if (e && rd32(x + 8) + rd16(x + 4) == b && rd16(x + 4) < 32768) {
        wr16(x + 4, rd16(x + 4) + 1);
        return 0;
    }
    if (e == 4)
        return -1;
    wr32(x + 12, e ? rd32(x) + rd16(x + 4) : 0);
    wr16(x + 16, 1);
    wr32(x + 20, b);
    wr16(p + 2, e + 1);
    return 0;
}
#endif

/* Journal (ext3): Inode-8-Zeiger nach jib, JBD2-Superblock im ersten
   Block, Rest Nullen; direkt, einfach und zweifach indirekt */
static int mk_journal(void)
{
    unsigned long lb, b, ind = 0, dind = 0, k;
    unsigned ppb = bs >> 2;
    unsigned char *ibuf = bm_b[0], *dbuf = bm_b[1];

    fzero(jib, sizeof(jib));
    j_nind = 0;
    for (lb = 0; lb < jblocks; lb++) {
        k = lb - 12 - ppb;                      /* Stelle unter dind     */
        if (!F_EXT4 && (lb == 12 || (lb >= 12UL + ppb && !(k & (ppb - 1))))) {
            if (ind && (zr_flush() || wr_blk(ind, ibuf)))
                return -1;
            if (lb == 12UL + ppb) {
                if ((dind = f_alloc()) == 0)
                    return -1;
                wr32(jib + 52, dind);
                fzero(dbuf, bs);
                j_nind++;
            }
            if ((ind = f_alloc()) == 0)
                return -1;
            j_nind++;
            fzero(ibuf, bs);
            if (lb == 12)
                wr32(jib + 48, ind);
            else
                wr32(dbuf + ((unsigned)(k >> (bshift - 2)) << 2), ind);
        }
        if ((b = f_alloc()) == 0)
            return -1;
#ifdef FAPI32
        if (F_EXT4) {
            if (x_add(jib, b))
                return -1;
        } else
#endif
        if (lb < 12)
            wr32(jib + ((unsigned)lb << 2), b);
        else if (lb < 12UL + ppb)
            wr32(ibuf + ((unsigned)(lb - 12) << 2), b);
        else
            wr32(ibuf + (((unsigned)k & (ppb - 1)) << 2), b);
        if (lb == 0) {
            fzero(xb, bs);                      /* JBD2-Superblock (BE)  */
            wbe32(xb, 0xC03B3998UL);
            wbe32(xb + 4, 4);                   /* v2                    */
            wbe32(xb + 12, bs);
            wbe32(xb + 16, jblocks);
            wbe32(xb + 20, 1);                  /* s_first               */
            wbe32(xb + 24, 1);                  /* s_sequence            */
            for (k = 0; k < 16; k++)
                xb[48 + (unsigned)k] = sb[104 + (unsigned)k];
            wbe32(xb + 64, 1);                  /* s_nr_users            */
            if (wr_blk(b, xb))
                return -1;
        } else if (zr_add(b))
            return -1;
    }
    if (zr_flush() || (ind && wr_blk(ind, ibuf)) || (dind && wr_blk(dind, dbuf)))
        return -1;
    return 0;
}

/* Inode in p anlegen (256 Byte, i_extra_isize 32 wie mke2fs) */
static void mk_ino(unsigned char *p, unsigned mode, unsigned links,
                   unsigned long size, unsigned long secs)
{
    wr16(p, mode);
    wr32(p + 4, size);
    wr32(p + 8, now);
    wr32(p + 12, now);
    wr32(p + 16, now);
    wr16(p + 26, links);
    wr32(p + 28, secs);
    wr16(p + 128, 32);
    wr32(p + 144, now);                         /* i_crtime              */
}

/* Verzeichniseintrag -> Laenge */
static unsigned mk_dent(unsigned char *p, unsigned long ino, unsigned rec,
                        const char *name)
{
    unsigned k;
    wr32(p, ino);
    wr16(p + 4, rec);
    for (k = 0; name[k]; k++)
        p[8 + k] = (unsigned char)name[k];
    p[6] = (unsigned char)k;
    p[7] = 2;                                   /* Verzeichnis           */
    return rec;
}

#ifdef FAPI32                           /* Tabellen zaehlen Sektoren der Platte, wir zu 512 */
static unsigned ex_ss = 1;
#define EXREL(p)  (rd32(p) * ex_ss)
#else
#define EXREL(p)  rd32(p)
#endif

/* Partitionstyp auf 83h (wie hp_ptype in UHPFS): Eintrag mit Anfang start,
   dessen Superblock unsere UUID traegt */
static int ex_patch(unsigned h, unsigned long at, unsigned long base, unsigned cnt,
                    unsigned long start)
{
    static unsigned long pos;
    unsigned i, k;
    unsigned char *t;
    for (i = 0; i < cnt; i++) {
        t = isec + 446 + i * 16;
        if (!t[4] || t[4] == 5 || t[4] == 0x0F || base + EXREL(t + 8) != start)
            continue;
        pos = start + 2;
        if (DosSeek(h, &pos) || DosRead(h, sec, 512) != 512)
            return 0;
        for (k = 0; k < 16 && sec[104 + k] == sb[104 + k]; k++)
            ;
        if (k < 16)
            continue;
        if (t[4] == 0x83)
            return 1;
        t[4] = 0x83;
        pos = at;
        return DosSeek(h, &pos) || DosWrite(h, isec, 512) != 512 ? -1 : 1;
    }
    return 0;
}

static int ex_ptread(unsigned h, unsigned long at)
{
    static unsigned long pos;
    pos = at;
    return DosSeek(h, &pos) || DosRead(h, isec, 512) != 512 ||
           isec[510] != 0x55 || isec[511] != 0xAA ? -1 : 0;
}

static int ex_ptype(unsigned long start)
{
    static struct fapi_diskinfo di;
    unsigned d, h, i, k;
    int r;
    unsigned long ebr, ext;
    unsigned char *t;

    for (d = 0; DosDiskInfo(d, &di) == 0; d++) {
#ifdef FAPI32
        if (di.bsize < 512 || !di.nvol)
            continue;
        ex_ss = di.bsize / 512U;
#else
        if (di.bsize != 512 || !di.nvol)
            continue;
#endif
        h = DosOpenDisk(d, DRV_OPEN_LOCK | DRV_OPEN_LBA);
        if (FAPI_FAILED(h))
            continue;
        r = 0;
        ext = 0;
        if (ex_ptread(h, 0) == 0) {
            for (i = 0; i < 4; i++) {
                t = isec + 446 + i * 16;
                if (t[4] == 5 || t[4] == 0x0F)
                    ext = EXREL(t + 8);
            }
            r = ex_patch(h, 0, 0, 4, start);
            for (ebr = ext, k = 0; !r && ext && k < 64; k++) {
                if (ex_ptread(h, ebr))
                    break;
                r = ex_patch(h, ebr, ebr, 1, start);
                t = isec + 446 + 16;
                if (t[4] != 5 && t[4] != 0x0F)
                    break;
                ebr = ext + EXREL(t + 8);
            }
        }
        DosClose(h);
        if (r)
            return r > 0 ? 0 : -1;
    }
    return -1;
}

/* Journalgroesse wie mke2fs (ext2fs_default_journal_size) */
static unsigned long j_size(unsigned long nb)
{
    if (nb < 2048)
        return 0;
    if (nb < 32768UL)
        return 1024;
    if (nb < 262144UL)
        return 4096;
    if (nb < 524288UL)
        return 8192;
    if (nb < 4194304UL)
        return 16384;
    if (nb < 8388608UL)
        return 32768;
    if (nb < 16777216UL)
        return 65536;
    return 131072UL;
}

#ifdef FAPI32
/* Pruefsumme des Verzeichnisblocks in db; die Inodes haben Generation 0 */
static void f_tail(unsigned long ino)
{
    static const unsigned char leer[128];
    if (x_tail(db) >= 0)
        x_dirsum(ino, leer, db, x_sum == 2);
}
#define F_TAIL(i) f_tail(i)
#define F_MAXG    NGRP
#else
#define F_TAIL(i)
#define F_MAXG    1024
#endif

#ifdef FAPI32
static unsigned f_bsh;
#endif
static int do_format(int quick)
{
    static unsigned char pool[34];
    unsigned long tot, s, step, next, l, g, fb, fi_, gs, used;
    unsigned i, k, rsh, pct = 0;

    if (DosQFSInfo(drive, &ffi) || (ffi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
        puts("ext2/ext3 gibt es nur f\x81r Platten-Partitionen und Wechselplatten.\n");
        return 3;
    }
    n = ffi.sectors;
    fix = 1;                                    /* wr_secs erlaubt       */
    if (n < 2048) {
        puts("Das Laufwerk ist f\x81r ext2 zu klein (mindestens 1 MB).\n");
        return 3;
    }

    /* Einteilung wie mke2fs */
    bshift = n < 1048576UL ? 10 : 12;           /* 512 MB                */
#ifdef FAPI32
    if (f_bsh)                                  /* CONVERT              */
        bshift = f_bsh;
#endif
    rsh = n < 6144 ? 13 : n < 1048576UL ? 12 : 14;   /* Bytes je Inode  */
    bs = 1u << bshift;
    sh = bshift - 9;
    isize = 256;
    bpgsh = bshift + 3;
    bpg = 1UL << bpgsh;
    first_data = bs == 1024 ? 1 : 0;
    nblk = n >> sh;
    roc = RO_SPARSE | RO_LARGE;
    inc = INC_FILETYPE;
    cmp = CMP_DIRINDEX;
    first_ino = 11;
    tot = n >> (rsh - 9);
    for (;;) {
        ngrp = (nblk - first_data + bpg - 1) >> bpgsh;
        if (ngrp > F_MAXG) {
#ifdef FAPI32
            puts("Das Laufwerk ist f\x81r ext zu gro\xE1 (h\x94" "chstens 2 TB).\n");
#else
            puts("Das Laufwerk ist f\x81r ext2 zu gro\xE1 (h\x94" "chstens 128 GB).\n");
#endif
            return 3;
        }
        gdt_blocks = ((ngrp << 5) + bs - 1) >> bshift;
        ipg = udivmod(tot + ngrp - 1, ngrp);
        k = (bs >> 8) < 8 ? 8 : bs >> 8;        /* volle Bloecke, Bytes  */
        ipg = (ipg + k - 1) & ~(unsigned long)(k - 1);
        if (ipg < 16)
            ipg = 16;
        if (ipg > 8UL * bs)
            ipg = 8UL * bs;
        itb_blocks = ipg >> (bshift - 8);
        l = nblk - g_start(ngrp - 1);           /* letzte Gruppe         */
        if (l >= g_meta(ngrp - 1) + 50)
            break;
        if (ngrp == 1) {
            puts("Das Laufwerk ist f\x81r ext2 zu klein.\n");
            return 3;
        }
        nblk = g_start(ngrp - 1);               /* zu kurz: weglassen    */
    }
#ifdef FAPI32
    if (F_EXT4) {                               /* HUGE NLINK EXTRA_ISIZE CSUM */
        roc |= 0x468;
        inc |= 0x40;                            /* EXTENTS              */
    }
#endif
    ninodes = mul16(ipg, (unsigned)ngrp);
    rblk = udivmod(nblk, 20);
    jblocks = 0;
    if (f_ext3 && (jblocks = j_size(nblk)) == 0) {
        puts("Das Laufwerk ist f\x81r ein Journal zu klein (ext2 nehmen).\n");
        return 3;
    }
#ifdef FAPI32
    if (F_EXT4 && jblocks > 65536UL)            /* passt in vier Extents */
        jblocks = 65536UL;
#endif
    if ((gds = seg_zero((unsigned)(ngrp << 5))) == 0) {
        puts("Zu wenig Arbeitsspeicher.\n");
        return 3;
    }
    for (g = 0; g < ngrp; g++) {
        gs = g_start(g) + (has_super(g) ? 1 + gdt_blocks : 0);
        gd_put32(g, 0, gs);
        gd_put32(g, 4, gs + 1);
        gd_put32(g, 8, gs + 2);
        gd_put16(g, 12, (unsigned)(g_len(g) - g_meta(g)));
        gd_put16(g, 14, (unsigned)ipg);
    }

    hd = DosOpenDrive(drive, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd)) {
        puts("Das Laufwerk kann nicht gesperrt werden (Dateien ge\x94" "ffnet?).\n");
        return 3;
    }
    now = unix_now();
    if (!flabel[0] && !autom) {                 /* wie FORMAT von MS-DOS */
        static char in[40];
        unsigned m;
        puts("Datentr\x84gerbezeichnung (16 Zeichen, EINGABETASTE f\x81r keine)? ");
        m = DosRead(STDIN, in, sizeof(in) - 1);
        if (FAPI_FAILED(m))
            m = 0;
        in[m] = 0;
        for (m = 0; in[m] && in[m] != '\r' && in[m] != '\n' && m < 16; m++)
            flabel[m] = in[m];
        flabel[m] = 0;
    }

    /* ohne /Q: jeden Sektor lesen */
    if (!quick) {
        step = (n >> 7) + 1;
        next = 0;
        for (s = 0; s < n; s += k) {
            if (s >= next) {
                putc('\r');
                put_num(pct++ * 100U / 128, 3);
                puts(" Prozent gepr\x81" "ft");
                next += step;
            }
            k = n - s > ZSEC ? ZSEC : (unsigned)(n - s);
            if (rd_secs(s, ZB, k)) {
                puts("\nFehlerhafte Sektoren - ext2 mit Schadliste legt nur Linux an (mke2fs -c).\n");
                DosClose(hd);
                return 3;
            }
        }
        puts("\r100 Prozent gepr\x81" "ft\n");
    }
    fzero(ZB, 3 * MAXBS);
    puts("Lege ");
    puts(F_NAME);
    puts(" an...\n");

    /* Superblock vorbereiten (UUID fuer das Journal) */
    fzero(sb, sizeof(sb));
    fapi_call(FAPI_RANDOM, (unsigned)pool, sizeof(pool), 0);
    for (i = 0; i < 8; i++) {
        l = crc32c(now ^ mul16(0x9E37UL, i + 1), pool, sizeof(pool));
        wr32(i < 4 ? sb + 104 + (i << 2) : sb + 0xEC + ((i - 4) << 2), l);
    }
    sb[104 + 6] = (unsigned char)((sb[104 + 6] & 0x0F) | 0x40);
    sb[104 + 8] = (unsigned char)((sb[104 + 8] & 0x3F) | 0x80);

    /* Datenbloecke: Stamm, lost+found, Journal */
    f_cur = 0;
    f_g = 0;
#ifdef FAPI32
    x_sum = F_EXT4 ? 2 : 0;
    x_seed = crc(~0U, sb + 104, 16);
    GSH = 5;
#endif
    {
        static unsigned long rootb, lfb[12];
        unsigned nlf = bs == 1024 ? 12 : 4;     /* 16 KB wie mke2fs      */
        unsigned char *p;
        if ((rootb = f_alloc()) == 0)
            goto full;
        for (i = 0; i < nlf; i++)
            if ((lfb[i] = f_alloc()) == 0)
                goto full;
        if (jblocks && mk_journal())
            goto werr;

        /* Inode-Tabellen leeren */
        for (g = 0; g < (F_EXT4 ? 1 : ngrp); g++)
            if (zero_blks(gd32(g, 8), itb_blocks))
                goto werr;

        /* Verzeichnisse */
        fzero(db, bs);
        k = mk_dent(db, 2, 12, ".");
        k += mk_dent(db + k, 2, 12, "..");
        mk_dent(db + k, 11, bs - k, "lost+found");
        F_TAIL(2);
        if (wr_blk(rootb, db))
            goto werr;
        fzero(db, bs);
        k = mk_dent(db, 11, 12, ".");
        mk_dent(db + k, 2, bs - k, "..");
        F_TAIL(11);
        if (wr_blk(lfb[0], db))
            goto werr;
        fzero(db, bs);
        wr16(db + 4, bs);                       /* leer: ein freier Eintrag */
        F_TAIL(11);
        for (i = 1; i < nlf; i++)
            if (wr_blk(lfb[i], db))
                goto werr;

        /* Inodes 1-16 (erste 4 KB der Tabelle von Gruppe 0) */
        fzero(xb, 4096);
        p = xb + 256;                           /* Inode 2: Stamm        */
        mk_ino(p, 0x41ED, 3, bs, 1UL << sh);
        wr32(p + 40, rootb);
        p = xb + 10 * 256;                      /* Inode 11: lost+found  */
        mk_ino(p, 0x41C0, 2, (unsigned long)nlf << bshift, (unsigned long)nlf << sh);
        for (i = 0; i < nlf; i++)
            wr32(p + 40 + (i << 2), lfb[i]);
        if (jblocks) {
            p = xb + 7 * 256;                   /* Inode 8: Journal      */
            mk_ino(p, 0x8180, 1, jblocks << bshift, (jblocks + j_nind) << sh);
            for (i = 0; i < 60; i++)
                p[40 + i] = jib[i];
        }
#ifdef FAPI32
        if (F_EXT4) {
            fzero(xb + 256 + 40, 60);
            fzero(xb + 10 * 256 + 40, 60);
            k = x_add(xb + 256 + 40, rootb) != 0;
            for (i = 0; i < nlf; i++)
                k |= x_add(xb + 10 * 256 + 40, lfb[i]) != 0;
            if (k)
                goto full;
            wr32(xb + 256 + 32, IF_EXTENTS);
            wr32(xb + 10 * 256 + 32, IF_EXTENTS);
            if (jblocks)
                wr32(xb + 7 * 256 + 32, IF_EXTENTS);
            for (i = 0; i < 16; i++)
                x_inode(i + 1, xb + i * 256, 1);
        }
#endif
        if (wr_secs(gd32(0, 8) << sh, xb, 8))
            goto werr;
    }
    gd_put16(0, 14, (unsigned)ipg - 11);        /* Inodes 1-11 belegt    */
    gd_put16(0, 16, 2);                         /* zwei Verzeichnisse    */

    /* Bitmaps (1 = belegt) */
    fb = fi_ = 0;
    for (g = 0; g < ngrp; g++) {
        l = g_len(g);
        used = l - gd16(g, 12);
        fb += gd16(g, 12);
        fi_ += gd16(g, 14);
        fzero(itb, bs);
        bits_on(itb, 0, (unsigned)used);
        bits_on(itb, (unsigned)l, 8 * bs);
        if (wr_blk(gd32(g, 0), itb))
            goto werr;
#ifdef FAPI32
        if (F_EXT4)
            gd_put16(g, 24, bm_calc(itb, 24));
#endif
        fzero(itb, bs);
        if (g == 0)
            bits_on(itb, 0, 11);
        bits_on(itb, (unsigned)ipg, 8 * bs);
        if (wr_blk(gd32(g, 4), itb))
            goto werr;
#ifdef FAPI32
        if (F_EXT4) {
            gd_put16(g, 26, bm_calc(itb, 26));
            gd_put16(g, 18, g ? GF_INO : 4);    /* 4: Tabelle ist leer  */
            gd_put16(g, 28, (unsigned)ipg - (g ? 0 : 11));
            gd_put16(g, 30, gd_sum(g));
        }
#endif
    }

    /* Superblock */
    wr32(sb, ninodes);
    wr32(sb + 4, nblk);
    wr32(sb + 8, rblk);
    wr32(sb + 12, fb);
    wr32(sb + 16, fi_);
    wr32(sb + 20, first_data);
    wr32(sb + 24, bshift - 10);
    wr32(sb + 28, bshift - 10);
    wr32(sb + 32, bpg);
    wr32(sb + 36, bpg);
    wr32(sb + 40, ipg);
    wr32(sb + 48, now);                         /* s_wtime               */
    wr16(sb + 54, 0xFFFF);                      /* s_max_mnt_count -1    */
    wr16(sb + 56, 0xEF53);
    wr16(sb + 58, 1);                           /* sauber                */
    wr16(sb + 60, 1);                           /* Fehler: weiter        */
    wr32(sb + 64, now);                         /* s_lastcheck           */
    wr32(sb + 76, 1);                           /* dynamische Revision   */
    wr32(sb + 84, first_ino);
    wr16(sb + 88, isize);
    wr32(sb + 92, cmp | (jblocks ? CMP_JOURNAL : 0));
    wr32(sb + 96, inc);
    wr32(sb + 100, roc);
    for (i = 0; i < 16 && flabel[i]; i++)
        sb[120 + i] = (unsigned char)flabel[i];
    if (jblocks) {
        wr32(sb + 0xE0, 8);                     /* s_journal_inum        */
        sb[0xFD] = 1;                           /* s_jnl_backup_type     */
        for (i = 0; i < 60; i++)
            sb[0x10C + i] = jib[i];
        wr32(sb + 0x10C + 64, jblocks << bshift);
    }
    sb[0xFC] = 1;                               /* half_md4              */
    wr32(sb + 0x108, now);                      /* s_mkfs_time           */
    wr16(sb + 0x15C, 32);                       /* s_min_extra_isize     */
    wr16(sb + 0x15E, 32);
    sb[0x160] = 1;                              /* signed_directory_hash */

#ifdef FAPI32
    if (F_EXT4)
        sb[0x175] = 1;                          /* crc32c               */
#endif

    /* Superblock und Deskriptoren in jede Gruppe mit Kopie */
    if (zero_blks(0, 1))                        /* Startblock leer       */
        goto werr;
    for (g = 0; g < ngrp; g++) {
        if (!has_super(g))
            continue;
        gs = g_start(g);
        wr16(sb + 90, (unsigned)g);             /* s_block_group_nr      */
#ifdef FAPI32
        if (F_EXT4)
            wr32(sb + 0x3FC, sb_sum());
#endif
        if (g && zero_blks(gs, 1))
            goto werr;
        if (wr_secs(g ? gs << sh : 2, sb, 2))
            goto werr;
        for (s = 0; s < (gdt_blocks << sh); s++) {
            for (i = 0; i < 512; i++) {
                l = (s << 9) + i;
                sec[i] = l < (ngrp << 5) ? gd(l >> 5)[(unsigned)l & 31] : 0;
            }
            if (wr_secs(((gs + 1) << sh) + s, sec, 1))
                goto werr;
        }
    }
    wr16(sb + 90, 0);
    if (!all_written())                         /* verzoegert Geschriebenes */
        goto werr;
    DosClose(hd);                               /* Kernel haengt neu ein */
    if (ffi.ptype && ffi.ptype != 0x83 &&
        (ffi.flags & FSI_GPT ? gpt_settype(ffi.disk, ffi.hidden, ffi.hidden, GT_LINUX, isec)
                             : ex_ptype(ffi.hidden)))
        puts("Hinweis: Partitionstyp konnte nicht auf 83h gesetzt werden.\n");
    puts("Formatieren beendet (");
    puts(F_NAME);
    puts(", ");
    put_num(n >> 11, 0);
    puts(" MB, Bl\x94" "cke zu ");
    put_num(bs, 0);
    puts(" Byte, ");
    put_num(ninodes, 0);
    puts(" Inodes).\n");
    return 0;
full:
    puts("Kein Platz f\x81r die Verwaltungsdaten.\n");
    DosClose(hd);
    return 3;
werr:
    puts("Schreibfehler.\n");
    DosClose(hd);
    return 3;
}

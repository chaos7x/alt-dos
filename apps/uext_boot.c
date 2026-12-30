/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UEXT.EXE /BOOT - ext2/ext3 startfaehig machen (eingebunden in
 * task_uext.c; SYS ruft es, 6.6):
 *
 *   UEXT X: /BOOT:Pfad\EXTBOOT.BIN
 *
 * EXTBOOT.BIN (boot/extboot.asm) besteht aus zwei Teilen aus demselben
 * Bau: die ersten 1024 Byte kommen in die Sektoren 0 und 1 der Partition
 * (vor dem Superblock, ext2 laesst sie frei), der Rest als Inhalt in den
 * Inode 5, den ext2 fuer einen Startlader vorsieht. Dessen Bloecke werden
 * weiterverwendet, fehlende in den Block-Bitmaps belegt, ueberzaehlige
 * freigegeben; Zaehler je Gruppe und im Superblock stimmen danach. Im
 * BPB des Startcodes setzt UEXT den Partitionsanfang (absolut, auch bei
 * logischen Laufwerken), die Seriennummer (aus der UUID, wie EXT.IFS sie
 * meldet) und die Bezeichnung. Laufwerk gesperrt wie CHKDSK /F; ein
 * offenes Journal (ext3) wird vorher nachgespielt. In der 7.x auch ext4:
 * der Inode 5 bleibt dort ohne Extents, Pruefsummen werden nachgezogen.
 */

#define bt      ((unsigned char *)ib)          /* EXTBOOT.BIN (12 KB)   */
#define BT_MAX  (1024 + 0x1C00)
static unsigned long bt_old[15], bt_new[12];

/* Block b in der Bitmap seiner Gruppe belegen (v = 1) oder freigeben
   und die Zaehler nachziehen -> 0 ok */
static int bt_mark(unsigned long b, int v)
{
    unsigned long g, k;
    unsigned char m, __far *p;
    unsigned fc;
    if (b < first_data || b >= nblk)
        return -1;
    g = (b - first_data) >> bpgsh;
    k = (b - first_data) & (bpg - 1);
    if (rd_blk(gd32(g, 0), db))
        return -1;
    m = (unsigned char)(1 << ((unsigned)k & 7));
    if (((db[(unsigned)(k >> 3)] & m) != 0) == (v != 0))
        return 0;                       /* schon so                      */
    if (v)
        db[(unsigned)(k >> 3)] |= m;
    else
        db[(unsigned)(k >> 3)] &= (unsigned char)~m;
    if (wr_blk(gd32(g, 0), db))
        return -1;
#ifdef FAPI32
    if (x_sum == 2) {
        k = bm_calc(db, 24);
        wr16(gd(g) + 24, k);
        if (GSH == 6)
            wr16(gd(g) + 0x38, k >> 16);
    }
#endif
    p = gd(g) + 12;                     /* bg_free_blocks_count          */
    fc = p[0] | ((unsigned)p[1] << 8);
    fc = v ? fc - 1 : fc + 1;
    p[0] = (unsigned char)fc;
    p[1] = (unsigned char)(fc >> 8);
    wr32(sb + 12, v ? rd32(sb + 12) - 1 : rd32(sb + 12) + 1);
    return 0;
}

/* freien Block suchen und belegen -> Block, 0 = voll */
static unsigned long bt_alloc(void)
{
    unsigned long g, k, cnt, start;
    for (g = 0; g < ngrp; g++) {
        if (!gd16(g, 12))
            continue;
#ifdef FAPI32
        if (gd_flags(g) & GF_BLK)       /* Bitmap noch nicht angelegt    */
            continue;
#endif
        start = first_data + (g << bpgsh);
        cnt = nblk - start < bpg ? nblk - start : bpg;
        if (rd_blk(gd32(g, 0), db))
            return 0;
        for (k = 0; k < cnt; k++)
            if (!(db[(unsigned)(k >> 3)] & (1 << ((unsigned)k & 7))))
                return bt_mark(start + k, 1) ? 0 : start + k;
    }
    return 0;
}

static int bt_gdwrite(void)
{
    unsigned long s0 = (first_data + 1) << sh, ns = ((ngrp << GSH) + 511) >> 9, s;
    unsigned j;
#ifdef FAPI32
    for (s = 0; x_sum && s < ngrp; s++)
        wr16(gd(s) + 30, gd_sum(s));
#endif
    for (s = 0; s < ns; s++) {
        unsigned char __far *p = (unsigned char __far *)MK_FP(gds, (unsigned)s << 9);
        if (rd_secs(s0 + s, sec, 1))
            return -1;
        for (j = 0; j < 512 && ((s << 9) + j) < (ngrp << GSH); j++)
            sec[j] = p[j];
        if (wr_secs(s0 + s, sec, 1))
            return -1;
    }
    return 0;
}

static int bt_inst(unsigned long hidden, unsigned len);

/* EXTBOOT.BIN nach bt lesen -> Laenge, 0 = Fehler (gemeldet) */
static unsigned bt_load(const char *file)
{
    unsigned h, len;
    h = DosOpen(file);
    if (FAPI_FAILED(h)) {
        puts("Startcode nicht gefunden: ");
        puts(file);
        puts("\n");
        return 0;
    }
    len = DosRead(h, bt, BT_MAX + 1);
    DosClose(h);
    if (FAPI_FAILED(len) || len < 1024 + 8 || len > BT_MAX || bt[510] != 0x55 || bt[511] != 0xAA ||
        bt[1024] != 'E' || bt[1025] != 'X' || bt[1026] != 'T' || bt[1027] != 'L' ||
        bt[512] != 'M' || bt[513] != 'U') {
        puts("Der Startcode (EXTBOOT.BIN) ist kaputt oder zu gross.\n");
        return 0;
    }
    return len;
}

#ifndef UEXT_CV                         /* UEXTCV: nur bt_inst (CONVERT) */
static int do_boot(const char *file)
{
    static struct fapi_fsinfo bfi;
    unsigned len = bt_load(file);
    if (!len)
        return 3;
    if (DosQFSInfo(drive, &bfi))
        return 3;
    fix = 1;
    if (open_vol(DRV_OPEN_LOCK))
        return 3;
    return bt_inst(bfi.hidden, len);
}
#endif

/* Startcode in bt (len Byte) auf das gesperrte Laufwerk hd schreiben,
   hidden = Partitionsanfang; schliesst hd -> 0 ok, 3 Fehler */
static int bt_inst(unsigned long hidden, unsigned len)
{
    unsigned nb, k, j;
    unsigned long sz, ser;
    int r;

    r = read_sb();
    if (r) {
        puts(r == 1 ? "Kein ext2/ext3-Datentr\x84ger.\n"
#ifdef FAPI32
                    : "Der Datentr\x84ger hat Merkmale, die AT-DOS nicht kennt.\n");
#else
                    : "Der Datentr\x84ger hat ext4-Merkmale - von ext4 l\x84\xE1t sich nicht starten.\n");
#endif
        DosClose(hd);
        return 3;
    }
    if (load_gd()) {
        puts("Gruppendeskriptoren nicht lesbar.\n");
        DosClose(hd);
        return 3;
    }
    if ((inc & INC_RECOVER) && jino) {
#ifdef UEXT_CV
        if (1) {                        /* nach FAT -> ext nie der Fall  */
#else
        if (j_replay() || read_sb() || load_gd()) {
#endif
            puts("Das Journal l\x84\xE1t sich nicht nachspielen - zuerst CHKDSK /F.\n");
            DosClose(hd);
            return 3;
        }
    }
    sz = len - 1024;
    nb = (unsigned)((sz + bs - 1) >> bshift);
    if (ino_read(5)) {
        puts("Inode 5 nicht lesbar.\n");
        DosClose(hd);
        return 3;
    }
    for (k = 0; k < 15; k++)
        bt_old[k] = rd32(cin + 40 + 4 * k);
    if (bt_old[12] || bt_old[13] || bt_old[14] || (rd32(cin + 32) & IF_EXTENTS)) {
        puts("Inode 5 tr\x84gt schon einen fremden Startlader - nicht ver\x84ndert.\n");
        DosClose(hd);
        return 3;
    }
    /* vorhandene Bloecke weiter nutzen, fehlende belegen, Rest frei */
    for (k = 0; k < 12; k++) {
        if (k < nb && bt_old[k] && bt_old[k] >= first_data && bt_old[k] < nblk)
            bt_new[k] = bt_old[k];
        else {
            if (bt_old[k] && bt_old[k] >= first_data && bt_old[k] < nblk &&
                bt_mark(bt_old[k], 0))
                goto ioerr;
            bt_new[k] = 0;
        }
    }
    for (k = 0; k < nb; k++)
        if (!bt_new[k] && (bt_new[k] = bt_alloc()) == 0) {
            puts("Kein Platz f\x81r den Startlader.\n");
            goto out;
        } else if (bt_mark(bt_new[k], 1))   /* weiterverwendet: belegt  */
            goto ioerr;
    /* Inhalt in die Bloecke */
    for (k = 0; k < nb; k++) {
        for (j = 0; j < bs; j++) {
            unsigned o = (k << bshift) + j;     /* hoechstens 7 KB       */
            db[j] = o < (unsigned)sz ? bt[1024 + o] : 0;
        }
        if (wr_blk(bt_new[k], db))
            goto ioerr;
    }
    /* Inode 5: gewoehnliche Datei, ohne Namen (e2fsck: Bloecke wie bei
       einer Datei, Verweise zaehlt es nicht) */
    now = unix_now();
    if (!rd16(cin))
        wr16(cin, 0x8180);              /* -rw------- wie Linux          */
    wr32(cin + 4, sz);
    wr32(cin + 8, now);                 /* atime, ctime, mtime           */
    wr32(cin + 12, now);
    wr32(cin + 16, now);
    wr32(cin + 20, 0);                  /* dtime                         */
    wr16(cin + 26, 1);                  /* Verweise                      */
    wr32(cin + 28, (unsigned long)nb << sh);
    wr32(cin + 32, 0);                  /* i_flags                       */
    for (k = 0; k < 15; k++)
        wr32(cin + 40 + 4 * k, k < 12 ? bt_new[k] : 0);
    wr32(cin + 108, 0);                 /* Groesse oben                  */
    if (ino_write(5))
        goto ioerr;
#ifdef FAPI32
    if (x_sum == 2) {                   /* Pruefsumme ueber den ganzen Inode */
        k = 4 * isize;
        j = k & (bs - 1);
        if (rd_blk(gd32(0, 8) + (k >> bshift), itb))
            goto ioerr;
        x_inode(5, itb + j, 1);
        if (wr_blk(gd32(0, 8) + (k >> bshift), itb))
            goto ioerr;
    }
#endif
    if (bt_gdwrite())
        goto ioerr;
    /* BPB des Startcodes: Partitionsanfang, Seriennummer, Bezeichnung */
    wr32(bt + 28, hidden);
    ser = be32(sb + 104);
    wr32(bt + 39, ser);
    for (k = 0, j = 1; k < 11; k++) {
        unsigned char c = j ? sb[120 + k] : 0;
        if (!c) {
            j = 0;
            c = ' ';
        } else if (c >= 'a' && c <= 'z')
            c -= 32;
        else if (c < 0x20 || c >= 0x80)
            c = '_';
        bt[43 + k] = c;
    }
    if (wr_secs(0, bt, 2) || wr_sb() || !all_written())
        goto ioerr;
    DosClose(hd);
#ifdef FAPI32
    puts("Startcode f\x81r ext2/ext3/ext4 geschrieben.\n");
#else
    puts("Startcode f\x81r ext2/ext3 geschrieben.\n");
#endif
    return 0;
ioerr:
    puts("Schreibfehler - Datentr\x84ger mit CHKDSK /F pr\x81" "fen.\n");
out:
    wr_sb();                            /* Zaehler, soweit veraendert    */
    bt_gdwrite();
    DosClose(hd);
    return 3;
}

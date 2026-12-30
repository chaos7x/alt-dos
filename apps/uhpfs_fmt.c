/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UHPFS.EXE /FORMAT - HPFS anlegen (eingebunden in task_uhpfs.c)
 *
 *   FORMAT X: /FS:HPFS [/Q] [/V:Bezeichnung]  ->  UHPFS X: /FORMAT ...
 *
 * Aufbau wie tools/mkhpfs.py: Bootblock 0-15 (BPB mit "HPFS    ", Start-
 * code nur eine Meldung - Start von HPFS kommt mit Stufe 3), Superblock
 * 16, Spareblock 17, Bitmap je Band (Band 0 bei 18h, ungerade Baender
 * am Ende, gerade am Anfang), Bitmap-Verzeichnis, Hotfix-Liste mit 16
 * Ersatzsektoren, Schadliste, Codepage 437, Benutzertabelle, Verzeichnis-
 * band (~2 %, hoechstens 4.096 Dnodes = 16.384 Sektoren) in der Mitte mit Bitmap und
 * 8 Reserve-Dnodes, Stamm-Fnode davor, Stamm-Dnode als erster im Band.
 * Belegt wird ueber dieselbe Bitmap "benutzt" wie beim Pruefen. Der letzte
 * Sektor bleibt belegt (Linux liest sonst hinter einer Datei, die bis ans
 * Ende reicht, eine Bitmap zu viel); CHKDSK nimmt das hin.
 */

static struct fapi_fsinfo ffi;
static unsigned char hp_newtype = 0x07; /* hp_ptype: neuer Typ          */

/* Grossschreibung 80h-FFh fuer Codepage 437 (wie mkhpfs.py) */
static const unsigned char up437_pairs[] = {
    0x81, 0x9A, 0x82, 0x45, 0x83, 0x41, 0x84, 0x8E, 0x85, 0x41, 0x86, 0x8F,
    0x87, 0x80, 0x88, 0x45, 0x89, 0x45, 0x8A, 0x45, 0x8B, 0x49, 0x8C, 0x49,
    0x8D, 0x49, 0x91, 0x92, 0x93, 0x4F, 0x94, 0x99, 0x95, 0x4F, 0x96, 0x55,
    0x97, 0x55, 0x98, 0x59, 0xA0, 0x41, 0xA1, 0x49, 0xA2, 0x4F, 0xA3, 0x55,
    0xA4, 0xA5
};

/* Startcode ohne System: Meldung, Taste, INT 19h (wie UFAT32) */
static const unsigned char hp_nosys[] = {
    0xFA, 0x31, 0xC0, 0x8E, 0xD8, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0xFB,
    0xBE, 0x80, 0x7C,                   /* mov si, 7C80h (Text bei 80h)   */
    0xAC, 0x08, 0xC0, 0x74, 0x09,
    0xB4, 0x0E, 0xBB, 0x07, 0x00, 0xCD, 0x10,
    0xEB, 0xF2,
    0x31, 0xC0, 0xCD, 0x16, 0xCD, 0x19
};
static const char hp_msg[] = "\r\nKein Systemdatentr\x84ger - Taste dr\x81" "cken\r\n";

static unsigned char zb[4096];
static unsigned long badl[511];
static unsigned nbad;

/* cnt freie Sektoren ab hint (ausgerichtet) suchen und belegen -> Sektor,
   0 = kein Platz (Sektor 0 ist immer belegt) */
static unsigned long alloc(unsigned long cnt, unsigned long hint, unsigned align)
{
    unsigned long s = hint, k;
    int wrapped = 0;
    for (;;) {
        if (align > 1)
            s = (s + align - 1) & ~(unsigned long)(align - 1);
        if (wrapped && s >= hint)
            return 0;
        if (s + cnt > n) {
            if (wrapped)
                return 0;
            wrapped = 1;
            s = 0;
            continue;
        }
        for (k = 0; k < cnt && !getbit(s + k); k++)
            ;
        if (k == cnt) {
            for (k = 0; k < cnt; k++)
                setbit(s + k);
            nused += cnt;
            return s;
        }
        s += k + 1;
    }
}

static int zero_secs(unsigned long lba, unsigned long k)
{
    unsigned m;
    while (k) {
        m = k > 8 ? 8 : (unsigned)k;
        if (wr_secs(lba, zb, m))
            return -1;
        lba += m;
        k -= m;
    }
    return 0;
}

/* Verzeichniseintrag: ^A^A (first) oder Schluss (last) */
static unsigned mk_ent(unsigned char *e, int first)
{
    unsigned ln = first ? 36 : 32;
    zero(e, ln);
    wr16(e, ln);
    e[2] = first ? 1 : 8;
    e[3] = first ? 0x10 : 0;
    wr32(e + 4, first ? root : 0);
    wr32(e + 8, first ? now : 0);
    wr32(e + 16, first ? now : 0);
    wr32(e + 20, first ? now : 0);
    e[30] = first ? 2 : 1;
    if (first)
        e[31] = e[32] = 1;
    else
        e[31] = 0xFF;
    return ln;
}

/* Partitionstyp auf hp_newtype (07h) setzen (Eintrag mit Anfang start auf der Platte,
   deren Sektor start unseren Bootsektor traegt) -> 1 gesetzt, 0 nicht da */
static int hp_patch(unsigned h, unsigned long at, unsigned long base, unsigned cnt,
                    unsigned long start)
{
    static unsigned long pos;
    unsigned i, k;
    unsigned char *t;
    for (i = 0; i < cnt; i++) {
        t = bb + 446 + i * 16;
        if (!t[4] || t[4] == 5 || t[4] == 0x0F || base + rd32(t + 8) != start)
            continue;
        pos = start;
        if (DosSeek(h, &pos) || DosRead(h, pb, 512) != 512)
            return 0;
        for (k = 0; k < 62 && pb[k] == bootcopy[k]; k++)
            ;
        if (k < 62)
            continue;
        if (t[4] == hp_newtype)
            return 1;
        t[4] = hp_newtype;
        pos = at;
        return DosSeek(h, &pos) || DosWrite(h, bb, 512) != 512 ? -1 : 1;
    }
    return 0;
}

static int hp_ptread(unsigned h, unsigned long at)
{
    static unsigned long pos;
    pos = at;
    return DosSeek(h, &pos) || DosRead(h, bb, 512) != 512 ||
           bb[510] != 0x55 || bb[511] != 0xAA ? -1 : 0;
}

static int hp_ptype(unsigned long start)
{
    static struct fapi_diskinfo di;
    unsigned d, h, i, k;
    int r;
    unsigned long ebr, ext;
    unsigned char *t;

    for (d = 0; DosDiskInfo(d, &di) == 0; d++) {
        if (di.bsize != 512 || !di.nvol)
            continue;
        h = DosOpenDisk(d, DRV_OPEN_LOCK | DRV_OPEN_LBA);
        if (FAPI_FAILED(h))
            continue;
        r = 0;
        ext = 0;
        if (hp_ptread(h, 0) == 0) {
            for (i = 0; i < 4; i++) {
                t = bb + 446 + i * 16;
                if (t[4] == 5 || t[4] == 0x0F)
                    ext = rd32(t + 8);
            }
            r = hp_patch(h, 0, 0, 4, start);
            for (ebr = ext, k = 0; !r && ext && k < 64; k++) {
                if (hp_ptread(h, ebr))
                    break;
                r = hp_patch(h, ebr, ebr, 1, start);
                t = bb + 446 + 16;
                if (t[4] != 5 && t[4] != 0x0F)
                    break;
                ebr = ext + rd32(t + 8);
            }
        }
        DosClose(h);
        if (r)
            return r > 0 ? 0 : -1;
    }
    return -1;
}

/* ein letztes Band von 1 bis 3 Sektoren traegt keine Bitmap: weglassen */
static unsigned long hp_cut(unsigned long k)
{
    return (k & (2 * BAND - 1)) < 4 ? k & ~(2 * BAND - 1) : k;
}

static int do_format(int quick)
{
    static unsigned short dt[2];
    static struct fapi_diskinfo di;
    unsigned long mid, nd, cpdir, cpdata, uid, hotfix, spares, sdn[8], l, s, step, next;
    unsigned i, k, nbs, pct = 0;
    unsigned char *b = pb;

    if (DosQFSInfo(drive, &ffi) || (ffi.flags & (FSI_READONLY | FSI_REMOVABLE))) {
        puts("HPFS gibt es nur f\x81r Festplatten-Partitionen.\r\n");
        return 3;
    }
    n = ffi.sectors;
    if (n < 2048) {
        puts("Das Laufwerk ist f\x81r HPFS zu klein (mindestens 1 MB).\r\n");
        return 3;
    }
    if (n > ((unsigned long)NBMSEG << 19) - 1) {
        puts("Das Laufwerk ist f\x81r HPFS zu gro\xE1 (h\x94" "chstens 32 GB).\r\n");
        return 3;
    }
    n = hp_cut(n);
    nb = (n + BAND - 1) >> 14;
    if (bm_alloc()) {
        puts("Zu wenig Arbeitsspeicher.\r\n");
        return 3;
    }
    hd = DosOpenDrive(drive, DRV_OPEN_LOCK | DRV_OPEN_LBA);
    if (FAPI_FAILED(hd)) {
        puts("Das Laufwerk kann nicht gesperrt werden (Dateien ge\x94" "ffnet?).\r\n");
        return 3;
    }
    now = unix_now();
    if (!flabel[0] && !autom) {         /* wie FORMAT von MS-DOS: fragen */
        static char in[40];
        unsigned m;
        puts("Datentr\x84gerbezeichnung (11 Zeichen, EINGABETASTE f\x81r keine)? ");
        m = DosRead(STDIN, in, sizeof(in) - 1);
        if (FAPI_FAILED(m))
            m = 0;
        in[m] = 0;
        for (m = 0; in[m] && in[m] != '\r' && in[m] != '\n' && m < 11; m++)
            flabel[m] = up(in[m]);
        flabel[m] = 0;
    }

    /* ohne /Q: jeden Sektor lesen, Unlesbares kommt in die Schadliste */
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
            k = n - s > 8 ? 8 : (unsigned)(n - s);
            if (rd_secs(s, zb, k) == 0)
                continue;
            for (i = 0; i < k; i++)
                if (rd_secs(s + i, zb, 1)) {
                    if (s + i < 0x40 || nbad >= 511) {
                        puts("\r\nZu viele oder fehlerhafte Sektoren am Anfang - abgebrochen.\r\n");
                        DosClose(hd);
                        return 3;
                    }
                    badl[nbad++] = s + i;
                    setbit(s + i);
                    nused++;
                }
        }
        puts("\r100 Prozent gepr\x81" "ft\r\n");
        zero(zb, sizeof(zb));
    }

    /* Aufteilung (wie mkhpfs.py) */
    puts("Lege HPFS an...\r\n");
    for (l = 0; l < 0x18; l++)
        setbit(l);
    nused += 0x18;
    for (l = 0; l < nb; l++) {
        s = band_loc(l);
        for (i = 0; i < 4; i++)
            if (s + i < n && !getbit(s + i)) {
                setbit(s + i);
                nused++;
            }
    }
    nbs = (unsigned)((((nb << 2) + 2047) >> 11) << 2);
    bmpdir = alloc(nbs, 0x14, 4);
    hotfix = alloc(4, 0x1C, 4);
    spares = alloc(16, 0x1C, 1);
    badlist = alloc(4, 0x1C, 4);
    cpdir = alloc(1, 0x1C, 1);
    cpdata = alloc(1, 0x1C, 1);
    uid = alloc(8, 0x1C, 1);
    nd = udiv(n, 200);                  /* ~2 % in Dnodes zu 4 Sektoren  */
    if (nd < 8)
        nd = 8;
    if (nd > 0x1000)                    /* Band hoechstens 16.384 Sektoren */
        nd = 0x1000;                    /* (Linux lehnt mehr ab)           */
    ndn = nd;
    nd <<= 2;
    mid = (n >> 1) & ~3UL;
    dbs = alloc(nd, mid, 4);
    dbe = dbs + nd - 1;
    dbbmp = alloc(4, mid, 4);
    for (i = 0; i < 8; i++)
        sdn[i] = alloc(4, mid, 4);
    root = alloc(1, dbs - 8, 1);
    if (!bmpdir || !hotfix || !spares || !badlist || !cpdir || !cpdata || !uid ||
        !dbs || !dbbmp || !sdn[7] || !root) {
        puts("Kein Platz f\x81r die Verwaltungsdaten.\r\n");
        DosClose(hd);
        return 3;
    }

    /* letzten Sektor belegen: Linux (hpfs_alloc_if_possible) liest sonst
       hinter einer Datei, die bis ans Ende reicht, die Bitmap n/16384 */
    if (!getbit(n - 1)) {
        setbit(n - 1);
        nused++;
    }

    /* Bootblock */
    if (zero_secs(0, 0x18))
        goto werr;
    zero(b, 512);
    b[0] = 0xEB; b[1] = 0x3C; b[2] = 0x90;
    for (i = 0; i < 8; i++)
        b[3 + i] = (unsigned char)ATDOS_OEM[i];
    wr16(b + 11, 512);
    b[13] = 1;
    wr16(b + 14, 1);
    if (n < 65536UL)
        wr16(b + 19, (unsigned)n);
    b[21] = 0xF8;
    {
        int ok = ffi.disk && DosDiskInfo(ffi.disk - 1, &di) == 0 && di.heads &&
                 di.spt && di.spt <= 63 && di.heads <= 255;
        wr16(b + 24, ok ? di.spt : 63);
        wr16(b + 26, ok ? di.heads : 255);
    }
    wr32(b + 28, ffi.hidden);
    wr32(b + 32, n);
    b[36] = 0x80;
    b[38] = 0x28;
    DosGetDateTime(dt);
#ifdef FAPI32                           /* der Kernel findet C: daran: auch */
    dt[1] ^= (unsigned short)DosQTicks();   /* zweimal je Sekunde verschieden */
#endif
    wr16(b + 39, dt[1] ^ 0x1234);
    wr16(b + 41, dt[0] + 0x4321);
    for (i = 0, k = 0; i < 11; i++) {
        if (!flabel[i])
            k = 1;
        b[43 + i] = k ? ' ' : (unsigned char)flabel[i];
    }
    if (!flabel[0])
        for (i = 0; i < 11; i++)
            b[43 + i] = (unsigned char)"NO NAME    "[i];
    for (i = 0; i < 8; i++)
        b[54 + i] = (unsigned char)"HPFS    "[i];
    for (i = 0; i < sizeof(hp_nosys); i++)
        b[0x3E + i] = hp_nosys[i];
    for (i = 0; hp_msg[i]; i++)
        b[0x80 + i] = (unsigned char)hp_msg[i];
    b[510] = 0x55; b[511] = 0xAA;
    for (i = 0; i < 62; i++)
        bootcopy[i] = b[i];
    if (wr_secs(0, b, 1))
        goto werr;

    /* Superblock */
    zero(b, 512);
    wr32(b, SB_MAGIC);
    wr32(b + 4, 0xFA53E9C5UL);
    b[8] = 2;
    b[9] = 2;
    wr32(b + 12, root);
    wr32(b + 16, n);
    wr32(b + 20, nbad);
    wr32(b + 24, bmpdir);
    wr32(b + 32, badlist);
    wr32(b + 40, now);                  /* letzte Pruefung               */
    wr32(b + 48, nd);
    wr32(b + 52, dbs);
    wr32(b + 56, dbe);
    wr32(b + 60, dbbmp);
    for (i = 0; i < 11 && flabel[i]; i++)
        b[64 + i] = (unsigned char)flabel[i];
    wr32(b + 96, uid);
    if (wr_secs(16, b, 1))
        goto werr;

    /* Spareblock */
    zero(b, 512);
    wr32(b, SP_MAGIC);
    wr32(b + 4, 0xFA5229C5UL);
    wr32(b + 12, hotfix);
    wr32(b + 20, 16);
    wr32(b + 24, 8);
    wr32(b + 28, 8);
    wr32(b + 32, cpdir);
    wr32(b + 36, 1);
    for (i = 0; i < 8; i++)
        wr32(b + 0x68 + 4 * i, sdn[i]);
    if (wr_secs(17, b, 1))
        goto werr;

    /* Hotfix-Liste (from[16] leer, to[16] = Ersatzsektoren), Schadliste */
    zero(bb, 2048);
    for (i = 0; i < 16; i++)
        wr32(bb + 64 + 4 * i, spares + i);
    if (wr_secs(hotfix, bb, 4) || zero_secs(spares, 16))
        goto werr;
    zero(bb, 2048);
    for (i = 0; i < nbad; i++)
        wr32(bb + 4 + 4 * i, badl[i]);
    if (wr_secs(badlist, bb, 4) || zero_secs(uid, 8))
        goto werr;

    /* Codepage 437 */
    zero(b, 512);
    wr32(b, 0x894521F7UL);
    wr32(b + 4, 1);
    wr16(b + 20, 26);
    wr16(b + 28, 437);
    for (i = 0; i < 128; i++)
        b[32 + i] = (unsigned char)(0x80 + i);
    for (i = 0; i < sizeof(up437_pairs); i += 2)
        b[32 + up437_pairs[i] - 0x80] = up437_pairs[i + 1];
    l = cp_sum(b + 26);
    wr32(b + 8, l);
    if (wr_secs(cpdata, b, 1))
        goto werr;
    zero(b, 512);
    wr32(b, 0x494521F7UL);
    wr32(b + 4, 1);
    wr16(b + 18, 437);
    wr32(b + 20, l);
    wr32(b + 24, cpdata);
    if (wr_secs(cpdir, b, 1))
        goto werr;

    /* Verzeichnisband: Bitmap (1 = frei), Stamm-Dnode = erster im Band */
    zero(bb, 2048);
    for (l = 1; l < ndn; l++)
        bb[(unsigned)(l >> 3)] |= (unsigned char)(1 << ((unsigned)l & 7));
    if (wr_secs(dbbmp, bb, 4))
        goto werr;
    for (i = 0; i < 8; i++)
        if (zero_secs(sdn[i], 4))
            goto werr;
    zero(dn, 2048);
    wr32(dn, DN_MAGIC);
    dn[8] = 1;
    wr32(dn + 12, root);
    wr32(dn + 16, dbs);
    k = 20;
    k += mk_ent(dn + k, 1);
    k += mk_ent(dn + k, 0);
    wr32(dn + 4, k);
    if (wr_secs(dbs, dn, 4))
        goto werr;
    cur_dn = 0xFFFFFFFFUL;

    /* Stamm-Fnode */
    zero(b, 512);
    wr32(b, FN_MAGIC);
    wr32(b + 28, root);
    wr16(b + 54, 0x100);
    b[60] = 7;                          /* frei                           */
    b[61] = 1;                          /* benutzt                        */
    wr16(b + 62, 0x14);
    wr32(b + 64, 0xFFFFFFFFUL);
    wr32(b + 72, dbs);
    wr16(b + 184, 0xC4);
    if (wr_secs(root, b, 1))
        goto werr;

    /* Bitmaps der Baender (1 = frei) und ihr Verzeichnis */
    for (l = 0; l < nb; l++) {
        zero(bb, 2048);
        for (i = 0; i < (unsigned)BAND; i++) {
            s = (l << 14) + i;
            if (s < n && !getbit(s))
                bb[i >> 3] |= (unsigned char)(1 << (i & 7));
        }
        if (wr_secs(band_loc(l), bb, 4))
            goto werr;
    }
    for (k = 0; k < nbs; k += 4) {
        zero(bb, 2048);
        for (i = 0; i < 512 && ((unsigned long)k << 7) + i < nb; i++)
            wr32(bb + 4 * i, band_loc(((unsigned long)k << 7) + i));
        if (wr_secs(bmpdir + k, bb, 4))
            goto werr;
    }
    if (!all_written())                 /* verzoegert Geschriebenes      */
        goto werr;
    DosClose(hd);                       /* Kernel haengt neu ein          */
    if (ffi.flags & FSI_GPT ? gpt_settype(ffi.disk, ffi.hidden, ffi.hidden, GT_DATA, pb)
                            : hp_ptype(ffi.hidden))
        puts("Hinweis: Partitionstyp konnte nicht auf 07h gesetzt werden.\r\n");
    puts("Formatieren beendet (HPFS, ");
    put_num(n >> 11, 0);
    puts(" MB).\r\n");
    if (nbad) {
        put_num(nbad, 0);
        puts(" fehlerhafte Sektoren gesperrt.\r\n");
    }
    return 0;
werr:
    puts("Schreibfehler.\r\n");
    DosClose(hd);
    return 3;
}

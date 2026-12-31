/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * UGROW.EXE: HPFS (eingebunden in task_ugrow.c)
 *
 * HPFS hat je Band zu 16.384 Sektoren eine Bitmap (1 = frei) und ein
 * Verzeichnis dieser Bitmaps, auf das der Superblock zeigt. Neue Baender
 * bekommen ihre Bitmap wie bei FORMAT; das letzte alte, angebrochene Band
 * und das Verzeichnis werden neu in den neuen Platz geschrieben. Umge-
 * schaltet wird mit einem Sektor, dem Superblock (Groesse und Zeiger auf
 * das Verzeichnis) - bis dahin gilt unveraendert das alte Dateisystem.
 * Den letzten Sektor haelt FORMAT belegt (uhpfs_fmt.c); damit er nach dem
 * Wachsen nicht als verloren gilt, gibt ihn vorher UHPFS /F /LAST frei
 * (CONVERT /GROW).
 */
#define BAND    0x4000UL

static unsigned long h_n;               /* neue Groesse                  */
static unsigned long hx_dir, hx_nd, hx_bm;
static unsigned long ho_dir, ho_nd;     /* altes Verzeichnis: wird frei  */

/* Bitmap des Bandes l wie FORMAT: gerade Baender am Anfang, ungerade am
   Ende, sofern dort Platz ist */
static unsigned long h_loc(unsigned long l)
{
    unsigned long s = (l & 1) ? (l << 14) + BAND - 4 : l << 14;
    return s + 4 <= h_n ? s : l << 14;
}

static int h_odir(unsigned long s) { return s >= ho_dir && s < ho_dir + ho_nd; }

static int h_used(unsigned long s, unsigned long from)
{
    return s < from || s >= h_n - 1 ||
           (s >= hx_dir && s < hx_dir + hx_nd) || (s >= hx_bm && s < hx_bm + 4);
}

static int grow_hpfs(void)
{
    static unsigned char sb[512];
    unsigned long on, onb, nb, odir, l, s, part, obm = 0;
    unsigned i, k;

    if (rd_secs(16, sb, 1) || rd32(sb) != 0xF995E849UL || rd32(sb + 4) != 0xFA53E9C5UL)
        return -1;
    on = rd32(sb + 16);
    odir = rd32(sb + 24);
    h_n = psize;
    if (h_n > (256UL << 19) - 1)
        h_n = (256UL << 19) - 1;        /* 64 GB wie UHPFS               */
    /* ein Rest unter 8 Sektoren am Ende traegt kein Band */
    if ((h_n & (BAND - 1)) && (h_n & (BAND - 1)) < 8)
        h_n &= ~(BAND - 1);
    if (on >= h_n)
        return full();
    if (rd_secs(17, cb, 1) || rd32(cb) != 0xF9911849UL || (cb[8] & 1))
        return broken();
    onb = (on + BAND - 1) >> 14;
    nb = (h_n + BAND - 1) >> 14;
    part = on & (BAND - 1);
    hx_nd = ((nb + 511) >> 9) << 2;
    ho_dir = odir;
    ho_nd = ((onb + 511) >> 9) << 2;
    if (h_n - on < hx_nd + 16)
        return noroom();
    if (say("HPFS", on, h_n))
        return 0;

    /* Verzeichnis und Bitmap des angebrochenen Bandes: hinter das alte
       Ende, aber nicht auf eine neue Bitmap */
    s = (on + 3) & ~3UL;
    for (i = 0; ; s += 4) {
        if (s + hx_nd + 4 > h_n - 1)
            return noroom();
        k = 1;
        for (l = onb; l < nb && h_loc(l) < s + hx_nd + 8; l++)
            if (h_loc(l) + 4 > s)
                k = 0;
        if (k)
            break;
    }
    hx_bm = part ? s : 0xFFFFFFF0UL;    /* sonst keine                   */
    hx_dir = s + 4;

    if (part) {
        if (rd_secs(odir + (((onb - 1) >> 9) << 2), cb, 4))
            return ioerr();
        obm = rd32(cb + ((unsigned)(onb - 1) & 511) * 4);
        if (obm < 18 || obm + 4 > on || rd_secs(obm, cb, 4))
            return broken();
        for (i = 0; i < (unsigned)BAND; i++) {
            unsigned char m = (unsigned char)(1 << (i & 7));
            s = ((onb - 1) << 14) + i;
            /* frei: neuer Platz, alte Bitmap, altes Verzeichnis */
            if (s >= on ? !h_used(s, on) : (s >= obm && s < obm + 4) || h_odir(s))
                cb[i >> 3] |= m;
            else if (s >= on)
                cb[i >> 3] &= (unsigned char)~m;
        }
        if (wr_secs(hx_bm, cb, 4))
            return ioerr();
    }
    for (l = onb; l < nb; l++) {
        unsigned long at = h_loc(l);
        zero(cb, 2048);
        for (i = 0; i < (unsigned)BAND; i++) {
            s = (l << 14) + i;
            if (!h_used(s, on) && !(s >= at && s < at + 4))
                cb[i >> 3] |= (unsigned char)(1 << (i & 7));
        }
        if (wr_secs(at, cb, 4))
            return ioerr();
        percent(l - onb + 1, nb - onb);
    }
    for (k = 0; k < (unsigned)hx_nd; k += 4) {
        zero(cb, 2048);
        if (((unsigned long)k << 7) < onb &&
            rd_secs(odir + k, cb, 4))
            return ioerr();
        for (i = 0; i < 512; i++) {
            l = ((unsigned long)k << 7) + i;
            if (l >= onb)
                wr32(cb + i * 4, l < nb ? h_loc(l) : 0);
            else if (part && l == onb - 1)
                wr32(cb + i * 4, hx_bm);
        }
        if (wr_secs(hx_dir + k, cb, 4))
            return ioerr();
    }
    wr32(sb + 16, h_n);                 /* umschalten                    */
    wr32(sb + 24, hx_dir);
    if (flush())
        return ioerr();
    if (wr_secs(16, sb, 1) || flush())
        return fail("Schreibfehler am Superblock, bitte CHKDSK ausf\x81hren.");
    puts("\r\n");
    /* altes Verzeichnis in einem anderen Band freigeben (bleibt der
       Rechner vorher stehen, findet CHKDSK es als verlorene Sektoren) */
    l = odir >> 14;
    if (!part || l != onb - 1) {
        if (rd_secs(hx_dir + ((l >> 9) << 2), cb, 4))
            return ioerr();
        obm = rd32(cb + ((unsigned)l & 511) * 4);
        if (rd_secs(obm, cb, 4))
            return ioerr();
        for (k = 0; k < (unsigned)ho_nd; k++) {
            i = (unsigned)(odir + k) & (unsigned)(BAND - 1);
            cb[i >> 3] |= (unsigned char)(1 << (i & 7));
        }
        if (wr_secs(obm, cb, 4))
            return ioerr();
    }
    if (rd32(boot + 32) == on || rd16(boot + 19) == on) {   /* BPB nachziehen */
        wr16(boot + 19, 0);
        wr32(boot + 32, h_n);
        if (wr_secs(0, boot, 1))
            return fail("Schreibfehler am Bootsektor.");
    }
    return 0;
}

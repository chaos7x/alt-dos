/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - CD-Laufwerke lesen am Stueck (KTEXT4).
 *
 * Ein CD-Block (2048 Byte) war bisher je Zugriff ein eigener Befehl an
 * das Laufwerk, ohne Platten-Cache (der kennt nur 512er-Sektoren). Beim
 * Windows-SETUP von CD (Lesen in 32-KB-Stuecken, je 16 Befehle) waren das
 * in 86Box ~120 KB/s, unter MS-DOS mit MSCDEX ein Vielfaches. Jetzt liest
 * cd_ra bis zu 16 Bloecke (32 KB, unter 4 MB RAM 10 = 20 KB; angelegt
 * beim ersten gelesenen Block) mit einem Befehl in einen eigenen Puffer
 * (unter 16 MB, ohne 64-KB-Grenze - Busmaster/ISA-DMA) und bedient die
 * folgenden Bloecke daraus. Nur fuer Treiber, die beim INIT Bit 80h in
 * count melden (CD-Bloecke am Stueck): IDE.SYS, AIC7XXX.SYS, AHA154X.SYS.
 *
 * Gueltig nur kurz (2 s): ein Medienwechsel dauert laenger. Waehrend der
 * Puffer gefuellt wird (Schlafpunkt im Treiber), liest ein anderer Task
 * wie bisher einzeln in seinen DMABUF.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "../include/drv.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "bcache.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */

int __far kf_dev_read(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel);
unsigned long __far kf_cd_blocks(int d);
void __far kf_kseg_free(unsigned sel);
void __far kf_klock_enter(void);
void __far kf_klock_leave(void);
extern unsigned char blk_nm[NBLK];

/* CD-Bloecke (2048 Byte) gehen am Platten-Cache vorbei. Dateidaten (n > 1)
   kommen bis zu 16 Bloecke = 32 KB je Befehl in einen eigenen Puffer (unter
   4 MB RAM 10); einzelne Bloecke (Verzeichnisse, Deskriptoren) in CD_M
   gemerkte - sonst liest jedes Oeffnen und Suchen sie neu von der CD.
   Beides gilt hoechstens 2 s nach dem Lesen und nicht ueber einen Fehler
   hinweg; ein Medienwechsel dauert laenger. Nur fuer Treiber mit
   DRV_CNT_CDRUN. Die Puffer entstehen beim ersten Zugriff auf eine CD. */
#define CD_N    16
#define CD_NS   10                      /* unter 4 MB RAM: 8 Audiorahmen   */
#define CD_M    8
#define CD_T    200                     /* 2 s in Takten                  */
static unsigned cd_sel, cd_msel, cd_fail, cd_busy, cd_n, cd_max, cd_hand;
static unsigned long cd_lin, cd_mlin, cd_lba, cd_t, cd_mlba[CD_M], cd_mt[CD_M];
static int cd_dev = -1;
static unsigned long cd_end;            /* Ende laut PVD, 0 = noch lesen  */
static unsigned char cd_raw;            /* Puffer haelt Audiorahmen       */
static unsigned char cd_left;           /* ... noch nicht alle abgeholt    */
static int cd_own;                      /* wer sie gelesen hat (Task)     */
extern int current;                     /* kernel.c                       */
unsigned __far kf_ufs_block(unsigned long id, unsigned t);  /* kernel.c   */

/* anderes Laufwerk (oder Fehler): Gemerktes gilt nicht mehr */
static void cd_other(int dev)
{
    unsigned k;
    for (k = 0; k < CD_M; k++)
        cd_mlba[k] = 0xFFFFFFFFUL;
    cd_n = 0;
    cd_end = 0;
    cd_dev = dev;
}

/* Block 16 steht im DMABUF: Groesse des Datentraegers merken. Die Treiber
   melden fuer CDs keine Groesse (blk[].blocks = FFFFFFFFh); ohne sie las
   cd_ra am Ende der CD bis zu 15 Bloecke zu weit, mit Fehlern vom Laufwerk
   und einer Warnung in VMware (gemeldet am 31.12.2026) */
static void cd_pvd(void)
{
    unsigned char __far *b = MK_FP(DMABUF, 0);
    cd_end = b[0] == 1 && b[1] == 'C' && b[2] == 'D' && b[3] == '0' ?
             *(unsigned long __far *)(b + 80) : 0xFFFFFFFFUL;
}

int __far cd_ra(int dev, unsigned long lba, unsigned n)
{
    unsigned k, run = drv[blk[dev].drv].maxcnt;
    int r;
    if (cd_fail || cd_busy)
        return kf_dev_read(dev, lba, 1, 0, 0);
    if (!cd_msel) {                     /* erst, wenn eine CD da ist      */
        r = kf_dev_read(dev, lba, 1, 0, 0);
        if (r || cd_msel || cd_busy)
            return r;
        cd_max = mem_ram_kb() < 4096 ? CD_NS : CD_N;
        if (!cd_sel)
            cd_sel = kseg_dma(cd_max * 2048U, &cd_lin);
        if (!cd_sel || !(cd_msel = kseg_dma(CD_M * 2048U, &cd_mlin)))
            cd_fail = 1;
        return 0;                       /* der Block steht im DMABUF      */
    }
    if (dev != cd_dev)
        cd_other(dev);
    if (!cd_raw && lba >= cd_lba && lba < cd_lba + cd_n && get_ticks() - cd_t < CD_T) {
        far_copy(DMABUF, 0, cd_sel, (unsigned)(lba - cd_lba) << 11, 2048);
        return 0;
    }
    if (n == 1) {
        for (k = 0; k < CD_M; k++)
            if (cd_mlba[k] == lba)
                break;
        if (k < CD_M && get_ticks() - cd_mt[k] < CD_T) {
            far_copy(DMABUF, 0, cd_msel, k << 11, 2048);
            return 0;
        }
        cd_busy = 1;
        r = kf_dev_read(dev, lba, 1, 0, 0);
        cd_busy = 0;
        if (r) {
            cd_dev = -1;                /* evtl. Wechsel: alles vergessen */
            return r;
        }
        if (k == CD_M) {
            k = cd_hand;
            cd_hand = (cd_hand + 1) & (CD_M - 1);
        }
        if (lba == 16)
            cd_pvd();
        far_copy(cd_msel, k << 11, DMABUF, 0, 2048);
        cd_mlba[k] = lba;
        cd_mt[k] = get_ticks();
        return 0;
    }
    n = cd_max < run ? cd_max : run;
    if (blk[dev].blocks - lba < n)
        n = (unsigned)(blk[dev].blocks - lba);
    cd_busy = 1;
    cd_n = 0;
    if (!cd_end) {
        if (kf_dev_read(dev, 16, 1, 0, 0))
            cd_end = 0xFFFFFFFFUL;
        else
            cd_pvd();
    }
    if (lba < cd_end && cd_end - lba < n)   /* dahinter: weitere Sitzung  */
        n = (unsigned)(cd_end - lba);
    if (!n)
        n = 1;
    r = kf_dev_read(dev, lba, n, cd_lin, cd_sel);
    cd_busy = 0;
    if (r) {                            /* Fehler: diesen Block einzeln   */
        cd_dev = -1;
        return n > 1 && !blk_nm[dev] ? kf_dev_read(dev, lba, 1, 0, 0) : -1;
    }
    cd_lba = lba;
    cd_n = n;
    cd_raw = 0;
    cd_t = get_ticks();
    far_copy(DMABUF, 0, cd_sel, 0, 2048);
    return 0;
}

/* ---- Audio-CD fuer ISO9660.IFS (DH_CDDA, 6.7) ---------------------------
   Ein Rahmen (2352 Byte) passt nicht in den DMABUF: gelesen wird in den
   Puffer von cd_ra (8 Rahmen), das Modul holt sich je einen
   halben. 8 Rahmen sind ein Vielfaches von 128 Byte - so bleibt
   NCR5380.SYS im Blockbetrieb. -> 0 ok, 1 Fehler, 2 geht hier nicht */
extern unsigned long dr_phys;           /* kernel.c                       */
extern unsigned dr_sel;
int __far cd_toc(int dev);              /* audio.c, KTEXT5                */
int __far blk_cmd(int dev, unsigned char cmd, unsigned char fn, unsigned long a,
                  unsigned long b, unsigned len);           /* kernel.c   */

unsigned __far cd_dda(unsigned bx, unsigned hi, unsigned lo)
{
    unsigned long lba = ((unsigned long)hi << 16) | lo;
    unsigned n = ((bx >> 8) & 63) + 1;
    int dev = bx & 0xFF, st;
    unsigned w = 1000;

    if (dev >= nblk || blk[dev].drv < 0 || blk[dev].bsize != 2048)
        return 2;
    if (bx & CDDA_TOC) {
        st = cd_toc(dev);
        return st == DRV_OK ? 0 : st == DRV_ERR_CMD ? 2 : 1;
    }
    /* Fuellt ihn gerade ein anderer, oder hat ein anderer Task Rahmen eines
       anderen Laufwerks noch nicht abgeholt (hoechstens 0,2 s - sonst laesen zwei
       Kopien fuer jeden halben Rahmen neu; beim selben Laufwerk hielte der
       Wartende die Laufwerkssperre, die der andere braucht)? Schlafen und
       dabei die Kernelsperre abgeben, sonst kaeme der andere nie dran. */
    for (;;) {
        irq_off();
        if (!cd_busy && (!cd_left || dev == cd_dev || cd_own == current ||
            get_ticks() - cd_t >= 20))
            break;
        if (!--w) {                     /* 10 s: aufgeben                 */
            enable_ints();
            return 1;
        }
        kf_ufs_block(SLEEP_EVENT, 1);   /* kehrt mit STI zurueck          */
    }
    enable_ints();
    if (!cd_sel) {
        cd_busy = 1;
        cd_max = mem_ram_kb() < 4096 ? CD_NS : CD_N;
        cd_sel = kseg_dma(cd_max * 2048U, &cd_lin);
        cd_busy = 0;
        if (!cd_sel)
            return 1;
    }
    if (dev != cd_dev)
        cd_other(dev);
    if (!cd_raw || lba < cd_lba || lba >= cd_lba + cd_n || get_ticks() - cd_t >= CD_T) {
        if (n > 8)
            n = 8;
        cd_busy = 1;
        cd_n = 0;
        cd_left = 0;
        for (;;) {
            dr_phys = cd_lin;
            dr_sel = cd_sel;
            st = blk_cmd(dev, DRV_CDAUDIO, CDA_READ, lba, n, n * CDA_FRAME);
            if (st == DRV_OK || n == 1)
                break;
            n = 1;                      /* Fehler: diesen Rahmen einzeln  */
        }
        cd_busy = 0;
        if (st != DRV_OK) {
            cd_dev = -1;
            return st == DRV_ERR_CMD ? 2 : 1;
        }
        cd_raw = 1;
        cd_lba = lba;
        cd_n = n;
        cd_t = get_ticks();
        cd_left = 1;
        cd_own = current;
    }
    if (bx & CDDA_HALF && lba == cd_lba + cd_n - 1)
        cd_left = 0;                    /* alles abgeholt                 */
    far_copy(DMABUF, 0, cd_sel, (unsigned)(lba - cd_lba) * CDA_FRAME +
             (bx & CDDA_HALF ? CDA_FRAME / 2 : 0), CDA_FRAME / 2);
    return 0;
}

/* Platten (6.6): n > 4 Sektoren am Stueck (DMABUF fasst nur 4) in einen
   eigenen 8-KB-Puffer, alle in den Cache, Sektor 0 nach DMABUF. Anlass
   PowerPoint 4 mit 4 MB: verworfene Codesegmente kamen bei 1-KB-Clustern
   in je einem Befehl je Cluster wieder (1725 Befehle je neuer Folie).
   -> n gelesen, 0 = nicht hier (Puffer belegt/Fehler: wie bisher)

   Seit 6.10 bis 64 Sektoren (32 KB) je Auftrag, lesend wie schreibend,
   wenn der Treiber das meldet (DRV_BIGCNT) und 16 MB RAM da sind: in einer
   VM kostet jeder Auftrag einen Uebergang zum Wirt und einen Interrupt.
   Der groessere Puffer entsteht erst beim ersten solchen Auftrag; sonst
   bleibt es bei 8 KB. */
#define HD_N    16
#define BIG_N   64
#define BIG_RAM 15360                   /* KB                             */

static unsigned hd_sel, hd_busy, hd_fail, hd_max;
static unsigned long hd_lin;
static unsigned char big_fail;
static int bad_dev = -1;                /* hier scheiterte ein Auftrag: in */
static unsigned long bad_lba, bad_end;  /* dem Stueck nur noch einzeln     */

/* so viele Sektoren lohnt es sich, an dev am Stueck zu lesen */
unsigned __far ra_max(int dev)
{
    int d = blk[dev].drv;
    if (d < 0 || drv[d].maxcnt <= HD_N || big_fail || mem_ram_kb() < BIG_RAM)
        return HD_N;
    return drv[d].maxcnt < BIG_N ? drv[d].maxcnt : BIG_N;
}

/* Puffer *sel (*max Sektoren) gegen einen mit BIG_N tauschen; der Aufrufer
   sorgt dafuer, dass ihn gerade niemand benutzt */
static void big_buf(unsigned *sel, unsigned long *lin, unsigned *max)
{
    unsigned s;
    unsigned long l;
    if (big_fail || mem_ram_kb() < BIG_RAM)
        return;
    if (!(s = kseg_dma(BIG_N * 512U, &l))) {
        big_fail = 1;
        return;
    }
    if (*sel)
        kf_kseg_free(*sel);
    *sel = s;
    *lin = l;
    *max = BIG_N;
}

void __far kf_bc_fill(int dev, unsigned long lba, unsigned sel, unsigned off, int st);

int __far hd_ra(int dev, unsigned long lba, unsigned n)
{
    unsigned k;
    if (hd_busy || (dev == bad_dev && lba >= bad_lba && lba < bad_end))
        return 0;                       /* sonst liefe um einen schlechten
                                           Sektor jeder Auftrag noch einmal
                                           durch alle Versuche des Treibers */
    hd_busy = 1;
    if (n > HD_N && hd_max < BIG_N)
        big_buf(&hd_sel, &hd_lin, &hd_max);
    if (!hd_sel && !hd_fail) {
        hd_max = HD_N;
        if (!(hd_sel = kseg_dma(HD_N * 512U, &hd_lin)))
            hd_fail = 1;
    }
    if (!hd_sel) {
        hd_busy = 0;
        return 0;
    }
    if (n > hd_max)
        n = hd_max;
    hd_busy = 1;                        /* bis alles im Cache ist (bc_put
                                           kann beim Verdraengen schlafen) */
    if (kf_dev_read(dev, lba, n, hd_lin, hd_sel)) {
        bad_dev = dev;
        bad_lba = lba;
        bad_end = lba + n;
        hd_busy = 0;
        return 0;
    }
    for (k = 0; k < n; k++)
        kf_bc_fill(dev, lba + k, hd_sel, k << 9, k ? 1 : 3);
    far_copy(DMABUF, 0, hd_sel, 0, 512);
    hd_busy = 0;
    return n;
}

/* MSCDEX (redir.c, dem.c): Block lba von CD-Laufwerk d nach sel:off
   (2048 Byte); 0 = ok, 1 kein Medium, -1 Fehler */
int __far kf_cd_read(int d, unsigned long lba, unsigned sel, unsigned off)
{
    int dev, r;
    if (!kf_cd_blocks(d))
        return -1;
    dev = vol[d].blk;
    kf_klock_enter();
    /* Programme lesen am Stueck. sel 0 = nur der PVD: einzeln, sonst wirft
       cd_size die 32 KB des laufenden Programms weg (31.12.2026)          */
    r = blk_read_n(dev, lba, sel ? CD_N : 1);
    if (!r && sel)                      /* sel 0: im DMABUF lassen        */
        far_copy(sel, off, DMABUF, 0, 2048);
    else if (blk_nm[dev])
        r = 1;
    kf_klock_leave();
    return r;
}

/* ---- Platten-Cache am Stueck schreiben (6.7, 24.12.2026) ----------------
   Bis WB_N (BIG_N) auf der Platte benachbarte geaenderte Sektoren ab Sektor s des
   Blocks i in einen eigenen Puffer sammeln und mit einem Auftrag schreiben;
   vorher ging jeder Sektor (512 Byte) einzeln hinaus. Die Bloecke sind
   dabei belegt (ref Bit 7, wie in bc_wb), das Geaendert-Bit faellt vor dem
   Schreiben: wer waehrenddessen schreibt, setzt es neu. Der Aufrufer haelt
   die Sperre des Geraets und hat Block i schon belegt; er zaehlt ihn auch
   in bc_ndirty herunter.
   -> geschriebene Sektoren, 0 = nichts (Puffer belegt, Fehler: alles wieder
   geaendert, bc_wb schreibt einzeln und meldet) */
#define WB_N    16                      /* ohne DRV_BIGCNT                */

static unsigned wb_sel, wb_busy, wb_fail, wb_max;
static unsigned long wb_lin;
extern unsigned bc_ndirty;
void __far kf_bc_win(unsigned i);
int __far kf_dev_write(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel);

static struct bce __far *bc_e(unsigned i)
{
    return (struct bce __far *)MK_FP(bc_esel[i >> 12], (i & (BC_PER - 1)) * sizeof(struct bce));
}

/* Block mit dem Sektor blba (durch 4 teilbar), wie bc_lookup */
static unsigned bc_find(int dev, unsigned long blba)
{
    unsigned i = BCH(BC_HASHV(dev, (unsigned)blba, (unsigned)(blba >> 16)));
    while (i != BC_END && (BCE(i)->dev != dev || BCE(i)->lba != blba))
        i = BCE(i)->next;
    return i;
}

/* Dateidaten ohne den Umweg ueber DMABUF (6.9, docs/OPTIMIERUNG.md B31):
   ab Byte b des Sektors lba bis zu len Bytes, soweit sie am Stueck im
   Cache-Block (2 KB) stehen, gleich nach sel:off -> Bytes, 0 = nicht im
   Cache. last = der Leser kommt damit ans Ende seines Clusters (ref-Bit
   wie blk_read_n).
   Fehlt die Zielseite noch, entsteht sie beim ersten Zugriff, und das kann
   den Block verdraengen oder schlafen: die Seiten daher vorher anfassen,
   bis es ohne Seitenfehler geht (pf_cnt). Danach unterbricht bis zum Ende
   der Kopie nichts mehr. Boxen (Bildspeicher, eigene Tabellen) nicht. */
extern unsigned pf_cnt;                 /* swap.c                         */
extern unsigned bc_n;
extern unsigned long bc_hits;
int __far bc_copy(int dev, unsigned long lba, unsigned b, unsigned sel,
                  unsigned off, unsigned len, int last)
{
    unsigned i, n, k, s = (unsigned)lba & 3, m = 2048 - (s << 9) - b;
    volatile unsigned char __far *p = MK_FP(sel, off);

    if (!bc_n || ISBOX(current) || blk[dev].bsize != 512)
        return 0;
    if (m > len)
        m = len;
    for (n = 0; ; n++) {
        k = pf_cnt;
        i = p[0];
        i = p[m - 1];                   /* hoechstens zwei Seiten         */
        if (k == pf_cnt)
            break;
        if (n == 3)
            return 0;
    }
    if ((i = bc_find(dev, lba & ~3UL)) == BC_END)
        return 0;
    k = (s << 9) + b;
    for (n = 0; s < 4 && n < b + m && (BCE(i)->valid & (1 << s)); s++)
        n += 512;
    if (!n)
        return 0;
    n -= b;
    if (n > m)
        n = m;
    kf_bc_win(i);
    far_copy(sel, off, bc_wsel, k, n);
    if (last)
        BCE(i)->ref |= 1;
    bc_hits++;
    return (int)n;
}

/* Schreibpuffer fuer max Sektoren -> so viele passen, 0 = belegt/keiner    */
static unsigned wb_get(unsigned max)
{
    if (wb_busy)
        return 0;
    if (max > WB_N && wb_max < BIG_N) {
        wb_busy = 1;
        big_buf(&wb_sel, &wb_lin, &wb_max);
        wb_busy = 0;
    }
    if (!wb_sel && !wb_fail) {
        wb_max = mem_ram_kb() < 4096 ? WB_N / 2 : WB_N;
        if (!(wb_sel = kseg_dma(wb_max * 512U, &wb_lin)))
            wb_fail = 1;
    }
    if (!wb_sel || wb_busy)
        return 0;
    return max > wb_max ? wb_max : max;
}

/* Wechselplatten (USB-Stick, ZIP; 6.10): Dateidaten sel:off, n ganze
   Sektoren ab lba, sofort und am Stueck schreiben. Dort wird nichts
   verzoegert (der Stick kann jederzeit weg sein), darum ging bis dahin jeder
   Sektor einzeln hinaus. -> geschriebene Sektoren (auch weniger als n),
   0 = bitte einzeln (kann der Treiber nicht, Puffer belegt, Fehler: dann
   findet der Rufer den schlechten Sektor), -1 Fehler, -2 schreibgeschuetzt.
   Gewechselt oder abgezogen ist endgueltig: ein zweiter Versuch traefe
   vielleicht schon das naechste Medium */
int __far kf_rem_write(int dev, unsigned long lba, unsigned n, unsigned long phys, unsigned sel);
int __far rem_write(int dev, unsigned long lba, unsigned n, unsigned sel, unsigned off)
{
    unsigned k, i, lim = ra_max(dev);
    int r;

    if (blk[dev].drv < 0 || blk[dev].bsize != 512 || !(drv[blk[dev].drv].used & 4) ||
        lba + n > blk[dev].blocks)
        return 0;
    if (lim > drv[blk[dev].drv].maxcnt)
        lim = drv[blk[dev].drv].maxcnt;
    n = wb_get(n > lim ? lim : n);
    if (n < 2)
        return 0;
    wb_busy = 1;
    far_copy(wb_sel, 0, sel, off, n << 9);
    r = kf_rem_write(dev, lba, n, wb_lin, wb_sel);
    for (k = 0; k < n; k++) {
        if (r == DRV_OK)
            kf_bc_fill(dev, lba + k, wb_sel, k << 9, 0);
        else if (bc_n && (i = bc_find(dev, (lba + k) & ~3UL)) != BC_END)
            BCE(i)->valid &= ~(1 << ((unsigned)(lba + k) & 3));  /* ungewiss */
    }
    wb_busy = 0;
    return r == DRV_OK ? (int)n : r == DRV_ERR_WP ? -2 :
           r == DRV_ERR_CHANGED || r == DRV_ERR_NOTREADY ? -1 : 0;
}

/* DosRead auf ein ganzes Laufwerk (kernel.c dasd_rw): len Byte, ganze Bloecke
   ab lba, nach sel:off. Liest ein Programm der Reihe nach (seq; FORMAT und
   CHKDSK /R, DISKCOPY), holt ein Auftrag gleich bis ra_max Sektoren voraus,
   hoechstens bis ans Ende (left Bloecke, 6.10). Ein Fehler in so einem Stueck
   trifft den Rufer erst beim schlechten Sektor selbst (blk_read_n)
   -> gelesene Byte */
unsigned __far dasd_read(int dev, unsigned long lba, unsigned len, unsigned long left,
                         int seq, unsigned sel, unsigned off)
{
    unsigned bs = blk[dev].bsize, done = 0, n, lim = ra_max(dev);

    if (!seq || lim <= HD_N || len < 4096)
        lim = 1;
    while (done < len && left) {
        if ((n = bc_copy(dev, lba, 0, sel, off + done, left < 4 ? 512 : len - done, 0)) == 0) {
            n = (len - done) / bs;
            if (n < lim)
                n = lim;
            if (n > left)
                n = (unsigned)left;
            if (blk_read_n(dev, lba, n))
                break;
            far_copy(sel, off + done, DMABUF, 0, bs);
            n = bs;
        }
        done += n;
        n /= bs;
        lba += n;
        left -= n;
    }
    return done;
}

int __far bc_gather(unsigned i, unsigned s, unsigned max)
{
    struct bce __far *e = BCE(i);
    int dev = e->dev, r;
    unsigned long lba = e->lba + s;
    unsigned n, t, k, nb = 1, blk_i[BIG_N / 4 + 1];
    unsigned char bits[BIG_N / 4 + 1];

    max = wb_get(max);
    if (!max || !(BCE(i)->dirty & (1 << s)))
        return 0;
    wb_busy = 1;
    blk_i[0] = i;
    bits[0] = 0;
    for (n = 0; n < max; n++) {
        if (s == 4) {                   /* naechster Block auf der Platte */
            s = 0;
            i = bc_find(dev, lba + n);
            if (i == BC_END)
                break;
            e = BCE(i);
            if ((e->ref & 0x80) || !(e->dirty & 1))
                break;
            e->ref |= 0x80;
            blk_i[nb] = i;
            bits[nb++] = 0;
        }
        t = 1 << s;
        if (!(e->dirty & t))
            break;
        kf_bc_win(i);
        far_copy(wb_sel, n << 9, bc_wsel, s << 9, 512);
        e->dirty &= ~t;
        bits[nb - 1] |= t;
        s++;
    }
    for (k = 1; k < nb; k++)            /* bc_ndirty zaehlt Bloecke      */
        if (!BCE(blk_i[k])->dirty && bc_ndirty)
            bc_ndirty--;
    r = kf_dev_write(dev, lba, n, wb_lin, wb_sel);
    for (k = 0; k < nb; k++) {
        e = BCE(blk_i[k]);
        if (r) {
            if (k && !e->dirty)
                bc_ndirty++;
            e->dirty |= bits[k];
        }
        if (k)
            e->ref &= 0x7F;
    }
    wb_busy = 0;
    return r ? 0 : n;
}

/* Groesse einer CD in Bloecken: aus dem PVD (der Treiber kennt sie oft
   nicht), bei einer Audio-CD aus der TOC (Auslauf), sonst vom Blockgeraet.
   Bis 6.7 in dem.c, gehoert aber nicht zur Box (Datei-Manager, DF) */
int __far kf_cd_read(int d, unsigned long lba, unsigned sel, unsigned off);
int __far kf_cdaud(int d, unsigned fn, unsigned long a, unsigned long b);
unsigned long __far cd_size(int d)
{
    unsigned long n = kf_cd_blocks(d);
    if (!kf_cd_read(d, 16, 0, 0)) {
        unsigned char __far *b = MK_FP(DMABUF, 0);
        if (b[1] == 'C' && b[2] == 'D' && b[3] == '0')
            n = *(unsigned long __far *)(b + 80);
    } else if (n && kf_cdaud(d, CDA_TOC, 0, 0) == DRV_OK) {
        unsigned char __far *b = MK_FP(DMABUF, 4);
        unsigned k;
        for (k = 0; k < 100 && b[2] != 0xAA; k++)
            b += 8;
        if (k < 100)
            n = ((unsigned long)((b[4] << 8) | b[5]) << 16) | ((unsigned)b[6] << 8) | b[7];
    }
    return n == 0xFFFFFFFFUL ? 0 : n;   /* sonst zeigte der Datei-Manager
                                           4 TB (Treiber kennt sie nicht) */
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - Ton (FAPI_AUDIO), FM und MIDI fuer Programme und Boxen
 *
 * Bis 6.6 in kernel.c (erstes Codesegment); seit 15.12.2026 hier in
 * KTEXT5, um das volle erste Segment zu entlasten (docs/OPTIMIERUNG.md
 * C1). Einspruenge sind __far: aud_fapi, aud_task_end, kf_box_aud (vdd.c),
 * aud_inuse/aud_reset (Entladen des Treibers). Den Treiber ruft kt_drvreq
 * in kernel.c.
 */
#include "kern.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "ifs.h"
#include "k2.h"
#include "task.h"
#define MIXINI_PARSE
#include "../include/mixini.h"

extern int current;

void __far kt_drvreq(int d, unsigned req);              /* kernel.c */
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);
void __far kf_sleep_ticks(unsigned n);

/* ---- Ton (FAPI_AUDIO) --------------------------------------------------
   Mehrere Programme duerfen das Audiogeraet oeffnen (bis NAUD). Zu hoeren
   ist das Programm der Vordergrund-Sitzung, sonst das zuletzt geoeffnete
   (Musik im Hintergrund, waehrend man in EDIT schreibt). Wer nicht zu
   hoeren ist, laeuft im Echtzeittempo weiter: seine Daten werden nach
   Laenge / Bytes je Takt verworfen - ein Spiel bleibt im Takt und ist
   nach dem Zurueckholen sofort wieder zu hoeren. Der Kernel entscheidet
   bei jedem Schreiben, der Treiber spielt einen Strom (aud_cur). */
#define NAUD 4
static struct {
    signed char   task;                 /* -1 = frei                      */
    unsigned      rate, bpt, seq;       /* bpt: Bytes je Takt (10 ms)     */
    unsigned char ch, bits;
} aud[NAUD] = { { -1 }, { -1 }, { -1 }, { -1 } };
int aud_drv = -1;                       /* kernel.c: DH_AUDREG, Entladen  */
static int aud_cur = -1;
static unsigned aud_seq;
static struct aud_req areq[NAUD + 2];   /* je Programm eine, [NAUD] fuer
                                           START/STOP/MIXER (ein schlafender
                                           Schreiber behaelt seine),
                                           [NAUD + 1] fuer AUD_READ      */
/* Aufnahme (6.6): einer zur Zeit; solange sie laeuft, spielt niemand
   (Schreiber laufen stumm im Echtzeittempo weiter) */
static signed char rec_task = -1;
static signed char mi_task = -1;        /* wer den MIDI-Eingang liest     */

static unsigned aud_call(int r, unsigned fn, unsigned a1, unsigned a2, unsigned a3)
{
    struct aud_req *q = &areq[r];
    q->cmd = DRV_AUDIO;
    q->fn = (unsigned char)fn;
    q->status = DRV_ERR_CMD;
    q->a1 = a1;
    q->a2 = a2;
    q->a3 = a3;
    q->result = 0;
    kt_drvreq(aud_drv, (unsigned)q);
    return q->status;
}

static int aud_find(int t)
{
    int i;
    for (i = 0; i < NAUD; i++)
        if (aud[i].task == t)
            return i;
    return -1;
}

/* ---- Gemerkte Lautstaerken (6.9) ---- */
static unsigned char mixv[MIX_N] =      /* zuletzt gestellt, MIX_NONE: nie */
    { MIX_NONE, MIX_NONE, MIX_NONE, MIX_NONE, MIX_NONE, MIX_NONE };

/* Regler stellen: Treiber beim Start oder spaeter geladen (DEVLOAD, NEWHW,
   SETUP /HW), Karte nach dem Schlaf neu aufgesetzt (apm.c) */
void __far aud_mixset(void)
{
    unsigned c;
    if (aud_drv >= 0)
        for (c = 0; c < MIX_N; c++)
            if (mixv[c] != MIX_NONE)
                aud_call(NAUD, AR_MIXER, c, mixv[c], 0);
}

/* Start: MIXER.INI des Startlaufwerks lesen (include/mixini.h) */
void __far aud_mixboot(int drive)
{
    struct ifs_file f;
    char b[MIX_MAX];
    int n;
    if (ifs_open(drive, "\\DOS\\SYSTEM\\MIXER.INI", &f))
        return;
    n = ifs_read(&f, 0, KDATA, (unsigned)b, sizeof(b));
    ifs_close(&f);
    if (n > 0)
        mix_parse(b, (unsigned)n, mixv);
    aud_mixset();
}

/* wer ist zu hoeren? Vordergrund, sonst der zuletzt geoeffnete */
static int aud_pick(void)
{
    int i, best = -1, fg = -1, fgs = vio_fg(), ov = vio_ovhost();
    for (i = 0; i < NAUD; i++) {
        if (aud[i].task < 0)
            continue;
        if (ov >= 0 && task[aud[i].task].session == ov)
            return i;                   /* Film ueber einer Box (VW_OVER) */
        if (task[aud[i].task].session == fgs && (fg < 0 || aud[i].seq > aud[fg].seq))
            fg = i;
        if (best < 0 || aud[i].seq > aud[best].seq)
            best = i;
    }
    return fg >= 0 ? fg : best;
}

static void aud_stop(void)
{
    if (aud_cur >= 0)
        aud_call(NAUD, AR_STOP, 0, 0, 0);
    aud_cur = -1;
}

static void aud_close(int i)
{
    if (aud_cur == i)
        aud_stop();
    aud[i].task = -1;
}

#define NFM 4
struct aclient {
    signed char   task;                 /* -1 = frei                      */
    unsigned      seq;
    unsigned char rs, need, d1;         /* MIDI: laufender Status         */
    unsigned char prog[16], vol[16];
};
static struct aclient fmc[NFM] = { { -1 }, { -1 }, { -1 }, { -1 } },
                      mdc[NFM] = { { -1 }, { -1 }, { -1 }, { -1 } };
static int fm_cur = -1, md_cur = -1;
static unsigned char fm_boxed;          /* Box im Vordergrund spielt direkt */
static unsigned fm_sel;                 /* NFM * 512 Byte Registerkopien  */
static struct fapi_fmreg fm_buf[64];

static int cl_find(struct aclient *c, int t)
{
    int i;
    for (i = 0; i < NFM; i++)
        if (c[i].task == t)
            return i;
    return -1;
}

/* wer ist zu hoeren? Vordergrund, sonst der zuletzt geoeffnete */
static int cl_pick(struct aclient *c)
{
    int i, best = -1, fg = -1, fgs = vio_fg();
    for (i = 0; i < NFM; i++) {
        if (c[i].task < 0)
            continue;
        if (task[c[i].task].session == fgs && (fg < 0 || c[i].seq > c[fg].seq))
            fg = i;
        if (best < 0 || c[i].seq > c[best].seq)
            best = i;
    }
    return fg >= 0 ? fg : best;
}

void __far aud_task_end(int t)
{
    int i = aud_find(t);
    if (i >= 0)
        aud_close(i);
    if (aud_drv < 0)
        return;
    if (rec_task == t) {
        aud_call(NAUD, AR_RECSTOP, 0, 0, 0);
        rec_task = -1;
    }
    if (mi_task == t) {
        aud_call(NAUD, AR_MIDIIN, 0, 0, 0);
        mi_task = -1;
    }
    if ((i = cl_find(fmc, t)) >= 0) {
        if (fm_cur == i) {
            aud_call(NAUD, AR_FMRESET, 0, 0, 0);
            fm_cur = -1;
        }
        fmc[i].task = -1;
    }
    if ((i = cl_find(mdc, t)) >= 0) {
        if (md_cur == i) {
            aud_call(NAUD, AR_MIDIRESET, 0, 0, 0);
            md_cur = -1;
        }
        mdc[i].task = -1;
    }
}

/* FM und MIDI: dieselbe Vorrangregel. FM: der Kernel haelt je Programm
   alle 512 OPL-Register (Kernelsegment), beim Wechsel laedt er die des
   neuen Programms (Tasten los). MIDI: je Kanal Programm und Lautstaerke,
   beim Wechsel alle Noten aus und den Stand des neuen Programms. */
static unsigned char __far *fm_shadow(int i)
{
    return MK_FP(fm_sel, (unsigned)i * 512u);
}

/* Eine DOS-Box im Vordergrund schreibt direkt auf 388h-38Bh (v86.c
   opl_ports): solange gehoert ihr der Chip, FM-Programme schreiben nur in
   ihre Registerkopie; das laufende wird angehalten. Gibt die Box ihn ab
   (hinten, Parken, Ende), laedt der naechste FMWRITE den Stand neu. */
static void fm_box(int on)
{
    fm_boxed = (unsigned char)on;
    if (on && fm_cur >= 0 && aud_drv >= 0) {
        aud_call(NAUD, AR_FMRESET, 0, 0, 0);
        fm_cur = -1;
    }
}

static unsigned fm_count(void)
{
    unsigned i, n = 0;
    for (i = 0; i < NFM; i++)
        n += fmc[i].task >= 0;
    return n;
}

/* Register des Programms i in den OPL laden (B0h-B8h ohne Taste) */
static void fm_load(int i)
{
    unsigned char __far *sh = fm_shadow(i);
    struct aud_req *q = &areq[NAUD];
    unsigned r, n = 0;
    static const unsigned first[4] = { 0x105, 0x104, 0x001, 0x008 };

    aud_call(NAUD, AR_FMRESET, 0, 0, 0);
    for (r = 0; r < 4 + 2 * 0xD6; r++) {
        unsigned reg = r < 4 ? first[r] : ((r - 4) < 0xD6 ? 0x20 + (r - 4) : 0x120 + (r - 4 - 0xD6));
        unsigned char v = sh[reg], lo = (unsigned char)reg;
        if (lo >= 0xB0 && lo <= 0xB8)
            v &= ~0x20;
        if (lo >= 0xD0 && lo < 0xE0)
            v = sh[reg - 0x10];         /* gibt es nicht - QEMU nimmt es als
                                           C0h-C8h: denselben Wert schreiben */
        fm_buf[n].reg = reg;
        fm_buf[n].val = v;
        if (++n == 64 || r == 4 + 2 * 0xD6 - 1) {
            q->sel = KDATA;
            q->off = (unsigned)fm_buf;
            q->len = n;
            aud_call(NAUD, AR_FMWRITE, 0, 0, 0);
            n = 0;
        }
    }
}

/* MIDI-Strom mitlesen: Programm (Cn) und Lautstaerke (Bn 07) je Kanal */
static void md_track(int i, unsigned char c)
{
    if (c >= 0xF8)
        return;                         /* Echtzeit                      */
    if (c & 0x80) {
        mdc[i].rs = c >= 0xF0 ? 0 : c;
        mdc[i].need = (unsigned char)(((c & 0xF0) == 0xC0 || (c & 0xF0) == 0xD0) ? 1 : 2);
        mdc[i].d1 = 0xFF;
        return;
    }
    if (!mdc[i].rs)
        return;
    if (mdc[i].need == 1) {
        if ((mdc[i].rs & 0xF0) == 0xC0)
            mdc[i].prog[mdc[i].rs & 15] = c;
        return;
    }
    if (mdc[i].d1 == 0xFF) {
        mdc[i].d1 = c;
        return;
    }
    if ((mdc[i].rs & 0xF0) == 0xB0 && mdc[i].d1 == 7)
        mdc[i].vol[mdc[i].rs & 15] = c;
    mdc[i].d1 = 0xFF;                   /* naechstes Paar (laufender Status) */
}

static void md_load(int i)
{
    static unsigned char m[16 * 5];
    struct aud_req *q = &areq[NAUD];
    unsigned k, n = 0;
    aud_call(NAUD, AR_MIDIRESET, 0, 0, 0);
    for (k = 0; k < 16; k++) {
        m[n++] = (unsigned char)(0xC0 | k);
        m[n++] = mdc[i].prog[k];
        m[n++] = (unsigned char)(0xB0 | k);
        m[n++] = 7;
        m[n++] = mdc[i].vol[k];
    }
    q->sel = KDATA;
    q->off = (unsigned)m;
    q->len = n;
    aud_call(NAUD, AR_MIDIWRITE, 0, 0, 0);
}

static unsigned aud_caps(void)
{
    aud_call(NAUD, AR_CAPS, 0, 0, 0);
    return areq[NAUD].result;
}

unsigned __far aud_fapi(unsigned usel, unsigned fn, unsigned a, unsigned b)
{
    int me = PR(current);                       /* Ton gehoert dem Prozess */
    int i = aud_find(me), w;
    struct aud_req *q;

    if (aud_drv < 0)
        return FAPI_ERROR;
    switch (fn) {
    case AUD_CAPS:
        return aud_caps();
    case AUD_FMOPEN:
    case AUD_MIDIOPEN: {
        int fm = fn == AUD_FMOPEN, k;
        if (!(aud_caps() & (fm ? (AUDCAP_OPL2 | AUDCAP_OPL3) : AUDCAP_MPU401)))
            return FAPI_ERROR;
        if (fm && !fm_sel && !(fm_sel = kseg_alloc(NFM * 512UL)))
            return FAPI_ERR_FULL;       /* kein Kernelsegment frei        */
        i = cl_find(fm ? fmc : mdc, me);
        if (i < 0)
            for (i = 0; i < NFM && (fm ? fmc[i].task : mdc[i].task) >= 0; i++)
                ;
        if (i == NFM)
            return FAPI_ERR_INUSE;
        if (fm) {
            unsigned char __far *sh = fm_shadow(i);
            for (k = 0; k < 512; k++)
                sh[k] = (unsigned char)(((k & 0xFF) >= 0x40 && (k & 0xFF) <= 0x55) ? 0x3F : 0);
            fmc[i].task = (signed char)me;
            fmc[i].seq = ++aud_seq;
            if (fm_cur == i)
                fm_cur = -1;
        } else {
            for (k = 0; k < 16; k++) {
                mdc[i].prog[k] = 0;
                mdc[i].vol[k] = 100;
            }
            mdc[i].rs = 0;
            mdc[i].task = (signed char)me;
            mdc[i].seq = ++aud_seq;
            if (md_cur == i)
                md_cur = -1;
        }
        return 0;
    }
    case AUD_FMWRITE: {
        struct fapi_fmreg __far *f = MK_FP(usel, a);
        unsigned k;
        i = cl_find(fmc, me);
        if (i < 0 || b > 512 || !kf_user_ok(usel, a, b * sizeof(*f), 0))
            return FAPI_ERROR;
        for (k = 0; k < b; k++)
            fm_shadow(i)[f[k].reg & 0x1FF] = f[k].val;
        w = fm_boxed ? -1 : cl_pick(fmc);
        if (w == i && fm_cur != i) {
            fm_load(i);                 /* Stand laden (Tasten los) ...  */
            fm_cur = i;
        }
        if (fm_cur == i) {              /* ... und diesen Auftrag dazu   */
            q = &areq[i];
            q->sel = usel;
            q->off = a;
            q->len = b;
            aud_call(i, AR_FMWRITE, 0, 0, 0);
        }
        return 0;
    }
    case AUD_MIDIWRITE: {
        unsigned char __far *m = MK_FP(usel, a);
        unsigned k;
        i = cl_find(mdc, me);
        if (i < 0 || !kf_user_ok(usel, a, b, 0))
            return FAPI_ERROR;
        for (k = 0; k < b; k++)
            md_track(i, m[k]);
        w = cl_pick(mdc);
        if (w == i && md_cur != i) {
            md_load(i);
            md_cur = i;
        }
        if (md_cur == i) {
            q = &areq[i];
            q->sel = usel;
            q->off = a;
            q->len = b;
            aud_call(i, AR_MIDIWRITE, 0, 0, 0);
        }
        return 0;
    }
    case AUD_FMCLOSE:
    case AUD_MIDICLOSE: {
        int fm = fn == AUD_FMCLOSE;
        i = cl_find(fm ? fmc : mdc, me);
        if (i < 0)
            return FAPI_ERROR;
        if (fm) {
            if (fm_cur == i) {
                aud_call(NAUD, AR_FMRESET, 0, 0, 0);
                fm_cur = -1;
            }
            fmc[i].task = -1;
        } else {
            if (md_cur == i) {
                aud_call(NAUD, AR_MIDIRESET, 0, 0, 0);
                md_cur = -1;
            }
            mdc[i].task = -1;
        }
        return 0;
    }
    case AUD_AWE:                               /* Klangbank (AWELOAD)   */
        if (b < sizeof(struct fapi_awecmd) || !kf_user_ok(usel, a, b, 1))
            return FAPI_ERROR;
        q = &areq[NAUD];
        q->sel = usel;
        q->off = a;
        q->len = b;
        return aud_call(NAUD, AR_AWE, 0, 0, 0) == DRV_OK ? 0 : FAPI_ERROR;
    case AUD_OPEN: {
        struct fapi_audfmt __far *f = MK_FP(usel, a);
        unsigned bytes;
        if (!kf_user_ok(usel, a, sizeof(*f), 0))
            return FAPI_ERROR;
        if (i >= 0)
            aud_close(i);
        for (i = 0; i < NAUD && aud[i].task >= 0; i++)
            ;
        if (i == NAUD)
            return FAPI_ERR_INUSE;
        if (aud_call(NAUD, AR_CHECK, f->rate, f->channels, f->bits) != DRV_OK)
            return FAPI_ERROR;
        bytes = (unsigned)f->channels * ((f->bits & ~(AUD_SMALL | AUD_NOWAIT)) >> 3);
        aud[i].rate = f->rate;
        aud[i].ch = f->channels;
        aud[i].bits = f->bits;
        aud[i].bpt = (f->rate / 100) * bytes;
        aud[i].seq = ++aud_seq;
        aud[i].task = (signed char)me;
        return 0;
    }
    case AUD_WRITE:
        if (i < 0 || !kf_user_ok(usel, a, b, 0))
            return FAPI_ERROR;
        w = rec_task >= 0 ? -1 : aud_pick();    /* Aufnahme: alle stumm  */
        if (w == i && aud_cur != i) {           /* wechseln              */
            aud_stop();
            if (aud_call(NAUD, AR_START, aud[i].rate, aud[i].ch, aud[i].bits) == DRV_OK)
                aud_cur = i;
        }
        if (aud_cur == i) {
            q = &areq[i];
            q->sel = usel;
            q->off = a;
            q->len = b;
            aud_call(i, AR_WRITE, 0, 0, 0);
            return b;                           /* Rest ging beim Wechsel unter */
        }
        if (aud[i].bpt && !(aud[i].bits & AUD_NOWAIT))  /* stumm: Echtzeit abwarten */
            kf_sleep_ticks(b / aud[i].bpt + 1);
        return b;
    case AUD_DRAIN:
        if (i >= 0 && aud_cur == i)
            aud_call(i, AR_DRAIN, 0, 0, 0);
        return i >= 0 ? 0 : FAPI_ERROR;
    case AUD_CLOSE:
        if (i < 0)
            return FAPI_ERROR;
        aud_close(i);
        return 0;
    case AUD_MIXER:
        if (aud_call(NAUD, AR_MIXER, a, b, 0) != DRV_OK)
            return FAPI_ERROR;
        if (b != 0xFFFF && a < MIX_N)
            mixv[a] = (unsigned char)(b > 100 ? 100 : b);
        return areq[NAUD].result;
    case AUD_RECOPEN: {
        struct fapi_audfmt __far *f = MK_FP(usel, a);
        if (!(aud_caps() & AUDCAP_REC) || !kf_user_ok(usel, a, sizeof(*f), 0))
            return FAPI_ERROR;
        if (rec_task >= 0 && rec_task != me)
            return FAPI_ERR_INUSE;
        aud_stop();                             /* Wiedergabe endet      */
        if (aud_call(NAUD, AR_RECSTART, f->rate, f->channels, f->bits) != DRV_OK) {
            rec_task = -1;
            return FAPI_ERROR;
        }
        rec_task = (signed char)me;
        return 0;
    }
    case AUD_READ:
        if (rec_task != me || !kf_user_ok(usel, a, b, 1))
            return FAPI_ERROR;
        q = &areq[NAUD + 1];
        q->sel = usel;
        q->off = a;
        q->len = b;
        aud_call(NAUD + 1, AR_READ, 0, 0, 0);
        return areq[NAUD + 1].result;
    case AUD_RECCLOSE:
        if (rec_task != me)
            return FAPI_ERROR;
        aud_call(NAUD, AR_RECSTOP, 0, 0, 0);
        rec_task = -1;
        return areq[NAUD].result;
    case AUD_MIDIINOPEN:
        if (!(aud_caps() & AUDCAP_MIDIIN))
            return FAPI_ERROR;
        if (mi_task >= 0 && mi_task != me)
            return FAPI_ERR_INUSE;
        if (aud_call(NAUD, AR_MIDIIN, 1, 0, 0) != DRV_OK)
            return FAPI_ERROR;
        mi_task = (signed char)me;
        return 0;
    case AUD_MIDIREAD:
        if (mi_task != me || !kf_user_ok(usel, a, b, 1))
            return FAPI_ERROR;
        q = &areq[NAUD];
        q->sel = usel;
        q->off = a;
        q->len = b;
        aud_call(NAUD, AR_MIDIREAD, 0, 0, 0);
        return areq[NAUD].result;
    case AUD_MIDIINCLOSE:
        if (mi_task != me)
            return FAPI_ERROR;
        aud_call(NAUD, AR_MIDIIN, 0, 0, 0);
        mi_task = -1;
        return areq[NAUD].result;
    case AUD_INFO:
        if (!kf_user_ok(usel, a, 64, 1))
            return FAPI_ERROR;
        q = &areq[NAUD];
        q->sel = usel;
        q->off = a;
        return aud_call(NAUD, AR_INFO, 0, 0, 0) == DRV_OK ? 0 : FAPI_ERROR;
    }
    return FAPI_ERROR;
}

/* Ton fuer die virtuelle Sound Blaster der DOS-Boxen (VSB.SYS ueber
   vdd.c, fern gerufen), Puffer im DS des Moduls, ohne Kernelsperre wie FAPI_AUDIO */
unsigned __far kf_box_aud(unsigned usel, unsigned fn, unsigned a, unsigned b)
{
    if (fn == BOX_AUD_FM) {             /* Box nimmt/gibt den OPL-Chip   */
        fm_box(a);
        return 0;
    }
    if (fn == BOX_AUD_FMQ)
        return fm_count();
    return aud_fapi(usel, fn, a, b);
}

/* Treiber entladen (kernel.c drv_unload): noch jemand am Geraet? */
int __far aud_inuse(void)
{
    int k;
    for (k = 0; k < NFM; k++)           /* NAUD == NFM                   */
        if (aud[k].task >= 0 || fmc[k].task >= 0 || mdc[k].task >= 0)
            return 1;
    return rec_task >= 0 || mi_task >= 0;
}

/* ... und danach vergessen */
void __far aud_reset(void)
{
    aud_drv = aud_cur = fm_cur = md_cur = rec_task = mi_task = -1;
}

/* ---- CD-Audio (FAPI_CDAUDIO, 6.6) ---------------------------------------
   kernel.c prueft das Laufwerk (CD, Blockgroesse 2048) und ruft hier; der
   Treiber bekommt DRV_CDAUDIO ueber blk_cmd (Sperre des Geraets, eigener
   DMABUF des Tasks), die Antwort wird aus DMABUF ins DS kopiert. Die TOC
   liest der Kernel in zwei Schritten (Kopf, dann genau die Laenge):
   ATAPI-Laufwerke liefern sonst weniger, als der Befehl verlangt. */
int __far blk_cmd(int dev, unsigned char cmd, unsigned char fn, unsigned long a,
                  unsigned long b, unsigned len);           /* kernel.c */

static unsigned cd_err(int st)
{
    return st == DRV_OK ? 0 : st == DRV_ERR_CMD ? FAPI_ERR_DENIED :
           st == DRV_ERR_NOTREADY ? FAPI_ERR_NOTREADY : FAPI_ERROR;
}

unsigned __far cd_fapi(unsigned usel, int dev, unsigned fn, unsigned p)
{
    struct fapi_cdaudio __far *o = MK_FP(usel, p);
    unsigned char __far *d = MK_FP(DMABUF, 0);
    unsigned char __far *u;
    unsigned n = 0, k;
    int st;

    if (fn > CDA_CLOSE || !kf_user_ok(usel, p, sizeof(*o), 1))
        return FAPI_ERROR;
    if (fn == CDA_TOC || fn == CDA_STATUS) {
        if (!kf_user_ok(usel, o->buf, o->len, 1))
            return FAPI_ERROR;
        n = 16;
        if (fn == CDA_TOC) {
            if ((st = blk_cmd(dev, DRV_CDAUDIO, CDA_TOC, 0, 0, 4)) != DRV_OK)
                return cd_err(st);
            /* Laenge aus den Spuren (erste..letzte + Auslauf); manche
               Laufwerke (86Box) melden im Kopf nur, was die kurze
               Abfrage liefert (2) */
            if (!d[2] || d[3] < d[2] || d[3] > 99)
                return FAPI_ERROR;
            n = 4 + ((unsigned)(d[3] - d[2]) + 2) * 8;
        }
        if (n > o->len)
            n = o->len;
        n &= ~1u;                       /* ATAPI: gerade Byteanzahl       */
    }
    st = blk_cmd(dev, DRV_CDAUDIO, (unsigned char)fn, o->a, o->b, n);
    if (st != DRV_OK && fn == CDA_STOP)     /* SCSI-2: kein STOP PLAY     */
        st = blk_cmd(dev, DRV_CDAUDIO, CDA_PAUSE, 0, 0, 0);
    if (st != DRV_OK)
        return cd_err(st);
    u = MK_FP(usel, o->buf);
    for (k = 0; k < n; k++)
        u[k] = d[k];
    o->len = n;
    return 0;
}

/* MSCDEX-Audio der DOS-Box (redir.c, KTEXT4): Laufwerk d, CDA_* ->
   Treiberstatus, Antwort in DMABUF (TOC ganz, STATUS 16 Byte) */
unsigned long __far kf_cd_blocks(int d);                    /* kernel.c */
int __far cd_toc(int dev)               /* ganze TOC nach DMABUF (auch cdra.c) */
{
    unsigned char __far *x = MK_FP(DMABUF, 0);
    int st;
    if ((st = blk_cmd(dev, DRV_CDAUDIO, CDA_TOC, 0, 0, 4)) != DRV_OK)
        return st;
    if (!x[2] || x[3] < x[2] || x[3] > 99)
        return DRV_ERR_IO;
    return blk_cmd(dev, DRV_CDAUDIO, CDA_TOC, 0, 0,
                   4 + ((unsigned)(x[3] - x[2]) + 2) * 8);
}

int __far kf_cdaud(int d, unsigned fn, unsigned long a, unsigned long b)
{
    int dev, st;
    if (!kf_cd_blocks(d))
        return DRV_ERR_CMD;
    dev = vol[d].blk;
    if (fn == CDA_TOC)
        return cd_toc(dev);
    st = blk_cmd(dev, DRV_CDAUDIO, (unsigned char)fn, a, b, fn == CDA_STATUS ? 16 : 0);
    if (st != DRV_OK && fn == CDA_STOP)
        st = blk_cmd(dev, DRV_CDAUDIO, CDA_PAUSE, 0, 0, 0);
    return st;
}

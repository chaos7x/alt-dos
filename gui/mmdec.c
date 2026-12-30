/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - MMSYSTEM: Anbindung von WAVEDEC.DLL (verdichteter Ton
 * und PCM, das die Karte nicht nimmt: 24/32 Bit, mehr Kanaele; 6.9,
 * gui/wavedec.h, docs/CODEC.md "Tonausgabe der Oberflaeche"). Die DLL kommt
 * mit dem ersten verdichteten Ton in den Speicher und bleibt; der Dekoder
 * selbst (bis 1,3 MB) geht mit dem, der ihn gebraucht hat.
 *
 * Uebersetzt mit GXFLAGS (Modell large, Texte im Code, Daten fern).
 */
#include "mm.h"
#include "wavedec.h"

typedef WORD (FAR PASCAL *WDFN)(struct wd_req FAR *r);
static WDFN wd;
static BYTE wd_no;                      /* gibt es nicht: nicht mehr suchen */
static struct wd_req rq;

static int wd_load(void)
{
    static struct fapi_procaddr pa;
    static char nm[40];
    static WORD mod;
    WORD s = SELOF((void FAR *)&pa);
    if (wd || wd_no)
        return wd != 0;
    wd_no = 1;
    nm[0] = gui_drive();
    fstrncpy(nm + 1, ":\\DOS\\SYSTEM\\WAVEDEC.DLL", sizeof(nm) - 1);
    if (NK_FAILED(fapi_sel(NK_MODULE, s, MODULE_LOAD, OFFOF((void FAR *)nm), OFFOF((void FAR *)&mod)))) {
        glogfn("Ton: keine WAVEDEC.DLL, nur PCM ", 0);
        return 0;
    }
    pa.mod = mod;
    pa.ord = 0;
    fstrncpy(pa.name, "WAVEDEC", sizeof(pa.name));
    if (NK_FAILED(fapi_sel(NK_MODULE, s, MODULE_PROCADDR, OFFOF((void FAR *)&pa), 0)))
        return 0;
    wd = (WDFN)MKFP(pa.sel, pa.off);
    return 1;
}
static WORD wfmt(WORD fn, const WAVEFMT FAR *f)
{
    if (!wd_load())
        return 0;
    rq.fn = fn;
    rq.in = (const BYTE FAR *)f;
    rq.n = WAVEFMTN(f);
    return wd(&rq);
}
WORD dec_can(const WAVEFMT FAR *f) { return wfmt(WD_QUERY, f); }
WORD dec_open(const WAVEFMT FAR *f) { return wfmt(WD_OPEN, f); }
/* Byte je Sekunde; bei ADPCM aus der Blockgroesse, dort steht in Dateien
   auch Falsches (ffmpeg) */
DWORD dec_avg(const WAVEFMT FAR *f)
{
    DWORD r = f->f.nSamplesPerSec, b = f->f.nBlockAlign;
    WORD spb = *(const WORD FAR *)f->x;
    if (f->f.wFormatTag == 1 || f->f.wFormatTag == 3 || f->f.wFormatTag == 0xFFFE)
        return r * f->f.nBlockAlign;
    if (f->f.wFormatTag == 6 || f->f.wFormatTag == 7)
        return r * f->f.nChannels;
    if ((f->f.wFormatTag == 2 || f->f.wFormatTag == 0x11) && f->cb >= 2 && spb > 8)
        return (r / spb) * b + (r % spb) * b / spb;
    return f->f.nAvgBytesPerSec ? f->f.nAvgBytesPerSec : 16000;
}
WORD dec_put(WORD sel, WORD off, WORD n)
{
    rq.fn = WD_PUT;
    rq.in = MKFP(sel, off);
    rq.n = n;
    return wd(&rq);
}
WORD dec_get(WORD FAR *sel, WORD FAR *off)
{
    WORD n;
    rq.fn = WD_GET;
    n = wd(&rq);
    *sel = rq.sel;
    *off = rq.off;
    S->cin = rq.n;
    return n;
}
void dec_op(WORD fn)
{
    rq.fn = fn;
    wd(&rq);
}
void dec_take(WORD n)
{
    rq.n = n;
    dec_op(WD_TAKE);
}
void dec_drop(void)
{
    if (wd && mm_sel && !S->dec)
        dec_op(WD_FREE);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * wavedec.c - WAVEDEC.DLL: ein verdichteter Tonstrom -> PCM, siehe wavedec.h.
 * Sucht den Dekoder in der Liste des Codec-Dienstes (apps/codreg.c) und ruft
 * ihn ueber apps/codblk.c.
 *
 * Eigene DLL neben MSACM.DLL: Hier ruft der Tonthread, dort das Programm -
 * mit gemeinsamen Daten kaemen sie sich in die Quere. Und sie laeuft ohne
 * WIN16.DLL, denn auch Programme der Oberflaeche spielen AVI. Geladen wird sie
 * (DosLoadModule, gui/mmdec.c) mit dem ersten verdichteten Ton.
 *
 * SS ungleich DS (-zu): keine nahen Zeiger auf lokale Variablen.
 */
#define FAPI_NO_IMPL
#include "../apps/fapi.h"
#include "../apps/codstr.h"
#include "wavedec.h"

#define FP(s, o) ((unsigned char __far *)(((unsigned long)(s) << 16) | (unsigned)(o)))

static const struct { unsigned tag; char id[5]; } tags[] = {
    { 0x02, "msad" }, { 0x11, "imaw" }, { 0x06, "alaw" }, { 0x07, "ulaw" },
    { 0x55, "mp3" },  { 0x50, "mp2" },
    { 1, "pcm" }, { 3, "pcm" }, { 0xFFFE, "pcm" }   /* was die Karte nicht nimmt */
};
#define NTAG (sizeof(tags) / sizeof(tags[0]))

static unsigned char fm[64];            /* WAVEFORMATEX samt Anhang          */
static unsigned fmn;                    /* 0 = kein Block geladen            */
static unsigned ip, il;                 /* Eingabe: ab ip liegen il Byte     */
static unsigned po, pl;                 /* fertiger Ton                      */
static unsigned och;                    /* so soll er sein                   */
static unsigned long orate;
static char last;
#define W(o) (*(unsigned *)(fm + (o)))
#define D(o) (*(unsigned long *)(fm + (o)))

/* vorwaerts, darf nach vorn ueberlappen */
void fcopy(void __far *d, const void __far *s, unsigned n);
#pragma aux fcopy = "push ds" "mov ds,dx" "cld" "shr cx,1" "rep movsw" "adc cx,cx" "rep movsb" "pop ds" \
    __parm [__es __di] [__dx __si] [__cx] __modify [__si __di __cx];

/* Zeile in tags, wenn das Format stimmt und ein Dekoder da ist, sonst -1;
   *m = Modul */
static int mdl;
static int find(const unsigned char __far *f, unsigned n)
{
    const unsigned __far *w = (const unsigned __far *)f;
    unsigned i, k;
    unsigned long rate;
    if (n < 16)
        return -1;
    rate = *(const unsigned long __far *)(f + 4);
    if (!w[1] || rate < 4000 || !w[6])
        return -1;
    if (w[0] == 1 || w[0] == 3 || w[0] == 0xFFFE) {
        if (w[1] > 8 || rate > 384000UL || w[6] > 64)
            return -1;
        for (i = k = 0; i < w[6]; i += w[1])    /* Byte je Wert              */
            k++;
        if (i != w[6] || k > 8 || (w[0] == 3 && k != 4 && k != 8) || (w[0] == 1 && k > 4))
            return -1;
        if (w[0] == 0xFFFE && (n < 40 || (w[12] != 1 && w[12] != 3)))
            return -1;
    } else if (w[1] > 2 || rate > 48000UL)
        return -1;
    for (i = 0; i < NTAG && tags[i].tag != w[0]; i++)
        ;
    if (i == NTAG || (w[0] < 0x50 && w[6] > 4096))
        return -1;                      /* groessere Bloecke nimmt WAVE.COD nicht */
    cs_list();
    for (k = 0; k < cs_nmod; k++)
        if (cs_mods[k].kind == 'D' && cs_has(cs_mods[k].what, tags[i].id)) {
            mdl = k;
            return i;
        }
    return -1;
}

static void flush(void)
{
    ip = il = pl = 0;
    last = 0;
}
static void drop(void)
{
    if (fmn)
        cb_close();
    fmn = 0;
    flush();
}
static unsigned open(const unsigned char __far *f, unsigned n)
{
    unsigned i;
    int t;
    unsigned long id;
    if (n > sizeof(fm))
        n = sizeof(fm);
    if (fmn == n) {
        for (i = 0; i < n && fm[i] == f[i]; i++)
            ;
        if (i == n) {
            flush();
            cb_run(CX_FLUSH);
            return 1;
        }
    }
    drop();
    t = find(f, n);
    if (t < 0)
        return 0;
    fcopy(fm, f, n);
    cs_path(cs_mod_path, cs_mods[mdl].file);
    if (cb_load(cs_mod_path))
        return 0;
    fcopy(FP(cb_insel, 0), f, n);
    id = 0;
    for (i = 4; i--; )
        id = id << 8 | (unsigned char)(tags[t].id[i] ? tags[t].id[i] : ' ');
    if (cb_start(0, id, D(4), W(2), 0, n))
        return 0;                       /* cb_start hat freigegeben          */
    fmn = n;
    och = W(2) > 2 ? 2 : W(2);
    for (orate = D(4); orate > 48000UL; )
        orate >>= 1;
    return 1;
}

static unsigned put(const unsigned char __far *p, unsigned n)
{
    if (ip) {                           /* gerufen wird, wenn wenig da ist   */
        fcopy(FP(cb_insel, 0), FP(cb_insel, ip), il);
        ip = 0;
    }
    if (n > cb_inlen - il)
        n = cb_inlen - il;
    fcopy(FP(cb_insel, il), p, n);
    il += n;
    last = 0;
    return n;
}

/* hoechstens ein Stueck dekodieren -> fertige Byte */
static unsigned get(void)
{
    unsigned i, u, rc, k;
    for (k = 0; !pl && (il || last) && k < 64; k++) {
        if (last)
            for (i = 0; i < CODEC_PAD; i++)
                *FP(cb_insel, ip + il + i) = 0;
        cb_req->in = cb_in + ip;
        cb_req->inlen = il;
        cb_req->out = cb_pcm;
        cb_req->opt = last ? CD_LAST : 0;
        rc = cb_run(CX_DECODE);
        if (rc == CR_END || rc == CR_BAD) {
            flush();
            break;
        }
        u = (unsigned)cb_req->used;
        if (u > il)
            u = il;
        ip += u;
        il -= u;
        po = 0;
        pl = (unsigned)cb_req->made;
        if (pl && (cb_req->chans != och || cb_req->rate != orate))
            pl = 0;                     /* passt nicht zum Kopf der Datei    */
        if (!pl && !u) {
            if (last || il == cb_inlen)
                flush();                /* damit ist nichts anzufangen       */
            break;
        }
    }
    return pl;
}

unsigned wd_call(struct wd_req __far *r)
{
    if (r->fn == WD_QUERY)
        return find(r->in, r->n) >= 0;
    if (r->fn == WD_OPEN)
        return open(r->in, r->n);
    if (!fmn)
        return 0;
    switch (r->fn) {
    case WD_PUT:
        return put(r->in, r->n);
    case WD_GET:
        r->sel = cb_pcmsel;
        get();
        r->off = po;
        r->n = il;
        return pl;
    case WD_TAKE:
        if (r->n > pl)
            r->n = pl;
        po += r->n;
        pl -= r->n;
        break;
    case WD_LAST:
        last = 1;
        break;
    case WD_FLUSH:
        flush();
        cb_run(CX_FLUSH);
        break;
    case WD_FREE:
        drop();
        break;
    }
    return 0;
}

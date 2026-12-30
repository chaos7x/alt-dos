/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * MIDI- und IMF-Wiedergabe fuer PLAY.EXE (wird von task_play.c eingebunden)
 *
 * MIDI (Standard-MIDI-Datei, Format 0/1): ueber den MPU-401, wenn da
 * (und nicht /FM), sonst ueber den OPL mit eigenen FM-Instrumenten -
 * 16 Klangfamilien nach General MIDI (Programm / 8) und ein kleines
 * Schlagzeug auf Kanal 10. Stimmen: 9 (OPL2) oder 18 (OPL3), die aelteste
 * wird abgeloest. IMF (AdLib-Musik aus Spielen): Registerpaare mit
 * Wartezeit in 1/560 s (/R:700 fuer 700 Hz).
 *
 * Zeit: Systemtakt 100 Hz (DosQTicks); Wartezeiten werden in 10 ms
 * gerechnet, der Rest in Mikrosekunden mitgefuehrt - ohne 32-Bit-
 * Multiplikation/Division aus der Laufzeitbibliothek (mul16/div32).
 */

#include "oplvoice.h"

/* a / b, auf 65535 begrenzt (div32 darf nicht ueberlaufen) */
static unsigned sdiv(unsigned long a, unsigned b)
{
    if (!b || (a >> 16) >= b)
        return 0xFFFF;
    return div32(a, b);
}

/* ---- Zeit ----------------------------------------------------------- */
static unsigned t_start, t_now10;       /* Startzeit, Soll-Zeit in 10 ms  */
static unsigned long t_us;              /* Rest unter 10 ms               */

static void time_add_us(unsigned long us)
{
    unsigned q;
    t_us += us;
    if (t_us >= 10000UL) {
        q = div32(t_us > 600000000UL ? 600000000UL : t_us, 10000);
        t_now10 += q;
        t_us -= mul16(q, 10000);
    }
}

/* bis zur Soll-Zeit warten; 1 = Esc gedrueckt */
static int wait_until(void)
{
    for (;;) {
        if ((KbdPeek() & 0xFF) == 0x1B) {
            KbdCharIn();
            return 1;
        }
        if ((int)(t_now10 - (unsigned)(DosQTicks() - t_start)) <= 0)
            return 0;
        DosSleep(10);
    }
}

/* use3: OPL3-Betrieb einschalten (MIDI, 18 Stimmen). IMF-Musik ist fuer
   den OPL2 geschrieben: im OPL3-Betrieb waeren ihre Kanaele stumm, weil
   sie in C0h die Ausgaenge links/rechts (Bits 4-5) nicht setzt - dafuer
   bleibt ein OPL3 im OPL2-Betrieb */
static int fm_start(int use3)
{
    unsigned r = FmOpen();
    if (FAPI_FAILED(r)) {
        err(r == FAPI_ERR_INUSE ? "FM-Synthese belegt" :
            r == FAPI_ERR_FULL ? "kein Platz im Kernel f\x81r die FM-Register" :
            "keine FM-Synthese (OPL)", "");
        return -1;
    }
    fm_init(use3);
    return 0;
}

/* ---- MIDI-Datei ------------------------------------------------------- */
#define NTRK 32
static unsigned mseg;                   /* Datei in einem eigenen Segment */
static unsigned long msize;
static struct {
    unsigned pos, end;
    unsigned long next;                 /* Zeit des naechsten Ereignisses */
    unsigned char rs, done;
} trk[NTRK];
static unsigned ntrk;
static int use_mpu;
static unsigned char mb[512];
static unsigned mbn;

static unsigned char MB(unsigned o)
{
    return ((unsigned char __far *)MK_FP(mseg, 0))[o];
}

static unsigned long vlq(unsigned *o, unsigned end)
{
    unsigned long v = 0;
    unsigned char c;
    do {
        if (*o >= end)
            return v;
        c = MB((*o)++);
        v = (v << 7) | (c & 0x7F);
    } while (c & 0x80);
    return v;
}

static void mpu_out(unsigned char c)
{
    mb[mbn++] = c;
    if (mbn == sizeof(mb)) {
        MidiWrite(mb, mbn);
        mbn = 0;
    }
}

static void out_flush(void)
{
    if (use_mpu) {
        if (mbn)
            MidiWrite(mb, mbn);
        mbn = 0;
    } else
        fm_flush();
}

static void midi_event(unsigned char st, unsigned char d1, unsigned char d2)
{
    unsigned ch = st & 15;
    if (use_mpu) {
        mpu_out(st);
        mpu_out(d1);
        if ((st & 0xF0) != 0xC0 && (st & 0xF0) != 0xD0)
            mpu_out(d2);
        return;
    }
    switch (st & 0xF0) {
    case 0x90:
        if (d2) {
            note_on(ch, d1, d2);
            break;
        }
        /* Anschlag 0 = loslassen */
    case 0x80:
        note_off(ch, d1);
        break;
    case 0xB0:
        if (d1 == 7)
            vol[ch] = d2;
        else if (d1 == 120 || d1 == 123)
            all_off(ch);
        break;
    case 0xC0:
        prog[ch] = d1;
        break;
    }
}

static void midi_file(void)
{
    unsigned long tempo = 500000UL, n;
    unsigned div, ust, k, o, t, best, i;
    unsigned long cur = 0, d;
    unsigned char c, st, d1, d2, typ;
    unsigned r;

    /* ganze Datei in ein Segment (hoechstens 64 KB); DosRead nur ins DS */
    DosSeek(h, &zero);
    msize = 0;
    mseg = DosAllocSeg(0);
    if (FAPI_FAILED(mseg) || !mseg) {
        err("nicht gen\x81gend Arbeitsspeicher", "");
        return;
    }
    while ((r = DosRead(h, buf, sizeof(buf))) != 0 && !FAPI_FAILED(r) && msize + r <= 0xFFF0UL) {
        unsigned char __far *dst = MK_FP(mseg, (unsigned)msize);
        for (k = 0; k < r; k++)
            dst[k] = buf[k];
        msize += r;
    }
    if (msize < 14 || MB(0) != 'M' || MB(1) != 'T' || MB(2) != 'h' || MB(3) != 'd') {
        err("keine MIDI-Datei - ", name);
        goto out;
    }
    div = (MB(12) << 8) | MB(13);
    if (div & 0x8000 || div == 0) {
        err("SMPTE-Zeitbasis wird nicht unterst\x81tzt", "");
        goto out;
    }
    o = 8 + ((MB(6) << 8) | MB(7));
    for (ntrk = 0; ntrk < NTRK && (unsigned long)o + 8 <= msize; ) {
        n = ((unsigned long)((MB(o + 4) << 8) | MB(o + 5)) << 16) |
            ((unsigned)MB(o + 6) << 8) | MB(o + 7);
        if (MB(o) == 'M' && MB(o + 1) == 'T' && MB(o + 2) == 'r' && MB(o + 3) == 'k') {
            trk[ntrk].pos = o + 8;
            trk[ntrk].end = (unsigned long)o + 8 + n > msize ? (unsigned)msize : (unsigned)(o + 8 + n);
            trk[ntrk].rs = 0;
            trk[ntrk].done = 0;
            trk[ntrk].next = vlq(&trk[ntrk].pos, trk[ntrk].end);
            ntrk++;
        }
        if ((unsigned long)o + 8 + n > 0xFFF0UL)
            break;
        o += 8 + (unsigned)n;
    }
    use_mpu = (AudCaps() & AUDCAP_MPU401) && !o_fm;
    if (use_mpu) {
        r = MidiOpen();
        if (FAPI_FAILED(r)) {
            err(r == FAPI_ERR_INUSE ? "MIDI belegt" : "MIDI nicht m\x94glich", "");
            goto out;
        }
    } else if (fm_start(1))
        goto out;
    for (k = 0; k < 16; k++) {
        prog[k] = 0;
        vol[k] = 100;
    }
    if (!quiet) {
        puts(use_mpu ? "  MIDI \x81" "ber MPU-401, " : (opl3 ? "  MIDI \x81" "ber FM (OPL3), " : "  MIDI \x81" "ber FM (OPL2), "));
        put_num(ntrk, 0, 0);
        puts(" Spur(en)\r\n");
    }
    ust = sdiv(tempo, div);
    t_start = DosQTicks();
    t_now10 = 0;
    t_us = 0;
    for (;;) {
        best = 0xFFFF;                  /* Spur mit dem fruehesten Ereignis */
        for (t = 0; t < ntrk; t++)
            if (!trk[t].done && (best == 0xFFFF || trk[t].next < trk[best].next))
                best = t;
        if (best == 0xFFFF)
            break;
        if (trk[best].next > cur) {     /* Zeit vergeht: erst ausgeben    */
            out_flush();
            d = trk[best].next - cur;
            while (d) {
                k = d > 60000UL ? 60000u : (unsigned)d;
                time_add_us(mul16(k, ust));
                d -= k;
            }
            cur = trk[best].next;
            if (wait_until()) {
                stop = 1;
                break;
            }
        }
        i = best;
        if (trk[i].pos >= trk[i].end) {
            trk[i].done = 1;
            continue;
        }
        c = MB(trk[i].pos);
        if (c & 0x80) {
            st = c;
            trk[i].pos++;
            if (c < 0xF0)
                trk[i].rs = c;
        } else
            st = trk[i].rs;
        if (st == 0xFF) {               /* Meta: Tempo, Spurende          */
            typ = MB(trk[i].pos++);
            n = vlq(&trk[i].pos, trk[i].end);
            if (typ == 0x51 && n >= 3) {
                tempo = ((unsigned long)MB(trk[i].pos) << 16) |
                        ((unsigned)MB(trk[i].pos + 1) << 8) | MB(trk[i].pos + 2);
                ust = sdiv(tempo, div);
            } else if (typ == 0x2F)
                trk[i].done = 1;
            trk[i].pos += (unsigned)n;
        } else if (st == 0xF0 || st == 0xF7) {  /* SysEx                  */
            n = vlq(&trk[i].pos, trk[i].end);
            if (use_mpu) {
                if (st == 0xF0)
                    mpu_out(0xF0);
                for (k = 0; k < (unsigned)n; k++)
                    mpu_out(MB(trk[i].pos + k));
            }
            trk[i].pos += (unsigned)n;
        } else if (st & 0x80) {
            d1 = MB(trk[i].pos++);
            d2 = 0;
            if ((st & 0xF0) != 0xC0 && (st & 0xF0) != 0xD0)
                d2 = MB(trk[i].pos++);
            midi_event(st, d1, d2);
        } else {
            trk[i].done = 1;            /* kaputt: Spur beenden           */
            continue;
        }
        if (!trk[i].done && trk[i].pos < trk[i].end)
            trk[i].next += vlq(&trk[i].pos, trk[i].end);
        else
            trk[i].done = 1;
    }
    out_flush();
    if (!stop) {                        /* ausklingen lassen              */
        t_now10 += 100;
        wait_until();
    }
    if (use_mpu)
        MidiClose();
    else
        FmClose();
out:
    DosFreeSeg(mseg);
}

/* ---- IMF -------------------------------------------------------------- */
static void imf_file(void)
{
    unsigned len, k, n, delay, imf_us;
    unsigned long left;

    DosSeek(h, &zero);
    if (!rd(buf, 2))
        return;
    len = buf[0] | (buf[1] << 8);       /* Typ 1: Laenge vorn, Typ 0: nicht */
    if (len == 0 || (len & 3)) {
        DosSeek(h, &zero);
        left = 0xFFFFFFFFUL;
    } else
        left = len;
    imf_us = sdiv(1000000UL, imf_rate);     /* Mikrosekunden je IMF-Takt */
    if (fm_start(0))
        return;
    if (!quiet) {
        puts("  IMF \x81" "ber FM (OPL2-Betrieb), ");
        put_num(imf_rate, 0, 0);
        puts(" Hz\r\n");
    }
    t_start = DosQTicks();
    t_now10 = 0;
    t_us = 0;
    while (left && !stop) {
        n = DosRead(h, buf, left < sizeof(buf) ? (unsigned)left & ~3u : sizeof(buf));
        if (FAPI_FAILED(n) || n < 4)
            break;
        left -= n;
        for (k = 0; k + 3 < n; k += 4) {
            fm(buf[k], buf[k + 1]);
            delay = buf[k + 2] | (buf[k + 3] << 8);
            if (delay) {
                fm_flush();
                time_add_us(mul16(delay, imf_us));
                if (wait_until()) {
                    stop = 1;
                    break;
                }
            }
        }
    }
    fm_flush();
    FmClose();
}

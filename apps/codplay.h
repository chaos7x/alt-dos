/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * codplay.h - Ton ueber einen Dekoderblock abspielen, Teil von PLAY
 * (6.9, docs/CODEC.md). Der Haupt-Thread liest und dekodiert in
 * einen Ring im Fenster, ein zweiter schreibt ihn auf die Karte.
 */
#define NRING 16
/* Plaetze 0 bis rslots - 1, einer bleibt frei; die Zeiger laufen am Ende um
   (nicht erst bei 256: rslots ist keine Zweierpotenz) */
#define RNEXT(i) ((unsigned char)((i) + 1 == rslots ? 0 : (i) + 1))
static volatile unsigned char rhead, rtail, rend, rgone;
static unsigned char rslots;            /* so viele Stuecke fasst CB_PCM     */
static unsigned rlen[NRING];
static struct fapi_audfmt rfmt[NRING];
static unsigned gaps;                   /* Ring lief leer                    */
static unsigned char wstk[2048];
static struct fapi_thread wth;
static struct fapi_prty wpr;
static unsigned long c_dec, c_smp;      /* Takte im Dekoder, Werte je Kanal  */

/* Schreiber: oeffnet die Karte selbst (sie gehoert dem Thread) */
static void ringer(void)
{
    static struct fapi_audfmt cur;
    static long left, full;             /* Werte, die der Treiber noch hat   */
    unsigned k, n, t, on = 0, dry = 0;
    left = full = 0;
    t = DosQTicks();
    wpr.scope = PRTYS_THREAD;
    wpr.cls = PRTYC_TIMECRITICAL;
    wpr.id = 0xFFFF;
    DosSetPrty(&wpr);
    while (!stop) {
        n = DosQTicks();
        k = n - t;
        t = n;
        if (on)
            left -= (long)k * (cur.rate / 100);
        if (rhead == rtail && rend)
            break;
        /* Ein leerer Ring allein ist noch keine Pause (der Puffer des Treibers
           fasst je nach Format mehr), ein voller keine Entwarnung: rechnet
           der Haupt-Thread, kommt dieser hier nur alle 50 ms dran */
        if (on && !dry && left + (long)(cur.rate / 100) < 0) {
            dry = 1;
            gaps++;
        }
        if (rhead == rtail) {
            DosSleep(10);
            continue;
        }
        k = rtail;
        if (!on || rfmt[k].rate != cur.rate || rfmt[k].channels != cur.channels) {
            if (on) {
                AudDrain();
                AudClose();
            }
            cur.rate = rfmt[k].rate;
            cur.channels = rfmt[k].channels;
            cur.bits = 16;
            on = !FAPI_FAILED(AudOpen(&cur));
            left = full = 0;
            t = DosQTicks();
            if (!on) {
                rgone = 2;              /* belegt oder Format unmoeglich     */
                break;
            }
        }
        dry = 0;
        if (FAPI_FAILED(fapi_far(FAPI_AUDIO, cb_pcmsel, AUD_WRITE,
                                 k * (unsigned)cb_head.outmax, rlen[k]))) {
            rgone = 2;
            break;
        }
        if (left < 0)
            left = 0;
        left += rlen[k] >> cur.channels;
        n = DosQTicks();
        if (n - t >= 2) {               /* gewartet: Puffer ist voll         */
            left -= (long)(n - t) * (cur.rate / 100);
            t = n;
            if (!full)
                full = left;
            if (left > full >> 1)       /* gleicht nur Gangunterschiede aus:
                                           nach einer Pause wartet der Treiber
                                           auch mit fast leerem Puffer       */
                left = full;
        }
        rtail = RNEXT(rtail);
    }
    if (on) {
        if (!stop && !rgone)
            AudDrain();
        AudClose();
    }
    rgone |= 1;
    DosExitThread(0);
}

static int ring_start(void)
{
    unsigned r;
    wth.ip = (unsigned)ringer;
    wth.sp = (unsigned)&wstk[sizeof(wstk)];
    r = DosCreateThread(&wth);
    if (!FAPI_FAILED(r))
        return 1;
    err("zu wenig Speicher", "");
    return 0;
}

/* n Byte im Segment es von si nach 0 (nach unten, darf ueberlappen) */
void seg_down(unsigned es, unsigned si, unsigned n);
#pragma aux seg_down = "push ds" "mov ds,ax" "mov es,ax" "xor di,di" "cld" \
    "rep movsb" "pop ds" __parm [__ax] [__si] [__cx] __modify [__es __di __si __cx];

static void put_h(unsigned long v)      /* Hundertstel als n,nn             */
{
    static char b[4] = ",00";
    unsigned r = (unsigned)(v % 100);
    put_num(v / 100, 0, 0);
    b[1] = (char)('0' + r / 10);
    b[2] = (char)('0' + r % 10);
    puts(b);
}

/* ID3v2 am Anfang (auch mehrere): Laenge samt Kopf, 0 = keiner */
static unsigned long id3(unsigned long pos)
{
    unsigned long n;
    if (DosSeek(h, &pos) || !rd(buf, 10) ||
        buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3')
        return 0;
    n = ((unsigned long)(buf[6] & 0x7F) << 21) | ((unsigned long)(buf[7] & 0x7F) << 14) |
        ((unsigned)(buf[8] & 0x7F) << 7) | (buf[9] & 0x7F);
    return n + (buf[5] & 0x10 ? 20 : 10);
}

/* fuer den Dateileser (codrd.c) */
unsigned crd_read(unsigned long pos, void __far *p, unsigned n)
{
    unsigned k, i, got = 0;
    if (DosSeek(h, &pos))
        return 0;
    while (got < n) {
        k = n - got > 0x7000 ? 0x7000 : n - got;
        i = fapi_far(FAPI_READ, FP_SEG(p), h, FP_OFF(p) + got, k);
        if (FAPI_FAILED(i))
            break;
        got += i;
        if (i < k)
            break;
    }
    return got;
}

/* lame = 1: MP3 (Strom ohne Behaelter), sonst erkennt codrd.c die Datei */
static void cod_file(const char *block, int lame)
{
    static char path[FAPI_PATHLEN], one[5];
    unsigned long pos = 0, n;
    unsigned have = 0, off = 0, eof = 0, k, i, t, th = 0, shown = 0, w;
    int rc;

    path[0] = 'C';
    if (*o_cod)
        scopy(path, o_cod, sizeof(path));
    else {
        if (!FAPI_FAILED(DosGetEnv("COMSPEC", path, sizeof(path))) && path[1] != ':')
            path[0] = 'C';
        path[1] = 0;
        scat(path, ":\\DOS\\SYSTEM\\", sizeof(path));
        scat(path, block, sizeof(path));
    }
    if (opened) {                       /* WAV davor                         */
        AudDrain();
        AudClose();
        opened = 0;
    }
    k = cb_load(path);
    if (k) {
        err(k == CB_NOFILE ? "Dekoder fehlt - " :
            k == CB_NOCPU ? "Dekoder braucht einen 486 - " :
            k == CB_NOFPU ? "Dekoder braucht einen Koprozessor - " :
            k == CB_NOMEM ? "zu wenig Speicher - " : "kein Dekoder - ", path);
        return;
    }
    if (((o_opt & CO_HALF) && !(cb_head.flags & CF_HALF)) ||
        ((o_opt & CO_MONO) && !(cb_head.flags & CF_MONO)))
        err("der Dekoder kennt /H oder /M nicht", "");
    while ((n = id3(pos)) != 0)
        pos += n;
    if (lame)
        crd.format = crd.rate = crd.chans = crd.off = crd.len = crd.packets = 0;
    else {
        rc = crd_open(pos, MK_FP(cb_insel, 0), cb_inlen);
        if (rc <= 0) {
            err("darin ist nichts, was PLAY spielen kann - ", name);
            cb_close();
            return;
        }
        pos = crd.start;
    }
    if (cb_start(o_opt, crd.format, crd.rate, crd.chans, crd.off, crd.len)) {
        err("der Dekoder nimmt die Datei nicht an - ", name);
        return;
    }
    DosSeek(h, &pos);
    rslots = (unsigned char)(0x10000UL / cb_head.outmax);
    if (rslots > NRING)
        rslots = NRING;
    if (rslots < 2) {
        err("kein Dekoder - ", path);
        cb_close();
        return;
    }
    rhead = rtail = rend = rgone = 0;
    gaps = 0;
    c_dec = c_smp = 0;
    t = DosQTicks();
    for (;;) {
        if ((KbdPeek() & 0xFF) == 0x1B) {
            KbdCharIn();
            stop = 1;
        }
        if (stop || (rgone & 2))
            break;
        if (crd.packets) {
            if (!eof && !have) {
                c_dec += (unsigned)(DosQTicks() - t);
                off = 0;
                have = crd_next(MK_FP(cb_insel, 0), cb_inlen);
                eof = !have;
                for (i = 0; i < CODEC_PAD; i++)
                    ((char __far *)MK_FP(cb_insel, have))[i] = 0;
                t = DosQTicks();
            }
        } else if (!eof && have < (unsigned)cb_head.inmin) {
            c_dec += (unsigned)(DosQTicks() - t);
            if (have)                   /* Rest nach vorn                    */
                seg_down(cb_insel, off, have);
            off = 0;
            /* hoechstens 16 KB: der Ring haelt nur 0,3 s vor */
            k = cb_inlen - have;
            if (k > 0x4000)
                k = 0x4000;
            i = fapi_far(FAPI_READ, cb_insel, h, have, k);
            if (FAPI_FAILED(i))
                i = 0;
            have += i;
            if (i < k) {
                eof = 1;
                for (i = 0; i < CODEC_PAD; i++)
                    ((char __far *)MK_FP(cb_insel, have))[i] = 0;
            }
            t = DosQTicks();
        }
        if (!o_time && RNEXT(rhead) == rtail) {
            c_dec += (unsigned)(DosQTicks() - t);
            DosSleep(10);
            t = DosQTicks();
            continue;
        }
        w = o_time ? 0 : rhead;
        cb_req->in = cb_in + off;
        cb_req->inlen = have;
        cb_req->out = cb_pcm + w * (unsigned)cb_head.outmax;
        cb_req->opt = eof ? CD_LAST : 0;
        rc = cb_run(CX_DECODE);
        off += (unsigned)cb_req->used;
        have -= (unsigned)cb_req->used;
        if (cb_req->made) {
            k = (unsigned)cb_req->made;
            i = (unsigned)cb_req->chans;
            rlen[w] = k;
            rfmt[w].rate = (unsigned)cb_req->rate;
            rfmt[w].channels = (unsigned char)i;
            c_smp += k >> i;
            if (!shown && !quiet) {
                puts("  ");
                puts(cb_head.name);
                puts(", ");
                if (crd.format) {
                    for (k = 0; k < 4; k++)
                        one[k] = ((char *)&crd.format)[k];
                    puts(one);
                    puts(", ");
                }
                if (cb_req->bitrate) {
                    put_num(cb_req->bitrate / 1000, 0, 0);
                    puts(" kbit/s, ");
                }
                put_num(cb_req->rate, 0, 1);
                puts(i == 2 ? " Hz, stereo\r\n" : " Hz, mono\r\n");
            }
            shown = 1;
            if (!o_time) {
                rhead = RNEXT(rhead);
                if (!th && RNEXT(rhead) == rtail) {     /* erst fuellen      */
                    th = 1;
                    if (!ring_start()) {
                        cb_close();
                        return;
                    }
                }
            }
        }
        if (rc == CR_END || rc == CR_BAD)
            break;
        if (rc == CR_MORE && have >= (unsigned)cb_head.inmin && !cb_req->used) {
            off++;                      /* darf nicht vorkommen              */
            have--;
        }
    }
    c_dec += (unsigned)(DosQTicks() - t);
    rend = 1;
    if (!th && rhead && !stop)          /* kuerzer als der Ring              */
        th = ring_start();
    while (th && !(rgone & 1))
        DosSleep(10);
    if (!shown && !stop)
        err("keine Tondaten - ", name);
    else if (rgone & 2)
        err("Audioger\x84t belegt oder Format nicht m\x94glich", "");
    if (shown && !quiet && gaps) {
        put_num(gaps, 0, 0);
        puts(cb_head.flags & CF_HALF ?
             " Aussetzer: der Rechner kommt nicht nach (/H und /M brauchen weniger)\r\n" :
             " Aussetzer: der Rechner kommt nicht nach\r\n");
    }
    if (shown && o_time) {
        n = c_smp / ((unsigned)cb_req->rate / 100);     /* 1/100 s           */
        puts("  ");
        put_h(n);
        puts(" s Ton, Rechenzeit ");
        put_h(c_dec);
        puts(" s = ");
        put_h(n ? c_dec * 10000 / n : 0);
        puts(" %, ");
        put_num(cb_req->errors, 0, 0);
        puts(" Fehler\r\n");
    }
    cb_close();
}

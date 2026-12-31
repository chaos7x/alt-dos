/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RMAGIC.EXE - Spieler der ReelMagic-Nachbildung (docs/REELMAGIC.md)
 *
 * VRMAGIC.SYS startet ihn, sobald ein Spiel in der DOS-Box seinen ersten
 * Film oeffnet. Er fragt das Modul nach dem Stand (RMI_GET), liest die
 * Dateien, laesst RMAGIC.BIN (32 Bit, rmdec.c) dekodieren, spielt den Ton
 * und zeigt den Film samt dem VGA-Bild der Box als Mischbild (VW_OVER).
 * Gibt die Box die Karte frei, endet er.
 *
 * Drei Threads: der erste steuert, dekodiert und zeichnet, einer liest die
 * Dateien voraus, einer schreibt den Ton.
 */
#include "../apps/fapi.h"
#include "../apps/util.h"
#include "rmdec.h"
#include "rmagic.h"

typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;

extern unsigned rm_dsel, rm_csel;
void rm_run(void);
void __cdecl far_words(unsigned ds, unsigned dof, unsigned ss, unsigned sof, unsigned n);

#define NS          RM_NPLAY
#define NCH         4                   /* Stuecke voraus je Film         */
#define NONE        0xFFFF
#define MKFP(s, o)  ((void __far *)(((DWORD)(s) << 16) | (o)))

static struct rw_env __far *env;
static unsigned envsel;
static struct rm_state st;
static struct rm_answer an;
static struct fapi_devioctl ioc;
static struct fapi_viogfx vg;
static struct fapi_vesamode vm;
static struct fapi_w32mem wm;

/* FAPI-Aufruf mit DS = sel (wie in apps/fapios2.h) */
unsigned fapi_far(unsigned fn, unsigned sel, unsigned a1, unsigned a2, unsigned a3);
#pragma aux fapi_far = \
    0x1E                        /* push ds                       */ \
    0xFF 0x36 0x04 0x00         /* push word [4] (Gate: Segment) */ \
    0xFF 0x36 0x02 0x00         /* push word [2] (Gate: Offset)  */ \
    0x8E 0xDE                   /* mov ds, si                    */ \
    0x89 0xE6                   /* mov si, sp                    */ \
    0x36 0xFF 0x1C              /* call far ss:[si]              */ \
    0x83 0xC4 0x04              /* add sp, 4                     */ \
    0x1F                        /* pop ds                        */ \
    __parm [__ax] [__si] [__bx] [__cx] [__dx] \
    __value [__ax] \
    __modify [__bx __cx __dx __si];

/* ---- Dateien: Leser-Thread ---------------------------------------------- */
#define FC_OPEN     1
#define FC_SEEK     2
#define FC_CLOSE    3
struct rd {
    volatile BYTE cmd;                  /* FC_*, der Leser setzt 0        */
    BYTE          ok;                   /* Ergebnis von FC_OPEN           */
    volatile BYTE eof;
    volatile BYTE head, tail;           /* gelesen, verbraucht            */
    unsigned      fd, sel;
    unsigned      len[NCH];
    DWORD         pos;                  /* FC_SEEK                        */
    char          path[80];
};
static struct rd rd[NS];
static volatile BYTE quit;
static BYTE rstk[2048], astk[2048];

static void reader(void)
{
    unsigned i, k, n, did;
    struct rd *r;
    while (!quit) {
        did = 0;
        for (i = 0; i < NS; i++) {
            r = &rd[i];
            if (r->cmd) {
                did = 1;
                if (r->cmd == FC_OPEN) {
                    r->fd = DosOpen(r->path);
                    r->ok = !FAPI_FAILED(r->fd);
                    if (!r->ok)
                        r->fd = NONE;
                } else if (r->cmd == FC_CLOSE) {
                    if (r->fd != NONE)
                        DosClose(r->fd);
                    r->fd = NONE;
                } else
                    fapi_call(FAPI_SEEK, r->fd, (WORD)&r->pos, 0);
                r->head = r->tail = 0;
                r->eof = 0;
                r->cmd = 0;
            }
            if (r->fd == NONE || r->eof || (BYTE)(r->head - r->tail) >= NCH)
                continue;
            k = r->head % NCH;
            n = fapi_far(FAPI_READ, r->sel, r->fd, k * RW_CHUNK, RW_CHUNK);
            if (r->cmd)
                continue;
            if (n >= FAPI_ERR_FIRST)
                n = 0;
            r->len[k] = n;
            if (n)                      /* erst das Stueck, dann das Ende:  */
                r->head++;              /* feed() schliesst sonst zu frueh */
            if (n < RW_CHUNK)
                r->eof = 1;
            did = 1;
        }
        if (!did)
            DosSleep(10);
    }
    DosExitThread(0);
}

static void rcmd(unsigned i, unsigned c)
{
    rd[i].cmd = (BYTE)c;
    while (rd[i].cmd)
        DosSleep(1);
}

/* ---- Ton-Thread: Rahmen aus env->pcm ------------------------------------ */
static volatile BYTE ahead, atail, areset, afail;
static volatile DWORD aclock;           /* Takte seit dem Start (ms10)    */
static volatile WORD arate;
static volatile DWORD awritten;
static struct fapi_audfmt af;
static struct fapi_prty pr;

static void toner(void)
{
    WORD open = 0, tried = 0, idle = 0;
    unsigned n;
    pr.scope = PRTYS_THREAD;
    pr.cls = PRTYC_TIMECRITICAL;
    pr.id = 0xFFFF;
    DosSetPrty(&pr);
    while (!quit) {
        if (areset) {
            ahead = atail = 0;
            awritten = 0;
            areset = 0;
        }
        if (ahead == atail) {
            if (open && ++idle > 30) {  /* 0,3 s still: die Karte gehoert */
                AudClose();             /* wieder dem Spiel               */
                open = 0;
            }
            DosSleep(10);
            continue;
        }
        idle = 0;
        if (arate != open && (!afail || tried != arate)) {
            if (open)
                AudClose();
            af.rate = tried = arate;
            af.channels = 2;
            af.bits = 16;
            open = FAPI_FAILED(AudOpen(&af)) ? 0 : arate;
            afail = !open;
        }
        if (open) {
            n = fapi_far(FAPI_AUDIO, envsel, AUD_WRITE,
                         (WORD)(DWORD)env->pcm[atail % RW_NPCM], RW_PCM);
            if (FAPI_FAILED(n)) {       /* Karte weg                      */
                AudClose();
                open = 0;
                afail = 1;
            }
        }
        if (!open)                      /* ohne Karte: im Takt verwerfen,  */
            while (!areset && !quit &&  /* sonst liefe der Ton dem Bild    */
                   awritten > (aclock + 50) * (arate / 25))     /* davon   */
                DosSleep(10);
        if (!areset) {
            awritten += RW_PCM;
            atail++;
        }
    }
    if (open)
        AudClose();
    DosExitThread(0);
}

static void sound_reset(void)
{
    aclock = 0;
    areset = 1;
    while (areset)
        DosSleep(1);
}

/* ---- Filme --------------------------------------------------------------- */
#define FS_NONE     0
#define FS_PROBE    1                   /* geoeffnet, Koepfe fehlen noch  */
#define FS_READY    2
struct film {
    BYTE  state, gen, cgen, sgen;
    BYTE  on;                           /* laeuft                         */
    BYTE  pic, ended, vend, aend;
    BYTE  audio;                        /* hat Ton                        */
    WORD  rate;
    WORD  t0;                           /* Takt beim Start                */
    WORD  tl;
    DWORD ms10;                         /* Takte seit dem Start           */
    BYTE  nulls;                        /* vergebliche Versuche am Ende   */
    WORD  told;                         /* zuletzt gemeldete 4-KB-Stelle  */
    DWORD bytes;                        /* an den Dekoder gegeben         */
};
static struct film fm[NS];
static int show = -1, voice = -1;       /* Film im Bild, Film mit Ton     */
static BYTE dirty;                      /* Bild neu mischen               */

static long rx(unsigned fn, int c, long a, long b)
{
    env->fn = fn;
    env->c = c;
    env->a = a;
    env->b = b;
    rm_run();
    return env->r[0];
}

static unsigned wmem(DWORD off, DWORD len, unsigned op)
{
    wm.off = off;
    wm.len = len;
    wm.op = op;
    return fapi_call(FAPI_SEGCTL, SEG_W32MEM, rm_dsel, (WORD)&wm);
}

static unsigned modul(unsigned fn, void *b, unsigned n)
{
    scopy(ioc.name, RM_DRIVER, sizeof(ioc.name));
    ioc.fn = (BYTE)fn;
    ioc.len = n;
    ioc.buf = (WORD)b;
    return FAPI_FAILED(DosDevIOCtl(&ioc));
}

static void answer(unsigned i, unsigned op)
{
    an.slot = (BYTE)i;
    an.gen = fm[i].gen;
    an.cgen = fm[i].cgen;
    an.op = (BYTE)op;
    an.bytes = fm[i].bytes;             /* Stelle des Dekoders            */
    if (fm[i].state)
        an.bytes -= RW_FEED - rx(RX_ROOM, i, 0, 0);
    fm[i].told = (WORD)((an.bytes + 4095) >> 12);
    modul(RMI_SET, &an, sizeof(an));
}

static void feed(unsigned i)
{
    struct rd *r = &rd[i];
    unsigned k;
    while (r->head != r->tail && rx(RX_ROOM, i, 0, 0) >= RW_CHUNK) {
        k = r->tail % NCH;
        rx(RX_FEED, i, RW_STAGE + ((DWORD)i << 16) + k * (DWORD)RW_CHUNK, r->len[k]);
        fm[i].bytes += r->len[k];
        r->tail++;
    }
    if (r->eof && r->head == r->tail && !fm[i].ended) {
        rx(RX_END, i, 0, 0);
        fm[i].ended = 1;
    }
}

static void film_close(unsigned i)
{
    if (fm[i].state == FS_NONE)
        return;
    rcmd(i, FC_CLOSE);
    wmem(RW_HEAP + i * RW_HEAPLEN, RW_HEAPLEN, W32M_FREE);
    fm[i].state = FS_NONE;
    if (show == (int)i) {
        show = -1;
        dirty = 1;
    }
    if (voice == (int)i) {
        sound_reset();
        voice = -1;
    }
}

static void film_open(unsigned i, const struct rm_play *p)
{
    struct film *f = &fm[i];
    unsigned k;
    for (k = 0; k < sizeof(*f); k++)
        ((BYTE *)f)[k] = 0;
    f->gen = p->gen;
    f->cgen = 0;
    f->sgen = p->sgen;
    scopy(rd[i].path, p->path, sizeof(rd[i].path));
    rcmd(i, FC_OPEN);
    if (!rd[i].ok || wmem(RW_HEAP + i * RW_HEAPLEN, RW_HEAPLEN, W32M_COMMIT)) {
        rcmd(i, FC_CLOSE);
        an.flags = 0;
        answer(i, RMA_OPEN);
        f->state = FS_NONE;
        return;
    }
    rx(RX_OPEN, i, 0, 0);
    f->state = FS_PROBE;
}

static void film_probe(unsigned i, const struct rm_play *p)
{
    struct film *f = &fm[i];
    long r;
    feed(i);
    r = rx(RX_PROBE, i, p->key, 0);
    if (!r)
        return;
    if (r < 0) {
        film_close(i);
        an.flags = 0;
        answer(i, RMA_OPEN);
        return;
    }
    an.flags = (BYTE)env->r[1];
    an.w = (WORD)env->r[2];
    an.h = (WORD)env->r[3];
    f->rate = (WORD)env->r[4];
    f->audio = (an.flags & RMF_AUDIO) != 0;
    f->state = FS_READY;
    if (rx(RX_VIDEO, i, 0, p->key) > 0)
        f->pic = 1;                     /* erstes Bild gleich bereit      */
    answer(i, RMA_OPEN);
}

static void film_seek(unsigned i, DWORD pos)
{
    struct film *f = &fm[i];
    rd[i].pos = pos;
    rcmd(i, FC_SEEK);
    rx(RX_FLUSH, i, 0, 0);
    f->bytes = pos;
    f->ended = f->vend = f->aend = f->nulls = 0;
    if (voice == (int)i)
        sound_reset();
    f->t0 = DosQTicks();
    f->ms10 = 0;
    rx(RX_START, i, 0, 0);
}

static void film_start(unsigned i, const struct rm_play *p)
{
    struct film *f = &fm[i];
    f->cgen = p->cgen;
    if (f->vend)                        /* war zu Ende: von vorn          */
        film_seek(i, 0);
    if (f->audio && f->rate) {
        if (voice >= 0 && voice != (int)i)
            rx(RX_NOAUDIO, voice, 0, 0);
        rx(RX_NOAUDIO, i, 1, 0);        /* war er abgestellt: wieder an   */
        sound_reset();
        voice = i;
        arate = f->rate;
    } else if (f->audio)
        rx(RX_NOAUDIO, i, 0, 0);
    f->on = 1;
    f->ms10 = 0;
    f->t0 = 0;
    f->aend = !(f->audio && f->rate);
    rx(RX_START, i, 0, 0);
    show = i;
    dirty = 1;
}

static void film_end(unsigned i, const struct rm_play *p)
{
    struct film *f = &fm[i];
    if (p->mode == RMM_LOOP) {
        film_seek(i, 0);
        f->t0 = 0;
        f->aend = !(voice == (int)i);
        return;
    }
    f->on = 0;
    answer(i, RMA_END);
    if (p->mode == RMM_STOP && show == (int)i) {
        show = -1;
        dirty = 1;
    }
}

/* einen laufenden Film weiterbringen */
static void film_run(unsigned i, const struct rm_play *p)
{
    struct film *f = &fm[i];
    long due, r;
    unsigned t, n;
    BYTE full;
    feed(i);
    while (voice == (int)i && !f->aend && (BYTE)(ahead - atail) < RW_NPCM - 1) {
        env->pcmno = ahead % RW_NPCM;
        r = rx(RX_AUDIO, i, st.vol[0], st.vol[1]);
        if (r <= 0) {
            if (r < 0)
                f->aend = 1;
            break;
        }
        ahead++;
    }
    full = (BYTE)(f->aend || (BYTE)(ahead - atail) >= RW_NPCM - 1 || f->ended);
    t = DosQTicks();
    if (!f->t0) {                       /* los, sobald Vorrat da ist      */
        if (!full || (!f->ended && rd[i].head == rd[i].tail))
            return;
        f->t0 = 1;
        f->ms10 = 0;
        f->tl = t;
    }
    f->ms10 += (WORD)(t - f->tl);
    if (voice == (int)i)
        aclock = f->ms10;
    f->tl = t;
    due = rx(RX_CLOCK, i, f->ms10, voice == (int)i && !f->aend && !afail ? awritten : 0);
    if (due < 1 || f->vend) {
        if (f->vend && due > -1 && (voice != (int)i || ahead == atail))
            film_end(i, p);
        return;
    }
    for (n = 0; n < 40; n++) {          /* im Rueckstand: gleich mehrere  */
        r = rx(RX_VIDEO, i, due > 15 ? 2 : due > 3, p->key);
        if (r <= 0 || --due < 15)
            break;
    }
    if (r > 0) {
        f->nulls = 0;
        f->pic = 1;
        if (show == (int)i && (due < 3 || !((BYTE)f->ms10 & 15)))
            dirty = 1;
    } else if (r < 0 || (f->ended && ++f->nulls > 20))
        f->vend = 1;
}

/* ---- Bild ---------------------------------------------------------------- */
static BYTE over;                       /* Mischbild an                   */
static BYTE gfxok;                      /* 0 noch nicht, 1 da, 2 geht nicht */
static BYTE pops;                       /* Ruecksprung der Box kurz nacheinander */
static WORD tpop, tlast, tmix;          /* zuletzt etwas im Bild, gemischt */
static unsigned phys, outsel[RW_OUTLEN / 0x10000UL], vgasel[6];

static void blit(void)
{
    DWORD o, d = 0;
    unsigned y, n, k, bank, cur = NONE;
    unsigned line = vm.width * 2;
    if (vm.pitch == line) {             /* am Stueck                      */
        o = (DWORD)line * vm.height;
        for (bank = 0; o; bank++) {
            n = o > 0x8000UL ? 0x8000 : (unsigned)o;
            if ((int)VioSetPlane(bank) < 0)
                return;
            far_words(phys, 0, outsel[bank], 0, n);
            o -= n;
            n = o > 0x8000UL ? 0x8000 : (unsigned)o;
            if (n)
                far_words(phys, 0x8000, outsel[bank], 0x8000, n);
            o -= n;
        }
        return;
    }
    for (y = 0, o = 0; y < vm.height; y++, o += vm.pitch - line) {
        for (n = line; n; n -= k, o += k, d += k) {
            k = n;
            if ((DWORD)(WORD)o + k > 0x10000UL)
                k = 0 - (WORD)o;
            if ((DWORD)(WORD)d + k > 0x10000UL)
                k = 0 - (WORD)d;
            bank = (unsigned)(o >> 16);
            if (bank != cur && (int)VioSetPlane(cur = bank) < 0)
                return;
            far_words(phys, (WORD)o, outsel[(unsigned)(d >> 16)], (WORD)d, k);
        }
    }
}

/* Schatten der VGA in das Fenster holen */
static void vga_get(void)
{
    static const DWORD pl[4] = { 0, 0x10000UL, 0x20000UL, 0x30000UL };
    unsigned i;
    vg.len = 0;
    if (fapi_call(FAPI_VIOWIN, VW_GFX, 0, (WORD)&vg) || !vg.gfx) {
        env->kind = 0;
        return;
    }
    env->kind = vg.kind == 1 || vg.kind == 2 ? vg.kind : 0;
    if (!env->kind)
        return;
    vg.off = VWG_REGS;
    vg.len = 1024;
    vg.bufs = vgasel[4];
    vg.bufo = 0;
    fapi_call(FAPI_VIOWIN, VW_GFX, 0, (WORD)&vg);
    if (vg.kind == 1) {
        vg.off = VWG_LIN;
        vg.len = 64000;
        vg.bufs = vgasel[5];
        fapi_call(FAPI_VIOWIN, VW_GFX, 0, (WORD)&vg);
        return;
    }
    for (i = 0; i < 8; i++) {
        vg.off = pl[i >> 1] + (i & 1) * 32768UL;
        vg.len = 32768;
        vg.bufs = vgasel[i >> 1];
        vg.bufo = (i & 1) * 32768U;
        fapi_call(FAPI_VIOWIN, VW_GFX, 0, (WORD)&vg);
    }
}

static void mix(void)
{
    const struct rm_play *p = &st.p[show < 0 ? 0 : show];
    vga_get();
    env->zorder = p->zorder;
    env->alpha = p->alpha;
    env->dx = p->dx;
    env->dy = p->dy;
    env->dw = p->dw;
    env->dh = p->dh;
    env->ow = vm.width;
    env->oh = vm.height;
    env->fmt = vm.bpp;
    rx(RX_MIX, show >= 0 && fm[show].pic ? show : -1, 0, 0);
    blit();
}

static int setmode(unsigned hi)
{
    static const WORD m[2][2] = { { 0x10E, 0x10D }, { 0x111, 0x110 } };
    unsigned i, s;
    for (i = 0; i < 2; i++) {
        if (VioVesa(VESA_SETNS, m[hi][i], &vm))
            continue;
        if (vm.bpp != 15 && vm.bpp != 16)
            continue;
        s = VioGetPhysBuf();
        if (FAPI_FAILED(s))
            continue;
        phys = s;
        return 1;
    }
    return 0;
}

/* Modus waehlen: 640x480, wenn Mischen und Kopieren zusammen hoechstens
   17 ms brauchen (dann bleibt bei 30 Bildern/s Zeit fuer den Dekoder; P2
   ab etwa 400 MHz), sonst 320x200 */
static void mode_pick(void)
{
    unsigned t, i;
    gfxok = 1;
    if (setmode(1)) {
        t = DosQTicks();
        for (i = 0; i < 8; i++)
            mix();
        t = DosQTicks() - t;
        if (t <= 14)
            return;
        if (setmode(0) || setmode(1))
            return;
    } else if (setmode(0))
        return;
    gfxok = 2;
}

static void screen(void)
{
    WORD t = DosQTicks();
    int want = 0;
    if (show >= 0 && fm[show].pic && st.p[show].zorder != 1) {
        want = 1;
        tlast = t;
    } else if (over && (WORD)(t - tlast) < 200)
        want = 1;                       /* gleich kommt der naechste Film */
    if (gfxok == 2)
        want = 0;
    vg.task = st.box;
    vg.len = 0;
    if (fapi_call(FAPI_VIOWIN, VW_GFX, 0, (WORD)&vg))
        return;
    if (!want) {
        if (over) {
            fapi_call(FAPI_VIOWIN, VW_OVER, st.box, 0);
            over = 0;
        }
        return;
    }
    if (over && vg.front == 1) {        /* die Box brauchte die Karte     */
        over = 0;
        pops = (WORD)(t - tpop) < 200 ? pops + 1 : 0;
        tpop = t;
        return;
    }
    if (!over) {
        if (vg.front != 1 || (WORD)(t - tpop) < 30 || pops > 3)
            return;                     /* andere Sitzung vorn, oder das
                                           Spiel stellt laufend um        */
        if (fapi_call(FAPI_VIOWIN, VW_OVER, st.box | 0x8000, 0))
            return;
        over = 1;
        if (!gfxok)
            mode_pick();
        dirty = 1;
    }
    if (vg.front == 0 && !dirty)
        return;
    if (dirty || (WORD)(t - tmix) >= 5) {
        dirty = 0;
        tmix = t;
        mix();
    }
}

/* ---- Warten -------------------------------------------------------------- */
/* Neben einem Spiel, das die CPU nie abgibt, kaeme DosSleep erst dran, wenn
   dessen Zeitscheibe (50 ms) um ist: 12 Bilder/s. Ein Zeitgeber weckt ueber
   seine Semaphore dagegen sofort. Er laeuft nur, solange ein Film laeuft.
   Der Spieler geht dem Spiel vor (setup) und haelt daher hoechstens 80 ms
   am Stueck durch, dann bekommt es 20 ms: auch ein zu langsamer Rechner
   nimmt so noch Tasten an. */
static WORD tbusy;

static void breathe(void)
{
    if ((WORD)(DosQTicks() - tbusy) < 8)
        return;
    DosSleep(20);
    tbusy = DosQTicks();
}

static struct fapi_sem ws;
static struct fapi_timer wt;

static void rest(BYTE film)
{
    if (film && !wt.ht) {
        if (!ws.sem && FAPI_FAILED(DosCreateSem(&ws, "\\SEM\\RMAGIC")))
            ws.sem = 0;
        wt.sem = ws.sem;
        wt.ms = 10;
        if (ws.sem && FAPI_FAILED(DosTimerStart(&wt)))
            wt.ht = 0;
    } else if (!film && wt.ht) {
        DosTimerStop(&wt);
        wt.ht = 0;
    }
    if (!wt.ht)
        DosSleep(5);
    else {
        ws.ms = 50;
        DosSemSetWait(&ws);
    }
    tbusy = DosQTicks();
}

/* ---- Start ---------------------------------------------------------------- */
static int seg_at(DWORD off, unsigned *sel)
{
    *sel = wmem(off, 0x10000UL, W32M_SEG);
    return !FAPI_FAILED(*sel);
}

static int setup(void)
{
    static struct fapi_thread th;
    unsigned s, f, n, i;
    s = fapi_call(FAPI_SEGCTL, SEG_W32WIN, RW_SLOTS, 0);
    if (FAPI_FAILED(s))
        return 0;
    rm_csel = s;
    rm_dsel = s + 8;
    envsel = s + 16;
    env = MKFP(envsel, 0);
    if (wmem(RW_CODE, RW_CODEMAX, W32M_COMMIT) ||
        wmem(RW_STKLOW, 0x10000UL, W32M_COMMIT))
        return 0;
    for (i = 0; i < 6; i++)
        if (!seg_at(RW_VGA + (i < 5 ? (DWORD)i << 16 : VWG_LIN), &vgasel[i]))
            return 0;
    for (i = 0; i < RW_OUTLEN / 0x10000UL; i++)
        if (!seg_at(RW_OUT + ((DWORD)i << 16), &outsel[i]))
            return 0;
    for (i = 0; i < NS; i++) {
        if (!seg_at(RW_STAGE + ((DWORD)i << 16), &rd[i].sel))
            return 0;
        rd[i].fd = NONE;
    }
    n = slen(st.exe);
    if (n < 4)
        return 0;
    scopy(st.exe + n - 3, "BIN", 4);
    f = DosOpen(st.exe);
    if (FAPI_FAILED(f))
        return 0;
    for (i = 0; i < 4; i++) {           /* bis 256 KB                     */
        if (!seg_at(RW_CODE + ((DWORD)i << 16), &s))
            return 0;
        n = fapi_far(FAPI_READ, s, f, 0, 0x7000);
        if (n == 0x7000)
            n += fapi_far(FAPI_READ, s, f, 0x7000, 0x7000);
        if (n == 0xE000)
            n += fapi_far(FAPI_READ, s, f, 0xE000, 0x2000);
        DosFreeSeg(s);
        if (n)                          /* 0: voller Platz (64 KB)        */
            break;
    }
    DosClose(f);
    pr.scope = PRTYS_THREAD;            /* der Leser erbt es              */
    pr.cls = PRTYC_REGULAR;
    pr.delta = 5;
    pr.id = 0xFFFF;
    DosSetPrty(&pr);
    pr.delta = 0;
    th.ip = (WORD)reader;
    th.sp = (WORD)&rstk[sizeof(rstk)];
    if (FAPI_FAILED(DosCreateThread(&th)))
        return 0;
    th.ip = (WORD)toner;
    th.sp = (WORD)&astk[sizeof(astk)];
    return !FAPI_FAILED(DosCreateThread(&th));
}

void main(void)
{
    struct rm_play *p;
    struct film *f;
    unsigned i, busy;
    BYTE on;

    if (modul(RMI_GET, &st, sizeof(st))) {
        puts("RMAGIC.EXE zeigt Filme f\x81r ReelMagic-Spiele in der DOS-Box.\n"
             "FMPDRV.EXE startet es selbst; dazu geh\x94rt DEVICE=VRMAGIC.SYS.\n");
        DosExit(1);
    }
    if (st.box == NONE)
        DosExit(0);
    fapi_call(FAPI_VIOWIN, VW_OVER, st.box, 0);     /* Box gleich wieder vorn */
    vg.task = st.box;
    if (!setup()) {
        for (i = 0; i < NS; i++)
            if (st.p[i].used == 1) {
                fm[i].gen = st.p[i].gen;
                an.flags = 0;
                answer(i, RMA_OPEN);
            }
        DosExit(1);
    }
    for (;;) {
        if (modul(RMI_GET, &st, sizeof(st)) || st.box == NONE)
            break;
        busy = on = 0;
        for (i = 0; i < NS; i++) {
            p = &st.p[i];
            f = &fm[i];
            if (f->state && (!p->used || p->gen != f->gen))
                film_close(i);
            if (p->used == 1 && !f->state && f->gen != p->gen)
                film_open(i, p);
            if (f->state == FS_PROBE) {
                film_probe(i, p);
                busy = 1;
            }
            if (f->state != FS_READY || p->used != 2)
                continue;
            if (p->sgen != f->sgen) {
                f->sgen = p->sgen;
                film_seek(i, p->seek);
                f->t0 = 0;
                pops = 0;
            }
            if (p->play && p->cgen != f->cgen) {
                film_start(i, p);
                pops = 0;
            }
            if (!p->play && f->on) {    /* angehalten                     */
                f->on = 0;
                if (voice == (int)i)
                    sound_reset();
            }
            if (f->on) {
                on = 1;
                film_run(i, p);
                if ((WORD)((f->bytes - (RW_FEED - rx(RX_ROOM, i, 0, 0)) + 4095) >> 12) != f->told)
                    answer(i, RMA_POS);
            }
        }
        screen();
        if (busy || dirty)
            breathe();
        else
            rest(on);
    }
    quit = 1;
    if (over)
        fapi_call(FAPI_VIOWIN, VW_OVER, 0, 0);
    DosSleep(100);
    DosExit(0);
}

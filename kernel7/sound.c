/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Ton: Stroeme mischen und der Karte geben
 *
 * Jeder Strom hat einen Puffer im Format des Programms. Ein Kernel-Thread mit
 * Echtzeit-Vorrang rechnet daraus nach jedem Abschnitt, den die Karte gespielt hat,
 * den naechsten. Die Karte laeuft mit der hoechsten Rate der spielenden Stroeme,
 * die anderen werden linear umgerechnet; spielt nur einer und passt sein Format,
 * wird er kopiert. Spielt keiner, steht die Karte und nichts laeuft. Der Ring liegt
 * unter 1 MB, wo der Kernel sonst nichts vergibt (pmem.c).
 *
 * Aufnahme: derselbe Thread holt fertige Abschnitte aus einem zweiten Ring und rechnet
 * sie ins Format des Programms um. Kann die Karte nur eins von beiden, laeuft die
 * Wiedergabe solange stumm nach der Uhr weiter. MIDI kommt aus dem Interrupt.
 *
 * Diese Datei gibt es nur mit Soundkarte (kernel.ld, .snd). */
#include "proc.h"
#include "fs.h"
#include "drivers/snd.h"

#define CHUNK   128u                    /* Rahmen je Durchgang */
#define MAXPG   16u

struct stream {
    struct kobj k;                      /* muss vorn stehen; wo = can */
    struct waitobj can, idle;           /* Platz im Puffer; alles war zu hoeren */
    struct mutex lock;                  /* Schreiber */
    struct list node;
    uint8_t art;                        /* NKSO_* */
    uint8_t run, go;                    /* spielt; soll, auch halb leer */
    uint8_t brief;                      /* kurzer Vorlauf */
    uint8_t held;                       /* angehalten */
    uint8_t b16, shift;                 /* Rahmen = 1 << shift Byte */
    uint8_t ch;
    uint32_t rate;                      /* 0 = noch kein Format */
    uint32_t size;                      /* Puffer, Zweierpotenz */
    uint32_t need;                      /* so viel, dann spielt er */
    volatile uint32_t in, out;          /* Byte insgesamt */
    uint32_t lost;                      /* Aufnahme, MIDI-Eingang: Byte */
    uint8_t bad;                        /* die Karte liefert nichts */
    uint32_t frac;                      /* Stelle zwischen a und b, 16.16 */
    int32_t a[2], b[2];
    uint32_t last;                      /* Abschnitt mit den letzten Werten */
    uint32_t pg[MAXPG];                 /* physisch */
};

uint8_t snd_there;
static const struct sndcard *card;
static struct mutex lock = MUTEX_INIT(lock);    /* alles hier unten */
static struct list streams;
static struct waitobj tick;
static struct thread *worker;
static uint8_t playing, fm_open, midi_open, spk_open, vol[6];
static uint32_t hz, seg, seg_ms;
static uint32_t played, filled;         /* Abschnitte insgesamt */
static uint32_t gaps, gain;             /* 256 = unveraendert */
static uint64_t moved;                  /* zuletzt ging es weiter */
static int32_t acc[CHUNK * 2];

static struct stream *rec, *midiin;     /* offen; aufgenommen wird, wenn rec->run */
static uint8_t source, soft;            /* soft: die Karte spielt nicht, nur die Uhr */
static uint32_t rhz, rseg, taken;       /* Ring der Aufnahme, geholte Abschnitte */
static uint32_t rgain, rfrac;           /* 256 = unveraendert; Stelle, 16.16 */
static int32_t rsum[2];
static uint64_t since, rmoved;
static struct timer ask_midi;

void snd_card(const struct sndcard *c)
{
    int i;
    if (snd_there)
        return;
    card = c;
    list_init(&streams);
    event_init(&tick, WO_AUTO, 0);
    /* jede Karte gleich laut: der SB16 steht nach dem Start auf -28 dB. Die Eingaenge
     * bleiben, wie sie sind */
    for (i = 0; i < 6; i++) {
        int r = i > NKSM_CD ? c->mixer(i, -1) : c->mixer(i, -1) < 0 ? -1 : c->mixer(i, 100);
        vol[i] = r < 0 || i <= NKSM_CD ? 100 : (uint8_t)r;
    }
    source = c->caps & NKSC_REC && !c->source(0);
    gain = 256;
    snd_there = 1;
    kprintf("Ton: %s\n", c->name);
}

void snd_tick(void) { event_set(&tick); }

/* --- Mischen --------------------------------------------------------------- */

static uint32_t left(const struct stream *s) { return s->in - s->out; }

static const uint8_t *at(const struct stream *s, uint32_t o)
{
    o &= s->size - 1;
    return (const uint8_t *)hal_p2v(s->pg[o >> PAGE_SHIFT]) + (o & (PAGE_SIZE - 1));
}

/* Die Schleifen laufen je Rahmen, also bis 48000-mal in der Sekunde: je Format eine
 * eigene, ohne Fragen darin, die Adresse nur einmal je Seite */
#define HOT     __attribute__((optimize("O2")))
#define EACH    static inline __attribute__((always_inline, optimize("O2")))

EACH int32_t one(const uint8_t *p, int b16, int k)
{
    return b16 ? ((const int16_t *)(const void *)p)[k] : (p[k] - 128) << 8;
}

/* gleiche Rate: n Rahmen am Stueck */
EACH void plain(int32_t *d, const uint8_t *p, uint32_t n, int b16, int two)
{
    for (; n; n--, d += 2, p += (b16 + 1) << two) {
        int32_t v = one(p, b16, 0);
        d[0] += v;
        d[1] += two ? one(p, b16, 1) : v;
    }
}

/* andere Rate: Gerade zwischen zwei Rahmen; wie viele von n es wurden */
EACH uint32_t slope(struct stream *s, int32_t *d, uint32_t n, uint32_t step, int b16, int two)
{
    uint32_t have = left(s) >> s->shift, page = 0, i, f = s->frac, o = s->out;
    int32_t a0 = s->a[0], a1 = s->a[1], b0 = s->b[0], b1 = s->b[1];
    const uint8_t *p = 0;
    for (i = 0; i < n; i++, d += 2) {
        for (; f >= 0x10000; f -= 0x10000) {
            if (!have)
                goto dry;
            have--;
            if (!page) {
                p = at(s, o);
                page = (PAGE_SIZE - (o & (PAGE_SIZE - 1))) >> (b16 + two);
                o += page << (b16 + two);
            }
            page--;
            a0 = b0;
            b0 = one(p, b16, 0);
            if (two) {
                a1 = b1;
                b1 = one(p, b16, 1);
            }
            p += (b16 + 1) << two;
        }
        {
            int32_t v = a0 + ((b0 - a0) * (int32_t)(f >> 1) >> 15);
            d[0] += v;
            d[1] += two ? a1 + ((b1 - a1) * (int32_t)(f >> 1) >> 15) : v;
        }
        f += step;
    }
dry:
    s->out = o - (page << (b16 + two));
    s->frac = f;
    s->a[0] = a0;
    s->a[1] = a1;
    s->b[0] = b0;
    s->b[1] = b1;
    return i;
}

/* bis zu n Rahmen dazuzaehlen; wie viele es waren */
static HOT uint32_t add(struct stream *s, uint32_t n)
{
    uint32_t have = left(s) >> s->shift, i, k, step;
    int32_t *d = acc;
    const uint8_t *p;

    if (s->rate == hz) {
        n = n < have ? n : have;
        for (i = 0; i < n; i += k, d += 2 * k, s->out += k << s->shift) {
            k = (PAGE_SIZE - (s->out & (PAGE_SIZE - 1))) >> s->shift;
            k = k < n - i ? k : n - i;
            p = at(s, s->out);
            if (s->b16)
                s->ch == 2 ? plain(d, p, k, 1, 1) : plain(d, p, k, 1, 0);
            else
                s->ch == 2 ? plain(d, p, k, 0, 1) : plain(d, p, k, 0, 0);
        }
        return n;
    }
    step = (uint32_t)(((uint64_t)s->rate << 16) / hz);
    if (s->b16)
        return s->ch == 2 ? slope(s, d, n, step, 1, 1) : slope(s, d, n, step, 1, 0);
    return s->ch == 2 ? slope(s, d, n, step, 0, 1) : slope(s, d, n, step, 0, 0);
}

static HOT void put(uint8_t *d, uint32_t n)
{
    int32_t *s = acc, v;
    int16_t *w = (int16_t *)(void *)d;
    uint32_t i;
    unsigned x = card->swap;
    if (gain != 256)
        for (i = 0; i < 2 * n; i++)
            s[i] = (s[i] >> 4) * (int32_t)gain >> 4;
#define CLIP(v) ((uint32_t)(v) + 32768 > 65535 ? (v) < 0 ? -32768 : 32767 : (v))
    if (card->bits == 16)
        for (i = 0; i < 2 * n; i++) {
            v = s[i];
            w[i] = (int16_t)CLIP(v);
        }
    else if (card->ch == 2)
        for (i = 0; i < 2 * n; i++) {
            v = s[i ^ x];
            d[i] = (uint8_t)((CLIP(v) >> 8) + 128);
        }
    else
        for (i = 0; i < n; i++, s += 2) {
            v = (s[0] + s[1]) >> 1;
            d[i] = (uint8_t)((CLIP(v) >> 8) + 128);
        }
}

static unsigned fshift(void) { return (card->bits == 16) + (card->ch == 2); }

/* Abschnitt nr fuellen; 1 = es war etwas zu spielen */
static int fill(uint32_t nr)
{
    uint8_t *d = (uint8_t *)hal_p2v(pmem_snd) + (nr % SND_SEGS) * seg;
    uint32_t n = seg >> fshift(), k, got;
    struct stream *s, *only = 0;
    struct list *l;
    unsigned runs = 0;

    for (l = streams.next; l != &streams; l = l->next) {
        s = list_entry(l, struct stream, node);
        if (s->run) {
            runs++;
            only = s;
            s->last = nr;
        }
    }
    if (!runs) {
        memset(d, card->bits == 16 ? 0 : 128, seg);
        return 0;
    }
    if (runs == 1 && only->rate == hz && only->b16 && only->ch == 2 && card->bits == 16 &&
        card->ch == 2 && gain == 256 && left(only) >= seg) {
        for (k = 0; k < seg; k += got, d += got) {
            uint32_t o = only->out & (PAGE_SIZE - 1);
            got = seg - k < PAGE_SIZE - o ? seg - k : PAGE_SIZE - o;
            memcpy(d, at(only, only->out), got);
            only->out += got;
        }
        return 1;
    }
    for (; n; n -= k, d += k << fshift()) {
        k = n < CHUNK ? n : CHUNK;
        memset(acc, 0, k * 8);
        for (l = streams.next; l != &streams; l = l->next) {
            s = list_entry(l, struct stream, node);
            if (s->run && add(s, k) < k) {
                s->run = 0;             /* ausgegangen: erst wieder sammeln */
                s->last = nr;
                if (!s->go)
                    gaps++;
            }
        }
        put(d, k);
    }
    return 1;
}

/* --- Karte ----------------------------------------------------------------- */

static uint32_t rate_for(uint32_t r)
{
    if (card->same && rec && rec->run)
        return rhz;
    r = r < card->minrate ? card->minrate : r > card->maxrate ? card->maxrate : r;
    return card->rate ? card->rate(r) : r;
}

static void halt(void)
{
    if (playing && !soft)
        card->stop();
    playing = soft = 0;
}

/* wie weit im voraus gerechnet wird */
static unsigned ahead(void)
{
    struct list *l;
    for (l = streams.next; l != &streams; l = l->next)
        if (list_entry(l, struct stream, node)->brief)
            return 3;
    return SND_SEGS - 1;
}

static void begin(uint32_t rate)
{
    uint32_t v;
    unsigned i, n = ahead();
    halt();
    hz = rate;
    /* 20 bis 40 ms, hoechstens 4 KB; kurzer Vorlauf: die Haelfte */
    v = (hz / (n == 3 ? 100 : 50)) << fshift();
    for (seg = 256; seg < v && seg < SND_AREA_SIZE / SND_SEGS; seg <<= 1)
        ;
    seg_ms = (seg >> fshift()) * 1000 / hz + 1;
    played = filled;                    /* zaehlt weiter, fuer last */
    while (played % SND_SEGS)
        played++;
    filled = played;
    for (i = 0; i < SND_SEGS; i++)
        if (i < n)
            fill(filled++);
        else
            memset((uint8_t *)hal_p2v(pmem_snd) + i * seg, card->bits == 16 ? 0 : 128, seg);
    moved = since = hal_clock();
    soft = rec && rec->run && card->caps & NKSC_HALF;
    if (!soft)
        card->start(hz, seg);
    playing = 1;
}

static void room(struct stream *s)      /* Schreiber wecken oder halten */
{
    uint32_t f = hal_irq_save();
    if (!s->rate || s->size - left(s) >= s->size / 4)
        event_set(&s->can);
    else
        event_reset(&s->can);
    hal_irq_restore(f);
}

static unsigned where(void)             /* Stelle im Ring */
{
    if (!soft)
        return card->pos();
    return (unsigned)((hal_clock() - since) * hz / HAL_CLOCK_HZ % ((seg >> fshift()) * SND_SEGS))
           << fshift();
}

/* --- Aufnahme -------------------------------------------------------------- */

static void ready(struct stream *s)     /* [I] Leser wecken oder halten */
{
    uint32_t f = hal_irq_save();
    if (left(s) || s->bad || !s->run)
        event_set(&s->can);
    else
        event_reset(&s->can);
    hal_irq_restore(f);
}

/* n Werte in acc (links, rechts) in den Puffer; was nicht passt, geht verloren */
static HOT void store(struct stream *s, uint32_t n)
{
    uint32_t have = (s->size - left(s)) >> s->shift, i, o = s->in;
    const int32_t *a = acc;
    if (n > have) {
        s->lost += (n - have) << s->shift;
        n = have;
    }
    for (i = 0; i < n; i++, a += 2, o += 1u << s->shift) {
        uint8_t *d = (uint8_t *)at(s, o);
        int32_t l = a[0], r = a[1];
        if (s->ch == 1)
            l = (l + r) >> 1;
        if (rgain != 256) {
            l = l * (int32_t)rgain >> 8;
            r = r * (int32_t)rgain >> 8;
        }
        if (s->b16) {
            ((int16_t *)(void *)d)[0] = (int16_t)l;
            if (s->ch == 2)
                ((int16_t *)(void *)d)[1] = (int16_t)r;
        } else {
            d[0] = (uint8_t)((l >> 8) + 128);
            if (s->ch == 2)
                d[1] = (uint8_t)((r >> 8) + 128);
        }
    }
    __asm__ volatile("" : : : "memory");
    s->in = o;
}

static void copy(struct stream *s, const uint8_t *p, uint32_t n)
{
    uint32_t have = s->size - left(s), k, o = s->in;
    if (n > have) {
        s->lost += n - have;
        n = have;
    }
    for (; n; n -= k, p += k, o += k) {
        k = PAGE_SIZE - (o & (PAGE_SIZE - 1));
        k = k < n ? k : n;
        memcpy((void *)at(s, o), p, k);
    }
    __asm__ volatile("" : : : "memory");
    s->in = o;
}

/* Einen Abschnitt umrechnen. Jeder neue Wert ist der Durchschnitt ueber seine Zeit, so
 * faellt beim Verringern der Rate nichts zurueck, was darueber lag */
static HOT void fetch(struct stream *s, const uint8_t *p)
{
    unsigned b16 = card->rbits == 16, two = card->rch == 2;
    uint32_t n = rseg >> (b16 + two), i, f = rfrac, k = 0, w;
    uint32_t step = (uint32_t)(((uint64_t)s->rate << 16) / rhz);
    int32_t l, r, s0 = rsum[0], s1 = rsum[1];

    if (step == 0x10000 && rgain == 256 && b16 == s->b16 && two == (s->ch == 2)) {
        copy(s, p, rseg);               /* schon das richtige Format */
        return;
    }
    for (i = 0; i < n; i++, p += (b16 + 1) << two) {
        l = one(p, (int)b16, 0);
        r = two ? one(p, (int)b16, 1) : l;
        if (step == 0x10000) {
            acc[k++] = l;
            acc[k++] = r;
        } else {
            for (w = step; f + w >= 0x10000; k += 2) {
                uint32_t part = 0x10000 - f;
                if (k == CHUNK * 2) {
                    store(s, CHUNK);
                    k = 0;
                }
                acc[k] = (s0 + l * (int32_t)(part >> 1)) >> 15;
                acc[k + 1] = (s1 + r * (int32_t)(part >> 1)) >> 15;
                w -= part;
                f = 0;
                s0 = s1 = 0;
            }
            s0 += l * (int32_t)(w >> 1);
            s1 += r * (int32_t)(w >> 1);
            f += w;
        }
        if (k == CHUNK * 2) {
            store(s, CHUNK);
            k = 0;
        }
    }
    store(s, k / 2);
    rfrac = f;
    rsum[0] = s0;
    rsum[1] = s1;
}

static void record(void)
{
    uint32_t n = (card->recpos() / rseg - taken) % SND_SEGS;
    if (n) {
        rmoved = hal_clock();
        rec->bad = 0;
    } else if (hal_clock() - rmoved > hal_ms(3000))
        rec->bad = 1;                   /* steht: das meldet NK_READ */
    for (; n; n--)
        fetch(rec, (const uint8_t *)hal_p2v(pmem_rec) + taken++ % SND_SEGS * rseg);
    ready(rec);
}

static void rec_level(void)
{
    unsigned n = source ? NKSM_LINE : NKSM_MIC;
    rgain = card->mixer(n, -1) < 0 ? vol[n] * vol[n] * 256u / 10000 : 256;
}

static void rec_off(void)
{
    if (!rec || !rec->run)
        return;
    record();
    rec->run = 0;
    card->recstop();
    ready(rec);
    if (soft)                           /* wieder zu hoeren */
        begin(hz);
}

static void rec_on(struct stream *s)
{
    uint32_t r = card->recfmt(s->rate, s->ch), v;
    unsigned sh = (card->rbits == 16) + (card->rch == 2), was = playing;
    if (was && (card->caps & NKSC_HALF || (card->same && hz != r)))
        halt();
    else
        was = 0;
    rhz = r;
    v = (r / 50) << sh;
    for (rseg = 256; rseg < v && rseg < SND_AREA_SIZE / SND_SEGS; rseg <<= 1)
        ;
    taken = rfrac = 0;
    rsum[0] = rsum[1] = 0;
    rmoved = hal_clock();
    s->run = 1;
    s->bad = 0;
    card->source(source);
    rec_level();
    card->recstart(r, rseg);
    if (was)
        begin(card->same ? r : hz);
    event_set(&tick);
}

/* --- MIDI-Eingang ----------------------------------------------------------- */

void snd_midi(uint8_t b)
{
    struct stream *s = midiin;
    if (!s)
        return;
    if (left(s) >= s->size) {
        s->lost++;
        return;
    }
    *(uint8_t *)at(s, s->in) = b;
    s->in++;
    event_set(&s->can);
}

/* Ohne Interrupt: eine MPU-401 ohne Puffer haelt ein Byte 320 us */
static void midi_poll(struct timer *t)
{
    if (midiin) {
        card->midi_rx();
        timer_set(t, hal_clock() + HAL_CLOCK_HZ / 3500);
    }
}

static void work(void)
{
    struct list *l;
    struct stream *s;
    uint32_t want = 0, n;
    int busy = 0;

    if (rec && rec->run)
        record();
    if (playing) {
        n = (where() / seg - played) % SND_SEGS;
        if (n) {
            played += n;
            moved = hal_clock();
            if ((int32_t)(filled - played) < 1)
                filled = played + 1;    /* zu spaet: ab dem naechsten */
        } else if (hal_clock() - moved > hal_ms(1000)) {
            played = filled;            /* die Karte steht; niemand soll daran haengen */
            begin(hz);
        }
    }
    for (l = streams.next; l != &streams; l = l->next) {
        s = list_entry(l, struct stream, node);
        if (!s->run && s->rate && !s->held && left(s) >> s->shift && (s->go || left(s) >= s->need)) {
            s->run = 1;
            s->frac = 0x20000;          /* zuerst beide Stuetzen holen */
        }
        if (s->run) {
            n = rate_for(s->rate);
            want = n > want ? n : want;
        }
    }
    if (want && (!playing || want > hz))
        begin(want);
    if (playing)
        for (n = ahead(); (int32_t)(filled - played) < (int32_t)n; ) {
            fill(filled++);
            if (card->full && !soft)
                card->full((filled - 1) % SND_SEGS);
        }
    for (l = streams.next; l != &streams; l = l->next) {
        s = list_entry(l, struct stream, node);
        room(s);
        if (s->run || (playing && (int32_t)(played - s->last) <= 0))
            busy = 1;
        else if (s->go && !s->held) {
            s->go = 0;
            event_set(&s->idle);
        }
    }
    if (!busy)
        halt();
}

static void run(void *arg)
{
    (void)arg;
    for (;;) {
        wait_one(&tick, soft ? seg_ms : playing || (rec && rec->run) ? 50 : WAIT_FOREVER);
        mutex_lock(&lock);
        work();
        mutex_unlock(&lock);
    }
}

/* --- Aufrufe --------------------------------------------------------------- */

static void drop_pages(struct stream *s)
{
    uint32_t i;
    for (i = 0; i < s->size >> PAGE_SHIFT; i++)
        page_free(s->pg[i]);
    s->size = 0;
    s->rate = 0;
}

struct kobj *snd_open(uint32_t art, int32_t *err)
{
    static const uint8_t need[] = { 0, NKSC_OPL2 | NKSC_OPL3, NKSC_MIDI, NKSC_REC, NKSC_MIDIIN, 0 };
    struct stream *s;
    uint8_t *one = art == NKSO_FM ? &fm_open : art == NKSO_MIDI ? &midi_open :
                   art == NKSO_SPEAKER ? &spk_open : 0;

    *err = art < sizeof need ? NK_E_NOTFOUND : NK_E_ARG;
    if (art >= sizeof need || (need[art] && !(card->caps & need[art])))
        return 0;
    *err = NK_E_NOMEM;
    s = kmalloc(sizeof *s);
    if (!s)
        return 0;
    memset(s, 0, sizeof *s);
    s->k.refs = 1;
    s->k.kind = KO_SOUND;
    s->k.wo = &s->can;
    s->art = (uint8_t)art;
    event_init(&s->can, WO_MANUAL, 1);
    event_init(&s->idle, WO_MANUAL, 0);
    mutex_init(&s->lock);
    if (art == NKSO_REC || art == NKSO_MIDIIN) {
        struct stream **who = art == NKSO_REC ? &rec : &midiin;
        event_reset(&s->can);
        if (art == NKSO_MIDIIN) {
            s->pg[0] = page_alloc();
            s->size = s->pg[0] == NOPAGE ? 0 : PAGE_SIZE;
            s->run = 1;
        }
        mutex_lock(&lock);
        if (*who)
            *err = NK_E_BUSY;
        else if (art == NKSO_REC || s->size) {
            uint32_t f = hal_irq_save();
            *err = 0;
            if (art == NKSO_MIDIIN)
                card->midi_rx();        /* Altes weg */
            *who = s;
            if (art == NKSO_MIDIIN && !card->midi_irq) {
                ask_midi.fn = midi_poll;
                timer_set(&ask_midi, hal_clock());
            }
            hal_irq_restore(f);
        }
        mutex_unlock(&lock);
        if (!*err)
            return &s->k;
        drop_pages(s);
        kfree(s);
        return 0;
    }
    mutex_lock(&lock);
    if (one && *one)
        *err = NK_E_BUSY;
    else {
        *err = 0;
        if (one)
            *one = 1;
        else
            list_add_tail(&streams, &s->node);
    }
    mutex_unlock(&lock);
    if (*err) {
        kfree(s);
        return 0;
    }
    return &s->k;
}

static void midi_off(void)
{
    unsigned c, i, n;
    static const uint8_t off[] = { 123, 120, 121 };     /* Noten, Ton, Regler */
    for (c = 0; c < 16; c++)
        for (i = 0; i < 3; i++) {
            const uint8_t b[3] = { (uint8_t)(0xB0 | c), off[i], 0 };
            unsigned k;
            for (k = 0; k < 3; k++)
                for (n = 0; n < 50 && !card->midi(b[k]); n++)
                    thread_sleep(1);
        }
}

void snd_close(struct kobj *k)
{
    struct stream *s = (struct stream *)k;
    if (s->art == NKSO_SPEAKER) {
        hal_beep(0);
        spk_open = 0;
        kfree(s);
        return;
    }
    if (s->art >= NKSO_REC) {
        uint32_t f;
        mutex_lock(&lock);
        if (s->art == NKSO_REC)
            rec_off();
        f = hal_irq_save();
        *(s->art == NKSO_REC ? &rec : &midiin) = 0;
        if (s->art == NKSO_MIDIIN)
            timer_cancel(&ask_midi);
        hal_irq_restore(f);
        mutex_unlock(&lock);
        drop_pages(s);
        kfree(s);
        return;
    }
    if (s->art) {
        if (s->art == NKSO_FM)
            card->fm_reset();
        else
            midi_off();
        mutex_lock(&lock);
        *(s->art == NKSO_FM ? &fm_open : &midi_open) = 0;
        mutex_unlock(&lock);
        kfree(s);
        return;
    }
    mutex_lock(&lock);
    list_del(&s->node);
    drop_pages(s);
    mutex_unlock(&lock);
    kfree(s);
    event_set(&tick);                   /* vielleicht war es der letzte */
}

static int32_t other_write(struct stream *s, uint32_t buf, uint32_t len, int nowait)
{
    if (s->art == NKSO_SPEAKER)
        return NK_E_HANDLE;
    union { struct nk_fmreg r[32]; uint8_t b[128]; } u;
    uint32_t done, n, i, t;
    for (done = 0; done < len && !current->proc->dying; done += n) {
        n = len - done < sizeof u ? len - done : sizeof u;
        if (copy_in(&u, buf + done, n))
            return NK_E_PTR;
        if (s->art == NKSO_FM) {
            if (n % 4)
                return NK_E_ARG;
            for (i = 0; i < n / 4; i++)
                if (u.r[i].reg < (card->caps & NKSC_OPL3 ? 0x200 : 0x100))
                    card->fm(u.r[i].reg, u.r[i].val);
            continue;
        }
        for (i = t = 0; i < n; i++, t = 0)
            while (!card->midi(u.b[i])) {
                if (nowait)
                    return (int32_t)(done + i);
                if (++t > 300 || current->proc->dying)  /* nimmt nichts mehr */
                    return NK_E_IO;
                if (t > 200)
                    thread_sleep(1);
            }
    }
    return (int32_t)done;
}

int32_t snd_read(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct stream *s = (struct stream *)k;
    struct waitobj *w = &s->can;
    uint32_t done = 0, n, o;
    int32_t r = 0;

    if (s->art < NKSO_REC || s->art == NKSO_SPEAKER)
        return NK_E_HANDLE;
    mutex_lock(&s->lock);
    if (!s->size)
        r = NK_E_ARG;
    while (!r && len && !left(s) && s->run && !nowait) {
        r = current->proc->dying ? NK_E_IO : s->bad ? NK_E_IO : 0;
        if (!r)
            wait_user(&w, 1, 0, 1000);
    }
    while (!r && done < len && (n = left(s)) != 0) {
        o = s->out & (PAGE_SIZE - 1);
        n = n < len - done ? n : len - done;
        n = n < PAGE_SIZE - o ? n : PAGE_SIZE - o;
        r = copy_out(buf + done, at(s, s->out), n);
        if (!r) {
            s->out += n;
            done += n;
        }
    }
    if (s->size)
        ready(s);
    mutex_unlock(&s->lock);
    return r && !done ? r : (int32_t)done;
}

int32_t snd_write(struct kobj *k, uint32_t buf, uint32_t len, int nowait)
{
    struct stream *s = (struct stream *)k;
    struct waitobj *w = &s->can;
    uint32_t done = 0, n, o;
    int32_t r = 0;

    if (s->art >= NKSO_REC)
        return NK_E_HANDLE;
    mutex_lock(&s->lock);
    if (s->art) {
        r = other_write(s, buf, len, nowait);
        mutex_unlock(&s->lock);
        return r;
    }
    if (!s->rate)
        r = NK_E_ARG;
    while (!r && done < len) {
        n = s->size - left(s);
        if (!n) {
            room(s);
            if (nowait || current->proc->dying)
                break;
            event_set(&tick);
            wait_user(&w, 1, 0, 1000);
            continue;
        }
        o = s->in & (s->size - 1);
        n = n < len - done ? n : len - done;
        n = n < PAGE_SIZE - (o & (PAGE_SIZE - 1)) ? n : PAGE_SIZE - (o & (PAGE_SIZE - 1));
        r = copy_in((char *)hal_p2v(s->pg[o >> PAGE_SHIFT]) + (o & (PAGE_SIZE - 1)),
                    buf + done, n);
        if (r)
            break;
        __asm__ volatile("" : : : "memory");
        s->in += n;
        done += n;
        if (!s->run && left(s) >= s->need)
            event_set(&tick);
    }
    room(s);
    mutex_unlock(&s->lock);
    return r && !done ? r : (int32_t)done;
}

static int32_t setup(struct stream *s, const struct nk_sndfmt *f)
{
    uint32_t bytes, n, i, ms;
    int32_t r = 0;

    if (s->art != NKSO_REC && !(card->caps & NKSC_PCM))
        return NK_E_NOTFOUND;
    if (f->rate < 4000 || f->rate > 192000 || f->channels - 1u > 1 || (f->bits != 8 && f->bits != 16))
        return NK_E_ARG;
    ms = f->buffer ? f->buffer : 500;
    bytes = f->rate / 8 * (ms < 4000 ? ms : 4000) / 125 << ((f->bits == 16) + (f->channels == 2));
    for (n = 1; n < MAXPG && n << PAGE_SHIFT < bytes; n <<= 1)
        ;
    mutex_lock(&s->lock);
    mutex_lock(&lock);
    if (!worker)
        worker = thread_create(run, 0, PRIO_RT, "Ton");
    if (!worker)
        r = NK_E_NOMEM;
    else if (s->run || (left(s) && !s->art))
        r = NK_E_BUSY;
    else {
        drop_pages(s);
        s->in = s->out = s->lost = 0;
        for (i = 0; i < n; i++) {
            s->pg[i] = page_alloc();
            if (s->pg[i] == NOPAGE)
                break;
            s->size += PAGE_SIZE;
        }
        while (s->size & (s->size - 1)) {       /* knapp: was da ist */
            s->size -= PAGE_SIZE;
            page_free(s->pg[s->size >> PAGE_SHIFT]);
        }
        if (!s->size)
            r = NK_E_NOMEM;
        else {
            s->rate = f->rate;
            s->ch = f->channels;
            s->b16 = f->bits == 16;
            s->shift = (uint8_t)(s->b16 + (s->ch == 2));
            s->brief = ms < 100;
            /* kurz: was begin() vorausrechnet (hoechstens 60 ms), dazu etwas Luft */
            n = (f->rate * 65 / 1000) << s->shift;
            s->need = s->brief && n < s->size * 3 / 4 ? n : s->size / 2;
            if (s->art)
                rec_on(s);
        }
    }
    mutex_unlock(&lock);
    if (!s->art)
        room(s);
    else if (s->size)
        ready(s);
    mutex_unlock(&s->lock);
    return r;
}

static int32_t format(struct stream *s, uint32_t p)
{
    struct nk_sndfmt f;
    return copy_in(&f, p, sizeof f) ? NK_E_PTR : setup(s, &f);
}

static int32_t drain(struct stream *s)
{
    struct waitobj *w = &s->idle;
    if (s->art || !s->rate)
        return 0;
    mutex_lock(&s->lock);
    mutex_lock(&lock);
    event_reset(&s->idle);
    s->in -= s->in & ((1u << s->shift) - 1);    /* halber Rahmen am Ende */
    s->go = 1;
    mutex_unlock(&lock);
    event_set(&tick);
    while (wait_user(&w, 1, 0, 1000) == WAIT_TIMEOUT)
        ;
    mutex_unlock(&s->lock);
    return 0;
}

/* was vom Strom noch nicht zu hoeren war, samt dem Ring */
static int32_t unheard(struct stream *s)
{
    uint32_t n = left(s), r;
    if (playing && (int32_t)(s->last - played) >= 0) {
        r = (s->last - played + 1) * (seg >> fshift());
        n += (uint32_t)((uint64_t)r * s->rate / hz) << s->shift;
    }
    return (int32_t)n;
}

static int32_t mixer(uint32_t n, uint32_t v)
{
    uint32_t g;
    if (n == NKSM_SOURCE) {
        if (!(card->caps & NKSC_REC))
            return NK_E_NOTFOUND;
        if (v != 0xFFFFFFFFUL) {
            if (v > 1)
                return NK_E_ARG;
            if (!card->source(v)) {
                card->source(source);
                return NK_E_NOTFOUND;
            }
            source = (uint8_t)v;
            rec_level();
        }
        return source;
    }
    if (n > NKSM_MIC || (v != 0xFFFFFFFFUL && v > 100))
        return NK_E_ARG;
    if (n == NKSM_FM && !(card->caps & (NKSC_OPL2 | NKSC_OPL3)))
        return NK_E_NOTFOUND;
    g = card->mixer(n, -1) >= 0;
    if (!g && n > NKSM_WAVE && n != NKSM_CD && !(n >= NKSM_LINE && card->caps & NKSC_REC))
        return NK_E_NOTFOUND;
    if (v == 0xFFFFFFFFUL)
        return vol[n];
    vol[n] = (uint8_t)v;
    if (n >= NKSM_LINE)
        rec_level();
    if (g) {
        card->mixer(n, (int)v);
        return (int32_t)v;
    }
    /* Regler, die der Karte fehlen, rechnet der Mischer; quadratisch, wie das Ohr */
    for (g = 256, n = 0; n < 2; n++)
        if (card->mixer(n, -1) < 0)
            g = g * vol[n] * vol[n] / 10000;
    gain = g;
    return (int32_t)v;
}

/* beim Start: gemerkte Lautstaerken, Reihenfolge wie NKSM_*, FFh = keine */
void snd_levels(const uint8_t *v)
{
    uint32_t n;
    for (n = 0; card && n <= NKSM_MIC; n++)
        if (v[n] <= 100)
            mixer(n, v[n]);
}

int32_t snd_ctl(struct kobj *k, const uint32_t *a)
{
    struct stream *s = (struct stream *)k;
    struct nk_sndinfo i;
    struct list *l;
    int32_t r = 0;

    switch (a[1]) {
    case NKS_FORMAT:
        return s->art && s->art != NKSO_REC ? NK_E_ARG : format(s, a[2]);
    case NKS_DRAIN:
        return drain(s);
    case NKS_TONE:
        if (s->art != NKSO_SPEAKER || (a[2] && (a[2] < 20 || a[2] > 20000)))
            return NK_E_ARG;
        hal_beep(a[2]);
        return 0;
    }
    memset(&i, 0, sizeof i);
    mutex_lock(&lock);
    switch (a[1]) {
    case NKS_STOP:
        if (s->art) {
            if (s->art == NKSO_REC)
                rec_off();
            break;
        }
        s->out = s->in;                 /* der Ring spielt noch zu Ende */
        s->run = 0;
        break;
    case NKS_LEFT:
        r = s->art >= NKSO_REC ? (int32_t)left(s) : s->rate ? unheard(s) : 0;
        break;
    case NKS_LOST:
        r = (int32_t)s->lost;
        break;
    case NKS_MIXER:
        r = mixer(a[2], a[3]);
        break;
    case NKS_INFO:
        memcpy(i.name, card->name, sizeof i.name);
        i.caps = card->caps;
        i.rate = playing ? hz : 0;
        i.gaps = gaps;
        for (l = streams.next; l != &streams; l = l->next)
            i.streams++;
        break;
    default:
        r = NK_E_ARG;
    }
    mutex_unlock(&lock);
    return a[1] == NKS_INFO ? copy_out(a[2], &i, sizeof i) : r;
}

/* --- fuer Ton-CDs (cdaudio.c) ----------------------------------------------- */

struct kobj *snd_open_cd(int *err)
{
    static const struct nk_sndfmt f = { 44100, 2, 16, 0 };
    int32_t r;
    struct kobj *k = snd_open(NKSO_PCM, &r);
    if (k) {
        r = setup((struct stream *)k, &f);
        if (r) {
            snd_close(k);
            k = 0;
        }
    }
    *err = r;
    return k;
}

/* Den Regler rechnet der Mischer hier hinein: er wirkt so nach einem Drittel Sekunde,
 * kostet dafuer nur, wenn er nicht ganz offen ist */
static HOT void take(int16_t *d, const int16_t *s, uint32_t n)
{
    int32_t g = vol[NKSM_CD] * vol[NKSM_CD] * 256 / 10000;
    if (g == 256)
        memcpy(d, s, n);
    else
        for (n >>= 1; n; n--)
            *d++ = (int16_t)(*s++ * g >> 8);
}

void snd_feed(struct kobj *k, const uint32_t *page, uint32_t len, volatile uint8_t *quit)
{
    struct stream *s = (struct stream *)k;
    uint32_t done = 0, n, o;
    while (done < len && !*quit) {
        n = s->size - left(s);
        if (!n) {
            room(s);
            wait_one(&s->can, 1000);
            continue;
        }
        o = s->in & (s->size - 1);
        n = n < len - done ? n : len - done;
        n = n < PAGE_SIZE - (o & (PAGE_SIZE - 1)) ? n : PAGE_SIZE - (o & (PAGE_SIZE - 1));
        n = n < PAGE_SIZE - (done & (PAGE_SIZE - 1)) ? n : PAGE_SIZE - (done & (PAGE_SIZE - 1));
        take((int16_t *)hal_p2v(s->pg[o >> PAGE_SHIFT] + (o & (PAGE_SIZE - 1))),
             (const int16_t *)hal_p2v(page[done >> PAGE_SHIFT] + (done & (PAGE_SIZE - 1))), n);
        __asm__ volatile("" : : : "memory");
        s->in += n;
        done += n;
        if (!s->run && left(s) >= s->need)
            event_set(&tick);
    }
}

void snd_finish(struct kobj *k, volatile uint8_t *quit)
{
    struct stream *s = (struct stream *)k;
    mutex_lock(&lock);
    event_reset(&s->idle);
    s->go = 1;
    mutex_unlock(&lock);
    event_set(&tick);
    while (!*quit && wait_one(&s->idle, 1000) == WAIT_TIMEOUT)
        ;
}

void snd_poke(struct kobj *k)
{
    struct stream *s = (struct stream *)k;
    event_set(&s->can);
    event_set(&s->idle);
}

void snd_hold(struct kobj *k, int on)
{
    struct stream *s = (struct stream *)k;
    mutex_lock(&lock);
    s->held = (uint8_t)on;
    if (on)
        s->run = 0;
    mutex_unlock(&lock);
    event_set(&tick);
}

uint32_t snd_heard(struct kobj *k)
{
    struct stream *s = (struct stream *)k;
    uint32_t n;
    mutex_lock(&lock);
    n = s->in - (uint32_t)unheard(s);
    mutex_unlock(&lock);
    return n;
}

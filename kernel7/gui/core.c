/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32: Speicher, Threads, Nachrichten, Fenster
 *
 * Ein Hauptfenster ist ein Fenster des Anzeigedienstes samt dessen Rahmen,
 * alles darin verwaltet das Programm selbst. Je Fenster merkt es sich ein
 * Rechteck, das neu zu zeichnen ist; ein eigenes Bild hat keins. */
#include "gi.h"

/* --- Speicher -------------------------------------------------------------- */

/* Bloecke liegen lueckenlos in Stuecken von 64 KB: Kopf mit Laenge (Vielfaches
 * von 16) und Bit 0 = belegt. Freie Nachbarn werden beim Suchen vereint. */
struct blk { uint32_t len, user, rsv[2]; };
struct arena { struct arena *next; uint32_t size, free, rsv; };
#define ARENA   65536U
#define BIG     (ARENA / 2)
static struct arena *arenas;

static struct blk *blk_next(struct blk *b)
{
    return (struct blk *)((uint8_t *)b + (b->len & ~1U));
}
static struct blk *take(struct arena *a, uint32_t n)
{
    struct blk *b = (struct blk *)(a + 1), *k;
    for (; b->len; b = blk_next(b)) {
        if (b->len & 1)
            continue;
        while (k = blk_next(b), k->len && !(k->len & 1))
            b->len += k->len;
        if (b->len < n)
            continue;
        if (b->len - n >= 48) {
            k = (struct blk *)((uint8_t *)b + n);
            k->len = b->len - n;
            b->len = n;
        }
        a->free -= b->len;
        b->len |= 1;
        return b;
    }
    return 0;
}
void *GuiAlloc(unsigned n)
{
    uint32_t want = (n + sizeof(struct blk) + 15) & ~15U;
    struct arena *a;
    struct blk *b = 0;
    if (want < n)
        return 0;
    if (want >= BIG) {                  /* eigener Bereich, der Kernel nullt ihn */
        unsigned r = DosAllocMem(want);
        if (FAPI_FAILED(r))
            return 0;
        b = GUI_PTR(r);
        b->len = 0;
        b->user = n;
        return b + 1;
    }
    for (a = arenas; a && !b; a = a->next)
        if (a->free >= want)
            b = take(a, want);
    if (!b) {
        unsigned r = DosAllocMem(ARENA);
        if (FAPI_FAILED(r))
            return 0;
        a = GUI_PTR(r);
        a->next = arenas;
        a->size = ARENA;
        a->free = ARENA - sizeof *a - sizeof *b;
        arenas = a;
        b = (struct blk *)(a + 1);
        b->len = a->free;
        blk_next(b)->len = 0;
        b = take(a, want);
    }
    b->user = n;
    return memset(b + 1, 0, n);
}
void GuiFree(void *p)
{
    struct blk *b = (struct blk *)p - 1;
    struct arena *a;
    if (!p)
        return;
    if (!b->len) {
        DosFreeMem((unsigned)(uintptr_t)b);
        return;
    }
    for (a = arenas; a; a = a->next)
        if ((uint8_t *)b > (uint8_t *)a && (uint8_t *)b < (uint8_t *)a + a->size) {
            b->len &= ~1U;
            a->free += b->len;
            return;
        }
}
unsigned GuiMemSize(const void *p) { return p ? ((const struct blk *)p - 1)->user : 0; }
void *GuiRealloc(void *p, unsigned n)
{
    struct blk *b = (struct blk *)p - 1;
    void *q;
    if (!p)
        return GuiAlloc(n);
    if (b->len && n + sizeof *b <= (b->len & ~1U)) {
        if (n > b->user)
            memset((uint8_t *)p + b->user, 0, n - b->user);
        b->user = n;
        return p;
    }
    q = GuiAlloc(n);
    if (q) {
        memcpy(q, p, b->user < n ? b->user : n);
        GuiFree(p);
    }
    return q;
}

/* --- Texte ------------------------------------------------------------------ */

int s_len(const char *s) { return s ? (int)lib_len(s) : 0; }
void s_cpy(char *d, const char *s, int max)
{
    if (max <= 0)
        return;
    while (--max && s && *s)
        *d++ = *s++;
    *d = 0;
}
char *dup(const char *s)
{
    unsigned n = (unsigned)s_len(s) + 1;
    char *d = GuiAlloc(n);
    if (d)
        s_cpy(d, s, (int)n);
    return d;
}
int upc(int c) { return CHAR_IN(lib_up((char)GLYPH(c))); }
int s_icmp(const char *a, const char *b)
{
    while (*a && upc(*a) == upc(*b))
        a++, b++;
    return upc(*a) - upc(*b);
}

/* --- Threads ---------------------------------------------------------------- */

struct thr *me;
static struct thr first, *thrs = &first;
static int32_t lock = -1;               /* Mutex: wer ihn hat, ist me */

uint32_t ms_now(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    /* Frist und Abstaende rechnen mit 32 Bit, der Umlauf stoert nicht */
    return (uint32_t)((t >> 3) / 125);
}
static void others(void)                /* wer etwas zu zeichnen bekam, soll es wissen */
{
    struct thr *o;
    for (o = thrs; o; o = o->next)
        if (o->wake) {
            o->wake = 0;
            if (o != me)
                nk2(NK_SIGNAL, o->ev, 1);
        }
}
static struct thr *leave(void)
{
    struct thr *t = me;
    dsp_flush();
    if (lock >= 0) {
        others();
        nk2(NK_SIGNAL, lock, 1);
    }
    return t;
}
static void enter(struct thr *t)
{
    if (lock >= 0)
        nk_wait1(lock, NK_FOREVER);
    me = t;
}
/* Fuer GuiLeave und GuiEnter: wer drin war, steht am Ende des eigenen Stapels
 * nicht zur Verfuegung, also nach der Stapeladresse suchen */
struct tstack { struct tstack *next; struct thr *t; uint8_t *lo, *hi; };
static struct tstack *stacks;
static struct thr *self(void)
{
    uint8_t x;
    struct tstack *s;
    for (s = stacks; s; s = s->next)
        if (&x >= s->lo && &x < s->hi)
            return s->t;
    return &first;
}
const void *GuiSelf(void) { return me; }
void GuiLeave(void) { leave(); }
void GuiEnter(void) { enter(self()); }

struct tstart { void (*f)(void *); void *arg; struct tstack s; struct thr t; };
static struct tomb { struct tomb *next; } *tombs;       /* Stapel beendeter Threads */
static void orphans(struct thr *t);
static void __attribute__((noreturn)) thr_main(void *p)
{
    struct tstart *s = p;
    struct tstack **k;
    struct thr **q;
    struct tomb *m;
    enter(&s->t);
    s->f(s->arg);
    for (k = &stacks; *k != &s->s; k = &(*k)->next)
        ;
    *k = s->s.next;
    for (q = &thrs; *q != &s->t; q = &(*q)->next)
        ;
    *q = s->t.next;
    orphans(&s->t);
    others();
    nk1(NK_CLOSE, s->t.ev);
    dsp_flush();
    me = &first;
    m = (struct tomb *)s->s.lo;
    GuiFree(s);
    m->next = tombs;
    tombs = m;
    /* Ab der Freigabe kann der Stapel schon einem anderen gehoeren: die
     * beiden letzten Aufrufe kommen ohne ihn aus */
    __asm__ volatile("int $0xC0\n1: mov %1, %%eax\n int $0xC0\n jmp 1b"
                     : : "a"(NK_SIGNAL), "i"(NK_THREAD_EXIT), "b"(lock), "c"(1), "d"(0),
                         "S"(0), "D"(0));
    __builtin_unreachable();
}
unsigned GuiThread(void (*f)(void *), void *arg, unsigned stack)
{
    struct tstart *s = GuiAlloc(sizeof *s);
    uint8_t *m;
    uint32_t *sp;
    int32_t h;
    while (tombs) {
        struct tomb *t = tombs;
        tombs = t->next;
        GuiFree(t);
    }
    if (stack < 16384)
        stack = 16384;
    m = GuiAlloc(stack < BIG ? BIG : stack);
    if (!s || !m) {
        GuiFree(s);
        GuiFree(m);
        return FAPI_ERR_NOMEM;
    }
    if (lock < 0) {
        lock = nk2(NK_CREATE, NKO_MUTEX, 0);
        if (lock < 0)
            return FAPI_ERR_NOMEM;
        nk_wait1(lock, NK_FOREVER);     /* bisher allein, ab jetzt immer damit */
    }
    s->f = f;
    s->arg = arg;
    s->t.ev = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    s->s.t = &s->t;
    s->s.lo = m;
    s->s.hi = m + GuiMemSize(m);
    s->s.next = stacks;
    stacks = &s->s;
    s->t.next = thrs->next;
    thrs->next = &s->t;
    sp = (uint32_t *)((uintptr_t)s->s.hi & ~15U);
    h = nk4(NK_THREAD_START, thr_main, sp, s, 8);     /* 8 = normal */
    if (h < 0) {
        stacks = s->s.next;
        thrs->next = s->t.next;
        nk1(NK_CLOSE, s->t.ev);
        GuiFree(s);
        GuiFree(m);
        return FAPI_ERR_NOMEM;
    }
    return (unsigned)h;
}

/* --- Nachrichten ------------------------------------------------------------ */

static struct timer { struct timer *next; HWND h; unsigned id; uint32_t ms, due; } *timers;

void post(struct wnd *w, unsigned m, unsigned wp, DWORD lp, int ch)
{
    struct thr *t = w ? w->thr : me;
    struct qmsg *q;
    if (t->qn == NQ)
        return;
    if (m == WM_MOUSEMOVE && t->qn) {   /* die letzte Bewegung genuegt */
        q = &t->q[(t->qr + t->qn - 1) % NQ];
        if (q->m.message == WM_MOUSEMOVE && q->m.hwnd == (w ? w->h : 0)) {
            q->m.lParam = lp;
            q->m.wParam = wp;
            q->m.pt.x = m_x;
            q->m.pt.y = m_y;
            return;
        }
    }
    q = &t->q[(t->qr + t->qn++) % NQ];
    q->m = (MSG){ w ? w->h : 0, m, wp, lp, ms_now(), { m_x, m_y } };
    q->ch = ch;
    if (t != me)
        nk2(NK_SIGNAL, t->ev, 1);
}
BOOL GuiPostMessage(HWND h, WORD m, WORD wp, DWORD lp)
{
    struct wnd *w = W(h);
    if (h && !w)
        return 0;
    post(w, m, wp, lp, 0);
    return 1;
}
long send(HWND h, unsigned m, unsigned wp, DWORD lp)
{
    struct wnd *w = W(h);
    return w && w->proc ? w->proc(h, m, wp, lp) : 0;
}
long GuiSendMessage(HWND h, WORD m, WORD wp, DWORD lp) { return send(h, m, wp, lp); }
long GuiSendMessageStr(HWND h, WORD m, WORD wp, const char *s)
{
    return send(h, m, wp, (DWORD)(uintptr_t)s);
}
long GuiSendMessageBuf(HWND h, WORD m, WORD wp, void *buf, WORD n, BOOL back)
{
    (void)n;
    (void)back;
    return send(h, m, wp, (DWORD)(uintptr_t)buf);
}

static struct wnd *dirty(struct wnd *w, struct thr *t)  /* erst Eltern, dann Kinder */
{
    struct wnd *k, *r;
    for (; w; w = w->next) {
        if (!(w->style & WS_VISIBLE) || (w->parent == desk && !w->wid))
            continue;
        if (w->thr == t && !w->noredraw && (!EMPTY(w->upd) || w->nc))
            return w;
        k = w->mini ? 0 : w->child;
        if (k && (r = dirty(k, t)))
            return r;
    }
    return 0;
}
/* Rahmen gleich zeichnen; 1: der Inhalt ist auch dran */
static int paint_due(struct wnd *w)
{
    if (w->nc) {
        w->nc = 0;
        nc_paint(w);
    }
    return !EMPTY(w->upd);
}
static int want(const MSG *m, HWND h, unsigned lo, unsigned hi)
{
    return (!h || m->hwnd == h) && ((!lo && !hi) || (m->message >= lo && m->message <= hi));
}
static int next_msg(MSG *m, HWND h, unsigned lo, unsigned hi, int take_it)
{
    struct thr *t = me;
    struct timer *tm;
    struct wnd *w;
    uint32_t now;
    unsigned i;
    for (i = 0; i < t->qn; i++) {
        struct qmsg *q = &t->q[(t->qr + i) % NQ];
        if (!want(&q->m, h, lo, hi))
            continue;
        *m = q->m;
        t->ch = q->ch;
        if (take_it) {
            for (; i; i--)              /* die davor ruecken auf */
                t->q[(t->qr + i) % NQ] = t->q[(t->qr + i - 1) % NQ];
            t->qr = (t->qr + 1) % NQ;
            t->qn--;
        }
        return 1;
    }
    if (t->quit) {
        *m = (MSG){ 0, WM_QUIT, (WORD)t->qcode, 0, ms_now(), { m_x, m_y } };
        if (take_it)
            t->quit = 0;
        return 1;
    }
    while ((w = dirty(desk->child, t)) != 0)
        if (paint_due(w)) {
            *m = (MSG){ w->h, WM_PAINT, 0, 0, ms_now(), { m_x, m_y } };
            if (want(m, h, lo, hi))
                return 1;
            break;
        }
    now = ms_now();
    for (tm = timers; tm; tm = tm->next)
        if ((int32_t)(now - tm->due) >= 0 && (w = W(tm->h)) && w->thr == t) {
            *m = (MSG){ tm->h, WM_TIMER, tm->id, 0, now, { m_x, m_y } };
            if (!want(m, h, lo, hi))
                continue;
            if (take_it)
                tm->due = now + tm->ms;
            return 1;
        }
    return 0;
}
static uint32_t timer_left(void)
{
    uint32_t now = ms_now(), best = NK_FOREVER;
    struct timer *t;
    struct wnd *w;
    for (t = timers; t; t = t->next)
        if ((w = W(t->h)) && w->thr == me) {
            uint32_t d = (int32_t)(t->due - now) > 0 ? t->due - now : 0;
            best = d < best ? d : best;
        }
    return best;
}

static void event(struct de *e);
int pump(unsigned ms)
{
    struct de e;
    struct thr *t;
    int32_t h[2], r;
    int any = 0;
    if (ms && !dsp_more()) {
        h[0] = dsp_in;
        h[1] = me->ev;
        t = leave();
        r = nk4(NK_WAIT, h, t->ev >= 0 ? 2 : 1, NKW_ANY, ms);
        enter(t);
        if (r == NK_E_TIMEOUT)
            return 0;
        any = r == 1;
    }
    while (dsp_event(&e, 0)) {
        event(&e);
        any = 1;
        if (!dsp_more())
            break;
    }
    return any;
}
BOOL GuiPeekMessage(MSG *m, HWND h, WORD lo, WORD hi, WORD remove)
{
    pump(0);
    if (next_msg(m, h, lo, hi, (int)(remove & 1)))
        return 1;
    dsp_flush();
    if (thrs->next) {                   /* wer nur nachsieht, gibt trotzdem ab */
        struct thr *t = leave();
        nk0(NK_YIELD);
        enter(t);
    }
    return 0;
}
BOOL GuiGetMessage(MSG *m, HWND h, WORD lo, WORD hi)
{
    if (timers && !me->qn)              /* sonst kaeme bei einem Zeitgeber, der */
        pump(0);                        /* immer schon faellig ist, keine Taste an */
    while (!next_msg(m, h, lo, hi, 1))
        pump(timer_left());
    return m->message != WM_QUIT;
}
int GuiWait(int32_t *h, unsigned n, unsigned ms, BOOL msg)
{
    int32_t k[34];
    unsigned i, c = n;
    struct thr *t;
    int r;
    MSG m;
    for (i = 0; i < n && i < 32; i++)
        k[i] = h[i];
    if (msg) {
        if (dsp_more() || next_msg(&m, 0, 0, 0, 0))
            return (int)n;
        k[c++] = dsp_in;
        if (me->ev >= 0)
            k[c++] = me->ev;
        i = timer_left();
        ms = i < ms ? i : ms;
    }
    t = leave();
    r = nk4(NK_WAIT, k, c, NKW_ANY, ms);
    enter(t);
    return msg && r >= (int)n && r < (int)c ? (int)n : r;
}
long GuiDispatchMessage(const MSG *m)
{
    long r = m->hwnd ? send(m->hwnd, m->message, m->wParam, m->lParam) : 0;
    if (m->message == WM_PAINT && W(m->hwnd))
        GuiValidate(m->hwnd);           /* wer nicht zeichnet, wird nicht ewig gefragt */
    return r;
}
BOOL GuiTranslateMessage(const MSG *m)
{
    int sys = m->message == WM_SYSKEYDOWN;
    if ((m->message != WM_KEYDOWN && !sys) || !me->ch)
        return 0;
    post(W(m->hwnd), sys ? WM_SYSCHAR : WM_CHAR, (WORD)me->ch, m->lParam, 0);
    me->ch = 0;
    return 1;
}
void GuiPostQuitMessage(int code)
{
    me->quit = 1;
    me->qcode = code;
}
int GuiRun(void)
{
    MSG m;
    while (GuiGetMessage(&m, 0, 0, 0)) {
        GuiTranslateMessage(&m);
        GuiDispatchMessage(&m);
    }
    return (int)m.wParam;
}
WORD GuiSetTimer(HWND h, WORD id, WORD ms)
{
    struct timer *t;
    for (t = timers; t && (t->h != h || t->id != id); t = t->next)
        ;
    if (!t) {
        t = GuiAlloc(sizeof *t);
        if (!t)
            return 0;
        t->h = h;
        t->id = id;
        t->next = timers;
        timers = t;
    }
    t->ms = ms < 10 ? 10 : ms;
    t->due = ms_now() + t->ms;
    return id ? id : 1;
}
BOOL GuiKillTimer(HWND h, WORD id)
{
    struct timer **p, *t;
    for (p = &timers; (t = *p) != 0; p = &t->next)
        if (t->h == h && t->id == id) {
            *p = t->next;
            GuiFree(t);
            return 1;
        }
    return 0;
}

/* --- Fenster: Verzeichnis, Lage --------------------------------------------- */

#define NWND    1024
static struct wnd *ww[NWND];
static struct wnd desk_w;
struct wnd *desk = &desk_w;
static struct cls *classes;
HWND h_focus, h_capture, h_active;
int m_x, m_y;
unsigned m_buttons, m_keys;
static int scr_w = 640, scr_h = 480;
static uint8_t wids[32];

static void orphans(struct thr *t)       /* seine Fenster bekommt der erste */
{
    unsigned i;
    for (i = 1; i < NWND; i++)
        if (ww[i] && ww[i]->thr == t)
            ww[i]->thr = &first;
}
struct wnd *W(HWND h) { return h < NWND ? ww[h] : 0; }
static struct cls *find_class(const char *n)
{
    struct cls *c;
    for (c = classes; c && s_icmp(c->name, n); c = c->next)
        ;
    return c;
}
uint8_t new_wid(void)
{
    static unsigned last;               /* reihum: spaete Ereignisse eines */
    unsigned i, k;                      /* geschlossenen treffen kein neues */
    for (k = 0; k < 254; k++)
        if (i = 1 + (last + k) % 254, !(wids[i >> 3] & 1 << (i & 7))) {
            last = i;
            wids[i >> 3] |= (uint8_t)(1 << (i & 7));
            clip_forget((uint8_t)i);
            return (uint8_t)i;
        }
    return 0;
}
void wid_free(uint8_t id) { wids[id >> 3] &= (uint8_t)~(1 << (id & 7)); }
struct wnd *by_wid(unsigned id)
{
    struct wnd *w;
    for (w = desk->child; w && w->wid != id; w = w->next)
        ;
    return id ? w : 0;
}
struct wnd *top_of(struct wnd *w)
{
    while (w && w->parent != desk)
        w = w->parent;
    return w;
}
static int is_top(const struct wnd *w) { return w->parent == desk; }

void origin(struct wnd *w, int *x, int *y)
{
    *x = *y = 0;
    for (; !is_top(w) && w != desk; w = w->parent) {
        *x += w->x + w->parent->c.x0;
        *y += w->y + w->parent->c.y0;
    }
}
/* Bildschirmpunkt der Ecke (0, 0) des Dienst-Fensters */
static void edge_of(struct wnd *t, int *x, int *y)
{
    int f = t->style & (WS_CAPTION | WS_THICKFRAME) ? FRW : 0;
    *x = t->x + f;
    *y = t->y + f + (f ? GuiGetSystemMetrics(SM_CYCAPTION) : 0);
}
int shown(struct wnd *w)
{
    for (; w && w != desk; w = w->parent)
        if (!(w->style & WS_VISIBLE) || (w->parent != desk && w->parent->mini))
            return 0;
    return w == desk;
}

void rgn_sub(struct rgn *g, const struct rc *r)
{
    struct rgn n;
    int i;
    n.n = 0;
    for (i = 0; i < g->n; i++) {
        struct rc a = g->r[i], b = a, o[4];
        int k = 0;
        if (!cut(&b, r)) {
            if (n.n < NRGN)
                n.r[n.n++] = a;
            continue;
        }
        if (a.y0 < b.y0) o[k++] = (struct rc){ a.x0, a.y0, a.x1, b.y0 };
        if (a.x0 < b.x0) o[k++] = (struct rc){ a.x0, b.y0, b.x0, b.y1 };
        if (b.x1 < a.x1) o[k++] = (struct rc){ b.x1, b.y0, a.x1, b.y1 };
        if (b.y1 < a.y1) o[k++] = (struct rc){ a.x0, b.y1, a.x1, a.y1 };
        while (k && n.n < NRGN)
            n.r[n.n++] = o[--k];
    }
    g->n = n.n;
    memcpy(g->r, n.r, (unsigned)n.n * sizeof *n.r);
}
/* sichtbarer Teil im Dienst-Fenster; client: nur der Inhalt, ohne die Kinder,
 * wenn das Fenster sie ausspart */
void visible(struct wnd *w, struct rgn *g, int client)
{
    struct wnd *p, *k;
    struct rc a;
    int x, y;
    g->n = 0;
    if (!shown(w) || !top_of(w)->wid || w->noredraw)
        return;
    origin(w, &x, &y);
    a = client ? (struct rc){ x + w->c.x0, y + w->c.y0, x + w->c.x1, y + w->c.y1 }
               : (struct rc){ x, y, x + w->w, y + w->h_ };
    for (p = w->parent; p && p != desk; p = p->parent) {
        struct rc b;
        origin(p, &x, &y);
        b = (struct rc){ x + p->c.x0, y + p->c.y0, x + p->c.x1, y + p->c.y1 };
        if (!cut(&a, &b))
            return;
    }
    if (EMPTY(a))
        return;
    g->n = 1;
    g->r[0] = a;
    for (p = w; !is_top(p); p = p->parent) {
        if (!(p->style & WS_CLIPSIBLINGS))
            continue;
        for (k = p->parent->child; k && k != p; k = k->next)
            if (k->style & WS_VISIBLE) {
                origin(k, &x, &y);
                a = (struct rc){ x, y, x + k->w, y + k->h_ };
                rgn_sub(g, &a);
            }
    }
    if (client && w->style & WS_CLIPCHILDREN)
        for (k = w->child; k; k = k->next)
            if (k->style & WS_VISIBLE) {
                origin(k, &x, &y);
                a = (struct rc){ x, y, x + k->w, y + k->h_ };
                rgn_sub(g, &a);
            }
}

/* --- neu zeichnen -------------------------------------------------------------- */

static void join(struct rc *a, const struct rc *b)
{
    if (EMPTY(*b))
        return;
    if (EMPTY(*a)) {
        *a = *b;
        return;
    }
    if (b->x0 < a->x0) a->x0 = b->x0;
    if (b->y0 < a->y0) a->y0 = b->y0;
    if (b->x1 > a->x1) a->x1 = b->x1;
    if (b->y1 > a->y1) a->y1 = b->y1;
}
void inval(struct wnd *w, const struct rc *r, int erase)
{
    struct rc a = { 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0 };
    struct wnd *k;
    if (!(w->style & WS_VISIBLE) || (r && !cut(&a, r)))
        return;
    join(&w->upd, &a);
    w->thr->wake = 1;
    w->erase |= (uint8_t)(erase != 0);
    if (w->style & WS_CLIPCHILDREN || !erase)
        return;
    for (k = w->child; k; k = k->next) {
        struct rc b = { a.x0 - k->x, a.y0 - k->y, a.x1 - k->x, a.y1 - k->y };
        expose(k, b);
    }
}
void expose(struct wnd *w, struct rc r)         /* samt Rand und Kindern */
{
    struct rc a = { 0, 0, w->w, w->h_ }, b;
    struct wnd *k;
    if (!(w->style & WS_VISIBLE) || !cut(&a, &r))
        return;
    b = a;
    if (a.x0 < w->c.x0 || a.y0 < w->c.y0 || a.x1 > w->c.x1 || a.y1 > w->c.y1) {
        w->nc = 1;
        w->thr->wake = 1;
    }
    a.x0 -= w->c.x0;
    a.x1 -= w->c.x0;
    a.y0 -= w->c.y0;
    a.y1 -= w->c.y0;
    b = (struct rc){ 0, 0, w->c.x1 - w->c.x0, w->c.y1 - w->c.y0 };
    if (!cut(&a, &b) || w->mini)
        return;
    join(&w->upd, &a);
    w->thr->wake = 1;
    w->erase = 1;
    for (k = w->child; k; k = k->next)
        expose(k, (struct rc){ a.x0 - k->x, a.y0 - k->y, a.x1 - k->x, a.y1 - k->y });
}
void inval_all(struct wnd *w)
{
    expose(w, (struct rc){ 0, 0, w->w, w->h_ });
}
/* was w verdeckt hat, zeigen Eltern und die Geschwister darunter */
static void uncover(struct wnd *w)
{
    struct wnd *p = w->parent, *k;
    struct rc r = { w->x, w->y, w->x + w->w, w->y + w->h_ };
    if (p == desk)
        return;
    if (!shown(p))
        return;
    join(&p->upd, &r);
    p->thr->wake = 1;
    p->erase = 1;
    for (k = w->next; k; k = k->next)
        expose(k, (struct rc){ r.x0 - k->x, r.y0 - k->y, r.x1 - k->x, r.y1 - k->y });
    if (!(w->style & WS_CLIPSIBLINGS))
        for (k = p->child; k && k != w; k = k->next)
            expose(k, (struct rc){ r.x0 - k->x, r.y0 - k->y, r.x1 - k->x, r.y1 - k->y });
}
void GuiInvalidateRect(HWND h, const RECT *r, BOOL erase)
{
    struct wnd *w = W(h);
    struct rc a;
    if (!w)
        return;
    if (r)
        a = (struct rc){ r->left, r->top, r->right, r->bottom };
    inval(w, r ? &a : 0, erase);
}
void GuiValidate(HWND h)
{
    struct wnd *w = W(h);
    if (w) {
        w->upd = (struct rc){ 0, 0, 0, 0 };
        w->erase = 0;
    }
}
BOOL GuiInvalidated(HWND h)
{
    struct wnd *w = W(h);
    return w && !EMPTY(w->upd);
}
void GuiUpdateWindow(HWND h)
{
    struct wnd *w = W(h), *k;
    if (!w || w->noredraw || !shown(w) || !top_of(w)->wid)
        return;
    if (paint_due(w)) {
        send(h, WM_PAINT, 0, 0);
        GuiValidate(h);
    }
    for (k = W(h) ? w->child : 0; k; k = k->next)
        if (k->style & WS_VISIBLE)
            GuiUpdateWindow(k->h);
}
HDC GuiBeginPaint(HWND h, PAINTSTRUCT *ps)
{
    struct wnd *w = W(h);
    struct rc r;
    HDC dc;
    memset(ps, 0, sizeof *ps);
    if (!w)
        return 0;
    r = w->upd;
    ps->fErase = w->erase;
    GuiValidate(h);
    ps->hdc = dc = dc_new(w, 1, &r);
    ps->rcPaint = (RECT){ r.x0, r.y0, r.x1, r.y1 };
    if (ps->fErase)
        ps->fErase = !send(h, WM_ERASEBKGND, dc, 0);
    return dc;
}
void GuiEndPaint(HWND h, const PAINTSTRUCT *ps)
{
    (void)h;
    dc_free(ps->hdc);
}
void GuiScrollWindow(HWND h, int dx, int dy, const RECT *r, const RECT *clip)
{
    struct wnd *w = W(h), *k;
    struct rgn g;
    struct rc a, s;
    int x, y, cw, ch;
    if (!w || (!dx && !dy))
        return;
    cw = w->c.x1 - w->c.x0;
    ch = w->c.y1 - w->c.y0;
    a = r ? (struct rc){ r->left, r->top, r->right, r->bottom } : (struct rc){ 0, 0, cw, ch };
    if (clip) {
        s = (struct rc){ clip->left, clip->top, clip->right, clip->bottom };
        cut(&a, &s);
    }
    visible(w, &g, 1);
    origin(w, &x, &y);
    x += w->c.x0;
    y += w->c.y0;
    s = (struct rc){ a.x0 + x, a.y0 + y, a.x1 + x, a.y1 + y };
    /* nur ein ganz sichtbares Stueck laesst sich schieben */
    if (g.n != 1 || !cut(&s, &g.r[0]) || s.x1 - s.x0 != a.x1 - a.x0 ||
        s.y1 - s.y0 != a.y1 - a.y0 || !EMPTY(w->upd) || w->noredraw ||
        dx >= a.x1 - a.x0 || -dx >= a.x1 - a.x0 || dy >= a.y1 - a.y0 || -dy >= a.y1 - a.y0)
        inval(w, &a, 1);
    else {
        int cx = a.x1 - a.x0 - (dx < 0 ? -dx : dx), cy = a.y1 - a.y0 - (dy < 0 ? -dy : dy);
        clip_to(top_of(w)->wid, 0);
        dsp_copy(top_of(w)->wid, s.x0 + (dx < 0 ? -dx : 0), s.y0 + (dy < 0 ? -dy : 0),
                 s.x0 + (dx > 0 ? dx : 0), s.y0 + (dy > 0 ? dy : 0), (unsigned)cx,
                 (unsigned)cy);
        if (dy) {
            s = dy > 0 ? (struct rc){ a.x0, a.y0, a.x1, a.y0 + dy }
                       : (struct rc){ a.x0, a.y1 + dy, a.x1, a.y1 };
            inval(w, &s, 1);
        }
        if (dx) {
            s = dx > 0 ? (struct rc){ a.x0, a.y0, a.x0 + dx, a.y1 }
                       : (struct rc){ a.x1 + dx, a.y0, a.x1, a.y1 };
            inval(w, &s, 1);
        }
    }
    if (!r)
        for (k = w->child; k; k = k->next) {
            k->x += dx;
            k->y += dy;
        }
}

/* --- Lage und Groesse -------------------------------------------------------------- */

void frame_calc(struct wnd *w)          /* w->c aus Stil und Groesse */
{
    struct rc c = { 0, 0, w->w, w->h_ };
    if (w->popup) {
        if (w->style & WS_BORDER)
            c = (struct rc){ 1, 1, w->w - 1, w->h_ - 1 };
    } else if (is_top(w)) {
        if (w->id && M(w->id) && !(w->style & WS_CHILD))
            c.y0 += BARH;
    } else if (w->mini)
        c = (struct rc){ 0, 0, 0, 0 };
    else if (w->style & WS_THICKFRAME && (w->style & WS_CAPTION) == WS_CAPTION) {
        int f = mdi_child(w) && w->style & WS_MAXIMIZE ? 0 : FRW;
        c = (struct rc){ f, f ? f + CAPH : 0, w->w - f, w->h_ - f };
    } else if (w->style & (WS_BORDER | WS_DLGFRAME))
        c = (struct rc){ 1, 1, w->w - 1, w->h_ - 1 };
    if (w->style & WS_VSCROLL)
        c.x1 -= SBW - 1;
    if (w->style & WS_HSCROLL)
        c.y1 -= SBW - 1;
    if (c.x1 < c.x0) c.x1 = c.x0;
    if (c.y1 < c.y0) c.y1 = c.y0;
    w->c = c;
}
static DWORD size_lp(struct wnd *w)
{
    return MAKELONG(w->c.x1 - w->c.x0, w->c.y1 - w->c.y0);
}
static unsigned size_wp(struct wnd *w)
{
    return w->style & WS_MINIMIZE ? SIZE_MINIMIZED
           : w->style & WS_MAXIMIZE ? SIZE_MAXIMIZED : SIZE_RESTORED;
}
/* Kind an eine andere Stelle; schickt WM_MOVE und WM_SIZE */
void place(struct wnd *w, int x, int y, int cx, int cy)
{
    int moved = x != w->x || y != w->y, sized;
    int vis = shown(w) && !w->noredraw, copy = 0;
    struct rc was = { w->x, w->y, w->x + w->w, w->y + w->h_ }, oc = w->c;
    struct rgn a, b;
    HWND h = w->h;
    cx = cx < 0 ? 0 : cx;
    cy = cy < 0 ? 0 : cy;
    sized = cx != w->w || cy != w->h_;
    if (vis && moved && !sized && !is_top(w)) {
        visible(w, &a, 0);
        copy = a.n == 1 && a.r[0].x1 - a.r[0].x0 == cx && a.r[0].y1 - a.r[0].y0 == cy &&
               EMPTY(w->upd) && !w->nc;
    }
    if (vis && (moved || sized) && !copy)
        uncover(w);
    w->x = x;
    w->y = y;
    w->w = cx;
    w->h_ = cy;
    frame_calc(w);
    if (copy) {
        struct wnd *k;
        visible(w, &b, 0);
        if (b.n == 1 && b.r[0].x1 - b.r[0].x0 == cx && b.r[0].y1 - b.r[0].y0 == cy) {
            struct rgn u;
            int i;
            clip_to(top_of(w)->wid, 0);
            dsp_copy(top_of(w)->wid, a.r[0].x0, a.r[0].y0, b.r[0].x0, b.r[0].y0,
                     (unsigned)cx, (unsigned)cy);
            u.n = 1;
            u.r[0] = was;
            rgn_sub(&u, &(struct rc){ x, y, x + cx, y + cy });
            for (i = 0; i < u.n; i++) {
                w->parent->thr->wake = 1;
                join(&w->parent->upd, &u.r[i]);
                w->parent->erase = 1;
                for (k = w->next; k; k = k->next)
                    expose(k, (struct rc){ u.r[i].x0 - k->x, u.r[i].y0 - k->y,
                                           u.r[i].x1 - k->x, u.r[i].y1 - k->y });
            }
        } else {
            struct rc now = { w->x, w->y, w->x + cx, w->y + cy };
            w->parent->thr->wake = 1;
            join(&w->parent->upd, &was);
            w->parent->erase = 1;
            for (k = w->next; k; k = k->next)
                expose(k, (struct rc){ was.x0 - k->x, was.y0 - k->y, was.x1 - k->x,
                                       was.y1 - k->y });
            (void)now;
            inval_all(w);
        }
    } else if (vis && (moved || sized)) {
        /* wer nur waechst und das nicht als Ganzes zeichnet, zeigt den Rest */
        if (!moved && !(w->cls->style & (CS_HREDRAW | CS_VREDRAW)) && !w->child &&
            !w->nc && oc.x0 == w->c.x0 && oc.y0 == w->c.y0 && w->w >= was.x1 - was.x0 &&
            w->h_ >= was.y1 - was.y0 && !(w->style & (WS_VSCROLL | WS_HSCROLL | WS_BORDER))) {
            struct rc r = { oc.x1, 0, w->c.x1, w->c.y1 }, s = { 0, oc.y1, w->c.x1, w->c.y1 };
            inval(w, &r, 1);
            inval(w, &s, 1);
        } else
            inval_all(w);
    }
    if (moved)
        send(h, WM_MOVE, 0, MAKELONG(w->x + w->c.x0, w->y + w->c.y0));
    if (sized && W(h))
        send(h, WM_SIZE, size_wp(w), size_lp(w));
}
void GuiMoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    struct wnd *w = W(h);
    int nr;
    if (!w)
        return;
    if (is_top(w) && !w->popup) {       /* Groesse mit Rahmen, verwaltet wird der Inhalt */
        int f = w->style & (WS_CAPTION | WS_THICKFRAME) ? FRW : 0;
        cx -= 2 * f;
        cy -= 2 * f + (f ? GuiGetSystemMetrics(SM_CYCAPTION) : 0);
        if (w->wid && (cx > 0 && cy > 0)) {
            dsp_place(w->wid, x == w->x && y == w->y ? DI_OWN : x, y, (unsigned)cx, (unsigned)cy);
            if (w->style & (WS_MINIMIZE | WS_MAXIMIZE)) {
                w->rest = (struct rc){ x, y, cx, cy };
                return;
            }
        }
    } else if (is_top(w) && w->wid)
        return;                         /* Klappfenster bleiben, wo sie aufgingen */
    nr = w->noredraw;
    if (!repaint)
        w->noredraw = 1;
    place(w, x, y, cx, cy);
    if (W(h))
        w->noredraw = (uint8_t)nr;
}
void raise_child(struct wnd *w)
{
    struct wnd **p, *k;
    int over = 0;
    if (!w->parent || w->parent->child == w)
        return;
    for (k = w->parent->child; k != w; k = k->next)
        over |= (k->style & WS_VISIBLE) != 0;
    for (p = &w->parent->child; *p != w; p = &(*p)->next)
        ;
    *p = w->next;
    w->next = w->parent->child;
    w->parent->child = w;
    if (over && !is_top(w) && shown(w))
        inval_all(w);
}
void GuiSetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, WORD fl)
{
    struct wnd *w = W(h);
    if (!w)
        return;
    if (!(fl & SWP_NOZORDER) && !after)
        raise_child(w);
    if (fl & SWP_NOSIZE && is_top(w) && !w->popup) {    /* mit Rahmen */
        RECT r;
        GuiGetWindowRect(h, &r);
        cx = r.right - r.left;
        cy = r.bottom - r.top;
        fl &= ~(WORD)SWP_NOSIZE;
        if (fl & SWP_NOMOVE)
            fl |= SWP_NOSIZE;
    }
    if (!(fl & SWP_NOMOVE) || !(fl & SWP_NOSIZE))
        GuiMoveWindow(h, fl & SWP_NOMOVE ? w->x : x, fl & SWP_NOMOVE ? w->y : y,
                      fl & SWP_NOSIZE ? w->w : cx, fl & SWP_NOSIZE ? w->h_ : cy,
                      !(fl & SWP_NOREDRAW));
    if (W(h) && fl & SWP_SHOWWINDOW)
        GuiShowWindow(h, SW_SHOW);
    if (W(h) && fl & SWP_HIDEWINDOW)
        GuiShowWindow(h, SW_HIDE);
}
void GuiBringWindowToTop(HWND h)
{
    struct wnd *w = W(h);
    if (w && is_top(w)) {
        if (w->wid)
            dsp_state(w->wid, DS_FRONT);
    } else if (w)
        raise_child(w);
}

/* --- Hauptfenster beim Dienst ------------------------------------------------------- */

void top_open(struct wnd *w)
{
    uint32_t f = 0, c = DC_ROLE + COLOR_WINDOW;
    struct wnd *o = w->owner;
    if (w->wid)
        return;
    w->wid = new_wid();
    if (w->cls->bg && w->cls->bg <= NCOLOR)     /* Systemfarbe + 1 */
        c = DC_ROLE + w->cls->bg - 1;
    else if (w->cls->bg)
        brush_rgb(w->cls->bg, &c);
    if (w->dlg)
        c = DC_ROLE + COLOR_BTNFACE;
    if (w->popup && o && o->wid) {
        int ex, ey;
        edge_of(o, &ex, &ey);
        dsp_open_at(w->wid, (unsigned)w->w, (unsigned)w->h_, c, DW_POPUP, "", w->x - ex,
                    w->y - ey, o->wid);
        return;
    }
    if (!o && w->style & WS_POPUP && w->ex & WS_EX_TOPMOST && !(w->style & WS_CAPTION))
        f |= DW_SCREEN;                 /* Bildschirmschoner */
    if (w->style & WS_THICKFRAME)
        f |= DW_SIZEABLE;
    if (w->x != CW_USEDEFAULT)
        f |= DW_PLACE;
    else
        w->x = w->y = 0;
    if (o && o->wid && !(o->style & WS_DISABLED))
        o = 0;                          /* nicht gesperrt: ein eigenes Fenster */
    if (o && o->wid)
        f |= DW_MODAL;
    if (w->style & WS_MINIMIZE)
        f |= DW_SYMBOL;
    if (w->style & WS_MAXIMIZE)
        f |= DW_BIG;
    dsp_open_at(w->wid, (unsigned)w->w, (unsigned)w->h_, c, f, w->text ? plain(w->text) : "",
                w->x, w->y, o ? o->wid : 0);
}
void top_shut(struct wnd *w)
{
    if (!w->wid)
        return;
    dsp_close(w->wid);
    wid_free(w->wid);
    w->wid = 0;
}

/* --- Klassen, Anlegen, Aufloesen -------------------------------------------------------- */

WORD GuiRegisterClass(const char *name, GUIPROC proc, WORD style, HBRUSH bg, HICON icon,
                      WORD cbwnd)
{
    struct cls *c = find_class(name);
    if (c)
        return 0;
    c = GuiAlloc(sizeof *c);
    if (!c)
        return 0;
    s_cpy(c->name, name, sizeof c->name);
    c->proc = proc;
    c->style = style;
    c->bg = bg;
    c->icon = icon;
    c->cbwnd = cbwnd;
    c->next = classes;
    classes = c;
    return 1;
}
BOOL GuiUnregisterClass(const char *name)
{
    struct cls **p, *c;
    unsigned i;
    for (p = &classes; (c = *p) && s_icmp(c->name, name); p = &c->next)
        ;
    for (i = 1; c && i < NWND; i++)
        if (ww[i] && ww[i]->cls == c)
            return 0;
    if (!c)
        return 0;
    *p = c->next;
    GuiFree(c);
    return 1;
}
static void unlink_wnd(struct wnd *w)
{
    struct wnd **p;
    for (p = &w->parent->child; *p && *p != w; p = &(*p)->next)
        ;
    if (*p)
        *p = w->next;
}
HWND GuiCreateWindow(DWORD ex, const char *cls, const char *title, DWORD style, int x, int y,
                     int cx, int cy, HWND parent, WORD id, DWORD param)
{
    struct cls *c = find_class(cls);
    struct wnd *w, *p = parent ? W(parent) : 0;
    CREATESTRUCT cs;
    unsigned i;
    HWND h;
    int child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
    if (!c || (child && !p))
        return 0;
    for (i = 1; i < NWND && ww[i]; i++)
        ;
    w = i < NWND ? GuiAlloc(sizeof *w) : 0;
    if (!w)
        return 0;
    ww[h = i] = w;
    w->h = h;
    w->cls = c;
    w->proc = c->proc;
    w->thr = me;
    w->style = style & ~WS_VISIBLE;
    w->ex = ex;
    w->id = id;
    w->text = dup(title);
    if (c->cbwnd)
        w->extra = GuiAlloc(c->cbwnd + 4);
    w->sb[0].on = (style & WS_HSCROLL) != 0;
    w->sb[1].on = (style & WS_VSCROLL) != 0;
    w->sb[0].hi = w->sb[1].hi = 100;
    if (child) {
        struct wnd **q;
        w->parent = p;
        if (mdi_child(w)) {             /* neue Fenster kommen nach vorn */
            w->next = p->child;
            p->child = w;
        } else {                        /* sonst nach hinten: Tab-Folge */
            for (q = &p->child; *q; q = &(*q)->next)
                ;
            *q = w;
        }
        w->x = x == CW_USEDEFAULT ? 0 : x;
        w->y = x == CW_USEDEFAULT || y == CW_USEDEFAULT ? 0 : y;
        w->w = cx == CW_USEDEFAULT ? 100 : cx;
        w->h_ = cx == CW_USEDEFAULT || cy == CW_USEDEFAULT ? 100 : cy;
    } else {
        /* cx, cy gelten mit Rahmen, verwaltet wird der Inhalt */
        int f = style & (WS_CAPTION | WS_THICKFRAME) ? FRW : 0;
        int t = f ? GuiGetSystemMetrics(SM_CYCAPTION) : 0;
        w->owner = p ? top_of(p) : 0;
        w->parent = desk;
        w->next = desk->child;
        desk->child = w;
        w->x = x;
        w->y = y;
        w->w = cx == CW_USEDEFAULT ? scr_w * 3 / 4 : cx - 2 * f;
        w->h_ = cx == CW_USEDEFAULT || cy == CW_USEDEFAULT ? scr_h * 3 / 4 : cy - 2 * f - t;
        w->rest = (struct rc){ w->x, w->y, w->w, w->h_ };
    }
    frame_calc(w);
    memset(&cs, 0, sizeof cs);
    cs.lpCreateParams = param;
    cs.hMenu = id;
    cs.hwndParent = parent;
    cs.x = x;
    cs.y = y;
    cs.cx = cx;
    cs.cy = cy;
    cs.style = style;
    cs.lpszName = title;
    cs.lpszClass = c->name;
    cs.dwExStyle = ex;
    if (!send(h, WM_NCCREATE, 0, (DWORD)(uintptr_t)&cs) ||
        send(h, WM_CREATE, 0, (DWORD)(uintptr_t)&cs) == -1) {
        if (W(h))
            GuiDestroyWindow(h);
        return 0;
    }
    if (!W(h))
        return 0;
    send(h, WM_SIZE, size_wp(w), size_lp(w));
    if (W(h) && !is_top(w))
        send(h, WM_MOVE, 0, MAKELONG(w->x + w->c.x0, w->y + w->c.y0));
    if (W(h) && style & WS_VISIBLE)
        GuiShowWindow(h, style & WS_MAXIMIZE ? SW_SHOWMAXIMIZED
                         : style & WS_MINIMIZE ? SW_SHOWMINIMIZED : SW_SHOW);
    return W(h) ? h : 0;
}
void GuiCreateChild(const char *cls, const char *title, DWORD style, int x, int y, int cx,
                    int cy, HWND parent, WORD id)
{
    GuiCreateWindow(0, cls, title, style | WS_CHILD, x, y, cx, cy, parent, id, 0);
}
HWND GuiCreateWindowD(DWORD ex, const char *cls, const char *title, DWORD style, int x, int y,
                      int cx, int cy, HWND parent, WORD id, const void *data, WORD n)
{
    (void)n;
    return GuiCreateWindow(ex, cls, title, style, x, y, cx, cy, parent, id,
                           (DWORD)(uintptr_t)data);
}
static void forget(struct wnd *w)       /* Zeitgeber und Nachrichten */
{
    struct timer **p = &timers, *t;
    struct thr *q = w->thr;
    unsigned i, k;
    while ((t = *p) != 0)
        if (t->h == w->h) {
            *p = t->next;
            GuiFree(t);
        } else
            p = &t->next;
    for (i = k = 0; i < q->qn; i++) {
        struct qmsg *m = &q->q[(q->qr + i) % NQ];
        if (m->m.hwnd != w->h)
            q->q[(q->qr + k++) % NQ] = *m;
    }
    q->qn = k;
}
static void destroy(struct wnd *w)
{
    HWND h = w->h;
    send(h, WM_DESTROY, 0, 0);
    while (w->child)
        destroy(w->child);
    send(h, WM_NCDESTROY, 0, 0);
    if (h_focus == h)
        h_focus = 0;
    if (h_capture == h)
        h_capture = 0;
    if (h_active == h)
        h_active = 0;
    top_shut(w);
    forget(w);
    unlink_wnd(w);
    ww[h] = 0;
    if (!(w->style & WS_CHILD) && w->id)
        GuiDestroyMenu(w->id);
    if (w->sysm)
        GuiDestroyMenu(w->sysm);
    GuiFree(w->text);
    GuiFree(w->extra);
    GuiFree(w->data);
    GuiFree(w);
}
BOOL GuiDestroyWindow(HWND h)
{
    struct wnd *w = W(h), *k, *n, *o, *f;
    if (!w || w == desk || w->dead)
        return 0;
    w->dead = 1;
    /* der Fokus geht zum Elternfenster */
    for (f = W(h_focus); f && f != w && f != desk; f = f->parent)
        ;
    if (f == w) {
        HWND was = h_focus;
        h_focus = 0;
        send(was, WM_KILLFOCUS, 0, 0);
    }
    for (k = desk->child; k; k = n) {   /* Fenster, die ihm gehoeren */
        n = k->next;
        if (k->owner == w && !k->dead) {
            GuiDestroyWindow(k->h);
            n = desk->child;
        }
    }
    if (is_top(w))
        w->style &= ~WS_VISIBLE;
    else if (w->style & WS_VISIBLE) {
        w->style &= ~WS_VISIBLE;
        uncover(w);
    }
    o = w->owner;
    k = w->parent;
    if (mdi_child(w))
        mdi_gone(w);
    destroy(w);
    if (f == w && !h_focus && k != desk && k && ww[k->h] == k)
        set_focus(k);
    (void)o;
    return 1;
}

/* --- Zeigen ---------------------------------------------------------------------------- */

BOOL GuiShowWindow(HWND h, int cmd)
{
    struct wnd *w = W(h);
    int was;
    if (!w)
        return 0;
    was = (w->style & WS_VISIBLE) != 0;
    if (cmd == SW_HIDE) {
        if (!was)
            return 0;
        send(h, WM_SHOWWINDOW, 0, 0);
        if (is_top(w)) {
            w->style &= ~WS_VISIBLE;
            top_shut(w);
        } else {
            w->style &= ~WS_VISIBLE;
            uncover(w);
        }
        return 1;
    }
    if (is_top(w)) {
        if (cmd == SW_SHOWMAXIMIZED)
            w->style |= WS_MAXIMIZE;
        if (cmd == SW_SHOWMINIMIZED || cmd == SW_MINIMIZE || cmd == 7)
            w->style |= WS_MINIMIZE;
        w->style |= WS_VISIBLE;
        if (!was)
            send(h, WM_SHOWWINDOW, 1, 0);
        if (!w->wid)
            top_open(w);
        else if (cmd != SW_SHOW)
            dsp_state(w->wid, w->style & WS_MINIMIZE && cmd != SW_RESTORE && cmd != SW_SHOWNORMAL
                              ? DS_SYMBOL : cmd == SW_SHOWMAXIMIZED ? DS_BIG : DS_NORMAL);
        return was;
    }
    if (mdi_child(w) && (cmd == SW_SHOWMAXIMIZED || cmd == SW_SHOWMINIMIZED || cmd == SW_MINIMIZE ||
                         cmd == SW_RESTORE || (cmd == SW_SHOWNORMAL && was))) {
        w->style |= WS_VISIBLE;
        mdi_sys(w, cmd == SW_SHOWMAXIMIZED ? SC_MAXIMIZE
                 : cmd == SW_RESTORE || cmd == SW_SHOWNORMAL ? SC_RESTORE : SC_MINIMIZE);
        return was;
    }
    if (was)
        return 1;
    w->style |= WS_VISIBLE;
    send(h, WM_SHOWWINDOW, 1, 0);
    if (shown(w))
        inval_all(w);
    return 0;
}
BOOL GuiOpenIcon(HWND h) { GuiShowWindow(h, SW_RESTORE); return 1; }

/* --- Fokus ----------------------------------------------------------------------------- */

void set_focus(struct wnd *w)
{
    HWND was = h_focus, h = w ? w->h : 0;
    struct wnd *t;
    if (was == h)
        return;
    if (was)
        send(was, WM_KILLFOCUS, h, 0);
    if (h_focus != was && was)          /* jemand war schneller */
        return;
    h_focus = h;
    if (w && (t = top_of(w)) != 0)
        t->focus = h;
    if (h)
        send(h, WM_SETFOCUS, was, 0);
}
HWND GuiSetFocus(HWND h)
{
    HWND was = h_focus;
    struct wnd *w = W(h), *k;
    if (w && (w->style & WS_DISABLED))
        return 0;
    /* ein Fenster im Fenster wird dadurch das vordere */
    for (k = w; k && k != desk; k = k->parent)
        if (mdi_child(k) && k->parent->mdi_active != k->h)
            mdi_activate(k->parent, k);
    w = W(h);
    if (w && top_of(w) && h_active && top_of(w)->h != h_active) {
        top_of(w)->focus = h;           /* bekommt ihn, wenn es nach vorn kommt */
        if (top_of(w)->wid)
            dsp_state(top_of(w)->wid, DS_FRONT);
        else
            set_focus(w);
        return was;
    }
    set_focus(w);
    return was;
}
HWND GuiGetFocus(void) { return h_focus; }
HWND GuiGetActiveWindow(void) { return h_active; }
HWND GuiSetActiveWindow(HWND h)
{
    HWND was = h_active;
    GuiBringWindowToTop(h);
    return was;
}
void activate(struct wnd *w)            /* DE_FOCUS */
{
    mdi_look(W(h_active));
    mdi_look(w);
    HWND was = h_active;
    if (w && was == w->h)
        return;
    if (W(was)) {
        W(was)->active = 0;
        W(was)->focus = h_focus;
        send(was, WM_ACTIVATE, 0, 0);
    }
    h_active = 0;
    if (!w) {
        set_focus(0);
        return;
    }
    h_active = w->h;
    w->active = 1;
    send(w->h, WM_ACTIVATE, 1, 0);
    if (h_active == w->h && (!h_focus || !W(h_focus) || top_of(W(h_focus)) != w))
        set_focus(W(w->focus) ? W(w->focus) : w);
}
BOOL GuiEnableWindow(HWND h, BOOL on)
{
    struct wnd *w = W(h);
    int was;
    if (!w)
        return 0;
    was = (w->style & WS_DISABLED) != 0;
    if (on)
        w->style &= ~WS_DISABLED;
    else
        w->style |= WS_DISABLED;
    if (was == !on)
        return was;
    if (!on && h_focus == h)
        set_focus(0);
    send(h, WM_ENABLE, on != 0, 0);
    return was;
}
HWND GuiSetCapture(HWND h)
{
    HWND was = h_capture;
    h_capture = h;
    return was;
}
void GuiReleaseCapture(void) { h_capture = 0; }
HWND GuiGetCapture(void) { return h_capture; }
int GuiGetNormalRect(HWND h, RECT *r)
{
    struct wnd *w = W(h);
    int st;
    if (!w)
        return 0;
    st = w->mini ? 1 : w->style & WS_MAXIMIZE ? 2 : 0;
    *r = st ? (RECT){ w->rest.x0, w->rest.y0, w->rest.x0 + w->rest.x1, w->rest.y0 + w->rest.y1 }
            : (RECT){ w->x, w->y, w->x + w->w, w->y + w->h_ };
    if (is_top(w)) {                    /* mit Rahmen, wie bei GuiCreateWindow */
        int f = w->style & (WS_CAPTION | WS_THICKFRAME) ? FRW : 0;
        r->right += 2 * f;
        r->bottom += 2 * f + (f ? GuiGetSystemMetrics(SM_CYCAPTION) : 0);
    }
    return st;
}

/* --- Ereignisse des Dienstes ------------------------------------------------------------- */

static struct wnd *hit(struct wnd *w, int *x, int *y)   /* x, y ab der Ecke von w */
{
    struct wnd *k;
    int cx, cy;
    if (w->mini)
        return w;
    cx = *x - w->c.x0;
    cy = *y - w->c.y0;
    if (cx < 0 || cy < 0 || cx >= w->c.x1 - w->c.x0 || cy >= w->c.y1 - w->c.y0)
        return w;
    for (k = w->child; k; k = k->next) {
        if (!(k->style & WS_VISIBLE) || cx < k->x || cy < k->y || cx >= k->x + k->w ||
            cy >= k->y + k->h_)
            continue;
        if (k->style & WS_DISABLED)     /* nur eins darunter darf noch antworten */
            continue;
        if (!s_icmp(k->cls->name, "STATIC") ||
            (!s_icmp(k->cls->name, "BUTTON") && (k->style & 15) == BS_GROUPBOX))
            continue;
        *x = cx - k->x;
        *y = cy - k->y;
        return hit(k, x, y);
    }
    return w;
}
HWND GuiWindowFromPoint(POINT p)
{
    struct wnd *w;
    POINT o;
    for (w = desk->child; w; w = w->next) {
        int x, y;
        if (!(w->style & WS_VISIBLE) || w->mini)
            continue;
        o.x = o.y = 0;
        GuiClientToScreen(w->h, &o);
        x = p.x - o.x + w->c.x0;
        y = p.y - o.y + w->c.y0;
        if (x >= 0 && y >= 0 && x < w->w && y < w->h_)
            return hit(w, &x, &y)->h;
    }
    return 0;
}
static unsigned mk(const struct de *e)
{
    return (e->buttons & 1 ? MK_LBUTTON : 0U) | (e->buttons & 2 ? MK_RBUTTON : 0U) |
           (e->buttons & 4 ? MK_MBUTTON : 0U) | (e->mods & NKM_SHIFT ? MK_SHIFT : 0U) |
           (e->mods & NKM_CTRL ? MK_CONTROL : 0U);
}
static void mouse(struct wnd *t, struct de *e)
{
    static uint32_t last;
    static HWND lh;
    static int lx, ly, lb;
    static const unsigned down[3] = { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN };
    unsigned was = m_buttons, i, any = 0;
    struct wnd *w;
    int x = e->x, y = e->y, ex, ey;
    edge_of(t, &ex, &ey);
    m_x = ex + x;
    m_y = ey + y;
    m_buttons = e->buttons;
    m_keys = e->mods;
    if (W(h_capture)) {
        w = W(h_capture);
        if (top_of(w) != t) {
            int tx, ty;
            edge_of(top_of(w), &tx, &ty);
            x = m_x - tx;
            y = m_y - ty;
        }
        origin(w, &ex, &ey);
        x -= ex;
        y -= ey;
    } else
        w = hit(t, &x, &y);
    if (e->w) {                         /* Rad: an das Fenster mit dem Fokus */
        struct wnd *f = W(h_focus) && top_of(W(h_focus)) == t ? W(h_focus) : w;
        post(w == t ? f : w, WM_MOUSEWHEEL, (WORD)((int16_t)e->w * 120), MAKELONG(m_x, m_y), 0);
    }
    for (i = 0; i < 3; i++) {
        unsigned b = 1U << i, m;
        int in;
        if (!((was ^ m_buttons) & b))
            continue;
        any = 1;
        m = down[i] + !(m_buttons & b);
        in = h_capture || (x >= w->c.x0 && y >= w->c.y0 && x < w->c.x1 && y < w->c.y1 && !w->mini);
        if (m_buttons & b) {
            struct wnd *k;
            uint32_t now = ms_now();
            if (W(drop_open) && !w->popup) {
                for (k = w; k && k->h != drop_open; k = k->parent)
                    ;
                if (!k)
                    send(drop_open, CB_SHOWDROPDOWN, 0, 0);
                if (!W(w->h))
                    return;
            }
            for (k = w; k && k != desk; k = k->parent)  /* Klick holt nach vorn */
                if (mdi_child(k) && k->parent->mdi_active != k->h) {
                    mdi_activate(k->parent, k);
                    break;
                }
            if (!W(w->h))
                return;
            if (lh == w->h && lb == (int)b && now - last < dsp_click && x - lx < 4 && lx - x < 4 &&
                y - ly < 4 && ly - y < 4) {
                if (!in || w->cls->style & CS_DBLCLKS)
                    m = down[i] + 2;
                lh = 0;
            } else {
                lh = w->h;
                lb = (int)b;
                last = now;
                lx = x;
                ly = y;
            }
        }
        if (!in) {
            if (nc_mouse(w, x, y, m))
                continue;
            continue;
        }
        post(w, m, mk(e), MAKELONG(x - w->c.x0, y - w->c.y0), 0);
    }
    if (!any)
        post(w, WM_MOUSEMOVE, mk(e), MAKELONG(x - w->c.x0, y - w->c.y0), 0);
}

static unsigned vk_of(const struct de *e, int code)
{
    static const uint8_t t[] = {
        [0x01] = VK_ESCAPE, [0x0E] = VK_BACK, [0x0F] = VK_TAB, [0x1C] = VK_RETURN,
        [0x1D] = VK_CONTROL, [0x2A] = VK_SHIFT, [0x36] = VK_SHIFT, [0x37] = VK_MULTIPLY,
        [0x38] = VK_MENU, [0x39] = VK_SPACE, [0x3A] = VK_CAPITAL, [0x4A] = VK_SUBTRACT,
        [0x4E] = VK_ADD, [0x57] = VK_F11, [0x58] = VK_F12,
    };
    static const uint8_t pad[] = { VK_HOME, VK_UP, VK_PRIOR, VK_SUBTRACT, VK_LEFT, 0x0C, VK_RIGHT,
                                   VK_ADD, VK_END, VK_DOWN, VK_NEXT, VK_INSERT, VK_DELETE };
    static const char row[] = "QWERTZUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0YXCVBNM";
    if (code >= 0x47 && code <= 0x53 && code != 0x4A && code != 0x4E)
        return e->w > 32 && e->w < 0x100 ? 0x60U + (unsigned)(e->w - '0') : pad[code - 0x47];
    if (code >= 0x3B && code <= 0x44)
        return VK_F1 + (unsigned)code - 0x3B;
    if (code >= 2 && code <= 11)
        return code == 11 ? '0' : '1' + (unsigned)code - 2;
    if (code >= 0x10 && code < 0x10 + (int)sizeof row - 1) {
        unsigned c = (uint8_t)row[code - 0x10];
        /* die Belegung entscheidet: Y und Z liegen nicht ueberall gleich */
        if (e->w > ' ' && e->w < 0x80 && upc(e->w) >= 'A' && upc(e->w) <= 'Z')
            c = (unsigned)upc(e->w);
        if (c)
            return c;
    }
    return code < (int)sizeof t && t[code] ? t[code] : 0xC0U + (unsigned)code % 0x30;
}
static void key(struct wnd *t, struct de *e)
{
    int code = e->h & 0x7F, up = e->h & 0x100, sys;
    struct wnd *w = W(h_focus) && top_of(W(h_focus)) == t ? W(h_focus) : t;
    DWORD lp = 1 | (DWORD)code << 16 | (up ? 0xC0000000UL : 0);
    unsigned vk = vk_of(e, code);
    m_keys = e->mods;
    if (e->w == NKK_ALT) {
        post(w, WM_SYSCOMMAND, SC_KEYMENU, 0, 0);
        return;
    }
    sys = (e->mods & (NKM_ALT | NKM_CTRL)) == NKM_ALT || vk == VK_F10;
    if (sys)
        lp |= 0x20000000UL;
    if (up)
        post(w, sys ? WM_SYSKEYUP : WM_KEYUP, vk, lp, 0);
    else {
        int ch = e->w && e->w < 0x100 ? CHAR_IN(e->w) : 0;
        if (!ch && sys && vk > 32 && vk < 0x60)
            ch = (int)vk;
        if (!ch && e->mods & NKM_CTRL && vk >= 'A' && vk <= 'Z')
            ch = (int)vk - 64;
        if (vk == VK_DELETE)
            ch = 0;
        post(w, sys ? WM_SYSKEYDOWN : WM_KEYDOWN, vk, lp, ch);
    }
}
static void event(struct de *e)
{
    struct wnd *w;
    int same;
    if (e->type == DE_SCREEN) {
        scr_w = e->w;
        scr_h = e->h;
        return;
    }
    if (pop_wid) {                      /* menu.c liest mit */
        menu_event(e);
        if (e->win == pop_wid)
            return;
        if (e->type == DE_MOUSE || e->type == DE_KEY)
            return;
    }
    w = by_wid(e->win);
    if (!w)
        return;
    switch (e->type) {
    case DE_EXPOSE:
        expose(w, (struct rc){ e->x, e->y, e->x + e->w, e->y + e->h });
        break;
    case DE_SIZE:                       /* kommt vor DE_PLACE */
        if (!(w->style & (WS_MINIMIZE | WS_MAXIMIZE)))
            w->rest = (struct rc){ w->x, w->y, w->w, w->h_ };
        w->sized = 1;
        same = w->w == e->w && w->h_ == e->h;   /* selbst bestellt (dsp_place) */
        w->w = e->w;
        w->h_ = e->h;
        frame_calc(w);
        dsp_sized(w->wid);
        w->nc = 1;
        if (!same)
            send(w->h, WM_SIZE, size_wp(w), size_lp(w));
        if (W(w->h) == w && w->cls->style & (CS_HREDRAW | CS_VREDRAW))
            inval(w, 0, 1);
        break;
    case DE_PLACE: {
        unsigned was = size_wp(w);
        if (w->popup && w->owner) {
            edge_of(w->owner, &w->x, &w->y);
            w->x += e->x;
            w->y += e->y;
            break;
        }
        if (e->w != DS_NORMAL && !w->sized && !(w->style & (WS_MINIMIZE | WS_MAXIMIZE)))
            w->rest = (struct rc){ w->x, w->y, w->w, w->h_ };
        w->sized = 0;
        w->x = e->x;
        w->y = e->y;
        w->style &= ~(WS_MINIMIZE | WS_MAXIMIZE);
        w->style |= e->w == DS_SYMBOL ? WS_MINIMIZE : e->w == DS_BIG ? WS_MAXIMIZE : 0;
        send(w->h, WM_MOVE, 0, MAKELONG(w->x, w->y));
        if (W(w->h) == w && size_wp(w) != was)
            send(w->h, WM_SIZE, size_wp(w), size_lp(w));
        break;
    }
    case DE_MOUSE:
        mouse(w, e);
        break;
    case DE_KEY:
        key(w, e);
        break;
    case DE_FOCUS:
        if (e->w)
            activate(w);
        else if (h_active == w->h)
            activate(0);
        break;
    case DE_CLOSE:
        post(w, WM_SYSCOMMAND, SC_CLOSE, 0, 0);
        break;
    case DE_LOOK:
        for (w = desk->child; w; w = w->next)
            inval_all(w);
        break;
    default:
        break;
    }
}

/* --- Verbindung ------------------------------------------------------------------------- */

BOOL GuiInit(const char *name)
{
    struct de e;
    (void)name;
    me = &first;
    first.ev = -1;
    desk->style = WS_VISIBLE;
    desk->thr = me;
    dsp_start();
    if (dsp_event(&e, 2000))            /* DE_SCREEN kommt zuerst */
        event(&e);
    desk->w = scr_w;
    desk->h_ = scr_h;
    desk->c = (struct rc){ 0, 0, scr_w, scr_h };
    first.ev = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    ww[NWND - 1] = desk;
    desk->h = NWND - 1;
    ctl_init();
    return 1;
}
void GuiTerm(void)
{
    while (desk->child)
        GuiDestroyWindow(desk->child->h);
    dsp_flush();
}
DWORD GuiProc(GUIPROC f) { return (DWORD)(uintptr_t)f; }
WORD GuiInstance(void) { return 1; }
void GuiFlush(void) { dsp_flush(); }

/* --- Angaben ---------------------------------------------------------------------------- */

void GuiGetClientRect(HWND h, RECT *r)
{
    struct wnd *w = W(h);
    *r = (RECT){ 0, 0, 0, 0 };
    if (w) {
        r->right = w->c.x1 - w->c.x0;
        r->bottom = w->c.y1 - w->c.y0;
    }
}
static void client_at(struct wnd *w, int *x, int *y)    /* Inhalt auf dem Bildschirm */
{
    int ex, ey;
    if (w == desk) {
        *x = *y = 0;
        return;
    }
    edge_of(top_of(w), &ex, &ey);
    origin(w, x, y);
    *x += ex + w->c.x0;
    *y += ey + w->c.y0;
}
void GuiGetWindowRect(HWND h, RECT *r)
{
    struct wnd *w = W(h);
    int x, y;
    *r = (RECT){ 0, 0, 0, 0 };
    if (!w)
        return;
    if (is_top(w)) {
        edge_of(w, &x, &y);
        *r = (RECT){ w->x, w->y, x + w->w + (x - w->x), y + w->h_ + (x - w->x) };
        return;
    }
    client_at(w, &x, &y);
    x -= w->c.x0;
    y -= w->c.y0;
    *r = (RECT){ x, y, x + w->w, y + w->h_ };
}
void GuiScreenToClient(HWND h, POINT *p)
{
    struct wnd *w = W(h);
    int x, y;
    if (!w)
        return;
    client_at(w, &x, &y);
    p->x -= x;
    p->y -= y;
}
void GuiClientToScreen(HWND h, POINT *p)
{
    struct wnd *w = W(h);
    int x, y;
    if (!w)
        return;
    client_at(w, &x, &y);
    p->x += x;
    p->y += y;
}
void GuiGetCursorPos(POINT *p) { *p = (POINT){ m_x, m_y }; }
int GuiGetKeyState(int vk)
{
    int on = vk == VK_SHIFT ? m_keys & NKM_SHIFT : vk == VK_CONTROL ? m_keys & NKM_CTRL
             : vk == VK_MENU ? m_keys & NKM_ALT : vk == 1 ? m_buttons & 1
             : vk == 2 ? m_buttons & 2 : 0;
    return on ? -32768 : 0;
}
void GuiSetWindowText(HWND h, const char *s) { send(h, WM_SETTEXT, 0, (DWORD)(uintptr_t)s); }
int GuiGetWindowText(HWND h, char *buf, int n)
{
    if (n > 0)
        *buf = 0;
    return (int)send(h, WM_GETTEXT, (WORD)n, (DWORD)(uintptr_t)buf);
}
int GuiGetWindowTextLength(HWND h) { return (int)send(h, WM_GETTEXTLENGTH, 0, 0); }
BOOL GuiIsWindow(HWND h) { return W(h) != 0; }
BOOL GuiIsWindowVisible(HWND h) { return W(h) && shown(W(h)); }
BOOL GuiIsWindowEnabled(HWND h) { return W(h) && !(W(h)->style & WS_DISABLED); }
BOOL GuiIsIconic(HWND h) { return W(h) && W(h)->style & WS_MINIMIZE ? 1 : 0; }
BOOL GuiIsZoomed(HWND h) { return W(h) && W(h)->style & WS_MAXIMIZE ? 1 : 0; }
HWND GuiGetParent(HWND h)
{
    struct wnd *w = W(h);
    return !w ? 0 : is_top(w) ? (w->owner ? w->owner->h : 0) : w->parent->h;
}
HWND GuiGetDesktopWindow(void) { return desk->h; }
HWND GuiGetDlgItem(HWND h, int id)
{
    struct wnd *w = W(h), *k;
    for (k = w ? w->child : 0; k; k = k->next)
        if ((int)k->id == id)
            return k->h;
    return 0;
}
HWND GuiGetWindow(HWND h, WORD cmd)
{
    struct wnd *w = W(h), *k;
    if (!w)
        return 0;
    if (cmd == GW_CHILD)
        return w->child ? w->child->h : 0;
    if (cmd == GW_OWNER)
        return w->owner ? w->owner->h : 0;
    if (cmd == GW_HWNDNEXT)
        return w->next ? w->next->h : 0;
    k = w->parent ? w->parent->child : w;
    if (cmd == GW_HWNDFIRST)
        return k->h;
    if (cmd == GW_HWNDLAST) {
        while (k->next)
            k = k->next;
        return k->h;
    }
    if (k == w)
        return 0;
    while (k->next != w)
        k = k->next;
    return k->h;
}
long GuiGetWindowLong(HWND h, int i)
{
    struct wnd *w = W(h);
    if (!w)
        return 0;
    switch (i) {
    case GWL_STYLE:     return (long)w->style;
    case GWL_EXSTYLE:   return (long)w->ex;
    case GWL_WNDPROC:   return (long)(uintptr_t)w->proc;
    case GWW_HWNDPARENT: return (long)GuiGetParent(h);
    case GWW_ID:        return (long)w->id;
    }
    if (w->dlg && i == DWL_MSGRESULT)
        return w->dlg->result;
    return i >= 0 && w->extra && i + 4 <= (int)w->cls->cbwnd ? w->extra[i / 4] : 0;
}
long GuiSetWindowLong(HWND h, int i, long v)
{
    struct wnd *w = W(h);
    long was = GuiGetWindowLong(h, i);
    if (!w)
        return 0;
    if (i == GWL_STYLE) {
        w->style = (DWORD)v;
        frame_calc(w);
    } else if (i == GWL_EXSTYLE)
        w->ex = (DWORD)v;
    else if (i == GWL_WNDPROC)
        w->proc = (GUIPROC)GUI_PTR(v);
    else if (i == GWW_ID)
        w->id = (unsigned)v;
    else if (w->dlg && i == DWL_MSGRESULT)
        w->dlg->result = v;
    else if (i >= 0 && w->extra && i + 4 <= (int)w->cls->cbwnd)
        w->extra[i / 4] = v;
    return was;
}
WORD GuiGetWindowWord(HWND h, int i) { return (WORD)GuiGetWindowLong(h, i); }
WORD GuiSetWindowWord(HWND h, int i, WORD v) { return (WORD)GuiSetWindowLong(h, i, (long)v); }
int GuiGetClassName(HWND h, char *buf, int n)
{
    s_cpy(buf, W(h) ? W(h)->cls->name : "", n);
    return s_len(buf);
}
long GuiCallWindowProc(DWORD proc, HWND h, WORD m, WORD wp, DWORD lp)
{
    return ((GUIPROC)GUI_PTR(proc))(h, m, wp, lp);
}
int GuiGetSystemMetrics(int i)
{
    switch (i) {
    case SM_CXSCREEN:   return scr_w;
    case SM_CYSCREEN:   return scr_h;
    case SM_CXVSCROLL:
    case SM_CYHSCROLL:  return SBW;
    case SM_CYCAPTION:  return 20;      /* wie der Dienst */
    case SM_CXBORDER:
    case SM_CYBORDER:   return 1;
    case SM_CXICON:
    case SM_CYICON:     return 32;
    case SM_CYMENU:     return BARH;
    case SM_CXFRAME:
    case SM_CYFRAME:    return FRW;
    case SM_CXICONSPACING:
    case 39:            return 75;
    case 36: case 37:   return 4;       /* Doppelklick */
    default:            return 0;
    }
}
WORD GuiGetDoubleClickTime(void) { return dsp_click; }

/* --- Rollbalken: Werte --------------------------------------------------------------------- */

static void sb_show(struct wnd *w, int bar, int on)
{
    DWORD bit = bar == SB_HORZ ? WS_HSCROLL : WS_VSCROLL;
    int is = (w->style & bit) != 0;
    if (is == on)
        return;
    w->style = on ? w->style | bit : w->style & ~bit;
    w->sb[bar].on = on;
    frame_calc(w);
    inval_all(w);
    send(w->h, WM_SIZE, size_wp(w), size_lp(w));
}
static void sb_redraw(struct wnd *w, int bar)
{
    if (bar == SB_CTL)
        inval(w, 0, 0);
    else if (shown(w))
        w->nc = 1;
}
static struct sb *sb_of(struct wnd *w, int bar)
{
    return bar == SB_CTL ? w->data : &w->sb[bar];
}
void GuiSetScrollRange(HWND h, int bar, int lo, int hi, BOOL redraw)
{
    struct wnd *w = W(h);
    struct sb *s = w ? sb_of(w, bar) : 0;
    if (!s)
        return;
    (void)redraw;
    if (s->lo == lo && s->hi == hi && (bar == SB_CTL || s->on == (hi > lo)))
        return;
    s->lo = lo;
    s->hi = hi;
    if (s->pos < lo) s->pos = lo;
    if (s->pos > hi) s->pos = hi;
    if (bar != SB_CTL)
        sb_show(w, bar, hi > lo);
    if (W(h))
        sb_redraw(w, bar);
}
int GuiSetScrollPos(HWND h, int bar, int pos, BOOL redraw)
{
    struct wnd *w = W(h);
    struct sb *s = w ? sb_of(w, bar) : 0;
    int was;
    if (!s)
        return 0;
    (void)redraw;
    was = s->pos;
    s->pos = pos < s->lo ? s->lo : pos > s->hi ? s->hi : pos;
    if (s->pos != was)
        sb_redraw(w, bar);
    return was;
}
int GuiGetScrollPos(HWND h, int bar)
{
    struct wnd *w = W(h);
    struct sb *s = w ? sb_of(w, bar) : 0;
    return s ? s->pos : 0;
}

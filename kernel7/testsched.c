/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Pruefungen fuer Threads und Scheduler (TEST=SCHED) */
#include "sched.h"

static unsigned fails;

static void result(const char *name, int ok, const char *fmt, ...)
    __printf(3, 4);
static void result(const char *name, int ok, const char *fmt, ...)
{
    char b[80];
    va_list ap;
    va_start(ap, fmt);
    kvsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (!ok)
        fails++;
    kprintf("  %-7s%-22s%s\n", ok ? "ok" : "FEHLER", name, b);
}

static struct thread *start(void (*fn)(void *), void *arg, int prio,
                            const char *name)
{
    struct thread *t = thread_create(fn, arg, prio, name);
    if (!t)
        panic("Test: kein Speicher für Thread \"%s\"", name);
    return t;
}

static void join(struct thread *t)
{
    wait_one(&t->done, WAIT_FOREVER);
    thread_put(t);
}

static uint32_t us(uint64_t schritte)
{
    return (uint32_t)(schritte * 1000000UL / HAL_CLOCK_HZ);
}

static uint32_t seed = 1;
static uint32_t rnd(uint32_t n)         /* 0 .. n-1 */
{
    uint32_t f = hal_irq_save(), r;
    seed = seed * 1103515245UL + 12345;
    r = seed >> 16;
    hal_irq_restore(f);
    return r % n;
}

/* --- kleine Objekte ----------------------------------------------------- */

static void t_kmem(void)
{
    static uint8_t *p[200];
    static uint16_t len[200];
    uint32_t frei = pmem_free_pages(), slabs = kmem_pages(), i, j, bad = 0;
    unsigned top = 0;

    for (i = 0; i < 4000; i++) {
        unsigned k = rnd(200);
        if (p[k]) {
            for (j = 0; j < len[k]; j++)
                bad += p[k][j] != (uint8_t)(k + j);
            kfree(p[k]);
            p[k] = 0;
        } else {
            len[k] = (uint16_t)(1 + rnd(rnd(4) ? 120 : 2032));
            p[k] = kmalloc(len[k]);
            for (j = 0; p[k] && j < len[k]; j++)
                p[k][j] = (uint8_t)(k + j);
        }
        if (kmem_pages() - slabs > top)
            top = kmem_pages() - slabs;
    }
    for (i = 0; i < 200; i++) {
        kfree(p[i]);
        p[i] = 0;
    }
    /* je Groesse darf eine leere Seite bleiben */
    result("Kleine Objekte", !bad && frei - pmem_free_pages() <= 8,
           "%u falsche Byte, höchstens %u Seiten, %u behalten", (unsigned)bad,
           top, (unsigned)(frei - pmem_free_pages()));
}

/* --- Vorrang ------------------------------------------------------------ */

static char order[16];
static unsigned norder;
static void note(void *arg)
{
    uint32_t f = hal_irq_save();
    if (norder < sizeof order - 1)
        order[norder++] = *(const char *)arg;
    order[norder] = 0;
    hal_irq_restore(f);
}

static void t_prio(void)
{
    struct thread *t[4];
    unsigned i;

    norder = 0;
    preempt_disable();                  /* erst anlegen, dann los */
    t[0] = start(note, "n", PRIO_LOW, "n");
    t[1] = start(note, "a", PRIO_HIGH, "a");
    t[2] = start(note, "R", PRIO_RT, "R");
    t[3] = start(note, "b", PRIO_HIGH, "b");
    preempt_enable();                   /* hoehere laufen sofort */
    note("+");
    for (i = 0; i < 4; i++)
        join(t[i]);
    result("Vorrang", !memcmp(order, "Rab+n", 6), "Reihenfolge %s", order);
}

/* --- Zeitscheiben ------------------------------------------------------- */

static volatile uint8_t stop;
static void burn(void *arg)
{
    volatile uint32_t *z = arg;
    while (!stop)
        ++*z;
}

static void t_slice(void)
{
    static volatile uint32_t z[4];
    struct thread *t[4];
    uint32_t lo = ~0UL, hi = 0, i, sw;

    stop = 0;
    preempt_disable();
    for (i = 0; i < 4; i++) {
        z[i] = 0;
        t[i] = start(burn, (void *)&z[i], i < 3 ? PRIO_NORMAL - 1
                                                : PRIO_NORMAL - 2, "rechnet");
    }
    preempt_enable();
    sw = sched_switches;
    thread_sleep(1200);                 /* 20 Runden zu 3 x 20 ms */
    sw = sched_switches - sw;
    i = z[3];                           /* der niedrige kam nie dran */
    stop = 1;
    for (unsigned k = 0; k < 4; k++) {
        join(t[k]);
        if (k < 3) {
            lo = z[k] < lo ? z[k] : lo;
            hi = z[k] > hi ? z[k] : hi;
        }
    }
    hi = hi ? (uint32_t)((uint64_t)lo * 100 / hi) : 0;
    result("Zeitscheiben", hi >= 80 && !i && sw < 100,
           "3 rechnen: %u %% gleich, %u Wechsel in 1,2 s",
           (unsigned)hi, (unsigned)sw);
}

/* --- Uhr und Schlafen --------------------------------------------------- */

static void t_clock(void)
{
    unsigned s = hal_rtc_second(), n;
    uint64_t t;
    int32_t ab;

    while (hal_rtc_second() == s)
        ;
    t = hal_clock();
    for (n = 0; n < 5; n++) {           /* viele Neustarts des Zaehlers */
        s = hal_rtc_second();
        while (hal_rtc_second() == s)
            thread_sleep(1);
    }
    ab = (int32_t)us(hal_clock() - t) - 5000000;
    result("Uhr", ab > -20000 && ab < 20000,
           "gegen die CMOS-Uhr %d us in 5 s", (int)ab);
}

static void t_sleep(void)
{
    static const uint16_t ms[] = { 1, 5, 20, 70, 250 };
    uint32_t spaet = 0, frueh = 0, i;

    for (i = 0; i < 5; i++) {
        uint64_t t = hal_clock();
        uint32_t d;
        thread_sleep(ms[i]);
        d = us(hal_clock() - t);
        if (d < ms[i] * 1000UL)
            frueh++;
        else if (d - ms[i] * 1000UL > spaet)
            spaet = d - ms[i] * 1000UL;
    }
    result("Schlafen", !frueh && spaet < 20000,
           "1 bis 250 ms, höchstens %u us zu spät", (unsigned)spaet);
}

/* --- Verdraengung im Kernel --------------------------------------------- */

static void kernel_load(void *arg)      /* verbringt alles im Kernel */
{
    (void)arg;
    while (!stop) {
        void *a = kmalloc(100);
        uint32_t p = page_alloc();
        kfree(a);
        if (p != NOPAGE) {
            memset(hal_p2v(p), 0, PAGE_SIZE);
            page_free(p);
        }
    }
}

static uint32_t late_max, late_sum;
static void waker(void *arg)
{
    unsigned i;
    (void)arg;
    late_max = late_sum = 0;
    for (i = 0; i < 100; i++) {
        uint64_t t = hal_clock() + hal_ms(5);
        uint32_t d;
        thread_sleep(5);
        d = us(hal_clock() - t);
        late_sum += d;
        if (d > late_max)
            late_max = d;
    }
}

static void t_latency(void)
{
    struct thread *l, *w;
    stop = 0;
    l = start(kernel_load, 0, PRIO_LOW, "Last");
    w = start(waker, 0, PRIO_RT + 4, "Wecker");
    join(w);
    stop = 1;
    join(l);
    result("Verdrängung im Kernel", late_max < 20000,
           "geweckt nach %u us, längstens %u us", (unsigned)(late_sum / 100),
           (unsigned)late_max);
}

/* --- Mutex: Vererbung, Tiefe, verwaist ---------------------------------- */

static struct mutex mx;
static struct waitobj ev[3];

static void holder(void *arg)
{
    volatile uint32_t i;
    (void)arg;
    mutex_lock(&mx);
    mutex_lock(&mx);
    event_set(&ev[0]);
    for (i = 0; i < 100000; i++)
        ;
    mutex_unlock(&mx);
    note("n");
    mutex_unlock(&mx);
    note("-");
}
static void middle(void *arg)
{
    uint64_t end = hal_clock() + hal_ms(300);
    (void)arg;
    while (hal_clock() < end)
        ;
    note("m");
}
static void wants(void *arg)
{
    (void)arg;
    mutex_lock(&mx);
    note("h");
    mutex_unlock(&mx);
}

static void t_inherit(void)
{
    struct thread *t[3];
    unsigned i;

    norder = 0;
    mutex_init(&mx);
    event_init(&ev[0], WO_AUTO, 0);
    t[0] = start(holder, 0, 2, "niedrig");
    wait_one(&ev[0], WAIT_FOREVER);
    preempt_disable();
    t[1] = start(middle, 0, 5, "mittel");
    t[2] = start(wants, 0, 6, "hoch");
    preempt_enable();
    for (i = 0; i < 3; i++)
        join(t[i]);
    /* ohne Vererbung kaeme m vor n und h */
    result("Prioritätsvererbung", !memcmp(order, "nhm-", 5),
           "Reihenfolge %s", order);
}

static void orphan(void *arg) { (void)arg; mutex_lock(&mx); }

static void later(void *arg)
{
    (void)arg;
    thread_sleep(20);
    event_set(&ev[1]);
    thread_sleep(20);
    event_set(&ev[0]);
}

static void t_wait(void)
{
    struct waitobj *all[3] = { &ev[0], &ev[1], &mx.o };
    struct thread *t;
    int a, b, c, d, e, g;

    mutex_init(&mx);
    event_init(&ev[0], WO_AUTO, 0);
    event_init(&ev[1], WO_MANUAL, 0);
    a = wait_many(all, 2, 0, 30);       /* nichts gesetzt: Frist */
    b = wait_many(all, 2, 1, 0);
    join(start(orphan, 0, PRIO_HIGH, "verwaist"));
    t = start(later, 0, PRIO_NORMAL, "spaeter");
    c = wait_many(all, 2, 0, 1000);     /* ev[1] kommt zuerst */
    d = wait_many(all, 3, 1, 1000);     /* dann alle, Mutex verwaist */
    e = ev[0].count;                    /* AUTO ist wieder aus */
    g = mx.owner == current;
    if (g)
        mutex_unlock(&mx);
    join(t);
    result("Eines oder alle", a == WAIT_TIMEOUT && b == WAIT_TIMEOUT &&
           c == 1 && d == WAIT_ABANDONED && !e && g,
           "%d %d %d %d %d %d", a, b, c, d, e, g);
}

/* --- Echtzeit mit Bremse ------------------------------------------------ */

static void t_brake(void)
{
    static volatile uint32_t rt, no;
    struct thread *a, *b;
    uint32_t p;

    stop = 0;
    rt = no = 0;
    thread_set_prio(current, PRIO_RT + 10);     /* zuerst: gebremst zaehlt */
    a = start(burn, (void *)&rt, PRIO_RT + 8, "haengt");
    b = start(burn, (void *)&no, PRIO_NORMAL + 1, "normal");         /* a wie 8, b geht dann vor */
    thread_sleep(1500);
    stop = 1;
    thread_set_prio(current, PRIO_NORMAL);
    join(a);
    join(b);
    p = (uint32_t)((uint64_t)no * 100 / ((uint64_t)rt + no + 1));
    result("Bremse für Echtzeit", p >= 12 && p <= 28,
           "hängender Thread, den anderen bleiben %u %%", (unsigned)p);
}

/* --- viele Threads, Speicher kommt zurueck ------------------------------ */

static void sleeper(void *arg) { wait_one(arg, WAIT_FOREVER); }

static void t_many(void)
{
    static struct thread *t[600];
    uint32_t frei = pmem_free_pages(), tab = hal_kstack_tables();
    uint32_t slab = kmem_pages(), used, n, i;
    uint64_t c;

    event_init(&ev[0], WO_MANUAL, 0);
    c = hal_clock();
    for (n = 0; n < 600; n++)
        if (!(t[n] = thread_create(sleeper, &ev[0], PRIO_HIGH, "viele")))
            break;
    c = hal_clock() - c;
    used = frei - pmem_free_pages();
    event_set(&ev[0]);
    for (i = 0; i < n; i++)
        join(t[i]);
    i = frei - pmem_free_pages() - (hal_kstack_tables() - tab);
    result("Viele Threads", n > 50 && i <= 1 && kmem_pages() - slab <= 1,
           "%u, je %u Byte und %u us; %u Seiten behalten", (unsigned)n,
           (unsigned)(used * 4096 / n), (unsigned)(us(c) / n), (unsigned)i);
}

/* --- Dauerlauf: alles durcheinander ------------------------------------- */

#define STRESS 12
static struct mutex sm[3];
static struct waitobj ssem;
static uint32_t guarded[3][2], rounds, broken, stack_min;

static void paint(void)                 /* Stapel unter uns markieren */
{
    volatile uint32_t *p = current->stack;
    uint32_t hier = (uint32_t)__builtin_frame_address(0) - 128;
    while ((uint32_t)p < hier)
        *p++ = 0x5A5A5A5AUL;
}

static void stress(void *arg)
{
    uint32_t end_s = (uint32_t)arg, n = 0, *p;
    uint64_t end = hal_clock() + hal_ms(end_s);
    uint32_t f;

    f = hal_irq_save();                 /* kein Interrupt auf dem Stapel */
    paint();
    hal_irq_restore(f);
    while (hal_clock() < end) {
        unsigned a = rnd(3), b = rnd(3), i;
        struct waitobj *two[2] = { &sm[a].o, &sm[b].o };
        switch (rnd(6)) {
        case 0:
            thread_sleep(1 + rnd(4));
            break;
        case 1:
            if (wait_one(&ssem, rnd(3)) == 0)
                sem_post(&ssem, 1);
            break;
        case 2:                         /* zwei zugleich oder keiner */
            if (a != b && !(wait_many(two, 2, 1, rnd(8)))) {
                guarded[a][0]++; guarded[b][0]++;
                thread_yield();
                guarded[a][1]++; guarded[b][1]++;
                mutex_unlock(&sm[b]);
                mutex_unlock(&sm[a]);
            }
            break;
        case 3:
            thread_set_prio(current, 2 + (int)rnd(20));
            break;
        case 4: {
            void *m = kmalloc(1 + rnd(500));
            kfree(m);
            break;
        }
        default:
            mutex_lock(&sm[a]);
            if (guarded[a][0] != guarded[a][1])
                broken++;
            guarded[a][0]++;
            for (i = rnd(300); i; i--)
                __asm__ volatile("");
            guarded[a][1]++;
            mutex_unlock(&sm[a]);
        }
        n++;
    }
    for (p = current->stack; *p == 0x5A5A5A5AUL; p++)
        ;
    f = hal_irq_save();
    rounds += n;
    n = (uint32_t)((char *)p - (char *)current->stack);
    if (n < stack_min)
        stack_min = n;
    hal_irq_restore(f);
}

static void t_stress(uint32_t ms)
{
    struct thread *t[STRESS];
    unsigned i, sum = 0;

    rounds = broken = 0;
    stack_min = HAL_KSTACK;
    for (i = 0; i < 3; i++) {
        mutex_init(&sm[i]);
        guarded[i][0] = guarded[i][1] = 0;
    }
    sem_init(&ssem, 2);
    for (i = 0; i < STRESS; i++)
        t[i] = start(stress, (void *)ms, 2 + (int)rnd(20), "Dauerlauf");
    for (i = 0; i < STRESS; i++)
        join(t[i]);
    for (i = 0; i < 3; i++) {
        broken += guarded[i][0] != guarded[i][1];
        sum += sm[i].owner != 0 || !list_empty(&sm[i].o.waiters);
    }
    result("Dauerlauf", !broken && !sum && ssem.count == 2,
           "%u Runden, %u Fehler, Stapel höchstens %u Byte", (unsigned)rounds,
           (unsigned)broken + sum, (unsigned)(HAL_KSTACK - stack_min));
}

/* --- Tempo -------------------------------------------------------------- */

#define PING 5000
static void pong(void *arg)
{
    unsigned i;
    (void)arg;
    for (i = 0; i < PING; i++) {
        wait_one(&ev[0], WAIT_FOREVER);
        event_set(&ev[1]);
    }
}
static void yielder(void *arg)
{
    unsigned i;
    (void)arg;
    for (i = 0; i < PING; i++)
        thread_yield();
}

static void speed(void)
{
    struct thread *t;
    uint32_t y, p, m, i;
    uint64_t c;

    preempt_disable();
    t = start(yielder, 0, PRIO_NORMAL, "yield");
    c = hal_clock();
    preempt_enable();
    yielder(0);
    y = us(hal_clock() - c);
    join(t);

    event_init(&ev[0], WO_AUTO, 0);
    event_init(&ev[1], WO_AUTO, 0);
    t = start(pong, 0, PRIO_NORMAL, "pong");
    c = hal_clock();
    for (i = 0; i < PING; i++) {
        event_set(&ev[0]);
        wait_one(&ev[1], WAIT_FOREVER);
    }
    p = us(hal_clock() - c);
    join(t);

    mutex_init(&mx);
    c = hal_clock();
    for (i = 0; i < PING; i++) {
        mutex_lock(&mx);
        mutex_unlock(&mx);
    }
    m = us(hal_clock() - c);
    kprintf("  Tempo: Wechsel %u ns, Wecken+Warten %u ns, "
            "Mutex frei %u ns\n", (unsigned)(y * 100 / (PING / 5)),
            (unsigned)(p * 100 / (PING / 5)), (unsigned)(m * 1000 / PING));
}

void test_sched(void)
{
    kprintf("\nPrüfung der Threads:\n");
    t_kmem();
    t_prio();
    t_slice();
    t_sleep();
    t_clock();
    t_latency();
    t_inherit();
    t_wait();
    t_brake();
    t_many();
    t_stress(3000);
    speed();
    kprintf("TEST SCHED: %u Fehler, %s\n", fails, fails ? "FEHLER" : "OK");
}

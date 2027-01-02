/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - Prueft Prozesse, Kernelaufrufe und Schutz von Ring 3 aus.
 * Startet sich selbst mit anderen Argumenten als Kind; das erste Zeichen
 * waehlt die Aufgabe (child). Endzeile: "TEST PROC: n Fehler, OK". */
#include "nk.h"

#define SEITE       4096u
#define N(a)        (sizeof(a) / sizeof *(a))

void _start(const char *args, const char *e, uint32_t n);

static int bad, ohne_fpu;
static int wert = 1234;                 /* Datenseite aus dem Abbild */
static const char fest[] = "nur lesen";
static volatile int zahl;

/* GCC ruft die beiden auch ungefragt auf */
void *memset(void *d, int c, uint32_t n)
{
    char *p = d;
    while (n--)
        *p++ = (char)c;
    return d;
}
void *memcpy(void *d, const void *s, uint32_t n)
{
    char *p = d;
    const char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

static int memcmp(const char *a, const char *b, uint32_t n)
{
    while (n && *a == *b)
        a++, b++, n--;
    return n != 0;
}

static uint32_t len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static void out(const char *s) { nk_write(1, s, len(s)); }
static void num(uint32_t v, unsigned base)
{
    char b[12], *p = b + sizeof b;
    *--p = 0;
    do
        *--p = "0123456789abcdef"[v % base];
    while (v /= base);
    out(p);
}

static void check(const char *name, int ok)
{
    out(ok ? "  ok     " : "  FEHLER ");
    out(name);
    out("\n");
    bad += !ok;
}

static uint32_t us(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return (uint32_t)t;
}
static uint32_t frei(void)
{
    struct nk_sysinfo s;
    nk1(NK_SYSINFO, &s);
    return s.free_pages;
}

/* mitgeladen (TEST=PROC) oder von der Platte gestartet */
static const char *selbst = "PTEST";
static uint32_t selbst_len = 5;

static int32_t startf(const char *args, int32_t h0, int32_t h2, uint64_t filter)
{
    struct nk_start s = { selbst, selbst_len, args, len(args), { h0, *args == 'Z' ? -1 : 1, h2 },
                          filter, 0, 0, 0, 0, 0 };
    return nk1(NK_PROC_START, &s);
}
static int32_t start(const char *args) { return startf(args, -1, -1, NK_ALLCALLS); }

/* mit Umgebung, Ausgabe nach h1 */
static const char umg[] = "A=1\0=C:=C:\\DOS\0LEER=";
static const char *env;
static uint32_t env_len;
static int32_t startp(const char *args, int32_t h1, uint32_t flags)
{
    struct nk_start s = { selbst, selbst_len, args, len(args), { -1, h1, -1 },
                          NK_ALLCALLS, umg, sizeof umg, flags, 0, 0 };
    return nk1(NK_PROC_START, &s);
}

static void suchen(void)
{
    int32_t h = start("E");
    if (h == NK_E_NOTFOUND) {
        selbst = "C:\\PTEST.EXE";
        selbst_len = 12;
    } else
        nk1(NK_CLOSE, h);
}

static struct nk_procinfo info;
static int ende(int32_t h, uint32_t ms) /* warten, Ergebnis in info */
{
    int32_t r = nk_wait1(h, ms);
    memset(&info, 0xEE, sizeof info);
    if (nk2(NK_PROC_INFO, h, &info) < 0)
        return -1;
    nk1(NK_CLOSE, h);
    return r;
}
static int lauf(const char *args) { return ende(start(args), 20000); }

/* --- Kinder ------------------------------------------------------------- */

static int32_t con;
static struct nk_coninfo ci;
static int32_t konsole(uint32_t full)
{
    con = nk2(NK_CREATE, NKO_CONSOLE, 0);
    ci.flags = full;
    return nk3(NK_CON_SET, con, &ci, NKC_SET_FULL);
}

static void __attribute__((noinline)) tief(uint32_t n)
{
    volatile char a[1000];
    a[0] = (char)n;
    if (n != ~0u)
        tief(n + 1);
    a[1] = a[0];
}

static void absturz(char k)
{
    volatile uint32_t null = 0;
    switch (k) {
    case 'a': (void)*(volatile uint32_t *)0x80102000; break;
    case 'b': *(volatile uint32_t *)0x80102000 = 0; break;
    case 'c': (void)*(volatile uint32_t *)null; break;
    case 'd': __asm__ volatile("cli"); break;
    case 'e': __asm__ volatile("outb %%al, $0x21" : : "a"(0xFF)); break;
    case 'f': *(volatile char *)_start = 0; break;
    case 'g': *(volatile char *)fest = 0; break;
    case 'h': __asm__ volatile("divl %1" : "+a"(null) : "r"(0), "d"(0)); break;
    case 'i': __asm__ volatile("ud2"); break;
    case 'j': tief(0); break;
    case 'k': __asm__ volatile("int $0x40"); break;
    case 'l': ((void (*)(void))0x80102000)(); break;
    case 'm': __asm__ volatile("movl %0, %%cr3" : : "r"(0)); break;
    case 'n': __asm__ volatile("movw %w0, %%ds" : : "r"(0x10)); break;
    case 'o': __asm__ volatile("int3"); break;
    case 'p': __asm__ volatile("hlt"); break;
    case 'q': __asm__ volatile("movl $0x80103000, %esp; push %eax"); break;
    case 'r': (void)*(volatile uint32_t *)0xF0001000; break;
    case 's':                           /* Trap-Flag */
        __asm__ volatile("pushfl; orl $0x100, (%esp); popfl; nop; nop");
        break;
    case 't':                           /* FPU: Division durch 0, demaskiert */
        __asm__ volatile("fninit; pushl $0x37B; fldcw (%esp); popl %eax;"
                         "fld1; fldz; fdivrp; fwait");
        break;
    }
}
static const struct { uint32_t vec; const char *name; } erwartet[] = {
    { 14, "Kernel lesen" }, { 14, "Kernel beschreiben" },
    { 14, "Nullzeiger" }, { 13, "CLI" }, { 13, "Port 21h" },
    { 14, "eigenen Code beschreiben" }, { 14, "Konstante beschreiben" },
    { 0, "Division durch 0" }, { 6, "ungültiger Befehl" },
    { 14, "Stapelüberlauf" }, { 13, "INT 40h" }, { 14, "Sprung in den Kernel" },
    { 13, "CR3 laden" }, { 13, "Kernelselektor laden" }, { 3, "INT3" },
    { 13, "HLT" }, { 14, "Stapel im Kernel" }, { 14, "Kernelstapel lesen" },
    { 1, "Einzelschritt" }, { 16, "FPU-Fehler" },
};

static uint32_t seed;
static uint32_t rnd(void)
{
    seed = seed * 1103515245 + 12345;
    return seed >> 8 ^ seed << 16;
}
static uint32_t boese(void)             /* gern Grenzwerte */
{
    static const uint32_t w[] = {
        0, 1, 2, 3, 0xFFFF, 0x10000, 0x400000, 0x401000, 0x402000, 0x7FFEFFFC,
        0x7FFF0000, 0x7FFFFFFF, 0x80000000, 0x80101000, 0xF0000000,
        0xFFFFFFF0, 0xFFFFFFFF, 4096, 8192, 0x100000, 0x7FEF0000, 64, 65,
    };
    static uint32_t puf[64];
    uint32_t r = rnd();
    switch (r & 7) {
    case 0: return r >> 3;
    case 1: return (uint32_t)puf + (r >> 3 & 255);
    case 2: puf[r >> 3 & 63] = r; return (uint32_t)puf;
    case 3: return r >> 3 & 15;
    default: return w[(r >> 3) % N(w)];
    }
}

static int sse(void)
{
    static struct nk_devinfo d;
    return !nk2(NK_DEV_NEXT, NKDV_CPU - 1, &d) && d.id == NKDV_CPU && d.type[0] > 1;
}
/* n in XMM0 und XMM7 legen bzw. zurueckholen; 0 = dort steht anderes */
static __attribute__((noinline)) void xmm_set(uint32_t n)
{
    __asm__ volatile("movd %0, %%xmm0; pshufd $0, %%xmm0, %%xmm7" : : "r"(n));
}
static __attribute__((noinline)) int xmm_is(uint32_t n)
{
    uint32_t a, b;
    __asm__ volatile("movd %%xmm0, %0; psrldq $12, %%xmm7; movd %%xmm7, %1" : "=r"(a), "=r"(b));
    return a == n && b == n;
}

static void rechnen(uint32_t n)         /* FPU, mit vielen Wechseln */
{
    int mit = sse();
    volatile double x = (double)n, s = 0;
    uint32_t i;
    for (i = 0; i < 3000; i++) {
        s = s + x / 3.0;
        if (i & 15)
            continue;
        if (mit && !i && !xmm_is(0))    /* nichts vom Vorgaenger */
            nk_exit(1);
        if (mit)
            xmm_set(n + i);
        nk0(NK_YIELD);
        if (mit && !xmm_is(n + i))
            nk_exit(2);
    }
    s = s / 1000.0;                     /* = n */
    nk_exit(s > n - 0.0001 && s < n + 0.0001 ? 77 : (int)s);
}

static char stapel[4][2048] __attribute__((aligned(16)));
static int32_t warte_h;
static void faden(void *arg)
{
    int i, n = (int)arg;
    for (i = 0; i < 1000; i++) {
        nk_wait1(warte_h, NK_FOREVER);  /* Mutex */
        {
            int z = zahl;
            if (!(i & 63))
                nk0(NK_YIELD);
            zahl = z + n;
        }
        nk1(NK_SIGNAL, warte_h);
    }
    nk0(NK_THREAD_EXIT);
}
static void ewig(void *arg)
{
    if (arg)
        nk_sleep(NK_FOREVER);
    for (;;)
        ;
}
static void faellt(void *arg) { (void)arg; *(volatile int *)0 = 1; }

static int32_t faden_start(void (*fn)(void *), int nr, int arg)
{
    return nk4(NK_THREAD_START, fn, stapel[nr] + sizeof stapel[nr], arg, 8);
}

static int gleich(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* Kind "W": eigene Sitzung; W-: keine, Ww: wartet */
static void sitzung(char art)
{
    int32_t c = nk2(NK_CREATE, NKO_CONSOLE, 0);
    if (art == '-')
        nk_exit(c == NK_E_NOTFOUND &&
                nk2(NK_CREATE, NKO_BREAK, 0) == NK_E_NOTFOUND ? 7 : 0);
    if (art == 'w') {
        nk2(NK_CREATE, NKO_BREAK, 0);
        nk_sleep(NK_FOREVER);
    }
    con = c;
    nk_exit(nk_write(c, "abc", 3) == 3 && konsole(NKC_FULL) == 0 &&
            konsole(0) == 0 && nk2(NK_CON_INFO, c, &ci) == 0 && ci.col == 3 &&
            !(ci.flags & NKC_FRONT) && gleich(ci.title, "Probe") ? 7 : 0);
}
static void child(const char *a)
{
    int i;
    switch (*a) {
    case 'K':
        absturz(a[1]);
        nk_exit(5);
    case 'V':                           /* Daten wie im Abbild? */
        i = wert;
        wert = 99;
        nk_exit(i == 1234 && wert == 99 && nk_wait1(0, 0) == NK_E_HANDLE
                ? 42 : 1);
    case 'E': nk_exit(-7);
    case 'N': num(frei(), 10); out(" Seiten frei\n"); nk_exit(0);
    case 'L': ewig(0); break;
    case 'S': ewig((void *)1); break;
    case 'H':                           /* rechnet mit hoechstem Vorrang */
        faden_start(ewig, 0, 0);
        nk4(NK_THREAD_START, ewig, stapel[1] + sizeof stapel[1], 0, 15);
        ewig(0);
        break;
    case 'M':                           /* Mutex behalten und gehen */
        nk_wait1(0, NK_FOREVER);
        nk1(NK_SIGNAL, 2);
        nk_sleep(50);
        nk_exit(0);
    case 'P':                           /* Ping auf 0, Pong auf 2 */
        for (;;) {
            nk_wait1(0, NK_FOREVER);
            nk1(NK_SIGNAL, 2);
        }
    case 'F': rechnen((uint32_t)a[1]); break;
    case 'T':                           /* einer stuerzt, alle enden */
        faden_start(ewig, 0, 0);
        faden_start(ewig, 1, 1);
        faden_start(faellt, 2, 0);
        ewig((void *)1);
        break;
    case 'O':                           /* Speicher ausgehen lassen */
    {
        char *p = (char *)nk3(NK_MEM_ALLOC, 0, 0x70000000, NKP_R | NKP_W);
        if ((int32_t)p < 0)
            nk_exit(1);
        for (;; p += SEITE)
            *p = 1;
    }
    case 'I':                           /* 10000 Byte in die Pipe */
        for (i = 0; i < 100; i++) {
            char b[100];
            memset(b, (int)i, sizeof b);
            if (nk_write(1, b, sizeof b) != sizeof b)
                nk_exit(1);
        }
        nk_exit(42);
    case 'U':                           /* Umgebung wie uebergeben? */
        nk_exit(env_len == sizeof umg && !memcmp(env, umg, sizeof umg) ? 42 : 1);
    case 'B':                           /* Enkel haelt die Pipe, endet mit */
        suchen();
        nk_exit(startp("S", 1, NKB_TIED) >= 0 ? 42 : 1);
    case 'Q':                           /* Filter: WAIT und EXIT erlaubt */
        nk_exit(nk0(NK_YIELD) == NK_E_DENIED &&
                nk2(NK_FILTER, 0xFFFFFFFF, 0xFFFFFFFF) == NK_E_DENIED &&
                nk4(NK_WAIT, 0, 0, 0, 0) == 0 ? 42 : 1);
    case 'W': sitzung(a[1]); break;
    case 'C':                           /* Vollbild nehmen, damit enden */
        i = konsole(NKC_FULL);
        if (a[1] == '!')
            *(volatile int *)0 = 1;
        nk_exit(i);
    case 'Z':                           /* beliebige Aufrufe */
        seed = (uint32_t)(a[1] * 7919 + a[2]);
        for (i = 0; i < 3000; i++) {
            uint32_t nr = rnd() % (NK_NCALLS + 1);
            if (nr == NK_SHUTDOWN || nr == NK_SETTIME)
                continue;
            /* keinen Fremden treffen: der koennte ihn dann beenden */
            nk5(nr, boese() | (nr == NK_PROC_OPEN ? 0x10000 : 0), boese(),
                boese(), boese(), boese());
        }
        nk_exit(0);
    }
    nk_exit(3);
}

/* --- Pruefungen --------------------------------------------------------- */

static void test_absturz(void)
{
    unsigned i;
    int ok;
    char arg[3] = "K?";
    for (i = 0; i < N(erwartet); i++) {
        arg[1] = (char)('a' + i);
        lauf(arg);
        /* mit 2 MB ist der Speicher vor dem Stapel zu Ende */
        ok = info.state == NKS_FAULT && (info.fault == erwartet[i].vec ||
             (arg[1] == 'j' && info.fault == NK_FAULT_NOMEM));
        if (arg[1] == 't' && info.state == NKS_FAULT && info.fault == 7)
            ok = ohne_fpu = 1;          /* endet am ersten FPU-Befehl */
        check(erwartet[i].name, ok);
        if (!ok) {
            out("    Zustand "); num(info.state, 10);
            out(", Ausnahme "); num(info.fault, 10); out("\n");
        }
    }
}

static void test_zeiger(void)
{
    static const uint32_t w[] = { 0, 0xFFFF, 0x80102000, 0xF0000000,
                                  0x7FFEFFFE, 0x7FFF0000, 0xFFFFFFFC,
                                  0x30000000 };
    unsigned i;
    int ok = 1;
    for (i = 0; i < N(w); i++)
        if (nk3(NK_WRITE, 1, w[i], 8) != NK_E_PTR ||
            nk1(NK_CLOCK, w[i]) != NK_E_PTR ||
            nk4(NK_WAIT, w[i], 3, 0, 0) != NK_E_PTR ||
            nk1(NK_PROC_START, w[i]) != NK_E_PTR)
            ok = 0;
    ok &= nk1(NK_CLOCK, fest) == NK_E_PTR;      /* nur lesbar */
    ok &= nk3(NK_WRITE, 1, fest, 0xFFFFFFFF) == NK_E_ARG;
    check("falsche Zeiger werden abgewiesen", ok);
    ok = nk1(NK_CLOSE, 99) == NK_E_HANDLE && nk1(NK_CLOSE, -5) == NK_E_HANDLE &&
         nk1(NK_SIGNAL, 1) == NK_E_HANDLE && nk_wait1(77, 0) == NK_E_HANDLE &&
          nk2(NK_SIGNAL, nk2(NK_CREATE, NKO_BREAK, 0), 0) == NK_E_DENIED &&
         nk0(NK_NCALLS) == NK_E_NOCALL && nk0(0x7FFFFFFF) == NK_E_NOCALL &&
         nk0(0x80000000) == NK_E_NOCALL;
    check("falsche Handles und Nummern", ok);
}

static void test_objekte(void)
{
    int32_t a = nk2(NK_CREATE, NKO_EVENT_AUTO, 0), m = nk2(NK_CREATE, NKO_MUTEX, 0);
    int32_t s = nk2(NK_CREATE, NKO_SEM, 2), l[3], h;
    uint32_t t;
    int ok;

    l[0] = a; l[1] = s; l[2] = m;
    ok = nk4(NK_WAIT, l, 2, NKW_ANY, 0) == 1 && nk_wait1(s, 0) == 0 &&
         nk_wait1(s, 0) == NK_E_TIMEOUT && nk2(NK_SIGNAL, s, 1) == 0 &&
         nk2(NK_SIGNAL, s, 0x7FFFFFFF) == NK_E_ARG &&
         nk4(NK_WAIT, l, 3, NKW_ALL, 0) == NK_E_TIMEOUT &&
         nk1(NK_SIGNAL, a) == 0 && nk4(NK_WAIT, l, 3, NKW_ALL, 0) == 0 &&
         nk1(NK_SIGNAL, m) == 0 && nk1(NK_SIGNAL, m) == NK_E_DENIED;
    t = us();
    ok &= nk_wait1(a, 50) == NK_E_TIMEOUT && us() - t >= 45000;
    check("Ereignis, Zähler, Mutex, Frist", ok);

    h = startf("M", m, a, NK_ALLCALLS); /* gleiche Objekte im Kind */
    ok = nk_wait1(a, 5000) == 0 && nk_wait1(m, 0) == NK_E_TIMEOUT &&
         nk_wait1(m, 5000) == NK_ABANDONED && nk1(NK_SIGNAL, m) == 0;
    ende(h, 5000);
    check("Objekte über Prozesse, verwaister Mutex", ok);
    nk1(NK_CLOSE, a); nk1(NK_CLOSE, s); nk1(NK_CLOSE, m);
}

static void test_pipe(void)
{
    int32_t p[2], h, r;
    char b[300];
    uint32_t n = 0;
    int ok = nk1(NK_PIPE, p) == 0;
    h = startp("I", p[1], 0);
    ok &= nk1(NK_CLOSE, p[1]) == 0;
    while ((r = nk5(NK_READ, p[0], (uint32_t)b, sizeof b, NK_POS, NK_POS)) > 0)
        for (; r; r--, n++)             /* erstes Byte des Stuecks reicht */
            ok &= n % 100 || r != (int32_t)sizeof b || b[0] == (char)(n / 100);
    ok &= r == 0 && n == 10000;
    ende(h, 5000);
    check("Pipe zwischen Prozessen", ok && info.rc == 42);
    nk1(NK_CLOSE, p[0]);

    ok = nk1(NK_PIPE, p) == 0;
    h = nk2(NK_DUP, p[1], -1);
    ok &= h >= 0 && nk1(NK_CLOSE, p[1]) == 0 && nk_wait1(p[0], 0) != 0 &&
          nk_write(h, "x", 1) == 1 && nk_wait1(p[0], 0) == 0;
    nk1(NK_CLOSE, p[0]);
    ok &= nk_write(h, "x", 1) == NK_E_PIPE;
    nk1(NK_CLOSE, h);
    check("zweites Handle, Pipe ohne Leser", ok);

    lauf("U");
    ok = info.rc == 1;                  /* ohne Umgebung: leer */
    ende(startp("U", -1, 0), 5000);
    check("Umgebung", ok && info.rc == 42);

    ok = nk1(NK_PIPE, p) == 0;          /* Ende der Pipe = Enkel ist weg */
    h = startp("B", p[1], 0);
    nk1(NK_CLOSE, p[1]);
    ende(h, 5000);
    ok &= info.rc == 42 && nk_wait1(p[0], 2000) == 0 &&
          nk5(NK_READ, p[0], (uint32_t)b, 1, NK_POS, NK_POS) == 0;
    nk1(NK_CLOSE, p[0]);
    check("gebundenes Kind endet mit", ok);
    check("Ausschalten: falsche Art", nk1(NK_SHUTDOWN, 99) == NK_E_ARG);
}

static void test_threads(void)
{
    int32_t h[4];
    int i, ok = 1;
    zahl = 0;
    warte_h = nk2(NK_CREATE, NKO_MUTEX, 0);
    for (i = 0; i < 4; i++)
        ok &= (h[i] = faden_start(faden, i, i + 1)) >= 0;
    ok &= nk4(NK_WAIT, h, 4, NKW_ALL, 30000) == 0;
    for (i = 0; i < 4; i++)
        nk1(NK_CLOSE, h[i]);
    nk1(NK_CLOSE, warte_h);
    check("4 Threads, ein Mutex", ok && zahl == 10000);
    lauf("T");
    check("Absturz beendet alle Threads", info.state == NKS_FAULT &&
                                          info.fault == 14);
}

static void test_ende(void)
{
    int32_t h;
    lauf("E");
    check("Rückgabewert", info.state == NKS_EXIT && info.rc == -7);
    h = start("L");
    nk_sleep(30);
    nk2(NK_PROC_INFO, h, &info);
    check("Kind läuft noch", info.state == NKS_RUN);
    nk2(NK_PROC_KILL, h, 9);
    check("Rechnenden beenden", ende(h, 2000) == 0 &&
                                info.state == NKS_KILLED && info.rc == 9);
    h = start("S");
    nk_sleep(30);
    nk2(NK_PROC_KILL, h, 8);
    check("Schlafenden beenden", ende(h, 2000) == 0 &&
                                 info.state == NKS_KILLED && info.rc == 8);
    h = start("S");                     /* noch vor seinem ersten Befehl */
    nk2(NK_PROC_KILL, h, 7);
    check("sofort beenden", ende(h, 2000) == 0 && info.rc == 7);
}

static void test_speicher(void)
{
    uint32_t v = frei(), i;
    volatile char *p = (char *)nk3(NK_MEM_ALLOC, 0, 0x20000000, NKP_R | NKP_W);
    int ok = (int32_t)p > 0 && v - frei() < 4;
    check("512 MB reservieren kostet nichts", ok);
    if (!ok)
        return;
    for (i = 0; i < 8; i++) {
        ok &= p[i * 0x4000000] == 0;
        p[i * 0x4000000 + 5] = (char)i;
    }
    for (i = 0; i < 8; i++)
        ok &= p[i * 0x4000000 + 5] == (char)i;
    ok &= v - frei() <= 8 * 2 + 3;
    check("8 Seiten darin belegt", ok);
    ok = nk3(NK_MEM_PROTECT, p, SEITE, NKP_R) == 0 && p[5] == 0 &&
         nk1(NK_CLOCK, p) == NK_E_PTR &&
         nk3(NK_MEM_PROTECT, p, SEITE, 0) == 0 &&
         nk3(NK_WRITE, 1, p, 4) == NK_E_PTR &&
         nk3(NK_MEM_PROTECT, p, SEITE, NKP_R | NKP_W) == 0;
    p[6] = 1;
    check("Rechte ändern", ok && p[6] == 1);
    ok = nk2(NK_MEM_FREE, p + 0x4000000, 0x4000000) == 0 &&
         nk1(NK_CLOCK, p + 0x4000000) == NK_E_PTR &&
         nk2(NK_MEM_FREE, p, 0x20000000) == NK_E_ARG &&      /* Luecke */
         nk3(NK_MEM_ALLOC, p + 0x4000000, 0x4000000, NKP_R) ==
             (int32_t)(p + 0x4000000) &&
         nk3(NK_MEM_ALLOC, p, SEITE, NKP_R) == NK_E_ARG &&
         nk2(NK_MEM_FREE, p, 0x20000000) == 0;
    check("teilweise freigeben", ok);
    lauf("O");
    check("Speicher geht aus: nur das Programm endet",
          info.state == NKS_FAULT && info.fault == NK_FAULT_NOMEM);
}

static void test_fpu(void)
{
    int32_t a, b;
    int ok;
    if (ohne_fpu) {
        out("  --     Rechner ohne FPU\n");
        return;
    }
    a = start("F!");
    b = start("FZ");
    ok = ende(a, 30000) == 0 && info.rc == 77;
    ok &= ende(b, 30000) == 0 && info.rc == 77;
    check(sse() ? "FPU und SSE in zwei Prozessen" : "FPU in zwei Prozessen", ok);
}

static void test_konsole(void)
{
    static uint16_t z[81];
    uint32_t row;
    int ok, i;

    ok = konsole(0) == 0 && nk2(NK_CON_INFO, con, &ci) == 0 && ci.cols == 80 &&
         ci.rows == 23 && ci.flags == NKC_FRONT;
    row = ci.row;
    ok &= konsole(NKC_FULL) == 0 && nk2(NK_CON_INFO, con, &ci) == 0 &&
          ci.rows == 25 && ci.flags == (NKC_FULL | NKC_FRONT) && konsole(NKC_FULL) == 0;
    lauf("C");                          /* ein zweiter bekommt es nicht */
    ok &= info.rc == NK_E_BUSY;
    for (i = 0; i < 81; i++)
        z[i] = (uint16_t)(0x1F00 | ('A' + i % 26));
    ok &= nk4(NK_CON_DRAW, con, z, 81, 0) == 0 &&
          nk4(NK_CON_DRAW, con, z, 81, 25 * 80 - 3) == 0 &&
          nk4(NK_CON_DRAW, con, z, 1, 0x4001) == NK_E_ARG &&
          nk4(NK_CON_DRAW, con, z, 0xFFFFFFFF, 0) == NK_E_ARG &&
          nk4(NK_CON_DRAW, con, 0x80102000, 1, 0) == NK_E_PTR &&
          nk4(NK_CON_DRAW, 99, z, 1, 0) == NK_E_HANDLE;
    ci.row = 24;
    ci.col = 79;
    ci.flags = NKC_HIDDEN;
    ok &= nk3(NK_CON_SET, con, &ci, NKC_SET_CURSOR) == 0;
    ci.row = 25;                        /* ausserhalb: bleibt */
    ci.flags = 0;
    ok &= nk3(NK_CON_SET, con, &ci, NKC_SET_CURSOR) == 0 &&
          nk2(NK_CON_INFO, con, &ci) == 0 && ci.row == 24 && ci.col == 79 &&
          nk3(NK_CON_SET, con, &ci, 8) == NK_E_ARG;
    ok &= konsole(0) == 0 && nk2(NK_CON_INFO, con, &ci) == 0 && ci.rows == 23 &&
          ci.row == row;
    lauf("C");                          /* wer endet oder abstuerzt, gibt ab */
    ok &= info.rc == 0;
    lauf("C!");
    ok &= info.state == NKS_FAULT && nk2(NK_CON_INFO, con, &ci) == 0 &&
          ci.rows == 23;
    check("Vollbild und Zellen", ok);
}

static int32_t startw(const char *args, uint32_t flags, int32_t c)
{
    struct nk_start s = { selbst, selbst_len, args, len(args), { -1, 1, -1 },
                          NK_ALLCALLS, 0, 0, flags, c, 0 };
    return nk1(NK_PROC_START, &s);
}
static uint32_t nummer(uint32_t *n)     /* Sitzung des letzten Prozesses */
{
    struct nk_procstat p;
    p.session = 0;
    for (p.id = *n = 0; !nk2(NK_PROC_NEXT, p.id, &p);)
        ++*n;
    return p.session;
}

static void test_fenster(void)          /* NKO_VIEW und NK_PORT */
{
    static uint32_t b[NK_VIEWMAX / 4 + 1];
    static uint8_t voll[4096];
    const struct nk_view *w = (const void *)b;
    const uint16_t *z = (const uint16_t *)(w + 1);
    int32_t c = nk2(NK_CREATE, NKO_CONSOLE, NKC_VIEW), h[2], g[2], p, v;
    uint16_t k = 'q';
    int ok;

    v = nk2(NK_CREATE, NKO_VIEW, c);
    ok = c > 0 && v > 0 && nk2(NK_CREATE, NKO_VIEW, c) == NK_E_BUSY &&
         nk2(NK_CREATE, NKO_VIEW, con) == NK_E_ARG &&
         nk2(NK_CREATE, NKO_VIEW, 99) == NK_E_HANDLE;
    ok &= nk5(NK_READ, NK_U(v), NK_U(b), 100, NK_POS, NK_POS) < 0;
    nk5(NK_READ, NK_U(v), NK_U(b), sizeof b, NK_POS, NK_POS);
    ok &= nk_wait1(v, 0) == NK_E_TIMEOUT && nk_write(c, "Hallo", 5) == 5 &&
          nk_wait1(v, 0) == 0 &&
          nk5(NK_READ, NK_U(v), NK_U(b), sizeof b, NK_POS, NK_POS) ==
              (int32_t)sizeof *w + 160 &&
          w->rows == 1 && w->col == 5 && (z[0] & 255) == 'H' && (z[4] & 255) == 'o';
    ok &= nk5(NK_WRITE, NK_U(v), NK_U(&k), 2, NK_POS, NK_POS) == 2;
    k = 0;
    ok &= nk5(NK_READ, NK_U(c), NK_U(&k), 2, NK_POS, NK_POS) == 2 && k == 'q';
    p = startw("S", NKB_CONSOLE, c);    /* mit dem Fenster endet, was darin laeuft */
    nk1(NK_CLOSE, c);
    nk1(NK_CLOSE, v);
    ok &= p > 0 && nk_wait1(p, 5000) == 0;
    nk1(NK_CLOSE, p);
    check("Textsitzung für ein Fenster", ok);

    p = nk2(NK_PORT, "PTEST.A", 7);
    ok = p > 0 && nk2(NK_PORT, "PTEST.A", 7) == NK_E_EXISTS &&
         nk3(NK_CONNECT, "PTEST.B", 7, h) == NK_E_NOTFOUND &&
         nk2(NK_PORT, "", 0) == NK_E_ARG && nk2(NK_ACCEPT, p, g) == NK_E_TIMEOUT &&
         nk_wait1(p, 0) == NK_E_TIMEOUT && nk3(NK_CONNECT, "PTEST.A", 7, h) == 0 &&
         nk_write(h[1], "vorab", 5) == 5 && nk_wait1(p, 0) == 0 &&
         nk2(NK_ACCEPT, p, g) > 0 && nk_wait1(p, 0) == NK_E_TIMEOUT &&
         nk5(NK_READ, NK_U(g[0]), NK_U(b), 99, NK_POS, NK_POS) == 5;
    /* ohne Warten: alles oder nichts */
    ok &= nk5(NK_WRITE, NK_U(g[1]), NK_U(voll), 3000, NK_TRY, NK_TRY) == 3000 &&
          nk5(NK_WRITE, NK_U(g[1]), NK_U(voll), 3000, NK_TRY, NK_TRY) == NK_E_FULL &&
          nk5(NK_READ, NK_U(h[0]), NK_U(voll), 4096, NK_POS, NK_POS) == 3000;
    nk1(NK_CLOSE, g[0]);
    nk1(NK_CLOSE, g[1]);
    ok &= nk5(NK_READ, NK_U(h[0]), NK_U(voll), 4096, NK_POS, NK_POS) == 0;
    ok &= nk3(NK_CONNECT, "PTEST.A", 7, g) == 0;        /* wird nie geholt */
    nk1(NK_CLOSE, h[0]);
    nk1(NK_CLOSE, h[1]);
    nk1(NK_CLOSE, p);
    ok &= nk5(NK_READ, NK_U(g[0]), NK_U(voll), 4096, NK_POS, NK_POS) == 0;
    nk1(NK_CLOSE, g[0]);
    nk1(NK_CLOSE, g[1]);
    p = nk2(NK_PORT, "PTEST.A", 7);     /* der Name ist wieder frei */
    ok &= p > 0;
    nk1(NK_CLOSE, p);
    check("Dienste unter einem Namen", ok);
}

static void test_sitzung(void)
{
    int32_t c = nk2(NK_CREATE, NKO_CONSOLE, NKC_NEW), h;
    uint32_t n, m;
    uint16_t k;
    int ok, i;

    for (i = 0; i < NK_TITLE; i++)
        ci.title[i] = "Probe"[i < 5 ? i : 5];
    ok = c > 0 && nk3(NK_CON_SET, c, &ci, NKC_SET_TITLE) == 0;
    ci.flags = NKC_FULL;                /* nur in der eigenen */
    ok &= nk3(NK_CON_SET, c, &ci, NKC_SET_FULL) == NK_E_DENIED;
    ende(startw("W", NKB_CONSOLE, c), 5000);
    ok &= info.rc == 7;
    /* ihr letzter Prozess ist weg: sie ist zu */
    ok &= nk5(NK_READ, NK_U(c), NK_U(&k), 2, NK_POS, NK_POS) == 0 &&
          nk_write(c, "x", 1) == 1 &&
          startw("W", NKB_CONSOLE, c) == NK_E_NOTFOUND;
    nk1(NK_CLOSE, c);
    ende(startw("W-", NKB_NOCONSOLE, 0), 5000);
    ok &= info.rc == 7;
    ok &= startw("W", NKB_CONSOLE, 99) == NK_E_HANDLE &&
          nk2(NK_CREATE, NKO_CONSOLE, 4) == NK_E_ARG &&
          nk4(NK_SCREEN, 1, NKG_SHOW, 1, 0) == NK_E_HANDLE;
    check("Sitzungen", ok);

    /* zwei nebeneinander: eigene Nummern, die kleinste freie zuerst */
    ok = 1;
    for (i = 0; i < 20; i++) {
        int32_t d;
        c = nk2(NK_CREATE, NKO_CONSOLE, i & 1 ? NKC_NEWFRONT : NKC_NEW);
        d = nk2(NK_CREATE, NKO_CONSOLE, NKC_NEWFRONT);
        h = startw("Ww", NKB_CONSOLE | NKB_TIED, c);
        m = nummer(&n);
        ok &= m > 1;
        c = (nk1(NK_CLOSE, c), startw("Ww", NKB_CONSOLE, d));
        ok &= nummer(&n) == m + 1;
        nk1(NK_CLOSE, d);
        nk2(NK_PROC_KILL, h, 1);
        ok &= ende(h, 1000) == 0;
        nk2(NK_PROC_KILL, c, 1);
        ok &= ende(c, 1000) == 0;
    }
    ok &= nk2(NK_CON_INFO, nk2(NK_CREATE, NKO_CONSOLE, 0), &ci) == 0 &&
          ci.flags & NKC_FRONT;         /* die eigene ist wieder vorn */
    check("20-mal zwei neue Sitzungen", ok);
}

static void test_liste(void)
{
    struct nk_procstat p;
    int32_t h = start("S");
    uint32_t vor = 0;
    int n = 0, ich = 0, ok = 1;

    nk_sleep(20);
    p.id = 0;
    while (nk2(NK_PROC_NEXT, p.id, &p) == 0) {
        ok &= p.id > vor && p.threads && p.stack_pages && p.code_pages;
        if (p.parent == vor && n)
            ich = 1;                    /* der letzte ist mein Kind */
        vor = p.id;
        n++;
    }
    ok &= n >= 2 && ich && nk2(NK_PROC_NEXT, 0xFFFFFFFF, &p) == NK_E_NOTFOUND &&
          nk2(NK_PROC_NEXT, 0, 0x80102000) == NK_E_PTR;
    nk2(NK_PROC_KILL, h, 0);
    ende(h, 1000);
    check("Prozesse aufzählen", ok);
}

/* Kind ueber seine Nummer statt ueber das eigene Handle */
static void test_geteilt(void)          /* NKP_SHARE */
{
    enum { RW = NKP_R | NKP_W | NKP_SHARE, N = 0x1000000 };
    uint32_t v = 0, ich = 0;
    struct nk_procstat q;
    volatile char *p, *a, *b;
    int32_t r;
    int ok, n;
    for (q.id = 0; !nk2(NK_PROC_NEXT, q.id, &q);)
        ich = q.id;                     /* der juengste bin ich */
    p = (char *)nk5(NK_MEM_ALLOC, 0, N, RW, 0, 0);
    a = (char *)nk5(NK_MEM_ALLOC, 0, N, RW, ich, NK_U(p));
    b = (char *)nk5(NK_MEM_ALLOC, 0, SEITE, NKP_R | NKP_SHARE, ich, NK_U(p + N - SEITE));
    ok = (int32_t)p > 0 && (int32_t)a > 0 && (int32_t)b > 0 && a != p;
    check("geteilter Speicher anlegen", ok);
    if (!ok)
        return;
    p[5] = 1;
    a[N - 1] = 2;
    check("beide sehen dasselbe", a[5] == 1 && p[N - 1] == 2 && b[SEITE - 1] == 2 && !b[0] &&
          nk1(NK_CLOCK, b) == NK_E_PTR);
    r = nk5(NK_MEM_ALLOC, 0, N + SEITE, RW, ich, NK_U(p));
    ok = r == NK_E_ARG && nk5(NK_MEM_ALLOC, 0, N, RW, 0xFFFFFF, NK_U(p)) == NK_E_NOTFOUND &&
         nk5(NK_MEM_ALLOC, 0, SEITE, RW, ich, NK_U(&q) & ~4095UL) == NK_E_ARG;
    check("nur, was geteilt ist, und nicht mehr davon", ok);
    ok = nk2(NK_MEM_FREE, p, 2 * SEITE) == 0 && a[5] == 1 && nk2(NK_MEM_FREE, a, 0) == 0 &&
         p[N - 1] == 2 && nk2(NK_MEM_FREE, p + 2 * SEITE, 0) == 0 && b[SEITE - 1] == 2 &&
         nk2(NK_MEM_FREE, b, 0) == 0;
    for (n = 0; ok && n < 3; n++) {     /* die Seitentabellen sind nach dem ersten da */
        v = n ? v : frei();
        p = (char *)nk5(NK_MEM_ALLOC, 0, N, RW, 0, 0);
        ok = (int32_t)p > 0;
        for (r = 0; ok && r < N; r += 0x100000)
            p[r] = 1;
        nk2(NK_MEM_FREE, p, 0);
    }
    check("der Letzte gibt ihn frei", ok && v - frei() + 2 < 5);
}

static void test_fremd(void)
{
    struct nk_procstat p, q;
    struct nk_start s = { selbst, selbst_len, "S", 1, { -1, -1, -1 },
                          NK_ALLCALLS, 0, 0, 0, 0, 16 };
    int32_t h = start("L"), o;
    uint32_t t = us();
    int ok, fest = 0;

    nk_sleep(200);
    for (q.id = 0; !nk2(NK_PROC_NEXT, q.id, &q);)
        if (q.flags & NKQ_FIXED) {
            o = nk1(NK_PROC_OPEN, q.id);
            fest += o > 0 && nk2(NK_PROC_KILL, o, 0) == NK_E_DENIED;
            nk1(NK_CLOSE, o);
        } else
            p = q;
    t = us() - t;
    check("Rechenzeit", p.flags == NKQ_READY && p.args[0] == 'L' && !p.args[1] &&
                        p.age_us >= 190000 && p.age_us <= t + 1000 &&
                        p.cpu_us >= 100000 && p.cpu_us <= p.age_us + 1000);
    check("Prozesse des Systems bleiben", fest > 0);
    o = nk1(NK_PROC_OPEN, p.id);
    ok = o > 0 && nk2(NK_PROC_KILL, o, 3) == 0 && ende(o, 2000) == 0 &&
         info.state == NKS_KILLED && info.rc == 3 && ende(h, 0) == 0 &&
         info.rc == 3 && nk1(NK_PROC_OPEN, p.id) == NK_E_NOTFOUND &&
         nk1(NK_PROC_OPEN, 0) == NK_E_NOTFOUND;
    h = start("S");
    nk_sleep(100);
    ok &= nk2(NK_PROC_NEXT, p.id, &p) == 0 && !p.flags && p.cpu_us < 50000 &&
          nk1(NK_PROC_START, &s) == NK_E_ARG;
    nk2(NK_PROC_KILL, h, 0);
    ende(h, 1000);
    check("fremden Prozess öffnen und beenden", ok);
}

static void test_zufall(void)
{
    char arg[4] = "Z??";
    int i, ok = 1;
    for (i = 0; i < 40; i++) {
        int32_t h;
        arg[1] = (char)('A' + i);
        arg[2] = (char)('a' + i % 26);
        /* die Haelfte ohne Aufrufe, die ihn vorzeitig beenden */
        h = startf(arg, -1, -1, i & 1 ? NK_ALLCALLS :
                   ~(1ULL << NK_EXIT | 1ULL << NK_THREAD_EXIT | 1ULL << NK_WAIT |
                     1ULL << NK_THREAD_START | 1ULL << NK_FILTER |
                     1ULL << NK_MEM_FREE | 1ULL << NK_MEM_PROTECT));
        if (nk_wait1(h, 400) == NK_E_TIMEOUT)
            nk2(NK_PROC_KILL, h, 0);
        ok &= ende(h, 5000) == 0;
    }
    check("40-mal beliebige Aufrufe", ok);
}

static void zeit(const char *was, uint32_t t, uint32_t n)
{
    t = t * 10 / n;
    out("  Zeit   ");
    out(was);
    out(": ");
    num(t / 10, 10); out(","); num(t % 10, 10);
    out(" µs\n");
}

static void test_tempo(void)
{
    uint32_t t, i, n = 5000;
    int32_t a, b, h, k[8];
    char *p;

    t = us();
    for (i = 0; i < n; i++)
        nk0(NK_NCALLS);
    zeit("leerer Kernelaufruf", us() - t, n);
    t = us();
    for (i = 0; i < 50; i++)
        lauf("E");
    zeit("Prozess starten und beenden", us() - t, 50);
    p = (char *)nk3(NK_MEM_ALLOC, 0, 64 * SEITE, NKP_R | NKP_W);
    t = us();
    for (i = 0; i < 64; i++)
        p[i * SEITE] = 1;
    zeit("neue Seite beim Zugriff", us() - t, 64);
    nk2(NK_MEM_FREE, p, 64 * SEITE);
    t = frei();
    for (i = 0; i < N(k); i++)
        k[i] = start("S");
    nk_sleep(100);
    t -= frei();
    for (i = 0; i < N(k); i++) {
        nk2(NK_PROC_KILL, k[i], 0);
        ende(k[i], 1000);
    }
    out("  RAM    je schlafendem Prozess: ");
    num(t * SEITE / N(k), 10);
    out(" Byte\n");
    a = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    b = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    h = startf("P", a, b, NK_ALLCALLS);
    t = us();
    for (i = 0; i < 1000; i++) {
        nk1(NK_SIGNAL, a);
        nk_wait1(b, NK_FOREVER);
    }
    zeit("Hin und zurück zwischen Prozessen", us() - t, 1000);
    nk2(NK_PROC_KILL, h, 0);
    ende(h, 1000);
    nk1(NK_CLOSE, a);
    nk1(NK_CLOSE, b);
}

void _start(const char *args, const char *e, uint32_t en)
{
    uint16_t cs;
    uint32_t v, z, n;

    env = e;
    env_len = en;
    if (*args)
        child(args);
    __asm__ volatile("movw %%cs, %0" : "=r"(cs));
    check("läuft in Ring 3", (cs & 3) == 3);
    suchen();
    lauf("V");                          /* fuellt Vorraete des Kernels */
    wert = 4321;
    lauf("V");
    check("eigener Speicher je Prozess", info.rc == 42 && wert == 4321);
    lauf("O");
    v = frei();
    test_absturz();
    test_zeiger();
    test_objekte();
    test_pipe();
    test_threads();
    test_ende();
    test_speicher();
    test_geteilt();
    test_fpu();
    ende(startf("Q", -1, -1, 1ULL << NK_WAIT | 1ULL << NK_EXIT), 5000);
    check("Aufruffilter", info.rc == 42);
    test_konsole();
    test_sitzung();
    test_fenster();
    test_liste();
    test_fremd();
    test_zufall();                      /* danach sind die Vorraete da */
    nk_sleep(50);                       /* der Schreib-Thread raeumt noch auf */
    z = frei();
    test_zufall();
    test_tempo();
    nk_sleep(50);
    n = frei();
    out("  frei zu Beginn/nach den ersten Zufallsaufrufen/am Ende: ");
    num(v, 10); out("/"); num(z, 10); out("/"); num(n, 10); out(" Seiten\n");
    /* zuerst duerfen eigene Daten und die Vorraete im Kernel wachsen */
    check("kein Speicher verloren", z + 12 >= v && n + 2 >= z);
    out("TEST PROC: ");
    num((uint32_t)bad, 10);
    out(bad ? " Fehler, FEHLER\n" : " Fehler, OK\n");
    nk_exit(bad);
}

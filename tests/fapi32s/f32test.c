/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Grenzfaelle fuer FAPI32S.EXE (docs/FAPI32S.md): falsche Zeiger, Speicher,
   Stapel, BSWAP, x87, Uhr, Absturz. Ohne Bibliothek, nur INT C0h:
   gcc -m32 -march=i486 -O1 -ffreestanding -fno-pic -no-pie -nostdlib -static \
       -Wl,-Ttext-segment=0x400000,-z,max-page-size=4096,--build-id=none \
       -fno-stack-protector -o F32TEST.EXE f32test.c
   F32TEST n: n = 1 Nullzeiger, 2 Division durch 0, 3 Stapelueberlauf,
   4 Sprung ins Leere, 5 Tempo, 6 Uhr; sonst die Pruefungen. */
typedef unsigned u;
static int nk(u n, u a, u b, u c, u d, u e)
{
    int r;
    __asm__ volatile("int $0xC0" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory", "cc");
    return r;
}
#define P(x) ((u)(x))
static void s(const char *t) { u n = 0; while (t[n]) n++; nk(1, 1, P(t), n, -1u, -1u); }
static void num(int v)
{
    char b[12]; int i = 12, m = v < 0; u x = m ? -v : v;
    do b[--i] = '0' + x % 10; while (x /= 10);
    if (m) b[--i] = '-';
    nk(1, 1, P(b + i), 12 - i, -1u, -1u);
}
static void soll(const char *t, int ist, int s0)
{
    s(t); s(": "); num(ist); s(ist == s0 ? " ok\r\n" : " FALSCH\r\n");
}
static int tief(int n) { volatile char b[4000]; b[0] = n; return n ? tief(n - 1) + b[0] - (char)n : 0; }
static volatile u tz[2], tx;
static u stk[2][512];
static void faden(u n)                  /* zaehlt, wartet dazwischen         */
{
    u i;
    for (i = 0; i < 5; i++) {
        tz[n]++;
        if (tz[!n] < 5 && tz[!n] >= tz[n]) tx++;    /* der andere kam dran   */
        nk(6, 0, 0, 0, 20, 0);
    }
    nk(11, 0, 0, 0, 0, 0);
}
static void faeden(void)
{
    u h[2];
    h[0] = nk(10, P(faden), P(stk[0] + 512), 0, 8, 0);
    h[1] = nk(10, P(faden), P(stk[1] + 512), 1, 8, 0);
    soll("zwei Threads", (int)h[0] > 0 && (int)h[1] > 0, 1);
    soll("auf beide warten", nk(6, P(h), 2, 1, 5000, 0) >= 0, 1);
    soll("beide fertig", tz[0] * 10 + tz[1], 55);
    soll("abwechselnd", tx > 0, 1);
    soll("Stapel im Nichts", nk(10, P(faden), 0x1800000, 0, 8, 0), -3);
}
void start2(u *st)
{
    const char *a = (const char *)st[1];
    char b[16];
    u t[2], t2[2], i, k;
    volatile u *p, *q;
    if (*a == '1') *(volatile char *)0 = 1;
    if (*a == '2') { volatile int z = 0, r; r = 7 / z; (void)r; }
    if (*a == '3') tief(100000);
    if (*a == '4') ((void (*)(void))0x30000000)();
    if (*a == '5') {                    /* Tempo: Aufrufe je Sekunde         */
        nk(16, P(t), 0, 0, 0, 0);
        for (i = 0; i < 2000; i++) nk(63, 0, 0, 0, 0, 0);
        nk(16, P(t2), 0, 0, 0, 0);
        s("2000 leere Aufrufe, us: "); num(t2[0] - t[0]); s("\r\n");
        nk(0, 0, 0, 0, 0, 0);
    }
    if (*a == '6') {                    /* Uhr fuer Messungen: ms            */
        nk(16, P(t), 0, 0, 0, 0);
        num(t[0] / 1000);
        s("\r\n");
        nk(0, 0, 0, 0, 0, 0);
    }
    soll("Schreiben ab 0", nk(1, 1, 0, 5, -1u, -1u), -3);
    soll("Schreiben ausserhalb", nk(1, 1, 0xF0000000, 5, -1u, -1u), -3);
    soll("Lesen in den Code", nk(16, 0x400000, 0, 0, 0, 0), -3);
    soll("Zeiger ueber das Ende", nk(1, 1, 0x1FFFFFE, 500, -1u, -1u), -3);
    soll("Handle 99", nk(1, 99, P(b), 5, -1u, -1u), -4);
    soll("Aufruf 63", nk(63, 0, 0, 0, 0, 0), -1);
    soll("Aufruf 100000", nk(100000, 0, 0, 0, 0, 0), -1);
    soll("Datei fehlt", nk(19, P("C:\\NIX.NIX"), 10, 0, 0, 0), -7);
    soll("Volume", nk(19, P("C:"), 2, 0x40, 0, 0), -9);
    p = (u *)nk(13, 0, 3000000, 3, 0, 0);
    for (i = k = 0; i < 750000; i += 1000) k += p[i], p[i] = i;
    for (i = 0; i < 750000; i += 1000) k += p[i] != i;
    soll("3 MB, leer und beschreibbar", k, 0);
    q = (u *)nk(13, 0, 5000, 3, 0, 0);
    soll("zweites Stueck dahinter", q >= p + 750000, 1);
    soll("nur lesen", nk(15, P(q), 4096, 1, 0, 0), 0);
    soll("Uhr dorthin", nk(16, P(q), 0, 0, 0, 0), -3);
    soll("frei", nk(14, P(p), 0, 0, 0, 0), 0);
    soll("noch mal frei", nk(14, P(p), 0, 0, 0, 0), -2);
    soll("64 MB", nk(13, 0, 64 << 20, 3, 0, 0), -2);
    soll("Stapel 600 KB", tief(150), 0);
    i = 0x12345678;
    __asm__("bswap %0" : "+r"(i));
    soll("BSWAP", i == 0x78563412, 1);
    { volatile double x = 2.0; double y = x * 3.5; soll("x87", (int)y, 7); }
    nk(16, P(t), 0, 0, 0, 0);
    nk(6, 0, 0, 0, 300, 0);
    nk(16, P(t2), 0, 0, 0, 0);
    i = t2[0] - t[0];
    soll("300 ms warten", i >= 290000 && i < 420000, 1);
    faeden();
    nk(0, 3, 0, 0, 0, 0);
}
__asm__(".globl _start\n_start: mov %esp,%eax\n push %eax\n call start2\n");

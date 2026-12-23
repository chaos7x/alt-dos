/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SYSINFO - Systemangaben in der Oberflaeche (docs/GUI-NATIV.md)
 *
 * Eigener Entwurf: Version und Build, Prozessor, Speicher, Auslagerungs-
 * datei, laufende Programme, Laufzeit, Bildschirm, BIOS, freier Platz des
 * Startlaufwerks - alle 2 s neu. Werte aus dem FAPI (DosSysInfo,
 * DosMemInfo, DosProc, DosFreeSpaceKB). FX-Prozess.
 */
#include "fapi.h"
#include "atgui.h"
#include "../build/version.h"
#include "../build/atver.h"

static HWND hmain;
static char ln[12][96];
static short nl;
static struct fapi_sysinfo si;
static char si_ok;
static struct fapi_meminfo mi;
static struct fapi_proc2 pr;
/* cpu = 3: auf main genau der 386 (486 meldet 4), auf 5.x (ohne CPU386)
   "386 oder neuer" - der 5.x-Kernel unterscheidet den 486 nicht */
#ifdef CPU386
#define T386  "80386"
#else
#define T386  "80386 oder neuer"
#endif

static struct fapi_cacheinfo ci;


static WORD slen(const char *s) { WORD n = 0; while (s[n]) n++; return n; }
static void cat(char *d, const char *s)
{
    d += slen(d);
    while ((*d++ = *s++) != 0)
        ;
}
static void fmtnum(char *d, DWORD v)    /* mit Punkten, ohne 32-Bit-Division */
{
    static const DWORD p10[] = { 1000000000UL, 100000000UL, 10000000UL, 1000000UL,
                                 100000UL, 10000UL, 1000UL, 100UL, 10UL, 1UL };
    short i, any = 0, k = 0;
    for (i = 0; i < 10; i++) {
        char c = '0';
        while (v >= p10[i]) { v -= p10[i]; c++; }
        if (c != '0' || any || i == 9) {
            if (any && (10 - i) % 3 == 0)
                d[k++] = '.';
            d[k++] = c;
            any = 1;
        }
    }
    d[k] = 0;
}
static void catn(char *d, DWORD v)
{
    fmtnum(d + slen(d), v);
}
#ifdef CPU386
/* CPUID (17.12.2026, vom Nutzer gemeldet: der Pentium III hiess
   "80486 oder neuer, Koprozessor 387"). CPUID ist in Ring 3 erlaubt;
   ob es ihn gibt, zeigt das ID-Bit (21) in EFLAGS. cq[0] = Blatt, danach
   EAX, EBX, ECX, EDX; cq[4] Bit 21 = CPUID vorhanden */
static unsigned long cq[5];
static void cpuq(void)
{
    __asm {
        pushad
        lea     si, cq
        pushfd
        pop     eax
        mov     ecx, eax
        xor     eax, 200000h
        push    eax
        popfd
        pushfd
        pop     eax
        push    ecx
        popfd
        xor     eax, ecx
        mov     [si+16], eax
        test    eax, 200000h
        jz      kein
        mov     eax, [si]
        db      0Fh, 0A2h       ; CPUID (Pentium-Befehl, -3 kennt ihn nicht)
        mov     [si], eax
        mov     [si+4], ebx
        mov     [si+8], ecx
        mov     [si+12], edx
    kein:
        popad
    }
}
static unsigned long cpu_leaf(unsigned long leaf, char *regs)   /* 16 Byte */
{
    short i;
    cq[0] = leaf;
    cpuq();
    if (!(cq[4] & 0x200000UL))
        return 0;
    for (i = 0; i < 16; i++)
        regs[i] = ((char *)cq)[i];
    return cq[0];
}

/* Name aus CPUID: Markenname (ab Pentium 4/Athlon), sonst Hersteller,
   Familie, Modell wie MSD/Windows. 0 = kein CPUID */
static int cpu_name(char *s, int *fpu)
{
    static char r[68], v[16];
    static const char *const intel6[16] = {
        "Pentium Pro", "Pentium Pro", "Pentium II", "Pentium II", "Pentium II",
        "Pentium II", "Celeron", "Pentium III", "Pentium III", "Pentium M",
        "Pentium III", "Pentium III", 0, "Pentium M", 0, 0 };
    unsigned long mx, fm;
    short fam, mod, i, k;
    mx = cpu_leaf(0, r);
    if (!mx && !(cq[4] & 0x200000UL))
        return 0;
    for (i = 0; i < 4; i++) {           /* EBX EDX ECX                    */
        v[i] = r[4 + i]; v[4 + i] = r[12 + i]; v[8 + i] = r[8 + i];
    }
    v[12] = 0;
    cpu_leaf(1, r);
    fm = *(unsigned long *)r;
    fam = (short)(fm >> 8) & 15;
    mod = (short)(fm >> 4) & 15;
    if (fam == 15)
        fam += (short)(fm >> 20) & 0xFF;
    if (fam == 6 || fam >= 15)
        mod += (short)((fm >> 12) & 0xF0);
    *fpu = (r[12] & 1) != 0;            /* EDX Bit 0: FPU eingebaut       */
    if (cpu_leaf(0x80000000UL, r) >= 0x80000004UL) {
        for (k = 0; k < 3; k++) {
            cpu_leaf(0x80000002UL + k, r);
            for (i = 0; i < 16; i++)
                r[16 + k * 16 + i] = r[i];
        }
        r[64] = 0;
        for (i = 16; r[i] == ' '; i++)
            ;
        if (r[i]) {
            cat(s, r + i);
            return 1;
        }
    }
    if (v[0] == 'G' && v[4] == 'i' && v[8] == 'n') {           /* GenuineIntel           */
        cat(s, fam == 4 ? "Intel 486" : fam == 5 ? (mod >= 4 ? "Pentium MMX" : "Pentium") :
               fam == 6 && mod < 16 && intel6[mod] ? intel6[mod] :
               fam == 6 ? "Intel P6" : fam >= 15 ? "Pentium 4" : "Intel");
    } else if (v[0] == 'A' && v[4] == 'e' && v[5] == 'n') {    /* AuthenticAMD           */
        cat(s, fam == 4 ? "AMD 486/5x86" : fam == 5 ? (mod < 4 ? "AMD K5" : mod < 8 ? "AMD K6" :
               mod == 8 ? "AMD K6-2" : "AMD K6-III") : fam == 6 ? "AMD Athlon" : "AMD");
    } else if (v[0] == 'C' && v[1] == 'y' && v[5] == 'I') {    /* CyrixInstead           */
        cat(s, fam == 4 ? "Cyrix 5x86" : fam == 5 ? "Cyrix 6x86" : "Cyrix 6x86MX/MII");
    } else {
        cat(s, v);
    }
    cat(s, " (Familie ");
    catn(s, fam);
    cat(s, ", Modell ");
    catn(s, mod);
    cat(s, ")");
    return 1;
}
#endif

static char *line(void)
{
    ln[nl][0] = 0;
    return ln[nl++];
}

static void collect(void)
{
    static DWORD fr[2];
    char *s;
    WORD v = DosGetVersion(), i, n = 0, box = 0;
    DWORD sec = 0;
    short d;
    nl = 0;
    s = line();
    cat(s, "AT-DOS " ATDOS_VER);           /* "6.6" statt "6.60"   */
    (void)v;
    cat(s, "  (Build " ATDOS_BUILD ", " ATDOS_REV ", " ATDOS_DATE ")");
    /* nur einmal: Prozessor und BIOS aendern sich nicht, und der Kernel
       sucht dafuer jedes Mal das ganze BIOS-ROM ab - auf dem 386DX/40
       0,2 s alle 2 s, auch im Hintergrund (vom Nutzer gemeldet) */
    if (!si_ok) {
        DosSysInfo(&si);
        si_ok = 1;
    }
    s = line();
    cat(s, "Prozessor: ");
#ifdef CPU386
    {
        int fe = 0;
        if (si.cpu >= 4 && cpu_name(s, &fe)) {
            cat(s, fe ? ", FPU eingebaut" : si.fpu ? ", Koprozessor" : ", ohne FPU");
            goto cpu_done;
        }
    }
#endif
    cat(s, si.cpu >= 4 ? "80486 oder neuer" : si.cpu >= 3 ? T386 : "80286");
    /* ab dem 486 sitzt die FPU im Prozessor (486DX) - nur 486SX + 487 nicht */
    cat(s, si.fpu == 0 ? ", kein Koprozessor" : si.cpu >= 4 ? ", FPU eingebaut" :
           si.fpu == 1 ? ", Koprozessor 287" :
           si.cpu < 3 ? ", Koprozessor 287XL" : ", Koprozessor 387");  /* 387-Befehle am 286 */
#ifdef CPU386
cpu_done:
#endif
    DosMemInfo(&mi);
    s = line();
    cat(s, "Arbeitsspeicher: ");
    catn(s, mi.total_kb32);
    cat(s, " KB, frei ");
    catn(s, mi.free_kb32);
    cat(s, " KB");
    /* der Cache waechst in den freien Speicher und gibt ihn bei Bedarf
       zurueck - "frei 0 KB" allein sieht nach vollem Speicher aus (MEM
       nennt es "Verfuegbar") */
    if (!DosCacheInfo(&ci) && ci.max_kb > ci.min_kb && ci.kb > ci.min_kb) {
        cat(s, ", verf\xFCgbar ");
        catn(s, mi.free_kb32 + ci.kb - ci.min_kb);
        cat(s, " KB");
    }
    s = line();
    if (mi.swap_kb) {
        cat(s, "Auslagerungsdatei: ");
        catn(s, mi.swap_kb);
        cat(s, " KB, belegt ");
        catn(s, mi.swapped_kb);
        cat(s, " KB");
    } else
        cat(s, "Auslagerungsdatei: keine");
    if (mi.box_kb) {
        s = line();
        cat(s, "DOS-Boxen: ");
        catn(s, mi.box_kb);
        cat(s, " KB");
    }
    for (i = 0; i < 96; i++) {
        if (FAPI_FAILED(DosProc(PROC_INFO2, i, &pr)))
            break;
        if (!pr.p.state)
            continue;
        if (pr.p.kind != 3)             /* Threads zaehlen zum Programm   */
            n++;
        if (pr.p.kind == 1 || pr.p.kind == 2)   /* laufend, geparkt       */
            box++;
        if (pr.p.flags & PROC_SELF)
            sec = pr.now;
    }
    s = line();
    cat(s, "Laufende Programme: ");
    catn(s, n);
    if (box) {
        cat(s, " (davon DOS-Boxen ");
        catn(s, box);
        cat(s, ")");
    }
    {                                           /* Takte -> Minuten     */
        WORD min = 0;
        while (sec >= 6000UL) { sec -= 6000UL; min++; }
        s = line();
        cat(s, "Laufzeit: ");
        if (min >= 60) {
            catn(s, min / 60);
            cat(s, " Std. ");
        }
        catn(s, min % 60);
        cat(s, " Min.");
    }
    s = line();
    cat(s, "Bildschirm: ");
    catn(s, GuiGetSystemMetrics(SM_CXSCREEN));
    cat(s, " \xD7 ");
    catn(s, GuiGetSystemMetrics(SM_CYSCREEN));
    {                                   /* Farbtiefe wie CONTROL        */
        short bp = GuiGetDeviceCaps(0, 12); /* BITSPIXEL                    */
        cat(s, bp >= 32 ? " Punkte, True Color (32 Bit)" :
               bp >= 24 ? " Punkte, True Color (24 Bit)" :
               bp >= 16 ? " Punkte, High Color (16 Bit)" :
               bp >= 8 ? " Punkte, 256 Farben" : " Punkte, 16 Farben");
    }
    s = line();
    cat(s, "BIOS: ");
    si.bios_name[63] = 0;                 /* ganz, das Fenster passt sich an */
    {
        static char a[64];
        GuiOemToAnsi(si.bios_name, a);
        cat(s, a);
    }
    s = line();
    cat(s, "BIOS-Datum: ");
    si.bios_date[8] = 0;
    cat(s, si.bios_date);
    d = DosQCurDisk();
    s = line();
    cat(s, "Laufwerk ");
    {
        char t[3];
        t[0] = (char)('A' + d); t[1] = ':'; t[2] = 0;
        cat(s, t);
    }
    if (!FAPI_FAILED(DosFreeSpaceKB(d, fr))) {
        cat(s, " frei: ");
        catn(s, fr[1]);
        cat(s, " KB");
    }
}

static long mainproc(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    short i;
    switch (m) {
    case WM_CREATE:
        GuiSetTimer(h, 1, 2000);
        return 0;
    case WM_TIMER: {                    /* nur geaenderte Zeilen neu - das
                                           ganze Fenster blinkte auf dem 386 */
        static char old[12][96];
        short on = nl, k;
        RECT r;
        if (GuiIsIconic(h))             /* als Symbol sieht man nichts   */
            return 0;
        for (i = 0; i < nl; i++)
            for (k = 0; (old[i][k] = ln[i][k]) != 0; k++)
                ;
        collect();
        GuiGetClientRect(h, &r);
        for (i = 0; i < nl || i < on; i++) {
            for (k = 0; i < nl && i < on && ln[i][k] == old[i][k] && ln[i][k]; k++)
                ;
            if (i < nl && i < on && ln[i][k] == old[i][k])
                continue;               /* gleich                        */
            r.top = 8 + i * 18;
            r.bottom = r.top + 18;
            GuiInvalidateRect(h, &r, 1);
        }
        return 0;
    }
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiSetBkMode(dc, TRANSPARENT);
        for (i = 0; i < nl; i++)
            GuiTextOut(dc, 10, 8 + i * 18, ln[i], -1);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiKillTimer(h, 1);
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    if (!GuiInit("SYSINFO")) {
        puts("SYSINFO l\x84uft nur in der Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    collect();
    GuiRegisterClass("SysInfo", mainproc, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    hmain = GuiCreateWindow(0, "SysInfo", "Systeminfo", WS_OVERLAPPEDWINDOW, 60, 60, 520,
                            8 + 18 * 12 + 50, 0, 0, 0);
    {   /* Breite nach der laengsten Zeile (vom Nutzer gemeldet, 17.12.2026:
           "verfuegbar 251.872" ohne KB abgeschnitten); Reserve fuer
           wachsende Zahlen, hoechstens der Bildschirm */
        HDC dc = GuiGetDC(hmain);
        short i, w = 0, cx, sw = GuiGetSystemMetrics(SM_CXSCREEN);
        for (i = 0; i < nl; i++) {
            short t = (short)LOWORD(GuiGetTextExtent(dc, ln[i], -1));
            if (t > w)
                w = t;
        }
        GuiReleaseDC(hmain, dc);
        cx = w + 20 + 64 + 2 * 4;
        if (cx < 520)
            cx = 520;
        if (cx > sw - 60)
            cx = sw - 60;
        GuiMoveWindow(hmain, 60, 60, cx, 8 + 18 * 12 + 50, 0);
    }
    GuiShowWindow(hmain, SW_SHOWNORMAL);
    GuiUpdateWindow(hmain);
    GuiRun();
    GuiTerm();
    DosExit(0);
}

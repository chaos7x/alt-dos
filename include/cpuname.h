/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Prozessorname aus CPUID (17.12.2026 in SYSINFO, seit 26.12.2026 gemeinsam
 * mit dem Info-Fenster der Oberflaeche und MSD, Wunsch des Nutzers): der
 * Pentium III hiess sonst "486 oder neuer".
 *
 *   static struct cpuname cn;
 *   if (cpu >= 4 && cpu_name(&cn, kurz)) ... cn.s ...
 *
 * Nur ab dem 386 rufen (32-Bit-Register), auf 5.x also hinter #ifdef
 * CPU386. CPUID ist in Ring 3 erlaubt; ob es ihn gibt, zeigt das ID-Bit
 * (21) in EFLAGS - den meisten 486 fehlt er. Geht in jedem Speichermodell
 * und auch mit SS != DS (GUI.EXE).
 */
#ifndef CPUNAME_H
#define CPUNAME_H

struct cpuname {
    char  s[52];                /* Name                                   */
    short marke;                /* 1 = Markenname des Prozessors selbst   */
    short fam, mod;             /* Familie und Modell                     */
    short fpu;                  /* FPU eingebaut                          */
};

/* Blatt leaf -> r = EAX, EBX, ECX, EDX; 0 = kein CPUID */
static short cpu_leaf(unsigned long leaf, unsigned long *r)
{
#ifdef __GNUC__                         /* 7.x, 32 Bit                    */
    unsigned long a, b;
    __asm__("pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl;"
            "pushfl; popl %0; pushl %1; popfl" : "=&r"(a), "=&r"(b) : : "cc");
    if (!((a ^ b) & 0x200000UL))
        return 0;
    __asm__(".byte 0x0F, 0xA2" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
    return 1;
#else
    unsigned long q[4];
    short ok = 0, i;
    q[0] = leaf;
    __asm {
        .386
        pushad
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
        test    eax, 200000h
        jz      kein
        mov     eax, dword ptr q
        db      0Fh, 0A2h       ; CPUID (Pentium-Befehl)
        mov     dword ptr q, eax
        mov     dword ptr q+4, ebx
        mov     dword ptr q+8, ecx
        mov     dword ptr q+12, edx
        mov     ok, 1
    kein:
        popad
    }
    for (i = 0; i < 4; i++)
        r[i] = q[i];
    return ok;
#endif
}

/* Name nach Hersteller, Familie und Modell, wenn der Prozessor selbst
   keinen nennt; 0 = Hersteller unbekannt */
static const char *cpu_tab(const char *v, short fam, short mod)
{
    if (v[0] == 'G' && v[4] == 'i' && v[8] == 'n') {    /* GenuineIntel   */
        if (fam == 4)
            return "Intel 486";
        if (fam == 5)
            return mod >= 4 ? "Pentium MMX" : "Pentium";
        if (fam >= 15)
            return "Pentium 4";
        if (fam != 6)
            return "Intel";
        if (mod < 2)
            return "Pentium Pro";
        if (mod < 6)
            return "Pentium II";
        if (mod == 6)
            return "Celeron";
        if (mod == 9 || mod == 13)
            return "Pentium M";
        return mod < 12 ? "Pentium III" : "Intel P6";
    }
    if (v[0] == 'A' && v[4] == 'e' && v[5] == 'n') {    /* AuthenticAMD   */
        if (fam == 4)
            return "AMD 486/5x86";
        if (fam == 5)
            return mod < 4 ? "AMD K5" : mod < 8 ? "AMD K6" : mod == 8 ? "AMD K6-2" : "AMD K6-III";
        return fam == 6 ? "AMD Athlon" : "AMD";
    }
    if (v[0] == 'C' && v[1] == 'y' && v[5] == 'I')      /* CyrixInstead   */
        return fam == 4 ? "Cyrix 5x86" : fam == 5 ? "Cyrix 6x86" : "Cyrix 6x86MX/MII";
    return 0;
}

/* Name nach c->s: Markenname (ab Pentium 4/Athlon), sonst aus der Tabelle.
   kurz = 1: Markenname ohne "(R)", "(TM)" und Takt. 0 = kein CPUID */
static short cpu_name(struct cpuname *c, short kurz)
{
    static unsigned long r[4];
    static char v[52];
    const char *p;
    short i, k;
    if (!cpu_leaf(0, r))
        return 0;
    for (i = 0; i < 4; i++) {           /* EBX EDX ECX                    */
        v[i] = ((char *)r)[4 + i];
        v[4 + i] = ((char *)r)[12 + i];
        v[8 + i] = ((char *)r)[8 + i];
    }
    v[12] = 0;
    cpu_leaf(1, r);
    c->fam = (short)(r[0] >> 8) & 15;
    c->mod = (short)(r[0] >> 4) & 15;
    if (c->fam == 6 || c->fam == 15)
        c->mod += (short)(r[0] >> 12) & 0xF0;
    if (c->fam == 15)
        c->fam += (short)(r[0] >> 20) & 0xFF;
    c->fpu = (short)r[3] & 1;
    c->marke = 0;
    p = cpu_tab(v, c->fam, c->mod);
    if (!p)
        p = v;
    for (i = 0; (c->s[i] = p[i]) != 0; i++)
        ;
    cpu_leaf(0x80000000UL, r);
    if (r[0] < 0x80000004UL || r[0] > 0x8000FFFFUL)
        return 1;
    for (k = 0; k < 3; k++) {
        cpu_leaf(0x80000002UL + k, r);
        for (i = 0; i < 16; i++)
            v[k * 16 + i] = ((char *)r)[i];
    }
    v[48] = 0;
    for (p = v; *p == ' '; p++)
        ;
    if (!*p)
        return 1;
    c->marke = 1;
    for (i = 0; *p; p++) {
        if (kurz) {
            if (*p == '(' && (p[2] == ')' || p[3] == ')')) {    /* (R) (TM) */
                p += p[2] == ')' ? 2 : 3;
                continue;
            }
            if (*p == ' ' && (p[1] == ' ' || p[1] == '@' || !p[1] ||
                              (p[1] == 'C' && p[2] == 'P' && p[3] == 'U' &&
                               p[4] == ' ' && (p[5] == '@' || p[5] == ' '))))
                if (p[1] == ' ')
                    continue;
                else
                    break;
        }
        c->s[i++] = *p;
    }
    c->s[i] = 0;
    return 1;
}
#endif

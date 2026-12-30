/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOSBOX.EXE: ein Rechner fuer DOS-Programme, als ganz normales
 * Programm (wie NTVDM). Darin laeuft das DOS der 6.x, ATDOSCM.SYS, samt
 * BOXSHELL und COMMAND.COM unveraendert.
 *
 * Ein Thread fuehrt den Prozessor (NK_VCPU) und bildet dabei alles nach, was
 * herauskommt. Der zweite wartet auf Tasten und den naechsten Takt und holt
 * den ersten dann heraus; gerechnet wird nur im ersten, Sperren gibt es keine. */
#include "box.h"

#define EMS_SEG 0xF060                  /* dort sucht man EMMXXXX0 */
#define CM_SEG  0x70                    /* hierher laedt ein DOS seinen Kern */

struct nk_vcpu *cpu;
u8 *volatile box_mem;
int32_t con;
u8 sys_drive, box_mouse;
char box_args[FAPI_ARGLEN];
int box_redir;

static int32_t ev_cpu, ev_done;         /* Wecker -> Prozessor, Prozessor -> Wecker */
static volatile int wake_ms = 50;       /* so lange darf der Wecker schlafen */
static u8 asleep;                       /* in box_sleep */
void box_full(int on)
{
    struct nk_coninfo i;
    memset(&i, 0, sizeof i);
    i.flags = on ? NKC_FULL | NKC_RAW | (box_mouse ? NKC_MOUSE : 0) : 0;
    nk3(NK_CON_SET, con, &i, NKC_SET_FULL);
}
static int32_t box_conset(unsigned what, u32 flags)
{
    struct nk_coninfo i;
    memset(&i, 0, sizeof i);
    i.flags = flags;
    return nk3(NK_CON_SET, con, &i, what);
}

uint64_t box_us64(void)
{
    uint64_t t;
    nk1(NK_CLOCK, &t);
    return t;
}
u32 box_us(void) { return (u32)box_us64(); }

void box_exit(unsigned rc)
{
    vdd_flush();
    scr_update(1);
    box_conset(NKC_SET_FULL, 0);
    scr_leave();
    snd_end();
    DosExit(rc);
}

int vec_def(unsigned n)
{
    return M16(0, n * 4 + 2) == VBIOS && M16(0, n * 4) == (n == 8 ? 0x400 : n * 4);
}

void box_int(unsigned n)
{
    u32 sp = cpu->esp;
    M16(cpu->ss, sp - 2) = (u16)cpu->eflags;
    M16(cpu->ss, sp - 4) = (u16)cpu->cs;
    M16(cpu->ss, sp - 6) = (u16)cpu->eip;
    cpu->esp = (sp & 0xFFFF0000UL) | ((sp - 6) & 0xFFFF);
    cpu->eip = M16(0, n * 4);
    cpu->cs = M16(0, n * 4 + 2);
    cpu->eflags &= ~(FL_IF | 0x100);
}

static volatile u8 woken;

void box_wantirq(void)
{
    if (!woken)
        cpu->kick = NKVK_IRQ;
    if (woken)                          /* gerade dazwischengekommen */
        cpu->kick = NKVK_NOW;
}

/* --- Wecker ------------------------------------------------------------- */

static void waker(void *arg)
{
    int32_t w[1] = { con };
    (void)arg;
    for (;;) {
        nk4(NK_WAIT, w, 1, NKW_ANY, wake_ms);
        woken = 1;
        cpu->kick = NKVK_NOW;
        nk1(NK_SIGNAL, ev_cpu);
        nk_wait1(ev_done, NK_FOREVER);  /* bis box_poll alles geholt hat */
    }
}

/* Die Meldung des Weckers abholen: Tasten lesen, Zeit fortschreiben */
void box_poll(void)
{
    static u16 k[32];
    static u32 shown;
    static u8 held;
    u32 now;
    int n, got = 0;
    if (!woken)
        return;
    woken = 0;
    cpu->kick = 0;
    nk_wait1(ev_cpu, 0);
    while (kbd_room() && !nk_wait1(con, 0) &&
           (n = nk4(NK_READ, con, k, 4, 0)) == 4) {
        got = 1;
        if (k[1] & NKC_M_IS) {
            mou_event((signed char)k[0], (signed char)(k[0] >> 8), k[1] >> 12 & 7,
                      -((int)((k[1] >> 8 & 15) ^ 8) - 8));
            continue;
        }
        if (k[0] == NKK_BREAK)
            k[0] = 0x2E03;              /* Strg+C: Sache des DOS */
        else if (k[0] == NKK_ALT)
            k[0] = 0;
        else if (k[0] >= 0x100)
            k[0] = (u16)((k[0] & 0xFF) << 8);
        else if (k[0])
            k[0] |= (u16)((k[1] & 0x7F) << 8);
        if ((k[1] & 0x7F) == 0x1D)      /* Strg+Alt+Ende: die Box abbrechen */
            held = (u8)((held & ~1) | !(k[1] >> 8));
        else if ((k[1] & 0x7F) == 0x38)
            held = (u8)((held & ~2) | !(k[1] >> 8) << 1);
        else if ((k[1] & 0x1FF) == (0x80 | 0x4F) && held == 3)
            crash("Strg+Alt+Ende");
        if (k[1]) {                     /* 0: aus einem Fenster, nur das Zeichen */
            if (k[1] & 0x80)
                dev_key(0xE0);
            dev_key((u8)((k[1] & 0x7F) | (k[1] >> 8 ? 0x80 : 0)));
        }
        if (k[0])
            kb_put(k[0]);
    }
    vdd_flush();
    if (snd_tick)
        vdd_tick();
    dev_time();
    now = box_us();                     /* das Bild: 18-mal je Sekunde, Grafik 36-mal */
    if (now - shown >= (gfx_on() ? 26000U : 90000U) || !wake_ms) {
        scr_update(0);
        shown = now;
    }
    if (got)
        asleep = 0;
    wake_ms = dev_next(asleep);
    if (gfx_on() && (unsigned)wake_ms > 27)
        wake_ms = 27;                   /* das Bild kann verdeckt gewesen sein */
    if (snd_tick && (unsigned)wake_ms > 10)
        wake_ms = 10;
    nk1(NK_SIGNAL, ev_done);
}

/* Der Prozessor hat nichts zu tun */
void box_sleep(unsigned ms)
{
    scr_update(0);
    asleep = ms == NK_FOREVER;
    nk_wait1(ev_cpu, ms);
    dev_time();
    box_poll();
    asleep = 0;
}

/* --- Befehle, die der Prozessor nicht selbst kann ----------------------- */

void crash(const char *why)
{
    static char s[] = "\r\nDOS-Programm abgebrochen: ";
    static const char h[] = "0123456789ABCDEF";
    char b[40], *p = b;
    u32 v = cpu->cs << 16 | (cpu->eip & 0xFFFF), at = seg_base(cpu->cs) + cpu->eip;
    int i;
    scr_update(1);
    box_conset(NKC_SET_FULL, 0);
    scr_leave();
    puts(s + 2);
    puts(why);
    *p++ = ' '; *p++ = 'b'; *p++ = 'e'; *p++ = 'i'; *p++ = ' ';
    for (i = 28; i >= 0; i -= 4) {
        *p++ = h[v >> i & 15];
        if (i == 16)
            *p++ = ':';
    }
    *p++ = ' '; *p++ = '(';
    for (i = 0; i < 6; i++) {
        *p++ = h[box_mem[at + i] >> 4];
        *p++ = h[box_mem[at + i] & 15];
        *p++ = i < 5 ? ' ' : ')';
    }
    *p++ = '\n';
    *p = 0;
    puts(b);
    DosExit(255);
}

static u32 in(unsigned p, unsigned w)
{
    u32 v = port_in(p);
    if (w > 1)
        v |= (u32)port_in(p + 1) << 8;
    if (w > 2)
        v |= (u32)port_in(p + 2) << 16 | (u32)port_in(p + 3) << 24;
    return v;
}
static void out(unsigned p, u32 v, unsigned w)
{
    unsigned i;
    for (i = 0; i < w; i++)
        port_out(p + i, (u8)(v >> 8 * i));
}

/* INS, OUTS; rep: CX-mal */
static void strio(int isout, unsigned w, int rep, unsigned seg, int a32)
{
    u32 sb = seg_base(seg), db = seg_base(cpu->es), a;
    u32 n = rep ? (a32 ? cpu->ecx : CX) : 1;
    int d = cpu->eflags & 0x400 ? -(int)w : (int)w;
    for (; n; n--) {
        if (isout) {
            a = 0;
            memcpy(&a, box_mem + sb + (a32 ? cpu->esi : SI), w);
            out(DX, a, w);
            a32 ? (cpu->esi += d) : (SI = (u16)(SI + d));
        } else {
            a = in(DX, w);
            memcpy(box_mem + db + (a32 ? cpu->edi : DI), &a, w);
            a32 ? (cpu->edi += d) : (DI = (u16)(DI + d));
        }
    }
    if (rep) {
        if (a32)
            cpu->ecx = 0;
        else
            CX = 0;
    }
}

static void halt(void)
{
    if (!(cpu->eflags & FL_IF) && !cpu->pm)
        crash("HLT ohne Interrupts");
    u32 t = M32(BDA, 0x6C);             /* der Takt weckt, auch wenn ihn keiner umbog */
    while (!dev_due() && !vdd_cb_due() && M32(BDA, 0x6C) == t)
        box_sleep(1000);
}

static void op(void)
{
    int big = cpu->pm && dpmi_big(cpu->cs);     /* 32-Bit-Code */
    u32 ip = cpu->eip, w = big ? 4 : 2, p, cb = seg_base(cpu->cs);
    unsigned seg = cpu->ds;
    int rep = 0, a32 = big;
    u8 b;

    for (;; ip++) {
        b = box_mem[cb + ip];
        if (b == 0x66)      w = big ? 2 : 4;
        else if (b == 0x67) a32 = !big;
        else if (b == 0xF2 || b == 0xF3) rep = 1;
        else if (b == 0x2E) seg = cpu->cs;
        else if (b == 0x36) seg = cpu->ss;
        else if (b == 0x3E) seg = cpu->ds;
        else if (b == 0x26) seg = cpu->es;
        else if (b == 0x64) seg = cpu->fs;
        else if (b == 0x65) seg = cpu->gs;
        else if (b != 0xF0) break;
        if (ip - cpu->eip > 12)
            crash("ung\x81ltiger Befehl");
    }
    p = box_mem[cb + ip + 1];
    switch (b) {
    case 0x63:                          /* ARPL: die Eing\x84nge des BIOS */
        if (cpu->pm || (cpu->cs != VBIOS && cpu->cs != EMS_SEG))
            break;
        cpu->eip = ip + 2;
        if (cpu->cs == EMS_SEG) {       /* INT 67h, F060:0020 */
            if (!vdd_int(0x67, 0))
                AH = 0x80;
            return;
        }
        if (ip == XMS_STUB) {
            xms();
            return;
        }
        if (ip == EMS_RET) {
            vdd_int(0xE6, 0);
            return;
        }
        if (ip == CB_RET) {
            vdd_cb_ret();
            return;
        }
        if (p > 0xE0 && dpmi_stub(ip))
            return;
        if (p == 0x1C && dpmi_rmint(p))
            return;
        svc_cf = svc_zf = 0xFF;
        p == 0xE0 ? box_call() : bios_int(p);
        /* die Flags des Aufrufers liegen auf dem Stapel, IRET folgt */
        if (svc_cf != 0xFF)
            M16(cpu->ss, cpu->esp + 4) = (u16)((M16(cpu->ss, cpu->esp + 4) & ~FL_CF) |
                                               (svc_cf ? FL_CF : 0));
        if (svc_zf != 0xFF)
            M16(cpu->ss, cpu->esp + 4) = (u16)((M16(cpu->ss, cpu->esp + 4) & ~FL_ZF) |
                                               (svc_zf ? FL_ZF : 0));
        return;
    case 0xF4:
        cpu->eip = ip + 1;
        halt();
        return;
    case 0xE4: AL = port_in(p); ip++; goto done;
    case 0xE6: port_out(p, AL); ip++; goto done;
    case 0xEC: AL = port_in(DX); goto done;
    case 0xEE: port_out(DX, AL); goto done;
    case 0xE5: ip++; goto inw;
    case 0xED: p = DX;
    inw:
        if (w == 2)
            AX = (u16)in(p, 2);
        else
            cpu->eax = in(p, 4);
        goto done;
    case 0xE7: ip++; out(p, cpu->eax, w); goto done;
    case 0xEF: out(DX, cpu->eax, w); goto done;
    case 0x6C: strio(0, 1, rep, seg, a32); goto done;
    case 0x6D: strio(0, w, rep, seg, a32); goto done;
    case 0x6E: strio(1, 1, rep, seg, a32); goto done;
    case 0x6F: strio(1, w, rep, seg, a32); goto done;
    case 0x0F:
        if (p >= 0x20 && p < 0x24 && (seg = box_mem[cb + ip + 2]) >= 0xC0) {
            u32 *const r[8] = { &cpu->eax, &cpu->ecx, &cpu->edx, &cpu->ebx,
                                &cpu->esp, &cpu->ebp, &cpu->esi, &cpu->edi };
            ip += 2;                    /* MOV mit CRn, DRn: feste Werte */
            if (!(p & 2))
                *r[seg & 7] = p == 0x21 ? ((seg & 0x38) == 0x30 ? 0xFFFF0FF0 :
                                           (seg & 0x38) == 0x38 ? 0x400 : 0) :
                              seg & 0x38 ? 0 : cpu->pm ? 0x80000011 : 0x11;
            goto done;
        }
        if (p == 0x06 || p == 0x08 || p == 0x09) {  /* CLTS, INVD, WBINVD */
            ip++;
            goto done;
        }
        break;
    done:
        cpu->eip = big ? ip + 1 : (ip + 1) & 0xFFFF;
        return;
    }
    if (cpu->pm) {
        dpmi_fault();
        return;
    }
    if (insn_esc())
        return;
    if (vec_def(6))
        crash("ung\x81ltiger Befehl");
    box_int(6);                         /* wie die CPU: Sache des Programms */
}

/* --- Start -------------------------------------------------------------- */

static int load(const char *name, u32 at, u32 max)
{
    char p[40];
    unsigned h, n, got = 0;
    p[0] = (char)('A' + sys_drive);
    memcpy(p + 1, ":\\DOS\\MDOS\\", 11);
    memcpy(p + 12, name, lib_len(name) + 1);
    h = DosOpen(p);
    if (FAPI_FAILED(h))
        return 0;
    while (got < max && !FAPI_FAILED(n = DosRead(h, box_mem + at + got, max - got)) && n)
        got += n;
    DosClose(h);
    return (int)got;
}

/* DOSBOX "C:\\Langer Name\\PROG.EXE" Argumente -> kurzer Pfad; ohne: COMMAND */
static void get_args(void)
{
    static char a[FAPI_ARGLEN];
    char *p = a, *e;
    unsigned l;
    DosGetArgs(a);
    while (*p == ' ')
        p++;
    if (*p != '"') {
        memcpy(box_args, p, lib_len(p) + 1);
        return;
    }
    for (e = ++p; *e && *e != '"'; e++)
        ;
    if (*e)
        *e++ = 0;
    path_short(p, box_args, sizeof box_args);
    l = lib_len(box_args);
    if (l + lib_len(e) < sizeof box_args)
        memcpy(box_args + l, e, lib_len(e) + 1);
}

void main(void)
{
    static u32 stack[1024];
    struct nk_fileinfo fi;
    char v[80];
    int32_t r = nk1(NK_VCPU, NKVC_NEW);
    unsigned i;

    if (r < 0) {
        puts("DOS-Box: kein Speicher frei.\n");
        DosExit(255);
    }
    cpu = (struct nk_vcpu *)r;
    box_mem = 0;
    con = lib_con();
    if (con < 0)
        DosExit(255);
    get_args();
    for (i = 0; i < 3; i++)
        if (!nk2(NK_FILEINFO, i, &fi) && fi.kind != NKH_CONSOLE)
            box_redir |= 1 << i;
    sys_drive = 2;
    if (!FAPI_FAILED(DosGetEnv("COMSPEC", v, sizeof v)) && v[1] == ':')
        sys_drive = (u8)(lib_up(v[0]) - 'A');
    dem_box_init(0);
    i = box_ini(640);
    mem_init();
    bios_init(i);
    dpmi_init();
    vdd_init();
    dev_init();
    if (load("ATDOSCM.SYS", CM_SEG << 4, 0xFE00) < 512) {
        puts("DOS-Box: \\DOS\\MDOS\\ATDOSCM.SYS fehlt.\n");
        DosExit(1);
    }
    cpu->cs = cpu->ds = cpu->es = cpu->ss = CM_SEG;
    cpu->esp = 0xFFFE;
    cpu->eflags = FL_IF;
    ev_cpu = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    ev_done = nk2(NK_CREATE, NKO_EVENT_AUTO, 0);
    if (box_conset(NKC_SET_FULL, NKC_FULL | NKC_RAW)) {
        puts("DOS-Box: der Bildschirm ist belegt.\n");
        DosExit(1);
    }
    scr_update(1);
    nk4(NK_THREAD_START, waker, stack + 1024, 0, 9);

    for (;;) {
        dev_irqs();
        r = nk1(NK_VCPU, NKVC_RUN);
        if (cpu->bank_hit)
            vga_sync();
        if (r == NKVX_OP) {
            if (!cpu->pm || !dpmi_trap())
                op();
        } else if (r == NKVX_PAGE) {
            if (cpu->pm && cpu->addr - 0xA0000 >= 0x10000)
                dpmi_page();
            else if (!insn_page())
                crash("Speicherzugriff");
        }
        else if (r < 0)
            crash("Fehler im Kernel");
        else if (r == NKVX_FPU)
            cpu->pm ? dpmi_fpu() : box_int(0x75);
        if (cpu->kick == NKVK_IRQ)
            cpu->kick = 0;
        if (snd_tick == 2)
            vdd_tick();
        box_poll();
    }
}

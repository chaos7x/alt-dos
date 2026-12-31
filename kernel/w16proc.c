/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.9 - Win16-Programme in einem eigenen Prozess (KTEXT4,
 * FAPI_SEGCTL SEG_SPLIT, docs/GUI-WIN16.md "Zwei Prozesse").
 *
 * G ist der Prozess der Oberflaeche (GUI.EXE samt WIN16.DLL: Lader, KERNEL,
 * USER, GDI, INT 21h), W ein zweiter Prozess (W16PROC.EXE), in dem nur der
 * Code der Win16-Programme und ihrer DLLs laeuft. Beide haben dieselbe
 * Selektornummer fuer dasselbe Segment, aber jeder seine eigene LDT:
 *
 *               in G                          in W
 *   Code des Programms   Daten, nur lesen (F0h)        Code (FAh)
 *   Code der GUI         Code (FAh)                    Fuellung aus CDh
 *   Daten                wie gehabt                    Alias, erst bei Bedarf;
 *                                                      eigene der GUI nur lesen
 *
 * Der Programmbereich (segpg.c) ist fuer alle Prozesse derselbe, ein
 * Deskriptor gilt also auch in der anderen LDT. Uebergaenge brauchen keine
 * Aenderung an den Programmen und fast keine an der GUI:
 *   - W ruft eine Funktion: der Fernaufruf landet auf einem CDh der
 *     Fuellung, INT CDh gibt #GP. Der Kernel reicht die Register an G weiter,
 *     der dort am selben CS:IP die echte Funktion ausfuehrt - auf dem Stapel
 *     des Programms, also ohne Argumente zu kopieren.
 *   - G kehrt zurueck oder ruft eine Fensterprozedur: RETF/IRET/CALL/JMP in
 *     ein Segment, das bei ihm Daten sind, gibt #GP(Selektor). Der Kernel
 *     bildet den Sprung nach und reicht die Register an W weiter.
 *   - INT 21h, #NP, Schutzverletzungen in W: wie bisher an die Handler der
 *     GUI, nur eben in G.
 * Es laeuft immer nur einer von beiden, wie bei Windows 3.1. Ein Taskwechsel
 * je Uebergang (TSS, CR3, TLB) waere dafuer verschenkt: G legt nur die LDT
 * von W an und laeuft selbst im Programm weiter (x_in), der Rahmen bleibt,
 * wo er ist. Erst wenn ein Programm lange rechnet, wird daraus ein zweiter
 * Ablauf: nach zwei Takten uebernimmt der Task W die Register, und G macht
 * in seiner Hauptschleife weiter (x_late).
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "../include/drv.h"
#include "task.h"
#include "k2.h"                         /* KTEXT4, k2.h zuletzt           */
#include "v86int.h"

extern int current;
int __far kf_ldt_need(int t, unsigned n);
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);
void __far kf_switch_to(int t);         /* kernel.c: gleich zu Task t     */
void __far kf_xsched(void);
extern volatile unsigned char resched_req;
extern unsigned long slice_start;
void __far kf_task_end(int t);
unsigned __far ne_r3int(int t, void *fv);
unsigned __far ne_r3sel(int t, void *fv, unsigned sel);

/* Register eines Rahmens: GS, FS (start.asm .pm, unter ES), dann struct
   v86_frame bis SS (die V86-Felder dahinter gibt es aus Ring 3 nicht) */
#define XRW     ((unsigned)(4 + (unsigned)&((struct v86_frame *)0)->r.es) / 2)
#define XR(f)   ((unsigned short *)(f) - 2)
#define XF(p)   ((struct v86_frame *)((p) + 2))
#define FGS(f)  (((unsigned short *)(f))[-2])
#define FFS(f)  (((unsigned short *)(f))[-1])
#define X_EV    0x58500000UL            /* ProcBlock-Ereignis             */
#define XINT    0xCD
#define XERR    ((XINT << 3) | 2)
#define XWAIT   2                       /* Takte, die G auf W wartet      */

signed char x_g = -1, x_w = -1;         /* Prozesse, -1 = keiner          */
unsigned char x_kill;                   /* W: Programm abbrechen          */
static signed char x_to;                /* x_b ist fuer 1 G, 2 W, 0 leer  */
static unsigned char x_hom;              /* x_home gilt                    */
unsigned char x_late;                   /* G laeuft, waehrend W rechnet   */
unsigned char x_pk;                     /* geparkt in x_pb: x_to dafuer    */
static unsigned short x_pb[XRW], x_pip[2];
unsigned char x_in;                     /* G laeuft im Programm: LDT von W */
unsigned char x_aus, x_frist, x_tk;     /* herausholen, darf, Takte   */
unsigned x_own;                  /* erster LDT-Platz der Programme */
static unsigned short x_b[XRW], x_home[XRW];    /* unterwegs; W selbst    */
static struct desc x_ld[2];             /* eigene Plaetze 0/1 von W       */
struct fapi_split x_p;                  /* Angaben der GUI                */
struct fapi_splitstat x_st;
/* fuer den kurzen Weg x_fast (start.asm): G, LDT-Selektoren von G und W, das
   LDT-Feld im TSS von G, letzter Selektor der GUI selbst */
int x_gi = -1;
unsigned x_lg, x_lw, x_ownsel;
static unsigned short x_old[2];
unsigned short __far *x_tldt;
void x_fast(void);
extern unsigned short idt[];            /* kernel.c, 4 Worte je Gate       */
static void x_cli(void);
#pragma aux x_cli = "pushf" "cli" modify exact [];
static void x_popf(void);
#pragma aux x_popf = "popf" modify exact [];
static void x_gate(unsigned off, unsigned sel)
{
    x_cli();
    idt[13 * 4] = off;
    idt[13 * 4 + 1] = sel;
    x_popf();
}

#define IDX(s)      ((unsigned)(s) >> 3)
#define ISCODE(d)   (((d)->access & 0x18) == 0x18)      /* Code der GUI   */
#define ISPROG(d)   (((d)->access & 0x1A) == 0x10)      /* Programmcode   */

/* Bild eines Codesegments der GUI in W: Fuellung oder zum Lesen */
#define ISFILL(d)   (((d)->access & 0x9A) == 0x98)
#define ISVIEW(d)   (((d)->access & 0x1A) == 0x10)

static void xcopy(unsigned short *d, unsigned short *s)
{
    unsigned n = XRW;
    while (n--)
        *d++ = *s++;
}

static void x_lldt(unsigned sel);
#pragma aux x_lldt = "lldt ax" parm [ax] modify exact [];
static void x_go(int in)
{
    x_in = (unsigned char)in;
    TSS(x_g)->ldt = LDT_SEL(in ? x_w : x_g);
    x_lldt(LDT_SEL(in ? x_w : x_g));
}

static void dcopy(struct desc __far *d, struct desc __far *s)
{
    unsigned short __far *a = (unsigned short __far *)d, __far *b = (unsigned short __far *)s;
    a[0] = b[0]; a[1] = b[1]; a[2] = b[2]; a[3] = b[3];
}

/* Platz i von G nach W uebertragen. -> 1 da (auch mit P = 0), 0 leer */
static int x_put(unsigned i)
{
    struct desc __far *g, __far *w;
    if (i >= LDTN(x_g) || !LDT(x_g, i)->access)
        g = 0;
    else
        g = LDT(x_g, i);
    if (i >= LDTN(x_w)) {
        if (!g || !kf_ldt_need(x_w, i + 1))
            return 0;
        g = LDT(x_g, i);                /* kf_ldt_need kann warten        */
        if (x_in && current == x_g)
            x_lldt(LDT_SEL(x_w));       /* neue Grenze                    */
    }
    w = LDT(x_w, i);
    if (!g) {
        w->access = 0;
        w->rsv = 0;
        return 0;
    }
    if (ISCODE(g) && !(g->rsv & 0x40) && !(i < 256 && (x_p.local[i >> 3] & (1 << (i & 7))))) {
        if (ISVIEW(w)) {                /* Programm liest darin (x_view)  */
            dcopy(w, g);
            w->access = (unsigned char)((g->access & 0x80) | 0x71);
        } else {                        /* Fuellung, nur ausfuehrbar       */
            dcopy(w, LDT(x_g, IDX(x_p.fill)));
            w->access = 0xF9;
        }
        w->rsv |= D_ALIAS;
        return 1;
    }
    dcopy(w, g);
    if (ISPROG(g))
        w->access = (unsigned char)((g->access & 0x81) | 0x7A);
    else if (i < x_own && !ISCODE(g))
        w->access &= ~2;                /* DGROUP & Co.: nur lesen        */
    w->rsv |= D_ALIAS;                  /* gehoert W nicht                */
    return 1;
}

/* Deskriptor i des Prozesses t geaendert oder frei: Abbild nachziehen */
void __far x_touch(int t, unsigned i)
{
    if (t == x_g && x_w >= 0 && i < LDTN(x_w) && LDT(x_w, i)->access)
        x_put(i);
}

/* W liest Daten im Codesegment i der GUI (Tabellen der OLE-Objekte, der
   Anfang einer Funktion): statt der Fuellung das echte Segment zeigen, nur
   lesbar. Ein Sprung dorthin gibt dann #GP(Selektor) -> x_wjmp. -> 1 ja */
static int x_view(unsigned i)
{
    struct desc __far *w = LDT(x_w, i), __far *g;
    if (i >= LDTN(x_g) || !ISFILL(w))
        return 0;
    g = LDT(x_g, i);
    if (!ISCODE(g) || !(g->access & 0x80))
        return 0;
    dcopy(w, g);
    w->access = 0xF1;
    w->rsv |= D_ALIAS;
    return 1;
}

/* Selektor s in W ladbar? 1 ja, 0 nein, 2 = P 0 */
static int x_sel(unsigned s)
{
    unsigned i = IDX(s);
    struct desc __far *w;
    if (!(s & 4))
        return !(s & ~3u);
    if (i >= LDTN(x_w) || !(w = LDT(x_w, i))->access)
        if (!x_put(i))
            return 0;
    if (ISFILL(LDT(x_w, i)) && !x_view(i))
        return 0;
    return LDT(x_w, i)->access & 0x80 ? 1 : 2;
}

/* den anderen wecken und warten, bis x_b fuer mich (me) da ist */
static void x_ready(int t)
{
    if (task[t].state == T_BLOCK && task[t].block_id == (X_EV | (unsigned)t)) {
        task[t].block_rc = 0;
        task[t].state = T_READY;
    }
}

/* -> 1 x_b ist fuer mich, 0 Frist um bzw. der andere ist weg */
static int x_wait(int me, unsigned char who, unsigned frist)
{
    unsigned long e = frist ? get_ticks() + frist : 0;
    int o;
    while (x_to != who) {
        o = who == 1 ? x_w : x_g;
        if (o < 0 || (e && get_ticks() >= e))
            return 0;
        task[me].block_id = X_EV | (unsigned)me;
        task[me].block_until = e;
        task[me].state = T_BLOCK;
        /* der andere ist dran, ohne die Runde des Schedulers - ausser die
           Zeitscheibe ist um */
        if (task[o].state != T_READY || resched_req || get_ticks() - slice_start >= 5)
            kf_xsched();
        else
            kf_switch_to(o);
        irq_off();
    }
    return 1;
}

/* ---- W ---------------------------------------------------------------- */
/* Rahmen f fuer W aus x_b laden bzw. auf Neues warten */
static unsigned x_wget(struct v86_frame *f)
{
    if (!x_wait(x_w >= 0 ? x_w : current, 2, 0)) {
        xcopy(XR(f), x_home);           /* GUI weg: W16PROC beendet sich  */
        f->r.eip = (unsigned)f->r.eip + 2;
        return 0;
    }
    x_to = 0;
    xcopy(XR(f), x_b);
    return 0;
}

static unsigned x_enter(struct v86_frame *f);
static int x_wjmp(struct v86_frame *f, unsigned i);
static unsigned x_main(struct v86_frame *f, unsigned why);
static unsigned x_wtrap(struct v86_frame *f)
{
    unsigned s = (unsigned)f->err, i = s >> 3;
    if (f->vec == 14 && swap_pf())
        return 0;
    if ((f->vec == 13 || f->vec == 12) && (s & 6) == 4 && i < LDTN(x_g)) {
        /* Selektor hier noch unbekannt: Abbild anlegen, Befehl noch einmal */
        if (i >= LDTN(x_w) || !LDT(x_w, i)->access) {
            if (x_put(i)) {
                x_st.lazy++;
                return 0;
            }
        } else if (f->vec == 13) {
            if (x_view(i))
                return 0;
            x_wjmp(f, i);               /* danach wie INT CDh             */
        }
    }
    if (x_in && current == x_g) {
        x_go(0);
        i = IDX(f->r.ss);
        if (i < x_own)                  /* war auf dem Stapel der GUI      */
            LDT(x_w, i)->access &= ~2;
        if (x_aus == 2) {               /* rechnet zu lange: W uebernimmt  */
            x_aus = 0;
            xcopy(x_b, XR(f));
            XF(x_b)->r.eip = x_pip[0];
            XF(x_b)->r.cs = x_pip[1];
            x_to = 2;
            x_ready(x_w);
            return x_main(f, 1);
        }
        x_st.calls++;
        return x_enter(f);
    }
    if (!x_hom) {                       /* W16PROC meldet sich             */
        if (f->vec != 13 || s != XERR)
            return 1;
        x_hom = 1;
        xcopy(x_home, XR(f));
        return x_wget(f);
    }
    if (x_kill) {
        if (x_kill >= 3) {              /* parken (x_park)                 */
            xcopy(x_pb, XR(f));
            x_pk = 1;                   /* kam gerade selbst: an G         */
            if (x_kill == 4) {          /* vom Takt geholt: rechnet weiter */
                XF(x_pb)->r.eip = x_pip[0];
                XF(x_pb)->r.cs = x_pip[1];
                x_pk = 2;
            }
        } else                          /* abgebrochen: G weiss Bescheid   */
            x_late = 0;
        x_kill = 0;
        return x_wget(f);
    }
    xcopy(x_b, XR(f));
    x_to = 1;
    x_st.calls++;
    if (x_g >= 0)
        x_ready(x_g);
    return x_wget(f);
}

/* Takt in Ring 3 (boxcode.c k3_tick), waehrend W abgebrochen werden soll:
   auf den ersten Befehl der Fuellung, der meldet sich wieder oben */
static void x_fang(struct v86_iret *r)
{
    x_pip[0] = (unsigned)r->eip;
    x_pip[1] = (unsigned)r->cs;
    x_put(IDX(x_p.fill));
    LDT(x_w, IDX(x_p.fill))->access = 0xF9;
    r->cs = x_p.fill;
    r->eip = 0;
}
void __far x_tick(struct v86_iret *r)
{
    if (x_in && current == x_g) {
        if (x_aus != 2 && x_frist && (++x_tk > XWAIT || x_aus)) {
            x_aus = 2;
            x_fang(r);
        }
        return;
    }
    if (current == x_w && (x_kill & 1)) {
        x_kill++;
        x_fang(r);
    }
}

/* ---- G ---------------------------------------------------------------- */
/* Ferne Uebergabe an f->r.cs:eip nachbilden, wenn das Ziel Programmcode ist:
   -> 0 nein, 1 ja: *cs, *ip Ziel, *sp neuer Stapel, *push = Laenge des
   Befehls bei CALL (Ruecksprung ablegen), sonst 0; *fl IRET: neue Flags */
static struct {
    unsigned cs, ip, sp, len, fl;
    unsigned char call, iret;
} x_j;

static unsigned rw(unsigned s, unsigned o)
{
    return *(unsigned __far *)MK_FP(s, o);
}

static int x_dec(struct v86_frame *f)
{
    unsigned cs = (unsigned)f->r.cs, ip = (unsigned)f->r.eip, ss = (unsigned)f->r.ss;
    unsigned sp = (unsigned)f->r.esp, seg = 0, a, m, o0 = ip;
    unsigned char op;
    if ((f->r.eip >> 16) || (LDT(x_g, cs >> 3)->rsv & 0x40))
        return 0;
    for (;;) {
        op = *(unsigned char __far *)MK_FP(cs, ip);
        ip++;
        if (op == 0x26) seg = f->es;
        else if (op == 0x2E) seg = cs;
        else if (op == 0x36) seg = ss;
        else if (op == 0x3E) seg = f->ds;
        else if (op == 0x64) seg = FFS(f);
        else if (op == 0x65) seg = FGS(f);
        else break;
    }
    x_j.call = x_j.iret = 0;
    x_j.sp = sp;
    if (op == 0xCB || op == 0xCA || op == 0xCF) {
        if (!kf_user_ok(ss, sp, 6, 0))
            return 0;
        x_j.ip = rw(ss, sp);
        x_j.cs = rw(ss, sp + 2);
        x_j.sp = sp + 4;
        if (op == 0xCA)
            x_j.sp += rw(cs, ip);
        if (op == 0xCF) {
            x_j.fl = rw(ss, sp + 4);
            x_j.sp += 2;
            x_j.iret = 1;
        }
        return 1;
    }
    if (op == 0x9A || op == 0xEA) {
        x_j.ip = rw(cs, ip);
        x_j.cs = rw(cs, ip + 2);
        x_j.call = op == 0x9A;
        x_j.len = ip + 4 - o0;
        return 1;
    }
    if (op != 0xFF)
        return 0;
    m = *(unsigned char __far *)MK_FP(cs, ip);
    ip++;
    if ((m & 0x38) != 0x18 && (m & 0x38) != 0x28 || m >= 0xC0)
        return 0;
    x_j.call = (m & 0x38) == 0x18;
    a = 0;
    if ((m & 0xC7) == 6) {
        a = rw(cs, ip);
        ip += 2;
        if (!seg)
            seg = f->ds;
    } else {
        unsigned r = m & 7;
        if (r == 0 || r == 1 || r == 7) a = (unsigned)f->ebx;
        if (r == 2 || r == 3 || r == 6) {
            a = (unsigned)f->ebp;
            if (!seg)
                seg = ss;
        }
        if (r == 0 || r == 2 || r == 4) a += (unsigned)f->esi;
        if (r == 1 || r == 3 || r == 5) a += (unsigned)f->edi;
        if ((m & 0xC0) == 0x40) {
            a += (int)*(signed char __far *)MK_FP(cs, ip);
            ip++;
        } else if ((m & 0xC0) == 0x80) {
            a += rw(cs, ip);
            ip += 2;
        }
        if (!seg)
            seg = f->ds;
    }
    if (!kf_user_ok(seg, a, 4, 0))
        return 0;
    x_j.ip = rw(seg, a);
    x_j.cs = rw(seg, a + 2);
    x_j.len = ip - o0;
    return 1;
}

/* W springt in ein Codesegment i der GUI, das es gerade als Daten sieht:
   Rahmen so umbauen, als kaeme der Befehl aus der Fuellung (INT CDh am
   Ziel). -> 1 umgebaut, 0 kein solcher Sprung */
static int x_wjmp(struct v86_frame *f, unsigned i)
{
    unsigned __far *q;
    if (i >= LDTN(x_g) || !ISCODE(LDT(x_g, i)) || !ISVIEW(LDT(x_w, i)) ||
        !x_dec(f) || IDX(x_j.cs) != i)
        return 0;
    if (x_j.call) {
        x_j.sp -= 4;
        if (!kf_user_ok((unsigned)f->r.ss, x_j.sp, 4, 1))
            return 0;
        q = MK_FP((unsigned)f->r.ss, x_j.sp);
        q[0] = (unsigned)f->r.eip + x_j.len;
        q[1] = (unsigned)f->r.cs;
    }
    if (x_j.iret)
        f->r.eflags = (f->r.eflags & 0xFFFFF22AUL) | (x_j.fl & 0x0DD5);
    f->r.cs = x_j.cs;
    f->r.eip = x_j.ip;
    f->r.esp = (f->r.esp & 0xFFFF0000UL) | x_j.sp;
    f->err = XERR;
    return 1;
}

/* f hat Register aus W: in G die Funktion bzw. den Handler anspringen */
static unsigned x_enter(struct v86_frame *f)
{
    struct desc __far *d;
    unsigned s = (unsigned)f->r.cs;
    if (f->vec == 13 && (unsigned)f->err == XERR && IDX(s) < LDTN(x_g)) {
        d = LDT(x_g, IDX(s));
        if (ISCODE(d)) {
            if (!(d->access & 0x80))    /* WIN16.DLL noch nicht geladen    */
                return ne_r3sel(x_g, f, s);
            return 0;
        }
    }
    x_st.faults++;
    return ne_r3int(x_g, f);
}

/* G wartet auf W: -> x_enter, oder nach der Frist zurueck zur Hauptschleife */
static unsigned x_gget(struct v86_frame *f)
{
    int __far *cur = (int __far *)x_p.cur;
    unsigned short __far *l = (unsigned short __far *)x_p.late;
    unsigned nur = *l;                  /* xw_go: nur nachsehen           */
    *l = 0;
    if (nur && *cur >= 0 ? x_to == 1 : x_wait(x_g, 1, *cur >= 0 && !x_pk ? XWAIT : 0)) {
        x_to = 0;
        x_late = 0;
        xcopy(XR(f), x_b);
        return x_enter(f);
    }
    if (*cur < 0)
        return 1;                       /* W weg, keine Hauptschleife      */
    return x_main(f, x_w < 0 ? 2 : 1);
}

/* G zurueck in seine Hauptschleife (gui/gcrt.asm tsw_zur) */
static unsigned x_main(struct v86_frame *f, unsigned why)
{
    unsigned short __far *m = (unsigned short __far *)x_p.save;
    x_late = why == 1;
    x_st.late++;
    *(unsigned short __far *)x_p.late = why;
    f->r.cs = x_p.cs;
    f->r.eip = x_p.ip;
    f->r.ss = m[0];
    f->r.esp = m[1];
    f->ds = f->es = FGS(f) = FFS(f) = 0;
    f->r.eflags &= ~0x500UL;
    return 0;
}

/* W rechnet noch, G braucht es aber gleich (Haken eines Win16-Programms
   im Aufruf eines anderen): Register beiseite, W ist wieder frei. Zurueck
   mit dem naechsten xw_go */
static int x_park(void)
{
    if (x_pk)
        return 0;
    if (x_to == 1) {                    /* wartet schon auf G              */
        xcopy(x_pb, x_b);
        x_pk = 1;
        x_to = 0;
    } else {
        x_kill = 3;
        while (x_kill && x_w >= 0)
            proc_block(X_EV | 0x80, 1);
        if (x_w < 0)
            return 0;
    }
    x_late = 0;
    return 1;
}

static unsigned x_gtrap(struct v86_frame *f)
{
    unsigned s = (unsigned)f->err, i, k;
    unsigned __far *q;
    if (f->vec != 13)
        return 2;
    if (s == XERR) {                    /* xw_go: weiter auf W warten      */
        if (x_pk && !x_to) {
            xcopy(x_b, x_pb);
            x_to = x_pk;
            x_pk = 0;
            x_late = 1;
            if (x_to == 2)
                x_ready(x_w);
        }
        return x_late || x_to == 1 ? x_gget(f) : 1;
    }
    if ((s & 6) != 4 || (i = s >> 3) >= LDTN(x_g) || !ISPROG(LDT(x_g, i)) ||
        !x_dec(f) || IDX(x_j.cs) != i)
        return 2;
    if (x_w < 0 || (x_late && !x_park()))
        return 1;
    k = x_sel(x_j.cs);
    if (k == 2)                         /* noch nicht geladen: erst das    */
        return ne_r3sel(x_g, f, x_j.cs);
    if (!k || x_sel((unsigned)f->r.ss) != 1)
        return 1;
    if (x_j.call) {
        x_j.sp -= 4;
        if (!kf_user_ok((unsigned)f->r.ss, x_j.sp, 4, 1))
            return 1;
        q = MK_FP((unsigned)f->r.ss, x_j.sp);
        q[0] = (unsigned)f->r.eip + x_j.len;
        q[1] = (unsigned)f->r.cs;
    }
    /* Rueckruf aus der Hauptschleife, auf dem Stapel der GUI (TIMERPROC,
       GetObject-Routine): solange darf W dort schreiben, sonst scheitert
       schon das IRET mit #GP(SS) */
    k = IDX(f->r.ss);
    if (k < x_own && !ISCODE(LDT(x_w, k)))
        LDT(x_w, k)->access |= 2;
    if (x_j.iret)
        f->r.eflags = (f->r.eflags & 0xFFFFF22AUL) | (x_j.fl & 0x0DD5);
    f->r.cs = x_j.cs;
    f->r.eip = x_j.ip;
    f->r.esp = (f->r.esp & 0xFFFF0000UL) | x_j.sp;
    if (x_sel(f->ds) != 1) f->ds = 0;
    if (x_sel(f->es) != 1) f->es = 0;
    if (x_sel(FFS(f)) != 1) FFS(f) = 0;
    if (x_sel(FGS(f)) != 1) FGS(f) = 0;
    x_st.rets++;
    x_frist = *(int __far *)x_p.cur >= 0 && !x_pk;
    x_tk = 0;
    x_go(1);
    return 0;
}

/* k3_trap: Ausnahme aus Ring 3 in G oder W. -> 0 weiter, 1 Fehler,
   2 nicht zustaendig */
unsigned __far x_trap(int t, struct v86_frame *f)
{
    if (t == x_w || (x_in && t == x_g))
        return x_wtrap(f);
    if (t == x_g && x_w >= 0)
        return x_gtrap(f);
    return 2;
}

/* SEG_SPLIT: a = SPLIT_* */
unsigned __far x_ctl(int t, unsigned a, unsigned b, unsigned ds)
{
    unsigned i;
    if (a == SPLIT_OPEN) {              /* GUI: Angaben, noch ohne W       */
        if (x_g >= 0 || !kf_user_ok(ds, b, sizeof(x_p), 0))
            return FAPI_ERROR;
        far_copy(KDATA, (unsigned)&x_p, ds, b, sizeof(x_p));
        x_own = x_p.own;
        x_g = (signed char)t;
        x_to = 0;
        x_late = x_kill = x_pk = x_in = x_aus = 0;
        return 0;
    }
    if (a == SPLIT_JOIN) {              /* W16PROC                          */
        if (x_g < 0 || x_w >= 0 || t == x_g || !kf_ldt_need(t, LDTN(x_g)))
            return FAPI_ERROR;
        for (i = 0; i < 2; i++)
            dcopy(&x_ld[i], LDT(t, i));
        x_hom = 0;
        /* unter allen anderen: sonst nimmt ein haengendes Programm sich bei
           jedem Wechsel zwischen GUI und Kunde eine ganze Zeitscheibe, und
           die Oberflaeche zeichnet zusehends (kernel.c schedule_next) */
        task[t].prty = PRTYC_IDLE << 5 | 31;
        x_w = (signed char)t;
        x_lg = LDT_SEL(x_g);
        x_lw = LDT_SEL(t);
        x_tldt = (unsigned short __far *)&TSS(x_g)->ldt;
        x_ownsel = (x_own << 3) - 1;
        x_old[0] = idt[13 * 4];
        x_old[1] = idt[13 * 4 + 1];
        x_gate((unsigned)x_fast, KCODE4);
        x_gi = x_g;
        return 0;
    }
    if (t != x_g)
        return FAPI_ERROR;
    if (a == SPLIT_CLOSE && x_w < 0) {
        x_g = -1;
        return 0;
    }
    if (a == SPLIT_KILL) {              /* rechnendes Programm abbrechen   */
        if (x_pk) {
            x_pk = 0;
            return 0;
        }
        if (!x_late || x_w < 0)
            return FAPI_ERROR;
        if (x_to == 1) {                /* wartet schon wieder auf G       */
            x_to = 0;
            x_late = 0;
        } else {
            x_kill = 1;                 /* der naechste Takt faengt es ein */
            while (x_kill && x_w >= 0)
                proc_block(X_EV | 0x80, 1);
        }
        return 0;
    }
    if (a == SPLIT_STAT) {
        if (!kf_user_ok(ds, b, sizeof(x_st), 1))
            return FAPI_ERROR;
        x_st.w = x_w;
        x_st.ldt = x_w >= 0 ? LDTN(x_w) : 0;
        far_copy(ds, b, KDATA, (unsigned)&x_st, sizeof(x_st));
        return x_w >= 0 ? 0 : FAPI_ERROR;
    }
    return FAPI_ERROR;
}

/* task_end: Prozess t endet (vor dem Freigeben seiner Segmente) */
void __far x_end(int t)
{
    unsigned i, n;
    int w = x_w;
    if (w >= 0 && (t == x_g || t == w)) {
        if (x_in && t == x_g)
            x_go(0);
        while (x_in) {                  /* W endet, G steckt im Programm:  */
            x_aus = 1;                  /* erst zurueck in die GUI         */
            proc_block(X_EV | 0x80, 1);
        }
        n = LDTN(w);                    /* gehoert alles G                 */
        for (i = 2; i < n; i++) {
            LDT(w, i)->access = 0;
            LDT(w, i)->rsv = 0;
        }
        for (i = 0; i < 2; i++)
            dcopy(LDT(w, i), &x_ld[i]);
        x_w = -1;
        x_to = 0;
        x_gi = -1;
        x_gate(x_old[0], x_old[1]);
        if (t == w) {
            if (x_g >= 0)
                x_ready(x_g);
            return;
        }
        x_g = -1;
        kf_task_end(w);
        return;
    }
    if (t == x_g)
        x_g = -1;
}

/* ---- Koprozessor -------------------------------------------------------- */
/* G und W sind fuer ihn ein Programm: WIN87EM stellt sein Steuerwort in der
   GUI, gerechnet wird im Programm */
int __far x_fpu(int t)
{
    return t == x_w && t >= 0 && x_g >= 0 ? x_g : t;
}

extern unsigned char fpu_used[];
extern int fpu_owner;
extern unsigned short fpu_ok;
#ifdef CPU386
/* Kann die CPU SSE und FXSAVE, sagt der Kernel ihr, dass er die XMM-Register
   beim Taskwechsel sichert (CR4.OSFXSR) - vorher ist jeder SSE-Befehl
   ungueltig (6.10, docs/KERNEL.md "SSE"). Einmal beim Start, nach fpu_pm_init */
unsigned char sse_ok;
#define TD_SSE  (TD_CS + 116)           /* XMM0-7, MXCSR (132): der freie Rest
                                           von TD_CS, daher MOVUPS statt FXSAVE
                                           (das will 512 Byte auf 16 gerade)  */
typedef char td_sse_passt[TD_SSE + 132 <= TD_NE ? 1 : -1];
void __far sse_init(unsigned long feat)          /* CPUID 1, EDX           */
{
    if (fpu_ok != 2 || (feat & 0x03000000UL) != 0x03000000UL)
        return;
    __asm {
        push    eax
        db      0Fh, 20h, 0E0h          /* mov eax, cr4                   */
        or      ah, 2
        db      0Fh, 22h, 0E0h
        pop     eax
    }
    sse_ok = 1;
}
#endif
/* Der Task t (aus fpu_nm, TS geloescht, IF aus) bekommt den Koprozessor */
void __far fpu_take(int t)
{
    unsigned o = fpu_owner >= 0 ? TD_SEL(fpu_owner) : 0, n = TD_SEL(t), neu;
    if (fpu_owner == t)
        return;
    neu = !fpu_used[t];
#ifdef CPU386
    if (sse_ok)
        __asm {
        push    ds
        push    es
        push    bx
        mov     es, n
        mov     ax, o
        mov     dx, neu
        test    ax, ax
        jz      s1
        mov     ds, ax
        mov     bx, TD_SSE
        db      0Fh, 11h, 07h           /* movups [bx], xmm0              */
        db      0Fh, 11h, 4Fh, 10h
        db      0Fh, 11h, 57h, 20h
        db      0Fh, 11h, 5Fh, 30h
        db      0Fh, 11h, 67h, 40h
        db      0Fh, 11h, 6Fh, 50h
        db      0Fh, 11h, 77h, 60h
        db      0Fh, 11h, 7Fh, 70h
        db      0Fh, 0AEh, 9Fh, 80h, 0  /* stmxcsr [bx+80h]               */
    s1: push    es
        pop     ds
        mov     bx, TD_SSE
        test    dx, dx
        jz      s2                      /* neu: Nullen, Vorgabe 1F80h     */
        push    di
        mov     di, bx
        mov     cx, 64
        xor     ax, ax
        cld
        rep stosw
        mov     word ptr [bx+80h], 1F80h
        mov     word ptr [bx+82h], ax
        pop     di
    s2: db      0Fh, 10h, 07h           /* movups xmm0, [bx]              */
        db      0Fh, 10h, 4Fh, 10h
        db      0Fh, 10h, 57h, 20h
        db      0Fh, 10h, 5Fh, 30h
        db      0Fh, 10h, 67h, 40h
        db      0Fh, 10h, 6Fh, 50h
        db      0Fh, 10h, 77h, 60h
        db      0Fh, 10h, 7Fh, 70h
        db      0Fh, 0AEh, 97h, 80h, 0  /* ldmxcsr [bx+80h]               */
        pop     bx
        pop     es
        pop     ds
        }
#endif
    __asm {
        push    ds
        push    bx
        mov     bx, TD_FPU
        mov     cx, n
        mov     dx, neu
        mov     ax, o
        test    ax, ax
        jz      f1
        mov     ds, ax
        db      0DDh, 37h, 9Bh          /* fnsave [bx], fwait (94 Byte)   */
    f1: test    dx, dx
        jz      f2
        fninit
        jmp     f3
    f2: mov     ds, cx
        db      0DDh, 27h, 9Bh          /* frstor [bx], fwait; als db, sonst
                                           verlangt Watcom die Emulation  */
    f3: pop     bx
        pop     ds
    }
    fpu_used[t] = 1;
    fpu_owner = t;
}

extern unsigned short emu_ent, emu_drv;
extern unsigned char emu_nobox;
extern unsigned pic_mask;
/* DH_FPUEMU: Treiber d meldet den Emulator; der Rufer in kernel.c ruft
   danach pic_update */
unsigned __far emu_reg(int d, unsigned ent, unsigned fl)
{
    int t;
    if (d < 0 || emu_ent)
        return 2;
    if (fpu_ok) {                       /* mit 387 nur auf Wunsch (/F)    */
        if (!(fl & EMU_FORCE))
            return 1;
        if (fpu_owner >= 0)
            __asm {                     /* wie fpu_reset (start.asm)      */
                clts
                fninit
            }
        fpu_owner = -1;
        for (t = 0; t < NTASK; t++)
            fpu_used[t] = 0;
        fpu_ok = 0;
        pic_mask |= 1u << 13;
        __asm {
            smsw ax
            and al, 0F5h                /* MP und TS aus ...              */
            or al, 4                    /* ... EM an                      */
            lmsw ax
        }
    }
    emu_nobox = (unsigned char)((fl & EMU_NOBOX) != 0);
    emu_drv = (unsigned short)(d + 1);
    emu_ent = ent;
    return 0;
}

void __far kf_drv_call(unsigned c, unsigned d, unsigned e, unsigned r);
int __far fpu_emu(unsigned short *fr)         /* aus exc7: gs fs es ds PUSHAD ... */
{
    struct emu_req q;
    int d = emu_drv - 1, t = current, x = x_fpu(t);

    q.flags = 0;
    if (fr[25] & 2) {                   /* EFLAGS.VM (Bit 17): aus einer Box */
        struct desc *g = &gdt[RWIN_IDX(t)];
        q.flags = EMR_VM;
        g->limit = 0xFFEF;              /* linear 0 bis 10FFEFh           */
        g->base_lo = 0;
        g->base_hi = 0;
        g->access = ACC_KDATA;
        g->rsv = 0x0001;                /* Grenze Bits 16-19, Byte gross */
        q.vsel = RWIN_SEL(t);
    } else if (!(fr[22] & 3))
        return 1;                       /* Kernel: nie                    */
    if (!fpu_used[x]) {
        fpu_used[x] = 1;
        q.flags |= EMR_NEW;
    }
    q.task = t;
    q.status = 1;
    q.regs_off = (unsigned)fr;
    q.regs_sel = KDATA;
    q.st_off = TD_FPU;
    q.st_sel = TD_SEL(x);
    kf_drv_call(DRVC_SEL(d), DRVD_SEL(d), emu_ent, (unsigned)&q);
    return q.status;
}


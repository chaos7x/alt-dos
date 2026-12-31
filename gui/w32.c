/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - 32-Bit-Programme (PE) unter der Win16-Oberflaeche: Fenster
 * und Task eines Programms, KERNEL32.DLL hineinladen, Ausnahmen, Dienste
 * fuer KERNEL32.DLL ("W32SYS"). Uebergaenge in gui/w32thk.asm, Funktionen
 * in gui/w32api.c, docs/WIN32S.md.
 *
 * Jedes Programm hat ein eigenes Fenster im Programmbereich des Kernels
 * (SEG_W32WIN): flach, mit begrenztem Selektor. Der letzte 64-KB-Platz ist
 * der Umschlag (w32thk.asm): Kopf, TEB, 16-Bit-Stapel. Er dient zugleich
 * als hInstance (DS) der Task. Das EXE und seine DLLs laedt KERNEL32.DLL.
 *
 * Modell large mit -zc -zt0 (GXFLAGS): nichts in DGROUP.
 */
#include "w32.h"

void full_path(LPCSTR n, LPSTR out, WORD max);
void task_exit(int t, WORD code);
void xc_arm(void);
int  dos_call(WORD FAR *rg);

WORD API GetSystemDirectory(LPSTR buf, WORD n);
WORD API GetDriveType(WORD d);
WORD drive_type(WORD d);                /* user2.c: 5 = CD-ROM */
DWORD free_kb(void);
extern char __far xc_msg[200];
extern char fbuf[264];
extern BYTE nm_note;

/* ---- Laden ---------------------------------------------------------------- */
#define LB_SIZE 0x2000                  /* Lesepuffer                     */
#define W32_STK0 0x4000                 /* zu Anfang belegter Stapel      */
#define W32_STKMAX 0x100000UL
struct pehdr {                          /* ab "PE", bis zu den Verzeichn. */
    DWORD sig;
    WORD  mach, nsec;
    DWORD time, symp, nsym;
    WORD  opt, chars;
    WORD  magic, lver;
    DWORD csize, dsize, bsize, entry, cbase, dbase;
    DWORD base, salign, falign;
    WORD  osma, osmi, uma, umi, ssma, ssmi;
    DWORD res, image, hdrs, sum;
    WORD  sub, dllch;
    DWORD stk, stkc, heap, heapc, flags, ndir;
    DWORD dir[4];                       /* RVA, Laenge                    */
};
struct pesec { char name[8]; DWORD vsize, rva, rsize, fpos, x[3], flags; };
struct ldbuf {
    char  path[260];
    DWORD pos;
    struct pehdr h;
    struct pesec s;
    struct fapi_segdesc d;
    char  name[64];
    BYTE  data[LB_SIZE];
};

static int rdat(WORD bs, WORD fh, DWORD pos, void FAR *p, WORD n)
{
    struct ldbuf FAR *b = MKFP(bs, 0);
    b->pos = pos;
    if (NK_FAILED(fapi_sel(NK_SEEK, bs, fh, OFFOF(&b->pos), 0)))
        return 0;
    return fapi_sel(NK_READ, bs, fh, OFFOF(p), n) == n;
}
/* Seiten des Fensters belegen, freigeben, schuetzen (SEG_W32MEM) */
int w32_mem(struct w32env FAR *e, WORD op, DWORD off, DWORD len)
{
    e->m.off = off;
    e->m.len = len;
    e->m.op = op;
    return !NK_FAILED(fapi_sel(NK_SEGCTL, SELOF(e), SEG_W32MEM, e->dsel, OFFOF(&e->m)));
}
WORD  API GlobalAlloc(WORD flags, DWORD size);
WORD  API GlobalFree(WORD h);
DWORD API GlobalLock(WORD h);
WORD  gx_path(HDC h, WORD op, WORD FAR *n);     /* g16x.c                 */
static void far_mv(struct w32env FAR *e, BYTE FAR *p, WORD out);

/* Speicher des Programms fuer Win16-Funktionen (w32.h). Selektoren auf das
   Fenster selbst gibt der Kernel nicht her (SEG_SETDESC, own_lp: dort koennen
   Seiten fehlen, und der Kernel darf an einem Zeiger nicht scheitern) */
void FAR *w32_far(DWORD off, DWORD len, int in)
{
    struct w32env FAR *e = ENV;
    BYTE FAR *p;
    w32_fardone(0);
    if (!len || off > W32_WIN - len || !(e->bh = GlobalAlloc(0x42, len)))
        return 0;
    e->boff = off;
    e->blen = len;
    p = (BYTE FAR *)GlobalLock(e->bh);
    if (in)
        far_mv(e, p, 0);
    return p;
}
void w32_big(DWORD off, void FAR *p, DWORD n, int out)
{
    WORD s = SELOF(p), k = OFFOF(p), m;
    for (; n; n -= m, off += m) {
        m = 0x8000U - (k & 0x7FFF);
        if (m > n)
            m = (WORD)n;
        w32_cpy(ENV->dsel, off, MKFP(s, k), m, out);
        if (!(k += m))
            s += 8;
    }
}
static void far_mv(struct w32env FAR *e, BYTE FAR *p, WORD out) { w32_big(e->boff, p, e->blen, out); }
void w32_fardone(int out)
{
    struct w32env FAR *e = ENV;
    if (!e->bh)
        return;
    if (out)
        far_mv(e, (BYTE FAR *)GlobalLock(e->bh), 1);
    GlobalFree(e->bh);
    e->bh = 0;
}
/* Halde von KERNEL32.DLL */
DWORD w32_galloc(WORD fl, DWORD n)
{
    DWORD a[2];
    a[0] = fl; a[1] = n;
    return w32_call(START->galloc, 2, a);
}
DWORD w32_glock(DWORD h) { return w32_call(START->glock, 1, &h); }
void  w32_gunlock(DWORD h) { w32_call(START->gunlock, 1, &h); }
DWORD w32_gsize(DWORD h) { return w32_call(START->gsize, 1, &h); }
void  w32_gfree(DWORD h) { w32_call(START->gfree, 1, &h); }

/* Bits eines DIB-Abschnitts freigeben: nur in der Task, der sie gehoeren
   (sonst raeumt das Ende des Programms auf) */
void w32_dsfree(WORD sel, DWORD p)
{
    if (w32_task(cur_task) && ENV->dsel == sel)
        w32_gfree(p);
}

static DWORD rd4(WORD sel, DWORD off)
{
    DWORD v;
    w32_cpy(sel, off, &v, 4, 0);
    return v;
}

/* KERNEL32.DLL an ihre feste Adresse, ihre Importe ("W32SYS") auf Stummel
   -> Einsprung, 0 = geht nicht */
static DWORD k32_load(WORD bs, struct w32env FAR *e)
{
    static const char __far nm[] = "\\KERNEL32.DLL";
    struct ldbuf FAR *b = MKFP(bs, 0);
    struct w32start FAR *st = MKFP(SELOF(e), W32E_START);
    DWORD pe, o, n, d, t, iat, v, r = 0, stub = W32_STUBS;
    WORD fh, i, k;
    BYTE c[W32_STUBSZ];
    struct w32imp f;
    k = GetSystemDirectory(b->path, 200);
    fmemcpy(b->path + k, nm, sizeof(nm));
    fh = fapi_sel(NK_OPEN, bs, OFFOF(b->path), 0, 0);
    if (NK_FAILED(fh))
        return 0;
    if (!rdat(bs, fh, 0, b->data, 64) || b->data[0] != 'M' ||
        !(pe = *(DWORD FAR *)(b->data + 60)) || !rdat(bs, fh, pe, &b->h, sizeof(b->h)) ||
        b->h.sig != 0x4550 || b->h.base != W32_K32BASE || b->h.image > W32_STUBS - W32_K32BASE ||
        !w32_mem(e, W32M_COMMIT, W32_K32BASE, 0x1000) || !rdat(bs, fh, 0, b->data, (WORD)b->h.hdrs))
        goto out;
    st->k32_size = b->h.image;
    w32_cpy(e->dsel, W32_K32BASE, b->data, (WORD)b->h.hdrs, 1);
    for (i = 0; i < b->h.nsec; i++) {
        if (!rdat(bs, fh, pe + 24 + b->h.opt + (DWORD)i * 40, &b->s, 40))
            goto out;
        n = b->s.vsize ? b->s.vsize : b->s.rsize;
        if (!n)
            continue;
        if (!w32_mem(e, W32M_COMMIT, W32_K32BASE + b->s.rva, n))
            goto out;
        if (b->s.rsize < n)
            n = b->s.rsize;
        if (!b->s.fpos)
            n = 0;
        for (o = 0; o < n; o += k) {
            k = n - o > LB_SIZE ? LB_SIZE : (WORD)(n - o);
            if (!rdat(bs, fh, b->s.fpos + o, b->data, k))
                goto out;
            w32_cpy(e->dsel, W32_K32BASE + b->s.rva + o, b->data, k, 1);
        }
    }
    if (!w32_mem(e, W32M_COMMIT, W32_STUBS, 0x1000))
        goto out;
    *(WORD FAR *)(c + 3) = 0;
    c[0] = 0xB8;                        /* mov eax, Zahl                  */
    c[5] = 0xB9;                        /* mov ecx, Fernzeiger            */
    c[10] = 0x9A;                       /* call far w32_entry             */
    *(DWORD FAR *)(c + 11) = OFFOF((void FAR *)w32_entry);
    *(WORD FAR *)(c + 15) = SELOF((void FAR *)w32_entry);
    c[17] = 0xC2;                       /* ret Zahl * 4                   */
    d = b->h.dir[2] + W32_K32BASE;
    if (rd4(e->dsel, d + 12)) {         /* nur eine DLL: W32SYS           */
        iat = W32_K32BASE + rd4(e->dsel, d + 16);
        t = rd4(e->dsel, d);
        t = t ? W32_K32BASE + t : iat;
        for (; (v = rd4(e->dsel, t)) != 0; t += 4, iat += 4) {
            w32_str(e->dsel, W32_K32BASE + v + 2, b->name, sizeof(b->name));
            for (i = 0; w32_sys[i].name && fstrcmp(w32_sys[i].name, b->name); i++)
                ;
            f = w32_sys[i];             /* sonst eine von KERNEL32 selbst */
            if (!f.name && w32_find("KERNEL32", b->name, &f) != 1) {
                glogfs("KERNEL32.DLL: fehlt ", b->name);
                goto out;
            }
            *(WORD FAR *)(c + 1) = f.n;
            *(DWORD FAR *)(c + 6) = (DWORD)f.fn;
            *(WORD FAR *)(c + 18) = (f.n & 0xFF) * 4;
            w32_cpy(e->dsel, stub, c, W32_STUBSZ, 1);
            w32_cpy(e->dsel, iat, &stub, 4, 1);
            stub += W32_STUBSZ;
        }
    }
    r = W32_K32BASE + b->h.entry;
out:
    DosClose(fh);
    return r;
}

/* erster Lauf der Task: DS = GUI, Stapel = Umschlag */
static void __far w32_main(void)
{
    DWORD a = ((struct w32start FAR *)MKFP(wt[cur_task].hinst, W32E_START))->dispatch;
    w32_call(a, 0, (DWORD FAR *)0);
    task_exit(cur_task, 0);
}

WORD __far w32_tenv[NWT];

static void w32_free(struct w32env FAR *e)
{
    WORD dsel = e->dsel;
    gdi_dsend(dsel);
    if (e->cs16x)
        seg_del(e->cs16x);
    if (e->cs16)
        seg_del(e->cs16);
    if (e->fsel)
        seg_del(e->fsel);
    if (e->names)
        seg_del(e->names);
    seg_del(e->csel);
    seg_del(SELOF(e));
    seg_del(dsel);                      /* gibt das Fenster frei          */
}

/* Programm (PE) als Task t (frei, belegt der Aufrufer) vorbereiten ->
   0 = ok. Die Datei selbst liest KERNEL32.DLL beim ersten Lauf der Task */
int w32_load(int t, LPCSTR path, LPCSTR args, WORD show)
{
    WORD bs, fh, env, dsel, i, k;
    int m, rc = 2;
    struct ldbuf FAR *b;
    struct w32env FAR *e;
    struct w32start FAR *s;
    WORD FAR *st;
    DWORD pe;
    BYTE c[12];
    struct w16mod FAR *w;
    DWORD FAR *teb;
    if (!(bs = seg_new(sizeof(struct ldbuf))))
        return 2;
    b = MKFP(bs, 0);
    fstrncpy(b->path, path, sizeof(b->path));
    for (i = 0; b->path[i]; i++)
        b->path[i] = ansi2oem((BYTE)b->path[i]);
    fh = fapi_sel(NK_OPEN, bs, OFFOF(b->path), 0, 0);
    if (NK_FAILED(fh)) {
        seg_del(bs);
        return 2;
    }
    i = rdat(bs, fh, 0, b->data, 64) && (pe = *(DWORD FAR *)(b->data + 60)) != 0 &&
        rdat(bs, fh, pe, &b->h, sizeof(b->h));
    DosClose(fh);
    if (!i || b->h.sig != 0x4550 || b->h.mach != 0x14C || b->h.magic != 0x10B ||
        (b->h.chars & 0x2000)) {
        glogfs("W32: nicht ladbar: ", path);
        goto out;
    }
    for (m = 0; m < NMOD && wm[m].used; m++)
        ;
    if (m == NMOD)
        goto out;
    dsel = fapi_call(NK_SEGCTL, SEG_W32WIN, (WORD)(W32_WIN >> 16), 0);
    if (NK_FAILED(dsel)) {
        glogfs("W32: kein Fenster: ", path);
        goto out;
    }
    env = dsel + 16;
    e = MKFP(env, 0);
    fmemset(e, 0, W32E_IO);
    e->csel = dsel;
    e->dsel = dsel += 8;
    e->gds = gui_ds;
    e->show = show;
    s = MKFP(env, W32E_START);
    s->exe_base = b->h.base;            /* k32_load nimmt b->h auch       */
    if (!(s->dispatch = k32_load(bs, e))) {
        nm_note = 3;                    /* Meldung aus der Hauptschleife  */
        goto fail;
    }
    e->stk = W32_STKTOP - W32_STK0;
    s->stk_low = W32_STKTOP - W32_STKMAX;
    s->show = show;
    s->tid = t + 1;
    s->entry_ofs = OFFOF((void FAR *)w32_entry);
    s->entry_sel = SELOF((void FAR *)w32_entry);
    full_path(path, s->path, sizeof(s->path));
    fstrncpy(s->cmd, args, sizeof(s->cmd));
    if (!w32_mem(e, W32M_COMMIT, e->stk, W32_STK0))
        goto fail;
    e->esp = W32_STKTOP - 16;
    e->cb = 0xFFFFFFFFUL;
    e->cb0 = e->esp;
    e->flat = W32_ENV;
    e->xfb = W32_STUBS;
    e->stklow = s->stk_low;
    e->eret = W32_STUBS + 0xFF0;
    c[0] = 0xEA;                        /* jmp far w32_ret                */
    *(WORD FAR *)(c + 1) = OFFOF((void FAR *)w32_ret);
    *(WORD FAR *)(c + 3) = 0;
    *(WORD FAR *)(c + 5) = SELOF((void FAR *)w32_ret);
    w32_cpy(dsel, e->eret, c, 8, 1);
    if (NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_GETDESC, dsel, OFFOF(&b->d))))
        goto fail;
    e->lin = b->d.base;
    /* TEB: eigener Selektor */
    e->fsel = fapi_call(NK_SEGCTL, SEG_ALIAS, env, 0);
    if (NK_FAILED(e->fsel)) {
        e->fsel = 0;
        goto fail;
    }
    if (NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_GETDESC, e->fsel, OFFOF(&b->d))))
        goto fail;
    b->d.base += W32E_TEB;
    b->d.limit = 0x3FF;
    if (NK_FAILED(fapi_sel(NK_SEGCTL, bs, SEG_SETDESC, e->fsel, OFFOF(&b->d))))
        goto fail;
    teb = MKFP(env, W32E_TEB);
    teb[0] = 0xFFFFFFFFUL;              /* Ausnahmekette                  */
    teb[1] = W32_STKTOP;
    teb[2] = e->stk;
    teb[6] = W32_ENV + W32E_TEB;
    teb[8] = teb[9] = t + 1;            /* Prozess, Thread                */
    teb[W32T_ENV / 4] = env;
    w32_tenv[t] = env;
    /* Stummel der Fensterprozeduren: 16-Bit-Code, damit call_proc und
       call16 sie wie jede Win16-Prozedur rufen */
    if (!(e->cs16 = seg_new(W32_CSEG)))
        goto fail;
    e->cs16x = fapi_call(NK_SEGCTL, SEG_ALIAS, e->cs16, 1);
    if (NK_FAILED(e->cs16x)) {
        e->cs16x = 0;
        goto fail;
    }
    /* Modul ohne Segmente: Name und Pfad */
    w = &wm[m];
    fmemset(w, 0, sizeof(*w));
    w->used = w->refs = 1;
    fstrncpy(w->path, s->path, sizeof(w->path));
    for (i = k = 0; path[i]; i++)
        if (path[i] == '\\' || path[i] == ':')
            k = i + 1;
    for (i = 0; i < 8 && path[k + i] && path[k + i] != '.'; i++)
        w->name[i] = path[k + i];
    /* erster Einsprung ueber tsw: DS, DI, SI, BP, dann RETF */
    e->sp = 0xFFE0;
    st = MKFP(env, 0xFFE0);
    st[0] = gui_ds;
    st[1] = st[2] = st[3] = 0;
    st[4] = OFFOF((void FAR *)w32_main);
    st[5] = SELOF((void FAR *)w32_main);
    wt[t].used = 1;
    cd_new(t);
    wt[t].poll = GetTickCount();
    wt[t].hinst = wt[t].ss = env;
    wt[t].sp = 0xFFE0;
    wt[t].hmod = m + HM1;
    wt[t].dta_s = env;
    wt[t].dta_o = W32E_DTA;
    fstrncpy(wt[t].name, w->name, 9);
    wt[t].s_wp = show;
    wt[t].state = WT_RUN;
    rc = 0;
    goto out;
fail:
    glogfs("W32: Laden gescheitert: ", path);
    w32_free(e);
out:
    seg_del(bs);
    return rc;
}

/* Task t (32-Bit-Programm, hinst = Umschlag) aufraeumen; nicht auf ihrem
   Stapel rufen */
void w32_end(int t)
{
    WORD n = t;
    gx_path(0, 3, &n);                          /* offene Pfade           */
    w32_ole_end(t);
    w32_obj_end(t);
    w32_pipe_end(t);
    w32_free((struct w32env FAR *)MKFP(wt[t].hinst, 0));
}

/* ---- Ausnahmen ------------------------------------------------------------ */
struct w32regs2 {                       /* fuer w32_go                    */
    DWORD edi, esi, ebp, res, ebx, edx, ecx, eax;
    WORD  gs, fs, es, ds;
    DWORD esp;
    WORD  ss;
};
struct xcrec { DWORD code, flags, next, addr, n, info[15]; };
/* CONTEXT (x86): nur die Ganzzahlregister, FPU und DR bleiben leer */
struct xcctx {
    DWORD flags, dr[6], fpu[28], gs, fs, es, ds;
    DWORD edi, esi, ebx, edx, ecx, eax, ebp, eip, cs, eflags, esp, ss;
    DWORD ext[128];
};
#define XC_ROOM (sizeof(struct xcrec) + sizeof(struct xcctx) + 12)

/* Stapel bis unter `a` belegen, 16 KB auf einmal -> 1 = ging */
#define STK_RES 0x4000UL                /* unten, nur fuer den Handler bei
                                           vollem Stapel                  */
static int stk_grow(struct w32env FAR *e, DWORD a)
{
    DWORD lo = (a & ~0xFFFUL) - 0x3000;
    if (lo < e->stklow + STK_RES)
        lo = e->stklow + STK_RES;
    if (lo < e->stk) {
        if (!w32_mem(e, W32M_COMMIT, lo, e->stk - lo))
            return 0;
        e->stk = lo;
        ((DWORD FAR *)MKFP(SELOF(e), W32E_TEB))[2] = lo;
    }
    return a >= lo;
}

/* Register des Fehlers nach r und wieder dorthin (eip, esp geaendert) */
static void go_on(struct w32env FAR *e, const struct fapi_xcpt_info FAR *i, DWORD cs, DWORD eip, DWORD esp)
{
    struct w32regs2 r;
    DWORD f[3];
    r.edi = i->edi; r.esi = i->esi; r.ebp = i->ebp; r.res = 0;
    r.ebx = i->ebx; r.edx = i->edx; r.ecx = i->ecx; r.eax = i->eax;
    r.gs = i->gs; r.fs = i->fs; r.es = i->es; r.ds = i->ds;
    r.ss = i->ss;
    r.esp = esp - 12;
    f[0] = eip;
    f[1] = cs;
    f[2] = i->eflags & ~0x24100UL;      /* ohne VM, NT, TF                */
    if (i->ss == e->dsel)
        w32_cpy(e->dsel, r.esp, f, 12, 1);
    else {
        r.esp = LOWORD(r.esp);
        fmemcpy(MKFP(i->ss, LOWORD(r.esp)), f, 12);
    }
    xc_arm();                           /* fuer die naechste              */
    w32_go(&r);
}

/* Befehle, die Windows 3.1 und 95 einem Programm erlauben (NT nicht), wie
   gp_priv in w16gp.c: CLI/STI ohne Wirkung, Ports wie ein leerer Steckplatz.
   3DAh/3BAh (VGA-Status) wechselt mit jedem Lesen, sonst endet das uebliche
   Warten auf den Strahlruecklauf nie. -> 1 = erledigt, EIP dahinter        */
static int priv(struct fapi_xcpt_info FAR *i, const BYTE FAR *b)
{
    WORD k = 0, n = 4, port;
    BYTE c = b[0];
    DWORD v = 0xFFFFFFFFUL;
    if (c == 0x66) {
        n = 2;
        c = b[++k];
    }
    k++;
    if (c != 0xFA && c != 0xFB) {
        if ((c & 0xF4) != 0xE4)
            return 0;
        port = c & 8 ? LOWORD(i->edx) : b[k++];
        if (!(c & 1))
            n = 1;
        if (!(c & 2)) {                         /* IN                     */
            if (port == 0x3DA || port == 0x3BA) {
                static BYTE __far st;
                v = st ^= 9;
            }
            if (n == 1)
                i->eax = i->eax & ~0xFFUL | (BYTE)v;
            else if (n == 2)
                i->eax = MAKELONG((WORD)v, HIWORD(i->eax));
            else
                i->eax = v;
        }
    }
    i->eip += k;
    return 1;
}

/* Ausnahme in der laufenden Task, einem 32-Bit-Programm (gui_xcpt, eigener
   Stapel). Stapel vergroessern oder die Ausnahmebehandlung des Programms
   rufen: kehrt nicht zurueck. -> 0 im 16-Bit-Teil, 1 im 32-Bit-Teil,
   beides nicht zu behandeln: Programm beenden */
int w32_xcpt(struct fapi_xcpt_info FAR *i)
{
    static const DWORD __far code[] = {
        0xC0000094UL, 0x80000004UL, 0xC0000005UL, 0x80000003UL, 0xC0000095UL, 0xC000008CUL,
        0xC000001DUL, 0xC0000005UL, 0xC0000005UL, 0xC0000005UL, 0xC0000005UL, 0xC0000005UL,
        0xC0000005UL, 0xC0000005UL, 0xC0000005UL, 0xC0000005UL, 0xC0000090UL, 0x80000002UL
    };
    struct w32env FAR *e = ENV;
    struct w32start FAR *s = START;
    int flat = i->ss == e->dsel;
    DWORD a = 0xFFFFFFFFUL, esp = i->esp, o;
    struct { DWORD ret, rec, ctx; struct xcrec r; struct xcctx c; } f;
    fmemset(&f, 0, sizeof(f));
    f.r.code = i->vec < 18 ? code[i->vec] : 0xC0000005UL;
    if (i->vec == 14) {
        a = i->cr2 - e->lin;
        if (a >= e->stklow && a < e->stk) {
            /* auch, wo ESP steht: go_on legt etwas darunter ab */
            o = flat && esp - 64 < a && esp - 64 >= e->stklow ? esp - 64 : a;
            if (stk_grow(e, o))
                go_on(e, i, i->cs, i->eip, flat ? esp : LOWORD(esp));
            f.r.code = 0xC00000FDUL;            /* Stapel voll            */
        }
    }
    if (!flat)
        return 0;
    if (i->cs != e->csel || !s->dispatch)
        return 1;
    o = (esp & ~3UL) - sizeof(f);
    if (o < e->stk && o >= e->stklow && !stk_grow(e, o)) {
        /* letzte Seiten fuer den Handler (danach ist keine Reserve mehr da:
           ein zweites Mal faellt der Zugriff unter den Stapel, wie bei NT) */
        if (!w32_mem(e, W32M_COMMIT, e->stklow, STK_RES))
            return 1;
        e->stk = ((DWORD FAR *)MKFP(SELOF(e), W32E_TEB))[2] = e->stklow;
    }
    if (!w32_mem(e, W32M_TEST, o, sizeof(f)))
        return 1;
    f.rec = o + 12;
    f.ctx = o + 12 + sizeof(f.r);
    f.r.addr = i->vec == 3 ? i->eip - 1 : i->eip;
    if (i->vec == 13 && (WORD)(i->err & ~1) == (3 << 3 | 2)) {
        f.r.code = 0x80000003UL;        /* INT 3: das Gate gehoert Ring 0 */
        i->eip++;                       /* wie nach dem Befehl            */
    }
    if (i->vec == 13 && !i->err) {      /* Befehl nur fuer Ring 0?        */
        BYTE b[3], c;
        w32_cpy(e->dsel, i->eip, b, 3, 0);
        if (priv(i, b))
            go_on(e, i, i->cs, i->eip, esp);
        c = b[0];
        if (c == 0xF4 || c == 0xFA || c == 0xFB || (c & 0xFC) == 0x6C || (c & 0xF4) == 0xE4)
            f.r.code = 0xC0000096UL;
    }
    if (f.r.code == 0xC0000005UL) {
        f.r.n = 2;
        f.r.info[0] = i->vec == 14 && (i->err & 2) ? 1 : 0;
        f.r.info[1] = a;
    }
    f.c.flags = 0x10007UL;              /* CONTEXT_FULL                   */
    f.c.gs = i->gs; f.c.fs = i->fs; f.c.es = i->es; f.c.ds = i->ds;
    f.c.edi = i->edi; f.c.esi = i->esi; f.c.ebx = i->ebx; f.c.edx = i->edx;
    f.c.ecx = i->ecx; f.c.eax = i->eax; f.c.ebp = i->ebp;
    f.c.eip = f.r.addr;
    f.c.cs = i->cs; f.c.eflags = i->eflags; f.c.esp = esp; f.c.ss = i->ss;
    w32_cpy(e->dsel, o, &f, sizeof(f), 1);
    i->ds = i->es = e->dsel;
    i->fs = e->fsel;
    i->eflags &= ~0x400UL;              /* DF                             */
    go_on(e, i, e->csel, s->dispatch, o);
    return 1;
}

/* ---- Dienste fuer KERNEL32.DLL (include/w32sys.h) ------------------------- */
static LPCSTR text(DWORD off, char FAR *b, WORD n)
{
    w32_str(ENV->dsel, off, b, n);
    return b;
}
static DWORD __far __cdecl s_Exit(DWORD rc)
{
    task_exit(cur_task, LOWORD(rc));
    return 0;
}
static DWORD __far __cdecl s_Find(DWORD dll, DWORD name, DWORD out)
{
    char d[16], n[64];
    struct w32imp f;
    DWORD r[2], v;
    int k;
    n[0] = 0;
    if (name)
        text(name, n, sizeof(n));
    k = w32_find(text(dll, d, sizeof(d)), n, &f);
    if (k == 1 && n[0]) {
        r[0] = (DWORD)f.fn;
        r[1] = f.n | (w16_trace ? 0x4000 : 0);
        if ((f.n & 0x8000U) && !w16_trace && (v = w32_fast((const struct w32sig __far *)f.fn)) != 0) {
            r[0] = (DWORD)((const struct w32sig __far *)f.fn)->fn;
            r[1] = v;
        }
        PUT(out, r, 8);
    }
    return k;
}
static DWORD __far __cdecl s_Mem(DWORD op, DWORD off, DWORD len)
{
    return !w32_mem(ENV, LOWORD(op), off, len);
}
static DWORD __far __cdecl s_Dos(DWORD r)
{
    WORD FAR *rg = MKFP(wt[cur_task].hinst, W32E_REGS);
    (void)r;
    rg[6] = rg[7] = SELOF(rg);          /* DS, ES                         */
    return rg[8] = dos_call(rg) != 0;
}
static DWORD __far __cdecl s_Info(void)
{
    struct w32info FAR *w = MKFP(wt[cur_task].hinst, W32E_IO);
    struct fapi_meminfo FAR *m = MKFP(wt[cur_task].hinst, W32E_IO + 256);
    WORD i, sel = SELOF(m);
    fmemset(w, 0, 512);
    fapi_sel(FAPI_MEMINFO, sel, OFFOF(m), MEMINFO_V61, 0);
    w->ram_kb = m->total_kb32;
    w->free_kb = free_kb();
    w->swap_kb = m->swap_kb;
    w->swapfree_kb = m->swap_kb - m->swapped_kb;
    w->oemcp = fapi_call(FAPI_CODEPAGE, 0, 0, 0);
    w->cpu = win_flags() & 8 ? 4 : 3;           /* WF_CPU486              */
    for (i = 0; i < 26; i++)
        if (GetDriveType(i))
            w->drives |= 1UL << i;
    return 0;
}
/* gemeldete Windows-Version je Programm (Eigenschaften im Programm-Manager) */
DWORD API RegGetDword(LPCSTR path, LPCSTR name, DWORD def);
static DWORD __far __cdecl s_Ver(void)
{
    static const char __far key[] = "HKEY_LOCAL_MACHINE\\SOFTWARE\\AT-DOS\\Windows-Version";
    return RegGetDword(key, MKFP(wt[cur_task].hinst, W32E_IO), 0xFFFFFFFFUL);
}
static DWORD __far __cdecl s_DriveType(DWORD d) { return drive_type(LOWORD(d)); }
/* DosEnvEntry in ein anderes Segment: ein PATH kann laenger sein als fbuf */
extern WORD env_at(WORD i, WORD off, WORD n, WORD ds);
#pragma aux env_at = "push ds" "mov ds,si" "mov ax,24h" 0x9A 0x00 0x00 0x23 0x00 "pop ds" \
    parm [bx] [cx] [dx] [si] value [ax];
#if FAPI_ENVENTRY != 0x24 || FAPI_GATE != 0x23
#error env_at
#endif
static DWORD __far __cdecl s_Env(void)
{
    char FAR *p = MKFP(wt[cur_task].hinst, W32E_IO);
    WORD i, o = 0, l;
    for (i = 0; ; i++) {
        l = env_at(i, W32E_IO + o, FAPI_ENVSIZE, SELOF(p));
        if (NK_FAILED(l) || !l || o + l + 2 + FAPI_ENVSIZE > W32E_IOSZ)
            break;
        o += l + 1;
    }
    p[o] = 0;
    return o + 1;
}
/* laeuft die von WinExec gestartete Task noch? Beendet ist sie erst, wenn die
   Hauptschleife sie abgeraeumt hat (task_reap): vorher sind ihre Dateien noch
   offen, und ihr Rueckgabewert steht noch nicht bereit (w32_pipe_end) */
DWORD __far __cdecl w32_alive(DWORD h)
{
    WORD t;
    for (t = 0; t < NWT; t++)
        if (wt[t].used && wt[t].hinst == LOWORD(h))
            return 1;
    return 0;
}
static DWORD __far __cdecl s_Fault(DWORD code, DWORD eip, DWORD addr)
{
    static const char __far fmt[] = "%s: Ausnahme %08lX bei %08lX (Adresse %08lX). "
                                    "Das Programm wird beendet.";
    _wsprintf(xc_msg, fmt, (LPCSTR)wt[cur_task].name, code, eip, addr);
    glogfs("", xc_msg);
    return s_Exit(255);
}
static DWORD __far __cdecl s_Fail(DWORD p)
{
    static const char __far fmt[] = "%s kann nicht gestartet werden: %s";
    char b[140];
    _wsprintf(xc_msg, fmt, (LPCSTR)wt[cur_task].name, text(p, b, sizeof(b)));
    glogfs("", xc_msg);
    return s_Exit(255);
}
static DWORD __far __cdecl s_Log(DWORD p)
{
    char b[160];
    glogfs("W32: ", text(p, b, sizeof(b)));
    return 0;
}
#define F(name, fn, n) { name, (W32FN)fn, n }
const struct w32imp __far w32_sys[] = {
    F("SysFind", s_Find, 3),
    F("SysMem", s_Mem, 3),
    F("SysDos", s_Dos, 1),
    F("SysInfo", s_Info, 0),
    F("SysEnv", s_Env, 0),
    F("SysDriveType", s_DriveType, 1),
    F("SysAlive", w32_alive, 1),
    F("SysVer", s_Ver, 0),
    F("SysEnt", w32_Ent, 1),
    F("SysCurDir", w32_CurDir, 1),
    F("SysVol", w32_Vol, 1),
    F("SysExec", w32_Exec, 1),
    F("SysHInfo", w32_HInfo, 2),
    F("SysExit", s_Exit, 1),
    F("SysFault", s_Fault, 3),
    F("SysFail", s_Fail, 1),
    F("SysLog", s_Log, 1),
    F("SysThr", w32_Thr, 3),
    F("SysObj", w32_Obj, 3),
    F("SysPipe", w32_Pipe, 3),
    F("SysUtReg", w32_UtReg, 1),
    F("SysUtCall", w32_UtCall, 1),
    F("SysUtFree", w32_UtFree, 1),
    { 0, 0, 0 }
};

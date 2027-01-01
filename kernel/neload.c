/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - NE-Lader (New Executable) mit DLLs (KTEXT5).
 *
 * Grundlage der GUI (docs/GUI-WIN16.md, Stufe 1): Programme und DLLs im
 * NE-Format (Windows 3.x, OS/2 1.x; Open Watcom `format os2`/`windows`).
 *
 * Aufteilung wie OS/2 1.x (Entwurfsfrage 1, Vorschlag A): jeder Task
 * behaelt seine LDT. Segment k einer EXE liegt im Eintrag k + 1 (0 und 1
 * bleiben frei - bei FX-Programmen Code und Daten). Die Segmente der EXE
 * ziehen nach dem Laden in den Programmbereich (segpg.c, exe_move). Eine DLL wird einmal geladen; ihre Segmente
 * bekommen Eintraege von oben aus der LDT, in allen Tasks dieselben
 * (`ne_sh`, seg_alloc und VioGetBuf nehmen sie nie). Jeder Task, der die
 * DLL (auch mittelbar) benutzt, bekommt die Deskriptoren als Alias
 * (D_ALIAS: task_end gibt nur den Eintrag frei); die Seiten gibt erst
 * der letzte Benutzer frei (`refs`, Bitmaske `task.nemods`).
 *
 * Relokationen: intern (fest und ueber die Eintragstabelle), Import ueber
 * Ordinalzahl und Namen (residente, dann nicht residente Namen), additiv
 * und verkettet; LOBYTE, SEGMENT, FAR_ADDR, OFFSET. OSFIXUP (287-Ersatz)
 * wird uebergangen.
 *
 * Stufe 2: Start-Routinen der DLLs laufen im Ring 3 vor dem Programm
 * (Stummel `ne_stubc`, Liste auf dem Stapel der EXE, Abhaengigkeiten
 * zuerst): einmal beim ersten Laden, mit INITINSTANCE (Kopf-Bit 4) oder
 * Instanzdaten je Task. Register wie OS/2 1.x und Windows: AX = Modul-
 * kennung, CX = Heap, DS = ES = DI = Autodata; AX = 0 zurueck beendet das
 * Programm (255). MULTIPLEDATA-DLLs: Datensegmente (Autodata und nicht
 * geteilte) bekommt jeder Task als eigene Kopie unter demselben Selektor
 * (task_end gibt sie wie DosAllocSeg frei). Ressourcen: FAPI_GETRES/
 * FAPI_GETMOD wie DosGetResource/DosGetModHandle von OS/2 1.x (Typ und
 * Kennung als Zahl). Ab 6.5 DosLoadModule (FAPI_MODULE, unten). Noch
 * nicht: Namen als Ressourcenkennung,
 * Win16-Besonderheiten (Selektor-Kacheln, __AHINCR).
 *
 * DLLs werden gesucht: Verzeichnis des ladenden Moduls, dann \DOS\SYSTEM
 * und \DOS des Startlaufwerks, Name = Modulname + ".DLL".
 *
 * Waehrend des Ladens haelt der Lader seine eigene Sperre (ne_lk, Lock-
 * Abbau Teil 1; vorher die Kernelsperre ueber das ganze Laden): die
 * Tabellen und Puffer hier sind global, ein zweiter Task darf nicht
 * dazwischen - andere Tasks laufen aber weiter, waehrend der Lader auf die
 * Platte wartet. Faellt dabei die Benutzerzahl einer DLL auf 0 (Ende eines
 * anderen Tasks), gibt erst ne_ulk sie frei: der Lader kann sie schon
 * gefunden, aber noch nicht angehaengt haben.
 */
#include "kern.h"
#include "mem.h"
#include "ifs.h"
#include "../include/fapi_abi.h"
#include "task.h"
#include "k2.h"                         /* KTEXT5, k2.h zuletzt           */

pg_t __far kf_mem_get(unsigned n);
unsigned __far kf_seg_alloc(int t, unsigned size);
int __far kf_ldt_need(int t, unsigned n);       /* kernel.c: LDT wachsen */
unsigned __far kf_seg_free(int t, unsigned sel);
extern unsigned alloc_units;
extern unsigned char k_alias;
extern unsigned char bkl_hold;
void __far kf_ne_lock(int on);          /* kernel.c: Ladersperre          */
int __far kf_ne_other(void);            /* haelt ein anderer Task sie?    */
extern int sys_drive;

#define NEMOD   15                      /* geladene DLLs                  */
#define NEMSZ   4096U                   /* Platz je DLL im Kernelsegment  */
#define NESEG   32                      /* Segmente je DLL                */
#define NEDEP   16                      /* importierte Module je DLL      */
#define NEDEPTH 3                       /* DLL laedt DLL laedt DLL        */
#define NEMODS  16                      /* Modulverweise je Modul         */
#define NE_EXE  0x8000u                 /* task.nemods: NE-Programm       */

struct neseg {
    unsigned short idx;                 /* LDT-Eintrag (DLL: gemeinsam)   */
    unsigned short pages;
    pg_t           pg;                  /* erste Seite                    */
    unsigned short size;                /* Bytes - 1 (Grenze)            */
    unsigned char  acc;
    unsigned char  inst;                /* Instanzdaten: Kopie je Task    */
    unsigned char  sa;                  /* pg = lineare Seite im Programm-
                                           bereich (DLL, dll_move)       */
};
struct nemod {
    char           name[9];
    unsigned char  used, drive, nseg, ndep;
    unsigned       refs;
    unsigned long  nrpos;               /* nicht residente Namen (Datei)  */
    unsigned       nrlen;
    char           path[96];
    unsigned char  dep[NEDEP];
    struct neseg   seg[NESEG];
    unsigned       flags;               /* Kopf: NEF_*                    */
    unsigned       ics, iip, heap, ads; /* Start-Routine, Heap, Autodata  */
    unsigned char  inited, ninst;       /* Start lief, Instanzsegmente    */
    unsigned long  rpos;                /* Ressourcentabelle (Datei)      */
    unsigned       rlen;
    unsigned       entlen, reslen;      /* Eintragstabelle, residente Namen */
    unsigned char  tab[1];              /* ... bis NEMSZ                  */
};
#define NE_TABOFF ((unsigned)((char *)((struct nemod *)0)->tab - (char *)0))
#define NE_TABMAX (NEMSZ - NE_TABOFF)

unsigned char ne_sh[64];                /* LDT-Eintraege der DLLs (unter 512) */
static unsigned ne_sel;                 /* Kernelsegment der Modultabelle,
                                           erst mit der ersten DLL (ne_tab) */
static unsigned char ne_ok;             /* NEX() aller Tasks vorbereitet  */
#define M(m) ((struct nemod __far *)MK_FP(ne_sel, (m) * NEMSZ))

/* Datei und Ressourcen der EXE je Task (hinter den Modulen) */
struct neexe {
    unsigned char  drive;
    char           path[96];
    unsigned long  rpos;
    unsigned       rlen;
    unsigned short stat;                /* DLLs der EXE (Importe, Bitmaske) */
    unsigned char  dl[NEMOD];           /* DosLoadModule je DLL (Zaehler)   */
};
#define NEX(t) ((struct neexe __far *)MK_FP(TD_SEL(PR(t)), TD_NE))  /* Taskbereich */
typedef char nex_chk[sizeof(struct neexe) <= TD_MISC - TD_NE ? 1 : -1];

/* Ring-3-Stummel fuer die Start-Routinen der DLLs (gemeinsamer Eintrag).
   Stapel: je DLL Kennung, DS, Heap, SI, IP, CS; dann 0, AX, BX, DS, IP, CS
   der EXE. SI = Offset des Paars AX, BX auf dem Stapel (SS:SI), mit dem das
   Programm startet (0, 0): eine Start-Routine darf es setzen, DOSCALLS legt
   dort die Umgebung von OS/2 1.x ab (os2/dosinit.asm); SI = 0 beim Laden
   zur Laufzeit.
     next: pop ax / test ax,ax / jz done / pop ds / pop cx / pop si /
           mov di,ds / push ds / pop es / mov bp,sp / call far [bp] /
           add sp,4 / test ax,ax / jnz next / mov ax,FAPI_EXIT /
           mov bx,255 / call 0023:0000 / jmp $
     done: pop ax / pop bx / pop ds / push ds / pop es / mov cx,ds /
           lsl cx,cx / inc cx / xor bp,bp / retf - CX = Groesse von DGROUP
           wie bei OS/2 (0 = 64 KB): danach richtet Microsoft C den Heap ein
   Ab NE_RSTUB derselbe Lauf fuer DosLoadModule (FAPI_MODULE): hinter der
   Liste liegen Kennung, BP, SI, DI, BX, CX, DX, ES, DS, IP, CS des
   Aufrufers. Scheitert eine Start-Routine (AX = 0): Rest der Liste weg,
   MODULE_FREE der Kennung, AX = FAPI_ERR_DENIED; sonst AX = 0.
     next: (wie oben) ... test ax,ax / jnz next
     fail: pop ax / test ax,ax / jz fd / add sp,10 / jmp fail
     fd:   pop cx / mov ax,FAPI_MODULE / mov bx,MODULE_FREE
           call 0023:0000 / mov ax,FAPI_ERR_DENIED / jmp rest
     done: pop bp / xor ax,ax
     rest: pop bp/si/di/bx/cx/dx/es/ds / retf                         */
#define NE_IREC  6                      /* Worte je DLL in der Liste      */
#define NE_RSTUB 51
static const unsigned char ne_stubc[] = {
    0x58, 0x85, 0xC0, 0x74, 0x20, 0x1F, 0x59, 0x5E, 0x8C, 0xDF, 0x1E, 0x07,
    0x89, 0xE5, 0xFF, 0x5E, 0x00, 0x83, 0xC4, 0x04, 0x85, 0xC0, 0x75, 0xE8,
    0xB8, FAPI_EXIT, 0x00, 0xBB, 0xFF, 0x00, 0x9A, 0x00, 0x00, 0x23, 0x00,
    0xEB, 0xFE,
    0x58, 0x5B, 0x1F, 0x1E, 0x07,
    0x8C, 0xD9, 0x0F, 0x03, 0xC9, 0x41, 0x31, 0xED, 0xCB,
    /* NE_RSTUB */
    0x58, 0x85, 0xC0, 0x74, 0x2E, 0x1F, 0x59, 0x5E, 0x8C, 0xDF, 0x1E, 0x07,
    0x89, 0xE5, 0xFF, 0x5E, 0x00, 0x83, 0xC4, 0x04, 0x85, 0xC0, 0x75, 0xE8,
    0x58, 0x85, 0xC0, 0x74, 0x05, 0x83, 0xC4, 0x0A, 0xEB, 0xF6,
    0x59, 0xB8, FAPI_MODULE, 0x00, 0xBB, MODULE_FREE, 0x00,
    0x9A, 0x00, 0x00, 0x23, 0x00, 0xB8,
    (unsigned char)FAPI_ERR_DENIED, (unsigned char)(FAPI_ERR_DENIED >> 8),
    0xEB, 0x03,
    0x5D, 0x31, 0xC0,
    0x5D, 0x5E, 0x5F, 0x5B, 0x59, 0x5A, 0x07, 0x1F, 0xCB
};
static unsigned ne_stub;                /* LDT-Eintrag des Stummels       */
static pg_t ne_stubpg;

/* Zustand je Ladestufe (EXE -> DLL -> DLL), nicht auf dem Kernelstapel */
struct nectx {
    struct ifs_file f;
    unsigned char   h[64];              /* NE-Kopf                        */
    unsigned long   neoff;
    pg_t            tu;                 /* Tabellen ab dem NE-Kopf        */
    unsigned        tn, tlen, nlen;     /* nlen: Sprachteil hinter tlen   */
    unsigned char   mod[NEMODS];        /* Modulverweis -> Platz          */
    char            path[128];          /* Pfad dieser Stufe              */
};
static struct nectx nc[NEDEPTH];
static struct neseg xseg[NESEG];        /* Segmente der EXE (Stufe 0)     */
static unsigned ne_floor;               /* gemeinsame Eintraege erst ab hier */
static int nd = -1;                     /* aktuelle Stufe                 */
extern unsigned env_sel;
extern int current;
static unsigned char rb[256];           /* Relokationen (32 je Stueck)    */
static char np[IFS_PATHLEN];

#define H16(c, o) ((c)->h[o] | ((unsigned)(c)->h[(o) + 1] << 8))
#define NL_POS     0x34                 /* MZ-Kopf: "NL", Anzahl, Position */
#define NE_ENTTAB  0x04
#define NE_CBENT   0x06
#define NE_FLAGS   0x0C
#define NE_AUTO    0x0E
#define NE_HEAP    0x10
#define NE_STACK   0x12
#define NE_IP      0x14
#define NE_CS      0x16
#define NE_SP      0x18
#define NE_SS      0x1A
#define NE_CSEG    0x1C
#define NE_CMOD    0x1E
#define NE_CBNRES  0x20
#define NE_SEGTAB  0x22
#define NE_RESTAB  0x26
#define NE_MODTAB  0x28
#define NE_IMPTAB  0x2A
#define NE_NRESTAB 0x2C
#define NE_ALIGN   0x32
#define NE_OTHER   0x37
#define NE_RSRCTAB 0x24
#define NEF_LIB    0x8000
#define NEF_MULTI  0x0002               /* Daten je Instanz               */
#define NEF_INITI  0x0004               /* Start-Routine je Task          */
#define NESF_ITER  0x0008               /* Segment: gepackt (EXEPACK)     */
#define NESF_SHARE 0x0020               /* Segment: geteilt (Daten)       */

#define ACC_UCODE  0xFA
#define ACC_UDATA  0xF2
#define USEL(i)    (((i) << 3) | 4 | 3)
#define SH(i)      ((i) < 512 && (ne_sh[(i) >> 3] & (1 << ((i) & 7))))

static void ne_log(const char *a, const char __far *b)
{
    static char m[64];
    unsigned n = 0;
    while (*a && n < 40)
        m[n++] = *a++;
    while (b && *b && n < 62)
        m[n++] = *b++;
    m[n++] = '\n';
    klog(KDATA, (unsigned)m, n);
}

static void desc_put(int t, unsigned idx, unsigned long base, unsigned lim,
                     unsigned char acc, int alias)
{
    struct desc __far *d = LDT(t, idx);
    if (k_alias)
        base += KALIAS;
    d->limit   = lim;
    d->base_lo = (unsigned short)base;
    d->base_hi = (unsigned char)(base >> 16);
    d->access  = acc;
    d->rsv     = (unsigned short)(((base >> 16) & 0xFF00) | (alias ? D_ALIAS : 0));
}

static unsigned long dbase(const struct desc __far *d)
{
    unsigned long b = d->base_lo | ((unsigned long)d->base_hi << 16) |
                      ((unsigned long)(d->rsv & 0xFF00) << 16);
    return k_alias ? b - KALIAS : b;
}

/* Tabellen der aktuellen Stufe (SCRATCH, nach jeder DLL neu legen) */
static void tmap(struct nectx *c)
{
    scratch_map(PG_LIN(c->tu), c->tn * MEM_PAGE - 1);
}
static unsigned t8(unsigned o)
{
    return *(unsigned char __far *)MK_FP(SCRATCH, o);
}
static unsigned t16(unsigned o)
{
    return t8(o) | (t8(o + 1) << 8);
}

static int nread(struct ifs_file __far *f, unsigned long pos, unsigned sel,
                 unsigned off, unsigned len)
{
    return ifs_read(f, pos, sel, off, len) == (int)len ? 0 : -1;
}

/* Gepacktes Segment (LINK /EXEPACK, NESF_ITER) ab Dateistelle fo nach
   SCRATCH2:0, hoechstens sz Byte. Saetze: Anzahl, Laenge, Daten */
static int nread_iter(struct ifs_file __far *f, unsigned long fo,
                      unsigned long len, unsigned long sz)
{
    static unsigned short r[2];
    unsigned long o = 0;
    unsigned a, b;
    while (len >= 4) {
        if (nread(f, fo, KDATA, (unsigned)r, 4))
            return -1;
        fo += 4;
        len -= 4;
        a = r[0];
        b = r[1];
        if (!a || !b)
            continue;
        if (b > len || o + b > sz || nread(f, fo, SCRATCH2, (unsigned)o, b))
            return -1;
        fo += b;
        len -= b;
        o += b;
        while (--a) {
            if (o + b > sz)
                return -1;
            far_copy(SCRATCH2, (unsigned)o, SCRATCH2, (unsigned)o - b, b);
            o += b;
        }
    }
    return 0;
}

/* Ordinalzahl -> Segment (1..) und Offset aus einer Eintragstabelle
   (Selektor/Offset). 0 = nicht gefunden, ENT_CONST = Konstante (FEh, z. B.
   DOSHUGEINCR von OS/2 1.x): *eoff ist ihr Wert, ein Segment hat sie nicht */
#define ENT_CONST   0xFE
static unsigned ent_find(unsigned sel, unsigned off, unsigned len, unsigned ord,
                         unsigned *eoff)
{
    unsigned char __far *p = MK_FP(sel, off);
    unsigned i = 0, n, type, o = 1, sz;
    while (i < len) {
        n = p[i];
        if (!n)
            return 0;
        type = p[i + 1];
        i += 2;
        if (type == 0) {                        /* leere Ordinalzahlen   */
            o += n;
            continue;
        }
        sz = type == 0xFF ? 6 : 3;
        if (ord >= o && ord < o + n) {
            i += (ord - o) * sz;
            if (type == 0xFF) {                 /* beweglich: Flags, INT 3Fh, Seg, Ofs */
                *eoff = p[i + 4] | (p[i + 5] << 8);
                return p[i + 3];
            }
            *eoff = p[i + 1] | (p[i + 2] << 8);
            return type;
        }
        o += n;
        i += n * sz;
    }
    return 0;
}

/* Name (Pascal-Zeichenkette nm) in einer Namenstabelle (sel:off, len)
   -> Ordinalzahl, 0 = nicht da */
static unsigned name_find(unsigned sel, unsigned off, unsigned len,
                          const unsigned char __far *nm)
{
    unsigned char __far *p = MK_FP(sel, off);
    unsigned i = 0, k, n, ln = nm[0];
    while (i < len && (n = p[i]) != 0) {
        if (n == ln) {
            for (k = 0; k < n; k++) {
                unsigned a = p[i + 1 + k], b = nm[1 + k];
                if (a >= 'a' && a <= 'z') a -= 32;
                if (b >= 'a' && b <= 'z') b -= 32;
                if (a != b)
                    break;
            }
            if (k == n)
                return p[i + 1 + n] | (p[i + 2 + n] << 8);
        }
        i += n + 3;
    }
    return 0;
}

/* Name (Pascal) -> Ordinalzahl in DLL dm: residente, dann nicht residente
   Namen (aus der Datei). 0 = nicht da, 0xFFFF = Datei nicht lesbar */
static unsigned ord_byname(int dm, const unsigned char __far *nm)
{
    struct ifs_file nf;
    unsigned ln, j, ord;
    unsigned char tmp[8];
    unsigned long p, e;
    ord = name_find(ne_sel, dm * NEMSZ + NE_TABOFF + M(dm)->entlen,
                    M(dm)->reslen, nm);
    if (ord || !M(dm)->nrlen)
        return ord;
    p = M(dm)->nrpos;
    e = p + M(dm)->nrlen;
    for (j = 0; M(dm)->path[j] && j < IFS_PATHLEN - 1; j++)
        np[j] = M(dm)->path[j];
    np[j] = 0;
    if (ifs_open(M(dm)->drive, np, &nf))
        return 0xFFFF;
    while (p < e && !ord) {
        if (nread(&nf, p, KDATA, (unsigned)tmp, 1) || !tmp[0])
            break;
        ln = tmp[0];
        if (ln == nm[0] && nread(&nf, p + 1, KDATA, (unsigned)np, ln + 2) == 0) {
            for (j = 0; j < ln; j++) {
                unsigned x = (unsigned char)np[j], y = nm[1 + j];
                if (x >= 'a' && x <= 'z') x -= 32;
                if (y >= 'a' && y <= 'z') y -= 32;
                if (x != y)
                    break;
            }
            if (j == ln)
                ord = (unsigned char)np[ln] | ((unsigned char)np[ln + 1] << 8);
        }
        p += ln + 3;
    }
    ifs_close(&nf);
    return ord;
}

/* gemeinsamen LDT-Eintrag holen: in keiner LDT belegt, von oben */
static unsigned sh_alloc(void)
{
    unsigned i;
    int t;
    /* gemeinsame Eintraege nur unter 512 (ne_sh, Platz in DGROUP) */
    for (i = (nldt > 512 ? 512 : nldt) - 1; i >= ne_floor && i >= 2; i--) {
        if (SH(i))
            continue;
        for (t = 0; t < NTASK; t++)
            if (task[t].state != T_FREE && !task[t].v86 && LDT(t, i)->access)
                break;
        if (t == NTASK) {
            ne_sh[i >> 3] |= (unsigned char)(1 << (i & 7));
            return i;
        }
    }
    return 0;
}

static void mod_free(int m)
{
    struct nemod __far *p = M(m);
    unsigned k;
    for (k = 0; k < p->nseg; k++) {
        if (p->seg[k].pg) {
            if (p->seg[k].sa)
                sa_free(p->seg[k].pg);
            else
                mem_free(p->seg[k].pg, p->seg[k].pages);
            image_units -= p->seg[k].pages;
        }
        if (p->seg[k].idx)
            ne_sh[p->seg[k].idx >> 3] &= (unsigned char)~(1 << (p->seg[k].idx & 7));
    }
    p->used = 0;
}

/* PROCFS: DLL auf Platz m -> 1 belegt, 0 frei, -1 Ende */
int __far ne_pfs(unsigned m, const char __far **path, unsigned *refs, unsigned *nseg)
{
    if (!ne_sel || m >= NEMOD)
        return -1;
    if (!M(m)->used)
        return 0;
    *path = M(m)->path;
    *refs = M(m)->refs;
    *nseg = M(m)->nseg;
    return 1;
}

/* PROCFS: LDT-Eintrag idx gehoert zu Segment *seg (ab 1) einer DLL -> 1 */
int __far ne_pfseg(unsigned idx, const char __far **name, unsigned *seg)
{
    unsigned m, k;
    if (ne_sel && NE_SH(idx))
        for (m = 0; m < NEMOD; m++)
            for (k = 0; M(m)->used && k < M(m)->nseg; k++)
                if (M(m)->seg[k].idx == idx) {
                    *name = M(m)->name;
                    *seg = k + 1;
                    return 1;
                }
    return 0;
}

/* MEM: Seiten aller geladenen DLLs (in image_units enthalten) */
unsigned long __far ne_pages(void)
{
    unsigned long n = ne_stubpg ? 1 : 0;
    unsigned m, k;
    for (m = 0; ne_sel && m < NEMOD; m++)
        if (M(m)->used)
            for (k = 0; k < M(m)->nseg; k++)
                if (M(m)->seg[k].pg && !M(m)->seg[k].sa)
                    n += M(m)->seg[k].pages;    /* Programmbereich: dort */
    return n;
}

/* Benutzer weg: frei, ausser ein anderer Task laedt gerade (ne_lk) */
static void mod_drop(int m)
{
    if (--M(m)->refs == 0 && !kf_ne_other())
        mod_free(m);
}

/* Ladersperre nehmen/abgeben; beim Abgeben DLLs ohne Benutzer frei */
static void ne_lk(void)
{
    kf_ne_lock(1);
}

static void ne_ulk(void)
{
    int m;
    if (ne_sel)
        for (m = 0; m < NEMOD; m++)
            if (M(m)->used && !M(m)->refs)
                mod_free(m);
    kf_ne_lock(0);
}

/* fertig geladenes EXE-Segment in den Programmbereich (segpg.c): Seiten
   einzeln, auslagerbar; geht das nicht, bleibt es am Stueck. Danach
   g->sa = 1, g->pg = lineare Seite */
static void exe_move(int t, struct neseg *g)
{
    unsigned long lp, n = (unsigned long)g->size + 1;
    unsigned h;
    if (!g->pg || g->sa || !(lp = sa_new(g->pages, 0)))
        return;
    scratch_map(PG_LIN(g->pg), g->pages * MEM_PAGE - 1);
    h = n > 0x8000UL ? 0x8000U : (unsigned)n;
    if (sa_fill(lp, 0, SCRATCH, 0, h) ||
        (n > h && (scratch_map(PG_LIN(g->pg), g->pages * MEM_PAGE - 1),
                   sa_fill(lp, h, SCRATCH, h, (unsigned)(n - h))))) {
        sa_free(lp);
        return;
    }
    sa_desc(LDT(t, g->idx), lp, g->size, g->acc, 0);
    mem_free(g->pg, g->pages);
    g->pg = lp;
    g->sa = 1;
}

/* fertig geladenes, gemeinsames DLL-Segment in den Programmbereich: alle
   Tasks sehen dieselbe lineare Adresse (das Verzeichnis ab 1 GB teilen
   sie), Seiten einzeln und auslagerbar; geht das nicht, bleibt es am
   Stueck. Vorlagen der Instanzdaten bleiben (inst_copy liest physisch) */
static void dll_move(struct neseg __far *g)
{
    unsigned long lp, n = (unsigned long)g->size + 1;
    unsigned h;
    if (!g->pg || g->inst || g->sa || !(lp = sa_new(g->pages, 0)))
        return;
    scratch_map(PG_LIN(g->pg), g->pages * MEM_PAGE - 1);
    h = n > 0x8000UL ? 0x8000U : (unsigned)n;
    if (sa_fill(lp, 0, SCRATCH, 0, h) ||
        (n > h && (scratch_map(PG_LIN(g->pg), g->pages * MEM_PAGE - 1),
                   sa_fill(lp, h, SCRATCH, h, (unsigned)(n - h))))) {
        sa_free(lp);
        return;
    }
    mem_free(g->pg, g->pages);
    g->pg = lp;
    g->sa = 1;
}

/* Instanzkopie eines Segments fuer Task t (Vorlage = Segment der DLL) */
static int inst_copy(int t, struct neseg __far *g)
{
    pg_t u = kf_mem_get(g->pages);
    unsigned long n = (unsigned long)g->size + 1;
    if (!u)
        return -1;
    scratch_map(PG_LIN(g->pg), g->pages * MEM_PAGE - 1);
    scratch2_map(PG_LIN(u), g->pages * MEM_PAGE - 1);
    if (n > 0x8000UL) {
        far_copy(SCRATCH2, 0, SCRATCH, 0, 0x8000U);
        far_copy(SCRATCH2, 0x8000U, SCRATCH, 0x8000U, (unsigned)(n - 0x8000UL));
    } else
        far_copy(SCRATCH2, 0, SCRATCH, 0, (unsigned)n);
    desc_put(t, g->idx, PG_LIN(u), g->size, g->acc, 0);
    alloc_units += g->pages;
    return 0;
}

/* Task t bekommt DLL m (und was sie importiert); -1 = kein Speicher */
static int attach(int t, int m)
{
    struct nemod __far *p = M(m);
    unsigned k;
    if (task[t].nemods & (1u << m))
        return 0;
    task[t].nemods |= 1u << m;
    p->refs++;
    for (k = 0; k < p->nseg; k++)
        if (p->seg[k].inst) {
            if (inst_copy(t, &p->seg[k]))
                return -1;
        } else if (p->seg[k].sa)
            sa_desc(LDT(t, p->seg[k].idx), p->seg[k].pg, p->seg[k].size,
                    p->seg[k].acc, D_ALIAS);
        else
            desc_put(t, p->seg[k].idx, PG_LIN(p->seg[k].pg), p->seg[k].size,
                     p->seg[k].acc, 1);
    for (k = 0; k < p->ndep; k++)
        if (attach(t, p->dep[k]))
            return -1;
    return 0;
}

/* Start-Routinen fuer Task t sammeln (Abhaengigkeiten zuerst) */
static unsigned char ilist[NEMOD];
static unsigned nil, iseen;
static void init_collect(int m)
{
    struct nemod __far *p = M(m);
    unsigned k;
    if (iseen & (1u << m))
        return;
    iseen |= 1u << m;
    for (k = 0; k < p->ndep; k++)
        init_collect(p->dep[k]);
    if (p->ics && (!p->inited || (p->flags & NEF_INITI) || p->ninst)) {
        p->inited = 1;
        ilist[nil++] = (unsigned char)m;
    }
}

/* Task t gibt seine DLLs ab (task_end; Eintraege sind schon leer) */
void __far ne_task_end(int t)
{
    int m;
    if (!ne_ok)
        return;
    NEX(t)->drive = 0xFF;
    NEX(t)->stat = 0;
    for (m = 0; m < NEMOD; m++)
        NEX(t)->dl[m] = 0;
    for (m = 0; ne_sel && m < NEMOD; m++)
        if (task[t].nemods & (1u << m)) {
            mod_drop(m);
        }
    task[t].nemods = 0;
}

/* n-tes Verzeichnis aus LIBPATH= (OS/2) und dahinter PATH= (Windows sucht
   DLLs auch dort) des ladenden Programms nach np, mit \\ am Ende.
   -> Laenge, 0 = keines mehr; *d Laufwerk */
static unsigned lib_dir(unsigned n, int *d)
{
    static const char v[2][9] = { "LIBPATH=", "PATH=" };
    const char __far *e = current < 0 ? (const char __far *)MK_FP(env_sel, 0) :
                          (const char __far *)MK_FP(TD_SEL(PR(current)), TD_ENV);
    unsigned i, j, k, w;
    char a;
    for (w = 0; w < 2; w++) {
        for (i = 0; e[i]; i++) {
            for (k = 0; v[w][k] && e[i + k] == v[w][k]; k++)
                ;
            if (!v[w][k])
                break;
            while (e[i])
                i++;
        }
        if (!e[i])
            continue;
        for (i += k; e[i]; i += e[i] != 0) {
            for (k = i; e[i] && e[i] != ';'; i++)
                ;
            if (i - k < 3 || i - k > IFS_PATHLEN - 14 || e[k + 1] != ':' ||
                (e[k + 2] != '\\' && e[k + 2] != '/') || n--)
                continue;
            *d = (e[k] & 0xDF) - 'A';
            for (j = 0, k += 2; k < i; k++) {
                a = e[k];
                np[j++] = a == '/' ? '\\' : a >= 'a' && a <= 'z' ? a - 32 : a;
            }
            if (np[j - 1] != '\\')
                np[j++] = '\\';
            return j;
        }
    }
    return 0;
}

static int ne_do(int t, int drive, const char *path, int m, struct ne_start *st);
static int ne_init(void);
static int ne_tab(void);

/* Modulname aus der Tabelle der Stufe c (Pascal bei imptab + o) -> Platz
   der geladenen DLL; laedt sie nach */
static int mod_get(struct nectx *c, int t, int drive, const char *path, unsigned o)
{
    char nm[9];
    unsigned n = t8(o), i, k;
    int m, d, free_m = -1;
    if (n == 0 || n > 8)
        return -1;
    for (i = 0; i < n; i++) {
        nm[i] = (char)t8(o + 1 + i);
        if (nm[i] >= 'a' && nm[i] <= 'z')
            nm[i] -= 32;
    }
    nm[n] = 0;
    if (ne_tab())
        return -1;
    for (m = 0; m < NEMOD; m++) {
        if (!M(m)->used) {
            if (free_m < 0)
                free_m = m;
            continue;
        }
        for (k = 0; k <= n && M(m)->name[k] == nm[k]; k++)
            ;
        if (k > n)
            return m;
    }
    if (free_m < 0 || nd + 1 >= NEDEPTH) {
        ne_log("NE: kein Platz fuer DLL ", (char __far *)nm);
        return -1;
    }
    /* suchen: Verzeichnis des Ladenden, \DOS\SYSTEM, \DOS, LIBPATH, PATH */
    for (k = 0; ; k++) {
        const char *pre = k == 1 ? "\\DOS\\SYSTEM\\" : "\\DOS\\";
        unsigned j = 0;
        d = drive;
        if (k == 0) {
            for (i = 0; path[i]; i++)
                ;
            while (i && path[i - 1] != '\\')
                i--;
            for (j = 0; j < i && j < IFS_PATHLEN - 14; j++)
                np[j] = path[j];
        } else if (k > 2) {
            if ((j = lib_dir(k - 3, &d)) == 0)
                break;
        } else {
            d = sys_drive;
            while (*pre)
                np[j++] = *pre++;
        }
        for (i = 0; i < n; i++)
            np[j++] = nm[i];
        np[j++] = '.'; np[j++] = 'D'; np[j++] = 'L'; np[j++] = 'L';
        np[j] = 0;
        M(free_m)->used = 1;
        for (i = 0; i <= n; i++)
            M(free_m)->name[i] = nm[i];
        if (ne_do(t, d, np, free_m, 0) == 0) {
            tmap(c);
            return free_m;
        }
        M(free_m)->used = 0;
        tmap(c);
    }
    ne_log("NE: DLL nicht geladen: ", (char __far *)nm);
    return -1;
}

/* Wert eines Ziels: Selektor:Offset (Segment 1.. des Moduls) */
static unsigned seg_sel(struct nectx *c, int m, unsigned s)
{
    if (s == 0 || s > H16(c, NE_CSEG))
        return 0;
    return USEL(m < 0 ? s + 1 : M(m)->seg[s - 1].idx);  /* EXE: k + 2 */
}

/* Relokationen eines Segments anwenden */
static int reloc(struct nectx *c, int m, unsigned k, unsigned long rpos)
{
    unsigned n, i, j, cnt, src, fl, off, a, b, sel, val, nxt;
    struct neseg *sg = m < 0 ? &xseg[k] : 0;
    pg_t pg = m < 0 ? sg->pg : M(m)->seg[k].pg;
    unsigned pages = m < 0 ? sg->pages : M(m)->seg[k].pages;
    unsigned char __far *s;
    if (nread(&c->f, rpos, KDATA, (unsigned)rb, 2))
        return -1;
    cnt = rb[0] | (rb[1] << 8);
    rpos += 2;
    while (cnt) {
        n = cnt > 32 ? 32 : cnt;
        if (nread(&c->f, rpos, KDATA, (unsigned)rb, n * 8))
            return -1;
        rpos += n * 8;
        cnt -= n;
        for (i = 0; i < n; i++) {
            unsigned char *r = rb + i * 8;
            src = r[0];
            fl = r[1];
            off = r[2] | (r[3] << 8);
            a = r[4] | (r[5] << 8);
            b = r[6] | (r[7] << 8);
            tmap(c);
            switch (fl & 3) {
            case 0:                             /* intern                */
                if ((a & 0xFF) == 0xFF) {       /* beweglich: Ordinalzahl */
                    unsigned eo, es = ent_find(SCRATCH, H16(c, NE_ENTTAB),
                                               H16(c, NE_CBENT), b, &eo);
                    sel = seg_sel(c, m, es);
                    val = eo;
                } else {
                    sel = seg_sel(c, m, a & 0xFF);
                    val = b;
                }
                break;
            case 1:                             /* Import: Ordinalzahl   */
            case 2: {                           /* Import: Name          */
                int dm;
                unsigned es, eo, ord = b;
                if (a == 0 || a > NEMODS || a > H16(c, NE_CMOD))
                    return -1;
                dm = c->mod[a - 1];
                if ((fl & 3) == 2) {
                    ord = ord_byname(dm, MK_FP(SCRATCH, H16(c, NE_IMPTAB) + b));
                    if (ord == 0xFFFF)
                        return -1;
                    tmap(c);
                    if (!ord) {
                        ne_log("NE: Name fehlt in ", M(dm)->name);
                        return -1;
                    }
                }
                es = ent_find(ne_sel, dm * NEMSZ + NE_TABOFF,
                              M(dm)->entlen, ord, &eo);
                if (es == ENT_CONST) {          /* nur als Zahl brauchbar */
                    if (src != 0 && src != 5)
                        return -1;
                    sel = 1;
                    val = eo;
                    break;
                }
                if (!es || es > M(dm)->nseg) {
                    ne_log("NE: Ordinalzahl fehlt in ", M(dm)->name);
                    return -1;
                }
                sel = USEL(M(dm)->seg[es - 1].idx);
                val = eo;
                break;
            }
            default:                            /* OSFIXUP: uebergehen   */
                continue;
            }
            if (!sel)
                return -1;
            scratch2_map(PG_LIN(pg), pages * MEM_PAGE - 1);
            s = MK_FP(SCRATCH2, 0);
            for (j = 0; j < 4096; j++) {        /* Kette (hoechstens 4096) */
                if ((unsigned long)off + (src == 3 ? 4 : src == 0 ? 1 : 2) >
                    (unsigned long)pages * MEM_PAGE)
                    return -1;
                nxt = src ? s[off] | (s[off + 1] << 8) : 0;
                switch (src) {
                case 0:                         /* LOBYTE                */
                    s[off] = (unsigned char)(fl & 4 ? s[off] + val : val);
                    break;
                case 2:                         /* SEGMENT               */
                    s[off] = (unsigned char)sel;
                    s[off + 1] = (unsigned char)(sel >> 8);
                    break;
                case 3:                         /* FAR_ADDR              */
                    if (fl & 4)
                        val += nxt;
                    s[off] = (unsigned char)val;
                    s[off + 1] = (unsigned char)(val >> 8);
                    s[off + 2] = (unsigned char)sel;
                    s[off + 3] = (unsigned char)(sel >> 8);
                    break;
                case 5:                         /* OFFSET                */
                    if (fl & 4)
                        val += nxt;
                    s[off] = (unsigned char)val;
                    s[off + 1] = (unsigned char)(val >> 8);
                    break;
                default:
                    return -1;
                }
                if ((fl & 4) || src == 0 || nxt == 0xFFFF)
                    break;
                off = nxt;
            }
        }
    }
    return 0;
}

/* Modul laden: m < 0 EXE in Task t (Start nach st), sonst DLL in Platz m */
static int ne_do(int t, int drive, const char *path, int m, struct ne_start *st)
{
    struct nectx *c;
    unsigned long fo, sz, npos = 0;
    unsigned k, ns, al, fl, len, mn, i, tlen, auto_s, nmod, exe_ss;
    int err = EXEC_ERR_FORMAT, r;
    if (nd + 1 >= NEDEPTH)
        return EXEC_ERR_FORMAT;
    c = &nc[++nd];
    c->tu = 0;
    for (i = 0; path[i] && i < sizeof(c->path) - 1; i++)
        c->path[i] = path[i];
    c->path[i] = 0;
    path = c->path;
    if (m < 0)
        for (k = 0; k < NESEG; k++)
            xseg[k].pg = 0, xseg[k].idx = 0, xseg[k].sa = 0;
    if (m >= 0) {
        M(m)->nseg = M(m)->ndep = 0;
        M(m)->refs = 0;
    }
    if (ifs_open(drive, path, &c->f)) {
        nd--;
        if (m >= 0)
            mod_free(m);
        return EXEC_ERR_NOTFOUND;
    }
    if (nread(&c->f, 0, KDATA, (unsigned)c->h, 64) || c->h[0] != 'M' || c->h[1] != 'Z')
        goto out;
    c->neoff = c->h[0x3C] | ((unsigned long)c->h[0x3D] << 8) |
               ((unsigned long)c->h[0x3E] << 16) | ((unsigned long)c->h[0x3F] << 24);
    /* uebersetzte Texte (tools/nls.py ne): Liste der Sprache LANG= suchen */
    c->nlen = 0;
    i = nls_lang();
    if (i && c->h[NL_POS] == 'N' && c->h[NL_POS + 1] == 'L') {
        k = H16(c, NL_POS + 2);
        npos = H16(c, NL_POS + 4) | ((unsigned long)H16(c, NL_POS + 6) << 16);
        for (; k; k--, npos += 8) {
            if (nread(&c->f, npos, KDATA, (unsigned)c->h, 8))
                break;
            if (H16(c, 0) == i) {
                c->nlen = H16(c, 2);
                npos = H16(c, 4) | ((unsigned long)H16(c, 6) << 16);
                break;
            }
        }
    }
    if (nread(&c->f, c->neoff, KDATA, (unsigned)c->h, 64) || c->h[0] != 'N' || c->h[1] != 'E')
        goto out;
    fl = H16(c, NE_FLAGS);
    if ((m >= 0) != ((fl & NEF_LIB) != 0))
        goto out;                               /* DLL als EXE o. ae.     */
    ns = H16(c, NE_CSEG);
    nmod = H16(c, NE_CMOD);
    al = H16(c, NE_ALIGN);
    if (!al)
        al = 9;
    if (ns == 0 || ns > NESEG || nmod > NEMODS || al > 15 ||
        (m < 0 && !kf_ldt_need(t, ns + 2))) {
        ne_log("NE: zu viele Segmente/Module ", 0);
        goto out;
    }
    if (m < 0)
        ne_floor = ns + 2;
    tlen = H16(c, NE_ENTTAB) + H16(c, NE_CBENT);
    if (tlen < H16(c, NE_IMPTAB) || tlen > 0xF000U)
        goto out;
    c->tlen = tlen;
    if (c->nlen > 0xF000U - tlen)
        c->nlen = 0;
    c->tn = PAGES(tlen + c->nlen);
    c->tu = kf_mem_get(c->tn);
    if (!c->tu) {
        err = EXEC_ERR_NOMEM;
        goto out;
    }
    tmap(c);
    if (nread(&c->f, c->neoff, SCRATCH, 0, tlen))
        goto out;
    if (c->nlen && nread(&c->f, npos, SCRATCH, tlen, c->nlen))
        c->nlen = 0;                            /* dann eben deutsch      */

    /* 1. importierte Module (laden ueberschreibt SCRATCH: danach tmap) */
    for (i = 0; i < nmod; i++) {
        r = mod_get(c, t, drive, path, H16(c, NE_IMPTAB) +
                    t16(H16(c, NE_MODTAB) + 2 * i));
        if (r < 0) {
            err = EXEC_ERR_DLL;
            goto out;
        }
        c->mod[i] = (unsigned char)r;
        if (m >= 0 && M(m)->ndep < NEDEP)
            M(m)->dep[M(m)->ndep++] = (unsigned char)r;
    }

    /* 2. Segmente anlegen und fuellen. Selektoren vorab fuer alle: die
       Relokationen laufen je Segment und verweisen auch nach vorn */
    if (m >= 0)
        for (k = 0; k < ns; k++) {
            M(m)->seg[k].pg = 0;
            M(m)->seg[k].sa = 0;
            M(m)->seg[k].pages = 0;
            M(m)->seg[k].idx = sh_alloc();
            M(m)->nseg = k + 1;
            if (!M(m)->seg[k].idx) {
                ne_log("NE: LDT voll ", 0);
                err = EXEC_ERR_NOMEM;
                goto out;
            }
        }
    auto_s = H16(c, NE_AUTO);
    exe_ss = H16(c, NE_SS) ? H16(c, NE_SS) : auto_s;
    for (k = 0; k < ns; k++) {
        struct neseg g;
        unsigned o = H16(c, NE_SEGTAB) + k * 8, iter;
        tmap(c);
        fo = (unsigned long)t16(o) << al;
        len = t16(o + 2);
        mn = t16(o + 6);
        if (!len && mn)                 /* leeres Segment mit Dateistelle */
            fo = 0;                     /* (TLINK); 64 KB nur mit mn = 0  */
        g.acc = (t16(o + 4) & 1) ? ACC_UDATA : ACC_UCODE;
        g.sa = 0;
        iter = t16(o + 4) & NESF_ITER;
        g.inst = (unsigned char)(m >= 0 && (fl & NEF_MULTI) && (t16(o + 4) & 1) &&
                                 (k + 1 == auto_s || !(t16(o + 4) & NESF_SHARE)));
        sz = mn ? mn : 0x10000UL;
        if (fo && len && len > sz)
            sz = len;
        if (k + 1 == auto_s)
            sz += (unsigned long)H16(c, NE_HEAP) + (m < 0 ? H16(c, NE_STACK) : 0);
        if (sz > 0x10000UL)
            sz = 0x10000UL;
        g.size = (unsigned short)(sz - 1);
        g.pages = PAGES(sz);
        g.pg = kf_mem_get(g.pages);
        if (!g.pg) {
            err = EXEC_ERR_NOMEM;
            goto out;
        }
        g.idx = m < 0 ? k + 2 : M(m)->seg[k].idx;
        if (m < 0) {
            xseg[k] = g;
            alloc_units += g.pages;
        } else {
            M(m)->seg[k] = g;
            image_units += g.pages;
        }
        scratch2_map(PG_LIN(g.pg), g.pages * MEM_PAGE - 1);
        zero_seg(SCRATCH2, g.pages * (MEM_PAGE / 2));
        if (fo) {
            unsigned long dl = len ? len : 0x10000UL;
            if (iter) {
                if (nread_iter(&c->f, fo, dl, sz))
                    goto out;
            } else if (dl > 0x8000UL) {
                if (nread(&c->f, fo, SCRATCH2, 0, 0x8000U) ||
                    nread(&c->f, fo + 0x8000UL, SCRATCH2, 0x8000U, (unsigned)(dl - 0x8000UL)))
                    goto out;
            } else if (nread(&c->f, fo, SCRATCH2, 0, (unsigned)dl))
                goto out;
        }
        if (fo && c->nlen) {
            tmap(c);
            nls_ne(k + 1, sz, tlen, tlen + c->nlen);
        }
        /* 3. Relokationen gleich je Segment (sie brauchen von anderen
           Segmenten nur die Selektoren), danach in den Programmbereich:
           so liegt beim Laden nicht das ganze Programm im RAM (GUI.EXE
           675 KB passte mit 2 MB nicht). Stapelsegment der EXE erst am
           Ende (DLL-Start schreibt hinein), Instanzdaten bleiben. */
        tmap(c);
        if (fo && (t16(o + 4) & 0x100) &&
            reloc(c, m, k, fo + (len ? len : 0x10000UL))) {
            ne_log("NE: Relokation gescheitert ", m >= 0 ? M(m)->name : 0);
            err = EXEC_ERR_DLL;                 /* meist fehlender Import  */
            goto out;
        }
        if (m >= 0)
            dll_move(&M(m)->seg[k]);
        else if (k + 1 != exe_ss)
            exe_move(t, &xseg[k]);
    }

    tmap(c);
    if (m >= 0) {                               /* DLL: Tabellen merken  */
        unsigned el = H16(c, NE_CBENT), ro = H16(c, NE_RESTAB);
        unsigned rl = H16(c, NE_MODTAB) - ro;
        unsigned char __far *d = M(m)->tab;
        if ((unsigned long)el + rl > NE_TABMAX) {
            ne_log("NE: Tabellen zu gross ", M(m)->name);
            goto out;
        }
        for (i = 0; i < el; i++)
            d[i] = (unsigned char)t8(H16(c, NE_ENTTAB) + i);
        for (i = 0; i < rl; i++)
            d[el + i] = (unsigned char)t8(ro + i);
        M(m)->entlen = el;
        M(m)->reslen = rl;
        M(m)->nrpos = c->h[NE_NRESTAB] | ((unsigned long)c->h[NE_NRESTAB + 1] << 8) |
                      ((unsigned long)c->h[NE_NRESTAB + 2] << 16) |
                      ((unsigned long)c->h[NE_NRESTAB + 3] << 24);
        M(m)->nrlen = H16(c, NE_CBNRES);
        M(m)->flags = fl;
        M(m)->ics = H16(c, NE_CS) <= ns ? H16(c, NE_CS) : 0;
        M(m)->iip = H16(c, NE_IP);
        M(m)->heap = H16(c, NE_HEAP);
        M(m)->ads = auto_s <= ns ? auto_s : 0;
        M(m)->inited = 0;
        M(m)->ninst = 0;
        for (k = 0; k < ns; k++)
            M(m)->ninst += M(m)->seg[k].inst;
        M(m)->rpos = c->neoff + H16(c, NE_RSRCTAB);
        M(m)->rlen = ro - H16(c, NE_RSRCTAB);
        M(m)->drive = (unsigned char)drive;
        for (i = 0; path[i] && i < sizeof(M(m)->path) - 1; i++)
            M(m)->path[i] = path[i];
        M(m)->path[i] = 0;
    } else {                                    /* EXE: Task einrichten  */
        unsigned cs = H16(c, NE_CS), ss = H16(c, NE_SS), sp = H16(c, NE_SP);
        if (cs == 0 || cs > ns || ss > ns || auto_s > ns)
            goto out;
        if (ss == 0)
            ss = auto_s;
        if (ss == 0)
            goto out;
        for (k = 0; k < ns; k++)
            if (!xseg[k].sa)
                desc_put(t, xseg[k].idx, PG_LIN(xseg[k].pg), xseg[k].size,
                         xseg[k].acc, 0);
        nil = 0;
        iseen = 0;
        for (i = 0; i < nmod; i++)
            init_collect(c->mod[i]);
        for (i = 0; i < nmod; i++)
            if (attach(t, c->mod[i])) {
                err = EXEC_ERR_NOMEM;
                goto out;
            }
        st->cs = USEL(cs + 1);
        st->ip = H16(c, NE_IP);
        st->ss = USEL(ss + 1);
        st->sp = sp ? sp : (unsigned)(xseg[ss - 1].size + 1);    /* 64 KB -> 0 */
        st->ds = auto_s ? USEL(auto_s + 1) : st->ss;
        st->lfn = (unsigned char)(c->h[NE_OTHER] & 1);
        NEX(t)->drive = (unsigned char)drive;
        for (i = 0; path[i] && i < sizeof(NEX(t)->path) - 1; i++)
            NEX(t)->path[i] = path[i];
        NEX(t)->path[i] = 0;
        NEX(t)->rpos = c->neoff + H16(c, NE_RSRCTAB);
        NEX(t)->rlen = H16(c, NE_RESTAB) - H16(c, NE_RSRCTAB);
        task[t].nemods |= NE_EXE;
        if (nil) {                              /* Start-Routinen zuerst  */
            unsigned w = nil * NE_IREC + 6, sp2 = st->sp - w * 2, q;
            unsigned short __far *s;
            if (!ne_stub || (unsigned long)xseg[ss - 1].size + 1 < w * 2 + 64U) {
                ne_log("NE: kein Platz fuer DLL-Start ", 0);
                goto out;
            }
            desc_put(t, ne_stub, PG_LIN(ne_stubpg), sizeof(ne_stubc) - 1, ACC_UCODE, 1);
            scratch2_map(PG_LIN(xseg[ss - 1].pg), xseg[ss - 1].pages * MEM_PAGE - 1);
            s = MK_FP(SCRATCH2, sp2);
            for (i = 0, q = 0; i < nil; i++) {
                struct nemod __far *p = M(ilist[i]);
                s[q++] = ilist[i] + 1;          /* Modulkennung           */
                s[q++] = p->ads ? USEL(p->seg[p->ads - 1].idx) : 0;
                s[q++] = p->heap;
                s[q++] = sp2 + (nil * NE_IREC + 1) * 2;
                s[q++] = p->iip;
                s[q++] = USEL(p->seg[p->ics - 1].idx);
            }
            s[q++] = 0;
            s[q++] = 0;                         /* AX, BX beim Start      */
            s[q++] = 0;
            s[q++] = st->ds;
            s[q++] = st->ip;
            s[q++] = st->cs;
            st->cs = USEL(ne_stub);
            st->ip = 0;
            st->sp = sp2;
        }
        for (k = 0; k < ns; k++)        /* in den Programmbereich         */
            exe_move(t, &xseg[k]);
    }
    err = 0;
out:
    ifs_close(&c->f);                   /* Netzlaufwerk: Handle am Server */
    if (c->tu)
        mem_free(c->tu, c->tn);
    if (err) {
        if (m < 0) {
            for (k = 0; k < NESEG; k++)
                if (xseg[k].pg) {
                    if (xseg[k].sa)
                        sa_free(xseg[k].pg);
                    else
                        mem_free(xseg[k].pg, xseg[k].pages);
                    alloc_units -= xseg[k].pages;
                    xseg[k].pg = 0;
                }
        } else
            mod_free(m);
    }
    nd--;
    return err;
}

/* NE-Programm in Task t laden (start_ne in kernel.c). EXEC_ERR_FORMAT: keine NE-Datei */
int __far ne_load(int t, int drive, const char *path, struct ne_start *st)
{
    int r, m;
    unsigned i;
    if (ne_init())
        return EXEC_ERR_NOMEM;
    ne_lk();
    task[t].nemods = 0;
    for (i = 0; i < LDTN(t); i++) {
        LDT(t, i)->access = 0;
        LDT(t, i)->rsv = 0;
    }
    TLDTLO(t) = 0;
    ne_floor = 2;
    r = ne_do(t, drive, path, -1, st);
    NEX(t)->stat = r ? 0 : task[t].nemods & 0x7FFF;
    if (r) {
        for (i = ne_floor; i < LDTN(t); i++)    /* Instanzkopien der DLLs */
            if (LDT(t, i)->access && !(LDT(t, i)->rsv & D_ALIAS)) {
                unsigned n = PAGES((unsigned long)LDT(t, i)->limit + 1);
                mem_free(dbase(LDT(t, i)) >> 12, n);
                alloc_units -= n;
                LDT(t, i)->access = 0;
            }
        ne_task_end(t);                         /* schon angehaengte DLLs */
        for (i = 2; i < LDTN(t); i++)           /* Aliase wieder weg      */
            if (LDT(t, i)->rsv & D_ALIAS)
                LDT(t, i)->access = 0, LDT(t, i)->rsv = 0;
        TLDTLO(t) = 0;
        for (m = 0; ne_sel && m < NEMOD; m++)   /* dabei geladen, ohne Benutzer */
            if (M(m)->used && !M(m)->refs)
                mod_free(m);
    }
    ne_floor = 2;
    ne_ulk();
    return r;
}

/* FAPI_GETMOD: Kennung der DLL `nm` (Grossbuchstaben, ohne .DLL), die
   Task t benutzt; 0 = nicht da */
unsigned __far ne_getmod(int t, const char *nm)
{
    int m;
    unsigned i;
    if (!ne_sel)
        return 0;
    for (m = 0; m < NEMOD; m++) {
        struct nemod __far *p = M(m);
        if (!p->used || !(task[t].nemods & (1u << m)))
            continue;
        for (i = 0; i < 9; i++) {
            char a = nm[i];
            if (a >= 'a' && a <= 'z')
                a -= 32;
            if (a == '.')
                a = 0;
            if (a != p->name[i])
                break;
            if (!a)
                return m + 1;
        }
    }
    return 0;
}

/* ---- DosLoadModule (FAPI_MODULE, 6.5) ---------------------------------
   Eine DLL zur Laufzeit an Task t haengen (auch an FX-Programme: deren
   LDT-Eintraege 0/1 und DosAllocSeg-Plaetze kommen den gemeinsamen
   Eintraegen von oben nicht in die Quere). Zaehler je Task und DLL in
   NEX(t)->dl; NEX(t)->stat = Importe der EXE (bleiben immer). */

static int ne_init(void)
{
    int m, t;
    unsigned i;
    if (!ne_ok) {
        ne_ok = 1;
        for (t = 0; t < NTASK; t++) {
            if (!td_pg[t])
                continue;               /* (slot_mem legt 0xFF an)       */
            NEX(t)->drive = 0xFF;
            NEX(t)->stat = 0;
            for (m = 0; m < NEMOD; m++)
                NEX(t)->dl[m] = 0;
        }
    }
    if (!ne_stub && (ne_stubpg = kf_mem_get(1)) != 0) {
        ne_floor = 2;
        ne_stub = sh_alloc();                   /* bleibt fuer immer       */
        if (!ne_stub) {
            mem_free(ne_stubpg, 1);
            ne_stubpg = 0;
        } else {
            scratch_map(PG_LIN(ne_stubpg), MEM_PAGE - 1);
            for (i = 0; i < sizeof(ne_stubc); i++)
                *(unsigned char __far *)MK_FP(SCRATCH, i) = ne_stubc[i];
            image_units++;
        }
    }
    return 0;
}

/* Modultabelle (60 KB) erst anlegen, wenn die erste DLL kommt: NE-
   Programme ohne eigene DLLs (GUI.EXE) brauchen sie nicht (A4) */
static int ne_tab(void)
{
    return kseg_tab(&ne_sel, (unsigned long)NEMOD * NEMSZ) ? 0 : EXEC_ERR_NOMEM;
}

/* DLLs, die Task t braucht: Importe der EXE + geladene, mit Abhaengigkeiten */
static void need_add(int m, unsigned *mask)
{
    unsigned k;
    if (*mask & (1u << m))
        return;
    *mask |= 1u << m;
    for (k = 0; k < M(m)->ndep; k++)
        need_add(M(m)->dep[k], mask);
}

/* Was Task t nicht mehr braucht, abhaengen (Eintraege, Instanzkopien) */
static void ne_detach(int t)
{
    unsigned need = 0, k;
    int m;
    for (m = 0; m < NEMOD; m++)
        if (M(m)->used && ((NEX(t)->stat & (1u << m)) || NEX(t)->dl[m]))
            need_add(m, &need);
    for (m = 0; m < NEMOD; m++) {
        struct nemod __far *p = M(m);
        if (!(task[t].nemods & (1u << m)) || (need & (1u << m)))
            continue;
        for (k = 0; k < p->nseg; k++) {
            unsigned i = p->seg[k].idx;
            if (!i || !LDT(t, i)->access)
                continue;
            if (!(LDT(t, i)->rsv & D_ALIAS)) {  /* Instanzkopie          */
                unsigned n = PAGES((unsigned long)LDT(t, i)->limit + 1);
                mem_free(dbase(LDT(t, i)) >> 12, n);
                alloc_units -= n;
            }
            LDT(t, i)->access = 0;
            LDT(t, i)->rsv = 0;
        }
        TLDTLO(t) = 0;
        task[t].nemods &= ~(1u << m);
        mod_drop(m);
    }
}

/* Name -> Modulname (8 Zeichen, gross) und Suchweg. np = Pfad bei Pfad */
static int mname(const char *in, char *nm, int *haspath)
{
    unsigned i, b = 0, n = 0;
    *haspath = 0;
    for (i = 0; in[i]; i++)
        if (in[i] == '\\' || in[i] == ':') {
            *haspath = 1;
            b = i + 1;
        }
    for (i = b; in[i] && in[i] != '.'; i++) {
        char a = in[i];
        if (n >= 8)
            return -1;
        if (a >= 'a' && a <= 'z')
            a -= 32;
        nm[n++] = a;
    }
    nm[n] = 0;
    return n ? 0 : -1;
}

/* MODULE_LOAD. name: wie vom Programm; drive/path: aufgeloester Pfad,
   wenn name einen Pfad hat (sonst drive < 0). fr = FAPI-Rahmen (start.asm
   fapi_entry_). *h = Kennung. Rueckgabe 0 oder FAPI-Fehler */
unsigned __far ne_modload(int t, const char *name, int drive, const char *path,
                          unsigned short *fr, unsigned *h)
{
    char nm[9];
    int m, fm = -1, hp, r = 0;
    unsigned k, i, before, j;
    if (mname(name, nm, &hp) || ne_init() || ne_tab())
        return FAPI_ERROR;
    ne_lk();
    for (m = 0; m < NEMOD; m++) {
        if (!M(m)->used) {
            if (fm < 0)
                fm = m;
            continue;
        }
        for (k = 0; k < 9 && M(m)->name[k] == nm[k] && nm[k]; k++)
            ;
        if (k < 9 && M(m)->name[k] == nm[k])
            break;
    }
    if (m == NEMOD) {                           /* neu laden              */
        if (fm < 0) {
            ne_ulk();
            return FAPI_ERR_FULL;
        }
        m = fm;
        r = -1;
        /* Reihenfolge: ohne Pfad aktuelles Verzeichnis (drive/path, wie
           LIBPATH=. bei OS/2), Verzeichnis der EXE, \DOS\SYSTEM, \DOS;
           danach LIBPATH und PATH (k ab 4); mit Pfad nur dieser */
        for (k = 3; r; k = k == 2 ? 4 : k == 3 ? 0 : k + 1) {
            int d = sys_drive;
            if (k == 3 && drive < 0)
                continue;
            if (k != 3 && hp)
                break;
            j = 0;
            if (k > 3 && (j = lib_dir(k - 4, &d)) == 0)
                break;
            if (k == 0) {                       /* Verzeichnis der EXE    */
                if (NEX(t)->drive == 0xFF)
                    continue;
                d = NEX(t)->drive;
                for (i = 0; NEX(t)->path[i]; i++)
                    ;
                while (i && NEX(t)->path[i - 1] != '\\')
                    i--;
                for (j = 0; j < i; j++)
                    np[j] = NEX(t)->path[j];
            } else if (k < 3) {
                const char *pre = k == 1 ? "\\DOS\\SYSTEM\\" : "\\DOS\\";
                while (*pre)
                    np[j++] = *pre++;
            } else if (k == 3) {
                d = drive;
                for (j = 0; path[j] && j < IFS_PATHLEN - 1; j++)
                    np[j] = path[j];
                np[j] = 0;
            }
            if (k != 3) {
                for (i = 0; nm[i]; i++)
                    np[j++] = nm[i];
                np[j++] = '.'; np[j++] = 'D'; np[j++] = 'L'; np[j++] = 'L';
                np[j] = 0;
            }
            M(m)->used = 1;
            for (i = 0; i < 9; i++)
                M(m)->name[i] = nm[i];
            nd = -1;
            r = ne_do(t, d, np, m, 0);
            if (r)
                M(m)->used = 0;
        }
        if (r) {
            for (i = 0; i < NEMOD; i++)         /* Abhaengigkeiten ohne Benutzer */
                if (M(i)->used && !M(i)->refs)
                    mod_free(i);
            ne_ulk();
            return r == EXEC_ERR_NOMEM ? FAPI_ERR_FULL : FAPI_ERROR;
        }
    }
    if (NEX(t)->dl[m] == 0xFF) {
        ne_ulk();
        return FAPI_ERR_FULL;
    }
    before = task[t].nemods & 0x7FFF;
    NEX(t)->dl[m]++;
    if (attach(t, m)) {
        NEX(t)->dl[m]--;
        ne_detach(t);
        for (i = 0; i < NEMOD; i++)
            if (M(i)->used && !M(i)->refs)
                mod_free(i);
        ne_ulk();
        return FAPI_ERR_FULL;
    }
    *h = m + 1;
    nil = 0;
    iseen = before;
    init_collect(m);
    if (nil) {                                  /* Start-Routinen im Ring 3 */
        unsigned w = nil * NE_IREC + 1 + 11, sp = fr[12], ss = fr[13], q;
        struct desc __far *sd = LDT(t, ss >> 3);
        unsigned short __far *s;
        if (!ne_stub || (ss & 7) != 7 || (sd->access & 0x1A) != 0x12 ||
            sp < w * 2 + 64U || (unsigned long)sp - 1 > sd->limit) {
            ne_log("NE: kein Platz fuer DLL-Start ", M(m)->name);
            NEX(t)->dl[m]--;
            ne_detach(t);
            ne_ulk();
            return FAPI_ERR_FULL;
        }
        desc_put(t, ne_stub, PG_LIN(ne_stubpg), sizeof(ne_stubc) - 1, ACC_UCODE, 1);
        s = MK_FP(ss, sp - w * 2);      /* Stapel des Aufrufers ueber seinen
                                           Selektor (Programmbereich: die
                                           Seiten sind nicht am Stueck) */
        for (i = 0, q = 0; i < nil; i++) {
            struct nemod __far *p = M(ilist[i]);
            s[q++] = ilist[i] + 1;
            s[q++] = p->ads ? USEL(p->seg[p->ads - 1].idx) : 0;
            s[q++] = p->heap;
            s[q++] = 0;
            s[q++] = p->iip;
            s[q++] = USEL(p->seg[p->ics - 1].idx);
        }
        s[q++] = 0;
        s[q++] = m + 1;
        s[q++] = fr[2];                         /* BP SI DI BX CX DX ES DS */
        s[q++] = fr[1];
        s[q++] = fr[0];
        s[q++] = fr[4];
        s[q++] = fr[6];
        s[q++] = fr[5];
        s[q++] = fr[8];
        s[q++] = fr[9];
        s[q++] = fr[10];                        /* IP, CS                 */
        s[q++] = fr[11];
        fr[10] = NE_RSTUB;
        fr[11] = USEL(ne_stub);
        fr[12] = sp - w * 2;
    }
    ne_ulk();
    return 0;
}

/* MODULE_FREE */
unsigned __far ne_modfree(int t, unsigned h)
{
    if (!ne_sel || h == 0 || h > NEMOD || !NEX(t)->dl[h - 1])
        return FAPI_ERROR;
    NEX(t)->dl[h - 1]--;
    ne_detach(t);
    return 0;
}

/* MODULE_PROCADDR: q im Kernel (KDATA) */
unsigned __far ne_procaddr(int t, struct fapi_procaddr *q)
{
    unsigned char pn[35];
    unsigned ord = q->ord, es, eo, i;
    int m = q->mod - 1;
    if (!ne_sel || m < 0 || m >= NEMOD || !(task[t].nemods & (1u << m)))
        return FAPI_ERROR;
    if (!ord) {
        for (i = 0; i < 33 && q->name[i]; i++)
            pn[1 + i] = q->name[i];
        if (!i)
            return FAPI_ERROR;
        pn[0] = (unsigned char)i;
        ne_lk();                                /* np teilt der Lader     */
        ord = ord_byname(m, (unsigned char __far *)pn);
        ne_ulk();
        if (!ord || ord == 0xFFFF)
            return FAPI_ERROR;
    }
    es = ent_find(ne_sel, m * NEMSZ + NE_TABOFF, M(m)->entlen, ord, &eo);
    if (!es || es > M(m)->nseg)
        return FAPI_ERROR;
    q->sel = USEL(M(m)->seg[es - 1].idx);
    q->off = eo;
    return 0;
}

/* Pfad eines FX-Programms beim Laden merken (start_fx), im Taskbereich:
   je Prozess, Threads lesen ihn ueber PR(t) */
void __far fx_setpath(int t, int drive, const char *path)
{
    char __far *p = MK_FP(TD_SEL(t), TD_PATH);
    unsigned i;
    p[0] = (char)('A' + drive);
    p[1] = ':';
    for (i = 0; path[i] && i < IFS_PATHLEN - 3; i++)
        p[2 + i] = path[i];
    p[2 + i] = 0;
}

/* MODULE_NAME: voller Pfad "X:\..." nach buf (IFS_PATHLEN) */
unsigned __far ne_modname(int t, unsigned h, char *buf)
{
    unsigned i;
    int m = h - 1;
    if (h == 0 && ne_ok && (task[t].nemods & NE_EXE) && NEX(t)->drive != 0xFF) {
        buf[0] = (char)('A' + NEX(t)->drive);   /* eigenes Programm (A3:  */
        buf[1] = ':';                           /* GUI.EXE laedt verworfene */
        for (i = 0; NEX(t)->path[i] && i < sizeof(NEX(t)->path); i++)
            buf[2 + i] = NEX(t)->path[i];       /* Codesegmente nach)     */
        buf[2 + i] = 0;
        return 0;
    }
    if (h == 0 && !(task[t].nemods & NE_EXE)) { /* FX (6.10)              */
        const char __far *p = MK_FP(TD_SEL(PR(t)), TD_PATH);
        for (i = 0; p[i] && i < IFS_PATHLEN - 1; i++)
            buf[i] = p[i];
        buf[i] = 0;
        return i ? 0 : FAPI_ERROR;
    }
    if (!ne_sel || m < 0 || m >= NEMOD || !(task[t].nemods & (1u << m)))
        return FAPI_ERROR;
    buf[0] = (char)('A' + M(m)->drive);
    buf[1] = ':';
    for (i = 0; M(m)->path[i] && i < IFS_PATHLEN - 3; i++)
        buf[2 + i] = M(m)->path[i];
    buf[2 + i] = 0;
    return 0;
}

/* FAPI_GETRES (wie DosGetResource): Ressource Typ/Kennung (Zahlen) des
   Moduls h (0 = eigenes Programm) in ein neues Segment des Tasks lesen
   -> Selektor, FAPI_ERROR. */
static struct ifs_file rs_f;
static unsigned char rs_b[12];
unsigned __far ne_getres(int t, unsigned h, unsigned type, unsigned id)
{
    unsigned long p, e, pos = 0, len = 0;
    unsigned sh, tid, cnt, k, sel = FAPI_ERROR, drive;
    const char __far *path;
    unsigned i;
    if (!ne_ok || !(task[t].nemods & NE_EXE))
        return FAPI_ERROR;
    if (h == 0) {
        p = NEX(t)->rpos; e = p + NEX(t)->rlen;
        drive = NEX(t)->drive; path = NEX(t)->path;
    } else if (h <= NEMOD && (task[t].nemods & (1u << (h - 1)))) {
        p = M(h - 1)->rpos; e = p + M(h - 1)->rlen;
        drive = M(h - 1)->drive; path = M(h - 1)->path;
    } else
        return FAPI_ERROR;
    if (e < p + 4)
        return FAPI_ERROR;                      /* keine Ressourcen       */
    ne_lk();
    for (i = 0; path[i] && i < IFS_PATHLEN - 1; i++)
        np[i] = path[i];
    np[i] = 0;
    if (ifs_open(drive, np, &rs_f)) {
        ne_ulk();
        return FAPI_ERROR;
    }
    if (nread(&rs_f, p, KDATA, (unsigned)rs_b, 2))
        goto out;
    sh = rs_b[0] | (rs_b[1] << 8);
    if (sh > 15)
        goto out;
    for (p += 2; p + 8 <= e && !len; ) {
        if (nread(&rs_f, p, KDATA, (unsigned)rs_b, 8))
            goto out;
        tid = rs_b[0] | (rs_b[1] << 8);
        cnt = rs_b[2] | (rs_b[3] << 8);
        if (!tid)
            break;
        p += 8;
        if (tid != (type | 0x8000u)) {
            p += ((unsigned long)cnt << 3) + ((unsigned long)cnt << 2);
            continue;
        }
        for (k = 0; k < cnt && p + 12 <= e; k++, p += 12) {
            if (nread(&rs_f, p, KDATA, (unsigned)rs_b, 12))
                goto out;
            if ((rs_b[6] | (rs_b[7] << 8)) == (id | 0x8000u)) {
                pos = (unsigned long)(rs_b[0] | (rs_b[1] << 8)) << sh;
                len = (unsigned long)(rs_b[2] | (rs_b[3] << 8)) << sh;
                break;
            }
        }
        break;
    }
    if (!len || len > 0x10000UL)
        goto out;
    if (pos + len > rs_f.size)                  /* Rest hinter dem Ende   */
        len = rs_f.size > pos ? rs_f.size - pos : 0;
    if (!len)
        goto out;
    sel = kf_seg_alloc(t, (unsigned)len);       /* 64 KB -> 0             */
    if (sel == FAPI_ERROR)
        goto out;
    if (len > 0x8000UL) {
        if (nread(&rs_f, pos, sel, 0, 0x8000U) ||
            nread(&rs_f, pos + 0x8000UL, sel, 0x8000U, (unsigned)(len - 0x8000UL)))
            goto bad;
    } else if (nread(&rs_f, pos, sel, 0, (unsigned)len))
        goto bad;
    goto out;
bad:
    kf_seg_free(t, sel);
    sel = FAPI_ERROR;
out:
    ifs_close(&rs_f);
    ne_ulk();
    return sel;
}

/* ---- FAPI_SEGCTL (GUI, docs/GUI-WIN16.md): Segmente fuer einen Lader im
   Ring 3 (Win16-Programme im GUI-Prozess) ---------------------------- */
#include "v86int.h"
unsigned long ne_ihnd[NTASK];           /* SEG_INTHND: CS << 16 | IP, 0 aus */
unsigned long ne_nphnd[NTASK];          /* SEG_NPHND (Laden bei Bedarf)   */

/* zweiter Prozess fuer Win16-Programme (w16proc.c): dort laeuft ihr Code,
   in der LDT der GUI (x_g) ist er F0h = Daten, nur lesen */
extern signed char x_g;
extern unsigned x_own;
void __far x_touch(int t, unsigned i);
unsigned __far x_ctl(int t, unsigned a, unsigned b, unsigned ds);
#define ACC_PROG    0xF0
#define ISPROG(d)   (((d)->access & 0x1A) == 0x10)
#define CODEOF(t, i) ((t) == x_g && (i) >= x_own ? ACC_PROG : ACC_UCODE)

static struct desc __far *own_seg(int t, unsigned sel)
{
    unsigned idx = sel >> 3;
    struct desc __far *d;
    if (!(sel & 4) || idx < 2 || idx >= LDTN(t) || SH(idx))
        return 0;
    d = LDT(t, idx);
    if (!d->access || (d->rsv & D_ALIAS))
        return 0;                       /* frei, Alias (P = 0 nach
                                           SEG_ABSENT gilt als belegt)   */
    return d;
}

/* ---- Selektoren fuer Win16 (KERNEL.AllocSelector, SetSelectorBase, grosse
   Bloecke): nur eigene Eintraege, Basis/Grenze nur innerhalb eigenen
   Speichers im Programmbereich ---- */
unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);
#define LDT_FIRST 2
/* volle Grenze eines Deskriptors (Bits 16-19, G = 4-KB-Schritte) */
static unsigned long desc_lim(struct desc __far *d)
{
    unsigned long l = d->limit | ((unsigned long)(d->rsv & 0x0F) << 16);
    return d->rsv & 0x80 ? l << 12 | 0xFFF : l;
}
/* lineare Seite lp in einem eigenen Segment (kein Alias) des Programmbereichs? */
static int own_lp(int t, unsigned long lp)
{
    unsigned i, n = LDTN(t);
    struct desc __far *d;
    for (i = LDT_FIRST; i < n; i++) {
        d = LDT(t, i);
        if (d->access && !(d->rsv & D_ALIAS) && !SH(i) && sa_is(d) &&
            ((sa_lp(d) + (D_W32(d) ? desc_lim(d) >> 12 : 0)) >> 4) == (lp >> 4))
            return 1;                   /* Win32-Fenster: nur der letzte
                                           Platz ist sicher belegt        */
    }
    return 0;
}
/* k freie LDT-Eintraege am Stueck (waechst die LDT bei Bedarf) */
static unsigned ldt_run(int t, unsigned k)
{
    unsigned i, j, n;
    for (;;) {
        n = LDTN(t);
        for (i = LDT_FIRST; i + k <= n; i++) {
            for (j = 0; j < k && !LDT(t, i + j)->access && !SH(i + j); j++)
                ;
            if (j == k)
                return i;
            i += j;
        }
        if (!kf_ldt_need(t, n + k + 8) || LDTN(t) == n)
            return 0;
    }
}

static unsigned sel_ops1(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    struct desc __far *d;
    struct fapi_segdesc __far *q = MK_FP(ds, b);
    unsigned i, k;
    unsigned long lp;
    if (op == SEG_NEWSEL) {             /* a Eintraege, P = 0 (Daten)    */
        if (!a || a > 64 || !(i = ldt_run(t, a)))
            return FAPI_ERROR;
        for (k = 0; k < a; k++) {
            d = LDT(t, i + k);
            d->limit = 0; d->base_lo = 0; d->base_hi = 0;
            d->access = ACC_UDATA & 0x7F;
            d->rsv = D_ALIAS;
        }
        return USEL(i);
    }
    if (op == SEG_HUGE) {               /* a * 256 Byte, Kacheln zu 64 KB */
        unsigned long sz = (unsigned long)a << 8, rest;
        unsigned nt = (unsigned)((sz + 0xFFFFUL) >> 16), last;
        if (a < 2 || nt > 255 || !(i = ldt_run(t, nt)))
            return FAPI_ERROR;
        last = (unsigned)(((sz - 1) & 0xFFFFUL) >> 12) + 1;
        if (!(lp = sa_new_run(nt, last)))
            return FAPI_ERROR;
        rest = sz;
        for (k = 0; k < nt; k++, rest -= 0x10000UL) {
            /* Grenze wie Windows 3.1 bis zum Blockende: WinG-Programme
               (DOGGIE) greifen mit 32-Bit-Offsets ueber den ersten
               Selektor auf die ganze Bitmap zu; ueber 1 MB in 4-KB-
               Schritten (G) */
            unsigned long lim = rest - 1;
            unsigned g = 0;
            if (lim > 0xFFFFFUL) {
                lim >>= 12;
                g = 0x80;
            }
            sa_desc(LDT(t, i + k), lp + ((unsigned long)k << 4),
                    (unsigned)lim, ACC_UDATA, g | (unsigned)((lim >> 16) & 0x0F));
            alloc_units += k + 1 < nt ? 16 : last;
        }
        return USEL(i);
    }
    if (op == SEG_W32WIN) {             /* a Plaetze: flach Code, flach
                                           Daten, letzter Platz 16 Bit    */
        unsigned long lim = ((unsigned long)a << 4) - 1;
        if (a < 4 || a > 8192 || !(lp = sa_wnew(a)))
            return FAPI_ERROR;
        k = sa_wmem(lp + ((unsigned long)(a - 1) << 4), 16);
        if (k == 0xFFFF || !(i = ldt_run(t, 3))) {
            sa_wfree(lp, a);
            return FAPI_ERROR;
        }
        alloc_units += k;
        k = (unsigned)(lim >> 16) & 0x0F;       /* ab 256 MB mehr als 16 Bit */
        sa_desc(LDT(t, i), lp, (unsigned)lim, ACC_UCODE, 0xC0 | D_ALIAS | k);
        sa_desc(LDT(t, i + 1), lp, (unsigned)lim, ACC_UDATA, 0xC0 | k);
        sa_desc(LDT(t, i + 2), lp + ((unsigned long)(a - 1) << 4), 0xFFFF,
                ACC_UDATA, D_ALIAS);
        return USEL(i);
    }
    k = a >> 3;
    if (!(a & 4) || k < LDT_FIRST || k >= LDTN(t) || SH(k))
        return FAPI_ERROR;
    d = LDT(t, k);
    if (!d->access)
        return FAPI_ERROR;
    if (op == SEG_W32MEM) {             /* Seiten im Fenster a belegen    */
        struct fapi_w32mem __far *m = MK_FP(ds, b);
        unsigned long n;
        if (!D_W32(d) || !kf_user_ok(ds, b, sizeof(*m), 0))
            return FAPI_ERROR;
        lp = m->off >> 12;
        n = m->len;
        if (!n || lp < 16 || n > desc_lim(d) || m->off > desc_lim(d) - (n - 1))
            return FAPI_ERROR;
        n = ((m->off + n - 1) >> 12) - lp + 1;
        lp += sa_lp(d);
        if (m->op != W32M_COMMIT) {
            if (m->op == W32M_SEG)
                goto seg;
            if (m->op > W32M_TEST)
                return FAPI_ERROR;
            k = sa_wset(lp, (unsigned)n, m->op);
            if (m->op == W32M_FREE)
                alloc_units -= k;
            return m->op == W32M_TEST && k ? FAPI_ERROR : 0;
        }
    seg:
        if (m->op == W32M_SEG && m->len > 0x10000UL)
            return FAPI_ERROR;
        k = sa_wmem(lp, (unsigned)n);
        if (k == 0xFFFF)
            return FAPI_ERROR;
        alloc_units += k;
        if (m->op != W32M_SEG)
            return 0;
        if (!(i = ldt_run(t, 1)))       /* kann die LDT verschieben       */
            return FAPI_ERROR;
        d = LDT(t, i);
        sa_desc(d, lp, (unsigned)(m->len - 1), ACC_UDATA, D_ALIAS);
        d->base_lo |= (unsigned)m->off & 0xFFF;
        return USEL(i);
    }
    switch (op) {
    case SEG_ALIAS:                     /* Alias (Daten/Code) auf a       */
        if (!(i = ldt_run(t, 1)))
            return FAPI_ERROR;
        *LDT(t, i) = *d;
        /* Code: laeuft, wo das Vorbild laeuft; war es Daten: wie der
           Aufrufer sagt (2 = im Prozess der GUI) */
        LDT(t, i)->access = (!b ? ACC_UDATA : (d->access & 0x18) == 0x18 || b == 2 ? ACC_UCODE :
                             CODEOF(t, i)) | (d->access & 0x80);
        LDT(t, i)->rsv |= D_ALIAS;
        return USEL(i);
    case SEG_GETDESC:
        if (!kf_user_ok(ds, b, sizeof(*q), 1))
            return FAPI_ERROR;
        q->base = d->base_lo | ((unsigned long)d->base_hi << 16) |
                  ((unsigned long)(d->rsv & 0xFF00) << 16);   /* roh, wie das Programm sie sieht */
        q->limit = desc_lim(d);
        q->acc = (ISPROG(d) ? d->access | 0x0A : d->access) | ((d->rsv & 0x40) << 8);   /* D-Bit: 4000h  */
        return 0;
    case SEG_SETDESC:                   /* nur eigene Alias-Eintraege     */
        if (!(d->rsv & D_ALIAS) && kf_user_ok(ds, b, sizeof(*q), 0) &&
            ((d->access & 0x98) == 0x98 || (d->access & 0x9A) == 0x90) &&
            q->limit == desc_lim(d) &&
            (unsigned char)q->acc == (ISPROG(d) ? d->access | 0x0A : d->access) &&
            q->base == (d->base_lo | ((unsigned long)d->base_hi << 16) |
                        ((unsigned long)(d->rsv & 0xFF00) << 16))) {
            /* eigenes Codesegment: nur 16/32 Bit umschalten (CMACRO32
               _fix_cs, WinG-Beispiele mit 32-Bit-Code) */
            d->rsv = (d->rsv & ~0x40) | ((q->acc >> 8) & 0x40);
            return 0;
        }
        if (!(d->rsv & D_ALIAS) || !kf_user_ok(ds, b, sizeof(*q), 0) ||
            q->limit > 0xFFFFUL || (q->acc & 0x7F) != (ACC_UDATA & 0x7F) &&
            (q->acc & 0x7F) != (ACC_UCODE & 0x7F))
            return FAPI_ERROR;
        if (q->acc & 0x80) {            /* sichtbar: Speicher muss eigen sein */
            if (!own_lp(t, q->base >> 12) || !own_lp(t, (q->base + q->limit) >> 12))
                return FAPI_ERROR;
        }
        d->limit = (unsigned)q->limit;  /* roh (Programmbereich ohne KALIAS) */
        d->base_lo = (unsigned short)q->base;
        d->base_hi = (unsigned char)(q->base >> 16);
        d->access = (unsigned char)q->acc;
        if ((d->access & 0x18) == 0x18 && CODEOF(t, k) == ACC_PROG && !(q->acc & 0x100))
            d->access &= ~0x0A;
        d->rsv = (unsigned short)(((q->base >> 16) & 0xFF00) | D_ALIAS |
                                  ((q->acc >> 8) & 0x40));
        return 0;
    }
    return FAPI_ERROR;
}

static unsigned sel_ops(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    unsigned r = sel_ops1(t, op, a, b, ds);
    if (op == SEG_SETDESC)
        x_touch(t, a >> 3);
    return r;
}

static unsigned long ne_phnd;           /* SEG_PTRHND: Mauszeiger der GUI  */
extern int current;                     /* kernel.c                       */
signed char ne_pht = -1;
volatile unsigned char mou_new;
unsigned long ne_tk;                    /* SEG_W32TICK: EIP des Handlers,  */
static signed char ne_tkt;              /* sein Task, Takte seit zuletzt   */
static unsigned char ne_tkn;

/* Handler des Platzes t zuruecksetzen (task_end) */
void __far ne_hreset(int t)
{
    if (ne_pht == t)
        ne_pht = -1;
    if (ne_tkt == t)
        ne_tk = 0;
    ne_ihnd[t] = ne_nphnd[t] = 0;
    TXCPT(t)[1] = 0;
    TGPH(t)[1] = 0;
}

static unsigned ne_segctl1(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    if ((op >= SEG_ALIAS && op <= SEG_HUGE) || op == SEG_W32WIN || op == SEG_W32MEM)
        return sel_ops(t, op, a, b, ds);
    {
    struct desc __far *d;
    unsigned long base;
    unsigned oldn, newn;
    pg_t u;
    if (op == SEG_INTHND) {
        ne_ihnd[t] = ((unsigned long)a << 16) | b;
        if (a && (a & 7) != 7)
            ne_ihnd[t] = 0;
        return a && !ne_ihnd[t] ? FAPI_ERROR : 0;
    }
    if (op == SEG_XCPTHND) {
        unsigned short __far *x = TXCPT(t);
        struct fapi_xcpt_reg __far *q = MK_FP(ds, b);
        x[1] = 0;
        if (!a)
            return 0;
        if (!kf_user_ok(ds, b, sizeof(*q), 1) || (q->cs & 7) != 7 || (q->ss & 7) != 7 ||
            q->sp < sizeof(struct fapi_xcpt_info) + 16)
            return FAPI_ERROR;
        x[0] = q->ip; x[2] = q->sp; x[3] = q->ss;
        x[1] = q->cs;
        return 0;
    }
    if (op == SEG_PTRHND) {
        ne_pht = -1;
        if (!a)
            return 0;
        if ((a & 7) != 7)
            return FAPI_ERROR;
        ne_phnd = ((unsigned long)a << 16) | b;
        ne_pht = (signed char)t;
        return 0;
    }
    if (op == SEG_W32TICK) {
        ne_tk = ((unsigned long)a << 16) | b;
        ne_tkt = (signed char)t;
        return 0;
    }
    if (op == SEG_GPHND) {
        unsigned short __far *g = TGPH(t);
        if (a == 1) {                   /* diesen Fehler nicht: der Befehl */
            g[1] &= ~2;                 /* laeuft gleich noch einmal       */
            return 0;
        }
        if (a && (a & 7) != 7)
            return FAPI_ERROR;
        g[0] = b;
        g[1] = a;
        return 0;
    }
    if (op == SEG_NPHND) {
        ne_nphnd[t] = ((unsigned long)a << 16) | b;
        if (a && (a & 7) != 7)
            ne_nphnd[t] = 0;
        return a && !ne_nphnd[t] ? FAPI_ERROR : 0;
    }
    d = own_seg(t, a);
    if (!d)
        return FAPI_ERROR;
    switch (op) {
    case SEG_TOCODE:                    /* DX = 1: laeuft in der GUI       */
        d->access = b == 1 ? ACC_UCODE : CODEOF(t, a >> 3);
        return 0;
    case SEG_TODATA:
        d->access = ACC_UDATA;
        return 0;
    case SEG_ABSENT:
        d->access &= 0x7F;
        return 0;
    case SEG_DISCARD:
        if (((d->access & 0x18) != 0x18 && !ISPROG(d)) || !sa_is(d))
            return FAPI_ERROR;
        sa_discard(sa_lp(d));
        return 0;
    case SEG_FRESH:
        if ((d->access & 0x1A) != 0x12 || !sa_is(d))
            return FAPI_ERROR;
        sa_fresh(sa_lp(d), PAGES((unsigned long)d->limit + 1));
        return 0;
    case SEG_REALLOC:
        if ((d->access & 0x1A) != 0x12)
            return FAPI_ERROR;          /* nur Daten                       */
        oldn = PAGES((unsigned long)d->limit + 1);
        newn = b ? PAGES(b) : 16;
        if (sa_is(d)) {                 /* Programmbereich: im eigenen
                                           64-KB-Platz, ohne Kopie; neue
                                           Seiten beim ersten Zugriff
                                           genullt, der Rest der letzten
                                           alten Seite hier */
            unsigned o = d->limit, e = b ? b - 1 : 0xFFFF;
            if (newn > oldn && sa_resize(sa_lp(d), newn))
                return FAPI_ERROR;      /* zugesagt waere mehr als da ist */
            if (newn <= oldn)
                sa_resize(sa_lp(d), newn);
            d->limit = e;
            if (e > o) {
                unsigned char __far *q = MK_FP(a, 0);
                unsigned z = (o | 0xFFF) < e ? (o | 0xFFF) : e;
                while (o < z)
                    q[++o] = 0;
            }
            alloc_units += newn;
            alloc_units -= oldn;
            return 0;
        }
        if (newn != oldn) {
            u = kf_mem_get(newn);       /* vor bkl_hold: wartet das Aus-
                                           lagern auf die Platte, braucht
                                           ein anderer die Kernelsperre  */
            if (!u)
                return FAPI_ERROR;
            if (!(d->access & 0x80) || PAGES((unsigned long)d->limit + 1) != oldn) {
                mem_free(u, newn);      /* derweil veraendert            */
                return FAPI_ERROR;
            }
            bkl_hold++;
            scratch_map(PG_LIN(u), newn * MEM_PAGE - 1);
            zero_seg(SCRATCH, newn * (MEM_PAGE / 2));
            {                           /* far_copy zaehlt Bytes  */
                unsigned long nb = (unsigned long)d->limit + 1, mx = (unsigned long)newn * MEM_PAGE;
                if (nb > mx)
                    nb = mx;
                if (nb > 0x8000UL) {
                    far_copy(SCRATCH, 0, a, 0, 0x8000U);
                    far_copy(SCRATCH, 0x8000U, a, 0x8000U, (unsigned)(nb - 0x8000UL));
                } else
                    far_copy(SCRATCH, 0, a, 0, (unsigned)nb);
            }
            base = dbase(d);
            mem_free(base >> 12, oldn);
            alloc_units += newn;
            alloc_units -= oldn;
            desc_put(t, a >> 3, PG_LIN(u), b ? b - 1 : 0xFFFF, ACC_UDATA, 0);
            bkl_hold--;
        } else
            d->limit = b ? b - 1 : 0xFFFF;
        return 0;
    }
    return FAPI_ERROR;
}
}

unsigned __far ne_segctl(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    unsigned r;
    if (op == SEG_SPLIT)
        return x_ctl(t, a, b, ds);
    r = ne_segctl1(t, op, a, b, ds);
    if (op <= SEG_REALLOC || op == SEG_ABSENT)
        x_touch(t, a >> 3);
    return r;
}

/* dpmi_trap (v86.c) fuer FAPI-Programme: INT n aus Ring 3 (#GP mit
   Fehlercode n * 8 + 2) an den Handler des Programms (SEG_INTHND).
   Stapel des Programms danach: n, IP hinter dem INT, CS, FLAGS - der
   Handler nimmt n herunter und endet mit IRET. -> 0 weiter, 1 Fehler */
/* #NP aus Ring 3: Segment mit P = 0 (SEG_ABSENT) -> Handler des Prozesses
   (SEG_NPHND) mit dem Selektor statt n; IP bleibt auf dem Befehl, das
   IRET des Handlers wiederholt ihn */
static unsigned ne_r3np(int t, struct v86_frame *f)
{
    unsigned sel = ((unsigned)f->err & 0xFFF8u) | 7, sp;
    unsigned __far *s;
    struct desc __far *d;
    if (!ne_nphnd[t] || (f->err & 3) || !(f->err & 4) || (f->r.eflags & 0x20000UL))
        return 1;
    d = own_seg(t, sel);
    if (!d || (d->access & 0x80))
        return 1;
    sp = (unsigned)f->r.esp;
    if (sp < 16)
        return 1;
    sp -= 8;
    s = MK_FP((unsigned)f->r.ss, sp);
    s[0] = sel;
    s[1] = (unsigned)f->r.eip;
    s[2] = (unsigned)f->r.cs;
    s[3] = (unsigned)f->r.eflags;
    f->r.esp = (f->r.esp & 0xFFFF0000UL) | sp;
    f->r.cs = ne_nphnd[t] >> 16;
    f->r.eip = (unsigned)ne_nphnd[t];
    f->r.eflags &= ~0x100UL;
    return 0;
}

/* w16proc.c: Segment sel (P = 0) laden lassen, dann f wiederholen */
unsigned __far ne_r3sel(int t, void *fv, unsigned sel)
{
    ((struct v86_frame *)fv)->err = sel & 0xFFFCu;
    return ne_r3np(t, (struct v86_frame *)fv);
}

/* Ausnahme aus Ring 3, die sonst den Prozess beendet: an den Handler
   des Prozesses (SEG_XCPTHND) auf dessen eigenem Stapel, Angaben als
   struct fapi_xcpt_info oben darauf; danach ist er aus. -> 0 weiter,
   1 kein Handler (beenden). Der Stapel wird ueber LSL geprueft. */
#ifdef CPU386
static unsigned long xc_cr2(void);
#pragma aux xc_cr2 = "mov eax,cr2" "mov edx,eax" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __dx];
#else                                   /* 5.x (286): kein Paging, kein CR2 */
#define xc_cr2() 0UL
#endif
static unsigned xc_lsl(unsigned sel);
#pragma aux xc_lsl = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
/* Takt aus Ring 3 (irq0 -> k3_tick), ein Mausereignis wartet auf die GUI:
   rechnet ein Win16-Programm, zieht ihr Handler den Zeiger nach
   (SEG_PTRHND). Er prueft selbst, ob der unterbrochene Code das erlaubt;
   sonst kommt der naechste Takt wieder. Nicht bei 32-Bit-Code/-Stapel
   (WinG, CMACRO32). */
void __far ne_ptr(struct v86_iret *r)
{
    unsigned cs = (unsigned)r->cs, sp = (unsigned)r->esp;
    unsigned __far *s;
    if (current != ne_pht || (r->eflags & 0x20200UL) != 0x200UL || (r->esp >> 16) ||
        (r->eip >> 16) || sp < 256 || !(cs & 4) || (LDT(ne_pht, cs >> 3)->rsv & 0x40))
        return;
    sp -= 8;
    s = MK_FP((unsigned)r->ss, sp);
    s[0] = 0;
    s[1] = (unsigned)r->eip;
    s[2] = cs;
    s[3] = (unsigned)r->eflags;
    r->esp = sp;
    r->cs = ne_phnd >> 16;
    r->eip = (unsigned)ne_phnd;
    r->eflags &= ~0x100UL;              /* TF                              */
}

/* Takt aus Ring 3: rechnet der Prozess in 32-Bit-Code seines Fensters
   (SEG_W32WIN: flach Code, dahinter flach Daten = Stapel), beim Handler
   weiter (SEG_W32TICK). Der entscheidet selbst, ob er hier darf */
static void tk_push(unsigned ss, unsigned long esp, unsigned long v);
#pragma aux tk_push = \
    "push es" "mov es,si" "shl edx,16" "mov dx,ax" "shl ecx,16" "mov cx,bx" \
    "mov es:[edx],ecx" "pop es" \
    __parm [__si] [__dx __ax] [__cx __bx] __modify [];
void __far ne_tick32(struct v86_iret *r)
{
    unsigned cs = (unsigned)r->cs, ss = (unsigned)r->ss;
    struct desc __far *d;
    unsigned long lp, sp = r->esp - 12;
    if (current != ne_tkt || ++ne_tkn < 4)
        return;
    ne_tkn = 4;                         /* sofort, sobald es geht          */
    if ((r->eflags & 0x20200UL) != 0x200UL || !(cs & 4) || ss != cs + 8)
        return;
    d = LDT(ne_tkt, ss >> 3);
    if (!D_W32(d) || (LDT(ne_tkt, cs >> 3)->rsv & 0x50) != 0x50 || (sp & 3) ||
        sp < 0x10000UL || r->esp > desc_lim(d))
        return;
    lp = sa_lp(d) + (sp >> 12);
    if (!sa_wlive(lp) || !sa_wlive(sa_lp(d) + ((r->esp - 1) >> 12)))
        return;
    tk_push(ss, sp, r->eip);
    tk_push(ss, sp + 4, cs);
    tk_push(ss, sp + 8, r->eflags);
    r->esp = sp;
    r->eip = ne_tk;
    r->eflags &= ~0x500UL;              /* TF, DF                          */
    ne_tkn = 0;
}

static unsigned ne_r3int1(int t, void *fv);
static unsigned ne_r3x(int t, int th, struct v86_frame *f)
{
    unsigned short __far *x = TXCPT(t);
    struct fapi_xcpt_info __far *i;
    unsigned sp;
    unsigned long cr2 = xc_cr2();       /* bevor unten ein Zugriff auf den
                                           Handlerstapel selbst fehlt      */
    if (!x[1] || (f->r.eflags & 0x20000UL))
        return 1;
    if (f->vec == 14 && swap_pf())      /* ausgelagerte Seite: wie kx_call */
        return 0;                       /* einlagern, Befehl wiederholen   */
    sp = x[2] - sizeof(*i);
    if (xc_lsl(x[3]) < x[2] - 1)
        return 1;
    i = MK_FP(x[3], sp);
    i->vec = f->vec;
    i->err = (unsigned)f->err;
    i->ip = (unsigned)f->r.eip;
    i->cs = (unsigned)f->r.cs;
    i->flags = (unsigned)f->r.eflags;
    i->sp = (unsigned)f->r.esp;
    i->ss = (unsigned)f->r.ss;
    i->ds = f->ds;
    i->es = f->es;
    i->thread = th != t;
    i->cr2 = f->vec == 14 ? cr2 : 0;
    i->eip = f->r.eip;
    i->esp = f->r.esp;
    i->eflags = f->r.eflags;
    i->edi = f->edi; i->esi = f->esi; i->ebp = f->ebp;
    i->ebx = f->ebx; i->edx = f->edx; i->ecx = f->ecx; i->eax = f->eax;
    i->fs = ((unsigned short *)f)[-1];  /* start.asm .pm: GS, FS unter ES */
    i->gs = ((unsigned short *)f)[-2];
    f->r.ss = x[3];
    f->r.esp = sp;
    f->r.cs = x[1];
    f->r.eip = x[0];
    f->r.eflags &= ~0x100UL;            /* TF                              */
    x[1] = 0;                           /* einmal: der Handler setzt neu   */
    return 0;
}

unsigned __far ne_r3int(int t, void *fv)
{
    unsigned r = ne_r3int1(t, fv);
    if (r == 1 && t >= 0 && t < NTASK)
        r = ne_r3x(PR(t), t, (struct v86_frame *)fv);
    return r;
}

/* #GP aus 16-Bit-Code im Ring 3 -> Handler des Prozesses (SEG_GPHND) auf
   dem Stapel des Programms: Fehlercode, IP des Befehls, CS, FLAGS. Wer den
   Befehl nachbildet (WIN16.DLL: Selektor 0040h, CMOS-Ports; gui/w16gp.c),
   setzt IP weiter und endet mit IRET; wer ihn nicht kennt, meldet das mit
   SEG_GPHND CX = 1 und wiederholt ihn - der zweite #GP geht dann den
   gewohnten Weg (SEG_XCPTHND, sonst Ende). Bit 1 von CS ist die Marke
   dafuer. Fehler im Handler selbst gehen nie an ihn. */
static unsigned ne_r3gp(int t, struct v86_frame *f)
{
    unsigned short __far *g = TGPH(t);
    unsigned sp = (unsigned)f->r.esp - 8;
    unsigned __far *s;
    if (!g[1])
        return 1;
    if (!(g[1] & 2)) {
        g[1] |= 2;
        return 1;
    }
    if ((unsigned)f->r.cs == g[1] || (f->r.eip >> 16) || sp < 248 || sp > 0xFFF7u ||
        !kf_user_ok((unsigned)f->r.ss, sp, 8, 1))
        return 1;
    s = MK_FP((unsigned)f->r.ss, sp);
    s[0] = (unsigned)f->err;
    s[1] = (unsigned)f->r.eip;
    s[2] = (unsigned)f->r.cs;
    s[3] = (unsigned)f->r.eflags;
    f->r.esp = (f->r.esp & 0xFFFF0000UL) | sp;
    f->r.cs = g[1];
    f->r.eip = g[0];
    f->r.eflags &= ~0x100UL;            /* TF                              */
    return 0;
}

static unsigned ne_r3int1(int t, void *fv)
{
    struct v86_frame *f = fv;
    unsigned cs, ip, sp, n;
    unsigned char op;
    unsigned __far *s;
    if (t >= 0 && t < NTASK)
        t = PR(t);                      /* Handler gilt fuer den Prozess  */
    /* Stapel ist das flache Fenster eines Win32-Programms: nichts davon
       (alles rechnet mit 16-Bit-IP/SP), gleich an SEG_XCPTHND            */
    if (!(f->r.eflags & 0x20000UL) && !kf_user_ok((unsigned)f->r.ss, 0, 0, 1))
        return 1;
    if (t >= 0 && t < NTASK && f->vec == 11)
        return ne_r3np(t, f);
    if (t >= 0 && t < NTASK && f->vec == 13 && !(f->err & 2) &&
        !(f->r.eflags & 0x20000UL))
        return ne_r3gp(t, f);
    if (t < 0 || t >= NTASK || !ne_ihnd[t] || (f->r.eflags & 0x20000UL))
        return 1;
    cs = (unsigned)f->r.cs;
    ip = (unsigned)f->r.eip;
    if (f->vec == 1) {                  /* Einzelschritt (Debugger): n = 1,
                                           IP auf dem naechsten Befehl     */
        n = 1;
        goto rahmen;
    }
    if (f->vec != 13 || (f->err & 7) != 2)
        return 1;
    n = (unsigned)f->err >> 3;
    op = *(unsigned char __far *)MK_FP(cs, ip);
    if (op == 0xCD)
        ip += 2;
    else if (op == 0xCC || op == 0xCE)
        ip += 1;
    else
        return 1;
rahmen:
    sp = (unsigned)f->r.esp;
    if (sp < 16)
        return 1;
    sp -= 8;
    s = MK_FP((unsigned)f->r.ss, sp);
    s[0] = n;
    s[1] = ip;
    s[2] = cs;
    s[3] = (unsigned)f->r.eflags;
    f->r.esp = (f->r.esp & 0xFFFF0000UL) | sp;
    f->r.cs = ne_ihnd[t] >> 16;
    f->r.eip = (unsigned)ne_ihnd[t];
    f->r.eflags &= ~0x100UL;            /* TF                              */
    return 0;
}

/* NE-Datei f (Kopf bei fx) ein DOS-Programm? Borlands DPMI-Programme (Borland
   Pascal 7, Borland C++ ab 3.x: BP.EXE, BC.EXE, BCC.EXE und alles, was BP
   fuer "Protected Mode" uebersetzt) sind NE-Dateien, deren DOS-Teil sie ueber
   DPMI laedt - Zielsystem 5, oder 1 (OS/2), dann aber mit Aufrufen an RTM
   oder ohne jede DLL und ohne Fensterart (0300h). Ein OS/2-Programm ruft
   immer eine DLL (schon DosExit), GUI.EXE hat 0200h. DLLs (8000h) nie.
   b: Puffer, 64 Byte in DGROUP. -> Bit 0 DOS-Programm, Bit 1 gebunden
   (Family API, NEBOUND 0800h) */
int __far ne_dos(struct ifs_file __far *f, unsigned fx, unsigned char *b)
{
    unsigned n, i, k, mod, imp;
    int bound;

    if (ifs_read(f, fx, KDATA, (unsigned)b, 64) != 64 || (b[0x0D] & 0x80))
        return 0;
    if (b[0x36] == 5)
        return 1;
    bound = b[0x0D] & 8 ? 2 : 0;
    if (b[0x36] != 1)
        return bound;
    n = b[0x1E] | (b[0x1F] << 8);
    if (!n)                                     /* GUI.EXE: 0200h        */
        return b[0x0D] & 3 ? bound : 1;
    mod = b[0x28] | (b[0x29] << 8);
    imp = b[0x2A] | (b[0x2B] << 8);
    for (i = 0; i < n && i < 64; i++) {
        if (ifs_read(f, (unsigned long)fx + mod + i * 2, KDATA, (unsigned)b, 2) != 2)
            break;
        k = b[0] | (b[1] << 8);
        if (ifs_read(f, (unsigned long)fx + imp + k, KDATA, (unsigned)b, 4) == 4 &&
            b[0] == 3 && b[1] == 'R' && b[2] == 'T' && b[3] == 'M')
            return 1;
    }
    return bound;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.3 - NE-Lader (New Executable) mit DLLs (KTEXT5).
 *
 * 5.6 (Rueckport): KTEXT3, Speicher in 256-Byte-Einheiten statt Seiten
 * (pg_t = Einheit), kein Kernel-Alias, NEX im Segment der Modultabelle
 * hinter den Modulen, ne_r3int ueber den #GP des 286 (start.asm exc13).
 *
 * Grundlage der GUI (docs/GUI-WIN16.md, Stufe 1): Programme und DLLs im
 * NE-Format (Windows 3.x, OS/2 1.x; Open Watcom `format os2`/`windows`).
 *
 * Aufteilung wie OS/2 1.x (Entwurfsfrage 1, Vorschlag A): jeder Task
 * behaelt seine LDT. Segment k einer EXE liegt im Eintrag k + 1 (0 und 1
 * bleiben frei - dort haengen bei FX-Programmen Code-Verwerfen und Daten-
 * segment, codeswap.c). Eine DLL wird einmal geladen; ihre Segmente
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
#include "k2.h"                         /* KTEXT3, k2.h zuletzt           */

/* 5.x: Einheiten zu 256 Byte statt Seiten, kein Kernel-Alias */
typedef unsigned pg_t;
#define MEM_PAGE    MEM_UNIT
#define PG_LIN(u)   ((unsigned long)(u) << 8)
#define PAGES(b)    ((unsigned)(((unsigned long)(b) + MEM_UNIT - 1) >> 8))
void __far kf_klog(unsigned sel, unsigned off, unsigned n);
#define klog(s, o, n) kf_klog((s), (o), (n))

pg_t __far kf_mem_get(unsigned n);
pg_t __far kf_mem_get_hi(unsigned n);
pg_t __far kf_mem_get_cur(unsigned n, int res);
unsigned __far kf_seg_alloc(int t, unsigned size);
unsigned __far kf_seg_free(int t, unsigned sel);
extern unsigned alloc_units;
extern unsigned image_units;
static unsigned char bkl_hold;       /* 5.x: ohne Bedeutung (kooperativ) */
/* 5.x: jeder FAPI-Aufruf haelt die Kernelsperre (kooperativ) - der Lader
   braucht keine eigene, kein anderer Task laedt dazwischen */
#define kf_ne_lock(on)  ((void)0)
#define kf_ne_other()   0
extern int sys_drive;

#define NEMOD   8                       /* geladene DLLs (5.x: 32 KB Tabelle; alle
                                           DLLs der OS/2-Schicht, 5.7)    */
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

extern unsigned ldt_lo[];               /* kernel.c, ldt_free            */
unsigned char ne_sh[128];               /* LDT-Eintraege der DLLs         */
static unsigned ne_sel;                 /* Kernelsegment der Modultabelle,
                                           erst mit der ersten DLL (ne_tab) */
static unsigned nex_sel;                /* NEX() aller Tasks (ne_init)    */
#define M(m) ((struct nemod __far *)MK_FP(ne_sel, (m) * NEMSZ))

/* Datei und Ressourcen der EXE je Task (hinter den Modulen) */
struct neexe {
    unsigned char  drive;
    char           path[96];
    unsigned long  rpos;
    unsigned       rlen;
    unsigned short stat;                /* DLLs der EXE (Importe, Bitmaske) */
    unsigned char  dl[NEMOD];           /* DosLoadModule je DLL (Zaehler)   */
    unsigned short envsel, cmdoff;      /* OS/2-Umgebung (ne_env)           */
};
/* 5.x: eigenes kleines Kernelsegment (die Modultabelle kommt erst mit
   der ersten DLL, main feb8255) */
#define NEX(t) ((struct neexe __far *)MK_FP(nex_sel, (PR(t)) * sizeof(struct neexe)))

/* Ring-3-Stummel fuer die Start-Routinen der DLLs (gemeinsamer Eintrag).
   Stapel: je DLL Kennung, DS, Heap, IP, CS; dann 0, DS, IP, CS der EXE.
     next: pop ax / test ax,ax / jz done / pop ds / pop cx / mov di,ds
           push ds / pop es / mov bp,sp / call far [bp] / add sp,4
           test ax,ax / jnz next / mov ax,FAPI_EXIT / mov bx,255
           call 0023:0000 / jmp $
     done: pop ds / push ds / pop es / mov cx,ds / lsl cx,cx / inc cx /
           xor bp,bp / retf - CX = Groesse von DGROUP wie bei OS/2
           (0 = 64 KB): danach richtet Microsoft C den Heap ein
   Ab NE_RSTUB derselbe Lauf fuer DosLoadModule (FAPI_MODULE): hinter der
   Liste liegen Kennung, BP, SI, DI, BX, CX, DX, ES, DS, IP, CS des
   Aufrufers. Scheitert eine Start-Routine (AX = 0): Rest der Liste weg,
   MODULE_FREE der Kennung, AX = FAPI_ERR_DENIED; sonst AX = 0.
     next: (wie oben) ... test ax,ax / jnz next
     fail: pop ax / test ax,ax / jz fd / add sp,8 / jmp fail
     fd:   pop cx / mov ax,FAPI_MODULE / mov bx,MODULE_FREE
           call 0023:0000 / mov ax,FAPI_ERR_DENIED / jmp rest
     done: pop bp / xor ax,ax
     rest: pop bp/si/di/bx/cx/dx/es/ds / retf                         */
#define NE_RSTUB 48
static const unsigned char ne_stubc[] = {
    0x58, 0x85, 0xC0, 0x74, 0x1F, 0x1F, 0x59, 0x8C, 0xDF, 0x1E, 0x07, 0x89,
    0xE5, 0xFF, 0x5E, 0x00, 0x83, 0xC4, 0x04, 0x85, 0xC0, 0x75, 0xE9, 0xB8,
    FAPI_EXIT, 0x00, 0xBB, 0xFF, 0x00, 0x9A, 0x00, 0x00, 0x23, 0x00, 0xEB, 0xFE,
    0x1F, 0x1E, 0x07, 0x8C, 0xD9, 0x0F, 0x03, 0xC9, 0x41, 0x31, 0xED, 0xCB,
    /* NE_RSTUB */
    0x58, 0x85, 0xC0, 0x74, 0x2D, 0x1F, 0x59, 0x8C, 0xDF, 0x1E, 0x07, 0x89,
    0xE5, 0xFF, 0x5E, 0x00, 0x83, 0xC4, 0x04, 0x85, 0xC0, 0x75, 0xE9,
    0x58, 0x85, 0xC0, 0x74, 0x05, 0x83, 0xC4, 0x08, 0xEB, 0xF6,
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
    unsigned        tn, tlen;
    unsigned char   mod[NEMODS];        /* Modulverweis -> Platz          */
    char            path[128];          /* Pfad dieser Stufe              */
};
static struct nectx nc[NEDEPTH];
static struct neseg xseg[NESEG];        /* Segmente der EXE (Stufe 0)     */
static unsigned ne_floor;               /* gemeinsame Eintraege erst ab hier */
static int nd = -1;                     /* aktuelle Stufe                 */
static unsigned char rb[256];           /* Relokationen (32 je Stueck)    */
static char np[IFS_PATHLEN];

#define H16(c, o) ((c)->h[o] | ((unsigned)(c)->h[(o) + 1] << 8))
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
#define SH(i)      NE_SH(i)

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
    return b;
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
    for (i = nldt - 1; i >= ne_floor && i >= 2; i--) {
        if (SH(i))
            continue;
        for (t = 0; t < NTASK; t++)
            if (task[t].state != T_FREE && LDT(t, i)->access)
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
            mem_free(p->seg[k].pg, p->seg[k].pages);
            image_units -= p->seg[k].pages;
        }
        if (p->seg[k].idx)
            ne_sh[p->seg[k].idx >> 3] &= (unsigned char)~(1 << (p->seg[k].idx & 7));
    }
    p->used = 0;
}

/* MEM: Einheiten aller geladenen DLLs (in image_units enthalten) */
unsigned long __far ne_pages(void)
{
    unsigned long n = ne_stubpg ? 1 : 0;
    unsigned m, k;
    for (m = 0; ne_sel && m < NEMOD; m++)
        if (M(m)->used)
            for (k = 0; k < M(m)->nseg; k++)
                if (M(m)->seg[k].pg)
                    n += M(m)->seg[k].pages;
    return n;
}

/* rbox.c raeumt den Speicher unter 640 KB (rv_pass), wie shr_at/shr_moved:
   Block i der DLLs (gemeinsame Segmente, Vorlagen der Instanzdaten) bzw.
   der Stummel -> erste Einheit und Groesse; 0 = keiner. Die LDT-Eintraege
   der Programme sind Aliase, die legt rbox.c um */
#define NE_NBLK (NEMOD * NESEG)
unsigned __far ne_at(unsigned i, unsigned *units)
{
    struct neseg __far *g;
    *units = 1;
    if (i == NE_NBLK)
        return ne_stubpg;
    if (i > NE_NBLK)
        return 0xFFFFU;                 /* hinter dem letzten (memmap.c) */
    if (!ne_sel || !M(i / NESEG)->used || i % NESEG >= M(i / NESEG)->nseg)
        return 0;
    g = &M(i / NESEG)->seg[i % NESEG];
    *units = g->pages;
    return g->pg;
}

/* MEM /D (memmap.c): Modulname, NEMOD = Stummel */
const char __far * __far ne_name(unsigned m)
{
    return m < NEMOD && ne_sel && M(m)->used ? M(m)->name : 0;
}

void __far ne_moved(unsigned i, unsigned pg)
{
    if (i == NE_NBLK)
        ne_stubpg = pg;
    else
        M(i / NESEG)->seg[i % NESEG].pg = pg;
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

/* Codesegment ab 32 KB auf 4 KB ausgerichtet anlegen (Rest gleich wieder
   frei): QEMU 8.2 fuehrt 16-Bit-Spruenge ueber 64 KB falsch aus, wenn
   Quelle und ungekuerztes Ziel auf derselben 4-KB-Seite liegen
   (tools/wrapcheck.py) - auf main liegen Segmente auf 64 KB, hier nur auf
   256 Byte, und GUI.EXE stuerzte je nach Speichergroesse in gdi_TEXT ab.
   Echte 286 und 86Box brauchen es nicht; es kostet nur etwas Zerstueckelung. */
static pg_t mem_get_code(unsigned n)
{
    pg_t u, a;
    if (n < 128)
        return kf_mem_get_hi(n);
    u = kf_mem_get_hi(n + 15);
    if (!u)
        return kf_mem_get(n);
    a = (u + 15) & ~15u;
    if (a > u)
        mem_free(u, a - u);
    if (a < u + 15)
        mem_free(a + n, u + 15 - a);
    return a;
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
        } else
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
    if (!nex_sel)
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
    /* suchen: Verzeichnis des Ladenden, \DOS\SYSTEM, \DOS */
    for (k = 0; k < 3; k++) {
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
    return USEL(m < 0 ? xseg[s - 1].idx : M(m)->seg[s - 1].idx);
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
    unsigned long fo, sz;
    unsigned k, ns, al, fl, len, mn, i, tlen, auto_s, nmod;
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
            xseg[k].pg = 0, xseg[k].idx = 0;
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
        (m < 0 && ns + 2 > nldt)) {
        ne_log("NE: zu viele Segmente/Module ", 0);
        goto out;
    }
    if (m < 0)
        ne_floor = ns + 2;
    tlen = H16(c, NE_ENTTAB) + H16(c, NE_CBENT);
    if (tlen < H16(c, NE_IMPTAB) || tlen > 0xF000U)
        goto out;
    c->tlen = tlen;
    c->tn = PAGES(tlen);
    c->tu = kf_mem_get(c->tn);
    if (!c->tu) {
        err = EXEC_ERR_NOMEM;
        goto out;
    }
    tmap(c);
    if (nread(&c->f, c->neoff, SCRATCH, 0, tlen))
        goto out;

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

    /* 2. Segmente anlegen und fuellen */
    auto_s = H16(c, NE_AUTO);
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
        g.pg = g.acc == ACC_UCODE ? mem_get_code(g.pages) : kf_mem_get(g.pages);
        if (!g.pg) {
            err = EXEC_ERR_NOMEM;
            goto out;
        }
        g.idx = m < 0 ? k + 2 : sh_alloc();
        if (m < 0) {
            xseg[k] = g;
            alloc_units += g.pages;
        } else {
            M(m)->seg[k] = g;
            M(m)->nseg = k + 1;
            image_units += g.pages;
            if (!g.idx) {
                ne_log("NE: LDT voll ", 0);
                err = EXEC_ERR_NOMEM;
                goto out;
            }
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
    }

    /* 3. Relokationen */
    for (k = 0; k < ns; k++) {
        unsigned o = H16(c, NE_SEGTAB) + k * 8;
        tmap(c);
        fo = (unsigned long)t16(o) << al;
        len = t16(o + 2);
        if (fo && (t16(o + 4) & 0x100) &&
            reloc(c, m, k, fo + (len ? len : 0x10000UL))) {
            ne_log("NE: Relokation gescheitert ", m >= 0 ? M(m)->name : 0);
            err = EXEC_ERR_DLL;                 /* meist fehlender Import  */
            goto out;
        }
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
            unsigned w = nil * 5 + 4, sp2 = st->sp - w * 2, q;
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
                s[q++] = p->iip;
                s[q++] = USEL(p->seg[p->ics - 1].idx);
            }
            s[q++] = 0;
            s[q++] = st->ds;
            s[q++] = st->ip;
            s[q++] = st->cs;
            st->cs = USEL(ne_stub);
            st->ip = 0;
            st->sp = sp2;
        }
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

/* NE-Programm in Task t laden (load_program, nachdem load_image FX
   abgelehnt hat). EXEC_ERR_FORMAT: keine NE-Datei */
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
    ldt_lo[t] = 0;
    ne_floor = 2;
    NEX(t)->envsel = NEX(t)->cmdoff = 0;
    r = ne_do(t, drive, path, -1, st);
    NEX(t)->stat = r ? 0 : task[t].nemods & 0x7FFF;
    if (r) {
        for (i = ne_floor; i < nldt; i++)       /* Instanzkopien der DLLs */
            if (LDT(t, i)->access && !(LDT(t, i)->rsv & D_ALIAS)) {
                unsigned n = PAGES((unsigned long)LDT(t, i)->limit + 1);
                mem_free((unsigned)(dbase(LDT(t, i)) >> 8), n);
                alloc_units -= n;
                LDT(t, i)->access = 0;
            }
        ne_task_end(t);                         /* schon angehaengte DLLs */
        for (i = 2; i < LDTN(t); i++)              /* Aliase wieder weg      */
            if (LDT(t, i)->rsv & D_ALIAS)
                LDT(t, i)->access = 0, LDT(t, i)->rsv = 0;
        for (m = 0; ne_sel && m < NEMOD; m++)   /* dabei geladen, ohne Benutzer */
            if (M(m)->used && !M(m)->refs)
                mod_free(m);
    }
    ne_floor = 2;
    ne_ulk();
    return r;
}

/* Umgebungssegment wie OS/2 1.x fuer ein NE-Programm (docs/OS2-1X.md):
   "NAME=WERT\0...\0\0", dahinter der Programmname "D:\PFAD\PROG.EXE\0"
   und die Befehlszeile "argv[0]\0Argumente\0\0" (argv[0] ebenfalls der
   volle Name). Beim Start AX = Selektor, BX = Offset der Befehlszeile (die
   OS/2-Laufzeit von Watcom und Microsoft C liest beides). Gewoehnliches
   Segment des Programms (DosAllocSeg). e = Umgebung, a = Argumente.
   0 = kein Platz. */
unsigned __far ne_env(int t, int drive, const char *path, const char __far *e,
                      const char __far *a, unsigned *bx)
{
    char __far *o = (char __far *)MK_FP(SCRATCH, 0);
    unsigned i, n, k, sel;
    for (n = 0; path[n]; n++)
        ;
    sel = kf_seg_alloc(t, FAPI_ENVSIZE + FAPI_ARGLEN + 2 * n + 12);
    if (sel == FAPI_ERROR)
        return 0;                       /* SCRATCH zeigt auf das Segment  */
    for (i = n = 0; e[i] && i < FAPI_ENVSIZE - 1; i++) {        /* Umgebung */
        while (e[i] && i < FAPI_ENVSIZE - 1)
            o[n++] = e[i++];
        o[n++] = 0;
    }
    if (!n)
        o[n++] = 0;
    o[n++] = 0;
    for (k = 0; k < 2; k++) {                   /* Programm mit Pfad, dann */
        if (k)                                  /* als argv[0] noch einmal */
            *bx = n;
        o[n++] = (char)('A' + drive);
        o[n++] = ':';
        for (i = 0; path[i]; i++)
            o[n++] = path[i];
        o[n++] = 0;
    }
    for (i = 0; a[i] == ' '; i++)               /* Argumente (Rest ist 0) */
        ;
    for (; a[i] && i < FAPI_ARGLEN; i++)
        o[n++] = a[i];
    NEX(t)->envsel = sel;
    NEX(t)->cmdoff = *bx;
    return sel;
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
    if (!nex_sel) {
        nex_sel = kseg_alloc((unsigned long)NTASK * sizeof(struct neexe));
        if (!nex_sel)
            return EXEC_ERR_NOMEM;
        for (t = 0; t < NTASK; t++) {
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

/* Modultabelle (NEMOD x 4 KB) erst anlegen, wenn die erste DLL kommt:
   NE-Programme ohne eigene DLLs (GUI.EXE) brauchen sie nicht (main
   feb8255, A4) */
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
                mem_free((unsigned)(dbase(LDT(t, i)) >> 8), n);
                alloc_units -= n;
            }
            LDT(t, i)->access = 0;
            LDT(t, i)->rsv = 0;
        }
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
           mit Pfad nur dieser */
        for (k = 3; k < 7 && r; k = k == 3 ? (hp ? 7 : 0) : k == 2 ? 7 : k + 1) {
            int d = sys_drive;
            if (k == 3 && drive < 0)
                continue;
            j = 0;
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
            } else {
                d = drive;
                for (j = 0; path[j] && j < IFS_PATHLEN - 1; j++)
                    np[j] = path[j];
                np[j] = 0;
            }
            if (k < 3) {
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
        unsigned w = nil * 5 + 1 + 11, sp = fr[12], ss = fr[13], q;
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
        scratch2_map(dbase(sd), sd->limit);
        s = MK_FP(SCRATCH2, sp - w * 2);
        for (i = 0, q = 0; i < nil; i++) {
            struct nemod __far *p = M(ilist[i]);
            s[q++] = ilist[i] + 1;
            s[q++] = p->ads ? USEL(p->seg[p->ads - 1].idx) : 0;
            s[q++] = p->heap;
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

/* MODULE_NAME: voller Pfad "X:\..." nach buf (IFS_PATHLEN) */
unsigned __far ne_modname(int t, unsigned h, char *buf)
{
    unsigned i;
    int m = h - 1;
    if (h == 0 && nex_sel && (task[t].nemods & NE_EXE) && NEX(t)->drive != 0xFF) {
        buf[0] = (char)('A' + NEX(t)->drive);   /* eigenes Programm (main  */
        buf[1] = ':';                           /* 9031895, Merkliste (84)) */
        for (i = 0; NEX(t)->path[i] && i < sizeof(NEX(t)->path); i++)
            buf[2 + i] = NEX(t)->path[i];
        buf[2 + i] = 0;
        return 0;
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
    if (!nex_sel || !(task[t].nemods & NE_EXE))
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
unsigned long ne_ihnd[NTASK];           /* SEG_INTHND: CS << 16 | IP, 0 aus */
unsigned long ne_nphnd[NTASK];          /* SEG_NPHND (Laden bei Bedarf)   */
unsigned char ne_innp[NTASK];
unsigned short ne_xcpt[NTASK][4];          /* SEG_XCPTHND: IP, CS, SP, SS  */
extern volatile unsigned long ticks;      /* start.asm, irq0                  */
unsigned __far kf_seg_alias(int t, unsigned long base, unsigned limit);  /* kernel.c */
static unsigned long ne_phnd;           /* SEG_PTRHND: Mauszeiger der GUI  */
signed char ne_pht = -1;
volatile unsigned char mou_new;
extern unsigned long slice_start;       /* kernel.c                       */
#define PTSLICE 5                       /* 50 ms                          */
static unsigned short ne_sel40s[NTASK]; /* SEG_SEL40: Ersatz fuer 0040h   */
int __far kf_user_ok(unsigned sel, unsigned off, unsigned len, int write);

/* eigener Eintrag (kein Alias, nicht geteilt); P = 0 gilt nur bei Code
   als belegt (SEG_ABSENT) - fehlende Daten hat die Auslagerung (5.4) */
static struct desc __far *own_seg(int t, unsigned sel)
{
    unsigned idx = sel >> 3;
    struct desc __far *d;
    if (!(sel & 4) || idx < 2 || idx >= LDTN(t) || SH(idx))
        return 0;
    d = LDT(t, idx);
    if (!d->access || (d->rsv & D_ALIAS) ||
        (!(d->access & 0x80) && (d->access & 0x18) != 0x18))
        return 0;                       /* frei, Alias, ausgelagert       */
    return d;
}

/* Eigenes Datensegment, das gerade ausgelagert ist, erst zurueckholen (ein
   Zugriff genuegt: #NP -> seg_np): own_seg lehnte es sonst ab, und die
   GUI merkte es nicht - ein Codesegment, das zwischen Laden und SEG_TOCODE
   hinausging, blieb Daten, der erste Aufruf endete mit #GP (PowerPoint
   neben Word und Excel). 0A5h = SW_MARK (kernel.c) */
/* PUSH ES, MOV ES,AX, POP ES (einen Lesezugriff ohne Ziel streicht Watcom,
   auch mit volatile) */
static unsigned char abs_no;            /* abs_drop: nichts mehr zu holen */
static void seg_touch(unsigned sel);
#pragma aux seg_touch = 0x06 0x8E 0xC0 0x07 __parm [__ax];
static void seg_back(int t, unsigned sel)
{
    unsigned idx = sel >> 3, n;
    pg_t u;
    struct desc __far *d;
    if (!(sel & 4) || idx < 2 || idx >= LDTN(t) || SH(idx))
        return;
    d = LDT(t, idx);
    if ((d->access & 0x98) == 0x10 && !(d->rsv & D_ALIAS) && d->base_hi == 0xA5)
        seg_touch(sel);
    else if (CODE_GONE(d)) {            /* abs_drop: wieder Speicher, leer */
        n = (d->limit >> 8) + 1;
        if (!(u = kf_mem_get_cur(n, (d->access & ACC_DISC) != 0)))
            return;
        scratch_map(PG_LIN(u), n * MEM_PAGE - 1);
        zero_seg(SCRATCH, n * (MEM_PAGE / 2));  /* wie seg_alloc          */
        d->base_lo = (unsigned short)(u << 8);
        d->base_hi = (unsigned char)(u >> 8);
        alloc_units += n;
        abs_no = 0;
    }
}

/* Speicher knapp (mem_get): Codesegmente, die das Programm noch gar nicht
   gebraucht hat (SEG_ABSENT, der #NP-Handler laedt sie erst), geben ihren
   Speicher her, mindestens n Einheiten oder 64 KB je Aufruf. Word, Excel und
   PowerPoint hielten so 7,5 von 16 MB fest. -> 1 = etwas frei geworden */
int __far abs_drop(unsigned n)
{
    struct desc __far *d;
    unsigned i, k, got = 0;
    int t;
    if (abs_no)
        return 0;
    if (n < 256)
        n = 256;
    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE || !ne_nphnd[t])
            continue;
        d = LDT(t, LDT_FIRST_FREE);
        for (i = LDT_FIRST_FREE; i < LDTN(t); i++, d++) {
            if ((d->access & 0x98) != 0x18 || (d->rsv & (D_ALIAS | D_PIN)) ||
                CODE_GONE(d) || SH(i))
                continue;
            k = (d->limit >> 8) + 1;
            mem_free((unsigned)(dbase(d) >> 8), k);
            alloc_units -= k;
            d->base_lo = CODE_GONE_LO;
            d->base_hi = 0xFF;          /* hinter jedem Speicher (rbox.c) */
            if ((got += k) >= n)
                return 1;
        }
    }
    abs_no = 1;
    return got != 0;
}

/* steht Selektor s im Kernelstapel von Task t (gesicherte Register,
   Ruecksprung, Zeiger eines laufenden Aufrufs)? */
static unsigned scan_w(const unsigned __far *p, unsigned n, unsigned s);
#pragma aux scan_w = "cld" "repne scasw" "mov ax,0" "jne l1" "inc ax" "l1:" \
    __parm [__es __di] [__cx] [__ax] __value [__ax] __modify [__cx __di];

/* Speicher knapp: geladenes Win16-Codesegment (t, i) verwerfen (SEG_DISCARD,
   wie DISCARDABLE bei Windows), der #NP-Handler liest es beim naechsten
   Zugriff neu aus der Datei. Zweite Chance ueber das Accessed-Bit. Vorher
   blieb geladener Code liegen, bis nur noch er im RAM war und kein
   ausgelagertes Segment mehr zurueckkam. -> frei gewordene Einheiten */
unsigned __far disc_one(int t, unsigned i)
{
    struct desc __far *d = LDT(t, i);
    unsigned k;
    if ((d->access & (0x98 | ACC_DISC)) != (0x98 | ACC_DISC) || i < LDT_FIRST_FREE ||
        (d->rsv & (D_ALIAS | D_PIN)) || SH(i) || !ne_nphnd[t] || task[t].state == T_FREE)
        return 0;
    if (d->access & 1) {
        d->access &= (unsigned char)~1;
        return 0;
    }
    if (scan_w(MK_FP(KDATA, (unsigned)kstack[t]), KSTACK, USEL(i)))
        return 0;
    k = (d->limit >> 8) + 1;
    d->access &= 0x7F;
    mem_free((unsigned)(dbase(d) >> 8), k);
    alloc_units -= k;
    d->base_lo = CODE_GONE_LO;
    d->base_hi = 0xFF;                  /* wie abs_drop                  */
    return k;
}

/* mindestens n Einheiten so frei machen (mem_room) -> 1 = etwas frei */
int __far disc_drop(unsigned n)
{
    unsigned i, got = 0;
    int t, p;
    for (p = 0; p < 2; p++)
        for (t = 0; t < NTASK; t++)
            for (i = LDT_FIRST_FREE; i < LDTN(t); i++)
                if ((got += disc_one(t, i)) >= n)
                    return 1;
    return got != 0;
}

/* ---- Selektoren fuer Win16 (KERNEL.AllocSelector, SetSelectorBase, grosse
   Bloecke; aus 6.6): nur eigene Eintraege, Basis/Grenze nur innerhalb
   eigenen Speichers. 286: Grenze hoechstens 64 KB, Basis 24 Bit ---- */
#define LDT_FIRST 2
/* lineare Adresse lin in einem eigenen Segment (kein Alias)? Es bekommt
   gleich einen Alias, bleibt also ab jetzt liegen (D_PIN) */
static int own_lin(int t, unsigned long lin)
{
    unsigned i;
    struct desc __far *d;
    unsigned long b;
    for (i = LDT_FIRST; i < LDTN(t); i++) {
        d = LDT(t, i);
        if ((d->access & 0x80) && !(d->rsv & D_ALIAS) && !SH(i) &&
            lin >= (b = dbase(d)) && lin <= b + d->limit) {
            d->rsv |= D_PIN;
            return 1;
        }
    }
    return 0;
}
/* k freie LDT-Eintraege am Stueck -> erster, 0 = keine */
static unsigned ldt_run(int t, unsigned k)
{
    unsigned i, j;
    unsigned top = nldt, res = top - (top >> 3);
    do                                  /* res..top wie in ldt_free      */
        for (i = LDT_FIRST; i + k <= LDTN(t); i++) {
            if (i < top && i + k > res) {
                i = top - 1;
                continue;
            }
            for (j = 0; j < k && !LDT(t, i + j)->access && !SH(i + j); j++)
                ;
            if (j == k)
                return i;
            i += j;
        }
    while (!kf_ldt_grow(t));
    return 0;
}

static unsigned sel_ops(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    struct desc __far *d, __far *e;
    struct fapi_segdesc __far *q = MK_FP(ds, b);
    unsigned i, k;
    if (op == SEG_NEWSEL) {             /* a Eintraege, P = 0 (Daten)    */
        if (!a || a > 64 || !(i = ldt_run(t, a)))
            return FAPI_ERROR;
        for (k = 0; k < a; k++)
            desc_put(t, i + k, 0, 0, ACC_UDATA & 0x7F, 1);
        return USEL(i);
    }
    if (op == SEG_HUGE) {               /* a * 256 Byte, Kacheln zu 64 KB */
        unsigned long rest = (unsigned long)a << 8;
        unsigned nt = (unsigned)((rest + 0xFFFFUL) >> 16), n;
        pg_t u;
        if (a < 2 || !(i = ldt_run(t, nt)))
            return FAPI_ERROR;
        u = kf_mem_get_cur(a, 0);       /* am Stueck, eine Einheit 256 B  */
        if (!u)
            return FAPI_ERROR;
        for (k = 0; k < nt; k++, rest -= 0x10000UL) {
            /* jede Kachel ein eigenes Segment (task_end/seg_free geben sie
               einzeln frei); Grenze bis zum Blockende, hoechstens 64 KB */
            n = rest > 0x10000UL ? 256 : (unsigned)(rest >> 8);
            desc_put(t, i + k, PG_LIN(u + k * 256U), (unsigned)(rest > 0x10000UL ? 0xFFFFUL : rest - 1),
                     ACC_UDATA, 0);
            alloc_units += n;
        }
        return USEL(i);
    }
    k = a >> 3;
    if (!(a & 4) || k < LDT_FIRST || k >= LDTN(t) || SH(k))
        return FAPI_ERROR;
    d = LDT(t, k);
    if (!d->access)
        return FAPI_ERROR;
    switch (op) {
    case SEG_ALIAS:                     /* Alias (Daten/Code) auf a       */
        if ((!(d->access & 0x80) && (d->access & 0x18) != 0x18) || !(i = ldt_run(t, 1)))
            return FAPI_ERROR;          /* ausgelagert: Basis ist keine   */
        e = LDT(t, i);
        e->limit = d->limit;
        e->base_lo = d->base_lo;
        e->base_hi = d->base_hi;
        e->rsv = (d->rsv & 0xFF00) | D_ALIAS;
        d->rsv |= D_PIN;
        e->access = (b ? ACC_UCODE : ACC_UDATA) & (d->access | 0x7F);
        return USEL(i);
    case SEG_GETDESC:
        if (!kf_user_ok(ds, b, sizeof(*q), 1))
            return FAPI_ERROR;
        q->base = dbase(d);
        q->limit = d->limit;
        q->acc = d->access;
        return 0;
    case SEG_SETDESC:                   /* nur eigene Alias-Eintraege     */
        if (!(d->rsv & D_ALIAS) || !kf_user_ok(ds, b, sizeof(*q), 0) ||
            q->limit > 0xFFFFUL || q->base > 0xFFFFFFUL ||
            (q->acc & 0x7F) != (ACC_UDATA & 0x7F) && (q->acc & 0x7F) != (ACC_UCODE & 0x7F))
            return FAPI_ERROR;
        if ((q->acc & 0x80) &&          /* sichtbar: Speicher muss eigen sein */
            (!own_lin(t, q->base) || !own_lin(t, q->base + q->limit)))
            return FAPI_ERROR;
        desc_put(t, k, q->base, (unsigned)q->limit, (unsigned char)q->acc, 1);
        return 0;
    }
    return FAPI_ERROR;
}

/* Handler des Platzes t zuruecksetzen (task_end) */
void __far ne_hreset(int t)
{
    ne_ihnd[t] = ne_nphnd[t] = 0;
    if (ne_pht == t)
        ne_pht = -1;
    ne_innp[t] = 0;
    ne_xcpt[t][1] = 0;
    ne_sel40s[t] = 0;
}

unsigned __far ne_segctl(int t, unsigned op, unsigned a, unsigned b, unsigned ds)
{
    struct desc __far *d;
    unsigned long base;
    unsigned oldn, newn;
    pg_t u;
    if (op == SEG_OS2ENV)               /* DOSCALLS.DosGetEnv          */
        return a ? NEX(t)->cmdoff : NEX(t)->envsel;
    if (op <= SEG_REALLOC || op == SEG_ALIAS || op == SEG_GETDESC)
        seg_back(t, a);
    if (op == SEG_DISCARD && !a) {      /* np_load ist fertig            */
        ne_innp[t] = 0;
        return 0;
    }
    if ((a & 4) && op != SEG_ABSENT && op != SEG_DISCARD && op != SEG_INTHND && op != SEG_NPHND &&
        op != SEG_XCPTHND && op < SEG_NEWSEL && (a >> 3) < LDTN(t) && CODE_GONE(LDT(t, a >> 3)))
        return FAPI_ERROR;              /* kein Speicher zum Nachladen     */
    if (op >= SEG_ALIAS && op <= SEG_HUGE)
        return sel_ops(t, op, a, b, ds);
    if (op == SEG_INTHND || op == SEG_NPHND) {
        unsigned long *h = op == SEG_INTHND ? &ne_ihnd[t] : &ne_nphnd[t];
        *h = ((unsigned long)a << 16) | b;
        if (a && (a & 7) != 7)
            *h = 0;
        return a && !*h ? FAPI_ERROR : 0;
    }
    if (op == SEG_XCPTHND) {
        unsigned short *x = ne_xcpt[t];
        struct fapi_xcpt_reg __far *q = MK_FP(ds, b);
        x[1] = 0;
        if (!a)
            return 0;
        if (!kf_user_ok(ds, b, sizeof(*q), 0) || (q->cs & 7) != 7 || (q->ss & 7) != 7 ||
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
    if (op == SEG_SEL40) {              /* Ersatz fuer Selektor 0040h  */
        if (a && ((a & 7) != 7 || !own_seg(t, a)))
            return FAPI_ERROR;
        ne_sel40s[t] = a;
        return 0;
    }
    if (op == SEG_TICKS) {              /* Uhr der GUI ohne Aufruf        */
        unsigned s = kf_seg_alias(t, KDATA_LIN + (unsigned)&ticks, 3);
        if (s < FAPI_ERR_FIRST)
            LDT(t, s >> 3)->access = 0xF0;      /* Ring 3, nur lesen      */
        return s;
    }
    d = own_seg(t, a);
    if (!d)
        return FAPI_ERROR;
    switch (op) {
    case SEG_TOCODE:
        d->access = ACC_UCODE;
        return 0;
    case SEG_TODATA:
        d->access = ACC_UDATA;
        return 0;
    case SEG_ABSENT:                    /* nur Code (Daten: Auslagerung) */
        if ((d->access & 0x18) != 0x18)
            return FAPI_ERROR;
        d->access &= 0x7F;
        abs_no = 0;
        return 0;
    case SEG_DISCARD:                   /* verwerfbar (disc_drop)        */
        if ((d->access & 0x18) != 0x18 || !ne_nphnd[t])
            return FAPI_ERROR;
        d->access |= ACC_DISC;
        return 0;
    case SEG_REALLOC:
        if ((d->access & 0x98) != 0x90)
            return FAPI_ERROR;          /* nur Daten                       */
        oldn = PAGES((unsigned long)d->limit + 1);
        newn = b ? PAGES(b) : (unsigned)(0x10000UL / MEM_PAGE);   /* 0 = 64 KB */
        if (newn < oldn && (a >> 3) != 1) {     /* an Ort und Stelle: ohne */
            mem_free((unsigned)(dbase(d) >> 8) + newn, oldn - newn);    /* Kopie */
            alloc_units -= oldn - newn;         /* und auch, wenn nichts  */
            d->limit = b - 1;                   /* mehr frei ist          */
        } else if (newn != oldn) {
            bkl_hold++;
            u = kf_mem_get_cur(newn, 0);
            if (!u) {
                bkl_hold--;
                return FAPI_ERROR;
            }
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
            mem_free((unsigned)(base >> 8), oldn);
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

/* Ausnahmen aus Ring 3 (start.asm r3_try -> gp_r3 in kernel.c), Rahmen f
   auf dem Kernelstapel: f[0] Vektor, f[1] Fehlercode, f[2] IP, f[3] CS,
   f[4] FLAGS, f[5] SP, f[6] SS; darunter f[-1] BP, f[-2..-9] PUSHA (AX
   CX DX BX SP BP SI DI), f[-10] DS, f[-11] ES - r3_try stellt sie aus
   dem Rahmen wieder her. -> 0 erledigt (IRET), 1 Fehler wie bisher */
static unsigned xc_lsl(unsigned sel);
#pragma aux xc_lsl = 0x0F 0x03 0xC3 0x74 0x02 0x31 0xC0 __parm [__bx] __value [__ax];
#define F_DS(f) ((f)[-10])
#define F_ES(f) ((f)[-11])
#define F_SP    5
#define F_SS    6

/* Programmstapel: n Worte w[] darauf, dann CS:IP = h */
static unsigned r3_push(unsigned *f, unsigned w0, unsigned long h)
{
    unsigned sp = f[F_SP];
    unsigned __far *s;
    if (sp < 16 || xc_lsl(f[F_SS]) < sp - 1)
        return 1;
    sp -= 8;
    s = MK_FP(f[F_SS], sp);
    s[0] = w0;
    s[1] = f[2];
    s[2] = f[3];
    s[3] = f[4];
    f[F_SP] = sp;
    f[3] = (unsigned)(h >> 16);
    f[2] = (unsigned)h;
    f[4] &= ~0x100u;                    /* TF                              */
    return 0;
}

/* Takt aus Ring 3 (start.asm irq0) im Prozess der GUI: wartet ein Maus-
   ereignis oder ist seine Zeitscheibe um, springt er in den Handler
   (SEG_PTRHND). Der zieht den Zeiger nach und gibt ab - sonst standen
   Maus und alle Sitzungen, solange ein Win16-Programm nur rechnet. Er
   prueft selbst, ob der unterbrochene Code das erlaubt; sonst kommt der
   naechste Takt wieder. f: wie r3_try ab "Vektor" (f[2] IP, f[3] CS ...) */
void __far ne_ptr(unsigned *f)
{
    if ((mou_new || get_ticks() - slice_start >= PTSLICE) &&
        (f[4] & 0x200) && f[F_SP] >= 256)
        r3_push(f, 0, ne_phnd);
}

/* #NP: Codesegment mit P = 0 (SEG_ABSENT) -> Handler des Prozesses
   (SEG_NPHND) mit dem Selektor statt n; IP bleibt auf dem Befehl, das
   IRET des Handlers wiederholt ihn */
static unsigned ne_r3np(int t, unsigned *f)
{
    unsigned sel = (f[1] & 0xFFF8u) | 7;
    struct desc __far *d;
    if (!ne_nphnd[t] || (f[1] & 3) || !(f[1] & 4))
        return 1;
    d = own_seg(t, sel);
    if (!d || (d->access & 0x80))
        return 1;
    ne_innp[t] = 1;                     /* Nachladen darf an die Reserve,
                                           bis SEG_DISCARD mit 0         */
    return r3_push(f, sel, ne_nphnd[t]);
}

/* sonst toedliche Ausnahme -> Handler des Prozesses (SEG_XCPTHND) auf
   dessen eigenem Stapel, struct fapi_xcpt_info oben darauf; danach aus */
static unsigned ne_r3x(int t, unsigned *f)
{
    unsigned short *x = ne_xcpt[t];
    struct fapi_xcpt_info __far *i;
    unsigned sp;
    if (!x[1])
        return 1;
    sp = x[2] - sizeof(*i);
    if (xc_lsl(x[3]) < x[2] - 1)
        return 1;
    i = MK_FP(x[3], sp);
    i->vec = f[0];
    i->err = f[1];
    i->ip = f[2];
    i->cs = f[3];
    i->flags = f[4];
    i->sp = f[F_SP];
    i->ss = f[F_SS];
    i->ds = F_DS(f);
    i->es = F_ES(f);
    i->thread = 0;
    i->cr2 = 0;
    f[F_SS] = x[3];
    f[F_SP] = sp;
    f[3] = x[1];
    f[2] = x[0];
    f[4] &= ~0x100u;
    x[1] = 0;                           /* einmal: der Handler setzt neu   */
    return 0;
}

/* Selektor 0040h aus Win16-Code (aus 6.6): Windows 3.x hat in der GDT
   einen Eintrag 40h auf den BIOS-Datenbereich, manche Programme laden ihn
   fest (ClipStack, WPlany: #GP mit Fehlercode 0040h). Mit SEG_SEL40 wird
   der Befehl nachgebildet: MOV Sreg, r/m16, POP Sreg, LES/LDS (16-Bit-
   Adressen; ES/SS/DS). -> 0 erledigt */
static unsigned ne_rd16(unsigned sel, unsigned off, unsigned *v)
{
    if (!sel || xc_lsl(sel) < off + 1 || off > 0xFFFEu)
        return 1;
    *v = *(unsigned __far *)MK_FP(sel, off);
    return 0;
}
static unsigned *ne_sreg(unsigned *f, unsigned r)
{
    switch (r) {
    case 0: return &F_ES(f);
    case 2: return &f[F_SS];
    case 3: return &F_DS(f);
    }
    return 0;
}
static unsigned *ne_greg(unsigned *f, unsigned r)  /* AX CX DX BX SP BP SI DI */
{
    if (r == 4)
        return &f[F_SP];
    if (r == 5)
        return &f[-1];                  /* BP des Programms (vor PUSHA)   */
    return &f[-2 - (int)r];
}
static unsigned ne_sel40(int t, unsigned *f)
{
    unsigned cs = f[3], ip = f[2], i;
    unsigned seg = 0xFFFF, op, m, mod, rm, ea, v, len, sel = ne_sel40s[t] | 3;
    unsigned *sr;
    unsigned char b[8];
    if (xc_lsl(cs) < ip + 7 || ip > 0xFFF0u)
        return 1;
    for (i = 0; i < 8; i++)
        b[i] = *(unsigned char __far *)MK_FP(cs, ip + i);
    for (i = 0; i < 4; i++) {           /* Praefixe                         */
        op = b[i];
        if (op == 0x26) seg = 0;
        else if (op == 0x2E) seg = 1;
        else if (op == 0x36) seg = 2;
        else if (op == 0x3E) seg = 3;
        else
            break;
    }
    if (i == 4)
        return 1;
    op = b[i++];
    if (op == 0x07 || op == 0x17 || op == 0x1F) {      /* POP Sreg */
        unsigned r = op == 0x07 ? 0 : op == 0x17 ? 2 : 3;
        if (ne_rd16(f[F_SS], f[F_SP], &v) || (v & 0xFFFC) != 0x40)
            return 1;
        *ne_sreg(f, r) = sel;
        f[F_SP] += 2;
        f[2] = ip + i;
        return 0;
    }
    if (op != 0x8E && op != 0xC4 && op != 0xC5)
        return 1;
    m = b[i++];
    mod = m >> 6;
    rm = m & 7;
    len = i + (mod == 1 ? 1 : mod == 2 || (mod == 0 && rm == 6) ? 2 : 0);
    sr = 0;
    if (op == 0x8E) {
        sr = ne_sreg(f, (m >> 3) & 7);
        if (!sr)
            return 1;
        if (mod == 3) {
            if ((*ne_greg(f, rm) & 0xFFFC) != 0x40)
                return 1;
            *sr = sel;
            f[2] = ip + len;
            return 0;
        }
    } else if (mod == 3)
        return 1;
    /* rm: 0 BX+SI, 1 BX+DI, 2 BP+SI, 3 BP+DI, 4 SI, 5 DI, 6 BP, 7 BX */
    if (mod == 0 && rm == 6) {
        ea = b[i] | (unsigned)b[i + 1] << 8;
        if (seg == 0xFFFF) seg = 3;
    } else {
        ea = *ne_greg(f, rm < 2 || rm == 7 ? 3 : rm < 4 || rm == 6 ? 5 : rm + 2);
        if (rm < 4)
            ea += *ne_greg(f, 6 + (rm & 1));
        if (mod == 1)
            ea += (signed char)b[i];
        else if (mod == 2)
            ea += b[i] | (unsigned)b[i + 1] << 8;
        if (seg == 0xFFFF)
            seg = (rm == 2 || rm == 3 || rm == 6) ? 2 : 3;
    }
    v = seg == 1 ? cs : *ne_sreg(f, seg);
    if (op == 0x8E) {
        if (ne_rd16(v, ea, &m) || (m & 0xFFFC) != 0x40)
            return 1;
        *sr = sel;
    } else {                            /* LES/LDS r16, m16:16             */
        unsigned o;
        if (ne_rd16(v, ea + 2, &m) || (m & 0xFFFC) != 0x40 || ne_rd16(v, ea, &o))
            return 1;
        *ne_greg(f, (b[i - 1] >> 3) & 7) = o;
        *ne_sreg(f, op == 0xC4 ? 0 : 3) = sel;
    }
    f[2] = ip + len;
    return 0;
}

/* INT n aus Ring 3 (#GP, Fehlercode n * 8 + 2) an den Handler (SEG_INTHND).
   Stapel des Programms danach: n, IP hinter dem INT, CS, FLAGS - der
   Handler nimmt n herunter und endet mit IRET. */
/* MSINFO (Word 6 Info/Systeminfo, main 330d431, Merkliste (74)): IN/OUT
   AL an die CMOS-Ports 70h/71h aus einem Prozess mit Win16-INT-Handler -
   auf dem 286 kommt der Zugriff ohne IOPL als #GP(0) an. Index merken,
   71h lesen; Schreiben nach 71h wird verworfen. f[-2] = AX, f[-4] = DX
   (PUSHA unter dem Rahmen, start.asm r3_try) */
static unsigned char ne_cmix;
static unsigned ne_cmos(unsigned *f)
{
    unsigned cs = f[3], ip = f[2], port, len = 1, fl;
    unsigned char op;
    if (xc_lsl(cs) < ip + 1 || ip > 0xFFFDu)
        return 1;
    op = *(unsigned char __far *)MK_FP(cs, ip);
    if (op == 0xFA || op == 0xFB) {             /* CLI/STI: ohne Wirkung wie */
        f[2] = ip + 1;                          /* unter Windows 3.x (5.7.1) */
        return 0;
    }
    if (op == 0xE4 || op == 0xE6) {
        port = *(unsigned char __far *)MK_FP(cs, ip + 1);
        len = 2;
    } else if (op == 0xEC || op == 0xEE)
        port = f[-4];
    else
        return 1;
    if (port != 0x70 && port != 0x71)
        return 1;
    if (op == 0xE6 || op == 0xEE) {             /* OUT                     */
        if (port == 0x70)
            ne_cmix = (unsigned char)f[-2] & 0x7F;
    } else {                                    /* IN                      */
        unsigned char v = ne_cmix;
        if (port == 0x71) {
            fl = irq_off();
            outb(0x70, ne_cmix);
            v = inb(0x71);
            irq_restore(fl);
        }
        f[-2] = (f[-2] & 0xFF00u) | v;
    }
    f[2] = ip + len;
    return 0;
}

unsigned __far ne_r3int(int t, unsigned *f)
{
    unsigned ip, op;
    if (t < 0 || t >= NTASK)
        return 1;
    if (f[0] == 11 && !ne_r3np(t, f))
        return 0;
    if (f[0] == 13 && (f[1] & 0xFFFC) == 0x40 && ne_sel40s[t] && !ne_sel40(t, f))
        return 0;
    if (f[0] == 13 && !f[1] && ne_ihnd[t] && !ne_cmos(f))
        return 0;
    if (f[0] == 13 && ne_ihnd[t] && (f[1] & 7) == 2) {
        ip = f[2];
        op = *(unsigned char __far *)MK_FP(f[3], ip);
        if (op == 0xCD)
            ip += 2;
        else if (op == 0xCC || op == 0xCE)
            ip += 1;
        else
            op = 0;
        if (op) {
            unsigned o = f[2];
            f[2] = ip;
            if (!r3_push(f, f[1] >> 3, ne_ihnd[t]))
                return 0;
            f[2] = o;
        }
    }
    return ne_r3x(t, f);
}

/* ---- 5.x: FAPI 64h-67h hier statt in kernel.c (erstes Codesegment
   ist voll); fr = FAPI-Rahmen des laufenden Tasks ------------------- */
extern int current;
int __far kf_user_str(unsigned sel, unsigned off, char *buf, int max);
int __far kf_user_ok(unsigned sel, unsigned off, unsigned len, int write);
int __far kf_resolve(int t, const char *in, int *drive, char *out);
static char nf_buf[FAPI_PATHLEN], nf_canon[IFS_PATHLEN];

unsigned __far ne_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2,
                       unsigned a3, unsigned short *fr)
{
    int t = PR(current), j;
    switch (fn) {
    case FAPI_GETRES:
        return ne_getres(t, a1, a2, a3);
    case FAPI_GETMOD:
        if (kf_user_str(usel, a1, nf_buf, 16))
            return 0;
        return ne_getmod(t, nf_buf);
    case FAPI_SEGCTL:
        return ne_segctl(t, a1, a2, a3, usel);
    }
    switch (a1) {                               /* FAPI_MODULE            */
    case MODULE_LOAD: {
        int d = -1;
        unsigned h = 0, r;
        if (kf_user_str(usel, a2, nf_buf, FAPI_PATHLEN) || !kf_user_ok(usel, a3, 2, 1))
            return FAPI_ERROR;
        for (j = 0; nf_buf[j]; j++)
            if (nf_buf[j] == ':' || nf_buf[j] == '\\')
                break;
        nf_canon[0] = 0;
        if (nf_buf[j]) {
            if (kf_resolve(current, nf_buf, &d, nf_canon))
                return FAPI_ERROR;
        } else {                                /* aktuelles Verzeichnis  */
            static const char ext[] = ".DLL";
            int k;
            for (j = 0; nf_buf[j] && nf_buf[j] != '.'; j++)
                ;
            if (j <= 8)
                for (k = 0; k < 5; k++)
                    nf_buf[j + k] = ext[k];
            if (j > 8 || kf_resolve(current, nf_buf, &d, nf_canon))
                d = -1, nf_canon[0] = 0;
        }
        r = ne_modload(t, nf_buf, d, nf_canon, fr, &h);
        if (!r)
            *(unsigned short __far *)MK_FP(usel, a3) = h;
        return r;
    }
    case MODULE_FREE:
        return ne_modfree(t, a2);
    case MODULE_PROCADDR: {
        static struct fapi_procaddr pa;
        unsigned r;
        if (!kf_user_ok(usel, a2, sizeof pa, 1))
            return FAPI_ERROR;
        far_copy(KDATA, (unsigned)&pa, usel, a2, sizeof pa);
        pa.name[sizeof pa.name - 1] = 0;
        r = ne_procaddr(t, &pa);
        if (!r)
            far_copy(usel, a2, KDATA, (unsigned)&pa, sizeof pa);
        return r;
    }
    case MODULE_NAME:
        if (!kf_user_ok(usel, a3, FAPI_PATHLEN, 1) || ne_modname(t, a2, nf_canon))
            return FAPI_ERROR;
        for (j = 0; nf_canon[j] && j < FAPI_PATHLEN - 1; j++)
            ;
        far_copy(usel, a3, KDATA, (unsigned)nf_canon, j + 1);
        return 0;
    }
    return FAPI_ERROR;
}

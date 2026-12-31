/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.6 - DOS-Box anlegen: .COM, Startabbild (.IMG), eigener Box-Kern
 * (ATDOSCM.SYS), DOSBOX.INI (EMS-Rahmen, DOS_IMAGE=), Codepage der Box
 *
 * Bis 6.6 in kernel.c (erstes Codesegment), seit 6.8 in KTEXT6: liegt mit
 * v86.c nur bei Bedarf im Speicher (docs/BOXCODE-BEDARF.md), der Aufrufer
 * (start_dos, start_img) ruft deshalb vorher k3_load. Einspruenge sind __far:
 * load_dos, load_mdos, load_img, dos_line, box_same, box_cp. Daten
 * (box_img, box_sec, ini_img ...) stehen weiter in kernel.c.
 */
#include "kern.h"
#include "mem.h"
#include "../include/fapi_abi.h"
#include "../include/fx.h"
#include "ifs.h"
#include "task.h"
#include "v86int.h"
#include "k2.h"

extern int sys_drive, current;
extern unsigned box_kb;                 /* RMSIZE= (kernel.c)            */
extern unsigned char lcm_psp[256];      /* Kontext je Task (kern_ctx)    */
extern struct ifs_file box_img[NBOX];
extern unsigned char box_sec[512];
extern char box_prog[13], ini_img[13], box_iname[NBOX][13];
extern char dl_sp[IFS_PATHLEN + 2], lm_p[32];           /* Kontext       */
extern char ld_a[FAPI_ARGLEN], ld_keep[FAPI_ARGLEN];
extern unsigned char park_owner[NBOX];
extern unsigned char ems_nf[];
extern unsigned box_rm[NBOX], ini_kb;   /* RMSIZE= je Box (kernel.c)    */

void __far kf_tss_init(int t, unsigned long cr3);       /* kernel.c */
void __far kf_task_end(int t);
int __far dem_box_mem(void);            /* dem.c */
void __far kf_kseg_free(unsigned sel);
pg_t __far kf_mem_get(unsigned n);       /* kernel.c: mit Auslagern      */
unsigned long __far kf_mem_avail_kb(void);              /* k2thunk.c */
#define tss_init(t, c)  kf_tss_init((t), (c))
#define task_end(t)     kf_task_end(t)
#define mem_avail_kb()  kf_mem_avail_kb()

#define UNITS(n)        PAGES(n)        /* wie kernel.c */

static void scopy(char *d, const char *s, unsigned max)
{
    while (--max && *s)
        *d++ = *s++;
    *d = 0;
}

static void fscopy(char __far *d, const char __far *s, unsigned max)
{
    while (--max && *s)
        *d++ = *s++;
    *d = 0;
}

static int scmp_k(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a - *b;
}

static char up(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

/* DOS-Programm (.COM) in einer DOS-Box (V86, Phase 3 Stufe 1): eigenes
   erstes MB, PSP bei 1000:0000, Programm ab 1000:0100, Stack am Ende des
   64-KB-Segments mit 0 obenauf (RET -> INT 20h im PSP). */
#define BOX_SEG 0x1000
#define psp lcm_psp
static int load_com_(int t, struct ifs_file *fp);
static int load_com(int t, int drive, const char *path)
{
    struct ifs_file f;
    int err;
    if (ifs_open(drive, path, &f))
        return EXEC_ERR_NOTFOUND;
    err = load_com_(t, &f);
    ifs_close(&f);
    return err;
}

#define f (*fp)
static int load_com_(int t, struct ifs_file *fp)
{
    struct tss386 __far *ts;
    unsigned long cr3;
    pg_t tu;
    unsigned tn, i;
    const char __far *a;

    if (f.size == 0 || f.size > 0xFF00UL - 0x100)
        return EXEC_ERR_FORMAT;
    cr3 = v86_create(t, BOX_KB);
    if (!cr3)
        return EXEC_ERR_NOMEM;
    tn = UNITS(f.size);
    tu = kf_mem_get(tn);                /* lagert bei Bedarf aus          */
    if (!tu) {
        v86_destroy(t);
        return EXEC_ERR_NOMEM;
    }
    scratch_map(PG_LIN(tu), tn * MEM_PAGE - 1);
    if (ifs_read(&f, 0, SCRATCH, 0, (unsigned)f.size) != (int)f.size) {
        mem_free(tu, tn);
        v86_destroy(t);
        return EXEC_ERR_NOTFOUND;
    }
    v86_copy(t, ((unsigned long)BOX_SEG << 4) + 0x100, SCRATCH, 0, (unsigned)f.size);
    mem_free(tu, tn);

    for (i = 0; i < 256; i++)
        psp[i] = 0;
    psp[0] = 0xCD;                              /* INT 20h               */
    psp[1] = 0x20;
    psp[2] = (unsigned char)((BOX_KB * 64) & 0xFF);     /* Speicherende  */
    psp[3] = (unsigned char)((BOX_KB * 64) >> 8);
    a = TARGS(t);
    i = 0;
    if (*a)
        psp[0x81 + i++] = ' ';                  /* wie DOS: Leerzeichen vorn */
    for (; *a && i < 126; i++)
        psp[0x81 + i] = *a++;
    psp[0x80] = (unsigned char)i;
    psp[0x81 + i] = 13;
    v86_copy(t, (unsigned long)BOX_SEG << 4, KDATA, (unsigned)psp, 256);

    task[t].v86 = 1;
    task[t].lfn = 0;
    task[t].img_unit = task[t].code_unit = 0;
    ts = TSS(t);
    tss_init(t, cr3);
    ts->cs = ts->ss = ts->ds = ts->es = BOX_SEG;
    ts->eip = 0x100;
    ts->esp = 0xFFFE;
    ts->eflags = 0x00020202UL;          /* VM, IF (echt; das IF der Box  */
    return 0;                           /* fuehrt v86.c), IOPL 0         */
}
#undef psp
#undef f

static int ini_key(const char __far *l, const char *k)
{
    while (*k && up(*l) == *k)
        l++, k++;
    if (*k)
        return 0;
    while (*l == ' ' || *l == '\t')
        l++;
    return *l == '=';
}

static const char __far *ini_val(const char __far *l)
{
    while (*l && *l != '=')
        l++;
    if (*l)
        l++;
    while (*l == ' ' || *l == '\t')
        l++;
    return l;
}

/* Einstellungen eines einzelnen Starts (6.8): Variable BOXINI= des Aufrufers,
   dieselben Schluessel wie in der DOSBOX.INI, durch Leerzeichen getrennt
   ("XMS_MEMORY_LIMIT=1024 SHARE=OFF"). So reichen CONHOST und CMD eine PIF-
   Datei weiter; gilt vor [*] und [NAME.EXT]. Nach d (bis max - 1 Zeichen,
   Zeilen mit LF), t < 0: Systemumgebung gibt es dafuer nicht -> Laenge */
#define ENVINI_MAX 400
unsigned __far box_envini(int t, char __far *d, unsigned max)
{
    const char __far *e;
    unsigned n = 0;
    if (t >= 0 && !boot_f5) {
        e = (const char __far *)MK_FP(TD_SEL(PR(t)), TD_ENV);
        while (*e && !ini_key(e, "BOXINI"))
            while (*e++)
                ;
        if (*e)
            for (e = ini_val(e); *e && n < max - 1; e++)
                d[n++] = *e == ' ' ? '\n' : *e;
    }
    d[n] = 0;
    return n;
}

static unsigned ini_num(const char __far *w)
{
    unsigned n = 0;
    for (; *w >= '0' && *w <= '9' && n < 6000; w++)
        n = n * 10 + (*w - '0');
    return n;
}

static int ini_noframe(void)
{
    struct ifs_file f;
    unsigned sel, n, i, k;
    int sec = 0, res = 0, own = 0, v;
    char __far *b;
    const char __far *l;
    const char __far *w;

    int iown = 0, kown = 0;
    unsigned fe;                        /* Ende der Datei, dann BOXINI=  */
    ini_img[0] = 0;
    ini_kb = box_kb;
    if (boot_f5 || !(sel = kseg_alloc(4096 + ENVINI_MAX)))
        return 0;
    b = MK_FP(sel, 0);
    n = 0;
    if (!ifs_open(sys_drive, "\\DOS\\MDOS\\DOSBOX.INI", &f)) {
        n = f.size > 4095 ? 4095 : (unsigned)f.size;
        if (ifs_read(&f, 0, sel, 0, n) != (int)n)
            n = 0;
    }
    b[n++] = '\n';
    fe = n;
    n += box_envini(current, b + n, ENVINI_MAX);
    for (i = 0; i < n; ) {
        l = b + i;
        if (i >= fe)
            sec = 2;                    /* wie der eigene Abschnitt      */
        while (i < n && b[i] != '\r' && b[i] != '\n')
            i++;
        b[i] = 0;                       /* Zeile abschliessen          */
        while (i < n && (b[i] == 0 || b[i] == '\r' || b[i] == '\n'))
            i++;
        while (*l == ' ' || *l == '\t')
            l++;
        if (*l == '[') {
            l++;
            if (l[0] == '*' && l[1] == ']')
                sec = 1;
            else {
                for (k = 0; box_prog[k] && up(l[k]) == box_prog[k]; k++)
                    ;
                sec = box_prog[0] && !box_prog[k] && l[k] == ']' ? 2 : 0;
            }
            continue;
        }
        if (!sec)
            continue;
        if (ini_key(l, "DOS_IMAGE") ||      /* anderes DOS (MKDOSIMG)    */
            ini_key(l, "DOS_KERNEL")) {     /* bzw. eigener Kern (.SYS)  */
            if (sec == 2 || !iown) {
                w = ini_val(l);
                for (k = 0; k < 12 && w[k] > ' ' && w[k] != ';'; k++)
                    ini_img[k] = (char)up(w[k]);
                ini_img[k] = 0;
                iown = sec == 2;
            }
            continue;
        }
        if (ini_key(l, "RMSIZE")) {         /* konventioneller Speicher  */
            k = ini_num(ini_val(l));        /* (nie mehr als CONFIG.SYS) */
            if (k >= 256 && k <= box_kb && (sec == 2 || !kown)) {
                ini_kb = k;
                kown = sec == 2;
            }
            continue;
        }
        if (ini_key(l, "EMS_MEMORY_LIMIT")) {
            w = ini_val(l);
            v = w[0] == '0' && (w[1] < '0' || w[1] > '9');
        } else if (ini_key(l, "EMS_FRAME_LOCATION")) {
            w = ini_val(l);
            v = up(w[0]) == 'N';
        } else
            continue;
        if (sec == 2) {
            res = v;
            own = 1;
        } else if (!own)
            res = v;
    }
    kf_kseg_free(sel);
    return res;
}

static int img_start(int t);
int __far load_img(int t, int drive, const char *path)
{
    int err;
    if (ifs_open(drive, path, &box_img[t]))
        return EXEC_ERR_NOTFOUND;
    if ((err = img_start(t)) != 0)
        ifs_close(&box_img[t]);
    return err;
}

static int img_start(int t)
{
    struct tss386 __far *ts;
    unsigned long cr3;
    int i;

    if (box_img[t].size < 40UL * 512)
        return EXEC_ERR_FORMAT;
    if (ifs_read(&box_img[t], 0, KDATA, (unsigned)box_sec, 512) != 512)
        return EXEC_ERR_NOTFOUND;
    if (box_sec[510] != 0x55 || box_sec[511] != 0xAA)
        return EXEC_ERR_FORMAT;
    for (i = 0; i < NBOX; i++)          /* Speicher knapp: geparkte Boxen */
        if (park_owner[i] && (mem_avail_kb() < box_kb * 4UL ||  /* zuerst */
                              vm_room() < (box_kb >> 2) + 64)) {
            park_owner[i] = 0;
            task_end(i);
        }
    ems_nf[t] = (unsigned char)ini_noframe();   /* vor v86_create (EFR) */
    cr3 = dem_box_mem() ? v86_create(t, box_rm[t] = ini_kb) : 0;
    if (!cr3)
        return EXEC_ERR_NOMEM;
    box_prog[0] = 0;
    v86_copy(t, 0x7C00, KDATA, (unsigned)box_sec, 512);
    v86_disk(t, *(unsigned *)(box_sec + 0x18), *(unsigned *)(box_sec + 0x1A),
             (unsigned)(box_img[t].size >> 9));
    task[t].v86 = 1;
    task[t].lfn = 0;
    task[t].img_unit = task[t].code_unit = 0;
    ts = TSS(t);
    tss_init(t, cr3);                   /* CS=DS=ES=SS=0, DL=0           */
    ts->esp0 -= 16;                     /* DPMI: Platz fuer den V86-Rahmen */
    ts->eip = 0x7C00;
    ts->esp = 0x7C00;
    ts->eflags = 0x00020202UL;
    return 0;
}

/* Eigener Box-Kern ATDOSCM.SYS (docs/DOSKERN.md Stufe 2): ohne Abbild und
   Bootsektor direkt nach 0070:0000 der Box, Start dort mit CS = DS = ES =
   SS = 0070h. Er startet BOXSHELL wie ein DOS seine SHELL=. */
#define CM_SEG  0x70                    /* wie IO.SYS (MS-DOS-MEM rechnet ab 0070h) */
static int load_cm(int t, int drive, const char *path)
{
    struct tss386 __far *ts;
    unsigned long cr3, o;
    unsigned k;
    int i;

    if (ifs_open(drive, path, &box_img[t]))
        return EXEC_ERR_NOTFOUND;
    if (box_img[t].size < 512 || box_img[t].size > 0xFE00UL)
        return EXEC_ERR_FORMAT;
    for (i = 0; i < NBOX; i++)          /* Speicher knapp: geparkte Boxen */
        if (park_owner[i] && (mem_avail_kb() < box_kb * 4UL ||  /* zuerst */
                              vm_room() < (box_kb >> 2) + 64)) {
            park_owner[i] = 0;
            task_end(i);
        }
    ems_nf[t] = (unsigned char)ini_noframe();   /* vor v86_create (EFR) */
    cr3 = dem_box_mem() ? v86_create(t, box_rm[t] = ini_kb) : 0;
    if (!cr3)
        return EXEC_ERR_NOMEM;
    box_prog[0] = 0;
    for (o = 0; o < box_img[t].size; o += k) {
        k = box_img[t].size - o > 512 ? 512 : (unsigned)(box_img[t].size - o);
        if (ifs_read(&box_img[t], o, KDATA, (unsigned)box_sec, k) != (int)k) {
            v86_destroy(t);
            return EXEC_ERR_NOTFOUND;
        }
        v86_copy(t, ((unsigned long)CM_SEG << 4) + o, KDATA, (unsigned)box_sec, k);
    }
    v86_disk(t, 9, 2, 0);               /* kein Startabbild: INT 13h leer */
    task[t].v86 = 1;
    task[t].lfn = 0;
    task[t].img_unit = task[t].code_unit = 0;
    ts = TSS(t);
    tss_init(t, cr3);
    ts->esp0 -= 16;                     /* DPMI: Platz fuer den V86-Rahmen */
    ts->cs = ts->ds = ts->es = ts->ss = CM_SEG;
    ts->eip = 0;
    ts->esp = 0xFFFE;
    ts->eflags = 0x00020202UL;
    return 0;
}

/* DOS-Programm in der FreeDOS-Box: Befehlszeile der Box = Programm
   (8.3-Pfad) + Argumente, BOXSHELL startet COMMAND.COM /C damit. Fehlt
   das Abbild, laeuft ein .COM in der nackten Box (ohne DOS) wie bisher. */
#define sp dl_sp
void __far dos_line(int drive, const char *path, const char __far *ua, char __far *a)
{
    unsigned i, k = 0;

    sp[0] = (char)('A' + drive);
    sp[1] = ':';
    if (ifs_namepath(drive, path, sp + 2, 1))
        scopy(sp + 2, path, IFS_PATHLEN);
    for (i = 0; sp[i] && k < FAPI_ARGLEN - 2; i++)
        a[k++] = sp[i];
    if (ua[0])
        a[k++] = ' ';
    for (i = 0; ua[i] && k < FAPI_ARGLEN - 1; i++)
        a[k++] = ua[i];
    a[k] = 0;
}
#undef sp

/* DOS der Box nach DOSBOX.INI (DOS_KERNEL=/DOS_IMAGE= unter [*] oder
   [NAME.EXT], box_prog), sonst BOX_DOS - beides in \DOS\MDOS des
   Startlaufwerks. Fehlt das gewaehlte, nimmt sie FREEDOS.IMG. Vorgabe
   seit DOSKERN Stufe 5 der eigene Kern (Entscheidung des Nutzers). */
#define BOX_DOS "ATDOSCM.SYS"
int __far load_mdos(int t)
{
    char keep[13];
    int err;
    scopy(keep, box_prog, sizeof(keep));
    scopy(task[t].name, keep, sizeof(task[t].name));    /* nicht FREEDOS.IMG */
    ini_noframe();                      /* -> ini_img                    */
    scopy(box_prog, keep, sizeof(box_prog));
    scopy(lm_p, "\\DOS\\MDOS\\", sizeof(lm_p));
    scopy(lm_p + 10, ini_img[0] ? ini_img : BOX_DOS, sizeof(lm_p) - 10);
    {
        unsigned n;
        for (n = 0; lm_p[n]; n++)
            ;
        if (n > 4 && lm_p[n - 3] == 'S' && lm_p[n - 2] == 'Y' && lm_p[n - 1] == 'S')
            err = load_cm(t, sys_drive, lm_p);      /* eigener Kern      */
        else
            err = load_img(t, sys_drive, lm_p);
    }
    if (err && scmp_k(lm_p + 10, "FREEDOS.IMG")) {
        scopy(box_prog, keep, sizeof(box_prog));
        scopy(lm_p + 10, "FREEDOS.IMG", sizeof(lm_p) - 10);
        err = load_img(t, sys_drive, lm_p);
    }
    if (!err)
        scopy(box_iname[t], lm_p + 10, sizeof(box_iname[t]));
    return err;
}

#define a ld_a
#define keep ld_keep
int __far load_dos(int t, int drive, const char *path)
{
    unsigned i;
    int err;

    dos_line(drive, path, TARGS(t), a);
    for (i = 0; path[i]; i++)               /* Name fuer DOSBOX.INI      */
        ;
    while (i && path[i - 1] != '\\' && path[i - 1] != ':')
        i--;
    scopy(box_prog, path + i, sizeof(box_prog));
    fscopy(keep, TARGS(t), FAPI_ARGLEN);
    fscopy(TARGS(t), a, FAPI_ARGLEN);
    err = load_mdos(t);
    for (i = 0; path[i]; i++)
        ;
    if (err == EXEC_ERR_NOTFOUND && path[i - 1] == 'M') {
        fscopy(TARGS(t), keep, FAPI_ARGLEN);    /* .COM ohne Abbild     */
        return load_com(t, drive, path);
    }
    return err;
}
#undef a
#undef keep

/* passt das Abbild der geparkten Box y zu DOS_IMAGE= fuer name? */
int __far box_same(int y, const char *name)
{
    unsigned i;
    for (i = 0; name[i]; i++)               /* Name aus dem Pfad         */
        ;
    while (i && name[i - 1] != '\\' && name[i - 1] != ':')
        i--;
    scopy(box_prog, name + i, sizeof(box_prog));
    i = (unsigned)ini_noframe();        /* EMS-Rahmen steht beim Anlegen */
    box_prog[0] = 0;                    /* fest: anderer Wunsch -> neue  */
    return i == ems_nf[y] && box_rm[y] == ini_kb && /* Box (sonst erbte ein Programm */
           !scmp_k(ini_img[0] ? ini_img : BOX_DOS, box_iname[y]);  /* die Box ohne Rahmen) */
}

/* Codepage fuer die Box: nur Paare, die die COUNTRY.SYS von FreeDOS kennt
   (850 und 858 hat jedes Land), sonst 850 */
unsigned __far box_cp(unsigned c, unsigned cp)
{
    int ok;
    switch (cp) {
    case 850: case 858: ok = 1; break;
    case 437: ok = !(c == 2 || c == 36 || c == 38 || c == 40 || c == 42 || c == 45 ||
                     c == 47 || c == 48 || c == 90 || (c >= 351 && c <= 999 &&
                     c != 352 && c != 353 && c != 356 && c != 358));
              break;
    case 852: ok = c == 7 || c == 36 || c == 38 || c == 40 || c == 42 || c == 48 ||
                   c == 355 || (c >= 381 && c <= 387 && c != 384) || c == 420 || c == 421;
              break;
    case 865: ok = c == 45 || c == 46 || c == 47 || c == 354 || c == 358; break;
    case 737: ok = c == 30; break;
    case 857: ok = c == 90; break;
    case 860: ok = c == 351; break;
    case 863: ok = c == 2; break;
    case 866: ok = c == 7 || c == 359 || c == 380; break;
    default:  ok = 0;
    }
    return ok ? cp : 850;
}

#define AL  (*(unsigned char *)&f->eax)
#define AH  (*((unsigned char *)&f->eax + 1))
#define AX  (*(unsigned short *)&f->eax)
#define BX  (*(unsigned short *)&f->ebx)
#define CL  (*(unsigned char *)&f->ecx)
#define CX  (*(unsigned short *)&f->ecx)
#define DX  (*(unsigned short *)&f->edx)
#define DI  (*(unsigned short *)&f->edi)

/* INT 1Ah B1xxh, PCI-BIOS 2.1 lesend: PCI-Video-BIOSe suchen fuer VBE
   ihre eigene Karte (Cirrus GD54xx: ohne das scheitert 4F01h in der
   Box). Ueber die Busdienste des Kernels (bus.c); Schreiben wird nur
   bestaetigt, eine Box verstellt nichts am Bus. */
int __far pci_svc(struct v86_frame *f)          /* -> CF */
{
    unsigned loc, n, i;
    unsigned long v;
    switch (AL) {
    case 0x01:                                  /* da?                   */
        /* die Host-Bruecke steht nicht immer auf Platz 0 (SiS 85C496:
           Platz 5) - dann entscheidet die Klasse 06h (Bruecken) */
        if (pci_read(0, 0) == 0xFFFFFFFFUL && pci_findclass(0x06FF, 0) == 0xFFFF) {
            AH = 0x81;
            return 1;
        }
        AX = 0x0001;                            /* Mechanismus 1         */
        BX = 0x0210;
        CL = 0;
        f->edx = 0x20494350UL;                  /* "PCI "                */
        break;
    case 0x02:                                  /* Geraet CX, Hersteller DX */
        loc = pci_find(DX, CX, (unsigned)f->esi);
        if (loc == 0xFFFF) {
            AH = 0x86;
            return 1;
        }
        BX = loc;
        AH = 0;
        break;
    case 0x03:                                  /* Klasse ECX            */
        for (i = 0, n = (unsigned)f->esi; ; i++) {
            loc = pci_findclass((unsigned)(f->ecx >> 8), i);
            if (loc == 0xFFFF) {
                AH = 0x86;
                return 1;
            }
            if ((unsigned char)(pci_read(loc, 8) >> 8) == CL && !n--)
                break;
        }
        BX = loc;
        AH = 0;
        break;
    case 0x08: case 0x09: case 0x0A:            /* lesen Byte/Wort/Dword */
        v = pci_read(BX, DI & 0xFC) >> ((DI & 3) * 8);
        if (AL == 0x08)
            CL = (unsigned char)v;
        else if (AL == 0x09)
            CX = (unsigned)v;
        else
            f->ecx = v;
        AH = 0;
        break;
    case 0x0B: case 0x0C: case 0x0D:            /* schreiben: nur ja     */
        AH = 0;
        break;
    default:
        AH = 0x81;
        return 1;
    }
    return 0;
}

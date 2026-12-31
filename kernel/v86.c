/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 6.0 - DOS-Boxen (V86), Phase 3 Stufe 1 und 2
 *
 * Eine Box ist ein Task, dessen "Ring 3" der V86-Modus des 386 ist. Sie
 * hat ein eigenes Seitenverzeichnis (CR3 im 386-TSS): linear 0-4 MB ist
 * ihr eigenes erstes MB, ab 80000000h liegt wie ueberall der Kernel-Alias
 * (paging.c). Seitentabelle der Box:
 *   0 .. kb/4-1     eigene Seiten (konventioneller Speicher)
 *   A0000-B7FFF     eine Ersatzseite (Grafik sieht man noch nicht)
 *   B8000-B9FFF     der Puffer ihrer Sitzung (Textbild 80x25, direkt!)
 *   BA000-BFFFF     die Ersatzseite
 *   C0000-EFFFF     ROM 1:1, nur lesen
 *   F0000-F0FFF     eigene Seite: "BIOS" der Box (Dienst-Stummel)
 *   F1000-FFFFF     ROM 1:1, nur lesen
 *   100000-10FFFF   wie 0-FFFF (A20 aus: Umlauf wie beim echten 8086)
 *
 * Bildschirm (Stufe 2): die Box laeuft im Vollbild ihrer Sitzung, ihr
 * B800 ist der Sitzungspuffer selbst - Schreiben kostet keinen Trap. Ob
 * sich etwas geaendert hat, sagt das Dirty-Bit der beiden Seiten
 * (v86_poll im Scheduler: loeschen, Sitzung neu zeichnen lassen; die CPU
 * setzt es nach dem naechsten CR3-Laden wieder). Endet die Box in der
 * Sitzung ihres Aufrufers, bleibt ihr Text stehen (v86_replay, wie NT).
 *
 * Monitor: Die Box laeuft mit IOPL 0. CLI, STI, PUSHF, POPF, INT n, IRET,
 * HLT und jeder Portzugriff (kein I/O-Bitmap) loesen #GP aus; v86_exc
 * fuehrt sie nach (virtuelles IF in vfl). INT n springt wie im Real Mode
 * ueber die Vektortabelle der Box. Anfangs zeigt jeder Vektor n auf
 * F000:n*4, dort steht "ARPL n; IRET": ARPL gibt es im V86-Modus nicht
 * (#UD), der Monitor fuehrt Dienst n aus (wie die BIOS-Haken bei
 * Windows 386). Zeigt ein Vektor noch dorthin, wird der Dienst bei INT n
 * gleich ausgefuehrt, ohne Umweg ueber den Stack der Box. INT 8 hat einen
 * eigenen Stummel bei F000:0400 ("ARPL 8; INT 1Ch; IRET").
 *
 * Virtuelle Interrupts (Stufe 2): Takt 18,2 Hz aus dem 100-Hz-Takt des
 * Kernels (vt_acc), Tastatur aus den Scancodes von kbd_irq (v86_key).
 * Zugestellt wird beim Ruecksprung in die Box (v86_inject: am Ende des
 * Monitors und aus irq0), nur bei virtuellem IF, nicht maskiert (vimr)
 * und nicht schon in Bearbeitung (visr, geloescht durch EOI an Port 20h
 * oder den Standard-Stummel). Solange INT 8 und 1Ch nicht umgebogen sind,
 * zaehlt der Kernel nur den Takt im BIOS-Datenbereich weiter; INT 9 wird
 * nur zugestellt, wenn das Programm ihn umgebogen hat (sonst liest es
 * Tasten ueber INT 16h).
 *
 * Laeuft im dritten Codesegment (KTEXT3), im Kontext des Box-Tasks: dann
 * ist das CR3 der Box geladen und ihr Speicher linear 0-10FFEFh ueber das
 * rohe Fenster VWIN erreichbar.
 */
#include "k2.h"
extern unsigned short fpu_ok;           /* start.asm: 0 = kein 387       */

#define PTE_P   1
#define PTE_W   2
#define PTE_U   4
#define PTE_D   0x40            /* Dirty: die CPU hat hineingeschrieben  */
#define PTE_BOX (PTE_P | PTE_W | PTE_U)
#define PTE_ROM (PTE_P | PTE_U)

#define FL_TF   0x0100
#define FL_IF   0x0200
#define FL_V    0x7200          /* IF, IOPL, NT: gehoeren der Box (vfl)  */
#define FL_SET  0x0DD5          /* CF PF AF ZF SF TF DF OF: echt         */

#define VBIOS   0xF000          /* Segment der Dienst-Stummel            */
#define INT8_STUB 0x0400        /* ARPL 8; INT 1Ch; IRET                 */
#define DPT_OFF 0x0800          /* Diskettenparametertabelle             */
#define XMS_STUB 0x0500         /* XMS-Einsprung: ARPL E1h; RETF          */
#define EMS_RET  0x0560         /* EMS 56h zurueck: ARPL E6h; RETF        */
#define XMS_TAB 0x0900          /* Handle-Tabelle wie HIMEM (INT 2Fh 4309h) */
#define CFG_OFF 0x0890          /* Konfigurationstabelle INT 15h C0h     */
#define HDPT_OFF 0x08C0         /* Festplattenparameter INT 41h/46h (32)  */
extern unsigned char bios_fdpt[32];
#define PTE_OWN 0x200           /* eigene Seite (EMB/UMB): bei Ende frei  */
#define BDA     0x0040
#define VSEG    0xB800
#define ROWS    25
#define COLS    80

#include "v86int.h"
#include "../include/fapi_abi.h"
#include "../include/vdd.h"

/* Je Falle gebraucht - direkt statt ueber Fern-Thunks (gleiches DS):
   auf dem 486 trappt jedes CLI/STI einer Box, tausende Male je Sekunde */
extern volatile unsigned long ticks;    /* start.asm                     */
extern int fg;                          /* vio.c: Vordergrund-Sitzung    */
extern int kfg;                         /* vio.c: Sitzung mit den Tasten     */
extern int current;                     /* kernel.c: laufender Task      */
static unsigned long k3_ticks(void)
{
    unsigned f = irq_off();
    unsigned long v = ticks;
    irq_restore(f);
    return v;
}
#undef get_ticks
#define get_ticks()     k3_ticks()

pg_t pd_box[NBOX], pt_box[NBOX];   /* auch swap.c */
static unsigned char wtr_n[NBOX];     /* Messung Windows: Zeilen je Box */
static unsigned short vfl[NBOX];       /* IF/IOPL/NT der Box            */
signed char box_ses[NBOX] = { -1, -1, -1, -1, -1, -1, -1, -1 };
static unsigned long vt_last[NBOX];    /* Kerneltakt der letzten Abrechnung */
static unsigned vt_acc[NBOX];          /* Tausendstel eines BIOS-Takts  */
static unsigned vt_pend[NBOX];         /* fehlende BIOS-Takte           */
static unsigned char visr[NBOX], vimr[NBOX];  /* virtueller PIC: Bit 0 Takt, 1 Tastatur */
static unsigned char kq[NBOX][16], kq_h[NBOX], kq_t[NBOX];   /* Scancodes */
static unsigned char vcur[NBOX];       /* zuletzt an Port 60h           */
/* Tastaturcontroller der Box (Antworten auf Befehle an 60h/64h, wie sie
   Allegro/Boom und andere Programme abfragen: LEDs EDh -> FAh) */
static unsigned char kbr[NBOX][4];     /* [0] Anzahl, [1..3] Antworten   */
static unsigned char kbc[NBOX];        /* 64h-Befehl wartet auf Daten 60h */
static unsigned char vhide[NBOX];      /* Cursor aus (INT 10h 01h)      */
static unsigned char crt_idx[NBOX], pit_ff[NBOX], tgl[NBOX];
static unsigned char cmos_idx[NBOX];
static unsigned shf_last[NBOX];         /* zuletzt nach 0417h gelegt    */
static unsigned char vimr2[NBOX];       /* Maske des zweiten PIC (A1h)   */
static unsigned char picw[NBOX][2];     /* noch erwartete ICW2-4 je PIC  */
static unsigned char pic_isr[NBOX][2];  /* OCW3: Lesen liefert ISR statt IRR */
static unsigned alrm[NBOX];            /* INT 1Ah 06h: Weckzeit (DOS-Zeit) */
static unsigned char alrm_on[NBOX];     /* 1 gesetzt, 2 erst nach Mitternacht */
static unsigned alrm_tk[NBOX];          /* zuletzt geprueft (Kerneltakt)  */
static unsigned cmos_sel;               /* von Boxen geschriebene CMOS-Bytes, je
                                           Box CMOS_N Byte: 128 Werte, 16 Byte
                                           Maske. Eigenes Segment, erst beim
                                           ersten Schreiben (23.12.2026, vorher
                                           1.152 Byte in DGROUP)            */
#define CMOS_N      144
#define CMOS_P(t)   ((unsigned char __far *)MK_FP(cmos_sel, (t) * CMOS_N))
unsigned char noblink[NBOX];            /* INT 10h 1003h: Hintergrund hell (vio.c redraw) */
static unsigned pit_c[NBOX];          /* Zaehler ohne Messung (pit_in) */
/* virtueller PIT: Kanal 0 mit der Rate des Programms, Zaehler nach
   echter Zeit (in PIT-Schritten, 1,193 MHz) */
static unsigned pit_rl[NBOX];          /* Teiler Kanal 0, 0 = 65536     */
static unsigned pit_cnt[NBOX];         /* laufender Zaehler Kanal 0     */
static unsigned pit_lat[NBOX];         /* gelatchter Wert               */
static unsigned char pit_acc_m[NBOX];  /* Zugriff 1 lo, 2 hi, 3 lo/hi   */
static unsigned char pit_latd[NBOX];   /* Latch gueltig                 */
static unsigned char pit_wlo[NBOX];    /* lo/hi: lo schon geschrieben   */
static unsigned long pit_acc[NBOX];
static unsigned char k8[NBOX];         /* Box will den Achteltakt (kpit_check) */
static unsigned pit_n0[NBOX];          /* irq0_n bei der letzten Messung */
static unsigned pit_lastc;              /* zuletzt gelesener echter Zaehler */    /* Schritte bis zum naechsten INT 8 */
static unsigned long pit_t0[NBOX];     /* Takt der letzten Messung      */
static unsigned pit_c0[NBOX];          /* Schritte seit dem Kerneltakt dabei */
unsigned kpit_div, kpit_acc;            /* start.asm irq0: PIT-Teiler (0 = 11932) */
static unsigned char spk[NBOX];        /* Lautsprecher-Bits 61h (0-1)   */
static unsigned img_spt[NBOX], img_heads[NBOX], img_secs[NBOX];  /* Startabbild */
/* Hilfen der Nachbildung, je Programm abschaltbar (DOSBOX.INI, INT E0h
   18h): gesetztes Bit = aus; 0 = alle an (Vorgabe) */
#define HK_POPF   1                     /* POPF_PATCH:  POPF -> HLT      */
#define HK_IDLE   2                     /* SB_IRQ_IDLE: ruhende Leitung  */
#define HK_WDOG   4                     /* IF_WATCHDOG: IF nach 3 Takten */
static unsigned char box_hk[NBOX];
static unsigned xms_lim[NBOX];         /* XMS-Grenze in Seiten + 1 (0 = Vorgabe) */
static unsigned dp_lim[NBOX];          /* DPMI-Grenze in MB + 1 (0 = nicht
                                           gesetzt, FFFFh = keine Grenze) */
static unsigned char idle_n[NBOX];     /* Abfragen im laufenden Kerneltakt */
static unsigned char idle_sens[NBOX];  /* IDLE_SENSITIVITY + 1, 0 = Vorgabe */
static unsigned char idle_ms[NBOX];    /* Maus der letzten Abfrage (Summe) */
static unsigned char idle_tk[NBOX];    /* Takt, zu dem idle_n zaehlt      */

unsigned long v86_pg[NBOX];             /* Seiten je Box (MEM, DosProc)  */
/* reicht der Speicher nicht (auch nicht nach dem Cache), lagert box_page
   (swap.c) selten benutzte Seiten der Programme und Boxen aus */
static pg_t vp_alloc(int t)
{
    pg_t p = box_page(1);
    if (p)
        v86_pg[t]++;
    return p;
}
static pg_t vp_alloc_hi(int t)          /* Box-Speicher: auch ueber 2 GB */
{
    pg_t p = box_page(0);
    if (p)
        v86_pg[t]++;
    return p;
}
static void vp_free(int t, pg_t p)
{
    mem_free(p, 1);
    v86_pg[t]--;
}
extern unsigned sw_sel;                 /* swap.c: 0 = keine Datei        */
unsigned long lazy_pg;                  /* zugesagte Seiten (640 KB, XMS, EMS, DPMI) */
static void pte_drop(int t, unsigned long e)   /* Seite aus einem Eintrag frei,   */
{                                       /* auch ausgelagert/reserviert    */
    if (e & PTE_P)
        vp_free(t, e >> 12);
    else if (e & PTE_SWP)
        swap_slot_free(e);
    else if (e & PTE_LAZY)
        lazy_pg--;
}

static void xms_end(int t);
static void vga_freeze(int t);
/* Module (VSB.SYS u. a.): virtuelle IRQ-Leitungen, Takt, Hardware vorn */
static unsigned char virq[NBOX];       /* Leitungen 2-7 warten (Bit n)  */
static unsigned char vidle[NBOX];      /* Leitung ruht: kein Handler     */
static unsigned char vtk[NBOX];        /* Bit 0 Takt, 1 auch gleich      */
static unsigned vtl[NBOX];             /* Kerneltakt des letzten Takts   */
static unsigned char vfgr[NBOX];       /* Modul gab Hardware (vorn)     */
static void lwin(unsigned idx, unsigned long lin);
static void kpit_set(unsigned dv);
static void hlt_wait(int t);
static unsigned long key_t0[NBOX];     /* Takt der letzten zugestellten Taste */
static volatile unsigned char idle_sl[NBOX];   /* schlaeft in 1689h */
/* naechster Scancode darf jetzt kommen? Ein Loslassen-Code fruehestens
   3 Takte (30 ms) nach dem vorigen Code: Spiele fragen den Tastenzustand
   je Spieltakt ab (DOOM 35 Hz) - kamen Druecken und Loslassen zusammen,
   sah DOOM die Taste nie (Leertaste, Strg). Wie der PIC: IRQ 1 nicht,
   solange IRQ 0 bedient wird. */
static int key_ready(int t)
{
    if (kq_h[t] == kq_t[t] || (visr[t] & 3) || (vimr[t] & 2))
        return 0;
    if ((kq[t][kq_t[t]] & 0x80) && kq[t][kq_t[t]] != 0xE0 &&
        get_ticks() - key_t0[t] < 3)
        return 0;
    return 1;
}
static void rom_uncow(int t);
static unsigned char from_tick;
/* STI-Schatten: die CPU nimmt Interrupts erst nach dem Befehl hinter STI
   an. Digger biegt INT 9 um und merkt sich den alten Vektor erst nach
   "STI; POP DS" - eine beim STI sofort zugestellte Taste sprang ueber
   den leeren Zeiger ins Nichts (#UD bei 0000:000B, auf dem P2). Nach
   einem STI, das IF einschaltet, kommt der Interrupt daher erst mit der
   naechsten Falle oder dem naechsten Takt. */
static unsigned char sti_sh;
/* Wartet beim STI ein Interrupt, laeuft der naechste Befehl im
   Einzelschritt (TF); dessen #DB stellt ihn zu - genau ein Befehl
   spaeter wie bei der CPU. Ohne das wartete er bis zur naechsten
   Falle mit IF an: in Diggers Schleife "CLI; Zaehler lesen; STI"
   kamen die Takte unregelmaessig, der Ton klang verzerrt. */
static unsigned char sti_step[NBOX];
static unsigned char k9_def[NBOX];     /* INT 9 stand zuletzt auf dem Stummel */
static unsigned char pm9[NBOX];        /* INT 9 im PM eingehaengt (Ring geleert) */
static unsigned t8_last[NBOX];         /* irq0_n bei der letzten Zustellung */
extern volatile unsigned irq0_n;        /* start.asm: zaehlt jeden irq0  */
/* Hardware-Vektoren beim Programmstart (INT E0h 00h): bricht ein Spiel
   ab (Strg+C), ohne INT 8/9 zurueckzunehmen, zeigen sie in freigegebenen
   Speicher - die offen gehaltene Box stellt sie beim Parken wieder her */
static const unsigned char hwvec[] = { 0x08, 0x09, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x1C,
                                       0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77 };
                                        /* Kerneltakt des letzten INT 8 der Box */         /* Zustellung aus irq0 (Takt erlaubt) */
static int pm_hooked(int t, unsigned n);
static unsigned pm_hk[NBOX];           /* PM-Vektor 0-15 eingehaengt (Bit n) */
static void dp_hwint(struct v86_iret *r, int t);
static void pvi_in(struct v86_iret *r, int t);
static void vme_in(struct v86_iret *r, int t);
static unsigned char b2f[NBOX];         /* BOXSHELL hat INT 2Fh eingehaengt */
static unsigned long v2f0[NBOX];        /* INT 2Fh beim Programmstart    */
#define rd32v(s, o) (((unsigned long)rd16(s, (o) + 2) << 16) | rd16(s, o))
static unsigned char box_cm[NBOX];      /* eigener Kern ATDOSCM.SYS laeuft */
static unsigned char vme_on[NBOX];     /* VIF gilt (letzter Ruecksprung mit VME) */
static void vme_out(struct v86_iret *r, int t);
static void pvi_out(struct v86_iret *r, int t);
static int box_fg(int t);
static void blink_hw(int off);
static void spk_hw(int t, int on);
static void spk_ports(int t, int on);
static void vdd_bg(int t);
static void vdd_tk(int t);
static pg_t own_page(int t);
static unsigned char spk_open[NBOX];
static unsigned char joy_open[NBOX];   /* Gameport 201h direkt          */
static void vga_leave(int t);
static void vga_svmap(int t, int bg);
static void tlb(int t);
static unsigned long pte_get(int t, unsigned i);
static void pte_set(int t, unsigned i, unsigned long e);
static unsigned char umb_ok;
static void umb_scan(void);
static unsigned char vga_raw[NBOX];
static unsigned char vga_bgk[NBOX];            /* hinten auf Schatten (Art) */
static void dpmi_end(int t);
static unsigned char dp_inirq[NBOX], dp_on[NBOX];
static unsigned long dp_cli_t[NBOX];   /* Kerneltakt des letzten CLI im PM */
#define NPATCH 24
#define LDT_N     512
/* Grosse, selten gebrauchte Felder der Boxen: nicht in DGROUP, sondern in
   einer eigenen Seite, die k3_load (boxcode.c) mit der ersten Box genullt
   anlegt und k3_drop wieder abgibt - nur Boxen fassen sie an. Zugriff
   ist fern: Adressen nie in nahe Zeiger wandeln (Watcom warnt bei einer
   ausdruecklichen Umwandlung nicht) */
struct boxdat {
    char pf_buf[1024];                  /* Suche in dp_patch_popf        */
    unsigned long dp_patch[NBOX][NPATCH];   /* POPF -> HLT (linear)      */
    unsigned char vbe_buf[512];         /* vbe_box                       */
    unsigned long ivt_save[NBOX][sizeof(hwvec)];
    pg_t hma_pg[NBOX][16];
    unsigned char dp_lmap[NBOX][LDT_N / 8];
    pg_t dp_nest[NBOX];                 /* wartendes DPMI-Elternprogramm */
    unsigned short crt_pos[NBOX];       /* Cursor der Karte (CRTC 0Eh/0Fh) */
};
typedef char boxdat_chk[sizeof(struct boxdat) <= BOXDAT_SIZE ? 1 : -1];
/* Variable statt Konstante: die Adresse eines Feldes hinter einem
   konstanten Fernzeiger faltet Watcom zu einer nahen Zahl (W101) */
unsigned __far box_envini(int t, char __far *d, unsigned max);   /* boxld.c */
static struct boxdat __far *bd_p = (struct boxdat __far *)MK_FP(BOXDAT, 0);
#define pf_buf   (bd_p->pf_buf)
#define dp_patch (bd_p->dp_patch)
#define vbe_buf  (bd_p->vbe_buf)
#define ivt_save (bd_p->ivt_save)
#define hma_pg   (bd_p->hma_pg)
#define dp_lmap  (bd_p->dp_lmap)
#define dp_nest  (bd_p->dp_nest)
#define crt_pos  (bd_p->crt_pos)
#define NCLID 16                        /* untersuchte CLI-Stellen       */
static unsigned long cli_done[NCLID];
static unsigned char cli_nd;
static signed char cli_dt = -1;         /* fuer diese Box                */
static unsigned char dp_npatch[NBOX], dp_popf_if[NBOX];
static int dp_patched(int t, unsigned long lin);
static int dp_exstack(int t);
static void xms_table(int t);
static unsigned xms_snap[NBOX];        /* CMOS 30h/31h zuletzt: Seiten + 1 */
static int mon2f(struct v86_frame *f);
static unsigned emb_free_pg(int t);

/* PVI (CR4 Bit 1, ab Pentium): CLI/STI eines DPMI-Programms in Ring 3
   setzen nur EFLAGS.VIF statt zu trappen (DMX mischt mit CLI/STI, ~700
   Fallen je s). Das virtuelle IF steht dann in VIF: pvi_in holt es beim
   Eintritt in den Kernel nach vfl, pvi_out schreibt es zurueck und setzt
   VIP, wenn ein Interrupt wartet (das naechste STI trappt dann). CR4
   gilt fuer alle: pvi_sw (start.asm) schaltet es beim Taskwechsel nach
   pvi_t[t] um, FAPI-Programme behalten ihr #GP bei CLI. POPF aendert VIF
   nicht - wie ohne PVI das IF; den POPF-Patch findet nur ein CLI, das
   trappt: feuert der Wachhund, laeuft die Box 1 s ohne PVI (pvi_back). */
#define FL_VIF  0x80000UL
#define FL_VIP  0x100000UL
#define HK_PVI  8
#define HK_ADLIB 16                     /* ADLIB_COPY=ON (Bit = an!)     */
#define HK_HWT   32                     /* HW_TIMER=ON (Bit = an!)       */
#define HK_NOSHR 64                     /* SHARE=OFF: Box ohne SHARE     */
#define CR4_VME 1
#define CR4_PVI 2
unsigned char pvi_t[NTASK], pvi_cur;   /* je Task (start.asm pvi_sw liest jeden Platz!) */
static signed char pvi_ok = -1;         /* CPU kann PVI (CPUID 1: VME)   */
static unsigned long pvi_back[NBOX];   /* PVI erst wieder ab diesem Takt */
static unsigned long cpu_flid(void);    /* EFLAGS.ID kippbar -> != 0     */
#pragma aux cpu_flid = "pushfd" "pop eax" "mov ecx,eax" "xor eax,200000h" \
    "push eax" "popfd" "pushfd" "pop eax" "push ecx" "popfd" "xor eax,ecx" \
    "mov edx,eax" "shr edx,16" __value [__dx __ax] __modify [__ax __cx __dx];
static unsigned long cpu_feat(void);    /* CPUID 1: EDX                  */
#pragma aux cpu_feat = "mov eax,1" 0x0F 0xA2 "mov eax,edx" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __bx __cx __dx];
static void k2_cr4(unsigned on);
#pragma aux k2_cr4 = 0x0F 0x20 0xE1 "and cl,0FCh" "or cl,al" \
    0x0F 0x22 0xE1 __parm [__ax] __modify [__cx];
static unsigned dp_switch(struct v86_frame *f, int t);
static unsigned dp_back(struct v86_frame *f, int t);
unsigned __far redir_psp(int t);
static void ems_pick_frame(void);
static unsigned char ems_frame;         /* erste EMS-Rahmenseite, 0 = keiner */
unsigned char ems_nf[NBOX];            /* diese Box ohne Rahmen (DOSBOX.INI,
                                           setzt load_img in kernel.c)   */
#define EFR(t) (ems_nf[t] ? 0 : ems_frame)
static unsigned ems_lim[NBOX];         /* EMS: logische Seiten + 1, 0 = Vorgabe */


/* Thunks (erstes Codesegment) */
unsigned __far kf_box_fapi(unsigned fn, unsigned usel, unsigned a1, unsigned a2, unsigned a3);
int  __far kf_box_ctl(unsigned op, unsigned a);
int  __far kf_vio_fg(void);
int  __far kf_kbd_get(void);
int  __far kf_kbd_peek(void);
unsigned __far kf_kbd_shift(void);
void __far kf_kbd_flush(void);
unsigned __far kf_kbd_rate(unsigned v);
void __far kf_vio_tty(int s, unsigned sel, unsigned off, unsigned len);
void __far kf_vio_setmode(int s, int full, int owner);
void __far kf_vio_setcur(int s, int row, int col);
void __far kf_vio_dirty(int s);
unsigned long __far kf_vio_buf_lin(int s);
unsigned long __far kf_mem_avail_kb(void);
unsigned __far kf_vio_mou_open(int s, int t);
int __far kf_vio_mou_read(int s, unsigned char *e);
void __far kf_vio_mou_show(int s, int on);
unsigned __far kf_vio_mou_delta(int s, int *dx, int *dy);
int __far vio_mou_at(int s, unsigned *x, unsigned *y);
void __far kf_vio_mou_pos(int s, int row, int col);
void __far kf_vio_mou_close(int s, int t);
static unsigned cb_seg[NBOX], cb_ofs[NBOX];
static unsigned char cb_in[NBOX];      /* Rueckruf laeuft gerade        */
static unsigned char cb_ps2[NBOX];     /* Art PS/2-BIOS: 4 Worte auf dem Stapel */
static void cb_prog(int t);
static int pm_esbad(int t, unsigned es);
static void cb_v86(struct v86_frame *f, int t, int force);
static void cb_tick(struct v86_iret *r, int t);
static int cb_ret(struct v86_frame *f, int t);
static void cb_pmtick(struct v86_iret *r, int t);
static unsigned cb_pmcb(struct v86_frame *f, int t);
#define MOU_RET  0x0570         /* Maus-Rueckruf zurueck: ARPL E7h        */
#define MOU_TICK 0x0574         /* Maus-Rueckruf aus dem Takt: ARPL E8h; IRET */
#define MOU_PM   0x0578         /* Maus-Rueckruf aus dem PM: HLT; IRET(D)  */

static void k2_cr3(unsigned lo, unsigned hi);
#pragma aux k2_cr3 = "shl edx,16" "mov dx,ax" "mov cr3,edx" \
    __parm [__ax] [__dx] __modify [__dx];
static unsigned long k2_get_cr3(void);
#pragma aux k2_get_cr3 = "mov eax,cr3" "mov edx,eax" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __dx];

static unsigned long k2_cr2(void);
#pragma aux k2_cr2 = "mov eax,cr2" "mov edx,eax" "shr edx,16" \
    __value [__dx __ax] __modify [__ax __dx];

static void put32(unsigned sel, unsigned i, unsigned long v)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    p[0] = (unsigned)v;
    p[1] = (unsigned)(v >> 16);
}

static unsigned long get32(unsigned sel, unsigned i)
{
    unsigned __far *p = MK_FP(sel, i << 2);
    return p[0] | ((unsigned long)p[1] << 16);
}

/* ---- Box anlegen und abbauen (im Kontext des Aufrufers) ---------------- */

/* letzter Text einer Box (Zeichen + Farbe, 25 x 80 Worte) in einer eigenen
   Seite statt in DGROUP (4.000 Byte), nur von capture bis v86_replay belegt */
static pg_t cap_pg;
static unsigned char cap_rows, cap_len_r[ROWS];
static unsigned cap_len;                /* 0 = nichts gemerkt            */

static void cap_free(void)              /* Seite bleibt, solange es Boxen */
{                                       /* gibt: beim Ende einer Box darf */
    int t;                              /* niemand auslagern              */
    cap_len = 0;
    for (t = 0; t < NBOX; t++)
        if (pd_box[t])
            return;
    if (cap_pg)
        mem_free(cap_pg, 1);
    cap_pg = 0;
}

static unsigned cap_get(unsigned i)
{
    scratch2_map(PG_LIN(cap_pg), 4095);
    return *(unsigned short __far *)MK_FP(SCRATCH2, i * 2);
}

/* Text der Box (Zeilen bis zum Cursor) mit Farben fuer v86_replay merken
   (DOOMs Abschlussseite ENDOOM ist farbig) */
static void capture(int t)
{
    unsigned long e;
    unsigned r, c, last, crow, v;

    cap_free();
    if (!cap_pg && (cap_pg = mem_alloc(1)) == 0)
        return;                         /* kein Speicher: Text geht verloren */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    e = get32(SCRATCH2, 0xB8);
    scratch_map(get32(SCRATCH2, 0) & ~0xFFFUL, 4095);
    crow = *(unsigned char __far *)MK_FP(SCRATCH, 0x451);
    if (*(unsigned char __far *)MK_FP(SCRATCH, 0x450))
        crow++;                         /* Cursor mitten in der Zeile    */
    if (crow > ROWS)
        crow = ROWS;
    scratch_map(e & ~0xFFFUL, 4095);
    scratch2_map(PG_LIN(cap_pg), 4095);
    for (r = 0; r < crow; r++) {
        for (c = 0, last = 0; c < COLS; c++) {
            v = *(unsigned short __far *)MK_FP(SCRATCH, (r * COLS + c) * 2);
            *(unsigned short __far *)MK_FP(SCRATCH2, (r * COLS + c) * 2) = (unsigned short)v;
            if ((v & 0xFF) != ' ' || (v & 0x7000))  /* Zeichen oder Hintergrund */
                last = c + 1;
        }
        cap_len_r[r] = (unsigned char)last;
    }
    cap_rows = (unsigned char)crow;
    cap_len = crow ? 1 : 0;
    if (!cap_len)
        cap_free();
}

void __far v86_destroy(int t)
{
    unsigned i;
    unsigned long e;

    if (!pd_box[t])
        return;
    vdd_event(t, VDD_EV_DESTROY, 0);       /* Module (VCOM.SYS)             */
    do                                      /* samt wartenden Eltern         */
        dpmi_end(t);
    while (dp_on[t]);
    if (box_ses[t] >= 0 && box_fg(t))
        kf_kbd_flush();                 /* wie v86_park                  */
    if (spk[t] && box_fg(t))
        spk_hw(t, 0);
    spk_ports(t, 0);
    vfgr[t] = vtk[t] = virq[t] = 0;     /* Ton: VSB.SYS (Ereignis oben)  */
    spk[t] = 0;
    if (noblink[t] && box_ses[t] >= 0 && box_ses[t] == fg)
        blink_hw(0);
    noblink[t] = 0;
    if ((pit_rl[t] || k8[t]) && box_fg(t))
        kpit_set(0);
    k8[t] = 0;
    pit_rl[t] = 0;
    if (pt_box[t])
        vga_leave(t);                           /* A0-BF vor dem Freigeben */
    if (box_ses[t] >= 0 && pt_box[t])
        capture(t);
    box_ses[t] = -1;
    /* laeuft gerade das CR3 der Box (sie beendet sich selbst)? Dann auf
       das des Kernels - der Kernel lebt ganz im Alias. Auch im TSS: das
       Schliessen der Dateien danach (task_end) kann auf die Platte warten,
       und der Taskwechsel zurueck laedt CR3 von dort - das Verzeichnis ist
       dann frei und womoeglich schon anders belegt */
    TSS(t)->cr3 = paging_cr3();
    if (k2_get_cr3() == PG_LIN(pd_box[t]))
        k2_cr3((unsigned)paging_cr3(), (unsigned)(paging_cr3() >> 16));
    for (i = 1; i < 512; i++) {         /* eigene Seitentabellen (DPMI) */
        scratch2_map(PG_LIN(pd_box[t]), 4095);
        e = get32(SCRATCH2, i);
        if (e & PTE_OWN) {
            unsigned j;
            unsigned long ee;
            for (j = 0; j < 1024; j++) {
                scratch_map(e & ~0xFFFUL, 4095);
                ee = get32(SCRATCH, j);
                if (ee & PTE_OWN)
                    pte_drop(t, ee);
            }
            vp_free(t, e >> 12);
        }
    }
    if (pt_box[t]) {
        scratch_map(PG_LIN(pt_box[t]), 4095);
        for (i = 0; i < 0x400; i++) {           /* bis 4 MB, auch XMS     */
            e = get32(SCRATCH, i);
            if ((e & (PTE_P | PTE_SWP | PTE_LAZY)) && (i <= 0xA0 || i == 0xF0 || (e & PTE_OWN)))  /* nicht B8/B9! */
                pte_drop(t, e);
        }
        vp_free(t, pt_box[t]);
        pt_box[t] = 0;
    }
    vp_free(t, pd_box[t]);
    pd_box[t] = 0;
    xms_end(t);
}

/* nach dem Ende einer Box in der Sitzung ihres Aufrufers: ihren Text dort
   ausgeben (s < 0: verwerfen) */
int __far kf_vio_ansi(int s, unsigned on);
/* Farbe (VGA-Attribut) als ANSI-Folge: VGA zaehlt BGR, ANSI RGB */
static unsigned ansi_seq(char *b, unsigned a)
{
    static const char map[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };
    unsigned n = 0;
    b[n++] = 27; b[n++] = '['; b[n++] = '0';
    if (a & 0x08) { b[n++] = ';'; b[n++] = '1'; }
    if (a & 0x80) { b[n++] = ';'; b[n++] = '5'; }
    b[n++] = ';'; b[n++] = '3'; b[n++] = (char)('0' + map[a & 7]);
    b[n++] = ';'; b[n++] = '4'; b[n++] = (char)('0' + map[(a >> 4) & 7]);
    b[n++] = 'm';
    return n;
}

static struct { unsigned char v; unsigned cs, ip, ax; } trc[8];
static unsigned char trn;
static unsigned long trc_ivt[3];
static unsigned char trc_code[8];       /* Befehlsbytes bei CS:IP        */
static void replay_text(int s);
extern char box_fmsg[];                 /* kernel.c fault: Abbruch der Box */

static unsigned hx(char *b, unsigned n, unsigned v, unsigned d)
{
    while (d--)
        b[n++] = "0123456789ABCDEF"[(v >> (d * 4)) & 15];
    return n;
}

static void trace_out(int s)
{
    static char b[96];
    unsigned i, k, n;
    for (i = 0; i < 8; i++) {
        k = (trn + i) & 7;
        n = 0;
        b[n++] = i ? ' ' : '\n';
        n = hx(b, n, trc[k].v, 2);
        b[n++] = ' ';
        n = hx(b, n, trc[k].cs, 4);
        b[n++] = ':';
        n = hx(b, n, trc[k].ip, 4);
        b[n++] = '/';
        n = hx(b, n, trc[k].ax, 4);
        kf_vio_tty(s, KDATA, (unsigned)b, n);
    }
    n = 0;
    b[n++] = '\n';
    for (i = 0; i < 3; i++) {                   /* INT 08h, 09h, 1Ch     */
        b[n++] = ' ';
        n = hx(b, n, (unsigned)(trc_ivt[i] >> 16), 4);
        b[n++] = ':';
        n = hx(b, n, (unsigned)trc_ivt[i], 4);
    }
    b[n++] = ' ';                               /* Befehl bei CS:IP      */
    for (i = 0; i < 8; i++)
        n = hx(b, n, trc_code[i], 2);
    b[n++] = '\n';
    kf_vio_tty(s, KDATA, (unsigned)b, n);
}

void __far v86_replay(int s)
{
    unsigned n;
    replay_text(s);
    if (s >= 0 && box_fmsg[0]) {            /* warum die Box endete      */
        for (n = 0; box_fmsg[n]; n++)
            ;
        kf_vio_tty(s, KDATA, (unsigned)"\nDOS-Box abgebrochen: ", 23);
        kf_vio_tty(s, KDATA, (unsigned)box_fmsg, n);
        trace_out(s);
    }
    box_fmsg[0] = 0;
}

static void replay_text(int s)
{
    static char b[96];
    unsigned r, c, n, a, v, cur = 0x07, col = kf_vio_ansi(s, 2);
    unsigned char ch;
    if (s < 0 || !cap_len) {
        cap_free();
        return;
    }
    for (r = 0; r < cap_rows; r++) {
        for (c = 0, n = 0; c < cap_len_r[r]; c++) {
            v = cap_get(r * COLS + c);
            a = v >> 8;
            if (col && a != cur) {
                if (n)
                    kf_vio_tty(s, KDATA, (unsigned)b, n);
                n = ansi_seq(b, a);
                cur = a;
            }
            ch = (unsigned char)v;
            b[n++] = ch < ' ' ? ' ' : (char)ch;
            if (n > sizeof(b) - 20) {
                kf_vio_tty(s, KDATA, (unsigned)b, n);
                n = 0;
            }
        }
        if (col && cur != 0x07) {               /* Zeilenende ohne Farbe */
            b[n++] = 27; b[n++] = '['; b[n++] = '0'; b[n++] = 'm';
            cur = 0x07;
        }
        if (cap_len_r[r] < COLS)                /* volle Zeile bricht selbst um */
            b[n++] = '\n';
        kf_vio_tty(s, KDATA, (unsigned)b, n);
    }
    cap_free();
}

/* BIOS-Takte seit Mitternacht aus der Echtzeituhr (ohne 32-Bit-Division) */
static unsigned long rtc_ticks(void)
{
    unsigned long st = rtc_stamp(), tk = 0;
    unsigned tm = (unsigned)st, h = tm >> 11, m = (tm >> 5) & 63, s = (tm & 31) << 1, i;
    for (i = 0; i < h; i++)
        tk += 65543UL;                  /* 3600 * 18,2065                */
    tk += (unsigned)(m * 1092u) + s * 18 + s / 5;   /* <= 64428 + 1073 */
    return tk;
}

/* -> CR3 der neuen Box, 0 = kein Speicher. Speicher genullt. */

unsigned long __far v86_create(int t, unsigned kb)
{
    unsigned long kcr3 = paging_cr3(), e, tk;
    unsigned i, n = kb >> 2, lz;
    pg_t p;

    if (!kcr3 || pd_box[t] || n == 0 || n > 0xA0)
        return 0;
    /* Mit Auslagerungsdatei bekommt die Box ihren Speicher nur zugesagt
       (PTE_LAZY wie XMS/EMS, vmem.c); die Seiten holt lazy_in beim ersten
       Zugriff. COMMAND.COM benutzt 136 von 640 KB. Die ersten 64 KB sind
       gleich da: der HMA-Umlauf zeigt auf dieselben Seiten. Ohne Datei
       waere die Zusage nicht einzuloesen - dort alles sofort (6.9) */
    lz = 0;
    if (sw_sel && n > 0x10) {
        if (vm_room() < n)
            return 0;
        lz = 1;
    }
    box_ses[t] = -1;
    box_cm[t] = 0;
    wtr_n[t] = 0;
    /* erst genullt eintragen: das zweite Belegen kann auslagern, und
       swap_out geht dabei alle Boxen durch - eine Tabelle mit altem Inhalt
       hielt es fuer Seiten dieser Box, schrieb darin herum und gab
       fremde Seiten frei (Schutzverletzungen in anderen Programmen) */
    p = own_page(t);
    if (!(pt_box[t] = own_page(t)) || !p) {
        if (p)
            vp_free(t, p);
        if (pt_box[t])
            vp_free(t, pt_box[t]);
        pt_box[t] = 0;
        return 0;
    }
    pd_box[t] = p;
    if (!cap_pg && (p = box_page(1)) != 0) {    /* fuer capture: bis 6.6 ging */
        if (cap_pg)                     /* der Text (auch "> Datei") bei  */
            mem_free(p, 1);             /* vollem Speicher verloren       */
        else
            cap_pg = p;
    }
    /* Seitenverzeichnis: 0 = eigene Tabelle, ab 512 wie der Kernel */
    for (i = 0; i < 1024; i++) {
        e = 0;
        if (i >= 512) {                 /* Kernel-Alias: nur Ring 0 (sonst  */
            scratch_map(kcr3, 4095);    /* kaemen DPMI-Programme mit 4-GB-  */
            e = get32(SCRATCH, i) & ~(unsigned long)PTE_U;  /* Selektoren dran) */
        } else if (i == 0)
            e = PG_LIN(pt_box[t]) | PTE_BOX;
        scratch2_map(PG_LIN(pd_box[t]), 4095);
        put32(SCRATCH2, i, e);
    }
    sa_box_pd(SCRATCH2);                /* Programmbereich (nur Ring 0)   */
    /* Seitentabelle: erst leer und ROM, dann eigene Seiten. F0 bleibt leer,
       bis die eigene BIOS-Seite da ist: v86_destroy gibt diesen Eintrag
       frei - reichte der Speicher unten nicht, galt bis 6.6 die Seite des
       ROMs danach als freier Speicher, und was ein Programm dorthin
       schrieb, war weg (23.12.2026) */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    for (i = 0; i < 1024; i++)
        put32(SCRATCH2, i, i >= 0xC0 && i < 0x100 && i != 0xF0 ? PG_LIN(i) | PTE_ROM : 0);
    for (i = 0; i <= n + 1; i++) {      /* n: Ersatzseite, n+1: BIOS-Seite */
        if (lz && i >= 0x10 && i < n) {
            scratch2_map(PG_LIN(pt_box[t]), 4095);
            put32(SCRATCH2, i, PTE_LAZY | PTE_W | PTE_U);
            lazy_pg++;
            continue;
        }
        p = vp_alloc_hi(t);
        if (!p) {
            v86_destroy(t);
            return 0;
        }
        scratch_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH, 2048);
        scratch2_map(PG_LIN(pt_box[t]), 4095);
        if (i == n + 1)
            put32(SCRATCH2, 0xF0, PG_LIN(p) | PTE_ROM);
        else if (i == n) {              /* A0000-BFFFF (B8/B9: v86_start) */
            for (e = 0xA0; e < 0xC0; e++)
                put32(SCRATCH2, (unsigned)e, PG_LIN(p) | PTE_BOX);
        } else
            put32(SCRATCH2, i, PG_LIN(p) | PTE_BOX);
        if (i < 0x10 && i < n)                  /* HMA: Umlauf           */
            put32(SCRATCH2, 0x100 + i, PG_LIN(p) | PTE_BOX);
    }
    vfl[t] = FL_IF;
    vme_on[t] = 0;
    pvi_t[t] &= ~CR4_VME;
    visr[t] = vimr[t] = 0;
    kq_h[t] = kq_t[t] = 0;
    pm9[t] = 0;
    kbr[t][0] = kbc[t] = 0;
    pit_rl[t] = 0;
    pit_acc[t] = pit_t0[t] = 0;
    pit_acc_m[t] = 3;
    pit_latd[t] = pit_wlo[t] = pit_ff[t] = 0;
    spk[t] = spk_open[t] = 0;           /* (tss_init sperrt alle Ports) */
    virq[t] = vidle[t] = vtk[t] = vfgr[t] = 0;
    vt_pend[t] = 0;
    vcur[t] = vhide[t] = 0;
    vt_last[t] = get_ticks();
    vt_acc[t] = vt_pend[t] = 0;

    /* Vektortabelle (Seite 0) -> F000:n*4, INT 8 -> F000:0400 */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    scratch_map(get32(SCRATCH2, 0) & ~0xFFFUL, 4095);
    for (i = 0; i < 256; i++)
        put32(SCRATCH, i, i == 0x67 ? 0xF0600020UL :      /* EMS: F060:0020 */
                          ((unsigned long)VBIOS << 16) | (i == 8 ? INT8_STUB : i << 2));
    /* Datenzeiger statt Stummel (BIOSCMP: INT 1Eh zeigte auf Code):
       Diskettenparameter, Videoparameter und Zeichensaetze des echten
       BIOS (liegen im ROM, 1:1 eingeblendet) */
    put32(SCRATCH, 0x1E, ((unsigned long)VBIOS << 16) | DPT_OFF);
    put32(SCRATCH, 0x41, ((unsigned long)VBIOS << 16) | HDPT_OFF);
    put32(SCRATCH, 0x46, ((unsigned long)VBIOS << 16) | (HDPT_OFF + 16));
    scratch2_map(0, 0x3FF);
    put32(SCRATCH, 0x1D, get32(SCRATCH2, 0x1D));
    put32(SCRATCH, 0x1F, get32(SCRATCH2, 0x1F));
    put32(SCRATCH, 0x43, get32(SCRATCH2, 0x43));
    /* BIOS-Datenbereich: der echte (Ports, Ausstattung), dann Bildschirm
       80x25 Farbe, Speichergroesse, Takt seit Mitternacht */
    tk = rtc_ticks();
    scratch2_map(0x400, 0xFF);
    far_copy(SCRATCH, 0x400, SCRATCH2, 0, 0x100);
    for (i = 0; i < 3; i++)                 /* USB- und Netzdrucker ohne  */
        if (!*(unsigned __far *)MK_FP(SCRATCH, 0x408 + 2 * i) &&    /* Parallelanschluss: */
            (ufs_lpt(i) || lptx_ok(i))) {   /* uebliche Adresse, VCOM.SYS */
            *(unsigned __far *)MK_FP(SCRATCH, 0x408 + 2 * i) =      /* bildet sie nach  */
                i == 0 ? 0x378 : i == 1 ? 0x278 : 0x3BC;
            if (*(unsigned __far *)MK_FP(SCRATCH, 0x410) < 0xC000U)
                *(unsigned __far *)MK_FP(SCRATCH, 0x410) += 0x4000;
        }
    *(unsigned __far *)MK_FP(SCRATCH, 0x413) = kb;
    *(unsigned char __far *)MK_FP(SCRATCH, 0x449) = 3;
    *(unsigned __far *)MK_FP(SCRATCH, 0x44A) = COLS;
    *(unsigned __far *)MK_FP(SCRATCH, 0x44C) = 4096;
    *(unsigned __far *)MK_FP(SCRATCH, 0x44E) = 0;
    for (i = 0x450; i < 0x460; i++)
        *(unsigned char __far *)MK_FP(SCRATCH, i) = 0;
    *(unsigned __far *)MK_FP(SCRATCH, 0x460) = 0x0607;
    *(unsigned char __far *)MK_FP(SCRATCH, 0x462) = 0;
    *(unsigned __far *)MK_FP(SCRATCH, 0x463) = 0x3D4;
    *(unsigned __far *)MK_FP(SCRATCH, 0x46C) = (unsigned)tk;
    *(unsigned __far *)MK_FP(SCRATCH, 0x46E) = (unsigned)(tk >> 16);
    *(unsigned char __far *)MK_FP(SCRATCH, 0x470) = 0;
    *(unsigned char __far *)MK_FP(SCRATCH, 0x484) = ROWS - 1;
    *(unsigned __far *)MK_FP(SCRATCH, 0x41A) = 0x1E;    /* Tastaturpuffer   */
    *(unsigned __far *)MK_FP(SCRATCH, 0x41C) = 0x1E;    /* leer (INT 16h 05h) */
    *(unsigned __far *)MK_FP(SCRATCH, 0x480) = 0x1E;
    *(unsigned __far *)MK_FP(SCRATCH, 0x482) = 0x3E;
    /* Laufwerke: Disketten wie AT-DOS (A:/B:, mindestens eines - das
       Startabbild), keine Platten - die AT-DOS-Laufwerke kommen ueber den
       Redirector bzw. das DEM. MSD zaehlt B: nur mit zwei Laufwerken im
       Ausstattungswort (sonst gilt es als Spiegel von A:). */
    *(unsigned __far *)MK_FP(SCRATCH, 0x410) =
        (*(unsigned __far *)MK_FP(SCRATCH, 0x410) & ~0xC1u) |
        ((kf_box_ctl(BOX_DRIVES, 0) & 2) ? 0x41 : 1);
    *(unsigned char __far *)MK_FP(SCRATCH, 0x475) = 0;
    *(unsigned __far *)MK_FP(SCRATCH, 0x485) = 16;
    /* Stummel bei F000:0000: je Vektor "ARPL n; IRET; NOP", bei 0400
       der Takt */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    scratch_map(get32(SCRATCH2, 0xF0) & ~0xFFFUL, 4095);
    for (i = 0; i < 256; i++)
        put32(SCRATCH, i, 0x90CF0063UL | ((unsigned long)i << 8));
    put32(SCRATCH, INT8_STUB >> 2, 0x1CCD0863UL);   /* 63 08 CD 1C       */
    put32(SCRATCH, 0x2A, 0x909090CFUL);             /* INT 2Ah: IRET     */
    put32(SCRATCH, XMS_STUB >> 2, 0x90CBE163UL);    /* 63 E1 CB: XMS     */
    put32(SCRATCH, EMS_RET >> 2, 0x90CBE663UL);     /* 63 E6 CB: EMS 56h */
    put32(SCRATCH, MOU_RET >> 2, 0x9090E763UL);     /* 63 E7: Maus       */
    put32(SCRATCH, MOU_TICK >> 2, 0x90CFE863UL);    /* 63 E8 CF: Maus/Takt */
    put32(SCRATCH, 0x60A >> 2, 0);                  /* F060:000A EMMXXXX0 */
    for (i = 0; i < 8; i++)
        *(unsigned char __far *)MK_FP(SCRATCH, 0x60A + i) = "EMMXXXX0"[i];
    put32(SCRATCH, 0x620 >> 2, 0x90CF6763UL);       /* 63 67 CF: INT 67h */
    put32(SCRATCH, 0x510 >> 2, 0x90CBE263UL);       /* DPMI-Einsprung    */
    put32(SCRATCH, 0x520 >> 2, 0x90CFE363UL);       /* DPMI-Ruecksprung  */
    put32(SCRATCH, 0x528 >> 2, 0x909090CBUL);       /* RETF (0305h)      */
    put32(SCRATCH, 0x52C >> 2, 0x9090CB66UL);       /* RETFD             */
    put32(SCRATCH, 0x530 >> 2, 0x909090F4UL);       /* Raw PM -> RM: HLT */
    put32(SCRATCH, 0x548 >> 2, 0x909090F4UL);       /* Callback-Rueckkehr */
    for (i = 0; i < 16; i++)                        /* Callbacks: ARPL E5 */
        put32(SCRATCH, (0x700 >> 2) + i, 0x90CBE563UL);
    put32(SCRATCH, 0x534 >> 2, 0x90CFE463UL);       /* Raw RM -> PM: ARPL E4 */
    *(unsigned char __far *)MK_FP(SCRATCH, INT8_STUB + 4) = 0xCF;
    /* Diskettenparameter (INT 13h 08h, INT 1Eh) bei F000:0800, 1,44 MB */
    /* AF 02 25 02 12 1B FF 6C F6 0F 08 (vorher fehlte die Sektorgroesse
       02 - FreeDOS trug die Sektoren je Spur an falscher Stelle ein) */
    put32(SCRATCH, DPT_OFF >> 2, 0x022502AFUL);
    put32(SCRATCH, (DPT_OFF >> 2) + 1, 0x6CFF1B12UL);
    put32(SCRATCH, (DPT_OFF >> 2) + 2, 0x00080FF6UL);
    /* Rechnerkonfiguration (INT 15h C0h) bei F000:0890: Laenge 8, AT (FCh),
       Untermodell 0, Stand 1, zweiter PIC + Echtzeituhr, INT 16h 09h */
    put32(SCRATCH, CFG_OFF >> 2, 0x00FC0008UL);
    put32(SCRATCH, (CFG_OFF >> 2) + 1, 0x00406001UL);
    /* Festplattenparameter (INT 41h/46h) wie beim Start gelesen, bei
       F000:08C0/08D0 - vorher zeigten die Vektoren auf Stummel, MSD las
       daraus "16739 Zylinder, 207 Koepfe" */
    for (i = 0; i < 32; i++)
        *(unsigned char __far *)MK_FP(SCRATCH, HDPT_OFF + i) = bios_fdpt[i];
    img_spt[t] = img_heads[t] = img_secs[t] = 0;
    idle_n[t] = 0;
    b2f[t] = 0;
    if (cmos_sel)
        for (i = 0; i < 16; i++)
            CMOS_P(t)[128 + i] = 0;
    alrm_on[t] = 0;
    shf_last[t] = 0xFFFF;
    vimr2[t] = 0xFF;                    /* wie nach dem BIOS: alle gesperrt */
    picw[t][0] = picw[t][1] = 0;
    pic_isr[t][0] = pic_isr[t][1] = 0;
    cb_seg[t] = cb_ofs[t] = 0;
    cb_in[t] = 0;
    vdd_event(t, VDD_EV_CREATE, 0);        /* Module (COM/LPT: VCOM.SYS)    */
    if (!umb_ok)                        /* EMS: VEMS.SYS; Rahmen erst leer */
        umb_scan();
    if (EFR(t)) {
        unsigned long sp = pte_get(t, 0xA0) & ~0xFFFUL;
        for (i = 0; i < 16; i++)
            pte_set(t, EFR(t) + i, sp | PTE_BOX);
    }
    return PG_LIN(pd_box[t]);
}

/* Sitzung s steht fest (task_create): Vollbild, B800 = Sitzungspuffer */
void __far v86_start(int t, int s)
{
    unsigned long b;

    if (!pt_box[t])
        return;
    if (s < 0) {                        /* Teil einer Pipe im Hintergrund: */
        box_ses[t] = -1;                /* Bildschirm der Sitzung bleibt  */
        return;                         /* (B800 = Ersatzseite)           */
    }
    kf_vio_setmode(s, 1, t);            /* leer, alle Zeilen             */
    b = kf_vio_buf_lin(s);
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    put32(SCRATCH2, 0xB8, b | PTE_BOX);
    put32(SCRATCH2, 0xB9, (b + 4096) | PTE_BOX);
    box_ses[t] = (signed char)s;
    kf_vio_setcur(s, 0, 0);
}

/* Box parken (BOXSHELL meldet: Programm fertig, wie NTVDM offen halten):
   Vollbild zuruecknehmen, ihren Text in der Sitzung stehen lassen, keine
   Tasten und keine Bildschirmabfrage mehr, bis v86_start sie wieder an
   eine Sitzung haengt */
void __far v86_park(int t)
{
    int s = box_ses[t];
    vdd_event(t, VDD_EV_PARK, 0);          /* Module                        */
    if (s < 0)
        return;
    if (box_fg(t))                      /* Tasten des DOS-Programms (Spiele
                                           mit eigenem INT 9) nicht an CMD -
                                           sonst holt Pfeil hoch + Enter den
                                           letzten Befehl zurueck (DOOM lief
                                           endlos neu) */
        kf_kbd_flush();
    if (spk[t] && box_fg(t))
        spk_hw(t, 0);
    spk_ports(t, 0);
    vfgr[t] = vtk[t] = virq[t] = 0;     /* Ton: VSB.SYS (Ereignis oben)  */
    spk[t] = 0;
    if ((pit_rl[t] || k8[t]) && box_fg(t))
        kpit_set(0);
    k8[t] = 0;
    pit_rl[t] = 0;
    if (noblink[t] && box_ses[t] >= 0 && box_ses[t] == fg)
        blink_hw(0);
    noblink[t] = 0;
    vga_leave(t);
    if (pt_box[t])
        capture(t);
    kf_vio_mou_close(s, t);
    box_ses[t] = -1;
    vhide[t] = 0;                       /* naechstes Programm mit Cursor */
    kq_h[t] = kq_t[t] = 0;
    kf_vio_setmode(s, 0, -1);
    v86_replay(s);
}

/* Box startet von einem Abbild (load_img): Geometrie fuer INT 13h */
void __far v86_disk(int t, unsigned spt, unsigned heads, unsigned secs)
{
    if (spt == 0 || spt > 63 || heads == 0 || heads > 255)
        spt = 9, heads = 2;             /* BPB unbrauchbar: 360 KB      */
    img_spt[t] = spt;
    img_heads[t] = heads;
    img_secs[t] = secs;
}

/* Tastatur-Interrupt: ist die Vordergrund-Sitzung eine Box mit eigenem
   DOS (Startabbild)? Dann gehoert Strg+C dem DOS darin. */
int __far v86_fgbox(int s)              /* Tasten: auch Box im Fenster   */
{
    int t;
    for (t = 0; t < NBOX && (box_ses[t] < 0 || !(img_secs[t] || box_cm[t])); t++)
        ;
    if (t == NBOX)
        return 0;
    for (t = 0; t < NBOX; t++)
        if (box_ses[t] == s && (img_secs[t] || box_cm[t]))
            return 1;
    return 0;
}

/* n Bytes aus dem Kernel (sel:off) an linear lin der Box, Seite fuer Seite
   ueber die physischen Seiten (die Box laeuft dabei nicht) */
/* rd = 0: sel:off -> Box (v86_copy), rd = 1: Box -> sel:off (Module,
   VS_RD). Laeuft auch fuer eine fremde Box (pt_box[t]). */
void __far v86_xfer(int t, unsigned long lin, unsigned sel, unsigned off, unsigned n, int rd)
{
    unsigned k, o;
    unsigned long e;

    while (n) {
        o = (unsigned)lin & 0xFFF;
        k = 4096 - o;
        if (k > n)
            k = n;
        scratch2_map(PG_LIN(pt_box[t]), 4095);
        e = get32(SCRATCH2, (unsigned)(lin >> 12));
        if (!(e & PTE_P)) {
            if ((e & (PTE_SWP | PTE_LAZY)) && swap_need(t, lin >> 12))
                continue;               /* eingelagert: noch einmal       */
            return;
        }
        scratch2_map(e & ~0xFFFUL, 4095);
        if (rd)
            far_copy(sel, off, SCRATCH2, o, k);
        else
            far_copy(SCRATCH2, o, sel, off, k);
        lin += k;
        off += k;
        n -= k;
    }
}

void __far v86_copy(int t, unsigned long lin, unsigned sel, unsigned off, unsigned n)
{
    v86_xfer(t, lin, sel, off, n, 0);
}

/* Scheduler: hat eine Box in ihren Bildschirm geschrieben (Dirty-Bit der
   Seiten B8/B9)? Dann Sitzung neu zeichnen. Laeuft ohne Kernelsperre in
   irgendeinem Kontext - SCRATCH sichern. */
void __far v86_poll(void)
{
    unsigned short w[8];
    unsigned long e8, e9;
    int t, cur = -2;

    for (t = 0; t < NBOX; t++)         /* Lautsprecher nur vorn         */
        if ((spk_open[t] || vfgr[t]) &&
            !(box_ses[t] >= 0 && box_ses[t] == kfg)) {
            spk_ports(t, 0);
            vdd_bg(t);
        }
    if (kpit_div) {                     /* schneller Takt nur fuer die Box vorn */
        int s = kfg, ok = 0;
        for (t = 0; t < NBOX; t++)
            if (box_ses[t] == s && s >= 0 && (pit_rl[t] || k8[t]))
                ok = 1;
        if (!ok)
            kpit_set(0);
    }

    for (t = 0; t < NBOX; t++) {
        if (box_ses[t] < 0 || !pt_box[t] || vga_raw[t])
            continue;
        win_save(w);
        scratch_map(PG_LIN(pt_box[t]), 4095);
        e8 = get32(SCRATCH, 0xB8);
        e9 = get32(SCRATCH, 0xB9);
        if ((e8 | e9) & PTE_D) {
            put32(SCRATCH, 0xB8, e8 & ~(unsigned long)PTE_D);
            put32(SCRATCH, 0xB9, e9 & ~(unsigned long)PTE_D);
        }
        win_restore(w);
        if ((e8 | e9) & PTE_D) {
            kf_vio_dirty(box_ses[t]);
            if (cur == -2)
                cur = current;
            if (cur == t)                   /* TLB hat noch D=1: leeren  */
                k2_cr3((unsigned)k2_get_cr3(), (unsigned)(k2_get_cr3() >> 16));
        }
    }
}

/* Tastatur-Interrupt (kbd_irq): Scancode an die Box im Vordergrund */
void __far v86_key(unsigned sc)
{
    int s, t;
    unsigned char n;

    for (t = 0; t < NBOX && box_ses[t] < 0; t++)
        ;
    if (t == NBOX)
        return;                         /* keine Box: schnell zurueck    */
    s = kfg;
    for (t = 0; t < NBOX; t++)
        if (box_ses[t] == s && pt_box[t]) {
            n = (unsigned char)((kq_h[t] + 1) & 15);
            if (n != kq_t[t]) {
                kq[t][kq_h[t]] = (unsigned char)sc;
                kq_h[t] = n;
            }
            if (idle_sl[t])             /* schlaeft im Leerlauf: gleich */
                kf_box_ctl(BOX_WAKE, t);    /* weiter (1689h)          */
        }
}

static int kq_get(int t)
{
    int c;
    if (kq_h[t] == kq_t[t])
        return -1;
    c = kq[t][kq_t[t]];
    kq_t[t] = (unsigned char)((kq_t[t] + 1) & 15);
    return c;
}

/* ---- Speicher der Box (im eigenen Kontext, CR3 der Box) ----------------- */

/* Fenster VWIN auf seg:0, Grenze 64 KB; Basis roh (kein Alias) */
static void vwin(unsigned seg)
{
    struct desc *d = &gdt[VWIN_IDX];
    unsigned long b = (unsigned long)seg << 4;
    d->limit = 0xFFFF;
    d->base_lo = (unsigned short)b;
    d->base_hi = (unsigned char)(b >> 16);
    d->access = ACC_KDATA;
    d->rsv = 0;
}

static unsigned char rd8(unsigned seg, unsigned off)
{
    vwin(seg);
    return *(unsigned char __far *)MK_FP(VWIN, off);
}

static void wr8(unsigned seg, unsigned off, unsigned char v)
{
    vwin(seg);
    *(unsigned char __far *)MK_FP(VWIN, off) = v;
}

static unsigned rd16(unsigned seg, unsigned off)
{
    vwin(seg);
    return *(unsigned char __far *)MK_FP(VWIN, off) |
           (*(unsigned char __far *)MK_FP(VWIN, (unsigned)(off + 1)) << 8);
}

static void wr16(unsigned seg, unsigned off, unsigned v)
{
    vwin(seg);
    *(unsigned char __far *)MK_FP(VWIN, off) = (unsigned char)v;
    *(unsigned char __far *)MK_FP(VWIN, (unsigned)(off + 1)) = (unsigned char)(v >> 8);
}

/* Vor dem Ruecksprung in die Box die Stapelseite holen, falls sie waehrend
   des Dienstes ausgelagert wurde (Zugriff im Kernel -> swap_pf). Die CPU
   kaeme ohne aus, 86Box nicht: RETF in V86 laedt dort CS = FFFFh, bevor es
   den Seitenfehler meldet (RETF_a16, op_loadcs vor der Pruefung von abrt),
   und die Box liefe bei FFFF:IP weiter. Zwei Zugriffe, weil die Ruecksprung-
   adresse ueber eine Seitengrenze gehen kann. */
void touch2(unsigned sel, unsigned off);        /* C-Lesen ohne Ziel wirft   */
#pragma aux touch2 = \
    "mov es, ax" \
    "mov al, es:[bx]" \
    "mov al, es:[bx+3]" \
    parm [ax] [bx] modify exact [ax es];        /* Watcom trotz volatile weg */

static void stk_in(struct v86_iret *r)
{
    vwin((unsigned)r->ss);
    touch2(VWIN, (unsigned)r->esp);
}

static void push16(struct v86_iret *r, unsigned v)
{
    unsigned sp = (unsigned)r->esp - 2;
    wr16((unsigned)r->ss, sp, v);
    r->esp = (r->esp & 0xFFFF0000UL) | sp;
}

static unsigned pop16(struct v86_iret *r)
{
    unsigned sp = (unsigned)r->esp, v = rd16((unsigned)r->ss, sp);
    r->esp = (r->esp & 0xFFFF0000UL) | (unsigned)(sp + 2);
    return v;
}

/* FLAGS, wie die Box sie sieht. IOPL immer 3, wie unter EMM386 und wie die
   CPU mit VME: DOS/32A setzt IOPL 0 und haelt sich fuer Ring 0 ohne DPMI,
   wenn das haften bleibt */
static unsigned vflags(struct v86_iret *r, int t)
{
    return ((unsigned)r->eflags & ~FL_V) | vfl[t] | 0x3002;
}

/* POPF/IRET: Rechenflags echt, IF/IOPL/NT nur virtuell */
static void set_flags(struct v86_iret *r, int t, unsigned v)
{
    vfl[t] = v & FL_V;
    r->eflags = (r->eflags & ~(unsigned long)FL_SET) | (v & FL_SET);
}

/* Vektor n zeigt noch auf den Stummel des Kernels? */
static int vec_def(unsigned n)
{
    if (n == 0x67)
        return rd16(0, 0x19E) == 0xF060 && rd16(0, 0x19C) == 0x0020;
    return rd16(0, n * 4 + 2) == VBIOS && rd16(0, n * 4) == (n == 8 ? INT8_STUB : n * 4);
}

/* Umleitungs-Bitmap (VME): Bit 0 = INT n laeuft ohne Falle ueber die IVT
   der Box. Nur fuer Vektoren, bei denen der Monitor nichts tut, solange
   sie nicht auf seinen Stummel zeigen (INT 21h/29h nach dem Laden des
   DOS: FreeDOS-MEM schreibt jedes Zeichen einzeln - je Zeichen INT 21h,
   INT 29h und INT 10h, vorher drei Fallen, jetzt eine). */
static void irb_set(int t, unsigned n)
{
    unsigned char m = (unsigned char)(1 << (n & 7));
    if (n == 0x2F ? !b2f[t] : n != 0x2A && vec_def(n))
        TSS(t)->irb[n >> 3] |= m;
    else
        TSS(t)->irb[n >> 3] &= (unsigned char)~m;
}

/* INT n ohne Dienst: FLAGS, CS, IP auf den Stack, ueber die IVT */
/* Spur fuer die Fehlersuche: die letzten 8 Fallen der Box (Ausnahme
   bzw. 80h + zugestellter Interrupt, CS:IP, AX); bricht die Box ab,
   gibt v86_replay sie mit der Meldung in CMD aus, dazu die Vektoren
   08h/09h/1Ch der Box im Moment des Abbruchs */
static void trace(unsigned v, unsigned cs, unsigned ip, unsigned ax)
{
    unsigned i = trn++ & 7;
    trc[i].v = (unsigned char)v;
    trc[i].cs = cs;
    trc[i].ip = ip;
    trc[i].ax = ax;
}

static void int_raw(struct v86_iret *r, int t, unsigned n, unsigned ip)
{
    push16(r, vflags(r, t));
    push16(r, (unsigned)r->cs);
    push16(r, ip);
    vfl[t] &= ~FL_IF;
    r->eflags &= ~(unsigned long)FL_TF;
    r->cs = rd16(0, n * 4 + 2);
    r->eip = rd16(0, n * 4);
    trace(0x80 | n, (unsigned)r->cs, (unsigned)r->eip, 0);
}

/* ---- Takt ---------------------------------------------------------------- */

static void bda_ticks(unsigned n)
{
    unsigned long tk = rd16(BDA, 0x6C) | ((unsigned long)rd16(BDA, 0x6E) << 16);
    tk += n;
    if (tk >= 0x1800B0UL) {             /* Mitternacht                   */
        tk -= 0x1800B0UL;
        wr8(BDA, 0x70, 1);
    }
    wr16(BDA, 0x6C, (unsigned)tk);
    wr16(BDA, 0x6E, (unsigned)(tk >> 16));
}


/* ---- virtueller Zeitgeber ------------------------------------------------ */
#define KPIT 11932U                     /* Teiler des Kernels (100 Hz)   */

/* Gameport: joy_read in joy.c (KTEXT5, docs/BOXCODE-BEDARF.md) */
unsigned __far joy_read(unsigned *ax);

/* vergangene PIT-Schritte seit der letzten Messung der Box (echte Zeit:
   Kerneltakt + echter Zaehler von Kanal 0) */
static unsigned long pit_elapsed(int t)
{
    unsigned f = irq_off(), c, d, pos;
    unsigned long tk, el = 0;
    tk = get_ticks();
    outb(0x43, 0x00);
    c = inb(0x40);
    c |= inb(0x40) << 8;
    pit_lastc = c;
    pos = kpit_acc + ((kpit_div ? kpit_div : KPIT) - c);   /* seit dem Takt */
    irq_restore(f);
    if (tk < pit_t0[t] || tk - pit_t0[t] > 50) {        /* Anfang/lange weg */
        pit_t0[t] = tk;
        pit_c0[t] = pos;
        return 0;
    }
    d = (unsigned)(tk - pit_t0[t]);
    while (d--)
        el += KPIT;
    el += pos;
    if (el < pit_c0[t])
        return 0;                       /* Takt noch nicht gezaehlt      */
    el -= pit_c0[t];
    pit_t0[t] = tk;
    pit_c0[t] = pos;
    return el;
}

/* echten Kanal 0 auf den Teiler der Box im Vordergrund (schneller als
   100 Hz), sonst zurueck auf 100 Hz; irq0 zaehlt den Kerneltakt weiter
   je 11932 Schritte */
#define KPIT_MIN 1193U                  /* hoechstens 1 kHz              */
static unsigned char kpit_slow;         /* auch langsamer als 100 Hz (HW_TIMER) */
static void kpit_set(unsigned dv)
{
    unsigned f;
    if (dv && dv < KPIT_MIN)
        dv = KPIT_MIN;
    if (dv >= KPIT && !kpit_slow)
        dv = 0;
    kpit_slow = 0;
    if (dv == kpit_div)
        return;
    f = irq_off();
    kpit_div = dv;
    outb(0x43, 0x34);                   /* Modus 2 wie pic_pit_init */
    outb(0x40, (dv ? dv : KPIT) & 0xFF);
    outb(0x40, (dv ? dv : KPIT) >> 8);
    irq_restore(f);
}

/* HW_TIMER=ON (DOSBOX.INI, angelehnt an OS/2): vorn laeuft der echte
   Kanal 0 mit dem Teiler der Box auch dann, wenn er langsamer als 100 Hz
   ist (irq0 zaehlt dann mehrere Kerneltakte je Interrupt) - jeder INT 8
   der Box kommt von einem echten Interrupt statt aus dem 100-Hz-Raster
   (bis 10 ms Zittern). Die Ports bleiben gefangen: Digger stellt den
   Teiler laufend direkt ueber 40h um (ohne Befehl an 43h); ganz frei
   gegeben lief die Uhr des Kernels 40 % vor. */
static int kpit_hw(int t)
{
    return (box_hk[t] & HK_HWT) && pit_rl[t] && box_fg(t);
}

/* Laesst die Box den Teiler stehen (18,2 Hz), haengt aber selbst am Takt
   (INT 8 im Real Mode oder im PM - Windows), laeuft der echte Kanal 0 vorn
   mit einem Achtel davon (145,6 Hz): jeder achte irq0 ist genau ein INT 8.
   Aus dem 100-Hz-Raster kamen die Takte abwechselnd nach 50 und 60 ms
   (VBESVGA zeichnet den Mauszeiger im Takt). */
#define KPIT_EIGHTH 8192U

static void kpit_check(int t)
{
    if (!box_fg(t))
        return;                         /* hinten: kpit_set(0) andernorts */
    kpit_slow = (unsigned char)kpit_hw(t);
    k8[t] = !pit_rl[t] && (pm_hooked(t, 8) || !vec_def(8));
    if (pit_rl[t])
        kpit_set(pit_rl[t]);
    else
        kpit_set(k8[t] ? KPIT_EIGHTH : 0);
}

static unsigned long pit_div(int t)
{
    return pit_rl[t] ? pit_rl[t] : 65536UL;
}

/* Zeit fortschreiben: Zaehler und faellige INT 8 */
static int pit_sync(int t)
{
    return kpit_div && kpit_div == (pit_rl[t] ? pit_rl[t] : KPIT_EIGHTH) && box_fg(t);
}

static void pit_run(int t)
{
    unsigned long el, dv = pit_div(t), c;
    unsigned n = irq0_n;
    if (pit_sync(t)) {
        /* Der echte Kanal 0 laeuft mit dem Teiler der Box: jeder echte
           irq0 ist genau ein INT 8 der Box, der Zaehler ist der echte.
           Ueber die gemessene Zeit kam ein Takt, der gerade faellig war,
           oft erst mit der naechsten Falle - der Lautsprecher (Digger
           schaltet ihn je INT 8 um) klang dadurch unsauber. */
        n -= pit_n0[t];
        pit_n0[t] = irq0_n;
        if (n > 16)
            n = 16;
        while (n--) {                   /* je irq0 kpit_div Schritte     */
            pit_acc[t] += kpit_div;     /* (Teiler der Box oder ein      */
            if (pit_acc[t] >= dv) {     /* Achtel davon)                 */
                pit_acc[t] -= dv;
                if (vt_pend[t] < 2)
                    vt_pend[t]++;
            }
        }
        /* den echten Zaehler liest pit_in nur, wenn die Box ihn will -
           pit_run laeuft nach jeder Falle (auf dem 486 tausende Male je
           Sekunde, drei ISA-Zugriffe) */
        pit_t0[t] = 0;                  /* danach pit_elapsed: neu anfangen */
        return;
    }
    pit_n0[t] = n;
    el = pit_elapsed(t);
    if (!el)
        return;
    pit_acc[t] += el;
    while (pit_acc[t] >= dv) {
        pit_acc[t] -= dv;
        if (vt_pend[t] < 2)
            vt_pend[t]++;
    }
    c = dv - pit_acc[t];                /* Rest bis zum naechsten        */
    pit_cnt[t] = (unsigned)c;
}

/* Zaehlerstand fuer die Box (Lesen/Latch): im Gleichlauf der echte */
static void pit_now(int t)
{
    pit_run(t);
    if (pit_sync(t)) {
        pit_elapsed(t);
        pit_cnt[t] = (unsigned)(pit_div(t) - pit_acc[t] - (kpit_div - pit_lastc));
    }
}

static unsigned char pit_in(int t, unsigned p)
{
    unsigned v;
    if (p != 0x40) {                    /* Kanal 1/2: grob laufen lassen */
        pit_c[t] -= 0x1F3;
        pit_ff[t] ^= 1;
        return (unsigned char)(pit_ff[t] ? pit_c[t] : pit_c[t] >> 8);
    }
    pit_now(t);
    v = pit_latd[t] ? pit_lat[t] : pit_cnt[t];
    if (pit_acc_m[t] == 1) {
        pit_latd[t] = 0;
        return (unsigned char)v;
    }
    if (pit_acc_m[t] == 2) {
        pit_latd[t] = 0;
        return (unsigned char)(v >> 8);
    }
    if (!pit_ff[t]) {
        pit_ff[t] = 1;
        return (unsigned char)v;
    }
    pit_ff[t] = 0;
    pit_latd[t] = 0;
    return (unsigned char)(v >> 8);
}

/* Lautsprecher gehoert der Box nur im Vordergrund */
static int box_fg(int t)
{
    return box_ses[t] >= 0 && kfg == box_ses[t];   /* auch im Fenster (6.6) */
}

/* ---- Dienste fuer die Module (VSB.SYS: Ton) -------------------------------
   Die Nachbildung der Karte steht im Modul; hier bleibt, was den Monitor
   selbst betrifft: virtuelle IRQ-Leitungen (zugestellt in inject und
   dp_hwint wie die eigenen), der Takt-Rueckruf, Ports in der I/O-Bitmap
   und das Abgeben von Hardware beim Wechsel nach hinten. */

/* Modul gab der Box Hardware (OPL, EMU8000) - Box ist nicht mehr vorn */
static void vdd_bg(int t)
{
    if (!vfgr[t])
        return;
    vfgr[t] = 0;
    vdd_event(t, VDD_EV_BG, 0);
}

/* Takt an die Module, hoechstens einmal je Kerneltakt (oder sofort nach
   VS_TICK 2); im Ruecksprung in die Box mit IF aus */
static void vdd_tk(int t)
{
    unsigned now;
    if (!vtk[t])
        return;
    now = (unsigned)get_ticks();
    if (!(vtk[t] & 2) && now == vtl[t])
        return;
    vtl[t] = now;
    vtk[t] &= 1;
    enable_ints();
    vdd_tick(t, box_fg(t));
    irq_off();
}

/* DOSBOX.INI SHARE=OFF: der DEM prueft keine Freigabemodi in der Box */
unsigned __far v86_noshare(int t)
{
    return (box_hk[t] & HK_NOSHR) != 0;
}

unsigned __far v86_vsvc(int t, struct vdd_svc *k, unsigned dsel)
{
    unsigned m, i, r, a1 = k->a1, a2 = k->a2;
    if (t < 0 || t >= NBOX || !pd_box[t])
        return 0xFFFF;
    switch (k->fn) {
    case VS_IRQ:                        /* Leitung a1 der Box            */
        if (a1 < 2 || a1 > 7 || t != current)
            return 0xFFFF;
        m = 1 << a1;
        if (vidle[t] & m) {             /* ruht (DOOM 1.9: DMX liest die  */
            if (vec_def(8 + a1))        /* DMA-Stelle, der IRQ ging ueber */
                return 1;               /* DOS/4GW zum leeren Stummel),  */
            vidle[t] &= (unsigned char)~m;  /* bis ein Handler kommt     */
        }
        virq[t] |= (unsigned char)m;
        return 0;
    case VS_VECDEF:
        if (t != current)
            return 0xFFFF;
        for (r = 0, i = 0; i < 8; i++) {
            if (vec_def(8 + i))
                r |= 1 << i;
            if (pm_hooked(t, 8 + i))
                r |= 0x100 << i;
        }
        return r;
    case VS_TICK:
        vtk[t] = (unsigned char)(a1 == 2 ? 3 : a1 ? 1 : 0);
        return 0;
    case VS_IOPERM:
        for (i = 0; i < a2 && a1 + i < 0x3E0; i++) {
            m = a1 + i;
            if (k->a3)
                TSS(t)->iob[m >> 3] &= (unsigned char)~(1 << (m & 7));
            else
                TSS(t)->iob[m >> 3] |= (unsigned char)(1 << (m & 7));
        }
        return 0;
    case VS_FGRES:
        vfgr[t] = (unsigned char)(a1 != 0);
        return 0;
    case VS_HK:
        return box_hk[t];
    case VS_CBARM:                      /* Rueckruf (vdd.c merkt das Modul) */
        cb_seg[t] = a1;
        cb_ofs[t] = a2;
        cb_ps2[t] = (unsigned char)(k->a3 == 1);
        if (!a1 && !a2)
            cb_in[t] = 0;
        return 0;
    case VS_MOUSE: {                    /* Maus der Sitzung (VMOUSE.SYS)  */
        int s = box_ses[t], dx, dy;
        unsigned char ev[10];                   /* vio_mou_read: 10 Byte */
        unsigned __far *w = MK_FP(dsel, k->buf);
        if (a1 == VM_INFO)
            return mou_kind ? (unsigned)mou_kind << 8 | (mou_kind == 4 ? 0 : mou_irqn) : 0;
        if (s < 0)
            return 0;
        switch (a1) {
        case VM_OPEN:
            return kf_vio_mou_open(s, t);
        case VM_CLOSE:
            kf_vio_mou_close(s, t);
            return 0;
        case VM_DELTA:
            kf_vio_mou_delta(s, &dx, &dy);
            w[0] = (unsigned)dx;
            w[1] = (unsigned)dy;
            if (k->len >= 8 && vio_mou_at(s, (unsigned *)&dx, (unsigned *)&dy)) {
                w[2] = (unsigned)dx;
                w[3] = (unsigned)dy;
                return 1;
            }
            return 0;
        case VM_READ:
            if (!kf_vio_mou_read(s, ev))
                return 0;
            for (i = 0; i < 4; i++)
                w[i] = ((unsigned *)ev)[i];
            return 1;
        case VM_SHOW:
            kf_vio_mou_show(s, a2);
            return 0;
        case VM_POS:
            kf_vio_mou_pos(s, a2, k->a3);
            return 0;
        }
        return 0xFFFF;
    }
    case VS_INFO:
        if (a1 == VI_EMSFRAME)
            return EFR(t);
        if (a1 == VI_EMSLIM)
            return ems_lim[t];
        if (a1 == VI_FREE16) {
            unsigned long f = kf_mem_avail_kb() >> 4;
            return f > 0xFFFEUL ? 0xFFFE : (unsigned)f;
        }
        return 0;
    }
    return 0xFFFF;
}

/* Lautsprecher-Ports 42h/61h direkt freigeben (I/O-Bitmap), solange die
   Box vorn ist: Spiele (Digger) schreiben bei viel Action staendig
   dorthin, jeder Trap kostet - das Spiel wurde langsamer */
/* Gameport 201h direkt (I/O-Bitmap), solange die Box vorn ist: Spiele
   messen die Achsen, indem sie 201h in einer Schleife lesen - durch den
   Monitor waeren die Zeiten falsch (und jede Abfrage eine Falle) */
static void joy_ports(int t, int on)
{
    if (on == joy_open[t])
        return;
    joy_open[t] = (unsigned char)on;
    if (on)
        TSS(t)->iob[0x201 >> 3] &= (unsigned char)~(1 << (0x201 & 7));
    else
        TSS(t)->iob[0x201 >> 3] |= (unsigned char)(1 << (0x201 & 7));
}

static void spk_ports(int t, int on)
{
    if (!on)
        joy_ports(t, 0);                /* hinten/Ende: Gameport auch zu  */
    if (on == spk_open[t])
        return;
    spk_open[t] = (unsigned char)on;
    if (on) {
        TSS(t)->iob[0x42 >> 3] &= (unsigned char)~(1 << (0x42 & 7));
        TSS(t)->iob[0x61 >> 3] &= (unsigned char)~(1 << (0x61 & 7));
    } else {
        TSS(t)->iob[0x42 >> 3] |= (unsigned char)(1 << (0x42 & 7));
        TSS(t)->iob[0x61 >> 3] |= (unsigned char)(1 << (0x61 & 7));
        outb(0x61, inb(0x61) & ~3);             /* stumm                 */
        spk[t] = 0;
    }
}

unsigned k3_inw(unsigned port);
#pragma aux k3_inw = "in ax,dx" __parm [__dx] __value [__ax];
void k3_outw(unsigned port, unsigned v);
#pragma aux k3_outw = "out dx,ax" __parm [__dx] [__ax];

static void spk_hw(int t, int on)
{
    unsigned char b = (unsigned char)inb(0x61);
    b = (unsigned char)((b & ~3) | (on ? spk[t] & 3 : 0));
    outb(0x61, b);
}

static void pit_out(int t, unsigned p, unsigned char v)
{
    if (p == 0x43) {
        unsigned ch = v >> 6;
        if (ch == 2) {                  /* Lautsprecher: echte Hardware  */
            if (box_fg(t))
                outb(0x43, v);
            return;
        }
        if (ch != 0)
            return;
        if (!(v & 0x30)) {              /* Latch                         */
            pit_now(t);
            pit_lat[t] = pit_cnt[t];
            pit_latd[t] = 1;
            pit_ff[t] = 0;
            return;
        }
        pit_acc_m[t] = (unsigned char)((v >> 4) & 3);
        pit_ff[t] = pit_wlo[t] = 0;
        return;
    }
    if (p == 0x42) {
        if (box_fg(t)) {
            outb(0x42, v);
            spk_ports(t, 1);                    /* weitere direkt        */
        }
        return;
    }
    if (p != 0x40)
        return;
    if (pit_acc_m[t] == 1)
        pit_rl[t] = (pit_rl[t] & 0xFF00) | v;
    else if (pit_acc_m[t] == 2)
        pit_rl[t] = (pit_rl[t] & 0x00FF) | (v << 8);
    else if (!pit_wlo[t]) {
        pit_rl[t] = (pit_rl[t] & 0xFF00) | v;
        pit_wlo[t] = 1;
        return;
    } else {
        pit_rl[t] = (pit_rl[t] & 0x00FF) | (v << 8);
        pit_wlo[t] = 0;
    }
    pit_run(t);                         /* neuer Teiler gilt ab jetzt    */
    pit_acc[t] = 0;
    pit_cnt[t] = (unsigned)pit_div(t);
    kpit_check(t);
}

/* 100 Hz des Kernels in 18,2 Hz der Box umrechnen; ohne eigene Takt-
   Routine nur den Zaehler im BIOS-Datenbereich weiterzaehlen */
static void account(int t)
{
    unsigned long now, d;
    if (pit_rl[t] || pm_hooked(t, 8) || !vec_def(8)) {  /* eigener Takt/Teiler */
        pit_run(t);                     /* Rate des Programms            */
        if (vt_pend[t] && !pm_hooked(t, 8) && vec_def(8) && vec_def(0x1C)) {
            bda_ticks(vt_pend[t]);      /* (Teiler ohne Routine)         */
            vt_pend[t] = 0;
        }
        vt_last[t] = get_ticks();
        return;
    }
    now = get_ticks();
    d = now - vt_last[t];
    vt_last[t] = now;
    if (d > 100) {                      /* lange nicht gelaufen (geparkt, */
        unsigned long tk = rtc_ticks(), o = ((unsigned long)rd16(BDA, 0x6E) << 16) | rd16(BDA, 0x6C);
        if (o > tk + 786000UL)          /* angehalten): Uhr der Box aus der */
            wr8(BDA, 0x70, 1);          /* Echtzeituhr neu (vorher gingen */
        wr16(BDA, 0x6C, (unsigned)tk);  /* die Sekunden verloren - CheckIt: */
        wr16(BDA, 0x6E, (unsigned)(tk >> 16));  /* DOS 17 s hinter RTC)  */
        d = 0;
    }
    vt_acc[t] += (unsigned)d * 182;
    while (vt_acc[t] >= 1000) {
        vt_acc[t] -= 1000;
        vt_pend[t]++;
    }
    if (vt_pend[t] && vec_def(0x1C)) {
        bda_ticks(vt_pend[t]);
        vt_pend[t] = 0;
    } else if (vt_pend[t] > 4)
        vt_pend[t] = 4;                 /* lange gesperrt: nicht nachholen */
}

/* beim Ruecksprung in die Box: ausstehenden Interrupt zustellen */
/* darf jetzt ein Takt zugestellt werden? Wie der PIC: jeder echte
   irq0 gibt hoechstens einen INT 8 frei, auch wenn er gerade den Kernel
   traf - zugestellt wird dann beim naechsten Ruecksprung in die Box.
   (Vorher: ausserhalb von irq0 hoechstens einer je Kerneltakt; mit
   schnellem PIT (DOOM 140 Hz) und vielen Fallen kamen nur ~87 Takte je
   Sekunde an, DOOM 1.9 lief bei viel Ton langsamer. Nachgeholte Takte
   direkt hintereinander -> DOS/4GW "transfer stack overflow".) */
static int t8_ok(int t)
{
    unsigned n = irq0_n;
    if (!from_tick && n == t8_last[t])
        return 0;
    t8_last[t] = n;
    return 1;
}

/* Umschalttasten im BIOS-Format (0040:0017/18) - der Kernel zaehlt
   anders (KBDSHIFT_*: 1 Shift, 2 Strg, 4 Alt, 8 AltGr). Die Oberflaeche
   von MSD/EDIT/QBASIC erkennt die blosse Alt-Taste nur hier. Sperrtasten
   (Bits 4-7) bleiben, wie sie im Datenbereich der Box stehen.
   -> AL = 0417h, AH = 0418h (fuer INT 16h 12h: Bit 0 Strg, 1 Alt links,
   2 Strg rechts, 3 Alt rechts) */
static unsigned bios_shift(void)
{
    unsigned k = kf_kbd_shift(), lo, hi;
    lo = (rd8(BDA, 0x17) & 0x80) |
         (k & (KBDSHIFT_NUM | KBDSHIFT_CAPS | KBDSHIFT_SCROLL)) |
         (k & KBDSHIFT_SHIFT ? 0x02 : 0) |
         (k & KBDSHIFT_CTRL ? 0x04 : 0) | (k & (KBDSHIFT_ALT | KBDSHIFT_ALTGR) ? 0x08 : 0);
    hi = (rd8(BDA, 0x18) & 0xF0) | (k & KBDSHIFT_CTRL ? 0x01 : 0) |
         (k & KBDSHIFT_ALT ? 0x02 : 0) | (k & KBDSHIFT_ALTGR ? 0x08 : 0);
    wr8(BDA, 0x17, (unsigned char)lo);
    wr8(BDA, 0x18, (unsigned char)hi);
    return lo | hi << 8;
}

static void kb_pump(int t);

static void inject(struct v86_iret *r, int t)
{
    if (sti_step[t]) {                          /* Einzelschritt erledigt */
        sti_step[t] = 0;
        r->eflags &= ~(unsigned long)FL_TF;
    }
    if (box_fg(t) && kf_kbd_shift() != shf_last[t]) {   /* 0417h nur bei */
        shf_last[t] = kf_kbd_shift();           /* Aenderung (wie das BIOS: */
        bios_shift();                           /* Speichertests legen dort */
    }                                           /* Muster ab - CheckIt)     */
    if ((spk[t] || spk_open[t] || vfgr[t]) && !box_fg(t)) {
        spk_hw(t, 0);                           /* hinten: stumm         */
        spk_ports(t, 0);
        vdd_bg(t);
    }
    kpit_check(t);                              /* vorn schneller Takt   */
    vga_freeze(t);
    account(t);
    vdd_tk(t);
    if (!(vfl[t] & FL_IF) || sti_sh)
        return;
    if (virq[t]) {                              /* Modul (Sound Blaster) */
        unsigned q;
        for (q = 2; q <= 7; q++) {
            unsigned m = 1 << q;
            if (!(virq[t] & m) || (visr[t] & ((m << 1) - 1)) || (vimr[t] & m))
                continue;
            if (!vec_def(8 + q)) {              /* Real-Mode-Handler     */
                virq[t] &= (unsigned char)~m;
                visr[t] |= (unsigned char)m;
                int_raw(r, t, 8 + q, (unsigned)r->eip);
                return;
            }
            if (!pm_hooked(t, 8 + q))
                virq[t] &= (unsigned char)~m;   /* niemand will ihn      */
        }
    }
    if (alrm_on[t] && (unsigned)get_ticks() - alrm_tk[t] >= 50) {
        unsigned now = (unsigned)rtc_stamp();   /* Weckzeit (INT 1Ah 06h): */
        alrm_tk[t] = (unsigned)get_ticks();     /* je halbe Sekunde pruefen */
        if (alrm_on[t] == 2 && now < alrm[t])
            alrm_on[t] = 1;                     /* Mitternacht vorbei      */
        else if (alrm_on[t] == 1 && now >= alrm[t]) {
            alrm_on[t] = 0;                     /* wie der BIOS-Handler    */
            int_raw(r, t, 0x4A, (unsigned)r->eip);  /* von IRQ 8: INT 4Ah */
            return;
        }
    }
    /* Hat ein DPMI-Programm INT 8 im PM eingehaengt und steht im Real Mode
       nur der Stummel, wartet der Takt auf den PM (wie unter DOSX: die
       PM-Routine kommt zuerst). Sonst schluckte der Stummel jeden Takt,
       der in einen DOS-Aufruf fiel - Windows im Standard-Modus bekam statt
       18,2 nur ~5 Takte je Sekunde, VBESVGA zeichnet den Mauszeiger nur
       im Takt nach (Zeiger ruckelte). */
    if (vt_pend[t] && !(visr[t] & 1) && !(vimr[t] & 1) &&
        !(vec_def(8) && pm_hooked(t, 8)) && t8_ok(t)) {
        vt_pend[t]--;
        visr[t] |= 1;
        int_raw(r, t, 8, (unsigned)r->eip);
        return;
    }
    /* Bit 1: ein Programm hatte INT 9 (Real Mode oder DPMI). Gibt es ihn
       zurueck, liegen seine Tasten auch im Puffer der Sitzung (INT 16h
       kommt aus dem Kernel) - DOOM in einer Box mit FreeCOM: Pfeil hoch
       + Enter aus dem Spiel holten "doom" zurueck, es startete endlos neu */
    if (!vec_def(9) || pm_hooked(t, 9))
        k9_def[t] |= 2;
    else if (k9_def[t] & 2) {
        k9_def[t] &= (unsigned char)~2;
        if (box_fg(t))
            kf_kbd_flush();
    }
    if (vec_def(9))
        k9_def[t] |= 1;
    else if (k9_def[t] & 1) {
        /* INT 9 gerade umgebogen: was vorher im Ring lag, haette auf
           echter Hardware das BIOS laengst verarbeitet (bei uns kommt
           es ueber INT 16h aus dem Kernel). Sonst traf z. B. das
           Loslassen von Enter Diggers Handler, bevor der alten Vektor
           gemerkt hatte. */
        k9_def[t] &= (unsigned char)~1;
        if (!pm_hooked(t, 9))
            kq_t[t] = kq_h[t];
    }
    if (vec_def(9) && !pm_hooked(t, 9) && (box_fg(t) || vio_rkey(box_ses[t], 0) >= 0))
        kb_pump(t);                             /* wie das BIOS: Puffer 41Eh */
    if (!vec_def(9) && key_ready(t)) {
        key_t0[t] = get_ticks();
        vcur[t] = (unsigned char)kq_get(t);
        visr[t] |= 2;
        int_raw(r, t, 9, (unsigned)r->eip);
    }
}

/* aus irq0, wenn er die Box unterbrochen hat (nach preempt) */
void __far v86_tick(struct v86_iret *r)
{
    int t = current;
    if (!ISBOX(t) || !pt_box[t])                /* (auch t < 0)          */
        return;
    if (r->eflags & 0x20000UL) {
        stk_in(r);                              /* schlaeft evtl., daher vor */
        irq_off();                              /* from_tick                 */
    }
    from_tick = 1;                              /* je irq0 hoechstens ein */
    if (r->eflags & 0x20000UL) {                /* Takt (sonst schachteln */
        unsigned long ocs = r->cs, oip = r->eip;
        vme_in(r, t);                           /* nachgeholte Takte, DOS/4GW: */
        inject(r, t);
        if (r->cs == ocs && r->eip == oip)      /* nichts zugestellt:     */
            cb_tick(r, t);                      /* Rueckruf faellig (Maus)? */
        vme_out(r, t);
    } else {                                      /* "transfer stack overflow") */
        pvi_in(r, t);                           /* DPMI-Programm (Ring 3) */
        vga_freeze(t);
        kpit_check(t);
        dp_hwint(r, t);
        pvi_out(r, t);
    }
    from_tick = 0;
}

/* ---- Bildschirm (B800 der Box = Sitzungspuffer) ------------------------- */

#define AL  (*(unsigned char *)&f->eax)
#define AH  (*((unsigned char *)&f->eax + 1))
#define AX  (*(unsigned short *)&f->eax)
#define BL  (*(unsigned char *)&f->ebx)
#define BH  (*((unsigned char *)&f->ebx + 1))
#define BX  (*(unsigned short *)&f->ebx)
#define CL  (*(unsigned char *)&f->ecx)
#define CH  (*((unsigned char *)&f->ecx + 1))
#define CX  (*(unsigned short *)&f->ecx)
#define DL  (*(unsigned char *)&f->edx)
#define DH  (*((unsigned char *)&f->edx + 1))
#define DX  (*(unsigned short *)&f->edx)
#define BP  (*(unsigned short *)&f->ebp)
#define DI  (*(unsigned short *)&f->edi)

static unsigned char crow, ccol;        /* Cursor waehrend eines Dienstes */

static void cur_get(void)
{
    unsigned v = rd16(BDA, 0x50);
    ccol = (unsigned char)v;
    crow = (unsigned char)(v >> 8);
    if (ccol >= COLS) ccol = COLS - 1;
    if (crow >= ROWS) crow = ROWS - 1;
}

/* Cursor der Karte auf Zelle pos; hinter dem Bild (Zeile 25, der uebliche
   Weg, ihn zu verstecken) oder abgeschaltet: keiner. Der BIOS-Cursor 450h
   ist davon getrennt - wer den CRTC selbst stellt, aendert ihn nicht. */
static void cur_hw(int t, unsigned pos)
{
    crt_pos[t] = (unsigned short)pos;
    if (vhide[t] || pos >= ROWS * COLS)
        kf_vio_setcur(box_ses[t], 0xFF, 0);
    else
        kf_vio_setcur(box_ses[t], pos / COLS, pos % COLS);
}

static void cur_put(int t)
{
    wr16(BDA, 0x50, (crow << 8) | ccol);
    cur_hw(t, crow * COLS + ccol);
}

static unsigned vcell(unsigned r, unsigned c)
{
    return rd16(VSEG, (r * COLS + c) * 2);
}

static void vset(unsigned r, unsigned c, unsigned cell)
{
    wr16(VSEG, (r * COLS + c) * 2, cell);
}

/* Fenster r1..r2 x c1..c2 um n Zeilen hoch (up) oder runter, n = 0 oder
   zu gross: leeren */
static void vscroll(int up, unsigned n, unsigned r1, unsigned c1, unsigned r2,
                    unsigned c2, unsigned char attr)
{
    unsigned r, c, h;
    if (r2 >= ROWS) r2 = ROWS - 1;
    if (c2 >= COLS) c2 = COLS - 1;
    if (r1 > r2 || c1 > c2)
        return;
    h = r2 - r1 + 1;
    if (n == 0 || n > h)
        n = h;
    vwin(VSEG);
    for (r = 0; r < h; r++) {
        unsigned dst = up ? r1 + r : r2 - r;
        if (r + n < h)                          /* zeilenweise: Zelle fuer Zelle
                                                   kostete ~25 ms je Zeile DIR */
            far_copy(VWIN, (dst * COLS + c1) * 2,
                     VWIN, ((up ? dst + n : dst - n) * COLS + c1) * 2, (c2 - c1 + 1) * 2);
        else
            for (c = c1; c <= c2; c++)
                vset(dst, c, 0x20 | (attr << 8));
    }
}

static void newline(void)
{
    if (++crow >= ROWS) {
        vscroll(1, 1, 0, 0, ROWS - 1, COLS - 1, (unsigned char)(vcell(ROWS - 1, 0) >> 8));
        crow = ROWS - 1;
    }
}

static void advance(void)
{
    if (++ccol == COLS) {
        ccol = 0;
        newline();
    }
}

/* Zeichen wie BIOS-TTY (Attribut bleibt) */
static void vtty(unsigned char ch)
{
    switch (ch) {
    case 7:
        return;
    case 8:
        if (ccol)
            ccol--;
        return;
    case 10:
        newline();
        return;
    case 13:
        ccol = 0;
        return;
    default:
        vset(crow, ccol, (vcell(crow, ccol) & 0xFF00) | ch);
        advance();
    }
}

/* Attribut-Modusregister Bit 3: 1 = Blinken, 0 = helle Hintergruende */
static void blink_hw(int off)
{
    unsigned char v;
    inb(0x3DA);
    outb(0x3C0, 0x30);                          /* Index 10h, Bild an    */
    v = (unsigned char)inb(0x3C1);
    v = (unsigned char)(off ? v & ~8 : v | 8);
    outb(0x3C0, v);
}

/* Farbe i der Standardpalette im Textmodus (die ersten 64 = EGA-Farben
   rgbRGB, Rest 0), Anteil c (0 rot, 1 gruen, 2 blau) -> 0..63 */
static unsigned char dac_def(unsigned i, int c)
{
    if (i >= 64)
        return 0;
    return (unsigned char)(((i >> (2 - c)) & 1) * 42 + ((i >> (5 - c)) & 1) * 21);
}

static void int10(struct v86_frame *f, int t)
{
    unsigned i, r, c, n;

    cur_get();
    switch (AH) {
    case 0x00:                                  /* Modus                 */
        wr8(BDA, 0x49, AL & 0x7F);
        if ((AL & 0x7F) <= 3 || (AL & 0x7F) == 7) {
            /* Textbild der Box ist immer 80x25: Spalten/Zeilen/Seitengroesse
               neu setzen - ein Grafikmodus ueber das echte BIOS (DOOM: 13h)
               liess 40 Spalten stehen, gebundene Programme (EDIT im Stub)
               zeigten danach nichts */
            wr16(BDA, 0x4A, COLS);
            wr16(BDA, 0x4C, 4096);
            wr8(BDA, 0x84, ROWS - 1);
            wr16(BDA, 0x85, 16);                /* (8 nach 13h)          */
            wr16(BDA, 0x60, 0x0607);            /* Cursor wieder da      */
            vhide[t] = 0;
            if (!(AL & 0x80))
                vscroll(1, 0, 0, 0, ROWS - 1, COLS - 1, 7);
            crow = ccol = 0;
        }
        break;
    case 0x01:                                  /* Cursorform            */
        wr16(BDA, 0x60, CX);
        vhide[t] = (CH & 0x20) != 0;
        cur_hw(t, crt_pos[t]);
        return;
    case 0x02:                                  /* Cursor setzen         */
        if (BH == 0) {
            wr16(BDA, 0x50, DX);
            cur_hw(t, DH * COLS + DL);
        }
        return;
    case 0x03:
        DX = rd16(BDA, 0x50);
        CX = rd16(BDA, 0x60);
        return;
    case 0x05:                                  /* nur Seite 0           */
        break;
    case 0x06: case 0x07:
        vscroll(AH == 6, AL, CH, CL, DH, DL, BH);
        break;
    case 0x08:
        AX = vcell(crow, ccol);
        break;
    case 0x09: case 0x0A:                       /* Zeichen (+Attribut) CX-mal */
        for (i = 0, r = crow, c = ccol; i < CX && r < ROWS; i++) {
            n = AH == 9 ? (BL << 8) | AL : (vcell(r, c) & 0xFF00) | AL;
            vset(r, c, n);
            if (++c == COLS)
                c = 0, r++;
        }
        break;
    case 0x0E:
        vtty(AL);
        break;
    case 0x0F:
        AL = rd8(BDA, 0x49);
        AH = COLS;
        BH = 0;
        break;
    case 0x10:                                  /* 1003h: Blinken/hell   */
        if (AL == 0x03) {
            noblink[t] = BL == 0;
            if (box_ses[t] >= 0 && box_ses[t] == fg)  /* nur auf dem Schirm: */
                blink_hw(noblink[t]);   /* im Fenster gilt redraw beim Wechsel */
        } else if (AL == 0x07) {                /* Attributregister lesen */
            static const unsigned char atr[16] = {  /* Textmodus 03h     */
                0, 1, 2, 3, 4, 5, 0x14, 7, 0x38, 0x39, 0x3A, 0x3B,
                0x3C, 0x3D, 0x3E, 0x3F };
            BH = BL < 16 ? atr[BL] : 0;
        } else if (AL == 0x08)                  /* Rand                  */
            BH = 0;
        else if (AL == 0x15) {                  /* DAC-Farbe lesen       */
            DH = dac_def(BL, 0);
            CH = dac_def(BL, 1);
            CL = dac_def(BL, 2);
        } else if (AL == 0x17) {                /* DAC-Block ES:DX       */
            for (i = 0; i < CX * 3; i++)
                wr8((unsigned)f->r.es, DX + i, dac_def(BX + i / 3, i % 3));
        } else if (AL == 0x1A)                  /* DAC-Seite: Modus 0, 0 */
            BX = 0;
        break;
    case 0x11:
        if (AL == 0x30) {
            CX = 16;
            DL = ROWS - 1;
        }
        break;
    case 0x12:
        if (BL == 0x10) {
            BH = 0;                             /* Farbe                 */
            BL = 3;                             /* 256 KB                */
            CH = 0;                             /* Merkmalsbits          */
            CL = 9;                             /* Schalter: EGA Farbe   */
        }
        break;
    case 0x1C:                                  /* Zustand sichern: nur   */
        if (AL == 0) {                          /* BIOS-Daten (128 Byte)  */
            BX = 2;
        } else if (AL == 1 || AL == 2) {
            for (i = 0; i < 0x1E; i++)
                if (AL == 1)
                    wr8((unsigned)f->r.es, BX + i, rd8(BDA, 0x49 + i));
                else
                    wr8(BDA, 0x49 + i, rd8((unsigned)f->r.es, BX + i));
            for (i = 0; i < 7; i++)
                if (AL == 1)
                    wr8((unsigned)f->r.es, BX + 0x20 + i, rd8(BDA, 0x84 + i));
                else
                    wr8(BDA, 0x84 + i, rd8((unsigned)f->r.es, BX + 0x20 + i));
            if (AL == 2) {
                cur_get();                      /* Cursor aus dem BDA    */
                cur_put(t);
                AL = 0x1C;
                return;
            }
        }
        AL = 0x1C;
        return;
    case 0x13:                                  /* Zeichenkette ES:BP    */
        if (DH >= ROWS || DL >= COLS)
            break;
        r = crow;
        c = ccol;
        crow = DH;
        ccol = DL;
        for (i = 0, n = BP; i < CX; i++) {
            unsigned char ch = rd8((unsigned)f->r.es, n++), a = BL;
            if (AL & 2)
                a = rd8((unsigned)f->r.es, n++);
            if (ch == 7 || ch == 8 || ch == 10 || ch == 13)
                vtty(ch);
            else {
                vset(crow, ccol, (a << 8) | ch);
                advance();
            }
        }
        if (!(AL & 1)) {
            crow = (unsigned char)r;
            ccol = (unsigned char)c;
        }
        break;
    case 0x1A:
        if (AL == 0) {
            AL = 0x1A;
            BX = 0x0008;                        /* VGA Farbe             */
        }
        break;
    case 0x1B:                                  /* Zustand nach ES:DI    */
        if (BX)                                 /* (Lotus Works INSTALL: */
            break;                              /* fehlte -> Modus 7 und */
        {                                       /* Teilung durch 0)      */
            static const unsigned char sft[16] = {      /* bei F000:0880 */
                0xFF, 0xE0, 0x0F, 0, 0, 0, 0, 0x07, 2, 8, 0xFF, 0x0E, 0, 0, 0x3F, 0 };
            unsigned es = (unsigned)f->r.es, di = (unsigned)f->edi;
            cur_put(t);
            for (i = 0; i < 16; i++)
                wr8(VBIOS, 0x880 + i, sft[i]);
            for (i = 0; i < 64; i++)
                wr8(es, di + i, 0);
            wr16(es, di, 0x880);
            wr16(es, di + 2, VBIOS);
            for (i = 0; i < 0x1E; i++)      /* Modus .. aktive Seite: */
                wr8(es, di + 4 + i, rd8(BDA, 0x49 + i));   /* BDA 449h-466h */
            wr16(es, di + 0x1E, rd16(BDA, 0x63));
            wr8(es, di + 0x20, rd8(BDA, 0x65));
            wr8(es, di + 0x21, rd8(BDA, 0x66));
            wr8(es, di + 0x22, (unsigned char)(rd8(BDA, 0x84) + 1));
            wr16(es, di + 0x23, rd16(BDA, 0x85) ? rd16(BDA, 0x85) : 16);
            wr8(es, di + 0x25, 8);              /* VGA Farbe             */
            wr16(es, di + 0x27, 16);            /* Farben                */
            wr8(es, di + 0x29, 8);              /* Seiten                */
            wr8(es, di + 0x2A, 2);              /* 400 Zeilen            */
            wr8(es, di + 0x2D, 0x20);           /* Blinken an            */
            wr8(es, di + 0x31, 3);              /* 256 KB                */
            AL = 0x1B;
        }
        return;
    }
    if (AH == 0x00 || AH == 0x0E || AH == 0x13) /* die uebrigen lassen den */
        cur_put(t);                             /* Cursor, wo er ist     */
}

/* Leerlauf wie IDLE_SENSITIVITY bei OS/2 (0-100, Vorgabe 75, 100 = aus):
   leere Tastaturabfrage, Uhr lesen (INT 1Ah 00h), Ruecklauf (3DAh) zaehlen
   je Kerneltakt; mehr als sens/4 + 1 davon -> bis zum naechsten Takt
   schlafen. Dazu zaehlen auch Port 64h ohne Taste, INT 1Ah 02h und INT 33h
   0003h ohne Bewegung (22.12.2026). Ohne INI-Wert nicht bei Spielen mit
   eigenem Takt (pit_rl) im Vordergrund - Digger fragt in seiner Warte-
   schleife staendig ab und lief langsamer. Hinten gilt es auch fuer sie:
   dort laeuft der Zeitgeber ohnehin nur mit den 100 Hz des Kernels.
   Der 386 schafft je Takt weniger Abfragen (86Box, 386DX/40: INT 21h 0Bh
   15, dazu INT 21h 2Ch 5) - dort gilt ein Drittel: sens/12 + 1. In beiden
   Faellen geht dann rund 40 % der Zeit in die Abfragen. */
/* Hat die Box seit dem letzten v86_poll in den Textbildschirm geschrieben?
   (Dirty-Bit von B8/B9; v86_poll loescht es) */
static int scr_written(int t)
{
    unsigned short w[8];
    unsigned long e;

    if (!pt_box[t] || vga_raw[t])
        return 0;
    win_save(w);
    scratch_map(PG_LIN(pt_box[t]), 4095);
    e = get32(SCRATCH, 0xB8) | get32(SCRATCH, 0xB9);
    win_restore(w);
    return (e & PTE_D) != 0;
}

/* vid: Abfrage des Strahlruecklaufs (3DAh/3BAh) - wer dabei in den
   Bildschirm schreibt (NC, Programme gegen CGA-Schnee), wartet nicht */
static void idle_poll(int t, int vid)
{
    unsigned sens = idle_sens[t] ? idle_sens[t] - 1u : 75u;
    unsigned char tk;
    if (sens >= 100 || (!idle_sens[t] && pit_rl[t] && box_fg(t)))
        return;
    tk = (unsigned char)get_ticks();
    if (tk != idle_tk[t]) {
        idle_tk[t] = tk;
        idle_n[t] = 0;
    }
    if (++idle_n[t] >= (cpu_486 ? sens >> 2 : sens / 12) + 1) {
        idle_n[t] = 0;
        if (vid && scr_written(t))
            return;
        kf_box_ctl(BOX_SLEEP, 1);
    }
}

/* ---- Dienste ------------------------------------------------------------ */

static unsigned char svc_cf, svc_zf;    /* 0xFF = unveraendert          */

/* PCI-Konfiguration ueber CF8h/CFCh (Mechanismus 1), nur lesend - PCI-
   Video-BIOSe lesen so ihre BARs */
static unsigned long pci_cfg[NBOX];

static unsigned long pci_pin(int t, unsigned p)
{
    if (p < 0xCFC)
        return pci_cfg[t] >> ((p - 0xCF8) * 8);
    if (!(pci_cfg[t] & 0x80000000UL))
        return 0xFFFFFFFFUL;
    return pci_read((unsigned)(pci_cfg[t] >> 8), (unsigned)pci_cfg[t] & 0xFC) >>
           ((p - 0xCFC) * 8);
}

/* Taste: warten (wait = 1) oder nachsehen; -> Zeichen | Scancode << 8,
   -1 = keine */
/* Tastaturpuffer der Box im BIOS-Datenbereich (41Ah Kopf, 41Ch Ende,
   Grenzen 480h/482h): dort legt INT 16h AH=05h Tasten ab - Lotus Works
   INSTALL schreibt eine hinein und wartet, bis AH=11h sie meldet */
static unsigned kb_lo(void)
{
    unsigned a = rd16(BDA, 0x80), b = rd16(BDA, 0x82);
    return a >= 0x1E && b > a + 2 && b <= 0x100 ? a : 0x1E;
}

static unsigned kb_hi(void)
{
    unsigned a = rd16(BDA, 0x80), b = rd16(BDA, 0x82);
    return a >= 0x1E && b > a + 2 && b <= 0x100 ? b : 0x3E;
}

static unsigned kb_next(unsigned p)
{
    p += 2;
    return p >= kb_hi() ? kb_lo() : p;
}

/* Taste fuer die Box: aus der Ferne (VW_KEY) oder von der Tastatur, wenn
   sie die Tasten hat; -1 = keine */
static int bkey(int t, int take)
{
    int k = vio_rkey(box_ses[t], take);
    if (k < 0 && kfg == box_ses[t])
        k = take ? kf_kbd_get() : kf_kbd_peek();
    return k;
}

/* Getippte Tasten in den Puffer der Box legen, wie der INT 9 des BIOS -
   Programme lesen ihn auch direkt (Lotus Works INSTALL fragt nur INT 16h
   AH=02 und schaut in 41Ah/41Ch). INT 16h nimmt sie von dort (key). */
static void kb_pump(int t)
{
    unsigned i;
    int k;
    for (;;) {
        i = rd16(BDA, 0x1C);
        if (i < kb_lo() || i >= kb_hi() || rd16(BDA, 0x1A) < kb_lo() ||
            rd16(BDA, 0x1A) >= kb_hi()) {
            wr16(BDA, 0x1A, kb_lo());           /* zerstoert: leeren      */
            wr16(BDA, 0x1C, i = kb_lo());
        }
        if (kb_next(i) == rd16(BDA, 0x1A) || (k = bkey(t, 0)) < 0)
            return;
        k = bkey(t, 1);
        if ((k & 0xFF) == 0xE0 && ((unsigned)k >> 8 < 0x47 || (unsigned)k >> 8 > 0x53))
            k = 0xE0;                           /* wie key()              */
        wr16(BDA, i, (unsigned)k);
        wr16(BDA, 0x1C, kb_next(i));
    }
}

static long key(int t, int wait)       /* -1L: keine Taste (FFFFh ist eine) */
{
    int k;
    unsigned h;
    for (;;) {
        h = rd16(BDA, 0x1A);
        if (h != rd16(BDA, 0x1C) && h >= kb_lo() && h < kb_hi()) {
            k = (int)rd16(BDA, h);      /* abgelegte Taste zuerst         */
            if (wait)
                wr16(BDA, 0x1A, kb_next(h));
            return (long)(unsigned)k;
        }
        k = bkey(t, wait != 0);
        if (k >= 0) {
            if ((k & 0xFF) == 0xE0 && ((unsigned)k >> 8 < 0x47 || (unsigned)k >> 8 > 0x53))
                k = 0xE0;               /* Buchstabe E0h (852: Ó) wie Alt+224:
                                           AH = 0, sonst gilt er als graue Taste */
            return k;
        }
        if (!wait)
            return -1L;
        kf_box_ctl(BOX_SLEEP, 1);
        account(t);                     /* Takt im BIOS-Datenbereich     */
        if (wait == 2 && (virq[t] || vtk[t]))
            return -2L;                 /* Modul will in die Box (IRQ)   */
    }
}

static unsigned bcd(unsigned v)
{
    return ((v / 10) << 4) | (v % 10);
}
static unsigned ubcd(unsigned v)
{
    return (v >> 4) * 10 + (v & 15);
}

static void out_ch(int t, unsigned char ch)
{
    cur_get();
    vtty(ch);
    cur_put(t);
    (void)t;
}

/* INT 13h: Laufwerk 0 ist das Startabbild (nur lesen), sonst nichts */
/* INT 13h 08h fuer A:/B: von AT-DOS (ohne Startabbild bzw. B:): Art aus
   CMOS 10h, Geometrie nach Art, DL = Zahl der Laufwerke (MSD) */
static void flop_geo(struct v86_frame *f)
{
    static const unsigned char cyl[6] = { 39, 79, 79, 79, 79, 79 };
    static const unsigned char spt[6] = { 9, 15, 9, 18, 36, 36 };
    unsigned m = kf_box_ctl(BOX_DRIVES, 0), ty, fl;
    unsigned d = DL;
    fl = irq_off();
    outb(0x70, 0x10);
    ty = inb(0x71);
    irq_restore(fl);
    ty = d ? ty & 15 : ty >> 4;
    if (!(m & (1u << d)) || ty == 0 || ty > 6) {
        AH = 1;
        svc_cf = 1;
        return;
    }
    BL = (unsigned char)ty;
    CH = cyl[ty - 1];
    CL = spt[ty - 1];
    DH = 1;
    DL = (m & 2) ? 2 : 1;
    f->r.es = VBIOS;
    DI = DPT_OFF;
    AX = 0;
    svc_cf = 0;
}

static void int13x(struct v86_frame *f, int t)
{
    unsigned i, n, c, h, sct, lba, cyl;
    unsigned long lin;

    if (AH == 0x01) {                           /* letzter Status        */
        AH = rd8(BDA, 0x41);
        AL = 0;
        svc_cf = AH != 0;
        return;
    }
    if (AH == 0x08 && DL < 2 && (DL != 0 || !img_secs[t])) {
        flop_geo(f);                            /* Laufwerke von AT-DOS  */
        return;
    }
    if (!img_secs[t] || DL != 0) {
        if (AH == 0x08)                         /* Zahl der Platten: 0   */
            CX = DX = 0;
        AH = DL >= 0x80 && AH == 0x15 ? 0 : 1;  /* keine Platte         */
        svc_cf = 1;
        return;
    }
    switch (AH) {
    case 0x00: case 0x0D:                       /* Reset                 */
        AH = 0;
        svc_cf = 0;
        return;
    case 0x02: case 0x04:                       /* lesen / pruefen       */
        cyl = CH | ((CL & 0xC0) << 2);
        sct = CL & 0x3F;
        h = DH;
        n = AL;
        if (sct == 0 || sct > img_spt[t] || h >= img_heads[t]) {
            AH = 4;
            svc_cf = 1;
            return;
        }
        lba = (cyl * img_heads[t] + h) * img_spt[t] + sct - 1;
        lin = ((unsigned long)(unsigned)f->r.es << 4) + BX;
        for (i = 0; i < n; i++, lba++, lin += 512) {
            if (lba >= img_secs[t] || kf_box_ctl(BOX_READ, lba)) {
                AX = (unsigned)(0x0400 | i);    /* Sektor nicht gefunden */
                svc_cf = 1;
                return;
            }
            if (AH == 0x02) {                   /* (VWIN erst nach dem   */
                vwin((unsigned)(lin >> 4));     /* Lesen: es kann schlafen) */
                far_copy(VWIN, (unsigned)lin & 15, KDATA, (unsigned)box_sec, 512);
            }
        }
        AH = 0;
        AL = (unsigned char)n;
        svc_cf = 0;
        return;
    case 0x03: case 0x05:                       /* schreibgeschuetzt     */
        AH = 3;
        svc_cf = 1;
        return;
    case 0x08:                                  /* Geometrie             */
        c = img_secs[t] / (img_spt[t] * img_heads[t]) - 1;
        BL = img_secs[t] <= 720 ? 1 : img_secs[t] <= 1440 ? 3 :
             img_secs[t] <= 2400 ? 2 : 4;
        CH = (unsigned char)c;
        CL = (unsigned char)(img_spt[t] | ((c >> 2) & 0xC0));
        DH = (unsigned char)(img_heads[t] - 1);
        DL = (kf_box_ctl(BOX_DRIVES, 0) & 2) ? 2 : 1;
        f->r.es = VBIOS;
        DI = DPT_OFF;
        AX = 0;
        svc_cf = 0;
        return;
    case 0x15:                                  /* Diskette ohne Wechsel- */
        AH = 1;                                 /* leitung               */
        svc_cf = 0;
        return;
    case 0x16:                                  /* nicht gewechselt      */
        AH = 0;
        svc_cf = 0;
        return;
    case 0x17: case 0x18:
        AH = 0;
        svc_cf = 0;
        return;
    }
    AH = 1;
    svc_cf = 1;
}

static void int13(struct v86_frame *f, int t)
{
    unsigned fn = AH;
    int13x(f, t);
    if (fn != 0x01 && fn != 0x08 && fn != 0x15)
        wr8(BDA, 0x41, AH);                     /* Status fuer 01h       */
}

static int a20_set(int t, int on);
static unsigned char a20_on[NBOX];

/* Interrupt n an die Module (vdd.c): Register der Box hin und zurueck
   -> 0 erledigt */
static int vdd_svc_int(int n, struct v86_frame *f, int t)
{
    struct vdd_call c;
    c.ax = AX; c.bx = BX; c.cx = CX; c.dx = DX;
    c.si = (unsigned short)f->esi; c.di = DI;
    c.ds = (unsigned short)f->r.ds; c.es = (unsigned short)f->r.es;
    c.flags = (unsigned short)f->r.eflags;
    c.cs = (unsigned short)f->r.cs; c.ip = (unsigned short)f->r.eip;
    c.ss = (unsigned short)f->r.ss; c.sp = (unsigned short)f->r.esp;
    c.val = (unsigned short)pm_esbad(t, (unsigned)f->r.es);
    if (vdd_int(t, n, &c) == VDD_NOTMINE)
        return 1;
    f->r.cs = c.cs; f->r.eip = c.ip;            /* (EMS 55h/56h)         */
    f->r.ss = c.ss; f->r.esp = (f->r.esp & 0xFFFF0000UL) | c.sp;
    AX = c.ax; BX = c.bx; CX = c.cx; DX = c.dx;
    *(unsigned short *)&f->esi = c.si; DI = c.di;
    f->r.ds = c.ds; f->r.es = c.es;
    *(unsigned short *)&f->r.eflags = (unsigned short)
        (((unsigned short)f->r.eflags & ~0x8D5u) | (c.flags & 0x8D5u));
    return 0;
}

/* Messung Windows 3.1 in der Box (vorlaeufig): INT 2Fh AH=16h und jedes
   INT 67h (EMS, VCPI DEh) ins DMESG, hoechstens WTR_MAX Zeilen je
   Box. '>' = Aufruf, '<' = Ergebnis. */
#define WTR_MAX 64
static char *hx2(char *o, unsigned v);

static int wtr_want(unsigned n, struct v86_frame *f)
{
    if (n == 0x2F)
        return AH == 0x16 && AX != 0x1680;
    if (n == 0x67)
        return 1;
    return 0;
}

static void wtrace(struct v86_frame *f, int t, unsigned n, char tag,
                   unsigned cs, unsigned ip)
{
    char m[64], *o = m;
    if (wtr_n[t] >= WTR_MAX)
        return;
    wtr_n[t]++;
    *o++ = 'W'; *o++ = 'I'; *o++ = 'N'; *o++ = ' '; *o++ = tag;
    o = hx2(o, n); *o++ = ' ';
    o = hx2(hx2(o, AH), AL); *o++ = ' ';
    o = hx2(hx2(o, BH), BL); *o++ = ' ';
    o = hx2(hx2(o, CH), CL); *o++ = ' ';
    o = hx2(hx2(o, DH), DL);
    if (tag == '>') {
        *o++ = ' ';
        o = hx2(hx2(o, cs >> 8), cs); *o++ = ':';
        o = hx2(hx2(o, ip >> 8), ip);
    } else {
        *o++ = ' '; *o++ = 'E'; *o++ = 'S'; *o++ = ':'; *o++ = 'D'; *o++ = 'I';
        *o++ = ' ';
        o = hx2(hx2(o, (unsigned)f->r.es >> 8), (unsigned)f->r.es); *o++ = ':';
        o = hx2(hx2(o, DI >> 8), DI);
    }
    *o++ = '\n';
    klog(KDATA, (unsigned)m, (unsigned)(o - m));
}

/* INT 16h 00h wartet im Monitor; hat ein Modul einen IRQ fuer die Box
   (VNE2000: MS Client wartete auf die Kennworteingabe und beantwortete
   kein ARP mehr), kehrt es zurueck und der INT kommt danach noch einmal */
static unsigned char svc_redo;
static void svc(int n, struct v86_frame *f, int t)
{
    unsigned i, off;
    unsigned long st;
    int k;

    switch (n) {
    case 0x08:                                  /* Takt (umgebogen, verkettet) */
        bda_ticks(1);
        visr[t] &= ~1;
        break;
    case 0x09:                                  /* Tastatur (verkettet)  */
        /* wie das BIOS: 0496h Bit 1 = letzter Code war E0 (graue Taste),
           Bit 4 = erweiterte Tastatur */
        wr8(BDA, 0x96, (unsigned char)((rd8(BDA, 0x96) & ~2) | 0x10 |
                                       (vcur[t] == 0xE0 ? 2 : 0)));
        visr[t] &= ~2;                          /* wie das BIOS: Taste in */
        kb_pump(t);                             /* den Puffer 41Eh (Lotus
                                                   Works INSTALL kettet)  */
        break;
    case 0x0D:                                  /* IRQ 5/7 ohne Handler: */
        visr[t] &= ~0x20;                       /* quittieren            */
        break;
    case 0x0F:
        visr[t] &= ~0x80;
        break;
    case 0x10:
        int10(f, t);
        break;
    case 0x11:
        AX = rd16(BDA, 0x10);
        break;
    case 0x12:
        AX = rd16(BDA, 0x13);
        break;
    case 0x13:                                  /* Diskette = Startabbild */
        int13(f, t);
        break;
    case 0x15:
        if (AH == 0x86) {                       /* warten CX:DX us       */
            kf_box_ctl(BOX_SLEEP, CX * 7 + DX / 10000 + 1);
            svc_cf = 0;
        } else if (AH == 0x84 && DX <= 1) {     /* Joystick: Tasten bzw.  */
            unsigned ja[4], jb;                 /* Achsen (in us statt    */
            jb = box_fg(t) ? joy_read(ja) : 0xFF;   /* BIOS-Schleifen)    */
            if (!box_fg(t))
                ja[0] = ja[1] = ja[2] = ja[3] = 0;
            if (DX == 0)
                AL = (unsigned char)(jb & 0xF0);
            else {
                AX = ja[0]; BX = ja[1]; CX = ja[2]; DX = ja[3];
            }
            svc_cf = 0;
        } else if (AH == 0x88) {                /* erweiterter Speicher  */
            AX = 0;
            svc_cf = 0;
        } else if (AH == 0xC0) {                /* Konfigurationstabelle */
            i = rd16(VBIOS, 0xE6F5);            /* die des echten BIOS (feste */
            if (i >= 8 && i <= 16 &&            /* Stelle E6F5h, Seite FE = */
                rd8(VBIOS, 0xE6F7) == rd8(VBIOS, 0xFFFE)) {  /* ROM 1:1):  */
                for (k = 2; k < 10; k++)        /* Modell, Untermodell, Re-  */
                    wr8(VBIOS, CFG_OFF + k, rd8(VBIOS, 0xE6F5 + k));  /* vision */
                wr8(VBIOS, CFG_OFF + 5,         /* ohne EBDA und INT 15h 4Fh */
                    (unsigned char)(rd8(VBIOS, CFG_OFF + 5) & ~0x14)); /* aus INT 9 */
            }
            f->r.es = VBIOS;
            BX = CFG_OFF;
            AH = 0;
            svc_cf = 0;
        } else if (AH == 0xC2) {                /* PS/2-Zeigegeraet: Modul */
            if (vdd_svc_int(0x15, f, t)) {      /* (VMOUSE.SYS)          */
                AH = 0x86;
                svc_cf = 1;
            } else
                svc_cf = (unsigned char)(f->r.eflags & 1);
        } else if (AH == 0x90 || AH == 0x91) {  /* Geraet beschaeftigt/  */
            AH = 0;                             /* fertig: nichts zu tun */
            svc_cf = 0;
        } else if (AH == 0x24 && AL <= 3) {     /* A20 (wie ueber XMS)   */
            if (AL < 2)
                a20_set(t, AL);
            else if (AL == 2)
                AL = a20_on[t];
            else
                BX = 0;                         /* weder 8042 noch 92h   */
            AH = 0;
            svc_cf = 0;
        } else if (AH != 0x4F) {
            AH = 0x86;
            svc_cf = 1;
        }
        break;
    case 0x16:                                  /* Tastatur              */
        if (AH == 0x00 || AH == 0x10) {
            long kk = key(t, 2);
            if (kk == -2L) {                    /* wie das BIOS mit STI: */
                svc_redo = 1;                   /* IRQ der Module (Netz-  */
                break;                          /* karte) zustellen, dann */
            }                                   /* noch einmal warten     */
            i = AH;
            AX = (unsigned)kk;
            if (i == 0 && AL == 0xE0 && AH >= 0x47 && AH <= 0x53)
                AL = 0;                         /* graue Tasten wie AT-BIOS 00h */
        } else if (AH == 0x01 || AH == 0x11) {
            long kk = key(t, 0);
            svc_zf = kk < 0;
            if (kk >= 0) {
                if (AH == 0x01 && (kk & 0xFF) == 0xE0 && kk >= 0x4700)
                    kk &= 0xFF00;       /* graue Tasten wie bei 00h      */
                AX = (unsigned)kk;
                idle_n[t] = 0;
            } else
                idle_poll(t, 0);                /* fragt nur ab          */
        } else if (AH == 0x02 || AH == 0x12) {
            k = bios_shift();
            AL = (unsigned char)k;
            if (AH == 0x12)
                AH = (unsigned char)(k >> 8);
        }
        else if (AH == 0x09)                    /* Faehigkeiten: 0305h,  */
            AL = 0x3C;                          /* 0306h, 0Ah, 1xh       */
        else if (AH == 0x0A)                    /* Tastaturkennung MF2   */
            BX = 0x41AB;
        else if (AX == 0x0305 && box_fg(t))     /* Wiederholrate setzen  */
            kf_kbd_rate(((BH & 3) << 5) | (BL & 0x1F));   /* (MODE)    */
        else if (AX == 0x0306) {                /* Wiederholrate abfragen */
            k = kf_kbd_rate(0xFFFFu);
            BX = ((k & 0x60) << 3) | (k & 0x1F);
        }
        else if (AH == 0x05) {                  /* Taste CX ablegen      */
            i = rd16(BDA, 0x1C);
            if (i < kb_lo() || i >= kb_hi())
                i = kb_lo(), wr16(BDA, 0x1A, i);
            if (kb_next(i) == rd16(BDA, 0x1A))
                AL = 1;                         /* Puffer voll           */
            else {
                wr16(BDA, i, CX);
                wr16(BDA, 0x1C, kb_next(i));
                AL = 0;
            }
        }
        break;
    case 0x14: case 0x17:                       /* COM/LPT: Modul VCOM.SYS */
        if (vdd_svc_int(n, f, t) && (n == 0x14 ||
                (DX < 3 && rd16(BDA, 8 + 2 * DX))))
            AH = n == 0x17 ? 0x30 : 0x80;       /* ohne Modul: kein Port;
                       LPT ohne Adresse: AH bleibt wie beim BIOS          */
        break;
    case 0x18: case 0x19:                       /* kein BASIC, kein Neustart */
    case 0x20:
        kf_box_ctl(BOX_EXIT, 0);
        break;
    case 0x1A:                                  /* Uhr                   */
        if (AH == 0xB1) {                       /* PCI-BIOS (Video-BIOS) */
            svc_cf = (unsigned char)pci_svc(f);
            break;
        }
        if (AH == 0x00 || AH == 0x02)
            idle_poll(t, 0);                    /* Warteschleife?        */
        st = rtc_stamp();
        if (AH == 0x00) {
            DX = rd16(BDA, 0x6C);
            CX = rd16(BDA, 0x6E);
            AL = rd8(BDA, 0x70);
            wr8(BDA, 0x70, 0);
        } else if (AH == 0x01) {
            wr16(BDA, 0x6C, DX);
            wr16(BDA, 0x6E, CX);
        } else if (AH == 0x02) {
            i = (unsigned)st;
            CH = (unsigned char)bcd(i >> 11);
            CL = (unsigned char)bcd((i >> 5) & 63);
            DH = (unsigned char)bcd((i & 31) << 1);
            DL = 0;
            svc_cf = 0;
        } else if (AH == 0x06) {                /* Weckzeit setzen: INT 4Ah */
            if (alrm_on[t]) {                   /* zur Zeit (inject)       */
                svc_cf = 1;                     /* schon gesetzt: CF       */
                break;
            }
            alrm[t] = (ubcd(CH) << 11) | (ubcd(CL) << 5) | (ubcd(DH) >> 1);
            alrm_on[t] = alrm[t] <= (unsigned)st ? 2 : 1;
            alrm_tk[t] = (unsigned)get_ticks();
            svc_cf = 0;
        } else if (AH == 0x07) {                /* Weckzeit loeschen       */
            alrm_on[t] = 0;
            svc_cf = 0;
        } else if (AH == 0x04) {
            i = (unsigned)(st >> 16);
            k = 1980 + (i >> 9);
            CH = (unsigned char)bcd(k / 100);
            CL = (unsigned char)bcd(k % 100);
            DH = (unsigned char)bcd((i >> 5) & 15);
            DL = (unsigned char)bcd(i & 31);
            svc_cf = 0;
        }
        break;
    case 0x21:                                  /* DOS (bis Stufe 3: Auszug) */
        switch (AH) {
        case 0x01:
            AL = (unsigned char)key(t, 1);
            out_ch(t, AL);
            break;
        case 0x02:
            out_ch(t, DL);
            break;
        case 0x06:
            if (DL != 0xFF)
                out_ch(t, DL);
            else {
                svc_zf = key(t, 0) < 0;
                AL = svc_zf ? 0 : (unsigned char)key(t, 1);
            }
            break;
        case 0x07: case 0x08:
            AL = (unsigned char)key(t, 1);
            break;
        case 0x09:                              /* Text bis '$'          */
            cur_get();
            for (off = DX, i = 0; i < 0xFFFF; i++, off++) {
                unsigned char ch = rd8((unsigned)f->r.ds, off);
                if (ch == '$')
                    break;
                vtty(ch);
            }
            cur_put(t);
            break;
        case 0x0B:
            AL = key(t, 0) < 0 ? 0 : 0xFF;
            break;
        case 0x25:                              /* Vektor setzen         */
            wr16(0, AL * 4, DX);
            wr16(0, AL * 4 + 2, (unsigned)f->r.ds);
            break;
        case 0x2A:                              /* Datum                 */
            st = rtc_stamp();
            i = (unsigned)(st >> 16);
            CX = 1980 + (i >> 9);
            DH = (unsigned char)((i >> 5) & 15);
            DL = (unsigned char)(i & 31);
            AL = 0;
            break;
        case 0x2C:                              /* Uhrzeit               */
            st = rtc_stamp();
            i = (unsigned)st;
            CH = (unsigned char)(i >> 11);
            CL = (unsigned char)((i >> 5) & 63);
            DH = (unsigned char)((i & 31) << 1);
            DL = 0;
            break;
        case 0x30:                              /* Version 6.00          */
            AX = 0x0006;
            BX = 0;
            CX = 0;
            break;
        case 0x35:                              /* Vektor holen          */
            BX = rd16(0, AL * 4);
            f->r.es = rd16(0, AL * 4 + 2);
            break;
        case 0x40:                              /* Schreiben (1/2)       */
            if (BX == 1 || BX == 2) {
                cur_get();
                for (i = 0, off = DX; i < CX; i++, off++)
                    vtty(rd8((unsigned)f->r.ds, off));
                cur_put(t);
                AX = CX;
                svc_cf = 0;
            } else {
                AX = 6;                         /* ungueltiges Handle    */
                svc_cf = 1;
            }
            break;
        case 0x4C:
            kf_box_ctl(BOX_EXIT, AL);
            break;
        default:
            AL = 0;
            break;
        }
        break;
    case 0x33:                                  /* Maus: VMOUSE.SYS      */
        k = AX;
        vdd_svc_int(0x33, f, t);
        if (k == 3) {                           /* Maus abfragen: ohne   */
            i = (CX ^ (CX >> 7) ^ (DX << 3) ^ (BX << 6)) & 0xFF;
            if (i == idle_ms[t])                /* Bewegung Leerlauf     */
                idle_poll(t, 1);
            else {
                idle_ms[t] = i;
                idle_n[t] = 0;
            }
        }
        break;
    case 0x28:                                  /* DOS wartet: abgeben   */
        kf_box_ctl(BOX_SLEEP, 1);
        break;
    case 0x67:                                  /* EMS: VEMS.SYS         */
        k = wtr_want(0x67, f);
        if (k)
            wtrace(f, t, 0x67, '>', rd16(f->r.ss, (unsigned)f->r.esp + 2),
                   rd16(f->r.ss, (unsigned)f->r.esp));
        if (vdd_svc_int(0x67, f, t))
            AH = 0x80;                          /* kein EMS              */
        if (k)
            wtrace(f, t, 0x67, '<', 0, 0);
        break;
    case 0x29:                                  /* schnelle Ausgabe      */
        out_ch(t, AL);
        break;
    case 0x2F:
        if (wtr_want(0x2F, f))
            wtrace(f, t, 0x2F, '>', rd16(f->r.ss, (unsigned)f->r.esp + 2),
                   rd16(f->r.ss, (unsigned)f->r.esp));
        if (AX == 0x1680) {                     /* Zeitscheibe abgeben   */
            kf_box_ctl(BOX_SLEEP, 1);
            AL = 0;
        } else
            mon2f(f);                           /* 1687h am Ende der Kette */
        break;
    case 0xE0:                                  /* Box-Schnittstelle     */
        if (AH == 0x00) {                       /* Befehlszeile -> ES:DI */
            const char __far *a;
            v2f0[t] = rd32v(0, 0x2F * 4);       /* INT 2Fh beim Start: hat ein
                                                   Programm 1687h eingehaengt
                                                   (WINLDR), geht die Abfrage
                                                   durch die Kette */
            for (i = 0; i < sizeof(hwvec); i++)  /* Vektoren merken    */
                ivt_save[t][i] = ((unsigned long)rd16(0, hwvec[i] * 4 + 2) << 16) |
                                 rd16(0, hwvec[i] * 4);
            cb_prog(t);                         /* Rueckrufe, Maus (Module) */
            a = (const char __far *)MK_FP(TD_SEL(t), TD_ARGS);
            for (i = 0; a[i] && i < 120; i++)
                wr8((unsigned)f->r.es, DI + i, a[i]);
            CX = i;
        } else if (AH == 0x01)
            kf_box_ctl(BOX_EXIT, AL);
        else if (AH == 0x1B) {                  /* INT 2Fh DX nachbilden */
            AX = DX;                            /* (BOXSHELL, VME)       */
            if (wtr_want(0x2F, f))
                wtrace(f, t, 0x2F, 'B', 0, 0);
            svc_zf = mon2f(f);
        } else if (AH == 0x1C)                  /* BOXSHELL haengt in 2Fh */
            b2f[t] = 1;
        else if (AH == 0x30)                    /* DEM-Auftrag (ATDOSCM)  */
            redir_cm(f, t);
        else if (AH == 0x23) {                  /* FAPI_NET aus dem Stub  */
            if (CX == 0xFFFF)                   /* (gebundene Programme): */
                AX = kf_box_fapi(FAPI_CLOSE, KDATA, DX, 0, 0);  /* Socket zu */
            else {                              /* CX Unterfunktion, ES:DI */
                lwin(RWIN_IDX(t), (unsigned long)(unsigned)f->r.es << 4);
                AX = net_fapi(RWIN_SEL(t), CX, DI, DX);  /* Block, DX Groesse; */
            }                                   /* Puffer darin relativ zu ES */
        }
        else if (AH == 0x31) {                  /* eigener Kern: AL 1 =   */
            if (AL == 1)                        /* melden, 0 = fragen     */
                box_cm[t] = 1;
            if (box_cm[t])
                AX = 0x4D43;                    /* 'CM'                   */
        }
        else if (AH == 0x21)                    /* Laufwerk AL wie lokal  */
            svc_cf = redir_dinfo(f, t) != 0;    /* (IOCTL, BOXSHELL)      */
        else if (AH == 0x20) {                  /* MSCDEX (INT 2Fh 15xxh) */
            k = mscdex(f, t);
            svc_zf = k >= 0;
            if (k >= 0)
                svc_cf = k > 0;
        }
        else if (AH == 0x10) {                  /* Redirector (BOXSHELL) */
            k = redir(f, t);
            svc_zf = k >= 0;                    /* ZF: erledigt          */
            if (k > 0) {
                AX = (unsigned)k;
                svc_cf = 1;
            } else if (k == 0)
                svc_cf = 0;
        } else if (AH == 0x1D) {                /* umgeleitete Handles   */
            AL = (unsigned char)kf_box_ctl(BOX_STDRED, 0);
        }
        else if (AH == 0x1E)                    /* Handle AL lesen/schreiben */
            AX = redir_std(t, AL < 3 ? AL : 1, (unsigned)f->r.es, DI, CX);
        else if (AH == 0x22) {                  /* Name des Abbilds ohne */
            extern char box_iname[][13];        /* .IMG nach ES:DI (Werk- */
            for (i = 0; box_iname[t][i] && box_iname[t][i] != '.'; i++)  /* zeuge */
                wr8((unsigned)f->r.es, DI + i, box_iname[t][i]);  /* des DOS) */
            wr8((unsigned)f->r.es, DI + i, 0);
        }
        else if (AH == 0x13)                    /* Startlaufwerk (0 = A:), */
            AX = (unsigned)kf_box_ctl(BOX_SYSDRV, 0) & 0xFF |   /* AH 1 = */
                 (unsigned)boot_f5 << 8;                     /* Notstart */
        else if (AH == 0x17) {                  /* EMS-Grenze (BX KB, DOSBOX.INI) */
            unsigned pg = BX >> 4;
            ems_lim[t] = (pg > 2048 ? 2048 : pg) + 1;   /* bis 32 MB */
        } else if (AH == 0x32) {                /* BOXINI= des Aufrufers: */
            unsigned n2 = box_envini(t, pf_buf, 400);   /* Zeilen nach   */
            for (i = 0; i <= n2; i++)           /* ES:DI, AX = Laenge    */
                wr8((unsigned)f->r.es, DI + i, pf_buf[i]);
            AX = n2;
        } else if (AH == 0x33 || AH == 0x34)    /* USB, Kernelmeldungen   */
            redir_diag(f, t);
        else if (AH == 0x18)                  /* Hilfen an (BL Bits 0-2) */
            box_hk[t] = (unsigned char)((~BX & 15) | (BX & (HK_ADLIB | HK_HWT)) |
                                        (BX & 64 ? 0 : HK_NOSHR));
        else if (AH == 0x25)                    /* DPMI_MEMORY_LIMIT in MB + 1 */
            dp_lim[t] = BX > 1025 ? 0xFFFF : BX;    /* (BOXSHELL, DOSBOX.INI) */
        else if (AH == 0x26) {                  /* WINLDR: Vorgabe fuer   */
            if (!dp_lim[t])                     /* Windows 64 MB (mit 100 MB */
                dp_lim[t] = 65;                 /* und mehr wird es nach  */
        }                                       /* DOS-Eingabeaufforderungen
                                                   langsam, auch unter MS-DOS) */
        else if (AH == 0x19)                    /* IDLE_SENSITIVITY + 1 (0 = Vorgabe) */
            idle_sens[t] = (unsigned char)(BX > 101 ? 101 : BX);
        else if (AH == 0x16) {                  /* XMS-Grenze (BX KB, DOSBOX.INI) */
            unsigned pg = BX >> 2;
            xms_lim[t] = (pg > 0x4000 - 0x110 ? 0x4000 - 0x110 : pg) + 1;  /* bis 63.424 KB */
            xms_snap[t] = 0;                    /* BOXSHELL liest gleich CMOS */
        } else if (AH == 0x15) {                /* Programm fertig (AL):  */
            for (i = 0; i < sizeof(hwvec); i++) {   /* Haken zuruecknehmen */
                wr16(0, hwvec[i] * 4, (unsigned)ivt_save[t][i]);
                wr16(0, hwvec[i] * 4 + 2, (unsigned)(ivt_save[t][i] >> 16));
            }
            visr[t] = vimr[t] = 0;              /* PIC wie neu            */
            vt_pend[t] = 0;
            kq_h[t] = kq_t[t] = 0;
            kf_box_ctl(BOX_PARK, AL);           /* parken oder beenden    */
        }
        else if (AH == 0x14) {                  /* Verzeichnis des Aufrufers */
            static char cd[132];                /* "C:\DOS" (8.3) -> ES:DI */
            cd[0] = 0;
            kf_box_fapi(FAPI_QCURDIR, KDATA, (unsigned)cd, 0, 0);
            for (i = 0; cd[i] && i < 127; i++)
                wr8((unsigned)f->r.es, DI + i, cd[i]);
            wr8((unsigned)f->r.es, DI + i, 0);
        }
        else if (AH == 0x11)                    /* SDA bei DS:SI, BL OEM */
            redir_sda(t, (unsigned)f->r.ds, (unsigned)f->esi, (unsigned)f->ebx & 0xFF);
        else if (AH == 0x12) {                  /* AT-DOS-Laufwerke      */
            AX = (unsigned)kf_box_ctl(BOX_DRIVES, 0);
            DX = (unsigned)kf_box_ctl(BOX_DRIVES, 1);
        }
        break;
    default:                                    /* sonst ein Modul, das den */
        vdd_svc_int(n, f, t);                   /* Vektor angemeldet hat  */
        break;                                  /* (INT 5Ch VNETBIOS.SYS) */
    }
}

/* Dienst n mit Flag-Ergebnis; fl: FLAGS, die danach gelten sollen */
static unsigned run_svc(int n, struct v86_frame *f, int t, unsigned fl)
{
    svc_cf = svc_zf = 0xFF;
    svc(n, f, t);
    if (svc_redo) {                     /* INT bzw. ARPL noch einmal, IF an */
        svc_redo = 0;
        f->r.eip -= 2;
        set_flags(&f->r, t, vflags(&f->r, t) | FL_IF);
        return fl | FL_IF;
    }
    if (svc_cf != 0xFF)
        fl = svc_cf ? fl | 1 : fl & ~1;
    if (svc_zf != 0xFF)
        fl = svc_zf ? fl | 0x40 : fl & ~0x40;
    return fl;
}


/* ---- Virtuelle VGA, Stufe 1: Grafik ueber das echte Video-BIOS -----------
   Verlangt die Box einen Grafikmodus (INT 10h 00h, VESA 4F02h), bekommt sie
   die Karte: A0000-BFFFF physisch, Ports 3B0h-3DFh in der I/O-Bitmap frei,
   INT 10h geht an das Video-BIOS (Vektor aus der echten IVT, Zeichensatz-
   Vektoren 1Fh/43h/6Dh dazu). Die Sitzung steht dann im Rohmodus
   (vgagfx.c RAWGFX): beim Wechsel sichert der Kernel Register und alle
   vier Ebenen, die Box steht im Hintergrund still (vga_freeze), bis sie
   wieder vorn ist. Ein Textmodus (00h mit 0-3/7) gibt die Karte zurueck,
   danach wieder die Nachbildung in den Sitzungspuffer. */
int __far vio_setgfx(int s, int t, unsigned mode);  /* vgagfx.c (KTEXT2) */
#define RAWGFX 0x80                     /* wie vioint.h */
extern unsigned char hw_gfx;
static unsigned long vga_spare[NBOX];  /* Ersatzseite A0000-BFFFF       */

extern unsigned char vga_ok;            /* start.asm                     */
static void vga_ports(int t, int on)
{
    unsigned i;
    if (on && !vga_ok)                  /* EGA/CGA: Register nicht lesbar -
                                           gesperrt lassen, das Grafikmodul
                                           schreibt jeden Zugriff mit    */
        return;
    for (i = 0x3B0 >> 3; i <= 0x3DF >> 3; i++)
        TSS(t)->iob[i] = on ? 0 : 0xFF;
    if (on) {                           /* VBE der Bochs-/QEMU-/Proxmox- */
        TSS(t)->iob[0x1CE >> 3] &= 0x3F; /* Standard-VGA (1CEh/1CFh); ein  */
        TSS(t)->iob[0x1D0 >> 3] &= 0xFE; /* Wort an 1CFh beruehrt auch 1D0h
                                           (sonst liest das BIOS FFFFh und
                                           4F05h scheitert)              */
    } else {
        TSS(t)->iob[0x1CE >> 3] |= 0xC0;
        TSS(t)->iob[0x1D0 >> 3] |= 0x01;
    }
}

static int vga_enter(int t)
{
    unsigned i;
    unsigned long v[3];
    int s = box_ses[t];
    if (s < 0 || vio_setgfx(s, t, RAWGFX))
        return -1;
    scratch_map(0, 0x3FF);                      /* echte IVT             */
    v[0] = get32(SCRATCH, 0x1F);
    v[1] = get32(SCRATCH, 0x43);
    v[2] = get32(SCRATCH, 0x6D);
    wr16(0, 0x1F * 4, (unsigned)v[0]); wr16(0, 0x1F * 4 + 2, (unsigned)(v[0] >> 16));
    wr16(0, 0x43 * 4, (unsigned)v[1]); wr16(0, 0x43 * 4 + 2, (unsigned)(v[1] >> 16));
    wr16(0, 0x6D * 4, (unsigned)v[2]); wr16(0, 0x6D * 4 + 2, (unsigned)(v[2] >> 16));
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    vga_spare[t] = get32(SCRATCH2, 0xA0);
    for (i = 0xA0; i < 0xC0; i++)
        put32(SCRATCH2, i, ((unsigned long)i << 12) | PTE_BOX);
    vga_ports(t, 1);
    vga_raw[t] = 1;
    tlb(t);
    return 0;
}

static void vga_leave(int t)
{
    unsigned i;
    unsigned long b;
    int s = box_ses[t];
    if (!vga_raw[t])
        return;
    if (vga_bgk[t] == 4)
        vga_svmap(t, 0);                        /* nicht in freie Seiten */
    vga_raw[t] = 0;
    vga_bgk[t] = 0;
    vga_ports(t, 0);
    rom_uncow(t);                               /* BIOS-Kopien verwerfen  */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    for (i = 0xA0; i < 0xC0; i++)
        put32(SCRATCH2, i, vga_spare[t]);
    if (s >= 0) {
        b = kf_vio_buf_lin(s);
        put32(SCRATCH2, 0xB8, b | PTE_BOX);
        put32(SCRATCH2, 0xB9, (b + 4096) | PTE_BOX);
        vio_setgfx(s, t, 0);                    /* Karte auf Text, neu   */
        kf_vio_dirty(s);
    }
    tlb(t);
}

/* ---- Virtuelle VGA, Stufe 2: Grafik-Boxen im Hintergrund ---------------
   Wie VVGA bei OS/2 2.x, aber nur fuer Modi, deren Bild fuer die CPU ein
   Stueck linearer Speicher ist: 13h (Chain-4, A0000 64 KB) und CGA 4-6
   (B8000 32 KB), mit einfachen Registern. gfx_out (vgagfx.c raw_out)
   legt dann zusaetzlich die Sicht der CPU in einen Schatten im Puffer
   der Sitzung (RAW_LIN) und vermerkt die Art (RAW_KIND); die Seiten-
   tabelle der Box zeigt hinten dorthin - Schreiben kostet nichts. Die
   VGA-Ports werden hinten in die gesicherte Registerkopie nachgebildet
   (Palette, CRTC, Sequenzer, Grafik, Attribut, 3DAh). Was die Abbildung
   aendern wuerde (Chain-4/Odd-Even, Schreibmodus, Bitmaske ...), das
   Video-BIOS, planare Modi, Mode X und SVGA: die Box wartet, bis sie
   vorn ist, und macht dann auf der Karte weiter. raw_in schreibt den
   Schatten beim Zurueckholen ueber die Ebenen. */
unsigned long __far vio_raw_buf(int s);         /* vgagfx.c (KTEXT2) */
#define RAW_REGS  0x40000UL                     /* wie vioint.h          */
#define RAW_LIN   0x41000UL
#define RAW_KIND  61
#define RAW_ALLOW 62
#define RAW_VMODE 0x350                         /* VESA-Modus (vioint.h)  */
#define RAW_SVPG    0x354                       /* VESA hinten (Art 4):  */
#define RAW_SVPHYS  0x360                       /*   Sicherung, LFB, Groesse, */
#define RAW_SVBYTES 0x364                       /*   Granularitaet, Fenster */
#define RAW_SVGMUL  0x368
#define RAW_SVSPLIT 0x36A
#define RAW_SVBANK  0x36C
#define RAW_SVOK    0x35A
#define NDPP      4                             /* DPMI 0800h je Box     */
static struct { unsigned long lpg, npg, ppg; } dp_phys[NBOX][NDPP];
static void pte_set(int t, unsigned i, unsigned long e);
static int lpte_set(int t, unsigned long lp, unsigned long e);
#define RAW_ST    0x340                         /* Port-Zustand hinten:  */
#define ST_SEQ    0                             /* Index Sequenzer       */
#define ST_GC     1                             /* Index Grafik          */
#define ST_AFF    2                             /* Attribut: Flipflop    */
#define ST_AIDX   3                             /*   und Index           */
#define ST_WI     4                             /* DAC schreiben: Farbe  */
#define ST_WC     5                             /*   Anteil              */
#define ST_RI     6                             /* DAC lesen             */
#define ST_RC     7
#define ST_CRTC   8                             /* Index CRTC (RAW_CRTC)  */

/* Registerkopie im Puffer der Sitzung (SCRATCH, Interrupts aus) */
static unsigned char __far *vga_vr(int t)
{
    unsigned long b = vio_raw_buf(box_ses[t]);
    if (!b)
        return 0;
    scratch_map(b + RAW_REGS, 1023);
    return MK_FP(SCRATCH, 0);
}

/* Box vorn auf der Karte (k = 0) oder hinten auf dem Schatten */
/* planar hinten (Art 2): A0000-AFFFF zeigt auf die Ebene im Puffer, in
   die die Karte jetzt schriebe - nur bei einfachen Registern (Schreib-
   modus 0 ohne Set/Reset, Drehen, Verknuepfung, Bitmaske FFh, Lesemodus
   0) und genau einer Ebene in der Map Mask; Map Mask 0: Read Map nur
   lesend. Sonst nicht eingeblendet: der Seitenfehler laesst die Box
   warten, bis sie vorn ist (vga_pf). Nach jedem Umstellen neu. */
static void vga_plmap(int t)
{
    unsigned char __far *q = vga_vr(t);
    unsigned i, mm, p = 4, rw = PTE_BOX;
    unsigned long b;
    if (!q)
        return;
    b = vio_raw_buf(box_ses[t]);
    mm = q[3] & 15;                             /* SEQ 2 Map Mask        */
    if (q[32] || q[34] || (q[36] & 0x0B) || q[39] != 0xFF)
        mm = 0xFF;
    if (mm == 1 || mm == 2 || mm == 4 || mm == 8)
        p = mm == 1 ? 0 : mm == 2 ? 1 : mm == 4 ? 2 : 3;
    else if (mm == 0) {
        p = q[35] & 3;                          /* GC 4 Read Map         */
        rw = PTE_P | PTE_U;
    }
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    for (i = 0; i < 16; i++)
        put32(SCRATCH2, 0xA0 + i, p < 4 ? (b + ((unsigned long)p << 16) +
                                           ((unsigned long)i << 12)) | rw : 0);
    tlb(t);
}

/* SVGA hinten (Art 4, VESA-Modus): gfx_out hat Zustand und Bild in
   eigene Seiten gesichert (vgagfx.c raw_svout); dorthin zeigen hinten das
   Fenster A0000-AFFFF (Stellung wie zuletzt per 4F05h) bzw. die per DPMI
   0800h eingeblendeten Seiten des linearen Bildspeichers. Was ausserhalb
   des Bildes liegt (Speicher hinter dem Bild, geteilte Fenster mit
   verschiedener Stellung), fehlt: der Seitenfehler laesst die Box warten.
   bg = 0: LFB wieder auf die Karte (das Fenster stellt vga_map). */
static void vga_svmap(int t, int bg)
{
    unsigned char __far *q;
    unsigned long phys = 0, bytes = 0, sv = 0, np, off = 0, o, e, pp, i;
    unsigned gmul = 0, ba = 0, bb = 0, k, f;
    unsigned char split = 0;
    f = irq_off();
    if (bg && (q = vga_vr(t)) != 0 && q[RAW_SVOK]) {
        sv = PG_LIN(*(pg_t __far *)(q + RAW_SVPG));
        phys = *(unsigned long __far *)(q + RAW_SVPHYS);
        bytes = *(unsigned long __far *)(q + RAW_SVBYTES);
        gmul = *(unsigned __far *)(q + RAW_SVGMUL);
        split = q[RAW_SVSPLIT];
        ba = *(unsigned __far *)(q + RAW_SVBANK);
        bb = *(unsigned __far *)(q + RAW_SVBANK + 2);
    }
    irq_restore(f);
    np = (bytes + 4095) >> 12;
    if (bg && !phys) {                          /* Fenster A0000         */
        off = (unsigned long)ba << 16;          /* ba * 64 KB / gmul     */
        for (k = gmul; k > 1; k >>= 1)          /* (gmul ist 2^n)        */
            off >>= 1;
        for (k = 0; k < 16; k++) {
            o = off + ((unsigned long)k << 12);
            pte_set(t, 0xA0 + k, sv && gmul && (!split || ba == bb) && o < bytes ?
                    (sv + o) | PTE_BOX : 0);
        }
    }
    for (k = 0; k < NDPP; k++)                  /* LFB ueber DPMI 0800h  */
        for (i = 0; i < dp_phys[t][k].npg; i++) {
            pp = dp_phys[t][k].ppg + i;
            if (!bg)
                e = PG_LIN(pp) | PTE_BOX;
            else if (sv && phys && pp >= (phys >> 12) && pp - (phys >> 12) < np)
                e = (sv + ((pp - (phys >> 12)) << 12)) | PTE_BOX;
            else
                e = 0;
            lpte_set(t, dp_phys[t][k].lpg + i, e);
        }
    if (dp_xf[t] & XF_DEV)                      /* DPMI 0508h            */
        dpx_dev(t, bg);
    tlb(t);
}

static void vga_map(int t, unsigned k)
{
    unsigned i, a = k == 1 ? 0xA0 : 0xB8, n = k == 1 ? 16 : 8;
    unsigned long b = k ? vio_raw_buf(box_ses[t]) + RAW_LIN : 0;
    if (!k && vga_bgk[t] == 4)
        vga_svmap(t, 0);                        /* LFB wieder auf die Karte */
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    for (i = 0xA0; i < 0xC0; i++)
        put32(SCRATCH2, i, k ? vga_spare[t] : ((unsigned long)i << 12) | PTE_BOX);
    if (k & 1)
        for (i = 0; i < n; i++)
            put32(SCRATCH2, a + i, (b + ((unsigned long)i << 12)) | PTE_BOX);
    vga_ports(t, !k);
    vga_bgk[t] = (unsigned char)k;
    if (k == 2)
        vga_plmap(t);
    if (k == 4)
        vga_svmap(t, 1);
    tlb(t);
}

/* Seitenfehler im Bildspeicher einer planaren Box hinten: warten, bis sie
   vorn ist, dann laeuft der Befehl auf der Karte noch einmal */
static void vga_wait(int t);
static int vga_pf(int t)
{
    unsigned long a = k2_cr2(), p = a >> 12;
    unsigned k;
    if (!vga_raw[t] || (vga_bgk[t] != 2 && vga_bgk[t] != 4))
        return 0;
    if (a < 0xA0000UL || a >= 0xB0000UL) {
        if (vga_bgk[t] != 4)
            return 0;
        for (k = 0; k < NDPP; k++)              /* LFB hinten, nicht im Bild */
            if (dp_phys[t][k].npg && p >= dp_phys[t][k].lpg &&
                p < dp_phys[t][k].lpg + dp_phys[t][k].npg)
                break;
        if (k == NDPP && !dpx_hid(t, p))
            return 0;
    }
    vga_wait(t);
    return 1;
}

/* Box mit der Karte wartet, bis ihre Sitzung vorn ist und gfx_in alles
   zurueckgeladen hat; danach wieder auf der Karte */
static void vga_wait(int t)
{
    unsigned f = irq_off();
    if (vga_raw[t] && (fg != box_ses[t] || hw_gfx != RAWGFX)) {
        if (spk[t])
            spk_hw(t, 0);
        spk_ports(t, 0);
        vdd_bg(t);
        kpit_set(0);                    /* die virtuelle SB nicht anhalten:
                                           sonst wartet das Spiel nach dem
                                           Zurueckholen ewig auf den Block-
                                           IRQ (DOOM ohne Effekte) */
        enable_ints();
        if (kfg == box_ses[t] && fg != kfg)
            vio_winfull();              /* Box im Fenster mit dem Fokus:
                                           Grafik geht nur im Vollbild */
        while (vga_raw[t] && (fg != box_ses[t] || hw_gfx != RAWGFX))
            kf_box_ctl(BOX_SLEEP, 2);
        irq_off();
        vdd_event(t, VDD_EV_RESUME, 0); /* Pause nicht nachholen         */
    }
    if (vga_raw[t] && vga_bgk[t])
        vga_map(t, 0);
    irq_restore(f);
}

/* vor jedem Ruecksprung in die Box: vorn Karte, hinten Schatten oder warten */
static void vga_freeze(int t)
{
    unsigned char __far *q;
    unsigned k;
    if (!vga_raw[t])
        return;
    if (fg == box_ses[t] && hw_gfx == RAWGFX) {
        if (vga_bgk[t])
            vga_map(t, 0);
        return;
    }
    if (vga_bgk[t])
        return;                                 /* laeuft schon hinten   */
    q = vga_vr(t);
    k = q ? q[RAW_KIND] : 0;                    /* 0 auch, solange frisch */
    if (!k) {
        vga_wait(t);
        return;
    }
    if (spk[t])
        spk_hw(t, 0);
    spk_ports(t, 0);
    vdd_bg(t);
    kpit_set(0);
    vga_map(t, k);
}

/* Modus vom BIOS: darf die Box damit hinten auf dem Schatten laufen? */
static void vga_allow(struct v86_frame *f, int t)
{
    unsigned m = AH == 0x00 ? AL & 0x7F : (BX & 0x1FF) < 0x100 ? BX & 0x7F : 0xFF;
    unsigned char __far *q;
    unsigned fl = irq_off();
    vio_raw_mode(box_ses[t], AH == 0x00 ? AL & 0x7F : BX & 0x41FF);
    q = vga_vr(t);
    if (q) {
        q[RAW_ALLOW] = (unsigned char)(m == 0x13 ? 1 : m <= 1 || (m >= 4 && m <= 6) ? 3 :
                                       m == 0x0D || m == 0x0E || m == 0x10 || m == 0x12 ? 2 : 0);
        if (AX == 0x4F02 && (BX & 0x1FF) >= 0x100)  /* VESA: beim Wegschalten */
            *(unsigned __far *)(q + RAW_VMODE) = BX;    /* 4F04h + Bild  */
        else if (AH == 0x00 && m > 0x13) {      /* Chip-Modus (2Eh ...): */
            if (!*(unsigned __far *)(q + RAW_VMODE))    /* SVGA, Text    */
                *(unsigned __far *)(q + RAW_VMODE) = 0x7F00 | m;   /* per BIOS */
        } else                                  /* (das Tseng-BIOS setzt   */
            *(unsigned __far *)(q + RAW_VMODE) = 0; /* 4F02h intern per 00h) */
    }
    irq_restore(fl);
}

/* INT 10h einer Box, die hinten auf dem Schatten laeuft: Modus abfragen
   und Palette/Attribute (1000h-1017h) gehen an die gesicherte Register-
   kopie, statt die Box bis vorn anhalten -> 1 = erledigt */
static int vga_bgint(struct v86_frame *f, int t)
{
    unsigned char __far *q;
    unsigned i, n, es = (unsigned)f->r.es, dx = DX, fl;
    if (AH == 0x0F) {                           /* Modus aus dem BDA     */
        AL = (unsigned char)rd8(BDA, 0x49);
        AH = (unsigned char)rd8(BDA, 0x4A);
        BH = (unsigned char)rd8(BDA, 0x62);
        return 1;
    }
    if (vga_bgk[t] == 4) {                      /* SVGA: nur das Fenster */
        if (AX != 0x4F05 || BH > 1 || BL > 1)
            return 0;
        fl = irq_off();
        if (!(q = vga_vr(t)) || *(unsigned long __far *)(q + RAW_SVPHYS)) {
            irq_restore(fl);
            return 0;
        }
        if (BL && !q[RAW_SVSPLIT]) {            /* kein Fenster B: wie das */
            irq_restore(fl);                    /* BIOS ablehnen           */
            AX = 0x014F;
            return 1;
        }
        if (BH)
            DX = *(unsigned __far *)(q + RAW_SVBANK + 2 * BL);
        else
            *(unsigned __far *)(q + RAW_SVBANK + 2 * BL) = dx;
        irq_restore(fl);
        if (!BH)
            vga_svmap(t, 1);                    /* Fenster neu einblenden */
        AX = 0x004F;
        return 1;
    }
    if (AH != 0x10 || !(q = vga_vr(t)))
        return 0;
    switch (AL) {
    case 0x00:                                  /* Attribut BL = BH      */
        if (BL < 21)
            q[40 + BL] = BH;
        return 1;
    case 0x01:                                  /* Rand                  */
        q[40 + 0x11] = BH;
        return 1;
    case 0x02:                                  /* 16 Attribute + Rand   */
        for (i = 0; i < 17; i++)
            q[40 + (i < 16 ? i : 0x11)] = (unsigned char)rd8(es, dx + i);
        return 1;
    case 0x07:
        BH = BL < 21 ? q[40 + BL] : 0;
        return 1;
    case 0x08:
        BH = q[40 + 0x11];
        return 1;
    case 0x10:                                  /* eine DAC-Farbe        */
        i = 64 + (BX & 0xFF) * 3;
        q[i] = (unsigned char)(DH & 63);
        q[i + 1] = (unsigned char)(CH & 63);
        q[i + 2] = (unsigned char)(CL & 63);
        return 1;
    case 0x12: case 0x17:                       /* Block setzen/lesen    */
        for (n = 0; n < CX && (BX & 0xFF) + n < 256; n++)
            for (i = 0; i < 3; i++) {
                unsigned o = 64 + ((BX & 0xFF) + n) * 3 + i;
                if (AL == 0x12)
                    q[o] = (unsigned char)(rd8(es, dx + n * 3 + i) & 63);
                else
                    wr8(es, dx + n * 3 + i, q[o]);  /* (VWIN, nicht SCRATCH) */
            }
        return 1;
    case 0x15:                                  /* eine DAC-Farbe lesen  */
        i = 64 + BL * 3;
        DH = q[i];
        CH = q[i + 1];
        CL = q[i + 2];
        return 1;
    }
    return 0;
}

/* VBE 4F00h/4F01h ueber den Real-Mode-Weg des Kernels (vesa_boxq), das
   Ergebnis in den Puffer der Box; Zeiger des VBE-2.0-Infoblocks, die in
   den Kernelpuffer (0700h:xxxx) zeigen, auf den Puffer der Box umrechnen */
static void vbe_box(struct v86_frame *f)
{
    static const unsigned char po[5] = { 6, 14, 22, 26, 30 };
    unsigned es = (unsigned)f->r.es, di = DI, n = 256, i, o, q = AL;
    unsigned long sig = rd16(es, di) | ((unsigned long)rd16(es, di + 2) << 16);
    if (q == 0 && sig == 0x32454256UL)         /* "VBE2": 512 Byte, sonst */
        n = 512;                                /* nur 256 (MSD 2.11 legt */
    AX = vesa_boxq(AX, CX, sig, vbe_buf);        /* 256 an) */
    if (AX != 0x004F)
        return;
    if (q == 0)
        for (i = 0; i < 5; i++) {
            o = po[i];
            if (*(unsigned __far *)(vbe_buf + o + 2) == 0x0700 &&
                *(unsigned __far *)(vbe_buf + o) < n) {
                *(unsigned __far *)(vbe_buf + o) += di;
                *(unsigned __far *)(vbe_buf + o + 2) = es;
            }
        }
    for (i = 0; i < n; i++)
        wr8(es, di + i, vbe_buf[i]);
}

/* INT 10h: 1 = an das Video-BIOS geben */
static int vga_want(struct v86_frame *f, int t)
{
    unsigned m = AL & 0x7F;
    int txt;
    /* Text 80x25 (02h/03h/07h) bildet der Monitor im Sitzungspuffer nach;
       40 Spalten (00h/01h) gehen wie Grafik roh an die Karte (DISPTEST:
       sonst Zeilenlaenge 80, zwei Zeilen je Bildzeile), hinten auf dem
       Schatten wie CGA 4-6 */
    txt = (AH == 0x00 && ((m >= 2 && m <= 3) || m == 7)) ||
              (AX == 0x4F02 && (BX & 0x1FF) < 0x100 &&
               (((BX & 0x7F) >= 2 && (BX & 0x7F) <= 3) || (BX & 0x7F) == 7));
    if (txt && AH == 0x4F) {                    /* Textmodus ueber VESA: */
        vga_leave(t);                           /* wie 00h (BX Bit 15:   */
        AX = (BX & 0x7F) | (BX & 0x8000U ? 0x80 : 0);   /* Bild behalten) */
        int10(f, t);
        AX = 0x004F;
        return 2;
    }
    if (vga_raw[t]) {
        if (!txt) {
            if (vga_bgk[t] && vga_ok && vga_bgint(f, t))
                return 2;                       /* hinten nachgebildet   */
            vga_wait(t);                        /* BIOS: nur auf der Karte */
            if (AH == 0x00 || AX == 0x4F02)
                vga_allow(f, t);
            return 1;
        }
        vga_leave(t);                           /* Nachbildung macht 03h */
        return 0;
    }
    if (AH == 0x00 || AX == 0x4F02) {
        if (txt || vga_enter(t))
            return 0;
        vga_wait(t);                            /* hinten gestartet: erst vorn */
        vga_allow(f, t);
        return 1;
    }
    if (AX == 0x4F00 || AX == 0x4F01) {         /* Info: ueber den Kernel */
        vbe_box(f);
        return 2;
    }
    return AH == 0x4F ||                        /* VESA-Abfragen: BIOS,  */
           (AX == 0x1130 && vga_ok);            /* Zeichensatz -> ES:BP  */
}

static void vga_bios(struct v86_frame *f)
{
    unsigned long v;
    scratch_map(0, 0x3FF);
    v = get32(SCRATCH, 0x10);
    f->r.cs = (unsigned)(v >> 16);
    f->r.eip = (unsigned)v;
}

/* INT n wie im Real Mode, ip = Ruecksprung */
/* INT 2Fh, die der Monitor selbst beantwortet (DPMI/XMS da?): aus do_int
   oder - hat BOXSHELL INT 2Fh eingehaengt und laesst VME den Vektor ohne
   Falle durch - von BOXSHELL ueber INT E0h 1Bh. 1 = erledigt. */
static int mon2f(struct v86_frame *f)
{
    if (AX == 0x1687) {                         /* DPMI da?              */
        AX = 0;
        BX = 1;                                 /* 32-Bit-Programme gehen */
        CL = 3;
        DX = 0x0100;                            /* 1.0 (0504h-0507h)     */
        *(unsigned short *)&f->esi = DPX_HOST >> 4;   /* Absaetze fuer den Host (v86int.h) */
        f->r.es = VBIOS;
        DI = 0x0510;
        return 1;
    }
    if (AX == 0x4309) {                         /* HIMEM-Handle-Tabelle  */
        xms_table(current);                     /* (MS-DOS-MEM zaehlt    */
        AL = 0x43;                              /* daraus XMS insgesamt) */
        f->r.es = VBIOS;
        BX = XMS_TAB;
        return 1;
    }
    if (AX == 0x4300 || AX == 0x4310) {         /* XMS da? (vor dem DOS: */
        if (AL == 0)                            /* FreeDOS reicht 43h    */
            AL = 0x80;                          /* nicht weiter)         */
        else {
            f->r.es = VBIOS;
            BX = XMS_STUB;
        }
        return 1;
    }
    return 0;
}

static void do_int(struct v86_frame *f, int t, unsigned n, unsigned ip)
{
    int w = (n == 0x2F || n == 0x67) && wtr_want(n, f);
    if (w)
        wtrace(f, t, n, '>', (unsigned)f->r.cs, ip);
    if (n == 0x2F && (AX != 0x1687 || rd32v(0, 0x2F * 4) == v2f0[t]) && mon2f(f)) {
        if (w)
            wtrace(f, t, n, '<', 0, 0);
        f->r.eip = ip;
        return;
    }
    if (n == 0x10 && vec_def(0x10)) {           /* Grafik: Video-BIOS    */
        int w = vga_want(f, t);
        if (w == 1) {
            push16(&f->r, vflags(&f->r, t));
            push16(&f->r, (unsigned)f->r.cs);
            push16(&f->r, ip);
            vfl[t] &= ~FL_IF;
            f->r.eflags &= ~(unsigned long)FL_TF;
            vga_bios(f);
            return;
        }
        if (w == 2) {
            f->r.eip = ip;
            return;
        }
    }
    if (vec_def(n) && n != 8) {                 /* Vektor unveraendert:  */
        f->r.eip = ip;                          /* Dienst gleich         */
        set_flags(&f->r, t, run_svc(n, f, t, vflags(&f->r, t)));
        return;
    }
    int_raw(&f->r, t, n, ip);
}

/* ---- Ports --------------------------------------------------------------
   Gehoeren noch niemandem: PIC, Tastaturcontroller, CRTC-Cursor und die
   Ports, an denen Warteschleifen haengen (3DAh Strahlruecklauf, 61h
   Refresh-Bit, PIT-Zaehler), werden nachgebildet; der Rest liest FFh,
   Schreiben verpufft. */
/* VGA-Ports einer Box, die hinten auf dem Schatten laeuft: Lesen und
   Schreiben gehen an die gesicherte Registerkopie. Was die Abbildung
   aendern wuerde, wartet bis vorn und geht dann an die Karte. */
static int vga_simple(unsigned char __far *q, unsigned i, unsigned v)
{
    switch (i) {
    case 1: case 3: return v == 0;              /* Set/Reset, Drehen     */
    case 5: return !(v & 0x0B) && !((v ^ q[36]) & 0x10);
    case 6: return v == q[37];                  /* Speicherabbildung     */
    case 8: return v == 0xFF;                   /* Bitmaske              */
    }
    return 1;
}

static unsigned char vga_pin(int t, unsigned p)
{
    unsigned char __far *q = vga_vr(t), __far *st, v;
    if (!q)
        return 0xFF;
    st = q + RAW_ST;
    switch (p) {
    case 0x3C0: return st[ST_AIDX];
    case 0x3C1: return (st[ST_AIDX] & 0x1F) < 21 ? q[40 + (st[ST_AIDX] & 0x1F)] : 0;
    case 0x3C4: return st[ST_SEQ];
    case 0x3C5: return st[ST_SEQ] < 5 ? q[1 + st[ST_SEQ]] : 0xFF;
    case 0x3C8: return st[ST_WI];
    case 0x3C9:
        v = q[64 + st[ST_RI] * 3 + st[ST_RC]];
        if (++st[ST_RC] == 3) {
            st[ST_RC] = 0;
            st[ST_RI]++;
        }
        return v;
    case 0x3CC: return q[0];
    case 0x3CE: return st[ST_GC];
    case 0x3CF: return st[ST_GC] < 9 ? q[31 + st[ST_GC]] : 0xFF;
    case 0x3D4: return st[ST_CRTC];
    case 0x3D5: return st[ST_CRTC] < 25 ? q[6 + st[ST_CRTC]] : 0xFF;
    case 0x3DA:
        st[ST_AFF] = 0;
        idle_poll(t, 1);
        tgl[t] ^= 0x09;
        return (unsigned char)(tgl[t] & 0x09);
    }
    return 0xFF;
}

static void vga_pout(int t, unsigned p, unsigned char v)
{
    unsigned char __far *q = vga_vr(t), __far *st;
    unsigned i;
    if (!q)
        return;
    st = q + RAW_ST;
    switch (p) {
    case 0x3C0:
        if (!st[ST_AFF])
            st[ST_AIDX] = v;
        else if ((st[ST_AIDX] & 0x1F) < 21)
            q[40 + (st[ST_AIDX] & 0x1F)] = v;
        st[ST_AFF] ^= 1;
        return;
    case 0x3C2: q[0] = v; return;
    case 0x3C4: st[ST_SEQ] = v; return;
    case 0x3C5:
        i = st[ST_SEQ];
        if (i == 4 && ((v ^ q[5]) & 0x0C)) {    /* Chain-4/Odd-Even      */
            vga_wait(t);
            outb(0x3C4, i);
            outb(0x3C5, v);
        } else if (i < 5) {
            q[1 + i] = v;
            if (i == 2 && vga_bgk[t] == 2)
                vga_plmap(t);                   /* andere Ebene          */
        }
        return;
    case 0x3C7: st[ST_RI] = v; st[ST_RC] = 0; return;
    case 0x3C8: st[ST_WI] = v; st[ST_WC] = 0; return;
    case 0x3C9:
        q[64 + st[ST_WI] * 3 + st[ST_WC]] = (unsigned char)(v & 0x3F);
        if (++st[ST_WC] == 3) {
            st[ST_WC] = 0;
            st[ST_WI]++;
        }
        return;
    case 0x3CE: st[ST_GC] = v; return;
    case 0x3CF:
        i = st[ST_GC];
        if (vga_bgk[t] == 2 && i < 9 && i != 6) {   /* planar: neu einblenden */
            q[31 + i] = v;
            vga_plmap(t);
            return;
        }
        if (i < 9 && !vga_simple(q, i, v)) {
            vga_wait(t);
            outb(0x3CE, i);
            outb(0x3CF, v);
        } else if (i < 9)
            q[31 + i] = v;
        return;
    case 0x3D4: st[ST_CRTC] = v; return;
    case 0x3D5:
        if (st[ST_CRTC] < 25)
            q[6 + st[ST_CRTC]] = v;
        return;
    }
}

/* VBE-Register der Bochs-/QEMU-Karte (1CEh/1CFh, Wort): vorn frei in der
   I/O-Bitmap; faellt ein Zugriff, war die Box hinten -> warten, dann
   als Wort an die Karte (bytweise verstaende die Karte ihn nicht) */
static int vbe_io(int t, unsigned p)
{
    if (!vga_raw[t] || p < 0x1CE || p > 0x1D0)
        return 0;
    vga_wait(t);
    return 1;
}

static unsigned char port_in(int t, unsigned p)
{
    unsigned o;
    int k;
    if (p >= 0x3B0 && p <= 0x3DF && vga_raw[t]) {
        if (vga_bgk[t] && (vga_bgk[t] != 4 || p == 0x3DA)) {
            o = vga_pin(t, p);                  /* SVGA hinten: nur 3DAh */
            if (!vga_ok)                        /* Grafikmodul: Flipflop */
                vdd_io(t, VDD_IN, p, 0, 2);     /* des ATC mitfuehren    */
            return (unsigned char)o;
        }
        vga_wait(t);                            /* (Index 3D4 o. ae. vorn: */
        if (!vga_ok && (o = vdd_io(t, VDD_IN, p, 0, 3)) != VDD_NOTMINE)
            return (unsigned char)o;            /* EGA/CGA: ueber das Modul */
        return (unsigned char)inb(p);           /* Bitmap war noch zu)   */
    }
    switch (p) {
    case 0x20:                                  /* ISR nach OCW3 0Bh (DOS/4GW */
        return pic_isr[t][0] ? visr[t] : 0;     /* trennt so IRQ und Ausnahme */
    case 0x21:                                  /* bei Vektor 08h-0Fh), sonst */
        return vimr[t];                         /* IRR - Wartendes ist hier  */
    case 0xA0:                                  /* nicht nachgebildet         */
        return 0;
    case 0xA1:
        return vimr2[t];
    case 0x60:
        if (kbr[t][0]) {                        /* Antwort des Controllers */
            o = kbr[t][1];
            kbr[t][1] = kbr[t][2];
            kbr[t][2] = kbr[t][3];
            kbr[t][0]--;
            return (unsigned char)o;
        }
        if (vec_def(9) && !pm_hooked(t, 9) && (k = kq_get(t)) >= 0)
            vcur[t] = (unsigned char)k;         /* ohne INT 9: abfragen  */
        return vcur[t];
    case 0x64:
        if (kq_h[t] == kq_t[t] && !kbr[t][0])
            idle_poll(t, 0);                    /* wartet auf eine Taste */
        return (unsigned char)(0x14 | (kq_h[t] != kq_t[t] || kbr[t][0]));
    case 0x61:
        tgl[t] ^= 0x10;                         /* Refresh-Bit kippt     */
        return (unsigned char)(0x20 | (tgl[t] & 0x10) | spk[t]);
    case 0x40: case 0x41: case 0x42:
        return pit_in(t, p);
    case 0x71: {                                /* CMOS: Speicher der Box, */
        unsigned kb, f, n = emb_free_pg(t), lim = xms_lim[t] ? xms_lim[t] - 1 : 512;
        unsigned long fr = vm_room();           /* RAM + Auslagerungsdatei */
        unsigned char v;
        if (n > fr)                             /* nur, was die Box bekommen */
            lim -= n - (unsigned)fr;            /* kann (XMS_MEMORY_LIMIT=-1) */
        if (!xms_snap[t])                       /* erstes Lesen nach dem   */
            xms_snap[t] = lim + 1;              /* Programmstart: BOXSHELL */
        else                                    /* -> LoL+45h; danach fest, */
            lim = xms_snap[t] - 1;              /* sonst sieht MEM (liest  */
                                                /* CMOS selbst) frei > gesamt */
        kb = 64 + (lim << 2);
        if (cmos_idx[t] == 0x17 || cmos_idx[t] == 0x30)
            return (unsigned char)kb;
        if (cmos_idx[t] == 0x18 || cmos_idx[t] == 0x31)
            return (unsigned char)(kb >> 8);
        if (cmos_sel &&
            (CMOS_P(t)[128 + (cmos_idx[t] >> 3)] & (1 << (cmos_idx[t] & 7))))
            return CMOS_P(t)[cmos_idx[t]];
        f = irq_off();
        outb(0x70, cmos_idx[t]);
        v = (unsigned char)inb(0x71);
        irq_restore(f);
        return v;
    }
    case 0x3DA: case 0x3BA:
        idle_poll(t, 1);
        tgl[t] ^= 0x09;                         /* Ruecklauf kommt und geht */
        return (unsigned char)(tgl[t] & 0x09);
    case 0x3D5:
        if (crt_idx[t] == 0x0E)
            return (unsigned char)(crt_pos[t] >> 8);
        if (crt_idx[t] == 0x0F)
            return (unsigned char)crt_pos[t];
        if (crt_idx[t] == 0x0A)                 /* Bit 5: Cursor aus     */
            return (unsigned char)((rd8(BDA, 0x61) & 0x1F) | (vhide[t] ? 0x20 : 0));
        return crt_idx[t] == 0x0B ? rd8(BDA, 0x60) : 0;
    case 0x3CC:
        return 0x67;
    case 0x201:                                 /* Gameport: vorn direkt, */
        if (!box_fg(t))                         /* hinten "keiner"        */
            return 0xFF;
        joy_ports(t, 1);
        return (unsigned char)inb(0x201);
    }
    if ((o = vdd_io(t, VDD_IN, p, 0, box_fg(t))) != VDD_NOTMINE)  /* Module */
        return (unsigned char)o;
    return 0xFF;
}

/* Antwort des nachgebildeten Tastaturcontrollers merken (bis 3 Byte) */
static void kb_reply(int t, unsigned char a, unsigned char b, unsigned n)
{
    kbr[t][0] = (unsigned char)n;
    kbr[t][1] = a;
    kbr[t][2] = b;
    kbr[t][3] = 0x83;
}

/* Befehle an Tastatur (60h) und Controller (64h): nur Antworten, die
   echte Tastatur bekommt nichts (LEDs/Rate stellt der Kernel). Ohne das
   wartete Allegro (Boom) nach EDh an 60h endlos auf FAh. */
static void kb_out(int t, unsigned p, unsigned char v)
{
    if (p == 0x64) {
        kbc[t] = 0;
        switch (v) {
        case 0x20: kb_reply(t, 0x45, 0, 1); break;  /* Befehlsbyte     */
        case 0xAA: kb_reply(t, 0x55, 0, 1); break;  /* Selbsttest      */
        case 0xAB: kb_reply(t, 0x00, 0, 1); break;  /* Schnittstelle   */
        case 0xC0: kb_reply(t, 0x00, 0, 1); break;  /* Eingangsport    */
        case 0xD0: kb_reply(t, 0xDF, 0, 1); break;  /* Ausgangsport    */
        case 0x60: case 0xD1: case 0xD2: case 0xD3: case 0xD4:
            kbc[t] = v;                         /* Datenbyte folgt an 60h */
            break;
        }
        return;
    }
    if (kbc[t]) {                               /* Daten zu einem 64h-Befehl */
        if (kbc[t] == 0xD2)                     /* als Taste zurueckgeben */
            kb_reply(t, v, 0, 1);
        kbc[t] = 0;
        return;
    }
    switch (v) {                                /* Befehl an die Tastatur */
    case 0xEE: kb_reply(t, 0xEE, 0, 1); break;  /* Echo                  */
    case 0xF2: kb_reply(t, 0xFA, 0xAB, 3); break;   /* Kennung AB 83     */
    case 0xFF: kb_reply(t, 0xFA, 0xAA, 2); break;   /* Reset + Selbsttest */
    default:   kb_reply(t, 0xFA, 0, 1); break;  /* ED/F3-Daten, F4, F5 ... */
    }
}

static void port_out(int t, unsigned p, unsigned char v);

/* Wort an einem Port unter 400h: erst ein Modul mit VDDF_WORDIO (NE2000-
   Datenport, 6.7), sonst zwei Bytes wie bisher */
static unsigned port_inw(int t, unsigned p)
{
    unsigned v;
    if (vd_word && vdd_word(t, VDD_INW, p, &v, box_fg(t)))
        return v;
    return port_in(t, p) | (port_in(t, p + 1) << 8);
}

static void port_outw(int t, unsigned p, unsigned v)
{
    if (vd_word && vdd_word(t, VDD_OUTW, p, &v, box_fg(t)))
        return;
    port_out(t, p, (unsigned char)v);
    port_out(t, p + 1, (unsigned char)(v >> 8));
}

static void port_out(int t, unsigned p, unsigned char v)
{
    unsigned o;
    if (p >= 0x3B0 && p <= 0x3DF && vga_raw[t]) {
        if (vga_bgk[t] && vga_bgk[t] != 4) {
            vga_pout(t, p, v);
            if (!vga_ok)                        /* Grafikmodul schreibt mit */
                vdd_io(t, VDD_OUT, p, v, 2);
        } else {
            vga_wait(t);
            if (vga_ok || vdd_io(t, VDD_OUT, p, v, 3) == VDD_NOTMINE)
                outb(p, v);
        }
        return;
    }
    switch (p) {
    case 0x201:                                 /* Gameport anstossen     */
        if (box_fg(t)) {
            joy_ports(t, 1);
            outb(0x201, v);
        }
        return;
    case 0xA0:                                  /* zweiter PIC: ICW1     */
        if (v & 0x10) {                         /* (Masken behalten ihren */
            picw[t][1] = (unsigned char)(v & 1 ? 3 : 2);    /* Wert)      */
            pic_isr[t][1] = 0;
        } else if ((v & 0x1A) == 0x0A)          /* OCW3 mit RR: IRR/ISR  */
            pic_isr[t][1] = (unsigned char)(v & 1);
        break;
    case 0xA1:
        if (picw[t][1])
            picw[t][1]--;
        else
            vimr2[t] = v;
        break;
    case 0x20:
        if (v & 0x10) {                         /* ICW1: Folge ICW2-4    */
            picw[t][0] = (unsigned char)(v & 1 ? 3 : 2);
            pic_isr[t][0] = 0;
            break;
        }
        if ((v & 0x1A) == 0x0A) {               /* OCW3 mit RR: IRR/ISR  */
            pic_isr[t][0] = (unsigned char)(v & 1);
            break;
        }
        if (v == 0x20)                          /* EOI: niedrigstes Bit  */
            visr[t] &= (unsigned char)(visr[t] - 1);
        else if ((v & 0xF8) == 0x60)            /* spezifisches EOI (Digger) */
            visr[t] &= (unsigned char)~(1 << (v & 7));
        break;
    case 0x21:
        if (picw[t][0])                         /* ICW2-4, nicht Maske   */
            picw[t][0]--;
        else
            vimr[t] = v;
        break;
    case 0x40: case 0x41: case 0x42: case 0x43:
        pit_out(t, p, v);
        break;
    case 0x60: case 0x64:
        kb_out(t, p, v);
        break;
    case 0x70:
        cmos_idx[t] = (unsigned char)(v & 0x7F);
        break;
    case 0x71:                                  /* CMOS schreiben: nur in */
        o = cmos_idx[t];                        /* die Kopie der Box: die */
        if (o >= 0x0E || o == 1 || o == 3 || o == 5 || o == 0x0B) {
            if (!cmos_sel && !(cmos_sel = kseg_alloc(NBOX * CMOS_N)))
                break;                          /* kein Speicher: vergessen */
            CMOS_P(t)[o] = v;                   /* Uhr laeuft weiter, Weck- */
                                                /* register und Status B  */
                                                /* liest die Box zurueck  */
            CMOS_P(t)[128 + (o >> 3)] |= (unsigned char)(1 << (o & 7));
        }
        break;
    default:
        vdd_io(t, VDD_OUT, p, v, box_fg(t));    /* Module (VCOM, VSB)    */
        break;
    case 0x61:
        spk[t] = (unsigned char)(v & 3);
        if (box_fg(t)) {
            spk_hw(t, 1);
            spk_ports(t, 1);                    /* weitere direkt        */
        }
        break;
    case 0x3D4:
        crt_idx[t] = v;
        break;
    case 0x3D5:                                 /* Cursor ueber den CRTC */
        o = crt_pos[t];
        if (crt_idx[t] == 0x0E)
            cur_hw(t, (o & 0xFF) | (v << 8));
        else if (crt_idx[t] == 0x0F)
            cur_hw(t, (o & 0xFF00) | v);
        else if (crt_idx[t] == 0x0A) {
            vhide[t] = (v & 0x20) != 0;
            cur_hw(t, o);
        }
        break;
    }
}

/* ---- Monitor -------------------------------------------------------------
   Aus start.asm exc_common, wenn eine Ausnahme aus der Box kam. -> 0:
   erledigt, weiter in der Box; sonst beendet fault() die Box. */
/* ---- XMS 3.0 fuer die Box (wie VXMS.SYS bei OS/2) -------------------------
   Kein HIMEM in der Box: INT 2Fh 4300h/4310h beantwortet der Monitor
   selbst (FreeDOS reicht 43h nicht weiter), Einsprung F000:0500 =
   "ARPL E1h; RETF" -> xms(). A20 je Box ueber die Seitentabelle: aus =
   100000-10FFFF spiegelt 0-FFFF, an = eigene 16 Seiten (hma_pg). HMA nur
   mit DOS=HIGH (CONFIG.SYS der AT-DOS), UMBs nur mit DOS=UMB: freie
   Lueckenseiten zwischen C8000 und EFFFF (kein ROM, Inhalt einfoermig)
   bekommen eigene Seiten. Speicherbloecke (EMB) liegen im Adressraum der
   Box ab 110000h bis 64 MB (Seitentabellen ab 4 MB wie DPMI ueber
   lpte_set, DPMI-Speicher deshalb erst ab 64 MB), Lock liefert diese
   lineare Adresse (fuer DPMI spaeter), Move kopiert ueber zwei Fenster.
   Eigene Seiten tragen PTE_OWN und werden in v86_destroy frei. */
#define rd8_k(i) (*(unsigned char __far *)MK_FP(SCRATCH, (i)))
#define XMS_PG0  0x110                  /* erste EMB-Seite               */
#define XMS_KB   2048                   /* Vorgabe je Box (DOSBOX.INI: XMS_MEMORY_LIMIT) */
#define XMS_TOP  0x4000                 /* bis 64 MB (DPMI dahinter)     */
#define XMS_MAXPG (XMS_TOP - XMS_PG0)    /* 63.424 KB                     */
static int lpte_set(int t, unsigned long lp, unsigned long e);
static unsigned long lpte_get(int t, unsigned long lp);
#define XMS_PGN  (xms_lim[t] ? xms_lim[t] - 1 : XMS_KB / 4)
#define NXH      16
struct xmsh { unsigned base, npg; unsigned char used, lock; };
static struct xmsh xh[NBOX][NXH];
static unsigned char a20_glob[NBOX], a20_loc[NBOX], a20_on[NBOX], hma_used[NBOX];
static unsigned char umb_ok, umb_free[6];       /* Seiten C8..EF frei    */
static unsigned char umb_used[NBOX][6], umb_head[NBOX][6];

#define BIT(m, p)   ((m)[((p) - 0xC8) >> 3] & (1 << (((p) - 0xC8) & 7)))
#define BSET(m, p)  ((m)[((p) - 0xC8) >> 3] |= (unsigned char)(1 << (((p) - 0xC8) & 7)))
#define BCLR(m, p)  ((m)[((p) - 0xC8) >> 3] &= (unsigned char)~(1 << (((p) - 0xC8) & 7)))

/* EMS-Seitenrahmen (die Verwaltung steht in VEMS.SYS): die erste freie
   64-KB-Luecke ab C8000, auf 16 KB ausgerichtet, einmal fuer alle Boxen
   vor den UMBs; EMS_FRAME_LOCATION=NONE -> keiner, 64 KB mehr UMB */
extern unsigned char ems_none;
static char *hx2(char *o, unsigned v)  /* zwei Hexziffern                */
{
    o[0] = "0123456789ABCDEF"[(v >> 4) & 15];
    o[1] = "0123456789ABCDEF"[v & 15];
    return o + 2;
}

static void ems_pick_frame(void)        /* einmal, nach umb_scan          */
{
    char m[120], *o;
    unsigned p, i;
    if (ems_none)
        return;
    for (p = 0xC8; p + 16 <= 0xF0; p += 4) {
        for (i = 0; i < 16 && BIT(umb_free, p + i); i++)
            ;
        if (i == 16) {
            ems_frame = (unsigned char)p;
            break;
        }
    }
    /* DMESG: Lage des Rahmens bzw. warum keiner passt (freie 4-KB-Seiten
       C8-EF des oberen Speichers, als Bereiche) */
    o = m;
    {
        static const char t1[] = "EMS-Rahmen ";
        static const char t2[] = "EMS: kein 64-KB-Rahmen frei, oberer Speicher frei:";
        const char *t = ems_frame ? t1 : t2;
        while (*t)
            *o++ = *t++;
    }
    if (ems_frame) {
        o = hx2(o, ems_frame);
        *o++ = '0';
        *o++ = '0';
        *o++ = 'h';
    } else
        for (p = 0xC8; p < 0xF0 && o < m + sizeof(m) - 10; p++) {
            if (!BIT(umb_free, p) || (p > 0xC8 && BIT(umb_free, p - 1)))
                continue;
            for (i = p; i + 1 < 0xF0 && BIT(umb_free, i + 1); i++)
                ;
            *o++ = ' ';
            o = hx2(o, p);
            *o++ = '0';
            *o++ = '0';
            *o++ = '-';
            o = hx2(o, i);
            *o++ = 'F';
            *o++ = 'F';
        }
    *o++ = '\n';
    klog(KDATA, (unsigned)m, (unsigned)(o - m));
}

static unsigned long pte_get(int t, unsigned i)
{
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    return get32(SCRATCH2, i);
}

static void pte_set(int t, unsigned i, unsigned long e)
{
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    put32(SCRATCH2, i, e);
}

static void tlb(int t)                  /* Seitentabelle der laufenden Box geaendert */
{
    if (k2_get_cr3() == PG_LIN(pd_box[t]))
        k2_cr3((unsigned)k2_get_cr3(), (unsigned)(k2_get_cr3() >> 16));
}

static pg_t zero_page(pg_t p)
{
    if (p) {
        scratch_map(PG_LIN(p), 4095);
        zero_seg(SCRATCH, 2048);
    }
    return p;
}

static pg_t own_page(int t)             /* genullte eigene Seite (Tabellen,
                                           Verwaltung: unter 2 GB)        */
{
    return zero_page(vp_alloc(t));
}

static pg_t own_page_hi(int t)          /* genullte Seite fuer Box-Daten  */
{
    return zero_page(vp_alloc_hi(t));
}

static int a20_set(int t, int on)
{
    unsigned i;
    if (on && !hma_pg[t][0])
        for (i = 0; i < 16; i++)
            if (!(hma_pg[t][i] = own_page_hi(t))) {
                while (i--) {
                    vp_free(t, hma_pg[t][i]);
                    hma_pg[t][i] = 0;
                }
                return 0;
            }
    for (i = 0; i < 16; i++)
        pte_set(t, 0x100 + i, on ? PG_LIN(hma_pg[t][i]) | PTE_BOX
                                 : (pte_get(t, i) & ~0xFFFUL) | PTE_BOX);
    a20_on[t] = (unsigned char)on;
    tlb(t);
    return 1;
}

static void xms_end(int t)              /* aus v86_destroy               */
{
    unsigned i;
    for (i = 0; i < 16; i++)
        if (hma_pg[t][i]) {
            vp_free(t, hma_pg[t][i]);
            hma_pg[t][i] = 0;
        }
    for (i = 0; i < NXH; i++)
        xh[t][i].used = 0;
    a20_glob[t] = a20_loc[t] = a20_on[t] = hma_used[t] = 0;
    xms_lim[t] = 0;
    dp_lim[t] = 0;
    xms_snap[t] = 0;
    box_hk[t] = 0;
    idle_sens[t] = 0;
    for (i = 0; i < 6; i++)
        umb_used[t][i] = umb_head[t][i] = 0;
}

/* einmal: welche Seiten C8..EF sind frei? ROMs (55AA, Groesse * 512 ab
   C0000 in 2-KB-Schritten) und uneinheitliche Seiten scheiden aus */
static void umb_scan(void)
{
    static unsigned char rom[6];
    unsigned long a;
    unsigned p, k, n, i;
    unsigned char c;

    for (a = 0xC0000UL; a < 0xF0000UL; a += 2048) {
        scratch_map(a, 2047);
        if (rd8_k(0) == 0x55 && rd8_k(1) == 0xAA) {
            n = rd8_k(2);                       /* 512-Byte-Bloecke    */
            for (k = 0; k < (n + 7) / 8 + 1; k++) {
                p = (unsigned)((a + (unsigned long)k * 4096) >> 12);
                if (p >= 0xC8 && p < 0xF0)
                    BSET(rom, p);
            }
        }
    }
    /* SeaBIOS (QEMU, Proxmox) haelt Daten im E-Segment (zonelow, auch
       das SeaVGABIOS beim Moduswechsel) - dort keine UMBs, sonst
       ueberschreiben sich DOS und BIOS gegenseitig */
    scratch_map(0xF0000UL, 0xFFFF);
    for (i = 0; i < 0xFFF8; i++)
        if (rd8_k(i) == 'S' && rd8_k(i + 1) == 'e' && rd8_k(i + 2) == 'a' &&
            rd8_k(i + 3) == 'B' && rd8_k(i + 4) == 'I' && rd8_k(i + 5) == 'O') {
            for (p = 0xE0; p < 0xF0; p++)
                BSET(rom, p);
            break;
        }
    for (p = 0xC8; p < 0xF0; p++) {
        if (BIT(rom, p))
            continue;
        scratch_map(PG_LIN(p), 4095);
        c = rd8_k(0);
        if (c != 0 && c != 0xFF)
            continue;
        for (i = 1; i < 4096 && rd8_k(i) == c; i++)
            ;
        if (i == 4096)
            BSET(umb_free, p);
    }
    umb_ok = 1;
    ems_pick_frame();
}

static unsigned umb_run(int t, unsigned p)      /* freie Seiten ab p     */
{
    unsigned n = 0;
    while (p + n < 0xF0 && BIT(umb_free, p + n) && !BIT(umb_used[t], p + n) &&
           (!EFR(t) || p + n < EFR(t) || p + n >= EFR(t) + 16u))
        n++;
    return n;
}

/* EMB: Luecke fuer n Seiten im Adressraum der Box (erste passende) */
static unsigned emb_gap(int t, unsigned n, unsigned *largest)
{
    unsigned s, e, i, best = 0, found = 0, nx;
    s = XMS_PG0;
    for (;;) {
        for (i = 0; i < NXH; i++)               /* liegt s in einem Block? */
            if (xh[t][i].used && xh[t][i].npg && s >= xh[t][i].base &&
                s < xh[t][i].base + xh[t][i].npg)
                break;
        if (i < NXH) {
            s = xh[t][i].base + xh[t][i].npg;
            continue;
        }
        if (s >= XMS_PG0 + XMS_PGN)
            break;
        nx = XMS_PG0 + XMS_PGN;                 /* naechster Block dahinter */
        for (i = 0; i < NXH; i++)
            if (xh[t][i].used && xh[t][i].npg && xh[t][i].base > s && xh[t][i].base < nx)
                nx = xh[t][i].base;
        e = nx - s;
        if (e > best)
            best = e;
        if (!found && e >= n)
            found = s;
        s = nx;
    }
    if (largest)
        *largest = best;
    return found;
}

/* Seiten eines EMB: mit Auslagerungsdatei nur zugesagt, der Speicher kommt
   beim ersten Zugriff (vmem.c vm_res, wie DPMI 0501h) */
#define emb_map(t, base, n) vm_res((t), (base), (n), PTE_W | PTE_U)

static void emb_unmap(int t, unsigned base, unsigned n)
{
    unsigned long e;
    while (n--) {
        e = lpte_get(t, base + n);
        pte_drop(t, e);
        lpte_set(t, base + n, 0);
    }
}

static unsigned emb_free_pg(int t)
{
    unsigned i, u = 0;
    for (i = 0; i < NXH; i++)
        if (xh[t][i].used)
            u += xh[t][i].npg;
    return u >= XMS_PGN ? 0 : XMS_PGN - u;
}

/* Handle-Tabelle wie HIMEM fuer INT 2Fh 4309h (MS-DOS-MEM liest daraus
   XMS insgesamt/frei): Kopf (Kennung, Eintragsgroesse 10, Anzahl, Zeiger),
   je Eintrag Art (1 frei, 2 belegt, 4 leer), Sperren, Adresse und Groesse
   in KB. Der freie Rest der Box steht als ein Block hinter den belegten. */
static void xms_ent(unsigned *e, unsigned fl, unsigned lk, unsigned long ad, unsigned long kb)
{
    wr8(VBIOS, *e, (unsigned char)fl);
    wr8(VBIOS, *e + 1, (unsigned char)lk);
    wr16(VBIOS, *e + 2, (unsigned)ad);
    wr16(VBIOS, *e + 4, (unsigned)(ad >> 16));
    wr16(VBIOS, *e + 6, (unsigned)kb);
    wr16(VBIOS, *e + 8, (unsigned)(kb >> 16));
    *e += 10;
}

static void xms_table(int t)
{
    unsigned i, e = XMS_TAB + 16, s = XMS_PG0, nx, n = 0, u = 0;
    unsigned long bud = vm_room(), g;  /* Seiten, die das System hat */
    for (i = 0; i < NXH; i++)
        if (xh[t][i].used)
            u += xh[t][i].npg;
    if (xms_snap[t])                            /* fest wie die Gesamt- */
        bud = xms_snap[t] - 1 > u ? xms_snap[t] - 1 - u : 0;  /* groesse,
                                           die MEM aus LoL+45h (CMOS beim
                                           Programmstart) nimmt - sonst frei
                                           > gesamt, wenn der Cache seither
                                           Speicher abgab */
    wr8(VBIOS, XMS_TAB, 1);
    wr8(VBIOS, XMS_TAB + 1, 10);
    wr16(VBIOS, XMS_TAB + 4, XMS_TAB + 16);
    wr16(VBIOS, XMS_TAB + 6, VBIOS);
    for (i = 0; i < NXH; i++)                   /* belegte Bloecke       */
        if (xh[t][i].used) {
            xms_ent(&e, 2, xh[t][i].lock, (unsigned long)xh[t][i].base << 2,
                    (unsigned long)xh[t][i].npg << 2);
            n++;
        }
    /* oberer Speicher als belegter, gesperrter Block wie EMM386 unter
       HIMEM: MEM von MS-DOS rechnet XMS gesamt als 1 MB + Summe der Tabelle
       - konventionell - UMB - reserviert, nimmt also an, die UMBs kaemen
       aus dem erweiterten Speicher. Ohne den Block war XMS gesamt um die
       UMBs kleiner als frei („Verwendet“ negativ) */
    if (umb_ok) {
        for (g = 0, i = 0xC8; i < 0xF0; i++)
            if (BIT(umb_free, i) && (!EFR(t) || i < EFR(t) || i >= EFR(t) + 16u))
                g += 4;
        if (g) {
            xms_ent(&e, 2, 1, (unsigned long)(XMS_PG0 + XMS_PGN) << 2, g);
            n++;
        }
    }
    for (;;) {                                  /* freie Luecken einzeln, */
        for (i = 0; i < NXH; i++)               /* damit die Summe die    */
            if (xh[t][i].used && xh[t][i].npg && s >= xh[t][i].base &&  /* Grenze trifft */
                s < xh[t][i].base + xh[t][i].npg)
                break;
        if (i < NXH) {
            s = xh[t][i].base + xh[t][i].npg;
            continue;
        }
        if (s >= XMS_PG0 + XMS_PGN)
            break;
        nx = XMS_PG0 + XMS_PGN;
        for (i = 0; i < NXH; i++)
            if (xh[t][i].used && xh[t][i].npg && xh[t][i].base > s && xh[t][i].base < nx)
                nx = xh[t][i].base;
        g = nx - s;
        if (g > bud)                            /* mehr hat das System nicht */
            g = bud;
        bud -= g;
        if (g) {
            xms_ent(&e, 1, 0, (unsigned long)s << 2, g << 2);
            n++;
        }
        s = nx;
    }
    wr16(VBIOS, XMS_TAB + 2, n);
}

static void lwin(unsigned idx, unsigned long lin)  /* Fenster auf lineare Adresse der Box */
{
    struct desc *d = &gdt[idx];
    d->limit = 0xFFFF;
    d->base_lo = (unsigned short)lin;
    d->base_hi = (unsigned char)(lin >> 16);
    d->access = ACC_KDATA;
    d->rsv = (unsigned short)((lin >> 24) << 8);
}

/* Adresse fuer Move: Handle 0 = seg:off der Box, sonst Block + Versatz */
static int xaddr(int t, unsigned h, unsigned long off, unsigned long len,
                 unsigned long *lin)
{
    if (h == 0) {
        *lin = ((off >> 16) << 4) + (unsigned)off;
        return *lin + len <= 0x110000UL;
    }
    if (h > NXH || !xh[t][h - 1].used ||
        off + len > ((unsigned long)xh[t][h - 1].npg << 12))
        return 0;
    *lin = ((unsigned long)xh[t][h - 1].base << 12) + off;
    return 1;
}

#define XFAIL(c)  do { AX = 0; BL = (c); return; } while (0)

static void xms(struct v86_frame *f, int t)
{
    unsigned h = DX, i, n, lg;
    unsigned long kb, len, so, dof, sl, dl;
    unsigned ds = (unsigned)f->r.ds, si = (unsigned)f->esi;

    switch (AH) {
    case 0x00:                                  /* Version               */
        AX = 0x0300;
        BX = 0x0301;
        DX = dos_high;
        return;
    case 0x01:                                  /* HMA anfordern         */
        if (!dos_high)
            XFAIL(0x90);
        if (hma_used[t])
            XFAIL(0x91);
        hma_used[t] = 1;
        AX = 1;
        return;
    case 0x02:
        if (!hma_used[t])
            XFAIL(0x93);
        hma_used[t] = 0;
        AX = 1;
        return;
    case 0x03: case 0x05:                       /* A20 ein (global/lokal) */
        if (AH == 3)
            a20_glob[t] = 1;
        else
            a20_loc[t]++;
        if (!a20_on[t] && !a20_set(t, 1))
            XFAIL(0x82);
        AX = 1;
        return;
    case 0x04: case 0x06:                       /* A20 aus               */
        if (AH == 4)
            a20_glob[t] = 0;
        else if (a20_loc[t])
            a20_loc[t]--;
        if (a20_on[t] && !a20_glob[t] && !a20_loc[t])
            a20_set(t, 0);
        AX = 1;
        return;
    case 0x07:
        AX = a20_on[t];
        BL = 0;
        return;
    case 0x08: case 0x88:                       /* freier Speicher       */
        emb_gap(t, 0xFFFF, &lg);
        n = emb_free_pg(t);
        kb = vm_room();                             /* auch das System zaehlt */
        if (xms_snap[t]) {                          /* wie xms_table: fest  */
            i = XMS_PGN - n;                        /* aus der Gesamtgroesse */
            kb = xms_snap[t] - 1 > i ? xms_snap[t] - 1 - i : 0;  /* (LoL+45h) */
        }                                           /* - MEM rechnet beides */
        if (lg > kb) lg = (unsigned)kb;
        if (n > kb) n = (unsigned)kb;
        if (AH == 0x88) {
            f->eax = (unsigned long)lg << 2;
            f->edx = (unsigned long)n << 2;
            f->ecx = ((unsigned long)(XMS_PG0 + XMS_PGN) << 12) - 1;
        } else {
            AX = lg << 2;
            DX = n << 2;
        }
        BL = lg ? 0 : 0xA0;
        return;
    case 0x09: case 0x89:                       /* Block anlegen         */
        kb = AH == 0x89 ? f->edx : DX;
        if (kb > (unsigned long)XMS_PGN << 2)
            XFAIL(0xA0);
        n = (unsigned)((kb + 3) >> 2);
        for (i = 0; i < NXH && xh[t][i].used; i++)
            ;
        if (i == NXH)
            XFAIL(0xA1);
        h = n ? emb_gap(t, n, 0) : XMS_PG0;
        if (!h || (n && !emb_map(t, h, n)))
            XFAIL(0xA0);
        xh[t][i].base = h;
        xh[t][i].npg = n;
        xh[t][i].used = 1;
        xh[t][i].lock = 0;
        tlb(t);
        DX = i + 1;
        AX = 1;
        return;
    case 0x0A:                                  /* freigeben             */
        if (h == 0 || h > NXH || !xh[t][h - 1].used)
            XFAIL(0xA2);
        if (xh[t][h - 1].lock)
            XFAIL(0xAB);
        emb_unmap(t, xh[t][h - 1].base, xh[t][h - 1].npg);
        xh[t][h - 1].used = 0;
        tlb(t);
        AX = 1;
        return;
    case 0x0B:                                  /* kopieren (DS:SI)      */
        len = ((unsigned long)rd16(ds, si + 2) << 16) | rd16(ds, si);
        so  = ((unsigned long)rd16(ds, si + 8) << 16) | rd16(ds, si + 6);
        dof = ((unsigned long)rd16(ds, si + 14) << 16) | rd16(ds, si + 12);
        if (!xaddr(t, rd16(ds, si + 4), so, len, &sl))
            XFAIL(0xA4);
        if (!xaddr(t, rd16(ds, si + 10), dof, len, &dl))
            XFAIL(0xA6);
        while (len) {
            n = len > 0x8000UL ? 0x8000 : (unsigned)len;
            lwin(VWIN_IDX, sl);
            lwin(RWIN_IDX(t), dl);
            far_copy(RWIN_SEL(t), 0, VWIN, 0, n);
            sl += n;
            dl += n;
            len -= n;
        }
        AX = 1;
        BL = 0;
        return;
    case 0x0C:                                  /* sperren -> DX:BX      */
        if (h == 0 || h > NXH || !xh[t][h - 1].used)
            XFAIL(0xA2);
        if (xh[t][h - 1].lock == 255)
            XFAIL(0xAC);
        xh[t][h - 1].lock++;
        kb = (unsigned long)xh[t][h - 1].base << 12;
        DX = (unsigned)(kb >> 16);
        BX = (unsigned)kb;
        AX = 1;
        return;
    case 0x0D:
        if (h == 0 || h > NXH || !xh[t][h - 1].used)
            XFAIL(0xA2);
        if (!xh[t][h - 1].lock)
            XFAIL(0xAA);
        xh[t][h - 1].lock--;
        AX = 1;
        return;
    case 0x0E: case 0x8E:                       /* Angaben zum Block     */
        if (h == 0 || h > NXH || !xh[t][h - 1].used)
            XFAIL(0xA2);
        for (i = 0, n = 0; i < NXH; i++)
            if (!xh[t][i].used)
                n++;
        BH = xh[t][h - 1].lock;
        if (AH == 0x8E) {
            CX = n;
            f->edx = (unsigned long)xh[t][h - 1].npg << 2;
        } else {
            BL = (unsigned char)n;
            DX = xh[t][h - 1].npg << 2;
        }
        AX = 1;
        return;
    case 0x0F: case 0x8F: {                     /* Groesse aendern       */
        struct xmsh *x;
        kb = AH == 0x8F ? f->ebx : BX;
        if (h == 0 || h > NXH || !xh[t][h - 1].used)
            XFAIL(0xA2);
        x = &xh[t][h - 1];
        if (x->lock)
            XFAIL(0xAB);
        n = (unsigned)((kb + 3) >> 2);
        if (kb > (unsigned long)XMS_PGN << 2)
            XFAIL(0xA0);
        if (n < x->npg) {
            emb_unmap(t, x->base + n, x->npg - n);
            x->npg = n;
        } else if (n > x->npg) {                /* nur an Ort und Stelle */
            for (i = 0; i < NXH; i++)
                if (i != h - 1 && xh[t][i].used && xh[t][i].npg &&
                    xh[t][i].base < x->base + n && xh[t][i].base >= x->base)
                    XFAIL(0xA0);
            if (x->base + n > XMS_PG0 + XMS_PGN || !emb_map(t, x->base + x->npg, n - x->npg))
                XFAIL(0xA0);
            x->npg = n;
        }
        tlb(t);
        AX = 1;
        return;
    }
    case 0x10: {                                /* UMB anfordern (DX Par.) */
        unsigned p, best = 0, at = 0, need = (DX + 255) >> 8;
        if (!dos_umb)
            XFAIL(0xB1);
        if (!umb_ok)
            umb_scan();
        for (p = 0xC8; p < 0xF0; p++) {
            n = umb_run(t, p);
            if (n > best)
                best = n;
            if (!at && n >= need && need)
                at = p;
            if (n)
                p += n - 1;
        }
        if (!best) {
            DX = 0;
            XFAIL(0xB1);
        }
        if (!at) {
            DX = best << 8;
            XFAIL(0xB0);
        }
        for (p = 0; p < need; p++) {
            pg_t q = own_page_hi(t);
            if (!q) {
                while (p--) {
                    pte_drop(t, pte_get(t, at + p));   /* auch ausgelagert  */
                    pte_set(t, at + p, PG_LIN(at + p) | PTE_ROM);
                    BCLR(umb_used[t], at + p);
                }
                DX = 0;
                XFAIL(0xB1);
            }
            pte_set(t, at + p, PG_LIN(q) | PTE_BOX | PTE_OWN);
            BSET(umb_used[t], at + p);
        }
        BSET(umb_head[t], at);
        tlb(t);
        BX = at << 8;
        DX = need << 8;
        AX = 1;
        return;
    }
    case 0x11: {                                /* UMB freigeben (DX Seg.) */
        unsigned p = DX >> 8;
        if ((DX & 0xFF) || p < 0xC8 || p >= 0xF0 || !BIT(umb_head[t], p))
            XFAIL(0xB2);
        BCLR(umb_head[t], p);
        do {
            pte_drop(t, pte_get(t, p));
            pte_set(t, p, PG_LIN(p) | PTE_ROM);
            BCLR(umb_used[t], p);
            p++;
        } while (p < 0xF0 && BIT(umb_used[t], p) && !BIT(umb_head[t], p));
        tlb(t);
        AX = 1;
        return;
    }
    }
    XFAIL(0x80);                                /* nicht vorhanden       */
}

/* ---- DPMI 0.9 fuer die Box, Stufe 1 (wie VDPMI bei OS/2) ------------------
   Erkennung INT 2Fh 1687h (im Monitor, vor dem DOS), Einsprung F000:0510
   "ARPL E2h; RETF": das Programm laeuft danach in Ring 3 im Protected
   Mode der Box (gleiches CR3, eigene LDT-Seite statt der 16 Eintraege der
   Task-LDT). Ausnahmen/INT n aus Ring 3 kommen ueber start.asm (.pm) nach
   dpmi_trap: INT n trifft ein IDT-Tor mit DPL 0 -> #GP mit Fehlercode
   n*8+2. INT 31h = Dienste; andere INT n an den PM-Handler des Programms
   (0205h) oder, ohne Handler, an den Real Mode (V86): Rahmen sichern,
   Ruecksprung F000:0520 "ARPL E3h" holt ihn zurueck. Die Standard-PM-
   Vektoren zeigen auf Stummel "HLT; n; IRET(D)" im Stummel-Segment (HLT
   in Ring 3 = #GP), so koennen Programme zum alten Handler weiterreichen.
   Wechsel V86 <-> PM ueber Rueckgabe 2 an start.asm (der Rahmen wird
   umgeschrieben; esp0 der Boxen liegt 16 Byte tiefer, damit die vier
   V86-Segmentfelder auch ueber einem PM-Rahmen Platz haben).
   Speicher (0501h) ab 4 MB im Adressraum der Box, Seitentabellen dafuer
   mit PTE_OWN im Seitenverzeichnis. Noch nicht: Callbacks (0303h), Raw
   Switch (0306h), Ausnahme-Handler (0202h), Hardware-IRQs im PM. */
#define SI  (*(unsigned short *)&f->esi)
static void k2_lldt(unsigned sel);
#pragma aux k2_lldt = "lldt ax" parm [ax] modify exact [];
#define DP_SW     0x0510                /* Einsprung (Moduswechsel)      */
#define DP_BACK   0x0520                /* Ruecksprung aus dem Real Mode */
#define DP_STUB   0x0C00                /* Standard-PM-Vektoren (4 Byte) */
#define DPCT      6                     /* Schachtelung Real Mode        */
#define IDX(s)    ((s) >> 3)
#define CT_INT    1
#define CT_CALL   2                     /* 0300h-0302h                   */
#define CT_DOSAL  3                     /* 0100h                         */
#define CT_DOSFR  4                     /* 0101h                         */
#define CT_MOU    5                     /* Maus-Rueckruf aus dem PM      */
#define CT_DOS    6                     /* INT 21h (dosx.c)              */

static unsigned char dp_32[NBOX], dp_dep[NBOX];
static unsigned s40[NBOX];              /* Selektor fuer 40h (sel40)    */
unsigned dp_exss[NBOX];                /* Selektor des Ausnahme-Stapels  */
static unsigned dp_cbss[NBOX];         /* Selektor fuer den RM-Stapel (Callback) */
struct dpcb { unsigned short psel, ssel; unsigned long poff, soff; };
#define NCB       16
#define DP_CB     0x0700                /* Callback-Einspruenge (4 Byte) */
#define DP_CBRET  0x0548                /* Ruecksprung aus einem Callback */
#define CB(t, k)  ((struct dpcb __far *)MK_FP(SCRATCH, 1728 + (k) * 12))
#define DP_EXRET  0x0540                /* Ruecksprung aus einem Handler  */
#define RXV(n)    ((unsigned long __far *)MK_FP(SCRATCH, DP_RXV + (n) * 6))
#define EXV(t, n) ((unsigned long __far *)MK_FP(SCRATCH, 1536 + (n) * 6))
unsigned char dp_xf[NBOX];              /* XF_*: benutzt DPMI 1.0        */
unsigned dp_stub[NBOX];
static unsigned dp_rmseg[NBOX], dp_psp[NBOX];
static pg_t dp_ldt[NBOX];
pg_t dp_st[NBOX];                       /* LDT-Seite, Zustandsseite */
static struct desc dp_oldldt[NBOX];
/* Windows (Erweiterung "MS-DOS") braucht wie unter DOSX bis zu 8192
   Selektoren: dann 16 Seiten LDT am Stueck, Belegung in eigener Seite */
#define LDT_BIG   8192
static unsigned ldt_n[NBOX];           /* Eintraege (0 = LDT_N)          */
static pg_t dp_lbm[NBOX];              /* Belegung bei grosser LDT        */
#define LDTN(t)   (ldt_n[t] ? ldt_n[t] : LDT_N)
static int lm_get(int t, unsigned i)
{
    if (!dp_lbm[t])
        return dp_lmap[t][i >> 3] & (1 << (i & 7));
    scratch2_map(PG_LIN(dp_lbm[t]), 4095);
    return *(unsigned char __far *)MK_FP(SCRATCH2, i >> 3) & (1 << (i & 7));
}
/* ab hier kann ein Eintrag frei sein (ldt_alloc sucht nicht von vorn) */
static unsigned lm_hint[NBOX];
static void lm_set(int t, unsigned i, int on)
{
    unsigned char __far *b;
    if (!on && i < lm_hint[t])
        lm_hint[t] = i;
    if (!dp_lbm[t])
        b = &dp_lmap[t][i >> 3];
    else {
        scratch2_map(PG_LIN(dp_lbm[t]), 4095);
        b = (unsigned char __far *)MK_FP(SCRATCH2, i >> 3);
    }
    if (on)
        *b |= (unsigned char)(1 << (i & 7));
    else
        *b &= (unsigned char)~(1 << (i & 7));
}
struct dpm __far *dpm_tab;              /* NTASK x NDPM, eigenes Kernel-
                                           segment (DGROUP ist voll), beim
                                           ersten DPMI-Programm angelegt */
/* DPMI 0800h: eingeblendeter Geraetespeicher (z. B. linearer Bild-
   speicher einer VBE-2.0-Karte); Seiten ohne PTE_OWN, nie freigegeben */


/* 1/2/4 Byte mit einem Zugriff passender Breite (je Falle mehrfach:
   Befehl lesen, Stapel - byteweise mit 32-Bit-Schieben war es teuer) */
static unsigned long lrd(unsigned long lin, unsigned n)
{
    lwin(VWIN_IDX, lin);
    if (n == 1)
        return *(unsigned char __far *)MK_FP(VWIN, 0);
    if (n == 2)
        return *(unsigned short __far *)MK_FP(VWIN, 0);
    return *(unsigned long __far *)MK_FP(VWIN, 0);
}

/* Ohne Koprozessor (fpu_ok = 0) fuehrt jeder ESC-Befehl (D8h-DFh) zu
   #NM. Ein 386 ohne 387 unter DOS liess ihn ins Leere laufen: FNINIT und
   FNSTSW/FNSTCW schreiben nichts, die uebliche Probe (Wort vorbelegen,
   FNSTSW, Low-Byte 0?) meldet "keine FPU", und die Programme nehmen ihren
   Emulator. Bis 15.12.2026 brach die Box hier ab. Laenge des Befehls bei
   lin (mit Praefixen), 0 = kein ESC-Befehl. a32: 32-Bit-Adressierung. */
static unsigned esc_len(unsigned long lin, int a32)
{
    unsigned i, m, md, rm;
    unsigned char op = 0;
    for (i = 0; i < 14; i++) {
        op = (unsigned char)lrd(lin + i, 1);
        if (op == 0x67)
            a32 = !a32;
        else if (op != 0x66 && op != 0xF0 && op != 0x26 && op != 0x2E &&
                 op != 0x36 && op != 0x3E && op != 0x64 && op != 0x65)
            break;
    }
    if (op < 0xD8 || op > 0xDF)
        return 0;
    m = (unsigned)lrd(lin + ++i, 1);    /* ModRM                         */
    i++;
    md = m >> 6;
    rm = m & 7;
    if (md == 3)
        return i;
    if (a32) {
        if (rm == 4 && (lrd(lin + i++, 1) & 7) == 5 && md == 0)
            i += 4;                     /* SIB ohne Basis: disp32        */
        else if (rm == 5 && md == 0)
            i += 4;
        if (md == 1)
            i += 1;
        else if (md == 2)
            i += 4;
    } else {
        if (md == 0 && rm == 6)
            i += 2;
        else if (md == 1)
            i += 1;
        else if (md == 2)
            i += 2;
    }
    return i;
}

static void lwr(unsigned long lin, unsigned long v, unsigned n)
{
    lwin(VWIN_IDX, lin);
    if (n == 1)
        *(unsigned char __far *)MK_FP(VWIN, 0) = (unsigned char)v;
    else if (n == 2)
        *(unsigned short __far *)MK_FP(VWIN, 0) = (unsigned short)v;
    else
        *(unsigned long __far *)MK_FP(VWIN, 0) = v;
}

/* Basis des zuletzt gefragten Selektors (dp_trap liest je Falle CS):
   jede Aenderung der LDT laeuft ueber ldesc/ldt_free/dp31 und verwirft
   ihn */
#define NSBC 4                          /* je Selektor (sel >> 3) & 3    */
static unsigned sbc_sel[NSBC];
static signed char sbc_t = -1;          /* gilt fuer diese Box            */
static unsigned long sbc_base[NSBC];

static unsigned char __far *ldt_e(int t, unsigned i)      /* 8 Byte  */
{
    scratch_map(PG_LIN(dp_ldt[t]), LDTN(t) * 8 - 1);
    return (unsigned char __far *)MK_FP(SCRATCH, i * 8);
}

static void ldesc(int t, unsigned i, unsigned long base, unsigned long lim,
                  unsigned char acc, unsigned char fl)
{
    unsigned char __far *d = ldt_e(t, i);
    sbc_t = -1;
    if (lim > 0xFFFFFUL) {                      /* Seitengranularitaet  */
        lim >>= 12;
        fl |= 0x80;
    }
    d[0] = (unsigned char)lim;
    d[1] = (unsigned char)(lim >> 8);
    d[2] = (unsigned char)base;
    d[3] = (unsigned char)(base >> 8);
    d[4] = (unsigned char)(base >> 16);
    d[5] = acc;
    d[6] = (unsigned char)(fl | ((lim >> 16) & 0x0F));
    d[7] = (unsigned char)(base >> 24);
}

static unsigned long sel_base(int t, unsigned s)
{
    unsigned char __far *d;
    unsigned k;
    if (!(s & 4) || IDX(s) >= LDTN(t))
        return 0;
    k = (s >> 3) & (NSBC - 1);
    if (sbc_t == t && sbc_sel[k] == s)
        return sbc_base[k];
    if (sbc_t != t) {
        for (k = 0; k < NSBC; k++)
            sbc_sel[k] = 0;
        sbc_t = (signed char)t;
        k = (s >> 3) & (NSBC - 1);
    }
    d = ldt_e(t, IDX(s));
    sbc_base[k] = d[2] | ((unsigned long)d[3] << 8) | ((unsigned long)d[4] << 16) |
                  ((unsigned long)d[7] << 24);
    sbc_sel[k] = s;
    return sbc_base[k];
}

/* gueltiger Selektor der LDT; RPL zaehlt nicht (wirksam ist max(CPL, RPL),
   im Ring 3 also immer 3) - PROGMAN uebergibt Puffer mit RPL 2 (1CFEh),
   0006h lehnte sie ab, WINLDR rechnete mit CX:DX ins Leere weiter */
static int sel_ok(int t, unsigned s)
{
    return s == 0 || ((s & 4) && IDX(s) < LDTN(t) && lm_get(t, IDX(s)));
}

/* n am Stueck -> Index. Die Belegung einmal einblenden, volle Bytes
   ueberspringen, ab lm_hint suchen: KRNL von Windows holt Tausende
   Selektoren einzeln - vorher lief jede Suche von Eintrag 1 an mit einem
   Fensterwechsel je Bit (beim Start von Windows ~11 % der Zeit) */
/* Segmente, die Windows (KRNL __0000H ... __F000H) und DOS-Extender
   per DPMI 0002h holen: beim Wechsel in den PM schon angelegt */
static const unsigned dp_fixseg[] = {
    0x0000, 0x0040, 0xA000, 0xB000, 0xB800, 0xC000, 0xD000, 0xE000, 0xF000
};

/* DPMI 0.9: die ersten 16 Deskriptoren gehoeren den Programmen, die einen
   bestimmten Platz brauchen (000Dh) - DOSXNT von Visual C++ 1.5 (Phar Lap
   TNT) will feste Selektoren, sonst "err 10093". Wir vergeben sie nie
   (LDT_RES, v86int.h) */

static int ldt_alloc(int t, unsigned n)
{
    unsigned i, k, lim = LDTN(t), first = 0xFFFF;
    unsigned char __far *bm;
    if (dp_lbm[t]) {
        scratch2_map(PG_LIN(dp_lbm[t]), 4095);
        bm = (unsigned char __far *)MK_FP(SCRATCH2, 0);
    } else
        bm = (unsigned char __far *)dp_lmap[t];
    for (i = lm_hint[t] > LDT_RES ? lm_hint[t] : LDT_RES; i + n <= lim; ) {
        if (!(i & 7) && bm[i >> 3] == 0xFF) {
            i += 8;
            continue;
        }
        for (k = 0; k < n && !(bm[(i + k) >> 3] & (1 << ((i + k) & 7))); k++)
            ;
        if (k && first == 0xFFFF)
            first = i;
        if (k == n) {
            lm_hint[t] = first == i ? i + n : first;
            for (k = 0; k < n; k++) {
                lm_set(t, i + k, 1);
                ldesc(t, i + k, 0, 0, 0xF2, 0);  /* Daten, Basis 0, Laenge 1 */
            }
            return (int)i;
        }
        i += k + 1;
    }
    return -1;
}

static void ldt_free(int t, unsigned i)
{
    unsigned char __far *d;
    sbc_t = -1;
    lm_set(t, i, 0);
    d = ldt_e(t, i);
    d[5] = 0;
}

/* LDT-Alias fuer die Erweiterung "MS-DOS" (INT 2Fh 168Ah, AX = 0100h),
   wie DOSX von Windows 3.x: KRNL286/KRNL386 lesen und schreiben ihre
   Deskriptoren direkt. Die LDT-Seite ist bei AL_LP nur lesbar
   eingeblendet; jedes Schreiben ist ein Seitenfehler, den al_write
   nachbildet: Code/Daten bekommen DPL 3, Systemdeskriptoren (Tore)
   werden nicht vorhanden - so kommt kein Programm an Ring 0. */
#define AL_LP     0x7FFF0UL             /* lineare Seite (unter 2 GB)    */
#define DP_MSDOS  0x054C                /* Einsprung: HLT; RETF          */

static unsigned dp_alias[NBOX];        /* Selektor (0 = keiner)         */

static int ldt_grow(int t);
static unsigned al_get(int t)
{
    int i;
    unsigned k;
    if (dp_alias[t])
        return dp_alias[t];
    if (!ldt_grow(t) || (i = ldt_alloc(t, 1)) < 0)
        return 0;
    for (k = 0; k < LDTN(t) / 512; k++)
        if (!lpte_set(t, AL_LP + k, PG_LIN(dp_ldt[t] + k) | PTE_P | PTE_U)) {
            while (k--)
                lpte_set(t, AL_LP + k, 0);
            ldt_free(t, (unsigned)i);
            return 0;
        }
    tlb(t);
    ldesc(t, (unsigned)i, AL_LP << 12, LDTN(t) * 8 - 1, 0xF2, 0);
    return dp_alias[t] = SEL(i);
}

static void al_drop(int t)
{
    if (dp_alias[t]) {
        unsigned k;
        for (k = 0; k < LDT_BIG / 512; k++)
            lpte_set(t, AL_LP + k, 0);
        tlb(t);
        dp_alias[t] = 0;
    }
}

/* LDT auf LDT_BIG Eintraege (16 Seiten am Stueck, der GDT-Eintrag
   zeigt ueber den Kernel-Alias darauf) -> 0 kein Speicher. Gibt es 16
   Seiten am Stueck nicht (2 MB RAM: dann scheiterte 168Ah, und KRNL286
   schrieb ohne Alias ueber leere Selektoren in die IVT der Box), reichen
   8 oder 4 Seiten (4096/2048 Eintraege) - weniger Selektoren fuer Windows */
static int ldt_grow(int t)
{
    pg_t p, bm;
    unsigned i;
    struct desc *g;
    unsigned long b;
    unsigned np = LDT_BIG / 512;
    if (ldt_n[t])
        return 1;
    while (!(p = mem_alloc(np)) && !(swap_make_run(np) && (p = mem_alloc(np))))
        if ((np >>= 1) < 4)
            return 0;
    if (!(bm = own_page(t))) {
        mem_free(p, np);
        return 0;
    }
    v86_pg[t] += np;
    scratch_map(PG_LIN(p), 0xFFFF);
    for (i = 0; i < np * 1024; i++)
        put32(SCRATCH, i, 0);
    scratch2_map(PG_LIN(dp_ldt[t]), 4095);
    far_copy(SCRATCH, 0, SCRATCH2, 0, 4096);
    scratch2_map(PG_LIN(bm), 4095);
    for (i = 0; i < LDT_N / 8; i++)
        *(unsigned char __far *)MK_FP(SCRATCH2, i) = dp_lmap[t][i];
    vp_free(t, dp_ldt[t]);
    dp_ldt[t] = p;
    dp_lbm[t] = bm;
    ldt_n[t] = np * 512;
    g = &gdt[LDT_IDX(t)];
    b = KALIAS + PG_LIN(p);
    g->limit = np * 4096 - 1;
    g->base_lo = (unsigned short)b;
    g->base_hi = (unsigned char)(b >> 16);
    g->rsv = (unsigned short)((b >> 24) << 8);
    if (current == t)
        k2_lldt(LDT_SEL(t));
    sbc_t = -1;
    return 1;
}

/* n Byte (1/2/4) bei Stelle o der LDT schreiben, Eintraege pruefen */
static void al_put(int t, unsigned o, unsigned long v, unsigned n)
{
    unsigned char __far *d;
    unsigned i, e, e1 = (o + n - 1) >> 3;
    if ((unsigned long)o + n > (unsigned long)LDTN(t) * 8)
        return;
    d = ldt_e(t, 0);
    for (i = 0; i < n; i++, v >>= 8)
        d[o + i] = (unsigned char)v;
    for (e = o >> 3; e <= e1; e++) {
        unsigned char __far *x = d + e * 8;
        if (!e)
            continue;
        if (x[5] & 0x10)
            x[5] |= 0x60;                       /* Code/Daten: DPL 3     */
        else
            x[5] &= 0x7F;                       /* Tor/System: nicht da  */
        if (x[5] & 0x80)                        /* belegt (sonst gaebe     */
            lm_set(t, e, 1);                    /* ldt_alloc ihn aus) */
    }
    sbc_t = -1;
}

static unsigned long __far *al_reg(struct v86_frame *f, unsigned r)
{
    return (unsigned long __far *)&(&f->edi)[7 - r];
}

/* Seitenfehler beim Schreiben in den Alias -> 1 nachgebildet (MOV, STOS,
   MOVS, OR/AND/XOR, XCHG, POP r/m, BTS/BTR/BTC m,imm8 - KRNL386 schreibt
   Deskriptoren auch mit POP WORD [BX+5] und BTR WORD [BX+5],7) */
static int al_write(struct v86_frame *f, int t)
{
    unsigned long a = k2_cr2(), lin, v, old, src = 0;
    unsigned char op, o32 = dp_32[t], a32 = dp_32[t], rep = 0, m, md, rm, reg;
    unsigned i, w, ip0 = 0, alu = 0, sego = 1;
    unsigned short *sg = (unsigned short *)f;
    if (!dp_alias[t] || (a >> 12) < AL_LP || (a >> 12) >= AL_LP + LDT_BIG / 512 ||
        !(f->err & 2))
        return 0;
    lin = sel_base(t, (unsigned)f->r.cs) + (dp_32[t] ? f->r.eip : (unsigned)f->r.eip);
    for (i = 0; i < 15; i++) {
        op = (unsigned char)lrd(lin + i, 1);
        if (op == 0x66) o32 ^= 1;
        else if (op == 0x67) a32 ^= 1;
        else if (op == 0xF2 || op == 0xF3) rep = 1;
        else if (op == 0x26) sego = 0;
        else if (op == 0x2E || op == 0x36 || op == 0x3E || op == 0x64 || op == 0x65)
            sego = op == 0x2E ? 2 : op == 0x36 ? 3 : op == 0x3E ? 1 : op == 0x64 ? 4 : 5;
        else if (op != 0xF0)
            break;
    }
    ip0 = i;
    i++;
    w = (op & 1) ? (o32 ? 4 : 2) : 1;
    if (op == 0xAA || op == 0xAB || op == 0xA4 || op == 0xA5) {    /* STOS/MOVS */
        unsigned long cnt = a32 ? f->ecx : (f->ecx & 0xFFFF), d;
        if (rep && !cnt) {
            f->r.eip += i;
            return 1;
        }
        if (op >= 0xAA)
            v = *al_reg(f, 0);
        else {
            unsigned s = sego == 0 ? sg[0] : sego == 1 ? sg[1] : sego == 2 ? (unsigned)f->r.cs :
                         sego == 3 ? (unsigned)f->r.ss : sego == 4 ? sg[-1] : sg[-2];
            v = lrd(sel_base(t, s) + (a32 ? f->esi : (unsigned)f->esi), w);
        }
        al_put(t, (unsigned)(a - (AL_LP << 12)), v, w);
        d = (f->r.eflags & 0x400) ? 0 - (unsigned long)w : w;
        if (a32) {
            f->edi += d;
            if (op < 0xAA) f->esi += d;
        } else {
            f->edi = (f->edi & 0xFFFF0000UL) | ((unsigned)f->edi + (unsigned)d);
            if (op < 0xAA)
                f->esi = (f->esi & 0xFFFF0000UL) | ((unsigned)f->esi + (unsigned)d);
        }
        if (rep) {                              /* naechster Durchgang:  */
            cnt--;                              /* Befehl noch einmal    */
            f->ecx = a32 ? cnt : (f->ecx & 0xFFFF0000UL) | (unsigned)cnt;
            if (cnt)
                return 1;
        }
        f->r.eip += i;
        return 1;
    }
    if (op == 0xA2 || op == 0xA3) {             /* MOV moffs, AL/AX      */
        al_put(t, (unsigned)(a - (AL_LP << 12)), *al_reg(f, 0), w);
        f->r.eip += i + (a32 ? 4 : 2);
        return 1;
    }
    if (op == 0x0F && lrd(lin + i, 1) == 0xBA) {   /* BTS/BTR/BTC m, imm8 */
        unsigned b;
        i++;
        m = (unsigned char)lrd(lin + i++, 1);
        md = m >> 6;
        reg = (m >> 3) & 7;
        rm = m & 7;
        if (md == 3 || reg < 5)
            return 0;
        if (a32) {
            if (rm == 4 && (lrd(lin + i++, 1) & 7) == 5 && md == 0)
                i += 4;
            if (md == 0 && rm == 5) i += 4;
            else if (md == 1) i++;
            else if (md == 2) i += 4;
        } else {
            if (md == 0 && rm == 6) i += 2;
            else if (md == 1) i++;
            else if (md == 2) i += 2;
        }
        w = o32 ? 4 : 2;
        b = (unsigned)lrd(lin + i++, 1) & (w * 8 - 1);
        old = lrd(a, w);
        f->r.eflags &= ~1UL;
        if (old & (1UL << b))
            f->r.eflags |= 1;
        v = reg == 5 ? old | (1UL << b) : reg == 6 ? old & ~(1UL << b) : old ^ (1UL << b);
        al_put(t, (unsigned)(a - (AL_LP << 12)), v, w);
        f->r.eip += i;
        return 1;
    }
    if (!(op == 0x88 || op == 0x89 || op == 0xC6 || op == 0xC7 || op == 0x80 ||
          op == 0x81 || op == 0x83 || op == 0x08 || op == 0x09 || op == 0x20 ||
          op == 0x21 || op == 0x30 || op == 0x31 || op == 0x86 || op == 0x87 ||
          op == 0x8F))                          /* POP r/m (KRNL386)     */
        return 0;
    m = (unsigned char)lrd(lin + i++, 1);
    md = m >> 6;
    rm = m & 7;
    reg = (m >> 3) & 7;
    if (md == 3)
        return 0;
    if (a32) {
        if (rm == 4 && (lrd(lin + i++, 1) & 7) == 5 && md == 0)
            i += 4;
        if (md == 0 && rm == 5) i += 4;
        else if (md == 1) i++;
        else if (md == 2) i += 4;
    } else {
        if (md == 0 && rm == 6) i += 2;
        else if (md == 1) i++;
        else if (md == 2) i += 2;
    }
    if (op == 0x8F) {                           /* POP r/m: vom Stapel    */
        unsigned long sp = dp_32[t] ? f->r.esp : (unsigned)f->r.esp;
        if (reg)
            return 0;
        v = lrd(sel_base(t, (unsigned)f->r.ss) + sp, w);
        al_put(t, (unsigned)(a - (AL_LP << 12)), v, w);
        if (dp_32[t])
            f->r.esp += w;
        else
            f->r.esp = (f->r.esp & 0xFFFF0000UL) | ((unsigned)f->r.esp + w);
        f->r.eip += i;
        return 1;
    }
    old = lrd(a, w);
    if (op == 0xC6 || op == 0xC7) {
        v = lrd(lin + i, w);
        i += w;
    } else if (op >= 0x80 && op <= 0x83) {
        if (op == 0x83) {
            v = lrd(lin + i++, 1);
            if (v & 0x80)
                v |= 0xFFFFFF00UL;
        } else {
            v = lrd(lin + i, w);
            i += w;
        }
        alu = reg == 1 ? 1 : reg == 4 ? 2 : reg == 6 ? 3 : 9;
    } else {
        src = *al_reg(f, w == 1 ? reg & 3 : reg);
        if (w == 1 && reg >= 4)
            src >>= 8;
        v = src;
        alu = op == 0x08 || op == 0x09 ? 1 : op == 0x20 || op == 0x21 ? 2 :
              op == 0x30 || op == 0x31 ? 3 : 0;
    }
    if (alu == 9)                               /* ADD, SUB ... nicht    */
        return 0;
    if (alu == 1) v |= old;
    else if (alu == 2) v &= old;
    else if (alu == 3) v ^= old;
    if (op == 0x86 || op == 0x87) {             /* XCHG: alter Wert ins Reg. */
        unsigned long __far *r = al_reg(f, w == 1 ? reg & 3 : reg);
        if (w == 1)
            *r = (*r & (reg >= 4 ? 0xFFFF00FFUL : 0xFFFFFF00UL)) |
                 ((old & 0xFF) << (reg >= 4 ? 8 : 0));
        else if (w == 2)
            *r = (*r & 0xFFFF0000UL) | (old & 0xFFFF);
        else
            *r = old;
    }
    if (alu) {                                  /* ZF/SF wie die CPU      */
        unsigned long mk = w == 1 ? 0xFF : w == 2 ? 0xFFFF : 0xFFFFFFFFUL;
        f->r.eflags &= ~0x8C5UL;                /* CF PF ZF SF OF         */
        if (!(v & mk)) f->r.eflags |= 0x40;
        if (v & (mk ^ (mk >> 1))) f->r.eflags |= 0x80;
    }
    al_put(t, (unsigned)(a - (AL_LP << 12)), v, w);
    f->r.eip += i;
    (void)ip0;
    return 1;
}

static struct dpctx __far *ctx(int t, unsigned k)
{
    scratch_map(PG_LIN(dp_st[t]), 4095);
    return (struct dpctx __far *)MK_FP(SCRATCH, DPCTX_AT(k));
}

static unsigned long __far *pmvec(int t, unsigned n)    /* Offset, dann Sel */
{
    scratch_map(PG_LIN(dp_st[t]), 4095);
    return (unsigned long __far *)MK_FP(SCRATCH, n * 6);
}

/* Seitentabelle fuer die lineare Seite lp der Box (ab 4 MB eigene) */
static int lpte_set(int t, unsigned long lp, unsigned long e)
{
    unsigned pdi = (unsigned)(lp >> 10);
    unsigned long pde;
    pg_t pt;
    scratch2_map(PG_LIN(pd_box[t]), 4095);
    pde = get32(SCRATCH2, pdi);
    if (!(pde & PTE_P)) {
        if (!e || !(pt = own_page(t)))
            return !e;
        scratch2_map(PG_LIN(pd_box[t]), 4095);
        put32(SCRATCH2, pdi, PG_LIN(pt) | PTE_BOX | PTE_OWN);
        pde = PG_LIN(pt);
    }
    scratch2_map(pde & ~0xFFFUL, 4095);
    put32(SCRATCH2, (unsigned)(lp & 0x3FF), e);
    return 1;
}

static unsigned long lpte_get(int t, unsigned long lp)
{
    unsigned long pde;
    scratch2_map(PG_LIN(pd_box[t]), 4095);
    pde = get32(SCRATCH2, (unsigned)(lp >> 10));
    if (!(pde & PTE_P))
        return 0;
    scratch2_map(pde & ~0xFFFUL, 4095);
    return get32(SCRATCH2, (unsigned)(lp & 0x3FF));
}

static void dmem_unmap(int t, unsigned long lp, unsigned long n)
{
    unsigned long e;
    while (n--) {
        e = lpte_get(t, lp + n);
        if (!e)
            continue;
        if ((e & (PTE_P | PTE_OWN)) != PTE_P)   /* nur eingeblendet (0508h, */
            pte_drop(t, e);                     /* 0509h): gehoert dem Block */
        lpte_set(t, lp + n, 0);                 /* nicht                 */
    }
}

static int dmem_map(int t, unsigned long lp, unsigned long n)
{
    unsigned long i;
    pg_t p;
    for (i = 0; i < n; i++)
        if (!(p = own_page_hi(t)) || !lpte_set(t, lp + i, PG_LIN(p) | PTE_BOX | PTE_OWN)) {
            if (p)
                vp_free(t, p);
            dmem_unmap(t, lp, i);
            return 0;
        }
    return 1;
}

/* DPMI-Speicher (0501h/0503h) nur reservieren: Eintraege ohne P mit
   PTE_LAZY, die Seiten holt swap_pf beim ersten Zugriff. KRNL von Windows
   nimmt sich mit 0500h/0501h allen freien Speicher - jede Seite sofort zu
   holen und zu nullen kostete in 86Box (P3B-F, 64 MB) gut 1 s beim Start */
static int dmem_res(int t, unsigned long lp, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++)
        if (!lpte_set(t, lp + i, PTE_LAZY | PTE_W | PTE_U | PTE_OWN)) {
            lazy_pg += i;
            dmem_unmap(t, lp, i);
            return 0;
        }
    lazy_pg += n;
    return 1;
}

/* frei fuer DPMI in dieser Box: wie vm_room (vmem.c), hoechstens bis zur
   Grenze aus DOSBOX.INI (DPMI_MEMORY_LIMIT, wie OS/2 in MB) */
static unsigned long dmem_room(int t)
{
    unsigned long fr = vm_room(), lim, used = 0;
    unsigned k;
    if (!dp_lim[t] || dp_lim[t] == 0xFFFF)
        return fr;
    lim = (unsigned long)(dp_lim[t] - 1) << 8;
    for (k = 0; k < NDPM; k++)
        used += DPM(t, k).npg;
    scratch_map(PG_LIN(dp_st[t]), 4095);        /* ohne nicht zugesagte  */
    used -= *(unsigned long __far *)MK_FP(SCRATCH, DP_UNC);
    lim = lim > used ? lim - used : 0;
    return lim < fr ? lim : fr;
}

#define DPHYS_LP 0x30000UL              /* 0800h-Einblendungen ab 768 MB */
/* Luecke fuer n Seiten ab 64 MB (Seite 4000h, darunter XMS), bis VM_LP
   (EMS, knapp unter 1 GB) */
static unsigned long dmem_gap_at(int t, unsigned long n, unsigned long s);
static unsigned long dmem_gap(int t, unsigned long n)
{
    return dmem_gap_at(t, n, XMS_TOP);
}
static unsigned long dmem_gap_at(int t, unsigned long n, unsigned long s)
{
    unsigned i;
again:
    for (i = 0; i < NDPM; i++)
        if (DPM(t, i).npg && s < DPM(t, i).lpg + DPM(t, i).npg &&
            s + n > DPM(t, i).lpg) {
            s = DPM(t, i).lpg + DPM(t, i).npg;
            goto again;
        }
    for (i = 0; i < NDPP; i++)
        if (dp_phys[t][i].npg && s < dp_phys[t][i].lpg + dp_phys[t][i].npg &&
            s + n > dp_phys[t][i].lpg) {
            s = dp_phys[t][i].lpg + dp_phys[t][i].npg;
            goto again;
        }
    return s + n <= VM_LP ? s : 0;
}

static void dphys_unmap(int t, unsigned i)
{
    unsigned long k;
    for (k = 0; k < dp_phys[t][i].npg; k++)
        lpte_set(t, dp_phys[t][i].lpg + k, 0);
    dp_phys[t][i].npg = 0;
}

/* Ein DPMI-Programm startet per 4Bh ein zweites (CL.EXE von C/C++ 7.0,
   32 Bit, den Linker, 16 Bit): das erste wartet im Real-Mode-Teil von DOS,
   sein Zustand kommt in eine eigene Seite, das zweite bekommt eine frische
   LDT und Zustandsseite. Die Bloecke beider stehen in derselben Tabelle;
   die Bits hier sagen, welche dem wartenden gehoeren. Beliebig tief, die
   Seite nennt die naechste. Nicht mit grosser LDT (Windows) - dort bleibt
   es bei der Absage. */
#define NSTW 9
#define NSTB 7
struct dpnst {
    pg_t next, ldt, st;
    unsigned w[NSTW];
    unsigned char b[NSTB], phys[NDPP], lmap[LDT_N / 8], blk[NDPM / 8];
};
#define NST(t) (scratch2_map(PG_LIN(dp_nest[t]), 4095), \
                (struct dpnst __far *)MK_FP(SCRATCH2, 0))

/* am Ende der Datei (Lage der Spruenge, tools/wrapcheck.py) */
static void nst_copy(int t, struct dpnst __far *n, int in);
static void nst_pop(int t);
static int nst_has(int t, unsigned i);
static void dp_wstub(int t);
/* GDT-Eintrag der LDT auf die Seite dp_ldt[t] */
static void dp_setldt(int t)
{
    struct desc *g = &gdt[LDT_IDX(t)];
    unsigned long b = KALIAS + PG_LIN(dp_ldt[t]);
    g->limit = LDT_N * 8 - 1;
    g->base_lo = (unsigned short)b;
    g->base_hi = (unsigned char)(b >> 16);
    g->access = 0x82;
    g->rsv = (unsigned short)((b >> 24) << 8);
}

static int nst_push(int t)
{
    struct dpnst __far *n;
    pg_t p, old = dp_nest[t];
    unsigned i;
    if (!dp_dep[t] || ldt_n[t] || dp_alias[t] || redir_psp(t) == dp_psp[t] ||
        !(p = own_page(t)))
        return 0;
    dp_nest[t] = p;
    n = NST(t);
    n->next = old;
    n->ldt = dp_ldt[t];
    n->st = dp_st[t];
    nst_copy(t, n, 0);
    for (i = 0; i < NDPM; i++)
        if (DPM(t, i).npg)
            n->blk[i >> 3] |= (unsigned char)(1 << (i & 7));
    for (i = 0; i < NDPP; i++)
        n->phys[i] = dp_phys[t][i].npg != 0;
    dp_ldt[t] = dp_st[t] = 0;                   /* dp_npatch: haengt an   */
    dp_on[t] = dp_inirq[t] = pvi_t[t] = 0;
    return 1;
}

static void dpmi_end(int t)             /* Programm fertig / Box zu      */
{
    unsigned i;
    dp_inirq[t] = 0;
    dp_npatch[t] = 0;
    cli_dt = -1;
    pvi_t[t] = 0;
    vidle[t] = 0;
    vdd_event(t, VDD_EV_PMEND, 0);
    if (!dp_on[t])
        return;
    for (i = 0; dpm_tab && i < NDPM; i++)
        if (DPM(t, i).npg && !nst_has(t, i)) {
            dmem_unmap(t, DPM(t, i).lpg, DPM(t, i).npg);
            DPM(t, i).npg = 0;
        }
    for (i = 0; i < NDPP; i++)
        if (dp_phys[t][i].npg && !nst_has(t, NDPM + i)) {
            dphys_unmap(t, i);
        }
    i = dp_xf[t] & (XF_DEV | XF_PIN);
    if (!dp_nest[t]) {
        if (i & XF_PIN)
            dpx_end(t);
        i = 0;
    }
    dp_xf[t] = 0;
    al_drop(t);
    gdt[LDT_IDX(t)] = dp_oldldt[t];     /* wieder die Task-LDT          */
    TSS(t)->ldt = 0;
    if (current == t)
        k2_lldt(LDT_SEL(t));
    if (ldt_n[t]) {                     /* grosse LDT (Windows)          */
        mem_free(dp_ldt[t], ldt_n[t] / 512);
        v86_pg[t] -= ldt_n[t] / 512;
        vp_free(t, dp_lbm[t]);
        dp_lbm[t] = 0;
        ldt_n[t] = 0;
    } else
        vp_free(t, dp_ldt[t]);
    vp_free(t, dp_st[t]);
    dp_ldt[t] = dp_st[t] = 0;
    sbc_t = -1;
    dp_on[t] = dp_dep[t] = 0;
    if (dp_nest[t]) {
        nst_pop(t);
        dp_xf[t] |= (unsigned char)i;           /* raeumt der letzte auf */
    }
    tlb(t);
}

/* Moduswechsel (Einsprung F000:0510 per Fernaufruf aus dem Real Mode).
   AX Bit 0 = 32-Bit-Programm, ES = Speicher fuer den Host (DP_RMSTK). */
static unsigned dp_switch(struct v86_frame *f, int t)
{
    unsigned rcs, rip, i, ci, di_, si_, ei, pi, k;
    unsigned long sp = (unsigned)f->r.esp;
    unsigned ss = (unsigned)f->r.ss;

    rip = rd16(ss, (unsigned)sp);               /* Ruecksprung (RETF)    */
    rcs = rd16(ss, (unsigned)sp + 2);
    if (!dpm_tab) {                             /* Blocktabelle (genullt) */
        unsigned sel = kseg_alloc((unsigned long)NBOX * NDPM * sizeof(struct dpm));
        /* 16 KB am Stueck: mit 4 MB oft nur verstreut frei - dann wie
           ldt_grow freiraeumen, sonst endete WIN ohne Meldung */
        if (!sel && swap_make_run(PAGES((unsigned long)NBOX * NDPM * sizeof(struct dpm))))
            sel = kseg_alloc((unsigned long)NBOX * NDPM * sizeof(struct dpm));
        if (sel) {
            unsigned long __far *z = MK_FP(sel, 0);
            for (i = 0; i < NBOX * NDPM * sizeof(struct dpm) / 4; i++)
                z[i] = 0;
            dpm_tab = MK_FP(sel, 0);
        }
    }
    if ((dp_on[t] && !nst_push(t)) || !dpm_tab || !(dp_ldt[t] = own_page(t)) ||
        !(dp_st[t] = own_page(t))) {
        if (!dp_on[t] && dp_ldt[t]) {
            vp_free(t, dp_ldt[t]);
            dp_ldt[t] = 0;
        }
        if (!dp_on[t] && dp_nest[t])
            nst_pop(t);
        f->r.eflags |= 1;                       /* CF: geht nicht        */
        return 0;
    }
    for (i = 0; i < LDT_N / 8; i++)
        dp_lmap[t][i] = 0;
    lm_hint[t] = 1;
    dp_32[t] = (unsigned char)(AX & 1);
    dp_rmseg[t] = (unsigned)f->r.es;
    dp_dep[t] = 0;
    dp_xf[t] &= dp_nest[t] ? XF_DEV : 0;        /* (Bloecke des wartenden) */
    dp_psp[t] = redir_psp(t);
    /* LDT der Task umbiegen (Basis = Kernel-Alias der Seite) */
    if (!dp_nest[t])
        dp_oldldt[t] = gdt[LDT_IDX(t)];
    dp_setldt(t);
    if (pvi_ok < 0)                             /* PVI: CPUID 1, EDX Bit 1 */
        pvi_ok = (signed char)(cpu_flid() && (cpu_feat() & 2));
    pvi_back[t] = get_ticks();                  /* erst 1 s lernen (POPF) */
    TSS(t)->ldt = LDT_SEL(t);                    /* (das TSS der Box hatte
                                                   0: nach jedem Taskwechsel
                                                   war LDTR leer -> #GP) */
    k2_lldt(LDT_SEL(t));                        /* LDTR neu laden        */
    ci = ldt_alloc(t, 1);
    ldesc(t, ci, (unsigned long)rcs << 4, 0xFFFF, 0xFA, 0);
    di_ = ldt_alloc(t, 1);
    ldesc(t, di_, (unsigned long)(unsigned)f->r.ds << 4, 0xFFFF, 0xF2, 0);
    si_ = ldt_alloc(t, 1);
    ldesc(t, si_, (unsigned long)ss << 4, 0xFFFF, 0xF2, 0);
    pi = ldt_alloc(t, 1);
    ldesc(t, pi, (unsigned long)dp_psp[t] << 4, 0xFF, 0xF2, 0);
    ei = ldt_alloc(t, 1);                       /* Umgebung: PSP:2Ch -> Sel */
    k = rd16(dp_psp[t], 0x2C);
    ldesc(t, ei, (unsigned long)k << 4, 0x7FFF, 0xF2, 0);
    wr16(dp_psp[t], 0x2C, SEL(ei));
    k = ldt_alloc(t, 1);                        /* Stummel-Segment F000  */
    ldesc(t, k, 0xF0000UL, 0xFFFF, 0xFA, 0);
    dp_stub[t] = SEL(k);
    /* Selektoren fuer DPMI 0002h gleich anlegen (6.6): KRNL386 uebernimmt
       nach 168Ah alle freien LDT-Eintraege in eine eigene Freiliste - ein
       spaeter vom Wirt vergebener 0002h-Selektor (F000h) landete in dieser
       Liste und wurde von KRNL ueberschrieben (86Box: #GP beim Lesen von
       F000:FFFE). 0002h findet diese hier ueber den Vergleich unten. */
    for (i = 0; i < sizeof(dp_fixseg) / sizeof(dp_fixseg[0]); i++)
        if ((int)(k = (unsigned)ldt_alloc(t, 1)) >= 0)
            ldesc(t, k, (unsigned long)dp_fixseg[i] << 4, 0xFFFF, 0xF2, 0);
    /* Standard-PM-Vektoren: Stummel "HLT; n; IRET(D)" in der BIOS-Seite */
    dp_wstub(t);
    for (i = 0; i < 256; i++) {
        unsigned long __far *v = pmvec(t, i);
        v[0] = DP_STUB + i * 4;
        *(unsigned short __far *)((char __far *)v + 4) = dp_stub[t];
    }
    pm_hk[t] = 0;
    scratch_map(pte_get(t, 0xF0) & ~0xFFFUL, 4095);
    for (i = 0; i < 32; i++)                    /* Standard: HLT -> Ende  */
        put32(SCRATCH, (DP_EXC >> 2) + i, 0x909090F4UL);
    put32(SCRATCH, DP_EXRET >> 2, 0x909090F4UL);
    put32(SCRATCH, DP_EXRX >> 2, 0x909090F4UL);
    put32(SCRATCH, DP_MSDOS >> 2, 0x909090F4UL);    /* "MS-DOS" (168Ah) */
    scratch_map(PG_LIN(dp_st[t]), 4095);
    for (i = 0; i < 32; i++) {
        RXV(i)[0] = EXV(t, i)[0] = DP_EXC + i * 4;
        *(unsigned short __far *)((char __far *)EXV(t, i) + 4) = dp_stub[t];
        *(unsigned short __far *)((char __far *)RXV(i) + 4) = dp_stub[t];
    }
    dp_exss[t] = dp_cbss[t] = 0;
    for (i = 0; i < NCB; i++)
        CB(t, i)->psel = 0;
    dosx_init(dp_st[t], DP_PSPSEL);
    dp_on[t] = 1;
    /* Ausnahme-Stapel gleich anlegen, nicht erst bei der ersten
       Ausnahme: KRNL386 schreibt Deskriptoren selbst ueber den LDT-Alias
       und hielt den spaeter belegten Eintrag fuer frei - der Stapel
       wurde ueberschrieben, das IRETD in den Handler endete in einer
       Kernel-Panik (#GP 008Ch) */
    dp_exstack(t);
    s40[t] = 0;                                 /* neue LDT              */
    /* Rahmen: weiter im PM hinter dem Fernaufruf */
    f->r.eip = rip;
    f->r.cs = SEL(ci);
    f->r.esp = (sp + 4) & 0xFFFF;
    f->r.ss = SEL(si_);
    f->r.eflags = (f->r.eflags & 0x0CD4UL) | FL_IF | 2;  /* VM aus, CF 0 */
    f->r.ds = SEL(di_);
    f->r.es = SEL(pi);
    f->r.fs = f->r.gs = 0;
    /* obere Haelften leer: 16-Bit-Code, der sich als 32 Bit anmeldet
       (DOSX16 von Microsoft), setzt nur 16 Bit und uebergibt mit INT 21h
       sonst, was das Elternprogramm oben stehen liess */
    for (i = 0; i < 8; i++)
        if (i != 3)                             /* (3 = ESP des Kernels)  */
            (&f->edi)[i] &= 0xFFFFUL;
    vfl[t] |= FL_IF;
    return 2;
}

/* PM-Zustand aus dem Rahmen sichern (fs/gs liegen unter dem Rahmen) */
static struct dpctx __far *ctx_push(struct v86_frame *f, int t, unsigned type)
{
    struct dpctx __far *c;
    unsigned short *seg = (unsigned short *)f;
    unsigned i;
    if (dp_dep[t] >= DPCT)
        return 0;
    c = ctx(t, dp_dep[t]++);
    c->type = type;
    c->eip = f->r.eip;
    c->cs = (unsigned short)f->r.cs;
    c->eflags = f->r.eflags;
    c->esp = f->r.esp;
    c->ss = (unsigned short)f->r.ss;
    c->es = seg[0];
    c->ds = seg[1];
    c->fs = seg[-1];
    c->gs = seg[-2];
    for (i = 0; i < 8; i++)
        c->r[i] = (&f->edi)[i];
    return c;
}

/* Real Mode vorbereiten: Stapel (Host-Bereich je Ebene 128 Byte), Rueck-
   sprung F000:0520 (mit FLAGS bei iret = 1), dann cs:ip */
static unsigned rm_go(struct v86_frame *f, int t, unsigned cs, unsigned ip,
                      unsigned ss, unsigned sp, int iret)
{
    if (!ss) {
        ss = dp_rmseg[t];
        sp = DP_RMSTK - (dp_dep[t] - 1) * 128;
    }
    f->r.ss = ss;
    f->r.esp = sp;
    if (iret)
        push16(&f->r, (unsigned)(f->r.eflags & 0x0CD5) | 0x0202);
    push16(&f->r, VBIOS);
    push16(&f->r, DP_BACK);
    f->r.cs = cs;
    f->r.eip = ip;
    f->r.eflags = (f->r.eflags & 0x0CD5UL) | 0x20000UL | FL_IF | 2;  /* VM */
    vfl[t] &= ~FL_IF;                           /* wie INT: IF aus       */
    return 2;
}

static unsigned dp31(struct v86_frame *f, int t);

/* Segment -> Selektor (0002h, PSP aus 51h/62h): gleiches Segment, wie die
   Spezifikation, derselbe Selektor - auch wenn die CPU ihn schon als
   benutzt markiert hat (RTM erkennt seine Programme am PSP-Selektor); 0 =
   keiner frei */
static unsigned seg_sel(int t, unsigned seg)
{
    unsigned char __far *bm, __far *d;          /* Beide Fenster einmal  */
    unsigned k;                                 /* (vorher je Eintrag    */
    if (dp_lbm[t]) {                            /* umgelegt)             */
        scratch2_map(PG_LIN(dp_lbm[t]), 4095);
        bm = MK_FP(SCRATCH2, 0);
    } else
        bm = (unsigned char __far *)dp_lmap[t];
    ldt_e(t, 0);
    for (k = 1; k < LDTN(t); k++) {
        if (!(k & 7) && !bm[k >> 3]) {
            k += 7;
            continue;
        }
        if (!(bm[k >> 3] & (1 << (k & 7))))
            continue;
        d = MK_FP(SCRATCH, k * 8);
        if ((d[5] | 1) == 0xF3 && d[6] == 0 && d[7] == 0 && d[0] == 0xFF &&
            d[1] == 0xFF && *(unsigned short __far *)(d + 2) == (unsigned)(seg << 4) &&
            d[4] == (unsigned char)(seg >> 12))
            return SEL(k);
    }
    if ((k = (unsigned)ldt_alloc(t, 1)) == 0xFFFF)
        return 0;
    ldesc(t, k, (unsigned long)seg << 4, 0xFFFF, 0xF2, 0);
    return SEL(k);
}

/* Fuer dosx.c (INT 21h aus dem PM): Basis eines Selektors (0 = keiner),
   Segment -> Selektor (der PSP behaelt seinen), INT 31h */
unsigned long __far v86_selb(int t, unsigned s)
{
    return s && sel_ok(t, s) ? sel_base(t, s) : 0;
}

unsigned __far v86_segsel(int t, unsigned seg)
{
    return seg == dp_psp[t] ? DP_PSPSEL : seg_sel(t, seg);
}

/* Laenge laut Deskriptor (Grenze + 1, ohne Seitengranularitaet) */
static unsigned long sel_len(int t, unsigned s)
{
    unsigned char __far *d = ldt_e(t, IDX(s));
    return (((unsigned long)(d[6] & 15) << 16) | *(unsigned short __far *)d) + 1;
}

/* DOS-Block an Selektoren: genaue Grenze (Microsofts DOSX16 zaehlt die
   Eintraege seiner Tabelle per LSL - mit 64 KB lief die Suche endlos);
   16-Bit-Programme bekommen ab 64 KB einen Selektor je 64 KB, der erste
   gilt fuer den ganzen Block (DPMI 0100h, Windows bei INT 21h 48h) */
static unsigned blk_sel(int t, unsigned long b, unsigned long n)
{
    unsigned i, m = dp_32[t] || !n ? 1 : (unsigned)((n - 1) >> 16) + 1;
    int k = ldt_alloc(t, m);
    if (k < 0)
        return 0;
    for (i = 0; i < m; i++, b += 0x10000UL, n -= 0x10000UL)
        ldesc(t, (unsigned)k + i, b, !i || n < 0x10000UL ? n - 1 : 0xFFFF, 0xF2, 0);
    return SEL(k);
}

static void blk_free(int t, unsigned s)
{
    unsigned m = dp_32[t] ? 1 : (unsigned)((sel_len(t, s) - 1) >> 16) + 1, i;
    for (i = IDX(s); m && i < LDTN(t); m--, i++)
        ldt_free(t, i);
}

/* fuer dpm31 (dosx.c): Seitentabelle und Speicher der Box */
unsigned long __far v86_mem(int op, int t, unsigned long a, unsigned long b)
{
    if (op == VM_GET)
        return lpte_get(t, a);
    if (op == VM_SET)
        return lpte_set(t, a, b);
    if (op == VM_RES)
        return dmem_res(t, a, b);
    if (op == VM_ROOM)
        return dmem_room(t);
    if (op == VM_GAP)
        return b && b < XMS_TOP ? 0 : dmem_gap_at(t, a, b ? b : XMS_TOP);
    if (op == VM_IS32)
        return dp_32[t];
    if (op == VM_ISSEL)
        return (unsigned)a && sel_ok(t, (unsigned)a);
    if (op == VM_BLK)
        return blk_sel(t, a, b);
    if (op == VM_FREE) {
        blk_free(t, (unsigned)a);
        return 0;
    }
    if (op == VM_LIM) {
        unsigned long l = sel_base(t, (unsigned)a);
        unsigned char __far *d = ldt_e(t, IDX((unsigned)a));
        ldesc(t, IDX((unsigned)a), l, b - 1, d[5], d[6] & 0x50);
        return 0;
    }
    if (op == VM_FL)
        return ldt_e(t, IDX((unsigned)a))[6];
    if (op == VM_SV) {
        if (vga_bgk[t] == 4)
            vga_svmap(t, 1);
        return 0;
    }
    if (op == VM_UNMAP)
        dmem_unmap(t, a, b);
    tlb(t);
    return 0;
}

unsigned __far v86_dp31(struct v86_frame *f, int t)
{
    return dp31(f, t);
}

/* INT n an den Real Mode; INT 21h uebersetzt dosx.c */
/* Kam das Programm ueber den alten Vektor (Stummel "HLT; n; IRET(D)"), holt
   das IRET die Flags vom Stapel: Ergebnis (CF, ZF ...) dort eintragen, sonst
   geht ein DOS-Fehler verloren. Der Rahmen steht schon im PM. Nicht bei
   Hardware-Interrupts (08h-0Fh, 1Ch, 70h-77h): dort sind es die Flags des
   unterbrochenen Programms - es brach sonst Schleifen zu frueh ab. */
static void stub_fl(struct v86_frame *f, int t)
{
    unsigned long l;
    unsigned n = ((unsigned)f->r.eip - DP_STUB) >> 2;   /* hinter HLT; n */
    if ((unsigned)f->r.cs != dp_stub[t] || (n & 0xF8) == 8 || n == 0x1C ||
        (n & 0xF8) == 0x70)
        return;
    l = dp_32[t] ? f->r.esp + 8 : (f->r.esp & 0xFFFF) + 4;
    l += sel_base(t, (unsigned)f->r.ss);
    lwr(l, (lrd(l, 2) & ~0x8D5UL) | (f->r.eflags & 0x8D5UL), 2);
}

static unsigned dp_reflect(struct v86_frame *f, int t, unsigned n)
{
    unsigned seg = rd16(0, n * 4 + 2), off = rd16(0, n * 4);
    if ((n == 0x21 && AH == 0x4C) || n == 0x20) {   /* Programmende     */
        /* (DOS kehrt nicht zurueck.) Endet ein anderer PSP als der des
           Moduswechsels, ist es ein Kind im selben DPMI-Wirt (Borlands RTM
           schaltet mit 50h um): der Wirt bleibt, DOS kehrt in den Real-
           Mode-Teil von RTM zurueck, und der wechselt ueber 0306h ins PM */
        f->r.ds = f->r.es = f->r.fs = f->r.gs = dp_psp[t];
        f->r.ss = dp_rmseg[t];
        f->r.esp = DP_RMSTK - dp_dep[t] * 128;
        if (redir_psp(t) == dp_psp[t])
            dpmi_end(t);                        /* (Elternprogramm gilt) */
        push16(&f->r, 0x0202);
        push16(&f->r, VBIOS);
        push16(&f->r, DP_BACK);
        f->r.cs = seg;
        f->r.eip = off;
        f->r.eflags = (f->r.eflags & 0x0CD5UL) | 0x20000UL | FL_IF | 2;
        vfl[t] &= ~FL_IF;
        return 2;
    }
    if (!ctx_push(f, t, n == 0x21 ? CT_DOS : CT_INT))
        return 1;
    if (n == 0x21) {
        if (dosx_in(f, t, dp_st[t], dp_dep[t] - 1, dp_rmseg[t], dp_32[t])) {
            dp_dep[t]--;                        /* ohne Real Mode fertig */
            stub_fl(f, t);
            return 0;
        }
        return rm_go(f, t, seg, off, 0, 0, 1);
    }
    f->r.ds = f->r.es = f->r.fs = f->r.gs = dp_rmseg[t];
    return rm_go(f, t, seg, off, 0, 0, 1);
}

/* Register mit freigegebenem LDT-Selektor auf 0 wie CWSDPMI (Boom gab den
   in DS frei; sonst #GP im Kernel) */
static unsigned dp_seg(int t, unsigned s)
{
    return (s & 4) && !sel_ok(t, s) ? 0 : s;
}

/* Ruecksprung aus dem Real Mode (Stummel F000:0520) -> weiter im PM */
static unsigned dp_back(struct v86_frame *f, int t)
{
    struct dpctx __far *c;
    unsigned long rfl = f->r.eflags, lin;
    unsigned i, type, rds = (unsigned)f->r.ds, res = (unsigned)f->r.es;
    /* Kind im Real Mode beendet: sein Zustand steht noch */
    while (dp_nest[t] && !dp_dep[t] && NST(t)->w[0] == redir_psp(t))
        dpmi_end(t);
    if (!dp_on[t] || !dp_dep[t])
        return 1;
    c = ctx(t, --dp_dep[t]);
    type = c->type;
    lin = c->lin;
    if (type == CT_CALL) {                      /* Register -> Struktur  */
        unsigned long r[8];
        for (i = 0; i < 8; i++)
            r[i] = (&f->edi)[i];
        for (i = 0; i < 8; i++)
            if (i != 3)
                lwr(lin + i * 4, r[i], 4);
        lwr(lin + 0x20, rfl, 2);
        lwr(lin + 0x22, res, 2);
        lwr(lin + 0x24, rds, 2);
        lwr(lin + 0x26, f->r.fs, 2);
        lwr(lin + 0x28, f->r.gs, 2);
        c = ctx(t, dp_dep[t]);
        for (i = 0; i < 8; i++)
            (&f->edi)[i] = c->r[i];
        rfl &= ~1UL;                            /* 0300h selbst: geklappt */
    } else if (type == CT_MOU) {                /* Register des PM zurueck */
        c = ctx(t, dp_dep[t]);
        for (i = 0; i < 8; i++)
            (&f->edi)[i] = c->r[i];
        rfl = c->eflags;
        cb_in[t] = 0;
    } else if (type == CT_DOSAL || type == CT_DOSFR) {
        unsigned seg = (unsigned)f->eax, cf = (unsigned)(rfl & 1), bx = (unsigned)f->ebx;
        unsigned paras = (unsigned)c->r[4];     /* BX vorher             */
        c = ctx(t, dp_dep[t]);
        for (i = 0; i < 8; i++)
            (&f->edi)[i] = c->r[i];
        if (type == CT_DOSAL) {
            if (!cf && (i = blk_sel(t, (unsigned long)seg << 4,
                                    (unsigned long)paras << 4)) != 0) {
                *(unsigned short *)&f->eax = seg;
                *(unsigned short *)&f->edx = i;
            } else {
                *(unsigned short *)&f->eax = cf ? seg : 8;
                *(unsigned short *)&f->ebx = bx;
                cf = 1;
            }
        } else if (cf)
            *(unsigned short *)&f->eax = seg;
        rfl = cf ? rfl | 1 : rfl & ~1UL;
    } else if (type == CT_DOS) {                /* INT 21h (dosx.c)      */
        if (dosx_out(f, t, dp_st[t], dp_dep[t], dp_rmseg[t], dp_32[t])) {
            dp_dep[t]++;                        /* naechstes Stueck      */
            rm_go(f, t, rd16(0, 0x86), rd16(0, 0x84), 0, 0, 1);
            return 0;                           /* bleibt in V86         */
        }
        rfl = f->r.eflags;
    }
    c = ctx(t, dp_dep[t]);
    f->r.eip = c->eip;
    f->r.cs = c->cs;
    f->r.eflags = (c->eflags & ~0x8D5UL) | (rfl & 0x8D5UL);
    f->r.eflags = (f->r.eflags & ~0x20000UL) | FL_IF;
    f->r.esp = c->esp;
    f->r.ss = c->ss;
    f->r.es = dp_seg(t, c->es);                 /* (49h gab evtl. frei)  */
    f->r.ds = dp_seg(t, c->ds);
    f->r.fs = dp_seg(t, c->fs);
    f->r.gs = dp_seg(t, c->gs);
    if (type != CT_MOU)
        stub_fl(f, t);
    vfl[t] |= FL_IF;
    return 2;
}

#define DOK      (f->r.eflags &= ~1UL)
#define DERR(c)  do { *(unsigned short *)&f->eax = (c); f->r.eflags |= 1; return 0; } while (0)
#define EDI32    (dp_32[t] ? f->edi : (unsigned)f->edi)
#define ESI32    (dp_32[t] ? f->esi : (unsigned)f->esi)

static unsigned dp31(struct v86_frame *f, int t)
{
    unsigned short *es_ = (unsigned short *)f;   /* es_[0] ES, es_[1] DS */
    unsigned i, s, k;
    unsigned long lin, base, lim;
    struct dpctx __far *c;

    sbc_t = -1;                                 /* LDT kann sich aendern */
    DOK;
    switch (AX) {
    case 0x0000:                                /* Deskriptoren anlegen  */
        if (!CX || (k = (unsigned)ldt_alloc(t, CX)) == 0xFFFF)
            DERR(0x8011);
        AX = SEL(k);
        return 0;
    case 0x0001:                                /* freigeben             */
        if (!sel_ok(t, BX) || !BX)
            DERR(0x8022);
        ldt_free(t, IDX(BX));                   /* Register darauf: dp_int */
        return 0;
    case 0x0002:                                /* Segment -> Selektor   */
        if ((k = seg_sel(t, BX)) == 0)
            DERR(0x8011);
        AX = k;
        return 0;
    case 0x0003:
        AX = 8;
        return 0;
    case 0x0004: case 0x0005:                   /* Selektor sperren (Windows, */
        return 0;                               /* DPMI 0.9 reserviert): nichts */
    case 0x0006:                                /* Basis holen           */
        if (!sel_ok(t, BX) || !BX)
            DERR(0x8022);
        base = sel_base(t, BX);
        CX = (unsigned)(base >> 16);
        DX = (unsigned)base;
        return 0;
    case 0x0007:                                /* Basis setzen          */
    case 0x0008:                                /* Grenze setzen         */
    case 0x0009: {                              /* Zugriff setzen        */
        unsigned char __far *d;
        if (!sel_ok(t, BX) || !BX)
            DERR(0x8022);
        d = ldt_e(t, IDX(BX));
        if (AX == 7) {
            base = ((unsigned long)CX << 16) | DX;
            d[2] = (unsigned char)base;
            d[3] = (unsigned char)(base >> 8);
            d[4] = (unsigned char)(base >> 16);
            d[7] = (unsigned char)(base >> 24);
        } else if (AX == 8) {
            lim = ((unsigned long)CX << 16) | DX;
            d[6] &= 0x70;
            if (lim > 0xFFFFFUL) {
                lim >>= 12;
                d[6] |= 0x80;
            }
            d[0] = (unsigned char)lim;
            d[1] = (unsigned char)(lim >> 8);
            d[6] |= (unsigned char)((lim >> 16) & 0x0F);
        } else {
            if (!(CL & 0x10))                   /* nur Code/Daten        */
                DERR(0x8021);
            d[5] = CL | 0xE0;                   /* DPL immer 3 wie andere
                                                   Hosts: der Soundtreiber
                                                   von Sam & Max (iMUSE)
                                                   setzt 93h und nimmt den
                                                   Alias sonst nicht        */
            d[6] = (unsigned char)((d[6] & 0x0F) | (*((unsigned char *)&f->ecx + 1) & 0xD0));
        }
        return 0;
    }
    case 0x000A:                                /* Daten-Alias           */
        if (!sel_ok(t, BX) || !BX || (k = (unsigned)ldt_alloc(t, 1)) == 0xFFFF)
            DERR(0x8022);
        {
            unsigned char __far *d = ldt_e(t, IDX(BX));
            unsigned char b[8];
            for (i = 0; i < 8; i++)
                b[i] = d[i];
            b[5] = 0xF2;
            d = ldt_e(t, k);
            for (i = 0; i < 8; i++)
                d[i] = b[i];
        }
        AX = SEL(k);
        return 0;
    case 0x000B: case 0x000C: {                 /* Deskriptor holen/setzen */
        unsigned char b[8];
        unsigned char __far *d;
        if (!sel_ok(t, BX) || !BX)
            DERR(0x8022);
        lin = sel_base(t, es_[0]) + EDI32;
        if (AX == 0x0B) {
            d = ldt_e(t, IDX(BX));
            for (i = 0; i < 8; i++)
                b[i] = d[i];
            for (i = 0; i < 8; i++)
                lwr(lin + i, b[i], 1);
        } else {
            for (i = 0; i < 8; i++)
                b[i] = (unsigned char)lrd(lin + i, 1);
            if (!(b[5] & 0x10))                 /* nur Code/Daten        */
                DERR(0x8021);
            b[5] |= 0x60;                       /* DPL 3 (wie 0009h)     */
            d = ldt_e(t, IDX(BX));
            for (i = 0; i < 8; i++)
                d[i] = b[i];
        }
        return 0;
    }
    case 0x000D:                                /* bestimmten anlegen    */
        if (!(BX & 4) || IDX(BX) >= LDT_RES)
            DERR(0x8022);
        if (lm_get(t, IDX(BX)))
            DERR(0x8011);
        lm_set(t, IDX(BX), 1);
        ldesc(t, IDX(BX), 0, 0, 0xF2, 0);
        return 0;
    case 0x0100: case 0x0101:                   /* DOS-Speicher          */
        k = AX;
        if (k == 0x101 && (!sel_ok(t, DX) || !DX))
            DERR(0x8022);
        if (!ctx_push(f, t, k == 0x100 ? CT_DOSAL : CT_DOSFR))
            DERR(0x8010);
        if (k == 0x101) {
            f->r.es = (unsigned)(sel_base(t, DX) >> 4);
            blk_free(t, DX);
            AX = 0x4900;
        } else
            AX = 0x4800;
        f->r.ds = f->r.fs = f->r.gs = dp_rmseg[t];
        if (k == 0x100)
            f->r.es = dp_rmseg[t];
        return rm_go(f, t, rd16(0, 0x86), rd16(0, 0x84), 0, 0, 1);
    case 0x0200:                                /* RM-Vektor holen       */
        CX = rd16(0, BL * 4 + 2);
        DX = rd16(0, BL * 4);
        return 0;
    case 0x0201:
        wr16(0, BL * 4 + 2, CX);
        wr16(0, BL * 4, DX);
        return 0;
    case 0x0202: case 0x0203: {                 /* Ausnahme-Handler      */
        unsigned long __far *v;
        if (BL > 31)
            DERR(0x8021);
        if (AX == 0x0203 && !sel_ok(t, CX) && CX != dp_stub[t])
            DERR(0x8022);
        scratch_map(PG_LIN(dp_st[t]), 4095);
        v = EXV(t, BL);
        if (AX == 0x0202) {
            CX = *(unsigned short __far *)((char __far *)v + 4);
            f->edx = dp_32[t] ? v[0] : (unsigned)v[0];
        } else {
            v[0] = dp_32[t] ? f->edx : DX;
            *(unsigned short __far *)((char __far *)v + 4) = CX;
        }
        return 0;
    }
    case 0x0204: {                              /* PM-Vektor holen       */
        unsigned long __far *v = pmvec(t, BL);
        CX = *(unsigned short __far *)((char __far *)v + 4);
        f->edx = dp_32[t] ? v[0] : (unsigned)v[0];
        return 0;
    }
    case 0x0205: {
        unsigned long __far *v;
        if (!sel_ok(t, CX) && CX != dp_stub[t])
            DERR(0x8022);
        v = pmvec(t, BL);
        v[0] = dp_32[t] ? f->edx : DX;
        *(unsigned short __far *)((char __far *)v + 4) = CX;
        if (BL < 16) {                          /* Merker fuer pm_hooked */
            if (CX == dp_stub[t] && v[0] == DP_STUB + BL * 4)
                pm_hk[t] &= ~(1u << BL);
            else
                pm_hk[t] |= 1u << BL;
        }
        if (BL >= 8 && BL < 16)                 /* Leitung hat einen Handler */
            vidle[t] &= (unsigned char)~(1 << (BL - 8));
        vdd_event(t, VDD_EV_PMHOOK, BL);        /* (VSB: Leitung der SB) */
        return 0;
    }
    case 0x0300: case 0x0301: case 0x0302: {    /* Real Mode aufrufen    */
        unsigned fn = AX, rcs, rip, rss, rsp, nw = CX;
        unsigned long st = sel_base(t, (unsigned)f->r.ss) +
                           (dp_32[t] ? f->r.esp : (unsigned)f->r.esp);
        s = BL;
        lin = sel_base(t, es_[0]) + EDI32;
        if (!(c = ctx_push(f, t, CT_CALL)))
            DERR(0x8010);
        c->lin = lin;
        for (i = 0; i < 8; i++)
            if (i != 3)
                (&f->edi)[i] = lrd(lin + i * 4, 4);
        f->r.es = lrd(lin + 0x22, 2);
        f->r.ds = lrd(lin + 0x24, 2);
        f->r.fs = lrd(lin + 0x26, 2);
        f->r.gs = lrd(lin + 0x28, 2);
        rip = (unsigned)lrd(lin + 0x2A, 2);
        rcs = (unsigned)lrd(lin + 0x2C, 2);
        rsp = (unsigned)lrd(lin + 0x2E, 2);
        rss = (unsigned)lrd(lin + 0x30, 2);
        f->r.eflags = (f->r.eflags & ~0x0CD5UL) | (lrd(lin + 0x20, 2) & 0x0CD5);
        if (fn == 0x0300) {                     /* INT BL ueber die IVT  */
            rcs = rd16(0, s * 4 + 2);
            rip = rd16(0, s * 4);
        }
        if (!rss) {                             /* Stapel des Hosts      */
            rss = dp_rmseg[t];
            rsp = DP_RMSTK - (dp_dep[t] - 1) * 128;
            if (nw > 32)
                nw = 0;
        }
        if (nw < rsp >> 1)                      /* CX Worte vom PM-Stapel */
            for (rsp -= 2 * nw, i = 0; i < nw; i++)
                wr16(rss, rsp + 2 * i, (unsigned)lrd(st + 2 * i, 2));
        return rm_go(f, t, rcs, rip, rss, rsp, fn != 0x0301);
    }
    case 0x0305:                                /* Zustand sichern: keiner */
        AX = 0;                                 /* (Puffer 0, RETF genuegt) */
        BX = VBIOS;
        CX = DP_BACK + 8;                       /* F000:0528 RETF        */
        SI = dp_stub[t];
        f->edi = dp_32[t] ? DP_BACK + 12 : DP_BACK + 8;  /* 052C: RETFD */
        return 0;
    case 0x0306:                                /* Raw Switch: Adressen  */
        BX = VBIOS;                             /* RM -> PM: F000:0534   */
        CX = 0x0534;
        SI = dp_stub[t];                        /* PM -> RM: Stummel:0530 */
        f->edi = 0x0530;
        return 0;
    case 0x0400:                                /* Version 1.0           */
        AX = 0x0100;
        BX = 0x0003;                            /* 32 Bit, an V86 weiter */
        CL = 3;
        DX = 0x0870;
        return 0;
    case 0x0500: {                              /* freier Speicher       */
        unsigned long fr = dmem_room(t);
        if (fr > 0x3C000UL)             /* mehr als der DPMI-Bereich der Box */
            fr = 0x3C000UL;             /* (64 MB - 1 GB) geht nicht; ueber */
                                        /* 2 GB in Byte hielt DOS/4GW den Wert */
                                        /* fuer negativ ("not enough memory") */
        lin = sel_base(t, es_[0]) + EDI32;
        lwr(lin, fr << 12, 4);
        for (i = 1; i < 12; i++)
            lwr(lin + i * 4, i == 1 || i == 2 || i == 4 || i == 6 ? fr : 0xFFFFFFFFUL, 4);
        return 0;
    }
    case 0x0800: {                              /* Geraetespeicher einblenden */
        /* BX:CX physisch, SI:DI Groesse -> BX:CX linear. Nur oberhalb
           des RAM (Bildspeicher, Karten) - nie Speicher des Systems */
        unsigned long ph = ((unsigned long)BX << 16) | CX;
        unsigned long sz = ((unsigned long)SI << 16) | DI, pp, np;
        if (!sz || ph + sz - 1 < ph || sz >= 0x10000000UL)
            DERR(0x8021);                       /* ab 256 MB: i laeuft ueber */
        pp = ph >> 12;
        np = ((ph & 0xFFF) + sz + 4095) >> 12;
        if (pp < mem_top_pg())
            DERR(0x8025);                       /* RAM: nicht erlaubt    */
        /* mindestens 16 MB: Treiber von Windows 3.1 blenden mit 0800h nur
           das sichtbare Bild ein (1,5 MB bei 1024x768x16) und greifen
           dahinter auf den restlichen Bildspeicher zu - unter DOSX ohne
           Paging geht das. Mit knapper Einblendung landete der Zugriff
           hinter ihr: in Bloecken von KRNL (Halde ueberschrieben) oder im
           Leeren (Seitenfehler beim Blaettern in Listen) */
        if (np < 0x1000UL)
            np = pp + 0x1000UL <= 0x100000UL ? 0x1000UL : 0x100000UL - pp;
        for (k = 0; k < NDPP; k++)              /* schon da? gleich zurueck */
            if (dp_phys[t][k].npg && dp_phys[t][k].ppg == pp &&
                dp_phys[t][k].npg >= np)
                goto done800;
        for (k = 0; k < NDPP && dp_phys[t][k].npg; k++)
            ;
        if (k == NDPP || !(lin = dmem_gap_at(t, np, DPHYS_LP)))
            DERR(0x8012);                       /* weit weg von 0501h:    */
        dp_phys[t][k].lpg = lin;                /* Ueberlauf trifft nichts */
        dp_phys[t][k].ppg = pp;
        dp_phys[t][k].npg = np;
        for (i = 0; i < np; i++)
            if (!lpte_set(t, lin + i, PG_LIN(pp + i) | PTE_BOX)) {
                dp_phys[t][k].npg = i;
                dphys_unmap(t, k);
                DERR(0x8013);
            }
        if (vga_bgk[t] == 4)
            vga_svmap(t, 1);                    /* hinten: auf die Sicherung */
        tlb(t);
done800:
        lin = (dp_phys[t][k].lpg << 12) + (ph & 0xFFF);
        BX = (unsigned)(lin >> 16);
        CX = (unsigned)lin;
        return 0;
    }
    case 0x0801: {                              /* wieder ausblenden     */
        unsigned long l = (((unsigned long)BX << 16) | CX) >> 12;
        for (k = 0; k < NDPP; k++)
            if (dp_phys[t][k].npg && dp_phys[t][k].lpg == l) {
                dphys_unmap(t, k);
                tlb(t);
                return 0;
            }
        DERR(0x8025);
    }
    case 0x0600: case 0x0601: case 0x0602: case 0x0603:
    case 0x0702: case 0x0703:                   /* (DPMI 1.0) Auslagern  */
        return 0;                               /* nichts auszulagern    */
    case 0x0303: {                              /* Real-Mode-Callback    */
        struct dpcb __far *cb;
        scratch_map(PG_LIN(dp_st[t]), 4095);
        for (k = 0; k < NCB; k++)
            if (!CB(t, k)->psel)
                break;
        if (k == NCB)
            DERR(0x8015);
        cb = CB(t, k);
        cb->psel = es_[1];                      /* DS:(E)SI Prozedur     */
        cb->poff = ESI32;
        cb->ssel = es_[0];                      /* ES:(E)DI Struktur     */
        cb->soff = EDI32;
        CX = VBIOS;
        DX = DP_CB + k * 4;
        return 0;
    }
    case 0x0304:
        scratch_map(PG_LIN(dp_st[t]), 4095);
        k = (DX - DP_CB) >> 2;
        if (CX != VBIOS || DX < DP_CB || k >= NCB || !CB(t, k)->psel)
            DERR(0x8024);
        CB(t, k)->psel = 0;
        return 0;
    case 0x0604:
        BX = 0;
        CX = 4096;
        return 0;
    case 0x0900: case 0x0901: case 0x0902:      /* virtuelles IF         */
        k = (vfl[t] & FL_IF) != 0;
        if (AX == 0x0900)
            vfl[t] &= ~FL_IF;
        else if (AX == 0x0901)
            vfl[t] |= FL_IF;
        AL = (unsigned char)k;
        return 0;
    }
    return dpm31(f, t);                         /* 0401h, 0501h-050Bh    */
}

/* INT n aus dem PM: 31h, sonst Handler des Programms oder Real Mode */
/* Vektoren, die im Real Mode auf Daten zeigen (Tabellen) oder zum
   Debugger gehoeren: im PM ohne Handler nur IRET. INT 41h AX=004Fh
   fragt KRNL286/386 nach einem Debugger (WDEB386) - weitergereicht
   sprang die Box in die Plattentabelle bei F000:08C0. */
static int dp_novec(unsigned n)
{
    return n == 0x1D || n == 0x1E || n == 0x1F || n == 0x41 || n == 0x43 ||
           n == 0x44 || n == 0x46;
}

/* INT 2Fh im PM, die der Host selbst beantwortet -> 1 erledigt (auch
   ueber den Standard-Stummel, wenn ein Programm den Vektor kettet) */
static int dp_2f(struct v86_frame *f, int t)
{
    if (AX == 0x1680) {                         /* Zeitscheibe abgeben:  */
        kf_box_ctl(BOX_SLEEP, 1);               /* schlafen wie im V86-  */
        *(unsigned char *)&f->eax = 0;          /* Weg - ueber den Real  */
        return 1;                               /* Mode schlief es nie.  */
    }
    /* 1689h (Kernel untaetig, Leerlauf von Windows, ~550 je Sekunde):
       einen Takt schlafen, aber nur ohne wartende Taste, und eine neue
       Taste weckt sofort (v86_key) - vorher verlor der Schlaf bei
       schnellen Tastenfolgen (Alt+F4) Tasten: die Schlange (16 Codes)
       lief voll. Weiter durch die Kette wie bisher. */
    if (AX == 0x1689 && kq_h[t] == kq_t[t]) {
        idle_sl[t] = 1;
        kf_box_ctl(BOX_SLEEP, 1);
        idle_sl[t] = 0;
    }
    if (AX == 0x1686) {                         /* bin ich im PM?        */
        AX = 0;
        return 1;
    }
    if (AX == 0x168A) {                         /* Erweiterung des Hosts */
        unsigned short *sg = (unsigned short *)f;
        unsigned long q = sel_base(t, sg[1]) + (dp_32[t] ? f->esi : (unsigned)f->esi);
        if (lrd(q, 4) == 0x442D534DUL && lrd(q + 4, 2) == 0x534FU &&
            !lrd(q + 6, 1)) {                   /* "MS-DOS" (wie DOSX)   */
            *(unsigned char *)&f->eax = 0;
            sg[0] = dp_stub[t];
            f->edi = dp_32[t] ? DP_MSDOS : (f->edi & 0xFFFF0000UL) | DP_MSDOS;
            return 1;
        }
    }
    return 0;
}

static unsigned dp_i31(struct v86_frame *f, int t)
{
    unsigned short *sg = (unsigned short *)f;   /* [0] ES [1] DS, darunter */
    int i;                                      /* FS, GS                 */
    unsigned r = dp31(f, t);
    for (i = -2; i < 2; i++)
        sg[i] = (unsigned short)dp_seg(t, sg[i]);
    return r;
}

static unsigned dp_int(struct v86_frame *f, int t, unsigned n)
{
    unsigned long __far *v, off, sp, b;
    unsigned sel;
    if (n == 0x2F && dp_2f(f, t))
        return 0;
    v = pmvec(t, n);
    off = v[0];
    sel = *(unsigned short __far *)((char __far *)v + 4);
    if (sel == dp_stub[t] && off == DP_STUB + n * 4) {  /* kein Handler  */
        if (n == 0x31)                          /* (Borlands RTM haengt   */
            return dp_i31(f, t);                /* sich auch in INT 31h)  */
        return dp_novec(n) ? 0 : dp_reflect(f, t, n);
    }
    /* Unterbrechung im PM nachbilden: FLAGS, CS, IP auf den Stapel */
    b = sel_base(t, (unsigned)f->r.ss);
    sp = dp_32[t] ? f->r.esp : (unsigned)f->r.esp;
    if (dp_32[t]) {
        sp -= 12;
        lwr(b + sp + 8, (f->r.eflags & ~FL_IF) | (vfl[t] & FL_IF), 4);
        lwr(b + sp + 4, f->r.cs, 4);
        lwr(b + sp, f->r.eip, 4);
        f->r.esp = sp;
    } else {
        sp = (sp - 6) & 0xFFFF;
        lwr(b + sp + 4, (f->r.eflags & ~FL_IF) | (vfl[t] & FL_IF), 2);
        lwr(b + sp + 2, f->r.cs, 2);
        lwr(b + sp, f->r.eip, 2);
        f->r.esp = (f->r.esp & 0xFFFF0000UL) | sp;
    }
    f->r.cs = sel;
    f->r.eip = off;
    vfl[t] &= ~FL_IF;
    f->r.eflags &= ~FL_TF;
    return 0;
}


/* hat das Programm im PM einen eigenen Handler fuer n (0205h)? */
static int pm_hooked(int t, unsigned n)
{
    unsigned long __far *v;
    if (!dp_on[t] || !dp_st[t])
        return 0;
    if (n < 16)                                 /* ohne Fenster: je Falle */
        return (pm_hk[t] >> n) & 1;             /* gefragt (dp_hwint)    */
    v = pmvec(t, n);
    return !(*(unsigned short __far *)((char __far *)v + 4) == dp_stub[t] &&
             v[0] == DP_STUB + n * 4);
}

/* Unterbrechung im PM nachbilden: FLAGS, CS, IP auf den Stapel des
   Programms, weiter beim Handler (wie INT n) */
static unsigned dp_iss[NBOX];          /* Stapel vor der Unterbrechung  */
static unsigned long dp_isp[NBOX];
static void dp_push(struct v86_iret *r, int t, unsigned n)
{
    unsigned long __far *v = pmvec(t, n), off = v[0], sp, b, fl;
    unsigned sel = *(unsigned short __far *)((char __far *)v + 4);
    fl = (r->eflags & ~(unsigned long)FL_IF) | (vfl[t] & FL_IF);
    b = sel_base(t, (unsigned)r->ss);
    dp_inirq[t] = 1;
    dp_iss[t] = (unsigned)r->ss;
    dp_isp[t] = dp_32[t] ? r->esp : (r->esp & 0xFFFF);
    if (dp_32[t]) {
        sp = r->esp - 12;
        lwr(b + sp + 8, fl, 4);
        lwr(b + sp + 4, r->cs, 4);
        lwr(b + sp, r->eip, 4);
        r->esp = sp;
    } else {
        sp = (r->esp - 6) & 0xFFFF;
        lwr(b + sp + 4, fl, 2);
        lwr(b + sp + 2, r->cs, 2);
        lwr(b + sp, r->eip, 2);
        r->esp = (r->esp & 0xFFFF0000UL) | sp;
    }
    r->cs = sel;
    r->eip = off;
    /* virtuelles IF bleibt an: das IRET des Handlers trappt im PM nicht,
       ein geloeschtes IF bliebe bis zum naechsten STI aus (Tasten kamen
       verspaetet). Gegen Schachteln derselben Quelle: visr bis zum EOI,
       der Takt hoechstens einmal je irq0. */
    r->eflags &= ~(unsigned long)FL_TF;
}

/* Takt und Tastatur an die PM-Handler des Programms (DOOM/DMX: eigener
   INT 8 mit 140 Hz, INT 9). Ohne PM-Handler bleiben sie fuer den Real
   Mode liegen. Rahmen: Ring 3 aus irq0 oder nach einem PM-Trap. */

static void pvi_cr4(int t)
{
    if (pvi_cur != pvi_t[t]) {
        pvi_cur = pvi_t[t];
        k2_cr4(pvi_cur);
    }
}

/* VME (CR4 Bit 0, ab Pentium, wie OS/2 2.11/Windows 95): in einer Box
   ohne DPMI setzen CLI/STI und 16-Bit-PUSHF/POPF/IRET nur EFLAGS.VIF,
   ohne Falle; INT n faengt weiter der Monitor (Umleitungs-Bitmap im TSS
   ganz 1). Das virtuelle IF lebt dann in VIF: vme_in holt es beim
   Eintritt (v86_exc, v86_tick), vme_out legt es beim Ruecksprung zurueck
   und setzt VIP, wenn ein Interrupt wartet (das naechste STI/POPF/IRET,
   das IF einschaltet, trappt dann). Anlass: Diggers Zaehlerschleife
   "CLI; Latch; IN; IN; STI" - waehrend der Fallen war IF aus, ein Takt
   kam verspaetet, der Lautsprecher-Ton klang leicht verzerrt. */

static void vme_in(struct v86_iret *r, int t)
{
    if (!vme_on[t])
        return;
    vme_on[t] = 0;
    pvi_t[t] &= ~CR4_VME;               /* CR4 stellt der naechste Ausgang */
    if (r->eflags & FL_VIF)
        vfl[t] |= FL_IF;
    else
        vfl[t] &= ~FL_IF;
    r->eflags &= ~(FL_VIF | FL_VIP);
}

static void vme_out(struct v86_iret *r, int t)
{
    if (pvi_ok < 0)
        pvi_ok = (signed char)(cpu_flid() && (cpu_feat() & 2));
    r->eflags &= ~(FL_VIF | FL_VIP);
    if (pvi_ok && !dp_on[t] && !(box_hk[t] & HK_PVI) && !(r->eflags & FL_TF)) {
        if (vfl[t] & FL_IF)
            r->eflags |= FL_VIF;
        else if (vt_pend[t] || virq[t] || kq_h[t] != kq_t[t])
            r->eflags |= FL_VIP;
        irb_set(t, 0x21);               /* gehoert INT 21h/29h dem DOS,  */
        irb_set(t, 0x29);               /* ohne Falle durch die IVT;     */
        irb_set(t, 0x2A);               /* 2Ah nie (Stummel ist IRET),   */
        irb_set(t, 0x2F);               /* 2Fh nach BOXSHELL             */
        vme_on[t] = 1;
        pvi_t[t] |= CR4_VME;
    } else
        pvi_t[t] &= ~CR4_VME;
    pvi_cr4(t);
}

static void pvi_in(struct v86_iret *r, int t)
{
    if (!(pvi_cur & CR4_PVI) || (r->cs & 3) != 3)
        return;
    if (!(r->eflags & FL_VIF)) {
        if (vfl[t] & FL_IF)
            dp_cli_t[t] = get_ticks();          /* fuer den Wachhund     */
        vfl[t] &= ~FL_IF;
    } else
        vfl[t] |= FL_IF;
}

static void pvi_out(struct v86_iret *r, int t)
{
    if (pvi_ok && dp_on[t] && !(pvi_t[t] & CR4_PVI) && !(box_hk[t] & HK_PVI) &&
        get_ticks() - pvi_back[t] >= 100)
        pvi_t[t] |= CR4_PVI;
    pvi_cr4(t);
    r->eflags &= ~(FL_VIF | FL_VIP);
    if (!(pvi_t[t] & CR4_PVI) || (r->cs & 3) != 3)
        return;
    if (vfl[t] & FL_IF)
        r->eflags |= FL_VIF;
    else if (vt_pend[t] || virq[t] || kq_h[t] != kq_t[t])
        r->eflags |= FL_VIP;                    /* STI soll trappen      */
}

static void dp_hwint(struct v86_iret *r, int t)
{
    if (!dp_on[t] || (r->cs & 3) != 3)
        return;
    account(t);
    vdd_tk(t);
    if (!(vfl[t] & FL_IF)) {
        /* PUSHF/CLI/.../POPF: das POPF trappt in Ring 3 nicht und laesst
           das IF stehen - das virtuelle IF bliebe fuer immer aus (DMX in
           DOOM: Takt und Sound standen). Wachhund wie bei DOSEMU: nach
           2 Takten ohne STI gilt es als wieder an. */
        if ((box_hk[t] & HK_WDOG) || get_ticks() - dp_cli_t[t] < 3) {
            return;
        }
        vfl[t] |= FL_IF;
        if ((pvi_t[t] & CR4_PVI) && dp_npatch[t] < NPATCH) {  /* POPF ohne Patch: */
            pvi_t[t] &= ~CR4_PVI;                      /* eine Weile ohne PVI,  */
            pvi_back[t] = get_ticks();          /* damit das CLI trappt  */
        }
    }
    /* Module (SB) vor dem Takt: ein IRET im PM trappt nicht, nach dem
       Takt-Handler kaeme die naechste Gelegenheit erst mit der naechsten
       Falle - Windows' SNDBLST2.DRV wartet nach DSP F2h in einer Schleife
       ohne Falle auf IRQ 5 */
    if (virq[t]) {                              /* Modul (DMX: SB)       */
        unsigned q;
        for (q = 2; q <= 7; q++) {
            unsigned m = 1 << q;
            if ((virq[t] & m) && !(visr[t] & ((m << 1) - 1)) && !(vimr[t] & m) &&
                pm_hooked(t, 8 + q)) {
                virq[t] &= (unsigned char)~m;
                visr[t] |= (unsigned char)m;
                dp_push(r, t, 8 + q);
                return;
            }
        }
    }
    if (vt_pend[t] && !(visr[t] & 1) && !(vimr[t] & 1) && pm_hooked(t, 8) && t8_ok(t)) {
        vt_pend[t]--;
        visr[t] |= 1;
        dp_push(r, t, 8);
        return;
    }
    if (pm_hooked(t, 9)) {
        /* INT 9 gerade im PM eingehaengt (KEYBOARD.DRV von Windows): was
           noch im Ring liegt, hat auf echter Hardware das BIOS verarbeitet
           (bei uns kam es per INT 16h aus dem Kernel) - sonst oeffnete das
           Enter von "win" im Programm-Manager die markierte Gruppe */
        if (!pm9[t]) {
            pm9[t] = 1;
            kq_t[t] = kq_h[t];
        }
    } else
        pm9[t] = 0;
    if (key_ready(t) && pm_hooked(t, 9)) {
        key_t0[t] = get_ticks();
        vcur[t] = (unsigned char)kq_get(t);
        visr[t] |= 2;
        dp_push(r, t, 9);
        return;
    }
    cb_pmtick(r, t);                            /* Rueckruf (Maus 0Ch)   */
}

/* gesperrter Stapel des Hosts (eine Seite): oben Ausnahmen, ab 800h
   abwaerts Callbacks */
static int dp_exstack(int t)
{
    unsigned long lp;
    unsigned k;
    int k2;
    if (dp_exss[t])
        return 1;
    lp = dmem_gap(t, 1);
    if (!lp || !dmem_map(t, lp, 1) || (k2 = ldt_alloc(t, 1)) < 0)
        return 0;
    ldesc(t, (unsigned)k2, lp << 12, 0xFFF, 0xF2, dp_32[t] ? 0x40 : 0);
    dp_exss[t] = SEL(k2);
    for (k = 0; k < NDPM && DPM(t, k).npg; k++)
        ;
    if (k < NDPM) {                             /* beim Ende freigeben   */
        DPM(t, k).lpg = lp;
        DPM(t, k).npg = 1;
    }
    tlb(t);
    return 1;
}

/* Callback (0303h) aus dem Real Mode: Register in die Struktur, PM-
   Prozedur mit DS:(E)SI = RM-Stapel, ES:(E)DI = Struktur, IRET-Rahmen
   zurueck nach Stummel:0548 */
static unsigned dp_cbcall(struct v86_frame *f, int t, unsigned k)
{
    struct dpcb __far *cb;
    unsigned short psel, ssel;
    unsigned long poff, soff, b, sp, rsp;
    unsigned i, w = dp_32[t] ? 4 : 2;
    int k2;
    if (!dp_on[t] || k >= NCB || !dp_exstack(t))
        return 1;
    scratch_map(PG_LIN(dp_st[t]), 4095);
    cb = CB(t, k);
    psel = cb->psel;
    ssel = cb->ssel;
    poff = cb->poff;
    soff = cb->soff;
    if (!psel)
        return 1;
    b = sel_base(t, ssel) + soff;
    for (i = 0; i < 8; i++)
        if (i != 3)
            lwr(b + i * 4, (&f->edi)[i], 4);
    lwr(b + 0x20, f->r.eflags, 2);
    lwr(b + 0x22, f->r.es, 2);
    lwr(b + 0x24, f->r.ds, 2);
    lwr(b + 0x26, f->r.fs, 2);
    lwr(b + 0x28, f->r.gs, 2);
    lwr(b + 0x2A, f->r.eip, 2);
    lwr(b + 0x2C, f->r.cs, 2);
    rsp = (unsigned)f->r.esp;
    lwr(b + 0x2E, rsp, 2);
    lwr(b + 0x30, f->r.ss, 2);
    if (!dp_cbss[t]) {
        if ((k2 = ldt_alloc(t, 1)) < 0)
            return 1;
        dp_cbss[t] = SEL(k2);
    }
    ldesc(t, IDX(dp_cbss[t]), (unsigned long)(unsigned)f->r.ss << 4, 0xFFFF, 0xF2, 0);
    sp = 0x800;                                 /* unter einem Callback, */
    for (i = 0; i < dp_dep[t]; i++) {           /* der gerade im Real    */
        struct dpctx __far *c = ctx(t, i);      /* Mode wartet           */
        if (!(c->eflags & 0x20000UL) && c->ss == dp_exss[t] && (unsigned)c->esp < sp)
            sp = (unsigned)c->esp & ~3;
    }
    if (sp < 0x100)
        return 1;
    sp -= 3 * w;                                /* IRET-Rahmen           */
    b = sel_base(t, dp_exss[t]);
    lwr(b + sp, DP_CBRET, w);
    lwr(b + sp + w, dp_stub[t], w);
    lwr(b + sp + 2 * w, (f->r.eflags & 0x0CD5UL) | 2, w);
    f->r.ss = dp_exss[t];
    f->r.esp = sp;
    f->r.cs = psel;
    f->r.eip = poff;
    f->r.ds = dp_cbss[t];
    f->r.es = ssel;
    f->r.fs = f->r.gs = 0;
    f->esi = rsp;
    f->edi = soff;
    f->r.eflags = (f->r.eflags & 0x0CD5UL) | FL_IF | 2;   /* VM aus      */
    vfl[t] &= ~FL_IF;
    return 2;
}

/* nach dem IRET der Callback-Prozedur: ES:(E)DI = Struktur -> Real Mode */
static unsigned dp_cbret(struct v86_frame *f, int t)
{
    unsigned short *seg = (unsigned short *)f;
    unsigned long b = sel_base(t, seg[0]) + (dp_32[t] ? f->edi : (unsigned)f->edi);
    unsigned i;
    unsigned long r[8];
    for (i = 0; i < 8; i++)
        r[i] = i == 3 ? 0 : lrd(b + i * 4, 4);
    for (i = 0; i < 8; i++)
        if (i != 3)
            (&f->edi)[i] = r[i];
    f->r.eflags = (lrd(b + 0x20, 2) & 0x0CD5UL) | 0x20000UL | FL_IF | 2;
    f->r.es = lrd(b + 0x22, 2);
    f->r.ds = lrd(b + 0x24, 2);
    f->r.fs = lrd(b + 0x26, 2);
    f->r.gs = lrd(b + 0x28, 2);
    f->r.eip = lrd(b + 0x2A, 2);
    f->r.cs = lrd(b + 0x2C, 2);
    f->r.esp = lrd(b + 0x2E, 2);
    f->r.ss = lrd(b + 0x30, 2);
    vfl[t] |= FL_IF;
    return 2;
}

/* Ausnahme an den Handler des Programms (0203h): Rahmen nach DPMI 0.9
   auf dem Ausnahme-Stapel, Ruecksprung per RETF nach Stummel:0540.
   Faellt eine Ausnahme, waehrend ein Handler noch auf diesem Stapel
   laeuft (KRNL286 schaltet beim Task-Ende per UD0 auf ihn um und laedt
   dort Segmente nach - #NP), kommt der neue Rahmen 256 Byte unter die
   laufende Stelle; oben angelegt ueberschrieb der zweite Handler den
   Stapel des ersten. Den Abstand braucht KRNL: sein #NP-Handler legt
   den Ruecksprung 24h Byte unter die Unterbrechungsstelle. */
static unsigned dp_exc(struct v86_frame *f, int t)
{
    unsigned long __far *v, off, sp, b, fl, cr2 = k2_cr2();
    unsigned sel, k, w = dp_32[t] ? 4 : 2, rm = (unsigned)(f->r.eflags >> 17) & 1;
    unsigned xf = dp_xf[t] & XF_EXC, n = xf ? DPX_FR : 8 * w, low = 0;
    unsigned long fr[8];
    if (f->vec > 31 || (rm && !xf))
        return 1;
    scratch_map(PG_LIN(dp_st[t]), 4095);
    v = rm ? RXV(f->vec) : EXV(t, f->vec);
    off = v[0];
    sel = *(unsigned short __far *)((char __far *)v + 4);
    if (sel == dp_stub[t] && off == DP_EXC + f->vec * 4)
        return 1;                               /* kein eigener Handler  */
    if (!dp_exstack(t))
        return 1;
    fl = (f->r.eflags & ~FL_IF) | (vfl[t] & FL_IF);
    for (k = 0; k < 8; k++)
        fr[k] = 0;                              /* (Real Mode: ungueltig) */
    fr[0] = DP_EXRET;                           /* Ruecksprung           */
    fr[1] = dp_stub[t];
    if (!rm) {
        fr[2] = f->err;
        fr[3] = f->r.eip;
        fr[4] = f->r.cs;
        fr[5] = fl;
        fr[6] = f->r.esp;
        fr[7] = f->r.ss;
        if ((unsigned)f->r.ss == dp_exss[t])    /* schon auf dem Stapel  */
            low = ((unsigned)f->r.esp & ~(w - 1)) | 1;
    }
    if (xf)                                     /* Handler, die gerade im */
        for (k = 0; k < dp_dep[t]; k++) {       /* Real Mode warten      */
            struct dpctx __far *c = ctx(t, k);
            if (!(c->eflags & 0x20000UL) && c->ss == dp_exss[t] &&
                (!low || (unsigned)c->esp < low))
                low = ((unsigned)c->esp & ~(w - 1)) | 1;
        }
    b = sel_base(t, dp_exss[t]);
    sp = 0x1000 - n;
    if (low) {
        if (low < 0x400)
            return 1;
        sp = (low & ~1) - 0x100 - n;
    }
    for (k = 0; k < 8; k++)
        lwr(b + sp + k * w, fr[k], w);
    if (xf)
        dpx_put(f, t, (unsigned)sp, fl, cr2);
    if (rm) {                                   /* VM aus                */
        f->r.ds = f->r.es = f->r.fs = f->r.gs = 0;
        f->r.eflags = (f->r.eflags & 0x0CD5UL) | FL_IF | 2;
    }
    f->r.ss = dp_exss[t];
    f->r.esp = sp;
    f->r.cs = sel;
    f->r.eip = off;
    vfl[t] &= ~FL_IF;
    f->r.eflags &= ~FL_TF;
    return rm ? 2 : 0;
}

/* DPMI 1.0: zurueck nach dem erweiterten Rahmen bei fr (dosx.c). Der
   Handler darf alle Register darin aendern; ob es im PM oder im Real Mode
   weitergeht, sagt das VM-Bit. -> 0 PM, 2 V86, 1 Fehler */
static unsigned dp_exrx(struct v86_frame *f, int t, unsigned long fr)
{
    int r = dpx_ret(f, t, fr);
    if (r == 1)
        return 1;
    if (f->r.eflags & FL_IF)
        vfl[t] |= FL_IF;
    else
        vfl[t] &= ~FL_IF;
    f->r.eflags = (f->r.eflags & 0x0DD5UL) | FL_IF | 2 | (r ? 0x20000UL : 0);
    return r;
}

/* Handler reicht an den Standard weiter: 0-5 und 7 wie ohne Handler an den
   Real Mode, sonst Ende */
static unsigned dp_exdef(struct v86_frame *f, int t, unsigned n, unsigned long fr)
{
    unsigned r;
    if (n > 7 || n == 6 || (r = dp_exrx(f, t, fr)) == 1)
        return 1;
    if (!r)
        return dp_reflect(f, t, n);
    if (n == 7)
        return 1;
    do_int(f, t, n, (unsigned)f->r.eip);
    return 2;
}

/* DPMI 1.0: INT 3 und INTO (CCh/CEh) kommen als #GP, sind aber Ausnahmen
   -> Nummer, 0 keine */
static unsigned dp_brk(int t, unsigned op, unsigned long fl)
{
    return !(dp_xf[t] & XF_EXC) ? 0 : op == 0xCC ? 3 : op == 0xCE && (fl & 0x800) ? 4 : 0;
}

/* Ausnahme im Real Mode an den Handler aus 0213h -> 2 dort, 1 keiner */
static unsigned dp_rmexc(struct v86_frame *f, int t)
{
    unsigned n = f->vec, r;
    unsigned long e = f->err;
    if (n == 13) {
        if ((n = dp_brk(t, rd8((unsigned)f->r.cs, (unsigned)f->r.eip), f->r.eflags)) == 0)
            return 1;
        f->vec = n;                             /* Rahmen nennt die Stelle */
        f->err = 0;                             /* dahinter              */
        f->r.eip++;
        if ((r = dp_exc(f, t)) == 1) {
            f->vec = 13;
            f->err = e;
            f->r.eip--;
        }
        return r;
    }
    return n < 6 ? dp_exc(f, t) : 1;
}

static unsigned dp_exret(struct v86_frame *f, int t)  /* nach RETF        */
{
    unsigned w = dp_32[t] ? 4 : 2;
    unsigned long b = sel_base(t, (unsigned)f->r.ss) + (dp_32[t] ? f->r.esp : (unsigned)f->r.esp);
    /* RETF hat ret-EIP/CS genommen: Fehlercode, EIP, CS, EFLAGS, ESP, SS */
    unsigned long eip = lrd(b + w, w), cs = lrd(b + 2 * w, w), fl = lrd(b + 3 * w, w);
    unsigned long esp = lrd(b + 4 * w, w), ss = lrd(b + 5 * w, w);
    if (!sel_ok(t, (unsigned)cs) || !cs || !sel_ok(t, (unsigned)ss) || !ss)
        return 1;
    f->r.eip = eip;
    f->r.cs = cs;
    f->r.esp = esp;
    f->r.ss = ss;
    if (fl & FL_IF)
        vfl[t] |= FL_IF;
    else
        vfl[t] &= ~FL_IF;
    f->r.eflags = (fl & 0x0CD5UL) | FL_IF | 2;
    return 0;
}

/* DMX (DOOM 1.9) sperrt mit PUSHFD; POP reg; CLI ... PUSH reg; POPFD.
   POPF trappt im PM nicht - das virtuelle IF bliebe bis zum Wachhund
   aus (82 statt 140 Takte je Sekunde, Tasten und Ton hakten). Beim CLI
   nach PUSHF; POP reg das erste PUSH reg (dasselbe Register); POPF(D)
   der naechsten 1 KB suchen und das POPF durch HLT ersetzen: das trappt
   (#GP), dp_trap bildet POPF nach (dp_patched). Das Register muss
   passen - so trifft die Suche keine Daten. Hardware-Haltepunkte
   gingen auf echten CPUs, 86Box bildet sie aber nur mit einer Option
   nach.
   Jede schon untersuchte CLI-Stelle merkt sich cli_done (die letzten 16,
   fuer eine Box): ohne PVI (486) trappt jedes CLI, und die Suche kopiert
   jedes Mal 1 KB - DOOM 1.9 lief auf dem DX4-100 deshalb spuerbar
   langsamer als unter MS-DOS. */
static void dp_patch_popf(int t, unsigned long lin)
{
    unsigned i;
    unsigned char r = (unsigned char)lrd(lin - 1, 1);
    if (lrd(lin - 2, 1) != 0x9C || r < 0x58 || r > 0x5F || dp_npatch[t] >= NPATCH ||
        (box_hk[t] & HK_POPF))
        return;
    if (cli_dt != t) {
        cli_dt = (signed char)t;
        cli_nd = 0;
    }
    for (i = 0; i < cli_nd && i < NCLID; i++)
        if (cli_done[i] == lin)
            return;
    cli_done[cli_nd & (NCLID - 1)] = lin;
    if (!++cli_nd)
        cli_nd = NCLID;                 /* Ueberlauf: alle 16 gelten     */
    r = (unsigned char)(r - 8);                 /* POP reg -> PUSH reg   */
    lwin(VWIN_IDX, lin + 1);
    far_copy(BOXDAT, FP_OFF(pf_buf), VWIN, 0, sizeof(pf_buf));
    for (i = 1; i < sizeof(pf_buf); i++) {
        if ((unsigned char)pf_buf[i - 1] != r)
            continue;
        if ((unsigned char)pf_buf[i] == 0xF4 && dp_patched(t, lin + 1 + i))
            return;                             /* schon erledigt        */
        if ((unsigned char)pf_buf[i] == 0x9D) {
            lwr(lin + 1 + i, 0xF4, 1);
            dp_patch[t][dp_npatch[t]++] = lin + 1 + i;
            return;
        }
    }
}

static int dp_patched(int t, unsigned long lin)
{
    unsigned i;
    for (i = 0; i < dp_npatch[t]; i++)
        if (dp_patch[t][i] == lin)
            return 1;
    return 0;
}

/* Nach einer Alias-Falle die naechsten einfachen Befehle gleich mit:
   KRNL kopiert Deskriptoren mit vier Paaren "mov ax,es:[di+n]" /
   "mov [bx+n],ax" in den Alias - jedes Schreiben war eine eigene Falle
   (beim Start von Windows ~12.000). Nur 16-Bit-Code, MOV r16,m16 (8Bh),
   MOV m16,r16 (89h), MOV m8,r8 (88h) und LEA mit 16-Bit-Adressen; geschrieben wird nur in den
   Alias, gelesen nur aus einem Datensegment der LDT innerhalb der Grenze
   auf einer vorhandenen Seite. Alles andere: zurueck ins Programm. */
static int al_one(struct v86_frame *f, int t)
{
    unsigned short *sg = (unsigned short *)f;
    unsigned long lin = sel_base(t, (unsigned)f->r.cs) + (unsigned)f->r.eip, a, lim, v;
    unsigned i = 0, sego = 9, md, rm, reg, ea = 0, s;
    unsigned char op, m, __far *d;
    for (;; i++) {
        op = (unsigned char)lrd(lin + i, 1);
        if (op == 0x26) sego = 0;
        else if (op == 0x3E) sego = 1;
        else if (op == 0x36) sego = 3;
        else if (op == 0x2E || op == 0x64 || op == 0x65 || i > 2)
            return 0;
        else
            break;
    }
    if (op != 0x88 && op != 0x89 && op != 0x8B && op != 0x8D)
        return 0;
    m = (unsigned char)lrd(lin + ++i, 1);
    i++;
    md = m >> 6;
    rm = m & 7;
    reg = (m >> 3) & 7;
    if (md == 3 || (reg == 4 && op != 0x88))   /* kein SP (Rahmen: ESP_k) */
        return 0;
    switch (rm) {
    case 0: ea = (unsigned)f->ebx + (unsigned)f->esi; break;
    case 1: ea = (unsigned)f->ebx + (unsigned)f->edi; break;
    case 2: ea = (unsigned)f->ebp + (unsigned)f->esi; break;
    case 3: ea = (unsigned)f->ebp + (unsigned)f->edi; break;
    case 4: ea = (unsigned)f->esi; break;
    case 5: ea = (unsigned)f->edi; break;
    case 6: ea = md ? (unsigned)f->ebp : 0; break;
    case 7: ea = (unsigned)f->ebx; break;
    }
    if (md == 0 && rm == 6) {
        ea = (unsigned)lrd(lin + i, 2);
        i += 2;
    } else if (md == 1) {
        ea += (unsigned)(int)(signed char)lrd(lin + i, 1);
        i++;
    } else if (md == 2) {
        ea += (unsigned)lrd(lin + i, 2);
        i += 2;
    }
    if (op == 0x8D) {                           /* LEA: nur das Register */
        (&f->edi)[7 - reg] = ((&f->edi)[7 - reg] & 0xFFFF0000UL) | ea;
        goto next;
    }
    if (sego == 9)
        sego = (rm == 2 || rm == 3 || (rm == 6 && md)) ? 3 : 1;
    s = sego == 0 ? sg[0] : sego == 1 ? sg[1] : (unsigned)f->r.ss;
    if (!(s & 4) || IDX(s) >= LDTN(t) || !lm_get(t, IDX(s)))
        return 0;
    d = ldt_e(t, IDX(s));
    if ((d[5] & 0x9C) != 0x90)                  /* da, Daten, nicht abwaerts */
        return 0;
    lim = d[0] | ((unsigned)d[1] << 8) | ((unsigned long)(d[6] & 15) << 16);
    if (d[6] & 0x80)
        lim = (lim << 12) | 0xFFF;
    if ((unsigned long)ea + 1 > lim || (ea & 0xFFF) == 0xFFF)
        return 0;
    a = sel_base(t, s) + ea;
    if (op == 0x89 || op == 0x88) {             /* schreiben: nur Alias  */
        if ((a >> 12) < AL_LP || (a >> 12) >= AL_LP + LDT_BIG / 512 || !(d[5] & 2))
            return 0;
        if (op == 0x88)                         /* AL..BL, AH..BH        */
            al_put(t, (unsigned)(a - (AL_LP << 12)),
                   (unsigned)((&f->edi)[7 - (reg & 3)] >> (reg & 4 ? 8 : 0)) & 0xFF, 1);
        else
            al_put(t, (unsigned)(a - (AL_LP << 12)), (unsigned)(&f->edi)[7 - reg], 2);
    } else {
        if (((a >> 12) < AL_LP || (a >> 12) >= AL_LP + LDT_BIG / 512) &&
            !(lpte_get(t, a >> 12) & PTE_P))
            return 0;
        v = lrd(a, 2);
        (&f->edi)[7 - reg] = ((&f->edi)[7 - reg] & 0xFFFF0000UL) | (unsigned)v;
    }
next:
    f->r.eip = (f->r.eip & 0xFFFF0000UL) | (unsigned)((unsigned)f->r.eip + i);
    return 1;
}

static void al_more(struct v86_frame *f, int t)
{
    unsigned k;
    if (dp_32[t] || (f->r.eflags & FL_TF))
        return;
    for (k = 0; k < 8 && al_one(f, t); k++)
        ;
}

/* Port lesen/schreiben, w = Wort */
static unsigned dp_in(int t, unsigned p, unsigned w)
{
    if (vbe_io(t, p))                           /* Bochs-VBE: vorn, Wort */
        return w ? k3_inw(p) : (unsigned char)inb(p);
    if (!w)
        return port_in(t, p);
    if (p >= 0x400)                             /* ueber 3FFh als Wort an */
        return vdd_io(t, VDD_INW, p, 0, box_fg(t)); /* die Module (EMU8000) */
    return port_inw(t, p);
}

static void dp_out(int t, unsigned p, unsigned v, unsigned w)
{
    if (vbe_io(t, p)) {
        if (w)
            k3_outw(p, v);
        else
            outb(p, (unsigned char)v);
    } else if (!w)
        port_out(t, p, (unsigned char)v);
    else if (p >= 0x400)
        vdd_io(t, VDD_OUTW, p, v, box_fg(t));
    else
        port_outw(t, p, v);
}

/* INS/OUTS (vddbox.c): dieselben Wege wie IN/OUT. w Bit 0 Wort, Bit 1 lesen */
unsigned __far v86_pio(int t, unsigned p, unsigned v, unsigned w)
{
    if (w & 2)
        return dp_in(t, p, w & 1);
    dp_out(t, p, v, w & 1);
    return 0;
}

/* IN/OUT der Box im V86- und im Protected Mode; w = Wort, dazu o32 =
   Doppelwort (auch PCI-Konfiguration, ueber 3FFh zwei Worte) */
static void io_in(struct v86_frame *f, int t, unsigned p, unsigned w, unsigned o32)
{
    if (p >= 0xCF8 && p <= 0xCFF) {             /* PCI-Konfiguration     */
        unsigned long pv = pci_pin(t, p);
        if (!w)
            AL = (unsigned char)pv;
        else if (o32)
            f->eax = pv;
        else
            AX = (unsigned)pv;
    } else if (!w)
        AL = (unsigned char)dp_in(t, p, 0);
    else {
        AX = dp_in(t, p, 1);
        if (o32)
            f->eax = AX | (p >= 0x400 ? (unsigned long)dp_in(t, p + 2, 1) << 16
                                      : 0xFFFF0000UL);
    }
}

static void io_out(struct v86_frame *f, int t, unsigned p, unsigned w, unsigned o32)
{
    if (p >= 0xCF8 && p <= 0xCFB) {             /* PCI-Adresse merken    */
        if (w && o32 && p == 0xCF8)
            pci_cfg[t] = f->eax;
        else {
            unsigned sh = (p - 0xCF8) * 8;
            unsigned long m = (w ? 0xFFFFUL : 0xFFUL) << sh;
            pci_cfg[t] = (pci_cfg[t] & ~m) | (((unsigned long)AX << sh) & m);
        }
    } else if (p >= 0xCFC && p <= 0xCFF)
        ;                                       /* schreiben: verpufft   */
    else {
        dp_out(t, p, AX, w);
        if (w && o32 && p >= 0x400)
            dp_out(t, p + 2, (unsigned)(f->eax >> 16), 1);
    }
}

/* Selektor s des Programms: v[0] Basis, v[1] Grenze (abwaerts: ungeprueft)
   -> Zugriffsbyte, Bit 14 = 32 Bit (D/B), 0 = keiner aus der LDT oder
   nicht da */
unsigned __far v86_seld(int t, unsigned s, unsigned long *v)
{
    unsigned char __far *d;
    unsigned a;
    if (!(s & 4) || IDX(s) >= LDTN(t) || !lm_get(t, IDX(s)))
        return 0;
    v[0] = sel_base(t, s);
    d = ldt_e(t, IDX(s));
    a = d[5];
    if ((a & 0x90) != 0x90)
        return 0;
    v[1] = d[0] | ((unsigned long)d[1] << 8) | ((unsigned long)(d[6] & 15) << 16);
    if (d[6] & 0x80)
        v[1] = (v[1] << 12) | 0xFFF;
    if ((a & 0x0C) == 4)
        v[1] = 0xFFFFFFFFUL;
    return a | ((d[6] & 0x40U) << 8);
}

/* Codesegment der laufenden Box mit D-Bit (32 Bit)? */
static unsigned cs_big(unsigned sel);
#pragma aux cs_big = "movzx eax,ax" "lar eax,eax" "shr eax,16" "and ax,40h" \
    __parm [__ax] __value [__ax];

static unsigned dp_trap(struct v86_frame *f, int t)
{
    unsigned long lin;
    unsigned char op;
    unsigned n, cs = (unsigned)f->r.cs, o32 = 0;

    if (f->vec == 14 && (swap_pf() || vga_pf(t)))
        return 0;                               /* ausgelagert, Bild hinten, */
    if (f->vec == 14 && al_write(f, t)) {
        al_more(f, t);
        return 0;
    }
    if (f->vec == 7 && !fpu_ok) {               /* ESC ohne 387: ins Leere   */
        lin = sel_base(t, cs) + (dp_32[t] ? f->r.eip : (unsigned)f->r.eip);
        if ((n = esc_len(lin, dp_32[t])) != 0) {
            f->r.eip = dp_32[t] ? f->r.eip + n : (unsigned)f->r.eip + n;
            return 0;
        }
    }
    if (f->vec != 13)                           /* LDT-Alias                 */
        return dp_exc(f, t);
    lin = sel_base(t, cs) + (dp_32[t] ? f->r.eip : (unsigned)f->r.eip);
    op = (unsigned char)lrd(lin, 1);
    if (f->err & 2) {                           /* INT n                 */
        n = (unsigned)f->err >> 3;
        f->r.eip += op == 0xCD ? 2 : 1;
        if (n && n == dp_brk(t, op, f->r.eflags)) {
            unsigned long e = f->err;
            f->vec = n;
            f->err = 0;
            if (!dp_exc(f, t))
                return 0;
            f->vec = 13;
            f->err = e;
        }
        return dp_int(f, t, n);
    }
    if ((f->err & 0xFFFC) == 0x40 && sel40(f, t, lin, op, &s40[t]))
        return 0;
    if (f->err)
        return dp_exc(f, t);
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == DP_EXRET)
        return dp_exret(f, t);
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == DP_EXRX)
        return dp_exrx(f, t, sel_base(t, (unsigned)f->r.ss) +
                       (dp_32[t] ? f->r.esp - 0x28 : (unsigned)f->r.esp - 0x24));
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == DP_CBRET)
        return dp_cbret(f, t);
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == DP_MSDOS) {
        unsigned long b = sel_base(t, (unsigned)f->r.ss);
        unsigned long sp = dp_32[t] ? f->r.esp : (unsigned)f->r.esp;
        f->r.eip = lrd(b + sp, dp_32[t] ? 4 : 2);    /* RETF nachbilden    */
        f->r.cs = lrd(b + sp + (dp_32[t] ? 4 : 2), 2);
        sp += dp_32[t] ? 8 : 4;
        f->r.esp = dp_32[t] ? sp : (f->r.esp & 0xFFFF0000UL) | (unsigned)sp;
        if (AX == 0x0100 && (AX = al_get(t)) != 0)  /* LDT-Alias      */
            f->r.eflags &= ~1UL;
        else
            f->r.eflags |= 1;
        return 0;
    }
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == MOU_PM)
        return cb_pmcb(f, t);
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip >= DP_EXC &&
        (unsigned)f->r.eip < DP_EXC + 128)
        return !(dp_xf[t] & XF_EXC) || (unsigned)f->r.ss != dp_exss[t] ? 1 :
               dp_exdef(f, t, ((unsigned)f->r.eip - DP_EXC) >> 2, /* Standard */
                        sel_base(t, dp_exss[t]) + (unsigned)f->r.esp);
    if (cs == dp_stub[t] && op == 0xF4 && (unsigned)f->r.eip == 0x0530) {
        /* Raw Switch PM -> RM: AX DS, CX ES, DX SS, (E)BX (E)SP, SI CS,
           (E)DI (E)IP - alles Real-Mode-Segmente */
        f->r.ds = AX;
        f->r.es = CX;
        f->r.ss = DX;
        f->r.esp = dp_32[t] ? f->ebx : BX;
        f->r.cs = SI;
        f->r.eip = dp_32[t] ? f->edi : DI;
        f->r.fs = f->r.gs = 0;
        f->r.eflags = (f->r.eflags & 0x0CD5UL) | 0x20000UL | FL_IF | 2;
        return 2;
    }
    if (cs == dp_stub[t] && op == 0xF4) {       /* Standard-Vektor: an RM */
        n = (unsigned)lrd(lin + 1, 1);
        f->r.eip += 2;                          /* weiter bei IRET(D)    */
        if (n == 0x31) {                        /* ueber den alten Vektor */
            unsigned r = dp_i31(f, t);
            if (!r)                             /* sonst dp_back          */
                stub_fl(f, t);
            return r;
        }
        if (n == 0x2F && dp_2f(f, t))
            return 0;
        if (dp_novec(n))
            return 0;
        if (n >= 0x0B && n <= 0x0F && vec_def(n)) {
            /* IRQ 3-7 ohne Handler auch im Real Mode: gleich quittieren
               statt PM -> RM -> PM (der Stummel tut dort nichts) */
            visr[t] &= (unsigned char)~(1 << (n - 8));
            if (!(box_hk[t] & HK_IDLE) && !pm_hooked(t, n)) /* Leitung ruht: */
                vidle[t] |= (unsigned char)(1 << (n - 8));  /* ein Modul (SB) */
            /* loest sie nicht mehr aus. Nicht, wenn ein PM-Handler da ist und
               nur weiterreicht (Windows' SNDBLST2.DRV kettet beim Test mit
               DSP F2h an den alten Vektor - der zweite Test-IRQ ging sonst
               verloren) */
            return 0;
        }
        return dp_reflect(f, t, n);
    }
    {                                           /* Praefixe uebergehen   */
        unsigned pl = 0;
        while ((op == 0x66 || op == 0x67 || op == 0xF2 || op == 0xF3 || op == 0x2E ||
                op == 0x3E || op == 0x26 || op == 0x36 || op == 0x64 || op == 0x65) && pl < 8) {
            if (op == 0x66)
                o32 = 1;
            pl++;
            op = (unsigned char)lrd(lin + pl, 1);
        }
        if (op >= 0x6C && op <= 0x6F)           /* INS/OUTS              */
            return vdd_psio(f, t, lin) ? 0 : dp_exc(f, t);
        f->r.eip += pl;
        lin += pl;
        if (cs_big(cs))                         /* 66h dreht die Groesse */
            o32 ^= 1;                           /* des Segments          */
    }
    switch (op) {
    case 0xFA:                                  /* CLI/STI: virtuell     */
        dp_patch_popf(t, lin);                  /* POPF dazu (DMX)       */
        dp_popf_if[t] = (unsigned char)((vfl[t] & FL_IF) != 0);
        vfl[t] &= ~FL_IF;
        dp_cli_t[t] = get_ticks();
        f->r.eip++;
        return 0;
    case 0xFB:
        vfl[t] |= FL_IF;
        f->r.eip++;
        return 0;
    case 0xF4:                                  /* HLT: abgeben          */
        if (dp_patched(t, lin)) {               /* gepatchtes POPF(D)    */
            unsigned long sb_ = sel_base(t, (unsigned)f->r.ss), sp, v;
            o32 = (cs_big(cs) != 0) ^ (lrd(lin - 1, 1) == 0x66);
            sp = dp_32[t] ? f->r.esp : (f->r.esp & 0xFFFF);
            v = lrd(sb_ + sp, o32 ? 4 : 2);
            if (dp_32[t])
                f->r.esp += o32 ? 4 : 2;
            else
                f->r.esp = (f->r.esp & 0xFFFF0000UL) | ((sp + (o32 ? 4 : 2)) & 0xFFFF);
            f->r.eflags = (f->r.eflags & ~0x0CD5UL) | (v & 0x0CD5UL);   /* CF..OF, DF */
            if ((pvi_cur & CR4_PVI) ? o32 && (v & FL_VIF) : dp_popf_if[t])
                vfl[t] |= FL_IF;                /* IF wie vor dem CLI    */
            f->r.eip++;
            return 0;
        }
        f->r.eip++;
        hlt_wait(t);
        return 0;
    case 0xE4: case 0xE5: case 0xEC: case 0xED: /* IN                    */
        n = op <= 0xE5 ? (unsigned)lrd(lin + 1, 1) : DX;
        io_in(f, t, n, op & 1, o32);
        f->r.eip += op <= 0xE5 ? 2 : 1;
        return 0;
    case 0xE6: case 0xE7: case 0xEE: case 0xEF: /* OUT                   */
        n = op <= 0xE7 ? (unsigned)lrd(lin + 1, 1) : DX;
        io_out(f, t, n, op & 1, o32);
        f->r.eip += op <= 0xE7 ? 2 : 1;
        return 0;
    case 0x0F:
        if ((n = priv0f(f, (unsigned)lrd(lin + 1, 1), (unsigned)lrd(lin + 2, 1))) != 0) {
            f->r.eip += n + 1;
            return 0;
        }
    }
    return dp_exc(f, t);
}

/* Port trappt? (I/O-Bitmap des TSS reicht bis 3DFh, darueber immer) */
static int io_trap(int t, unsigned p)
{
    return p >= 0x3E0 || (TSS(t)->iob[p >> 3] & (1 << (p & 7)));
}

/* Nach einer erledigten Falle: folgt gleich die naechste (CLI/STI, IN/OUT
   auf einen gefangenen Port, HLT), hoechstens nach MOV EDX,imm32 oder
   XOR/SUB reg,reg (EAX/EDX)? Dann diese einfachen Befehle hier
   ausfuehren und die Falle gleich mit erledigen - DMX (DOOM-Ton) hat
   Folgen wie OUT; MOV EDX,20h; OUT; MOV EDX,0A0h; SUB EAX,EAX; IN, auf
   dem 486 (ohne PVI) je Befehl eine Falle. Nur 32-Bit-Code ohne
   Praefixe. -> 1 naechster Befehl trappt (eip steht davor) */
static int dp_more(struct v86_frame *f, int t)
{
    unsigned long lin = sel_base(t, (unsigned)f->r.cs) + f->r.eip, v;
    unsigned k, op, p;
    if (!dp_32[t] || (f->r.eflags & FL_TF) || !cs_big((unsigned)f->r.cs))
        return 0;                       /* (auch 32-Bit-Programme haben */
                                        /* 16-Bit-Segmente)             */
    for (k = 0; ; k++) {
        if (((unsigned)lin & 0xFFF) > 0xFF7)    /* nicht ueber die Seite */
            return 0;                           /* hinaus lesen          */
        v = lrd(lin, 4);
        op = (unsigned)v & 0xFF;
        if (k < 3 && op == 0xBA) {              /* MOV EDX,imm32         */
            f->edx = lrd(lin + 1, 4);
            f->r.eip += 5;
            lin += 5;
            continue;
        }
        if (k < 3 && ((unsigned)v == 0xD231 || (unsigned)v == 0xC031 ||
                      (unsigned)v == 0xD229 || (unsigned)v == 0xC029)) {
            if (((unsigned)v >> 8) == 0xD2)     /* XOR/SUB EDX/EAX, selbst */
                f->edx = 0;
            else
                f->eax = 0;
            f->r.eflags = (f->r.eflags & ~0x08D5UL) | 0x44;    /* ZF PF */
            f->r.eip += 2;
            lin += 2;
            continue;
        }
        break;
    }
    if (op == 0xFA || op == 0xFB)
        return !(pvi_cur & CR4_PVI);
    if (op == 0xF4)
        return 1;
    if (op >= 0xEC && op <= 0xEF)
        p = (unsigned)f->edx;
    else if (op >= 0xE4 && op <= 0xE7)
        p = (unsigned)(v >> 8) & 0xFF;
    else
        return 0;
    return io_trap(t, p) || (op & 1 && io_trap(t, p + 1));
}

/* Eine Box, die pausenlos Ports abfragt oder Dienste ruft, steckt fast nur
   im Monitor: der Takt trifft dann den Kernel, preempt() (kernel.c) kommt
   kaum dran, und alle anderen warten bis zu Sekunden (Return to Zork fragt
   die ReelMagic-Karte ab). Daher vor dem Bearbeiten einer Falle dasselbe
   pruefen, hoechstens einmal je Takt bzw. wenn jemand geweckt wurde.
   Nur bei #GP: CR2 eines #PF ueberlebte den Wechsel nicht. */
static void box_due(struct v86_frame *f)
{
    static unsigned char last;
    if (f->vec != 13 || (!resched_req && last == (unsigned char)ticks))
        return;
    last = (unsigned char)ticks;
    kf_box_ctl(BOX_DUE, 0);
}

unsigned __far dpmi_trap(struct v86_frame *f)
{
    int t = current;
    unsigned rc, k;
    if (!ISBOX(t) || !dp_on[t]) {
        if (f->vec == 13 && vio_gdir_bg(t) >= 0) {
            enable_ints();                      /* zeichnet direkt, Sitzung
                                                   hinten: warten, bis sie
                                                   vorn ist, dann nochmal */
            while (vio_gdir_bg(t) >= 0)
                kf_box_ctl(BOX_SLEEP, 2);
            irq_off();
            return 0;
        }
        return ne_r3int(t, f);                  /* FAPI-Programm: INT n an
                                                   seinen Handler (GUI)  */
    }
    pvi_in(&f->r, t);
    enable_ints();
    box_due(f);
    rc = dp_trap(f, t);
    if (f->vec == 13 && !f->err)                /* gleich die naechste   */
        for (k = 0; rc == 0 && k < 4 && dp_on[t] && dp_more(f, t); k++)
            rc = dp_trap(f, t);
    irq_off();
    vga_freeze(t);
    if (rc == 0) {
        dp_hwint(&f->r, t);
        pvi_out(&f->r, t);
    }
    from_tick = 0;
    return rc;
}

/* Schreiben auf eine ROM-Seite (C0000-FFFFF ausser den eigenen Stummeln
   bei F0000): eigene, beschreibbare Kopie wie Schatten-RAM. Echte ROMs
   ignorieren Schreibzugriffe, manche BIOS (SeaBIOS/SeaVGABIOS in QEMU)
   halten Daten in ihrem Schattenbereich. -> 1 erledigt */
static int rom_cow(struct v86_frame *f, int t)
{
    unsigned long a = k2_cr2(), e;
    unsigned i = (unsigned)(a >> 12);
    pg_t pg;
    if ((f->err & 7) != 7 || a < 0xC0000UL || a >= 0x100000UL || i == 0xF0)
        return 0;
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    e = get32(SCRATCH2, i);
    if ((e & (PTE_P | PTE_W)) != PTE_P || (e & PTE_OWN))
        return 0;
    pg = vp_alloc_hi(t);
    if (!pg)
        return 0;
    scratch_map(e & 0xFFFFF000UL, 4095);
    scratch2_map(PG_LIN(pg), 4095);
    far_copy(SCRATCH2, 0, SCRATCH, 0, 4096);
    scratch2_map(PG_LIN(pt_box[t]), 4095);
    put32(SCRATCH2, i, PG_LIN(pg) | PTE_BOX | PTE_OWN);
    tlb(t);
    return 1;
}

/* Kopien der ROM-Seiten verwerfen (Ende einer Grafiksitzung): das
   naechste Mal beginnt das Video-BIOS wieder mit seinem Startzustand;
   eigene Seiten fuer UMBs und den EMS-Rahmen bleiben */
static void rom_uncow(int t)
{
    unsigned p;
    unsigned long e;
    for (p = 0xC0; p < 0x100; p++) {
        if (p == 0xF0)
            continue;
        if (p >= 0xC8 && p < 0xF0 && (BIT(umb_used[t], p) ||
            (EFR(t) && p >= EFR(t) && p < EFR(t) + 16)))
            continue;
        scratch2_map(PG_LIN(pt_box[t]), 4095);
        e = get32(SCRATCH2, p);
        if (!(e & PTE_OWN))
            continue;
        put32(SCRATCH2, p, ((unsigned long)p << 12) | PTE_ROM);
        pte_drop(t, e);                 /* auch ausgelagert: dann steht im
                                           Eintrag der Platz der Datei. Als
                                           Seite freigegeben, traf er frem-
                                           den Speicher (Kernelstapel):
                                           Panik nach Windows mit 4 MB   */
    }
    tlb(t);
}

/* HLT: bis zum naechsten (virtuellen) Interrupt warten - steht schon
   einer an, gar nicht schlafen; danach darf der Takt gleich kommen
   (Digger wartet am Highscore per HLT auf seinen INT 8 und fror ein,
   weil der Takt nur aus irq0 heraus zugestellt wurde) */
static void hlt_wait(int t)
{
    account(t);
    if (!vt_pend[t] && kq_h[t] == kq_t[t])
        kf_box_ctl(BOX_SLEEP, 1);
    from_tick = 1;                              /* inject/dp_hwint danach */
}

static unsigned monitor(struct v86_frame *f, int t)
{
    unsigned cs = (unsigned)f->r.cs, ip = (unsigned)f->r.eip, i, v, p;
    unsigned char op, o32 = 0, rep = 0, pfx = 0;

    switch (f->vec) {
    case 0: case 1: case 3: case 4: case 5:     /* wie im Real Mode      */
        do_int(f, t, f->vec, ip);
        return 0;
    case 7:                                     /* ESC ohne 387 (esc_len) */
        if (fpu_ok || (v = esc_len(((unsigned long)cs << 4) + ip, 0)) == 0)
            return 1;
        f->r.eip = (unsigned)(ip + v);
        return 0;
    case 6:                                     /* ARPL n: Dienst n      */
        if (rd8(cs, ip) != 0x63)
            return 1;
        v = rd8(cs, ip + 1);
        f->r.eip = ip + 2;
        if (cs == VBIOS && ip == 0x0510)        /* DPMI: in den PM       */
            return dp_switch(f, t);
        if (cs == VBIOS && ip == 0x0520)        /* DPMI: zurueck in den PM */
            return dp_back(f, t);
        if (cs == VBIOS && ip >= 0x0700 && ip < 0x0740)   /* DPMI-Callback */
            return dp_cbcall(f, t, (ip - 0x0700) >> 2);
        if (cs == VBIOS && ip == 0x0534) {      /* DPMI Raw Switch RM -> PM */
            if (!dp_on[t] || !sel_ok(t, AX) || !sel_ok(t, CX) || !sel_ok(t, DX) ||
                !sel_ok(t, SI) || !SI || !DX)
                return 1;
            f->r.ds = AX;
            f->r.es = CX;
            f->r.ss = DX;
            f->r.esp = dp_32[t] ? f->ebx : BX;
            f->r.cs = SI;
            f->r.eip = dp_32[t] ? f->edi : DI;
            f->r.fs = f->r.gs = 0;
            f->r.eflags = (f->r.eflags & 0x0CD5UL) | FL_IF | 2;
            return 2;
        }
        if (cs == VBIOS && ip == XMS_STUB) {     /* Fernaufruf: kein FLAGS */
            xms(f, t);
            return 0;
        }
        if (cs == VBIOS && ip == MOU_RET)       /* Rueckruf fertig       */
            return cb_ret(f, t);
        if (cs == VBIOS && ip == MOU_TICK) {    /* Rueckruf aus dem Takt */
            cb_v86(f, t, 1);                    /* (danach IRET des Stummels) */
            return 0;
        }
        if (cs == VBIOS && ip == EMS_RET) {      /* EMS 56h: Ziel fertig  */
            vdd_svc_int(0xE6, f, t);            /* (VEMS.SYS)            */
            return 0;
        }
        if (v == 0x10) {                        /* umgebogenes INT 10h kam an */
            int w = vga_want(f, t);
            if (w == 1) {                       /* Rahmen liegt schon: BIOS */
                vga_bios(f);                    /* kehrt per IRET zurueck */
                return 0;
            }
            if (w == 2)
                return 0;
        }
        /* FLAGS des INT liegen auf dem Stack der Box: dort setzen */
        wr16((unsigned)f->r.ss, (unsigned)f->r.esp + 4,
             run_svc(v, f, t, rd16((unsigned)f->r.ss, (unsigned)f->r.esp + 4)));
        return 0;
    case 13:
        break;
    case 14:                                    /* Seitenfehler          */
        return swap_pf() || vga_pf(t) || rom_cow(f, t) || rom_skip(f, t, k2_cr2()) ? 0 : 1;
    default:
        return 1;
    }

    /* #GP: privilegierten Befehl nachfuehren */
    for (i = 0; i < 15; i++) {
        op = rd8(cs, ip + i);
        if (op == 0x66)
            o32 = 1;
        else if (op == 0xF2 || op == 0xF3)
            rep = 1;
        else if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E ||
                 op == 0x64 || op == 0x65)
            pfx = op;
        else if (op != 0x67 && op != 0xF0)
            break;
    }
    ip += i + 1;
    switch (op) {
    case 0x0F:                                  /* MOV CRn/DRn, CLTS ... */
        if ((i = priv0f(f, rd8(cs, ip), rd8(cs, ip + 1))) == 0)
            return 1;
        ip += i;
        break;
    case 0xFA:                                  /* CLI                   */
        vfl[t] &= ~FL_IF;
        break;
    case 0xFB:                                  /* STI                   */
        if (!(vfl[t] & FL_IF))
            sti_sh = !(f->r.eflags & FL_TF);    /* Schatten: erst spaeter */
        vfl[t] |= FL_IF;
        break;
    case 0x9C:                                  /* PUSHF(D)              */
        if (o32)
            push16(&f->r, (unsigned)(f->r.eflags >> 16) & ~3);  /* ohne VM/RF */
        push16(&f->r, vflags(&f->r, t));
        break;
    case 0x9D:                                  /* POPF(D)               */
        v = pop16(&f->r);
        if (o32)                        /* AC (Bit 18), ID (21): echt -
                                           486/CPUID-Erkennung (MSD); der 386
                                           hat sie nicht (86Box 5.3 merkt sie
                                           sich trotzdem -> CPUID, #UD) */
            f->r.eflags = (f->r.eflags & ~0x240000UL) |
                          ((unsigned long)(pop16(&f->r) & (cpu_486 ? 0x24 : 0)) << 16);
        set_flags(&f->r, t, v);
        break;
    case 0xCD:                                  /* INT n                 */
        do_int(f, t, rd8(cs, ip), ip + 1);
        return 0;
    case 0xCC:                                  /* INT 3                 */
        do_int(f, t, 3, ip);
        return 0;
    case 0xCE:                                  /* INTO                  */
        if (f->r.eflags & 0x800) {
            do_int(f, t, 4, ip);
            return 0;
        }
        break;
    case 0xCF:                                  /* IRET(D)               */
        if (o32) {
            ip = pop16(&f->r);
            pop16(&f->r);
            f->r.cs = pop16(&f->r);
            pop16(&f->r);
            v = pop16(&f->r);
            pop16(&f->r);
        } else {
            ip = pop16(&f->r);
            f->r.cs = pop16(&f->r);
            v = pop16(&f->r);
        }
        set_flags(&f->r, t, v);
        break;
    case 0xF4:                                  /* HLT: abgeben          */
        f->r.eip = ip;
        hlt_wait(t);
        return 0;
    case 0xE4: case 0xE5: case 0xEC: case 0xED: /* IN                    */
        p = op <= 0xE5 ? rd8(cs, ip++) : DX;
        io_in(f, t, p, op & 1, o32);
        break;
    case 0xE6: case 0xE7: case 0xEE: case 0xEF: /* OUT                   */
        p = op <= 0xE7 ? rd8(cs, ip++) : DX;
        io_out(f, t, p, op & 1, o32);
        break;
    case 0x6C: case 0x6D: case 0x6E: case 0x6F: /* INS/OUTS: an die Module */
        vdd_sio(f, t, op, rep, pfx, op & 1 ? (o32 ? 4 : 2) : 1, box_fg(t));
        break;
    default:
        return 1;                               /* unbekannt: Abbruch    */
    }
    f->r.eip = ip;
    return 0;
}

/* ---- Rueckruf eines Moduls in die Box (VS_CBARM) -----------------------
   Wie VDHPushFarCall bei OS/2: ein Modul (VMOUSE.SYS fuer INT 33h 0Ch/14h)
   setzt einen Rueckruf seg:ofs; der Kernel ruft ihn, wenn die Box ihn
   annehmen kann, und fragt vorher das Modul (VDD_CBQ), ob etwas ansteht und
   mit welchen Registern. Zustellung im V86-Modus, wenn die Box mit IF an
   trappt (Register auf ihren Stapel, Ruecksprung ueber F000:0570 "ARPL
   E7h"), aus dem Takt ueber den Stummel F000:0574 (mit VME faellt sonst
   nichts mehr: MSD 2.11 wartet ohne INT) und waehrend eines DPMI-Programms
   im PM ueber F000:0578 (CT_MOU, Aufruf im Real Mode). */
#define CB_ON(t)  ((cb_seg[t] || cb_ofs[t] || (nbq_cbm & (1 << (t)))) && !cb_in[t])

/* INT aus dem PM ohne Uebersetzung (dp_reflect setzt ES auf den Host-
   Bereich): ES ist dann keine Real-Mode-Adresse */
static int pm_esbad(int t, unsigned es)
{
    return dp_on[t] && dp_dep[t] && es == dp_rmseg[t];
}

/* -> 0 nichts, 1 Rueckruf des Moduls, 2 POST einer NetBIOS-Routine
   (kernel/nbq.c: c->cs:ip, ES:BX = NCB, Ende mit IRET; nur im V86-Modus,
   pm = 1 fragt nur das Modul) */
static int cb_q(int t, int take, struct vdd_call *c, int pm)
{
    if (!pm && (nbq_cbm & (1 << t)) && nbq_cbq(t, take, c) == 0)
        return 2;
    if (!cb_seg[t] && !cb_ofs[t])
        return 0;
    c->val = (unsigned short)take;
    return vdd_cbq(t, c) == 0;
}

static void cb_v86(struct v86_frame *f, int t, int force)
{
    struct v86_iret *r = &f->r;
    struct vdd_call c;
    int k;
    if (!CB_ON(t) || (!force && (!(vfl[t] & FL_IF) || sti_sh)) || !(k = cb_q(t, 1, &c, 0)))
        return;
    cb_in[t] = (unsigned char)k;
    push16(r, vflags(r, t));                    /* wie ein Interrupt     */
    push16(r, (unsigned)r->cs);
    push16(r, (unsigned)r->eip);
    push16(r, AX); push16(r, BX); push16(r, CX); push16(r, DX);
    push16(r, (unsigned)f->esi); push16(r, DI); push16(r, BP);
    push16(r, (unsigned)r->ds); push16(r, (unsigned)r->es);
    if (cb_ps2[t] && k == 1) {                  /* PS/2-BIOS: Status, X,  */
        push16(r, c.ax); push16(r, c.bx);       /* Y, Z wie das BIOS      */
        push16(r, c.cx); push16(r, c.dx);
    }
    if (k == 2)                                 /* POST endet mit IRET    */
        push16(r, vflags(r, t) & ~FL_IF);
    push16(r, VBIOS);                           /* RETF -> ARPL E7h       */
    push16(r, MOU_RET);
    AX = c.ax; BX = c.bx; CX = c.cx; DX = c.dx;
    *(unsigned short *)&f->esi = c.si;
    DI = c.di;
    vfl[t] &= ~FL_IF;
    r->eflags &= ~(unsigned long)FL_TF;
    if (k == 2) {                               /* POST: ES:BX = NCB      */
        r->es = c.es;
        r->cs = c.cs;
        r->eip = c.ip;
    } else {
        r->cs = cb_seg[t];
        r->eip = cb_ofs[t];
    }
}

/* Aus dem Takt (v86_tick): dort fehlen die Register der Box - steht etwas
   an, auf den Stummel F000:0574 umlenken, dessen Falle ruft cb_v86 */
static void cb_tick(struct v86_iret *r, int t)
{
    struct vdd_call c;
    if (!CB_ON(t) || !(vfl[t] & FL_IF) || sti_sh || !cb_q(t, 0, &c, 0))
        return;
    push16(r, vflags(r, t));                    /* wie ein Interrupt     */
    push16(r, (unsigned)r->cs);
    push16(r, (unsigned)r->eip);
    vfl[t] &= ~FL_IF;
    r->eflags &= ~(unsigned long)FL_TF;
    r->cs = VBIOS;
    r->eip = MOU_TICK;
}

/* Rueckruf ist fertig (RETF nach F000:0570): Register und IRET */
static int cb_ret(struct v86_frame *f, int t)
{
    struct v86_iret *r = &f->r;
    if (cb_ps2[t] && cb_in[t] == 1)             /* Worte des PS/2-BIOS    */
        r->esp = (r->esp & 0xFFFF0000UL) | ((unsigned)r->esp + 8);
    r->es = pop16(r);
    r->ds = pop16(r);
    BP = pop16(r);
    DI = pop16(r);
    *(unsigned short *)&f->esi = pop16(r);
    DX = pop16(r); CX = pop16(r); BX = pop16(r); AX = pop16(r);
    r->eip = pop16(r);
    r->cs = pop16(r);
    set_flags(r, t, pop16(r));
    cb_in[t] = 0;
    return 0;
}

/* Waehrend ein DPMI-Programm im PM laeuft (DOS-Extender melden ihren
   Rueckruf mit einer Real-Mode-Adresse an): dp_hwint lenkt das Programm
   per IRET-Rahmen auf den Stummel F000:0578 "HLT; IRET(D)", cb_pmcb sichert
   den PM-Stand (CT_MOU) und ruft den Rueckruf im Real Mode, sein RETF
   fuehrt ueber DP_BACK zurueck, dp_back stellt die Register her. */
static void cb_pmtick(struct v86_iret *r, int t)
{
    unsigned long sp, b, fl;
    struct vdd_call c;
    if (!CB_ON(t) || dp_dep[t] >= DPCT || !cb_q(t, 0, &c, 1))
        return;
    cb_in[t] = 1;                               /* bis der Rueckruf fertig */
    fl = (r->eflags & ~(unsigned long)FL_IF) | (vfl[t] & FL_IF);
    b = sel_base(t, (unsigned)r->ss);
    if (dp_32[t]) {
        sp = r->esp - 12;
        lwr(b + sp + 8, fl, 4);
        lwr(b + sp + 4, r->cs, 4);
        lwr(b + sp, r->eip, 4);
        r->esp = sp;
    } else {
        sp = (r->esp - 6) & 0xFFFF;
        lwr(b + sp + 4, fl, 2);
        lwr(b + sp + 2, r->cs, 2);
        lwr(b + sp, r->eip, 2);
        r->esp = (r->esp & 0xFFFF0000UL) | sp;
    }
    r->cs = dp_stub[t];
    r->eip = MOU_PM;
    r->eflags &= ~(unsigned long)FL_TF;
}

static unsigned cb_pmcb(struct v86_frame *f, int t)
{
    struct vdd_call c;
    f->r.eip++;                                 /* weiter beim IRET(D)   */
    if ((!cb_seg[t] && !cb_ofs[t]) || !cb_q(t, 1, &c, 1) || !ctx_push(f, t, CT_MOU)) {
        cb_in[t] = 0;
        return 0;
    }
    f->eax = c.ax;
    f->ebx = c.bx;
    f->ecx = c.cx;
    f->edx = c.dx;
    f->esi = c.si;
    f->edi = c.di;
    f->r.ds = f->r.es = f->r.fs = f->r.gs = dp_rmseg[t];
    if (cb_ps2[t]) {                            /* PS/2-BIOS: Status, X, Y, */
        unsigned sp = DP_RMSTK - (dp_dep[t] - 1) * 128 - 8;    /* Z      */
        wr16(dp_rmseg[t], sp + 6, c.ax);
        wr16(dp_rmseg[t], sp + 4, c.bx);
        wr16(dp_rmseg[t], sp + 2, c.cx);
        wr16(dp_rmseg[t], sp, c.dx);
        return rm_go(f, t, cb_seg[t], cb_ofs[t], dp_rmseg[t], sp, 0);
    }
    return rm_go(f, t, cb_seg[t], cb_ofs[t], 0, 0, 0);
}

/* Programmstart (INT E0h 00h): Rueckruf weg, Module setzen ihren Treiber
   zurueck (VDD_EV_PROG) */
static void cb_prog(int t)
{
    /* FreeDOS legt INT 33h auf ein blosses IRET (Programme ohne Treiber
       sollen nicht abstuerzen) - zurueck auf den Stummel des Kernels, damit
       ein Modul (VMOUSE.SYS) den Vektor bekommt */
    if (rd8(rd16(0, 0xCE), rd16(0, 0xCC)) == 0xCF) {
        wr16(0, 0xCC, 0x33 * 4);
        wr16(0, 0xCE, VBIOS);
    }
    cb_seg[t] = cb_ofs[t] = 0;
    cb_in[t] = cb_ps2[t] = 0;
    vdd_event(t, VDD_EV_PROG, 0);
}

unsigned __far v86_exc(struct v86_frame *f)
{
    int t = current;
    unsigned rc, i;

    if (t >= 0)
        vme_in(&f->r, t);
    if (t >= 0 && sti_step[t] && f->vec == 1) { /* Befehl nach STI fertig */
        irq_off();
        inject(&f->r, t);
        vme_out(&f->r, t);
        from_tick = 0;
        return 0;
    }
    if (t >= 0 && sti_step[t]) {        /* anderer Grund (Befehl trappt  */
        sti_step[t] = 0;                /* selbst): TF weg, bevor PUSHF  */
        f->r.eflags &= ~(unsigned long)FL_TF;   /* o. Ae. es sieht       */
    }
    trace((unsigned)f->vec, (unsigned)f->r.cs, (unsigned)f->r.eip, (unsigned)f->eax);
    enable_ints();                      /* Kernel laeuft mit Interrupts  */
    if (t >= 0)
        box_due(f);
    i = t >= 0 && dp_on[t] && (dp_xf[t] & XF_EXC) && (unsigned)f->r.cs != VBIOS;
    rc = i ? dp_rmexc(f, t) : 1;        /* DPMI 1.0: Handler aus 0213h   */
    if (rc == 1) {
        rc = monitor(f, t);
        if (rc == 1 && i)
            rc = dp_exc(f, t);          /* was der Monitor nicht kann    */
    }
    if (rc == 1) {                      /* Abbruch: Vektoren fuer die Spur */
        trc_ivt[0] = ((unsigned long)rd16(0, 0x22) << 16) | rd16(0, 0x20);
        trc_ivt[1] = ((unsigned long)rd16(0, 0x26) << 16) | rd16(0, 0x24);
        trc_ivt[2] = ((unsigned long)rd16(0, 0x72) << 16) | rd16(0, 0x70);
        for (i = 0; i < 8; i++)
            trc_code[i] = rd8((unsigned)f->r.cs, (unsigned)f->r.eip + i);
    }
    if (rc == 0) {
        unsigned long ocs = f->r.cs, oip = f->r.eip;
        stk_in(&f->r);
        irq_off();                      /* bis zum IRETD                 */
        inject(&f->r, t);
        if (f->r.cs == ocs && f->r.eip == oip)
            cb_v86(f, t, 0);            /* Rueckruf eines Moduls (Maus) */
        if (sti_sh && (vt_pend[t] || virq[t] || kq_h[t] != kq_t[t])) {
            sti_step[t] = 1;            /* nach dem naechsten Befehl     */
            f->r.eflags |= FL_TF;
        }
        sti_sh = 0;
        vme_out(&f->r, t);
    } else if (rc == 2) {
        irq_off();                      /* DPMI: weiter im PM            */
        dp_hwint(&f->r, t);             /* was im Real Mode wartete (Takt) */
        pvi_out(&f->r, t);
    }
    from_tick = 0;
    return rc;
}

/* ---- PROCFS (procfs.c): Zustand einer Box als Zahlen ---------------------- */
void __far v86_pfs(int t, unsigned *v)
{
    unsigned i, xk = 0, dk = 0;
    if (!ISBOX(t))
        return;
    for (i = 0; i < NXH; i++)
        if (xh[t][i].used)
            xk += xh[t][i].npg;
    for (i = 0; dpm_tab && i < NDPM; i++)
        dk += (unsigned)DPM(t, i).npg;
    v[0] = (unsigned)box_ses[t];
    v[1] = box_ses[t] >= 0 && box_fg(t);
    v[2] = box_cm[t];
    v[3] = vme_on[t];
    v[4] = (vfl[t] & 0x200) ? 1 : 0;
    v[5] = vimr[t];
    v[6] = visr[t];
    v[7] = virq[t];
    v[8] = vt_pend[t];
    v[9] = pit_rl[t];
    v[10] = dp_on[t];
    v[11] = dp_32[t] ? 32 : 16;
    v[12] = dk << 2;
    v[13] = xk << 2;
    v[14] = a20_on[t];
    v[15] = box_hk[t];
    v[16] = b2f[t];
    v[17] = vga_raw[t];
    v[18] = spk_open[t];
    v[19] = joy_open[t];
}

/* boxcode.c: Box-Code abgeben? Keine Box mehr und nichts, was v86_poll
   noch zuruecksetzen muss (schneller Takt, Lautsprecher, Gameport) */
int __far v86_idle(void)
{
    int t;
    if (kpit_div)
        return 0;
    for (t = 0; t < NBOX; t++)
        if (pd_box[t] || pt_box[t] || box_ses[t] >= 0 || spk_open[t] ||
            vfgr[t] || joy_open[t] || dp_on[t])
            return 0;
    return 1;
}

/* in = 1: Zustand holen, sonst ablegen (einzeln statt ueber Zeiger-
   tabellen: DGROUP ist knapp) */
#define NSX(a, b)  do { if (in) (b) = (a); else (a) = (b); } while (0)
static void nst_copy(int t, struct dpnst __far *n, int in)
{
    unsigned i;
    NSX(n->w[0], dp_psp[t]);
    NSX(n->w[1], s40[t]);
    NSX(n->w[2], dp_exss[t]);
    NSX(n->w[3], dp_cbss[t]);
    NSX(n->w[4], dp_rmseg[t]);
    NSX(n->w[5], dp_stub[t]);
    NSX(n->w[6], lm_hint[t]);
    NSX(n->w[7], pm_hk[t]);
    NSX(n->w[8], dp_alias[t]);                  /* (beim Elternprogramm 0) */
    NSX(n->b[0], dp_32[t]);
    NSX(n->b[1], dp_dep[t]);
    NSX(n->b[2], dp_inirq[t]);
    NSX(n->b[3], dp_npatch[t]);
    NSX(n->b[4], pvi_t[t]);
    NSX(n->b[5], vidle[t]);
    NSX(n->b[6], dp_xf[t]);
    for (i = 0; i < LDT_N / 8; i++)
        if (in)
            dp_lmap[t][i] = n->lmap[i];
        else
            n->lmap[i] = dp_lmap[t][i];
}

/* Stummel "HLT; n; IRET(D)" samt Maus-Rueckruf nach der Breite des
   Programms: die BIOS-Seite teilen sich verschachtelte Programme */
static void dp_wstub(int t)
{
    unsigned i;
    unsigned long v = dp_32[t] ? 0xCF6600F4UL : 0x90CF00F4UL;
    scratch_map(pte_get(t, 0xF0) & ~0xFFFUL, 4095);
    for (i = 0; i < 256; i++, v += 0x100)
        put32(SCRATCH, (DP_STUB >> 2) + i, v);
    put32(SCRATCH, MOU_PM >> 2, dp_32[t] ? 0x90CF66F4UL : 0x9090CFF4UL);
}

static void nst_pop(int t)
{
    struct dpnst __far *n = NST(t);
    pg_t p = dp_nest[t];
    nst_copy(t, n, 1);
    dp_nest[t] = n->next;
    dp_ldt[t] = n->ldt;
    dp_st[t] = n->st;
    vp_free(t, p);
    dp_setldt(t);
    TSS(t)->ldt = LDT_SEL(t);
    if (current == t)
        k2_lldt(LDT_SEL(t));
    dp_wstub(t);
    dp_on[t] = 1;
}

/* Block (Bit i) bzw. Einblendung (i ab NDPM) des wartenden Programms? */
static int nst_has(int t, unsigned i)
{
    struct dpnst __far *n;
    if (!dp_nest[t])
        return 0;
    n = NST(t);
    return i < NDPM ? n->blk[i >> 3] & (1 << (i & 7)) : n->phys[i - NDPM];
}

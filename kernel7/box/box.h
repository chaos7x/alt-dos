/* SPDX-License-Identifier: GPL-2.0-or-later
 * AT-DOS 7.x - DOS-Box: gemeinsam fuer ihre Teile (docs/BOX-7X.md)
 *
 * Alles hier laeuft in Ring 3. Was Real-Mode-Code ausfuehrt, steckt allein
 * hinter NK_VCPU und den Registern in struct nk_vcpu. */
#ifndef BOX_H
#define BOX_H
#include "../fapi/lib.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;

extern struct nk_vcpu *cpu;
/* Speicher der Box. Er beginnt bei Adresse 0; ueber die Variable haelt der
 * Compiler Zugriffe dort nicht fuer Fehler, und ein anderer Ausfuehrer darf
 * ihn woanders haben. */
extern u8 *volatile box_mem;

static inline u8 *mp(u32 seg, u32 off)
{
    return box_mem + ((seg & 0xFFFF) << 4) + (off & 0xFFFF);
}
#define M8(s, o)    (*mp((s), (o)))
#define M16(s, o)   (*(u16 *)(void *)mp((s), (o)))
#define M32(s, o)   (*(u32 *)(void *)mp((s), (o)))
#define BDA         0x40
#define VBIOS       0xF000
/* Stellen darin: Einspruenge und Tabellen */
#define XMS_STUB    0x500               /* INT 2Fh 4310h */
#define EMS_RET     0x560               /* EMS 56h kehrt zurueck */
#define CB_RET      0x570               /* Rueckruf der Maus kehrt zurueck */
#define XMS_TAB     0x900               /* wie HIMEM, bis A60h */

#define REG16(r)    (*(u16 *)(void *)&cpu->r)
#define REG8(r, n)  (((u8 *)(void *)&cpu->r)[n])
#define AX  REG16(eax)
#define AL  REG8(eax, 0)
#define AH  REG8(eax, 1)
#define BX  REG16(ebx)
#define BL  REG8(ebx, 0)
#define BH  REG8(ebx, 1)
#define CX  REG16(ecx)
#define CL  REG8(ecx, 0)
#define CH  REG8(ecx, 1)
#define DX  REG16(edx)
#define DL  REG8(edx, 0)
#define DH  REG8(edx, 1)
#define SI  REG16(esi)
#define DI  REG16(edi)
#define BP  REG16(ebp)
#define SP  REG16(esp)
#define DS  ((u16)cpu->ds)
#define ES  ((u16)cpu->es)
#define FL_CF   0x0001UL
#define FL_ZF   0x0040UL
#define FL_IF   0x0200UL

/* main.c */
extern int32_t con;                     /* Konsole */
extern u8 sys_drive;                    /* 0 = A: */
extern char box_args[];                 /* Befehlszeile, CP437 */
extern int box_redir;                   /* Bit i: Handle i umgeleitet */
void box_exit(unsigned rc) __attribute__((noreturn));
void crash(const char *why) __attribute__((noreturn));
void box_int(unsigned n);               /* INT n in der Box ausloesen */
void box_sleep(unsigned ms);            /* bis etwas geschieht, hoechstens ms */
void box_poll(void);                    /* Tasten und Zeit nachsehen */
int  vec_def(unsigned n);               /* Vektor n zeigt noch aufs BIOS */
u32  box_us(void);                      /* laeuft um */
uint64_t box_us64(void);
void box_wantirq(void);                 /* melden, sobald die Box Interrupts erlaubt */

/* bios.c: Ergebnis in den Flags des Aufrufers, FFh = unveraendert */
extern u8 svc_cf, svc_zf;
void bios_init(unsigned kb);
void bios_int(unsigned n);
void scr_update(int all);               /* geaenderte Zeilen zeigen */
void scr_leave(void);                   /* am Ende: Text an CMD */
void scr_enter(void);                   /* und wieder zurueck */
void box_full(int on);
void bda_ticks(unsigned n);
u16  bios_shift(void);
void kb_put(u16 k);                     /* Taste in den BIOS-Puffer */

/* dev.c: Zeitgeber, Interruptcontroller, Tastaturport, Uhr */
void dev_init(void);
u8   port_in(unsigned p);
void port_out(unsigned p, u8 v);
void dev_time(void);                    /* Zeit fortschreiben */
void dev_irqs(void);                    /* faelligen Interrupt zustellen */
int  dev_due(void);                     /* einer wartet */
int  dev_next(int idle);                /* ms bis zum naechsten Takt, -1 = egal */
void dev_eoi(unsigned irq);
void dev_irq(unsigned n);
void dev_key(u8 sc);                    /* Byte der Tastatur */
int  kbd_room(void);
extern u8 kbd_last;
extern u16 crt_cur;                     /* Cursor der Karte: Zelle */
u32  fat_now(void);                     /* Datum << 16 | Zeit */

/* dpmi.c: Protected Mode */
extern u32 dpmi_mb;
void dpmi_init(void);
int  dpmi_2f(void);
int  dpmi_stub(u32 ip);                 /* ARPL bei F000:ip */
int  dpmi_trap(void);                   /* 0 = ein Befehl zum Nachbilden */
void dpmi_fault(void);                  /* die gemeldete Ausnahme zustellen */
void dpmi_page(void);
void dpmi_fpu(void);
u32  dpmi_base(u32 sel);
int  dpmi_big(u32 sel);
int  dpmi_hooked(unsigned n);
int  dpmi_rmint(unsigned n);
int  dpmi_irq(unsigned n, int clk);
int  dpmi_tbusy(void);
int  dpmi_inirq(void);
int  dpmi_mine(u32 a);                  /* a und 3 Bytes dahinter: Speicher des Programms */
int  dpmi_cb(u32 to, const u16 *r, int ps2);
void dpmi_prog(void);

static inline u32 seg_base(u32 s) { return cpu->pm ? dpmi_base(s) : (s & 0xFFFF) << 4; }

/* vga.c, insn.c */
extern u8 vga_shows;
extern s16 mou_x, mou_y, mou_hx, mou_hy;
extern u16 mou_and[16], mou_xor[16];
int  vga_gfx(void);
int  vga_mode(unsigned m, int clear);
void vga_palette(unsigned mode);
u8   vga_r(unsigned p);
void vga_w(unsigned p, u8 v);
void vga_sync(void);                    /* der Kernel hat Ebenen umgeschaltet */
u8   vga_rd(u32 o);
void vga_wr(u32 o, u8 v);
int  vga_fill(u32 o, u8 v, u32 n);
int  vga_blt(u32 d, u32 s, u32 n);
int  vga_put_n(u32 o, const u8 *s, u32 n);
int  vga_get_n(u32 o, u8 *d, u32 n);
void vga_seen(int wrote);
int  vga_show(int all);
void vga_end(void);
void vga_put(unsigned x, unsigned y, unsigned c, int xorit);
unsigned vga_get(unsigned x, unsigned y);
extern u32 vga_at;
void vga_line8(unsigned c, unsigned y, unsigned bits, unsigned fg, unsigned bg, int xorit);
void vga_attr(unsigned i, u8 v);
u8   vga_attr_get(unsigned i);
extern struct nk_vga vr;                /* die Register, wie das Programm sie sieht */
void vga_dac(unsigned i, u8 *c, int set);
/* bios10.c */
int  gfx_on(void);
int  gfx_mode(unsigned m, int clear);
int  gfx_int10(void);
void gfx_tty(u8 ch);
void gfx_colour(void);
void gfx_font(void);
void gfx_vectors(void);
void vga_move(unsigned x, unsigned d, unsigned s, unsigned c);
int  insn_page(void);                   /* Zugriff bei cpu->addr nachbilden */
int  insn_esc(void);                    /* Befehl fuer den Koprozessor ueberspringen */
void mem_copy(u32 d, u32 s, u32 n);     /* linear, aufwaerts, auch auf die Karte */

/* mem.c: XMS, HMA, UMBs, Speicher fuer EMS */
extern u32 xms_kb, ems_kb;              /* Grenzen aus DOSBOX.INI */
extern u8 ems_frame;
struct vdd_svc;
void mem_init(void);
int  mem_2f(void);
void xms(void);
u32  xms_total(void);
void xms_fresh(void);
int  a20_get(void);
int  a20_set(int on);
unsigned mem_svc(const struct vdd_svc *k);

/* vdd.c: Module der 6.x */
extern u8 box_mouse;                    /* main.c: Konsole mit Maus oeffnen */
extern u8 scr_soon;                     /* bios.c: Zeiger bewegt */
extern int mou_cell;
void vdd_init(void);
void vdd_prog(void);
int  vdd_int(unsigned n, int *cf);
int  vdd_cb_due(void);
void vdd_cb(void);
void vdd_cb_ret(void);
void vdd_cb_done(void);
void vdd_event(unsigned ev, unsigned val);
unsigned box_ini(unsigned max);
unsigned dev_flop(unsigned d);           /* CMOS-Typ von A:/B:, 0 = fehlt */
int  vdd_io(unsigned p, int v);         /* v < 0: lesen; -1 = niemand */
void vdd_flush(void);
unsigned kf_box_fapi(unsigned fn, unsigned sel, unsigned a, unsigned b, unsigned c);
void mou_form(const u16 *p, int hx, int hy);
void mou_event(int dx, int dy, unsigned btn, int wheel);

/* snd.c: Ton */
extern u8 snd_tick;
unsigned snd_svc(const struct vdd_svc *k);
void snd_spk(unsigned hz);
void snd_end(void);
void vdd_tick(void);

/* host.c: INT E0h, dem.c: Dateien */
void box_call(void);
int  mscdex(void);
void path_short(const char *in, char *o, unsigned max);
struct dem_req;
unsigned dem_call(int t, struct dem_req *q);
int  dem_box_init(int t);
unsigned dem_host(unsigned long h);
#endif

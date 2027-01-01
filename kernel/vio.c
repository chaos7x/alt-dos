/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS 5.0 - Sitzungen und Konsole (VIO)
 *
 * Jede Sitzung hat einen eigenen Textpuffer (23 x 80) im Arbeitsspeicher,
 * erreichbar ueber einen eigenen GDT-Selektor. Programme schreiben immer
 * in den Puffer ihrer Sitzung; ist die Sitzung im Vordergrund, landet die
 * Ausgabe zusaetzlich direkt im Bildspeicher. Alt+Esc schaltet um.
 *
 * Bildschirm: Zeile 0 Titel, 1-23 Sitzung, 24 Statuszeile. Eine Sitzung
 * im Vollbild (VioSetMode, z. B. EDIT) hat alle 25 Zeilen; Titel- und
 * Statusleiste erscheinen erst wieder in einer normalen Sitzung.
 *
 * Zeilenzahl je Sitzung (MODE CON LINES=, wie bei OS/2): 25, 43 oder 50
 * Bildschirmzeilen, nur mit VGA. Beim Sitzungswechsel stellt redraw() die
 * Karte um: 400 Rasterzeilen mit 8x16 (25) bzw. 8x8 (50), 350 Rasterzeilen
 * mit 8x8 (43). Die Zeichensaetze kommen aus dem ROM der Karte (Adressen
 * hat start.asm im Real Mode erfragt) und werden in Ebene 2 geladen.
 *
 * Schattenpuffer: Ausgaben landen nur im Puffer der Sitzung; geaenderte
 * Zeilen der Vordergrund-Sitzung merken sich dlo..dhi. vio_flush() kopiert
 * sie am Stueck in den Bildspeicher - der Scheduler ruft es, sobald ein
 * Programm wartet (Taste, DosSleep, Zeitscheibe um). So sieht man nie
 * halb gezeichnete Bilder (Menue weg, Text neu, Menue wieder da).
 */
#include "kern.h"
#include "mem.h"
#include "../include/fapi_abi.h"     /* MOU_* */
#include "../include/drv.h"          /* MOUR_* */

#define ATTR        0x07
#define NBYTES   ((SLINES_MAX - 2) * SCOLS * 2) /* normaler Inhalt      */
#define SAVEU    PAGES(NBYTES)
#define TITLE_ATTR  0x1F
#define STATUS_ATTR 0x70

#include "vioint.h"
#include "ifs.h"
#include "task.h"
#include "k2.h"                      /* KTEXT4: Kernelhilfen fern, k2.h zuletzt */

struct session ses[NSES];              /* mit vgagfx.c (KCODE2) geteilt */
int fg = -1;
int kfg = -1;                           /* Tasten, Ton, Strg+C: fg, oder die
                                           Fenster-Sitzung (kwin) in der GUI */
static signed char kwin = -1;           /* Sitzung im Fenster mit dem Fokus */
/* Mischbild (VW_OVER, 6.8): die Sitzung ov_host zeigt das Bild der Box
   ov_ses samt Film; solange sie vorn ist, bleibt die Box Herrin ueber
   Tasten, Maus und Ton (docs/REELMAGIC.md) */
static signed char ov_ses = -1, ov_host = -1, ov_task = -1;
#define OV_ON() (ov_ses >= 0 && ov_host == fg && ses[ov_ses].used)
static void kfg_upd(void)
{
    if (OV_ON()) {
        kfg = ov_ses;
        return;
    }
    kfg = kwin >= 0 && ses[kwin].used && ses[kwin].wtask >= 0 &&
          ses[kwin].wses == fg ? kwin : fg;
}
static unsigned char dlo = 0xFF, dhi; /* geaenderte Pufferzeilen dlo..dhi
                                         der Vordergrund-Sitzung (FF = keine) */
unsigned char cur_dirty;
static unsigned shown_uptime = 0xFFFF;
unsigned char hw_lines = 25;        /* Zeilen, auf die die Karte steht  */

extern unsigned char  vga_ok;       /* start.asm, aus dem Real Mode     */
extern unsigned short vga_font8a[2], vga_font8b[2], vga_font16[2];
extern unsigned long cp_fontlin;        /* kernel.c: Zeichensatz der Codepage */
extern unsigned char cp_ses[NSES], cp_defi, cp_hwi;  /* kernel.c: je Sitzung */
void __far cp_hw(unsigned i);

/* ---- Maus ---------------------------------------------------------------
   Position in Mickeys wie beim Maustreiber von Microsoft: 8 je Spalte,
   16 je Zeile (Textzelle = 8x8 Punkte des virtuellen 640x200-Schirms).
   Die Interruptroutine des Treibers (DevHlp MouEvent) rechnet nur und
   stellt Ereignisse in die Warteschlange der Vordergrund-Sitzung;
   gezeichnet wird in vio_flush/redraw. Der Zeiger ist eine Zelle mit
   umgedrehtem Attribut (XOR 77h, Blinken und Helligkeit bleiben), nur im
   Bildspeicher - der Sitzungspuffer bleibt unberuehrt. */
#define MQ_LEN  8
struct mouev { unsigned char b, row, col; unsigned short x, y, t; };  /* t: Takt (MOU_TIME) */
/* mouev.b: Bit 0-2 Tasten, 3-7 Rasten des Rads (6.8, -15..15, > 0 nach
   unten) - so kommt die Schlange ohne ein weiteres Byte je Platz aus */
#define EV_WHEEL(b) ((signed char)(b) >> 3)
static struct mouev mq[NSES][MQ_LEN];
extern volatile unsigned long ticks;    /* start.asm, 100 Hz             */
unsigned char mou_nbtn;                 /* 0 = keine Maus                */
unsigned char mou_kind, mou_irqn;       /* Art (INT 33h 24h) und IRQ     */
int mx, my;                             /* Mickeys                       */
static unsigned char mbtn;              /* Tasten jetzt                  */
static struct { unsigned src; unsigned char b; } mou_bs[3]; /* s. mou_held */
static int mou_adx, mou_ady;            /* DOS-Box: Mickeys ungekuerzt   */
static unsigned mou_acc;                /* 0 = 1:1, s. MOU_ACCEL (fapi_abi.h) */
static int mou_scale(int d);
static signed char mou_as = -1;         /* ... fuer diese Sitzung        */
static signed char wm_s = -1;           /* Box im Fenster (VW_MOUSE)     */
static unsigned char wm_br, wm_bc;      /* ... Zeigerzelle laut Box      */
static int wm_dx, wm_dy;                /* ... Mickeys bis zur Zielzelle */
static unsigned char mab;               /* Bewegung aus DH_MOUABS         */
static signed char mab_s = -1;          /* Stelle wartet, diese Box      */
static signed char mab_ls = -1;         /* zuletzt gemeldet, Sitzung ... */
static int mab_x, mab_y;                /* ... und Stelle                */
static unsigned char p_drawn;           /* Zeiger steht im Bildspeicher  */
static unsigned p_idx;                  /* ... an dieser Zelle           */
static unsigned short p_saved, p_inv;   /* Zelle vorher / mit Zeiger     */

static void ptr_remove(void);
static void ptr_draw(void);


/* Konsolenmaus wie gpm unter Linux: Hat in der Vordergrund-Sitzung kein
   Programm MouOpen gerufen, gehoert die Maus dem Kernel. Linke Taste
   ziehen markiert Text (umgedrehte Zellen im Bildspeicher), Loslassen
   legt ihn in die Zwischenablage; rechte oder mittlere Taste fuegt ihn
   ein, als wuerde getippt (kbd_get holt die Zeichen ueber vio_paste).
   Die Zwischenablage gilt fuer alle Sitzungen, Programme erreichen sie
   ueber ClipPut/ClipGet. */
#define CLIP_MAX 16384
static unsigned clip_sel, clip_len;     /* Kernelsegment, Laenge         */
static unsigned char con_ptr;           /* Zeiger nach erster Bewegung   */
static unsigned char sel_on;            /* Markierung laeuft (Taste unten) */
static signed char sel_s = -1;          /* ... in dieser Sitzung         */
static unsigned sel_a, sel_b;           /* Zellen row*80+col (Sitzung)   */
static volatile unsigned char sel_copy, paste_req;  /* fuer vio_flush   */
static signed char paste_s = -1;        /* Einfuegen laeuft in Sitzung   */
static unsigned paste_pos;
static signed char wk_n, wk_s = -1;     /* Rad als Pfeiltasten: Rest, Sitzung */
static void sel_paint(unsigned a, unsigned b);
static void sel_finish(void);

static void mark(unsigned char a, unsigned char b)  /* Zeilen a..b neu */
{
    unsigned f = irq_off();
    if (dlo == 0xFF) {
        dlo = a;
        dhi = b;
    } else {
        if (a < dlo)
            dlo = a;
        if (b > dhi)
            dhi = b;
    }
    irq_restore(f);
}

/* ---- VGA: Zeilenzahl umstellen ----------------------------------------- */
static void crtc(unsigned i, unsigned v) { outb(0x3D4, i); outb(0x3D5, v); }
static unsigned crtc_in(unsigned i) { outb(0x3D4, i); return inb(0x3D5); }
static void seqr(unsigned i, unsigned v) { outb(0x3C4, i); outb(0x3C5, v); }
static void gcr(unsigned i, unsigned v) { outb(0x3CE, i); outb(0x3CF, v); }

static unsigned long seg_lin(const unsigned short *p)
{
    return ((unsigned long)p[1] << 4) + p[0];
}

/* Zeichensatz mit h Rasterzeilen je Zeichen nach Ebene 2 (32 Byte je
   Zeichen); 8x8 liegt im ROM in zwei Haelften */
static void load_font(unsigned h)
{
    unsigned char __far *d;
    const unsigned char __far *f;
    unsigned c, l;
    unsigned short w[8];

    win_save(w);                            /* laeuft ohne Kernelsperre */
    seqr(0x02, 0x04);                       /* nur Ebene 2 schreiben    */
    seqr(0x04, 0x07);                       /* fortlaufend, kein Odd/Even */
    gcr(0x04, 0x02);                        /* Ebene 2 lesen            */
    gcr(0x05, 0x00);
    gcr(0x06, 0x04);                        /* A0000h, 64 KB            */
    scratch2_map(0xA0000UL, 256 * 32 - 1);
    d = MK_FP(SCRATCH2, 0);
    for (c = 0; c < 256; c++) {
        if (cp_fontlin) {                   /* CHCP: aus CPnnn.FNT      */
            if (c == 0)
                scratch_map(cp_fontlin + (h == 16 ? 0 : 4096), h * 256 - 1);
            f = MK_FP(SCRATCH, c * h);
        } else if (h == 16) {
            if (c == 0)
                scratch_map(seg_lin(vga_font16), 256 * 16 - 1);
            f = MK_FP(SCRATCH, c * 16);
        } else {
            if (c == 0)
                scratch_map(seg_lin(vga_font8a), 128 * 8 - 1);
            else if (c == 128)
                scratch_map(seg_lin(vga_font8b), 128 * 8 - 1);
            f = MK_FP(SCRATCH, (c & 127) * 8);
        }
        for (l = 0; l < 32; l++)
            d[c * 32 + l] = l < h ? f[l] : 0;
    }
    seqr(0x02, 0x03);                       /* zurueck: Text            */
    seqr(0x04, 0x03);
    gcr(0x04, 0x00);
    gcr(0x05, 0x10);
    gcr(0x06, 0x0E);                        /* B8000h, 32 KB, Odd/Even  */
    win_restore(w);
}

/* Karte auf n Zeilen (25/43/50) stellen; Zeitwerte der VGA-Textmodi mit
   400 bzw. 350 Rasterzeilen (Gesamt 449, 70 Hz) */
static void set_hw_lines(unsigned n)
{
    static const unsigned char r400[] = { 0xBF, 0x1F, 0x9C, 0x8E, 0x8F, 0x96, 0xB9 };
    static const unsigned char r350[] = { 0xBF, 0x1F, 0x83, 0x85, 0x5D, 0x63, 0xBA };
    static const unsigned char idx[]  = { 0x06, 0x07, 0x10, 0x11, 0x12, 0x15, 0x16 };
    const unsigned char *r = n == 43 ? r350 : r400;
    unsigned h = n == 25 ? 16 : 8, i, misc;

    if (n == hw_lines || !vga_ok)
        return;
    misc = inb(0x3CC) & 0x3F;               /* Takt, Adressen behalten  */
    seqr(0x00, 0x01);                       /* Sequenzer anhalten       */
    outb(0x3C2, misc | (n == 43 ? 0x80 : 0x40));    /* Sync-Polaritaet   */
    seqr(0x00, 0x03);
    crtc(0x11, crtc_in(0x11) & 0x7F);       /* Register 0-7 freigeben   */
    for (i = 0; i < sizeof(idx); i++)
        crtc(idx[i], r[i]);                 /* 11h sperrt wieder        */
    crtc(0x09, (crtc_in(0x09) & 0xE0) | (h - 1));   /* Zeichenhoehe     */
    crtc(0x0A, (crtc_in(0x0A) & 0xE0) | (h - 2));   /* Cursor           */
    crtc(0x0B, (crtc_in(0x0B) & 0xE0) | (h - 1));
    load_font(h);
    hw_lines = (unsigned char)n;
}

#define BUF(s)   ((unsigned short __far *)MK_FP(SCR_SEL(s), 0))
#define VRAM     ((unsigned short __far *)MK_FP(VIDEO, 0))
#define CELL(a, c) (((unsigned short)(a) << 8) | (unsigned char)(c))

static void vputs(int row, int col, const char *s, unsigned char attr)
{
    while (*s && col < SCOLS)
        VRAM[row * SCOLS + col++] = CELL(attr, *s++);
}

static void vfill(int row, unsigned char attr)
{
    int c;
    for (c = 0; c < SCOLS; c++)
        VRAM[row * SCOLS + c] = CELL(attr, ' ');
}

static void cursor(void)
{
    unsigned pos;
    if (fg < 0 || ses[fg].gfx)
        return;
    pos = (ses[fg].row + ses[fg].top) * SCOLS + ses[fg].col;
    if (ses[fg].hidecur)
        pos = SLINES_MAX * SCOLS;           /* hinter dem sichtbaren Bild */
    outb(0x3D4, 0x0E); outb(0x3D5, pos >> 8);
    outb(0x3D4, 0x0F); outb(0x3D5, pos & 0xFF);
}

static void title_bar(void)
{
    static char n[] = "Sitzung ??";
    enum { TCOL = sizeof("AT-DOS " ATDOS_VER) + 1 };    /* "6.6" / "6.6.1" */
    vfill(0, TITLE_ATTR);
    vputs(0, 1, "AT-DOS " ATDOS_VER, TITLE_ATTR);
    if (fg >= 0) {
        unsigned v = fg + 1;            /* bis 32 Sitzungen (6.5)        */
        n[8] = (char)(v >= 10 ? '0' + v / 10 : '0' + v);
        n[9] = (char)(v >= 10 ? '0' + v % 10 : 0);
        vputs(0, TCOL, "\xB3", TITLE_ATTR);
        vputs(0, TCOL + 2, n, TITLE_ATTR);
        vputs(0, TCOL + 12 + (v >= 10), ses[fg].title, TITLE_ATTR);
    }
}

/* Laufzeit wie "uptime -p" unter Linux: "seit 2 Tagen, 3 Std., 5 Min."
   (Teile mit 0 fallen weg), rechtsbuendig, neu nur jede Minute */
static char *up_num(char *p, unsigned v)
{
    char t[6];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = t[--n];
    return p;
}

static char *up_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

void __far vio_status(void)
{
    char b[48], *p = b;
    unsigned m = uptime_m, d = m / 1440, h = (m / 60) % 24, mi = m % 60;
    int sr = hw_lines - 1;                  /* Statuszeile: unterste    */

    static unsigned char shown_f5;
    if ((m == shown_uptime && shown_f5 == boot_f5) ||
        (fg >= 0 && (!ses[fg].top || ses[fg].gfx)))
        return;                             /* Vollbild: keine Statuszeile */
    shown_f5 = boot_f5;
    if (shown_uptime == 0xFFFF) {
        vfill(sr, STATUS_ATTR);
        vputs(sr, 1, "Alt+Esc: Sitzung wechseln \xB3 Strg+C: Abbruch \xB3", STATUS_ATTR);
    }
    shown_uptime = m;
    if (boot_f5)                            /* F5 (docs/NOTSTART.md)    */
        p = up_str(p, "Notstart, ");
    p = up_str(p, "seit ");
    if (d) {
        p = up_num(p, d);
        p = up_str(p, d == 1 ? " Tag" : " Tagen");
    }
    if (h) {
        if (d)
            p = up_str(p, ", ");
        p = up_num(p, h);
        p = up_str(p, " Std.");
    }
    if (mi || !(d | h)) {
        if (d | h)
            p = up_str(p, ", ");
        p = up_num(p, mi);
        p = up_str(p, " Min.");
    }
    *p = 0;
    vputs(sr, 48, "                                ", STATUS_ATTR);
    vputs(sr, 79 - (int)(p - b), b, STATUS_ATTR);
}

/* Codepage gewechselt: Zeichensatz neu laden (im Grafikbetrieb erst beim
   Zurueck auf Text, hw_text setzt hw_lines ebenfalls auf 0) */
void __far vio_refont(void)
{
    unsigned f = irq_off();
    hw_lines = 0;
    if (!hw_gfx && vga_ok)
        redraw();
    irq_restore(f);
}

/* Box (v86.c, Daten in DGROUP auch ohne geladenen Box-Code): Sitzung
   je Box und INT 10h 1003h BL = 0 (helle Hintergruende statt Blinken).
   redraw stellt das Attribut-Modusregister danach ein - sonst setzte der
   Wechsel GUI -> Vollbild das Blinken zurueck (MS-DOS-MSD im Fenster
   gestartet, dann Alt+Eingabe: Dialoge blinkten, 21.12.2026) */
extern signed char box_ses[NBOX];
extern unsigned char noblink[NBOX];

/* Attribut-Modusregister Bit 3: 1 = Blinken, 0 = helle Hintergruende */
static void ac_blink(int on)
{
    unsigned v;
    inb(0x3DA);
    outb(0x3C0, 0x30);                      /* Index 10h, Bild an       */
    v = inb(0x3C1);
    outb(0x3C0, on ? v | 8 : v & ~8);
}

void __far redraw(void)
{
    int r;
    p_drawn = 0;                            /* Bildspeicher wird neu    */
    dlo = 0xFF;
    cur_dirty = 0;
    if (gfx_in())                           /* Grafiksitzung vorn       */
        return;
    if (fg >= 0)
        set_hw_lines(ses[fg].lines);
    for (r = 0; r < NBOX && (fg < 0 || box_ses[r] != fg); r++)
        ;
    ac_blink(r == NBOX || !noblink[r]);     /* Box mit hellen Hintergruenden */
    for (r = hw_lines; r < SLINES_MAX; r++)     /* 43: Rest der 44. Zeile */
        vfill(r, ATTR);
    if (fg >= 0 && !ses[fg].top) {          /* Vollbild                 */
        far_copy(VIDEO, 0, SCR_SEL(fg), 0, ses[fg].rows * SCOLS * 2);
        sel_paint(0, ses[fg].rows - 1);
    } else {
        title_bar();
        if (fg >= 0) {
            far_copy(VIDEO, SCOLS * 2, SCR_SEL(fg), 0, ses[fg].rows * SCOLS * 2);
            sel_paint(0, ses[fg].rows - 1);
        }
        shown_uptime = 0xFFFF;              /* Statuszeile neu zeichnen  */
        vio_status();
    }
    cursor();
    ptr_draw();
}

static void put(int s, int r, int c, unsigned short v)
{
    BUF(s)[r * SCOLS + c] = v;
    if (s == fg)
        mark((unsigned char)r, (unsigned char)r);   /* erst schreiben, dann merken */
}

static void clear_row(int s, int r)
{
    int c;
    for (c = 0; c < SCOLS; c++)
        BUF(s)[r * SCOLS + c] = CELL(ses[s].attr, ' ');
}

/* Fernbedienung (VW_KEY, VW_SNAP, 6.9): Tastenring und Rollzaehler liegen
   hinter dem Text in den beiden Seiten des Sitzungspuffers, so kostet es
   keinen Platz in DGROUP. wses = WS_FREI: EXEC_REMOTE (SSHSRV) */
#define RKN         90
struct rkeys {
    unsigned char  head, n;
    unsigned short scr;                 /* gerollte Zeilen seit VW_SNAP   */
    unsigned short adv;                 /* ausgegebene Zeilen seitdem     */
    unsigned short k[RKN];
};
#define RK(s)       ((struct rkeys __far *)MK_FP(SCR_SEL(s), SBYTES))
typedef char rk_chk[SBYTES + sizeof(struct rkeys) <= 8192 ? 1 : -1];
#define WS_FREI     0xFF

/* Taste aus dem Ring der Sitzung s, -1 = keine (take = 0: nur ansehen) */
int __far vio_rkey(int s, int take)
{
    struct rkeys __far *q;
    unsigned f;
    int k = -1;
    if (s < 0 || !ses[s].used || ses[s].wtask < 0)
        return -1;
    q = RK(s);
    f = irq_off();
    if (q->n) {
        k = q->k[q->head];
        if (take) {
            q->head = (unsigned char)((q->head + 1) % RKN);
            q->n--;
        }
    }
    irq_restore(f);
    return k;
}

/* Muss die naechste Zeile warten, bis der Wirt in der Ferne nachgesehen hat?
   Hoechstens eine Schirmhoehe steht aus, sonst rollte Ungesehenes hinaus.
   add: so viele Zeilen sind dazugekommen */
int __far vio_rwait(int s, int add)
{
    if (s < 0 || !ses[s].used || ses[s].wtask < 0 || ses[s].wses != WS_FREI)
        return 0;
    RK(s)->adv += add;
    return RK(s)->adv + 2 >= ses[s].rows;
}

/* Ist Task t der Wirt der Sitzung s? */
int __far vio_hosts(int s, int t)
{
    return s >= 0 && s < NSES && ses[s].used && ses[s].wtask == t;
}

/* Sitzung eines Wirts in der Ferne? (Ausgabe zeilenweise) */
int __far vio_remote(int s)
{
    return s >= 0 && ses[s].used && ses[s].wtask >= 0 && ses[s].wses == WS_FREI;
}

static void scroll(int s)
{
    unsigned n = ses[s].rows;
    if (RK(s)->scr != 0xFFFF)
        RK(s)->scr++;
    far_copy(SCR_SEL(s), 0, SCR_SEL(s), SCOLS * 2, (n - 1) * SCOLS * 2);
    clear_row(s, n - 1);
    if (s == fg)
        mark(0, (unsigned char)(n - 1));
}

void __far vio_cls(int s)
{
    int r;
    for (r = 0; r < SLINES_MAX; r++)
        clear_row(s, r);
    ses[s].row = ses[s].col = 0;
    if (s == fg) {
        mark(0, (unsigned char)(ses[s].rows - 1));
        cur_dirty = 1;
    }
}

static void clip_init(void);

int __far vio_open(const char *title)
{
    int s;
    pg_t u;

    for (s = 0; s < NSES; s++)
        if (!ses[s].used)
            break;
    if (s == NSES)
        return -1;
    u = mem_alloc(PAGES(SBYTES));
    if (u == 0)
        return -1;
    ses[s].used = 1;
    ses[s].unit = u;
    ses[s].rows = SROWS;
    ses[s].lines = 25;
    ses[s].top = 1;
    ses[s].hidecur = 0;
    ses[s].owner = -1;
    ses[s].save = 0;
    ses[s].mou_owner = -1;
    ses[s].mou_show = 0;
    ses[s].mq_n = 0;
    ses[s].gfx = 0;
    ses[s].gfx_sel = 0;
    ses[s].gfx_save = 0;
    ses[s].gfx_dir = 0;
    ses[s].attr = ATTR;
    ses[s].ansi = 1;                /* wie OS/2: ANSI ist an          */
    ses[s].ast = 0;
    ses[s].arow = ses[s].acol = 0;
    ses[s].wtask = -1;
    cp_ses[s] = cp_defi;            /* Codepage: Vorgabe (EXEC erbt)    */
    set_desc(SCR_IDX(s), PG_LIN(u), SBYTES + sizeof(struct rkeys) - 1, ACC_KDATA);
    RK(s)->head = RK(s)->n = 0;
    RK(s)->scr = RK(s)->adv = 0;
    vio_title(s, title);
    vio_cls(s);
    return s;
}

void __far vio_title(int s, const char *title)
{
    int i;
    for (i = 0; i < 12 && title[i]; i++)
        ses[s].title[i] = title[i];
    ses[s].title[i] = 0;
    if (s == fg && ses[s].top && !ses[s].gfx)   /* Vollbild: keine Leiste */
        title_bar();
}

/* MEM: Seiten aller Sitzungen (Puffer, gesicherter Inhalt, Grafik) */
unsigned long __far vio_mem_pg(void)
{
    unsigned long n = 0;
    int s;
    for (s = 0; s < NSES; s++) {
        if (!ses[s].used)
            continue;
        n += PAGES(SBYTES);
        if (ses[s].save)
            n += SAVEU;
        if (ses[s].gfx_save)
            n += GFX_UNITS_S(s);
    }
    return n;
}

void __far vio_close(int s)
{
    if (!ses[s].used)
        return;
    mem_free(ses[s].unit, PAGES(SBYTES));
    if (ses[s].save) {
        mem_free(ses[s].save, SAVEU);
        ses[s].save = 0;
    }
    if (ses[s].gfx_save) {
        mem_free(ses[s].gfx_save, GFX_UNITS_S(s));
        ses[s].gfx_save = 0;
    }
    ses[s].used = 0;
    if (s == ov_ses || s == ov_host)
        ov_ses = -1;
    ses[s].wtask = -1;
    if (kwin == s)
        kwin = -1;
    gdt[SCR_IDX(s)].access = 0;
    if (s == fg) {
        fg = -1;
        vio_next();
    }
    kfg_upd();
}

int __far vio_used(int s)
{
    return ses[s].used;
}

/* Sitzung, die Tasten, Strg+C und den Ton bekommt: die vorn, oder in der
   GUI die Sitzung im Fenster mit dem Fokus (Bildschirm bleibt fg) */
int __far vio_fg(void)
{
    return kfg;
}

/* audio.c: Sitzung des Mischbilds, wenn es vorn ist - ihr Ton geht vor */
int __far vio_ovhost(void)
{
    return OV_ON() ? ov_host : -1;
}

void __far vio_focus(int s)
{
    if (s < 0 || s >= NSES || !ses[s].used || s == fg)
        return;
    gfx_out();                      /* Grafik der alten Sitzung sichern */
    fg = s;
    kfg_upd();
    kbd_flush();
    if (cp_ses[s] != cp_hwi) {      /* Codepage der Sitzung: Zeichensatz */
        cp_hw(cp_ses[s]);           /* und Tasten umstellen              */
        hw_lines = 0;               /* redraw laedt den Zeichensatz neu  */
    }
    redraw();
}

/* Sitzung auf dem Bildschirm (Codepage, kernel.c) */
int __far vio_front(void)
{
    return fg;
}

void __far vio_next(void)
{
    int n, s, von = OV_ON() ? ov_ses : fg;  /* Mischbild zaehlt als Box  */
    for (n = 1; n <= NSES; n++) {
        s = (von + n + NSES) % NSES;
        if (ses[s].used && (s != ov_host || ov_ses < 0) &&
            !vio_remote(s)) {           /* Fernsitzung (SSH): nicht hier */
            if (s != von)
                vio_focus(s);
            return;
        }
    }
}

/* ANSI wie ANSI.SYS bzw. OS/2 (VioSetAnsi): ESC[ Zeile;Spalte H/f, n A/B/C/D,
   s/u, 2J, K, Farben mit m. Tastenbelegung (p) und Modi (h/l) werden
   geschluckt. Farben: ANSI-Reihenfolge -> PC-Attribut */
static const unsigned char ansi_col[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };

static void ansi_sgr(struct session *p)
{
    unsigned i, v;
    if (!p->np)
        p->np = 1, p->par[0] = 0;
    for (i = 0; i < p->np; i++) {
        v = p->par[i];
        if (v == 0)
            p->attr = ATTR;
        else if (v == 1)
            p->attr |= 0x08;                /* hell                       */
        else if (v == 22)
            p->attr &= ~0x08;
        else if (v == 5)
            p->attr |= 0x80;                /* blinkend                   */
        else if (v == 25)
            p->attr &= ~0x80;
        else if (v == 7)                    /* invers                     */
            p->attr = (unsigned char)((p->attr & 0x88) | ((p->attr >> 4) & 7) |
                                      ((p->attr & 7) << 4));
        else if (v == 8)                    /* verdeckt                   */
            p->attr = (unsigned char)((p->attr & 0xF0) | ((p->attr >> 4) & 7));
        else if (v >= 30 && v <= 37)
            p->attr = (unsigned char)((p->attr & 0xF8) | ansi_col[v - 30]);
        else if (v == 39)
            p->attr = (unsigned char)((p->attr & 0xF8) | 7);
        else if (v >= 40 && v <= 47)
            p->attr = (unsigned char)((p->attr & 0x8F) | (ansi_col[v - 40] << 4));
        else if (v == 49)
            p->attr &= 0x8F;
    }
}

/* 1 = Zeichen gehoerte zu einer ANSI-Folge */
static int ansi_char(int s, char ch)
{
    struct session *p = &ses[s];
    unsigned n, c;

    if (p->ast == 0) {
        if (ch != 27 || !p->ansi)
            return 0;
        p->ast = 1;
        return 1;
    }
    if (p->ast == 1) {                      /* nach ESC                   */
        if (ch == '[') {
            p->ast = 2;
            p->np = 0;
            p->par[0] = 0;
            return 1;
        }
        p->ast = 0;                         /* anderes ESC x: weg         */
        return 1;
    }
    if (p->ast == 3) {                      /* in "..." (Tastenbelegung)  */
        if (ch == '"')
            p->ast = 2;
        return 1;
    }
    if (ch >= '0' && ch <= '9') {
        if (!p->np)
            p->np = 1, p->par[0] = 0;
        n = p->par[p->np - 1] * 10 + (unsigned)(ch - '0');
        p->par[p->np - 1] = (unsigned char)(n > 255 ? 255 : n);
        return 1;
    }
    if (ch == ';') {
        if (!p->np)
            p->np = 1, p->par[0] = 0;
        if (p->np < sizeof(p->par))
            p->par[p->np++] = 0;
        return 1;
    }
    if (ch == '"') {
        p->ast = 3;
        return 1;
    }
    if (ch == '=' || ch == '?')             /* ESC[=7h, ESC[?7h           */
        return 1;
    p->ast = 0;
    n = p->np ? p->par[0] : 0;
    switch (ch) {
    case 'H': case 'f':                     /* Cursor setzen (1-basiert)  */
        c = p->np > 1 ? p->par[1] : 0;
        p->row = (unsigned char)(n ? (n > p->rows ? p->rows - 1 : n - 1) : 0);
        p->col = (unsigned char)(c ? (c > SCOLS ? SCOLS - 1 : c - 1) : 0);
        break;
    case 'A':
        if (!n) n = 1;
        p->row = (unsigned char)(p->row > n ? p->row - n : 0);
        break;
    case 'B':
        if (!n) n = 1;
        p->row = (unsigned char)(p->row + n < p->rows ? p->row + n : p->rows - 1);
        break;
    case 'C':
        if (!n) n = 1;
        p->col = (unsigned char)(p->col + n < SCOLS ? p->col + n : SCOLS - 1);
        break;
    case 'D':
        if (!n) n = 1;
        p->col = (unsigned char)(p->col > n ? p->col - n : 0);
        break;
    case 's':
        p->arow = p->row;
        p->acol = p->col;
        break;
    case 'u':
        p->row = p->arow < p->rows ? p->arow : p->rows - 1;
        p->col = p->acol;
        break;
    case 'J':                               /* 2J (und J): ganz loeschen  */
        vio_cls(s);
        break;
    case 'K':                               /* bis Zeilenende loeschen    */
        for (c = p->col; c < SCOLS; c++)
            put(s, p->row, c, CELL(p->attr, ' '));
        break;
    case 'm':
        ansi_sgr(p);
        break;
    default:                                /* h, l, p, n ...: schlucken  */
        break;
    }
    return 1;
}

static void tty_char(int s, char ch)
{
    struct session *p = &ses[s];

    if (ansi_char(s, ch))
        return;
    switch (ch) {
    case '\r':
        p->col = 0;
        break;
    case '\n':                      /* LF allein reicht fuer neue Zeile */
        p->col = 0;
        p->row++;
        break;
    case '\b':
        if (p->col > 0)
            p->col--;
        else if (p->row > 0) {      /* lange Eingabezeile: zurueck in   */
            p->row--;               /* die vorige Bildschirmzeile       */
            p->col = SCOLS - 1;
        }
        break;
    case '\t':
        p->col = (unsigned char)((p->col + 8) & ~7);
        break;
    case 7:                         /* Klingel: still                   */
        break;
    default:
        put(s, p->row, p->col, CELL(p->attr, ch));
        p->col++;
    }
    if (p->col >= SCOLS) {
        p->col = 0;
        p->row++;
    }
    if (p->row >= p->rows) {
        scroll(s);
        p->row = (unsigned char)(p->rows - 1);
    }
}

void __far vio_tty(int s, unsigned sel, unsigned off, unsigned len)
{
    const char __far *p = MK_FP(sel, 0);
    if (s < 0 || !ses[s].used)
        return;
    while (len--) {
        tty_char(s, p[off]);
        off++;
    }
    if (s == fg)
        cur_dirty = 1;
}

/* VioSetAnsi: on 0/1, 2 = nur abfragen -> bisheriger Zustand */
int __far vio_ansi(int s, unsigned on)
{
    int old;
    if (s < 0 || !ses[s].used)
        return 0;
    old = ses[s].ansi;
    if (on < 2) {
        ses[s].ansi = (unsigned char)on;
        ses[s].ast = 0;
        if (!on)
            ses[s].attr = ATTR;
    }
    return old;
}

void __far vio_kputs(int s, const char *str)
{
    unsigned n = 0;
    while (str[n])
        n++;
    vio_tty(s, KDATA, (unsigned)str, n);
    klog(KDATA, (unsigned)str, n);  /* auch ins Protokoll (DMESG)       */
    vio_flush();                    /* Kernelmeldungen sofort zeigen    */
}

/* geaenderte Zeilen der Vordergrund-Sitzung in den Bildspeicher */
/* Strg+Umschalt+Esc und Strg+Alt+Entf (aus kbd_irq, IF aus): laeuft
   GUI.EXE in der Vordergrund-Sitzung, bekommt sie die Taste (KEY_TASKMGR:
   grafischer Task-Manager, KEY_CTRLALTDEL: Dialog Neu starten/
   Herunterfahren) -> 1. Liegt die letzte noch ungelesen vorn, kommt
   Strg+Alt+Entf binnen 3 s zum zweiten Mal oder ist keine GUI da -> 0,
   der Kernel macht es selbst (TASKMAN bzw. geordneter Neustart). Hat die
   GUI die Taste nach 3 s nicht gelesen, haengt sie: vio_flush schaltet um */
static unsigned char gk_fwd[2];
static unsigned long gk_at[2];
static int gk_take(unsigned k)
{
    if (kbd_head == kbd_tail || kbd_buf[kbd_tail] != k)
        return 0;
    kbd_tail = (unsigned char)((kbd_tail + 1) % KBD_NBUF);
    return 1;
}
/* laeuft GUI.EXE in der Vordergrund-Sitzung? */
static int gui_fg(void)
{
    int t;
    const char *m, *p;
    if (fg < 0)
        return 0;
    for (t = 0; t < NTASK; t++) {
        if (task[t].state == T_FREE || task[t].session != fg)
            continue;
        for (p = task[t].name, m = "GUI.EXE"; *m && (*p == *m || *p == *m + 32); p++, m++)
            ;
        if (!*m && !*p)
            return 1;
    }
    return 0;
}
/* Druck, Alt+Druck, Strg+Untbr (kbd_irq, IF aus): macht die GUI (clipbd.c).
   Haelt jemand die Taste fest, steht sie nur einmal im Puffer */
void __far vio_prt_key(unsigned k)
{
    unsigned char n = (unsigned char)((kbd_head + 1) % KBD_NBUF);
    if (n == kbd_tail || !gui_fg() ||
        (kbd_head != kbd_tail && kbd_buf[(kbd_head + KBD_NBUF - 1) % KBD_NBUF] == k))
        return;
    kbd_buf[kbd_head] = k;
    kbd_bufsh[kbd_head] = 0;
    kbd_head = n;
    if (k != KEY_BREAK)             /* ein CMD-Fenster behaelt die Tasten */
        vio_unwin();
}
int __far vio_gui_key(unsigned k)
{
    int i = k == KEY_CTRLALTDEL;
    unsigned char n;
    if (gk_fwd[i] && gk_take(k)) {
        gk_fwd[i] = 0;
        return 0;
    }
    gk_fwd[i] = 0;
    if (i && get_ticks() - gk_at[1] < 300)
        return 0;                   /* zweimal: wie Linux (systemd) sofort */
    n = (unsigned char)((kbd_head + 1) % KBD_NBUF);
    if (!gui_fg() || n == kbd_tail)
        return 0;
    kbd_buf[kbd_head] = k;
    kbd_bufsh[kbd_head] = 0;
    kbd_head = n;
    gk_fwd[i] = 1;
    vio_unwin();                    /* auch aus einem CMD-Fenster        */
    gk_at[i] = get_ticks();
    return 1;
}

void __far vio_flush(void)
{
    unsigned a, b, f;

    for (a = 0; a < 2; a++)
        if (gk_fwd[a] && get_ticks() - gk_at[a] >= 300) {
            f = irq_off();
            gk_fwd[a] = 0;
            if (gk_take(a ? KEY_CTRLALTDEL : KEY_TASKMGR)) {
                if (a)              /* GUI haengt: geordneter Neustart  */
                    reboot_count = 500;
                else                /* ... bzw. Text-Task-Manager       */
                    kbd_tm_req = 1;
            }
            irq_restore(f);
        }

    if (fg >= 0 && ses[fg].gfx) {   /* Grafik: Text bleibt im Puffer,   */
        gptr_update();              /* nur der Mauszeiger               */
        return;
    }
    if (fg < 0)
        return;
    if (sel_copy)                   /* Taste losgelassen: kopieren      */
        sel_finish();
    if (paste_req) {                /* rechte/mittlere Taste: einfuegen */
        paste_req = 0;
        if (clip_len) {
            paste_pos = 0;
            paste_s = (signed char)fg;
        }
    }
    f = irq_off();
    a = dlo;
    b = dhi;
    dlo = 0xFF;                     /* vor dem Kopieren: neue Aenderungen
                                       bleiben fuer den naechsten Lauf */
    dhi = 0;
    irq_restore(f);
    ptr_remove();
    if (a != 0xFF) {
        if (b >= ses[fg].rows)
            b = ses[fg].rows - 1;
        if (a <= b) {
            far_copy(VIDEO, (a + ses[fg].top) * SCOLS * 2, SCR_SEL(fg),
                     a * SCOLS * 2, (b - a + 1) * SCOLS * 2);
            sel_paint(a, b);
        }
    }
    if (cur_dirty) {
        cur_dirty = 0;
        cursor();
    }
    ptr_draw();
}

void __far vio_str(int s, int row, int col, unsigned sel, unsigned off,
             unsigned limit, unsigned char attr)
{
    const char __far *p = MK_FP(sel, 0);
    char c;

    if (s < 0 || !ses[s].used || row < 0 || row >= ses[s].rows)
        return;
    while (col < SCOLS && off <= limit) {
        c = p[off];
        if (c == 0)
            break;
        put(s, row, col++, CELL(attr, c));
        if (++off == 0)
            break;
    }
}

int __far vio_rows(int s)
{
    return (s >= 0 && ses[s].used) ? ses[s].rows : SROWS;
}


/* Vollbild ein/aus. Der normale Inhalt wird gesichert und danach wieder
   hergestellt (wie bei MS-DOS EDIT); das Vollbild beginnt leer. full |
   VIOSM_KEEP: sein Inhalt bleibt danach stehen (OS/2-Schicht: dort gibt
   es nur einen Bildschirm, die letzte Ausgabe bleibt sichtbar). */
void __far vio_setmode(int s, int full, int owner)
{
    struct session *p;
    unsigned short w[8];
    unsigned n, keep = full & VIOSM_KEEP;
    full &= 1;
    if (s < 0 || !ses[s].used || full == !ses[s].top)
        return;
    p = &ses[s];
    p->keep = (unsigned char)(full ? keep : 0);
    win_save(w);                            /* laeuft ohne Kernelsperre */
    if (full) {
        p->save = mem_alloc(SAVEU);
        if (p->save) {
            scratch_map(PG_LIN(p->save), NBYTES - 1);
            far_copy(SCRATCH, 0, SCR_SEL(s), 0, NBYTES);
            p->srow = p->row;
            p->scol = p->col;
        }
    }
    p->rows = (unsigned char)(full ? p->lines : p->lines - 2);
    p->top = (unsigned char)(full ? 0 : 1);
    p->hidecur = 0;
    p->owner = (signed char)(full ? owner : -1);
    if (!full && p->save) {
        if (keep) {                         /* bis zur Cursorzeile         */
            n = p->row >= p->rows ? p->row - p->rows + 1 : 0;
            if (n)
                far_copy(SCR_SEL(s), 0, SCR_SEL(s), n * 160, p->rows * 160);
            p->row -= (unsigned char)n;
        } else {
            scratch_map(PG_LIN(p->save), NBYTES - 1);
            far_copy(SCR_SEL(s), 0, SCRATCH, 0, NBYTES);
            p->row = p->srow;
            p->col = p->scol;
        }
        mem_free(p->save, SAVEU);
        p->save = 0;
        win_restore(w);
        if (s == fg)
            redraw();
        return;
    }
    win_restore(w);
    vio_cls(s);                     /* zeichnet im Vordergrund neu     */
}

/* VioGetBuf/VioShowBuf (logischer Bildschirmpuffer wie bei OS/2 1.x):
   Das Programm schreibt direkt in den Sitzungspuffer und meldet fertige
   Zeilen - erst dann werden sie als geaendert markiert und gezeigt. So
   sieht man nie halbfertige Bilder, und es braucht keinen FAPI-Aufruf je
   Zeile. */
unsigned long __far vio_buf_lin(int s)
{
    return PG_LIN(ses[s].unit);
}

void __far vio_showbuf(int s, unsigned a, unsigned b)
{
    if (s < 0 || !ses[s].used || s != fg || a > b)
        return;                             /* Hintergrund: beim Wechsel
                                               zeichnet redraw alles      */
    if (a >= ses[s].rows)
        return;
    if (b >= ses[s].rows)
        b = ses[s].rows - 1;
    mark((unsigned char)a, (unsigned char)b);
}

/* DOS-Box hat in ihren Bildschirm (= Sitzungspuffer) geschrieben */
void __far vio_dirty(int s)
{
    if (s >= 0 && s == fg && ses[s].used)
        mark(0, (unsigned char)(ses[s].rows - 1));
}

/* Programm endet: hatte es das Vollbild verlangt, wieder normal */
void __far vio_task_end(int s, int t)
{
    if (s >= 0 && ses[s].used && ses[s].gfx && ses[s].gfx_task == t)
        vio_setgfx(s, t, 0);                /* Grafik zuruecknehmen     */
    if (s >= 0 && ses[s].used && ses[s].mou_owner == t) {
        ses[s].mou_owner = -1;              /* Maus wieder frei         */
        ses[s].mou_show = 0;
        ses[s].mq_n = 0;
    }
    if (s >= 0 && ses[s].used && !ses[s].top && ses[s].owner == t)
        vio_setmode(s, ses[s].keep, -1);
    if (ov_task == t) {                     /* Mischbild endet: Box vorn */
        ov_task = -1;
        if (OV_ON())
            vio_focus(ov_ses);
        ov_ses = -1;
    }
    for (s = 0; s < NSES; s++)              /* Fensterwirt endet: Sitzung */
        if (ses[s].used && ses[s].wtask == t) { /* laeuft normal weiter */
            ses[s].wtask = -1;
            if (kwin == s)
                kwin = -1;
        }
    kfg_upd();
}

/* ---- Textsitzung im Fenster (6.6, docs/GUI-NATIV.md) --------------------
   Der Wirt (CONHOST, ein FX-Programm der GUI) startet ein Programm mit
   EXEC_WINDOW in einer eigenen Sitzung, die nicht nach vorn kommt. Er
   liest ihren Puffer ueber einen Alias (VW_GETBUF) und zeichnet ihn; hat
   sein Fenster den Fokus, bekommt die Sitzung die Tasten (kfg), der
   Bildschirm bleibt bei der GUI. Alt+Eingabe schaltet ins Vollbild und
   zurueck, wie im erweiterten Modus von Windows 3.x. */
void __far vio_winexec(int s, int t, int host)
{
    ses[s].wtask = (signed char)t;
    ses[s].wses = (unsigned char)host;  /* -1: EXEC_REMOTE (WS_FREI) */
    if (host >= 0)
        kwin = (signed char)s;
    kfg_upd();
}

/* Alt+Eingabe aus dem Tastatur-Interrupt: gilt es einer Fenster-Sitzung? */
int __far vio_winkey(void)
{
    return kfg != fg || (fg >= 0 && ses[fg].wtask >= 0);
}

/* Tasten der Oberflaeche (Strg+Esc, Alt+Tab, Alt+Leertaste, Strg+Alt+Entf,
   Strg+Umschalt+Esc) aus dem Tastatur-Interrupt: hat gerade ein Fenster
   die Tasten, bekommt die GUI sie zurueck und liest diese selbst; CONHOST
   holt sie sich mit dem Fokus wieder. Vorher landeten sie als Zeichen im
   Programm des Fensters. */
void __far vio_unwin(void)
{
    if (kfg != fg) {
        kwin = -1;
        kfg = fg;
    }
}

/* Alt+Eingabe (Scheduler): Fenster -> Vollbild, Vollbild -> Fenster */
void __far vio_winfull(void)
{
    if (kfg != fg && kfg >= 0)
        vio_focus(kfg);
    else if (fg >= 0 && ses[fg].wtask >= 0 && ses[fg].wses < NSES &&
             ses[ses[fg].wses].used) {
        kwin = (signed char)fg;
        vio_focus(ses[fg].wses);
    }
}

static void vio_wmouse(unsigned s, unsigned b, unsigned row, unsigned col);
static void vio_gmouse(unsigned s, unsigned b, int x, int y);
void __far vga_gwin(int t, struct fapi_viogst __far *v);   /* boxvga.c    */

unsigned __far kf_user_ok(unsigned sel, unsigned off, unsigned n, int wr);

/* VW_OVER: Mischbild des Tasks t vor die Box (Task b) bzw. weg */
static unsigned vio_over(unsigned b, int t)
{
    int h = task[t].session, s;
    if (!(b & 0x8000)) {
        if (ov_task == t) {
            s = OV_ON() ? ov_ses : -1;
            ov_ses = ov_task = -1;
        } else                          /* gestartet, noch ohne Bild      */
            s = h == fg && b < NTASK && task[b].state != T_FREE ? task[b].session : -1;
        if (s >= 0)
            vio_focus(s);
        kfg_upd();
        return 0;
    }
    b &= 0x7FFF;
    if (b >= NTASK || task[b].state == T_FREE || (ov_task >= 0 && ov_task != t))
        return FAPI_ERROR;
    s = task[b].session;
    if (h < 0 || s < 0 || s == h || !ses[s].used || (s != fg && h != fg))
        return FAPI_ERROR;
    ov_ses = (signed char)s;
    ov_host = (signed char)h;
    ov_task = (signed char)t;
    if (h == fg)
        kfg_upd();
    else
        vio_focus(h);
    return 0;
}

/* Fernzeiger aus einer Struktur des Programms: einmal lesen (die Pruefung
   kann schlafen, ein anderer Thread die Struktur derweil aendern) und mit
   der Stufe des Programms pruefen, wie es fapi_inner bei usel tut.
   -> Selektor zum Schreiben von n Byte ab off, 0 = nicht erlaubt */
static unsigned usr_buf(unsigned sel, unsigned off, unsigned n)
{
    sel |= 3;
    return kf_user_ok(sel, off, n, 1) ? sel : 0;
}

/* VW_GFX: Stand und Schatten der Grafik einer Box. Vorn steht das Bild
   auf der Karte, der Puffer ist dann alt (front = 1). */
static unsigned vio_gfxget(struct fapi_viogfx __far *v)
{
    unsigned short w[8];
    unsigned b = v->task, n = v->len, o, k, bo, bs;
    unsigned long lin;
    int s;
    if (b >= NTASK || task[b].state == T_FREE || (s = task[b].session) < 0 || !ses[s].used)
        return FAPI_ERROR;
    v->gfx = ses[s].gfx == RAWGFX;
    v->front = s == fg ? 1 : OV_ON() && s == ov_ses ? 2 : 0;
    v->mode = ses[s].vmode;
    v->kind = 0;
    if (!v->gfx || !ses[s].gfx_save)
        return n ? FAPI_ERROR : 0;
    lin = PG_LIN(ses[s].gfx_save);
    win_save(w);
    scratch_map(lin + RAW_REGS, 1023);
    v->kind = *(unsigned char __far *)MK_FP(SCRATCH, RAW_KIND);
    win_restore(w);
    if (!n)
        return 0;
    lin = v->off;                       /* einmal lesen: kf_user_ok schlaeft
                                           evtl., gfx_save kann danach weg sein */
    bo = v->bufo;
    if (lin >= VWG_SIZE || n > VWG_SIZE - lin || !(bs = usr_buf(v->bufs, bo, n)) ||
        !ses[s].gfx_save)
        return FAPI_ERROR;
    for (o = 0; o < n; o += k) {        /* stueckweise: fehlt eine Seite
                                           des Ziels, holt sie der Kernel */
        k = n - o > 0x4000 ? 0x4000 : n - o;
        if (!ses[s].gfx_save)
            return FAPI_ERROR;
        win_save(w);
        scratch_map(PG_LIN(ses[s].gfx_save) + lin + o, 0x3FFF);
        far_copy(bs, bo + o, SCRATCH, 0, k);
        win_restore(w);
    }
    return 0;
}

/* FAPI_VIOWIN fuer den Task t; p zeigt auf den Puffer des Aufrufers
   (VW_INFO, VW_FONT, Groesse geprueft). -> 0 / FAPI_ERROR */
unsigned __far vio_win(unsigned sub, unsigned s, void __far *p, int t, int ftask)
{
    unsigned on, b;
    if (sub == VW_FONT) {
        unsigned char __far *d = p;
        unsigned short w[8];
        unsigned c;
        win_save(w);
        if (cp_fontlin)
            scratch_map(cp_fontlin, 4095);
        else
            scratch_map(seg_lin(vga_font16), 4095);
        for (c = 0; c < 4096; c++)
            d[c] = *(unsigned char __far *)MK_FP(SCRATCH, c);
        win_restore(w);
        return 0;
    }
    if (sub == VW_OVER)
        return vio_over(s, t);
    if (sub == VW_GFX)
        return vio_gfxget(p);
    if (sub == VW_FOCUS && s == 0x7FFF) {   /* GUI: von jedem Fenster   */
        vio_unwin();                        /* zurueck                  */
        return 0;
    }
    on = s & 0x8000;
    b = s >> 8;                             /* VW_MOUSE: Tasten, Rad    */
    s &= sub == VW_MOUSE || sub == VW_GMOUSE ? 0xFF : 0x7FFF;
    if (s >= NSES || !ses[s].used || ses[s].wtask != t)
        return FAPI_ERROR;
    if (sub == VW_INFO) {
        struct fapi_viowin __far *v = p;
        int i;
        v->rows = ses[s].rows;
        v->cols = SCOLS;
        v->row = ses[s].row;
        v->col = ses[s].col;
        v->hidecur = ses[s].hidecur;
        v->gfx = ses[s].gfx;
        v->focus = kfg == (int)s;
        v->full = fg == (int)s;
        v->task = (unsigned)ftask;
        for (i = 0; i < 13; i++)
            v->title[i] = ses[s].title[i];
        return 0;
    }
    if (sub == VW_GSTAT) {                  /* ohne Box ist ihr Code weg */
        struct fapi_viogst __far *v = p;
        v->kind = v->gen = 0;
        v->pages = 0;
        if (ses[s].gfx == RAWGFX)
            vga_gwin(ses[s].gfx_task, v);
        return 0;
    }
    if (sub == VW_GMOUSE) {
        struct fapi_viogmou __far *m = p;
        vio_gmouse(s, b, m->x, m->y);
        return 0;
    }
    if (sub == VW_KEY) {                    /* Taste: DX                */
        struct rkeys __far *q = RK(s);
        unsigned f = irq_off();
        on = q->n < RKN;
        if (on) {
            q->k[(q->head + q->n) % RKN] = (unsigned short)(unsigned long)p;
            q->n++;
        }
        irq_restore(f);
        return on ? 0 : FAPI_ERR_AGAIN;
    }
    if (sub == VW_SNAP) {
        struct fapi_viosnap __far *v = p;
        unsigned bo = v->bufo, bs = usr_buf(v->bufs, bo, SLINES_MAX * SCOLS * 2);
        if (!bs)
            return FAPI_ERROR;
        v->rows = ses[s].rows;
        v->cols = SCOLS;
        v->row = ses[s].row;
        v->col = ses[s].col;
        v->hidecur = ses[s].hidecur;
        v->gfx = ses[s].gfx;
        v->scrolled = RK(s)->scr;
        RK(s)->scr = RK(s)->adv = 0;
        far_copy(bs, bo, SCR_SEL(s), 0, ses[s].rows * SCOLS * 2);
        return 0;
    }
    if (sub == VW_FOCUS) {
        if (on)                             /* CX Bit 15: an            */
            kwin = (signed char)s;
        else if (kwin == (int)s)
            kwin = -1;
        kfg_upd();
        return 0;
    }
    if (sub == VW_FULL) {
        kwin = (signed char)s;
        vio_focus(s);
        return 0;
    }
    if (sub == VW_LINES) {                  /* nur wachsen: der Puffer ist
                                               bis Zeile 50 schon leer   */
        on = (unsigned)(unsigned long)p;
        if ((on != 43 && on != 50) || !vga_ok || !ses[s].top || on <= ses[s].lines)
            return FAPI_ERROR;
        ses[s].lines = (unsigned char)on;
        ses[s].rows = (unsigned char)(on - 2);
        return 0;
    }
    if (sub == VW_MOUSE) {
        on = (unsigned)(unsigned long)p;      /* DX: Zeile << 8 | Spalte */
        vio_wmouse(s, b, on >> 8, on & 0xFF);
        return 0;
    }
    return sub == VW_GETBUF ? 0 : FAPI_ERROR;
}

/* ---- Maus --------------------------------------------------------------- */
static void ptr_remove(void)
{
    if (p_drawn) {
        if (VRAM[p_idx] == p_inv)           /* sonst schon ueberschrieben */
            VRAM[p_idx] = p_saved;
        p_drawn = 0;
    }
}

static void ptr_draw(void)
{
    unsigned r, c;
    if (p_drawn || fg < 0 || !mou_nbtn || ses[fg].gfx)
        return;
    if (ses[fg].mou_owner >= 0 ? !ses[fg].mou_show : !con_ptr)
        return;
    r = (unsigned)my >> 4;
    c = (unsigned)mx >> 3;
    if (r >= hw_lines || c >= SCOLS)
        return;
    p_idx = r * SCOLS + c;
    p_saved = VRAM[p_idx];
    p_inv = p_saved ^ 0x7700;
    VRAM[p_idx] = p_inv;
    p_drawn = 1;
}

/* Zwischenablage anlegen (einmal, beim ersten Kopieren: Markierung mit
   der Maus oder ClipPut; 18.12.2026 - vorher mit der ersten Sitzung,
   16 KB auch auf Rechnern, die nie kopieren). Nur ausserhalb von
   Interrupts (vio_flush, FAPI): kseg_alloc schlaeft nicht. */
static void clip_init(void)
{
    if (!clip_sel)
        clip_sel = kseg_alloc(CLIP_MAX);
}

/* Zeilen der Markierung (Sitzung) neu zeichnen lassen */
static void sel_mark(unsigned a, unsigned b, unsigned c)
{
    unsigned lo = a, hi = a;
    if (b < lo) lo = b;
    if (c < lo) lo = c;
    if (b > hi) hi = b;
    if (c > hi) hi = c;
    mark((unsigned char)(lo / SCOLS), (unsigned char)(hi / SCOLS));
}

/* markierte Zellen in den Pufferzeilen a..b im Bildspeicher umdrehen
   (nur frisch kopierte Zeilen - sonst hoebe XOR die Markierung auf) */
static void sel_paint(unsigned a, unsigned b)
{
    unsigned lo, hi, i, top;
    if (!sel_on || sel_s != fg || fg < 0)
        return;
    lo = sel_a < sel_b ? sel_a : sel_b;
    hi = sel_a < sel_b ? sel_b : sel_a;
    if (lo < a * SCOLS)
        lo = a * SCOLS;
    if (hi > b * SCOLS + SCOLS - 1)
        hi = b * SCOLS + SCOLS - 1;
    top = ses[fg].top * SCOLS;
    for (i = lo; i <= hi; i++)
        VRAM[top + i] ^= 0x7700;
}

/* Markierung beendet: Text in die Zwischenablage (Zeilenende CR LF,
   Leerzeichen am Zeilenende weg), Markierung vom Bildschirm nehmen */
static void sel_finish(void)
{
    unsigned lo, hi, i, r, e, n = 0, f;
    unsigned short __far *bp;
    char __far *d;

    if (sel_on)
        clip_init();
    f = irq_off();
    sel_copy = 0;
    if (!sel_on) {
        irq_restore(f);
        return;
    }
    sel_on = 0;
    lo = sel_a < sel_b ? sel_a : sel_b;
    hi = sel_a < sel_b ? sel_b : sel_a;
    irq_restore(f);
    if (sel_s != fg || fg < 0)
        return;
    mark((unsigned char)(lo / SCOLS), (unsigned char)(hi / SCOLS));
    if (!clip_sel || lo == hi)
        return;                         /* nur geklickt: nichts kopieren */
    bp = BUF(fg);
    d = MK_FP(clip_sel, 0);
    for (r = lo / SCOLS; r <= hi / SCOLS; r++) {
        i = r == lo / SCOLS ? lo : r * SCOLS;
        e = r == hi / SCOLS ? hi : r * SCOLS + SCOLS - 1;
        if (r != hi / SCOLS)            /* Leerzeichen am Ende weg       */
            while (e > i && (unsigned char)bp[e] == ' ')
                e--;
        if (r != hi / SCOLS && (unsigned char)bp[e] == ' ')
            i = e + 1;                  /* leere Zeile                   */
        for (; i <= e && n < CLIP_MAX - 2; i++)
            d[n++] = (char)bp[i];
        if (r != hi / SCOLS && n < CLIP_MAX - 2) {
            d[n++] = '\r';
            d[n++] = '\n';
        }
    }
    clip_len = n;
}

/* naechstes eingefuegtes Zeichen fuer kbd_get (take = 1) / kbd_peek;
   -1 = nichts einzufuegen. CR, LF und CR LF werden zu Enter. */
int __far vio_paste(int take)
{
    const char __far *d;
    unsigned char c;
    unsigned f = irq_off();
    int k = -1;

    if (wk_n) {                         /* Rad: Pfeil auf/ab (wheel_keys) */
        if (wk_s != kfg)
            wk_n = 0;
        else {
            k = wk_n < 0 ? 0x4800 : 0x5000;
            if (take)
                wk_n += wk_n < 0 ? 1 : -1;
            irq_restore(f);
            return k;
        }
    }
    if (paste_s >= 0 && (paste_s != fg || paste_pos >= clip_len))
        paste_s = -1;                   /* Sitzung gewechselt / fertig   */
    if (paste_s >= 0) {
        d = MK_FP(clip_sel, 0);
        c = (unsigned char)d[paste_pos];
        if (c == '\n' && paste_pos > 0 && d[paste_pos - 1] == '\r') {
            paste_pos++;                /* LF nach CR: schon Enter       */
            if (paste_pos >= clip_len) {
                paste_s = -1;
                irq_restore(f);
                return -1;
            }
            c = (unsigned char)d[paste_pos];
        }
        k = (c == '\r' || c == '\n') ? 0x1C0D : (c == '\t' ? 0x0F09 : c);
        if (take)
            paste_pos++;
    }
    irq_restore(f);
    return k;
}

/* ClipPut/ClipGet: Zwischenablage <-> sel:off (Laenge geprueft) */
unsigned __far vio_clip_put(unsigned sel, unsigned off, unsigned len)
{
    if (len)
        clip_init();
    if (!clip_sel)
        return 0;
    if (len > CLIP_MAX)
        len = CLIP_MAX;
    far_copy(clip_sel, 0, sel, off, len);
    clip_len = len;
    return len;
}

unsigned __far vio_clip_get(unsigned sel, unsigned off, unsigned max)
{
    unsigned n = clip_len < max ? clip_len : max;
    if (clip_sel && n)
        far_copy(sel, off, clip_sel, 0, n);
    return clip_len;
}

/* Treiber meldet die Maus an (DevHlp MouReg) */
void __far vio_mou_reg(unsigned buttons, unsigned irq)
{
    mou_kind = (unsigned char)(buttons >> 8);   /* fuer INT 33h 24h     */
    mou_irqn = (unsigned char)irq;
    buttons &= 0xFF;
    mou_nbtn = (unsigned char)(buttons > 3 ? 3 : buttons);
    mx = SCOLS * 8 / 2;
    my = 12 * 16;
}

void __far vio_mou_unreg(void)
{
    ptr_remove();
    mou_nbtn = 0;
    mou_bs[0].b = mou_bs[1].b = mou_bs[2].b = 0;
}

/* Rad in einer Textsitzung ohne Mausprogramm (6.8): drei Zeilen je Raste
   als Pfeiltasten wie bei xterm im Vollbild - nur, wenn das Programm den
   Bildschirm fuer sich hat (VioSetMode(1)) oder die Schreibmarke
   versteckt (LESS); an der Eingabezeile blaetterte es sonst in den alten
   Befehlen. IF ist aus. */
static void wheel_keys(int s, int n)
{
    if (s != kfg || (ses[s].top && !ses[s].hidecur))
        return;
    if (wk_s != s || (wk_n ^ n) < 0)
        wk_n = 0;                           /* andere Richtung: gleich  */
    wk_s = (signed char)s;
    n = wk_n + n * 3;
    wk_n = (signed char)(n > 30 ? 30 : n < -30 ? -30 : n);
}

/* Rasten n auf die des letzten wartenden Ereignisses (gleiche Tasten)
   legen: dreht man schneller, als das Programm liest, zaehlt trotzdem
   jede -> 1 erledigt */
static int wheel_add(int s, unsigned b, int n)
{
    struct session *p = &ses[s];
    struct mouev *e = &mq[s][(p->mq_head + p->mq_n + MQ_LEN - 1) % MQ_LEN];
    if (!p->mq_n || (e->b & 7) != b || !(e->b & 0xF8))
        return 0;
    n += EV_WHEEL(e->b);
    n = n > 15 ? 15 : n < -15 ? -15 : n;
    e->b = (unsigned char)(b | (n << 3));
    return 1;
}

/* groesster Wert von mx/my im Bild; Grafik: virtuelles Raster wie beim
   Maustreiber von Microsoft - 12h 640x480 Punkte, 13h 640x400 (halbiert
   320x200), Mode X 640x480 (halbiert 320x240) */
static unsigned mou_xm(unsigned char gm)
{
    return gm == VESAGFX ? vp_xm : SCOLS * 8 - 1;
}
static unsigned mou_ym(unsigned char gm)
{
    return PLANAR(gm) ? 479 : gm == 0x13 ? 399 : gm == VESAGFX ? vp_ym : hw_lines * 16 - 1;
}

/* DOS-Box in Grafik vorn? Dort rechnen Spiele und Windows 3.1 mit
   Schritten ohne Rand, eine Stelle hilft ihnen nicht */
static int mou_rel(void)
{
    int fs = OV_ON() ? ov_ses : fg, i;
    if (fs < 0 || !ses[fs].gfx)
        return 0;
    for (i = 0; i < NBOX; i++)
        if (box_ses[i] == fs)
            return 1;
    return 0;
}

/* aus der Interruptroutine (IF aus): bewegen, Ereignis einreihen; das
   obere Byte von buttons sind Rasten des Rads (DH_MOUEVENT2, sonst 0) */
static void mou_event(unsigned buttons, int dx, int dy)
{
    int wh = (signed char)(buttons >> 8);
    unsigned or_ = (unsigned)my >> 4, oc = (unsigned)mx >> 3, r, c, n;
    int fs = OV_ON() ? ov_ses : fg;            /* Mischbild: Maus der Box */
    unsigned char gm = fs >= 0 ? ses[fs].gfx : 0;
    int ox = mx, oy = my, gx, gy;
    struct session *p;
    struct mouev *e;

    buttons &= 7;
    wh = wh > 15 ? 15 : wh < -15 ? -15 : wh;
    if (!mab)
        mab_s = mab_ls = -1;
    else if (gm)
        ;
    else if (fs >= 0 && ses[fs].mou_owner >= 0) {   /* Box: s. vio_mou_at */
        if (mou_as != fs || mab_ls != fs) {
            mou_as = mab_ls = (signed char)fs;
            mou_adx = mou_ady = 0;
        } else {
            mou_adx += mx + dx - mab_x;
            mou_ady += my + dy - mab_y;
        }
        mab_x = mx + dx;
        mab_y = my + dy;
        mab_s = (signed char)fs;
    }
    if (!mab && fs >= 0 && ses[fs].mou_owner >= 0) {    /* fuer INT 33h der Box  */
        if (mou_as != fs) {
            mou_as = (signed char)fs;
            mou_adx = mou_ady = 0;
        }
        mou_adx += dx;
        mou_ady += dy;
    }
    if (gm && mou_acc && !mab) {                    /* Systemsteuerung, Maus    */
        dx = mou_scale(dx);
        dy = mou_scale(dy);
    }
    mx += dx;
    my += dy;
    if (mx < 0) mx = 0;
    n = mou_xm(gm);
    if (mx > (int)n) mx = (int)n;
    if (my < 0) my = 0;
    n = mou_ym(gm);
    if (my > (int)n) my = (int)n;
    gx = gm == 0x13 || gm == MODEX ? mx >> 1 : mx;
    gy = gm == 0x13 || gm == MODEX ? my >> 1 : my;
    r = (unsigned)my >> 4;
    c = (unsigned)mx >> 3;
    if (gm) {                               /* Grafik: Bildpunkt zaehlt */
        if ((gm == 0x13 || gm == MODEX ? (ox >> 1 == gx && oy >> 1 == gy) : (ox == gx && oy == gy)) &&
            buttons == mbtn && !wh)
            return;
    } else if (r == or_ && c == oc && buttons == mbtn && !wh)
        return;                             /* gleiche Zelle            */
    n = mbtn;                               /* Tasten vorher            */
    mbtn = (unsigned char)buttons;
    cur_dirty = 1;                          /* vio_flush zeichnet neu   */
    if (fs < 0)
        return;
    p = &ses[fs];
    if (gm && p->mou_owner < 0)
        return;                             /* Grafik ohne Mausprogramm */
    if (p->mou_owner < 0) {                 /* Konsolenmaus (Kernel)    */
        if (wh)
            wheel_keys(fs, wh);
        con_ptr = 1;
        r -= p->top;
        if (r < p->rows) {
            c += r * SCOLS;                 /* Zelle in der Sitzung     */
            if ((buttons & MOU_LEFT) && !(n & MOU_LEFT)) {
                if (sel_on && sel_s == fs)
                    sel_mark(sel_a, sel_b, c);
                sel_on = 1;
                sel_s = (signed char)fs;
                sel_a = sel_b = c;
                sel_mark(c, c, c);
            } else if ((buttons & MOU_LEFT) && sel_on && sel_s == fs && c != sel_b) {
                sel_mark(sel_a, sel_b, c);
                sel_b = c;
            }
        }
        if (!(buttons & MOU_LEFT) && (n & MOU_LEFT) && sel_on)
            sel_copy = 1;                   /* kopieren in vio_flush    */
        if ((buttons & (MOU_RIGHT | MOU_MIDDLE)) && !(n & (MOU_RIGHT | MOU_MIDDLE)))
            paste_req = 1;
        return;
    }
    if (gm) {                               /* Grafik: Zelle zu 8x8 Punkten */
        r = (unsigned)gy >> 3;
        c = (unsigned)gx >> 3;
    } else {
        r -= p->top;                        /* Zeile der Sitzung        */
        if (r >= p->rows)
            r = 0xFF;
    }
    if (wh && wheel_add(fs, buttons, wh))
        return;
    /* ab halb voll: letzte Bewegung ersetzen, damit Klicks Platz haben,
       waehrend die GUI ein rechnendes Programm nicht unterbricht */
    n = (p->mq_head + p->mq_n + MQ_LEN - 1) % MQ_LEN;
    if (!wh && p->mq_n >= MQ_LEN / 2 && mq[fs][n].b == buttons &&
        mq[fs][(n + MQ_LEN - 1) % MQ_LEN].b == buttons)
        ;
    else if (p->mq_n == MQ_LEN)
        return;                             /* voll, Taste geht vor: verwerfen */
    else
        n = (p->mq_head + p->mq_n++) % MQ_LEN;
    e = &mq[fs][n];
    e->b = (unsigned char)(buttons | (wh << 3));
    e->row = (unsigned char)r;
    e->col = (unsigned char)c;
    e->x = (unsigned short)(gm ? gx : mx);  /* Text: virtuell 640x... */
    e->y = (unsigned short)(gm ? gy : my);
    e->t = (unsigned short)ticks;           /* Zeitpunkt (Doppelklick)  */
    if (p->mou_owner == ne_pht)             /* irq0 -> SEG_PTRHND       */
        mou_new = 1;
}

/* Mehrere Maeuse (PS/2 und USB; VMware Fusion speist beide zugleich): eine
   Taste ist gedrueckt, solange sie auf einer gedrueckt ist - sonst hob die
   Bewegung der einen das Halten auf der anderen auf (Ziehen ging nicht,
   31.12.2026). src = Datensegment des Treibers, b = seine Tasten -> Tasten
   der uebrigen. Nur wer eine haelt, belegt einen Platz. */
static unsigned mou_held(unsigned src, unsigned char b)
{
    unsigned i, r = 0;
    for (i = 0; i < 3; i++)
        if (mou_bs[i].src == src)
            mou_bs[i].b = 0;
    for (i = 0; i < 3; i++) {
        if (!mou_bs[i].b && b) {
            mou_bs[i].src = src;
            mou_bs[i].b = b;
            b = 0;
        } else if (mou_bs[i].src != src)
            r |= mou_bs[i].b;
    }
    return r;
}

/* DH_MOUEVENT, DH_MOUEVENT2 (Schritte, dy in devhlp_dx) -> 0 oder MOUR_ABS;
   DH_MOUABS (6.10): der Zeiger steht bei x, y (0-FFFFh vom Bild), y in
   devhlp_dx -> 0 oder MOUR_REL */
extern unsigned short devhlp_dx;
unsigned mul_hi(unsigned a, unsigned b);
#pragma aux mul_hi = "mul dx" __parm [__ax] [__dx] __value [__dx] __modify [__ax __dx];
unsigned __far vio_mou_event(unsigned fn, unsigned buttons, unsigned x, unsigned src)
{
    int fs = OV_ON() ? ov_ses : fg, rel = mou_rel();
    unsigned char gm = fs >= 0 ? ses[fs].gfx : 0;
    if (fn == DH_MOUEVENT)
        buttons &= 0xFF;                /* Rad nur mit DH_MOUEVENT2      */
    buttons |= mou_held(src, (unsigned char)(buttons & 7));
    if (fn != DH_MOUABS) {
        mou_event(buttons, (int)x, (int)devhlp_dx);
        return rel ? 0 : MOUR_ABS;
    }
    if (rel) {
        mou_event(buttons, 0, 0);
        return MOUR_REL;
    }
    mab = 1;
    mou_event(buttons, (int)mul_hi(x, mou_xm(gm) + 1) - mx,
              (int)mul_hi(devhlp_dx, mou_ym(gm) + 1) - my);
    mab = 0;
    return 0;
}

/* DOS-Box: Stelle in der Sitzung seit dem letzten Abruf -> 1 = neue */
int __far vio_mou_at(int s, unsigned *x, unsigned *y)
{
    unsigned f = irq_off();
    int r = s >= 0 && mab_s == s;
    if (r) {
        mab_s = -1;
        *x = (unsigned)mab_x;
        *y = (unsigned)(mab_y - (ses[s].top << 4));
        if ((int)*y < 0)
            *y = 0;
    }
    irq_restore(f);
    return r;
}

/* MouOpen: Ereignisse fuer die Sitzung an -> Tasten, 0 = keine Maus */
unsigned __far vio_mou_open(int s, int t)
{
    unsigned f;
    if (!mou_nbtn || s < 0 || !ses[s].used)
        return 0;
    f = irq_off();
    ses[s].mou_owner = (signed char)t;
    ses[s].mou_show = 0;
    ses[s].mq_n = 0;
    irq_restore(f);
    return mou_nbtn;
}

/* naechstes Ereignis nach e (10 Byte: Tasten, Zeile, Spalte, Rasten des
   Rads, x, y, Takt beim Eintreffen); 0 = keins */
int __far vio_mou_read(int s, unsigned char *e, int peek)
{
    unsigned f;
    struct mouev *q;
    if (s < 0 || !ses[s].used || ses[s].mou_owner < 0)
        return 0;
    f = irq_off();
    if (!ses[s].mq_n) {
        irq_restore(f);
        return 0;
    }
    if (ses[s].mou_owner == ne_pht)
        mou_new = 0;
    q = &mq[s][peek ? (ses[s].mq_head + ses[s].mq_n - 1) % MQ_LEN : ses[s].mq_head];
    e[0] = q->b & 7;
    e[1] = q->row;
    e[2] = q->col;
    e[3] = (unsigned char)EV_WHEEL(q->b);
    e[4] = (unsigned char)q->x;
    e[5] = (unsigned char)(q->x >> 8);
    e[6] = (unsigned char)q->y;
    e[7] = (unsigned char)(q->y >> 8);
    e[8] = (unsigned char)q->t;
    e[9] = (unsigned char)(q->t >> 8);
    if (!peek) {
        ses[s].mq_head = (unsigned char)((ses[s].mq_head + 1) % MQ_LEN);
        ses[s].mq_n--;
    }
    irq_restore(f);
    return 1;
}

/* DOS-Box (INT 33h): gesammelte Mickeys seit dem letzten Abruf und
   Tasten jetzt; -> Tasten */
unsigned __far vio_mou_delta(int s, int *dx, int *dy)
{
    unsigned f = irq_off();
    *dx = *dy = 0;
    if (mou_as == s) {
        *dx = mou_adx;
        *dy = mou_ady;
        mou_adx = mou_ady = 0;
    }
    if (wm_s == s) {                        /* Fenster: Maus der GUI    */
        *dx += wm_dx;
        *dy += wm_dy;
        wm_dx = wm_dy = 0;
    }
    irq_restore(f);
    return mbtn;
}

/* Maus im Fenster einer Textsitzung (VW_MOUSE, 6.6): der Wirt (CONHOST)
   meldet Zelle und Tasten unter dem Mauszeiger der GUI. Programme mit
   MouOpen bekommen ein Ereignis wie von vio_mou_event; die DOS-Box
   (VMOUSE.SYS rechnet relativ) bekommt als Mickeys den Weg von der Zelle,
   die sie zuletzt mit VM_POS gemeldet hat, zur Zielzelle - so laeuft ihr
   Zeiger nicht weg, auch wenn sie ihn selbst setzt (INT 33h 04h). */
static void wm_put(unsigned s, unsigned b, unsigned row, unsigned col,
                   unsigned x, unsigned y)          /* Interrupts aus     */
{
    unsigned n;
    struct session *p = &ses[s];
    struct mouev *e;
    if (p->mq_n && !EV_WHEEL(b)) {          /* gleiche Zelle und Tasten */
        e = &mq[s][(p->mq_head + p->mq_n - 1) % MQ_LEN];
        if (e->b == b && e->row == row && e->col == col)
            return;
    }
    if (p->mq_n == MQ_LEN && !EV_WHEEL(b) && mq[s][(p->mq_head + MQ_LEN - 1) % MQ_LEN].b == b)
        n = (p->mq_head + MQ_LEN - 1) % MQ_LEN;
    else if (p->mq_n == MQ_LEN)
        return;
    else
        n = (p->mq_head + p->mq_n++) % MQ_LEN;
    e = &mq[s][n];
    e->b = (unsigned char)b;
    e->row = (unsigned char)row;
    e->col = (unsigned char)col;
    e->x = (unsigned short)x;
    e->y = (unsigned short)y;
    e->t = (unsigned short)ticks;
}

/* dasselbe fuer eine Box in Grafik (VW_GMOUSE): Stelle im Bild 640 x 200;
   VMOUSE.SYS bekommt sie wie von einer Maus mit fester Stelle (vio_mou_at)
   und dazu den Weg in Mickeys (8 je 8 Punkte, 16 senkrecht) */
static void vio_gmouse(unsigned s, unsigned b, int x, int y)
{
    unsigned f;
    struct session *p = &ses[s];
    if (p->gfx != RAWGFX || p->mou_owner < 0 || x > 639 || y > 199 || x < 0 || y < 0)
        return;
    f = irq_off();
    y = y * 2 + (p->top << 4);              /* vio_mou_at zieht top ab  */
    if (mou_as != (int)s || mab_ls != (int)s) {
        mou_as = mab_ls = (signed char)s;
        mou_adx = mou_ady = 0;
    } else {
        mou_adx += x - mab_x;
        mou_ady += y - mab_y;
    }
    mab_x = x;
    mab_y = y;
    mab_s = (signed char)s;
    if (!EV_WHEEL(b) || !wheel_add(s, b & 7, EV_WHEEL(b)))
        wm_put(s, b, y >> 4, x >> 3, x, y);
    irq_restore(f);
}

static void vio_wmouse(unsigned s, unsigned b, unsigned row, unsigned col)
{
    unsigned f;
    struct session *p = &ses[s];
    int wh = EV_WHEEL(b);
    if (p->gfx)
        return;
    if (p->mou_owner < 0) {                 /* kein Mausprogramm        */
        f = irq_off();
        if (wh)
            wheel_keys(s, wh);
        irq_restore(f);
        return;
    }
    if (row >= p->rows)
        row = p->rows - 1;
    if (col >= SCOLS)
        col = SCOLS - 1;
    f = irq_off();
    if (wm_s != (int)s) {                   /* Box hat noch nichts gemeldet */
        wm_s = (signed char)s;
        wm_br = (unsigned char)row;
        wm_bc = (unsigned char)col;
    }
    wm_dx = ((int)col - wm_bc) * 8;         /* VMOUSE: 8 Mickeys je Zelle */
    wm_dy = ((int)row - wm_br) * 16;        /* waagrecht, 16 senkrecht  */
    if (wh && wheel_add(s, b & 7, wh)) {
        irq_restore(f);
        return;
    }
    wm_put(s, b, row, col, col * 8, (row + p->top) * 16);
    irq_restore(f);
}

/* DOS-Box im Textmodus: Zeiger an Zeile/Spalte (die Box rechnet selbst) */
void __far vio_mou_pos(int s, int row, int col)
{
    unsigned f;
    if (s >= 0 && s < NSES && ses[s].wtask >= 0) {  /* Fenster: Stand merken */
        f = irq_off();
        if (wm_s != s) {
            wm_s = (signed char)s;
            wm_dx = wm_dy = 0;
        }
        wm_br = (unsigned char)row;
        wm_bc = (unsigned char)col;
        irq_restore(f);
    }
    if (s != fg || ses[s].gfx)
        return;
    f = irq_off();
    mx = col * 8;
    my = (row + ses[s].top) * 16;
    cur_dirty = 1;
    irq_restore(f);
}

/* Maus der Sitzung wieder frei (DOS-Box geparkt / Programm zu Ende) */
void __far vio_mou_close(int s, int t)
{
    if (s < 0 || !ses[s].used || ses[s].mou_owner != t)
        return;
    ses[s].mou_owner = -1;
    ses[s].mou_show = 0;
    cur_dirty = 1;
}

/* FAPI_MOUSHOWPTR ab BX = 2 (6.7): Beschleunigung der Zeigerbewegung in
   der Grafik (MOU_ACCEL), Sitzung vorn? (MOU_ISFG), Zeiger versetzen
   (MOU_SETXY, 6.8; die Grenzen prueft die naechste Bewegung) */
unsigned __far vio_mou_ctl(int s, unsigned fn, unsigned v, unsigned y)
{
    if (fn == MOU_ACCEL)
        mou_acc = v;
    if (s < 0 || s != fg)
        return 0;
    if (fn == MOU_SETXY && ses[s].mou_owner >= 0) {
        unsigned f = irq_off();
        mx = v;
        my = y;
        cur_dirty = 1;
        irq_restore(f);
    }
    return 1;
}
static int mou_scale(int d)
{
    int a = d < 0 ? -d : d;
    if (a > (int)(mou_acc & 127)) {
        d += d;
        if ((mou_acc & 0x8000) && a > (int)((mou_acc >> 7) & 127))
            d += d;
    }
    return d;
}

void __far vio_mou_show(int s, int on)
{
    if (s < 0 || !ses[s].used || ses[s].mou_owner < 0)
        return;
    ses[s].mou_show = (unsigned char)(on != 0);
    cur_dirty = 1;
}

void __far vio_setcur(int s, int row, int col)
{
    if (s < 0 || !ses[s].used)
        return;
    if (row == 0xFF) {
        ses[s].hidecur = 1;
    } else {
        if (row >= ses[s].rows || col >= SCOLS)
            return;
        ses[s].hidecur = 0;
        ses[s].row = (unsigned char)row;
        ses[s].col = (unsigned char)col;
    }
    if (s == fg)
        cur_dirty = 1;
}

/* Cursor der Sitzung: Zeile << 8 | Spalte, Bit 15 = verborgen
   (FAPI_VIOSETCURPOS BX = FFFEh, VIOCALLS.VioGetCurPos) */
unsigned __far vio_getcur(int s)
{
    if (s < 0 || !ses[s].used)
        return 0;
    return (ses[s].row << 8) | ses[s].col | (ses[s].hidecur ? 0x8000U : 0);
}

/* Bildschirmzeilen der Sitzung (MODE CON LINES=): 25, 43, 50 (nur VGA);
   0 = nur fragen. Nicht im Vollbild. Der Inhalt wird geloescht.
   -> Zeilenzahl oder -1 */
int __far vio_setlines(int s, int n)
{
    if (s < 0 || !ses[s].used)
        return -1;
    if (n == 0)
        return ses[s].lines;
    if ((n != 25 && n != 43 && n != 50) || (n != 25 && !vga_ok) ||
        !ses[s].top)
        return -1;
    ses[s].lines = (unsigned char)n;
    ses[s].rows = (unsigned char)(n - 2);
    vio_cls(s);
    if (s == fg)
        redraw();
    return n;
}

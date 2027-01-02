/* SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0
 * AT-DOS 7.x - Fenster der FAPI32, innen */
#ifndef GI_H
#define GI_H
#include "../fapi/lib.h"
#include "../prog/dsp.h"
#include "atgui.h"
#include "help.h"

#define BARH    19              /* Menueleiste */
#define SBW     17              /* Bildlaufleiste */
#define CAPH    19              /* Titel eines Fensters im Fenster */
#define FRW     4               /* dessen Rahmen */


struct rc { int x0, y0, x1, y1; };      /* x1, y1 gehoeren nicht mehr dazu */
#define EMPTY(r) ((r).x0 >= (r).x1 || (r).y0 >= (r).y1)
static inline int cut(struct rc *a, const struct rc *b)
{
    if (b->x0 > a->x0) a->x0 = b->x0;
    if (b->y0 > a->y0) a->y0 = b->y0;
    if (b->x1 < a->x1) a->x1 = b->x1;
    if (b->y1 < a->y1) a->y1 = b->y1;
    return !EMPTY(*a);
}
#define NRGN    40
struct rgn { int n; struct rc r[NRGN]; };
void rgn_sub(struct rgn *g, const struct rc *r);

struct cls {
    struct cls *next;
    char name[32];
    GUIPROC proc;
    unsigned style, cbwnd;
    HBRUSH bg;
    HICON icon;
};
struct sb { int lo, hi, pos, on; };
struct thr;
struct wnd {
    HWND h;
    struct wnd *parent, *owner, *child, *next;  /* child: oberstes zuerst */
    struct cls *cls;
    struct thr *thr;
    GUIPROC proc;
    DWORD style, ex;
    char *text;
    int x, y, w, h_;            /* im Inhalt des Elternfensters bzw. Bildschirm */
    struct rc c;                /* Inhalt, ab der eigenen Ecke */
    struct rc rest;             /* Lage vor Symbol oder Vollbild */
    uint8_t sized;                      /* DE_SIZE war da, DE_PLACE folgt */
    unsigned id;                /* Kind: Nummer, sonst Menue */
    long *extra;
    void *data;                 /* der eingebauten Klassen */
    struct rc upd;              /* neu zu zeichnen, im Inhalt; leer = nichts */
    uint8_t erase, nc, noredraw, wid;   /* wid: Fenster beim Dienst, 0 = keins */
    uint8_t dead, active, mini, deskopen;
    struct sb sb[2];            /* SB_HORZ, SB_VERT */
    HFONT font;
    HWND notify;                /* bekommt die Meldungen statt des Elternfensters */
    unsigned extra0;            /* STATIC: Symbol */
    uint8_t popup;              /* Fenster ohne Rahmen (DW_POPUP) */
    HWND focus;                 /* zuletzt, je Hauptfenster */
    HMENU sysm;
    struct dlg *dlg;
    HWND mdi_active;            /* MDI-Rahmenflaeche: vorderes Kind */
    HMENU mdi_menu;
    unsigned mdi_first;
};
struct dlg { GUIPROC proc; int ended, rc; long result; unsigned def; HFONT font; };

struct qmsg { MSG m; int ch; unsigned keys; };  /* keys: Umschalt usw., als es geschah */
#define NQ      128
struct thr {
    struct thr *next;
    struct qmsg q[NQ];
    unsigned qr, qn;
    int32_t ev;                 /* weckt ihn */
    int wake;                   /* ein anderer hat ihm etwas zu zeichnen gegeben */
    int quit, qcode, ch, ch_sys;
};
extern struct thr *me;          /* wer gerade laeuft */
void post(struct wnd *w, unsigned m, unsigned wp, DWORD lp, int ch);
int  pump(unsigned ms);         /* Ereignisse holen, 0 = Frist um */
uint32_t ms_now(void);

struct wnd *W(HWND h);
extern struct wnd *desk;        /* seine Kinder sind die Hauptfenster */
extern HWND h_focus, h_capture, h_active;
extern int m_x, m_y;            /* Zeiger auf dem Bildschirm */
extern unsigned m_buttons, m_keys;      /* 1, 2, 4; NKM_* */
struct wnd *top_of(struct wnd *w);
void origin(struct wnd *w, int *x, int *y);     /* Ecke des Fensters im Inhalt
                                                 * des Dienst-Fensters */
int  shown(struct wnd *w);      /* mit allen Eltern sichtbar */
void visible(struct wnd *w, struct rgn *g, int client);
void inval(struct wnd *w, const struct rc *r, int erase);       /* r im Inhalt, 0 = alles */
void inval_all(struct wnd *w);  /* samt Rand und Kindern */
void expose(struct wnd *w, struct rc r);        /* r ab der Ecke des Fensters */
void frame_calc(struct wnd *w);
void place(struct wnd *w, int x, int y, int cx, int cy);
long send(HWND h, unsigned m, unsigned wp, DWORD lp);
void raise_child(struct wnd *w);
void set_focus(struct wnd *w);
void top_open(struct wnd *w);
void top_shut(struct wnd *w);
void nc_paint(struct wnd *w);
int  nc_mouse(struct wnd *w, int x, int y, unsigned msg);       /* ab der Ecke */
void activate(struct wnd *w);

/* DC */
struct bmp { int w, h, n; uint32_t pal[256]; uint8_t px[]; };   /* pal: 00RRGGBB, n belegt */
HBITMAP bmp_new(int w, int h);
struct bmp *bmp_of(HBITMAP h);
uint8_t b_color(struct bmp *m, uint32_t c);     /* ihre Nummer, sonst die naechste */
struct dib { int w, h, bits, stride; unsigned used; const uint8_t *pal; };
int  dib_head(const uint8_t *p, struct dib *d);
uint32_t dib_at(const struct dib *d, const uint8_t *q, int x);  /* q: seine Zeile */
int  poly_row(const POINT *p, int n, int y, int *x, int max);
/* Zeichnen in ein Bild (bitmap.c); r, lim im Bild, was hinausragt, faellt weg */
void b_fill(struct bmp *m, const struct rc *r, uint32_t c);
void b_invert(struct bmp *m, const struct rc *r);
void b_text(struct bmp *m, const struct rc *at, const struct rc *lim, const char *s,
            uint32_t fg, uint32_t bg, unsigned font);
void b_mono(struct bmp *m, int x, int y, int w, int h, const struct rc *lim,
            const uint8_t *p, int stride, uint32_t fg);
void b_icon(struct bmp *m, int x, int y, const struct rc *lim, const struct symbol *s);
void b_pic(struct bmp *m, const struct rc *at, const struct rc *lim, const uint8_t *px,
           int stride, const uint32_t *pal);

/* Texte eines Programms der 6.x sind ANSI (GUI_ANSI in atgui.h), sonst CP437 */
extern const char gui_ansi __attribute__((weak));
extern const uint8_t ansi_oem[128], oem_ansi[128];
#define IS_ANSI     (&gui_ansi != 0)
/* Programme der 6.x lesen und schreiben INI-Dateien so, wie sie sind (fapi16/) */
extern const char gui_ini_raw __attribute__((weak));
extern BOOL gui_leaving;
extern void (*gui_idle)(void);  /* vor jedem Warten auf Ereignisse (video.c) */
#define INI_OEM     (IS_ANSI && &gui_ini_raw == 0)
static inline uint8_t GLYPH(char c)
{
    return (uint8_t)c > 127 && IS_ANSI ? ansi_oem[(uint8_t)c - 128] : (uint8_t)c;
}
static inline uint8_t CHAR_IN(char c)
{
    return (uint8_t)c > 127 && IS_ANSI ? oem_ansi[(uint8_t)c - 128] : (uint8_t)c;
}
char *own(const char *s);       /* Text dieser Bibliothek, wie ihn das Programm hat;
                                 * gilt bis zum vierten Aufruf danach */
char *plain(const char *s);     /* Text des Programms in CP437, ebenso */
struct prn;
struct dc {
    int used;
    struct wnd *w;
    struct prn *prn;            /* Drucker (print.c), sonst 0 */
    int ox, oy;
    struct rgn g;
    uint32_t fg, bg;            /* RRGGBB */
    int opaque, cx, cy;
    HGDIOBJ brush, pen, font, bm;
};
struct dc *DCP(HDC h);
void clip_to(uint8_t wid, const struct rc *r);  /* 0 = ueberall */
void clip_forget(uint8_t wid);
HDC  dc_new(struct wnd *w, int client, const struct rc *lim);
void dc_free(HDC h);
void d_fill(struct dc *d, int x, int y, int w, int h, uint32_t c);
void d_edge(struct dc *d, int x, int y, int w, int h, uint32_t c);
void d_box(struct dc *d, int x, int y, int w, int h, int sunk);
void d_text(struct dc *d, int x, int y, const char *s, int n, unsigned font,
            uint32_t fg, uint32_t bg);
void d_mono(struct dc *d, int x, int y, int w, int h, const uint8_t *b, int stride,
            uint32_t fg);
void d_amp(struct dc *d, int x, int y, const char *s, unsigned font, uint32_t fg);
void d_pic(struct dc *d, int x, int y, int w, int h, const uint8_t *px, int stride,
           const uint32_t *pal);
int  d_true(struct dc *d, int x, int y, int w, int h, const uint32_t *px);  /* 0 = Bild im Speicher */
void d_sb(struct dc *d, int x, int y, int len, int across, const struct sb *s);
int  amp_w(const char *s, unsigned font);
int  text_w(const char *s, int n, unsigned font);
unsigned font_df(HFONT f);      /* DF_*; 0 = Schrift der Dialoge */
int  font_h(unsigned df);
int  brush_rgb(HBRUSH b, uint32_t *c);  /* 0 = durchsichtig */
int  pen_rgb(HPEN b, uint32_t *c);
int  pen_w(HPEN b);
uint32_t sysrgb(int i);
#define SWAPC(c) (((c) & 0xFF) << 16 | ((c) & 0xFF00) | ((c) >> 16 & 0xFF))
#define UF      (look->bold ? DF_BOLD : DF_UI)

/* Schriften aus \DOS\FONTS (font.c). Nur da, wenn das Programm GuiFontList oder
 * GuiChooseFont ruft (oder build.sh tt_use verlangt). Nummer wie DF_*, ab FT: Platz << 2, 1 = unterstrichen, 2 =
 * durchgestrichen; sie gilt bis zum naechsten tt_use */
#define FT      16
#define DF_OEM  15              /* DF_FIXED, Text in CP437 (OEM_FIXED_FONT) */
struct ttspec { uint16_t face, ppem; uint8_t bold, ital, line, mul; }; /* mul: so oft vergroessert */
#define WEAK    __attribute__((weak))
int  tt_spec(const LOGFONT *lf, struct ttspec *s) WEAK;     /* 0 = Schrift des Dienstes */
const char *tt_face(const struct ttspec *s) WEAK;   /* Name der Familie */
unsigned tt_style(const struct ttspec *s) WEAK;     /* 1 fett, 2 kursiv, echt oder nachgebildet */
void tt_get(unsigned f, struct ttspec *s) WEAK;     /* zurueck von der Nummer */
extern int tt_ansi WEAK;        /* Zeichensatz: -1 wie das Programm, 0 CP437, 1 ANSI */
unsigned tt_use(const struct ttspec *s) WEAK;
int  tt_width(unsigned f, const char *s, int n) WEAK;
int  tt_height(unsigned f) WEAK;
int  tt_ascent(unsigned f) WEAK;
void tt_metrics(unsigned f, TEXTMETRIC *tm) WEAK;
void tt_text(struct dc *d, int x, int y, const char *s, int n, unsigned f, uint32_t fg,
             uint32_t bg) WEAK;

extern int gui_file_type;       /* GuiFileDialog: Art vorwaehlen (ab 1); das Ergebnis
                                 * ist die Nummer der gewaehlten */

/* Drucker (print.c), nur da, wenn das Programm GuiCreateDC ruft */
void prn_free(struct dc *d) WEAK;
int  prn_caps(struct dc *d, int i) WEAK;
unsigned prn_font(struct dc *d) WEAK;   /* statt der Schriften des Dienstes */
void prn_fill(struct dc *d, int x, int y, int w, int h, uint32_t c) WEAK;
void prn_text_out(struct dc *d, int x, int y, const char *s, int n, unsigned f, uint32_t fg,
                  uint32_t bg) WEAK;
void prn_mono(struct dc *d, int x, int y, int w, int h, const uint8_t *b, int stride,
              uint32_t fg) WEAK;
void prn_pic(struct dc *d, int x, int y, int w, int h, const uint8_t *px, int stride,
             const uint32_t *pal) WEAK;
void prn_size(struct dc *d, int w, int h) WEAK; /* Bilder danach so gross, 0 = 1:1 */
void prn_rgb(struct dc *d, int x, int y, int w, int h, const uint32_t *px) WEAK;

/* Bildlaufleiste bedienen: bis losgelassen. bar: SB_HORZ, SB_VERT, SB_CTL */
void sb_track(struct wnd *w, struct sb *s, int bar, int x, int y, int len, int across,
              int mx, int my);

/* Menues */
struct mitem { unsigned fl, id; HMENU sub; char *text; };
struct menu { int used, n, max; struct mitem *it; };
struct menu *M(HMENU h);
void menubar_paint(struct wnd *w, struct dc *d);
int  menubar_mouse(struct wnd *w, int x, int y);
int  menubar_key(struct wnd *w, int letter);    /* 0 = Alt allein */
unsigned menu_popup(struct wnd *w, HMENU m, int x, int y, int key);
int  amp_letter(const char *s);
int  upc(int c);

extern HWND drop_open;          /* offene Aufklappliste */
uint32_t ctl_ground(struct wnd *w, HDC h, unsigned type);
void ctl_say(struct wnd *w, int code);
void list_init(void);
void mdi_init(void);
void dlg_defs(struct wnd *w, struct wnd *focus);        /* wer den Rand hat */
long dlg_proc(HWND h, WORD m, WORD wp, DWORD lp);
int  dlg_unit(void);            /* Breite von vier waagerechten Einheiten */
HWND dlg_shell(const char *title, int w, int h, HWND owner, GUIPROC proc);  /* leerer Dialog */
int  dlg_modal(HWND d, HWND owner, DWORD param);        /* bis GuiEndDialog */
long med_proc(HWND h, WORD m, WORD wp, DWORD lp) WEAK;  /* edit.c: mehrere Zeilen */
void ctl_init(void);            /* eingebaute Klassen */
void menu_event(const struct de *e);
extern uint8_t pop_wid;         /* offenes Klappmenue */
struct wnd *by_wid(unsigned id);
struct de;
extern BOOL (*gui_journal)(struct wnd *w, const struct de *e);   /* 1 = erledigt */
uint8_t new_wid(void);
void wid_free(uint8_t id);
char *dup(const char *s);
int  s_len(const char *s);
int  s_icmp(const char *a, const char *b);
void s_cpy(char *d, const char *s, int max);

/* Hilfe: help.c mit Fenstern, helpreq.c ohne */
extern BOOL (*gui_hook)(HWND h, WORD m, WORD wp);

/* MDI */
int  mdi_child(const struct wnd *w);
void mdi_arrange_size(struct wnd *client);
struct wnd *mdi_max(struct wnd *frame); /* Kind als Vollbild oder 0 */
void mdi_activate(struct wnd *c, struct wnd *k);
void mdi_menu_fix(HMENU m);     /* Fensterliste, ehe m aufklappt */
void mdi_gone(struct wnd *w);   /* wird gleich aufgeloest */
void mdi_look(struct wnd *frame);       /* Titel des vorderen Kinds neu */
void mdi_retitle(struct wnd *frame);
#define ICONW 80
#define ICONH 66
int  mdi_sys(struct wnd *k, unsigned cmd);
#endif

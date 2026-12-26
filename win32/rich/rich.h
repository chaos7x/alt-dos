/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * RICHED32.DLL fuer Win32s auf AT-DOS 6.8 (docs/WIN32S.md "Stand RICHED32"):
 * das formatierte Textfeld "RICHEDIT" (Rich Edit 1.0). Eigener Code nach der
 * veroeffentlichten Beschreibung (richedit.h, RTF-Spezifikation).
 *
 * Text liegt am Stueck (8 Bit je Zeichen), Absatzende ist CR LF, aber auch
 * CR, LF und CR CR LF bleiben stehen, wie sie kamen (so Rich Edit 1.0). Zeichen- und
 * Absatzformate als Laeufe daneben. Position len gehoert dazu (Ende des
 * letzten Absatzes): sein Format gilt fuer das leere Ende. Ein Absatz hat das
 * Format, das an seinem Anfang steht.
 *
 *   richtext.c  Text, Laeufe, Formate, Rueckgaengig
 *   richline.c  Umbruch, Zeichnen, Lage <-> Zeichen, Drucken
 *   richrtf.c   RTF und Text lesen und schreiben, Zwischenablage
 *   richmain.c  Fenster: Nachrichten, Tasten, Maus, Meldungen
 */
#ifndef RICH_H
#define RICH_H
#define STRICT 1
#define _RICHEDIT_VER 0x0100
#include <stdarg.h>
#include <stddef.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winnls.h>
#include <winerror.h>
#include <richedit.h>
#include <commdlg.h>                    /* FR_MATCHCASE ... */

#define OL
#undef ZeroMemory                                   /* waere memset           */
#define ZeroMemory(p, n) rzero(p, n)
typedef unsigned char u8;
typedef unsigned short u16;

/* ---- Laeufe: Wert v gilt ab Zeichen cp bis zum naechsten ---- */
struct run  { int cp; int v; };
struct runs { int n, max; struct run *r; };

/* Zeichenformat (Masse in Twips) */
struct cf { DWORD eff; LONG h, off; COLORREF col; u8 cs, pitch; char face[LF_FACESIZE]; };
struct pf { WORD num, align; LONG start, right, offs; int ntab; LONG tab[MAX_TAB_STOPS]; };

/* Stueck Text mit Formaten (Rueckgaengig, Einfuegen) */
struct frag { char *t; int n; struct runs c, p; };

/* Schrift eines Zeichenformats auf einem Geraet */
struct fnt { HFONT h; short asc, desc, up, valid; short w[256]; };
struct dev { HDC dc; int dx, dy, nf; struct fnt **f; };

struct ln { int cp, next, y; short x, w, h, asc; };     /* next: Anfang der folgenden */

struct ed {
    HWND h, par;
    DWORD st;                                           /* ES_*           */
    char *t;
    int  len, max;                                      /* Zeichen, Platz */
    struct runs c, p;
    struct cf *cf; int ncf;
    struct pf *pf; int npf;
    int  defc, ins;                                     /* Vorgabe; Format fuers Tippen oder -1 */
    struct ln *l; int nl, ml;
    struct dev d;                                       /* Bildschirm     */
    struct dev pr;                                      /* EM_FORMATRANGE */
    int  a, b;                                          /* Auswahl: Anker, Schreibmarke */
    int  eol;                                           /* Marke am Ende der Zeile davor */
    int  yoff, xoff, wide, goalx;
    RECT rc;                                            /* Textflaeche    */
    int  nowrap, focus, ro, hide, modify, limit, crt, seln[2];
    COLORREF bk; int sysbk;
    DWORD mask, opt;
    struct frag un; int una, unb, unok, untyp;          /* letzte Aenderung */
    void *cb;                                           /* IRichEditOleCallback */
    struct { const void *vt; LONG ref; } ole;           /* IRichEditOle   */
    HFONT font;
};

/* richtext.c */
void *ra(UINT n);                       /* genullt */
void *rg(void *p, UINT n);
void rfree(void *p);
void rzero(void *p, UINT n);
void rcpy(void *d, const void *s, UINT n);          /* auch ueberlappend      */
int  req(const void *a, const void *b, UINT n);
int  rget(const struct runs *r, int cp);
int  ridx(const struct runs *r, int cp);
void rset(struct runs *r, int a, int b, int end, int v);
int  cfadd(struct ed *e, const struct cf *c);
int  pfadd(struct ed *e, const struct pf *p);
int  snap(struct ed *e, int cp);        /* nie mitten im Absatzende */
int  isbr(struct ed *e, int cp);        /* Laenge des Absatzendes bei cp, 0 = keins */
int  begins(struct ed *e, int cp);      /* faengt bei cp ein weiterer Absatz an? */
int  pstart(struct ed *e, int cp);
int  pend(struct ed *e, int cp);        /* Anfang des naechsten Absatzes oder len + 1 */
void frag_free(struct frag *f);
void frag_plain(struct ed *e, struct frag *f, const char *s, int n, int cf, int pf);
void replace(struct ed *e, int a, int b, struct frag *f, int undo);
void setchars(struct ed *e, int a, int b, const CHARFORMATA *c, int undo);
void setparas(struct ed *e, int a, int b, const PARAFORMAT *p, int undo);
void cfmix(struct cf *d, const CHARFORMATA *c);
void undo(struct ed *e);
void undo_drop(struct ed *e);
int  insfmt(struct ed *e, int cp);      /* Format fuer neuen Text bei cp */
/* richline.c */
void dev_free(struct dev *d);
struct fnt *fntof(struct ed *e, struct dev *d, int cf);
void layout(struct ed *e, int a, int oldn, int newn);
void layall(struct ed *e);
int  line_of(struct ed *e, int cp, int eol);
int  x_of(struct ed *e, int i, int cp);
int  cp_at(struct ed *e, int x, int y, int *eol);
int  cp_in(struct ed *e, int i, int x);
void draw(struct ed *e, HDC dc, const RECT *r);
LONG format_range(struct ed *e, int render, const FORMATRANGE *f);
int  height(struct ed *e);
/* richrtf.c */
LONG stream_in(struct ed *e, UINT how, EDITSTREAM *s);
LONG stream_out(struct ed *e, UINT how, EDITSTREAM *s);
LONG load_mem(struct ed *e, UINT how, const char *p, int n);   /* RTF oder Text aus dem Speicher */
void copy(struct ed *e);
int  can_paste(UINT f);
void paste(struct ed *e, UINT f);
/* richmain.c */
void changed(struct ed *e);             /* nach dem Umbruch: Meldungen, Schieber, Marke */
void setsel(struct ed *e, int a, int b, int eol);
#endif

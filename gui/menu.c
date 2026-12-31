/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * AT-DOS GUI - Menues (USER): Menueleiste im Rahmen, Aufklappmenues,
 * Laden aus Ressourcen (RT_MENU), Tastenkuerzel (RT_ACCELERATOR).
 *
 * Menues liegen in bis zu MSEGS Segmenten zu MPERSEG (mts), Handle = 8000h
 * + 4 * i (bis 6.6: 7000h, teilte den Bereich mit den DC-Handles). Die
 * Bedienung laeuft wie unter Windows im Task des Fensters: ein Klick in die
 * Leiste (bzw. Alt+Buchstabe, F10) wird zu WM_SYSCOMMAND SC_MOUSEMENU /
 * SC_KEYMENU, DefWindowProc ruft menu_track(); waehrend des Verfolgens
 * leitet die Hauptschleife Maus und Tasten als MT_MOUSE/MT_KEY an das
 * Fenster (menu_input_*). Ausgefuehrt wird mit WM_COMMAND an das Fenster.
 * Aufklappmenues mit Untermenues (bis NLV Ebenen, seit 15.12.2026).
 * Aussehen eigener Entwurf im CUA-Stil.
 */
#include "gui.h"

#define MPERSEG 32                      /* Menues je Segment              */
#define MSEGS   8                       /* bei Bedarf; 128 Menues fuellten Word,
                                           Excel, PowerPoint und Access       */
#define NMENU   (MPERSEG * MSEGS)       /* Excel 5 braucht ueber 32       */
#define NMI     32                      /* Eintraege im Platz des Menues  */
#define NMIMAX  250                     /* mit eigenem Segment (Fensterlisten,
                                           Schriften: Windows kennt keine enge
                                           Grenze, R_US2 Menue.viele)         */
#define MTXT    40                      /* laengerer Text: eigenes Segment,
                                           text[MTXT - 1] = 1, vorn der
                                           Selektor (wie w_settext)           */
#define MTSHOW  200                     /* so viel davon wird gezeichnet      */
/* Trenner zum Kuerzel: Tab oder \b (08h, Win16 "Rest rechtsbuendig" -
   Word 6 schreibt "Neu...\bStrg+N"); der Text bleibt fuer
   GetMenuString unveraendert */
#define ISSEP(c) ((c) == '\t' || (c) == 0x08)
/* bu/bc: eigene Haken (SetMenuItemBitmaps, aus/an). Bei MF_OWNERDRAW und
   MF_BITMAP ist text[0] 0 und dahinter liegt struct mdat */
struct mitem { WORD flags, id; char text[MTXT]; WORD bu, bc; };
struct mdat { DWORD data; short w, h; BYTE ok; };   /* ok: ausgemessen    */
#define MDAT(it) ((struct mdat FAR *)((it)->text + 2))
struct menu { BYTE used, n; short task; struct mitem FAR *it; WORD big; struct mitem its[NMI]; };
/* Text eines Eintrags */
static LPCSTR itx(struct mitem FAR *it)
{
    return it->text[MTXT - 1] ? (LPCSTR)MKFP(*(WORD FAR *)it->text, 0) : (LPCSTR)it->text;
}
static void itx_free(struct mitem FAR *it)
{
    WORD s = it->text[MTXT - 1] ? *(WORD FAR *)it->text : 0;
    it->text[0] = it->text[MTXT - 1] = 0;
    if (s)
        seg_del(s);
}
static struct menu FAR *mts[MSEGS];
#define MT(i)   (&mts[(i) / MPERSEG][(i) % MPERSEG])
#define HM(i)   ((HMENU)(0x8000u + ((i) << 2)))
#define MI(h)   ((((WORD)(h)) - 0x8000u) >> 2)

#define MF_GRAYED       0x0001
#define MF_DISABLED     0x0002
#define MF_BITMAP       0x0004
#define MF_CHECKED      0x0008
#define MF_POPUP        0x0010
#define MF_MENUBARBREAK 0x0020
#define MF_MENUBREAK    0x0040
#define MF_END          0x0080
#define MF_OWNERDRAW    0x0100
#define MF_BYPOSITION   0x0400
#define MF_SEPARATOR    0x0800
#define MF_HELP         0x4000

#define WM_COMMAND      0x0111
#define WM_INITMENU     0x0116
#define WM_INITMENUPOPUP 0x0117
#define WM_MENUSELECT   0x011F
#define WM_PAINT        0x000F
#define WM_ERASEBKGND   0x0014

/* freier Anteil der Menuetabelle in Prozent (about.c) */
WORD menu_freep(void)
{
    WORD i, n = 0;
    for (i = 0; i < NMENU; i++)
        if (mts[i / MPERSEG] && MT(i)->used)
            n++;
    return (NMENU - n) * 25 / (NMENU / 4);
}
static struct menu FAR *mptr(HMENU h)
{
    WORD i = MI(h);
    if (h < 0x8000u || (h & 3) || i >= NMENU || !mts[i / MPERSEG] || !MT(i)->used)
        return 0;
    return MT(i);
}
BOOL API IsMenu(HMENU h) { return mptr(h) != 0; }

static HMENU mnew(void)
{
    short i;
    for (i = 0; i < NMENU; i++) {
        if (!mts[i / MPERSEG]) {
            WORD s = seg_new(sizeof(struct menu) * MPERSEG);
            if (!s)
                break;
            mts[i / MPERSEG] = MKFP(s, 0);
            fmemset(mts[i / MPERSEG], 0, sizeof(struct menu) * MPERSEG);
        }
        if (!MT(i)->used) {
            fmemset(MT(i), 0, sizeof(struct menu));
            MT(i)->used = 1;
            MT(i)->it = MT(i)->its;
            MT(i)->task = own_task();
            return HM(i);
        }
    }
    glog("Menue: kein Platz mehr");
    return 0;
}

/* Texte und eigenes Segment eines Menues frei (used ist schon 0) */
static void mdrop(struct menu FAR *m)
{
    short i;
    for (i = 0; i < m->n; i++)
        itx_free(&m->it[i]);
    m->n = 0;
    m->it = m->its;
    if (m->big)
        seg_del(m->big);
    m->big = 0;
}

void menu_free(HMENU h)
{
    struct menu FAR *m = mptr(h);
    short i;
    if (!m)
        return;
    m->used = 0;
    for (i = 0; i < m->n; i++)
        if (m->it[i].flags & MF_POPUP)
            menu_free(m->it[i].id);
    mdrop(m);
}

static void iset(struct mitem FAR *it, WORD fl, WORD id, LPCSTR s)
{
    WORD old = it->text[MTXT - 1] ? *(WORD FAR *)it->text : 0, n, sel;
    it->flags = fl;
    it->id = id;
    it->text[0] = it->text[MTXT - 1] = 0;
    if (fl & (MF_BITMAP | MF_OWNERDRAW)) {
        MDAT(it)->data = (DWORD)s;
        MDAT(it)->ok = 0;
    }
    if (!(fl & (MF_SEPARATOR | MF_BITMAP | MF_OWNERDRAW)) && s && SELOF(s)) {
        n = fstrlen(s);
        if (n >= MTXT - 1 && n < 0x7FFF && (sel = seg_new(n + 1)) != 0) {
            fmemcpy(MKFP(sel, 0), s, n + 1);
            *(WORD FAR *)it->text = sel;
            it->text[MTXT - 1] = 1;
        } else {
            fstrncpy(it->text, s, MTXT - 1);
            it->text[MTXT - 1] = 0;
        }
    }
    if (old)                                    /* erst jetzt: s zeigt     */
        seg_del(old);                           /* vielleicht hinein       */
    if (!(fl & MF_POPUP) && !itx(it)[0] && !(fl & (MF_BITMAP | MF_OWNERDRAW)))
        it->flags |= MF_SEPARATOR;
}

static int lr_grow(void);
static int madd(HMENU h, WORD fl, WORD id, LPCSTR s, short pos)
{
    struct menu FAR *m = mptr(h);
    short i;
    if (!m || m->n >= NMIMAX)
        return 0;
    if (m->n >= NMI && !m->big) {
        if (!lr_grow() || !(m->big = seg_new(NMIMAX * sizeof(struct mitem))))
            return 0;
        fmemcpy(MKFP(m->big, 0), m->its, NMI * sizeof(struct mitem));
        m->it = MKFP(m->big, 0);
    }
    if (pos < 0 || pos > m->n)
        pos = m->n;
    for (i = m->n; i > pos; i--)
        m->it[i] = m->it[i - 1];
    m->n++;
    m->it[pos].text[MTXT - 1] = 0;              /* gehoert jetzt pos + 1   */
    iset(&m->it[pos], fl & ~(MF_BYPOSITION | MF_END), id, s);
    m->it[pos].bu = m->it[pos].bc = 0;
    return 1;
}

/* Vorlage RT_MENU: Kopf (Version, Laenge), dann je Eintrag Wort Flags,
   ohne MF_POPUP ein Wort Kennung, Text; MF_END schliesst die Ebene */
static BYTE FAR *mparse(HMENU h, BYTE FAR *p)
{
    for (;;) {
        WORD fl = *(WORD FAR *)p, id = 0;
        LPCSTR s;
        p += 2;
        if (!(fl & MF_POPUP)) {
            id = *(WORD FAR *)p;
            p += 2;
        }
        s = (LPCSTR)p;
        while (*p)
            p++;
        p++;
        if (fl & MF_POPUP) {
            HMENU sub = mnew();       /* ohne Platz: Ebene ueberlesen  */
            p = mparse(sub, p);
            if (sub)
                madd(h, fl, sub, s, -1);
        } else
            madd(h, fl, id, s, -1);
        if (fl & MF_END)
            return p;
    }
}

HMENU API LoadMenuIndirect(LPVOID tpl)
{
    HMENU h = mnew();
    BYTE FAR *p = tpl;
    if (!h)
        return 0;
    p += 4 + *(WORD FAR *)(p + 2);
    mparse(h, p);
    return h;
}

HMENU API LoadMenu(WORD hinst, LPCSTR name)
{
    int m = mod_of_inst(hinst);
    DWORD r;
    WORD sel;
    HMENU h;
    if (IS_HMOD(hinst))
        m = hinst - HM1;
    r = w16_res_find(m, MKFP(0, 4), name);
    if (!r || !(sel = w16_res_load(m, r)))
        return 0;
    h = LoadMenuIndirect(MKFP(sel, 0));
    seg_del(sel);
    return h;
}

HMENU API CreateMenu(void) { return mnew(); }
HMENU API CreatePopupMenu(void) { return mnew(); }
BOOL API DestroyMenu(HMENU h)
{
    if (!mptr(h))
        return 0;
    menu_free(h);
    return 1;
}
BOOL API AppendMenu(HMENU h, WORD fl, WORD id, LPCSTR s) { return madd(h, fl, id, s, -1); }

/* Eintrag nach Kennung (auch in Untermenues) oder Stelle */
static struct mitem FAR *mfind(HMENU h, WORD id, WORD fl, HMENU FAR *owner)
{
    struct menu FAR *m = mptr(h);
    short i;
    if (!m)
        return 0;
    if (fl & MF_BYPOSITION) {
        if (owner) *owner = h;
        return id < m->n ? &m->it[id] : 0;
    }
    for (i = 0; i < m->n; i++) {
        if (!(m->it[i].flags & MF_POPUP) && m->it[i].id == id) {
            if (owner) *owner = h;
            return &m->it[i];
        }
        if (m->it[i].flags & MF_POPUP) {
            struct mitem FAR *r = mfind(m->it[i].id, id, fl, owner);
            if (r)
                return r;
        }
    }
    return 0;
}

BOOL API InsertMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s)
{
    struct menu FAR *m = mptr(h);
    short k = -1, i;
    if (!m)
        return 0;
    if (fl & MF_BYPOSITION)
        k = pos == 0xFFFF ? -1 : pos;
    else
        for (i = 0; i < m->n; i++)
            if (m->it[i].id == pos)
                k = i;
    if (!(fl & MF_BYPOSITION) && k < 0) {       /* in ein Untermenue     */
        HMENU o;
        struct mitem FAR *it = mfind(h, pos, fl, &o);
        if (it) {
            k = (short)(it - mptr(o)->it);
            h = o;
        }
    }
    return madd(h, fl, id, s, k);
}
BOOL API ModifyMenu(HMENU h, WORD pos, WORD fl, WORD id, LPCSTR s)
{
    struct mitem FAR *it = mfind(h, pos, fl, 0);
    if (!it)
        return 0;
    if ((it->flags & MF_POPUP) && !((fl & MF_POPUP) && id == it->id))
        menu_free(it->id);                      /* wie Windows (R_US2)     */
    iset(it, fl & ~(MF_BYPOSITION | MF_END), id, s);
    return 1;
}
static BOOL mremove(HMENU h, WORD pos, WORD fl, int destroy)
{
    HMENU o = 0;
    struct mitem FAR *it = mfind(h, pos, fl, &o);
    struct menu FAR *m = mptr(o);
    short i;
    if (!it || !m)
        return 0;
    if (destroy && (it->flags & MF_POPUP))
        menu_free(it->id);
    itx_free(it);
    for (i = (short)(it - m->it); i + 1 < m->n; i++)
        m->it[i] = m->it[i + 1];
    m->n--;
    return 1;
}
BOOL API DeleteMenu(HMENU h, WORD pos, WORD fl) { return mremove(h, pos, fl, 1); }
BOOL API RemoveMenu(HMENU h, WORD pos, WORD fl) { return mremove(h, pos, fl, 0); }

BOOL API CheckMenuItem(HMENU h, WORD id, WORD fl)
{
    struct mitem FAR *it = mfind(h, id, fl, 0);
    WORD o;
    if (!it)
        return (BOOL)-1;
    o = it->flags & MF_CHECKED;
    if (fl & MF_CHECKED) it->flags |= MF_CHECKED; else it->flags &= ~MF_CHECKED;
    return o;
}
BOOL API EnableMenuItem(HMENU h, WORD id, WORD fl)
{
    struct mitem FAR *it = mfind(h, id, fl, 0);
    WORD o;
    if (!it)
        return (BOOL)-1;
    o = it->flags & (MF_GRAYED | MF_DISABLED);
    it->flags = (it->flags & ~(MF_GRAYED | MF_DISABLED)) | (fl & (MF_GRAYED | MF_DISABLED));
    return o;
}
WORD API GetMenuState(HMENU h, WORD id, WORD fl)
{
    struct mitem FAR *it = mfind(h, id, fl, 0);
    if (!it)
        return 0xFFFF;
    if (it->flags & MF_POPUP) {
        struct menu FAR *s = mptr(it->id);
        return (it->flags & 0xFF) | ((s ? s->n : 0) << 8);
    }
    if (it->flags & 0x0800)                     /* wie Windows: Trenner  */
        return it->flags | 0x0002;              /* gelten als MF_DISABLED */
    return it->flags;
}
short API GetMenuItemCount(HMENU h) { struct menu FAR *m = mptr(h); return m ? m->n : -1; }
WORD API GetMenuItemID(HMENU h, short pos)
{
    struct menu FAR *m = mptr(h);
    if (!m || pos < 0 || pos >= m->n)
        return 0xFFFF;
    return (m->it[pos].flags & MF_POPUP) ? 0xFFFF : m->it[pos].id;
}
HMENU API GetSubMenu(HMENU h, short pos)
{
    struct menu FAR *m = mptr(h);
    if (!m || pos < 0 || pos >= m->n || !(m->it[pos].flags & MF_POPUP))
        return 0;
    return m->it[pos].id;
}
short API GetMenuString(HMENU h, WORD id, LPSTR s, short n, WORD fl)
{
    struct mitem FAR *it = mfind(h, id, fl, 0);
    if (!it || n <= 0)
        return 0;
    fstrncpy(s, itx(it), n);
    return fstrlen(s);
}
/* Eintrag der Leiste hervorheben (Tastenkuerzel): bleibt, bis das
   Programm es zuruecknimmt; liefert wie Windows 3.1 immer 1 (R_GAP) */
BOOL API HiliteMenuItem(HWND w, HMENU h, WORD id, WORD fl)
{
    struct mitem FAR *it = mfind(h, id, fl, 0);
    struct wnd FAR *p = wptr(w);
    if (it) {
        it->flags = it->flags & ~0x0080 | fl & 0x0080;  /* MF_HILITE     */
        if (p && p->menu == h)
            p->need_ncpaint = 1, p->ncsub = 0, pend_any = 1;
    }
    return 1;
}
#define CHKW    14                      /* Platz fuer den Haken           */
DWORD API GetMenuCheckMarkDimensions(void) { return MAKELONG(CHKW, CHKW); }
BOOL API SetMenuItemBitmaps(HMENU m, WORD pos, WORD fl, WORD bu, WORD bc)
{
    struct mitem FAR *it = mfind(m, pos, fl, 0);
    if (!it)
        return 0;
    it->bu = bu;
    it->bc = bc;
    return 1;
}

/* ---- Bitmaps und selbst gezeichnete Eintraege ------------------------ */
short API GetObject(HGDIOBJ o, short n, void FAR *buf);
HDC   API CreateCompatibleDC(HDC h);
BOOL  API DeleteDC(HDC h);
HGDIOBJ API SelectObject(HDC h, HGDIOBJ o);
BOOL  API BitBlt(HDC hd, short x, short y, short w, short h, HDC hs, short sx, short sy, DWORD rop);
DWORD API SetTextColor(HDC h, DWORD c);
DWORD API SetBkColor(HDC h, DWORD c);
static int bm_size(HBITMAP b, short FAR *w, short FAR *h)
{
    static short __far bm[7];           /* BITMAP: Art, Breite, Hoehe ... */
    if (!b || GetObject(b, sizeof(bm), (void FAR *)bm) < 6)
        return 0;
    *w = bm[1];
    *h = bm[2];
    return 1;
}
/* x, y im Arbeitsbereich; sel: auf dem blauen Balken */
static void bm_draw(HDC dc, HBITMAP b, short x, short y, short w, short h, int inv, int sel)
{
    HDC md = CreateCompatibleDC(dc);
    HGDIOBJ o;
    if (!md)
        return;
    SetTextColor(dc, GetSysColor_c(sel ? 14 : 7));      /* HIGHLIGHT-, MENUTEXT */
    SetBkColor(dc, GetSysColor_c(sel ? 13 : 4));        /* HIGHLIGHT, MENU      */
    o = SelectObject(md, b);
    BitBlt(dc, x, y, w, h, md, 0, 0, inv ? 0x00330008UL : 0x00CC0020UL);
    SelectObject(md, o);
    DeleteDC(md);
    SetTextColor(dc, 0);
    SetBkColor(dc, 0xFFFFFFUL);
}
/* Breite und Hoehe eines solchen Eintrags; WM_MEASUREITEM nur einmal je
   Eintrag wie Windows 3.1 (R_GAP measure.zweitesmal) */
#define ODT_MENU 1
static void md_size(HWND own, struct mitem FAR *it)
{
    struct mdat FAR *d = MDAT(it);
    struct { WORD type, ctl, id, w, h; DWORD data; } ms;
    WORD id = it->id;
    if (d->ok)
        return;
    d->ok = 1;
    d->w = d->h = 16;
    if (it->flags & MF_OWNERDRAW) {
        if (!wptr(own) || px_is(wptr(own)->task))
            return;
        ms.type = ODT_MENU;
        ms.ctl = 0;
        ms.id = id;
        ms.w = 0;
        ms.h = 16;
        ms.data = d->data;
        send_msg(own, 0x002C, 0, (DWORD)(void FAR *)&ms);
        d->w = ms.w + CHKW;
        d->h = ms.h;
    } else if (bm_size(LOWORD(d->data), &d->w, &d->h))
        d->w += 2 * CHKW + 1;
}

/* ---- Titelknoepfe (auch user.c) ------------------------------------ */
/* Strich im Systemfeld ab x, y: Hauptfenster lang (13), Kindfenster und
   maximiertes MDI-Kind kurz (7), wie Windows 3.1 */
void ui_sysbar(HDC dc, short x, short y, int kid)
{
    short l = x + (kid ? 6 : 2), r = x + (kid ? 13 : 15);
    dc_rawfill(dc, l + 1, y + 8, r + 1, y + 11, sysc(16));
    dc_rawfill(dc, l, y + 7, r, y + 10, 0);
    dc_rawfill(dc, l + 1, y + 8, r - 1, y + 9, 15);
}
/* Doppelpfeil des Knopfes Wiederherstellen */
void ui_updown(HDC dc, short x, short y)
{
    short k;
    for (k = 0; k < 4; k++) {
        dc_rawfill(dc, x + 9 - k, y + 4 + k, x + 10 + k, y + 5 + k, 0);
        dc_rawfill(dc, x + 6 + k, y + 10 + k, x + 13 - k, y + 11 + k, 0);
    }
}

/* ---- Zeichnen ------------------------------------------------------ */
static WORD tlen(LPCSTR s, int left)             /* Zeichen ohne '&'      */
{
    WORD n = 0;
    for (; *s && !(left && ISSEP(*s)); s++)
        if (*s == 8)                            /* \b: rechtsbuendig    */
            ;
        else if (*s != '&' || s[1] == '&')
            n++;
        else if (s[1] == '&')
            s++;
    return n;
}

/* Text mit '&' zeichnen: Buchstabe dahinter unterstrichen */
static void mtext(HDC dc, short x, short y, LPCSTR s, BYTE fg, int left)
{
    static char __far b[MTSHOW];
    WORD n = 0;
    short ul = -1;
    for (; *s && !(left && ISSEP(*s)) && n < MTSHOW; s++) {
        if (*s == 8)
            continue;
        if (*s == '&' && s[1] && s[1] != '&') {
            ul = n;
            continue;
        }
        if (*s == '&')
            s++;
        b[n++] = *s;
    }
    dc_rawtext(dc, x, y, b, n, fg);
    if (ul >= 0)
        dc_rawfill(dc, x + ul * FONT_W, y + FONT_H - 2, x + ul * FONT_W + FONT_W, y + FONT_H - 1, fg);
}

/* Grossbuchstabe (ANSI, auch Umlaute) fuer Buchstaben hinter '&' */
#define UPL(c) (BYTE)(((c) >= 'a' && (c) <= 'z') || ((c) >= 0xE0 && (c) != 0xF7 && (c) != 0xFF) ? (c) - 32 : (c))
static BYTE mnem(LPCSTR s)                        /* Buchstabe nach '&'    */
{
    for (; *s; s++)
        if (*s == '&' && s[1] && s[1] != '&') {
            BYTE c = s[1];
            return UPL(c);
        } else if (*s == '&')
            s++;
    return 0;
}

/* Eintrag zum Buchstaben u (gross, OEM oder ANSI): erst die Buchstaben
   hinter '&', dann bei Eintraegen ohne '&' der erste sichtbare (Windows
   3.1, R_MSG "USER.MenuBuchstabe"; "&&Komma" hoert auf '&') */
static short mletter(struct menu FAR *m, BYTE u)
{
    short k, p;
    for (p = 0; p < 2; p++)
        for (k = 0; k < m->n; k++) {
            LPCSTR t = itx(&m->it[k]);
            BYTE c;
            if (m->it[k].flags & (MF_BITMAP | MF_OWNERDRAW | MF_SEPARATOR))
                continue;
            c = mnem(t);
            if (p) {
                if (c)
                    continue;
                while (*t && (BYTE)*t <= ' ')
                    t++;
                c = UPL((BYTE)*t);
            }
            if (c && (c == u || ansi2oem(c) == u))
                return k;
        }
    return -1;
}

/* Lage der Leiste und eines Eintrags (Bildschirm) */
void menu_bar_rect(struct wnd FAR *w, RECT FAR *r)
{
    short b = wnd_border(w);
    r->left = w->wr.left + b;
    r->right = w->wr.right - b;
    r->top = w->wr.top + b + ((w->style & 0x00C00000UL) == 0x00C00000UL ? CAPH : 0);
    r->bottom = r->top + MENUH;
}
/* Ab dem ersten Eintrag mit MF_HELP oder "\b" vorn (RC macht aus "\a"
   in Menueleisten 08h) steht der Rest rechtsbuendig (Windows 3.1, R_USER
   MenuRechts; SDK-Beispiel DRAGDROP), wenn Platz ist */
/* Breite eines Eintrags der Leiste; Bitmap-Eintraege (Systemfeld und
   Wiederherstellen eines maximierten MDI-Kindes, mdi.c) eine Knopfbreite */
static short bar_wd(struct mitem FAR *it)
{
    if (it->flags & (MF_BITMAP | MF_OWNERDRAW)) {
        if (LOWORD(MDAT(it)->data) < 16)        /* mdi.c: eigene Knoepfe */
            return CAPH;
        if (it->flags & MF_BITMAP)
            md_size(0, it);
        if (!MDAT(it)->ok || ((it->flags & MF_BITMAP) && MDAT(it)->w <= 2 * CHKW))
            return CAPH;
        /* Bitmap: ohne Rand, ein Punkt Abstand (gemessen, Windows 3.11) */
        return MDAT(it)->w - (it->flags & MF_BITMAP ? 2 * CHKW : CHKW);
    }
    return tlen(itx(it), 0) * FONT_W + 16;
}
static short bar_item(struct wnd FAR *w, short i, short FAR *x0)
{
    struct menu FAR *m = mptr(w->menu);
    RECT r;
    short k, x, k0 = -1, tail = 0;
    menu_bar_rect(w, &r);
    x = r.left + ((m && m->n && (m->it[0].flags & MF_BITMAP)) ? 0 : 4);
    for (k = 0; m && k < m->n; k++) {
        if (k0 < 0 && ((m->it[k].flags & MF_HELP) ||
                       itx(&m->it[k])[0] == 8))
            k0 = k;
        if (k0 >= 0)
            tail += bar_wd(&m->it[k]);
    }
    for (k = 0; m && k < m->n; k++) {
        short wd = bar_wd(&m->it[k]);
        if (k == k0) {                  /* Knopf: ganz an den Rand      */
            short e = r.right - 4 - tail, lk = 0;
            if (m->it[m->n - 1].flags & MF_BITMAP) {
                e += LOWORD(MDAT(&m->it[m->n - 1])->data) < 16 ? 4 : 5;
                lk = 12;                /* eng: ueber den Abstand davor */
            }
            if (e + lk > x)
                x = e;
        }
        if (k == i) {
            *x0 = x;
            return x + wd;
        }
        x += wd;
    }
    *x0 = x;
    return x;
}
short menu_bar_hit(struct wnd FAR *w, short x, short y)
{
    struct menu FAR *m = mptr(w->menu);
    RECT r;
    short k, x0, x1;
    menu_bar_rect(w, &r);
    if (!m || y < r.top || y >= r.bottom || x < r.left || x >= r.right)
        return -1;
    for (k = m->n - 1; k >= 0; k--) {           /* Knopf rechts zuerst   */
        x1 = bar_item(w, k, &x0);
        if (x >= x0 && x < x1)
            return k;
    }
    return -2;                                  /* Leiste, kein Eintrag  */
}

static HWND mt_h;                               /* Fenster beim Verfolgen */
static short mt_cur = -1;                       /* hervorgehoben          */
static BYTE  mt_on;
static WORD  mt_gen;                    /* zaehlt mit jedem Verfolger      */

void menu_bar_paint(HDC dc, struct wnd FAR *w)
{
    struct menu FAR *m = mptr(w->menu);
    RECT r;
    short k, x0, x1;
    menu_bar_rect(w, &r);
    dc_rawfill(dc, r.left, r.top, r.right, r.bottom - 1, sysc(4));
    dc_rawfill(dc, r.left, r.bottom - 1, r.right, r.bottom, sysc(6));
    if (!m)
        return;
    for (k = 0; k < m->n; k++) {
        int hi = mt_on && HW(w - ww) == mt_h ? k == mt_cur :
                 (m->it[k].flags & 0x0080) != 0;        /* HiliteMenuItem */
        BYTE fg = (m->it[k].flags & MF_GRAYED) ? sysc(17) : sysc(7);
        x1 = bar_item(w, k, &x0);
        if (x0 >= r.right || ((m->it[k].flags & MF_BITMAP) && x1 > r.right + 1))
            break;                      /* Bild nie ueber den Rahmen    */
        if ((m->it[k].flags & (MF_BITMAP | MF_OWNERDRAW)) &&
            LOWORD(MDAT(&m->it[k])->data) >= 16) {
            struct mdat FAR *d = MDAT(&m->it[k]);       /* Bild vom Programm */
            if ((m->it[k].flags & MF_BITMAP) && d->ok)
                bm_draw(dc, LOWORD(d->data), x0 - w->wr.left, r.top - w->wr.top,
                        d->w - 2 * CHKW - 1, d->h < MENUH - 1 ? d->h : MENUH - 1, hi, 0);
            continue;
        }
        if (m->it[k].flags & MF_BITMAP) {       /* maximiertes MDI-Kind  */
            if (m->it[k].flags & MF_POPUP) {    /* Systemfeld, kurzer Strich */
                dc_rawfill(dc, x0, r.top, x1 - 1, r.bottom - 1, hi ? 8 : 7);
                ui_sysbar(dc, x0, r.top, 1);
                dc_rawfill(dc, x1 - 1, r.top, x1, r.bottom - 1, 0);
            } else if (m->it[k].id == 0xF120) { /* Wiederherstellen      */
                dc_rawfill(dc, x0, r.top, x0 + 1, r.bottom - 1, 0);
                ui_bevel(dc, x0 + 1, r.top, x1, r.bottom - 1, hi);
                ui_updown(dc, x0 + 1, r.top);
            }
            continue;
        }
        if (hi) {
            dc_rawfill(dc, x0, r.top + 1, x1, r.bottom - 2, sysc(13));
            fg = sysc(14);
        }
        mtext(dc, x0 + 8, r.top + 2, itx(&m->it[k]), fg, 0);
    }
}

/* ---- Aufklappmenue (Fensterklasse #32768, intern) -------------------- */
/* Ebenen: 0 = Aufklappmenue der Leiste bzw. TrackPopupMenu, darueber
   Untermenues (MF_POPUP in einem Aufklappmenue, Excel 5 Einfuegen >
   Makro, Format > Zeile). Bedienung wie Windows 3.1: rechts/Enter/
   Buchstabe oeffnet, links/Esc schliesst eine Ebene, die Maus oeffnet
   beim Darueberfahren. */
#define ITEMH   (FONT_H + 2)
#define SEPH    8
#define NLV     4
static HWND pw_[NLV];
static HMENU pm_[NLV];
static short ps_[NLV];
static short nlv;                               /* offene Ebenen          */
#define pop     pw_[0]
#define TOP     (nlv - 1)

/* Lage der Eintraege je Ebene (Arbeitsbereich des Menuefensters): Spalten
   mit MF_MENUBREAK/MF_MENUBARBREAK und, wenn das Menue sonst hoeher als
   der Bildschirm waere, von selbst */
static RECT __far lr_[NLV * NMI];
static WORD __far lr_sel;               /* mit Menues ueber NMI Eintraege  */
static short __far lrn[NLV];
static RECT FAR *lr(short l)            /* Rechtecke der Ebene l           */
{
    return lr_sel ? (RECT FAR *)MKFP(lr_sel, l * (NMIMAX * sizeof(RECT)))
                  : (RECT FAR *)&lr_[l * NMI];
}
static int lr_grow(void)
{
    short l;
    if (!lr_sel) {
        lr_sel = seg_new(NLV * NMIMAX * sizeof(RECT));
        for (l = 0; l < NLV; l++)       /* offene Menues neu auslegen      */
            lrn[l] = -1;
    }
    return lr_sel != 0;
}

static short item_h(struct mitem FAR *it)
{
    if (it->flags & MF_SEPARATOR)
        return SEPH;
    return it->flags & (MF_BITMAP | MF_OWNERDRAW) ? MDAT(it)->h : ITEMH;
}
#define COLTOP 2
/* Menue h (Besitzer own) auslegen: cx/cy Fenstergroesse, q Rechtecke (0 =
   nur messen) */
static void pop_lay(HWND own, HMENU h, short FAR *cx, short FAR *cy, RECT FAR *q)
{
    struct menu FAR *m = mptr(h);
    short k, i, c0 = 0, lw = 0, rw = 0, y = COLTOP, sub = 0, dw = 0, x = 1, w, my = COLTOP;
    for (k = 0; (m = mptr(h)) != 0 && k <= m->n; k++) {
        struct mitem FAR *it = &m->it[k];
        LPCSTR s, t;
        short a, b = 0, ih = 0;
        if (k < m->n) {
            if (it->flags & (MF_BITMAP | MF_OWNERDRAW)) {
                md_size(own, it);
                if (mptr(h) != m || k >= m->n)
                    break;
                it = &m->it[k];
            }
            ih = item_h(it);
        }
        /* Spalte zu Ende: Breite steht fest */
        if (k == m->n || k > c0 && ((it->flags & (MF_MENUBREAK | MF_MENUBARBREAK)) ||
                                    y + ih + 6 > SCR_H)) {
            w = (lw + rw) * FONT_W + (rw ? 32 : 8) + 20 + (sub && !rw ? 16 : 0);
            if (!lw && !rw && dw)
                w = dw;
            else if (dw > w)
                w = dw;
            for (i = c0; q && i < k; i++) {
                q[i].left = x;
                q[i].right = x + w;
            }
            x += w + 1;
            if (y > my)
                my = y;
            if (k == m->n)
                break;
            c0 = k;
            lw = rw = sub = dw = 0;
            y = COLTOP;
        }
        if (it->flags & (MF_BITMAP | MF_OWNERDRAW)) {
            if (MDAT(it)->w > dw)
                dw = MDAT(it)->w;
        } else {
            s = t = itx(it);
            a = tlen(s, 1);
            while (*t && !ISSEP(*t))
                t++;
            while (ISSEP(*t) && ISSEP(t[1]))
                t++;
            if (ISSEP(*t))
                b = fstrlen(t + 1);
            if (a > lw) lw = a;
            if (b > rw) rw = b;
        }
        if (it->flags & MF_POPUP)
            sub = 1;
        if (q) {
            q[k].top = y;
            q[k].bottom = y + ih;
        }
        y += ih;
    }
    *cx = x + 2;
    *cy = my + 6;
}

static short lv_of(HWND h)
{
    short l;
    for (l = 0; l < nlv; l++)
        if (pw_[l] == h)
            return l;
    return -1;
}

/* Rechteck von Eintrag k (0 = keins); neu ausgelegt, wenn das Programm
   Punkte des offenen Menues hinzufuegt oder loescht */
static RECT FAR *pop_rc(short l, short k)
{
    struct menu FAR *m = mptr(pm_[l]);
    short cx, cy;
    if (!m || k < 0 || k >= m->n)
        return 0;
    if (lrn[l] != m->n) {
        lrn[l] = m->n;
        pop_lay(mt_h, pm_[l], &cx, &cy, lr(l));
    }
    return lr(l) + k;
}

static short pop_top(short l, short k)          /* Oberkante Eintrag k   */
{
    RECT FAR *r = pop_rc(l, k);
    struct wnd FAR *w = wptr(pw_[l]);
    return r && w ? w->cr.top + r->top : 0;
}

static short pop_at(short l, short x, short y)  /* Eintrag an der Stelle */
{
    struct menu FAR *m = mptr(pm_[l]);
    struct wnd FAR *w = wptr(pw_[l]);
    short k;
    if (!m || !w)
        return -1;
    x -= w->cr.left;
    y -= w->cr.top;
    if (x < 0)                                  /* linker Rahmen: nichts, */
        return -1;                              /* wie Windows 3.1        */
    for (k = 0; k < m->n; k++) {
        RECT FAR *r = pop_rc(l, k);
        /* rechts bis an den Rand wie Windows */
        if (r && y >= r->top && y < r->bottom && (x >= r->left || r->left == 1) &&
            (x < r->right || r->right + 1 >= w->cr.right - w->cr.left))
            return (m->it[k].flags & MF_SEPARATOR) ? -1 : k;
    }
    return -1;
}

/* selbst gezeichneter Eintrag: WM_DRAWITEM an das Fenster (DC mit
   Ursprung im Menuefenster wie Windows). Es kommt immer ODA_DRAWENTIRE,
   die Markierung steht in itemState */
static void od_draw(HDC dc, short l, short k)
{
    struct {
        WORD type, ctl, id, act, st, item;
        HDC hdc;
        RECT rc;
        DWORD data;
    } ds;
    struct menu FAR *m = mptr(pm_[l]);
    struct mitem FAR *it = &m->it[k];
    if (!wptr(mt_h) || px_is(wptr(mt_h)->task))
        return;
    ds.type = ODT_MENU;
    ds.ctl = 0;
    ds.id = it->id;
    ds.act = 1;
    ds.st = (k == ps_[l] ? 1 : 0) | (it->flags & MF_GRAYED ? 2 : 0) |
            (it->flags & MF_DISABLED ? 4 : 0) | (it->flags & MF_CHECKED ? 8 : 0);
    ds.item = pm_[l];
    ds.hdc = dc;
    ds.rc = lr(l)[k];
    ds.data = MDAT(it)->data;
    send_msg(mt_h, 0x002B, 0, (DWORD)(void FAR *)&ds);
}

LONG WPROC menu_pop_proc(HWND h, WORD msg, WORD wp, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    short l = lv_of(h);
    struct menu FAR *m = l >= 0 ? mptr(pm_[l]) : 0;
    if (!w)
        return 0;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT) {
        struct { HDC hdc; BOOL e; RECT rc; BOOL r, i; BYTE x[16]; } ps;
        HDC dc = BeginPaint(h, (void FAR *)&ps);
        short k, y, x, xr, rw = 0, ih, c0 = -1;
        dc_rawfill(dc, w->cr.left, w->cr.top, w->cr.right, w->cr.bottom, sysc(4));
        for (k = 0; (m = mptr(pm_[l])) != 0 && k < m->n; k++) {
            struct mitem FAR *it = &m->it[k];
            RECT FAR *r = pop_rc(l, k);
            LPCSTR t = itx(it);
            BYTE fg;
            int sel = k == ps_[l];
            if (!r)
                break;
            x = w->cr.left + r->left - 1;
            xr = w->cr.left + r->right + 1;
            y = w->cr.top + r->top;
            ih = r->bottom - r->top;
            if (c0 != r->left) {                /* neue Spalte: Breite der */
                short j;                        /* Tab-Spalte, Trennlinie */
                c0 = r->left;
                rw = 0;
                for (j = k; j < m->n && lr(l)[j].left == c0; j++) {
                    LPCSTR u = itx(&m->it[j]);
                    while (*u && *u != '\t')
                        u++;
                    if (*u && (short)fstrlen(u + 1) > rw)
                        rw = fstrlen(u + 1);
                }
                if (k && (it->flags & MF_MENUBARBREAK))
                    dc_rawfill(dc, x, w->cr.top, x + 1, w->cr.bottom, sysc(6));
            }
            if (it->flags & MF_SEPARATOR) {
                dc_rawfill(dc, x + 2, y + SEPH / 2 - 1, xr - 2, y + SEPH / 2, sysc(6));
                continue;
            }
            fg = (it->flags & MF_GRAYED) ? (sel ? 7 : sysc(17)) : sysc(sel ? 14 : 7);
            if (it->flags & MF_OWNERDRAW) {
                od_draw(dc, l, k);
                if (!(m = mptr(pm_[l])) || !(it->flags & MF_POPUP))
                    continue;
                fg = sysc(sel ? 14 : 7);              /* Pfeil dazu            */
            } else {
                WORD b;
                short bw, bh;
                if (sel)
                    dc_rawfill(dc, x + 1, y, xr - 1, y + ih, sysc(13));
                if (it->flags & MF_BITMAP) {
                    if (sel)
                        dc_rawfill(dc, x + 1, y, xr - 1, y + ih, 0);
                    bm_draw(dc, LOWORD(MDAT(it)->data), r->left + CHKW + 1, r->top,
                            MDAT(it)->w - 2 * CHKW - 1, MDAT(it)->h, sel, 0);
                }
                b = (it->flags & MF_CHECKED) ? it->bc : it->bu;
                if (b && bm_size(b, &bw, &bh))
                    bm_draw(dc, b, r->left + 2, r->top + (ih > bh ? (ih - bh) / 2 : 0),
                            bw, bh, 0, sel);
                else if (it->flags & MF_CHECKED) {      /* Haken         */
                    short cx = x + 5, cy = y + ih / 2, i;
                    for (i = 0; i < 3; i++)
                        dc_rawfill(dc, cx + i, cy + i, cx + i + 2, cy + i + 2, fg);
                    for (i = 0; i < 6; i++)
                        dc_rawfill(dc, cx + 3 + i, cy + 1 - i, cx + 5 + i, cy + 3 - i, fg);
                }
            }
            if (it->flags & MF_POPUP) {                 /* Pfeil rechts  */
                short ax = xr - 12, ay = y + ih / 2, i;
                for (i = 0; i < 4; i++)
                    dc_rawfill(dc, ax + i, ay - 3 + i, ax + i + 1, ay + 4 - i, fg);
            }
            if (it->flags & (MF_BITMAP | MF_OWNERDRAW))
                continue;
            mtext(dc, x + 20, y + 1, t, fg, 1);
            while (*t && !ISSEP(*t))
                t++;
            while (ISSEP(*t) && ISSEP(t[1]))
                t++;
            if (ISSEP(*t)) {            /* \t linksbuendig in der Spalte wie
                                           Windows 3.1 (DDK DTA), \a rechts */
                short n = fstrlen(t + 1);
                dc_rawtext(dc, xr - 10 - (*t == '\t' ? rw : n) * FONT_W,
                           y + 1, t + 1, n, fg);
            }
        }
        EndPaint(h, (void FAR *)&ps);
        return 0;
    }
    return DefWindowProc(h, msg, wp, lp);
}

/* nur die Zeile von Eintrag k der Ebene l neu (Wechsel der Markierung):
   vorher wurde das ganze Menue geloescht und neu beschriftet - auf dem
   386 in 86Box flackerte es bei jeder Mausbewegung (vom Nutzer gemeldet,
   Access 2.0) */
static void inv_item(short l, short k)
{
    struct menu FAR *m = mptr(pm_[l]);
    struct wnd FAR *w = wptr(pw_[l]);
    RECT r;
    RECT FAR *q = pop_rc(l, k);
    if (!m || !w || !q)
        return;
    r = *q;
    InvalidateRect(pw_[l], &r, 0);
}

/* WM_MENUSELECT und WM_ENTERIDLE wie Windows: ueber beide zeigen Programme
   den Hilfetext des markierten Eintrags in ihrer Statuszeile (MFC setzt
   ihn erst bei WM_ENTERIDLE). hm = 0: Menue geschlossen. Eigene Programme
   (FX) bekommen sie nicht - jede waere eine Runde zum anderen Prozess. */
#define WM_ENTERIDLE    0x0121
#define MSGF_MENU       2
#define MF_HILITE       0x0080
#define MF_SYSMENU      0x2000
#define MF_MOUSESELECT  0x8000U
static BYTE mt_ms, mt_sys;                      /* zuletzt Maus, Systemmenue */
static void msel(HWND h, HMENU hm, short k)
{
    struct menu FAR *m = mptr(hm);
    WORD fl;
    if (!wptr(h) || px_is(wptr(h)->task))
        return;
    if (!m) {
        send_msg(h, WM_MENUSELECT, 0, MAKELONG(0xFFFF, 0));
        return;
    }
    if (k < 0 || k >= m->n)
        return;
    fl = (m->it[k].flags & 0x095F) | MF_HILITE | (mt_ms ? MF_MOUSESELECT : 0) |
         (mt_sys ? MF_SYSMENU : 0);
    send_msg(h, WM_MENUSELECT, m->it[k].id, MAKELONG(fl, hm));
}
static int msel_idle(HWND h, BYTE FAR *idle, MSG FAR *msg)
{
    if (*idle || !wptr(h) || px_is(wptr(h)->task) || user_get_msg(msg, 0, 0, 0, 0, 0))
        return 0;
    *idle = 1;
    send_msg(h, WM_ENTERIDLE, MSGF_MENU, MAKELONG(nlv ? pw_[nlv - 1] : 0, 0));
    return 1;
}

static void pop_cut(short l)                    /* Ebenen ab l schliessen */
{
    while (nlv > l) {
        nlv--;
        if (pw_[nlv])
            DestroyWindow(pw_[nlv]);
        pw_[nlv] = 0;
        pm_[nlv] = 0;
        ps_[nlv] = -1;
    }
}
static void pop_close(void) { pop_cut(0); }

/* Ebene oeffnen: Fenster fuer Menue hm an x/y (Besitzer h) */
static int lv_open(HWND h, HMENU hm, short x, short y)
{
    short cx, cy;
    HWND p;
    if (nlv >= NLV)
        return 0;
    pop_lay(h, hm, &cx, &cy, lr(nlv));
    lrn[nlv] = mptr(hm) ? mptr(hm)->n : 0;
    if (x + cx > SCR_W) x = SCR_W - cx;
    if (y + cy > SCR_H) y = SCR_H - cy;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    pm_[nlv] = hm;
    ps_[nlv] = -1;
    pw_[nlv] = 0;
    nlv++;
    p = CreateWindowEx(0, MKFP(0, 0xC000 + 3), "", 0x80000000UL | 0x00800000UL,
                       x, y, cx, cy, h, 0, 0, 0);
    if (!p) {
        nlv--;
        pm_[nlv] = 0;
        return 0;
    }
    pw_[nlv - 1] = p;
    wptr(p)->task = cur_task;
    ShowWindow(p, 4);                           /* ohne Aktivieren       */
    return 1;
}

/* Untermenue des gewaehlten Eintrags der obersten Ebene oeffnen */
static int sub_open(HWND own)
{
    short l = TOP, k = l >= 0 ? ps_[l] : -1, x, y, cx, cy;
    struct menu FAR *m = l >= 0 ? mptr(pm_[l]) : 0;
    struct wnd FAR *w = l >= 0 ? wptr(pw_[l]) : 0;
    HMENU sm;
    if (!m || !w || k < 0 || k >= m->n || !(m->it[k].flags & MF_POPUP) ||
        (m->it[k].flags & (MF_GRAYED | MF_DISABLED)))
        return 0;
    sm = m->it[k].id;
    send_msg(own, WM_INITMENUPOPUP, sm, MAKELONG(k, 0));
    pop_lay(own, sm, &cx, &cy, 0);
    x = w->cr.left + lr(l)[k].right - 2;        /* rechts neben der Spalte */
    if (x + cx > SCR_W && w->cr.left + lr(l)[k].left - cx + 2 >= 0)
        x = w->cr.left + lr(l)[k].left - cx + 2;        /* links daneben */
    y = pop_top(l, k) - 3;
    return lv_open(own, sm, x, y);
}

static BYTE bar_told;                          /* Eintrag mt_cur der Leiste
                                                   ist schon gemeldet      */
/* nur markieren, ohne aufzuklappen */
static void bar_sel(struct wnd FAR *w, short k)
{
    mt_cur = k;
    w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    bar_told = 1;
    msel(HW(w - ww), w->menu, k);
}
static void pop_open(struct wnd FAR *w, short k)
{
    BYTE told = bar_told && !pop && k == mt_cur;
    struct menu FAR *m = mptr(w->menu);
    short x0;
    RECT r;
    pop_close();
    mt_cur = k;
    bar_told = 1;
    w->need_ncpaint = 1, w->ncsub = 0, pend_any = 1;
    if (!m || k < 0 || k >= m->n || !(m->it[k].flags & MF_POPUP) ||
        (m->it[k].flags & MF_GRAYED)) {
        if (!told)
            msel(HW(w - ww), w->menu, k);
        return;
    }
    if (!told)
        msel(HW(w - ww), w->menu, k);
    if (!(m = mptr(w->menu)) || k >= m->n)
        return;
    send_msg(HW(w - ww), WM_INITMENUPOPUP, m->it[k].id, MAKELONG(k, 0));
    bar_item(w, k, &x0);
    menu_bar_rect(w, &r);
    lv_open(HW(w - ww), m->it[k].id, x0, r.bottom);
}

static void pop_move(short d)                   /* oberste Ebene         */
{
    struct menu FAR *m;
    short k, i, l = TOP;
    if (l < 0 || !(m = mptr(pm_[l])) || !m->n)
        return;
    k = ps_[l];
    for (i = 0; i < m->n; i++) {
        k = k < 0 ? (d > 0 ? 0 : m->n - 1) : (k + d + m->n) % m->n;
        if (!(m->it[k].flags & MF_SEPARATOR))
            break;
    }
    inv_item(l, ps_[l]);
    ps_[l] = k;
    inv_item(l, k);
    msel(mt_h, pm_[l], k);
}

/* links/rechts in einem Menue mit mehreren Spalten: Eintrag daneben */
static int pop_side(short l, short d)
{
    struct menu FAR *m = mptr(pm_[l]);
    RECT FAR *r = pop_rc(l, ps_[l]), FAR *q;
    short k, b = -1, x = 0, y;
    if (!m || !r)
        return 0;
    y = r->top;
    for (k = 0; k < m->n; k++) {
        q = lr(l) + k;
        if ((m->it[k].flags & MF_SEPARATOR) || (d > 0 ? q->left <= r->left : q->left >= r->left))
            continue;
        if (b < 0 || (d > 0 ? q->left < x : q->left > x) || q->left == x && q->top <= y) {
            b = k;
            x = q->left;
        }
    }
    if (b < 0)
        return 0;
    inv_item(l, ps_[l]);
    ps_[l] = b;
    inv_item(l, b);
    msel(mt_h, pm_[l], b);
    return 1;
}

/* Maus ueber den Ebenen: 1 = in einer Ebene (cmd ggf. gesetzt), 0 daneben */
static int lv_mouse(HWND own, short x, short y, BYTE up, WORD FAR *cmd)
{
    short l;
    for (l = TOP; l >= 0; l--) {
        struct wnd FAR *pw = wptr(pw_[l]);
        short s;
        if (!pw || x < pw->wr.left || x >= pw->wr.right || y < pw->wr.top || y >= pw->wr.bottom)
            continue;
        s = pop_at(l, x, y);
        if (s != ps_[l]) {
            pop_cut(l + 1);
            inv_item(l, ps_[l]);
            ps_[l] = s;
            inv_item(l, s);
            if (s >= 0)
                msel(own, pm_[l], s);
            else if (l)                         /* daneben: Eintrag, der  */
                msel(own, pm_[l - 1], ps_[l - 1]);      /* das Menue aufhaelt */
            else if (mt_cur >= 0 && wptr(own))
                msel(own, wptr(own)->menu, mt_cur);
            if (l >= nlv || !mptr(pm_[l]))
                return 1;
            if (s >= 0 && (mptr(pm_[l])->it[s].flags & MF_POPUP))
                sub_open(own);
        }
        if ((up & 1) && s >= 0) {
            struct mitem FAR *it = &mptr(pm_[l])->it[s];
            if (!(it->flags & (MF_GRAYED | MF_DISABLED | MF_POPUP)))
                *cmd = it->id;
        }
        return 1;
    }
    return 0;
}

/* Taste in der obersten Ebene: 1 = erledigt (cmd ggf. gesetzt), -1 =
   Menue schliessen, 0 = nicht behandelt (links/rechts ohne Untermenue, Esc auf Ebene 0) */
static int lv_key(HWND own, BYTE ch, BYTE sc, WORD FAR *cmd)
{
    short l = TOP;
    struct menu FAR *pm = l >= 0 ? mptr(pm_[l]) : 0;
    if (!pm)
        return 0;
    if (sc == 0x4B && pop_side(l, -1))
        return 1;
    if (sc == 0x01 || sc == 0x4B) {             /* Esc, links            */
        if (l == 0)
            return 0;
        pop_cut(l);
        return 1;
    }
    if (sc == 0x48 || sc == 0x50) {             /* hoch/runter           */
        pop_move(sc == 0x50 ? 1 : -1);
        return 1;
    }
    if (sc == 0x4D || ch == 0x0D) {             /* rechts, Enter         */
        short k = ps_[l];
        if (k >= 0 && (pm->it[k].flags & MF_POPUP)) {
            if (sub_open(own))
                pop_move(1);
            return 1;
        }
        if (sc == 0x4D)
            return pop_side(l, 1);
        if (k >= 0 && !(pm->it[k].flags & (MF_GRAYED | MF_DISABLED)))
            *cmd = pm->it[k].id;
        else if (k >= 0)
            return -1;                          /* gesperrt: wie Windows  */
        return 1;                               /* nur schliessen         */
    }
    if (ch > ' ') {                             /* Buchstabe             */
        short k;
        BYTE u = (BYTE)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
        if (u == 0x84) u = 0x8E; else if (u == 0x94) u = 0x99; else if (u == 0x81) u = 0x9A;
        k = mletter(pm, u);
        if (k < 0) {                            /* das Programm fragen   */
            LONG r = send_msg(own, 0x0120, ch, MAKELONG(MF_POPUP, pm_[l]));
            if (l >= nlv || !(pm = mptr(pm_[l])) || HIWORD(r) == 1)
                return -1;
            if (HIWORD(r) == 2 && LOWORD(r) < pm->n)
                k = LOWORD(r);
        }
        if (k < 0 || (pm->it[k].flags & (MF_GRAYED | MF_DISABLED))) {
            MessageBeep_c();
            return 1;
        }
        if (ps_[l] != k) {
            ps_[l] = k;
            InvalidateRect(pw_[l], 0, 0);
            msel(own, pm_[l], k);
        }
        if (l >= nlv || !(pm = mptr(pm_[l])) || k >= pm->n)
            return 1;
        if (pm->it[k].flags & MF_POPUP) {
            if (sub_open(own))
                pop_move(1);
        } else
            *cmd = pm->it[k].id;
        return 1;
    }
    return 1;
}

/* Maus und Tasten waehrend des Verfolgens (aus der Hauptschleife) */
int menu_input_mouse(short x, short y, BYTE btn)
{
    if (!mt_on)
        return 0;
    post_msg(mt_h, MT_MOUSE, btn, MAKELONG(x, y));
    return 1;
}
int menu_input_key(WORD k)
{
    if (!mt_on)
        return 0;
    post_msg(mt_h, MT_KEY, k, 0);
    return 1;
}

/* Der zweite Klick eines schnellen Doppelklicks lag schon in der Schlange,
   bevor das Menue offen war (langsamer Rechner): gilt wie ein Klick auf
   den offenen Titel (bar) bzw. aufs Systemfeld (-1) */
static BYTE __far mt_again;
void menu_again(HWND h, short bar)
{
    if (mt_on && h == mt_h && bar == mt_cur)
        mt_again = 1;
}

/* Klick auf den offenen Eintrag k der Leiste: Ist er ein Bild mit Klapp-
   menue (Systemfeld eines maximierten MDI-Kindes) und der Klick der zweite
   eines Doppelklicks, bekommt das Fenster danach wie unter Windows 3.1
   WM_NCLBUTTONDBLCLK mit HTMENU. Word 6 baut das Menue selbst und schliesst
   sein Dokument darauf; sonst macht es menu_ncdbl (R_MSG MDI5, MDI6).
   -> lParam (Punkt im Eintrag), 0 = nicht */
static DWORD bar_dbl(struct wnd FAR *w, short k)
{
    struct menu FAR *m = mptr(w->menu);
    RECT r;
    short x0;
    if (!ldbl || !m || k < 0 || k >= m->n ||
        (m->it[k].flags & (MF_POPUP | MF_BITMAP)) != (MF_POPUP | MF_BITMAP))
        return 0;
    menu_bar_rect(w, &r);
    bar_item(w, k, &x0);
    return MAKELONG(x0 + 4, r.top + 4);
}
/* DefWindowProc dazu: gehoert das Klappmenue einem MDI-Kind, WM_SYSCOMMAND
   SC_CLOSE geradewegs dorthin */
void menu_ncdbl(HWND h, DWORD lp)
{
    struct wnd FAR *w = wptr(h);
    struct menu FAR *m = w ? mptr(w->menu) : 0;
    short k = m ? menu_bar_hit(w, LOWORD(lp), HIWORD(lp)) : -1;
    WORD i;
    if (k < 0 || k >= m->n || !(m->it[k].flags & MF_POPUP))
        return;
    for (i = 0; i < ww_top; i++)
        if (ww[i].used && (ww[i].style & 0x40000000UL) && ww[i].sysm == m->it[k].id) {
            send_msg(HW(i), 0x0112, 0xF060, 0);
            return;
        }
}

/* Verfolgen im Task des Fensters; bar = Eintrag zum Aufklappen, -1 nur
   die Leiste (F10/Alt); -> 0 */
void menu_track(HWND h, short bar, int bykey)
{
    struct wnd FAR *w = wptr(h);
    struct menu FAR *m;
    static MSG msg;
    WORD cmd = 0, gen;
    BYTE lbtn = bykey ? 0 : 1, moved = 0, idle = 0;
    int lk;
    DWORD dbl = 0;                      /* Doppelklick aufs Systemfeld    */
    if (!w || !(m = mptr(w->menu)) || mt_on)
        return;
    send_msg(h, WM_INITMENU, w->menu, 0);
    mt_on = 1;
    mt_h = h;
    mt_ms = !bykey;
    mt_sys = 0;
    mt_cur = bar < 0 ? 0 : bar;
    mt_again = 0;
    gen = ++mt_gen;
    bar_told = 0;
    if (bar >= 0)
        pop_open(w, bar);
    else
        bar_sel(w, mt_cur);
    if (bykey && pop)
        pop_move(1);
    if (bykey && bar >= 0 && bar < m->n && !(m->it[bar].flags & (MF_POPUP | MF_GRAYED))) {
        cmd = m->it[bar].id;            /* Alt+Buchstabe auf einen Befehl */
        mt_on = 0;                      /* der Leiste: wie Windows sofort */
    }
    while (mt_on && gen == mt_gen && wptr(h)) {
        if (msel_idle(h, &idle, &msg))
            continue;
        if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
            PostQuitMessage(msg.wParam);
            break;
        }
        if (msg.hwnd == h && (msg.message == MT_MOUSE || msg.message == MT_KEY)) {
            idle = 0;
            mt_ms = msg.message == MT_MOUSE;
        }
        if (msg.hwnd == h && msg.message == MT_MOUSE) {
            short x = LOWORD(msg.lParam), y = HIWORD(msg.lParam), k;
            BYTE btn = (BYTE)msg.wParam, dn = btn & ~lbtn, up = lbtn & ~btn;
            lbtn = btn;
            k = menu_bar_hit(w, x, y);
            if ((up & 1) && k >= 0 && k < m->n && !(m->it[k].flags & MF_POPUP)) {
                /* Befehl der Leiste (Wiederherstellen eines maximierten
                   MDI-Kindes): Loslassen darueber fuehrt ihn aus */
                if (!(m->it[k].flags & (MF_GRAYED | MF_DISABLED)))
                    cmd = m->it[k].id;
                break;
            }
            if ((up & 1) && k < 0 && !pop)      /* weggezogen: Abbruch   */
                break;
            if (k >= 0) {
                if (k != mt_cur || (!pop && (btn & 1))) {
                    pop_open(w, k);
                    moved = !(btn & 1);         /* nur durch Darueberfahren
                                                   offen: der erste Klick
                                                   laesst es offen */
                } else if (dn & 1) {            /* Klick auf offenen     */
                    dbl = bar_dbl(w, k);
                    if (!moved || dbl)
                        break;
                    moved = 0;
                }
                continue;
            }
            if (lv_mouse(h, x, y, up, &cmd)) {
                moved = 0;                      /* wie Windows 3.1: danach
                                                   schliesst ein Klick auf
                                                   den Titel sofort */
                if (cmd)
                    break;
                continue;
            }
            if (dn)
                break;                          /* Klick daneben         */
            continue;
        }
        if (msg.hwnd == h && msg.message == MT_KEY) {
            BYTE ch = (BYTE)msg.wParam, sc = msg.wParam >> 8;
            if (pop && (lk = lv_key(h, ch, sc, &cmd)) != 0) {
                if (cmd || lk < 0)
                    break;
                continue;
            }
            /* wie Windows 3.1 (R_MSG "USER.MenuLeiste"): Esc schliesst erst
               das Klappmenue, dann die Leiste; ohne Klappmenue wandert mit
               links/rechts nur die Markierung */
            if (sc == 0x01) {                   /* Esc                   */
                if (!pop)
                    break;
                pop_close();
                bar_sel(w, mt_cur);
                continue;
            }
            if (sc == 0x4B || sc == 0x4D) {     /* links/rechts          */
                short n = m->n, k = (mt_cur + (sc == 0x4D ? 1 : n - 1)) % n;
                if (!pop) {
                    bar_sel(w, k);
                    continue;
                }
                pop_close();
                bar_sel(w, mt_cur);
                if (!mt_on || !wptr(h) || !(m = mptr(w->menu)) || k >= m->n)
                    break;
                pop_open(w, k);
                if (pop) pop_move(1);
                continue;
            }
            if (sc == 0x48 || sc == 0x50 || ch == 0x0D) {   /* ohne Klappmenue */
                pop_open(w, mt_cur);
                if (pop)
                    pop_move(1);
                else if (ch == 0x0D && mt_cur >= 0 &&
                         !(m->it[mt_cur].flags & (MF_GRAYED | MF_POPUP))) {
                    cmd = m->it[mt_cur].id;
                    break;
                }
                continue;
            }
            if (ch > ' ') {                     /* Buchstabe der Leiste  */
                short k;
                BYTE u = (BYTE)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
                if (u == 0x84) u = 0x8E; else if (u == 0x94) u = 0x99; else if (u == 0x81) u = 0x9A;
                k = mletter(m, u);
                if (k < 0) {
                    MessageBeep_c();
                    continue;
                }
                pop_open(w, k);
                if (pop) pop_move(1);
                else if (!(m->it[k].flags & MF_GRAYED)) {
                    cmd = m->it[k].id;
                    break;
                }
            }
            continue;
        }
        DispatchMessage(&msg);
        if (mt_again && gen == mt_gen && wptr(h)) {
            dbl = bar_dbl(w, mt_cur);
            break;
        }
    }
    if (gen == mt_gen) {                /* sonst schon menu_abort         */
        pop_close();
        mt_on = 0;
        mt_cur = -1;
    }
    if (!mt_on)
        msel(h, 0, 0);
    if (dbl)                            /* WM_NCLBUTTONDBLCLK, HTMENU     */
        post_msg(h, 0x00A3, 5, dbl);
    if (wptr(h))
        wptr(h)->need_ncpaint = 1, wptr(h)->ncsub = 0, pend_any = 1;
    if (cmd && wptr(h)) {
        kmsg_sync();                            /* GetKeyState: Umschalt */
        post_msg(h, WM_COMMAND, cmd, 0);
    }
}

/* fuer andere Verfolger (Klappliste der COMBOBOX): gleicher Weg */
int track_on(HWND h)
{
    if (mt_on || !wptr(h))
        return 0;
    mt_on = 1;
    mt_h = h;
    mt_cur = -1;
    return 1;
}
int track_busy(void) { return mt_on; }
HWND menu_owner(void) { return mt_on ? mt_h : 0; }
void track_off(void) { mt_on = 0; mt_cur = -1; }
/* offenes Menue schliessen, ohne dass jemand klickt: ein anderes Haupt-
   fenster (h) wird aktiv, 0 = immer (Makrorecorder) */
void menu_abort(HWND h)
{
    HWND t = mt_h, p;
    if (!mt_on || !nlv || !wptr(t))
        return;
    while ((wptr(t)->style & 0x40000000UL) && (p = wptr(t)->parent) != 0 && wptr(p))
        t = p;
    if (t != h) {
        pop_close();
        mt_on = 0;
        mt_cur = -1;
        mt_gen++;                       /* sein Verfolger hoert auf, auch */
        t = mt_h;                       /* wenn schon ein neuer laeuft    */
        wptr(t)->need_ncpaint = 1, wptr(t)->ncsub = 0, pend_any = 1;
        post_msg(t, 0, 0, 0);
    }
}

void menu_task_end(int t)
{
    short i;
    for (i = 0; i < NMENU; i++)
        if (mts[i / MPERSEG] && MT(i)->used && MT(i)->task == t) {
            MT(i)->used = 0;
            mdrop(MT(i));
        }
    /* mitten im Verfolgen beendet (Absturz, Task-Manager): seine Fenster
       sind schon weg. Sonst gingen Maus und Tasten weiter an das tote
       Menue, auch das OK der Fehlermeldung blieb wirkungslos */
    if (mt_on && !wptr(mt_h)) {
        while (nlv)
            pw_[--nlv] = 0;
        track_off();
    }
}

/* Klappmenue frei auf dem Bildschirm (Systemmenue, TrackPopupMenu):
   -> Kennung, 0 = abgebrochen, FFFFh = Klick in box (Systemfeld).
   mouse: 0 = per Taste (erster Eintrag markiert), 1 = Maustaste ist beim
   Oeffnen gedrueckt (Loslassen ueber einem Eintrag waehlt ihn), sonst
   MP_TRACK | TPM_* (TrackPopupMenu): nichts markiert, Tasten nach ihrem
   Stand jetzt - der Office-Manager ruft schon bei WM_LBUTTONDOWN, die
   noch gedrueckte Taste galt als Klick daneben und schloss das Menue
   sofort wieder. Passt es rechts nicht, klappt es wie unter Windows 3.1
   nach links vom Punkt auf. Das erste Loslassen am Aufrufpunkt waehlt
   nie: unten am Bildschirm rueckt das Menue nach oben unter den Zeiger,
   ein Rechtsklick in Visual Basic 4.0 traf so "Delete" */
#define MP_TRACK        0x4000
#define TPM_RIGHTBUTTON 0x0002
#define TPM_CENTERALIGN 0x0004
#define TPM_RIGHTALIGN  0x0008
WORD menu_popup(HWND h, HMENU hm, short x, short y, const RECT FAR *box, int mouse)
{
    static MSG msg;
    struct menu FAR *m = mptr(hm);
    WORD cmd = 0, gen;
    BYTE lbtn = (mouse & MP_TRACK) ? mbtn : mouse ? 1 : 0, idle = 0;
    BYTE hold = (mouse & MP_TRACK) ? lbtn : 0;  /* seit dem Aufruf unten  */
    short px = x, py = y, cx, cy;
    int lk;
    if (!m || !m->n || mt_on || !wptr(h))
        return 0;
    pop_close();
    if ((mouse & MP_TRACK) && !(mouse & (TPM_CENTERALIGN | TPM_RIGHTALIGN))) {
        pop_lay(h, hm, &cx, &cy, 0);
        if (x + cx > SCR_W && x + 1 >= cx)
            x += 1 - cx;
    }
    if (!lv_open(h, hm, x, y))
        return 0;
    mt_on = 1;
    mt_h = h;
    mt_ms = mouse != 0;
    mt_sys = !(mouse & MP_TRACK);
    mt_cur = -1;
    mt_again = 0;
    gen = ++mt_gen;
    if (!mouse)
        pop_move(1);
    while (mt_on && gen == mt_gen && wptr(h)) {
        if (msel_idle(h, &idle, &msg))
            continue;
        if (!user_get_msg(&msg, 0, 0, 0, 1, 1)) {
            PostQuitMessage(msg.wParam);
            break;
        }
        if (msg.hwnd == h && (msg.message == MT_MOUSE || msg.message == MT_KEY)) {
            idle = 0;
            mt_ms = msg.message == MT_MOUSE;
        }
        if (msg.hwnd == h && msg.message == MT_MOUSE) {
            short mx = LOWORD(msg.lParam), my = HIWORD(msg.lParam);
            BYTE btn = (BYTE)msg.wParam, dn = btn & ~lbtn, up = lbtn & ~btn;
            lbtn = btn;
            if (hold && (mx < px - 2 || mx > px + 2 || my < py - 2 || my > py + 2))
                hold = 0;                       /* gezogen                */
            if (up & hold)
                up = hold = 0;
            if (mouse & TPM_RIGHTBUTTON)        /* auch rechts waehlt    */
                up |= up >> 1;
            if (lv_mouse(h, mx, my, up, &cmd)) {
                if (cmd)
                    break;
                continue;
            }
            if (dn && box && mx >= box->left && mx < box->right && my >= box->top && my < box->bottom) {
                if (mouse & MP_TRACK)           /* Klick dort schliesst  */
                    continue;                   /* nicht                 */
                cmd = 0xFFFF;
                break;
            }
            if (dn)
                break;
            continue;
        }
        if (msg.hwnd == h && msg.message == MT_KEY) {
            BYTE ch = (BYTE)msg.wParam, sc = msg.wParam >> 8;
            if ((lk = lv_key(h, ch, sc, &cmd)) != 0) {
                if (cmd || lk < 0)
                    break;
                continue;
            }
            if (sc == 0x01)
                break;
            continue;
        }
        DispatchMessage(&msg);
        if (mt_again && gen == mt_gen && box) {
            cmd = 0xFFFF;
            break;
        }
    }
    if (gen == mt_gen) {                /* sonst schon menu_abort         */
        pop_close();
        mt_on = 0;
        mt_cur = -1;
    }
    if (!mt_on)
        msel(h, 0, 0);
    return cmd;
}

BOOL API TrackPopupMenu(HMENU hm, WORD fl, short x, short y, short r, HWND h, const RECT FAR *rc)
{
    WORD c;
    short cx, cy;
    (void)r;
    if (cur_task >= 0 && px_is(cur_task)) {     /* wie bei der Leiste: das */
        send_msg(h, WM_INITMENU, hm, 0);        /* Programm sperrt Punkte */
        send_msg(h, WM_INITMENUPOPUP, hm, 0);
    }
    if (fl & (TPM_CENTERALIGN | TPM_RIGHTALIGN)) {
        pop_lay(h, hm, &cx, &cy, 0);
        x -= (fl & TPM_RIGHTALIGN) ? cx : cx / 2;
    }
    c = menu_popup(h, hm, x, y, rc, MP_TRACK |
                   (fl & (TPM_RIGHTBUTTON | TPM_CENTERALIGN | TPM_RIGHTALIGN)));
    if (c && c != 0xFFFF) {
        kmsg_sync();
        post_msg(h, WM_COMMAND, c, 0);
    }
    return 1;
}

/* Buchstabe nach Alt: Eintrag der Leiste */
short menu_mnemonic(HMENU h, BYTE ch)
{
    struct menu FAR *m = mptr(h);
    return m ? mletter(m, UPL(ch)) : -1;
}

/* ---- Tastenkuerzel ------------------------------------------------- */
#define FVIRTKEY  0x01
#define FSHIFT    0x04
#define FCONTROL  0x08
#define FALT      0x10

WORD API LoadAccelerators(WORD hinst, LPCSTR name)
{
    int m = mod_of_inst(hinst);
    DWORD r = w16_res_find(m, MKFP(0, 9), name);
    return r ? w16_res_load(m, r) : 0;
}

/* wie Windows: vor dem WM_COMMAND eines Kuerzels WM_INITMENU und
   WM_INITMENUPOPUP schicken; steht der Menuepunkt danach gesperrt da,
   kommt kein Befehl (PROGMAN: Enter in leerer Gruppe = "Oeffnen") */
HMENU API GetMenu(HWND h);
static int acc_ok(HWND h, WORD id)
{
    HMENU hm = GetMenu(h), own = 0;
    struct menu FAR *m;
    struct mitem FAR *it;
    short k;
    if (!hm || !mfind(hm, id, 0, &own))
        return 1;
    send_msg(h, WM_INITMENU, hm, 0);
    m = mptr(hm);
    if (m && own != hm)
        for (k = 0; k < m->n; k++)
            if ((m->it[k].flags & MF_POPUP) && m->it[k].id == own) {
                send_msg(h, WM_INITMENUPOPUP, own, MAKELONG(k, 0));
                break;
            }
    it = mfind(hm, id, 0, 0);
    return !it || !(it->flags & (MF_GRAYED | MF_DISABLED));
}

short API TranslateAccelerator(HWND h, WORD acc, MSG FAR *msg)
{
    BYTE FAR *p;
    WORD i, sh, vk = msg->wParam, ch;
    int virt;
    if (!acc || !h)
        return 0;
    if (msg->message == 0x0100 || msg->message == 0x0104)
        virt = 1;
    else if (msg->message == 0x0102 || msg->message == 0x0106)
        virt = 0;
    else
        return 0;
    sh = (WORD)(msg->lParam >> 24);             /* Bits aus key_event    */
    for (i = 0; i < 256; i++) {
        BYTE fl;
        p = MKFP(acc, i * 5);
        fl = p[0];
        ch = *(WORD FAR *)(p + 1);
        if (virt && (fl & FVIRTKEY)) {
            if (ch == vk &&
                !!(fl & FSHIFT) == !!(sh & 2) &&
                !!(fl & FCONTROL) == !!(sh & 4) &&
                !!(fl & FALT) == !!(sh & 0x20)) {
                if (acc_ok(h, *(WORD FAR *)(p + 3)))
                    send_msg(h, WM_COMMAND, *(WORD FAR *)(p + 3), MAKELONG(0, 1));
                return 1;
            }
        } else if (!virt && !(fl & FVIRTKEY) && ch == vk &&
                   (!(fl & FALT) || (sh & 0x20))) {
            if (acc_ok(h, *(WORD FAR *)(p + 3)))
                send_msg(h, WM_COMMAND, *(WORD FAR *)(p + 3), MAKELONG(0, 1));
            return 1;
        }
        if (fl & 0x80)
            break;
    }
    return 0;
}

/* Windows 2.x: ein Aufruf fuer Einfuegen/Aendern/Anhaengen/Loeschen */
BOOL API ChangeMenu(HMENU h, WORD pos, LPCSTR s, WORD id, WORD fl)
{
    WORD f = fl & ~(0x0080 | 0x0100 | 0x0200 | 0x1000);
    if (fl & 0x0100)                            /* MF_APPEND            */
        return AppendMenu(h, f, id, s);
    if (fl & 0x0200)                            /* MF_DELETE            */
        return mremove(h, pos, f, 1);
    if (fl & 0x1000)                            /* MF_REMOVE            */
        return mremove(h, pos, f, 0);
    if (fl & 0x0080)                            /* MF_CHANGE            */
        return ModifyMenu(h, pos, f, id, s);
    return InsertMenu(h, pos, f, id, s);        /* MF_INSERT            */
}

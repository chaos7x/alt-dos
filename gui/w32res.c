/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * WIN32S.DLL - Ressourcen von 32-Bit-Programmen fuer die Win16-Funktionen.
 * w16_res_find und Verwandte (gui/w16ldr.c) reichen Module ohne Segmente
 * hierher; geliefert wird die Win16-Fassung (Menue, Dialog, Texte und
 * Tastenkuerzel umgesetzt, der Rest ist gleich). LoadMenu, DialogBox,
 * LoadString, LoadIcon, LoadBitmap ... gelten damit unveraendert.
 *
 * Kennung wie dort: Modul + 1 im Hochwort. Niedrigwort: Bit 13-15 Nummer
 * des 32-Bit-Moduls in w32env.rmod (EXE oder eine DLL, w32env.rbase), sonst
 * Lage des IMAGE_RESOURCE_DATA_ENTRY im Verzeichnis / 4.
 */
#include "w32.h"

static struct w32env FAR *env_of(int m)
{
    int t;
    for (t = 0; t < NWT; t++)
        if (wt[t].used && wt[t].hmod == m + HM1)
            return MKFP(wt[t].hinst, 0);
    return 0;
}
static DWORD rd4(struct w32env FAR *e, DWORD off)
{
    DWORD v;
    w32_cpy(e->dsel, off, &v, 4, 0);
    return v;
}
/* Unicode -> Windows-Zeichensatz */
static BYTE uc(WORD c)
{
    static const WORD __far hi[] = {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0, 0, 0, 0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0, 0x0178
    };
    WORD i;
    if (c < 0x100)
        return (BYTE)c;
    for (i = 0; i < 32; i++)
        if (hi[i] == c)
            return (BYTE)(0x80 + i);
    return '?';
}

/* Eintrag eines Verzeichnisses: want 0 = der erste -> Zeiger (Bit 31:
   Unterverzeichnis), 0 = fehlt */
static DWORD dir(struct w32env FAR *e, DWORD root, DWORD d, LPCSTR want, int first)
{
    DWORD n = rd4(e, d + 12), k, o = d + 16;
    WORD id = OFFOF(want), i, l;
    int num = !SELOF(want);
    if (!num && want[0] == '#') {
        for (num = 1, id = 0, i = 1; want[i] >= '0' && want[i] <= '9'; i++)
            id = id * 10 + (want[i] - '0');
    }
    for (n = (DWORD)LOWORD(n) + HIWORD(n); n; n--, o += 8) {
        k = rd4(e, o);
        if (!first) {
            if (num ? k != id : !(k & 0x80000000UL))
                continue;
            if (!num) {
                WORD c;
                k = root + (k & 0x7FFFFFFFUL);
                w32_cpy(e->dsel, k, &l, 2, 0);
                for (i = 0; i < l; i++) {
                    BYTE a = want[i], b;
                    w32_cpy(e->dsel, k + 2 + 2 * i, &c, 2, 0);
                    b = uc(c);
                    if (a >= 'a' && a <= 'z') a -= 32;
                    if (b >= 'a' && b <= 'z') b -= 32;
                    if (!a || a != b)
                        break;
                }
                if (i < l || want[l])
                    continue;
            }
        }
        return rd4(e, o + 4);
    }
    return 0;
}

/* Wurzel des Verzeichnisses eines Moduls im Fenster, 0 = keins */
static DWORD root_of(struct w32env FAR *e, DWORD base)
{
    DWORD r = rd4(e, base + rd4(e, base + 60) + 136);   /* Verzeichnis 2 */
    return r ? base + r : 0;
}

DWORD w32_res_find(int m, LPCSTR type, LPCSTR name)
{
    struct w32env FAR *e = env_of(m);
    DWORD base, root, o;
    WORD i;
    if (!e)
        return 0;
    base = e->rbase ? e->rbase : ((struct w32start FAR *)MKFP(SELOF(e), W32E_START))->exe_base;
    if (!(root = root_of(e, base)))
        return 0;
    o = dir(e, root, root, type, 0);
    if (!(o & 0x80000000UL))
        return 0;
    o = dir(e, root, root + (o & 0x7FFFFFFFUL), name, 0);
    if (o & 0x80000000UL)               /* Sprache: die erste             */
        o = dir(e, root, root + (o & 0x7FFFFFFFUL), 0, 1);
    if (!o)
        return 0;
    for (i = 0; i < 8 && e->rmod[i] && e->rmod[i] != base; i++)
        ;
    if (i == 8 || o >= 0x8000UL) {
        glogfn("W32: Ressource nicht erreichbar, Lage ", (WORD)o);
        return 0;
    }
    e->rmod[i] = base;
    return MAKELONG(i << 13 | (WORD)o >> 2, m + 1);
}
/* -> Adresse im Fenster, *len, *typ (0 = Name) */
static DWORD data(DWORD id, struct w32env FAR * FAR *pe, DWORD FAR *len, WORD FAR *typ)
{
    struct w32env FAR *e = *pe = env_of(HIWORD(id) - 1);
    DWORD base, root, o, d, k, n, q;
    if (!e || !(base = e->rmod[LOWORD(id) >> 13]))
        return 0;
    root = root_of(e, base);
    o = (DWORD)(LOWORD(id) & 0x1FFF) << 2;
    *len = rd4(e, root + o + 4);
    if (typ) {                          /* Typ, dessen Baum o enthaelt    */
        *typ = 0;
        n = rd4(e, root + 12);
        for (n = (DWORD)LOWORD(n) + HIWORD(n), q = root + 16; n; n--, q += 8) {
            DWORD x = root + (rd4(e, q + 4) & 0x7FFFFFFFUL), xn = rd4(e, x + 12);
            k = rd4(e, q);
            for (xn = (DWORD)LOWORD(xn) + HIWORD(xn), x += 16; xn; xn--, x += 8) {
                d = rd4(e, x + 4);
                if (d & 0x80000000UL)
                    d = dir(e, root, root + (d & 0x7FFFFFFFUL), 0, 1);
                if (d == o) {
                    *typ = k & 0x80000000UL ? 0 : LOWORD(k);
                    n = xn = 1;
                }
            }
        }
    }
    return base + rd4(e, root + o);
}
DWORD w32_res_size(DWORD id)
{
    struct w32env FAR *e;
    DWORD n;
    return data(id, &e, &n, 0) ? n : 0;
}
int w32_res_read(DWORD id, DWORD off, WORD sel, WORD n)
{
    struct w32env FAR *e;
    DWORD len, a = data(id, &e, &len, 0);
    if (!a || off + n > len)
        return 1;
    w32_cpy(e->dsel, a + off, MKFP(sel, 0), n, 0);
    return 0;
}

/* ---- Umsetzen: an Ort und Stelle, die Win16-Fassung ist nie laenger ------- */
struct cur { BYTE FAR *b; WORD s, d; };         /* Lesen, Schreiben       */
#define W(c)    (*(WORD FAR *)((c)->b + (c)->s))
static void ustr(struct cur FAR *c)
{
    WORD w;
    do {
        w = W(c);
        c->s += 2;
        c->b[c->d++] = w ? uc(w) : 0;
    } while (w);
}
/* Text, FFFFh + Nummer oder 0 (leer) */
static void uord(struct cur FAR *c, int cls)
{
    WORD v;
    if (W(c) != 0xFFFF) {
        ustr(c);
        return;
    }
    c->s += 2;
    v = W(c);
    c->s += 2;
    if (cls && v >= 0x80 && v < 0x86) {
        c->b[c->d++] = (BYTE)v;         /* BUTTON, EDIT ...               */
        return;
    }
    c->b[c->d++] = 0xFF;
    *(WORD FAR *)(c->b + c->d) = v;
    c->d += 2;
}
static void menu_cv(BYTE FAR *b, WORD len)
{
    struct cur c;
    WORD fl;
    c.b = b;
    if (*(WORD FAR *)b)                 /* MENUEX: kennt Win32s nicht     */
        return;
    c.s = 4 + *(WORD FAR *)(b + 2);
    *(WORD FAR *)(b + 2) = 0;
    for (c.d = 4; c.s + 4 <= len; ) {
        fl = W(&c);
        c.s += 2;
        *(WORD FAR *)(b + c.d) = fl;
        c.d += 2;
        if (!(fl & MF_POPUP)) {
            WORD id = W(&c);
            *(WORD FAR *)(b + c.d) = id;
            c.s += 2;
            c.d += 2;
        }
        ustr(&c);
    }
}
static void dlg_cv(BYTE FAR *b, WORD len)
{
    struct cur c;
    DWORD st = *(DWORD FAR *)b;
    WORD n = *(WORD FAR *)(b + 8), i, k, r[5];
    c.b = b;
    b[4] = (BYTE)n;
    for (i = 0; i < 8; i++)
        b[5 + i] = b[10 + i];
    c.s = 18;
    c.d = 13;
    uord(&c, 0);                        /* Menue                          */
    uord(&c, 0);                        /* Klasse                         */
    ustr(&c);
    if (st & 0x40) {                    /* DS_SETFONT                     */
        k = W(&c);
        *(WORD FAR *)(b + c.d) = k;
        c.s += 2;
        c.d += 2;
        ustr(&c);
    }
    for (; n && c.s + 18 <= len; n--) {
        c.s = (c.s + 3) & ~3;
        st = *(DWORD FAR *)(b + c.s);
        for (i = 0; i < 5; i++)
            r[i] = *(WORD FAR *)(b + c.s + 8 + 2 * i);
        c.s += 18;
        for (i = 0; i < 5; i++, c.d += 2)
            *(WORD FAR *)(b + c.d) = r[i];
        *(DWORD FAR *)(b + c.d) = st;
        c.d += 4;
        uord(&c, 1);
        uord(&c, 0);
        k = W(&c);                      /* Zusatzdaten entfallen: im      */
        c.s += 2 + k;                   /* 16-Bit-Format zu kurz (Byte)   */
        b[c.d++] = 0;
    }
}
static void str_cv(BYTE FAR *b, WORD len)
{
    WORD s = 0, d = 0, k, i;
    for (k = 0; k < 16 && s + 2 <= len; k++) {
        WORD n = *(WORD FAR *)(b + s);
        s += 2;
        b[d++] = (BYTE)(n > 255 ? 255 : n);
        for (i = 0; i < n; i++, s += 2)
            if (i < 255)
                b[d++] = uc(*(WORD FAR *)(b + s));
    }
}
static void acc_cv(BYTE FAR *b, WORD len)
{
    WORD s, d = 0, fl, k, id;
    for (s = 0; s + 8 <= len; s += 8) {
        fl = *(WORD FAR *)(b + s);
        k = *(WORD FAR *)(b + s + 2);
        id = *(WORD FAR *)(b + s + 4);
        b[d] = (BYTE)fl;
        *(WORD FAR *)(b + d + 1) = k;
        *(WORD FAR *)(b + d + 3) = id;
        d += 5;
        if (fl & 0x80)
            break;
    }
}

WORD w32_res_load(DWORD id)
{
    struct w32env FAR *e;
    DWORD len, a;
    WORD typ, sel;
    BYTE FAR *b;
    a = data(id, &e, &len, &typ);
    if (!a || !len || len > 0xFFE0UL || !(sel = seg_new((WORD)len + 16)))
        return 0;
    b = MKFP(sel, 0);
    fmemset(b + (WORD)len, 0, 16);
    w32_cpy(e->dsel, a, b, (WORD)len, 0);
    switch (typ) {
    case 4: menu_cv(b, (WORD)len); break;
    case 5: dlg_cv(b, (WORD)len); break;
    case 6: str_cv(b, (WORD)len); break;
    case 9: acc_cv(b, (WORD)len); break;
    }
    return sel;
}

/* Vorlage im Speicher des Programms (DialogBoxIndirect, LoadMenuIndirect):
   die Laenge steht nirgends, daher erst durchlesen - dahinter kann die
   Seite fehlen */
static WORD rd2(DWORD off)
{
    WORD v;
    GET(off, &v, 2);
    return v;
}
static DWORD skip(DWORD o)              /* Text oder FFFFh + Nummer       */
{
    if (rd2(o) == 0xFFFF)
        return o + 4;
    while (rd2(o))
        o += 2;
    return o + 2;
}
static WORD take(DWORD off, DWORD end)
{
    DWORD n = end - off;
    WORD sel;
    if (n > 0xFFE0UL || !(sel = seg_new((WORD)n + 16)))
        return 0;
    fmemset(MKFP(sel, (WORD)n), 0, 16);
    GET(off, MKFP(sel, 0), (WORD)n);
    return sel;
}
WORD w32_dlg16(DWORD off)
{
    DWORD o = skip(skip(skip(off + 18)));
    WORD n = rd2(off + 8), sel;
    if (rd2(off) & 0x40)                /* DS_SETFONT                     */
        o = skip(o + 2);
    for (; n; n--) {
        o = skip(skip(((o + 3) & ~3UL) + 18));
        o += 2 + rd2(o);
    }
    if ((sel = take(off, o)) != 0)
        dlg_cv(MKFP(sel, 0), (WORD)(o - off));
    return sel;
}
static DWORD menu_end(DWORD o)
{
    WORD fl;
    do {
        fl = rd2(o);
        o = skip(o + (fl & MF_POPUP ? 2 : 4));
        if (fl & MF_POPUP)
            o = menu_end(o);
    } while (!(fl & MF_END));
    return o;
}
WORD w32_menu16(DWORD off)
{
    DWORD o = menu_end(off + 4 + rd2(off + 2));
    WORD sel = take(off, o);
    if (sel)
        menu_cv(MKFP(sel, 0), (WORD)(o - off));
    return sel;
}

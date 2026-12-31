/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: erweiterte Metadateien (EMF; docs/WIN32S.md "Stand C4"). Ein
 * Griff ist die Adresse einer Kopie im Speicher. Aufzeichnen kann die
 * 16-Bit-GDI nur Saetze von Windows-Metadateien (gui/g16x.c, W32Path); beim
 * Schliessen macht gdiwmf.c daraus EMF-Saetze, so dass auch andere Programme
 * das Bild lesen. Was es in Windows-Metadateien nicht gibt (Kurven, Pfade,
 * Kommentare), haengt emf_roh als fertigen Satz an. Aus SetWinMetaFileBits
 * bleibt die Windows-Metadatei zusaetzlich als Kommentar "WMFC" erhalten;
 * abgespielt wird Satz fuer Satz (emf_play). Satzaufbau nach der veroeffentlichten Beschreibung (wingdi.h, MS-EMF).
 * Eigener Code.
 */
#include "w32gdi.h"

struct emf { struct emf *next; u32 size; };     /* dahinter die Bits      */
static struct emf *list;
#define BITS(h) ((u8 *)(h))
static struct emf *find(HENHMETAFILE h)
{
    struct emf *e;
    for (e = list; e && (void *)(e + 1) != (void *)h; e = e->next)
        ;
    if (!e)
        SetLastError(ERROR_INVALID_HANDLE);
    return e;
}
static HENHMETAFILE neu(u32 n)
{
    struct emf *e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*e) + n);
    if (!e)
        return 0;
    e->size = n;
    e->next = list;
    list = e;
    return (HENHMETAFILE)(e + 1);
}
OL HENHMETAFILE WINAPI SetEnhMetaFileBits(UINT n, const BYTE *p)
{
    const ENHMETAHEADER *q = (const ENHMETAHEADER *)p;
    HENHMETAFILE h;
    if (n < 88 || q->iType != EMR_HEADER || q->dSignature != ENHMETA_SIGNATURE || q->nBytes > n) {
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }
    if ((h = neu(q->nBytes)) != 0)
        CopyMemory(BITS(h), p, q->nBytes);
    return h;
}
OL BOOL WINAPI DeleteEnhMetaFile(HENHMETAFILE h)
{
    struct emf *e = h ? find(h) : 0, **p;
    if (!e)
        return FALSE;
    for (p = &list; *p != e; p = &(*p)->next)
        ;
    *p = e->next;
    return HeapFree(GetProcessHeap(), 0, e);
}
OL UINT WINAPI GetEnhMetaFileBits(HENHMETAFILE h, UINT n, LPBYTE p)
{
    struct emf *e = find(h);
    if (!e)
        return 0;
    if (!p)
        return e->size;
    if (n < e->size)
        return 0;
    CopyMemory(p, BITS(h), e->size);
    return e->size;
}
OL UINT WINAPI GetEnhMetaFileHeader(HENHMETAFILE h, UINT n, LPENHMETAHEADER p)
{
    struct emf *e = find(h);
    u32 k;
    if (!e)
        return 0;
    k = ((ENHMETAHEADER *)BITS(h))->nSize;
    if (k > e->size)
        k = e->size;
    if (k > sizeof(ENHMETAHEADER))
        k = sizeof(ENHMETAHEADER);
    if (!p)
        return k;
    if (n > k)
        n = k;
    CopyMemory(p, BITS(h), n);
    return n;
}
OL UINT WINAPI GetEnhMetaFileDescriptionA(HENHMETAFILE h, UINT n, LPSTR p)
{
    ENHMETAHEADER *q = (ENHMETAHEADER *)BITS(h);
    struct emf *e = find(h);
    if (!e || !q->nDescription || q->offDescription + q->nDescription * 2 > e->size)
        return 0;
    if (!p)
        return q->nDescription;
    return w2a((LPCWSTR)(BITS(h) + q->offDescription), q->nDescription, p, n);
}
/* Palette steht hinter dem Schlusssatz */
OL UINT WINAPI GetEnhMetaFilePaletteEntries(HENHMETAFILE h, UINT n, LPPALETTEENTRY p)
{
    struct emf *e = find(h);
    ENHMETAHEADER *q = (ENHMETAHEADER *)BITS(h);
    EMREOF *z;
    u32 last;
    if (!e || !q->nPalEntries)
        return 0;
    if (!p)
        return q->nPalEntries;
    last = *(u32 *)(BITS(h) + e->size - 4);
    if (last < 20 || last > e->size)
        return 0;
    z = (EMREOF *)(BITS(h) + e->size - last);
    if (n > z->nPalEntries)
        n = z->nPalEntries;
    if (z->offPalEntries + n * 4 > last)
        return 0;
    CopyMemory(p, (u8 *)z + z->offPalEntries, n * 4);
    return n;
}
static BOOL save(HENHMETAFILE h, LPCSTR f)
{
    HANDLE o = CreateFileA(f, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    DWORD k;
    BOOL ok;
    if (o == INVALID_HANDLE_VALUE)
        return FALSE;
    ok = WriteFile(o, BITS(h), ((struct emf *)h - 1)->size, &k, 0) && k == ((struct emf *)h - 1)->size;
    CloseHandle(o);
    return ok;
}
OL HENHMETAFILE WINAPI GetEnhMetaFileA(LPCSTR f)
{
    HANDLE i = CreateFileA(f, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    HENHMETAFILE h = 0;
    DWORD n, k;
    void *p;
    if (i == INVALID_HANDLE_VALUE)
        return 0;
    n = GetFileSize(i, 0);
    if (n >= 88 && (p = HeapAlloc(GetProcessHeap(), 0, n)) != 0) {
        if (ReadFile(i, p, n, &k, 0) && k == n)
            h = SetEnhMetaFileBits(n, p);
        HeapFree(GetProcessHeap(), 0, p);
    }
    CloseHandle(i);
    return h;
}
OL HENHMETAFILE WINAPI CopyEnhMetaFileA(HENHMETAFILE h, LPCSTR f)
{
    struct emf *e = find(h);
    HENHMETAFILE n;
    if (!e || !(n = neu(e->size)))
        return 0;
    CopyMemory(BITS(n), BITS(h), e->size);
    if (f && !save(n, f)) {
        DeleteEnhMetaFile(n);
        return 0;
    }
    return n;
}

/* ---- aus einer Windows-Metadatei ------------------------------------------------- */
#define WMFC 0x43464D57UL
struct wmfc { u32 type, size, data, id, kind, vers, sum, flags, n, all, len; }; /* dahinter die Metadatei */
/* w: Windows-Metadatei; roh: samt Kopf, bleibt als Kommentar erhalten, sonst
   nur die Saetze aus eigener Aufzeichnung */
static HENHMETAFILE wrap(const u8 *w, u32 n, HDC ref, const RECT *frame, LPCSTR desc, BOOL roh)
{
    HDC dc = ref ? ref : GetDC(0);
    u32 dn = 0, hs, cs = sizeof(struct wmfc) + ((n + 3) & ~3UL), i;
    ENHMETAHEADER *q;
    struct wmfc *c;
    HENHMETAFILE h;
    u32 rn, nz, nh;
    u8 *r;
    if (desc) {                         /* "Programm\0Bild\0\0"           */
        while (desc[dn] || desc[dn + 1])
            dn++;
        dn += 2;
    }
    hs = sizeof(*q) + ((dn * 2 + 3) & ~3UL);
    if (!roh)
        cs = 0;
    r = wmf2emf(w, n, roh, frame, dc, &rn, &nz, &nh);
    if ((h = r ? neu(hs + cs + rn) : 0) != 0) {
        q = (ENHMETAHEADER *)BITS(h);
        q->iType = EMR_HEADER;
        q->nSize = hs;
        q->rclFrame = *(const RECTL *)frame;
        q->dSignature = ENHMETA_SIGNATURE;
        q->nVersion = 0x10000;
        q->nBytes = hs + cs + rn;
        q->nRecords = nz + 1 + (cs != 0);
        q->nHandles = (WORD)nh;
        q->szlDevice.cx = GetDeviceCaps(dc, HORZRES);
        q->szlDevice.cy = GetDeviceCaps(dc, VERTRES);
        q->szlMillimeters.cx = GetDeviceCaps(dc, HORZSIZE);
        q->szlMillimeters.cy = GetDeviceCaps(dc, VERTSIZE);
        q->rclBounds.left = MulDiv(frame->left, q->szlDevice.cx, q->szlMillimeters.cx * 100);
        q->rclBounds.right = MulDiv(frame->right, q->szlDevice.cx, q->szlMillimeters.cx * 100);
        q->rclBounds.top = MulDiv(frame->top, q->szlDevice.cy, q->szlMillimeters.cy * 100);
        q->rclBounds.bottom = MulDiv(frame->bottom, q->szlDevice.cy, q->szlMillimeters.cy * 100);
        if (dn) {
            q->nDescription = dn;
            q->offDescription = sizeof(*q);
            MultiByteToWideChar(CP_ACP, 0, desc, dn, (LPWSTR)(q + 1), dn);
        }
        if (cs) {
            c = (struct wmfc *)(BITS(h) + hs);
            c->type = EMR_GDICOMMENT;
            c->size = cs;
            c->data = cs - 12;
            c->id = WMFC;
            c->kind = 1;
            c->vers = 0x300;
            c->n = 1;
            c->all = c->len = n;
            CopyMemory(c + 1, w, n);
            for (i = 0; i + 1 < cs; i += 2)
                c->sum += *(u16 *)((u8 *)c + i);
        }
        CopyMemory(BITS(h) + hs + cs, r, rn);
    }
    if (r)
        HeapFree(GetProcessHeap(), 0, r);
    if (!ref)
        ReleaseDC(0, dc);
    return h;
}
static const u8 *inner(HENHMETAFILE h, u32 *n)  /* eingebettete WMF       */
{
    struct emf *e = find(h);
    const struct wmfc *c;
    if (!e)
        return 0;
    c = (const struct wmfc *)(BITS(h) + ((ENHMETAHEADER *)BITS(h))->nSize);
    if ((u8 *)(c + 1) > BITS(h) + e->size || c->type != EMR_GDICOMMENT || c->id != WMFC || c->kind != 1 ||
        c->n != 1 || (u8 *)(c + 1) + c->len > BITS(h) + e->size)
        return 0;
    *n = c->len;
    return (const u8 *)(c + 1);
}
OL HENHMETAFILE WINAPI SetWinMetaFileBits(UINT n, const BYTE *p, HDC ref, const METAFILEPICT *m)
{
    RECT f;
    if (!p || n < 18) {
        SetLastError(ERROR_INVALID_DATA);
        return 0;
    }
    SetRect(&f, 0, 0, 0, 0);
    if (m && m->xExt > 0 && m->yExt > 0) {
        u32 k = m->mm == MM_LOMETRIC ? 10 : m->mm == MM_HIMETRIC ? 1 : 0;
        f.right = k ? m->xExt * k : m->mm == MM_LOENGLISH ? MulDiv(m->xExt, 254, 10) :
                  m->mm == MM_HIENGLISH ? MulDiv(m->xExt, 254, 100) :
                  m->mm == MM_TWIPS ? MulDiv(m->xExt, 254, 144) : m->xExt;
        f.bottom = k ? m->yExt * k : m->mm == MM_LOENGLISH ? MulDiv(m->yExt, 254, 10) :
                   m->mm == MM_HIENGLISH ? MulDiv(m->yExt, 254, 100) :
                   m->mm == MM_TWIPS ? MulDiv(m->yExt, 254, 144) : m->yExt;
    } else {                            /* ohne Angabe: der Bildschirm    */
        HDC dc = ref ? ref : GetDC(0);
        f.right = GetDeviceCaps(dc, HORZSIZE) * 100;
        f.bottom = GetDeviceCaps(dc, VERTSIZE) * 100;
        if (!ref)
            ReleaseDC(0, dc);
    }
    return wrap(p, n, ref, &f, 0, TRUE);
}

/* ---- aufzeichnen --------------------------------------------------------------------- */
static struct rec { struct rec *next; HDC dc; int own; RECT f; char *desc, file[MAX_PATH]; } *recs;
OL HDC WINAPI CreateEnhMetaFileA(HDC ref, LPCSTR file, const RECT *f, LPCSTR desc)
{
    struct rec *r = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*r));
    HDC d = ref ? ref : GetDC(0);
    u32 n = 0;
    if (!r)
        return 0;
    if (f)
        r->f = *f;
    else {
        r->own = 1;                     /* Rahmen steht erst am Ende fest */
        r->f.right = GetDeviceCaps(d, HORZSIZE) * 100;
        r->f.bottom = GetDeviceCaps(d, VERTSIZE) * 100;
    }
    if (file)
        lstrcpynA(r->file, file, MAX_PATH);
    if (desc) {
        while (desc[n] || desc[n + 1])
            n++;
        if ((r->desc = HeapAlloc(GetProcessHeap(), 0, n + 2)) != 0)
            CopyMemory(r->desc, desc, n + 2);
    }
    if ((r->dc = CreateMetaFileA(0)) != 0 && w32path(r->dc, 4, 0)) {
        r->next = recs;
        recs = r;
    } else {
        if (r->dc)
            DeleteMetaFile(CloseMetaFile(r->dc));
        if (r->desc)
            HeapFree(GetProcessHeap(), 0, r->desc);
        HeapFree(GetProcessHeap(), 0, r);
        r = 0;
    }
    if (!ref)
        ReleaseDC(0, d);
    return r ? r->dc : 0;
}
BOOL emf_dc(HDC dc)
{
    struct rec *r = recs;
    while (r && r->dc != dc)
        r = r->next;
    return r != 0;
}
/* fertigen Satz anhaengen: Kopf h (nh Worte zu 32 Bit), dahinter nd Byte */
BOOL emf_roh(HDC dc, u32 type, const u32 *h, u32 nh, const void *d, u32 nd)
{
    u32 n = 8 + nh * 4 + ((nd + 3) & ~3UL);
    u16 *b;
    BOOL ok;
    if (!emf_dc(dc) || n > 0xE000 || !(b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n + 4)))
        return FALSE;
    b[0] = (u16)(n / 2);
    *(u32 *)(b + 1) = type;
    *(u32 *)(b + 3) = n;
    CopyMemory(b + 5, h, nh * 4);
    CopyMemory(b + 5 + nh * 2, d, nd);
    ok = w32path(dc, 7, b) != 0;
    HeapFree(GetProcessHeap(), 0, b);
    return ok;
}
/* Bereich, den die Aufzeichnung beruehrt, in Bildpunkten des Bildschirms:
   einmal auf Weiss und einmal auf Schwarz abspielen, was sich aendert,
   gehoert dazu */
static BOOL emf_play(HDC dc, HENHMETAFILE h, const RECT *r, ENHMFENUMPROC f, LPARAM l);
static BOOL grenzen(HENHMETAFILE m, int w, int h, RECT *o)
{
    HDC dc = CreateCompatibleDC(0);
    HBITMAP b = CreateBitmap(w, h, 1, 1, 0), alt;
    int zb = ((w + 15) >> 4) * 2, i, x, y, k;
    u8 *p = HeapAlloc(GetProcessHeap(), 0, zb * h);
    BOOL ok = FALSE;
    RECT g;
    if (dc && b && p) {
        alt = SelectObject(dc, b);
        for (i = 0; i < 2; i++) {
            u8 leer = i ? 0 : 0xFF;
            PatBlt(dc, 0, 0, w, h, i ? BLACKNESS : WHITENESS);
            SetRect(&g, 0, 0, w, h);
            emf_play(dc, m, &g, 0, 0);
            GetBitmapBits(b, zb * h, p);
            for (y = 0; y < h; y++)
                for (x = 0; x < w; x += 8) {
                    u8 q = p[y * zb + (x >> 3)] ^ leer;
                    if (!q)
                        continue;
                    for (k = 0; k < 8 && x + k < w; k++)
                        if (q & 0x80 >> k) {
                            if (!ok)
                                SetRect(o, x + k, y, x + k, y);
                            ok = TRUE;
                            if (x + k < o->left) o->left = x + k;
                            if (x + k > o->right) o->right = x + k;
                            if (y < o->top) o->top = y;
                            if (y > o->bottom) o->bottom = y;
                        }
                }
        }
        SelectObject(dc, alt);
    }
    if (p)
        HeapFree(GetProcessHeap(), 0, p);
    if (b)
        DeleteObject(b);
    if (dc)
        DeleteDC(dc);
    return ok;
}
OL HENHMETAFILE WINAPI CloseEnhMetaFile(HDC dc)
{
    struct rec **p, *r;
    HENHMETAFILE h = 0;
    u32 n = 0, k;
    u8 *b = 0, *c;
    for (p = &recs; (r = *p) != 0 && r->dc != dc; p = &r->next)
        ;
    if (!r)
        return 0;
    for (;;) {                          /* Bloecke zu 64 KB               */
        c = HeapAlloc(GetProcessHeap(), 0, n + 0x10000);
        if (c && b)
            CopyMemory(c, b, n);
        if (b)
            HeapFree(GetProcessHeap(), 0, b);
        if (!(b = c) || !(k = w32path(dc, 5, b + n)))
            break;
        n += (k & 0xFFFF) * 2;
    }
    w32path(dc, 6, 0);
    *p = r->next;
    if (b) {
        HDC s = GetDC(0);
        int w = GetDeviceCaps(s, HORZRES), hh = GetDeviceCaps(s, VERTRES);
        int mw = GetDeviceCaps(s, HORZSIZE) * 100, mh = GetDeviceCaps(s, VERTSIZE) * 100;
        RECT g;
        ReleaseDC(0, s);
        SetRect(&g, 0, 0, mw, mh);      /* erst das ganze Geraet          */
        if ((h = wrap(b, n, 0, &g, r->desc, FALSE)) != 0) {
            ENHMETAHEADER *q = (ENHMETAHEADER *)BITS(h);
            if (!grenzen(h, w, hh, &g))
                SetRect(&g, 0, 0, -1, -1);
            q->rclBounds = *(RECTL *)&g;
            if (r->own)
                SetRect(&r->f, MulDiv(g.left, mw, w), MulDiv(g.top, mh, hh), MulDiv(g.right, mw, w), MulDiv(g.bottom, mh, hh));
            q->rclFrame = *(RECTL *)&r->f;
        }
        HeapFree(GetProcessHeap(), 0, b);
    }
    if (h && r->file[0])
        save(h, r->file);
    if (r->desc)
        HeapFree(GetProcessHeap(), 0, r->desc);
    HeapFree(GetProcessHeap(), 0, r);
    return h;
}
OL BOOL WINAPI GdiComment(HDC dc, UINT n, const BYTE *p)
{
    u32 k = n;
    return emf_roh(dc, EMR_GDICOMMENT, &k, 1, p, n);
}

/* ---- abspielen: Koordinaten rechnet emf_play selbst um, das Ziel behaelt seine ----------
   Welt -> Seite -> Bildpunkte des Bezugsgeraets -> Rechteck im Ziel */
struct st {
    int mode, wox, woy, wex, wey, vox, voy, vex, vey;
    double m11, m12, m21, m22, dx, dy;
};
struct play {
    HDC dc;
    HANDLETABLE *ht;
    u32 nh;
    double ax, bx, ay, by;              /* Bildpunkte -> Ziel             */
    struct st s, sv[16];
    int nsv, base;
    int pw, ph, mw, mh;                 /* Geraet: Punkte, Millimeter     */
};
static double abl(double d) { return d < 0 ? -d : d; }
static int rnd(double d)
{
    if (d > 32767)
        return 32767;
    if (d < -32768)
        return -32768;
    return (int)(d + 32768.5) - 32768;
}
static void tr(const struct play *p, double x, double y, POINT *o)
{
    const struct st *s = &p->s;
    double u = x * s->m11 + y * s->m21 + s->dx, v = x * s->m12 + y * s->m22 + s->dy;
    u = (u - s->wox) * s->vex / s->wex + s->vox;
    v = (v - s->woy) * s->vey / s->wey + s->voy;
    o->x = rnd(u * p->ax + p->bx);
    o->y = rnd(v * p->ay + p->by);
}
static int lenx(const struct play *p, double w)
{
    return rnd(w * abl(p->s.m11) * abl((double)p->s.vex / p->s.wex) * abl(p->ax));
}
static int leny(const struct play *p, double h)
{
    return rnd(h * abl(p->s.m22) * abl((double)p->s.vey / p->s.wey) * abl(p->ay));
}
static void box(const struct play *p, const RECTL *r, RECT *o)
{
    tr(p, r->left, r->top, (POINT *)&o->left);
    tr(p, r->right, r->bottom, (POINT *)&o->right);
    if (o->left > o->right) { int t = o->left; o->left = o->right; o->right = t; }
    if (o->top > o->bottom) { int t = o->top; o->top = o->bottom; o->bottom = t; }
}
/* Figuren: im Satz gehoert die Ecke rechts unten dazu, in o nicht mehr
   (wie Rectangle es will) */
static void figur(const struct play *p, const RECTL *r, RECT *o)
{
    RECTL q = *r;
    q.right++;
    q.bottom++;
    box(p, &q, o);
}
static void mapmode(struct play *p)     /* feste Massstaebe               */
{
    struct st *s = &p->s;
    int w = 0;
    switch (s->mode) {
    case MM_TEXT: s->wex = s->wey = s->vex = s->vey = 1; return;
    case MM_LOMETRIC: w = 10; break;
    case MM_HIMETRIC: w = 100; break;
    case MM_LOENGLISH: case MM_HIENGLISH: case MM_TWIPS: break;
    default: return;
    }
    s->wex = w ? p->mw * w : MulDiv(p->mw, s->mode == MM_LOENGLISH ? 1000 : s->mode == MM_HIENGLISH ? 10000 : 14400, 254);
    s->wey = w ? p->mh * w : MulDiv(p->mh, s->mode == MM_LOENGLISH ? 1000 : s->mode == MM_HIENGLISH ? 10000 : 14400, 254);
    s->vex = p->pw;
    s->vey = -p->ph;
    if (!s->wex) s->wex = 1;
    if (!s->wey) s->wey = 1;
}
static void iso(struct st *s)           /* MM_ISOTROPIC: beide gleich     */
{
    double x, y;
    if (s->mode != MM_ISOTROPIC)
        return;
    x = abl((double)s->vex / s->wex);
    y = abl((double)s->vey / s->wey);
    if (x > y && x)
        s->vex = rnd(s->vex * y / x);
    else if (y)
        s->vey = rnd(s->vey * x / y);
    if (!s->vex) s->vex = 1;
    if (!s->vey) s->vey = 1;
}
/* Punktfolge umrechnen; w: 16-Bit-Punkte */
static POINT *pts(const struct play *p, const void *q, u32 n, BOOL w, BOOL cur)
{
    POINT *o = HeapAlloc(GetProcessHeap(), 0, (n + 1) * sizeof(POINT));
    u32 i, k = 0;
    if (!o)
        return 0;
    if (cur)
        GetCurrentPositionEx(p->dc, &o[k++]);
    for (i = 0; i < n; i++, k++)
        if (w)
            tr(p, ((const POINTS *)q)[i].x, ((const POINTS *)q)[i].y, &o[k]);
        else
            tr(p, ((const POINTL *)q)[i].x, ((const POINTL *)q)[i].y, &o[k]);
    return o;
}
static void poly(const struct play *p, u32 type, u32 n, const void *q, BOOL w)
{
    POINT *o = pts(p, q, n, w, FALSE);
    if (!o)
        return;
    switch (type) {
    case EMR_POLYBEZIER: PolyBezier(p->dc, o, n); break;
    case EMR_POLYGON: Polygon(p->dc, o, n); break;
    case EMR_POLYLINE: Polyline(p->dc, o, n); break;
    case EMR_POLYBEZIERTO: PolyBezierTo(p->dc, o, n); break;
    case EMR_POLYLINETO: PolylineTo(p->dc, o, n); break;
    }
    HeapFree(GetProcessHeap(), 0, o);
}
static void put(struct play *p, u32 i, HGDIOBJ h)
{
    if (i < p->nh) {
        if (p->ht->objectHandle[i])
            DeleteObject(p->ht->objectHandle[i]);
        p->ht->objectHandle[i] = h;
    } else if (h)
        DeleteObject(h);
}
static void text(struct play *p, const ENHMETARECORD *r, u32 size, BOOL wide)
{
    const EMREXTTEXTOUTA *t = (const EMREXTTEXTOUTA *)r;
    const EMRTEXT *e = &t->emrtext;
    POINT at;
    RECT c;
    char b[512];
    int dx[512], n = e->nChars > 512 ? 512 : e->nChars, i;
    const u32 *d;
    if (e->offString + n * (wide ? 2 : 1) > size)
        return;
    tr(p, e->ptlReference.x, e->ptlReference.y, &at);
    if (wide)
        n = w2a((LPCWSTR)((u8 *)r + e->offString), n, b, sizeof(b));
    else
        CopyMemory(b, (u8 *)r + e->offString, n);
    d = e->offDx && e->offDx + n * 4 <= size ? (const u32 *)((u8 *)r + e->offDx) : 0;
    for (i = 0; d && i < n; i++)
        dx[i] = lenx(p, (double)(long)d[i]);
    if (e->fOptions & (ETO_OPAQUE | ETO_CLIPPED))
        box(p, &e->rcl, &c);
    ExtTextOutA(p->dc, at.x, at.y, e->fOptions & (ETO_OPAQUE | ETO_CLIPPED), e->fOptions & (ETO_OPAQUE | ETO_CLIPPED) ? &c : 0,
                b, n, d ? dx : 0);
}
static HFONT font(const struct play *p, const LOGFONTW *w)
{
    LOGFONTA f;
    CopyMemory(&f, w, 28);              /* bis lfFaceName gleich          */
    f.lfFaceName[31] = 0;
    w2a(w->lfFaceName, 32, f.lfFaceName, 32);
    f.lfHeight = (w->lfHeight < 0 ? -1 : 1) * leny(p, abl((double)w->lfHeight));
    f.lfWidth = lenx(p, abl((double)w->lfWidth));
    return CreateFontIndirectA(&f);
}
static HPEN pen(const struct play *p, u32 st, u32 w, COLORREF c)
{
    if ((st & PS_STYLE_MASK) > PS_INSIDEFRAME)
        st = PS_SOLID;
    return CreatePen(st & PS_STYLE_MASK, w > 1 ? lenx(p, (double)(long)w) : w, c);
}
static void one(struct play *p, const ENHMETARECORD *r)
{
    const u32 *d = r->dParm;
    const long *l = (const long *)d;
    struct st *s = &p->s;
    HDC dc = p->dc;
    RECT c;
    POINT a, b;
    u32 i, n;
#define NEED(k) if (r->nSize < 8 + (k) * 4) break
    switch (r->iType) {
    case EMR_POLYBEZIER: case EMR_POLYGON: case EMR_POLYLINE: case EMR_POLYBEZIERTO: case EMR_POLYLINETO:
        if (r->nSize >= 28 && d[4] <= (r->nSize - 28) / 8)
            poly(p, r->iType, d[4], d + 5, FALSE);
        break;
    case EMR_POLYBEZIER16: case EMR_POLYGON16: case EMR_POLYLINE16: case EMR_POLYBEZIERTO16: case EMR_POLYLINETO16:
        if (r->nSize >= 28 && d[4] <= (r->nSize - 28) / 4)
            poly(p, r->iType - EMR_POLYBEZIER16 + EMR_POLYBEZIER, d[4], d + 5, TRUE);
        break;
    case EMR_POLYPOLYLINE: case EMR_POLYPOLYGON: case EMR_POLYPOLYLINE16: case EMR_POLYPOLYGON16: {
        BOOL w = r->iType >= EMR_POLYPOLYLINE16;
        const u8 *q;
        POINT *o;
        NEED(6);
        n = d[4];
        if (n > r->nSize / 4 || d[5] > r->nSize / 4 || 32 + n * 4 + d[5] * (w ? 4 : 8) > r->nSize)
            break;
        q = (const u8 *)(d + 6 + n);
        if (r->iType == EMR_POLYPOLYGON || r->iType == EMR_POLYPOLYGON16) {
            if ((o = pts(p, q, d[5], w, FALSE)) != 0) {
                PolyPolygon(dc, o, (const INT *)(d + 6), n);
                HeapFree(GetProcessHeap(), 0, o);
            }
        } else
            for (i = 0; i < n; i++) {
                poly(p, EMR_POLYLINE, d[6 + i], q, w);
                q += d[6 + i] * (w ? 4 : 8);
            }
        break; }
    case EMR_SETWINDOWEXTEX: NEED(2);
        if ((s->mode == MM_ANISOTROPIC || s->mode == MM_ISOTROPIC) && d[0] && d[1])
            s->wex = d[0], s->wey = d[1], iso(s);
        break;
    case EMR_SETWINDOWORGEX: NEED(2); s->wox = d[0]; s->woy = d[1]; break;
    case EMR_SETVIEWPORTEXTEX: NEED(2);
        if ((s->mode == MM_ANISOTROPIC || s->mode == MM_ISOTROPIC) && d[0] && d[1])
            s->vex = d[0], s->vey = d[1], iso(s);
        break;
    case EMR_SETVIEWPORTORGEX: NEED(2); s->vox = d[0]; s->voy = d[1]; break;
    case EMR_SCALEVIEWPORTEXTEX: NEED(4);
        if (s->mode >= MM_ISOTROPIC && l[0] && l[1] && l[2] && l[3])
            s->vex = MulDiv(s->vex, l[0], l[1]), s->vey = MulDiv(s->vey, l[2], l[3]), iso(s);
        break;
    case EMR_SCALEWINDOWEXTEX: NEED(4);
        if (s->mode >= MM_ISOTROPIC && l[0] && l[1] && l[2] && l[3])
            s->wex = MulDiv(s->wex, l[0], l[1]), s->wey = MulDiv(s->wey, l[2], l[3]), iso(s);
        break;
    case EMR_SETMAPMODE: NEED(1);
        if (s->mode != (int)d[0]) {
            s->mode = d[0];
            if (s->mode == MM_ISOTROPIC)
                s->wex = p->mw * 10, s->wey = p->mh * 10, s->vex = p->pw, s->vey = -p->ph;
            mapmode(p);
        }
        break;
    case EMR_SETWORLDTRANSFORM: NEED(6);
        s->m11 = ((FLOAT *)d)[0]; s->m12 = ((FLOAT *)d)[1]; s->m21 = ((FLOAT *)d)[2];
        s->m22 = ((FLOAT *)d)[3]; s->dx = ((FLOAT *)d)[4]; s->dy = ((FLOAT *)d)[5];
        break;
    case EMR_MODIFYWORLDTRANSFORM: {
        const FLOAT *f = (const FLOAT *)d;
        struct st o = *s;
        NEED(7);
        if (d[6] == MWT_IDENTITY) {
            s->m11 = s->m22 = 1;
            s->m12 = s->m21 = s->dx = s->dy = 0;
        } else if (d[6] == MWT_LEFTMULTIPLY) {  /* neu mal alt            */
            s->m11 = f[0] * o.m11 + f[1] * o.m21; s->m12 = f[0] * o.m12 + f[1] * o.m22;
            s->m21 = f[2] * o.m11 + f[3] * o.m21; s->m22 = f[2] * o.m12 + f[3] * o.m22;
            s->dx = f[4] * o.m11 + f[5] * o.m21 + o.dx; s->dy = f[4] * o.m12 + f[5] * o.m22 + o.dy;
        } else {
            s->m11 = o.m11 * f[0] + o.m12 * f[2]; s->m12 = o.m11 * f[1] + o.m12 * f[3];
            s->m21 = o.m21 * f[0] + o.m22 * f[2]; s->m22 = o.m21 * f[1] + o.m22 * f[3];
            s->dx = o.dx * f[0] + o.dy * f[2] + f[4]; s->dy = o.dx * f[1] + o.dy * f[3] + f[5];
        }
        break; }
    case EMR_SAVEDC:
        if (p->nsv < 16 && SaveDC(dc))
            p->sv[p->nsv++] = *s;
        break;
    case EMR_RESTOREDC: NEED(1);
        i = l[0] < 0 ? p->nsv + l[0] : l[0] - 1;
        if ((int)i >= 0 && (int)i < p->nsv) {
            RestoreDC(dc, (int)i - p->nsv);
            p->nsv = i;
            *s = p->sv[i];
        }
        break;
    case EMR_SETPIXELV: NEED(3); tr(p, l[0], l[1], &a); SetPixel(dc, a.x, a.y, d[2]); break;
    case EMR_SETBKMODE: NEED(1); SetBkMode(dc, d[0]); break;
    case EMR_SETPOLYFILLMODE: NEED(1); SetPolyFillMode(dc, d[0]); break;
    case EMR_SETROP2: NEED(1); SetROP2(dc, d[0]); break;
    case EMR_SETSTRETCHBLTMODE: NEED(1); SetStretchBltMode(dc, d[0]); break;
    case EMR_SETTEXTALIGN: NEED(1); SetTextAlign(dc, d[0]); break;
    case EMR_SETTEXTCOLOR: NEED(1); SetTextColor(dc, d[0]); break;
    case EMR_SETBKCOLOR: NEED(1); SetBkColor(dc, d[0]); break;
    case EMR_MOVETOEX: NEED(2); tr(p, l[0], l[1], &a); MoveToEx(dc, a.x, a.y, 0); break;
    case EMR_LINETO: NEED(2); tr(p, l[0], l[1], &a); LineTo(dc, a.x, a.y); break;
    case EMR_OFFSETCLIPRGN: NEED(2); OffsetClipRgn(dc, lenx(p, l[0]), leny(p, l[1])); break;
    case EMR_EXCLUDECLIPRECT: NEED(4);
        box(p, (const RECTL *)d, &c); ExcludeClipRect(dc, c.left, c.top, c.right, c.bottom);
        break;
    case EMR_INTERSECTCLIPRECT: NEED(4);
        box(p, (const RECTL *)d, &c); IntersectClipRect(dc, c.left, c.top, c.right, c.bottom);
        break;
    case EMR_SELECTOBJECT: NEED(1);
        if (d[0] & 0x80000000UL)
            SelectObject(dc, GetStockObject(d[0] & 0x7FFFFFFFUL));
        else if (d[0] < p->nh && p->ht->objectHandle[d[0]])
            SelectObject(dc, p->ht->objectHandle[d[0]]);
        break;
    case EMR_CREATEPEN: NEED(5); put(p, d[0], pen(p, d[1], d[2], d[4])); break;
    case EMR_EXTCREATEPEN: NEED(9);
        put(p, d[0], pen(p, d[7] == BS_NULL ? PS_NULL : d[5], d[6], d[8]));
        break;
    case EMR_CREATEBRUSHINDIRECT: NEED(4); put(p, d[0], CreateBrushIndirect((const LOGBRUSH *)(d + 1))); break;
    case EMR_CREATEDIBPATTERNBRUSHPT: case EMR_CREATEMONOBRUSH: NEED(6);
        if (d[2] < r->nSize)
            put(p, d[0], CreateDIBPatternBrushPt((u8 *)r + d[2], d[1]));
        break;
    case EMR_EXTCREATEFONTINDIRECTW: NEED(1 + 23); put(p, d[0], font(p, (const LOGFONTW *)(d + 1))); break;
    case EMR_CREATEPALETTE: NEED(2);
        if (12 + 4 + HIWORD(d[1]) * 4 <= r->nSize)
            put(p, d[0], CreatePalette((const LOGPALETTE *)(d + 1)));
        break;
    case EMR_SELECTPALETTE: NEED(1);
        SelectPalette(dc, d[0] & 0x80000000UL ? GetStockObject(DEFAULT_PALETTE) :
                      d[0] < p->nh ? p->ht->objectHandle[d[0]] : 0, TRUE);
        break;
    case EMR_REALIZEPALETTE: RealizePalette(dc); break;
    case EMR_DELETEOBJECT: NEED(1);
        if (d[0] < p->nh)
            put(p, d[0], 0);
        break;
    case EMR_ELLIPSE: NEED(4); figur(p, (const RECTL *)d, &c); Ellipse(dc, c.left, c.top, c.right, c.bottom); break;
    case EMR_RECTANGLE: NEED(4); figur(p, (const RECTL *)d, &c); Rectangle(dc, c.left, c.top, c.right, c.bottom); break;
    case EMR_ROUNDRECT: NEED(6);
        figur(p, (const RECTL *)d, &c);
        RoundRect(dc, c.left, c.top, c.right, c.bottom, lenx(p, l[4]), leny(p, l[5]));
        break;
    case EMR_ARC: case EMR_CHORD: case EMR_PIE: case EMR_ARCTO: NEED(8);
        figur(p, (const RECTL *)d, &c);
        tr(p, l[4], l[5], &a);
        tr(p, l[6], l[7], &b);
        if (r->iType == EMR_ARC)
            Arc(dc, c.left, c.top, c.right, c.bottom, a.x, a.y, b.x, b.y);
        else if (r->iType == EMR_CHORD)
            Chord(dc, c.left, c.top, c.right, c.bottom, a.x, a.y, b.x, b.y);
        else if (r->iType == EMR_PIE)
            Pie(dc, c.left, c.top, c.right, c.bottom, a.x, a.y, b.x, b.y);
        else
            ArcTo(dc, c.left, c.top, c.right, c.bottom, a.x, a.y, b.x, b.y);
        break;
    case 120: NEED(2); SetTextJustification(dc, l[0], l[1]); break;     /* EMR_SETTEXTJUSTIFICATION */
    case EMR_SETARCDIRECTION: NEED(1); SetArcDirection(dc, d[0]); break;
    case EMR_POLYDRAW: case EMR_POLYDRAW16: {
        BOOL w = r->iType == EMR_POLYDRAW16;
        POINT *o;
        NEED(5);
        n = d[4];
        if (n > r->nSize / 5 || 28 + n * (w ? 5 : 9) > r->nSize)
            break;
        if ((o = pts(p, d + 5, n, w, FALSE)) != 0) {
            PolyDraw(dc, o, (const u8 *)(d + 5) + n * (w ? 4 : 8), n);
            HeapFree(GetProcessHeap(), 0, o);
        }
        break; }
    case EMR_EXTSELECTCLIPRGN: {        /* in Bildpunkten des Geraets     */
        const RGNDATA *g = (const RGNDATA *)(d + 2);
        HRGN h = 0, t;
        const RECT *q;
        NEED(2);
        if (d[0] >= sizeof(RGNDATAHEADER) && d[0] <= r->nSize - 16 && g->rdh.nCount <= d[0] / 16) {
            h = CreateRectRgn(0, 0, 0, 0);
            for (i = 0, q = (const RECT *)g->Buffer; i < g->rdh.nCount; i++, q++) {
                a.x = rnd(q->left * p->ax + p->bx); a.y = rnd(q->top * p->ay + p->by);
                b.x = rnd(q->right * p->ax + p->bx); b.y = rnd(q->bottom * p->ay + p->by);
                LPtoDP(dc, &a, 1);
                LPtoDP(dc, &b, 1);
                t = CreateRectRgn(a.x, a.y, b.x, b.y);
                CombineRgn(h, h, t, RGN_OR);
                DeleteObject(t);
            }
        }
        if (h || d[1] == RGN_COPY)
            ExtSelectClipRgn(dc, h, d[1]);
        if (h)
            DeleteObject(h);
        break; }
    case EMR_BITBLT: case EMR_STRETCHBLT: {
        const EMRSTRETCHBLT *q = (const EMRSTRETCHBLT *)r;
        RECTL z;
        int sw, sh;
        NEED(23);
        z.left = q->xDest; z.top = q->yDest; z.right = q->xDest + q->cxDest; z.bottom = q->yDest + q->cyDest;
        box(p, &z, &c);
        if (!q->cbBmiSrc) {
            PatBlt(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, q->dwRop);
            break;
        }
        if (q->offBmiSrc + q->cbBmiSrc > r->nSize || q->offBitsSrc + q->cbBitsSrc > r->nSize)
            break;
        sw = q->cxDest;
        sh = q->cyDest;
        if (r->iType == EMR_STRETCHBLT) {
            NEED(25);
            sw = q->cxSrc;
            sh = q->cySrc;
        }
        {
            const BITMAPINFOHEADER *bi = (const BITMAPINFOHEADER *)((u8 *)r + q->offBmiSrc);
            int ys = bi->biHeight > 0 ? bi->biHeight - q->ySrc - sh : q->ySrc;
            StretchDIBits(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, q->xSrc, ys, sw, sh,
                          (u8 *)r + q->offBitsSrc, (const BITMAPINFO *)bi, q->iUsageSrc, q->dwRop);
        }
        break; }
    case EMR_STRETCHDIBITS: {
        const EMRSTRETCHDIBITS *q = (const EMRSTRETCHDIBITS *)r;
        RECTL z;
        NEED(18);
        z.left = q->xDest; z.top = q->yDest; z.right = q->xDest + q->cxDest; z.bottom = q->yDest + q->cyDest;
        box(p, &z, &c);
        if (q->offBmiSrc + q->cbBmiSrc <= r->nSize && q->offBitsSrc + q->cbBitsSrc <= r->nSize && q->cbBmiSrc)
            StretchDIBits(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, q->xSrc, q->ySrc, q->cxSrc, q->cySrc,
                          (u8 *)r + q->offBitsSrc, (const BITMAPINFO *)((u8 *)r + q->offBmiSrc), q->iUsageSrc, q->dwRop);
        break; }
    case EMR_EXTFLOODFILL: NEED(4); tr(p, l[0], l[1], &a); ExtFloodFill(dc, a.x, a.y, d[2], d[3]); break;
    case EMR_BEGINPATH: BeginPath(dc); break;
    case EMR_ENDPATH: EndPath(dc); break;
    case EMR_CLOSEFIGURE: CloseFigure(dc); break;
    case EMR_FILLPATH: FillPath(dc); break;
    case EMR_STROKEPATH: StrokePath(dc); break;
    case EMR_STROKEANDFILLPATH: StrokeAndFillPath(dc); break;
    case EMR_FLATTENPATH: FlattenPath(dc); break;
    case EMR_WIDENPATH: WidenPath(dc); break;
    case EMR_ABORTPATH: AbortPath(dc); break;
    case EMR_SELECTCLIPPATH: NEED(1); SelectClipPath(dc, d[0]); break;
    case EMR_SETMITERLIMIT: NEED(1); SetMiterLimit(dc, *(FLOAT *)d, 0); break;
    case EMR_ANGLEARC: {
        const FLOAT *f = (const FLOAT *)d;
        NEED(5);
        tr(p, l[0], l[1], &a);
        AngleArc(dc, a.x, a.y, lenx(p, l[2]), f[3], f[4]);
        break; }
    case EMR_FILLRGN: case EMR_FRAMERGN: case EMR_INVERTRGN: case EMR_PAINTRGN: {
        u32 k = r->iType == EMR_FILLRGN ? 6 : r->iType == EMR_FRAMERGN ? 8 : 5;
        const RGNDATA *g = (const RGNDATA *)(d + k);
        HGDIOBJ alt = 0;
        const RECT *q;
        NEED(k + 8);
        if (g->rdh.nCount > (r->nSize - 8 - k * 4 - sizeof(RGNDATAHEADER)) / 16)
            break;
        if (k > 5 && d[5] & 0x80000000UL)
            alt = SelectObject(dc, GetStockObject(d[5] & 0x7FFFFFFFUL));
        else if (k > 5 && d[5] < p->nh && p->ht->objectHandle[d[5]])
            alt = SelectObject(dc, p->ht->objectHandle[d[5]]);
        q = (const RECT *)g->Buffer;
        if (r->iType == EMR_FRAMERGN) { /* nur der Rand                   */
            HRGN ganz = CreateRectRgn(0, 0, 0, 0), t = CreateRectRgn(0, 0, 0, 0);
            for (i = 0; i < g->rdh.nCount; i++, q++) {
                box(p, (const RECTL *)q, &c);
                SetRectRgn(t, c.left, c.top, c.right, c.bottom);
                CombineRgn(ganz, ganz, t, RGN_OR);
            }
            FrameRgn(dc, ganz, GetCurrentObject(dc, OBJ_BRUSH), lenx(p, l[6]), leny(p, l[7]));
            DeleteObject(t);
            DeleteObject(ganz);
        } else
        for (i = 0; i < g->rdh.nCount; i++, q++) {
            box(p, (const RECTL *)q, &c);
            PatBlt(dc, c.left, c.top, c.right - c.left, c.bottom - c.top, r->iType == EMR_INVERTRGN ? DSTINVERT : PATCOPY);
        }
        if (alt)
            SelectObject(dc, alt);
        break; }
    case EMR_MASKBLT: case EMR_PLGBLT: break;   /* selten: ausgelassen    */
    case EMR_SETDIBITSTODEVICE: {
        const EMRSETDIBITSTODEVICE *q = (const EMRSETDIBITSTODEVICE *)r;
        const BITMAPINFOHEADER *bi;
        NEED(17);
        if (!q->cbBmiSrc || q->offBmiSrc + q->cbBmiSrc > r->nSize || q->offBitsSrc + q->cbBitsSrc > r->nSize)
            break;
        bi = (const BITMAPINFOHEADER *)((u8 *)r + q->offBmiSrc);
        tr(p, q->xDest, q->yDest, &a);
        if (q->iStartScan == 0 && q->cScans == (DWORD)abl(bi->biHeight))        /* im Massstab des Ziels */
            StretchDIBits(dc, a.x, a.y, rnd(q->cxSrc * abl(p->ax)), rnd(q->cySrc * abl(p->ay)), q->xSrc, q->ySrc,
                          q->cxSrc, q->cySrc, (u8 *)r + q->offBitsSrc, (const BITMAPINFO *)bi, q->iUsageSrc, SRCCOPY);
        else
            SetDIBitsToDevice(dc, a.x, a.y, q->cxSrc, q->cySrc, q->xSrc, q->ySrc, q->iStartScan, q->cScans,
                              (u8 *)r + q->offBitsSrc, (const BITMAPINFO *)bi, q->iUsageSrc);
        break; }
    case EMR_EXTTEXTOUTA: NEED(17); text(p, r, r->nSize, FALSE); break;
    case EMR_EXTTEXTOUTW: NEED(17); text(p, r, r->nSize, TRUE); break;
    }
}
static struct play *cur;                /* fuer PlayEnhMetaFileRecord     */
static BOOL emf_play(HDC dc, HENHMETAFILE h, const RECT *r, ENHMFENUMPROC f, LPARAM l)
{
    struct emf *e = find(h);
    ENHMETAHEADER *q = (ENHMETAHEADER *)BITS(h);
    struct play *p, *old = cur;
    double fw, fh;
    u32 o, i;
    BOOL ok = TRUE;
    RECT fr;
    if (!e || (!dc && !f))              /* nur aufzaehlen geht ohne DC    */
        return FALSE;
    fr = *(RECT *)&q->rclFrame;
    if (!(p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*p))))
        return FALSE;
    p->nh = q->nHandles ? q->nHandles : 1;
    if (!(p->ht = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p->nh * 4))) {
        HeapFree(GetProcessHeap(), 0, p);
        return FALSE;
    }
    p->ht->objectHandle[0] = (HGDIOBJ)h;
    p->dc = dc;
    p->pw = q->szlDevice.cx ? q->szlDevice.cx : 640;
    p->ph = q->szlDevice.cy ? q->szlDevice.cy : 480;
    p->mw = q->szlMillimeters.cx ? q->szlMillimeters.cx : 208;
    p->mh = q->szlMillimeters.cy ? q->szlMillimeters.cy : 156;
    fw = (double)(fr.right - fr.left) * p->pw / (p->mw * 100.0);        /* Ausschnitt in Punkten */
    fh = (double)(fr.bottom - fr.top) * p->ph / (p->mh * 100.0);
    p->ax = p->ay = 1;
    if (r && fw > 0 && fh > 0) {
        p->ax = (r->right - r->left) / fw;
        p->ay = (r->bottom - r->top) / fh;
        p->bx = r->left - (double)fr.left * p->pw / (p->mw * 100.0) * p->ax;
        p->by = r->top - (double)fr.top * p->ph / (p->mh * 100.0) * p->ay;
    }
    p->s.mode = MM_TEXT;
    p->s.wex = p->s.wey = p->s.vex = p->s.vey = 1;
    p->s.m11 = p->s.m22 = 1;
    p->base = dc ? SaveDC(dc) : 0;
    if (!f) {                           /* Grundzustand                   */
        SelectObject(dc, GetStockObject(BLACK_PEN));
        SelectObject(dc, GetStockObject(WHITE_BRUSH));
        SelectObject(dc, GetStockObject(DEVICE_DEFAULT_FONT));
        SetBkColor(dc, 0xFFFFFF);
        SetTextColor(dc, 0);
        SetBkMode(dc, OPAQUE);
        SetROP2(dc, R2_COPYPEN);
        SetTextAlign(dc, 0);
    }
    cur = p;
    for (o = 0; o + 8 <= e->size && ok; o += ((ENHMETARECORD *)(BITS(h) + o))->nSize) {
        const ENHMETARECORD *z = (ENHMETARECORD *)(BITS(h) + o);
        if (z->nSize < 8 || z->nSize & 3 || z->nSize > e->size - o) {
            ok = FALSE;
            break;
        }
        if (f)
            ok = f(dc, p->ht, (ENHMETARECORD *)z, p->nh, l);
        else
            one(p, z);
        if (z->iType == EMR_EOF)
            break;
    }
    cur = old;
    if (p->base)
        RestoreDC(dc, p->base);
    for (i = 1; i < p->nh; i++)
        if (p->ht->objectHandle[i])
            DeleteObject(p->ht->objectHandle[i]);
    HeapFree(GetProcessHeap(), 0, p->ht);
    HeapFree(GetProcessHeap(), 0, p);
    return ok;
}
OL BOOL WINAPI PlayEnhMetaFileRecord(HDC dc, LPHANDLETABLE t, const ENHMETARECORD *r, UINT n)
{
    HDC o;
    (void)t; (void)n;
    if (!cur)
        return FALSE;
    o = cur->dc;
    if (dc)
        cur->dc = dc;
    one(cur, r);
    cur->dc = o;
    return TRUE;
}
OL BOOL WINAPI PlayEnhMetaFile(HDC dc, HENHMETAFILE h, const RECT *r)
{
    u32 n;
    const u8 *w = inner(h, &n);
    HMETAFILE m;
    BOOL ok;
    if (!w || !r)
        return emf_play(dc, h, r, 0, 0);
    if (!(m = SetMetaFileBitsEx(n, w)))
        return FALSE;
    SaveDC(dc);
    {
        POINT p[2];                     /* Ziel in Bildpunkten            */
        p[0].x = r->left; p[0].y = r->top;
        p[1].x = r->right; p[1].y = r->bottom;
        LPtoDP(dc, p, 2);
        SetMapMode(dc, MM_ANISOTROPIC);
        SetViewportOrgEx(dc, p[0].x, p[0].y, 0);
        SetViewportExtEx(dc, p[1].x - p[0].x, p[1].y - p[0].y, 0);
        SetWindowOrgEx(dc, 0, 0, 0);
        SetWindowExtEx(dc, p[1].x - p[0].x, p[1].y - p[0].y, 0);
    }
    ok = PlayMetaFile(dc, m);
    RestoreDC(dc, -1);
    DeleteMetaFile(m);
    return ok;
}
OL BOOL WINAPI EnumEnhMetaFile(HDC dc, HENHMETAFILE h, ENHMFENUMPROC f, LPVOID l, const RECT *r)
{
    return f ? emf_play(dc, h, r, f, (LPARAM)l) : FALSE;
}
/* EMF -> WMF: die eingebettete, sonst abspielen und mitschreiben */
OL UINT WINAPI GetWinMetaFileBits(HENHMETAFILE h, UINT n, LPBYTE p, INT mode, HDC ref)
{
    u32 k;
    const u8 *w = inner(h, &k);
    ENHMETAHEADER *q = (ENHMETAHEADER *)BITS(h);
    HDC dc;
    HMETAFILE m;
    RECT r;
    (void)mode; (void)ref;
    if (w) {
        if (p) {
            if (n < k)
                return 0;
            CopyMemory(p, w, k);
        }
        return k;
    }
    if (!find(h) || !(dc = CreateMetaFileA(0)))
        return 0;
    SetRect(&r, 0, 0, q->rclFrame.right - q->rclFrame.left, q->rclFrame.bottom - q->rclFrame.top);
    while (r.right > 32767 || r.bottom > 32767)
        r.right /= 2, r.bottom /= 2;
    SetMapMode(dc, MM_ANISOTROPIC);
    SetWindowOrgEx(dc, 0, 0, 0);
    SetWindowExtEx(dc, r.right, r.bottom, 0);
    emf_play(dc, h, &r, 0, 0);
    if (!(m = CloseMetaFile(dc)))
        return 0;
    k = GetMetaFileBitsEx(m, 0, 0);
    if (p)
        k = n < k ? 0 : GetMetaFileBitsEx(m, k, p);
    DeleteMetaFile(m);
    return k;
}

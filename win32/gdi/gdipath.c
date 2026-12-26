/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * W32GDI.DLL: Pfade (docs/WIN32S.md "Stand C4"). Solange ein Pfad offen ist,
 * schreibt die 16-Bit-Seite mit, was gezeichnet wuerde (W32Path, gui/g16x.c),
 * Bezierkurven kommen direkt hierher. Alle Punkte stehen in Geraetepunkten,
 * daher darf sich die Abbildung zwischen Aufzeichnen und Malen aendern.
 * Flaechen werden zeilenweise zerlegt, daraus entstehen auch die Regionen
 * aus Vielecken. Eigener Code.
 */
#include "w32gdi.h"

#define abs(x) ((x) < 0 ? -(x) : (x))
struct path { struct path *next; HDC dc; BOOL auf, neu; int n, max; POINT *p, st; BYTE *t; };
static struct path *alle;

u32 w32path(HDC dc, u32 op, void *b)
{
    static DWORD (WINAPI *f)(HDC, DWORD, void *);
    if (!f)
        *(FARPROC *)&f = GetProcAddress(GetModuleHandleA("GDI32"), "W32Path");
    return f ? f(dc, op, b) : 0;
}
#define ALLOC(n) HeapAlloc(GetProcessHeap(), 0, n)
#define FREI(p) HeapFree(GetProcessHeap(), 0, p)
double wurzel(double x);
#pragma aux wurzel = "fsqrt" parm [8087] value [8087];

static struct path *find(HDC dc)
{
    struct path *a = alle;
    while (a && a->dc != dc)
        a = a->next;
    return a;
}
static BOOL fehler(void)
{
    SetLastError(ERROR_CAN_NOT_COMPLETE);
    return FALSE;
}
static void punkt(struct path *a, int x, int y, int t)
{
    if (a->n == a->max) {
        int m = a->max ? a->max * 2 : 64;
        POINT *p = ALLOC(m * sizeof(POINT));
        BYTE *q = ALLOC(m);
        if (!p || !q)
            return;
        if (a->n) {
            CopyMemory(p, a->p, a->n * sizeof(POINT));
            CopyMemory(q, a->t, a->n);
            FREI(a->p);
            FREI(a->t);
        }
        a->p = p;
        a->t = q;
        a->max = m;
    }
    a->p[a->n].x = x;
    a->p[a->n].y = y;
    a->t[a->n++] = (BYTE)t;
}
static void weg(struct path *a)         /* leeren                         */
{
    if (a->p) {
        FREI(a->p);
        FREI(a->t);
    }
    a->p = 0;
    a->t = 0;
    a->n = a->max = 0;
    a->neu = TRUE;
}
static void entf(struct path *a)        /* ganz vergessen                 */
{
    struct path **z = &alle;
    while (*z && *z != a)
        z = &(*z)->next;
    if (*z)
        *z = a->next;
    if (a->auf)
        w32path(a->dc, 0, 0);
    weg(a);
    FREI(a);
}
static int runde(double x) { return (int)(x + 32768.5) - 32768; }
static void strich(struct path *a, const POINT *von)    /* neue Figur?    */
{
    if (a->neu)
        punkt(a, von->x, von->y, PT_MOVETO);
    a->neu = FALSE;
}
static void zu(struct path *a)
{
    if (a->n)
        a->t[a->n - 1] |= PT_CLOSEFIGURE;
    a->neu = TRUE;
}

/* ---- Boegen: je Viertel eine Bezierkurve ---------------------------------------- */
/* Lage auf dem Kreis als 0 <= z < 4, waechst gegen den Uhrzeigersinn */
static double lage(double x, double y)
{
    double s = (x < 0 ? -x : x) + (y < 0 ? -y : y);
    if (s == 0)
        return 0;
    if (x > 0 && y >= 0) return y / s;
    if (x <= 0 && y > 0) return 1 - x / s;
    if (x < 0) return 2 - y / s;
    return 3 + x / s;
}
/* art: 0 Bogen, 1 Sehne, 2 Torte, 3 ArcTo, 4 ganze Ellipse; Geraetepunkte */
static void bogen(struct path *a, const POINT *k, int art)
{
    static const double ex[] = { 1, 0, -1, 0 }, ey[] = { 0, 1, 0, -1 };
    int l = min(k[0].x, k[1].x), t = min(k[0].y, k[1].y), r = max(k[0].x, k[1].x) - 1, b = max(k[0].y, k[1].y) - 1, q;
    double cx = (l + r) / 2.0, cy = (t + b) / 2.0, rx = (r - l) / 2.0, ry = (b - t) / 2.0;
    double ux = 1, uy = 0, vx = 1, vy = 0, z, e, c, s, h, rich = arc_dir == AD_CLOCKWISE ? 1 : -1;
    POINT p, o[3];
    int i;
    BOOL ende = FALSE;
    if (rx <= 0 || ry <= 0)
        return;
    if (art != 4) {
        ux = (k[2].x - cx) / rx; uy = rich * (k[2].y - cy) / ry;
        vx = (k[3].x - cx) / rx; vy = rich * (k[3].y - cy) / ry;
        s = wurzel(ux * ux + uy * uy);
        if (s > 0) ux /= s, uy /= s; else ux = 1;
        s = wurzel(vx * vx + vy * vy);
        if (s > 0) vx /= s, vy /= s; else vx = 1;
    }
    z = lage(ux, uy);
    e = lage(vx, vy);
    if (e <= z)
        e += 4;
    p.x = runde(cx + rx * ux);
    p.y = runde(cy + rich * ry * uy);
    if (art == 3) {                     /* Linie zum Anfang               */
        strich(a, &a->st);
        punkt(a, p.x, p.y, PT_LINETO);
    } else
        punkt(a, p.x, p.y, PT_MOVETO);
    while (!ende) {
        double wx, wy;
        q = (int)z + 1;                 /* naechste Viertelgrenze         */
        if (e <= q) {
            wx = vx; wy = vy;
            ende = TRUE;
        } else {
            wx = ex[q & 3]; wy = ey[q & 3];
        }
        c = ux * wx + uy * wy;
        s = ux * wy - uy * wx;
        h = s / (1 + c);                /* tan(w/2), dann tan(w/4) * 4/3  */
        h = 4.0 / 3.0 * h / (1 + wurzel(1 + h * h));
        o[0].x = runde(cx + rx * (ux - h * uy)); o[0].y = runde(cy + rich * ry * (uy + h * ux));
        o[1].x = runde(cx + rx * (wx + h * wy)); o[1].y = runde(cy + rich * ry * (wy - h * wx));
        o[2].x = runde(cx + rx * wx); o[2].y = runde(cy + rich * ry * wy);
        for (i = 0; i < 3; i++)
            punkt(a, o[i].x, o[i].y, PT_BEZIERTO);
        ux = wx; uy = wy;
        z = q;
    }
    if (art == 2)
        punkt(a, runde(cx), runde(cy), PT_LINETO);
    a->neu = art != 3;
    if (art != 0 && art != 3)
        zu(a);
}

/* ---- Text: Umrisse aus der TrueType-Datei ------------------------------------------- */
static struct {
    char name[80];
    HANDLE f;
    u32 loca, glyf, cmap, nglyf;
    u16 upem, lang, sym;
} tt;
static u32 be(const u8 *p, int n) { u32 v = 0; while (n--) v = v << 8 | *p++; return v; }
#define S16(p) ((short)be(p, 2))
static BOOL les(u32 at, void *b, u32 n)
{
    DWORD k;
    return SetFilePointer(tt.f, at, 0, FILE_BEGIN) == at && ReadFile(tt.f, b, n, &k, 0) && k == n;
}
static BOOL schrift(const char *name)
{
    u8 b[256], k[54];
    u32 i, n, o, head = 0, maxp = 0, cm = 0;
    if (tt.f && !lstrcmpiA(tt.name, name))
        return TRUE;
    if (tt.f)
        CloseHandle(tt.f);
    tt.f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (tt.f == INVALID_HANDLE_VALUE) {
        tt.f = 0;
        return FALSE;
    }
    if (!les(0, b, 12))
        goto no;
    n = be(b + 4, 2);
    tt.loca = tt.glyf = tt.cmap = 0;
    for (i = 0; i < n && les(12 + i * 16, b, 16); i++) {
        o = be(b + 8, 4);
        switch (be(b, 4)) {
        case 0x68656164: head = o; break;
        case 0x6D617870: maxp = o; break;
        case 0x6C6F6361: tt.loca = o; break;
        case 0x676C7966: tt.glyf = o; break;
        case 0x636D6170: cm = o; break;
        }
    }
    if (!head || !maxp || !cm || !tt.loca || !tt.glyf || !les(head, k, 54) || !les(maxp, b, 6) || !les(cm, b + 8, 4))
        goto no;
    tt.upem = (u16)be(k + 18, 2);
    tt.lang = (u16)be(k + 50, 2);
    tt.nglyf = be(b + 4, 2);
    n = be(b + 10, 2);
    if (n > 30)
        n = 30;
    if (!les(cm + 4, b, n * 8) || !tt.upem)
        goto no;
    for (i = 0; i < n; i++)             /* 3/1 Unicode, 3/0 Symbol        */
        if (be(b + i * 8, 2) == 3 && be(b + i * 8 + 2, 2) <= 1) {
            tt.cmap = cm + be(b + i * 8 + 4, 4);
            tt.sym = be(b + i * 8 + 2, 2) == 0;
        }
    if (!tt.cmap || !les(tt.cmap, b, 2) || be(b, 2) != 4)
        goto no;
    lstrcpynA(tt.name, name, sizeof(tt.name));
    return TRUE;
no:
    CloseHandle(tt.f);
    tt.f = 0;
    return FALSE;
}
static u32 glyphe(u8 ch)                /* cmap Format 4                  */
{
    WCHAR w = ch;
    u8 b[8];
    u32 n, i, c, s, r;
    if (tt.sym)
        w = (WCHAR)(0xF000 + ch);
    else
        MultiByteToWideChar(CP_ACP, 0, (char *)&ch, 1, &w, 1);
    c = w;
    if (!les(tt.cmap + 6, b, 2))
        return 0;
    n = be(b, 2) / 2;
    for (i = 0; i < n; i++) {
        if (!les(tt.cmap + 14 + i * 2, b, 2))
            return 0;
        if (be(b, 2) >= c)
            break;
    }
    if (i == n || !les(tt.cmap + 16 + (n + i) * 2, b, 2) || (s = be(b, 2)) > c ||
        !les(tt.cmap + 16 + (2 * n + i) * 2, b, 2) || !les(tt.cmap + 16 + (3 * n + i) * 2, b + 2, 2))
        return 0;
    r = be(b + 2, 2);
    if (!r)
        return (c + be(b, 2)) & 0xFFFF;
    if (!les(tt.cmap + 16 + (3 * n + i) * 2 + r + (c - s) * 2, b + 4, 2))
        return 0;
    i = be(b + 4, 2);
    return i ? (i + be(b, 2)) & 0xFFFF : 0;
}
struct lage { double x, y, m, schief; };        /* Grundlinie, Massstab  */
static void um(const struct lage *l, double x, double y, POINT *o)
{
    o->x = runde(l->x + (x + l->schief * y) * l->m);
    o->y = runde(l->y - y * l->m);
}
static void kontur(struct path *a, const struct lage *l, const short *x, const short *y, const u8 *f, int n,
                   double dx, double dy)
{
    double sx, sy, px, py, qx = 0, qy = 0, nx, ny;
    int i, k, s = 0;
    BOOL q = FALSE;
    POINT o[3];
    if (n < 2)
        return;
    while (s < n && !(f[s] & 1))        /* Anfang: ein Punkt auf der Linie */
        s++;
    if (s == n) {
        s = 0;
        sx = (x[0] + x[n - 1]) / 2.0 + dx;
        sy = (y[0] + y[n - 1]) / 2.0 + dy;
        k = 0;
    } else {
        sx = x[s] + dx;
        sy = y[s] + dy;
        k = 1;
    }
    um(l, sx, sy, o);
    punkt(a, o[0].x, o[0].y, PT_MOVETO);
    px = sx;
    py = sy;
    for (; k <= n; k++) {
        BOOL letzt = k == n, auf;
        i = (s + k) % n;
        nx = letzt ? sx : x[i] + dx;
        ny = letzt ? sy : y[i] + dy;
        auf = letzt || (f[i] & 1);
        if (!auf && !q) {
            qx = nx; qy = ny;
            q = TRUE;
            continue;
        }
        if (q) {                        /* quadratisch -> kubisch         */
            double ex = auf ? nx : (qx + nx) / 2, ey = auf ? ny : (qy + ny) / 2;
            um(l, px + (qx - px) * 2 / 3, py + (qy - py) * 2 / 3, &o[0]);
            um(l, ex + (qx - ex) * 2 / 3, ey + (qy - ey) * 2 / 3, &o[1]);
            um(l, ex, ey, &o[2]);
            for (i = 0; i < 3; i++)
                punkt(a, o[i].x, o[i].y, PT_BEZIERTO);
            px = ex; py = ey;
            if (auf)
                q = FALSE;
            else
                qx = nx, qy = ny;
        } else if (!letzt) {
            um(l, nx, ny, o);
            punkt(a, o[0].x, o[0].y, PT_LINETO);
            px = nx; py = ny;
        }
    }
    zu(a);
}
static void zeichen(struct path *a, const struct lage *l, u32 g, double dx, double dy, int tief)
{
    u8 b[8], *d, *e, *q;
    u32 von, bis, n;
    int nc, np, i, k;
    if (g >= tt.nglyf || tief > 4 || !les(tt.loca + g * (tt.lang ? 4 : 2), b, tt.lang ? 8 : 4))
        return;
    von = tt.lang ? be(b, 4) : be(b, 2) * 2;
    bis = tt.lang ? be(b + 4, 4) : be(b + 2, 2) * 2;
    if (bis <= von + 10 || bis - von > 0x10000 || !(d = ALLOC(n = bis - von)))
        return;
    e = d + n;
    if (!les(tt.glyf + von, d, n))
        goto raus;
    nc = S16(d);
    q = d + 10;
    if (nc < 0) {                       /* zusammengesetzt                */
        u32 fl;
        do {
            int x, y;
            if (q + 6 > e)
                break;
            fl = be(q, 2);
            g = be(q + 2, 2);
            q += 4;
            if (fl & 1) {
                x = S16(q); y = S16(q + 2);
                q += 4;
            } else {
                x = (signed char)q[0]; y = (signed char)q[1];
                q += 2;
            }
            q += fl & 8 ? 2 : fl & 0x40 ? 4 : fl & 0x80 ? 8 : 0;        /* Streckung: nicht nachgebildet */
            zeichen(a, l, g, dx + (fl & 2 ? x : 0), dy + (fl & 2 ? y : 0), tief + 1);
        } while (fl & 0x20);
    } else if (nc && q + nc * 2 + 2 <= e) {
        const u8 *en = q;
        u8 *f;
        short *x, *y, v;
        np = be(q + nc * 2 - 2, 2) + 1;
        q += nc * 2;
        q += 2 + be(q, 2);
        if (!(f = ALLOC(np * 5)))
            goto raus;
        x = (short *)(f + np + (np & 1));
        y = 0;
        if ((f = HeapReAlloc(GetProcessHeap(), 0, f, np * 5 + 2)) == 0)
            goto raus;
        x = (short *)(f + np + (np & 1));
        y = x + np;
        for (i = 0; i < np && q < e; ) {
            u8 c = *q++;
            k = c & 8 && q < e ? *q++ : 0;
            for (; k >= 0 && i < np; k--)
                f[i++] = c;
        }
        for (; i < np; i++)
            f[i] = 0x31;
        for (v = 0, i = 0; i < np && q < e; x[i++] = v)
            if (f[i] & 2)
                v += f[i] & 16 ? *q : -*q, q++;
            else if (!(f[i] & 16))
                v += S16(q), q += 2;
        for (; i < np; i++)
            x[i] = v;
        for (v = 0, i = 0; i < np && q < e; y[i++] = v)
            if (f[i] & 4)
                v += f[i] & 32 ? *q : -*q, q++;
            else if (!(f[i] & 32))
                v += S16(q), q += 2;
        for (; i < np; i++)
            y[i] = v;
        for (i = 0, k = 0; i < nc; i++) {
            int z = be(en + i * 2, 2) + 1;
            if (z > np || z <= k)
                break;
            kontur(a, l, x + k, y + k, f + k, z - k, dx, dy);
            k = z;
        }
        FREI(f);
    }
raus:
    FREI(d);
}

/* ---- Saetze der 16-Bit-Seite abholen --------------------------------------------------- */
static void holen(struct path *a)
{
    u16 *b, *w, *e;
    POINT p[4];
    int i, k;
    if (!a->auf || !(b = ALLOC(0x10000)))
        return;
    e = b + w32path(a->dc, 2, b);
    for (w = b; w < e; w += 2 + w[1]) {
        const short *v = (short *)w + 2;
        k = w[1] / 2;
        for (i = 0; i < 4 && i < k; i++)
            p[i].x = v[2 * i], p[i].y = v[2 * i + 1];
        switch (w[0]) {
        case 0x0214:
            a->neu = TRUE;
            break;
        case 0x0213:
            strich(a, &p[0]);
            punkt(a, p[1].x, p[1].y, PT_LINETO);
            break;
        case 0x0324: case 0x0325:       /* PolyPolygon schliesst selbst   */
            if (w[0] == 0x0324 && k > 2 && v[0] == v[2 * k - 2] && v[1] == v[2 * k - 1])
                k--;
            for (i = 0; i < k; i++)
                punkt(a, v[2 * i], v[2 * i + 1], i ? PT_LINETO : PT_MOVETO);
            a->neu = TRUE;
            if (w[0] == 0x0324)
                zu(a);
            break;
        case 0x041B: {
            int l = min(p[0].x, p[1].x), r = max(p[0].x, p[1].x) - 1, t = min(p[0].y, p[1].y), u = max(p[0].y, p[1].y) - 1;
            BOOL c = arc_dir == AD_CLOCKWISE;
            punkt(a, c ? l : r, t, PT_MOVETO);
            punkt(a, c ? r : l, t, PT_LINETO);
            punkt(a, c ? r : l, u, PT_LINETO);
            punkt(a, c ? l : r, u, PT_LINETO);
            zu(a);
            break; }
        case 0x0418: bogen(a, p, 4); break;
        case 0x0817: bogen(a, p, 0); break;
        case 0x0830: bogen(a, p, 1); break;
        case 0x081A: bogen(a, p, 2); break;
        case 0x061C: {                  /* RoundRect: vier Ecken          */
            int l = min(p[0].x, p[1].x), r = max(p[0].x, p[1].x) - 1, t = min(p[0].y, p[1].y), u = max(p[0].y, p[1].y) - 1;
            double x = abs(p[2].x - p[0].x) / 2.0, y = abs(p[2].y - p[0].y) / 2.0, h = 1 - 0.5522847;
            if (x > (r - l) / 2.0) x = (r - l) / 2.0;
            if (y > (u - t) / 2.0) y = (u - t) / 2.0;
#define PB(x1, y1, x2, y2, x3, y3) punkt(a, runde(x1), runde(y1), PT_BEZIERTO), \
        punkt(a, runde(x2), runde(y2), PT_BEZIERTO), punkt(a, runde(x3), runde(y3), PT_BEZIERTO)
            punkt(a, r, runde(t + y), PT_MOVETO);
            PB(r, t + y * h, r - x * h, t, r - x, t);
            punkt(a, runde(l + x), t, PT_LINETO);
            PB(l + x * h, t, l, t + y * h, l, t + y);
            punkt(a, l, runde(u - y), PT_LINETO);
            PB(l, u - y * h, l + x * h, u, l + x, u);
            punkt(a, runde(r - x), u, PT_LINETO);
            PB(r - x * h, u, r, u - y * h, r, u - y);
            zu(a);
            break; }
        case 0x0A32: {
            struct lage l;
            const char *s;
            int n = (int)(w[1] - 44) * 2 / 3;
            for (; n && 44 + n + (n + 1) / 2 > w[1]; n--)
                ;
            s = (const char *)(v + 44 + n);
            if (!schrift((const char *)(v + 4)))
                break;
            l.x = p[0].x; l.y = p[0].y;
            l.m = (double)v[2] / tt.upem;
            l.schief = v[3] & 2 ? 0.25 : 0;
            for (i = 0; i < n; i++) {
                if (i < n - 1 || s[i])
                    zeichen(a, &l, glyphe((u8)s[i]), 0, 0, 0);
                l.x += v[44 + i];
            }
            break; }
        }
    }
    FREI(b);
}

/* ---- fuer gdimisc.c -------------------------------------------------------------------- */
BOOL pfad_offen(HDC dc)
{
    struct path *a = find(dc);
    return a && a->auf;
}
static void stelle(struct path *a)      /* Stelle vor dem Zeichnen        */
{
    GetCurrentPositionEx(a->dc, &a->st);
    LPtoDP(a->dc, &a->st, 1);
}
BOOL pfad_bez(HDC dc, const POINT *p, DWORD n, BOOL to)
{
    struct path *a = find(dc);
    POINT q;
    DWORD i;
    holen(a);
    stelle(a);
    if (to)
        strich(a, &a->st);
    for (i = 0; i < n; i++) {
        q = p[i];
        LPtoDP(dc, &q, 1);
        punkt(a, q.x, q.y, !to && !i ? PT_MOVETO : PT_BEZIERTO);
    }
    a->neu = !to;
    return TRUE;
}
void pfad_bogen(HDC dc, int l, int t, int r, int b, int x1, int y1, int x2, int y2, int art)
{
    struct path *a = find(dc);
    POINT p[4];
    p[0].x = l; p[0].y = t; p[1].x = r; p[1].y = b;
    p[2].x = x1; p[2].y = y1; p[3].x = x2; p[3].y = y2;
    holen(a);
    stelle(a);
    LPtoDP(dc, p, 4);
    bogen(a, p, art);
}
/* Stelle des DC versetzen, ohne eine neue Figur anzufangen */
BOOL pfad_stelle(HDC dc, int x, int y)
{
    struct path *a = find(dc);
    BOOL neu = a->neu;
    MoveToEx(dc, x, y, 0);
    holen(a);
    a->neu = neu;
    return TRUE;
}

/* ---- Linienzuege ---------------------------------------------------------------------------- */
static void flach(struct path *a)
{
    struct path n;
    int i, k, s;
    n.p = 0; n.t = 0; n.n = n.max = 0;
    for (i = 0; i < a->n; i++) {
        if ((a->t[i] & ~PT_CLOSEFIGURE) != PT_BEZIERTO) {
            punkt(&n, a->p[i].x, a->p[i].y, a->t[i]);
            continue;
        }
        if (!i || i + 2 >= a->n)
            break;
        {
            const POINT *q = a->p + i - 1;
            double d = 0, v;
            for (k = 0; k < 2; k++) {   /* Kruemmung -> Zahl der Stuecke  */
                v = q[k].x - 2 * q[k + 1].x + q[k + 2].x; if (v < 0) v = -v; if (v > d) d = v;
                v = q[k].y - 2 * q[k + 1].y + q[k + 2].y; if (v < 0) v = -v; if (v > d) d = v;
            }
            for (s = 1; s < 64 && s * s * 2.4 < 6 * d; s++)     /* Abweichung unter 0,3 Punkten */
                ;
            for (k = 1; k <= s; k++) {
                double t = (double)k / s, u = 1 - t, c0 = u * u * u, c1 = 3 * u * u * t, c2 = 3 * u * t * t, c3 = t * t * t;
                punkt(&n, runde(c0 * q[0].x + c1 * q[1].x + c2 * q[2].x + c3 * q[3].x),
                      runde(c0 * q[0].y + c1 * q[1].y + c2 * q[2].y + c3 * q[3].y), PT_LINETO);
            }
            i += 2;
            n.t[n.n - 1] |= a->t[i] & PT_CLOSEFIGURE;
        }
    }
    weg(a);
    a->p = n.p; a->t = n.t; a->n = n.n; a->max = n.max;
}

/* ---- Flaechen: Zeile fuer Zeile ---------------------------------------------------------------- */
/* Vieleck aus nr Ringen; je Stueck f(arg, links, oben, rechts) */
struct ringe { const POINT *p; const int *c; int nr; };
static void rastern(const struct ringe *r, BOOL wind, int schritt, void (*f)(void *, int, int, int, int), void *arg)
{
    int i, k, n, y, y0 = 0x7FFFFFFF, y1 = -0x7FFFFFFF, sum = 0;
    int *x;
    signed char *d;
    const POINT *q;
    for (i = 0; i < r->nr; i++)
        sum += r->c[i];
    for (i = 0; i < sum; i++) {
        if (r->p[i].y < y0) y0 = r->p[i].y;
        if (r->p[i].y > y1) y1 = r->p[i].y;
    }
    if (!sum || !(x = ALLOC(sum * 5)))
        return;
    d = (signed char *)(x + sum);
    for (y = y0; y < y1; y += schritt) {
        int ym = y + (schritt - 1) / 2;
        n = 0;
        if (ym >= y1)
            ym = y1 - 1;
        for (i = 0, q = r->p; i < r->nr; q += r->c[i++])
            for (k = 0; k < r->c[i]; k++) {
                const POINT *a = &q[k], *b = &q[k + 1 == r->c[i] ? 0 : k + 1];
                int w = 1, z;
                if (a->y == b->y)
                    continue;
                if (a->y > b->y) {
                    const POINT *t = a;
                    a = b;
                    b = t;
                    w = -1;
                }
                if (ym < a->y || ym >= b->y)    /* Oberkante der Zeile, aufgerundet */
                    continue;
                {
                    double v = a->x + (ym - a->y) * (double)(b->x - a->x) / (b->y - a->y);
                    int xx = (int)(v + 32768.99999) - 32768;
                    for (z = n++; z && x[z - 1] > xx; z--)
                        x[z] = x[z - 1], d[z] = d[z - 1];
                    x[z] = xx;
                    d[z] = (signed char)w;
                }
            }
        for (i = 0, k = 0; i + 1 < n; i++) {
            k += wind ? d[i] : 1;
            if ((wind ? k : k & 1) && x[i] < x[i + 1]) {
                int l = x[i];           /* anstossende Stuecke zusammen   */
                while (i + 2 < n && x[i + 1] == x[i + 2] && (wind ? k + d[i + 1] + d[i + 2] : 1)) {
                    k += wind ? d[i + 1] + d[i + 2] : 2;
                    i += 2;
                }
                f(arg, l, y, x[i + 1], y + schritt > y1 ? y1 : y + schritt);
            }
        }
    }
    FREI(x);
}
struct sammeln { RECT *r; int n, max, row, rn, zn; };
/* gleiche Zeilen zusammenfassen, wenn eine Zeile fertig ist */
static void zeile_zu(struct sammeln *s)
{
    int i, k = s->n - s->row;
    if (s->n > s->max || !k || k != s->rn)
        goto neu;
    for (i = 0; i < k; i++)
        if (s->r[s->row + i].left != s->r[s->row - k + i].left || s->r[s->row + i].right != s->r[s->row - k + i].right ||
            s->r[s->row + i].top != s->r[s->row - k + i].bottom)
            goto neu;
    for (i = 0; i < k; i++)
        s->r[s->row - k + i].bottom = s->r[s->row + i].bottom;
    s->n -= k;
    s->row = s->n;
    return;
neu:
    s->rn = k;
    s->row = s->n;
}
static void samm(void *arg, int l, int t, int r, int b)
{
    struct sammeln *s = arg;
    if (s->n > s->row && s->n <= s->max && s->r[s->row].top != t)
        zeile_zu(s);
    if (s->n < s->max)
        SetRect(&s->r[s->n], l, t, r, b);
    s->n++;
}
/* Eine Region der 16-Bit-Seite hat hoechstens 48 Rechtecke (NCLIP): passt es
   nicht, werden die Zeilen hoeher */
#define NRECT 48
static HRGN region(const struct ringe *r, BOOL wind)
{
    union { RGNDATA d; u8 b[sizeof(RGNDATAHEADER) + 512 * sizeof(RECT)]; } *g = ALLOC(sizeof(*g));
    struct sammeln s;
    HRGN h;
    int k = 1;
    if (!g)
        return 0;
    for (;; k++) {
        s.r = (RECT *)g->d.Buffer;
        s.n = s.row = s.rn = 0;
        s.max = 512;
        rastern(r, wind, k, samm, &s);
        if (s.n <= s.max)
            zeile_zu(&s);
        if (s.n <= NRECT || k > 200)
            break;
        if (s.n > NRECT * 2)            /* gleich in die Naehe            */
            k += s.n / NRECT / 2;
    }
    if (s.n > NRECT)
        s.n = NRECT;
    g->d.rdh.dwSize = sizeof(RGNDATAHEADER);
    g->d.rdh.iType = RDH_RECTANGLES;
    g->d.rdh.nCount = s.n;
    h = ExtCreateRegion(0, sizeof(*g), &g->d);
    FREI(g);
    return h;
}
OL HRGN WINAPI CreatePolyPolygonRgn(const POINT *p, const INT *c, int n, int mode)
{
    struct ringe r;
    r.p = p; r.c = c; r.nr = n;
    if (n < 1 || mode < ALTERNATE || mode > WINDING)
        return 0;
    return region(&r, mode == WINDING);
}
OL HRGN WINAPI CreatePolygonRgn(const POINT *p, int n, int mode) { return CreatePolyPolygonRgn(p, &n, 1, mode); }

/* flacher Pfad -> Laenge der Ringe */
static int *ringe(struct path *a, struct ringe *r)
{
    int *c = ALLOC((a->n + 1) * sizeof(int)), i;
    r->p = a->p;
    r->c = c;
    r->nr = 0;
    if (c)
        for (i = 0; i < a->n; i++)
            if (a->t[i] == PT_MOVETO)
                c[r->nr++] = 1;
            else if (r->nr)
                c[r->nr - 1]++;
    return c;
}

/* ---- Schnittstelle ------------------------------------------------------------------------------- */
/* fertiger, geschlossener Pfad */
static struct path *fertig(HDC dc)
{
    struct path *a = find(dc);
    if (a && !a->auf)
        return a;
    fehler();
    return 0;
}
/* in einer EMF: als Satz aufzeichnen */
#define EMF(t) if (emf_dc(dc)) return emf_roh(dc, t, 0, 0, 0, 0)
OL BOOL WINAPI BeginPath(HDC dc)
{
    struct path *a = find(dc);
    EMF(EMR_BEGINPATH);
    if (a && a->auf)
        return TRUE;
    if (!a) {
        if (!(a = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*a))))
            return FALSE;
        a->dc = dc;
        a->next = alle;
        alle = a;
    }
    weg(a);
    if (!(a->auf = w32path(dc, 1, 0) != 0)) {
        entf(a);
        return fehler();
    }
    return TRUE;
}
OL BOOL WINAPI EndPath(HDC dc)
{
    struct path *a = find(dc);
    EMF(EMR_ENDPATH);
    if (!a || !a->auf)
        return fehler();
    holen(a);
    w32path(dc, 0, 0);
    a->auf = FALSE;
    return TRUE;
}
OL BOOL WINAPI AbortPath(HDC dc)
{
    struct path *a = find(dc);
    EMF(EMR_ABORTPATH);
    if (a)
        entf(a);
    return TRUE;
}
OL BOOL WINAPI CloseFigure(HDC dc)
{
    struct path *a = find(dc);
    EMF(EMR_CLOSEFIGURE);
    if (!a || !a->auf)
        return fehler();
    holen(a);
    zu(a);
    return TRUE;
}
OL int WINAPI GetPath(HDC dc, LPPOINT p, LPBYTE t, int n)
{
    struct path *a = fertig(dc);
    if (!a)
        return -1;
    if (!n)
        return a->n;
    if (n < a->n) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return -1;
    }
    CopyMemory(p, a->p, a->n * sizeof(POINT));
    CopyMemory(t, a->t, a->n);
    DPtoLP(dc, p, a->n);
    return a->n;
}
OL BOOL WINAPI FlattenPath(HDC dc)
{
    struct path *a;
    EMF(EMR_FLATTENPATH);
    if ((a = fertig(dc)) != 0)
        flach(a);
    return a != 0;
}
/* Zum Malen in Geraetepunkten; Metadateien brauchen logische */
static int rein(struct path *a)
{
    int k = 0;
    if (GetDeviceCaps(a->dc, TECHNOLOGY) == DT_METAFILE)
        DPtoLP(a->dc, a->p, a->n);
    else {
        k = SaveDC(a->dc);
        SetMapMode(a->dc, MM_TEXT);
        SetWindowOrgEx(a->dc, 0, 0, 0);
        SetViewportOrgEx(a->dc, 0, 0, 0);
    }
    return k;
}
static void spanne(void *arg, int l, int t, int r, int b) { PatBlt((HDC)arg, l, t, r - l, b - t, PATCOPY); }
static BOOL malen(HDC dc, BOOL fuell, BOOL linie)
{
    struct path *a;
    struct ringe r;
    int *c, i, k, sv, nr, w = 0;
    LOGPEN lp;
    HPEN neu = 0;
    if (emf_dc(dc)) {
        u32 b[4] = { 0, 0, 0xFFFFFFFFUL, 0xFFFFFFFFUL };
        return emf_roh(dc, !fuell ? EMR_STROKEPATH : linie ? EMR_STROKEANDFILLPATH : EMR_FILLPATH, b, 4, 0, 0);
    }
    if (!(a = fertig(dc)))
        return FALSE;
    flach(a);
    if (linie && GetObjectA(GetCurrentObject(dc, OBJ_PEN), sizeof(lp), &lp) && lp.lopnWidth.x > 1) {
        POINT q[2];                     /* Stiftbreite im Massstab        */
        q[0].x = q[0].y = q[1].y = 0;
        q[1].x = lp.lopnWidth.x;
        LPtoDP(dc, q, 2);
        w = abs(q[1].x - q[0].x);
    }
    if ((c = ringe(a, &r)) != 0 && a->n) {
        sv = rein(a);
        if (fuell) {
            for (i = 0, nr = 0; i < r.nr; i++)
                nr += c[i] + 1;
            if ((r.nr <= 32 && nr <= 256) || !sv) {
                HGDIOBJ o = SelectObject(dc, GetStockObject(NULL_PEN));
                PolyPolygon(dc, a->p, c, r.nr);
                SelectObject(dc, o);
            } else
                rastern(&r, GetPolyFillMode(dc) == WINDING, 1, spanne, dc);
        }
        if (linie) {
            if (sv && w && w != lp.lopnWidth.x && (neu = CreatePen(lp.lopnStyle, w, lp.lopnColor)) != 0)
                SelectObject(dc, neu);
            for (i = 0, k = 0; i < r.nr; k += c[i++]) {
                Polyline(dc, a->p + k, c[i]);
                if (a->t[k + c[i] - 1] & PT_CLOSEFIGURE) {
                    POINT z[2];
                    z[0] = a->p[k + c[i] - 1];
                    z[1] = a->p[k];
                    if (z[0].x != z[1].x || z[0].y != z[1].y)
                        Polyline(dc, z, 2);
                }
            }
        }
        if (sv)
            RestoreDC(dc, sv);
        if (neu)
            DeleteObject(neu);
    }
    if (c)
        FREI(c);
    entf(a);
    return TRUE;
}
OL BOOL WINAPI FillPath(HDC dc) { return malen(dc, TRUE, FALSE); }
OL BOOL WINAPI StrokePath(HDC dc) { return malen(dc, FALSE, TRUE); }
OL BOOL WINAPI StrokeAndFillPath(HDC dc) { return malen(dc, TRUE, TRUE); }
OL HRGN WINAPI PathToRegion(HDC dc)
{
    struct path *a = fertig(dc);
    struct ringe r;
    int *c;
    HRGN h = 0;
    if (!a)
        return 0;
    flach(a);
    if ((c = ringe(a, &r)) != 0) {
        h = region(&r, GetPolyFillMode(dc) == WINDING);
        FREI(c);
    }
    entf(a);
    return h;
}
OL BOOL WINAPI SelectClipPath(HDC dc, int m)
{
    HRGN h;
    int k = m;
    if (emf_dc(dc))
        return emf_roh(dc, EMR_SELECTCLIPPATH, (u32 *)&k, 1, 0, 0);
    h = PathToRegion(dc);
    if (!h)
        return FALSE;
    k = ExtSelectClipRgn(dc, h, m);
    DeleteObject(h);
    return k != ERROR;
}
/* Umriss, den der Stift zieht: links hin, rechts zurueck, Ecken auf Gehrung
   (spitze abgeschnitten), Enden stumpf */
static void seite(struct path *o, const POINT *p, int n, BOOL ring, double w, BOOL rueck)
{
    int i, m = ring ? n : n, erst = 1;
    for (i = 0; i < m; i++) {
        int k = rueck ? m - 1 - i : i, d = rueck ? -1 : 1, va = k - d, na = k + d;
        double ax = 0, ay = 0, bx = 0, by = 0, l, x = p[k].x, y = p[k].y, c;
        BOOL v, h;
        if (ring) {
            va = (va + n) % n;
            na = (na + n) % n;
        }
        v = va >= 0 && va < n;
        h = na >= 0 && na < n;
        if (v) {
            ax = x - p[va].x; ay = y - p[va].y;
            l = wurzel(ax * ax + ay * ay);
            ax /= l; ay /= l;
        }
        if (h) {
            bx = p[na].x - x; by = p[na].y - y;
            l = wurzel(bx * bx + by * by);
            bx /= l; by /= l;
        }
        if (!v) ax = bx, ay = by;
        if (!h) bx = ax, by = ay;
        c = 1 + ax * bx + ay * by;
        if (c > 0.05) {                 /* Schnitt der beiden Kanten      */
            punkt(o, runde(x + w * (ay + by) / c), runde(y - w * (ax + bx) / c), erst && !(rueck && !ring) ? PT_MOVETO : PT_LINETO);
        } else {
            punkt(o, runde(x + w * ay), runde(y - w * ax), erst && !(rueck && !ring) ? PT_MOVETO : PT_LINETO);
            punkt(o, runde(x + w * by), runde(y - w * bx), PT_LINETO);
        }
        erst = 0;
    }
}
OL BOOL WINAPI WidenPath(HDC dc)
{
    struct path *a, n;
    LOGPEN lp;
    POINT q[2], *p;
    double w;
    int i, k, m;
    EMF(EMR_WIDENPATH);
    if (!(a = fertig(dc)))
        return FALSE;
    if (!GetObjectA(GetCurrentObject(dc, OBJ_PEN), sizeof(lp), &lp) || lp.lopnWidth.x <= 1)
        return fehler();
    q[0].x = q[0].y = q[1].y = 0;
    q[1].x = lp.lopnWidth.x;
    LPtoDP(dc, q, 2);
    w = abs(q[1].x - q[0].x) / 2.0;
    flach(a);
    n.p = 0; n.t = 0; n.n = n.max = 0;
    if (!a->n || !(p = ALLOC(a->n * sizeof(POINT))))
        return TRUE;
    for (i = 0; i < a->n; i = k) {
        BOOL ring;
        for (m = 0, k = i; k < a->n && (k == i || a->t[k] != PT_MOVETO); k++)
            if (!m || a->p[k].x != p[m - 1].x || a->p[k].y != p[m - 1].y)       /* doppelte weg */
                p[m++] = a->p[k];
        ring = (a->t[k - 1] & PT_CLOSEFIGURE) != 0;
        if (ring && m > 1 && p[0].x == p[m - 1].x && p[0].y == p[m - 1].y)
            m--;
        if (m < 2)
            continue;
        if (m < 3)
            ring = FALSE;
        seite(&n, p, m, ring, w, FALSE);
        if (ring)
            zu(&n);
        seite(&n, p, m, ring, w, TRUE);
        zu(&n);
    }
    FREI(p);
    weg(a);
    a->p = n.p; a->t = n.t; a->n = n.n; a->max = n.max;
    return TRUE;
}

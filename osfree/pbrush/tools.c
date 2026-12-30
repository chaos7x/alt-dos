/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): ein Verteiler
   statt dreier Zeiger je Werkzeug, Gummiband, Linienstaerke, gefuellte
   Formen; Kurve, Vieleck, freie Auswahl und Text waren nur Platzhalter.
   Neu: lose Auswahl, Rueckgaengig, Spiegeln und Drehen.
*/
/*
 * tools.c - Drawing tools, selection, undo (C89, Win16)
 */

#include "paint.h"
#include "tools.h"
#include "canvas.h"
#include "palette.h"
#include "textedit.h"
#include "file.h"
#include <stdlib.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MAX_POLY 200

extern PALETTE g_Palette;

static POINT s_ptFrom, s_ptTo;          /* Ziehen: Anfang, jetzt        */
static BOOL  s_bLeft;                   /* linke Taste: Vordergrundfarbe */
static BOOL  s_bShape;                  /* Gummiband sichtbar           */
static POINT s_pts[MAX_POLY];           /* Vieleck, freie Auswahl, Kurve */
static int   s_nPts;                    /* 0 = nichts angefangen        */

BOOL g_bHasSelection, g_bFloating;
RECT g_selRect;
static HBITMAP s_hbmSel;                /* Inhalt der losen Auswahl     */
static HRGN    s_hrgnSel;               /* Form ab 0,0, 0 = Rechteck    */
static BOOL    s_bMoving, s_bSelecting;

static HBITMAP s_hbmUndo;
static int     s_cxUndo, s_cyUndo;

static COLORREF Color(void)
{
    return s_bLeft ? Palette_GetForeColor(&g_Palette) : Palette_GetBackColor(&g_Palette);
}
static COLORREF OtherColor(void)
{
    return s_bLeft ? Palette_GetBackColor(&g_Palette) : Palette_GetForeColor(&g_Palette);
}

HBITMAP CopyBitmapPart(HDC hdcSrc, int x, int y, int cx, int cy)
{
    HBITMAP hbm = CreateCompatibleBitmap(g_Canvas.hdcMem, cx, cy);
    HDC hdc = hbm ? CreateCompatibleDC(g_Canvas.hdcMem) : NULL;
    HGDIOBJ hOld;
    if (!hdc)
    {
        if (hbm) DeleteObject(hbm);
        return NULL;
    }
    hOld = SelectObject(hdc, hbm);
    PatBlt(hdc, 0, 0, cx, cy, WHITENESS);       /* neben dem Bild       */
    BitBlt(hdc, 0, 0, cx, cy, hdcSrc, x, y, SRCCOPY);
    SelectObject(hdc, hOld);
    DeleteDC(hdc);
    return hbm;
}

/* ---------- Rueckgaengig ---------- */
void Undo_Free(void)
{
    if (s_hbmUndo) DeleteObject(s_hbmUndo);
    s_hbmUndo = NULL;
}

void Undo_Save(void)
{
    if (s_hbmUndo && s_cxUndo == g_Canvas.cxImage && s_cyUndo == g_Canvas.cyImage)
    {
        HDC hdc = CreateCompatibleDC(g_Canvas.hdcMem);
        HGDIOBJ hOld = SelectObject(hdc, s_hbmUndo);
        BitBlt(hdc, 0, 0, s_cxUndo, s_cyUndo, g_Canvas.hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdc, hOld);
        DeleteDC(hdc);
        return;
    }
    Undo_Free();
    s_cxUndo = g_Canvas.cxImage;
    s_cyUndo = g_Canvas.cyImage;
    s_hbmUndo = CopyBitmapPart(g_Canvas.hdcMem, 0, 0, s_cxUndo, s_cyUndo);
}

static void Sel_Forget(void)
{
    if (s_hbmSel) DeleteObject(s_hbmSel);
    if (s_hrgnSel) DeleteObject(s_hrgnSel);
    s_hbmSel = NULL;
    s_hrgnSel = NULL;
    g_bHasSelection = g_bFloating = s_bMoving = s_bSelecting = FALSE;
}

BOOL Undo_Swap(void)
{
    HBITMAP hbm;
    int cx, cy;

    if (!s_hbmUndo) return FALSE;
    Sel_Forget();
    hbm = g_Canvas.hBitmap;
    cx = g_Canvas.cxImage;
    cy = g_Canvas.cyImage;
    Canvas_Detach(&g_Canvas);
    g_Canvas.hBitmap = s_hbmUndo;               /* altes behalten       */
    Canvas_SetBitmap(&g_Canvas, s_hbmUndo, s_cxUndo, s_cyUndo);
    s_hbmUndo = hbm;
    s_cxUndo = cx;
    s_cyUndo = cy;
    Canvas_Invalidate(&g_Canvas);
    SetDirty(TRUE);
    return TRUE;
}

/* ---------- Auswahl ---------- */
/* Flaeche der Auswahl im Bild mit der Hintergrundfarbe fuellen */
static void Sel_EraseSource(void)
{
    HDC hdc = g_Canvas.hdcMem;
    HBRUSH hbr = CreateSolidBrush(Palette_GetBackColor(&g_Palette));
    if (s_hrgnSel)
    {
        OffsetRgn(s_hrgnSel, g_selRect.left, g_selRect.top);
        FillRgn(hdc, s_hrgnSel, hbr);
        OffsetRgn(s_hrgnSel, -g_selRect.left, -g_selRect.top);
    }
    else
        FillRect(hdc, &g_selRect, hbr);
    DeleteObject(hbr);
}

/* aus dem Bild loesen (zum Verschieben) */
static BOOL Sel_Lift(void)
{
    if (g_bFloating) return TRUE;
    s_hbmSel = CopyBitmapPart(g_Canvas.hdcMem, g_selRect.left, g_selRect.top,
                              g_selRect.right - g_selRect.left,
                              g_selRect.bottom - g_selRect.top);
    if (!s_hbmSel) return FALSE;
    Undo_Save();
    Sel_EraseSource();
    g_bFloating = TRUE;
    SetDirty(TRUE);
    return TRUE;
}

/* xImage, yImage: wo Bildpunkt 0,0 in hdc liegt */
void Sel_DrawFloating(HDC hdc, int xImage, int yImage)
{
    HDC hdcSel = CreateCompatibleDC(hdc);
    HGDIOBJ hOld = SelectObject(hdcSel, s_hbmSel);
    int x = g_selRect.left + xImage, y = g_selRect.top + yImage;
    if (s_hrgnSel)
    {
        OffsetRgn(s_hrgnSel, x, y);
        SelectClipRgn(hdc, s_hrgnSel);
        OffsetRgn(s_hrgnSel, -x, -y);
    }
    BitBlt(hdc, x, y, g_selRect.right - g_selRect.left, g_selRect.bottom - g_selRect.top,
           hdcSel, 0, 0, SRCCOPY);
    if (s_hrgnSel) SelectClipRgn(hdc, NULL);
    SelectObject(hdcSel, hOld);
    DeleteDC(hdcSel);
}

void Sel_Drop(void)
{
    if (g_bFloating) Sel_DrawFloating(g_Canvas.hdcMem, 0, 0);
    if (g_bHasSelection)
        Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
    Sel_Forget();
}

void Sel_SelectAll(void)
{
    Sel_Drop();
    SetRect(&g_selRect, 0, 0, g_Canvas.cxImage, g_Canvas.cyImage);
    g_bHasSelection = TRUE;
    Canvas_Invalidate(&g_Canvas);
}

void Sel_Clear(void)
{
    if (!g_bHasSelection) return;
    if (!g_bFloating)                   /* lose: das Loch ist schon da  */
    {
        Undo_Save();
        Sel_EraseSource();
    }
    SetDirty(TRUE);
    Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
    Sel_Forget();
}

HBITMAP Sel_GetBitmap(void)
{
    int cx, cy;
    HBITMAP hbm;
    HDC hdc;
    HGDIOBJ hOld;

    if (!g_bHasSelection) return NULL;
    cx = g_selRect.right - g_selRect.left;
    cy = g_selRect.bottom - g_selRect.top;
    if (!g_bFloating && !s_hrgnSel)
        return CopyBitmapPart(g_Canvas.hdcMem, g_selRect.left, g_selRect.top, cx, cy);
    hbm = CreateCompatibleBitmap(g_Canvas.hdcMem, cx, cy);
    if (!hbm) return NULL;
    hdc = CreateCompatibleDC(g_Canvas.hdcMem);
    hOld = SelectObject(hdc, hbm);
    PatBlt(hdc, 0, 0, cx, cy, WHITENESS);
    if (g_bFloating)
        Sel_DrawFloating(hdc, -g_selRect.left, -g_selRect.top);
    else
    {
        SelectClipRgn(hdc, s_hrgnSel);
        BitBlt(hdc, 0, 0, cx, cy, g_Canvas.hdcMem, g_selRect.left, g_selRect.top, SRCCOPY);
        SelectClipRgn(hdc, NULL);
    }
    SelectObject(hdc, hOld);
    DeleteDC(hdc);
    return hbm;
}

BOOL Sel_Paste(HBITMAP hbm)
{
    BITMAP bm;
    POINT pt;

    GetObject(hbm, sizeof(bm), (LPSTR)&bm);
    Sel_Drop();
    Undo_Save();
    if (bm.bmWidth > g_Canvas.cxImage || bm.bmHeight > g_Canvas.cyImage)
        if (MessageBox(g_hMainWnd,
                       T("Das Bild in der Zwischenablage ist gr\xF6\xDF" "er als die Zeichenfl\xE4" "che.\n"
                         "Zeichenfl\xE4" "che vergr\xF6\xDF" "ern?",
                         "The picture on the Clipboard is larger than the drawing area.\n"
                         "Enlarge the drawing area?"),
                       "Paintbrush", MB_YESNO | MB_ICONQUESTION) == IDYES)
            Canvas_ResizeImage(&g_Canvas, MIN(MAX_IMAGE, MAX(bm.bmWidth, g_Canvas.cxImage)),
                               MIN(MAX_IMAGE, MAX(bm.bmHeight, g_Canvas.cyImage)));
    pt.x = pt.y = 0;                    /* oben links im Sichtbaren     */
    Canvas_CanvasToImage(&g_Canvas, &pt);
    pt.x = MAX(0, pt.x);
    pt.y = MAX(0, pt.y);
    if (pt.x + bm.bmWidth > g_Canvas.cxImage) pt.x = MAX(0, g_Canvas.cxImage - bm.bmWidth);
    if (pt.y + bm.bmHeight > g_Canvas.cyImage) pt.y = MAX(0, g_Canvas.cyImage - bm.bmHeight);
    SetRect(&g_selRect, pt.x, pt.y, pt.x + bm.bmWidth, pt.y + bm.bmHeight);
    s_hbmSel = hbm;
    g_bHasSelection = g_bFloating = TRUE;
    SetDirty(TRUE);
    Canvas_Invalidate(&g_Canvas);
    return TRUE;
}

/* ---------- Zeichnen ---------- */
/* Kurve aus vier Punkten: Anfang, Ende, zwei Stuetzpunkte */
#define NCURVE 24
static void DrawCurve(HDC hdc, const POINT* p)
{
    static POINT q[NCURVE + 1];
    int i;
    for (i = 0; i <= NCURVE; i++)
    {
        long t = i, u = NCURVE - i;
        long a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        q[i].x = (int)((a * p[0].x + b * p[2].x + c * p[3].x + d * p[1].x) / (NCURVE * (long)(NCURVE * NCURVE)));
        q[i].y = (int)((a * p[0].y + b * p[2].y + c * p[3].y + d * p[1].y) / (NCURVE * (long)(NCURVE * NCURVE)));
    }
    Polyline(hdc, q, NCURVE + 1);
}

/* Form des Werkzeugs; bWnd: Fensterkoordinaten in der Vergroesserung
   (Gummiband), sonst Bildkoordinaten */
static void DrawShape(HDC hdc, BOOL bWnd)
{
    POINT a = s_ptFrom, b = s_ptTo, p[4];
    int z = bWnd ? g_Canvas.nZoom : 1, i, l, t, r, o;
    HPEN hPen = CreatePen(PS_SOLID, g_nWidth * z, Color());
    HBRUSH hbr = g_bFillShapes ? CreateSolidBrush(OtherColor()) : GetStockObject(NULL_BRUSH);
    HGDIOBJ hOldPen = SelectObject(hdc, hPen), hOldBrush = SelectObject(hdc, hbr);

    l = MIN(a.x, b.x); r = MAX(a.x, b.x) + 1;
    t = MIN(a.y, b.y); o = MAX(a.y, b.y) + 1;
    if (bWnd)
    {
        POINT c;
        c.x = l; c.y = t;
        Canvas_ImageToCanvas(&g_Canvas, &c);
        l = c.x; t = c.y;
        c.x = r; c.y = o;
        Canvas_ImageToCanvas(&g_Canvas, &c);
        r = c.x; o = c.y;
        Canvas_ImageToCanvas(&g_Canvas, &a);
        Canvas_ImageToCanvas(&g_Canvas, &b);
        a.x += z / 2; a.y += z / 2;
        b.x += z / 2; b.y += z / 2;
    }
    switch (g_nTool)
    {
    case TOOL_LINE:
        MoveTo(hdc, a.x, a.y);
        LineTo(hdc, b.x, b.y);
        if (z == 1) SetPixel(hdc, b.x, b.y, Color());   /* letzter Punkt */
        break;
    case TOOL_RECT:    Rectangle(hdc, l, t, r, o); break;
    case TOOL_ELLIPSE: Ellipse(hdc, l, t, r, o); break;
    case TOOL_RRECT:   RoundRect(hdc, l, t, r, o, 16 * z, 16 * z); break;
    case TOOL_BEZIER:
        for (i = 0; i < 4; i++)
        {
            p[i] = s_pts[i];
            if (bWnd)
            {
                Canvas_ImageToCanvas(&g_Canvas, &p[i]);
                p[i].x += z / 2;
                p[i].y += z / 2;
            }
        }
        DrawCurve(hdc, p);
        break;
    case TOOL_SHAPE:
    case TOOL_FREESEL:
        for (i = 0; i < s_nPts; i++)
        {
            p[0] = s_pts[i];
            if (bWnd)
            {
                Canvas_ImageToCanvas(&g_Canvas, &p[0]);
                p[0].x += z / 2;
                p[0].y += z / 2;
            }
            if (i) LineTo(hdc, p[0].x, p[0].y);
            else   MoveTo(hdc, p[0].x, p[0].y);
        }
        break;
    }
    SelectObject(hdc, hOldBrush);
    SelectObject(hdc, hOldPen);
    DeleteObject(hPen);
    if (g_bFillShapes) DeleteObject(hbr);
}

void Tool_Preview(HDC hdc)
{
    if (s_bShape) DrawShape(hdc, TRUE);
}

/* Bereich der angefangenen Form neu zeichnen */
static void InvalidateShape(void)
{
    RECT rc;
    int i;
    SetRect(&rc, MIN(s_ptFrom.x, s_ptTo.x), MIN(s_ptFrom.y, s_ptTo.y),
            MAX(s_ptFrom.x, s_ptTo.x), MAX(s_ptFrom.y, s_ptTo.y));
    if (g_nTool == TOOL_BEZIER || g_nTool == TOOL_SHAPE || g_nTool == TOOL_FREESEL)
        for (i = 0; i < (g_nTool == TOOL_BEZIER ? 4 : s_nPts); i++)
        {
            rc.left   = MIN(rc.left, s_pts[i].x);
            rc.top    = MIN(rc.top, s_pts[i].y);
            rc.right  = MAX(rc.right, s_pts[i].x);
            rc.bottom = MAX(rc.bottom, s_pts[i].y);
        }
    Canvas_InvalidateImage(&g_Canvas, &rc, g_nWidth + 1);
}

/* fertige Form ins Bild */
static void CommitShape(void)
{
    if (!s_bShape) return;
    InvalidateShape();
    Undo_Save();
    DrawShape(g_Canvas.hdcMem, FALSE);
    s_bShape = FALSE;
    SetDirty(TRUE);
}

static void CommitPolygon(void)
{
    if (g_nTool == TOOL_SHAPE && s_nPts > 2)
    {
        HDC hdc = g_Canvas.hdcMem;
        HPEN hPen = CreatePen(PS_SOLID, g_nWidth, Color());
        HBRUSH hbr = g_bFillShapes ? CreateSolidBrush(OtherColor()) : GetStockObject(NULL_BRUSH);
        HGDIOBJ hOldPen, hOldBrush;
        InvalidateShape();
        Undo_Save();
        hOldPen = SelectObject(hdc, hPen);
        hOldBrush = SelectObject(hdc, hbr);
        Polygon(hdc, s_pts, s_nPts);
        SelectObject(hdc, hOldBrush);
        SelectObject(hdc, hOldPen);
        DeleteObject(hPen);
        if (g_bFillShapes) DeleteObject(hbr);
        s_bShape = FALSE;
        SetDirty(TRUE);
    }
    else
        CommitShape();                  /* nur eine Kante               */
    s_nPts = 0;
}

void Tool_Finish(void)
{
    TextEdit_End(TRUE);
    if (g_nTool == TOOL_BEZIER) { CommitShape(); s_nPts = 0; }
    else if (g_nTool == TOOL_SHAPE) CommitPolygon();
}

BOOL Tool_Cancel(void)
{
    BOOL b = s_bShape || s_bSelecting || TextEdit_Wnd() != NULL || g_bHasSelection;
    TextEdit_End(FALSE);
    if (s_bShape) InvalidateShape();
    s_bShape = FALSE;
    s_nPts = 0;
    if (g_Canvas.bDrawing)
    {
        g_Canvas.bDrawing = FALSE;
        ReleaseCapture();
    }
    if (s_bSelecting) { Sel_Forget(); Canvas_Invalidate(&g_Canvas); }
    s_bMoving = FALSE;
    Sel_Drop();
    return b;
}

/* Quadrat der Seite n um den Punkt */
static void Dab(int x, int y, int n, HBRUSH hbr)
{
    RECT rc;
    rc.left = x - n / 2;
    rc.top = y - n / 2;
    rc.right = rc.left + n;
    rc.bottom = rc.top + n;
    FillRect(g_Canvas.hdcMem, &rc, hbr);
}

/* freihaendig von s_ptFrom nach x,y */
static void Stroke(int x, int y)
{
    int dx = x - s_ptFrom.x, dy = y - s_ptFrom.y, n, i, nSize;
    HDC hdc = g_Canvas.hdcMem;
    RECT rc;

    SetRect(&rc, s_ptFrom.x, s_ptFrom.y, x, y);
    if (g_nTool == TOOL_AIRBRUSH)
    {
        COLORREF cr = Color();
        int nRad = 4 + g_nWidth * 2;
        for (i = 0; i < 6 + 3 * nRad; i++)
        {
            int rx = rand() % (2 * nRad + 1) - nRad, ry = rand() % (2 * nRad + 1) - nRad;
            if (rx * rx + ry * ry <= nRad * nRad)
                SetPixel(hdc, x + rx, y + ry, cr);
        }
        nSize = nRad;
    }
    else if (g_nTool == TOOL_PEN)
    {
        HPEN hPen = CreatePen(PS_SOLID, 1, Color());
        HGDIOBJ hOld = SelectObject(hdc, hPen);
        MoveTo(hdc, s_ptFrom.x, s_ptFrom.y);
        LineTo(hdc, x, y);
        SetPixel(hdc, x, y, Color());
        SelectObject(hdc, hOld);
        DeleteObject(hPen);
        nSize = 1;
    }
    else                                /* Pinsel, Radiergummi          */
    {
        HBRUSH hbr = CreateSolidBrush(g_nTool == TOOL_ERASER ?
                                      Palette_GetBackColor(&g_Palette) : Color());
        nSize = g_nTool == TOOL_ERASER ? 6 + 2 * g_nWidth : 2 + 2 * g_nWidth;
        n = MAX(abs(dx), abs(dy));
        for (i = 0; i <= n; i++)
            Dab(s_ptFrom.x + (n ? (int)((long)dx * i / n) : 0),
                s_ptFrom.y + (n ? (int)((long)dy * i / n) : 0), nSize, hbr);
        DeleteObject(hbr);
    }
    Canvas_InvalidateImage(&g_Canvas, &rc, nSize + 1);
    s_ptFrom.x = x;
    s_ptFrom.y = y;
}

static int Clamp(int v, int nMax) { return v < 0 ? 0 : v > nMax ? nMax : v; }

static void SelectionFromPoints(void)
{
    int i;
    RECT rc;
    if (s_nPts < 3) return;
    SetRect(&rc, s_pts[0].x, s_pts[0].y, s_pts[0].x, s_pts[0].y);
    for (i = 1; i < s_nPts; i++)
    {
        rc.left   = MIN(rc.left, s_pts[i].x);
        rc.top    = MIN(rc.top, s_pts[i].y);
        rc.right  = MAX(rc.right, s_pts[i].x);
        rc.bottom = MAX(rc.bottom, s_pts[i].y);
    }
    if (rc.right - rc.left < 2 || rc.bottom - rc.top < 2) return;
    for (i = 0; i < s_nPts; i++)
    {
        s_pts[i].x -= rc.left;
        s_pts[i].y -= rc.top;
    }
    s_hrgnSel = CreatePolygonRgn(s_pts, s_nPts, ALTERNATE);
    if (!s_hrgnSel) return;
    g_selRect = rc;
    g_bHasSelection = TRUE;
}

void Tool_Down(int x, int y, BOOL left)
{
    POINT pt;
    int cx = g_Canvas.cxImage, cy = g_Canvas.cyImage;

    pt.x = x;
    pt.y = y;
    if (g_nTool != TOOL_BEZIER && g_nTool != TOOL_SHAPE)
        s_bLeft = left;

    if (g_nTool == TOOL_SELECT || g_nTool == TOOL_FREESEL)
    {
        if (g_bHasSelection && PtInRect(&g_selRect, pt) && Sel_Lift())
        {
            s_bMoving = TRUE;
            s_ptFrom = pt;
            return;
        }
        Sel_Drop();
        s_bSelecting = TRUE;
        s_ptFrom = s_ptTo = pt;
        s_pts[0] = pt;
        s_nPts = 1;
        return;
    }
    Sel_Drop();
    switch (g_nTool)
    {
    case TOOL_PEN:
    case TOOL_BRUSH:
    case TOOL_ERASER:
    case TOOL_AIRBRUSH:
        Undo_Save();
        SetDirty(TRUE);
        s_ptFrom = pt;
        Stroke(x, y);
        break;

    case TOOL_LINE:
    case TOOL_RECT:
    case TOOL_ELLIPSE:
    case TOOL_RRECT:
        s_ptFrom = s_ptTo = pt;
        s_bShape = TRUE;
        InvalidateShape();
        break;

    case TOOL_BEZIER:                   /* Linie ziehen, dann zweimal   */
        if (!s_nPts)                    /* an ihr ziehen                */
        {
            s_bLeft = left;
            s_ptFrom = s_ptTo = pt;
            s_pts[0] = s_pts[1] = s_pts[2] = s_pts[3] = pt;
            s_nPts = 2;
            s_bShape = TRUE;
        }
        else
            Tool_Move(x, y, left);
        break;

    case TOOL_SHAPE:                    /* Ecke fuer Ecke               */
        if (!s_nPts)
        {
            s_bLeft = left;
            s_ptFrom = pt;
            s_pts[0] = pt;
            s_nPts = 1;
            s_bShape = TRUE;
        }
        if (s_nPts < MAX_POLY)
            s_pts[s_nPts++] = pt;
        s_ptTo = pt;
        InvalidateShape();
        break;

    case TOOL_FILL:
        if (x >= 0 && x < cx && y >= 0 && y < cy)
        {
            HDC hdc = g_Canvas.hdcMem;
            HBRUSH hbr = CreateSolidBrush(Color());
            HGDIOBJ hOld;
            SetCursor(LoadCursor(NULL, IDC_WAIT));
            Undo_Save();
            hOld = SelectObject(hdc, hbr);
            ExtFloodFill(hdc, x, y, GetPixel(hdc, x, y), FLOODFILLSURFACE);
            SelectObject(hdc, hOld);
            DeleteObject(hbr);
            SetDirty(TRUE);
            Canvas_Invalidate(&g_Canvas);
        }
        break;

    case TOOL_COLORPICK:
        if (x >= 0 && x < cx && y >= 0 && y < cy)
        {
            COLORREF cr = GetPixel(g_Canvas.hdcMem, x, y) & 0xFFFFFFL;
            if (left) Palette_SetForeColor(&g_Palette, cr);
            else      Palette_SetBackColor(&g_Palette, cr);
        }
        break;

    case TOOL_ZOOM:
        if (left ? g_Canvas.nZoom < 8 : g_Canvas.nZoom > 1)
            Canvas_SetZoom(&g_Canvas, left ? g_Canvas.nZoom * 2 : g_Canvas.nZoom / 2, x, y);
        break;
    }
}

void Tool_Move(int x, int y, BOOL left)
{
    POINT pt;
    pt.x = x;
    pt.y = y;

    switch (g_nTool)
    {
    case TOOL_SELECT:
    case TOOL_FREESEL:
        if (s_bMoving)
        {
            Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
            OffsetRect(&g_selRect, x - s_ptFrom.x, y - s_ptFrom.y);
            s_ptFrom = pt;
            Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
        }
        else if (s_bSelecting && g_nTool == TOOL_SELECT)
        {
            x = Clamp(x, g_Canvas.cxImage - 1);
            y = Clamp(y, g_Canvas.cyImage - 1);
            Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
            SetRect(&g_selRect, MIN(s_ptFrom.x, x), MIN(s_ptFrom.y, y),
                    MAX(s_ptFrom.x, x) + 1, MAX(s_ptFrom.y, y) + 1);
            g_bHasSelection = TRUE;
            Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
        }
        else if (s_bSelecting && s_nPts < MAX_POLY)
        {
            pt.x = Clamp(x, g_Canvas.cxImage);
            pt.y = Clamp(y, g_Canvas.cyImage);
            /* nur alle paar Punkte, sonst reicht das Feld nicht weit */
            if (abs(pt.x - s_pts[s_nPts - 1].x) + abs(pt.y - s_pts[s_nPts - 1].y) >
                (s_nPts > MAX_POLY / 2 ? 8 : 3))
            {
                s_pts[s_nPts++] = pt;
                s_ptTo = pt;
                s_bShape = TRUE;
                InvalidateShape();
            }
        }
        break;

    case TOOL_PEN:
    case TOOL_BRUSH:
    case TOOL_ERASER:
    case TOOL_AIRBRUSH:
        Stroke(x, y);
        break;

    case TOOL_LINE:
    case TOOL_RECT:
    case TOOL_ELLIPSE:
    case TOOL_RRECT:
        InvalidateShape();
        s_ptTo = pt;
        InvalidateShape();
        break;

    case TOOL_BEZIER:
        if (!s_nPts) break;
        InvalidateShape();
        if (s_nPts == 2)
        {
            s_ptTo = pt;
            s_pts[1] = s_pts[3] = pt;
        }
        else if (s_nPts == 3)
            s_pts[2] = s_pts[3] = pt;
        else
            s_pts[3] = pt;
        InvalidateShape();
        break;

    case TOOL_SHAPE:
        if (s_nPts < 2) break;
        InvalidateShape();
        s_pts[s_nPts - 1] = s_ptTo = pt;
        InvalidateShape();
        break;
    }
}

void Tool_Up(int x, int y, BOOL left)
{
    switch (g_nTool)
    {
    case TOOL_SELECT:
    case TOOL_FREESEL:
        if (s_bSelecting && g_nTool == TOOL_FREESEL)
        {
            if (s_bShape) InvalidateShape();
            s_bShape = FALSE;
            SelectionFromPoints();
        }
        s_nPts = 0;
        if (s_bSelecting && g_bHasSelection)
            Canvas_InvalidateImage(&g_Canvas, &g_selRect, 1);
        s_bMoving = s_bSelecting = FALSE;
        break;

    case TOOL_LINE:
    case TOOL_RECT:
    case TOOL_ELLIPSE:
    case TOOL_RRECT:
        Tool_Move(x, y, left);
        CommitShape();
        break;

    case TOOL_BEZIER:
        if (!s_nPts) break;
        Tool_Move(x, y, left);
        if (++s_nPts > 4)
        {
            CommitShape();
            s_nPts = 0;
        }
        break;

    case TOOL_SHAPE:
        if (s_nPts > 3 && abs(x - s_pts[0].x) < 5 && abs(y - s_pts[0].y) < 5)
        {
            InvalidateShape();
            s_nPts--;                   /* zurueck am Anfang: fertig    */
            CommitPolygon();
        }
        else if (s_nPts >= MAX_POLY)
            CommitPolygon();
        break;

    case TOOL_TEXT:
        if (left && x >= 0 && y >= 0 && x < g_Canvas.cxImage && y < g_Canvas.cyImage)
            TextEdit_Begin(x, y);
        break;
    }
}

void Tool_DblClk(int x, int y, BOOL left)
{
    if (g_nTool == TOOL_SHAPE && s_nPts)
        CommitPolygon();                /* Doppelklick schliesst        */
    else if (g_nTool != TOOL_BEZIER)
    {
        g_Canvas.bLeft = g_Canvas.bDrawing = TRUE;
        SetCapture(g_Canvas.hWnd);
        Tool_Down(x, y, left);
    }
}

/* ---------- ganzes Bild ---------- */
void Image_Invert(void)
{
    RECT rc;
    Undo_Save();
    SetRect(&rc, 0, 0, g_Canvas.cxImage, g_Canvas.cyImage);
    InvertRect(g_Canvas.hdcMem, &rc);
    SetDirty(TRUE);
    Canvas_Invalidate(&g_Canvas);
}

void Image_Clear(void)
{
    RECT rc;
    HBRUSH hbr = CreateSolidBrush(Palette_GetBackColor(&g_Palette));
    Undo_Save();
    SetRect(&rc, 0, 0, g_Canvas.cxImage, g_Canvas.cyImage);
    FillRect(g_Canvas.hdcMem, &rc, hbr);
    DeleteObject(hbr);
    SetDirty(TRUE);
    Canvas_Invalidate(&g_Canvas);
}

/* Spiegeln Zeile fuer Zeile (bHorz: Spalten vertauschen) */
void Image_Flip(BOOL bHorz)
{
    int cx = g_Canvas.cxImage, cy = g_Canvas.cyImage, i;
    HBITMAP hbm;
    HDC hdc;
    HGDIOBJ hOld;

    Undo_Save();
    hbm = CreateCompatibleBitmap(g_Canvas.hdcMem, cx, cy);
    if (!hbm)
    {
        Paint_Error(T("Nicht genug Speicher.", "Not enough memory."));
        return;
    }
    hdc = CreateCompatibleDC(g_Canvas.hdcMem);
    hOld = SelectObject(hdc, hbm);
    if (bHorz)
        for (i = 0; i < cx; i++)
            BitBlt(hdc, cx - 1 - i, 0, 1, cy, g_Canvas.hdcMem, i, 0, SRCCOPY);
    else
        for (i = 0; i < cy; i++)
            BitBlt(hdc, 0, cy - 1 - i, cx, 1, g_Canvas.hdcMem, 0, i, SRCCOPY);
    SelectObject(hdc, hOld);
    DeleteDC(hdc);
    Canvas_SetBitmap(&g_Canvas, hbm, cx, cy);
    SetDirty(TRUE);
}

/* Drehen um 90 Grad im Uhrzeigersinn ueber ein DIB im Speicher. Globale
   Bloecke ueber 64 KB liegen in Kacheln im Abstand 8 (__AHINCR) */
#ifdef K7_WINDOWS_H                     /* AT-DOS 7.x: Speicher am Stueck     */
#define HP(p, o) (((BYTE*)(p))[o])
#else
#define HP(p, o) (*(BYTE FAR*)MAKELP(HIWORD(p) + (HIWORD(o) << 3), LOWORD(o)))
#endif
static BOOL Rotate90(void)
{
    int cx = g_Canvas.cxImage, cy = g_Canvas.cyImage, nBits = File_ScreenBits();
    int nByte, x, y, k;
    DWORD dwS, dwD, dwRowS, dwRowD;
    static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi;
    HGLOBAL hS, hD;
    LPSTR pS, pD;
    HBITMAP hbm;
    BOOL bOk = FALSE;

    if (nBits < 8) nBits = 8;
    nByte = nBits / 8;
    dwRowS = ((DWORD)cx * nByte + 3) & ~3L;
    dwRowD = ((DWORD)cy * nByte + 3) & ~3L;
    hbm = CreateCompatibleBitmap(g_Canvas.hdcMem, cy, cx);
    hS = GlobalAlloc(GMEM_MOVEABLE, dwRowS * cy);
    hD = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, dwRowD * cx);
    if (hbm && hS && hD)
    {
        pS = GlobalLock(hS);
        pD = GlobalLock(hD);
        bi.h.biSize = sizeof(bi.h);
        bi.h.biWidth = cx;
        bi.h.biHeight = cy;
        bi.h.biPlanes = 1;
        bi.h.biBitCount = nBits;
        bi.h.biCompression = BI_RGB;
        bi.h.biSizeImage = bi.h.biClrUsed = bi.h.biClrImportant = 0;
        Canvas_Detach(&g_Canvas);
        bOk = GetDIBits(g_Canvas.hdcMem, g_Canvas.hBitmap, 0, cy, pS,
                        (LPBITMAPINFO)&bi, DIB_RGB_COLORS) == cy;
        Canvas_Attach(&g_Canvas);
        /* Zeilen stehen unten zuerst: Ziel (y, Zeile x von oben) */
        for (y = 0; bOk && y < cy; y++)
        {
            dwS = dwRowS * y;                   /* Zeile cy-1-y von oben */
            dwD = dwRowD * (cx - 1) + (DWORD)y * nByte;
            for (x = 0; x < cx; x++)
            {
                for (k = 0; k < nByte; k++)
                    HP(pD, dwD + k) = HP(pS, dwS + k);
                dwS += nByte;
                dwD -= dwRowD;
            }
        }
        bi.h.biWidth = cy;
        bi.h.biHeight = cx;
        if (bOk)
            bOk = SetDIBits(g_Canvas.hdcMem, hbm, 0, cx, pD,
                            (LPBITMAPINFO)&bi, DIB_RGB_COLORS) == cx;
        GlobalUnlock(hS);
        GlobalUnlock(hD);
    }
    if (hS) GlobalFree(hS);
    if (hD) GlobalFree(hD);
    if (!bOk)
    {
        if (hbm) DeleteObject(hbm);
        Paint_Error(T("Nicht genug Speicher.", "Not enough memory."));
        return FALSE;
    }
    Canvas_SetBitmap(&g_Canvas, hbm, cy, cx);
    return TRUE;
}

void Image_Rotate(int nAngle)
{
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    Undo_Save();
    if (nAngle != 180 && !Rotate90())
        return;
    if (nAngle != 90)                   /* Undo_Save dort sichert sonst  */
    {                                   /* den Zwischenstand             */
        HBITMAP hbm = s_hbmUndo;
        int cx = s_cxUndo, cy = s_cyUndo;
        s_hbmUndo = NULL;
        Image_Flip(TRUE);
        Image_Flip(FALSE);
        Undo_Free();
        s_hbmUndo = hbm;
        s_cxUndo = cx;
        s_cyUndo = cy;
    }
    SetDirty(TRUE);
    Canvas_Invalidate(&g_Canvas);
}

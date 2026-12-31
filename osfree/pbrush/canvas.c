/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): zeichnet nur den
   ungueltigen Bereich, Rollbalken wie Win16 (Lage in LOWORD(lParam)),
   Gummiband und lose Auswahl, Groesse nur rechts und unten ziehbar.
*/
/*
 * canvas.c - Image area with selection drawing (C89, Win16)
 */

#include "paint.h"
#include "canvas.h"
#include "tools.h"
#include "textedit.h"
#include <string.h>

CANVAS g_Canvas;

static HCURSOR g_hCurPen, g_hCurAirbrush, g_hCurFill, g_hCurColor;

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

void Canvas_ImageToCanvas(CANVAS* pCanvas, POINT* pt)
{
    pt->x = pt->x * pCanvas->nZoom + GRIP_SIZE - pCanvas->nHorzPos;
    pt->y = pt->y * pCanvas->nZoom + GRIP_SIZE - pCanvas->nVertPos;
}

static int DivFloor(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

void Canvas_CanvasToImage(CANVAS* pCanvas, POINT* pt)
{
    pt->x = DivFloor(pt->x - GRIP_SIZE + pCanvas->nHorzPos, pCanvas->nZoom);
    pt->y = DivFloor(pt->y - GRIP_SIZE + pCanvas->nVertPos, pCanvas->nZoom);
}

void Canvas_GetImageRectInCanvas(CANVAS* pCanvas, RECT* rc)
{
    rc->left   = GRIP_SIZE - pCanvas->nHorzPos;
    rc->top    = GRIP_SIZE - pCanvas->nVertPos;
    rc->right  = rc->left + pCanvas->cxImage * pCanvas->nZoom;
    rc->bottom = rc->top  + pCanvas->cyImage * pCanvas->nZoom;
}

static int HitTest(CANVAS* pCanvas, POINT pt)
{
    RECT rc;
    BOOL bRight, bBottom;
    Canvas_GetImageRectInCanvas(pCanvas, &rc);
    if (PtInRect(&rc, pt))
        return HIT_INNER;
    bRight  = pt.x >= rc.right && pt.x < rc.right + GRIP_SIZE;
    bBottom = pt.y >= rc.bottom && pt.y < rc.bottom + GRIP_SIZE;
    if (bRight && bBottom)
        return HIT_LOWER_RIGHT;
    if (bRight && pt.y >= rc.top && pt.y < rc.bottom)
        return HIT_MIDDLE_RIGHT;
    if (bBottom && pt.x >= rc.left && pt.x < rc.right)
        return HIT_LOWER_CENTER;
    return HIT_NONE;
}

static void DrawGrip(HDC hdc, int x, int y)
{
    HGDIOBJ hOldPen = SelectObject(hdc, GetStockObject(BLACK_PEN));
    HGDIOBJ hOldBrush = SelectObject(hdc, GetStockObject(WHITE_BRUSH));
    Rectangle(hdc, x, y, x + GRIP_SIZE, y + GRIP_SIZE);
    SelectObject(hdc, hOldBrush);
    SelectObject(hdc, hOldPen);
}

static void DrawXorRect(HDC hdc, const RECT* rc)
{
    HPEN hPen = CreatePen(PS_DOT, 1, RGB(0, 0, 0));
    int oldROP = SetROP2(hdc, R2_NOTXORPEN);
    HGDIOBJ hOldPen = SelectObject(hdc, hPen);
    HGDIOBJ hOldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    int oldBk = SetBkMode(hdc, TRANSPARENT);
    Rectangle(hdc, rc->left, rc->top, rc->right, rc->bottom);
    SetBkMode(hdc, oldBk);
    SelectObject(hdc, hOldBrush);
    SelectObject(hdc, hOldPen);
    SetROP2(hdc, oldROP);
    DeleteObject(hPen);
}

static void UpdateScrollRange(CANVAS* pCanvas)
{
    RECT rc;
    static BOOL bBusy = FALSE;          /* SetScrollRange kann WM_SIZE  */
    int i;                              /* ausloesen                    */

    if (bBusy)
        return;
    bBusy = TRUE;
    for (i = 0; i < 2; i++)             /* ein Balken aendert den Platz */
    {                                   /* fuer den anderen             */
        GetClientRect(pCanvas->hWnd, &rc);
        pCanvas->nHorzPage = rc.right;
        pCanvas->nVertPage = rc.bottom;
        pCanvas->nHorzMax  = MAX(0, pCanvas->cxImage * pCanvas->nZoom + 2 * GRIP_SIZE - rc.right);
        pCanvas->nVertMax  = MAX(0, pCanvas->cyImage * pCanvas->nZoom + 2 * GRIP_SIZE - rc.bottom);
        pCanvas->nHorzPos  = MIN(pCanvas->nHorzPos, pCanvas->nHorzMax);
        pCanvas->nVertPos  = MIN(pCanvas->nVertPos, pCanvas->nVertMax);
        SetScrollRange(pCanvas->hWnd, SB_HORZ, 0, pCanvas->nHorzMax, FALSE);
        SetScrollRange(pCanvas->hWnd, SB_VERT, 0, pCanvas->nVertMax, FALSE);
    }
    SetScrollPos(pCanvas->hWnd, SB_HORZ, pCanvas->nHorzPos, TRUE);
    SetScrollPos(pCanvas->hWnd, SB_VERT, pCanvas->nVertPos, TRUE);
    bBusy = FALSE;
    InvalidateRect(pCanvas->hWnd, NULL, FALSE);
}

BOOL Canvas_Init(CANVAS* pCanvas, HWND hParent, HINSTANCE hInst)
{
    HDC hdc;
    HBITMAP hbm;

    memset(pCanvas, 0, sizeof(CANVAS));
    pCanvas->nZoom = 1;
    pCanvas->hWnd = CreateWindow("CanvasClass", "",
        WS_CHILD | WS_VISIBLE | WS_HSCROLL | WS_VSCROLL | WS_CLIPCHILDREN,
        0, 0, 0, 0, hParent, NULL, hInst, NULL);
    if (!pCanvas->hWnd)
        return FALSE;

    hdc = GetDC(pCanvas->hWnd);
    pCanvas->hdcMem = CreateCompatibleDC(hdc);
    hbm = CreateCompatibleBitmap(hdc, 400, 300);
    ReleaseDC(pCanvas->hWnd, hdc);
    if (!pCanvas->hdcMem || !hbm)
        return FALSE;
    pCanvas->hBitmap = hbm;
    pCanvas->cxImage = 400;
    pCanvas->cyImage = 300;
    pCanvas->hbmOld  = SelectObject(pCanvas->hdcMem, hbm);
    PatBlt(pCanvas->hdcMem, 0, 0, 400, 300, WHITENESS);

    g_hCurPen      = LoadCursor(hInst, MAKEINTRESOURCE(IDC_PEN_CURSOR));
    g_hCurAirbrush = LoadCursor(hInst, MAKEINTRESOURCE(IDC_AIRBRUSH_CURSOR));
    g_hCurFill     = LoadCursor(hInst, MAKEINTRESOURCE(IDC_FILL_CURSOR));
    g_hCurColor    = LoadCursor(hInst, MAKEINTRESOURCE(IDC_COLOR_CURSOR));

    UpdateScrollRange(pCanvas);
    return TRUE;
}

/* GetDIBits, SetDIBits: die Bitmap darf in keinem DC stecken */
void Canvas_Detach(CANVAS* pCanvas) { SelectObject(pCanvas->hdcMem, pCanvas->hbmOld); }
void Canvas_Attach(CANVAS* pCanvas) { SelectObject(pCanvas->hdcMem, pCanvas->hBitmap); }

void Canvas_Free(CANVAS* pCanvas)
{
    if (pCanvas->hdcMem)
    {
        Canvas_Detach(pCanvas);
        DeleteDC(pCanvas->hdcMem);
    }
    if (pCanvas->hBitmap) DeleteObject(pCanvas->hBitmap);
    pCanvas->hBitmap = NULL;
    pCanvas->hdcMem = NULL;
}

/* neues Bild einsetzen, das alte loeschen */
void Canvas_SetBitmap(CANVAS* pCanvas, HBITMAP hbm, int cx, int cy)
{
    SelectObject(pCanvas->hdcMem, hbm);
    if (pCanvas->hBitmap != hbm)
        DeleteObject(pCanvas->hBitmap);
    pCanvas->hBitmap = hbm;
    pCanvas->cxImage = cx;
    pCanvas->cyImage = cy;
    UpdateScrollRange(pCanvas);
}

BOOL Canvas_ResizeImage(CANVAS* pCanvas, int cx, int cy)
{
    HBITMAP hNew;
    HDC hdcNew;
    HGDIOBJ hOld;

    hNew = CreateCompatibleBitmap(pCanvas->hdcMem, cx, cy);
    hdcNew = hNew ? CreateCompatibleDC(pCanvas->hdcMem) : NULL;
    if (!hdcNew)
    {
        if (hNew) DeleteObject(hNew);
        Paint_Error(T("Nicht genug Speicher f\xFCr ein Bild dieser Gr\xF6\xDF" "e.",
                      "Not enough memory for a picture of this size."));
        return FALSE;
    }
    hOld = SelectObject(hdcNew, hNew);
    PatBlt(hdcNew, 0, 0, cx, cy, WHITENESS);
    BitBlt(hdcNew, 0, 0, MIN(pCanvas->cxImage, cx), MIN(pCanvas->cyImage, cy),
           pCanvas->hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcNew, hOld);
    DeleteDC(hdcNew);
    Canvas_SetBitmap(pCanvas, hNew, cx, cy);
    return TRUE;
}

void Canvas_Invalidate(CANVAS* pCanvas)
{
    InvalidateRect(pCanvas->hWnd, NULL, FALSE);
}

/* Bereich in Bildkoordinaten (Ecken beliebig), nExtra Punkte Zugabe */
void Canvas_InvalidateImage(CANVAS* pCanvas, const RECT* prc, int nExtra)
{
    RECT rc;
    POINT pt;
    pt.x = MIN(prc->left, prc->right) - nExtra;
    pt.y = MIN(prc->top, prc->bottom) - nExtra;
    Canvas_ImageToCanvas(pCanvas, &pt);
    rc.left = pt.x;
    rc.top = pt.y;
    pt.x = MAX(prc->left, prc->right) + nExtra + 1;
    pt.y = MAX(prc->top, prc->bottom) + nExtra + 1;
    Canvas_ImageToCanvas(pCanvas, &pt);
    rc.right = pt.x;
    rc.bottom = pt.y;
    InvalidateRect(pCanvas->hWnd, &rc, FALSE);
}

/* Bildpunkt x,y kommt in die Mitte */
void Canvas_SetZoom(CANVAS* pCanvas, int nZoom, int x, int y)
{
    pCanvas->nZoom = nZoom;
    pCanvas->nHorzPos = MAX(0, x * nZoom + GRIP_SIZE - pCanvas->nHorzPage / 2);
    pCanvas->nVertPos = MAX(0, y * nZoom + GRIP_SIZE - pCanvas->nVertPage / 2);
    UpdateScrollRange(pCanvas);
}

void Canvas_SetGrid(CANVAS* pCanvas, BOOL bShow)
{
    pCanvas->bGrid = bShow;
    Canvas_Invalidate(pCanvas);
}

static HCURSOR ToolCursor(void)
{
    HCURSOR hCur = NULL;
    switch (g_nTool)
    {
    case TOOL_PEN:       hCur = g_hCurPen; break;
    case TOOL_AIRBRUSH:  hCur = g_hCurAirbrush; break;
    case TOOL_FILL:      hCur = g_hCurFill; break;
    case TOOL_COLORPICK:
    case TOOL_ZOOM:      hCur = g_hCurColor; break;
    case TOOL_TEXT:      return LoadCursor(NULL, IDC_IBEAM);
    }
    return hCur ? hCur : LoadCursor(NULL, IDC_CROSS);
}

static void PaintCanvas(CANVAS* pCanvas, HDC hdcWnd, const RECT* prc)
{
    HDC hdc, hdcPart = NULL;
    HBITMAP hbm, hbmPart = NULL;
    HGDIOBJ hOld, hOldPart = NULL;
    RECT rcImg, rcVis, rc;
    POINT a, b;
    int z = pCanvas->nZoom, i;

    /* Puffer in der Groesse des Ausschnitts, Koordinaten wie im Fenster */
    hdc = CreateCompatibleDC(hdcWnd);
    hbm = CreateCompatibleBitmap(hdcWnd, prc->right - prc->left, prc->bottom - prc->top);
    if (!hdc || !hbm)
    {
        if (hbm) DeleteObject(hbm);
        if (hdc) DeleteDC(hdc);
        return;
    }
    hOld = SelectObject(hdc, hbm);
    SetWindowOrg(hdc, prc->left, prc->top);
    FillRect(hdc, prc, GetStockObject(LTGRAY_BRUSH));

    Canvas_GetImageRectInCanvas(pCanvas, &rcImg);
    if (IntersectRect(&rcVis, prc, &rcImg))
    {
        a.x = rcVis.left;                       /* ganze Bildpunkte     */
        a.y = rcVis.top;
        b.x = rcVis.right - 1;
        b.y = rcVis.bottom - 1;
        Canvas_CanvasToImage(pCanvas, &a);
        Canvas_CanvasToImage(pCanvas, &b);
        b.x -= a.x - 1;
        b.y -= a.y - 1;
        rc.left = a.x;
        rc.top = a.y;
        Canvas_ImageToCanvas(pCanvas, (POINT*)&rc.left);
        if (g_bFloating)                        /* Auswahl darueberlegen */
        {
            hdcPart = CreateCompatibleDC(hdcWnd);
            hbmPart = CreateCompatibleBitmap(hdcWnd, b.x, b.y);
        }
        if (hdcPart && hbmPart)
        {
            hOldPart = SelectObject(hdcPart, hbmPart);
            BitBlt(hdcPart, 0, 0, b.x, b.y, pCanvas->hdcMem, a.x, a.y, SRCCOPY);
            Sel_DrawFloating(hdcPart, -a.x, -a.y);
            StretchBlt(hdc, rc.left, rc.top, b.x * z, b.y * z,
                       hdcPart, 0, 0, b.x, b.y, SRCCOPY);
            SelectObject(hdcPart, hOldPart);
        }
        else if (z == 1)
            BitBlt(hdc, rc.left, rc.top, b.x, b.y, pCanvas->hdcMem, a.x, a.y, SRCCOPY);
        else
            StretchBlt(hdc, rc.left, rc.top, b.x * z, b.y * z,
                       pCanvas->hdcMem, a.x, a.y, b.x, b.y, SRCCOPY);
        if (hbmPart) DeleteObject(hbmPart);
        if (hdcPart) DeleteDC(hdcPart);

        if (pCanvas->bGrid && z >= 4)
        {
            HPEN hPen = CreatePen(PS_SOLID, 1, RGB(128, 128, 128));
            HGDIOBJ hOldPen = SelectObject(hdc, hPen);
            for (i = rc.left; i < rcVis.right; i += z)
            {
                MoveTo(hdc, i, rcVis.top);
                LineTo(hdc, i, rcVis.bottom);
            }
            for (i = rc.top; i < rcVis.bottom; i += z)
            {
                MoveTo(hdc, rcVis.left, i);
                LineTo(hdc, rcVis.right, i);
            }
            SelectObject(hdc, hOldPen);
            DeleteObject(hPen);
        }

        SaveDC(hdc);                            /* nicht neben das Bild  */
        IntersectClipRect(hdc, rcImg.left, rcImg.top,
                          rcImg.right, rcImg.bottom);
        Tool_Preview(hdc);
        if (g_bHasSelection)
        {
            rc = g_selRect;
            Canvas_ImageToCanvas(pCanvas, (POINT*)&rc.left);
            Canvas_ImageToCanvas(pCanvas, (POINT*)&rc.right);
            DrawXorRect(hdc, &rc);
        }
        RestoreDC(hdc, -1);
    }

    DrawGrip(hdc, rcImg.right, rcImg.bottom);
    DrawGrip(hdc, rcImg.left + (rcImg.right - rcImg.left) / 2, rcImg.bottom);
    DrawGrip(hdc, rcImg.right, rcImg.top + (rcImg.bottom - rcImg.top) / 2);
    if (pCanvas->bSizing && !IsRectEmpty(&pCanvas->rcResizing))
        DrawXorRect(hdc, &pCanvas->rcResizing);

    BitBlt(hdcWnd, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top,
           hdc, prc->left, prc->top, SRCCOPY);
    SelectObject(hdc, hOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

/* neue Bildgroesse beim Ziehen an den Griffen */
static void NewSize(CANVAS* pCanvas, LPARAM lParam, int* pcx, int* pcy)
{
    int dx = ((int)LOWORD(lParam) - pCanvas->ptOrig.x) / pCanvas->nZoom;
    int dy = ((int)HIWORD(lParam) - pCanvas->ptOrig.y) / pCanvas->nZoom;
    *pcx = pCanvas->cxImage + (pCanvas->hitSizeBox != HIT_LOWER_CENTER ? dx : 0);
    *pcy = pCanvas->cyImage + (pCanvas->hitSizeBox != HIT_MIDDLE_RIGHT ? dy : 0);
    *pcx = MAX(1, MIN(*pcx, MAX_IMAGE));
    *pcy = MAX(1, MIN(*pcy, MAX_IMAGE));
}

LRESULT CALLBACK CanvasWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    CANVAS* pCanvas = &g_Canvas;
    POINT pt;

    if (hwnd != pCanvas->hWnd)          /* noch in CreateWindow         */
        return DefWindowProc(hwnd, msg, wParam, lParam);

    pt.x = (int)LOWORD(lParam);
    pt.y = (int)HIWORD(lParam);

    switch (msg)
    {
    case WM_ERASEBKGND:
        return TRUE;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && (HWND)wParam == hwnd)
        {
            HCURSOR hCur;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            switch (HitTest(pCanvas, pt))
            {
            case HIT_MIDDLE_RIGHT: hCur = LoadCursor(NULL, IDC_SIZEWE); break;
            case HIT_LOWER_CENTER: hCur = LoadCursor(NULL, IDC_SIZENS); break;
            case HIT_LOWER_RIGHT:  hCur = LoadCursor(NULL, IDC_SIZENWSE); break;
            case HIT_INNER:
                Canvas_CanvasToImage(pCanvas, &pt);
                if (g_bHasSelection && PtInRect(&g_selRect, pt) &&
                    (g_nTool == TOOL_SELECT || g_nTool == TOOL_FREESEL))
                    hCur = LoadCursor(NULL, IDC_ARROW);
                else
                    hCur = ToolCursor();
                break;
            default: hCur = LoadCursor(NULL, IDC_ARROW); break;
            }
            SetCursor(hCur);
            return TRUE;
        }
        break;

    case WM_SIZE:
        UpdateScrollRange(pCanvas);
        return 0;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (!IsRectEmpty(&ps.rcPaint))
            PaintCanvas(pCanvas, hdc, &ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_HSCROLL:
    case WM_VSCROLL:
    {
        BOOL bHorz = msg == WM_HSCROLL;
        int nPos  = bHorz ? pCanvas->nHorzPos : pCanvas->nVertPos;
        int nMax  = bHorz ? pCanvas->nHorzMax : pCanvas->nVertMax;
        int nPage = bHorz ? pCanvas->nHorzPage : pCanvas->nVertPage;
        int nOld  = nPos;

        switch (wParam)
        {
        case SB_THUMBPOSITION:
        case SB_THUMBTRACK: nPos = (int)LOWORD(lParam); break;
        case SB_LINEUP:     nPos -= 16; break;
        case SB_LINEDOWN:   nPos += 16; break;
        case SB_PAGEUP:     nPos -= nPage - 16; break;
        case SB_PAGEDOWN:   nPos += nPage - 16; break;
        }
        nPos = MAX(0, MIN(nPos, nMax));
        if (nPos == nOld)
            return 0;
        TextEdit_End(TRUE);
        if (bHorz) pCanvas->nHorzPos = nPos;
        else       pCanvas->nVertPos = nPos;
        SetScrollPos(hwnd, bHorz ? SB_HORZ : SB_VERT, nPos, TRUE);
        ScrollWindow(hwnd, bHorz ? nOld - nPos : 0, bHorz ? 0 : nOld - nPos, NULL, NULL);
        UpdateWindow(hwnd);
        return 0;
    }

    case WM_RBUTTONDBLCLK:              /* zwei schnelle Klicks rechts  */
        msg = WM_RBUTTONDOWN;
        goto down;
    case WM_LBUTTONDBLCLK:
        if (HitTest(pCanvas, pt) == HIT_INNER)
        {
            Canvas_CanvasToImage(pCanvas, &pt);
            Tool_DblClk(pt.x, pt.y, TRUE);
            return 0;
        }
        /* weiter */
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    down:
    {
        int hit = HitTest(pCanvas, pt);
        if (pCanvas->bDrawing || pCanvas->bSizing)
            return 0;
        SetFocus(g_hMainWnd);
        if (hit == HIT_INNER)
        {
            pCanvas->bLeft = msg != WM_RBUTTONDOWN;
            pCanvas->bDrawing = TRUE;
            SetCapture(hwnd);
            Canvas_CanvasToImage(pCanvas, &pt);
            Tool_Down(pt.x, pt.y, pCanvas->bLeft);
        }
        else if (hit != HIT_NONE)
        {
            Tool_Finish();
            Sel_Drop();
            pCanvas->bSizing = TRUE;
            pCanvas->hitSizeBox = hit;
            pCanvas->ptOrig = pt;
            SetRectEmpty(&pCanvas->rcResizing);
            SetCapture(hwnd);
        }
        else
        {
            Tool_Finish();
            Sel_Drop();
        }
        return 0;
    }

    case WM_MOUSEMOVE:
        if (pCanvas->bDrawing)
        {
            Canvas_CanvasToImage(pCanvas, &pt);
            Tool_Move(pt.x, pt.y, pCanvas->bLeft);
            UpdateWindow(hwnd);
        }
        else if (pCanvas->bSizing)
        {
            int cx, cy;
            NewSize(pCanvas, lParam, &cx, &cy);
            Canvas_GetImageRectInCanvas(pCanvas, &pCanvas->rcResizing);
            pCanvas->rcResizing.right  = pCanvas->rcResizing.left + cx * pCanvas->nZoom;
            pCanvas->rcResizing.bottom = pCanvas->rcResizing.top + cy * pCanvas->nZoom;
            Canvas_Invalidate(pCanvas);
            UpdateWindow(hwnd);
        }
        return 0;

    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        if (pCanvas->bDrawing && pCanvas->bLeft == (msg == WM_LBUTTONUP))
        {
            pCanvas->bDrawing = FALSE;
            ReleaseCapture();
            Canvas_CanvasToImage(pCanvas, &pt);
            Tool_Up(pt.x, pt.y, pCanvas->bLeft);
        }
        else if (pCanvas->bSizing)
        {
            int cx, cy;
            pCanvas->bSizing = FALSE;
            ReleaseCapture();
            NewSize(pCanvas, lParam, &cx, &cy);
            if (cx != pCanvas->cxImage || cy != pCanvas->cyImage)
            {
                Undo_Save();
                if (Canvas_ResizeImage(pCanvas, cx, cy))
                    SetDirty(TRUE);
            }
            Canvas_Invalidate(pCanvas);
        }
        return 0;

    case WM_CTLCOLOR:
        if (HIWORD(lParam) == CTLCOLOR_EDIT)
            return (LRESULT)(WORD)TextEdit_CtlColor((HDC)wParam);
        break;

    case WM_COMMAND:
        if (wParam == IDC_TEXTEDIT && HIWORD(lParam) == EN_CHANGE)
            TextEdit_Changed();
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

BOOL RegisterCanvasClass(HINSTANCE hInst)
{
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = CanvasWndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = "CanvasClass";
    return RegisterClass(&wc);
}

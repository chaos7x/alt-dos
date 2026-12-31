/*!

   (c) ReactOS project
   (c) osFree Project 2002-2026, <https://www.osFree.org>
 
   SPDX-License-Identifier: LGPL-2.1-or-later

   Geaendert fuer AT-DOS (26.12.2026, osfree/README.md): liest und schreibt
   in Streifen ueber SetDIBits/GetDIBits statt Punkt fuer Punkt (vorher
   16 Bit fuer die Bildgroesse: nur bis 32 KB, beim Speichern Bilder ohne
   Fehlerpruefung); Drucken neu.
*/
/*
 * file.c - BMP files and printing (C89, Win16)
 */

#include "paint.h"
#include "file.h"
#include "canvas.h"
#include "tools.h"
#include <commdlg.h>
#include <string.h>

#define BAND 32000u                     /* Byte je Streifen             */
#define MIN(a, b) ((a) < (b) ? (a) : (b))

static struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } s_bi;

int File_ScreenBits(void)
{
    int n = GetDeviceCaps(g_Canvas.hdcMem, BITSPIXEL) * GetDeviceCaps(g_Canvas.hdcMem, PLANES);
    return n <= 4 ? 4 : n <= 8 ? 8 : 24;
}

static WORD RowBytes(int cx, int nBits)
{
    return (WORD)((((DWORD)cx * nBits + 31) >> 5) << 2);
}

BOOL LoadBMP(LPCSTR lpszFile)
{
    HFILE hf;
    OFSTRUCT of;
    BITMAPFILEHEADER bfh;
    DWORD dwSize, dwLen;
    int cx, cy, nBits, y, n, nPer;
    WORD wRow;
    HGLOBAL hMem = NULL;
    LPSTR p;
    HBITMAP hbm = NULL;
    LPCSTR lpszErr = T("Die Datei ist keine Bitmap, die Paintbrush lesen kann.",
                       "This file is not a bitmap that Paintbrush can read.");

    hf = OpenFile(lpszFile, &of, OF_READ | OF_SHARE_DENY_WRITE);
    if (hf == HFILE_ERROR)
    {
        Paint_Error(T("Die Datei l\xE4\xDFt sich nicht \xF6" "ffnen.", "Cannot open the file."));
        return FALSE;
    }
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    memset(&s_bi, 0, sizeof(s_bi));
    if (_lread(hf, (LPSTR)&bfh, sizeof(bfh)) != sizeof(bfh) || bfh.bfType != 0x4D42 ||
        _lread(hf, (LPSTR)&s_bi, sizeof(s_bi)) < sizeof(BITMAPCOREHEADER))
        goto done;
    dwSize = s_bi.h.biSize;
    if (dwSize == sizeof(BITMAPCOREHEADER))     /* OS/2 1.x             */
    {
        LPBITMAPCOREHEADER pc = (LPBITMAPCOREHEADER)&s_bi;
        cx = pc->bcWidth;
        cy = pc->bcHeight;
        nBits = pc->bcBitCount;
    }
    else if (dwSize >= sizeof(BITMAPINFOHEADER) && dwSize <= 124)
    {
        if (s_bi.h.biWidth <= 0 || s_bi.h.biWidth > MAX_IMAGE ||
            s_bi.h.biHeight <= 0 || s_bi.h.biHeight > MAX_IMAGE)
        {
            lpszErr = T("Das Bild ist gr\xF6\xDF" "er als 2048 x 2048 Punkte.",
                        "The picture is larger than 2048 x 2048 pixels.");
            goto done;
        }
        cx = (int)s_bi.h.biWidth;
        cy = (int)s_bi.h.biHeight;
        nBits = s_bi.h.biBitCount;
        if (dwSize > sizeof(BITMAPINFOHEADER))  /* laengerer Kopf: Farben */
        {                                       /* dahinter nachholen     */
            _llseek(hf, sizeof(bfh) + dwSize, 0);
            _lread(hf, (LPSTR)s_bi.c, sizeof(s_bi.c));
            s_bi.h.biSize = sizeof(BITMAPINFOHEADER);
        }
    }
    else
        goto done;
    if (cx <= 0 || cy <= 0 || cx > MAX_IMAGE || cy > MAX_IMAGE ||
        (nBits != 1 && nBits != 4 && nBits != 8 && nBits != 24) ||
        (dwSize != sizeof(BITMAPCOREHEADER) && s_bi.h.biCompression > BI_RLE4))
        goto done;
    dwLen = _llseek(hf, 0L, 2) - bfh.bfOffBits;

    lpszErr = T("Nicht genug Speicher f\xFCr dieses Bild.", "Not enough memory for this picture.");
    hbm = CreateCompatibleBitmap(g_Canvas.hdcMem, cx, cy);
    if (!hbm) goto done;
    _llseek(hf, bfh.bfOffBits, 0);
    y = 0;
    if (dwSize != sizeof(BITMAPCOREHEADER) && s_bi.h.biCompression != BI_RGB)
    {                                           /* RLE: am Stueck       */
        if (dwLen > 64000L) goto done;
        s_bi.h.biSizeImage = dwLen;
        hMem = GlobalAlloc(GMEM_MOVEABLE, dwLen);
        if (!hMem) goto done;
        p = GlobalLock(hMem);
        if (_lread(hf, p, (WORD)dwLen) == (WORD)dwLen &&
            SetDIBits(g_Canvas.hdcMem, hbm, 0, cy, p, (LPBITMAPINFO)&s_bi, DIB_RGB_COLORS))
            y = cy;
        GlobalUnlock(hMem);
    }
    else
    {
        wRow = RowBytes(cx, nBits);
        nPer = BAND / wRow;
        hMem = GlobalAlloc(GMEM_MOVEABLE, (DWORD)nPer * wRow);
        if (!hMem) goto done;
        p = GlobalLock(hMem);
        for (; y < cy; y += n)
        {
            n = MIN(nPer, cy - y);
            if (_lread(hf, p, n * wRow) != n * wRow)
            {
                lpszErr = T("Die Datei ist unvollst\xE4ndig.", "The file is incomplete.");
                break;
            }
            if (!SetDIBits(g_Canvas.hdcMem, hbm, y, n, p, (LPBITMAPINFO)&s_bi, DIB_RGB_COLORS))
                break;
        }
        GlobalUnlock(hMem);
    }
    if (y >= cy)
    {
        Undo_Free();
        Canvas_SetBitmap(&g_Canvas, hbm, cx, cy);
        hbm = NULL;
        lpszErr = NULL;
    }
done:
    if (hbm) DeleteObject(hbm);
    if (hMem) GlobalFree(hMem);
    _lclose(hf);
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    if (lpszErr) Paint_Error(lpszErr);
    return lpszErr == NULL;
}

/* Kopf fuer GetDIBits */
static void InitHeader(int cx, int cy, int nBits)
{
    memset(&s_bi, 0, sizeof(s_bi));
    s_bi.h.biSize = sizeof(BITMAPINFOHEADER);
    s_bi.h.biWidth = cx;
    s_bi.h.biHeight = cy;
    s_bi.h.biPlanes = 1;
    s_bi.h.biBitCount = nBits;
}

BOOL SaveBMP(LPCSTR lpszFile, int nBits)
{
    int cx = g_Canvas.cxImage, cy = g_Canvas.cyImage, y, n, nPer;
    WORD wRow = RowBytes(cx, nBits), wPal;
    BITMAPFILEHEADER bfh;
    OFSTRUCT of;
    HFILE hf;
    HGLOBAL hMem;
    LPSTR p;
    BOOL bOk;

    nPer = BAND / wRow;
    hMem = GlobalAlloc(GMEM_MOVEABLE, (DWORD)nPer * wRow);
    if (!hMem)
    {
        Paint_Error(T("Nicht genug Speicher.", "Not enough memory."));
        return FALSE;
    }
    hf = OpenFile(lpszFile, &of, OF_CREATE | OF_WRITE);
    if (hf == HFILE_ERROR)
    {
        GlobalFree(hMem);
        Paint_Error(T("Die Datei l\xE4\xDFt sich nicht anlegen.", "Cannot create the file."));
        return FALSE;
    }
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    p = GlobalLock(hMem);
    InitHeader(cx, cy, nBits);
    wPal = nBits == 24 ? 0 : (WORD)(4 << nBits);
    bfh.bfType = 0x4D42;
    bfh.bfReserved1 = bfh.bfReserved2 = 0;
    bfh.bfOffBits = sizeof(bfh) + sizeof(BITMAPINFOHEADER) + wPal;
    bfh.bfSize = bfh.bfOffBits + (DWORD)wRow * cy;
    _llseek(hf, bfh.bfOffBits, 0);              /* Farben erst danach   */
    Canvas_Detach(&g_Canvas);
    for (y = 0, bOk = TRUE; bOk && y < cy; y += n)
    {
        n = MIN(nPer, cy - y);
        bOk = GetDIBits(g_Canvas.hdcMem, g_Canvas.hBitmap, y, n, p,
                        (LPBITMAPINFO)&s_bi, DIB_RGB_COLORS) == n &&
              _lwrite(hf, p, n * wRow) == n * wRow;
    }
    Canvas_Attach(&g_Canvas);
    s_bi.h.biSizeImage = (DWORD)wRow * cy;
    _llseek(hf, 0L, 0);
    bOk = bOk && _lwrite(hf, (LPSTR)&bfh, sizeof(bfh)) == sizeof(bfh) &&
          _lwrite(hf, (LPSTR)&s_bi, sizeof(BITMAPINFOHEADER) + wPal) ==
          sizeof(BITMAPINFOHEADER) + wPal;
    if (_lclose(hf)) bOk = FALSE;
    GlobalUnlock(hMem);
    GlobalFree(hMem);
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    if (!bOk)
        Paint_Error(T("Fehler beim Speichern. Ist der Datentr\xE4ger voll?",
                      "Error saving the file. Is the disk full?"));
    return bOk;
}

/* Bild so gross wie am Bildschirm, hoechstens die Seite */
void PrintImage(HWND hwnd, LPCSTR lpszTitle)
{
    static PRINTDLG pd;
    HDC hdc;
    DOCINFO di;
    int cx = g_Canvas.cxImage, cy = g_Canvas.cyImage, nBits = File_ScreenBits();
    int xPage, yPage, xDpi, yDpi, nLog, y, n, nPer, nCopy;
    long lx, ly;
    WORD wRow = RowBytes(cx, nBits);
    HGLOBAL hMem;
    LPSTR p;
    BOOL bOk;

    memset(&pd, 0, sizeof(pd));
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = hwnd;
    pd.nCopies = 1;
    pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_HIDEPRINTTOFILE;
    if (!PrintDlg(&pd))
    {
        if (CommDlgExtendedError())
            Paint_Error(T("Es ist kein Drucker eingerichtet.", "No printer is installed."));
        return;
    }
    hdc = pd.hDC;
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    if (!hdc)
    {
        Paint_Error(T("Es ist kein Drucker eingerichtet.", "No printer is installed."));
        return;
    }
    nPer = BAND / wRow;
    hMem = GlobalAlloc(GMEM_MOVEABLE, (DWORD)nPer * wRow);
    if (!hMem)
    {
        DeleteDC(hdc);
        Paint_Error(T("Nicht genug Speicher.", "Not enough memory."));
        return;
    }
    p = GlobalLock(hMem);
    SetCursor(LoadCursor(NULL, IDC_WAIT));

    xPage = GetDeviceCaps(hdc, HORZRES);
    yPage = GetDeviceCaps(hdc, VERTRES);
    xDpi = GetDeviceCaps(hdc, LOGPIXELSX);
    yDpi = GetDeviceCaps(hdc, LOGPIXELSY);
    nLog = GetDeviceCaps(g_Canvas.hdcMem, LOGPIXELSX);
    lx = (long)cx * xDpi / nLog;
    ly = (long)cy * yDpi / nLog;
    if (lx > xPage)
    {
        ly = ly * xPage / lx;
        lx = xPage;
    }
    if (ly > yPage)
    {
        lx = lx * yPage / ly;
        ly = yPage;
    }
    if (lx < 1) lx = 1;
    if (ly < 1) ly = 1;

    di.cbSize = sizeof(di);
    di.lpszDocName = lpszTitle;
    di.lpszOutput = NULL;
    bOk = StartDoc(hdc, &di) > 0;
    for (nCopy = 0; bOk && nCopy < (pd.nCopies < 1 ? 1 : (int)pd.nCopies); nCopy++)
    {
        bOk = StartPage(hdc) > 0;
        SetStretchBltMode(hdc, COLORONCOLOR);
        for (y = 0; bOk && y < cy; y += n)      /* unterste Zeile zuerst */
        {
            int yTop, yEnd;
            n = MIN(nPer, cy - y);
            InitHeader(cx, cy, nBits);
            Canvas_Detach(&g_Canvas);
            bOk = GetDIBits(g_Canvas.hdcMem, g_Canvas.hBitmap, y, n, p,
                            (LPBITMAPINFO)&s_bi, DIB_RGB_COLORS) == n;
            Canvas_Attach(&g_Canvas);
            s_bi.h.biHeight = n;
            s_bi.h.biSizeImage = (DWORD)wRow * n;
            yTop = (int)(ly * (cy - y - n) / cy);
            yEnd = (int)(ly * (cy - y) / cy);
            if (bOk)
                StretchDIBits(hdc, 0, yTop, (int)lx, yEnd - yTop, 0, 0, cx, n, p,
                              (LPBITMAPINFO)&s_bi, DIB_RGB_COLORS, SRCCOPY);
        }
        bOk = bOk && EndPage(hdc) > 0;
    }
    if (bOk) EndDoc(hdc);
    else     AbortDoc(hdc);
    DeleteDC(hdc);
    GlobalUnlock(hMem);
    GlobalFree(hMem);
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    if (!bOk)
        Paint_Error(T("Das Bild lie\xDF sich nicht drucken.", "Cannot print the picture."));
}

/********************************************************************

   wfinit.c

   Windows File System Initialization Routines

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"
#include "lfn.h"
TCHAR szHelv[] = TEXT("MS Shell Dlg");

HBITMAP hbmSave;

VOID    DoRunEquals(PINT pnCmdShow);
VOID    GetSavedWindow(LPWSTR szBuf, PWINDOW pwin);
VOID    GetSettings(VOID);

#define MENU_STRING_SIZ 80
#define PROFILE_STRING_SIZ 300


INT
GetHeightFromPointsString(LPTSTR szPoints)
{
   HDC hdc;
   INT height;

   hdc = GetDC(NULL);
   height = MulDiv(-atoi(szPoints), GetDeviceCaps(hdc, LOGPIXELSY), 72);
   ReleaseDC(NULL, hdc);

   return height;
}






/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  GetSettings() -                                                         */
/*                                                                          */
/*--------------------------------------------------------------------------*/

VOID
GetSettings()
{
   TCHAR szTemp[128];
   INT size;
   INT weight;

   /* Get the flags out of the INI file. */
   bMinOnRun       = GetPrivateProfileInt(szSettings, szMinOnRun,      bMinOnRun,      szTheINIFile);
   wTextAttribs    = (WORD)GetPrivateProfileInt(szSettings, szLowerCase, wTextAttribs,   szTheINIFile);
   bStatusBar      = GetPrivateProfileInt(szSettings, szStatusBar,     bStatusBar,     szTheINIFile);

   bPreview        = GetPrivateProfileInt(szSettings, szPreview,       bPreview,       szTheINIFile);
   bDriveBar       = GetPrivateProfileInt(szSettings, szDriveBar,      bDriveBar,      szTheINIFile);
   bToolbar        = GetPrivateProfileInt(szSettings, szToolbar,       bToolbar,       szTheINIFile);

   bNewWinOnConnect = GetPrivateProfileInt(szSettings, szNewWinOnNetConnect, bNewWinOnConnect, szTheINIFile);
   bConfirmDelete  = GetPrivateProfileInt(szSettings, szConfirmDelete, bConfirmDelete, szTheINIFile);
   bConfirmSubDel  = GetPrivateProfileInt(szSettings, szConfirmSubDel, bConfirmSubDel, szTheINIFile);
   bConfirmReplace = GetPrivateProfileInt(szSettings, szConfirmReplace,bConfirmReplace,szTheINIFile);
   bConfirmMouse   = GetPrivateProfileInt(szSettings, szConfirmMouse,  bConfirmMouse,  szTheINIFile);
   bConfirmFormat  = GetPrivateProfileInt(szSettings, szConfirmFormat, bConfirmFormat, szTheINIFile);
   bConfirmReadOnly= GetPrivateProfileInt(szSettings, szConfirmReadOnly, bConfirmReadOnly, szTheINIFile);
   uChangeNotifyTime= GetPrivateProfileInt(szSettings, szChangeNotifyTime, uChangeNotifyTime, szTheINIFile);
   bSaveSettings   = GetPrivateProfileInt(szSettings, szSaveSettings,  bSaveSettings, szTheINIFile);
   weight = GetPrivateProfileInt(szSettings, szFaceWeight, 400, szTheINIFile);

   GetPrivateProfileString(szSettings, szSize, TEXT("8"), szTemp, COUNTOF(szTemp),
                           szTheINIFile);

   size = GetHeightFromPointsString(szTemp);

   GetPrivateProfileString(szSettings,
                           szFace,
			   szHelv,
                           szTemp,
                           COUNTOF(szTemp),
                           szTheINIFile);


   hFont = wf_font(size, weight, wTextAttribs & TA_ITALIC, szTemp);
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  GetInternational() -                                                    */
/*                                                                          */
/*--------------------------------------------------------------------------*/

VOID
GetInternational()
{
   /* AT-DOS: Land steht fest auf Deutschland, COUNTRY= kommt mit DosGetCtryInfo */
   lstrcpy(szComma, TEXT("."));
   lstrcpy(szDecimal, TEXT(","));
}


INT
GetDriveOffset(register DRIVE drive)
{
   if (IsRemoteDrive(drive)) {

      if (aDriveInfo[drive].bRemembered)
         return dxDriveBitmap * 5;
      else
         return dxDriveBitmap * 4;
   }


   if (IsRemovableDrive(drive))
      return dxDriveBitmap * 1;

   if (IsRamDrive(drive))
      return dxDriveBitmap * 3;

   if (IsCDRomDrive(drive))
      return dxDriveBitmap * 0;

   return dxDriveBitmap * 2;
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  InitMenus() -                                                           */
/*                                                                          */
/*--------------------------------------------------------------------------*/

VOID
InitMenus()
{
   HMENU hMenu;

   //
   // Init the Disk menu.
   //
   hMenu = GetMenu(hwndFrame);


   if (bStatusBar)
      CheckMenuItem(hMenu, IDM_STATUSBAR, MF_BYCOMMAND | MF_CHECKED);
   if (bMinOnRun)
      CheckMenuItem(hMenu, IDM_MINONRUN,  MF_BYCOMMAND | MF_CHECKED);
   if (bSaveSettings)
      CheckMenuItem(hMenu, IDM_SAVESETTINGS,  MF_BYCOMMAND | MF_CHECKED);

   if (bDriveBar)
      CheckMenuItem(hMenu, IDM_DRIVEBAR, MF_BYCOMMAND | MF_CHECKED);
   if (bPreview)
      CheckMenuItem(hMenu, IDM_PREVIEW, MF_BYCOMMAND | MF_CHECKED);

   if (bToolbar)
      CheckMenuItem(hMenu, IDM_TOOLBAR, MF_BYCOMMAND | MF_CHECKED);


   //
   // Init menus after the window/menu has been created
   //
   InitToolbarButtons();

   //
   // Redraw the menu bar since it's already displayed
   //
   DrawMenuBar(hwndFrame);
}


// Platzhalterfarben in WBBITMAP.BMP: beim Laden durch die des Systems ersetzt
#define BACKGROUND      0x0000FF00
#define BACKGROUNDSEL   0x00FF00FF
#define BUTTONFACE      0x00C0C0C0
#define BUTTONSHADOW    0x00808080

BOOL
LoadBitmaps(VOID)
{
   HDC   hdc;
   DWORD map[8];

   map[0] = BACKGROUND;    map[1] = GetSysColor(COLOR_WINDOW);
   map[2] = BACKGROUNDSEL; map[3] = GetSysColor(COLOR_HIGHLIGHT);
   map[4] = BUTTONFACE;    map[5] = GetSysColor(COLOR_BTNFACE);
   map[6] = BUTTONSHADOW;  map[7] = GetSysColor(COLOR_BTNSHADOW);

   hbmBitmaps = GuiLoadDIB(wf_bitmap(BITMAPS), map, 4);
   if (!hbmBitmaps)
      return FALSE;

   hdc = GetDC(0);
   if (hdcMem = CreateCompatibleDC(hdc))
      hbmSave = SelectObject(hdcMem, hbmBitmaps);
   ReleaseDC(0, hdc);

   return hdcMem != 0;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     GetSavedWindow
//
// Synopsis:
//
// IN        szBuf  buffer to parse out all save win info (NULL = default)
// OUT       pwin   pwin filled with szBuf fields.
//
// Return:
//
//
// Assumes:
//
// Effects:
//
//
// Notes:
//
/////////////////////////////////////////////////////////////////////


VOID
GetSavedWindow(
   LPWSTR szBuf,
   PWINDOW pwin)
{
   PINT pint;
   INT count;

   //
   // defaults
   //
   // (CW_USEDEFAULT must be type casted since it is defined
   // as an int.
   //
   pwin->rc.right = pwin->rc.left = (LONG)CW_USEDEFAULT;
   pwin->pt.x = pwin->pt.y = pwin->rc.top = pwin->rc.bottom = 0;
   pwin->sw = SW_SHOWNORMAL;
   pwin->dwSort = IDD_NAME;
   pwin->dwView = VIEW_NAMEONLY;
   pwin->dwAttribs = ATTR_DEFAULT;
   pwin->nSplit = 0;

   pwin->szDir[0] = CHAR_NULL;

   if (!szBuf)
      return;

   //
   // BUGBUG: (LATER)
   // This assumes the members of the point structure are
   // the same size as INT (sizeof(LONG) == sizeof(INT) == sizeof(UINT))!
   //

   count = 0;
   pint = (PINT)&pwin->rc;         // start by filling the rect

   while (*szBuf && count < 11) {

      *pint++ = atoi(szBuf);  // advance to next field

      while (*szBuf && *szBuf != CHAR_COMMA)
         szBuf++;

      while (*szBuf && *szBuf == CHAR_COMMA)
         szBuf++;

      count++;
   }

   lstrcpy(pwin->szDir, szBuf);    // this is the directory
}


BOOL
CheckDirExists(
   LPWSTR szDir)
{
   BOOL bRet = FALSE;

   if (IsValidDisk(DRIVEID(szDir)))
      bRet = SetCurrentDirectory(szDir);

   return bRet;
}


BOOL
CreateSavedWindows()
{
   WCHAR buf[2*MAXPATHLEN+7*7], key[10];
   WINDOW win;

   //
   // since win.szDir is bigger.
   //
   WCHAR szDir[2*MAXPATHLEN];

   INT nDirNum;
   HWND hwnd;
   INT iNumTrees;

   //
   // make sure this thing exists so we don't hit drives that don't
   // exist any more
   //
   nDirNum = 1;
   iNumTrees = 0;

   do {
      wsprintf(key, szDirKeyFormat, nDirNum++);

      GetPrivateProfileString(szSettings, key, szNULL, buf, COUNTOF(buf), szTheINIFile);

      if (*buf) {

         GetSavedWindow(buf, &win);

         //
         // clean off some junk so we
         // can do this test
         //
         lstrcpy(szDir, win.szDir);
         StripFilespec(szDir);
         StripBackslash(szDir);

         if (!CheckDirExists(szDir))
            continue;

         dwNewView = win.dwView;
         dwNewSort = win.dwSort;
         dwNewAttribs = win.dwAttribs;

         hwnd = CreateTreeWindow(win.szDir,
                                 win.rc.left,
                                 win.rc.top,
                                 win.rc.right - win.rc.left,
                                 win.rc.bottom - win.rc.top,
                                 win.nSplit);

         if (!hwnd) {
            continue;
         }

         iNumTrees++;

         //
         // keep track of this for now...
         //
         if (IsIconic(hwnd))
             SetWindowPos(hwnd, NULL, win.pt.x, win.pt.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

         ShowWindow(hwnd, win.sw);
      }

   } while (*buf);

   //
   // if nothing was saved create a tree for the current drive
   //
   if (!iNumTrees) {

      lstrcpy(buf, szOriginalDirPath);
      AddBackslash(buf);
      lstrcat(buf, szStarDotStar);

      //
      // default to split window
      //
      hwnd = CreateTreeWindow(buf, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, -1);

      if (!hwnd)
         return FALSE;

      iNumTrees++;
   }

   return TRUE;
}


// void  GetTextStuff(HDC hdc)
//
// this computes all the globals that are dependant on the
// currently selected font
//
// in:
//      hdc     DC with font selected into it
//

VOID
GetTextStuff(HDC hdc)
{
   SIZE size;
   TEXTMETRIC tm;

   GetTextExtentPoint32(hdc, TEXT("W"), 1, &size);

   dxText = size.cx;
   dyText = size.cy;

   //
   // the old method of GetTextExtent("M") was not good enough for the
   // drive bar because in Arial 8 (the default font), a lowercase 'w'
   // is actually wider than an uppercase 'M', which causes drive W in
   // the drive bar to clip.  rather than play around with a couple of
   // sample letters and taking the max, or fudging the width, we just
   // get the metrics and use the real max character width.
   //
   // to avoid the tree window indents looking too wide, we use the old
   // 'M' extent everywhere besides the drive bar, though.
   //
   GetTextMetrics(hdc, &tm);

   //
   // these are all dependant on the text metrics
   //
   dxDrive = dxDriveBitmap + tm.tmMaxCharWidth + (4*dyBorderx2);
   dyDrive = max(dyDriveBitmap + (4*dyBorderx2), dyText);
   dyFileName = max(dyText, dyFolder);  //  + dyBorder;
}

UINT
FillDocType(
   PPDOCBUCKET ppDoc,
   LPCWSTR pszSection,
   LPCWSTR pszDefault,
   DWORD dwParm)
{
   LPWSTR pszDocuments = NULL;
   LPWSTR p;
   LPWSTR p2;
   UINT uLen = 0;

   UINT uRetval = 0;

   do {

      uLen += 32;

      if (pszDocuments)
         LocalFree((HLOCAL)pszDocuments);

      pszDocuments = LocalAlloc(LMEM_FIXED, uLen*sizeof(WCHAR));

      if (!pszDocuments) {
         return 0;
      }

   } while (GetProfileString(szWindows,
                             pszSection,
                             pszDefault,
                             pszDocuments,
                             uLen) >= (DWORD)uLen-2);

   //
   // Parse through string, searching for blanks
   //
   for (p=pszDocuments; *p; p++) {

      if (CHAR_SPACE == *p) {
         *p = CHAR_NULL;
      }
   }

   for(p2=pszDocuments; p2<p; p2++) {

      if (*p2) {
         if (DocInsert(ppDoc, p2, dwParm) == 1)
            uRetval++;

         while(*p2 && p2!=p)
            p2++;
      }
   }

   LocalFree((HLOCAL)pszDocuments);

   return uRetval;
}

/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  InitFileManager() -                                                     */
/*                                                                          */
/*--------------------------------------------------------------------------*/

BOOL
InitFileManager(
   HANDLE hInstance,
   LPWSTR lpCmdLine,
   INT nCmdShow)
{
   INT           i;
   HDC           hdcScreen;

   //
   // 2*MAXPATHLEN since may have huge filter.
   //
   WCHAR         szBuffer[2*MAXPATHLEN];

   WINDOW        win;
   HWND          hwnd;
   HGDIOBJ       hOld;
   RECT          rcT, rcS;
   WCHAR         szTemp[80];
   DWORD         dwRetval;

   InitializeCriticalSection(&CriticalSectionPath);

   //
   // Preserve this instance's module handle
   //
   hAppInstance = hInstance;

   if (*lpCmdLine)
      nCmdShow = SW_SHOWMINNOACTIVE;

   //
   // Constructors for info system.
   // Must always do since these never fail and we don't test for
   // non-initialization during destruction (if FindWindow returns valid)
   //
   M_Info();

   M_Type();
   M_Space();
   M_NetCon();
   M_VolInfo();

   for (i=0; i<26;i++) {
      I_Space(i);
   }

   //
   // Remember the current directory.
   //
   GetCurrentDirectory(COUNTOF(szOriginalDirPath), szOriginalDirPath);

   if (*lpCmdLine) {

      if (dwRetval = ExecProgram(lpCmdLine, pszNextComponent(lpCmdLine), NULL, FALSE))
         MyMessageBox(NULL, IDS_EXECERRTITLE, dwRetval, MB_OK | MB_ICONEXCLAMATION | MB_SYSTEMMODAL);
      else
         nCmdShow = SW_SHOWMINNOACTIVE;
   }

   //
   // Read WINFILE.INI and set the approriate variables.
   //
   GetSettings();

   dyBorder = GetSystemMetrics(SM_CYBORDER);
   dyBorderx2 = dyBorder * 2;
   dxFrame = GetSystemMetrics(SM_CXFRAME) - dyBorder;

   dxDriveBitmap = DRIVES_WIDTH;
   dyDriveBitmap = DRIVES_HEIGHT;
   dxFolder = FILES_WIDTH;
   dyFolder = FILES_HEIGHT;

   if (!LoadBitmaps())
      return FALSE;

   hicoFrame = wf_icon(APPICON);
   hicoTree = wf_icon(TREEICON);
   hicoTreeDir = wf_icon(TREEDIRICON);
   hicoDir = wf_icon(DIRICON);

   chFirstDrive = CHAR_a;

   // now build the parameters based on the font we will be using

   hdcScreen = GetDC(NULL);

   hOld = SelectObject(hdcScreen, hFont);
   GetTextStuff(hdcScreen);
   if (hOld)
      SelectObject(hdcScreen, hOld);

   dxClickRect = max(GetSystemMetrics(SM_CXDOUBLECLK) / 2, 2 * dxText);
   dyClickRect = max(GetSystemMetrics(SM_CYDOUBLECLK) / 2, dyText);

   GetPrivateProfileString(szSettings,
                           szDriveListFace,
                           szHelv,
                           szTemp,
                           COUNTOF(szTemp),
                           szTheINIFile);

   hfontDriveList = wf_font(GetHeightFromPointsString(TEXT("8")), 400, 0, szTemp);

   ReleaseDC(NULL, hdcScreen);

   GuiRegisterClass(szFrameClass, (GUIPROC)FrameWndProc, 0, 0, hicoFrame, 0);
   GuiRegisterClass(szTreeClass, (GUIPROC)TreeWndProc, 0, COLOR_WINDOW + 1, hicoTreeDir,
      10 * sizeof(LONG_PTR));
   GuiRegisterClass(szDrivesClass, (GUIPROC)DrivesWndProc, CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
      COLOR_BTNFACE + 1, 0, 3 * sizeof(LONG_PTR));
   GuiRegisterClass(szTreeControlClass, (GUIPROC)TreeControlWndProc, CS_DBLCLKS, 0, 0,
      2 * sizeof(LONG_PTR));
   GuiRegisterClass(szDirClass, (GUIPROC)DirWndProc, 0, COLOR_WINDOW + 1, 0,
      8 * sizeof(LONG_PTR));
   PrevInit();
   GuiRegisterClass(szSearchClass, (GUIPROC)SearchWndProc, 0, 0, hicoDir,
      10 * sizeof(LONG_PTR));

   if (!LoadString(hInstance, IDS_WINFILE, szTitle, COUNTOF(szTitle))) {
      return FALSE;
   }

   GetPrivateProfileString(szSettings, szWindow, szNULL, szBuffer, COUNTOF(szBuffer), szTheINIFile);
   GetSavedWindow(szBuffer, &win);

   // Check that at least some portion of the window is visible;
   // set to screen size if not

   SetRect(&rcT, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));

   // right and bottom are width and height, so convert to coordinates

   win.rc.right += win.rc.left;
   win.rc.bottom += win.rc.top;

   if (!IntersectRect(&rcS, &rcT, &win.rc) || rcS.right - rcS.left < 120 || rcS.bottom - rcS.top < 80)
   {
      rcT.right = rcT.bottom = (LONG)CW_USEDEFAULT;
      win.rc = rcT;
   }

   // Now convert back again

   win.rc.right -= win.rc.left;
   win.rc.bottom -= win.rc.top;


   if (!CreateWindowEx(0L, szFrameClass, szTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
      win.rc.left, win.rc.top, win.rc.right, win.rc.bottom,
      NULL, GuiLoadMenu(wf_menu(FRAMEMENU)), hInstance, NULL)) {

      return FALSE;
   }

   ResetDriveInfo();
   ResizeControls();             // jetzt ist die Zahl der Laufwerke bekannt

   nFloppies = 0;
   for (i=0; i < cDrives; i++) {
      if (IsRemovableDrive(rgiDrive[i])) {

         //
         // Avoid Phantom B: problems.
         //
         if ((nFloppies == 1) && (i > 1))
            nFloppies = 2;

         nFloppies++;
      }
   }

   //
   // Turn off redraw for hwndDriveList since we will display it later
   // (avoid flicker)
   //
   SendMessage(hwndDriveList,WM_SETREDRAW,0,0l);

   //
   // support forced min or max
   //
   if (nCmdShow == SW_SHOW || nCmdShow == SW_SHOWNORMAL &&
      win.sw != SW_SHOWMINIMIZED)

      nCmdShow = win.sw;

   ShowWindow(hwndFrame, nCmdShow);

   if (bDriveBar) {
      //
      // Update the drive bar
      //
      InvalidateRect(hwndDriveBar, NULL, TRUE);
   }
   UpdateWindow(hwndFrame);

   //
   // Party time...
   // Slow stuff here
   //

   LoadString(hInstance, IDS_DIRSREAD, szDirsRead, COUNTOF(szDirsRead));
   LoadString(hInstance, IDS_BYTES, szBytes, COUNTOF(szBytes));
   LoadString(hInstance, IDS_SBYTES, szSBytes, COUNTOF(szSBytes));

   //
   // Read the International constants out of WIN.INI.
   //
   GetInternational();

   if (ppProgBucket = DocConstruct()) {

      FillDocType(ppProgBucket, "Programs", szDefPrograms, 0);
   }


   BuildDocumentStringWorker();

   if (!InitDirRead()) {

      LoadFailMessage();
      return FALSE;
   }

   //
   // Now draw drive list box
   //
   FillToolbarDrives(0);
   SendMessage(hwndDriveList,WM_SETREDRAW,(WPARAM)TRUE,0l);
   InvalidateRect(hwndDriveList, NULL, TRUE);


   //
   // Init Menus fast stuff
   //
   // Init the Disk menu
   //
   InitMenus();


   if (!CreateSavedWindows()) {
      return FALSE;
   }

   ShowWindow(hwndMDIClient, SW_NORMAL);

   UpdateDriveList();

   // now refresh all tree windows (start background tree read)
   //
   // since the tree reads happen in the background the user can
   // change the Z order by activating windows once the read
   // starts.  to avoid missing a window we must restart the
   // search through the MDI child list, checking to see if the
   // tree has been read yet (if there are any items in the
   // list box).  if it has not been read yet we start the read

   hwnd = GetWindow(hwndMDIClient, GW_CHILD);

   while (hwnd) {
      HWND hwndTree;

      if ((hwndTree = HasTreeWindow(hwnd)) &&
         (INT)SendMessage(GetDlgItem(hwndTree, IDCW_TREELISTBOX), LB_GETCOUNT, 0, 0L) == 0) {

         SendMessage(hwndTree, TC_SETDRIVE, MAKEWORD(FALSE, 0), 0L);
         hwnd = GetWindow(hwndMDIClient, GW_CHILD);
      } else {
         hwnd = GetWindow(hwnd, GW_HWNDNEXT);
      }
   }

   // ProfStop();

   // drive refresh taken out of update drive list, must be manually
   // placed here for screen init.  Do last.
   // Commented out (unnecessary)
   //    FillToolbarDrives(GetSelectedDrive());

   return TRUE;
}


VOID
DeleteBitmaps()
{
   if (hdcMem) {

      SelectObject(hdcMem, hbmSave);

      if (hbmBitmaps)
         DeleteObject(hbmBitmaps);
      DeleteDC(hdcMem);
   }
}


//--------------------------------------------------------------------------
//
//  FreeFileManager() -
//
//--------------------------------------------------------------------------

VOID
FreeFileManager()
{
   DeleteCriticalSection(&CriticalSectionPath);

   DestroyDirRead();

   D_Info();

   D_Type();
   D_Space();
   D_NetCon();
   D_VolInfo();


   DocDestruct(ppDocBucket);
   DocDestruct(ppProgBucket);

   DeleteBitmaps();

   if (hFont)
      DeleteObject(hFont);

   if (hfontDriveList)
      DeleteObject(hfontDriveList);

}


/////////////////////////////////////////////////////////////////////
//
// Name:     LoadFailMessage
//
// Synopsis: Puts up message on load failure.
//
// IN        VOID
//
// Return:   VOID
//
//
// Assumes:
//
// Effects:
//
//
// Notes:
//
/////////////////////////////////////////////////////////////////////

VOID
LoadFailMessage(VOID)
{
   WCHAR szMessage[MAXMESSAGELEN];

   szMessage[0]=0;

   LoadString(hAppInstance,
      IDS_INITUPDATEFAIL,
      szMessage,
      COUNTOF(szMessage));

   FormatError(FALSE, szMessage, COUNTOF(szMessage), GetLastError());

   LoadString(hAppInstance,
      IDS_INITUPDATEFAILTITLE,
      szTitle,
      COUNTOF(szTitle));

   MessageBox(hwndFrame, szMessage, szTitle, MB_ICONEXCLAMATION|MB_OK|MB_APPLMODAL);

   return;
}



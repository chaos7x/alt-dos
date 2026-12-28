/********************************************************************

   winfile.c

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#define _GLOBALS
#include "winfile.h"
#include "lfn.h"

//
// prototypes
//
BOOL EnablePropertiesMenu(HWND hwnd, LPWSTR pszSel);
BOOL bDialogMessage(PMSG pMsg);

VOID
main(void)
{
   MSG       msg;

   if (!GuiInit("Datei-Manager")) {
      wf_nogui();
      return;
   }

   if (!InitFileManager(0, (LPTSTR)wf_cmdline(), SW_SHOWNORMAL)) {
      FreeFileManager();
      GuiTerm();
      return;
   }

   while (TRUE) {

      GuiWait(NULL, 0, 0xFFFFFFFF, TRUE);

      while (PeekMessage(&msg, (HWND)NULL, 0, 0, PM_REMOVE)) {

         if (msg.message == WM_QUIT) {
            FreeFileManager();
            GuiTerm();
            return;
         }

         //
         // since we use RETURN as an accelerator we have to manually
         // restore ourselves when we see VK_RETURN and we are minimized
         //

         if (msg.message == WM_SYSKEYDOWN &&
            msg.wParam == VK_RETURN &&
            IsIconic(hwndFrame)) {

            ShowWindow(hwndFrame, SW_NORMAL);

         } else {

            if (!bDialogMessage(&msg)) {

               if (!TranslateMDISysAccel(hwndMDIClient, &msg) &&
                  (!hwndFrame || !TranslateAccelerator(hwndFrame,
                                                       wf_accel,
                                                       &msg))) {

                  TranslateMessage(&msg);
                  DispatchMessage(&msg);
               }
            }
         }
      }
   }
}


VOID
ResizeControls(VOID)
{
   RECT rc;
   INT cDrivesPerRow;
   INT dyDriveBar;

   //
   // These controls move and resize themselves
   //
   if (hwndStatus)
      SendMessage(hwndStatus, WM_SIZE, 0, 0L);

   //
   // This stuff is nec since bRepaint in MoveWindow seems
   // broken.  By invalidating, we don't scroll bad stuff.
   //
   if (bDriveBar) {
      InvalidateRect(hwndDriveBar,NULL, FALSE);
   }
   InvalidateRect(hwndMDIClient,NULL, FALSE);

   SendMessage(hwndToolbar, WM_SIZE, 0, 0L);

   wf_client_rect(hwndFrame, &rc);
   rc.right -= rc.left;

   cDrivesPerRow = rc.right / dxDrive;
   if (!cDrivesPerRow)
      cDrivesPerRow++;

   dyDriveBar = dyDrive*((cDrives+cDrivesPerRow-1)/cDrivesPerRow)
      + 2*dyBorder;

   rc.right += 2*dyBorder;

   MoveWindow(hwndDriveBar, rc.left-dyBorder, rc.top-dyBorder,
      rc.right, dyDriveBar, FALSE);


   if (bDriveBar)
      rc.top += dyDriveBar - dyBorder;

   MoveWindow(hwndMDIClient, rc.left-dyBorder, rc.top-dyBorder,
      rc.right, rc.bottom-rc.top+2*dyBorder-1, TRUE);
}


BOOL
InitPopupMenus(UINT uMenus, HMENU hMenu, HWND hwndActive)
{
   DWORD	 dwSort;
   DWORD     dwView;
   UINT      uMenuFlags;
   HWND      hwndTree, hwndDir;


   hwndTree = HasTreeWindow(hwndActive);
   hwndDir = HasDirWindow(hwndActive);
   dwSort = GetWindowLongPtr(hwndActive, GWL_SORT);
   dwView = GetWindowLongPtr(hwndActive, GWL_VIEW);

   uMenuFlags = MF_BYCOMMAND | MF_ENABLED;

   if (uMenus & (1 << IDM_FILE)) {

      LPWSTR    pSel = NULL;
      BOOL      bDir = TRUE;

      //
      // In order to avoid deleting the tree control pNodes while
      // a read is in progress, the Move, Copy, Delete, Rename, and
      // and Create Directory menu items will be disabled.
      //
      // The reason this can happen is that the function ReadDirLevel
      // does a wfYield so that messages can be processed.  As a result,
      // if any operation that deletes the tree list occurs during the
      // yield, the ReadDirLevel function will be accessing freed memory
      // when it continues from the yield.
      //
      if ((hwndTree) && GetWindowLongPtr(hwndTree, GWL_READLEVEL))
      {
          uMenuFlags = MF_BYCOMMAND | MF_GRAYED;
      }
      else
      {
          uMenuFlags = MF_BYCOMMAND;
      }
      EnableMenuItem(hMenu, IDM_MOVE, uMenuFlags);
      EnableMenuItem(hMenu, IDM_COPY, uMenuFlags);
      EnableMenuItem(hMenu, IDM_DELETE, uMenuFlags);
      EnableMenuItem(hMenu, IDM_RENAME, uMenuFlags);
      EnableMenuItem(hMenu, IDM_MAKEDIR, uMenuFlags);

      if (!hwndDir)
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_SELALL,   uMenuFlags);
      EnableMenuItem(hMenu, IDM_DESELALL, uMenuFlags);

      if (hwndActive == hwndSearch || hwndDir)
         uMenuFlags = MF_BYCOMMAND;
      else
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_SELECT, uMenuFlags);

      pSel = (LPTSTR)SendMessage(hwndActive, FS_GETSELECTION, 5, (LPARAM)&bDir);

      //
      // can't print a dir
      //
      uMenuFlags = bDir
         ? MF_BYCOMMAND | MF_DISABLED | MF_GRAYED
         : MF_BYCOMMAND | MF_ENABLED;

      EnableMenuItem(hMenu, IDM_COPYTOCLIPBOARD, uMenuFlags);

      //
      // See if we can enable the Properties... menu
      //
      if (EnablePropertiesMenu(hwndActive, pSel))
         uMenuFlags = MF_BYCOMMAND;
      else
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;
      EnableMenuItem (hMenu, IDM_ATTRIBS, uMenuFlags);

      if (pSel)
         LocalFree((HLOCAL)pSel);
   }

   if (uMenus & (1<<IDM_TREE)) {

      if (!hwndTree || iReadLevel)
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_EXPONE,     uMenuFlags);
      EnableMenuItem(hMenu, IDM_EXPSUB,     uMenuFlags);
      EnableMenuItem(hMenu, IDM_EXPALL,     uMenuFlags);
      EnableMenuItem(hMenu, IDM_COLLAPSE,   uMenuFlags);
      EnableMenuItem(hMenu, IDM_ADDPLUSES,  uMenuFlags);

      if (hwndTree)
         CheckMenuItem(hMenu, IDM_ADDPLUSES, GetWindowLongPtr(hwndActive, GWL_VIEW) & VIEW_PLUSES ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);

   }

   if (uMenus & (1<<IDM_VIEW)) {

      if (hwndActive == hwndSearch || IsIconic(hwndActive))
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;
      else {
         CheckMenuItem(hMenu, IDM_BOTH, hwndTree && hwndDir ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
         CheckMenuItem(hMenu, IDM_DIRONLY, !hwndTree && hwndDir ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
         CheckMenuItem(hMenu, IDM_TREEONLY, hwndTree && !hwndDir ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      }

      EnableMenuItem(hMenu, IDM_BOTH,      uMenuFlags);
      EnableMenuItem(hMenu, IDM_TREEONLY,  uMenuFlags);
      EnableMenuItem(hMenu, IDM_DIRONLY,   uMenuFlags);
      EnableMenuItem(hMenu, IDM_SPLIT,     uMenuFlags);

      dwView &= VIEW_EVERYTHING;

      CheckMenuItem(hMenu, IDM_VNAME,   (dwView == VIEW_NAMEONLY) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      CheckMenuItem(hMenu, IDM_VDETAILS,(dwView == VIEW_EVERYTHING) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      CheckMenuItem(hMenu, IDM_VOTHER,  (dwView != VIEW_NAMEONLY && dwView != VIEW_EVERYTHING) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);

      CheckMenuItem(hMenu, IDM_BYNAME, (dwSort == IDD_NAME) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      CheckMenuItem(hMenu, IDM_BYTYPE, (dwSort == IDD_TYPE) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      CheckMenuItem(hMenu, IDM_BYSIZE, (dwSort == IDD_SIZE) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);
      CheckMenuItem(hMenu, IDM_BYDATE, (dwSort == IDD_DATE) ? MF_CHECKED | MF_BYCOMMAND : MF_UNCHECKED | MF_BYCOMMAND);

      if (hwndActive == hwndSearch || hwndDir)
         uMenuFlags = MF_BYCOMMAND | MF_ENABLED;
      else
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_VNAME,    uMenuFlags);
      EnableMenuItem(hMenu, IDM_VDETAILS, uMenuFlags);
      EnableMenuItem(hMenu, IDM_VOTHER,   uMenuFlags);

      if (hwndDir)
         uMenuFlags = MF_BYCOMMAND | MF_ENABLED;
      else
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_BYNAME, uMenuFlags);
      EnableMenuItem(hMenu, IDM_BYTYPE, uMenuFlags);
      EnableMenuItem(hMenu, IDM_BYSIZE, uMenuFlags);
      EnableMenuItem(hMenu, IDM_BYDATE, uMenuFlags);

      if (IsIconic(hwndActive))
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;
      EnableMenuItem(hMenu, IDM_VINCLUDE, uMenuFlags);
   }

   if (uMenus & (1<<IDM_OPTIONS)) {

      if (iReadLevel)
         uMenuFlags = MF_BYCOMMAND | MF_GRAYED;

      EnableMenuItem(hMenu, IDM_ADDPLUSES, uMenuFlags);
      EnableMenuItem(hMenu, IDM_EXPANDTREE, uMenuFlags);
   }

   return TRUE;
}


LRESULT
FrameWndProc(HWND hwnd, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   RECT     rc;
   HMENU    hMenu2;

   DRIVEIND driveInd;
   BOOL     bRedoDriveBar;

   switch (wMsg) {
   case WM_TIMER:

      //
      // this came from a FSC that wasn't generated by us
      //
      bFSCTimerSet = FALSE;
      KillTimer(hwnd, 1);

      //
      // Fall through to FS_ENABLEFSC
      //

   case FS_ENABLEFSC:
   {
      HWND hwndTree;

      if (--cDisableFSC)
         break;

      for (hwndTree = GetWindow(hwndMDIClient, GW_CHILD);
         hwndTree;
         hwndTree = GetWindow(hwndTree, GW_HWNDNEXT)) {

         //
         // a tree or search window
         //
         if (!GetWindow(hwndTree, GW_OWNER) &&
            GetWindowLongPtr(hwndTree,GWL_FSCFLAG)) {

            SendMessage(hwndTree, WM_FSC, FSC_REFRESH, 0L);
         }
      }
      break;
   }
   case FS_DISABLEFSC:

      cDisableFSC++;
      break;

   case FS_REBUILDDOCSTRING:

      BuildDocumentStringWorker();
      break;

   case FS_UPDATEDRIVETYPECOMPLETE:
      //
      // wParam = new cDrives
      //

      //
      // See if we need to update the drivebar.
      // If wParam == cDrives and rgiDrive hasn't changed, then
      // we don't need to refresh.
      //

      bRedoDriveBar = TRUE;

      if (cDrives == (INT)wParam) {

         for (driveInd=0; driveInd < cDrives; driveInd++) {

            if (rgiDriveReal[0][driveInd] != rgiDriveReal[1][driveInd])
               break;
         }

         bRedoDriveBar = (driveInd != cDrives);
      }

      cDrives = (INT)wParam;
      iUpdateReal ^= 1;

      //
      // Update drivelist cb based on new rgiDrive[] if nec.
      //

      if (bRedoDriveBar) {
         RedoDriveWindows(NULL);
      }

      //
      // Now update the DisconnectButton
      //

      break;

   case FS_UPDATEDRIVELISTCOMPLETE:

      UpdateDriveListComplete();

      break;

   case FS_SEARCHUPDATE:

      // wParam = iDirsRead
      // lParam = iFileCount

      if (SearchInfo.hSearchDlg) {
         TCHAR szTemp[20];

         wsprintf(szTemp, SZ_PERCENTD,wParam);

         SendDlgItemMessage(SearchInfo.hSearchDlg,IDD_TIME,
            WM_SETTEXT,0,(LPARAM)szTemp);

         wsprintf(szTemp, SZ_PERCENTD,lParam);

         SendDlgItemMessage(SearchInfo.hSearchDlg,IDD_FOUND,
            WM_SETTEXT,0,(LPARAM)szTemp);

         UpdateWindow(SearchInfo.hSearchDlg);
      }

      //
      // If search window is active, update the status bar
      // (since set by same thread, no problem of preemption:
      // preemption only at message start/end)
      //
      if (SearchInfo.bUpdateStatus) {
         UpdateSearchStatus(SearchInfo.hwndLB, (INT) lParam);
      }

      break;

   case FS_SEARCHEND:

      //
      // The thread is now dead for our purposes
      //
      SearchInfo.hThread = NULL;

      //
      // Dismiss modless dialog box then inform user if nec.
      //
      if (SearchInfo.hSearchDlg) {
         DestroyWindow(SearchInfo.hSearchDlg);
         SearchInfo.hSearchDlg = NULL;
      }

      SearchEnd();

      return 0L;

   case FS_SEARCHLINEINSERT:
      {
         INT iRetVal;

         // wParam = &iFileCount
         // lParam = lpxdta


         iRetVal = (INT)SendMessage(SearchInfo.hwndLB,
                                    LB_ADDSTRING,
                                    0,
                                    lParam);

         if (iRetVal >= 0) {

            (*(INT *)wParam) ++;
         }
      }

      break;

   case WM_CREATE:
      {
         // Store the Frame's hwnd.
         hwndFrame = hwnd;

         // Fill up this array with some popup menus.

         hMenu2 = GetMenu(hwnd);


         // create the MDI client at aproximate size to make sure
         // "run minimized" works

         GetClientRect(hwndFrame, &rc);

         hwndMDIClient = GuiCreateMDIClient(hwnd, GetSubMenu(hMenu2, IDM_WINDOWPOS),
            IDM_CHILDSTART, 1);
         MoveWindow(hwndMDIClient, 0, 0, rc.right, rc.bottom, FALSE);

         if (!hwndMDIClient) {
            return -1L;
         }

         // make new drives window

         hwndDriveBar = CreateWindow(szDrivesClass, NULL,
            bDriveBar ? WS_CHILD|WS_BORDER|WS_VISIBLE|WS_CLIPSIBLINGS :
               WS_CHILD|WS_BORDER|WS_CLIPSIBLINGS,
            0, 0, 0, 0, hwndFrame, 0, hAppInstance, NULL);

         if (!hwndDriveBar)
            return -1L;

         // make toolbar window

         CreateFMToolbar();
         if (!hwndToolbar)
            return -1L;

         hwndStatus = CreateStatusWindow(
            bStatusBar ? WS_CHILD|WS_BORDER|WS_VISIBLE|WS_CLIPSIBLINGS :
            WS_CHILD|WS_BORDER|WS_CLIPSIBLINGS,
            szNULL, hwndFrame, IDC_STATUS);

         if (hwndStatus) {
            static INT nParts[2] = { 300, 624 };   // Bildpunkte

            SendMessage(hwndStatus, SB_SETPARTS, 2, (LPARAM)nParts);
         }
         break;
      }

   case WM_INITMENUPOPUP:
      {
         HWND      hwndActive;
         UINT      uMenu;
         BOOL      bMaxed;

         hwndActive = wf_active();
         if (hwndActive && GetWindowLongPtr(hwndActive, GWL_STYLE) & WS_MAXIMIZE)
            bMaxed = 1;
         else
            bMaxed = 0;

         uMenu = (UINT)LOWORD(lParam) - bMaxed;

         if (uMenu <= IDM_OPTIONS && !HIWORD(lParam))
            InitPopupMenus(1<<uMenu, (HMENU)wParam, hwndActive);

         break;
      }

   case WM_DESTROY:

      hwndFrame = NULL;
      PostQuitMessage(0);
      DestroyWindow(hwndDriveBar);
      break;

   case WM_SIZE:
      if (wParam != SIZEICONIC && hwndDriveBar) {

         // uses new resize!
         ResizeControls();
      }
      break;

   case FS_FSCREQUEST:

      if (cDisableFSC == 0 || bFSCTimerSet) {
         if (bFSCTimerSet)
            KillTimer(hwndFrame, 1);                // reset the timer

         if (SetTimer(hwndFrame, 1, uChangeNotifyTime, NULL)) {

            bFSCTimerSet = TRUE;
            if (cDisableFSC == 0)                   // only disable once
               SendMessage(hwndFrame, FS_DISABLEFSC, 0, 0L);
         }
      }

      break;

   case WM_FSC:

      ChangeFileSystem((WORD)wParam, (LPTSTR)lParam, NULL);
      break;

   case WM_WININICHANGE:
      if (!lParam || !lstrcmpi((LPTSTR)lParam, szInternational)) {
         HWND hwnd, hwndT;
         DWORD dwFlags;

         GetInternational();

         for (hwnd = GetWindow(hwndMDIClient,GW_CHILD);
         hwnd;
         hwnd = GetWindow(hwnd,GW_HWNDNEXT)) {

            if (!GetWindow(hwnd, GW_OWNER)) {

               dwFlags = GetWindowLongPtr(hwnd, GWL_VIEW) &
                               (VIEW_EVERYTHING | VIEW_PLUSES);

               if (hwndT = HasDirWindow(hwnd)) {
                  SendMessage(hwndT, FS_CHANGEDISPLAY, CD_VIEW,
                     MAKELONG(dwFlags, TRUE));
               } else if (hwnd == hwndSearch) {
                  SetWindowLongPtr(hwnd, GWL_VIEW, dwFlags);
                  SendMessage(hwndSearch, FS_CHANGEDISPLAY, CD_VIEW, 0L);
               }
            }
         }
      }

      // win.ini section [colors]
      if (!lParam || !lstrcmpi((LPTSTR)lParam, TEXT("colors"))) {

         DeleteBitmaps();
         LoadBitmaps();

         // we need to recreate the drives windows to change
         // the bitmaps

         RedoDriveWindows(NULL);
      }

      break;

   case WM_MENUSELECT:
      {
         UINT uTemp;


         if (GET_WM_MENUSELECT_HMENU(wParam, lParam)) {

            // Save the menu the user selected
            uMenuID = GET_WM_MENUSELECT_CMD(wParam, lParam);
            uMenuFlags = GET_WM_MENUSELECT_FLAGS(wParam, lParam);
            hMenu = GET_WM_MENUSELECT_HMENU(wParam, lParam);
            if (uMenuID >= IDM_CHILDSTART && uMenuID < IDM_HELPINDEX)
               uMenuID = IDM_CHILDSTART;


            // Handle child/frame sys menu decision

            //
            // If maximized, and the 0th menu is set,
            // then it must be the MDI child system menu.
            //
            bMDIFrameSysMenu = (hMenu == GetSystemMenu(hwndFrame, FALSE));

         }

         DriveListMessage(wMsg, wParam, lParam, &uTemp);
      }

      break;

   case WM_SYSCOMMAND:
      if (GetFocus() == hwndDriveList)
         SendMessage(hwndDriveList, CB_SHOWDROPDOWN, FALSE, 0L);
      return DefFrameProc(hwnd, hwndMDIClient, wMsg, wParam, lParam);
      break;

   case WM_ENDSESSION:

      if (wParam) {
         // Yeah, I know I shouldn't have to save this, but I don't
         // trust anybody

         BOOL bSaveExit = bExitWindows;
         bExitWindows = FALSE;

         // Simulate an exit command to clean up, but don't display
         // the "are you sure you want to exit", since somebody should
         // have already taken care of that, and hitting Cancel has no
         // effect anyway.

         AppCommandProc(IDM_EXIT);
         bExitWindows = bSaveExit;
      }
      break;

   case WM_DRAWITEM:
   case WM_MEASUREITEM:
      {
         UINT uRetVal;
         DriveListMessage(wMsg, wParam, lParam, &uRetVal);

         if (uRetVal) break;

         goto DoDefault;
      }
   case WM_CLOSE:

      wParam = IDM_EXIT;

      /*** FALL THRU to WM_COMMAND ***/

   case WM_COMMAND:
      {
         UINT uRetVal;
         DWORD dwTemp;

         dwTemp = DriveListMessage(wMsg, wParam, lParam, &uRetVal);
         if (uRetVal)
            return(dwTemp);

      }

      if (AppCommandProc(GET_WM_COMMAND_ID(wParam, lParam)))
         break;
      if (GET_WM_COMMAND_ID(wParam, lParam) == IDM_EXIT) {

            DestroyWindow(hwnd);
            break;
         }
          /*** FALL THRU ***/

   default:

DoDefault:

      return DefFrameProc(hwnd, hwndMDIClient, wMsg, wParam, lParam);
   }

   return 0L;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     EnablePropertiesMenu
//
// Synopsis: Check if we enable the Properties... menu item
//           Disable if:
//
//           1. The rootdir is selected
//           2. _ONLY_ the .. dir is sel
//           3. Nothing is selected in the window with focus
//
// IN    hwndActive   Current active window, has listbox in LASTFOCUS
// IN    pSel         Current sel
//
// Return:   TRUE if Properties... should be enabled.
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

BOOL
EnablePropertiesMenu(
   HWND hwndActive,
   LPWSTR pSel)
{
   LPXDTALINK lpStart;
   LRESULT dwHilight;  // Number of highlighted entries in listbox
   LPXDTA lpxdta;    // Pointer to listbox DTA data
   BOOL bRet;        // Return value
   HWND hwndLB;
   HWND hwndDir;
   HWND hwndTree;
   HWND hwndParent;

   bRet = FALSE;

   //
   // Can't get properties on root directory
   //
   // Also quit if pSel == NULL (File selected before any window created)
   //
   if (!pSel || (lstrlen (pSel) == 3 && pSel[2] == CHAR_BACKSLASH))
      return (FALSE);

   hwndLB = (HWND)GetWindowLongPtr(hwndActive, GWL_LASTFOCUS);

   if (!hwndLB)
      return (FALSE);

   dwHilight = SendMessage(hwndLB, LB_GETSELCOUNT, 0, 0L);

   //
   // This is OK since the search window can never contain the root
   //
   if (hwndActive == hwndSearch)
      return (dwHilight >= 1);

   hwndTree = HasTreeWindow(hwndActive);
   hwndDir = HasDirWindow(hwndActive);
   hwndParent = GetParent(hwndLB);

   if (hwndParent == hwndDir) {

      //
      // Lock down DTA data
      //
      if (!(lpStart = (LPXDTALINK)GetWindowLongPtr(GetParent(hwndLB), GWL_HDTA)))
         return (FALSE);

      if (dwHilight <= 0)
         goto ReturnFalse;

      if (dwHilight > 1)
         goto ReturnTrue;

      //
      // If exactly one element is highlighted, make sure it is not ..
      //
      if (!(BOOL) SendMessage(hwndLB, LB_GETSEL, 0, 0L))
         goto ReturnTrue;

      //
      // Get the DTA index.
      //
      if (SendMessage(hwndLB,
                      LB_GETTEXT,
                      0,
                      (LPARAM)&lpxdta) == LB_ERR || !lpxdta) {
         goto ReturnFalse;
      }

      if ((lpxdta->dwAttrs & ATTR_DIR) &&
         (lpxdta->dwAttrs & ATTR_PARENT))
         goto ReturnFalse;

ReturnTrue:

      bRet = TRUE;

ReturnFalse:

      return (bRet);
   }

   //
   // If this is the tree window and we are not in the middle of ReadDirLevel
   // and it is not the root, then it is OK to change properties.
   //
   if (hwndParent == hwndTree) {
      if (SendMessage(hwndLB, LB_GETCURSEL, 0, 0L) > 0L &&
         !GetWindowLongPtr(hwndTree, GWL_READLEVEL))

      return(TRUE);
   }

   return(FALSE);
}

BOOL
bDialogMessage(PMSG pMsg)
{
   if (SearchInfo.hSearchDlg &&
      IsDialogMessage(SearchInfo.hSearchDlg, pMsg))

      return TRUE;

   return FALSE;
}



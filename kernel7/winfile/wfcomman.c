/********************************************************************

   wfcomman.c

   Windows File System Command Proc

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"
#include "lfn.h"
#include "wfcopy.h"


#define VIEW_NOCHANGE VIEW_PLUSES

VOID MDIClientSizeChange(HWND hwndActive, INT iFlags);
HWND LocateDirWindow(LPTSTR pszPath, BOOL bNoFileSpec, BOOL bNoTreeWindow);
VOID UpdateAllDirWindows(LPTSTR pszPath, DWORD dwFunction, BOOL bNoFileSpec);

VOID
NotifySearchFSC(
   LPWSTR pszPath, DWORD dwFunction)
{
   if (!hwndSearch)
      return;

   if (DRIVEID(pszPath) ==
      SendMessage(hwndSearch, FS_GETDRIVE, 0, 0L) - CHAR_A) {

      SendMessage(hwndSearch, WM_FSC, dwFunction, 0L);
   }
}

VOID
RepaintDriveWindow(HWND hwndChild)
{
   MDIClientSizeChange(hwndChild,DRIVEBAR_FLAG);
}


// RedoDriveWindows
//
// Note: Assumes UpdateDriveList and InitDriveBitmaps already called!

VOID
RedoDriveWindows(HWND hwndActive)
{
   INT iCurDrive;
   INT iDriveInd;

   if (hwndActive == NULL)
      hwndActive = wf_active();

   iCurDrive = (INT)GetWindowLongPtr(hwndActive, GWL_TYPE);

   if (iCurDrive >= 0) {
      for (iDriveInd=0; iDriveInd<cDrives; iDriveInd++) {
         if (rgiDrive[iDriveInd] == iCurDrive) {

            // UpdateDriveList doesn't call filltoolbardrives.  do now.
            // (change = add iCurDrive parm)

            FillToolbarDrives(iCurDrive);
            SelectToolbarDrive(iDriveInd);

            break;
         }
      }
   }

   //
   // No longer calls updatedrivelist and initdrivebitmaps
   //
   MDIClientSizeChange(hwndActive,DRIVEBAR_FLAG);
}


//
// Auswerfen (von uns). Der Kernel sichert alles und lehnt ab, solange etwas
// offen ist. Die Fenster des Laufwerks gehen danach zu; war es das letzte,
// tritt eines von C: an seine Stelle.
//
// Ein Stick kann mehrere Partitionen haben, alle sind dann weg.
//
static BOOL
ShowsGone(HWND hwnd, DRIVE ejected)
{
   TCHAR szRoot[] = SZ_ACOLON;
   DRIVE drive = (DRIVE)GetWindowLongPtr(hwnd, GWL_TYPE);

   if (drive < 0)                       // Suchergebnis
      return FALSE;
   DRIVESET(szRoot, drive);
   return drive == ejected || GetDriveType(szRoot) == DRIVE_NO_ROOT_DIR;
}

static VOID
EjectDrive(DRIVE drive)
{
   HWND hwnd, hwndNext;
   unsigned r;
   BOOL bStick = !IsCDRomDrive(drive), bOther = FALSE;

   r = wf_eject(drive);
   LoadString(hAppInstance, IDS_EJECT, szTitle, COUNTOF(szTitle));
   if (r) {
      TCHAR szT[MAXMESSAGELEN];
      LoadString(hAppInstance, r == FAPI_ERR_INUSE ? IDS_EJECTINUSE : IDS_EJECTERR,
         szT, COUNTOF(szT));
      wsprintf(szMessage, szT, drive + CHAR_A);
      MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONEXCLAMATION);
      return;
   }

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd; hwnd = GetWindow(hwnd, GW_HWNDNEXT))
      if (!GetWindow(hwnd, GW_OWNER) && !ShowsGone(hwnd, drive) &&
          (INT)GetWindowLongPtr(hwnd, GWL_TYPE) >= 0)
         bOther = TRUE;
   if (!bOther)
      NewTree(2, wf_active());

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd; hwnd = hwndNext) {
      hwndNext = GetWindow(hwnd, GW_HWNDNEXT);
      if (!GetWindow(hwnd, GW_OWNER) && ShowsGone(hwnd, drive))
         SendMessage(hwnd, WM_CLOSE, 0, 0L);
   }
   I_VolInfo(drive);
   R_Space(drive);
   UpdateDriveList();

   if (bStick) {
      TCHAR szT[MAXMESSAGELEN];
      LoadString(hAppInstance, IDS_EJECTED, szT, COUNTOF(szT));
      wsprintf(szMessage, szT, drive + CHAR_A);
      MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONINFORMATION);
   }
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  LocateDirWindow() -                                                     */
/*                                                                          */
/*--------------------------------------------------------------------------*/

HWND
LocateDirWindow(
    LPTSTR pszPath,
    BOOL bNoFileSpec,
    BOOL bNoTreeWindow)
{
   register HWND hwndT;
   HWND hwndDir;
   LPTSTR pT2;
   TCHAR szTemp[MAXPATHLEN];
   TCHAR szPath[MAXPATHLEN];

   pT2 = pszPath;

   //
   //  Only work with well-formed paths.
   //
   if ((lstrlen(pT2) < 3) || (pT2[1] != CHAR_COLON))
   {
      return (NULL);
   }

   //
   //  Copy path to temp buffer and remove the filespec (if necessary).
   //
   lstrcpy(szPath, pT2);

   if (!bNoFileSpec)
   {
      StripFilespec(szPath);
   }

   //
   //  Cycle through all of the windows until a match is found.
   //
   for (hwndT = GetWindow(hwndMDIClient, GW_CHILD);
        hwndT;
        hwndT = GetWindow(hwndT, GW_HWNDNEXT))
   {
      if (hwndDir = HasDirWindow(hwndT))
      {
         //
         //  Get the Window's path information and remove the file spec.
         //
         GetMDIWindowText(hwndT, szTemp, COUNTOF(szTemp));
         StripFilespec(szTemp);

         //
         //  Compare the two paths.
         //
         if (!lstrcmpi(szTemp, szPath) &&
            (!bNoTreeWindow || !HasTreeWindow(hwndT)))
         {
            break;
         }
      }
   }

   return (hwndT);
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  UpdateAllDirWindows() -                                                     */
/*                                                                          */
/*--------------------------------------------------------------------------*/

VOID
UpdateAllDirWindows(
    LPTSTR pszPath,
    DWORD dwFunction,
    BOOL bNoFileSpec)
{
   register HWND hwndT;
   HWND hwndDir;
   LPTSTR pT2;
   TCHAR szTemp[MAXPATHLEN];
   TCHAR szPath[MAXPATHLEN];

   pT2 = pszPath;

   //
   //  Only work with well-formed paths.
   //
   if ((lstrlen(pT2) < 3) || (pT2[1] != CHAR_COLON))
   {
      return;
   }

   //
   //  Copy path to temp buffer and remove the filespec (if necessary).
   //
   lstrcpy(szPath, pT2);

   if (!bNoFileSpec)
   {
      StripFilespec(szPath);
   }

   //
   //  Cycle through all of the windows until a match is found.
   //
   for (hwndT = GetWindow(hwndMDIClient, GW_CHILD);
        hwndT;
        hwndT = GetWindow(hwndT, GW_HWNDNEXT))
   {
      if (hwndDir = HasDirWindow(hwndT))
      {
         //
         //  Get the Window's path information and remove the file spec.
         //
         GetMDIWindowText(hwndT, szTemp, COUNTOF(szTemp));
         StripFilespec(szTemp);

         //
         //  Compare the two paths.  If they are equal, send notification
         //  to update the window.
         //
         if (!lstrcmpi(szTemp, szPath))
         {
            SendMessage(hwndT, WM_FSC, dwFunction, (LPARAM)pszPath);
         }
      }
   }
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  ChangeFileSystem() -                                                    */
/*                                                                          */
/*--------------------------------------------------------------------------*/

/* There are two sources of FileSysChange messages.  They can be sent from
 * the 386 WinOldAp or they can be posted by WINFILE's callback function (i.e.
 * from Kernel).  In both cases, we are free to do processing at this point.
 * For posted messages, we have to free the buffer passed to us as well.
 *
 * we are really in the other tasks context when we get entered here.
 * (this routine should be in a DLL)
 *
 * the file names are partially qualified, they have at least a drive
 * letter and initial directory part (c:\foo\..\bar.txt) so our
 * QualifyPath() calls should work.
 */

VOID
ChangeFileSystem(
   register DWORD dwFunction,
   LPTSTR lpszFile,
   LPTSTR lpszTo)
{
   HWND   hwnd, hwndTree, hwndOld;
   TCHAR  szFrom[MAXPATHLEN];
   TCHAR  szTo[MAXPATHLEN];
   TCHAR  szTemp[MAXPATHLEN];
   TCHAR  szPath[MAXPATHLEN + MAXPATHLEN];

   // As FSC messages come in from outside winfile
   // we set a timer, and when that expires we
   // refresh everything.  If another FSC comes in while
   // we are waiting on this timer, we reset it so we
   // only refresh on the last operations.  This lets
   // the timer be much shorter.

   if (cDisableFSC == 0 || bFSCTimerSet)
   {
      if (bFSCTimerSet)
         KillTimer(hwndFrame, 1);                // reset the timer

      //
      // !! LATER !!
      // Move this info to the registry!
      //

      if (SetTimer(hwndFrame, 1, 1000, NULL))
      {
         bFSCTimerSet = TRUE;
         if (cDisableFSC == 0)                   // only disable once
            SendMessage(hwndFrame, FS_DISABLEFSC, 0, 0L);
      }
   }

   lstrcpy(szFrom, lpszFile);
   QualifyPath(szFrom);            // already partly qualified

   switch (dwFunction)
   {
      case ( FSC_RENAME ) :
      {
         lstrcpy(szTo, lpszTo);
         QualifyPath(szTo);    // already partly qualified

         NotifySearchFSC(szFrom, dwFunction);

         // Update the original directory window (if any).
         if (hwndOld = LocateDirWindow(szFrom, FALSE, FALSE))
            SendMessage(hwndOld, WM_FSC, dwFunction, (LPARAM)szFrom);

         NotifySearchFSC(szTo, dwFunction);

         // Update the new directory window (if any).
         if ((hwnd = LocateDirWindow(szTo, FALSE, FALSE)) && (hwnd != hwndOld))
            SendMessage(hwnd, WM_FSC, dwFunction, (LPARAM)szTo);

         // Are we renaming a directory?
         lstrcpy(szTemp, szTo);

         if (GetFileAttributes(szTemp) & ATTR_DIR)
         {
            for (hwnd = GetWindow(hwndMDIClient, GW_CHILD);
                 hwnd;
                 hwnd = GetWindow(hwnd, GW_HWNDNEXT))
            {
               if (hwndTree = HasTreeWindow(hwnd))
               {
                  SendMessage(hwndTree, WM_FSC, FSC_RMDIRQUIET, (LPARAM)szFrom);

                  // if the current selection is szFrom, we update the
                  // selection after the rename occurs

                  SendMessage(hwnd, FS_GETDIRECTORY, COUNTOF(szPath), (LPARAM)szPath);
                  StripBackslash(szPath);

                  SendMessage(hwndTree, WM_FSC, FSC_MKDIRQUIET, (LPARAM)szTo);

                  // update the selection if necessary, also
                  // change the window text in this case to
                  // reflect the new name

                  if (!lstrcmpi(szPath, szFrom))
                  {
                     SendMessage(hwndTree, TC_SETDIRECTORY, FALSE, (LPARAM)szTo);

                     lstrcpy(szPath, szTo);

                     // update the window title

                     AddBackslash(szPath);
                     SendMessage(hwnd, FS_GETFILESPEC, MAXPATHLEN, (LPARAM)(szPath + lstrlen(szPath)));
                     // if (wTextAttribs & TA_LOWERCASE)
                     //         CharLower(szPath);

                     SetMDIWindowText(hwnd, szPath);
                  }
               }
            }
         }
         break;
      }

      case ( FSC_RMDIR ) :
      {
         // Close any open directory window.
         if ( (hwnd = LocateDirWindow(szFrom, TRUE, FALSE)) &&
              !HasTreeWindow(hwnd) )
         {
            SendMessage(hwnd, WM_CLOSE, 0, 0L);
         }

         /*** FALL THRU ***/
      }

      case ( FSC_MKDIR ) :
      case ( FSC_MKDIRQUIET ) :
      {
         /* Update the tree. */
         for (hwnd = GetWindow(hwndMDIClient, GW_CHILD);
              hwnd;
              hwnd = GetWindow(hwnd, GW_HWNDNEXT))
         {
            if (hwndTree = HasTreeWindow(hwnd))
            {
               SendMessage(hwndTree, WM_FSC, dwFunction, (LPARAM)szFrom);
            }
         }

         /*** FALL THRU ***/
      }

      case ( FSC_DELETE ) :
      case ( FSC_CREATE ) :
      case ( FSC_REFRESH ) :
      case ( FSC_ATTRIBUTES ) :
      {
         if (CHAR_COLON == szFrom[1])
            R_Space(DRIVEID(szFrom));

         SPC_SET_HITDISK(qFreeSpace);     // cause this stuff to be refreshed

         UpdateAllDirWindows(szFrom, dwFunction, FALSE);

         NotifySearchFSC(szFrom, dwFunction);

         break;
      }
   }
}


/////////////////////////////////////////////////////////////////////
//
// Name:     CreateTreeWindow
//
// Synopsis: Creates a tree window
//
//           szPath  fully qualified ANSI path name WITH filespec
//           nSplit split position of tree and dir windows, if this is
//                   less than the threshold a tree will not be created,
//                   if it is more then a dir will not be created.
//                   0 to create a dir only
//                   very large number for tree only
//                   < 0 to have the split put in the middle
//
// Return:   hwnd of the MDI child created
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

HWND
CreateTreeWindow(
   LPWSTR szPath,
   INT x,
   INT y,
   INT dx,
   INT dy,
   INT dxSplit)
{
   DWORD style = 0;
   HWND hwnd;

   //
   // this saves people from creating more windows than they should
   // note, when the mdi window is maximized many people don't reallize
   // how many windows they have openend.
   //
   if (iNumWindows > 26) {

      LoadString(hAppInstance, IDS_WINFILE, szTitle, COUNTOF(szTitle));
      LoadString(hAppInstance, IDS_TOOMANYWINDOWS, szMessage, COUNTOF(szMessage));
      MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONEXCLAMATION);
      return NULL;
   }

   //
   // Create the Directory Tree window
   //
   hwnd = wf_active();
   if (hwnd && GetWindowLongPtr(hwnd, GWL_STYLE) & WS_MAXIMIZE)
      style |= WS_MAXIMIZE;

   hwnd = GuiMDICreate(hwndMDIClient, szTreeClass, szPath, x, y, dx, dy, style, dxSplit);

   if (!hwnd)
      return NULL;

   //
   // Set all the view/sort/include parameters.  This is to make
   // sure these values get initialized in the case when there is
   // no directory window.
   //
   SetWindowLongPtr(hwnd, GWL_VIEW, dwNewView);
   SetWindowLongPtr(hwnd, GWL_SORT, dwNewSort);
   SetWindowLongPtr(hwnd, GWL_ATTRIBS, dwNewAttribs);

   return hwnd;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     CreateDirWindow
//
// Synopsis:
//
//      szPath          fully qualified path with no filespec
//      bReplaceOpen    default replacement mode, shift always toggles this
//      hwndActive      active mdi child that we are working on
//
// Return:   hwnd of window created or of existing dir window that we
//           activated or replaced if replace on open was active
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

HWND
CreateDirWindow(
   register LPWSTR szPath,
   BOOL bReplaceOpen,
   HWND hwndActive)
{
   register HWND hwndT;
   WCHAR szFileSpec[MAXPATHLEN];

   //
   // shift toggles 'replace on open'
   //
   if (GetKeyState(VK_SHIFT) < 0)
      bReplaceOpen = !bReplaceOpen;

   //
   // Is a window with this path already open?
   //
   if (!bReplaceOpen && (hwndT = LocateDirWindow(szPath, TRUE, TRUE))) {

      SendMessage(hwndMDIClient, WM_MDIACTIVATE, hwndT, 0L);
      if (IsIconic(hwndT))
         SendMessage(hwndT, WM_SYSCOMMAND, SC_RESTORE, 0L);
      return hwndT;
   }

   //
   // Are we replacing the contents of the currently active child?
   //
   if (bReplaceOpen) {

      //
      // update the tree if necessary, before we throw on the filespec
      //
      if (hwndT = HasTreeWindow(hwndActive))
         SendMessage(hwndT, TC_SETDIRECTORY, FALSE, (LPARAM)szPath);

      SendMessage(hwndActive,
                  FS_GETFILESPEC,
                  COUNTOF(szFileSpec),
                  (LPARAM)szFileSpec);

      //
      // need to add this stuff to the path
      //
      AddBackslash(szPath);
      lstrcat(szPath, szFileSpec);

      SendMessage(GetDlgItem(hwndActive, IDCW_DIR), FS_CHANGEDISPLAY, CD_PATH, (LPARAM)szPath);

      //
      // Update the status in case we are "reading"
      //
      UpdateStatus(hwndActive);

      return hwndActive;
   }

   AddBackslash(szPath);                   // default to all files
   lstrcat(szPath, szStarDotStar);

   //
   // dir only tree window
   //
   return CreateTreeWindow(szPath, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, 0);
}


VOID
OpenSelection(HWND hwndActive)
{
   LPTSTR p;
   BOOL bDir;
   DWORD ret;
   HCURSOR hCursor;

   WCHAR szPath[MAXPATHLEN];

   HWND hwndTree, hwndDir, hwndFocus;

   //
   // Is the active MDI child minimized? if so restore it!
   //
   if (IsIconic(hwndActive)) {
      SendMessage(hwndActive, WM_SYSCOMMAND, SC_RESTORE, 0L);
      return;
   }

   hCursor = SetCursor(IDC_WAIT);
   ShowCursor(TRUE);

   //
   // set the current directory
   //
   SetWindowDirectory();

   //
   // get the relavant parameters
   //
   GetTreeWindows(hwndActive, &hwndTree, &hwndDir);
   if (hwndTree || hwndDir)
      hwndFocus = GetTreeFocus(hwndActive);
   else
      hwndFocus = NULL;

   if (hwndDriveBar && hwndFocus == hwndDriveBar) {

      //
      // open a drive by sending a <CR>
      //
      SendMessage(hwndDriveBar, WM_KEYDOWN, VK_RETURN, 0L);

      goto OpenExit;
   }

   //
   // Get the first selected item.
   //
   p = (LPWSTR)SendMessage(hwndActive, FS_GETSELECTION, 1, (LPARAM)&bDir);

   if (!p)
      goto OpenExit;

   if (!GetNextFile(p, szPath, COUNTOF(szPath)) || !szPath[0])
      goto OpenFreeExit;

   if (bDir) {

      if (hwndDir && hwndFocus == hwndDir) {

         if (hwndTree) {
            SendMessage(hwndTree, TC_EXPANDLEVEL, FALSE, 0L);

            //
            // undo some things that happen in TC_EXPANDLEVEL
            //
            SetFocus(hwndDir);
         }

         CreateDirWindow(szPath, TRUE, hwndActive);

      } else if (hwndTree) {

         // this came through because of
         // SHIFT open a dir only tree

         if (GetKeyState(VK_SHIFT) < 0) {
            CreateDirWindow(szPath, TRUE, hwndActive);
         } else {
            SendMessage(hwndTree, TC_TOGGLELEVEL, FALSE, 0L);
         }
      }


   } else {

      QualifyPath(szPath);

      //
      // Attempt to spawn the selected file.
      //
      ret = ExecProgram(szPath, szNULL, NULL, (GetKeyState(VK_SHIFT) < 0));
      if (ret)
         MyMessageBox(hwndFrame, IDS_EXECERRTITLE, ret, MB_OK | MB_ICONEXCLAMATION | MB_SYSTEMMODAL);
      else if (bMinOnRun)
         PostMessage(hwndFrame, WM_SYSCOMMAND, SC_MINIMIZE, 0L);
   }

OpenFreeExit:

   LocalFree((HLOCAL)p);

OpenExit:
   ShowCursor(FALSE);
   SetCursor(hCursor);
}


// Function to update the display when the size of the MDI client
// window changes (for example, when the status bar is turned on
// or off).

VOID
MDIClientSizeChange(HWND hwndActive,INT iFlags)
{
   RECT rc;

   GetClientRect(hwndFrame, &rc);
   SendMessage(hwndFrame, WM_SIZE, 0, MAKELONG(rc.right, rc.bottom));
   UpdateStatus(hwndActive);

   InvalidateRect(hwndMDIClient, NULL, FALSE);

   if (bDriveBar && (iFlags & DRIVEBAR_FLAG))
      InvalidateRect(hwndDriveBar, NULL, TRUE);
   if (bToolbar && (iFlags & TOOLBAR_FLAG))
      InvalidateRect(hwndToolbar, NULL, TRUE);

   UpdateWindow(hwndFrame);
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  AppCommandProc() -                                                      */
/*                                                                          */
/*--------------------------------------------------------------------------*/

BOOL
AppCommandProc(register DWORD id)
{
   DWORD         dwFlags;
   BOOL          bMaxed;
   HMENU         hMenu;
   register HWND hwndActive;
   BOOL          bTemp;
   HWND          hwndT;
   TCHAR         szPath[MAXPATHLEN];

   hwndActive = wf_active();
   if (hwndActive && GetWindowLongPtr(hwndActive, GWL_STYLE) & WS_MAXIMIZE)
      bMaxed = 1;
   else
      bMaxed = 0;



   switch (id) {

   case IDM_SPLIT:
      SendMessage(hwndActive, WM_SYSCOMMAND, SC_SPLIT, 0L);
      break;

   case IDM_TREEONLY:
   case IDM_DIRONLY:
   case IDM_BOTH:
      {
         RECT rc;
         INT x;

         if (hwndActive != hwndSearch) {

            GetClientRect(hwndActive, &rc);

            if (id == IDM_DIRONLY)
            {
               x = 0;
            }
            else if (id == IDM_TREEONLY)
            {
               x = rc.right;
            }
            else
            {
               x = rc.right / 2;
            }

            if (ResizeSplit(hwndActive, x))
               SendMessage(hwndActive, WM_SIZE, SIZENOMDICRAP, MAKELONG(rc.right, rc.bottom));
         }
         break;
      }

   case IDM_ESCAPE:
      bCancelTree = TRUE;
      break;

   case IDM_OPEN:

      if (GetFocus() == hwndDriveList)
         break;  /* user hit Enter in drive list */

      if (GetKeyState(VK_MENU) < 0)
         PostMessage(hwndFrame, WM_COMMAND, GET_WM_COMMAND_MPS(IDM_ATTRIBS, 0, 0));
      else
         OpenSelection(hwndActive);
      break;

   case IDM_SEARCH:

      // bug out if one is running

      if (SearchInfo.hSearchDlg) {
         SetFocus(SearchInfo.hSearchDlg);
         return 0;
      }

      if (SearchInfo.hThread) {
         //
         // Don't create any new worker threads
         // Just create old dialog
         //

         CreateDialog(hAppInstance, SEARCHPROGDLG, hwndFrame, (WNDPROC)SearchProgDlgProc);
         break;
      }

      dwSuperDlgMode = IDM_SEARCH;

      DialogBox(hAppInstance, SEARCHDLG, hwndFrame, (WNDPROC)SearchDlgProc);
      break;

   case IDM_RUN:

      DialogBox(hAppInstance, RUNDLG, hwndFrame, (WNDPROC)RunDlgProc);
      break;

   case IDM_SELECT:

      // push the focus to the dir half so when they are done
      // with the selection they can manipulate without undoing the
      // selection.

      if (hwndT = HasDirWindow(hwndActive))
         SetFocus(hwndT);

      DialogBox(hAppInstance, SELECTDLG, hwndFrame, (WNDPROC)SelectDlgProc);
      break;

   case IDM_MOVE:
   case IDM_COPY:
   case IDM_RENAME:
      dwSuperDlgMode = id;

      DialogBox(hAppInstance, MOVECOPYDLG, hwndFrame, (WNDPROC)SuperDlgProc);
      break;

   case IDM_DELETE:
      dwSuperDlgMode = id;

      DialogBox(hAppInstance, DELETEDLG, hwndFrame, (WNDPROC)SuperDlgProc);
      break;

   case IDM_COPYTOCLIPBOARD:
      dwSuperDlgMode = id;

      DialogBox(hAppInstance, COPYTOCLIPBOARDDLG, hwndFrame, (WNDPROC)SuperDlgProc);
      break;

   case IDM_ATTRIBS:
      {
         LPTSTR pSel, p;
         INT count;

         BOOL bDir = FALSE;

         // should do the multiple or single file properties

         pSel = GetSelection(0, &bDir);

         if (!pSel)
            break;

         count = 0;
         p = pSel;

         while (p = GetNextFile(p, szPath, COUNTOF(szPath))) {
            count++;
         }

         LocalFree((HANDLE)pSel);

         if (count == 0)
            break;          // nothing selected

         if (count > 1)
            DialogBox(hAppInstance, MULTIPLEATTRIBSDLG, hwndFrame, (WNDPROC)AttribsDlgProc);

         else if (bDir)
            DialogBox(hAppInstance, ATTRIBSDLGDIR, hwndFrame, (WNDPROC)AttribsDlgProc);

         else
            DialogBox(hAppInstance, ATTRIBSDLG, hwndFrame, (WNDPROC)AttribsDlgProc);

         break;
      }

   case IDM_MAKEDIR:
      DialogBox(hAppInstance, MAKEDIRDLG, hwndFrame, (WNDPROC)MakeDirDlgProc);
      break;

   case IDM_SELALL:
   case IDM_DESELALL:
   {
      INT  iSave;
      HWND hwndLB;
      HWND hwndDir;
      LPXDTALINK lpStart;
      LPXDTA lpxdta;

      hwndDir = HasDirWindow(hwndActive);

      if (!hwndDir)
         break;

      hwndLB = GetDlgItem(hwndDir, IDCW_LISTBOX);

      if (!hwndLB)
         break;

      SendMessage(hwndLB, WM_SETREDRAW, FALSE, 0L);

      iSave = (INT)SendMessage(hwndLB, LB_GETCURSEL, 0, 0L);
      SendMessage(hwndLB, LB_SETSEL, (id == IDM_SELALL), -1L);

      if (id == IDM_DESELALL) {

         SendMessage(hwndLB, LB_SETSEL, TRUE, (LONG)iSave);

      } else if (hwndActive != hwndSearch) {

         //
         // Is the first item the [..] directory?
         //
         lpStart = (LPXDTALINK)GetWindowLongPtr(hwndDir, GWL_HDTA);

         if (lpStart) {

            lpxdta = MemLinkToHead(lpStart)->alpxdtaSorted[0];

            if (lpxdta->dwAttrs & ATTR_PARENT)
               SendMessage(hwndLB, LB_SETSEL, 0, 0L);
         }
      }
      SendMessage(hwndLB, WM_SETREDRAW, TRUE, 0L);
      InvalidateRect(hwndLB, NULL, FALSE);

      //
      // Emulate a SELCHANGE notification.
      //
      SendMessage(hwndDir,
                  WM_COMMAND,
                  GET_WM_COMMAND_MPS(0, hwndDir, LBN_SELCHANGE));

      break;
   }


   case IDM_EXIT:

      // SHIFT Exit saves settings, doesn't exit.

      if (GetKeyState(VK_SHIFT) < 0) {
         SaveWindows(hwndFrame);
         break;
      }

      if (iReadLevel) {
         // don't exit now.  setting this variable will force the
         // tree read to terminate and then post a close message
         // when it is safe
         bCancelTree = 2;
         break;

      }

  	  SetCurrentDirectory(szOriginalDirPath);

      if (bSaveSettings)
         SaveWindows(hwndFrame);

      return FALSE;
      break;

   case IDM_LABEL:
      DialogBox(hAppInstance, DISKLABELDLG, hwndFrame, (WNDPROC)DiskLabelDlgProc);
      break;

   case IDM_FORMAT:
      DialogBox(hAppInstance, FORMATDLG, hwndFrame, (WNDPROC)FormatDlgProc);
      break;

   case IDM_EJECT:
      EjectDrive(GetSelectedDrive());
      break;

    case IDM_EXPONE:
       if (hwndT = HasTreeWindow(hwndActive))
          SendMessage(hwndT, TC_EXPANDLEVEL, FALSE, 0L);
       break;

    case IDM_EXPSUB:
       if (hwndT = HasTreeWindow(hwndActive))
          SendMessage(hwndT, TC_EXPANDLEVEL, TRUE, 0L);
       break;

    case IDM_EXPALL:
       if (hwndT = HasTreeWindow(hwndActive))
          SendMessage(hwndT, TC_SETDRIVE, MAKEWORD(TRUE, 0), 0L);
       break;

    case IDM_COLLAPSE:
       if (hwndT = HasTreeWindow(hwndActive))
          SendMessage(hwndT, TC_COLLAPSELEVEL, 0, 0L);
       break;

    case IDM_VNAME:
       CheckTBButton(id);

       dwFlags = VIEW_NAMEONLY | (GetWindowLongPtr(hwndActive, GWL_VIEW) & VIEW_NOCHANGE);
       id = CD_VIEW;
       goto ChangeDisplay;

    case IDM_VDETAILS:

       CheckTBButton(id);

       dwFlags = VIEW_EVERYTHING | (GetWindowLongPtr(hwndActive, GWL_VIEW) & VIEW_NOCHANGE);
       id = CD_VIEW;
       goto ChangeDisplay;

    case IDM_VOTHER:
       DialogBox(hAppInstance, OTHERDLG, hwndFrame, (WNDPROC)OtherDlgProc);

       dwFlags = GetWindowLongPtr(hwndActive, GWL_VIEW) & VIEW_EVERYTHING;
       if (dwFlags != VIEW_NAMEONLY && dwFlags != VIEW_EVERYTHING)
          CheckTBButton(id);

       break;


    case IDM_BYNAME:
    case IDM_BYTYPE:
    case IDM_BYSIZE:
    case IDM_BYDATE:

       CheckTBButton(id);

       dwFlags = (id - IDM_BYNAME) + IDD_NAME;
       id = CD_SORT;

ChangeDisplay:

       if (hwndT = HasDirWindow(hwndActive)) {
          SendMessage(hwndT, FS_CHANGEDISPLAY, id, MAKELONG(LOWORD(dwFlags), 0));
       } else if (hwndActive == hwndSearch) {
          SetWindowLongPtr(hwndActive, GWL_VIEW, dwFlags);
          SendMessage(hwndSearch, FS_CHANGEDISPLAY, CD_VIEW, 0L);
//        InvalidateRect(hwndActive, NULL, TRUE);
       }

          break;

    case IDM_VINCLUDE:
       DialogBox(hAppInstance, INCLUDEDLG, hwndFrame, (WNDPROC)IncludeDlgProc);
       break;

    case IDM_CONFIRM:
       DialogBox(hAppInstance, CONFIRMDLG, hwndFrame, (WNDPROC)ConfirmDlgProc);
       break;

    case IDM_STATUSBAR:
       bTemp = bStatusBar = !bStatusBar;
       WritePrivateProfileBool(szStatusBar, bStatusBar);

       ShowWindow(hwndStatus, bStatusBar ? SW_SHOW : SW_HIDE);
       MDIClientSizeChange(hwndActive,TOOLBAR_FLAG|DRIVEBAR_FLAG);

       goto CHECK_OPTION;
       break;

    case IDM_PREVIEW:
       bTemp = bPreview = !bPreview;
       WritePrivateProfileBool(szPreview, bPreview);
       PrevOption();

       goto CHECK_OPTION;
       break;

    case IDM_DRIVEBAR:
       bTemp = bDriveBar = !bDriveBar;
       WritePrivateProfileBool(szDriveBar, bDriveBar);

       ShowWindow(hwndDriveBar, bDriveBar ? SW_SHOW : SW_HIDE);
       MDIClientSizeChange(hwndActive,DRIVEBAR_FLAG|TOOLBAR_FLAG);

       goto CHECK_OPTION;
       break;

    case IDM_TOOLBAR:
       bTemp = bToolbar = !bToolbar;
       WritePrivateProfileBool(szToolbar, bToolbar);

       ShowWindow(hwndToolbar, bToolbar ? SW_SHOW : SW_HIDE);
       MDIClientSizeChange(hwndActive,TOOLBAR_FLAG|DRIVEBAR_FLAG);

       goto CHECK_OPTION;
       break;

    case IDM_DRIVELISTJUMP:

      if (!bToolbar)
         break;

      if (SendMessage(hwndDriveList, CB_GETDROPPEDSTATE, 0, 0L)) {
         SendMessage(hwndDriveList, CB_SHOWDROPDOWN, FALSE, 0L);
      } else {
         SetFocus(hwndDriveList);
         SendMessage(hwndDriveList, CB_SHOWDROPDOWN, TRUE, 0L);
      }

      break;

    case IDM_FONT:
       NewFont();
       break;

    case IDM_ADDPLUSES:

       if (!(hwndT = HasTreeWindow(hwndActive)))
          break;

       // toggle pluses view bit

       dwFlags = GetWindowLongPtr(hwndActive, GWL_VIEW) ^ VIEW_PLUSES;

       SetWindowLongPtr(hwndActive, GWL_VIEW, dwFlags);

       if (dwFlags & VIEW_PLUSES) {
          // need to reread the tree to do this

          SendMessage(hwndActive, FS_GETDIRECTORY, COUNTOF(szPath), (LPARAM)szPath);
          SendMessage(hwndT, TC_SETDRIVE, MAKEWORD(FALSE, 0), (LPARAM)szPath);
       } else {

          //
          // repaint only
          //
          hwndT = GetDlgItem(hwndT, IDCW_TREELISTBOX);
          InvalidateRect(hwndT, NULL, FALSE);
       }

       bTemp = dwFlags & VIEW_PLUSES;
       goto CHECK_OPTION;

    case IDM_SAVESETTINGS:
       bTemp = bSaveSettings = !bSaveSettings;
       WritePrivateProfileBool(szSaveSettings, bSaveSettings);
       goto CHECK_OPTION;

    case IDM_MINONRUN:
       bTemp = bMinOnRun = !bMinOnRun;
       WritePrivateProfileBool(szMinOnRun, bMinOnRun);

CHECK_OPTION:
       //
       // Check/Uncheck the menu item.
       //
       hMenu = GetSubMenu(GetMenu(hwndFrame), IDM_OPTIONS + bMaxed);
       CheckMenuItem(hMenu, id, (bTemp ? MF_CHECKED : MF_UNCHECKED));
       break;

    case IDM_NEWWINDOW:
       NewTree((INT)SendMessage(hwndActive, FS_GETDRIVE, 0, 0L) - CHAR_A, hwndActive);
       break;

    case IDM_CASCADE:
       SendMessage(hwndMDIClient, WM_MDICASCADE, 0L, 0L);
       break;

    case IDM_TILE:
       SendMessage(hwndMDIClient, WM_MDITILE, 0, 0L);
       break;

    case IDM_TILEHORIZONTALLY:
       SendMessage(hwndMDIClient, WM_MDITILE, 1, 0L);
       break;

    case IDM_ARRANGE:
       SendMessage(hwndMDIClient, WM_MDIICONARRANGE, 0L, 0L);
       break;

    case IDM_REFRESH:
       {
          INT i;

#define NUMDRIVES (sizeof(rgiDrive)/sizeof(rgiDrive[0]))
          INT rgiSaveDrives[NUMDRIVES];

          for (i=0; i<NUMDRIVES; ++i)
             rgiSaveDrives[i] = rgiDrive[i];

          RefreshWindow(hwndActive, TRUE, TRUE);

          // If any drive has changed, then we must resize all drive windows
          // (done by sending the WM_SIZE below) and invalidate them so that
          // they will reflect the current status

          for (i=0; i<NUMDRIVES; ++i) {
             if (rgiDrive[i] != rgiSaveDrives[i]) {

                // RedoDriveWindows no longer calls
                // updatedrivelist or initdrivebitmaps;
                // they are called in RefreshWindow above
                // (nix, above!), so don't duplicate.
                // (a speed hack now that updatedrivelist /
                // initdrivebitmaps are s-l-o-w.

                RedoDriveWindows(hwndActive);
                break; /* Break out of the for loop */
             }
          }

          //
          // update free space
          // (We invalidated the aDriveInfo cache, so this is enough)
          //
          SPC_SET_INVALID(qFreeSpace);
          UpdateStatus(hwndActive);

          break;
       }

    case IDM_HELPINDEX:
       GuiHelp(hwndFrame, HLP_WINFILE);
       break;

    case IDM_HELPHELP:
       GuiHelp(hwndFrame, HLP_WINHELP);
       break;

    case IDM_ABOUT:
       GuiAbout(hwndFrame, "Datei-Manager",
          "Der Datei-Manager von Windows NT.\n(c) Microsoft Corporation, MIT-Lizenz.\n"
          "F\x81r AT-DOS auf die FAPI umgestellt.", hicoFrame);
       break;

    case IDM_DRIVESMORE:
       DialogBox(hAppInstance, DRIVEDLG, hwndFrame, (WNDPROC)DrivesDlgProc);
       break;

    default:
       return FALSE;
    }

   return TRUE;
}

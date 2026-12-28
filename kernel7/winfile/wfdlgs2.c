/********************************************************************

   wfdlgs2.c

   More Windows File System Dialog procedures

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"
#include "lfn.h"
#include "wfcopy.h"


VOID CheckAttribsDlgButton(HWND hDlg, INT id, DWORD dwAttribs, DWORD dwAttribs3State, DWORD dwAttribsOn);
BOOL NoQuotes(LPTSTR szT);


// Return pointers to various bits of a path.
// ie where the dir name starts, where the filename starts and where the
// params are.
VOID
GetPathInfo(LPTSTR szTemp, LPTSTR *ppDir, LPTSTR *ppFile, LPTSTR *ppPar)
{
   // handle quoted things
   BOOL bInQuotes=FALSE;

   // strip leading spaces

   for (*ppDir = szTemp; **ppDir == CHAR_SPACE; (*ppDir)++)
      ;

   // locate the parameters

   // Use bInQuotes and add if clause
   for (*ppPar = *ppDir; **ppPar && (**ppPar != CHAR_SPACE || bInQuotes) ; (*ppPar)++)
      if ( CHAR_DQUOTE == **ppPar ) bInQuotes = !bInQuotes;

   // locate the start of the filename and the extension.

   for (*ppFile = *ppPar; *ppFile > *ppDir; --(*ppFile)) {
      if (((*ppFile)[-1] == CHAR_COLON) || ((*ppFile)[-1] == CHAR_BACKSLASH))
         break;
   }
}


//
// Strips off the path portion and replaces the first part of an 8-dot-3
// filename with an asterisk.
//

VOID
StarFilename(LPTSTR pszPath)
{
   LPTSTR p;
   TCHAR szTemp[MAXPATHLEN];

   // Remove any leading path information.
   StripPath(pszPath);

   lstrcpy(szTemp, pszPath);

   p=GetExtension(szTemp);

   if (*p) {
      pszPath[0] = CHAR_STAR;
      lstrcpy(pszPath+1, p-1);
   } else {
      lstrcpy(pszPath, szStarDotStar);
   }
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  SearchDlgProc() -                                                       */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
SearchDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
  LPTSTR     p;
  TCHAR szStart[MAXFILENAMELEN];

  UNREFERENCED_PARAMETER(lParam);

  switch (wMsg)
    {
      case WM_INITDIALOG:

          SendDlgItemMessage(hDlg, IDD_DIR, EM_LIMITTEXT, COUNTOF(SearchInfo.szSearch)-1, 0L);
          SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, COUNTOF(szStart)-1, 0L);

          GetSelectedDirectory(0, SearchInfo.szSearch);
          SetDlgItemText(hDlg, IDD_DIR, SearchInfo.szSearch);

          p = GetSelection(1, NULL);

          if (p) {
                GetNextFile(p, szStart, COUNTOF(szStart));
                StarFilename(szStart);
                SetDlgItemText(hDlg, IDD_NAME, szStart);
                LocalFree((HANDLE)p);
          }

          CheckDlgButton(hDlg, IDD_SEARCHALL, !SearchInfo.bDontSearchSubs);
          break;

      case WM_COMMAND:
          switch (GET_WM_COMMAND_ID(wParam, lParam)) {

              case IDCANCEL:
                  EndDialog(hDlg, FALSE);
                  break;

              case IDOK:

                  GetDlgItemText(hDlg, IDD_DIR, SearchInfo.szSearch, COUNTOF(SearchInfo.szSearch));
                  QualifyPath(SearchInfo.szSearch);

                  GetDlgItemText(hDlg, IDD_NAME, szStart, COUNTOF(szStart));

                  KillQuoteTrailSpace( szStart );

                  AppendToPath(SearchInfo.szSearch, szStart);

                  SearchInfo.bDontSearchSubs = !IsDlgButtonChecked(hDlg, IDD_SEARCHALL);

                  EndDialog(hDlg, TRUE);

                  SearchInfo.iDirsRead = 0;
                  SearchInfo.iFileCount = 0;
                  SearchInfo.eStatus = SEARCH_NULL;
                  SearchInfo.bCancel = FALSE;

                  /* Is the search window already up? */
                  if (hwndSearch) {

                     // used to check ret val of change display then
                     // activate and non-iconize search window.
                     // now instead pass a flag

                     SendMessage(hwndSearch, FS_CHANGEDISPLAY, CD_PATH, (LPARAM)SearchInfo.szSearch);

                  } else {

                     //
                     // !! BUGBUG !!
                     //
                     // This is safe since szMessage = MAXPATHLEN*2+MAXSUGGESTLEN
                     // but it's not portable
                     //
                     LoadString(hAppInstance, IDS_SEARCHTITLE, szMessage,
                        COUNTOF(szMessage));

                     lstrcat(szMessage, SearchInfo.szSearch);


                     // Have the MDIClient create the MDI directory window.

                     GuiMDICreate(hwndMDIClient, szSearchClass, szMessage,
                        CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, WS_MINIMIZE, 0);
                  }
                  break;

              default:
                  return(FALSE);
            }
          break;

       default:
          return FALSE;
     }
  return TRUE;
}


#define RUN_LENGTH      MAXPATHLEN

/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  RunDlgProc() -                                                          */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
RunDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
  LPTSTR p,pDir,pFile,pPar;
  register DWORD ret;
  LPTSTR pDir2;
  TCHAR szTemp[MAXPATHLEN];
  TCHAR szTemp2[MAXPATHLEN];
  TCHAR sz3[RUN_LENGTH];

  UNREFERENCED_PARAMETER(lParam);

  switch (wMsg)
    {
      case WM_INITDIALOG:
      SetDlgDirectory(hDlg, NULL);
          SetWindowDirectory();          // and really set the DOS current directory

          SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, COUNTOF(szTemp)-1, 0L);

          p = GetSelection(1, NULL);

          if (p) {
              SetDlgItemText(hDlg, IDD_NAME, p);
              LocalFree((HANDLE)p);
          }
          break;

      case WM_COMMAND:
          switch (GET_WM_COMMAND_ID(wParam, lParam))
            {
              case IDCANCEL:
                  EndDialog(hDlg, FALSE);
                  break;

              case IDOK:
                {
                  BOOL bLoadIt;

                  GetDlgItemText(hDlg, IDD_NAME, szTemp, COUNTOF(szTemp));
                  GetPathInfo(szTemp, &pDir, &pFile, &pPar);

                  // copy away parameters
                  lstrcpy(sz3,pPar);
                  *pPar = CHAR_NULL;    // strip the params from the program

                  // REVIEW HACK Hard code UNC style paths.
                  if (*pDir == CHAR_BACKSLASH && *(pDir+1) == CHAR_BACKSLASH) {
                     // This is a UNC style filename so NULLify directory.
                     pDir2 = NULL;
                  } else {
                     GetSelectedDirectory(0, szTemp2);
                     pDir2 = szTemp2;
                  }

                  bLoadIt = IsDlgButtonChecked(hDlg, IDD_LOAD);

                  // Stop SaveBits flickering by invalidating the SaveBitsStuff.
                  // You can't just hide the window because it messes up the
                  // the activation.

                  SetWindowPos(hDlg, 0, 0, 0, 0, 0, SWP_HIDEWINDOW|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER);

                  ret = ExecProgram(pDir, sz3, pDir2, bLoadIt);
                  if (ret) {
                     MyMessageBox(hDlg, IDS_EXECERRTITLE, ret, MB_OK | MB_ICONEXCLAMATION | MB_SYSTEMMODAL);
                     SetWindowPos(hDlg, 0, 0, 0, 0, 0, SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER);
                  } else
                      EndDialog(hDlg, TRUE);
                  break;
                }

              default:
                  return(FALSE);
            }
          break;

      default:
          return FALSE;
    }
  return TRUE;
}

VOID
CopyToClipboard(LPTSTR pszFrom)
{
   TCHAR szPath[MAXPATHLEN];

   GetNextFile(pszFrom, szPath, COUNTOF(szPath));
   QualifyPath(szPath);

   // Name als Text
   if (GuiOpenClipboard(hwndFrame)) {
      GuiEmptyClipboard();
      GuiSetClipboardData(CF_TEXT, szPath, lstrlen(szPath) + 1);
      GuiCloseClipboard();
   }
}

VOID
EnableCopy(HWND hDlg, BOOL bCopy)
{
   HWND hwnd;

   // turn these off

   hwnd = GetDlgItem(hDlg, IDD_STATUS);
   if (hwnd) {
      EnableWindow(hwnd, !bCopy);
      ShowWindow(hwnd, !bCopy ? SW_SHOWNA : SW_HIDE);
   }

   hwnd = GetDlgItem(hDlg, IDD_NAME);
   if (hwnd) {
      EnableWindow(hwnd, !bCopy);
      ShowWindow(hwnd, !bCopy ? SW_SHOWNA : SW_HIDE);
   }
}

VOID
MessWithRenameDirPath(LPTSTR pszPath)
{
   TCHAR szPath[MAXPATHLEN];
   LPTSTR lpsz;

   // absolute path? don't tamper with it!

   // Also allow "\"f:\joe\me\""  ( ->   "f:\joe\me  )

   //
   // !! LATER !!
   //
   // Should we allow backslashes here also ?
   // CheckSlashies(pszPath); or add || clause.
   //

   lpsz = (CHAR_DQUOTE == pszPath[0]) ?
      pszPath+1 :
      pszPath;

   if (CHAR_COLON == lpsz[1] && CHAR_BACKSLASH == lpsz[2] ||
      lstrlen(pszPath) > (COUNTOF(szPath) - 4) )

      return;

   //
   // prepend "..\" to this non absolute path
   //
   lstrcpy(szPath, TEXT("..\\"));
   lstrcat(szPath, pszPath);
   lstrcpy(pszPath, szPath);
}


//--------------------------------------------------------------------------*/
//                                                                          */
//  SuperDlgProc() -                                                        */
//                                                                          */
//--------------------------------------------------------------------------*/

// This proc handles the Print, Move, Copy, Delete, and Rename functions.
// The calling routine (AppCommandProc()) sets 'dwSuperDlgMode' before
// calling DialogBox() to indicate which function is being used.

INT_PTR
SuperDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   UINT          len;
   LPTSTR        pszFrom;
   //
   // WFMoveCopyDrive tries to append \*.* to directories and
   // probably other nasty stuff.  2* for safety.
   //
   TCHAR  szTo[2*MAXPATHLEN];
   static BOOL   bTreeHasFocus;

   static PCOPYINFO pCopyInfo;

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {
   case WM_INITDIALOG:
      {
         LPTSTR  p;
         HWND  hwndActive;

         pCopyInfo = NULL;

         SetDlgDirectory(hDlg, NULL);

         EnableCopy(hDlg, dwSuperDlgMode == IDM_COPY);

         hwndActive = wf_active();
         bTreeHasFocus = (hwndActive != hwndSearch) &&
            (GetTreeFocus(hwndActive) == HasTreeWindow(hwndActive));

         switch (dwSuperDlgMode) {

         case IDM_COPY:

            p = GetSelection(0, NULL);

            LoadString(hAppInstance, IDS_COPY, szTitle, COUNTOF(szTitle));
            SetWindowText(hDlg, szTitle);

            break;
         case IDM_RENAME:

            LoadString(hAppInstance, IDS_RENAME, szTitle, COUNTOF(szTitle));
            SetWindowText(hDlg, szTitle);

            // when renaming the current directory we cd up a level
            // (not really) and apply the appropriate adjustments

            if (bTreeHasFocus) {

               p = GetSelection(16, NULL);
               lstrcpy(szTo, p);
               StripFilespec(szTo);

               SetDlgDirectory(hDlg, szTo);  // make the user think this!
               StripPath(p);                 // name part of dir

               CheckEsc(p);
            } else {
               p = GetSelection(0, NULL);
            }

            break;

         case IDM_COPYTOCLIPBOARD:

            p=GetSelection(1, NULL);
            break;

         default:

            p=GetSelection(0, NULL);
         }

         SetDlgItemText(hDlg, IDD_FROM, p);
         LocalFree((HANDLE)p);

         if ((dwSuperDlgMode == IDM_DELETE) ||
            (dwSuperDlgMode == IDM_COPYTOCLIPBOARD))

            wParam = IDD_FROM;
         else
            wParam = IDD_TO;
         SendDlgItemMessage(hDlg, wParam, EM_LIMITTEXT, COUNTOF(szTo) - 1, 0L);

         break;
      }

   case FS_COPYDONE:

      //
      // Only cancel out if pCopyInfo == lParam
      // This indicates that the proper thread quit.
      //
      // wParam holds return value
      //

      if (lParam == (LPARAM)pCopyInfo) {
         SPC_SET_HITDISK(qFreeSpace);     // force status info refresh

         EndDialog(hDlg, wParam);
      }
      break;


   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {

      case IDCANCEL:

         if (pCopyInfo)
            pCopyInfo->bUserAbort = TRUE;

SuperDlgExit:

         EndDialog(hDlg, 0);
         break;

      case IDOK:

         len = (UINT)(SendDlgItemMessage(hDlg, IDD_FROM, WM_GETTEXTLENGTH,
            0, 0L) + 1);

         //
         // make sure the pszFrom buffer is big enough to
         // add the "..\" stuff in MessWithRenameDirPath()
         //
         len += 4;

         pszFrom = (LPTSTR)LocalAlloc(LPTR, ByteCountOf(len));
         if (!pszFrom)
            goto SuperDlgExit;

         GetDlgItemText(hDlg, IDD_FROM, pszFrom, len);
         GetDlgItemText(hDlg, IDD_TO, szTo, COUNTOF(szTo));

         //
         // if dwSuperDlgMode is copy, rename, or move, do checkesc.
         // Only if no quotes in string!
         //
         if ( IDM_COPY == dwSuperDlgMode || IDM_MOVE == dwSuperDlgMode ||
            IDM_RENAME == dwSuperDlgMode) {

            if (NoQuotes(szTo))
               CheckEsc(szTo);
         }

         if (dwSuperDlgMode == IDM_COPYTOCLIPBOARD) {
            if (CheckMultiple(pszFrom)) {
               LoadString(hAppInstance, IDS_NOCOPYTOCLIP, szMessage, COUNTOF(szMessage));
               GetWindowText(hDlg, szTitle, COUNTOF(szTitle));
               MessageBox(hDlg, szMessage, szTitle, MB_OK | MB_ICONSTOP);
            } else
               CopyToClipboard(pszFrom);

SuperDlgFreeExit:

            LocalFree(pszFrom);
            goto SuperDlgExit;
         }

         if (!szTo[0])
         {
             switch (dwSuperDlgMode)
             {
                 case IDM_RENAME:
                 case IDM_MOVE:
                 case IDM_COPY:
                 {
                     szTo[0] = CHAR_DOT;
                     szTo[1] = CHAR_NULL;
                     break;
                 }
             }
         }

         EnableCopy(hDlg, FALSE);

         hdlgProgress = hDlg;
         {

            if (dwSuperDlgMode == IDM_RENAME && bTreeHasFocus) {
               MessWithRenameDirPath(pszFrom);
               MessWithRenameDirPath(szTo);
            }

            //
            // Setup pCopyInfo structure
            //
            // Note that everything must be malloc'd!!
            // (Freed by thread)
            //

            pCopyInfo = (PCOPYINFO) LocalAlloc(LPTR, sizeof(COPYINFO));

            if (!pCopyInfo) {

Error:
               FormatError(TRUE, szMessage, COUNTOF(szMessage), GetLastError());
               LoadString(hAppInstance, IDS_WINFILE, szTitle, COUNTOF(szTitle));

               MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONEXCLAMATION);

               goto SuperDlgFreeExit;
            }

            pCopyInfo->pFrom = pszFrom;
            pCopyInfo->pTo = (LPTSTR) LocalAlloc(LMEM_FIXED, sizeof(szTo));

            if (!pCopyInfo->pTo) {

               goto Error;
            }

            pCopyInfo->dwFunc =  dwSuperDlgMode-IDM_MOVE+1;
            pCopyInfo->bUserAbort = FALSE;

            lstrcpy(pCopyInfo->pTo, szTo);

            //
            // Move/Copy things.
            //
            // HACK: Compute the FUNC_ values from WFCOPY.H
            //
            if (WFMoveCopyDriver(pCopyInfo)) {

               LoadString(hAppInstance,
                          IDS_COPYERROR + pCopyInfo->dwFunc,
                          szTitle,
                          COUNTOF(szTitle));

               FormatError(TRUE, szMessage, COUNTOF(szMessage), GetLastError());

               MessageBox(hDlg, szMessage, szTitle, MB_ICONSTOP|MB_OK);

               EndDialog(hDlg, GetLastError());

            } else {

               //
               // Disable all but the cancel button on the notify dialog
               //
               DialogEnterFileStuff(hdlgProgress);
            }
         }
         break;

      default:
         return(FALSE);
      }
      break;

   default:
      return FALSE;
   }
   return TRUE;
}


VOID
CheckAttribsDlgButton(
   HWND hDlg,
   INT id,
   DWORD dwAttribs,
   DWORD dwAttribs3State,
   DWORD dwAttribsOn)
{
   INT i;

   if (dwAttribs3State & dwAttribs)
      i = 2;
   else if (dwAttribsOn & dwAttribs)
      i = 1;
   else
      i = 0;

   CheckDlgButton(hDlg, id, i);
}

VOID
InitPropertiesDialog(
   HWND hDlg)
{
   HWND hwndLB, hwndActive, hwndTree;
   LPXDTA lpxdta;
   DWORD dwAttribsOn, dwAttribs3State, dwAttribsLast;
   HWND hwndDir;
   WCHAR szName[MAXPATHLEN];
   WCHAR szPath[MAXPATHLEN];
   WCHAR szTemp[MAXPATHLEN + 20];
   WCHAR szBuf[MAXPATHLEN];
   WCHAR szNum[MAXPATHLEN];
   INT i, iMac, iCount;
   DWORD dwAttrib;
   FILETIME ftLastWrite;
   LFNDTA lfndta;
   LARGE_INTEGER qSize;

   LARGE_INTEGER_NULL(qSize);

   //
   // this is needed for relative findfirst calls below
   //
   SetWindowDirectory();

   hwndActive = wf_active();
   hwndDir = HasDirWindow(hwndActive);
   hwndTree = HasTreeWindow(hwndActive);

   iCount = 0;
   dwAttribsOn = 0;                // all bits to check
   dwAttribs3State = 0;            // all bits to 3 state
   dwAttribsLast = 0xFFFF;         // previous bits

   if (hwndTree && hwndTree == GetTreeFocus(hwndActive)) {

      SendMessage(hwndActive, FS_GETDIRECTORY, COUNTOF(szPath), (LPARAM)szPath);
      StripBackslash(szPath);

      if (!WFFindFirst(&lfndta, szPath, ATTR_ALL | ATTR_DIR)) {
         LoadString(hAppInstance, IDS_ATTRIBERR, szMessage, COUNTOF(szMessage));
         FormatError(FALSE, szMessage, COUNTOF(szMessage), ERROR_FILE_NOT_FOUND);

         //
         // BUGBUG: szPath should be set to "Properties for %s"!
         //
         MessageBox(hwndFrame, szMessage, szPath, MB_OK | MB_ICONSTOP);
         EndDialog(hDlg, FALSE);
         return;
      }
      WFFindClose(&lfndta);

      dwAttribsOn = lfndta.fd.dwFileAttributes;
      ftLastWrite = lfndta.fd.ftLastWriteTime;

      lstrcpy(szName, szPath);

      goto FullPath;
   }

   if (hwndDir) {
      hwndLB = GetDlgItem(hwndDir, IDCW_LISTBOX);
   } else {
      hwndLB = GetDlgItem(hwndActive, IDCW_LISTBOX);
   }

   iMac = SendMessage(hwndLB, LB_GETCOUNT, 0, 0L);

   szPath[0] = CHAR_NULL;
   szName[0] = CHAR_NULL;

   for (i = 0; i < iMac; i++) {

      if (SendMessage(hwndLB, LB_GETSEL, i, 0L)) {

         //
         // get info from either dir or search window
         //
         SendMessage(hwndLB, LB_GETTEXT, i, (LPARAM)&lpxdta);
         dwAttrib = lpxdta->dwAttrs;

         //
         // Check that this is not the .. entry
         //
         if (dwAttrib & ATTR_DIR && dwAttrib & ATTR_PARENT)
            continue;

         qSize.QuadPart = qSize.QuadPart + (lpxdta->qFileSize).QuadPart;

         if (!szName[0]) {

            ftLastWrite = lpxdta->ftLastWriteTime;
            lstrcpy(szName, MemGetFileName(lpxdta));
         }

         dwAttribsOn |= dwAttrib;

         if (dwAttribsLast == 0xFFFF) {

            //
            // save the previous bits for future compares
            //
            dwAttribsLast = dwAttrib;

         } else {

            //
            // remember all bits that don't compare to last bits
            //
            dwAttribs3State |= (dwAttrib ^ dwAttribsLast);
         }

         iCount++;
      }
   }

   GetDlgItemText(hDlg, IDD_TEXT1, szTemp, COUNTOF(szTemp));
   wsprintf(szBuf, szTemp, iCount);
   SetDlgItemText(hDlg, IDD_TEXT1, szBuf);

   GetDlgItemText(hDlg, IDD_TEXT2, szTemp, COUNTOF(szTemp));
   PutSize(&qSize, szNum);
   wsprintf(szBuf, szTemp, szNum);
   SetDlgItemText(hDlg, IDD_TEXT2, szBuf);

   if (iCount == 1)
   {
      if (hwndDir)
      {
         SendMessage(hwndDir, FS_GETDIRECTORY, COUNTOF(szPath), (LPARAM)szPath);
      }
      else
      {
         lstrcpy(szPath, szName);
FullPath:
         StripPath(szName);
         StripFilespec(szPath);
      }

      StripBackslash(szPath);

      GetWindowText(hDlg, szTitle, COUNTOF(szTitle));
      wsprintf(szTemp, szTitle, szName);
      SetWindowText(hDlg, szTemp);

      SetDlgItemText(hDlg, IDD_NAME, szName);
      SetDlgItemText(hDlg, IDD_DIR, szPath);

      if (dwAttribsOn & ATTR_DIR)
      {
         //
         //  Hide size, ratio, and version info.
         //
         if (LoadString(hAppInstance, IDS_DIRNAMELABEL, szTemp, COUNTOF(szTemp)))
            SetDlgItemText(hDlg, IDD_NAMELABEL, szTemp);

         ShowWindow(GetDlgItem(hDlg, IDD_SIZELABEL), SW_HIDE);
         ShowWindow(GetDlgItem(hDlg, IDD_SIZE), SW_HIDE);

      }

      PutSize(&qSize, szNum);
      wsprintf(szTemp, szSBytes, szNum);
      SetDlgItemText(hDlg, IDD_SIZE, szTemp);

      PutDate(&ftLastWrite, szTemp);
      lstrcat(szTemp, TEXT("  "));
      PutTime(&ftLastWrite, szTemp + lstrlen(szTemp));

      SetDlgItemText(hDlg, IDD_DATE, szTemp);
   }
   //
   // change those that don't need to be 3state to regular
   //
   if (ATTR_READONLY & dwAttribs3State)
   {
      SetWindowLongPtr( GetDlgItem(hDlg, IDD_READONLY),
                     GWL_STYLE,
                     WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTO3STATE | WS_CHILD );
   }
   if (ATTR_HIDDEN & dwAttribs3State)
   {
      SetWindowLongPtr( GetDlgItem(hDlg, IDD_HIDDEN),
                     GWL_STYLE,
                     WS_VISIBLE | BS_AUTO3STATE | WS_CHILD);
   }
   if (ATTR_ARCHIVE & dwAttribs3State)
   {
      SetWindowLongPtr( GetDlgItem(hDlg, IDD_ARCHIVE),
                     GWL_STYLE,
                     WS_VISIBLE | BS_AUTO3STATE | WS_CHILD);
   }
   if (ATTR_SYSTEM & dwAttribs3State)
   {
      SetWindowLongPtr( GetDlgItem(hDlg, IDD_SYSTEM),
                     GWL_STYLE,
                     WS_VISIBLE | BS_AUTO3STATE | WS_CHILD);
   }
   CheckAttribsDlgButton(hDlg, IDD_READONLY,   ATTR_READONLY, dwAttribs3State, dwAttribsOn);
   CheckAttribsDlgButton(hDlg, IDD_HIDDEN,     ATTR_HIDDEN, dwAttribs3State, dwAttribsOn);
   CheckAttribsDlgButton(hDlg, IDD_ARCHIVE,    ATTR_ARCHIVE, dwAttribs3State, dwAttribsOn);
   CheckAttribsDlgButton(hDlg, IDD_SYSTEM,     ATTR_SYSTEM, dwAttribs3State, dwAttribsOn);
}

/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  AttribsDlgProc() -                                                      */
/*                                                                          */
// assumes the active MDI child has a directory window
/*--------------------------------------------------------------------------*/

INT_PTR
AttribsDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   LPTSTR p, pSel;
   BOOL bRet;
   HCURSOR hCursor;
   DWORD dwAttribsNew, dwAttribs, dwChangeMask;
   UINT state;
   TCHAR szName[MAXPATHLEN];

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {

   case WM_INITDIALOG:


      InitPropertiesDialog(hDlg);
      break;

   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {
      case IDCANCEL:

         EndDialog(hDlg, FALSE);
         break;

      case IDOK:
      {
         bRet = TRUE;
         dwChangeMask = ATTR_READWRITE;
         dwAttribsNew = ATTR_READWRITE;

         if ((state = IsDlgButtonChecked(hDlg, IDD_READONLY)) < 2)
         {
            dwChangeMask |= ATTR_READONLY;
            if (state == 1)
            {
               dwAttribsNew |= ATTR_READONLY;
            }
         }

         if ((state = IsDlgButtonChecked(hDlg, IDD_HIDDEN)) < 2)
         {
            dwChangeMask |= ATTR_HIDDEN;
            if (state == 1)
            {
               dwAttribsNew |= ATTR_HIDDEN;
            }
         }

         if ((state = IsDlgButtonChecked(hDlg, IDD_ARCHIVE)) < 2)
         {
            dwChangeMask |= ATTR_ARCHIVE;
            if (state == 1)
            {
               dwAttribsNew |= ATTR_ARCHIVE;
            }
         }

         if ((state = IsDlgButtonChecked(hDlg, IDD_SYSTEM)) < 2)
         {
            dwChangeMask |= ATTR_SYSTEM;
            if (state == 1)
            {
               dwAttribsNew |= ATTR_SYSTEM;
            }
         }

         EndDialog(hDlg, bRet);

         pSel = GetSelection(0, NULL);

         if (!pSel)
            break;

         hCursor = SetCursor(IDC_WAIT);
         ShowCursor(TRUE);

         SendMessage(hwndFrame, FS_DISABLEFSC, 0, 0L);

         p = pSel;

         while (p = GetNextFile(p, szName, COUNTOF(szName))) {

            QualifyPath(szName);

            dwAttribs = GetFileAttributes(szName);

            if (dwAttribs == INVALID_FILE_ATTRIBUTES)
               goto AttributeError;
            else
               dwAttribs &= ~ATTR_DIR;

            //
            // Only try and change the attributes if we need to change
            // attributes.
            //
            if ((dwAttribs ^ dwAttribsNew) & dwChangeMask)
            {
               dwAttribs = (dwChangeMask & dwAttribsNew) | (~dwChangeMask & dwAttribs);

               if (WFSetAttr(szName, dwAttribs))
               {
AttributeError:
                  GetWindowText(hDlg, szTitle, COUNTOF(szTitle));
                  LoadString(hAppInstance, IDS_ATTRIBERR, szMessage, COUNTOF(szMessage));

                  FormatError(FALSE, szMessage, COUNTOF(szMessage), GetLastError());
                  MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONSTOP);

                  bRet = FALSE;
                  break;
               }
            }

            //
            //  Clear all the FSC messages from the message queue.
            //
            wfYield();
         }

         SendMessage(hwndFrame, FS_ENABLEFSC, 0, 0L);

         ShowCursor(FALSE);
         SetCursor(hCursor);

         LocalFree((HANDLE)pSel);

         break;
      }
      default:
         return FALSE;
      }
      break;

   default:

      return FALSE;
   }
   return TRUE;
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  MakeDirDlgProc() -                                                      */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
MakeDirDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   //
   // Must be at least MAXPATHLEN
   //
   TCHAR szPath[MAXPATHLEN*2];
   INT ret;

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {
   case WM_INITDIALOG:
      SetDlgDirectory(hDlg, NULL);
      SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, MAXPATHLEN-1, 0L);
      break;

   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)){
      case IDCANCEL:
         EndDialog(hDlg, FALSE);
         break;

      case IDOK:

         GetDlgItemText(hDlg, IDD_NAME, szPath, MAXPATHLEN);
         EndDialog(hDlg, TRUE);

         //
         // If "a b" typed in (no quotes, just a b) do we create two
         // directors, "a" and "b," or create just one: "a b."
         // For now, create just one.  (No need to call checkesc!)
         //
         // put it back in to handle quoted things.
         // Now, it _ignores_ extra files on the line.  We may wish to return
         // an error; that would be smart...
         //
         if (NoQuotes(szPath)) {
            CheckEsc(szPath);
         }

         GetNextFile(szPath, szPath, COUNTOF(szPath));

         QualifyPath(szPath);

         hdlgProgress = hDlg;

            SendMessage(hwndFrame, FS_DISABLEFSC, 0, 0L);

            ret = WF_CreateDirectory(hDlg, szPath, NULL);

            if (ret && ret!=DE_OPCANCELLED) {
               // Handle error messages cleanly.
               // Special case ERROR_ALREADY_EXISTS

               if ( ERROR_ALREADY_EXISTS == ret ) {
                  ret = WFIsDir(szPath) ?
                     DE_MAKEDIREXISTS :
                     DE_DIREXISTSASFILE;
               }

               LoadString(hAppInstance, IDS_MAKEDIRERR, szMessage, COUNTOF(szMessage));
               FormatError(FALSE, szMessage, COUNTOF(szMessage), ret);

               GetWindowText(hDlg, szTitle, COUNTOF(szTitle));
               MessageBox(hwndFrame, szMessage, szTitle, MB_OK | MB_ICONSTOP);
            }

            SendMessage(hwndFrame, FS_ENABLEFSC, 0, 0L);

         break;

      default:
         return FALSE;
      }
      break;

   default:

      return FALSE;
   }
   return TRUE;
}


// Check if szT has quote in it.
// could use strchr...

BOOL
NoQuotes(LPTSTR szT)
{
   while (*szT) {
      if (CHAR_DQUOTE == *szT ) return FALSE;

      szT++;
   }

   return TRUE;
}



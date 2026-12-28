/********************************************************************

   wfdlgs.c

   Windows File System Dialog procedures

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"
#include "lfn.h"
#include "wfcopy.h"

VOID  MDIClientSizeChange(HWND hwndActive, INT iFlags);

extern INT maxExt;

VOID
SaveWindows(HWND hwndMain)
{
   // 2* added to both lines
   TCHAR szPath[2*MAXPATHLEN];
   TCHAR buf2[2*MAXPATHLEN + 6*12];

   TCHAR key[10];
   INT dir_num;
   HWND hwnd;
   BOOL bCounting;
   RECT rcT;
   DWORD view, sort, attribs;
   WINDOWPLACEMENT wp;

   // save main window position

   wp.length = sizeof(WINDOWPLACEMENT);
   if (!GetWindowPlacement(hwndMain, &wp))
       return;

   SetRect(&rcT, 0, 0, 0, 0);

   wsprintf(buf2, TEXT("%d,%d,%d,%d, , ,%d"), rcT.left + wp.rcNormalPosition.left,
      rcT.top + wp.rcNormalPosition.top,
      wp.rcNormalPosition.right - wp.rcNormalPosition.left,
      wp.rcNormalPosition.bottom - wp.rcNormalPosition.top,
      wp.showCmd);

   WritePrivateProfileString(szSettings, szWindow, buf2, szTheINIFile);

   // write out dir window strings in reverse order
   // so that when we read them back in we get the same Z order

   bCounting = TRUE;
   dir_num = 0;

DO_AGAIN:

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd; hwnd = GetWindow(hwnd, GW_HWNDNEXT)) {
      HWND ht = HasTreeWindow(hwnd);

      // don't save MDI icon title windows or search windows,
      // or any dir window which is currently recursing

      if ((GetWindow(hwnd, GW_OWNER) == NULL) &&
         GetWindowLongPtr(hwnd, GWL_TYPE) != TYPE_SEARCH) /* nReadLevel == 0) */ {

         if (bCounting) {
            dir_num++;
            continue;
         }

         wp.length = sizeof(WINDOWPLACEMENT);
         if (!GetWindowPlacement(hwnd, &wp))
             continue;
         view = GetWindowLongPtr(hwnd, GWL_VIEW);
         sort = GetWindowLongPtr(hwnd, GWL_SORT);
         attribs = GetWindowLongPtr(hwnd, GWL_ATTRIBS);

         GetMDIWindowText(hwnd, szPath, COUNTOF(szPath));

         wsprintf(key, szDirKeyFormat, dir_num--);

         // format:
         //   x_win, y_win,
         //   x_win, y_win,
         //   x_icon, y_icon,
         //   show_window, view, sort, attribs, split, directory

         wsprintf(buf2, TEXT("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s"),
            wp.rcNormalPosition.left, wp.rcNormalPosition.top,
            wp.rcNormalPosition.right, wp.rcNormalPosition.bottom,
            wp.ptMinPosition.x, wp.ptMinPosition.y,
            wp.showCmd, view, sort, attribs,
            GetSplit(hwnd),
            szPath);

         // the dir is an ANSI string (?)

         WritePrivateProfileString(szSettings, key, buf2, szTheINIFile);
      }
   }

   if (bCounting) {
      bCounting = FALSE;

      // erase the last dir window so that if they save with
      // fewer dirs open we don't pull in old open windows

      wsprintf(key, szDirKeyFormat, dir_num + 1);
      WritePrivateProfileString(szSettings, key, NULL, szTheINIFile);

      goto DO_AGAIN;
   }
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  OtherDlgProc() -                                                        */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
OtherDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
  DWORD          dwView;
  register HWND hwndActive;

  UNREFERENCED_PARAMETER(lParam);

  hwndActive = wf_active();

  switch (wMsg)
    {
      case WM_INITDIALOG:

          dwView = GetWindowLongPtr(hwndActive, GWL_VIEW);
          CheckDlgButton(hDlg, IDD_SIZE,  dwView & VIEW_SIZE);
          CheckDlgButton(hDlg, IDD_DATE,  dwView & VIEW_DATE);
          CheckDlgButton(hDlg, IDD_TIME,  dwView & VIEW_TIME);
          CheckDlgButton(hDlg, IDD_FLAGS, dwView & VIEW_FLAGS);

          CheckDlgButton(hDlg, IDD_DOSNAMES, dwView & VIEW_DOSNAMES);

          break;

      case WM_COMMAND:
          switch (GET_WM_COMMAND_ID(wParam, lParam))
            {
              case IDCANCEL:
                  EndDialog(hDlg, FALSE);
                  break;

              case IDOK:
                  {
                  HWND hwnd;

                  dwView = GetWindowLongPtr(hwndActive, GWL_VIEW) & VIEW_PLUSES;

                  if (IsDlgButtonChecked(hDlg, IDD_SIZE))
                        dwView |= VIEW_SIZE;
                  if (IsDlgButtonChecked(hDlg, IDD_DATE))
                        dwView |= VIEW_DATE;
                  if (IsDlgButtonChecked(hDlg, IDD_TIME))
                        dwView |= VIEW_TIME;
                  if (IsDlgButtonChecked(hDlg, IDD_FLAGS))
                        dwView |= VIEW_FLAGS;

                  if (IsDlgButtonChecked(hDlg, IDD_DOSNAMES))
                        dwView |= VIEW_DOSNAMES;

                  EndDialog(hDlg, TRUE);

                  if (hwnd = HasDirWindow(hwndActive))
                      SendMessage(hwnd, FS_CHANGEDISPLAY, CD_VIEW, dwView);
                  else if (hwndActive == hwndSearch) {
                      SetWindowLongPtr(hwndActive, GWL_VIEW, dwView);

                  SendMessage(hwndActive, FS_CHANGEDISPLAY, CD_VIEW, 0L);
                  }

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
/*  IncludeDlgProc() -                                                      */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
IncludeDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
  DWORD dwAttribs;
  HWND hwndActive;

  // To handle LONG paths with LONG filters (illegal)
  TCHAR szTemp[2*MAXPATHLEN];
  TCHAR szInclude[MAXFILENAMELEN];
  HWND hwndDir;

  UNREFERENCED_PARAMETER(lParam);

  hwndActive = wf_active();

  switch (wMsg)
    {
      case WM_INITDIALOG:

          SendMessage(hwndActive, FS_GETFILESPEC, COUNTOF(szTemp), (LPARAM)szTemp);
          SetDlgItemText(hDlg, IDD_NAME, szTemp);
          SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, MAXFILENAMELEN-1, 0L);

          dwAttribs = (DWORD)GetWindowLongPtr(hwndActive, GWL_ATTRIBS);

          CheckDlgButton(hDlg, IDD_DIR,        dwAttribs & ATTR_DIR);
          CheckDlgButton(hDlg, IDD_PROGRAMS,   dwAttribs & ATTR_PROGRAMS);
          CheckDlgButton(hDlg, IDD_DOCS,       dwAttribs & ATTR_DOCS);
          CheckDlgButton(hDlg, IDD_OTHER,      dwAttribs & ATTR_OTHER);
          CheckDlgButton(hDlg, IDD_SHOWHIDDEN, dwAttribs & ATTR_HIDDEN);

          break;

      case WM_COMMAND:
          switch (GET_WM_COMMAND_ID(wParam, lParam))
            {
              case IDCANCEL:
                  EndDialog(hDlg, FALSE);
                  break;

              case IDOK:

                  GetDlgItemText(hDlg, IDD_NAME, szInclude, COUNTOF(szInclude));

                  // strip out quotes and trailing spaces
                  KillQuoteTrailSpace(szInclude);

                  if (szInclude[0] == 0L)
                     lstrcpy(szInclude, szStarDotStar);

                  dwAttribs = 0;
                  if (IsDlgButtonChecked(hDlg, IDD_DIR))
                      dwAttribs |= ATTR_DIR;
                  if (IsDlgButtonChecked(hDlg, IDD_PROGRAMS))
                      dwAttribs |= ATTR_PROGRAMS;
                  if (IsDlgButtonChecked(hDlg, IDD_DOCS))
                      dwAttribs |= ATTR_DOCS;
                  if (IsDlgButtonChecked(hDlg, IDD_OTHER))
                      dwAttribs |= ATTR_OTHER;
                  if (IsDlgButtonChecked(hDlg, IDD_SHOWHIDDEN))
                      dwAttribs |= ATTR_HS;

                  if (!dwAttribs)
                        dwAttribs = ATTR_EVERYTHING;

                  EndDialog(hDlg, TRUE);        // here to avoid exces repaints

                  // we need to update the tree if they changed the system/hidden
                  // flags.  ...  FIX31

                  if (hwndDir = HasDirWindow(hwndActive)) {
                      SendMessage(hwndDir, FS_GETDIRECTORY, COUNTOF(szTemp), (LPARAM)szTemp);
                      lstrcat(szTemp, szInclude);
                      SetMDIWindowText(hwndActive, szTemp);

                      SetWindowLongPtr(hwndActive, GWL_ATTRIBS, dwAttribs);
                      SendMessage(hwndDir, FS_CHANGEDISPLAY, CD_PATH, 0L);
                  }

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


INT_PTR
SelectDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
        HWND hwndActive, hwnd;
        TCHAR szList[128];
        TCHAR szSpec[MAXFILENAMELEN];
        LPTSTR p;

        UNREFERENCED_PARAMETER(lParam);

        switch (wMsg) {
        case WM_INITDIALOG:
                SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, COUNTOF(szList)-1, 0L);
                SetDlgItemText(hDlg, IDD_NAME, szStarDotStar);
                break;

        case WM_COMMAND:
                switch (GET_WM_COMMAND_ID(wParam, lParam)) {
                case IDCANCEL:
                        EndDialog(hDlg, FALSE);
                        break;

                case IDOK:      // select
                case IDYES:     // unselect

                        // change "Cancel" to "Close"

                        LoadString(hAppInstance, IDS_ANDCLOSE, szSpec, COUNTOF(szSpec));
                        SetDlgItemText(hDlg, IDCANCEL, szSpec);

                        hwndActive = wf_active();

                        if (!hwndActive)
                            break;

                        GetDlgItemText(hDlg, IDD_NAME, szList, COUNTOF(szList));

                        if (hwndActive == hwndSearch)
                            hwnd = hwndSearch;
                        else
                            hwnd = HasDirWindow(hwndActive);

                        if (hwnd) {

                            p = szList;

                            while (p = GetNextFile(p, szSpec, COUNTOF(szSpec)))
                                SendMessage(hwnd, FS_SETSELECTION, (BOOL)(GET_WM_COMMAND_ID(wParam, lParam) == IDOK), (LPARAM)szSpec);
                        }

                        if (hwnd != hwndSearch)
                            UpdateStatus(hwndActive);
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



VOID
RepaintDrivesForFontChange(HWND hwndChild)
{
   if (bDriveBar)
      MDIClientSizeChange(hwndChild,DRIVEBAR_FLAG);
}

//
// Der Anzeigedienst hat drei Schriften; mehr steht nicht zur Wahl.
//
static const struct { const char *text, *face; int weight; } aFonts[] = {
   { "Normal",            "System",   400 },
   { "Fett",              "System",   700 },
   { "Feste Breite",      "Terminal", 400 },
};

INT_PTR
FontDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   INT i;

   switch (wMsg) {
   case WM_INITDIALOG:
      for (i = 0; i < COUNTOF(aFonts); i++)
         SendDlgItemMessage(hDlg, IDD_NAME, LB_ADDSTRING, 0, aFonts[i].text);
      GetPrivateProfileString(szSettings, szFace, szNULL, szTitle, COUNTOF(szTitle), szTheINIFile);
      i = !lstrcmpi(szTitle, aFonts[2].face) ? 2 :
         GetPrivateProfileInt(szSettings, szFaceWeight, 400, szTheINIFile) > 550;
      SendDlgItemMessage(hDlg, IDD_NAME, LB_SETCURSEL, i, 0L);
      CheckDlgButton(hDlg, IDD_LOWERCASE, (wTextAttribs & TA_LOWERCASE) != 0);
      CheckDlgButton(hDlg, IDD_LOWERCASEALL, (wTextAttribs & TA_LOWERCASEALL) != 0);
      return TRUE;

   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {
      case IDD_NAME:
         if (GET_WM_COMMAND_CMD(wParam, lParam) != LBN_DBLCLK)
            break;
         // fall through
      case IDOK:
         i = (INT)SendDlgItemMessage(hDlg, IDD_NAME, LB_GETCURSEL, 0, 0L);
         wTextAttribs &= ~(TA_LOWERCASE | TA_LOWERCASEALL);
         if (IsDlgButtonChecked(hDlg, IDD_LOWERCASE))
            wTextAttribs |= TA_LOWERCASE;
         if (IsDlgButtonChecked(hDlg, IDD_LOWERCASEALL))
            wTextAttribs |= TA_LOWERCASEALL;
         EndDialog(hDlg, i < 0 ? 1 : i + 1);
         break;
      case IDCANCEL:
         EndDialog(hDlg, 0);
         break;
      }
   }
   return FALSE;
}

VOID
NewFont()
{
   HFONT hOldFont;
   HGDIOBJ hOld;

   HWND hwnd, hwndT, hwndT2;
   HDC hdc;
   INT res;

   res = DialogBox(hAppInstance, FONTDLG, hwndFrame, FontDlgProc);

   if (res <= 0)
      return;

   wTextAttribs &= ~TA_ITALIC;

   WritePrivateProfileString(szSettings, szFace, aFonts[res - 1].face, szTheINIFile);
   WritePrivateProfileBool(szLowerCase, wTextAttribs);
   WritePrivateProfileBool(szFaceWeight, aFonts[res - 1].weight);

   hOldFont = hFont;

   hFont = wf_font(0, aFonts[res - 1].weight, 0, aFonts[res - 1].face);

   if (!hFont) {
      hFont = hOldFont;
      return;
   }

   // recalc all the metrics for the new font

   hdc = GetDC(NULL);
   hOld = SelectObject(hdc, hFont);
   GetTextStuff(hdc);
   if (hOld)
      SelectObject(hdc, hOld);
   ReleaseDC(NULL, hdc);


   RepaintDrivesForFontChange(wf_active());

   // now update all listboxes that are using the old
   // font with the new font

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd;
      hwnd = GetWindow(hwnd, GW_HWNDNEXT)) {

      if (GetWindow(hwnd, GW_OWNER))
         continue;

      if ((INT)GetWindowLongPtr(hwnd, GWL_TYPE) == TYPE_SEARCH) {
         SendMessage((HWND)GetDlgItem(hwnd, IDCW_LISTBOX), WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
         SendMessage((HWND)GetDlgItem(hwnd, IDCW_LISTBOX), LB_SETITEMHEIGHT, 0, (LONG)dyFileName);

         // SearchWin font ext
         // in case font changed, update maxExt

         SendMessage(hwnd, FS_CHANGEDISPLAY, CD_SEARCHFONT, 0L);

      } else {

         if (hwndT = HasDirWindow(hwnd)) {

            hwndT2 = GetDlgItem(hwndT, IDCW_LISTBOX);
            SetLBFont(hwndT,
                      hwndT2,
                      hFont,
                      GetWindowLongPtr(hwnd, GWL_VIEW),
                      (LPXDTALINK)GetWindowLongPtr(hwndT, GWL_HDTA));

            InvalidateRect(hwndT2, NULL, TRUE);
         }

         if (hwndT = HasTreeWindow(hwnd)) {

            // the tree list box

            hwndT = GetDlgItem(hwndT, IDCW_TREELISTBOX);

            SendMessage(hwndT, WM_SETFONT, (WPARAM)hFont, MAKELPARAM(TRUE, 0));
            SendMessage(hwndT, LB_SETITEMHEIGHT, 0, (LONG)dyFileName);

            /*
             *  Force the recalculation of GWL_XTREEMAX (max text extent).
             */
            SendMessage(HasTreeWindow(hwnd), TC_RECALC_EXTENT, (WPARAM)hwndT, 0L);
         }
      }
   }
   DeleteObject(hOldFont); // done with this now, delete it
}


/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  ConfirmDlgProc() -                                                      */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
ConfirmDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
  UNREFERENCED_PARAMETER(lParam);

  switch (wMsg)
    {
      case WM_INITDIALOG:
          CheckDlgButton(hDlg, IDD_DELETE,  bConfirmDelete);
          CheckDlgButton(hDlg, IDD_SUBDEL,  bConfirmSubDel);
          CheckDlgButton(hDlg, IDD_REPLACE, bConfirmReplace);
          CheckDlgButton(hDlg, IDD_MOUSE,   bConfirmMouse);
          CheckDlgButton(hDlg, IDD_CONFIG,  bConfirmFormat);
          CheckDlgButton(hDlg, IDD_READONLY,bConfirmReadOnly);
          break;

      case WM_COMMAND:
          switch (GET_WM_COMMAND_ID(wParam, lParam))
            {
              case IDCANCEL:
                  EndDialog(hDlg, FALSE);
                  break;

              case IDOK:
                  bConfirmDelete  = IsDlgButtonChecked(hDlg, IDD_DELETE);
                  bConfirmSubDel  = IsDlgButtonChecked(hDlg, IDD_SUBDEL);
                  bConfirmReplace = IsDlgButtonChecked(hDlg, IDD_REPLACE);
                  bConfirmMouse   = IsDlgButtonChecked(hDlg, IDD_MOUSE);
                  bConfirmFormat  = IsDlgButtonChecked(hDlg, IDD_CONFIG);

                  bConfirmReadOnly= IsDlgButtonChecked(hDlg, IDD_READONLY);

                  WritePrivateProfileBool(szConfirmDelete,  bConfirmDelete);
                  WritePrivateProfileBool(szConfirmSubDel,  bConfirmSubDel);
                  WritePrivateProfileBool(szConfirmReplace, bConfirmReplace);
                  WritePrivateProfileBool(szConfirmMouse,   bConfirmMouse);
                  WritePrivateProfileBool(szConfirmFormat,  bConfirmFormat);

                  WritePrivateProfileBool(szConfirmReadOnly,bConfirmReadOnly);

                  EndDialog(hDlg, TRUE);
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
KillQuoteTrailSpace( LPTSTR szFile )
{
   register LPTSTR pc;
   register LPTSTR pcNext;
   LPTSTR pcLastSpace = NULL;

   // Could reuse szFile, but that's ok,
   // we use it as a register probably anyway.

   pc = pcNext = szFile;

   while ( *pcNext ) {

      if ( CHAR_DQUOTE == *pcNext ) {
         pcNext++;
         continue;
      }

      if ( CHAR_SPACE == *pcNext ) {
         if ( !pcLastSpace ) {
            pcLastSpace = pc;
         }
      } else {
         pcLastSpace = NULL;
      }

      *pc++ = *pcNext++;
   }

   // Delimit!
   *pc = CHAR_NULL;

   // Now axe trailing spaces;
   if (pcLastSpace)
      *pcLastSpace = CHAR_NULL;
}



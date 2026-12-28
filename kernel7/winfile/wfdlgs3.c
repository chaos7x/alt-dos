/********************************************************************

   wfdlgs3.c

   Windows File System Dialog procedures

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"
#include "lfn.h"
#include "wfcopy.h"

#define LABEL_NTFS_MAX 32
#define LABEL_FAT_MAX  11

VOID MDIClientSizeChange(HWND hwndActive, INT iFlags);

/*--------------------------------------------------------------------------*/
/*                                                                          */
/*  DiskLabelDlgProc() -                                                    */
/*                                                                          */
/*--------------------------------------------------------------------------*/

INT_PTR
DiskLabelDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   TCHAR szNewVol[MAXPATHLEN];
   LPTSTR lpszVol;
   TCHAR szDrive[] = SZ_ACOLON;
   DRIVE drive;
   INT i;

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {
   case WM_INITDIALOG:

      //
      // Get the current volume label
      //
      drive = GetSelectedDrive();

      DRIVESET(szDrive,drive);

      if (!IsTheDiskReallyThere(hDlg, szDrive, FUNC_LABEL, FALSE)) {
         EndDialog(hDlg, FALSE);
         break;
      }

      GetVolumeLabel(drive, &lpszVol, FALSE);

      //
      // Display the current volume label.
      //
      SetDlgItemText(hDlg, IDD_NAME, lpszVol);

      //
      // Set the limit.
      // LATER: figure a more generic way of doing this.
      //

      i = IsNTFSDrive(drive) ?
         LABEL_NTFS_MAX :
         LABEL_FAT_MAX;

      SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, i, 0L);
      break;

   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {
      case IDCANCEL:
         EndDialog(hDlg, FALSE);
         break;

      case IDOK:
         {
            HWND hwnd;
            DWORD dwError;

            DRIVE drive;
            DRIVEIND driveInd;

            GetDlgItemText(hDlg, IDD_NAME, szNewVol, COUNTOF(szNewVol));

            if (!ChangeVolumeLabel(drive=GetSelectedDrive(), szNewVol)) {

               dwError = GetLastError();
               if ( ERROR_ACCESS_DENIED == dwError ) {
                  LoadString(hAppInstance, IDS_LABELACCESSDENIED, szMessage, COUNTOF(szMessage));
               } else {
                  LoadString(hAppInstance, IDS_LABELDISKERR, szMessage, COUNTOF(szMessage));
               }

               GetWindowText(hDlg, szTitle, COUNTOF(szTitle));
               MessageBox(hDlg, szMessage, szTitle, MB_OK | MB_ICONSTOP);
               EndDialog(hDlg, FALSE);
               break;
            }

            //
            // invalidate VolInfo[drive] to refresh off disk
            //
            I_VolInfo(drive);

            //
            // Scan through to fine Ind.
            //
            for ( driveInd=0; driveInd < cDrives; driveInd++ ) {
               if ( rgiDrive[driveInd] == drive ) {
                  SelectToolbarDrive( driveInd );
                  break;
               }
            }

            for (hwnd = GetWindow(hwndMDIClient, GW_CHILD);
               hwnd;
               hwnd = GetWindow(hwnd, GW_HWNDNEXT)) {

               // refresh windows on this drive

               if (GetSelectedDrive() == (INT)GetWindowLongPtr(hwnd, GWL_TYPE))
                  SendMessage(hwnd, FS_CHANGEDRIVES, 0, 0L);

            }
            EndDialog(hDlg, TRUE);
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
/*  FormatDlgProc() -                                                       */
/*                                                                          */
/*--------------------------------------------------------------------------*/

//
// Das Formatieren selbst uebernimmt FORMAT in einem Textfenster: es fragt,
// zeigt den Fortschritt und nennt am Ende den freien Platz.
//
INT_PTR
FormatDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   TCHAR szCmd[64], szLabel[LABEL_FAT_MAX + 1];
   INT  i, iSel;

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {
   case WM_INITDIALOG:

      iSel = 0;

      for (i = 0; i < cDrives; i++) {

         INT n;
         DRIVE drive = rgiDrive[i];

         // das Startlaufwerk formatiert niemand aus Versehen

         if (IsCDRomDrive(drive) || IsRemoteDrive(drive) || drive == 2)
            continue;

         wsprintf(szCmd, "%c:", drive + CHAR_A);
         n = (INT)SendDlgItemMessage(hDlg, IDD_DRIVE, CB_ADDSTRING, 0, szCmd);
         SendDlgItemMessage(hDlg, IDD_DRIVE, CB_SETITEMDATA, n, drive);
         if (drive == GetSelectedDrive())
            iSel = n;
      }

      SendDlgItemMessage(hDlg, IDD_DRIVE, CB_SETCURSEL, iSel, 0L);
      SendDlgItemMessage(hDlg, IDD_NAME, EM_LIMITTEXT, LABEL_FAT_MAX, 0L);
      break;

   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {

      case IDCANCEL:
         EndDialog(hDlg, FALSE);
         break;

      case IDOK:

         iSel = (INT)SendDlgItemMessage(hDlg, IDD_DRIVE, CB_GETCURSEL, 0, 0L);
         if (iSel < 0)
            break;
         i = (INT)SendDlgItemMessage(hDlg, IDD_DRIVE, CB_GETITEMDATA, iSel, 0L);
         GetDlgItemText(hDlg, IDD_NAME, szLabel, COUNTOF(szLabel));

         wsprintf(szCmd, "FORMAT %c:%s", i + CHAR_A,
            IsDlgButtonChecked(hDlg, IDD_VERIFY) ? " /Q" : "");
         if (szLabel[0]) {
            lstrcat(szCmd, " \"/V:");
            lstrcat(szCmd, szLabel);
            lstrcat(szCmd, "\"");
         }

         // Fenster auf dem Laufwerk zeigen danach den alten Stand (F5)

         I_VolInfo(i);
         R_Space(i);

         EndDialog(hDlg, TRUE);
         GuiWinExec(szCmd, SW_SHOWNORMAL);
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
ProgressDlgProc(register HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   static PCOPYINFO pCopyInfo;
   TCHAR szTitle[MAXTITLELEN];

   switch (wMsg) {
   case WM_INITDIALOG:

      hdlgProgress = hDlg;
      pCopyInfo = (PCOPYINFO) lParam;

      // Set the destination directory in the dialog.
      // use IDD_TONAME 'cause IDD_TO gets disabled....

      // The dialog title defaults to "Moving..."
      if (pCopyInfo->dwFunc == FUNC_COPY) {

         LoadString(hAppInstance,
                    IDS_COPYINGTITLE,
                    szTitle,
                    COUNTOF(szTitle));

         SetWindowText(hdlgProgress, szTitle);

      } else {

         SetDlgItemText(hdlgProgress, IDD_TOSTATUS, szNULL);
      }


      //
      // Move/Copy things.
      //

      if (WFMoveCopyDriver(pCopyInfo)) {

         //
         // Error message!!
         //

         EndDialog(hDlg, GetLastError());
      }
      break;

   case FS_COPYDONE:

      //
      // Only cancel out if pCopyInfo == lParam
      // This indicates that the proper thread quit.
      //
      // wParam holds return value
      //

      if (lParam == (LPARAM)pCopyInfo) {

         EndDialog(hDlg, wParam);
      }
      break;


   case WM_COMMAND:
      switch (GET_WM_COMMAND_ID(wParam, lParam)) {

      case IDCANCEL:

         pCopyInfo->bUserAbort = TRUE;

         //
         // What should be the return value??
         //
         EndDialog(hDlg, 0);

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


// update all the windows and things after drives have been connected
// or disconnected.

VOID
UpdateConnections(BOOL bUpdateDriveList)
{
   HWND hwnd, hwndNext, hwndDrive, hwndTree;
   INT i;
   DRIVE drive;
   HCURSOR hCursor;
   LPTSTR lpszVol;
   LPTSTR lpszOldVol;

   hCursor = SetCursor(IDC_WAIT);
   ShowCursor(TRUE);

   if (bUpdateDriveList) {
      UpdateDriveList();
   }

   // close all windows that have the current drive set to
   // the one we just disconnected

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd; hwnd = hwndNext) {

      hwndNext = GetWindow(hwnd, GW_HWNDNEXT);

      // ignore the titles and search window
      if (GetWindow(hwnd, GW_OWNER) || hwnd == hwndSearch)
         continue;

      drive = GetWindowLongPtr(hwnd, GWL_TYPE);

      //
      // IsValidDisk uses GetDriveType which was updated if
      // bUpdateDriveList == TRUE.
      //

      if (IsValidDisk(drive)) {

         //
         // Invalidate cache to get real one in case the user reconnected
         // d: from \\popcorn\public to \\rastaman\ntwin
         //
         // Previously used MDI window title to determine if the volume
         // has changed.  Now we will just check DriveInfo structure
         // (bypass status bits).
         //

         //
         // Now only do this for remote drives!
         //

         if (IsRemoteDrive(drive)) {

            R_NetCon(drive);

            if (!WFGetConnection(drive, &lpszVol, FALSE, ALTNAME_REG)) {
               lpszOldVol = (LPTSTR) GetWindowLongPtr(hwnd, GWL_VOLNAME);

               if (lpszOldVol && lpszVol) {

                  if (lstrcmpi(lpszVol, lpszOldVol)) {

                     //
                     // updatedrivelist/initdrivebitmaps called above;
                     // don't do here
                     //
                     RefreshWindow(hwnd, FALSE, TRUE);
                  }
               }
            }
         }

      } else {

         //
         // this drive has gone away
         //
         if (IsLastWindow()) {
            // disconecting the last drive
            // set this guy to the first non floppy / cd rom

            for (i = 0; i < cDrives; i++) {
               if (!IsRemovableDrive(rgiDrive[i]) && !IsCDRomDrive(rgiDrive[i])) {
                  SendMessage(hwndDriveBar, FS_SETDRIVE, i, 0L);
                  break;
               }
            }
         } else if ((hwndTree = HasTreeWindow(hwnd)) &&
            GetWindowLongPtr(hwndTree, GWL_READLEVEL)) {

            //
            // abort tree walk
            //
            bCancelTree = TRUE;

         } else {
            SendMessage(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0L);
         }
      }
   }

   // why is this here?  Move it further, right redisplay if at all.
   // Reuse hwndDrive as the current window open!

   hwndDrive = wf_active();

   i = (INT) GetWindowLongPtr(hwndDrive, GWL_TYPE);

   if (TYPE_SEARCH == i) {
      i = DRIVEID(SearchInfo.szSearch);
   }

   FillToolbarDrives(i);

   //
   // don't refresh, done in FillToolbarDrives
   //
   SwitchDriveSelection(hwndDrive,FALSE);

   //
   // Don't refresh toolbar... it doesn't change!
   //
   MDIClientSizeChange(NULL,DRIVEBAR_FLAG); /* update/resize drive bar */

   ShowCursor(FALSE);
   SetCursor(hCursor);

}

INT_PTR
DrivesDlgProc(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam)
{
   DRIVEIND driveInd;
   INT iSel;
   HWND hwndActive;

   UNREFERENCED_PARAMETER(lParam);

   switch (wMsg) {
   case WM_INITDIALOG:
      {
         INT nCurDrive;
         DRIVEIND nIndex;
         LPTSTR lpszVolShare;

         nCurDrive = GetSelectedDrive();
         nIndex = 0;

         for (driveInd=0; driveInd < cDrives; driveInd++) {

            BuildDriveLine(&lpszVolShare, driveInd, FALSE, ALTNAME_SHORT);

            if (nCurDrive == rgiDrive[driveInd])
               nIndex = driveInd;

            SendDlgItemMessage(hDlg, IDD_DRIVE, LB_ADDSTRING, 0, (LPARAM)lpszVolShare);
         }
         SendDlgItemMessage(hDlg, IDD_DRIVE, LB_SETCURSEL, nIndex, 0L);
         break;
      }

   case WM_COMMAND:

      switch (GET_WM_COMMAND_ID(wParam, lParam)) {
      case IDD_DRIVE:
         if (GET_WM_COMMAND_CMD(wParam, lParam) != LBN_DBLCLK)
            break;

         // fall through
      case IDOK:
         iSel = (INT)SendDlgItemMessage(hDlg, IDD_DRIVE, LB_GETCURSEL, 0, 0L);
         EndDialog(hDlg, TRUE);

         hwndActive = wf_active();

         if (hwndDriveBar) {

            //
            // If same drive, don't steal (lparam)
            //
            SendMessage(hwndDriveBar, FS_SETDRIVE, iSel, 1L);
         }
         break;

      case IDCANCEL:
         EndDialog(hDlg, FALSE);
         break;

      }
      break;
   default:

      return FALSE;
   }
   return TRUE;
}

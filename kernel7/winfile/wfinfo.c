/********************************************************************

   wfinfo.c

   Handles caching and refreshing of drive information.

   Copyright (c) Microsoft Corporation. All rights reserved.
   Licensed under the MIT License.

********************************************************************/

#include "winfile.h"


#define U_HEAD(type) \
   VOID \
   U_##type (DRIVE drive) { \
   PDRIVEINFO pDriveInfo = &aDriveInfo[drive];

//
// Warning:
//
// Never jump into or out of a IF_READ END_IF or ENTER_MODIFY EXIT_MODIFY
// blocks for obvious critical section reasons.
//
#define IF_READ(type) \
   if (!pDriveInfo->s##type.bValid || pDriveInfo->s##type.bRefresh) {

#define ENTER_MODIFY(type) \
   EnterCriticalSection(&CriticalSectionInfo##type); \
   if (!pDriveInfo->s##type.bValid || pDriveInfo->s##type.bRefresh) {

#define EXIT_MODIFY(type) \
      pDriveInfo->s##type.bValid   = TRUE; \
      pDriveInfo->s##type.bRefresh = FALSE; \
   } \
   LeaveCriticalSection(&CriticalSectionInfo##type);

#define END_IF(type)     }

#define SET_RETVAL(type, val) \
   pDriveInfo->s##type.dwRetVal = (val)

#define U_CLOSE(type) \
   return; }

INT  UpdateDriveListWorker(VOID);


CRITICAL_SECTION CriticalSectionUpdate;

//
// Translation table from ALTNAME -> WNFMT_*
//
DWORD adwAltNameTrans[MAX_ALTNAME] = {
   0,           // Must match ALTNAME_MULTI
   0          // Must match ALTNAME_SHORT
};

//
// In characters
//
#define REMOTE_DEFAULT_SIZE (64-DRIVE_INFO_NAME_HEADER)


//
// Initialize/destroy Info handler
//
VOID
M_Info(VOID)
{
   InitializeCriticalSection(&CriticalSectionUpdate);
}

VOID
D_Info(VOID)
{
   DeleteCriticalSection(&CriticalSectionUpdate);
}

U_HEAD(Type)

   TCHAR szDrive[] = SZ_ACOLONSLASH;
   UINT uType;

   DRIVESET(szDrive, drive);

   IF_READ(Type)
      uType = GetDriveType(szDrive);

      ENTER_MODIFY(Type)

         pDriveInfo->uType = uType;

      EXIT_MODIFY(Type)

   END_IF(Type)

U_CLOSE(Type)

U_HEAD(Space)

   LARGE_INTEGER qFreeSpace;
   LARGE_INTEGER qTotalSpace;

   IF_READ(Space)
      GetDiskSpace(drive, &qFreeSpace, &qTotalSpace);

      ENTER_MODIFY(Space)

         aDriveInfo[drive].qFreeSpace = qFreeSpace;
         aDriveInfo[drive].qTotalSpace= qTotalSpace;

      EXIT_MODIFY(Space)

   END_IF(Space)

U_CLOSE(Space)


// Must leave DRIVE_INFO_NAME_HEADER (4) characters header free!

U_HEAD(VolInfo)

   TCHAR szVolName[COUNTOF(pDriveInfo->szVolNameMinusFour)-4];
   DWORD dwVolumeSerialNumber;
   DWORD dwMaximumComponentLength;
   DWORD dwFileSystemFlags;
   TCHAR szFileSysName[COUNTOF(pDriveInfo->szFileSysName)];
   TCHAR szTemp[MAX_FILESYSNAME];

   DWORD dwRetVal;

   IF_READ(VolInfo)
      dwRetVal = FillVolumeInfo( drive,
                                 szVolName,
                                 &dwVolumeSerialNumber,
                                 &dwMaximumComponentLength,
                                 &dwFileSystemFlags,
                                 szFileSysName );

      ENTER_MODIFY(VolInfo)

         SET_RETVAL(VolInfo, dwRetVal);

         lstrcpy(pDriveInfo->szVolNameMinusFour+4, szVolName);
         pDriveInfo->dwVolumeSerialNumber = dwVolumeSerialNumber;
         pDriveInfo->dwMaximumComponentLength = dwMaximumComponentLength;
         pDriveInfo->dwFileSystemFlags = dwFileSystemFlags;

         lstrcpy(pDriveInfo->szFileSysName, szFileSysName);
         if (dwFileSystemFlags & FS_VOL_IS_COMPRESSED)
         {
             /*
              *  Drive is compressed, so get the "compressed" string.
              */
             LoadString( hAppInstance,
                         IDS_DRIVE_COMPRESSED,
                         szTemp,
                         COUNTOF(szTemp) );

             /*
              *  Append the "compressed" string to the file system name.
              */
             lstrcat( pDriveInfo->szFileSysName, szTemp );
         }

         pDriveInfo->dwVolNameMax = lstrlen(szVolName);

      EXIT_MODIFY(VolInfo)

   END_IF(VolInfo)

U_CLOSE(VolInfo)


/* AT-DOS: der Name eines Netzlaufwerks ist die Bezeichnung, die der Dienst
 * meldet (Rechner und Freigabe). Eine Zeile, lang und kurz gleich. */
U_HEAD(NetCon)

   LPTSTR p;
   INT i;

   if (!IsRemoteDrive(drive) || pDriveInfo->bRemembered)
      return;

   IF_READ(NetCon)

      U_VolInfo(drive);
      SET_RETVAL(NetCon, GETRETVAL(VolInfo, drive));

      for (i = 0; i < MAX_ALTNAME; i++) {

         LocalFree(pDriveInfo->lpszRemoteNameMinusFour[i]);
         p = (LPTSTR) LocalAlloc(LPTR, DRIVE_INFO_NAME_HEADER +
            lstrlen(pDriveInfo->szVolNameMinusFour + 4) + 1);

         pDriveInfo->lpszRemoteNameMinusFour[i] = p;
         pDriveInfo->dwLines[i] = 1;

         if (p)
            lstrcpy(p + DRIVE_INFO_NAME_HEADER, pDriveInfo->szVolNameMinusFour + 4);
         else
            SET_RETVAL(NetCon, ERROR_NOT_ENOUGH_MEMORY);
      }
      pDriveInfo->dwAltNameError = GETRETVAL(NetCon, drive);
      pDriveInfo->sNetCon.bValid   = TRUE;
      pDriveInfo->sNetCon.bRefresh = FALSE;

   END_IF(NetCon)

U_CLOSE(NetCon)


D_PROTO(NetCon)
{
   INT i;
   DRIVE drive;

   for (drive = 0; drive < MAX_DRIVES; drive++)
      for (i = 0; i < MAX_ALTNAME; i++)
         LocalFree(aDriveInfo[drive].lpszRemoteNameMinusFour[i]);

   D_Destroy(NetCon);
}


#define DOCBUCKETMAXBIT 5
#define DOCBUCKETMAX (1 << DOCBUCKETMAXBIT)

#define DOCHASHFUNC(x) (x[0] & ~(~0 << DOCBUCKETMAXBIT))

struct _DOC_BUCKET {
   PDOCBUCKET next;
   DWORD dwParm;
   TCHAR szExt[EXTSIZ];
} DOCBUCKET;


/////////////////////////////////////////////////////////////////////
//
// Name:     DocConstruct
//
// Synopsis: Creates and initializes Doc structure for IsDocument
//
// IN        VOID
//
// Return:   PPDOCBUCKET or NULL
//
// Assumes:
//
// Effects:
//
//
// Notes:
//
/////////////////////////////////////////////////////////////////////

PPDOCBUCKET
DocConstruct(VOID)
{
   return (PPDOCBUCKET) LocalAlloc(LPTR, sizeof(PDOCBUCKET)*DOCBUCKETMAX);
}


/////////////////////////////////////////////////////////////////////
//
// Name:     DocDestruct
//
// Synopsis: Frees doc structure
//
// INC       PPDOCBUCKET -- Doc structure to free
//
// Return:   VOID
//
// Assumes:
//
// Effects:  PDOCBUCKET is destroyed
//
//
// Notes:
//
/////////////////////////////////////////////////////////////////////

VOID
DocDestruct(PPDOCBUCKET ppDocBucket)
{
   INT i;
   PDOCBUCKET pDocBucket;
   PDOCBUCKET pDocBucketNext;

   if (!ppDocBucket)
      return;

   for(i=0; i<DOCBUCKETMAX; i++) {

      for(pDocBucket = ppDocBucket[i]; pDocBucket;
         pDocBucket=pDocBucketNext) {

         pDocBucketNext = pDocBucket->next;
         LocalFree((HLOCAL)pDocBucket);
      }
   }
   LocalFree(ppDocBucket);
}


/////////////////////////////////////////////////////////////////////
//
// Name:     RemoveEndQuote
//
// Synopsis: Removes the quote at the end of the extension string.
//
// INC       lpszExt     -- Extension string
//
// Return:   Nothing
//
// Assumes:  No leading quote.  Will remove all quotes in the string
//           starting from the end of the string.
//
// Effects:  lpszExt is modified
//
// Notes:
//
/////////////////////////////////////////////////////////////////////

VOID
RemoveEndQuote(
    LPTSTR lpszExt)
{
    LPTSTR ptr;

    if (lpszExt)
    {
        ptr = lpszExt + (lstrlen(lpszExt) - 1);
        while ((ptr >= lpszExt) && (*ptr == CHAR_DQUOTE))
        {
            *ptr = CHAR_NULL;
            ptr--;
        }
    }
}


/////////////////////////////////////////////////////////////////////
//
// Name:     DocInsert
//
// Synopsis: Inserts an extension into a pDocBucket structre
//
// INOUTC    ppDocBucket  --  Doc struct to add to
// INOUTC    lpszExt      --  Extension to add
//
// Return:   INT   -1  Item already exists
//                 0   Error
//                 1   Successfully added
//
// Assumes:
//
// Effects:  ppDocBucket is updated
//           lpszExt is lowercased.
//
//
// Notes:    Stores everything in lowercase
//
/////////////////////////////////////////////////////////////////////

INT
DocInsert(PPDOCBUCKET ppDocBucket,
         LPTSTR lpszExt,
         DWORD dwParm)
{
   PDOCBUCKET pDocBucket;
   INT iBucket;
   TCHAR szExt[EXTSIZ];


   //
   // Only allow certain lengths; if invalid ppDocBucket, fail
   //
   if (lstrlen(lpszExt) >= EXTSIZ || !ppDocBucket)
      return FALSE;

   //
   // Disallow duplicates
   //
   if (DocFind(ppDocBucket, lpszExt)) {
      return -1;
   }

   pDocBucket = (PDOCBUCKET) LocalAlloc(LPTR,sizeof(DOCBUCKET));

   if (!pDocBucket) {
      return 0;
   }

   iBucket = DOCHASHFUNC(lpszExt);

   //
   // Set up bucket; always char lower
   //
   pDocBucket->next = ppDocBucket[iBucket];

   CharLower(lpszExt);
   lstrcpy(szExt, lpszExt);
   RemoveEndQuote(szExt);
   lstrcpy(pDocBucket->szExt, szExt);

   pDocBucket->dwParm = dwParm;

   ppDocBucket[iBucket] = pDocBucket;

   return 1;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     DocFind
//
// Synopsis: Finds if lpszExt is a document
//
// INC       pDocBucket  -- Structure to search
// INC       lpszExt     -- Ext to check
//
// Return:   pDocBucket, if found,
//           NULL if not.
//
// Assumes:  Properly formed ext, no leading dot.
//
// Effects:  Nothing
//
//
// Notes:
//
/////////////////////////////////////////////////////////////////////

PDOCBUCKET
DocFind(PPDOCBUCKET ppDocBucket, LPTSTR lpszExt)
{
   PDOCBUCKET pDocBucket;
   TCHAR szExt[EXTSIZ];

   //
   // Disallow long exts; if invalid ppDocBucket, fail
   //
   if (lstrlen(lpszExt) >= EXTSIZ || !ppDocBucket)
      return FALSE;

   lstrcpy(szExt, lpszExt);

   CharLower(szExt);
   RemoveEndQuote(szExt);

   for (pDocBucket=ppDocBucket[DOCHASHFUNC(szExt)]; pDocBucket; pDocBucket = pDocBucket->next) {

      if (!lstrcmp(pDocBucket->szExt, szExt)) {

         return pDocBucket;
      }
   }

   return NULL;
}


DWORD DocGetParm(PDOCBUCKET pDocBucket)
{
   return pDocBucket->dwParm;
}

VOID
DocSetParm(PDOCBUCKET pDocBucket, DWORD dwParm)
{
   pDocBucket->dwParm=dwParm;
}


/* AT-DOS: im Original liest ein eigener Thread die Laufwerke, weil Windows NT
 * die gemerkten Netzverbindungen langsam aufzaehlt. Hier gibt es keine gemerkten
 * Verbindungen, und die Art eines Laufwerks steht im Kernel: alles geschieht
 * gleich, der Thread und sein Stapel fallen weg. Die beiden Nachrichten an das
 * Hauptfenster bleiben. */
VOID
UpdateDriveList(VOID)
{
   INT i, cOld = cDrives, rgiOld[MAX_DRIVES];

   for (i = 0; i < cOld; i++)
      rgiOld[i] = rgiDrive[i];
   ResetDriveInfo();

   // rgiDrive ist jetzt schon neu, FS_UPDATEDRIVETYPECOMPLETE saehe keinen Unterschied
   if (cOld != cDrives)
      bDrivesChanged = TRUE;
   for (i = 0; i < cOld && i < cDrives; i++)
      if (rgiOld[i] != rgiDrive[i])
         bDrivesChanged = TRUE;
   PostMessage(hwndFrame, FS_UPDATEDRIVELISTCOMPLETE, UpdateDriveListWorker(), 0L);
}


/////////////////////////////////////////////////////////////////////
//
// Name:     UpdateDriveListWorker
//
// Synopsis: Fills the spare rgiDrive, refreshes volume and net names
//
// Return:   new cDrives value
//
/////////////////////////////////////////////////////////////////////

INT
UpdateDriveListWorker(VOID)
{
   INT cRealDrives = 0;
   INT i;
   PDRIVEINFO pDriveInfo;
   INT iUpdatePhantom = iUpdateReal ^ 1;

   for (i = 0, pDriveInfo = &aDriveInfo[0]; i < MAX_DRIVES; i++, pDriveInfo++) {

      pDriveInfo->bRemembered = FALSE;

      if (pDriveInfo->uType != DRIVE_UNKNOWN &&
         pDriveInfo->uType != DRIVE_NO_ROOT_DIR) {

         rgiDriveReal[iUpdatePhantom][cRealDrives++] = i;
         R_NetCon(i);

         if (IsRemoteDrive(i))
            U_NetCon(i);
         else if (!IsRemovableDrive(i) && !IsCDRomDrive(i))
            U_VolInfo(i);

      } else {

         I_NetCon(i);
      }
      pDriveInfo->bUpdating = FALSE;
   }

   for (i = cRealDrives; i < MAX_DRIVES; i++)
      rgiDriveReal[iUpdatePhantom][i] = 0;

   PostMessage(hwndFrame, FS_UPDATEDRIVETYPECOMPLETE, (WPARAM)cRealDrives, 0L);

   return cRealDrives;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     WFGetConnection
//
// Synopsis: gets connection information including disconnected drives.
//
// INC   drive           Drive # to look up
// INC   bConvertClosed  BOOL   FALSE => convert closed/err drives ret SUCCESS
// OUTC  ppPath          LPTSTR* Net name; user must NOT free!
//                       ppPath[-4] .. ppPath[-1] ARE valid!
//                       ppPath may be NULL!
// INC   dwType          Format of Net Con string (valid for net con only)
//           ALTNAME_MULTI:   multiline format, header valid
//           ALTNAME_SHORT:   short format, header valid
//           ALTNAME_REG:     standard default, header INVALID
//
// Returns:  ERROR_*     error code
//           DE_REGNAME  Regname returned when ALTNAME requested.
//
// Assumes:  If second char is colon (':'), assumes first char is a valid
//           drive letter ([A-Z]).
//
//           drive is a network drive
//
// Effects:  aDriveInfo NetCon cache
//
//
// Notes:    Callee must not free or modify returned buffer. ***  BUT  ***
//           they can modify ppPath[-4] .. ppPath[-1] inclusive if
//           called with any style other than ALTNAME_REG for Networks.
//
//           Header is only valid if return value is 0 and not ALTNAME_REG!!!
//
/////////////////////////////////////////////////////////////////////

DWORD
WFGetConnection(DRIVE drive, LPTSTR* ppPath, BOOL bConvertClosed, DWORD dwType)
{
   register DWORD dwRetVal;
   BOOL bConverted = FALSE;

   //
   // If bUpdating, skip the U_NetCon for speed.
   //
   if (!aDriveInfo[drive].bUpdating) {
      U_NetCon(drive);
   }

   //
   // Get the status of the main network name.
   //
   dwRetVal = GETRETVAL(NetCon,drive);

   //
   // Convert error codes here
   //
   // ERROR_NO_NETWORK         -> ERROR_NOT_CONNECTED
   // ERROR_CONNECTION_UNAVAIL -> remembered
   //
   if (dwRetVal == ERROR_NO_NETWORK) {
      dwRetVal = ERROR_NOT_CONNECTED;
   } else {

      if (!bConvertClosed) {
         if (dwRetVal == ERROR_CONNECTION_UNAVAIL &&
            aDriveInfo[drive].bRemembered) {

            //
            // Since bRemembered is set, we know that the string
            // is valid since it was successfully allocated in
            // UpdateDriveListWorker().
            //
            dwRetVal = ERROR_SUCCESS;
            bConverted = TRUE;
         }
      }
   }

   //
   // Check if we want to return a share name
   //
   if (ppPath) {

      //
      // If updating, return error updating.
      //
      if (aDriveInfo[drive].bUpdating) {

         return DE_UPDATING;
      }

      //
      // Check if we want an altname.
      //
      if (dwType < MAX_ALTNAME) {

         if (aDriveInfo[drive].dwAltNameError) {

            //
            // We had an error, check if main name is ok
            //
            if (!dwRetVal) {

               //
               // Yes, return the main name with an error.
               //
               dwRetVal = DE_REGNAME;
               goto UseRegName;
            }

            //
            // Return this error code
            //
            dwRetVal = aDriveInfo[drive].dwAltNameError;

         } else {

            *ppPath = aDriveInfo[drive].lpszRemoteNameMinusFour[dwType] +
               DRIVE_INFO_NAME_HEADER;
         }

      } else {

         //
         // We want to use the regular name.
         //
         if (!dwRetVal) {

            //
            // No error occurred, this is ok.
            //
UseRegName:
            *ppPath = aDriveInfo[drive].lpszRemoteNameMinusFour[ALTNAME_MULTI] +
               DRIVE_INFO_NAME_HEADER;
         }
      }
   }
   return dwRetVal;
}


/////////////////////////////////////////////////////////////////////
//
// Name:     UpdateDriveListComplete
//
// Synopsis: Worker thread read completed, update everything.
//
// IN        VOID
//
// Return:   VOID
//
//
// Assumes:  We are called via a SendMessage from the worker thread
//           to hwndFrame.  This ensures that we are in a safe state
//           for updating.
//
//           bUpdating for everyone is off
//
//           iUpdateReal has been updated
//
// Effects:  TBC
//
//
// Notes:    UpdateConnections should already close any open windows for
//           quick response time based on rgiDriveType.
//
/////////////////////////////////////////////////////////////////////

VOID
UpdateDriveListComplete(VOID)
{
   HWND hwnd, hwndNext;
   DRIVE drive;
   DRIVEIND driveInd;
   INT CurSel;
   TCHAR szPath[2*MAXPATHLEN];
   LPTSTR lpszVol, lpszOldVol;

   for (hwnd = GetWindow(hwndMDIClient, GW_CHILD); hwnd; hwnd = hwndNext) {

      hwndNext = GetWindow(hwnd, GW_HWNDNEXT);

      // ignore the titles and search window
      if (GetWindow(hwnd, GW_OWNER) || hwnd == hwndSearch)
         continue;

      drive = GetWindowLongPtr(hwnd, GWL_TYPE);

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

         if (!WFGetConnection(drive, &lpszVol, FALSE, ALTNAME_REG)) {
            lpszOldVol = (LPTSTR) GetWindowLongPtr(hwnd, GWL_VOLNAME);

            if (lpszOldVol && lpszVol) {

               if (lstrcmpi(lpszVol, lpszOldVol)) {

                  //
                  // Share has changed, refresh.
                  // Don't call UpdateDriveList... we just did that!
                  //
                  RefreshWindow(hwnd, FALSE, FALSE);

                  continue;
               }
            }
         }

         //
         // Just update drive window title
         //

         GetMDIWindowText(hwnd, szPath, COUNTOF(szPath));
         SetMDIWindowText(hwnd, szPath);
      }
   }

   //
   // Redo all of the drives.
   //
   if (hwndDriveList)
   {
       SendMessage(hwndDriveList, WM_SETREDRAW, FALSE, 0);
       CurSel = SendMessage(hwndDriveList, CB_GETCURSEL, 0, 0);
       for (driveInd = 0; driveInd < cDrives; driveInd++)
       {
           if (aDriveInfo[rgiDrive[driveInd]].dwLines[ALTNAME_MULTI] != 1)
           {
              SendMessage(hwndDriveList, CB_DELETESTRING, driveInd, 0);
              SendMessage(hwndDriveList, CB_INSERTSTRING, driveInd, rgiDrive[driveInd]);
           }
       }
       SendMessage(hwndDriveList, CB_SETCURSEL, CurSel, 0);
       SendMessage(hwndDriveList, WM_SETREDRAW, TRUE, 0);

       InvalidateRect(hwndDriveList, NULL, TRUE);
       UpdateWindow(hwndDriveList);
   }
}


/////////////////////////////////////////////////////////////////////
//
// Name:     ResetDriveInfo
//
// Synopsis: Resets the drive info struct to a stable, minimum info state.
//
// IN      VOID
//
// Return: VOID
//
//
// Assumes:
//
// Effects: cDrives, aDriveInfo, rgiDrive
//
//
// Notes:   !! BUGBUG !!
//
//          Race condition with IsNetDir!
//
/////////////////////////////////////////////////////////////////////

VOID
ResetDriveInfo()
{
   PDRIVEINFO pDriveInfo;
   DRIVE drive;
   INT i;

   //
   // Initialize the count of drives.
   //
   cDrives = 0;

   //
   // We must be quick until the reset events...
   //
   for (drive = 0, pDriveInfo = &aDriveInfo[0];
        drive < MAX_DRIVES;
        drive++, pDriveInfo++)
   {
      R_Type(drive);
      U_Type(drive);

      R_Space(drive);
      R_VolInfo(drive);

      //
      // Should call IsValidDisk, but this is faster.
      //
      if ( (pDriveInfo->uType != DRIVE_UNKNOWN) &&
           (pDriveInfo->uType != DRIVE_NO_ROOT_DIR) )
      {
         //
         // Update cDrives
         //
         rgiDrive[cDrives] = drive;

         pDriveInfo->bRemembered = FALSE;
         pDriveInfo->iOffset = GetDriveOffset(drive);

         if (IsRemoteDrive(drive))
         {
            //
            // Update dwLines for WM_MEASUREITEM
            //
            for (i = 0; i < MAX_ALTNAME; i++)
            {
               pDriveInfo->dwLines[i] = 1;
            }
            C_NetCon(drive, ERROR_SUCCESS);
         }
         else
         {
            C_NetCon(drive, ERROR_NO_NETWORK);
         }

         cDrives++;
      }
      else if (pDriveInfo->bRemembered)
      {
         //
         // Hack: assume remembered connections don't change too much.
         //

         //
         // Also, at this point, the state information in aDriveInfo
         // hasn't changed for this remembered connection.
         //
         rgiDrive[cDrives] = drive;
         cDrives++;
      }

      //
      // Any clearing of drive information should be done
      // here.  As soon as a drive is invalid, we reset the
      // neccesary stuff when it becomes valid.
      // (Must be set for "good" drives elsewhere)
      //

      //
      // Clear all invalid drives' bShareChkFail.
      //
      // (This bool checks if a IsNetDir / IsNetPath fails-- due to
      // WNetGetDirectoryType failing (due to not being adminstrator on
      // remote machine).  Only call WNetGetDirectory once, since it is
      // s-l-o-w for fails.  It's also cached, too.
      //
      pDriveInfo->bShareChkFail  = FALSE;
      pDriveInfo->bShareChkTried = FALSE;

      aDriveInfo[drive].bUpdating = TRUE;
   }
}

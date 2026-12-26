/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Win32s (6.8): Grenze zwischen OLE32.DLL (win32/ole/, 32 Bit) und dem
 * eingebauten OLE 2 der Win16-Schicht (gui/w32ole.c) - docs/WIN32S.md
 * "Stand W4". Beide Seiten binden diese Datei ein.
 *
 * OLE32.DLL setzt Argumente um, die 16-Bit-Seite ruft nur: Worte auf den
 * Stapel, dazu ein Block Speicher (blob), in den Zeiger zeigen.
 */
#ifndef W32OLE_H
#define W32OLE_H

#define OC_NW   40
#define OC_NREL 14
struct w32oc {
    unsigned long  fn;                  /* < 10000h: Nummer aus der Liste
                                           unten (Pascal), sonst Objekt
                                           (Fernzeiger), Methode k (cdecl) */
    unsigned long  blob;                /* im Fenster                     */
    unsigned short k, nw, nrel, blen;
    unsigned short ro, pad;             /* 1: blob nicht zurueckkopieren  */
    unsigned short w[OC_NW];            /* in der Reihenfolge des Pushens
                                           (Pascal) bzw. im Speicher      */
    unsigned short rel[OC_NREL];        /* Nummer des Offset-Worts eines
                                           Zeigers in den Block; 8000h | n:
                                           Zeiger im Block bei n          */
};

/* Funktionen fuer OLE32.DLL ("W32OLE" in gui/w32ole.c), alle stdcall:
   OtInit(Prozedur)       Methoden von 32-Bit-Objekten: Prozedur(Objekt,
                          Schnittstelle << 16 | Methode, Argumentworte)
   OtCall(struct w32oc *) -> DX:AX der Funktion
   OtCopy(fern, Fenster, Laenge, hinaus)
   OtStr(fern, Fenster, Platz)   Text holen -> Laenge
   OtAlloc(Laenge), OtFree(fern)        IMalloc der Win16-Seite
   OtWrap(Objekt, Schnittstelle) -> Fernzeiger mit einer Referenz
   OtUnwrap(fern) -> Objekt des Programms, 0 = keins
   OtGlobal(op, Griff oder Laenge)  0 anlegen, 1 Zeiger, 2 Laenge, 3 frei  */
#define OG_ALLOC 0
#define OG_LOCK  1
#define OG_SIZE  2
#define OG_FREE  3

/* Funktionen von OLE 2 (16 Bit): W32OLE_X(Name, Argumente), Buchstaben wie
   in win32/ole/olemarsh.c. Reihenfolge = Nummer, beide DLLs gehoeren
   zusammen */
#define W32OLE_LIST \
    X(CoRegisterClassObject, coregisterclassobject, "gi00llL") \
    X(CoRevokeClassObject, corevokeclassobject, "l") \
    X(CoGetClassObject, cogetclassobject, "glzgQ") \
    X(CoLockObjectExternal, colockobjectexternal, "i00ww") \
    X(CoDisconnectObject, codisconnectobject, "i00l") \
    X(CLSIDFromProgID, clsidfromprogid, "sG") \
    X(CLSIDFromString16, clsidfromstring, "sG") \
    X(ProgIDFromCLSID, progidfromclsid, "gS") \
    X(CoGetTreatAsClass, cogettreatasclass, "gG") \
    X(CoTreatAsClass, cotreatasclass, "gg") \
    X(CoIsOle1Class, coisole1class, ",g") \
    X(GetClassFile, getclassfile, "sG") \
    X(OleRegGetUserType, olereggetusertype, "glS") \
    X(OleRegGetMiscStatus, olereggetmiscstatus, "glL") \
    X(OleRegEnumVerbs, oleregenumverbs, "gI84") \
    X(OleRegEnumFormatEtc, oleregenumformatetc, "glI83") \
    X(CreateOleAdviseHolder, createoleadviseholder, "I91") \
    X(CreateDataAdviseHolder, createdataadviseholder, "I90") \
    X(CreateDataCache, createdatacache, "i00ggQ") \
    X(OleCreateDefaultHandler, olecreatedefaulthandler, "gi00gQ") \
    X(OleCreate, ole2create, "gglfi98i0BQ") \
    X(OleLoad, oleload, "i0Bgi98Q") \
    X(OleSave, olesave, "i8Ai0Bw") \
    X(OleRun, olerun, "i00") \
    X(OleIsRunning, oleisrunning, ",i92") \
    X(OleLockRunning, olelockrunning, "i00ww") \
    X(OleNoteObjectVisible, olenoteobjectvisible, "i00w") \
    X(OleSetContainedObject, olesetcontainedobject, "i00w") \
    X(OleDraw, ole2draw, "i00lwr") \
    X(OleCreateLink, olecreatelink, "i0Fglfi98i0BQ") \
    X(OleCreateLinkToFile, olecreatelinktofile, "sglfi98i0BQ") \
    X(OleCreateFromData, olecreatefromdata, "i8Eglfi98i0BQ") \
    X(OleCreateStaticFromData, olecreatestaticfromdata, "i8Eglfi98i0BQ") \
    X(OleCreateLinkFromData, olecreatelinkfromdata, "i8Eglfi98i0BQ") \
    X(OleQueryCreateFromData, olequerycreatefromdata, "i8E") \
    X(OleQueryLinkFromData, olequerylinkfromdata, "i8E") \
    X(OleSetClipboard, olesetclipboard, "i8E") \
    X(OleGetClipboard, olegetclipboard, "I8E") \
    X(OleFlushClipboard, oleflushclipboard, "") \
    X(OleIsCurrentClipboard, oleiscurrentclipboard, "i8E") \
    X(RegisterDragDrop, registerdragdrop, "wiA2") \
    X(RevokeDragDrop, revokedragdrop, "w") \
    X(DoDragDrop, dodragdrop, "i8EiA1lL") \
    X(OleCreateMenuDescriptor, olecreatemenudescriptor, ",wV") \
    X(OleDestroyMenuDescriptor, oledestroymenudescriptor, "w") \
    X(OleSetMenuDescriptor, olesetmenudescriptor, "wwwi96i97") \
    X(OleTranslateAccelerator, oletranslateaccelerator, "i96jt") \
    X(IsAccelerator, isaccelerator, ",wwtH") \
    X(CreateBindCtx, createbindctx, "lI0E") \
    X(GetRunningObjectTable, getrunningobjecttable, "lI10") \
    X(CreateFileMoniker, createfilemoniker, "sI0F") \
    X(CreateItemMoniker, createitemmoniker, "ssI0F") \
    X(CreateAntiMoniker, createantimoniker, "I0F") \
    X(CreatePointerMoniker, createpointermoniker, "i00I0F") \
    X(CreateGenericComposite, creategenericcomposite, "i0Fi0FI0F") \
    X(BindMoniker, bindmoniker, "i0FlgQ") \
    X(MkParseDisplayName, mkparsedisplayname, "i0EsLI0F") \
    X(MonikerRelativePathTo, monikerrelativepathto, "i0Fi0FI0Fw") \
    X(MonikerCommonPrefixWith, monikercommonprefixwith, "i0Fi0FI0F") \
    X(OleSaveToStream, ole2savetostream, "i89i0C") \
    X(OleLoadFromStream, ole2loadfromstream, "i0CgQ") \
    X(StgCreateDocfile, stgcreatedocfile, "sllI0B") \
    X(StgOpenStorage, stgopenstorage, "si0BlzlI0B") \
    X(StgIsStorageFile, stgisstoragefile, "s") \
    X(StgCreateDocfileOnILockBytes, stgcreatedocfileonilockbytes, "i0AllI0B") \
    X(StgOpenStorageOnILockBytes, stgopenstorageonilockbytes, "i0Ai0BlzlI0B") \
    X(StgIsStorageILockBytes, stgisstorageilockbytes, "i0A") \
    X(StgSetTimes, stgsettimes, "syyy") \
    X(ReadClassStg, readclassstg, "i0BG") \
    X(WriteClassStg, writeclassstg, "i0Bg") \
    X(ReadFmtUserTypeStg, readfmtusertypestg, "i0BHS") \
    X(WriteFmtUserTypeStg, writefmtusertypestg, "i0Bws") \
    X(GetConvertStg, getconvertstg, "i0B") \
    X(SetConvertStg, setconvertstg, "i0Bw") \
    X(OleCreateFromFile, ole2createfromfile, "zsglfi98i0BQ") \
    X(CoInitialize16, coinitialize, "z") \
    X(CoUninitialize16, couninitialize, ".")
#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * KERNEL32.DLL: Eingaenge fuer selten gebrauchte Funktionen von GDI32 und
 * USER32 (docs/WIN32S.md "Stand C1"). Sie stehen in W32GDI.DLL (win32/gdi/),
 * die erst der erste Aufruf laedt: gebunden werden sie von fast jedem
 * Delphi-Programm, gerufen selten. Ohne windows.h, weil hier nur die Anzahl
 * der Argumente zaehlt.
 */
#pragma disable_message(202, 303)
#define K32
#define WINAPI __stdcall
typedef unsigned long u32;
typedef void *FARPROC;
u32 WINAPI LoadLibraryA(const char *n);
FARPROC WINAPI GetProcAddress(u32 m, const char *n);
void WINAPI SetLastError(u32 e);

static FARPROC lazy(FARPROC *p, const char *n)
{
    static u32 m;
    if (!*p) {
        if (!m)
            m = LoadLibraryA("W32GDI.DLL");
        *p = m ? GetProcAddress(m, n) : 0;
        if (!*p)
            SetLastError(120);         /* ERROR_CALL_NOT_IMPLEMENTED     */
    }
    return *p;
}
#define LZ(n, args, vals) K32 u32 WINAPI n args \
{ static FARPROC p; return lazy(&p, #n) ? ((u32 (WINAPI *)args)p)vals : 0; }
#define LAZY1(n) LZ(n, (u32 a), (a))
#define LAZY2(n) LZ(n, (u32 a, u32 b), (a, b))
#define LAZY3(n) LZ(n, (u32 a, u32 b, u32 c), (a, b, c))
#define LAZY4(n) LZ(n, (u32 a, u32 b, u32 c, u32 d), (a, b, c, d))
#define LAZY5(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e), (a, b, c, d, e))
#define LAZY6(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f), (a, b, c, d, e, f))
#define LAZY7(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g), (a, b, c, d, e, f, g))
#define LAZY8(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h), (a, b, c, d, e, f, g, h))
#define LAZY9(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i), (a, b, c, d, e, f, g, h, i))
#define LAZY10(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i, u32 j), \
                     (a, b, c, d, e, f, g, h, i, j))
#define LAZY12(n) LZ(n, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i, u32 j, u32 k, u32 l), \
                     (a, b, c, d, e, f, g, h, i, j, k, l))
/* erweiterte Metadateien */
LAZY3(PlayEnhMetaFile)
LAZY2(CopyEnhMetaFileA)
LAZY1(DeleteEnhMetaFile)
LAZY3(GetEnhMetaFileBits)
LAZY2(SetEnhMetaFileBits)
LAZY3(GetEnhMetaFileHeader)
LAZY3(GetEnhMetaFilePaletteEntries)
LAZY3(GetEnhMetaFileDescriptionA)
LAZY1(GetEnhMetaFileA)
LAZY5(GetWinMetaFileBits)
LAZY4(SetWinMetaFileBits)
LAZY4(CreateEnhMetaFileA)
LAZY1(CloseEnhMetaFile)
LAZY5(EnumEnhMetaFile)
LAZY4(PlayEnhMetaFileRecord)
LAZY3(GdiComment)
/* Kurven, Stifte, Regionen */
LAZY3(PolylineTo)
LAZY3(PolyBezier)
LAZY3(PolyBezierTo)
LAZY4(PolyDraw)
LAZY9(ArcTo)
LAZY6(AngleArc)
LAZY2(SetArcDirection)
LAZY1(GetArcDirection)
LAZY5(ExtCreatePen)
LAZY3(ExtCreateRegion)
LAZY3(GetRegionData)
LAZY12(MaskBlt)
LAZY10(PlgBlt)
LAZY2(SetColorAdjustment)
LAZY2(GetColorAdjustment)
LAZY3(SetMiterLimit)
LAZY2(GetMiterLimit)
/* Pfade, Flaechen aus Vielecken (gdipath.c) */
LAZY3(CreatePolygonRgn)
LAZY4(CreatePolyPolygonRgn)
LAZY1(BeginPath)
LAZY1(EndPath)
LAZY1(AbortPath)
LAZY1(CloseFigure)
LAZY1(FillPath)
LAZY1(StrokePath)
LAZY1(StrokeAndFillPath)
LAZY1(FlattenPath)
LAZY1(WidenPath)
LAZY1(PathToRegion)
LAZY2(SelectClipPath)
LAZY4(GetPath)
/* Text */
LAZY5(TextOutW)
LAZY8(ExtTextOutW)
LAZY4(GetTextExtentPointW)
LAZY4(GetTextExtentPoint32W)
LAZY2(GetTextMetricsW)
LAZY4(GetCharWidthFloatA)
LAZY4(GetCharABCWidthsFloatA)
LAZY3(GetKerningPairsA)
LAZY3(GetOutlineTextMetricsA)
LAZY6(ExtEscape)
LAZY4(DrawEscape)
LAZY6(DeviceCapabilitiesExA)
/* USER32 */
LAZY4(MessageBoxW)
LAZY10(CreateMDIWindowA)
LAZY10(DrawStateA)
LAZY4(keybd_event)
LAZY5(mouse_event)
/* aus den Beispielen des SDK (gdisdk.c) */
LAZY5(EnumFontFamiliesExA)
LAZY7(SendMessageTimeoutA)
LAZY4(CreateIconFromResource)
LAZY2(LookupIconIdFromDirectory)
LAZY1(AddAtomA)
LAZY1(FindAtomA)
LAZY1(DeleteAtom)
LAZY3(GetAtomNameA)
LAZY3(EnumDateFormatsA)
LAZY3(EnumTimeFormatsA)
K32 u32 WINAPI GetMessageExtraInfo(void) { return 0; }
K32 u32 WINAPI GetKeyboardLayout(u32 t) { (void)t; return 0; }
K32 u32 WINAPI RevertToSelf(void) { return 1; }
K32 u32 WINAPI DdeImpersonateClient(u32 c) { (void)c; return 1; }

/* ---- SHELL32: Bilderliste des Systems und Namensraum (win32/gdi/gdishell.c) ---- */
LAZY5(SHGetFileInfoA)
K32 u32 WINAPI SHGetFileInfo(u32 a, u32 b, u32 c, u32 d, u32 e) { return SHGetFileInfoA(a, b, c, d, e); }
LAZY1(SHGetDesktopFolder)
LAZY1(SHBrowseForFolderA)
K32 u32 WINAPI SHBrowseForFolder(u32 a) { return SHBrowseForFolderA(a); }

/* ---- ADVAPI32: Rechte und Dienste kennt erst NT ---------------------------------- */
#define NOWIDE(t, bad, n, args) K32 t WINAPI n args { SetLastError(120); return bad; }
NOWIDE(u32, 0, OpenProcessToken, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, OpenThreadToken, (u32 a, u32 b, u32 c, u32 d))
NOWIDE(u32, 0, GetTokenInformation, (u32 a, u32 b, u32 c, u32 d, u32 e))
NOWIDE(u32, 0, AdjustTokenPrivileges, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f))
NOWIDE(u32, 0, LookupPrivilegeValueA, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, AllocateAndInitializeSid, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i, u32 j, u32 k))
NOWIDE(u32, 0, EqualSid, (u32 a, u32 b))
NOWIDE(u32, 0, FreeSid, (u32 a))
NOWIDE(u32, 0, InitializeSecurityDescriptor, (u32 a, u32 b))
NOWIDE(u32, 0, SetSecurityDescriptorOwner, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, OpenSCManagerW, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, OpenServiceW, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, CreateServiceW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i, u32 j, u32 k, u32 l, u32 m))
NOWIDE(u32, 0, ChangeServiceConfigW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i, u32 j, u32 k))
NOWIDE(u32, 0, StartServiceW, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, ControlService, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, DeleteService, (u32 a))
NOWIDE(u32, 0, CloseServiceHandle, (u32 a))
NOWIDE(u32, 0, QueryServiceStatus, (u32 a, u32 b))
NOWIDE(u32, 0, LockServiceDatabase, (u32 a))
NOWIDE(u32, 0, UnlockServiceDatabase, (u32 a))
/* Umrisse von Zeichen: "gibt es nicht" (GDI_ERROR) */
NOWIDE(u32, 0xFFFFFFFF, GetGlyphOutlineA, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g))
NOWIDE(u32, 0xFFFFFFFF, GetFontData, (u32 a, u32 b, u32 c, u32 d, u32 e))
NOWIDE(u32, 0, EnumObjects, (u32 a, u32 b, u32 c, u32 d))
/* Koordinaten drehen kann erst NT, Windows 95 kennt nur GM_COMPATIBLE */
NOWIDE(u32, 0, GetWorldTransform, (u32 a, u32 b))
NOWIDE(u32, 0, SetWorldTransform, (u32 a, u32 b))
NOWIDE(u32, 0, ModifyWorldTransform, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, SetGraphicsMode, (u32 a, u32 b))
K32 u32 WINAPI GetGraphicsMode(u32 a) { (void)a; return 1; }
/* W-Funktionen, deren A-Fassung hier steht (die uebrigen: k32ldr.c export) */
NOWIDE(u32, 0, GetModuleHandleW, (u32 a))
NOWIDE(u32, 0, GetComputerNameW, (u32 a, u32 b))
NOWIDE(u32, 0, GetEnvironmentVariableW, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, SearchPathW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f))
NOWIDE(u32, 0, CopyFileW, (u32 a, u32 b, u32 c))
NOWIDE(u32, 0, GetTempFileNameW, (u32 a, u32 b, u32 c, u32 d))
NOWIDE(u32, 0, GetDateFormatW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f))
NOWIDE(u32, 0, GetTimeFormatW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f))
NOWIDE(u32, 0, CreateFileMappingW, (u32 a, u32 b, u32 c, u32 d, u32 e, u32 f))

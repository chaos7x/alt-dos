# OS/2-1.x-Schicht: DOSCALLS, VIOCALLS, KBDCALLS, MOUCALLS

Konzept (21.12.2026), Empfehlung 2 aus dem osFree-Abgleich
(`berichte/osfree-abgleich.md`, vom Nutzer am 21.12.2026 freigegeben:
„Die Empfehlung 1 bis 6 aus dem Dokument passt ganz gut“). Noch kein
Code; Umsetzung und Zielversion entscheidet der Nutzer (Vorschlag unten).

## Ziel

Textprogramme für OS/2 1.x (16 Bit, NE, „VIO-Programme“) und
**Family-API-Programme** (gebundene Dual-Mode-EXE: NE-Teil für OS/2,
Real-Mode-Teil über BIND für DOS) laufen **nativ** als AT-DOS-Programme
– nicht in der DOS-Box. Beispiele der Zeit: Microsoft C 5.1/6.0 und
MASM 5.1 (gebunden), Werkzeuge aus den OS/2-SDKs, Editoren wie
M/MEP, viele Shareware-Werkzeuge. Heute laufen gebundene Programme nur
über ihren Real-Mode-Teil in der Box (`docs/KERNEL.md` „gebunden“).

Kein Presentation Manager – PMWIN/PMGPI bleiben das Gedankenspiel in
`docs/LEITLINIEN.md`.

## Was schon da ist

- **NE-Lader im Kernel** (`kernel/neload.c`, 6.5): EXE und DLL im Format
  von OS/2 1.x, DLL-Selektoren von oben in der LDT wie OS/2 1.x,
  Importe über Ordinalzahl und Name aus Dateien `NAME.DLL`
  (`mod_get`), Register beim Start wie OS/2 1.x (AX Umgebung, BX
  Befehlszeile, CX Datengröße). Open Watcom linkt `format os2`.
- **FAPI ist OS/2-1.x-nah**: Dos*-Aufrufe für Dateien, Speicher
  (DosAllocSeg/Huge/Shr), Prozesse, Threads, Semaphoren, Pipes, Queues
  (`docs/FAPI-IPC.md`), Vio*/Kbd*/Mou* mit logischem Bildschirmpuffer
  (VioGetBuf/VioShowBuf), Signale, DosDevIOCtl.
- Watcom bringt die OS/2-1.x-Kopfdateien (`h/os21x`) und die
  Importbibliothek `lib286/os2/os2.lib` mit – Testprogramme lassen sich
  ohne fremde Werkzeuge bauen.

Damit ist die Schicht im Kern ein Satz **Übersetzungs-DLLs**: dieselben
Namen und Ordinalzahlen wie OS/2 1.x, innen Aufrufe der FAPI.

## Aufbau

    OS/2-1.x-Programm (NE)
       |  call far DOSCALLS.nn  (Pascal, Argumente auf dem Stapel)
    DOSCALLS.DLL / VIOCALLS.DLL / KBDCALLS.DLL / MOUCALLS.DLL /
    NLS.DLL / MSG.DLL / SESMGR.DLL / QUECALLS.DLL   (\DOS\SYSTEM)
       |  call far 0023:0000  (FAPI, Register)
    Kernel

- Eigene DLLs in C (Watcom `format os2 dll`, `-zu`, kein
  Laufzeitsystem), eine Quelle je Gruppe unter `os2/`. Jede Funktion
  holt die Pascal-Argumente, ruft die FAPI und gibt den OS/2-Fehlercode
  zurück (FAPI-Fehlercodes sind schon die von OS/2/DOS; wo nicht,
  Tabelle).
- **Ordinalzahlen** wie OS/2 1.x (aus der Watcom-Importbibliothek bzw.
  FamilyAPI ablesen, als Liste `os2/ordinals.txt` wie
  `gui/ordinals.txt`); fehlende Funktionen als Stub mit
  ERROR_INVALID_FUNCTION und Eintrag im Protokoll – so lädt jedes
  Programm, und das Protokoll zeigt, was fehlt.
- **Infosegmente**: DosGetInfoSeg braucht ein globales (Zeit, Datum,
  Version, aktuelle Sitzung) und ein lokales (PID, Thread, Sitzung) –
  im Kernel als nur lesbare Segmente, die die Uhr fortschreibt (die
  Zeit liegt dort ohnehin; FamilyAPI `kal/GInfoSeg.asm`,
  `LInfoSeg.asm` zeigen den Aufbau).
- **DosExecPgm** startet über FAPI (FX, NE, DOS über die Box);
  **DosGetVersion** meldet 10.30 (OS/2 1.3) bzw. per Schalter
  20.00 für Programme, die das verlangen.
- **Fehlercodes/Meldungen**: DosGetMessage/MSG.DLL mit eigener
  OSO001.MSG-Entsprechung (deutsche Texte), ohne IBM-Dateien.
- **Bildschirm**: VIOCALLS über die Sitzungen (`vio.c`), VioGetPhysBuf
  nur im Vollbild wie bei OS/2; VioRegister/KbdRegister/MouRegister wie
  bei FamilyAPI nicht (selten benutzt).

## FamilyAPI als Vorlage

github.com/osfree-project/FamilyAPI (BSD-3-Clause, Teile des Laders
LGPL): VIO/KBD/MOU/BVS/BMS/BKS auf Stand OS/2 1.0 fertig, DOSCALLS teils
Stub; 16-Bit-Assembler (.8086) für DOS und OS/2. Für uns **Landkarte**,
nicht Unterbau: welche Funktion welche Ordinalzahl hat, welche
Parameter, welche Randfälle (z. B. VioScrollUp mit 0FFFFh Zeilen,
KbdCharIn mit IO_NOWAIT). Unser Code ist C über FAPI; wo eine Routine
1:1 passt, mit Herkunftsvermerk übernehmen (BSD-3 verträgt sich mit
GPL-2.0-or-later).

## Stufen (Vorschlag)

1. **Grundgerüst**: `os2/` mit DOSCALLS (Datei, Speicher, Prozess,
   Zeit, Umgebung, DosExit, DosGetInfoSeg, DosGetVersion), VIOCALLS
   (WrtTTY, WrtCharStrAtt, Scroll*, SetCurPos/GetCurPos, GetMode,
   GetBuf/ShowBuf), KBDCALLS (CharIn, Peek, StringIn), Stubs für den
   Rest, Protokoll. Prüfprogramme aus Watcom (`system os2`) in
   `tests/os2/`. Diskette 5.
2. **Eigene Werkzeuge als OS/2-Programme** gegenprüfen: dieselbe Quelle
   einmal FX, einmal NE (`format os2`), Ausgaben vergleichen.
3. **Gebundene Programme nativ**: Lader nimmt bei MZ mit `e_lfanew` auf
   NE den NE-Teil (statt der Box); Schalter `BOUND=BOX|NATIV` in
   CONFIG.SYS, Vorgabe nativ, Rückfall Box, falls ein Import fehlt.
4. **Rest von DOSCALLS** (Semaphoren, Queues, Monitore nur als Stub,
   DosDevIOCtl-Kategorien), MOUCALLS, NLS, Meldungsdateien.
5. Prüfsteine mit echter Software (Microsoft C 6.0, MASM 5.1, M-Editor,
   Info-ZIP für OS/2 1.x) – nur unter /tmp, nichts ins Repository.

Rückport nach 5.x: die DLLs sind 16-Bit-C ohne 386-Befehle und laufen
unverändert auf dem 286 (NE-Lader ist auf 5.x vorhanden); nur
386-Weichen in der FAPI selbst betreffen sie nicht.

## Zielversion

Im osFree-Abgleich als „6.7/5.7 denkbar, sonst 7.x“ eingeordnet.
Vorschlag: Stufe 1–3 in 6.7/5.7 (Abschluss der 16-Bit-Linie,
`docs/FAHRPLAN.md`), weil es fast nur DLLs über die vorhandene FAPI
sind und die 16-Bit-Linie damit OS/2-1.x-Textprogramme abdeckt; in 7.x
übernimmt FAPI16 (Thunk auf FAPI32, `docs/KERNEL-7X.md`) dieselben DLLs.

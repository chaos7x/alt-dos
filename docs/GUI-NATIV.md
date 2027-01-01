# Eigene GUI-Programme als FX-Prozesse (6.5)

Entscheidung des Nutzers (01.12.2026): „Win16 und auch Win32 später sind ja nur
ein Subsystem.“ Die eigenen Programme der Oberfläche (Shell „Programme“,
„Dateien“, Editor, Uhr, Rechner, Systeminfo) laufen deshalb **nicht** als
Win16-Programme und auch nicht eingebaut in GUI.EXE, sondern als eigene
FX-Prozesse, die mit GUI.EXE über IPC sprechen – wie Programme mit dem
Presentation Manager von OS/2.

Für Programmierer: alle Funktionen mit Beispielen in `docs/GUI-REFERENZ.md`.

## Schichten

```
  FX-Programm (PROGMAN.EXE …)         Win16-Programm (NE)       später Win32
        │ atgui.c (Kundenbibliothek)        │ Importe                │
        │ Warteschlange + gemeinsames Seg.  │ (Teilsystem Win16:     │
        ▼                                   ▼  w16ldr, exports, INT 21h)
  ┌───────────────────────── GUI.EXE (Server) ──────────────────────────┐
  │ Kern: Fenster, Nachrichten, Zeichnen, Eingabe, Steuerelemente,     │
  │ Dialoge, Menüs, Ton (user*.c, gdi.c, dlg.c, menu.c, mm*.c)          │
  └─────────────────────────────────────────────────────────────────────┘
```

Der Kern bleibt, was er ist; seine Funktionen tragen die bekannten Namen
(CreateWindowEx, TextOut …), weil Win16 sie 1:1 braucht. Die eigene
Schnittstelle (`gui/native.txt`) hat aber eigene Nummern und ist von den
Win16-Ordinalzahlen unabhängig. Win32 kommt später als weiteres Teilsystem
daneben.

## Verbindung

- GUI.EXE legt die Warteschlange `\QUEUES\ATGUI` an und liest sie in der
  Hauptschleife ohne Warten (die Schleife läuft ohnehin alle 10 ms).
  Es gibt nur eine Oberfläche: Läuft sie schon in einer anderen Sitzung,
  meldet `GUI` das im Textmodus und endet mit 3 (`gui_twice` in
  gui/main.c, 27.12.2026), das GUI.LOG der laufenden bleibt unberührt.
  Vorher galt die belegte Warteschlange als Speichermangel, und die
  zweite lief ohne eigene Programme mit 640x480 weiter.
- Ein Kunde (`GuiInit`): Warteschlange öffnen (liefert den Server-Task),
  eigene Schlange `\QUEUES\ATGUI\nnnn` anlegen, gemeinsames Segment (32 KB)
  anlegen und mit DosGiveSeg an den Server geben, `GQ_CONNECT` schicken.
  Aufteilung des Segments: Kopf (0), Bündel (256–4095), Rahmen des Kunden
  (4096–24575), Rahmen des Servers für Fernprozeduren (24576–32767),
  `include/guiproto.h`.
- Der Server legt je Kunde einen **Vertreter** an: einen Platz in `wt[]`
  (wie eine Win16-Task) mit eigenem Stapel und einem Instanzsegment mit
  lokaler Halde (für EDIT-Felder der Fenster des Kunden). Alles, was der
  Kunde aufruft, läuft im Vertreter – also mit dessen Fenstern, Schlange
  und Zeitgebern; der Kern merkt keinen Unterschied zu einer Win16-Task.

## Aufrufe

- Kunde -> Server: Rahmen im gemeinsamen Segment (Nummer, Wortzahl,
  Ergebnis, Worte in Pascal-Reihenfolge, Daten dahinter), `QUEUE_WRITE` an
  den Server mit Kennwort `(Vertreter << 8) | GQ_CALL`. Zeiger in den Worten
  sind schon Selektor:Offset **des Servers** im gemeinsamen Segment – der
  Vertreter ruft die Kernfunktion unverändert über `call16`.
- Aufrufe ohne Ergebnis (TextOut, LineTo, SetTextColor …) sammelt die
  Bibliothek und schickt sie gebündelt (`GQ_BATCH`) mit dem nächsten
  Aufruf, der ein Ergebnis braucht – eine Bildschirmseite Text kostet so
  einen Umlauf statt vierzig.
- Server -> Kunde (Fensterprozeduren, Dialogprozeduren, Zeitgeber): die
  Bibliothek meldet ihre Prozeduren mit einer Kennung an; beim Server
  stehen sie als **Fernprozedur** `0002:(Vertreter << 8 | Kennung)`.
  `call16` erkennt den Selektor 0002h (ungültig, nie ein Codesegment) und
  schickt `GQ_PROC` an die Schlange des Kunden. Zeiger in lParam (WM_CREATE,
  WM_GETTEXT, WM_GETMINMAXINFO, WM_DRAWITEM …) werden in den Server-Teil des
  gemeinsamen Segments kopiert und danach zurückkopiert.
- Verschachtelt: wartet der Kunde auf eine Antwort, kann stattdessen ein
  `GQ_PROC` kommen (z. B. WM_CREATE während CreateWindow); seine Prozedur
  darf dabei wieder aufrufen. Ebenso bearbeitet der Vertreter, während er
  auf das Ende einer Fernprozedur wartet, neue Aufrufe des Kunden. Beide
  Seiten belegen Rahmen wie einen Stapel.
- Ende: `GQ_BYE` oder – stirbt der Kunde – die Schlange verschwindet
  (der Kernel räumt sie beim Prozessende weg); die Hauptschleife prüft das
  jede Sekunde, der Vertreter endet, seine Fenster verschwinden.

## Programme starten

WinExec (Shell, Dateien) startet ein NE-Programm wie bisher als Win16-Task,
ein FX-Programm mit `FX_FLAG_GUI` (mkfx `--gui`) losgelöst (EXEC_DETACH,
keine eigene Sitzung) und andere FX-/DOS-Programme in eigener Sitzung.
`GUI Programm` nimmt auch ein FX-Programm; ohne Angabe ist die Shell
`X:\DOS\PROGMAN.EXE` (SYSTEM.INI `[boot] shell=` geht vor).

**Aus CMD** (26.12.2026, 6.8; Wunsch des Nutzers): CMD erkennt Win16-
Programme (NE, Zielsystem Windows) und Win32-Programme der Oberfläche (PE,
Subsystem 2) am Kopf (`gui_kind`) und lädt sie nicht selbst – vorher
versuchte es der Kernel und meldete „DLL fehlt: USER“.

- `GQ_DISPLAY` (6.10, ebenso ohne Verbindung, ohne Antwort): Breite und Höhe,
  die der Bildschirm haben soll. `dsp_run` in `gui/gsrv.c` stellt um, sobald
  die Oberfläche vorn ist, mit unter 8 Bit auf True Color (`VMTOOLS.EXE`,
  `docs/VMWARE.md`).
- Läuft die Oberfläche, bekommt sie den vollen Pfad, die Argumente und das
  aktuelle Verzeichnis: gemeinsames Segment `struct gnexec` und Kennwort
  `GQ_EXEC` an `\QUEUES\ATGUI`, ohne Verbindung (`include/guiproto.h`).
  Die Hauptschleife startet es über `GnExecDir` (`ex_run` in
  `gui/gsrv.c`) und schreibt das Ergebnis zurück. CMD wartet nur auf das
  Laden, nicht auf das Ende – auch in Stapeldateien und mit `START` oder
  `DETACH`. Das Programm sieht die Umgebung der Oberfläche, nicht die von
  CMD.
- Steht CMD in einer eigenen Sitzung, kommt die Oberfläche vorher nach vorn
  (`VW_FRONT`): hinten hielte das Programm beim ersten Zeichnen an.
  Scheitert der Start, meldet es dann ein Fenster statt CMD.
- Läuft sie nicht, startet CMD `X:\DOS\GUI.EXE Programm` und wartet auf ihr
  Ende; mit `START` in einer eigenen Sitzung. Dort dürfen Pfad und
  Argumente zusammen höchstens 127 Zeichen haben.
- FM und andere, die über `CMD /C` starten, können es damit auch.

**Eigene Programme ebenso** (30.12.2026, 6.9; Entscheidung des Nutzers: „GUI
aufrufen“ statt einer Meldung): FX-Programme mit `FX_FLAG_GUI` (NOTEPAD, CALC,
CONTROL …) nehmen aus CMD denselben Weg (`run_win`). Vorher brachen sie ohne
Oberfläche mit „läuft nur in der Oberfläche“ ab; lief sie, öffnete sich das
Fenster hinten, und CMD wartete auf das Ende. Jetzt wartet CMD auch bei ihnen
nur auf das Laden, wenn die Oberfläche läuft.

- REGEDIT und POPUP können auch Textmodus (`FX_FLAG_GUITEXT`, `mkfx --text`):
  Ohne Oberfläche bleiben sie im Textmodus. Läuft sie, gehen sie ohne
  Argumente dorthin; mit Argumenten (`REGEDIT /S x.reg`) startet CMD sie selbst
  und wartet.
- Über SSH (Variable `SSH_CLIENT`, setzt SSHSRV) sieht man den Bildschirm des
  Rechners nicht: CMD meldet „Grafische Programme laufen nicht über SSH“,
  Rückgabewert 1, auch bei Win16/Win32; GUI.EXE startet dort nicht, `GuiInit`
  liefert 0, REGEDIT bleibt also im Textmodus. Einen Telnet-Server gibt es nicht.
- Fehlt `\DOS\GUI.EXE`, sagt CMD es (Rückgabewert 1); fehlt der Speicher,
  meldet es GUI.EXE wie bisher.
- Dabei behoben: Pfade mit Leerzeichen gehen in Anführungszeichen (`WinExec`,
  `GUI "C:\X Y\PROG.EXE"`, `fx_start`), und GUI.EXE setzt seine Befehlszeile
  nach ANSI um – `NOTEPAD grün.txt` fand die Datei sonst nicht.

In QEMU geprüft: mit und ohne laufende Oberfläche NOTEPAD mit relativem Pfad
aus `\Eigene Dateien` (auch aus einer Stapeldatei), Umlaut im Dateinamen (ohne
laufende Oberfläche), Rechner und HELLOW (Win16) aus dem Ordner mit
Leerzeichen, `START CLOCK`, REGEDIT, ohne GUI.EXE; SSH mit OpenSSH gegen SSHD.

Dabei behoben: Nach `START GUI` blieb am Ende eine leere Sitzung stehen,
weil der losgelöste Dienst REGSRV sie offen hielt (`task_end` in
kernel.c: losgelöste Programme ziehen in die erste Sitzung um).

Dateinamen (03.12.2026, Entscheidung des Nutzers): die eigenen Programme
heißen wie ihre Gegenstücke in Windows 3.1 – PROGMAN (vorher PROGRAMM),
WINFILE (DATEIEN), NOTEPAD (NOTIZEN), CLOCK (UHR), CALC (RECHNER);
SYSINFO bleibt (kein Gegenstück), dazu kommt CONTROL (Systemsteuerung).
Dateinamen sind funktional und nicht geschützt (Wine und ReactOS machen es
ebenso); Titel bleiben deutsch und nennen kein Microsoft-Produkt. So finden
WinExec-Aufrufe aus Windows-Programmen (`NOTEPAD.EXE datei`, `CONTROL.EXE`)
unsere Programme, wenn kein Windows da ist; mit Windows sucht WinExec wie
Windows zuerst im Windows-Verzeichnis. Ohne `shell=` startet GUI fest
`X:\DOS\PROGMAN.EXE`; `shell=PROGRAMM.EXE` gilt als die eigene Shell. Die
INI-Dateien heißen seit 24.12.2026 ATPROG.INI und ATFILE.INI (vorher
PROGRAMM.INI, DATEIEN.INI; GUI.EXE benennt sie beim Start um – PROGMAN.INI
und WINFILE.INI gehören Windows, falls WINDIR dorthin zeigt); PROGMAN setzt
alte Programm- und Symbolnamen beim Laden um (`renamed`). Symbole im
Windows-Verzeichnis `\DOS` (bis 14.12.2026 `\DOS\GUI`) heißen wie die Programme. In QEMU geprüft: Start, Uhr aus der
Shell, alte PROGRAMM.INI mit `NOTIZEN.EXE C:\CONFIG.SYS`. Die Oberfläche endet,
wenn keine Task und kein Kunde mehr da ist.

## Stand (01.12.2026)

Gebaut und in QEMU geprüft mit `\DEMO\GTEST.EXE` (Fenster, Menü, Knopf,
Eingabefeld, Zeichnen, Zeitgeber, Dialog aus einer Vorlage im Speicher mit
Dialogprozedur im Programm, MessageBox): allein, zwei GTEST gleichzeitig
neben HELLOW.EXE (Win16), aus CMD losgelöst gestartet, `TASKMAN /K GTEST`
mitten im Lauf (Fenster weg, GUI läuft weiter), Beenden über das Menü (GUI
endet, wenn nichts mehr läuft). 200 Aufrufe mit Ergebnis 10–30 ms.

Dabei geändert im Kern: Klassen gleichen Namens sind je Programm erlaubt
(wie lokale Klassen von Windows, user.c `find_class` sucht zuerst die der
eigenen Instanz); Dialoge markieren das erste Eingabefeld wie Windows; die
Hauptschleife wartet auf die Schlange statt DosSleep(10).

Lehre: in der Bibliothek nahe Zeiger erst auf NULL prüfen, dann in ferne
umwandeln – ein naher NULL-Zeiger wird im Small-Modell zu DS:0000.

## Shell „Programme“ (PROGMAN.EXE)

Eigener Entwurf, keine Nachbildung des Programm-Managers: Rahmen mit MDI,
je Gruppe ein Fenster mit Symbolraster (100 × 70 Punkte je Zelle), Auswahl
mit Maus und Pfeiltasten, Starten über WinExec des Servers (NE als Win16-
Task, FX der Oberfläche losgelöst, andere FX-/DOS-Programme in eigener
Sitzung, `.CMD` über `CMD.EXE /C`). Ablage `ATPROG.INI` im Verzeichnis
der Oberfläche (Windows-Verzeichnis, Vorgabe `X:\DOS`, bei alten
Installationen `X:\DOS\GUI` – `docs/SYSTEM-DATEN.md` „Systemverzeichnisse“):
`[Gruppen] n=Name|x|y|cx|cy|zustand`, `[Gruppe n] k=Titel|Befehl|Symbol|Nr`.
Symbol: angegebene Datei mit Nummer (.ICO oder Programm, ohne Pfad im
Verzeichnis der Oberfläche; im Dialog „Eigenschaften“ als `DATEI,Nummer`),
sonst aus dem Programm (Win16 und seit 17.12.2026 FX mit Ressourcenteil,
`docs/FUNKTIONEN.md` „Programmformat“), sonst Symbol 2 aus PROGMAN.EXE.
Alte Einträge mit .ICO-Namen (bis 17.12.2026 lagen die Symbole als
Dateien in `\DOS`), deren Datei fehlt, nehmen das Symbol aus dem Programm
(`old_ico` in task_progman.c: FENSTER/DOS/STANDARD → PROGMAN.EXE,
CP* → CONTROL.EXE, sonst NAME.EXE). Seit 23.12.2026 auch
Einträge mit Pfad (`C:\DOS\…ICO`, `C:\DOS\GUI\…ICO`) und die Namen der
ersten Fassungen (UHR, RECHNER, NOTIZEN, DATEIEN, PROGRAMM); liegt das
Windows-Verzeichnis noch in `\DOS\GUI`, sucht PROGMAN die Programme wie
beim Laden (PATH). Anlass: SETUP löscht die alten Dateien beim
Aktualisieren (`docs/FUNKTIONEN.md` „Programmformat“). In QEMU geprüft: neue Vorgaben, alte
INI ohne .ICO-Dateien, fremdes Programm (Standard), `PROGMAN.EXE,3`. Ohne INI zwei Gruppen
(Hauptgruppe, Zubehör). Gruppen lassen sich nur verkleinern, Schließen des
Rahmens beendet die Oberfläche (ExitWindows; die Kunden bekommen GQ_QUIT).

Minimiert (17.12.2026, vom Nutzer gemeldet: vorher leere Fensterkästchen
und „Hauptgrup“): Gruppen zeigen `GRUPPE.ICO` (Fenster mit sechs kleinen
Programmsymbolen, `tools/mkicons.py`; seit 17.12.2026 Symbol 1 in
PROGMAN.EXE), der Rahmen `PROGMAN.ICO` (Symbol 0) – als
Klassensymbol bei `GuiRegisterClass`. Die Beschriftung minimierter
Fenster (alle, auch Win16) zeichnet user.c wie Windows 3.1 in der
kleinen Schrift „MS Sans Serif“ 8 (normal, über den Ersatz AT Sans),
gekürzt auf die Symbolbreite; ohne TrueType die eingebaute
proportionale. Geprüft in QEMU („Hauptgruppe“ ganz, RUNALL unverändert).
Seit 25.12.2026 (6.7) wie Windows 3.1 bis zu zwei Zeilen: Umbruch am
Leerzeichen oder hinter einem Bindestrich, sonst mitten im Wort (vorher
„Microsoft Offi“ statt „Microsoft Office“; der gespeicherte Name war
richtig). `icon_paint` in user2.c, Symbolfenster 72×64 statt 72×52
(`ICW`/`ICH` in gui.h). Geprüft in QEMU, RUNALL zeilengleich.

Dabei im Kern behoben: ExtractIcon las bei .ICO-Dateien das Verzeichnis
ohne zurückzuspulen – Symbole aus .ICO-Dateien kamen als 1 Punkt breite
Striche (bisher lud niemand .ICO).

Geprüft in QEMU: Start über `GUI`, Neu (Programm), Speichern, Eingabe auf
fehlendem Programm (Meldung), CMD in eigener Sitzung, Strg+F6, Beenden.

Menüs und Speichern wie der Programm-Manager (Wunsch des Nutzers,
04.12.2026; Menütexte aus den Ressourcen des PROGMAN.EXE von Windows 3.1
aus der VM des Nutzers gelesen, Code eigen):

- Datei: Neu, Öffnen (Eingabetaste), **Verschieben (F7) / Kopieren (F8)**
  eines Programms in eine andere Gruppe (Dialog „Programm verschieben“ mit
  „Aus Gruppe“ und Klappliste „In Gruppe“), Löschen (Entf), Eigenschaften
  (Alt+Eingabetaste), Ausführen, „Oberfläche beenden…“.
- **Optionen**: Automatisch anordnen (unser Raster ordnet immer an – die
  Einstellung wird nur gespeichert), Symbol nach Programmstart (Rahmen wird
  nach dem Start eines Programms zum Symbol), Einstellungen beim Beenden
  speichern.
- Fenster: Überlappend (Umschalt+F5), Nebeneinander (Umschalt+F4), Symbole
  anordnen, Gruppenliste. Hilfe: Inhalt/Suchen/Hilfe benutzen/Lernprogramm
  grau (keine Hilfedateien), Info.
- **Speichern wie das Original**: Gruppen und Einträge sofort; Lage und
  Größe der Gruppenfenster, Rahmen (`[Settings] Window=links oben rechts
  unten Zustand`, 3 = maximiert) und Stapelfolge der Gruppen (`Order=`, von
  unten nach oben – beim Start in dieser Folge geöffnet) nur beim Beenden mit
  „Einstellungen beim Beenden speichern“, oder **Umschalt + Datei/Beenden**:
  speichert, ohne zu beenden. Optionen in `SaveSettings`, `AutoArrange`,
  `MinOnRun`. Endet die Oberfläche von außen (Strg+Alt+Entf → Neu
  starten/Herunterfahren, `TASKMGR /Q` bei SHUTDOWN, Setup-Programme mit
  `ExitWindows`), sichert PROGMAN wie das Original bei `WM_ENDSESSION`
  (18.12.2026, vom Nutzer gemeldet: Größe der Gruppe „Microsoft Office“
  ging nach Neustart verloren; QEMU: Nebeneinander, Strg+Alt+Entf →
  Herunterfahren, `[Gruppen]` und `[Settings]` danach in ATPROG.INI).
  Umschalt + Datei/Beenden wirkte bis dahin nur mit der Maus zufällig:
  die Menüschleife bekommt Tasten und Maus als `MT_KEY`/`MT_MOUSE`,
  `GetKeyState` sah den alten Stand. Jetzt setzt `kmsg_sync()` (gui/user.c)
  ihn beim Wählen eines Menüeintrags auf den jetzigen, wie Windows
  (QEMU: Datei, Umschalt+B gehalten – kein Dialog, Lage gesichert).
  Die normale Lage jeder Gruppe merkt PROGMAN laufend (`WM_SIZE`/
  `WM_MOVE`, wie `rcNormal` bei Windows 3.1); `zustand` 0 normal, 1 Symbol,
  2 vergrößert. Vorher las es die Lage erst beim Sichern, und eine Gruppe,
  die dabei Symbol war, behielt die alte Größe (22.12.2026, vom Nutzer
  gemeldet; QEMU: Nebeneinander, Zubehör zum Symbol, Herunterfahren –
  `316|0|316|432|1` statt der Anfangsgröße).
- Titel, die als ein Wort nicht in die Zelle passen („Systemsteuerung“),
  werden wie beim Original zweizeilig geteilt; die Markierung deckt beide
  Zeilen.
  Seit 25.12.2026 ist die Zelle 76 statt 70 Punkte hoch: ein dritter
  Titelrest („MS Access Arbeitsgruppen-Administrator“) war unten
  abgeschnitten.
- **Vergrößerte Gruppe verkleinern** (25.12.2026, vom Nutzer gemeldet):
  der Knopf mit dem Doppelpfeil rechts in der Menüleiste blieb gedrückt
  stehen und tat nichts. `menu_track` (gui/menu.c) kannte mit der Maus nur
  Einträge mit Klappmenü; ein Befehl der Leiste selbst ging nur per Taste.
  Jetzt führt ihn das Loslassen darüber aus, Wegziehen bricht ab – für
  jedes Win16-Programm mit MDI-Fenstern. Fehler seit b6b34b25
  (15.12.2026), also auch in 6.6 bis 6.6.2 und 5.6 bis 5.6.2.

Im Kern dazu: Rahmen mit WS_THICKFRAME wie Windows 3.1 – außen schwarz,
zwei Punkte grau, innen eine zweite schwarze Linie um Titel und
Arbeitsbereich (vorher fehlte sie, der graue Ziehrand lief ins Systemfeld
und Menü über; man sah nicht, wo man zum Verkleinern greifen muss), dazu
die Eckmarken; Systemfeld flach mit schwarz umrandetem Balken wie im
Original (Pixelvergleich mit einem Bildschirmfoto aus Windows 3.1).
`GuiIsZoomed` neu in der Bibliothek.

Geprüft in QEMU und 86Box (386DX/40, 16 MB, ET4000/W32i; Test
/tmp/claude-0/86b/pm.sh): Menüs, Häkchen, F7-Dialog mit Gruppenliste, Größe
per Tastatur, Beenden → `[Settings]` in ATPROG.INI, zweiter Start mit der
gespeicherten Lage; Rahmen pixelgleich im Aufbau mit Windows 3.1. Dabei:
Zellen 70 statt 66 Punkte hoch (die zweite Titelzeile ragte hinaus und fiel
bei 256 Farben ganz weg); Verschieben/Größe per Tastatur zeichnet erst alles
Ausstehende und nimmt danach nur Maus und Tasten (wie Windows) – ein spätes
WM_PAINT eines FX-Programms konnte sonst den Umriss übermalen.

### Wie der Programm-Manager von Windows 3.1 (21.12.2026)

Auftrag des Nutzers (21.12.2026, „Ja“ zu den vier vorgemerkten Schritten
aus dem osFree-Abgleich, `berichte/osfree-abgleich.md`). Aufbau der
Gruppendateien und Verhalten nachgelesen in `grpfile.c` des
Programm-Managers von Wine/osFree Janus (LGPL-2.1-or-later, U. Schmid,
P. Schlaile; github.com/osfree-project/WIN16 `applications/progman`) –
eigener Code, nichts übernommen.

- **Gruppendateien von Windows 3.x übernehmen**: Datei → „Windows-Gruppen
  übernehmen…“ wählt eine `PROGMAN.INI` (alle Gruppen aus `[Groups]`,
  relative Pfade neben der INI) oder eine einzelne `.GRP`. Gelesen werden
  Kopf „PMCC“, Gruppenname, `nCmdShow` (minimiert), je Eintrag Titel,
  Befehlszeile, Symboldatei und -nummer und die Kennungen 8101h
  (Arbeitsverzeichnis), 8102h (Tastenkombination), 8103h (Als Symbol);
  die eingebetteten Symbolbilder nicht (das Symbol kommt wie sonst aus
  Datei und Nummer). Gibt es die Gruppe schon (gleicher Name), kommen nur
  Einträge mit neuer Befehlszeile dazu (Vergleich ohne Pfad). Programme
  ohne Pfad, die im Verzeichnis der Quelle liegen (`C:\WINDOWS\WRITE.EXE`),
  bekommen den Pfad davor. Höchstens 20 Gruppen zu je 50 Einträgen
  (`NGRP`/`NITEM`), zusammen 192 Programme, Namen bis 40 Zeichen (seit
  27.12.2026; vorher 8 zu je 24 – das Setup von Visual C++ 1.5 legt eine
  Gruppe mit 30 Einträgen an). Beim **ersten Start** (keine
  ATPROG.INI) übernimmt PROGMAN von selbst die Gruppen aus einer
  `PROGMAN.INI` im Windows-Verzeichnis (`\DOS`).
- **Standardgruppen wiederherstellen** (Datei-Menü, 24.12.2026, Wunsch
  des Nutzers, 6.7): ergänzt fehlende Gruppen der Grundausstattung
  (Hauptgruppe, Zubehör, Verwaltung, Autostart, Spiele) und darin fehlende Programme
  (Vergleich der Befehlszeile ohne Pfad); eigene Gruppen, Einträge und
  Fensterlagen bleiben. Derselbe Code (`defaults`) legt beim ersten Start
  alles an. Mit `EditLevel` ab 1 gesperrt. QEMU.
- **Gruppe „Verwaltung“** (25.12.2026, Wunsch des Nutzers nach dem Vorbild
  von Windows NT 3.51, 6.7; mit `LANG=EN` „Administrative Tools“):
  Festplatten-Manager, Geräte-Manager, Task-Manager (seitdem mit eigenem
  Symbol) und Systeminfo; anfangs als Symbol. Festplatten-Manager und
  Systeminfo liegen dafür bei neuen Installationen nicht mehr in der
  Hauptgruppe. Vorhandene Gruppen räumt PROGMAN nicht um: dort kommt die
  Gruppe über „Standardgruppen wiederherstellen“ dazu, die alten Einträge
  bleiben. Seit 31.12.2026 (gewünscht) liegt dort auch der
  Registrierungs-Editor (`REGEDIT.EXE`, eigenes Symbol aus
  `tools/mkicons.py`); in vorhandenen Installationen kommt er ebenso über
  „Standardgruppen wiederherstellen“ dazu.
  Dieselbe Liste steht in `gui/ddeprog.c` (`dflt`), falls ein
  Setup per DDE vor dem ersten Start der Shell Gruppen anlegt; dort
  fehlten bis dahin Kartei, Paintbrush, Autostart und Spiele. QEMU
  (deutsch, englisch, alte ATPROG.INI, DDE `CreateGroup` ohne INI).
- **Gruppe als Symbol und Tastatur** (31.12.2026): ein verkleinertes
  MDI-Kind nimmt keinen Fokus an (`foc_off`), er blieb beim vorigen – nach
  Fenster/„Verwaltung“ startete die Eingabetaste ein Programm der vorher
  aktiven Gruppe. Jetzt bekommt ihn der MDI-Client (`mdi_foc` in
  `gui/mdi.c`): Eingabe öffnet das Symbol, die übrigen Tasten gehen bei
  eigenen Programmen an das aktive Kind; wird es geöffnet, erhält es den
  Fokus zurück. Öffnen, Eigenschaften und Löschen gelten im
  Programm-Manager dann der Gruppe, nicht einem unsichtbaren Programm
  (`sel_of`). QEMU, dazu R_MSG, R_US2, R_DLG, R_CTL.
- **Info-Fenster** (Hilfe/Info, 24.12.2026, Wunsch des Nutzers, 6.7;
  `gui/about.c`): `ShellAbout` (SHELL.22) und für eigene Programme
  `GuiAbout`. Aufbau wie Windows 3.1 („Titel#Zeile“, Text und Symbol des
  Programms, sonst das Zeichen von AT-DOS aus `tools/mkicons.py`), dazu
  wie NT 3.1 der gesamte Arbeitsspeicher. „Davon frei“ zählt mit, was der
  Platten-Cache abgibt (`free_kb`), aber nicht die Auslagerungsdatei –
  die hat eine eigene Zeile (Windows 3.1 rechnete sie dazu).
  „Systemressourcen“ ist der freie Anteil der knappsten Tabelle der
  Oberfläche: Fenster (256), Klassen (512), Menüs (256), Symbole (256),
  GDI-Objekte (1007), Bitmaps (512), Regionen (96), Gerätekontexte (64);
  gezählt vor dem Öffnen des Fensters. Wächst eine Tabelle, die Grenze
  dort nachziehen (`CLS_MAX`, `*_freep`). `GetFreeSystemResources` gibt
  Programmen weiter fest 80. QEMU (16 und 4 MB, deutsch/englisch, PROGMAN
  und Minesweeper).
  Seit 26.12.2026 (6.8, Wunsch des Nutzers, P3B-F) steht dort der echte
  Prozessorname statt „486 oder neuer“: „Protected Mode, Pentium II“. Er
  kommt aus CPUID über `include/cpuname.h`, gemeinsam mit SYSINFO und MSD
  (dort mit Familie und Modell); neue Prozessoren nur dort eintragen.
  Markennamen erscheinen ohne „(R)“, „(TM)“ und Takt, ab 30 Zeichen ohne
  „Protected Mode“ davor. Ein 486 ohne CPUID heißt weiter „486 oder
  neuer“. QEMU (Pentium II, Pentium III, 486, Core i7), 86Box
  P3B-F (Pentium II) und 486SP3C (486DX ohne CPUID).
  Seit 30.12.2026 (6.9, Wunsch des Nutzers) steht hinter der Version die
  Build-Nummer wie bei `VER`: „AT-DOS Version 6.9 (Build n)“, aus
  `build/version.h`, also die von `GUI.EXE`. QEMU.
- **`[Restrictions]`** wie Windows 3.1, aus ATPROG.INI, sonst aus
  PROGMAN.INI im Windows-Verzeichnis: `NoRun=1` (Ausführen grau),
  `NoClose=1` (Beenden grau, Alt+F4 wirkungslos; Umschalt+Beenden
  speichert weiter), `NoSaveSettings=1` (Einstellungen werden nie
  gesichert), `NoFileMenu=1` (kein Menü Datei), `EditLevel=1` keine
  Gruppen anlegen, löschen, umbenennen und keine Windows-Gruppen
  übernehmen, `2` auch keine Programme anlegen, löschen, verschieben,
  kopieren, `3` Befehlszeile fest, `4` keine Eigenschaft änderbar.
  Gesperrtes meldet „Diese Funktion ist vom Systemverwalter gesperrt.“
- **Programmeigenschaften** wie Windows 3.1: Beschreibung, Befehlszeile,
  Arbeitsverzeichnis, Tastenkombination (als Text „Strg+Alt+N“,
  „Strg+Umschalt+F5“, „Keine“; nur mit Strg oder Alt), „Als Symbol“,
  Durchsuchen… (Öffnen-Dialog) und Anderes Symbol… (Dateiname,
  Durchsuchen, Vorschau mit < > durch die Symbole der Datei). Ablage
  hinten an der Zeile: `k=Titel|Befehl|Symbol|Nr|Arbeitsverz.|Taste|
  Als Symbol` (alte Zeilen gelten weiter). Gestartet wird über
  `GuiExecDir` (neu, `GnExecDir` in gui/krnl.c: wechselt wie Windows
  vorher ins Arbeitsverzeichnis, dann WinExec; „Als Symbol“ =
  SW_SHOWMINIMIZED). Ohne eingetragenes Arbeitsverzeichnis beginnen
  Eingabeaufforderungen (`CMD`, `COMMAND.COM`, `COMMAND4.COM`) im Stamm
  des Startlaufwerks (`is_shell` in task_progman.c, 28.12.2026, vom
  Nutzer gemeldet: nach dem Start von Office standen beide in
  `C:\WIN16APP\MSOFFICE`, dem Verzeichnis des zuletzt gestarteten
  Programms); QEMU, vorher/nachher.
- **Ausführen** wie Windows 3.1 (Wunsch des Nutzers, 24.12.2026):
  Befehlszeile, „Als Symbol“, Durchsuchen… (Öffnen-Dialog, das Ergebnis
  steht danach in der Befehlszeile); OK ist grau, solange die Zeile leer
  ist. „Hilfe“ fehlt, weil es keine Hilfedatei zum Programm-Manager gibt.
  QEMU, deutsch und englisch.
- **Einträge auf Dokumente** (24.12.2026, vom Nutzer gemeldet: „MS
  Excel-Beispiele“ aus dem Office-Setup zeigt auf `Beispiel.XLS`):
  `GnExecDir` startet über `shell_doc` (gui/user2.c) das zugeordnete
  Programm mit der Datei (Zuordnungen wie ShellExecute,
  `docs/GUI-WIN16.md`), auch bei Namen mit Leerzeichen; ohne Zuordnung
  Ergebnis 31 und eine eigene Meldung. Das Symbol liefert `GuiCmdIcon`
  (`GnCmdIcon` in gui/icon.c): vom Programm, auch bei „WINHELP datei“
  ohne `.EXE`, bei Dokumenten vom zugeordneten Programm. WINHELP.EXE hat
  dafür ein eigenes Symbol. WinExec selbst startet wie bei Windows weiter
  nur Programme. Geprüft in QEMU mit Excel 5 (Beispiel.XLS, eine zweite
  Mappe daneben), Hilfedatei, Text mit Leerzeichen im Namen, Zuordnung
  nur aus der Registrierung, Datei ohne Zuordnung.
  Läuft das Programm schon und nennt die Registrierung `shell\open\ddeexec`
  (Excel 5), bekommt es die Datei wie unter Windows 3.1 per DDE
  (`dde_doc` in gui/user2.c, `dde_exec` in gui/ddeprog.c, auch für
  ShellExecute) und kommt nach vorn; bei derselben Mappe fragt Excel
  „Auf bereits geöffnete gespeicherte … zurückgreifen?“. Ein zweites
  Excel mit derselben Mappe bietet „Dateireservierung –
  Schreibgeschützt“ an (`docs/GUI-WIN16.md` „Freigabe“). Beides an
  Windows 3.11 mit SHARE und Excel 5 gemessen und in QEMU nachgeprüft.
- **Tastenkombinationen** gelten überall in der Oberfläche: PROGMAN meldet
  sie mit `GuiSetHotKey` an (`GnSetHotKey` in gui/user.c, 32 Plätze fern;
  `key_event` schickt bei Treffer `WM_HOTKEY` 0312h). Läuft das Programm
  schon (Modulname = Dateiname), holt PROGMAN es nach vorn, sonst startet
  es. Wie bei Windows: auf der deutschen Tastatur ist Strg+Alt zugleich
  AltGr – Strg+Alt+Q nähme das @.
- **Autostart-Gruppe**: beim Start der Shell startet PROGMAN alle
  Einträge der Gruppe aus `[Settings] Startup=` (Vorgabe „Autostart“);
  mit gedrückter Umschalttaste nicht. Neue Installationen bekommen die
  leere Gruppe minimiert. Vorher zeichnet PROGMAN sein Fenster samt
  Gruppen fertig (30.12.2026): `GuiUpdateWindow` meint wie `UpdateWindow` nur
  das Fenster selbst, der Grund des MDI-Fensters kam erst aus `GuiRun` –
  bis der Autostart geladen war, stand der Rahmen leer da (86Box P3B-F mit
  Matrox, Kartei im Autostart: vorher rund 0,2 s auf 6.8.2, 0,1 s auf 6.9,
  jetzt nicht mehr zu sehen).
- Der DDE-Befehl `AddItem` übernimmt jetzt auch das Arbeitsverzeichnis
  (7. Argument, gui/ddeprog.c).

Geprüft in QEMU (`-m 16`, Testgruppen aus einem eigenen Erzeuger im
PMCC-Format: Hauptgruppe zusammengeführt ohne Doppel, „Windows-Zubehör“
mit Arbeitsverzeichnis/Taste/Als Symbol, „Spiele“ minimiert): erster Start
übernimmt die Gruppen, Strg+Alt+R startet den Rechner, zweimal holt ihn
nur nach vorn, Eigenschaften mit allen Feldern, Anderes Symbol mit
Blättern, Herunterfahren sichert alles; Autostart mit der Uhr;
`NoRun`/`NoClose`/`EditLevel=2` graue Menüs und Meldung beim Löschen.
Mit echten Windows-3.1-Gruppendateien noch nicht geprüft.

## Dateien (WINFILE.EXE)

Vorbild (Auftrag des Nutzers, 02.12.2026: „Nimm die html-Seite und den
mit-Code von ms als Vorbild“): der Datei-Manager von Microsoft, dessen
Quelltext unter MIT-Lizenz steht (github.com/microsoft/winfile; nur im
Scratchpad gelesen, Menütexte nach `lang/res_de-DE.rc`), und die
erweiterte Fassung von H. Schinagl (schinagl.priv.at/nt/winfile:
Kontextmenü, natürliche Sortierung, Gehe zu, Strg+K, Zwischenablage für
Dateien). Der Code ist eigen (16-Bit-Oberfläche, FX-Prozess).

Lange Pfade (30.12.2026): `FAPI_ARGLEN` bleibt bei 128 (127 Zeichen und die 0).
Ist der Pfad hinter dem Programm länger, wechselt `we_args` (gui/krnl.c, in
WinExec, gilt also auch für Ziehen und ShellExecute) in das Verzeichnis der
Datei und übergibt nur den Namen. Ein Name über 126 Zeichen wird weiter
abgeschnitten. Programme halten Dateinamen in `FAPI_PATHLEN` und nehmen ohne
Anführungszeichen den ganzen Rest der Befehlszeile als Namen. In CMD meldet
eine solche Zeile „Befehlszeile zu lang“ (vorher `CD` in den Ordner).

Aufbau: Rahmen mit Laufwerksleiste (gezeichnet; Klick wechselt, Doppelklick
öffnet ein neues Fenster, Strg+Buchstabe bzw. Strg+Alt+Buchstabe) und
Statuszeile („C: n KB von m KB frei“ | „Insgesamt n Datei(en)“ bzw.
„… ausgewählt“), darin bis zu 8 Verzeichnisfenster (MDI, Klasse
`DFenster`): links der Baum (`DBaum`: Linien, Ordnerbilder, Aufklappen
bei Bedarf, „Verzweigungen kennzeichnen“ mit +/-; in der Stammzeile das
Dateisystem wie bei NT, siehe unten), rechts eine eigene
Liste (`DListe`: Symbole für Ordner, `..`, Programme, Dokumente, andere
Dateien; Ansicht Name in Spalten oder Angaben Größe/Datum/Zeit/Attribute;
Mehrfachauswahl mit Umschalt/Strg, Strg+/ alles, Strg+\ nichts,
Buchstabe springt), dazwischen die Teilung (Maus oder „Teilen“, wächst im
Verhältnis mit). Je Fenster ein DosAllocSeg-Segment (Baum 600 Knoten,
Liste 700 Einträge, ~38 KB); `W` zeigt auf das Fenster, für das gerade
gearbeitet wird, jede Fensterprozedur setzt es und stellt es zurück.
Suchergebnisse sind eigene Fenster (volle Pfade, `kind` 1).

Dateisystem (6.9, 30.12.2026, Wunsch des Nutzers: „so wie bei NT“): die
Stammzeile des Baums heißt `C:\ - FAT32` (vorher `C:`), Form und Stelle wie
`BuildTreeName` in Microsofts `treectl.c`. Der Name kommt aus `DosQFSInfo`,
also derselbe wie in DF und MSD: FAT (auch FAT12 und Laufwerke in
Loop-/DriveSpace-Dateien), FAT32, HPFS, ISO9660, EXFAT, SMB; bei `EXT` liest
`fs_name` den Superblock und zeigt EXT2, EXT3 oder EXT4. „unbekannt“ steht
da, wenn kein Dateisystem das Laufwerk erkennt (nicht formatiert oder
`IFS=`-Zeile fehlt), ohne Datenträger nur `A:\`. Gefragt wird beim Aufbau des
Baums (Laufwerk wechseln, F5), nicht beim Zeichnen.

**„Datenträger formatieren“ (30.12.2026, Wunsch des Nutzers)**: aufgebaut wie
unter NT (Datenträger in, Speicherkapazität, Bezeichnung, QuickFormat, OK/
Abbrechen/Hilfe) statt der Frage nach dem Buchstaben. Die Kapazitäten kommen
aus der Laufwerksart im CMOS (`DosSysInfo` `fdtype`): 3,5 Zoll 720 KB, 1,44
und 2,88 MB, 5,25 Zoll 360 KB und 1,2 MB, das größte vorn; 160/180/320 KB
kann FORMAT nicht. Mehr als NT: Festplatten und Wechselplatten mit Wahl des
Dateisystems und „Systemdateien übertragen“ (nur Platten: `\DOS\SYSTEM` einer
vollen Installation passt auf keine Diskette). Startlaufwerk, Netz und CD
fehlen in der Liste; FAT fehlt bei MBR-Partitionen vom Typ 07h/83h, die der
Kernel beim nächsten Start nicht als FAT einhängt. Es läuft
`FORMAT /BACKUP` ohne Fenster über eine Pipe wie im Festplatten-Manager,
mit Balken und „Abbrechen“ (`PROC_KILL` will den Platz, `EXEC_PID` liefert
Platz + 1). Vorher wird gefragt, Vorgabe Nein; bei Platten immer, bei
Disketten nach „Optionen/Bestätigen“. QEMU: 1,44, 1,2 und 2,88 MB
(`fsck.fat -n` sauber), FAT32 mit Systemdateien, HPFS, QuickFormat, falsche
Kapazität, Schreibschutz, Abbrechen, `LANG=EN`; reine Programmlogik, daher
nicht in 86Box.

Strg+Alt+Buchstabe wechselte das Laufwerk und öffnete zugleich das Menü mit
diesem Buchstaben (Strg+Alt+D: „Datei“, Strg+Alt+F: „Fenster“); behoben
30.12.2026, `WM_SYSCHAR` mit Strg verfällt jetzt in der Hauptschleife.

Ziehen und Ablegen wie WINFILE (`treectl.c`): Strg kopiert, Alt oder
Umschalt verschiebt, sonst gleiches Laufwerk verschieben, anderes kopieren;
Ziele: Ordner im Baum oder in der Liste eines Fensters, die Liste selbst
(sein Ordner), ein Laufwerk der Leiste (dessen aktueller Ordner), ein
Programm (wird mit der Datei gestartet). Das Ziel wird beim Ziehen
umrahmt, „Mausaktion bestätigen“ fragt vorher. Nach jeder Änderung zieht
`dirty(ordner)` alle Fenster nach. Kopieren/Verschieben/Löschen über
`copy_file`/`walk_tree` aus util.c, „Datei ersetzen?“ je nach Bestätigen.
Zuordnungen in WIN.INI `[Extensions]` wie Windows, eingebaut NOTIZEN für
Textendungen. Einstellungen und offene Fenster (Lage, Teilung, Ansicht,
Ordner) in `ATFILE.INI` im Windows-Verzeichnis der GUI. Vorschaubilder von
Filmen unter dem Baum seit 6.10: `docs/MEDIEN.md` „Vorschaubilder“.

Dabei behoben: Strg+C beendete die ganze Oberfläche – der Kernel schickte
das Abbruchsignal an den ersten Task der Sitzung (oft GUI.EXE). Neu
`SIG_IGNORE` (FAPI_SETSIGHANDLER mit BX = 0): GUI.EXE und jedes FX-
Programm (GuiInit) ignorieren Strg+C; solange ein Task der Vordergrund-
Sitzung das tut, reicht kbd.c die Taste durch (`ctrlc_key`, k2misc.c) –
in der Oberfläche heißt Strg+C Kopieren. Seit 09.12.2026 hat GUI.EXE einen
Handler für das Herunterfahren, damit galt das nur noch mit einem eigenen
Programm daneben (`GUI PROG.EXE` allein: Strg+C tot); `ctrlc_key` erkennt
GUI.EXE jetzt selbst (26.12.2026, 6.8). Im Server: Mausnachrichten
liefern den Zustand von Umschalt/Strg/Alt von jetzt (GetKeyState beim
Ziehen), Strg+Buchstabe kommt als Buchstabe (VK) wie bei Windows.

Lehre: `GuiIsDialogMessage` für ein gewöhnliches Fenster verschluckte
Alt+Buchstabe (das Menü ging nie auf, die folgenden Tasten landeten in der
Liste, Eingabe öffnete die markierte Datei) – Tab und Eingabe behandelt
DATEIEN selbst.

Geprüft in QEMU: Anzeige, Laufwerkswechsel auf das leere CD-Laufwerk
(„nicht bereit“, Auswahl zurück), Ordner anlegen, Datei in den Ordner
kopieren, Umbenennen auf „Mein Protokoll.log“, Ordner mit Unterordner und
Dateien löschen; fsck sauber. Nach dem Umbau (Baum): Auf-/Zuklappen per
Tastatur und Menü, Ordner aus der Liste öffnen, Baumklick und Ziehen der
Teilung mit der Maus, Strg+D auf das leere CD-Laufwerk, Ordner anlegen
(erscheint im Baum) und im Baum löschen, 30 Unterordner mit Bildlauf;
zwei Fenster in verschiedenen Ordnern, Nebeneinander, Strg+F6, Strg+F4
bis kein Fenster mehr offen ist (Befehle danach ohne Wirkung), neues
Fenster.
Nach dem Ausbau nach WINFILE (02.12.2026): Dateiliste mit Symbolen,
Mehrfachauswahl mit Umschalt+Pfeil, Statuszeile „ausgewählt“, Ansicht
Name (Spalten) und Sortierung nach Größe, Eigenschaften (Alt+Eingabe),
Suchen über das ganze Laufwerk (Suchfenster, Ende der Liste), Ziehen
einer Datei mit der Maus aus einem Fenster auf einen Ordner im Baum des
anderen (Ziel umrahmt, Rückfrage, verschoben, beide Listen nachgezogen),
Strg+C und Strg+V in den anderen Ordner, Fenster aus `ATFILE.INI` beim
zweiten Start wieder da; Gegenprobe Strg+C in CMD (Stapelabbruch).
In 86Box 386DX/40 mit 4 MB (AHA-154x): „Dateien“ läuft, Strg+C in der
Oberfläche beendet nichts, Strg+C bricht BUSY in CMD ab.

## Notizen (NOTEPAD.EXE)

Eigener Entwurf auf dem EDIT-Feld des Kerns (Text in der lokalen Halde des
Vertreters, Grenze 60 KB). Laden: 4-KB-Stücke, LF -> CR LF, ^Z beendet,
OEM -> ANSI (Zeichensatz DOS, Vorgabe), per EM_REPLACESEL angehängt; zu
große Dateien nur bis 60 KB und dann schreibgeschützt. Speichern über
`GnGetText` (neu im Server: WM_GETTEXT in ein eigenes Segment, davon ein
Stück – WM_GETTEXT allein passte nicht durch das gemeinsame Segment) und
ANSI -> OEM. Öffnen/Speichern unter über `GuiFileDialog` (OPENFILENAME im
gemeinsamen Segment; Verzeichnis der Datei als Startverzeichnis). Suchen
ohne Groß/klein über alle Stücke mit Überlappung.

WinExec rechnet seit Notizen die Befehlszeile von ANSI nach OEM um, bevor
sie ans FAPI geht (Pfade mit Umlauten von „Dateien“).

Geprüft in QEMU: Datei mit CP437-Umlauten und LF-Zeile laden, tippen,
Suchen (Fund markiert), Speichern (Bytes wieder CP437, CR LF), Speichern
unter neben die Datei.

Seit 6.8 (26.12.2026): **Drucken** in Courier New 10 Punkt über
`GuiCreateDC`/`GuiStartDoc`, Umbruch nach Zeichen, Tabulator 8, Dateiname
oben, „Seite n“ unten, Seitenvorschub (0Ch) beginnt eine neue Seite.
**Uhrzeit/Datum** (F5) im Format aus WIN.INI `[intl]` (iDate, iTime, sDate,
sTime, s1159/s2359, sShortDate). QEMU mit PostScript an LPT1, Seiten mit
Ghostscript angesehen.

## Rechner, wissenschaftliche Ansicht (6.8, 26.12.2026)

Ansicht/Wissenschaftlich (gemerkt in WIN.INI `[Calc] View`). Kein
Koprozessor, keine Gleitkommazahlen: dieselben Dezimalzahlen mit 36 Stellen,
nur wandert das Komma (`sc`) für die Reihen von 12 auf 24 Stellen, damit die
12 gezeigten stimmen. sin/cos: Rest zum Viertelkreis noch in der gewählten
Einheit (sin 180° ist deshalb genau 0), dann Taylor-Reihe; ln über artanh,
arctan nach zweimal halbiertem Winkel, e^x als Zehnerpotenz mal Rest. Grenze
bleibt 24 Stellen vor dem Komma (24!, 10^23), darüber „Fehler“. Hex, Okt und
Bin: 32 Bit ohne Vorzeichen, negative Zahlen als Zweierkomplement. Der
Rechenteil lief auf dem Host gegen mpmath: 905 Werte, Abweichung höchstens
eine Einheit der 12. Nachkommastelle bzw. ab der 22. gültigen Stelle.

## Zubehör 6.8 (26.12.2026, Wunsch des Nutzers)

Die Programme, die gegenüber Windows 3.1 noch fehlten, als eigene Entwürfe.
Gemeinsame Hilfen (Datum, Zahlen, graue Dialoge, Drucken) in `apps/acc.c`
(`ACCAPPS` in build.sh), Schriftliste und Schriftdialog in `apps/guifont.c`
(`GuiFontList`, `GuiChooseFont`; auch in `atgui.lib`), Setup-Diskette 3.

- **Zeichentabelle** `CHARMAP.EXE` (`apps/task_charmap.c`): alle Zeichen
  einer Schrift, Lupe beim Drücken der Maustaste, Tastenkombination,
  Doppelklick bzw. „Auswählen“ sammelt, „Kopieren“ legt den Text in die
  Zwischenablage.
- **Ablage-Betrachter** `CLIPBRD.EXE` (`apps/task_clipbrd.c`, bis 6.8 ein
  Win16-Programm, siehe „Ablage-Betrachter als FAPI-Programm“): Text,
  Bilder, Metadateien, Paletten; Formatwahl, Löschen, `.CLP` öffnen und
  speichern (Format nach dem SDK von Windows 3.1; zu einem Bild legt
  er zusätzlich ein geräteunabhängiges ab).
- **Solitär** `SOL.EXE` (`apps/task_sol.c`): eine oder drei Karten,
  Wertung Standard/Vegas/keine, Zeit, Rückgängig (20 Züge), sechs
  Rückseiten, Doppelklick legt ab, rechte Taste bzw. A alles, was geht.
  Einstellungen in WIN.INI `[Solitaire]`. Die Karten zeichnet
  `tools/mkcards.py` beim Bauen (keine fremden Bilder). Der Tisch
  entsteht im eigenen Speicher (116 KB) und geht als Bild in Ausschnitten
  zur Oberfläche – ein Aufruf je Zug statt vieler, kein Flackern.

- **Terminal** `TERMINAL.EXE` (`apps/task_terminal.c`): COM1 bis COM9,
  VT100/ANSI (`apps/vt.h`, gemeinsam mit SSH), Zeichensatz CP437, Latin-1
  oder UTF-8, 250 Zeilen Rückblick, Modem wählen und auflegen, Text senden
  und empfangen, XMODEM (CRC und Prüfsumme) in beide Richtungen.
  Einstellungen als `.TRM` (INI-Format) bzw. in WIN.INI `[Terminal]`; die
  `.TRM` von Windows liest es nicht. Den Empfang puffert der Kernel
  (`docs/TREIBER.md` „Serielle Anschlüsse“). Gesendet wird aus einem eigenen
  Puffer, damit XON/XOFF und CTS die Oberfläche nicht anhalten.
  Setup-Diskette 2.
  **SSH und Telnet** (27.12.2026, Wunsch des Nutzers): „Datei/Verbindung“
  (kommt auch beim Start) fragt nach COM-Anschluss, SSH oder Telnet, Rechner,
  Port und Benutzer; benannte Verbindungen stehen mit allen Einstellungen in
  `TERMINAL.INI` (Abschnitt je Name, Liste unter `[Connections]`), nie das
  Kennwort. Die Technik ist nicht doppelt da: TERMINAL startet `SSH.EXE` bzw.
  `TELNET.EXE` losgelöst mit `-W \PIPE\TERMn Zeilen` und hängt an einer
  Named Pipe (`apps/wterm.h`). Hinein gehen fertige Tastenbytes, hinaus der
  Strom des Servers; Rückfragen (Hostschlüssel, Kennwort) erscheinen im
  Fenster, und während der Schlüsseltausch rechnet, bleibt es bedienbar.
  Eigene Texte der beiden (CP437) stehen zwischen `CSI ?437h` und
  `CSI ?437l` (`vt.h`). TERMINAL liest und schreibt mit `NPM_NOWAIT`, wartet
  also nie auf die Gegenseite – sonst blockierten sich beide bei vollen
  Puffern. Schließt eine Seite die Pipe, endet die andere. Zeilenzahl fest,
  solange verbunden ist; XMODEM und Modem nur mit COM-Anschluss. Grenzen:
  Rechner und Benutzer zusammen etwa 85 Zeichen (Befehlszeile), höchstens
  acht Named Pipes im System; jede braucht ein Kernelsegment (`NKSEG` in
  `kernel/kern.h`, seit 27.12.2026 64 statt 40, Belegung: PROCFS `KSEG`). „Text empfangen“ lässt Steuerfolgen und
  eigene Meldungen weg, der Zeichensatz bleibt der der Gegenstelle.
  Geprüft: QEMU (OpenSSH, Telnet, COM1), 86Box 386DX/40 mit 4 MB und
  NE2000: Fingerabdruck nach höchstens 6 s, Anmeldung danach unter 4 s,
  rund 240 Zeilen je Sekunde.
- **Kalender** `CALENDAR.EXE` (`apps/task_calendar.c`): Tages- und
  Monatsansicht, Termine alle 15, 30 oder 60 Minuten, Spezialzeiten, Notiz
  und Markierungen je Tag, Wecker mit Vorwarnzeit (nur solange das Programm
  läuft), Drucken. Dateiformat `.CAL` nach dem SDK von Windows 3.1, bis
  61 KB je Kalender. Setup-Diskette 7.
- **Makrorecorder** `RECORDER.EXE` (`apps/task_recorder.c`): zeichnet
  Tastatur und Maus auf (`GuiJournalRecord`, „Eingaben aufzeichnen und
  abspielen“) und spielt sie auf ein Tastenkürzel ab: im selben oder in
  jedem Programm, schnell oder im aufgezeichneten Tempo, einmal oder
  endlos, Makros im Makro (bis fünf Ebenen), Mausposition zum Fenster oder
  zum Bildschirm. Beim Abspielen wartet er bis zu 10 Sekunden auf das
  aufgezeichnete Fenster. Aufzeichnung beenden: Strg+Untbr oder Klick auf
  das Symbol; Wiedergabe abbrechen: Strg+Untbr. Eigenes Dateiformat `.REC`
  (Kennung `ATREC`); die `.REC` von Windows liest er nicht, deren Aufbau
  hat Microsoft nicht beschrieben. Start mit Datei und Makro:
  `RECORDER -h ^G DATEI.REC` (`^` Strg, `+` Umschalt, `%` Alt; in CMD
  `^^G`). Tasten an Textfenster und DOS-Boxen zeichnet er nicht auf.
  Einstellungen in `RECORDER.INI`, Setup-Diskette 7.
- **Objekt-Manager** `PACKAGER.EXE` (`gui/packager/`, Win16-Programm):
  verpackt eine Datei oder eine Befehlszeile als Symbol mit Beschriftung.
  „Paket kopieren“, dann im Zielprogramm „Einfügen“; oder dort „Objekt
  einfügen“, „Paket“ bzw. „Aus Datei“. Doppelklick öffnet die Datei mit
  ihrem Programm; was dort gespeichert wird, steht danach im Dokument.
  Programme und Befehle startet er nur nach einer Nachfrage, denn das
  Dokument kann von Fremden stammen. Er spricht OLE 2 und, für
  Programme mit den OLE-DLLs von Microsoft, OLE 1 (28.12.2026). Pakete in
  Dokumenten von Write und Kartei gehen nicht, die beiden kennen bei uns
  keine Objekte. Technik:
  `docs/GUI-WIN16.md` „Objekt-Manager“. Setup-Diskette 7.
- **Schreibprogramm** `WRITE.EXE` (`apps/task_write.c`): Text mit Schriften,
  fett, kursiv, unterstrichen, hoch- und tiefgestellt, Ausrichtung,
  Zeilenabstand, Einzüge, Tabulatoren (auch dezimal), Lineal, Kopf- und
  Fußzeile mit Seitenzahl, Suchen/Ersetzen, Seitenumbruch, Drucken. Bilder
  aus der Zwischenablage lassen sich verschieben und in der Größe ändern.
  Liest und schreibt `.WRI` (Windows 3.x) und reinen Text; die Bilder
  bleiben als Daten erhalten, OLE-Objekte werden angezeigt, aber nicht
  bearbeitet. Rückgängig holt die letzte Änderung zurück („Alle ersetzen“
  zählt als eine). Grenzen: 64.000 Zeichen, 40 Bilder. Setup-Diskette 7.
  Lehren zum Format: Bilder, die Metadateien sind, brauchen im Kopf
  `mm | 80h`, sonst liest das Write von Windows 3.11 einen alten Kopf mit
  30 statt 40 Byte; Byte 0 eines Zeichenformats bleibt 0, sonst zeigt es
  die falsche Schrift; das CR LF des letzten Absatzes steht nicht in der
  Datei, wohl aber in dessen Endposition.

Dazu wirken jetzt Umlaute als Buchstaben hinter `&` in Menüs und Dialogen
(Alt+Ü öffnet „Übertragung“; `UPL` in menu.c und dlg.c).

Geprüft in QEMU (16 und 256 Farben, deutsch und englisch), Terminal auch in
86Box (386DX/40, COM2 mit 16450): XMODEM mit 38.400 Baud in beide Richtungen
fehlerfrei. Ein Modem und eine echte Gegenstelle waren nicht dabei.
Schreibprogramm: LIESMICH-Dateien von Windows 3.11 geöffnet, gespeichert und
verglichen (Text, Zeichen- und Absatzformate, Seite gleich); eine eigene
Datei mit Bildern im Write von Windows 3.11 geöffnet, das dabei unter unserer
Oberfläche lief.

### Verlorene Zeichenplätze (26.12.2026)

Mit etwa zehn offenen Notizen schien die Oberfläche zu stehen: Fenster
kamen nach vorn, blieben aber leer, Tasten wirkten unsichtbar. `paint` in
edit.c hielt die Struktur von BeginPaint statisch; fragt es den Elternteil
nach den Farben (WM_CTLCOLOR) und ist der ein eigenes Programm, zeichnet
unterdessen ein anderer Task sein Textfeld – das erste gab danach den
falschen DC frei, bis alle 64 vergeben waren. Jetzt liegt sie auf dem
Stapel (Menüs ebenso, Knöpfe und Listen schon länger). Regel: Zeichencode
eingebauter Fenster hält über SendMessage hinweg nichts statisch.

`menu_abort` (menu.c) schließt außerdem ein offenes Menü, wenn ein anderes
Hauptfenster aktiv wird oder eine Aufzeichnung endet. Geprüft in QEMU:
zwölf Notizen, RUNALL ohne Abweichung.

## Druck-Taste (6.8, 26.12.2026)

`prt_key` in kbd.c erkennt E0 37h bzw. Alt+54h, `vio_prt_key` (vio.c) legt
einmal je Druck `KEY_PRTSC` (03FFh) bzw. `KEY_ALTPRTSC` (04FFh) in den
Tastenring der GUI, auch wenn gerade ein Konsolenfenster (CONHOST) die Tasten
hat – es holt sie sich mit dem WM_KEYUP von VK_SNAPSHOT zurück. `sys_key`
(gui/clipbd.c) kopiert den Bildschirm bzw. das aktive Fenster nach CF_BITMAP,
bei 256 Farben dazu CF_PALETTE; danach bekommt das Fenster mit dem Fokus wie
unter Windows nur WM_KEYUP. DOS-Boxen im Vollbild behalten die Taste
(INT 5). Geprüft in QEMU und 86Box (386DX/40 4 MB in 16 Farben, P3B-F in
256 Farben): Druck, Alt+Druck, Einfügen in Paintbrush.

Dabei behoben: `GetDIBits` schrieb Zeilen hinter 64 KB wieder an den Anfang
des Puffers; `_lwrite` hinter dem Dateiende schrieb ans alte Ende statt die
Datei wie DOS zu verlängern (Win16-Programme, die erst die Daten und dann den
Kopf schreiben).

## Mausrad und rechte Maustaste (6.8, 26.12.2026)

Wunsch des Nutzers. Beides sitzt in `gui/wheel.c`.

**Rad**: Der Kernel reiht das Rad als eigenes Ereignis ein, die GUI
sammelt die Rasten und stellt sie zu, sobald die Warteschlange leer ist.
Win32- und eigene Programme bekommen `WM_MOUSEWHEEL` (020Ah) an das Fenster
unter dem Zeiger; wer es nicht behandelt, landet über DefWindowProc beim
selben Weg wie ein Win16-Programm: Das Fenster unter dem Zeiger oder das
nächste darüber mit einer brauchbaren senkrechten Bildlaufleiste (auch
eine daneben liegende eigene) bekommt je Raste drei `SB_LINEUP`/
`SB_LINEDOWN` und ein `SB_ENDSCROLL`, als hätte man den Pfeil geklickt. So
rollen auch Programme, die 1992 kein Rad kannten. Ein Eingabefeld hält mit
dem Rad an, sobald die letzte Zeile zu sehen ist (Marke 1 im Low-Wort von
`lParam`); die Pfeile gehen wie bei Windows 3.1 bis zur letzten Zeile. Zahl der Zeilen: WIN.INI
`[windows] WheelScrollLines=` (0 = aus), auch über SystemParametersInfo
68h/69h. Über einem offenen Menü tut das Rad nichts.

**Rechte Taste**: `WM_RBUTTONUP` wird in DefWindowProc zu
`WM_CONTEXTMENU`, aber nur in eigenen und Win32-Programmen; ein
Win16-Programm sieht genau die Nachrichten von Windows 3.1 (Testreihe
R_MSG 0 ungeklärt). Rechtsklick auf Titelleiste oder Symbol öffnet das
Systemmenü. (Beim Symbol schloss es sich bis zum 28.12.2026 sofort
wieder. Klicks auf ein Symbol gelten seitdem immer dem Symbol, nie den
unsichtbaren Kindfenstern darunter: In Word 6 trafen sie die Symbolleiste,
und der Doppelklick stellte das Fenster nicht wieder her.) Eingabefelder haben ein Menü mit Rückgängig, Ausschneiden,
Kopieren, Einfügen, Löschen, Alles markieren. Eigene Programme rufen
`GuiContextMenu(h, pos, lp)` und zeigen damit ein Untermenü ihrer
Menüleiste (`docs/GUI-REFERENZ.md`), die Texte gibt es also nur einmal:
PROGMAN (Symbol, freie Fläche, zwischen den Gruppen), WRITE, NOTEPAD,
CFGEDIT, TERMINAL, REGEDIT, CALC, RECORDER, CALENDAR, PRINTMAN, WINHELP;
WINFILE, DISKMAN und TASKMGR hatten ihres schon. Dazu gibt es die mittlere
Taste und den Doppelklick rechts als Nachrichten.

**Textprogramme**: LESS, EDIT, FM, REGEDIT und CFDISK rollen mit dem Rad,
im Vollbild wie im Fenster (CONHOST reicht es mit `VW_MOUSE` weiter,
Rasten in den Bits 3–7 der Tasten); EDIT öffnet mit rechts sein
Bearbeiten-Menü.

Geprüft: QEMU (PS/2, USB, alle Menüs, eigene Win16- und Win32-Prüf-
programme, RUNALL 0 ungeklärt), 86Box 386DX/40 mit serieller Maus und
P3B-F mit PS/2- und USB-Maus (Rad in beide Richtungen, Menü).

## Dateien auf Programme ziehen (6.8, 27.12.2026)

Der Datei-Manager legt markierte Dateien nicht mehr nur in Ordner, auf
Laufwerke und Programmdateien, sondern auch auf fremde Fenster, wie bei
Windows 3.1. Ein Win16-Programm meldet sich mit `DragAcceptFiles` an und
bekommt `WM_DROPFILES`; der originale Editor von Windows 3.1 öffnet so die
abgelegte Datei (in QEMU geprüft). Eigene Programme rufen `GuiDropAccept`
und holen die Namen mit `GuiDropGet` (`docs/GUI-REFERENZ.md`): Notizen und
Schreibprogramm öffnen die erste Datei und fragen vorher nach dem Sichern.

Ein Fenster, das Dateien nimmt, geht vor, wenn es über dem Datei-Manager
liegt. Gelegt wird mit `GnDropFiles` (`gui/wheel.c`): Fenster unter dem
Zeiger oder das nächste Elternfenster mit `WS_EX_ACCEPTFILES`, die Namen in
ANSI hinter dem Kopf von Windows 3.1 (Größe, Punkt, „Rahmen“).

## Zwischenablage für eigene Programme (6.7, 23.12.2026)

`atgui.h` hat die Zwischenablage von Windows, bis auf einen Unterschied:
Win16-Programme geben Griffe globaler Blöcke her, ein FX-Prozess erreicht
die Blöcke der Oberfläche aber nicht. Daten werden deshalb **kopiert**.

```
if (GuiOpenClipboard(h)) {                /* ablegen */
    GuiEmptyClipboard();
    GuiSetClipboardData(CF_TEXT, text, n);
    GuiCloseClipboard();
}
if (GuiOpenClipboard(h)) {                /* lesen, 0 = kein Text da */
    n = GuiGetClipboardData(CF_TEXT, 0, buf, sizeof(buf));
    GuiCloseClipboard();
}
```

- Text ist in beiden Zeichensätzen da (`CF_TEXT` ANSI, `CF_OEMTEXT`),
  gleich ob er aus einem Win16-, einem FAPI-Programm (`DosClipPut`) oder
  der DOS-Box kommt. Beim Ablegen hängt der Server eine 0 an.
- `GuiGetClipboardData(fmt, off, buf, n)` liest ab `off` und liefert die
  Zahl der Byte. `GuiGetClipboardSize` nennt die Größe, bei Text samt 0,
  sonst wie `GlobalSize` ggf. aufgerundet. Liegt nur ein `CF_BITMAP` da
  (Druck-Taste, Win16-Programme), rechnet der Server es für `CF_DIB` um
  (6.8, 26.12.2026).
- Blöcke ab 64 KB legt `GuiSetClipboardPart` in Stücken ab (bis 4 MB,
  `off` steigend ab 0); in der Ablage stehen sie nach dem letzten Stück.
- Bitmaps und Paletten gehen als Griff (`GuiSetClipboardHandle`,
  `GuiGetClipboardHandle`), sie leben ohnehin in der Oberfläche.
  `GuiSetClipboardHandle(fmt, 0)` heißt „auf Abruf“: die Daten will erst
  `WM_RENDERFORMAT` haben, dort mit `GuiSetClipboardData` liefern.
- Eigene Formate (`GuiRegisterClipboardFormat`), Aufzählen, Besitzer und
  Betrachterkette wie unter Windows. Daten überleben das Ende des
  Programms, das sie abgelegt hat.

Die Aufrufe stehen in `apps/guiclip.c`, getrennt von `atgui.c` (0,5 KB,
die sonst jedes GUI-Programm mitschleppte); in build.sh wie bei
`cliptest` dazubinden. Innenleben für solche Teile: `apps/atguiint.h`.
Server: `GnClipPut`, `GnClipGet`, `GnClipSize` in `gui/clipbd.c`, Zeigen und
Dateiform in `gui/clipvw.c`.

### Ablage-Betrachter als FAPI-Programm (6.9, 30.12.2026)

Entscheidung des Nutzers: `CLIPBRD.EXE` ist kein Win16-Programm mehr. Wer
nur Text oder ein Bild ansieht, lädt damit `WIN16.DLL` nicht. Bilder,
Metadateien und Daten auf Abruf bleiben in der Oberfläche, sechs neue
Aufrufe (`gui/clipvw.c`, `docs/GUI-REFERENZ.md` „Zwischenablage“) genügen:

- **Zeigen**: `GuiDrawClipboard` zeichnet ein Format in das Fenster des
  Programms, `GuiGetClipboardExtent` nennt die Maße für die Bildlaufleisten.
  Auch `CF_OWNERDISPLAY` läuft darüber (der Besitzer bekommt
  `WM_PAINTCLIPBOARD` bzw. `WM_SIZECLIPBOARD`).
- **Sichern**: `GuiGetClipboardFlat`/`GuiSetClipboardFlat` geben und nehmen
  jedes Format als Bytes in der Form der `.CLP`-Datei. Die Datei selbst
  liest und schreibt das Programm.
- **Name** eines eigenen Formats: `GuiGetClipboardFormatName`.

Kein Aufruf nennt einen Griff oder Zeiger der Oberfläche, und die Bytes
haben feste Feldbreiten: Die FAPI32 der 7.x kann die Aufrufe unverändert
übernehmen, dort zeichnet dann der Anzeigedienst.

Metadateien spielt weiter `WIN16.DLL` ab. Liegt eine in der Ablage, ohne
dass ein Win16-Programm lief (aus einer `.CLP`), holt `w16_need()` sie nach.
Bild aus 256 Farben als `CF_DIB`: `bmp_dibp` nimmt jetzt die Palette aus der
Ablage; vorher galten die gerade eingestellten Farben, und sie stimmten nicht mehr,
sobald das Programm mit dem Bild geschlossen war (falsche Farben beim
Einfügen ins Schreibprogramm; auch in 6.8.2 und 5.8.1 behoben).

Geprüft in QEMU (reine Programmlogik, 16 und 256 Farben, deutsch und
englisch): `\DEMO\CLIPTEST.EXE` prüft jetzt auch Maße, Zeichnen, Dateiform
und Namen und läuft samt `CLIPW16.EXE` fehlerfrei; Text mit Bildlauf,
Bildschirmfoto speichern, löschen und wieder laden, geräteunabhängiges Bild
mit eigener Palette, Metadatei ohne laufendes Win16-Programm, abgeschnittene
Datei (Meldung); R_IPC 0 ungeklärt, R_OLE wie vorher. DGROUP von GUI.EXE
unverändert B130h.

Nebenbei behoben: Holt ein zweiter Start nur das vorhandene Fenster nach
vorn (Ablage, Task-Manager, Nachrichten), blieb „Ausführen“ des
Programm-Managers 5 Sekunden stehen. `WinExec` wartet auf das erste
Fenster des neuen Programms (`fx_wait`); endet es ohne eins, beendet
`px_kill` in `gui/gsrv.c` das Warten jetzt gleich (auch 6.8.2 und 5.8.1).

### Reversi und Minesweeper als FAPI-Programme (6.9, 30.12.2026)

Entscheidung des Nutzers: Auch die beiden Spiele aus osFree sind keine
Win16-Programme mehr, `WIN16.DLL` bleibt beim Spielen draußen. Beide sind
jetzt deutsch, mit `SET LANG=EN` englisch.

- **Reversi** `REVERSI.EXE` (`apps/task_reversi.c`, Rechner
  `apps/othello.c`): Aussehen, vier Spielstärken und `REVERSI.INI` wie
  bisher. Beim Rechnen holt `oth_idle` die Nachrichten ab: Das Fenster
  bleibt bedienbar, „Neu“ und „Beenden“ brechen die Suche ab. Anders als
  vorher: Tipp und Pfeiltasten zeigen das Feld mit einem Rahmen, denn die
  FAPI versetzt den Mauszeiger nicht (die Pfeiltasten taten in der
  Win16-Fassung gar nichts); Leertaste oder Eingabe setzt dort. Die
  Hintergrundfarbe steht mit Namen statt Farbfeldern im Menü, der Ton ist
  abschaltbar.
- **Minesweeper** `WINMINE.EXE` (`apps/task_winmine.c`): Regeln, Bilder und
  WIN.INI `[WineMine]` samt Bestzeiten wie bisher. Was ein Feld zeigt,
  rechnet `look()` aus dem Spielstand, `update()` zeichnet nur
  Geändertes, je Zeile ein Bildstreifen. Leere Flächen deckt es ohne
  Rekursion auf. Eine neue Bestzeit steht sofort in der WIN.INI. Das Fenster
  bleibt auf dem Bildschirm. Die Bilder macht `tools/mkmines.py` beim Bauen
  aus `osfree/winmine/rc/`.
- Zufall für Spiele: `acc_rnd()` in `apps/acc.c`.

Geprüft in QEMU (reine Programmlogik, 16 Farben): beide Fenster pixelgleich
mit der Win16-Fassung, eine ganze Partie Reversi, Maus und Tasten,
Einstellungen nach dem Neustart, Englisch; Minesweeper bis zu Gewinn und
Bestzeit (`tests/spiele/minen.py`), vorhandene Bestzeiten blieben stehen,
30×24 Felder. Der Rechner gegen die alte Fassung: `tests/spiele/othtest.sh`.

`GuiUnregisterClass(name)` meldet eine Klasse der eigenen Instanz ab und
gibt 0 zurück, solange es ein Fenster davon gibt. `UnregisterClass` im
Kern beachtet dafür jetzt den Besitzer (auch für Win16): vorher nahm es
die erste Klasse mit dem Namen, auch die eines anderen Programms, und
auch bei offenen Fenstern.

Geprüft in QEMU mit `\DEMO\CLIPTEST.EXE` und der Win16-Gegenstelle
`CLIPW16.EXE` (Text, 100.000 Byte hin, 70.001 zurück, Format auf Abruf in
beide Richtungen, DosClipPut/DosClipGet, Klassen): 0 Fehler. Die
Win16-Testreihe (RUNALL) ist unverändert, offen nur die bekannten
Ellipsenreste von R_GDI.

## Uhr, Rechner, Systeminfo

- UHR: Zifferblatt, Zeiger über eine Sinustabelle (×127, alles 16 Bit),
  gezeichnet in einen Speicher-DC und mit BitBlt kopiert. Das FAPI hat nur
  die FAT-Zeit (2 s); die Uhr zählt mit DosQTicks weiter und gleicht sich
  bei jeder neuen FAT-Zeit ab. Wochentag nach Zeller.
- RECHNER: Zahlen als 36 Dezimalziffern, 12 hinter dem Komma (Addition,
  Subtraktion, Multiplikation mit Rundung, Division Stelle für Stelle) –
  kein Gleitkomma, weil Programme kein Laufzeitsystem haben und nicht
  jeder Rechner einen Koprozessor. Seit dem Test von 6.5 (Nutzer: „3+4 *5
  = 35 im Rechner“) Punkt vor Strich über zwei Stapel (Werte/Operatoren,
  `reduce` nach Vorrang, Potenz rechtsbündig), Klammern. Den
  Menüpunkt zum Abschalten (Schritt für Schritt wie der Windows-Rechner)
  gibt es seit 6.10 nicht mehr (gewünscht, 31.12.2026). Dazu x^y (ganzzahliger Exponent, Quadrieren
  und Multiplizieren), Wurzel (Heron), 1/x, Prozent wie Windows (a + b %
  = b % von a), Speicher MC/MR/MS/M+ (Anzeige „M“), Kopieren/Einfügen
  über die Zwischenablage (Einfügen wie getippt). Tasten: Ziffern, + - * /
  ^ ( ), Eingabe/=, Esc = C, Entf = CE, Rücktaste, Komma oder Punkt,
  % , @ Wurzel, R 1/x, F9 Vorzeichen, Strg+L/R/M/P Speicher.
- SYSINFO: DosGetVersion, DosSysInfo, DosMemInfo, DosProc (Programme,
  Laufzeit aus `now`), DosFreeSpaceKB. Seit 10.12.2026 (vom Nutzer
  gemeldet): Farbtiefe aus GetDeviceCaps(BITSPIXEL) wie CONTROL statt
  fest „16 Farben“, und neben „frei“ „verfügbar“ (frei + Cache, den er
  abgibt, wie MEM) – „frei 0 KB“ bei 8 MB sah nach vollem Speicher aus.
  Seit 17.12.2026 (vom Nutzer gemeldet, P3B-F: „80486 oder neuer,
  Koprozessor 387“, Zeile Arbeitsspeicher abgeschnitten): Prozessor über
  CPUID (in Ring 3 erlaubt, ID-Bit in EFLAGS; Markenname ab 80000004h,
  sonst Hersteller/Familie/Modell, z. B. „Pentium III (Familie 6,
  Modell 7)“; nur auf main, `#ifdef CPU386`), ab dem 486 „FPU eingebaut“
  statt „Koprozessor 387“, Version aus `ATDOS_VER` („6.6“ statt „6.60“),
  BIOS-Text ganz, Fensterbreite nach der längsten Zeile. QEMU
  `-cpu pentium3`.
  Seit 23.12.2026 (vom Nutzer gemeldet: 43 % CPU im Hintergrund):
  DosSysInfo nur einmal beim Start – der Kernel sucht dafür das ganze
  BIOS-ROM ab, vorher alle 2 s neu; als Symbol ruht SYSINFO ganz. 86Box
  386DX/40: in 60 s 6 s Rechenzeit → unter 1 s.
  Seit 25.12.2026 (6.8) Diagnose mit zehn Seiten, Abschnitt „Diagnose“.

Geprüft in QEMU: Uhr läuft sekundengenau weiter, Rechner 12+30=42, −7=35,
/3=11,666666666666, Systeminfo mit allen Zeilen.
Rechner danach: 3+4*5 = 23, (3+4)*5 = 35, 200+10% = 220, Wurzel 2 =
1,414213562373, 2 x^y 10 = 1.024, MS zeigt „M“, mit „Punkt vor Strich“
aus 3+4*5 = 35. Die Meldung „^ über die deutsche Tastatur kommt nicht an“
war ein Testfehler (QEMU-`sendkey grave` statt `grave_accent`); ^ kommt
an. Dabei behoben (02.12.2026): die Tastatur setzte nur Umlaute und ß von
OEM nach ANSI um – Umschalt+^ ergab ø statt °. Jetzt die ganze Tabelle
(`oem2ansi`, misc.c), § und ¶ (15h/14h vom Kernel) außer mit Strg;
geprüft in QEMU (^ ° § ² ä ö ü ß in Notizen, 2^10 im Rechner).

## Behoben beim Rückport nach 5.6 (02.12.2026)

- Rechner aus der Shell gestartet: sein Hintergrund blieb ungelöscht
  (Reste der Shell im Fenster). Ursache: `DefWindowProc` (WM_PAINT) und
  einige Steuerelemente hatten einen **statischen** PAINTSTRUCT. BeginPaint
  kann beim Senden von WM_ERASEBKGND an andere Tasks abgeben – der
  Vertreter des Rechners überschrieb `ps.hdc`, das EndPaint der Shell gab
  dann den DC des Rechners frei, sein Löschen lief ins Leere. Jetzt lokal
  (combo, commdlg, dlg, mdi, user). Dazu: DC-Kennungen tragen eine
  Generation (Bits 8–11, `dgen`), eine veraltete Kennung trifft nichts
  mehr; der Clip eines Paint-DC wird bei geänderter Fensterlage neu
  gerechnet (auf das Neuzeichnen beschnitten, `prc`). Gefunden mit
  Proben im GUI.LOG (DC-Freigaben mit Task).
- Start von Diskette 1 (COMSPEC = A:): Zeichensatz, Symbole und INI-Dateien
  wurden auf A: gesucht – Kästchen statt Schrift. `gui_drive()` (ini.c):
  das Laufwerk mit `\DOS\GUI.EXE` (COMSPEC, aktuelles, C:).

## Grenzen

- Ein Thread je Kunde spricht mit der Oberfläche.
- Zeiger in Nachrichten, die der Kern nicht kennt, kommen beim Kunden
  ungültig an (wie zwischen Prozessen bei OS/2 und NT).
- 32-KB-Segment: Text über ~18 KB geht in Stücken (EM_REPLACESEL).
- Text der Schnittstelle ist ANSI (Latin-1) wie in der ganzen Oberfläche.

## Vorgemerkt für 6.99: Kern und Win16 trennen

Idee des Nutzers (01.12.2026: „theoretisch in 6.6“), noch kein Plan und
kein Code. Heute stecken Kern (Fenster, Zeichnen, Dialoge) und das Win16-
Teilsystem (NE-Lader w16ldr.c, Exporttabellen, INT-21h-Übersetzung,
kooperative Win16-Tasks) zusammen in GUI.EXE. Ziel wäre die Aufteilung wie
beim PM von OS/2: GUI.EXE nur noch Server mit dem Kern, Win16 ein eigener
Prozess (z. B. `WIN16.EXE`), der seine Programme wie bisher kooperativ in
einer LDT führt und den Kern über dieselbe Schnittstelle wie die FX-Programme
erreicht – Win32 später genauso daneben. Zu klären: Rückrufe und Fenster-
prozeduren aller Win16-Programme laufen dann über die Grenze (Tempo auf dem
386 messen), GDI-Objekte/DCs und Zeiger in Nachrichten (heute im selben
Adressraum), Ton (MMSYSTEM) und Ressourcen. Ein Win16-Prozess je Programm
wäre möglich, kostet aber je Prozess die Kopien von KERNEL/USER/GDI-Daten.

Stand 09.12.2026 (Entscheidung des Nutzers): zurückgestellt. Der Gewinn –
ein abstürzendes Win16-Programm nimmt die Oberfläche nicht mehr mit – kommt
zuerst über den Absturzschutz wie in Windows 3.1 (`docs/GUI-WIN16.md`
„Schutzverletzung beendet nur das Programm“). Für die Trennung selbst
wären zu bauen: Stummel aller USER/GDI-Exporte in WIN16.EXE mit
Zeigerumsetzung je Funktion (heute nimmt `px_exec` nur Zeiger ins
gemeinsame Segment), Nachrichten mit Zeigern in beide Richtungen,
Fensterprozeduren über die Prozessgrenze.

Stand 22.12.2026 (Entscheidung des Nutzers): als abschaltbarer Versuch
in der Versuchsversion 6.99 vorgemerkt, Beginn erst nach der Freigabe von 6.6; Standard
bleibt der gemeinsame Prozess. Rahmen und Messplan: `docs/FAHRPLAN.md`
Schritt 5.

Stand 25.12.2026: Der erste Schnitt ist in 6.8 gemacht (Entscheidung des
Nutzers) – das Win16-Teilsystem ist `WIN16.DLL`, bei Bedarf geladen, noch
im Prozess der GUI (`docs/GUI-WIN16.md` „WIN16.DLL“). 6.99 würde diese DLL in einen eigenen Prozess legen
(Vorschlag). Was oben `WIN16.EXE` heißt, wäre dann nur der Wirt der DLL.

Stand 29.12.2026: Der Versuch ist gebaut, mit einem anderen Schnitt: nicht
die `WIN16.DLL`, sondern der Code der Win16-Programme läuft im zweiten
Prozess (`docs/ZWEI-PROZESSE.md`).

## DOS-Box aus „Programme“ (02.12.2026)

Vom Nutzer gemeldet: der Eintrag „DOS-Box“ (COMMAND.COM) wurde nicht
gefunden – COMMAND.COM liegt in `\DOS\MDOS`, das nicht im PATH steht. Die
Shell setzt beim Start den vollen Pfad ein (Laufwerk aus COMSPEC), das gilt
auch für schon gespeicherte Gruppen. Geprüft in QEMU (6.5).

## Textsitzungen im Fenster (6.6, 03.12.2026)

Wunsch des Nutzers: Befehlszeile und DOS-Box nicht nur im Vollbild. Vorbild
ist das Fenster einer DOS-Anwendung im erweiterten Modus von Windows 3.x
(auch OS/2 2.x): Text im Fenster, Grafik nur im Vollbild.

- **Kernel** (vio.c): Neben der Sitzung vorn (`fg`, Bildschirm) gibt es die
  Sitzung mit den Tasten (`kfg`). Sie ist `fg`, außer die GUI ist vorn und
  das Fenster einer Textsitzung hat dort den Fokus (`kwin`). `vio_fg()`
  liefert jetzt `kfg` – alle Aufrufer wollten Tasten, Strg+C oder den Ton
  (KbdCharIn/KbdPeek, Konsole, do_break, ctrlc_key, aud_pick); v86.c nimmt
  `kfg` für Tasten, Ton, Takt und Ports der Box (`box_fg`), `fg` nur noch
  für die Grafik.
- **EXEC_WINDOW** (4): neue Sitzung wie EXEC_ASYNC, kommt aber nicht nach
  vorn; Ergebnis 8000h | Sitzung. Der Aufrufer ist ihr Wirt (`ses[].wtask`,
  Sitzung des Wirts `wses`). Endet der Wirt, läuft die Sitzung als
  gewöhnliche Sitzung weiter (Alt+Esc).
- **FAPI_VIOWIN** (6Fh, ohne Kernelsperre): VW_INFO (Zeilen, Cursor,
  Grafik, Fokus, Vollbild, Task), VW_GETBUF (Alias auf den Textpuffer wie
  VioGetBuf), VW_FOCUS (Tasten an die Sitzung bzw. zurück), VW_FULL
  (Vollbild), VW_FONT (8x16-Zeichensatz der Codepage – ROM oder CPnnn.FNT).
- **Alt+Eingabe** (kbd.c, nur wenn eine Fenster-Sitzung beteiligt ist):
  Fenster -> Vollbild, Vollbild -> zurück in die GUI. Die Box bekommt die
  Tasten dabei nicht (wie Alt+Esc).
- **Grafik**: will eine Box im Fenster mit dem Fokus auf Grafik schalten,
  wechselt sie von selbst ins Vollbild (`vga_wait`); sonst zeigt das Fenster
  „Grafik läuft nur im Vollbild“, ein Klick schaltet um. Seit 6.10 laufen
  320×200 mit 256 Farben und CGA im Fenster (`docs/DOSBOX.md` „Grafik im
  Fenster“).
- **CONHOST.EXE** (`apps/task_conhost.c`, FX-Programm der GUI, eigener
  Entwurf): startet das Programm mit EXEC_WINDOW, liest den Puffer alle
  100 ms, vergleicht ihn mit seiner Kopie und zeichnet nur geänderte Stellen
  (Läufe gleicher Farbe, OEM_FIXED_FONT, Farben der VGA-Standardpalette,
  Blinken als heller Hintergrund), Cursor als blinkender Unterstrich. Ohne
  Angabe startet es COMSPEC. Fenster schließen fragt nach und beendet alle
  Tasks der Sitzung (Kinder zuerst); EXIT schließt das Fenster.
- **GUI**: WinExec/fx_start startet Text- und DOS-Programme über
  `X:\DOS\CONHOST.EXE`, ohne CONHOST wie bisher in eigener Sitzung. GDI kennt
  OEM_FIXED_FONT (Stock 10): Zeichen ohne ANSI->OEM-Umsetzung mit dem
  Zeichensatz vom Kernel (Rahmenzeichen wie im Textmodus).
- Dabei behoben: eine neue Sitzung eines losgelösten Aufrufers (CONHOST
  läuft per EXEC_DETACH) erbte dessen NUL-Handles – COMMAND.COM las von NUL
  und nahm keine Tasten an; eine Box mit losgelöstem Aufrufer in einer
  anderen Sitzung bekommt jetzt ihren Bildschirm.

Grenzen: Fenster 640 × Zeilen·16 Punkte (bei 640×480 bleibt wenig Platz;
43/50 Zeilen ragen unten hinaus), kein Markieren/Einfügen, Tasten nur, solange das Fenster den Fokus hat
(Tastenkürzel der GUI wirken dann nicht – Mausklick daneben oder Alt+Esc;
seit 23.12.2026 gehören Strg+Esc, Alt+Tab, Alt+Leertaste, Strg+Alt+Entf
und Strg+Umschalt+Esc auch dann der GUI, siehe unten).
Geprüft: QEMU (CMD und COMMAND.COM im Fenster, DIR, Alt+Eingabe hin und
zurück, BGTEST schaltet ins Vollbild, EXIT schließt, „DOS-Box“ aus
PROGMAN) und 86Box 386DX/40 mit 16 MB und Cirrus GD5434 (COMMAND.COM im
Fenster, Tippen, Vollbild und zurück, EXIT).

**Tasten der GUI im Fenster** (23.12.2026, auch 6.6): Hatte ein Fenster von
CONHOST die Tasten, kamen Strg+Alt+Entf und Strg+Umschalt+Esc bei niemandem
an, Strg+Esc, Alt+Tab und Alt+Leertaste landeten im Programm. Jetzt nimmt
der Kernel dem Fenster vorher die Tasten (`vio_unwin` in vio.c, `gui_key` in
kbd.c), CONHOST holt sie sich mit dem Fokus wieder; im Systemmenü und beim
Verschieben hat sie die GUI (WM_SYSCOMMAND). Im Vollbild gehört alles außer
Alt+Esc/Alt+Eingabe weiter dem Programm. Geprüft: QEMU und 86Box 386DX/40
(CMD und DOS-Box im Fenster, danach weiter tippen).

**Maus im Fenster** (18.12.2026, vom Nutzer gemeldet: MSD in der DOS-Box
und im CMD-Fenster ohne Maus, im Vollbild mit): Die Sitzung im Fenster ist
nie `fg`, `vio_mou_event` stellte ihr also nie etwas zu. Jetzt meldet
CONHOST bei WM_MOUSEMOVE/Tasten Zelle und Tasten über `VW_MOUSE` (5;
CX = Sitzung | Tasten << 8, DX = Zeile << 8 | Spalte; beim Ziehen hält
es die Maus mit SetCapture). `vio_wmouse` reiht für Programme mit MouOpen
ein Ereignis ein wie `vio_mou_event`; der DOS-Box (VMOUSE.SYS rechnet
relativ aus Mickeys) gibt es als Mickeys den Weg von der Zelle, die sie
zuletzt mit VM_POS gemeldet hat, zur Zielzelle (8 je Spalte, 16 je
Zeile) – so läuft ihr Zeiger nicht weg, auch wenn sie ihn selbst setzt
(INT 33h 04h). Der Zeiger ist der der GUI; ohne Mausprogramm passiert
nichts. Geprüft in QEMU (`-serial msmouse`, MOUSE.SYS /COM1): Testprogramm
mit INT 33h 03h/05h und Rückruf 0Ch in der Box im Fenster (Zelle unter
dem GUI-Zeiger, Tasten, Rückrufe), `\DEMO\MOUSETST.EXE` und MSD von
AT-DOS im Fenster (Klick auf „Maus…“ öffnet die Seite), MSD 2.11 von
MS-DOS 6.22 in der Box im Fenster (21.12.2026, Klick auf „Mouse…“
öffnet die Seite), Vollbild-Box unverändert; 86Box 386DX/40 mit 4 MB, Cirrus GD5434, serieller Maus
(Box im Fenster: Zelle, rechte/linke Taste, Rückrufe – die linke Taste
ohne Bewegung meldete 86Box unter Xvfb erst beim Loslassen, QEMU sofort).

Blinken nach dem Wechsel Fenster -> Vollbild (21.12.2026, vom Nutzer
gemeldet mit Video: MS-DOS-MSD im Fenster gestartet, nach Alt+Eingabe
blinkten die Dialoge): MSD schaltet mit INT 10h 1003h BL = 0 auf helle
Hintergründe. `box_fg` gilt auch im Fenster, der Aufruf schrieb also das
Attribut-Modusregister der Karte, während die GUI vorn war; beim Wechsel
GUI -> Textmodus stand dann wieder Blinken. Jetzt schreibt 1003h nur,
wenn die Box wirklich vorn ist (`box_ses == fg`), und `redraw` stellt
Bit 3 nach jedem Wechsel nach der Sitzung vorn (`v86_noblink`, sonst
Blinken wie bisher). Geprüft in 86Box P3B-F (Matrox Millennium, MGA.SYS,
GUI 1152×864, PS/2-Maus: Dialog „Mouse…“ ruhig, auch nach Fenster ->
Vollbild -> Fenster -> Vollbild) und QEMU. Dabei auch gesehen: Alt+Eingabe
erreicht MSD als Alt-Taste, MSD steht danach in der Menüleiste – erst Esc,
dann nimmt es die Maus wie gewohnt (Verhalten von MSD, wie unter Windows).

## Druck-Manager (PRINTMAN.EXE, 6.6, 09.12.2026)

Warteschlange von PRINT als Liste (LISTBOX) je Anschluss, Knöpfe
Anhalten/Fortsetzen/Löschen; teilt `apps/printq.h` mit PRINT.
Beschreibung und Prüfung in `docs/GUI-WIN16.md` „Stufe 3b“.

## Task-Manager (TASKMGR.EXE, 6.6, 09.12.2026)

Wunsch des Nutzers: ein grafischer Task-Manager, wenn die Oberfläche
läuft (Vorbild Windows NT/XP). Eigener Entwurf, FX-Prozess
(`apps/task_taskmgr.c`, `GUIAPPS`, Diskette 4/Platte `\DOS`).

- **Anwendungen**: Tasks der Oberfläche mit sichtbarem Hauptfenster
  über `GuiTaskInfo` (neu, `GnTaskInfo` in gsrv.c, `struct gtask` in
  `include/guiproto.h`: Art Win16/FX, PID des Kunden, Hauptfenster,
  Titel direkt aus der Fensterliste – kein WM_GETTEXT an ein hängendes
  Programm). „Task beenden“ schickt WM_CLOSE; hängt das Programm, fragt
  er und beendet sofort (`GnEndTask` hart: FX über DosProc PROC_KILL,
  Win16 wie TerminateApp). „Wechseln zu“ holt das Fenster nach vorn und
  verkleinert den Task-Manager (er liegt immer oben, WS_EX_TOPMOST).
  Seit 6.10 (31.12.2026) enthält die CPU-Spalte auch die Threads eines Programms;
  vorher stand der Medienplayer mit 0 % da.
- **Prozesse**: DosProc(PROC_INFO3) je Platz, Threads zählen zum
  Prozess; CPU-Anteil aus der Rechenzeit zwischen zwei Messungen,
  Speicher Code + Daten + DosAllocSeg, bei DOS-Boxen ihre Seiten im
  Speicher (6.9, vorher 0 KB); Priorität über FAPI_PRTY (rechte
  Maustaste: Leerlauf/Normal/Echtzeit); „Prozess beenden“ mit Rückfrage
  samt allem, was er gestartet hat (wie TASKMAN), geschützte Prozesse
  (PROC_PROT) nicht.
- **Leistung**: CPU-Auslastung (Summe der Rechenzeit) und Speicher-
  auslastung als Säule und Verlauf (64 Punkte), darunter Speicher,
  Platten-Cache (Größe, davon bei Bedarf frei), Auslagerung, Prozesse,
  Threads, DOS-Boxen, Laufzeit. Die Speicherauslastung (auch in der
  Statuszeile) zählt den Platten-Cache nicht mit (Wunsch des Nutzers,
  22.12.2026): er wächst in freien Speicher – auf 32 MB zeigte sie im
  Leerlauf 69 %, davon 16 MB Cache.
- **Speicher** je Prozess (Karte „Prozesse“, wie MEM /C) ist die Größe
  aller Segmente, nicht die belegten Seiten: Seiten, die erst beim
  Zugriff kommen oder ausgelagert sind, zählen mit. Bei GUI.EXE steckt
  darin das Schattenbild des Bildschirms (1024×768 True Color 3 MB).
- Statuszeile, Ansicht: Aktualisieren (F5), 0,5/1/4 s, angehalten;
  Strg+Tab wechselt die Karte; Alt+B/W/N für die Knöpfe (das Fenster ist
  kein Dialog), Entf beendet, Eingabe wechselt.

**Keine Rückmeldung** wie IsHungAppWindow: es liegt etwas für die Task
an, und sie hat 5 s keine Nachrichten abgefragt (`wt[].poll`,
`user_task_hung`); bei FX-Programmen zusätzlich: der Kunde steckt in
keinem Aufruf der GUI und hat sich 5 s nicht gemeldet (`px.act`,
`px.incall`, `px_unresp`). Gesendete Nachrichten an so ein Programm
warten nicht mehr ewig (sonst hing jeder Absender mit, z. B. der
Task-Manager beim Aktivieren seines Fensters): `px_proc` gibt bei einem
hängenden Kunden gleich 0 zurück, ein wartender Fernaufruf gibt nach 5 s
auf (`px_wait` -> 1, der Rahmen bleibt belegt, damit eine späte Antwort
nichts überschreibt; `px_ready` weckt den Vertreter dafür) – wie
SendMessage unter NT an ein hängendes Programm. Die Frist eines Fernaufrufs
läuft ab dem Absenden (`px.act` neu gesetzt): ein Kunde, der lange in
GetMessage wartete, ist nicht hängend – sonst brach in 86Box (386) das
Zeichnen der Karte „Leistung“ mittendrin ab, und das Fenster blieb grau.

Verlorene Bündel-Antwort (12.12.2026, Office-4.2c-Setup aus DATEIEN
gestartet, vom Nutzer in 86Box gemeldet): wartet der Kunde in `gflush`
auf die Antwort zu seinem Bündel und bearbeitet der Vertreter vor dem
Abholen eine an ihn gesendete Nachricht (Setup schickt Rundrufe), ruft er
die Fensterprozedur zurück; der Kunde wartet darin auf einen inneren
Rahmen, und die Bündel-Antwort kommt dort an. `gwait` (apps/atgui.c)
vermerkte verfrühte Antworten nur für Rahmen ab `GN_CSTACK` – die des
Bündels (256) fiel weg, der Kunde wartete danach ewig (DATEIEN und
Programme zeichneten nicht mehr neu, „Keine Rückmeldung“, ExitWindows von
Setup abgelehnt: „Windows-Neustart“ wirkungslos). Jetzt wird auch sie
vermerkt. Dazu gibt `px_wait` erst auf, wenn vom Kunden nichts mehr im
Briefkasten liegt: lief der Vertreter lange nicht (ein Win16-Programm hielt
die GUI fest), war die Frist um, obwohl die Antwort schon da war.
Gefunden mit dem Zustand des Kunden in Wörtern ab Offset 200 des
gemeinsamen Segments (Prüffassung) – er stand in `gwait(GN_BATCH)`,
zuletzt `GQ_PROCRET` gesendet. Geprüft in QEMU (16 und 64 MB): Setup aus
DATEIEN, „Minimal“, Neustart – Batch läuft, GUI kommt mit „Programme“ und
Office-Gruppe wieder, Fenster bedienbar. Alle FX-Programme sind neu zu
binden (atgui.c).

Zurückgestellter Aufruf des Kunden (21.12.2026, vom Nutzer in 86Box
gemeldet: Office-4.2c-Setup blieb unregelmäßig bei „Setup aktualisiert
Ihr System...“ stehen, die Maus ging noch): Setup schickt nach dem
Kopieren WM_WININICHANGE an alle Fenster, auch an „Programme“. Der
Vertreter ruft die Fensterprozedur des Kunden (`px_proc`, `GQ_PROC`).
Rechnete der Kunde in diesem Moment (steckte in keinem Aufruf), holt er
die Fernprozedur erst in der Wartestelle seines nächsten Aufrufs ab –
meist GetMessage. Dieser Aufruf kam vor der Antwort der Fernprozedur im
Briefkasten an; `px_wait` führte ihn gleich aus, der Vertreter wartete
in GetMessage auf Nachrichten, und `GQ_PROCRET` blieb unbearbeitet
liegen. Setup wartete ewig auf das Ende von SendMessage, seine Schlange
lief mit Mausbewegungen voll (darum nahm die GUI auch keine Tasten mehr,
nicht einmal F12 oder Strg+Umschalt+Esc). Gefunden über den Kernel-
Taskstand (alle blockiert, GUI im Leerlauf) und `wt[]` der GUI:
„Programme“ mit `sent` = 3 (in Arbeit), Setup mit `wait_reply`. Jetzt
merkt `px_proc`, ob der Kunde beim Absenden in einem Aufruf steckte
(`incall`, auch während `px_batch`); wenn nicht, stellt `px_wait` den
ersten Aufruf zurück, bis die Fernprozedur fertig ist, und legt ihn
danach wieder vorn in den Briefkasten. Geprüft in QEMU (16 MB, frisches
`atdos-hd600.vhd`, Office-CD, Setup aus „Programme“ mit Mausbewegung):
vorher hing es in 2 von 3 Läufen, danach 5 Läufe ohne Hänger.

**Strg+Umschalt+Esc**: der Kernel (`vio_tm_key` in vio.c, KTEXT4 – das
erste Codesegment hat nur noch gut 100 Byte frei) reicht die Taste als
`KEY_TASKMGR` (01FFh) an GUI.EXE weiter, wenn sie in der Vordergrund-
Sitzung läuft; die GUI holt TASKMGR nach vorn oder startet ihn
(`taskmgr_key` in user.c). Liegt die Taste nach 3 s noch ungelesen vorn
im Tastenring (die GUI hängt – etwa ein Win16-Programm in einer
Endlosschleife, das den ganzen Prozess anhält) oder drückt man zweimal,
startet der Kernel wie bisher den Text-Task-Manager TASKMAN.

**Mauszeiger, während ein Win16-Programm arbeitet** (24.12.2026, vom
Nutzer gemeldet: beim Office-Setup stand er). Die Oberfläche bewegte ihn nur
in der Hauptschleife, also nie, während ein Win16-Programm rechnete oder
kopierte; Windows 3.1 zeichnet ihn im Mausinterrupt. Jetzt springt der Takt,
wenn er ein Win16-Programm im Ring 3 unterbricht und eine Bewegung wartet, in
`ptr_entry` (gcrt.asm, `FAPI_SEGCTL SEG_PTRHND`, Kernel `ne_ptr` in
neload.c): `gdi_ptrpoll` sieht mit `MOU_PEEK` nach der neuesten Stelle und
zeichnet nur den Zeiger, auf eigenem Stapel. Steht CS in GUI.EXE selbst
(`gui_ncs`), geschieht nichts – sie zeichnet vielleicht –, der nächste Takt
versucht es wieder; ebenso bei 32-Bit-Code (WinG). `f_rw`, `dos_int` und der
Lader sehen selbst nach (nicht im #NP-Weg). Die Ereignisse bleiben in der
Warteschlange, Klicks verarbeitet `user_input` wie bisher; ab vier Einträgen
ersetzt eine Bewegung die letzte, sonst fehlte den Klicks der Platz. Auf 5.x
(kooperativ) gibt der Handler auch ab: dort standen beim Rechnen alle
Sitzungen. Geprüft in QEMU (16 und 256 Farben: 12 s rechnen, 12 s
kopieren, vorher ohne Zeiger), RUNALL unverändert, 86Box 386DX/40 mit 4 MB: Zeiger
läuft beim Rechnen und Kopieren weiter.

**Alt+Tab** (17.12.2026, vom Nutzer gemeldet: ging nicht) wie Windows 3.1:
solange Alt gehalten wird, zeigt ein Kasten in der Bildmitte Symbol und
Titel des Ziels, jedes weitere Tab geht eins weiter, Umschalt+Tab
zurück; beim Loslassen von Alt wird das Ziel aktiv, ein Symbol wird
wiederhergestellt (`cs_step`/`cs_poll` in user.c – der Kernel meldet das
Loslassen nicht, `user_input` fragt den Umschaltzustand ab). Ziele sind
die sichtbaren obersten Fenster ohne Besitzer mit Titelleiste, nach
Rang; ein kurzes Alt+Tab wechselt also zum vorigen Fenster.
**Strg+Esc** und „Wechseln zu…“ im Systemmenü (`SC_TASKLIST`) holen
TASKMGR (Karte „Anwendungen“ mit „Wechseln zu“) statt der Taskliste von
Windows. **Alt+Esc** bleibt der Sitzungswechsel des Kernels (bei
Windows 3.1 das Weiterblättern ohne Kasten). Geprüft in QEMU (Kasten bei
gehaltenem Alt, Wechsel PROGMAN <-> TASKMGR, Strg+Esc), RUNALL
unverändert.
Seit 25.12.2026 (Betatest der 6.7, Verhalten in Windows 3.11 nachgesehen):
- Hat das Ziel einen Dialog offen, wird der zuletzt aktive Dialog aktiv
  (`pop_note`/`pop_last`/`pop_up` in user2.c, gemerkt in `zl` des obersten
  Fensters; auch bei `GetLastActivePopup`, „Wechseln zu“ und dem Klick auf
  ein gesperrtes Fenster). Vorher bekam das gesperrte Hauptfenster die
  Tastatur, Enter und Esc wirkten nicht.
- `SetFocus` lehnt ein Fenster ab, das selbst oder dessen oberstes Fenster
  gesperrt oder ein Symbol ist (`foc_off`). Excel nahm sonst seiner
  Meldung „Änderungen speichern?“ den Fokus weg.
- Ein Symbol kommt zurück, auch über Strg+Umschalt+Esc (`icon_open`:
  WM_SYSCOMMAND/SC_RESTORE an das Programm). Seit WM_QUERYOPEN gefragt
  wird (14.12.2026), galt die fehlende Antwort in der Hauptschleife als
  Ablehnung. Regel: aus der Hauptschleife (`cur_task < 0`) liefert
  `send_msg` an ein Programm immer 0 – nie auf eine Antwort bauen.
- War das Fenster vor dem Minimieren Vollbild, wird es wieder Vollbild
  (`RMAX` in `wnd.sized`, `WPF_RESTORETOMAXIMIZED` bei
  Get-/SetWindowPlacement; SW_SHOWNORMAL gibt die normale Größe).
- Eine Meldung der GUI selbst („Programm starten“) holt die Tasten von
  einer Textsitzung im Fenster zurück (`VW_FOCUS` mit CX = 7FFFh).

**Grenzen** (25.12.2026): 32 Plätze für Programme und Threads (`NWT`, seit 26.12.2026, vorher 20 und 12;
dazu 24 Warteschlangen im Kernel, `NQUE`), 32 Zeitgeber (`NTIM`, vorher
16: ab der 17. Uhr stand der Zeiger).

Seit 24.12.2026 entsteht der Kasten in einer Bitmap und kommt auf einmal
auf den Bildschirm (`cs_paint` in user2.c; ohne Speicher wie vorher
direkt). Vorher wurden Rahmen, Fläche, Symbol und Text nacheinander auf
dem Bildschirm gezeichnet, bei gehaltenem Alt fünfmal je Sekunde neu
(falls ein Programm darüber malt) – mit 2D-Einheit sah man das (vom
Nutzer auf dem P3B-F gemeldet). Das Symbol eines Fensters, dessen Klasse
keins hat, erfragt `wic_draw` wie Windows mit WM_QUERYDRAGICON; Access 2.0
gibt seins nur so heraus und stand verkleinert mit dem allgemeinen Symbol
da. Gezeichnet wird aus der Hauptschleife, deshalb wird die Nachricht
gepostet, DispatchMessage merkt sich die Antwort (`dicon`) und zeichnet
neu.
Access bringt sein Symbol dreimal mit: für 8 Farben (deckend weiß mit
„Microsoft“, steht vorn, aber auch 4 Bit je Punkt), 16 Farben und
einfarbig. `grp_best` (icon.c) sah nur auf die Bittiefe und nahm das erste
– weißer Kasten auf dem Hintergrund, auch im Programm-Manager (vom Nutzer
gemeldet, 24.12.2026). Jetzt entscheidet die Farbzahl aus dem Verzeichnis,
16 vor allem anderen; mit Access 2.0 unter Windows 3.11 verglichen.
Eigene Programme melden ihre Klasse ohne Symbol an; für sie nimmt
`wic_draw` das erste Symbol aus ihrer Datei (`px_icon` in gsrv.c, einmal
je Programm geladen; Dateiname vom Kernel über PROC_INFO, gesucht wie bei
ExtractIcon). Rechner, Notizen, Uhr, Systeminfo usw. zeigen damit
verkleinert und bei Alt+Tab dasselbe Symbol wie im Programm-Manager;
Programme ohne Symbol in der Datei (Task-Manager) das allgemeine. Nur 6.7,
geprüft in QEMU (16 Farben und True Color), RUNALL unverändert.

**Programm-Manager-Gruppen** (17.12.2026, vom Nutzer gemeldet: untere
Reihe der Gruppe „Microsoft Office“ abgeschnitten, Titel wie
„Medien-Wiede…“ gekürzt): wie Windows 3.1 eine senkrechte
Bildlaufleiste, sobald Symbole unten herausstehen (`sb_upd`/`set_sy` in
apps/task_progman.c, Versatz `sy` je Gruppe; die Auswahl per Tastatur
bleibt sichtbar), und die Beschriftung in der kleinen Schrift der
Symboltitel (MS Sans Serif 8), umgebrochen an Leerzeichen, sonst hinter
einem Bindestrich, sonst an der Zeichengrenze (`wrap_title`); die
Markierung ist so breit wie die längste Zeile. Geprüft in QEMU (Gruppe
mit Office-Titeln, Zubehör mit Bildlauf).

**Platz der Gruppensymbole** (31.12.2026, gemeldet: eine eigene Anordnung
der verkleinerten Gruppen ging verloren): „Symbole anordnen“ ging nach dem
Platz in der Fenstertabelle, und der Platz der Symbole wurde nie gesichert.
`ArrangeIconicWindows` (gui/user.c, gilt auch für den Desktop und Win16)
behält jetzt die Reihenfolge auf dem Schirm: unterste Reihe zuerst, von
links nach rechts. PROGMAN merkt sich je Gruppe den Platz als Symbol
(`ico_note`/`ico_place`, wie ptMin der .GRP-Dateien), sichert ihn mit der
Lage der Gruppen in `[Gruppen]` (zwei Felder hinter dem Zustand, fehlen in
alten Dateien) und stellt ihn beim Start und nach Öffnen und Verkleinern
wieder her; liegt dort schon ein Symbol, gilt der erste freie Platz. Liegt
eines beim Start außerhalb des Fensters, wird angeordnet. Geprüft in QEMU
gegen die 6.9 ohne Korrektur: Ziehen und Anordnen, frei gelegtes Symbol,
zwei Neustarts der Oberfläche, Rahmen als Vollbild, Platz außerhalb.

Grenze: hängt ein **Win16**-Programm, steht die ganze Oberfläche (ein
Prozess, kooperativ wie Windows 3.x) – dann hilft nur TASKMAN (GUI.EXE
beenden). Mit dem Haken „In getrenntem Speicherbereich“ (6.9,
`docs/ZWEI-PROZESSE.md`) fällt das weg.

Geprüft in QEMU: Strg+Umschalt+Esc aus PROGMAN öffnet ihn, zweites
Drücken holt dasselbe Fenster; alle drei Karten; Testprogramm, das nach
einem Tastendruck nicht mehr antwortet: „Keine Rückmeldung“ nach 5 s,
Task beenden mit Rückfrage beendet es, die Oberfläche läuft weiter;
GUI, die die Taste nicht liest (Testbau): nach 3 s TASKMAN; W16TEST 96
OK. 86Box asus386 (386DX, 16 MB): Strg+Umschalt+Esc öffnet ihn, zweites
Drücken holt ihn nach vorn, alle drei Karten vollständig (vor der
Fristkorrektur blieb „Leistung“ halb gezeichnet bzw. grau); die GUI
selbst brauchte im Leerlauf mit offenem Task-Manager rund 27 % CPU.

### Leerlauflast mit offenem Task-Manager (6.6, 09.12.2026)

Die 27 % hatten drei Ursachen:

- **GUI.EXE, `InvalidateRect` auf ein Elternfenster** machte jedes
  Kindfenster ganz ungültig, samt Rahmen – unabhängig vom Rechteck. Die
  Statuszeile des Task-Managers zeichnete so jede Sekunde Liste,
  Bildlaufleiste und alle Knöpfe neu. Jetzt wie Windows (Eltern ohne
  WS_CLIPCHILDREN): nur Kinder, die das Rechteck schneiden, nur der
  geschnittene Teil, Rahmen nur, wenn das Rechteck über ihren Client
  hinausreicht (`InvalidateRect` in gui/user.c; ohne Rechteck wie bisher
  alles).
- **TASKMGR zeichnete zu viel**: Statuszeile nur Felder mit neuem Wert,
  Liste nur geänderte Zellen (vorher ganze Zeilen), Bildlaufleiste nur
  bei Änderung, Karte „Leistung“ jeden Takt nur die Kurven (ohne Löschen,
  `graph` füllt selbst), die Textzeilen darunter nur bei neuem Wert;
  WM_PAINT überspringt, was außerhalb von `rcPaint` liegt.
- **Wartestellen beim Zeichnen**: Jeder Aufruf mit Ergebnis (CreatePen,
  SelectObject, GetStockObject, GetTextExtent, DrawText) wartet auf den
  Server – rund 60 je Takt, das Bild blieb auf dem 386 oft halb fertig
  stehen. Stifte und Pinsel legt TASKMGR jetzt einmal beim Start an,
  Auswahl über das neue `GuiSelectObjectB` (gebündelt, ohne altes
  Objekt), Zellen über `GuiDrawTextB`, der Wert unter der Säule mit
  DT_CENTER statt GetTextExtent.

86Box asus386 (386DX/40, 16 MB, gemessen mit dem Task-Manager selbst):
Karte „Prozesse“ gesamt 32 % → 5 %, GUI.EXE 27 % → 2 %; Karte „Leistung“
28 % → 12–18 % (der Rest ist das Zeichnen der Kurven und Gitter), alle
Bilder vollständig, die Kurve rückt jede Sekunde weiter (vorher seltener).
QEMU: GUI.EXE 3 % → 0 %; W16TEST 115 OK; Excel 5 startet unverändert.

**Karte „Leistung“ ohne Flackern (6.7, 22.12.2026, vom Nutzer auf dem
386SX mit 4 MB, 800×600 High Color gemeldet, mit Video):**

- Die Säulen (CPU und Speicher) ragten ab etwa 80 % aus dem Feld: die
  Höhe war 16 Punkte zu groß gerechnet. `bar_top`: 100 % endet 4 Punkte
  unter dem Feldrand.
- Die Karte stand jede Sekunde kurz leer da: ein geändertes Statusfeld
  wurde mit Löschen ungültig gemacht, die GUI vereinigt ungültige
  Bereiche zu einer Hülle – das löschte die ganze Karte. Jetzt zeichnet
  der Takt direkt (`values_update`, GetDC): Säulen nur um den
  Unterschied, Texte nur bei neuem Wert und deckend.
- Der Verlauf wird nicht mehr neu gezeichnet, sondern gerollt
  (`GuiScrollWindow`, neu in `native.txt`; auf `main` stand es bis
  25.12.2026 hinter `GnSetHotKey`/`GnExecDir`, der Task-Manager aus 6.6
  rief unter 6.7 deshalb die falsche Funktion – jetzt Nummern wie 6.6
  und 5.x, `# @FEST` in `native.txt` prüft das beim Bauen): alle zwei Messungen um den
  Gitterabstand (16 Punkte). Das Gitter bleibt dabei gleich, also wandert
  nur das Band zwischen niedrigstem und höchstem Punkt der Kurve. 8 Punkte
  je Messung, Ring mit 256 Messungen (vorher 64, auf die Breite gestreckt;
  ab 1041 Punkten Breite lief die Rechnung über, die Kurve sprang zurück).
- Texte mit Leerzeichen galten in jedem Takt als neu, auch Zellen der
  Listen: `same()` aus util.c vergleicht nur ein Wort. Jetzt `eqs`.
- `gdi_move` ohne Direktzeichnen (256 Farben, High/True Color) ging nur
  mit 2D-Einheit; ohne sie zeichnete bei jedem Bildlauf der Aufrufer alles
  neu. Jetzt immer im Schattenbild verschieben und das Ziel auf die Karte
  kopieren – gilt auch für ScrollWindow und Fensterverschieben anderer
  Programme.
- Systeminfo zählte Threads als DOS-Boxen („davon DOS-Boxen 2“ ohne
  offene Box); jetzt nur `kind` 1 und 2, Threads zählen zum Programm.

86Box (arb1374, 386SX/40, 4 MB, ET4000/W32i, 800×600 High Color, nur der
Task-Manager offen): Karte „Leistung“ 56 % → im Mittel 12 % (7 und 17 % im
Wechsel, 8 % kostet schon die Karte „Anwendungen“), kein leeres Bild mehr.
QEMU: 100 % Last mit BUSY, 16/256 Farben und High Color, Menü über dem
Verlauf, maximiert bis 1280×1024; RUNALL in High Color Datei für Datei
gleich wie vorher.

## Strg+Alt+Entf in der Oberfläche (6.6, 09.12.2026)

Wunsch des Nutzers nach dem Task-Manager; Vorbild Windows NT (Dialog)
und Linux (Kernel gibt die Taste an die Oberfläche, systemd startet bei
mehrfachem Drücken sofort neu, SysRq als Notausgang).

- Der Kernel reicht die Taste als `KEY_CTRLALTDEL` (02FFh) an GUI.EXE im
  Vordergrund (`vio_gui_key`, derselbe Weg wie `KEY_TASKMGR`). Die GUI
  startet `TASKMGR.EXE /C`: Fenster „AT-DOS-Sicherheit“ mit
  Task-Manager, Neu starten, Herunterfahren, Abbrechen (Alt+T/N/H, Esc).
- Neu starten/Herunterfahren rufen `ExitWindows` mit `EW_REBOOTSYSTEM`
  (43h, wie Windows 3.1) bzw. `EW_ATDOS_POWEROFF` (44h): alle oberen
  Fenster bekommen WM_QUERYENDSESSION (Notizen und Word fragen
  „Speichern?“); lehnt eines ab, bleibt alles, wie es ist (Meldung).
  Sonst endet die GUI und ruft danach `DosShutdown` (`ew_down`).
- Notausgang im Kernel: liest die GUI die Taste 3 s nicht (Win16-
  Programm in einer Schleife) oder kommt sie binnen 3 s zweimal, setzt
  der Kernel `reboot_count` – geordneter Neustart wie in Textsitzungen.
  Ein weiterer Druck nach mehr als 3 s, solange der Dialog da ist (auch
  verborgen, während die Programme fragen), startet ebenfalls sofort neu,
  wie der Dialog verspricht (`cad_key` in user2.c, 22.12.2026; vorher
  geschah nichts Sichtbares). In QEMU geprüft.
- SIG_SHUTDOWN (SHUTDOWN aus einer Textsitzung, Notausgang): GUI.EXE hat
  jetzt einen Signal-Handler (`gui_sig` in main.c; dafür merkt sich der
  Kernel CS/DS des Aufrufs von DosSetSigHandler, docs/KERNEL.md). Die
  Hauptschleife ruft DosShutdownHold und startet `TASKMGR.EXE /Q`: der
  fragt alle Programme; lehnt eines ab, fragt er „Erneut fragen (Ja) oder
  ohne Speichern beenden (Nein)?“ – der Kernel fährt ja schon herunter
  (`EW_ATDOS_FORCE` 45h: ohne Rückfrage). Startet TASKMGR nicht, endet die
  GUI sofort.
- MessageBox der GUI hat jetzt Kürzel wie Windows (&Ja, &Nein,
  &Wiederholen, &Ignorieren).

Geprüft in QEMU: Dialog, Esc; Neu starten mit ungespeichertem Text in
Notizen: „Speichern?“, Abbrechen -> „Ein Programm hat das Beenden
abgelehnt“, alles läuft weiter; ohne Ablehnung Neustart; `SHUTDOWN` aus
einer anderen Sitzung: Notizen fragt, Abbrechen -> Rückfrage, Ja fragt
erneut, Nein fährt herunter; zweimal Strg+Alt+Entf: Neustart, Platte
sauber (FAT-Bit gesetzt, nach hartem Abbruch nicht). 86Box asus386:
Dialog, Esc, Task-Manager danach, Neu starten -> Neustart, Oberfläche
kommt wieder; Herunterfahren -> sauberes Textbild mit „Der Rechner kann
jetzt ausgeschaltet werden“ (der Zeichensalat auf einem Bild beim Neu
starten war der Moment, in dem das VGA-BIOS die Karte neu aufsetzt).

## Systemsteuerung (CONTROL.EXE, 6.6, 03.12.2026)

Wunsch des Nutzers: eine eigene Systemsteuerung (die von Windows 3.1 darf
nicht mitgeliefert werden). `apps/task_control.c`, eigener Entwurf, FX-
Programm; Dateiname wie Windows, damit `WinExec("CONTROL.EXE")` aus
Windows-Programmen ankommt. Fenster mit Symbolen (`CP*.ICO`, mkicons.py),
Doppelklick, Eingabe oder Menü „Einstellungen“ öffnet einen Bereich:

| Bereich | Wirkung | Ablage |
|---|---|---|
| Farben | Schemata (auch eigene speichern und löschen), jedes Element einzeln mit Vorschau, Grundfarben und Rot/Grün/Blau, sofort (SetSysColors) | WIN.INI `[colors]` („R G B“), eigene Schemata CONTROL.INI `[color schemes]` wie Windows 3.1 |
| Desktop (6.7, mehr seit 6.8: „Ausbau 6.8“) | Hintergrundbild (BMP, Mitte/Kacheln), Muster mit Editor, Bildschirmschoner (Wartezeit, Test, Einrichten), Blinkrate der Schreibmarke | WIN.INI `[Desktop]` Wallpaper, TileWallpaper, Pattern; `[windows]` ScreenSaveTimeOut, ScreenSaveActive, CursorBlinkRate; SYSTEM.INI `[boot]` SCRNSAVE.EXE |
| Anzeige | Farben und Bildschirmbereich, sofort (ChangeDisplay), siehe unten | Registry wie NT: `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VESA\Device0`, `DefaultSettings.BitsPerPel`/`XResolution`/`YResolution` |
| Maus | Zeigergeschwindigkeit (6.7, sieben Stufen), Doppelklickgeschwindigkeit, Tasten tauschen | `[windows]` MouseSpeed, MouseThreshold1/2, DoubleClickSpeed, SwapMouseButtons |
| Tastatur | Verzögerung, Wiederholrate (FAPI KbdRate, gleich zu spüren, Feld zum Probieren) | `[windows]` KeyboardDelay 0–3, KeyboardSpeed 0–31 |
| Datum/Uhrzeit | DosSetDateTime, Eingabe im Format des Landes | – |
| Ländereinstellungen (6.7, vorher „Land“) | Land aus `apps/country.h`, dazu Datum, Uhrzeit, Zahlen, Währung, Listentrenner, Maße | WIN.INI `[intl]` (gilt sofort, WM_WININICHANGE); `COUNTRY=` in X:\CONFIG.SYS (gilt nach dem Neustart) |
| Anschlüsse (6.7) | COM1–COM4: Baud, Datenbits, Parität, Stoppbits, Protokoll | WIN.INI `[ports]` wie Windows 3.1 |
| Klang | wie Windows 3.1: Ereignisse und WAV-Dateien zuordnen, Test, „Systemklänge aktivieren“; dazu Gesamt, Digital, FM (AudMixer, sofort hörbar) – `docs/MULTIMEDIA.md` | `[sounds]`, `[windows]` Beep |
| Schriftarten | Liste mit Anzeigenamen wie Windows 3.1 („AT Sans Bold (TrueType)“, siehe unten): TrueType-Dateien in `\DOS\FONTS` und Einträge aus `[fonts]`; „Laden…“ startet COREFONT (im Fenster), Entfernen löscht die Datei bzw. nur den `[fonts]`-Schlüssel | WIN.INI `[fonts]` (nur lesen und Schlüssel entfernen) |
| Drucker | Standarddrucker, Anschluss je eingebautem Drucker (Laser-, Farbdrucker), „Als Standarddrucker“ | `[windows]` device=, `[devices]`, `[PrinterPorts]` wie Windows 3.1 |

GUI.EXE liest die Schlüssel beim Start (`win_ini` in gui/user.c; Namen im
fernen Segment, DGROUP ist voll) – dieselben, die MAIN.CPL von Windows 3.1
schreibt. Neue Kernaufrufe für FX-Programme: SetSysColors,
Set/GetDoubleClickTime, SwapMouseButton (native.txt, hinten angehängt).

Für WINHELP (12.12.2026) dazu GetCharWidth, SetDIBitsToDevice (Bild aus
fernem Speicher, `GuiSetDIBitsToDevice`) und GnHelpReq (Aufträge von
`WinHelp()` abholen), `docs/WINHELP.md`. Zum Drucken (14.12.2026)
CreateDC, StartDoc, StartPage, EndPage, EndDoc und StretchDIBits
(`GuiCreateDC(0, "", 0)` = Standarddrucker, `GuiStartDoc(dc, titel)`
baut DOCINFO im gemeinsamen Segment, `GuiStretchDIBits` wie
`GuiSetDIBitsToDevice` in Bändern); DeleteDC beendet wie bei Win16.
Für den Klang (17.12.2026) sndPlaySound (`GuiPlaySound`).

### Ausbau 6.7, Stufe 1 (23.12.2026)

Wunsch des Nutzers (mit einem Bild der Systemsteuerung von Windows 3.1:
„Wir brauchen da mehr“), drei Stufen freigegeben: 1. Bereiche von Windows,
2. „System“ und „Netzwerk“, 3. fremde `.CPL`. Stufe 1:

- **Aufteilung**: Farben, Desktop, Ländereinstellungen und Anschlüsse in
  `apps/ctl_win.c` (von task_control.c eingebunden). Statuszeile mit einer
  Erklärung zum gewählten Bereich. CONTROL.EXE hat 59.200 Byte, die Grenze
  für FX-Dateien ist 65.280 – Stufe 2 liegt deshalb in CTLSYS.EXE.
- **Desktop** in `gui/desk.c`: GUI.EXE zeichnet Bild und Muster selbst
  (`desk_paint`), auch für Win16 (SetDeskWallPaper, SetDeskPattern,
  SystemParametersInfo). BMP mit 1, 4, 8 und 24 Bit, OS/2-Kopf, kleine
  RLE-Bilder; geladen in Streifen bis 32 KB. Bilder mit mehr Farben als
  der Bildschirm werden gerastert (Bayer 4x4). Der Dialog nennt den
  Speicherbedarf; ohne Bild kostet der Desktop nichts.
- **Bildschirmschoner**: jedes Programm nach Windows-Art (`/s` zeigen,
  `/c` einrichten), Start über WM_SYSCOMMAND SC_SCREENSAVE an das aktive
  Fenster (es darf ablehnen). Mitgeliefert `ATSAVER.SCR`
  (`apps/task_atsaver.c`: Schwarz, Sterne, Linien, Laufschrift). Nur
  solange die GUI vorn ist.
- **Schreibmarke** blinkt jetzt (GetCaretBlinkTime/SetCaretBlinkTime);
  BeginPaint/EndPaint nehmen sie wie Windows weg.
- **Maus**: Beschleunigung im Kernel (`vio.c mou_scale`) nach den zwei
  Schwellen von Windows, FAPI MouShowPtr BX = 2 (`MOU_ACCEL`).
- **Anschlüsse**: OpenComm nimmt die Werte aus `[ports]`; bei der Vorgabe
  9600,n,8,1 gilt weiter, was MODE eingestellt hat.
- **Dialoge** geben den Fokus nach einem Fensterwechsel an das zuletzt
  benutzte Steuerelement zurück, nicht an das erste.
- **Schriftarten**: Puffer für lange Listen (12.000 Byte Namen).

Dabei gefunden (alter Fehler, auch in 6.6): nach Alt+Esc zur GUI zurück
stimmten mit 16 Farben die Farben neu gezeichneter Stellen nicht. Der
Kernel fand den Merker `fapi_gdir` nicht, weil Programmdaten im
Programmbereich (linear 1–2 GB) liegen, SCRATCH2 aber physische Adressen
nimmt. Jetzt über `sa_phys` (segpg.c); ist die Seite ausgelagert, bleiben
die Ports zu, und der erste Zugriff holt es nach (`vio_gdir_bg`).

### Ausbau 6.7, Stufe 2 (23.12.2026)

Bereiche „System“ und „Netzwerk“ in einem eigenen Programm `CTLSYS.EXE`
(`apps/task_ctlsys.c`, 25 KB, Diskette 6); CONTROL startet es mit
`SYSTEM` bzw. `NETZWERK`. Gemeinsame Hilfen in `apps/ctl_util.c`.

- **CONFIG.SYS ändern** (`apps/ctl_cfg.c`, auch für COUNTRY= in den
  Ländereinstellungen): nur die betroffene Zeile, der Rest bleibt Byte für
  Byte. Gibt es die Zeile noch nicht, kommt sie hinter ihr Beispiel
  (`REM SWAPPATH=…`), „Automatisch“ nimmt sie wieder heraus. Vorher
  `CONFIG.BAK`; über 16 KB (`CFG_MAX`) wird nichts geschrieben. Danach
  bietet der Dialog den Neustart an (ExitWindows, alle Programme werden
  gefragt).
- **System**: Auslagerungsdatei (Automatisch, Keine, eigene mit Laufwerk
  und Größe; angeboten werden nur Laufwerke, die der Kernel nimmt: feste
  Platten mit FAT und das Startlaufwerk), Platten-Cache (`CACHE=min,s,max`),
  Sprache der Programme (`SET LANG=`, `docs/MEHRSPRACHIG.md`), dazu der
  Zustand von jetzt. „Geräte-Manager...“ startet `DEVMGR.EXE` (24.12.2026,
  `docs/WERKZEUGE.md` „DEVMGR“). Auf 5.x ohne Sprache und Geräte-Manager, und „Keine“ ist dort die
  Vorgabe (keine SWAPPATH-Zeile).
- **Netzwerk**: Zustand je Karte (Verbindung, IPv4- und seit
  25.12.2026 auch alle IPv6-Adressen, Gateways, DNS), DHCP
  erneuern und freigeben. Adresse, DNS, Firewall und IPv6 stehen in der
  Zeile `DEVICE=TCPIP.SYS`; Schalter, die der Dialog nicht kennt, bleiben.
  Der Rechnername steht dort als `/HOST:`, dazu setzt ihn `HOSTNAME.EXE`
  sofort (und schreibt `\DOS\SYSTEM\HOSTNAME`); ist der Rechner in einer
  Domäne (`DOMAIN.KEY`), ist das Feld gesperrt. Ohne TCPIP.SYS Hinweis auf
  `SETUP /HW`.

Geprüft in QEMU: 4 MB ohne Netz (SWAPPATH, CACHE und LANG gesetzt, nach dem
Neustart wirksam, zurück auf Automatisch = CONFIG.SYS wie vorher), 16 MB mit
RTL8139 (feste Adresse, DNS und Name nach dem Neustart in IPCONFIG, zurück
auf DHCP, Freigeben und Erneuern), Land gewechselt.

### Ausbau 6.7, Stufe 3 (23.12.2026)

Fremde Module (`.CPL`, etwa Fax, oder ODBC aus Office) erscheinen als
weitere Symbole hinter den eigenen Bereichen, auch im Menü
„Einstellungen“. CONTROL ist ein FX-Programm und kann die Win16-DLL nicht
selbst laden; das macht der Helfer `CPLRUN.EXE` (`gui/cplrun.c`, 2 KB,
Diskette 6). Seite von CONTROL: `apps/ctl_cpl.c`.

- **Gesucht** wird nach `*.CPL` in `\DOS\SYSTEM` und in der CONTROL.INI
  unter `[MMCPL]` (`Name=Pfad`, wie Windows, auch `.DLL`: Office trägt
  dort `odbc=…\ODBCINST.DLL` ein). Der Sound-Mapper (MSACM.DRV, bei
  Windows über `[drivers]`) fehlt: MMSYSTEM lädt keine fremden Treiber. Unter `[don't load]` genannte
  Dateien fehlen, ebenso MAIN.CPL, SND.CPL und CPWIN386.CPL aus Windows
  (dafür gibt es eigene Bereiche).
- **Kosten**: ohne `.CPL` startet der Helfer nie. Sonst läuft er einmal je
  Datei und legt Namen, Erklärung und Symbolnummer in der CONTROL.INI ab
  (`[AT-DOS CPL]` Größe und Datum, `[CPL DATEI.CPL]` Bereiche), danach nur
  noch beim Öffnen eines Bereichs, bis der Dialog zu ist.
- **Schutz**: der Eintrag steht mit Anzahl 0 da, bevor das Modul geladen
  wird. Stürzt es dabei ab oder ist es ein Win32-Modul, bleibt es draußen,
  bis sich die Datei ändert. Ein Absturz trifft den Helfer, nicht die
  Systemsteuerung.
- **Ablauf** wie im SDK: INIT, GETCOUNT, NEWINQUIRE und INQUIRE, DBLCLK,
  STOP, EXIT. Besitzer der Dialoge ist ein unsichtbares Fenster an der
  Stelle der Systemsteuerung. Ein schon offener Bereich kommt nach vorn.
- **Grenzen**: 12 Dateien, 17 Bereiche (das Fenster wächst bis 5 x 6
  Symbole), die ersten 11 auch im Menü. Ein Symbol, das ein Modul nur zur
  Laufzeit liefert (`hIcon` ohne Nummer), wird durch das erste der Datei
  ersetzt.

Prüfmodul `\DEMO\CPLTEST.CPL` (`gui/demo/cpltest.c`, nur Platte). Geprüft
in QEMU damit (alte und neue Form, `[MMCPL]`, `[don't load]`, sieben
Module zugleich, zweites Öffnen, 4 MB), mit einem absichtlich abstürzenden
Modul und einem Win32-Modul, die beide draußen bleiben. ODBC aus Office 4.3c (4 und 16 MB): Symbol, Erklärung,
Dialog „Datenquellen“, Unterdialoge.

### Ausbau 6.8 (25.12.2026)

Vorlage ist die Systemsteuerung von Windows NT 3.51 (Bilder und Auswahl
des Nutzers): Domänenbeitritt, Schriftarten, Desktop, schlichte
Bildschirmschoner, Cursor, Konsole, Dienste, Geräte. Nur `main` (6.8) und
`5.x` (5.8, ohne Geräte); 6.7 und 5.7 bleiben, wie sie sind. „Server“
fehlt: AT-DOS gibt selbst keine Dateien frei, es gäbe nichts zu verwalten.

**Domäne** (Knopf in „Netzwerk“, `apps/task_ctlsys.c` `d_domain`):
Rechnername, Domäne, Konto mit Kennwort, wahlweise eine OU; Beitreten
bzw. Austreten.

- Die Arbeit machen `KINIT` und `DOMJOIN` (`docs/NETZWERK.md` „Domäne
  Stufe 2“), ihre letzte Meldung steht im Dialog. Das Kennwort bekommt
  KINIT über eine Pipe an der Standardeingabe, nie in der Befehlszeile;
  der Puffer wird danach genullt.
- Das Ticket liegt in einer eigenen Ablage (`KRB5CCNAME=%TEMP%\KRB5JOIN.DAT`,
  gilt nur für diese Programme) und wird mit `KDESTROY` gelöscht. Die
  Anmeldung des Benutzers bleibt davon unberührt.
- „Beim Start an der Domäne anmelden“ schaltet die Zeilen `IPCONFIG
  /WAIT:10` und `LOGON` der `AUTOEXEC.CMD` ein, nach dem Austreten wird
  `LOGON` wieder zur REM-Zeile (Sicherung `AUTOEXEC.BAK`).
- Der Rechner heißt danach wie sein Konto (`HOSTNAME.EXE`, `/HOST:`).
- Der DNS-Server muss die Domäne kennen, meist ist das der DC selbst.

Geprüft in QEMU gegen einen Samba-AD-DC (4.19): Beitreten, Neustart mit
Anmeldung, Austreten (Konto auf dem DC weg), falsches Kennwort,
unbekannte Domäne, englisch. Reine Programmlogik, kein 86Box.

**Desktop, Schriftarten, Cursor** stecken seitdem in einem eigenen
Programm `CTLDESK.EXE` (`apps/task_ctldesk.c` mit `ctl_desk.c`,
`ctl_font.c`, `ctl_cur.c`; Diskette 6), weil CONTROL.EXE auf dem 286 an der
Größengrenze lag. CONTROL startet es wie CTLSYS.

Desktop, neu:

| Schalter | WIN.INI | SystemParametersInfo | wirkt |
|---|---|---|---|
| Schnelle Alt+Tab-Umschaltung (Vorgabe an); aus: ohne Kasten, das Fenster kommt gleich nach vorn | `[windows]` CoolSwitch | 23h/24h | sofort |
| Fenster ausgefüllt ziehen (Vorgabe aus) | `[Desktop]` DragFullWindows | 26h/25h | sofort |
| Raster in Schritten zu 8 Punkten, 0 = aus | `[Desktop]` GridGranularity | 12h/13h | sofort |
| Rahmenbreite 1–20 (Vorgabe 3) | `[windows]` BorderWidth | 05h/06h | nach dem Neustart der GUI |
| Abstand der Symbole 72–512 (Vorgabe 76) | `[Desktop]` IconSpacing | 0Dh | sofort |
| Beschreibung umbrechen (Vorgabe an) | `[Desktop]` IconTitleWrap | 19h/1Ah | sofort |

- Alles in `gui/desk.c` (`dsk_*`). „Ausgefüllt“ verschiebt je Runde der
  Hauptschleife höchstens einmal (`drag_go`), egal wie viele
  Mausereignisse warten; Win16-Fenster wandern wie beim Loslassen über
  ihren Task. Raster (`dsk_snap`) gilt für Maus und Tastatur.
- Die Rahmenbreite gilt erst beim nächsten Start: im Betrieb müssten alle
  Win16-Fenster aus der Hauptschleife heraus neu gerechnet werden.
- **Bildschirmschoner** `ATSAVER.SCR`: die vier Arten stehen einzeln in der
  Liste – Laufzeile, Polygone, Schwarzer Schirm, Sternenfeld (eigene
  Entwürfe). Je Art einzustellen: Tempo, Zahl der Sterne, Text, Farbe und
  Lage der Laufzeile. Aufruf `/s n` bzw. `/c n` für eine bestimmte Art,
  Ablage CONTROL.INI `[Schoner.AT-DOS]`.
- **Kennwort** (`apps/savepw.c`): gesalzener SHA-256 in 64 Runden, das
  Kennwort selbst steht nirgends. Nach 30 s ohne Antwort läuft der Schoner
  weiter. Der Schutz gilt nur in der Oberfläche: Alt+Esc (andere Sitzung)
  und ein Neustart kommen daran vorbei – er hält Neugierige ab, mehr nicht.

Schriftarten: Muster in der gewählten Schrift, Erklärung (skalierbar oder
Rasterschrift), Größe der Datei. „TrueType...“: „TrueType-Schriften
verwenden“ (WIN.INI `[TrueType]` TTEnable, nach dem Neustart der GUI;
`FONTS.LST` bleibt dabei unberührt) und „Nur TrueType-Schriften anbieten“
(TTOnly: EnumFonts ohne Namen lässt Rasterschriften aus, sofort).

Cursor (`gui/cursor.c`): vier eingebaute Schemata (weiß, schwarz, je auch
doppelt so groß; WIN.INI `[Cursors]` Scheme), dazu je Zeiger eine eigene
einfarbige `.CUR`-Datei unter den Namen von NT (Arrow, IBeam, Wait …).
`SystemParametersInfo(57h)` liest neu und füllt die vorhandenen Zeiger an
Ort und Stelle, damit die Handles der Programme gültig bleiben. DrawIcon
zeichnet seitdem auch Mauszeiger.

Geprüft in QEMU: alle Schalter, Schoner mit richtigem und falschem
Kennwort, eigene Zeigerdatei, TrueType aus, englisch.

**Konsole** (`CTLSYS.EXE KONSOLE`, `apps/ctl_con.c`): Vorgaben für Fenster
mit Befehlszeile oder DOS-Programm. `CONHOST.EXE` liest sie beim Start aus
WIN.INI `[Conhost]`; offene Fenster bleiben, wie sie sind.

| Eintrag | Bedeutung |
|---|---|
| `FullScreen=1` | gleich im Vollbild beginnen |
| `Lines=43`, `50` | mehr Zeilen (Kernelaufruf `VW_LINES`), nur wenn das Fenster damit auf den Schirm passt (43 ab 1024×768, 50 ab 1280×1024) und mit VGA; sonst 25 |
| `TextColor=`, `BackColor=` | Farbe 0–15 statt Hellgrau auf Schwarz; Programme mit eigenen Farben behalten diese |
| `BlockCursor=1` | Block statt Strich |
| `AskClose=0` | Schließen ohne Rückfrage |

Eine Schriftgröße gibt es nicht zu wählen: Das Fenster kennt nur den
Zeichensatz 8×16.

**Dienste** (`CTLSYS.EXE DIENSTE`, `apps/ctl_svc.c`): Dienst ist, was die
CONFIG.SYS mit `RUN=` startet (auch als `REM RUN=NAME.EXE` abgeschaltet),
dazu die eigenen, soweit sie da sind: Zeitplan (AT), Druckwarteschlange,
NetBIOS, Registrierung, QEMU-Gastagent (nur 6.x).

- „Starten“ und „Beenden“ wirken gleich (`EXEC_DETACH`, `PROC_KILL`), der
  Zustand wird jede Sekunde nachgesehen. Endet ein Dienst sofort wieder,
  sagt es der Dialog. Die Registrierung lässt sich nicht beenden, die
  Oberfläche braucht sie.
- „Beim Systemstart starten“ setzt bzw. entfernt nur das `REM` vor der
  Zeile (Sicherung `CONFIG.BAK`), höchstens acht, wie der Kernel.
- Kernel: `RUN=`-Programme galten wie die Shell der ersten Sitzung als
  geschützt, auch der Task-Manager konnte sie nicht beenden. `proc_prot`
  nimmt losgelöste Tasks jetzt aus.

**MIDI-Mapper** (`CTLMIDI.EXE`, 26.12.2026): `docs/MULTIMEDIA.md` „Stufe 6“.

**Codecs** (`CTLCODEC.EXE`, 30.12.2026, 6.9): `docs/CODEC.md` „Fenster
„Codecs“ in der Systemsteuerung“.

**Geräte** ruft den Geräte-Manager `DEVMGR.EXE` auf (nur 6.x). Ab 17
Bereichen zeigt die Systemsteuerung fünf Symbole je Zeile.

Geprüft in QEMU: alle Schalter der Konsole (43 Zeilen mit 1024×768),
NetBIOS beenden und starten (mit Netz), AT ohne Aufträge, Umstellen der
CONFIG.SYS, Geräte-Manager, englisch.

### Diagnose (6.8, 25.12.2026)

`SYSINFO.EXE` ist seitdem ein Diagnoseprogramm nach dem Vorbild der
Windows-NT-Diagnose (Auswahl des Nutzers; eigene Texte und eigener
Entwurf). Der Dateiname bleibt, im Programm-Manager heißt der Eintrag bei
neuen Installationen „Diagnose“ (englisch „Diagnostics“).

- Zehn Seiten in zwei Reiterreihen (die Reihe der offenen Seite liegt
  vorn): Version, System, Anzeige, Laufwerke, Speicher, Treiber, Dienste,
  Ressourcen (IRQ, DMA, Ports, PCI), Umgebung, Netzwerk (Karten, Adressen,
  Firewall).
- „Eigenschaften“ (auch Eingabe oder Doppelklick) zeigt alle Angaben einer
  Zeile, „Aktualisieren“ (F5) liest neu, „Bericht“ schreibt alle Seiten als
  Textdatei und öffnet sie auf Wunsch in NOTEPAD. Strg+Tab blättert.
- Es wird nur gelesen; nichts lässt sich verstellen. Von selbst erneuern
  sich alle 2 s nur Version, Speicher, Dienste und Netzwerk, und nur
  geänderte Zeilen werden gezeichnet. Als Symbol ruht das Programm.
- Quellen: `DosSysInfo`, `DosMemInfo`, `DosDrvInfo`/`DosDrvDdi` (Art und
  Text aus `DRV_INFO`), `DosBusInfo` (`BUS_RES`, `BUS_PCI`), `DosNet`. Was
  jeder AT hat (Zeitgeber, Tastatur, DMA …), steht in `at[]`. Module ohne
  `DRV_INFO` (IFS, `V*.SYS`, TCPIP) erscheinen ohne Beschreibung; ein
  belegter IRQ ohne bekannten Besitzer heißt „belegt“.
- Die Liste der Dienste teilt sich SYSINFO mit der Systemsteuerung
  (`apps/svc_list.c`, aus `ctl_svc.c` herausgelöst; `CFG_RDONLY` und
  `CTL_NODLG` lassen in den gemeinsamen Quellen weg, was nur CTLSYS
  braucht).
- Speicherfehler (26.12.2026): `p_ecc` fragt `ECC.SYS` per `DosDevIOCtl`
  (`ECC_QUERY`, `struct fapi_ecc`) und zeigt berichtigte und nicht
  berichtigbare Fehler, Zeit und Adresse des letzten und die Zahl je
  Speicherbank. Kann der Chipsatz ECC, ist der Treiber aber nicht geladen,
  steht dort „nicht überwacht“; auf allen anderen Rechnern fehlt der
  Abschnitt (`docs/TREIBER.md` „ECC-Speicher“).
- SeaBIOS (QEMU, Proxmox) hat keine BIOS-Kennung im ROM, der Kernel findet
  dort eine Fehlermeldung; die Seite nennt dann „SeaBIOS“.

Geprüft in QEMU (alle Seiten deutsch und englisch, RTL8139 mit IPv6,
Bericht, Maus, Vollbild) und in 86Box (386DX/40, 4 MB, AHA-154xC, NE2000,
Sound Blaster 16: alle Seiten).

### Euro und vierstelliges Jahr (24.12.2026, Wunsch des Nutzers)

- **EUR** ist die Vorgabe für Deutschland und die übrigen Euro-Länder der
  Tabelle (`apps/country.h`, `[intl]` in gui/ini.c, OLE2NLS), nicht das
  Zeichen €: CP850 kennt es nicht, und den Schriften aus der Zeit von
  Windows 3.1 (auch denen von Office 4.3) fehlt es. Die Stellung des
  Symbols bleibt je Land wie bisher.
- **€** lässt sich mit AltGr+E eintragen (gilt in der ganzen Oberfläche,
  Zeichen 80h wie Windows-1252); die eingebaute 8x16-Schrift hat dafür
  ein Bild auf D5h. `AnsiToOem` macht daraus weiter „?“.
- „Stellung“ zeigt das eingetragene Symbol statt fest „DM“.
- „Jahrhundert“ ist in der Vorgabe und nach der Wahl eines Landes
  angekreuzt. Eine vorhandene WIN.INI mit eigenen Einträgen bleibt, wie
  sie ist.

Geprüft in QEMU (4 und 16 MB).

PROGMAN legt den Eintrag „Systemsteuerung“ in neuen Gruppen an (eine
vorhandene ATPROG.INI bekommt ihn nicht von selbst).

Schriftnamen (12.12.2026, vom Nutzer gemeldet: die Liste zeigte nur
Dateinamen): für jede `.TTF`/`.OTF` in `\DOS\FONTS` liest CONTROL die
Tabelle `name` der Datei – vollständiger Name (nameID 4), sonst Familie
(nameID 1); Microsoft/UTF-16BE vor Macintosh Roman, Deutsch (0407h) vor
Englisch (0409h) – und hängt „(TrueType)“ an (auch `.OTF`: GUI.EXE nimmt
nur OpenType mit TrueType-Umrissen). Ohne Namenstabelle bleibt der
Dateiname. Dazu kommen die Schlüssel aus WIN.INI `[fonts]` (dort steht
der Anzeigename schon, z. B. von Windows- oder Office-Setup eingetragen),
außer die Datei liegt schon in `\DOS\FONTS`. Liste sortiert (`LBS_SORT`),
`LB_SETITEMDATA` hält die Stelle von Dateiname bzw. Schlüssel; Entfernen
nennt beides. Geprüft in QEMU: AT-Schriften mit Namen, `[fonts]`-Einträge
dazu, doppelte Datei ausgeblendet, Schlüssel entfernt, Datei gelöscht.

Schema „Redmond“ (6.9, 30.12.2026, Wunsch des Nutzers wegen des Blaus der
Arbeitsfläche; Name von ihm): Farbwerte des Standardschemas von Windows 2000
(Desktop 58 110 165, Flächen 212 208 200, Titel 10 36 106). Dasselbe Blau
hat seitdem auch die Vorgabe „AT-DOS“ (`syscol[1]`, vorher Türkis); wer
schon Farben gespeichert hat (WIN.INI `[colors]`), behält sie. Dafür in
`gui/gdi.c`: in High und True Color stehen die sonst ungenutzten Nummern
251–253 für diese drei Farben (`c2k`), damit auch Rahmen, Knöpfe und
Desktop (`dc_rawfill`, `gfx_fill`) sie genau treffen; mit 256 Farben gilt
die nächste Farbe des Würfels (51 102 153). Mit 16 Farben wird 212 208 200
zu Hellgrau (die Regel von Windows 3.1 ergäbe Weiß) und das Blau zu glattem
Türkis – gerastert wäre es unruhig und auf dem 386 langsam; andere
Desktopfarben, die keine Grundfarbe sind, rastert `desk_paint`.

**Menüs und Dialoge folgen dem Schema** (6.9, 30.12.2026, Entscheidung des
Nutzers): Menüs nehmen COLOR_MENU/MENUTEXT/HIGHLIGHT/GRAYTEXT, Dialoge und
Meldungen COLOR_MENU als Grund (`ctl_def` und `face_br` in `gui/desk.c`,
WM_CTLCOLOR-Vorgabe in DefWindowProc). Bei „AT-DOS“ ist COLOR_MENU weiß,
dort sieht alles aus wie vorher und wie Windows 3.1. Ist der Grund farbig,
stehen Kästchen und Optionsfelder weiß und vertieft darauf. Eingabefelder
und Listen bleiben bei COLOR_WINDOW, Knöpfe nehmen COLOR_BTNTEXT.
`GetSysColorBrush` gibt feste Griffe je Farbe, `SetSysColors` färbt sie um
(`sysbr_upd`) – ein Programm darf sie behalten. Eigene Programme, die ihren
Grund selbst malen, holen die Farbe bei WM_CREATE und `WM_SYSCOLORCHANGE`
neu (`c_face` in DEVMGR, SYSINFO, DISKMAN, TASKMGR). Der Teil „Menü“ in
„Farben“ heißt deshalb „Menü und Dialoge“. Geprüft in QEMU mit 16 und 256
Farben und High Color, auch „Hoher Kontrast“, englisch und Minesweeper
(Win16); Win16-Testreihe (R_KRNL, R_USER, R_MSG, R_CTL, R_DLG, R_GDI,
R_TXT, R_MF, R_PAL, R_PRN, R_IPC, R_GAP) mit 0 ungeklärten Abweichungen.

Geprüft in QEMU: alle Dialoge, Schema „Ozean“ sofort und nach dem Neustart
der GUI, WIN.INI-Einträge, COUNTRY=043 an Stelle von COUNTRY=049, Datum
gesetzt. 86Box 386DX/40 mit 16 MB, ET4000/W32i und SB16: Tastatur
(Verzögerung und Rate per Tastatur gestellt, an die Tastatur geschickt,
WIN.INI KeyboardSpeed/KeyboardDelay), Klang (Gesamt 100 -> 94 %, MIXER
danach gleich), Warnton. Dabei gefunden: das SCROLLBAR-Steuerelement kannte
keine Tastatur – jetzt wie Windows (DLGC_WANTARROWS, Pfeile/Bild/Pos1/Ende
-> WM_xSCROLL ans Elternfenster).

## Zeichnen auf dem 386 (02.12.2026)

Vom Nutzer gemeldet (Video, 386DX in 86Box, 4 und 16 MB): Fenster „mal
da, mal nicht da“. Nachgestellt in 86Box (`n386m`, 386DX/40, GD5434):
(1) BitBlt rechnete jeden Punkt einzeln über alle Ebenen und Farbbits –
ein Symbol kostete eine Viertelsekunde. Jetzt ein schneller Weg ohne
Streckung (gdi.c `fast_row`): Ebenen byteweise, gängige Operationen direkt
(SRCCOPY, SRCAND, SRCINVERT, SRCPAINT …), Rest über die Minterme der
Operation; der allgemeine Weg bleibt für Streckung und Farbe -> einfarbig.
(2) „Programme“ zeichnete bei jedem Fokuswechsel und jeder Auswahl die
ganze Gruppe neu – jetzt nur die betroffenen Felder (`inv_item`).
(3) Systeminfo löschte alle 2 s das ganze Fenster – jetzt nur geänderte
Zeilen. (4) Die Ausgabe auf die Karte kopierte große Bereiche Ebene für
Ebene; auf langsamen ISA-Karten sah man lange falsche Farben. Jetzt in
Streifen zu 16 Zeilen, je Streifen alle Ebenen. Geprüft in 86Box
(386DX/40, vorher/nachher je 10 Bilder) und QEMU.
Danach (zweites Video des Nutzers, Build 1272: Gruppen flackerten beim
Verkleinern/Wiederherstellen weiter): (5) gdi_flush hält die Ausgabe
zurück, solange ein sichtbares Fenster auf WM_PAINT oder seinen Rahmen
wartet oder ein BeginPaint offen ist (`user_busy`, user.c), höchstens
0,5 s; der Mauszeiger bewegt sich weiter. Das fertige Bild erscheint so
auf einmal – das Schattenbild ist der zweite Puffer. Geprüft in 86Box
386DX/40 (Systeminfo erscheint in einem Bild statt Zeile für Zeile).
Danach (Nutzer, 386DX 4 MB, Build 1274: Symbole im Programm-Manager
flackern noch): gemessen dauerte das Neuzeichnen einer Gruppe 0,2–0,7 s
(in QEMU 0–10 ms), also länger als die halbe Sekunde. Profil in 86Box
(Stichproben von CS:EIP, nur in der lokalen 86Box-Kopie): drei Viertel
der Zeit in `span` und `fmemcpy`. (6) fmemcpy/fmemset waren Byte-
schleifen in C – jetzt REP MOVSW/STOSW (main.c `fm_cpy`/`fm_set`).
(7) Rechtecke wurden Zeile für Zeile über span gefüllt; von ~72.000
Aufrufen waren 66.000 nur 1–8 Punkte breit (senkrechte Rahmen- und
3D-Kanten). `rfill` legt Maske und Ebene einmal fest und läuft dann nur
die Zeilen ab, die Mitte am Stück. Bild punktgenau gleich (QEMU 16 und
256 Farben), Rechenzeit der Oberfläche im Messfenster 8.599 -> 3.220
Stichproben; „Nebeneinander“ mit zwei Gruppen auf dem 386 mit 4 MB nach
~0,75 s statt ~2 s fertig. Eine zum Test eingebaute Schnellspur für
Aufrufe der FX-Programme (gleich den nächsten Aufruf annehmen) brachte
nichts und ist wieder draußen.

## Tempo gegen Windows 3.1 (02.12.2026)

Vom Nutzer: „DOS/Windows 3.1 läuft auf dem 386er definitiv flüssiger“; er
hat sein 386-Abbild mit MS-DOS 6.22, QEMM und Windows 3.1 als Bezug
geschickt (nur zum Testen, nicht im Repository). Messplatz in 86Box mit
seiner Konfiguration (asus386, 386DX/40, 16 MB, ET4000/W32i, AHA-1542C):
dieselben Abläufe in beiden Systemen (Menü, Datei → Ausführen, Uhr,
Rechner, Editor/Notizen mit Tippen, Schließen), Bildfolge alle ~50 ms,
gemessen bis zum fertigen Bild; dazu Stichproben von CS:EIP, LDT und CR3
(lokale 86Box-Kopie). Befund: meist keine Wartezeit, sondern Rechenzeit
in GUI.EXE und im Scheduler. Behoben:

1. `user_paint_pending` lief bei jeder Runde der Hauptschleife (jedem
   Fernaufruf) über alle je vergebenen Z-Ränge × 64 Fenster – `zmax`
   wächst mit jedem Anlegen/Aktivieren und wird nie kleiner. Jetzt je
   Durchgang das unterste wartende Fenster; dazu `pend_any`: ohne
   ungültiges Fenster keine Suche (auch `paint_win`, `user_busy`).
2. Scheduler (kernel.c): `sched_in`, `any_in_op`, `others_in_op`,
   `kill_pending`, `proc_run`, `pin_op` liefen bei jedem Taskwechsel über
   alle 96 Plätze (`NTASK`), die Auswahl mit Division je Platz. Jetzt bis
   `task_top` (höchster je vergebener Platz + 1, `free_slot`), vertagtes
   Beenden nur mit `kill_any`. Kernelanteil beim Neuzeichnen etwa halbiert.
3. Ungültig machen: `invalidate` mit Löschen und `BeginPaint` erklärten
   *alle* Kinder ganz für ungültig, nicht nur die im Bereich
   (`inval_kids`); Rahmen werden nur im aufgedeckten Teil neu gezeichnet
   (`nc_part`, `ncsub`/`ncr`); `EnableWindow` zeichnet Hauptfenster nicht
   mehr neu (wie Windows – ein modaler Dialog zeichnete so sein
   Elternfenster zweimal); ein Fenster, das nach vorn kommt oder sich
   bewegt, zeichnet nur sich selbst (`self_new`), nicht alles unter
   seiner neuen Lage. Menü schließen füllte 514.000 Punkte (der
   Bildschirm hat 307.200), jetzt 35.000; Ausführen-Dialog auf und zu
   685.000 -> 158.000.
4. Hintergrund unter Aufklappmenüs wird beim ersten Zeichnen gesichert und
   beim Schließen zurückkopiert (wie CS_SAVEBITS; gdi.c `gdi_save`,
   user.c `sb_take`/`sb_touch`); zeichnet oder ändert sich darunter
   etwas, gilt die Sicherung nicht mehr.
5. Zeichnen: `rgb2c` mit Zwischenspeicher (32 Farben), `glyph` Ebene für
   Ebene mit einmal verschobenen Zeilen, `rfill` mit Maschinencode für
   Spalten (OR/AND) und Rechtecke (REP STOSB), `fast_row` richtet die
   Quellzeile einmal je Ebene aus (eigenes Segment `rb_sel`, DGROUP von
   GUI.EXE ist voll: 192 Byte frei).

Dabei zutage gekommen (vorher vom vielen Neuzeichnen verdeckt): beim
Aktivieren eines anderen Fensters bekam das alte Fokusfenster kein
WM_KILLFOCUS (die Schreibmarke blieb stehen), Titel der MDI-Kinder
wechselten nicht auf inaktiv, und eine Bildlaufleiste zeigte ihren neuen
Bereich erst beim nächsten ganzen Neuzeichnen.

Gemessen (Zeit bis zum fertigen Bild; Streuung zwischen Läufen ±0,1 s):

| Ablauf | vorher | nachher | Win 3.1 |
|---|---|---|---|
| Menü öffnen | 0,29 s | 0,17 s | 0,08 s |
| Menü schließen | 0,97 s | sofort | sofort |
| Datei → Ausführen | 1,53 s | 0,45 s | 0,20 s |
| Rechner starten | 3,55 s | 1,2 s | 0,76 s |
| Rechner: Eingabe | 1,0 s | 0,5 s | 0,51 s |
| Rechner schließen | 1,8 s | 0,66 s | 0,13 s |
| Notizen starten | 1,64 s | 0,67 s | 0,61 s |
| Notizen schließen | 1,37 s | 0,17 s | 0,08 s |

Nachgezogen für die Freigabe von 6.5 (03.12.2026, Wunsch des Nutzers:
Programmstart und Schließen): `DestroyWindow` deckt beim Zerstören der
Kinder nichts mehr einzeln auf (das Elternfenster deckt sein ganzes
Rechteck ohnehin auf; vorher wurde jedes Steuerelement des Rechners
einzeln neu gezeichnet), Zeitgeber nur bis zum höchsten belegten Platz
(`tm_hi`), `rgb2c` erkennt die 16 Grundfarben ohne Rechnung, Textausgabe
zeichnet je Ausschnitt nur die Zeichen, die hineinragen, Symbole
(`DrawIcon`) über `gdi_icon` in einem Durchgang (Maske und vier Ebenen
je Zeile einmal ausgerichtet) statt zwei BitBlt. Gemessen gegen den
Stand davor (gleicher Messplatz, je ein Lauf, ±0,1 s): Uhr schließen
0,99 -> 0,39 s, Rechner schließen 0,67 -> 0,51 s, Notizen starten 0,78
-> 0,71 s, Notizen schließen 0,22 -> 0,20 s, Rechner starten gleich
(1,37/1,45 s, in der Streuung). Belegte Stichproben beim Schließen des
Rechners 1.470 -> 902. Übrig beim Schließen: `glyph`, `rfill`,
Symbole – also das Zeichnen selbst über das Schattenbild; das ist der
Umbau für 6.6.

Bild punktgenau wie vorher (QEMU, Abfolge mit Rechner, Notizen, Dateien,
Systeminfo, Fenster anordnen; Cirrus; Windows-3.1-Programme), bis auf die
drei behobenen Fehler. Offen: Laden eines Programms (~0,25 s), Neuzeichnen
nach dem Schließen (Symbole über BitBlt), 4 Ebenen im Schattenbild statt
Latches der Karte.

Nachtrag 22.12.2026 (6.7 und 5.x, `docs/OPTIMIERUNG.md` B13): Text
zeichnet `text_run` (`gui/gdi.c`) für alle Wege – bei 16 Farben direkt
entsteht die ganze Zeile erst im Speicher (`tx_put`, Puffer hinter `W78_OFF`
in `rb_sel`) und geht dann Zeile für Zeile auf die Karte, bei 256 Farben
über die Vierertabelle `g8t`. BitBlt vom Bildschirm auf den Bildschirm
läuft mit SRCCOPY immer über `gdi_move`. `srv_idle(ran)` wartet nur, wenn
im Umlauf kein Programm lief, und einmal je Sekunde trotzdem (Platten-Cache
im Leerlauf). Messung 286 gegen Windows 3.1: `docs/VERSIONEN.md` auf `5.x`.

## Direkt in den Bildspeicher (6.6, 03.12.2026)

Auftrag des Nutzers („direkt mit dem großen Umbau der 6.6 weitermachen“):
mit 16 Farben zeichnet die GUI ohne Schattenbild direkt in den Bild-
speicher, wie der VGA-Treiber von Windows 3.1. Das Profil vorher (86Box,
Rechner schließen) zeigte: das Kopieren auf die Karte war klein, teuer
war das Zeichnen ins Schattenbild – jede Ebene einzeln (`glyph`, `rfill`,
Symbole).

Kernel (`kernel/vgagfx.c`, FAPI `VioSetPlane(VIOPL_DIRECT)` = `VioDirect`,
`struct fapi_gdir` in `include/fapi_abi.h`):

- Solange die Sitzung vorn ist, gibt die I/O-Bitmap des Tasks 3C4h/3C5h
  und 3CEh/3CFh frei, der Selektor aus VioGetPhysBuf reicht über die
  ganzen 64 KB je Ebene (`gdir_ports`, `gfx_alias`).
- Wegschalten (`gfx_out`): Ports zu, Lesemodus 0, dann wie bisher das
  Bild sichern. Steht im Merker des Programms `busy` (mitten in einer
  Zeichenoperation), setzt der Kernel beim Zurückholen `lost` – die GUI
  zeichnet dann alles neu (`user_repaint_all`). `gen` zählt jedes
  Zurückholen (Register und alles hinter dem Bild gelten nicht mehr).
- Hinten: der erste Portzugriff löst #GP aus; `dpmi_trap` lässt den Task
  warten, bis die Sitzung vorn ist (`vio_gdir_bg`), dann läuft der Befehl
  noch einmal. So startet die GUI auch hinter einer anderen Sitzung.
- Ältere Kernel lehnen VIOPL_DIRECT ab, die GUI nimmt dann das
  Schattenbild; `SET GUIDIRECT=0` erzwingt es.

GUI (`gui/gdi.c`):

- Grundform `plsel(p)`: Read Map und Map Mask auf dieselbe Ebene,
  Schreibmodus 0 ohne Set/Reset, Bitmaske FFh – dann verhält sich der
  Bildspeicher wie eine Ebene im Speicher, und alle Ebenen-Routinen
  (Punkte, BitBlt, Symbole, Menü-Sicherung) laufen unverändert, `tb[p]`
  zeigt für den Bildschirm auf den Bildspeicher. Register merkt sich die
  GUI (`vdef`, `cpl`), ein OUT nur bei Änderung.
- Schnelle Wege: Rechtecke (`dfill`) über Set/Reset – ein Schreibzugriff
  für alle vier Ebenen, Randbytes und XOR über die Latches (`XCHG` liest
  und schreibt in einem Befehl); Zeichen (`dglyph`) deckend mit Set/Reset
  für Ebenen, in denen Vorder- und Hintergrund gleich sind, sonst Zeichen-
  bits bzw. umgekehrte – meist ein Zugriff je Zeile; durchsichtig und
  TrueType (`bits_draw`) über Schreibmodus 3. BitBlt liest das Ziel nur,
  wo die Rasteroperation es braucht.
- Zeiger: die GUI sichert den Hintergrund (3 Byte × 16 Zeilen je Ebene)
  und nimmt den Zeiger vor jedem Zeichnen in seinem Bereich weg (`dbeg`);
  `gdi_flush` zeichnet ihn wieder.
- Das Schattenbild (150 KB) wird nicht mehr angelegt.
- Watcom lässt `(void)*(volatile …)` weg – das Lesen für die Latches
  steht als Maschinenbefehl da (`latch`).

Geprüft: QEMU – die 16 Bilder des Regressionslaufs pixelgleich mit dem
Schattenbild, Sitzungswechsel CMD ↔ GUI, GUI startet hinter CMD; 86Box
asus386 (386DX/40, ET4000/W32i, 16 Farben):

| Ablauf | Schattenbild (6.5) | direkt | + Symbole/Zeiger | Win 3.1 |
|---|---|---|---|---|
| Menü öffnen | 0,17 s | 0,08 s | 0,08 s | 0,08 s |
| Datei → Ausführen | 0,45 s | 0,24 s | 0,24 s | 0,20 s |
| Rechner starten | 1,2–1,45 s | 1,18 s | 0,92 s (danach 0,48–0,56 s) | 0,76 s |
| Rechner schließen | 0,51 s | 0,44 s | 0,32 s (danach 0,15–0,17 s) | 0,13 s |
| Notizen starten | 0,71 s | 0,75 s | 0,56 s (danach 0,36–0,40 s) | 0,61 s |
| Notizen schließen | 0,20 s | 0,13 s | 0,08 s | 0,08 s |
| erste Änderung im Bild | 0,4–0,9 s | ~0,1 s | ~0,1 s | – |

Zweiter Schritt (03.12.2026, Profil in 86Box: nach dem Direktzeichnen
waren Symbole – `ic_align`, `gdi_icon` – und der Zeiger die größten
Posten):

- Symbole: ausgerichtete Masken und Farbebenen in einem Zwischenspeicher
  (`icc_get`, 24 Einträge, 46 KB in einem eigenen Segment, erst beim
  ersten Symbol), Schlüssel Bitmaps + Versatz `x & 7`; ungültig, sobald
  irgendeine Bitmap beschrieben wird (`bmgen`: bm_new, bm_setbits, jede
  Bitmap als Ziel). Danach Ebene für Ebene geschrieben (4 Ebenenwechsel
  statt 4 je Zeile). Ausrichten selbst in Maschinensprache (`ic_sh`), der
  Rand (Symbol nicht auf Bytegrenze) über einen gepolsterten Puffer statt
  Byte für Byte mit Prüfungen.
- Zeiger: Masken einmal statt je Ebene, ohne 32-Bit-Schiebungen.
- `user_paint_pending`: wartende Rahmen einmal gesammelt und nach Rang
  sortiert (vorher eine Suche über alle 64 Plätze je Fenster), derselbe
  Durchgang merkt je Task, wer noch WM_PAINT braucht (`pend_pt`) –
  `paint_win` sucht nur noch bei gesetztem Bit. Kernel: der Scheduler
  prüft `any_in_op` nur, wenn ein vertagtes Beenden ansteht (`kill_any`).
  In 86Box ohne messbaren Unterschied (Streuung ±0,05 s), im Profil
  weniger Suchen.

Warten beim Schließen untersucht (03.12.2026): eine Zeitspur im GUI.LOG
(Taste, Fernaufrufe, DestroyWindow, Programmende, Füllflächen, Symbole –
vorübergehend, nicht eingecheckt) zeigt kein Warten auf den Takt: Rechner
ist 10 ms nach der Taste zerstört, nach 60–80 ms beendet, danach zeichnet
die Shell drei Fenster neu (Hintergrund 2 × 32.000 Bildpunkte, Symbole);
fertig nach 90–280 ms Gastzeit je Lauf. 86Box läuft dabei nur mit etwa
einem Drittel der Echtzeit – die scheinbare Leerlaufphase im Profil war
die Verschiebung zwischen Gastzeit und Uhr. Im Zeitraum mit Zeichnen
rechnet zu ~70 % die GUI selbst, ~30 % der Kernel (FAPI-Aufrufe, Wechsel
zwischen GUI und Programm). Der Abstand zu Windows 3.1 ist also Rechen-
arbeit beim Zeichnen, kein Warten; Messwerte von „Rechner schließen“
streuen in 86Box zwischen 0,08 und 0,5 s.

`WS_CLIPCHILDREN` (03.12.2026): `clip_window` zieht bei diesem Stil die
sichtbaren Kinder ab (Rahmen und MDI-Client der Shell setzen ihn; vorher
füllten Rahmen, MDI-Client und Gruppe denselben Hintergrund übereinander).
Wird die Clipliste zu lang (NCLIP 24), bleibt der alte Bereich. QEMU
pixelgleich; Rechenarbeit im Gast (Profilproben im Zeitraum mit
Zeichnen, 86Box asus386): Rechner schließen 681 -> 656, Uhr schließen
713 -> 724 – im Rahmen der Streuung. Das Neuzeichnen ist schon auf den
freigewordenen Bereich beschnitten (`expose`/`inval_kids` mit Rechteck,
Symbole und Text nur im Clip); das doppelte Füllen kostete wenig, weil
`dfill` mit Set/Reset billig ist.

Rollen über die Latches (03.12.2026): `gdi_scroll` (gui/gdi.c) verschiebt
einen Bildschirmbereich senkrecht – volle Bytes im Schreibmodus 1 mit
`rep movsb` (ein Lese- und ein Schreibzugriff je Byte für alle vier
Ebenen), Randbytes Ebene für Ebene; nur beim Direktzeichnen, sonst 0.
`win_scroll` (gui/user.c) nimmt es nur, wenn der Bereich ganz sichtbar
ist, nichts aussteht (der ungültige Bereich müsste sonst mitwandern) und
keine Kinder darin liegen, und macht dann nur den frei gewordenen Streifen
ungültig; sonst zeichnet der Aufrufer alles neu. Benutzer: `ScrollWindow`
(ohne Clip, nur senkrecht) und EDIT (`update`: Rollen und Bewegen der
Schreibmarke – Bits verschieben, dazu nur die Zeilen der alten und neuen
Marke; Text geändert, Markierung sichtbar oder waagerecht gerollt: alles
neu; `paint` zeichnet nur Zeilen im ungültigen Bereich; Stand des
letzten Bildes in `ptop`/`pln`/`pfl`). Dabei: `BeginPaint` macht bei
`WS_CLIPCHILDREN` die Kinder nicht mehr ungültig. Geprüft: QEMU –
Notizen mit 120 Zeilen (Bild ab/auf, Pfeile am Rand, Strg+Ende/Pos1)
pixelgleich mit dem Schattenbild (`GUIDIRECT=0`, dort alles neu), die 16
Regressionsbilder gleich; 86Box asus386 – Endbilder alt gegen neu gleich,
eine Zeile rollen (Pfeil am unteren Rand) 0,33–0,44 s -> 0,1 s (= Tasten-
latenz der Messung), Bild ab/auf unverändert ~0,4 s (fast alles neu).

Waagerecht (03.12.2026): `gdi_scroll(x0, y0, x1, y1, dx, dy)` nimmt auch
dx in Vielfachen von 8 (ganze Bytes); in der Zeile überlappen Quelle und
Ziel, daher bei Bewegung nach rechts erst das rechte Randbyte, dann die
Mitte rückwärts (`std; rep movsb`), zuletzt das linke Randbyte – nach
links umgekehrt. `win_scroll(h, dx, dy, …)` (eines von beiden),
`ScrollWindow` nimmt beide Richtungen, EDIT verschiebt beim waagerechten
Rollen nur die Zeichenspalten (WM_HSCROLL und Schreibmarke über den
Rand). Geprüft: QEMU – Notizen mit 150 Zeichen langen Zeilen (Ende,
Pos1, Pfeil rechts über den Rand, danach Pfeil/Bild ab) pixelgleich mit
dem Schattenbild, Regression gleich; 86Box asus386 – Endbilder alt gegen
neu gleich, 8 × Pfeil rechts am Rand 1,28–1,38 s -> 1,0–1,17 s (Tippen
allein ~0,5 s).

Listen (LISTBOX, gui/dlg.c `lb_upd`) ebenso: einspaltig mit Einzel-
auswahl Bits verschieben, dazu altes und neues Caret; mehrspaltig,
Mehrfachauswahl oder Ausstehendes: alles neu; `WM_PAINT` zeichnet bzw.
schickt WM_DRAWITEM nur für Einträge im ungültigen Bereich. Stand des
letzten Bildes im Segment der Liste (`LBPS`, vor den Texten; DGROUP von
GUI.EXE hat 16 Byte frei). Geprüft: QEMU – Öffnen-Dialog mit \DOS\*.*
(Pfeile, Bild ab/auf, Pos1/Ende) pixelgleich mit dem Schattenbild und dem
alten Stand; 86Box asus386 – Endbilder alt gegen neu gleich, die kleine
Liste des Dialogs war schon vorher schneller fertig als die Messung
auflöst. Dabei behoben (älter): ohne Auswahl sprang Pfeil runter in einer Liste
auf den letzten Eintrag – `long c = cur == 0xFFFF ? -1 : cur` hat den Typ
`unsigned` (-1 wird 65535), +1 lag hinter dem Ende und wurde gekappt.
Lehre: im Bedingungsausdruck mit `unsigned`-Zweig `-1L`/`(long)`
schreiben.

Platz in DGROUP von GUI.EXE (03.12.2026; vorher 16 Byte frei): der
Umbruchpuffer von MessageBox (`mb_wrap`, 1 KB) und die Namen aus
RegisterWindowMessage (512 Byte) liegen in Segmenten, die erst beim
ersten Gebrauch entstehen – danach 1.536 Byte frei. Größte verbleibende
Posten: Fenstertabelle `ww` (10,6 KB), DC-Tabelle `dcv` (6 KB). QEMU:
Regression und Öffnen-Dialog gleich.

Programmstart (03.12.2026; Zeitspur im GUI.LOG, vorübergehend): Rechner
starten kostete in Gastzeit ~610 ms – Enter bis WinExec 60 ms, WinExec
bis DosExecPgm 60 ms, DosExecPgm 40 ms, Fenster anlegen ~190 ms,
Zeichnen ~200 ms. Gefunden: (1) WinExec gab ein FX-Programm ohne Pfad
erst dem Win16-Lader (scheiterte), dann fx_start (scheiterte), dann der
Suche – und dort wieder dem Win16-Lader; jeder Fehlschlag schrieb ins
GUI.LOG (Datei öffnen, anhängen, schließen). Jetzt: erst `path_find`,
dann am Kopf erkennen (`fx_kind`), FX gleich starten; ebenso beim Start
der Shell. „FX gestartet“, „Kunde verbunden/weg“ nur noch mit
`GUITRACE`. (2) Beim Zeichnen holte das Programm jedes WM_PAINT seiner
30 Knöpfe über GetMessage und gab es per DispatchMessage zurück – zwei
Umläufe über die Warteschlangen je Knopf. GetMessage eines FX-Programms
zeichnet Fenster mit einer Prozedur der Oberfläche jetzt gleich selbst
(Unterklassen des Programms und Win16-Programme wie bisher). Danach
~390 ms Gastzeit; 86Box asus386 (zwei Läufe ohne Spur): Rechner
starten 0,96 -> 0,74/0,79 s (Win 3.1 0,76 s), Notizen starten 0,56 ->
0,52/0,57 s (0,61 s), Rechner schließen 0,22 s (0,13 s). QEMU:
Regression gleich, HELLOW (Win16) über Ausführen wie vorher.

Fenster im Bündel (03.12.2026): `GuiCreateChild` (apps/atgui.c) legt
ein Kindfenster über dieselbe Kernfunktion CreateWindowEx an, aber im
Bündel ohne Rückgabe – der Rechner legt seine 30 Knöpfe so in ein bis
zwei Umläufen statt 30 an (das Handle holt GuiGetDlgItem bei Bedarf).
86Box asus386: Rechner starten 0,74–0,79 -> 0,66 s (Win 3.1 0,76 s);
QEMU: Regression gleich.

Schließen und Schreib-Cache (03.12.2026): die Zeitspur zeigte beim
Neuzeichnen der Shell nach „Rechner schließen“ (a) je Symbol einen
Fernaufruf GetClientRect/GetFocus/GetSysColor, der das Zeichenbündel
leerte – `grp_paint` holt sie jetzt einmal und zeichnet nur Symbole im
ungültigen Bereich (14 -> 5 Bündel); (b) im Profil ~40 ms
`bc_flush_some`/`bc_e` im Zusammenhang der GUI: der Plattencache suchte
bei wenigen verzögert geschriebenen Blöcken in einem FAPI-Aufruf über
alle Einträge (8 MB = 4.096). Jetzt höchstens 256 je Aufruf, Zähler über
Aufrufe hinweg (`bc_fmiss`), erst eine ganze Runde ohne Fund heißt
„nichts geändert“. Geprüft: QEMU XCOPY \DOS + Kopie + SHUTDOWN, fsck
sauber, Inhalte gleich; 86Box asus386 (AHA-154x) ebenso; GUI-Regression
gleich. 86Box asus386, zwei Läufe: Rechner starten 0,61–0,66 -> 0,48–
0,56 s, schließen 0,21 -> 0,15–0,17 s, Notizen starten 0,36–0,40 s,
Uhr schließen 0,21–0,51 s (vorher ~0,5 s).

Sitzungswechsel in 86Box geprüft (asus386, GUI per START neben CMD):
Rechner offen, Alt+Esc zu CMD, VER, zurück – Bild pixelgleich wie vorher;
Notizen starten und 0,4 s danach mitten im Zeichnen wegschalten, zurück
– Fenster vollständig (`lost` -> alles neu), zweiter Wechsel pixelgleich.

Übrig beim Schließen: Rechtecke und Zeichen (`dfill`, `dglyph`) und der
Weg über den Kernel; die Zeit bis zum ersten Bild hängt am Ende des
Programms, nicht an der GUI.

Offen: Programmstart (Laden, Server) und Schließen des Rechners (Symbole
und Neuzeichnen darunter) bleiben hinter Windows; Symbole mit den
Latches. (BitBlt Bildschirm → Bildschirm, ScrollWindow und ScrollDC
über `gdi_move`: erledigt, siehe „Stufe 2“.)

### Stufe 2: Latch-Kopien (6.6, 09.12.2026)

Im Modus 12h liegt hinter dem sichtbaren Bild (ab `SCR_H * 80`) gut
26 KB je Ebene frei. Schreibmodus 1 (`GCW(5,1)`, alle Ebenen) kopiert
mit einem Lesen und einem Schreiben je Byte alle vier Ebenen über die
Latches – `vmovs`/`vmovsb` (rep movsb, rückwärts mit std). Danach
`vdef = 0; cpl = -1`, damit der nächste Zeichenweg die Register neu setzt.

- **Menü-Sicherung** (`gdi_save`, `sv_vram`): der Hintergrund eines
  aufgeklappten Menüs geht nicht mehr in ein Segment (vier Ebenen über
  die Ports lesen), sondern in den freien Bildspeicher; zurück ebenso.
  Rückgabe `SV_VRAM` statt eines Selektors, `gdi_unsave` gibt nur echte
  Segmente frei. Nach einem Sitzungswechsel ist der Bereich ungültig
  (`gd.gen` geändert) – dann `expose` wie bisher.
- **Fenster verschieben** (`gdi_move`, `move_bits` in user.c): wie
  SetWindowPos unter Windows wird der Inhalt im Bildspeicher verschoben
  statt neu gezeichnet – nur für oberste Fenster, über denen an alter
  und neuer Stelle nichts liegt, ohne offenes Menü und ohne ausstehendes
  Zeichnen im Baum (`pend_tree`). Bei `dx` durch 8 teilbar kopieren die
  Latches die Mitte, die Randbytes gehen je Ebene mit Maske; sonst je
  Ebene und Zeile über einen Puffer mit Schieben. Zeilen von unten nach
  oben, wenn das Ziel tiefer liegt (Überlappung). Freigelegt wird nur
  alt minus neu (bis zu vier Streifen).
- Nebenbei behoben (alt, auch im Schattenbild): Verschieben mit der
  Maus ließ Rahmen und Menü ungezeichnet, ein zweites Ziehen ging nicht
  – `calc_client` aus der Hauptschleife stellte WM_NCCALCSIZE nur ein
  (`send_msg` mit `cur_task < 0`), der Clientbereich war dann das ganze
  Fenster und der Treffertest meldete die Titelleiste als Client. Jetzt
  rechnet die GUI dort selbst (`nc_calc`), reines Verschieben schiebt
  `cr` nur mit.

Geprüft: QEMU Menüs pixelgleich zu GUIDIRECT=0, Menü offen + Sitzungs-
wechsel + Esc richtig, Verschieben per Tastatur und mit der Maus (dx
−13, +27, −5) pixelgleich zum Neuzeichnen, W16TEST 96 OK. 86Box asus386
(ET4000/W32i), alt/neu nacheinander: Rechner per Tastatur dreimal
verschieben 0,43/0,66/0,52 -> 0,22/0,34/0,31 s, Endbild pixelgleich;
Menü schließen 0,09–0,10 s beide (bei dieser Menügröße nicht messbar
schneller); Rechner starten 0,92 -> 0,86 s.

**Bildlauf und BitBlt vom Bildschirm (09.12.2026, Rest von Stufe 2):**

- `win_scroll` (user.c, hinter ScrollWindow/ScrollWindowEx) nimmt jetzt
  jedes dx/dy: Byte-Vielfaches oder nur senkrecht wie bisher über
  `gdi_scroll`, sonst `gdi_move` mit der Quelle `s` minus Verschiebung.
  Ungültig werden nur die frei gewordenen Streifen (bis zu zwei);
  ScrollWindowEx meldet ihre Hülle (`ws_upd`) in `rgn`/`upd` statt des
  ganzen Ausschnitts.
- **ScrollDC** verschob bisher keine Bits und meldete alles (Excel
  zeichnete nach jedem Blättern die ganze Tabelle). Jetzt
  `gdi_dcscroll` (gdi.c): Bildschirm-DC in MM_TEXT, ein sichtbares
  Clip-Rechteck, Quelle (`scr`) und Ziel (`scr` ∩ `clip`) ganz darin –
  dann `gdi_move` für das, was aus der Quelle ins Ziel fällt, gemeldet
  wird nur der Rest (Streifen bzw. bei dx und dy die Hülle). Sonst wie
  bisher alles.
- **BitBlt Bildschirm → Bildschirm** mit SRCCOPY ohne Streckung
  (schneller Weg in `blt_i`): je Clip-Rechteck `gdi_move`, also über
  die Latches bzw. den Schiebepuffer und in der richtigen Reihenfolge
  bei Überlappung (der alte Weg las Zeile für Zeile von oben und konnte
  bei Ziel unterhalb der Quelle schon Überschriebenes lesen). Mehrere
  Clip-Rechtecke nur bei getrennter Quelle und Ziel.

Geprüft: W16TEST mit neuer Prüfung `t_scroll` (Muster zeichnen, Block
64×48 merken, verschieben, Punkt für Punkt vergleichen: ScrollWindow
(0,−5), (−5,0), (8,3), (3,4), nur der Streifen ungültig, ScrollDC
(3,−2), (0,6) mit gemeldetem Streifen, BitBlt (+3,+3) und (−5,−2)
überlappend) – QEMU 106 OK, 0 Fehler; 86Box asus386 (ET4000/W32i)
106 OK, 0 Fehler.

## 256 Farben (02.12.2026)

Die Oberfläche versucht zuerst `VioSetGfx(VIO_SVGA8)` (640×480×256 über
das 64-KB-Fenster) und nimmt sonst 12h. Palette: 0–15 die Grundfarben
(feste Farbnummern im Code gelten weiter), 16–231 Würfel 6×6×6, 232–254
Grau, 255 Weiß (UND-Masken). Schattenbild in acht Segmenten zu 64 Zeilen;
im Hintergrund kein Sichern, nach der Rückkehr zeichnet die Oberfläche
alles neu (erstes VioSetPlane liefert 1). `SET GUICOLORS=16` erzwingt
16 Farben, `\DEMO\COLORS.EXE` zeigt die Palette. Den Modus bietet bisher
nur der Kernel von 5.6 (ET4000, Cirrus); hier scheitert er und die
Oberfläche bleibt bei 16 Farben – auf `main` gehen 256 Farben über VESA
(siehe „Anzeige“).

## Anzeige: Auflösung und Farben (6.6, 04.12.2026)

Wunsch des Nutzers: Auflösung und Farbtiefe in der Systemsteuerung, „so
wie hier“ (Bild von „Eigenschaften von Anzeige“, Windows 98). Bereich
„Anzeige“ in CONTROL.EXE (`a_anz`, eigenes Symbol CPANZ.ICO): Bild des
Bildschirms (eigene Fensterklasse `AnzBild`: Gehäuse, Desktop in der
Systemfarbe, ein Fenster von 400×300 Punkten der gewählten Auflösung
verkleinert – bei mehr Bildpunkten wird es kleiner), darunter Grafikkarte
(VESA-Version und Bildspeicher, sonst VGA), Gruppe „Farben“ (Klappliste
16/256 Farben, Farbleiste `AnzFarb`: 16 Grundfarben bzw. Regenbogen) und
„Bildschirmbereich“ (Regler Weniger–Mehr, „800 x 600 Bildpunkte“), OK,
Abbrechen, Übernehmen. Die Auflösungen sind die 8-Bit-Modi, die die Karte
über VESA meldet (640×480 bis 1280×1024, höchstens acht; seit 11.12.2026 bis 1920×1200, höchstens 16); 16 Farben gibt es
nur mit 640×480 (VGA 12h, direkt) – wer den Regler hochschiebt, bekommt
256 Farben, wer 16 Farben wählt, 640×480. Übernehmen/OK stellt sofort um
(neuer Kernaufruf `ChangeDisplay(Farben, Breite, Höhe)`, wie
ChangeDisplaySettings bei Windows 95), danach fragt ein Dialog „Möchten
Sie diese Einstellung beibehalten?“ mit 15 s Frist (WM_TIMER), Nein oder
Ablauf stellt zurück. Erst nach Ja landet die Einstellung in SYSTEM.INI
`[display]` `colors`/`width`/`height`; GUI.EXE liest sie beim Start
(ohne Eintrag wie bisher: VIO_SVGA8, sonst 16 Farben; `GUICOLORS=1`
erzwingt weiter 16).

Grenze nach Arbeitsspeicher (Entscheidung des Nutzers, 22.12.2026, 6.7
und 5.7; Anlass `docs/OPTIMIERUNG.md` A9): Ab 256 Farben hält die GUI eine
Kopie des Bildschirms im RAM. `res_scan` in CONTROL.EXE bietet einen Modus
nur an, wenn diese Kopie höchstens ein Achtel des Arbeitsspeichers belegt
(auf volle MB aufgerundet): 4 MB -> 512 KB (bis 800×600 mit 256 Farben),
8 MB -> 1 MB (1152×864 mit 256 Farben, 800×600 High Color), 16 MB -> 2 MB,
32 MB -> 4 MB (1024×768 True Color). Der laufende Modus und 640×480 mit 16
Farben bleiben immer wählbar; ist etwas entfallen, steht im Fenster
„Größere Modi brauchen mehr Arbeitsspeicher.“. „Erweitert…“ zeigt weiter
alle Modi der Karte. Auf 5.x zählt zusätzlich der freie Speicher
(Segmente, wie `gdi_room`).

Steht schon ein zu großer Modus in der Registry (4 MB, 1024×768 True oder
High Color), endete die GUI beim Start sofort: für die Warteschlange der
eigenen Programme war kein Speicher mehr da. `gui_main` gibt dann wie beim
Start der Shell das Schattenbild ab, geht auf 640×480 mit 16 Farben und
zeigt den Hinweis; danach wird der ganze Bildschirm neu gezeichnet
(`user_repaint_all`, sonst blieb der Hintergrund schwarz). Geprüft in QEMU
(4, 8, 32 MB; RUNALL mit 256 Farben unverändert), reine Programmlogik.

GUI.EXE (gdi.c): `SCR_W`/`SCR_H` sind Variablen (`scr_w`/`scr_h`, Größt-
werte `SCR_WMAX` 1280/`SCR_HMAX` 1024). 256 Farben über VESA: Modus
suchen (`vesa_pick`, VESA_MODE, 8 Bit, Palette), einstellen mit dem neuen
`VESA_SETNS`; Schattenbild in Segmenten zu 64 Zeilen (ab 1024 Punkten
Breite 32, `s8sh`, bis 48 Segmente), Zeile auf der Karte bei y · Pitch der
Karte (`vpitch`, `mulw`), sonst unverändert über das 64-KB-Fenster. Die
Zeilenpuffer von StretchBlt (rbs/rbd) liegen dafür in einem eigenen
Segment (DGROUP ist voll). `gdi_mode` wechselt zur Laufzeit (altes
Schattenbild frei, neu einstellen; geht der Wunsch nicht, der alte Modus,
zuletzt 640×480×16); `ChangeDisplay` (user.c) maximiert maximierte
Fenster neu, rückt Fenster und Symbole außerhalb herein und schickt allen
WM_DISPLAYCHANGE (007Eh).

Kernel: `VESA_SETNS` (FAPI 53h, BX = 2) wie VESA_SET, aber ohne Sicherung
beim Sitzungswechsel – der Puffer ist nur eine Bank (Ziel der Schreib-
zugriffe hinten) + Palette statt des ganzen Bildes (bei 1024×768 768 KB
gespart; die GUI hält ihr Schattenbild ohnehin selbst). Merker
`gfx_page = 1` (gilt sonst nur für Mode X, `VNOSAVE`), hinten scheitert
VioSetPlane, nach dem Zurückholen liefert das erste 1 (FAPI VioSetPlane
gibt den Wert jetzt weiter) – wie VIO_SVGA8 auf 5.6.

Geprüft in QEMU (Standard-VGA, VBE 3.0): Start mit 800×600 und 1024×768
aus SYSTEM.INI, im Dialog 640×480×16 -> 800×600×256 übernommen und
bestätigt, -> 1024×768, Eintrag in SYSTEM.INI, Neustart der GUI in
1024×768; Frist abgelaufen -> zurück auf 640×480×16.
Sitzungswechsel mit 1024×768 (START CMD, Alt+Esc hin und zurück): Bild
danach vollständig neu gezeichnet. 86Box 386DX/40 mit 16 MB und ET4000/W32i
(VBE 1.0 im BIOS, 2 MB, nur Fenster – Banken über 3CDh): Start mit
800×600×256 aus SYSTEM.INI, im Dialog auf 1024×768 übernommen und
bestätigt, Eintrag gespeichert; dasselbe mit Cirrus GD5434 ISA (VBE 1.0,
4 MB). Offen: S3 Trio3D/2X (linearer Bildspeicher) in 86Box, Win16-Programme unter 1024×768.

### High Color (04.12.2026)

Wunsch des Nutzers (Bild „Windows 2000 Anzeigeeinstellungen“, „Ja“ zu
High Color): Farbliste 16 Farben / 256 Farben / High Color (16 Bit), dazu
wie bei Windows 2000 „Bildschirm: Standardbildschirm an VESA x.y (n KB)“
(seit 6.9 mit dem Namen der Karte aus `DRV_INFO` statt „VESA x.y“, sobald
ein Kartentreiber geladen ist, z. B. „Matrox Millennium II AGP“)
und „Erweitert…“ (Grafikkarte, alle VESA-Modi mit Bit, Palette/direkt,
linear/Fenster). Ablage jetzt `BitsPerPixel` = 4/8/16 (`colors` = 16/256
der ersten Fassung wird weiter gelesen); `ChangeDisplay` nimmt Bit je
Punkt (4/8/16).

GUI.EXE (gdi.c): jeder Punktwert ist innen ein Wort (`PIX`): bei 16 und
256 Farben wie bisher die Palettennummer, bei High Color RGB 5-6-5 (bzw.
5-5-5, `f555`). Nach außen (gfx_fill, dc_rawfill, dc_rawtext, dc_ptext,
gfx_text, rgb2c – die Aufrufer in user.c, menu.c, dlg.c … geben feste
Nummern) bleiben es Nummern, `XC()` setzt sie über `pal565` um. Farben aus
DCs (Stift, Pinsel, Text, Hintergrund) über `rp()`: High Color genau,
sonst nächste Palettenfarbe. Schattenbild mit 2 Byte je Punkt (`bpx`,
`rowb`, Segmente zu 64/32/16 Zeilen, bis 64 Segmente: 1280×1024 = 2,5 MB),
Bitmaps mit `np` = 16 (2 Byte je Punkt), alle 256-Farben-Pfade haben
einen 16-Bit-Zwilling (span, glyph, bits_draw, fast_row, StretchBlt-
Weg, rowget/rowput, DIBs: 24-Bit-DIBs und DIB-Farbtabellen kommen genau
an, `dmap16`), Umkehren = NOT, einfarbige Ziele über `pmono` (Helligkeit).
Bitmaps aus einem anderen Modus (nach einem Wechsel zur Laufzeit) setzt
der allgemeine Weg um (`px_conv`). GetDeviceCaps: BITSPIXEL 16, NUMCOLORS
-1 wie Windows.

Gemerkte Punktwerte gelten nach einem Wechsel nicht mehr (31.12.2026): Die zuletzt
benutzte DIB-Farbtabelle (`dh_m16`) blieb bisher stehen. Wer im Fenster „Anzeige“ von 16
Farben oder High Color auf True Color ging, sah bis zum Neustart der Oberfläche falsche
Farben in Symbolen des Geräte-Managers (Weiß als Hellblau, Grau als Grün). `gdi_mode`
erhöht jetzt `dh_gen`. Prüfung: `tests/durchsicht/gui/farbe.sh`.

Kernel (vesa.c): ab VBE 1.2 meldet die Modusbeschreibung die Feldgrößen –
ein „16-Bit“-Modus mit 5 Bit Grün kommt als 15 Bit an. Befund in 86Box:
die ET4000/W32i (Tseng-BIOS, VBE 1.2, ATT-DAC) hat je Auflösung zwei
„16-Bit“-Modi, 5-5-5 und 5-6-5; die Oberfläche nahm vorher den ersten
(Desktop dunkelblau statt türkis). Die Oberfläche nimmt 16 Bit (5-6-5)
zuerst, sonst 15 Bit (5-5-5); hat ein BIOS unter VBE 1.2 gar keinen
15-Bit-Modus, gilt sein „16 Bit“ als 5-5-5.

Geprüft: QEMU (VBE 3.0) Start in 800×600 High Color, im Dialog 640×480×16 ->
High Color übernommen und bestätigt, „Erweitert…“, Solitär aus Windows 3.1
in High Color 800×600 (Karten, Rückseite, BitBlt); 16 und 256 Farben
danach unverändert. 86Box 386DX/40 16 MB: Cirrus GD5434 (VBE 1.0, 5-6-5)
und ET4000/W32i (VBE 1.2) je 800×600 High Color mit richtigen Farben.
Nebenbei gesehen (älter, auch mit 16 Farben): Solitär zeichnet die roten
Karo-/Herz-Symbole der Zahlkarten schwarz.

Matrox (11.12.2026, Hinweis des Nutzers auf seine Millennium II): High
Color und True Color kamen dunkel und farbverschoben an, 256 Farben
stimmten. Ursache: `gfx_in` (kernel/vgagfx.c) lud nach dem Einschalten
eines VESA-Modus immer die gesicherte 256er-Palette in die DAC. Die
meisten Karten umgehen die Palette in direkter Farbe, die Matrox-DACs
(Millennium, Mystique, Millennium II) nehmen sie als Gamma-Tabelle – die
Rampe des BIOS war damit überschrieben. Jetzt lädt der Kernel die Palette
nur noch bis 8 Bit. 86Box P3B-F: Millennium II 800×600×32 und
1024×768×16, Mystique 1024×768×16 vorher falsch, nachher richtig;
Gegenprobe Trio3D/2X 800×600×16 unverändert.

### 2D-Einheit (MGA.SYS, 11.12.2026)

Seit 17.12.2026 über die Grafik-DDI (`docs/DDI.md`): `acc_setup` ruft
`DISPLAY$` statt der drei Treibernamen, nach `DDI_SETUP` `DDI_INFO`
und nutzt nur, was `caps` meldet (fremde Hauptversion: ohne Treiber).
GUI.LOG „DDI: <Treiber>“, „2D-Einheit (DDI), Bit (hex) <caps>“.

Mit `DEVICE=MGA.SYS` (Matrox, `docs/TREIBER.md`) meldet `gdi_setup` in
den Modi über VESA (256/High/True Color) die Einheit an (`acc_setup`,
GUI.LOG „2D-Einheit (MGA.SYS), Bit …“). Das Schattenbild bleibt
maßgeblich – die CPU füllt und verschiebt dort wie bisher –, auf der
Karte erledigt die Einheit dasselbe, der Bereich muss dann nicht mehr
über den Bus:

- `rfill` (Schatten, ohne ROP, ab 512 Punkten): `acc_fill` merkt das
  Rechteck in `ax0..ay1`; das folgende `gdi_dirty` desselben Bereichs
  wird verschluckt.
- `gdi_move` (Fenster verschieben, ScrollWindow/ScrollDC, BitBlt
  Bildschirm -> Bildschirm mit SRCCOPY): ohne Direktzeichnen jetzt
  `acc_move` – Zeilen im Schatten verschieben, `MGA_COPY` auf der Karte.
  Liegt vorher noch Ungezeigtes in der Quelle, wird es erst gezeigt.
- Vor jeder Operation kommt der Zeiger von der Karte, wenn er im Weg ist
  (`acc_pre`). Lehnt der Treiber ab (hinten, Textmodus, Einheit hängt),
  geht es wie ohne Treiber über `gdi_dirty`.

Damit das wirkt, merkt `gdi_dirty` statt eines umfassenden Rechtecks eine
Liste von bis zu 24 (`drl`, `ndr`, `DR_ALL` = ganzer Bildschirm; bis
23.12.2026 8, zu wenig für die Gitterlinien von Excel): ein neues
Rechteck geht in das, dessen Fläche dabei am wenigsten wächst, sofern
der Zuwachs höchstens 2048 Punkte beträgt oder die Liste voll ist;
`dr_blit` kopiert die Liste. Vorher deckte die Vereinigung jedes Mal die
gefüllten Flächen wieder zu. Aus demselben Grund melden die Textausgaben
(TextOut/ExtTextOut, TrueType, Beschriftungen der eigenen Steuerelemente)
nur noch den Bereich des Textes im Clip-Rechteck als geändert
(`dirty_in`), nicht das ganze Clip-Rechteck – das spart auch ohne Treiber
Busverkehr. DGROUP der GUI B9F0h -> BA20h.

Geprüft mit einem Prüfbau des Treibers (`-DMGA_TEST`, Füllfarbe
umgekehrt): die umgekehrten Flächen blieben stehen, also kopiert die GUI
sie nicht mehr; ein zweiter Prüfbau, der Kopieren nur meldet, ließ beim
Verschieben genau den Rahmen stehen – das Verschieben läuft über die
Einheit. Ergebnisse siehe `docs/TREIBER.md` „Matrox“.

Seit 15.12.2026 auch mit `W32.SYS` (Tseng ET4000/W32, `docs/TREIBER.md`
„Tseng“): `acc_setup` schickt `MGA_SETUP` erst an `MGA.SYS`, lehnt der
ab oder fehlt er, an `W32.SYS` (`acc_io.name`, Namen fern); dieselben
Aufträge, GUI.LOG „2D-Einheit (W32.SYS), Bit …“. Sonst unverändert.
Ebenso seit 15.12.2026 als dritter Name `CIRRUS.SYS` (Cirrus GD54xx,
GUI.LOG „2D-Einheit (CIRRUS.SYS), Bit …“, Zeiger in Hardware in allen
Farbtiefen).

Seit 23.12.2026 arbeitet die Karte neben der CPU, wenn der Treiber es
kann (`DDI_SYNC`, `docs/DDI.md`: `S3VIRGE.SYS`, `MGA.SYS`): `acc_fill` und
`acc_move` schicken den Auftrag zuerst, danach füllt bzw. verschiebt die
CPU das Schattenbild; gewartet wird erst, wenn sie selbst wieder auf die
Karte schreibt (`b8_bank` -> `acc_sync`, Merker `acc_run`). Wer neue
Wege auf den Bildspeicher baut, muss über `b8_bank` gehen. Meldet
`DDI_SYNC` einen Fehler (Einheit hängt), kopiert die GUI alles neu aus
dem Schatten.

### Die Karte zeichnet selbst (6.7, 24.12.2026)

Entscheidung des Nutzers: Ist ein Kartentreiber da, der es kann
(`DDIC_LIST`: `MGA.SYS`, `W32.SYS`, `S3VIRGE.SYS`, `CIRRUS.SYS`,
`MACH64.SYS`), ist
in allen Farbtiefen das Bild auf der Karte maßgeblich, nicht mehr das
Schattenbild. Karten ohne solchen Treiber arbeiten unverändert.
`SET GUIKARTE=0` vor dem Start der GUI schaltet auf den alten Weg.
Dazu seit 6.9 `S3.SYS` für die älteren S3 und `TDFX.SYS` für 3dfx (`docs/TREIBER.md`).
Seit 6.9 zeichnet bei allen ein Modul (`MGA.GDR`, `W32.GDR`, `S3V.GDR`,
`CL.GDR`, `M64.GDR`, `S3.GDR`, `TDFX.GDR`) im Programm der Oberfläche, `SET GUIRING3=0` nimmt den Treiber in Ring 0 (`gui/gdr.c`, `docs/DDI.md` „Zweiteilige
Grafiktreiber“).

- **Karte**: Flächen, XOR, Text (GDI, TrueType, eigene
  Steuerelemente) und Bitmaps gehen als `DDI_LIST` an den Treiber
  (`gui/acq.c` sammelt, `acq_send`), Verschieben als `DDI_COPY`.
  Deckende 8×8-Muster seit 6.8 ebenso: eine Kachel als Bitmap, den Rest
  verdoppelt die Karte (`pat_card`, `docs/OPTIMIERUNG.md` B28). Schräge
  Linien seit 6.9 als `DDIL_LINE` (`fline` -> `acq_line`, `docs/DDI.md`
  „Schräge Linien“). Ebenfalls seit 6.9 alles mit Verknüpfung (UND, ODER,
  XOR …: Symbole, Masken, Muster, Bildschirm auf Bildschirm) und der
  Hintergrund unter Menüs (`DDIC_ROP`, ebenda „Verknüpfungen auf der
  Karte“).
- **CPU**: Was die Karte nicht kann (Ellipsen, breite Stifte, drei
  Operanden zugleich), zeichnet weiter die CPU, im Schattenspeicher als
  Arbeitsblatt. Gültig ist dort nur das Rechteck `vx0..vy1`; `cpu_on`
  richtet den Bereich her (`rd` = 1: vorher von der Karte lesen),
  `card_on` meldet, dass die Karte ihn gleich ändert. **Wer neu in den
  Schatten zeichnet, muss `cpu_on`/`cpu_off` rufen**, sonst geht das
  Gezeichnete verloren. Ein Bau mit `-DACQDBG` malt nicht hergerichtete
  Bereiche magenta.
- **Lesen von der Karte ist teuer** (warten und über den Bus): `GetPixel`
  liest Blöcke von 16×8, Umkehren in 256 Farben (Tabelle `inv8`, kann
  keine Einheit) wird gesammelt und am Stück erledigt (`iq_run`).
- **Mauszeiger ohne Hardware** (Tseng in High und True Color): die GUI
  zeichnet ihn auf die Karte und sichert, was darunter steht (`cu_sel`,
  4 KB). Wer auf der Karte zeichnet, kopiert oder von ihr liest, ruft
  vorher `cu_hit` (nimmt ihn weg, wenn er im Weg ist), `gdi_flush` malt
  ihn wieder.
- **Speicher**: Das Arbeitsblatt belegt nur, was die CPU gerade braucht.
  Die Segmente kommen ungenullt vom Kernel (Seiten erst beim Zugriff),
  `cpu_on` merkt sich die benutzten (`s8a`/`s8b`), und nach 3 s ohne
  CPU-Zeichnen gibt `s8_idle` (aus `gdi_flush`) ihre Seiten mit
  `SEG_FRESH` zurück; die Zusage bleibt, der nächste Zugriff kann nicht
  scheitern. 86Box, 1024×768×16, MEM: Word 8.484 -> 6.948 KB, Excel
  5.632 -> 4.096 KB, also das ganze Bild (1.536 KB); Zeiten gleich.
- **Bild verloren** (Sitzung hinten, Karte hängt): alle Fenster zeichnen
  sich neu (`user_repaint_all`), denn eine Kopie gibt es nicht mehr.

86Box P3B-F, Millennium II, Mittel in ms, vorher / jetzt / Windows 3.11:

| Vorgang | 1024×768, High Color | 640×480, 256 Farben |
|---|---|---|
| Word blättern | 66 / 37 / 23 | 27 / 21 / 22 |
| Word neu zeichnen | 75 / 49 / 11 | – |
| Excel blättern | 26 / 8 / 5 | 7,8 / 3,8 / – |
| Excel neu zeichnen | 49 / 22 / 10 | 27 / 16 / 8 |
| Excel Pfeiltaste | – | 6,2 / 4,2 / 0,9 |
| Access blättern | 19 / 12 / 4 | – |
| Access neu zeichnen | 117 / 49 / – | 38 / 24 / – |
| PowerPoint Folie | 66 / 48 / 29 | 55 / 54 / 24 |

Die übrigen Karten, 640×480 in High Color, Median in ms, vorher / jetzt
(S3 schwankt in 86Box mit der Last des Wirtsrechners, einzeln gemessen):

| Vorgang | Tseng W32p | Cirrus GD5434 PCI | S3 Trio3D/2X |
|---|---|---|---|
| Word Bild ab | 22,4 / 16,5 | 25,4 / 17,6 | 18,4 / 16,2 |
| Word neu zeichnen | 24,8 / 21,1 | 28,7 / 22,9 | 22,4 / 19,9 |
| Excel Bild ab | 6,2 / 2,7 | 6,6 / 2,9 | – |
| Excel Pfeiltaste | 6,1 / 2,4 | 6,9 / 2,9 | – |
| Excel neu zeichnen | 26,9 / 16,5 | 31,8 / 18,3 | – |
| Access neu zeichnen | 38,3 / 22,8 | 46,2 / 24,9 | – |

ATI Rage Pro (`MACH64.SYS`), 640×480 in High Color, Median in ms,
`GUIKARTE=0` / jetzt: Word Bild ab 17,6 / 14,8, neu zeichnen 21,5 / 19,8;
Excel Bild ab 5,6 / 2,2, Pfeiltaste 5,6 / 2,4, neu zeichnen 22,2 / 16,5.

Geprüft in 86Box: Schlussbilder von Word, Excel, Access und PowerPoint
gleich wie vorher; Zufallsszenen aus elf Zeichenarten in 8, 16 und 32 Bit
ohne einen abweichenden Punkt; Win16-Testreihe mit und ohne Karte
bytegleich (8 Bit); Wechsel zu einer DOS-Box mit Grafik und zurück –
alles mit Matrox, Tseng, S3 und Cirrus. Zufallsszenen dazu mit dauernd
bewegtem Mauszeiger (Tseng 8 und 16 Bit, ViRGE/DX 32 Bit). QEMU
ohne Kartentreiber (16 und 256 Farben): Testreihe bytegleich mit dem
Stand davor.

Moduswechsel (26.12.2026): `gdi_mode` markiert zuletzt das ganze Bild als
geändert. Zeichnet die Karte selbst (`acq_on`), ist das Schattenbild leer
und nur Arbeitsblatt; es überdeckte dann, was die Karte schon gezeichnet
hatte (schwarze Stellen nach 16 Farben -> High Color, 86Box P3B-F mit
Trio3D/2X). Bei `acq_on` bleibt die Liste deshalb leer.

### Symbole direkt auf die Karte (6.8, 25.12.2026)

Vom Nutzer gemeldet: Auf dem 486 sieht man beim Programm-Manager ab und an
den Aufbau. Nachgestellt in 86Box (PVI-486SP3C, i486DX-33, Millennium II,
1024×768 True Color): Kommt eine Gruppe nach vorn, war sie erst weiß, dann
erschienen die Symbole einzeln. Zwei Ursachen:

- **Lesen von der Karte je Symbol** (`gui/gdi.c`): `DrawIcon` rechnete ab
  256 Farben mit zwei BitBlt (UND, XOR). Beide brauchen das Ziel, also las
  `cpu_on` den Untergrund von der Karte, und das Arbeitsblatt holte in True
  Color je Zeile eine frische Seite (32 Seitenfehler): 6 bis 18 ms je
  Symbol. Jetzt schickt `icon_card` nur die deckenden Stücke des Symbols
  als Bitmaps an die 2D-Einheit, gleiche Zeilen in einem Auftrag. Symbole
  mit umkehrenden Punkten (Maske 1, Farbe nicht 0), über 64 Punkte oder
  mit mehr als acht Stücken je Zeile gehen weiter den alten Weg, ebenso
  alles ohne `DDI_LIST`.
- **Warten je Titel** (`apps/task_progman.c`): Der Umbruch der Titel rief
  `GuiGetTextExtent`, jeder Aufruf leert das Bündel und wartet auf die
  Oberfläche. Jetzt rechnet `text_w` mit einer Breitentabelle, und alles
  mit Rückgabe (Fokus, Farbe, Symbole laden) steht vor `GuiBeginPaint`.
  **Regel für eigene Programme**: nach `GuiBeginPaint` nur Aufrufe im
  Bündel, sonst sieht man das gelöschte Fenster.

Erste bis letzte Änderung am Bild, wenn eine Gruppe nach vorn kommt
(Aufnahme mit 60 Bildern/s, zwei Gruppen): 6.7 200 und 233 ms, 6.8 vorher
133 und 133 ms, jetzt 83 und 50 ms. Geprüft: je 12 Bilder (Start, Gruppen
wechseln, anordnen, Programm öffnen und schließen) mit und ohne
`GUIKARTE=0` punktgleich, Matrox in 8, 16 und 32 Bit, Tseng W32p in 16 Bit;
Win16-Testreihe in QEMU (16 und 256 Farben) bytegleich wie vorher.

Dabei gefunden (`gui/mdi.c`): „Nebeneinander“ und „Überlappend“ gaben auch
verkleinerten MDI-Fenstern eine Fenstergröße. Jetzt bleiben sie Symbole am
unteren Rand, die offenen Fenster reichen bis an das oberste Symbol
(Fehlerbehebung, auch in 6.7, 5.7 und 5.x).

### Mauszeiger in Hardware und frisches Bild (11.12.2026)

Kann `MGA.SYS` den Zeiger zeichnen (`MGA_CURSOR` gelingt in `acc_setup`),
schickt die GUI ihm Form (`hwc_shape`: AND/XOR aus `cs_bits`/`cs_a` in
`fbuf`) und Lage (`hwc_upd`, nur wenn sie sich geändert hat) und zeichnet
selbst keinen Zeiger mehr – `cur_draw` kehrt gleich zurück, das
Schattenbild bleibt zeigerfrei, die Rechtecke um den Zeiger müssen nicht
mehr neu auf die Karte. GUI.LOG „Mauszeiger in Hardware“. Schlägt ein
Aufruf fehl, zeichnet die GUI wieder selbst.

Vom Nutzer gemeldet (Video, Millennium II): Beim erneuten Start der GUI
stand erst das Bild der vorigen GUI da (samt „Die Oberfläche wird
beendet“, oben Streifen aus dem Textmodus), bis alles neu gezeichnet
war. Das BIOS der Matrox löscht den Bildspeicher beim Einschalten des
Modus nicht vollständig, und die GUI läuft ohne Sicherung im Kernel
(`VESA_SETNS`). Jetzt löscht der Kernel beim ersten Einschalten einer
solchen Sitzung den sichtbaren Bildspeicher (`gfx_lost` = 2 in
`vio_setvesa`, `vesa_copy`). 86Box P3B-F Millennium II: GUI beenden und
gleich wieder starten – kurz schwarz, dann die neue GUI.

Das reichte nicht (vom Nutzer erneut gemeldet, 12.12.2026: „beim Starten
der GUI sieht man immer noch den alten Grafik-Puffer“). Nachgemessen in
86Box (P3B-F, Millennium II AGP, 1024×768×16, `MGA.SYS`, Bilder alle
0,1 s, Prüffassung mit Zeitstempeln im DMESG und farbiger Füllung statt
Schwarz): Das alte Bild steht schon, **während das Video-BIOS den Modus
einstellt** (in 86Box etwa 1 s), also bevor der Kernel löschen kann; das
Löschen selbst blendete es nicht aus, denn 86Box beachtet SR01 Bit 5
(Bild aus) bei der Matrox nicht. Jetzt (`vesa_wipe` in vgagfx.c):
- **Beim Beenden** der Grafiksitzung (`vio_setgfx(s, t, 0)`, auch bei
  Programmende über `vio_task_end`), solange ihr VESA-Modus noch vorn
  steht: Bild aus, ganzen Bildspeicher löschen, dann Text. Der nächste
  Start findet einen schwarzen Bildspeicher vor.
- Bild aus heißt: SR01 Bit 5 und die DAC-Tabelle schwarz – die Matrox
  nimmt die Tabelle auch bei High/True Color (als Gamma). Beim Löschen
  zu Beginn (`gfx_lost` = 2) sichert der Kernel die Tabelle des BIOS
  dafür im Puffer der Sitzung (`VP_GAMMA`) und stellt sie danach zurück.
- Geprüft in 86Box (P3B-F, Millennium II AGP): GUI beenden und gleich
  neu starten – vorher stand das alte Bild samt „Die Oberfläche wird
  beendet“ etwa 1 s, jetzt schwarz bis zur neuen GUI. Übrig bleibt oben
  ein dünner Streifen, solange das BIOS umschaltet: Reste der
  Textsitzung im Bildspeicher, kein altes Bild.

Fehlersuche True Color: schlägt `VESA_SETNS` fehl oder reicht der
Speicher für das Schattenbild nicht (1024×768×32 braucht 3 MB in 96
Segmenten), steht das jetzt in GUI.LOG („Modus abgelehnt“, „kein
Speicher fuer das Schattenbild“).

Ursache beim Nutzer war das Matrox-BIOS (meldet vor dem ersten
VESA-Modus nur 2 MB, `docs/TREIBER.md` „Grafikspeicher“). Die GUI merkt
den bei der ersten Wahl gemeldeten Speicher (`vmem0`); fehlt danach der
gewünschte Modus und meldet das BIOS nach dem Einschalten mehr, wählt
`gdi_init` über `gdi_mode` noch einmal (GUI.LOG „BIOS meldet jetzt mehr
Bildspeicher“). In QEMU mit einem Prüfbau (gemerkter Speicher halbiert,
Neuwahl erzwungen) geprüft: 1024×768×32 steht danach richtig.

### Reste nach dem Schließen eines Fensters (15.12.2026)

Vom Nutzer gemeldet (Video, 86Box mit Millennium II und `MGA.SYS`):
Dateimanager über die Hauptgruppe öffnen, Systemmenü, Schließen – im
Innenbereich der Hauptgruppe blieben Dateimanager und Menü stehen, nur
„Dateien“ wurde neu gezeichnet; erst später war das Bild wieder sauber.
Kein Fehler des Treibers: ohne `MGA.SYS` und in QEMU (VESA, 1024×768
High Color) genauso, Schattenbild und Karte stimmten überein – die
Hauptgruppe hatte schlicht kein WM_PAINT bekommen. Ursache in
`DispatchMessage` (user.c): nach WM_PAINT galt das Fenster immer als
gezeichnet (wie Windows, wenn weder BeginPaint noch ValidateRect kam).
FX-Programme wie PROGMAN zeichnen aber über Fernaufrufe, dazwischen
laufen andere Tasks; schloss sich in dieser Zeit der Dateimanager, wurde
die Fläche der Gruppe zwar ungültig, das Löschen nach der Rückkehr warf
das aber weg. Jetzt setzt `DispatchMessage` vor dem Aufruf `need_paint`
= 2 (zählt weiter als ungültig), BeginPaint/ValidateRect setzen 0, ein
neues InvalidateRect 1 – gelöscht wird nach der Rückkehr nur noch bei 2.
Geprüft: QEMU (Standard-VGA, 1024×768 High Color) dreimal sauber, 86Box
P3B-F mit Millennium II AGP und `MGA.SYS` (2D-Einheit und Zeiger in
Hardware laut GUI.LOG) sauber; Win16-Testreihe (RUNALL, QEMU) mit und
ohne Änderung gleich ausgewertet (R_GDI 37, R_MF 4 Bildpunkt-Reste wie
bisher).

### Kein Speicher für die Shell: Rückfall auf 16 Farben (22.12.2026)

Bekommt die Shell (bzw. das Programm des Aufrufs) beim Start keinen
Speicher und läuft die Anzeige mit Schattenbild (256 Farben, High/True
Color – bei 800×600 mit 256 Farben rund 470 KB), gibt GUI.EXE das
Schattenbild ab, schaltet auf 640×480 mit 16 Farben (direkt, ohne
Schattenbild) und versucht es noch einmal; danach ein Hinweis mit der
Abhilfe (Auslagerungsdatei). Geht auch das nicht, nennt die Meldung
den Speichermangel statt nur „Programm nicht geladen“ (`fx_start`
liefert den `EXEC_ERR_*`-Wert). Anlass: Fund des Nutzers auf 5.6 (286,
4 MB, `PROTECTONLY=NO`, 800×600×256), dort in 86Box SCAT geprüft.

### Ablage in der Registry (04.12.2026)

Frage des Nutzers, ob Windows Auflösung und Farbtiefe in der Registry
hält: Windows 3.1 in SYSTEM.INI (`display.drv`, Auflösung je Treiber),
Windows 95/98 unter `HKEY_CURRENT_CONFIG\Display\Settings`
(`Resolution`, `BitsPerPixel`), NT 3.51 bis 2000 unter
`HKLM\SYSTEM\CurrentControlSet\Services\<Treiber>\Device0` mit
`DefaultSettings.XResolution`/`YResolution`/`BitsPerPel`/`VRefresh`
(2000 zusätzlich unter `Control\Video\{GUID}`). Entscheidung des Nutzers:
schon jetzt in die Registry, das macht 7.0 einfacher. Ablage daher wie NT
unter `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\VESA\
Device0` als REG_DWORD (`BitsPerPel` 4/8/16).

reg.c hat dafür einen zweiten Hauptschlüssel HKEY_LOCAL_MACHINE (innen
war der Baum schon wie bei Windows 95/NT) und die Kernaufrufe
`RegGetDword`/`RegSetDword(Pfad, Name, Wert)` mit vollem Pfad ab `HKEY_` –
für GUI.EXE und eigene FX-Programme (`GuiRegGetDword`/`GuiRegSetDword`);
Win16-Programme sehen weiter nur HKEY_CLASSES_ROOT wie unter Windows 3.1.
GUI.EXE liest beim Start die Registry; fehlt dort etwas, SYSTEM.INI
`[display]` (erste Fassung) und übernimmt es einmal in die Registry.
CONTROL schreibt nur noch in die Registry. Dabei behoben: der Wert lag
für v_set als Zeiger auf dem Stapel – GUI.EXE ist mit `-zu` gebaut
(SS ≠ DS), aus gdi_init kam so Unsinn an; jetzt eine statische Kopie.
Geprüft in QEMU: Wechsel im Dialog -> ATREG.REG mit den drei Werten,
Neustart der GUI in High Color aus der Registry; alte SYSTEM.INI mit
800×600 High Color -> Start so und Übernahme in ATREG.REG.

## True Color (08.12.2026)

Wunsch des Nutzers („Das und mehr Farben“, nach der Palettenverwaltung):
32 Bit je Punkt über VESA (Modell 6, 32 bpp), Punktwert 00RRGGBBh wie der
Bildspeicher. gdi.c: `PIX` ist jetzt 32 Bit, True Color erkennt man an
`bpx == 4` (`TC`, kein neues Byte in DGROUP), Bitmaps mit 32 Ebenen-Bit
(`np == 32`, Zeile w·4), Lesen/Schreiben von Punkten 16/32 Bit über
`DGET`/`DPUT`; eigene Wege für Rechtecke, BitBlt (SRCCOPY am Stück, ROP
bitweise über `ropb` mit 32 Bit), Zeilen, Mauszeiger; Umrechnung alter
Bitmaps 16 <-> 32 Bit in `px_conv`; 24-Bit-DIBs genau. Die Tabelle der
Schattenbild-Segmente liegt fern (`s8`, 128 Plätze – 1024×768×32 braucht
96, DGROUP danach 128 Byte kleiner). gdi.c war mit 60 KB Code fast voll:
ab den Bitmap-Funktionen steht es per `#pragma code_seg("GDI2_TEXT")` in
einem zweiten Codesegment (Modell medium, alle Aufrufe sind ohnehin fern).
CONTROL „Anzeige“: „True Color (32 Bit)“, Registry `BitsPerPel` 32;
GetDeviceCaps BITSPIXEL 32. Gibt es keinen 32-Bit-Modus, nimmt die GUI
High Color. Geprüft: QEMU 640×480×32 und 1024×768×32 (DOGGIE, CUBE,
HALFTONE, Systemsteuerung mit Anzeige), Gegenprobe High Color, 256 Farben
(PALANIM) und 16 Farben (W16TEST 0 Fehler); 86Box 386DX/40 mit GD5434
(VESA über das Fenster) 640×480×32 mit DOGGIE.

Grenze (vorgemerkt, Nutzer 08.12.2026: „später, ist noch nicht nötig“):
der Kernel blendet höchstens 864 Seiten = 3,375 MB Bildspeicher ein
(kernel/paging.c `WIN_LFB` – eine Fenster-Seitentabelle bei PDE 1023,
davon 128 Seiten Fenster und 32 MMIO; bis 11.12.2026 16 MMIO und 880
Seiten, VirtIO 1.0 braucht vier Seiten je Gerät). 1024×768×32 (3 MB)
passt weiter. 1280×1024×32 (5 MB) fällt deshalb
auf High Color zurück. Abhilfe später: eigene Seitentabelle(n) nur für
den Bildspeicher (z. B. PDE 1022), Prüfung QEMU + 86Box P3B-F.

Erledigt 11.12.2026 (Matrox Stufe 2, `docs/TREIBER.md` „Großes Bild“):
der Kernel blendet bis 16 MB ein (eigene Seitentabellen bei PDE
1019–1022). Die GUI nimmt jetzt bis 1920×1200 (`SCR_WMAX`/`SCR_HMAX`
in gui/gui.h; Schattenbild bei 32 Bit 8 Zeilen je Segment, bei 1920
Breite 61.440 Byte, `NS8` 150 Segmente fern – DGROUP unverändert
BA20h), die Systemsteuerung listet Modi bis 1920×1200 (bis 16
Auflösungen). Das Schattenbild kostet bei 1600×1200×32 7,5 MB Speicher.
Geprüft: QEMU 1600×1200×32 und 1920×1200×32; 86Box P3B-F mit S3
Trio3D/2X 1152×864×32 und 1600×1200×16.

## Programme starten: nur NE an den Win16-Lader (05.12.2026)

Beim Start der DOS-Box aus „Programme“ stand „Laden abgebrochen:
C:\DOS\MDOS\COMMAND.COM“ im GUI.LOG – WinExec gab jede Datei, die kein
FX-Programm war, zuerst dem Win16-Lader, der bei .COM/.BAT/DOS-.EXE
scheiterte, und erst dann CONHOST. Jetzt erkennt `fx_kind` (gsrv.c) auch
NE (0) und DOS (3: kein MZ, oder MZ ohne NE/FX); den Win16-Lader bekommt
nur noch NE (WinExec, `start_search`, Start von GUI.EXE). In QEMU geprüft:
DOS-Box im Fenster, HELLOW (NE) und Rechner (FX) über „Ausführen“, GUI.LOG
ohne Meldung. Strg+F6 in „Programme“ (zweite Meldung) schaltet die
Gruppen richtig um, die neue Gruppe mit aktiver Titelleiste – nicht
nachzustellen, keine Änderung.

## Bitmaps über 64 KB bei 256 Farben/High Color (05.12.2026)

Vom Nutzer gemeldet: bei 1024×768×16 blieb die Uhr schwarz, die
Oberfläche wurde mit zwei Konsolenfenstern zäh. Ursache der schwarzen Uhr:
ihr Zwischenbild (~212×224 Punkte × 2 Byte ≈ 93 KB) passte nicht in ein
Segment, `CreateCompatibleBitmap` gab still 0 zurück. Jetzt legt
`bm_new` (gui/gdi.c) solche Bitmaps in Streifen zu 2^sh Zeilen an
(`used = BM_BAND | sh`, `sel` = Segment mit den Streifen-Selektoren),
Zeilen über `bmrow`/`bandrow`; als Ziel setzt `tgt` `tb[0] = 0` und
`tb[1]` = Tabelle (row8), als Quelle ebenso (`srow8`). Kein Byte mehr in
DGROUP. Die Uhr behält ihre Bitmap, solange die Größe gilt (vorher je
Sekunde neu: zwei Segmente anfordern, 93 KB nullen), und zeichnet ohne
Bitmap direkt. CONHOST fragt weiter alle 100 ms (seit 23.12.2026 ohne Tasten und
nach 1 s Ruhe alle 500 ms), holt einen DC aber nur
noch, wenn sich Text oder Cursor geändert haben; der Cursor blinkt je
0,5 s statt je 100 ms. Geprüft in QEMU (1024×768×16, Uhr allein und neben
Befehlszeile, DOS-Box, Systemsteuerung, Rechner).

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **Eigene GUI-Programme als FX-Prozesse** (6.5; Wunsch des Nutzers,
  01.12.2026: „ich möchte, wenn es zur 6.5 geht, noch Teile der GUI drin
  haben, unsere eigenen Programme“ – Shell „Programme“, „Dateien“, Editor,
  Uhr/Rechner/Systeminfo, auf Platte und Setup-Diskette 3; dann „Win16 und
  auch Win32 später sind ja nur ein Subsystem“ -> gleich eigene FX-
  Prozesse wie am PM von OS/2, nicht in GUI.EXE eingebaut): Entwurf und
  Stand `docs/GUI-NATIV.md`. GUI.EXE ist Server (`gui/gsrv.c`, Schlange
  `\QUEUES\ATGUI`, je Kunde ein Vertreter in `wt[]`, `call16` erkennt
  Fernprozeduren am Selektor 0002h), Liste `gui/native.txt` (nur hinten
  anhängen; `tools/mknative.py` liest die Wortzahlen aus den Prototypen),
  Bibliothek `apps/atgui.c`/`atgui.h` (`Gui…`, Texte ANSI), Programme in
  build.sh `GUIAPPS` (mkfx `--gui --stack=8192`, `FX_FLAG_GUI`), WinExec
  und `GUI Programm` starten sie losgelöst. Shell ohne SYSTEM.INI:
  `X:\DOS\PROGMAN.EXE`. Dateinamen wie Windows 3.1 (Entscheidung des
  Nutzers, 03.12.2026, für die eigene Systemsteuerung CONTROL.EXE): PROGMAN,
  WINFILE, NOTEPAD, CLOCK, CALC (vorher PROGRAMM, DATEIEN, NOTIZEN, UHR,
  RECHNER), Quellen `apps/task_progman.c` usw.; INI-Namen bleiben, alte
  Einträge setzt PROGMAN um; Titel deutsch, kein Microsoft-Produktname
  (`docs/GUI-NATIV.md` „Programme starten“). Rückport nach 5.x offen. Textsitzungen im Fenster (Wunsch des Nutzers, 03.12.2026: „Dos-Box und
  die Eingabeaufforderung gibt es nur im Vollbild“): `CONHOST.EXE`
  (`apps/task_conhost.c`), Kernel `kfg` (Sitzung mit den Tasten, `vio_fg()`
  liefert sie; `fg` nur noch Bildschirm), `EXEC_WINDOW`, FAPI 6Fh
  `FAPI_VIOWIN`, Alt+Eingabe, Grafik -> Vollbild, GDI OEM_FIXED_FONT; GUI
  startet Text-/DOS-Programme über CONHOST. Stand und Grenzen in
  `docs/GUI-NATIV.md` „Textsitzungen im Fenster“; geprüft QEMU + 86Box
  386DX/40 16 MB (Test /tmp/claude-0/86b/conw.sh VM). Lehre: eine neue
  Sitzung erbte die NUL-Handles eines losgelösten Aufrufers – task_create
  gibt ihr jetzt die Konsole. 5.x: offen (dort kein `kfg`). Systemsteuerung `CONTROL.EXE` (`apps/task_control.c`, Wunsch des
  Nutzers, 03.12.2026; Symbole CP*.ICO): Farben, Maus, Tastatur, Datum/
  Uhrzeit, Land (COUNTRY= in der CONFIG.SYS), Klang, Schriftarten, Drucker; WIN.INI
  mit den Schlüsseln von Windows 3.1, GUI.EXE liest sie beim Start
  (`win_ini`); neue Kernaufrufe SetSysColors/Set-/GetDoubleClickTime/
  SwapMouseButton. Stand in `docs/GUI-NATIV.md` „Systemsteuerung“. Geprüft in QEMU mit `\DEMO\GTEST.EXE` (Testskript
  /tmp/claude-0/gn/run.sh "Befehl" Wartezeit [k:taste w:s s]).
  Shell „Programme“ erledigt (`apps/task_progman.c`, Abschnitt in
  `docs/GUI-NATIV.md`); Symbole `tools/mkicons.py` -> \DOS (bis 14.12.2026 \DOS\GUI; build.sh
  `HDGUI3`). Testfalle: QEMU hart beenden verliert GUI.LOG und INI
  (Plattencache) – zum Prüfen die Oberfläche über das Menü beenden.
  „Dateien“, „Notizen“, Uhr, Rechner, Systeminfo erledigt
  (`apps/task_winfile.c`, `task_notepad.c`, `task_clock.c`, `task_calc.c`,
  `task_sysinfo.c`). Testfalle: QEMU-sendkey mit
  deutscher Belegung – `:` = shift-dot, `\` = alt_r-minus.
  Tempo gegen Windows 3.1 (02.12.2026, Bezug: 386-Abbild des Nutzers mit
  MS-DOS 6.22/QEMM/Windows 3.1, in 86Box mit seiner Konfiguration – nur zum
  Testen, nicht im Repository; Messung und Tabelle in `docs/GUI-NATIV.md`
  „Tempo gegen Windows 3.1“): Suche in `user_paint_pending` (wuchs mit
  `zmax`), Scheduler-Schleifen bis `task_top` statt NTASK, Kinder/Rahmen
  nur im aufgedeckten Bereich ungültig (`inval_kids`, `nc_part`),
  `EnableWindow`/Aktivieren zeichnen nicht mehr alles darunter neu,
  Hintergrund unter Menüs gesichert (`gdi_save`), schnellere Zeichen-
  routinen. Lehre: DGROUP von GUI.EXE ist voll (192 Byte frei) – neue
  Puffer per seg_new. Messplatz /tmp/claude-0/86b/sp (cmp.sh, lat.py,
  Stichproben mit LDT/CR3 in der lokalen 86Box-Kopie).
  Vorgemerkt (Nutzer, 01.12.2026; seit 22.12.2026 Versuch 6.99): Kern
  und Win16-Teilsystem trennen – GUI.EXE nur Server, Win16 eigener Prozess
  wie die FX-Programme (`docs/GUI-NATIV.md` „Vorgemerkt für 6.99“).

## Vertiefte Steuerelemente (6.8, 27.12.2026, Wunsch des Nutzers)

Gemeldet am PIF-Editor: ihm fehlte das räumliche Aussehen des
Task-Managers. In Fenstern der eigenen Programme mit grauem Grund
(Klassenpinsel `LTGRAY_BRUSH`; Dialog mit `DS_3DLOOK`, der dann auch
`WM_CTLCOLOR` grau beantwortet) zeichnet die GUI jetzt Eingabefelder,
Listen und eigene Kinder mit `WS_BORDER` vertieft, ebenso Kästchen,
Optionsfelder und Kombinationsfelder; Gruppenrahmen sind eine Rille.
Das Programm muss dafür nichts tun (`look3_init`, `ui_sunk` in
`gui/dlg.c`, Merker `look3`/`b3` in `struct wnd`). Der Rand solcher Kinder
ist 2 statt 1 Punkt breit, der Arbeitsbereich also ringsum einen Punkt
kleiner. Weiße Fenster und Dialoge bleiben wie bisher, ebenso alle
Win16- und Win32-Programme.

Nebenbei behoben: bei sehr vielen Kindern (mehr als 48 Teilrechtecke,
`NCLIP`) zeichnet der Grund trotz `WS_CLIPCHILDREN` über die Kinder; ihre
Ränder blieben danach weg (PIFEDIT hatte gar keine). `BeginPaint` lässt
sie jetzt neu zeichnen (`cc_over` in `gui/user.c`).

`struct wnd` ist 122 Byte groß (steht fest in `wscan_kid`/`wscan_up`),
`user_TEXT` hat noch rund 50 Byte frei: Neues in andere Module.

<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# REGEDIT für 6.x und 5.x

Stand: 15.12.2026. Konzept auf Hinweis des Nutzers („Was noch fehlt in 5
und 6 ist regedit“), vom Nutzer freigegeben („Ok.“: Reihenfolge 1 → 2 →
3, ein Programm, `RQ_RENAME`). Stufen 1–3 sind auf `main` umgesetzt,
siehe „Umsetzung“ am Ende; das Konzept darüber bleibt als Begründung
stehen.

Auf `5.x` (Kopie von `main`, 15.12.2026): dieselben Quellen mit `-2`,
Stufen 1–3; Ablage `\DOS` auf der nächsten freien Diskette (5.x verteilt
der Reihe nach), Fenster mit `-DRE_NOTABS` (Spalten mit Leerzeichen),
bis der GUI-Rückport LB_SETTABSTOPS mitbringt; GUI.EXE startet REGEDIT
per WinExec erst nach dem Win16-Rückport (Merkliste 76). In QEMU
geprüft wie auf `main`.

## Bestand

- **REGSRV.EXE** (Dienst, `docs/REGISTRY.md`): Baum wie NT, Ablage je
  Hive, Import REGEDIT4/REGEDIT 3.1, Export REGEDIT4. Startet bei Bedarf
  über `apps/regcli.c`. Auf `main` und `5.x`.
- **REG.EXE**: QUERY/ADD/DELETE/IMPORT/EXPORT/FLUSH wie NT, achtet auf
  `DisableRegistryTools`. Auf `main` und `5.x` (Diskette 4 bzw. 2).
- **GUI.EXE**: `GUI /REG Datei` trägt ein; `WinExec("REGEDIT [/S]
  Datei")` trägt die Datei selbst ein, solange es kein REGEDIT.EXE gibt
  (`we_regedit` in `gui/krnl.c`, Anlass Lotus 1-2-3 5.0, Office-Setups).
- **Kein Programm zum Ansehen und Bearbeiten.** Wer etwas ändern will,
  braucht `REG ADD` mit genauem Pfad. Win16-Programme, die REGEDIT ohne
  Datei starten (Hilfetexte „Starten Sie REGEDIT /V“), finden nichts.
- Platz: Diskette 5 (main) hat rund 1 MB frei, Diskette 3 von 5.x rund
  960 KB; Diskette 1/4 (main) sind voll.

## Vorschlag

Ein Programm **`REGEDIT.EXE`** (FX, `\DOS`) mit drei Teilen, die
nacheinander entstehen und je für sich nutzbar sind. Alles geht über
regcli an REGSRV – REGEDIT hat keinen eigenen Baum und kennt keine
Dateiformate (die liest und schreibt der Dienst).

### Stufe 1: Kommandozeile (wie Windows 3.1 und 95)

    REGEDIT [/S] Datei.REG [...]      Datei(en) eintragen
    REGEDIT /E Datei.REG [Schlüssel]  ausgeben (ganz oder ab Schlüssel)
    REGEDIT /D Schlüssel              Schlüssel samt Inhalt löschen
    REGEDIT /V                        wie ohne Schalter (Windows 3.1)

- `/S` stumm, sonst eine Zeile „… wurde eingetragen“ bzw. Meldung bei
  Fehler, Rückgabewert 0/1 für Stapeldateien und SETUP.
- Formate wie REGSRV heute: REGEDIT4, REGEDIT 3.1; REGEDIT5 (UTF-16)
  erst mit 7.0 (Entscheidung des Nutzers, 04.12.2026).
- Richtlinie wie NT: `DisableRegistryTools` = 1 sperrt alles,
  = 2 sperrt nur die Oberfläche, `/S` geht weiter.
- `we_regedit` in GUI.EXE bleibt für `/S`: Setups warten auf das Ende
  von REGEDIT nicht zuverlässig (FX-Programme haben keine hInstance für
  GetModuleUsage), das eingebaute Eintragen ist dagegen fertig, wenn
  WinExec zurückkehrt. Ohne `/S` startet WinExec das Programm.
- Klein (Kommandozeile und Import/Export sind in regcli schon da).

### Stufe 2: Textmodus (ohne Oberfläche, auch Setup/Notfall)

Aufbau wie FM bzw. NT-Regedit, Bildschirm über den logischen Puffer
(`VioGetBuf`/`VioShowBuf` wie EDIT/FM), Maus wo FM sie hat:

```
 Registrierung  Bearbeiten  Ansicht  Suchen  ?
┌ Schlüssel ─────────────────┐┌ Werte ──────────────────────────────┐
│ ▼ HKEY_LOCAL_MACHINE       ││ Name          Typ        Daten      │
│   ▼ SYSTEM                 ││ (Standard)    REG_SZ     (leer)     │
│     ► ControlSet001        ││ ComputerName  REG_SZ     PC1        │
│     ► CurrentControlSet ↗  ││                                     │
│   ► SOFTWARE               ││                                     │
│ ► HKEY_CURRENT_USER        ││                                     │
└────────────────────────────┘└─────────────────────────────────────┘
 HKLM\SYSTEM\CurrentControlSet\Control\ComputerName\ComputerName
```

- Baum links (aufklappen bei Bedarf, `rc_enumkey`), Werte rechts, Pfad
  in der Statuszeile; Tab wechselt die Seite.
- Bearbeiten: Wert ändern (REG_SZ/EXPAND_SZ Zeile, MULTI_SZ eine Zeile
  je Eintrag, DWORD/QWORD hex oder dezimal, BINARY als Hex-Raster wie
  HEXEDIT), neuer Schlüssel/Wert, löschen (mit Rückfrage, Schlüssel
  samt Inhalt wie `REG DELETE`), umbenennen.
- Suchen (Strg+F, F3) in Schlüsseln, Wertnamen und Daten; Registrierung
  importieren/exportieren (ganz oder markierter Zweig), F5 neu lesen.
- Verweise (`CurrentControlSet`, `HKCR`, `HKCU`) mit Zeichen markiert,
  flüchtiges `HARDWARE` als nur lesbar.
- Hauptschlüssel wie NT 4: HKCR, HKCU, HKLM, HKU, HKCC.

### Stufe 3: Fenster in der Oberfläche

Startet man REGEDIT in der GUI (oder aus einem Win16-Programm), öffnet
es statt des Textbilds ein Fenster – selbes Programm, selber Kern, nur
die Anzeige über `atgui.h` wie CONTROL/WINFILE (Baum links mit
verschiebbarer Teilung wie WINFILE, Liste rechts mit Spalten, Menüs und
Dialoge wie NT-4-Regedit; Symbole Ordner/Wert). Look wie die übrigen
eigenen Programme, kein Nachbau eines Microsoft-Fensters. Die
vereinfachte Ansicht von Windows 3.1 (nur Dateitypen mit Befehlen und
DDE) entfällt – dafür gibt es in 7.0 die Dateitypen im Explorer;
`/V` wird nur angenommen.

### Kleine Ergänzung im Dienst

Umbenennen eines Schlüssels gibt es im Protokoll nicht. Vorschlag:
`RQ_RENAME` nach `NtRenameKey` (Knoten umhängen, Zeit setzen) statt
Kopieren und Löschen im Programm – billiger und atomar. Werte umbenennen
geht ohne Neues (lesen, neu anlegen, alten löschen).

## 5.x

REGSRV, regcli und REG gibt es dort schon (Merkliste 36–41). Stufe 1
und 2 sind reiner C-Code ohne 386-Befehle und gehen mit `-2` direkt
mit; ebenso `RQ_RENAME`. Stufe 3 kommt mit dem GUI-Rückport. Platz:
Diskette 3 von 5.x (REGSRV liegt auf Diskette 2).

## Größe und Platz (Schätzung)

| Teil | Code |
|---|---|
| Kommandozeile | 3–4 KB |
| Textmodus | 15–20 KB |
| Fenster | 15–20 KB |
| regcli | ~8 KB (wie REG) |

Zusammen unter 64 KB Code, DGROUP klein (Baum nur sichtbarer Teil,
Puffer für einen Wert bis 64 KB per `DosAllocSeg`). Ablage `\DOS`,
`HDDOS5` (Diskette 5).

## Prüfung

Reine Programmlogik, keine Hardware: QEMU genügt (Prüfstufe nach
CLAUDE.md). Import/Export gegen REG.EXE und die Office-`.REG`-Dateien
aus dem Testaufbau vergleichen; Stufe 3 zusätzlich Start aus einem
Win16-Programm (WinExec mit und ohne `/S`).

## Umsetzung (15.12.2026)

Dateien: `apps/task_regedit.c` (Kern, Kommandozeile, Textmodus),
`apps/regedit_g.c` (Fenster, nur im GUI-Bau), `apps/regedit.h`
(Schnittstelle zwischen beiden). `REGEDIT.EXE` steht in `GUIAPPS`
(atgui), läuft aber auch ohne Oberfläche: `GuiInit` liefert dann 0 und
REGEDIT nimmt den Textmodus. Ablage `\DOS`, Diskette 5 (`HDDOS5`),
auch im Bau ohne GUI. Größe: Code 40 KB, Daten 6,6 KB + BSS 18 KB,
Baum (bis 8.000 Zeilen) und Werte in zwei eigenen Segmenten.

- **Kommandozeile**: `REGEDIT [/S] Datei [...]`, `/E Datei [Pfad]`
  (ohne Pfad alles: HKLM und HKU), `/D Pfad`, `/?`; `/V`, `/T` öffnen
  die Ansicht (`/T` erzwingt Text), `/L:`/`/R:` (Windows 95) werden
  überlesen. Pfade mit Kurz- oder Langnamen der Hauptschlüssel.
  Rückgabe 0/1. `DisableRegistryTools` (HKCU, dann HKLM): 1 sperrt
  alles, 2 nur die Ansicht.
- **Textmodus**: Baum links (30 Spalten, `+`/`-`, Verweise mit Pfeil),
  Werte rechts (Name, Typ, Daten), Pfad in der Statuszeile,
  Funktionstastenleiste, Menüleiste (F9/Alt), Maus. Werte ändern: kurze
  Zeichenfolgen und Zahlen in einer Zeile (DWORD/QWORD hex mit `0x`
  oder dezimal), MULTI_SZ, lange Texte und Binärwerte (Hexbytes) in
  einem mehrzeiligen Feld (F2/Strg+Eingabe übernimmt). Neue Schlüssel
  und Werte aller Typen, Löschen mit Rückfrage (Schlüssel samt Inhalt),
  Umbenennen (Schlüssel über `RQ_RENAME`, Werte durch Neuanlegen),
  Suchen in Schlüsseln, Wertnamen und Zeichenfolgen (Strg+F, F3),
  Import/Export (ganz oder Zweig), F5 neu lesen (aufgeklappte Zweige
  bleiben offen). In Eingabefeldern ist die Vorgabe markiert, die erste
  Taste ersetzt sie (wie Windows). Der zuletzt gewählte Schlüssel steht
  wie bei NT unter
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Applets\Regedit`,
  `LastKey`.
- **Fenster**: Baum und Werte als Listenfelder (Werte mit Tabstopps),
  Statuszeile, Menüs wie im Textmodus, dieselben Tasten (F2–F8, Einfg,
  Entf, Strg+F), Dialoge über `GuiInputBox`/`GuiFileDialog` und ein
  mehrzeiliges Feld für lange Werte. Look der eigenen Programme. Keine
  verschiebbare Teilung und keine Symbole (Listenfelder der GUI), das
  wäre eine spätere Verfeinerung.
- **Dienst**: `RQ_RENAME` (15) wie `NtRenameKey`: Hauptschlüssel und
  Hives lassen sich nicht umbenennen, gleicher Name daneben ergibt
  `STATUS_OBJECT_NAME_COLLISION` (regcli: `ERROR_ALREADY_EXISTS`).
  `RQ_ENUMKEY` meldet in `b`, ob der Schlüssel Unterschlüssel hat (für
  `+` ohne zweiten Aufruf; regcli `rc_kflags`). Export von
  `HKEY_ROOT_NT` gibt HKLM und HKU aus. `rc_rename` fehlt im regcli
  von GUI.EXE (`-DRC_NO_RENAME`, DGROUP unverändert).
- **GUI.EXE** (`we_regedit`): `WinExec("REGEDIT [/S] Datei")` trägt die
  Datei weiter selbst ein (Setups warten nicht), `WinExec("REGEDIT")`
  ohne Datei startet jetzt REGEDIT.EXE.

Prüfung in QEMU (reine Programmlogik): Kommandozeile mit REG.EXE als
Gegenprobe (Export, Löschen, Wiedereinlesen, `/S` mit einer
REGEDIT-3.1-Datei, Gesamtexport), Textmodus (Aufklappen, neuer Wert,
Ändern, Umbenennen, neuer Schlüssel, Suchen) und Fenster (`GUI
REGEDIT.EXE`: Aufklappen, Ändern, Menü, Suchen).

Offen: Der Export schreibt HKCU als `HKEY_USERS\.DEFAULT` (so legt der
Dienst ab; es gibt nur einen Benutzer). Verweise werden als Schlüssel
mit `SymbolicLinkValue` ausgegeben und beim Einlesen wieder Verweis.

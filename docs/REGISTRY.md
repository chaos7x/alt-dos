<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Entwurf: Registrierungsdatenbank als Systemdienst (6.x)

Stand: 04.12.2026, Entwurf auf Wunsch des Nutzers („was spricht dagegen,
eine echte Registry schon für 6.x zu nutzen?“). Noch kein Code, Umfang
und Version entscheidet der Nutzer.

## Heute

- Die Registry ist ein Baum in GUI.EXE (`gui/reg.c`). Innen ist sie schon
  wie bei Windows 95/NT aufgebaut: unsichtbare Wurzel, Hauptschlüssel, je
  Schlüssel benannte, typisierte Werte.
- Abgelegt wird sie als Text in `%WINDIR%\ATREG.REG` im Format REGEDIT4.
  Eine `REG.DAT` von Windows 3.1 wird beim ersten Start übernommen.
- Win16-Programme sehen nur `HKEY_CLASSES_ROOT` wie unter Windows 3.1
  (SHELL 1–7). GUI.EXE und die eigenen FX-Programme legen ihre
  Einstellungen seit 04.12.2026 unter `HKEY_LOCAL_MACHINE` ab
  (`RegGetDword`/`RegSetDword`), z. B. die Anzeige unter
  `...\Services\VESA\Device0`.
- Grenze: Ohne laufendes GUI.EXE gibt es keine Registry. Textwerkzeuge,
  CMD, Dienste und die DOS-Box kommen nicht heran.

Daneben liegen Einstellungen in vielen Einzeldateien:

| Datei | Inhalt |
|---|---|
| `\DOS\SYSTEM\FIREWALL.INI` | Firewall-Regeln |
| `NETUSE.LST` | dauerhafte Netzlaufwerke |
| `\DOS\SYSTEM\DOMAIN.KEY` | Domäne, Rechnerschlüssel |
| `\DOS\SYSTEM\HOSTNAME` | Rechnername |
| `\DOS\SYSTEM\AT.LST` | Aufträge des Zeitplaners |
| `\DOS\MDOS\DOSBOX.INI` | Einstellungen der DOS-Boxen |
| `\DOS\MDOS\SETVER.LST` | Versionstabelle der Box |
| WIN.INI, SYSTEM.INI, PROGMAN.INI … | Oberfläche (Windows-3.1-Schlüssel) |

## Ziel

Eine Stelle für die Einstellungen des Systems und der eigenen Programme,
erreichbar von jedem FAPI-Programm, auch ohne Oberfläche. Die
Schnittstelle soll 7.0 und Win32 (Wine-advapi32) ohne Bruch tragen.

## Was dagegen spricht (und wie der Entwurf damit umgeht)

1. **Start des Systems.** NT liest die SYSTEM-Hive schon im Lader, weil
   Treiber und Dienste dort stehen. Bei uns hieße das ein Registry-Leser
   im Real Mode (`preload.c`) oder im Kernel, dessen DGROUP voll ist.
   → Wie OS/2: Was zum Starten nötig ist, bleibt in der `CONFIG.SYS`
   (DEVICE=, IFS=, BASEDEV=, RUN=, LOOP= …). Kernel und Treiber brauchen
   keine Registry.
2. **Robustheit.** Eine kaputte Binär-Hive macht NT unstartbar; eine
   Textdatei lässt sich mit EDIT reparieren, auch von der Setup-Diskette.
   → Ablage als Text, sicher geschrieben (siehe „Ablage“).
3. **Wenige Nutzer in 6.x.** DOS-Programme kennen keine Registry,
   Win16-Programme nur `HKEY_CLASSES_ROOT`. → Gewinn liegt bei den
   eigenen Programmen und Diensten (Netz, Firewall, Anmeldung,
   Systemsteuerung); Umstellung Schritt für Schritt.
4. **Format.** Ein jetzt festgelegtes Binärformat erbt 7.0; das
   NT-Format (regf) ist aufwendig. → Text; ein Binärformat höchstens
   später, wenn Platz oder Tempo es verlangen.
5. **Mehrere Benutzer.** `HKEY_CURRENT_USER` braucht Profile
   (`docs/SYSTEM-DATEN.md`, LOGON). → Erst mit den Profilen; bis dahin
   ein einziger Benutzer „Standard“.

## Vorbild: wineserver

Wine macht es seit jeher so (nachgelesen in wine-20020228, X11-Lizenz,
liegt als Vorlage im Scratchpad):

- `server/registry.c`: Die Registry lebt im `wineserver`, einem eigenen
  Prozess, an dem alle Wine-Programme hängen.
- Gespeichert wird als Text (`system.reg`, `user.reg`, Kopf
  „WINE REGISTRY Version 2“, Aufbau ähnlich REGEDIT), regelmäßig und
  beim Ende.
- `misc/registry.c` liest zusätzlich die Registry von Windows 95
  (`SYSTEM.DAT`, CREG/RGKN/RGDB) und NT-Hives (regf, Blöcke zu 4 KB) –
  nur zum Übernehmen, danach gilt das eigene Format. Ein NT-Hive wird
  nie geschrieben.

Das ist der Weg dieses Entwurfs. Code aus der X11-Fassung darf übernommen
werden (mit GPL verträglich), Herkunft je Übernahme vermerken. Neuere
Wine-Fassungen sind LGPL – als abgegrenztes Teilsystem möglich, im
Dienst selbst lieber nur nachlesen.

## Aufbau

```
  FAPI-Programm ─┐
  CMD, REG.EXE ──┤   \PIPE\REGISTRY        REGSRV.EXE
  GUI.EXE ───────┼──────────────────────►  Baum im Speicher
  Dienste ───────┘   (NP_MSG, TRANSACT)    Ablage als Text
```

### Dienst `REGSRV.EXE`

- FAPI-Programm im Ring 3, gestartet als erste `RUN=`-Zeile der
  mitgelieferten CONFIG.SYS (vor AT, Netz-Diensten). Fehlt es, arbeiten
  die Kunden mit ihren bisherigen Dateien weiter (Rückfall, siehe
  „Umstellung“).
- Named Pipe `\PIPE\REGISTRY` im Nachrichtenbetrieb (`NP_MSG`), mehrere
  Instanzen (je Kunde eine, ein Thread je Instanz wie OS/2-Dienste) oder
  eine Instanz mit `NPIPE_TRANSACT` reihum – entscheiden nach Messung.
- Baum aus `gui/reg.c` übernommen (Knoten, Werte, Namenssegment,
  REGEDIT4 lesen/schreiben, REG.DAT übernehmen). GUI.EXE wird Kunde, die
  Win16-Schicht (SHELL 1–7) bleibt dort und reicht weiter.
- Handles je Kunde im Dienst (Tabelle Kunde → Knoten); endet ein Kunde,
  gibt `NPIPE_DISCONNECT` seine Handles frei.
- Speicher: heute bis 6.000 Schlüssel/Werte und 64 KB Namen/Daten. Für
  das System reicht das zunächst; später mehrere Segmente je Art.

### Protokoll

Eine Nachricht je Aufruf, Antwort mit Fehlercode wie Win32
(`ERROR_SUCCESS`, `ERROR_FILE_NOT_FOUND` …), Zeichenketten ANSI (CP der
Sitzung; Unicode erst mit 7.0):

| Befehl | entspricht |
|---|---|
| OPEN / CREATE | RegOpenKeyEx / RegCreateKeyEx |
| CLOSE | RegCloseKey |
| QUERY / SET | RegQueryValueEx / RegSetValueEx (Typ, Daten bis 4 KB) |
| DELVAL / DELKEY | RegDeleteValue / RegDeleteKey |
| ENUMKEY / ENUMVAL | RegEnumKeyEx / RegEnumValue |
| INFO | RegQueryInfoKey |
| FLUSH | RegFlushKey |
| IMPORT / EXPORT | `REG IMPORT`, `REG EXPORT` (Datei im REGEDIT4-Format) |
| NOTIFY | RegNotifyChangeKeyValue (über eine Semaphore, später) |

Hauptschlüssel als feste Handles wie Win32 (`HKEY_CLASSES_ROOT`
80000000h, `HKEY_CURRENT_USER` 80000001h, `HKEY_LOCAL_MACHINE`
80000002h, `HKEY_USERS` 80000003h). `HKEY_CLASSES_ROOT` ist wie bei NT
ein Verweis auf `HKEY_LOCAL_MACHINE\Software\Classes`.

### Kundenbibliothek

`apps/reg.c` + `apps/reg.h` (in UTILAPPS bzw. eigener Liste in build.sh):
`RegOpenKeyEx`, `RegQueryValueEx` usw. mit den Namen und Fehlercodes von
Win32, dazu Kurzformen `RegGetDword`/`RegSetDword`/`RegGetStr` mit vollem
Pfad wie heute in GUI.EXE. Ohne Dienst liefern alle Aufrufe
`ERROR_SERVICE_NOT_ACTIVE`; die Programme nehmen dann ihre Vorgaben.

Unter MS-DOS (gebundener Stub) gibt es keine Named Pipes → wie ohne
Dienst.

### Ablage

- `HKEY_LOCAL_MACHINE` in `\DOS\SYSTEM\SYSTEM.REG`, später je Benutzer
  `HKEY_CURRENT_USER` in seinem Profil (`USER.REG`).
- Format REGEDIT4 wie heute `ATREG.REG` (Windows liest und schreibt es
  selbst, mit EDIT bearbeitbar).
- Sicher schreiben: erst `SYSTEM.NEW` ganz schreiben, dann
  `SYSTEM.REG` → `SYSTEM.OLD`, `SYSTEM.NEW` → `SYSTEM.REG` (DosMove).
  Beim Start: fehlt `SYSTEM.REG`, aber `SYSTEM.NEW` ist vollständig
  (Endzeile), gilt diese, sonst `SYSTEM.OLD`. Schreiben 2 s nach der
  letzten Änderung und bei SIG_SHUTDOWN.
- Größe: Text ist etwa doppelt so groß wie ein Binärformat – bei einigen
  hundert Schlüsseln unerheblich.

### Werkzeuge

- `REG.EXE` wie unter NT: `REG QUERY`, `REG ADD`, `REG DELETE`,
  `REG IMPORT`, `REG EXPORT` (auch für Stapeldateien und SETUP).
- `REGEDIT` als GUI-Programm (Baum links, Werte rechts) später.
- `REGIMP` (später, nur bei Bedarf): Einstellungen von einer Windows-
  Platte übernehmen – `SYSTEM.DAT`/`USER.DAT` von Windows 95/98 und
  NT-Hives lesen, nach REGEDIT4 umsetzen. Formate nach Wine
  `misc/registry.c` (X11-Fassung).

## Umstellung (Reihenfolge, jede Stufe für sich nutzbar)

1. **Dienst + Bibliothek + REG.EXE.** GUI.EXE wird Kunde; läuft kein
   Dienst, behält GUI.EXE ihren eigenen Baum wie heute (Rückfall).
   `ATREG.REG` wird beim ersten Start übernommen.
2. **Systemsteuerung, Anzeige, Oberfläche:** WIN.INI-Schlüssel der
   eigenen Programme (Farben, Maus, Tastatur, Land) unter
   `HKEY_CURRENT_USER\Control Panel` wie NT; WIN.INI bleibt für
   Win16-Programme und wird beim Schreiben mitgeführt (wie die
   INI-Zuordnung von NT, `IniFileMapping`).
3. **Netz:** Rechnername, Domäne, Firewall-Regeln, dauerhafte
   Netzlaufwerke (`HKEY_CURRENT_USER\Network` wie NT). Die Dateien werden
   beim ersten Start übernommen und danach nur noch gelesen, falls der
   Dienst fehlt. Schlüssel der Domäne (`DOMAIN.KEY`) bleiben vorerst eine
   eigene Datei – Zugriffsschutz gibt es in der Registry noch nicht.
4. **Profile:** `HKEY_CURRENT_USER` je Benutzer mit LOGON und
   `docs/SYSTEM-DATEN.md`.
5. **7.0:** Der Dienst zieht um oder wird von Wine-advapi32 direkt
   angesprochen; Schnittstelle und Inhalt bleiben.

Nicht in die Registry (bleibt Datei): CONFIG.SYS, AUTOEXEC.CMD,
DOSBOX.INI (je Programm von BOXSHELL in der Box gelesen), AT.LST (eigene
Liste des Dienstes), PANIC.LOG/DMESG.

## Offene Fragen

- Eine Instanz mit TRANSACT reihum oder je Kunde ein Thread? (Speicher
  gegen Wartezeit messen, 386 mit 4 MB.)
- Rechte: Wer darf `HKEY_LOCAL_MACHINE` schreiben? In 6.x gibt es keine
  Benutzerrechte – vorerst jeder, wie Windows 95.
- `NOTIFY` für die Systemsteuerung (GUI liest WIN.INI heute nur beim
  Start und bei WM_WININICHANGE).
- Name des Dienstes (`REGSRV.EXE`) und der Ablage (`SYSTEM.REG`) –
  Vorschlag, beides wählt der Nutzer.

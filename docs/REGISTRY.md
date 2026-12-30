<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Registrierungsdatenbank als Systemdienst (6.x)

Stand: 04.12.2026, Entwurf auf Wunsch des Nutzers („was spricht dagegen,
eine echte Registry schon für 6.x zu nutzen?“), ergänzt um die
Anforderungen von Wine und ReactOS (Frage des Nutzers: „das aktuelle Wine
oder auch ReactOS müssen damit auch umgehen können?“). **Umgesetzt**
in 6.6: Stufe 1 und 2 (05.12.2026), Stufe 3 (10.12.2026), Abschnitte
„Stand Stufe 1“ bis „Stand Stufe 3“; Werkzeug `docs/REGEDIT.md`. Der
Entwurf davor beschreibt den Zustand vor der Umsetzung.

## Ausgangslage (vor der Umsetzung)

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
| `\DOS\SYSTEM\FIREWALL.INI` | Firewall-Regeln (seit 6.6 von REGSRV mitgeführt, Stufe 3) |
| `NETUSE.LST` | dauerhafte Netzlaufwerke (seit 6.6 von REGSRV mitgeführt, `HKCU\Network`) |
| `\DOS\SYSTEM\DOMAIN.KEY` | Domäne, Rechnerschlüssel |
| `\DOS\SYSTEM\HOSTNAME` | Rechnername (seit 6.6 von REGSRV mitgeführt, Stufe 3) |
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

## Anforderungen von Wine und ReactOS (für 7.0)

Weder Wine noch ReactOS lesen die Registry-Dateien selbst. Ihre DLLs
gehen immer über eine Schicht darunter – entscheidend ist deren
Verhalten, nicht das Dateiformat:

- **Wine:** `advapi32` → `kernelbase` → `ntdll` (`NtOpenKey`,
  `NtQueryValueKey`, `NtEnumerateKey` …) → Anfrage an den `wineserver`.
  Den wineserver selbst können wir nicht übernehmen (Unix-Sockets,
  Weitergabe von Dateideskriptoren, `mmap`). In 7.0 lenken wir die
  `Nt*Key`-Aufrufe von `ntdll` auf unseren Dienst; ab `advapi32`
  aufwärts bleibt Wine unverändert.
- **ReactOS:** echter NT-Kernelteil (Configuration Manager, `cmlib`) mit
  regf-Hives; Hives entstehen beim Bauen mit `mkhive` aus `.inf`-
  Dateien. Die Programme und DLLs oben drüber stammen größtenteils von
  Wine und sehen nur die `Nt*`-/Win32-Schnittstelle – für uns gilt also
  dasselbe wie bei Wine. Sollten wir je echte Hives brauchen, ist `cmlib`
  die Vorlage (Lizenz je Datei prüfen).

Daraus folgt für den Dienst (schon in 6.x so anlegen, damit 7.0 nicht
umbauen muss):

1. **Protokoll nach `Nt*Key`**, nicht nach den `Reg*`-Aufrufen von Win32.
   Die Kundenbibliothek für 6.x setzt `Reg*` darauf um (wie `kernelbase`
   bei Wine); in 7.0 hängt `ntdll` direkt am selben Dienst.
2. **Größe:** Ein frisches Wine-Prefix bringt Tausende Schlüssel mit
   (`system.reg` einige MB, vor allem COM-Klassen – nach Erinnerung,
   nachmessen). Die Grenzen von `gui/reg.c` (6.000 Knoten, 64 KB Namen
   und Daten) reichen nicht: Speicher über viele Segmente, Tabellen mit
   32-Bit-Nummern; in 7.0 ohne Grenze.
3. **Unicode-Namen:** Schlüssel- und Wertnamen innen als Unicode (UTF-16
   wie NT), Vergleich ohne Groß/klein nach Unicode (zuerst
   Latin-1/Latin Extended-A/Griechisch/Kyrillisch wie `up_uni` der
   Tastatur, später die volle Tabelle). FAPI-Programme in 6.x bekommen
   ANSI in ihrer Codepage über die vorhandene Umsetzung (Unicode Stufe 1).
   Namen bis 255 Zeichen (Schlüssel) bzw. 16.383 (Werte).
4. **Je Schlüssel:** letzte Schreibzeit (FILETIME), Klasse, Merker
   „flüchtig“ (nur im Speicher, `REG_OPTION_VOLATILE`), symbolischer
   Verweis (`REG_LINK`, z. B. `CurrentControlSet` → `ControlSet001`),
   Platz für eine Sicherheitsbeschreibung (vorerst leer, jeder darf).
5. **Werte:** Typ als DWORD, Daten undurchsichtig – jeder Typ geht durch
   (`REG_SZ`, `REG_EXPAND_SZ`, `REG_MULTI_SZ`, `REG_BINARY`, `REG_DWORD`,
   `REG_QWORD` …). Zeichenketten innen UTF-16 wie NT. Daten über eine
   Nachricht hinaus (NT bis ~1 MB) in Stücken übertragen.
6. **Benachrichtigung** (`NtNotifyChangeKey`) gleich in Stufe 1 – Wine,
   der Explorer und die Systemsteuerung warten darauf.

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
- Speicher: Knoten, Werte, Namen und Daten in Segmenten, die bei Bedarf
  dazukommen (Nummern 32 Bit, Segment = obere Bits); Grenze nur der
  Speicher. Der Baum aus `gui/reg.c` (6.000 Knoten, 64 KB) dient als
  Ausgangspunkt, nicht als Grenze (siehe Anforderungen).

### Protokoll

Eine Nachricht je Aufruf nach den `Nt*Key`-Aufrufen von NT, Antwort mit
NTSTATUS (`STATUS_SUCCESS`, `STATUS_OBJECT_NAME_NOT_FOUND`,
`STATUS_BUFFER_OVERFLOW` …); die Bibliothek setzt für `Reg*` in die
Fehlercodes von Win32 um wie `kernelbase`. Namen und Zeichenketten in
der Nachricht als UTF-16 (die Bibliothek wandelt für 6.x-Programme von
und nach ANSI):

| Befehl | entspricht (NT) | Win32 darüber |
|---|---|---|
| OPEN / CREATE | NtOpenKey / NtCreateKey (Klasse, Optionen) | RegOpenKeyEx / RegCreateKeyEx |
| CLOSE | NtClose | RegCloseKey |
| QUERYVAL / SETVAL | NtQueryValueKey / NtSetValueKey | RegQueryValueEx / RegSetValueEx |
| DELVAL / DELKEY | NtDeleteValueKey / NtDeleteKey | RegDeleteValue / RegDeleteKey |
| ENUMKEY / ENUMVAL | NtEnumerateKey / NtEnumerateValueKey | RegEnumKeyEx / RegEnumValue |
| QUERYKEY | NtQueryKey (Zahl, Längen, Zeit, Klasse) | RegQueryInfoKey |
| FLUSH | NtFlushKey | RegFlushKey |
| NOTIFY | NtNotifyChangeKey (Semaphore, siehe Stufe 6 der IPC) | RegNotifyChangeKeyValue |
| LOAD / UNLOAD / SAVE | NtLoadKey / NtUnloadKey / NtSaveKey (Datei im eigenen Format) | RegLoadKey / RegSaveKey |
| IMPORT / EXPORT | – | `REG IMPORT` / `REG EXPORT` (REGEDIT4/5) |

Daten über eine Nachricht hinaus (Grenze der Pipe, z. B. 4 KB) gehen in
Stücken mit Stelle und Gesamtlänge.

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

Aufteilung wie NT in Hives, je Hive eine Datei; Inhalt im Textformat von
Wine (siehe unten), die Struktur der Hives wie NT:

| Hive (NT) | eingehängt als | Datei |
|---|---|---|
| SYSTEM | `HKEY_LOCAL_MACHINE\SYSTEM` | `\DOS\SYSTEM\CONFIG\SYSTEM.REG` |
| SOFTWARE | `HKEY_LOCAL_MACHINE\SOFTWARE` | `\DOS\SYSTEM\CONFIG\SOFTWARE.REG` |
| DEFAULT | `HKEY_USERS\.DEFAULT` | `\DOS\SYSTEM\CONFIG\DEFAULT.REG` |
| SAM, SECURITY | `HKEY_LOCAL_MACHINE\SAM`, `\SECURITY` | erst mit Benutzerkonten (7.0) |
| NTUSER | `HKEY_USERS\<SID>` | im Profil des Benutzers, `NTUSER.REG` |
| HARDWARE | `HKEY_LOCAL_MACHINE\HARDWARE` | keine – flüchtig, beim Start gefüllt |

- Hives sind die Einheit für LOAD/UNLOAD/SAVE (`NtLoadKey`), Schreiben
  und Wiederherstellen – ein kaputtes SOFTWARE lässt SYSTEM heil.
- Format wie Wine („WINE REGISTRY Version 2“, eigene Umsetzung – neues
  Wine ist LGPL, das Format selbst nicht): ASCII-Datei, Unicode als
  Escape, je Schlüssel Schreibzeit als FILETIME (`#time=` wie neuere
  Wine-Fassungen, entspricht der LastWriteTime von NT), `#class`, `#link`
  für Verweise; flüchtige Schlüssel werden nicht geschrieben. REGEDIT4
  kennt weder Zeiten noch Klassen noch Verweise und ist ANSI – es bleibt
  mit REGEDIT5 (UTF-16) für `REG IMPORT`/`EXPORT` und den Austausch mit
  Windows. Nebeneffekt: `system.reg`/`user.reg` eines Wine-Prefixes
  lassen sich einlesen (Wine teilt anders auf: `system.reg` =
  `HKEY_LOCAL_MACHINE`, `user.reg` = Benutzer). Mit EDIT bearbeitbar.
  `ATREG.REG` (REGEDIT4) wird beim ersten Start übernommen.
- Sicher schreiben je Hive (NT nimmt dafür `.LOG` bzw. bei 3.51 die
  Spiegeldatei `SYSTEM.ALT`): erst `SYSTEM.NEW` ganz schreiben, dann
  `SYSTEM.REG` → `SYSTEM.ALT`, `SYSTEM.NEW` → `SYSTEM.REG` (DosMove).
  Beim Start: fehlt `SYSTEM.REG`, aber `SYSTEM.NEW` ist vollständig
  (Endzeile), gilt diese, sonst `SYSTEM.ALT`. Schreiben 2 s nach der
  letzten Änderung und bei SIG_SHUTDOWN.
- Größe: Text ist etwa doppelt so groß wie ein Binärformat – bei einigen
  hundert Schlüsseln unerheblich, bei einem Wine-Prefix einige MB.

### Baum wie NT

- `HKEY_LOCAL_MACHINE\SYSTEM`: `ControlSet001`, `Select` (Current,
  Default, LastKnownGood), `CurrentControlSet` als Verweis
  (`REG_LINK`) auf den gewählten Satz. Ein zweiter Satz
  (`ControlSet002` = „letzte als funktionierend bekannte“) erst, wenn
  Treiber/Dienste dort stehen – heute steht das Starten in der
  CONFIG.SYS. Darunter `Control` (u. a. `ComputerName`, `TimeZoneInformation`,
  `Nls`) und `Services\<Name>` (z. B. `Services\VESA\Device0`, wie die
  Anzeige seit 04.12.2026, `Services\Tcpip\Parameters` für das Netz).
- `HKEY_LOCAL_MACHINE\SOFTWARE`: `Classes` (= `HKEY_CLASSES_ROOT`, Verweis
  wie NT), `Microsoft\Windows NT\CurrentVersion` und
  `Microsoft\Windows\CurrentVersion` mit den Werten, die Programme
  abfragen (Version, Pfade) – nötig für Wine/Win32, Inhalt beim Anlegen
  aus einer Vorlage wie `wine.inf` bzw. `hivesft.inf` von ReactOS.
  Eigene Einstellungen unter `SOFTWARE\AT-DOS\…`, dort auch
  `Windows-Version`: Dateiname eines 32-Bit-Programms = DWORD 400h meldet ihm
  Windows 95, 0 meldet Win32s; ohne Eintrag entscheidet der Kopf der EXE
  (6.8, `docs/WIN32S.md` „Stand C3“).
- `HKEY_LOCAL_MACHINE\HARDWARE`: flüchtig, beim Start des Dienstes aus
  DosSysInfo/DosBusInfo gefüllt (`DESCRIPTION\System`, CPU, PCI, wie
  NTDETECT unter NT) – MSD und Win32-Programme lesen dort.
- `HKEY_CURRENT_USER` = Verweis auf `HKEY_USERS\<SID>` des angemeldeten
  Benutzers (bis es Profile gibt: `.DEFAULT`); `HKEY_CURRENT_CONFIG` =
  Verweis auf `SYSTEM\CurrentControlSet\Hardware Profiles\Current`.
- Sicherheitsbeschreibung je Schlüssel wie NT: in 6.x eine gemeinsame
  Vorgabe je Hive, nicht geprüft (jeder darf, wie Windows 95); geprüft
  ab 7.0 mit Benutzerkonten. Format schon jetzt das von NT
  (SECURITY_DESCRIPTOR, selbstbezüglich), damit nichts umgewandelt
  werden muss.

### Werkzeuge

- `REG.EXE` wie unter NT: `REG QUERY`, `REG ADD`, `REG DELETE`,
  `REG IMPORT`, `REG EXPORT` (auch für Stapeldateien und SETUP).
- `REGEDIT.EXE` (Baum links, Werte rechts; Kommandozeile, Textmodus und
  Fenster in der GUI, 15.12.2026): `docs/REGEDIT.md`. Dafür im Dienst
  `RQ_RENAME` (Schlüssel umbenennen wie `NtRenameKey`), `RQ_ENUMKEY`
  meldet in `b`, ob es Unterschlüssel gibt, Export von `HKEY_ROOT_NT`
  gibt alles aus.
- `REGIMP` (später, nur bei Bedarf): Einstellungen von einer Windows-
  Platte übernehmen – `SYSTEM.DAT`/`USER.DAT` von Windows 95/98 und
  NT-Hives lesen, nach REGEDIT4 umsetzen. Formate nach Wine
  `misc/registry.c` (X11-Fassung).

## Stand Stufe 1 (05.12.2026)

Gebaut und in QEMU geprüft; der Kernelfix beim Neustart zusätzlich in 86Box 386DX/40 (REGSRV + GUI, Strg+Alt+Entf: alles geschrieben):

- `apps/task_regsrv.c` -> `\DOS\SYSTEM\REGSRV.EXE`, gestartet über
  `RUN=REGSRV.EXE` (mitgelieferte CONFIG.SYS). Ein Thread bedient
  `\PIPE\REGISTRY` (Nachrichtenbetrieb, eine Instanz, Kunden je Aufruf
  über DosCallNmPipe, kein Zustand je Kunde); ein zweiter schickt 2 s
  nach der letzten Änderung `RQ_FLUSH`. SIG_SHUTDOWN und `REGSRV /STOP`
  sichern und beenden. Protokoll in `include/regproto.h` (Befehle nach
  `Nt*Key`, NTSTATUS, Handles = Knoten | Generation << 16).
- Baum wie NT: `\Registry\Machine\{SYSTEM, SOFTWARE, HARDWARE}` (HARDWARE
  flüchtig), `\Registry\User\.DEFAULT`; `HKEY_CLASSES_ROOT` =
  `SOFTWARE\Classes`, `HKEY_CURRENT_USER` = `.DEFAULT`, `CurrentControlSet`
  ist ein Verweis (`SymbolicLinkValue`, REG_LINK) auf `ControlSet001`.
  Namen UTF-16 ohne Groß/klein, Unterschlüssel sortiert, Werte in der
  Reihenfolge des Anlegens, FILETIME je Schlüssel, Klasse.
- Ablage je Hive als Text im Format von Wine (`WINE REGISTRY Version 2`,
  `#time=`, `#class=`, `#link`) in `\DOS\SYSTEM\CONFIG\SYSTEM.REG`,
  `SOFTWARE.REG`, `DEFAULT.REG`; geschrieben nach `.NEW`, die alte Datei
  wird `.ALT`, dann umbenannt (Abbruch zwischen den beiden Umbenennungen:
  fehlt `.REG`, lädt der Dienst die schon vollständige `.NEW`, sonst
  `.ALT`).
- Erster Start: Vorgaben (Microsoft\Windows[ NT]\CurrentVersion,
  ControlSet001, AT-DOS) und Übernahme von `ATREG.REG` der Oberfläche
  (`%WINDIR%`, sonst `X:\DOS\ATREG.REG`, bei alten Installationen
  `X:\DOS\GUI\ATREG.REG`).
- `apps/regcli.c`/`regcli.h`: Bibliothek mit `rc_*` und den Win32-Namen
  als Makros, ANSI = Windows-1252, wahlweise OEM (437/850), Fehler als
  Win32-Codes; läuft kein Dienst: `ERROR_SERVICE_NOT_ACTIVE` (gemerkt,
  kein Warten bei jedem Aufruf). GUI.EXE bindet sie mit eigenem Segment
  ein (`RC_SEGDS` – DGROUP der GUI ist voll) und leitet die SHELL-Reg*-
  Aufrufe, `GUI /REG` und `RegGetDword`/`RegSetDword` an den Dienst.
- `REG.EXE` (`apps/task_reg.c`): QUERY [/v Name | /ve] [/s], ADD [/v|/ve]
  [/t Typ] [/d Daten] [/f], DELETE [/v|/ve|/va] [/f], IMPORT, EXPORT,
  FLUSH; Hauptschlüssel lang oder kurz (HKLM, HKCU, HKCR, HKU).
  Einlesen: REGEDIT4 und REGEDIT von Windows 3.1 (auch Löschen mit `-`).

Dabei gefunden (Kernel, alter Fehler): Strg+Alt+Entf hing für immer und
schrieb nichts, wenn ein Programm SIG_SHUTDOWN abfängt (REGSRV) und der
gerade laufende Task in einem Treiber oder auf eine Pipe wartete (GUI) –
der Neustart läuft auf dessen Stapel, `schedule_next` kam nie zurück, und
mit CLI aus dem Treiber lief die Uhr nicht weiter (auch die 5-s-Frist
nicht, `reboot_count` ist da schon 0). `system_down` setzt den Task jetzt
bereit und gibt die Interrupts frei.

Start bei Bedarf (08.12.2026, Wunsch des Nutzers: ohne Oberfläche soll
REGSRV keine 322 KB belegen): die mitgelieferte CONFIG.SYS startet REGSRV
nicht mehr. `apps/regcli.c` startet es beim ersten gescheiterten Aufruf
wie Wine seinen wineserver – `X:\DOS\SYSTEM\REGSRV.EXE /AUTO` losgelöst
(EXEC_DETACH), X = Laufwerk von COMSPEC – und wiederholt den Aufruf bis
15 s, bis die Pipe steht. Die Texte stehen als Konstanten im Code (DGROUP
von GUI.EXE darf nicht wachsen). `/AUTO` legt die Standard-Handles auf
NUL, damit REGSRV keine geerbte Umleitung (`REG … > DATEI`) offen hält.
Einmal gestartet läuft der Dienst bis zum Herunterfahren. `RUN=REGSRV.EXE`
geht weiter. In QEMU geprüft: nach dem Start kein REGSRV (MEM /C), REG ADD
mit Umleitung startet ihn, REG QUERY danach, GUI startet ihn ebenso.

Grenzen von Stufe 1: `RQ_NOTIFY` fehlt; höchstens 65.535
Schlüssel und Werte, ein Wert bis knapp 64 KB; REGEDIT5 (UTF-16) wird
nicht eingelesen; Sicherheitsbeschreibungen noch nicht; ohne Diskette 3
(Start von Diskette 1) findet regcli REGSRV.EXE nicht, die Oberfläche
nimmt dann ATREG.REG.

## Stand Stufe 2 (05.12.2026)

INI-Zuordnung der WIN.INI wie NT (`IniFileMapping\win.ini`) in der
Oberfläche (`gui/ini.c` `ini_map`, Hilfen `reg_get_str`/`reg_set_str` in
`gui/reg.c`) – gilt für jeden Aufruf von Get/WritePrivateProfileString,
also für eigene FX-Programme (Systemsteuerung) und Win16-Programme:

| WIN.INI | Registry |
|---|---|
| `[colors]` | `HKEY_CURRENT_USER\Control Panel\Colors` |
| `[desktop]` | `…\Control Panel\Desktop` |
| `[intl]` | `…\Control Panel\International` |
| `[sounds]` | `…\Control Panel\Sounds` |
| `[windows]` DoubleClickSpeed, SwapMouseButtons | `…\Control Panel\Mouse` |
| `[windows]` KeyboardSpeed, KeyboardDelay | `…\Control Panel\Keyboard` |
| `[windows]` Beep | `…\Control Panel\Sound` |
| `[windows]` übrige | `HKEY_CURRENT_USER\Software\Microsoft\Windows NT\CurrentVersion\Windows` |

Lesen eines Schlüssels: zuerst die Registry (sie gilt wie bei NT), fehlt
er dort, die WIN.INI. Schreiben: Registry und WIN.INI (Win16-Programme,
die die Datei selbst lesen, und der Rückfall ohne REGSRV sehen dasselbe).
Einen ganzen Abschnitt lesen (Schlüssel 0) geht nur über die Datei.
Übernommen wird nichts beim ersten Start – was nur in der WIN.INI steht,
gilt weiter, bis es einmal geschrieben wird; wer danach die WIN.INI von
Hand ändert, muss den Wert in der Registry löschen (`REG DELETE`). Ohne
Dienst landen die Werte im eigenen Baum der Oberfläche (ATREG.REG).
In QEMU geprüft: Systemsteuerung → Tastatur schreibt
`HKCU\Control Panel\Keyboard` und die WIN.INI; `REG ADD "HKCU\Control
Panel\Colors" /v AppWorkspace /d "0 128 0"` vor dem Start färbt den
Arbeitsbereich grün, obwohl die WIN.INI nichts enthält.

## Stand Stufe 3 (10.12.2026): Einzeldateien mitführen

Grundsatz (Wunsch des Nutzers vom 08.12.2026: ohne Oberfläche belegt
REGSRV keinen Speicher): Was beim Start ohne Dienst gebraucht wird,
bleibt auch als Datei liegen, die Registry ist die Stelle zum Ändern.
REGSRV führt die Datei mit (`mir[]` in `apps/task_regsrv.c`, wie die
WIN.INI in Stufe 2): nach jedem Sichern des SYSTEM-Hives schreibt er
sie neu, wenn sie abweicht; beim Start des Dienstes gilt die Datei, wenn
sie abweicht (dann wurde sie geändert, während kein Dienst lief) oder
der Wert fehlt (Übernahme beim ersten Start). So sind Datei und Registry
immer gleich, und der Start (`HOSTNAME /LOAD` in AUTOEXEC.CMD) braucht
keinen Dienst.

- **Rechnername**: `HKLM\SYSTEM\CurrentControlSet\Control\ComputerName\
  ComputerName`, Wert `ComputerName` (wie NT) ↔ `\DOS\SYSTEM\HOSTNAME`
  (bzw. `%ETC%\HOSTNAME`). `HOSTNAME Name` schreibt die Datei und, wenn
  REGSRV läuft, auch die Registry – gestartet wird er dafür nicht
  (`rc_nostart()` in regcli.c). `REG ADD` dort ändert die Datei mit.

In QEMU geprüft: `HOSTNAME PC1` ohne Dienst → `REG QUERY` (startet ihn)
zeigt PC1; `HOSTNAME PC2` mit Dienst → Registry und Datei PC2; `REG ADD
… /d PC3` → Datei nach 2 s PC3, `HOSTNAME /LOAD` setzt PC3; nach
Neustart `HOSTNAME PC4` ohne Dienst → `REG QUERY` zeigt PC4.

- **Firewall-Regeln**: `HKLM\SYSTEM\CurrentControlSet\Services\ATFW\
  Parameters`, Wert `Rules` (REG_MULTI_SZ, eine Regel je Zeichenkette)
  ↔ `\DOS\SYSTEM\FIREWALL.INI`. In die Registry kommen nur die Regeln
  (Zeilen außer Leerzeilen, `;` und `REM`); schreibt REGSRV die Datei
  zurück, bleiben deren Kommentare vorn stehen, die Regeln folgen. Wirksam
  wird eine Änderung wie bisher mit `FIREWALL /LOAD` (bzw. beim Start).
  Puffer 4 KB wie in FIREWALL.EXE (DGROUP von REGSRV 33 KB).
- **Codecs** (6.9, 30.12.2026): `HKLM\SYSTEM\CurrentControlSet\Control\
  MediaCodecs`, Wert `Modules` (REG_MULTI_SZ, ein Modul je Zeichenkette)
  ↔ `\DOS\SYSTEM\CODECS.INI`, wie die Firewall-Regeln, aber immer in
  `\DOS\SYSTEM` statt in `%ETC%` (`docs/CODEC.md` „Codec-Dienst“).

In QEMU geprüft: erster Start mit einer Regel in der Datei → `REG QUERY`
zeigt sie; `REG ADD … /t REG_MULTI_SZ /s ~ /d "ALLOW A.EXE TCP 1~LOG
OFF"` → Datei nach 5 s mit allen Kommentaren und den zwei Regeln; Regel
in der Datei ergänzt, Neustart → Registry hat drei Regeln. Dabei
korrigiert: `REG QUERY` hängte an jede REG_MULTI_SZ ein `\0` an.

- **Gemerkte Netzlaufwerke** (`netuse_in`/`netuse_out`): wie NT je
  Verbindung ein Schlüssel `HKCU\Network\<L>` (L = Buchstabe, Drucker
  `LPT1`..`LPT3`) mit `RemotePath`, `UserName`, `ProviderName`
  („Microsoft Windows Network“), `ConnectionType` (1 Laufwerk, 2 Drucker)
  und AT-DOS-eigen `NoSign` (DWORD, `/NOSIGN`); die Vorgabe
  `PERSISTENT=YES|NO` als `SaveConnections` („yes“/„no“) unter
  `HKCU\Software\Microsoft\Windows NT\CurrentVersion\Network\
  Persistent Connections` ↔ `\DOS\SYSTEM\NETUSE.LST` (immer dort, wie
  NET.EXE, nicht `%ETC%`). HKCU ist bei uns `HKU\.DEFAULT` (Hive
  DEFAULT); die Datei wird nach dem Sichern von DEFAULT nachgezogen.
  Verglichen wird in einer einheitlichen Form (Kopfzeile, dann
  `L: \\Rechner\Freigabe [/USER:x] [/NOSIGN]`), unbekannte Schalter
  gehen beim Umweg über die Registry verloren. NET.EXE liest und schreibt
  weiter die Datei (kein Dienst nötig).

In QEMU geprüft: NETUSE.LST mit P: (/USER:) und LPT1: → `REG QUERY
HKCU\Network /s` zeigt beide wie NT, SaveConnections „yes“; `REG ADD`
Q: mit NoSign, `REG DELETE` LPT1 → Datei nach 5 s `P:`, `Q: … /NOSIGN`,
`NET USE` zeigt P: und Q: „Getrennt“; Datei mit PERSISTENT=NO und R:
statt Q:, Neustart → Registry P:, R:, SaveConnections „no“.

## Gruppenrichtlinien: `Software\Policies` (10.12.2026)

Wie NT schreibt GPUPDATE die Registrierungsrichtlinien (`Registry.pol`
der GPOs) nach `HKLM\Software\Policies` (Computerkonfiguration) und
`HKCU\Software\Policies` (Benutzerkonfiguration); beide Bäume werden bei
jedem Lauf geleert und neu geschrieben, eigene Werte gehören also nicht
dorthin. Programme lesen ihre Richtlinie dort und haben sie Vorrang vor
eigenen Einstellungen; erster Abnehmer ist FIREWALL
(`…\Microsoft\WindowsFirewall`), dazu CMD (DisableCMD), REG
(DisableRegistryTools), TASKMGR/TASKMAN (DisableTaskMgr) unter
`Software\Microsoft\Windows\CurrentVersion\Policies\System` – auch
diesen Schlüssel leert GPUPDATE – und SNTP (W32Time). Kleine Programme
lesen mit `apps/polcli.c` statt der ganzen regcli. Einzelheiten `docs/NETZWERK.md`
„Registrierungsrichtlinien und Firewall aus der Gruppenrichtlinie“.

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
5. **7.0:** `ntdll` von Wine/ReactOS spricht die `Nt*Key`-Aufrufe direkt
   über den Dienst (statt wineserver bzw. Kernel); Protokoll, Inhalt und
   Ablage bleiben. Ein frisches Prefix (wine.inf) lässt sich per LOAD
   oder Einlesen von `system.reg` übernehmen.

Nicht in die Registry (bleibt Datei): CONFIG.SYS, AUTOEXEC.CMD,
DOSBOX.INI (je Programm von BOXSHELL in der Box gelesen), AT.LST (eigene
Liste des Dienstes), PANIC.LOG/DMESG.

## Entscheidungen (nach NT, 04.12.2026)

Vorgabe des Nutzers zu den offenen Fragen: „näher an NT orientieren“.

- **Unicode innen UTF-16** wie NT (Namen und REG_SZ-Daten); Vergleich der
  Namen ohne Groß/klein über eine Großbuchstabentabelle wie
  `RtlUpcaseUnicodeChar` (zuerst die Bereiche von `up_uni`, später die
  volle Tabelle von NT/Wine `l_intl.nls`).
- **Zeiten als FILETIME** (100 ns seit 1601) je Schlüssel, in der Datei
  als `#time=` wie neuere Wine-Fassungen.
- **Hives und Baum wie NT** (siehe Ablage, Baum wie NT); Hauptschlüssel
  und Verweise wie NT, `HKEY_CLASSES_ROOT` und `HKEY_CURRENT_USER` sind
  Verweise.
- **Rechte**: Sicherheitsbeschreibungen im Format von NT von Anfang an
  gespeichert, geprüft erst ab 7.0.
- **Fehler** als NTSTATUS im Protokoll, Win32-Codes nur in der Bibliothek.

## Offene Fragen

- Ablage als Text (Format von Wine) oder als echte NT-Hive (regf, Blöcke
  zu 4 KB, Vorlage `cmlib` von ReactOS – Lizenz je Datei prüfen)? Text
  ist mit EDIT reparierbar und einfacher; regf wäre ganz NT (Hives
  zwischen AT-DOS und Windows NT/ReactOS austauschbar, LOAD einer
  fremden Hive ohne Umweg) und braucht Journal (`.LOG`) gegen Abbrüche.
  Vorschlag: Text in 6.x, regf als Wahl für 7.0 – Protokoll und Baum sind
  davon unabhängig.
- Eine Instanz mit TRANSACT reihum oder je Kunde ein Thread? (Speicher
  gegen Wartezeit messen, 386 mit 4 MB.) Bei NT liegt die Registry im
  Kernel; das kommt für 6.x nicht in Frage (DGROUP voll), für 7.0 ist es
  eine Option.
- `NOTIFY` für die Systemsteuerung (GUI liest WIN.INI heute nur beim
  Start und bei WM_WININICHANGE).
- Name des Dienstes (`REGSRV.EXE`) und der Ablage (`\DOS\SYSTEM\CONFIG`)
  – Vorschlag, beides wählt der Nutzer.

## Texte über die ...Ex-Aufrufe (27.12.2026)

Der Dienst hält Texte in UTF-16. `RegSetValueEx`, `RegQueryValueEx` und
`RegEnumValue` der Oberfläche (Win16 und Win32) reichten die Bytes des
Programms unverändert weiter: ein so geschriebener Text war für
`RegQueryValue`, REGEDIT und OLE unlesbar („????“), etwa die Klassen, die
MFC-Programme beim Start eintragen. `apps/regcli.c` setzt `REG_SZ`,
`REG_EXPAND_SZ` und `REG_MULTI_SZ` jetzt um, wenn es mit `-DRC_ANSI`
übersetzt ist (nur für die GUI, `build.sh`), auch die Längen und
`ERROR_MORE_DATA`. Die eigenen Programme arbeiten weiter in UTF-16.
Werte, die eine ältere Fassung so abgelegt hat, bleiben falsch, bis das
Programm sie neu schreibt. Steckt auch in 6.7.1. Prüffälle `reg.*` in
W32KTEST.

## Verlauf aus CLAUDE.md

Aus CLAUDE.md hierher verschoben (08.12.2026, Wunsch des Nutzers: CLAUDE.md
nur noch mit Regeln und Verweisen). Text unverändert, Reihenfolge wie dort.

- **Registry als Systemdienst** (Frage des Nutzers, 04.12.2026; Stufe 1
  erledigt 05.12.2026 – REGSRV, regcli, REG.EXE, GUI als Kunde, Stand in
  `docs/REGISTRY.md` „Stand Stufe 1“; Test /tmp/claude-0/o43/xrun.sh; dabei
  Kernel: Strg+Alt+Entf hing, wenn der laufende Task wartete – system_down
  setzt ihn bereit + STI; Stufe 2 erledigt 05.12.2026 – WIN.INI-Zuordnung wie NT IniFileMapping, `gui/ini.c` `ini_map`, Registry gilt, WIN.INI mitgeführt, „Stand Stufe 2“; als Nächstes True Color):
  `docs/REGISTRY.md` – Dienst `REGSRV.EXE` im Ring 3 über
  `\PIPE\REGISTRY` wie wineserver, Protokoll nach den `Nt*Key`-Aufrufen
  (damit ntdll von Wine/ReactOS in 7.0 direkt dranhängt; Unicode-Namen,
  Zeit/Klasse/Verweise je Schlüssel, ohne feste Größe; Entscheidung des
  Nutzers: nah an NT – UTF-16, FILETIME, Hives und Baum wie NT,
  Sicherheitsbeschreibungen gespeichert, geprüft ab 7.0), Ablage je Hive
  als Text im Format von Wine (sicher geschrieben; regf offen für 7.0), Kundenbibliothek mit
  Win32-Namen, `REG.EXE`; CONFIG.SYS
  bleibt fürs Starten; Einzeldateien (Netz, Firewall, Systemsteuerung)
  Schritt für Schritt umstellen.

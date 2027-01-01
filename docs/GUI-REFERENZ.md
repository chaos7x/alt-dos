<!-- SPDX-License-Identifier: GPL-2.0-or-later WITH eCos-exception-2.0 -->
# GUI-Referenz

Alle Funktionen für eigene Programme der Oberfläche: Aufruf in C, Ergebnis,
was man dabei falsch machen kann. Die Namen stehen in `atgui.h`, der Code in
`atgui.lib`. Nachrichten, Stile und Konstanten haben Namen, Zahlen und
Bedeutung wie unter Windows 3.1; wer dafür programmiert hat, findet sich
sofort zurecht. Diese Referenz beschreibt vor allem, was anders ist.

Die Aufrufe des Systems (Dateien, Speicher, Threads) stehen in der
FAPI-Referenz. Sie gelten in Programmen der Oberfläche genauso.

## Grundlagen

### Ein vollständiges Programm

```c
static long fenster(HWND h, WORD m, WORD wp, DWORD lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    switch (m) {
    case WM_PAINT:
        dc = GuiBeginPaint(h, &ps);
        GuiTextOut(dc, 10, 10, "Hallo", -1);
        GuiEndPaint(h, &ps);
        return 0;
    case WM_DESTROY:
        GuiPostQuitMessage(0);
        return 0;
    }
    return GuiDefWindowProc(h, m, wp, lp);
}

void main(void)
{
    HWND h;
    if (!GuiInit("HALLO")) {
        puts("HALLO braucht die Oberfl\x84" "che (GUI).\r\n");
        DosExit(1);
    }
    GuiRegisterClass("Hallo", fenster, 0, GuiGetStockObject(WHITE_BRUSH), 0, 0);
    h = GuiCreateWindow(0, "Hallo", "Hallo", WS_OVERLAPPEDWINDOW,
                        CW_USEDEFAULT, 0, 300, 200, 0, 0, 0);
    GuiShowWindow(h, SW_SHOWNORMAL);
    GuiRun();
    GuiTerm();
}
```

Gebaut wird es mit `mkfx --gui` (im Beispiel-Makefile `GUI = 1`; mit `--text`
dazu, wenn es ohne Oberfläche im Textmodus läuft: CMD startet sie dann nicht) und
`atgui.lib`. Mindestens 8 KB Stapel (`--stack=8192`, das Makefile setzt es):
die Fensterprozedur kann mitten in einem Aufruf wieder gerufen werden. Menü
und Dialog zeigt das Beispiel `beispiel\fenster`.

### Versionen

Eigene Programme für die Oberfläche gibt es ab AT-DOS 5.6 / 6.5 (5.6 auf dem
286, 6.5 ab dem 386). Vollständig ist die Schnittstelle in 6.7. Einen Aufruf,
den die laufende Oberfläche nicht kennt, beantwortet sie mit 0; `DosGetVersion`
fragt die Version ab. Ab wann es gibt, was später dazukam:

| Aufrufe | ab |
|---|---|
| Zwischenablage (Abschnitt „Zwischenablage“), `GuiUnregisterClass` | 6.7 (nicht auf 5.x) |
| `GuiFontList`, `GuiChooseFont` | 6.8 |
| `GuiWinHelp` | 6.8 |
| `GuiJournalRecord`, `GuiJournalRead`, `GuiJournalPlay`, `GuiJournalWindow`, `GuiJournalFind` | 6.8 |
| `GuiAbout` | 6.7 |
| `GuiSetHotKey`, `GuiExecDir`, `GuiCmdIcon`, `GuiShowCursor`, `GuiSetCaretBlinkTime`, `GuiSysParam` | 5.7 / 6.7 |
| `GuiCreateDC`, `GuiStartDoc`, `GuiStartPage`, `GuiEndPage`, `GuiEndDoc`, `GuiGetCharWidth`, `GuiSetDIBitsToDevice`, `GuiStretchDIBits`, `GuiScrollWindow`, `GuiSetSysColors`, `GuiChangeDisplay`, `GuiGetDoubleClickTime`, `GuiSetDoubleClickTime`, `GuiSwapMouseButton`, `GuiTaskInfo`, `GuiEndTask`, `GuiRegGetDword`, `GuiRegSetDword`, `GuiPlaySound`, `GuiMciSend`, `GuiMciError` | 5.6 / 6.6 |

### Wie die Aufrufe arbeiten

Das Programm ist ein eigener Prozess. Fenster, Schriften und Bitmaps
gehören der Oberfläche `GUI.EXE`, das Programm hat nur Griffe (Zahlen).
Jeder Aufruf geht als Auftrag dorthin. Daraus folgt:

- **Aufrufe ohne Ergebnis werden gesammelt.** Alles, was `void`
  zurückgibt, dazu `GuiPostMessage` und `GuiTranslateMessage`, wartet, bis
  ein Aufruf mit Ergebnis folgt. Das macht Zeichnen schnell. Wer danach
  lange rechnet, ruft vorher `GuiFlush()`, sonst erscheint das Gezeichnete
  erst später.
- **Gesammelte Aufrufe melden keine Fehler.** Ein falscher Griff bleibt
  ohne Wirkung.
- **Jeder Aufruf mit Ergebnis kann die Fensterprozedur aufrufen**, noch
  bevor er zurückkehrt. `GuiCreateWindow` ruft sie mit `WM_CREATE`, ein
  Dialog mit allem, was währenddessen ankommt, auch mit `WM_PAINT` des
  Hauptfensters. Globale Variablen vorher in einen gültigen Zustand
  bringen.
- **Wer 5 Sekunden lang weder ruft noch antwortet, gilt als hängend.**
  Die Oberfläche läuft weiter und beantwortet seine Nachrichten mit 0, der
  Task-Manager zeigt ihn als hängend an. Lange Arbeit in einen Thread
  legen oder zwischendurch `GuiPeekMessage` rufen.
- **Nur ein Thread darf `Gui...`-Funktionen aufrufen**, und zwar der, der
  `GuiInit` gerufen hat. Andere Threads rechnen und melden sich über
  gemeinsame Variablen oder Semaphore.
- **Endet die Oberfläche, endet das Programm.** Es wird mit `DosExit`
  beendet und kommt aus dem Aufruf nicht zurück. Vorher kommen
  `WM_QUERYENDSESSION` und `WM_ENDSESSION`.

### Zeichensatz

Texte der Oberfläche sind ANSI (Latin-1), Texte des FAPI haben die
DOS-Codepage 437 oder 850. Dateinamen aus `DosFindFirst` deshalb vor dem
Anzeigen mit `GuiOemToAnsi` umrechnen und Eingaben vor `DosOpen` mit
`GuiAnsiToOem`. Im Quelltext: ä `\xE4`, ö `\xF6`, ü `\xFC`, Ä `\xC4`,
Ö `\xD6`, Ü `\xDC`, ß `\xDF`.

### Zeiger und Längen

Übergeben werden nahe Zeiger ins eigene Datensegment. Fernzeiger nehmen nur
die Bildfunktionen und die Zwischenablage. Die Daten werden kopiert, das
Programm darf seinen Puffer sofort wieder benutzen.

Alle Daten eines Aufrufs müssen zusammen in rund 20 KB passen, geprüft wird
das nicht. Längere Texte gehen in Stücken: lesen mit `GuiGetTextPart`,
schreiben mit `EM_REPLACESEL`.

Zeiger in `lp` sind in der Fensterprozedur Fernzeiger und gelten nur, bis
sie zurückkehrt. Sie kommen nur bei diesen Nachrichten an: `WM_CREATE`,
`WM_NCCREATE`, `WM_SETTEXT` (bis 2048 Byte), `WM_GETTEXT` (bis 4096 Byte),
`WM_GETMINMAXINFO`, `WM_DRAWITEM` und `WM_MEASUREITEM`. In eigenen
Nachrichten nur Zahlen schicken, keine Zeiger.

### Grenzen

Diese Plätze teilen sich alle Programme der Oberfläche:

| Was | Anzahl |
|---|---|
| Programme zugleich | 12 |
| Fenster samt Steuerelementen | 96 |
| Fensterklassen | 96 |
| Zeitgeber | 16 |
| globale Tastenkombinationen | 32 |
| Gerätekontexte (HDC) | 64 |
| Zeichenobjekte (Stift, Pinsel, Schrift, Bitmap) | 1024 |

Deshalb Zeitgeber, HDC und Objekte zurückgeben und das Ergebnis jedes
Erzeugers auf 0 prüfen. Je Programm kommen dazu: 64 Fenster- und
Dialogprozeduren und 64 eigene Byte je Fenster.

## Verbindung

### GuiInit, GuiTerm

- `r = GuiInit(name)`: verbindet das Programm mit der Oberfläche. Ergebnis
  1, oder 0, wenn sie nicht läuft oder der Speicher fehlt. Bei
  Speichermangel zeigt die Oberfläche selbst eine Meldung. `name` (bis 9
  Zeichen) steht im Task-Manager.
- `GuiTerm()`: schickt Gesammeltes ab und trennt die Verbindung. Offene
  Fenster verschwinden. Danach keine `Gui...`-Funktion mehr rufen.

`GuiInit` ist der erste Aufruf des Programms. Strg+C beendet es danach nicht
mehr, sondern kommt als Taste an.

### GuiRun

- `r = GuiRun()`: die übliche Nachrichtenschleife. Sie kehrt nach
  `GuiPostQuitMessage(n)` zurück und liefert `n`.

Eine eigene Schleife braucht nur, wer nicht modale Dialoge bedient oder
nebenher arbeitet:

```c
void schleife(HWND dialog)
{
    MSG m;
    while (GuiGetMessage(&m, 0, 0, 0))
        if (!dialog || !GuiIsDialogMessage(dialog, &m)) {
            GuiTranslateMessage(&m);
            GuiDispatchMessage(&m);
        }
}
```

### GuiFlush

- `GuiFlush()`: schickt gesammelte Aufrufe sofort ab und wartet, bis sie
  ausgeführt sind.

### GuiProc, GuiInstance

- `p = GuiProc(f)`: meldet die Prozedur `f` an und liefert die Kennung, mit
  der die Oberfläche sie aufruft; 0, wenn alle 64 Plätze belegt sind.
  Gebraucht wird sie nur für `GuiSetWindowLong(h, GWL_WNDPROC, ...)`.
- `r = GuiInstance()`: `hInstance` des Programms bei der Oberfläche.

### GuiOemToAnsi, GuiAnsiToOem

- `GuiOemToAnsi(s, d)`: Codepage des Systems nach ANSI.
- `GuiAnsiToOem(s, d)`: ANSI in die Codepage des Systems.

`d` darf gleich `s` sein. Zeichen ohne Gegenstück werden zu `?`, etwa die
Rahmenzeichen.

## Fenster

### GuiRegisterClass, GuiUnregisterClass

- `r = GuiRegisterClass(name, proc, style, bg, icon, cbwnd)`: meldet eine
  Fensterklasse an. `style` aus `CS_*`, `bg` Pinsel für den Hintergrund
  oder `COLOR_*` + 1 (0: das Programm löscht selbst), `icon` aus
  `GuiExtractIcon` oder 0, `cbwnd` eigene Byte je Fenster (bis 64).
  Ergebnis 0, wenn das Programm den Namen schon angemeldet hat oder die
  Tabelle voll ist.
- `r = GuiUnregisterClass(name)`: meldet sie ab. Ergebnis 0, wenn sie
  unbekannt ist oder es noch ein Fenster davon gibt.

Der Name darf bis zu 47 Zeichen haben. Er gilt nur im eigenen Programm, zwei
Programme dürfen denselben benutzen. Mauszeiger ist der Pfeil, einen anderen
setzt man bei `WM_SETCURSOR`.

### GuiCreateWindow, GuiCreateChild, GuiCreateWindowD

- `h = GuiCreateWindow(ex, cls, title, style, x, y, cx, cy, parent, menu_or_id, param)`:
  legt ein Fenster an. `cls` ist eine eigene Klasse oder ein Steuerelement
  (`BUTTON`, `EDIT`, `STATIC`, `LISTBOX`, `COMBOBOX`, `SCROLLBAR`).
  `menu_or_id` ist bei Hauptfenstern das Menü, bei Kindfenstern
  (`WS_CHILD`) die Kennung. `param` steht bei `WM_CREATE` in
  `lpCreateParams`. Ergebnis 0 bei einem Fehler oder wenn `WM_CREATE` mit
  -1 antwortet.
- `GuiCreateChild(cls, title, style, x, y, cx, cy, parent, id)`: ein
  Steuerelement ohne Ergebnis, dafür gesammelt. Bei vielen Knöpfen deutlich
  schneller; den Griff liefert bei Bedarf `GuiGetDlgItem`.
- `h = GuiCreateWindowD(ex, cls, title, style, x, y, cx, cy, parent, menu_or_id, data, n)`:
  wie `GuiCreateWindow`, `lpCreateParams` zeigt auf eine Kopie von `n`
  Byte. Nur für eingebaute Klassen: das eigene Programm kann den Zeiger
  nicht benutzen.

Ein Fenster erscheint erst mit `GuiShowWindow` oder dem Stil `WS_VISIBLE`.
`CW_USEDEFAULT` als `x` oder `cx` überlässt Lage oder Größe der Oberfläche.

### GuiDestroyWindow

- `r = GuiDestroyWindow(h)`: zerstört ein Fenster samt Kindern und Popups.
  Es bekommt `WM_DESTROY`. Ergebnis 0 bei falschem Griff.

### GuiShowWindow, GuiUpdateWindow

- `r = GuiShowWindow(h, cmd)`: zeigt oder versteckt ein Fenster (`SW_*`).
  Ergebnis: war es vorher sichtbar?
- `GuiUpdateWindow(h)`: schickt ein fälliges `WM_PAINT` sofort.

Das erste `GuiShowWindow` eines Programms folgt dem Wunsch dessen, der es
gestartet hat: startet der Programm-Manager es als Symbol, erscheint es als
Symbol, auch bei `SW_SHOWNORMAL`.

### GuiMoveWindow, GuiSetWindowPos

- `GuiMoveWindow(h, x, y, cx, cy, repaint)`: Lage und Größe setzen. Bei
  Kindfenstern zählt `x`, `y` ab der Arbeitsfläche des Elternfensters.
- `GuiSetWindowPos(h, after, x, y, cx, cy, fl)`: dasselbe und die
  Reihenfolge. `fl` aus `SWP_*` lässt Teile weg. `after` ist das Fenster
  darüber oder 0 für ganz oben.

### GuiGetClientRect, GuiGetWindowRect

- `GuiGetClientRect(h, r)`: Arbeitsfläche, links oben immer 0/0.
- `GuiGetWindowRect(h, r)`: ganzes Fenster in Bildschirmpunkten.

`right` und `bottom` gehören nicht mehr dazu, die Breite ist
`right - left`.

### GuiInvalidateRect

- `GuiInvalidateRect(h, r, erase)`: meldet einen Bereich zum Neuzeichnen an
  (`r` = 0: alles). Mit `erase` = 1 wird vorher der Hintergrund gelöscht.
  `WM_PAINT` kommt, sobald sonst nichts anliegt.

### GuiScrollWindow

- `GuiScrollWindow(h, dx, dy, r, clip)`: verschiebt den Inhalt (`r` = 0:
  alles, Kindfenster wandern mit) und meldet den freigewordenen Streifen
  zum Neuzeichnen an.

### GuiSetWindowText, GuiGetWindowText, GuiGetWindowTextLength, GuiGetTextPart

- `GuiSetWindowText(h, s)`: Titel oder Text eines Steuerelements setzen.
- `r = GuiGetWindowText(h, buf, n)`: holt ihn, höchstens `n` - 1 Zeichen
  und nie mehr als 2047. Ergebnis: Länge.
- `r = GuiGetWindowTextLength(h)`: Länge ohne die Null.
- `r = GuiGetTextPart(h, off, buf, n)`: ein Stück ab Zeichen `off`, bis
  8192 Byte. Ergebnis: Byte im Puffer, 0 am Ende. Keine Null dahinter.

```c
void sichern(HWND feld, int datei)
{
    static char buf[4096];
    WORD off = 0, n;
    while ((n = GuiGetTextPart(feld, off, buf, sizeof(buf))) != 0) {
        DosWrite(datei, buf, n);
        off += n;
    }
}
```

### GuiSetFocus, GuiGetFocus, GuiEnableWindow, GuiIsWindowEnabled

- `r = GuiSetFocus(h)`: gibt `h` die Tastatur (0: niemandem). Ergebnis: das
  Fenster, das sie vorher hatte.
- `r = GuiGetFocus()`: Fenster mit der Tastatur oder 0.
- `r = GuiEnableWindow(h, on)`: sperrt (0) oder erlaubt (1) Eingaben.
  Ergebnis: war es vorher gesperrt?
- `r = GuiIsWindowEnabled(h)`: 1, wenn Eingaben erlaubt sind.

### GuiIsWindow, GuiIsWindowVisible, GuiIsIconic, GuiIsZoomed, GuiOpenIcon

- `r = GuiIsWindow(h)`: 1, wenn es das Fenster gibt.
- `r = GuiIsWindowVisible(h)`: 1, wenn es und seine Eltern sichtbar sind.
- `r = GuiIsIconic(h)`: 1 als Symbol.
- `r = GuiIsZoomed(h)`: 1 als Vollbild.
- `r = GuiOpenIcon(h)`: stellt ein Symbol wieder her.

### GuiGetParent, GuiGetWindow, GuiGetDesktopWindow, GuiGetClassName

- `r = GuiGetParent(h)`: Eltern- oder Besitzerfenster, sonst 0.
- `r = GuiGetWindow(h, cmd)`: verwandtes Fenster (`GW_*`), 0 wenn keins.
  `GuiGetWindow(0, GW_CHILD)` ist das oberste Hauptfenster, `GW_HWNDNEXT`
  das darunter.
- `r = GuiGetDesktopWindow()`: Fenster des Hintergrunds.
- `r = GuiGetClassName(h, buf, n)`: Name der Klasse (`n` höchstens 64).
  Ergebnis: Länge.

### GuiGetActiveWindow, GuiSetActiveWindow, GuiBringWindowToTop

- `r = GuiGetActiveWindow()`: aktives Hauptfenster, auch eines anderen
  Programms.
- `r = GuiSetActiveWindow(h)`: macht `h` aktiv. Ergebnis: das bisherige.
- `GuiBringWindowToTop(h)`: holt `h` nach vorn.

### GuiScreenToClient, GuiClientToScreen

- `GuiScreenToClient(h, p)`: rechnet Bildschirmpunkte in Punkte der
  Arbeitsfläche von `h` um.
- `GuiClientToScreen(h, p)`: umgekehrt.

### GuiSetWindowLong, GuiGetWindowLong, GuiSetWindowWord, GuiGetWindowWord

- `r = GuiSetWindowLong(h, i, v)`: Doppelwort setzen. Ergebnis: der alte
  Wert, 0 auch bei einem Fehler.
- `r = GuiGetWindowLong(h, i)`: Doppelwort lesen.
- `r = GuiSetWindowWord(h, i, v)`: Wort setzen.
- `r = GuiGetWindowWord(h, i)`: Wort lesen.

`i` ab 0 sind die eigenen Byte (`cbwnd`), höchstens 60 für ein Doppelwort und
62 für ein Wort. Negative Werte sind `GWL_WNDPROC`, `GWL_STYLE`,
`GWL_EXSTYLE`, `GWW_ID` und `GWW_HWNDPARENT` (nur lesen).

### GuiCallWindowProc

- `r = GuiCallWindowProc(proc, h, m, wp, lp)`: ruft eine Prozedur, deren
  Kennung `GuiSetWindowLong` geliefert hat. So bekommt ein Steuerelement
  eine eigene Prozedur davor:

```c
static DWORD alt;

/* Eingabefeld, das nur Ziffern annimmt */
static long ziffern(HWND h, WORD m, WORD wp, DWORD lp)
{
    if (m == WM_CHAR && wp >= ' ' && (wp < '0' || wp > '9')) {
        GuiMessageBeep(0);
        return 0;
    }
    return GuiCallWindowProc(alt, h, m, wp, lp);
}
void nur_ziffern(HWND feld)
{
    alt = GuiSetWindowLong(feld, GWL_WNDPROC, (long)GuiProc(ziffern));
}
```

### GuiDefWindowProc

- `r = GuiDefWindowProc(h, m, wp, lp)`: die übliche Behandlung. Jede
  Nachricht, die die eigene Prozedur nicht selbst erledigt, gehört hierher.

## Nachrichten

### GuiGetMessage, GuiPeekMessage

- `r = GuiGetMessage(m, h, lo, hi)`: wartet auf die nächste Nachricht (`h`,
  `lo`, `hi` = 0: jede). Ergebnis 0 bei `WM_QUIT`, sonst 1.
- `r = GuiPeekMessage(m, h, lo, hi, remove)`: dasselbe ohne Warten.
  Ergebnis 0, wenn nichts da ist; bei `WM_QUIT` 1, also `m.message`
  prüfen. `remove` ist `PM_REMOVE` oder `PM_NOREMOVE`.

### GuiTranslateMessage, GuiDispatchMessage

- `r = GuiTranslateMessage(m)`: macht aus Tasten Zeichen (`WM_CHAR`).
- `r = GuiDispatchMessage(m)`: ruft die Fensterprozedur. Ergebnis: ihre
  Antwort.

### GuiSendMessage, GuiSendMessageStr, GuiSendMessageBuf

- `r = GuiSendMessage(h, m, wp, lp)`: ruft die Prozedur von `h` und wartet
  auf ihre Antwort. `lp` ist eine Zahl. Einen Zeiger darin versteht die
  Oberfläche nur, wenn er aus einer eigenen Fensterprozedur stammt.
- `r = GuiSendMessageStr(h, m, wp, s)`: `lp` zeigt auf den Text `s`, etwa
  bei `LB_ADDSTRING`.
- `r = GuiSendMessageBuf(h, m, wp, buf, n, back)`: `lp` zeigt auf `n` Byte
  aus `buf`. Mit `back` = 1 kommen sie danach zurück, etwa bei
  `LB_GETTEXT`. Der Puffer muss für die Antwort reichen.

```c
/* gewaehlten Eintrag einer Liste holen; 0 = keiner gewaehlt */
int gewaehlt(HWND liste, char *buf, WORD n)
{
    WORD i = (WORD)GuiSendMessage(liste, LB_GETCURSEL, 0, 0);
    if (i == 0xFFFF || (WORD)GuiSendMessage(liste, LB_GETTEXTLEN, i, 0) >= n)
        return 0;
    GuiSendMessageBuf(liste, LB_GETTEXT, i, buf, n, 1);
    return 1;
}
```

### GuiPostMessage, GuiPostQuitMessage

- `r = GuiPostMessage(h, m, wp, lp)`: legt eine Nachricht in die Schlange
  des Fensters und wartet nicht. Das Ergebnis ist immer 1.
- `GuiPostQuitMessage(code)`: beendet die Nachrichtenschleife.

### GuiDropAccept, GuiDropGet, GuiDropFiles

Dateien, die der Benutzer im Datei-Manager auf ein Fenster zieht.

- `GuiDropAccept(h, on)`: das Fenster nimmt Dateien an (`on` = 1) oder
  nicht mehr. Es bekommt dann `WM_DROPFILES`.
- `r = GuiDropGet(wp, buf, n)`: holt die Namen zu `WM_DROPFILES` in der
  Codepage der DOS-Programme, jeder mit einer Null, am Ende eine zweite.
  Ergebnis: Zahl der Namen in `buf`; was nicht hineinpasst, fehlt. Nur
  einmal je Nachricht rufen, danach ist die Liste weg.
- `r = GuiDropFiles(names, n)`: legt `n` Byte solcher Namen auf das
  Fenster unter dem Mauszeiger, `n` = 0 fragt nur, ob es Dateien nimmt.
  Ergebnis: 1, wenn ja.

```c
void abgelegt(WORD wp)
{
    static char namen[1024];
    char *s;
    if (GuiDropGet(wp, namen, sizeof(namen)))
        for (s = namen; *s; s++) {              /* Null: nächster Name */
            puts(s);
            while (*s)
                s++;
        }
}
```

### GuiSetTimer, GuiKillTimer

- `r = GuiSetTimer(h, id, ms)`: schickt alle `ms` Millisekunden
  `WM_TIMER` mit `wp` = `id`. Mit denselben `h` und `id` ändert ein
  zweiter Aufruf die Zeit. Kleinster Schritt 10 ms. Ergebnis 0, wenn alle
  16 Zeitgeber belegt sind.
- `r = GuiKillTimer(h, id)`: hält ihn an. Ergebnis 0, wenn es ihn nicht
  gab.

### Die wichtigsten Nachrichten

| Nachricht | wp | lp | Antwort |
|---|---|---|---|
| `WM_CREATE` | | CREATESTRUCT | 0, -1 bricht ab |
| `WM_DESTROY` | | | 0 |
| `WM_CLOSE` | | | 0 = bleibt offen |
| `WM_SIZE` | 0 normal, 1 Symbol, 2 voll | Breite, Höhe | 0 |
| `WM_PAINT` | | | 0 |
| `WM_ERASEBKGND` | HDC | | 1 = gelöscht |
| `WM_SETFOCUS` | Fenster vorher | | 0 |
| `WM_KILLFOCUS` | Fenster danach | | 0 |
| `WM_COMMAND` | Kennung | Fenster, Meldung | 0 |
| `WM_SYSCOMMAND` | Befehl | | 0 |
| `WM_TIMER` | Kennung | | 0 |
| `WM_HSCROLL`, `WM_VSCROLL` | `SB_*` | Stellung, Fenster | 0 |
| `WM_KEYDOWN`, `WM_KEYUP` | `VK_*` | | 0 |
| `WM_CHAR` | Zeichen (ANSI) | | 0 |
| `WM_MOUSEMOVE` | Tasten | x, y | 0 |
| `WM_LBUTTONDOWN` | Tasten | x, y | 0 |
| `WM_GETMINMAXINFO` | | MINMAXINFO | 0 |
| `WM_QUERYENDSESSION` | | | 0 = nicht beenden |
| `WM_ENDSESSION` | 1 = es ist so weit | | 0 |

Bei zwei Werten in `lp` steht der erste in `LOWORD(lp)`, der zweite in
`HIWORD(lp)`. Koordinaten nach `short` wandeln, sie können negativ sein.
`WM_COMMAND` aus einem Menü hat `lp` = 0. `WM_LBUTTONDBLCLK` kommt nur bei
Klassen mit `CS_DBLCLKS`. Wer `WM_PAINT` behandelt, muss `GuiBeginPaint` und
`GuiEndPaint` rufen, sonst kommt sie immer wieder.

Antwortet die eigene Prozedur auf `WM_QUERYENDSESSION` mit 0, bleibt die
Oberfläche an. Bei `WM_ENDSESSION` mit `wp` = 1 sofort sichern: danach wird
das Programm beendet.

## Eingabe

### GuiGetKeyState

- `r = GuiGetKeyState(vk)`: negativ, wenn die Taste `VK_*` gedrückt ist.
  Mit `vk` = 1 und 2 linke und rechte Maustaste. Für die Feststelltaste
  (20) ist das Ergebnis 1, wenn sie an ist.

### GuiSetCapture, GuiReleaseCapture, GuiGetCursorPos

- `r = GuiSetCapture(h)`: `h` bekommt alle Mausnachrichten, auch von
  außerhalb, nötig zum Ziehen. Ergebnis: das bisherige Fenster.
- `GuiReleaseCapture()`: gibt sie wieder frei, spätestens bei
  `WM_LBUTTONUP`.
- `GuiGetCursorPos(p)`: Lage der Maus in Bildschirmpunkten.

### GuiLoadCursor, GuiSetCursor, GuiShowCursor

- `r = GuiLoadCursor(id)`: eingebauter Mauszeiger, `IDC_ARROW` oder
  `IDC_WAIT`, außerdem die Nummern von Windows (32513 Text, 32515 Kreuz,
  32642 bis 32645 Größe ändern).
- `GuiSetCursor(c)`: zeigt ihn, bis die Maus sich bewegt. Dauerhaft geht es
  bei `WM_SETCURSOR`: dort setzen und 1 antworten.
- `GuiShowCursor(on)`: 0 versteckt, 1 zeigt ihn. Es wird gezählt, jedes
  Verstecken braucht also sein Zeigen.

### GuiSetHotKey

- `r = GuiSetHotKey(h, id, key)`: Tastenkombination, die auch wirkt, wenn
  ein anderes Programm vorn ist. `key` ist `VK_*` + 100h Umschalt + 200h
  Strg + 400h Alt, 0 meldet sie ab. `h` bekommt `WM_HOTKEY` mit `wp` =
  `id`. Ergebnis 0, wenn alle 32 Plätze belegt sind.

### GuiJournalRecord, GuiJournalRead, GuiJournalPlay, GuiJournalWindow, GuiJournalFind

Eingaben aufzeichnen und abspielen (ab 6.8, so arbeitet der Makrorecorder).
Beides meldet sich beim Fenster `h` mit `WM_JOURNAL`; `wp` ist `JN_DATA`
(Aufgezeichnetes abholen), `JN_STOP` (Strg+Untbr beim Aufzeichnen),
`JN_EMPTY` (alles abgespielt) oder `JN_BREAK` (Strg+Untbr, abgebrochen).

- `r = GuiJournalRecord(h)`: beginnt mit dem Aufzeichnen, `h` = 0 beendet
  es. Eingaben an das eigene Programm fehlen. Ergebnis 0, wenn schon ein
  anderes Programm aufzeichnet.
- `r = GuiJournalRead(ev, n)`: holt bis zu `n` Ereignisse, Ergebnis Anzahl.
  Bis 128 warten; danach fallen zuerst Mausbewegungen weg.
- `r = GuiJournalPlay(h, ev, n)`: hängt `n` Ereignisse zum Abspielen an,
  Ergebnis die angenommene Anzahl (höchstens 128 warten). `t` ist die Pause
  davor in ms; die Oberfläche wartet zusätzlich, bis das aktive Programm
  seine Nachrichten verarbeitet hat. Mit `GJE_REL` in `sh` zählen `pl`/`ph`
  ab der Ecke von `top`. Solange abgespielt wird, verfallen echte Eingaben.
  Nach `JN_EMPTY` mehr geben oder mit `n` = 0 aufhören.
- `r = GuiJournalWindow(h, b, n)`: beschreibt ein Fenster: Programm, Klasse,
  Titel, je mit einer 0. `n` ab 60, 124 reichen. Ergebnis Länge.
- `r = GuiJournalFind(b, n)`: sucht ein Fenster zu einer solchen
  Beschreibung und holt es nach vorn. Programm und Klasse müssen gleich
  sein, der Titel entscheidet bei mehreren. Ergebnis 0, wenn keins offen ist.

Text an ein CMD- oder DOS-Fenster geht an der Oberfläche vorbei und fehlt.
Die fünf stehen in `guijrn.c`, im SDK in `atgui.lib`.

```c
/* bei WM_JOURNAL mit JN_DATA: Tasten zaehlen */
WORD tasten(void)
{
    static GUIJOURNAL ev[32];
    WORD n, i, z = 0;
    while ((n = GuiJournalRead(ev, 32)) != 0)
        for (i = 0; i < n; i++)
            if (ev[i].msg == WM_KEYDOWN)
                z++;
    return z;
}
```

## Zeichnen

### GuiBeginPaint, GuiEndPaint, GuiGetDC, GuiReleaseDC

- `dc = GuiBeginPaint(h, ps)`: beginnt das Zeichnen bei `WM_PAINT`.
  `ps->rcPaint` ist der Bereich, der neu zu zeichnen ist.
- `GuiEndPaint(h, ps)`: beendet es.
- `dc = GuiGetDC(h)`: zum Zeichnen außerhalb von `WM_PAINT` (`h` = 0: der
  ganze Bildschirm).
- `GuiReleaseDC(h, dc)`: gibt ihn zurück.

Ein `HDC` behält Farben und Objekte nur bis zur Rückgabe, das nächste Mal
beginnt er mit den Vorgaben: schwarzer Stift, weißer Pinsel, Systemschrift.

### GuiTextOut, GuiDrawText, GuiDrawTextB, GuiGetTextExtent, GuiGetTextMetrics, GuiGetCharWidth

- `GuiTextOut(dc, x, y, s, n)`: Text, links oben bei `x`, `y`.
- `r = GuiDrawText(dc, s, n, r, fmt)`: Text in ein Rechteck, `fmt` aus
  `DT_*`. Mit `DT_CALCRECT` wird nur gemessen und `r` angepasst. Ergebnis:
  Höhe.
- `GuiDrawTextB(dc, s, n, r, fmt)`: dasselbe gesammelt und ohne Ergebnis,
  also schneller.
- `r = GuiGetTextExtent(dc, s, n)`: `LOWORD` Breite, `HIWORD` Höhe.
- `GuiGetTextMetrics(dc, tm)`: Maße der Schrift. Zeilenabstand ist
  `tmHeight + tmExternalLeading`.
- `GuiGetCharWidth(dc, first, last, buf)`: Breite jedes Zeichens von
  `first` bis `last` (höchstens 256) in ein Feld von `short`.

Überall bedeutet `n` = -1 „bis zur Null“. In `GuiDrawText` macht `&` eine
Unterstreichung, außer mit `DT_NOPREFIX`; bei fremden Texten wie Dateinamen
immer angeben.

### GuiSetTextColor, GuiSetBkColor, GuiSetBkMode

- `GuiSetTextColor(dc, c)`: Schriftfarbe, `RGB(r, g, b)`.
- `GuiSetBkColor(dc, c)`: Farbe hinter dem Text.
- `GuiSetBkMode(dc, m)`: `OPAQUE` malt sie, `TRANSPARENT` nicht.

### GuiCreatePen, GuiCreateSolidBrush, GuiCreateFontIndirect, GuiGetStockObject

- `r = GuiCreatePen(style, w, c)`: Stift für Linien, `PS_SOLID` oder
  `PS_DOT`, `w` Punkte breit.
- `r = GuiCreateSolidBrush(c)`: Pinsel für Flächen.
- `r = GuiCreateFontIndirect(lf)`: Schrift nach `LOGFONT`. Unbenutzte
  Felder auf 0. `lfHeight` negativ ist die Schriftgröße in Punkten des
  Bildschirms, `lfWeight` `FW_NORMAL` oder `FW_BOLD`. `lfFaceName` immer
  angeben (`Arial`, `Times New Roman`, `Courier New`): ohne Namen kommt die
  Systemschrift in ihrer festen Größe.
- `r = GuiGetStockObject(i)`: vorhandenes Objekt (`WHITE_BRUSH`,
  `NULL_PEN`, `SYSTEM_FONT` und andere). Löschen ist nicht nötig.

Ergebnis 0, wenn kein Platz mehr ist.

### GuiSelectObject, GuiSelectObjectB, GuiDeleteObject

- `r = GuiSelectObject(dc, o)`: benutzt `o` in `dc`. Ergebnis: das
  bisherige Objekt derselben Art, 0 bei einem Fehler.
- `GuiSelectObjectB(dc, o)`: dasselbe gesammelt und ohne Ergebnis.
- `GuiDeleteObject(o)`: gibt es frei.

Vor dem Löschen das alte Objekt zurücksetzen:

```c
void balken(HDC dc, short x, short y, short w, short h, DWORD farbe)
{
    HBRUSH b = GuiCreateSolidBrush(farbe);
    HGDIOBJ alt = GuiSelectObject(dc, b);
    GuiRectangle(dc, x, y, x + w, y + h);
    GuiSelectObjectB(dc, alt);
    GuiDeleteObject(b);
}
```

### GuiMoveTo, GuiLineTo, GuiRectangle, GuiRoundRect, GuiEllipse, GuiPolygon, GuiSetPixel

- `GuiMoveTo(dc, x, y)`: setzt den Anfang der nächsten Linie.
- `GuiLineTo(dc, x, y)`: Linie bis vor `x`, `y`; der letzte Punkt fehlt.
- `GuiRectangle(dc, l, t, r, b)`: Rechteck, Rand mit dem Stift, Fläche mit
  dem Pinsel.
- `GuiRoundRect(dc, l, t, r, b, w, h)`: mit runden Ecken.
- `GuiEllipse(dc, l, t, r, b)`: Ellipse im Rechteck.
- `GuiPolygon(dc, p, n)`: Vieleck, höchstens 64 Punkte.
- `GuiSetPixel(dc, x, y, c)`: ein Punkt.

### GuiFillRect, GuiFrameRect, GuiInvertRect, GuiDrawFocusRect

- `GuiFillRect(dc, r, b)`: füllt mit dem Pinsel `b`.
- `GuiFrameRect(dc, r, b)`: Rahmen, ein Punkt breit.
- `GuiInvertRect(dc, r)`: kehrt die Farben um.
- `GuiDrawFocusRect(dc, r)`: gepunkteter Rahmen, ein zweiter Aufruf nimmt
  ihn weg.

### GuiPatBlt, GuiBitBlt

- `GuiPatBlt(dc, x, y, w, h, rop)`: Fläche mit `PATCOPY`, `PATINVERT`,
  `DSTINVERT`, `BLACKNESS` oder `WHITENESS`.
- `GuiBitBlt(d, x, y, w, h, s, sx, sy, rop)`: kopiert aus dem DC `s`,
  üblich `SRCCOPY`.

### GuiCreateCompatibleDC, GuiCreateCompatibleBitmap, GuiDeleteDC

- `r = GuiCreateCompatibleDC(dc)`: DC im Speicher.
- `r = GuiCreateCompatibleBitmap(dc, w, h)`: Bitmap dafür. Als `dc` den des
  Fensters nehmen, nicht den im Speicher: der ist anfangs einfarbig.
- `GuiDeleteDC(dc)`: gibt ihn frei. Nicht für `GuiGetDC`.

Damit zeichnet man flimmerfrei, erst im Speicher, dann auf einmal:

```c
void zeigen(HDC dc, short w, short h)
{
    RECT r;
    HDC m = GuiCreateCompatibleDC(dc);
    HBITMAP b = GuiCreateCompatibleBitmap(dc, w, h);
    HGDIOBJ alt = GuiSelectObject(m, b);
    r.left = r.top = 0;
    r.right = w;
    r.bottom = h;
    GuiFillRect(m, &r, GuiGetStockObject(WHITE_BRUSH));
    GuiEllipse(m, 10, 10, w - 10, h - 10);
    GuiBitBlt(dc, 0, 0, w, h, m, 0, 0, SRCCOPY);
    GuiSelectObjectB(m, alt);
    GuiDeleteDC(m);
    GuiDeleteObject(b);
}
```

### GuiSetDIBitsToDevice, GuiStretchDIBits

- `r = GuiSetDIBitsToDevice(dc, x, y, w, h, xs, ys, start, n, bits, nbits, bi, nbi)`:
  zeigt `n` Zeilen eines DIB ab Zeile `start`. `bits` und `bi` (Kopf mit
  Farbtabelle) sind fern, zusammen höchstens 16 KB; größere Bilder in
  Streifen. Ergebnis: Zahl der Zeilen.
- `r = GuiStretchDIBits(dc, x, y, w, h, xs, ys, ws, hs, bits, nbits, bi, nbi, rop)`:
  gestreckt, vor allem zum Drucken.

### GuiExtractIcon, GuiCmdIcon, GuiLoadIcon, GuiDrawIcon, GuiDestroyIcon

- `r = GuiExtractIcon(file, idx)`: Symbol aus einem Programm oder einer
  `.ICO`-Datei. Mit `idx` = 0xFFFF nur die Anzahl. Ergebnis 0, wenn es
  keins gibt.
- `r = GuiCmdIcon(cmd)`: Symbol zu einer Befehlszeile (ab 6.7). Nennt sie
  ein Dokument statt eines Programms, das Symbol des zugeordneten
  Programms. Ergebnis 0, wenn es keins gibt.
- `r = GuiLoadIcon(id)`: eingebautes Symbol, `IDI_APPLICATION` oder 32513
  bis 32516 (Stopp, Frage, Achtung, Hinweis).
- `GuiDrawIcon(dc, x, y, i)`: zeichnet es, 32 x 32 Punkte.
- `GuiDestroyIcon(i)`: gibt ein geladenes Symbol frei.

Das eigene Programm findet seine Symbole unter seinem Dateinamen; hinein
kommen sie mit `mkfx --res`.

### GuiWinHelp

- `r = GuiWinHelp(h, file, cmd, data)`: zeigt eine Hilfedatei (`.HLP`,
  Format von Windows 3.x) in WINHELP.EXE, wie `WinHelp()` von Windows (ab
  6.8). `cmd`: `HELP_CONTEXT` (Thema mit der Nummer `data`),
  `HELP_CONTENTS` (erste Seite), `HELP_PARTIALKEY` mit `data` 0
  (Stichwortliste), `HELP_QUIT` (Hilfe wird nicht mehr gebraucht). `file`
  ohne Pfad sucht im aktuellen Verzeichnis, in `\DOS`, `\DOS\SYSTEM` und
  im PATH. Steht in `guihelp.c`, im SDK in `atgui.lib`.

```c
/* aus WM_KEYDOWN aufrufen */
void hilfe(HWND h, WORD taste)
{
    if (taste == VK_F1)
        GuiWinHelp(h, "MEINPROG.HLP", HELP_CONTENTS, 0);
}
```

### GuiFontList, GuiChooseFont

- `r = GuiFontList(buf, n)`: alle Schriftfamilien (ab 6.8). Je Familie ein
  Byte Art, der Name und eine 0, am Ende eine 0 mehr. Die Art ist nie 0:
  `GFL_TRUETYPE` (frei skalierbar), `GFL_SYMBOL`, `GFL_FIXED` (feste
  Breite), `GFL_OEM` (Codepage der DOS-Programme). Ergebnis: Anzahl.
- `r = GuiChooseFont(owner, lf, color)`: Schriftdialog (ab 6.8). `lf` ist
  Vorgabe und Ergebnis, die Höhe negativ mit 96 Punkten je Zoll. Mit
  `color` ungleich 0 fragt er auch Unterstreichen, Durchstreichen und
  Farbe. Ergebnis 1 bei OK.

Beide stehen in `guifont.c`, im SDK in `atgui.lib`.

```c
/* Namen aller Schriften in ein Listenfeld */
void schriften(HWND liste)
{
    static char buf[4096];
    char *p;
    GuiFontList(buf, sizeof(buf));
    for (p = buf; *p; p++) {
        GuiSendMessageStr(liste, LB_ADDSTRING, 0, p + 1);
        while (*p)
            p++;
    }
}
```

### GuiGetDeviceCaps

- `r = GuiGetDeviceCaps(dc, i)`: Angaben zum Gerät: `HORZRES` und
  `VERTRES` (Größe in Punkten), `BITSPIXEL` und `PLANES`, `NUMCOLORS`,
  `LOGPIXELSX` und `LOGPIXELSY` (Punkte je Zoll). Bei High Color und True
  Color ist `NUMCOLORS` -1.

## Bildlaufleisten

### GuiSetScrollRange, GuiSetScrollPos, GuiGetScrollPos

- `GuiSetScrollRange(h, bar, lo, hi, redraw)`: Bereich. Bei `SB_HORZ` und
  `SB_VERT` verschwindet die Leiste, wenn `lo` gleich `hi` ist. Ist `lo`
  größer als `hi`, passiert nichts.
- `r = GuiSetScrollPos(h, bar, pos, redraw)`: Stellung, wird in den Bereich
  gezwungen. Ergebnis: die alte.
- `r = GuiGetScrollPos(h, bar)`: Stellung.

`bar` ist `SB_HORZ` oder `SB_VERT` für Leisten am Fenster, `SB_CTL` für ein
Steuerelement `SCROLLBAR`. Die Leiste bewegt sich nicht von allein: das
Programm setzt die Stellung bei `WM_VSCROLL` und rollt den Inhalt.

```c
void rollen(HWND h, WORD art, short stelle, short seite)
{
    short alt = GuiGetScrollPos(h, SB_VERT), neu = alt;
    switch (art) {
    case SB_LINEUP:        neu--; break;
    case SB_LINEDOWN:      neu++; break;
    case SB_PAGEUP:        neu -= seite; break;
    case SB_PAGEDOWN:      neu += seite; break;
    case SB_THUMBPOSITION: neu = stelle; break;
    }
    GuiSetScrollPos(h, SB_VERT, neu, 1);
    if (GuiGetScrollPos(h, SB_VERT) != alt)
        GuiInvalidateRect(h, 0, 1);
}
```

## Menüs

### GuiCreateMenu, GuiCreatePopupMenu, GuiDestroyMenu

- `r = GuiCreateMenu()`: leere Menüleiste.
- `r = GuiCreatePopupMenu()`: leeres Aufklappmenü.
- `GuiDestroyMenu(m)`: gibt ein Menü frei. Nur nötig, wenn es an keinem
  Fenster hängt.

### GuiAppendMenu, GuiInsertMenu, GuiModifyMenu, GuiDeleteMenu

- `GuiAppendMenu(m, fl, id, s)`: hängt einen Punkt an. `fl` aus `MF_*`; mit
  `MF_POPUP` ist `id` das Untermenü, mit `MF_SEPARATOR` ein Trennstrich.
- `GuiInsertMenu(m, pos, fl, id, s)`: fügt vor `pos` ein.
- `GuiModifyMenu(m, pos, fl, id, s)`: ändert einen Punkt.
- `GuiDeleteMenu(m, pos, fl)`: entfernt ihn.

`pos` ist die Kennung oder mit `MF_BYPOSITION` die Stelle ab 0. In `s`
unterstreicht `&` den nächsten Buchstaben, `\t` rückt eine Tastenangabe nach
rechts. Die Taste selbst muss das Programm bei `WM_KEYDOWN` behandeln.

### GuiSetMenu, GuiGetMenu, GuiGetSubMenu, GuiGetMenuItemCount, GuiDrawMenuBar

- `GuiSetMenu(h, m)`: hängt die Leiste an ein Hauptfenster.
- `r = GuiGetMenu(h)`: Leiste des Fensters oder 0.
- `r = GuiGetSubMenu(m, pos)`: Untermenü an der Stelle, sonst 0.
- `r = GuiGetMenuItemCount(m)`: Zahl der Punkte, -1 bei falschem Griff.
- `GuiDrawMenuBar(h)`: zeichnet die Leiste nach Änderungen neu.

### GuiCheckMenuItem, GuiEnableMenuItem

- `GuiCheckMenuItem(m, id, fl)`: Haken, `MF_CHECKED` oder `MF_UNCHECKED`.
- `GuiEnableMenuItem(m, id, fl)`: `MF_ENABLED` oder `MF_GRAYED`.

### GuiTrackPopupMenu

- `r = GuiTrackPopupMenu(m, fl, x, y, h)`: zeigt ein Aufklappmenü an der
  Bildschirmstelle `x`, `y`, etwa bei `WM_CONTEXTMENU`. Die Wahl kommt
  danach als `WM_COMMAND` an `h`. `fl` ist 0 oder eine Summe aus 2
  (Loslassen der rechten Taste wählt auch), 4 (`x` ist die Mitte) und
  8 (`x` ist der rechte Rand). Ab 6.8 kommen davor wie bei der
  Menüleiste `WM_INITMENU` und `WM_INITMENUPOPUP` (`wp` = `m`), dort
  sperrt man Punkte.

### GuiContextMenu

- `r = GuiContextMenu(h, pos, lp)`: zeigt das Untermenü `pos` (ab 0) der
  Menüleiste von `h` als Kontextmenü, `lp` von `WM_CONTEXTMENU`. Ergebnis
  0: das Untermenü gibt es nicht.
- `WM_CONTEXTMENU` (ab 6.8): kommt nach dem Loslassen der rechten Taste
  aus `GuiDefWindowProc`, `wp` = Fenster unter dem Zeiger, `lp` =
  Bildschirmpunkt. Wer sie nicht behandelt, reicht sie so ans
  Elternfenster weiter; ein Klick in eine Liste kommt daher beim
  Hauptfenster an, der Eintrag ist dann schon gewählt. Eingabefelder
  zeigen von sich aus ihr eigenes Menü (Ausschneiden, Kopieren ...).

Üblich ist in der Fensterprozedur `case WM_CONTEXTMENU: GuiContextMenu(h, 1,
lp); return 0;` für das Menü „Bearbeiten“ an zweiter Stelle.

### Mausrad

Ein Fenster mit senkrechter Bildlaufleiste (Stil oder Steuerelement
`SCROLLBAR` darin) rollt ab 6.8 ohne eigenen Code: Je Raste kommen drei
`WM_VSCROLL` mit `SB_LINEUP` oder `SB_LINEDOWN` und eine mit 8
(`SB_ENDSCROLL`), auf einer waagerechten Leiste ebenso `WM_HSCROLL`. Nur
wenn unter dem Zeiger nichts zu rollen ist, kommt `WM_MOUSEWHEEL`: `wp` =
120 je Raste, mit Vorzeichen, > 0 vom Benutzer weg (hoch), `lp` =
Bildschirmpunkt.

## Dialoge

### DlgBegin, DlgItem

- `DlgBegin(d, buf, max, style, x, y, cx, cy, title)`: beginnt eine
  Dialogvorlage im Puffer `buf`.
- `DlgItem(d, x, y, cx, cy, id, style, cls, text)`: ein Steuerelement
  dazu. `WS_CHILD` und `WS_VISIBLE` kommen von selbst.

Maße sind Dialogeinheiten: 4 Einheiten sind ein Zeichen breit, 8 eins hoch.
Danach steht in `d.n` die Länge der Vorlage. Reicht `max` nicht, wird sie
abgeschnitten; ist `d.n` gleich `max`, den Puffer vergrößern.

### GuiDialogBox, GuiEndDialog

- `r = GuiDialogBox(tpl, len, owner, proc, param)`: zeigt den Dialog und
  kehrt erst zurück, wenn er zu ist. `param` kommt bei `WM_INITDIALOG` in
  `lp`. Ergebnis: der Wert von `GuiEndDialog`, -1 bei einem Fehler.
- `GuiEndDialog(h, r)`: schließt ihn mit dem Ergebnis `r`.

Die Dialogprozedur antwortet 1 auf Nachrichten, die sie erledigt hat, sonst
0. Sie ruft nicht `GuiDefWindowProc`. `WM_CLOSE` und Esc kommen als
`WM_COMMAND` mit `IDCANCEL`.

```c
static long frage(HWND h, WORD m, WORD wp, DWORD lp)
{
    (void)lp;
    if (m == WM_INITDIALOG) {
        GuiSetDlgItemText(h, 100, "unbenannt");
        return 1;
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL)) {
        GuiEndDialog(h, wp);
        return 1;
    }
    return 0;
}
int fragen(HWND h)
{
    static BYTE v[200];
    struct dlgb d;
    DlgBegin(&d, v, sizeof(v), WS_POPUP | WS_CAPTION | WS_SYSMENU,
             40, 40, 130, 50, "Name");
    DlgItem(&d, 8, 8, 114, 12, 100, WS_BORDER | WS_TABSTOP, "EDIT", "");
    DlgItem(&d, 8, 28, 50, 14, IDOK, BS_DEFPUSHBUTTON | WS_TABSTOP, "BUTTON", "OK");
    DlgItem(&d, 72, 28, 50, 14, IDCANCEL, WS_TABSTOP, "BUTTON", "Abbrechen");
    return GuiDialogBox(v, d.n, h, frage, 0) == IDOK;
}
```

### GuiIsDialogMessage

- `r = GuiIsDialogMessage(h, m)`: gibt einem Fenster mit Steuerelementen die
  Tasten eines Dialogs (Tab, Eingabe, Esc, Pfeile). Ergebnis 1: erledigt,
  nicht mehr verteilen.

### GuiGetDlgItem, GuiSetDlgItemText, GuiGetDlgItemText, GuiSendDlgItemMessage

- `r = GuiGetDlgItem(h, id)`: Steuerelement mit der Kennung oder 0.
- `GuiSetDlgItemText(h, id, s)`: setzt seinen Text.
- `r = GuiGetDlgItemText(h, id, buf, n)`: holt ihn, wie
  `GuiGetWindowText`.
- `r = GuiSendDlgItemMessage(h, id, m, wp, lp)`: wie `GuiSendMessage`, `lp`
  nur als Zahl.

Das alles geht auch in gewöhnlichen Fenstern.

### GuiCheckDlgButton, GuiIsDlgButtonChecked

- `GuiCheckDlgButton(h, id, chk)`: Kästchen oder Optionsfeld setzen (1)
  oder leeren (0).
- `r = GuiIsDlgButtonChecked(h, id)`: 1, wenn gesetzt.

### GuiMessageBox, GuiMessageBeep

- `r = GuiMessageBox(owner, text, cap, type)`: Meldung mit Knöpfen
  (`MB_*`). Ergebnis `IDOK`, `IDCANCEL`, `IDYES` oder `IDNO`. `\n` beginnt
  eine Zeile.
- `GuiMessageBeep(type)`: Systemklang, `type` wie `MB_ICON*`.

### GuiAbout

- `r = GuiAbout(owner, app, text, icon)`: Info-Fenster mit Version,
  Arbeitsspeicher, Auslagerung und Systemressourcen (ab 6.7). `app` ist der
  Programmname; `"Titel#Zeile"` trennt Fenstertitel und erste Zeile. `text`
  (bis vier Zeilen, `\n`, oder 0) steht unter der Version. `icon` = 0 zeigt das
  Zeichen von AT-DOS. Ergebnis 1, wenn das Fenster erschien.

### GuiInputBox, GuiFileDialog

- `r = GuiInputBox(owner, title, label, buf, n)`: fragt einen Text ab.
  `buf` ist Vorgabe und Ergebnis. Ergebnis 1 bei OK.
- `r = GuiFileDialog(owner, save, title, filter, file, n)`: Dialog
  „Öffnen“ (`save` = 0) oder „Speichern unter“ (1). `filter` besteht aus
  Paaren von Name und Muster mit einem senkrechten Strich dazwischen.
  `file` ist Vorgabe und Ergebnis mit vollem Pfad in ANSI, `n` höchstens
  260. Ergebnis 0 bei Abbruch.

Ab 5.8 / 6.8 zeigt der Dialog lange Namen und liefert sie, wenn sie in `n`
passen, sonst den 8.3-Namen. `save | GFD_SHORTNAME` liefert immer den
8.3-Namen, etwa für Befehlszeilen.

```c
int oeffnen(HWND h, char *name)          /* name[260] */
{
    name[0] = 0;
    if (!GuiFileDialog(h, 0, "Datei", "Texte|*.TXT|Alle Dateien|*.*", name, 260))
        return -1;
    GuiAnsiToOem(name, name);
    return DosOpen(name);
}
```

## Steuerelemente

Alle melden sich mit `WM_COMMAND` beim Elternfenster: `wp` ist die Kennung,
`HIWORD(lp)` die Meldung.

| Klasse | Stile | Meldungen | Nachrichten |
|---|---|---|---|
| `BUTTON` | `BS_*` | `BN_CLICKED` | `BM_GETCHECK`, `BM_SETCHECK` |
| `EDIT` | `ES_*` | `EN_CHANGE` | `EM_*`, `WM_CUT`, `WM_COPY`, `WM_PASTE`, `WM_UNDO` |
| `LISTBOX` | `LBS_*` | `LBN_*` | `LB_*` |
| `COMBOBOX` | `CBS_*` | `CBN_*` | `CB_*` |
| `STATIC` | `SS_*` | | |
| `SCROLLBAR` | `SBS_HORZ` | `WM_HSCROLL`, `WM_VSCROLL` | |

- `LISTBOX` meldet nur mit `LBS_NOTIFY` (in `LBS_STANDARD` enthalten).
- Texte gehen mit `GuiSendMessageStr` hin, mit `GuiSendMessageBuf` zurück.
- Mit `BS_OWNERDRAW` und `LBS_OWNERDRAWFIXED` zeichnet das Programm selbst:
  die Oberfläche schickt `WM_MEASUREITEM` und `WM_DRAWITEM` mit einem
  Fernzeiger auf `DRAWITEMSTRUCT`.
- Fehler sind bei `LB_*` und `CB_*` -1, als `WORD` also 0xFFFF.

## Mehrere Dokumente (MDI)

### GuiCreateMDIClient, GuiMDICreate, GuiDefFrameProc, GuiDefMDIChildProc

- `r = GuiCreateMDIClient(frame, winmenu, first, id)`: legt in das
  Rahmenfenster die Fläche für die Dokumente. `winmenu` ist das Menü, das
  die Fensterliste bekommt, `first` die erste Kennung dafür.
- `r = GuiMDICreate(client, cls, title, x, y, cx, cy, style, lparam)`: ein
  Dokumentfenster darin. Ergebnis 0 bei einem Fehler.
- `r = GuiDefFrameProc(h, client, m, wp, lp)`: statt `GuiDefWindowProc` im
  Rahmenfenster.
- `r = GuiDefMDIChildProc(h, m, wp, lp)`: statt `GuiDefWindowProc` im
  Dokumentfenster.

Anordnen und Wechseln über Nachrichten an die Fläche: `WM_MDITILE`,
`WM_MDICASCADE`, `WM_MDIICONARRANGE`, `WM_MDIACTIVATE`, `WM_MDIGETACTIVE`,
`WM_MDINEXT`, `WM_MDIMAXIMIZE`, `WM_MDIRESTORE`, `WM_MDIDESTROY`. Die
Rahmenprozedur muss `WM_SIZE`, `WM_SETFOCUS`, `WM_COMMAND` und
`WM_SYSCOMMAND` an `GuiDefFrameProc` weitergeben, auch wenn sie sie selbst
auswertet.

## Zwischenablage

Der Zugriff steht immer zwischen `GuiOpenClipboard` und `GuiCloseClipboard`.
Die Daten werden kopiert. Text gibt es immer in beiden Zeichensätzen
(`CF_TEXT` ANSI, `CF_OEMTEXT` DOS), gleich ob er aus einem Windows-Programm,
aus dem Textmodus oder aus der DOS-Box kommt.

### GuiOpenClipboard, GuiCloseClipboard, GuiEmptyClipboard

- `r = GuiOpenClipboard(h)`: 0, wenn ein anderes Programm sie gerade hat.
- `r = GuiCloseClipboard()`: gibt sie frei.
- `r = GuiEmptyClipboard()`: leert sie. `h` vom Öffnen wird Besitzer.

### GuiSetClipboardData, GuiSetClipboardPart, GuiSetClipboardHandle

- `r = GuiSetClipboardData(fmt, p, n)`: legt `n` Byte ab. Ergebnis 0 bei
  einem Fehler. Bei Text muss die Null am Ende nicht mitgezählt sein.
- `r = GuiSetClipboardPart(fmt, total, off, p, n)`: ab 64 KB in Stücken,
  `off` steigend ab 0, zusammen `total` Byte (bis 4 MB).
- `r = GuiSetClipboardHandle(fmt, h)`: Bitmap oder Palette. Mit `h` = 0 für
  jedes Format „auf Abruf“: erst bei `WM_RENDERFORMAT` liefert das Programm
  die Daten, dort ohne die Ablage zu öffnen.

### GuiGetClipboardData, GuiGetClipboardSize, GuiGetClipboardHandle

- `r = GuiGetClipboardData(fmt, off, buf, n)`: liest ab `off`. Ergebnis:
  Byte im Puffer, 0 wenn es das Format nicht gibt oder am Ende.
- `r = GuiGetClipboardSize(fmt)`: Größe in Byte, bei Text mit Null, sonst
  eventuell aufgerundet. 0: nicht da. `CF_DIB` gibt es ab 6.8 auch, wenn
  nur ein `CF_BITMAP` in der Ablage liegt.
- `r = GuiGetClipboardHandle(fmt)`: Griff bei `CF_BITMAP` und
  `CF_PALETTE`. Er gehört der Ablage, nicht löschen.

```c
WORD einfuegen(HWND h, char *buf, WORD n)
{
    WORD k = 0;
    if (GuiOpenClipboard(h)) {
        k = GuiGetClipboardData(CF_TEXT, 0, buf, n - 1);
        GuiCloseClipboard();
    }
    buf[k] = 0;
    return k;
}
void kopieren(HWND h, const char *s, WORD n)
{
    if (GuiOpenClipboard(h)) {
        GuiEmptyClipboard();
        GuiSetClipboardData(CF_TEXT, s, n);
        GuiCloseClipboard();
    }
}
```

### GuiIsClipboardFormatAvailable, GuiEnumClipboardFormats, GuiCountClipboardFormats, GuiRegisterClipboardFormat

- `r = GuiIsClipboardFormatAvailable(fmt)`: 1, wenn es das Format gibt.
  Geht ohne Öffnen, gut zum Ausgrauen von „Einfügen“.
- `r = GuiEnumClipboardFormats(fmt)`: das Format nach `fmt`, mit 0 das
  erste. Ergebnis 0 am Ende.
- `r = GuiCountClipboardFormats()`: Zahl der Formate.
- `r = GuiRegisterClipboardFormat(name)`: Nummer eines eigenen Formats.
  Gleicher Name, gleiche Nummer in allen Programmen.

### GuiGetClipboardOwner, GuiSetClipboardViewer, GuiChangeClipboardChain

- `r = GuiGetClipboardOwner()`: Fenster, das zuletzt geleert hat, oder 0.
- `r = GuiSetClipboardViewer(h)`: `h` bekommt bei jeder Änderung
  `WM_DRAWCLIPBOARD`. Ergebnis: das nächste Fenster der Kette, an das es
  die Nachricht weiterschicken muss.
- `r = GuiChangeClipboardChain(h, next)`: nimmt es wieder heraus, vor dem
  Zerstören.

### GuiDrawClipboard, GuiGetClipboardExtent, GuiGetClipboardFormatName

Ab 6.9. Die Oberfläche zeigt den Inhalt selbst; das Programm muss Bilder,
Metadateien und Paletten nicht kennen. So arbeitet der Ablage-Betrachter.

- `r = GuiDrawClipboard(h, dc, fmt, x, y, clip)`: zeichnet das Format in das
  Fenster `h`, linke obere Ecke bei `x`, `y` (beim Bildlauf negativ). `clip`
  ist `rcPaint`. Ergebnis 1 gezeichnet, 0 nicht da oder nicht darstellbar,
  -1 ein anderes Programm hat die Ablage offen. Geht mit offener und mit
  geschlossener Ablage. Darstellbar sind Text, `CF_BITMAP`, `CF_DIB`,
  `CF_METAFILEPICT`, `CF_PALETTE`, `CF_DSPTEXT`, `CF_DSPBITMAP`,
  `CF_DSPMETAFILEPICT` und `CF_OWNERDISPLAY` (dort zeichnet das Programm, das kopiert hat).
- `r = GuiGetClipboardExtent(h, fmt)`: Größe in Punkten, Breite in `LOWORD`,
  Höhe in `HIWORD`. 0: passt sich dem Fenster an. Nach jedem `WM_SIZE` rufen.
- `r = GuiGetClipboardFormatName(fmt, buf, n)`: Name eines eigenen Formats,
  Ergebnis: Länge, 0 bei den festen Formaten.

```c
long zeichnen(HWND h, WORD fmt)
{
    PAINTSTRUCT ps;
    HDC dc = GuiBeginPaint(h, &ps);
    if (!GuiDrawClipboard(h, dc, fmt, 0, 0, &ps.rcPaint))
        GuiTextOut(dc, 8, 8, "nichts da", 9);
    GuiEndPaint(h, &ps);
    return 0;
}
```

### GuiGetClipboardFlat, GuiGetClipboardFlatSize, GuiSetClipboardFlat

Ab 6.9. Jedes Format als Folge von Bytes, wie es in einer `.CLP`-Datei
steht, zum Sichern und Zurückholen. Die Felder sind immer 16 Bit breit:

| Format | Aufbau |
|---|---|
| `CF_BITMAP`, `CF_DSPBITMAP` | `BITMAP` (14 Byte, Zeiger 0), dahinter die Bildpunkte |
| `CF_METAFILEPICT`, `CF_DSPMETAFILEPICT` | `METAFILEPICT` (8 Byte, Griff 0), dahinter die Metadatei |
| `CF_PALETTE` | `LOGPALETTE` |
| alle anderen | die Daten selbst, wie bei `GuiGetClipboardData` |

- `r = GuiGetClipboardFlatSize(fmt)`: Länge in Byte, 0 nicht da.
- `r = GuiGetClipboardFlat(fmt, off, buf, n)`: liest ab `off`, Ergebnis:
  Byte im Puffer.
- `r = GuiSetClipboardFlat(fmt, total, off, p, n)`: setzt in Stücken wie
  `GuiSetClipboardPart`, das erste mindestens 14 Byte lang. Ergebnis 0 bei
  einem Fehler, auch wenn ein Bild eine andere Farbtiefe als die Anzeige
  hat. Deshalb zu einem Bild immer auch `CF_DIB` sichern.

## Drucken

### GuiCreateDC, GuiStartDoc, GuiStartPage, GuiEndPage, GuiEndDoc

- `r = GuiCreateDC(drv, dev, port)`: DC des Druckers. Die Angaben stehen in
  WIN.INI, `[windows]`, `device=`, durch Kommas getrennt: Gerät, Treiber,
  Anschluss. Ergebnis 0, wenn es den Drucker nicht gibt.
- `r = GuiStartDoc(dc, title)`: beginnt einen Auftrag. `title` darf nicht 0
  sein. Ergebnis größer 0, wenn es geklappt hat.
- `r = GuiStartPage(dc)`: beginnt eine Seite.
- `r = GuiEndPage(dc)`: beendet sie, negativ bei einem Fehler.
- `r = GuiEndDoc(dc)`: schickt den Auftrag ab.

Danach `GuiDeleteDC`. Die Größe der Seite liefern `HORZRES` und `VERTRES`,
die Auflösung `LOGPIXELSX` und `LOGPIXELSY`: 300 Punkte je Zoll statt 96,
also Maße umrechnen. Schriften und Stifte je Seite neu wählen.

```c
/* geraet, treiber, anschluss aus WIN.INI */
int drucken(const char *geraet, const char *treiber,
            const char *anschluss, const char *text)
{
    HDC dc = GuiCreateDC(treiber, geraet, anschluss);
    int ok = 0;
    if (!dc)
        return 0;
    if (GuiStartDoc(dc, "Beispiel") > 0) {
        GuiStartPage(dc);
        GuiTextOut(dc, GuiGetDeviceCaps(dc, LOGPIXELSX),
                   GuiGetDeviceCaps(dc, LOGPIXELSY), text, -1);
        ok = GuiEndPage(dc) > 0;
        GuiEndDoc(dc);
    }
    GuiDeleteDC(dc);
    return ok;
}
```

## Filme

Seit 6.10, mit `guivid.c` (im Paket Teil von `atgui.lib`). Das Programm
rechnet Bilder im Format des Bildschirms in gemeinsame Segmente
(`DosAllocShrSeg` ohne Namen); die Oberfläche zeichnet sie von dort,
gestreckt auf das Ziel. Kopiert wird dabei nichts zwischen den Programmen.

### GuiVideoFormat

- `f = GuiVideoFormat(id)`: Format für die Bilder: 8 (Farbwürfel r * 36 +
  g * 6 + b, je 0 bis 5), 15, 16 oder 32 Bit je Punkt. 0: die Oberfläche
  antwortet nicht.

`id` (Zeiger auf ein `WORD` oder 0) bekommt eine Kennung, die sich ändert,
wenn jemand Auflösung oder Farben umstellt. Dann schließen, neu rechnen, neu
öffnen; eine gute Stelle dafür ist `WM_PAINT`.

### GuiVideoOpen, GuiVideoClose

- `GuiVideoOpen(v, h, w, hh, fmt, pitch, rps, nseg, nbuf, sel, stride)`
  meldet `nbuf` Bilder (höchstens 4) zu `w` mal `hh` Punkten an, die in das
  Fenster `h` sollen. Die Zeilen liegen von oben, `pitch` Byte lang, je `rps`
  in einem Segment; ein Bild hat `nseg` Segmente (höchstens 160,
  alle Bilder zusammen 320). `sel` zeigt
  auf ihre Selektoren, das nächste Bild beginnt `stride` Einträge weiter. 0:
  nicht angenommen (anderes Format, falsche Maße, acht Filme sind schon offen).
- `GuiVideoClose(v)` gibt die Bilder in der Oberfläche frei; die Segmente des
  Programms bleiben ihm.

### GuiVideoRect, GuiVideoShow, GuiVideoPaint

- `GuiVideoRect(v, x, y, cx, cy)`: Ziel im Fenster.
- `GuiVideoShow(v, buf)`: dieses Bild zeigen. Der einzige Aufruf hier, der aus
  jedem Thread geht. Er wartet nicht auf das Zeichnen; ist das vorige Bild
  nach etwa 80 ms noch nicht gezeichnet, fällt dieses aus (`v->skipped`).
- `GuiVideoPaint(v, dc)`: das letzte Bild in `WM_PAINT` zeichnen. 0: nicht
  gezeichnet, etwa weil das Format gewechselt hat.

### GuiVideoOpenPal, GuiVideoDraw

- `GuiVideoOpenPal(v, h, w, hh, bpp, pitch, sel, pal)`: ein Bild mit eigenen
  Farben statt im Format des Bildschirms, 1, 4 oder 8 Bit je Punkt. Zeilen
  von oben ab 0 in `sel`, ab `pal` im selben Segment 2^`bpp` Farben zu 4 Byte
  (Blau, Grün, Rot, 0). Die Oberfläche rechnet die Farben um, ein Wechsel von
  Auflösung oder Farbtiefe stört nicht.
- `GuiVideoDraw(v, ya, yb)`: Zeilen `ya` bis vor `yb` jetzt zeichnen, mit den
  Farben, die gerade im Segment stehen. Kehrt zurück, wenn gezeichnet ist. 0:
  nicht gezeichnet.

`GuiVideoRect`, `GuiVideoPaint` und `GuiVideoClose` wie oben. So zeigt `CONHOST`
DOS-Spiele im Fenster.

```c
static GUIVIDEO v;
static WORD seg[2];

void film_start(HWND h)
{
    WORD i, f = GuiVideoFormat(0), pitch = 160 * ((f + 7) / 8);
    for (i = 0; i < 2; i++)
        seg[i] = DosAllocShrSeg(pitch * 100, 0);
    if (GuiVideoOpen(&v, h, 160, 100, f, pitch, 100, 1, 2, seg, 1)) {
        GuiVideoRect(&v, 0, 0, 320, 200);
        GuiVideoShow(&v, 0);
    }
}
```

## Klang

### GuiPlaySound

- `r = GuiPlaySound(name, fl)`: spielt eine WAV-Datei oder einen
  Systemklang aus WIN.INI, `[sounds]`. `name` = 0 hält an. Mit `SND_ASYNC`
  kehrt der Aufruf gleich zurück, `SND_LOOP` wiederholt, `SND_NODEFAULT`
  bleibt still, wenn es den Klang nicht gibt. Ergebnis 0, wenn nichts
  gespielt wird.

### GuiMciSend, GuiMciError

- `r = GuiMciSend(cmd, ret, n)`: Befehl an die Medienwiedergabe als Text,
  etwa `play C:\MUSIK\LIED.MID`. Die Antwort steht in `ret`. Ergebnis 0
  oder eine Fehlernummer.
- `r = GuiMciError(err, buf, n)`: Text zur Fehlernummer. Ergebnis 0, wenn
  sie unbekannt ist.

Kein `wait` im Befehl: das Programm wartet sonst mit und kann in der Zeit
nicht zeichnen. Besser mit `status ... mode` nachfragen.

## Programme und Einstellungen

### GuiWinExec, GuiExecDir

- `r = GuiWinExec(cmd, show)`: startet ein Programm jeder Art mit
  Parametern, `show` aus `SW_*`. Über 31 ist gestartet, sonst Fehler wie
  Windows (2 nicht gefunden, 8 zu wenig Speicher).
- `r = GuiExecDir(cmd, show, dir)`: vorher in das Verzeichnis `dir`
  wechseln. Ab 6.7 darf `cmd` auch ein Dokument nennen, dann startet das
  zugeordnete Programm damit (31: dem Dateityp ist keins zugeordnet).

Kommt das neue Programm nicht gleich mit seinem Fenster, wartet der Aufruf
darauf, höchstens 5 Sekunden.

### GuiGetProfile, GuiGetProfileInt, GuiWriteProfile, GuiGetWindowsDirectory

- `r = GuiGetProfile(file, sec, key, def, buf, n)`: Text aus einer
  INI-Datei, `def`, wenn der Eintrag fehlt. Mit `key` = 0 die Namen aller
  Einträge, jeder mit Null, am Ende eine zweite. Ergebnis: Länge.
- `r = GuiGetProfileInt(file, sec, key, def)`: Zahl, auch `0x...`.
- `r = GuiWriteProfile(file, sec, key, val)`: schreibt. `val` = 0 löscht
  den Eintrag, `key` = 0 den Abschnitt. Ergebnis 0 bei einem Fehler.
- `r = GuiGetWindowsDirectory(buf, n)`: Verzeichnis der Oberfläche, üblich
  `C:\DOS`. Ergebnis: Länge.

Ein Dateiname ohne Verzeichnis liegt im Verzeichnis der Oberfläche.
Eigene Programme nehmen am besten eine eigene Datei `NAME.INI`.

### GuiRegGetDword, GuiRegSetDword

- `r = GuiRegGetDword(path, name, def)`: Zahl aus der Registry, `def`,
  wenn sie fehlt.
- `r = GuiRegSetDword(path, name, v)`: schreibt sie und legt den Schlüssel
  an. Ergebnis 0, wenn es geklappt hat.

`path` ist der volle Pfad und beginnt mit `HKEY_LOCAL_MACHINE\`.

### GuiGetSystemMetrics, GuiGetSysColor

- `r = GuiGetSystemMetrics(i)`: Maße der Oberfläche (`SM_*`), Bildschirm
  mit `SM_CXSCREEN` und `SM_CYSCREEN`. Unbekannte Nummern ergeben 0.
- `r = GuiGetSysColor(i)`: Farbe `COLOR_*` als `RGB`. Eigene
  Steuerelemente damit zeichnen, der Benutzer kann sie ändern.

## Für Systemwerkzeuge

Diese Aufrufe wirken auf alle Programme. Sie sind für die Systemsteuerung und
den Task-Manager da.

### GuiSetSysColors, GuiSysParam, GuiSetDoubleClickTime, GuiGetDoubleClickTime, GuiSwapMouseButton, GuiSetCaretBlinkTime

- `GuiSetSysColors(n, idx, val)`: setzt `n` Farben (höchstens 21). Sie
  gelten, bis die Oberfläche endet.
- `r = GuiSysParam(act, p, pv, n, ini)`: Einstellung `SPI_SET*` setzen,
  `pv` und `n` sind die Daten. `ini`: 1 schreibt sie in WIN.INI, 2 meldet
  `WM_WININICHANGE`, 3 beides. Ergebnis 0 bei unbekannter Einstellung.
  Lesen geht damit nicht.
- `GuiSetDoubleClickTime(ms)`: Zeit für den Doppelklick, 0 stellt die
  Vorgabe von 500 ms her.
- `r = GuiGetDoubleClickTime()`: liest sie.
- `r = GuiSwapMouseButton(on)`: vertauscht die Maustasten. Ergebnis: der
  alte Stand.
- `GuiSetCaretBlinkTime(ms)`: Blinken der Schreibmarke, mindestens 100.

### GuiChangeDisplay

- `r = GuiChangeDisplay(colors, cx, cy)`: wechselt Farben und Auflösung.
  Ergebnis 0, wenn es geklappt hat, 1, wenn der alte Modus bleibt, -1 bei
  einem Fehler.

### GuiExitWindows, GuiExitWindowsRc

- `r = GuiExitWindows()`: beendet die Oberfläche und alle Programme darin.
  Ergebnis 0, wenn ein Programm abgelehnt hat; sonst kommt der Aufruf nicht
  zurück.
- `r = GuiExitWindowsRc(rc)`: ebenso, danach mit `EW_REBOOTSYSTEM` neu
  starten oder mit `EW_ATDOS_POWEROFF` ausschalten. `EW_ATDOS_FORCE` fragt
  die Programme nicht.

Das eigene Programm wird nicht gefragt, also vorher sichern.

### GuiTaskInfo, GuiEndTask

- `r = GuiTaskInfo(i, g)`: Platz `i` ab 0 der Taskliste, `g` zeigt auf
  `struct gtask`. Ergebnis 0 hinter dem letzten Platz. Ein leerer Platz
  liefert 1 und `used` = 0.
- `r = GuiEndTask(i, hart)`: beendet das Programm an Platz `i`. Mit `hart`
  = 0 bekommt es `WM_CLOSE` und darf nachfragen, mit 1 endet es sofort.
  Ergebnis 0, wenn dort keins ist oder es kein Fenster hat.

`struct gtask` und `EW_*` stehen in `guiproto.h`.

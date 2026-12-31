# Prüfung der VMware-Werkzeuge ohne VMware

QEMU kennt den Port 5658h, den Nachrichtenkanal (RPCI/TCLO) aber nicht.
`vmrpc_host.c` ergänzt ihn: Nachrichten an den Gast sind Dateien in einem
Verzeichnis, die Antworten stehen im Protokoll.

    bash tests/vmware/bauen.sh /tmp/qemu-8.2.2     # einmal, entpackter Quelltext
    export VMQEMU=/tmp/qemu-8.2.2/b/qemu-system-i386
    python3 tests/vmware/grund.py      # Anmelden, Uhr, Aufwachen, Neustart, Aus
    python3 tests/vmware/ablage.py     # Zwischenablage in beide Richtungen
    python3 tests/vmware/bild.py       # Auflösung nach dem Fenster, Zwischenablage in NOTEPAD
    python3 tests/vmware/maus.py       # Fenster ziehen mit PS/2- und USB-Maus zugleich, Ziehrahmen
    python3 tests/vmware/netz.py       # Adressen und Namen beim Wirt
    python3 tests/vmware/alt.py    # Zwischenablage nach alter Art (Fassung 1)
    python3 tests/vmware/setup.py neu  # Setup-CD, ebenso "alt" und "ohne"

Jeder Lauf dauert etwa eine Minute und braucht `build/atdos-hd.img`. Die
Gegenstelle ist nach den open-vm-tools nachgebaut, sie ersetzt den Versuch in
VMware nicht. Wo Kopfdateien und Code der open-vm-tools sich
widersprechen, gilt der Code: die Felder „Art“ und „Absender“ der Zwischenablage
sind dort vertauscht gefüllt, und eine Gegenstelle nach der Kopfdatei hat genau
diesen Fehler verdeckt. Ebenso die Befehle Zeichen für Zeichen aus deren Code nehmen,
nicht aus dem Dienst: ein Leerzeichen zu viel stand erst auf beiden Seiten.

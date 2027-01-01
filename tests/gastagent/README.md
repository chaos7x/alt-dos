# Prüfung des QEMU-Gastagenten (QEMUGA.EXE)

Der „Wirt“ ist ein Python-Programm, das dieselben Nachrichten schickt wie
Proxmox (`qemu-server`: FFh, `guest-sync-delimited`, dann der Befehl). Die Uhr
der VM liest es zum Vergleich selbst aus QEMU.

    python3 tests/gastagent/agent.py utc     # ebenso lokal, falsch, tz, modern
    python3 tests/gastagent/setup.py neu     # Setup-CD, ebenso alt, aus, ohne

Jeder Lauf dauert unter einer Minute, mehrere dürfen nebeneinander laufen.
Nötig sind `build/atdos-hd.img` bzw. `build/atdos-cd.iso`, `qemu-system-i386`,
mtools, dosfstools und Pillow; die VM kommt aus `tests/vmware/vm.py`.

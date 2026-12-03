# M5StickC Plus2 – Startmenü

Eine Firmware für den **M5StickC Plus2** (ESP32), die drei Programme unter einem Startmenü vereint:

1. **TV-Fernbedienung** über die eingebaute Infrarot-LED
2. **WLAN-Scanner** für die Hosentasche
3. **Wartungs-WLAN**: der Stick hängt per USB an einem Linux-Rechner und öffnet nach Freigabe
   durch den Administrator ein eigenes WLAN, über das man gezielt einzelne Dienste dieses Rechners
   erreicht (z. B. SSH)

Beim Einschalten erscheint ein Logo, danach das Menü.

## Bedienung

| Wo | Taste | Wirkung |
|---|---|---|
| Menü | B (Seite) | nächster Eintrag |
| Menü | A (vorn) | Eintrag starten |
| überall | Power (links) kurz | zurück ins Menü (etwa 6 s halten = ausschalten) |
| Fernbedienung | A / A lang / B / B lang | senden / „Alle aus“ / nächster Befehl / nächste Marke |
| Scanner, Liste | B / B lang / A | nächstes Netz / Kanalansicht / Netz verfolgen |
| Scanner, Kanäle | A oder B | zurück zur Liste |
| Scanner, Verfolgen | B / A | Ton an/aus / zurück zur Liste |
| Wartung | B | Sitzung beenden |

- Das Startlogo verschwindet nach 2,5 s oder mit einem Tastendruck.
- Nach 60 s ohne Tastendruck (im Menü und in der Fernbedienung) zeigt der Stick abgedunkelt das Logo.
  Eine beliebige Taste weckt ihn, ohne etwas auszulösen.
- Der Scanner hat keinen Ruhebildschirm (man läuft ja damit herum). Nach 5 Minuten ohne Tastendruck
  geht er ins Menü zurück und schaltet das WLAN ab.
- Meldet sich über USB das Brückenprogramm des Wartungs-WLANs, wechselt der Stick von selbst
  in die Wartung, auch aus dem Startbild und dem Ruhebildschirm.

## Die drei Programme

### TV-Fernbedienung

Sendet die gängigsten Befehle (Ein/Aus, Lauter, Leiser, Kanal +/−, Stumm) für Samsung, LG, Sony,
Philips (RC5 und RC6), Grundig, Panasonic und Toshiba. **„Alle aus“** sendet den Ausschalt-Code aller
Marken nacheinander. Taste B bricht das ab. Die rote LED blinkt beim Senden mit, weil sie am selben
Anschluss (GPIO 19) wie die IR-LED hängt.

Der Plus2 hat keinen IR-Empfänger und kann deshalb keine Codes anlernen.

### WLAN-Scanner

- **Liste:** alle Netze in Reichweite, das stärkste oben, etwa alle 6 Sekunden neu
- **Kanäle:** Belegung der Kanäle 1–13 mit Empfehlung (1, 6 oder 11)
- **Verfolgen:** ein Netz live messen (etwa 4-mal pro Sekunde, Signal in dBm mit Minimum und Maximum,
  auf Wunsch mit Ton). Damit lässt sich ein Router „aufspüren“.

Der ESP32 funkt nur im 2,4-GHz-Band. 5-GHz-Netze sieht der Scanner nicht.

### Wartungs-WLAN

Für Rechner ohne eigenes WLAN oder Netz, an die man trotzdem mit Laptop oder Handy heranwill:

1. Stick per USB an den Rechner stecken. Dort erscheint ein Passwortfenster, das nur das
   **Root-Passwort** akzeptiert.
2. Danach öffnet der Stick ein WPA2-WLAN **„Wartung-XXXX“** mit einem bei jedem Start neu
   erzeugten Passwort und zeigt Name, Passwort und QR-Code an.
3. Geräte in diesem WLAN erreichen unter `192.168.4.1` **nur** die freigegebenen Dienste dieses einen
   Rechners (Standard: SSH auf Port 22, ein Webserver über Port 80). Ins übrige Netz geht nichts weiter.
4. Taste B, Stick abziehen oder Brücke beenden → das WLAN geht spätestens nach 5 Sekunden aus.

**Technik:** Der Stick ist kein Router. Er nimmt TCP-Verbindungen auf den freigegebenen Ports an und reicht
sie als Kanäle über die serielle USB-Verbindung (2 Mbaud, Rahmen mit CRC16, bis zu 4 Kanäle) an das
Brückenprogramm auf dem Rechner weiter. Das Programm verbindet ausschließlich mit `127.0.0.1`. Es läuft als
rechteloser Systembenutzer, systemd lässt nur Verbindungen zu localhost zu.

Der Rechner-Teil (Brückenprogramm, Installer, udev-Regel, polkit-Freigabe, systemd-Dienste) liegt in
[`terminal/`](terminal/LIESMICH.md):

```bash
cd terminal
sudo ./installieren.sh --pruefen   # erst nur prüfen
sudo ./installieren.sh             # Optionen: --seriennummer NR, --ports 22:22,80:8000
```

Der Installer erkennt den angesteckten Stick und bindet die Freigabe an dessen **Seriennummer**; nur
dieser Stick kann sie später auslösen. Alternativ `--seriennummer NR` angeben (zu finden mit
`udevadm info /dev/ttyACM0 | grep SERIAL_SHORT`).
Getestet unter Debian 13 mit GNOME.

## Bauen und Aufspielen

Benötigt [PlatformIO](https://platformio.org/). Bibliotheken (werden automatisch geladen):
[M5Unified](https://github.com/m5stack/M5Unified) und
[IRremoteESP8266](https://github.com/crankyoldgit/IRremoteESP8266).

```bash
git clone https://github.com/Evereus/m5stick-menue.git
cd m5stick-menue
pio run -t upload
```

Der Anschluss ist in `platformio.ini` auf `/dev/ttyACM0` eingestellt. Unter Linux muss der Benutzer dafür
in der Gruppe `dialout` sein.

**Vorher sichern:** Wer eine andere Firmware auf dem Stick hat, kann den Flash-Inhalt vorher sichern
und später zurückspielen:

```bash
esptool.py --chip esp32 --port /dev/ttyACM0 read_flash 0 0x800000 sicherung.bin
esptool.py --chip esp32 --port /dev/ttyACM0 write_flash 0 sicherung.bin
```

## Aufbau

| Datei | Inhalt |
|---|---|
| `src/main.cpp` | Startmenü, Startlogo, Ruhebildschirm, Power-Taste |
| `src/ir.cpp` | TV-Fernbedienung |
| `src/scanner.cpp` | WLAN-Scanner |
| `src/wartung.cpp` | Wartungs-WLAN (Stick-Seite) |
| `src/logo.h` | Logo als 135×135-Bild im Format RGB565, erzeugt aus `bilder/logo_quelle.png` |
| `terminal/` | Rechner-Seite des Wartungs-WLANs |

## Stand

- Menü, Logo, Scanner und Wartungs-WLAN laufen auf dem Stick. Das Wartungs-WLAN ist mit dem Handy getestet.
- Die IR-Codes sind noch nicht an echten Fernsehern geprüft.

## Lizenz

MIT-Lizenz, siehe [`LICENSE`](LICENSE).

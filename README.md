# Deskbuddy (erweitert)

Erweiterte Version von [Deskbuddy](https://github.com/LextZip/Deskbuddy) von LextZip, einem kleinen
Schreibtisch-Dashboard auf einem ESP32-Touchdisplay ("Cheap Yellow Display", ESP32-2432S028 mit zwei
USB-Ports). Das Original zeigt Uhrzeit, Wetter, UV/KP-Index, einen Fokus-Timer und Notizen und lässt sich über
eine Weboberfläche einstellen. Daran hat sich nichts geändert.

Dazugekommen ist bei mir vor allem die Anbindung an Home Assistant:

- **Smart**: bis zu sechs Schalter-Kacheln (Lampen, Steckdosen, Szenen, Skripte, Rollläden, Schlösser …) und
  sechs Sensor-Kacheln. Lampen-Kachel gedrückt halten öffnet einen Dimmer, bei Farblampen auch Farbton,
  Sättigung und Weißton.
- **Music**: Spotify-Fernbedienung über die Spotify-Integration von Home Assistant, mit Albumcover,
  Fortschrittsbalken, Lautstärke und Auswahl des Abspielgeräts.
- **Cal**: Termine der nächsten sieben Tage aus bis zu drei HA-Kalendern.
- Home-Widgets für HA-Sensoren und den nächsten Termin.
- Display-Helligkeit und Touch-Kalibrierung direkt am Gerät (Info-Seite).
- Firmware-Update über WLAN, damit man nicht jedes Mal die BOOT-Taste drücken muss.
- Build mit PlatformIO statt Arduino IDE.

Die ursprüngliche Arduino-IDE-Version (`desk_buddy_github.cpp`, `User_Setup.h`, `SETUP_GUIDE.md`) liegt
unverändert im Hauptordner.

## Hardware

- ESP32-2432S028 **mit zwei USB-Ports** (Micro-USB und USB-C). Diese Version hat den ST7789-Controller,
  die Pinbelegung entspricht der `User_Setup.h` aus dem Original.
- Die ältere Version mit nur einem Micro-USB-Port (ILI9341) wird so nicht unterstützt. Dafür müsste in
  `platformio/platformio.ini` der Display-Treiber angepasst werden.

## Bauen und flashen

Voraussetzung ist [PlatformIO](https://platformio.org/) (CLI oder VS-Code-Erweiterung).

1. `platformio/src/secrets.example.h` nach `platformio/src/secrets.h` kopieren und WLAN-Daten, ein
   Passwort für das Web-Update und die spätere IP des Deskbuddy eintragen. `secrets.h` wird nicht mit
   eingecheckt.
2. Board per USB anschließen und flashen. Beim ersten Mal BOOT gedrückt halten:

   ```
   cd platformio
   pio run -t upload --upload-port COM5
   ```

3. Danach geht es auch über WLAN:

   ```
   pio run -e ota -t upload
   ```

   oder im Browser unter `http://<ip>/update` die `firmware.bin` hochladen.

Die Partitionstabelle ist `min_spiffs.csv` (zwei App-Slots für die Updates über WLAN). Wer vorher die
Original-Firmware drauf hatte, sollte das erste Mal per USB flashen, damit die neue Partitionstabelle
mitgeschrieben wird.

Hinweis für Windows: Wenn der Build mit `CreateProcess: No such file or directory` abbricht, ist die
Kommandozeile zu lang geworden (langer Benutzerpfad). Ein kurzer PlatformIO-Ordner hilft, z. B.
`set PLATFORMIO_CORE_DIR=C:\pio`.

## Home Assistant einrichten

Alles läuft über die Weboberfläche des Deskbuddy unter `http://<ip>/smart`:

- HA-Adresse und einen **Langlebigen Zugriffstoken** eintragen (in HA: Profil → Sicherheit).
- Entitäten für Schalter, Sensoren, Kalender und den Spotify-Mediaplayer eintragen.
- „Test connection“ prüft die Verbindung und jede Entität einzeln.

Der Token wird nur auf dem Gerät gespeichert und auf der Seite nie wieder angezeigt.

Für Spotify muss in Home Assistant die Spotify-Integration eingerichtet sein. In der Spotify-Developer-App
muss als Redirect URI `https://my.home-assistant.io/redirect/oauth` eingetragen sein, sonst kommt beim
Einrichten „redirect_uri: Not matching configuration“.

## Bekannte Einschränkungen

- Die Weboberfläche hat kein Passwort. Jeder im WLAN kann die Einstellungen ändern (den Token aber nicht
  auslesen).
- Die HTTPS-Verbindung zu Home Assistant prüft das Zertifikat nicht (wie schon die Wetter-Abfrage im Original).
- Spotify Play/Pause geht nur, wenn Spotify gerade auf irgendeinem Gerät aktiv ist.

## Lizenz

MIT, wie das Original. Ursprünglicher Code © LextZip, Erweiterungen © Justin Jung. Siehe [LICENSE](LICENSE).

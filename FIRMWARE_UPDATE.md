# Firmware-Update im Browser

Für das Update braucht es kein PlatformIO und kein Flash-Tool. Es reicht ein Laptop oder PC mit **Chrome** oder **Edge** (Windows, macOS oder Linux).

**Adresse:** https://karimtv15.github.io/robot-eyes/flash/

## Ablauf

1. Die Seite in Chrome oder Edge öffnen.
2. Den Roboter mit einem **USB-C-Datenkabel** anschließen.
3. **Firmware installieren** klicken und das Gerät wählen. Meist heißt es „USB JTAG/serial debug unit“ oder „Serielles USB-Gerät (COMx)“. Dann **Verbinden**.
4. **Install** bestätigen. Das Fenster von ESP Web Tools ist englisch. Nach etwa einer Minute erscheint „Installation complete“.
5. Der Roboter startet neu.

**Kein Gerät in der Liste?**
1. Anderes Kabel oder anderen Anschluss probieren.
2. Den Download-Modus starten: BOOT gedrückt halten, kurz RESET drücken, BOOT loslassen.
3. Nach dem Update einmal RESET drücken.

**Nicht möglich:** iPhone, Safari und Firefox. Sie haben kein Web Serial.

**Danach:** Solange der Roboter noch angeschlossen ist, kannst du auf https://karimtv15.github.io/robot-eyes/setup/ WLAN und Spotify für die Albumcover einrichten ([SPOTIFY_COVER.md](SPOTIFY_COVER.md)).

## Was geschrieben wird

Es sind dieselben vier Teile an denselben Adressen wie bei `pio run -t upload`. Die Teile sind ab Werk bitgleich mit dem kompletten Image (`firmware.factory.bin`), das ist geprüft.

| Datei | Adresse |
|---|---|
| `bootloader.bin` | 0x0 |
| `partitions.bin` | 0x8000 |
| `boot_app0.bin` | 0xE000 |
| `firmware.bin` | 0x10000 |

Folgende Bereiche werden **nicht** angefasst:
- NVS (0x9000) mit den Kopplungen und der Einstellung der Trinkerinnerung.
- LittleFS (0xC90000) mit der Aufgabenliste.

Das Manifest setzt `new_install_prompt_erase: false`. Damit gibt es keine Löschfrage und es wird nichts gelöscht.

Achtung: Die kompletten Images in `flash/` (Flash Download Tool, Adresse 0x0) füllen die Lücke bis 0x10000. Sie löschen dabei die Kopplungen, die Liste bleibt aber erhalten. Für Updates ist deshalb die Browser-Seite besser.

## Neue Version veröffentlichen (Entwickler)

```powershell
& "$env:USERPROFILE\.pio-venv\Scripts\pio.exe" run -e robot_eyes_185c
& "$env:USERPROFILE\.node\node.exe" tools\publish_firmware.mjs
```

1. `pio run` baut die Firmware.
2. `publish_firmware.mjs` kopiert die vier Teile nach `webapp/public/flash/firmware/`. Es schreibt `manifest.json` (Version aus `include/app_config.h`, Datum) und `SHA256SUMS.txt`. Es bricht ab, wenn `firmware.bin` nicht die erwartete Version enthält.
3. Danach committen und pushen. GitHub Pages veröffentlicht die Seite mit der Web-App.

## Technik

- `webapp/public/flash/index.html` ist eine statische deutsche Seite.
- Sie nutzt [ESP Web Tools](https://github.com/esphome/esp-web-tools) (Apache-2.0, devDependency `esp-web-tools`).
  - Das fertige Browser-Bundle kopiert `vite.config.ts` beim Build nach `flash/ewt/`.
  - Es gibt keinen CDN-Abruf.
- Der Service Worker der App lässt alles unter `/flash/` und `/setup/` durch. Er speichert die Update-Seite und die Firmware also nicht offline, man bekommt immer die aktuelle Version.
- Geprüft im Browser (localhost, `vite preview`):
  - Die Seite lädt, das Werkzeug ist aktiv und Web Serial ist verfügbar.
  - Alle vier Teile werden ausgeliefert (HTTP 200, richtige Größen).
  - Ohne angeschlossenes Board erscheint „No port selected“.
  - **Noch nicht getestet:** ein echter Flash-Vorgang über diese Seite.

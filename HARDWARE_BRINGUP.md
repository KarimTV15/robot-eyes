# HARDWARE_BRINGUP – der erste Tag mit dem echten Board

Ziel: in einer halben Stunde vom ausgepackten Board bis zur ersten Aufgabe vom iPhone auf dem Roboter. Jeder Schritt sagt, was zu sehen sein muss und was zu tun ist, wenn nicht.

**Geflasht wird erst nach ausdrücklicher Freigabe.** Bis dahin ist nichts davon auf echter Hardware geprüft.

Vorbereitung am PC (einmal, in PowerShell):

```powershell
cd "C:\Users\karim\Documents\Claude Projekte\Esp32\RobotEyes"; $pio = "$env:USERPROFILE\.pio-venv\Scripts\pio.exe"
```

## 1. Anschließen

USB-C-Kabel (mit Datenleitungen) an den PC. Prüfen, ob ein Port erscheint:

```powershell
& $pio device list
```

Erwartet: ein neuer COM-Port (USB-CDC des ESP32-S3). Wenn nicht: anderes Kabel; BOOT-Taste halten, RESET drücken, BOOT loslassen (Download-Modus).

## 2. Board-Variante bestimmen

Aufdruck auf der Platine oder Bestellung: **ESP32-S3-Touch-LCD-1.85** oder **…-1.85C**. Davon hängen die Touch-Pins ab (siehe `HARDWARE_REFERENCE.md`, Abschnitt 1). Im Folgenden steht `185` für die normale und `185c` für die C-Variante.

Im Zweifel zeigt der Hardware-Test es: Bei falscher Variante meldet `[touch] init` einen Fehler, und der I2C-Scan (`i`) findet den Touch-Controller 0x15 nicht.

## 3. Hardware-Test flashen (nach Freigabe)

```powershell
& $pio run -e hwtest_185 -t upload -t monitor
```

(C-Variante: `hwtest_185c`.) Im Monitor muss erscheinen:

| Ausgabe / Anzeige | Bedeutung | Wenn nicht |
|---|---|---|
| `board variant: …` | richtige Variante geflasht | Umgebung prüfen |
| `[mem] PSRAM found: yes, size 8388608` und `PSRAM write/read check: OK` | 8 MB PSRAM laufen | `platformio.ini`: `memory_type` |
| `[board] I2C + TCA9554: OK` | IO-Expander gefunden | Variante falsch? |
| `[display] init OK`, Farbbalken **ROT GRÜN BLAU WEISS** von oben nach unten | Display und Farben richtig | Farben invertiert → `-DROBOT_EYES_LCD_IPS=0`; Bild falsch/flackert → Init-Tabelle (`HARDWARE_REFERENCE.md` Punkt 1) |
| „TOP“ steht oben | Ausrichtung | Rotation in `hardware_config.h` |
| Helligkeit fährt 0 → 100 → 85 % | Backlight | — |
| `[touch] init: OK`, beim Zeichnen `[touch] DOWN raw(x,y) -> (x,y)`; Finger oben links ≈ (0,0), unten rechts ≈ (359,359) | Touch und Ausrichtung | Achsen vertauscht/gespiegelt → Touch-Mapping in `hardware_config.h` |

Tasten im Monitor: `b` Backlight, `c` Farben, `o` Ausrichtung, `t` Touch, `i` I2C-Scan, `m` Speicher. Monitor beenden: `Strg+C`.

**Erst weiter, wenn Display, Farben und Touch stimmen.** Abweichungen notieren; sie gehören in `HARDWARE_REFERENCE.md`.

## 4. Roboter-Firmware flashen (nach Freigabe)

```powershell
& $pio run -e robot_eyes_185 -t upload -t monitor
```

Erwartet im Monitor: `Robot Eyes … (ESP32-S3)`, `[mem] framebuffer 259200 bytes in PSRAM`, `[todo] LittleFS … bytes used`, `[todo] 0 tasks loaded`, `[ble] advertising as "Robot Eyes" (encrypted, passkey link)`. Auf dem Display: die Augen. Antippen, Wischen und `help` im Monitor prüfen.

Ab 0.4.0: Wischen nach links **oder** rechts → **Übersicht** mit vier Kacheln (Musik, Aufgaben, Bluetooth, Gerät). „Aufgaben“ → leere Liste („Keine Aufgaben vorhanden“). „‹ Übersicht“ → zurück; „Augen“ → zurück zu den Augen. `fps` im Monitor sollte auf den Augen etwa 58–60 zeigen.

## 5. Web-App auf dem iPhone

1. Web-App veröffentlichen (einmalig, `WEBAPP_SETUP.md` → GitHub Pages).
2. Auf dem iPhone **Bluefy** installieren und die `https://`-Adresse öffnen (`IPHONE_SETUP.md`).
3. Tab **Aufgaben** → **+** → Titel `Test the robot`, Priorität **Hoch** → **Aufgabe hinzufügen**.

## 6. Verbinden und synchronisieren

1. Tab **Roboter** → **Roboter verbinden** → „Robot Eyes“ wählen.
2. Der Roboter zeigt einen **6-stelligen Code**; iOS fragt danach → eingeben.
3. Erwartet in der App: „Verbinde …“ → „Synchronisiere …“ → „Synchronisiert“ mit Uhrzeit. Im Monitor: Verbindung und Synchronisation.

Wenn die Kopplung nicht klappt (Bluefy-Verhalten ist dazu nicht dokumentiert): in iOS das Gerät „ignorieren“, erneut versuchen. Klappt es weiter nicht, zum Eingrenzen die Firmware ohne Kopplung flashen (`robot_eyes_185_open`) und Schritt 6 wiederholen. Damit ist klar, ob es an der Kopplung oder an Bluetooth allgemein liegt.

## 7. Auf dem Roboter prüfen

1. Auf dem Roboter **wischen** → Übersicht → **Aufgaben** → „Test the robot“ mit rot-oranger Prioritätsmarke.
2. Am iPhone eine zweite Aufgabe anlegen → erscheint ohne Knopfdruck nach etwa einer Sekunde.
3. Am iPhone „Test the robot“ **abhaken** → auf dem Roboter durchgestrichen.
4. Auf dem Roboter eine Aufgabe **antippen** → am iPhone erledigt.
5. Roboter vom Strom trennen und wieder anschließen → nach dem Start zeigt die Liste dieselben Aufgaben (aus dem Flash), auch ohne iPhone.
6. Bluetooth am iPhone aus → Roboter zeigt weiter die Liste, Status „Nicht verbunden“. Bluetooth an, App öffnen → synchronisiert wieder.
7. Am iPhone Musik abspielen (Spotify oder Apple Music), Bluefy verbunden lassen → Übersicht → **Musik**: Titel und Interpret erscheinen; ⏯ ⏭ ⏮ am Roboter steuern das iPhone. Bleibt die Anzeige bei „iPhone bietet keine Mediensteuerung an“, siehe [MEDIA_INTEGRATION.md §4](MEDIA_INTEGRATION.md). Im Monitor zeigt `media` den Zustand.
8. „Augen“ → die Augen laufen normal weiter, mit gelegentlichem Umsehen, Hüpfen, Zwinkern.

## Was erst hier geprüft wird

Alles in diesem Dokument ist bisher nur im Emulator und mit Tests geprüft. Mit dem Board zum ersten Mal echt:

- Display-Init, Farben, Ausrichtung, Touch-Mapping, Backlight, PSRAM-Erkennung,
- Bildrate auf dem ESP32 (Ziel 60, mindestens 30 FPS) und Speicherverbrauch im Dauerbetrieb,
- BLE-Advertising, Kopplung mit Passkey, MTU-Aushandlung mit dem iPhone,
- Bluefys Web-Bluetooth-Verhalten (Methoden, Hintergrund, erneutes Verbinden),
- LittleFS auf dem echten Flash (Stromausfall während des Schreibens).

Ergebnisse bitte in `HARDWARE_REFERENCE.md` und `TEST_REPORT.md` eintragen.

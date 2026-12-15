# Robot Eyes — animierte Roboteraugen für das Waveshare ESP32-S3 1.85" Rund-Display

Zwei ausdrucksstarke blaue Roboteraugen auf einem runden 360×360-Display. Sie blinzeln, schauen sich um, folgen dem Finger, zeigen neun Emotionen und spielen kleine Szenen (Hüpfen, Augenrollen, Tagträumen …). Schlafen gehen sie nur, wenn man doppelt auf die Augen tippt, und ein zweites Doppeltippen weckt sie wieder ([SLEEP_MODE.md](SLEEP_MODE.md)).

![Alle Ausdrücke](assets/contact_sheet.png)

*Obere Reihe: neutral, happy, sad, angry, tired, surprised. Mitte: love, suspicious, wink, Blick links, rechts, oben. Unten: Blick unten und diagonal, Schlaf.*
*Die Bilder sind echte Ausgaben der Render-Engine (`--screenshots`).*

## Das System

| Teil | Was es tut | Doku |
|---|---|---|
| **Roboter** (ESP32-S3 1.85C, Firmware in `src/`) | Augen mit eigener Persönlichkeit. **Wischen nach links oder rechts** öffnet die **Übersicht** mit *Musik* (was das iPhone gerade spielt, mit Albumcover, ⏮ ⏯ ⏭), *Aufgaben*, *Bluetooth* und *Gerät*; „Augen“ oder 60 s Ruhe führen zurück. **Trinkerinnerung**: alle 60 Minuten (am Gerät-Bildschirm auf 45 oder aus umstellbar) erscheint ein Glas Wasser mit „Trinkpause!“; einmal tippen = getrunken. BLE-Peripheral, speichert die zuletzt bestätigte Liste im Flash und zeigt sie auch offline. Tippen auf eine Aufgabe hakt sie ab. Oberfläche auf Deutsch. | dieses README, [HARDWARE_REFERENCE.md](HARDWARE_REFERENCE.md), [MEDIA_INTEGRATION.md](MEDIA_INTEGRATION.md), [PERFORMANCE_REPORT.md](PERFORMANCE_REPORT.md), [DRINK_REMINDER.md](DRINK_REMINDER.md) |
| **Robot Tasks** (Web-App in `webapp/`) | To-do-App fürs iPhone (React + TypeScript, IndexedDB, offline-fähig, PWA). Hauptwerkzeug zum Bearbeiten; synchronisiert automatisch per Web Bluetooth (in Bluefy) und verbindet sich beim Öffnen von selbst. Liefert auf Wunsch die Albumcover. Kein Server, kein Konto. | [WEBAPP_SETUP.md](WEBAPP_SETUP.md), [IPHONE_SETUP.md](IPHONE_SETUP.md), [PAIRING.md](PAIRING.md) |
| **Protokoll** (`protocol/protocol.json`) | Eine Definition für Firmware, Web-App, Simulator, Tests und Doku: GATT-Service, Framing mit CRC, Acks, Retries, Deltas, transaktionale Übernahme, Konfliktregel. | [BLE_PROTOCOL.md](BLE_PROTOCOL.md) |
| **Emulator** (`emulator/`) | Der komplette Roboter auf dem PC, inklusive virtuellem BLE-Gerät für die Web-App (`ws://127.0.0.1:8765`, klar als Simulator gekennzeichnet). | [WINDOWS_BUILD.md](WINDOWS_BUILD.md) |

Stand, Tests und offene Punkte: [PROJECT_STATE.md](PROJECT_STATE.md), [TEST_REPORT.md](TEST_REPORT.md). Erster Tag mit dem Board: [HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md).

**Albumcover von Spotify:** Mit WLAN oder iPhone-Hotspot holt der Roboter das Cover selbst bei Spotify. Einmal einrichten auf https://karimtv15.github.io/robot-eyes/setup/ ([SPOTIFY_COVER.md](SPOTIFY_COVER.md)).

**Firmware-Update ohne Werkzeuge:** Board per USB-C an einen Laptop, in Chrome oder Edge https://karimtv15.github.io/robot-eyes/flash/ öffnen, „Firmware installieren“ ([FIRMWARE_UPDATE.md](FIRMWARE_UPDATE.md)). Aufgaben und Kopplung bleiben erhalten.

## Emulator zuerst

Die komplette Anwendung (Verhalten, Gesten, Emotionen, Render-Engine) ist plattformunabhängiges C++17 in `src/`. Desktop-Emulator und ESP32-Firmware rufen beide dieselbe `App::tick()` auf. Nur die Plattform-Klassen unterscheiden sich:

| Interface | Desktop | ESP32 |
|---|---|---|
| `IDisplay` | `DesktopDisplay` (Fenster mit Win32/GDI oder SDL2) | `WaveshareDisplay` (ST77916 QSPI über Arduino_GFX) |
| `ITouch` | `DesktopTouch` (Maus) | `WaveshareTouch` (CST816) |
| `IBacklight` | `DesktopBacklight` (Helligkeit simuliert) | `WaveshareBacklight` (LEDC-PWM GPIO5) |
| `IClock` | `DesktopClock` / `ManualClock` (Tests) | `Esp32Clock` |

Der Emulator simuliert die **Anwendung**. Er ist kein Nachweis, dass die ESP32-Hardware funktioniert (siehe [PROJECT_STATE.md](PROJECT_STATE.md)).

## Emulator bauen und starten (Windows)

Voraussetzung: Visual Studio 2022 oder die Build Tools mit C++-Workload (CMake und Ninja sind dort enthalten). SDL2 ist optional. Ohne SDL2 nutzt der Emulator ein natives Win32-Fenster.

```powershell
.\build.ps1
```

```powershell
.\build\release\RobotEyesEmulator.exe
```

Optionen: `--scale 2`, `--native` (1:1-Pixel), `--debug`, `--fps`, `--no-boot`, `--seed N`, `--soak SEKUNDEN`, `--hidden`, `--screenshots ORDNER`.
Mit SDL2 (liegt bereits unter `..\libs\SDL2-2.32.10`): `.\build.ps1 -SdlDir ..\libs\SDL2-2.32.10`. Unter Windows nutzt das SDL2-Backend Direct3D 11. Der SDL2-Standard Direct3D 9 ließ im Langzeitlauf den Speicher wachsen.

### Steuerung

| Maus | Wirkung |
|---|---|
| Klick | Tap → happy oder surprised (während der Trinkerinnerung: „getrunken“) |
| Doppelklick (auf die Augen) | einschlafen / im Schlaf: aufwachen |
| Dreifachklick | wink oder love |
| Gedrückt halten | happy, solange gehalten |
| Halten + bewegen | Augen folgen dem Zeiger |
| Wischen | Augen schauen kurz in die Richtung |
| Schnelle Klicks (4×) | genervt → angry |
| Schnell nach links oder rechts ziehen (Augen) | Übersicht öffnen |
| Übersicht: Klick auf eine Kachel / „Augen“ | Bereich öffnen / zurück zu den Augen |
| In einem Bereich: „‹ Übersicht“ oder seitlich wischen (Musik: nur wischen) | zurück zur Übersicht |
| Auf der Liste: ziehen / Klick | scrollen / Aufgabe abhaken |

| Taste | Aktion | Taste | Aktion |
|---|---|---|---|
| 1–9 | neutral, happy, sad, angry, tired, surprised, love, suspicious, wink | Space | Blinzeln |
| Pfeile | Blickrichtung | S / W | Schlafen / Aufwachen (Entwickler) |
| D | Emotions-Demo | F | FPS an/aus |
| F1 | Debug-Overlay | R | Reset |
| P / F12 | Screenshot nach `screenshots/` | N | nativer 1:1-Modus |
| ESC | Beenden | T | Aufgaben (von der Liste: Übersicht) |
| G | Augen ↔ Übersicht | O / C / V | Musik / Bluetooth / Gerät |
| ← / → (in Menüs) | zurück | J / U / Q | Musik: Play/Pause / weiter / zurück (SIMULATION) |
| Y | nächster Test-Titel (SIMULATION) | Z | simulierte Musik an/aus |
| ↑ / ↓ (auf der Liste) | scrollen | H | Hilfe |
| B | eingebautes Test-iPhone in/außer Reichweite | A / X | Aufgabe hinzufügen / abhaken (Test-iPhone) |
| M / L / E | Beispielliste / 60 Aufgaben / leere Liste | I | nächste Übertragung abbrechen |
| K | Verbindung der Web-App trennen | 0 | Trinkerinnerung jetzt zeigen |

Konsolenbefehle (im Emulator-Terminal oder über den seriellen Monitor des ESP32): `help`, `emo <name>`, `look <x> <y>`, `blink`, `sleep`, `wake`, `demo`, `fps`, `status`, `reset`, `overlay <off|fps|debug>`, `dash`, `todo`, `music`, `bt`, `device`, `eyes`, `media [play|pause|toggle|next|prev]`, `anim <name>` (eine Idle-Animation abspielen, z. B. `anim wiggle`), `ble forget` (Kopplungen löschen), `drink [now|off|<Minuten>]` (Trinkerinnerung: Status, sofort zeigen, Abstand); nur am ESP32 zusätzlich `bench` (Render-, Übertragungs- und Speicher-Messung). Groß-/Kleinschreibung ist egal.

## Tests

```powershell
.\build.ps1 -TestFilter unit
```

Web-App und Interop-Tests gegen den C++-Roboter: `npm test` in `webapp/` (siehe [WEBAPP_SETUP.md](WEBAPP_SETUP.md)). Alle Ergebnisse: [TEST_REPORT.md](TEST_REPORT.md).

| Kategorie | Inhalt |
|---|---|
| `unit` | Protokoll (Framing, CRC, JSON), Sync, Speicher (`DualSlotStore`), Easing, Emotions-Presets, Übergänge, Blick-Mapping, sicherer Bildbereich, Touch-Transformation, Gesten, Zustände, Prioritäten, Konsole, Canvas |
| `integration` | komplette Abläufe über die echte `App`: Navigation Augen ↔ Liste, Scrollen, Abhaken, Boot, Blinzeln, Taps, Doppeltap→Schlaf→Doppeltap→Wach (nie automatisch), Long-Press, Finger folgen, Swipe, Rapid-Taps→Angry, Demo, Verbindungszustände, Albumcover |
| `rendering` | Pixelprüfungen (runder Zuschnitt, Farbe, Symmetrie, Maße, Formen) und Vergleich mit Referenzbildern in `test/rendering/golden` |
| `regression` | 30 simulierte Minuten Zufallsbedienung: keine Verletzungen, **0 Heap-Allokationen** in der Hauptschleife, keine Verlangsamung |

Referenzbilder nach einer gewollten Optik-Änderung neu erzeugen: `build\release\robot_eyes_tests.exe rendering --update-golden`. Die neuen Bilder vorher in `build\release\test_output\` prüfen.

## ESP32-Firmware

Benötigt PlatformIO. Auf diesem Rechner liegt es in einer eigenen venv: `$env:USERPROFILE\.pio-venv\Scripts\pio.exe`. Die Konfiguration steht in [`platformio.ini`](platformio.ini). Sechs Umgebungen: `hwtest_185(c)`, `robot_eyes_185(c)` (BLE mit Kopplung) und `robot_eyes_185(c)_open` (BLE ohne Kopplung, zur Fehlersuche). Befehle: [WINDOWS_BUILD.md](WINDOWS_BUILD.md); erster Test mit dem Board: [HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md). **Geflasht wird nur nach ausdrücklicher Freigabe.**

1. **Zuerst den Hardware-Test flashen**: `pio run -e hwtest_185 -t upload` bzw. `hwtest_185c`. Danach mit `pio device monitor` prüfen: Farben, Orientierung, Touch-Koordinaten, PSRAM, Backlight.
2. Danach die Augen-Firmware: `pio run -e robot_eyes_185 -t upload` bzw. `robot_eyes_185c`.

Pins, Quellen und offene Punkte stehen in [HARDWARE_REFERENCE.md](HARDWARE_REFERENCE.md).

## Projektstruktur

```text
include/        config.h (alle Stellgrößen), app_config.h, hardware_config.h (Pins)
src/common/     Typen, Easing, Canvas (RGB565), Plattform-Interfaces
src/eyes/       EyesEngine, EyeRenderer (SDF-Software-Renderer), EmotionSystem, Formen
src/behavior/   BehaviorController (Zustandsmaschine), PriorityArbiter, IdleBehavior
src/input/      GestureRecognizer, TouchTransform
src/system/     App (Hauptschleife), SerialConsole, PerformanceMonitor
src/screens/    ScreenManager, BaseScreen, EyesScreen, MenuScreen, DashboardScreen, MusicScreen,
                InfoScreens (Bluetooth, Gerät), TodoScreen (runde To-do-Liste)
src/media/      Medienmodell, AMS-Parser, Albumcover-Speicher (Artwork), Spotify-Cover-Logik, simulierte Musikquelle
src/protocol/   Framing, CRC32, JSON (BLE-Protokoll, Roboterseite)
src/sync/       RobotLink (Sync-Logik), ConnectionPresence (Verbindungsanzeige), Advertising
                (Test-iPhone und virtuelles BLE in src/hardware/desktop/)
src/todo/       Aufgabenmodell, DualSlotStore (absturzsicheres Speichern)
src/ui/         Schriften, Painter (Zeichenfunktionen), Theme, TapSwipe
src/hardware/   desktop/ und esp32/ Plattform-Implementierungen
src/hwtest/     Hardware-Bring-up-Firmware
emulator/       Desktop-Emulator (Win32- und SDL2-Backend)
protocol/       protocol.json: einzige Quelle aller Protokoll-Konstanten
tools/          gen_protocol.mjs (erzeugt C++- und TS-Konstanten)
webapp/         Robot Tasks: iPhone-Web-App (React, TypeScript, Vite) und ihre Tests
test/           Unit-, Integrations-, Render- und Langzeittests
```

## Anpassen

Alle Optik- und Verhaltensparameter stehen in [`include/config.h`](include/config.h): Augengröße, Abstand, Farbe, Glow, Blinzel-Intervalle, Animationszeiten, Idle-Verhalten, Schlaf-Animation und Doppeltipp-Zeiten (einen Schlaf-Timeout gibt es nicht), Backlight, Gesten-Schwellen und Touch-Ausrichtung. Die Emotions-Presets stehen in `src/eyes/EmotionSystem.cpp`.

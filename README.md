# Robot Eyes — animierte Roboteraugen für das Waveshare ESP32-S3 1.85" Rund-Display

Zwei ausdrucksstarke blaue Roboteraugen auf einem runden 360×360-Display. Sie blinzeln, schauen sich um, folgen dem Finger, zeigen neun Emotionen, werden müde, schlafen ein und wachen bei Berührung wieder auf.

![Alle Ausdrücke](assets/contact_sheet.png)

*Obere Reihe: neutral, happy, sad, angry, tired, surprised. Mitte: love, suspicious, wink, Blick links, rechts, oben. Unten: Blick unten und diagonal, Schlaf.*
*Die Bilder sind echte Ausgaben der Render-Engine (`--screenshots`).*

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
| Klick | Tap → happy oder surprised |
| Doppelklick | wink oder love |
| Gedrückt halten | happy, solange gehalten |
| Halten + bewegen | Augen folgen dem Zeiger |
| Wischen | Augen schauen kurz in die Richtung |
| Schnelle Klicks (4×) | genervt → angry |

| Taste | Aktion | Taste | Aktion |
|---|---|---|---|
| 1–9 | neutral, happy, sad, angry, tired, surprised, love, suspicious, wink | Space | Blinzeln |
| Pfeile | Blickrichtung | S / W | Schlafen / Aufwachen |
| D | Emotions-Demo | F | FPS an/aus |
| F1 | Debug-Overlay | R | Reset |
| P / F12 | Screenshot nach `screenshots/` | N | nativer 1:1-Modus |
| ESC | Beenden | | |

Konsolenbefehle (im Emulator-Terminal oder über den seriellen Monitor des ESP32): `help`, `emo <name>`, `look <x> <y>`, `blink`, `sleep`, `wake`, `demo`, `fps`, `status`, `reset`, `overlay <off|fps|debug>`. Groß-/Kleinschreibung ist egal.

## Tests

```powershell
.\build.ps1 -TestFilter unit
```

| Kategorie | Inhalt |
|---|---|
| `unit` | Easing, Emotions-Presets, Übergänge, Blick-Mapping, sicherer Bildbereich, Touch-Transformation, Gesten, Zustände, Prioritäten, Konsole, Canvas |
| `integration` | komplette Abläufe über die echte `App`: Boot, Blinzeln, Taps, Doppeltap, Long-Press, Finger folgen, Swipe, Idle→Schlaf→Wach, Rapid-Taps→Angry, Demo |
| `rendering` | Pixelprüfungen (runder Zuschnitt, Farbe, Symmetrie, Maße, Formen) und Vergleich mit Referenzbildern in `test/rendering/golden` |
| `regression` | 30 simulierte Minuten Zufallsbedienung: keine Verletzungen, **0 Heap-Allokationen** in der Hauptschleife, keine Verlangsamung |

Referenzbilder nach einer gewollten Optik-Änderung neu erzeugen: `build\release\robot_eyes_tests.exe rendering --update-golden`. Die neuen Bilder vorher in `build\release\test_output\` prüfen.

## ESP32-Firmware

Benötigt PlatformIO. Auf diesem Rechner liegt es in einer eigenen venv: `$env:USERPROFILE\.pio-venv\Scripts\pio.exe`. Die Konfiguration steht in [`platformio.ini`](platformio.ini). Alle vier Envs kompilieren ohne Warnungen.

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
src/screens/    ScreenManager, BaseScreen, EyesScreen (Erweiterungspunkt für spätere Screens)
src/hardware/   desktop/ und esp32/ Plattform-Implementierungen
src/hwtest/     Hardware-Bring-up-Firmware
emulator/       Desktop-Emulator (Win32- und SDL2-Backend)
test/           Unit-, Integrations-, Render- und Langzeittests
```

## Anpassen

Alle Optik- und Verhaltensparameter stehen in [`include/config.h`](include/config.h): Augengröße, Abstand, Farbe, Glow, Blinzel-Intervalle, Animationszeiten, Idle-Verhalten, Schlaf-Timeout, Backlight, Gesten-Schwellen und Touch-Ausrichtung. Die Emotions-Presets stehen in `src/eyes/EmotionSystem.cpp`.

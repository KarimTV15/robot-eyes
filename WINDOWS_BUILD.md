# WINDOWS_BUILD – alle Build- und Testbefehle (Windows, PowerShell)

Alle Befehle starten im Projektordner:

```powershell
cd "C:\Users\karim\Documents\Claude Projekte\Esp32\RobotEyes"
```

## Werkzeuge auf diesem Rechner

| Werkzeug | Ort |
|---|---|
| Visual Studio 2022 Build Tools (MSVC, CMake, Ninja) | System |
| SDL2 2.32.10 (optional, für das SDL2-Fenster) | `..\libs\SDL2-2.32.10` |
| PlatformIO 6.2.0 (ESP32, Arduino-Core 4.0.0) | `$env:USERPROFILE\.pio-venv\Scripts\pio.exe` |
| Node.js 24 LTS (Web-App) | `$env:USERPROFILE\.node` (nicht im PATH) |

## 1. Emulator und C++-Tests

Win32-Fenster, baut und testet in `build\release`:

```powershell
.\build.ps1
```

SDL2-Fenster (Direct3D 11), in `build\sdl`:

```powershell
.\build.ps1 -SdlDir ..\libs\SDL2-2.32.10
```

Emulator starten (öffnet auch den virtuellen BLE-Roboter auf `ws://127.0.0.1:8765`):

```powershell
.\build\sdl\RobotEyesEmulator.exe
```

Wichtige Optionen: `--scale 2`, `--native`, `--debug`, `--fps`, `--no-boot`, `--seed N`, `--data ORDNER` (gespeicherte Roboter-Liste, Standard `robot_data`), `--fresh` (mit leerem Speicher starten), `--no-phone` (eingebautes Test-iPhone aus), `--ws-port N`, `--no-bridge`, `--soak SEKUNDEN`, `--hidden`, `--screenshots ORDNER`.

Tasten (Auswahl): Wischen links/rechts oder `G` Augen ↔ Übersicht, `T` Aufgaben, `O` Musik, `C` Bluetooth, `V` Gerät, `←/→` in Menüs zurück, `J/U/Q` simulierte Musik Play/Pause / weiter / zurück, `Y` nächster Test-Titel, `Z` simulierte Musik an/aus, `↑/↓` scrollen, Klick = abhaken, `B` eingebautes iPhone in/außer Reichweite, `A` Aufgabe hinzufügen, `X` abhaken, `M` Beispielliste, `L` 60 Aufgaben, `E` leere Liste, `I` nächste Übertragung abbrechen, `K` Verbindung der Web-App trennen, `H` Hilfe. Die Augen-Tasten (1–9, Leertaste, Pfeile, S, W, D, F, F1, R, N, P, Esc) sind unverändert.

C++-Tests einzeln (im Ordner `build\release`):

```powershell
.\robot_eyes_tests.exe unit
```

```powershell
.\robot_eyes_tests.exe integration
```

```powershell
.\robot_eyes_tests.exe rendering
```

```powershell
.\robot_eyes_tests.exe regression
```

Emulator-Dauertest (3 Minuten, unsichtbar, inklusive Rundgang durch die To-do-Liste):

```powershell
.\build\release\RobotEyesEmulator.exe --soak 180 --hidden --fresh --seed 777 --data "$env:TEMP\robot-soak-data"
```

## 2. Web-App

```powershell
$env:Path = "$env:USERPROFILE\.node;$env:Path"; cd webapp
```

```powershell
npm ci
```

```powershell
npm test
```

```powershell
npm run build
```

```powershell
npm run dev
```

Details: `WEBAPP_SETUP.md`. Die Interop-Tests in `npm test` brauchen `build\release\RobotEyesEmulator.exe` (vorher `.\build.ps1`).

## 3. ESP32-Firmware (PlatformIO)

Alle Umgebungen bauen (ohne Flashen):

```powershell
& "$env:USERPROFILE\.pio-venv\Scripts\pio.exe" run -e robot_eyes_185 -e robot_eyes_185c -e robot_eyes_185_open -e robot_eyes_185c_open -e hwtest_185 -e hwtest_185c
```

| Umgebung | Inhalt |
|---|---|
| `hwtest_185` / `hwtest_185c` | Hardware-Test: Farben, Formen, Touch, PSRAM, Backlight (zuerst flashen) |
| `robot_eyes_185` / `robot_eyes_185c` | Augen + To-do-Liste + BLE mit Kopplung (Passkey) |
| `robot_eyes_185_open` / `robot_eyes_185c_open` | wie oben, BLE ohne Kopplung (nur zur Fehlersuche) |

`pio run` ohne `-e` baut nur die Standardumgebung `robot_eyes_185`.

Flashen nur nach ausdrücklicher Freigabe, Ablauf in `HARDWARE_BRINGUP.md`.

## 4. Protokoll-Konstanten

Nach jeder Änderung an `protocol/protocol.json`:

```powershell
& "$env:USERPROFILE\.node\node.exe" tools\gen_protocol.mjs
```

Danach Emulator, Firmware und Web-App neu bauen. `npm run build` bricht ab, wenn die erzeugten Dateien veraltet sind.

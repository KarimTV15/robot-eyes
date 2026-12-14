# PROJECT_STATE — Robot Eyes

Stand: 2026-12-14 · Version 0.1.0

## Kurzfassung

| Bereich | Status |
|---|---|
| Anwendungskern (Engine, Emotionen, Verhalten, Gesten, Konsole) | ✅ umgesetzt, kompiliert (MSVC /W4, keine Warnungen) und getestet |
| Desktop-Emulator, Win32-Backend | ✅ gebaut, läuft, Screenshots visuell geprüft |
| Desktop-Emulator, SDL2-Backend | ✅ gebaut mit SDL2 2.32.10 (Direct3D 11), läuft mit 60 FPS |
| Testsuite (unit / integration / rendering / regression) | ✅ 4/4 CTest-Gruppen grün (51 + 15 + 6 + 1 Testfälle) |
| ESP32-Firmware + Hardware-Test-Firmware | ✅ **kompiliert** für 1.85 und 1.85C (4 Envs, keine Warnungen). Augen-Firmware: 464 KB, 25 KB statischer RAM |
| Physische Hardware | ❌ **ungetestet** (kein Board angeschlossen) |

## Verifiziert (mit Nachweis)

- **Tests:** `ctest` → unit 51/51, integration 15/15, rendering 6/6, regression 1/1.
- **Langzeittest (simuliert, deterministisch):** 30 Minuten Zufallsbedienung über die echte `App`:
  - 89 368 Frames, 176 Aktionen (44 Taps, 16 Doppeltaps, 19 Long-Press, 17 Drags, 15 Swipes, 9 Rapid-Tap-Serien, 24 Konsolenbefehle, 13 lange Pausen), 10× eingeschlafen und 10× aufgewacht
  - **0 Invarianten-Verletzungen** (kein hängender Zustand, Augen stets im sicheren Kreis, alle Werte endlich)
  - **0 Heap-Allokationen** in der Hauptschleife
  - Frame-Kosten im ersten 10-%-Abschnitt 188 µs, im letzten 221 µs, also keine Verschlechterung. Die Durchschnittswerte enthalten statische Frames, die übersprungen werden.
- **Echtzeit-Emulator:** `RobotEyesEmulator --soak 120 --hidden` (Win32-Backend, Desktop-PC): 7 199 Frames, **60,0 FPS im Schnitt**, schlechtestes 1-s-Fenster 59 FPS. Render-Zeit im Mittel 0,21 ms, maximal 5,2 ms. Speicher (Private Bytes) bleibt stabil zwischen 2,5 und 2,6 MB. 0 Verletzungen → PASS.
- **Echtzeit-Emulator, SDL2/D3D11:** `--soak 300 --hidden` mit 37 Aktionen und einer Schlaf-/Wachphase: 15 959 Frames, wach 60 FPS (schlechtestes Wach-Fenster 54,6), im Schlaf wie gewollt 15 FPS. Render-Zeit im Mittel 0,23 ms. Speicher 57,8 → 59,1 MB, also ein leichtes Restwachstum von ~0,2 MB/min. Das liegt im Treiber bzw. in SDL: Der App-Kern alloziert nachweislich nichts, und das Win32-Backend bleibt flach. 0 Verletzungen → PASS.
- **Visuelle Regression:** 18 Referenzbilder (9 Emotionen, 8 Blickrichtungen, geschlossene Augen). Sie wurden vor dem Festschreiben visuell geprüft (`assets/contact_sheet.png`).

## Nicht verifiziert / offen

1. ~~ESP32-Kompilierung~~ erledigt (siehe oben). Toolchain: PlatformIO 6.2.0, pioarduino espressif32 61.4.0, Arduino-Core 4.0.0, GFX Library 1.7.0.
2. **Hardware-Bring-up:** Der Ablauf steht in README, Abschnitt „ESP32-Firmware“, Schritt 1 (Hardware-Test). Die offenen Punkte (Init-Tabelle, IPS-Inversion, EXIO-Bits, USB-CDC, Touch-Bereich) stehen in [HARDWARE_REFERENCE.md §8](HARDWARE_REFERENCE.md).
3. **ESP32-Performance:** Desktop-FPS sagen nichts über den ESP32 aus. Erwartung: Der Software-Renderer kostet auf dem Desktop etwa 0,2–1 ms pro Frame. Auf dem ESP32-S3 (240 MHz, PSRAM) dürfte er ungefähr 10–30× langsamer sein. Dazu kommt die QSPI-Übertragung der Dirty-Rects. Gemessen wird mit dem Befehl `fps` auf dem Gerät. Hebel, falls nötig: 80 MHz QSPI, kleinerer Glow-Radius (`cfg::kGlowRadius`), Render-Task auf Core 0 parallel zur Übertragung.
4. ~~SDL2-Backend~~ erledigt. Gefunden und behoben: VSync halbierte die Bildrate auf 30 FPS; der SDL2-Standard-Renderer Direct3D 9 ließ den Speicher wachsen (~8 MB/min). Jetzt läuft es ohne VSync mit Direct3D 11.
5. **Echte 30-Minuten-Echtzeit-Session im Emulator** wurde nicht gefahren. Abgedeckt ist sie durch die simulierte 30-Minuten-Regression plus einen kurzen Echtzeitlauf.

## Architekturentscheidungen

- **Ein Software-Renderer für beide Ziele.** Er rechnet mit Signed-Distance-Fields (abgerundetes Rechteck, Herz, Happy-Bogen, Lid-Halbebenen), mit Kantenglättung und Glow, in einen RGB565-Framebuffer. Die Pixel auf dem Desktop sind damit identisch mit denen auf dem ESP32. Die Referenzbilder gelten deshalb für beide.
- **Dirty-Rect + Frame-Skip:** Nur die Vereinigung der alten und neuen Augen-Bounding-Boxes wird neu gezeichnet und übertragen. Unveränderte Frames werden ausgelassen. Im Schlaf läuft die App mit 15 FPS.
- **PriorityArbiter:** Slots für Schlaf/Wach > Touch-Folgen > Gesten > Debug > Reaktionen > Idle > Neutral, jeweils mit getrennten Emotions- und Blick-Kanälen. Ein Blinzeln läuft unabhängig in der Engine. Emotionen und Blick überblenden vom aktuellen Zustand aus, ohne Sprünge.
- **Kein `new` in der Hauptschleife** (vom Soak-Test geprüft). Der Framebuffer wird einmalig angelegt (ESP32: PSRAM).

## Nächste Schritte

1. Board per USB anschließen.
2. Hardware-Test flashen (`pio run -e hwtest_185 -t upload`) und die Punkte aus HARDWARE_REFERENCE §8 abhaken.
3. Augen-Firmware flashen, `fps`/`status` messen und die Werte hier eintragen.

# PROJECT_STATE — Robot Eyes + Robot Tasks

Stand: 2026-12-14 · Firmware **0.4.0** · Protokoll v1 (unverändert) · Board: **Waveshare ESP32-S3 1.85C** an COM3

## Kurzfassung

| Bereich | Status |
|---|---|
| Augen (Engine, Emotionen, Gesten, Schlaf) | ✅ Design und Größe unverändert (`kEyeScale = 0.80`) |
| Verspielte Persönlichkeit (neugieriges Umsehen, Hüpfen, müder Moment, Blick zum Nutzer, Zwinkern, Staunen, Vorab-Bewegung) | ✅ umgesetzt, getestet (Vielfalt, Abklingzeiten, unterbrechbar) |
| Berührung: Blick zur Berührungsstelle, Reaktionen wechseln sich ab | ✅ |
| Dashboard „Übersicht“ (Wischen links **oder** rechts auf den Augen) mit Musik, Aufgaben, Bluetooth, Gerät | ✅ umgesetzt, Referenzbilder, auf dem Board gemessen |
| Musik über Apple Media Service (Titel, Interpret, Status, ⏮ ⏯ ⏭; kein Cover) | ✅ gebaut und geflasht; ❌ **mit echtem iPhone ungetestet** ([MEDIA_INTEGRATION.md](MEDIA_INTEGRATION.md)) |
| Geschwindigkeit am Board | ✅ 19–23 → **58–60 FPS** (Augen), Menüs 112 → 21 ms Vollbild ([PERFORMANCE_REPORT.md](PERFORMANCE_REPORT.md)) |
| Speichern der Aufgaben ohne Ruckeln (Hintergrund-Task, ACK erst nach dem Schreiben) | ✅ Desktop-getestet; am Board gebootet, Sync mit iPhone noch ungetestet |
| Deutsche Oberfläche: Roboter und Web-App | ✅ alle sichtbaren Texte, Daten im Format TT.MM.JJJJ |
| BLE-Sync-Protokoll v1 | ✅ unverändert kompatibel |
| Web-App (React, IndexedDB, PWA, Web Bluetooth) | ✅ 43 Tests grün, Build OK; ⚠️ neue Version **noch nicht veröffentlicht** (Push nur nach Freigabe) |
| Emulator (SDL2/Direct3D 11 bzw. Win32) | ✅ alle neuen Bildschirme, simulierte Musik deutlich als SIMULATION markiert |

## Architektur (0.4.0)

```text
Augen ⇄ (Wischen links/rechts) ⇄ Übersicht ─┬─ Musik      ← IMediaSource: AmsClient (ESP32) | SimMediaSource (Emulator)
                                            ├─ Aufgaben   ← RobotLink (Sync) → AsyncFileStore → DualSlotStore → LittleFS
                                            ├─ Bluetooth  ← RobotLink-Status
                                            └─ Gerät      ← ISystemInfo, PerformanceMonitor
```

- **Bildschirme** (`src/screens/`): `MenuScreen` als Basis (Tippen beim Loslassen, gedrückter Zustand, Zurück-Pill, nach 60 s ohne Berührung zurück zu den Augen). Jede Seite hat ihre eigene Datei. Gemeinsames Aussehen kommt aus `src/ui/Theme`.
- **Zeichnen:** ein Software-Renderer für Board und Emulator. Augen über SDF mit LUT und Sub-Kacheln, auf beide Kerne verteilt. Menüs über `Painter`, der Innenflächen zeilenweise füllt. Übertragung als DMA-QSPI-Dirty-Rect.
- **Hintergrundarbeit:**
  - BLE-Ereignisse über eine Queue.
  - AMS-Rückrufe im NimBLE-Host-Task, Zustand unter Mutex kopiert.
  - Flash-Schreiben im Task `todo-save` (Kern 0).
  - Die Render-Schleife wartet auf nichts davon.
- **Persönlichkeit** (`IdleBehavior`): gewichtete Auswahl, keine direkte Wiederholung, Abklingzeiten von 6–30 s, mehrstufige Abläufe als Schrittliste. Alles läuft im Idle-Prioritätsslot, sodass Berührung, Gesten und Schlaf immer Vorrang haben.

## Verifiziert (mit Nachweis)

- **C++-Tests:** unit 80, integration 44, rendering 12, regression 1 – alle grün.
- **Web-App:** 43 Tests grün, davon 11 Interop-Tests gegen den echten C++-Roboter. `npm run build` OK.
- **Board 1.85C:**
  - 59 FPS in `status`.
  - Vollbild-Zeiten aller Bildschirme (Tabelle in PERFORMANCE_REPORT).
  - Heap frei 132 KB, PSRAM frei 7,97 MB.
  - BLE-Advertising „Robot Eyes“.
  - AMS-Client startet ohne Fehler.
- **PlatformIO:** Ergebnisse aller Umgebungen in [TEST_REPORT.md](TEST_REPORT.md).

## Offen / braucht echtes Gerät

1. **iPhone + Bluefy:** Sync mit der Hintergrund-Speicherung und AMS-Musik (insbesondere ob iOS AMS auf der Bluefy-Verbindung anbietet).
2. **Sichtprüfung am Display:** Farben und Ausrichtung der neuen Bildschirme, Lesbarkeit, Touch-Treffer der Kacheln und Knöpfe.
3. **Langzeitlauf am Board** (mehrere Stunden mit BLE und Syncs).
4. **Web-App veröffentlichen:** neue deutsche Version per Push auf GitHub Pages, nur nach Freigabe.
5. **Finale Firmware 0.4.0 flashen:** nur nach Freigabe. Auf dem Board läuft gerade eine Testversion desselben Codes, noch mit der Versionsnummer 0.3.1.

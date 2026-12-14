# PROJECT_STATE — Robot Eyes + Robot Tasks

Stand: 2026-12-14 · Firmware 0.3.0 · Protokoll v1 · Web-App 0.3.0

## Kurzfassung

| Bereich | Status |
|---|---|
| Augen (Engine, Emotionen, Verhalten, Gesten, Konsole) | ✅ unverändert; genehmigte Größe (`kEyeScale = 0.80`) beibehalten |
| To-do-Bildschirm am Roboter (rund, scrollbar, Abhaken, Offline-Anzeige) | ✅ umgesetzt, getestet, Referenzbilder geprüft |
| Navigation (rechts → Liste, links → Augen, `T`) | ✅ umgesetzt, getestet (Integration + Dauertest + Demo) |
| BLE-Protokoll v1 (eine Quelle: `protocol/protocol.json`) | ✅ spezifiziert, in C++ und TypeScript umgesetzt, gegeneinander getestet |
| Speicherung am Roboter (`DualSlotStore`, LittleFS) | ✅ umgesetzt; Abbruch an jeder Byte-Position getestet (Desktop) |
| ESP32-BLE-Peripheral (Arduino-Core 4.0, Kopplung mit Passkey) | ✅ **kompiliert**; ❌ auf Hardware ungetestet |
| Web-App „Robot Tasks“ (React, IndexedDB, PWA, Web Bluetooth) | ✅ gebaut, 42 Tests grün, im Browser mit dem virtuellen Roboter vorgeführt |
| Virtueller BLE-Roboter im Emulator | ✅ umgesetzt (WebSocket nur auf 127.0.0.1), Fehlerinjektion |
| Bluefy auf dem iPhone | ❌ **ungetestet**; Dokumentation von Bluefy lückenhaft (siehe `IPHONE_SETUP.md`) |
| Physische Hardware | ❌ **ungetestet** (Board noch nicht da) |

Zahlen und Befehle: [TEST_REPORT.md](TEST_REPORT.md).

## Architektur

```text
 iPhone (Bluefy)                                    Roboter (ESP32-S3)
 ┌──────────────────────────┐   BLE GATT (v1)     ┌──────────────────────────────┐
 │ Robot Tasks (webapp/)    │  COMMAND/DATA/ACK/  │ Esp32BleTransport            │
 │  UI (React)              │  STATUS/INFO        │  RobotLink (src/sync)        │
 │  TaskRepository (IDB)    │◄───────────────────►│  DualSlotStore → LittleFS    │
 │  SyncEngine              │  Framing+CRC, Acks  │  TodoScreen ◄─► EyesScreen   │
 │  WebBluetooth | Simulator│                     │  (gleiche App wie Emulator)  │
 └──────────────────────────┘                     └──────────────────────────────┘
            │ ws://127.0.0.1:8765 (nur Entwicklung, als „Simulator“ gekennzeichnet)
            ▼
 Emulator: WsBridge → derselbe RobotLink-Code, Speicher in robot_data/
```

- **Eine Protokolldefinition:** `protocol/protocol.json` → `tools/gen_protocol.mjs` → `include/protocol_generated.h` + `webapp/src/protocol/generated.ts`. Build und Tests brechen ab, wenn eine Seite veraltet ist.
- **Das iPhone ist führend.** Der Roboter hält eine Kopie, übernimmt sie nur nach vollständiger, geprüfter Übertragung (alle Frames, Länge, CRC32, gültiges JSON) und speichert sie absturzsicher. Abhaken am Roboter läuft als Änderungswunsch zurück; Konfliktregel über `editedAt` (iPhone-Bearbeitung gewinnt, mit Hinweis).
- **Deltas statt ganzer Listen**, wenn `syncId` und bestätigte Revision passen; sonst Snapshot (max. 100 Aufgaben, offene zuerst).
- **Ein Software-Renderer für beide Ziele** (SDF, RGB565), Dirty-Rects, kein `new` in der Hauptschleife (vom Dauertest geprüft). Der To-do-Bildschirm nutzt dieselbe Pipeline.
- **Emulator-Fenster:** SDL2 mit Direct3D 11 (D3D9 ließ den Speicher wachsen), ohne VSync, App taktet selbst; im Schlaf 15 FPS gewollt.

## Verifiziert (mit Nachweis)

- C++-Tests: unit 72, integration 40, rendering 10, regression 1 – alle grün.
- Simulierte 30-Minuten-Regression: 101 725 Frames, 325 Aktionen (davon 70 Wischgesten inklusive Listen-Rundgang), 12× Schlaf/Wach, 0 Verletzungen, **0 Heap-Allokationen** in der Hauptschleife, Frame-Kosten 175 → 180 µs (keine Verschlechterung).
- Echtzeit-Dauertest (Win32, 180 s): 0 Verletzungen, To-do-Liste 3× geöffnet, wach 59,9 FPS, Speicher 3,1–3,2 MB stabil, Sync „synced“.
- Web-App: 42 Tests grün, davon 11 Interop-Tests gegen den echten C++-Roboter (Abbrüche, beschädigte/fehlende/doppelte Frames, Timeouts, Neustarts, 130 Aufgaben mit Unicode bei MTU 23 und 247).
- End-to-End-Demo (23 Schritte) im SDL2-Emulator + Web-App im Browser, Bilder in `screenshots/e2e/`.
- ESP32: alle sechs PlatformIO-Umgebungen kompilieren (Werte in `TEST_REPORT.md`).

## Nicht verifiziert / offen (hardwareabhängig)

1. **Board-Bring-up:** Display-Init (ST77916-Tabelle), IPS-Inversion, EXIO-Bits, USB-CDC, Touch-Bereich – siehe [HARDWARE_REFERENCE.md §8](HARDWARE_REFERENCE.md), Ablauf in [HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md).
2. **ESP32-Leistung:** Desktop-FPS sagen nichts über den ESP32. Messen mit `fps`/`status` auf dem Gerät.
3. **BLE auf echter Hardware:** Advertising, Kopplung mit Passkey, MTU-Aushandlung, Stabilität. Ausweichweg zum Eingrenzen: `_open`-Umgebungen.
4. **Bluefy:** Unterstützung der verwendeten Web-Bluetooth-Methoden, Kopplungsdialog, Verhalten im Hintergrund, Home-Bildschirm/Service Worker – nicht dokumentiert, erst mit iPhone prüfbar.
5. **LittleFS auf echtem Flash** bei Stromausfall (auf dem Desktop mit Abbruch an jeder Byte-Position getestet).
6. **Hosting:** Workflow für GitHub Pages liegt bereit; veröffentlicht ist noch nichts (kein Remote-Repository, es wird nichts gepusht).

## Nächste Schritte

1. Board anschließen → [HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md) (Flashen erst nach Freigabe).
2. Web-App auf GitHub Pages veröffentlichen ([WEBAPP_SETUP.md](WEBAPP_SETUP.md)) und in Bluefy öffnen ([IPHONE_SETUP.md](IPHONE_SETUP.md)).
3. Ergebnisse in `HARDWARE_REFERENCE.md` und `TEST_REPORT.md` nachtragen.

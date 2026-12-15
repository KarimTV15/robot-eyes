# PROJECT_STATE — Robot Eyes + Robot Tasks

Stand: 2026-12-15 · Firmware **0.6.0** (gebaut, **nicht geflasht**) · Web-App 0.4.0 + Seiten `/flash/` und `/setup/` · Protokoll v1 (unverändert) · Board: **Waveshare ESP32-S3 1.85C**, darauf läuft 0.5.0 (0.5.1 über die Update-Seite möglich)

## Neu in 0.6.0

| Bereich | Status |
|---|---|
| **Albumcover von Spotify über WLAN** (Heim-WLAN oder iPhone-Hotspot, bis zu 3 Netze): Roboter holt das Cover selbst, nur wenn ein Lied ohne Cover angezeigt wird, nur wenn Spotify dasselbe Lied spielt ([SPOTIFY_COVER.md](SPOTIFY_COVER.md)) | ✅ Logik, Abgleich, Skalierung, Befehle: 16 Unit-Tests; Firmware baut. ❌ **am Gerät ungetestet** (WLAN, HTTPS, JPEG, Speicher, FPS) |
| **Einrichtungsseite** `/setup/`: Spotify-Anmeldung (PKCE), WLAN-Netze, Übertragung per Web Serial | ✅ lokal im Browser geprüft (Fehlerfälle, Weiterleitung zu Spotify); echte Anmeldung und Übertragung ungetestet |
| **Bluefy-Fix**: Roboter kündigt sich auch im verbundenen Zustand an | ✅ baut; ❌ mit iPhone ungetestet |
| **Firmware-Update im Browser** `/flash/` ([FIRMWARE_UPDATE.md](FIRMWARE_UPDATE.md)) | ✅ online; echtes Flashen darüber ungetestet |
| Konsole `wifi …`, `spotify …`; Zeilenlänge 320 Zeichen | ✅ |

## Neu in 0.5.1

| Bereich | Status |
|---|---|
| **Trinkerinnerung** alle 60 Min (am Gerät-Bildschirm 45 / aus): Glas mit Wasser unter den Augen, „Trinkpause!“, Tippen = getrunken („Prost!“), nie im Schlaf, wartet auf die Augen, Abstand bleibt nach Neustart ([DRINK_REMINDER.md](DRINK_REMINDER.md)) | ✅ 8 Unit-, 8 Integrations-, 1 Konsolen- und 1 Bildtest; alle 6 Firmware-Varianten bauen; am Board noch nicht geflasht |
| Konsole `drink [now|off|<Minuten>]`, Emulator-Taste 0 | ✅ |

## Neu in 0.5.0

| Bereich | Status |
|---|---|
| Schlaf **nur per Doppeltipp**, nie automatisch; Display bleibt an, BLE läuft weiter ([SLEEP_MODE.md](SLEEP_MODE.md)) | ✅ umgesetzt, 10 eigene Tests + Soak-Prüfung; am Board: `sleep`/`wake` per Konsole OK (Hintergrundlicht bleibt 85 %, BLE bleibt verbunden, 15 FPS), 4 min ohne Berührung → kein Schlaf; Doppeltipp per Finger noch ungetestet |
| Einmal koppeln: AMS-Solicitation im Advertising (Roboter in iOS-Einstellungen → Bluetooth), Bonds bleiben gespeichert, Security Request bei jeder Verbindung, schnelles/langsames Advertising ([PAIRING.md](PAIRING.md)) | ✅ umgesetzt und getestet (Layout, Zustände); am Board: das schon gekoppelte iPhone hat sich nach dem Flash-Neustart **von selbst wieder verbunden** (`paired phone known: yes`, `connects 1 losses 0`); Erst-Kopplung und Eintrag in Einstellungen mit 0.5.0 nicht neu geprüft |
| Sechs Verbindungszustände (Nicht verbunden … Erneuter Verbindungsversuch) am Roboter und in der Web-App, Backoff ohne Doppelverbindungen | ✅ C++- und Web-Tests |
| Echte Albumcover: Roboter meldet den Titel, die Web-App sucht das Cover (opt-in, iTunes-Suche), sendet 96×96 RGB565 mit CRC/ACK/Retry; Cache am Roboter (4) und in der App (40) | ✅ C++-, Web- und Interop-Tests, Ende-zu-Ende im Emulator mit der echten Web-App; Bluefy/iPhone ungetestet |
| Musikplayer: Zurück-Pill und Punkte entfernt, größere Bedienelemente (Wunsch), Zurück per Wischen | ✅ Referenzbilder aktualisiert |
| Neue Idle-Szenen: Augenrollen, Freudentanz, Tagtraum, schüchternes Lächeln (gewichtet, mit Abklingzeiten); Entwicklerbefehl `anim <name>` | ✅ getestet (alle Animationen im sicheren Blickbereich) |
| Konsole `ble forget` (Kopplungen löschen) | ✅ |

## Kurzfassung

| Bereich | Status |
|---|---|
| Augen (Engine, Emotionen, Gesten, Schlaf) | ✅ Design und Größe unverändert (`kEyeScale = 0.80`) |
| Verspielte Persönlichkeit (neugieriges Umsehen, Hüpfen, müder Moment, Blick zum Nutzer, Zwinkern, Staunen, Vorab-Bewegung) | ✅ umgesetzt, getestet (Vielfalt, Abklingzeiten, unterbrechbar) |
| Berührung: Blick zur Berührungsstelle, Reaktionen wechseln sich ab | ✅ |
| Dashboard „Übersicht“ (Wischen links **oder** rechts auf den Augen) mit Musik, Aufgaben, Bluetooth, Gerät | ✅ umgesetzt, Referenzbilder, auf dem Board gemessen |
| Musik über Apple Media Service (Titel, Interpret, Status, ⏮ ⏯ ⏭; Cover ab 0.5.0 über die Web-App) | ✅ gebaut und geflasht; ❌ **mit echtem iPhone ungetestet** ([MEDIA_INTEGRATION.md](MEDIA_INTEGRATION.md)) |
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

- **C++-Tests (0.5.1):** unit 97, integration 69, rendering 13, regression 1 – alle grün.
- **Web-App (0.4.0):** 57 Tests grün, davon 12 Interop-Tests gegen den echten C++-Roboter (neu: Cover Ende-zu-Ende). `tsc` und `npm run build` OK.
- **Board 1.85C:**
  - 59 FPS in `status`.
  - Vollbild-Zeiten aller Bildschirme (Tabelle in PERFORMANCE_REPORT).
  - Heap frei 132 KB, PSRAM frei 7,97 MB.
  - BLE-Advertising „Robot Eyes“.
  - AMS-Client startet ohne Fehler.
- **PlatformIO:** Ergebnisse aller Umgebungen in [TEST_REPORT.md](TEST_REPORT.md).

## Offen / braucht echtes Gerät

1. **iPhone + Bluefy:** Sync mit der Hintergrund-Speicherung und AMS-Musik. Ab 0.5.0 zusätzlich:
   - Erscheint der Roboter in Einstellungen → Bluetooth (AMS-Solicitation)?
   - Verbindet iOS ihn nach einem Neustart von selbst?
   - Nutzt Bluefy denselben Bond?
   - Kann Bluefy das Cover-Bild lesen (CORS)?
   - Testschritte: [PAIRING.md](PAIRING.md).
2. **Sichtprüfung am Display:** Farben und Ausrichtung der neuen Bildschirme, Lesbarkeit, Touch-Treffer der Kacheln und Knöpfe.
3. **Langzeitlauf am Board** (mehrere Stunden mit BLE und Syncs).
4. **Web-App veröffentlichen:** neue deutsche Version per Push auf GitHub Pages, nur nach Freigabe.
5. ~~Firmware 0.5.0 flashen~~ erledigt am 2026-12-15 (Messwerte in [TEST_REPORT.md](TEST_REPORT.md)).
6. **Am Board messen (nach dem Flashen):**
   - FPS mit Cover auf dem Musikbildschirm.
   - Dauer einer Cover-Übertragung (geschätzt 1,5–3 s; noch nicht gemessen).
   - Doppeltipp-Erkennung über den CST816.

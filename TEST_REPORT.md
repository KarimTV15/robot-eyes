# TEST_REPORT

## Firmware 0.6.0 (Spotify-Cover über WLAN, Bluefy-Fix, Einrichtungsseite)

Stand: 2026-12-15 · **nicht geflasht** · **am Gerät ungetestet**: WLAN, HTTPS, JPEG, Speicher/FPS mit WLAN, Bluefy nach dem Fix

| Prüfung | Ergebnis |
|---|---|
| C++ unit | **113 Tests, 0 Fehler** (neu: 16 in `test_spotify_cover.cpp` – Spotify-JSON lesen inkl. Podcast/Unicode/Werbung, Token/Fehler, Lied-Abgleich, Zuschneiden + Verkleinern, Ablaufplan: Normalfall, falsches Lied → aufgeben, 401/429/Backoff, Login abgelehnt, WLAN-Backoff, Bildfehler; Befehle `wifi`/`spotify` inkl. Hex mit Leerzeichen/Umlauten; Cover-Speicher; Emulator-Antwort) |
| C++ integration | **69 Tests, 0 Fehler** |
| C++ rendering | **13 Tests, 0 Fehler** |
| C++ regression (30 min Soak) | **0 Fehler**, 81 793 Frames, 0 Heap-Allokationen in der Schleife |
| Web-App | `tsc` ok, **57 Tests, 0 Fehler**, Build ok |
| Setup-Seite (lokal, Chrome) | Fehlerfälle (keine Client ID, nichts zu übertragen, Passwort zu kurz, Abbruch bei Spotify, falscher `state`) und Weiterleitung zu accounts.spotify.com geprüft; echte Anmeldung und Übertragung per USB **nicht** getestet |
| PlatformIO `robot_eyes_185c`, `robot_eyes_185` | **SUCCESS**; RAM 73 136 B (22,3 %, vorher 48 396), Flash 1 926 902 / 1 926 914 B (29,4 %, vorher 1,03 MB) – WLAN + TLS |

Update-Seite `/flash/` liefert 0.6.0 (1.85C).

## Firmware 0.5.1 (Trinkerinnerung)

Stand: 2026-12-15 · **nicht geflasht** (auf dem Board läuft 0.5.0)

| Prüfung | Ergebnis |
|---|---|
| C++ unit | **97 Tests, 0 Fehler** (neu: 8 × `drink_*`, `console_parse_drink`) |
| C++ integration | **69 Tests, 0 Fehler** (neu: 8 × `drink_*` – Standard 60 Min, Tippen = getrunken, nie im Schlaf und weckt nicht, Doppeltipp ist kein „getrunken“, verpasst, wartet auf die Augen, aus, Abstand gespeichert und nach Neustart gelesen) |
| C++ rendering | **13 Tests, 0 Fehler** (neu: `visual_drink_reminder`, Referenzbild `drink_glass.png`; `device.png` mit dem Knopf „Trinken: 60 Min“ nach Sichtprüfung erneuert) |
| C++ regression (30 min Soak) | **0 Fehler**, 81 793 Frames, 0 Heap-Allokationen in der Schleife |
| Web-App `npx vitest run` | **57 Tests, 0 Fehler** (12 Interop-Tests gegen den C++-Roboter) |
| PlatformIO, alle 6 Umgebungen | **SUCCESS**; `robot_eyes_185c` RAM 48 396 B (14,8 %), Flash 1 032 170 B (15,7 %); `robot_eyes_185` 1 032 182 B; `_open` 1 030 482 / 1 030 494 B; `hwtest_*` unverändert 457 639 / 457 695 B |
| Warnungen | nur `-Wstringop-overflow` aus der Espressif-BLE-Bibliothek (`BLERemoteGatt.nimble.cpp`), nicht aus Projektcode |

Images mit Version 0.5.1 und „Trinkpause“ liegen in `flash/` (neue `SHA256SUMS.txt`).

## Firmware 0.5.0 / Web-App 0.4.0 (Schlaf nur per Doppeltipp, einmal koppeln, Albumcover, neue Animationen)

Stand: 2026-12-15 · gleiche Werkzeuge wie unten · **nicht geflasht** (auf dem Board läuft 0.4.0), **kein iPhone-Test**.

### C++ (`build\release\robot_eyes_tests.exe <gruppe>`)

| Gruppe | Ergebnis | neu in 0.5.0 |
|---|---|---|
| unit | **88 Tests, 0 Fehler** | Advertising (UUID-Byte-Reihenfolge, AMS-Solicitation passt in 31 Byte, altes Layout), Verbindungszustände (sechs Zustände, Zeiten, bekanntes Telefon nach Neustart, doppelte Ereignisse), Cover-Schlüssel (gleiche Werte wie die Web-App), Cover-Speicher lehnt jede fehlerhafte Nachricht ab, Cache-Verdrängung, alle Idle-Animationen per Name im sicheren Blickbereich, Konsole `anim` / `ble forget` |
| integration | **61 Tests, 0 Fehler** | Schlafmodus (10 Tests, [SLEEP_MODE.md](SLEEP_MODE.md)); Verbindungsverlust, Neustart, Rückkehr in Reichweite; Cover: ganzer Weg + Cache, Titelwechsel während der Übertragung, Abbruch + Wiederaufnahme nach Reconnect, defekter Frame wird wiederholt, „nicht gefunden“ und alte App ohne Cover, Cover-Übertragung ist keine To-do-Synchronisation |
| rendering | **12 Tests, 0 Fehler** | neue Referenzbilder: Musik pausiert / lange Namen / nicht verfügbar (ohne Zurück-Pill und Punkte, größere Knöpfe), Offline-Liste zeigt „Verbindung verloren“; neuer Test: Musik ohne Pill, Wischen führt zurück |
| regression | **1 Test, 0 Fehler** | 30 simulierte Minuten: 81 793 Frames, 657 Aktionen, 10× Schlafen/Aufwachen per Doppeltipp, **0 Heap-Allokationen**; Frame-Kosten 126/182 µs (parallel liefen sechs Firmware-Builds) |

### Web-App (`npm test`, `npx tsc --noEmit`, `npm run build` in `webapp/`)

- **57 Tests in 8 Dateien bestanden, 0 Fehler.** Neu:
  - `connection.test.ts` (4): sechs Zustände, Backoff-Abstände, keine Doppelverbindung, kein Reconnect nach bewusstem Trennen.
  - `artwork.test.ts` (9): Schlüssel wie am Roboter, RART-Format, RGB565, Zuschnitt, Katalogsuche nur für den richtigen Interpreten, Opt-in, Cache, Titelwechsel, offline.
  - Interop: Cover Ende-zu-Ende gegen den C++-Roboter.
- `tsc` fehlerfrei. Build: JS 294,4 KB (92,4 KB gzip).
- Sichtprüfung im Browser gegen den Emulator: Die Karte „Musik“ zeigt den simulierten Titel mit Testbild und „SIMULATION“, der Schalter „Albumcover laden“ ist aus. Der Emulator zeigt dasselbe Testbild auf dem Musikbildschirm. Es wurde über die echte Web-App und das echte Protokoll übertragen.

### ESP32-Firmware 0.5.0 (alle Umgebungen, nur Kompilierung)

`pio run -e <umgebung>` (PlatformIO 6.2.0, Arduino-Core 4.0.0), alle **erfolgreich** (Exit-Code 0):

| Umgebung | statischer RAM | Flash |
|---|---|---|
| `robot_eyes_185c` | 48 300 B (14,7 %) | 1 023 614 B (15,6 %) |
| `robot_eyes_185` | 48 300 B (14,7 %) | 1 023 626 B (15,6 %) |
| `robot_eyes_185c_open` | 48 300 B (14,7 %) | 1 021 870 B (15,6 %) |
| `robot_eyes_185_open` | 48 300 B (14,7 %) | 1 021 882 B (15,6 %) |
| `hwtest_185c` | 26 860 B (8,2 %) | 457 639 B (7,0 %) |
| `hwtest_185` | 26 860 B (8,2 %) | 457 695 B (7,0 %) |

Danach ein inkrementeller Lauf der vier Roboter-Umgebungen: nichts mehr zu kompilieren. Die Images enthalten Version 0.5.0, `ble forget` und die neuen Animationen. Sie liegen als komplette Images (Adresse 0x0) in `flash/` (nicht im Git), mit neuen Prüfsummen. `robot_eyes_185c` ist am 2026-12-15 auf das Board geflasht (siehe unten).

## Firmware 0.4.0 (Dashboard, Musik, Persönlichkeit, Leistung, Deutsch)

Stand: 2026-12-14 · Windows 11, MSVC 2022, Node 24.24.0, PlatformIO 6.2.0 (Arduino-Core 4.0.0) · Board: Waveshare 1.85C an COM3

Alle Ergebnisse stammen aus tatsächlich ausgeführten Befehlen. Was auf dem Board lief, ist ausdrücklich so markiert. **Mit einem iPhone wurde in dieser Runde nichts getestet.**

### C++ (`build\release\robot_eyes_tests.exe <gruppe>`)

| Gruppe | Ergebnis | neu in 0.4.0 |
|---|---|---|
| unit | **80 Tests, 0 Fehler** | AMS-Parser (6), Idle-Vielfalt und Abklingzeiten, unterbrechbare Animationen |
| integration | **44 Tests, 0 Fehler** | Dashboard-Navigation (links/rechts, Kacheln, Zurück-Pill, Rückkehr nach Leerlauf), Musik-Knöpfe senden Befehle, asynchrones Speichern (`sync_async_save_acks_only_after_write`: ACK erst nach dem Schreiben, alte Liste bleibt sichtbar, Fehler → kein ACK, Wiederholung) |
| rendering | **12 Tests, 0 Fehler** | Referenzbilder Übersicht, Bluetooth, Gerät, Musik (pausiert, lange Namen, nicht verfügbar); Augen-Referenzbilder unverändert |
| regression | **1 Test, 0 Fehler** | 30 simulierte Minuten: 97 477 Frames, 512 Aktionen (157 Wischgesten inkl. Dashboard-Rundgang), 8× Schlaf/Wach, **0 Heap-Allokationen** in der Hauptschleife, Frame-Kosten erstes/letztes Zehntel 110,8/90,6 µs (parallel liefen Firmware-Builds) |

### Auf dem Board: Firmware 0.5.0 (1.85C, COM3, 2026-12-15)

Geflasht mit `pio run -e robot_eyes_185c -t upload --upload-port COM3` (1 043 280 Bytes, Hash geprüft). Danach über die serielle Konsole getestet:

| Prüfung | Ergebnis |
|---|---|
| iPhone nach dem Neustart | **von selbst wieder verbunden**: `phone: connected ("Verbunden") | paired phone known: yes | connects 1 losses 0`, ATT MTU 247 |
| Aufgaben nach dem Flashen | 2 Aufgaben, Revision 9 – Speicher überlebt das Flashen |
| AMS (Musik) | `source=ready`, Player „Musik“; es lief nichts, daher kein Titel und kein Cover |
| FPS Augen | 59,0–59,6; Frame 16,9 ms, Rendern 12,1 ms, Übertragung 4,1 ms |
| Menüs (Übersicht, Musik, Aufgaben, Bluetooth, Gerät) | 58,7–60 FPS; nur bei Änderung neu gezeichnet; Bildschirmwechsel einmal bis 38,8 ms |
| `anim wiggle/eyeroll/daydream/shy` | alle `OK` |
| `sleep` | Zustand SLEEPING, 15 FPS, Hintergrundlicht bleibt 85 %, BLE bleibt verbunden; `anim` wird im Schlaf abgelehnt |
| `wake` | zurück zu AWAKE, Übergang läuft, wieder ~59 FPS |
| 4 min ohne Berührung | **kein Schlaf** (IDLE/AWAKE), Heap konstant 131 216 Bytes, PSRAM konstant 7 895 212 Bytes frei, FPS-Schnitt 57,7, BLE ohne Abbruch |

Nicht am Board geprüft: Doppeltipp und Wischen mit dem Finger (braucht einen Menschen am Display), Albumcover mit echter Musik und Bluefy, Erst-Kopplung eines neuen iPhones, Langzeitlauf über Stunden.

### Web-App (`npm test`, `npm run build` in `webapp/`)

- **43 Tests bestanden, 0 Fehler.** Darin: alle UI-Tests auf deutsche Texte umgestellt, neuer Test für deutsche Datumsformate (TT.MM.JJJJ, „Heute“, „Überfällig · …“, „Hoch“, „3 offen · 0 erledigt“) und 11 Interop-Tests gegen den C++-Roboter.
- Build: `tsc` fehlerfrei; JS 284,0 KB (88,7 KB gzip), CSS 13,2 KB, `sw.js` 1,6 KB.
- Sichtprüfung im Browser bei 375×812: Liste, Editor und Roboter-Tab auf Deutsch.

### Auf dem Board (1.85C, Testversionen über COM3)

| Messung | Ergebnis |
|---|---|
| FPS Augen | 19–23 (0.3.1) → **58–60**; `status`: 59,1 (Schnitt 59,2) |
| Vollbild je Bildschirm | Übersicht 112 → 21,5 ms; Musik 47,6 → 20,5 ms; Aufgaben 57 → 14,4 ms (Tabelle in PERFORMANCE_REPORT.md) |
| Menüs im Ruhezustand | 60 FPS, Übertragung 0 ms (nur bei Änderung neu gezeichnet) |
| Speicher-Schreiben 22 KB (LittleFS) | 371–386 ms → läuft jetzt im Hintergrund-Task |
| Heap / PSRAM nach Start | 132 KB / 7,97 MB frei |
| Start-Log | Touch `0xB5`, LittleFS OK, `advertising as "Robot Eyes"`, AMS-Client ohne Fehler gestartet |
| Absturz gefunden und behoben | `bench` überlief den 8-KB-Loop-Stack (Stack-Canary); Objekte jetzt statisch |

Nicht geprüft am Board: Sync mit iPhone, AMS mit iPhone, Langzeitlauf über Stunden, Sichtprüfung der neuen Bildschirme durch einen Menschen.

### End-to-End-Durchlauf im Emulator (2026-12-14)

Emulator sichtbar gestartet (`--fresh --no-phone --command-file …`), Web-App aus `vite preview` bei 375×812 als iPhone-Ersatz, verbunden über die virtuelle BLE-Brücke. Es lief echter Protokoll- und Sync-Code. Musik war **Simulation** und ist auf dem Roboter so gekennzeichnet.

| Schritt | Ergebnis |
|---|---|
| Augen, Leerlauf ~20 s | `idle:center`, `idle:curious` (überrascht), mehrstufige `idle:anim` |
| Wischen links → Übersicht → Musik | Kacheln richtig; „SIMULATION“-Marke; ⏯ startet, ⏭ wechselt zu langem Titel (gekürzt mit „…“), ⏮ zurück |
| Web-App: „Test the robot“, Hoch | erstellt; „Mit Simulation verbinden“ → „Robot Eyes ist aktuell · SIMULATION“ |
| Roboter → Aufgaben | `tasks: 1 … Test the robot (!)` |
| zweite Aufgabe „Pflanzen gießen“ (Morgen), erste umbenannt in „Den Roboter testen“ | Roboter: Revision 3, beide Aufgaben, Umlaute richtig |
| `fault cut 1`, dann „Pflanzen gießen“ abgehakt | Brücke trennt mitten in der Übertragung; die App verbindet sich selbst neu und überträgt erneut; Roboter danach Revision 4, eine erledigte Aufgabe, nichts verloren oder doppelt |
| Bluetooth, Gerät, Übersicht, „Augen“ | alle Bildschirme deutsch; Augen danach 60,0 FPS (Schnitt 59,4), Leerlauf-Animationen laufen weiter |

Dabei gefunden und behoben:
- Web-App: doppelter Punkt in „…wiederherzustellen.. Deine Aufgaben…“.
- Der Hinweis nannte für die Simulation den falschen Knopf.
- Roboter: Kachel-Texte wurden abgeschnitten („Nicht verb…“, „Alles erled…“). Jetzt kurz: Getrennt, Keine, „0 offen“, Gestoppt, Kein iPhone, Kein Dienst.
- „Gerät“: Die letzte Zeile war vom runden Rand eingerückt; alle Zeilen nutzen jetzt eine gemeinsame Spalte. Referenzbilder neu gesetzt.
- Emulator: neue Skriptbefehle `fault cut N` / `fault disconnect`, damit der Abbruch reproduzierbar ist.

### ESP32-Firmware 0.4.0 (alle Umgebungen)

`pio run -e robot_eyes_185 -e robot_eyes_185c -e robot_eyes_185_open -e robot_eyes_185c_open -e hwtest_185 -e hwtest_185c` – **alle 6 SUCCESS**:

| Umgebung | statischer RAM | Flash |
|---|---|---|
| robot_eyes_185 | 48 300 B (14,7 %) | 1 012 106 B (15,4 %) |
| robot_eyes_185c | 48 300 B (14,7 %) | 1 012 094 B (15,4 %) |
| robot_eyes_185_open | 48 268 B (14,7 %) | 1 006 306 B (15,4 %) |
| robot_eyes_185c_open | 48 268 B (14,7 %) | 1 006 294 B (15,4 %) |
| hwtest_185 | 26 860 B (8,2 %) | 457 695 B (7,0 %) |
| hwtest_185c | 26 860 B (8,2 %) | 457 639 B (7,0 %) |

Die finale 0.4.0 ist **nicht** geflasht. Auf dem Board läuft eine Testversion desselben Codes vor den letzten Text- und Layout-Korrekturen.

---

## Stand vor 0.4.0 (Web-App und Sync, vor dem ersten Board)

Stand: 2026-12-14 · Windows 11, MSVC 2022, Node 24.24.0, PlatformIO 6.2.0 (Arduino-Core 4.0.0)

Alle Ergebnisse stammen aus tatsächlich ausgeführten Befehlen dieses Stands. **Nichts davon lief auf dem echten ESP32 oder einem iPhone.**

## 1. C++ (Roboter-Code, Emulator)

```powershell
.\build.ps1
```

| Gruppe | Befehl (in `build\release`) | Ergebnis |
|---|---|---|
| unit | `.\robot_eyes_tests.exe unit` | **72 Tests, 0 Fehler** |
| integration | `.\robot_eyes_tests.exe integration` | **40 Tests, 0 Fehler** |
| rendering | `.\robot_eyes_tests.exe rendering` | **10 Tests, 0 Fehler** |
| regression | `.\robot_eyes_tests.exe regression` | **1 Test, 0 Fehler** |
| alle | `ctest --output-on-failure` | **4/4 Gruppen bestanden** (22,8 s) |

Inhalt (Auswahl):

- **unit:** Framing, CRC32, JSON-Parser, Robot-Sync (Snapshot, Delta, Tombstones, Konflikte, Warteschlange), `DualSlotStore` (Abbruch an **jeder** Byte-Position eines Schreibvorgangs → alter Stand bleibt lesbar; beschädigter Slot → Rückfall; 100 Aufgaben mit Umlauten und Emoji), Schriften, dazu alle bisherigen Augen-Tests.
- **integration:** Wischen rechts öffnet / links schließt die Liste, Wischen links auf den Augen bleibt eine Blickreaktion, Wischen im Schlaf weckt zuerst, Tippen hakt ab und erreicht das Test-iPhone, Ziehen scrollt ohne abzuhaken, Rückkehr zu den Augen nach Leerlauf, Liste übersteht Verbindungsabbruch und Roboter-Neustart, Konsolenbefehle, dazu alle bisherigen Abläufe der Augen.
- **rendering:** 7 Referenzbilder der Liste (visuell geprüft) plus die bisherigen 18 der Augen, unverändert.
- **regression:** 30 simulierte Minuten Zufallsbedienung: 101 725 Frames, 325 Aktionen (davon 70 Wischgesten mit Listen-Rundgang), 12× Schlaf/Wach, 0 Verletzungen, **0 Heap-Allokationen in der Hauptschleife**, Frame-Kosten erstes/letztes Zehntel 175/180 µs.

## 2. Emulator in Echtzeit

```powershell
.\build\release\RobotEyesEmulator.exe --soak 180 --hidden --fresh --seed 777 --data "$env:TEMP\robot-soak-data"
```

| Wert | Ergebnis |
|---|---|
| Dauer / Frames | 180 s / 10 435 |
| Aktionen | 31 (7 Wischgesten, 5 Drags, 5 Doppeltaps, …), 1× Schlaf, 1× Wach |
| To-do-Liste geöffnet | 3× |
| FPS | Schnitt 58,0 (inkl. Schlaf mit gewollten 15 FPS); schlechtestes **wache** 1-s-Fenster 59,9 |
| Render-Zeit | Schnitt 0,18 ms, max. 5,97 ms |
| Speicher (Private Bytes) | 3 228 KB → 3 236 KB → 3 140 KB (stabil) |
| Sync (eingebautes Test-iPhone) | „synced“ |
| Verletzungen | **0 → PASS** |

Der Schlaf mit 15 FPS wird bewusst nicht als Einbruch gewertet; bewertet werden nur Wachphasen. Das SDL2-Fenster nutzt weiter Direct3D 11 (D3D9 ließ den Speicher wachsen; frühere Messung: ~0,2 MB/min Restwachstum im Treiber, App-Code alloziert nichts).

## 3. Web-App

```powershell
$env:Path = "$env:USERPROFILE\.node;$env:Path"; cd webapp; npm test
```

| Datei | Tests | Inhalt |
|---|---|---|
| `frames.test.ts` | 8 | CRC (0xCBF43926), Round-Trip bei Frame-Größen 20…244 und allen Längen-Grenzen bis 32 KB, Header-Layout, Duplikat, Lücke, Bitfehler, falsche/zu große Länge, Neustart, Fortsetzen, Timeout |
| `model.test.ts` | 9 | Validierung, Reparatur ungültiger/alter Datensätze, Suche mit Umlauten/Akzenten, Filter, Sortierung, UTF-8-Kürzung (ä, €, 😀, 👩‍💻), Fälligkeit inkl. Zeitumstellungstag |
| `repository.test.ts` | 7 | IndexedDB: CRUD mit Revisionen, ungültige Eingaben ohne Schreiben, Persistenz nach Neustart, Migration 1→2, Konfliktregel, Tombstone-Aufräumen, Benachrichtigungen |
| `app.test.tsx` | 5 | echte Oberfläche: Leerzustand, Anlegen mit Priorität, Erledigen/Wiederöffnen/Bearbeiten/Löschen mit Bestätigung und Rückgängig, Suche und Filter, Neustart, Hinweis ohne Bluetooth |
| `protocol.test.ts` | 2 | generierte Konstanten aktuell, UUIDs in TS/C++/Doku gleich |
| `interop.test.ts` | 11 | Sync-Engine (TS) gegen den echten C++-Roboter (siehe 4.) |
| **gesamt** | **42 bestanden, 0 Fehler** | ca. 15 s |

```powershell
npm run build
```

Ergebnis: Protokoll-Prüfung „up to date“, `tsc` ohne Fehler, Vite-Build: `index.html` 1,17 KB, JS 281,8 KB (87,8 KB gzip), CSS 13,2 KB (3,8 KB gzip), `sw.js` 1,6 KB.

## 4. BLE-Protokoll (Interop gegen den C++-Roboter)

Jeder Test startet den echten Emulator unsichtbar mit eigenem Speicherordner und Port; die Web-App-Engine verbindet sich über den virtuellen BLE-Roboter. Geprüft wird jeweils der Zustand **auf dem Roboter**.

| Test | Ergebnis |
|---|---|
| Erste Synchronisation: Identitätsprüfung, Snapshot, „synced“ erst nach Ack | ✅ |
| Deltas: anlegen, bearbeiten, erledigen, wiederöffnen, löschen | ✅ |
| Tippen am Roboter kommt am iPhone an (`changesAvailable` → `getChanges` → `changesAck`) | ✅ |
| Konflikt: iPhone-Bearbeitung gewinnt gegen ältere Roboter-Änderung, mit Hinweis | ✅ |
| Abbruch mitten in der Übertragung: Roboter behält den letzten gültigen Stand, nächste Verbindung vervollständigt | ✅ |
| beschädigter, fehlender, doppelter Frame, 3 fehlende Frames (MTU 23) | ✅ jeweils erholt |
| Roboter antwortet nicht: Retries, Fehlermeldung, lokale Daten unangetastet, Selbstheilung | ✅ |
| 130 Aufgaben mit langen, Umlaut- und Emoji-Titeln bei MTU 23 und 247: 100 übertragen (offene zuerst), Titel ≤ 120 Byte, gültiges UTF-8 | ✅ |
| Stromausfall am Roboter (Prozess hart beendet): Liste aus dem Speicher, gleiche Revision | ✅ |
| App-Neustart (gleiche DB) und Neuinstallation (neue DB → Snapshot) | ✅ |
| leere Liste, Müll-Frames, ungültiges JSON, unbekannter Typ, ungültige Aufgabe | ✅ Roboter unbeeindruckt |

## 5. End-to-End-Demo (manuell geführt, 23 Schritte)

SDL2-Emulator (`--fresh --no-phone`) und die gebaute Web-App (`vite preview`) im Browser-Fenster in Handygröße. Bedienung der Web-App über die Oberfläche, Wischen am Roboter über `--command-file` (läuft durch die echte Gestenerkennung). Bilder: `screenshots/e2e/` (Übersicht `e2e_contact_sheet.png`).

| Schritt | Beobachtung |
|---|---|
| Augen → Wischen rechts | Liste „No tasks yet“, „Not connected“ |
| „Test the robot“ (High) anlegen, mit Simulator verbinden | App: „Robot Eyes is up to date · SIMULATOR“; Roboter: 1 Aufgabe mit Prioritätsmarke, „Synced“ |
| zweite Aufgabe | erscheint ohne Knopfdruck, langer Titel gekürzt |
| Abbruch nach 2 von 9 Frames | App „disconnected“; Roboter (direkt abgefragt): Revision 7, 7 Aufgaben – unverändert; Anzeige „Offline“ |
| neu verbinden | 13 Aufgaben, „Synced“ |
| „Test the robot“ in der App erledigt | Roboter: „12 tasks left“, Aufgabe durchgestrichen unter „Completed“ |
| Wischen links | Augen; Blick und Emotion reagieren, 59,6 FPS |

Beobachtung am Rande: Mit automatischem Wiederverbinden (Standard) holte die App den abgebrochenen Stand nach etwa 1 s selbst nach; für den Nachweis des Zwischenzustands wurde es für diesen Schritt abgeschaltet.

## 6. ESP32-Firmware (nur Kompilierung)

```powershell
& "$env:USERPROFILE\.pio-venv\Scripts\pio.exe" run -e robot_eyes_185 -e robot_eyes_185c -e robot_eyes_185_open -e robot_eyes_185c_open -e hwtest_185 -e hwtest_185c
```

| Umgebung | Ergebnis | Flash | statischer RAM |
|---|---|---|---|
| `robot_eyes_185` | **SUCCESS** | 931 258 B (14,2 %) | 33 244 B (10,1 %) |
| `robot_eyes_185c` | **SUCCESS** | 931 246 B (14,2 %) | 33 244 B (10,1 %) |
| `robot_eyes_185_open` | **SUCCESS** | 926 062 B (14,1 %) | 33 228 B (10,1 %) |
| `robot_eyes_185c_open` | **SUCCESS** | 926 050 B (14,1 %) | 33 228 B (10,1 %) |
| `hwtest_185` | **SUCCESS** | 417 179 B (6,4 %) | 25 340 B (7,7 %) |
| `hwtest_185c` | **SUCCESS** | 417 135 B (6,4 %) | 25 340 B (7,7 %) |

Keine Fehler, keine Compiler-Warnungen in der Ausgabe. Flash-Anteil bezogen auf die App-Partition (6,25 MB). Framebuffer (259 200 B) und Sync-Puffer liegen zur Laufzeit im PSRAM und sind im statischen RAM nicht enthalten; ob PSRAM-Zuteilung und Heap auf dem Board reichen, zeigt erst der Start (`[mem]`-Zeilen im Monitor).

## 7. Bekannte Grenzen

- Kein Test auf echter Hardware: Display, Touch, PSRAM, BLE-Funk, Kopplung, Flash-Verhalten bei Stromausfall, ESP32-Bildrate.
- Kein Test mit Bluefy/iPhone; Bluefys Unterstützung der genutzten Web-Bluetooth-Methoden ist nicht dokumentiert (`IPHONE_SETUP.md`).
- Web-App-UI-Tests laufen in jsdom, nicht in Safari/Bluefy. Die Darstellung wurde im Chromium-Browserfenster in Handygröße geprüft.
- Die Interop-Tests ersetzen die Funkstrecke durch den WebSocket-Simulator; Paketverlust auf Funk-Ebene wird durch die Fehlerinjektion nachgebildet, nicht gemessen.

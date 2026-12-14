# TEST_REPORT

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

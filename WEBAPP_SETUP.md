# WEBAPP_SETUP – Robot Tasks (Web-App)

Die To-do-App fürs iPhone ist eine statische Web-App (React 19 + TypeScript + Vite) in `webapp/`. Sie speichert alles lokal in IndexedDB, funktioniert nach dem ersten Laden offline (Service Worker) und spricht den Roboter über Web Bluetooth an. Es gibt keinen Server, kein Konto und keine Analyse; Aufgaben verlassen das Gerät nur über Bluetooth zum eigenen Roboter.

## Voraussetzungen

- Node.js 24 (hier portabel in `C:\Users\karim\.node`, nicht im PATH). In jeder PowerShell zuerst:

```powershell
$env:Path = "$env:USERPROFILE\.node;$env:Path"
```

- Einmalig die Pakete installieren:

```powershell
cd webapp; npm ci
```

## Befehle (im Ordner `webapp`)

| Befehl | Wirkung |
|---|---|
| `npm run dev` | Entwicklungsserver auf http://localhost:5173 (ohne Service Worker) |
| `npm run build` | prüft die Protokoll-Konstanten, prüft die Typen, baut nach `webapp/dist/` |
| `npm run preview` | liefert den fertigen Build auf http://localhost:4173 aus (mit Service Worker) |
| `npm test` | alle Tests (Vitest) |
| `npm run typecheck` | nur TypeScript-Prüfung |
| `npm run gen:protocol` | erzeugt die Protokoll-Konstanten neu aus `protocol/protocol.json` |

## Mit dem virtuellen Roboter testen (ohne Hardware)

1. Emulator starten (siehe `WINDOWS_BUILD.md`). Er öffnet den virtuellen BLE-Roboter auf `ws://127.0.0.1:8765`.
2. `npm run dev` und http://localhost:5173 öffnen.
3. Tab **Robot** → Abschnitt **Simulator** → **Connect to simulator**. Die App zeigt überall „Simulator“, damit das nie mit einer echten Bluetooth-Verbindung verwechselt wird.
4. Aufgaben anlegen; der Emulator zeigt sie nach Wischen nach rechts (oder Taste `T`).

Die Simulator-Verbindung funktioniert nur, wenn App und Emulator auf demselben PC laufen (Loopback). Von der gehosteten HTTPS-Seite aus blockieren Browser meist `ws://`-Verbindungen; dafür ist sie auch nicht gedacht.

## Tests

`npm test` führt 42 Tests in 6 Dateien aus (Ergebnisse in `TEST_REPORT.md`):

- `frames.test.ts`: CRC32 (Prüfwert 0xCBF43926), Framing bei allen Frame-Größen 20…244, Lücken, Duplikate, beschädigte Frames, falsche Längen, Timeout, Fortsetzen.
- `model.test.ts`: Validierung, Reparatur alter/ungültiger Daten, Suche (umlaut- und akzentunabhängig), Filter, Sortierung, UTF-8-Kürzung mit Umlauten und Emoji, Fälligkeiten.
- `repository.test.ts`: IndexedDB (fake-indexeddb): Anlegen, Bearbeiten, Erledigen, Wiederöffnen, Löschen als Tombstone, Wiederherstellen, Persistenz nach Neustart, Migration Schema 1 → 2, Konfliktregel, Tombstone-Aufräumen.
- `app.test.tsx`: die echte Oberfläche: leere Liste, Anlegen mit Priorität, Erledigen/Wiederöffnen, Bearbeiten, Löschen mit Bestätigung und Rückgängig, Suche und Filter, Neustart, Hinweis bei fehlendem Bluetooth.
- `protocol.test.ts`: generierte Konstanten aktuell; UUIDs in TS, C++ und `BLE_PROTOCOL.md` gleich.
- `interop.test.ts`: die Sync-Engine der Web-App gegen den echten C++-Roboter (Emulator, unsichtbar gestartet): erste Synchronisation, Deltas, Tippen am Roboter, Konflikt, Abbruch mitten in der Übertragung, beschädigte/fehlende/doppelte Frames, Timeout mit Selbstheilung, 130 Aufgaben mit Unicode bei MTU 23 und 247, Stromausfall am Roboter, App-Neustart und Neuinstallation, ungültige Daten. Ohne gebauten Emulator werden diese Tests übersprungen (z. B. auf GitHub).

## Veröffentlichen (kostenlos, HTTPS)

### GitHub Pages (empfohlen)

Der Workflow `.github/workflows/deploy-webapp.yml` baut und testet die App bei jedem Push auf `main` und veröffentlicht `webapp/dist`.

1. Repository auf GitHub anlegen (darf privat sein, sofern dein GitHub-Plan Pages für private Repos erlaubt; sonst öffentlich – die Seite enthält keine Aufgaben, die liegen nur auf dem iPhone).
2. Settings → Pages → Source: **GitHub Actions**.
3. Pushen. Die Adresse lautet `https://<benutzer>.github.io/<repo>/`; für dieses Projekt: https://karimtv15.github.io/robot-eyes/

Vite baut mit `base: './'` (relative Pfade); die App läuft deshalb unter jedem Unterpfad ohne Anpassung.

### Cloudflare Pages (Alternative)

Neues Pages-Projekt aus dem Repository: Root directory `webapp`, Build command `npm ci && npm run build`, Output directory `dist`, Umgebungsvariable `NODE_VERSION=24`.

### Prüfen nach dem Veröffentlichen

Seite einmal laden, dann Flugmodus an und neu laden: Die App muss weiter starten (Service Worker). Neue Versionen lädt der Service Worker beim nächsten Öffnen mit Netz (Navigation: zuerst Netz mit 3 s Zeitlimit, sonst Cache).

## Datenmodell

Version 2 (IndexedDB `robot-tasks`):

| Feld | Bedeutung |
|---|---|
| `id` | UUID, stabil |
| `title`, `description` | Titel (max. 200 Zeichen), Notizen (bleiben auf dem iPhone) |
| `completed`, `completedAt` | Status |
| `priority` | `low` / `normal` / `high` |
| `dueDate` | Kalendertag `YYYY-MM-DD` oder `null` (Erweiterung: ein Tag statt Zeitstempel, damit Zeitzonen ihn nicht verschieben) |
| `createdAt`, `updatedAt` | Zeitstempel (ms) |
| `editedAt` | letzte Bearbeitung am iPhone (Erweiterung: Grundlage der Konfliktregel; Tippen am Roboter ändert ihn nicht) |
| `deletedAt` | Tombstone; wird erst entfernt, wenn alle Roboter die Löschung bestätigt haben und sie 30 Tage alt ist |
| `revision` | steigt bei jeder Änderung; Grundlage der Deltas |

Ältere Datensätze (Schema 1) werden beim Öffnen automatisch migriert; unlesbare Einträge werden verworfen, statt die App zu blockieren.

# BLE_PROTOCOL — Robot To-Do Sync, Protokollversion 1

Verbindliche Spezifikation für die Synchronisation zwischen der iPhone-Web-App „Robot Tasks“ (BLE Central / GATT Client, Web Bluetooth in Bluefy) und dem Roboter (ESP32-S3, BLE Peripheral / GATT Server).

Implementierungen:
- Roboter: `src/protocol/`, `src/sync/` (C++). Dieselbe Implementierung läuft im Emulator und in den Tests.
- Web-App: `webapp/src/protocol/` (Framing, CRC), `webapp/src/sync/engine.ts` (Ablauf), Transporte in `webapp/src/ble/` (`webBluetooth.ts` für echtes BLE, `simulator.ts` für den virtuellen Roboter im Emulator).
- Virtueller Roboter: `src/hardware/desktop/WsBridge.cpp` (Abschnitt 11). Echter Roboter: `src/hardware/esp32/Esp32BleTransport.cpp`.

**Eine einzige Quelle für alle Konstanten:** `protocol/protocol.json` (UUIDs, Framing, Grenzen, Timeouts, NACK-Codes). `node tools/gen_protocol.mjs` erzeugt daraus `include/protocol_generated.h` (C++) und `webapp/src/protocol/generated.ts` (TS); `--check` schlägt fehl, wenn eine Datei veraltet ist (läuft in `npm run build` und im Test `webapp/test/protocol.test.ts`, der auch die UUIDs in diesem Dokument prüft). Die Interop-Tests (`webapp/test/interop.test.ts`) lassen den TypeScript-Code gegen den echten C++-Roboter laufen.

---

## 1. GATT-Service

| Element | UUID | Eigenschaften | Sicherheit |
|---|---|---|---|
| **Service** „Robot To-Do“ | `3edaad80-ace2-497b-ab8b-9959133dda93` | in der Scan-Response gelistet (ab 0.5.0, Abschnitt 15) | — |
| `INFO` | `3188717f-9b60-47fc-aeea-55e3a8ad9ee1` | Read | offen (Identitätsprüfung vor dem Pairing) |
| `COMMAND` | `ad110415-eefe-47f6-a7ea-f9c7aaf20107` | Write (with response) | verschlüsselt + authentifiziert¹ |
| `DATA` | `109d3399-df3a-4cf9-90ae-fd64fe4c5a39` | Write (with response) | verschlüsselt + authentifiziert¹ |
| `ACK` | `d4485a7a-95ad-4e1e-abeb-0104a36f9269` | Notify | verschlüsselt + authentifiziert¹ |
| `STATUS` | `62174baa-e4fb-44d0-be1d-a4e574bfe5a5` | Read, Notify | verschlüsselt + authentifiziert¹ |

¹ Gilt bei `kBleRequireSecurity = true` (Standard). Der Zugriff löst auf dem iPhone das systemeigene Pairing aus. Der Roboter zeigt dabei einen 6-stelligen Passkey auf dem Display (IO-Capability *DisplayOnly*, LE Secure Connections, MITM-Schutz, Bonding), der auf dem iPhone eingegeben wird. Bei `false` sind alle Characteristics offen (nur für Entwicklung).

Advertising: siehe Abschnitt 15. Die App zeigt in der Geräteauswahl nur Geräte mit dieser Service-UUID oder dem Namen „Robot Eyes“; vor jeder Synchronisation prüft sie `INFO` (Abschnitt 13).

## 2. Characteristic `INFO` (unframed, Read)

Kompaktes UTF-8-JSON (≤ 200 Byte). iOS liest längere Werte automatisch per Read-Blob.

```json
{"p":"robot-todo","v":1,"fw":"0.2.0","storeId":"9f2c4e01a7b3d5e6","name":"Robot Eyes","maxTasks":100,"maxTitle":120}
```

Die App prüft `p == "robot-todo"` und `v == 1` (sonst: inkompatibel, keine Synchronisation). `storeId` ist eine beim ersten Start des Roboters zufällig erzeugte, dauerhaft gespeicherte ID (16 Hex-Zeichen). Ein gelöschter Flash ergibt eine neue `storeId`, und die App erkennt den Roboter dann als „neu“.

## 3. Characteristic `STATUS` (unframed, 8 Byte binär, Read + Notify)

Passt in die minimale Notification-Größe (20 Byte bei ATT-MTU 23).

| Byte | Inhalt |
|---|---|
| 0 | Status-Formatversion (`1`) |
| 1 | Link-Zustand: `0` idle, `1` verbunden, `2` bereit (abonniert), `3` empfängt, `4` speichert |
| 2 | Flags: Bit0 Snapshot vorhanden, Bit1 Speicherfehler, Bit2 Pairing aktiv |
| 3 | Anzahl ausstehender Roboter-Änderungen (0–255) |
| 4–7 | aktuelle Revision (uint32, little endian) |

## 4. Framing (COMMAND, DATA, ACK)

Jede Nachricht ist ein UTF-8-JSON-Dokument, das in **Frames** zerlegt wird. Ein Frame passt in eine einzelne ATT-Operation (Write bzw. Notification).

### 4.1 Frame-Format (little endian)

```
Byte 0      Magic/Version       0xB1
Byte 1      txId                Transaktions-ID (1..255, rollierend, 0 ist ungültig)
Byte 2..3   seq                 Frame-Nummer innerhalb der Nachricht (0, 1, 2, ...)
-- nur im Frame seq == 0 --------------------------------------------
Byte 4..7   totalLength         Länge der gesamten Nachricht in Byte (1..32768)
Byte 8..11  crc32               CRC-32 (IEEE 802.3, Polynom 0xEDB88320, Init 0xFFFFFFFF,
                                Final-XOR 0xFFFFFFFF) über die gesamte Nachricht
---------------------------------------------------------------------
Rest        Nutzdaten           Teilstück der Nachricht
```

- Header: 12 Byte im ersten Frame, 4 Byte in allen weiteren.
- **Frame-Größe** = `min(ATT_MTU − 3, kMaxFrameSize)`, mindestens 20. Bei der Standard-MTU 23 trägt der erste Frame 8 und jeder weitere 16 Nutzbyte. Das Protokoll setzt **keine** bestimmte MTU voraus.
  - Die App ermittelt die Größe über `maximumWriteValueLength(for: .withResponse)`.
  - Der Roboter nutzt die verhandelte MTU der Verbindung.
  - `kMaxFrameSize = 244` ist konfigurierbar.
- Die Nachricht ist vollständig, sobald `totalLength` Byte empfangen wurden. Danach wird die CRC geprüft.

### 4.2 Empfangsregeln (Reassembly)

| Ereignis | Verhalten |
|---|---|
| `seq == 0` | Startet eine neue Nachricht mit dieser `txId`. Eine unvollständige ältere Nachricht wird verworfen. |
| `seq == erwartet` | Daten anhängen |
| `seq < erwartet` (gleiche `txId`) | Duplikat → ignorieren |
| `seq > erwartet` | Lücke → `nack` mit `code: "SEQ"` und `resume: <erwartete seq>`. Der Sender setzt ab dieser Stelle fort. |
| Fortsetzung ohne Start / fremde `txId` | ignorieren |
| `totalLength` > 32768 oder 0 | `nack` `TOO_LARGE` bzw. `LENGTH` |
| mehr Daten als `totalLength` | `nack` `LENGTH`, Nachricht verwerfen |
| CRC falsch | `nack` `CRC`, Nachricht verwerfen |
| > 4000 ms kein Frame bei unvollständiger Nachricht | Nachricht verwerfen, `nack` `TIMEOUT` |
| vollständige Nachricht mit **gleicher txId und CRC** wie die zuletzt verarbeitete | **Duplikat** → die gespeicherte Antwort erneut senden, *nicht* erneut anwenden |

### 4.3 Senderegeln (App)

- Frames werden nacheinander mit *Write with response* gesendet. Damit hat jeder Frame eine Link-Layer-Bestätigung, und die Reihenfolge bleibt erhalten.
- Nach dem letzten Frame wartet die App bis zu **5000 ms** auf die Antwort (`ack`/`nack`/Antwortnachricht) mit passender `tx`.
- `nack SEQ` → ab `resume` erneut senden. `nack TIMEOUT`/`CRC`/`LENGTH` → ganze Nachricht erneut senden, mit derselben `txId`.
- Timeout → bis zu 3 Versuche insgesamt. Danach gilt die Synchronisation als fehlgeschlagen; die Daten bleiben lokal erhalten.
- Die Verbindung bricht ab → beim nächsten Verbinden startet die Synchronisation neu, ab Schritt 1 in §6.

## 5. Nachrichten

Alle Zeitstempel sind **Unix-Millisekunden** (ganzzahlig). Abweichend vom Beispiel in der Aufgabenstellung (Sekunden) sind es Millisekunden, damit zwei Änderungen innerhalb derselben Sekunde unterscheidbar bleiben. `null` steht für „nicht gesetzt“.

### 5.1 Task-Objekt (Projektion für den Roboter)

```json
{"id":"0b6f3c1e-5d2a-4e8f-9c1b-2a3d4e5f6a7b","title":"Buy groceries","completed":false,
 "priority":"high","dueDate":null,"updatedAt":1797240000000,"editedAt":1797240000000,"deletedAt":null}
```

| Feld | Typ | Hinweis |
|---|---|---|
| `id` | UUID-String (36 Zeichen) | Pflicht |
| `title` | String | Pflicht, ≤ 120 Byte UTF-8 (die App kürzt) |
| `completed` | bool | Pflicht |
| `priority` | `"low"`, `"normal"`, `"high"` | Pflicht |
| `dueDate` | ms oder `null` | optional |
| `updatedAt` | ms | Pflicht, letzte Änderung überhaupt |
| `editedAt` | ms | letzte Bearbeitung **am iPhone**; übernommene Roboter-Änderungen lassen es unverändert. Basis der Konfliktprüfung. Fehlt es, gilt `updatedAt`. |
| `deletedAt` | ms oder `null` | nur in `delta.upserts`; gesetzt bedeutet Tombstone |

`description` und `createdAt` bleiben in der App und werden **nicht** übertragen (Datensparsamkeit; der Roboter zeigt sie nicht an). Unbekannte Felder werden ignoriert. Das erlaubt Erweiterungen in Version 1.

### 5.2 App → Roboter über `COMMAND`

| Nachricht | Antwort (über `ACK`) |
|---|---|
| `{"type":"hello","v":1,"time":<ms>,"tzOffsetMin":<min>,"clientId":"<uuid>"}` | `{"type":"hello","tx":n,"v":1,"storeId":"…","syncId":"…","revision":R,"pending":k,"taskCount":c,"frame":F}` |
| `{"type":"getChanges"}` | `{"type":"changes","tx":n,"changes":[{"seq":s,"id":"…","completed":true,"changedAt":<ms>,"baseEditedAt":<ms>}]}` |
| `{"type":"changesAck","upTo":s,"results":[{"seq":s,"applied":true}]}` | `{"type":"ack","tx":n,"ok":true}` |

- `hello.frame` (ab Firmware 0.3.0, optional) ist die größte Frame-Größe, die der Roboter auf dieser Verbindung annimmt (ATT-MTU − 3, begrenzt auf 20…244). Web Bluetooth kennt die MTU nicht; die Web-App sendet `hello` daher mit 20-Byte-Frames und nutzt danach `frame`. Fehlt das Feld, bleibt sie bei 20 Byte.
- `hello.time` stellt die Uhr des Roboters (für „heute fällig“ und `changedAt`). `tzOffsetMin` ist der Offset der lokalen Zeitzone in Minuten östlich von UTC (z. B. 60 für MEZ), optional.
- `syncId` ist `""` und `revision` 0, solange der Roboter noch keinen Snapshot hat.
- `hello.caps` (ab Web-App 0.4.0, optional): Liste von Fähigkeiten der App. `["artwork"]` heißt: Die App kann Albumcover liefern (Abschnitt 14). Die Antwort enthält dann `artSize` (Kantenlänge in Pixeln, 96; 0 = Roboter ohne Cover-Unterstützung).

### 5.3 App → Roboter über `DATA`

**Vollständiger Snapshot** (ersetzt die Liste des Roboters vollständig):
```json
{"type":"snapshot","syncId":"<uuid>","revision":42,"tasks":[ … ]}
```
**Delta** (nur Änderungen seit `baseRevision`):
```json
{"type":"delta","syncId":"<uuid>","baseRevision":40,"revision":42,"upserts":[ … ],"deletes":["<id>", …]}
```
Antwort: `{"type":"ack","tx":n,"ok":true,"revision":42}` oder `nack`.

### 5.4 Roboter → App über `ACK`

| Nachricht | Bedeutung |
|---|---|
| `{"type":"ack","tx":n,"ok":true[, "revision":R]}` | Nachricht `n` vollständig empfangen, geprüft, angewendet **und dauerhaft gespeichert** |
| `{"type":"nack","tx":n,"code":"…"[, "resume":k]}` | abgelehnt, siehe Fehlercodes |
| `{"type":"changesAvailable","pending":k}` | unaufgefordert: Am Roboter wurden Aufgaben abgehakt oder wieder geöffnet |
| `{"type":"nowPlaying","key":"…","title":"…","artist":"…","album":"…","simulated":false,"needArt":true,"artSize":96}` | unaufgefordert, nur an Apps mit `caps:["artwork"]`: Was gerade auf dem iPhone läuft (Abschnitt 14). `key:""` = nichts. |

Fehlercodes: `SEQ`, `CRC`, `LENGTH`, `TOO_LARGE`, `TIMEOUT`, `PARSE` (kein gültiges JSON / Pflichtfeld fehlt), `VERSION`, `UNKNOWN_TYPE`, `BASE_MISMATCH` (Delta passt nicht zum Stand des Roboters), `TOO_MANY_TASKS` (> 100), `STORAGE` (Speichern fehlgeschlagen; alter Stand bleibt), `BUSY`.

## 6. Synchronisationsablauf

```
App                                         Roboter
 |-- connect, discover, read INFO --------->|   Identität prüfen (p, v, storeId)
 |-- subscribe ACK + STATUS --------------->|   (löst ggf. Pairing mit Passkey aus)
 |-- COMMAND hello(time) ------------------>|
 |<------------------- hello(storeId, syncId, revision, pending)
 |   [pending > 0]                          |
 |-- COMMAND getChanges ------------------->|
 |<---------------------------- changes[…]  |
 |   in SQLite anwenden (Transaktion)       |
 |-- COMMAND changesAck(upTo, results) ---->|   ausstehende Änderungen ≤ upTo löschen
 |<-------------------------------- ack     |
 |   Delta möglich?                         |
 |-- DATA delta | snapshot ---------------->|   prüfen → anwenden → atomar speichern
 |<---------------------- ack(revision)     |
 |   ackedRevision[storeId] = revision      |   „Synchronisiert“ erst JETZT anzeigen
```

**Bestätigung ohne Änderungen:** Ist der Roboter bereits aktuell, sendet die App ein leeres Delta (`baseRevision == revision ==` aktueller Stand, keine Upserts und Deletes). Der Roboter beantwortet es mit `ack`. Damit zeigen beide Seiten „Synchronisiert“ erst nach einer echten Bestätigung.

**Delta oder Snapshot?** Die App sendet ein Delta, wenn `hello.syncId == lokale syncId` **und** `hello.revision == ackedRevision[storeId]` gilt. In jedem anderen Fall sendet sie einen Snapshot: neuer Roboter, gelöschter Roboter-Speicher, neu installierte App, Abbruch vor dem Ack. Antwortet der Roboter auf ein Delta mit `BASE_MISMATCH`, folgt sofort ein Snapshot.

**Auslöser in der App:** Verbindungsaufbau, Rückkehr in den Vordergrund, jede lokale Änderung (Anlegen, Bearbeiten, Abhaken, Wieder-Öffnen, Löschen; entprellt 400 ms), `changesAvailable` vom Roboter, Fortsetzen nach Abbruch. Es gibt kein Polling.

## 7. Revisionen, Tombstones, Idempotenz

- Die App führt einen monotonen Zähler `revision` (SQLite-Tabelle `meta`). Jede Änderung erhöht ihn und schreibt ihn in `tasks.rev`. Ein Delta enthält alle Tasks mit `rev > baseRevision`.
- **Löschen** setzt `deletedAt` (Tombstone), die Zeile bleibt. Tombstones werden erst entfernt, wenn alle bekannten Roboter eine Revision ≥ Tombstone-Revision bestätigt haben **und** sie älter als 30 Tage sind.
- `syncId` ist eine zufällige ID der App-Datenbank. Eine Neuinstallation erzeugt eine neue `syncId` und damit einen Snapshot.
- **Idempotenz am Roboter:**
  - Ein Snapshot ersetzt immer vollständig.
  - Ein Delta mit `syncId`/`revision` gleich dem aktuellen Stand gilt als bereits angewendet und wird mit `ack` beantwortet. Das deckt den Fall „Ack ging verloren“ ab.
  - Ein `changesAck` mit bereits bestätigter Sequenz wird ebenfalls mit `ack` beantwortet.
- **Atomarität am Roboter:** Eingehende Daten werden in eine Arbeitskopie angewendet, geprüft und in eine temporäre Datei geschrieben. Erst danach wird die Datei atomar umbenannt, und die Arbeitskopie wird zum aktuellen Stand. Schlägt ein Schritt fehl, bleibt der letzte gültige Snapshot unverändert (`nack STORAGE`/`PARSE`). Das `ack` wird erst nach erfolgreichem Speichern gesendet.

## 8. Änderungen am Roboter und Konfliktauflösung

Der Roboter darf nur `completed` umschalten (Tippen auf eine Aufgabe).

1. Der Roboter wendet die Änderung sofort lokal an (optimistische Anzeige) und hängt sie mit fortlaufender `seq` an die Warteschlange `pending`. Diese Warteschlange wird dauerhaft gespeichert. Die Änderung enthält `baseEditedAt`, also den `editedAt`-Wert der Task, den der Roboter zu diesem Zeitpunkt kannte.
   - Pro Task gibt es höchstens einen Eintrag. Wird dieselbe Task erneut umgeschaltet, bekommt der Eintrag den neuen Wert, das aktuelle `baseEditedAt` und eine **neue** `seq`.
   - Ein Eintrag wird nie lokal verworfen, auch wenn die Task wieder ihren alten Wert hat: Der alte Wert könnte schon unterwegs zur App sein. Die neue `seq` sorgt dafür, dass der Endwert hinterherkommt.
2. Ist die App verbunden, sendet der Roboter `changesAvailable`. Die App holt die Änderungen mit `getChanges`.
3. **Deterministische Regel in der App** (das iPhone ist führend):
   - Task existiert, ist nicht gelöscht und `task.editedAt == baseEditedAt` (am iPhone seitdem nicht bearbeitet) → **übernehmen**: `completed` setzen, `updatedAt = max(jetzt, changedAt, updatedAt + 1)`, `rev` erhöhen. `editedAt` bleibt unverändert.
   - Weil Roboter-Änderungen `editedAt` nicht verändern, funktioniert das auch bei mehrfachem Umschalten am Roboter, während eine Synchronisation läuft. Eine Prüfung über `updatedAt` würde dort die zweite Änderung fälschlich verwerfen.
   - Sonst (am iPhone inzwischen bearbeitet oder gelöscht) → **verwerfen**. Die neuere iPhone-Version gewinnt. Die App erhöht trotzdem `rev` der Task, damit das nächste Delta den maßgeblichen Stand auf den Roboter bringt. Sie zeigt einen dezenten Hinweis an; nichts wird stillschweigend überschrieben.
4. `changesAck` meldet pro `seq` `applied: true/false`. Der Roboter löscht die bestätigten Einträge. Das folgende Delta bringt den maßgeblichen Stand auf den Roboter.
5. Treffen neue Daten ein, während noch Roboter-Änderungen ausstehen, wendet der Roboter zuerst die Daten an. Danach legt er die ausstehenden Änderungen erneut darüber, sofern `editedAt` der Task noch `baseEditedAt` entspricht. So zeigt der Roboter nach dem Delta dieselbe Entscheidung, die die App treffen wird.

## 9. Grenzen und Timeouts

| Konstante | Wert |
|---|---|
| max. Nachrichtengröße | 32768 Byte |
| max. Tasks am Roboter | 100 (aktive zuerst; die App sendet höchstens 100, Rest mit Hinweis) |
| max. Titellänge | 120 Byte UTF-8 |
| max. Frame-Größe | 244 Byte (konfigurierbar), min. 20 |
| Reassembly-Timeout (Roboter) | 4000 ms |
| Antwort-Timeout (App) | 5000 ms, 3 Versuche |
| max. ausstehende Roboter-Änderungen | 64 (eine pro Task; bei voller Warteschlange fällt die älteste weg) |

## 10. Versionierung

- `v` in `INFO` und `hello` ist die Protokoll-Hauptversion. Bei abweichender Hauptversion synchronisiert die App nicht und zeigt „Roboter-Firmware aktualisieren“ bzw. „App aktualisieren“ an.
- Neue optionale Felder sind innerhalb von Version 1 erlaubt; Empfänger ignorieren unbekannte Felder.
- Das Frame-Magic `0xB1` kodiert die Framing-Version 1.

## 11. Virtueller Roboter (Entwicklung ohne Hardware)

Ein Browser kann kein simuliertes BLE-Gerät ansprechen. Deshalb bietet der Desktop-Emulator eine **klar getrennte Entwicklungs-Verbindung**: einen WebSocket-Server nur auf `ws://127.0.0.1:8765` (Loopback, aus dem Netz nicht erreichbar; `--ws-port N`, `--no-bridge`). Er bildet die GATT-Operationen 1:1 ab; dahinter läuft **derselbe** `RobotLink`-Code wie auf dem ESP32. Frames, CRC, Acks, Retries und Speicherung sind also echt – nur die Funkstrecke ist ersetzt. Die App kennzeichnet diese Verbindung überall als „Simulator“.

Binäre Nachrichten (1 Byte Opcode, Characteristic-IDs: INFO 0, STATUS 1, COMMAND 2, DATA 3, ACK 4):

| Richtung | Opcode | Inhalt |
|---|---|---|
| App → Emulator | `0x01` connect | u16 ATT-MTU |
| | `0x02` disconnect | — |
| | `0x03` read | chr |
| | `0x04` write | chr, u16 reqId, Frame |
| | `0x05` subscribe | chr, on |
| | `0x06` fault | JSON (siehe unten) |
| Emulator → App | `0x80` device | JSON (Name, Simulator-Kennung) |
| | `0x81` connected | u16 ATT-MTU |
| | `0x82` notify / `0x83` value | chr, Wert |
| | `0x84` writeResult | u16 reqId, ok |
| | `0x85` subscribed | chr, on |
| | `0x86` disconnected | — |
| | `0x87` faultResult | JSON: Zustand des Roboters (Aufgabenliste, Revision, syncId, ausstehende Änderungen, Anzeige) |

Fehlerinjektion (`fault`, nur für Tests und die Demo): `{"drop":n}` verwirft die nächsten n Frames, `{"corrupt":true}` kippt ein Bit, `{"duplicate":true}` liefert einen Frame doppelt, `{"cutAfter":n}` trennt nach n Frames, `{"disconnect":true}` trennt sofort, `{"restart":true}` startet den Roboter neu und lädt die Liste aus dem Speicher, `{"toggle":"<id>"}` simuliert ein Tippen auf eine Aufgabe am Roboter. Eine Verbindung zur Zeit, wie beim echten Roboter.

## 12. Speicherung am Roboter

- ESP32: LittleFS auf der Partition `spiffs` der Standard-Partitionstabelle, Verzeichnis `/todo`. Emulator: Ordner `robot_data/` (bzw. `--data DIR`).
- `DualSlotStore` schreibt jede Datei abwechselnd in zwei Slots (`name.a`/`name.b`) mit Kopf `RSL1 | Generation | Länge | CRC32`. Geschrieben wird immer der ältere Slot; danach wird er zurückgelesen und geprüft. Beim Laden gewinnt der gültige Slot mit der höchsten Generation. Ein abgebrochener Schreibvorgang (Stromausfall) zerstört also höchstens die neue Kopie, nie den letzten gültigen Stand. Getestet mit einem Abbruch an jeder Byte-Position (`test_dual_slot_store.cpp`).
- **Ab Firmware 0.4.0** schreibt der ESP32 asynchron (Task `todo-save`, `AsyncFileStore`), weil ein voller Schreibvorgang auf LittleFS rund 0,4 s dauert. Am Protokoll ändert das nichts: Der Roboter sendet `ack` bzw. `nack STORAGE` erst, **nachdem** das Schreiben abgeschlossen ist. Bis dahin bleibt die alte Liste sichtbar, und weitere BLE-Ereignisse warten (in Reihenfolge) in der Queue. Ein Antippen am Roboter während dieses Fensters wird abgelehnt statt später verloren. Test: `sync_async_save_acks_only_after_write`.
- Gespeichert werden der zuletzt **vollständig bestätigte** Snapshot (höchstens 100 Aufgaben, Titel ≤ 120 Byte) und die Warteschlange der Roboter-Änderungen. Ein Snapshot oder Delta wird erst übernommen, nachdem alle Frames angekommen sind, Länge und CRC stimmen und das JSON vollständig gültig ist.

## 13. Sicherheit

- Musik (ab 0.4.0) ist **nicht** Teil dieses Protokolls. Der Roboter liest sie als GATT-Client über Apples *Apple Media Service* auf derselben verschlüsselten Verbindung ([MEDIA_INTEGRATION.md](MEDIA_INTEGRATION.md)).

- Ohne Kopplung sind nur `INFO` (zur Identitätsprüfung) lesbar. Die App prüft vor jeder Synchronisation `p == "robot-todo"`, die Hauptversion und das Format der `storeId`; andere Geräte bekommen keine Aufgabendaten.
- Die Firmware-Umgebungen `robot_eyes_185` / `robot_eyes_185c` verlangen Kopplung mit Passkey (Abschnitt 1). `robot_eyes_185_open` / `robot_eyes_185c_open` lassen sie für die Fehlersuche weg.
- **Nicht verifiziert:** ob Bluefy den iOS-Kopplungsdialog beim Zugriff auf verschlüsselte Characteristics zuverlässig auslöst. Bluefys Dokumentation sagt dazu nichts. Erst der Test mit dem echten Board und iPhone zeigt das; als Ausweichweg gibt es die `_open`-Umgebungen.

## 14. Albumcover (ab Firmware 0.5.0, Web-App 0.4.0)

Der Roboter kennt über AMS Titel, Interpret und Album, aber kein Cover ([MEDIA_INTEGRATION.md](MEDIA_INTEGRATION.md)). Das Cover liefert die Web-App über diesen Service:

1. Die App meldet sich mit `hello.caps:["artwork"]` an.
2. Der Roboter sendet `nowPlaying` (über `ACK`) nach dem Hello und bei jedem Titelwechsel. Ein Event, das noch nicht gesendet ist, wird durch das neuere ersetzt.
3. Ist `needArt` gesetzt, antwortet die App mit **einer** Binärnachricht über `DATA`. Sie läuft durch dasselbe Framing wie JSON (Frames, CRC, `ack`/`nack`, Wiederholung, `resume`).

**Nachricht `RART`** (alle Zahlen Bytes; Pixel little-endian):

| Offset | Länge | Inhalt |
|---|---|---|
| 0 | 4 | `RART` (ASCII) |
| 4 | 1 | Version, 1 |
| 5 | 1 | Format: 0 = kein Cover, 1 = RGB565 |
| 6 | 1 | Breite (96), bei Format 0 der Grund: 1 = abgeschaltet, 2 = nicht gefunden, 3 = Fehler |
| 7 | 1 | Höhe (96), bei Format 0: 0 |
| 8 | 8 | Cover-Schlüssel, 8 Zeichen Hex klein (wie im `nowPlaying`) |
| 16 | 96·96·2 = 18 432 | nur bei Format 1: Pixel zeilenweise, RGB565 |

Gesamtgröße 16 bzw. 18 448 Byte. Der Roboter prüft Magic, Version, Format, Größe, Schlüssel und exakte Länge; alles andere wird mit `nack PARSE` abgelehnt, ohne den Cache zu ändern.

Antwort: `{"type":"ack","tx":n,"ok":true,"art":"stored"|"stale"|"none"}`. `stale` heißt: Der Titel hat inzwischen gewechselt, das Cover liegt im Cache (für später), angezeigt wird es nicht.

**Schlüssel:** FNV-1a 32 Bit über UTF-8 `Interpret` + `\n` + (`Album`, oder `Titel`, wenn kein Album), dabei nur A–Z zu Kleinbuchstaben; 0 wird zu 1. Ein Album ergibt also einen Schlüssel für alle Titel. Referenzwerte (in beiden Testsuiten): `("The Beatles","Abbey Road")` → `b59610f7`, `("Sängerin Ä","","Lied Ö")` → `8cbed1cc`.

Regeln:
- Ein Cover-Transfer ist **keine** To-do-Synchronisation: Er ändert weder Revision noch Anzeige-Status und läuft in der App nur zwischen zwei Synchronisationen.
- Der Roboter behält die letzten 4 Cover (PSRAM). `needArt` ist `false`, wenn er das Cover (oder ein „kein Cover“) für den Schlüssel schon hat.
- Ohne Antwort zeigt der Roboter nach 20 s „Kein Cover verfügbar“.
- Simulierte Titel (`simulated:true`, Emulator) werden nie nachgeschlagen; die App sendet ein erzeugtes Testbild.

## 15. Advertising (ab Firmware 0.5.0)

| Paket | Inhalt |
|---|---|
| Advertising (≤ 31 Byte) | Flags `0x06` · Service Solicitation 128 Bit (AD-Typ `0x15`) für Apples AMS `89D3502B-0F36-433A-8EF4-C502AD55F8DC` · Kurzname `Robot` |
| Scan-Response | 128-Bit-Service-UUID dieses Protokolls (AD-Typ `0x07`) · vollständiger Name `Robot Eyes` |

Die Solicitation ist Apples Weg für AMS-/ANCS-Zubehör; damit soll iOS den Roboter unter Einstellungen → Bluetooth anbieten ([PAIRING.md](PAIRING.md), dort auch, was noch unbestätigt ist). Intervall: 30 ms für 30 s nach dem Start oder einem Verbindungsverlust, danach 211,25 ms. Ab 0.6.0 auch während einer Verbindung (211,25 ms), damit Bluefy den schon per Einstellungen verbundenen Roboter findet. Mit `kBleSolicitAms = false` gilt das alte Layout (UUID und Name im Advertising-Paket). Aufbau und Größe sind in `test/unit/test_connection.cpp` getestet.

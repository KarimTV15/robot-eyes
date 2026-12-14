# IPHONE_SETUP – Robot Tasks auf dem iPhone

Kein App Store, kein Apple-Developer-Konto, keine IPA: Die App ist eine Webseite. Für Bluetooth braucht das iPhone einen Browser mit Web Bluetooth.

## Wichtig: Safari kann kein Bluetooth

Safari auf iOS unterstützt Web Bluetooth nicht (auch nicht als installierte Web-App vom Home-Bildschirm). Die App funktioniert in Safari als reine To-do-Liste und erklärt dann, wie man den Roboter verbindet. Für die Verbindung zum Roboter wird **Bluefy** verwendet.

## Was über Bluefy belegt ist und was nicht

Belegt (App-Store-Seite und bluefy.app, Stand der Recherche Dezember 2026):

- Kostenlos, Hersteller PNN Soft, benötigt iOS 12 oder neuer, letzte gesehene Version 3.9.3.
- Browser für Bluetooth-LE-Geräte über die Web-Bluetooth-API; die Seite muss über **HTTPS** geladen werden.
- Geräteauswahl über eine Liste in Bluefy; `getDevices()` gibt es seit Version 3.2.0.

Nicht dokumentiert, also **erst mit dem echten Board zu prüfen**:

- welche Methoden genau unterstützt werden (die App nutzt `requestDevice` mit Service-Filter, `readValue`, `writeValueWithResponse` mit Rückfall auf `writeValue`, `startNotifications`, `gattserverdisconnected`, `getDevices`, `getAvailability`; jede Funktion ist abgesichert, damit ein Fehlen nicht zum Absturz führt),
- ob der iOS-Kopplungsdialog mit Passkey beim Zugriff auf geschützte Characteristics erscheint,
- wie lange eine Verbindung im Hintergrund oder bei gesperrtem Bildschirm hält,
- ob „Zum Home-Bildschirm“ und Service Worker in Bluefy funktionieren.

## Einrichtung

1. **Bluefy – Web BLE Browser** aus dem App Store installieren.
2. In Bluefy die veröffentlichte Adresse öffnen, z. B. `https://<benutzer>.github.io/<repo>/` (siehe `WEBAPP_SETUP.md`).
3. Bluetooth-Zugriff für Bluefy erlauben, wenn iOS fragt (Einstellungen → Datenschutz → Bluetooth → Bluefy).
4. Tab **Robot** → **Connect robot**. Bluefy zeigt eine Liste; nur Geräte mit dem Robot-To-Do-Dienst erscheinen. „Robot Eyes“ wählen.
5. Kopplung: Der Roboter zeigt einen **6-stelligen Code** auf dem Display. iOS fragt nach diesem Code → eingeben. Das passiert nur beim ersten Mal (der Roboter merkt sich das iPhone).
6. Die App prüft zuerst, ob das Gerät wirklich ein Robot-Eyes-Roboter ist, und synchronisiert dann. „Synced“ erscheint erst, wenn der Roboter den Empfang bestätigt hat.

Danach synchronisiert die App automatisch:

- sofort nach jeder Änderung (kurz gebündelt),
- wenn die App wieder in den Vordergrund kommt,
- nach einem Wiederverbinden (der Roboter wird beim nächsten Öffnen automatisch gesucht; verlangt der Browser dafür eine Berührung, zeigt die App „Reconnect robot“).

## Grenzen von iOS (ehrlich)

- Ist Bluefy im Hintergrund oder das iPhone gesperrt, kann iOS die Seite anhalten. Dann gibt es keine Synchronisation, bis die App wieder offen ist. Es wird **keine** dauerhafte Hintergrund-Synchronisation versprochen.
- Dabei geht nichts verloren: Änderungen liegen in IndexedDB auf dem iPhone, der Roboter zeigt weiter seine zuletzt bestätigte Liste, und beim nächsten Öffnen wird nachsynchronisiert.
- Installieren der Seite („Zum Home-Bildschirm“) und Bluetooth sind zwei verschiedene Dinge: Eine aus Safari installierte Web-App hat kein Bluetooth.

## Fehlersuche

| Problem | Lösung |
|---|---|
| „Bluetooth is not available in Safari“ | Seite in Bluefy öffnen. |
| „Bluetooth needs a secure (https://) page“ | Die gehostete `https://`-Adresse verwenden, nicht `http://`. |
| Roboter erscheint nicht in der Liste | Roboter eingeschaltet? Nur ein Handy gleichzeitig: anderes Gerät trennen. Bluetooth am iPhone an? |
| Kopplung schlägt fehl / Code falsch | In iOS Einstellungen → Bluetooth → „Robot Eyes“ → „Dieses Gerät ignorieren“, dann neu verbinden. Firmware mit `_open`-Umgebung zum Testen ohne Kopplung (siehe `HARDWARE_BRINGUP.md`). |
| „The robot firmware is too old“ bzw. „…newer protocol – update this app“ | Firmware und Web-App auf denselben Stand bringen (Protokollversion). |
| Hinweis „… kept this version“ | Eine Aufgabe wurde am Roboter abgehakt, aber am iPhone inzwischen bearbeitet. Die iPhone-Version gewinnt; nichts wurde stillschweigend überschrieben. |
| Mehr als 100 Aufgaben | Der Roboter zeigt die 100 wichtigsten (offene zuerst); die App weist darauf hin. |

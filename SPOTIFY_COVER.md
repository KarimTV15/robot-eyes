# Albumcover von Spotify über WLAN (Firmware 0.6.0)

Das iPhone schickt dem Roboter über Bluetooth Titel und Interpret (Apple Media Service, AMS). **Ein Cover schickt AMS nie**, dafür gibt es in Apples Schnittstelle kein Feld.

Ab 0.6.0 holt der Roboter das Cover deshalb selbst bei Spotify, wenn er Internet hat. Das geht über das WLAN zu Hause oder über den Hotspot des iPhones. Ohne Internet bleibt der bisherige Weg: Die Aufgaben-App in Bluefy schickt das Cover, solange sie offen ist.

## Einrichten (einmalig, am Laptop)

Die Seite **https://karimtv15.github.io/robot-eyes/setup/** in Chrome oder Edge öffnen und die vier Schritte darauf abarbeiten:

1. **Spotify-App anlegen** auf developer.spotify.com.
   - Dafür braucht es Spotify Premium. Das ist seit Februar 2026 Pflicht für eigene Apps im Personal- bzw. Development-Modus.
   - Als Redirect URI genau die Adresse eintragen, die die Seite anzeigt.
   - Die **Client ID** kopieren.
2. **Bei Spotify anmelden** (PKCE, ohne Client-Secret).
   - Angefragt werden nur `user-read-currently-playing` und `user-read-playback-state`. Der Roboter kann also nur lesen.
   - Die Seite zeigt danach zur Kontrolle an, was Spotify gerade spielt.
3. **WLAN-Netze** eintragen, bis zu 3: zum Beispiel WLAN zu Hause und iPhone-Hotspot.
   - Der Roboter kann nur 2,4 GHz. Am iPhone deshalb „Kompatibilität maximieren“ einschalten.
4. **Auf den Roboter übertragen**: Roboter per USB-C anstecken und „Auf Roboter speichern“ klicken.
   - Die Seite schickt die Werte über Web Serial an die Konsole des Roboters, mit den Befehlen `wifi addhex …` und `spotify set …`.

Statt über die Seite geht es auch über die serielle Konsole:

```
wifi add <Name> <Passwort>      (ohne Leerzeichen; sonst die Setup-Seite nehmen)
wifi                            Status
wifi clear                      alle Netze vergessen
spotify set <Client-ID> <Refresh-Token>
spotify                         Status, z. B. "spotify: ready | login stored | covers fetched 3, not found 1"
spotify off                     Anmeldung vergessen
```

## Ablauf auf dem Roboter

Die Logik steckt in [src/media/SpotifyCover.cpp](src/media/SpotifyCover.cpp) und ist auf dem Desktop getestet. Den ESP32-Teil führt [src/hardware/esp32/Esp32CoverService.cpp](src/hardware/esp32/Esp32CoverService.cpp) aus.

1. Der Musikbildschirm zeigt ein Lied, für das der Roboter noch kein Cover hat. Erst dann wird er aktiv; er fragt Spotify nicht dauernd ab.
2. **WLAN verbinden.** Der Roboter probiert die gespeicherten Netze der Reihe nach, das zuletzt erfolgreiche zuerst, je 12 s. Klappt keins, wartet er 10 s, 20 s, 40 s … bis höchstens 5 Minuten.
3. **Zugangsschlüssel holen** (Refresh-Token → Access-Token, gültig 1 h). Gibt Spotify einen neuen Refresh-Token aus, speichert die Hauptschleife ihn im NVS.
4. **`GET /v1/me/player/currently-playing` abfragen** und das Ergebnis mit dem Lied vom iPhone vergleichen.
   - Verglichen werden Titel und Interpret, ohne Groß-/Kleinschreibung und Satzzeichen. „Song – Remastered 2011“ passt zu „Song“.
   - Passt es nicht, fragt der Roboter noch 5-mal nach, nach 1,5 s, 2,5 s, 4 s, 7 s und 12 s. Spotify meldet einen Liedwechsel manchmal etwas später als das iPhone.
   - Danach gibt er für dieses Lied auf. Das ist der Normalfall, wenn Apple Music oder YouTube läuft.
   - **Es wird nie ein Cover eines anderen Liedes gezeigt.**
5. **Cover laden.** Der Roboter nimmt das 300-px-JPEG von `i.scdn.co`, entpackt es mit `esp_new_jpeg`, schneidet es mittig quadratisch zu, mittelt es auf 96×96 und wandelt es in RGB565 um.
6. Die Hauptschleife legt das Cover in den bestehenden Cover-Speicher (`ArtworkStore`). Der Musikbildschirm zeigt es sofort.
7. Nach 3 Minuten ohne Arbeit schaltet der Roboter das WLAN wieder ab.

Fehlerbehandlung:

| Fall | Verhalten |
|---|---|
| HTTP 401 | Ein neuer Schlüssel wird geholt. Kommt direkt danach wieder 401, wartet der Roboter mit Backoff, statt in einer Schleife zu fragen. |
| HTTP 429 | Der Roboter wartet so lange, wie `Retry-After` sagt, höchstens 1 h. |
| `invalid_grant` / `invalid_client` | Der Roboter hört ganz auf und meldet „login rejected“, bis die Setup-Seite erneut läuft. |
| Netz- oder Serverfehler | Backoff von 5 s bis 2 Minuten |

## Leistung, Speicher, Sicherheit

- **Der Netzwerk-Task blockiert die Augen nicht.**
  - Er läuft auf Kern 0 mit Priorität 1, also unter dem Render-Worker (Priorität 2).
  - Die Hauptschleife tauscht mit ihm nur kurze Daten unter einem Mutex aus.
- **Speicher:**
  - Der Task hat 12 KB Stack. Puffer im PSRAM: 64 KB für JSON, 512 KB für JPEG; dazu kommt beim Entpacken kurzzeitig der RGB888-Puffer (300×300×3 = 270 KB).
  - Statisches RAM wächst durch WLAN und TLS von 48 auf 73 KB, Flash von 1,0 auf 1,9 MB (von 6,4 MB).
  - **Am Board noch nicht gemessen:** freier Heap während einer HTTPS-Verbindung und die FPS bei aktivem WLAN.
- **HTTPS** prüft das Server-Zertifikat mit dem eingebauten Mozilla-CA-Bündel (`useBuiltinCACertBundle`).
- **Gespeichert im NVS** (Namespace „robot“):
  - WLAN-Namen und -Passwörter (`w0s` / `w0p` …)
  - Client ID (`spc`) und Refresh-Token (`spr`)
  - Alles liegt unverschlüsselt im Flash des Roboters, wie bei jedem WLAN-Gerät. Ins Repo und auf GitHub kommt nichts davon.
- **Die Setup-Seite** speichert nur die Client ID im Browser (localStorage).
  - Den Refresh-Token hält sie bis zur Übertragung in sessionStorage und löscht ihn danach.
  - Das WLAN-Passwort hält sie nur im Formular.
- **Absturzschutz:** War der letzte Neustart ein Absturz (Panic oder Watchdog), startet der Netzwerk-Task in diesem Lauf nicht. Ohne Einrichtung startet er nie.

## Bluefy-Fix (0.6.0)

**Ursache:** Ist das iPhone über *Einstellungen → Bluetooth* verbunden, hörte der Roboter auf, sich anzukündigen. Bluefy findet aber nur Geräte, die sich ankündigen, und meldete deshalb, dass es sich nicht verbinden kann.

**Fix:** Ab 0.6.0 kündigt sich der Roboter auch im verbundenen Zustand langsam weiter an (211 ms). iOS nutzt für Bluefy dieselbe Verbindung. Ein zweites Handy wird wie bisher abgewiesen.

**Noch mit dem echten iPhone zu prüfen.**

## Grenzen (ehrlich)

- Spotify-Cover gibt es **nur für Musik und Podcasts, die in Spotify laufen**. Für Apple Music, YouTube und andere kommt das Cover weiterhin nur über Bluefy.
- **iPhone-Hotspot:** iOS macht den Hotspot unsichtbar, wenn eine Weile niemand verbunden ist. Ob der Roboter sich dann trotzdem einwählt, ist **nicht getestet**. Eventuell muss am iPhone kurz die Hotspot-Seite offen sein.
- **Spotify-Regeln** (Stand Dezember 2026):
  - Eigene Apps brauchen Premium beim Besitzer und erlauben höchstens 5 Nutzer.
  - `currently-playing` gehört zu den weiter erlaubten Endpunkten. Spotify hat aber angekündigt, die Liste weiter einzuschränken; einen Termin dafür gibt es noch nicht.
  - Ab dem 7. Januar 2027 gelten neue Entwickler-Bedingungen.
- **Ungetestet am Gerät** (Stand dieser Version):
  - WLAN-Verbindung
  - Spotify-Abfrage
  - JPEG-Entpacken
  - Speicherverbrauch und FPS mit aktivem WLAN
  - Bluefy-Verbindung nach dem Fix

  Auf dem Desktop getestet sind die Logik, das Lesen der Spotify-Antworten, der Lied-Abgleich, das Verkleinern und die Befehle: 16 Unit-Tests in `test/unit/test_spotify_cover.cpp`.

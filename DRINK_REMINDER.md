# Trinkerinnerung („Trinkpause!“)

Stand: Firmware 0.5.1 · 2026-12-15

Der Roboter erinnert regelmäßig ans Wassertrinken: Unter den Augen erscheint ein Glas, Wasser tropft hinein, die Augen schauen fröhlich darauf, und oben steht **„Trinkpause!“**. Tippst du auf das Display, „trinkt“ der Roboter das Glas leer („Prost!“, ^^-Augen, kurz Herzaugen), dann verschwindet es.

## Bedienung

| Was | Wie |
|---|---|
| Abstand ändern | Übersicht → **Gerät** → Knopf **„Trinken: 60 Min“** antippen: 60 → 45 → aus → 60 |
| Bestätigen („getrunken“) | einmal auf das Display tippen, solange das Glas zu sehen ist |
| Nicht reagieren | nach 2 Minuten verschwindet das Glas von selbst (zählt als „verpasst“) |
| Standard | alle **60 Minuten** |

Der Abstand bleibt nach einem Neustart erhalten (ESP32: NVS, Schlüssel `drinkMin` im Namespace `robot`; Emulator: `robot_data/settings.txt`).

## Regeln

- Der Takt zählt ab dem Erscheinen des Glases: erscheint es um 10:00, kommt das nächste um 11:00 (bzw. 10:45).
- **Nie im Schlaf.** Die Erinnerung weckt den Roboter nicht und zeigt im Schlaf nichts (Schlaf ändert nur ein Doppeltipp, siehe [SLEEP_MODE.md](SLEEP_MODE.md)). Ist sie im Schlaf fällig geworden, kommt sie kurz nach dem Aufwachen.
- Ein Doppeltipp (Schlafen) bei sichtbarem Glas zählt **nicht** als getrunken; das Glas blendet aus.
- **Nur auf den Augen.** Ist die Übersicht oder ein Bereich offen, wartet die Erinnerung, bis die Augen wieder zu sehen sind (spätestens nach 60 s ohne Berührung kehren die Menüs von selbst zu den Augen zurück).
- Sie erscheint erst nach 1,5 s ohne Berührung, damit sie keine laufende Geste unterbricht.
- Die Uhrzeit wird nicht verwendet (das Board hat keine Echtzeituhr); gezählt wird ab dem Einschalten.

## Ablauf (Zeiten in `include/config.h`)

| Phase | Dauer | Augen |
|---|---|---|
| Glas erscheint | 0,7 s (`kDrinkAppearMs`) | kurz überrascht, Blick nach unten |
| Wasser läuft ein | 2,4 s (`kDrinkFillMs`) | leicht fröhlich, schauen ins Glas |
| Wartet auf Tippen | bis 120 s (`kDrinkHoldMs`) | normales Leerlaufverhalten |
| Trinken nach dem Tippen | 2,2 s (`kDrinkSipMs`) | ^^, dann 1,3 s Herzaugen |
| Glas verschwindet | 0,65 s (`kDrinkVanishMs`) | – |

## Konsole und Emulator

| Befehl | Wirkung |
|---|---|
| `drink` | Status: Abstand, Phase, Zeit bis zur nächsten, gezeigt/getrunken/verpasst |
| `drink now` | Erinnerung sofort zeigen (wechselt zu den Augen) |
| `drink 45`, `drink 60`, `drink <1..240>` | Abstand in Minuten (z. B. `drink 1` zum Testen) |
| `drink off` | ausschalten |
| Emulator-Taste **0** | wie `drink now`; ein Klick auf die Augen = trinken |

## Technik

- `src/behavior/DrinkReminder.*`: reine Zeitlogik (Phasen, Takt, Zähler), ohne Zeichnen und ohne Plattformcode.
- `EyesScreen`: startet die Szene, nimmt den bestätigenden Tipp an, zeichnet Glas, Wasserwelle, Tropfen, Bläschen und Text. Gezeichnet wird nur im Bereich des Glases (Dirty-Rect); der Text nur, wenn er sich ändert.
- `BehaviorController::drinkReminderStart/drinkCelebrate`: Gesichtsausdruck über den bestehenden Prioritäts-Arbiter (Reaktion bzw. Geste), daher jederzeit von Gesten und vom Schlaf überstimmbar.
- Gerät-Bildschirm: Knopf „Trinken: … Min“; die App speichert den Wert nur bei Änderung (ein NVS-Schreibvorgang).

## Tests

- Unit (`test/unit/test_drink.cpp`, 8 Tests): Fälligkeit, Phasen, Tippen, verpasst, leises Ausblenden, Umschalten 60/45/aus, `millis()`-Überlauf, verspäteter Aufruf.
- Integration (`test/integration/test_drink.cpp`, 8 Tests): Standard 60 Min, Erscheinen + Tippen + nächster Takt, nie im Schlaf und weckt nicht, Doppeltipp ist kein „getrunken“, verpasst, wartet auf die Augen, aus = nie, Abstand wird gespeichert und nach Neustart gelesen.
- Konsole (`console_parse_drink`) und Bild (`visual_drink_reminder`, Referenzbild `drink_glass.png`: alles blau, im Kreis, Glas überlappt die Augen nicht).

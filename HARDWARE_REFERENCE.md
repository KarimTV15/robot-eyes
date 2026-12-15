# HARDWARE_REFERENCE — Waveshare ESP32-S3-Touch-LCD-1.85 / 1.85C

> **Status:** Alle Werte stammen aus den offiziellen Waveshare-Quellen (Wiki + Demo-Code) und aus dem Quellcode von Arduino_GFX.
> **Nichts davon wurde bisher auf echter Hardware getestet.** Offene Punkte stehen unten unter „Unsicherheiten“.
> Die Pins sind in [`include/hardware_config.h`](include/hardware_config.h) hinterlegt.

## 1. Board-Identifikation

| | ESP32-S3-Touch-LCD-**1.85** | ESP32-S3-Touch-LCD-**1.85C** |
|---|---|---|
| SoC | ESP32-S3R8 (Dual-Core LX7, 240 MHz) | ESP32-S3R8 |
| PSRAM | 8 MB Octal-PSRAM | 8 MB Octal-PSRAM |
| Flash | 16 MB (QIO) | 16 MB (QIO) |
| Display | 1,85", 360×360, rund, **ST77916**, QSPI | gleich |
| Touch | **CST816**, I2C 0x15 | gleich |
| Touch-I2C | **eigener Bus: SDA GPIO1 / SCL GPIO3** | **gemeinsamer Bus: SDA GPIO11 / SCL GPIO10** |
| IO-Expander | TCA9554 @ 0x20 | TCA9554 @ 0x20 |
| Extras | QMI8658-IMU, PCF85063-RTC (INT GPIO9) | PCF85063-RTC (INT auf EXIO4), keine IMU |

Die beiden Revisionen unterscheiden sich bei den Touch-Pins. Die Revision wird per Build-Flag `ROBOT_EYES_BOARD_185` bzw. `ROBOT_EYES_BOARD_185C` gewählt, über die passenden Envs in `platformio.ini`. **Prüfe, welche Revision auf deinem Board steht** (Aufdruck oder Bestellung). Pins der beiden Revisionen nicht mischen.

## 2. Quellen

- Wiki 1.85: <https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85>
- Wiki 1.85C: <https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.85C>
- Demo-Code 1.85 (ESP-IDF): <https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.85>
- Demo-Code 1.85C (Arduino, `01_lvgl_example`): <https://github.com/waveshareteam/ESP32-S3-Touch-LCD-1.85C>
- Arduino_GFX (Treiber `Arduino_ST77916`, `Arduino_ESP32QSPI`): <https://github.com/moononournation/Arduino_GFX>.
  ST77916 ist seit v1.6.2 enthalten (laut Release Notes); v1.7.0 enthält einen ST77916-Init-Fix.

Relevante Demo-Dateien: LCD-Treiber (ST77916-Init-Tabelle `vendor_specific_init_new[]`), Touch-Treiber (CST816), TCA9554-Treiber, Backlight-Initialisierung (LEDC) und `sdkconfig` für PSRAM/Flash.

## 3. Display — ST77916 über QSPI

| Signal | GPIO |
|---|---|
| CS | 21 |
| SCK | 40 |
| D0 | 46 |
| D1 | 45 |
| D2 | 42 |
| D3 | 41 |
| TE (Tearing Effect) | 18 (derzeit nicht genutzt) |
| DC | — (QSPI, kein DC-Pin) |
| RST | **TCA9554 EXIO2** (`EXAMPLE_LCD_PIN_NUM_RST (-1) // EXIO2`) |

- SPI-Takt: in der Waveshare-Demo 80 MHz. Der Probe-Zugriff läuft mit 3 MHz (1.85) bzw. 5 MHz (1.85C). Die Firmware startet konservativ mit **40 MHz** (`hw::kLcdSpiHz`, Standardwert von Arduino_GFX).
- Init-Sequenz der Waveshare-Tabelle: beginnt mit `F0 28`, `F2 28`, `73 F0`, `7C D1` und endet mit `11` (Sleep Out, 120 ms) und `29` (Display On).
- Arduino_GFX bringt die Tabellen `st77916_150_init_operations`, `st77916_180_init_operations` (Standard) und `st77916_hd18004c18` mit. **Keine davon ist identisch mit der Waveshare-Tabelle.** Am nächsten kommt die 150er. Die Firmware nutzt diese standardmäßig; umschalten geht mit `-DROBOT_EYES_ST77916_INIT=180`.
- Reset-Ablauf in der Firmware (wie in der Demo): EXIO2 low → 10 ms → high → 50 ms.
- Rotation 0. Die Demo nutzt keine Spiegelung und keinen Achsentausch.

## 4. Touch — CST816

| Signal | 1.85 | 1.85C |
|---|---|---|
| SDA | GPIO1 | GPIO11 |
| SCL | GPIO3 | GPIO10 |
| INT | GPIO4 | GPIO4 |
| RST | TCA9554 EXIO1 | TCA9554 EXIO1 |
| Adresse | 0x15 | 0x15 |
| Takt | 400 kHz | 400 kHz |

- Daten: ab Register 0x01 lesen: Geste, Anzahl Finger (0x02), X high/low (0x03/0x04, untere 4 Bit high), Y high/low (0x05/0x06).
- Die Demo verwendet `swap_xy = 0`, `mirror_x = 0`, `mirror_y = 0`. Falls die Ausrichtung nicht stimmt: `cfg::kTouchRotation`, `kTouchMirrorX` und `kTouchMirrorY` in `config.h` anpassen. Den Treiber nicht ändern.
- Die Firmware fragt den Touch alle 8 ms ab (Polling); INT ist als Eingang konfiguriert, wird aber noch nicht ausgewertet.

## 5. IO-Expander TCA9554

- I2C 0x20 auf SDA GPIO11 / SCL GPIO10, 400 kHz.
- Register: 0x00 Input, 0x01 Output, 0x02 Polarity, 0x03 Config (1 = Eingang).
- Belegung: EXIO1 = Touch-Reset, EXIO2 = LCD-Reset (1.85C: EXIO4 = RTC-INT).
- Die Firmware schaltet nur EXIO1 und EXIO2 auf Ausgang; alle anderen Pins bleiben unverändert.

## 6. Backlight

- GPIO5, LEDC-PWM.
- ESP-IDF-Demo (1.85): 5 kHz, 13 Bit. Arduino-Demo (1.85C): `ledcAttach(5, 20000, 10)`, also 20 kHz, 10 Bit.
- Die Firmware nutzt 5 kHz / 13 Bit (`hw::kBacklightPwm*`). Sie unterstützt Arduino-Core 3.x (`ledcAttach`) und 2.x (`ledcSetup`).
- Die Demo verwendet Helligkeit 0–100 mit Standardwert 70 bzw. 50. Die App: 85 % wach, 8 % im Schlaf.

## 7. PSRAM / Flash / Toolchain

- `sdkconfig` der Demo: `CONFIG_SPIRAM_MODE_OCT=y`, `CONFIG_SPIRAM_SPEED_80M=y`, Flash QIO mit 16 MB, CPU 240 MHz.
- In PlatformIO: `board_build.arduino.memory_type = qio_opi`, `flash_size = 16MB`, `-DBOARD_HAS_PSRAM`.
- Waveshare empfiehlt Arduino-ESP32-Core ≥ 3.0.2 (ESP-IDF v5.3.x). Deshalb verwendet `platformio.ini` die Plattform **pioarduino** (Core 3.x).
- Framebuffer: 360×360×2 = **259 200 Byte**. Er liegt in PSRAM (`heap_caps_malloc(…, MALLOC_CAP_SPIRAM)`). Zum Panel gehen nur die Dirty-Rects, über einen 24-zeiligen DMA-Puffer im internen RAM (17 280 Byte). Ein zweiter Framebuffer ist nicht nötig.

## 8. Unsicherheiten (offen bis zum ersten Hardware-Test)

### Am echten Board gemessen (2026-12-14, serielle Ausgabe)

- **Board:** ESP32-S3 (QFN56) rev 0.2, 8 MB eingebettetes PSRAM (AP 3,3 V), 16 MB Quad-Flash, Quarz 40 MHz, USB-ID 303A:1001. Variante **1.85C**: Der CST816 (Chip-ID `0xB5`) antwortet auf dem Haupt-Bus GPIO11/10 an `0x15`; mit der 1.85-Firmware (Touch-Bus GPIO1/3) fehlt er. Auf dem Haupt-Bus außerdem `0x20` TCA9554 und `0x51` RTC, kein `0x6B` (IMU gibt es nur am 1.85).
- **Punkt 4 geklärt:** native USB-CDC funktioniert, die Ausgabe erscheint auf COM3.
- **PSRAM:** erkannt, 8 MB, Bildspeicher (259 200 Byte) dort angelegt, Schreib-/Lesetest OK.
- **Hintergrundbeleuchtung:** 5 kHz mit 13 bit lässt der LEDC-Timer unter Arduino-Core 4.0 nicht zu („ledc setup failed“). Jetzt 10 bit (`kBacklightPwmBits`).
- **Bluetooth:** Core 4.0 prüft Rechte gegen Eigenschaften und lehnte ACK/STATUS ab. Behoben in Firmware 0.3.1; das Board meldet jetzt `advertising as "Robot Eyes"`.
- **Bildrate:** mit 0.3.1 nur etwa 20 FPS. Ab 0.4.0 **58–60 FPS** (DMA-QSPI bei 40 MHz, `-O2`, beide Kerne) – Details in [PERFORMANCE_REPORT.md](PERFORMANCE_REPORT.md).
- Ob Bild, Farben, Ausrichtung und Touch-Koordinaten stimmen (Punkte 1–3, 6), lässt sich nur am Display selbst sehen und ist noch offen.

1. **ST77916-Init-Tabelle:** Ob `st77916_150_init_operations` das Panel korrekt ansteuert, ist offen (Farben, Gamma, Spiegelung). Falls nicht: die 180er-Tabelle testen oder die Waveshare-Tabelle `vendor_specific_init_new[]` als eigene `init_operations` übernehmen.
2. **Farbinversion (IPS):** Angenommen ist `ips = true`. Falls die Farben invertiert erscheinen: `-DROBOT_EYES_LCD_IPS=0`.
3. **EXIO→Bit-Zuordnung:** Angenommen ist EXIO*n* = Bit *n*−1. Das folgt aus der Waveshare-Nummerierung, ist aber nicht explizit dokumentiert. Der Hardware-Test zeigt, ob der LCD-Reset wirkt.
4. **USB-Serial:** Angenommen ist native USB-CDC (`ARDUINO_USB_CDC_ON_BOOT=1`). Falls nichts im Monitor erscheint, die Flags in `platformio.ini` anpassen.
5. **CST816-Variante:** Chip-ID und das Register `0xFE` (Auto-Sleep aus) gelten für den CST816S. Andere Varianten ignorieren es vermutlich; das ist unkritisch.
6. **Touch-Rohbereich:** Angenommen ist 0–359 auf beiden Achsen. Im Hardware-Test an den Rändern prüfen.
7. **SPI-Takt:** 40 MHz sind sicher. 80 MHz (wie in der Demo) würden die Übertragung beschleunigen, das ist aber ungetestet.
8. ~~Arduino_GFX-Version~~ **geklärt:** Mit GFX Library 1.7.0 kompiliert die Firmware ohne Fehler. `Arduino_ST77916`, `Arduino_ESP32QSPI` und beide Init-Tabellen sind vorhanden.

### Bereits verifiziert durch den Build

- PSRAM/Flash: Der Build verwendet die Arduino-Lib-Variante `qio_opi`. Deren `sdkconfig.h` enthält `CONFIG_SPIRAM_MODE_OCT 1`, `CONFIG_SPIRAM_SPEED_80M 1`, `CONFIG_ESPTOOLPY_FLASHSIZE_16MB 1` und `CONFIG_FLASHMODE_QIO`. Das entspricht der Waveshare-sdkconfig. Ob das PSRAM auf dem Board tatsächlich erkannt wird, zeigt erst der Hardware-Test.

## 9. Bluetooth LE und Speicher (Firmware 0.3.1)

Quelle: Code und Build, nicht Hardware. Auf dem Board noch ungetestet.

- **Funk:** Der ESP32-S3 hat Bluetooth LE 5 (kein Bluetooth Classic, das auch nicht gebraucht wird). Verwendet wird die BLE-Bibliothek des Arduino-Cores 4.0.0 (`BLE.begin`, `BLEServer`, `BLECharacteristic`, `BLESecurity`). Die API wurde anhand der Header und Beispiele des installierten Cores geprüft.
- **Rolle:** GATT-Server, eine Verbindung zur Zeit, Advertising mit der 128-Bit-Service-UUID, Name „Robot Eyes“ in der Scan-Antwort. MTU-Wunsch 247; die tatsächliche MTU handelt das iPhone aus, das Protokoll funktioniert ab 23.
- **Sicherheit:** IO-Capability *DisplayOnly*, LE Secure Connections, MITM, Bonding; der 6-stellige Passkey erscheint auf dem Display. `_open`-Umgebungen (`-DROBOT_BLE_OPEN=1`) ohne Kopplung zur Fehlersuche.
- **Speicher:** Partitionstabelle `default_16MB.csv` (Arduino-Core): `app0`/`app1` je 6,25 MB (0x640000), `spiffs` 3,4 MB ab 0xC90000. Die Aufgaben liegen per LittleFS auf `spiffs` unter `/todo` (Zwei-Slot-Dateien, siehe `BLE_PROTOCOL.md` §12). Bedarf im ungünstigsten Fall (100 Aufgaben mit 120-Byte-Titeln, 64 ausstehende Änderungen): höchstens rund 22 KB je Slot (`todocodec::maxEncodedSize()`), mit beiden Slots also rund 45 KB von 3,4 MB.
- **RAM:** Sync-Puffer (`RobotLinkMemory`) und Scratch-Puffer liegen im PSRAM, BLE-Ereignisse gehen über eine FreeRTOS-Queue in die Hauptschleife (keine BLE-Arbeit im Render-Pfad).
- **Werte des Builds:** siehe `TEST_REPORT.md` (Flash/RAM je Umgebung).

## 10. Firmware 0.4.0 – hardwarenahe Änderungen

Alles am 1.85C gemessen (2026-12-14), soweit nicht anders gesagt.

- **Display-Übertragung:** eigene DMA-Ausgabe über den QSPI-Bus (SPI2_HOST, weiter 40 MHz) mit zwei Puffern zu je 8192 Pixeln im internen RAM. Vollbild 13,9 ms (18,7 MB/s), Augenbereich 3,8 ms. 80 MHz bleibt ungetestet.
- **Zweiter Kern:** Ein Render-Helfer auf Kern 0 zeichnet die Hälfte der Augenzeilen.
- **Speicher-Task:** `todo-save` (Kern 0, Priorität 1, 6 KB Stack) schreibt die Aufgabenliste. Ein voller 22-KB-Snapshot braucht auf LittleFS 371–386 ms.
- **Apple Media Service:** Der Roboter ist auf der bestehenden Verbindung zusätzlich GATT-*Client* (NimBLE-C-API, `BLE.setCustomGapHandler`). Mit einem echten iPhone ungetestet.
- **Speicher nach dem Start:** Heap frei 132 KB (min. 132 KB), PSRAM frei 7,97 MB, statischer RAM 42 KB, Flash 1,0 MB.
- **Akku:** Das 1.85C liefert in unserer Firmware keine Akku-Messung. Der Bildschirm „Gerät“ zeigt deshalb „keine Messung“ statt erfundener Werte.
- **Unverändert:** alle Pins, Display- und Touch-Treiber, Backlight 10 Bit bei 5 kHz, BLE-Rechte-Fix aus 0.3.1.

## 11. Firmware 0.5.0 – hardwarenahe Änderungen (gebaut, am Board noch nicht geflasht)

- **Bluetooth bleibt BLE.** Der ESP32-S3 hat kein Bluetooth Classic; A2DP/AVRCP gibt es nicht und wird nicht vorgetäuscht.
- **Kopplungen bleiben gespeichert:**
  - Die Arduino-Core-Bibliotheken sind mit `CONFIG_BT_NIMBLE_NVS_PERSIST=y`, `CONFIG_BT_NIMBLE_MAX_BONDS=3` und `CONFIG_BT_NIMBLE_SM_SC=y` gebaut (geprüft in `framework-arduinoespressif32-libs/esp32s3/sdkconfig`).
  - Bonds liegen im NVS und überstehen einen Neustart.
  - `ble forget` löscht sie.
- **Advertising:**
  - Eigene Rohdaten (`BLEAdvertisementData::addRaw`): AMS-Solicitation (AD 0x15), Kurzname „Robot“. Service-UUID und „Robot Eyes“ stehen in der Scan-Response.
  - Intervall 30 ms für 30 s nach Start oder Verbindungsverlust, danach 211,25 ms.
  - Details: [PAIRING.md](PAIRING.md).
- **Security Request:** Bei jeder Verbindung startet der Roboter die Verschlüsselung (`startSecurity`). Ein gekoppeltes iPhone nutzt dafür seinen gespeicherten Schlüssel.
- **Albumcover:** 4 × 96×96 RGB565 im PSRAM (`ArtworkMemory`, ≈ 74 KB). Kein zusätzlicher interner RAM außer +672 Byte Event-Puffer.
- **Display:** Das Display bleibt im Schlaf an, das Backlight bleibt unverändert ([SLEEP_MODE.md](SLEEP_MODE.md)). Pins und Treiber sind unverändert.


# Pair the iPhone once, reconnect automatically

Status: implemented in firmware 0.5.0 and web app 0.4.0, and tested in the emulator and in unit tests.
**Not yet tested with a real iPhone.**

## What the hardware and iOS allow

- The ESP32-S3 has **Bluetooth LE only**. It has no Bluetooth Classic, so no A2DP and no AVRCP.
  Everything here is BLE.
- iOS shows custom BLE devices in **Settings → Bluetooth** only when they offer something iOS itself uses (HID,
  heart rate, …) or when they *solicit* one of Apple's accessory services (ANCS or AMS).
  - Our robot solicits **AMS**, the Apple Media Service: advertising data type 0x15 with
    UUID `89D3502B-0F36-433A-8EF4-C502AD55F8DC`. That is Apple's documented way for media accessories.
  - It should make iOS list "Robot" or "Robot Eyes" in the Bluetooth settings, where you pair it once.
- A bond made there is a **system bond**:
  - iOS stores the keys and reconnects to the device by itself whenever it is in range and advertising,
    even when no app is open. That is the same as with headphones.
  - Over this connection the robot reads Now Playing (title, artist, album, state) and sends play/pause/next/previous.
- The **to-do list** is the exception. It goes over our own GATT service, which only an app can use. In our case
  that is the web app in **Bluefy**.
  - iOS does not wake a web page in the background, so to-dos sync when you open the app.
  - Then they sync immediately and automatically, without pressing "Verbinden", because the app remembers the
    robot (see below).
- A native iOS app with Core Bluetooth state restoration could sync to-dos in the background too. It would need a
  Mac, Xcode and Apple signing (MEDIA_INTEGRATION.md, approach C). It is not built, and not needed for the goals
  here.

## What the robot does

| Part | Implementation |
|---|---|
| Bonding | NimBLE with `CONFIG_BT_NIMBLE_NVS_PERSIST=y`: up to 3 bonds stored in flash, Secure Connections, passkey pairing (as before). Survives restarts. |
| Security on connect | On every connection the robot sends an SMP Security Request. A bonded iPhone encrypts at once with its stored keys, and a new one sees the pairing dialog. |
| Advertising | Flags, AMS solicitation and short name "Robot" in the advertising packet. Our service UUID and "Robot Eyes" in the scan response. Built by `src/sync/Advertising.cpp` and tested to fit in 31 bytes. |
| Fast/slow advertising | 30 ms interval for 30 s after boot or a lost connection (quick reconnect), then 211.25 ms (an Apple-recommended interval, less radio time). |
| Advertising after disconnect | Restarts automatically. There is at most one connection for the to-do service, so no duplicates. |
| Advertising while connected (0.6.0) | Continues at 211.25 ms. A phone linked from Settings > Bluetooth would otherwise hide the robot from Bluefy, which only lists advertising devices; iOS reuses the existing link for Bluefy. A second phone is still turned away. Unverified with the real iPhone. |
| Known phone | At boot: "a phone is known" if a bond exists (`ble_store_util_count`). |
| Connection display | `ConnectionPresence` (`src/sync/ConnectionPresence.cpp`), see the table below. |

Connection states on the robot (Bluetooth tile and status line, German):

| State | When |
|---|---|
| Nicht verbunden | no connection, and no known phone or none lost recently |
| Verbindung wird hergestellt | connected, encryption/handshake still running |
| Verbunden | ready |
| Synchronisierung | a to-do transfer is running |
| Verbindung verloren | for 5 s after an unexpected disconnect |
| Erneuter Verbindungsversuch | after that, for up to 15 min while advertising fast or slow (known phone, or lost connection) |

Duplicate connect or disconnect events are ignored. Constants: `include/protocol_config.h` (`kAdv*`, `kLostShowMs`,
`kReconnectWaitMs`).

## What the web app does

- It remembers the robot. After the first `requestDevice`, it reconnects with `navigator.bluetooth.getDevices()`
  when the app opens or comes to the foreground. No button press.
- On an unexpected disconnect it shows "Verbindung verloren" for 4 s, then "Erneuter Verbindungsversuch".
- It retries with backoff (`BACKOFF_MS` in `webapp/src/sync/connection.ts`: 1 s, 2 s, 5 s, 10 s, then every
  30 s). It never loops quickly, and never connects twice at once.
- A deliberate "Trennen" does not reconnect.
- After every reconnect it syncs automatically.
- The device picker accepts our service UUID **or** the name prefix "Robot Eyes". With solicitation, our UUID moved
  to the scan response, and some browsers filter on advertising data only.

Tests:

- `webapp/test/connection.test.ts`: the six states, backoff gaps, no duplicate connect, no reconnect after a
  deliberate disconnect.
- `test/unit/test_connection.cpp`: advertising layout, UUID byte order, presence timing.
- `test/integration/test_sync.cpp` (`presence_signal_loss_restart_and_return_into_range`).

## First-time setup on the iPhone (to test)

1. Flash firmware 0.5.0 (a `robot_eyes_185c` build). When pairing starts, the robot shows a 6-digit passkey on
   its screen (for up to 60 s).
2. iPhone **Settings → Bluetooth**: "Robot Eyes" (or "Robot") should be listed. Tap it, enter the passkey from the
   robot, and allow "Benachrichtigungen/Medien" if iOS asks.
3. Play music, swipe on the robot to the music screen: title and artist should appear.
4. Open the web app in Bluefy → Roboter → Verbinden, once. From then on it connects when opened.
5. Switch off Bluetooth or walk away, then come back: the robot shows "Verbindung verloren" → "Erneuter
   Verbindungsversuch", and iOS reconnects by itself.
6. Restart the robot (power off and on): it should reconnect without pairing again.

## Unverified – check on the device

1. Whether iOS lists the robot in Settings with AMS solicitation only. Apple documents this for ANCS/AMS
   accessories, but we have not seen it.
2. Whether Bluefy can use the same bond for our service, or asks for pairing again.
3. How quickly iOS reconnects in the background with the 211 ms interval.
4. If (1) fails, the fallback is the existing flow: pair via Bluefy (as in 0.4.0). The music link then lasts only
   while Bluefy is connected.

## Reset

- Console `ble forget` clears all bonds on the robot.
- On the iPhone: Settings → Bluetooth → (i) → "Dieses Gerät ignorieren".

# Music / Now Playing – what is possible and what is built

Short version:

- The robot reads title, artist, album, duration and play state of whatever is playing on the iPhone, through
  Apple's **Apple Media Service (AMS)**. It can also send play/pause, next and previous.
- This needs the iPhone to be connected to the robot (the Bluefy connection the to-do sync uses).
- AMS provides **no album artwork**.
- **None of this has been tested with a real iPhone yet.** It is implemented and builds; the protocol parser is
  unit-tested.
- The emulator uses a clearly labelled **SIMULATION** media source. It is never shown as iPhone data.

## 1. What a web app can and cannot do

A web page, Bluefy included, cannot read what Spotify, Apple Music, YouTube Music or any other app is playing. iOS
gives web pages no API for system-wide Now Playing data, and Web Bluetooth only talks to the robot's own GATT service.
The web app therefore shows no music data and explains this in "Roboter → Musik".

## 2. Approaches considered

### A – BLE HID Consumer Control (robot acts as a media remote)

- The ESP32-S3 could expose a HID-over-GATT service with consumer-control keys (play/pause, next, previous). iOS
  accepts such keys from paired keyboards.
- It needs pairing in **iOS Settings → Bluetooth** (a system bond), not through Bluefy. Bluefy cannot use HID
  anyway: the HID service is on the Web Bluetooth blocklist.
- It gives **controls only, no metadata**. iOS would also treat the robot as a hardware keyboard, which hides the
  on-screen keyboard while connected.
- Running it next to our custom service in one GATT server is possible in principle but untested.
- **Not implemented**, because AMS already provides the same controls plus metadata, without these drawbacks.

### B – Web Media Session API

- This only covers audio that the web app plays itself. It cannot see or control other apps.
- **Not useful** for "show what my iPhone is playing". Not implemented.

### C – Native iOS companion app

- `MPNowPlayingInfoCenter` returns only the app's own playback. `MPMusicPlayerController.systemMusicPlayer` sees
  Apple Music only. Spotify's App Remote SDK covers Spotify only.
- It would require Xcode on a Mac, signing, and for lasting installation a paid Apple Developer membership. The
  project is deliberately web-only.
- **Not justified**, because AMS (D) gives system-wide data without a native app.

### D – Apple Media Service (AMS) – chosen

- AMS is Apple's official Bluetooth LE service for accessories. The **iPhone** is the GATT server, the accessory
  the client.
- It reports the system's Now Playing information, whichever app plays:
  - player name
  - playback state, rate and elapsed time
  - title, artist, album, duration
- It accepts remote commands: play, pause, toggle, next, previous and others.
- Requirement: an **encrypted (bonded) link**. Our link already is (passkey pairing for the to-do sync).
- No artwork is available through AMS (or ANCS).

## 3. What was implemented

| Part | File |
|---|---|
| Media model: `MediaState`, `IMediaSource`, playback states, commands | `src/media/Media.h/.cpp` |
| AMS protocol parser: entity updates, truncation flag, safe UTF-8 cut, supported commands | `src/media/AmsParser.h/.cpp` (unit-tested in `test/unit/test_media.cpp`) |
| ESP32 AMS client using the NimBLE GATT client on the existing connection | `src/hardware/esp32/AmsClient.h/.cpp` |
| Simulated media source (4 test tracks, incl. missing metadata and very long German names) | `src/media/SimMediaSource.h/.cpp` |
| Music screen on the robot | `src/screens/MusicScreen.cpp` |

How the client works on the ESP32:

1. After pairing (`ENC_CHANGE` with status 0) it searches the phone for the AMS service.
2. It finds Remote Command, Entity Update and their CCCDs.
3. It enables notifications and subscribes to Track (artist, album, title, duration) and Player (playback info).
4. The NimBLE host task fills the state under a mutex; the UI reads a copy. Rendering never waits for BLE.
5. If the service is not found, it retries twice, 4 s apart, then shows "iPhone bietet keine Mediensteuerung an".
6. On disconnect, all media data is cleared. Stale songs are never shown.

What the robot shows:

| Situation | Music screen |
|---|---|
| iPhone not connected | "Keine Medieninformationen verfügbar" – "iPhone nicht verbunden", no controls |
| Searching for AMS | "Suche Mediendienst …" |
| AMS not offered | "iPhone bietet keine Mediensteuerung an", no controls |
| Connected, nothing playing | "Gerade wird nichts abgespielt", with controls |
| Playing / paused | Title, artist, progress bar (from AMS elapsed time and duration), ⏮ ⏯ ⏭ |
| Emulator | Same screen, with a red **SIMULATION** tag |

The cover area always shows a placeholder icon, because there is no artwork.

Serial command `media` prints the current state, and `media play|pause|toggle|next|prev` sends a command.

## 4. Unverified points – check with the real iPhone

1. Whether iOS lets the robot discover AMS on a connection that **Bluefy** opened. Apple's guidance for AMS/ANCS
   accessories is to advertise a *service solicitation* for the service; the Arduino BLE library has no API for
   that. If the screen stays on "iPhone bietet keine Mediensteuerung an", this is the reason, and adding the
   solicitation through the NimBLE C API is the next step.
2. Whether controls and metadata work for Spotify and Apple Music. AMS is system-wide by design, but this is not
   tested.
3. Whether music info continues while Bluefy is in the background. The link usually survives a short time; iOS may
   close it.

## 5. What would be needed for more

- **Album artwork**: only a native iOS app could send it, and only for its own playback or for Spotify via
  Spotify's SDK. That needs a Mac, Xcode and Apple signing. It is not planned.
- **Music without opening Bluefy**: a system bond through iOS Settings. That would need service solicitation in
  the advertising and testing on the device.

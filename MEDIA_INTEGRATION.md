# Music / Now Playing – what is possible and what is built

Short version:

- The robot reads title, artist, album, duration and play state of whatever is playing on the iPhone, through
  Apple's **Apple Media Service (AMS)**. It can also send play/pause, next and previous.
- This needs the iPhone to be connected to the robot (the Bluefy connection the to-do sync uses).
- AMS provides **no album artwork**. Since firmware 0.5.0 the cover comes from the web app instead:
  - The robot passes the AMS texts to the app.
  - The app looks the album up in Apple's public iTunes Search API. This is opt-in, because artist and album then
    go to Apple.
  - The app scales the cover to 96 × 96 RGB565 and sends it back over the to-do service (section 3.1).
- Since 0.5.0 the robot also advertises an **AMS solicitation**, so it can be paired in iOS Settings like an
  accessory. Then the music link works without Bluefy open (PAIRING.md).
- **None of this has been tested with a real iPhone yet.** It is implemented and builds. The AMS parser, the cover
  protocol and the lookup logic are unit- and interop-tested.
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
- The decision was checked again for 0.5.0 and is unchanged:
  - HID would make iOS treat the robot as a keyboard, which hides the on-screen keyboard while it is connected.
    That is a real cost every day.
  - It would add nothing AMS does not already give.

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

Cover area (since 0.5.0):

| Situation | Cover area |
|---|---|
| Cover received | the 96 × 96 cover with rounded corners |
| Track known, cover requested | "Cover wird geladen" with animated dots. After 20 s without an answer it changes to "Kein Cover verfügbar". |
| App says "none" (not found, lookup off, error), or no app with cover support connected | "Kein Cover verfügbar" with a note icon |
| Nothing playing | round placeholder |

### 3.1 Album covers (firmware 0.5.0, web app 0.4.0)

The flow:

1. **Robot → app.** The robot sends a `nowPlaying` event (BLE_PROTOCOL.md §14).
   - It contains title, artist, album, a cover key and `needArt`.
   - The robot sends it only to an app that announced `caps:["artwork"]` in its `hello`.
2. **The app decides** (`webapp/src/media/coverSync.ts`):
   - **Lookup off (default):** it answers "no cover (disabled)". Nothing leaves the phone.
   - **Lookup on ("Albumcover laden" on the Roboter tab):**
     - It searches `itunes.apple.com/search` for artist + album (or artist + title when there is no album).
     - It takes only results whose artist matches. A wrong cover is worse than none.
     - It loads the 192 px image from Apple's image server (CORS-enabled).
     - It crops it to a square and scales it to 96 × 96 on a canvas, then converts it to RGB565 little-endian.
     - The request carries no cookies and no referrer, and never contains task data.
   - **Simulated track (emulator):** it sends a generated test pattern, never a lookup. The app and the robot both
     mark it SIMULATION.
3. **App → robot.** The app sends one binary `RART` message (18 448 bytes) through the existing frame transport:
   - CRC, ACK/NACK, retry and resume apply.
   - It never runs during a to-do sync: covers wait until the list is done.
4. **The robot checks and stores** (`src/media/Artwork.cpp`): magic, version, format, size, key and exact length.
   It keeps the last 4 covers in PSRAM (≈ 74 KB). The current cover is never evicted.

Edge cases handled:

- The track changes during a transfer. The old cover is kept in the cache, the robot answers `art:"stale"` and asks
  for the new one.
- The app never sends a cover once its track has changed.
- An interrupted transfer is retried after reconnecting.
- A corrupted frame is retried.
- The same album again is served from the cache, without a second transfer.
- An older app without cover support gets "Kein Cover verfügbar" and no requests.

The app keeps a small cache (40 covers) for the session. A lookup that finds nothing is remembered too, so it is
not repeated.

Serial command `media` prints the current state, and `media play|pause|toggle|next|prev` sends a command.

### 3.2 Album covers from Spotify over Wi-Fi (firmware 0.6.0)

With Wi-Fi (home network or the iPhone hotspot) the robot fetches the cover itself from the Spotify Web API
(`currently-playing`, only when the shown track has no cover, only if Spotify plays the same track AMS reports).
No Bluefy needed. Spotify only; other apps still get covers through Bluefy. Setup page, scheduler, limits and what is
untested: [SPOTIFY_COVER.md](SPOTIFY_COVER.md).

Also in 0.6.0: the robot keeps advertising (slowly) while the iPhone is connected, so Bluefy can find it again
(before, a phone connected from Settings made the robot invisible to Bluefy).

## 4. Unverified points – check with the real iPhone

1. Whether iOS lets the robot discover AMS. Since 0.5.0 the robot advertises the AMS service solicitation (raw
   advertising data, `src/sync/Advertising.cpp`), as Apple asks of AMS/ANCS accessories. Whether iOS then lists it
   in Settings and grants AMS is unverified (PAIRING.md).
2. Whether controls and metadata work for Spotify and Apple Music. AMS is system-wide by design, but this is not
   tested.
3. Whether music info continues while Bluefy is in the background. With a system bond (Settings) it should, because
   iOS keeps that link itself. Without one, iOS may close it.
4. Whether Bluefy allows the canvas read of the cover image (CORS, `crossOrigin="anonymous"`). Desktop Chrome does;
   checked with `curl`: Apple's search API and image server both send `Access-Control-Allow-Origin: *`.
5. How well the iTunes search matches what AMS reports. Live or local files, podcasts and radio will often find
   nothing, and the robot then shows "Kein Cover verfügbar".

## 5. What would be needed for more

- **Album artwork for every app**:
  - The catalogue lookup covers whatever is in Apple's catalogue, so Apple Music, and Spotify tracks that also exist
    there.
  - Exact artwork for every app would need a native iOS app. Even that can only see its own playback, Apple Music
    (`systemMusicPlayer`) or Spotify (App Remote SDK). It also needs a Mac, Xcode and Apple signing, and is not
    planned.
- **Covers without opening the web app**: same limit. iOS gives artwork to no Bluetooth accessory.
- **Music without opening Bluefy**: a system bond through iOS Settings. That would need service solicitation in
  the advertising and testing on the device.

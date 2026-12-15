# Sleep mode – double tap only

Since firmware 0.5.0 the robot sleeps **only when you double-tap its eyes**, and wakes **only on a second double tap**.
Nothing else changes the sleep state:

- no inactivity timeout
- no "no music playing"
- no open dashboard
- no lost Bluetooth connection
- no display or backlight timeout

The display stays on while the robot sleeps. You see closed, slowly breathing blue eyes with "Zzz". Bluetooth,
advertising, to-do sync and the music link keep running.

## States

```
AWAKE ──double tap──▶ ENTERING_SLEEP ──eyes closed (2.2 s)──▶ SLEEPING
  ▲                        │ double tap                            │ double tap
  │                        ▼                                       ▼
  └──────────── (after the wake sequence) ◀──────────────── WAKING
```

| State | What you see |
|---|---|
| AWAKE (Boot/Awake/Idle/Reacting) | normal eyes and idle animations |
| ENTERING_SLEEP | a tired look, then the eyes close slowly over `kFallAsleepCloseMs` = 2.2 s |
| SLEEPING | closed eyes that breathe: they move up and down by ±3 px, the lid swells by 3 px and the glow varies by ±18 % over 5.2 s, with Zzz. Rendering drops to 15 FPS; the eyes still move. |
| WAKING | the eyes open (0.9 s), blink once, then react happy or surprised |

`status` on the console prints the phase (`sleep: awake|entering|sleeping|waking`).

The central state lives in `BehaviorController`:

- `SleepPhase` is defined in `src/common/Types.h`.
- `BehaviorController::sleepPhase()` returns it.
- Animations and input check it.

## Double-tap recognition

The double tap uses the existing `GestureRecognizer` with the CST816 touch controller (desktop: mouse). The
constants live in `include/config.h`.

| Rule | Value |
|---|---|
| Each tap shorter than | `kTapMaxMs` = 320 ms |
| Finger moves at most | `kTapMoveTolerancePx` = 14 px |
| Gap between the two taps | between `kMultiTapMinGapMs` = 35 ms (faster counts as touch bounce) and `kMultiTapGapMs` = 350 ms |
| Distance between the two taps | at most `kMultiTapMaxDistPx` = 60 px |
| A third tap within the gap | makes it a triple tap (wink or love), **not** sleep |

These are not taps, so they never count towards a double tap:

- long presses
- drags
- swipes

A swipe still opens the dashboard; when you come back, the robot is still sleeping. A double tap never opens the
dashboard: the screen only changes on a swipe.

## Developer commands

The console commands `sleep` and `wake` stay available for testing (emulator keys S/W). They are not
user-facing.

## Tests

The tests are in `test/integration/test_sleep_mode.cpp`:

1. `sleep_single_tap_never_sleeps`
2. `sleep_double_tap_enters_sleep_display_stays_on`: backlight unchanged, frames are still drawn.
3. `sleep_second_double_tap_wakes_nothing_else_does`: taps, long presses, drags and swipes do not wake it.
4. `sleep_double_tap_during_closing_wakes`
5. `sleep_long_press_and_slow_taps_do_not_sleep`
6. `sleep_triple_and_rapid_taps_do_not_toggle`
7. `sleep_inactivity_never_sleeps`: three simulated quiet hours.
8. `sleep_not_caused_by_music_bluetooth_or_dashboard`
9. `sleep_double_tap_does_not_open_dashboard`
10. `sleep_keeps_ble_and_sync_running`: a full to-do sync completes while the robot sleeps.

The soak test (`--soak`) also fails if:

- the sleep phase changes during a pause without input, or
- the backlight drops below the sleep minimum.

## Hardware check

Not yet on the real board. On the board, check that the double tap is recognised reliably through the CST816:
its own gesture detection is off, and we read raw points.

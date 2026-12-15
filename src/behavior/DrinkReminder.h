// DrinkReminder: the regular "Trinkpause!" (drink some water) reminder.
//
// Pure timing logic, no drawing and no platform code, so it is fully
// testable. The EyesScreen asks it when a reminder is due, starts the scene,
// forwards the acknowledging tap and draws overlay() under the eyes.
//
// Timeline of one reminder:
//   Waiting --due + robot awake on the eyes--> Appear -> Fill -> Hold
//   Hold --tap--> Sip -> Vanish -> Waiting      ("drunk")
//   Hold --kDrinkHoldMs without tap--> Vanish   ("missed")
//   any visible phase --sleep / switched off--> Vanish (quietly)
// The next reminder is due one interval after the previous one appeared, so
// the rhythm stays regular. A reminder that comes due while the robot sleeps
// or shows another screen waits until the eyes are back and awake.
#pragma once

#include <cstdint>

namespace re {

enum class DrinkPhase : uint8_t { Off = 0, Waiting, Appear, Fill, Hold, Sip, Vanish };

const char* drinkPhaseName(DrinkPhase p);

// What to draw this frame (all values 0..1 unless noted).
struct DrinkOverlay {
  bool visible = false;
  float alpha = 0.0f;   // glass opacity (appear / vanish)
  float rise = 0.0f;    // pop-in: 0 = below its place, 1 = in place (may overshoot)
  float water = 0.0f;   // water level in the glass
  float wave = 0.0f;    // phase of the surface wave
  float pour = 0.0f;    // >0 while water pours in (drops above the glass)
  float sip = 0.0f;     // >0 while drinking (bubbles rise faster)
  uint8_t text = 0;     // 0 none, 1 "Trinkpause!", 2 "Prost!"
  float textAlpha = 0.0f;
};

class DrinkReminder {
 public:
  // Schedules the first reminder one interval after now. 0 = off.
  void begin(uint32_t now, uint32_t intervalMin);
  // Changes the interval; the next reminder is one new interval from now.
  // 0 switches the reminder off (a visible glass fades away).
  void setInterval(uint32_t minutes, uint32_t now);
  uint32_t intervalMin() const { return intervalMin_; }
  // Robot device screen button: 60 -> 45 -> off -> 60. Returns the new value.
  uint32_t cycleInterval(uint32_t now);

  // True when a reminder should appear as soon as the robot can show it.
  bool due(uint32_t now) const;
  // Milliseconds until the next reminder (0 when due or showing; UINT32_MAX when off).
  uint32_t msUntilDue(uint32_t now) const;

  // Starts the scene now (also when not due: console 'drink now').
  // Returns false when the reminder is off-limits (already showing).
  bool start(uint32_t now);
  // The acknowledging tap. True when it was taken (Appear, Fill or Hold).
  bool acknowledge(uint32_t now);
  // Quietly hides a visible glass (robot falls asleep). Not counted as drunk.
  void dismiss(uint32_t now);

  // Advances the phases. Call every frame while the eyes are shown; the
  // phases are time based, so a late call just jumps ahead.
  void update(uint32_t now);

  DrinkPhase phase() const { return phase_; }
  bool showing() const { return phase_ >= DrinkPhase::Appear; }
  bool awaitingTap() const {
    return phase_ == DrinkPhase::Appear || phase_ == DrinkPhase::Fill || phase_ == DrinkPhase::Hold;
  }
  DrinkOverlay overlay(uint32_t now) const;

  uint32_t shownCount() const { return shown_; }
  uint32_t drunkCount() const { return drunk_; }
  uint32_t missedCount() const { return missed_; }
  // Changes whenever the interval changes (the app saves it then).
  uint32_t settingsVersion() const { return settingsVersion_; }

 private:
  void enter(DrinkPhase p, uint32_t now);
  static bool reached(uint32_t now, uint32_t at) { return static_cast<int32_t>(now - at) >= 0; }

  DrinkPhase phase_ = DrinkPhase::Off;
  uint32_t intervalMin_ = 0;
  uint32_t dueAt_ = 0;
  uint32_t phaseStart_ = 0;
  float vanishFromWater_ = 0.0f;  // water level when the glass started to vanish
  bool sipped_ = false;           // this reminder ended with a tap
  uint32_t shown_ = 0;
  uint32_t drunk_ = 0;
  uint32_t missed_ = 0;
  uint32_t settingsVersion_ = 0;
};

}  // namespace re

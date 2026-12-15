#include "DrinkReminder.h"

#include <cmath>

#include "../common/Easing.h"
#include "config.h"

namespace re {

namespace {

constexpr uint32_t kMinuteMs = 60000u;

float phaseOf(uint32_t now, uint32_t period) {
  return static_cast<float>(now % period) / static_cast<float>(period);
}

// Ease out with a small overshoot (the glass "pops" into place).
float easeOutBack(float t) {
  const float c1 = 1.70158f, c3 = c1 + 1.0f;
  const float u = t - 1.0f;
  return 1.0f + c3 * u * u * u + c1 * u * u;
}

}  // namespace

const char* drinkPhaseName(DrinkPhase p) {
  switch (p) {
    case DrinkPhase::Off: return "off";
    case DrinkPhase::Waiting: return "waiting";
    case DrinkPhase::Appear: return "appear";
    case DrinkPhase::Fill: return "fill";
    case DrinkPhase::Hold: return "hold";
    case DrinkPhase::Sip: return "sip";
    case DrinkPhase::Vanish: return "vanish";
  }
  return "?";
}

void DrinkReminder::begin(uint32_t now, uint32_t intervalMin) {
  phase_ = DrinkPhase::Off;
  shown_ = drunk_ = missed_ = 0;
  setInterval(intervalMin, now);
}

void DrinkReminder::setInterval(uint32_t minutes, uint32_t now) {
  if (minutes > cfg::kDrinkMaxIntervalMin) minutes = cfg::kDrinkMaxIntervalMin;
  if (minutes != intervalMin_) ++settingsVersion_;
  intervalMin_ = minutes;
  dueAt_ = now + minutes * kMinuteMs;
  if (minutes == 0) {
    if (awaitingTap()) dismiss(now);
    else if (!showing()) phase_ = DrinkPhase::Off;
    return;
  }
  if (phase_ == DrinkPhase::Off) phase_ = DrinkPhase::Waiting;
}

uint32_t DrinkReminder::cycleInterval(uint32_t now) {
  uint32_t next = 60;
  if (intervalMin_ == 60) next = 45;
  else if (intervalMin_ == 45) next = 0;
  setInterval(next, now);
  return next;
}

bool DrinkReminder::due(uint32_t now) const {
  return phase_ == DrinkPhase::Waiting && intervalMin_ > 0 && reached(now, dueAt_);
}

uint32_t DrinkReminder::msUntilDue(uint32_t now) const {
  if (intervalMin_ == 0 && !showing()) return UINT32_MAX;
  if (phase_ != DrinkPhase::Waiting || reached(now, dueAt_)) return 0;
  return dueAt_ - now;
}

void DrinkReminder::enter(DrinkPhase p, uint32_t now) {
  phase_ = p;
  phaseStart_ = now;
}

bool DrinkReminder::start(uint32_t now) {
  if (showing()) return false;
  ++shown_;
  sipped_ = false;
  // The rhythm counts from the moment a reminder appears.
  if (intervalMin_ > 0) dueAt_ = now + intervalMin_ * kMinuteMs;
  enter(DrinkPhase::Appear, now);
  return true;
}

bool DrinkReminder::acknowledge(uint32_t now) {
  if (!awaitingTap()) return false;
  ++drunk_;
  sipped_ = true;
  vanishFromWater_ = overlay(now).water;
  enter(DrinkPhase::Sip, now);
  return true;
}

void DrinkReminder::dismiss(uint32_t now) {
  if (!awaitingTap()) return;
  vanishFromWater_ = overlay(now).water;
  enter(DrinkPhase::Vanish, now);
}

void DrinkReminder::update(uint32_t now) {
  // Loop: a late call may pass several phases at once.
  for (int guard = 0; guard < 6; ++guard) {
    const uint32_t in = now - phaseStart_;
    switch (phase_) {
      case DrinkPhase::Appear:
        if (in < cfg::kDrinkAppearMs) return;
        enter(DrinkPhase::Fill, phaseStart_ + cfg::kDrinkAppearMs);
        break;
      case DrinkPhase::Fill:
        if (in < cfg::kDrinkFillMs) return;
        enter(DrinkPhase::Hold, phaseStart_ + cfg::kDrinkFillMs);
        break;
      case DrinkPhase::Hold:
        if (in < cfg::kDrinkHoldMs) return;
        ++missed_;
        vanishFromWater_ = cfg::kDrinkFullLevel;
        enter(DrinkPhase::Vanish, phaseStart_ + cfg::kDrinkHoldMs);
        break;
      case DrinkPhase::Sip:
        if (in < cfg::kDrinkSipMs) return;
        vanishFromWater_ = 0.0f;
        enter(DrinkPhase::Vanish, phaseStart_ + cfg::kDrinkSipMs);
        break;
      case DrinkPhase::Vanish:
        if (in < cfg::kDrinkVanishMs) return;
        phase_ = intervalMin_ > 0 ? DrinkPhase::Waiting : DrinkPhase::Off;
        return;
      default:
        return;
    }
  }
}

DrinkOverlay DrinkReminder::overlay(uint32_t now) const {
  DrinkOverlay o;
  if (!showing()) return o;
  const uint32_t in = now - phaseStart_;
  o.visible = true;
  o.wave = phaseOf(now, cfg::kDrinkWaveMs);
  switch (phase_) {
    case DrinkPhase::Appear: {
      const float t = ease::clamp01(static_cast<float>(in) / cfg::kDrinkAppearMs);
      o.alpha = ease::easeOutCubic(t);
      o.rise = easeOutBack(t);
      o.text = 1;
      o.textAlpha = ease::smoothstep01(t);
      break;
    }
    case DrinkPhase::Fill: {
      const float t = ease::clamp01(static_cast<float>(in) / cfg::kDrinkFillMs);
      o.alpha = 1.0f;
      o.rise = 1.0f;
      o.water = cfg::kDrinkFullLevel * ease::easeInOutCubic(t);
      o.pour = t < 0.88f ? 1.0f : (1.0f - t) / 0.12f;
      o.text = 1;
      o.textAlpha = 1.0f;
      break;
    }
    case DrinkPhase::Hold:
      o.alpha = 1.0f;
      o.rise = 1.0f;
      o.water = cfg::kDrinkFullLevel;
      o.text = 1;
      o.textAlpha = 1.0f;
      break;
    case DrinkPhase::Sip: {
      const float t = ease::clamp01(static_cast<float>(in) / cfg::kDrinkSipMs);
      o.alpha = 1.0f;
      o.rise = 1.0f;
      o.water = vanishFromWater_ * (1.0f - ease::easeInCubic(t));
      o.sip = 1.0f - t * 0.5f;
      o.text = 2;
      o.textAlpha = 1.0f;
      break;
    }
    case DrinkPhase::Vanish: {
      const float t = ease::clamp01(static_cast<float>(in) / cfg::kDrinkVanishMs);
      o.alpha = 1.0f - ease::easeInCubic(t);
      o.rise = 1.0f - 0.35f * ease::easeInCubic(t);
      o.water = vanishFromWater_;
      o.text = sipped_ ? 2 : 1;
      o.textAlpha = o.alpha;
      if (o.alpha <= 0.0f) o.visible = false;
      break;
    }
    default:
      o.visible = false;
      break;
  }
  return o;
}

}  // namespace re

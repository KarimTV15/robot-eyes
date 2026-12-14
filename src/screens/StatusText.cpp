#include "StatusText.h"

#include <cmath>
#include <cstdio>

#include "../ui/Theme.h"

namespace re {

void formatAgo(uint32_t ageMs, char* out, size_t cap) {
  const uint32_t s = ageMs / 1000;
  if (s < 60) std::snprintf(out, cap, "gerade eben");
  else if (s < 3600) std::snprintf(out, cap, "vor %u Min.", static_cast<unsigned>(s / 60));
  else if (s < 86400) std::snprintf(out, cap, "vor %u Std.", static_cast<unsigned>(s / 3600));
  else if (s < 2 * 86400) std::snprintf(out, cap, "vor 1 Tag");
  else std::snprintf(out, cap, "vor %u Tagen", static_cast<unsigned>(s / 86400));
}

SyncStatus syncStatus(const RobotLink* link, uint32_t nowMs) {
  SyncStatus r;
  r.dot = ui::colDim();
  if (!link) {
    std::snprintf(r.text, sizeof(r.text), "Nicht verbunden");
    return r;
  }
  const TodoState& s = link->state();
  switch (link->indicator()) {
    case SyncIndicator::Offline:
      if (s.pendingCount > 0)
        std::snprintf(r.text, sizeof(r.text), "Offline \xC2\xB7 %d ausstehend", s.pendingCount);
      else
        std::snprintf(r.text, sizeof(r.text), "Nicht verbunden");
      break;
    case SyncIndicator::Connected:
      std::snprintf(r.text, sizeof(r.text), "Verbunden");
      r.dot = ui::colEye();
      r.active = true;
      break;
    case SyncIndicator::Syncing: {
      std::snprintf(r.text, sizeof(r.text), "Synchronisiere \xE2\x80\xA6");
      r.dot = ui::colEye();
      r.active = true;
      r.pulsing = true;
      const float ph = static_cast<float>(nowMs % 900) / 900.0f;
      r.dotAlpha = static_cast<uint8_t>(110.0f + 145.0f * (0.5f + 0.5f * std::cos(ph * 6.2831853f)));
      break;
    }
    case SyncIndicator::Synced:
      if (s.pendingCount > 0) {
        std::snprintf(r.text, sizeof(r.text), "Synchronisiere \xE2\x80\xA6");
        r.dot = ui::colEye();
        r.active = true;
      } else {
        std::snprintf(r.text, sizeof(r.text), "Synchronisiert");
        r.dot = ui::colOk();
        r.active = true;
      }
      break;
    case SyncIndicator::Error:
      std::snprintf(r.text, sizeof(r.text), "Speicherfehler");
      r.dot = ui::colHigh();
      r.active = true;
      break;
  }
  return r;
}

}  // namespace re

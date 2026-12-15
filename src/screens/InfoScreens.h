// The two read-only dashboard sections: Bluetooth connection and device
// status. Both list label/value rows; values refresh once per second.
#pragma once

#include "MenuScreen.h"

namespace re {

// One row of a label/value list.
struct InfoRow {
  const char* label = "";
  char value[48] = {};
  Color color{};
};

class InfoScreen : public MenuScreen {
 protected:
  int hitTest(int x, int y) const override;
  void onButton(int id, uint32_t now) override { static_cast<void>(id), static_cast<void>(now); }
  void drawRows(Canvas& c, Painter& p, const InfoRow* rows, int count, int top);
};

class BluetoothScreen : public InfoScreen {
 public:
  const char* name() const override { return "bluetooth"; }

 protected:
  uint32_t viewKey(uint32_t now) const override;
  void draw(Canvas& c, Painter& p, uint32_t now) override;
};

class DeviceScreen : public InfoScreen {
 public:
  const char* name() const override { return "device"; }
  // The "Trinken" pill: tap cycles the drink reminder 60 -> 45 -> off.
  static constexpr int kDrinkButton = 1;

 protected:
  int hitTest(int x, int y) const override;
  void onButton(int id, uint32_t now) override;
  uint32_t viewKey(uint32_t now) const override;
  void draw(Canvas& c, Painter& p, uint32_t now) override;
};

}  // namespace re

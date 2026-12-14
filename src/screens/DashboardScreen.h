// The dashboard ("Übersicht"): opened by a swipe left or right on the eyes.
// Four round-cornered tiles (Musik, Aufgaben, Bluetooth, Gerät) with a live
// one-line status each, and an "Augen" button back to the robot's face.
#pragma once

#include "MenuScreen.h"

namespace re {

class DashboardScreen : public MenuScreen {
 public:
  static constexpr int kEyesButton = 10;

  const char* name() const override { return "dashboard"; }

  // Tile rectangle of a section (for tests and the emulator).
  static Rect tileRect(ui::Section s);
  static Rect eyesButtonRect();

 protected:
  int hitTest(int x, int y) const override;
  void onButton(int id, uint32_t now) override;
  uint32_t viewKey(uint32_t now) const override;
  void draw(Canvas& c, Painter& p, uint32_t now) override;
  ScreenId backTarget() const override { return ScreenId::Eyes; }

 private:
  void tileStatus(ui::Section s, uint32_t now, char* out, size_t cap, Color& color) const;
};

ScreenId sectionScreen(ui::Section s);

}  // namespace re

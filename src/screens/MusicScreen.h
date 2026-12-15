// Music / Now Playing. Shows what the phone reports (title, artist, play
// state, progress) and sends play/pause, previous and next. Apple's media
// service sends no album art, so the cover is a drawn placeholder; nothing
// is shown that the phone did not send. Simulated data is labelled so.
#pragma once

#include "MenuScreen.h"

namespace re {

class ArtworkStore;

class MusicScreen : public MenuScreen {
 public:
  enum Button : int { kPrev = 0, kPlayPause = 1, kNext = 2 };

  const char* name() const override { return "music"; }
  static Rect buttonRect(int id);
  // Last command result (for tests / emulator log).
  bool lastSendOk() const { return lastSendOk_; }

 protected:
  int hitTest(int x, int y) const override;
  void onButton(int id, uint32_t now) override;
  uint32_t viewKey(uint32_t now) const override;
  void draw(Canvas& c, Painter& p, uint32_t now) override;

 private:
  bool controlsAvailable(const MediaState& m) const;
  void drawCover(Canvas& c, Painter& p, const MediaState& m, uint32_t now);
  const ArtworkStore* art() const;
  void drawControls(Painter& p, const MediaState& m);

  bool lastSendOk_ = false;
  uint32_t flashMs_ = 0;   // short highlight after a command
  int flashButton_ = -1;
};

}  // namespace re

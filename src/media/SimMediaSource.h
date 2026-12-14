// Simulated phone music for the emulator and tests. Its state is always
// MediaSourceStatus::Simulated and the music screen labels it
// "Simulation", so it can never be mistaken for real iPhone data. The track
// names are obvious test data, not real songs.
#pragma once

#include "Media.h"

namespace re {

class SimMediaSource : public IMediaSource {
 public:
  SimMediaSource();

  void snapshot(MediaState& out) const override;
  uint32_t version() const override { return version_; }
  bool send(MediaCommand cmd) override;

  // Advances playback (track end -> next track). Call regularly.
  void update(uint32_t nowMs);

  // Test controls (emulator keys / console).
  void setConnected(bool on);
  bool connected() const { return connected_; }
  // Cycles the test track list (normal, long names, no artist, no metadata).
  void nextVariant();
  int trackIndex() const { return track_; }
  static int trackCount();

 private:
  void load(int index, uint32_t nowMs);

  MediaState s_;
  uint32_t version_ = 1;
  bool connected_ = true;
  int track_ = 0;
  uint32_t nowMs_ = 0;
};

}  // namespace re

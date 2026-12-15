// The App plus the to-do world (RobotLink, simulated BLE link and iPhone)
// and the simulated media source. Shared by the to-do and sleep tests.
#pragma once

#include <memory>

#include "hardware/desktop/SimBle.h"
#include "media/SimMediaSource.h"
#include "support/SimHarness.h"

namespace re {

// Big parts live on the heap (test only).
struct TodoHarness {
  explicit TodoHarness(bool attach = true, bool loadSample = true) : sim(42, false) {
    mem = std::make_unique<RobotLinkMemory>();
    robot = std::make_unique<RobotLink>(*mem, store);
    artMem = std::make_unique<ArtworkMemory>();
    art = std::make_unique<ArtworkStore>(*artMem);
    robot->setArtwork(art.get());
    robot->begin(sim.now(), 0x1234u);
    link = std::make_unique<SimBleLink>(*robot);
    phone = std::make_unique<SimPhone>(0xBEEFu);
    if (loadSample) phone->loadSample(sim.now());
    if (attach) sim.app->attachTodo(robot.get());
    sim.app->attachMedia(&media);
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 4) {
      sim.clock.advanceMs(4);
      link->pump(sim.now(), 64);
      phone->update(sim.now());
      media.update(sim.now());
      sim.app->tick();
    }
  }
  void connectAndSync() {
    phone->connect(*link, 185, sim.now());
    for (int i = 0; i < 500 && !phone->inSync(); ++i) run(10);
  }
  // Fast horizontal swipe through the centre.
  void swipe(int x0, int x1, int y = 200) {
    sim.press(x0, y);
    run(20);
    const int steps = 8;
    for (int i = 1; i <= steps; ++i) {
      sim.move(x0 + (x1 - x0) * i / steps, y);
      run(16);
    }
    sim.release();
    run(60);
  }
  void tapAt(int x, int y) {
    sim.press(x, y);
    run(90);
    sim.release();
    run(40);
  }
  // The sleep / wake gesture, with the BLE world running.
  void doubleTapAt(int x = 180, int y = 180) {
    sim.press(x, y);
    run(70);
    sim.release();
    run(140);
    sim.press(x + 2, y + 1);
    run(70);
    sim.release();
    run(cfg::kMultiTapGapMs + 40);
  }
  ScreenId screen() const { return sim.app->activeScreen(); }

  test::SimHarness sim;
  MemoryFileStore store;
  std::unique_ptr<RobotLinkMemory> mem;
  std::unique_ptr<ArtworkMemory> artMem;
  std::unique_ptr<ArtworkStore> art;
  std::unique_ptr<RobotLink> robot;
  std::unique_ptr<SimBleLink> link;
  std::unique_ptr<SimPhone> phone;
  SimMediaSource media;
};

}  // namespace re

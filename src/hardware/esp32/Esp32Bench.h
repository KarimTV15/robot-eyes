#pragma once

#include <cstdint>

#include "common/IDisplay.h"

namespace re {

// Times fill, eye rendering (PSRAM vs internal RAM) and panel transfer.
void runBench(IDisplay& display, uint16_t* framebuffer);

}  // namespace re

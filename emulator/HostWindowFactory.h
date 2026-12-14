#pragma once

#include <memory>

#include "hardware/desktop/IHostWindow.h"

namespace re {

// Implemented by exactly one backend (SdlHostWindow.cpp or Win32HostWindow.cpp),
// selected at configure time by CMake.
std::unique_ptr<IHostWindow> createHostWindow();

// Sleep the calling thread for about 1 ms (high resolution where possible).
void hostSleep1ms();

}  // namespace re

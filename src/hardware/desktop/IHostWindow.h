// Window backend used by the desktop emulator (SDL2 or native Win32).
// The Desktop* platform classes only talk to this interface.
#pragma once

#include <cstdint>

namespace re {

enum class HostKey : uint8_t {
  None = 0,
  Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
  Space, Left, Right, Up, Down,
  S, W, D, F, R, N, P, H,
  F1, F12, Escape,
  T, B, A, X, L, E, M, I, K,
  G, O, C, V, J, U, Q, Y, Z,
  Num0,  // drink reminder now
};

struct HostEvents {
  bool quit = false;
  static constexpr int kMaxKeys = 16;
  HostKey keys[kMaxKeys] = {};
  int keyCount = 0;
  // Mouse in display pixel coordinates (may be outside 0..359).
  bool mouseDown = false;
  int mouseX = 0;
  int mouseY = 0;

  void addKey(HostKey k) {
    if (keyCount < kMaxKeys) keys[keyCount++] = k;
  }
};

class IHostWindow {
 public:
  virtual ~IHostWindow() = default;
  // scale: initial window zoom (2 = 720x720 client area).
  virtual bool open(const char* title, int displayW, int displayH, int scale, bool visible) = 0;
  // Pump window events; fills keys pressed since the last call and the
  // current mouse state.
  virtual void poll(HostEvents& ev) = 0;
  // Show a full frame of 0x00RRGGBB pixels (displayW x displayH).
  virtual void present(const uint32_t* xrgb) = 0;
  // Native 1:1 pixel mode (no scaling) vs. fit-to-window.
  virtual void setNativeScale(bool on) = 0;
  virtual bool nativeScale() const = 0;
  virtual void setTitle(const char* title) = 0;
  virtual const char* backendName() const = 0;
};

}  // namespace re

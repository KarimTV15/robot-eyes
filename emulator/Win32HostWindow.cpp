// Native Win32/GDI window backend for the emulator. Used when SDL2 is not
// available on Windows. Behaves like the SDL2 backend: letterboxed scaling
// with preserved aspect ratio, optional native 1:1 mode, mouse + keyboard.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>

#include <vector>

#include "HostWindowFactory.h"

namespace re {

namespace {

class Win32HostWindow : public IHostWindow {
 public:
  ~Win32HostWindow() override {
    if (hwnd_) DestroyWindow(hwnd_);
    timeEndPeriod(1);
  }

  bool open(const char* title, int displayW, int displayH, int scale, bool visible) override {
    dw_ = displayW;
    dh_ = displayH;
    frame_.assign(static_cast<size_t>(dw_) * dh_, 0u);
    SetProcessDPIAware();
    timeBeginPeriod(1);

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &Win32HostWindow::wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    wc.lpszClassName = L"RobotEyesEmulator";
    RegisterClassExW(&wc);

    if (scale < 1) scale = 1;
    RECT r = {0, 0, dw_ * scale, dh_ * scale};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"Robot Eyes Emulator", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                            nullptr, nullptr, inst, this);
    if (!hwnd_) return false;
    setTitle(title);

    bmi_ = {};
    bmi_.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi_.bmiHeader.biWidth = dw_;
    bmi_.bmiHeader.biHeight = -dh_;  // top-down
    bmi_.bmiHeader.biPlanes = 1;
    bmi_.bmiHeader.biBitCount = 32;
    bmi_.bmiHeader.biCompression = BI_RGB;
    ShowWindow(hwnd_, visible ? SW_SHOW : SW_HIDE);
    UpdateWindow(hwnd_);
    return true;
  }

  void poll(HostEvents& ev) override {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) quit_ = true;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    ev = pending_;
    pending_.keyCount = 0;
    ev.quit = quit_;
    ev.mouseDown = mouseDown_;
    RECT dest = destRect();
    const int w = dest.right - dest.left, h = dest.bottom - dest.top;
    ev.mouseX = w > 0 ? static_cast<int>((mx_ - dest.left) * static_cast<long long>(dw_) / w) : 0;
    ev.mouseY = h > 0 ? static_cast<int>((my_ - dest.top) * static_cast<long long>(dh_) / h) : 0;
  }

  void present(const uint32_t* xrgb) override {
    std::copy(xrgb, xrgb + static_cast<size_t>(dw_) * dh_, frame_.begin());
    if (!hwnd_) return;
    HDC dc = GetDC(hwnd_);
    paint(dc);
    ReleaseDC(hwnd_, dc);
  }

  void setNativeScale(bool on) override {
    native_ = on;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
  }
  bool nativeScale() const override { return native_; }

  void setTitle(const char* title) override {
    if (hwnd_) SetWindowTextA(hwnd_, title);
  }
  const char* backendName() const override { return "Win32/GDI"; }

 private:
  RECT destRect() const {
    RECT c = {0, 0, 0, 0};
    if (hwnd_) GetClientRect(hwnd_, &c);
    const int cw = c.right, ch = c.bottom;
    int w, h;
    if (native_) {
      w = dw_;
      h = dh_;
    } else {
      double s = static_cast<double>(cw) / dw_;
      double sy = static_cast<double>(ch) / dh_;
      if (sy < s) s = sy;
      if (s <= 0.0) s = 1.0;
      w = static_cast<int>(dw_ * s);
      h = static_cast<int>(dh_ * s);
    }
    RECT d;
    d.left = (cw - w) / 2;
    d.top = (ch - h) / 2;
    d.right = d.left + w;
    d.bottom = d.top + h;
    return d;
  }

  void paint(HDC dc) {
    RECT c;
    GetClientRect(hwnd_, &c);
    RECT d = destRect();
    HBRUSH bg = CreateSolidBrush(RGB(12, 12, 14));
    RECT parts[4] = {{c.left, c.top, c.right, d.top},
                     {c.left, d.bottom, c.right, c.bottom},
                     {c.left, d.top, d.left, d.bottom},
                     {d.right, d.top, c.right, d.bottom}};
    for (const RECT& p : parts)
      if (p.right > p.left && p.bottom > p.top) FillRect(dc, &p, bg);
    DeleteObject(bg);
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, d.left, d.top, d.right - d.left, d.bottom - d.top, 0, 0, dw_, dh_,
                  frame_.data(), &bmi_, DIB_RGB_COLORS, SRCCOPY);
  }

  static HostKey mapKey(WPARAM vk) {
    if (vk == '0' || vk == VK_NUMPAD0) return HostKey::Num0;
    if (vk >= '1' && vk <= '9') return static_cast<HostKey>(static_cast<int>(HostKey::Num1) + (vk - '1'));
    if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9)
      return static_cast<HostKey>(static_cast<int>(HostKey::Num1) + (vk - VK_NUMPAD1));
    switch (vk) {
      case VK_SPACE: return HostKey::Space;
      case VK_LEFT: return HostKey::Left;
      case VK_RIGHT: return HostKey::Right;
      case VK_UP: return HostKey::Up;
      case VK_DOWN: return HostKey::Down;
      case 'S': return HostKey::S;
      case 'W': return HostKey::W;
      case 'D': return HostKey::D;
      case 'F': return HostKey::F;
      case 'R': return HostKey::R;
      case 'N': return HostKey::N;
      case 'P': return HostKey::P;
      case 'H': return HostKey::H;
      case 'T': return HostKey::T;
      case 'B': return HostKey::B;
      case 'A': return HostKey::A;
      case 'X': return HostKey::X;
      case 'L': return HostKey::L;
      case 'E': return HostKey::E;
      case 'M': return HostKey::M;
      case 'I': return HostKey::I;
      case 'K': return HostKey::K;
      case 'G': return HostKey::G;
      case 'O': return HostKey::O;
      case 'C': return HostKey::C;
      case 'V': return HostKey::V;
      case 'J': return HostKey::J;
      case 'U': return HostKey::U;
      case 'Q': return HostKey::Q;
      case 'Y': return HostKey::Y;
      case 'Z': return HostKey::Z;
      case VK_F1: return HostKey::F1;
      case VK_F12: return HostKey::F12;
      case VK_ESCAPE: return HostKey::Escape;
      default: return HostKey::None;
    }
  }

  LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
      case WM_CLOSE:
        quit_ = true;
        return 0;
      case WM_DESTROY:
        hwnd_ = nullptr;
        quit_ = true;
        return 0;
      case WM_ERASEBKGND:
        return 1;
      case WM_SIZE:
        InvalidateRect(hwndFromThis(), nullptr, FALSE);
        return 0;
      case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwndFromThis(), &ps);
        paint(dc);
        EndPaint(hwndFromThis(), &ps);
        return 0;
      }
      case WM_KEYDOWN:
      case WM_SYSKEYDOWN: {
        if (lp & (1 << 30)) return 0;  // auto-repeat
        HostKey k = mapKey(wp);
        if (k != HostKey::None) pending_.addKey(k);
        return 0;
      }
      case WM_LBUTTONDOWN:
        SetCapture(hwndFromThis());
        mouseDown_ = true;
        mx_ = GET_X_LPARAM(lp);
        my_ = GET_Y_LPARAM(lp);
        return 0;
      case WM_LBUTTONUP:
        mouseDown_ = false;
        mx_ = GET_X_LPARAM(lp);
        my_ = GET_Y_LPARAM(lp);
        ReleaseCapture();
        return 0;
      case WM_MOUSEMOVE:
        mx_ = GET_X_LPARAM(lp);
        my_ = GET_Y_LPARAM(lp);
        return 0;
      case WM_CAPTURECHANGED:
      case WM_KILLFOCUS:
        mouseDown_ = false;
        return 0;
      default:
        break;
    }
    return DefWindowProcW(hwndFromThis(), msg, wp, lp);
  }

  HWND hwndFromThis() const { return hwnd_ ? hwnd_ : creatingHwnd_; }

  static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Win32HostWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      self = static_cast<Win32HostWindow*>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->creatingHwnd_ = hwnd;
    } else {
      self = reinterpret_cast<Win32HostWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (!self->hwnd_ && msg != WM_DESTROY) self->creatingHwnd_ = hwnd;
    return self->handle(msg, wp, lp);
  }

  HWND hwnd_ = nullptr;
  HWND creatingHwnd_ = nullptr;
  BITMAPINFO bmi_ = {};
  std::vector<uint32_t> frame_;
  int dw_ = 0, dh_ = 0;
  bool native_ = false;
  bool quit_ = false;
  bool mouseDown_ = false;
  int mx_ = 0, my_ = 0;
  HostEvents pending_;
};

}  // namespace

std::unique_ptr<IHostWindow> createHostWindow() { return std::make_unique<Win32HostWindow>(); }

void hostSleep1ms() { Sleep(1); }

}  // namespace re

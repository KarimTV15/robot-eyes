// SDL2 window backend for the emulator (Windows, Linux, macOS).
#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "HostWindowFactory.h"

namespace re {

namespace {

class SdlHostWindow : public IHostWindow {
 public:
  ~SdlHostWindow() override {
    if (tex_) SDL_DestroyTexture(tex_);
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    SDL_Quit();
  }

  bool open(const char* title, int displayW, int displayH, int scale, bool visible) override {
    dw_ = displayW;
    dh_ = displayH;
    SDL_SetMainReady();
    // SDL_INIT_TIMER raises the Windows timer resolution to 1 ms, so the
    // 1 ms waits of the main loop do not stretch to 15.6 ms.
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
      SDL_Log("SDL_Init failed: %s", SDL_GetError());
      return false;
    }
    if (scale < 1) scale = 1;
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    flags |= visible ? SDL_WINDOW_SHOWN : SDL_WINDOW_HIDDEN;
    win_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, dw_ * scale,
                            dh_ * scale, flags);
    if (!win_) return false;
#ifdef _WIN32
    // SDL2's default Windows renderer (Direct3D 9) grew ~8 MB/min in soak
    // runs; Direct3D 11, OpenGL and software stay flat. The environment
    // variable SDL_RENDER_DRIVER still overrides this.
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");
#endif
    // No VSYNC: the App paces frames itself (exactly like on the ESP32);
    // a blocking vsync present on top of that halves the frame rate.
    ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_ACCELERATED);
    if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
    if (!ren_) return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");  // nearest: crisp pixels
    tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, dw_, dh_);
    return tex_ != nullptr;
  }

  void poll(HostEvents& ev) override {
    ev.keyCount = 0;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_QUIT: quit_ = true; break;
        case SDL_KEYDOWN:
          if (!e.key.repeat) {
            HostKey k = mapKey(e.key.keysym.sym);
            if (k != HostKey::None) ev.addKey(k);
          }
          break;
        case SDL_MOUSEBUTTONDOWN:
          if (e.button.button == SDL_BUTTON_LEFT) {
            mouseDown_ = true;
            SDL_CaptureMouse(SDL_TRUE);
          }
          mx_ = e.button.x;
          my_ = e.button.y;
          break;
        case SDL_MOUSEBUTTONUP:
          if (e.button.button == SDL_BUTTON_LEFT) {
            mouseDown_ = false;
            SDL_CaptureMouse(SDL_FALSE);
          }
          mx_ = e.button.x;
          my_ = e.button.y;
          break;
        case SDL_MOUSEMOTION:
          mx_ = e.motion.x;
          my_ = e.motion.y;
          break;
        case SDL_WINDOWEVENT:
          if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) mouseDown_ = false;
          break;
        default: break;
      }
    }
    ev.quit = quit_;
    ev.mouseDown = mouseDown_;
    // Mouse coordinates are in window points; the renderer may use more pixels (high DPI).
    int ww = 1, wh = 1, ow = 1, oh = 1;
    SDL_GetWindowSize(win_, &ww, &wh);
    SDL_GetRendererOutputSize(ren_, &ow, &oh);
    float sx = static_cast<float>(ow) / static_cast<float>(ww > 0 ? ww : 1);
    float sy = static_cast<float>(oh) / static_cast<float>(wh > 0 ? wh : 1);
    SDL_Rect d = destRect();
    float px = mx_ * sx, py = my_ * sy;
    ev.mouseX = d.w > 0 ? static_cast<int>((px - d.x) * dw_ / d.w) : 0;
    ev.mouseY = d.h > 0 ? static_cast<int>((py - d.y) * dh_ / d.h) : 0;
  }

  void present(const uint32_t* xrgb) override {
    SDL_UpdateTexture(tex_, nullptr, xrgb, dw_ * 4);
    SDL_SetRenderDrawColor(ren_, 12, 12, 14, 255);
    SDL_RenderClear(ren_);
    SDL_Rect d = destRect();
    SDL_RenderCopy(ren_, tex_, nullptr, &d);
    SDL_RenderPresent(ren_);
  }

  void setNativeScale(bool on) override { native_ = on; }
  bool nativeScale() const override { return native_; }
  void setTitle(const char* title) override {
    if (win_) SDL_SetWindowTitle(win_, title);
  }
  const char* backendName() const override { return "SDL2"; }

 private:
  SDL_Rect destRect() const {
    int ow = dw_, oh = dh_;
    SDL_GetRendererOutputSize(ren_, &ow, &oh);
    int w, h;
    if (native_) {
      w = dw_;
      h = dh_;
    } else {
      float s = static_cast<float>(ow) / dw_;
      float sy = static_cast<float>(oh) / dh_;
      if (sy < s) s = sy;
      if (s <= 0.0f) s = 1.0f;
      w = static_cast<int>(dw_ * s);
      h = static_cast<int>(dh_ * s);
    }
    SDL_Rect r{(ow - w) / 2, (oh - h) / 2, w, h};
    return r;
  }

  static HostKey mapKey(SDL_Keycode k) {
    if (k == SDLK_0 || k == SDLK_KP_0) return HostKey::Num0;
    if (k >= SDLK_1 && k <= SDLK_9) return static_cast<HostKey>(static_cast<int>(HostKey::Num1) + (k - SDLK_1));
    if (k >= SDLK_KP_1 && k <= SDLK_KP_9)
      return static_cast<HostKey>(static_cast<int>(HostKey::Num1) + (k - SDLK_KP_1));
    switch (k) {
      case SDLK_SPACE: return HostKey::Space;
      case SDLK_LEFT: return HostKey::Left;
      case SDLK_RIGHT: return HostKey::Right;
      case SDLK_UP: return HostKey::Up;
      case SDLK_DOWN: return HostKey::Down;
      case SDLK_s: return HostKey::S;
      case SDLK_w: return HostKey::W;
      case SDLK_d: return HostKey::D;
      case SDLK_f: return HostKey::F;
      case SDLK_r: return HostKey::R;
      case SDLK_n: return HostKey::N;
      case SDLK_p: return HostKey::P;
      case SDLK_h: return HostKey::H;
      case SDLK_t: return HostKey::T;
      case SDLK_b: return HostKey::B;
      case SDLK_a: return HostKey::A;
      case SDLK_x: return HostKey::X;
      case SDLK_l: return HostKey::L;
      case SDLK_e: return HostKey::E;
      case SDLK_m: return HostKey::M;
      case SDLK_i: return HostKey::I;
      case SDLK_k: return HostKey::K;
      case SDLK_g: return HostKey::G;
      case SDLK_o: return HostKey::O;
      case SDLK_c: return HostKey::C;
      case SDLK_v: return HostKey::V;
      case SDLK_j: return HostKey::J;
      case SDLK_u: return HostKey::U;
      case SDLK_q: return HostKey::Q;
      case SDLK_y: return HostKey::Y;
      case SDLK_z: return HostKey::Z;
      case SDLK_F1: return HostKey::F1;
      case SDLK_F12: return HostKey::F12;
      case SDLK_ESCAPE: return HostKey::Escape;
      default: return HostKey::None;
    }
  }

  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  SDL_Texture* tex_ = nullptr;
  int dw_ = 0, dh_ = 0;
  bool native_ = false;
  bool quit_ = false;
  bool mouseDown_ = false;
  int mx_ = 0, my_ = 0;
};

}  // namespace

std::unique_ptr<IHostWindow> createHostWindow() { return std::make_unique<SdlHostWindow>(); }

void hostSleep1ms() { SDL_Delay(1); }

}  // namespace re

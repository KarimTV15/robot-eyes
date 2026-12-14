// Shared look of the robot's screens (dashboard, music, tasks, Bluetooth,
// device): colours, centred text, the "back" pill at the top and the round
// section icons. All screens draw with these so they look like one product.
#pragma once

#include <cstdint>

#include "../common/Canvas.h"
#include "../common/Types.h"
#include "Font.h"
#include "Painter.h"
#include "config.h"

namespace re {
namespace ui {

constexpr float kCx = cfg::kDisplayCenterX;
constexpr float kCy = cfg::kDisplayCenterY;

inline Color rgb8(uint8_t r, uint8_t g, uint8_t b) { return colorFrom8(r, g, b); }
inline Color colEye() { return rgb8(cfg::kEyeColorR, cfg::kEyeColorG, cfg::kEyeColorB); }
inline Color colText() { return rgb8(cfg::kTodoTextR, cfg::kTodoTextG, cfg::kTodoTextB); }
inline Color colDim() { return rgb8(cfg::kTodoDimR, cfg::kTodoDimG, cfg::kTodoDimB); }
inline Color colCard() { return rgb8(cfg::kTodoCardR, cfg::kTodoCardG, cfg::kTodoCardB); }
inline Color colCardPressed() { return rgb8(cfg::kTodoCardPressedR, cfg::kTodoCardPressedG, cfg::kTodoCardPressedB); }
inline Color colHigh() { return rgb8(cfg::kPrioHighR, cfg::kPrioHighG, cfg::kPrioHighB); }
inline Color colLow() { return rgb8(cfg::kPrioLowR, cfg::kPrioLowG, cfg::kPrioLowB); }
inline Color colOk() { return rgb8(cfg::kSyncOkR, cfg::kSyncOkG, cfg::kSyncOkB); }
inline uint16_t background565() { return packRGB565(cfg::kBackgroundR, cfg::kBackgroundG, cfg::kBackgroundB); }

void centerText(Canvas& c, const Font& f, int baseline, const char* text, Color color, uint8_t alpha = 255,
                int tracking = 0);
// Centred text shortened with an ellipsis to maxWidth.
void centerTextFit(Canvas& c, const Font& f, int baseline, const char* text, int maxWidth, Color color,
                   uint8_t alpha = 255);
void drawCheck(Painter& p, float cx, float cy, float s, float thickness, Color color, uint8_t alpha = 255);

// The sections reachable from the dashboard, in tile order.
enum class Section : uint8_t { Music = 0, Tasks, Bluetooth, Device };
constexpr int kSectionCount = 4;
const char* sectionTitle(Section s);
// Line icon of a section, centred on (cx, cy), about 2*r wide.
void drawSectionIcon(Painter& p, Section s, float cx, float cy, float r, Color color, uint8_t alpha = 255);

// Top of every section screen: a "‹ Übersicht" pill (tap = back to the
// dashboard), the section title and four dots showing which section this is.
// With a subtitle (e.g. "3 offene Aufgaben") it replaces the dots.
void drawSectionHeader(Canvas& c, Painter& p, Section s, bool backPressed, const char* subtitle = nullptr);
// True if (x, y) hits the back pill (generous touch target).
bool hitBack(int x, int y);
// Baseline of the section title; content starts below kSectionContentTop.
constexpr int kSectionTitleBaseline = 92;
constexpr int kSectionContentTop = 108;

// Round "status pill" (dot + text) centred at the given baseline.
void drawStatusPill(Canvas& c, Painter& p, int baseline, const char* text, Color dot, uint8_t dotAlpha = 255);

}  // namespace ui
}  // namespace re

// Hardware pin map for the Waveshare ESP32-S3-Touch-LCD-1.85 family.
//
// Every value below is taken from the official Waveshare sources; see
// HARDWARE_REFERENCE.md for the exact file and line each one comes from and
// for the items that are still unverified on real hardware.
//
// Two board revisions exist and they differ in the touch I2C pins:
//   ROBOT_EYES_BOARD_185   ESP32-S3-Touch-LCD-1.85   touch on its own bus (GPIO1/3)
//   ROBOT_EYES_BOARD_185C  ESP32-S3-Touch-LCD-1.85C  touch shares GPIO11/10
// Select the revision with a build flag (see platformio.ini).
#pragma once

#if !defined(ROBOT_EYES_BOARD_185) && !defined(ROBOT_EYES_BOARD_185C)
#define ROBOT_EYES_BOARD_185 1
#endif

namespace hw {

// ---- LCD: ST77916, QSPI, 360x360 ---------------------------------------
constexpr int kLcdCs = 21;
constexpr int kLcdSck = 40;
constexpr int kLcdD0 = 46;
constexpr int kLcdD1 = 45;
constexpr int kLcdD2 = 42;
constexpr int kLcdD3 = 41;
constexpr int kLcdTe = 18;          // tearing effect, not used yet
constexpr int kLcdRstExio = 2;      // reset is on TCA9554 EXIO2, not a GPIO
// Waveshare demos use 80 MHz; Arduino_GFX defaults to 40 MHz. Start at 40.
constexpr long kLcdSpiHz = 40000000L;

// ---- Backlight -----------------------------------------------------------
constexpr int kBacklightPin = 5;
constexpr int kBacklightPwmHz = 5000;     // ESP-IDF demo: 5 kHz, 13 bit
// 10 bit, not 13: verified on a 1.85C board (2026-12-14), Arduino core 4.0's
// LEDC timer cannot reach 5 kHz at 13 bit ("ledc setup failed").
constexpr int kBacklightPwmBits = 10;

// ---- Shared I2C bus (TCA9554, RTC, IMU) ----------------------------------
constexpr int kI2cSda = 11;
constexpr int kI2cScl = 10;
constexpr long kI2cHz = 400000L;
constexpr int kTca9554Addr = 0x20;

// ---- Touch: CST816, I2C address 0x15 --------------------------------------
constexpr int kTouchAddr = 0x15;
constexpr int kTouchInt = 4;
constexpr int kTouchRstExio = 1;    // reset is on TCA9554 EXIO1
constexpr long kTouchI2cHz = 400000L;
#if defined(ROBOT_EYES_BOARD_185C)
constexpr int kTouchSda = 11;       // shared with the main bus
constexpr int kTouchScl = 10;
constexpr bool kTouchSharesMainBus = true;
#else
constexpr int kTouchSda = 1;        // separate bus on the 1.85
constexpr int kTouchScl = 3;
constexpr bool kTouchSharesMainBus = false;
#endif

// Raw touch range reported by the CST816 on this panel.
constexpr int kTouchRawWidth = 360;
constexpr int kTouchRawHeight = 360;

}  // namespace hw

#pragma once

#include <Adafruit_SH110X.h>
#include "HeartRhythm.h"

class OledDisplay {
 public:
  void begin();
  void record(float pulseShape, bool peak);
  void clearTrace();
  void update(const RhythmFrame &rhythm, float rmssd, bool contact);
  void printStatus(Print &out) const;

 private:
  static constexpr uint8_t WIDTH = 128;
  static constexpr uint8_t HEIGHT = 64;
  static constexpr uint8_t PAGES = HEIGHT / 8;
  static constexpr uint16_t FRAME_PERIOD_MS = 80;
  static constexpr uint8_t TRACE_GAP = 0xFF;

  void drawFrame(const RhythmFrame &rhythm, float rmssd, bool contact);
  bool sendPage(uint8_t page);

  TwoWire *bus = nullptr;
  Adafruit_SH1106G *screen = nullptr;
  uint8_t address = 0;
  bool reversedPins = false;
  uint8_t nextPage = PAGES;
  uint32_t lastFrameAt = 0;
  uint32_t sentFrames = 0;
  uint32_t failedFrames = 0;

  // Bits 0-6 enthalten die Y-Koordinate, Bit 7 markiert einen Pulsgipfel.
  uint8_t history[WIDTH] = {};
  uint8_t writeIndex = 0;
  uint8_t pointCount = 0;
};

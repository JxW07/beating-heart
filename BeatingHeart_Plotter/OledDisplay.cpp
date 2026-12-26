#include "OledDisplay.h"

#include <Fonts/FreeSansBold18pt7b.h>
#include <math.h>

namespace {
TwoWire d0DataBus(D0, D1);
TwoWire d1DataBus(D1, D0);

uint8_t findOledAddress(TwoWire &bus) {
  bus.begin();
  uint8_t found = 0;
  for (uint8_t address = 0x3C; address <= 0x3D; ++address) {
    bus.beginTransmission(address);
    bus.write(0x00);  // SH1106: Kommando folgt.
    bus.write(0xAE);  // Display aus, bis die Initialisierung fertig ist.
    if (bus.endTransmission() == 0) {
      found = address;
      break;
    }
  }
  bus.end();  // Die Displaybibliothek startet den ausgewaehlten Bus erneut.
  return found;
}
}  // namespace

void OledDisplay::begin() {
  bus = &d0DataBus;
  address = findOledAddress(*bus);
  if (!address) {
    bus = &d1DataBus;
    address = findOledAddress(*bus);
    reversedPins = true;
  }
  if (!address) {
    return;
  }

  static Adafruit_SH1106G display(WIDTH, HEIGHT, bus);
  if (!display.begin(address, false)) {
    return;
  }
  screen = &display;
  screen->setContrast(0x9F);
  bus->setClock(400000);
}

void OledDisplay::record(float pulseShape, bool peak) {
  uint8_t point = TRACE_GAP;
  if (isfinite(pulseShape)) {
    const uint8_t y = static_cast<uint8_t>(lroundf(52.0f - (pulseShape + 45.0f) * (9.0f / 35.0f)));
    point = peak ? y | 0x80 : y;
  }
  history[writeIndex] = point;
  writeIndex = (writeIndex + 1) % WIDTH;
  if (pointCount < WIDTH) {
    ++pointCount;
  }
}

void OledDisplay::clearTrace() {
  pointCount = 0;
}

void OledDisplay::drawFrame(const RhythmFrame &rhythm, float rmssd, bool contact) {
  screen->clearDisplay();
  screen->setTextColor(SH110X_WHITE);
  screen->setTextWrap(false);

  screen->setFont(&FreeSansBold18pt7b);
  screen->setCursor(1, 29);
  if (rhythm.mode == RhythmMode::Idle || rhythm.mode == RhythmMode::Waiting) {
    screen->print(F("--"));
  } else {
    screen->print(lroundf(rhythm.bpm));
  }

  screen->setFont(nullptr);
  screen->setCursor(65, 21);
  screen->print(F("BPM"));
  screen->setCursor(62, 7);
  switch (rhythm.mode) {
    case RhythmMode::Idle: break;
    case RhythmMode::Waiting: screen->print(F("WAIT")); break;
    case RhythmMode::Live: screen->print(F("LIVE")); break;
    case RhythmMode::Hold: screen->print(F("HOLD")); break;
  }

  screen->drawFastVLine(87, 4, 24, SH110X_WHITE);
  screen->setCursor(92, 4);
  screen->print(F("HRV ms"));
  screen->setTextSize(2);
  screen->setCursor(92, 15);
  if ((rhythm.mode == RhythmMode::Live || rhythm.mode == RhythmMode::Hold) && isfinite(rmssd)) {
    screen->print(lroundf(rmssd));
  } else {
    screen->print(F("--"));
  }
  screen->setTextSize(1);
  screen->drawFastHLine(0, 35, WIDTH, SH110X_WHITE);

  if (!contact || pointCount < 2) {
    screen->setCursor(contact ? 7 : 22, 48);
    screen->print(contact ? F("Finger ruhig halten") : F("Finger auflegen"));
    return;
  }

  for (uint8_t x = 1; x < WIDTH; x += 4) {
    screen->drawPixel(x, 52, SH110X_WHITE);
  }

  uint8_t index = (writeIndex + WIDTH - pointCount) % WIDTH;
  uint8_t previousY = TRACE_GAP;
  for (uint8_t x = WIDTH - pointCount; x < WIDTH; ++x) {
    const uint8_t point = history[index];
    index = (index + 1) % WIDTH;
    if (point == TRACE_GAP) {
      previousY = TRACE_GAP;
      continue;
    }
    const uint8_t y = point & 0x7F;
    if (previousY != TRACE_GAP) {
      screen->drawLine(x - 1, previousY, x, y, SH110X_WHITE);
    }
    if (point & 0x80) {
      screen->drawPixel(x, y - 2, SH110X_WHITE);
    }
    previousY = y;
  }
}

bool OledDisplay::sendPage(uint8_t page) {
  // Der sichtbare Bereich des SH1106 beginnt bei RAM-Spalte 2.
  bus->beginTransmission(address);
  bus->write(0x00);
  bus->write(0xB0 | page);
  bus->write(0x10);
  bus->write(0x02);
  if (bus->endTransmission() != 0) {
    return false;
  }
  bus->beginTransmission(address);
  bus->write(0x40);
  bus->write(screen->getBuffer() + page * WIDTH, WIDTH);
  return bus->endTransmission() == 0;
}

void OledDisplay::update(const RhythmFrame &rhythm, float rmssd, bool contact) {
  if (!screen) {
    return;
  }

  const uint32_t now = millis();
  if (nextPage == PAGES) {
    if (sentFrames + failedFrames > 0 && now - lastFrameAt < FRAME_PERIOD_MS) {
      return;
    }
    lastFrameAt = now;
    drawFrame(rhythm, rmssd, contact);
    nextPage = 0;
  }

  // Immer nur acht Pixelzeilen schicken. Dazwischen wird der Pulssensor gelesen.
  if (!sendPage(nextPage)) {
    ++failedFrames;
    nextPage = PAGES;
  } else if (++nextPage == PAGES) {
    ++sentFrames;
  }
}

void OledDisplay::printStatus(Print &out) const {
  out.print(F("OLED "));
  if (!screen) {
    out.println(address ? F("Initialisierung fehlgeschlagen") : F("kein I2C-Geraet an D0 und D1"));
    return;
  }
  out.print(F("SH1106 0x"));
  out.print(address, HEX);
  out.print(reversedPins ? F(" SDA D1 SCL D0") : F(" SDA D0 SCL D1"));
  out.print(F(" Bilder "));
  out.print(sentFrames);
  out.print(F(" Fehler "));
  out.println(failedFrames);
}

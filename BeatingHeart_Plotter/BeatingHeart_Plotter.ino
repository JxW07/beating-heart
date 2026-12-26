// Beating Heart: Pulsmessung, Plotter und herzschlagsynchrone LED-Ringe.
#include <Wire.h>
#include <MAX30105.h>  // SparkFun verwendet diesen Namen auch fuer den MAX30102.
#include <Adafruit_NeoPixel.h>
#include <math.h>
#include "HeartRhythm.h"
#include "OledDisplay.h"
#include "PulsePeakDetector.h"

constexpr uint16_t SAMPLE_RATE = 100;
constexpr uint8_t SAMPLES_PER_POINT = 4;
constexpr uint16_t MAX_PEAK_DISTANCE = 175;  // 1750 ms bei 100 Hz
constexpr uint16_t START_SETTLE_SAMPLES = SAMPLE_RATE;
constexpr uint16_t MOTION_SETTLE_SAMPLES = 10;  // 100 ms bei 100 Hz
constexpr uint8_t CONTACT_CONFIRM_SAMPLES = 8;   // 80 ms bei 100 Hz
constexpr uint8_t CONTACT_RELEASE_SAMPLES = 25; // 250 ms bei 100 Hz
constexpr uint32_t SENSOR_TIMEOUT_MS = 250;
constexpr uint32_t METRIC_RETENTION_MS = 6000;
constexpr uint8_t BPM_INTERVALS = 5;
constexpr uint8_t HRV_MIN_INTERVALS = 20;
constexpr uint8_t HRV_WINDOW = 30;
constexpr uint8_t RING_COUNT = 3;
constexpr uint8_t LEDS_PER_RING = 8;
constexpr uint8_t LED_BRIGHTNESS = 255;  // Volle Ansteuerung an der Schlagspitze.
constexpr uint8_t LED_IDLE_RED = 46;     // Weiterhin ca. 18 % Rot in Ruhe.
constexpr uint16_t FRAME_MS = 12;
constexpr uint16_t IDLE_FRAME_MS = 40;
constexpr uint32_t IDLE_ROTATION_MS = 16000;
constexpr float IDLE_RED_VARIATION = 4.0f;

struct RingLight {
  uint8_t delayMs;
  float gain;
  float startAngle;
  float twistAngle;
};

// Datenkette von D6 aus als unten, Mitte, oben angenommen.
constexpr RingLight RING_LIGHTS[RING_COUNT] = {
    {0, 0.82f, -0.62f, 1.12f},
    {12, 1.0f, -0.18f, 0.86f},
    {28, 0.66f, 0.66f, -0.94f},
};
constexpr float DIAGONAL = 0.70710678f;
constexpr float PIXEL_COS[LEDS_PER_RING] = {1, DIAGONAL, 0, -DIAGONAL, -1, -DIAGONAL, 0, DIAGONAL};
constexpr float PIXEL_SIN[LEDS_PER_RING] = {0, DIAGONAL, 1, DIAGONAL, 0, -DIAGONAL, -1, -DIAGONAL};

Adafruit_NeoPixel rings(RING_COUNT * LEDS_PER_RING, D6, NEO_GRB + NEO_KHZ800);
uint32_t lightStartedAt = 0;
uint32_t lastFrameAt = 0;
uint16_t lightDurationMs = 320;
bool lightActive = false;
bool ringsEnabled = true;

MAX30105 sensor;
OledDisplay oled;
HeartRhythm rhythm;
PulsePeakDetector peakDetector(SAMPLE_RATE);
RhythmFrame rhythmFrame{0, RhythmMode::Idle, false};
uint32_t sampleIndex = 0;
uint32_t lastPeakIndex = 0;
float lastPeakOffset = 0;
bool havePeak = false;
bool tracking = false;
bool fingerPresent = false;
uint8_t contactSamples = 0;
uint32_t lastSampleAt = 0;
uint32_t lastReliablePeakAt = 0;
uint16_t settleRemaining = START_SETTLE_SAMPLES;

float lastIR = 0;
float baseline = 0;
float filtered = 0;
float envelope = 0;
float lastPlotValue = NAN;
float peakPlotValue = NAN;

struct PulseInterval {
  float ms;
  bool joinsPrevious;
};

PulseInterval intervals[HRV_WINDOW];
uint8_t intervalCount = 0;
uint8_t nextInterval = 0;
bool continueIntervalChain = false;
float deferredIntervalMs = 0;
float bpm = NAN;
float rmssd = NAN;
bool peakInPlotPoint = false;

void startLightBeat(float lightBpm) {
  lightStartedAt = millis();
  // Bei hoeherer Pulsfrequenz kuerzer ausklingen, mit Ruhe vor dem naechsten Schlag.
  lightDurationMs = static_cast<uint16_t>(constrain(27000.0f / lightBpm, 155.0f, 390.0f));
  lightActive = ringsEnabled;
}

void readSerialCommand() {
  // Im Plotter 0 oder 1 senden, um die Messung ohne und mit LEDs zu vergleichen.
  while (Serial.available()) {
    switch (Serial.read()) {
      case '0':
        ringsEnabled = false;
        lightActive = false;
        rings.clear();
        rings.show();
        break;
      case '1':
        ringsEnabled = true;
        break;
      case 'd':
        oled.printStatus(Serial);
        break;
    }
  }
}

float smoothRamp(float progress) {
  return progress * progress * (3.0f - 2.0f * progress);
}

float contractionGlow(int32_t elapsed, uint16_t duration) {
  if (elapsed < 0 || elapsed >= duration) {
    return 0;
  }
  float phase = static_cast<float>(elapsed) / duration;
  if (phase < 0.16f) {
    return smoothRamp(phase / 0.16f);
  }
  if (phase < 0.25f) {
    return 1.0f;
  }
  // Beim Entspannen kurz langsamer abdunkeln, ohne einen zweiten Impuls.
  if (phase < 0.58f) {
    return 1.0f - 0.70f * smoothRamp((phase - 0.25f) / 0.33f);
  }
  return 0.30f * (1.0f - smoothRamp((phase - 0.58f) / 0.42f));
}

void updateRings() {
  const uint32_t now = millis();
  if (!ringsEnabled || now - lastFrameAt < (lightActive ? FRAME_MS : IDLE_FRAME_MS)) {
    return;
  }
  lastFrameAt = now;
  const uint32_t endMs = lightDurationMs + RING_LIGHTS[RING_COUNT - 1].delayMs;
  const uint32_t elapsed = lightActive ? min(now - lightStartedAt, endMs) : endMs;
  lightActive = elapsed < endMs;

  // Ein langsamer, schwacher Helligkeitsverlauf ohne Pulsieren der Gesamthelligkeit.
  const float idleAngle = 6.2831853f * (now % IDLE_ROTATION_MS) / IDLE_ROTATION_MS;
  const float idleCos = cosf(idleAngle);
  const float idleSin = sinf(idleAngle);

  for (uint8_t ring = 0; ring < RING_COUNT; ++ring) {
    const RingLight &light = RING_LIGHTS[ring];
    const int32_t ringTime = static_cast<int32_t>(elapsed) - light.delayMs;
    const float phase = constrain(static_cast<float>(ringTime) / lightDurationMs, 0.0f, 1.0f);
    const float contraction = contractionGlow(ringTime, lightDurationMs);
    const float glow = light.gain * contraction;
    // An der Schlagspitze bleibt fast reines Rot, an den Flanken etwas Waerme.
    const float tint = 1.0f - 0.92f * smoothRamp(constrain((contraction - 0.38f) / 0.55f, 0.0f, 1.0f));
    // Gegenlaeufige Drehung an Spitze und Basis, dann weich zurueck in die Ruhelage.
    const float twist = phase < 0.40f
        ? smoothRamp(phase / 0.40f)
        : 1.0f - smoothRamp((phase - 0.40f) / 0.60f);
    const float angle = light.startAngle + light.twistAngle * twist;
    const float cosAngle = glow > 0 ? cosf(angle) : 0;
    const float sinAngle = glow > 0 ? sinf(angle) : 0;

    for (uint8_t pixel = 0; pixel < LEDS_PER_RING; ++pixel) {
      const float idleRed = LED_IDLE_RED + IDLE_RED_VARIATION *
          (PIXEL_COS[pixel] * idleCos + PIXEL_SIN[pixel] * idleSin);
      const float focus = constrain(
          0.5f + 0.5f * (PIXEL_COS[pixel] * cosAngle + PIXEL_SIN[pixel] * sinAngle), 0.0f, 1.0f);
      const float highlight = focus * focus;
      const float redGlow = glow * (0.70f + 0.30f * highlight);
      const float warmth = highlight * glow * glow;
      const uint8_t red = static_cast<uint8_t>(idleRed + (255 - idleRed) * redGlow + 0.5f);
      const uint8_t green = uint8_t((3 * glow + 47 * warmth) * tint);
      const uint8_t blue = uint8_t(10 * glow * (1.0f - warmth) * tint);
      rings.setPixelColor(ring * LEDS_PER_RING + pixel, red, green, blue);
    }
  }
  rings.show();
}

void clearIntervals() {
  intervalCount = 0;
  nextInterval = 0;
  continueIntervalChain = false;
  deferredIntervalMs = 0;
  bpm = NAN;
  rmssd = NAN;
}

const PulseInterval &recentInterval(uint8_t age) {
  return intervals[(nextInterval + HRV_WINDOW - 1 - age) % HRV_WINDOW];
}

void addInterval(float intervalMs) {
  if (intervalCount >= 3) {
    const float previousMs = recentInterval(0).ms;
    const bool unusuallyLong = intervalMs > 1.65f * previousMs;
    const bool unusuallyShort = intervalMs < 0.62f * previousMs;
    const bool repeated = deferredIntervalMs > 0 &&
        fabsf(intervalMs - deferredIntervalMs) < 0.15f * deferredIntervalMs;
    if ((unusuallyLong || unusuallyShort) && !repeated) {
      deferredIntervalMs = intervalMs;
      continueIntervalChain = false;
      return;
    }
  }
  deferredIntervalMs = 0;

  intervals[nextInterval] = {intervalMs, continueIntervalChain};
  continueIntervalChain = true;
  nextInterval = (nextInterval + 1) % HRV_WINDOW;
  if (intervalCount < HRV_WINDOW) {
    ++intervalCount;
  }

  uint8_t bpmCount = min(intervalCount, BPM_INTERVALS);
  float totalMs = 0;
  for (uint8_t age = 0; age < bpmCount; ++age) {
    totalMs += recentInterval(age).ms;
  }
  bpm = 60000.0f * bpmCount / totalMs;

  if (intervalCount >= HRV_MIN_INTERVALS) {
    float squaredDifferences = 0;
    uint8_t pairCount = 0;
    for (uint8_t age = 1; age < intervalCount; ++age) {
      const PulseInterval &newer = recentInterval(age - 1);
      // Ein fehlender Schlag darf keine kuenstliche Differenz im RMSSD erzeugen.
      if (newer.joinsPrevious) {
        const float difference = newer.ms - recentInterval(age).ms;
        squaredDifferences += difference * difference;
        ++pairCount;
      }
    }
    rmssd = pairCount >= HRV_MIN_INTERVALS - 1 ? sqrtf(squaredDifferences / pairCount) : NAN;
  }
}

void acceptPeak(const PeakSample &peak) {
  const uint32_t distance = peak.index - lastPeakIndex;
  if (havePeak && distance <= MAX_PEAK_DISTANCE) {
    addInterval((distance + peak.offset - lastPeakOffset) * (1000.0f / SAMPLE_RATE));
  } else {
    continueIntervalChain = false;
    deferredIntervalMs = 0;
  }
  if (intervalCount >= 2) {
    lastReliablePeakAt = millis();
    rhythm.observe(lastReliablePeakAt, bpm);
  }
  lastPeakIndex = peak.index;
  lastPeakOffset = peak.offset;
  havePeak = true;
  peakInPlotPoint = true;
  peakPlotValue = lastPlotValue;
}

void pausePeakDetection(uint16_t samples) {
  settleRemaining = samples;
  peakDetector.reset();
  havePeak = false;
  continueIntervalChain = false;
  deferredIntervalMs = 0;
}

float readPulseShape(float ir) {
  const bool wasTracking = tracking;
  const float step = ir - lastIR;
  tracking = ir > 5000 && ir < 260000;
  lastIR = ir;

  if (!tracking) {
    if (wasTracking) {
      pausePeakDetection(MOTION_SETTLE_SAMPLES);
    }
    return fingerPresent ? lastPlotValue : NAN;
  }
  if (!wasTracking) {
    if (!fingerPresent) {
      filtered = 0;
      envelope = 0;
      lastPlotValue = NAN;
    }
    baseline = ir + filtered;
    pausePeakDetection(fingerPresent ? MOTION_SETTLE_SAMPLES : START_SETTLE_SAMPLES);
  } else if (fabsf(step) > fmaxf(1000.0f, 0.025f * baseline)) {
    // Einen abrupten Wechsel der Grundhelligkeit abziehen, ohne die Welle zu nullen.
    baseline += step;
    pausePeakDetection(MOTION_SETTLE_SAMPLES);
  }

  baseline += 0.0127f * (ir - baseline);
  filtered += 0.14f * (baseline - ir - filtered);
  envelope = fmaxf(fabsf(filtered), 0.994f * envelope);

  if (settleRemaining > 0) {
    --settleRemaining;
    return lastPlotValue;
  }

  const PeakSample sample = peakDetector.push(filtered, sampleIndex, bpm);
  if (isfinite(sample.signal)) {
    lastPlotValue = -45.0f + 35.0f *
        constrain(sample.signal / fmaxf(12.0f, envelope), -1.0f, 1.0f);
    if (sample.peak) {
      acceptPeak(sample);
    }
  }
  return lastPlotValue;
}

void updateFingerContact() {
  if (tracking == fingerPresent) {
    contactSamples = 0;
    return;
  }
  const uint8_t samplesNeeded = fingerPresent ? CONTACT_RELEASE_SAMPLES : CONTACT_CONFIRM_SAMPLES;
  if (++contactSamples >= samplesNeeded) {
    fingerPresent = tracking;
    contactSamples = 0;
    if (!fingerPresent) {
      clearIntervals();
      oled.clearTrace();
    }
  }
}

void printPlotPoint(float pulseShape) {
  Serial.print("Pulswelle:");
  Serial.print(pulseShape, 1);
  Serial.print("\tPeak:");
  Serial.print(peakInPlotPoint ? -5 : -90);
  Serial.print("\tPuls_BPM:");
  const bool hasPulse = rhythmFrame.mode == RhythmMode::Live || rhythmFrame.mode == RhythmMode::Hold;
  Serial.print(hasPulse ? rhythmFrame.bpm : NAN, 1);
  Serial.print("\tHRV_RMSSD_ms:");
  Serial.print(hasPulse ? rmssd : NAN, 1);
  Serial.print("\tLetzter_Puls_BPM:");
  Serial.println(rhythmFrame.mode == RhythmMode::Hold ? rhythmFrame.bpm : NAN, 1);
}

void setup() {
  Serial.begin(115200);
  rings.begin();
  rings.setBrightness(LED_BRIGHTNESS);
  rings.fill(rings.Color(LED_IDLE_RED, 0, 0));
  rings.show();

  while (!sensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("MAX30102 fehlt. Bitte Stromversorgung, SDA und SCL pruefen.");
    const uint32_t retryStartedAt = millis();
    while (millis() - retryStartedAt < 1000) {
      readSerialCommand();
      updateRings();
      delay(4);
    }
  }

  // Rot + IR, 100 Messungen/s fuer die Peak-Zeitpunkte, 25 Plot-Punkte/s.
  sensor.setup(0x24, 1, 2, SAMPLE_RATE, 411, 8192);
  oled.begin();
}

void loop() {
  readSerialCommand();
  sensor.check();
  while (sensor.available()) {
    float ir = sensor.getFIFOIR();
    sensor.nextSample();
    ++sampleIndex;
    lastSampleAt = millis();
    float pulseShape = readPulseShape(ir);

    updateFingerContact();

    if (sampleIndex % SAMPLES_PER_POINT == 0) {
      const float plotValue = fingerPresent ? (peakInPlotPoint ? peakPlotValue : pulseShape) : NAN;
      if (fingerPresent) {
        oled.record(plotValue, peakInPlotPoint);
      }
      if (Serial) {
        printPlotPoint(plotValue);
      }
      peakInPlotPoint = false;
    }
  }
  const uint32_t now = millis();
  if (fingerPresent && now - lastSampleAt >= SENSOR_TIMEOUT_MS) {
    fingerPresent = false;
    contactSamples = 0;
    tracking = false;
    clearIntervals();
    oled.clearTrace();
  }
  if (intervalCount >= 2 && now - lastReliablePeakAt >= METRIC_RETENTION_MS) {
    clearIntervals();
    havePeak = false;
  }

  rhythmFrame = rhythm.update(now, fingerPresent, tracking && havePeak && intervalCount >= 2);
  if (rhythmFrame.beat) {
    startLightBeat(rhythmFrame.bpm);
  }
  updateRings();
  oled.update(rhythmFrame, rmssd, fingerPresent);
  delay(2);
}

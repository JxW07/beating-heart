#pragma once

#include <math.h>
#include <stdint.h>

struct PeakSample {
  float signal = NAN;
  uint32_t index = 0;
  float offset = 0;
  bool peak = false;
};

class PulsePeakDetector {
 public:
  explicit PulsePeakDetector(uint16_t sampleRate) : sampleRate(sampleRate) {}

  void reset() {
    cursor = 0;
    count = 0;
    valley = INFINITY;
    typicalRise = 0;
    followingRise = false;
    havePeak = false;
  }

  PeakSample push(float value, uint32_t index, float bpm) {
    if (count == 0) {
      recentHigh = recentLow = value;
    } else {
      // Die lokale Spanne vergisst alte Bewegungsausschlaege auch ganz ohne erkannte Peaks.
      recentHigh = fmaxf(value, recentHigh + 0.035f * (value - recentHigh));
      recentLow = fminf(value, recentLow + 0.035f * (value - recentLow));
    }
    samples[cursor] = {value, index, 0, false};
    trackPeak(value, index, bpm);

    cursor = (cursor + 1) % WINDOW;
    if (count < WINDOW) {
      ++count;
    }
    // Die Kurve um dieselbe Zeit verzoegern, die wir zum Bestaetigen eines Gipfels haben.
    return count == WINDOW ? samples[cursor] : PeakSample{};
  }

 private:
  static constexpr uint8_t LOOK = 12;
  static constexpr uint8_t WINDOW = LOOK + 1;

  void trackPeak(float value, uint32_t index, float bpm) {
    const float period = isfinite(bpm) && bpm > 0 ? (60.0f * sampleRate) / bpm : 0;
    const uint32_t distance = index - lastPeak;
    if (!followingRise) {
      valley = isfinite(valley) ? fminf(value, valley + 0.025f * (value - valley)) : value;
      const float minimumDistance = fmaxf(0.30f * sampleRate, fminf(0.52f * period, 0.45f * sampleRate));
      const bool early = havePeak && period > 0 && distance < 0.77f * period;
      const float localRise = fminf(typicalRise, 1.5f * (recentHigh - recentLow));
      const float requiredRise = fmaxf(5.0f, (early ? 0.48f : 0.20f) * localRise);
      if ((!havePeak || distance >= minimumDistance) && value - valley >= requiredRise) {
        followingRise = true;
        riseStartedAt = index;
        summit = value;
        summitAt = index;
      }
      return;
    }

    const float maximumRiseTime = period > 0
        ? fminf(0.48f * sampleRate, fmaxf(0.24f * sampleRate, 0.55f * period))
        : 0.40f * sampleRate;
    if (index - riseStartedAt > maximumRiseTime) {
      followingRise = false;
      valley = value;
      return;
    }

    if (value >= summit) {
      summit = value;
      summitAt = index;
      return;
    }

    const float rise = summit - valley;
    const float fall = summit - value;
    const uint32_t age = index - summitAt;
    if (fall >= fmaxf(0.45f, 0.05f * rise) || (age >= LOOK && fall >= 0.15f)) {
      confirmPeak(index, rise);
      followingRise = false;
      valley = value;
    } else if (age >= LOOK) {
      // Bei einem flachen Gipfel ist auch der letzte Punkt auf dem Plateau brauchbar.
      summit = value;
      summitAt = index;
    }
  }

  void confirmPeak(uint32_t index, float rise) {
    const uint8_t age = static_cast<uint8_t>(index - summitAt);
    const uint8_t position = (cursor + WINDOW - age) % WINDOW;
    PeakSample &peak = samples[position];
    if (age < LOOK && count > age) {
      const float before = samples[(position + WINDOW - 1) % WINDOW].signal;
      const float after = samples[(position + 1) % WINDOW].signal;
      const float curvature = before - 2 * peak.signal + after;
      if (curvature < 0 && before <= peak.signal && after <= peak.signal) {
        peak.offset = 0.5f * (before - after) / curvature;
      }
    }
    peak.peak = true;
    lastPeak = summitAt;
    havePeak = true;
    const float limitedRise = fminf(rise, 1.6f * typicalRise);
    typicalRise = typicalRise > 0 ? 0.76f * typicalRise + 0.24f * limitedRise : rise;
  }

  const uint16_t sampleRate;
  PeakSample samples[WINDOW];
  float valley = INFINITY;
  float recentHigh = 0;
  float recentLow = 0;
  float typicalRise = 0;
  float summit = 0;
  uint32_t riseStartedAt = 0;
  uint32_t summitAt = 0;
  uint32_t lastPeak = 0;
  uint8_t cursor = 0;
  uint8_t count = 0;
  bool followingRise = false;
  bool havePeak = false;
};

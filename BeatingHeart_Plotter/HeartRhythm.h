#pragma once

#include <stdint.h>

enum class RhythmMode { Idle, Waiting, Live, Hold };

struct RhythmFrame {
  float bpm;
  RhythmMode mode;
  bool beat;
};

class HeartRhythm {
 public:
  // Nur nach bestaetigten Sensorintervallen aufrufen.
  void observe(uint32_t now, float bpm) {
    measuredBpm = bpm;
    measuredAt = now;
    newMeasurement = true;
  }

  RhythmFrame update(uint32_t now, bool fingerPresent, bool signalReady) {
    if (!fingerPresent) {
      reset();
      return {0, RhythmMode::Idle, false};
    }
    if (measuredBpm <= 0) {
      return {0, RhythmMode::Waiting, false};
    }

    const uint32_t measurementAge = now - measuredAt;
    const uint32_t period = static_cast<uint32_t>(60000.0f / measuredBpm + 0.5f);
    if (measurementAge >= period * 2 || measurementAge >= MAX_HOLD_MS) {
      reset();
      return {0, RhythmMode::Waiting, false};
    }
    const bool live = signalReady && measurementAge < period + PEAK_GRACE_MS;
    const RhythmMode mode = live ? RhythmMode::Live : RhythmMode::Hold;

    const uint32_t sinceBeat = now - lastBeatAt;
    // Beim Wiedereinstieg keinen Lichtimpuls direkt nach einem Ersatzschlag ausloesen.
    const bool syncedBeat = live && newMeasurement && (!started || sinceBeat >= period * 3 / 5);
    const uint32_t deadline = period + (live ? PEAK_GRACE_MS : 0);
    const bool bridgedBeat = started && !bridged && !newMeasurement && sinceBeat >= deadline;
    if (live && newMeasurement) {
      bridged = false;
    } else if (bridgedBeat) {
      bridged = true;
    }
    newMeasurement = false;
    const bool beat = syncedBeat || bridgedBeat;
    if (beat) {
      lastBeatAt = now;
      started = true;
    }
    return {measuredBpm, mode, beat};
  }

 private:
  static constexpr uint32_t PEAK_GRACE_MS = 80;
  static constexpr uint32_t MAX_HOLD_MS = 2500;

  void reset() {
    measuredBpm = 0;
    newMeasurement = false;
    started = false;
    bridged = false;
  }

  float measuredBpm = 0;
  uint32_t measuredAt = 0;
  uint32_t lastBeatAt = 0;
  bool newMeasurement = false;
  bool started = false;
  bool bridged = false;
};

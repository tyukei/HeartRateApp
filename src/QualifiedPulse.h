#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class QualifiedPulse {
 public:
  enum class Kind { None, Missing, Valid };
  struct Reading {
    Kind kind;
    int bpm = 0;
    uint32_t beatAt = 0;
    const char* decision = nullptr;
  };

  QualifiedPulse(int minAmplitude, int maxAmplitude)
      : minAmplitude_(minAmplitude), maxAmplitude_(maxAmplitude) {}

  Reading update(int raw, uint32_t now) {
    if (raw <= 0 || raw >= 4095) {
      haveSample_ = false;
      return {Kind::Missing, 0, 0, "adc-rail"};
    }
    const bool sampleGap = haveSample_ && now - lastSample_ > 150;
    const bool signalJump = haveSample_ && std::abs(raw - lastRaw_) > maxAmplitude_;
    const bool interrupted = sampleGap || signalJump;
    if (!haveSample_ || interrupted) {
      startWindow(now);
      clearBeats();
      usable_ = false;
      smooth_ = raw;
    } else {
      smooth_ = (smooth_ + raw) / 2;
    }
    haveSample_ = true;
    lastSample_ = now;
    lastRaw_ = raw;
    min_ = std::min(min_, smooth_);
    max_ = std::max(max_, smooth_);
    count_++;
    if (now - windowAt_ >= 2000) {
      const float amplitude = max_ - min_;
      const bool enoughSamples = count_ >= 50;
      usable_ = enoughSamples && amplitude >= minAmplitude_ && amplitude <= maxAmplitude_;
      high_ = min_ + amplitude * 0.7f;
      low_ = min_ + amplitude * 0.5f;
      startWindow(now);
      if (!usable_) return missing(enoughSamples ? "amplitude" : "sample-count");
    }
    if (interrupted) return {Kind::Missing, 0, 0, sampleGap ? "sample-gap" : "signal-jump"};
    if (!usable_) return {Kind::None};

    if (pending_) {
      const uint32_t width = now - edgeAt_;
      if (width > 1000) return missing("pulse-width");
      if (smooth_ > edgeLow_) return {Kind::None};
      pending_ = false;
      below_ = true;
      if (width < 40) return missing("pulse-width");
      const uint32_t interval = completed_ ? edgeAt_ - completedAt_ : 0;
      completedAt_ = edgeAt_;
      completed_ = true;
      if (!interval) return {Kind::None, 0, 0, "waiting-for-interval"};
      if (interval < 300 || interval > 2000) {
        interval_ = 0;
        return {Kind::Missing, 0, 0, "interval-range"};
      }
      const auto previous = interval_;
      interval_ = interval;
      if (!previous) return {Kind::None, 0, 0, "waiting-for-second-interval"};
      if (std::abs(static_cast<int>(interval) - static_cast<int>(previous)) >
          std::max(60.0f, interval * 0.15f)) {
        return {Kind::None, 0, 0, "interval-inconsistent"};
      }
      return {Kind::Valid, static_cast<int>(std::lround(60000.0 / interval)), edgeAt_, "accepted"};
    }

    if (completed_ && now - completedAt_ > 2000) return missing("no-completed-pulse");
    if (smooth_ <= low_) below_ = true;
    if (below_ && smooth_ >= high_) {
      // Certify the interval only after the wave returns below this threshold.
      edgeAt_ = now;
      edgeLow_ = low_;
      pending_ = true;
      below_ = false;
    }
    return {Kind::None};
  }

 private:
  void startWindow(uint32_t now) {
    windowAt_ = now;
    count_ = 0;
    min_ = INFINITY;
    max_ = -INFINITY;
  }
  void clearBeats() {
    below_ = pending_ = completed_ = false;
    interval_ = 0;
  }
  Reading missing(const char* decision) {
    clearBeats();
    return {Kind::Missing, 0, 0, decision};
  }

  int minAmplitude_, maxAmplitude_, lastRaw_ = 0, count_ = 0;
  bool haveSample_ = false, usable_ = false, below_ = false, pending_ = false, completed_ = false;
  uint32_t lastSample_ = 0, windowAt_ = 0, edgeAt_ = 0, completedAt_ = 0, interval_ = 0;
  float smooth_ = 0, min_ = 0, max_ = 0, high_ = 0, low_ = 0, edgeLow_ = 0;
};

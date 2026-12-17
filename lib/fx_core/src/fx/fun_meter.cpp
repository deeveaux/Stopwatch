#include "fx/fun_meter.h"

#include <cmath>

namespace fx {

FunMeter::FunMeter() { reset(); }

void FunMeter::reset() { start(Mode::AverageMax); }

void FunMeter::nextMode() {
  switch (mode_) {
    case Mode::AverageMax: start(Mode::RealTime); break;
    case Mode::RealTime: start(Mode::RecordPeak); break;
    case Mode::RecordPeak: start(Mode::AverageMax); break;
  }
}

void FunMeter::start(Mode mode) {
  mode_ = mode;
  value_ = 0.0f;
  for (float& slot : history_) slot = 0.0f;
  oldest_ = 0;
  sum_ = 0.0;
  fill_ = partial_ = 0.0f;

  // Live readings take about 300 ms to reach 99% of a step, with a small
  // swing past it. Critical damping keeps held readings from falling back.
  NeedleConfig config;
  config.max = 100.0f;
  config.frequency = mode == Mode::RealTime ? 2.2f : 4.0f;
  config.damping = mode == Mode::RealTime ? 0.8f : 1.0f;
  config.bounce = 0.15f;
  pointer_ = Needle(config);
}

float FunMeter::update(float dt, float score) {
  if (!(dt > 0.0f) || !std::isfinite(dt)) return value_;
  if (!std::isfinite(score) || score < 0.0f) score = 0.0f;
  if (score > 100.0f) score = 100.0f;
  // Even a very long pause costs at most one window of work.
  if (dt > kSeconds) dt = kSeconds;

  if (mode_ == Mode::AverageMax) {
    updateAverage(dt, score);
  } else {
    if (mode_ == Mode::RealTime || score > value_) value_ = score;
    // Needle integrates at most a tenth of a second per call.
    while (dt > 0.0f) {
      const float step = std::fmin(dt, 0.1f);
      pointer_.update(step, value_);
      dt -= step;
    }
  }
  return value_;
}

void FunMeter::updateAverage(float dt, float score) {
  // A frame can straddle a slot boundary. As the new slot fills, remove
  // the same fraction of the oldest one. This also accounts for very short
  // events without giving a fast frame the same weight as a slow one.
  float remaining = dt * kSlotsPerSecond;
  while (remaining > 0.0f) {
    const float part = std::fmin(remaining, 1.0f - fill_);
    remaining -= part;
    fill_ += part;
    partial_ += score * part;
    const double current = sum_ - history_[oldest_] * fill_ + partial_;
    const float mean = static_cast<float>(current / kSlots);
    if (mean > value_) value_ = std::fmin(mean, 100.0f);
    pointer_.update(part / kSlotsPerSecond, value_);

    if (fill_ >= 1.0f) {
      sum_ = current;
      history_[oldest_] = partial_;
      oldest_ = (oldest_ + 1) % kSlots;
      fill_ = partial_ = 0.0f;
    }
  }
}

}  // namespace fx

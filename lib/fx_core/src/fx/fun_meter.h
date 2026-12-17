#pragma once

#include "fx/needle.h"

namespace fx {

// A 0..100 instrument. Only the drive signal is held, never the pointer's
// momentum or any overshoot past the measured score.
class FunMeter {
 public:
  enum class Mode { AverageMax, RealTime, RecordPeak };

  FunMeter();
  void reset();     // Start over in Average Max.
  void nextMode();  // Change modes and start a new measurement from zero.

  // Apply this frame's score for dt seconds. Returns the reading before
  // mechanical lag. Draw the pointer at needle(), not at value().
  float update(float dt, float score);
  Mode mode() const { return mode_; }
  float value() const { return value_; }
  float needle() const { return pointer_.position(); }

 private:
  void start(Mode mode);
  void updateAverage(float dt, float score);

  Mode mode_ = Mode::AverageMax;
  float value_ = 0.0f;
  Needle pointer_;

  // A fixed three seconds of history, including silence before the reset.
  // Each 20 ms slot stores the time-weighted mean for that interval.
  static constexpr int kSeconds = 3;
  static constexpr int kSlotsPerSecond = 50;
  static constexpr int kSlots = kSeconds * kSlotsPerSecond;
  float history_[kSlots] = {};
  int oldest_ = 0;
  double sum_ = 0.0;  // A running total of the completed slots.
  float fill_ = 0.0f;
  float partial_ = 0.0f;
};

}  // namespace fx

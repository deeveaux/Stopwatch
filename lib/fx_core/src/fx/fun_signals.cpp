#include "fx/fun_signals.h"

#include <algorithm>
#include <cmath>
#include "fx/audio.h"

namespace fx {
namespace {

float unit(float x) { return std::fmin(1.f, std::fmax(0.f, x)); }
float decay(float dt, float seconds) { return std::exp(-dt / seconds); }
float follow(float old, float value, float dt, float seconds) {
  return value + (old - value) * decay(dt, seconds);
}

}  // namespace

void FunSignals::reset() { *this = FunSignals{}; }

void FunSignals::clearAudio() {
  kicks_ = bursts_ = Rhythm{};
  beat_ = laugh_ = bassMean_ = bassPeak_ = voiceMean_ = voicePeak_ = width_ = 0;
  timbre_ = previousTimbre_ = 0;
  bright_ = voiced_ = false;
  brightRun_ = 0;
}

void FunSignals::Rhythm::hit(float minGap, float maxGap, float jitter) {
  if (age < minGap) return;
  if (age > maxGap || count == 0) {
    count = 1;
    period = 0;
  } else if (count == 1 || std::fabs(age - period) > jitter) {
    count = 2;
    period = age;
  } else {
    if (count < 10) ++count;
    period += .35f * (age - period);
  }
  age = 0;
}

void FunSignals::listen(float dt, const AudioAnalyzer& audio) {
  const float low = std::sqrt(audio.bandPower(35, 115));
  const float mid = std::sqrt(audio.bandPower(175, 1050));
  const float upper = std::sqrt(audio.bandPower(1050, 3600));
  const float hiss = std::sqrt(audio.bandPower(3600, 7600));

  // A kick needs a strong attack in the low end relative to both the
  // previous few beats and the rest of the current spectrum.
  kicks_.age += dt;
  bassPeak_ *= decay(dt, .20f);
  if (low > .002f && low > mid * 1.5f && low > 1.55f * bassMean_ &&
      low > 1.22f * bassPeak_ && kicks_.age >= .32f) {
    kicks_.hit(.32f, .78f, .075f);
    if (kicks_.count >= 4) {
      beat_ = std::fmax(beat_, unit(.5f + .17f * (kicks_.count - 4)));
    }
  }
  bassPeak_ = std::fmax(low, bassPeak_);
  bassMean_ = follow(bassMean_, low, dt, .46f);
  beat_ *= decay(dt, kicks_.age < kicks_.period * 1.2f ? 1.7f : .32f);

  // A short voiced burst has both low harmonics and energy higher up.
  // Measure its duration and the pause that separates it from the next.
  // Reject long syllables, bass thumps, sibilants and lone sharp noises.
  bursts_.age += dt;
  const float body = std::sqrt(audio.bandPower(330, 1050));
  const float lower = std::sqrt(audio.bandPower(120, 330));
  const float voice = body + upper;
  const bool tonal = body > .0015f && upper > .025f * body && body > .07f * upper &&
                     voice > 1.1f * low && hiss < .95f * voice;
  if (!voiced_ && tonal && voice > .96f * voiceMean_) {
    voiced_ = true;
    width_ = voicePeak_ = 0;
  }
  if (voiced_) {
    if (voice > voicePeak_) {
      voicePeak_ = voice;
      bright_ = voice > 5.f * lower;
      timbre_ = upper / (voice + 1e-7f);
    }
    if (voice < .52f * voicePeak_ || !tonal) {
      if (width_ >= .03f && width_ <= .21f) {
        if (std::fabs(timbre_ - previousTimbre_) > .24f) bursts_.count = 0;
        previousTimbre_ = timbre_;
        bursts_.hit(.113f, .31f, .055f);
        // Three bright, similar pulses are stronger evidence than three
        // ordinary syllables. A lower voice needs a longer run of six.
        if (bursts_.age == 0) brightRun_ = bright_ ? std::min(brightRun_ + 1, bursts_.count) : 0;
        if ((brightRun_ >= 3 || bursts_.count >= 6) && bursts_.age == 0) {
          laugh_ = std::fmax(laugh_, unit(.42f + .16f * (bursts_.count - 3)));
        }
      } else if (width_ > .21f) {
        bursts_.count = 0;
      }
      voiced_ = false;
    } else {
      width_ += dt;
    }
  }
  voiceMean_ = follow(voiceMean_, voice, dt, .32f);
  laugh_ *= decay(dt, bursts_.age < .29f ? 1.45f : .36f);
}

void FunSignals::motion(float dt, Vec3 g) {
  if (!(dt > 0) || !std::isfinite(dt)) return;
  steps_.age += dt;
  if (!std::isfinite(g.x) || !std::isfinite(g.y) || !std::isfinite(g.z)) {
    move_ *= decay(dt, .36f);
    if (steps_.age > 1.25f) {
      steps_ = Rhythm{};
      haveGravity_ = ready_ = false;
      direction_ = {};
      amplitude_ = 0;
    }
    return;
  }

  // Count each bounce once along its main axis.
  if (!haveGravity_) {
    rest_ = g;
    haveGravity_ = true;
  }
  rest_ += (g - rest_) * (1 - decay(dt, .4f));
  const Vec3 delta = g - rest_;
  const float size = length(delta);
  if (size > .085f && (length(direction_) < .5f || steps_.age > 1.35f)) {
    direction_ = normalize(delta);
    ready_ = true;
  }
  const float stroke = dot(delta, direction_);
  if (stroke < -.06f) ready_ = true;
  if (stroke > .075f && ready_) {
    ready_ = false;
    if (steps_.age < .32f) steps_.count = 0;  // fast shaking
    else steps_.hit(.32f, 1.25f, .095f);
    if (steps_.count >= 3) {
      move_ = std::fmax(move_, unit(.55f + .16f * (steps_.count - 3)) *
                              unit((amplitude_ - .05f) / .21f));
    }
    amplitude_ = 0;
  }
  amplitude_ = std::fmax(amplitude_, size);
  move_ *= decay(dt, steps_.age < steps_.period * 1.2f ? 2.2f : .36f);
}

float FunSignals::score() const {
  const float ratio = steps_.period / std::fmax(.001f, kicks_.period);
  const bool inTime = std::fabs(ratio - 1) < .13f || std::fabs(ratio - 2) < .23f ||
                      std::fabs(ratio - .5f) < .07f;
  const float sync = inTime ? std::fmin(beat_, move_) : 0;
  return 100 * unit(.78f * laugh_ + .46f * beat_ + .33f * move_ + .14f * sync);
}

}  // namespace fx

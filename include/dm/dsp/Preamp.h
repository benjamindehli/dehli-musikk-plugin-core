#pragma once

#include <array>
#include <cmath>
#include <vector>

#include "dm/dsp/Filters.h"

namespace dm {

/// One channel of a transistor PA mixer's microphone preamp, measured: a
/// gentle first stage, the tone controls at a slight lift top and bottom, and
/// a hard second stage whose input capacitor charges while it is overdriven.
///
/// Fitted to recordings of the channel driven from its microphone input, at
/// two input levels 12 dB apart. The README says how. Levels are in
/// full-scale units (one is full scale), and the whole is held at unity for a
/// quiet 1 kHz tone.
namespace preamp {

/// How hard full scale here drives the channel, against the level that drove
/// the recordings without the pad. Set by ear, so a patch near full scale is
/// clearly overdriven and 6 dB more reaches the hardest the recordings went.
inline constexpr double kInputDb = -18.0;

/// The first stage, a square law: x + kSquare x^2. It gives the second
/// harmonic that rises a decibel for every decibel of level, measured the same
/// with the tone controls flat as at the lift, so it sits ahead of them.
/// Its offset is taken off by a coupling high-pass at kFirstCouplingHz.
inline constexpr double kSquare = 1.139;
inline constexpr double kFirstCouplingHz = 2.60;

/// The tone controls and what is around them, between the stages: a low
/// shelf, a high shelf and a second order low pass.
inline constexpr double kLowShelfHz = 746.0;
inline constexpr double kLowShelfDb = 0.43;
inline constexpr double kHighShelfHz = 1420.0;
inline constexpr double kHighShelfDb = 3.41;
inline constexpr double kLowPassHz = 19018.0;

/// The second stage. Its input is the signal kStageGainDb up, less the charge
/// on its coupling capacitor. A soft cubic of kCubic, held where it turns over,
/// runs into two rails: kRailUp on the conducting side with a knee of hardness
/// kKneeUp, and kRailDown on the cut-off side, much harder, with kKneeDown.
/// The cut-off side clips first and flat, which is what turns a loud wave into
/// narrow pulses.
inline constexpr double kStageGainDb = 22.08;
inline constexpr double kCubic = 0.1947;
inline constexpr double kRailUp = 2.125;
inline constexpr double kKneeUp = 2.633;
inline constexpr double kRailDown = 0.4238;
inline constexpr double kKneeDown = 21.60;

/// The capacitor. Whatever the input goes past kChargeAt times kRailUp
/// charges it at kChargeRate per second for every unit over, split between a
/// fast path that drains over kFastDrain seconds and a slow one, with
/// kSlowShare of the charge, that drains over kSlowDrain. The charge pushes
/// the stage further into cut-off, which narrows the pulses as the level
/// rises and leaves the channel blocked for a moment after a loud burst.
inline constexpr double kChargeAt = 1.246;
inline constexpr double kChargeRate = 173.4;
inline constexpr double kFastDrain = 0.0520;
inline constexpr double kSlowDrain = 0.1992;
inline constexpr double kSlowShare = 0.7095;

/// After the second stage: the output coupling high-pass, a low shelf, a high
/// shelf, a second order low pass, and the output level.
inline constexpr double kOutCouplingHz = 2.93;
inline constexpr double kOutLowShelfHz = 40.0;
inline constexpr double kOutLowShelfDb = -3.10;
inline constexpr double kOutHighShelfHz = 3189.0;
inline constexpr double kOutHighShelfDb = 0.48;
inline constexpr double kOutLowPassHz = 24519.0;

/// The rate the channel runs at inside, so its sharp rail is alias-free. The
/// host rate is raised by two, four or eight to reach at least this.
inline constexpr double kInnerRate = 352800.0;

} // namespace preamp

/// The preamp, run on both channels in place.
///
/// Adds zero latency. The second stage runs at kInnerRate or more, raised and
/// lowered by elliptic half-band stages, and its curve is read through its
/// antiderivative as well. The rest runs at twice the host rate.
class Preamp {
public:
  /// Works out the coefficients and the curve's table for the sample rate and
  /// clears the state. Allocates.
  void prepare(double sampleRate);
  /// Clears the filters and the capacitor.
  void reset() noexcept;

  /// Runs one stereo sample through the channel.
  void process(float &left, float &right) noexcept;

  /// How many times the host rate it runs at inside.
  int factor() const noexcept { return 1 << stages; }

  /// The second stage's curve, from its input to its output, for the tests.
  static double curve(double v) noexcept;

private:
  using FirstOrder = filters::FirstOrder;
  using Biquad = filters::Biquad;

  /// One elliptic half-band stage, a cascade of up to six sections. The same
  /// design raises the rate and lowers it.
  struct HalfBand {
    std::array<Biquad, 6> sections{};
    int count = 0;

    double run(double x) noexcept {
      for (int i = 0; i < count; ++i)
        x = sections[(size_t)i].run(x);
      return x;
    }

    void clear() noexcept {
      for (auto &s : sections)
        s.clear();
    }
  };

  struct Channel {
    std::array<HalfBand, 3> up{}, down{};
    FirstOrder firstCoupling, outCoupling;
    Biquad lowShelf, highShelf, lowPass, outLowShelf, outHighShelf, outLowPass;
    double fast = 0.0, slow = 0.0; ///< the capacitor's charge on its two paths
    double last = 0.0;             ///< the curve's previous input
    double lastIntegral = 0.0;     ///< and its antiderivative there
  };

  /// The first stage and the tone controls, at twice the host rate.
  double first(Channel &, double x) noexcept;
  /// The second stage, at the inner rate.
  double inner(Channel &, double y) noexcept;
  /// The filters after the second stage, at twice the host rate.
  double after(Channel &, double z) noexcept;
  /// The curve's antiderivative, from the table.
  double integral(double v) const noexcept;
  /// The curve itself, as the slope of the same cubic.
  double slope(double v) const noexcept;

  std::array<Channel, 2> channels{};
  int stages = 0;

  double dt = 0.0, chargeAt = 0.0, fastKeep = 0.0, slowKeep = 0.0;
  double input = 1.0, stageGain = 1.0, trim = 1.0;

  /// The antiderivative of the curve at even steps across where it bends,
  /// with the curve itself at the same points, read between them as a cubic.
  /// Past the ends the curve is flat, so the antiderivative is a straight line.
  std::vector<double> table, slopes;
  double tableStart = 0.0, tableStep = 1.0;
};

} // namespace dm

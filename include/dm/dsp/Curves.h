#pragma once

#include <array>

namespace dm {

/// Soft, Hard, Asymmetric and Fold, alias-free.
///
/// Each curve is the signal plus an excess that is zero until the curve bends.
/// The signal itself goes through a plain delay. Only the excess is worked out
/// at four times the rate, through two linear-phase half-band stages, and read
/// through its antiderivative there. So below the knee the output is the input,
/// bit for bit, kLatency samples late. Above it, a 9137 Hz tone at twice full
/// scale at 48 kHz leaves every alias under 20 kHz 79 dB or more under the
/// fundamental, where the plain curves leave them 12 to 27 dB under.
///
/// A curve worked out this way overshoots one a little on a loud high note,
/// as any band-limited clip does, so the output stage follows it with a
/// limiter.
class Curves {
public:
  enum class Curve { None, Soft, Hard, Asymmetric, Fold };

  /// Samples of delay at the host rate: twelve for the outer half-band stage
  /// up and back down, six for the inner one.
  static constexpr int kLatency = 18;

  /// Clears the delay and the filters.
  void reset() noexcept;

  /// Runs one stereo sample through the curve, kLatency samples late. None
  /// passes it through at the same delay and keeps the filters running, so
  /// choosing a curve later finds them already filled.
  void process(float &left, float &right, Curve curve) noexcept;

  /// The curve's excess over its input, and the excess averaged over the
  /// step from `last` to `v` by its antiderivative. Public for the tests.
  static double excess(Curve curve, double v) noexcept;
  static double averaged(Curve curve, double v, double last) noexcept;

  /// The antiderivative averaged() divides: of the excess for Soft, Hard and
  /// Asymmetric, of the fold itself for Fold, and zero for None.
  static double antiderivative(Curve curve, double v) noexcept;

private:
  /// The taps either side of the middle one at odd distances, from -11 to 11.
  /// The middle tap is a half and the taps at even distances are zero.
  static constexpr int kSideTaps = 12;

  /// How many host samples without an excess before the down stages are
  /// skipped. Their histories reach back 6 and 12 host samples, so an excess
  /// has left them after 19. This waits twice the latency and one more.
  static constexpr int kStill = 2 * kLatency + 1;

  /// Twice the rate: the existing samples, delayed, and a new one between
  /// each pair. The history is written twice, a length apart, so the newest
  /// samples can always be read in one run from `at`.
  struct Up {
    std::array<double, 2 * kSideTaps> history{};
    int at = 0;

    void push(double in, double &first, double &second) noexcept;
  };

  /// Half the rate: every second sample through the same filter.
  struct Down {
    std::array<double, 4 * kSideTaps> history{};
    int at = 0;
    bool between = false;

    /// True when this sample gave an output.
    bool push(double in, double &out) noexcept;
  };

  struct Channel {
    std::array<float, kLatency> dry{};
    Up outerUp, innerUp;
    Down innerDown, outerDown;
    double last = 0.0;   ///< the curve's previous input at four times the rate
    double lastAt = 0.0; ///< its antiderivative, for `curve`
    Curve curve = Curve::None;
    double ready = 0.0; ///< the excess, back at the host rate
    /// Host samples in a row with no excess. From kStill on, both down
    /// stages hold nothing but zeros, so they are skipped, which leaves
    /// their output and their phase as they would have been.
    int still = kStill;
  };

  /// averaged() with both antiderivatives already worked out.
  static double averaged(Curve curve, double v, double last, double at,
                         double lastAt) noexcept;

  float run(Channel &, float in, Curve curve) noexcept;

  std::array<Channel, 2> channels{};
  int dryAt = 0;
};

} // namespace dm

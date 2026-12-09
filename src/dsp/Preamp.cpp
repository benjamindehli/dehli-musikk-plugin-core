#include "dm/dsp/Preamp.h"
#include "dm/dsp/Filters.h"

#include <algorithm>

namespace dm {

namespace {
using filters::kPi;
using filters::warped;

/// The half-band stages, elliptic low passes with 0.05 dB of ripple and
/// 100 dB of stop band, each as b0, b1, b2, a1, a2 at the stage's higher rate.
/// The first sits next to the host rate and passes to 0.22 of its higher rate
/// with the stop band from 0.25. The later stages only have to keep what the
/// first passed apart from its images, so they are gentler.
struct Section {
  double b0, b1, b2, a1, a2;
};

constexpr std::array<Section, 6> kFirstStage{{
    {0.0015628270678863451, 0.0029292186443915847, 0.0015628270678863456,
     -1.0956354806225692, 0.33730220038651115},
    {1.0, 1.1870376628017252, 1.0, -0.91010396454779274, 0.47964773051656928},
    {1.0, 0.56622566764444604, 1.0, -0.67752986631900258, 0.66025188095586707},
    {1.0, 0.20473746776427448, 1.0, -0.49839013975949414, 0.80499332847888427},
    {1.0, 0.023136386726890414, 1.0, -0.3925274354157402, 0.90291514483425384},
    {1.0, -0.051212502175519356, 1.0, -0.34871942570764441,
     0.97062960591624781},
}};

constexpr std::array<Section, 3> kSecondStage{{
    {0.0021449288432690656, 0.003511524938579457, 0.0021449288432690652,
     -0.63161640211410464, 0.0},
    {1.0, 1.1784599199527741, 1.0, -1.242211061790776, 0.50550554265934022},
    {1.0, 1.0, 0.0, -1.2822438759132462, 0.79354444136530633},
}};

constexpr std::array<Section, 2> kThirdStage{{
    {0.00093926426688641822, 0.0017344614913979914, 0.00093926426688641811,
     -1.5227700404947062, 0.59766280626645285},
    {1.0, 1.2474742221174453, 1.0, -1.6583806269453958, 0.81595028977013717},
}};

/// How many points the curve's table has across where it bends.
constexpr int kTablePoints = 4096;

/// Below this step between two inputs the curve is read at their midpoint.
constexpr double kFlatStep = 1.0e-7;

/// Where the soft cubic turns over, past which it is held.
double cubicTop() noexcept { return 1.0 / std::sqrt(3.0 * preamp::kCubic); }

/// A rail the signal bends into, sharper as the knee grows.
double rail(double w, double limit, double knee) noexcept {
  return w / std::pow(1.0 + std::pow(std::abs(w) / limit, knee), 1.0 / knee);
}

template <size_t N>
void load(std::array<filters::Biquad, 6> &sections, int &count,
          const std::array<Section, N> &design) noexcept {
  count = (int)N;

  for (size_t i = 0; i < N; ++i) {
    auto &s = sections[i];
    s.b0 = design[i].b0;
    s.b1 = design[i].b1;
    s.b2 = design[i].b2;
    s.a1 = design[i].a1;
    s.a2 = design[i].a2;
  }
}
} // namespace

double Preamp::curve(double v) noexcept {
  using namespace preamp;

  const double top = cubicTop();
  const double held = std::clamp(v, -top, top);
  const double w = held - kCubic * held * held * held;

  return w >= 0.0 ? rail(w, kRailUp, kKneeUp) : rail(w, kRailDown, kKneeDown);
}

void Preamp::prepare(double sampleRate) {
  using namespace preamp;

  const double host = std::max(1.0, sampleRate);

  stages = 0;
  while (stages < 3 && host * (double)(1 << stages) < kInnerRate * 0.999)
    ++stages;

  // The second stage runs at the inner rate. The first stage and the linear
  // filters run at twice the host rate, or the host rate when no raising is
  // needed: the square law only doubles what it is given, which still fits
  // there, so nothing it makes can alias.
  const double sr = host * (double)(1 << stages);
  const double outer = stages > 0 ? 2.0 * host : host;
  const double k = 2.0 * outer;

  dt = 1.0 / sr;
  chargeAt = kChargeAt * kRailUp;
  fastKeep = std::exp(-dt / kFastDrain);
  slowKeep = std::exp(-dt / kSlowDrain);
  input = std::pow(10.0, kInputDb / 20.0);
  stageGain = std::pow(10.0, kStageGainDb / 20.0);

  for (auto &c : channels) {
    load(c.up[0].sections, c.up[0].count, kFirstStage);
    load(c.up[1].sections, c.up[1].count, kSecondStage);
    load(c.up[2].sections, c.up[2].count, kThirdStage);
    c.down = c.up;

    c.firstCoupling.design(1.0, 0.0, 1.0, warped(kFirstCouplingHz, outer), k);
    c.outCoupling.design(1.0, 0.0, 1.0, warped(kOutCouplingHz, outer), k);
    filters::shelf(c.lowShelf, kLowShelfHz, kLowShelfDb, outer, false);
    filters::shelf(c.highShelf, kHighShelfHz, kHighShelfDb, outer, true);
    filters::lowPass(c.lowPass, kLowPassHz, std::sqrt(0.5), outer);
    filters::shelf(c.outLowShelf, kOutLowShelfHz, kOutLowShelfDb, outer, false);
    filters::shelf(c.outHighShelf, kOutHighShelfHz, kOutHighShelfDb, outer,
                   true);
    filters::lowPass(c.outLowPass, kOutLowPassHz, std::sqrt(0.5), outer);
  }

  // The antiderivative by Simpson's rule over each step, with the curve kept
  // at every point for the cubic between them.
  const double top = cubicTop();
  tableStart = -top;
  tableStep = 2.0 * top / kTablePoints;
  table.assign((size_t)kTablePoints + 1, 0.0);
  slopes.assign((size_t)kTablePoints + 1, 0.0);

  for (int i = 0; i <= kTablePoints; ++i) {
    const double a = tableStart + i * tableStep;
    slopes[(size_t)i] = curve(a);

    if (i > 0) {
      const double b = a - tableStep;
      table[(size_t)i] =
          table[(size_t)i - 1] +
          tableStep / 6.0 * (curve(b) + 4.0 * curve(0.5 * (a + b)) + curve(a));
    }
  }

  // Unity for a quiet 1 kHz tone: the linear path read at 1 kHz. The curve's
  // slope at rest is one and the square law adds nothing to a quiet tone.
  const auto &c = channels[0];
  const auto at = [outer](const auto &f) {
    return filters::magnitudeAt(f, 1000.0, outer);
  };

  const double path = input * stageGain * at(c.firstCoupling) * at(c.lowShelf) *
                      at(c.highShelf) * at(c.lowPass) * at(c.outCoupling) *
                      at(c.outLowShelf) * at(c.outHighShelf) * at(c.outLowPass);

  trim = 1.0 / path;

  reset();
}

void Preamp::reset() noexcept {
  for (auto &c : channels) {
    for (auto &h : c.up)
      h.clear();
    for (auto &h : c.down)
      h.clear();

    c.firstCoupling.clear();
    c.outCoupling.clear();
    c.lowShelf.clear();
    c.highShelf.clear();
    c.lowPass.clear();
    c.outLowShelf.clear();
    c.outHighShelf.clear();
    c.outLowPass.clear();
    c.fast = c.slow = 0.0;
    c.last = 0.0;
    c.lastIntegral = table.empty() ? 0.0 : integral(0.0);
  }
}

double Preamp::integral(double v) const noexcept {
  const double u = (v - tableStart) / tableStep;
  const auto last = (size_t)kTablePoints;

  // Past either end the curve is flat at its value there. A NaN takes the
  // first branch, away from the table.
  if (!(u > 0.0))
    return (v - tableStart) * slopes[0];

  if (u >= (double)kTablePoints)
    return table[last] +
           (v - (tableStart + kTablePoints * tableStep)) * slopes[last];

  const auto i = (size_t)u;
  const double t = u - (double)i;

  // A cubic through the antiderivative at both ends of the step with the
  // curve as its slope there, so its own slope follows the curve closely.
  const double t2 = t * t, t3 = t2 * t;

  return (2.0 * t3 - 3.0 * t2 + 1.0) * table[i] +
         (t3 - 2.0 * t2 + t) * tableStep * slopes[i] +
         (-2.0 * t3 + 3.0 * t2) * table[i + 1] +
         (t3 - t2) * tableStep * slopes[i + 1];
}

double Preamp::slope(double v) const noexcept {
  const double u = (v - tableStart) / tableStep;
  const auto last = (size_t)kTablePoints;

  if (!(u > 0.0))
    return slopes[0];

  if (u >= (double)kTablePoints)
    return slopes[last];

  const auto i = (size_t)u;
  const double t = u - (double)i;

  // The slope of the same cubic integral reads, so the two agree.
  const double t2 = t * t;

  return ((6.0 * t2 - 6.0 * t) * table[i] +
          (3.0 * t2 - 4.0 * t + 1.0) * tableStep * slopes[i] +
          (-6.0 * t2 + 6.0 * t) * table[i + 1] +
          (3.0 * t2 - 2.0 * t) * tableStep * slopes[i + 1]) /
         tableStep;
}

double Preamp::first(Channel &c, double x) noexcept {
  const double y = c.firstCoupling.run(x + preamp::kSquare * x * x);
  return c.lowPass.run(c.highShelf.run(c.lowShelf.run(y)));
}

double Preamp::after(Channel &c, double z) noexcept {
  const double y = c.outCoupling.run(z);
  return c.outLowPass.run(c.outHighShelf.run(c.outLowShelf.run(y)));
}

double Preamp::inner(Channel &c, double y) noexcept {
  using namespace preamp;

  const double v = y * stageGain - (c.fast + c.slow);

  // The part over the threshold charges the capacitor, which then drains.
  const double over = v - chargeAt;

  if (over > 0.0) {
    const double q = kChargeRate * over * dt;
    c.fast += q * (1.0 - kSlowShare);
    c.slow += q * kSlowShare;
  }

  c.fast *= fastKeep;
  c.slow *= slowKeep;

  // The curve, averaged over the step from the last input.
  const double step = v - c.last;
  const double now = integral(v);
  const double z = std::abs(step) < kFlatStep ? slope(0.5 * (v + c.last))
                                              : (now - c.lastIntegral) / step;

  c.last = v;
  c.lastIntegral = now;

  return z;
}

void Preamp::process(float &left, float &right) noexcept {
  // Both channels step by step together. They do not depend on each other,
  // so the processor can work on one while the other waits on its last
  // result.
  auto &l = channels[0];
  auto &r = channels[1];

  std::array<double, 8> oneL{}, oneR{}, twoL{}, twoR{};
  oneL[0] = (double)left * input;
  oneR[0] = (double)right * input;
  int count = 1;

  // Up: each stage puts a zero after every sample and filters out the image,
  // doubling to make up for the zeros.
  for (int s = 0; s < stages; ++s) {
    auto &hl = l.up[(size_t)s];
    auto &hr = r.up[(size_t)s];

    for (int i = 0; i < count; ++i) {
      const auto at = (size_t)i, even = (size_t)(2 * i), odd = even + 1;
      twoL[even] = hl.run(2.0 * oneL[at]);
      twoR[even] = hr.run(2.0 * oneR[at]);
      twoL[odd] = hl.run(0.0);
      twoR[odd] = hr.run(0.0);
    }

    count *= 2;
    oneL = twoL;
    oneR = twoR;

    if (s == 0)
      for (int i = 0; i < count; ++i) {
        oneL[(size_t)i] = first(l, oneL[(size_t)i]);
        oneR[(size_t)i] = first(r, oneR[(size_t)i]);
      }
  }

  if (stages == 0) {
    oneL[0] = first(l, oneL[0]);
    oneR[0] = first(r, oneR[0]);
  }

  for (int i = 0; i < count; ++i) {
    oneL[(size_t)i] = inner(l, oneL[(size_t)i]);
    oneR[(size_t)i] = inner(r, oneR[(size_t)i]);
  }

  if (stages == 0) {
    oneL[0] = after(l, oneL[0]);
    oneR[0] = after(r, oneR[0]);
  }

  // Down: filter every sample, keep every second.
  for (int s = stages - 1; s >= 0; --s) {
    auto &hl = l.down[(size_t)s];
    auto &hr = r.down[(size_t)s];

    if (s == 0)
      for (int i = 0; i < count; ++i) {
        oneL[(size_t)i] = after(l, oneL[(size_t)i]);
        oneR[(size_t)i] = after(r, oneR[(size_t)i]);
      }

    for (int i = 0; i < count; ++i) {
      const double outL = hl.run(oneL[(size_t)i]);
      const double outR = hr.run(oneR[(size_t)i]);

      if ((i & 1) == 0) {
        oneL[(size_t)(i / 2)] = outL;
        oneR[(size_t)(i / 2)] = outR;
      }
    }

    count /= 2;
  }

  left = (float)(trim * oneL[0]);
  right = (float)(trim * oneR[0]);
}

} // namespace dm

#include "dm/dsp/Curves.h"

#include <algorithm>
#include <cmath>

namespace dm {

namespace {
/// The half-band's taps at odd distances from the middle, from -11 to 11: a
/// sinc at half the sample spacing under a Kaiser window of beta 8, with these
/// taps scaled to sum to a half so the existing samples pass through exactly.
constexpr std::array<double, 12> kTaps{
    -0.00038805201531450759, 0.0029261267387949504, -0.011281646812995868,
    0.032313886681875924,    -0.083683639716133754, 0.31011332512377321,
    0.31011332512377321,     -0.083683639716133754, 0.032313886681875924,
    -0.011281646812995868,   0.0029261267387949504, -0.00038805201531450759};

/// Where each curve starts to bend, as the output stage's plain curves have
/// them. Soft bends at seven tenths, Asymmetric at a half above zero and nine
/// tenths below, Hard and Fold at one.
constexpr double kSoftKnee = (double)0.7f;
constexpr double kBiasUp = (double)0.5f;
constexpr double kBiasDown = (double)0.9f;

/// log(cosh(z)) for z of any size, where cosh itself would overflow.
double logCosh(double z) noexcept {
  const double a = std::abs(z);
  return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
}

/// A tanh knee above `threshold`: its excess over the input, and the
/// antiderivative of that excess, both for a magnitude `a`.
double kneeExcess(double a, double threshold) noexcept {
  if (a <= threshold)
    return 0.0;

  const double room = 1.0 - threshold;
  return threshold + room * std::tanh((a - threshold) / room) - a;
}

double kneeIntegral(double a, double threshold) noexcept {
  if (a <= threshold)
    return 0.0;

  const double room = 1.0 - threshold;
  const double over = a - threshold;

  return threshold * over + room * room * logCosh(over / room) -
         0.5 * (a * a - threshold * threshold);
}

/// The triangle fold, and its antiderivative, which repeats every four.
double foldWrapped(double x) noexcept {
  const double w = std::fmod(x + 1.0, 4.0);
  return w < 0.0 ? w + 4.0 : w;
}

double fold(double x) noexcept { return 1.0 - std::abs(foldWrapped(x) - 2.0); }

double foldIntegral(double x) noexcept {
  const double w = foldWrapped(x);
  return w <= 2.0 ? 0.5 * w * w - w : 3.0 * (w - 2.0) - 0.5 * (w * w - 4.0);
}

/// Where a curve is still straight, so two inputs inside it give no excess.
double straightTo(Curves::Curve curve) noexcept {
  switch (curve) {
  case Curves::Curve::Soft:
    return kSoftKnee;
  case Curves::Curve::Asymmetric:
    return kBiasUp;
  case Curves::Curve::Hard:
  case Curves::Curve::Fold:
    return 1.0;
  case Curves::Curve::None:
    break;
  }

  return 1.0e300;
}

/// The antiderivative of the excess for the three curves that have one in
/// closed form. Zero below the knee, so the average there is exactly zero.
double integral(Curves::Curve curve, double v) noexcept {
  const double a = std::abs(v);

  switch (curve) {
  case Curves::Curve::Soft:
    return kneeIntegral(a, kSoftKnee);
  case Curves::Curve::Asymmetric:
    return kneeIntegral(a, v >= 0.0 ? kBiasUp : kBiasDown);
  case Curves::Curve::Hard:
    return a > 1.0 ? -0.5 * (a - 1.0) * (a - 1.0) : 0.0;
  case Curves::Curve::Fold:
  case Curves::Curve::None:
    break;
  }

  return 0.0;
}
} // namespace

double Curves::excess(Curve curve, double v) noexcept {
  const double a = std::abs(v);
  const double sign = v < 0.0 ? -1.0 : 1.0;

  switch (curve) {
  case Curve::Soft:
    return sign * kneeExcess(a, kSoftKnee);
  case Curve::Asymmetric:
    return sign * kneeExcess(a, v >= 0.0 ? kBiasUp : kBiasDown);
  case Curve::Hard:
    return a > 1.0 ? sign * (1.0 - a) : 0.0;
  case Curve::Fold:
    return a <= 1.0 ? 0.0 : fold(v) - v;
  case Curve::None:
    break;
  }

  return 0.0;
}

double Curves::antiderivative(Curve curve, double v) noexcept {
  return curve == Curve::Fold ? foldIntegral(v) : integral(curve, v);
}

double Curves::averaged(Curve curve, double v, double last) noexcept {
  return averaged(curve, v, last, antiderivative(curve, v),
                  antiderivative(curve, last));
}

double Curves::averaged(Curve curve, double v, double last, double at,
                        double lastAt) noexcept {
  if (curve == Curve::None)
    return 0.0;

  const double straight = straightTo(curve);

  if (std::abs(v) <= straight && std::abs(last) <= straight)
    return 0.0;

  // Below this step the division loses more than the averaging gains, so the
  // excess is read at the midpoint. Relative, since the antiderivative grows
  // with the square of the input.
  const double step = v - last;

  if (!(std::abs(step) >= 1.0e-6 * std::max(1.0, std::abs(v))))
    return excess(curve, 0.5 * (v + last));

  // The fold's antiderivative is of the fold itself, which stays small, so the
  // input's half of the excess is averaged on its own, where it is exact.
  if (curve == Curve::Fold)
    return (at - lastAt) / step - 0.5 * (v + last);

  return (at - lastAt) / step;
}

void Curves::Up::push(double in, double &first, double &second) noexcept {
  at = (at == 0 ? kSideTaps : at) - 1;
  history[(size_t)at] = history[(size_t)(at + kSideTaps)] = in;

  // Newest first.
  const double *x = history.data() + at;

  // The existing sample, at the middle of the filter.
  first = x[kSideTaps / 2];

  // The new one between, doubled for the zero it replaces.
  double sum = 0.0;
  for (size_t i = 0; i < kTaps.size(); ++i)
    sum += kTaps[i] * x[i];

  second = 2.0 * sum;
}

bool Curves::Down::push(double in, double &out) noexcept {
  constexpr int length = 2 * kSideTaps;
  at = (at == 0 ? length : at) - 1;
  history[(size_t)at] = history[(size_t)(at + length)] = in;

  between = !between;

  if (!between)
    return false;

  const double *v = history.data() + at;

  // The middle tap on the sample twelve back, and the side taps on the odd
  // ones around it.
  double sum = 0.5 * v[kSideTaps];
  for (size_t i = 0; i < kTaps.size(); ++i)
    sum += kTaps[i] * v[2 * i + 1];

  out = sum;
  return true;
}

void Curves::reset() noexcept {
  for (auto &c : channels)
    c = Channel{};

  dryAt = 0;
}

float Curves::run(Channel &c, float in, Curve curve) noexcept {
  double outer[2], inner[4];
  c.outerUp.push((double)in, outer[0], outer[1]);
  c.innerUp.push(outer[0], inner[0], inner[1]);
  c.innerUp.push(outer[1], inner[2], inner[3]);

  // The antiderivative at the last input carries over, unless the curve has
  // changed under it. Below the knee it costs a comparison.
  if (curve != c.curve) {
    c.curve = curve;
    c.lastAt = antiderivative(curve, c.last);
  }

  bool any = false;
  for (auto &v : inner) {
    const double now = v;
    const double at = antiderivative(curve, now);
    v = averaged(curve, now, c.last, at, c.lastAt);
    c.last = now;
    c.lastAt = at;
    any = any || v < 0.0 || v > 0.0;
  }

  c.still = any ? 0 : std::min(c.still + 1, kStill);

  if (c.still < kStill) {
    double back = 0.0;
    for (const double v : inner)
      if (c.innerDown.push(v, back))
        if (c.outerDown.push(back, back))
          c.ready = back;
  } else {
    c.ready = 0.0;
  }

  const float dry = c.dry[(size_t)dryAt];
  c.dry[(size_t)dryAt] = in;

  return dry + (float)c.ready;
}

void Curves::process(float &left, float &right, Curve curve) noexcept {
  left = run(channels[0], left, curve);
  right = run(channels[1], right, curve);
  dryAt = (dryAt + 1) % kLatency;
}

} // namespace dm

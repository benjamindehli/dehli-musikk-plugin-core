#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "dm/dsp/Cassette.h"
#include "dm/dsp/Console.h"
#include "dm/dsp/Curves.h"
#include "dm/dsp/Preamp.h"

namespace dm {

/// What a mix runs into on its way out.
///
/// Nine types, each bounded by one, so the stage is also a safety clipper.
/// Whatever sets the level in front of it decides how hard it is driven.
enum class ClipType {
  /// Linear to seven tenths, then a tanh knee. Symmetric, odd harmonics. The
  /// default.
  Soft,

  /// A brick wall at unity. Abrupt and bright, the same odd harmonics as Soft
  /// but all at once.
  Hard,

  /// One half of the wave bends over before the other, like a single-ended
  /// stage, which gives even harmonics where Soft and Hard give odd ones.
  Asymmetric,

  /// Gain reduction, which keeps the shape of the wave. It turns the whole
  /// signal down as it approaches the ceiling and lets it back up afterwards.
  Limiter,

  /// Past the threshold the wave turns back on itself, which gives many more
  /// harmonics that move with the level.
  Fold,

  /// A console's mix bus, measured from a real chain: transformer, bus
  /// compressor and tape stage, into the limiter with its ceiling at
  /// -0.1 dBFS. Unity for a quiet 1 kHz tone. See Console.
  Console,

  /// A four-track cassette recorder at 9.5 cm/s with Dolby B, measured from a
  /// real one, into the limiter with its ceiling at -0.1 dBFS. Unity for a
  /// quiet 1 kHz tone. See Cassette.
  Cassette,

  /// The console's chain printed to the cassette recorder: Console, a limiter
  /// at -0.1 dBFS, then Cassette, into the limiter at the end. The order the
  /// outboard chain and the deck were patched in. Unity for a quiet 1 kHz
  /// tone.
  Print,

  /// A PA mixer's microphone channel, measured from a real one, into the
  /// limiter with its ceiling at -0.1 dBFS. It clips one half of the wave
  /// first and hard, narrows loud waves into pulses, and blocks for a moment
  /// after a loud burst. Unity for a quiet 1 kHz tone. See Preamp.
  Preamp,

  NumTypes
};

inline const char *clipTypeName(ClipType t) {
  switch (t) {
  case ClipType::Soft:
    return "Soft";
  case ClipType::Hard:
    return "Hard";
  case ClipType::Asymmetric:
    return "Asymmetric";
  case ClipType::Limiter:
    return "Limiter";
  case ClipType::Fold:
    return "Fold";
  case ClipType::Console:
    return "Console";
  case ClipType::Cassette:
    return "Cassette";
  case ClipType::Print:
    return "Print";
  case ClipType::Preamp:
    return "Preamp";

  // Every enumerator is listed, so adding one is a compiler error here until it
  // has a name.
  case ClipType::NumTypes:
    break;
  }

  return "Soft";
}

/// What the bar's button says. Some names are shortened to fit the 62 px
/// button and to read as one set: SOFT, HARD, ASYM, LIMIT, FOLD, CNSL, CASS,
/// PRNT, PRE.
/// The menu, the host and the documentation use the full names.
inline const char *clipTypeShortName(ClipType t) {
  switch (t) {
  case ClipType::Asymmetric:
    return "Asym";
  case ClipType::Limiter:
    return "Limit";
  case ClipType::Console:
    return "Cnsl";
  case ClipType::Cassette:
    return "Cass";
  case ClipType::Print:
    return "Prnt";
  case ClipType::Preamp:
    return "Pre";

  case ClipType::Soft:
  case ClipType::Hard:
  case ClipType::Fold:
  case ClipType::NumTypes:
    break;
  }

  return clipTypeName(t);
}

/// The output stage. Stateful because the limiter, Console, Cassette and
/// Preamp are.
///
/// The limiter's gain is shared between the two channels, so ducking one
/// side keeps the stereo image where it is.
///
/// The whole stage is late by kLookaheadSeconds for every type, so that the
/// latency a host sees is the same whichever type is chosen. The lookahead
/// can be turned off, and then the stage's latency is zero. Switching is
/// allocation-free.
class OutputStage {
public:
  /// How far ahead the limiter looks, and so how late everything leaving here
  /// is. Two milliseconds is enough for a hard-driven mix to stop reaching
  /// the hard clip behind it and lets the gain move gently.
  static constexpr double kLookaheadSeconds = 0.002;

  /// The delay in samples at a given rate. The processor has to be able to
  /// ask for it before anything has been prepared.
  static int lookaheadSamples(double sampleRate) noexcept {
    return (int)(kLookaheadSeconds * std::max(1.0, sampleRate) + 0.5);
  }

  /// The stage's whole latency, for a processor to report before anything
  /// has been prepared: the lookahead when it is on, and Curves::kLatency
  /// when the curves are alias-free.
  static int latencySamples(double sampleRate, bool ahead,
                            bool alias) noexcept {
    return (ahead ? lookaheadSamples(sampleRate) : 0) +
           (alias ? Curves::kLatency : 0);
  }

  /// Sets the stage up for a sample rate. Allocates.
  ///
  /// @param alias  true to run Soft, Hard, Asymmetric and Fold through
  ///                   Curves, which leaves their aliases far under the
  ///                   harmonics and makes every type Curves::kLatency
  ///                   samples later. False keeps the plain curves at no
  ///                   extra latency.
  void prepare(double sampleRate, bool alias = false);
  void reset() noexcept;

  /// How late this stage is, in samples, at the rate it was prepared with.
  int latency() const noexcept {
    return delay + (aliasFree ? Curves::kLatency : 0);
  }

  /// Where the limiter's window starts in its ring, for the tests. It stays
  /// inside the ring however long the stage runs.
  int wedgeFront() const noexcept { return wedgeHead; }

  /// Shapes both channels in place, and delays them whether it shapes them or
  /// passes them through.
  ///
  /// @param type     which of the nine.
  /// @param shaping  false to pass the audio through at the same delay.
  /// @param ahead    false to give up the window and the delay with it. The
  ///                 processor reports the matching latency from the message
  ///                 thread.
  void process(float *left, float *right, int numSamples, ClipType type,
               bool shaping, bool ahead) noexcept;

private:
  /// Takes the window away or gives it back, in memory already allocated. The
  /// state is cleared, since a delay line whose length has just changed would
  /// replay samples at the wrong moment.
  void applyLookahead(bool ahead) noexcept;
  /// The gain the limiter wants for the sample about to arrive, from the
  /// loudest sample in the window, against the type's ceiling.
  float gainFor(float peak, float ceiling) noexcept;

  float delayed(std::vector<float> &line, float in) noexcept;

  double rate = 48000.0;

  /// Samples of delay, and the two halves the gain path spends it on. A
  /// causal box of B samples carries its output back by (B - 1) / 2, so a
  /// window of W followed by two of them costs (W - 1) + (B - 1), which at
  /// W = B = delay / 2 is delay - 2 and arrives with a sample in hand.
  int delay = 0;
  int window = 1;
  int box = 1;

  /// The same values with the lookahead allowed, which is what the buffers
  /// are sized for.
  int fullDelay = 0;
  int fullWindow = 1;
  int fullBox = 1;
  bool looking = true;

  std::vector<float> lineLeft, lineRight;
  int writeIndex = 0;

  /// A monotonic wedge over the window: values decreasing from the front, so
  /// the front is the loudest sample still to be heard. A fixed-size ring, so
  /// all its memory is allocated before the audio thread runs.
  std::vector<float> wedgeValue;

  /// A running count, so a sample's place in the window is one comparison. 64
  /// bits because 32 overflow in twelve hours at 48 kHz, and long is 32 bits on
  /// Windows.
  std::vector<std::int64_t> wedgeIndex;

  /// Positions in the ring. Both are moved back by a lap whenever the front
  /// completes one, so they stay bounded.
  int wedgeHead = 0, wedgeTail = 0;
  std::int64_t seen = 0;

  /// The two box filters, each a ring and a running sum, and the reciprocal
  /// of their length so that the average is a multiply.
  double boxScale = 1.0;
  std::vector<float> boxOne, boxTwo;
  int boxOneAt = 0, boxTwoAt = 0;
  double boxOneSum = 0.0, boxTwoSum = 0.0;

  /// What the gain has fallen to before the boxes smooth it, and the
  /// coefficient it recovers by.
  float held = 1.0f;
  float release = 0.0f;

  /// A limiter that acts on each sample as it arrives: the gain falls at once
  /// to what the sample needs and recovers over 100 ms. The one between the
  /// console and the deck in Print, where the outboard chain's limiter sits.
  struct InstantLimiter {
    float held = 1.0f, release = 0.0f;

    void process(float &left, float &right, float ceiling) noexcept;
  };

  /// The alias-free curves, and the limiter after them that holds what they
  /// overshoot to full scale. Used only when prepared with aliasFree.
  bool aliasFree = false;
  Curves curves;

  /// The limiter after the curves acts as InstantLimiter does, with its gain
  /// held in double. In float its recovery stalls a little under one, where
  /// each step is under half a float step, and this one has to get back to
  /// exactly one.
  double curveHeld = 1.0, curveRelease = 0.0;

  /// The limiter's gain delayed by Curves::kLatency, to meet its audio after
  /// the curves.
  std::array<float, Curves::kLatency> gainLine{};
  int gainAt = 0;
  void limitCurve(float &left, float &right) noexcept;

  /// The machines with memory. Each runs only while it is chosen, to save
  /// CPU. Print has its own console and deck, so switching between it and
  /// Console or Cassette can fade with both running.
  Console console;
  Cassette cassette;
  Console printConsole;
  Cassette printCassette;
  InstantLimiter printLimiter;
  Preamp preamp;

  /// How much lower Print's tape hiss sits than the deck's on its own. Run
  /// through the outboard chain first, the music goes onto the tape at a
  /// better level against the hiss. Set by ear.
  static constexpr double kPrintHissDb = -6.0;

  /// Which of them is running, if any.
  enum class Running { None, Console, Cassette, Print, Preamp };

  /// Runs one of them on a sample, or passes it through for None.
  void run(Running which, float &left, float &right) noexcept;

  /// Choosing one part way through starts it from rest and crossfades to it
  /// over this time while both run. A machine chosen from the start runs from
  /// the start, so a render that keeps one machine throughout stays bit-exact.
  static constexpr double kFadeSeconds = 0.030;
  Running running = Running::None, leaving = Running::None;
  bool started = false;
  int fadeLength = 1, fadeAt = 0;
};

} // namespace dm

// The GUI module, painted off screen into images in memory: every control
// draws something, the paint cache keeps two looks, the grain is released with
// the last look and feel, a lit panel's light falls where it should, and every
// machine has a colour of its own.

#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <dm_gui/dm_gui.h>

namespace {

int failures = 0;
int checks = 0;

/// Counts a check, and prints it when it fails.
void check(bool ok, const std::string &what) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("  FAIL  %s\n", what.c_str());
  }
}

void section(const char *name) { std::printf("%s\n", name); }

/// How many pixels a component paints with an alpha above zero, drawn into an
/// image of its own size.
int paintedPixels(juce::Component &c) {
  juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
  {
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
  }

  int count = 0;
  const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
  for (int y = 0; y < image.getHeight(); ++y)
    for (int x = 0; x < image.getWidth(); ++x)
      if (data.getPixelColour(x, y).getAlpha() > 0)
        ++count;

  return count;
}

void testControlsPaint() {
  section("Every control paints");

  dm::ui::LookAndFeel lnf;

  const auto paints = [&](juce::Component &c, int w, int h, const char *name) {
    c.setLookAndFeel(&lnf);
    c.setBounds(0, 0, w, h);
    check(paintedPixels(c) > w * h / 20, std::string(name) + " paints");
    c.setLookAndFeel(nullptr);
  };

  dm::ui::Slider knob;
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  knob.setValue(0.4);
  paints(knob, 40, 40, "a knob");

  dm::ui::Slider fader;
  fader.setSliderStyle(juce::Slider::LinearVertical);
  fader.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  paints(fader, 24, 120, "a fader");

  dm::ui::LabelledKnob labelled("DRIVE");
  paints(labelled, 48, 60, "a labelled knob");

  dm::ui::GlowButton button;
  button.setButtonText("LOOK");
  button.setClickingTogglesState(true);
  button.setToggleState(true, juce::dontSendNotification);
  paints(button, 48, 22, "a lit lamp button");

  dm::ui::ScreenSwitch screen;
  screen.setButtonText("D");
  paints(screen, 22, 22, "a screen switch");

  dm::ui::SegmentDisplay display("dB");
  display.setReading("-12.5", true);
  paints(display, 80, 22, "a segment readout");

  dm::ui::LevelMeter meter(dm::ui::colours::accent);
  meter.setBounds(0, 0, 12, 160);
  meter.push(0.5f);
  paints(meter, 12, 160, "a level meter");

  dm::ui::ActivityLamp lamp(dm::ui::colours::accent);
  lamp.push(1.0f);
  paints(lamp, 14, 14, "an activity lamp");

  dm::ui::StereoOutputMeter output;
  output.setBounds(0, 0, 200, 16);
  output.push(0.5f, 0.25f);
  paints(output, 200, 16, "the stereo meter");

  check(dm::ui::logoMakersMark() != nullptr, "the maker's mark parses");
}

void testPaintCache() {
  section("The paint cache keeps two looks");

  juce::Component c;
  c.setBounds(0, 0, 10, 10);

  juce::Image image(juce::Image::ARGB, 10, 10, true);
  juce::Graphics g(image);

  dm::ui::PaintCache cache;
  int draws = 0;
  const auto draw = [&](juce::Graphics &) { ++draws; };

  const auto lit = cache.paint(g, c, dm::ui::LookKey().add(true), draw);
  const auto unlit = cache.paint(g, c, dm::ui::LookKey().add(false), draw);
  check(draws == 2, "two new looks are each drawn once");
  check(lit != unlit, "the two looks are kept apart");

  check(cache.paint(g, c, dm::ui::LookKey().add(true), draw) == lit &&
            cache.paint(g, c, dm::ui::LookKey().add(false), draw) == unlit &&
            draws == 2,
        "switching between them draws neither again");

  cache.paint(g, c, dm::ui::LookKey().add(3), draw);
  cache.paint(g, c, dm::ui::LookKey().add(true), draw);
  check(draws == 4, "a third look puts out the oldest");
}

void testGrainGoesWithTheLookAndFeel() {
  section("The grain goes with the last look and feel");

  const auto before = dm::ui::grainTileBuildCount();
  {
    dm::ui::LookAndFeel lnf;
    dm::ui::grainTile();
    dm::ui::grainTile();
  }
  check(dm::ui::grainTileBuildCount() == before + 1,
        "one tile is built while a look and feel holds it");

  {
    dm::ui::LookAndFeel lnf;
    dm::ui::grainTile();
  }
  check(dm::ui::grainTileBuildCount() == before + 2,
        "it is built again once the last one has gone");
}

/// The colour of one pixel of a component drawn on its own.
juce::Colour pixelAt(juce::Component &c, int x, int y) {
  juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
  {
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
  }
  return image.getPixelAt(x, y);
}

void testLooksAPluginCanChange() {
  section("Looks a plugin can change");

  dm::ui::LookAndFeel lnf;
  const juce::Colour red{0xffff3020};

  dm::ui::SegmentDisplay display("");
  display.setLookAndFeel(&lnf);
  display.setBounds(0, 0, 60, 24);
  display.setReading("888", true);
  const auto cyan = pixelAt(display, 30, 12);
  display.setLampColour(red);
  check(display.getLampColour() == red, "a readout keeps its lamp colour");
  const auto lit = pixelAt(display, 30, 12);
  check(lit.getRed() > lit.getBlue() && cyan.getBlue() > cyan.getRed(),
        "and lights in it rather than the accent");
  display.setLookAndFeel(nullptr);

  // A full knob in green, looked at just inside its edge where the ring
  // starts. Lit green with the ring, and low in green on a ringless knob.
  const auto ringAt = [&](bool ringless) {
    dm::ui::Slider knob;
    knob.setLookAndFeel(&lnf);
    knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    knob.setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::lime);
    knob.getProperties().set("ringless", ringless);
    knob.setValue(knob.getMaximum());
    knob.setBounds(0, 0, 80, 80);

    const auto angle = knob.getRotaryParameters().startAngleRadians;
    const auto r = 39.0f * 0.94f;
    const auto pixel =
        pixelAt(knob, juce::roundToInt(40.0f + r * std::sin(angle)),
                juce::roundToInt(40.0f - r * std::cos(angle)));
    knob.setLookAndFeel(nullptr);
    return pixel;
  };

  const auto ringed = ringAt(false);
  const auto bare = ringAt(true);
  check(ringed.getGreen() > 150 && ringed.getRed() < 100,
        "a knob's ring lights in its colour");
  check(bare.getGreen() < 100, "a ringless knob has no ring");

  dm::ui::StereoOutputMeter meter;
  check(meter.lampColourAt(0.5f) == dm::ui::colours::accent &&
            meter.lampColourAt(1.0f) == dm::ui::colours::muteOn,
        "the stereo meter keeps its colours unless told");

  meter.setLampColours(red, juce::Colours::yellow, juce::Colours::white);
  check(meter.lampColourAt(0.5f) == red &&
            meter.lampColourAt(1.0f) == juce::Colours::white,
        "and takes the ones it is given");

  meter.setVertical(true);
  meter.setBounds(0, 0, 20, 160);
  check(meter.barBounds() == juce::Rectangle<int>(4, 0, 16, 160),
        "standing, its scale runs down the left");

  // Half of full scale lights most of the way up, short of the top.
  for (int i = 0; i < 4; ++i)
    meter.push(0.5f, 0.5f);

  const auto bottom = pixelAt(meter, 8, 154);
  const auto top = pixelAt(meter, 8, 5);
  check(bottom.getRed() > 200 && bottom.getGreen() < 120,
        "it lights from the bottom");
  check(top.getBrightness() < 0.4f, "and not to the top");
}

/// A channel of the kind a plugin builds: its background, then the light its
/// controls give off, then the controls.
struct LitChannel : juce::Component {
  const juce::Component *cover = nullptr;

  void paint(juce::Graphics &g) override {
    dm::ui::paintChannelBackground(*this, g, getLocalBounds(),
                                   dm::ui::colours::channel);
    dm::ui::paintControlLight(*this, g, cover);
  }
};

/// The whole channel painted, children included.
juce::Image picture(juce::Component &c) {
  juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
  juce::Graphics g(image);
  c.paintEntireComponent(g, false);
  return image;
}

/// How far apart two colours are, as the largest difference of a channel.
int apart(juce::Colour a, juce::Colour b) {
  return juce::jmax(std::abs(a.getRed() - b.getRed()),
                    std::abs(a.getGreen() - b.getGreen()),
                    std::abs(a.getBlue() - b.getBlue()));
}

/// The average colour along row @p y from @p x0 to @p x1, inclusive.
juce::Colour rowAverage(const juce::Image &image, int y, int x0, int x1) {
  int r = 0, g = 0, b = 0;
  for (int x = x0; x <= x1; ++x) {
    const auto c = image.getPixelAt(x, y);
    r += c.getRed();
    g += c.getGreen();
    b += c.getBlue();
  }
  const auto n = x1 - x0 + 1;
  return juce::Colour((juce::uint8)((r + n / 2) / n),
                      (juce::uint8)((g + n / 2) / n),
                      (juce::uint8)((b + n / 2) / n));
}

/// A knob turned or a lamp switched repaints the panel as far as its light
/// reaches, and nothing else does.
void testLightRepaint() {
  section("Repainting a control's light");

  dm::ui::LookAndFeel lnf;
  LitChannel channel;
  channel.setLookAndFeel(&lnf);
  channel.setBounds(0, 0, 40, 200);

  dm::ui::Slider knob;
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  knob.setValue(knob.getMaximum());
  knob.setBounds(6, 40, 28, 28);
  channel.addAndMakeVisible(knob);

  dm::ui::GlowButton lamp;
  lamp.setClickingTogglesState(true);
  lamp.setBounds(10, 120, 20, 12);
  channel.addAndMakeVisible(lamp);

  // A knob inside a group, as a labelled knob is.
  juce::Component group;
  group.setBounds(0, 150, 40, 40);
  dm::ui::Slider inner;
  inner.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  inner.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  inner.setBounds(10, 5, 20, 20);
  group.addAndMakeVisible(inner);
  channel.addAndMakeVisible(group);

  check(dm::ui::repaintChangedLight(channel).isEmpty(),
        "unlit, nothing is repainted");

  lnf.setPanelLit(true);
  check(dm::ui::repaintChangedLight(channel).isEmpty(),
        "the first look only takes note of each control");
  check(dm::ui::repaintChangedLight(channel).isEmpty(),
        "and with nothing changed, nothing is repainted");

  knob.setValue(knob.getMinimum());
  const auto turned = dm::ui::repaintChangedLight(channel).getBounds();
  check(turned.contains(knob.getBounds().expanded(6)),
        "a knob turned repaints past its bounds, where its glow reaches (" +
            turned.toString().toStdString() + ")");
  check(dm::ui::repaintChangedLight(channel).isEmpty(), "and only once");

  lamp.setToggleState(true, juce::dontSendNotification);
  const auto on = dm::ui::repaintChangedLight(channel).getBounds();
  check(on.contains(lamp.getBounds().expanded(8)),
        "a lamp switched on repaints round its cap (" +
            on.toString().toStdString() + ")");

  lamp.setToggleState(false, juce::dontSendNotification);
  check(!dm::ui::repaintChangedLight(channel).isEmpty(),
        "and so does one switched off");

  knob.getProperties().set("unlit", true);
  check(!dm::ui::repaintChangedLight(channel).isEmpty(),
        "a knob whose ring goes dark repaints its glow away");

  inner.setValue(inner.getMaximum());
  const auto deep = dm::ui::repaintChangedLight(channel).getBounds();
  check(deep.contains(channel.getLocalArea(&group, inner.getBounds())),
        "a knob inside a group is followed too, in the panel's coordinates");

  knob.setTopLeftPosition(6, 44);
  check(dm::ui::repaintChangedLight(channel).isEmpty(),
        "a knob that only moves, as in a scroll, repaints nothing more");

  channel.setLookAndFeel(nullptr);
}

void testLitPanel() {
  section("A lit panel");

  dm::ui::LookAndFeel lnf;
  check(!lnf.isPanelLit(), "the panel is unlit unless a plugin asks");

  LitChannel channel;
  channel.setLookAndFeel(&lnf);
  channel.setBounds(0, 0, 40, 200);

  dm::ui::Slider knob;
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  knob.setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::lime);
  knob.setValue(knob.getMaximum());
  knob.setBounds(6, 40, 28, 28);
  channel.addAndMakeVisible(knob);

  dm::ui::ActivityLamp lamp(dm::ui::colours::accent);
  lamp.setBounds(0, 70, 40, 12);
  lamp.setBackdrop(dm::ui::channelBackgroundAt(dm::ui::colours::channel, 76,
                                               channel.getHeight()));
  channel.addAndMakeVisible(lamp);

  // Just left of the knob, where only glow reaches, and just below it to the
  // right, where its shadow falls. Both outside the knob's own bounds.
  const juce::Point<int> beside(5, 54), under(24, 68);

  const auto withAndWithout = [&]() {
    knob.setVisible(true);
    const auto with = picture(channel);
    knob.setVisible(false);
    const auto without = picture(channel);
    knob.setVisible(true);
    return std::make_pair(with, without);
  };

  {
    const auto [with, without] = withAndWithout();
    check(with.getPixelAt(beside.x, beside.y) ==
                  without.getPixelAt(beside.x, beside.y) &&
              with.getPixelAt(under.x, under.y) ==
                  without.getPixelAt(under.x, under.y),
          "unlit, a knob paints nothing outside its bounds");
  }

  // Low on the channel, clear of the knob and the lamp, where the light has
  // turned to shade.
  const juce::Point<int> ground(20, 190);

  // Averaged over a patch round the point, since the lit panel's texture
  // lifts and deepens single pixels.
  const auto groundAround = [&ground](const juce::Image &image) {
    float sum = 0.0f;
    for (int y = ground.y - 4; y <= ground.y + 4; ++y)
      for (int x = ground.x - 6; x <= ground.x + 6; ++x)
        sum += image.getPixelAt(x, y).getBrightness();
    return sum / (9.0f * 13.0f);
  };
  const auto unlitGround = groundAround(picture(channel));

  lnf.setPanelLit(true);
  check(lnf.isPanelLit() && dm::ui::isPanelLit(channel),
        "and a plugin can light it");

  check(groundAround(picture(channel)) < unlitGround,
        "lit, the ground in the shade is darker");

  {
    const auto [with, without] = withAndWithout();
    const auto glow = with.getPixelAt(beside.x, beside.y);
    const auto plain = without.getPixelAt(beside.x, beside.y);
    check(glow.getGreen() > plain.getGreen() &&
              glow.getGreen() - plain.getGreen() >
                  glow.getRed() - plain.getRed(),
          "lit, a full ring throws its colour past the knob's bounds");

    check(apart(with.getPixelAt(0, 54), without.getPixelAt(0, 54)) <= 1 &&
              apart(with.getPixelAt(39, 54), without.getPixelAt(39, 54)) <= 1,
          "the glow fades out before the channel's edges");
  }

  knob.getProperties().set("unlit", true);
  {
    const auto [with, without] = withAndWithout();
    check(apart(with.getPixelAt(beside.x, beside.y),
                without.getPixelAt(beside.x, beside.y)) <= 1,
          "a dark ring gives no glow");

    // With no glow in the way, the shadow alone darkens the panel below and
    // to the right of the knob.
    check(with.getPixelAt(under.x, under.y).getBrightness() <
              without.getPixelAt(under.x, under.y).getBrightness(),
          "and a knob's shadow falls past its bounds");
  }
  knob.getProperties().remove("unlit");

  // A cap over the top of the channel, in front of the knob and hiding it,
  // as a header hides the rows scrolled under it. It is too narrow to reach
  // the pixel beside the knob, so any change there would be the knob's light.
  {
    juce::Component cap;
    cap.setBounds(8, 30, 24, 50);
    channel.addChildComponent(cap);
    channel.cover = &cap;

    const auto [with, without] = withAndWithout();
    check(with.getPixelAt(beside.x, beside.y) ==
              without.getPixelAt(beside.x, beside.y),
          "a knob behind a cap gives no light");

    // Brought in front of the cap, the knob is seen and lights the panel.
    knob.toFront(false);
    const auto [front, plain] = withAndWithout();
    check(front.getPixelAt(beside.x, beside.y) !=
              plain.getPixelAt(beside.x, beside.y),
          "and one in front of the cap still does");

    channel.cover = nullptr;
    channel.removeChildComponent(&cap);
    knob.toBack();
  }

  // The lamp is opaque, so it paints its own backdrop. Lit, that is the
  // channel's own, light and shadow included, so it matches what the channel
  // shows there with the lamp gone. The texture's lines run through it, so a
  // stretch of row on each side of the glass is compared on average.
  {
    const auto with = picture(channel);
    lamp.setVisible(false);
    const auto without = picture(channel);
    lamp.setVisible(true);
    check(apart(rowAverage(with, 71, 1, 8), rowAverage(without, 71, 1, 8)) <=
                  1 &&
              apart(rowAverage(with, 71, 30, 38),
                    rowAverage(without, 71, 30, 38)) <= 1,
          "an opaque lamp shows the channel's background behind it");
  }

  // The backdrop is a picture kept by the look and feel, painted again only
  // when the light behind the lamp changes.
  {
    picture(channel);
    const auto held = lnf.backdropCount();
    picture(channel);
    check(held > 0 && lnf.backdropCount() == held,
          "a lamp painted again copies the picture it already has");

    // The knob's glow reaches into the lamp's bounds, so a new value is a new
    // picture, and that one still matches the channel.
    knob.setValue(knob.getMinimum());
    const auto with = picture(channel);
    check(lnf.backdropCount() > held,
          "a knob whose light falls on the lamp gives it a new picture");

    lamp.setVisible(false);
    const auto without = picture(channel);
    lamp.setVisible(true);
    check(apart(rowAverage(with, 71, 1, 8), rowAverage(without, 71, 1, 8)) <=
                  1 &&
              apart(rowAverage(with, 71, 30, 38),
                    rowAverage(without, 71, 30, 38)) <= 1,
          "and the new picture shows the channel as it now is");

    knob.setValue(knob.getMaximum());
  }

  // The glass is smooth: the panel's texture stops at the lamp's face, so an
  // unlit lamp is one colour across its middle.
  {
    const auto image = picture(channel);
    const auto middle = image.getPixelAt(20, 76);
    bool even = true;
    for (int y = 75; y <= 77; ++y)
      for (int x = 18; x <= 22; ++x)
        even = even && apart(image.getPixelAt(x, y), middle) <= 1;
    check(even, "an unlit lamp's glass shows none of the panel's texture");
  }

  lnf.setPanelLit(false);
  {
    const auto flat = dm::ui::channelBackgroundAt(dm::ui::colours::channel, 76,
                                                  channel.getHeight());
    const auto corner = picture(channel).getPixelAt(1, 71);
    check(apart(corner, flat) == 0,
          "and unlit it paints its own flat backdrop as before");
  }

  channel.setLookAndFeel(nullptr);
}

/// A plain panel painted one grey, so anything the mark adds shows.
struct GreyPanel : juce::Component {
  void paint(juce::Graphics &g) override {
    g.fillAll(juce::Colour(0xff404040));
  }
};

/// The key light on a flat panel: it only gets darker from the window's top
/// left corner to its bottom right, and it runs in straight bands across the
/// way the knob shadows fall.
void testKeyLightFalls() {
  section("The key light");

  dm::ui::LookAndFeel lnf;
  lnf.setPanelLit(true);

  juce::Component window;
  window.setLookAndFeel(&lnf);
  window.setBounds(0, 0, 600, 450);

  juce::Image image(juce::Image::RGB, window.getWidth(), window.getHeight(),
                    true);
  {
    juce::Graphics g(image);
    g.fillAll(dm::ui::colours::channel);
    dm::ui::paintPanelLight(window, g, window.getLocalBounds());
  }

  const auto level = [&image](float x, float y) {
    const auto c = image.getPixelAt(
        juce::jlimit(0, image.getWidth() - 1, juce::roundToInt(x)),
        juce::jlimit(0, image.getHeight() - 1, juce::roundToInt(y)));
    return c.getRed() + c.getGreen() + c.getBlue();
  };

  // Along the diagonal, in forty steps, each against the darkest before it.
  // One level of rounding up is allowed per colour channel.
  int rises = 0;
  int last = level(0.0f, 0.0f);
  int darkest = last;
  const int first = last;

  for (int i = 1; i <= 40; ++i) {
    const auto t = (float)i / 40.0f;
    last = level(t * 599.0f, t * 449.0f);
    if (last > darkest + 3)
      ++rises;
    darkest = juce::jmin(darkest, last);
  }

  check(rises == 0, "it never gets lighter towards the bottom right");
  check(last < first - 12, "and it is darker at the bottom right than the "
                           "top left");

  // Across the light, at right angles to the way the shadows fall (0.22
  // across, 0.34 down), the panel is the same.
  int bent = 0;

  for (const auto start :
       {juce::Point<float>(100.0f, 300.0f), juce::Point<float>(200.0f, 350.0f),
        juce::Point<float>(150.0f, 200.0f)}) {
    const int here = level(start.x, start.y);
    const auto length = std::hypot(0.34f, 0.22f);

    for (float k = 40.0f; k <= 160.0f; k += 40.0f) {
      const int there =
          level(start.x + k * 0.34f / length, start.y - k * 0.22f / length);
      if (std::abs(there - here) > 3)
        ++bent;
    }
  }

  check(bent == 0, "it runs in straight bands along the shadows");

  window.setLookAndFeel(nullptr);
}

/// Whether two pictures of the same size match pixel for pixel.
bool samePicture(const juce::Image &a, const juce::Image &b) {
  if (a.getBounds() != b.getBounds())
    return false;

  for (int y = 0; y < a.getHeight(); ++y)
    for (int x = 0; x < a.getWidth(); ++x)
      if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
        return false;

  return true;
}

/// A drag of the window's corner is painted unlit, and the light comes back
/// once it stops. A window that opens, or changes size once, stays lit.
void testLightOffWhileResizing() {
  section("Resizing a lit window");

  dm::ui::LookAndFeel lnf;
  lnf.setPanelLit(true);

  LitChannel window;
  window.setLookAndFeel(&lnf);

  dm::ui::Slider knob;
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  knob.setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::lime);
  knob.setValue(knob.getMaximum());
  knob.setBounds(6, 40, 28, 28);
  window.addAndMakeVisible(knob);

  // The same window painted by a look and feel of its own, lit or not, to
  // compare with.
  const auto paintedBy = [&](bool lit, int width) {
    dm::ui::LookAndFeel other;
    other.setPanelLit(lit);
    LitChannel copy;
    copy.setLookAndFeel(&other);
    dm::ui::Slider twin;
    twin.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    twin.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    twin.setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::lime);
    twin.setValue(twin.getMaximum());
    twin.setBounds(knob.getBounds());
    copy.addAndMakeVisible(twin);
    copy.setSize(width, 200);
    auto image = picture(copy);
    copy.removeChildComponent(&twin);
    copy.setLookAndFeel(nullptr);
    return image;
  };

  const auto resizeTo = [&](int width) {
    window.setSize(width, 200);
    lnf.windowResized(window);
  };

  // Made, then sized again straight away, as a host may do.
  resizeTo(60);
  resizeTo(64);
  check(lnf.isPanelLit() && !lnf.isResizing(),
        "a window that opens is lit, sized twice at once");

  juce::Thread::sleep(dm::ui::LookAndFeel::openSettleMs + 50);

  resizeTo(66);
  check(lnf.isPanelLit(), "a single change of size stays lit");

  resizeTo(70);
  check(!lnf.isPanelLit() && lnf.isResizing(),
        "a second one straight after starts a drag, unlit");
  check(!dm::ui::isPanelLit(window), "and the panel reads unlit");
  check(samePicture(picture(window), paintedBy(false, 70)),
        "and paints as an unlit panel does");

  // Laid out again at the same size, which is no resize.
  lnf.windowResized(window);
  check(lnf.isResizing(), "laying out at the same size changes nothing");

  // What the timer does once resizes stop.
  lnf.endResize();
  check(lnf.isPanelLit() && !lnf.isResizing(),
        "once the drag stops the light comes back");
  check(samePicture(picture(window), paintedBy(true, 70)),
        "and paints as a lit panel does, with nothing kept from the drag");

  lnf.endResize();
  check(lnf.isPanelLit(), "ending it twice does no harm");

  // A step that comes later than the light would come back, as on a window
  // slow to paint, is still part of the drag.
  juce::Thread::sleep(dm::ui::LookAndFeel::resizeQuietMs + 100);
  resizeTo(72);
  check(lnf.isResizing(), "a drag whose steps are slow to paint still counts");
  lnf.endResize();

  lnf.setPanelLit(false);
  resizeTo(74);
  resizeTo(78);
  check(!lnf.isResizing(), "an unlit panel ignores resizes");

  window.removeChildComponent(&knob);
  window.setLookAndFeel(nullptr);
}

/// A lit panel can lay the brushed texture over itself, with its lines
/// running down or across, copied from a tile by the panel's place, so panels
/// side by side differ and the texture moves with what a viewport scrolls.
void testPanelTexture() {
  section("The texture on any panel");

  dm::ui::LookAndFeel lnf;

  juce::Component panel;
  panel.setLookAndFeel(&lnf);
  panel.setBounds(0, 0, 300, 80);

  const auto paintIt = [&](bool across, float corner) {
    juce::Image image(juce::Image::RGB, panel.getWidth(), panel.getHeight(),
                      true);
    juce::Graphics g(image);
    g.fillAll(dm::ui::colours::panel);
    dm::ui::paintPanelTexture(panel, g, panel.getLocalBounds(), across, corner);
    return image;
  };

  // How much each pixel differs from the next one along a row and down a
  // column, added up. Streaks running across change little along a row.
  const auto steps = [](const juce::Image &image) {
    long along = 0, down = 0;
    for (int y = 0; y + 1 < image.getHeight(); ++y)
      for (int x = 0; x + 1 < image.getWidth(); ++x) {
        const auto c = image.getPixelAt(x, y);
        along += apart(c, image.getPixelAt(x + 1, y));
        down += apart(c, image.getPixelAt(x, y + 1));
      }
    return std::make_pair(along, down);
  };

  const auto plain = paintIt(true, 0.0f);
  check(samePicture(plain, paintIt(false, 0.0f)) &&
            plain.getPixelAt(150, 40) == dm::ui::colours::panel,
        "an unlit panel has no texture");

  lnf.setPanelLit(true);

  const auto across = paintIt(true, 0.0f);
  check(!samePicture(across, plain), "a lit panel has it");

  const auto [alongRows, downColumns] = steps(across);
  check(alongRows * 2 < downColumns, "the streaks run across when asked");

  const auto down = paintIt(false, 0.0f);
  const auto [alongRows2, downColumns2] = steps(down);
  check(downColumns2 * 2 < alongRows2, "and down otherwise");

  check(lnf.tileCount() == 2, "one tile for each direction");
  check(samePicture(paintIt(true, 0.0f), across) && lnf.tileCount() == 2,
        "and painting again copies the kept tile");

  // Two channels side by side, inside a holder the size of both.
  {
    juce::Component holder, left, right;
    holder.setLookAndFeel(&lnf);
    holder.setBounds(0, 0, 80, 200);
    left.setBounds(0, 0, 40, 200);
    right.setBounds(40, 0, 40, 200);
    holder.addAndMakeVisible(left);
    holder.addAndMakeVisible(right);

    const auto channel = [](juce::Component &c) {
      juce::Image image(juce::Image::RGB, c.getWidth(), c.getHeight(), true);
      juce::Graphics g(image);
      g.fillAll(dm::ui::colours::channel);
      dm::ui::paintPanelTexture(c, g, c.getLocalBounds());
      return image;
    };

    check(!samePicture(channel(left), channel(right)),
          "channels side by side each show lines of their own");

    // A channel's kept picture holds its own lines, the same as laying them
    // fresh over its plain picture, so each channel keeps one and painting
    // again reuses it.
    const auto kept = [](juce::Component &c) {
      juce::Image image(juce::Image::RGB, c.getWidth(), c.getHeight(), true);
      juce::Graphics g(image);
      dm::ui::paintChannelBackground(c, g, c.getLocalBounds(),
                                     dm::ui::colours::channel);
      return image;
    };
    const auto fresh = [](juce::Component &c) {
      juce::Image ground(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
      {
        juce::Graphics g(ground);
        dm::ui::paintChannelBackground(g, c.getLocalBounds(),
                                       dm::ui::colours::channel);
      }
      juce::Image image(juce::Image::RGB, c.getWidth(), c.getHeight(), true);
      juce::Graphics g(image);
      g.drawImageAt(ground, 0, 0);
      dm::ui::paintPanelTexture(c, g, c.getLocalBounds());
      dm::ui::paintPanelLight(c, g, c.getLocalBounds());
      return image;
    };
    const auto held = lnf.backgroundCount();
    check(samePicture(kept(left), fresh(left)) &&
              samePicture(kept(right), fresh(right)),
          "a channel's kept picture holds its own lines");
    check(lnf.backgroundCount() == held + 2,
          "and each channel side by side keeps a picture of its own");
    kept(left);
    kept(right);
    check(lnf.backgroundCount() == held + 2, "which painting again reuses");

    // In a viewport, a scroll moves the channel and its lines together.
    juce::Viewport viewport;
    viewport.setLookAndFeel(&lnf);
    viewport.setBounds(0, 0, 60, 200);
    viewport.setViewedComponent(&holder, false);
    const auto before = channel(right);
    viewport.setViewPosition(30, 0);
    check(samePicture(channel(right), before),
          "and a channel keeps its lines when it scrolls");
    viewport.setViewedComponent(nullptr, false);
    viewport.setLookAndFeel(nullptr);

    holder.removeAllChildren();
    holder.setLookAndFeel(nullptr);
  }

  const auto rounded = paintIt(true, 8.0f);
  check(rounded.getPixelAt(0, 0) == dm::ui::colours::panel &&
            rounded.getPixelAt(150, 40) == across.getPixelAt(150, 40),
        "a rounded corner keeps it inside the corners");

  // The texture follows the light while a window is being resized.
  lnf.windowResized(panel);
  juce::Thread::sleep(dm::ui::LookAndFeel::openSettleMs + 50);
  panel.setSize(310, 80);
  lnf.windowResized(panel);
  panel.setSize(300, 80);
  lnf.windowResized(panel);
  check(lnf.isResizing() && samePicture(paintIt(true, 0.0f), plain),
        "and it is left out during a drag");
  lnf.endResize();

  panel.setLookAndFeel(nullptr);
}

void testKeyboardFocus() {
  section("Keyboard focus");

  dm::ui::Slider knob;
  knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
  knob.setRange(0.0, 10.0, 1.0);
  knob.setValue(5.0);

  check(!knob.isLeftRightPassedOn() &&
            knob.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) &&
            knob.getValue() < 5.0,
        "a knob changes its value with Left, as JUCE's does");

  knob.setValue(5.0);
  knob.setLeftRightPassedOn(true);
  check(!knob.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)) &&
            !knob.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) &&
            juce::exactlyEqual(knob.getValue(), 5.0),
        "with Left and Right passed on, it leaves them to its panel");
  check(knob.keyPressed(juce::KeyPress(juce::KeyPress::upKey)) &&
            knob.getValue() > 5.0,
        "and still changes its value with Up");

  // A panel with a button, and a strip inside it that scrolls a second button
  // half out of sight past its right edge.
  GreyPanel window;
  window.setSize(200, 100);

  juce::TextButton button;
  button.setBounds(50, 30, 40, 20);
  window.addAndMakeVisible(button);

  GreyPanel strip;
  strip.setBounds(120, 10, 60, 80);
  window.addAndMakeVisible(strip);

  juce::TextButton hidden;
  hidden.setBounds(40, 20, 40, 20);
  strip.addAndMakeVisible(hidden);

  dm::ui::FocusIndicator mark;
  window.addAndMakeVisible(mark);

  bool clicks = true, childClicks = true;
  mark.getInterceptsMouseClicks(clicks, childClicks);
  check(mark.getBounds() == window.getLocalBounds() && !clicks &&
            mark.shownFor() == nullptr && mark.markArea().isEmpty(),
        "the mark covers its window, takes no clicks and starts put away");

  const auto before = picture(window);
  mark.showFor(button);
  const auto with = picture(window);

  check(mark.shownFor() == &button &&
            mark.markArea() ==
                button.getBounds().expanded(dm::ui::FocusIndicator::kReach),
        "shown for a control, it stands round the control's bounds");

  // On the left arm of the corner at the button's top left, and the middle of
  // its top edge, which corners leave alone.
  const auto corner = with.getPixelAt(48, 33);
  check(corner.getBrightness() > 0.8f,
        "and draws a white corner just outside it");
  check(with.getPixelAt(70, 28) == before.getPixelAt(70, 28),
        "and leaves the middle of each side as it was");

  mark.hide();
  const auto after = picture(window);
  bool same = true;
  for (int y = 0; y < window.getHeight(); ++y)
    for (int x = 0; x < window.getWidth(); ++x)
      same = same && after.getPixelAt(x, y) == before.getPixelAt(x, y);
  check(same && mark.shownFor() == nullptr,
        "put away, it leaves the window as it was");

  mark.showFor(hidden);
  const auto seen = mark.markArea();
  check(!seen.isEmpty() && seen.getRight() <= strip.getRight() &&
            seen.getX() == strip.getX() + 40 - dm::ui::FocusIndicator::kReach,
        "a control half out of its strip is marked only as far as it shows");

  hidden.setTopLeftPosition(70, 20);
  check(mark.markArea().isEmpty(),
        "and one scrolled right out of sight is not marked");

  mark.hide();
  hidden.setTopLeftPosition(40, 20);

  // JUCE gives the focus back to the control that last had it when the window
  // gets it back, as it does when a menu closes, with no button down.
  mark.focusMoved(&button, true);
  check(mark.shownFor() == nullptr,
        "a click that gives a control the focus shows no mark");

  mark.focusMoved(nullptr, false);
  mark.focusMoved(&button, false);
  check(mark.shownFor() == nullptr,
        "nor does the focus coming back to it when a menu closes");

  mark.focusMoved(&hidden, false);
  check(mark.shownFor() == &hidden,
        "the keyboard moving the focus on shows the mark");

  mark.focusMoved(&button, false);
  check(mark.shownFor() == &button,
        "and moving it back to the clicked control shows it there");

  juce::TextButton dialog;
  mark.focusMoved(&button, true);
  mark.focusMoved(&dialog, false);
  mark.focusMoved(&button, false);
  check(mark.shownFor() == nullptr,
        "a window of its own closing gives the focus back without a mark");

  mark.focusMoved(&button, true);
  mark.showFor(button);
  mark.focusMoved(nullptr, false);
  mark.focusMoved(&button, false);
  check(mark.shownFor() == &button,
        "once the plugin marks the clicked control, the focus coming back "
        "keeps the mark");

  mark.hide();
}

void testRecessStaysOutside() {
  section("A recess leaves its opening alone");

  // A plain panel with a recess drawn on it and no face over it, which is what
  // a faint tint over a hole shows.
  const auto panel = juce::Colour(0xff1e2126);
  juce::Image image(juce::Image::ARGB, 40, 40, true);
  {
    juce::Graphics g(image);
    g.fillAll(panel);
    dm::ui::paintRecess(g, {10.0f, 10.0f, 20.0f, 20.0f}, 3.0f);
  }

  // The opening's rounded corners leave three pixels at each corner to the
  // lip.
  bool inside = true;
  for (int y = 10; y < 30; ++y)
    for (int x = 10; x < 30; ++x) {
      const bool corner = (x < 13 || x > 26) && (y < 13 || y > 26);
      inside = inside && (corner || image.getPixelAt(x, y) == panel);
    }
  check(inside, "every pixel inside the opening is the panel's own");

  const auto brightness = [&](int x, int y) {
    return image.getPixelAt(x, y).getPerceivedBrightness();
  };
  const auto ground = panel.getPerceivedBrightness();

  check(brightness(9, 20) < ground && brightness(20, 9) < ground,
        "the edge along the top and the left is in shadow");
  check(brightness(30, 20) > ground && brightness(20, 30) > ground,
        "the edge along the bottom and the right is lit");
  check(image.getPixelAt(5, 20) == panel && image.getPixelAt(35, 20) == panel,
        "and the panel beyond the lip is untouched");

  // A deeper recess, where the corners are wide enough to see the shadow
  // reach round them.
  juce::Image deep(juce::Image::ARGB, 40, 40, true);
  {
    juce::Graphics g(deep);
    g.fillAll(panel);
    dm::ui::paintRecess(g, {10.0f, 10.0f, 20.0f, 20.0f}, 3.0f, 4.0f);
  }
  const auto deepBrightness = [&](int x, int y) {
    return deep.getPixelAt(x, y).getPerceivedBrightness();
  };
  check(deepBrightness(25, 8) < ground && deepBrightness(8, 25) < ground,
        "the shadow reaches round the top right and bottom left corners");
  check(deepBrightness(31, 20) > ground && deepBrightness(20, 31) > ground,
        "and the bottom and right edges stay lit");
}

void testAverageColour() {
  section("The colour under a lamp's glass");

  // Stripes one pixel wide in a picture drawn at twice its size, so every
  // pixel of the glass maps onto two of the picture's.
  juce::Image stripes(juce::Image::ARGB, 20, 20, true);
  for (int y = 0; y < 20; ++y)
    for (int x = 0; x < 20; ++x)
      stripes.setPixelAt(x, y,
                         x % 2 == 0 ? juce::Colour(0xff102030)
                                    : juce::Colour(0xff304050));

  const auto mean = dm::ui::averageColour(stripes, {0.0f, 0.0f, 10.0f, 10.0f},
                                          {2.0f, 2.0f, 4.0f, 4.0f});
  check(mean == juce::Colour(0xff203040),
        "light and dark stripes average to the colour between them");

  check(dm::ui::averageColour({}, {0.0f, 0.0f, 10.0f, 10.0f},
                              {2.0f, 2.0f, 4.0f, 4.0f}) == juce::Colour(),
        "and no picture gives no colour");
}

void testRaisedCaps() {
  section("An unlit cap stands above the panel");

  using LF = dm::ui::LookAndFeel;

  // A cap drawn into a larger picture, so the margin round it shows anything
  // drawn outside the button.
  const juce::Rectangle<float> bounds(6.0f, 6.0f, 48.0f, 22.0f);
  const auto lamp = dm::ui::colours::accent;

  const auto draw = [&](bool on, bool down) {
    juce::Image image(juce::Image::ARGB, 60, 34, true);
    juce::Graphics g(image);
    LF::drawLampCap(g, bounds, lamp, on, false, down, LF::LampGang::Alone);
    return image;
  };

  const auto brightness = [](const juce::Image &image, int x, int y) {
    return image.getPixelAt(x, y).getPerceivedBrightness();
  };

  const auto cap = LF::lampCapBounds(bounds, LF::LampGang::Alone);
  const auto raised = draw(false, false);
  const auto pressed = draw(false, true);
  const auto lit = draw(true, false);
  const auto litPressed = draw(true, true);

  // On the bevel under the cap's bottom right corner, where its shadow falls.
  const int shadowX = (int)cap.getRight();
  const int shadowY = (int)cap.getBottom();

  check(brightness(raised, shadowX, shadowY) <
            brightness(pressed, shadowX, shadowY) - 0.01f,
        "an unlit cap casts a shadow on the bevel below it, which a finger on "
        "it takes away");
  check(lit.getPixelAt(shadowX, shadowY) ==
            litPressed.getPixelAt(shadowX, shadowY),
        "a lit cap casts none");

  // The line of light along the top, a row inside the cap's edge.
  const int middle = (int)cap.getCentreX();
  const int top = (int)cap.getY() + 1;

  check(brightness(raised, middle, top) >
            brightness(raised, middle, top + 1) + 0.03f,
        "an unlit cap's top edge catches the light");
  check(brightness(lit, middle, top) <=
            brightness(lit, middle, top + 1) + 0.03f,
        "a lit cap's does not");

  // Nothing outside the button.
  bool outside = true;

  for (int y = 0; y < raised.getHeight(); ++y)
    for (int x = 0; x < raised.getWidth(); ++x)
      if (!bounds.contains((float)x + 0.5f, (float)y + 0.5f) &&
          raised.getPixelAt(x, y).getAlpha() != 0)
        outside = false;

  check(outside, "the shadow stays inside the moulding");
}

void testHelpers() {
  section("Helpers");

  check(dm::ui::SegmentDisplay::squeeze("Cassette", 4) == "CSST",
        "a name is squeezed by its spaces and vowels, then cut");
  check(dm::ui::SegmentDisplay::squeeze("Off", 4) == "OFF ",
        "a short name is padded to the cells");
  check(dm::ui::meterSegments(240) == 16, "a meter 240 high has 16 lamps");
}

void testMachineColours() {
  section("Machine colours");

  std::vector<juce::Colour> lit;
  for (int t = 0; t < (int)dm::ClipType::NumTypes; ++t)
    lit.push_back(dm::ui::machineColour((dm::ClipType)t));

  bool distinct = true;
  for (size_t i = 0; i < lit.size(); ++i)
    for (size_t j = i + 1; j < lit.size(); ++j)
      distinct = distinct && lit[i] != lit[j];
  check(distinct, "every machine lights in a colour of its own");

  check(dm::ui::machineColour(dm::ClipType::Console) ==
                juce::Colour(0xfff28057) &&
            dm::ui::machineColour(dm::ClipType::Cassette) ==
                juce::Colour(0xffd49806) &&
            dm::ui::machineColour(dm::ClipType::Preamp) ==
                juce::Colour(0xff2ec184),
        "Console, Cassette and Preamp keep the colours their plugins show");
}

} // namespace

int main() {
  const juce::ScopedJuceInitialiser_GUI juce;

  testControlsPaint();
  testPaintCache();
  testGrainGoesWithTheLookAndFeel();
  testLooksAPluginCanChange();
  testLightRepaint();
  testLitPanel();
  testKeyLightFalls();
  testLightOffWhileResizing();
  testPanelTexture();
  testKeyboardFocus();
  testRecessStaysOutside();
  testAverageColour();
  testRaisedCaps();
  testHelpers();
  testMachineColours();

  std::printf("\n%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}

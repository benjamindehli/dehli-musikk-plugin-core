#include "LookAndFeel.h"
#include "MakersMark.h"

#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace dm::ui {

juce::Font makeFont(float height, bool bold) {
  auto options = juce::FontOptions(height);

  if (bold)
    options = options.withStyle("Bold");

  return juce::Font(options);
}

namespace {
/// How much of the grain shows. Higher and the thin lit edges lose against it.
constexpr float kGrainStrength = 0.020f;

/// The grain tile's side in pixels.
constexpr int kGrainSize = 128;
} // namespace

namespace {
// ---- the lit panel --------------------------------------------------------
// Chosen by eye from renders of the whole window, each judged alone at 1x and
// 2x.

/// The key light's brightest white and darkest black, and how much darker
/// the ground under it is.
constexpr float kKeyLightWhite = 0.0275f;
constexpr float kKeyLightBlack = 0.10f;
constexpr float kLitGroundDarker = 0.10f;

/// A knob's glow at its middle, unlit and at a full ring, and halfway out.
constexpr float kKnobGlowBase = 0.03f;
constexpr float kKnobGlowRing = 0.08f;
constexpr float kKnobGlowMidBase = 0.015f;
constexpr float kKnobGlowMidRing = 0.04f;

/// A lit lamp's glow at its middle and part of the way out.
constexpr float kLampGlow = 0.11f;
constexpr float kLampGlowMid = 0.04f;

/// Which way the light falls, as across and down for each step along it. The
/// knob shadows are moved by these, as fractions of the knob's radius, and the
/// key light runs the same way, so the two agree everywhere on the panel.
constexpr float kLightAcross = 0.22f;
constexpr float kLightDown = 0.34f;

/// Each of the overlapping ellipses of a knob's cast shadow, and its contact
/// shadow.
constexpr float kCastShadowStep = 0.0325f;
constexpr float kContactShadow = 0.175f;

/// The brushed texture: how far along the brushing each line's brightness is
/// averaged, in points, and how much a line one standard deviation bright
/// lifts the panel, or one as dark deepens it, as the alpha of white or black.
/// Deepening takes a larger alpha, since the panel is dark: both move it about
/// two thirds of a level.
constexpr float kBrushSmear = 80.0f;
constexpr float kBrushLift = 0.0022f;
constexpr float kBrushDeepen = 0.020f;

/// The brushed tile, in points: as many lines as kBrushLines side by side and
/// kBrushLength long. kBrushLines is no multiple of a channel's width, so the
/// channels in a window each show lines of their own.
constexpr int kBrushLines = 296;
constexpr int kBrushLength = 640;
} // namespace

namespace {
/// Counted, so a test can see the tile go.
int grainBuilds = 0;
} // namespace

int grainTileBuildCount() { return grainBuilds; }

GrainTile::GrainTile() {
  // Built on first use and shared by every window. See GrainTile for its
  // lifetime.
  ++grainBuilds;

  image = [] {
    juce::Image img(juce::Image::ARGB, kGrainSize, kGrainSize, true);
    juce::Image::BitmapData data(img, juce::Image::BitmapData::writeOnly);

    // Fixed seed, so screenshots can be compared between runs.
    juce::Random rng(0x5EED0001);

    for (int y = 0; y < kGrainSize; ++y) {
      for (int x = 0; x < kGrainSize; ++x) {
        // Signed noise, so the grain both lifts and lowers the surface, and
        // cubed, so most of the tile is nearly clear.
        const auto n = rng.nextFloat() - 0.5f;
        const auto shaped = n * n * n * 8.0f;
        const auto level =
            (juce::uint8)juce::jlimit(0, 255, 128 + (int)(shaped * 255.0f));
        data.setPixelColour(
            x, y,
            juce::Colour(level, level, level).withAlpha(std::abs(shaped)));
      }
    }

    return img;
  }();
}

juce::Image grainTile() {
  // While any look and feel holds the tile, this costs a reference to the tile
  // already built.
  const juce::SharedResourcePointer<GrainTile> held;
  return held->image;
}

void paintGrain(juce::Graphics &g, juce::Rectangle<int> area) {
  if (area.isEmpty())
    return;

  g.setTiledImageFill(grainTile(), 0, 0, kGrainStrength);
  g.fillRect(area);
}

void paintChannelBackground(const juce::Component &c, juce::Graphics &g,
                            juce::Rectangle<int> bounds, juce::Colour base) {
  if (auto *lnf = dynamic_cast<LookAndFeel *>(&c.getLookAndFeel()))
    lnf->drawChannelBackground(c, g, bounds, base);
  else
    paintChannelBackground(g, bounds, base);

  paintPanelLight(c, g, bounds);
}

void LookAndFeel::setPanelLit(bool on) {
  if (on == panelLit)
    return;

  panelLit = on;

  // The texture is in the cached pictures.
  backgrounds.clear();
  backdrops.clear();
  tiles.clear();
}

void LookAndFeel::windowResized(juce::Component &window) {
  // Only a change of size counts. A plugin also lays its window out again at
  // the same size, such as when a section folds, and that is no drag.
  const auto size = window.getBounds().withZeroOrigin();

  if (!panelLit || size == resizedSize)
    return;

  resizedSize = size;

  const auto now = juce::Time::getMillisecondCounter();

  // A window is sized while it is made, and a host may size it again as it
  // takes it, so nothing in its first moments is a drag.
  if (resizedWindow.getComponent() != &window) {
    resizedWindow = &window;
    firstResize = now;
    lastResize = now;
    return;
  }

  const bool settled = now - firstResize >= (juce::uint32)openSettleMs;
  const bool inARun = now - lastResize < (juce::uint32)dragGapMs;

  lastResize = now;

  // The first resize of a run is painted lit, so a single change of size,
  // such as a zoom, never shows unlit.
  if (!settled || (!inARun && !resizing))
    return;

  resizing = true;
  resizeQuiet.startTimer(resizeQuietMs);
}

void LookAndFeel::endResize() {
  resizeQuiet.stopTimer();

  if (!resizing)
    return;

  resizing = false;

  if (auto *window = resizedWindow.getComponent())
    window->repaint();
}

bool isPanelLit(const juce::Component &c) {
  const auto *lnf = dynamic_cast<const LookAndFeel *>(&c.getLookAndFeel());
  return lnf != nullptr && lnf->isPanelLit();
}

void paintPanelLight(const juce::Component &c, juce::Graphics &g,
                     juce::Rectangle<int> area) {
  if (!isPanelLit(c) || area.isEmpty())
    return;

  // A lamp far off above the top left, so its light runs across the window in
  // straight bands, the way the knob shadows fall: brightest at the window's
  // top left corner, fading to nothing part of the way across and to shade
  // at the far corner.
  auto *window = c.getTopLevelComponent();
  const auto origin = window->getLocalPoint(&c, juce::Point<int>()).toFloat();
  const auto w = (float)window->getWidth();
  const auto h = (float)window->getHeight();
  const auto length = std::hypot(kLightAcross, kLightDown);
  const juce::Point<float> along(kLightAcross / length, kLightDown / length);
  const auto start = juce::Point<float>() - origin;
  const auto reach = (w * along.x + h * along.y) * 1.08f;

  // The light as it reads on its own: white at the top left, gone at 0.45 of
  // the way, then shade growing to the far end. Every shade stop is black, so
  // the panel only gets darker past the fade. A grey there would be lighter
  // than the panel and brighten it again.
  const auto lightAtStop = [](float t) {
    constexpr float kFade = 0.45f;

    if (t < kFade)
      return juce::Colours::white.withAlpha(kKeyLightWhite *
                                            (1.0f - t / kFade));

    const auto u = (t - kFade) / (1.0f - kFade);
    return juce::Colours::black.withAlpha(kKeyLightBlack * u);
  };

  // The darker ground and the light go down as one fill, which costs half of
  // two. Each stop is the light there laid over black at kLitGroundDarker,
  // and the stops are close enough that the blend between them follows the
  // two fills it replaces.
  constexpr int kStops = 40;
  const auto onGround = [](juce::Colour ink) {
    const auto alpha = ink.getFloatAlpha();
    const auto total = 1.0f - (1.0f - kLitGroundDarker) * (1.0f - alpha);
    const auto share = alpha / total;
    return juce::Colour::fromFloatRGBA(ink.getFloatRed() * share,
                                       ink.getFloatGreen() * share,
                                       ink.getFloatBlue() * share, total);
  };

  juce::ColourGradient light(onGround(lightAtStop(0.0f)), start,
                             onGround(lightAtStop(1.0f)), start + along * reach,
                             false);

  for (int i = 1; i < kStops; ++i) {
    const auto t = (float)i / (float)kStops;
    light.addColour(t, onGround(lightAtStop(t)));
  }

  g.setGradientFill(light);
  g.fillRect(area);
}

namespace {
/// A round glow, squeezed so it stays inside @p width and no taller than
/// @p tall from its middle, as a radial gradient from @p centre out to
/// @p reach.
void fillGlow(juce::Graphics &g, juce::ColourGradient glow,
              juce::Point<float> centre, float reach, float width,
              float tall = std::numeric_limits<float>::max()) {
  const auto room =
      juce::jmax(2.0f, juce::jmin(centre.x, width - centre.x) - 1.0f);
  const auto across = juce::jmin(1.0f, room / reach);
  const auto down = juce::jmin(1.0f, tall / reach);
  const auto disc =
      juce::Rectangle<float>(reach * 2.0f, reach * 2.0f).withCentre(centre);

  // A round glow is filled straight, since a gradient under a transform
  // costs far more to draw.
  if (across >= 1.0f && down >= 1.0f) {
    g.setGradientFill(glow);
    g.fillEllipse(disc);
    return;
  }

  juce::Graphics::ScopedSaveState keep(g);
  g.addTransform(
      juce::AffineTransform::scale(across, down, centre.x, centre.y));
  g.setGradientFill(glow);
  g.fillEllipse(disc);
}

/// A knob's cast shadow, down and to the right as from a lamp above the top
/// left. It is the sum of seven ellipses, each a little larger than the knob's
/// body, drawn as one radial gradient through the same steps, since that costs
/// one fill where the ellipses cost seven.
void fillCastShadow(juce::Graphics &g, juce::Point<float> centre, float bodyR,
                    float dim) {
  constexpr int kSteps = 7;
  constexpr float kGrowth = 0.06f;

  const auto step = kCastShadowStep * dim;
  const auto depth = [step](int layers) {
    return 1.0f - std::pow(1.0f - step, (float)layers);
  };

  const auto middle =
      centre.translated(bodyR * kLightAcross, bodyR * kLightDown);
  const auto reach = bodyR * (1.0f + kGrowth * ((float)kSteps + 0.5f));

  // Each step's depth at the middle of its ring, so the gradient runs through
  // the steps. The rings are a fraction of a pixel wide on a knob of normal
  // size.
  juce::ColourGradient shadow(juce::Colours::black.withAlpha(depth(kSteps)),
                              middle, juce::Colours::black.withAlpha(0.0f),
                              middle + juce::Point<float>(reach, 0.0f), true);

  for (int ring = 1; ring <= kSteps; ++ring) {
    const auto at = bodyR * (1.0f + kGrowth * ((float)ring - 0.5f));
    shadow.addColour(at / reach,
                     juce::Colours::black.withAlpha(depth(kSteps + 1 - ring)));
  }

  g.setGradientFill(shadow);
  g.fillEllipse(
      juce::Rectangle<float>(reach * 2.0f, reach * 2.0f).withCentre(middle));
}

/// How much of a knob's ring is lit, nought to one, and in what colour, from
/// the same properties the knob reads.
std::pair<float, juce::Colour> litRing(juce::Slider &s) {
  const auto &props = s.getProperties();
  const auto driven = props.getWithDefault("macroColour", {});

  auto lit = driven.isVoid() ? (float)s.valueToProportionOfLength(s.getValue())
                             : (float)(double)props.getWithDefault(
                                   "macroResult",
                                   s.valueToProportionOfLength(s.getValue()));

  if ((bool)props.getWithDefault("bipolar", false))
    lit = std::abs(lit - 0.5f) * 2.0f;

  const auto colour = driven.isVoid()
                          ? s.findColour(juce::Slider::rotarySliderFillColourId)
                          : juce::Colour((juce::uint32)(int)driven);

  return {juce::jlimit(0.0f, 1.0f, lit), colour};
}

/// The colour a lit button throws: a screen switch's lamp, or a cap's.
juce::Colour lampOf(const juce::Button &b) {
  if (const auto *screen = dynamic_cast<const ScreenSwitch *>(&b))
    return screen->lamp;

  return LookAndFeel::lampColourOf(b, colours::panelAlt);
}

/// One pass over the controls on a panel. It either paints their light into
/// @ref g, or, with no Graphics, adds everything it would have painted with to
/// @ref key, so a cached picture of the light can be checked without painting
/// it. Both go through the same choices, so the key always covers the picture.
struct LightPass {
  juce::Graphics *g = nullptr;
  LookKey *key = nullptr;

  /// What is being painted, in the panel's own coordinates.
  juce::Rectangle<int> clip;

  /// The panel's width, which every glow fades out inside.
  float width = 0.0f;

  /// Shadows go down first, in a pass of their own, so no glow sits under a
  /// shadow.
  bool shadows = false;
};

void paintLightOf(juce::Component &panel, juce::Point<int> offset,
                  const juce::Component *cover, const LightPass &pass) {
  // Only the panel's own children can be behind the cover. Further down,
  // the group they belong to has already been checked.
  const int coverAt =
      cover != nullptr ? panel.getIndexOfChildComponent(cover) : -1;

  for (auto *child : panel.getChildren()) {
    if (!child->isVisible() || child == cover)
      continue;

    const auto bounds = child->getBounds() + offset;

    if (coverAt >= 0 && panel.getIndexOfChildComponent(child) < coverAt &&
        cover->getBounds().contains(child->getBounds().getCentre()))
      continue;

    if (auto *s = dynamic_cast<juce::Slider *>(child)) {
      if (!s->isRotary())
        continue;

      const auto dial = bounds.toFloat().reduced(1.0f);
      const auto r = juce::jmin(dial.getWidth(), dial.getHeight()) * 0.5f;
      const auto centre = dial.getCentre();

      // Nothing to do outside what is being painted.
      if (!pass.clip.intersects(dial.expanded(r).getSmallestIntegerContainer()))
        continue;

      const auto &props = s->getProperties();
      const bool ringless = (bool)props.getWithDefault("ringless", false);

      // A key takes in everything either pass reads, in one walk.
      if (pass.key != nullptr) {
        const auto [lit, colour] = litRing(*s);
        pass.key->add(1)
            .add(centre.x)
            .add(centre.y)
            .add(r)
            .add(ringless)
            .add(s->isEnabled())
            .add((bool)props.getWithDefault("unlit", false))
            .add((bool)props.getWithDefault("blank", false))
            .add(lit)
            .add(colour);
        continue;
      }

      if (pass.shadows) {
        fillCastShadow(*pass.g, centre, r * (ringless ? 0.86f : 0.68f),
                       s->isEnabled() ? 1.0f : 0.4f);
        continue;
      }

      // A dark ring gives no light: a silenced channel, an effect that is
      // off, or a knob still to be made.
      if ((bool)props.getWithDefault("unlit", false) ||
          (bool)props.getWithDefault("blank", false) || ringless ||
          !s->isEnabled())
        continue;

      const auto [lit, colour] = litRing(*s);
      juce::ColourGradient glow(
          colour.withAlpha(kKnobGlowBase + kKnobGlowRing * lit), centre,
          colour.withAlpha(0.0f), centre + juce::Point<float>(r * 1.55f, 0.0f),
          true);
      glow.addColour(
          0.55, colour.withAlpha(kKnobGlowMidBase + kKnobGlowMidRing * lit));
      fillGlow(*pass.g, glow, centre, r * 1.55f, pass.width);
      continue;
    }

    if (auto *b = dynamic_cast<juce::Button *>(child)) {
      if ((pass.shadows && pass.key == nullptr) || !b->getToggleState() ||
          !b->isEnabled())
        continue;

      const auto cap = bounds.toFloat();
      const auto centre = cap.getCentre();
      const auto reach = juce::jmax(cap.getWidth(), cap.getHeight()) * 1.1f;

      if (!pass.clip.intersects(
              cap.withSizeKeepingCentre(reach * 2.0f, reach * 2.0f)
                  .getSmallestIntegerContainer()))
        continue;

      // Shaped to the lamp, so a wide cap gives a wide, low patch of light.
      const auto colour = lampOf(*b);

      if (pass.key != nullptr) {
        pass.key->add(3)
            .add(cap.getX())
            .add(cap.getY())
            .add(cap.getWidth())
            .add(cap.getHeight())
            .add(colour);
        continue;
      }

      juce::ColourGradient glow(colour.withAlpha(kLampGlow), centre,
                                colour.withAlpha(0.0f),
                                centre + juce::Point<float>(reach, 0.0f), true);
      glow.addColour(0.4, colour.withAlpha(kLampGlowMid));
      fillGlow(*pass.g, glow, centre, reach, pass.width,
               cap.getHeight() * 1.6f);
      continue;
    }

    // A group such as a labelled knob holds controls of its own. An opaque
    // child paints its own backdrop, light included.
    // The light of anything inside reaches no further out than the group's
    // own size, so a group that far from what is being painted is passed by.
    if (!child->isOpaque() && pass.clip.intersects(bounds.expanded(juce::jmax(
                                  bounds.getWidth(), bounds.getHeight()))))
      paintLightOf(*child, offset + child->getPosition(), nullptr, pass);
  }
}
} // namespace

void paintControlLight(juce::Component &panel, juce::Graphics &g,
                       const juce::Component *cover) {
  if (!isPanelLit(panel))
    return;

  LightPass pass;
  pass.g = &g;
  pass.clip = g.getClipBounds();
  pass.width = (float)panel.getWidth();

  pass.shadows = true;
  paintLightOf(panel, {}, cover, pass);
  pass.shadows = false;
  paintLightOf(panel, {}, cover, pass);
}

namespace {
/// What a knob or a lamp's light depends on, apart from where it stands, and
/// how far round it the light and the shadow reach, in its own coordinates.
/// Through the same choices as paintLightOf. False for anything else.
bool lightOf(juce::Component &c, std::uint64_t &state,
             juce::Rectangle<int> &reach) {
  LookKey key;
  const auto bounds = c.getLocalBounds();

  if (auto *s = dynamic_cast<juce::Slider *>(&c)) {
    if (!s->isRotary())
      return false;

    const auto &props = s->getProperties();
    const auto [lit, colour] = litRing(*s);
    key.add(1)
        .add(s->isEnabled())
        .add((bool)props.getWithDefault("ringless", false))
        .add((bool)props.getWithDefault("unlit", false))
        .add((bool)props.getWithDefault("blank", false))
        .add(lit)
        .add(colour);

    // The glow reaches 1.55 radii from the middle and the cast shadow a
    // little less.
    const auto dial = bounds.toFloat().reduced(1.0f);
    const auto r = juce::jmin(dial.getWidth(), dial.getHeight()) * 0.5f;
    reach = dial.withSizeKeepingCentre(r * 3.2f, r * 3.2f)
                .getSmallestIntegerContainer();
  } else if (auto *b = dynamic_cast<juce::Button *>(&c)) {
    const bool on = b->getToggleState() && b->isEnabled();
    key.add(2).add(on);

    if (on)
      key.add(lampOf(*b));

    const auto cap = bounds.toFloat();
    const auto across = juce::jmax(cap.getWidth(), cap.getHeight()) * 2.2f;
    reach =
        cap.withSizeKeepingCentre(across, across).getSmallestIntegerContainer();
  } else {
    return false;
  }

  state = key.value();
  return true;
}

void repaintChangedLightUnder(juce::Component &root, juce::Component &at,
                              const juce::Identifier &record,
                              juce::RectangleList<int> &repainted) {
  for (auto *child : at.getChildren()) {
    if (!child->isVisible())
      continue;

    std::uint64_t state = 0;
    juce::Rectangle<int> reach;

    if (lightOf(*child, state, reach)) {
      auto &props = child->getProperties();
      const auto *was = props.getVarPointer(record);
      const auto now = (juce::int64)state;

      if (was == nullptr || (juce::int64)*was != now) {
        // The first walk only writes the record, since the panel paints all
        // of it when it first shows.
        if (was != nullptr) {
          const auto area = root.getLocalArea(child, reach);
          root.repaint(area);
          repainted.add(area);
        }

        props.set(record, now);
      }
    }

    repaintChangedLightUnder(root, *child, record, repainted);
  }
}
} // namespace

juce::RectangleList<int> repaintChangedLight(juce::Component &root) {
  juce::RectangleList<int> repainted;

  if (isPanelLit(root))
    repaintChangedLightUnder(root, root, juce::Identifier("dmLightState"),
                             repainted);

  return repainted;
}

juce::Image LookAndFeel::backdropOf(juce::Component &child, float scale,
                                    juce::Colour base) {
  auto *parent = child.getParentComponent();
  const auto area = child.getBounds();

  if (parent == nullptr || area.isEmpty())
    return {};

  // Where the panel stands in the window, which places the key light.
  auto *window = parent->getTopLevelComponent();
  const auto at = window->getLocalPoint(parent, juce::Point<int>());

  LookKey key;
  key.add(scale)
      .add(base)
      .add(area.getX())
      .add(area.getY())
      .add(area.getWidth())
      .add(area.getHeight())
      .add(parent->getWidth())
      .add(parent->getHeight())
      .add(at.x)
      .add(at.y)
      .add(window->getWidth())
      .add(window->getHeight());

  LightPass pass;
  pass.key = &key;
  pass.clip = area;
  pass.width = (float)parent->getWidth();
  paintLightOf(*parent, {}, nullptr, pass);

  auto found = backdrops.find(key.value());

  if (found == backdrops.end()) {
    // Drawn at the display's own resolution, so the picture is copied pixel
    // for pixel. The channel background covers all of it, so it holds no
    // alpha and is copied rather than blended.
    const auto w =
        juce::jmax(1, juce::roundToInt((float)area.getWidth() * scale));
    const auto h =
        juce::jmax(1, juce::roundToInt((float)area.getHeight() * scale));
    juce::Image picture(juce::Image::RGB, w, h, true);
    {
      juce::Graphics into(picture);
      into.addTransform(
          juce::AffineTransform::scale((float)w / (float)area.getWidth(),
                                       (float)h / (float)area.getHeight()));
      // The parent's own background and light, moved so this child's corner
      // is where it stands on the parent.
      into.setOrigin(-area.getPosition());
      paintChannelBackground(*parent, into, parent->getLocalBounds(), base);
      paintControlLight(*parent, into);
    }

    // A few hundred controls each hold one or two. Past that, most are
    // pictures of light that has since changed.
    if (backdrops.size() >= 1024)
      backdrops.clear();

    found = backdrops.emplace(key.value(), picture).first;
  }

  return found->second;
}

juce::Image backdropFromParent(juce::Component &child, juce::Graphics &g,
                               juce::Colour base) {
  auto *lnf = dynamic_cast<LookAndFeel *>(&child.getLookAndFeel());

  if (lnf == nullptr || !lnf->isPanelLit())
    return {};

  return lnf->backdropOf(
      child, g.getInternalContext().getPhysicalPixelScaleFactor(), base);
}

bool paintBackdropFromParent(juce::Component &child, juce::Graphics &g,
                             juce::Colour base) {
  const auto picture = backdropFromParent(child, g, base);

  if (!picture.isValid())
    return false;

  g.drawImage(picture, child.getLocalBounds().toFloat());
  return true;
}

juce::Colour averageColour(const juce::Image &picture,
                           juce::Rectangle<float> bounds,
                           juce::Rectangle<float> glass) {
  if (!picture.isValid() || bounds.isEmpty())
    return {};

  const auto sx = (float)picture.getWidth() / bounds.getWidth();
  const auto sy = (float)picture.getHeight() / bounds.getHeight();
  const auto area =
      juce::Rectangle<float>((glass.getX() - bounds.getX()) * sx,
                             (glass.getY() - bounds.getY()) * sy,
                             glass.getWidth() * sx, glass.getHeight() * sy)
          .getSmallestIntegerContainer()
          .getIntersection(picture.getBounds());

  if (area.isEmpty())
    return {};

  const juce::Image::BitmapData pixels(picture, area.getX(), area.getY(),
                                       area.getWidth(), area.getHeight());
  double r = 0.0, gr = 0.0, b = 0.0, a = 0.0;

  for (int y = 0; y < area.getHeight(); ++y)
    for (int x = 0; x < area.getWidth(); ++x) {
      const auto c = pixels.getPixelColour(x, y);
      r += c.getRed();
      gr += c.getGreen();
      b += c.getBlue();
      a += c.getAlpha();
    }

  const auto n = (double)area.getWidth() * (double)area.getHeight();
  return juce::Colour((juce::uint8)juce::roundToInt(r / n),
                      (juce::uint8)juce::roundToInt(gr / n),
                      (juce::uint8)juce::roundToInt(b / n),
                      (juce::uint8)juce::roundToInt(a / n));
}

namespace {
/// Brushed metal as a seamless tile at @p scale: noise smeared a long way
/// along the brushing, so every line has a brightness of its own that comes and
/// goes gradually along it, as the grooves of real brushed metal do. The lines
/// run across with @p across and down otherwise. Both the smear and the
/// softening between lines wrap round, so the tile repeats without a seam. A
/// fixed seed, so a picture comes out the same on every run.
juce::Image brushedTile(float scale, bool across) {
  const auto lines =
      juce::jmax(2, juce::roundToInt((float)kBrushLines * scale));
  const auto along =
      juce::jmax(2, juce::roundToInt((float)kBrushLength * scale));
  const auto smear =
      juce::jlimit(2, along, juce::roundToInt(kBrushSmear * scale));

  juce::Random rng(0x5EED0002);

  // A rough normal from three uniforms, scaled to a standard deviation of one.
  const auto noise = [&rng] {
    return (rng.nextFloat() + rng.nextFloat() + rng.nextFloat() - 1.5f) * 2.0f;
  };

  // Each line's noise averaged over the smear by a running sum that wraps
  // round the end of the line.
  std::vector<float> value((size_t)lines * (size_t)along);
  std::vector<float> line((size_t)along);
  const auto norm = 1.0f / std::sqrt((float)smear);

  for (int l = 0; l < lines; ++l) {
    for (auto &n : line)
      n = noise();

    float sum = 0.0f;
    for (int i = 0; i < smear; ++i)
      sum += line[(size_t)i];

    for (int i = 0; i < along; ++i) {
      value[(size_t)l * (size_t)along + (size_t)i] = sum * norm;
      sum += line[(size_t)((i + smear) % along)] - line[(size_t)i];
    }
  }

  // A little softening from line to line, so no line is a single pixel
  // sharp, kept at a standard deviation of one.
  const auto soften = 1.0f / std::sqrt(0.375f);
  const auto at = [&](int l, int i) {
    return value[(size_t)((l + lines) % lines) * (size_t)along + (size_t)i];
  };

  juce::Image picture(juce::Image::ARGB, across ? along : lines,
                      across ? lines : along, true);
  juce::Image::BitmapData pixels(picture, juce::Image::BitmapData::writeOnly);

  for (int l = 0; l < lines; ++l)
    for (int i = 0; i < along; ++i) {
      const auto v =
          (0.25f * at(l - 1, i) + 0.5f * at(l, i) + 0.25f * at(l + 1, i)) *
          soften;
      const auto ink =
          v > 0.0f
              ? juce::Colours::white.withAlpha(juce::jmin(1.0f, v * kBrushLift))
              : juce::Colours::black.withAlpha(
                    juce::jmin(1.0f, -v * kBrushDeepen));
      pixels.setPixelColour(across ? i : l, across ? l : i, ink);
    }

  return picture;
}

/// Where a component's corner stands for the brushed texture: its place in
/// the window, added up from its parents, leaving out the scroll of any
/// viewport on the way, so the texture moves with what scrolls.
juce::Point<int> textureOrigin(const juce::Component &c) {
  juce::Point<int> at;

  for (auto *walk = &c; walk != nullptr; walk = walk->getParentComponent()) {
    const auto *holder = walk->getParentComponent();
    const auto *viewport =
        holder != nullptr
            ? dynamic_cast<const juce::Viewport *>(holder->getParentComponent())
            : nullptr;

    if (viewport == nullptr || viewport->getViewedComponent() != walk)
      at += walk->getPosition();

    if (walk->isOnDesktop())
      break;
  }

  return at;
}
} // namespace

const juce::Image &LookAndFeel::brushTile(float scale, bool across) {
  for (const auto &t : tiles)
    if (std::abs(t.scale - scale) < 1.0e-4f && t.across == across)
      return t.picture;

  // One for each direction at the scale in use. Past a few, they are scales
  // from before a move to another display.
  if (tiles.size() >= 4)
    tiles.erase(tiles.begin());

  tiles.push_back({scale, across, brushedTile(scale, across)});
  return tiles.back().picture;
}

namespace {
/// Lays @p tile over @p area in the display's own pixels, so it is copied
/// pixel for pixel, with the tile's corner at -@p origin.
void layTile(juce::Graphics &g, const juce::Image &tile,
             juce::Point<int> origin, juce::Rectangle<int> area, float scale) {
  const auto from = origin.toFloat() * scale;

  juce::Graphics::ScopedSaveState keep(g);
  g.addTransform(juce::AffineTransform::scale(1.0f / scale));
  g.setTiledImageFill(tile, -juce::roundToInt(from.x),
                      -juce::roundToInt(from.y), 1.0f);
  g.fillRect((area.toFloat() * scale).getSmallestIntegerContainer());
}
} // namespace

void paintPanelTexture(const juce::Component &panel, juce::Graphics &g,
                       juce::Rectangle<int> area, bool across, float corner) {
  auto *lnf = dynamic_cast<LookAndFeel *>(&panel.getLookAndFeel());

  if (lnf == nullptr || !lnf->isPanelLit() || area.isEmpty())
    return;

  juce::Graphics::ScopedSaveState keep(g);

  if (corner > 0.0f) {
    juce::Path shape;
    shape.addRoundedRectangle(area.toFloat(), corner);
    g.reduceClipRegion(shape);
  } else {
    g.reduceClipRegion(area);
  }

  // Laid from the panel's place in the window, so each panel shows its own
  // part of it.
  const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
  layTile(g, lnf->brushTile(scale, across), textureOrigin(panel), area, scale);
}

void LookAndFeel::drawChannelBackground(const juce::Component &channel,
                                        juce::Graphics &g,
                                        juce::Rectangle<int> bounds,
                                        juce::Colour base) {
  if (bounds.isEmpty())
    return;

  const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();

  // Lit, the texture is in the picture, so a channel's picture holds its own
  // part of it, found from where it stands in the window. Unlit, one picture
  // serves every channel of the same size.
  const auto lit = isPanelLit();
  const auto at =
      lit ? textureOrigin(channel) + bounds.getPosition() : juce::Point<int>();

  for (const auto &b : backgrounds)
    if (b.width == bounds.getWidth() && b.height == bounds.getHeight() &&
        std::abs(b.scale - scale) < 1.0e-4f && b.base == base.getARGB() &&
        b.lit == lit && b.at == at) {
      g.drawImage(b.picture, bounds.toFloat());
      return;
    }

  // Drawn at the display's own resolution, so it is copied pixel for pixel.
  const auto w =
      juce::jmax(1, juce::roundToInt((float)bounds.getWidth() * scale));
  const auto h =
      juce::jmax(1, juce::roundToInt((float)bounds.getHeight() * scale));
  juce::Image picture(juce::Image::ARGB, w, h, true);
  {
    juce::Graphics into(picture);
    into.addTransform(
        juce::AffineTransform::scale((float)w / (float)bounds.getWidth(),
                                     (float)h / (float)bounds.getHeight()));
    paintChannelBackground(into, bounds.withZeroOrigin(), base);
  }

  // The texture's faint lines go onto a copy without alpha, where they blend
  // as they would onto the window. An image with alpha rounds them a level or
  // two lighter. An opaque colour covers all of the picture, so the copy
  // loses nothing.
  if (lit && base.isOpaque()) {
    juce::Image textured(juce::Image::RGB, w, h, false);
    juce::Graphics into(textured);
    into.drawImageAt(picture, 0, 0);
    const juce::Point<int> from(juce::roundToInt((float)at.x * scale),
                                juce::roundToInt((float)at.y * scale));
    layTile(into, brushTile(scale, false), from, textured.getBounds(), 1.0f);
    picture = textured;
  }

  // One for each channel in view, with room for a resize to bring in a new
  // size before the old ones go.
  if (backgrounds.size() >= kBackgroundLimit)
    backgrounds.erase(backgrounds.begin());

  backgrounds.push_back({bounds.getWidth(), bounds.getHeight(), scale,
                         base.getARGB(), lit, at, picture});
  g.drawImage(picture, bounds.toFloat());
}

namespace {
/// The ends of a channel's gradient, lighter at the top.
juce::Colour backgroundTop(juce::Colour base) { return base.brighter(0.10f); }
juce::Colour backgroundBottom(juce::Colour base) { return base.darker(0.06f); }
} // namespace

juce::Colour channelBackgroundAt(juce::Colour base, int y, int height) {
  return backgroundTop(base).interpolatedWith(
      backgroundBottom(base),
      juce::jlimit(0.0f, 1.0f, (float)y / (float)juce::jmax(1, height)));
}

void paintChannelBackground(juce::Graphics &g, juce::Rectangle<int> bounds,
                            juce::Colour base) {
  const auto r = bounds.toFloat();

  g.setGradientFill(juce::ColourGradient(backgroundTop(base), r.getX(),
                                         r.getY(), backgroundBottom(base),
                                         r.getX(), r.getBottom(), false));
  g.fillRect(r);

  // The header casts onto the top of every channel.
  const auto shade = juce::jmin(10.0f, r.getHeight() * 0.05f);
  g.setGradientFill(juce::ColourGradient(
      juce::Colours::black.withAlpha(0.28f), r.getX(), r.getY(),
      juce::Colours::black.withAlpha(0.0f), r.getX(), r.getY() + shade, false));
  g.fillRect(r.withHeight(shade));

  paintGrain(g, bounds);

  // Lit edge on the left, shadowed on the right. After the grain, so the two
  // one-pixel borders sit on top of it.
  g.setColour(juce::Colours::white.withAlpha(0.05f));
  g.fillRect(r.getX(), r.getY(), 1.0f, r.getHeight());

  g.setColour(juce::Colours::black.withAlpha(0.35f));
  g.fillRect(r.getRight() - 1.0f, r.getY(), 1.0f, r.getHeight());
}

std::unique_ptr<juce::Drawable> logoMakersMark() {
  return juce::Drawable::createFromImageData(kMakersMarkSvg,
                                             sizeof kMakersMarkSvg - 1);
}

namespace {
/// How hard the hover marks sit on the panel, shared by the row and the column
/// so the two always match.
constexpr float kHoverWash = 0.030f;
constexpr float kHoverEdge = 0.10f;

/// How lit a display's ground is, at rest and hovered.
constexpr float kDisplayWash = 0.07f;
constexpr float kDisplayWashHover = 0.10f;
} // namespace

void paintDisplayGround(juce::Graphics &g, juce::Rectangle<float> area,
                        float corner, bool hovered, juce::Colour tint) {
  g.setColour(colours::groove);
  g.fillRoundedRectangle(area, corner);

  g.setColour(tint.withAlpha(hovered ? kDisplayWashHover : kDisplayWash));
  g.fillRoundedRectangle(area, corner);
}

void paintGroupPocketShade(juce::Graphics &g, juce::Rectangle<int> r) {
  const auto f = r.toFloat();

  // Shadow inside the top edge, light inside the bottom one. The whole
  // outline is stroked each time and clipped to its half, which keeps both
  // marks on the box's own rounded edge.
  const auto inner = f.reduced(0.5f);
  const auto middle = f.getCentreY();

  {
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(f.withBottom(middle).getSmallestIntegerContainer());
    g.setColour(juce::Colours::black.withAlpha(0.34f));
    g.drawRoundedRectangle(inner.translated(0.0f, 1.0f), 4.0f, 1.3f);
  }

  {
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(f.withTop(middle).getSmallestIntegerContainer());
    g.setColour(juce::Colours::white.withAlpha(0.06f));
    g.drawRoundedRectangle(inner.translated(0.0f, -1.0f), 4.0f, 1.0f);
  }

  g.setColour(colours::outline.withAlpha(0.9f));
  g.drawRoundedRectangle(f.reduced(0.5f), 4.0f, 1.0f);
}

void paintGroupPocketFill(juce::Graphics &g, juce::Rectangle<int> r) {
  g.setColour(colours::panelAlt.withAlpha(0.75f));
  g.fillRoundedRectangle(r.toFloat(), 4.0f);
}

void paintGroupPocket(juce::Graphics &g, juce::Rectangle<int> r) {
  paintGroupPocketFill(g, r);
  paintGroupPocketShade(g, r);
}

void paintRecess(juce::Graphics &g, juce::Rectangle<float> opening,
                 float corner, float depth) {
  // The lit lip first, then the shadow over it: the opening moved up and to
  // the left by the depth, which leaves light along the bottom and the right.
  // The shadow is three quarters of the depth wider and taller than the
  // opening, so it reaches round the top right and bottom left corners. The
  // panel is dark, so a shadow shows less than a lit edge does, and this
  // keeps the two looking even. Both are clipped to the ring between the lip's
  // edge and the opening, so the shadow stays off bare panel at the top left
  // corner and nothing lies under the face. A face drawn as a faint tint, such
  // as an unlit lamp, then shows the panel through it and stays centred in its
  // hole.
  const auto lip = opening.expanded(depth);

  juce::Path ring;
  ring.addRoundedRectangle(lip, corner + depth);
  ring.addRoundedRectangle(opening, corner);
  ring.setUsingNonZeroWinding(false);

  juce::Graphics::ScopedSaveState keep(g);
  g.reduceClipRegion(ring);

  g.setColour(juce::Colours::white.withAlpha(0.11f));
  g.fillRoundedRectangle(lip, corner + depth);

  g.setColour(juce::Colours::black.withAlpha(0.6f));
  const auto reach = 0.75f * depth;
  g.fillRoundedRectangle(
      opening.translated(-depth, -depth)
          .withSize(opening.getWidth() + reach, opening.getHeight() + reach),
      corner + depth);
}

void strokeGlowing(juce::Graphics &g, const juce::Path &path,
                   juce::Colour colour, float thickness) {
  struct Pass {
    float width;
    float alpha;
  };

  // Widest and faintest first, so each pass lands on the one before it.
  const Pass passes[] = {
      {thickness * 3.2f, 0.10f}, {thickness * 1.9f, 0.18f}, {thickness, 1.0f}};

  for (const auto &pass : passes) {
    g.setColour(colour.withMultipliedAlpha(pass.alpha));
    g.strokePath(path,
                 juce::PathStrokeType(pass.width, juce::PathStrokeType::curved,
                                      juce::PathStrokeType::rounded));
  }
}

void paintRowHighlight(juce::Graphics &g, juce::Rectangle<int> row) {
  const auto r = row.toFloat();

  g.setColour(colours::text.withAlpha(kHoverWash));
  g.fillRect(r);

  g.setColour(colours::text.withAlpha(kHoverEdge));
  g.fillRect(r.getX(), r.getY(), r.getWidth(), 1.0f);
  g.fillRect(r.getX(), r.getBottom() - 1.0f, r.getWidth(), 1.0f);
}

void paintColumnHighlight(juce::Graphics &g, juce::Rectangle<int> strip) {
  const auto r = strip.toFloat();

  g.setColour(colours::text.withAlpha(kHoverWash));
  g.fillRect(r);

  g.setColour(colours::text.withAlpha(kHoverEdge));
  g.fillRect(r.getX(), r.getY(), 1.0f, r.getHeight());
  g.fillRect(r.getRight() - 1.0f, r.getY(), 1.0f, r.getHeight());
}

LookAndFeel::LookAndFeel() {
  setColour(juce::Slider::rotarySliderFillColourId, colours::accent);
  setColour(juce::Slider::rotarySliderOutlineColourId, colours::groove);
  setColour(juce::Slider::trackColourId, colours::accent);
  setColour(juce::Slider::backgroundColourId, colours::groove);
  setColour(juce::Slider::thumbColourId, colours::text);
  setColour(juce::Slider::textBoxTextColourId, colours::text);

  setColour(juce::Label::textColourId, colours::text);

  setColour(juce::TextButton::buttonColourId, colours::panelAlt);
  setColour(juce::TextButton::buttonOnColourId, colours::accent);
  setColour(juce::TextButton::textColourOffId, colours::textDim);
  setColour(juce::TextButton::textColourOnId, colours::background);

  setColour(juce::ComboBox::backgroundColourId, colours::panelAlt);
  setColour(juce::ComboBox::textColourId, colours::text);
  setColour(juce::ComboBox::outlineColourId, colours::outline);
  setColour(juce::ComboBox::arrowColourId, colours::textDim);

  setColour(juce::PopupMenu::backgroundColourId, colours::panel);
  setColour(juce::PopupMenu::textColourId, colours::text);
  setColour(juce::PopupMenu::highlightedBackgroundColourId,
            colours::accent.withAlpha(0.28f));
  setColour(juce::PopupMenu::highlightedTextColourId, colours::text);

  setColour(juce::TooltipWindow::backgroundColourId, colours::panel);
  setColour(juce::TooltipWindow::textColourId, colours::text);
  setColour(juce::TooltipWindow::outlineColourId, colours::outline);

  setColour(juce::BubbleComponent::backgroundColourId, colours::panel);
  setColour(juce::BubbleComponent::outlineColourId, colours::outline);

  setColour(juce::ScrollBar::thumbColourId, colours::outline.brighter(0.35f));
  setColour(juce::ScrollBar::trackColourId, colours::background);
}

juce::Font LookAndFeel::getComboBoxFont(juce::ComboBox &) {
  return makeFont(12.0f);
}
juce::Font LookAndFeel::getPopupMenuFont() { return makeFont(14.0f); }
juce::Font LookAndFeel::getSliderPopupFont(juce::Slider &) {
  return makeFont(13.0f, true);
}

void LookAndFeel::drawRotarySlider(juce::Graphics &g, int x, int y, int width,
                                   int height, float sliderPos,
                                   float rotaryStartAngle, float rotaryEndAngle,
                                   juce::Slider &slider) {
  const auto bounds =
      juce::Rectangle<int>(x, y, width, height).toFloat().reduced(1.0f);
  const auto radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;

  if (radius < 4.0f)
    return;

  const auto centre = bounds.getCentre();
  const auto dim = slider.isEnabled() ? 1.0f : 0.4f;

  // Relative controls read as an offset either side of twelve o'clock rather
  // than as a level filling up from the left.
  const bool bipolar =
      (bool)slider.getProperties().getWithDefault("bipolar", false);
  const auto anchor =
      bipolar ? rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle)
              : rotaryStartAngle;

  // A knob standing for something yet to be made, such as a macro still to be
  // created: ring unlit, pointer hidden, and the cap at rest, since the collar
  // turns with the knob and would give a setting away.
  const bool blank =
      (bool)slider.getProperties().getWithDefault("blank", false);

  const auto angle =
      blank
          ? anchor
          : rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

  // A knob on an effect that is off or a silenced channel keeps its position
  // but its ring goes dark. The pointer keeps the plain text grey so it still
  // says where the knob stands.
  const bool live =
      !(bool)slider.getProperties().getWithDefault("unlit", false);

  const auto fill =
      live ? slider.findColour(juce::Slider::rotarySliderFillColourId)
           : colours::textDim;

  // How much of a LINK drag this knob is about to take, or is taking. Zero for
  // a knob outside the drag's reach.
  const auto glow =
      (float)(double)slider.getProperties().getWithDefault("linkGlow", 0.0);

  // ---- the armed halo -------------------------------------------------------
  // Under the ticks and behind the cap, bright in proportion to how far the
  // curve is about to move this knob.
  if (glow > 0.0f) {
    g.setColour(fill.withAlpha(0.16f * glow * dim));
    g.fillEllipse(bounds.withSizeKeepingCentre(radius * 2.0f, radius * 2.0f));

    // A second, tighter pass around the cap, which is where the eye lands.
    g.setColour(fill.withAlpha(0.12f * glow * dim));
    g.fillEllipse(bounds.withSizeKeepingCentre(radius * 1.5f, radius * 1.5f));
  }

  // ---- waiting for a controller ---------------------------------------------
  // A drawn ring, so it can show at the same time as the LINK glow. See
  // colours::learning.
  if ((bool)slider.getProperties().getWithDefault("learnArmed", false)) {
    g.setColour(colours::learning.withAlpha(0.9f * dim));
    g.drawEllipse(bounds.withSizeKeepingCentre(radius * 2.0f, radius * 2.0f),
                  1.4f);
  }

  // ---- the tick ring --------------------------------------------------------
  // When a macro drives this control the ring lights to the macro's result in
  // the macro's colour, while the pointer stays at the value the patch holds.
  // The gap between them is the modulation.
  const auto drivenBy =
      slider.getProperties().getWithDefault("macroColour", {});

  const bool driven = !drivenBy.isVoid();

  // A macro's colour goes out with the rest of the ring when the channel is
  // silenced.
  const auto ringColour =
      driven ? juce::Colour((juce::uint32)(int)drivenBy) : fill;

  const auto ringAngle =
      driven ? rotaryStartAngle +
                   (float)(double)slider.getProperties().getWithDefault(
                       "macroResult", (double)sliderPos) *
                       (rotaryEndAngle - rotaryStartAngle)
             : angle;

  // A ringless knob, such as a plugin's big level knobs, is all cap and
  // shows where it stands by its stripe alone.
  const bool ringless =
      (bool)slider.getProperties().getWithDefault("ringless", false);

  const int ticks =
      ringless ? 0 : juce::jlimit(9, 25, juce::roundToInt(radius * 1.15f));
  const auto lo = juce::jmin(anchor, ringAngle);
  const auto hi = juce::jmax(anchor, ringAngle);

  // Lit and unlit ticks are the same segment, as a meter's lamps are. Unlit is
  // the knob's own colour held down low, so an idle ring still says whose knob
  // it is. It warms towards lit while LINK arms the knob. A blank knob is still
  // waiting for a colour of its own, so its ring is the plain dim grey a silent
  // channel's is.
  const auto unlit =
      (blank ? colours::textDim : fill).withAlpha(0.1f + 0.3f * glow);

  for (int i = 0; i < ticks; ++i) {
    const auto t = (float)i / (float)(ticks - 1);
    const auto a = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
    const bool lit = live && !blank && a >= lo - 1.0e-4f && a <= hi + 1.0e-4f;

    const auto inner = radius * 0.76f;
    const auto outer = radius;
    const auto sinA = std::sin(a);
    const auto cosA = std::cos(a);

    g.setColour(lit ? ringColour.withMultipliedAlpha(dim)
                    : unlit.withMultipliedAlpha(dim));

    g.drawLine({centre.x + inner * sinA, centre.y - inner * cosA,
                centre.x + outer * sinA, centre.y - outer * cosA},
               juce::jmax(1.6f, radius * 0.11f));
  }

  // ---- the cap --------------------------------------------------------------
  // A flat dark face with a fluted collar round it and one wide stripe from
  // the middle out across the collar.
  // On a ringless knob the cap takes the room the ring had, less a margin for
  // its shadow.
  const auto bodyR = radius * (ringless ? 0.86f : 0.68f);
  const juce::Rectangle<float> body(centre.x - bodyR, centre.y - bodyR,
                                    bodyR * 2.0f, bodyR * 2.0f);

  // Cast shadow, down and to the right, from a few overlapping ellipses. A blur
  // would be too expensive on hundreds of controls.
  // On a lit panel the panel paints the long shadow, which falls past the
  // knob's own bounds, and the knob keeps a contact shadow under its collar.
  // See paintControlLight.
  if (isPanelLit()) {
    g.setColour(juce::Colours::black.withAlpha(kContactShadow * dim));
    g.fillEllipse(
        body.translated(bodyR * 0.04f, bodyR * 0.08f).expanded(bodyR * 0.03f));
  } else {
    const auto cast = body.translated(bodyR * 0.10f, bodyR * 0.18f);
    for (int i = 3; i >= 1; --i) {
      g.setColour(juce::Colours::black.withAlpha(0.09f * dim));
      g.fillEllipse(cast.expanded((float)i * bodyR * 0.07f));
    }
  }

  // ---- the collar -----------------------------------------------------------
  // A ring with narrow notches cut through it, drawn as one path so it takes
  // one gradient for its lighting.
  const auto rimOut = bodyR;
  const auto rimIn = rimOut * 0.855f;

  // How far a notch bites into the collar band, as a share of it.
  constexpr float kNotchDepth = 0.28f;

  // The collar wall's tone, with only a slight turn across it, since it is a
  // wall.
  const auto wallLit = colours::panelAlt.brighter(0.368f);
  const auto wallShaded = colours::panelAlt.brighter(0.24f);

  // Eight whatever the knob's size. More alias into a shimmer as they turn
  // on a small knob.
  constexpr int flutes = 8;

  // The notches are cut out of the collar, so what shows in them is the panel
  // and the cap's shadow themselves.
  const auto pitch = juce::MathConstants<float>::twoPi / (float)flutes;
  const auto notchW = pitch * 0.32f;
  const auto notchR = rimOut - (rimOut - rimIn) * kNotchDepth;

  juce::Path collar;

  for (int i = 0; i < flutes; ++i) {
    // The flutes turn with the knob while the lighting stays put. The first
    // notch is at the stripe's angle, so the stripe runs into a gap.
    const auto fluteStart = angle + (float)i * pitch + notchW * 0.5f;
    const auto fluteEnd = angle + (float)(i + 1) * pitch - notchW * 0.5f;

    collar.addCentredArc(centre.x, centre.y, rimOut, rimOut, 0.0f, fluteStart,
                         fluteEnd, i == 0);
    collar.addCentredArc(centre.x, centre.y, notchR, notchR, 0.0f, fluteEnd,
                         fluteEnd + notchW, false);
  }

  collar.closeSubPath();

  // The collar, lit from the top left.
  g.setGradientFill(juce::ColourGradient(
      wallLit.withMultipliedAlpha(dim), centre.x - rimOut * 0.7f,
      centre.y - rimOut * 0.7f, wallShaded.withMultipliedAlpha(dim),
      centre.x + rimOut * 0.7f, centre.y + rimOut * 0.7f, false));
  g.fillPath(collar);

  // A lit edge stroked along the collar's outline, notches and all, fading
  // towards the lower right. On a dark knob this is what shows the notches,
  // so it fades to a little and stays visible.
  g.setGradientFill(juce::ColourGradient(
      juce::Colours::white.withAlpha(0.136f * dim), centre.x - rimOut * 0.80f,
      centre.y - rimOut * 0.80f, juce::Colours::white.withAlpha(0.034f * dim),
      centre.x + rimOut * 0.80f, centre.y + rimOut * 0.80f, false));
  g.strokePath(collar, juce::PathStrokeType(juce::jmax(0.7f, radius * 0.045f)));

  // ---- the face -------------------------------------------------------------
  // Most of the knob, inside the collar.
  const juce::Rectangle<float> face =
      body.withSizeKeepingCentre(rimIn * 2.0f, rimIn * 2.0f);

  // A little lighter than the collar, with a shallow top-to-bottom wash.
  g.setGradientFill(juce::ColourGradient(
      colours::panelAlt.brighter(0.13f), centre.x, face.getY(),
      colours::panelAlt.darker(0.04f), centre.x, face.getBottom(), false));
  g.fillEllipse(face);

  // The cap and the collar are one piece, so the face sits straight against
  // the collar.

  // ---- the stripe -----------------------------------------------------------
  // One wide mark from the middle of the face out across the collar, in the
  // control's own colour. A filled rectangle, so both ends are square.
  const auto weight = juce::jmax(2.0f, radius * 0.15f);

  const auto mark = [&](float from, float to, juce::Colour colour) {
    juce::Path bar;
    bar.addRectangle(-weight * 0.5f, -to, weight, to - from);
    bar.applyTransform(
        juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));

    g.setColour(colour);
    g.fillPath(bar);
  };

  if (blank)
    return;

  const auto head = fill.brighter(0.25f).withMultipliedAlpha(dim);

  mark(0.0f, rimIn, head);

  // The part crossing the wall runs to its outer edge and takes the wall's
  // light: bright where it points into the light and darker where it points
  // away.
  const auto into =
      0.5f - 0.5f * (std::cos(angle) * 0.72f - std::sin(angle) * 0.69f);

  mark(rimIn, rimOut, head.interpolatedWith(head.darker(0.38f), into));
}

namespace {
/// A fader's glass cap, lit from the top like everything on the panel: a
/// lens lighter at the top than the bottom, a soft highlight over its upper
/// part, an edge brighter at the top left, and a dark line inside the bottom
/// edge where the glass turns away from the light. body is the glass's tint,
/// which the gradient runs either side of. across is true when the fader
/// travels sideways, so the cap stands upright and casts its shadow to the
/// right.
void paintGlassCap(juce::Graphics &g, juce::Rectangle<float> cap, float dim,
                   juce::Colour body, bool across) {
  const auto white = juce::Colours::white;
  const auto black = juce::Colours::black;
  constexpr float corner = 2.0f;

  // The cast shadow, down and to the right.
  g.setColour(black.withAlpha(0.34f * dim));
  g.fillRoundedRectangle(
      across ? cap.translated(1.5f, 0.5f) : cap.translated(0.5f, 1.5f), corner);

  g.setGradientFill(juce::ColourGradient(
      body.withMultipliedAlpha(1.7f), cap.getX(), cap.getY(),
      body.withMultipliedAlpha(0.5f), cap.getX(), cap.getBottom(), false));
  g.fillRoundedRectangle(cap, corner);

  const auto shine = cap.reduced(1.5f).withHeight(
      juce::jmax(2.0f, (cap.getHeight() - 3.0f) * 0.45f));
  g.setGradientFill(juce::ColourGradient(
      white.withAlpha(0.30f * dim), shine.getX(), shine.getY(),
      white.withAlpha(0.02f * dim), shine.getX(), shine.getBottom(), false));
  g.fillRoundedRectangle(shine, 1.0f);

  g.setGradientFill(juce::ColourGradient(
      white.withAlpha(0.62f * dim), cap.getX(), cap.getY(),
      white.withAlpha(0.20f * dim), cap.getRight(), cap.getBottom(), false));
  g.drawRoundedRectangle(cap.reduced(0.5f), corner, 1.0f);

  g.setColour(black.withAlpha(0.30f * dim));
  g.fillRect(cap.getX() + 2.0f, cap.getBottom() - 2.0f, cap.getWidth() - 4.0f,
             1.0f);
}
} // namespace

void LookAndFeel::drawLinearSlider(juce::Graphics &g, int x, int y, int width,
                                   int height, float sliderPos,
                                   float minSliderPos, float maxSliderPos,
                                   juce::Slider::SliderStyle style,
                                   juce::Slider &slider) {
  const bool metered =
      (bool)slider.getProperties().getWithDefault("meteredGroove", false);

  // The macro panel's amount: segments lit from the middle out, since the
  // amount is signed.
  if (style == juce::Slider::LinearHorizontal &&
      (bool)slider.getProperties().getWithDefault("segmentedTrack", false)) {
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto dim = slider.isEnabled() ? 1.0f : 0.4f;
    const auto colour = slider.findColour(juce::Slider::trackColourId);

    // In from each end by the bloom's reach, as a channel meter's track is,
    // so the bloom rounds off inside the fader and there is room for the lip
    // of the recess.
    const auto trackH = juce::jmax(6.0f, bounds.getHeight() * 0.5f);
    const auto track = bounds.withSizeKeepingCentre(bounds.getWidth(), trackH)
                           .reduced(kMeterGlowSpread, 0.0f);

    const int count =
        juce::jlimit(8, 48, juce::roundToInt(track.getWidth() / 9.0f));

    const auto step = track.getWidth() / (float)count;
    const auto gap = juce::jlimit(1.0f, 3.0f, step * 0.18f);

    // The cells fill the track a pixel in from its edges on every side, with
    // a gap between neighbours, as a channel meter's lamps do.
    const auto inner = track.reduced(1.0f);
    const auto cellW =
        (inner.getWidth() - gap * (float)(count - 1)) / (float)count;
    const auto cellAt = [&](int i) {
      return inner.withX(inner.getX() + (float)i * (cellW + gap))
          .withWidth(cellW);
    };

    // Lit, and the same colour held low so an amount of zero still shows
    // which macro the row belongs to.
    const auto on = colour.withAlpha(0.92f * dim);
    const auto off = colour.withAlpha(0.13f * dim);

    const auto at = juce::jlimit(track.getX(), track.getRight(), sliderPos);
    const auto mid = track.getCentreX();
    const auto lo = juce::jmin(mid, at);
    const auto hi = juce::jmax(mid, at);

    // The lit run, by the same test the cells use below, and the bloom
    // around it the channel meters have, under the recess as theirs is.
    int first = count, last = -1;
    for (int i = 0; i < count; ++i) {
      const auto centre = cellAt(i).getCentreX();
      if (centre >= lo && centre <= hi) {
        first = juce::jmin(first, i);
        last = i;
      }
    }

    const auto run = last >= first ? cellAt(first).getUnion(cellAt(last))
                                   : juce::Rectangle<float>();

    const auto bloom = [&] {
      g.setColour(colour.withAlpha(0.09f * dim));
      g.fillRoundedRectangle(run.expanded(kMeterGlowSpread), 4.0f);

      g.setColour(colour.withAlpha(0.10f * dim));
      g.fillRoundedRectangle(run.expanded(kMeterGlowSpread * 0.45f), 3.0f);
    };

    if (last >= first)
      bloom();

    paintRecess(g, track, kMeterRecessCorner);

    g.setColour(colours::groove);
    g.fillRoundedRectangle(track, kMeterRecessCorner);

    // And again on the groove, clipped to it, as on a channel meter.
    if (last >= first) {
      juce::Path groove;
      groove.addRoundedRectangle(track, kMeterRecessCorner);

      juce::Graphics::ScopedSaveState keep(g);
      g.reduceClipRegion(groove);
      bloom();
    }

    for (int i = 0; i < count; ++i) {
      const auto cell = cellAt(i);

      const bool on_ = cell.getCentreX() >= lo && cell.getCentreX() <= hi;

      g.setColour(on_ ? on : off);
      g.fillRoundedRectangle(cell, juce::jmin(2.0f, cell.getWidth() * 0.4f));
    }

    // The same glass cap the master fader wears.
    const auto capW = juce::jmax(6.0f, bounds.getHeight() * 0.3f);
    const juce::Rectangle<float> cap(at - capW * 0.5f, bounds.getY() + 0.5f,
                                     capW, bounds.getHeight() - 1.0f);

    paintGlassCap(g, cap, dim, juce::Colours::white.withAlpha(0.13f * dim),
                  true);

    if ((bool)slider.getProperties().getWithDefault("learnArmed", false)) {
      g.setColour(colours::learning);
      g.drawRoundedRectangle(cap.expanded(1.5f), 2.5f, 1.6f);
    }

    return;
  }

  // The master fader: a meter under the whole control and a glass cap over it
  // saying where the level is set. Those two are all it draws.
  if (style == juce::Slider::LinearHorizontal && metered) {
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto dim = slider.isEnabled() ? 1.0f : 0.4f;
    const auto at = juce::jlimit(bounds.getX(), bounds.getRight(), sliderPos);

    // Wider for its height than the channel faders' caps, since the bars
    // are short and a cap at their proportion would be a sliver.
    const auto capW = juce::jmax(9.0f, bounds.getHeight() * 0.42f);
    const juce::Rectangle<float> cap(at - capW * 0.5f, bounds.getY() + 0.5f,
                                     capW, bounds.getHeight() - 1.0f);

    paintGlassCap(g, cap, dim, juce::Colours::white.withAlpha(0.13f * dim),
                  true);

    // Waiting for a controller. Around the cap only, so the meter stays outside
    // it.
    if ((bool)slider.getProperties().getWithDefault("learnArmed", false)) {
      g.setColour(colours::learning);
      g.drawRoundedRectangle(cap.expanded(1.5f), 2.5f, 1.6f);
    }

    return;
  }

  if (style != juce::Slider::LinearVertical) {
    LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                     minSliderPos, maxSliderPos, style, slider);

    // The waiting marker, for the plain faders JUCE draws.
    if ((bool)slider.getProperties().getWithDefault("learnArmed", false)) {
      g.setColour(colours::learning);
      g.drawRoundedRectangle(
          juce::Rectangle<int>(x, y, width, height).toFloat().reduced(0.5f),
          3.0f, 1.4f);
    }

    return;
  }

  const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();

  // A fader on a silenced channel is dimmed, the same as a knob.
  const bool live =
      !(bool)slider.getProperties().getWithDefault("unlit", false);
  const auto dim = slider.isEnabled() && live ? 1.0f : 0.4f;

  // When a meter sits behind the fader it owns the groove, so the track fill is
  // skipped and the cap alone shows the setting.
  const auto fillTop =
      juce::jlimit(bounds.getY(), bounds.getBottom(), sliderPos);

  if (!metered) {
    const auto centreX = bounds.getCentreX();
    const auto grooveW = juce::jmax(4.0f, bounds.getWidth() * 0.22f);
    const juce::Rectangle<float> groove(centreX - grooveW * 0.5f, bounds.getY(),
                                        grooveW, bounds.getHeight());

    g.setColour(colours::groove);
    g.fillRoundedRectangle(groove, grooveW * 0.5f);

    // A relative fader shows its offset either side of the middle, the same way
    // the relative knobs draw their arc from twelve o'clock.
    const bool bipolar =
        (bool)slider.getProperties().getWithDefault("bipolar", false);
    const auto anchor = bipolar ? bounds.getCentreY() : bounds.getBottom();

    g.setColour(slider.findColour(juce::Slider::trackColourId)
                    .withMultipliedAlpha(0.9f * dim));
    g.fillRoundedRectangle(groove.withTop(juce::jmin(anchor, fillTop))
                               .withBottom(juce::jmax(anchor, fillTop)),
                           grooveW * 0.5f);
  }

  // Armed by LINK: the outline of the track lights, as the halo does on a knob.
  const auto glow =
      (float)(double)slider.getProperties().getWithDefault("linkGlow", 0.0);

  if (glow > 0.0f) {
    // The channel's own colour for LINK, the accent for drawing, which matches
    // the switch that armed it.
    const auto lit =
        (bool)slider.getProperties().getWithDefault("glowAccent", false)
            ? colours::accent
            : slider.findColour(juce::Slider::trackColourId);

    g.setColour(lit.withAlpha(0.10f * glow * dim));
    g.fillRoundedRectangle(bounds, 3.0f);

    g.setColour(lit.withAlpha(0.55f * glow * dim));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.2f);
  }

  // Waiting for a controller.
  if ((bool)slider.getProperties().getWithDefault("learnArmed", false)) {
    g.setColour(colours::learning.withAlpha(0.9f * dim));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 3.0f, 1.4f);
  }

  const auto macro = slider.getProperties().getWithDefault("macroColour", {});
  const bool driven = !macro.isVoid();

  const auto tint = live && driven ? juce::Colour((juce::uint32)(int)macro)
                                   : colours::textDim;

  // How far up the macro has taken this fader, as a fraction of the track.
  // Negative when the fader is free of any macro, so every segment counts as
  // unlit.
  const auto reached =
      driven ? (float)(double)slider.getProperties().getWithDefault(
                   "macroResult", -1.0)
             : -1.0f;

  // ---- the macro's own scale ------------------------------------------------
  // Two columns of segments either side of the track, lit from its foot up to
  // the macro's result. Laid out with the meter's own arithmetic so the two
  // line up. Only drawn when a macro has the fader.
  if (driven && bounds.getWidth() >= 22.0f) {
    // The slider's own rectangle. JUCE insets the one this was handed by the
    // thumb's radius. The meter uses the whole component.
    const auto whole = slider.getLocalBounds().toFloat();
    const auto track = meterTrack(whole);

    const int count = meterSegments((int)whole.getHeight());

    // What is left either side of the track, less a pixel of air against the
    // track and another against the edge of the strip.
    const auto lane = juce::jmax(1.5f, (track.getX() - whole.getX()) - 2.0f);

    // All unlit on a silenced channel, the same as a knob's ring.
    const auto onNow =
        live ? juce::jlimit(0, count, juce::roundToInt(reached * (float)count))
             : 0;

    // Unlit in the macro's own colour held down low.
    const auto on = tint.withMultipliedAlpha(0.8f * dim);
    const auto off = tint.withMultipliedAlpha(0.14f * dim);

    for (int i = 0; i < count; ++i) {
      const auto lamp = meterLamp(track, count, i);
      const auto cell =
          juce::Rectangle<float>(0.0f, lamp.getY(), lane, lamp.getHeight());

      const auto corner = juce::jmin(2.0f, cell.getHeight() * 0.4f);

      g.setColour(i < onNow ? on : off);
      g.fillRoundedRectangle(cell.withX(whole.getX() + 1.0f), corner);
      g.fillRoundedRectangle(cell.withX(whole.getRight() - 1.0f - lane),
                             corner);
    }
  }

  // Glass cap: a translucent window on the meter, edged and lit along the
  // top.
  const auto capH = juce::jmax(6.0f, bounds.getWidth() * 0.30f);
  const juce::Rectangle<float> cap(bounds.getX() + 0.5f, fillTop - capH * 0.5f,
                                   bounds.getWidth() - 1.0f, capH);

  // Light enough that the lit segments behind it stay legible. Tinted in the
  // macro's colour when a macro has this fader.
  paintGlassCap(g, cap, dim,
                driven ? tint.withMultipliedAlpha(0.3f * dim)
                       : juce::Colours::white.withAlpha(0.13f * dim),
                false);
}

void LookAndFeel::drawButtonBackground(juce::Graphics &g, juce::Button &button,
                                       const juce::Colour &backgroundColour,
                                       bool shouldDrawButtonAsHighlighted,
                                       bool shouldDrawButtonAsDown) {
  drawButtonFace(g, button, button.getToggleState(), backgroundColour,
                 shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
}

LookAndFeel::LampGang LookAndFeel::lampGangOf(const juce::Component &c) {
  const auto side = c.getProperties().getWithDefault("lampGang", {}).toString();

  if (side == "left")
    return LampGang::Left;

  if (side == "right")
    return LampGang::Right;

  return LampGang::Alone;
}

void LookAndFeel::gangLamps(juce::Component &left, juce::Component &right) {
  left.getProperties().set("lampGang", "left");
  right.getProperties().set("lampGang", "right");
}

juce::Rectangle<float> LookAndFeel::lampCapBounds(juce::Rectangle<float> bounds,
                                                  LampGang gang) {
  // A whole number of pixels, so the cap's edges land on the grid and every
  // pixel round them is fully in or fully out.
  const auto wall = (float)juce::jmax(
      2,
      juce::roundToInt(juce::jlimit(2.0f, 4.0f, bounds.getHeight() * 0.14f)));

  auto cap = snapToPixels(bounds.reduced(wall));

  // Half a wall on the joined side, the neighbour giving the other half. Kept
  // fractional, so the two halves add up to one wall.
  if (gang == LampGang::Left)
    cap.setRight(bounds.getRight() - wall * 0.5f);
  else if (gang == LampGang::Right)
    cap.setLeft(bounds.getX() + wall * 0.5f);

  return cap;
}

juce::Colour LookAndFeel::lampColourOf(const juce::Button &button,
                                       juce::Colour fill) {
  // A face asked for decides, such as the macro panel's colour swatches.
  if (!fill.isTransparent() && fill != colours::panelAlt)
    return fill;

  const auto lit = button.findColour(juce::TextButton::textColourOnId);

  return lit.isTransparent() ? colours::accent : lit;
}

juce::Colour LookAndFeel::lampFace(juce::Colour lamp, bool on) {
  if (!on)
    // Unlit grey. It has to stay darker than every lit lamp, the reds being
    // the darkest.
    return juce::Colour(0xff818079);

  // The lamp seen through the plastic: saturation raised, brightness raised
  // and a little white mixed in.
  return lamp.withMultipliedSaturation(1.25f)
      .withBrightness(juce::jmax(lamp.getBrightness(), 0.92f))
      .interpolatedWith(juce::Colours::white, 0.14f);
}

juce::ColourGradient
LookAndFeel::legendInk(juce::Colour ink, juce::Rectangle<float> cap, bool on) {
  // How much of the lamp a printed legend lets past, at the middle and at
  // the ends.
  const auto middle = on ? 0.74f : 0.94f;
  const auto ends = on ? 0.92f : 1.0f;

  juce::ColourGradient ramp(ink.withAlpha(ends), cap.getX(), cap.getCentreY(),
                            ink.withAlpha(ends), cap.getRight(),
                            cap.getCentreY(), false);

  ramp.addColour(0.5, ink.withAlpha(middle));
  return ramp;
}

juce::Rectangle<float> LookAndFeel::snapToPixels(juce::Rectangle<float> r) {
  const auto l = (float)juce::roundToInt(r.getX());
  const auto t = (float)juce::roundToInt(r.getY());

  return {l, t, (float)juce::roundToInt(r.getRight()) - l,
          (float)juce::roundToInt(r.getBottom()) - t};
}

juce::Colour LookAndFeel::lampLegend() {
  // A near black. Pure black against a lit gold reads as a hole in the cap.
  return juce::Colour(0xff161718);
}

void LookAndFeel::drawLampCap(juce::Graphics &g, juce::Rectangle<float> bounds,
                              juce::Colour lamp, bool on, bool highlighted,
                              bool down, LampGang gang) {
  const auto cap = lampCapBounds(bounds, gang);
  const auto wall = cap.getY() - bounds.getY();
  // Square, with only a little taken off the corners.
  const auto outerCorner = juce::jmin(1.7f, bounds.getHeight() * 0.11f);

  // The moulding of the whole gang. Each half draws it in full and its own
  // clip shows only its half.
  auto well = bounds;

  if (gang == LampGang::Left) {
    well.setWidth(bounds.getWidth() * 2.0f);
  } else if (gang == LampGang::Right) {
    // setX moves the whole rectangle, so the width has to follow or the far
    // edge comes back with it.
    well.setX(bounds.getX() - bounds.getWidth());
    well.setWidth(bounds.getWidth() * 2.0f);
  }

  // ---- the well -----------------------------------------------------------
  // A step darker than the panel it sits in.
  g.setColour(juce::Colour(0xff1a1f26));
  g.fillRoundedRectangle(well, outerCorner);

  // The outside edge of the moulding, lit at the top left and shadowed at the
  // bottom right.
  g.setGradientFill(
      juce::ColourGradient(juce::Colours::white.withAlpha(0.12f), well.getX(),
                           well.getY(), juce::Colours::black.withAlpha(0.40f),
                           well.getRight(), well.getBottom(), false));
  g.drawRoundedRectangle(well.reduced(0.5f), outerCorner, 1.0f);

  // ---- the bevel -----------------------------------------------------------
  // Four facets mitred at the corners, sloping in to the opening. Top and left
  // are lit, bottom and right in shadow. The opening is the same rectangle as
  // the cap, so the facets meet it exactly.
  const auto opening = snapToPixels(well.reduced(wall));

  const juce::Point<float> oTL(well.getX(), well.getY());
  const juce::Point<float> oTR(well.getRight(), well.getY());
  const juce::Point<float> oBR(well.getRight(), well.getBottom());
  const juce::Point<float> oBL(well.getX(), well.getBottom());
  const juce::Point<float> iTL(opening.getX(), opening.getY());
  const juce::Point<float> iTR(opening.getRight(), opening.getY());
  const juce::Point<float> iBR(opening.getRight(), opening.getBottom());
  const juce::Point<float> iBL(opening.getX(), opening.getBottom());

  const auto facet = [&g](juce::Point<float> a, juce::Point<float> b,
                          juce::Point<float> c, juce::Point<float> d,
                          juce::Colour colour) {
    juce::Path quad;
    quad.startNewSubPath(a);
    quad.lineTo(b);
    quad.lineTo(c);
    quad.lineTo(d);
    quad.closeSubPath();

    g.setColour(colour);
    g.fillPath(quad);
  };

  // Top, left, right and bottom facets, in that order.
  facet(oTL, oTR, iTR, iTL, juce::Colours::white.withAlpha(0.055f));
  facet(oBL, oTL, iTL, iBL, juce::Colours::white.withAlpha(0.012f));
  facet(oTR, oBR, iBR, iTR, juce::Colours::black.withAlpha(0.21f));
  facet(oBR, oBL, iBL, iBR, juce::Colours::black.withAlpha(0.34f));

  // The dark seam between the frame's inner edge and the cap.
  g.setColour(juce::Colours::black.withAlpha(0.55f));
  g.drawRect(opening.expanded(0.5f), 1.0f);

  const auto corner = juce::jmax(1.0f, outerCorner - wall * 0.5f);

  // ---- what the lamp is doing ---------------------------------------------
  // The plastic at the middle of the cap. Every shade below is this darkened.
  auto face = lampFace(lamp, on);

  if (down)
    face = face.brighter(0.12f);
  else if (highlighted)
    face = face.brighter(on ? 0.06f : 0.18f);

  // ---- the cast ------------------------------------------------------------
  // A lit cap puts an even trace of its colour over the whole moulding. A
  // halo round the cap would make it read as pressed in.
  if (on) {
    g.setColour(lamp.withAlpha(0.07f));
    g.fillRoundedRectangle(well, outerCorner);
  }

  // ---- standing up ---------------------------------------------------------
  // Unlit and untouched, the cap stands above the moulding: it casts a shadow
  // down and to the right across the bevel. Lit or pressed it is level with
  // the moulding and casts none.
  const bool raised = !on && !down;

  if (raised) {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(well.toNearestIntEdges());

    const auto reach = juce::jmax(1.0f, wall * 0.75f);

    for (int step = 3; step >= 1; --step) {
      const auto t = (float)step / 3.0f;
      g.setColour(juce::Colours::black.withAlpha(0.22f));
      g.fillRoundedRectangle(
          cap.translated(reach * t * 0.7f, reach * t).expanded(0.5f * t),
          corner + t);
    }
  }

  // ---- the cap ------------------------------------------------------------
  // A shallow wash from top to bottom.
  {
    juce::ColourGradient down_(face.darker(0.10f), cap.getCentreX(), cap.getY(),
                               face.darker(0.16f), cap.getCentreX(),
                               cap.getBottom(), false);

    // Brightest a touch above the middle, where the lamp is.
    down_.addColour(0.46, face.brighter(on ? 0.085f : 0.065f));

    g.setGradientFill(down_);
  }

  g.fillRoundedRectangle(cap, corner);

  // The light falls off towards the ends as well. Horizontal, since a round
  // hotspot would be a disc on the wide caps.
  {
    const auto edge = juce::Colours::black.withAlpha(on ? 0.13f : 0.07f);

    juce::ColourGradient sides(edge, cap.getX(), cap.getCentreY(), edge,
                               cap.getRight(), cap.getCentreY(), false);

    // Flat across the middle third, so the word sits on an even face and only
    // the ends darken.
    sides.addColour(0.28, juce::Colours::transparentBlack);
    sides.addColour(0.72, juce::Colours::transparentBlack);

    g.setGradientFill(sides);
    g.fillRoundedRectangle(cap, corner);
  }

  if (down) {
    // Pressed: the wall above throws a shadow across the top of the cap.
    const auto deep = juce::jmax(2.0f, cap.getHeight() * 0.3f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colours::black.withAlpha(0.34f), cap.getCentreX(), cap.getY(),
        juce::Colours::transparentBlack, cap.getCentreX(), cap.getY() + deep,
        false));
    g.fillRoundedRectangle(cap, corner);
  }

  // ---- the cap's edge -----------------------------------------------------
  // Lighter on a lit cap.
  g.setColour(juce::Colours::black.withAlpha(on ? 0.30f : 0.45f));
  g.drawRoundedRectangle(cap.reduced(0.5f), corner, 1.0f);

  // A raised cap's top and left edges catch the light.
  if (raised) {
    g.setColour(juce::Colours::white.withAlpha(0.30f));
    g.fillRect(cap.getX() + 1.0f, cap.getY() + 1.0f, cap.getWidth() - 2.0f,
               1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.14f));
    g.fillRect(cap.getX() + 1.0f, cap.getY() + 2.0f, 1.0f,
               cap.getHeight() - 3.0f);
  }
}

void LookAndFeel::drawButtonFace(juce::Graphics &g, juce::Button &button,
                                 bool on, const juce::Colour &backgroundColour,
                                 bool shouldDrawButtonAsHighlighted,
                                 bool shouldDrawButtonAsDown) {
  const auto gang = lampGangOf(button);

  auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);

  // The half pixel goes back on the joined side, which is left unstroked.
  if (gang == LampGang::Left)
    bounds.setRight(bounds.getRight() + 0.5f);
  else if (gang == LampGang::Right)
    bounds.setLeft(bounds.getX() - 0.5f);

  drawLampCap(g, bounds, lampColourOf(button, backgroundColour), on,
              shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown, gang);

  // Waiting for a controller, drawn on the cap's own edge, since a mute
  // button is too small for a second ring outside it.
  if ((bool)button.getProperties().getWithDefault("learnArmed", false)) {
    const auto corner = juce::jmin(4.5f, bounds.getHeight() * 0.28f);

    g.setColour(colours::learning);
    g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 1.4f);
  }
}

void LookAndFeel::drawButtonText(juce::Graphics &g, juce::TextButton &button,
                                 bool, bool) {
  const auto h = (float)button.getHeight();
  g.setFont(makeFont(juce::jlimit(8.0f, 13.0f, h * 0.58f), true));

  // The same ink whatever the lamp is doing. See lampLegend and legendInk.
  const auto cap =
      lampCapBounds(button.getLocalBounds().toFloat(), lampGangOf(button));

  g.setGradientFill(legendInk(lampLegend(), cap, button.getToggleState()));

  g.drawText(button.getButtonText(), button.getLocalBounds(),
             juce::Justification::centred, false);
}

void LookAndFeel::drawComboBox(juce::Graphics &g, int width, int height, bool,
                               int, int, int, int, juce::ComboBox &box) {
  const auto bounds =
      juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(0.5f);

  const auto fill = box.findColour(juce::ComboBox::backgroundColourId);

  g.setGradientFill(juce::ColourGradient(
      fill.brighter(0.12f), bounds.getCentreX(), bounds.getY(),
      fill.darker(0.05f), bounds.getCentreX(), bounds.getBottom(), false));
  g.fillRoundedRectangle(bounds, 4.0f);

  g.setColour(juce::Colours::white.withAlpha(0.08f));
  g.fillRoundedRectangle(bounds.getX() + 2.0f, bounds.getY() + 1.0f,
                         bounds.getWidth() - 4.0f, 1.0f, 0.5f);

  g.setColour(box.findColour(juce::ComboBox::outlineColourId));
  g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

  juce::Path chevron;
  const auto cx = bounds.getRight() - 12.0f;
  const auto cy = bounds.getCentreY();
  chevron.startNewSubPath(cx - 4.0f, cy - 2.0f);
  chevron.lineTo(cx, cy + 2.5f);
  chevron.lineTo(cx + 4.0f, cy - 2.0f);

  g.setColour(box.findColour(juce::ComboBox::arrowColourId));
  g.strokePath(chevron, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
}

// =============================================================================
// The standalone's title bar.

namespace {
/// A title bar button: a plain shape, dim until the pointer is on it.
class TitleBarButton final : public juce::Button {
public:
  TitleBarButton(const juce::String &name, juce::Path glyph, juce::Colour lit)
      : juce::Button(name), shape(std::move(glyph)), hovered(lit) {}

  void paintButton(juce::Graphics &g, bool highlighted, bool down) override {
    auto area = getLocalBounds().toFloat().reduced((float)getHeight() * 0.32f);

    g.setColour(highlighted || down ? hovered : colours::textDim);
    g.fillPath(shape, shape.getTransformToScaleToFit(area, true));
  }

private:
  juce::Path shape;
  juce::Colour hovered;
};
} // namespace

juce::Button *LookAndFeel::createDocumentWindowButton(int type) {
  constexpr float kThickness = 0.14f;

  juce::Path shape;

  if (type == juce::DocumentWindow::closeButton) {
    shape.addLineSegment({0.0f, 0.0f, 1.0f, 1.0f}, kThickness);
    shape.addLineSegment({1.0f, 0.0f, 0.0f, 1.0f}, kThickness);

    // Lit red under the pointer.
    return new TitleBarButton("close", std::move(shape), colours::muteOn);
  }

  if (type == juce::DocumentWindow::minimiseButton) {
    shape.addLineSegment({0.0f, 0.5f, 1.0f, 0.5f}, kThickness);
    return new TitleBarButton("minimise", std::move(shape), colours::text);
  }

  shape.addLineSegment({0.5f, 0.0f, 0.5f, 1.0f}, kThickness);
  shape.addLineSegment({0.0f, 0.5f, 1.0f, 0.5f}, kThickness);

  return new TitleBarButton("maximise", std::move(shape), colours::text);
}

void LookAndFeel::drawDocumentWindowTitleBar(juce::DocumentWindow &window,
                                             juce::Graphics &g, int w, int h,
                                             int titleSpaceX, int titleSpaceW,
                                             const juce::Image *, bool) {
  if (w * h == 0)
    return;

  const auto bounds = juce::Rectangle<int>(0, 0, w, h);

  // Lit from above and grained, like the panel.
  g.setGradientFill(juce::ColourGradient(colours::panel.brighter(0.10f), 0.0f,
                                         0.0f, colours::panel.darker(0.25f),
                                         0.0f, (float)h, false));
  g.fillRect(bounds);

  paintGrain(g, bounds);

  g.setColour(colours::outline);
  g.fillRect(0, h - 1, w, 1);

  // The name, dimmed when the window is inactive.
  g.setFont(makeFont((float)h * 0.54f, true));
  g.setColour(window.isActiveWindow() ? colours::text : colours::textDim);

  // Centred on the whole window, then held inside the title space. The
  // standalone's Options button sits outside that space, so centring in it
  // alone would sit left of the middle.
  const auto text = window.getName();
  const auto width = juce::jmin(
      titleSpaceW,
      juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), text) + 8);

  const auto x = juce::jlimit(titleSpaceX, titleSpaceX + titleSpaceW - width,
                              (w - width) / 2);

  g.drawText(text, juce::Rectangle<int>(x, 0, width, h),
             juce::Justification::centred, true);
}

} // namespace dm::ui

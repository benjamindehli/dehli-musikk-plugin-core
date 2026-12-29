#pragma once

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"

namespace dm::ui {

/// The Dehli Musikk look and feel: knobs, faders, lamp caps, combo boxes, the
/// standalone title bar and the cached channel background.
///
/// Much of what a control looks like is asked for through its properties, such
/// as "bipolar", "unlit" or "blank" on a knob. The drawing code says what each
/// does.
class LookAndFeel : public juce::LookAndFeel_V4 {
public:
  LookAndFeel();

  void drawRotarySlider(juce::Graphics &, int x, int y, int width, int height,
                        float sliderPosProportional, float rotaryStartAngle,
                        float rotaryEndAngle, juce::Slider &) override;

  void drawLinearSlider(juce::Graphics &, int x, int y, int width, int height,
                        float sliderPos, float minSliderPos, float maxSliderPos,
                        juce::Slider::SliderStyle, juce::Slider &) override;

  /// The resize corner is invisible. It is still there to drag, in the
  /// window's bottom-right corner, and the panel shows where JUCE would draw
  /// its diagonal lines.
  void drawCornerResizer(juce::Graphics &, int, int, bool, bool) override {}

  /// Where a cap sits in a block of two sharing one moulding.
  ///
  /// Each of the two components draws the well of the whole block, and its
  /// own clip shows only its half.
  enum class LampGang { Alone, Left, Right };

  /// Which half of a gang a button is, from its "lampGang" property, so that
  /// its bounds and its moulding always agree.
  static LampGang lampGangOf(const juce::Component &);

  /// Puts a pair into one moulding. Order is left to right.
  static void gangLamps(juce::Component &left, juce::Component &right);

  /// The cap's own rectangle inside a button's bounds, which is what a word
  /// or an icon drawn on the button has to fit. A ganged cap gives up only
  /// half a wall on the side it joins.
  static juce::Rectangle<float> lampCapBounds(juce::Rectangle<float> bounds,
                                              LampGang gang);

  /// The colour of the cap's face at its middle, over the lamp. Unlit, every
  /// cap is the same grey.
  static juce::Colour lampFace(juce::Colour lamp, bool on);

  /// The colour a button's lamp lights: the colour it asked for as its face,
  /// if any, otherwise its lit text colour, otherwise the accent.
  static juce::Colour lampColourOf(const juce::Button &, juce::Colour fill);

  /// A rectangle on whole pixels, so every pixel round a filled shape's edge is
  /// fully in or fully out.
  static juce::Rectangle<float> snapToPixels(juce::Rectangle<float>);

  /// What a word or an icon on a cap is drawn in: the same near-black, lit or
  /// unlit.
  static juce::Colour lampLegend();

  /// The legend ink on a cap, lightest over the middle of a lit cap and very
  /// nearly @p ink when unlit.
  static juce::ColourGradient legendInk(juce::Colour ink,
                                        juce::Rectangle<float> cap, bool on);

  /// A square plastic cap standing in a moulded well, lit from behind when
  /// @p on.
  ///
  /// Unlit and untouched, the cap stands above the moulding, with a shadow
  /// down and to the right across the bevel and its top and left edges
  /// catching the light. On, or under a finger while @p down, it sits level
  /// with the moulding, as a latching switch does.
  ///
  /// @param lamp  the colour behind the plastic, lit or unlit.
  static void drawLampCap(juce::Graphics &, juce::Rectangle<float> bounds,
                          juce::Colour lamp, bool on, bool highlighted,
                          bool down, LampGang gang);

  /// Draws a button as a lamp cap in @p fill, taking its gang from the button.
  void drawButtonFace(juce::Graphics &, juce::Button &, bool engaged,
                      const juce::Colour &fill, bool highlighted, bool down);

  void drawButtonBackground(juce::Graphics &, juce::Button &,
                            const juce::Colour &backgroundColour,
                            bool shouldDrawButtonAsHighlighted,
                            bool shouldDrawButtonAsDown) override;

  void drawButtonText(juce::Graphics &, juce::TextButton &,
                      bool shouldDrawButtonAsHighlighted,
                      bool shouldDrawButtonAsDown) override;

  void drawComboBox(juce::Graphics &, int width, int height, bool isButtonDown,
                    int buttonX, int buttonY, int buttonW, int buttonH,
                    juce::ComboBox &) override;

  /// The standalone's title bar, drawn to match the panel. Reached only in the
  /// standalone, since in a host the host owns the window.
  void drawDocumentWindowTitleBar(juce::DocumentWindow &, juce::Graphics &,
                                  int w, int h, int titleSpaceX,
                                  int titleSpaceW, const juce::Image *icon,
                                  bool drawTitleTextOnLeft) override;

  juce::Button *createDocumentWindowButton(int buttonType) override;

  juce::Font getComboBoxFont(juce::ComboBox &) override;
  juce::Font getPopupMenuFont() override;
  juce::Font getSliderPopupFont(juce::Slider &) override;

  /// paintChannelBackground for @p channel, drawn from a cached picture keyed
  /// by size, scale and colour. The grain starts at each channel's own corner,
  /// so unlit, one picture serves every channel of the same size. Lit, the
  /// picture also holds the brushed texture as paintPanelTexture lays it, so
  /// each channel keeps a picture of its own with its own lines.
  void drawChannelBackground(const juce::Component &channel, juce::Graphics &,
                             juce::Rectangle<int> bounds, juce::Colour base);

  /// The brushed texture as a seamless tile at @p scale, its lines running
  /// across or down, made the first time it is asked for. paintPanelTexture
  /// lays it.
  const juce::Image &brushTile(float scale, bool across);

  /// How many brushed tiles are held, for tests.
  size_t tileCount() const noexcept { return tiles.size(); }

  /// How many channel background pictures are held, for tests.
  size_t backgroundCount() const noexcept { return backgrounds.size(); }

  /// Lights the panel: a key light across the window, glow from lit knobs and
  /// lamps, longer knob shadows and a fine texture. Off by default, so a plugin
  /// keeps its look until it turns this on. A panel that turns it on paints
  /// the light under its controls with paintControlLight, since a knob only
  /// draws its contact shadow while the panel is lit. See paintPanelLight and
  /// paintBackdropFromParent.
  void setPanelLit(bool);

  /// Whether the light is drawn now: lit by setPanelLit and not held back
  /// while a window is being resized.
  bool isPanelLit() const noexcept { return panelLit && !resizing; }

  /// Tells the look and feel that @p window has been resized, from the
  /// window's resized(). A resize repaints the whole window, and the light
  /// makes that about three times as slow, so a drag of the window's corner
  /// is painted unlit. Only a change of size counts, and only once
  /// openSettleMs have passed since the window was first sized, so a window
  /// that opens is painted lit. A single resize, such as a zoom change, is
  /// painted lit too. A resize that comes within dragGapMs of the one before
  /// turns the light off, and the light comes back, with one repaint of the
  /// window, once resizes have stopped for resizeQuietMs.
  void windowResized(juce::Component &window);

  /// Ends a resize now, as the timer does once resizes stop: the light comes
  /// back and the window is repainted. Does nothing outside a resize.
  void endResize();

  /// Whether a resize is holding the light back.
  bool isResizing() const noexcept { return resizing; }

  /// How long after the last resize the light comes back.
  static constexpr int resizeQuietMs = 150;

  /// How close two resizes must be to count as a drag. Longer than
  /// resizeQuietMs, since the time between two steps of a drag includes
  /// painting the first, and a lit paint of a large window at a high scale
  /// can take longer than resizeQuietMs.
  static constexpr int dragGapMs = 500;

  /// How long after a window is first sized its resizes start to count.
  static constexpr int openSettleMs = 1000;

  /// The picture paintBackdropFromParent draws, at @p scale, from a cache.
  /// The picture is keyed by everything the backdrop is painted from: where
  /// the control stands in its panel and in the window, the scale, the colour,
  /// and the state of each knob and lamp whose light falls on it. A lamp or a
  /// meter that redraws on every frame then copies a picture, and the picture
  /// is painted again only when the light behind it changes. A null image when
  /// the control has no parent.
  juce::Image backdropOf(juce::Component &child, float scale,
                         juce::Colour base);

  /// How many backdrop pictures are held, for tests.
  size_t backdropCount() const noexcept { return backdrops.size(); }

private:
  bool panelLit = false;

  /// Set from the second of a run of resizes until they stop.
  bool resizing = false;

  /// When the window was first sized and when it was last resized, from
  /// Time::getMillisecondCounter.
  juce::uint32 firstResize = 0;
  juce::uint32 lastResize = 0;

  /// The size the last counted resize left the window at.
  juce::Rectangle<int> resizedSize;

  /// The window being resized, repainted when the light comes back.
  juce::Component::SafePointer<juce::Component> resizedWindow;

  /// Brings the light back once resizes have stopped. One per look and feel,
  /// so each plugin instance has its own.
  struct ResizeQuiet : juce::Timer {
    explicit ResizeQuiet(LookAndFeel &o) : owner(o) {}
    void timerCallback() override { owner.endResize(); }
    LookAndFeel &owner;
  };
  ResizeQuiet resizeQuiet{*this};

  /// Backdrops by key. Emptied when it grows past a limit, since keys from
  /// light that has since changed are never asked for again.
  std::unordered_map<std::uint64_t, juce::Image> backdrops;

  struct Background {
    int width = 0, height = 0;
    float scale = 0.0f;
    juce::uint32 base = 0;
    bool lit = false;
    juce::Point<int> at;
    juce::Image picture;
  };

  /// The pictures in use at once: a few sizes unlit, one for each channel in
  /// view lit. The oldest goes first, since a resize makes the old sizes
  /// useless.
  std::vector<Background> backgrounds;
  static constexpr std::size_t kBackgroundLimit = 48;

  struct Tile {
    float scale = 0.0f;
    bool across = false;
    juce::Image picture;
  };

  /// The brushed tile for each direction at the scales in use.
  std::vector<Tile> tiles;

  /// Keeps the grain tile alive while any editor is open, so it is released
  /// on the message thread when the last editor closes. A static here would
  /// deadlock against the loader lock on Windows. See GrainTile in Theme.h.
  /// Held for its lifetime alone.
  juce::SharedResourcePointer<GrainTile> grainHolder;
};

/// The one place that makes a font.
juce::Font makeFont(float height, bool bold = false);

/// Fills a channel background: base colour, grain, a lighter left edge, a
/// darker right one and a band of shade along the top.
void paintChannelBackground(juce::Graphics &, juce::Rectangle<int> bounds,
                            juce::Colour base);

/// The colour that background has at height `y` of `height`, leaving out
/// the grain and the shade, for a control that paints an opaque backdrop to
/// match it.
juce::Colour channelBackgroundAt(juce::Colour base, int y, int height);

/// The same, through the component's look and feel when it is this
/// plugin's, so the picture it keeps is used.
void paintChannelBackground(const juce::Component &, juce::Graphics &,
                            juce::Rectangle<int> bounds, juce::Colour base);

/// Whether the component's look and feel is this module's with the panel lit.
bool isPanelLit(const juce::Component &);

/// The key light over part of a panel: a lamp far off above the top left, so
/// it crosses the window in straight bands along the way the knob shadows
/// fall. It is a little lighter towards the top left of the window and only
/// gets darker towards the bottom right, over a ground made 10% darker to make
/// up for what the light adds. Measured from the window, so neighbouring
/// panels join without a seam. Does nothing on an unlit panel.
/// paintChannelBackground with a component calls it, so a channel needs no
/// call of its own.
void paintPanelLight(const juce::Component &, juce::Graphics &,
                     juce::Rectangle<int> area);

/// The lit panel's brushed texture over @p area of a panel, the same as the
/// channels have. Its lines run down the area, as on the channels, or with
/// @p across they run across it, for a panel wider than it is tall. Call it
/// after the panel's fill and before its key light. A @p corner keeps it
/// inside a rectangle with corners rounded that much. It is copied from a
/// seamless tile the look and feel keeps, laid from the panel's place in the
/// window, so neighbouring panels each show their own lines and the texture
/// moves with anything a viewport scrolls. paintChannelBackground with a
/// component lays it on a channel. Does nothing on an unlit panel.
void paintPanelTexture(const juce::Component &, juce::Graphics &,
                       juce::Rectangle<int> area, bool across = false,
                       float corner = 0.0f);

/// The light the controls on a panel give off, painted on the panel before
/// they draw: each knob's cast shadow and the glow of its lit ring, and the
/// glow of each lit lamp. It reaches into children that are neither controls
/// nor opaque, such as a labelled knob. Each glow fades out just inside the
/// panel's left and right edges, so it never stops in a hard line where the
/// next panel starts. Does nothing on an unlit panel.
///
/// @param cover  a child that hides what scrolls under it, such as a header
/// cap. A control behind it whose middle it covers gives off no light, and a
/// control in front of it still does.
void paintControlLight(juce::Component &panel, juce::Graphics &,
                       const juce::Component *cover = nullptr);

/// Repaints the light of each knob and lamp under @p root whose light has
/// changed since the last call. A control repaints only its own bounds, and
/// its glow and shadow reach past them onto the panel, so a plugin calls this
/// from a timer it already runs. Keeps a small record on each control of how
/// lit it is, its colour, whether it is on and enabled, and the flags that
/// darken it. Where it stands is left out, so scrolling repaints nothing
/// extra. The first call only writes the records. Does nothing on an unlit
/// panel. Returns the areas it repainted, in @p root's coordinates.
juce::RectangleList<int> repaintChangedLight(juce::Component &root);

/// For an opaque control that stands on a channel and paints its own
/// backdrop: paints the parent's background behind it with the light, the
/// glow and the shadows that fall there, so the control shows no flat patch.
/// Returns false on an unlit panel, where the control paints its plain
/// backdrop as before.
bool paintBackdropFromParent(juce::Component &, juce::Graphics &,
                             juce::Colour base = colours::channel);

/// The picture paintBackdropFromParent draws, for a control that draws it more
/// than once, such as inside its face as well as behind it. A null image on an
/// unlit panel.
juce::Image backdropFromParent(juce::Component &, juce::Graphics &,
                               juce::Colour base = colours::channel);

/// The colour of a backdrop picture averaged over a lamp's glass, so the glass
/// takes the light that falls there and none of the panel's texture.
///
/// @param picture  a backdrop, such as backdropFromParent returns, at any
/// scale.
/// @param bounds  where the picture is drawn, in the control's coordinates.
/// @param glass  the face, in the same coordinates.
juce::Colour averageColour(const juce::Image &picture,
                           juce::Rectangle<float> bounds,
                           juce::Rectangle<float> glass);

/// Picks out the row under the pointer with a band of plain light, so it
/// lifts every channel's colour by the same amount.
void paintRowHighlight(juce::Graphics &, juce::Rectangle<int> row);

/// The same wash turned on its side, marking the channel under the pointer.
void paintColumnHighlight(juce::Graphics &, juce::Rectangle<int> strip);

/// The ground a lit readout sits on: the tuning digits and the shape glyph.
/// A faint accent wash, lifted further when @p hovered.
void paintDisplayGround(juce::Graphics &, juce::Rectangle<float> area,
                        float corner, bool hovered,
                        juce::Colour tint = colours::accent);

/// The pocket milled into the panel behind a group of controls on the top bar
/// and the bars under it.
void paintGroupPocket(juce::Graphics &, juce::Rectangle<int> group);

/// The floor of a pocket alone, for a bar that lays something in it before
/// the shading goes on.
void paintGroupPocketFill(juce::Graphics &, juce::Rectangle<int> group);

/// The shading round the inside of a pocket on its own, for drawing again
/// over something laid in the pocket.
void paintGroupPocketShade(juce::Graphics &, juce::Rectangle<int> group);

/// The lip around the opening a screen or a lamp is set into, drawn outside
/// @p opening.
///
/// Call it before drawing the face. The lip and its shadow stay outside the
/// opening, so a translucent face shows the panel through it.
///
/// @param opening  the face that will be drawn over it.
/// @param corner  that face's own corner radius. Half the height gives a
/// round hole.
/// @param depth  how far the lip stands out, in pixels.
void paintRecess(juce::Graphics &, juce::Rectangle<float> opening, float corner,
                 float depth = 1.0f);

/// Strokes a path the way a phosphor screen shows one, in three passes: a
/// wide faint bloom, a narrower brighter one, then the trace itself.
void strokeGlowing(juce::Graphics &, const juce::Path &, juce::Colour,
                   float thickness);

/// The Dehli Musikk logo. Returns null if parsing the drawing fails.
std::unique_ptr<juce::Drawable> logoMakersMark();

} // namespace dm::ui

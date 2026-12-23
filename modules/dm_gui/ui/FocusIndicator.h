#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace dm::ui {

/// Shows which control has keyboard focus, with white corners drawn over the
/// window around it.
///
/// A plugin adds one as the last child of its editor. It covers the editor,
/// stays in front of everything, and takes no clicks. The mark shows when the
/// focus moves to a control in the editor while no mouse button is down,
/// which is the keyboard moving it, and goes away at the next click anywhere,
/// so a click leaves no mark behind. The focus coming back to the control a
/// click left it on, as it does when a menu or another window closes, keeps
/// the mark away until the keyboard moves the focus on. It follows the control
/// while the panel under it scrolls, and is cut to the part of the panels the
/// control is seen through.
///
/// It listens to the desktop for focus changes and clicks, and stops when it
/// is destroyed, so it holds nothing beyond its own lifetime.
class FocusIndicator final : public juce::Component,
                             private juce::FocusChangeListener,
                             private juce::Timer {
public:
  FocusIndicator();
  ~FocusIndicator() override;

  /// Shows the mark around @p control, as moving the focus there with the
  /// keyboard would. For a plugin that moves the focus itself, and for tests,
  /// since a window that is not on screen cannot take the focus.
  void showFor(juce::Component &control);

  /// Puts the mark away, as a click does.
  void hide();

  /// What the mark does when the focus moves to @p focused, which is nullptr
  /// when nothing in the plugin has it. @p byPointer is whether a mouse
  /// button is down, which means a click moved it. Called by the desktop's
  /// focus changes, and public for tests, since a window that is not on
  /// screen cannot take the focus.
  void focusMoved(juce::Component *focused, bool byPointer);

  /// The control the mark is round, or nullptr while it is put away.
  juce::Component *shownFor() const noexcept { return target.getComponent(); }

  /// Where the mark is drawn round, in this component's coordinates, or an
  /// empty rectangle while it is put away or the control is out of sight.
  juce::Rectangle<int> markArea() const;

  void paint(juce::Graphics &) override;
  void parentHierarchyChanged() override;
  void parentSizeChanged() override;

  /// How far the mark reaches outside a control's bounds, its dark edge
  /// included.
  static constexpr int kReach = 3;

private:
  void globalFocusChanged(juce::Component *) override;
  void timerCallback() override;

  void fitParent();
  void moveMark();

  /// Hears every click on the desktop, apart from the component's own mouse
  /// listener, which hears only clicks on this component.
  struct Clicks final : juce::MouseListener {
    explicit Clicks(FocusIndicator &o) : owner(o) {}
    void mouseDown(const juce::MouseEvent &) override { owner.clicked(); }
    FocusIndicator &owner;
  };

  /// Puts the mark away and remembers where the click leaves the focus.
  void clicked();

  Clicks clicks{*this};

  juce::Component::SafePointer<juce::Component> target;

  /// The control a click last left the focus on, until the keyboard moves it.
  /// The focus coming back here shows no mark.
  juce::Component::SafePointer<juce::Component> clickedOn;

  /// Where the mark was last drawn, so moving it repaints only the two places.
  juce::Rectangle<int> drawnAt;
};

/// The mark itself, around @p control's bounds, for a plugin that draws it in
/// a picture of its own.
void paintFocusMark(juce::Graphics &, juce::Rectangle<float> control);

} // namespace dm::ui

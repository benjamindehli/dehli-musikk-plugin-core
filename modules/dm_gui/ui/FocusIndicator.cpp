#include "FocusIndicator.h"

#include "Theme.h"

namespace dm::ui {

namespace {
/// How long each corner's arms are, at most. A small control gets shorter
/// ones, so its four corners stay apart.
constexpr float kFocusArm = 6.0f;

/// How dark the edge round the white is.
constexpr float kFocusEdge = 0.7f;
} // namespace

FocusIndicator::FocusIndicator() {
  setInterceptsMouseClicks(false, false);
  setAlwaysOnTop(true);
  setAccessible(false);
  setWantsKeyboardFocus(false);

  juce::Desktop::getInstance().addFocusChangeListener(this);
  juce::Desktop::getInstance().addGlobalMouseListener(&clicks);
}

FocusIndicator::~FocusIndicator() {
  juce::Desktop::getInstance().removeGlobalMouseListener(&clicks);
  juce::Desktop::getInstance().removeFocusChangeListener(this);
}

void FocusIndicator::showFor(juce::Component &control) {
  clickedOn = nullptr;
  target = &control;
  moveMark();
  startTimerHz(30);
}

void FocusIndicator::hide() {
  target = nullptr;
  stopTimer();
  moveMark();
}

juce::Rectangle<int> FocusIndicator::markArea() const {
  auto *parent = getParentComponent();
  auto *control = target.getComponent();

  if (parent == nullptr || control == nullptr || control == parent ||
      !parent->isParentOf(control))
    return {};

  // Seen only where every panel between the control and the editor shows it,
  // so a control scrolled out of a viewport or under its edge is cut there.
  auto seen = parent->getLocalArea(control, control->getLocalBounds());
  auto area = seen.expanded(kReach);

  for (auto *up = control; up != parent; up = up->getParentComponent()) {
    if (!up->isVisible())
      return {};

    if (auto *panel = up->getParentComponent(); panel != parent) {
      const auto shown = parent->getLocalArea(panel, panel->getLocalBounds());
      seen = seen.getIntersection(shown);
      area = area.getIntersection(shown);
    }
  }

  return seen.isEmpty() ? juce::Rectangle<int>() : area;
}

void FocusIndicator::paint(juce::Graphics &g) {
  const auto area = markArea();
  if (area.isEmpty() || target == nullptr)
    return;

  // Cut to what is seen of the control, with the mark around its own bounds,
  // so a mark half scrolled away keeps its shape at the edge that shows.
  juce::Graphics::ScopedSaveState keep(g);
  g.reduceClipRegion(area);
  paintFocusMark(
      g,
      getLocalArea(target.getComponent(), target->getLocalBounds()).toFloat());
}

void FocusIndicator::parentHierarchyChanged() { fitParent(); }

void FocusIndicator::parentSizeChanged() { fitParent(); }

void FocusIndicator::fitParent() {
  if (auto *parent = getParentComponent())
    setBounds(parent->getLocalBounds());
}

void FocusIndicator::globalFocusChanged(juce::Component *focused) {
  // A click moves the focus before the click itself is passed on, so a
  // button held down means the pointer moved it.
  focusMoved(focused,
             juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown());
}

void FocusIndicator::focusMoved(juce::Component *focused, bool byPointer) {
  auto *parent = getParentComponent();

  const bool inside = focused != nullptr && parent != nullptr &&
                      (focused == parent || parent->isParentOf(focused));

  // JUCE gives the focus back to the control that last had it when the
  // window gets it back, with no button down. Coming back to where a click
  // left it is the window's doing, and the keyboard's own moves start from
  // any other control in the plugin.
  const bool cameBack =
      focused != nullptr && focused == clickedOn.getComponent();

  if (byPointer)
    clickedOn = focused;
  else if (inside && !cameBack)
    clickedOn = nullptr;

  if (!inside || focused == parent || byPointer || cameBack) {
    hide();
    return;
  }

  showFor(*focused);
}

void FocusIndicator::clicked() {
  // A click on something that takes no focus leaves it where it was, and a
  // click that moves it is caught by focusMoved first.
  if (auto *focused = juce::Component::getCurrentlyFocusedComponent())
    clickedOn = focused;

  hide();
}

void FocusIndicator::timerCallback() {
  if (markArea() != drawnAt)
    moveMark();
}

void FocusIndicator::moveMark() {
  const auto now = markArea();

  // A pixel more, for the antialiased edge.
  repaint(drawnAt.expanded(1));
  repaint(now.expanded(1));
  drawnAt = now;
}

void paintFocusMark(juce::Graphics &g, juce::Rectangle<float> control) {
  // Corners only, in white. Every other edge on the panel is a full outline,
  // so four corners read as something laid over the panel, and white is the
  // one colour no control is lit in.
  // The white line runs along the middle of the dark one, which ends at
  // kReach.
  constexpr float kDark = 3.5f;
  constexpr float kWhite = 1.5f;
  const auto edge =
      control.expanded((float)FocusIndicator::kReach - kDark * 0.5f);
  const auto arm =
      juce::jmin(kFocusArm, edge.getWidth() * 0.3f, edge.getHeight() * 0.3f);

  const auto l = edge.getX();
  const auto t = edge.getY();
  const auto r = edge.getRight();
  const auto b = edge.getBottom();

  juce::Path corners;
  corners.startNewSubPath(l, t + arm);
  corners.lineTo(l, t);
  corners.lineTo(l + arm, t);
  corners.startNewSubPath(r - arm, t);
  corners.lineTo(r, t);
  corners.lineTo(r, t + arm);
  corners.startNewSubPath(r, b - arm);
  corners.lineTo(r, b);
  corners.lineTo(r - arm, b);
  corners.startNewSubPath(l + arm, b);
  corners.lineTo(l, b);
  corners.lineTo(l, b - arm);

  // A dark edge either side of the white, so the corners read on a lit lamp
  // as well as on the dark panel.
  g.setColour(juce::Colours::black.withAlpha(kFocusEdge));
  g.strokePath(corners, juce::PathStrokeType(kDark));
  g.setColour(juce::Colours::white);
  g.strokePath(corners, juce::PathStrokeType(kWhite));
}

} // namespace dm::ui

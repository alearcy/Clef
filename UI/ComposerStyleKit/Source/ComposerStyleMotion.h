#pragma once
// UI13: motion. Brief, calm transitions where a state changes; the model changes at once, only the
// picture interpolates. Built on juce_animation, refreshed on the display's vertical blank.
#include <juce_animation/juce_animation.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace composer::style::motion
{
// Durations in milliseconds (tokens.json "motion").
inline constexpr int fast = 120; // hover, press, toggle, chip; exits of menus and dialogs
inline constexpr int base = 180; // menus, popovers, dialogs, note and part fades, tabs, zoom commands
inline constexpr int slow = 250; // panels, drawers, view changes

// The one entry and move curve, cubic-bezier(0.2, 0, 0, 1), and the exit curve, cubic-bezier(0.4, 0, 1, 1).
float easeOut(float progress);
float easeIn(float progress);

enum class Curve { out, in };
enum class Kind
{
    move,  // position, size, opacity: instant under Reduce Motion
    colour // a colour fade of `fast` length: kept under Reduce Motion
};

// macOS Reduce Motion (System Settings > Accessibility > Display).
bool reduceMotion();
// Off for headless renders, snapshots and tests: every transition lands on its final value at once.
void setEnabled(bool);
bool enabled();
// The duration a transition of `kind` really takes now: 0 when motion is off, or for a move under
// Reduce Motion.
int duration(int ms, Kind kind = Kind::move);

// A value that eases from where it is to a target. A new target retargets from the current value:
// no queue, no jump back. Off screen (no peer: renders, snapshots) or with motion off it lands at once.
class Tween
{
public:
    Tween(juce::Component& host, std::function<void()> onFrame, float initial = 0.0f);
    ~Tween();
    void set(float target, int ms, Curve curve = Curve::out, Kind kind = Kind::move);
    void jump(float value);
    float value() const { return current; }
    float target() const { return goal; }
    bool moving() const { return current != goal; }
    // Steps the running transition to a timestamp, as the vertical blank does (tests).
    void updateAt(double timestampMs);
private:
    void stop();
    juce::Component& host;
    std::function<void()> frame;
    float current, goal, from = 0.0f;
    juce::VBlankAttachment vblank;
    std::optional<juce::Animator> animator;
};

// Hover, press and lit states that fade instead of switching in one frame. A painter asks for the
// shown level (0..1) of a state of a component; the component repaints itself until it arrives.
enum class State { hover, press, lit, focus };
float shown(juce::Component&, State, bool on);

// D147: the clock of the translucent light (`style::paintSheen`) that crosses a component while work runs in the
// background or a notice waits. The one motion that repeats: it repaints its component, at most 60 times a second and
// only while the light crosses. No light off screen, with motion off or under Reduce Motion.
class Sheen
{
public:
    Sheen(juce::Component& host, double crossingMs, double restMs = 0.0);
    void setRunning(bool);
    bool running() const { return vblank != nullptr; }
    // 0…1 through the crossing; nothing while there is no light to draw.
    std::optional<float> phase() const { return shown; }
    // Steps the light to a timestamp, as the vertical blank does (tests); the first one starts it.
    void updateAt(double timestampMs);
private:
    void show(std::optional<float>);
    juce::Component& host;
    const double crossing, rest;
    std::optional<double> started, lastFrame;
    std::optional<float> shown;
    std::unique_ptr<juce::VBlankAttachment> vblank;
};

// Fades the picture now drawn in `area` of `host` out over what is drawn there next: a tab switch
// cross-fades (`base`, ease-out); a closing dialog fades out (`fast`, ease-in). Clicks go straight
// through. Nothing happens off screen or with motion off.
void crossFade(juce::Component& host, juce::Rectangle<int> area, int ms = base, Curve curve = Curve::out);
// D121: a view switch. The old picture of `area` fades while the new content opens through a window
// that grows from `from` (host coordinates) to the whole area. Call it before the change, like crossFade.
// It returns the overlay (null when nothing is shown). UI14: `showLive` then makes the new content stay live
// under it, for a view that glides while the switch runs (the editor's grid widening); without it the new picture
// is taken once, so heavy content is not repainted on every frame.
juce::Component* reveal(juce::Component& host, juce::Rectangle<int> area, juce::Rectangle<int> from, int ms = slow);
void showLive(juce::Component* overlay);
// Fades a component (a menu window, a dialog) in from transparent over `base`. Off screen or with
// motion off it simply shows.
void fadeIn(juce::Component&);
}

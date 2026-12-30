#pragma once
#include <limits>
#include <juce_gui_basics/juce_gui_basics.h>
#include "ComposerStyleMotion.h"
#include "ComposerStyleTheme.h"
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace composer::style
{
// Native logical pixels; these constants and tokens.json are checked together.
namespace colours
{
inline const juce::Colour& background = activePalette().background;
inline const juce::Colour& panel = activePalette().panel;
inline const juce::Colour& canvas = activePalette().canvas;
inline const juce::Colour& field = activePalette().field;
inline const juce::Colour& text = activePalette().text;
inline const juce::Colour& secondary = activePalette().secondary;
inline const juce::Colour& disabled = activePalette().disabled;
inline const juce::Colour& accent = activePalette().accent;
inline const juce::Colour& peacock = activePalette().peacock;
inline const juce::Colour& oxblood = activePalette().oxblood;
inline const juce::Colour& danger = activePalette().danger;
// Solo is the one warm lamp in the palette: yellow reads as "solo" without competing with the
// accent (active) or the oxblood used for mute and the recording counterpoint.
inline const juce::Colour& solo = activePalette().solo;
inline const juce::Colour& divider = activePalette().divider;
inline const juce::Colour& grid = activePalette().grid;
inline const juce::Colour& barLine = activePalette().barLine;
inline const juce::Colour& cap = activePalette().cap;
inline const juce::Colour& capLight = activePalette().capLight;
inline const juce::Colour& capDark = activePalette().capDark;
// The global band (tempo, markers, arrangement): a recessed header and a faintly tinted lane,
// so document-wide lanes never read as tracks.
inline const juce::Colour& globalHeader = activePalette().globalHeader;
inline const juce::Colour& globalLane = activePalette().globalLane;
// D61: automation lanes sit recessed under their track, one step darker than a track row.
inline const juce::Colour& automationHeader = activePalette().automationHeader;
inline const juce::Colour& automationLane = activePalette().automationLane;
// D86: the score lane's staff lines, bar and ledger lines, and a selected note.
inline const juce::Colour& scoreStaff = activePalette().scoreStaff;
inline const juce::Colour& scoreBar = activePalette().scoreBar;
inline const juce::Colour& scoreSelected = activePalette().scoreSelected;
// D61.2: a Region lane outside every part, where no Region point can live.
inline const juce::Colour& automationOutside = activePalette().automationOutside;
// D58: the outline of an insert whose plugin hears a sidechain; no role or lamp uses lavender.
inline const juce::Colour& sidechain = activePalette().sidechain;
// D59: MIDI pins and cables in a rack graph; audio stays accent, so the two never mix.
inline const juce::Colour& midi = activePalette().midi;
// D06.3 (revised 2026-11-13): a piano-roll row outside the scale in force: a 3-pixel edge in this
// red at the visible left of the grid (and at each scale change), the row tinted with it at 5 %.
inline const juce::Colour& outOfScale = activePalette().outOfScale;
// D101: the track band's "+" (create a track), orange so it never reads as a global lane's "+".
inline const juce::Colour& create = activePalette().create;
// The field control's hover edge (and the checkbox box), in the bar-line tone: 1.8:1 on panel.
// UI10 Fix 7: at rest controls read by their fill.
inline const juce::Colour& controlEdge = activePalette().controlEdge;
// The piano roll's lines over its pitch rows, softer than the arrangement's: beat and subdivision lines at
// 45 %, bar lines at 60 %, so the notes lead and the rows stay readable.
inline const juce::Colour& rollGrid = activePalette().rollGrid;
inline const juce::Colour& rollBarLine = activePalette().rollBarLine;
// The content of a selected arrangement part, one neutral tone on every track; its title keeps the track colour.
inline const juce::Colour& selectedPart = activePalette().selectedPart;
inline const juce::Colour& selectedPartMuted = activePalette().selectedPartMuted;
inline const juce::Colour& barShade = activePalette().barShade;
// Nine muted hues. Minimum pairwise CIELAB distance is 19.4 so adjacent tracks never merge;
// every colour keeps a >= 4.9:1 label and stays visible against the canvas.
inline const std::array<juce::Colour, 9> tracks {{
    juce::Colour(0xff2e7d6e), juce::Colour(0xffa8703a), juce::Colour(0xff4a6ba8),
    juce::Colour(0xff8b6fa8), juce::Colour(0xff5e8f62), juce::Colour(0xffa83c2c),
    juce::Colour(0xff6e9ab8), juce::Colour(0xff8f8a34), juce::Colour(0xffb06a7c)
}};
// D154: the voices found in a part, by role from the top: Melody, Second, Third, Middle, Voice 5, Voice 6, Tenor, Bass.
// Lighter than the track colours, so a voice's number stays dark and never reads as a track.
inline const std::array<juce::Colour, 8> voices {{
    juce::Colour(0xffdb8a72), juce::Colour(0xffd9ae52), juce::Colour(0xffc48bc4), juce::Colour(0xff86b878),
    juce::Colour(0xffc9d3a0), juce::Colour(0xffb09a8c), juce::Colour(0xff5fb4bc), juce::Colour(0xff8fa5de)
}};
}
namespace metrics
{
// D145: `small` is the smallest text. Letters drawn as part of a glyph take `glyphMark` instead.
inline constexpr int body = 12, small = 11, heading = 13, toolTarget = 28,
    controlHeight = 24, toolGlyph = 18, controlRadius = 4, panelRadius = 6, sectionGap = 12, nesting = 16, stripe = 3, channelWidth = 92,
    channelGap = 1, minimumHeaderWidth = 160, folderHeight = 24,
    transportHeight = 46, menuBarHeight = 28, inspectorWidth = 208, statusHeight = 24, tabHeight = 28,
    workspacePadding = 12, minimumWindowWidth = 1024, minimumWindowHeight = 640, railWidth = 2;
inline constexpr float glyphMark = 9.0f;
}

// Piano-roll layout. The host owns zoom, scroll and the chosen grid value.
namespace roll
{
inline constexpr int keybedWidth = 56, rulerHeight = 24,
    pitchRowDefault = 12, pitchRowMinimum = 6, pitchRowMaximum = 24,
    handleWidth = 3, playheadWidth = 1,
    velocityLaneHeight = 72, controllerLaneHeight = 64,
    laneMinimumHeight = 24, laneMaximumHeight = 240, laneGutterHeight = 4,
    laneHeaderButton = 14, velocityBarWidth = 3, minimumGridPixels = 7;
}

juce::Font font(float height = metrics::body);
juce::Colour foregroundFor(juce::Colour opaqueBackground);

enum class Icon { select, draw, erase, paint, folder, chevronRight, chevronDown, plus, close, play, stop, record,
    rewind, loop, settings, metronome, punch, minus, fitWidth, fitHeight, marker, arrangement, chain, chainBroken,
    sendPre, sendPost, panelLeft, scissors, conductor, shape, capture, search, warning, chord, hidden, triplet, dotted,
    trackMidi, trackAudio, reverse, muted, layers, gainLine, transpose, glue, freeze, range, sequencer, editor, racks, mixer, assistant, info, pin, trackOutput, visibility, orchestra };
void drawIcon(juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);
// UI19: the one expand/collapse arrow. A chevron (right = closed, down = open) of `size` pixels centred in `area`;
// 14 px is the smallest that reads as a control, 16 px in list rows and headers.
inline void drawDisclosure(juce::Graphics& g, juce::Rectangle<float> area, bool open, juce::Colour colour, float size = 16.0f)
{ drawIcon(g, open ? Icon::chevronDown : Icon::chevronRight, area.withSizeKeepingCentre(size, size), colour); }
// The one checkbox: a 16-px box with an `accent` tick, `disabled` when it cannot change. The toggle button and list
// rows that carry a tick draw it.
void paintCheckbox(juce::Graphics&, juce::Rectangle<float> box, bool ticked, bool enabled, float hover);
// A caption naming a menu: a trailing "▾" in `text` is drawn as the chevron (the typed character is too small to read).
// Uses the current font; text without the mark is drawn as it is.
void drawMenuCaption(juce::Graphics&, const juce::String& text, juce::Rectangle<int> area, juce::Justification, juce::Colour);
// The width `drawMenuCaption` needs.
int menuCaptionWidth(const juce::Font&, const juce::String& text);
// A glyph-only button that shows the disclosure chevron: `setOpen` follows the state it controls.
class DisclosureGlyphButton : public juce::Button
{
public:
    DisclosureGlyphButton() : juce::Button("Disclosure") { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void setOpen(bool shouldBeOpen) { open = shouldBeOpen; repaint(); }
    bool isOpen() const { return open; }
    void paintButton(juce::Graphics& g, bool highlighted, bool) override
    {
        const auto colour = !isEnabled() ? juce::Colour(activePalette().disabled) : highlighted ? juce::Colour(activePalette().accent) : juce::Colour(activePalette().text);
        drawDisclosure(g, getLocalBounds().toFloat(), open, colour, 16.0f);
    }
private:
    bool open = false;
};
// The indeterminate progress bar (D97 loading screen, D87 ARA render): a `field` track with 2-px corners and a 30 %
// `accent` highlight crossing it, eased at both ends. `phase` is 0…1 through one sweep (1.6 s).
inline constexpr double sweepSeconds = 1.6;
void paintSweepBar(juce::Graphics&, juce::Rectangle<float> bar, double phase);
// The phase now, for a sweep that started at `startedMs` on juce::Time::getMillisecondCounterHiRes().
double sweepPhase(double startedMs = 0.0);
// D147: a translucent light crossing a rounded surface from edge to edge, over its body and under its text. `phase` is
// 0…1 through one crossing (motion::Sheen); `light` carries its strength in its alpha, `share` its width in the area's.
void paintSheen(juce::Graphics&, juce::Rectangle<float> area, float corner, float phase, juce::Colour light, float share);
// D58: a slot button outlined in `colours::sidechain` while its plugin hears a sidechain.
void setSidechainOutline(juce::Button&, bool);
// D88: a slot button whose plugin is quarantined: a 1.5-pixel `colours::danger` outline, the warning
// glyph before its label and the label in danger. The host leaves the body `field`.
void setQuarantineMark(juce::Button&, bool);
// D123: an audio track's ARA slot carries a small bold "ARA" tag at the left of its caption. Empty: a `divider` tag
// with a `secondary` word and the label (the "+") centred on the whole slot; loaded: an `accent` tag with a dark word
// and the plugin's name after it. With the quarantine mark the tag turns `danger` and the label keeps D88's glyph.
enum class AraTag { none, empty, loaded };
void setAraTag(juce::Button&, AraTag);
AraTag araTag(const juce::Button&);
// A global-band lane header: recessed surface, the lane's glyph and an uppercase caption starting
// at `textX`. The host paints its own controls (chevron, values) over it.
void paintGlobalHeader(juce::Graphics&, juce::Rectangle<int>, Icon, const juce::String& caption);
// D101: the sticky track band between the global band and the first track row: the
// track search field and the "+" creation menu in the header column.
inline constexpr int trackBandHeight = 42, timelineGap = 12;
// Flat transport surface: one drawn bar for the global transport and its readouts.
void paintTransportBar(juce::Graphics&, juce::Rectangle<int>, bool joinedLeft = false);
// Round only the outside of a composed panel, including its child surfaces.
void paintPanelCorners(juce::Graphics&, juce::Rectangle<int>);
std::uint8_t segmentsFor(char);
// D57: seven-segment counters in the current transport colour.
void paintSegmentDisplay(juce::Graphics&, juce::Rectangle<int>, const juce::String&, juce::Colour);
// UI11: the audio device's sample rate, bit depth and buffer beside the counters, each group apart behind a
// divider. Wide, it names its units ("48 kHz | 24 bit | 256 smp"); at compactWidth it shows the three numbers
// between dividers. 0 reads as unavailable; a buffer of 0 leaves its group out.
class FormatDisplay final : public juce::Button
{
public:
    static constexpr int wideWidth = 176, compactWidth = 104;
    FormatDisplay();
    void setFormat(double sampleRate, int bitDepth, int bufferSize = 0);
    juce::String rateText() const;
    juce::String depthText() const;
    juce::String bufferText() const;
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    double rate = 0;
    int bits = 0, buffer = 0;
};
// The pointer carries the armed tool's own glyph (draw, paint, erase), so the mouse never hides
// which tool is active; Select returns the platform arrow. Cursors are cached, so a host can
// compare the cursor it set with the one it asks for and the platform handle is built once.
juce::MouseCursor toolCursor(Icon);
// The same cursor artwork (26 pixels, dark halo, no background), exposed so a host can render or
// document its pointer without creating a platform cursor.
juce::Image toolCursorImage(Icon);
// D71: the part-edge stretch pointer (Control over a part's edge band): a horizontal double arrow with a
// compressed zigzag in the middle, black on a white halo like the platform's resize cursors. The image is
// 48 pixels for a 24-point cursor (2× for Retina); the hotspot is its centre.
juce::Image stretchCursorImage();
juce::MouseCursor stretchCursor();

// D101: a search field (track filter in the arrangement and in the mixer): a text field with the
// search glyph at the left and, while it holds text, a clear glyph (✕, no button tile) at the right.
// Escape or a click on the glyph clears the text; Escape then calls onEscape so the host can return
// focus. The host owns matching and the hint text.
class SearchField final : public juce::TextEditor, private juce::TextEditor::Listener
{
public:
    SearchField();
    std::function<void()> onEscape;
    // Sets the text without the (asynchronous) change message; the host applies it itself.
    void setSearchText(const juce::String&);
    // The live binding that focuses the field, right-aligned in 10-px `disabled` while it is empty.
    void setShortcutHint(const juce::String&);
    void resized() override;
    void paintOverChildren(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    juce::MouseCursor getMouseCursor() override;
    juce::Rectangle<int> clearArea() const;
private:
    void textEditorTextChanged(juce::TextEditor&) override;
    void sync();
    bool overClear = false;
    juce::String shortcutHint;
};
// D101: the matched part of a name under a search: an `accent` wash behind the characters
// [start, start + length) of `text` drawn with `font` and `justification` in `area`.
void paintMatchHighlight(juce::Graphics&, const juce::Font&, const juce::String& text, int start, int length,
                         juce::Rectangle<float> area, juce::Justification);
// D144: a track name in the room it has. A name that fits is unchanged; otherwise its words are abbreviated, never its
// numbers and Roman numerals, so names that differ at the end stay different ("Vln. I Leg.", "Vln. II Leg.").
// The result depends on the name, the font and the width only. Message thread.
juce::String shortenName(const juce::Font&, const juce::String& name, float width);
// The same over up to `maximumLines` (1 or 2) lines, broken at a space where the fewest letters are lost.
juce::StringArray shortenNameLines(const juce::Font&, const juce::String& name, float width, int maximumLines);

// The host's command registry owns state and invocation; no new action registry.
// Keep related controls together when the editor loses width to a drawer.
class ToolRow
{
public:
    ToolRow(int left, int top, int right, juce::Button& fitWidth, juce::Button& fitHeight);
    struct Item { juce::Component& control; int width = metrics::toolTarget; };
    void group(std::initializer_list<Item> items, int gap = 6);
    int height() const { return y - top + metrics::toolTarget + 8; }
    int spaceBeforeFits() const { return y == top ? end - x : 0; }
private:
    int left, top, right, x, y, end;
};

class ToolButton final : public juce::Button
{
public:
    ToolButton(Icon, const juce::String& accessibleName);
    // The active (toggled) glyph is the accent unless a lamp colour is supplied, so a transport
    // lamp (play green, record red) keeps its meaning without a second button class. A lit lamp
    // stays lit while its control is disabled, because the state, not the affordance, is the message.
    void setActiveColour(const juce::Colour&);
    juce::Colour getActiveColour() const { return activeColour.resolve(); }
    // The glyph at rest (default `text`), for a glyph whose colour carries meaning (D101 create "+").
    void setRestColour(const juce::Colour&);
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    Icon icon;
    DynamicColour activeColour { colours::accent };
    DynamicColour restColour { colours::text };
};

// Startup surfaces (D97 loading, D98 chooser; UI10 startup revision, 2026-11-11): the canvas carries a
// barely visible damask (one symmetric line ornament in a half-drop repeat, 60 x 79, `text` at 2 %), and
// the content sits in the one bounded panel of the app (`panel`, 1 px `divider` edge, 4 px corners, no
// shadow). Never used on the workspace.
inline constexpr float startupDamaskAlpha = 0.02f;
inline constexpr int startupDamaskWidth = 60, startupDamaskHeight = 79, startupPanelPadX = 22, startupPanelPadY = 20;
void paintStartupBackdrop(juce::Graphics&, juce::Rectangle<int>);
void paintStartupPanel(juce::Graphics&, juce::Rectangle<int>);

// UI10: a section heading inside a panel (channel strip, settings, browser groups): small uppercase
// secondary text with spacing above it, never a rule.
void paintSectionHeading(juce::Graphics&, juce::Rectangle<int> area, const juce::String& title);

// UI10: channel and status controls shared by several surfaces. They paint themselves; the host's
// command registry or session owns their state, actions, shortcuts and undo.

// The power (bypass) glyph: accent while on, secondary while bypassed, disabled while unavailable.
class PowerButton : public juce::Button
{
public:
    explicit PowerButton(const juce::String& accessibleName);
    void paintButton(juce::Graphics&, bool over, bool down) override;
    // Set when the glyph sits inside a control that fills with accent while on (D60 MONITOR).
    bool onAccentFill = false;
    // The glyph alone, for surfaces that paint their rows instead of hosting buttons (D60).
    static void paintGlyph(juce::Graphics&, juce::Rectangle<float> area, bool on, bool available, bool over, bool onAccent = false);
};

// UI10: the − / + of a stepped value field (JUCE IncDecButtons): a bare glyph like the power button,
// `secondary` at rest, `text` under the pointer, with the shared glyph hover. The LookAndFeel creates it.
class StepButton : public juce::Button
{
public:
    explicit StepButton(bool increment);
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    bool increment;
};

// A send's pre/post-fader switch as the sendPre / sendPost glyph (toggle on = pre-fader, lit accent).
class TapButton : public juce::Button
{
public:
    explicit TapButton(const juce::String& accessibleName);
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void setPreFader(bool pre);
};

// An instrument, insert or send slot: a left click runs the button's action (open the editor or the
// picker); the slot's own menu lives on the right button only.
class SlotButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    std::function<void()> onMenu;
    // Called once when a left-button drag leaves the slot's click slop (5 px); the host starts a
    // drag-and-drop there. The press then never clicks.
    std::function<void()> onDragOut;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    bool draggedOut = false;
};

// Record arm, MIDI monitor and (D49) inline notes. UI10: the glyph is the lamp, as in the transport:
// armed turns the target danger with a filled centre, a recording take squares it, monitor and notes
// turn accent. No filled tile, so mute and solo stay the only filled lamps of a header or strip.
class TrackStateButton : public juce::TextButton
{
public:
    enum class Kind { record, monitor, notes };
    explicit TrackStateButton(Kind);
    Kind kind() const { return iconKind; }
    // A recording take squares the armed target.
    void setCapturing(bool);
    bool isCapturing() const { return capturing; }
    // A second state on the same glyph, as a small bold corner mark (the monitor's "A" for audio
    // input monitoring, danger "A!" when that input is missing). An empty text hides it.
    void setBadge(const juce::String& text, const juce::Colour& colour);
    const juce::String& badgeText() const { return badge; }
    // D67: the monitor's mark after the speaker. On (toggle on) draws the wave, Off an X, Auto a bold A:
    // accent while it monitors (toggle on), secondary while it waits. Disabled draws the wave when on, else the X.
    enum class MonitorMark { manual, automatic };
    void setMonitorMark(MonitorMark);
    MonitorMark monitorMark() const { return mark; }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    // The glyph's colour for a state, so hosts and tests read the same lamp.
    static juce::Colour glyphColour(Kind, bool on, bool enabled);
private:
    Kind iconKind;
    bool capturing = false;
    MonitorMark mark = MonitorMark::manual;
    juce::String badge;
    DynamicColour badgeColour { colours::accent };
};

// Mute and solo, the only filled lamps everywhere: mute oxblood, solo yellow with a dark label.
class MuteSoloButton : public juce::TextButton
{
public:
    explicit MuteSoloButton(bool isSolo);
    static juce::Colour onColour(bool forSolo) { return forSolo ? colours::solo : colours::oxblood; }
    bool isSolo() const { return solo; }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void lookAndFeelChanged() override;
private:
    bool solo;
};

// D81: the freeze button of headers and strips, a flat button like mute and solo holding the snowflake. Frozen
// fills it `accent` with a dark glyph; a freeze that is out of date adds a `danger` "!" in its lower right corner.
class FreezeButton : public juce::Button
{
public:
    FreezeButton();
    void setStale(bool);
    bool isStale() const { return stale; }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void lookAndFeelChanged() override;
private:
    bool stale = false;
};

// D83: the disable button of headers and strips, a flat button like mute and solo holding the power glyph.
// Enabled is quiet (`text` glyph); disabled (toggled on) fills it `secondary` with a dark glyph, the fourth lamp.
// Disabled by a folder: unavailable (flat), `secondary` glyph and a folder mark in the lower right corner.
class DisableButton : public juce::Button
{
public:
    DisableButton();
    void setByFolder(bool);
    bool isByFolder() const { return byFolder; }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void lookAndFeelChanged() override;
private:
    bool byFolder = false;
};

// Board 9: the "~" chip on a modulated control: solid accent with a dark glyph, so it reads as a button.
class ModChip : public juce::Button
{
public:
    ModChip() : juce::Button("~") {}
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

// Opens a panel in its own window: a frame with an arrow leaving its top right corner.
class DetachButton : public juce::Button
{
public:
    explicit DetachButton(const juce::String& accessibleName);
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

// Navigation toggles show their glyph when the host gives them a compact target.
class TextToggle : public juce::Button
{
public:
    TextToggle(const juce::String& text, const juce::Colour& rest, float fontHeight, std::optional<Icon> navigation = {});
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    DynamicColour restColour;
    float height;
    std::optional<Icon> navigation;
};

// D102 (composer, mockup review 2026-11-13): a compact value slider for parameter rows — the flat
// field groove, a peacock fill from the minimum (or from zero when bipolar), a 12-pixel flat cap and the
// value with its unit as plain text to the right. Drag sets it, ⇧-drag moves it finely, a double-click on the
// travel returns to `defaultValue`, a double-click on the value types it (composer, 2026-11-13), the wheel
// steps. The host sets the range and the value text.
void makeValueSlider(juce::Slider&, double defaultValue, bool bipolar = false);
inline constexpr int valueSliderTextWidth = 60;

// D154: a value set by dragging along a bar as wide as its panel: the name at the left and the value at the right, both
// inside, over a peacock fill from the minimum. A click sets the value there, ⇧-drag moves it finely, a double-click
// on the value types it and elsewhere returns to the default, the arrow keys step. The host sets the range and textFromValueFunction; `instead` replaces the
// value's text ("Custom").
class ValueBar : public juce::Slider
{
public:
    explicit ValueBar(const juce::String& name);
    void setInstead(const juce::String& text) { if (std::exchange(instead, text) != text) repaint(); }
    juce::String valueText() { return instead.isNotEmpty() ? instead : getTextFromValue(getValue()); }
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void typeValue(); // Return or a click elsewhere keeps what was typed, Escape does not
    juce::TextEditor* editor() const { return typing.get(); }
    static constexpr int preferredHeight = 26;
private:
    juce::Rectangle<int> valueBounds();
    void endTyping(bool keep);
    juce::String instead;
    std::unique_ptr<juce::TextEditor> typing;
};

// D102: a glyph-only toggle on a flat field body (the triplet and dotted feels): lit is a peacock
// body with a `text` glyph, at rest a `secondary` glyph. The host owns the state and any exclusivity.
class GlyphToggle : public juce::Button
{
public:
    GlyphToggle(Icon, const juce::String& accessibleName);
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    Icon icon;
};

// UI12: two to four exclusive choices as flat text buttons side by side (`segmentGap` apart, equal
// widths), the chosen one peacock. No recessed well. The host maps a click (onSelect) to its command or session edit and reports the
// value back with setSelected; segments stay real TextButtons for titles, tooltips and focus.
class SegmentedControl : public juce::Component
{
public:
    explicit SegmentedControl(const juce::StringArray& labels);
    std::function<void(int)> onSelect;
    void setSelected(int index);
    int getSelected() const { return selected; }
    int size() const { return static_cast<int>(segments.size()); }
    juce::TextButton& segment(int index) { return *segments[static_cast<size_t>(index)]; }
    void resized() override;
    void lookAndFeelChanged() override;
    static constexpr int segmentGap = 4;
private:
    std::vector<std::unique_ptr<juce::TextButton>> segments;
    int selected = -1;
};

// D88/D05: the notice shown once over the workspace when a project opens with something the composer must
// know about (quarantined plugins, missing audio). A solid panel box, 560 wide and centred, with a divider
// edge and no shadow: the warning glyph and heading, two lines of secondary text, three captioned columns
// (the first in danger, the second in text, the third in secondary), at most twelve rows then "… and N
// more", and a secondary and a primary button bottom right. Return runs the primary button; Escape, a click
// outside the box or the secondary button closes it. While it shows it takes the keyboard.
struct NoticeContent
{
    juce::String title, heading, body, secondary, primary;
    // D80: a three-way question (Replace all / Keep both / Cancel) adds a button left of the secondary one that only
    // dismisses, as Escape does.
    juce::String cancel;
    // D87: a question (Render ARA edits first?) has no warning glyph, no columns and no rows.
    bool question = false;
    std::array<juce::String, 3> captions;
    std::vector<std::array<juce::String, 3>> rows;
};
class NoticeBox final : public juce::Component
{
public:
    NoticeBox(NoticeContent, std::function<void()> onSecondary, std::function<void()> onPrimary, std::function<void()> onDismiss);
    static constexpr int shownRows = 12, width = 560;
    juce::Rectangle<int> box() const;
    juce::TextButton& secondaryButton() { return secondary; }
    juce::TextButton& primaryButton() { return primary; }
    juce::TextButton& cancelButton() { return cancelling; }
    const NoticeContent& content() const { return notice; }
    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    NoticeContent notice;
    juce::TextButton secondary, primary, cancelling;
    std::function<void()> runPrimary, dismiss;
};

// UI10.6: a menu row that toggles without closing its menu, so several toggles take one visit.
// Click, Return or Space calls onToggle; the tick reads isTicked on every paint. Escape, a click
// outside or the menu's own button close the menu as usual. It is painted as every kit menu row.
class ToggleMenuItem : public juce::PopupMenu::CustomComponent
{
public:
    ToggleMenuItem(const juce::String& text, const juce::String& shortcut, std::function<bool()> isTicked,
                   std::function<void()> onToggle, bool enabled = true);
    void getIdealSize(int& idealWidth, int& idealHeight) override;
    void paint(juce::Graphics&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    void toggle();
    juce::String text, shortcut;
    std::function<bool()> ticked;
    std::function<void()> action;
    bool active;
};

// The stereo width knob: paintWidthKnob's fan, gliding to a new value instead of jumping. The host
// sets the range, default and accessible text.
class WidthKnob : public juce::Slider
{
public:
    WidthKnob();
    void paint(juce::Graphics&) override;
private:
    motion::Tween shown { *this, [this] { repaint(); }, 0.5f };
};

// UI10: the focus ring is for keyboard navigation only. True when `c` (or, with `orChild`, one of
// its children) has keyboard focus that did not come from a click on it; a click changes the
// control's own state and colour, so it needs no ring. Tab, arrows and shortcuts still show it.
bool showsFocusRing(const juce::Component& c, bool orChild = false);

// A button or label without a tooltip of its own shows its whole text when it had to be cut.
class TooltipWindow final : public juce::TooltipWindow
{
public:
    using juce::TooltipWindow::TooltipWindow;
    juce::String getTipFor(juce::Component&) override;
};
class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    ~LookAndFeel() override;
    void refreshColours();
    // The system UI typeface (SF Pro on macOS) for every default sans font, regular and bold, as UI/Library/foundations.md's system
    // sans asks; JUCE's own default would be Lucida Grande.
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    int getSliderThumbRadius(juce::Slider& s) override { return s.getSliderStyle() == juce::Slider::LinearVertical ? 21 : 14; }
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawLabel(juce::Graphics&, juce::Label&) override;
    void fillTextEditorBackground(juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int, int, juce::TextEditor&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    // D102 value sliders: their value box opens its editor on a double-click.
    juce::Label* createSliderTextBox(juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float,
                          juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    // IncDecButtons sliders step with glyph StepButtons, never two joined text buttons.
    juce::Button* createSliderButton(juce::Slider&, bool isIncrement) override;
    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
    void drawTabButton(juce::TabBarButton&, juce::Graphics&, bool, bool) override;
    // Flat in-window menu bar; the window chrome stays native, the menu surface does not.
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;
    void drawMenuBarBackground(juce::Graphics&, int width, int height, bool isMouseOverBar,
                               juce::MenuBarComponent&) override;
    void drawMenuBarItem(juce::Graphics&, int width, int height, int itemIndex, const juce::String& itemText,
                         bool isMouseOverItem, bool isMenuOpen, bool isMouseOverBar,
                         juce::MenuBarComponent&) override;
    // Context and pop-up menus: a field surface with a divider edge, 22-pixel rows, a tick column, 1-pixel
    // divider separators, a small ▸ for submenus and destructive entries in danger.
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    void preparePopupMenuWindow(juce::Component&) override; // UI13: menus fade in
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                           bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                           const juce::String& shortcutKeyText, const juce::Drawable* icon,
                           const juce::Colour* textColour) override;
    void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& name) override;
    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                   int& idealWidth, int& idealHeight) override;
    // A section header is a 22-pixel caption row, not JUCE's 1.5 × item height and 1.25 × width.
    void getIdealPopupMenuSectionHeaderSizeWithOptions(const juce::String& text, int standardMenuItemHeight,
                                                       int& idealWidth, int& idealHeight,
                                                       const juce::PopupMenu::Options&) override;
    juce::Font getPopupMenuFont() override;
    // UI10.7: a call-out (the plugin picker, mapping editors) is a solid panel with the divider edge:
    // no translucency and no shadow, like every kit surface.
    void drawCallOutBoxBackground(juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    int getPopupMenuBorderSize() override;
    // Restyle JUCE's own AlertWindow and ProgressBar (e.g. plugin scanner) to match Clef's Modern Studio surfaces.
    void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;
    int getAlertWindowButtonHeight() override;
    juce::Array<int> getWidthsForTextButtons(juce::AlertWindow&, const juce::Array<juce::TextButton*>&) override;
    void drawProgressBar(juce::Graphics&, juce::ProgressBar&, int width, int height, double progress, const juce::String& textToShow) override;
};
// A menu entry that deletes, removes or clears something (its label starts with Delete, Remove or Clear):
// the menu paints it in `danger` unless the entry sets a colour of its own.
bool isDestructiveMenuLabel(const juce::String& text);

enum class HeaderDensity { full, compact };
struct TrackHeaderRects
{
    juce::Rectangle<int> stripe, mute, solo, record, name, overflow;
    bool compact = false;
    HeaderDensity density = HeaderDensity::full;
};
TrackHeaderRects layoutTrackHeader(juce::Rectangle<int>, int folderDepth);

// UI10.5: the arrangement header's controls on the name line, in fixed right-aligned columns shared
// by the whole track list, so M, S, arm and the chips line up from the first track to the master.
// Right to left: solo, mute, freeze (D81), disable (D83), monitor, arm, automation mode, A n, T n, macros, inline notes. There is no
// overflow button: the row's context menu holds every track action (UI10 Fix 6).
enum class HeaderSlot { solo, mute, freeze, power, monitor, arm, mode, automation, takes, macros, notes, count };
enum class HeaderRowKind { track, routing, folder, master };
// Which optional columns any visible row of the list uses; a column exists for every row once one
// row needs it, so a row without that control keeps the column empty instead of shifting the rest.
struct HeaderColumns { bool arm = false, mode = true, automation = true, takes = false, macros = false, notes = false; };
struct HeaderControls
{
    std::array<juce::Rectangle<int>, static_cast<size_t>(HeaderSlot::count)> slots {}; // empty: not shown
    juce::Rectangle<int> mono;   // the master's MONO, spanning the arm and monitor columns
    juce::Rectangle<int> line;   // the name line the controls sit on
    juce::Rectangle<int> routes; // large rows: the second line for the route slots, else empty
    int nameRight = 0;           // the name ends here
    HeaderDensity density = HeaderDensity::full;
    juce::Rectangle<int> slot(HeaderSlot s) const { return slots[static_cast<size_t>(s)]; }
};
// `row` is the header area left of the meter, in the header's coordinates; `nameLeft` where the name
// starts. Targets are 20 pixels on every D18 height. Columns leave whole, from the end of the order above, as the header narrows: the mode and
// A n need 300 pixels, T n 360, macros 400, notes 440, and the name keeps at least 72.
// `listWidth` is the list's full header width (a nested row is narrower by its indent): the columns
// a list keeps are decided once, for every row; -1 uses the row's own width.
HeaderControls layoutHeaderControls(juce::Rectangle<int> row, int nameLeft, HeaderRowKind, const HeaderColumns&, int listWidth = -1);
// Real JUCE buttons are placed using the returned rectangles; painting creates no hit targets.
void paintTrackHeader(juce::Graphics&, juce::Rectangle<int>, const juce::String& name,
                      juce::Colour trackColour, int depth, bool selected);
void paintFolderHeader(juce::Graphics&, juce::Rectangle<int>, const juce::String&, bool collapsed);

struct FolderPart
{
    double startBeat = 0, lengthBeats = 0;
    int childRow = 0;
    juce::Colour colour = colours::peacock;
};
std::optional<juce::Rectangle<float>> folderPartBounds(juce::Rectangle<float>, const FolderPart&,
    double viewStartBeat, double viewLengthBeats, int childCount);
void paintFolderPreview(juce::Graphics&, juce::Rectangle<float>, std::span<const FolderPart>,
    double viewStartBeat, double viewLengthBeats, int childCount);
// Above maxRows, child rows merge into bands so a tall folder still fits its stripe.
void paintFolderPreview(juce::Graphics&, juce::Rectangle<float>, std::span<const FolderPart>,
    double viewStartBeat, double viewLengthBeats, int childCount, int maxRows);

// Workspace ------------------------------------------------------------------
struct WorkspaceRects
{
    juce::Rectangle<int> transport, toolbar, inspector, arrangement, divider, editor, status;
    bool editorOpen = false, inspectorVisible = false;
};
// Grid for the whole window; every rectangle stays inside the supplied bounds.
WorkspaceRects layoutWorkspace(juce::Rectangle<int> bounds, bool editorOpen);

void paintGroupRail(juce::Graphics&, juce::Rectangle<int>, juce::Colour);
// D154: the number of a voice, bold and dark on the voice's colour. `outlined` (a note it plays is out of the
// instrument's range) draws it hollow; `picked` adds a light edge.
inline constexpr int voiceNumberSize = 16;
void paintVoiceNumber(juce::Graphics&, juce::Rectangle<float>, int number, juce::Colour voice, bool outlined = false, bool picked = false);
// D154: the range of an instrument on a keyboard that runs from left to right. A player without a voice is faint and
// says so in `label`; `target` marks where a dragged voice would land.
void paintRangeBar(juce::Graphics&, juce::Rectangle<float>, bool plays, bool over, bool target, const juce::String& label = {});
void paintRangeOverlay(juce::Graphics&, juce::Rectangle<float>, bool focused);
// UI09: the shadow under notes or parts the composer is dragging; paint it, then the lifted shapes.
void paintLiftShadow(juce::Graphics&, const juce::Path& lifted);
// D152: soft directional shadow cast by an overlapping upper part's cut edge onto the exposed lower part.
void paintOverlapEdgeShadow(juce::Graphics&, juce::Rectangle<float> lowerPartBounds, float edgeX, bool castLeft);
// D62 automation mode chip: field fill, the mode's word and ▾ (Read secondary, Touch and Latch accent,
// Write danger), a 6 px danger dot first while the channel writes; dimmed to disabled when global read
// is off. Text colour only: mute and solo stay the only lamps.
enum class AutomationModeLook { read, touch, latch, write };
void paintAutomationModeChip(juce::Graphics&, juce::Rectangle<int>, AutomationModeLook, bool writing, bool enabled, bool over, bool focused);
// Stereo width knob: a fan from the centre, one upright ray at 0 (mono) and fully open at 1.
void paintWidthKnob(juce::Graphics&, juce::Rectangle<float> area, float width, bool enabled, bool hot, bool focused);

// Piano roll -----------------------------------------------------------------
enum class NoteState { normal, hovered, selected, primary, recordingPreview, muted, ghost };
void paintNote(juce::Graphics&, juce::Rectangle<float>, juce::Colour, NoteState,
               const juce::String& label = {});
void paintNote(juce::Graphics&, juce::Rectangle<float>, juce::Colour, bool selected,
               const juce::String& label = {});

bool isBlackKey(int pitch);
juce::String pitchName(int pitch);
std::optional<juce::Rectangle<int>> pitchRowBounds(juce::Rectangle<int> area, int pitch,
    int lowestPitch, int highestPitch, int rowHeight);
// Piano-key geometry over those rows: seven equal white keys per octave (each 12/7 rows tall, the
// deck anchored on the C row), and black keys 1.25 rows tall and 57% of the column wide, sitting on
// their own semitone row. The keys are a real keyboard and do not follow the rows one by one: the
// editor grid paints the pitch class on the rows instead.
std::optional<juce::Rectangle<float>> keybedKeyBounds(juce::Rectangle<int> area, int pitch,
    int lowestPitch, int highestPitch, int rowHeight);
// Piano-key keybed: white keys form the light deck, black keys are recessed over it, and only C rows
// carry a note name. `sounding` marks the pitches that currently sound (live input, playback or a
// pressed key): those keys keep their key geometry and take `soundingColour`. `hoverPitch` is the
// pitch under the pointer, shown as a lighter accent cue on top of the key so a pointer read never
// looks like a sounding key.
void paintKeybed(juce::Graphics&, juce::Rectangle<int> area, int lowestPitch, int highestPitch,
                 int rowHeight);
void paintKeybed(juce::Graphics&, juce::Rectangle<int> area, int lowestPitch, int highestPitch,
                 int rowHeight, const std::array<bool, 128>& sounding, juce::Colour soundingColour,
                 int hoverPitch = -1, bool compactLabels = false);
// compactLabels: a narrow keybed (the arrangement's inline header keybed) sets the C name at the
// bottom of the key across its full width, below the black key that would cover a centred name.
void paintPitchRows(juce::Graphics&, juce::Rectangle<int> area, int lowestPitch, int highestPitch,
                    int rowHeight);
// D06.3 Fold: any rows, top to bottom (`pitches`), one row each. A row keeps its pitch-class tint;
// where the fold closes a gap between two rows a darker seal marks it.
void paintPitchRows(juce::Graphics&, juce::Rectangle<int> area, const std::vector<int>& pitches, int rowHeight);
// D06.3 Fold: the keybed of folded rows is one key per row (a piano cannot fold): a white-key row is a
// light key, a black-key row a dark key 57 % wide over it; names on every C and on any key after a gap.
void paintKeyRows(juce::Graphics&, juce::Rectangle<int> area, const std::vector<int>& pitches, int rowHeight,
                  const std::array<bool, 128>& sounding, juce::Colour soundingColour, int hoverPitch = -1);
// D06.3: an in-scale key's mark, a 3-pixel accent strip at the right edge of its row on the keybed.
void paintScaleMark(juce::Graphics&, juce::Rectangle<int> keybedRow);

struct GridLevels
{
    bool bars = true, beats = false, subdivision = false;
    double subdivisionBeats = 0;
};
// The host passes its quantization; levels that would alias below minimumGridPixels are dropped.
GridLevels rollGridLevels(double pixelsPerBeat, double beatsPerBar, double requestedSubdivisionBeats);
void paintRollGrid(juce::Graphics&, juce::Rectangle<int> area, double viewStartBeat,
                   double viewLengthBeats, double beatsPerBar, double requestedSubdivisionBeats);
void paintRollRuler(juce::Graphics&, juce::Rectangle<int> area, double viewStartBeat,
                    double viewLengthBeats, double beatsPerBar);
void paintPlayhead(juce::Graphics&, juce::Rectangle<int> area, double beat, double viewStartBeat,
                   double viewLengthBeats);

struct VelocityBar
{
    double beat = 0;
    float velocity = 0; // normalised 0-1; the host converts MIDI 0-127.
    bool selected = false;
};
void paintVelocityLane(juce::Graphics&, juce::Rectangle<int> area, std::span<const VelocityBar>,
                       juce::Colour trackColour, double viewStartBeat, double viewLengthBeats);

enum class ControllerShape { continuous, steps };
struct ControllerPoint
{
    double beat = 0;
    float value = 0; // normalised 0-1; the host converts the controller range.
    bool selected = false;
    // A bent segment to the next point: its quadratic control point in (beat, normalised value),
    // computed by the host from the same curve it plays. NaN keeps the segment straight.
    double controlBeat = std::numeric_limits<double>::quiet_NaN();
    float controlValue = std::numeric_limits<float>::quiet_NaN();
};
// The hollow bend handle at a bendable segment's middle, as automation lanes draw it.
struct ControllerBendHandle
{
    double beat = 0;
    float value = 0;
    bool selected = false;
};
struct ControllerLaneStyle
{
    juce::String name;
    juce::Colour colour = colours::accent;
    int ccNumber = 1;
    ControllerShape shape = ControllerShape::continuous;
};
// Catalogue for lane naming; unknown numbers render as "CC n".
juce::String controllerName(int ccNumber);
bool isSwitchController(int ccNumber);
void paintControllerLane(juce::Graphics&, juce::Rectangle<int> area, std::span<const ControllerPoint>,
                         const ControllerLaneStyle&, double viewStartBeat, double viewLengthBeats,
                         std::span<const ControllerBendHandle> handles = {});
// Where the lane paints a (beat, normalised value): hosts hit-test bend handles with it.
juce::Point<float> controllerLanePosition(juce::Rectangle<int> area, double beat, float value,
                                          double viewStartBeat, double viewLengthBeats);

struct LaneHeaderRects
{
    juce::Rectangle<int> collapse, name, remove;
    bool compact = false;
};
LaneHeaderRects layoutLaneHeader(juce::Rectangle<int> area, bool removable);
// A removable lane paints its own close target on the `remove` rect, so the affordance the host
// hit-tests is always the affordance the composer sees; without it the lane is view-only.
void paintLaneHeader(juce::Graphics&, juce::Rectangle<int> area, const juce::String& name,
                     const juce::String& topValue, const juce::String& bottomValue,
                     bool collapsed, bool focused, bool removable, juce::Colour laneColour);

struct LaneStackLayout
{
    std::vector<juce::Rectangle<int>> controllers, gutters;
    juce::Rectangle<int> velocity, velocityGutter;
    bool overflow = false;
};
// Velocity opens the stack and controller lanes follow it downwards with resizable gutters above
// each lane; index 0 is the lane nearest velocity and heights are clamped to the roll lane range.
LaneStackLayout layoutLaneStack(juce::Rectangle<int> area, std::span<const int> controllerHeights,
                                int velocityHeight);

enum class ChannelRole { track, fxReturn, bus, master };
// A track colour's wash over a header or strip: strong enough for controls to read on it. Role
// accents (FX, bus, master) stay at the quieter 10%.
inline constexpr float trackWashAlpha = 0.24f;
// The one selection cue for headers, strips and rows: 1.5 px accent at 80 % inside the bounds.
void paintSelectionEdge(juce::Graphics&, juce::Rectangle<int>);
// The field control's own 1 px edge (controlEdge; divider while disabled). UI10 Fix 7: shown on
// hover and on checkboxes; at rest a control reads by its fill instead.
void paintControlEdge(juce::Graphics&, juce::Rectangle<int>, bool enabled = true);
// Button and field roles share flat geometry and leave 2 px clear below the body.
juce::Rectangle<int> controlBody(juce::Rectangle<int> bounds);
// Where a button's words are centred: the visible body, 1 px up because the system font's
// capitals sit below the middle of their line.
juce::Rectangle<int> captionBody(juce::Rectangle<int> bounds);
void paintControlBody(juce::Graphics&, juce::Rectangle<int> bounds, juce::Colour fill,
                      bool enabled = true, bool over = false, bool lit = false);
void paintChannelBackground(juce::Graphics&, juce::Rectangle<int>, ChannelRole,
                            juce::Colour trackColour, bool selected);
struct LevelMeterState
{
    float peak = 0, hold = 0;
    bool clipped = false;
};
void paintLevelMeter(juce::Graphics&, juce::Rectangle<float>, float normalisedPeak);
// Host keeps the ballistics; the kit paints peak, hold tick and a clipped flag.
void paintLevelMeter(juce::Graphics&, juce::Rectangle<float>, LevelMeterState);
// Fractions are supplied by the host on the message thread; missing data renders as a dash.
// D135: a positive `problems` (dropouts and overruns since the reset) follows the bars as a warning glyph and
// count in `danger`, in the last `problemsWidth` pixels.
void paintPerformance(juce::Graphics&, juce::Rectangle<int>, std::optional<float> cpu,
                      std::optional<float> disk, int problems = 0);
// D135: the transport bar's readout as a button (it opens the audio diagnostics). Width for the bars, and with a count.
class PerformanceReadout final : public juce::Button
{
public:
    static constexpr int barsWidth = 130, problemsWidth = 40;
    PerformanceReadout();
    void setValues(std::optional<float> cpu, std::optional<float> disk, int problems);
    int problems() const { return count; }
    int preferredWidth() const { return barsWidth + (count > 0 ? problemsWidth : 0); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
private:
    std::optional<float> load, disk;
    int count = 0;
};
}

#include "ComposerStyleDialog.h"

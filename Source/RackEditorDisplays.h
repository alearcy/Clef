#pragma once
// Private to the rack editor files: layout constants, drawing helpers and the displays inside nodes.
#include "RackEditor.h"
#include "ChannelStrip.h"
#include "Commands.h"
#include "PluginWindow.h"
#include "RackModulatorNodes.h"
#include "PresetLibrary.h"
#include "PluginList.h"
#include "PluginPicker.h"

namespace composer
{
namespace rackViews
{
constexpr int minimumBoxWidth = 520, spineWidth = 32, newRackWidth = 120, gap = 8, headerHeight = 32, pinTop = 32, pinStep = 18;
constexpr int captionRow = 18; // an Articulation Split's column captions push its rows and pins down, with air under them
// Each graph is a fixed canvas larger than any box; the box scrolls over it in both directions.
constexpr int canvasWidth = 1800, canvasHeight = 1000, canvasMargin = 40;
constexpr float pinRadius = 4.0f, flowSpacing = 22.0f;
// D59.2: plugin nodes show their exposed parameters as rows of small knobs under the badge.
constexpr int exposedPerRow = 4, exposedRow = 64, pluginBody = 84, nodeKnob = 34;
using Cable = ProjectSession::RackCable;
using Node = ProjectSession::RackNode;

class ArticulationColourButton final : public juce::TextButton
{
public:
    std::function<void()> onPopup;
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu()) { if (isEnabled() && onPopup) onPopup(); }
        else juce::TextButton::mouseDown(event);
    }
    void mouseUp(const juce::MouseEvent& event) override
    { if (!event.mods.isPopupMenu()) juce::TextButton::mouseUp(event); }
};

inline juce::Colour pinColour(bool midi) { return midi ? style::colours::midi : palette::accent; }
inline bool isEnd(const Node& node) { return node.id == ProjectSession::rackInput || node.id == ProjectSession::rackOutput; }

inline int sendsWidth(const Node& node)
{
    float width = 58;
    const auto font = style::font(style::metrics::small);
    for (const auto& text : node.articulationSends) width = std::max(width, juce::TextLayout::getStringWidth(font, text) + 12.0f);
    return juce::roundToInt(std::ceil(width));
}

// A rail is as wide as its labels need: D150's output channels put their names on Rack Out.
inline int railWidth(const Node& node)
{
    float width = 52;
    const auto font = style::font(style::metrics::small);
    for (const auto* pins : { &node.inputs, &node.outputs })
        for (const auto& pin : *pins) width = std::max(width, juce::TextLayout::getStringWidth(font, pin.name) + 14.0f);
    if (node.caption.isNotEmpty()) width = std::max(width, juce::TextLayout::getStringWidth(font, node.caption) + 14.0f); // D151
    return juce::roundToInt(std::ceil(std::min(width, 120.0f)));
}

inline int nodeWidth(const Node& node)
{
    if (isEnd(node)) return railWidth(node);
    if (node.type == rackNode::gainType) return 210;
    if (node.type == rackNode::crossoverType) return 330;
    if (node.type == rackNode::mixType) return 168;
    if (node.type == rackNode::emptyType) return 200; // D59.5: room for "Drop a plugin" between the pin labels
    if (node.type == rackNode::msEncodeType || node.type == rackNode::msDecodeType) return 126;
    // D59.3a MIDI nodes, laid out as in the "MIDI FX nodes" mockup board.
    if (node.type == rackNode::keySplitType) return 360;
    if (node.type == rackNode::velocitySplitType) return 300;
    if (node.type == rackNode::velocityCurveType) return 300;
    if (node.type == rackNode::midiFilterType) return 270;
    if (node.type == rackNode::transposeType) return 240;
    if (node.type == rackNode::channelType) return 200;
    if (node.type == rackNode::midiMergeType) return 120;
    // D59.3b, as in the "Node catalog — MIDI FX" board.
    if (node.type == rackNode::articulationType) return 602 + sendsWidth(node) - 58;
    if (node.type == rackNode::rangeGuardType) return 340;
    if (node.type == rackNode::ccRemapType) return 250;
    if (node.type == rackNode::arpeggiatorType) return 460;
    // D59.4, as the "D59.4 · Modulators" board.
    if (node.type == rackNode::lfoType) return 400;
    if (node.type == rackNode::envelopeType) return 480;
    if (node.type == rackNode::pumpType) return 440;
    if (node.type == rackNode::linkType) return 230;
    return 184;
}

inline int nodeHeight(const Node& node)
{
    const int ccRows = node.listRows;
    const auto pins = static_cast<int>(std::max(node.inputs.size(), node.outputs.size()));
    int body = pinTop + std::max(1, pins) * pinStep + 4;
    if (node.type == rackNode::gainType) body = std::max(body, 128);
    if (node.type == rackNode::crossoverType) body = std::max(body, 150);
    if (node.type == rackNode::mixType) body = std::max(body, 96);
    if (node.type == rackNode::keySplitType) body = std::max(body, 192);
    if (node.type == rackNode::velocitySplitType) body = std::max(body, 128);
    if (node.type == rackNode::velocityCurveType) body = std::max(body, 112);
    if (node.type == rackNode::midiFilterType) body = std::max(body, 150);
    if (node.type == rackNode::transposeType) body = std::max(body, 112);
    if (node.type == rackNode::channelType) body = std::max(body, 84);
    // An articulation row sits beside its output pin; the row buttons and Active go under them.
    if (node.type == rackNode::articulationType) body = pinTop + captionRow + static_cast<int>(node.outputs.size()) * pinStep + 30;
    if (node.type == rackNode::rangeGuardType) body = std::max(body, 112);
    if (node.type == rackNode::ccRemapType) body = std::max(body, 30 + ccRows * 22 + 28);
    if (node.type == rackNode::arpeggiatorType) body = std::max(body, 268);
    // D59.4: rows of controls under the pins; an LFO also lists its targets.
    // Board 9: one control row, the display, one knob row (knob, caption, value), then the targets.
    if (node.type == rackNode::lfoType) body = std::max(body, 26 + 28 + 72 + 68 + node.modTargets.size() * 18 + 8);
    if (node.type == rackNode::envelopeType) body = std::max(body, 26 + 24 + 70 + 58 + 26 + node.modTargets.size() * 18 + 8);
    if (node.type == rackNode::pumpType) body = std::max(body, 26 + 28 + 72 + 68 + node.modTargets.size() * 18 + 8);
    if (node.plugin) body = std::max(body, pluginBody) + (node.exposed.size() + exposedPerRow - 1) / exposedPerRow * exposedRow;
    if (node.type == rackNode::linkType) body = std::max(body, 104);
    if (node.missing) body = std::max(body, 96); // D59.5: the caption and Replace… under the pins
    return body;
}

// D59.4 review 3: a folded node is one 22 px header line (power, name, "~" when modulated, ▸) with one
// unlabelled pin per port on its edges, 14 px apart; it grows only when a side has several pins.
constexpr int foldedPinStep = 14;
inline int foldedPins(const Node& node)
{
    return static_cast<int>(std::max(node.inputs.size(), node.outputs.size() + (node.modulator ? 1u : 0u)));
}
inline int foldedHeight(const Node& node) { return foldedPins(node) <= 1 ? 24 : 10 + foldedPinStep * foldedPins(node); }
inline int foldedNameWidth(const Node& node)
{
    return juce::GlyphArrangement::getStringWidthInt(style::font(12.0f).boldened(), node.name) + 2;
}
inline int foldedWidth(const Node& node)
{
    return juce::jlimit(110, nodeWidth(node), 24 + foldedNameWidth(node) + 8 + 22 + 20);
}

// D59.4 review 3 (board 9): a synced rate is one knob stepping through the note values with their
// triplet and dotted forms, slowest on the left. `length` gives a value's relative duration.
inline std::vector<std::pair<int, int>> feelSteps(int count, double (*length)(int))
{
    std::vector<std::pair<int, int>> steps;
    for (int r = 0; r < count; ++r) for (int f = 0; f < 3; ++f) steps.push_back({ r, f });
    const auto duration = [length](const std::pair<int, int>& s) { return length(s.first) * (s.second == 1 ? 2.0 / 3.0 : s.second == 2 ? 1.5 : 1.0); };
    std::stable_sort(steps.begin(), steps.end(), [&](const auto& a, const auto& b) { return duration(a) > duration(b); });
    return steps;
}
inline juce::StringArray feelLabels(const std::vector<std::pair<int, int>>& steps, const juce::StringArray& names)
{
    juce::StringArray labels;
    for (const auto& [r, f] : steps) labels.add(names[r] + (f == 1 ? " T" : f == 2 ? juce::String::fromUTF8(" ·") : juce::String()));
    return labels;
}

inline juce::String kindOf(const Node& node)
{
    if (isEnd(node)) return "rack";
    if (node.plugin) return node.quarantined ? "quarantined" : node.missing ? "missing" : "plugin";
    if (node.type == rackNode::emptyType) return node.caption.isNotEmpty() ? node.caption : juce::String("empty");
    if (node.type == rackNode::midiMergeType) return "routing";
    if (node.type == rackNode::linkType) return "Linked"; // D151
    if (rackNode::isMidiType(node.type)) return "MIDI FX";
    if (node.type == rackNode::pumpType) return "FX " + juce::String::fromUTF8("·") + " modulator";
    if (node.modulator) return "modulator";
    if (node.type == rackNode::crossoverType || node.type == rackNode::msEncodeType) return "splitter";
    if (node.type == rackNode::msDecodeType || node.type == rackNode::mixType) return "merge";
    return "utility";
}

inline juce::String formatBadge(const juce::String& format)
{
    if (format == "AudioUnit") return "AU";
    if (format.isNotEmpty()) return format.toUpperCase();
    return "PLUG";
}

inline juce::String hertzText(double hz)
{
    return hz >= 1000.0 ? juce::String(hz / 1000.0, hz >= 10000.0 ? 1 : 2) + " kHz" : juce::String(juce::roundToInt(hz)) + " Hz";
}

// "3.2k", "3200", "3.2 kHz" and "250 hz" all read as frequencies.
inline double parseHertz(juce::String text)
{
    text = text.trim().toLowerCase().removeCharacters(" ");
    const bool kilo = text.containsChar('k');
    const auto value = text.retainCharacters("0123456789.").getDoubleValue();
    return kilo ? value * 1000.0 : value;
}

// Cables read left to right: a horizontal tangent at each pin, like the mockups.
inline juce::Path cablePath(juce::Point<float> from, juce::Point<float> to)
{
    const auto pull = std::max(30.0f, std::abs(to.x - from.x) * 0.5f);
    juce::Path path;
    path.startNewSubPath(from);
    path.cubicTo(from.translated(pull, 0), to.translated(-pull, 0), to);
    return path;
}

inline float distanceToPath(const juce::Path& path, juce::Point<float> point)
{
    juce::Point<float> nearest;
    path.getNearestPoint(point, nearest);
    return nearest.getDistanceFrom(point);
}

// D59.4: a modulated knob's swing as a thin capDark arc and a dot at the live value, on the knob's
// own sweep (the same one the macro arcs use). The knob itself stays on its base.
constexpr float sweepStart = juce::MathConstants<float>::pi * 1.2f, sweepSpan = juce::MathConstants<float>::pi * 1.6f;
inline juce::Point<float> onSweep(juce::Rectangle<float> knob, float radius, double at)
{
    const auto angle = sweepStart + sweepSpan * static_cast<float>(juce::jlimit(0.0, 1.0, at));
    return knob.getCentre().getPointOnCircumference(radius, angle);
}
inline void paintModulationRing(juce::Graphics& g, juce::Rectangle<float> knob, const ProjectSession::ModulationView& view, float outset)
{
    const auto radius = std::min(knob.getWidth(), knob.getHeight()) * 0.5f + outset;
    juce::Path arc;
    arc.addCentredArc(knob.getCentreX(), knob.getCentreY(), radius, radius, 0.0f,
                      sweepStart + sweepSpan * static_cast<float>(view.low), sweepStart + sweepSpan * static_cast<float>(view.high), true);
    g.setColour(palette::modulation);
    g.strokePath(arc, juce::PathStrokeType(2.0f));
    g.setColour(palette::text);
    g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(onSweep(knob, radius, view.live)));
}
inline void paintDropEdge(juce::Graphics& g, juce::Rectangle<float> area)
{
    juce::Path edge, dashed;
    edge.addRoundedRectangle(area.expanded(2.0f), 3.0f);
    const float dashes[] { 3.0f, 2.0f };
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, dashes, 2);
    g.setColour(palette::modulation);
    g.fillPath(dashed);
}

}

//==============================================================================
// The Crossover's display: a live spectrum of its input, each band shaded and named, and the split
// lines, which a drag moves. Band frequencies are typed in the fields below it.
class CrossoverDisplay final : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    CrossoverDisplay(RackEditor& owner, ProjectSession& s, juce::String rackID, juce::String nodeID)
        : editor(owner), session(s), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("Crossover spectrum");
        setTooltip("Drag a split line to move it; the bands are shaded below the live spectrum");
        smoothed.fill(-100.0f);
        startTimerHz(20);
    }
    int bands() const { return juce::roundToInt(session.rackNodeValue(rack, node, "bands")); }
    double split(int k) const { return session.rackNodeValue(rack, node, "split" + juce::String(k + 1)); }
    float xFor(double hz) const
    {
        const auto t = std::log(juce::jlimit(20.0, 20000.0, hz) / 20.0) / std::log(1000.0);
        return static_cast<float>(t) * static_cast<float>(getWidth());
    }
    double hzFor(float x) const
    {
        return 20.0 * std::pow(1000.0, juce::jlimit(0.0f, 1.0f, x / static_cast<float>(std::max(1, getWidth()))));
    }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(area, 2.0f);
        const int count = bands();
        // Bands alternate two quiet tones and carry their names, so the split reads at a glance.
        float left = 0;
        for (int b = 0; b < count; ++b)
        {
            const float right = b < count - 1 ? xFor(split(b)) : area.getRight();
            g.setColour(b % 2 == 0 ? palette::canvas : palette::accent.withAlpha(0.07f));
            g.fillRect(juce::Rectangle<float>(left, 0, right - left, area.getHeight()));
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            g.drawText(rackNode::CrossoverNode::bandName(b, count), juce::Rectangle<float>(left + 3, 2, std::max(0.0f, right - left - 6), 11),
                       juce::Justification::centredLeft, true);
            left = right;
        }
        juce::Path curve;
        for (int x = 0; x < getWidth(); ++x)
        {
            const auto db = levelAt(static_cast<float>(x));
            const auto y = juce::jmap(juce::jlimit(-90.0f, 0.0f, db), -90.0f, 0.0f, area.getBottom() - 1, area.getY() + 12);
            if (x == 0) curve.startNewSubPath(0, y); else curve.lineTo(static_cast<float>(x), y);
        }
        auto fill = curve;
        fill.lineTo(area.getRight(), area.getBottom());
        fill.lineTo(0, area.getBottom());
        fill.closeSubPath();
        g.setColour(style::colours::capDark.withAlpha(0.22f));
        g.fillPath(fill);
        g.setColour(style::colours::capDark);
        g.strokePath(curve, juce::PathStrokeType(1.2f));
        for (int k = 0; k < count - 1; ++k)
        {
            g.setColour(k == dragging || k == hover ? palette::text : palette::accent);
            g.drawLine(xFor(split(k)), 0, xFor(split(k)), area.getBottom(), 1.5f);
        }
    }
    void mouseMove(const juce::MouseEvent& event) override
    {
        const auto near = nearestSplit(event.position.x);
        if (near != hover) { hover = near; repaint(); }
        setMouseCursor(near >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        dragging = nearestSplit(event.position.x);
        if (dragging >= 0) session.beginChannelGesture("Crossover split");
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (dragging < 0) return;
        const auto result = session.setRackNodeValue(rack, node, "split" + juce::String(dragging + 1), hzFor(event.position.x));
        if (result.failed() && editor.onResult) editor.onResult(result);
        repaint();
        if (onSplitMoved) onSplitMoved();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragging < 0) return;
        dragging = -1;
        session.endChannelGesture();
        if (onSplitMoved) onSplitMoved();
        repaint();
    }
    std::function<void()> onSplitMoved;

private:
    int nearestSplit(float x) const
    {
        for (int k = 0; k < bands() - 1; ++k)
            if (std::abs(xFor(split(k)) - x) <= 5.0f) return k;
        return -1;
    }
    float levelAt(float x) const
    {
        const auto hz = hzFor(x);
        const auto bin = juce::jlimit(1, size / 2 - 1, juce::roundToInt(hz / rate * size));
        return smoothed[(size_t) bin];
    }
    void timerCallback() override
    {
        if (!isShowing()) return;
        std::array<float, size * 2> data {};
        if (!session.rackSpectrumInput(rack, node, data.data(), size, rate)) return;
        window.multiplyWithWindowingTable(data.data(), size);
        fft.performFrequencyOnlyForwardTransform(data.data());
        for (int i = 1; i < size / 2; ++i)
        {
            // Ballistics: instant attack, a gentle fall, so the curve reads as a level and not as noise.
            const auto db = juce::Decibels::gainToDecibels(data[(size_t) i] * 4.0f / static_cast<float>(size), -100.0f);
            smoothed[(size_t) i] = db > smoothed[(size_t) i] ? db : smoothed[(size_t) i] - 1.5f;
        }
        repaint();
    }
    static constexpr int order = 11, size = 1 << order;
    RackEditor& editor;
    ProjectSession& session;
    juce::String rack, node;
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { static_cast<size_t>(size), juce::dsp::WindowingFunction<float>::hann };
    std::array<float, size / 2> smoothed {};
    double rate = 44100;
    int dragging = -1, hover = -1;
};

//==============================================================================
// D59.3a: the Key Split's keyboard (zones shaded and named, overlaps hatched, split lines dragged
// to a key) and the Velocity Split's 1-127 bar (the overlap band, its two edges dragged).
class MidiSplitDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MidiSplitDisplay(RackEditor& owner, ProjectSession& s, juce::String rackID, juce::String nodeID, bool keys)
        : editor(owner), session(s), rack(std::move(rackID)), node(std::move(nodeID)), keyboard(keys)
    {
        setTitle(keyboard ? "Key Split keyboard" : "Velocity Split range");
        setTooltip(keyboard ? "Drag a split line to another key; each zone feeds its own output pin"
                            : "Drag either edge of the overlap: below it Soft plays, above it Loud, inside it both");
    }
    std::function<void()> onMoved;
    double value(const juce::String& key) const { return session.rackNodeValue(rack, node, key); }
    // The edges a drag moves: the splits (keyboard) or the overlap's two ends (velocity).
    juce::StringArray handles() const
    {
        if (!keyboard) return { "low", "high" };
        juce::StringArray keys;
        for (int k = 1; k < juce::roundToInt(value("zones")); ++k) keys.add("split" + juce::String(k));
        return keys;
    }
    float xFor(double v) const
    {
        const auto span = keyboard ? 128.0 : 127.0, start = keyboard ? 0.0 : 1.0;
        return static_cast<float>((v - start) / span) * static_cast<float>(getWidth());
    }
    double valueAt(float x) const
    {
        const auto t = juce::jlimit(0.0f, 1.0f, x / static_cast<float>(std::max(1, getWidth())));
        return keyboard ? std::floor(t * 128.0 + 0.5) : std::round(1.0 + t * 126.0);
    }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(area, 2.0f);
        if (keyboard) paintKeys(g, area); else paintVelocity(g, area);
        for (const auto& key : handles())
        {
            const auto x = xFor(value(key));
            g.setColour(key == dragging || key == hover ? palette::text : style::colours::midi);
            g.drawLine(x, 0, x, area.getBottom(), 1.5f);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const auto near = nearest(e.position.x);
        if (near != hover) { hover = near; repaint(); }
        setMouseCursor(near.isNotEmpty() ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseExit(const juce::MouseEvent&) override { hover.clear(); repaint(); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        dragging = nearest(e.position.x);
        if (dragging.isNotEmpty()) session.beginChannelGesture(keyboard ? "Key split point" : "Velocity split overlap");
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragging.isEmpty()) return;
        const auto result = session.setRackNodeValue(rack, node, dragging, valueAt(e.position.x));
        if (result.failed() && editor.onResult) editor.onResult(result);
        repaint();
        if (onMoved) onMoved();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragging.isEmpty()) return;
        dragging.clear();
        session.endChannelGesture();
        if (onMoved) onMoved();
        repaint();
    }

private:
    juce::String nearest(float x) const
    {
        for (const auto& key : handles())
            if (std::abs(xFor(value(key)) - x) <= 5.0f) return key;
        return {};
    }
    void paintKeys(juce::Graphics& g, juce::Rectangle<float> area)
    {
        // Black keys as short bars over a white strip, so the octaves read at a glance.
        const auto keyWidth = area.getWidth() / 128.0f;
        for (int n = 0; n < 128; ++n)
            if (juce::MidiMessage::isMidiNoteBlack(n))
            {
                g.setColour(palette::divider);
                g.fillRect(juce::Rectangle<float>(n * keyWidth, area.getBottom() - 16.0f, keyWidth, 10.0f));
            }
        const int zones = juce::roundToInt(value("zones"));
        const auto overlap = value("overlap");
        float left = 0;
        for (int z = 0; z < zones; ++z)
        {
            const float right = z < zones - 1 ? xFor(value("split" + juce::String(z + 1))) : area.getRight();
            g.setColour(z % 2 == 0 ? palette::canvas.withAlpha(0.0f) : style::colours::midi.withAlpha(0.10f));
            g.fillRect(juce::Rectangle<float>(left, 0, std::max(0.0f, right - left), area.getHeight()));
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            const auto name = zones == 2 ? juce::String(z == 0 ? "Low" : "High") : "Zone " + juce::String(z + 1);
            g.drawText(name, juce::Rectangle<float>(left + 3, 2, std::max(0.0f, right - left - 6), 11), juce::Justification::centredLeft, true);
            left = right;
        }
        if (overlap > 0)
            for (int k = 1; k < zones; ++k)
            {
                const auto s = value("split" + juce::String(k));
                g.setColour(style::colours::midi.withAlpha(0.22f));
                g.fillRect(juce::Rectangle<float>(xFor(s - overlap * 0.5), 12, xFor(s + overlap * 0.5) - xFor(s - overlap * 0.5), area.getHeight() - 12));
            }
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        for (int octave = 0; octave <= 8; octave += 2)
        {
            const int n = 24 + octave * 12;
            g.drawText(rackNode::noteName(n), juce::Rectangle<float>(xFor(n) - 14, area.getBottom() - 6.0f - 10.0f - 9.0f, 28, 9), juce::Justification::centred, false);
        }
    }
    void paintVelocity(juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto low = std::min(value("low"), value("high")), high = std::max(value("low"), value("high"));
        g.setColour(style::colours::midi.withAlpha(0.22f));
        g.fillRect(juce::Rectangle<float>(xFor(low), 0, std::max(1.0f, xFor(high) - xFor(low)), area.getHeight()));
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText("Soft", area.withRight(xFor(low)).reduced(3, 0), juce::Justification::centredLeft, true);
        g.drawText("Loud", area.withLeft(xFor(high)).reduced(3, 0), juce::Justification::centredRight, true);
        g.drawText(juce::String(juce::roundToInt(low)) + juce::String::fromUTF8(" · ") + juce::String(juce::roundToInt(high)),
                   juce::Rectangle<float>(46.0f, area.getHeight()).withCentre({ (xFor(low) + xFor(high)) * 0.5f, area.getCentreY() }), juce::Justification::centred, false);
    }
    RackEditor& editor;
    ProjectSession& session;
    juce::String rack, node;
    bool keyboard;
    juce::String dragging, hover;
};

//==============================================================================
// D59.3b: a Range Guard's range on a keyboard strip (C0 to C8 labels, as the Key Split's).
class RangeDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    RangeDisplay(ProjectSession& s, juce::String rackID, juce::String nodeID) : session(s), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("Range Guard range");
        setTooltip("The instrument's range: notes outside it fold by octaves to the nearest one inside");
    }
    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(area, 2.0f);
        const auto keyWidth = area.getWidth() / 128.0f;
        const auto x = [&](double n) { return static_cast<float>(n) * keyWidth; };
        const auto low = std::min(session.rackNodeValue(rack, node, "low"), session.rackNodeValue(rack, node, "high"));
        const auto high = std::max(session.rackNodeValue(rack, node, "low"), session.rackNodeValue(rack, node, "high"));
        g.setColour(style::colours::midi.withAlpha(0.22f));
        g.fillRect(juce::Rectangle<float>(x(low), 0, x(high + 1) - x(low), area.getHeight()));
        for (int n = 0; n < 128; ++n)
            if (juce::MidiMessage::isMidiNoteBlack(n))
            {
                g.setColour(palette::divider);
                g.fillRect(juce::Rectangle<float>(x(n), area.getBottom() - 12.0f, keyWidth, 8.0f));
            }
        g.setColour(style::colours::midi);
        g.drawLine(x(low), 0, x(low), area.getBottom(), 1.5f);
        g.drawLine(x(high + 1), 0, x(high + 1), area.getBottom(), 1.5f);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        for (int octave = 0; octave <= 8; octave += 2)
        {
            const int n = 24 + octave * 12;
            g.drawText(rackNode::noteName(n), juce::Rectangle<float>(x(n) - 14, 1, 28, 9), juce::Justification::centred, false);
        }
    }

private:
    ProjectSession& session;
    juce::String rack, node;
};

// D59.3b: the Arpeggiator's steps. Each column: a velocity bar (drag it), then rest and tie cells.
class ArpStepGrid final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ArpStepGrid(RackEditor& owner, ProjectSession& s, juce::String rackID, juce::String nodeID)
        : editor(owner), session(s), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("Arpeggiator steps");
        setTooltip("Drag a bar for the step's velocity; r rests the step, t ties it to the one before");
    }
    std::function<void()> onChanged;
    static constexpr int cellHeight = 14;
    int count() const { return juce::roundToInt(session.rackNodeValue(rack, node, "steps")); }
    juce::Rectangle<float> column(int step) const
    {
        const auto width = static_cast<float>(getWidth()) / static_cast<float>(rackNode::ArpeggiatorNode::maximumSteps);
        return { width * static_cast<float>(step), 0.0f, width, static_cast<float>(getHeight()) };
    }
    juce::Rectangle<float> bar(int step) const { return column(step).withTrimmedBottom(2.0f * cellHeight + 4.0f).reduced(1.5f, 0.0f); }
    juce::Rectangle<float> cell(int step, bool tie) const
    {
        const auto c = column(step).reduced(1.5f, 0.0f);
        return c.withTop(c.getBottom() - (tie ? 1.0f : 2.0f) * cellHeight - (tie ? 0.0f : 2.0f)).withHeight(static_cast<float>(cellHeight));
    }
    void paint(juce::Graphics& g) override
    {
        const int steps = count();
        g.setFont(style::font(style::metrics::small));
        for (int i = 0; i < rackNode::ArpeggiatorNode::maximumSteps; ++i)
        {
            const bool used = i < steps;
            const auto key = juce::String(i + 1);
            const bool rest = session.rackNodeValue(rack, node, "rest" + key) != 0.0;
            const bool tie = session.rackNodeValue(rack, node, "tie" + key) != 0.0;
            const auto area = bar(i);
            g.setColour(palette::canvas);
            g.fillRect(area);
            const auto level = static_cast<float>(session.rackNodeValue(rack, node, "velocity" + key));
            g.setColour(style::colours::midi.withAlpha(!used ? 0.18f : rest ? 0.3f : 0.9f));
            g.fillRect(area.withTop(area.getBottom() - area.getHeight() * level));
            for (int t = 0; t < 2; ++t)
            {
                const bool on = t == 0 ? rest : tie;
                const auto box = cell(i, t == 1);
                g.setColour(on ? style::colours::midi.withAlpha(used ? 0.85f : 0.3f) : palette::canvas);
                g.fillRect(box);
                g.setColour(on ? palette::background : (used ? palette::secondary : palette::disabled));
                g.drawText(t == 0 ? "r" : "t", box, juce::Justification::centred, false);
            }
            if (i == 0 || (i + 1) % 4 == 0)
            {
                g.setColour((used ? palette::secondary : palette::disabled));
                g.drawText(key, area.withHeight(10.0f), juce::Justification::centred, false);
            }
        }
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const int step = stepAt(e.position.x);
        if (step < 0) return;
        for (int t = 0; t < 2; ++t)
            if (cell(step, t == 1).contains(e.position))
            {
                const auto key = (t == 0 ? "rest" : "tie") + juce::String(step + 1);
                const auto result = session.setRackNodeValue(rack, node, key, session.rackNodeValue(rack, node, key) != 0.0 ? 0 : 1);
                if (result.failed() && editor.onResult) editor.onResult(result);
                repaint();
                if (onChanged) onChanged();
                return;
            }
        dragging = true;
        session.beginChannelGesture("Arpeggiator step velocity");
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragging) return;
        const int step = stepAt(e.position.x);
        if (step < 0) return;
        const auto area = bar(step);
        const auto level = juce::jlimit(0.0f, 1.0f, (area.getBottom() - e.position.y) / std::max(1.0f, area.getHeight()));
        const auto result = session.setRackNodeValue(rack, node, "velocity" + juce::String(step + 1), level);
        if (result.failed() && editor.onResult) editor.onResult(result);
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (!dragging) return;
        dragging = false;
        session.endChannelGesture();
        if (onChanged) onChanged();
    }

private:
    int stepAt(float x) const
    {
        const auto width = static_cast<float>(getWidth()) / static_cast<float>(rackNode::ArpeggiatorNode::maximumSteps);
        const int step = static_cast<int>(x / std::max(1.0f, width));
        return juce::isPositiveAndBelow(step, rackNode::ArpeggiatorNode::maximumSteps) ? step : -1;
    }
    RackEditor& editor;
    ProjectSession& session;
    juce::String rack, node;
    bool dragging = false;
};

//==============================================================================
//==============================================================================
// D59.4: the LFO's shape over one cycle and a dot where it plays now. A Custom shape is edited here:
// drag a point, drag a segment to bend it, double-click to add a point, Delete removes the selected
// one (oxblood); the end points stay on the cycle's edges. Each edit is one undo step, on release.
class LfoShapeDisplay final : public juce::Component, public juce::SettableTooltipClient
{
public:
    LfoShapeDisplay(ProjectSession& owner, juce::String rackID, juce::String nodeID) : session(owner), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("LFO shape");
        setWantsKeyboardFocus(true);
        reload();
    }
    std::function<void(const juce::Result&)> onCommit;
    void reload()
    {
        if (dragging >= 0 || bending >= 0) return;
        points = rackNode::LfoNode::parsePoints(session.rackNodeText(rack, node, "points"));
        if (selected >= static_cast<int>(points.size())) selected = -1;
        setTooltip(custom() ? "Custom shape: drag points, drag a segment to bend it, double-click to add a point, Delete removes the selected one"
                            : "The LFO's shape over one cycle; the dot is where it plays now");
    }
    int selectedPoint() const { return selected; }
    const std::vector<rackNode::LfoNode::Point>& shapePoints() const { return points; }
    void paint(juce::Graphics& g) override
    {
        const auto area = plot();
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        const int divisions = custom() ? snapDivisions() : 0;
        g.setColour(palette::grid);
        for (int i = 1; i < divisions; ++i) g.fillRect(area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(divisions), 0.0f, 1.0f, static_cast<float>(getHeight()));
        juce::Path centre;
        centre.startNewSubPath(area.getX(), area.getCentreY());
        centre.lineTo(area.getRight(), area.getCentreY());
        juce::Path dashed;
        const float dashes[] { 2.0f, 3.0f };
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, centre, dashes, 2);
        g.setColour(palette::divider);
        g.fillPath(dashed);
        juce::Path shape;
        const int shapeIndex = currentShape();
        for (int i = 0; i <= 160; ++i)
        {
            const auto x = static_cast<float>(i) / 160.0f;
            const auto p = at(x, valueAt(shapeIndex, x));
            if (i == 0) shape.startNewSubPath(p); else shape.lineTo(p);
        }
        g.setColour(palette::modulation);
        g.strokePath(shape, juce::PathStrokeType(1.5f));
        if (shapeIndex == rackNode::LfoNode::custom)
            for (size_t i = 0; i < points.size(); ++i)
            {
                const auto c = at(points[i].x, points[i].y);
                const bool picked = static_cast<int>(i) == selected;
                const auto r = picked ? 4.5f : 3.5f;
                g.setColour(picked ? palette::selection : palette::cap);
                g.fillEllipse(juce::Rectangle<float>(r * 2, r * 2).withCentre(c));
                if (picked) { g.setColour(palette::text); g.drawEllipse(juce::Rectangle<float>(r * 2, r * 2).withCentre(c), 1.0f); }
            }
        // Where the LFO plays now: its phase, at the value it sends (before depth).
        const auto depth = std::max(0.01, session.rackNodeValue(rack, node, "depth"));
        const auto live = juce::jlimit(-1.0, 1.0, session.rackNodeValue(rack, node, "live") / depth);
        g.setColour(palette::accent);
        g.fillEllipse(juce::Rectangle<float>(5.0f, 5.0f).withCentre(at(static_cast<float>(session.rackNodeValue(rack, node, "phaseNow")), static_cast<float>(live))));
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        if (!custom()) return;
        dragging = bending = -1;
        for (size_t i = 0; i < points.size(); ++i)
            if (at(points[i].x, points[i].y).getDistanceFrom(e.position) <= 7.0f) { selected = dragging = static_cast<int>(i); repaint(); return; }
        // Near the curve between two points: bend that segment.
        const auto x = juce::jlimit(0.0f, 1.0f, (e.position.x - plot().getX()) / plot().getWidth());
        for (size_t i = 0; i + 1 < points.size(); ++i)
            if (x >= points[i].x && x <= points[i + 1].x && std::abs(at(x, valueAt(rackNode::LfoNode::custom, x)).y - e.position.y) <= 8.0f)
            {
                bending = static_cast<int>(i);
                bendStart = points[i].bend;
                return;
            }
        selected = -1;
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        auto& list = points;
        if (dragging >= 0)
        {
            auto& p = list[(size_t) dragging];
            const bool end = dragging == 0 || dragging == static_cast<int>(list.size()) - 1;
            if (!end)
            {
                const auto low = list[(size_t) dragging - 1].x, high = list[(size_t) dragging + 1].x;
                p.x = juce::jlimit(low, high, snap((e.position.x - plot().getX()) / plot().getWidth()));
            }
            p.y = juce::jlimit(-1.0f, 1.0f, (plot().getCentreY() - e.position.y) / (plot().getHeight() * 0.5f));
            repaint();
        }
        else if (bending >= 0)
        {
            list[(size_t) bending].bend = juce::jlimit(-1.0f, 1.0f, bendStart + static_cast<float>(e.getDistanceFromDragStartY()) / 60.0f);
            repaint();
        }
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        const bool edited = dragging >= 0 || bending >= 0;
        dragging = bending = -1;
        if (edited) commit();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (!custom() || points.size() >= (size_t) rackNode::LfoNode::maximumPoints) return;
        const auto x = snap((e.position.x - plot().getX()) / plot().getWidth());
        if (x <= 0.0f || x >= 1.0f) return;
        const rackNode::LfoNode::Point added { x, juce::jlimit(-1.0f, 1.0f, (plot().getCentreY() - e.position.y) / (plot().getHeight() * 0.5f)), 0.0f };
        const auto place = std::upper_bound(points.begin(), points.end(), x, [](float v, const auto& p) { return v < p.x; });
        selected = static_cast<int>(place - points.begin());
        points.insert(place, added);
        commit();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if ((key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) || !custom()) return false;
        if (selected <= 0 || selected >= static_cast<int>(points.size()) - 1) return true; // the ends stay
        points.erase(points.begin() + selected);
        selected = -1;
        commit();
        return true;
    }

private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(5.0f, 5.0f); }
    juce::Point<float> at(float x, float y) const
    {
        const auto area = plot();
        return { area.getX() + x * area.getWidth(), area.getCentreY() - y * area.getHeight() * 0.5f };
    }
    int currentShape() const { return juce::roundToInt(session.rackNodeValue(rack, node, "shape")); }
    bool custom() const { return currentShape() == rackNode::LfoNode::custom; }
    int snapDivisions() const
    {
        static constexpr int divisions[] { 0, 8, 16, 32 };
        return divisions[juce::jlimit(0, 3, juce::roundToInt(session.rackNodeValue(rack, node, "snap")))];
    }
    float snap(float x) const
    {
        x = juce::jlimit(0.0f, 1.0f, x);
        const int d = snapDivisions();
        return d > 0 ? std::round(x * static_cast<float>(d)) / static_cast<float>(d) : x;
    }
    float valueAt(int shape, float x) const { return rackNode::LfoNode::shapeAt(shape, x, 0, points.data(), static_cast<int>(points.size())); }
    void commit()
    {
        const auto result = session.setRackNodeText(rack, node, "points", rackNode::LfoNode::formatPoints(points));
        if (onCommit) onCommit(result);
        reload();
        repaint();
    }
    ProjectSession& session;
    juce::String rack, node;
    std::vector<rackNode::LfoNode::Point> points;
    int selected = -1, dragging = -1, bending = -1;
    float bendStart = 0.0f;
};

// D59.4: the Envelope's stages as set (A, H, D, S, R), or the followed level in Follow.
class EnvelopeDisplay final : public juce::Component
{
public:
    EnvelopeDisplay(ProjectSession& owner, juce::String rackID, juce::String nodeID) : session(owner), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("Envelope shape");
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        const auto area = getLocalBounds().toFloat().reduced(4.0f, 5.0f);
        const auto value = [&](const char* key) { return session.rackNodeValue(rack, node, key); };
        const int mode = juce::roundToInt(value("mode"));
        g.setFont(style::font(style::metrics::small));
        if (mode == rackNode::EnvelopeNode::follow)
        {
            const auto live = juce::jlimit(0.0, 1.0, value("live"));
            g.setColour(palette::modulation);
            g.fillRect(area.withTop(area.getBottom() - area.getHeight() * static_cast<float>(live)));
            g.setColour(palette::secondary);
            g.drawText("Follows the Audio pin's level", area.reduced(4.0f, 0.0f), juce::Justification::topLeft, false);
            return;
        }
        // Each stage's width grows with the square root of its time, so short ones stay visible.
        const auto width = [](double ms) { return 0.25 + std::sqrt(std::max(0.0, ms) / 1000.0); };
        const bool hold = mode == rackNode::EnvelopeNode::ahdsr, sustain = mode >= rackNode::EnvelopeNode::ads;
        const bool release = mode >= rackNode::EnvelopeNode::adsr;
        std::vector<std::pair<juce::String, double>> stages { { "A", width(value("attack")) } };
        if (hold) stages.push_back({ "H", width(value("hold")) });
        stages.push_back({ "D", width(value("decay")) });
        if (sustain) stages.push_back({ "S", 1.2 });
        if (release) stages.push_back({ "R", width(value("release")) });
        double total = 0.0;
        for (auto& stage : stages) total += stage.second;
        const auto level = static_cast<float>(sustain ? value("sustain") : 0.0);
        juce::Path path;
        auto x = area.getX();
        const auto y = [&](float v) { return area.getBottom() - v * area.getHeight(); };
        path.startNewSubPath(x, y(0.0f));
        for (const auto& [name, share] : stages)
        {
            const auto w = static_cast<float>(share / total) * area.getWidth();
            const auto end = name == "A" || name == "H" ? 1.0f : name == "R" ? 0.0f : level;
            path.lineTo(x + w, y(end));
            g.setColour(palette::secondary);
            g.drawText(name, juce::Rectangle<float>(x, area.getBottom() - 12.0f, w, 12.0f), juce::Justification::centred, false);
            x += w;
            g.setColour(palette::grid);
            if (x < area.getRight() - 1.0f) g.fillRect(x, area.getY(), 1.0f, area.getHeight());
        }
        g.setColour(palette::modulation);
        g.strokePath(path, juce::PathStrokeType(1.5f));
    }

private:
    ProjectSession& session;
    juce::String rack, node;
};

// D59.4: the Pump's duck over four triggers, with the triggers marked under it.
class PumpDisplay final : public juce::Component
{
public:
    PumpDisplay(ProjectSession& owner, juce::String rackID, juce::String nodeID) : session(owner), rack(std::move(rackID)), node(std::move(nodeID))
    {
        setTitle("Pump curve");
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 2.0f);
        const auto area = getLocalBounds().toFloat().reduced(4.0f, 5.0f).withTrimmedBottom(5.0f);
        const auto value = [&](const char* key) { return session.rackNodeValue(rack, node, key); };
        const int trigger = juce::roundToInt(value("trigger"));
        static constexpr double beats[] { 4.0, 2.0, 1.0, 0.5, 0.25 };
        // One trigger per quarter of the display: its length in ms at 120 bpm, so the curve's proportions read true.
        const auto period = trigger == rackNode::PumpNode::grid ? beats[juce::jlimit(0, 4, juce::roundToInt(value("rate")))] * 500.0 : 500.0;
        const auto attack = std::min(0.5, value("attack") / period), release = std::min(1.0 - attack, value("release") / period);
        const auto depth = static_cast<float>(std::abs(value("depth")) / 48.0);
        const auto bend = static_cast<float>(value("curve"));
        const auto quarter = area.getWidth() / 4.0f;
        juce::Path path;
        for (int hit = 0; hit < 4; ++hit)
        {
            for (int i = 0; i <= 48; ++i)
            {
                const auto t = static_cast<double>(i) / 48.0;
                float duck = 0.0f;
                if (t < attack) duck = static_cast<float>(t / std::max(1.0e-6, attack));
                else if (t < attack + release) duck = 1.0f - rackNode::PumpNode::shaped(static_cast<float>((t - attack) / std::max(1.0e-6, release)), bend);
                const juce::Point<float> p { area.getX() + quarter * (static_cast<float>(hit) + static_cast<float>(t)), area.getY() + duck * depth * area.getHeight() };
                if (hit == 0 && i == 0) path.startNewSubPath(p); else path.lineTo(p);
            }
            g.setColour(trigger == rackNode::PumpNode::sidechainHit ? palette::sidechain : trigger == rackNode::PumpNode::midiNote ? palette::midi : palette::secondary);
            g.fillRect(area.getX() + quarter * static_cast<float>(hit), area.getBottom() + 1.0f, 2.0f, 4.0f);
        }
        g.setColour(palette::accent);
        g.strokePath(path, juce::PathStrokeType(1.5f));
    }

private:
    ProjectSession& session;
    juce::String rack, node;
};

//==============================================================================
// D59.4: a mod cable's amount on its modulator's target row: drag up or down, or double-click to type.
class AmountField final : public juce::Label
{
public:
    std::function<void()> onDragStart, onDragEnd;
    std::function<void(double)> onDragged;
    double value = 0.0;
    static juce::String text(double amount) { return (amount > 0 ? "+" : "") + juce::String(juce::roundToInt(amount * 100.0)) + " %"; }
    void show(double amount) { value = amount; if (!isBeingEdited()) setText(text(amount), juce::dontSendNotification); }
    void mouseDown(const juce::MouseEvent& e) override { start = value; dragged = false; juce::Label::mouseDown(e); }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragged && std::abs(e.getDistanceFromDragStartY()) < 2) return;
        if (!dragged && onDragStart) onDragStart();
        dragged = true;
        const auto next = juce::jlimit(-1.0, 1.0, start - e.getDistanceFromDragStartY() / 200.0);
        show(next);
        if (onDragged) onDragged(next);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (dragged && onDragEnd) onDragEnd();
        dragged = false;
        juce::Label::mouseUp(e);
    }

private:
    double start = 0.0;
    bool dragged = false;
};

}

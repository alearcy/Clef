#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include <algorithm>

namespace composer::velocity
{
// D49: velocity readout and numeric entry, shared by the MIDI editor lane and the inline lanes.
inline constexpr int minimum = 1, maximum = 127;

// "Velocity 96 (C4)" for one note; a selection names its range and count, and its change while dragging.
inline juce::String readout(const std::vector<NoteEdit>& before, const std::vector<NoteEdit>& after)
{
    if (after.empty()) return {};
    if (after.size() == 1)
        return "Velocity " + juce::String(after.front().value.velocity) + " (" + style::pitchName(after.front().value.pitch) + ")";
    int low = maximum, high = minimum;
    for (const auto& note : after) { low = std::min(low, note.value.velocity); high = std::max(high, note.value.velocity); }
    auto text = "Velocity " + juce::String(low) + (low == high ? juce::String() : juce::String::fromUTF8("–") + juce::String(high))
              + ", " + juce::String(static_cast<int>(after.size())) + " notes";
    if (before.size() == after.size() && !before.empty())
        if (const auto delta = after.front().value.velocity - before.front().value.velocity; delta != 0)
            text += " (" + juce::String(delta > 0 ? "+" : "") + juce::String(delta) + ")";
    return text;
}

// The selection when the note belongs to it, otherwise that note alone.
inline std::vector<NoteEdit> targets(const std::vector<NoteEdit>& selected, const NoteEdit& note)
{
    const bool inSelection = std::any_of(selected.begin(), selected.end(), [&](const auto& n) { return n.identity == note.identity; });
    return inSelection ? selected : std::vector<NoteEdit> { note };
}

inline std::vector<NoteEdit> withVelocity(std::vector<NoteEdit> notes, int value)
{
    value = std::clamp(value, minimum, maximum);
    for (auto& note : notes) note.value.velocity = value;
    return notes;
}

// The small value bubble beside a dot, kept inside `within`.
inline void paintBubble(juce::Graphics& g, juce::Point<float> dot, int value, juce::Rectangle<float> within)
{
    const auto text = juce::String(value);
    auto box = juce::Rectangle<float>(dot.x + 6, dot.y - 8, 8.0f + 7.0f * static_cast<float>(text.length()), 15);
    if (box.getRight() > within.getRight()) box.setX(dot.x - 6 - box.getWidth());
    box = box.withY(std::clamp(box.getY(), within.getY(), std::max(within.getY(), within.getBottom() - box.getHeight())));
    g.setColour(palette::field);
    g.fillRoundedRectangle(box, 3);
    g.setColour(palette::accent);
    g.drawRoundedRectangle(box, 3, 1);
    g.setColour(palette::text);
    g.setFont(float(style::metrics::small));
    g.drawText(text, box, juce::Justification::centred, false);
}

// Numeric entry over a dot: Enter commits 1-127, Escape or losing focus cancels.
struct Field : juce::TextEditor
{
    std::function<void(int)> onCommit;
    std::function<void()> onClose;
    Field()
    {
        setTitle("Velocity value");
        setDescription("Type 1 to 127; Enter applies, Escape cancels.");
        setFont(juce::Font(juce::FontOptions(12.0f)));
        setMultiLine(false);
        setInputRestrictions(3, "0123456789");
        setSelectAllWhenFocused(true);
        setJustification(juce::Justification::centred);
        setIndents(2, 1);
        setColour(backgroundColourId, palette::field);
        setColour(textColourId, palette::text);
        setColour(focusedOutlineColourId, palette::accent);
        setColour(outlineColourId, palette::accent);
    }
    void open(juce::Point<float> dot, int value)
    {
        setBounds(juce::roundToInt(dot.x) - 18, juce::roundToInt(dot.y) - 10, 36, 20);
        setText(juce::String(value), false);
        setVisible(true);
        toFront(false);
        if (isShowing()) grabKeyboardFocus();
        selectAll();
    }
    void close()
    {
        if (!isVisible()) return;
        setVisible(false);
        if (onClose) onClose();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey) { close(); return true; }
        if (key.getKeyCode() == juce::KeyPress::returnKey)
        {
            const auto value = getText().getIntValue();
            setVisible(false);
            if (value >= minimum && value <= maximum && onCommit) onCommit(value);
            if (onClose) onClose();
            return true;
        }
        return juce::TextEditor::keyPressed(key);
    }
    void focusLost(juce::Component::FocusChangeType cause) override
    {
        juce::TextEditor::focusLost(cause);
        close();
    }
};
}

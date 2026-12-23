#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "ComposerTheme.h"

// D139-D141: controls shared by the built-in effects' editors, built from the kit primitives the FX rack
// nodes use: a kit knob with its caption and value stacked under it (the knob cell, 56 px pitch), a lit
// text toggle and the segmented control. Each control is bound to one AutomatableParameter: a drag is one
// undo step (a gesture), and the control follows automation while it is not being dragged.
namespace composer::builtinFx
{
inline constexpr int cellWidth = 56, knobSize = 34, cellHeight = knobSize + 30;

class ParameterKnob final : public juce::Component
{
public:
    ParameterKnob(tracktion::AutomatableParameter::Ptr p, const juce::String& captionText, double defaultValue)
        : parameter(std::move(p)), caption(captionText)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        slider.setPopupDisplayEnabled(false, false, nullptr);
        slider.setColour(juce::Slider::rotarySliderFillColourId, palette::surface);
        slider.setTitle(captionText);
        const auto range = parameter->valueRange;
        slider.setNormalisableRange({ range.start, range.end,
            [range](double, double, double v) { return static_cast<double>(range.convertFrom0to1(static_cast<float>(v))); },
            [range](double, double, double v) { return static_cast<double>(range.convertTo0to1(static_cast<float>(v))); },
            [range](double, double, double v) { return static_cast<double>(range.snapToLegalValue(static_cast<float>(v))); } });
        slider.setDoubleClickReturnValue(true, defaultValue);
        slider.setValue(parameter->getCurrentValue(), juce::dontSendNotification);
        slider.onDragStart = [this]
        {
            dragging = true;
            parameter->getEdit().getUndoManager().beginNewTransaction("Change " + caption);
            parameter->parameterChangeGestureBegin();
        };
        slider.onDragEnd = [this] { parameter->parameterChangeGestureEnd(); dragging = false; };
        slider.onValueChange = [this]
        {
            parameter->setParameter(static_cast<float>(slider.getValue()), juce::sendNotificationSync);
            repaint();
        };
        addAndMakeVisible(slider);
        setSize(cellWidth, cellHeight);
    }

    // Follows the parameter (automation, undo) while the composer is not dragging it.
    void refresh()
    {
        if (dragging) return;
        const auto v = static_cast<double>(parameter->getCurrentValue());
        if (!juce::approximatelyEqual(v, slider.getValue())) { slider.setValue(v, juce::dontSendNotification); repaint(); }
    }
    void setDimmed(bool dim) { slider.setEnabled(!dim); setAlpha(dim ? 0.45f : 1.0f); }

    void resized() override { slider.setBounds((getWidth() - knobSize) / 2, 0, knobSize, knobSize); }
    void paint(juce::Graphics& g) override
    {
        // Knob, then caption (11 px text), then value with its unit (10 px secondary).
        g.setColour(palette::text);
        g.setFont(style::font(11.0f));
        g.drawText(caption, 0, knobSize + 2, getWidth(), 14, juce::Justification::centred, false);
        g.setColour(palette::secondary);
        g.setFont(style::font(style::metrics::small));
        g.drawText(parameter->valueToString(parameter->getCurrentValue()), 0, knobSize + 16, getWidth(), 12, juce::Justification::centred, false);
    }

    juce::Slider slider;

private:
    tracktion::AutomatableParameter::Ptr parameter;
    juce::String caption;
    bool dragging = false;
};

// A lit text toggle (peacock when on) bound to an on/off parameter.
class ParameterToggle final : public juce::TextButton
{
public:
    ParameterToggle(tracktion::AutomatableParameter::Ptr p, const juce::String& label) : juce::TextButton(label), parameter(std::move(p))
    {
        setClickingTogglesState(false);
        setColour(juce::TextButton::buttonOnColourId, style::colours::peacock);
        setColour(juce::TextButton::textColourOnId, style::foregroundFor(style::colours::peacock));
        onClick = [this]
        {
            parameter->getEdit().getUndoManager().beginNewTransaction(getButtonText());
            parameter->setParameter(getToggleState() ? 0.0f : 1.0f, juce::sendNotificationSync);
            refresh();
        };
        refresh();
    }
    void refresh() { setToggleState(parameter->getCurrentValue() >= 0.5f, juce::dontSendNotification); }

private:
    tracktion::AutomatableParameter::Ptr parameter;
};

// The effect's own on/off: the kit power glyph, lit while the effect runs. It bypasses the plugin like the
// insert slot's power button (one undo step), so the slot, the strip and this window always agree.
class BypassButton final : public style::PowerButton
{
public:
    explicit BypassButton(tracktion::Plugin& p) : style::PowerButton("Bypass"), plugin(p)
    {
        setTooltip("Turns this effect on or off (bypass)");
        onClick = [this]
        {
            const bool enable = !plugin.isEnabled();
            plugin.edit.getUndoManager().beginNewTransaction(enable ? "Enable audio effect" : "Bypass audio effect");
            plugin.setEnabled(enable);
            refresh();
        };
        refresh();
    }
    void refresh() { setToggleState(plugin.isEnabled(), juce::dontSendNotification); }

private:
    tracktion::Plugin& plugin;
};

// Log-frequency and dB mapping shared by the EQ display and the mixer's mini curve.
struct FrequencyAxis
{
    double low = 20.0, high = 20000.0;
    float xFor(double hz, juce::Rectangle<float> area) const
    {
        return area.getX() + area.getWidth() * static_cast<float>(std::log(hz / low) / std::log(high / low));
    }
    double hzFor(float x, juce::Rectangle<float> area) const
    {
        return low * std::pow(high / low, juce::jlimit(0.0, 1.0, static_cast<double>((x - area.getX()) / area.getWidth())));
    }
};
}

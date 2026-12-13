#pragma once
#include "ComposerStyle.h"

namespace composer::style
{
// Shared geometry and readouts for mixer channels and both inspector columns.
inline constexpr int faderWidth = 38, meterWidth = 14;

inline void configureChannelValue(juce::Label& label, bool level)
{
    label.setBorderSize({});
    label.setJustificationType(juce::Justification::centred);
    label.setFont(level ? font().boldened() : font(12.0f));
    label.setColour(juce::Label::textColourId, level ? colours::text : colours::secondary);
}

inline void paintChannelName(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour tint)
{
    g.setColour(tint.withAlpha(0.32f));
    g.fillRoundedRectangle(box, metrics::controlRadius);
    g.setColour(tint.withAlpha(0.85f));
    g.drawRoundedRectangle(box.reduced(0.5f), metrics::controlRadius, 1.0f);
}

inline void paintStereoMeter(juce::Graphics& g, juce::Rectangle<int> area, LevelMeterState left, LevelMeterState right)
{
    const int bar = (area.getWidth() - 2) / 2;
    g.setColour(colours::divider);
    g.drawRect(area.expanded(1), 1);
    paintLevelMeter(g, area.withWidth(bar).toFloat(), left);
    paintLevelMeter(g, area.withTrimmedLeft(bar + 2).toFloat(), right);
}
}

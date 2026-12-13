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
    label.setFont(font());
    label.setColour(juce::Label::textColourId, level ? colours::text : colours::secondary);
}

inline void paintChannelName(juce::Graphics& g, juce::Rectangle<float> box, juce::Colour tint)
{
    g.setColour(tint.withAlpha(0.32f));
    g.fillRoundedRectangle(box, metrics::controlRadius);
    g.setColour(tint.withAlpha(0.85f));
    g.drawRoundedRectangle(box.reduced(0.5f), metrics::controlRadius, 1.0f);
}

// Optically centres single-line text in `box` on the font's cap height ("H"), so every
// channel strip shares one baseline without the downward shift of line-box centring.
inline void paintChannelNameText(juce::Graphics& g, const juce::String& text, const juce::Font& f,
                                 juce::Rectangle<float> box, juce::Colour colour,
                                 float minimumHorizontalScale = 1.0f)
{
    if (text.isEmpty() || box.isEmpty()) return;
    juce::GlyphArrangement glyphs;
    glyphs.addFittedText(f, text, box.getX(), box.getY(), box.getWidth(), box.getHeight(),
                         juce::Justification::centred, 1, minimumHorizontalScale);
    if (glyphs.getNumGlyphs() == 0) return;

    juce::GlyphArrangement cap;
    cap.addLineOfText(f, "H", 0.0f, 0.0f);
    juce::Path capPath;
    cap.createPath(capPath);
    const auto capBounds = capPath.getBounds();
    if (!capBounds.isEmpty())
    {
        const float baseline = glyphs.getGlyph(0).getBaselineY();
        const float dy = box.getCentreY() - (baseline + capBounds.getCentreY());
        glyphs.moveRangeOfGlyphs(0, -1, 0.0f, dy);
    }

    g.setColour(colour);
    glyphs.draw(g);
}

// A juce::Label for tinted channel nameplates (mixer strips and inspector columns): keeps
// juce::Label's accessibility, tooltip and inline rename editor while painting its resting
// text optically centred on the cap height.
class ChannelNameLabel : public juce::Label
{
public:
    ChannelNameLabel()
    {
        setFont(style::font(metrics::heading).boldened());
        setMinimumHorizontalScale(1.0f);
        setJustificationType(juce::Justification::centred);
    }

    void paint(juce::Graphics& g) override
    {
        if (isBeingEdited()) { juce::Label::paint(g); return; }
        const float alpha = isEnabled() ? 1.0f : 0.5f;
        const auto area = getBorderSize().subtractedFrom(getLocalBounds()).toFloat();
        paintChannelNameText(g, getText(), getFont(), area,
                             findColour(juce::Label::textColourId).withMultipliedAlpha(alpha),
                             getMinimumHorizontalScale());
    }
};

inline void paintStereoMeter(juce::Graphics& g, juce::Rectangle<int> area, LevelMeterState left, LevelMeterState right)
{
    const int bar = (area.getWidth() - 2) / 2;
    g.setColour(colours::divider);
    g.drawRect(area.expanded(1), 1);
    paintLevelMeter(g, area.withWidth(bar).toFloat(), left);
    paintLevelMeter(g, area.withTrimmedLeft(bar + 2).toFloat(), right);
}
}

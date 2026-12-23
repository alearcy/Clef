#pragma once
#include "ComposerStyle.h"

namespace composer::style
{
// Shared geometry and readouts for mixer channels and both inspector columns.
inline constexpr int faderWidth = 38, meterWidth = 14;
// D140: the gain-reduction column right of the stereo meter, 2 px away; always shown, idle when empty.
inline constexpr int reductionWidth = 5, reductionGap = 3;
inline constexpr float reductionRangeDb = 24.0f;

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
        if (maximumLines > 0)
        {
            const auto lines = shownLines();
            for (int i = 0; i < lines.size(); ++i)
                paintChannelNameText(g, lines[i], getFont(), lineArea(i, lines.size()),
                                     findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
            return;
        }
        const auto area = getBorderSize().subtractedFrom(getLocalBounds()).toFloat();
        paintChannelNameText(g, getText(), getFont(), area,
                             findColour(juce::Label::textColourId).withMultipliedAlpha(alpha),
                             getMinimumHorizontalScale());
    }

    // D144: the resting text abbreviates over up to this many lines (shortenNameLines); 0, the default, cuts its end.
    // The label's text, tooltip and editor keep the full name.
    void setShortenedLines(int lines) { maximumLines = lines; repaint(); }
    juce::StringArray shownLines() const
    {
        return shortenNameLines(getFont(), getText(), textArea().getWidth(), maximumLines);
    }
    juce::Rectangle<float> lineArea(int line, int count) const
    {
        const auto area = textArea();
        return area.withSizeKeepingCentre(area.getWidth(), lineHeight * static_cast<float>(count))
                   .withHeight(lineHeight).translated(0.0f, lineHeight * static_cast<float>(line));
    }

private:
    static constexpr float lineHeight = 15.0f;
    juce::Rectangle<float> textArea() const { return getBorderSize().subtractedFrom(getLocalBounds()).toFloat(); }
    int maximumLines = 0;
};

inline void paintStereoMeter(juce::Graphics& g, juce::Rectangle<int> area, LevelMeterState left, LevelMeterState right)
{
    const int bar = (area.getWidth() - 2) / 2;
    g.setColour(colours::divider);
    g.drawRect(area.expanded(1), 1);
    paintLevelMeter(g, area.withWidth(bar).toFloat(), left);
    paintLevelMeter(g, area.withTrimmedLeft(bar + 2).toFloat(), right);
}

// D140: gain reduction (dB, <= 0) as a `solo` (yellow) bar falling from the top of a `background` well,
// 0 to −24 dB over the meter's height on a linear dB scale, in the stereo meter's `divider` outline.
inline void paintGainReduction(juce::Graphics& g, juce::Rectangle<int> area, float reductionDb)
{
    g.setColour(colours::divider);
    g.drawRect(area.expanded(1), 1);
    g.setColour(colours::background);
    g.fillRect(area);
    const auto fraction = juce::jlimit(0.0f, 1.0f, -reductionDb / reductionRangeDb);
    if (fraction <= 0.0f) return;
    g.setColour(colours::solo);
    g.fillRect(area.toFloat().withHeight(static_cast<float>(area.getHeight()) * fraction));
}
}

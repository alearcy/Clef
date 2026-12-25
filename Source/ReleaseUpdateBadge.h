#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "ComposerTheme.h"

namespace composer
{
// D138: compact status-row badge announcing a newer GitHub release with direct link and dismiss.
class ReleaseUpdateBadge final : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int height = 22;

    ReleaseUpdateBadge()
    {
        setRepaintsOnMouseActivity(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setAccessible(true);
    }

    void setReleaseTag(const juce::String& newTag)
    {
        if (tag == newTag) return;
        tag = newTag;
        labelText = "Update " + tag;
        setTitle("Clef " + tag + " available");
        updateTooltip();
        repaint();
    }

    const juce::String& releaseTag() const { return tag; }

    int preferredWidth() const
    {
        if (labelText.isEmpty()) return 0;
        const int textW = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::small), labelText);
        // left pad (8) + dot (6) + gap (6) + text + gap (6) + close button (20) + right pad (2)
        return 8 + 6 + 6 + textW + 6 + closeWidth + 2;
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(palette::field);
        g.fillRoundedRectangle(bounds, static_cast<float>(style::metrics::controlRadius));
        // D147: the accent tint and edge stay on; the light crosses the pill, then rests.
        g.setColour(palette::accent.withAlpha(hoverPart != HoverPart::none ? 0.28f : 0.18f));
        g.fillRoundedRectangle(bounds, static_cast<float>(style::metrics::controlRadius));
        if (const auto phase = light.phase())
            style::paintSheen(g, bounds, static_cast<float>(style::metrics::controlRadius), *phase,
                              style::isLightTheme() ? style::colours::capLight.withAlpha(0.7f) : palette::accent.withAlpha(0.35f), 0.45f);
        g.setColour(palette::accent);
        g.drawRoundedRectangle(bounds, static_cast<float>(style::metrics::controlRadius), 1.0f);

        const float cy = bounds.getCentreY();
        g.setColour(palette::accent);
        g.fillEllipse(8.0f, cy - 3.0f, 6.0f, 6.0f);

        const auto closeArea = closeRect();
        const juce::Rectangle<int> textArea(20, 0, closeArea.getX() - 22, getHeight());
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::text);
        g.drawFittedText(labelText, textArea, juce::Justification::centredLeft, 1);

        const auto iconBox = closeArea.toFloat().withSizeKeepingCentre(10.0f, 10.0f);
        style::drawIcon(g, style::Icon::close, iconBox, hoverPart == HoverPart::close ? palette::text : palette::secondary);
    }

    void visibilityChanged() override { updateLight(); }
    void mouseMove(const juce::MouseEvent& event) override { setHoverPart(hitPart(event.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHoverPart(HoverPart::none); }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!getLocalBounds().contains(event.getPosition())) return;
        const auto part = hitPart(event.getPosition());
        if (part == HoverPart::close)
        {
            if (onDismiss) onDismiss();
        }
        else if (part == HoverPart::link)
        {
            if (onOpen) onOpen();
        }
    }

    std::function<void()> onOpen;
    std::function<void()> onDismiss;
    style::motion::Sheen& attentionLight() { return light; } // tests

private:
    enum class HoverPart { none, link, close };
    static constexpr int closeWidth = 20;

    juce::Rectangle<int> closeRect() const
    {
        return juce::Rectangle<int>(getWidth() - closeWidth - 2, 1, closeWidth, getHeight() - 2);
    }

    HoverPart hitPart(juce::Point<int> p) const
    {
        if (!getLocalBounds().contains(p)) return HoverPart::none;
        return closeRect().contains(p) ? HoverPart::close : HoverPart::link;
    }

    void setHoverPart(HoverPart next)
    {
        if (hoverPart == next) return;
        hoverPart = next;
        updateLight();
        updateTooltip();
        repaint();
    }

    void updateLight() { light.setRunning(isVisible() && hoverPart == HoverPart::none); }

    void updateTooltip()
    {
        if (hoverPart == HoverPart::close)
            setTooltip("Dismiss update notice");
        else if (tag.isNotEmpty())
            setTooltip("Clef " + tag + " is available — open GitHub Releases");
        else
            setTooltip({});
    }

    juce::String tag;
    juce::String labelText;
    HoverPart hoverPart = HoverPart::none;
    style::motion::Sheen light { *this, 1600.0, 1600.0 };
};
}

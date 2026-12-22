#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"

// D139: the mini EQ curve of a mixer strip and of the inspector's channel strip. It spans the strip's full
// width; a channel with a Clef EQ insert shows that EQ's exact response (±18 dB, log axis 20 Hz–20 kHz) in
// accent (flat in `disabled` while no band is on), a channel without one nothing. A click opens the EQ's editor. It polls the
// session ten times a second and repaints only when the curve changed.
namespace composer
{
class EqCurveView final : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    static constexpr int height = 30;
    explicit EqCurveView(ProjectSession& s) : session(s)
    {
        setTitle("EQ curve");
        setRepaintsOnMouseActivity(false);
        startTimerHz(10);
    }
    void setTrack(const juce::ValueTree& identity) { track = identity; poll(); }
    std::function<void(int slot)> onOpen;

    void paint(juce::Graphics& g) override
    {
        // Without an EQ the strip's surface shows through: a bare line would read as a divider.
        if (!curve.present) return;
        const auto area = getLocalBounds().toFloat();
        g.setColour(palette::canvas);
        g.fillRect(area);
        const auto mid = area.getCentreY();
        g.setColour(palette::grid);
        g.drawHorizontalLine(juce::roundToInt(mid), area.getX(), area.getRight());
        if (!curve.active || curve.db.size() < 2)
        {
            g.setColour(palette::disabled);
            g.drawLine(area.getX(), mid, area.getRight(), mid, 1.0f);
            return;
        }
        juce::Path path;
        const auto n = static_cast<int>(curve.db.size());
        for (int i = 0; i < n; ++i)
        {
            const auto x = area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(n - 1);
            const auto y = juce::jlimit(area.getY() + 1.0f, area.getBottom() - 1.0f,
                                        mid - curve.db[static_cast<size_t>(i)] / rangeDb * (area.getHeight() * 0.5f - 2.0f));
            if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
        }
        g.setColour(palette::accent);
        g.strokePath(path, juce::PathStrokeType(1.5f));
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && !e.mods.isPopupMenu() && curve.present && onOpen) onOpen(curve.slot);
    }
    juce::String getTooltip() override { return curve.present ? "Clef EQ: click to open" : juce::String(); }

private:
    void timerCallback() override { if (isShowing()) poll(); }
    void poll()
    {
        auto next = track.isValid() ? session.eqCurve(track, juce::jlimit(16, 256, getWidth() / 2 + 1)) : ProjectSession::EqCurve {};
        if (next.present == curve.present && next.active == curve.active && next.slot == curve.slot && next.db == curve.db) return;
        curve = std::move(next);
        repaint();
    }
    static constexpr float rangeDb = 18.0f;
    ProjectSession& session;
    juce::ValueTree track;
    ProjectSession::EqCurve curve;
};
}

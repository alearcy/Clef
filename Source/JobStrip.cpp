#include "JobStrip.h"

namespace composer
{
JobStrip::JobStrip(const juce::String& title)
{
    setTitle(title);
    setOpaque(true); // the light repaints the strip on every frame, not what lies under it
    cancelButton.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton);
    setVisible(false);
}

void JobStrip::started()
{
    cancelButton.setEnabled(true);
    setVisible(true);
    toFront(false);
    startTimerHz(10);
    light.setRunning(true);
    repaint();
    if (onStarted) onStarted();
}

void JobStrip::cancel()
{
    if (!running()) return;
    requestCancel();
    cancelButton.setEnabled(false);
    repaint();
}

void JobStrip::timerCallback()
{
    const auto now = state();
    if (!now.running) { stopTimer(); light.setRunning(false); return; }
    if (now.done) light.setRunning(false);
    const auto nowhere = gone();
    if (nowhere && !now.done) cancel();
    repaint();
    if (!now.done || (!now.cancelled && recording())) return;
    stopTimer();
    setVisible(false);
    const auto notice = finish(!now.cancelled && !nowhere);
    if (onFinished) onFinished();
    if (notice.heading.isNotEmpty() && onNotice) onNotice(notice.heading, notice.message);
}

void JobStrip::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    g.setColour(palette::surface);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    const auto now = state();
    auto area = getLocalBounds().reduced(12, 0).withTrimmedRight(100);
    const auto label = area.removeFromLeft(300), percent = area.removeFromRight(48);
    const auto measured = now.running && !now.preparing && !now.cancelled;
    if (measured)
    {
        const auto groove = area.reduced(12, 0).withSizeKeepingCentre(area.getWidth() - 24, 6).toFloat();
        g.setColour(palette::background);
        g.fillRoundedRectangle(groove, 3.0f);
        g.setColour(palette::accent);
        g.fillRoundedRectangle(groove.withWidth(groove.getWidth() * now.progress), 3.0f);
    }
    if (const auto phase = light.phase())
        style::paintSheen(g, getLocalBounds().toFloat(), 4.0f, *phase, palette::accent.withAlpha(0.3f), 0.35f);
    g.setColour(palette::divider);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
    if (!now.running) return;
    g.setColour(palette::text);
    g.setFont(style::font(style::metrics::body));
    g.drawText(now.cancelled ? juce::String::fromUTF8("Cancelling…") : now.preparing ? juce::String::fromUTF8("Preparing the model for this Mac…") : text(),
               label, juce::Justification::centredLeft, true);
    if (measured)
        g.drawText(juce::String(juce::roundToInt(now.progress * 100.0f)) + " %", percent, juce::Justification::centredRight, false);
}

void JobStrip::resized()
{
    cancelButton.setBounds(getLocalBounds().reduced(8, 0).removeFromRight(88).withSizeKeepingCentre(88, 26));
}
}

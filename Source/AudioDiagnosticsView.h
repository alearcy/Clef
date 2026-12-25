#pragma once
// D135: the audio diagnostics call-out under the transport bar's Performance readout (approved mockup
// UI/Mockups/D135). It reads the diagnostics' snapshot at 4 Hz while open; Reset runs the shared command.
#include "AudioDiagnostics.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>
#include <functional>

namespace composer
{
class AudioDiagnosticsView final : public juce::Component, private juce::Timer
{
public:
    static constexpr int width = 380;
    // `source` returns the current snapshot, or nullptr once the diagnostics are gone.
    AudioDiagnosticsView(std::function<const AudioDiagnostics::Snapshot*()> source, std::function<void()> resetAction)
        : snapshot(std::move(source)), onReset(std::move(resetAction))
    {
        setTitle("Audio diagnostics");
        reset.setButtonText("Reset");
        reset.onClick = [this] { if (onReset) onReset(); update(); };
        addAndMakeVisible(reset);
        update();
        startTimerHz(4);
    }

    static juce::String rateText(double rate)
    {
        return rate <= 0 ? juce::String("--") : juce::String(rate / 1000.0, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " kHz";
    }
    static juce::String grouped(std::uint64_t value)
    {
        auto digits = juce::String(static_cast<juce::int64>(value));
        for (int i = digits.length() - 3; i > 0; i -= 3) digits = digits.substring(0, i) + "," + digits.substring(i);
        return digits;
    }
    static juce::String heavyText(const std::vector<AudioDiagnostics::Heavy>& heaviest)
    {
        if (heaviest.empty()) return "No plugin took noticeable time";
        juce::StringArray parts;
        for (const auto& h : heaviest) parts.add(h.plugin + " on " + h.track + juce::String::fromUTF8(" — ") + juce::String(h.ms, 1) + " ms");
        return parts.joinIntoString(juce::String::fromUTF8(" · "));
    }

    static juce::String eventText(const AudioDiagnostics::Event& e)
    {
        const auto ms = juce::String(e.ms, 1) + " ms)";
        return e.time.formatted("%H:%M:%S") + juce::String::fromUTF8(" · ")
             + (!e.driver ? "engine overrun (" + ms : e.ms > 0 ? "driver dropout (slowest block " + ms : juce::String("driver dropout"));
    }

    void paint(juce::Graphics& g) override
    {
        const auto* s = snapshot ? snapshot() : nullptr;
        if (s == nullptr) return;
        auto area = getLocalBounds().reduced(padX, padY);
        const auto dot = juce::String::fromUTF8(" · ");

        auto title = area.removeFromTop(titleHeight);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::body).boldened());
        const juce::String heading("Audio diagnostics");
        g.drawText(heading, title, juce::Justification::centredLeft, false);
        title.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), heading));
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(dot + "since " + s->since.formatted("%H:%M") + " (" + s->sinceReason + ")", title, juce::Justification::centredLeft, true);

        const auto row = [&](const juce::String& key, const juce::String& value, juce::Colour valueColour)
        {
            auto r = area.removeFromTop(rowHeight);
            g.setFont(style::font(12.0f));
            g.setColour(palette::text);
            g.drawText(key, r, juce::Justification::centredLeft, true);
            g.setColour(valueColour);
            g.drawText(value, r, juce::Justification::centredRight, true);
        };
        const auto section = [&](const juce::String& name)
        {
            area.removeFromTop(sectionGap);
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f).boldened());
            g.drawText(name, area.removeFromTop(sectionHeight), juce::Justification::centredLeft, true);
        };
        const auto caption = [&](const juce::String& text, int height)
        {
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawFittedText(text, area.removeFromTop(height), juce::Justification::topLeft, height / 14, 1.0f);
        };

        row(s->device.name.isEmpty() ? juce::String("No audio device") : s->device.name,
            rateText(s->device.rate) + dot + juce::String(s->device.buffer) + " samples" + dot + juce::String(s->budgetMs, 2) + " ms per block", palette::secondary);
        section("DROPOUTS REPORTED BY THE DRIVER");
        row("Count", s->driverDropouts ? juce::String(*s->driverDropouts) : juce::String("Not reported by this driver"),
            s->driverDropouts ? palette::secondary : palette::disabled);
        section("ENGINE OVERRUNS (MEASURED BY CLEF)");
        row("Blocks over budget", grouped(s->overruns) + " of " + grouped(s->blocks), palette::secondary);
        row(juce::String("Block time median") + dot + "p99" + dot + "worst",
            juce::String(s->medianMs, 1) + dot + juce::String(s->p99Ms, 1) + dot + juce::String(s->worstMs, 1) + " ms", palette::secondary);
        section("HEAVIEST WHEN IT HAPPENED");
        if (s->events.empty())
            caption("Nothing so far.", eventCaption / 2);
        for (const auto& e : s->events)
        {
            g.setColour(palette::text);
            g.setFont(style::font(12.0f));
            g.drawText(eventText(e), area.removeFromTop(eventLine), juce::Justification::centredLeft, true);
            caption(heavyText(e.heaviest), eventCaption);
        }
        area.removeFromTop(4);
        caption("Plugin times are from that block. Plugins on different tracks run at the same time, so they can add up to more.", noteHeight);
        area.removeFromTop(footGap);
        caption("Each session is summarised in AudioDiagnostics.log", footHeight);
    }

    void resized() override
    {
        reset.setBounds(getWidth() - padX - 64, getHeight() - padY - footHeight, 64, footHeight);
    }

private:
    static constexpr int padX = 14, padY = 12, titleHeight = 20, rowHeight = 20, sectionGap = 8, sectionHeight = 16,
                         eventLine = 18, eventCaption = 30, noteHeight = 30, footGap = 8, footHeight = 24;

    void timerCallback() override { update(); }
    void update()
    {
        const auto* s = snapshot ? snapshot() : nullptr;
        const int events = s != nullptr ? static_cast<int>(s->events.size()) : 0;
        const int height = 2 * padY + titleHeight + rowHeight + 3 * (sectionGap + sectionHeight) + 3 * rowHeight
                         + (events == 0 ? eventCaption / 2 : events * (eventLine + eventCaption)) + 4 + noteHeight + footGap + footHeight;
        if (getWidth() != width || getHeight() != height) setSize(width, height);
        repaint();
    }

    std::function<const AudioDiagnostics::Snapshot*()> snapshot;
    std::function<void()> onReset;
    juce::TextButton reset;
};
}

#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>

// D80 board 2: while a render runs (it blocks, running the message loop) this covers the window so it takes no input
// and shows a centred card: "Preparing audio…", then "Rendering N of M" with the time left, the total bar and the
// files around the current one (done, rendering with its bar, waiting), Cancel (Escape). When the render ends the
// same card shows the summary: the count, time and size, the format, any warnings, Reveal in Finder and Done.
namespace composer
{
struct RenderStatusView final : juce::Component, private juce::Timer
{
    RenderStatusView(const std::vector<ProjectSession::RenderFile>& files, bool realTime)
        : RenderStatusView(namesOf(files), (realTime ? juce::String("REAL TIME ") : juce::String("OFFLINE ")) + juce::String::fromUTF8("\xc2\xb7") + " RENDERING",
                           "Rendering", "Cancel stops the render; finished files stay, the partial file is deleted.") {}
    // D81: the same card for the tracks of a freeze ("Freezing 2 of 4", one row per track).
    RenderStatusView(juce::StringArray rows, juce::String runningTag, juce::String verbOfHeading, juce::String cancelCaption)
        : plan(std::move(rows)), tagText(std::move(runningTag)), verb(std::move(verbOfHeading)), caption(std::move(cancelCaption))
    {
        setTitle("Render progress");
        setInterceptsMouseClicks(true, true);
        setWantsKeyboardFocus(true);
        cancel.setButtonText("Cancel");
        cancel.onClick = [this] { cancelled = true; };
        addAndMakeVisible(cancel);
        reveal.setButtonText("Reveal in Finder");
        done.setButtonText(juce::String::fromUTF8("Done \xe2\x86\xa9"));
        done.setColour(juce::TextButton::buttonColourId, palette::content);
        addChildComponent(reveal);
        addChildComponent(done);
        started = juce::Time::getMillisecondCounterHiRes();
        // The card owns the keyboard while it shows. Its window may not be active when it appears (the Render window
        // has just closed, Reveal in Finder brings Finder forward): until it is, a key would reach whatever had focus
        // before (a track's S button takes Return and Space), so the card takes the focus as soon as it can.
        startTimerHz(10);
    }
    ~RenderStatusView() override { stopTimer(); }
    // D150: the rows render together, in one pass (an instrument and its outputs), under this heading.
    void setTogether(const juce::String& text) { together = text; }
    void timerCallback() override
    {
        if (isShowing() && !hasKeyboardFocus(true))
            if (auto* peer = getPeer(); peer != nullptr && peer->isFocused()) grabKeyboardFocus();
    }
    void setProgress(const ProjectSession::RenderProgress& p)
    {
        progress = p;
        repaint();
    }
    // The summary: the card keeps the window until Done (or Return, Escape).
    void showSummary(const ProjectSession::RenderOutcome& o, const juce::String& formatLine, std::function<void()> onReveal, std::function<void()> onDone)
    {
        outcome = o;
        format = formatLine;
        summary = true;
        cancel.setVisible(false);
        reveal.setVisible(!o.files.empty());
        done.setVisible(true);
        reveal.onClick = std::move(onReveal);
        done.onClick = std::move(onDone);
        resized();
        repaint();
        if (isShowing()) grabKeyboardFocus();
    }
    juce::Rectangle<int> card() const
    {
        const int rows = summary ? 1 + std::min(4, outcome.warnings.size()) : 4;
        return getLocalBounds().withSizeKeepingCentre(440, 16 + 14 + 8 + 20 + 10 + 4 + 10 + rows * 22 + 10 + 22 + (summary ? 0 : 6 + 14) + 16);
    }
    void resized() override
    {
        auto c = card().reduced(20, 16);
        auto buttons = summary ? c.removeFromBottom(22) : c.removeFromBottom(22 + 6 + 14).removeFromTop(22);
        if (summary)
        {
            done.setBounds(buttons.removeFromRight(90));
            buttons.removeFromRight(8);
            reveal.setBounds(buttons.removeFromRight(130));
        }
        else cancel.setBounds(buttons.removeFromRight(80));
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colours::black.withAlpha(0.35f));
        const auto frame = card();
        g.setColour(palette::surface);
        g.fillRoundedRectangle(frame.toFloat(), 8.0f);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(frame.toFloat().reduced(0.5f), 8.0f, 1.0f);
        auto area = frame.reduced(20, 16);
        g.setFont(style::font(style::metrics::small));
        g.setColour(palette::secondary);
        const auto tag = summary ? juce::String("SUMMARY") : progress.preparing ? juce::String("PREPARING") : tagText;
        g.drawText(tag, area.removeFromTop(14), juce::Justification::centredLeft, false);
        area.removeFromTop(8);
        auto heading = area.removeFromTop(20);
        g.setColour(palette::text);
        g.setFont(style::font().boldened());
        if (summary)
        {
            const auto n = static_cast<int>(outcome.files.size());
            g.drawText(juce::String(n) + (n == 1 ? " file rendered" : " files rendered"), heading, juce::Justification::centredLeft, false);
            g.setFont(style::font(11.0f));
            g.setColour(palette::secondary);
            g.drawText(duration(outcome.seconds) + juce::String::fromUTF8(" \xc2\xb7 ") + juce::File::descriptionOfSizeInBytes(outcome.bytes), heading, juce::Justification::centredRight, false);
            area.removeFromTop(10 + 4 + 10);
            g.setFont(style::font());
            g.setColour(palette::text);
            g.drawText(format, area.removeFromTop(22), juce::Justification::centredLeft, true);
            for (int i = 0; i < std::min(4, outcome.warnings.size()); ++i)
            {
                g.setColour(palette::danger);
                g.drawText("!  " + outcome.warnings[i], area.removeFromTop(22), juce::Justification::centredLeft, true);
            }
            return;
        }
        if (progress.preparing)
            g.drawText(juce::String::fromUTF8("Preparing audio\xe2\x80\xa6"), heading, juce::Justification::centredLeft, false);
        else
        {
            g.drawText(together.isNotEmpty() ? verb + " " + together : (progress.finishing ? juce::String("Finishing ") : verb + " ") + juce::String(progress.file + 1) + " of " + juce::String(plan.size()),
                       heading, juce::Justification::centredLeft, false);
            const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
            if (progress.total > 0.02f)
            {
                g.setFont(style::font(11.0f));
                g.setColour(palette::secondary);
                g.drawText("about " + duration(elapsed * (1.0 - progress.total) / progress.total) + " left", heading, juce::Justification::centredRight, false);
            }
        }
        area.removeFromTop(10);
        bar(g, area.removeFromTop(4), progress.preparing ? 0.0f : progress.total, progress.preparing ? style::colours::controlEdge : palette::content);
        area.removeFromTop(10);
        if (together.isNotEmpty())
        {
            const auto fraction = progress.preparing ? 0.0f : juce::jlimit(0.0f, 1.0f, progress.fileProgress);
            for (int i = 0; i < std::min(4, plan.size()); ++i)
            {
                auto row = area.removeFromTop(22);
                const bool rest = i == 3 && plan.size() > 4; // the last row stands for the ones that do not fit
                g.setFont(style::font());
                g.setColour(palette::text);
                g.drawText(rest ? "and " + juce::String(plan.size() - 3) + " more" : plan[i], row.removeFromLeft(110).withTrimmedRight(8), juce::Justification::centredLeft, true);
                g.setFont(style::font(11.0f));
                g.setColour(palette::secondary);
                g.drawText(juce::String(juce::roundToInt(fraction * 100.0f)) + " %", row.removeFromRight(48), juce::Justification::centredRight, false);
                bar(g, row.withSizeKeepingCentre(row.getWidth(), 4), fraction, palette::content);
            }
        }
        // The files around the current one: two done, the current one, one waiting.
        const int current = progress.preparing ? -1 : progress.file;
        const int from = std::max(0, std::min(current - 2, plan.size() - 4));
        if (together.isEmpty()) for (int i = from; i < std::min(from + 4, plan.size()); ++i)
        {
            auto row = area.removeFromTop(22);
            const bool isDone = i < current, isCurrent = i == current;
            g.setFont(style::font());
            g.setColour(isDone ? palette::accent : isCurrent ? palette::secondary : palette::disabled);
            g.drawText(isDone ? juce::String::fromUTF8("\xe2\x9c\x93") : isCurrent ? juce::String::fromUTF8("\xe2\x80\xba") : juce::String::fromUTF8("\xc2\xb7"),
                       row.removeFromLeft(16), juce::Justification::centredLeft, false);
            auto status = row.removeFromRight(90);
            g.setColour(isCurrent || isDone ? palette::text : palette::disabled);
            g.drawText(plan[i], row.withTrimmedRight(8), juce::Justification::centredLeft, true);
            if (isCurrent) bar(g, status.withSizeKeepingCentre(90, 4), progress.fileProgress, palette::content);
            else
            {
                g.setFont(style::font(11.0f));
                g.setColour(palette::secondary);
                g.drawText(isDone ? "done" : "waiting", status, juce::Justification::centredRight, false);
            }
        }
        g.setFont(style::font(11.0f));
        g.setColour(palette::secondary);
        g.drawText(caption, frame.reduced(20, 16).removeFromBottom(14),
                   juce::Justification::centredLeft, true);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (summary)
        {
            if ((key == juce::KeyPress::returnKey || key == juce::KeyPress::escapeKey) && done.onClick) done.onClick();
            return true;
        }
        if (key == juce::KeyPress::escapeKey) cancelled = true;
        return true; // the window takes no other key while rendering
    }
    bool cancelled = false;

private:
    static juce::String duration(double seconds)
    {
        const auto s = juce::roundToInt(std::max(0.0, seconds));
        return s >= 60 ? juce::String(s / 60) + " min " + juce::String(s % 60) + " s" : juce::String(s) + " s";
    }
    static void bar(juce::Graphics& g, juce::Rectangle<int> area, float fraction, juce::Colour fill)
    {
        const auto groove = area.toFloat();
        g.setColour(palette::field);
        g.fillRoundedRectangle(groove, 2.0f);
        g.setColour(fill);
        g.fillRoundedRectangle(groove.withWidth(groove.getWidth() * juce::jlimit(0.0f, 1.0f, fraction)), 2.0f);
    }
    static juce::StringArray namesOf(const std::vector<ProjectSession::RenderFile>& files)
    {
        juce::StringArray names;
        for (const auto& f : files) names.add(f.file.getFileName());
        return names;
    }
    juce::StringArray plan; // one row per file (or per track of a freeze)
    juce::String tagText, verb, caption, together;
    bool summary = false;
    ProjectSession::RenderProgress progress;
    ProjectSession::RenderOutcome outcome;
    juce::String format;
    juce::TextButton cancel, reveal, done;
    double started = 0;
};
}

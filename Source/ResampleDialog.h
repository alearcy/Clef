#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>

// D127 board 3: Resample. One stem per track or their sum, offline or in real time; the tap point, range and tail are
// shown. Resample hands the choices to the owner. Message thread only.
namespace composer
{
class ResampleDialog final : public juce::Component
{
public:
    static constexpr int width = 360, height = 326;
    ResampleDialog(const ProjectSession::ResamplePlan& shown, ProjectSession::ResampleSettings last) : plan(shown), settings(last)
    {
        const auto count = static_cast<int>(plan.tracks.size());
        setUp(stems, "One stem per track (" + juce::String(count) + (count == 1 ? " new track)" : " new tracks)"), 1, !settings.sum);
        setUp(sum, "Sum to one track", 1, settings.sum);
        setUp(offline, "Offline (faster than real time)", 2, !settings.online);
        setUp(online, "Online (real time, records live plugins and hardware)", 2, settings.online);
        cancel.setButtonText("Cancel");
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        resample.setButtonText(juce::String::fromUTF8("Resample \xe2\x86\xa9"));
        resample.setColour(juce::TextButton::buttonColourId, palette::content);
        resample.onClick = [this] { if (onResample) onResample(chosen()); };
        for (auto* child : std::initializer_list<juce::Component*> { &cancel, &resample }) addAndMakeVisible(child);
        setWantsKeyboardFocus(true);
        setSize(width, height);
    }
    std::function<void(const ProjectSession::ResampleSettings&)> onResample;
    std::function<void()> onCancel;
    juce::ToggleButton& sumButton() { return sum; }
    juce::ToggleButton& onlineButton() { return online; }
    ProjectSession::ResampleSettings chosen() const
    {
        auto result = settings;
        result.sum = sum.getToggleState();
        result.online = online.getToggleState();
        return result;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.setColour(palette::text);
        g.drawText("Resample", pad, pad, width - 2 * pad, row, juce::Justification::centredLeft, false);
        const std::array<std::pair<juce::String, juce::String>, 3> fields { {
            { "Tap point", "Post fader" },
            { "Range", (plan.loop ? "Loop" : "First to last part") + juce::String(" (bar ") + juce::String(plan.startBar)
                           + juce::String::fromUTF8(" \xe2\x80\x93 ") + juce::String(plan.endBar) + ")" },
            { "Tail", juce::String(settings.tailSeconds) + " s" } } };
        int y = fieldsTop;
        g.setFont(style::font());
        for (const auto& [label, value] : fields)
        {
            g.setColour(palette::secondary);
            g.drawText(label, pad, y, 84, row, juce::Justification::centredLeft, false);
            const juce::Rectangle<int> field(pad + 90, y, width - 2 * pad - 90, row);
            g.setColour(palette::field);
            g.fillRoundedRectangle(field.toFloat(), 2.0f);
            g.setColour(palette::text);
            g.drawText(value, field.reduced(8, 0), juce::Justification::centredLeft, true);
            y += row + 6;
        }
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText("Source tracks are left unchanged. Undo removes the new tracks.", pad, y + 4, width - 2 * pad, 18,
                   juce::Justification::centredLeft, false);
    }
    void resized() override
    {
        int y = pad + row + 8;
        for (auto* choice : { &stems, &sum }) { choice->setBounds(pad, y, width - 2 * pad, row); y += row; }
        y += 8;
        for (auto* choice : { &offline, &online }) { choice->setBounds(pad, y, width - 2 * pad, row); y += row; }
        const int bottom = getHeight() - pad - row;
        resample.setBounds(width - pad - 108, bottom, 108, row);
        cancel.setBounds(resample.getX() - 6 - 72, bottom, 72, row);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { cancel.triggerClick(); return true; }
        if (key == juce::KeyPress::returnKey) { resample.triggerClick(); return true; }
        return false;
    }

private:
    static constexpr int pad = 16, row = 24, fieldsTop = pad + 5 * row + 26;
    void setUp(juce::ToggleButton& button, const juce::String& text, int group, bool on)
    {
        button.setButtonText(text);
        button.setRadioGroupId(group);
        button.setToggleState(on, juce::dontSendNotification);
        addAndMakeVisible(button);
    }
    ProjectSession::ResamplePlan plan;
    ProjectSession::ResampleSettings settings;
    juce::ToggleButton stems, sum, offline, online;
    juce::TextButton cancel, resample;
};
}

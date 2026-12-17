#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>

// D127 board 3: Resample. One stem per track or their sum, offline or in real time, with the tap point, range and tail.
// Resample hands the choices to the owner. Message thread only.
namespace composer
{
class ResampleDialog final : public juce::Component
{
public:
    static constexpr int width = 360, height = 326;
    using Range = renderExport::RangeKind;
    ResampleDialog(const ProjectSession::ResamplePlan& shown, ProjectSession::ResampleSettings last) : plan(shown), settings(last)
    {
        const auto count = static_cast<int>(plan.tracks.size());
        setUp(stems, "One stem per track (" + juce::String(count) + (count == 1 ? " new track)" : " new tracks)"), 1, !settings.sum);
        setUp(sum, "Sum to one track", 1, settings.sum);
        setUp(offline, "Offline (faster than real time)", 2, !settings.online);
        setUp(online, "Online (real time, records live plugins and hardware)", 2, settings.online);
        tap.addItem("Post fader", 1);
        tap.addItem("Pre fader", 2);
        tap.setSelectedId(settings.preFader ? 2 : 1, juce::dontSendNotification);
        tap.setTitle("Tap point");
        for (const auto& choice : plan.choices) range.addItem(choice.label, static_cast<int>(choice.range) + 1);
        range.setSelectedId(static_cast<int>(plan.range) + 1, juce::dontSendNotification);
        range.setTitle("Range");
        tail.setSliderStyle(juce::Slider::LinearHorizontal);
        tail.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, row);
        tail.setRange(0.0, renderExport::maximumTail, 0.1);
        tail.setSkewFactorFromMidPoint(5.0);
        tail.textFromValueFunction = [](double v) { return v <= 0.0 ? juce::String("None") : juce::String(v, 1) + " s"; };
        tail.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("0123456789.").getDoubleValue(); };
        tail.setValue(settings.tailSeconds, juce::dontSendNotification);
        tail.updateText();
        tail.setTitle("Tail");
        for (auto* child : std::initializer_list<juce::Component*> { &tap, &range, &tail }) addAndMakeVisible(child);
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
    juce::ComboBox& tapBox() { return tap; }
    juce::ComboBox& rangeBox() { return range; }
    juce::Slider& tailSlider() { return tail; }
    ProjectSession::ResampleSettings chosen() const
    {
        auto result = settings;
        result.sum = sum.getToggleState();
        result.online = online.getToggleState();
        result.preFader = tap.getSelectedId() == 2;
        // An untouched range stays unset, so it keeps following the loop.
        if (range.getSelectedId() != static_cast<int>(plan.range) + 1 || settings.range) result.range = static_cast<Range>(range.getSelectedId() - 1);
        result.tailSeconds = tail.getValue();
        return result;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.setColour(palette::text);
        g.drawText("Resample", pad, pad, width - 2 * pad, row, juce::Justification::centredLeft, false);
        int y = fieldsTop;
        g.setFont(style::font());
        for (const auto* label : { "Tap point", "Range", "Tail" })
        {
            g.setColour(palette::secondary);
            g.drawText(label, pad, y, 84, row, juce::Justification::centredLeft, false);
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
        y = fieldsTop;
        for (auto* field : std::initializer_list<juce::Component*> { &tap, &range, &tail })
        {
            field->setBounds(pad + 90, y, width - 2 * pad - 90, row);
            y += row + 6;
        }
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
    juce::ComboBox tap, range;
    juce::Slider tail;
    juce::TextButton cancel, resample;
};
}

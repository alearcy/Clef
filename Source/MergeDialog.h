#pragma once
#include "ProjectSession.h"
#include "ComposerTheme.h"
#include <ComposerStyle.h>

// D127 board 1: Merge to stereo. L and R name the sources, Swap L / R exchanges them; a warning shows when the parts
// do not line up. Merge hands the choice to the owner. Message thread only.
namespace composer
{
class MergeDialog final : public juce::Component
{
public:
    static constexpr int width = 320;
    MergeDialog(const ProjectSession::MergePlan& shown, bool swapped) : plan(shown)
    {
        swap.setButtonText("Swap L / R");
        swap.setToggleState(swapped, juce::dontSendNotification);
        swap.onClick = [this] { repaint(); };
        cancel.setButtonText("Cancel");
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        merge.setButtonText(juce::String::fromUTF8("Merge \xe2\x86\xa9"));
        merge.setColour(juce::TextButton::buttonColourId, palette::content);
        merge.onClick = [this] { if (onMerge) onMerge(swap.getToggleState()); };
        for (auto* child : std::initializer_list<juce::Component*> { &swap, &cancel, &merge }) addAndMakeVisible(child);
        setWantsKeyboardFocus(true);
        setSize(width, plan.aligned ? 190 : 212);
    }
    std::function<void(bool swap)> onMerge;
    std::function<void()> onCancel;
    juce::ToggleButton& swapButton() { return swap; }
    juce::TextButton& mergeButton() { return merge; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.setColour(palette::text);
        g.drawText("Merge to stereo", pad, pad, width - 2 * pad, row, juce::Justification::centredLeft, false);
        const bool swapped = swap.getToggleState();
        for (int side = 0; side < 2; ++side)
        {
            const int y = pad + row + 8 + side * (row + 6);
            g.setFont(style::font().boldened());
            g.setColour(palette::secondary);
            g.drawText(side == 0 ? "L" : "R", pad, y, 24, row, juce::Justification::centredLeft, false);
            const juce::Rectangle<int> field(pad + 28, y, width - 2 * pad - 28, row);
            g.setColour(palette::field);
            g.fillRoundedRectangle(field.toFloat(), 2.0f);
            g.setFont(style::font());
            g.setColour(palette::text);
            g.drawText((side == 0) != swapped ? plan.upperName : plan.lowerName, field.reduced(8, 0), juce::Justification::centredLeft, true);
        }
        int y = swap.getBottom() + 4;
        g.setFont(style::font(11.0f));
        if (!plan.aligned)
        {
            g.setColour(palette::danger);
            g.drawText("Clips do not line up on both tracks.", pad, y, width - 2 * pad, 18, juce::Justification::centredLeft, false);
            y += 22;
        }
        g.setColour(palette::secondary);
        g.drawText("Originals are kept and muted.", pad, y, width - 2 * pad, 18, juce::Justification::centredLeft, false);
    }
    void resized() override
    {
        swap.setBounds(pad, pad + 3 * row + 18, width - 2 * pad, row);
        const int y = getHeight() - pad - row;
        merge.setBounds(width - pad - 96, y, 96, row);
        cancel.setBounds(merge.getX() - 6 - 72, y, 72, row);
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { cancel.triggerClick(); return true; }
        if (key == juce::KeyPress::returnKey) { merge.triggerClick(); return true; }
        return false;
    }

private:
    static constexpr int pad = 16, row = 24;
    ProjectSession::MergePlan plan;
    juce::ToggleButton swap;
    juce::TextButton cancel, merge;
};
}

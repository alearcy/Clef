#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include <ComposerStyle.h>
#include <functional>

namespace composer
{
// D05 board 2: the call-out that hangs from the first pending part while a long import or relink runs.
// A solid panel box with a divider edge: the bold title, one 22-pixel row per file (name, and its state
// in secondary), a recessed groove with the accent fill under the file being written, and Cancel.
class ImportProgressView final : public juce::Component
{
public:
    ImportProgressView()
    {
        setTitle("Audio import");
        setWantsKeyboardFocus(true);
        cancel.setButtonText("Cancel import");
        cancel.setWantsKeyboardFocus(false);
        cancel.onClick = [this] { if (onCancel) onCancel(); };
        addChildComponent(cancel);
    }
    std::function<void()> onCancel;
    static constexpr int width = 380, arrow = 9;
    // A short import (under about half a second) shows no call-out; the checks set it to 0.
    static inline double showAfterMs = 500.0;
    // Where the arrow meets the box's top edge, from its left.
    float arrowX = 40.0f;
    void show(const ProjectSession::PendingImport& pending)
    {
        state = pending;
        cancel.setButtonText(pending.relink ? "Cancel relink" : "Cancel import");
        setSize(width, preferredHeight());
        repaint();
    }
    int preferredHeight() const
    {
        int rows = 0;
        for (const auto& item : state.items) rows += 22 + (running(item) ? 10 : 0);
        return arrow + 16 + 18 + 8 + rows + 8 + 24 + 16;
    }
    static bool running(const ProjectSession::PendingImport::Item& item)
    {
        using Stage = audioMedia::ImportJob::Stage;
        return item.stage == Stage::copying || item.stage == Stage::converting;
    }
    static juce::String stageText(const ProjectSession::PendingImport::Item& item)
    {
        using Stage = audioMedia::ImportJob::Stage;
        const auto percent = juce::String(juce::roundToInt(item.progress * 100.0f)) + " %";
        switch (item.stage)
        {
            case Stage::waiting: return "Waiting";
            case Stage::copying: return juce::String::fromUTF8("Copying · ") + percent;
            case Stage::converting: return juce::String::fromUTF8("Converting to WAV · ") + percent;
            case Stage::done: return "Copied";
            case Stage::failed: return "Not imported";
        }
        return {};
    }
    void paint(juce::Graphics& g) override
    {
        const auto frame = getLocalBounds().withTrimmedTop(arrow).toFloat().reduced(0.5f);
        g.setColour(palette::surface);
        g.fillRect(frame);
        // The arrow points up at the pending part, as the call-out's own edge.
        juce::Path tip;
        const float x = juce::jlimit(12.0f, static_cast<float>(getWidth()) - 12.0f, arrowX);
        tip.addTriangle(x - 8, frame.getY() + 0.5f, x, 0.5f, x + 8, frame.getY() + 0.5f);
        g.fillPath(tip);
        g.setColour(palette::divider);
        g.drawRect(frame, 1.0f);
        g.drawLine(x - 8, frame.getY(), x, 0.5f, 1.0f);
        g.drawLine(x, 0.5f, x + 8, frame.getY(), 1.0f);
        g.setColour(palette::surface);
        g.drawLine(x - 7, frame.getY() + 0.5f, x + 7, frame.getY() + 0.5f, 1.5f);
        auto area = getLocalBounds().withTrimmedTop(arrow).reduced(16);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::body).boldened());
        const auto count = static_cast<int>(state.items.size());
        g.drawText((state.relink ? "Relinking " : "Importing ") + juce::String(count) + (count == 1 ? " file" : " files"),
                   area.removeFromTop(18), juce::Justification::centredLeft, true);
        area.removeFromTop(8);
        for (const auto& item : state.items)
        {
            auto row = area.removeFromTop(22);
            g.setFont(style::font(11.0f));
            g.setColour(palette::secondary);
            const auto text = stageText(item);
            const int textWidth = juce::roundToInt(juce::TextLayout::getStringWidth(style::font(11.0f), text)) + 6;
            g.drawText(text, row.removeFromRight(textWidth), juce::Justification::centredRight, false);
            g.setColour(palette::text);
            g.setFont(style::font(12.0f));
            g.drawText(item.name, row, juce::Justification::centredLeft, true);
            if (running(item))
            {
                const auto groove = area.removeFromTop(10).removeFromTop(6).toFloat();
                g.setColour(palette::field);
                g.fillRoundedRectangle(groove, 2.0f);
                g.setColour(palette::divider);
                g.drawRoundedRectangle(groove.reduced(0.5f), 2.0f, 1.0f);
                g.setColour(palette::accent);
                g.fillRoundedRectangle(groove.reduced(1.0f).withWidth(std::max(0.0f, (groove.getWidth() - 2.0f) * item.progress)), 1.5f);
            }
        }
    }
    void resized() override
    {
        auto buttons = getLocalBounds().withTrimmedTop(arrow).reduced(16).removeFromBottom(24);
        cancel.setBounds(buttons.removeFromRight(120));
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
        return false;
    }
    // Hidden with its call-out: a hidden view's button is never found among the timeline's live controls.
    void visibilityChanged() override { cancel.setVisible(isVisible()); }
    const ProjectSession::PendingImport& shown() const { return state; }
    juce::TextButton& cancelButton() { return cancel; }

private:
    ProjectSession::PendingImport state;
    juce::TextButton cancel;
};

// D05 board 2: shown once after an import that refused some files: the warning glyph and "N files were not
// imported", how many did import, then File (danger) and Reason (secondary) rows, and the primary OK.
class RefusedFilesView final : public juce::Component
{
public:
    RefusedFilesView(std::vector<std::pair<juce::String, juce::String>> files, int importedCount, std::function<void()> close)
        : refused(std::move(files)), imported(importedCount), dismiss(std::move(close))
    {
        setTitle("Files not imported");
        ok.setButtonText(juce::String::fromUTF8("OK ↩"));
        ok.setColour(juce::TextButton::buttonColourId, palette::content);
        ok.onClick = [this] { if (dismiss) dismiss(); };
        addAndMakeVisible(ok);
        setSize(480, 16 + 24 + 6 + 18 + 10 + 18 + static_cast<int>(refused.size()) * 22 + 12 + 24 + 16);
    }
    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().reduced(16);
        auto title = area.removeFromTop(24);
        style::drawIcon(g, style::Icon::warning, title.removeFromLeft(16).withSizeKeepingCentre(16, 16).toFloat(), palette::danger);
        title.removeFromLeft(8);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::body).boldened());
        const auto count = static_cast<int>(refused.size());
        g.drawText(juce::String(count) + (count == 1 ? " file was not imported" : " files were not imported"), title, juce::Justification::centredLeft, true);
        area.removeFromTop(6);
        g.setColour(palette::secondary);
        g.setFont(style::font(11.0f));
        g.drawText(imported == 0 ? juce::String("Nothing was imported.")
                   : imported == 1 ? juce::String("The other file is in the arrangement.")
                   : "The other " + juce::String(imported) + " files are in the arrangement.",
                   area.removeFromTop(18), juce::Justification::centredLeft, true);
        area.removeFromTop(10);
        auto heads = area.removeFromTop(18);
        g.drawText("FILE", heads.removeFromLeft(180), juce::Justification::centredLeft, false);
        heads.removeFromLeft(12);
        g.drawText("REASON", heads, juce::Justification::centredLeft, false);
        for (const auto& [name, reason] : refused)
        {
            auto row = area.removeFromTop(22);
            g.setFont(style::font(12.0f));
            g.setColour(palette::danger);
            g.drawText(name, row.removeFromLeft(180), juce::Justification::centredLeft, true);
            row.removeFromLeft(12);
            g.setColour(palette::secondary);
            g.setFont(style::font(11.0f));
            g.drawText(reason, row, juce::Justification::centredLeft, true);
        }
    }
    void resized() override { ok.setBounds(getLocalBounds().reduced(16).removeFromBottom(24).removeFromRight(80)); }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey || key == juce::KeyPress::escapeKey) { if (dismiss) dismiss(); return true; }
        return false;
    }
    const std::vector<std::pair<juce::String, juce::String>>& listed() const { return refused; }

private:
    std::vector<std::pair<juce::String, juce::String>> refused;
    int imported = 0;
    std::function<void()> dismiss;
    juce::TextButton ok;
};

// D05 refinement, board 4: the waveform zoom call-out, hung from the glyph in the arrangement's scroll-bar
// corner. The bold title "Waveform", a vertical kit fader from ×1 to ×16 on a log scale (each doubling has the
// same travel) with its ×1 … ×16 marks, and the readout. The drawing follows the fader live; double-click or
// Option-click resets to ×1. It is a drawing scale, never a gain.
class WaveformZoomView final : public juce::Component
{
public:
    static constexpr int width = 112, height = 236;
    explicit WaveformZoomView(double initial)
    {
        setTitle("Waveform zoom");
        fader.setSliderStyle(juce::Slider::LinearVertical);
        fader.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        fader.setRange(0.0, std::log2(ProjectSession::maxWaveformZoom), 0.0);
        fader.setDoubleClickReturnValue(true, 0.0, juce::ModifierKeys::altModifier);
        fader.setValue(std::log2(initial), juce::dontSendNotification);
        fader.setTitle("Waveform zoom");
        fader.setDescription(juce::String::fromUTF8("Draws every audio part's waveform from ×1 to ×16; the sound is unchanged. "
                                                    "Double-click or Option-click resets to ×1."));
        fader.onValueChange = [this]
        {
            repaint();
            if (onChange) onChange(factor());
        };
        addAndMakeVisible(fader);
        setSize(width, height);
    }
    std::function<void(double)> onChange;
    double factor() const { return std::pow(2.0, fader.getValue()); }
    void setFactor(double value) { fader.setValue(std::log2(value), juce::dontSendNotification); repaint(); }
    juce::Slider& slider() { return fader; }
    // "×4", "×2.5": at most one decimal, none when whole.
    static juce::String text(double value)
    {
        const auto tenth = std::round(value * 10.0) / 10.0;
        return juce::String::fromUTF8("×") + (std::abs(tenth - std::round(tenth)) < 1.0e-9 ? juce::String(juce::roundToInt(tenth)) : juce::String(tenth, 1));
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::text);
        g.setFont(style::font().boldened());
        g.drawText("Waveform", getLocalBounds().reduced(12, 10).removeFromTop(16), juce::Justification::centredLeft, false);
        g.setColour(palette::secondary);
        g.setFont(style::font(12.0f));
        for (int power = 0; power <= 4; ++power)
        {
            const auto y = fader.getY() + static_cast<int>(fader.getPositionOfValue(power));
            g.drawText(text(std::pow(2.0, power)), fader.getRight() + 2, y - 8, 30, 16, juce::Justification::centredLeft, false);
        }
        g.setColour(palette::text);
        g.setFont(style::font());
        g.drawText(text(factor()), getLocalBounds().reduced(12, 10).removeFromBottom(16), juce::Justification::centred, false);
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(12, 10);
        area.removeFromTop(16 + 8);
        area.removeFromBottom(16 + 8);
        fader.setBounds(area.withSizeKeepingCentre(40, area.getHeight()).translated(-8, 0));
    }

private:
    juce::Slider fader;
};
}

#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <functional>
#include "RecordingLatencyViews.h"

namespace composer
{
// Keep JUCE device/rate/buffer and native per-channel tick lists. A viewport
// prevents their intrinsic height from clipping controls on smaller windows.
class AudioSettingsPanel final : public juce::Component, private juce::KeyListener
{
public:
    explicit AudioSettingsPanel(std::unique_ptr<juce::AudioDeviceSelectorComponent> selector)
    {
        addAndMakeVisible(viewport);
        // D137: the recording-latency table scrolls with the device selector, under it.
        column.selector = std::move(selector);
        if (column.selector != nullptr)
        {
            column.addAndMakeVisible(*column.selector);
            column.selector->addComponentListener(&column);
        }
        column.addAndMakeVisible(latencyTable);
        viewport.setViewedComponent(&column, false);
        viewport.setScrollBarsShown(true, false);
        for (auto* button : {&allInputs, &allOutputs}) addAndMakeVisible(button);
        allInputs.setTitle("Select All Audio Inputs"); allOutputs.setTitle("Select All Audio Outputs");
        allInputs.onClick = [this] { if (onSelectAll) onSelectAll(true); };
        allOutputs.onClick = [this] { if (onSelectAll) onSelectAll(false); };
        addAndMakeVisible(guidance); addAndMakeVisible(feedback);
        // D30: the metronome click level is an application setting, so it sits beside the
        // device setup instead of inside the document.
        addAndMakeVisible(metronomeLabel); addAndMakeVisible(metronome);
        metronomeLabel.setText("Metronome click level", juce::dontSendNotification);
        metronomeLabel.setJustificationType(juce::Justification::centredLeft);
        metronome.setSliderStyle(juce::Slider::LinearHorizontal);
        metronome.setTextBoxStyle(juce::Slider::TextBoxRight, false, 72, 22);
        metronome.setRange(metronomeMinimumDb, 0.0, 0.5);
        metronome.setTextValueSuffix(" dB");
        metronome.setTitle("Metronome click level");
        metronome.setTooltip("Level of the transport metronome. The click is mixed after the master "
            "fader, so the mix never changes it; this range is the quietest to the loudest click "
            "the engine renders. Double-click or Option-click returns it to -6 dB.");
        metronome.onValueChange = [this] { if (onMetronomeLevel) onMetronomeLevel(metronome.getValue()); };
        // Double-click and Option-click restore the composer's default level, as the faders do.
        metronome.setDoubleClickReturnValue(true, metronomeDefaultDb, juce::ModifierKeys::altModifier);
        guidance.setText("Tick input/output channels to enable them. Each channel list scrolls independently.", juce::dontSendNotification);
        guidance.setJustificationType(juce::Justification::centredLeft);
        feedback.setJustificationType(juce::Justification::centredLeft);
        feedback.setText("Channel enablement does not enable track monitoring.", juce::dontSendNotification);
        for (auto* component : std::initializer_list<juce::Component*> { &latencyModeLabel, &manualMode,
                &automaticMode, &latencyToggle, &latencyBufferLabel, &latencyBuffer, &latencyStatus })
            addAndMakeVisible(component);
        latencyModeLabel.setText("Low latency", juce::dontSendNotification);
        latencyBufferLabel.setText("Low-latency buffer", juce::dontSendNotification);
        manualMode.setTitle("Manual low-latency activation");
        automaticMode.setTitle("Low latency while recording");
        latencyToggle.setTitle("Toggle low latency");
        latencyBuffer.setTitle("Low-latency buffer size");
        latencyBuffer.setTooltip("Supported device buffers. A smaller buffer can underrun; plugins and PDC remain active.");
        latencyStatus.setTitle("Low-latency status");
        latencyStatus.setJustificationType(juce::Justification::centredLeft);
        manualMode.onClick = [this] { if (onLatencyMode) onLatencyMode(false); };
        automaticMode.onClick = [this] { if (onLatencyMode) onLatencyMode(true); };
        latencyToggle.onClick = [this] { if (onLatencyToggle) onLatencyToggle(); };
        latencyBuffer.onChange = [this] { if (onLatencyBuffer) onLatencyBuffer(latencyBuffer.getSelectedId()); };
        addKeyListener(this);
        setSize(720, 720);
    }
    void paint(juce::Graphics& g) override { g.fillAll(findColour(juce::ResizableWindow::backgroundColourId)); }
    // Tracktion clamps its click gain to 0.2..1.0, i.e. -14 dB..0 dB; mirrors
    // ProjectSession::metronomeMinimumDb.
    static constexpr double metronomeMinimumDb = -14.0;
    // Mirrors ProjectSession::metronomeDefaultDb; the host re-applies it from the session.
    static constexpr double metronomeDefaultDb = -6.0;
    void setMetronomeResetValue(double db)
    {
        metronome.setDoubleClickReturnValue(true, db, juce::ModifierKeys::altModifier);
    }
    void setMetronomeLevel(double db) { metronome.setValue(db, juce::dontSendNotification); }
    double metronomeLevel() const { return metronome.getValue(); }
    void setLatencyState(bool automatic, bool active, bool recording, const juce::Array<int>& sizes,
                         int preferred, const juce::String& status)
    {
        manualMode.setToggleState(!automatic, juce::dontSendNotification);
        automaticMode.setToggleState(automatic, juce::dontSendNotification);
        manualMode.setEnabled(!recording); automaticMode.setEnabled(!recording);
        latencyToggle.setButtonText(active ? "Turn off" : "Turn on");
        latencyToggle.setEnabled(!automatic && !recording && !sizes.isEmpty());
        juce::StringArray items;
        for (auto size : sizes) items.add(juce::String(size));
        if (items.joinIntoString(",") != bufferItems)
        {
            bufferItems = items.joinIntoString(",");
            latencyBuffer.clear(juce::dontSendNotification);
            for (auto size : sizes) latencyBuffer.addItem(juce::String(size) + " samples", size);
        }
        latencyBuffer.setSelectedId(sizes.contains(preferred) ? preferred : 0, juce::dontSendNotification);
        latencyBuffer.setTextWhenNothingSelected(sizes.isEmpty() ? "No audio device" : "Choose a supported size");
        latencyBuffer.setEnabled(!recording && !sizes.isEmpty());
        latencyStatus.setText(status, juce::dontSendNotification);
        latencyStatus.setTooltip(status);
    }
    void setLatencyHints(const juce::String& manual, const juce::String& automatic,
                         const juce::String& toggle, const juce::String& buffer)
    {
        const auto key = [](const juce::String& k) { return k.isEmpty() ? k : " " + k; };
        manualMode.setTooltip("Manual activation" + key(manual));
        automaticMode.setTooltip("Follow the armed track" + key(automatic));
        latencyToggle.setTooltip("Toggle low latency" + key(toggle));
        latencyBuffer.setTooltip("Low-latency device buffer" + key(buffer) + ". Plugins and PDC remain active.");
    }
    void focusLatencyBuffer() { latencyBuffer.grabKeyboardFocus(); latencyBuffer.showPopup(); }
    void resized() override
    {
        auto area = getLocalBounds().reduced(12);
        guidance.setBounds(area.removeFromTop(38));
        auto buttons = area.removeFromTop(28);
        allInputs.setBounds(buttons.removeFromLeft((buttons.getWidth() - 8) / 2));
        buttons.removeFromLeft(8); allOutputs.setBounds(buttons);
        area.removeFromTop(8);
        feedback.setBounds(area.removeFromBottom(38));
        area.removeFromBottom(4);
        auto clickRow = area.removeFromBottom(26);
        metronomeLabel.setBounds(clickRow.removeFromLeft(180));
        metronome.setBounds(clickRow);
        area.removeFromBottom(8);
        auto statusRow = area.removeFromBottom(44);
        latencyStatus.setBounds(statusRow);
        auto bufferRow = area.removeFromBottom(26);
        latencyBufferLabel.setBounds(bufferRow.removeFromLeft(180));
        latencyBuffer.setBounds(bufferRow);
        area.removeFromBottom(6);
        auto modeRow = area.removeFromBottom(26);
        latencyModeLabel.setBounds(modeRow.removeFromLeft(100));
        manualMode.setBounds(modeRow.removeFromLeft(100));
        automaticMode.setBounds(modeRow.removeFromLeft(168));
        modeRow.removeFromLeft(8); latencyToggle.setBounds(modeRow);
        area.removeFromBottom(12);
        viewport.setBounds(area);
        column.layout(std::max(500, viewport.getMaximumVisibleWidth()));
    }
    void setHints(const juce::String& inputs, const juce::String& outputs)
    {
        const auto key = [](const juce::String& k) { return k.isEmpty() ? k : " (" + k + ")"; };
        allInputs.setTooltip("Select All Audio Inputs" + key(inputs) + ". Monitoring stays unchanged.");
        allOutputs.setTooltip("Select All Audio Outputs" + key(outputs) + ".");
    }
    void setFeedback(const juce::String& message) { feedback.setText(message, juce::dontSendNotification); }
    std::function<void(bool)> onLatencyMode;
    std::function<void()> onLatencyToggle;
    std::function<void(int)> onLatencyBuffer;
    std::function<void(bool)> onSelectAll;
    std::function<void(double)> onMetronomeLevel;
    std::function<bool(const juce::KeyPress&)> onCommandKey;
    juce::TextButton allInputs {"Select All Inputs"}, allOutputs {"Select All Outputs"};
    RecordingLatencyTable latencyTable; // D137
    void setRecordingLatency(RecordingLatencyTable::State state)
    {
        latencyTable.setState(std::move(state));
        column.layout(std::max(500, viewport.getMaximumVisibleWidth())); // the table's height follows its rows
    }
    juce::Viewport viewport;
    juce::Label metronomeLabel;
    juce::Slider metronome;
private:
    struct Column final : juce::Component, juce::ComponentListener
    {
        Column(RecordingLatencyTable& t) : table(t) {}
        ~Column() override { if (selector) selector->removeComponentListener(this); }
        void layout(int width)
        {
            if (!selector || width <= 0 || laying) return;
            const juce::ScopedValueSetter<bool> guard(laying, true);
            selector->setBounds(0, 0, width, selector->getHeight());
            table.setBounds(0, selector->getHeight() + 16, width, table.preferredHeight());
            setSize(width, table.getBottom() + 8);
        }
        void componentMovedOrResized(juce::Component&, bool, bool) override { layout(getWidth()); }
        std::unique_ptr<juce::Component> selector;
        RecordingLatencyTable& table;
        bool laying = false;
    };
    Column column { latencyTable };
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override { return onCommandKey && onCommandKey(key); }
    juce::Label guidance, feedback, latencyModeLabel, latencyBufferLabel, latencyStatus;
    juce::TextButton manualMode {"Manual"}, automaticMode {"While recording"}, latencyToggle {"Turn on"};
    juce::ComboBox latencyBuffer;
    juce::String bufferItems;
};
}

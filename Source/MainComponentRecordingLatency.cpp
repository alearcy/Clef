// D137: recording-latency corrections in Audio settings, and the calibration from a physical loopback.
#include "MainComponent.h"
#include "AudioSettingsPanel.h"
#include "EngineHost.h"
#include "RecordingLatencyViews.h"

namespace composer
{
using recordingLatencyView::rateText;
namespace
{
juce::AudioIODevice* currentDevice(const ProjectSession& session)
{
    return session.engineHost().engine->getDeviceManager().deviceManager.getCurrentAudioDevice();
}
}

bool MainComponent::canCalibrateRecordingLatency() const
{
    auto* device = currentDevice(session);
    return device != nullptr && device->isOpen() && !session.isRecording() && calibration == nullptr
        && !device->getActiveInputChannels().isZero() && !device->getActiveOutputChannels().isZero();
}

void MainComponent::refreshRecordingLatency()
{
    auto* panel = audioSettingsPanel();
    if (panel == nullptr) return;
    auto& corrections = session.engineHost().recordingLatency();
    RecordingLatencyTable::State state;
    state.device = corrections.deviceName();
    state.rate = corrections.sampleRate();
    state.uncalibrated = corrections.uncalibratedBuffer();
    state.canCalibrate = canCalibrateRecordingLatency();
    const int current = corrections.bufferSize();
    juce::String signature = state.device + "|" + juce::String(state.rate) + "|" + juce::String((int) state.uncalibrated) + juce::String((int) state.canCalibrate);
    if (state.device.isNotEmpty())
        for (int size : recordingLatency::rowSizes(session.availableBufferSizes(), current, session.lowLatencyBufferSize()))
        {
            RecordingLatencyTable::Row row { size, size == current, size == session.lowLatencyBufferSize() && size != current,
                                             corrections.table().get(state.device, state.rate, size) };
            signature << "|" << size << (row.inUse ? "u" : "") << (row.lowLatency ? "l" : "");
            if (row.correction) signature << ":" << row.correction->samples << (row.correction->measured ? "m" : "") << row.correction->date.toMilliseconds();
            state.rows.push_back(std::move(row));
        }
    panel->latencyTable.setHints(commands.shortcut(command::calibrateRecordingLatency), commands.shortcut(command::resetRecordingLatency));
    if (signature == recordingLatencyShown) return;
    recordingLatencyShown = signature;
    panel->setRecordingLatency(std::move(state));
}

juce::Result MainComponent::editRecordingLatency(int buffer, std::optional<int> samples)
{
    if (session.isRecording()) return juce::Result::fail("Stop recording before changing the recording latency.");
    auto& corrections = session.engineHost().recordingLatency();
    const auto device = corrections.deviceName();
    if (device.isEmpty()) return juce::Result::fail("No audio device is open.");
    if (samples && std::abs(*samples) > recordingLatency::manualLimit)
        return juce::Result::fail("Type whole samples between -2400 and 2400.");
    if (samples) corrections.table().set(device, corrections.sampleRate(), buffer, { *samples, false, juce::Time::getCurrentTime(), -1 });
    else corrections.table().clear(device, corrections.sampleRate(), buffer);
    corrections.apply();
    showStatus(samples ? "Recording latency at " + juce::String(buffer) + " samples: " + recordingLatencyView::signedSamples(*samples) + " samples"
                       : "Recording latency at " + juce::String(buffer) + " samples removed");
    refreshRecordingLatency();
    return juce::Result::ok();
}

void MainComponent::resetRecordingLatency()
{
    auto& corrections = session.engineHost().recordingLatency();
    const auto device = corrections.deviceName();
    const double rate = corrections.sampleRate();
    if (device.isEmpty() || !corrections.table().hasAny(device, rate)) { showStatus("There is no recording-latency correction to reset."); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Component* anchor = audioSettingsPanel() != nullptr ? static_cast<juce::Component*>(audioSettingsPanel()) : this;
    messageBox = style::Dialog::showScopedAsync(style::Dialog::Options().withTitle("Reset recording latency?")
        .withMessage("Remove every correction of " + device + " at " + rateText(rate) + "? Recordings then use the device's reported "
                     "latency, as before calibration. Existing clips are not moved.")
        .withAssociatedComponent(anchor).withButton("Reset", 1, true).withButton("Cancel", 0),
        [safe, device, rate](int result)
        {
            if (!safe || result != 1) return;
            auto& c = safe->session.engineHost().recordingLatency();
            c.table().reset(device, rate);
            c.apply();
            safe->showStatus("Recording latency reset for " + device + " at " + rateText(rate));
            safe->refreshRecordingLatency();
        });
}

void MainComponent::showLatencyCalibration()
{
    auto* device = currentDevice(session);
    if (!canCalibrateRecordingLatency() || device == nullptr)
    {
        showStatus("Calibration needs an open audio device with an enabled input and output, and no recording.", true);
        return;
    }
    session.stop();
    const auto outputs = recordingLatency::activeChannels(*device, false);
    const auto inputs = recordingLatency::activeChannels(*device, true);
    auto& properties = session.engineHost().engine->getPropertyStorage().getPropertiesFile();
    const auto deviceName = device->getName();
    const auto indexOf = [](const std::vector<std::pair<int, juce::String>>& list, int channel)
    {
        for (size_t i = 0; i < list.size(); ++i) if (list[i].first == channel) return (int) i;
        return 0;
    };
    // Defaults: the first enabled output and input 1, then the last choice for this device.
    const int output = indexOf(outputs, properties.getIntValue("recordingLatencyOutput|" + deviceName, outputs.front().first));
    const int input = indexOf(inputs, properties.getIntValue("recordingLatencyInput|" + deviceName, 0));
    juce::StringArray outputNames, inputNames;
    for (const auto& [channel, name] : outputs) outputNames.add(name);
    for (const auto& [channel, name] : inputs) inputNames.add(name);
    const auto buffers = recordingLatency::rowSizes(session.availableBufferSizes(), device->getCurrentBufferSizeSamples(), session.lowLatencyBufferSize());
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Component* anchor = audioSettingsPanel() != nullptr ? static_cast<juce::Component*>(audioSettingsPanel()) : this;
    calibrationDialog = style::Dialog::showScopedAsync(
        recordingLatencyView::setupOptions(outputNames, output, inputNames, input, device->getCurrentSampleRate(), buffers).withAssociatedComponent(anchor),
        [safe, outputs, inputs, buffers, deviceName](const style::Dialog::Answer& answer)
        {
            if (!safe || answer.result != 1) return;
            const auto out = outputs[(size_t) juce::jlimit(0, (int) outputs.size() - 1, answer.index("output"))];
            const auto in = inputs[(size_t) juce::jlimit(0, (int) inputs.size() - 1, answer.index("input"))];
            auto& props = safe->session.engineHost().engine->getPropertyStorage().getPropertiesFile();
            props.setValue("recordingLatencyOutput|" + deviceName, out.first);
            props.setValue("recordingLatencyInput|" + deviceName, in.first);
            safe->startLatencyCalibration(out.first, in.first, in.second, buffers);
        });
}

void MainComponent::startLatencyCalibration(int output, int input, const juce::String& inputName, const juce::Array<int>& buffers)
{
    if (!canCalibrateRecordingLatency()) { showStatus("Calibration is unavailable now.", true); return; }
    session.stop();
    auto& host = session.engineHost();
    calibration = std::make_unique<recordingLatency::Calibration>(*host.engine, host.recordingLatency(), output, input, buffers);
    calibrationRows = std::make_shared<CalibrationRows>();
    juce::Component::SafePointer<MainComponent> safe(this);
    calibration->onChange = [safe, inputName]
    {
        if (!safe || safe->calibration == nullptr) return;
        auto& c = *safe->calibration;
        if (c.running()) { safe->showCalibrationProgress(); return; }
        juce::MessageManager::callAsync([safe, inputName] { if (safe) safe->showCalibrationResults(inputName); });
    };
    const auto started = calibration->start();
    if (started.failed())
    {
        calibration.reset();
        showResult(started);
        return;
    }
    juce::Component* anchor = audioSettingsPanel() != nullptr ? static_cast<juce::Component*>(audioSettingsPanel()) : this;
    showCalibrationProgress();
    calibrationDialog = style::Dialog::showScopedAsync(recordingLatencyView::measuringOptions(calibrationRows, (size_t) buffers.size()).withAssociatedComponent(anchor),
        [safe](int)
        {
            if (safe && safe->calibration && safe->calibration->running()) safe->calibration->stop();
        });
}

void MainComponent::showCalibrationProgress()
{
    if (!calibration || !calibrationRows) return;
    juce::String heading;
    auto lines = recordingLatencyView::progressLines(calibration->rows(), heading);
    calibrationRows->setLines(std::move(lines), false, heading);
}

void MainComponent::showCalibrationResults(const juce::String& inputName)
{
    if (!calibration || calibration->running()) return;
    calibrationDialog = {};
    auto pass = std::move(calibration);
    if (pass->error().isNotEmpty()) { showStatus(pass->error(), pass->error() != "Calibration stopped."); refreshRecordingLatency(); return; }
    auto& corrections = session.engineHost().recordingLatency();
    const auto device = corrections.deviceName();
    const double rate = corrections.sampleRate();
    std::vector<std::pair<int, recordingLatency::Correction>> measured;
    const auto now = juce::Time::getCurrentTime();
    for (const auto& row : pass->rows())
        if (row.state == recordingLatency::Calibration::Row::State::measured) measured.push_back({ row.buffer, { row.correction, true, now, row.spread } });
    auto lines = recordingLatencyView::resultLines(pass->rows(), rate, [&](int buffer) { return corrections.table().get(device, rate, buffer); });
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Component* anchor = audioSettingsPanel() != nullptr ? static_cast<juce::Component*>(audioSettingsPanel()) : this;
    calibrationDialog = style::Dialog::showScopedAsync(
        recordingLatencyView::resultsOptions(std::move(lines), (int) measured.size(), inputName, device, rate).withAssociatedComponent(anchor),
        [safe, measured, device, rate](int result)
        {
            if (!safe) return;
            if (result == 1)
            {
                auto& c = safe->session.engineHost().recordingLatency();
                for (const auto& [buffer, correction] : measured) c.table().set(device, rate, buffer, correction);
                c.apply();
                safe->showStatus("Recording latency calibrated for " + juce::String((int) measured.size()) + " buffer sizes");
            }
            safe->refreshRecordingLatency();
        });
    refreshRecordingLatency();
}
}

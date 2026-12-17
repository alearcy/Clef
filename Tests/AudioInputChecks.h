#pragma once
#include "ProjectSession.h"
#include "AudioInputRouting.h"
#include <array>
#include <stdexcept>

namespace composer
{
inline void checkAudioInputs(const juce::File& directory)
{
    const auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
    ProjectSession session(directory.getChildFile("AudioInputs"));
    auto& engine = *tracktion::Engine::getEngines()[0];
    auto& devices = engine.getDeviceManager();
    auto& io = devices.getHostedAudioDeviceInterface();
    tracktion::HostedAudioDeviceInterface::Parameters params;
    params.inputChannels = 4; params.outputChannels = 4;
    params.sampleRate = 48000; params.blockSize = 128;
    io.initialise(params); io.prepareToPlay(params.sampleRate, params.blockSize);
    check(session.initialisePlayback().wasOk(), "Initialise input software device");
    devices.setAllWaveInputsToNumChannels(2);
    devices.dispatchPendingUpdates();
    auto inputs = session.audioInputs();
    check(inputs.size() == 2, "Two enabled stereo input groups");
    check(session.setAudioInputChannels(inputs[0].identifier, 1).wasOk(), "Split first stereo pair into mono inputs");
    inputs = session.audioInputs();
    check(inputs.size() == 3 && inputs[0].name.startsWith("Mono:") && inputs.back().name.startsWith("Stereo:"), "Mixed mono/stereo input groups");
    const auto mono = inputs[0], stereo = inputs.back();
    const auto outputs = session.audioOutputs();
    check(outputs.size() == 2, "Independent software output groups");
    // D100: physical audio input belongs to audio tracks; the default first track is a MIDI track.
    check(session.setAudioInput(mono.identifier).failed(), "A MIDI track refuses an audio input");
    check(session.addAudioTrack().wasOk(), "First audio track");
    const auto first = session.selectedTrackIdentity();
    check(session.audioInputID().isEmpty() && !session.audioMonitoring(), "Audio input and monitor default off");
    check(session.setAudioInput("missing").failed() && session.setAudioMonitoring(true).failed(), "Unavailable audio input rejected");
    check(session.setAudioInput(mono.identifier).wasOk() && !session.audioMonitoring(), "Input selection never enables monitoring");
    check(session.setAudioOutput(outputs.front().identifier).wasOk(), "First track output");
    check(session.addAudioTrack().wasOk(), "Second audio track");
    const auto second = session.selectedTrackIdentity();
    check(session.setAudioInput(stereo.identifier).wasOk() && session.setAudioOutput(outputs.back().identifier).wasOk(), "Independent stereo input/output on second track");
    const auto render = [&](std::array<float, 4> levels)
    {
        juce::AudioBuffer<float> buffer(4, params.blockSize);
        juce::MidiBuffer midi;
        std::array<float, 4> result {};
        for (int block = 0; block < 20; ++block)
        {
            for (int channel = 0; channel < 4; ++channel)
                juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), levels[channel], buffer.getNumSamples());
            io.processBlock(buffer, midi);
            if (block == 19)
                for (int channel = 0; channel < 4; ++channel)
                    result[channel] = buffer.getMagnitude(channel, 0, buffer.getNumSamples());
        }
        return result;
    };
    const auto silent = [&](const auto& levels) { return std::all_of(levels.begin(), levels.end(), [](float f) { return f < 1.0e-6f; }); };
    check(silent(render({0.125f, 0.25f, 0.375f, 0.5f})), "Selected inputs silent until explicit monitoring");
    check(session.setAudioMonitoring(true, first).wasOk(), "Enable only mono track");
    auto signal = render({0.125f, 0.25f, 0.375f, 0.5f});
    check(signal[0] > 0.01f && signal[1] > 0.01f && signal[2] < 1.0e-6f && signal[3] < 1.0e-6f, "Mono reaches chosen output only while stopped");
    check(silent(render({0, 0.25f, 0.375f, 0.5f})), "Mono channel isolation excludes other three inputs");
    check(session.setAudioMonitoring(true, second).wasOk(), "Enable independent stereo monitor");
    signal = render({0, 0.25f, 0.375f, 0.5f});
    check(signal[0] < 1.0e-6f && signal[1] < 1.0e-6f && std::abs(signal[2] - 0.375f) < 1.0e-5f && std::abs(signal[3] - 0.5f) < 1.0e-5f,
        "Stereo preserves left/right and output-channel isolation");
    check(session.play().wasOk(), "Play with independent live audio input routes");
    signal = render({0, 0.25f, 0.375f, 0.5f});
    check(signal[0] < 1.0e-6f && signal[1] < 1.0e-6f && std::abs(signal[2] - 0.375f) < 1.0e-5f && std::abs(signal[3] - 0.5f) < 1.0e-5f,
        "Stereo isolation retained during playback");
    session.stop();
    check(session.undo() && !session.audioMonitoring(second), "Audio monitoring undo");
    check(session.redo() && session.audioMonitoring(second), "Audio monitoring redo");
    check(!session.monitoring(first) && !session.isRecording(), "Audio monitor never changes MIDI monitoring/recording");
    const auto file = directory.getChildFile("AudioInput.composer");
    check(session.save(file).wasOk(), "Save audio input routes");
    const auto canUndo = session.canUndo(), canRedo = session.canRedo();
    session.updateAudioInputs();
    check(!session.isModified() && session.canUndo() == canUndo && session.canRedo() == canRedo, "Runtime input reconciliation preserves clean state/history");
    check(session.open(file).wasOk(), "Reopen input project");
    auto reopenedFirst = session.trackIdentity(1), reopenedSecond = session.trackIdentity(2);
    check(session.audioInputID(reopenedFirst) == mono.identifier && session.audioInputID(reopenedSecond) == stereo.identifier
        && session.audioMonitoring(reopenedFirst) && session.audioMonitoring(reopenedSecond), "Reopen preserves independent input/monitor state");
    signal = render({0, 0, 0.375f, 0.5f});
    check(signal[2] > 0.1f && signal[3] > signal[2], "Reopen reconnects exact stereo route");
    for (auto* input : engine.getActiveEdits().getEdits()[0]->getAllInputDevices())
        if (input->owner.getDeviceType() == tracktion::InputDevice::waveDevice)
            for (auto target : input->getTargets()) check(!input->isRecordingEnabled(target), "Audio targets are never record-armed");
    // Simulate a different interface with identical native channel-label IDs. The
    // graph-construction guard must reject it even before UI reconciliation.
    reopenedSecond.setProperty("composerAudioInput", "different-interface:" + stereo.identifier, nullptr);
    engine.getActiveEdits().getEdits()[0]->restartPlayback();
    engine.getActiveEdits().getEdits()[0]->dispatchPendingUpdatesSynchronously();
    check(silent(render({0, 0, 0.375f, 0.5f})), "Identity mismatch never falls back to same-label input");
    check(session.audioInputName(reopenedSecond).startsWith("Unavailable:"), "Missing saved route remains visible");
    session.updateAudioInputs();
    check(session.setAudioInput({}, reopenedFirst).wasOk() && !session.audioMonitoring(reopenedFirst), "None disconnects and disables audio monitoring");
    check(session.undo() && session.audioInputID(reopenedFirst) == mono.identifier && session.audioMonitoring(reopenedFirst), "Undo None restores source and explicit monitoring together");
    check(session.redo() && session.audioInputID(reopenedFirst).isEmpty(), "Redo None disconnects");
    check(silent(render({0.125f, 0.25f, 0.375f, 0.5f})), "None and unavailable routes are silent");
    check(session.setAudioInput(stereo.identifier, reopenedSecond).wasOk() && !session.audioMonitoring(reopenedSecond), "Replacing unavailable source never enables audio monitoring");
    check(session.setAudioMonitoring(true, reopenedSecond).wasOk(), "Explicitly restore stereo monitor");
    check(session.save(file).wasOk(), "Save before device reconfiguration");
    params.sampleRate = 96000; params.blockSize = 256;
    io.prepareToPlay(params.sampleRate, params.blockSize);
    session.updateMidiInputs();
    signal = render({0, 0, 0.375f, 0.5f});
    check(std::abs(signal[2] - 0.375f) < 1.0e-5f && std::abs(signal[3] - 0.5f) < 1.0e-5f, "Input isolation survives rate/block changes");
    check(!session.isModified(), "Device format changes do not dirty project");
    const auto undoBeforeConfig = session.canUndo();
    check(session.setAudioInputChannels(stereo.identifier, 1).wasOk(), "Change global channel grouping");
    check(session.audioInputName(reopenedSecond).startsWith("Unavailable:") && silent(render({0, 0, 0.375f, 0.5f})), "Changed channel layout leaves saved stereo route visibly disconnected");
    check(!session.isModified() && session.canUndo() == undoBeforeConfig, "Computer input grouping does not dirty musical state/history");
    check(session.setAudioInputChannels("missing", 2).failed() && session.setAudioInputChannels(mono.identifier, 3).failed(), "Invalid group changes rejected");
    inputs = session.audioInputs();
    check(session.setAudioInputChannels(inputs.back().identifier, 2).failed(), "Last physical input cannot form an out-of-range stereo pair");
    check(session.setAudioInputChannels(inputs.front().identifier, 2).wasOk() && session.audioInputs().size() == 3,
        "Combine adjacent mono channels into a stereo group");
    devices.deviceManager.closeAudioDevice();
    session.updateAudioInputs();
    check(session.audioInputs().empty() && session.audioInputName(reopenedSecond).startsWith("Unavailable:"), "Closed device exposes no substitutable input");
}
}

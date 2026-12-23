#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <memory>
#include <optional>
#include "MonitorFx.h"
#include "AudioDiagnostics.h"
#include "RecordingLatency.h"

namespace composer
{
class ProjectSession;
class PluginQuarantine;
struct AppClipboard;

// What the engine and Monitor FX ask of a project. Installed by the front session only (D111).
struct EngineHooks
{
    std::function<bool(const juce::KeyPress&)> key;
    std::function<std::unique_ptr<juce::Component>(const juce::ValueTree&)> header;
    std::function<void(tracktion::Plugin&)> shown;
    std::function<std::unique_ptr<juce::Component>(tracktion::Plugin&)> embed; // D87: the ARA editor panel
    std::function<juce::File(tracktion::Track&, const juce::String&)> recordingFile;
    std::function<void(const juce::String&)> quarantined;
    std::function<int()> masterOutputPair;
    std::function<void()> monitorChanged;
};

// D111: what the application owns once, whatever the number of open projects: the engine, the plugin
// quarantine, Monitor FX and the audio device. Exactly one ProjectSession is the front one.
// All access belongs to the message thread; every session holds the host, so it outlives them.
class EngineHost
{
public:
    explicit EngineHost(const juce::File& settingsDirectory);
    ~EngineHost();
    // Created on first use: it publishes to the device, which needs a project's master route.
    MonitorFx& monitorFx();
    // D135: the audio diagnostics of the device, whichever project is in front.
    AudioDiagnostics& audioDiagnostics();
    // D137: the recording-latency corrections of every device.
    recordingLatency::Corrections& recordingLatency();

    std::shared_ptr<EngineHooks> hooks;
    std::shared_ptr<PluginQuarantine> quarantine; // D88: before the engine, whose behaviour points at it
    std::unique_ptr<tracktion::Engine> engine;
    std::shared_ptr<AppClipboard> clipboard; // after the engine: it goes before it
    ProjectSession* front = nullptr;
    bool playbackInitialised = false;
    // D143: read on every display frame, so kept here once read from the settings file.
    std::optional<bool> followPlayhead, continuousScrolling;
    bool launchChecked = false; // D97/D88: the interrupted-load marker is judged once per launch

private:
    std::unique_ptr<MonitorFx> monitor;
    std::unique_ptr<AudioDiagnostics> diagnostics;
    std::unique_ptr<recordingLatency::Corrections> latency;
};
}

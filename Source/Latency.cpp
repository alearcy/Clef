#include "ProjectSession.h"
#include "EngineHost.h"
#include "TrackLatency.h"
#include "CountIn.h"
#include <cmath>

namespace te = tracktion;
namespace composer
{
void ProjectSession::loadLatencySettings()
{
    auto& prefs = engine->getPropertyStorage().getPropertiesFile();
    lowLatencyAuto = prefs.getBoolValue("lowLatencyAutomatic", false);
    lowLatencyBuffer = juce::jlimit(1, 32768, prefs.getIntValue("lowLatencyBufferSamples", 128));
}
double ProjectSession::pluginLatencySeconds(const juce::ValueTree& state, int slot) const
{
    auto* track = resolveTrack(state);
    if (!track) return 0;
    te::Plugin* plugin = nullptr;
    if (slot == -1) plugin = instrumentSlot(track);
    else if (slot >= 0)
    {
        int index = 0;
        for (auto* p : track->pluginList)
            if (auto* external = dynamic_cast<te::ExternalPlugin*>(p); external && external != instrument(track))
                if (index++ == slot) { plugin = p; break; }
    }
    const auto seconds = plugin ? plugin->getLatencySeconds() : 0.0;
    return std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
}
ProjectSession::TrackLatency ProjectSession::trackLatency(const juce::ValueTree& state) const
{
    TrackLatency value;
    auto* track = resolveTrack(state);
    if (!track) return value;
    value.sampleRate = engine->getDeviceManager().getSampleRate();
    // Tracktion's ordinary bypass retains plugin latency to keep parallel paths aligned.
    for (auto* plugin : track->pluginList)
    {
        if (plugin->isDisabled()) continue;
        const auto latency = plugin->getLatencySeconds();
        if (std::isfinite(latency) && value.sampleRate > 0)
            value.chainSamples += juce::roundToInt(std::max(0.0, latency) * value.sampleRate);
    }
    value.pdcWaitSamples = latency::Readings::instance().maximumWait(track);
    return value;
}
double ProjectSession::trackTimeOffsetMs(const juce::ValueTree& state) const
{
    auto* track = resolveTrack(state);
    const double value = track ? static_cast<double>(track->state.getProperty("composerTimeOffsetMs", 0.0)) : 0.0;
    return std::isfinite(value) ? juce::jlimit(-1000.0, 1000.0, value) : 0.0;
}
juce::Result ProjectSession::setTrackTimeOffsetMs(const juce::ValueTree& state, double ms)
{
    auto* track = resolveTrack(state);
    if (!track) return juce::Result::fail("Track no longer exists.");
    if (!std::isfinite(ms) || ms < -1000 || ms > 1000)
        return juce::Result::fail("Track time offset must be between -1000 and 1000 ms.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing track timing.");
    if (ms == trackTimeOffsetMs(state)) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction("Set track time offset");
    track->state.setProperty("composerTimeOffsetMs", ms, &edit->getUndoManager());
    edit->restartPlayback();
    modified = true;
    return juce::Result::ok();
}
juce::Array<int> ProjectSession::availableBufferSizes() const
{
    auto* device = engine->getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device ? device->getAvailableBufferSizes() : juce::Array<int>();
}
int ProjectSession::currentBufferSize() const
{
    auto* device = engine->getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device ? device->getCurrentBufferSizeSamples() : 0;
}
juce::Result ProjectSession::setLowLatencyAutomatic(bool automatic)
{
    if (isRecording()) return juce::Result::fail("Stop recording before changing low-latency settings.");
    lowLatencyError.clear(); failedLatencyBuffer = 0;
    const auto previous = lowLatencyAuto;
    lowLatencyAuto = automatic;
    const auto result = updateLowLatency();
    if (result.failed()) { lowLatencyAuto = previous; return result; }
    engine->getPropertyStorage().getPropertiesFile().setValue("lowLatencyAutomatic", automatic);
    return result;
}
juce::Result ProjectSession::setLowLatencyEnabled(bool enabled)
{
    if (lowLatencyAuto) return juce::Result::fail("Automatic mode follows recording. Choose Manual in Audio settings to toggle it.");
    if (isRecording()) return juce::Result::fail("Stop recording before changing the audio buffer.");
    lowLatencyError.clear(); failedLatencyBuffer = 0;
    const auto previous = lowLatencyManual;
    lowLatencyManual = enabled;
    const auto result = updateLowLatency();
    if (result.failed()) lowLatencyManual = previous;
    return result;
}
juce::Result ProjectSession::setLowLatencyBufferSize(int samples)
{
    if (isRecording()) return juce::Result::fail("Stop recording before changing the audio buffer.");
    if (!availableBufferSizes().contains(samples))
        return juce::Result::fail("Choose a buffer size supported by the current audio device.");
    lowLatencyError.clear(); failedLatencyBuffer = 0;
    const auto previous = lowLatencyBuffer;
    lowLatencyBuffer = samples;
    const auto result = updateLowLatency();
    if (result.failed()) { lowLatencyBuffer = previous; return result; }
    engine->getPropertyStorage().getPropertiesFile().setValue("lowLatencyBufferSamples", samples);
    return result;
}
juce::Result ProjectSession::updateLowLatency()
{
    // D137: a latency calibration switches buffers itself and restores them when it ends.
    if (changingLatencyBuffer || !edit || !isFront() || host->recordingLatency().calibrating) return juce::Result::ok();
    auto& manager = engine->getDeviceManager().deviceManager;
    auto* device = manager.getCurrentAudioDevice();
    if (!device || !device->isOpen())
    {
        lowLatencyActive = false;
        return juce::Result::ok(); // Keep the preference; a connected device applies it later.
    }
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    manager.getAudioDeviceSetup(setup);
    const auto key = device->getTypeName() + "|" + setup.inputDeviceName + "|" + setup.outputDeviceName
                   + "|" + juce::String(setup.sampleRate, 2);
    if (key != lowLatencyDevice)
    {
        lowLatencyActive = false; normalBuffer = 0; lowLatencyDevice = key;
        lowLatencyError.clear(); failedLatencyBuffer = 0;
    }
    const bool wanted = lowLatencyAuto ? lowLatencyTake : lowLatencyManual;
    const auto buffers = device->getAvailableBufferSizes();
    if (buffers.isEmpty()) return juce::Result::fail("Audio device reports no supported buffer sizes.");
    int requested = lowLatencyBuffer;
    if (!buffers.contains(requested))
    {
        requested = buffers[0];
        for (auto size : buffers) if (std::abs(size - lowLatencyBuffer) < std::abs(requested - lowLatencyBuffer)) requested = size;
    }
    // A device-panel change becomes the new normal buffer; never overwrite it on exit.
    if (normalBuffer == 0 || setup.bufferSize != appliedLowBuffer) normalBuffer = setup.bufferSize;
    const int desired = wanted ? std::min(normalBuffer, requested) : normalBuffer;
    if (desired == setup.bufferSize)
    {
        lowLatencyActive = wanted; appliedLowBuffer = desired; lowLatencyError.clear();
        return juce::Result::ok();
    }
    if (desired == failedLatencyBuffer && lowLatencyError.isNotEmpty())
        return juce::Result::fail(lowLatencyError); // Failed driver notifications must not trigger a retry loop.
    if (isRecording()) return juce::Result::ok(); // Reconcile after the take, never rebuild during capture.
    const juce::ScopedValueSetter<bool> guard(changingLatencyBuffer, true);
    const auto oldSetup = setup;
    const bool playing = isPlaying();
    const auto position = edit->getTransport().getPosition();
    const auto clickRange = edit->getClickTrackRange(); // a running count-in keeps its clicks across the restart
    edit->getTransport().freePlaybackContext();
    setup.bufferSize = desired;
    auto error = manager.setAudioDeviceSetup(setup, false);
    if (error.isEmpty() && currentBufferSize() != desired) error = "The audio device did not apply the requested buffer.";
    if (error.isNotEmpty())
    {
        const auto rollback = manager.setAudioDeviceSetup(oldSetup, false);
        failedLatencyBuffer = desired;
        lowLatencyError = "Audio buffer change failed: " + error;
        if (rollback.isNotEmpty()) lowLatencyError += " | Restore failed: " + rollback;
    }
    else
    {
        lowLatencyActive = wanted; appliedLowBuffer = desired; lowLatencyError.clear();
    }
    manager.dispatchPendingMessages();
    engine->getDeviceManager().dispatchPendingUpdates();
    edit->getTransport().ensureContextAllocated();
    edit->getTransport().setPosition(position);
    if (playing && manager.getCurrentAudioDevice())
    {
        edit->getTransport().play(false);
        if (std::isfinite(countIn::silenceUntilSeconds.load(std::memory_order_relaxed))) edit->setClickTrackRange(clickRange);
    }
    return lowLatencyError.isEmpty() ? juce::Result::ok() : juce::Result::fail(lowLatencyError);
}
double ProjectSession::playbackLatencySeconds() const
{
    if (auto* context = edit->getTransport().getCurrentPlaybackContext(); context && context->isPlaybackGraphAllocated())
        if (context->getSampleRate() > 0) return context->getLatencySamples() / context->getSampleRate();
    return 0;
}
juce::String ProjectSession::lowLatencyStatus() const
{
    if (lowLatencyError.isNotEmpty()) return lowLatencyError;
    if (currentBufferSize() == 0) return "No audio device: low latency waits for an available device";
    return juce::String(lowLatencyActive ? "Low latency active" : "Normal latency") + " | Buffer "
        + juce::String(currentBufferSize()) + " samples | Plugins and PDC stay active";
}
}

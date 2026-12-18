// F14: Monitor FX hands routes to the device callback without a shared lock. A source plugin on a track plays
// per-channel impulses through the hosted device; one thread runs the device callback while the message thread
// bypasses, reorders, adds and removes plugins, toggles Monitor, renames pairs, moves the master and republishes.
// Checks: channel identity and gains per pair, a publisher that never waits for a callback block, plugins that
// stay alive until the last block that could read them ends and are destroyed off the callback, format and
// device changes, teardown. Links only JUCE, Tracktion and MonitorFx, so a ThreadSanitizer build stays small.
#include <tracktion_engine/tracktion_engine.h>
#include "MonitorFx.h"
#include "AudioGuard.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <thread>

namespace te = tracktion;
using namespace composer;

namespace
{
void require(bool ok, const juce::String& what)
{
    if (ok) return;
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
}

// Writes an impulse on the left channel at sample 1 and on the right at sample 3 of every block.
struct ImpulseSource final : te::Plugin
{
    static constexpr const char* xmlTypeName = "f14ImpulseSource";
    using te::Plugin::Plugin;
    ~ImpulseSource() override { notifyListenersOfDeletion(); }
    juce::String getName() const override { return "F14 impulses"; }
    juce::String getPluginType() override { return xmlTypeName; }
    bool producesAudioWhenNoAudioInput() override { return true; }
    juce::String getSelectableDescription() override { return getName(); }
    BusLayout getBusses() const override { return BusLayout::singleStereoInOut(); }
    void initialise(const te::PluginInitialisationInfo&) override {}
    void deinitialise() override {}
    void applyToBuffer(const te::PluginRenderContext& context) override
    {
        if (context.destBuffer == nullptr) return;
        auto& out = *context.destBuffer;
        for (int c = 0; c < out.getNumChannels(); ++c) out.clear(c, context.bufferStartSample, context.bufferNumSamples);
        if (context.bufferNumSamples > 3 && out.getNumChannels() >= 2)
        {
            out.setSample(0, context.bufferStartSample + 1, 0.5f);
            out.setSample(1, context.bufferStartSample + 3, 0.25f);
        }
    }
};

struct Behaviour : te::EngineBehaviour
{
    te::Plugin::Ptr createCustomPlugin(te::PluginCreationInfo info) override
    {
        if (info.state[te::IDs::type].toString() == ImpulseSource::xmlTypeName) return new ImpulseSource(std::move(info));
        return {};
    }
};

// Counts live instances and records any destruction or preparation on the callback thread.
struct Census
{
    std::atomic<int> alive { 0 }, prepares { 0 }, processing { 0 }, destroyedWhileProcessing { 0 }, callbackDisposals { 0 }, preparedWhileProcessing { 0 };
    std::atomic<std::thread::id> callbackThread {};
    // While `hold` is set, a plugin flagged `blocking` stalls inside processBlock until it is cleared.
    std::atomic<bool> hold { false }, holding { false };
};
Census census;

// A stereo gain with a recognisable name; `blocking` stalls the callback on demand.
struct Gain final : juce::AudioPluginInstance
{
    explicit Gain(float g, bool block) : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
        gain(g), blocking(block)
    { ++census.alive; }
    ~Gain() override
    {
        if (std::this_thread::get_id() == census.callbackThread.load()) ++census.callbackDisposals;
        if (inside.load()) ++census.destroyedWhileProcessing;
        --census.alive;
    }
    float gain;
    bool blocking;
    std::atomic<bool> inside { false };
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "F14 gain"; d.fileOrIdentifier = "/test/F14.vst3"; d.pluginFormatName = "VST3";
        d.isInstrument = false; d.numInputChannels = d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "F14 gain"; }
    void prepareToPlay(double, int) override { ++census.prepares; if (inside.load()) ++census.preparedWhileProcessing; }
    void releaseResources() override { if (inside.load()) ++census.preparedWhileProcessing; }
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        inside = true;
        if (blocking && census.hold.load())
        {
            census.holding = true;
            while (census.hold.load()) std::this_thread::yield();
            census.holding = false;
        }
        audio.applyGain(gain);
        inside = false;
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& block) override { block.replaceAll(&gain, sizeof(gain)); }
    void setStateInformation(const void* data, int size) override
    { if (size == static_cast<int>(sizeof(gain))) std::memcpy(&gain, data, sizeof(gain)); }
};

// The plugin description encodes the gain in its name ("x4", "x0.5") and "block" requests a stalling plugin.
juce::PluginDescription gainDescription(const juce::String& name)
{
    juce::PluginDescription d;
    Gain(1.0f, false).fillInPluginDescription(d);
    d.name = name; d.fileOrIdentifier = "/test/" + name + ".vst3";
    return d;
}

void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil(5); }

struct Rig
{
    te::Engine& engine;
    te::HostedAudioDeviceInterface& audio;
    te::HostedAudioDeviceInterface::Parameters params;
    std::unique_ptr<te::Edit> edit;
    std::atomic<int> master { 0 };
    std::unique_ptr<MonitorFx> fx;

    explicit Rig(te::Engine& e) : engine(e), audio(e.getDeviceManager().getHostedAudioDeviceInterface())
    {
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        {
            auto gain = d.name.fromFirstOccurrenceOf("x", false, false).upToFirstOccurrenceOf(" ", false, false).getFloatValue();
            // F18: "xnan" and "xinf" plugins output NaN and infinity.
            if (d.name.contains("nan")) gain = std::numeric_limits<float>::quiet_NaN();
            if (d.name.contains("inf")) gain = std::numeric_limits<float>::infinity();
            return std::make_unique<Gain>(gain, d.name.contains("block"));
        };
        // Blocks run back to back, faster than real time; a slow one (Debug, a loaded machine) reads as CPU overload
        // and Tracktion would mute the following blocks, which these checks would take for a wrong route.
        engine.getDeviceManager().setCpuLimitBeforeMuting(1.0e9);
        params.inputChannels = 0; params.outputChannels = 4; params.sampleRate = 48000; params.blockSize = 128;
        format(48000, 128, 4);
        edit = te::Edit::createSingleTrackEdit(engine);
        auto* track = te::getAudioTracks(*edit)[0];
        track->pluginList.insertPlugin(edit->getPluginCache().createNewPlugin(
            te::createValueTree(te::IDs::PLUGIN, te::IDs::type, ImpulseSource::xmlTypeName)), 0, nullptr);
        fx = std::make_unique<MonitorFx>(engine, [this] { return master.load(); });
        fx->refreshDevice();
        auto& transport = edit->getTransport();
        transport.ensureContextAllocated();
        transport.play(false);
        pump();
    }
    ~Rig()
    {
        fx.reset();
        edit->getTransport().stop(false, true);
        edit.reset();
        engine.getPluginManager().createPluginInstance = {};
    }
    // `settle` lets queued device notifications reach MonitorFx and restarts the transport.
    void format(double rate, int block, int outputs, bool settle = true)
    {
        params.sampleRate = rate; params.blockSize = block; params.outputChannels = outputs;
        audio.initialise(params);
        audio.prepareToPlay(rate, block);
        engine.getDeviceManager().dispatchPendingUpdates();
        if (!settle) return;
        pump();
        // Reopening the device frees the edit's graph and rebuilds it from an Edit timer; a loaded machine may not
        // have fired it within the pump, so the transport would still play with no graph.
        if (edit != nullptr) edit->dispatchPendingUpdatesSynchronously();
        // Reopening the device stops the transport; play again so the impulses keep coming.
        if (edit != nullptr && !edit->getTransport().isPlaying())
        {
            edit->getTransport().ensureContextAllocated();
            edit->getTransport().play(false);
            pump();
        }
    }
    // One callback block; returns the device output.
    juce::AudioBuffer<float> block()
    {
        juce::AudioBuffer<float> buffer(params.outputChannels, params.blockSize);
        juce::MidiBuffer midi;
        buffer.clear();
        audio.processBlock(buffer, midi);
        return buffer;
    }
    // The last of several blocks, so the graph and any republished route have settled.
    juce::AudioBuffer<float> settled()
    {
        juce::AudioBuffer<float> out;
        for (int i = 0; i < 6; ++i) out = block();
        return out;
    }
    MonitorFx::Pair pair(int index) const { return { fx->pairs()[static_cast<size_t>(index)] }; }
};

// Every channel holds only its own impulse: left at sample 1, right at sample 3, scaled as expected.
void expectImpulses(const juce::AudioBuffer<float>& out, const std::vector<float>& leftGains, float dryLeft, float dryRight,
                    const juce::String& what)
{
    for (int pairIndex = 0; pairIndex < static_cast<int>(leftGains.size()); ++pairIndex)
        for (int side = 0; side < 2; ++side)
        {
            const int channel = pairIndex * 2 + side;
            const int at = side == 0 ? 1 : 3;
            const float expected = leftGains[static_cast<size_t>(pairIndex)] * (side == 0 ? dryLeft : dryRight);
            for (int i = 0; i < out.getNumSamples(); ++i)
            {
                const float value = out.getSample(channel, i);
                require(std::abs(value - (i == at ? expected : 0.0f)) < 1.0e-5f,
                        what + ": channel " + juce::String(channel + 1) + " sample " + juce::String(i) + " is " + juce::String(value)
                            + ", expected " + juce::String(i == at ? expected : 0.0f));
            }
        }
}

void checkRoutingAndIdentity(Rig& rig, float& dryLeft, float& dryRight)
{
    rig.fx->setEnabled(false);
    auto out = rig.settled();
    dryLeft = out.getSample(0, 1); dryRight = out.getSample(1, 3);
    require(dryLeft > 0.1f && dryRight > 0.05f, "the impulses reach the master pair");
    expectImpulses(out, { 1.0f, 0.0f }, dryLeft, dryRight, "Monitor off: the master plays only on 1-2");
    rig.fx->setEnabled(true);
    expectImpulses(rig.settled(), { 1.0f, 1.0f }, dryLeft, dryRight, "Monitor on, empty chains: every pair plays the master dry");
    require(rig.fx->addPlugin(rig.pair(0), gainDescription("x4")).wasOk(), "load x4 on 1-2");
    require(rig.fx->addPlugin(rig.pair(1), gainDescription("x0.5")).wasOk(), "load x0.5 on 3-4");
    expectImpulses(rig.settled(), { 4.0f, 0.5f }, dryLeft, dryRight, "each pair plays through its own chain");
    rig.fx->setSlotBypassed(rig.pair(0), 0, true);
    expectImpulses(rig.settled(), { 1.0f, 0.5f }, dryLeft, dryRight, "a bypassed slot restores the dry path");
    rig.fx->setSlotBypassed(rig.pair(0), 0, false);
    require(rig.fx->addPlugin(rig.pair(0), gainDescription("x3")).wasOk(), "a second plugin on 1-2");
    rig.fx->movePluginTo(rig.pair(0), 1, 0);
    expectImpulses(rig.settled(), { 12.0f, 0.5f }, dryLeft, dryRight, "a reordered chain keeps both stages");
    rig.fx->removePlugin(rig.pair(0), 0);
    expectImpulses(rig.settled(), { 4.0f, 0.5f }, dryLeft, dryRight, "a removed plugin leaves the chain");
}

// F18: a Monitor FX plugin that outputs NaN or infinity is silenced on its pair; the other pair and the device
// output stay finite, the fault is counted, and the pair plays again once the plugin is gone.
void checkInvalidOutput(Rig& rig, float dryLeft, float dryRight)
{
    for (const auto* name : { "xnan", "xinf" })
    {
        const auto before = composer::audioGuard::faultCount.load();
        require(rig.fx->addPlugin(rig.pair(0), gainDescription(name)).wasOk(), juce::String("load ") + name + " on 1-2");
        const auto out = rig.settled();
        for (int c = 0; c < out.getNumChannels(); ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                require(std::isfinite(out.getSample(c, i)), juce::String(name) + ": the device output is finite");
        expectImpulses(out, { 0.0f, 0.5f }, dryLeft, dryRight, juce::String(name) + ": 1-2 is silenced, 3-4 plays on");
        require(composer::audioGuard::faultCount.load() > before
                    && composer::audioGuard::lastSource.load() == composer::audioGuard::deviceOutput,
                juce::String(name) + ": the fault is counted for the device output");
        rig.fx->removePlugin(rig.pair(0), 1);
        expectImpulses(rig.settled(), { 4.0f, 0.5f }, dryLeft, dryRight, juce::String(name) + ": removed, 1-2 recovers");
    }
}

// The callback stalls inside a plugin; the message thread removes that plugin and republishes meanwhile.
void checkStalledCallback(Rig& rig, float dryLeft, float dryRight)
{
    require(rig.fx->addPlugin(rig.pair(1), gainDescription("x2 block")).wasOk(), "load a stalling plugin on 3-4");
    rig.settled();
    const int before = census.alive.load();
    census.hold = true;
    std::thread callback([&rig] { rig.block(); });
    while (!census.holding.load()) std::this_thread::yield();
    // Release the callback after a second in case the publisher waits for it, so the failure is reported.
    std::atomic<bool> released { false };
    std::thread watchdog([&released] { std::this_thread::sleep_for(std::chrono::seconds(1)); if (!released.load()) census.hold = false; });
    const auto start = std::chrono::steady_clock::now();
    rig.fx->removePlugin(rig.pair(1), 1);
    rig.fx->setSlotBypassed(rig.pair(0), 0, true);
    rig.fx->publish();
    const auto waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const bool stillHeld = census.holding.load();
    const int aliveWhileHeld = census.alive.load();
    released = true;
    census.hold = false;
    callback.join();
    watchdog.join();
    require(waited < 0.5 && stillHeld, "the publisher never waits for a callback block (took " + juce::String(waited, 3) + " s)");
    require(aliveWhileHeld == before, "a removed plugin stays alive while a callback block may still read it");
    rig.block();
    rig.fx->publish(); // collects what the finished block could read
    require(census.alive.load() == before - 1, "the removed plugin is destroyed once no block can read it");
    expectImpulses(rig.settled(), { 1.0f, 0.5f }, dryLeft, dryRight, "after the stall the new route plays");
    rig.fx->setSlotBypassed(rig.pair(0), 0, false);
}

// One thread runs the callback continuously while the message thread edits as fast as it can.
void checkConcurrentEdits(Rig& rig, float dryLeft, float dryRight)
{
    std::atomic<bool> running { true };
    std::atomic<int> blocks { 0 }, incoherent { 0 };
    census.callbackThread = std::thread::id();
    std::thread callback([&]
    {
        census.callbackThread = std::this_thread::get_id();
        while (running.load())
        {
            ++census.processing;
            const auto out = rig.block();
            --census.processing;
            // Whatever route is live, the right impulse stays on the right channel and never moves to the left.
            for (int pairIndex = 0; pairIndex < 2; ++pairIndex)
                for (int i = 0; i < out.getNumSamples(); ++i)
                {
                    const bool leftQuiet = i == 1 || out.getSample(pairIndex * 2, i) == 0.0f;
                    const bool rightQuiet = i == 3 || out.getSample(pairIndex * 2 + 1, i) == 0.0f;
                    if (!leftQuiet || !rightQuiet) ++incoherent;
                }
            ++blocks;
        }
    });
    std::mt19937 random(14);
    int edits = 0;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < until)
    {
        const int pairIndex = static_cast<int>(random() % 2);
        const auto pair = rig.pair(pairIndex);
        const auto* chain = rig.fx->chain(pair);
        const int slots = chain != nullptr ? static_cast<int>(chain->slots.size()) : 0;
        switch (random() % 8)
        {
            case 0: if (slots < 4) rig.fx->addPlugin(pair, gainDescription("x" + juce::String(1 + random() % 3)), static_cast<int>(random() % 3)); break;
            case 1: if (slots > 0) rig.fx->removePlugin(pair, static_cast<int>(random() % static_cast<unsigned>(slots))); break;
            case 2: if (slots > 1) rig.fx->movePluginTo(pair, static_cast<int>(random() % static_cast<unsigned>(slots)), static_cast<int>(random() % static_cast<unsigned>(slots + 1))); break;
            case 3: if (slots > 0) rig.fx->setSlotBypassed(pair, static_cast<int>(random() % static_cast<unsigned>(slots)), random() % 2 == 0); break;
            case 4: rig.fx->setEnabled(random() % 4 != 0); break;
            case 5: rig.fx->setPairName(pair, random() % 2 == 0 ? juce::String("Headphones") : juce::String()); break;
            case 6: rig.master = static_cast<int>(random() % 2); rig.fx->publish(); break;
            default: rig.fx->publish(); break;
        }
        ++edits;
        if (edits % 64 == 0) pump();
    }
    running = false;
    callback.join();
    require(census.destroyedWhileProcessing.load() == 0, "no plugin is destroyed while it processes");
    require(census.callbackDisposals.load() == 0, "no plugin is destroyed on the callback thread");
    require(census.preparedWhileProcessing.load() == 0, "no plugin is prepared while it processes");
    require(incoherent.load() == 0, "every block keeps the left and right impulses on their own channels");
    std::cout << "concurrent: " << blocks.load() << " blocks, " << edits << " edits" << std::endl;

    // Back to a known state, checked with impulses.
    rig.master = 0;
    rig.fx->setEnabled(true);
    for (int pairIndex = 0; pairIndex < 2; ++pairIndex)
    {
        const auto pair = rig.pair(pairIndex);
        while (rig.fx->chain(pair) != nullptr && !rig.fx->chain(pair)->slots.empty()) rig.fx->removePlugin(pair, 0);
        rig.fx->setPairName(pair, {});
    }
    require(rig.fx->addPlugin(rig.pair(1), gainDescription("x2")).wasOk(), "x2 on 3-4");
    expectImpulses(rig.settled(), { 1.0f, 2.0f }, dryLeft, dryRight, "after the stress the routes are exact");
    rig.master = 1;
    rig.fx->publish();
    // The edit still plays on 1-2, now a direct route that keeps sounding; Monitor reads 3-4, which carries nothing.
    expectImpulses(rig.settled(), { 1.0f, 0.0f }, dryLeft, dryRight, "Monitor follows the master's pair");
    rig.master = 0;
    rig.fx->publish();
    expectImpulses(rig.settled(), { 1.0f, 2.0f }, dryLeft, dryRight, "Monitor returns with the master");
}

void checkFormatAndDeviceChanges(Rig& rig, float dryLeft, float dryRight)
{
    for (const auto& [rate, size] : { std::pair { 96000.0, 64 }, std::pair { 44100.0, 512 }, std::pair { 48000.0, 128 } })
    {
        rig.format(rate, size, 4);
        rig.fx->refreshDevice();
        expectImpulses(rig.settled(), { 1.0f, 2.0f }, dryLeft, dryRight,
                       "after a change to " + juce::String(rate) + " Hz / " + juce::String(size) + " samples");
    }
    // A device without 3-4: the chain is kept unavailable, its plugin released, and comes back with the device.
    rig.format(48000, 128, 2);
    rig.fx->refreshDevice();
    require(rig.fx->pairs().size() == 2 && !rig.fx->pairs()[1].available, "a missing pair is unavailable");
    expectImpulses(rig.settled(), { 1.0f }, dryLeft, dryRight, "the remaining pair plays");
    rig.fx->publish();
    rig.format(48000, 128, 4);
    rig.fx->refreshDevice();
    expectImpulses(rig.settled(), { 1.0f, 2.0f }, dryLeft, dryRight, "the returning pair plays its chain");

    // The device format changes while a callback block is still inside a plugin: re-preparing waits for that
    // block to end, and the publisher does not wait for it.
    rig.fx->removePlugin(rig.pair(1), 0);
    require(rig.fx->addPlugin(rig.pair(1), gainDescription("x2 block")).wasOk(), "load a stalling plugin on 3-4");
    rig.settled();
    rig.format(96000, 256, 4, false); // the device restarts; Monitor FX hears of it only at refreshDevice
    census.hold = true;
    std::thread callback([&rig] { rig.block(); });
    while (!census.holding.load()) std::this_thread::yield();
    const int preparesBefore = census.prepares.load();
    const auto start = std::chrono::steady_clock::now();
    rig.fx->refreshDevice();
    const auto waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const bool preparedDuringBlock = census.prepares.load() != preparesBefore;
    census.hold = false;
    callback.join();
    require(waited < 0.5 && !preparedDuringBlock, "a format change re-prepares only after the running block ends, without waiting");
    rig.fx->publish();
    require(census.prepares.load() == preparesBefore + 1, "the plugin is re-prepared once the block has ended");
    rig.format(96000, 256, 4); // restart the transport
    expectImpulses(rig.settled(), { 1.0f, 2.0f }, dryLeft, dryRight, "after the deferred re-prepare");
    require(census.preparedWhileProcessing.load() == 0, "no plugin is prepared while it processes");
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    {
        te::Engine engine("ClefMonitorFxPublicationTests", nullptr, std::make_unique<Behaviour>());
        engine.getPropertyStorage().getPropertiesFile().removeValue(MonitorFx::settingsKey); // no chains from an earlier run
        float dryLeft = 0, dryRight = 0;
        {
            Rig rig(engine);
            std::cout << "checkRoutingAndIdentity" << std::endl;
            checkRoutingAndIdentity(rig, dryLeft, dryRight);
            std::cout << "checkInvalidOutput" << std::endl;
            checkInvalidOutput(rig, dryLeft, dryRight);
            std::cout << "checkStalledCallback" << std::endl;
            checkStalledCallback(rig, dryLeft, dryRight);
            std::cout << "checkConcurrentEdits" << std::endl;
            checkConcurrentEdits(rig, dryLeft, dryRight);
            std::cout << "checkFormatAndDeviceChanges" << std::endl;
            checkFormatAndDeviceChanges(rig, dryLeft, dryRight);
            // Teardown while the callback runs: the processor leaves under the device's callback lock.
            std::atomic<bool> running { true };
            std::thread callback([&] { while (running.load()) rig.block(); });
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            rig.fx.reset();
            running = false;
            callback.join();
            require(census.alive.load() == 0, "teardown destroys every plugin");
        }
        engine.getPropertyStorage().getPropertiesFile().removeValue(MonitorFx::settingsKey);
    }
    std::cout << "MonitorFxPublicationTests passed" << std::endl;
    return 0;
}

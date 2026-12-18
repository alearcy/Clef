// F13: the channel stages smooth on the processing thread alone. Levels, ramp lengths, L/R coherence,
// unity bypass, undo, restore, reset and automation are measured block by block; then the message thread
// edits, undoes, restores and resets while another thread processes (run this build under ThreadSanitizer
// for the race check). Links only JUCE and Tracktion, so a sanitizer build stays small.
#include <tracktion_engine/tracktion_engine.h>
#include "ChannelMutePlugin.h"
#include "InputTrimPlugin.h"
#include "MasterMonoPlugin.h"
#include "ParameterAction.h"
#include "StereoWidthPlugin.h"
#include <atomic>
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

struct Behaviour : te::EngineBehaviour
{
    te::Plugin::Ptr createCustomPlugin(te::PluginCreationInfo info) override
    {
        const auto type = info.state[te::IDs::type].toString();
        if (type == inputTrim::xmlTypeName) return new inputTrim::InputTrimPlugin(std::move(info));
        if (type == stereoWidth::xmlTypeName) return new stereoWidth::StereoWidthPlugin(std::move(info));
        if (type == channelMute::xmlTypeName) return new channelMute::ChannelMutePlugin(std::move(info));
        if (type == masterMono::xmlTypeName) return new masterMono::MasterMonoPlugin(std::move(info));
        return {};
    }
};

template <typename Stage>
Stage* add(te::AudioTrack& track, const char* type)
{
    auto plugin = track.edit.getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, type));
    track.pluginList.insertPlugin(plugin, 0, nullptr);
    return dynamic_cast<Stage*>(plugin.get());
}

void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil(20); }

// As the session moves a native parameter: one undoable change (D61).
void setParameter(juce::UndoManager& history, const te::AutomatableParameter::Ptr& parameter, float value)
{
    ParameterAction::perform(history, parameter, [&] { parameter->setParameter(value, juce::sendNotification); });
}

struct Stages
{
    te::Edit& edit;
    inputTrim::InputTrimPlugin* trim;
    stereoWidth::StereoWidthPlugin* width;
    channelMute::ChannelMutePlugin* mute;
    masterMono::MasterMonoPlugin* mono;
    std::vector<te::Plugin*> all() const { return { trim, width, mute, mono }; }
    std::vector<te::Plugin::Ptr> held { trim, width, mute, mono }; // alive whatever the history does

    void prepare(double rate, int block)
    {
        for (auto* p : all()) { if (!p->baseClassNeedsInitialising()) p->baseClassDeinitialise(); }
        for (auto* p : all()) p->baseClassInitialise({ te::TimePosition(), rate, block });
    }
    void release() { for (auto* p : all()) p->baseClassDeinitialise(); }
};

// One block through one stage, as the playback graph calls it.
void process(te::Plugin& stage, juce::AudioBuffer<float>& buffer, double& seconds, double rate)
{
    const auto length = buffer.getNumSamples() / rate;
    const te::TimeRange time(te::TimePosition::fromSeconds(seconds), te::TimeDuration::fromSeconds(length));
    te::PluginRenderContext context(&buffer, 0, buffer.getNumSamples(), nullptr, 0.0, time, true, false, false, false);
    stage.applyToBufferWithAutomation(context);
    seconds += length;
}

// Runs a constant stereo input through `stage` in blocks and returns the output samples.
std::vector<std::pair<float, float>> run(te::Plugin& stage, double rate, int block, int samples, float left, float right,
                                         double& seconds)
{
    std::vector<std::pair<float, float>> out;
    juce::AudioBuffer<float> buffer(2, block);
    while (static_cast<int>(out.size()) < samples)
    {
        for (int i = 0; i < block; ++i) { buffer.setSample(0, i, left); buffer.setSample(1, i, right); }
        process(stage, buffer, seconds, rate);
        for (int i = 0; i < block; ++i) out.emplace_back(buffer.getSample(0, i), buffer.getSample(1, i));
    }
    out.resize(static_cast<size_t>(samples));
    return out;
}

bool near(float a, float b, float tolerance = 1.0e-5f) { return std::abs(a - b) <= tolerance; }

// Index of the first sample equal to `target` (within tolerance) after which every sample stays on it.
int settledAt(const std::vector<float>& values, float target)
{
    int index = static_cast<int>(values.size());
    for (int i = static_cast<int>(values.size()) - 1; i >= 0 && near(values[static_cast<size_t>(i)], target); --i) index = i;
    return index;
}

void checkRampsAndCoherence(Stages& stages)
{
    const float plus6 = juce::Decibels::decibelsToGain(6.0f);
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
        for (const int block : { 32, 64, 512, 1024 })
        {
            const auto where = juce::String(rate) + " Hz, " + juce::String(block) + " samples";
            stages.prepare(rate, block);
            double seconds = 0.0;
            const int trimSteps = static_cast<int>(std::floor(0.02 * rate));
            const int muteSteps = static_cast<int>(std::floor(0.005 * rate));

            // Unity bypass: every stage at its neutral value leaves the signal untouched.
            for (auto* stage : stages.all())
                for (const auto& [l, r] : run(*stage, rate, block, 2 * block, 0.3f, -0.7f, seconds))
                    require(l == 0.3f && r == -0.7f, "Unity bypass is bit-identical at " + where);

            // Trim: one shared ramp of 20 ms to a steady +6 dB, same gain on both channels.
            stages.trim->setTrimDb(6.0);
            auto out = run(*stages.trim, rate, block, trimSteps + 4 * block, 0.5f, -0.25f, seconds);
            std::vector<float> gains;
            for (const auto& [l, r] : out)
            {
                require(near(l / 0.5f, r / -0.25f), "Trim ramps L and R together at " + where);
                gains.push_back(l / 0.5f);
            }
            require(std::abs(settledAt(gains, plus6) - (trimSteps - 1)) <= 1, "Trim ramp lasts 20 ms at " + where);
            stages.trim->setTrimDb(0.0);
            run(*stages.trim, rate, block, trimSteps + block, 0.5f, -0.25f, seconds);

            // Width: 20 ms to mono, mid preserved on every sample.
            stages.width->setWidth(0.0);
            pump();
            out = run(*stages.width, rate, block, trimSteps + 4 * block, 0.5f, -0.25f, seconds);
            std::vector<float> sides;
            for (const auto& [l, r] : out)
            {
                require(near((l + r) * 0.5f, 0.125f), "Width keeps the mid at " + where);
                sides.push_back((l - r) * 0.5f);
            }
            require(std::abs(settledAt(sides, 0.0f) - (trimSteps - 1)) <= 1, "Width ramp lasts 20 ms at " + where);
            stages.width->setWidth(1.0);
            pump();
            run(*stages.width, rate, block, trimSteps + block, 0.5f, -0.25f, seconds);

            // Mute: 5 ms to silence, same gain on both channels.
            stages.mute->muteParameter->setParameter(1.0f, juce::sendNotificationSync);
            out = run(*stages.mute, rate, block, muteSteps + 4 * block, 0.5f, -0.25f, seconds);
            gains.clear();
            for (const auto& [l, r] : out)
            {
                require(near(l / 0.5f, r / -0.25f), "Mute ramps L and R together at " + where);
                gains.push_back(l / 0.5f);
            }
            require(std::abs(settledAt(gains, 0.0f) - (muteSteps - 1)) <= 1, "Mute ramp lasts 5 ms at " + where);
            stages.mute->muteParameter->setParameter(0.0f, juce::sendNotificationSync);
            run(*stages.mute, rate, block, muteSteps + block, 0.5f, -0.25f, seconds);

            // Mono: 20 ms to the fold, both channels converge on the mid together.
            stages.mono->setMono(true);
            out = run(*stages.mono, rate, block, trimSteps + 4 * block, 0.5f, -0.25f, seconds);
            std::vector<float> folds;
            for (const auto& [l, r] : out)
            {
                require(near((l + r) * 0.5f, 0.125f), "Mono keeps the mid at " + where);
                folds.push_back((l - r) * 0.5f);
            }
            require(std::abs(settledAt(folds, 0.0f) - (trimSteps - 1)) <= 1, "Mono ramp lasts 20 ms at " + where);
            stages.mono->setMono(false);
            run(*stages.mono, rate, block, trimSteps + block, 0.5f, -0.25f, seconds);
        }
}

// Undo, redo, restore and reset reach the sound, not only the stored value.
void checkHistoryAndRecall(Stages& stages)
{
    const double rate = 48000.0;
    const int block = 256, settle = 2400;
    stages.prepare(rate, block);
    double seconds = 0.0;
    auto& history = stages.edit.getUndoManager();
    const float plus6 = juce::Decibels::decibelsToGain(6.0f);
    const auto last = [&](te::Plugin& stage) { return run(stage, rate, block, settle, 0.5f, -0.25f, seconds).back(); };

    history.beginNewTransaction("trim");
    stages.trim->setTrimDb(6.0);
    history.beginNewTransaction();
    require(near(last(*stages.trim).first, 0.5f * plus6), "Trim edit is heard");
    require(history.undo() && near(last(*stages.trim).first, 0.5f), "Trim undo is heard");
    require(history.redo() && near(last(*stages.trim).first, 0.5f * plus6), "Trim redo is heard");
    require(history.undo(), "Trim undo again");
    last(*stages.trim);

    history.beginNewTransaction("mono");
    stages.mono->setMono(true);
    history.beginNewTransaction();
    require(near(last(*stages.mono).first, 0.125f), "Mono edit is heard");
    require(history.undo() && last(*stages.mono).first == 0.5f, "Mono undo is heard and bit-identical");

    history.beginNewTransaction("width");
    setParameter(history, stages.width->widthParameter, 0.0f);
    history.beginNewTransaction();
    pump();
    require(near(last(*stages.width).first, 0.125f), "Width edit is heard");
    require(history.undo(), "Width undo");
    pump();
    require(last(*stages.width).first == 0.5f, "Width undo is heard and bit-identical");

    // Restore jumps the fold at once; reset() jumps a ramp in flight to its target.
    auto folded = stages.mono->state.createCopy();
    folded.setProperty(masterMono::stateProperty, true, nullptr);
    stages.mono->restorePluginStateFromValueTree(folded);
    require(near(run(*stages.mono, rate, block, 1, 0.5f, -0.25f, seconds).front().first, 0.125f), "Restore applies at once");
    stages.mono->restorePluginStateFromValueTree(stages.mono->state);
    last(*stages.mono);

    stages.trim->setTrimDb(6.0);
    run(*stages.trim, rate, block, block, 0.5f, -0.25f, seconds);
    stages.trim->reset();
    require(near(run(*stages.trim, rate, block, 1, 0.5f, -0.25f, seconds).front().first, 0.5f * plus6),
            "Reset lands a ramp in flight on its target");
    stages.trim->setTrimDb(0.0);
    last(*stages.trim);
}

// Automation drives width over the stored base value.
void checkAutomation(Stages& stages)
{
    const double rate = 48000.0;
    const int block = 128;
    stages.prepare(rate, block);
    auto& curve = stages.width->widthParameter->getCurve();
    curve.addPoint(te::TimePosition(), 0.0f, 0.0f, nullptr);
    curve.addPoint(te::TimePosition::fromSeconds(100.0), 0.0f, 0.0f, nullptr);
    stages.width->widthParameter->updateStream(); // now, not on Tracktion's 10 ms timer (late on a slow runner)
    stages.width->setWidth(2.0);
    pump();
    double seconds = 1.0;
    const auto out = run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds).back();
    require(near(out.first, out.second), "Automated width overrides the base value");
    curve.clear(nullptr);
    stages.width->setWidth(1.0);
    pump();
    seconds = 0.0;
    run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds);

    // A hand move undone while the curve plays: the live value has moved on from the stored one, and undo must
    // not write the state again from inside the undo (JUCE asserts and drops that write).
    auto& history = stages.edit.getUndoManager();
    const auto stored = [&] { return static_cast<float>(stages.width->state[stereoWidth::stateProperty]); };
    curve.addPoint(te::TimePosition(), 0.0f, 0.0f, nullptr);
    curve.addPoint(te::TimePosition::fromSeconds(100.0), 2.0f, 0.0f, nullptr);
    stages.width->widthParameter->updateStream(); // the curve reaches the parameter's automation stream
    pump();
    seconds = 10.0;
    run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds); // the curve leads; the state is not yet written
    const auto before = stored();
    history.beginNewTransaction("width");
    setParameter(history, stages.width->widthParameter, 1.6f);
    history.beginNewTransaction();
    run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds);
    require(history.undo() && near(stored(), before), "Undoing an automated width move restores the stored value");
    require(history.redo() && near(stored(), 1.6f) && history.undo() && near(stored(), before),
            "Redo and undo of an automated width move");
    run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds);
    curve.clear(nullptr);
    history.clearUndoHistory();
    stages.width->setWidth(1.0);
    pump();
    seconds = 0.0;
    run(*stages.width, rate, block, 4800, 0.5f, -0.25f, seconds);
}

// The message thread edits, undoes, restores and resets while another thread processes every stage.
void checkConcurrentControl(Stages& stages)
{
    const double rate = 48000.0;
    const int block = 64;
    stages.prepare(rate, block);
    auto& curve = stages.width->widthParameter->getCurve();
    curve.addPoint(te::TimePosition::fromSeconds(0.5), 0.5f, 0.0f, nullptr);
    curve.addPoint(te::TimePosition::fromSeconds(1.5), 1.5f, 0.0f, nullptr);

    std::atomic<bool> stop { false }, bad { false };
    std::atomic<int> blocks { 0 };
    std::thread audio([&]
    {
        juce::AudioBuffer<float> buffer(2, block);
        double seconds = 0.0;
        const float ceiling = 0.5f * juce::Decibels::decibelsToGain(24.0f) * 2.0f + 1.0e-3f;
        while (!stop)
        {
            for (int i = 0; i < block; ++i) { buffer.setSample(0, i, 0.5f); buffer.setSample(1, i, -0.25f); }
            for (auto* stage : stages.all()) process(*stage, buffer, seconds, rate);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i)
                    if (const auto v = buffer.getSample(c, i); !std::isfinite(v) || std::abs(v) > ceiling) bad = true;
            if (seconds > 2.0) seconds = 0.0;
            ++blocks;
        }
    });

    std::mt19937 random(13);
    auto& history = stages.edit.getUndoManager();
    history.clearUndoHistory(); // undo must not reach the stages' own creation while they process
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    int edits = 0;
    while (juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        history.beginNewTransaction();
        switch (random() % 9)
        {
            case 0: stages.trim->setTrimDb(static_cast<double>(random() % 49) - 24.0); break;
            case 1: setParameter(history, stages.width->widthParameter, static_cast<float>(random() % 21) / 10.0f); break;
            case 2: setParameter(history, stages.mute->muteParameter, static_cast<float>(random() % 2)); break;
            case 3: stages.mono->setMono(random() % 2 == 0); break;
            case 4: history.undo(); break;
            case 5: history.redo(); break;
            case 6: for (auto* stage : stages.all()) stage->reset(); break;
            case 7: stages.mono->restorePluginStateFromValueTree(stages.mono->state);
                    stages.trim->restorePluginStateFromValueTree(stages.trim->state); break;
            default: pump(); break;
        }
        ++edits;
    }
    stop = true;
    audio.join();
    curve.clear(nullptr);
    require(!bad, "Output stays finite and within the stage range under concurrent control");
    require(blocks > 100 && edits > 100, "The concurrent run exercised both threads");
    std::cout << "concurrent: " << blocks.load() << " blocks, " << edits << " edits" << std::endl;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    {
        te::Engine engine("ClefDspControlTests", nullptr, std::make_unique<Behaviour>());
        auto edit = te::Edit::createSingleTrackEdit(engine);
        auto* track = te::getAudioTracks(*edit)[0];
        Stages stages { *edit,
                        add<inputTrim::InputTrimPlugin>(*track, inputTrim::xmlTypeName),
                        add<stereoWidth::StereoWidthPlugin>(*track, stereoWidth::xmlTypeName),
                        add<channelMute::ChannelMutePlugin>(*track, channelMute::xmlTypeName),
                        add<masterMono::MasterMonoPlugin>(*track, masterMono::xmlTypeName) };
        require(stages.trim && stages.width && stages.mute && stages.mono, "Every stage is created");
        std::cout << "checkRampsAndCoherence" << std::endl;
        checkRampsAndCoherence(stages);
        std::cout << "checkHistoryAndRecall" << std::endl;
        checkHistoryAndRecall(stages);
        std::cout << "checkAutomation" << std::endl;
        checkAutomation(stages);
        std::cout << "checkConcurrentControl" << std::endl;
        checkConcurrentControl(stages);
        stages.release();
    }
    std::cout << "DspControlTests passed" << std::endl;
    return 0;
}

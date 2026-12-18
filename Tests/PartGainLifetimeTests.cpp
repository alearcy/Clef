// F15: a part's gain curve lives until its last reader has gone. The stage's output is checked against the D77
// chunked ramp; a reader is held across many updates for longer than the old two-second grace period; a reader thread
// processes and stalls at random while the message thread replaces curves; the stage is prepared, played, released
// and destroyed repeatedly with curves still retired. Run under AddressSanitizer (use after free, leaks) and
// ThreadSanitizer (races). Links only JUCE, Tracktion and the gain curve model, so sanitizer builds stay small.
#include <tracktion_engine/tracktion_engine.h>
#include "PartGainPlugin.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
#include <thread>

namespace te = tracktion;
using composer::partGain::PartGainPlugin;
namespace gc = composer::gainCurve;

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
        if (info.state[te::IDs::type].toString() == composer::partGain::xmlTypeName) return new PartGainPlugin(std::move(info));
        return {};
    }
};

te::Plugin::Ptr createStage(te::Edit& edit)
{
    auto plugin = edit.getPluginCache().createNewPlugin(te::createValueTree(te::IDs::PLUGIN, te::IDs::type, composer::partGain::xmlTypeName));
    require(dynamic_cast<PartGainPlugin*>(plugin.get()) != nullptr, "The part gain stage is created");
    return plugin;
}

// A flat curve that names itself: it ends at 1000 + id seconds and holds −(id % 24) dB.
gc::Played flat(int id)
{
    const auto position = static_cast<float>(gc::positionOf(-static_cast<double>(id % 24)));
    return { { 0.0, 1000.0 + id }, { position, position }, 0.0 };
}
bool intact(const gc::Played& curve)
{
    if (curve.seconds.size() != 2 || curve.positions.size() != 2) return false;
    const auto id = static_cast<int>(std::lround(curve.seconds[1] - 1000.0));
    return id >= 0 && curve == flat(id);
}

constexpr double rate = 48000.0;
constexpr int block = 512;

// One block through the stage, as the playback graph calls it.
void process(te::Plugin& stage, juce::AudioBuffer<float>& buffer, double& seconds)
{
    const auto length = buffer.getNumSamples() / rate;
    const te::TimeRange time(te::TimePosition::fromSeconds(seconds), te::TimeDuration::fromSeconds(length));
    te::PluginRenderContext context(&buffer, 0, buffer.getNumSamples(), nullptr, 0.0, time, true, false, false, false);
    stage.applyToBufferWithAutomation(context);
    seconds += length;
}

// D77's playback: gain every 16 samples, ramped linearly between them, starting afresh on the first block.
std::vector<float> expectedRamp(const gc::Played& curve, int blocks)
{
    std::vector<float> gains;
    size_t hint = 0;
    float last = -1.0f;
    for (int b = 0; b < blocks; ++b)
    {
        const double t0 = b * block / rate, perSample = 1.0 / rate;
        if (last < 0.0f) last = gc::relativeGainAt(curve, t0, hint);
        for (int i = 0; i < block; i += 16)
        {
            const auto target = gc::relativeGainAt(curve, t0 + (i + 16) * perSample, hint);
            for (int k = 0; k < 16; ++k) gains.push_back(last + (target - last) * static_cast<float>(k) / 16.0f);
            last = target;
        }
    }
    return gains;
}

void checkOutputUnchanged(te::Edit& edit)
{
    auto plugin = createStage(edit);
    auto& stage = *dynamic_cast<PartGainPlugin*>(plugin.get());
    stage.baseClassInitialise({ te::TimePosition(), rate, block });
    const auto ramp = gc::played({ { 0.25, -12.0, 0.0 }, { 1.0, 0.0, 0.3 } }, 0.0, gc::Mapping {}, 0.0, 2.0);
    require(!ramp.seconds.empty(), "A ramp curve is built");
    for (int pass = 0; pass < 3; ++pass)
    {
        // Pass 1 republishes the same curve (no change); pass 2 swaps in a copy between passes (a real update).
        if (pass == 0) require(stage.setCurve(ramp), "The first curve is taken");
        if (pass == 1) require(!stage.setCurve(ramp), "The same curve is not republished");
        if (pass == 2) { require(stage.setCurve(flat(3)) && stage.setCurve(ramp), "The curve is replaced"); }
        stage.reset();
        const int blocks = static_cast<int>(1.5 * rate / block);
        const auto expected = expectedRamp(ramp, blocks);
        juce::AudioBuffer<float> buffer(2, block);
        double seconds = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(buffer.getWritePointer(c), c == 0 ? 0.5f : -0.25f, block);
            process(stage, buffer, seconds);
            for (int i = 0; i < block; ++i)
            {
                const auto g = expected[static_cast<size_t>(b * block + i)];
                require(std::abs(buffer.getSample(0, i) - 0.5f * g) < 1.0e-6f && std::abs(buffer.getSample(1, i) + 0.25f * g) < 1.0e-6f,
                        "Gain output matches the D77 ramp, pass " + juce::String(pass) + ", sample " + juce::String(b * block + i));
            }
        }
    }
    // No curve: the stage is bit-transparent.
    require(stage.setCurve({}), "The curve is removed");
    juce::AudioBuffer<float> buffer(1, block);
    juce::FloatVectorOperations::fill(buffer.getWritePointer(0), 0.3f, block);
    double seconds = 0.0;
    process(stage, buffer, seconds);
    for (int i = 0; i < block; ++i) require(buffer.getSample(0, i) == 0.3f, "No curve leaves the signal untouched");
    stage.baseClassDeinitialise();
}

void checkHeldReader(te::Edit& edit)
{
    auto plugin = createStage(edit);
    auto& stage = *dynamic_cast<PartGainPlugin*>(plugin.get());
    stage.baseClassInitialise({ te::TimePosition(), rate, block });
    require(stage.setCurve(flat(0)), "The first curve is taken");
    {
        // A block stalled for 2.5 s (longer than the old grace period) while the curve is replaced 5,000 times.
        const PartGainPlugin::Reading held(stage);
        require(held.curve != nullptr && *held.curve == flat(0), "The held block loaded the first curve");
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
        int id = 1;
        while (std::chrono::steady_clock::now() < until || id < 5000)
        {
            require(stage.setCurve(id % 7 == 0 ? gc::Played {} : flat(id)), "Each update is published");
            require(stage.retiredCount() <= 1, "Only the held curve stays retired: " + juce::String(stage.retiredCount()));
            require(*held.curve == flat(0), "The held curve is intact after " + juce::String(id) + " updates");
            ++id;
            if (id % 1000 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(400));
        }
        require(stage.retiredCount() == 1, "The held curve is still retired when the block ends");
    }
    require(stage.setCurve(flat(9999)) && stage.retiredCount() == 0, "The held curve is freed once its block has ended");
    stage.baseClassDeinitialise();
}

void checkConcurrentReaders(te::Edit& edit)
{
    auto plugin = createStage(edit);
    auto& stage = *dynamic_cast<PartGainPlugin*>(plugin.get());
    stage.baseClassInitialise({ te::TimePosition(), rate, block });
    std::atomic<bool> running { true }, failed { false };
    std::atomic<int> blocks { 0 }, stalls { 0 };
    std::thread reader([&]
    {
        std::mt19937 random(7);
        juce::AudioBuffer<float> buffer(2, block);
        double seconds = 0.0;
        while (running.load())
        {
            if (random() % 50 == 0)
            {
                // A stalled block: it keeps the curve it loaded and reads it again after the stall.
                const PartGainPlugin::Reading held(stage);
                std::this_thread::sleep_for(std::chrono::microseconds(random() % 3000));
                if (held.curve != nullptr && !intact(*held.curve)) failed = true;
                ++stalls;
                continue;
            }
            for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(buffer.getWritePointer(c), 0.5f, block);
            process(stage, buffer, seconds);
            const auto out = buffer.getSample(0, block - 1);
            if (!(out >= 0.0f && out <= 0.5f)) failed = true;
            if (seconds > 900.0) seconds = 0.0;
            ++blocks;
        }
    });
    std::mt19937 random(11);
    size_t worst = 0;
    for (int i = 0; i < 40000; ++i)
    {
        stage.setCurve(random() % 9 == 0 ? gc::Played {} : flat(static_cast<int>(random() % 500)));
        worst = std::max(worst, stage.retiredCount());
        if (i % 64 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    running = false;
    reader.join();
    require(!failed.load(), "Every block read an intact curve and a bounded gain");
    require(blocks.load() > 1000 && stalls.load() > 20, "The reader ran " + juce::String(blocks.load()) + " blocks and " + juce::String(stalls.load()) + " stalls");
    require(worst <= 3, "Retired curves stay bounded under continuous edits: " + juce::String(static_cast<int>(worst)));
    stage.setCurve(flat(12345));
    require(stage.retiredCount() == 0, "Nothing stays retired once no block runs");
    std::cout << "  " << blocks.load() << " blocks, " << stalls.load() << " stalls, at most " << worst << " retired" << std::endl;
    stage.baseClassDeinitialise();
}

void checkLifecycle(te::Edit& edit)
{
    for (int round = 0; round < 40; ++round)
    {
        auto plugin = createStage(edit);
        auto& stage = *dynamic_cast<PartGainPlugin*>(plugin.get());
        for (int resume = 0; resume < 3; ++resume)
        {
            stage.baseClassInitialise({ te::TimePosition(), rate, block });
            std::atomic<bool> running { true };
            std::thread reader([&]
            {
                juce::AudioBuffer<float> buffer(2, block);
                double seconds = 0.0;
                while (running.load()) process(stage, buffer, seconds);
            });
            for (int i = 0; i < 200; ++i) stage.setCurve(flat(round * 1000 + resume * 200 + i));
            running = false;
            reader.join();
            stage.baseClassDeinitialise();
        }
        // Torn down with curves still retired: a stalled block held one across two updates and has ended.
        {
            const PartGainPlugin::Reading held(stage);
            stage.setCurve(flat(1));
            stage.setCurve(flat(2));
            require(stage.retiredCount() >= 1, "A curve is retired at teardown");
        }
        plugin = nullptr; // the plugin cache drops it; its destructor frees the curve and anything retired
    }
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;
    {
        te::Engine engine("ClefPartGainLifetimeTests", nullptr, std::make_unique<Behaviour>());
        auto edit = te::Edit::createSingleTrackEdit(engine);
        std::cout << "checkOutputUnchanged" << std::endl;
        checkOutputUnchanged(*edit);
        std::cout << "checkHeldReader" << std::endl;
        checkHeldReader(*edit);
        std::cout << "checkConcurrentReaders" << std::endl;
        checkConcurrentReaders(*edit);
        std::cout << "checkLifecycle" << std::endl;
        checkLifecycle(*edit);
    }
    std::cout << "PartGainLifetimeTests passed" << std::endl;
    return 0;
}

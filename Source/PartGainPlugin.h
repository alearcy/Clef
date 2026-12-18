#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include "GainCurve.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

// D77: the playback stage of an audio part's gain curve. It sits in the part's own (clip) plugin list, so playback,
// render and the part's fades and crossfades all hear it; Tracktion's clip level keeps the part gain (D72) and this
// stage plays the rest: the total on the gain line minus the part gain.
//
// The plugin keeps no curve of its own: the session builds the curve as the part plays it (edit seconds) on the
// message thread and hands it over with setCurve. Gain is computed every 16 samples and ramped linearly between them.
//
// F15, the curve's lifetime. One graph at a time processes the plugin (an offline render frees the playback context
// first: Edit::ScopedRenderStatus), so applyToBuffer has one reader at a time, on whichever thread. Each block counts
// itself (`blocks` is odd while it runs), loads `current` once and records what it loaded in `reading` until it ends.
// setCurve swaps `current` and retires the replaced curve with the count read after the swap; collect frees a retired
// curve on the message thread once no block can hold it: the count was even (no block running), it has moved on (that
// block ended), or the running block has recorded a different curve. A block stalled across any number of updates
// keeps only the curve it loaded; every other one is freed at the next update, so the retired list holds at most that
// curve (plus what is replaced in the few instructions before a block records its load). Retired curves left when
// updates stop are freed at the next update or with the plugin. The reader never frees, allocates, locks, waits or retries.
namespace composer::partGain
{
inline constexpr const char* xmlTypeName = "composerPartGain";

class PartGainPlugin final : public tracktion::Plugin
{
public:
    explicit PartGainPlugin(tracktion::PluginCreationInfo info) : Plugin(info) {}
    ~PartGainPlugin() override
    {
        notifyListenersOfDeletion();
        delete current.exchange(nullptr);
    }

    static const char* getPluginName() { return "Part Gain"; }
    juce::String getName() const override { return "Part Gain"; }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return "Part Gain Stage"; }
    bool canBeAddedToClip() override { return true; }
    bool canBeAddedToRack() override { return false; }
    bool canBeAddedToFolderTrack() override { return false; }
    bool canBeMoved() override { return false; }
    bool takesMidiInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    void initialise(const tracktion::PluginInitialisationInfo& info) override { sampleRate = info.sampleRate; last = -1.0f; }
    void deinitialise() override {}
    void reset() override { last = -1.0f; }

    // Message thread. Returns false when the curve is the one already playing.
    bool setCurve(const gainCurve::Played& curve)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        collect();
        if (const auto* playing = current.load(); playing != nullptr ? *playing == curve : curve.seconds.empty())
            return false;
        auto* next = curve.seconds.empty() ? nullptr : new gainCurve::Played(curve);
        if (auto* old = current.exchange(next)) retired.push_back({ std::unique_ptr<gainCurve::Played>(old), blocks.load() });
        collect();
        return true;
    }
    bool hasCurve() const { return current.load() != nullptr; }
    // A block's claim on the curve it loaded, held by applyToBuffer for the block (tests hold one to stall a reader).
    // Sequentially consistent throughout: a swap in setCurve and the block's count and load are ordered either way,
    // so either the block loads the new curve or collect sees the block run.
    struct Reading
    {
        explicit Reading(PartGainPlugin& p) : plugin(p)
        {
            [[maybe_unused]] const auto before = plugin.blocks.fetch_add(1);
            jassert(before % 2 == 0); // one reader at a time
            curve = plugin.current.load();
            plugin.reading.store(curve != nullptr ? curve : &noCurve);
        }
        ~Reading()
        {
            plugin.reading.store(nullptr);
            plugin.blocks.fetch_add(1);
        }
        PartGainPlugin& plugin;
        const gainCurve::Played* curve = nullptr;
    };
    // Message thread: replaced curves not yet freed (F15 tests).
    size_t retiredCount() const { return retired.size(); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* buffer = fc.destBuffer;
        if (buffer == nullptr || fc.bufferNumSamples <= 0) { last = -1.0f; return; }
        const Reading reading(*this);
        const auto* curve = reading.curve;
        if (curve == nullptr) { last = -1.0f; return; }
        const int start = fc.bufferStartSample, num = fc.bufferNumSamples, channels = buffer->getNumChannels();
        const auto t0 = fc.editTime.getStart().inSeconds();
        const auto perSample = fc.editTime.getLength().inSeconds() / num;
        if (last < 0.0f) last = gainCurve::relativeGainAt(*curve, t0, hint);
        constexpr int chunk = 16;
        for (int i = 0; i < num; i += chunk)
        {
            const int n = std::min(chunk, num - i);
            const auto target = gainCurve::relativeGainAt(*curve, t0 + (i + n) * perSample, hint);
            for (int c = 0; c < channels; ++c)
                buffer->applyGainRamp(c, start + i, n, last, target);
            last = target;
        }
    }

private:
    struct Retired { std::unique_ptr<gainCurve::Played> curve; std::uint64_t blocks = 0; };

    // Message thread: frees each retired curve no block can still hold.
    void collect()
    {
        const auto now = blocks.load();
        const auto* held = reading.load(); // read after `now`: null (not recorded yet) or what block `now` (or a later one) loaded
        std::erase_if(retired, [now, held](const Retired& r)
                      { return r.blocks % 2 == 0 || r.blocks != now || (held != nullptr && held != r.curve.get()); });
    }

    std::atomic<gainCurve::Played*> current { nullptr };
    static inline const gainCurve::Played noCurve {}; // recorded by a block that loaded no curve
    std::atomic<const gainCurve::Played*> reading { nullptr };
    std::atomic<std::uint64_t> blocks { 0 };
    std::vector<Retired> retired;
    double sampleRate = 48000.0;
    float last = -1.0f;   // the gain at the end of the previous chunk; −1 = start afresh
    size_t hint = 0;
};
}

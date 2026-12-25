#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <map>
#include <memory>

namespace composer
{
// D60: listening-only plugin chains, one per physical stereo output pair. While Monitor is on,
// every enabled pair of the device receives the master through its own chain (an empty chain
// passes it dry); switched off, the master plays on its own route as if Monitor FX did not exist.
// It runs in Tracktion's global output processor, which only the live device callback calls, so no
// render path ever reaches it. Machine state: saved in the application settings, never in the
// document, and outside the project history.
class MonitorFx final : private juce::ChangeListener, private juce::Timer
{
public:
    struct Pair
    {
        juce::String device;
        int index = 0; // Channels 2*index and 2*index+1 of the device.
        bool available = false;
        juce::String label() const;
        bool operator<(const Pair& o) const { return std::tie(device, index) < std::tie(o.device, o.index); }
        bool same(const Pair& o) const { return !(*this < o) && !(o < *this); }
    };
    struct Slot
    {
        juce::PluginDescription description;
        juce::MemoryBlock state;
        bool bypassed = false;
        std::shared_ptr<juce::AudioPluginInstance> instance;
        juce::String error;
    };
    struct Chain
    {
        juce::String name; // The composer's name for the pair; empty shows "Outputs 1-2".
        std::vector<Slot> slots;
    };
    static constexpr const char* settingsKey = "monitorFx";

    // masterPair names the output pair the master channel feeds (-1 when unknown).
    // extraWaveAdjustmentMs adds the D137 recording-latency adjustment to wave inputs alongside Monitor FX.
    MonitorFx(tracktion::Engine&, std::function<int()> masterPair, std::function<double()> extraWaveAdjustmentMs = {});
    ~MonitorFx() override;

    // The current device's enabled pairs, then saved chains whose pair is not on it ("unavailable").
    std::vector<Pair> pairs() const;
    const Chain* chain(const Pair&) const;
    juce::Result addPlugin(const Pair&, const juce::PluginDescription&, int beforeSlot = -1);
    void removePlugin(const Pair&, int slot);
    void movePlugin(const Pair&, int slot, int delta);
    // Moves slot `from` to the gap `to` (0..size), as a drop indicator shows it.
    void movePluginTo(const Pair&, int from, int to);
    void setSlotBypassed(const Pair&, int slot, bool);
    juce::String pairName(const Pair&) const;
    void setPairName(const Pair&, const juce::String&);
    // Monitor on: the master plays on every pair through its chain. Off: the master's own route.
    bool enabled() const { return monitorOn; }
    void setEnabled(bool);
    juce::Result showEditor(const Pair&, int slot);
    // Latency of the pair's active slots.
    int latencySamples(const Pair&) const;
    // The largest pair latency while Monitor is on (0 when off): what the composer hears late by.
    // Recording compensation and the playhead display use it.
    double compensationSeconds() const;
    double sampleRate() const { return preparedRate; }
    // The name of the loaded plugin at this address, which is only compared; empty when there is none.
    juce::String pluginAt(const void* address) const;
    // Captures every plugin's state and writes the chains to the application settings.
    void save();
    // Re-reads the device and republishes the chains; also runs on every device change.
    void refreshDevice();
    // Pushes compensationSeconds into Tracktion's MIDI and audio record adjustments.
    void applyCompensation();
    // Republishes the routing; the master's output pair is read here. It never waits for the audio callback:
    // a replaced route and its plugins are freed here or by the timer once no callback block can still read them.
    void publish();
    std::function<void()> onChanged;
    // Plugin editors forward the keys they leave unhandled here, so the transport keeps working.
    std::function<bool(const juce::KeyPress&)> forwardKey;

private:
    struct Processor;
    struct Snapshot;
    struct EditorWindow;
    // F14: a replaced snapshot, with the callback's block count read when it was replaced.
    struct Retired { std::unique_ptr<Snapshot> snapshot; std::uint64_t blocks = 0; };
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    // Follows the master's output: a route change, an undo or another document republishes.
    void timerCallback() override;
    void load();
    Chain* find(const Pair&);
    void instantiate(Slot&);
    void changed();
    // Hands `next` to the callback and retires the snapshot it replaces.
    void swapIn(std::unique_ptr<Snapshot> next);
    // Frees the retired snapshots no callback block can still read; true when none remain.
    bool collect();
    // The timer runs fast while a retired snapshot or a format change is pending, otherwise at 2 Hz.
    void schedule();
    void closeEditor(const juce::AudioPluginInstance*);
    bool present(const Pair& p) const { return p.device == device && activePairs[p.index]; }
    tracktion::Engine& engine;
    std::function<int()> masterPair;
    std::function<double()> extraWaveAdjustmentMs;
    std::map<Pair, Chain> chains; // Keyed by device + pair; `available` is ignored in the key.
    Processor* processor = nullptr; // Owned by Tracktion's DeviceManager.
    std::unique_ptr<Snapshot> live; // The snapshot the callback reads.
    std::vector<Retired> retired;
    std::map<const juce::AudioPluginInstance*, std::unique_ptr<EditorWindow>> editors;
    juce::String device;
    // Pairs with at least one channel enabled on the current device.
    juce::BigInteger activePairs;
    int preparedBlock = 0, publishedMaster = -2;
    double preparedRate = 0;
    bool monitorOn = false; // Off until the composer turns it on, so routing behaves as without it.
    // The device format changed: loaded plugins are re-prepared once no callback can reach them.
    bool formatPending = false;
};
}

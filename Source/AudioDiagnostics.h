#pragma once
// D135: audio deadline and dropout diagnostics, on the message thread. It drains the callback's probe
// (AudioDiagnosticsProbe.h), keeps the statistics of the current diagnostic session, names the slowest plugins
// of the block when a dropout or overrun appears, and appends one summary line per session to a log on a background thread.
#include "AudioDiagnosticsProbe.h"
#include <tracktion_engine/tracktion_engine.h>
#include <array>
#include <map>
#include <functional>
#include <optional>
#include <vector>

namespace composer
{
class MonitorFx;
class AudioDiagnostics
{
public:
    // What the device says; `xruns` is empty when the driver does not report them.
    struct Device
    {
        juce::String name;
        double rate = 0;
        int buffer = 0;
        std::optional<int> xruns;
        bool operator==(const Device& o) const { return name == o.name && rate == o.rate && buffer == o.buffer; }
    };
    struct Place { juce::String plugin, track; };
    struct Heavy { juce::String plugin, track; double ms = 0; }; // its time in the event's block
    // The block that ran over; for a driver dropout, the slowest block around it (ms 0: none was seen).
    struct Event { juce::Time time; bool driver = false; double ms = 0; std::vector<Heavy> heaviest; };
    struct Snapshot
    {
        Device device;
        double budgetMs = 0;
        std::optional<int> driverDropouts; // empty: not reported by the driver
        std::uint64_t blocks = 0, overruns = 0;
        double medianMs = 0, p99Ms = 0, worstMs = 0;
        std::optional<float> load; // smoothed fraction of the budget; empty before any block
        std::vector<Event> events; // newest first, at most maxEvents
        juce::Time since;
        juce::String sinceReason;
        int problems() const { return static_cast<int>(overruns) + driverDropouts.value_or(0); }
    };
    static constexpr int maxEvents = 5;

    explicit AudioDiagnostics(juce::File logFile);
    ~AudioDiagnostics();

    // About 10 Hz. A new device, rate, buffer or project starts a new session (the old one is summarised).
    // `placeOf` names a plugin the probe recorded, empty once it is gone; asked only when something happened.
    // While a project is `opening` nothing counts: its plugins load and its graph starts, and a late block then is no
    // dropout of the music. The session counts from the first update after it.
    void update(const Device&, const juce::String& project, const std::function<std::optional<Place>(const void*)>& placeOf, bool opening = false);
    void reset(const juce::String& reason);
    // Summarises the current session (closing the project, quitting).
    void finish();
    const Snapshot& snapshot() const { return current; }
    juce::File logFile() const { return log; }
    // The summary line of the current session, as written to the log.
    juce::String summaryLine() const;
    // Waits until every queued summary is on disk (tests, shutdown).
    void flush();

private:
    void startSession(const Device&, const juce::String& project, const juce::String& reason);
    void countFromHere(const std::optional<int>& xruns);
    void writeSummary();
    void addDuration(float ms);
    void updateStatistics();

    const juce::File log;
    Snapshot current;
    juce::String project;
    bool started = false;
    std::uint64_t blocksBase = 0, overrunsBase = 0;
    std::optional<int> xrunsBase;
    static constexpr int bins = 2000; // 0.05 ms each, up to 100 ms; longer blocks fall in the last
    std::array<std::uint32_t, bins> histogram {};
    std::uint64_t histogramCount = 0;
    float worst = 0;
    audioDiagnostics::Block slowestBefore; // the slowest block of the previous update
    std::map<juce::String, int> heaviestCounts;
    juce::ThreadPool writer { juce::ThreadPoolOptions{}.withNumberOfThreads(1).withThreadName("Audio diagnostics log") };
};

// The plugin at an address recorded by the probe, among those of the open edits and of Monitor FX; empty when gone.
std::optional<AudioDiagnostics::Place> pluginAt(const void* address, tracktion::Engine&, const MonitorFx&);
// The current device as the diagnostics see it; `xruns` empty when the driver does not count them.
AudioDiagnostics::Device currentDevice(tracktion::Engine&);
// Tracktion's file-reading time in the last block, as a fraction of the budget; empty without a device.
std::optional<float> diskLoad(tracktion::Engine&, double budgetMs);
}

#pragma once
// D135: audio deadline and dropout diagnostics, on the message thread. It drains the callback's probe
// (AudioDiagnosticsProbe.h), keeps the statistics of the current diagnostic session, names the heaviest plugins
// when a dropout or overrun appears, and appends one summary line per session to a log on a background thread.
#include "AudioDiagnosticsProbe.h"
#include <tracktion_engine/tracktion_engine.h>
#include <array>
#include <map>
#include <functional>
#include <optional>
#include <vector>

namespace composer
{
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
    struct Heavy { juce::String plugin, track; double ms = 0; bool atLeast = false; }; // atLeast: the measurement is capped at the budget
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
    // `heaviest` lists the plugins' current processing times, largest first; asked only when something happened.
    void update(const Device&, const juce::String& project, const std::function<std::vector<Heavy>()>& heaviest);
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
    std::map<juce::String, int> heaviestCounts;
    juce::ThreadPool writer { juce::ThreadPoolOptions{}.withNumberOfThreads(1).withThreadName("Audio diagnostics log") };
};

// The plugins of the open edits by their measured processing time this moment (Tracktion's per-plugin
// measurement, a fraction of the block budget), largest first; plugins without a measurement are left out.
std::vector<AudioDiagnostics::Heavy> heaviestPlugins(tracktion::Engine&, double budgetMs, int count = 3);
// The current device as the diagnostics see it; `xruns` empty when the driver does not count them.
AudioDiagnostics::Device currentDevice(tracktion::Engine&);
// Tracktion's file-reading time in the last block, as a fraction of the budget; empty without a device.
std::optional<float> diskLoad(tracktion::Engine&, double budgetMs);
}

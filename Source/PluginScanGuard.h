#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <functional>
#include <memory>

namespace composer::pluginScan
{
// Maximum time to wait for a single plugin to be described by the out-of-process scan worker.
// Prevents a plugin that opens a hidden modal dialog or deadlocks from stalling a scan indefinitely.
static constexpr int defaultPerPluginTimeoutMs = 30000;

struct WorkerSession
{
    virtual ~WorkerSession() = default;
    virtual bool launch() = 0;
    virtual bool sendScanRequest(const juce::String& formatName, const juce::String& fileOrIdentifier, int requestID) = 0;
    virtual std::unique_ptr<juce::XmlElement> popReply(int requestID) = 0;
    virtual bool hasCrashed() const = 0;
    virtual void terminate() = 0;
};

using WorkerFactory = std::function<std::unique_ptr<WorkerSession>()>;

// Out-of-process plugin scanner with a per-plugin timeout, thread-safe reply handling,
// serialized access across concurrent scanners, and clean abort without false blacklisting.
class OutOfProcessScanner final : public juce::KnownPluginList::CustomScanner
{
public:
    explicit OutOfProcessScanner(tracktion::Engine& engine,
                                 int perPluginTimeoutMs = defaultPerPluginTimeoutMs,
                                 WorkerFactory factory = {});
    ~OutOfProcessScanner() override;

    bool findPluginTypesFor(juce::AudioPluginFormat& format,
                            juce::OwnedArray<juce::PluginDescription>& result,
                            const juce::String& fileOrIdentifier) override;
    void scanFinished() override;
    void cancelScan();

    static bool shouldUseSeparateProcessToScan(juce::AudioPluginFormat& format,
                                               const juce::String& fileOrIdentifier);

private:
    enum class Outcome { succeeded, crashed, timedOut, aborted, launchFailed };

    Outcome runSingleAttempt(juce::AudioPluginFormat& format,
                             const juce::String& fileOrIdentifier,
                             juce::OwnedArray<juce::PluginDescription>& result);
    void keepUpdateTimesOfUnchangedPlugins(juce::OwnedArray<juce::PluginDescription>& result) const;
    bool shouldAbortScan() const;
    void resetWorker();

    tracktion::Engine& engine;
    int timeoutMs;
    WorkerFactory workerFactory;
    juce::CriticalSection scanMutex;
    std::unique_ptr<WorkerSession> worker;
    std::atomic<bool> abortScan { false };
    std::atomic<int> nextRequestId { 1 };
};

// Installs OutOfProcessScanner on the engine's PluginManager and wires abortCurrentPluginScan.
void installOutOfProcessScanner(tracktion::Engine& engine, int perPluginTimeoutMs = defaultPerPluginTimeoutMs);

// Entry point for the --PluginScan:<uid> worker child process in App.cpp.
bool startChildProcessPluginScan(const juce::String& commandLine);
}

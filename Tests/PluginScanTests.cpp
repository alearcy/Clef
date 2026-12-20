#include <PluginScanGuard.h>
#include <atomic>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
namespace te = tracktion;

struct CheckFailure : std::runtime_error { using std::runtime_error::runtime_error; };

void check(bool condition, const char* message)
{
    if (!condition) throw CheckFailure(message);
}

struct TestEngineBehaviour final : te::EngineBehaviour
{
    bool autoInitialiseDeviceManager() override { return false; }
    bool addSystemAudioIODeviceTypes() override { return false; }
    bool canScanPluginsOutOfProcess() override { return true; }
};

struct TestStorage final : te::PropertyStorage
{
    explicit TestStorage(juce::File dir) : PropertyStorage("PluginScanTests"), root(std::move(dir))
    {
        root.createDirectory();
    }
    juce::File getAppPrefsFolder() override { return root; }
    juce::File getAppCacheFolder() override { return root; }
    juce::File root;
};

struct StubVst3Format final : juce::AudioPluginFormat
{
    juce::String getName() const override { return "VST3"; }
    void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType(const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier(const juce::String& fileOrIdentifier) override { return fileOrIdentifier; }
    bool pluginNeedsRescanning(const juce::PluginDescription&) override { return false; }
    juce::StringArray searchPathsForPlugins(const juce::FileSearchPath&, bool, bool) override { return {}; }
    bool doesPluginStillExist(const juce::PluginDescription&) override { return true; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }
    bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&) const override { return false; }
    void createPluginInstance(const juce::PluginDescription&, double, int, PluginCreationCallback cb) override { cb({}, "stub"); }
};

enum class Action { replyOk, hang, crash };

struct MockWorkerState
{
    std::function<Action(const juce::String& file, int attempt)> decide;
    std::atomic<int> launches { 0 };
    std::atomic<int> requests { 0 };
    std::atomic<int> terminations { 0 };
    std::atomic<int> inFlight { 0 };
    std::atomic<int> maxConcurrent { 0 };
};

class MockWorker final : public composer::pluginScan::WorkerSession
{
public:
    explicit MockWorker(std::shared_ptr<MockWorkerState> s) : state(std::move(s)) {}

    bool launch() override
    {
        if (launched) return true;
        launched = true;
        state->launches.fetch_add(1);
        return true;
    }

    bool sendScanRequest(const juce::String& formatName, const juce::String& fileOrIdentifier, int requestID) override
    {
        const int active = state->inFlight.fetch_add(1) + 1;
        int prevMax = state->maxConcurrent.load();
        while (active > prevMax && !state->maxConcurrent.compare_exchange_weak(prevMax, active)) {}

        const int attempt = state->requests.fetch_add(1) + 1;
        const Action action = state->decide ? state->decide(fileOrIdentifier, attempt) : Action::replyOk;

        if (action == Action::crash)
        {
            crashed.store(true);
            state->inFlight.fetch_sub(1);
            return true;
        }
        if (action == Action::replyOk)
        {
            juce::PluginDescription desc;
            desc.name = fileOrIdentifier;
            desc.pluginFormatName = formatName;
            desc.fileOrIdentifier = fileOrIdentifier;
            desc.version = "1.0.0";
            desc.uniqueId = fileOrIdentifier.hashCode();
            desc.deprecatedUid = desc.uniqueId;

            auto reply = std::make_unique<juce::XmlElement>("FOUND");
            reply->setAttribute("id", requestID);
            reply->addChildElement(desc.createXml().release());

            const juce::ScopedLock lock(replyLock);
            replies.add(reply.release());
            state->inFlight.fetch_sub(1);
            return true;
        }

        // Action::hang -> never replies, never crashes.
        state->inFlight.fetch_sub(1);
        return true;
    }

    std::unique_ptr<juce::XmlElement> popReply(int requestID) override
    {
        const juce::ScopedLock lock(replyLock);
        for (int i = replies.size(); --i >= 0;)
            if (replies.getUnchecked(i)->getIntAttribute("id") == requestID)
                return std::unique_ptr<juce::XmlElement>(replies.removeAndReturn(i));
        return {};
    }

    bool hasCrashed() const override { return crashed.load(); }

    void terminate() override
    {
        if (terminated.exchange(true)) return;
        launched = false;
        state->terminations.fetch_add(1);
        const juce::ScopedLock lock(replyLock);
        replies.clear();
    }

private:
    std::shared_ptr<MockWorkerState> state;
    bool launched = false;
    std::atomic<bool> crashed { false };
    std::atomic<bool> terminated { false };
    juce::CriticalSection replyLock;
    juce::OwnedArray<juce::XmlElement> replies;
};

void testTimeoutKillsWorkerBlacklistsAndContinues(te::Engine& engine)
{
    auto state = std::make_shared<MockWorkerState>();
    state->decide = [](const juce::String& file, int)
    {
        return file == "HangingPlugin.vst3" ? Action::hang : Action::replyOk;
    };

    auto& list = engine.getPluginManager().knownPluginList;
    list.clear();
    list.clearBlacklistedFiles();
    list.setCustomScanner(std::make_unique<composer::pluginScan::OutOfProcessScanner>(
        engine, 120, [state] { return std::make_unique<MockWorker>(state); }));

    StubVst3Format format;
    juce::OwnedArray<juce::PluginDescription> found;

    // 1. Healthy plugin succeeds.
    check(list.scanAndAddFile("GoodFirst.vst3", false, found, format), "GoodFirst should succeed");
    check(found.size() == 1 && found[0]->name == "GoodFirst.vst3", "GoodFirst description missing");

    // 2. Hanging plugin times out promptly, is NOT retried, terminates the worker, and is blacklisted.
    found.clear();
    const double startMs = juce::Time::getMillisecondCounterHiRes();
    const bool hangResult = list.scanAndAddFile("HangingPlugin.vst3", false, found, format);
    const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - startMs;

    check(!hangResult, "HangingPlugin should fail");
    check(found.isEmpty(), "HangingPlugin should yield no descriptions");
    check(elapsedMs >= 100.0 && elapsedMs < 2000.0, "HangingPlugin should time out near 120 ms");
    check(state->requests.load() == 2, "HangingPlugin must not be retried on timeout");
    check(state->terminations.load() == 1, "Hung worker must be terminated on timeout");
    check(list.getBlacklistedFiles().contains("HangingPlugin.vst3"), "HangingPlugin must be blacklisted");

    // 3. Subsequent healthy plugin launches a fresh worker and succeeds.
    found.clear();
    check(list.scanAndAddFile("GoodAfterHang.vst3", false, found, format), "GoodAfterHang should succeed");
    check(found.size() == 1 && found[0]->name == "GoodAfterHang.vst3", "GoodAfterHang description missing");
    check(state->launches.load() == 2, "Fresh worker should be launched after timeout");
}

void testCrashRetriesOnceThenBlacklists(te::Engine& engine)
{
    auto state = std::make_shared<MockWorkerState>();
    state->decide = [](const juce::String& file, int attempt)
    {
        if (file == "FlakyOnce.vst3")
            return attempt == 1 ? Action::crash : Action::replyOk;
        return Action::crash;
    };

    auto& list = engine.getPluginManager().knownPluginList;
    list.clear();
    list.clearBlacklistedFiles();
    list.setCustomScanner(std::make_unique<composer::pluginScan::OutOfProcessScanner>(
        engine, 200, [state] { return std::make_unique<MockWorker>(state); }));

    StubVst3Format format;
    juce::OwnedArray<juce::PluginDescription> found;

    // Crashes once, succeeds on retry -> not blacklisted.
    check(list.scanAndAddFile("FlakyOnce.vst3", false, found, format), "FlakyOnce should succeed on retry");
    check(!list.getBlacklistedFiles().contains("FlakyOnce.vst3"), "FlakyOnce should not be blacklisted");
    check(state->requests.load() == 2, "FlakyOnce should be attempted twice");

    // Crashes twice -> blacklisted.
    found.clear();
    check(!list.scanAndAddFile("AlwaysCrashes.vst3", false, found, format), "AlwaysCrashes should fail");
    check(list.getBlacklistedFiles().contains("AlwaysCrashes.vst3"), "AlwaysCrashes must be blacklisted");
    check(state->requests.load() == 4, "AlwaysCrashes should retry once then stop");
}

void testAbortDoesNotBlacklistAndStopsPromptly(te::Engine& engine)
{
    auto state = std::make_shared<MockWorkerState>();
    state->decide = [](const juce::String&, int) { return Action::hang; };

    auto scanner = std::make_unique<composer::pluginScan::OutOfProcessScanner>(
        engine, 5000, [state] { return std::make_unique<MockWorker>(state); });
    auto* rawScanner = scanner.get();

    auto& list = engine.getPluginManager().knownPluginList;
    list.clear();
    list.clearBlacklistedFiles();
    list.setCustomScanner(std::move(scanner));

    StubVst3Format format;
    std::atomic<bool> done { false };
    double elapsedMs = 0.0;

    std::thread canceller([rawScanner]
    {
        juce::Thread::sleep(80);
        rawScanner->cancelScan();
    });

    const double startMs = juce::Time::getMillisecondCounterHiRes();
    juce::OwnedArray<juce::PluginDescription> found;
    list.scanAndAddFile("SlowDuringCancel.vst3", false, found, format);
    elapsedMs = juce::Time::getMillisecondCounterHiRes() - startMs;
    done.store(true);
    canceller.join();

    check(done.load(), "Cancelled scan must finish");
    check(elapsedMs < 1500.0, "Cancelled scan must unblock well before timeout");
    check(state->terminations.load() >= 1, "Cancelled scan must terminate worker");
    check(!list.getBlacklistedFiles().contains("SlowDuringCancel.vst3"),
          "Cancelled scan must not blacklist an innocent plugin");
}

void testConcurrentScansSerialize(te::Engine& engine)
{
    auto state = std::make_shared<MockWorkerState>();
    state->decide = [](const juce::String&, int) { return Action::replyOk; };

    auto& list = engine.getPluginManager().knownPluginList;
    list.clear();
    list.clearBlacklistedFiles();
    list.setCustomScanner(std::make_unique<composer::pluginScan::OutOfProcessScanner>(
        engine, 1000, [state] { return std::make_unique<MockWorker>(state); }));

    StubVst3Format format;
    auto scanBatch = [&](const juce::String& prefix)
    {
        for (int i = 0; i < 8; ++i)
        {
            juce::OwnedArray<juce::PluginDescription> found;
            list.scanAndAddFile(prefix + juce::String(i) + ".vst3", false, found, format);
        }
    };

    std::thread t1(scanBatch, "ThreadA_");
    std::thread t2(scanBatch, "ThreadB_");
    t1.join();
    t2.join();

    check(state->maxConcurrent.load() == 1, "Concurrent scans must serialize access to worker");
    check(list.getNumTypes() == 16, "All 16 concurrently scanned plugins must be recorded");
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("clef_plugin_scan_tests_" + juce::Uuid().toString());
    try
    {
        te::Engine engine(std::make_unique<TestStorage>(tempDir),
                          std::make_unique<te::UIBehaviour>(),
                          std::make_unique<TestEngineBehaviour>());

        testTimeoutKillsWorkerBlacklistsAndContinues(engine);
        testCrashRetriesOnceThenBlacklists(engine);
        testAbortDoesNotBlacklistAndStopsPromptly(engine);
        testConcurrentScansSerialize(engine);

        tempDir.deleteRecursively();
        std::cout << "PluginScanTests: all checks passed.\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        tempDir.deleteRecursively();
        std::cerr << "PluginScanTests FAILED: " << e.what() << "\n";
        return 1;
    }
}

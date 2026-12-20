#include "PluginScanGuard.h"

#if JUCE_MAC
#include <csignal>
#include <unistd.h>
#endif

namespace composer::pluginScan
{
namespace
{
constexpr const char* commandLineUID = "PluginScan";

juce::MemoryBlock serialiseScanMessage(const juce::XmlElement& xml)
{
    juce::MemoryOutputStream out;
    xml.writeTo(out, juce::XmlElement::TextFormat().withoutHeader().singleLine());
    return out.getMemoryBlock();
}

bool requiresUnblockedMessageThread(juce::AudioPluginFormat& format, const juce::String& fileOrIdentifier)
{
    juce::PluginDescription desc;
    desc.fileOrIdentifier = fileOrIdentifier;
    desc.uniqueId = desc.deprecatedUid = 0;
    return format.requiresUnblockedMessageThreadDuringCreation(desc);
}

class ChildWorkerSession final : public WorkerSession, private juce::ChildProcessCoordinator
{
public:
    ~ChildWorkerSession() override { terminate(); }

    bool launch() override
    {
        if (launched.load()) return true;
        crashed.store(false);
        // Disable stdout/stderr capture: unhandled child output can fill the OS pipe and stall the worker.
        const bool ok = launchWorkerProcess(juce::File::getSpecialLocation(juce::File::currentExecutableFile),
                                            commandLineUID, 0, 0);
        launched.store(ok);
        return ok;
    }

    bool sendScanRequest(const juce::String& formatName, const juce::String& fileOrIdentifier, int requestID) override
    {
        juce::XmlElement message("SCAN");
        message.setAttribute("id", requestID);
        message.setAttribute("type", formatName);
        message.setAttribute("file", fileOrIdentifier);
        return sendMessageToWorker(serialiseScanMessage(message));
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
        launched.store(false);
        killWorkerProcess();
        const juce::ScopedLock lock(replyLock);
        replies.clear();
    }

private:
    void handleMessageFromWorker(const juce::MemoryBlock& mb) override
    {
        if (auto xml = juce::parseXML(mb.toString()))
        {
            if (xml->hasTagName("FOUND"))
            {
                const juce::ScopedLock lock(replyLock);
                replies.add(xml.release());
            }
        }
    }

    void handleConnectionLost() override { crashed.store(true); }

    std::atomic<bool> launched { false };
    std::atomic<bool> crashed { false };
    juce::CriticalSection replyLock;
    juce::OwnedArray<juce::XmlElement> replies;
};

#if JUCE_MAC
void killWithoutMercy(int)
{
    kill(getpid(), SIGKILL);
}

void setupSignalHandling()
{
    const int signals[] = { SIGFPE, SIGILL, SIGSEGV, SIGBUS, SIGABRT };
    for (int sig : signals)
    {
        ::signal(sig, killWithoutMercy);
        ::siginterrupt(sig, 1);
    }
}
#endif

class PluginScanWorker final : public juce::ChildProcessWorker, private juce::AsyncUpdater
{
public:
    PluginScanWorker()
    {
        juce::addDefaultFormatsToManager(pluginFormatManager);
    }

    void handleConnectionMade() override {}

    void handleConnectionLost() override
    {
        // Use _exit instead of std::exit so a plugin hung on the main thread holding a C++ or ObjC lock
        // cannot block the IPC thread from terminating the worker process on timeout or disconnect.
        _exit(0);
    }

private:
    void handleMessageFromCoordinator(const juce::MemoryBlock& mb) override
    {
        if (auto xml = juce::parseXML(mb.toString()))
        {
            pendingMessages.add(xml.release());
            triggerAsyncUpdate();
        }
    }

    void handleAsyncUpdate() override
    {
        while (pendingMessages.size() > 0)
            if (auto xml = std::unique_ptr<juce::XmlElement>(pendingMessages.removeAndReturn(0)))
                handleMessage(*xml);
    }

    void handleMessage(const juce::XmlElement& xml)
    {
        if (!xml.hasTagName("SCAN")) return;

        const int requestID = xml.getIntAttribute("id");
        const auto formatName = xml.getStringAttribute("type");
        const auto fileOrIdentifier = xml.getStringAttribute("file");

        juce::XmlElement result("FOUND");
        result.setAttribute("id", requestID);

        for (int i = 0; i < pluginFormatManager.getNumFormats(); ++i)
        {
            auto* format = pluginFormatManager.getFormat(i);
            if (format->getName() == formatName)
            {
                juce::OwnedArray<juce::PluginDescription> found;
                format->findAllTypesForFile(found, fileOrIdentifier);
                for (auto* pd : found)
                    result.addChildElement(pd->createXml().release());
                break;
            }
        }

        sendMessageToCoordinator(serialiseScanMessage(result));
    }

    juce::AudioPluginFormatManager pluginFormatManager;
    juce::OwnedArray<juce::XmlElement, juce::CriticalSection> pendingMessages;
};
}

OutOfProcessScanner::OutOfProcessScanner(tracktion::Engine& e, int perPluginTimeoutMs, WorkerFactory factory)
    : engine(e),
      timeoutMs(std::max(1, perPluginTimeoutMs)),
      workerFactory(factory ? std::move(factory) : [] { return std::make_unique<ChildWorkerSession>(); })
{}

OutOfProcessScanner::~OutOfProcessScanner()
{
    const juce::ScopedLock lock(scanMutex);
    resetWorker();
}

bool OutOfProcessScanner::shouldUseSeparateProcessToScan(juce::AudioPluginFormat& format,
                                                         const juce::String& fileOrIdentifier)
{
    const auto name = format.getName();
    // AUv3 plugins require an unblocked message thread during creation and cannot be scanned on the worker's main thread.
    if (name.containsIgnoreCase("AudioUnit"))
        return !requiresUnblockedMessageThread(format, fileOrIdentifier);

    return name.containsIgnoreCase("VST") || name.containsIgnoreCase("LADSPA");
}

bool OutOfProcessScanner::findPluginTypesFor(juce::AudioPluginFormat& format,
                                             juce::OwnedArray<juce::PluginDescription>& result,
                                             const juce::String& fileOrIdentifier)
{
    const juce::ScopedLock lock(scanMutex);

    if (shouldAbortScan()) return true;

    if (engine.getPluginManager().usesSeparateProcessForScanning()
        && shouldUseSeparateProcessToScan(format, fileOrIdentifier))
    {
        auto outcome = runSingleAttempt(format, fileOrIdentifier, result);

        // If the worker crashed, retry once with a fresh worker in case the preceding plugin corrupted it.
        // Do not retry on timeout: a hanging plugin would only double the stall.
        if (outcome == Outcome::crashed && !shouldAbortScan())
        {
            resetWorker();
            outcome = runSingleAttempt(format, fileOrIdentifier, result);
        }

        if (outcome == Outcome::succeeded)
        {
            keepUpdateTimesOfUnchangedPlugins(result);
            return true;
        }
        if (outcome == Outcome::aborted)
        {
            result.clear();
            return true; // Do not blacklist an innocent plugin when the user cancels or quits.
        }
        if (outcome == Outcome::launchFailed)
        {
            resetWorker();
            format.findAllTypesForFile(result, fileOrIdentifier);
            keepUpdateTimesOfUnchangedPlugins(result);
            return true;
        }

        // Timed out or crashed twice: terminate worker so the next plugin gets a clean process,
        // and return false so KnownPluginList blacklists this plugin.
        resetWorker();
        return false;
    }

    format.findAllTypesForFile(result, fileOrIdentifier);
    keepUpdateTimesOfUnchangedPlugins(result);
    return true;
}

OutOfProcessScanner::Outcome OutOfProcessScanner::runSingleAttempt(juce::AudioPluginFormat& format,
                                                                   const juce::String& fileOrIdentifier,
                                                                   juce::OwnedArray<juce::PluginDescription>& result)
{
    if (worker != nullptr && worker->hasCrashed())
        resetWorker();

    if (worker == nullptr)
        worker = workerFactory();

    if (worker == nullptr || !worker->launch())
        return Outcome::launchFailed;

    const int requestID = nextRequestId.fetch_add(1);
    if (shouldAbortScan())
    {
        resetWorker();
        return Outcome::aborted;
    }

    if (!worker->sendScanRequest(format.getName(), fileOrIdentifier, requestID))
        return worker->hasCrashed() ? Outcome::crashed : Outcome::launchFailed;

    const double startMs = juce::Time::getMillisecondCounterHiRes();
    for (;;)
    {
        if (auto reply = worker->popReply(requestID))
        {
            if (reply->hasTagName("FOUND"))
            {
                for (auto* child : reply->getChildIterator())
                {
                    juce::PluginDescription desc;
                    if (desc.loadFromXml(*child))
                    {
                        auto* added = new juce::PluginDescription(desc);
                        added->lastInfoUpdateTime = juce::Time::getCurrentTime();
                        result.add(added);
                    }
                }
                return Outcome::succeeded;
            }
        }

        if (worker->hasCrashed())
            return Outcome::crashed;

        if (shouldAbortScan())
        {
            resetWorker();
            return Outcome::aborted;
        }

        if (juce::Time::getMillisecondCounterHiRes() - startMs >= static_cast<double>(timeoutMs))
        {
            DBG("Plugin scan timed out after " + juce::String(timeoutMs) + " ms: " + fileOrIdentifier);
            resetWorker();
            return Outcome::timedOut;
        }

        juce::Thread::sleep(10);
    }
}

void OutOfProcessScanner::keepUpdateTimesOfUnchangedPlugins(juce::OwnedArray<juce::PluginDescription>& result) const
{
    for (const auto& existing : engine.getPluginManager().knownPluginList.getTypes())
        for (auto* desc : result)
            if (desc != nullptr
                && desc->isDuplicateOf(existing)
                && desc->lastFileModTime == existing.lastFileModTime
                && desc->version == existing.version)
                desc->lastInfoUpdateTime = existing.lastInfoUpdateTime;
}

void OutOfProcessScanner::scanFinished()
{
    const juce::ScopedLock lock(scanMutex);
    abortScan.store(false);
    resetWorker();

    if (auto callback = engine.getPluginManager().scanCompletedCallback)
        callback();
}

void OutOfProcessScanner::cancelScan()
{
    abortScan.store(true);
}

bool OutOfProcessScanner::shouldAbortScan() const
{
    return abortScan.load() || shouldExit();
}

void OutOfProcessScanner::resetWorker()
{
    if (worker != nullptr)
    {
        worker->terminate();
        worker.reset();
    }
}

void installOutOfProcessScanner(tracktion::Engine& engine, int perPluginTimeoutMs)
{
    auto scanner = std::make_unique<OutOfProcessScanner>(engine, perPluginTimeoutMs);
    auto* raw = scanner.get();
    auto& manager = engine.getPluginManager();
    manager.abortCurrentPluginScan = [raw] { raw->cancelScan(); };
    manager.knownPluginList.setCustomScanner(std::move(scanner));
}

bool startChildProcessPluginScan(const juce::String& commandLine)
{
    auto worker = std::make_unique<PluginScanWorker>();
    if (worker->initialiseFromCommandLine(commandLine, commandLineUID))
    {
       #if JUCE_MAC
        setupSignalHandling();
       #endif
        worker.release(); // Terminates via _exit(0) when coordinator disconnects.
        return true;
    }
    return false;
}
}

#include "AudioDiagnostics.h"
#include <algorithm>
#include <deque>
#if JUCE_MAC
 #include <CoreAudio/CoreAudio.h>
 #include <unistd.h>
#endif

namespace composer
{
namespace
{
constexpr double binMs = 0.05;
constexpr int keptSessions = 500;

juce::String ms(double value) { return juce::String(value, 1); }
}

AudioDiagnostics::AudioDiagnostics(juce::File logFile) : log(std::move(logFile)) {}

AudioDiagnostics::~AudioDiagnostics()
{
    finish();
    flush();
}

void AudioDiagnostics::update(const Device& device, const juce::String& projectName, const std::function<std::vector<Heavy>()>& heaviest)
{
    if (!started || !(device == current.device) || projectName != project)
    {
        const bool deviceChanged = started && !(device == current.device);
        startSession(device, projectName, !started ? "opened" : deviceChanged ? "device change" : "project change");
    }

    // The blocks since the last update: statistics, load and the worst overrun among them.
    double loadSum = 0;
    int counted = 0;
    float worstOverrun = 0;
    audioDiagnostics::probe.drain([&](const audioDiagnostics::Block& block)
    {
        addDuration(block.durationMs);
        if (block.budgetMs > 0)
        {
            loadSum += block.durationMs / block.budgetMs;
            ++counted;
            if (block.overrun()) worstOverrun = std::max(worstOverrun, block.durationMs);
        }
    });
    if (counted > 0)
    {
        const auto load = static_cast<float>(loadSum / counted);
        current.load = current.load ? *current.load * 0.7f + load * 0.3f : load;
    }

    const auto overrunsBefore = current.overruns;
    current.blocks = audioDiagnostics::probe.blocks.load() - blocksBase;
    current.overruns = audioDiagnostics::probe.overruns.load() - overrunsBase;
    const auto dropoutsBefore = current.driverDropouts.value_or(0);
    if (device.xruns && !xrunsBase) xrunsBase = *device.xruns; // the driver started reporting
    if (device.xruns && *device.xruns - *xrunsBase < dropoutsBefore) xrunsBase = *device.xruns - dropoutsBefore; // its counter restarted
    current.driverDropouts = device.xruns && xrunsBase ? std::optional<int>(*device.xruns - *xrunsBase) : std::nullopt;
    current.device.xruns = device.xruns; // the latest count: a Reset counts from here, not from the session's start
    updateStatistics();

    const auto record = [&](bool driver, double duration)
    {
        Event event { juce::Time::getCurrentTime(), driver, duration, heaviest ? heaviest() : std::vector<Heavy>() };
        if (event.heaviest.size() > 3) event.heaviest.resize(3);
        if (!event.heaviest.empty()) ++heaviestCounts[event.heaviest.front().plugin + " on " + event.heaviest.front().track];
        current.events.insert(current.events.begin(), std::move(event));
        if (current.events.size() > maxEvents) current.events.resize(maxEvents);
    };
    if (current.overruns > overrunsBefore) record(false, worstOverrun > 0 ? worstOverrun : current.worstMs);
    if (current.driverDropouts.value_or(0) > dropoutsBefore) record(true, 0);
}

void AudioDiagnostics::reset(const juce::String& reason)
{
    if (started) startSession(Device(current.device), juce::String(project), reason); // copies: the session is cleared first
}

void AudioDiagnostics::finish()
{
    if (started) writeSummary();
    started = false;
}

void AudioDiagnostics::startSession(const Device& device, const juce::String& projectName, const juce::String& reason)
{
    if (started) writeSummary();
    audioDiagnostics::probe.drain([](const audioDiagnostics::Block&) {}); // what belongs to the old session
    started = true;
    project = projectName;
    current = {};
    current.device = device;
    current.budgetMs = device.rate > 0 ? device.buffer * 1000.0 / device.rate : 0;
    current.since = juce::Time::getCurrentTime();
    current.sinceReason = reason;
    blocksBase = audioDiagnostics::probe.blocks.load();
    overrunsBase = audioDiagnostics::probe.overruns.load();
    xrunsBase = device.xruns;
    current.driverDropouts = device.xruns ? std::optional<int>(0) : std::nullopt;
    histogram.fill(0);
    histogramCount = 0;
    worst = 0;
    heaviestCounts.clear();
}

void AudioDiagnostics::addDuration(float duration)
{
    const auto bin = std::clamp(static_cast<int>(duration / binMs), 0, bins - 1);
    ++histogram[static_cast<size_t>(bin)];
    ++histogramCount;
    worst = std::max(worst, duration);
}

void AudioDiagnostics::updateStatistics()
{
    current.worstMs = worst;
    if (histogramCount == 0) return;
    const auto at = [&](double fraction)
    {
        const auto target = static_cast<std::uint64_t>(std::ceil(fraction * static_cast<double>(histogramCount)));
        std::uint64_t seen = 0;
        for (int i = 0; i < bins; ++i)
            if ((seen += histogram[static_cast<size_t>(i)]) >= std::max<std::uint64_t>(1, target))
                return std::min<double>((i + 0.5) * binMs, worst);
        return static_cast<double>(worst);
    };
    current.medianMs = at(0.5);
    current.p99Ms = at(0.99);
}

juce::String AudioDiagnostics::summaryLine() const
{
    juce::String most = "none";
    int best = 0;
    for (const auto& [name, count] : heaviestCounts)
        if (count > best) best = count, most = name;
    const auto when = [](juce::Time t) { return t.formatted("%Y-%m-%d %H:%M:%S"); };
    return when(current.since) + " to " + when(juce::Time::getCurrentTime()) + "\t" + (project.isEmpty() ? juce::String("Untitled") : project)
         + "\t" + current.device.name + "\t" + juce::String(juce::roundToInt(current.device.rate)) + " Hz\t" + juce::String(current.device.buffer) + " samples"
         + "\tblocks " + juce::String(static_cast<juce::int64>(current.blocks))
         + "\tdriver dropouts " + (current.driverDropouts ? juce::String(*current.driverDropouts) : juce::String("not reported"))
         + "\tengine overruns " + juce::String(static_cast<juce::int64>(current.overruns))
         + "\tblock ms median " + ms(current.medianMs) + " p99 " + ms(current.p99Ms) + " worst " + ms(current.worstMs)
         + "\theaviest " + most;
}

void AudioDiagnostics::writeSummary()
{
    if (current.blocks == 0 || log == juce::File()) return; // no playback: nothing to keep
    writer.addJob([file = log, line = summaryLine()]
    {
        juce::StringArray lines;
        if (file.existsAsFile()) lines.addLines(file.loadFileAsString());
        lines.removeEmptyStrings();
        lines.add(line);
        if (lines.size() > keptSessions) lines.removeRange(0, lines.size() - keptSessions);
        file.getParentDirectory().createDirectory();
        file.replaceWithText(lines.joinIntoString("\n") + "\n");
    });
}

void AudioDiagnostics::flush()
{
    while (writer.getNumJobs() > 0) juce::Thread::sleep(2);
}

std::vector<AudioDiagnostics::Heavy> heaviestPlugins(tracktion::Engine& engine, double budgetMs, int count)
{
    std::vector<AudioDiagnostics::Heavy> found;
    for (auto* edit : engine.getActiveEdits().getEdits())
        for (auto* plugin : tracktion::getAllPlugins(*edit, false))
        {
            if (plugin == nullptr || !plugin->shouldMeasureCpuUsage()) continue;
            const auto share = plugin->getCpuUsage(); // Tracktion caps it at the whole budget
            const auto timeMs = share * budgetMs;
            if (timeMs < 0.05) continue;
            auto* track = plugin->getOwnerTrack();
            found.push_back({ plugin->getName(), track != nullptr ? track->getName() : juce::String("Master"), timeMs, share >= 0.999 });
        }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.ms > b.ms; });
    if (static_cast<int>(found.size()) > count) found.resize(static_cast<size_t>(count));
    return found;
}

namespace
{
#if JUCE_MAC
// The HAL's processor overloads of one device, counted by a property listener (the notification Core Audio
// sends when a device misses its deadline). JUCE's own count stays unavailable in the pinned version: its processor
// never marks itself running, so getXRunCount() answers -1 on macOS. Listeners and counters live for the process,
// one per device ever watched, so a late notification never reaches freed memory.
std::optional<int> coreAudioOverloads(const juce::String& deviceName)
{
    if (deviceName.isEmpty()) return std::nullopt;
    AudioObjectPropertyAddress devicesAddress { kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &devicesAddress, 0, nullptr, &size) != noErr) return std::nullopt;
    std::vector<AudioObjectID> ids(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &devicesAddress, 0, nullptr, &size, ids.data()) != noErr) return std::nullopt;
    for (const auto id : ids)
    {
        AudioObjectPropertyAddress nameAddress { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        CFStringRef name = nullptr;
        UInt32 nameSize = sizeof(name);
        if (AudioObjectGetPropertyData(id, &nameAddress, 0, nullptr, &nameSize, &name) != noErr || name == nullptr) continue;
        const auto matches = juce::String::fromCFString(name) == deviceName;
        CFRelease(name);
        if (!matches) continue;
        struct Watch { AudioObjectID id; std::atomic<int> count { 0 }; };
        static std::deque<Watch> watches; // message thread only; never shrinks
        for (auto& w : watches)
            if (w.id == id) return w.count.load();
        auto& watch = watches.emplace_back();
        watch.id = id;
        AudioObjectPropertyAddress overload { kAudioDeviceProcessorOverload, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        const auto listener = [](AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* data) -> OSStatus
        { static_cast<Watch*>(data)->count.fetch_add(1, std::memory_order_relaxed); return noErr; };
        if (AudioObjectAddPropertyListener(id, &overload, listener, &watch) != noErr) { watches.pop_back(); return std::nullopt; }
        return 0;
    }
    return std::nullopt;
}
#endif
}

AudioDiagnostics::Device currentDevice(tracktion::Engine& engine)
{
    auto& manager = engine.getDeviceManager().deviceManager;
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr || !device->isOpen()) return {};
    const auto reported = device->getXRunCount();
    std::optional<int> xruns = reported >= 0 ? std::optional<int>(reported) : std::nullopt;
   #if JUCE_MAC
    // JUCE runs its callback on a private aggregate of the chosen devices, named after the process; the HAL reports
    // the overloads there.
    if (!xruns && manager.getCurrentAudioDeviceType() == "CoreAudio")
        if (!(xruns = coreAudioOverloads("_JucePrivateAggregateDevice_" + juce::String(static_cast<int>(getpid())))))
            xruns = coreAudioOverloads(manager.getAudioDeviceSetup().outputDeviceName);
   #endif
    return { device->getName(), device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(), xruns };
}

std::optional<float> diskLoad(tracktion::Engine& engine, double budgetMs)
{
    if (budgetMs <= 0) return std::nullopt;
    return static_cast<float>(engine.getAudioFileManager().cache.getCpuUsage().inSeconds() * 1000.0 / budgetMs);
}
}

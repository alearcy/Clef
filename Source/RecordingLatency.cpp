#include "RecordingLatency.h"
#include <algorithm>
#include <cmath>

namespace composer::recordingLatency
{
namespace te = tracktion;

namespace
{
// Tracktion's DeviceManager is the JUCE device callback but inherits it privately. A C-style cast is the one
// conversion the language allows to a private base; it lets a calibration detach and re-attach the engine.
juce::AudioIODeviceCallback* engineCallback(te::DeviceManager& devices) { return (juce::AudioIODeviceCallback*) &devices; }
}

juce::Array<int> rowSizes(const juce::Array<int>& available, int normal, int lowLatency)
{
    juce::Array<int> rows;
    for (int size : { 64, 128, 256, 512, 1024 })
        if (available.contains(size)) rows.addIfNotAlreadyThere(size);
    for (int size : { normal, lowLatency })
        if (size > 0) rows.addIfNotAlreadyThere(size);
    rows.sort();
    return rows;
}

Table::Table(juce::File file) : storage(std::move(file)) { load(); }

juce::String Table::key(const juce::String& device, double rate) { return device + "|" + juce::String(juce::roundToInt(rate)); }

std::optional<Correction> Table::get(const juce::String& device, double rate, int buffer) const
{
    if (auto found = entries.find(key(device, rate)); found != entries.end())
        if (auto row = found->second.find(buffer); row != found->second.end()) return row->second;
    return std::nullopt;
}

std::map<int, Correction> Table::rows(const juce::String& device, double rate) const
{
    if (auto found = entries.find(key(device, rate)); found != entries.end()) return found->second;
    return {};
}

void Table::set(const juce::String& device, double rate, int buffer, const Correction& correction)
{
    auto stored = correction;
    stored.samples = juce::jlimit(-manualLimit, manualLimit, stored.samples);
    entries[key(device, rate)][buffer] = stored;
    save();
}

void Table::clear(const juce::String& device, double rate, int buffer)
{
    if (auto found = entries.find(key(device, rate)); found != entries.end())
    {
        found->second.erase(buffer);
        if (found->second.empty()) entries.erase(found);
        save();
    }
}

void Table::reset(const juce::String& device, double rate)
{
    if (entries.erase(key(device, rate)) > 0) save();
}

void Table::load()
{
    entries.clear();
    const auto json = juce::JSON::parse(storage);
    auto* devices = json.getProperty("devices", {}).getArray();
    if (devices == nullptr) return;
    for (const auto& device : *devices)
    {
        const auto name = device.getProperty("device", {}).toString();
        const double rate = device.getProperty("rate", 0.0);
        auto* rows = device.getProperty("rows", {}).getArray();
        if (name.isEmpty() || rate <= 0 || rows == nullptr) continue;
        for (const auto& row : *rows)
        {
            const int buffer = row.getProperty("buffer", 0);
            if (buffer <= 0) continue;
            Correction correction;
            correction.samples = juce::jlimit(-manualLimit, manualLimit, (int) row.getProperty("samples", 0));
            correction.measured = row.getProperty("source", "").toString() == "measured";
            correction.date = juce::Time::fromISO8601(row.getProperty("date", "").toString());
            correction.spread = row.getProperty("spread", -1);
            entries[key(name, rate)][buffer] = correction;
        }
    }
}

void Table::save() const
{
    juce::Array<juce::var> devices;
    for (const auto& [deviceKey, rows] : entries)
    {
        auto device = std::make_unique<juce::DynamicObject>();
        device->setProperty("device", deviceKey.upToLastOccurrenceOf("|", false, false));
        device->setProperty("rate", deviceKey.fromLastOccurrenceOf("|", false, false).getIntValue());
        juce::Array<juce::var> list;
        for (const auto& [buffer, correction] : rows)
        {
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty("buffer", buffer);
            row->setProperty("samples", correction.samples);
            row->setProperty("source", correction.measured ? "measured" : "manual");
            row->setProperty("date", correction.date.toISO8601(true));
            if (correction.measured) row->setProperty("spread", correction.spread);
            list.add(juce::var(row.release()));
        }
        device->setProperty("rows", list);
        devices.add(juce::var(device.release()));
    }
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("version", 1);
    root->setProperty("devices", devices);
    storage.getParentDirectory().createDirectory();
    storage.replaceWithText(juce::JSON::toString(juce::var(root.release())));
}

juce::String Analysis::reason() const
{
    switch (status)
    {
        case Status::ok: return {};
        case Status::noSignal: return juce::String::fromUTF8("No signal \xe2\x80\x94 check the cable and the interface routing");
        case Status::clipped: return juce::String::fromUTF8("Signal clipped \xe2\x80\x94 lower the input gain");
        case Status::inverted: return "Inverted polarity";
        case Status::notRepeatable: return "Not repeatable (spread " + juce::String(spread) + " samples)";
    }
    return {};
}

Analysis analyse(const float* captured, int numSamples, const std::vector<int>& emitted, int window)
{
    Analysis result;
    if (captured == nullptr || emitted.empty()) return result;
    // The noise floor: the quietest stretch before the first impulse returns.
    double noise = 0;
    const int quiet = std::min(emitted.front(), numSamples);
    for (int i = 0; i < quiet; ++i) noise += (double) captured[i] * captured[i];
    noise = quiet > 0 ? std::sqrt(noise / quiet) : 0.0;
    const float floor = (float) std::max(1.0e-3, 10.0 * noise); // −60 dBFS or 20 dB above the noise
    std::vector<int> offsets;
    bool clipped = false, inverted = false;
    for (int start : emitted)
    {
        const int end = std::min(numSamples, start + window);
        if (start < 0 || start >= end) continue;
        int peak = start;
        for (int i = start; i < end; ++i)
            if (std::abs(captured[i]) > std::abs(captured[peak])) peak = i;
        if (std::abs(captured[peak]) < floor) continue;
        if (std::abs(captured[peak]) >= 0.891f) clipped = true; // −1 dBFS
        if (captured[peak] < 0) inverted = true;
        offsets.push_back(peak - start);
    }
    result.found = (int) offsets.size();
    if (offsets.size() != emitted.size()) { result.status = Analysis::Status::noSignal; return result; }
    std::sort(offsets.begin(), offsets.end());
    result.roundTrip = offsets[offsets.size() / 2];
    result.spread = offsets.back() - offsets.front();
    result.status = clipped ? Analysis::Status::clipped
                  : inverted ? Analysis::Status::inverted
                  : result.spread > 1 ? Analysis::Status::notRepeatable
                  : Analysis::Status::ok;
    return result;
}

LoopbackProbe::LoopbackProbe(int output, int input, double sampleRate, double seconds)
    : outputChannel(output), inputChannel(input)
{
    const int length = juce::roundToInt(sampleRate * seconds);
    captured.setSize(1, std::max(1, length));
    captured.clear();
    // First impulse after 0.3 s (the device settles), then every 0.4 s, ending 0.3 s before the capture does.
    for (int at = juce::roundToInt(sampleRate * 0.3); at < length - juce::roundToInt(sampleRate * 0.3); at += juce::roundToInt(sampleRate * 0.4))
        impulses.push_back(at);
}

void LoopbackProbe::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    // JUCE hands a callback only the active channels, in order: find the slots of the chosen ones.
    const auto slot = [](const juce::BigInteger& active, int channel)
    {
        if (!active[channel]) return -1;
        int index = 0;
        for (int i = 0; i < channel; ++i) if (active[i]) ++index;
        return index;
    };
    outputSlot = device ? slot(device->getActiveOutputChannels(), outputChannel) : -1;
    inputSlot = device ? slot(device->getActiveInputChannels(), inputChannel) : -1;
    missing.store(outputSlot < 0 || inputSlot < 0, std::memory_order_release);
}

void LoopbackProbe::audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                                     int numOutputs, int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr) juce::FloatVectorOperations::clear(outputs[c], numSamples);
    if (done.load(std::memory_order_relaxed)) return;
    const int start = written.load(std::memory_order_relaxed);
    const int length = captured.getNumSamples();
    const int count = std::min(numSamples, length - start);
    if (stopped.load(std::memory_order_acquire) || count <= 0 || outputSlot < 0 || inputSlot < 0
        || outputSlot >= numOutputs || inputSlot >= numInputs)
    {
        done.store(true, std::memory_order_release);
        return;
    }
    if (auto* out = outputs[outputSlot])
        for (int at : impulses)
            if (at >= start && at < start + count) out[at - start] = testLevel;
    if (const auto* in = inputs[inputSlot]) juce::FloatVectorOperations::copy(captured.getWritePointer(0, start), in, count);
    written.store(start + count, std::memory_order_release);
    if (start + count >= length) done.store(true, std::memory_order_release);
}

Corrections::Corrections(te::Engine& e, juce::File file) : engine(e), store(std::move(file))
{
    // Tracktion rebuilds its wave inputs after the JUCE device changes; both notify, apply() is idempotent.
    engine.getDeviceManager().addChangeListener(this);
    engine.getDeviceManager().deviceManager.addChangeListener(this);
}

Corrections::~Corrections()
{
    engine.getDeviceManager().removeChangeListener(this);
    engine.getDeviceManager().deviceManager.removeChangeListener(this);
}

juce::String Corrections::deviceName() const
{
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device ? device->getName() : juce::String();
}

double Corrections::sampleRate() const
{
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device ? device->getCurrentSampleRate() : 0.0;
}

int Corrections::bufferSize() const
{
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    return device ? device->getCurrentBufferSizeSamples() : 0;
}

std::optional<Correction> Corrections::current() const
{
    const auto name = deviceName();
    if (name.isEmpty()) return std::nullopt;
    return store.get(name, sampleRate(), bufferSize());
}

bool Corrections::uncalibratedBuffer() const
{
    const auto name = deviceName();
    return name.isNotEmpty() && !current() && store.hasAny(name, sampleRate());
}

double Corrections::adjustmentMs() const
{
    const double rate = sampleRate();
    if (rate <= 0) return 0.0;
    const auto correction = current();
    // Tracktion's adjustment moves a take earlier; a positive correction moves it later.
    return correction ? -correction->samples * 1000.0 / rate : 0.0;
}

void Corrections::apply()
{
    const double rate = sampleRate();
    if (rate <= 0) return;
    const double ms = adjustmentMs() + (extraAdjustmentMs ? extraAdjustmentMs() : 0.0);
    auto& devices = engine.getDeviceManager();
    for (int i = 0; i < devices.getNumWaveInDevices(); ++i)
        if (auto* input = devices.getWaveInDevice(i); input && !input->isTrackDevice() && input->getRecordAdjustmentMs() != ms)
            input->setRecordAdjustmentMs(ms);
}

std::vector<std::pair<int, juce::String>> activeChannels(juce::AudioIODevice& device, bool inputs)
{
    const auto names = inputs ? device.getInputChannelNames() : device.getOutputChannelNames();
    const auto active = inputs ? device.getActiveInputChannels() : device.getActiveOutputChannels();
    std::vector<std::pair<int, juce::String>> channels;
    for (int i = 0; i < names.size(); ++i)
        if (active[i]) channels.emplace_back(i, names[i]);
    return channels;
}

Calibration::Calibration(te::Engine& e, Corrections& c, int output, int input, const juce::Array<int>& buffers)
    : engine(e), corrections(c), outputChannel(output), inputChannel(input)
{
    for (int size : buffers) results.push_back({ size });
}

Calibration::~Calibration()
{
    onChange = nullptr; // the owner is going: restore the device without calling back
    if (active) finish({});
}

juce::Result Calibration::start()
{
    auto& devices = engine.getDeviceManager();
    auto* device = devices.deviceManager.getCurrentAudioDevice();
    if (device == nullptr || !device->isOpen()) return juce::Result::fail("No audio device is open.");
    if (!device->getActiveOutputChannels()[outputChannel] || !device->getActiveInputChannels()[inputChannel])
        return juce::Result::fail("Enable the chosen input and output in Audio settings first.");
    if (results.empty()) return juce::Result::fail("The device offers no buffer size to measure.");
    devices.deviceManager.getAudioDeviceSetup(original);
    deviceName = device->getName();
    active = started = true;
    corrections.calibrating = true;
    devices.deviceManager.removeAudioCallback(engineCallback(devices));
    devices.deviceManager.addChangeListener(this);
    next();
    return juce::Result::ok();
}

void Calibration::next()
{
    auto& manager = engine.getDeviceManager().deviceManager;
    while (++index < (int) results.size())
    {
        auto& row = results[(size_t) index];
        auto setup = original;
        setup.bufferSize = row.buffer;
        juce::String error;
        {
            const juce::ScopedValueSetter<bool> guard(switching, true);
            error = manager.setAudioDeviceSetup(setup, false);
            manager.dispatchPendingMessages();
        }
        auto* device = manager.getCurrentAudioDevice();
        if (device == nullptr || device->getName() != deviceName) { finish("The audio device changed; calibration stopped."); return; }
        if (error.isNotEmpty() || device->getCurrentBufferSizeSamples() != row.buffer)
        {
            row.state = Row::State::refused;
            row.refusal = "Buffer size refused by the device";
            continue;
        }
        row.state = Row::State::measuring;
        probe = std::make_unique<LoopbackProbe>(outputChannel, inputChannel, device->getCurrentSampleRate());
        manager.addAudioCallback(probe.get());
        if (onChange) onChange();
        startTimer(50);
        return;
    }
    finish({});
}

void Calibration::timerCallback()
{
    if (probe == nullptr || !probe->finished()) return;
    stopTimer();
    auto& manager = engine.getDeviceManager().deviceManager;
    manager.removeAudioCallback(probe.get());
    auto& row = results[(size_t) index];
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr || probe->channelsMissing() || probe->captureLength() < probe->capture().getNumSamples())
    {
        probe.reset();
        finish("The audio device stopped; calibration stopped.");
        return;
    }
    // The capture is complete and the probe is detached: analyse here, never in the audio callback.
    const auto analysis = analyse(probe->capture().getReadPointer(0), probe->captureLength(), probe->emitted(),
                                  juce::roundToInt(device->getCurrentSampleRate() * 0.1));
    probe.reset();
    row.spread = analysis.spread;
    if (analysis.status == Analysis::Status::ok)
    {
        row.state = Row::State::measured;
        row.correction = correctionFor(device->getInputLatencyInSamples(), device->getOutputLatencyInSamples(), analysis.roundTrip);
        if (std::abs(row.correction) > manualLimit) { row.state = Row::State::refused; row.refusal = "Correction out of range"; }
    }
    else
    {
        row.state = Row::State::refused;
        row.refusal = analysis.reason();
    }
    next();
}

void Calibration::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (switching || !active) return;
    auto* device = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    if (device == nullptr || device->getName() != deviceName || !device->isOpen())
        finish("The audio device changed; calibration stopped.");
}

void Calibration::finish(const juce::String& message)
{
    if (!active) return;
    stopTimer();
    auto& devices = engine.getDeviceManager();
    if (probe) { probe->stop(); devices.deviceManager.removeAudioCallback(probe.get()); probe.reset(); }
    devices.deviceManager.removeChangeListener(this);
    if (message.isNotEmpty())
    {
        failure = message;
        for (auto& row : results) row = { row.buffer }; // keeps nothing
    }
    for (auto& row : results)
        if (row.state == Row::State::measuring || row.state == Row::State::waiting)
            row.state = Row::State::waiting;
    // The original setup comes back with Tracktion's callback, which prepares its graph again.
    auto* device = devices.deviceManager.getCurrentAudioDevice();
    if (device != nullptr && device->getName() == deviceName) devices.deviceManager.setAudioDeviceSetup(original, false);
    devices.deviceManager.addAudioCallback(engineCallback(devices));
    devices.deviceManager.dispatchPendingMessages();
    devices.dispatchPendingUpdates();
    corrections.calibrating = false;
    active = false;
    corrections.apply();
    if (onChange) onChange();
}
}

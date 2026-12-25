#include "MonitorFx.h"
#include "AudioDiagnosticsProbe.h"
#include "PluginWindow.h"
#include "AudioGuard.h"

namespace composer
{
namespace te = tracktion;

juce::String MonitorFx::Pair::label() const
{
    const auto channels = juce::String(index * 2 + 1) + "-" + juce::String(index * 2 + 2);
    return available ? "Outputs " + channels : device + " " + channels;
}

// One route per enabled pair, with one stage per active plugin. Buffers are sized on the message
// thread so the audio thread never allocates. Once published, only the callback touches a snapshot;
// the message thread frees it after it has been replaced and no callback block can still read it.
struct MonitorFx::Snapshot
{
    struct Stage { juce::AudioPluginInstance* plugin = nullptr; juce::AudioBuffer<float> scratch; };
    struct Route { int left = 0; std::vector<Stage> stages; juce::AudioBuffer<float> work; };
    int source = -1; // The master's left channel.
    std::vector<Route> routes;
    juce::AudioBuffer<float> input;
    std::vector<std::shared_ptr<juce::AudioPluginInstance>> keep;
    juce::MidiBuffer midi;
    int blockSize = 0;
};

struct MonitorFx::Processor final : juce::AudioProcessor
{
    // F14: the callback never waits. It reads the published snapshot through an atomic pointer and
    // counts its blocks: `blocks` is odd while processBlock runs. A snapshot replaced when the count
    // was even, or once it has moved on, is read by no block (MonitorFx::collect).
    std::atomic<Snapshot*> current { nullptr };
    std::atomic<std::uint64_t> blocks { 0 };

    const juce::String getName() const override { return "Monitor FX"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        blocks.fetch_add(1);
        process(buffer, current.load());
        blocks.fetch_add(1);
        // F18: the last stage before the hardware, whether Monitor is on or off. Plugin nodes are already
        // guarded; this catches what reaches the device by any other path (a Monitor FX plugin, a damaged file).
        bool found = false;
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            if (auto* data = buffer.getWritePointer(c)) found = audioGuard::clean(data, buffer.getNumSamples()) || found;
        if (found) audioGuard::report(audioGuard::deviceOutput);
    }
    static void process(juce::AudioBuffer<float>& buffer, Snapshot* snapshot)
    {
        // Monitor off (no routes): the master stays on its own route, untouched.
        if (snapshot == nullptr || snapshot->blockSize <= 0 || snapshot->routes.empty()) return;
        const auto channel = [&buffer](int index) { return index >= 0 && index < buffer.getNumChannels() ? buffer.getWritePointer(index) : nullptr; };
        float* sourceLeft = channel(snapshot->source);
        float* sourceRight = channel(snapshot->source + 1);
        if (sourceLeft == nullptr || sourceRight == nullptr) return;
        const int total = buffer.getNumSamples();
        // Tracktion caps device blocks at its prepared size; chunk anyway in case a plugin was
        // prepared for a smaller block before the device change reached the message thread.
        for (int start = 0; start < total; start += snapshot->blockSize)
        {
            const int length = std::min(snapshot->blockSize, total - start);
            snapshot->input.copyFrom(0, 0, sourceLeft + start, length);
            snapshot->input.copyFrom(1, 0, sourceRight + start, length);
            // The master's own pair is replaced by its route; other pairs receive it on top of any
            // track routed straight to them.
            juce::FloatVectorOperations::clear(sourceLeft + start, length);
            juce::FloatVectorOperations::clear(sourceRight + start, length);
            for (auto& route : snapshot->routes)
            {
                float* left = channel(route.left);
                float* right = channel(route.left + 1);
                if (left == nullptr || right == nullptr) continue;
                route.work.copyFrom(0, 0, snapshot->input, 0, 0, length);
                route.work.copyFrom(1, 0, snapshot->input, 1, 0, length);
                for (auto& stage : route.stages)
                {
                    auto& scratch = stage.scratch;
                    for (int c = 0; c < scratch.getNumChannels(); ++c) scratch.clear(c, 0, length);
                    scratch.copyFrom(0, 0, route.work, 0, 0, length);
                    scratch.copyFrom(1, 0, route.work, 1, 0, length);
                    juce::AudioBuffer<float> block(scratch.getArrayOfWritePointers(), scratch.getNumChannels(), length);
                    snapshot->midi.clear();
                    {
                        const audioDiagnostics::PluginTimer timer(stage.plugin);
                        stage.plugin->processBlock(block, snapshot->midi);
                    }
                    route.work.copyFrom(0, 0, scratch, 0, 0, length);
                    route.work.copyFrom(1, 0, scratch, 1, 0, length);
                }
                // F18: an invalid sample from this chain stays out of the tracks routed straight to the pair.
                bool found = false;
                for (int c = 0; c < 2; ++c) found = audioGuard::clean(route.work.getWritePointer(c), length) || found;
                if (found) audioGuard::report(audioGuard::deviceOutput);
                juce::FloatVectorOperations::add(left + start, route.work.getReadPointer(0), length);
                juce::FloatVectorOperations::add(right + start, route.work.getReadPointer(1), length);
            }
        }
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

struct MonitorFx::EditorWindow final : PluginWindow
{
    EditorWindow(MonitorFx& o, juce::AudioPluginInstance& p, const juce::String& title)
        : PluginWindow(title, juce::Colours::black, [&o](const juce::KeyPress& key) { return o.forwardKey && o.forwardKey(key); }, Size::ownSize),
          owner(o), plugin(p)
    {
        auto* editor = plugin.hasEditor() ? plugin.createEditorAndMakeActive() : nullptr;
        if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor(plugin);
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
        centreOnDisplay(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override
    {
        juce::Component::SafePointer<EditorWindow> safe(this);
        juce::MessageManager::callAsync([safe] { if (safe) safe->owner.closeEditor(&safe->plugin); });
    }
    MonitorFx& owner;
    juce::AudioPluginInstance& plugin;
};

MonitorFx::MonitorFx(te::Engine& e, std::function<int()> master, std::function<double()> extraWaveAdjustment)
    : engine(e), masterPair(std::move(master)), extraWaveAdjustmentMs(std::move(extraWaveAdjustment))
{
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free && std::atomic<Snapshot*>::is_always_lock_free);
    auto created = std::make_unique<Processor>();
    processor = created.get();
    engine.getDeviceManager().setGlobalOutputAudioProcessor(std::move(created));
    load();
    engine.getDeviceManager().deviceManager.addChangeListener(this);
    engine.getDeviceManager().addChangeListener(this);
    refreshDevice();
    schedule();
}
MonitorFx::~MonitorFx()
{
    stopTimer();
    engine.getDeviceManager().deviceManager.removeChangeListener(this);
    engine.getDeviceManager().removeChangeListener(this);
    save();
    editors.clear();
    // Tracktion swaps the processor out under the device's callback lock, so no block runs past here.
    engine.getDeviceManager().setGlobalOutputAudioProcessor(nullptr);
    processor = nullptr;
    retired.clear();
    live.reset();
    chains.clear();
}
void MonitorFx::changeListenerCallback(juce::ChangeBroadcaster*) { refreshDevice(); }
void MonitorFx::timerCallback()
{
    if (formatPending || (masterPair ? masterPair() : -1) != publishedMaster) publish();
    else collect();
    schedule();
}
void MonitorFx::schedule()
{
    const int interval = formatPending || !retired.empty() ? 10 : 500;
    if (getTimerInterval() != interval) startTimer(interval);
}
void MonitorFx::swapIn(std::unique_ptr<Snapshot> next)
{
    if (processor != nullptr) processor->current.store(next.get());
    // Read after the store: a block that starts later reads `next`.
    if (live != nullptr) retired.push_back({ std::move(live), processor != nullptr ? processor->blocks.load() : 0 });
    live = std::move(next);
    collect();
}
bool MonitorFx::collect()
{
    // The snapshot and the plugins it keeps are destroyed here, on the message thread.
    const auto now = processor != nullptr ? processor->blocks.load() : 0;
    std::erase_if(retired, [now](const Retired& r) { return r.blocks % 2 == 0 || now != r.blocks; });
    return retired.empty();
}

std::vector<MonitorFx::Pair> MonitorFx::pairs() const
{
    std::vector<Pair> result;
    for (int i = activePairs.findNextSetBit(0); i >= 0; i = activePairs.findNextSetBit(i + 1)) result.push_back({ device, i, true });
    for (const auto& [key, value] : chains)
        if (!present(key)) result.push_back({ key.device, key.index, false });
    return result;
}
juce::String MonitorFx::pluginAt(const void* address) const
{
    for (const auto& [key, value] : chains)
        for (const auto& slot : value.slots)
            if (slot.instance != nullptr && slot.instance.get() == address) return slot.description.name;
    return {};
}
MonitorFx::Chain* MonitorFx::find(const Pair& pair)
{
    const auto found = chains.find(pair);
    return found == chains.end() ? nullptr : &found->second;
}
const MonitorFx::Chain* MonitorFx::chain(const Pair& pair) const
{
    const auto found = chains.find(pair);
    return found == chains.end() ? nullptr : &found->second;
}
void MonitorFx::instantiate(Slot& slot)
{
    if (slot.instance != nullptr || preparedRate <= 0 || preparedBlock <= 0) return;
    juce::String error;
    // D88: a quarantined plugin is loaded nowhere, the monitor chain included.
    if (engine.getEngineBehaviour().isPluginDisabled(te::createIdentifierString(slot.description))) { slot.error = "Quarantined"; return; }
    auto created = engine.getPluginManager().createPluginInstance(slot.description, preparedRate, preparedBlock, error);
    if (created == nullptr) { slot.error = error.isEmpty() ? "Plugin unavailable" : error; return; }
    created->enableAllBuses();
    auto layout = created->getBusesLayout();
    if (!layout.inputBuses.isEmpty()) layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    if (!layout.outputBuses.isEmpty()) layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    created->setBusesLayout(layout);
    if (slot.state.getSize() > 0) created->setStateInformation(slot.state.getData(), static_cast<int>(slot.state.getSize()));
    created->setRateAndBufferSizeDetails(preparedRate, preparedBlock);
    created->prepareToPlay(preparedRate, preparedBlock);
    slot.error = {};
    slot.instance = std::move(created);
}
void MonitorFx::publish()
{
    const int master = masterPair ? masterPair() : -1;
    publishedMaster = master;
    if (formatPending)
    {
        // Nothing processes while the plugins are re-prepared for the new format: the master plays on
        // its own route. They are re-prepared only once no callback block can reach them; until then
        // the timer retries.
        swapIn(nullptr);
        if (!collect())
        {
            applyCompensation();
            schedule();
            return;
        }
        for (auto& [key, value] : chains)
            for (auto& slot : value.slots)
                if (present(key) && slot.instance != nullptr && preparedRate > 0 && preparedBlock > 0)
                {
                    slot.instance->releaseResources();
                    slot.instance->setRateAndBufferSizeDetails(preparedRate, preparedBlock);
                    slot.instance->prepareToPlay(preparedRate, preparedBlock);
                }
        formatPending = false;
    }
    auto next = std::make_unique<Snapshot>();
    next->blockSize = preparedBlock;
    next->midi.ensureSize(256);
    next->source = master >= 0 && activePairs[master] ? master * 2 : -1;
    next->input.setSize(2, std::max(1, preparedBlock));
    if (monitorOn && next->source >= 0)
        for (int i = activePairs.findNextSetBit(0); i >= 0; i = activePairs.findNextSetBit(i + 1))
        {
            Snapshot::Route route;
            route.left = i * 2;
            route.work.setSize(2, std::max(1, preparedBlock));
            if (auto* target = find({ device, i, true }))
                for (auto& slot : target->slots)
                {
                    if (slot.bypassed || slot.instance == nullptr) continue;
                    Snapshot::Stage stage;
                    stage.plugin = slot.instance.get();
                    const int channels = std::max({ 2, slot.instance->getTotalNumInputChannels(), slot.instance->getTotalNumOutputChannels() });
                    stage.scratch.setSize(channels, std::max(1, preparedBlock));
                    route.stages.push_back(std::move(stage));
                    next->keep.push_back(slot.instance);
                }
            next->routes.push_back(std::move(route));
        }
    swapIn(std::move(next));
    applyCompensation();
    schedule();
}
void MonitorFx::refreshDevice()
{
    auto* current = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
    const auto name = current != nullptr ? current->getName() : juce::String();
    juce::BigInteger pairsNow;
    if (current != nullptr)
    {
        // shortcut: an odd last channel has no pair and gets no chain; add mono chains if needed.
        const auto active = current->getActiveOutputChannels();
        const int pairCount = current->getOutputChannelNames().size() / 2;
        for (int i = 0; i < pairCount; ++i) pairsNow.setBit(i, active[i * 2] || active[i * 2 + 1]);
    }
    const double rate = current != nullptr ? current->getCurrentSampleRate() : 0.0;
    const int block = current != nullptr ? current->getCurrentBufferSizeSamples() : 0;
    // Loaded plugins are re-prepared by publish, once no callback can reach them.
    if (rate != preparedRate || block != preparedBlock) formatPending = true;
    device = name; activePairs = pairsNow; preparedRate = rate; preparedBlock = block;
    for (auto& [key, value] : chains)
        for (auto& slot : value.slots)
        {
            const bool here = present(key);
            if (!here && slot.instance != nullptr)
            {
                // A pair that left keeps its chain and its plugin state until the device returns.
                closeEditor(slot.instance.get());
                slot.state.reset();
                slot.instance->getStateInformation(slot.state);
                slot.instance.reset(); // A snapshot still holding it keeps it alive until retired.
            }
            else if (here) instantiate(slot);
        }
    publish();
    if (onChanged) onChanged();
}
juce::Result MonitorFx::addPlugin(const Pair& pair, const juce::PluginDescription& description, int beforeSlot)
{
    if (description.isInstrument) return juce::Result::fail("Monitor FX takes audio effects only.");
    Slot slot;
    slot.description = description;
    if (present(pair))
    {
        instantiate(slot);
        if (slot.instance == nullptr && slot.error.isNotEmpty())
            return juce::Result::fail("Could not load " + description.name + ": " + slot.error);
    }
    auto& target = chains[pair];
    const auto at = beforeSlot < 0 || beforeSlot > static_cast<int>(target.slots.size())
        ? target.slots.end() : target.slots.begin() + beforeSlot;
    target.slots.insert(at, std::move(slot));
    changed();
    return juce::Result::ok();
}
void MonitorFx::removePlugin(const Pair& pair, int slot)
{
    auto* target = find(pair);
    if (target == nullptr || !juce::isPositiveAndBelow(slot, static_cast<int>(target->slots.size()))) return;
    closeEditor(target->slots[static_cast<size_t>(slot)].instance.get());
    target->slots.erase(target->slots.begin() + slot);
    changed();
}
void MonitorFx::movePlugin(const Pair& pair, int slot, int delta)
{
    auto* target = find(pair);
    const int to = slot + delta;
    if (target == nullptr || !juce::isPositiveAndBelow(slot, static_cast<int>(target->slots.size()))
        || !juce::isPositiveAndBelow(to, static_cast<int>(target->slots.size()))) return;
    std::swap(target->slots[static_cast<size_t>(slot)], target->slots[static_cast<size_t>(to)]);
    changed();
}
void MonitorFx::movePluginTo(const Pair& pair, int from, int to)
{
    auto* target = find(pair);
    const int count = target != nullptr ? static_cast<int>(target->slots.size()) : 0;
    if (!juce::isPositiveAndBelow(from, count) || to < 0 || to > count || to == from || to == from + 1) return;
    auto moved = std::move(target->slots[static_cast<size_t>(from)]);
    target->slots.erase(target->slots.begin() + from);
    target->slots.insert(target->slots.begin() + (to > from ? to - 1 : to), std::move(moved));
    changed();
}
void MonitorFx::setSlotBypassed(const Pair& pair, int slot, bool value)
{
    auto* target = find(pair);
    if (target == nullptr || !juce::isPositiveAndBelow(slot, static_cast<int>(target->slots.size()))) return;
    target->slots[static_cast<size_t>(slot)].bypassed = value;
    changed();
}
juce::String MonitorFx::pairName(const Pair& pair) const
{
    const auto* target = chain(pair);
    return target != nullptr && target->name.isNotEmpty() ? target->name : pair.label();
}
void MonitorFx::setPairName(const Pair& pair, const juce::String& name)
{
    // The default label is not stored, so a device rename does not leave a stale copy.
    chains[pair].name = name.trim() == pair.label() ? juce::String() : name.trim();
    changed();
}
void MonitorFx::setEnabled(bool value)
{
    monitorOn = value;
    changed();
}
juce::Result MonitorFx::showEditor(const Pair& pair, int slot)
{
    auto* target = find(pair);
    if (target == nullptr || !juce::isPositiveAndBelow(slot, static_cast<int>(target->slots.size())))
        return juce::Result::fail("Monitor FX slot no longer exists.");
    auto& entry = target->slots[static_cast<size_t>(slot)];
    if (entry.instance == nullptr)
        return juce::Result::fail(entry.description.name + " is not loaded: its output pair is unavailable.");
    auto& window = editors[entry.instance.get()];
    if (window == nullptr) window = std::make_unique<EditorWindow>(*this, *entry.instance, entry.description.name + " — " + pairName(pair));
    window->toFront(true);
    return juce::Result::ok();
}
void MonitorFx::closeEditor(const juce::AudioPluginInstance* plugin)
{
    if (plugin == nullptr) return;
    const auto found = editors.find(plugin);
    if (found == editors.end()) return;
    editors.erase(found);
    save(); // Parameter edits made in the editor reach the settings when it closes.
}
int MonitorFx::latencySamples(const Pair& pair) const
{
    const auto* target = chain(pair);
    if (target == nullptr) return 0;
    int total = 0;
    for (const auto& slot : target->slots)
        if (!slot.bypassed && slot.instance != nullptr) total += slot.instance->getLatencySamples();
    return total;
}
double MonitorFx::compensationSeconds() const
{
    if (!monitorOn || preparedRate <= 0) return 0.0;
    int latest = 0;
    for (const auto& [key, value] : chains)
        if (present(key)) latest = std::max(latest, latencySamples(key));
    return latest / preparedRate;
}
void MonitorFx::applyCompensation()
{
    // The composer plays against what they hear, which is late by the chain's latency: takes move
    // earlier by the same amount. Hardware wave inputs combine this with the D137 calibration offset.
    const double monitorMs = compensationSeconds() * 1000.0;
    const double waveMs = monitorMs + (extraWaveAdjustmentMs ? extraWaveAdjustmentMs() : 0.0);
    auto& devices = engine.getDeviceManager();
    for (auto* input : devices.getWaveInputDevices())
        if (input != nullptr && !input->isTrackDevice() && input->getRecordAdjustmentMs() != waveMs)
            input->setRecordAdjustmentMs(waveMs);
    for (auto& input : devices.getMidiInDevices())
        if (input != nullptr && input->getManualAdjustmentMs() != -monitorMs)
            input->setManualAdjustmentMs(-monitorMs);
}
void MonitorFx::changed()
{
    // A pair with nothing to remember (unnamed, no slots) leaves the settings.
    std::erase_if(chains, [](const auto& c) { return c.second.slots.empty() && c.second.name.isEmpty(); });
    publish();
    save();
    if (onChanged) onChanged();
}
void MonitorFx::save()
{
    juce::XmlElement root("MONITORFX");
    root.setAttribute("on", monitorOn);
    for (auto& [key, value] : chains)
    {
        auto* chainXml = root.createNewChildElement("CHAIN");
        chainXml->setAttribute("device", key.device);
        chainXml->setAttribute("pair", key.index);
        chainXml->setAttribute("name", value.name);
        for (auto& slot : value.slots)
        {
            if (slot.instance != nullptr) { slot.state.reset(); slot.instance->getStateInformation(slot.state); }
            auto* slotXml = chainXml->createNewChildElement("SLOT");
            slotXml->setAttribute("bypassed", slot.bypassed);
            slotXml->setAttribute("state", slot.state.toBase64Encoding());
            slotXml->addChildElement(slot.description.createXml().release());
        }
    }
    auto& properties = engine.getPropertyStorage().getPropertiesFile();
    properties.setValue(settingsKey, &root);
    properties.saveIfNeeded();
}
void MonitorFx::load()
{
    const auto root = engine.getPropertyStorage().getPropertiesFile().getXmlValue(settingsKey);
    if (root == nullptr || !root->hasTagName("MONITORFX")) return;
    monitorOn = root->getBoolAttribute("on");
    for (auto* chainXml : root->getChildWithTagNameIterator("CHAIN"))
    {
        Pair key { chainXml->getStringAttribute("device"), std::max(0, chainXml->getIntAttribute("pair")), false };
        Chain value;
        value.name = chainXml->getStringAttribute("name");
        for (auto* slotXml : chainXml->getChildWithTagNameIterator("SLOT"))
        {
            Slot slot;
            const auto* plugin = slotXml->getChildByName("PLUGIN");
            if (plugin == nullptr || !slot.description.loadFromXml(*plugin)) continue;
            slot.bypassed = slotXml->getBoolAttribute("bypassed");
            slot.state.fromBase64Encoding(slotXml->getStringAttribute("state"));
            value.slots.push_back(std::move(slot));
        }
        if (!value.slots.empty() || value.name.isNotEmpty()) chains[key] = std::move(value);
    }
}
}

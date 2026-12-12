#pragma once
#include "HostedInstrumentChecks.h"
#include "MonitorGainEffect.h"
#include "MainComponent.h"

namespace composer
{
namespace quarantineFixture
{
// A loaded plugin replaces its slot's description with its own, so each fixture reports the one
// it was installed under.
struct Gain final : juce::AudioPluginInstance
{
    explicit Gain(juce::PluginDescription d) : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
        described(std::move(d)) {}
    juce::PluginDescription described;
    float gain = 4.0f;
    void fillInPluginDescription(juce::PluginDescription& d) const override { d = described; }
    const juce::String getName() const override { return described.name; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { audio.applyGain(gain); }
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
    void getStateInformation(juce::MemoryBlock& block) override { block.replaceAll(&gain, sizeof(gain)); }
    void setStateInformation(const void* data, int size) override
    { if (size == static_cast<int>(sizeof(gain))) std::memcpy(&gain, data, sizeof(gain)); }
};
struct Tone : HeldNoteInstrument
{
    juce::PluginDescription described;
    void fillInPluginDescription(juce::PluginDescription& d) const override { d = described; }
    const juce::String getName() const override { return described.name; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events) override
    {
        HeldNoteInstrument::processBlock(audio, events);
        if (held)
            for (int c = 0; c < audio.getNumChannels(); ++c)
                juce::FloatVectorOperations::fill(audio.getWritePointer(c), 0.125f, audio.getNumSamples());
    }
};
}

// D88: plugin quarantine. Fake plugins stand in for hosted ones: an audible instrument, a gain effect
// whose gain is its state, one that never loads and one whose file is gone.
inline void checkQuarantine(const juce::File& directory)
{
    auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
    using Gain = quarantineFixture::Gain;
    using Tone = quarantineFixture::Tone;
    const auto settings = directory.getChildFile("Quarantine");
    const auto installed = [&](const juce::String& name)
    {
        const auto file = directory.getChildFile(name + ".vst3");
        file.create();
        return file.getFullPathName();
    };
    juce::PluginDescription instrument, gain, broken, gone;
    HeldNoteInstrument().fillInPluginDescription(instrument);
    instrument.name = "D88 instrument"; instrument.fileOrIdentifier = installed("D88Instrument");
    instrument.uniqueId = instrument.deprecatedUid = 0xD881;
    MonitorGainEffect().fillInPluginDescription(gain);
    gain.name = "D88 gain"; gain.fileOrIdentifier = installed("D88Gain"); gain.uniqueId = gain.deprecatedUid = 0xD882;
    broken = gain; broken.name = "D88 broken"; broken.fileOrIdentifier = installed("D88Broken"); broken.uniqueId = broken.deprecatedUid = 0xD883;
    gone = gain; gone.name = "D88 gone"; gone.fileOrIdentifier = directory.getChildFile("D88Gone.vst3").getFullPathName();
    gone.uniqueId = gone.deprecatedUid = 0xD884;
    const auto brokenId = tracktion::createIdentifierString(broken);
    juce::String gainId, instrumentId; // read from the slots: a loaded fixture describes itself

    bool brokenLoads = false;
    const auto install = [&](tracktion::Engine& engine)
    {
        // The scan results a real launch reads back from its settings.
        for (const auto& d : { instrument, gain, broken }) engine.getPluginManager().knownPluginList.addType(d);
        engine.getPluginManager().createPluginInstance = [&](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        {
            if (d.name == "D88 instrument") { auto tone = std::make_unique<Tone>(); tone->described = d; return tone; }
            if (d.name == "D88 gain" || (d.name == "D88 broken" && brokenLoads)) return std::make_unique<Gain>(d);
            return {};
        };
    };
    const auto hosted = [](tracktion::Engine& engine, const juce::String& name) -> tracktion::ExternalPlugin*
    {
        for (auto* track : tracktion::getAudioTracks(*engine.getActiveEdits().getEdits()[0]))
            for (auto* plugin : track->pluginList)
                if (auto* external = dynamic_cast<tracktion::ExternalPlugin*>(plugin); external != nullptr && external->desc.name == name)
                    return external;
        return nullptr;
    };
    const auto savedPlugin = [](const juce::File& file, const juce::String& name)
    {
        juce::String found;
        std::function<void(const juce::XmlElement&)> walk = [&](const juce::XmlElement& element)
        {
            if (element.hasTagName("PLUGIN") && element.getStringAttribute("name") == name) found = element.toString();
            for (auto* child : element.getChildIterator()) walk(*child);
        };
        if (const auto xml = juce::parseXML(projectPackage::editFile(file))) walk(*xml);
        return found;
    };
    const auto document = directory.getChildFile("Quarantine.composer"), again = directory.getChildFile("QuarantineAgain.composer");
    juce::File cache;
    {
        ProjectSession session(settings);
        auto& engine = *tracktion::Engine::getEngines()[0];
        install(engine);
        cache = engine.getPropertyStorage().getAppCacheFolder();
        tracktion::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2; params.sampleRate = 48000; params.blockSize = 128;
        auto& audioIO = engine.getDeviceManager().getHostedAudioDeviceInterface();
        audioIO.initialise(params);
        audioIO.prepareToPlay(params.sampleRate, params.blockSize);
        check(session.initialisePlayback().wasOk(), "D88: prepare the software device");
        juce::AudioBuffer<float> buffer(2, params.blockSize);
        juce::MidiBuffer midi;
        const auto peak = [&]
        {
            check(session.seek(0).wasOk() && session.play().wasOk(), "D88: play");
            float result = 0;
            for (int i = 0; i < 24; ++i)
            {
                buffer.clear(); midi.clear(); audioIO.processBlock(buffer, midi);
                result = std::max(result, buffer.getMagnitude(0, 0, buffer.getNumSamples()));
            }
            session.stop();
            return result;
        };
        juce::StringArray reported;
        session.onPluginQuarantined = [&](const juce::String& text) { reported.add(text); };

        std::vector<juce::ValueTree> notes;
        check(session.loadInstrument(instrument).wasOk() && session.addNotes({{0, 8, 60, 100}}, notes).wasOk(), "D88: audible fixture");
        const auto track = session.selectedTrackIdentity();
        const float dry = peak();
        check(dry > 0.01f, "D88: the instrument sounds");
        check(session.loadEffect(gain, track, -1).wasOk(), "D88: load a healthy effect");
        session.settlePluginLoads();
        check(session.quarantinedPlugins().empty() && reported.isEmpty(), "D88: a plugin that loads is not quarantined");
        dynamic_cast<Gain&>(*hosted(engine, "D88 gain")->getAudioPluginInstance()).gain = 2.0f;
        check(std::abs(peak() - dry * 2) < 1e-4f, "D88: the effect processes");

        // A plugin whose file is gone is missing; one that is installed and creates nothing is quarantined.
        session.loadEffect(gone, track, -1);
        session.loadEffect(broken, track, -1);
        session.settlePluginLoads();
        const auto listed = session.quarantinedPlugins();
        check(listed.size() == 1 && listed[0].id == brokenId && listed[0].name == "D88 broken" && listed[0].format == "VST3"
              && listed[0].reason == "Failed to load", "D88: a failed load quarantines the plugin");
        check(reported.size() == 1 && reported[0].contains("D88 broken"), "D88: the failure is reported once");
        const auto names = session.effectNames(track);
        check(names.size() == 3 && names[1].contains("(missing)") && !names[2].contains("(missing)"),
              "D88: a missing plugin stays missing and is not quarantined");
        check(session.effectPluginIdentifier(2, track) == brokenId && session.quarantineReason(brokenId) == "Failed to load"
              && session.quarantineReason(gainId).isEmpty(), "D88: a slot names its plugin and its reason");
        check(!engine.getPropertyStorage().getAppCacheFolder().getChildFile("PluginLoadGuard").exists(),
              "D88: the load marker is gone once loads are settled");
        check(session.retryQuarantinedPlugin(brokenId).failed() && session.quarantineReason(brokenId).isNotEmpty(),
              "D88: a retry that fails keeps the plugin quarantined");
        check(std::abs(peak() - dry * 2) < 1e-4f, "D88: the project keeps playing around a quarantined plugin");

        // By hand: the effect passes audio through, the instrument is silent, both keep their state.
        gainId = session.effectPluginIdentifier(0, track);
        instrumentId = session.instrumentPluginIdentifier(track);
        check(gainId.isNotEmpty() && instrumentId.isNotEmpty() && gainId != brokenId, "D88: slots name their plugins");
        if (const auto result = session.quarantinePlugin(gainId); result.failed())
            throw std::runtime_error(("D88: quarantine by hand: " + result.getErrorMessage()).toStdString());
        check(hosted(engine, "D88 gain")->getAudioPluginInstance() == nullptr && hosted(engine, "D88 gain")->isDisabled()
              && !hosted(engine, "D88 gain")->isMissing(), "D88: a quarantined slot has no instance and is not missing");
        check(session.quarantinePlugin(gainId).failed(), "D88: a plugin is quarantined once");
        bool placed = false;
        for (const auto& slot : session.quarantinedSlots())
            placed = placed || (slot.plugin == "D88 gain" && slot.place.endsWith("FX 2") && slot.reason == "Quarantined by hand");
        check(placed && session.quarantinedSlots().size() == 2, "D88: quarantined slots are listed with their place");
        check(std::abs(peak() - dry) < 1e-4f, "D88: a quarantined effect passes audio through");
        check(session.quarantinePlugin(instrumentId).wasOk(), "D88: quarantine the instrument");
        check(peak() == 0.0f, "D88: a quarantined instrument is silent");
        check(session.releaseQuarantinedPlugin(instrumentId).wasOk() && std::abs(peak() - dry) < 1e-4f,
              "D88: a released instrument plays again");
        check(session.save(document).wasOk(), "D88: save with quarantined slots");
    }
    {
        // Another launch: the list belongs to the computer, and the slots reopen quarantined with their state.
        ProjectSession session(settings);
        auto& engine = *tracktion::Engine::getEngines()[0];
        install(engine);
        check(session.quarantinedPlugins().size() == 2, "D88: the quarantine outlives the session");
        check(session.open(document).wasOk(), "D88: open a project with quarantined plugins");
        session.settlePluginLoads();
        check(session.quarantinedSlots().size() == 2, "D88: the reopened project lists its quarantined slots");
        check(hosted(engine, "D88 gain") != nullptr && hosted(engine, "D88 gain")->getAudioPluginInstance() == nullptr,
              "D88: a quarantined slot reopens without an instance");
        check(hosted(engine, "D88 instrument") != nullptr && hosted(engine, "D88 instrument")->getAudioPluginInstance() != nullptr,
              "D88: every other slot reopens loaded");
        check(session.save(again).wasOk(), "D88: save again");
        check(savedPlugin(document, "D88 gain").isNotEmpty() && savedPlugin(document, "D88 gain") == savedPlugin(again, "D88 gain")
              && savedPlugin(document, "D88 broken") == savedPlugin(again, "D88 broken"),
              "D88: a quarantined slot is saved back unchanged");
        check(session.releaseQuarantinedPlugin(gainId).wasOk(), "D88: release");
        auto* instance = dynamic_cast<Gain*>(hosted(engine, "D88 gain")->getAudioPluginInstance());
        check(instance != nullptr && std::abs(instance->gain - 2.0f) < 1e-6f, "D88: a released plugin loads with the state it had");
        check(session.releaseQuarantinedPlugin(gainId).failed(), "D88: only a quarantined plugin is released");
        brokenLoads = true;
        check(session.retryQuarantinedPlugin(brokenId).wasOk() && session.quarantinedPlugins().empty()
              && hosted(engine, "D88 broken")->getAudioPluginInstance() != nullptr, "D88: a retry that loads releases the plugin");
        engine.getPluginManager().createPluginInstance = {};
    }
    {
        // The app died while loading a plugin: the marker it left quarantines that plugin at launch.
        cache.getChildFile("PluginLoadGuard").replaceWithText(gainId + "\nD88 gain\nVST3\n");
        ProjectSession session(settings);
        const auto listed = session.quarantinedPlugins();
        check(listed.size() == 1 && listed[0].id == gainId && listed[0].reason == "App closed while loading it"
              && !cache.getChildFile("PluginLoadGuard").exists(), "D88: a leftover load marker quarantines its plugin");
        check(session.interruptedStartupDocument() == juce::File(), "D88: the session that was loading may reopen");
        check(session.releaseQuarantinedPlugin(gainId).wasOk() && session.quarantinedPlugins().empty(), "D88: release without a project slot");
    }
}
// D88: the quarantine in the real window: commands, the slot mark in the strip and the mixer, the
// open notice and the Settings list. Renders are real-component snapshots for the mockup comparison.
struct QuarantineUIChecks
{
    template <typename Type>
    static Type* find(juce::Component& root, const juce::String& title)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* typed = dynamic_cast<Type*>(child); typed != nullptr && child->getTitle() == title) return typed;
            if (auto* nested = find<Type>(*child, title)) return nested;
        }
        return nullptr;
    }
    static void render(juce::Component& view, const juce::File& renders, const char* name)
    {
        if (renders == juce::File()) return;
        renders.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile(name));
        stream.setPosition(0); stream.truncate();
        if (!png.writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), stream)) throw std::runtime_error(name);
    }
    static void run(const juce::File& directory, const juce::File& renders)
    {
        auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
        const auto installed = [&](const juce::String& name)
        {
            const auto file = directory.getChildFile(name + ".vst3");
            file.create();
            return file.getFullPathName();
        };
        juce::PluginDescription instrument, gain;
        HeldNoteInstrument().fillInPluginDescription(instrument);
        instrument.name = "Kontakt 7"; instrument.manufacturerName = "Native Instruments"; instrument.fileOrIdentifier = installed("D88UiInstrument");
        instrument.uniqueId = instrument.deprecatedUid = 0xD885;
        MonitorGainEffect().fillInPluginDescription(gain);
        gain.name = "Valhalla Room"; gain.manufacturerName = "Valhalla DSP"; gain.fileOrIdentifier = installed("D88UiGain");
        gain.uniqueId = gain.deprecatedUid = 0xD886;
        auto second = gain; second.name = "Pro-Q 3"; second.fileOrIdentifier = installed("D88UiEq"); second.uniqueId = second.deprecatedUid = 0xD887;

        MainComponent main(directory.getChildFile("QuarantineUI"));
        main.setSize(1280, 800);
        auto& session = main.session;
        auto& engine = *tracktion::Engine::getEngines()[0];
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        {
            if (d.isInstrument) { auto tone = std::make_unique<quarantineFixture::Tone>(); tone->described = d; return tone; }
            return std::make_unique<quarantineFixture::Gain>(d);
        };
        check(session.newComposition().wasOk() && session.renameTrack(session.selectedTrackIdentity(), "Strings Hi").wasOk(), "D88 UI: fixture track");
        const auto track = session.selectedTrackIdentity();
        check(session.loadInstrument(instrument).wasOk() && session.loadEffect(second, track, -1).wasOk()
              && session.loadEffect(gain, track, -1).wasOk(), "D88 UI: fixture plugins");
        session.settlePluginLoads();
        main.refresh();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);

        for (const int id : { command::pluginQuarantine, command::pluginRetryQuarantined, command::pluginReleaseQuarantined, command::showQuarantinedPlugins })
            check(main.commands.find(id) != nullptr, "D88 UI: every quarantine action is a registry command");
        check(main.commands.enabled(command::showQuarantinedPlugins) && !main.commands.enabled(command::pluginRetryQuarantined)
              && !main.commands.enabled(command::pluginReleaseQuarantined), "D88 UI: nothing to retry or release while nothing is quarantined");
        const auto plugin = session.effectPluginIdentifier(1, track);
        main.focusPlugin(plugin);
        check(main.quarantineTarget(false) == plugin && main.commands.enabled(command::pluginQuarantine)
              && main.commands.invoke(command::pluginQuarantine), "D88 UI: Quarantine plugin acts on the focused slot");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        check(session.slotQuarantine(1, track) == "Quarantined by hand" && session.slotQuarantine(0, track).isEmpty(),
              "D88 UI: the focused slot's plugin is quarantined");
        check(!main.commands.enabled(command::pluginQuarantine) || main.quarantineTarget(false) != plugin, "D88 UI: a quarantined plugin is not quarantined twice");
        check(main.quarantineTarget(true) == plugin && main.commands.enabled(command::pluginRetryQuarantined)
              && main.commands.enabled(command::pluginReleaseQuarantined), "D88 UI: Retry and Release follow the quarantined slot");

        auto* slot = find<style::SlotButton>(main, "FX 3: Valhalla Room");
        check(slot != nullptr && static_cast<bool>(slot->getProperties()["composerQuarantine"])
              && slot->getTooltip().contains("is quarantined") && slot->findColour(juce::TextButton::buttonColourId) == palette::field,
              "D88 UI: the strip's slot carries the quarantine mark on a field body");
        auto* healthy = find<style::SlotButton>(main, "FX 2: Pro-Q 3");
        check(healthy != nullptr && !static_cast<bool>(healthy->getProperties()["composerQuarantine"]), "D88 UI: a healthy slot is unmarked");
        auto* power = find<style::PowerButton>(main, "Insert 3 power");
        check(power != nullptr && !power->isEnabled() && !power->getToggleState(), "D88 UI: a quarantined slot's power is unavailable");
        check(session.showEffectEditor(1, track).getErrorMessage().contains("is quarantined"), "D88 UI: a quarantined slot opens no editor and says why");

        main.showQuarantineNotice();
        check(main.quarantineNotice != nullptr && main.quarantineNotice->listed().size() == 1
              && main.quarantineNotice->listed()[0].place == juce::String::fromUTF8("Strings Hi · FX 3"), "D88 UI: the open notice lists each quarantined slot");
        render(main, renders, "d88-open-notice.png");
        check(main.quarantineNotice->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "D88 UI: Return continues");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        check(main.quarantineNotice == nullptr, "D88 UI: the notice closes");
        render(main, renders, "d88-channel-strip.png");
        main.setSize(1280, 1100);
        main.setMixerOpen(true);
        main.editorHeight = 760; // room for the strip's scrolling sections
        main.resized();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        auto* mixerSlot = find<style::SlotButton>(main, "Valhalla Room");
        check(mixerSlot != nullptr && static_cast<bool>(mixerSlot->getProperties()["composerQuarantine"])
              && mixerSlot->getTooltip().contains("is quarantined"), "D88 UI: the mixer strip's slot carries the same mark");
        render(main, renders, "d88-mixer.png");

        {
            QuarantineList::Actions actions;
            juce::String selected;
            actions.read = [&] { return session.quarantinedPlugins(); };
            actions.select = [&](const juce::String& id) { selected = id; main.focusPlugin(id, true); };
            actions.retry = [&] { main.commands.invoke(command::pluginRetryQuarantined); };
            actions.release = [&] { main.commands.invoke(command::pluginReleaseQuarantined); };
            QuarantineList list(std::move(actions));
            list.setLookAndFeel(&main.look);
            list.setSize(640, list.preferredHeight());
            auto* release = find<juce::TextButton>(list, "");
            juce::ignoreUnused(release);
            auto* rows = find<juce::ListBox>(list, "Quarantined plugins");
            check(rows != nullptr && rows->getListBoxModel()->getNumRows() == 1, "D88 UI: Settings lists the quarantined plugin");
            rows->selectRow(0);
            check(selected == plugin, "D88 UI: the list's selection is the commands' target");
            render(list, renders, "d88-settings-list.png");
            check(main.commands.invoke(command::pluginReleaseQuarantined), "D88 UI: Release runs from the list");
            list.refresh();
            check(rows->getListBoxModel()->getNumRows() == 0 && list.preferredHeight() == 50, "D88 UI: the list empties and shows its empty state");
            list.setLookAndFeel(nullptr);
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        check(session.slotQuarantine(1, track).isEmpty() && session.quarantinedPlugins().empty(), "D88 UI: the released plugin is back");
        slot = find<style::SlotButton>(main, "FX 3: Valhalla Room");
        main.showView(MainComponent::CentreView::editor);
        engine.getPluginManager().createPluginInstance = {};
    }
};
}

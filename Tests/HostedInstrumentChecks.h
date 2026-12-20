#pragma once
#include "ProjectSession.h"
#include <atomic>
#include <stdexcept>

namespace composer
{
// No reset/prepare clearing: note release must arrive through MIDI, as with a native AU.
class HeldNoteInstrument : public juce::AudioPluginInstance
{
public:
    explicit HeldNoteInstrument(bool withAudioInput = false) : AudioPluginInstance(withAudioInput
        ? BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)
        : BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {
        auto parameter = std::make_unique<GainParameter>();
        gain = parameter.get();
        addHostedParameter(std::move(parameter));
    }
    struct GainParameter : juce::HostedAudioProcessorParameter
    {
        std::atomic<float> value { 0.5f };
        float get() const { return value.load(); }
        float getValue() const override { return get(); }
        void setValue(float v) override { value = v; }
        float getDefaultValue() const override { return 0.5f; }
        juce::String getName(int) const override { return "Gain"; }
        juce::String getLabel() const override { return {}; }
        juce::String getParameterID() const override { return "gain"; }
        float getValueForText(const juce::String& text) const override { return text.getFloatValue(); }
    };
    GainParameter* gain = nullptr;
    std::atomic<bool> held { false };
    std::atomic<int> blocks { 0 }, noteOns { 0 };
    std::atomic<unsigned> panicChannels { 0 }, sustainChannels { 0 };
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "D08 test instrument"; d.fileOrIdentifier = "/test/D08.vst3";
        d.uniqueId = 0xD08; d.deprecatedUid = 0xD08;
        d.pluginFormatName = "VST3"; d.isInstrument = true; d.numOutputChannels = 2;
    }
    const juce::String getName() const override { return "D08 test instrument"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        ++blocks;
        audio.clear();
        for (const auto item : midi)
        {
            const auto message = item.getMessage();
            if (message.isNoteOn()) { held = true; ++noteOns; }
            if (message.isNoteOff()) held = false;
            if (message.isAllNotesOff()) { held = false; panicChannels.fetch_or(1u << (message.getChannel() - 1)); }
            if (message.isController() && message.getControllerNumber() == 64 && message.getControllerValue() == 0)
                sustainChannels.fetch_or(1u << (message.getChannel() - 1));
        }
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& block) override
    {
        ++stateReads;
        const auto value = gain->get();
        block.replaceAll(&value, sizeof(value));
        // Like Kontakt: different bytes on every save with nothing changed.
        if (noisyState) { const auto stamp = ++stateWrites; block.append(&stamp, sizeof(stamp)); }
    }
    bool noisyState = false;
    int stateWrites = 0;
    std::atomic<int> stateReads { 0 };
    void setStateInformation(const void* data, int size) override
    {
        if (size == sizeof(float)) { float value; std::memcpy(&value, data, sizeof(value)); gain->setValue(value); }
    }
};

inline void checkHostedInstrument(const juce::File& directory, bool nativePlayback)
{
    auto check = [](bool ok, const char* message) { if (!ok) throw std::runtime_error(message); };
    ProjectSession session(directory);
    if (nativePlayback)
    {
        check(session.initialisePlayback().wasOk(), "Native hosted audio clock");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    }
    auto& engine = *tracktion::Engine::getEngines()[0];
    auto& manager = engine.getPluginManager();
    HeldNoteInstrument* processor = nullptr;
    manager.createPluginInstance = [&](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name != "D08 test instrument") return {};
        auto instance = std::make_unique<HeldNoteInstrument>();
        processor = instance.get();
        return instance;
    };
    juce::PluginDescription description;
    HeldNoteInstrument().fillInPluginDescription(description);
    auto& routeEdit = *engine.getActiveEdits().getEdits()[0];
    auto* routeTrack = tracktion::getAudioTracks(routeEdit)[0];
    auto routeTarget = session.selectedTrackIdentity();
    if (nativePlayback)
    {
        const auto outputs = session.audioOutputs();
        check(!outputs.empty() && session.setAudioOutput(outputs.front().identifier).wasOk(), "Select available audio output before VI");
    }
    else routeTrack->getOutput().setOutputToDeviceID("waveout_unavailable_fixture");
    // Legacy migration remains explicit, reversible, and lossless without hardware.
    const auto priorAudioRoute = session.audioOutputID(routeTarget);
    routeTrack->getOutput().setOutputToDeviceID("midiout_legacy_virtualexternal_fixture");
    const auto legacyProject = directory.getChildFile("LegacyRouting.composer");
    check(session.save(legacyProject).wasOk() && session.open(legacyProject).wasOk(), "Legacy route roundtrip");
    routeTrack = tracktion::getAudioTracks(*engine.getActiveEdits().getEdits()[0])[0];
    routeTarget = session.selectedTrackIdentity();
    check(session.midiOutputID() == "midiout_legacy_virtualexternal_fixture"
        && session.pluginWarnings().contains("VirtualExternal") && !session.isModified(),
        "Legacy route retained with explicit plugin migration guidance");
    if (nativePlayback)
        check(!session.checkMidiConnection() && !session.checkMidiConnection()
            && session.midiOutputID() == "midiout_legacy_virtualexternal_fixture" && !session.isModified(),
            "Repeated missing-device checks preserve saved route and clean state");
    auto failedMigration = description;
    failedMigration.name = "Failed legacy migration";
    failedMigration.uniqueId = 0xF02; failedMigration.deprecatedUid = 0xF02;
    failedMigration.fileOrIdentifier = "/missing/LegacyMigration.vst3";
    check(session.loadInstrument(failedMigration).failed()
        && session.midiOutputID() == "midiout_legacy_virtualexternal_fixture",
        "Failed plugin migration preserves legacy routing");
    check(session.loadInstrument(description).wasOk() && session.midiOutputID().isEmpty()
        && session.pluginWarnings().isEmpty(), "Successful explicit plugin choice migrates to audio");
    check(session.undo() && session.midiOutputID() == "midiout_legacy_virtualexternal_fixture"
        && session.instrumentName() == "None", "One undo restores legacy routing and instrument state");
    check(session.redo() && session.midiOutputID().isEmpty(), "Redo reapplies plugin migration");
    check(session.removeInstrument().wasOk(), "Remove migration fixture instrument");
    if (nativePlayback) check(session.setAudioOutput(priorAudioRoute).wasOk(), "Restore native audio fixture");
    else routeTrack->getOutput().setOutputToDeviceID(priorAudioRoute);
    const auto routeBeforeVI = session.audioOutputID();
    check(session.loadInstrument(description).wasOk() && processor, "Inject hosted instrument through Tracktion");
    check(session.audioOutputID(routeTarget) == routeBeforeVI
        && dynamic_cast<tracktion::ExternalPlugin*>(routeTrack->pluginList[0]) != nullptr,
        "VI occupies FX slot one without replacing the track audio destination");
    check(session.canPlay() && session.midiOutputID().isEmpty(), "Hosted playback independent of external MIDI");
    const auto project = directory.getChildFile("Hosted.composer");
    check(session.save(project).wasOk() && !session.isModified(), "Save hosted fixture");
    check(session.audioOutputID() == routeBeforeVI, "Save keeps audio destination independent of VI");
    // The change is made in the plugin's editor, so the editor is open while it happens.
    auto* editedPlugin = dynamic_cast<tracktion::ExternalPlugin*>(routeTrack->pluginList[0]);
    editedPlugin->showWindowExplicitly();
    processor->gain->setValueNotifyingHost(0.73f);
    editedPlugin->windowState->closeWindowExplicitly();
    session.synchronisePluginState();
    check(session.isModified(), "Plugin editor parameter change protects unsaved work");
    check(session.save(project).wasOk() && session.open(project).wasOk() && processor
        && std::abs(processor->gain->get() - 0.73f) < 0.001f, "Opaque instrument state roundtrip");
    check(session.audioOutputID() == routeBeforeVI, "Reopen retains VI and audio route independently");
    check(session.addTrack().wasOk() && session.addPart(1, 0).wasOk()
        && session.loadInstrument(description).wasOk(), "Second independent hosted track");
    auto* secondProcessor = processor;
    secondProcessor->gain->setValue(0.21f);
    const auto all = session.parts();
    check(session.selectPart(all.front().identity), "Select first track");
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    auto tracks = tracktion::getAudioTracks(edit);
    auto* firstPlugin = tracks[0]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
    auto* firstProcessor = dynamic_cast<HeldNoteInstrument*>(firstPlugin->getAudioPluginInstance());
    check(firstProcessor && std::abs(firstProcessor->gain->get() - 0.73f) < 0.001f
        && firstProcessor != secondProcessor, "Track instruments have independent state");
    juce::PluginDescription bad = description; bad.name = "Missing replacement"; bad.uniqueId = 0xD09; bad.deprecatedUid = 0xD09;
    check(session.loadInstrument(bad).failed() && session.instrumentName().contains("D08 test instrument"),
        "Failed replacement keeps loaded instrument");
    check(session.removeInstrument().wasOk() && session.undo() && session.instrumentName().contains("D08"),
        "One undo restores removed instrument");
    check(session.audioOutputID() == routeBeforeVI, "Removing and undoing VI never resets the audio route");
    if (nativePlayback)
    {
        firstPlugin = tracks[0]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
        firstProcessor = dynamic_cast<HeldNoteInstrument*>(firstPlugin->getAudioPluginInstance());
        check(firstProcessor != nullptr, "Restored test instrument instance");
        struct Receiver : juce::MidiInputCallback
        {
            std::atomic<bool> received { false };
            void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override
            { if (message.isNoteOn() && message.getNoteNumber() == 72) received = true; }
        } receiver;
        const auto name = "Composer D08 " + juce::Uuid().toString();
        auto input = juce::MidiInput::createNewDevice(name, &receiver);
        check(input != nullptr, "Create external MIDI receiver alongside hosted tracks");
        input->start();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(1200);
        juce::String output;
        for (const auto& device : session.midiOutputs()) if (device.name == name) output = device.identifier;
        check(output.isNotEmpty(), "Enumerate third-track MIDI destination");
        std::vector<juce::ValueTree> ids;
        check(session.selectPart(all[1].identity) && session.addNotes({{1, 8, 67, 85}}, ids).wasOk(), "Second hosted passage");
        check(session.addTrack().wasOk() && session.addPart(2, 0).wasOk()
            && session.setMidiOutput(output).wasOk() && session.addNotes({{1, 8, 72, 80}}, ids).wasOk(), "Independent external MIDI track");
        const auto externalPart = session.selectedPart();
        check(session.selectPart(all[0].identity) && session.midiOutputID().isEmpty(), "Selecting hosted track retains audio route");
        check(session.addNotes({{1, 8, 60, 90}}, ids).wasOk(), "Held hosted note");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
        std::cerr << "Hosted before play notes=" << session.notes().size() << " start=" << session.notes()[0].value.start
                  << " duration=" << session.notes()[0].value.duration << " tempo=" << session.tempo() << std::endl;
        check(session.play().wasOk(), "Play fake instrument through native clock");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(2000);
        std::cerr << "Hosted probe position=" << session.positionInBeats() << " blocks=" << firstProcessor->blocks
                  << " playing=" << session.isPlaying() << " noteOns=" << firstProcessor->noteOns << " held=" << firstProcessor->held << std::endl;
        check(firstProcessor->held.load() && secondProcessor->held.load() && receiver.received.load(),
            "Two hosted instruments and external MIDI track play together");
        check(session.selectPart(externalPart) && session.midiOutputID() == output
            && session.selectPart(all[0].identity), "Play preserves independent track destinations");
        firstProcessor->panicChannels = 0; firstProcessor->sustainChannels = 0;
        session.stop();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        check(!firstProcessor->held.load() && firstProcessor->panicChannels == 65535
            && firstProcessor->sustainChannels == 65535, "Stop releases note and sustain on all channels through callback");
        check(session.seek(0).wasOk() && session.play().wasOk(), "Seek and restart hosted passage");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        check(session.removeInstrument().wasOk() && session.undo(), "Immediate native remove and undo");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        firstPlugin = tracks[0]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
        firstProcessor = dynamic_cast<HeldNoteInstrument*>(firstPlugin->getAudioPluginInstance());
        check(firstProcessor && !firstProcessor->held.load(), "Restored stopped plugin has no held voice");
        check(session.selectPart(externalPart) && session.setMidiOutput({}).wasOk(), "Disconnect third track safely");
        input->stop();
    }
    check(session.newComposition().wasOk(), "Reset track ownership fixture");
    const auto originalPart = session.selectedPart();
    check(session.addTrack().wasOk() && session.selectedTrackIndex() == 1
        && session.selectedPart() == originalPart, "Select empty track without selecting a part");
    const auto emptyTrack = session.selectedTrackIdentity();
    check(session.loadInstrument(description).wasOk() && session.parts().size() == 1,
        "Assign instrument to empty track without creating a part");
    check(session.selectPart(originalPart) && session.selectedTrackIndex() == 0
        && session.instrumentName() == "None", "First track remains independent");
    check(session.selectTrack(1) && session.selectedTrackIdentity() == emptyTrack
        && session.instrumentName().contains("D08"), "Instrument belongs to independently selected track");
    check(session.addPart(1, 0).wasOk(), "Create first part on instrument track");
    const auto instrumentPart = session.selectedPart();
    check(session.addPart(1, 16).wasOk() && session.instrumentName().contains("D08")
        && session.selectPart(instrumentPart) && session.instrumentName().contains("D08"),
        "Two parts on same track share one instrument");
    check(session.movePart(instrumentPart, 0, 0).wasOk() && session.instrumentName() == "None"
        && session.selectTrack(1) && session.instrumentName().contains("D08"),
        "Moving a part leaves the instrument on its original track");
    check(!session.selectTrack(-1) && !session.selectTrack(99) && session.selectedTrackIdentity() == emptyTrack,
        "Invalid track selection preserves target");
    check(session.save(project).wasOk() && session.open(project).wasOk()
        && session.selectTrack(1) && session.instrumentName().contains("D08"), "Track-owned instrument persists");
    const auto deletedInstrumentTrack = session.selectedTrackIdentity();
    processor->gain->setValue(0.39f);
    check(session.deleteTrack(deletedInstrumentTrack).wasOk() && session.instrumentName() == "None",
        "Delete loaded instrument track");
    check(session.undo() && session.selectTrack(1) && session.instrumentName().contains("D08")
        && std::abs(processor->gain->get() - 0.39f) < 0.001f,
        "Undo deletion restores latest live instrument parameters");
    check(session.redo() && session.musicalTrackCount() == 1, "Redo hosted track deletion");
    check(session.undo() && session.save(project).wasOk() && session.open(project).wasOk()
        && session.selectTrack(1) && std::abs(processor->gain->get() - 0.39f) < 0.001f,
        "Restored instrument survives save and reopen");
    // A plugin whose state bytes differ on every flush dirties the project only once its editor has been open.
    tracktion::ExternalPlugin* hosted = nullptr;
    for (auto* plugin : tracktion::getAllPlugins(*engine.getActiveEdits().getEdits()[0], false))
        if (auto* external = dynamic_cast<tracktion::ExternalPlugin*>(plugin); external && external->getName().contains("D08")) hosted = external;
    check(hosted != nullptr && processor != nullptr, "Find the hosted instrument");
    processor->noisyState = true;
    check(session.save(project).wasOk() && !session.isModified(), "Noisy-state instrument saves clean");
    session.synchronisePluginState();
    check(!session.isModified(), "A plugin writing new bytes on every flush does not dirty an unedited project");
    hosted->showWindowExplicitly();
    session.synchronisePluginState();
    check(session.isModified(), "With its editor opened, a plugin state difference dirties the project");
    hosted->windowState->closeWindowExplicitly();
    check(session.save(project).wasOk() && !session.isModified(), "Save after editing the plugin");
    session.synchronisePluginState();
    check(!session.isModified(), "After the save, a closed editor no longer counts");
    processor->noisyState = false;
    // F20: manual save and sync flush only newly created, open, shown-since-flush, or host-notified plugins.
    check(session.setOpenPluginOnLoad(false).wasOk(), "F20: disable auto-open plugin windows");
    check(session.addTrack().wasOk() && session.selectTrack(2) && session.loadInstrument(description).wasOk(),
        "F20: add second hosted instrument");
    auto* secondHosted = dynamic_cast<tracktion::ExternalPlugin*>(
        tracktion::getAudioTracks(*engine.getActiveEdits().getEdits()[0])[2]->pluginList[0]);
    auto* firstProc = dynamic_cast<HeldNoteInstrument*>(hosted->getAudioPluginInstance());
    auto* secondProc = secondHosted ? dynamic_cast<HeldNoteInstrument*>(secondHosted->getAudioPluginInstance()) : nullptr;
    check(firstProc != nullptr && secondProc != nullptr && firstProc != secondProc, "F20: locate both hosted instances");
    check(session.save(project).wasOk(), "F20: baseline save writes initial plugin state");
    firstProc->stateReads = 0;
    secondProc->stateReads = 0;
    if (!(session.save(project).wasOk() && firstProc->stateReads.load() == 0 && secondProc->stateReads.load() == 0))
        throw std::runtime_error(("F20: repeat save skips untouched external plugins (first="
            + juce::String(firstProc->stateReads.load()) + " show=" + juce::String(hosted->windowState && hosted->windowState->isWindowShowing() ? 1 : 0)
            + ", second=" + juce::String(secondProc->stateReads.load()) + " show=" + juce::String(secondHosted->windowState && secondHosted->windowState->isWindowShowing() ? 1 : 0) + ")").toStdString());
    hosted->showWindowExplicitly();
    firstProc->gain->setValue(0.81f);
    hosted->windowState->closeWindowExplicitly();
    session.synchronisePluginState();
    check(session.isModified() && firstProc->stateReads.load() == 1 && secondProc->stateReads.load() == 0,
        "F20: closed edited plugin flushes once on sync");
    session.synchronisePluginState();
    check(session.save(project).wasOk() && firstProc->stateReads.load() == 1 && secondProc->stateReads.load() == 0,
        "F20: already-flushed closed plugin is not flushed again on save");
    secondProc->gain->setValueNotifyingHost(0.27f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    firstProc->stateReads = 0;
    secondProc->stateReads = 0;
    check(session.save(project).wasOk() && firstProc->stateReads.load() == 0 && secondProc->stateReads.load() == 1,
        "F20: host-notified parameter change flushes only the changed plugin");
    check(session.open(project).wasOk(), "F20: reopen saved project");
    {
        auto tracks = tracktion::getAudioTracks(*engine.getActiveEdits().getEdits()[0]);
        auto* p1 = tracks[1]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
        auto* p2 = tracks[2]->pluginList.findFirstPluginOfType<tracktion::ExternalPlugin>();
        auto* i1 = p1 ? dynamic_cast<HeldNoteInstrument*>(p1->getAudioPluginInstance()) : nullptr;
        auto* i2 = p2 ? dynamic_cast<HeldNoteInstrument*>(p2->getAudioPluginInstance()) : nullptr;
        check(i1 != nullptr && i2 != nullptr
            && std::abs(i1->gain->get() - 0.81f) < 0.001f
            && std::abs(i2->gain->get() - 0.27f) < 0.001f,
            "F20: both selective-flushed plugins round-trip their exact state");
    }
    manager.createPluginInstance = {};
}
}

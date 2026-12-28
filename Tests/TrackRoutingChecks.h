#pragma once
#include "ProjectSession.h"
#include "Arrangement.h"

namespace te = tracktion;

namespace composer
{
namespace
{
// Hosted effect fixture: no instrument, no MIDI, so only audio-effect slots accept it.
class TestEffect : public juce::AudioPluginInstance
{
public:
    TestEffect() : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "D26 test effect"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        d.name = "D26 test effect"; d.fileOrIdentifier = "/test/D26.vst3";
        d.uniqueId = 0xD26; d.deprecatedUid = 0xD26;
        d.pluginFormatName = "VST3"; d.isInstrument = false;
        d.numInputChannels = 2; d.numOutputChannels = 2;
    }
};

te::AudioTrack* rawTrack(ProjectSession& session, int index)
{
    return te::getAudioTracks(*te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0])[index];
}

int chainIndex(te::AudioTrack& track, te::Plugin& plugin)
{
    for (int i = 0; i < track.pluginList.state.getNumChildren(); ++i)
        if (track.pluginList.state.getChild(i) == plugin.state) return i;
    return -1;
}
}

static void checkTrackRouting(const juce::File& directory, const juce::File& renders = {})
{
    ProjectSession session(directory.getChildFile("TrackRouting"));
    auto& engine = *te::Engine::getEngines()[0];
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name != "D26 test effect") return {};
        return std::make_unique<TestEffect>();
    };
    juce::PluginDescription effectDescription;
    TestEffect().fillInPluginDescription(effectDescription);

    // ---- Roles and creation -------------------------------------------------
    require(session.role(session.trackIdentity(0)) == ProjectSession::TrackRole::hybrid, "Existing track stays hybrid");
    const auto hybrid = session.trackIdentity(0);
    require(session.addFxTrack().wasOk() && session.addBusTrack().wasOk(), "Create FX return and bus channels");
    const auto fx = session.trackIdentity(1);
    const auto bus = session.trackIdentity(2);
    require(session.role(fx) == ProjectSession::TrackRole::fx && session.role(bus) == ProjectSession::TrackRole::bus,
        "Roles persist in the Tracktion track state");
    require(session.trackName(fx) == "FX 1" && session.trackName(bus) == "Bus 1", "Role-specific default names");
    require(trackRole::label(session.role(fx)) == "FX" && trackRole::label(session.role(bus)) == "BUS"
        && trackRole::label(session.role(hybrid)).isEmpty(), "Each role has a distinct visible label");
    require(!session.canAcceptMidiParts(fx) && !session.canAcceptMidiParts(bus) && session.canAcceptMidiParts(hybrid),
        "Only hybrid tracks accept parts");

    // ---- Guards: FX and bus channels are not clip/instrument lanes ----------
    require(session.addPart(1, 0).failed() && session.addPart(2, 0).failed(), "No parts on FX or bus channels");
    require(session.addPart(0, 0).wasOk(), "Hybrid track still takes parts");
    const auto part = session.selectedPart();
    require(session.movePart(part, 1, 4).failed() && session.movePart(part, 2, 4).failed(), "Parts cannot move onto FX or bus");
    require(session.copyPart(part).wasOk() && session.pastePart(2, 8).failed() && session.pastePart(1, 8).failed(),
        "Parts cannot paste onto FX or bus");
    require(session.toggleRecordArm(fx).failed() && session.toggleRecordArm(bus).failed(), "FX and bus cannot be record targets");
    require(session.setMidiInput({}, bus).failed() && session.setMidiInput({}, fx).failed(), "FX and bus take no MIDI input");
    session.selectTrack(2);
    require(session.loadInstrument(effectDescription).failed(), "FX and bus do not host instruments");
    require(session.instrumentName(bus) == "None", "Instrument slot stays empty");

    // ---- Channel strip primitives ------------------------------------------
    require(session.setTrackGainDb(bus, -6.5).wasOk() && std::abs(session.trackGainDb(bus) + 6.5) < 0.01,
        "Bus fader value roundtrip");
    require(session.setTrackPan(bus, 0.5).wasOk() && std::abs(session.trackPan(bus) - 0.5) < 0.01, "Bus pan roundtrip");
    require(session.setTrackGainDb(bus, 400).failed() && session.setTrackPan(bus, 3).failed(), "Channel values validate range");
    require(session.undo() && std::abs(session.trackPan(bus)) < 0.01, "Pan change undoes");
    require(session.undo() && std::abs(session.trackGainDb(bus)) < 0.01, "Gain change undoes");

    // ---- Sends -------------------------------------------------------------
    const auto buses = session.fxBuses();
    require(buses.size() == 2 && buses.front().bus == 0 && buses.front().track == fx && buses.back().track == bus,
        "FX return owns aux bus 1; since D93 the bus owns a return too");
    require(session.sends(hybrid).empty(), "Hybrid track starts with no sends");
    require(session.setSend(hybrid, 0, true, -6.0, false).wasOk(), "Create a post-fader send");
    auto sends = session.sends(hybrid);
    require(sends.size() == 1 && sends.front().bus == 0 && sends.front().enabled && !sends.front().preFader
        && std::abs(sends.front().levelDb + 6.0) < 0.01 && sends.front().resolved
        && sends.front().destination == "FX 1", "Send reports level, state, placement and destination");
    auto* source = rawTrack(session, 0);
    auto* sendPlugin = source->getAuxSendPlugin(0, te::AuxPosition::byBus);
    require(sendPlugin != nullptr, "Send is a Tracktion aux send plugin");
    require(chainIndex(*source, *sendPlugin) > chainIndex(*source, *source->getVolumePlugin()),
        "Post-fader send sits after the fader");
    require(session.setSend(hybrid, 0, true, -6.0, true).wasOk(), "Move send before the fader");
    source = rawTrack(session, 0);
    sendPlugin = source->getAuxSendPlugin(0, te::AuxPosition::byBus);
    require(chainIndex(*source, *sendPlugin) < chainIndex(*source, *source->getVolumePlugin())
        && session.sends(hybrid).front().preFader, "Pre-fader send sits before the fader");
    require(session.setSend(hybrid, 0, false, -12.0, true).wasOk(), "Mute send at a new level");
    sends = session.sends(hybrid);
    require(!sends.front().enabled && std::abs(sends.front().levelDb + 12.0) < 0.01, "Muted send keeps its level");
    require(session.setSend(fx, 0, true, 0.0, false).failed(), "An FX return cannot send into another return");
    require(session.setSend(hybrid, 7, true, 0.0, false).failed(), "Send to a missing return is rejected");
    require(session.setSend(hybrid, 0, true, 99.0, false).failed(), "Send level validates range");
    require(session.undo() && session.sends(hybrid).front().enabled, "Send edit undoes as one transaction");

    // ---- Bus output routing ------------------------------------------------
    require(session.setTrackOutput(hybrid, bus).wasOk() && session.trackOutputDestination(hybrid) == bus,
        "Hybrid track routes into the bus");
    require(session.audioOutputName(hybrid) == "Bus: Bus 1", "Header shows the bus destination");
    require(session.addBusTrack().wasOk(), "Second bus for cycle checks");
    const auto secondBus = session.trackIdentity(3);
    require(session.setTrackOutput(bus, secondBus).wasOk(), "Bus output chains into another bus");
    require(session.setTrackOutput(secondBus, bus).failed() && session.trackOutputDestination(secondBus) != bus,
        "Indirect feedback loop is rejected before mutation");
    require(session.setTrackOutput(bus, bus).failed(), "Direct self route is rejected");
    require(session.setTrackOutput(hybrid, hybrid).failed(), "A track cannot feed itself");
    require(session.resetTrackOutput(secondBus).wasOk()
        && session.trackOutputDestination(secondBus) == session.masterTrackIdentity(),
        "Bus returns to the master output");
    require(session.setTrackOutput(hybrid, secondBus).wasOk() && session.undo()
        && session.trackOutputDestination(hybrid) == bus, "Routing change undoes");
    require(session.redo() && session.trackOutputDestination(hybrid) == secondBus, "Routing change redoes");
    require(session.undo() && session.trackOutputDestination(hybrid) == bus, "Restore original bus route for save");

    // ---- Effects on an FX return ------------------------------------------
    const auto beforeEffects = session.effectNames(fx);
    require(beforeEffects.isEmpty(), "FX return starts with no external effects");
    require(session.loadEffect(effectDescription, fx).wasOk(), "Load an external audio effect on the FX return");
    require(session.effectNames(fx).size() == 1 && session.effectNames(fx)[0] == "D26 test effect",
        "Effect insert is listed on the channel");
    auto* fxTrack = rawTrack(session, 1);
    require(fxTrack->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() != nullptr
        && fxTrack->pluginList.findFirstPluginOfType<te::ExternalPlugin>() != nullptr,
        "FX return keeps its Aux Return plugin next to the effect insert");
    require(session.removeEffect(0, fx).wasOk() && session.effectNames(fx).isEmpty(), "Effect insert removal");
    require(session.undo() && session.effectNames(fx).size() == 1, "Effect insert removal undoes");
    require(session.removeEffect(0, fx).wasOk(), "Remove effect before the persistence check");

    // ---- Save and reopen ---------------------------------------------------
    const auto file = directory.getChildFile("Routing.composer");
    require(session.save(file).wasOk(), "Save routing document");
    require(session.open(file).wasOk(), "Reopen routing document");
    require(session.role(session.trackIdentity(1)) == ProjectSession::TrackRole::fx
        && session.role(session.trackIdentity(2)) == ProjectSession::TrackRole::bus, "Roles survive save/reopen");
    require(session.trackOutputDestination(session.trackIdentity(0)) == session.trackIdentity(2),
        "Bus route survives save/reopen");
    sends = session.sends(session.trackIdentity(0));
    require(sends.size() == 1 && sends.front().preFader && sends.front().enabled, "Send and pre-fader state survive reopen");
    require(!session.isModified(), "Reopen leaves the document clean");

    // ---- Missing destination stays visibly unresolved ----------------------
    const auto broken = directory.getChildFile("RoutingMissingBus.composer");
    auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
    require(xml != nullptr, "Parse saved routing document");
    for (int i = xml->getNumChildElements(); --i >= 0;)
        if (auto* child = xml->getChildElement(i); child->hasTagName("TRACK")
            && child->getStringAttribute("name").startsWith("Bus "))
            xml->removeChildElement(child, true);
    // Tracktion stores a track output as "track N", the channel's number, not its identity. Once
    // the bus is gone that number would resolve to the next channel (the pinned master), so this
    // hand-edited document points the saved route at a number that exists in no document at all.
    for (int i = 0; i < xml->getNumChildElements(); ++i)
    {
        auto* track = xml->getChildElement(i);
        if (false || !track->hasTagName("TRACK")) continue;
        if (auto* outputs = track->getChildByName("OUTPUTDEVICES"))
            for (auto* device : outputs->getChildIterator())
                if (device->hasTagName("DEVICE") && device->getStringAttribute("name").startsWith("track "))
                    device->setAttribute("name", "track 99");
    }
    require(xml->writeTo(broken), "Write a document whose bus destination is missing");
    require(session.open(broken).wasOk(), "Open a document with a missing bus destination");
    require(session.trackOutputUnresolved(session.trackIdentity(0)), "Missing destination is detected, not reset");
    require(session.audioOutputName(session.trackIdentity(0)) == "Unresolved bus destination",
        "Missing destination stays visible in the header");
    require(session.pluginWarnings().contains("bus destination is missing"), "Reopen reports the unresolved route");
    require(session.sends(session.trackIdentity(0)).front().resolved, "The surviving FX send still resolves");
    require(session.addBusTrack().wasOk(), "Create a replacement bus");
    const auto replacement = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.setTrackOutput(session.trackIdentity(0), replacement).wasOk(), "Explicit choice resolves the route");
    require(!session.trackOutputUnresolved(session.trackIdentity(0))
        && session.trackOutputDestination(session.trackIdentity(0)) == replacement, "Reselected bus resolves the route");

    // ---- Deleting a routed bus requires an explicit disconnect -------------
    const auto fxBefore = session.trackIdentity(1);
    const auto busBefore = replacement;
    const auto rejected = session.deleteTracks({busBefore});
    require(rejected.failed() && rejected.getErrorMessage().contains("still receives from"),
        "Deleting a routed bus is refused with the incoming source listed");
    require(session.trackIdentity(2) == busBefore, "Refused deletion changes nothing");
    require(session.deleteTracks({busBefore}, true).wasOk(), "Explicit disconnect deletes the bus");
    require(session.trackOutputDestination(session.trackIdentity(0)) == session.masterTrackIdentity(),
        "Disconnected source goes to the master output, not another bus");
    require(session.undo() && session.trackOutputDestination(session.trackIdentity(0)) == busBefore
        && session.trackIdentity(2) == busBefore, "One undo restores the bus and its incoming route");

    const auto fxRejected = session.deleteTracks({fxBefore});
    require(fxRejected.failed() && session.sends(session.trackIdentity(0)).size() == 1,
        "Deleting an FX return with sends is refused");
    require(session.deleteTracks({fxBefore}, true).wasOk() && session.sends(session.trackIdentity(0)).empty(),
        "Explicit disconnect removes the sends with the return");
    require(session.undo() && session.sends(session.trackIdentity(0)).size() == 1
        && session.fxBuses().size() >= 1, "Undo restores the FX return and its send");

    // ---- Solo and shared destinations stay Tracktion-owned ----------------
    require(session.addTrack().wasOk(), "Add a second hybrid source");
    const auto second = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.setTrackOutput(second, busBefore).wasOk(), "Second hybrid track feeds the same bus");
    require(session.setTrackState({busBefore}, true, true).wasOk() && session.trackSoloed(busBefore),
        "Bus solo is a normal Tracktion solo");
    require(session.setTrackState({busBefore}, true, false).wasOk() && !session.trackSoloed(busBefore),
        "Bus solo clears without touching routing");
    require(session.trackOutputDestination(second) == busBefore, "Both sources still feed the bus");

    // ---- Menus follow the role, using the shared command registry ---------
    Arrangement arrangement(session);
    const auto scan = [](const juce::PopupMenu& menu)
    {
        juce::StringArray texts;
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();) texts.add(it.getItem().text);
        return texts;
    };
    const auto busMenu = scan(ArrangementChecks::trackMenu(arrangement, busBefore));
    require(busMenu.contains("Sends...") && !busMenu.contains("Plugin: None..."),
        "Bus channel menu offers sends and no instrument slot");
    require(std::any_of(busMenu.begin(), busMenu.end(), [](const auto& t) { return t.startsWith("Output: "); }),
        "Bus channel menu exposes its output destination");
    const auto hybridMenu = scan(ArrangementChecks::trackMenu(arrangement, session.trackIdentity(0)));
    require(hybridMenu.contains("Plugin: None...") && hybridMenu.contains("Sends..."),
        "A MIDI track keeps its Plugin slot and gains sends");
    require(hybridMenu.contains("Route to New Bus") && hybridMenu.contains("Send to New FX Track"),
        "D93: the track menu offers route-to-bus and send-to-FX");
    // UI10 Fix 6: the former overflow entries live in the one sectioned context menu.
    // D100: a MIDI track lists its MIDI entries only; the audio input entries belong to audio tracks.
    for (const auto* entry : { "Mute", "Solo", "Record Enable", "MIDI Monitoring", "MIDI Input...", "Audio Interface Output..." })
        require(hybridMenu.contains(entry), "Track menu holds every former overflow entry");
    for (const auto* entry : { "Audio Monitoring", "Configure Audio Input Groups..." })
        require(!hybridMenu.contains(entry), "D100: a MIDI track's menu has no audio input entries");
    {
        juce::StringArray headers, submenus;
        int topLevelRows = 0;
        const auto sectioned = ArrangementChecks::trackMenu(arrangement, session.trackIdentity(0));
        for (juce::PopupMenu::MenuItemIterator it(sectioned); it.next();)
        {
            const auto& item = it.getItem();
            if (item.isSectionHeader) headers.add(item.text);
            else if (!item.isSeparator)
            {
                ++topLevelRows;
                if (item.subMenu != nullptr) submenus.add(item.text);
            }
        }
        require(headers.contains("Play and Record") && headers.contains("Input") && headers.contains("Routing"),
                "Track menu is split into sections");
        for (const auto* sub : { "Track Height", "Appearance", "Freeze & Render", "Recording & Takes", "Audio",
                                 "Routing & Links", "Inline Editing", "Organise" })
            require(submenus.contains(sub), "Track menu groups secondary actions into submenus");
        require(topLevelRows <= 24, "Track menu top level stays compact");
    }
    require(!busMenu.contains("Record Enable") && !busMenu.contains("MIDI Input..."), "A bus menu has no record or input entries");

    // Channel headers render for every role; the snapshot is visual evidence only.
    arrangement.setSize(980, 420);
    arrangement.refresh();
    const auto snapshot = arrangement.createComponentSnapshot(arrangement.getLocalBounds());
    require(snapshot.isValid() && snapshot.getWidth() == 980, "Channel headers render");
    if (renders != juce::File())
    {
        renders.createDirectory();
        juce::PNGImageFormat png;
        juce::FileOutputStream stream(renders.getChildFile("d26-channels.png"));
        require(png.writeImageToStream(snapshot, stream), "Render D26 channel headers");
    }
}
}

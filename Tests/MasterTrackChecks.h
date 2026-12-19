#pragma once
#include "ProjectSession.h"
#include "MasterMonoPlugin.h"
#include "Arrangement.h"
#include "MainComponent.h"

namespace te = tracktion;

namespace composer
{
// Accessor kept beside the tests so MainComponent can expose only what the checks need.
struct MasterChecks
{
    static ProjectSession& session(MainComponent& main) { return main.session; }
    static Commands& commands(MainComponent& main) { return main.commands; }
    static ChannelStrip& strip(MainComponent& main) { return main.strip; }
    static Arrangement& arrangement(MainComponent& main) { return main.arrangement; }
};

namespace
{
te::AudioTrack* masterTrackOf(ProjectSession& session)
{
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];
    for (auto* track : te::getAudioTracks(edit))
        if (track->state == session.masterTrackIdentity()) return track;
    return nullptr;
}

masterMono::MasterMonoPlugin* masterMonoStageOf(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* stage = dynamic_cast<masterMono::MasterMonoPlugin*>(plugin)) return stage;
    return nullptr;
}

int masterChainIndex(te::AudioTrack& track, te::Plugin& plugin)
{
    for (int i = 0; i < track.pluginList.state.getNumChildren(); ++i)
        if (track.pluginList.state.getChild(i) == plugin.state) return i;
    return -1;
}

// Hosted audio-effect fixture for the master insert chain.
class MasterEffectFixture final : public juce::AudioPluginInstance
{
public:
    MasterEffectFixture() : AudioPluginInstance(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "D29 master effect"; }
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
    void fillInPluginDescription(juce::PluginDescription& description) const override
    {
        description.name = "D29 master effect"; description.fileOrIdentifier = "/test/D29-master.vst3";
        description.uniqueId = 0xD29; description.deprecatedUid = 0xD29;
        description.pluginFormatName = "VST3"; description.isInstrument = false;
        description.numInputChannels = 2; description.numOutputChannels = 2;
    }
};
}

static void checkMasterTrack(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("MasterTrack"));
    auto& engine = *te::Engine::getEngines()[0];
    auto& edit = *engine.getActiveEdits().getEdits()[0];

    // ---- Identity and role -------------------------------------------------
    const auto master = session.masterTrackIdentity();
    require(session.hasMasterTrack() && master.isValid(), "A new composition owns a master channel");
    require(session.role(master) == ProjectSession::TrackRole::master
        && trackRole::label(session.role(master)) == "MASTER",
        "The master role and label come from the Tracktion track state");
    require(trackRole::isPinned(session.role(master)) && !trackRole::acceptsSends(session.role(master))
        && !trackRole::acceptsClips(session.role(master)) && !trackKind::isMidi(master) && !trackKind::isAudio(master),
        "The master accepts no clips, instrument, MIDI route or sends");
    require(session.trackName(master) == ProjectSession::masterTrackName, "The master keeps its name");
    auto* masterTrack = masterTrackOf(session);
    require(masterTrack != nullptr && te::getAudioTracks(edit).getLast() == masterTrack,
        "The master is the last model channel");
    int masters = 0;
    for (auto* track : te::getAudioTracks(edit))
        if (trackRole::read(track->state) == ProjectSession::TrackRole::master) ++masters;
    require(masters == 1, "Only one master channel exists per document");
    require(session.musicalTrackCount() == 1 && session.trackNames().size() == 2,
        "The master never counts as a musical channel");

    // ---- Numbering, rename and colour --------------------------------------
    require(session.addTrack().wasOk() && session.trackName(session.selectedTrackIdentity()) == "Track 2"
        && session.addTrack().wasOk() && session.trackName(session.selectedTrackIdentity()) == "Track 3",
        "The master never consumes a Track number");
    require(session.renameTrack(master, "Out").failed() && session.trackName(master) == ProjectSession::masterTrackName,
        "The master keeps its fixed name; its MASTER label names it");
    const auto masterColour = juce::Colour(0xff3355aa);
    require(session.setTrackColour(master, masterColour).wasOk()
        && session.trackColour(master) == masterColour && session.undo(),
        "The composer can colour the master in one undo step");

    // ---- Refusals ----------------------------------------------------------
    const auto hybrid = session.trackIdentity(0);
    require(session.addPart(session.trackNames().size() - 1, 0).failed(), "The master holds no parts");
    require(session.deleteTracks({master}).failed() && session.deleteTrack(master).failed()
        && session.hasMasterTrack(), "The master cannot be deleted");
    require(session.deleteTracks({hybrid, master}).failed() && session.musicalTrackCount() == 3,
        "A batch containing the master is refused before mutation");
    juce::PluginDescription instrument;
    instrument.name = "D29 test instrument"; instrument.isInstrument = true;
    instrument.pluginFormatName = "VST3"; instrument.fileOrIdentifier = "/test/D29.vst3";
    session.selectTrack(session.trackNames().size() - 1);
    require(session.loadInstrument(instrument).failed(), "The master hosts no virtual instrument");
    require(session.toggleRecordArm(master).failed(), "The master cannot be armed for recording");
    require(session.setMidiInput("anything", master).failed(), "The master takes no MIDI input");
    require(session.setSend(master, 0, true, 0.0, false).failed(), "The master has no sends");
    require(session.createFolder("Master folder", {master}).failed(), "The master cannot join a folder");
    require(session.moveTracksToFolder({master}, {}).failed(), "The master cannot be moved by folder rules");
    require(session.placeTrack(master, 0, {}).failed(), "The master cannot be dragged into the music list");
    require(session.setMasterMono(true).wasOk() && session.masterMono() && session.undo() && !session.masterMono(),
        "Mono listening is one undo step");

    // ---- Effects on the master --------------------------------------------
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& description, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (description.name != "D29 master effect") return {};
        return std::make_unique<MasterEffectFixture>();
    };
    juce::PluginDescription effectDescription;
    MasterEffectFixture().fillInPluginDescription(effectDescription);
    require(session.loadEffect(effectDescription, master).wasOk(), "The master hosts audio-effect inserts");
    require(session.effectNames(master).size() == 1 && session.effectNames(master)[0] == "D29 master effect",
        "The master insert is listed");
    require(session.removeEffect(0, master).wasOk() && session.effectNames(master).isEmpty()
        && session.undo() && session.effectNames(master).size() == 1,
        "Master inserts are removable and undoable");
    require(session.removeEffect(0, master).wasOk(), "Leave the master insert chain empty");
    engine.getPluginManager().createPluginInstance = {};

    // ---- Mono listening ----------------------------------------------------
    masterTrack = masterTrackOf(session);
    masterTrack->getOutput().updateOutput();
    auto* stage = masterMonoStageOf(*masterTrack);
    auto* fader = masterTrack->getVolumePlugin();
    auto* meter = masterTrack->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>();
    require(masterTrack != nullptr && meter != nullptr, "The master keeps a meter");
    require(session.setMasterMono(true).wasOk() && stage != nullptr && fader != nullptr && meter != nullptr
        && masterChainIndex(*masterTrack, *stage) > masterChainIndex(*masterTrack, *fader)
        && masterChainIndex(*masterTrack, *stage) < masterChainIndex(*masterTrack, *meter),
        "The mono fold sits after the master fader and before the meter");
    // Equal-gain mid fold: the tail of one block is exactly (L+R)/2 on both channels.
    te::PluginInitialisationInfo info;
    info.sampleRate = 48000.0;
    info.blockSizeSamples = 64;
    stage->initialise(info);
    juce::AudioBuffer<float> buffer(2, 64);
    buffer.clear();
    for (int i = 0; i < buffer.getNumSamples(); ++i) { buffer.setSample(0, i, 1.0f); buffer.setSample(1, i, 0.0f); }
    te::MidiMessageArray midiMessages;
    te::PluginRenderContext render(&buffer, 0, 64, &midiMessages, 0.0, {}, false, false, false, true);
    stage->applyToBuffer(render);
    require(std::abs(buffer.getSample(0, 63) - 0.5f) < 0.001f && std::abs(buffer.getSample(1, 63) - 0.5f) < 0.001f
        && std::abs(buffer.getSample(0, 0) - 0.5f) < 0.001f,
        "Mono listening folds the master to (L+R)/2 on both channels");
    stage->deinitialise();
    require(session.setMasterMono(false).wasOk() && !session.masterMono(), "Mono listening disengages");
    require(session.setMasterMono(true).wasOk(), "Leave mono engaged for the persistence check");

    // ---- Output routing ----------------------------------------------------
    require(session.trackOutputDestination(hybrid) == master, "A musical channel feeds the master");
    require(session.audioOutputName(hybrid) == session.trackName(master),
        "The header names the master without a Bus prefix");
    require(session.addFxTrack().wasOk(), "Create an FX return next to the master");
    const auto fx = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.trackOutputDestination(fx) == master, "An FX return feeds the master");
    require(session.addBusTrack().wasOk(), "Create a bus");
    const auto bus = session.trackIdentity(session.musicalTrackCount() - 1);
    require(session.trackOutputDestination(bus) == master, "A bus feeds the master");
    require(session.setTrackOutput(bus, hybrid).failed(), "A channel cannot feed a hybrid channel");
    require(session.setTrackOutput(hybrid, master).wasOk(), "A channel can be routed to the master explicitly");
    require(session.resetTrackOutput(hybrid).wasOk() && session.trackOutputDestination(hybrid) == master,
        "Resetting a channel output returns to the master");
    require(session.setTrackOutput(master, master).failed(), "The master cannot feed itself");

    // ---- Save, reopen and migration ---------------------------------------
    const auto file = directory.getChildFile("Master.composer");
    require(session.save(file).wasOk() && !session.isModified(), "Save a document with a master");
    require(session.open(file).wasOk() && session.masterMono() && session.hasMasterTrack()
        && !session.masterCreatedForDocument() && !session.isModified(),
        "Mono state and the master survive save/reopen");
    require(session.trackOutputDestination(session.trackIdentity(0)) == session.masterTrackIdentity(),
        "The master route survives save/reopen");
    require(session.pluginWarnings().isEmpty(), "A master document reopens without routing warnings");

    // A document saved before D29 has no master: remove it from the XML and reopen it.
    auto xml = juce::XmlDocument::parse(projectPackage::editFile(file));
    require(xml != nullptr, "Parse the master document");
    for (int i = xml->getNumChildElements(); --i >= 0;)
        if (auto* child = xml->getChildElement(i); child->hasTagName("TRACK")
            && child->getStringAttribute("composerTrackRole") == trackRole::masterValue)
            xml->removeChildElement(child, true);
    const auto legacy = directory.getChildFile("LegacyWithoutMaster.composer");
    require(xml->writeTo(legacy), "Write a legacy document without a master");
    require(session.open(legacy).wasOk() && session.hasMasterTrack() && session.masterCreatedForDocument()
        && session.isModified(), "A legacy document gains a master and stays modified until saved");
    require(session.trackOutputDestination(session.trackIdentity(0)) == session.masterTrackIdentity(),
        "Legacy channels are routed into the new master");
    require(!session.canUndo(), "The migration cannot be undone while routes point at the master");
    require(session.save(legacy).wasOk() && !session.isModified(), "Saving the migrated document is clean");
    require(session.open(legacy).wasOk() && !session.masterCreatedForDocument() && !session.isModified(),
        "A migrated document reopens without migrating again");
}

static void checkMasterPinnedRows(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("MasterPinned"));
    Arrangement arrangement(session);
    arrangement.setSize(900, 620 + style::trackBandHeight); // D101: room for the track band, so the pinned block still hugs the bottom
    arrangement.onChanged = [&] { arrangement.refresh(); };
    require(session.addFxTrack().wasOk() && session.addBusTrack().wasOk() && session.addTrack().wasOk(),
        "Pinned zone fixture channels");
    // A visual folder keeps its normal place in the list.
    std::vector<juce::ValueTree> musical;
    for (int i = 0; i < session.trackNames().size(); ++i)
        if (session.role(session.trackIdentity(i)) == ProjectSession::TrackRole::hybrid)
            musical.push_back(session.trackIdentity(i));
    require(musical.size() == 2, "The pinned fixture has two musical channels");
    require(session.createFolder("Strings", musical).wasOk(), "Pinned zone folder holds the musical channels");
    arrangement.refresh();

    const auto rows = arrangement.rowInfo();
    std::vector<int> pinnedRows;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
    {
        if (rows[static_cast<size_t>(i)].track < 0) continue;
        const auto role = session.role(session.trackIdentity(rows[static_cast<size_t>(i)].track));
        if (trackRole::isPinned(role)) pinnedRows.push_back(i);
    }
    require(pinnedRows.size() == 3, "Bus, FX and master are the pinned rows");
    const auto pinnedRole = [&](size_t index)
    { return session.role(session.trackIdentity(rows[static_cast<size_t>(pinnedRows[index])].track)); };
    require(pinnedRole(0) == ProjectSession::TrackRole::bus && pinnedRole(1) == ProjectSession::TrackRole::fx
        && pinnedRole(2) == ProjectSession::TrackRole::master,
        "Pinned order is bus, then FX, then the master");
    require(pinnedRows.back() == static_cast<int>(rows.size()) - 1, "The master is the last row");
    int musicalRows = 0;
    for (const auto& row : rows)
        if (row.track >= 0 && !trackRole::isPinned(session.role(session.trackIdentity(row.track)))) ++musicalRows;
    require(static_cast<int>(pinnedRows.front()) >= musicalRows, "Pinned rows follow every musical row");

    // The pinned block is laid out at the bottom of the visible area and does not scroll.
    juce::Viewport* viewport = nullptr;
    for (auto* child : arrangement.getChildren())
        if (auto* candidate = dynamic_cast<juce::Viewport*>(child)) viewport = candidate;
    require(viewport != nullptr, "Pinned zone viewport");
    const auto masterRow = pinnedRows.back();
    const auto masterTopBefore = arrangement.rowTop(masterRow);
    require(masterTopBefore > arrangement.rowTop(pinnedRows.front() - 1),
        "The pinned block starts below the scrolling music");
    viewport->setViewPosition(0, 0);
    arrangement.updateTrackControls();
    const auto masterTopAtTop = arrangement.rowTop(masterRow);
    viewport->setViewPosition(0, 120);
    arrangement.updateTrackControls();
    const auto masterTopScrolled = arrangement.rowTop(masterRow);
    require(masterTopScrolled - viewport->getViewPositionY() == masterTopAtTop, "The pinned master row does not scroll with the music");
    const auto visibleBottom = viewport->getViewPositionY() + viewport->getMaximumVisibleHeight();
    require(masterTopScrolled >= viewport->getViewPositionY()
        && masterTopScrolled + arrangement.rowHeight(masterRow) <= visibleBottom + 1,
        "The pinned block stays inside the visible area");

    // Selecting the master through its row keeps every other behaviour intact.
    const auto masterIndex = session.trackNames().size() - 1;
    require(arrangement.rowOfTrackIndex(masterIndex) == masterRow, "The master row maps to its channel index");
    require(session.selectTrack(masterIndex) && session.selectedTrackIdentity() == session.masterTrackIdentity(),
        "Selecting the pinned master row selects its channel");
    require(session.trackFolder(session.masterTrackIdentity()).isEmpty(), "The master stays outside folders");
}

static void checkMasterMonoCommand(const juce::File& directory, const juce::File& renders = {})
{
    MainComponent main(directory.getChildFile("MasterCommand"));
    auto& session = MasterChecks::session(main);
    auto& commands = MasterChecks::commands(main);
    require(commands.find(command::masterMono) != nullptr, "Toggle master mono is registered");
    const auto* entry = commands.find(command::masterMono);
    require(entry->defaults.isEmpty(), "Toggle master mono has no default keystroke");
    require(entry->name.containsIgnoreCase("mono") && !commands.search("master mono").empty(),
        "Toggle master mono is discoverable in Commands search");
    require(commands.enabled(command::masterMono), "Toggle master mono is available with a master");
    const auto before = session.masterMono();
    require(commands.invoke(command::masterMono) && session.masterMono() != before,
        "Invoking the command toggles the master mono state");
    require(commands.invoke(command::masterMono) && session.masterMono() == before,
        "Invoking it again restores the previous state");
    // A user-assigned keystroke works like every other command.
    auto& mappings = *commands.manager.getKeyMappings();
    const auto chosen = juce::KeyPress('M', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    mappings.addKeyPress(command::masterMono, chosen);
    require(commands.shortcut(command::masterMono) == chosen.getTextDescriptionWithIcons(),
        "A user-assigned master mono keystroke is reflected by the command");
    require(commands.dispatch(chosen) && session.masterMono() != before,
        "The assigned keystroke reaches the master mono command");
    mappings.clearAllKeyPresses(command::masterMono);

    // ---- Channel strip -----------------------------------------------------
    session.selectTrack(session.trackNames().size() - 1);
    require(session.selectedTrackIdentity() == session.masterTrackIdentity(), "Select the master for its strip");
    main.refresh();
    auto& strip = MasterChecks::strip(main);
    require(strip.selectedChannelName() == session.trackName(session.masterTrackIdentity()),
        "The strip follows the selected master");
    require(!strip.sectionTitles().contains("Sends"), "The master strip offers no sends section");
    juce::Button* monoButton = nullptr;
    for (auto* child : strip.getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getTitle() == "Mono listening")
            monoButton = button;
    require(monoButton != nullptr && monoButton->isVisible(), "The master strip carries the MONO control");
    const auto beforeClick = session.masterMono();
    monoButton->onClick();
    require(session.masterMono() != beforeClick, "The strip MONO control toggles the master fold");
    // The master strip has no input, no trim and no width stage.
    require(!strip.sectionTitles().contains("Input") && !strip.sectionTitles().contains("Trim")
        && !strip.sectionTitles().contains("Pan / Width"),
        "The master strip omits input, trim and stereo width");
    juce::Component* widthControl = nullptr;
    for (auto* child : strip.getChildren())
        if (auto* knob = dynamic_cast<juce::Slider*>(child); knob && knob->getTitle() == "Stereo width")
            widthControl = knob;
    require(widthControl != nullptr && !widthControl->isVisible(), "The master strip hides the width knob");
    if (renders != juce::File())
    {
        main.setSize(1040, 740);
        juce::MemoryOutputStream stream;
        require(juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()), stream)
            && renders.getChildFile("d29-master-strip.png").replaceWithData(stream.getData(), stream.getDataSize()),
            "Render the master strip");
    }
}
}

namespace composer
{
namespace
{
// Every pinned channel must sit inside the fixed block: last in the list, in bus → FX → master
// order, contiguous, and ending exactly at the bottom of the visible sequencer area.
void requirePinnedBlock(Arrangement& arrangement, ProjectSession& session)
{
    juce::Viewport* viewport = nullptr;
    for (auto* child : arrangement.getChildren())
        if (auto* candidate = dynamic_cast<juce::Viewport*>(child)) viewport = candidate;
    require(viewport != nullptr, "Pinned block viewport");
    const int visibleBottom = viewport->getViewPositionY() + viewport->getMaximumVisibleHeight();
    const auto rows = arrangement.rowInfo();
    std::vector<int> pinnedRows;
    int lastRank = -1;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i)
    {
        const auto& row = rows[static_cast<size_t>(i)];
        if (row.track < 0) continue;
        const auto role = session.role(session.trackIdentity(row.track));
        if (!trackRole::isPinned(role)) continue;
        // A folder's bus channel is drawn by its folder row and keeps the folder's place.
        if (role == ProjectSession::TrackRole::bus && session.trackFolder(session.trackIdentity(row.track)).isEmpty())
        {
            bool folderBus = false;
            for (const auto& definition : session.folders())
                if (definition.hasBus() && definition.bus == session.trackIdentity(row.track)) folderBus = true;
            if (folderBus) continue;
        }
        require(trackRole::pinnedRank(role) >= lastRank, "Pinned rows keep the bus, FX, master order");
        lastRank = trackRole::pinnedRank(role);
        pinnedRows.push_back(i);
    }
    require(!pinnedRows.empty(), "A document with a master has a pinned block");
    require(pinnedRows.back() == static_cast<int>(rows.size()) - 1, "The pinned block ends the row list");
    for (size_t i = 1; i < pinnedRows.size(); ++i)
        require(pinnedRows[i] == pinnedRows[i - 1] + 1, "Pinned rows are contiguous");
    const int blockTop = arrangement.rowTop(pinnedRows.front());
    int blockHeight = 0;
    for (const auto index : pinnedRows) blockHeight += arrangement.rowHeight(index);
    require(blockTop + blockHeight == visibleBottom, "The pinned block ends at the visible bottom");
    for (int r = 0; r < static_cast<int>(rows.size()); ++r)
    {
        const bool isPinnedRow = std::find(pinnedRows.begin(), pinnedRows.end(), r) != pinnedRows.end();
        if (isPinnedRow)
            require(arrangement.rowTop(r) >= blockTop
                && arrangement.rowTop(r) + arrangement.rowHeight(r) <= visibleBottom,
                "Every pinned row stays inside the fixed block");
        else
            require(arrangement.rowTop(r) + arrangement.rowHeight(r) <= blockTop + 1,
                "No scrolling row is drawn inside the pinned block");
    }
}
}

static void checkMasterPinnedLayout(const juce::File& directory)
{
    MainComponent main(directory.getChildFile("MasterLayout"));
    main.setSize(1240, 1200);
    main.refresh();
    auto& session = MasterChecks::session(main);
    auto& arrangement = MasterChecks::arrangement(main);

    // A brand-new composition: one musical channel and a master already pinned at the bottom.
    require(session.musicalTrackCount() == 1 && session.hasMasterTrack(), "Fresh composition channels");
    requirePinnedBlock(arrangement, session);
    require(session.role(session.trackIdentity(arrangement.rowInfo().back().track))
        == ProjectSession::TrackRole::master, "The fresh composition ends with the pinned master");

    // The shipped example: two FX returns and the master, all pinned, and a folder bus in place.
    const auto example = juce::File(__FILE__).getParentDirectory()
        .getChildFile("Fixtures").getChildFile("Tracks.composer");
    require(example.existsAsFile(), "The Tracks example is available");
    require(session.open(example).wasOk(), "Open the Tracks example");
    main.refresh();
    int foldedFx = 0;
    for (int i = 0; i < session.trackNames().size(); ++i)
        if (session.role(session.trackIdentity(i)) == ProjectSession::TrackRole::fx) ++foldedFx;
    require(foldedFx == 2, "The example has two FX returns");
    requirePinnedBlock(arrangement, session);
    const auto rows = arrangement.rowInfo();
    int pinnedFx = 0;
    for (const auto& row : rows)
        if (row.track >= 0 && session.role(session.trackIdentity(row.track)) == ProjectSession::TrackRole::fx) ++pinnedFx;
    require(pinnedFx == 2, "Both FX returns are rows of the pinned block");
    const auto masterIndex = session.trackNames().size() - 1;
    require(rows.back().track == masterIndex && session.role(session.trackIdentity(masterIndex))
        == ProjectSession::TrackRole::master, "The example ends with the pinned master");
    // The folder's bus channel keeps the folder row inside the music list.
    require(arrangement.rowInfo().front().track >= 0, "The example starts with a musical row");
}
}


#include "ProjectSession.h"
#include "TrackPresetIds.h"
#include "OutputChannels.h"
#include "TrackDisable.h"
#include "AudioRecordQueue.h"
#include "SessionRecovery.h"
#include "AraSourceRate.h"
#include "DocumentState.h"
#include "TrackFilter.h"
#include "ChordPlayback.h"
#include "ChordInput.h"
#include "RandomColours.h"
#include "ArticulationValidation.h"
#include "AudioInputRouting.h"
#include "InputTrimPlugin.h"
#include "MidiChaseState.h"
#include "CountIn.h"
#include "StereoWidthPlugin.h"
#include "PartGainPlugin.h"
#include "ChannelMutePlugin.h"
#include "ParameterAction.h"
#include "RackModulatorNodes.h"
#include <ComposerStyle.h>
#include "AudioInputPermission.h"
#include "PluginWindow.h"
#include "PluginQuarantine.h"
#include "DocumentXml.h"
#include "ProjectPackage.h"
#include "ProjectTemplates.h"
#include "AudioFades.h"
#include <array>
#include <map>
#include <cmath>
#include <tuple>
#include <utility>
#include <stdexcept>
#include <unordered_set>
#include "ProjectSessionHelpers.h"

namespace te = tracktion;
namespace composer
{
void remapRackReferences(juce::ValueTree, const te::EditItemID::IDMap&); // D59.5, D94

// Lowest aux bus number that no FX return or hidden sidechain bus owns yet.
int nextFreeAuxBus(te::Edit& edit)
{
    juce::SortedSet<int> used;
    for (auto* track : te::getAudioTracks(edit))
        for (auto* plugin : track->pluginList)
            if (auto* ret = dynamic_cast<te::AuxReturnPlugin*>(plugin))
                used.add(auxBusOf(*ret));
    int bus = 0;
    while (used.contains(bus)) ++bus;
    return bus;
}

// True when routing source into destination would close a feedback loop.
// D93: buses take sends too, so the walk follows outputs and aux sends together.
bool routingWouldCycle(te::AudioTrack& source, te::AudioTrack& destination)
{
    const auto tracks = te::getAudioTracks(source.edit);
    juce::Array<te::AudioTrack*> pending { &destination }, seen;
    while (!pending.isEmpty())
    {
        auto* track = pending.removeAndReturn(pending.size() - 1);
        if (track == &source) return true;
        if (seen.contains(track)) continue;
        seen.add(track);
        if (auto* next = track->getOutput().getDestinationTrack()) pending.add(next);
        // D127: a summing bus of track inputs leads on to the receiving track.
        if (const auto tag = track->state[sidechain::property].toString(); tag.startsWith(inputBus::prefix))
            for (auto* other : tracks)
                if (other->itemID.toString() == tag.fromFirstOccurrenceOf(inputBus::prefix, false, false)) pending.add(other);
        for (auto* plugin : track->pluginList)
            if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin))
                for (auto* other : tracks)
                    if (auto* ret = findAuxReturn(*other); ret != nullptr && auxBusOf(*ret) == send->getBusNumber())
                        pending.add(other);
    }
    return false;
}
void ProjectSession::setDocumentViewState(bool editorOpen, int editorHeight)
{
    documentEditorOpenState = editorOpen;
    documentEditorHeightState = editorHeight;
}
void ProjectSession::setTempoTrackHeight(int height)
{
    tempoTrackHeightState = std::clamp(height, 40, 240);
}
void ProjectSession::setViewZoom(ViewZoom zoom)
{
    zoom.arrangementPixelsPerBeat = std::clamp(zoom.arrangementPixelsPerBeat, ViewZoom::minArrangement, ViewZoom::maxArrangement);
    zoom.rollPixelsPerQuarter = std::clamp(zoom.rollPixelsPerQuarter, ViewZoom::minRoll, ViewZoom::maxRoll);
    zoom.rollRowHeight = std::clamp(zoom.rollRowHeight, ViewZoom::minRow, ViewZoom::maxRow);
    viewZoomState = zoom;
}
void ProjectSession::setWaveformZoom(double factor)
{
    waveformZoomState = std::isfinite(factor) ? std::clamp(factor, minWaveformZoom, maxWaveformZoom) : minWaveformZoom;
}
double ProjectSession::waveformZoomStep(bool in) const
{
    // A small tolerance, so a fader value just off a step does not stop there twice.
    constexpr double tolerance = 1.0e-6;
    if (in)
    {
        for (const auto step : waveformZoomSteps) if (step > waveformZoomState + tolerance) return step;
        return maxWaveformZoom;
    }
    for (auto it = waveformZoomSteps.rbegin(); it != waveformZoomSteps.rend(); ++it) if (*it < waveformZoomState - tolerance) return *it;
    return minWaveformZoom;
}
namespace
{
    // "active scale view visible id:height ...": EditItemIDs never contain spaces or colons.
    juce::String fitText(const ProjectSession::ArrangementFit& fit)
    {
        juce::StringArray tokens { fit.active ? "1" : "0", juce::var(fit.scale).toString() /* round-trips exactly */, juce::String(static_cast<juce::int64>(std::llround(fit.view))), juce::String(fit.visible) };
        for (const auto& [id, height] : fit.heights) tokens.add(id + ":" + juce::String(height));
        return tokens.joinIntoString(" ");
    }
    ProjectSession::ArrangementFit fitFromText(const juce::String& text)
    {
        const auto tokens = juce::StringArray::fromTokens(text, " ", {});
        if (tokens.size() < 4) return {};
        ProjectSession::ArrangementFit fit { tokens[1].getDoubleValue(), tokens[2].getDoubleValue(), tokens[3].getIntValue(), {}, tokens[0] == "1" };
        for (int i = 4; i < tokens.size(); ++i)
            if (tokens[i].containsChar(':'))
                fit.heights.emplace_back(tokens[i].upToFirstOccurrenceOf(":", false, false),
                                         tokens[i].fromFirstOccurrenceOf(":", false, false).getIntValue());
        return fit;
    }
    const juce::Identifier outputsCollapsedID[] { "composerOutputsCollapsed", "composerMixerOutputsCollapsed" }; // D150
    const char* const fitProperties[] { "composerFitBeforeWidth", "composerFitAfterWidth", "composerFitBeforeHeight", "composerFitAfterHeight" };
}
void ProjectSession::resetDocumentViewState()
{
    viewZoomState = {};
    arrangementFitsState = {};
    documentEditorOpenState = false;
    documentEditorHeightState = 480;
    documentRacksHeightState = 0;
    tempoTrackHeightState = 64;
    tempoTrackCollapsedState = false;
    mixerShownState = false;
    racksShownState = false;
    mixerSectionsState = mixerSectionsDefault;
    mixerCollapsedState.clear();
    for (auto& collapsed : outputsCollapsedState) collapsed.clear();
    markerLaneViews.clear();
    chordLaneView = {};
    transposeLaneView = {};
    chordRollState = {};
    scoreRollState = {};
    chordWrite = {};
    chordPlayViaID = {};
    punchOn = false;
    playStartModeState = PlayStartMode::resume;
    gridState = {};
    rulerRowsState = timecode::bit(timecode::Format::bars);
    transportFormats = { timecode::Format::bars, timecode::Format::time };
    playAnchor.reset();
    partSelection.clear();
    rangeSelected.reset();
}
void ProjectSession::restoreDocumentViewState()
{
    documentEditorOpenState = static_cast<bool>(edit->state["composerEditorOpen"]);
    const auto height = static_cast<int>(edit->state["composerEditorHeight"]);
    documentEditorHeightState = height > 0 ? height : 480;
    setDocumentRacksHeight(edit->state["composerRacksHeight"]);
    // D42: a document without the attributes opens with the default, expanded tempo row.
    setTempoTrackHeight(edit->state.getProperty("composerTempoTrackHeight", 64));
    tempoTrackCollapsedState = static_cast<bool>(edit->state["composerTempoTrackCollapsed"]);
    // D56: a document without the attributes opens on the piano roll with the default sections.
    mixerShownState = static_cast<bool>(edit->state["composerMixerShown"]);
    racksShownState = static_cast<bool>(edit->state["composerRacksShown"]);
    setMixerSections(edit->state.getProperty("composerMixerSections", mixerSectionsDefault));
    mixerCollapsedState.clear();
    for (const auto& id : juce::StringArray::fromTokens(edit->state["composerMixerCollapsed"].toString(), " ", {}))
        mixerCollapsedState.insert(id);
    for (size_t place = 0; place < 2; ++place)
    {
        outputsCollapsedState[place].clear();
        for (const auto& id : juce::StringArray::fromTokens(edit->state[outputsCollapsedID[place]].toString(), " ", {}))
            outputsCollapsedState[place].insert(id);
    }
    // D48: a document without the attributes opens at the default zoom.
    const ViewZoom defaults;
    setViewZoom({ edit->state.getProperty("composerArrangementZoom", defaults.arrangementPixelsPerBeat),
                  edit->state.getProperty("composerRollZoom", defaults.rollPixelsPerQuarter),
                  edit->state.getProperty("composerRollRowHeight", defaults.rollRowHeight) });
    // D05 refinement: a document without the attribute opens at ×1.
    setWaveformZoom(edit->state.getProperty("composerWaveformZoom", 1.0));
    showGainLinesState = edit->state.getProperty("composerShowGainLines", false);
    showEditorGainLinesState = edit->state.getProperty("composerShowEditorGainLines", false);
    auto& fits = arrangementFitsState;
    ArrangementFit* fitSlots[] { &fits.beforeWidth, &fits.afterWidth, &fits.beforeHeight, &fits.afterHeight };
    for (int i = 0; i < 4; ++i) *fitSlots[i] = fitFromText(edit->state[fitProperties[i]].toString());
    // D06: the chord lane's view state; a document without it opens at the defaults.
    chordLaneView = {};
    setChordLaneHeight(edit->state.getProperty("composerChordLaneHeight", chord::defaultHeight));
    chordLaneView.collapsed = edit->state["composerChordLaneCollapsed"];
    chordLaneView.armed = edit->state["composerChordLaneArmed"];
    chordLaneView.shown = edit->state["composerChordLaneShown"];
    // D78: the transposition lane's view state, likewise.
    transposeLaneView = {};
    setTransposeLaneHeight(edit->state.getProperty("composerTransposeLaneHeight", transpose::defaultHeight));
    transposeLaneView.collapsed = edit->state["composerTransposeLaneCollapsed"];
    transposeLaneView.shown = edit->state["composerTransposeLaneShown"];
    // D06.3: the piano roll's harmony view; missing attributes are the defaults (no fold, both marks on).
    chordRollState = {};
    chordRollState.fold = static_cast<chord::Fold>(std::clamp(static_cast<int>(edit->state["composerRollFold"]), 0, 2));
    chordRollState.scaleRows = edit->state.getProperty("composerRollScaleRows", true);
    chordRollState.transposeRow = edit->state.getProperty("composerRollTransposeRow", true);
    scoreRollState = {};
    scoreRollState.shown = edit->state["composerScoreShown"];
    scoreRollState.collapsed = edit->state["composerScoreCollapsed"];
    scoreRollState.transposed = edit->state["composerScoreTransposed"];
    scoreRollState.dynamicsShown = edit->state["composerDynamicsShown"];
    scoreRollState.dynamicsCollapsed = edit->state["composerDynamicsCollapsed"];
    scoreRollState.height = juce::jlimit(60, 800, static_cast<int>(edit->state.getProperty("composerScoreHeight", 240)));
    readChordWriteState();
    // D45: each marker lane keeps its height and collapsed state on its own list entry.
    markerLaneViews.clear();
    for (auto lane : edit->state.getChildWithName(markerLaneList))
        if (lane.hasType(markerLaneItem) && lane.hasProperty(markerLaneHeightId))
        {
            setMarkerLaneHeight(lane[markerLaneId].toString(), lane[markerLaneHeightId]);
            setMarkerLaneCollapsed(lane[markerLaneId].toString(), lane[markerLaneCollapsedId]);
        }
    playStartModeState = edit->state["composerPlayStartMode"].toString() == "previousStart"
        ? PlayStartMode::previousStart : PlayStartMode::resume;
    // D39: a document without the attributes opens on Fixed 1/16 straight.
    const auto gridModes = juce::StringArray { "free", "auto", "fixed" }, gridFeels = juce::StringArray { "straight", "triplet", "dotted" };
    gridState = {};
    if (const auto mode = gridModes.indexOf(edit->state["composerGridMode"].toString()); mode >= 0)
        gridState.mode = static_cast<grid::Mode>(mode);
    if (const auto feel = gridFeels.indexOf(edit->state["composerGridFeel"].toString()); feel >= 0)
        gridState.feel = static_cast<grid::Feel>(feel);
    if (edit->state.hasProperty("composerGridValue") && grid::isValue(static_cast<int>(edit->state["composerGridValue"])))
        gridState.value = static_cast<int>(edit->state["composerGridValue"]);
    // D44: a document without the attributes opens with the Bars row and Bars/Time readouts.
    const auto rows = static_cast<int>(edit->state["composerRulerRows"]) & timecode::allRows;
    rulerRowsState = rows != 0 ? rows : timecode::bit(timecode::Format::bars);
    transportFormats = { timecode::Format::bars, timecode::Format::time };
    for (int field = 0; field < 2; ++field)
        if (const auto index = static_cast<int>(edit->state.getProperty("composerTransportFormat" + juce::String(field), -1));
            index >= 0 && index < static_cast<int>(timecode::formats.size()))
            transportFormats[static_cast<size_t>(field)] = timecode::formats[static_cast<size_t>(index)];
    playAnchor.reset();
    // The composer's selection reopens with the document, so the MIDI editor shows the same music.
    // D46: the whole part selection, when there was more than one part.
    partSelection.clear();
    rangeSelected.reset();
    for (const auto& id : juce::StringArray::fromTokens(edit->state["composerSelectedParts"].toString(), " ", {}))
        for (auto* track : channelTracks(*edit))
            for (auto* item : track->getClips())
                if (te::EditItemID::fromID(item->state) == te::EditItemID::fromString(id))
                    partSelection.push_back(item->state);
    const auto savedPart = te::EditItemID::fromString(edit->state["composerSelectedPart"].toString());
    if (savedPart.isValid())
        for (auto* track : channelTracks(*edit))
            for (auto* item : track->getClips())
                if (te::EditItemID::fromID(item->state) == savedPart)
                    if (auto* midi = dynamic_cast<te::MidiClip*>(item))
                    {
                        clip = midi;
                        setActiveTrack(track->state);
                        return;
                    }
    const auto savedTrack = te::EditItemID::fromString(edit->state["composerSelectedTrack"].toString());
    if (savedTrack.isValid())
        for (auto* track : channelTracks(*edit))
            if (te::EditItemID::fromID(track->state) == savedTrack)
            {
                setActiveTrack(track->state);
                return;
            }
}
namespace
{
// D98: one line per entry, "<milliseconds since 1970>\t<absolute path>", newest first.
constexpr auto recentDocumentsKey = "recentDocuments";
std::vector<ProjectSession::RecentDocument> parseRecents(const juce::String& stored)
{
    std::vector<ProjectSession::RecentDocument> recents;
    for (const auto& line : juce::StringArray::fromLines(stored))
    {
        const auto path = line.fromFirstOccurrenceOf("\t", false, false);
        if (!juce::File::isAbsolutePath(path)) continue;
        const juce::File file(path);
        if (std::any_of(recents.begin(), recents.end(), [&](const auto& r) { return r.file == file; })) continue;
        recents.push_back({ file, juce::Time(line.upToFirstOccurrenceOf("\t", false, false).getLargeIntValue()) });
        if (static_cast<int>(recents.size()) == ProjectSession::maximumRecentDocuments) break;
    }
    return recents;
}
juce::Result storeRecents(juce::PropertiesFile& properties, const std::vector<ProjectSession::RecentDocument>& recents)
{
    juce::StringArray lines;
    for (const auto& recent : recents) lines.add(juce::String(recent.opened.toMilliseconds()) + "\t" + recent.file.getFullPathName());
    properties.setValue(recentDocumentsKey, lines.joinIntoString("\n"));
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The recent sessions could not be saved.");
}
}
void ProjectSession::rememberDocument(const juce::File& file)
{
    auto recents = recentDocuments();
    recents.erase(std::remove_if(recents.begin(), recents.end(), [&](const auto& r) { return r.file == file; }), recents.end());
    recents.insert(recents.begin(), { file, juce::Time::getCurrentTime() });
    if (static_cast<int>(recents.size()) > maximumRecentDocuments) recents.resize((size_t) maximumRecentDocuments);
    storeRecents(engine->getPropertyStorage().getPropertiesFile(), recents);
}
std::vector<ProjectSession::RecentDocument> ProjectSession::recentDocuments() const
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    if (properties.containsKey(recentDocumentsKey)) return parseRecents(properties.getValue(recentDocumentsKey));
    // A computer that only knows D97's last document starts its list with it.
    const auto legacy = properties.getValue("lastDocument");
    if (!juce::File::isAbsolutePath(legacy)) return {};
    const juce::File file(legacy);
    return { { file, file.getLastModificationTime() } };
}
juce::Result ProjectSession::removeRecentDocument(const juce::File& file)
{
    auto recents = recentDocuments();
    const auto before = recents.size();
    recents.erase(std::remove_if(recents.begin(), recents.end(), [&](const auto& r) { return r.file == file; }), recents.end());
    if (recents.size() == before) return juce::Result::fail("That session is not in the recent list.");
    return storeRecents(engine->getPropertyStorage().getPropertiesFile(), recents);
}
juce::Result ProjectSession::clearRecentDocuments()
{
    return storeRecents(engine->getPropertyStorage().getPropertiesFile(), {});
}
ProjectSession::OpenTabs ProjectSession::openTabs() const
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    OpenTabs result;
    for (const auto& path : juce::StringArray::fromLines(properties.getValue("openTabs")))
        if (juce::File::isAbsolutePath(path)) result.files.emplace_back(path);
    result.front = properties.getIntValue("openTabsFront", 0);
    return result;
}
void ProjectSession::rememberOpenTabs(const OpenTabs& open)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    juce::StringArray paths;
    for (const auto& file : open.files) paths.add(file.getFullPathName());
    // The properties file writes only when a value really changes.
    properties.setValue("openTabs", paths.joinIntoString("\n"));
    properties.setValue("openTabsFront", open.front);
    properties.saveIfNeeded();
}
bool ProjectSession::isUntouchedUntitled() const
{
    // Not canUndo(): allocating playback adds the input devices to the history a moment after the launch.
    return emptyDocument && documentFile == juce::File() && !isModified();
}
juce::File ProjectSession::lastDocument() const
{
    const auto recents = recentDocuments();
    return recents.empty() ? juce::File() : recents.front().file;
}
ProjectSession::StartupMode ProjectSession::startupMode() const
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    const auto stored = properties.getValue("startupMode");
    if (stored == "reopenLast") return StartupMode::reopenLast;
    if (stored == "empty") return StartupMode::empty;
    if (stored == "chooser") return StartupMode::chooser;
    // D97 stored a switch whose default was on: only an explicit off is kept (Start empty); on takes the new default.
    if (properties.containsKey("reopenLastSession") && !properties.getBoolValue("reopenLastSession")) return StartupMode::empty;
    return StartupMode::chooser;
}
juce::Result ProjectSession::setStartupMode(StartupMode mode)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue("startupMode", mode == StartupMode::reopenLast ? "reopenLast" : mode == StartupMode::empty ? "empty" : "chooser");
    return properties.saveIfNeeded() ? juce::Result::ok() : juce::Result::fail("The startup setting could not be saved.");
}
juce::File ProjectSession::interruptedStartupDocument() const
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    if (const auto path = properties.getValue("startupLoadDocument"); juce::File::isAbsolutePath(path)) return juce::File(path);
    // A D97 mark is a bare flag for the last document.
    return properties.getBoolValue("startupLoadInProgress", false) ? lastDocument() : juce::File();
}
void ProjectSession::markStartupLoad(const juce::File& loading)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.removeValue("startupLoadInProgress");
    properties.setValue("startupLoadDocument", loading == juce::File() ? juce::String() : loading.getFullPathName());
    properties.saveIfNeeded(); // must reach disk before a load that may crash
}
std::vector<ProjectSession::PluginPlace> ProjectSession::activePlugins(const juce::File& file)
{
    std::vector<PluginPlace> found;
    std::unique_ptr<juce::XmlElement> xml;
    if (documentXml::read(projectPackage::editFile(file), xml, documentXml::maximumProjectBytes).failed()) return found;
    std::function<void(const juce::XmlElement&, const juce::String&)> walk = [&](const juce::XmlElement& element, const juce::String& place)
    {
        auto here = place;
        if (element.hasTagName("TRACK")) here = element.getStringAttribute("name", "Track");
        else if (element.hasTagName("RACK")) here = "Rack " + element.getStringAttribute("name");
        if (element.hasTagName("PLUGIN") && element.getStringAttribute("type") == te::ExternalPlugin::xmlTypeName)
            found.push_back({ element.getStringAttribute("name", "Plugin"), here });
        for (auto* child : element.getChildIterator()) walk(*child, here);
    };
    walk(*xml, "Master");
    return found;
}

void ProjectSession::writeDocumentViewState(juce::ValueTree state)
{
    state.setProperty("composerSchemaVersion", 3, nullptr);
    if (!state.hasProperty(araSource::homeId)) state.setProperty(araSource::homeId, mediaRoot().getFullPathName(), nullptr); // D124
    // F03 view state: on the document root, with no undo manager, so it reopens with the project
    // without entering the history or the dirty flag.
    state.setProperty("composerEditorOpen", documentEditorOpenState, nullptr);
    state.setProperty("composerEditorHeight", documentEditorHeightState, nullptr);
    state.setProperty("composerRacksHeight", documentRacksHeightState, nullptr);
    state.setProperty("composerTempoTrackHeight", tempoTrackHeightState, nullptr);
    state.setProperty("composerTempoTrackCollapsed", tempoTrackCollapsedState, nullptr);
    state.setProperty("composerMixerShown", mixerShownState, nullptr);
    state.setProperty("composerRacksShown", racksShownState, nullptr);
    state.setProperty("composerMixerSections", mixerSectionsState, nullptr);
    juce::StringArray mixerCollapsed;
    for (const auto& id : mixerCollapsedState) if (findFolderTree(id).isValid()) mixerCollapsed.add(id);
    state.setProperty("composerMixerCollapsed", mixerCollapsed.joinIntoString(" "), nullptr);
    for (size_t place = 0; place < 2; ++place) // D150
    {
        juce::StringArray collapsed;
        for (auto* track : channelTracks(*edit))
            if (outputsCollapsedState[place].count(track->itemID.toString()) > 0 && !outputChannel::channelsOf(*track).empty()) collapsed.add(track->itemID.toString());
        if (collapsed.isEmpty()) state.removeProperty(outputsCollapsedID[place], nullptr);
        else state.setProperty(outputsCollapsedID[place], collapsed.joinIntoString(" "), nullptr);
    }
    state.setProperty("composerArrangementZoom", viewZoomState.arrangementPixelsPerBeat, nullptr);
    state.setProperty("composerRollZoom", viewZoomState.rollPixelsPerQuarter, nullptr);
    state.setProperty("composerRollRowHeight", viewZoomState.rollRowHeight, nullptr);
    state.setProperty("composerWaveformZoom", waveformZoomState, nullptr);
    state.setProperty("composerShowGainLines", showGainLinesState, nullptr);
    state.setProperty("composerShowEditorGainLines", showEditorGainLinesState, nullptr);
    const auto& fits = arrangementFitsState;
    const ArrangementFit* fitSlots[] { &fits.beforeWidth, &fits.afterWidth, &fits.beforeHeight, &fits.afterHeight };
    for (int i = 0; i < 4; ++i) state.setProperty(fitProperties[i], fitText(*fitSlots[i]), nullptr);
    state.setProperty("composerChordLaneHeight", chordLaneView.height, nullptr);
    state.setProperty("composerChordLaneCollapsed", chordLaneView.collapsed, nullptr);
    state.setProperty("composerChordLaneArmed", chordLaneView.armed, nullptr);
    state.setProperty("composerChordLaneShown", chordLaneView.shown, nullptr);
    state.setProperty("composerTransposeLaneHeight", transposeLaneView.height, nullptr);
    state.setProperty("composerTransposeLaneCollapsed", transposeLaneView.collapsed, nullptr);
    state.setProperty("composerTransposeLaneShown", transposeLaneView.shown, nullptr);
    state.setProperty("composerRollFold", static_cast<int>(chordRollState.fold), nullptr);
    state.setProperty("composerRollScaleRows", chordRollState.scaleRows, nullptr);
    state.setProperty("composerRollTransposeRow", chordRollState.transposeRow, nullptr);
    state.setProperty("composerScoreShown", scoreRollState.shown, nullptr);
    state.setProperty("composerScoreCollapsed", scoreRollState.collapsed, nullptr);
    state.setProperty("composerScoreTransposed", scoreRollState.transposed, nullptr);
    state.setProperty("composerScoreHeight", scoreRollState.height, nullptr);
    state.setProperty("composerDynamicsShown", scoreRollState.dynamicsShown, nullptr);
    state.setProperty("composerDynamicsCollapsed", scoreRollState.dynamicsCollapsed, nullptr);
    state.removeProperty("composerRollChordTones", nullptr); // CHORD TONES retired (2026-11-13).
    writeChordWriteState(state);
    for (auto lane : state.getChildWithName(markerLaneList))
    {
        const auto id = lane[markerLaneId].toString();
        lane.setProperty(markerLaneHeightId, markerLaneHeight(id), nullptr);
        lane.setProperty(markerLaneCollapsedId, markerLaneCollapsed(id), nullptr);
    }
    state.setProperty("composerPlayStartMode",
        playStartModeState == PlayStartMode::previousStart ? "previousStart" : "resume", nullptr);
    state.setProperty("composerGridMode", juce::StringArray { "free", "auto", "fixed" }[static_cast<int>(gridState.mode)], nullptr);
    state.setProperty("composerGridValue", gridState.value, nullptr);
    state.setProperty("composerGridFeel", juce::StringArray { "straight", "triplet", "dotted" }[static_cast<int>(gridState.feel)], nullptr);
    state.setProperty("composerRulerRows", rulerRowsState, nullptr);
    for (int field = 0; field < 2; ++field)
        state.setProperty("composerTransportFormat" + juce::String(field), static_cast<int>(transportFormats[static_cast<size_t>(field)]), nullptr);
    if (clip) state.setProperty("composerSelectedPart", te::EditItemID::fromID(clip->state).toString(), nullptr);
    else state.removeProperty("composerSelectedPart", nullptr);
    {
        juce::StringArray ids;
        for (const auto& part : selectedParts()) ids.add(te::EditItemID::fromID(part).toString());
        if (ids.size() > 1) state.setProperty("composerSelectedParts", ids.joinIntoString(" "), nullptr);
        else state.removeProperty("composerSelectedParts", nullptr);
    }
    if (activeTrack.isValid())
        state.setProperty("composerSelectedTrack", te::EditItemID::fromID(activeTrack).toString(), nullptr);
    else state.removeProperty("composerSelectedTrack", nullptr);
}

void ProjectSession::flushForSave()
{
    endTrackStateGesture();
    releaseHeldAutomation(); // D61: a hand hold's bypass is never saved
    if (isPlaying() || isRecording() || playlistOn || chordTake || !liveNotes.empty() || !recordingAudioTracks.empty())
        stop();
    else
        auditionKeyUpAll();
    endTakeSolos(); // D76: the document keeps the comp
    writeDocumentViewState(edit->state);
}

void ProjectSession::flushStateSelectively(bool openPluginsAlreadyFlushed)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (!edit) return;
    edit->state.setProperty(te::IDs::appVersion, engine->getPropertyStorage().getApplicationVersion(), nullptr);
    edit->state.setProperty(te::IDs::modifiedBy, engine->getPropertyStorage().getUserName(), nullptr);
    for (auto* p : te::getAllPlugins(*edit, true))
    {
        if (auto* ext = dynamic_cast<te::ExternalPlugin*>(p))
        {
            const bool showing = ext->windowState != nullptr && ext->windowState->isWindowShowing();
            const bool needsEditorFlush = (showing && !openPluginsAlreadyFlushed)
                                       || (!showing && pluginsNeedingFlush.contains(ext->itemID));
            const bool neverFlushed = !ext->state.hasProperty(te::IDs::state)
                                   && ext->getAudioPluginInstance() != nullptr;
            if (needsEditorFlush || neverFlushed)
            {
                ext->flushPluginStateToValueTree();
                if (!showing) pluginsNeedingFlush.removeAllInstancesOf(ext->itemID);
            }
            else if (!showing)
            {
                edit->flushPluginStateIfNeeded(*ext);
            }
        }
        else
        {
            p->flushPluginStateToValueTree();
        }
    }
    for (auto* m : te::getAllModifiers(*edit)) m->flushPluginStateToValueTree();
    bool hasAra = false;
    for (auto* at : te::getAudioTracks(*edit))
    {
        // ClipTrack::flushStateToValueTree() calls Track::flushStateToValueTree() which would unconditionally
        // flush every plugin on the track; plugins were already flushed selectively above, so flush clips and output.
        for (auto* item : at->getClips())
        {
            item->flushStateToValueTree();
            if (!hasAra)
                if (auto* audio = dynamic_cast<te::AudioClipBase*>(item); audio != nullptr && audio->isUsingARA())
                    hasAra = true;
        }
        at->getOutput().flushStateToValueTree();
    }
    if (hasAra) edit->getARADocument().flushStateToValueTree();
}

bool ProjectSession::writeXmlDirect(const juce::ValueTree& state, const juce::File& target, juce::int64* bytesWritten)
{
    const auto xml = state.createXml();
    if (!xml) return false;
    documentState::compact(*xml);
    juce::FileOutputStream out(target, 1 << 18);
    if (!out.openedOk()) return false;
    out.setPosition(0);
    out.truncate();
    juce::XmlElement::TextFormat format;
    format.lineWrapLength = std::numeric_limits<int>::max();
    xml->writeTo(out, format);
    out.flush();
    if (out.getStatus().failed()) return false;
    if (bytesWritten != nullptr) *bytesWritten = out.getPosition();
    return true;
}

juce::Result ProjectSession::save(const juce::File& file)
{
    if (audioImportJob) return juce::Result::fail("Wait for the audio import to finish, or cancel it, before saving.");
    waitForRecoveryWorker(true);
    flushForSave();
    flushStateSelectively();
    // D05: the document is a package; a legacy flat file becomes one, its original kept as -legacy.
    const auto previousRoot = mediaRoot();
    // A document that could not be opened again is never published: the previous one stays, and the project unsaved.
    bool tooLarge = false;
    if (auto result = projectPackage::save(file, previousRoot, [this, &tooLarge](const juce::File& xml)
            {
                juce::int64 bytes = 0;
                if (!writeXmlDirect(edit->state, xml, &bytes)) return false;
                tooLarge = bytes > documentXml::maximumProjectBytes;
                return !tooLarge;
            });
        result.failed())
        return tooLarge ? juce::Result::fail("Save failed: the project is larger than the " + documentXml::limitText(documentXml::maximumProjectBytes)
                                             + " limit. The previous document is still available.")
                        : result;
    edit->editFileRetriever = [xml = projectPackage::editFile(file)] { return xml; };
    documentFile = file;
    adoptMediaRoot(previousRoot);
    removeUnusedWarpCopies(); // D73
    // D110: a template saved back says whether it still holds parts; a template is never a recent session.
    if (isTemplateDocument()) projectTemplate::writeInfo(file, documentHasParts());
    else rememberDocument(file);
    edit->resetChangedStatus();
    modified = false;
    retireRecovery();
    pluginsShownSinceSave.clear(); // plugin editors count again from here; an editor still open keeps counting
    pluginsNeedingFlush.clear();
    for (auto* p : te::getAllPlugins(*edit, true))
        if (p->windowState != nullptr && p->windowState->isWindowShowing())
        {
            pluginsShownSinceSave.add(p->itemID);
            pluginsNeedingFlush.add(p->itemID);
        }
    return juce::Result::ok();
}

juce::Result ProjectSession::open(const juce::File& file, bool untitled)
{
    endTrackStateGesture();
    juce::ValueTree state;
    if (auto result = readDocument(file, state); result.failed()) return result;
    te::Edit::Options options { *engine, state, te::ProjectItemID::createNewID(te::ProjectID {}) };
    options.editFileRetriever = [xml = projectPackage::editFile(file)] { return xml; };
    // D05: while the Edit builds, media resolves inside the package being opened.
    options.filePathResolver = [root = projectPackage::isPackage(file) ? file : juce::File()](const juce::String& stored)
    { return projectPackage::resolve(root, stored); };
    return adoptOpened(te::Edit::createEdit(std::move(options)), file, {}, untitled);
}

std::shared_ptr<te::EditLoader::Handle> ProjectSession::openAsync(const juce::File& file, std::function<void(juce::Result)> done, juce::File recoveredFrom,
                                                                  bool untitled)
{
    JUCE_ASSERT_MESSAGE_THREAD
    endTrackStateGesture();
    juce::ValueTree state;
    if (auto result = readDocument(file, state); result.failed()) { done(result); return {}; }
    te::Edit::Options options { *engine, state, te::ProjectItemID::createNewID(te::ProjectID {}) };
    options.editFileRetriever = [xml = projectPackage::editFile(file)] { return xml; };
    // D05: while the Edit builds, media resolves inside the package being opened.
    options.filePathResolver = [root = projectPackage::isPackage(file) ? file : juce::File()](const juce::String& stored)
    { return projectPackage::resolve(root, stored); };
    const std::weak_ptr<int> alive = lifetime;
    auto pending = std::make_shared<PendingOpen>();
    pendingOpen = pending;
    return te::EditLoader::loadEdit(std::move(options), [this, alive, pending, file, recoveredFrom, untitled, done = std::move(done)](std::unique_ptr<te::Edit> loaded)
    {
        // On the loader thread: only park the Edit. The message thread adopts it; if the session has gone
        // by then, its destructor already freed the parked Edit while the engine existed.
        { const std::scoped_lock hold(pending->lock); pending->edit = std::move(loaded); }
        juce::MessageManager::callAsync([this, alive, pending, file, recoveredFrom, untitled, done]
        {
            if (alive.expired()) return;
            std::unique_ptr<te::Edit> built;
            { const std::scoped_lock hold(pending->lock); built = std::move(pending->edit); }
            if (pendingOpen == pending) pendingOpen.reset();
            done(adoptOpened(std::move(built), file, recoveredFrom, untitled));
        });
    });
}

juce::Result ProjectSession::validateDocumentState(const juce::ValueTree& state)
{
    if (!state.isValid() || !state.hasType("EDIT")
        || !juce::isPositiveAndNotGreaterThan(static_cast<int>(state["composerSchemaVersion"]), 3))
        return juce::Result::fail("Unrecognised format. Open a Clef project or a legacy .composer document.");
    const auto exceedsDepth = [](const auto& self, const juce::ValueTree& node, int depth) -> bool
    {
        if (depth > documentXml::maximumDepth) return true;
        for (const auto& child : node)
            if (self(self, child, depth + 1)) return true;
        return false;
    };
    if (exceedsDepth(exceedsDepth, state, 1))
        return juce::Result::fail("XML nesting exceeds the document/preset limit of 256 elements.");
    if (auto result = articulation::validate(state, state); result.failed()) return result;
    if (auto result = directions::validateTree(state); result.failed()) return result;
    // Validate audio positions before Tracktion constructs clips and normalises invalid values.
    for (auto track : state)
        if (track.hasType(te::IDs::TRACK))
            for (auto item : track)
                if (item.hasType(te::IDs::AUDIOCLIP))
                {
                    const double start = item[te::IDs::start], length = item[te::IDs::length], offset = item[te::IDs::offset];
                    if (!std::isfinite(start) || !std::isfinite(length) || !std::isfinite(offset)
                        || start < 0 || length <= 0 || offset < 0
                        || start + length > te::Edit::getMaximumEditEnd().inSeconds())
                        return juce::Result::fail("Invalid audio clip position, offset or length.");
                }
    return juce::Result::ok();
}

juce::Result ProjectSession::readDocument(const juce::File& file, juce::ValueTree& state)
{
    std::unique_ptr<juce::XmlElement> xml;
    if (const auto result = documentXml::read(projectPackage::editFile(file), xml, documentXml::maximumProjectBytes); result.failed()) return result;
    if (!xml || !xml->hasTagName("EDIT")
        || !juce::isPositiveAndNotGreaterThan(xml->getIntAttribute("composerSchemaVersion"), documentState::sharedSchema))
        return juce::Result::fail("Unrecognised format. Open a Clef project or a legacy .composer document.");
    if (const auto result = documentState::expand(*xml); result.failed()) return result;
    state = juce::ValueTree::fromXml(*xml);
    return validateDocumentState(state);
}

juce::Result ProjectSession::adoptOpened(std::unique_ptr<te::Edit> candidate, const juce::File& file, const juce::File& recoveredFrom, bool untitled)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (!candidate)
        return juce::Result::fail("Could not read the document.");
    te::MidiClip::Ptr midi;
    for (auto* track : channelTracks(*candidate))
        for (auto* item : track->getClips())
        {
            auto* found = dynamic_cast<te::MidiClip*>(item);
            if (!found)
            {
                if (!dynamic_cast<te::WaveAudioClip*>(item))
                    return juce::Result::fail("Unsupported clip type in project.");
                const auto range = item->getPosition().time;
                if (!std::isfinite(range.getStart().inSeconds()) || !std::isfinite(range.getEnd().inSeconds())
                    || range.getStart().inSeconds() < 0 || range.getLength().inSeconds() <= 0
                    || range.getEnd() > te::Edit::getMaximumEditEnd())
                    return juce::Result::fail("Invalid audio clip position or length.");
                continue;
            }
            const auto length = clipBeats(*found);
            const auto start = candidate->tempoSequence.toBeats(found->getPosition().time.getStart()).inBeats();
            if (!std::isfinite(start) || start < 0 || !std::isfinite(length) || length <= 0 || start + length > 1000000)
                return juce::Result::fail("Invalid part position or length.");
            // Only the notes' own values: a note may lie outside the part, hidden by a trim (D34) or a slip (D104), and
            // after a tempo change one ending on the part's end overshoots it by a rounding error.
            for (auto* note : found->getSequence().getNotes())
                if (auto result = validateNoteFields({ note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(),
                                                      note->getNoteNumber(), note->getVelocity() }); result.failed())
                    return result;
            if (!midi) midi = found;
        }
    if (auto* markerTrack = candidate->getMarkerTrack())
        for (auto* item : markerTrack->getClips())
        {
            const auto range = item->getPosition().time;
            if (!std::isfinite(range.getStart().inSeconds()) || !std::isfinite(range.getEnd().inSeconds())
                || range.getStart().inSeconds() < 0 || range.getEnd() > te::Edit::getMaximumEditEnd())
                return juce::Result::fail("Invalid marker position.");
        }
    if (auto result = directions::validateStored(*candidate); result.failed()) return result;
    candidate->state.setProperty("composerSchemaVersion", 3, nullptr);
    // Track construction during Undo must not lazily create the scene tree through the undo manager.
    candidate->getSceneList();
    candidate->getUndoManager().clearUndoHistory();
    candidate->resetChangedStatus();
    cancelInstrumentLoad();
    stop();
    resetMeterClient();
    clip = nullptr;
    if (isFront()) // D111: a project loading behind leaves the front one's registries alone
    {
        chase::Registry::instance().clear();
        chordPlayback::Registry::instance().clear();
        transpose::Registry::instance().clear();
    }
    chordAuditioned.clear();
    armMacroMap({}, {}); // D59.2: map mode listens to the old edit's parameters
    automationTouch.reset(); lastTouched = nullptr; // D61: the touch watcher listens to the old edit
    endTrackStateGesture(); tapSequence.reset(); tapInhibitor.reset(); // F06: no undo hold may outlive the old edit
    midiPreviewState.reset(); // D102: the preview's undo hold belongs to the old edit
    cancelAudioImport(); // D05: an import belongs to the old document
    retireRecovery();
    forgetUntitledMedia();
    edit = std::move(candidate);
    emptyDocument = false;
    ++openedDocuments;
    // A recovery copy and a template's work copy have no document file: their media is the folder opened.
    documentFile = recoveredFrom == juce::File() && !untitled ? file : juce::File();
    if (recoveredFrom != juce::File() || untitled) untitledMedia = file;
    installMediaResolver(*edit);
    adoptCrossfades(*edit); // D70: older overlaps keep summing
    adoptEarlierStretch(*edit); // D75: a stretch kept as Tracktion's speed becomes the part's ratio
    resumeWarpRenders(); // D73: a warped copy missing on open is rendered again; D75: a stretched one too
    resetCapture(); // D65: nothing played into another document is offered here
    unavailableArticulationsReported.clear();
    midi::opaqueMidiEncountered = false;
    watchParameterTouches();
    clip = midi;
    // D29: a document saved before the master existed gains one, and every channel still feeding
    // the hardware directly is routed into it. This happens before the history is cleared: it is an
    // import-time conversion, so the master cannot be undone away while routes point at it.
    masterCreated = ensureMasterTrack();
    const bool masterNeutralised = neutraliseEngineMaster();
    ensureBusReturns();
    assignTrackKinds();
    dropMacroModulations();
    // D45: markers without a lane of this document (an edit made elsewhere) join the first lane,
    // created when there is none; like the master, this is an import-time conversion.
    bool markersAdopted = false;
    for (const auto& m : markers())
    {
        const auto lanes = markerLanes();
        if (std::any_of(lanes.begin(), lanes.end(), [&m](const marker::Lane& l) { return l.id == m.lane; })) continue;
        juce::String target = lanes.empty() ? juce::String() : lanes.front().id;
        if (target.isEmpty()) target = appendMarkerLane("Markers");
        if (auto* found = markerClip(m.id)) found->state.setProperty(markerLane, target, nullptr);
        markersAdopted = true;
    }
    if (masterCreated || markersAdopted || masterNeutralised)
    {
        edit->getUndoManager().clearUndoHistory();
        edit->resetChangedStatus();
    }
    setActiveTrack({});
    restoreSelection();
    // F03: the view state saved with the document comes back: selected part, editor panel, play mode.
    restoreDocumentViewState();
    reconcileAra(); // D87: ARA parts whose plugin is not here play their original file (after the media root is known)
    reconcileFreezes(true); // D81: a frozen track without its file is unfrozen; files no track names go
    disabledGeneration = ~std::uint64_t {};
    reconcileDisabled(); // D83
    reconcileOutputs(); // D150: an output that came back since the last save plays again
    if (recoveredFrom == juce::File())
    {
        if (!untitled && !isTemplateDocument()) rememberDocument(file); // D110: a template is not a recent session
    }
    else
    {
        recoverySlot = recoveredFrom.getParentDirectory();
        recoveryOriginal = recovery::originalFile(recoveredFrom);
        takeSolos.clear();
        reconcileAudioTakes(nullptr);
        recoveryNotice = restoreInterruptedAudio(recoveredFrom);
    }
    reconcileRouting();
    updateAudioInputs();
    edit->resetChangedStatus();
    loopEnabled = false;
    edit->getTransport().looping = false;
    applyMetronome();
    // A migrated document stays modified until the added master, routes and marker lane are saved.
    modified = masterCreated || markersAdopted || recoveredFrom != juce::File();
    pluginsShownSinceSave.clear();
    pluginsNeedingFlush.clear();
    refreshMidiChase();
    updateLowLatency();
    // Build the playback graph now (plugins prepared, sample libraries loading) instead of on Tracktion's
    // deferred restart timer, so the whole cost lands inside the open and not after the window appears.
    edit->dispatchPendingUpdatesSynchronously();
    allocatePlayback();
    return juce::Result::ok();
}

juce::Result ProjectSession::importMidi(const juce::File& file, int* overlaps)
{
    midiFile::Content content;
    if (const auto read = midiFile::read(file, content); read.failed()) return read;
    if (overlaps) *overlaps = content.overlaps;
    auto candidate = te::createEmptyEdit(*engine, {});
    if (!candidate) return juce::Result::fail("Could not create the MIDI project.");
    candidate->tempoSequence.getTempo(0)->setBpm(120);
    candidate->tempoSequence.getTempo(0)->setCurve(1.0f);
    for (const auto& point : content.tempo)
        if (point.beat <= 0) candidate->tempoSequence.getTempo(0)->setBpm(point.bpm);
        else candidate->tempoSequence.insertTempo(te::BeatPosition::fromBeats(point.beat), point.bpm, point.curve);
    // The imported changes land on the document's own meter map, so the bar grid, the click accent and a later
    // export all agree with the source file. A document always owns a meter at beat 0.
    const auto meters = content.meters.empty() ? std::vector<meter::Change> { { 0, 4, 4 } } : content.meters;
    for (const auto& change : meters)
    {
        auto setting = change.startBeat <= 0 ? te::TimeSigSetting::Ptr(candidate->tempoSequence.getTimeSig(0))
                                            : candidate->tempoSequence.insertTimeSig(te::BeatPosition::fromBeats(change.startBeat));
        if (setting == nullptr) return juce::Result::fail("Could not create the bar from the MIDI file.");
        setting->numerator = change.numerator;
        setting->denominator = change.denominator;
    }
    te::MidiClip::Ptr first;
    for (const auto& source : content.parts)
    {
        candidate->ensureNumberOfAudioTracks(te::getAudioTracks(*candidate).size() + 1);
        auto* track = te::getAudioTracks(*candidate).getLast();
        track->setName(source.name + " | ch " + juce::String(source.channel));
        // Round up to the end of the bar that holds the last event, in the imported meter.
        auto length = meter::barLength(meters.front());
        for (const auto& bar : meter::barsBetween(meters, 0, source.events.getEndTime() + 1.0e-9))
            length = bar.start + bar.length;
        if (!validPartRange(*candidate, 0, length))
            return juce::Result::fail("The MIDI length exceeds the engine's time limit.");
        auto part = te::insertMIDIClip(*track, source.name, candidate->tempoSequence.toTime(
            te::BeatRange { te::BeatPosition(), te::BeatPosition::fromBeats(length) }));
        if (!part) return juce::Result::fail("Could not create a part from the MIDI file.");
        part->getSequence().setMidiChannel(te::MidiChannel(static_cast<uint8_t>(source.channel)));
        part->getSequence().importMidiSequence(source.events, nullptr, te::TimePosition(), nullptr);
        for (auto* note : part->getSequence().getNotes())
            if (auto result = validate({note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(),
                                       note->getNoteNumber(), note->getVelocity()}, length); result.failed()) return result;
        if (!first) first = part;
    }
    candidate->state.setProperty("composerSchemaVersion", 3, nullptr);
    // Track construction during Undo must not lazily create the scene tree through the undo manager.
    candidate->getSceneList();
    candidate->getUndoManager().clearUndoHistory();
    cancelInstrumentLoad();
    stop();
    clip = nullptr;
    if (isFront()) // D111: a project loading behind leaves the front one's registries alone
    {
        chase::Registry::instance().clear();
        chordPlayback::Registry::instance().clear();
        transpose::Registry::instance().clear();
    }
    chordAuditioned.clear();
    armMacroMap({}, {}); // D59.2: map mode listens to the old edit's parameters
    automationTouch.reset(); lastTouched = nullptr; // D61: the touch watcher listens to the old edit
    endTrackStateGesture(); tapSequence.reset(); tapInhibitor.reset(); // F06: no undo hold may outlive the old edit
    midiPreviewState.reset(); // D102: the preview's undo hold belongs to the old edit
    cancelAudioImport(); // D05: an import belongs to the old document
    retireRecovery();
    forgetUntitledMedia();
    edit = std::move(candidate);
    emptyDocument = false;
    ++openedDocuments;
    documentFile = juce::File();
    installMediaResolver(*edit);
    adoptCrossfades(*edit); // D70: older overlaps keep summing
    adoptEarlierStretch(*edit); // D75: a stretch kept as Tracktion's speed becomes the part's ratio
    resumeWarpRenders(); // D73: a warped copy missing on open is rendered again; D75: a stretched one too
    resetCapture(); // D65: nothing played into another document is offered here
    unavailableArticulationsReported.clear();
    midi::opaqueMidiEncountered = false;
    watchParameterTouches();
    clip = first;
    setActiveTrack(clip->getTrack()->state);
    documentFile = juce::File();
    modified = true;
    resetDocumentViewState();
    if (!content.markers.empty())
    {
        juce::String lane;
        addMarkerLane(file.getFileNameWithoutExtension().isNotEmpty() ? file.getFileNameWithoutExtension() : "Markers", &lane);
        for (const auto& [beat, name] : content.markers)
        {
            int id = 0;
            if (addMarker(lane, beat, beat, false, &id).failed() || name.isEmpty()) continue;
            if (auto m = markerById(id)) { m->name = name; updateMarker(id, *m, "Import marker"); }
        }
        edit->getUndoManager().clearUndoHistory();
    }
    refreshMidiChase();
    updateLowLatency();
    return juce::Result::ok();
}

juce::Result ProjectSession::exportMidi(const juce::File& file)
{
    constexpr int ppq = 9600;
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ppq);
    juce::MidiMessageSequence conductor;
    // D43: every meter change of the document is written where it happens, never a fixed 4/4.
    for (auto* signature : edit->tempoSequence.getTimeSigs())
    {
        auto message = juce::MidiMessage::timeSignatureMetaEvent(signature->numerator.get(), signature->denominator.get());
        message.setTimeStamp(std::round(signature->getStartBeat().inBeats() * ppq));
        conductor.addEvent(message);
    }
    for (auto* tempo : edit->tempoSequence.getTempos())
    {
        auto message = juce::MidiMessage::tempoMetaEvent(juce::roundToInt(60000000.0 / tempo->getBpm()));
        message.setTimeStamp(std::round(tempo->getStartBeat().inBeats() * ppq));
        conductor.addEvent(message);
    }
    // D45: markers leave as Marker meta events; a range also marks its end with a Cue point.
    for (const auto& m : markers())
    {
        auto start = juce::MidiMessage::textMetaEvent(6, m.name);
        start.setTimeStamp(std::round(m.start * ppq));
        conductor.addEvent(start);
        if (!m.range) continue;
        auto end = juce::MidiMessage::textMetaEvent(7, m.name);
        end.setTimeStamp(std::round(m.end * ppq));
        conductor.addEvent(end);
    }
    // Meters, tempos and markers share one conductor track, so they must leave here in tick order.
    conductor.sort();
    midi.addTrack(conductor);
    for (auto* track : channelTracks(*edit))
    {
        juce::MidiMessageSequence sequence;
        struct NoteRange { int channel, pitch; double start, end; };
        std::vector<NoteRange> ranges;
        sequence.addEvent(juce::MidiMessage::textMetaEvent(3, track->getName()));
        for (auto* item : track->getClips())
            if (auto* part = dynamic_cast<te::MidiClip*>(item))
            {
                const auto start = edit->tempoSequence.toBeats(part->getPosition().time.getStart()).inBeats();
                const int channel = part->getSequence().getMidiChannel().getChannelNumber();
                for (auto* note : part->getSequence().getNotes())
                {
                    const auto down = std::round((start + note->getStartBeat().inBeats()) * ppq);
                    const auto up = std::round((start + note->getEndBeat().inBeats()) * ppq);
                    if (up <= down) return juce::Result::fail("A note is shorter than the MIDI resolution of 1/9600 of a quarter.");
                    ranges.push_back({channel, note->getNoteNumber(), down, up});
                    auto on = juce::MidiMessage::noteOn(channel, note->getNoteNumber(), static_cast<juce::uint8>(note->getVelocity()));
                    auto off = juce::MidiMessage::noteOff(channel, note->getNoteNumber(), static_cast<juce::uint8>(note->getNoteOffVelocity()));
                    on.setTimeStamp(down); off.setTimeStamp(up);
                    sequence.addEvent(on); sequence.addEvent(off);
                }
                auto events = part->getSequence().exportToPlaybackMidiSequence(*part, te::MidiList::TimeBase::beatsRaw, false);
                for (int e = 0; e < events.getNumEvents(); ++e)
                {
                    auto message = events.getEventPointer(e)->message;
                    if (message.isNoteOnOrOff()) continue;
                    message.setTimeStamp(std::round((start + message.getTimeStamp()) * ppq));
                    sequence.addEvent(message);
                }
            }
        std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b)
        { return std::tie(a.channel, a.pitch, a.start) < std::tie(b.channel, b.pitch, b.start); });
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].channel == ranges[i-1].channel && ranges[i].pitch == ranges[i-1].pitch && ranges[i].start < ranges[i-1].end)
                return juce::Result::fail("Overlapping notes with the same pitch and channel on one track: separate them before exporting.");
        midi.addTrack(sequence);
    }
    juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream output(temporary.getFile());
        if (!output.openedOk() || !midi.writeTo(output, 1))
            return juce::Result::fail("MIDI export failed.");
        output.flush();
        if (output.getStatus().failed()) return output.getStatus();
    }
    if (!temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not replace the MIDI file. The previous file is kept.");
    return juce::Result::ok();
}
namespace
{
using namespace trackPresetIds;

void forEachPluginState(juce::ValueTree tree, const std::function<void(juce::ValueTree)>& visit)
{
    if (tree.hasType(te::IDs::PLUGIN)) visit(tree);
    for (auto child : tree) forEachPluginState(child, visit);
}
}

// ---- D94: track presets --------------------------------------------------------------------------
juce::String ProjectSession::trackPresetCaption(const juce::String& kind, int count)
{
    if (kind == "folder") return juce::String::fromUTF8("Folder · ") + juce::String(count);
    if (kind == "busfolder") return juce::String::fromUTF8("Bus · ") + juce::String(count);
    if (kind == "fx") return "FX";
    if (kind == "bus") return "Bus";
    return "Track";
}

juce::ValueTree ProjectSession::trackPreset(const juce::ValueTree& identity, const juce::String& folderRequest) const
{
    if (edit == nullptr) return {};
    auto folderID = folderRequest;
    auto* single = folderID.isEmpty() ? resolveTrack(identity) : nullptr;
    if (folderID.isEmpty())
    {
        if (single == nullptr || trackRole::read(single->state) == TrackRole::master) return {};
        // D150: an output channel stands for its instrument, which is saved with all its channels.
        if (auto* owner = outputChannel::instrumentOf(*single)) single = owner;
        // A bus folder's bus stands for its folder.
        for (const auto& info : folders()) if (info.bus == single->state) folderID = info.id;
    }
    std::vector<te::AudioTrack*> members;
    std::vector<juce::ValueTree> definitions;
    int count = 1;
    juce::String kind = single != nullptr ? juce::String(trackRole::toString(trackRole::read(single->state))) : juce::String();
    if (kind == trackRole::hybridValue) kind = "track";
    if (folderID.isNotEmpty())
    {
        const auto info = folder(folderID);
        if (info.id.isEmpty()) return {};
        std::function<void(const juce::String&)> gather = [&](const juce::String& id)
        {
            auto definition = findFolderTree(id).createCopy();
            if (id == folderID) definition.removeProperty(trackFolder::parent, nullptr);
            definition.removeProperty(trackFolder::pinnedTop, nullptr);
            definitions.push_back(definition);
            for (const auto& child : childFolders(id)) gather(child);
        };
        gather(folderID);
        const auto deep = folderTracksDeep(folderID);
        for (auto* track : channelTracks(*edit))
            if (track->state == info.bus || std::find(deep.begin(), deep.end(), track->state) != deep.end()) members.push_back(track);
        count = static_cast<int>(deep.size());
        kind = info.hasBus() ? "busfolder" : "folder";
    }
    else
    {
        members.push_back(single);
        for (auto* channel : outputChannel::channelsOf(*single)) members.push_back(channel);
    }
    juce::StringArray inside;
    for (auto* track : members) inside.add(track->itemID.toString());
    // The kind and count come first, so a listing reads only the file's head.
    juce::ValueTree preset(trackPresetType);
    preset.setProperty(presetKindID, kind, nullptr);
    preset.setProperty(presetCountID, count, nullptr);
    preset.setProperty(presetVersion, 1, nullptr);
    juce::ValueTree racks(presetRacksID);
    const auto buses = fxBuses();
    for (auto* track : members)
    {
        for (auto* plugin : track->pluginList) plugin->flushPluginStateToValueTree();
        track->flushStateToValueTree();
        auto copy = track->state.createCopy();
        for (int i = copy.getNumChildren(); --i >= 0;)
            if (te::Clip::isClipState(copy.getChild(i))) copy.removeChild(i, nullptr);
        for (const auto& property : { te::IDs::mute, te::IDs::solo, te::IDs::soloIsolate,
                                      juce::Identifier("composerMonitor"), juce::Identifier("composerMonitorMode"), juce::Identifier("composerAudioMonitor"),
                                      trackFolder::trackPinnedTop, trackFolder::trackHidden })
            copy.removeProperty(property, nullptr);
        if (folderID.isEmpty()) copy.removeProperty(trackFolder::trackProperty, nullptr);
        copy.removeProperty(outputTrack::property, nullptr);
        if (auto* destination = track->getOutput().getDestinationTrack())
        {
            if (inside.contains(destination->itemID.toString())) copy.setProperty(outputTrack::property, destination->itemID.toString(), nullptr);
            else
            {
                copy.setProperty(outputNameID, destination->getName(), nullptr);
                copy.setProperty(outputRoleID, trackRole::toString(trackRole::read(destination->state)), nullptr);
            }
        }
        for (int i = copy.getNumChildren(); --i >= 0;)
        {
            auto child = copy.getChild(i);
            if (!child.hasType(te::IDs::PLUGIN) || child[te::IDs::type].toString() != te::AuxSendPlugin::xmlTypeName) continue;
            // D58 sidechain feeds belong to the plugin they feed, which stays in this document.
            if (sidechain::tagged(child)) { copy.removeChild(i, nullptr); continue; }
            const int bus = child[te::IDs::busNum];
            const auto found = std::find_if(buses.begin(), buses.end(), [&](const FxBus& entry) { return entry.bus == bus; });
            auto* destination = found != buses.end() ? resolveTrack(found->track) : nullptr;
            if (destination == nullptr) { copy.removeChild(i, nullptr); continue; }
            if (inside.contains(destination->itemID.toString())) child.setProperty(sendTrackID, destination->itemID.toString(), nullptr);
            else
            {
                child.setProperty(sendNameID, destination->getName(), nullptr);
                child.setProperty(sendRoleID, trackRole::toString(trackRole::read(destination->state)), nullptr);
            }
        }
        forEachPluginState(copy, [&](juce::ValueTree plugin)
        {
            plugin.removeProperty(te::IDs::sidechainSourceID, nullptr);
            if (plugin[te::IDs::type].toString() != te::RackInstance::xmlTypeName) return;
            const auto rackID = te::EditItemID::fromProperty(plugin, te::IDs::rackType);
            if (auto type = edit->getRackList().getRackTypeForID(rackID); type != nullptr && !racks.getChildWithProperty(te::IDs::id, rackID.toString()).isValid())
            {
                type->flushStateToValueTree();
                racks.appendChild(type->state.createCopy(), nullptr);
            }
        });
        preset.appendChild(copy, nullptr);
    }
    forEachPluginState(racks, [](juce::ValueTree plugin) { plugin.removeProperty(te::IDs::sidechainSourceID, nullptr); });
    preset.appendChild(racks, nullptr);
    // D151: a linked track saved without its instrument track says which one it played.
    forEachPluginState(preset, [&](juce::ValueTree plugin)
    {
        const auto id = plugin[rackNode::linkTrackID].toString();
        if (const auto* owner = outputChannel::trackWithID(*edit, id); owner != nullptr && !inside.contains(id)) plugin.setProperty(rackNode::linkNameID, owner->getName(), nullptr);
    });
    if (!definitions.empty())
    {
        juce::ValueTree list(presetFoldersID);
        for (auto& definition : definitions) list.appendChild(definition, nullptr);
        preset.appendChild(list, nullptr);
    }
    return preset;
}

juce::Result ProjectSession::loadTrackPreset(const juce::ValueTree& preset, int beforeTrackIndex, const juce::String& folderID,
                                             juce::StringArray* missing, std::vector<juce::ValueTree>* created, bool ownStep)
{
    if (edit == nullptr) return juce::Result::fail("No document is open.");
    if (!preset.hasType(trackPresetType) || !preset.getChildWithName(te::IDs::TRACK).isValid())
        return juce::Result::fail("This file is not a track preset.");
    if (folderID.isNotEmpty() && folder(folderID).id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    if (auto result = articulation::validate(preset, preset); result.failed()) return result;
    if (auto result = directions::validateImport(preset, edit->tempoSequence); result.failed()) return result;
    stop();
    auto& history = edit->getUndoManager();
    if (ownStep) history.beginNewTransaction("Load track preset");
    // Channels and racks are remapped together, so a rack instance keeps its rack and an internal route
    // its channel. Folder IDs are Composer's own ("F3"), so folders are renumbered separately below.
    juce::ValueTree work("PRESET");
    for (const auto& child : preset)
        if (child.hasType(te::IDs::TRACK) || child.hasType(presetRacksID)) work.appendChild(child.createCopy(), nullptr);
    te::EditItemID::IDMap map;
    te::EditItemID::remapIDs(work, nullptr, *edit, &map);
    remapRackReferences(work, map);
    directions::remap(work, map);
    const auto mapped = [&map](const juce::String& id)
    {
        const auto found = map.find(te::EditItemID::fromString(id));
        return found != map.end() ? found->second.toString() : juce::String();
    };
    for (auto track : work)
    {
        if (!track.hasType(te::IDs::TRACK)) continue;
        if (track.hasProperty(outputTrack::property)) track.setProperty(outputTrack::property, mapped(track[outputTrack::property].toString()), nullptr);
        for (auto plugin : track)
            if (plugin.hasProperty(sendTrackID)) plugin.setProperty(sendTrackID, mapped(plugin[sendTrackID].toString()), nullptr);
    }
    std::map<juce::String, juce::String> folderMap;
    std::vector<juce::ValueTree> addedFolders;
    for (const auto& definition : preset.getChildWithName(presetFoldersID))
    {
        auto copy = definition.createCopy();
        folderMap[copy[trackFolder::id].toString()] = nextFolderId();
        copy.setProperty(trackFolder::id, folderMap[copy[trackFolder::id].toString()], nullptr);
        folderList(true).appendChild(copy, &history);
        addedFolders.push_back(copy);
    }
    for (auto& definition : addedFolders)
    {
        const auto parent = definition[trackFolder::parent].toString();
        if (folderMap.count(parent)) definition.setProperty(trackFolder::parent, folderMap[parent], &history);
        else if (folderID.isNotEmpty()) definition.setProperty(trackFolder::parent, folderID, &history);
        else definition.removeProperty(trackFolder::parent, &history);
        if (definition.hasProperty(trackFolder::bus)) definition.setProperty(trackFolder::bus, mapped(definition[trackFolder::bus].toString()), &history);
        for (auto route : definition.getChildWithName(trackFolder::routes))
        {
            route.setProperty(trackFolder::routeTrack, mapped(route[trackFolder::routeTrack].toString()), &history);
            const auto output = route[trackFolder::routeOutput].toString();
            if (output.startsWith(trackFolder::savedTrackPrefix) && mapped(output.fromFirstOccurrenceOf(trackFolder::savedTrackPrefix, false, false)).isNotEmpty())
                route.setProperty(trackFolder::routeOutput, trackFolder::savedTrackPrefix + mapped(output.fromFirstOccurrenceOf(trackFolder::savedTrackPrefix, false, false)), &history);
        }
    }
    for (auto rack : work.getChildWithName(presetRacksID).createCopy()) edit->getRackList().addRackTypeFrom(rack);

    // Where the channels go: before the channel at the index (never after the master); a lone FX or bus
    // joins the pinned block, before the master, as a new one would.
    const auto all = channelTracks(*edit);
    int masterIndex = all.size();
    for (int i = 0; i < all.size(); ++i) if (trackRole::read(all[i]->state) == TrackRole::master) masterIndex = i;
    const auto kind = preset[presetKindID].toString();
    const int at = kind == "fx" || kind == "bus" ? masterIndex : juce::jlimit(0, masterIndex, beforeTrackIndex);
    juce::ValueTree preceding;
    if (at < all.size()) preceding = edit->state.getChild(edit->state.indexOf(all[at]->state) - 1);
    else if (!all.isEmpty()) preceding = all.getLast()->state;
    std::vector<te::AudioTrack*> inserted;
    for (auto state : work)
    {
        if (!state.hasType(te::IDs::TRACK)) continue;
        auto copy = state.createCopy();
        // Every aux return takes a bus number free in this document.
        int bus = -1;
        for (auto plugin : copy)
            if (plugin.hasType(te::IDs::PLUGIN) && plugin[te::IDs::type].toString() == te::AuxReturnPlugin::xmlTypeName)
                plugin.setProperty(te::IDs::busNum, bus = nextFreeAuxBus(*edit), nullptr);
        if (folderMap.count(copy[trackFolder::trackProperty].toString()))
            copy.setProperty(trackFolder::trackProperty, folderMap[copy[trackFolder::trackProperty].toString()], nullptr);
        else if (folderID.isNotEmpty() && trackRole::read(copy) != TrackRole::bus) copy.setProperty(trackFolder::trackProperty, folderID, nullptr);
        else copy.removeProperty(trackFolder::trackProperty, nullptr);
        auto* track = dynamic_cast<te::AudioTrack*>(edit->insertTrack(copy, edit->state, preceding, nullptr).get());
        if (track == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The preset's channels could not be created."); }
        lockAudioToTime(*track);
        if (bus >= 0) edit->setAuxBusName(bus, track->getName());
        preceding = track->state;
        inserted.push_back(track);
    }
    // D100: a preset saved before track kinds follows the open-time rule (its tracks carry no parts).
    assignTrackKinds();
    const auto byID = [&inserted](const juce::String& id) -> te::AudioTrack*
    {
        for (auto* track : inserted) if (track->itemID.toString() == id) return track;
        return nullptr;
    };
    // Routing channels outside the preset are found by name and role.
    const auto outside = [&](const juce::String& name, const juce::String& role) -> te::AudioTrack*
    {
        for (auto* track : channelTracks(*edit))
            if (std::find(inserted.begin(), inserted.end(), track) == inserted.end() && track->getName() == name
                && trackRole::toString(trackRole::read(track->state)) == role) return track;
        return nullptr;
    };
    juce::StringArray lost;
    for (auto* track : inserted)
    {
        std::vector<te::AuxSendPlugin*> sends;
        for (auto* plugin : track->pluginList) if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin)) sends.push_back(send);
        for (auto* send : sends)
        {
            auto state = send->state;
            te::AudioTrack* destination = nullptr;
            if (state.hasProperty(sendTrackID)) destination = byID(state[sendTrackID].toString());
            else if (state.hasProperty(sendNameID)) destination = outside(state[sendNameID].toString(), state[sendRoleID].toString());
            auto* ret = destination != nullptr ? findAuxReturn(*destination) : nullptr;
            const auto name = state.hasProperty(sendNameID) ? state[sendNameID].toString() : juce::String("a send");
            for (const auto& property : { sendTrackID, sendNameID, sendRoleID }) state.removeProperty(property, nullptr);
            if (ret == nullptr || (destination != nullptr && routingWouldCycle(*track, *destination)))
            {
                lost.addIfNotAlreadyThere(name);
                send->deleteFromParent();
                continue;
            }
            state.setProperty(te::IDs::busNum, auxBusOf(*ret), nullptr);
        }
        if (auto* destination = track->state.hasProperty(outputTrack::property) ? byID(track->state[outputTrack::property].toString()) : nullptr)
            routeOutputTo(*track, *destination);
        else if (track->state.hasProperty(outputNameID))
        {
            const auto name = track->state[outputNameID].toString();
            const auto role = track->state[outputRoleID].toString();
            auto* target = role == trackRole::masterValue ? nullptr : outside(name, role);
            if (target != nullptr && !routingWouldCycle(*track, *target)) routeOutputTo(*track, *target);
            else
            {
                if (role != trackRole::masterValue) lost.addIfNotAlreadyThere(name);
                routeToMainOutput(*track);
            }
            // Joining a bus folder routes the channel to its bus, as dropping it there would.
            applyFolderRouting(*track, track->state[trackFolder::trackProperty].toString(), {});
        }
        for (const auto& property : { outputNameID, outputRoleID }) track->state.removeProperty(property, nullptr);
    }
    // The preset's own bus sums into the bus of the folder it was dropped in, like a nested bus folder.
    for (auto& definition : addedFolders)
        if (definition[trackFolder::parent].toString() == folderID && folderID.isNotEmpty())
            if (auto* bus = byID(definition[trackFolder::bus].toString())) applyFolderRouting(*bus, folderID, {});
    reconcileRouting();
    pruneSidechains();
    updateMidiInputs();
    updateAudioInputs();
    setActiveTrack(inserted.front()->state);
    if (ownStep) history.beginNewTransaction();
    modified = true;
    if (missing) *missing = lost;
    if (created) for (auto* track : inserted) created->push_back(track->state);
    return juce::Result::ok();
}

// D94: a channel just appended goes before the channel at `beforeTrackIndex` (never after the master), in `folderID`.
void ProjectSession::placeNewChannel(te::AudioTrack& track, int beforeTrackIndex, const juce::String& folderID)
{
    auto& history = edit->getUndoManager();
    const auto all = channelTracks(*edit);
    int masterIndex = all.size();
    for (int i = 0; i < all.size(); ++i) if (trackRole::read(all[i]->state) == TrackRole::master) masterIndex = i;
    const int at = juce::jlimit(0, masterIndex, beforeTrackIndex);
    if (at < all.indexOf(&track))
        edit->state.moveChild(edit->state.indexOf(track.state), edit->state.indexOf(all[at]->state), &history);
    if (folderID.isNotEmpty())
    {
        track.state.setProperty(trackFolder::trackProperty, folderID, &history);
        applyFolderRouting(track, folderID, {});
    }
    reconcileRouting();
}

// D94: a rack template or preset dropped on empty space: a new MIDI track named after it holding the rack.
juce::Result ProjectSession::addTrackWithRack(const juce::ValueTree& preset, const juce::String& name, int beforeTrackIndex,
                                              const juce::String& folderID, juce::String* created)
{
    if (!preset.hasType(rackPresetType) || !preset.getChildWithName(te::IDs::RACK).isValid())
        return juce::Result::fail("This file is not a rack preset.");
    if (folderID.isNotEmpty() && folder(folderID).id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    if (pendingInstrument && presetIsInstrument(preset)) return juce::Result::fail("An instrument is still loading.");
    stop();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("New track with " + name);
    auto* track = insertChannel(name, TrackRole::hybrid);
    if (track == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
    placeNewChannel(*track, beforeTrackIndex, folderID);
    setActiveTrack(track->state);
    // The rack joins this transaction, so the track and its rack are one undo step.
    const auto loaded = loadRackPreset(track->state, preset, {}, false, created, true);
    if (loaded.failed()) { history.undoCurrentTransactionOnly(); return loaded; }
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::addInstrumentTrack(const juce::PluginDescription& description, int beforeTrackIndex, const juce::String& folderID)
{
    if (!description.isInstrument || (description.pluginFormatName != "VST3" && description.pluginFormatName != "AudioUnit"))
        return juce::Result::fail("Choose a VST3 or Audio Unit instrument.");
    if (pendingInstrument) return juce::Result::fail("An instrument is still loading.");
    if (folderID.isNotEmpty() && folder(folderID).id.isEmpty()) return juce::Result::fail("Folder no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("New track with " + description.name);
    auto* track = insertChannel(description.name, TrackRole::hybrid);
    if (track == nullptr) { history.undoCurrentTransactionOnly(); return juce::Result::fail("Unable to create the track."); }
    placeNewChannel(*track, beforeTrackIndex, folderID);
    setActiveTrack(track->state);
    history.beginNewTransaction();
    modified = true;
    return loadInstrument(description, { track->state });
}
}

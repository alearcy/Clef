#include "ProjectSession.h"
#include "RenderSupport.h"
#include "ProjectPackage.h"
#include "PluginQuarantine.h"
#include "AudioFades.h"
#include "AraSourceRate.h"
#include "AudioMedia.h"

// D87 ARA 2: audio parts edited in an ARA plugin (Melodyne) through Tracktion's ARA host. A part is in ARA when
// its clip's stretch mode is `ara` and it names the plugin (araPluginDescription); the plugin's edits live in the
// Edit's ARA document, saved with the project. An ARA part never uses a stretch proxy (E02 finding).
// A part whose plugin is not scanned or is quarantined is *dormant*: it keeps its plugin description and the
// project keeps the ARA document, but the clip plays its original file through the normal stretcher; it wakes
// when the plugin is available again. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
const juce::Identifier dormantId("composerAraDormant");
// A part rendered through its plugin keeps the way back: the plugin (araPluginDescription), its edits (Tracktion's
// archive on the clip) and what the part played before the render. Edit with that plugin restores them.
const juce::Identifier renderedId("composerAraRendered"), renderedSourceId("composerAraSource"), renderedSpeedId("composerAraSpeed"),
                       renderedOffsetId("composerAraOffset"), renderedReversedId("composerAraReversed");
const juce::Identifier renderedIds[] { renderedId, renderedSourceId, renderedSpeedId, renderedOffsetId, renderedReversedId };
bool rendered(const te::WaveAudioClip& wave) { return wave.state.hasProperty(renderedId) && !wave.isUsingARA(); }
const juce::Identifier archiveIds[] { te::IDs::araArchive, te::IDs::araArchiveSourceID, te::IDs::araArchiveModID, te::IDs::araDocumentArchiveID };

bool stretched(const te::WaveAudioClip& wave) { return std::abs(ProjectSession::stretchRatioOf(wave) - 1.0) > 1.0e-6; }
// D73/D75: the copy a plain part played is bookkeeping of ProjectSessionQuantise.cpp; ARA reads the original.
const juce::Identifier warpPlayingId { "composerWarpPlaying" }, warpOriginalId { "composerWarpOriginal" };
void forgetCopy(te::WaveAudioClip& wave)
{
    wave.state.removeProperty(warpPlayingId, nullptr);
    wave.state.removeProperty(warpOriginalId, nullptr);
}
bool dormant(const te::WaveAudioClip& wave) { return wave.state.hasProperty(dormantId); }
bool inAra(const te::WaveAudioClip& wave) { return wave.isUsingARA() || dormant(wave); }
juce::String pluginId(te::WaveAudioClip& wave) { return wave.araPluginDescription.get().createIdentifierString(); }
// The stretch mode a part plays with outside ARA.
int plainMode() { return static_cast<int>(te::TimeStretcher::defaultMode); }

using renderSupport::pumpUntil;
// D123: the ARA slot of the part's track (empty without one).
juce::String slotOf(const te::WaveAudioClip& wave)
{
    const auto* track = wave.getTrack();
    return track != nullptr ? track->state[trackAra::plugin].toString() : juce::String();
}
bool follows(const te::WaveAudioClip& wave) { return wave.state[trackAra::follows]; }

// A part out of the plugin when the project opens misses the restore of the ARA document, and the next save writes that
// document without its edits. The part takes them along: the archive Tracktion restores when it sets up ARA again.
void keepStoredEdits(te::WaveAudioClip& wave)
{
    if (wave.state.hasProperty(te::IDs::araArchive)) return;
    const auto source = wave.state[te::IDs::araSourceID].toString(), modification = wave.state[te::IDs::araModID].toString();
    const auto stored = wave.edit.state.getChildWithName(te::IDs::ARADOCUMENT).getChildWithProperty(te::IDs::id, pluginId(wave));
    if (source.isEmpty() || modification.isEmpty() || !stored.hasProperty("data")) return;
    wave.state.setProperty(te::IDs::araArchive, stored["data"], nullptr);
    wave.state.setProperty(te::IDs::araArchiveSourceID, source, nullptr);
    wave.state.setProperty(te::IDs::araArchiveModID, modification, nullptr);
    wave.state.setProperty(te::IDs::araDocumentArchiveID, stored[te::IDs::araDocumentArchiveID], nullptr);
}
}

ProjectSession::AraGraphRelease::AraGraphRelease(ProjectSession& owner) : session(owner)
{
    auto& transport = session.edit->getTransport();
    active = transport.getCurrentPlaybackContext() != nullptr;
    if (!active) return;
    session.stop();
    transport.freePlaybackContext();
}
ProjectSession::AraGraphRelease::~AraGraphRelease()
{
    if (!active) return;
    session.allocatePlayback();
    session.edit->restartPlayback();
}

std::vector<ProjectSession::AraPlugin> ProjectSession::araPlugins() const
{
    std::vector<AraPlugin> result;
    // VST3 only: Tracktion's ARA host binds no other format (an AU of the same plugin would be a second, dead row).
    for (const auto& description : engine->getPluginManager().getARACompatiblePlugDescriptions())
        if (const auto id = description.createIdentifierString(); description.pluginFormatName == "VST3" && !quarantine->contains(id))
            result.push_back({ id, description.name });
    return result;
}
bool ProjectSession::isAraPart(const juce::ValueTree& identity) const
{
    const auto* wave = findAudioPart(identity);
    return wave != nullptr && inAra(*wave);
}
bool ProjectSession::hasAraPart(const std::vector<juce::ValueTree>& identities) const
{
    return std::any_of(identities.begin(), identities.end(), [this](const auto& identity) { return isAraPart(identity); });
}
void ProjectSession::describeAra(AudioPartView& view, te::WaveAudioClip& wave) const
{
    if (rendered(wave)) { view.araRenderedFrom = wave.araPluginDescription.get().name; return; }
    if (!inAra(wave)) return;
    const auto description = wave.araPluginDescription.get();
    view.araPlugin = description.name.isNotEmpty() ? description.name : juce::String("ARA plugin");
    view.araFollowsTrack = follows(wave) && slotOf(wave) == pluginId(wave);
    if (dormant(wave))
    {
        const auto failure = araRateFailures.find(wave.itemID.toString());
        view.araProblem = failure != araRateFailures.end() ? "cannot read this file at " + failure->second
                          : quarantine->contains(description.createIdentifierString()) ? "is quarantined" : "is not installed";
    }
}

bool ProjectSession::canEditWithAra(const std::vector<juce::ValueTree>& identities, const juce::String& plugin) const
{
    if (!edit || isRecording()) return false;
    const auto plugins = araPlugins();
    if (std::none_of(plugins.begin(), plugins.end(), [&](const auto& p) { return p.id == plugin; })) return false;
    return std::any_of(identities.begin(), identities.end(), [&](const juce::ValueTree& identity)
    {
        auto* wave = findAudioPart(identity);
        return wave && !mediaMissing(wave->state[te::IDs::source].toString()) && !(wave->isUsingARA() && pluginId(*wave) == plugin);
    });
}
bool ProjectSession::araEditSwitchesPlugin(const std::vector<juce::ValueTree>& identities, const juce::String& plugin) const
{
    return std::any_of(identities.begin(), identities.end(), [&](const juce::ValueTree& identity)
    {
        auto* wave = findAudioPart(identity);
        return wave && inAra(*wave) && pluginId(*wave) != plugin;
    });
}

std::optional<juce::PluginDescription> ProjectSession::araDescription(const juce::String& plugin) const
{
    for (const auto& candidate : engine->getPluginManager().getARACompatiblePlugDescriptions())
        if (candidate.pluginFormatName == "VST3" && candidate.createIdentifierString() == plugin) return candidate;
    return std::nullopt;
}

juce::Result ProjectSession::editWithAra(const std::vector<juce::ValueTree>& identities, const juce::String& plugin)
{
    if (const auto refused = refuseAudioTakes(identities); refused.failed()) return refused; // D76
    if (!canEditWithAra(identities, plugin)) return juce::Result::fail("Select an audio part to edit with an ARA plugin.");
    const auto description = araDescription(plugin).value_or(juce::PluginDescription());
    std::vector<te::WaveAudioClip*> waves;
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity); wave && !mediaMissing(originalReferenceOf(*wave))
                                                  && !(wave->isUsingARA() && pluginId(*wave) == plugin))
            waves.push_back(wave);
    const AraGraphRelease release(*this); // a part switching plugin loses its first proxy here
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Edit with " + description.name);
    if (auto entered = enterAra(waves, description); entered.failed()) return entered;
    // D123: an explicit choice gives the part its own plugin, even on a track with an ARA slot.
    for (auto* wave : waves)
    {
        wave->state.removeProperty(trackAra::follows, &history);
        wave->state.removeProperty(trackAra::excluded, &history);
    }
    modified = true;
    return juce::Result::ok();
}

// The parts enter the plugin inside the caller's transaction, with the playback graph released. A part of another
// plugin leaves it first; a rendered part of this plugin returns to its original file and edits. When the plugin
// cannot open a part the whole transaction is undone.
juce::Result ProjectSession::enterAra(const std::vector<te::WaveAudioClip*>& waves, const juce::PluginDescription& description)
{
    auto& history = edit->getUndoManager();
    const auto plugin = description.createIdentifierString();
    for (auto* wave : waves)
    {
        // A part of another plugin leaves it first; its edits there stay in the part's state for undo.
        if (inAra(*wave)) leaveAra(*wave, false);
        if (rendered(*wave) && pluginId(*wave) == plugin)
        {
            // Back from a render: the original file and what the part played of it, through whatever was done
            // to the rendered part since (trim, slip, stretch); the plugin's edits come back from the archive.
            if (wave->getIsReversed())
            {
                history.undoCurrentTransactionOnly();
                reconcileAra();
                return juce::Result::fail("Reverse " + wave->getName() + " back before returning to " + description.name + ".");
            }
            const auto reference = wave->state[renderedSourceId].toString();
            if (mediaMissing(reference))
            {
                history.undoCurrentTransactionOnly();
                reconcileAra();
                return juce::Result::fail("The original file of " + wave->getName() + " is missing; relink it first.");
            }
            const double since = stretchRatioOf(*wave); // the stretch applied after the render
            const double speed = static_cast<double>(wave->state[renderedSpeedId]) / since;
            const auto position = wave->getPosition();
            const auto offset = te::TimeDuration::fromSeconds(static_cast<double>(wave->state[renderedOffsetId]) * since) + position.getOffset();
            const bool wasReversed = wave->state[renderedReversedId];
            wave->state.setProperty(te::IDs::source, reference, &history);
            forgetCopy(*wave);
            wave->sourceMediaChanged();
            wave->setIsReversed(wasReversed);
            setStretchRatio(*wave, 1.0 / speed, &history);
            wave->setPosition({ position.time, offset });
            for (const auto& id : renderedIds) wave->state.removeProperty(id, &history);
            wave->setUsesProxy(false);
            wave->araPluginDescription = description;
            wave->setTimeStretchMode(te::TimeStretcher::ara);
            applyStretchSpeed(*wave, &history);
        }
        else prepareAraEntry(*wave, description);
        if (const auto copied = ensureAraRateCopy(*wave); copied.failed())
        {
            history.undoCurrentTransactionOnly();
            quarantine->settle();
            reconcileAra();
            return juce::Result::fail(wave->getName() + ": " + copied.getErrorMessage());
        }
        if (!wave->setupARA(true))
        {
            history.undoCurrentTransactionOnly();
            quarantine->settle();
            reconcileAra();
            return juce::Result::fail(description.name + " could not open " + wave->getName() + ".");
        }
    }
    quarantine->settle(); // D88: the load guard's marker goes once the instances exist
    return juce::Result::ok();
}

// A plain part (or one discarding a render) takes the plugin, in the open transaction; it is not set up here.
void ProjectSession::prepareAraEntry(te::WaveAudioClip& wave, const juce::PluginDescription& description)
{
    auto& history = edit->getUndoManager();
    // Edits discarded by an earlier Remove ARA (or made in another plugin) never come back on entering.
    for (const auto& id : archiveIds) wave.state.removeProperty(id, &history);
    for (const auto& id : { te::IDs::araSourceID, te::IDs::araModID, araSource::rateId }) wave.state.removeProperty(id, &history);
    // D75: a plain part playing a prepared copy enters with its original file; its stretch moves to
    // Tracktion's speed for the plugin, its warp markers wait unplayed until it leaves ARA.
    if (const auto original = originalReferenceOf(wave); original != wave.state[te::IDs::source].toString())
    {
        const auto position = wave.getPosition();
        wave.state.setProperty(te::IDs::source, original, &history);
        wave.sourceMediaChanged();
        wave.setPosition(position);
    }
    forgetCopy(wave);
    for (const auto& id : renderedIds) wave.state.removeProperty(id, &history);
    wave.setUsesProxy(false); // before the mode: an ARA clip with proxies on queues a stretch job that cannot run
    wave.araPluginDescription = description;
    wave.setTimeStretchMode(te::TimeStretcher::ara);
    applyStretchSpeed(wave, &history); // D75: the plugin stretches at Tracktion's speed, set before it opens
}

void ProjectSession::leaveAra(te::WaveAudioClip& wave, bool keepPlugin)
{
    auto* history = &edit->getUndoManager();
    wave.tearDownARA(); // keeps the plugin's edits in the part's state, so undo (or a return from a render) brings them back
    wave.state.removeProperty(dormantId, history);
    wave.setTimeStretchMode(static_cast<te::TimeStretcher::Mode>(plainMode()));
    if (!keepPlugin) wave.araPluginDescription.resetToDefault();
    wave.setUsesProxy(true);
    applyStretchSpeed(wave, history); // D75: a plain part plays its prepared copy at speed 1
}

bool ProjectSession::canRemoveAra(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit || isRecording()) return false;
    return std::any_of(identities.begin(), identities.end(), [this](const juce::ValueTree& identity)
    {
        const auto* wave = findAudioPart(identity);
        return wave && (inAra(*wave) || rendered(*wave));
    });
}
juce::Result ProjectSession::removeAra(const std::vector<juce::ValueTree>& identities)
{
    if (!canRemoveAra(identities)) return juce::Result::fail("No selected part is in ARA.");
    const AraGraphRelease release(*this);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Remove ARA");
    for (const auto& identity : identities)
    {
        auto* wave = findAudioPart(identity);
        if (!wave) continue;
        if (rendered(*wave))
        {
            // A rendered part stays on its rendered file; only the way back to the plugin's edits goes.
            for (const auto& id : renderedIds) wave->state.removeProperty(id, &history);
            for (const auto& id : archiveIds) wave->state.removeProperty(id, &history);
            wave->araPluginDescription.resetToDefault();
        }
        else if (inAra(*wave))
        {
            leaveAra(*wave, false);
            prepareStretched(*wave);
        }
        else continue;
        // D123: on a track with an ARA slot the part stays out of it until Follow track ARA.
        wave->state.removeProperty(trackAra::follows, &history);
        if (slotOf(*wave).isNotEmpty()) wave->state.setProperty(trackAra::excluded, true, &history);
    }
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::canRenderAra(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit || isRecording()) return false;
    return std::any_of(identities.begin(), identities.end(), [this](const juce::ValueTree& identity)
    {
        const auto* wave = findAudioPart(identity);
        return wave && wave->isUsingARA() && !mediaMissing(wave->state[te::IDs::source].toString());
    });
}

// The plugin's output for the part alone, with no gain, fade, track or master stage: the part is copied with
// its ARA edits into a scratch Edit and rendered there, so nothing in the project changes while it renders.
juce::Result ProjectSession::renderAraPart(te::WaveAudioClip& wave, const juce::File& target)
{
    if (!setUpAra(wave)) return juce::Result::fail(wave.araPluginDescription.get().name + " is not available.");
    const auto info = te::AudioFile(*engine, projectPackage::resolve(mediaRoot(), wave.state[te::IDs::source].toString())).getInfo();
    if (info.sampleRate <= 0 || info.numChannels <= 0) return juce::Result::fail("Could not read the part's audio file.");
    auto state = araCopyState(wave);
    const auto length = wave.getPosition().getLength();
    state.setProperty(te::IDs::start, 0.0, nullptr);
    state.setProperty(te::IDs::gain, 0.0, nullptr);
    state.setProperty(te::IDs::mute, false, nullptr);
    state.setProperty(te::IDs::fadeIn, 0.0, nullptr);
    state.setProperty(te::IDs::fadeOut, 0.0, nullptr);
    state.setProperty(te::IDs::autoCrossfade, false, nullptr);

    auto scratch = te::Edit::createSingleTrackEdit(*engine, te::Edit::forRendering);
    scratch->filePathResolver = [root = mediaRoot()](const juce::String& stored) { return projectPackage::resolve(root, stored); };
    auto tracks = te::getAudioTracks(*scratch);
    auto* copy = tracks.isEmpty() ? nullptr : dynamic_cast<te::WaveAudioClip*>(te::insertClipWithState(*tracks[0], state));
    if (copy == nullptr || !copy->setupARA(true))
    {
        quarantine->settle();
        return juce::Result::fail("Could not prepare " + wave.getName() + " for rendering.");
    }
    quarantine->settle();
    te::Renderer::Parameters parameters(*scratch);
    parameters.destFile = target;
    parameters.time = { te::TimePosition(), te::TimePosition() + length };
    parameters.audioFormat = engine->getAudioFileFormatManager().getWavFormat();
    parameters.sampleRateForAudio = info.sampleRate;
    parameters.bitDepth = 32; // float: a note raised in the plugin may pass full scale
    parameters.mustRenderInMono = info.numChannels == 1;
    parameters.usePlugins = false;
    parameters.useMasterPlugins = false;
    // The anti-click fades belong to the part, which keeps them; the rendered file has none.
    const auto antiClick = audioFades::antiClick.exchange(false);
    bool finished = false, succeeded = false;
    juce::String error;
    auto render = te::EditRenderer::render(std::move(parameters), [&](auto result)
    {
        succeeded = result.has_value();
        if (!succeeded) error = juce::String(result.error());
        finished = true;
    });
    const bool inTime = pumpUntil([&] { return finished; }, 600.0);
    render.reset();
    scratch.reset();
    if (antiClick) { audioFades::antiClick.store(true); edit->restartPlayback(); }
    if (!inTime || !succeeded || !target.existsAsFile())
    {
        target.deleteFile();
        return juce::Result::fail("Could not render " + wave.getName() + (error.isNotEmpty() ? ": " + error : juce::String(".")));
    }
    return juce::Result::ok();
}

juce::Result ProjectSession::renderAra(const std::vector<juce::ValueTree>& identities)
{
    if (!canRenderAra(identities)) return juce::Result::fail("No selected part can be rendered through its ARA plugin.");
    stop();
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    struct Done { te::WaveAudioClip::Ptr wave; juce::String reference; };
    std::vector<Done> done;
    juce::StringArray taken;
    for (const auto& identity : identities)
    {
        auto* wave = findAudioPart(identity);
        if (!wave || !wave->isUsingARA() || mediaMissing(wave->state[te::IDs::source].toString())) continue;
        const auto legal = juce::File::createLegalFileName(wave->getName());
        const auto stem = legal.containsChar('.') ? legal.upToLastOccurrenceOf(".", false, false) : legal;
        const auto name = audioMedia::uniqueName(folder, (stem.isNotEmpty() ? stem : juce::String("Part")) + " ARA.wav", taken);
        taken.add(name);
        if (auto result = renderAraPart(*wave, folder.getChildFile(name)); result.failed())
        {
            for (const auto& entry : done) projectPackage::resolve(mediaRoot(), entry.reference).deleteFile();
            return result;
        }
        done.push_back({ wave, projectPackage::reference(name) });
    }
    mediaPresence.clear();
    const AraGraphRelease release(*this);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(done.size() > 1 ? "Render ARA parts to audio" : "Render ARA to audio");
    for (const auto& [wave, reference] : done)
    {
        // The file holds exactly what the part played: stretch and reverse are in it, the part starts at its start.
        const auto position = wave->getPosition();
        // The way back (Edit with the plugin again): what the part played, kept beside the plugin and its edits.
        wave->state.setProperty(renderedSourceId, wave->state[te::IDs::source], &history);
        wave->state.setProperty(renderedSpeedId, wave->getSpeedRatio(), &history);
        wave->state.setProperty(renderedOffsetId, position.getOffset().inSeconds(), &history);
        wave->state.setProperty(renderedReversedId, wave->getIsReversed(), &history);
        wave->state.setProperty(renderedId, true, &history);
        leaveAra(*wave, true);
        wave->setIsReversed(false);
        setStretchRatio(*wave, 1.0, &history);
        wave->state.setProperty(te::IDs::source, reference, &history);
        wave->sourceMediaChanged();
        wave->setPosition({ position.time, te::TimeDuration() });
    }
    modified = true;
    return juce::Result::ok();
}

te::ExternalPlugin* ProjectSession::araEditorPlugin(const juce::ValueTree& identity)
{
    auto* wave = findAudioPart(identity);
    if (!wave || !wave->isUsingARA()) return nullptr;
    auto proxy = wave->getARAProxy();
    if (proxy == nullptr || !proxy->isValid())
    {
        if (!setUpAra(*wave)) return nullptr;
        proxy = wave->getARAProxy();
    }
    return proxy != nullptr ? proxy->getPlugin() : nullptr;
}
juce::String ProjectSession::araPluginIdentifier(const juce::ValueTree& identity) const
{
    auto* wave = findAudioPart(identity);
    return wave != nullptr && inAra(*wave) ? pluginId(*wave) : juce::String();
}
void ProjectSession::showAraSelection(const juce::ValueTree& identity)
{
    if (auto* wave = findAudioPart(identity))
        if (auto proxy = wave->getARAProxy(); proxy != nullptr && proxy->isValid())
            proxy->notifyViewSelection();
}

// Sets the part's ARA proxy up outside any undo step. Tracktion writes the new plugin instance's own state
// through the Edit's undo manager; left there, those writes would be an empty undo step and would end the redo
// history. They are taken back at once, which also gives the redo history back.
double ProjectSession::araTargetRate() const
{
    if (araRateForTests > 0) return araRateForTests;
    // Without an open device the engine plays at no rate of its own: nothing to match.
    auto& devices = engine->getDeviceManager().deviceManager;
    return devices.getCurrentAudioDevice() != nullptr ? devices.getCurrentAudioDevice()->getCurrentSampleRate() : 0.0;
}

juce::Result ProjectSession::ensureAraRateCopy(te::WaveAudioClip& wave)
{
    if (composerAraEditedFile(wave) != juce::File()) // its edits keep the file they were made on
    {
        araRateFailures.erase(wave.itemID.toString());
        return juce::Result::ok();
    }
    // Asked again on purpose: a file that failed before is tried afresh.
    { const std::scoped_lock hold(araRateLock); araRateCopies.erase(wave.getAudioFile().getFile().getFullPathName()); }
    const auto result = makeAraRateCopy(wave.getAudioFile().getFile());
    if (result.failed()) araRateFailures[wave.itemID.toString()] = juce::String(juce::roundToInt(araTargetRate())) + " Hz";
    else araRateFailures.erase(wave.itemID.toString());
    return result;
}

juce::Result ProjectSession::makeAraRateCopy(const juce::File& original)
{
    const auto rate = araTargetRate();
    const auto key = original.getFullPathName();
    const auto remember = [&](const juce::File& file)
    {
        const auto root = mediaRoot().getFullPathName();
        const std::scoped_lock hold(araRateLock);
        araRateCopies[key] = file;
        araRateMemoRate = rate;
        araRateMemoRoot = root;
    };
    remember(original); // a failure, or no need, leaves the file as it is
    if (rate <= 0 || !original.existsAsFile()) return juce::Result::ok();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(original));
    if (!reader || reader->sampleRate <= 0 || reader->numChannels < 1) return juce::Result::ok(); // Tracktion's own reader decides
    if (std::abs(reader->sampleRate - rate) < 0.5) return juce::Result::ok();

    // The copy goes beside an original that is in a project's own Audio folder: while a project opens, mediaRoot() is
    // still the previous one's, and an untitled one's folder is deleted as soon as the opened project takes its place.
    const auto home = original.getParentDirectory();
    const bool inPackage = home.getFileName() == projectPackage::audioFolder && projectPackage::exists(home.getParentDirectory());
    const auto folder = inPackage ? home : mediaRoot().getChildFile(projectPackage::audioFolder);
    const auto rateText = juce::String(juce::roundToInt(rate));
    const auto stem = original.getFileNameWithoutExtension();
    const auto target = folder.getChildFile(araSource::copyName(original, juce::roundToInt(rate)));
    const auto expected = static_cast<juce::int64>(std::llround(static_cast<double>(reader->lengthInSamples) * rate / reader->sampleRate));
    const auto usable = [&](const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormatReader> existing(file.existsAsFile() ? formats.createReaderFor(file) : nullptr);
        return existing && std::abs(existing->sampleRate - rate) < 0.5 && std::abs(existing->lengthInSamples - expected) <= 2
               && file.getLastModificationTime() >= original.getLastModificationTime();
    };
    if (!usable(target))
    {
        if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Audio folder for the copy at " + rateText + " Hz.");
        const auto temporary = folder.getChildFile(stem + " " + rateText + " Hz.part");
        temporary.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream>(temporary);
        if (!stream->openedOk()) return juce::Result::fail("Could not write the copy at " + rateText + " Hz (" + stream->getStatus().getErrorMessage() + ").");
        std::unique_ptr<juce::OutputStream> output = std::move(stream);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor(output, juce::AudioFormatWriterOptions()
            .withSampleRate(rate).withNumChannels(static_cast<int>(reader->numChannels))
            .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (!writer) { temporary.deleteFile(); return juce::Result::fail("Could not write the copy at " + rateText + " Hz."); }
        const int channels = static_cast<int>(reader->numChannels);
        constexpr int block = 1 << 15;
        const double ratio = reader->sampleRate / rate; // source samples per output sample
        // The windowed-sinc interpolator delays by 100 input samples: its first outputs are dropped, and the
        // input runs on in silence past the end, so the copy lines up with the original and has its length.
        const auto skip = static_cast<juce::int64>(std::llround(100.0 / ratio));
        const auto total = expected + skip;
        const int need = static_cast<int>(std::ceil(block * ratio)) + 8;
        std::vector<juce::WindowedSincInterpolator> resamplers(static_cast<size_t>(channels));
        juce::AudioBuffer<float> in(channels, need * 2 + 256), out(channels, block), chunk(channels, need);
        juce::int64 readAt = 0, produced = 0;
        int have = 0, used = 0;
        bool ok = true;
        while (ok && produced < total)
        {
            if (have - used < need)
            {
                for (int c = 0; c < channels; ++c) std::memmove(in.getWritePointer(c), in.getReadPointer(c) + used, sizeof(float) * static_cast<size_t>(have - used));
                have -= used; used = 0;
                const int want = in.getNumSamples() - have;
                const int real = static_cast<int>(std::max<juce::int64>(0, std::min<juce::int64>(want, reader->lengthInSamples - readAt)));
                chunk.setSize(channels, std::max(1, want), false, false, true);
                chunk.clear();
                if (real > 0 && !reader->read(&chunk, 0, real, readAt, true, true)) { ok = false; break; }
                for (int c = 0; c < channels; ++c) std::memcpy(in.getWritePointer(c) + have, chunk.getReadPointer(c), sizeof(float) * static_cast<size_t>(want));
                have += want; readAt += real;
            }
            const auto count = static_cast<int>(std::min<juce::int64>(block, total - produced));
            int consumed = 0;
            for (int c = 0; c < channels; ++c)
                consumed = resamplers[static_cast<size_t>(c)].process(ratio, in.getReadPointer(c) + used, out.getWritePointer(c), count, have - used, 0);
            used += consumed;
            const auto from = static_cast<int>(std::clamp<juce::int64>(skip - produced, 0, count));
            if (count > from) ok = writer->writeFromAudioSampleBuffer(out, from, count - from);
            produced += count;
        }
        ok = ok && writer->flush();
        writer.reset();
        if (!ok) { temporary.deleteFile(); return juce::Result::fail("Could not convert the file to " + rateText + " Hz."); }
        if (!temporary.moveFileTo(target)) { temporary.deleteFile(); return juce::Result::fail("Could not save the copy at " + rateText + " Hz."); }
    }
    remember(target);
    return juce::Result::ok();
}

bool ProjectSession::setUpAra(te::WaveAudioClip& wave)
{
    auto& history = edit->getUndoManager();
    history.beginNewTransaction();
    const bool ready = ensureAraRateCopy(wave).wasOk() && wave.setupARA(true);
    // A proxy that did not open goes here: dropping it later stops playback, which writes to the history.
    if (!ready) wave.tearDownARA();
    history.undoCurrentTransactionOnly();
    quarantine->settle(); // D88: the load guard's marker goes once the instance exists
    return ready;
}
juce::ValueTree ProjectSession::araCopyState(te::WaveAudioClip& wave)
{
    // The copy carries the plugin's edits as an archive Tracktion restores when the copy sets up ARA. The part
    // itself must not keep it: a stale archive would replace newer edits the next time the part sets up ARA.
    if (wave.isUsingARA()) wave.captureARAStateToValueTree();
    auto state = wave.state.createCopy();
    if (wave.isUsingARA()) for (const auto& id : archiveIds) wave.state.removeProperty(id, nullptr);
    return state;
}
bool ProjectSession::captureAraEdits()
{
    // Undo and redo drop a part's ARA proxy without asking the plugin for its edits; the part keeps them here.
    bool any = false;
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave != nullptr && wave->isUsingARA())
            {
                wave->captureARAStateToValueTree();
                any = true;
            }
    return any;
}

void ProjectSession::reconcileAra()
{
    if (!edit) return;
    // D123: watch the edit for parts landing on tracks; those collected so far enter their slot first.
    trackAraWatch.watch(edit->state, &edit->getUndoManager());
    trackAraWatch.onPending = [this] { settleTrackAra(); };
    settleTrackAra();
    juce::StringArray available;
    for (const auto& plugin : araPlugins()) available.add(plugin.id);
    std::optional<AraGraphRelease> release; // only when a live part has to sleep
    // The plugin is gone: the part plays its original file; its description, its edits and the ARA document stay.
    const auto sleep = [this, &release](te::WaveAudioClip& wave)
    {
        if (wave.getARAProxy() != nullptr && !release) release.emplace(*this);
        wave.tearDownARA();
        keepStoredEdits(wave);
        wave.state.setProperty(dormantId, true, nullptr);
        wave.state.setProperty(te::IDs::elastiqueMode, plainMode(), nullptr);
        wave.state.setProperty(te::IDs::proxyAllowed, true, nullptr);
        if (stretched(wave)) prepareStretch(wave);
    };
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
        {
            auto* wave = dynamic_cast<te::WaveAudioClip*>(item);
            if (wave == nullptr) continue;
            const bool named = wave->state.hasProperty(te::IDs::araPluginDescription);
            const bool usable = named && available.contains(pluginId(*wave));
            const bool online = !mediaMissing(wave->state[te::IDs::source].toString());
            if (wave->isUsingARA())
            {
                // D75: an undo can bring a part back into ARA while it still plays the copy prepared outside it (the
                // copy is not history): the plugin reads the original file.
                if (const auto original = originalReferenceOf(*wave); original != wave->state[te::IDs::source].toString())
                {
                    const auto position = wave->getPosition();
                    wave->state.setProperty(te::IDs::source, original, nullptr);
                    wave->sourceMediaChanged();
                    wave->setPosition(position);
                }
                forgetCopy(*wave);
                if (wave->state.getProperty(te::IDs::proxyAllowed, true)) wave->state.setProperty(te::IDs::proxyAllowed, false, nullptr);
                if (usable && !online) // ARA resumes with the file (D05 shows the missing state)
                {
                    if (wave->getARAProxy() == nullptr) keepStoredEdits(*wave);
                    continue;
                }
                bool live = usable;
                if (usable && (wave->getARAProxy() == nullptr || !wave->getARAProxy()->isValid())) live = setUpAra(*wave);
                if (!live) sleep(*wave);
                // An archive captured for undo and not consumed must not outlive this pass.
                else for (const auto& id : archiveIds) wave->state.removeProperty(id, nullptr);
            }
            else if (dormant(*wave))
            {
                if (!named) { wave->state.removeProperty(dormantId, nullptr); continue; }
                keepStoredEdits(*wave);
                if (!usable || !online) continue;
                wave->state.removeProperty(dormantId, nullptr);
                wave->state.setProperty(te::IDs::proxyAllowed, false, nullptr);
                wave->state.setProperty(te::IDs::elastiqueMode, static_cast<int>(te::TimeStretcher::ara), nullptr);
                if (!setUpAra(*wave)) sleep(*wave);
            }
        }
}

// ---- D123: the track's ARA slot ----------------------------------------------------------------------------------

ProjectSession::TrackAra ProjectSession::trackAra(const juce::ValueTree& identity) const
{
    TrackAra result;
    auto* track = edit ? channelOf(identity) : nullptr;
    if (track == nullptr || !trackKind::isAudio(track->state)) return result;
    result.id = track->state[trackAra::plugin].toString();
    result.name = track->state[trackAra::pluginName].toString();
    if (result.id.isNotEmpty())
    {
        const auto plugins = araPlugins();
        if (std::none_of(plugins.begin(), plugins.end(), [&](const auto& p) { return p.id == result.id; }))
            result.problem = quarantine->contains(result.id) ? "is quarantined" : "is not installed";
    }
    for (auto* item : track->getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave != nullptr && inAra(*wave))
            ++(follows(*wave) && result.id.isNotEmpty() && pluginId(*wave) == result.id ? result.followers : result.own);
    return result;
}

std::vector<te::WaveAudioClip*> ProjectSession::trackAraFollowers(const juce::ValueTree& identity) const
{
    std::vector<te::WaveAudioClip*> result;
    auto* track = edit ? channelOf(identity) : nullptr;
    if (track == nullptr) return result;
    const auto slot = track->state[trackAra::plugin].toString();
    for (auto* item : track->getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave != nullptr && follows(*wave) && inAra(*wave) && pluginId(*wave) == slot)
            result.push_back(wave);
    return result;
}

bool ProjectSession::canSetTrackAra(const juce::ValueTree& identity, const juce::String& plugin) const
{
    if (!edit || isRecording()) return false;
    auto* track = channelOf(identity);
    if (track == nullptr || !trackKind::isAudio(track->state) || track->state[trackAra::plugin].toString() == plugin) return false;
    const auto plugins = araPlugins();
    return std::any_of(plugins.begin(), plugins.end(), [&](const auto& p) { return p.id == plugin; });
}
bool ProjectSession::trackAraSwitchesPlugin(const juce::ValueTree& identity, const juce::String& plugin) const
{
    const auto followers = trackAraFollowers(identity);
    return std::any_of(followers.begin(), followers.end(), [&](auto* wave) { return pluginId(*wave) != plugin; });
}

juce::Result ProjectSession::setTrackAra(const juce::ValueTree& identity, const juce::String& plugin)
{
    if (!canSetTrackAra(identity, plugin)) return juce::Result::fail("Choose an available ARA plugin for an audio track.");
    const auto description = araDescription(plugin);
    if (!description) return juce::Result::fail("The ARA plugin is not available.");
    auto* track = channelOf(identity);
    const auto previous = track->state[trackAra::plugin].toString();
    // The followers of the previous plugin switch; plain parts that may enter join them; own plugins stay.
    std::vector<te::WaveAudioClip*> waves;
    for (auto* item : track->getClips())
    {
        auto* wave = dynamic_cast<te::WaveAudioClip*>(item);
        if (wave == nullptr || mediaMissing(originalReferenceOf(*wave))) continue;
        if (inAra(*wave)) { if (follows(*wave) && pluginId(*wave) == previous) waves.push_back(wave); continue; }
        if (!wave->state[trackAra::excluded] && !rendered(*wave) && findAudioHost(wave->state) == nullptr) waves.push_back(wave);
    }
    const AraGraphRelease release(*this);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(previous.isEmpty() ? "Set Track ARA Plugin" : "Change Track ARA Plugin");
    track->state.setProperty(trackAra::plugin, plugin, &history);
    track->state.setProperty(trackAra::pluginName, description->name, &history);
    // Rendered followers of the previous plugin lose their way back to it, as a part switching plugin does.
    for (auto* item : track->getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item); wave != nullptr && rendered(*wave) && follows(*wave))
            wave->state.removeProperty(trackAra::follows, &history);
    if (auto entered = enterAra(waves, *description); entered.failed()) return entered;
    for (auto* wave : waves) wave->state.setProperty(trackAra::follows, true, &history);
    // A part already in this very plugin is not "own" any more: it follows the slot and keeps its edits, so the
    // track and its parts never show the same plugin twice.
    for (auto* item : track->getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item);
            wave != nullptr && inAra(*wave) && !follows(*wave) && !rendered(*wave) && pluginId(*wave) == plugin)
            wave->state.setProperty(trackAra::follows, true, &history);
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::canRemoveTrackAra(const juce::ValueTree& identity) const
{
    return edit && !isRecording() && trackAra(identity).id.isNotEmpty();
}
bool ProjectSession::canRenderTrackAra(const juce::ValueTree& identity) const
{
    if (!edit || isRecording()) return false;
    std::vector<juce::ValueTree> parts;
    for (auto* wave : trackAraFollowers(identity)) parts.push_back(wave->state);
    return canRenderAra(parts);
}
juce::Result ProjectSession::renderTrackAra(const juce::ValueTree& identity)
{
    std::vector<juce::ValueTree> parts;
    for (auto* wave : trackAraFollowers(identity)) parts.push_back(wave->state);
    return renderAra(parts);
}
juce::Result ProjectSession::removeTrackAra(const juce::ValueTree& identity, bool render)
{
    if (!canRemoveTrackAra(identity)) return juce::Result::fail("The track has no ARA plugin.");
    auto* track = channelOf(identity);
    auto& history = edit->getUndoManager();
    const bool any = !trackAraFollowers(identity).empty();
    if (render && any)
    {
        // Never a silent Remove in place of a Render: a plugin that cannot render keeps the slot as it is.
        if (!canRenderTrackAra(identity)) return juce::Result::fail(trackAra(identity).name + " cannot render the track's parts now.");
        // The render is its own transaction; emptying the slot joins it, so one undo restores both.
        if (auto result = renderTrackAra(identity); result.failed()) return result;
    }
    else
    {
        const AraGraphRelease release(*this);
        history.beginNewTransaction("Remove Track ARA");
        for (auto* wave : trackAraFollowers(identity))
        {
            leaveAra(*wave, false);
            prepareStretched(*wave);
        }
    }
    for (auto* item : track->getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(item))
        {
            wave->state.removeProperty(trackAra::excluded, &history);
            if (!wave->isUsingARA() && !dormant(*wave)) wave->state.removeProperty(trackAra::follows, &history);
        }
    track->state.removeProperty(trackAra::plugin, &history);
    track->state.removeProperty(trackAra::pluginName, &history);
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::canFollowTrackAra(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit || isRecording()) return false;
    const auto plugins = araPlugins();
    return std::any_of(identities.begin(), identities.end(), [&](const juce::ValueTree& identity)
    {
        auto* wave = findAudioPart(identity);
        if (wave == nullptr || findAudioHost(identity) != nullptr || mediaMissing(originalReferenceOf(*wave))) return false;
        const auto slot = slotOf(*wave);
        if (slot.isEmpty() || std::none_of(plugins.begin(), plugins.end(), [&](const auto& p) { return p.id == slot; })) return false;
        return !(follows(*wave) && inAra(*wave) && pluginId(*wave) == slot);
    });
}
bool ProjectSession::followTrackAraDiscards(const std::vector<juce::ValueTree>& identities) const
{
    return std::any_of(identities.begin(), identities.end(), [&](const juce::ValueTree& identity)
    {
        auto* wave = findAudioPart(identity);
        return wave != nullptr && inAra(*wave) && !follows(*wave) && slotOf(*wave).isNotEmpty();
    });
}
juce::Result ProjectSession::followTrackAra(const std::vector<juce::ValueTree>& identities)
{
    if (!canFollowTrackAra(identities)) return juce::Result::fail("Select parts on a track with an ARA plugin.");
    // Grouped by the plugin of each part's track: parts of several tracks may follow different plugins.
    std::map<juce::String, std::vector<te::WaveAudioClip*>> byPlugin;
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity); wave && canFollowTrackAra({ identity }))
            byPlugin[slotOf(*wave)].push_back(wave);
    const AraGraphRelease release(*this);
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Follow Track ARA");
    for (const auto& [plugin, waves] : byPlugin)
    {
        const auto description = araDescription(plugin);
        if (!description) { history.undoCurrentTransactionOnly(); return juce::Result::fail("The track's ARA plugin is not available."); }
        // A part already in this plugin (its own instance) only starts following; the rest enter.
        std::vector<te::WaveAudioClip*> entering;
        for (auto* wave : waves) if (!(inAra(*wave) && pluginId(*wave) == plugin)) entering.push_back(wave);
        if (auto entered = enterAra(entering, *description); entered.failed()) return entered;
        for (auto* wave : waves)
        {
            wave->state.setProperty(trackAra::follows, true, &history);
            wave->state.removeProperty(trackAra::excluded, &history);
        }
    }
    modified = true;
    return juce::Result::ok();
}

// Parts that landed on a track: a follower keeps following only a slot of its own plugin (else the plugin becomes
// its own); a part with its own plugin follows a slot of that plugin; a plain part enters the slot. The writes join
// the transaction that added the parts. A part whose plugin cannot open stays dormant (reconcileAra), so a failure
// never undoes the edit that added it.
void ProjectSession::settleTrackAra()
{
    auto pending = trackAraWatch.take();
    if (!edit || pending.empty() || isRecording()) return;
    auto& history = edit->getUndoManager();
    // After an undo a write would end the redo history; parts restored by undo are as they were anyway.
    if (history.isPerformingUndoRedo() || history.canRedo()) return;
    std::vector<std::pair<te::WaveAudioClip*, juce::PluginDescription>> entering;
    bool changed = false;
    for (const auto& state : pending)
    {
        auto* wave = state.getParent().isValid() ? findAudioPart(state) : nullptr;
        if (wave == nullptr) continue;
        const auto slot = slotOf(*wave);
        if (inAra(*wave))
        {
            const bool same = slot.isNotEmpty() && pluginId(*wave) == slot;
            if (follows(*wave) != same)
            {
                if (same) wave->state.setProperty(trackAra::follows, true, &history);
                else wave->state.removeProperty(trackAra::follows, &history);
                changed = true;
            }
            continue;
        }
        if (slot.isEmpty() || wave->state[trackAra::excluded] || rendered(*wave) || findAudioHost(state) != nullptr
            || mediaMissing(originalReferenceOf(*wave)))
            continue;
        if (const auto description = araDescription(slot)) entering.push_back({ wave, *description });
    }
    bool failed = false;
    if (!entering.empty())
    {
        const AraGraphRelease release(*this);
        for (auto& [wave, description] : entering)
        {
            prepareAraEntry(*wave, description);
            wave->state.setProperty(trackAra::follows, true, &history);
        }
        // Live outside any undo step, after every write of the edit.
        for (auto& [wave, description] : entering) failed |= !setUpAra(*wave);
        changed = true;
    }
    if (changed) modified = true;
    if (failed) reconcileAra(); // a part whose plugin did not open plays its original file, dormant
}
}

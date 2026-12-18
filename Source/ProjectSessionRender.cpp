#include "RenderSourceEnd.h"
#include "ProjectSession.h"
#include "RenderSupport.h"
#include "PluginQuarantine.h"
#include <future>

// D80 render: mixdown and stems. Each file is one Tracktion render job (RenderSpecification → createRenderJob)
// in the live Edit, in 32-bit float, into a temporary folder; once every file of a range exists, the set is
// measured (Tracktion's LoudnessMeter), given its gains and encoded into the chosen format (renderExport::finish).
// Monitor FX is the device's global output processor and is never part of an offline graph. While a job renders,
// solo is off everywhere, an explicitly chosen muted source is unmuted, and a stem's channels go straight to the
// device so the stem is their output alone (pre-master, before any bus they feed). These writes have no undo and
// are put back after each job; the document's modified state is kept. Message thread only.
namespace composer
{
namespace te = tracktion;
using renderSupport::pumpUntil;
using renderSupport::StateRestore;

namespace
{
const juce::Identifier presetsId { "composerRenderPresets" }, presetId { "RENDERPRESET" }, lastId { "LASTRENDER" }, nameId { "name" };
constexpr const char* folderPrefix = "folder:";
constexpr const char* lameKey = "renderLamePath";

juce::String uniqueFileName(const juce::File& folder, const juce::String& stem, const juce::String& extension,
                            juce::StringArray& taken, bool keepBoth)
{
    auto candidate = stem;
    for (int n = 2;; ++n)
    {
        const auto name = candidate + extension;
        const bool usedHere = taken.contains(name, true);
        const bool exists = keepBoth && folder.getChildFile(name).exists();
        if (!usedHere && !exists) { taken.add(name); return name; }
        candidate = stem + " " + juce::String(n);
    }
}

// The hosted plugins of a track, racks included.
void forEachHosted(te::AudioTrack& track, const std::function<void(te::ExternalPlugin&)>& f)
{
    const std::function<void(te::Plugin&)> visit = [&](te::Plugin& plugin)
    {
        if (auto* rack = dynamic_cast<te::RackInstance*>(&plugin); rack != nullptr && rack->type != nullptr)
            for (auto* inner : rack->type->getPlugins()) visit(*inner);
        if (auto* external = dynamic_cast<te::ExternalPlugin*>(&plugin)) f(*external);
    };
    for (auto* plugin : track.pluginList) visit(*plugin);
}

// F17: hosted plugins a file should be heard through but that have no instance: not installed, failed to load or
// quarantined. Frozen and disabled tracks unload theirs on purpose (processing off) and are not listed.
void addUnavailablePlugins(te::AudioTrack& track, const PluginQuarantine* quarantine, juce::StringArray& into)
{
    forEachHosted(track, [&](te::ExternalPlugin& external)
    {
        if (!external.isProcessingEnabled() || external.getAudioPluginInstance() != nullptr || external.isInitialisingAsync()) return;
        const bool held = quarantine != nullptr && quarantine->contains(external.getIdentifierString());
        into.addIfNotAlreadyThere(track.getName() + ": " + external.getName() + (held ? " (quarantined)" : " (not loaded)"));
    });
}
}

std::vector<ProjectSession::RenderSource> ProjectSession::renderSources() const
{
    std::vector<RenderSource> result;
    if (!edit) return result;
    const auto all = folders();
    const auto folderById = [&](const juce::String& id) -> const FolderInfo* {
        for (const auto& f : all) if (f.id == id) return &f;
        return nullptr;
    };
    // The chain of folders enclosing a folder, root first.
    const auto chainOf = [&](juce::String id) {
        juce::StringArray chain;
        for (int guard = 0; id.isNotEmpty() && guard < 64; ++guard)
        {
            const auto* f = folderById(id);
            if (f == nullptr) break;
            chain.insert(0, id);
            id = f->parent;
        }
        return chain;
    };
    juce::StringArray emitted;
    int index = 0;
    for (auto* track : channelTracks(*edit))
    {
        ++index;
        const auto kindOfRole = role(track->state);
        if (kindOfRole == TrackRole::master) continue;
        if (trackDisabled(track->state)) continue; // D83: not offered as a stem (a disabled folder's rows go with it)
        // A bus folder's bus is that folder's row: its depth is the folder's.
        juce::String ownFolder;
        for (const auto& f : all) if (f.hasBus() && f.bus == track->state) ownFolder = f.id;
        auto chain = chainOf(ownFolder.isNotEmpty() ? folderById(ownFolder)->parent : trackFolder(track->state));
        for (int depth = 0; depth < chain.size(); ++depth)
        {
            const auto* f = folderById(chain[depth]);
            if (f == nullptr || f->hasBus() || emitted.contains(f->id)) continue;
            emitted.add(f->id);
            RenderSource folderRow;
            folderRow.id = folderPrefix + f->id;
            folderRow.name = f->name;
            folderRow.parent = depth > 0 ? chain[depth - 1] : juce::String();
            folderRow.kind = RenderSource::Kind::folder;
            folderRow.depth = depth;
            folderRow.colour = f->colour;
            folderRow.members = static_cast<int>(folderTracksDeep(f->id).size());
            result.push_back(folderRow);
        }
        RenderSource source;
        source.id = track->itemID.toString();
        source.name = trackName(track->state);
        source.kind = kindOfRole == TrackRole::bus ? RenderSource::Kind::bus
                    : kindOfRole == TrackRole::fx ? RenderSource::Kind::fx : RenderSource::Kind::track;
        source.depth = chain.size();
        for (int i = chain.size(); --i >= 0;)
            if (const auto* f = folderById(chain[i]); f != nullptr && !f->hasBus()) { source.parent = f->id; break; }
        source.index = index;
        source.muted = track->isMuted(false);
        source.colour = trackColour(track->state);
        if (ownFolder.isNotEmpty()) source.members = static_cast<int>(folderTracksDeep(ownFolder).size());
        else if (source.kind == RenderSource::Kind::bus) source.members = static_cast<int>(track->getInputTracks().size());
        result.push_back(source);
    }
    return result;
}

std::vector<ProjectSession::RenderRange> ProjectSession::renderRanges(renderExport::RangeKind kind) const
{
    std::vector<RenderRange> result;
    if (!edit) return result;
    const auto add = [&](const juce::String& name, double startBeat, double endBeat) {
        const auto start = secondsAtBeat(startBeat), end = secondsAtBeat(endBeat);
        if (end > start + 1.0e-6) result.push_back({ name, start, end });
    };
    using K = renderExport::RangeKind;
    if (kind == K::project) { const auto r = projectRange(); add("Project", r.start, r.end); }
    else if (kind == K::loop) { const auto r = loopLocators().value_or(automaticLoop()); add("Loop", r.start, r.end); }
    else if (kind == K::selection)
    {
        // The arrangement has no time selection of its own: the selected parts, first start to last end (as D90
        // sets locators from a selection).
        const auto selected = selectedArrangementParts();
        double from = std::numeric_limits<double>::max(), to = 0;
        for (const auto& part : parts())
            if (std::find(selected.begin(), selected.end(), part.identity) != selected.end())
            {
                from = std::min(from, part.start);
                to = std::max(to, part.start + part.length);
            }
        if (to > 0) add("Selection", from, to);
    }
    else
        for (const auto& m : marker::sorted(markers()))
            if (m.range) add(m.name.isNotEmpty() ? m.name : "Marker " + juce::String(m.id), m.start, m.end);
    return result;
}

juce::File ProjectSession::renderFolder(const renderExport::Settings& settings) const
{
    if (settings.folder.isNotEmpty() && juce::File::isAbsolutePath(settings.folder)) return juce::File(settings.folder);
    if (documentFile != juce::File()) return documentFile.getParentDirectory().getChildFile("Renders");
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile("Clef Renders");
}

std::vector<ProjectSession::RenderFile> ProjectSession::renderPlan(const renderExport::Settings& settings, bool keepBoth) const
{
    std::vector<RenderFile> plan;
    if (!edit) return plan;
    const auto folder = renderFolder(settings);
    const auto project = documentFile != juce::File() ? documentFile.getFileNameWithoutExtension() : juce::String("Untitled");
    const auto sources = renderSources();
    const auto when = juce::Time::getCurrentTime();
    juce::StringArray taken;
    for (const auto& range : renderRanges(settings.range))
    {
        const auto add = [&](const juce::String& name, const juce::String& id, int index) {
            RenderFile file;
            file.range = range.name;
            file.source = name;
            file.sourceId = id;
            file.index = index;
            file.start = range.start;
            file.end = range.end;
            const auto stem = renderExport::expand(settings.pattern, { project, range.name, name, index, when });
            file.file = folder.getChildFile(uniqueFileName(folder, stem, renderExport::extension(settings.format), taken, keepBoth));
            plan.push_back(file);
        };
        if (settings.mix) add("Mix", {}, 0);
        for (const auto& source : sources)
            if (settings.sources.contains(source.id)) add(source.name, source.id, source.index);
    }
    return plan;
}

juce::Result ProjectSession::render(const renderExport::Settings& settings, const std::vector<RenderFile>& plan, const juce::File& lame,
                                    const std::function<bool(const RenderProgress&)>& progress, RenderOutcome& outcome)
{
    outcome = {};
    if (!edit) return juce::Result::fail("No project.");
    if (plan.empty()) return juce::Result::fail("Nothing to render: choose a source and a range.");
    if (isRecording()) return juce::Result::fail("Stop recording before rendering.");
    if (!renderExport::bitDepthAllowed(settings.format, settings.bitDepth))
        return juce::Result::fail("Unsupported bit depth for " + renderExport::formatName(settings.format) + ".");
    if (settings.format == renderExport::Format::mp3 && !lame.existsAsFile()) return juce::Result::fail("MP3 needs the LAME encoder.");
    stop();
    const auto startedMs = juce::Time::getMillisecondCounterHiRes();
    const bool wasClean = !isModified();
    RenderProgress report;
    report.files = static_cast<int>(plan.size());
    const auto tell = [&] { return !progress || progress(report); };

    // D77 gain curves reach their stages, and every stretched, warped or reversed part has its prepared audio
    // (D71: a part plays silent until it does).
    syncGainStages();
    report.preparing = true;
    report.name = "Preparing audio";
    bool stopped = false;
    const auto ready = [this] {
        // F17: a plugin still creating its instance (AU instances can be created asynchronously) is waited for.
        bool loading = false;
        for (auto* track : channelTracks(*edit))
            forEachHosted(*track, [&](te::ExternalPlugin& external) { loading = loading || external.isInitialisingAsync(); });
        if (loading) return false;
        for (const auto& part : parts())
            if (part.audio)
                if (const auto view = audioPart(part.identity); view && (view->preparing || view->warpPending)) return false;
        return true;
    };
    if (!pumpUntil([&] { if (!tell()) { stopped = true; return true; } return ready(); }, 600.0))
        return juce::Result::fail("Some audio could not be prepared in time.");
    if (stopped) return juce::Result::fail("Render cancelled.");
    report.preparing = false;

    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ComposerRender-" + juce::Uuid().toString());
    if (!temp.createDirectory()) return juce::Result::fail("Could not create a temporary folder.");
    const auto folder = renderFolder(settings);
    if (!folder.createDirectory()) { temp.deleteRecursively(); return juce::Result::fail("Could not create " + folder.getFullPathName() + "."); }

    // The graph's plugin-state writes are taken back once the renders are done (RenderWrites).
    renderSupport::RenderWrites renderWrites(*edit);
    const auto rate = settings.sampleRate > 0 ? settings.sampleRate : engineSampleRate();
    const auto sources = renderSources();
    const auto device = te::DeviceManager::getDefaultAudioOutDeviceName(false);
    settleTrackOutputs();

    // The channels a source renders: a track, a bus or FX return itself; a visual folder's channels.
    const auto channelsOf = [&](const juce::String& id) {
        juce::Array<te::AudioTrack*> tracks;
        if (id.startsWith(folderPrefix))
        {
            for (const auto& member : folderTracksDeep(id.fromFirstOccurrenceOf(folderPrefix, false, false)))
                for (auto* track : channelTracks(*edit))
                    if (track->state == member) tracks.add(track);
        }
        else
            for (auto* track : channelTracks(*edit))
                if (track->itemID.toString() == id) tracks.add(track);
        return tracks;
    };

    juce::Result result = juce::Result::ok();
    constexpr float renderShare = 0.85f; // of the total bar; measuring and encoding take the rest
    size_t first = 0;
    juce::uint32 seed = 0x0d80;
    juce::StringArray unavailable;
    while (first < plan.size() && result.wasOk())
    {
        // One range: its files render, then are measured and finished together (a common gain spans the set).
        auto last = first;
        while (last < plan.size() && plan[last].range == plan[first].range && plan[last].start == plan[first].start) ++last;
        std::vector<juce::File> floats;
        for (auto i = first; i < last && result.wasOk(); ++i)
        {
            const auto& job = plan[i];
            report.file = static_cast<int>(i);
            report.fileProgress = 0;
            report.name = job.file.getFileName();
            if (!tell()) { result = juce::Result::fail("Render cancelled."); break; }
            const auto floatFile = temp.getChildFile(juce::String(static_cast<int>(i)) + ".wav");
            const auto channels = job.sourceId.isEmpty() ? juce::Array<te::AudioTrack*>() : channelsOf(job.sourceId);
            if (job.sourceId.isNotEmpty() && channels.isEmpty()) { outcome.warnings.add(job.source + " is no longer in the project."); continue; }

            {
                // The tracks this file is heard through: every unmuted channel for the mix, else the source's
                // channels and what feeds them.
                juce::Array<te::AudioTrack*> heard;
                if (job.sourceId.isEmpty())
                {
                    for (auto* track : channelTracks(*edit)) if (!track->isMuted(true)) heard.add(track);
                }
                else
                    heard = channels;
                for (int k = 0; k < heard.size(); ++k)
                    for (auto* input : heard[k]->getInputTracks())
                        if (auto* audio = dynamic_cast<te::AudioTrack*>(input); audio != nullptr && !input->isMuted(false)) heard.addIfNotAlreadyThere(audio);
                for (auto* track : heard) addUnavailablePlugins(*track, quarantine.get(), unavailable);
            }

            te::RenderSpecification spec;
            for (auto* track : channels) spec.tracks.add(track->itemID);
            spec.includeSourceTracks = true;
            spec.time = te::TimeRange(te::TimePosition::fromSeconds(job.start), te::TimePosition::fromSeconds(job.end + juce::jlimit(0.0, renderExport::maximumTail, settings.tailSeconds)));
            spec.includeTails = false;
            spec.destination = floatFile;
            spec.format = te::RenderFormat::wav;
            spec.sampleRate = rate;
            spec.bitDepth = 32;
            spec.channelLayout = "stereo";
            spec.realTime = settings.realTime;
            spec.useMasterPlugins = job.sourceId.isEmpty();
            auto planned = te::createRenderJob(*edit, spec);
            if (!planned) { result = juce::Result::fail("Could not prepare " + job.source + "."); break; }
            planned->params.checkNodesForAudio = false; // a silent stem renders a silent file

            bool succeeded = false;
            juce::String error;
            {
                const AraGraphRelease release(*this);
                const composer::renderSourceEnd::Scope sourceEnd(job.end); // F12: only the tail of what is in the range
                StateRestore restore;
                for (auto* track : channelTracks(*edit))
                {
                    if (track->state.getProperty(te::IDs::solo)) restore.set(track->state, te::IDs::solo, false);
                    if (track->state.getProperty(te::IDs::soloIsolate)) restore.set(track->state, te::IDs::soloIsolate, false);
                }
                for (auto* track : channels)
                {
                    // Chosen explicitly: heard even when muted, and on its own (not through a bus or the master).
                    restore.set(track->state, te::IDs::mute, false);
                    restore.set(track->state.getChildWithName(te::IDs::OUTPUTDEVICES).getChildWithName(te::IDs::DEVICE), te::IDs::name, device);
                }
                edit->dispatchPendingUpdatesSynchronously();
                const te::ScopedTrackMuter muter(*edit, planned->tracksToMute);
                edit->dispatchPendingUpdatesSynchronously();
                std::atomic<bool> finished { false }, ok { false };
                auto handle = te::EditRenderer::render(planned->params, [&](auto outcomeOfRender)
                {
                    ok = outcomeOfRender.has_value();
                    if (!outcomeOfRender.has_value()) error = juce::String(outcomeOfRender.error());
                    finished = true;
                });
                bool cancelled = false;
                const bool inTime = pumpUntil([&]
                {
                    report.fileProgress = handle != nullptr ? handle->getProgress() : 0.0f;
                    report.total = renderShare * (static_cast<float>(i) + report.fileProgress) / static_cast<float>(plan.size());
                    if (!cancelled && !tell()) { cancelled = true; if (handle) handle->cancel(); }
                    return finished.load();
                }, 7200.0);
                handle.reset();
                succeeded = !cancelled && inTime && ok && floatFile.existsAsFile();
                if (cancelled) result = juce::Result::fail("Render cancelled.");
                else if (!succeeded) result = juce::Result::fail("Could not render " + job.source + (error.isNotEmpty() ? ": " + error : juce::String(".")));
            }
            edit->dispatchPendingUpdatesSynchronously();
            if (succeeded) floats.push_back(floatFile);
            else floatFile.deleteFile();
        }
        if (result.failed()) break;

        // The set's gains, then each file in its format. The mix is the common gain's reference when it is in the set.
        // Measuring and encoding read and write files only: they run off the message thread, which keeps the card
        // moving (a set of long stems takes seconds), one file at a time.
        std::vector<renderExport::Measure> measures;
        std::vector<size_t> jobs;
        int reference = -1;
        for (auto i = first; i < last; ++i)
            if (temp.getChildFile(juce::String(static_cast<int>(i)) + ".wav").existsAsFile())
            {
                if (plan[i].sourceId.isEmpty()) reference = static_cast<int>(jobs.size());
                jobs.push_back(i);
            }
        report.finishing = true;
        const auto step = [&](size_t k, float within) {
            report.file = static_cast<int>(jobs[k]);
            report.name = plan[jobs[k]].file.getFileName();
            report.fileProgress = within;
            const auto done = static_cast<float>(first) + (static_cast<float>(k) + within) * static_cast<float>(last - first) / static_cast<float>(jobs.size());
            report.total = renderShare + (1.0f - renderShare) * done / static_cast<float>(plan.size());
            return tell();
        };
        std::atomic<bool> cancelFinishing { false };
        const auto offThread = [&](std::function<void()> work) {
            auto running = std::async(std::launch::async, std::move(work));
            pumpUntil([&] {
                if (!cancelFinishing && !tell()) cancelFinishing = true;
                return running.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
            }, 7200.0);
            running.get();
        };
        for (size_t k = 0; k < jobs.size(); ++k)
        {
            if (!step(k, 0.0f)) { result = juce::Result::fail("Render cancelled."); break; }
            const auto floatFile = temp.getChildFile(juce::String(static_cast<int>(jobs[k])) + ".wav");
            std::optional<renderExport::Measure> m;
            offThread([&m, floatFile] { m = renderExport::measure(floatFile); });
            if (cancelFinishing) { result = juce::Result::fail("Render cancelled."); break; }
            if (!m) { result = juce::Result::fail("Could not measure " + plan[jobs[k]].file.getFileName() + "."); break; }
            measures.push_back(*m);
        }
        if (result.failed()) break;
        const auto gains = renderExport::gainsFor(settings, measures, reference);
        for (size_t k = 0; k < jobs.size() && result.wasOk(); ++k)
        {
            if (!step(k, 0.5f)) { result = juce::Result::fail("Render cancelled."); break; }
            const auto& job = plan[jobs[k]];
            const auto floatFile = temp.getChildFile(juce::String(static_cast<int>(jobs[k])) + ".wav");
            const auto seedOfFile = seed++;
            const auto gain = gains[k];
            offThread([&, floatFile, seedOfFile, gain] { result = renderExport::finish(floatFile, job.file, settings, gain, lame, seedOfFile, &cancelFinishing); });
            if (result.failed()) break;
            if (measures[k].invalid > 0)
                outcome.warnings.add(job.file.getFileNameWithoutExtension() + " had " + juce::String(measures[k].invalid)
                                     + " invalid samples (NaN or infinity), delivered as silence");
            const auto peak = measures[k].samplePeakDb + gains[k];
            if (peak > 0.0) outcome.warnings.add(job.file.getFileNameWithoutExtension() + " peaks at +" + juce::String(peak, 1) + " dBFS"
                                                 + (settings.format != renderExport::Format::mp3 && settings.bitDepth == 32 ? "" : " and clips"));
            outcome.files.push_back(job);
            outcome.bytes += job.file.getSize();
        }
        report.finishing = false;
        first = last;
    }
    // A file rendered without one of its plugins is not the mix the composer hears: say so first.
    if (!unavailable.isEmpty() && !outcome.files.empty())
        outcome.warnings.insert(0, "Rendered without " + unavailable.joinIntoString(", ") + ".");
    renderWrites.drop();
    temp.deleteRecursively();
    if (wasClean) edit->resetChangedStatus();
    outcome.seconds = (juce::Time::getMillisecondCounterHiRes() - startedMs) / 1000.0;
    return result;
}

void ProjectSession::settleTrackOutputs()
{
    if (!edit) return;
    for (auto* track : te::getAudioTracks(*edit))
        if (auto* destination = track->getOutput().getDestinationTrack())
        {
            auto device = track->state.getChildWithName(te::IDs::OUTPUTDEVICES).getChildWithName(te::IDs::DEVICE);
            const auto name = "track " + juce::String(destination->getAudioTrackNumber());
            if (device.isValid() && device[te::IDs::name].toString() != name) device.setProperty(te::IDs::name, name, nullptr);
        }
}

std::vector<std::pair<juce::String, renderExport::Settings>> ProjectSession::renderPresets() const
{
    std::vector<std::pair<juce::String, renderExport::Settings>> result;
    if (!edit) return result;
    for (const auto& child : edit->state.getChildWithName(presetsId))
        if (child.hasType(presetId)) result.push_back({ child[nameId].toString(), renderExport::Settings::fromTree(child) });
    return result;
}

juce::Result ProjectSession::saveRenderPreset(const juce::String& name, const renderExport::Settings& settings)
{
    if (!edit) return juce::Result::fail("No project.");
    const auto trimmed = name.trim();
    if (trimmed.isEmpty()) return juce::Result::fail("A preset needs a name.");
    // Presets are document state outside the undo history, like the view presets: saving one changes the document.
    auto list = edit->state.getOrCreateChildWithName(presetsId, nullptr);
    auto tree = settings.toTree(presetId);
    tree.setProperty(nameId, trimmed, nullptr);
    for (int i = 0; i < list.getNumChildren(); ++i)
        if (list.getChild(i).hasType(presetId) && list.getChild(i)[nameId].toString() == trimmed)
        {
            list.removeChild(i, nullptr);
            list.addChild(tree, i, nullptr);
            return juce::Result::ok();
        }
    list.appendChild(tree, nullptr);
    return juce::Result::ok();
}

std::optional<renderExport::Settings> ProjectSession::lastRenderSettings() const
{
    if (!edit) return {};
    const auto last = edit->state.getChildWithName(presetsId).getChildWithName(lastId);
    if (!last.isValid()) return {};
    return renderExport::Settings::fromTree(last);
}

void ProjectSession::setLastRenderSettings(const renderExport::Settings& settings)
{
    if (!edit) return;
    // Saved with the document's next save; remembering it never makes a clean document modified.
    const bool wasClean = !isModified();
    auto list = edit->state.getOrCreateChildWithName(presetsId, nullptr);
    list.removeChild(list.getChildWithName(lastId), nullptr);
    list.appendChild(settings.toTree(lastId), nullptr);
    if (wasClean) edit->resetChangedStatus();
}

double ProjectSession::engineSampleRate() const
{
    const auto rate = engine != nullptr ? engine->getDeviceManager().getSampleRate() : 0.0;
    return rate > 0 ? rate : 48000.0;
}

juce::String ProjectSession::lamePath() const { return applicationSettings().getValue(lameKey); }
void ProjectSession::setLamePath(const juce::String& path)
{
    applicationSettings().setValue(lameKey, path.trim());
    applicationSettings().saveIfNeeded();
}
}

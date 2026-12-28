#include "ProjectSession.h"
#include "AudioMedia.h"
#include "AudioTakes.h"
#include "ProjectPackage.h"
#include "RenderSupport.h"
#include "LinkedTracks.h"

// D82 bounce in place. Every target part is rendered by itself in the live Edit (renderParts, as the glue), from
// its start to its end plus the tail, through the plugins the signal point prints:
//   Instrument  — the Plugin slot only (nothing for an audio part: it is rendered as it plays before the track);
//   Post-insert — everything that shapes the signal before the fader;
//   Post-fader  — the same and the fader and pan.
// Sends are never printed. Replace part puts the file in place of the part on its own track (Instrument only: the
// track's inserts, fader and sends keep acting on it and on the other parts). New track loads a copy of the
// channel, through the track preset path, without the printed plugins and with no parts, directly below the
// source, puts the files there and mutes the source parts. Every file exists before the project changes; the
// change is one undo step.
// Message thread only.
namespace composer
{
namespace te = tracktion;
using renderSupport::pumpUntil;

namespace
{
constexpr double epsilon = 1.0e-6, maximumTail = 30.0;
const juce::Identifier crossfadeInID { "composerCrossfadeIn" }, crossfadeOutID { "composerCrossfadeOut" }; // D70
const juce::Identifier bounceID { "composerBounce" }, newTrackID { "newTrack" }, signalID { "signal" }, tailID { "tail" };

double startOf(const te::Clip& clip) { return clip.getPosition().getStart().inSeconds(); }
double endOf(const te::Clip& clip) { return clip.getPosition().getEnd().inSeconds(); }

int listIndex(te::AudioTrack& track, const te::Plugin* wanted)
{
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (plugin == wanted) return index;
        ++index;
    }
    return -1;
}

// The list index after everything that shapes the signal before the fader (Plugin slot, trim, inserts).
int preFaderBoundary(te::AudioTrack& track)
{
    auto* fader = track.getVolumePlugin();
    int boundary = 0, index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (plugin == fader) break;
        if (dynamic_cast<te::AuxSendPlugin*>(plugin) == nullptr && dynamic_cast<te::LevelMeterPlugin*>(plugin) == nullptr) boundary = index + 1;
        ++index;
    }
    return boundary;
}

// The channel's plugins a signal point prints for a part of the given kind.
std::vector<te::Plugin*> printed(te::AudioTrack& track, ProjectSession::BounceSignal signal, te::Plugin* slot, bool midi)
{
    std::vector<te::Plugin*> result;
    if (signal == ProjectSession::BounceSignal::instrument)
    {
        if (slot != nullptr && midi) result.push_back(slot);
        return result;
    }
    const auto boundary = signal == ProjectSession::BounceSignal::postInsert ? preFaderBoundary(track) : listIndex(track, track.getVolumePlugin()) + 1;
    int index = 0;
    for (auto* plugin : track.pluginList)
    {
        if (index++ >= boundary) break;
        if (dynamic_cast<te::AuxSendPlugin*>(plugin) == nullptr) result.push_back(plugin);
    }
    return result;
}

// Seconds from the file's start to its last sample above -120 dBFS (a tail cut at -90 would leave the
// bounce short of the -90 dB it must match the source within).
double audibleSeconds(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate <= 0) return 0;
    const float floor = juce::Decibels::decibelsToGain(-120.0f, -200.0f);
    const int block = 32768;
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), block);
    for (auto end = reader->lengthInSamples; end > 0;)
    {
        const auto count = static_cast<int>(std::min<juce::int64>(block, end));
        const auto start = end - count;
        reader->read(&buffer, 0, count, start, true, true);
        for (int i = count; --i >= 0;)
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                if (std::abs(buffer.getSample(channel, i)) > floor) return static_cast<double>(start + i + 1) / reader->sampleRate;
        end = start;
    }
    return 0;
}
}

std::optional<ProjectSession::BounceSettings> ProjectSession::lastBounceSettings() const
{
    if (!edit) return {};
    const auto last = edit->state.getChildWithName(bounceID);
    if (!last.isValid()) return {};
    BounceSettings settings;
    settings.newTrack = last.getProperty(newTrackID, true);
    settings.signal = static_cast<BounceSignal>(juce::jlimit(0, 2, static_cast<int>(last.getProperty(signalID, 1))));
    settings.tailSeconds = juce::jlimit(0.0, maximumTail, static_cast<double>(last.getProperty(tailID, 2.0)));
    return settings;
}

void ProjectSession::setLastBounceSettings(const BounceSettings& settings)
{
    if (!edit) return;
    // Saved with the document's next save; remembering it never makes a clean document modified.
    const bool wasClean = !isModified();
    auto last = edit->state.getOrCreateChildWithName(bounceID, nullptr);
    last.setProperty(newTrackID, settings.newTrack, nullptr);
    last.setProperty(signalID, static_cast<int>(settings.signal), nullptr);
    last.setProperty(tailID, juce::jlimit(0.0, maximumTail, settings.tailSeconds), nullptr);
    if (wasClean) edit->resetChangedStatus();
}

ProjectSession::BouncePlan ProjectSession::bouncePlan(const BounceSettings& settings, const BounceSource& from) const
{
    BouncePlan plan;
    if (!edit) return plan;
    if (isRecording()) { plan.refusal = "Stop recording before bouncing."; return plan; }
    const auto signal = settings.effectiveSignal();
    const auto skip = [&plan](const juce::String& who, const juce::String& why, const juce::String& callout)
    {
        plan.skipped.addIfNotAlreadyThere(who + " (" + why + ")");
        if (plan.refusal.isEmpty()) plan.refusal = callout;
    };
    const bool byPart = !from.parts.empty();
    juce::Array<te::Track*> used;
    for (auto* track : channelTracks(*edit))
    {
        if (trackRole::read(track->state) != TrackRole::hybrid) continue;
        if (!byPart && std::find(from.tracks.begin(), from.tracks.end(), track->state) == from.tracks.end()) continue;
        std::vector<te::Clip*> parts;
        for (auto* part : track->getClips())
            if (!part->state.hasProperty(audioTakes::segmentOfID) && !part->isMuted()
                && (!byPart || std::find(from.parts.begin(), from.parts.end(), part->state) != from.parts.end()))
                parts.push_back(part);
        if (parts.empty()) continue;
        const auto name = track->getName();
        // D151: the sound of a linked track comes out of its instrument's track.
        if (const auto link = trackLink(track->state))
        {
            skip(name, "plays " + link->trackName, link->problem.isNotEmpty() ? link->problem
                : name + " plays the instrument of " + link->trackName + ". Its sound comes out of " + link->trackName + ". To print " + name
                  + " alone, mute the other tracks that play " + link->trackName + ", then render its stems.");
            if (link->problem.isEmpty() && !plan.outputsOf.isValid()) { plan.outputsOf = link->track; plan.linked = name; }
            continue;
        }
        // D150: a bounce prints the main output alone and would leave the others without their instrument.
        if (!outputChannel::channelsOf(*track).empty())
        {
            skip(name, "output channels", name + " plays through output channels. Render stems instead.");
            if (!plan.outputsOf.isValid()) plan.outputsOf = track->state;
            continue;
        }
        if (static_cast<bool>(track->state["composerFrozen"])) { skip(name, "frozen", frozenMessage); continue; }
        if (trackDisabled(track->state)) { skip(name, "disabled", name + " is disabled. Enable it to bounce."); continue; } // D83
        auto* slot = instrumentSlot(track);
        if (signal != BounceSignal::instrument)
        {
            bool shared = false;
            for (auto* plugin : printed(*track, signal, slot, true))
                if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && rack->type != nullptr)
                    for (auto* instance : te::getRackInstancesInEditForType(*rack->type))
                        shared = shared || instance->getOwnerTrack() != track;
            if (shared) { skip(name, "feeds other channels", (slot != nullptr ? slot->getName() : name) + " feeds other channels: bounce with Instrument."); continue; }
        }
        std::stable_sort(parts.begin(), parts.end(), [](auto* a, auto* b) { return startOf(*a) < startOf(*b); });
        bool any = false;
        for (auto* part : parts)
        {
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(part))
            {
                if (isAraPart(wave->state)) { skip(wave->getName(), "ARA", wave->getName() + juce::String::fromUTF8(" is in ARA \xe2\x80\x94 Render ARA to Audio first.")); continue; }
                if (mediaMissing(wave->state[te::IDs::source].toString())) { skip(wave->getName(), "file missing", wave->getName() + juce::String::fromUTF8(": its file is missing \xe2\x80\x94 relink it first.")); continue; }
            }
            else
            {
                if (slot == nullptr) { skip(name, "no instrument", name + " has no instrument to bounce."); break; }
                if (slotQuarantine(-1, track->state).isNotEmpty()) { skip(name, "quarantined", slot->getName() + " is quarantined."); break; }
            }
            plan.targets.push_back({ part->state, track->state, part->getName(), name });
            any = true;
        }
        if (any) used.addIfNotAlreadyThere(track);
    }
    plan.tracks = used.size();
    if (!plan.targets.empty()) { plan.refusal.clear(); plan.outputsOf = {}; plan.linked.clear(); }
    else if (plan.refusal.isEmpty()) plan.refusal = "Select parts, or a track with parts, to bounce.";
    return plan;
}

juce::Result ProjectSession::bounceInPlace(const BounceSettings& requested, const BounceSource& from, const std::function<bool(const BounceProgress&)>& progress, int* doneParts, int* doneTracks)
{
    if (doneParts != nullptr) *doneParts = 0;
    if (doneTracks != nullptr) *doneTracks = 0;
    if (!edit) return juce::Result::fail("No project.");
    auto settings = requested;
    settings.tailSeconds = juce::jlimit(0.0, maximumTail, settings.tailSeconds);
    const auto signal = settings.effectiveSignal();
    const auto plan = bouncePlan(settings, from);
    if (plan.targets.empty()) return juce::Result::fail(plan.refusal);
    stop();

    BounceProgress report;
    report.parts = static_cast<int>(plan.targets.size());
    const auto tell = [&] { return !progress || progress(report); };
    // As a render: gain curves reach their stages and every stretched or warped part has its prepared audio.
    syncGainStages();
    report.preparing = true;
    report.name = "Preparing audio";
    bool stopped = false;
    const auto ready = [this] {
        for (const auto& part : parts())
            if (part.audio)
                if (const auto view = audioPart(part.identity); view && (view->preparing || view->warpPending)) return false;
        return true;
    };
    if (!pumpUntil([&] { if (!tell()) { stopped = true; return true; } return ready(); }, 600.0))
        return juce::Result::fail("Some audio could not be prepared in time.");
    if (stopped) return juce::Result::fail("Bounce cancelled.");
    report.preparing = false;

    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    const bool wasModified = modified;
    auto& history = edit->getUndoManager();
    // The renders free and rebuild the graph, which makes Tracktion write plugin state through the history: those
    // writes go into a transaction of their own, taken back before the bounce is written (RenderWrites).
    renderSupport::RenderWrites renderWrites(*edit);

    struct Made
    {
        juce::ValueTree part, track;
        juce::String reference;
        double from = 0, end = 0, audible = 0; // the source's range; the file's last audible second
        OuterFades fades;
    };
    std::vector<Made> made;
    juce::StringArray taken;
    const auto removeFiles = [&] { for (const auto& m : made) projectPackage::resolve(mediaRoot(), m.reference).deleteFile(); };
    juce::Result result = juce::Result::ok();
    for (size_t i = 0; i < plan.targets.size() && result.wasOk(); ++i)
    {
        const auto& target = plan.targets[i];
        auto* part = findAnyPart(target.part);
        auto* track = part != nullptr ? dynamic_cast<te::AudioTrack*>(part->getTrack()) : nullptr;
        if (track == nullptr) { result = juce::Result::fail("Part no longer exists."); break; }
        report.part = static_cast<int>(i);
        report.partProgress = 0;
        report.name = target.trackName + juce::String::fromUTF8(" \xc2\xb7 ") + target.name;
        if (!tell()) { result = juce::Result::fail("Bounce cancelled."); break; }

        PartsRender request;
        request.track = track;
        request.parts = { part };
        request.verb = "Bounce";
        request.from = startOf(*part);
        const auto end = endOf(*part);
        Made item { target.part, target.track, {}, request.from, end, 0, {} };
        // Replace: a D70 crossfade with a neighbour stays a fade on the new part, and an edge that crossfades out
        // takes no tail (the neighbour is already playing there).
        if (!settings.newTrack) item.fades = outerCrossfades(request.parts, request.from, end);
        request.liftOuterCrossfades = !settings.newTrack;
        request.to = end + (item.fades.out.part != nullptr ? 0.0 : settings.tailSeconds);
        const auto plays = printed(*track, signal, instrumentSlot(track), dynamic_cast<te::MidiClip*>(part) != nullptr);
        request.plays = [plays](te::Plugin& plugin) { return std::find(plays.begin(), plays.end(), &plugin) != plays.end(); };

        const auto legal = juce::File::createLegalFileName(target.name);
        const auto stem = legal.containsChar('.') ? legal.upToLastOccurrenceOf(".", false, false) : legal;
        const auto name = audioMedia::uniqueName(folder, (stem.isNotEmpty() ? stem : juce::String("Part")) + " Bounce.wav", taken);
        taken.add(name);
        result = renderParts(request, folder.getChildFile(name), [&](float p)
        {
            report.partProgress = p;
            report.total = (static_cast<float>(i) + p) / static_cast<float>(plan.targets.size());
            return tell();
        });
        if (result.failed()) break;
        item.reference = projectPackage::reference(name);
        item.audible = audibleSeconds(folder.getChildFile(name));
        made.push_back(std::move(item));
    }
    renderWrites.drop();
    if (result.failed())
    {
        removeFiles();
        modified = wasModified;
        return result;
    }
    mediaPresence.clear();

    history.beginNewTransaction("Bounce in Place");
    const auto fail = [&](const juce::String& message)
    {
        history.undoCurrentTransactionOnly();
        removeFiles();
        modified = wasModified;
        return juce::Result::fail(message);
    };
    // The new part: the source's length plus the tail that is audible.
    const auto place = [&](te::AudioTrack& track, te::Clip& source, const Made& m, double limit) -> te::WaveAudioClip*
    {
        const auto to = std::min(limit, std::max(m.end, std::min(m.from + m.audible, m.end + settings.tailSeconds)));
        auto wave = track.insertWaveClip(source.getName(), projectPackage::resolve(mediaRoot(), m.reference),
                                         { { te::TimePosition::fromSeconds(m.from), te::TimePosition::fromSeconds(to) }, {} }, false);
        if (!wave) return nullptr;
        wave->state.setProperty(te::IDs::source, m.reference, &history); // relative to the package, as imports are
        wave->sourceMediaChanged();
        wave->setColour(source.getColour());
        return wave.get();
    };
    std::vector<juce::ValueTree> bounced;
    juce::Array<te::Track*> touched;
    if (!settings.newTrack)
    {
        for (const auto& m : made)
        {
            auto* part = findAnyPart(m.part);
            auto* track = part != nullptr ? dynamic_cast<te::AudioTrack*>(part->getTrack()) : nullptr;
            if (track == nullptr) return fail("Part no longer exists.");
            // The tail stops where the next part starts, so no part is hidden; the file keeps all of it.
            double limit = std::numeric_limits<double>::max();
            for (auto* other : track->getClips())
                if (other != part && !other->isMuted() && !other->state.hasProperty(audioTakes::segmentOfID) && startOf(*other) > m.from + epsilon)
                    limit = std::min(limit, std::max(m.end, startOf(*other)));
            auto* wave = place(*track, *part, m, limit);
            if (wave == nullptr) return fail("Unable to add the bounced part.");
            if (m.fades.in.part)
            {
                wave->setFadeIn(te::TimeDuration::fromSeconds(m.fades.in.seconds));
                wave->setFadeInType(m.fades.in.type);
                wave->state.setProperty(crossfadeInID, m.fades.in.remembered, &history);
            }
            if (m.fades.out.part)
            {
                wave->setFadeOut(te::TimeDuration::fromSeconds(m.fades.out.seconds));
                wave->setFadeOutType(m.fades.out.type);
                wave->state.setProperty(crossfadeOutID, m.fades.out.remembered, &history);
            }
            part->removeFromParent();
            bounced.push_back(wave->state);
            touched.addIfNotAlreadyThere(track);
        }
    }
    else
    {
        std::vector<juce::ValueTree> sources;
        for (const auto& m : made) if (std::find(sources.begin(), sources.end(), m.track) == sources.end()) sources.push_back(m.track);
        for (const auto& identity : sources)
        {
            auto* source = channelOf(identity);
            if (source == nullptr) return fail("Track no longer exists.");
            // A copy of the channel without what the file already holds.
            auto preset = trackPreset(identity);
            auto copy = preset.getChildWithName(te::IDs::TRACK);
            if (!copy.isValid()) return fail("Unable to create the bounce track.");
            juce::StringArray drop;
            for (auto* plugin : printed(*source, signal, instrumentSlot(source), true)) drop.add(plugin->itemID.toString());
            const auto faderID = source->getVolumePlugin() != nullptr ? source->getVolumePlugin()->itemID.toString() : juce::String();
            drop.removeString(faderID); // a channel keeps its fader: post-fader, it starts neutral
            for (int i = copy.getNumChildren(); --i >= 0;)
            {
                auto child = copy.getChild(i);
                if (!child.hasType(te::IDs::PLUGIN)) continue;
                const bool send = child[te::IDs::type].toString() == te::AuxSendPlugin::xmlTypeName;
                if (drop.contains(child[te::IDs::id].toString()) || (send && signal == BounceSignal::postFader)) { copy.removeChild(i, nullptr); continue; }
                if (signal == BounceSignal::postFader && child[te::IDs::id].toString() == faderID)
                {
                    child.removeAllChildren(nullptr); // its automation is in the file
                    child.setProperty(te::IDs::volume, te::decibelsToVolumeFaderPosition(0.0f), nullptr);
                    child.setProperty(te::IDs::pan, 0.0f, nullptr);
                }
            }
            juce::StringArray racksUsed;
            std::function<void(const juce::ValueTree&)> gather = [&](const juce::ValueTree& tree)
            {
                if (tree.hasType(te::IDs::PLUGIN) && tree.hasProperty(te::IDs::rackType)) racksUsed.add(tree[te::IDs::rackType].toString());
                for (const auto& child : tree) gather(child);
            };
            gather(copy);
            if (auto racks = preset.getChildWithName("RACKS"); racks.isValid())
                for (int i = racks.getNumChildren(); --i >= 0;)
                    if (!racksUsed.contains(racks.getChild(i)[te::IDs::id].toString())) racks.removeChild(i, nullptr);
            copy.setProperty(te::IDs::name, source->getName() + " Bounce", nullptr);
            copy.setProperty(trackKind::property, trackKind::toString(TrackKind::audio), nullptr);
            for (const auto& property : { juce::Identifier("composerFreezePoint"), juce::Identifier("composerRecordArm") })
                copy.removeProperty(property, nullptr);

            std::vector<juce::ValueTree> created;
            const auto index = channelTracks(*edit).indexOf(source);
            if (auto loaded = loadTrackPreset(preset, index + 1, source->state[trackFolder::trackProperty].toString(), nullptr, &created, false);
                loaded.failed() || created.empty())
                return fail(loaded.failed() ? loaded.getErrorMessage() : juce::String("Unable to create the bounce track."));
            source = channelOf(identity);
            auto* track = channelOf(created.front());
            if (source == nullptr || track == nullptr) return fail("Unable to create the bounce track.");
            // The same destination, not one of the same name.
            if (auto* destination = source->getOutput().getDestinationTrack(); destination != nullptr && destination != track->getOutput().getDestinationTrack())
                routeOutputTo(*track, *destination);
            for (const auto& m : made)
            {
                if (m.track != identity) continue;
                auto* part = findAnyPart(m.part);
                if (part == nullptr) return fail("Part no longer exists.");
                auto* wave = place(*track, *part, m, std::numeric_limits<double>::max());
                if (wave == nullptr) return fail("Unable to add the bounced part.");
                part->setMuted(true);
                bounced.push_back(wave->state);
            }
            sumOverlaps(*track, &history); // overlapping tails sum, as they did when the instrument played them
            touched.addIfNotAlreadyThere(track);
        }
        reconcileRouting();
    }
    reconcileCrossfades(); // D70; D76: a removed host's segments go with it
    clip = nullptr;
    partSelection = bounced;
    restoreSelection();
    modified = true;
    edit->restartPlayback();
    setLastBounceSettings(settings);
    if (doneParts != nullptr) *doneParts = static_cast<int>(bounced.size());
    if (doneTracks != nullptr) *doneTracks = touched.size();
    return juce::Result::ok();
}
}

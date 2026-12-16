// D134: Measure Levels: one offline render of test notes through the track's rack, an Articulation Split's library
// articulations at three dynamics, read back as levels. The project is left as it was.
#include "ProjectSession.h"
#include "ProjectSessionHelpers.h"
#include "LevelMeasure.h"
#include "DynamicsWriting.h"
#include "RenderSupport.h"

namespace composer
{
namespace
{
const directions::Target* targetOf(const std::vector<directions::Target>& targets, const juce::String& rack, const juce::String& node)
{
    for (const auto& target : targets) if (target.rack == rack && target.node == node) return &target;
    return nullptr;
}
}

bool ProjectSession::canMeasureLevels(const juce::String& rackID, const juce::String& node, juce::String* reason) const
{
    const auto refuse = [&](const char* text) { if (reason) *reason = text; return false; };
    if (!edit) return refuse("No project is open.");
    const auto link = articulationLibraryLink(rackID, node);
    if (!link || !link->embedded) return refuse("Load a library and an instrument first.");
    const auto targets = directions::targets(*edit);
    const auto* target = targetOf(targets, rackID, node);
    if (target == nullptr || target->links.empty()) return refuse("No row of the Articulation Split is linked to an articulation.");
    return true;
}

juce::Result ProjectSession::measureLevels(const juce::String& rackID, const juce::String& node, LevelMeasurement& out, const std::function<bool(float)>& progress)
{
    using articulationmap::Articulation;
    juce::String reason;
    if (!canMeasureLevels(rackID, node, &reason)) return juce::Result::fail(reason);
    if (isRecording()) return juce::Result::fail("Stop recording before measuring levels.");
    const auto library = *articulationLibraryLink(rackID, node)->embedded;
    const auto targets = directions::targets(*edit);
    const auto* target = targetOf(targets, rackID, node);
    te::AudioTrack* track = nullptr;
    for (auto* candidate : channelTracks(*edit)) if (candidate->state == target->track) track = candidate;
    if (track == nullptr) return juce::Result::fail("The track of this Articulation Split was not found.");
    stop();

    out = {};
    out.reference = library.gain.reference;
    std::vector<Articulation> tried;
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
    {
        const auto a = static_cast<Articulation>(i);
        if (library.find(a) == nullptr) continue;
        out.current[i] = library.gain.offsetsDb[i];
        out.measured[i] = true;
        if (target->links.count(articulationmap::nameOf(a)) == 0) { out.silent[i] = true; continue; } // no row plays it
        tried.push_back(a);
    }
    if (std::find(tried.begin(), tried.end(), library.gain.reference) == tried.end())
        return juce::Result::fail("The reference articulation (" + juce::String(articulationmap::nameOf(library.gain.reference)) + ") has no row in this Articulation Split.");
    const auto slots = levelMeasure::layout(tried);

    const bool wasModified = modified;
    juce::Result result = juce::Result::ok();
    std::vector<double> slotDb;
    {
        renderSupport::RenderWrites renderWrites(*edit); // the temporary part and the graph's writes: all taken back below
        transactionHeld = true;
        double begin = 1.0;
        for (auto* clipOnTrack : track->getClips()) begin = std::max(begin, clipOnTrack->getPosition().getEnd().inSeconds() + 1.0);
        const auto length = static_cast<double>(slots.size()) * levelMeasure::slotSeconds;
        const auto range = te::TimeRange(te::TimePosition::fromSeconds(begin), te::TimePosition::fromSeconds(begin + length));
        auto part = te::insertMIDIClip(*track, "Measure Levels", range);
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("clef-measure", ".wav");
        if (!part) result = juce::Result::fail("Could not prepare the test notes.");
        else
        {
            auto& undo = edit->getUndoManager();
            auto& sequence = part->getSequence();
            const auto startBeat = edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(begin)).inBeats();
            const auto beatAt = [&](double seconds) { return edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(begin + seconds)).inBeats() - startBeat; };
            std::vector<directions::Direction> changes;
            Articulation previous = Articulation::sustain;
            for (size_t i = 0; i < slots.size(); ++i)
            {
                const auto& slot = slots[i];
                const auto from = beatAt(slot.start);
                if (i == 0 || slot.articulation != previous)
                {
                    directions::Direction direction { {}, from, target->rack, target->node, target->links.at(articulationmap::nameOf(slot.articulation)) };
                    direction.abstract = articulationmap::nameOf(slot.articulation);
                    changes.push_back(std::move(direction));
                    previous = slot.articulation;
                }
                const auto driver = library.find(slot.articulation)->dynamics();
                const int cc1 = driver == articulationmap::Dynamics::cc1 ? slot.level : dynamicsWrite::beforeFirstMark;
                const int cc11 = driver == articulationmap::Dynamics::cc11 ? slot.level : dynamicsWrite::beforeFirstMark;
                sequence.addControllerEvent(te::BeatPosition::fromBeats(from), 1, controller::storedValue(1, cc1), &undo);
                sequence.addControllerEvent(te::BeatPosition::fromBeats(from), 11, controller::storedValue(11, cc11), &undo);
                // CC7 at full: the instrument keeps the last volume it was sent (a CC7 lane written by D133 earlier).
                sequence.addControllerEvent(te::BeatPosition::fromBeats(from), 7, controller::storedValue(7, 127), &undo);
                const auto noteFrom = beatAt(slot.start + 0.25), noteTo = beatAt(slot.start + 0.25 + levelMeasure::noteSeconds);
                sequence.addNote(levelMeasure::testPitch, te::BeatPosition::fromBeats(noteFrom), te::BeatDuration::fromBeats(noteTo - noteFrom),
                                 driver == articulationmap::Dynamics::velocity ? juce::jlimit(1, 127, slot.level) : 100, 0, &undo);
            }
            edit->dispatchPendingUpdatesSynchronously();
            result = editArticulationDirections(part->state, std::move(changes), {});
            if (result.wasOk())
            {
                PartsRender request;
                request.track = track;
                request.parts = { part.get() };
                request.from = begin;
                request.to = begin + length;
                request.plays = [](te::Plugin&) { return true; };
                request.verb = "Measure";
                result = renderParts(request, file, progress);
            }
            if (result.wasOk())
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
                if (reader == nullptr || reader->lengthInSamples <= 0) result = juce::Result::fail("The test notes could not be read back.");
                else
                {
                    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                    reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
                    std::vector<float> mono(static_cast<size_t>(buffer.getNumSamples()), 0.0f);
                    for (int c = 0; c < buffer.getNumChannels(); ++c)
                        for (int s = 0; s < buffer.getNumSamples(); ++s) mono[static_cast<size_t>(s)] += buffer.getSample(c, s) / static_cast<float>(buffer.getNumChannels());
                    for (const auto& slot : slots)
                    {
                        const auto first = static_cast<size_t>(std::max(0.0, slot.start * reader->sampleRate));
                        const auto last = std::min(mono.size(), static_cast<size_t>((slot.start + levelMeasure::slotSeconds) * reader->sampleRate));
                        slotDb.push_back(first < last ? levelMeasure::loudestWindowDb(std::vector<float>(mono.begin() + static_cast<long>(first), mono.begin() + static_cast<long>(last)), reader->sampleRate) : -200.0);
                    }
                }
            }
        }
        file.deleteFile();
        part = nullptr;
        transactionHeld = false;
        renderWrites.drop();
    }
    edit->dispatchPendingUpdatesSynchronously();
    modified = wasModified;
    if (result.failed()) return result;

    const auto outcome = levelMeasure::evaluate(slots, slotDb, library.gain.reference);
    if (outcome.referenceSilent)
        return juce::Result::fail("The reference articulation (" + juce::String(articulationmap::nameOf(library.gain.reference)) + ") made no sound. Check the instrument and its keyswitch.");
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
    {
        if (outcome.measured[i]) out.silent[i] = out.silent[i] || outcome.silent[i];
        out.offsets[i] = outcome.offsetDb[i];
    }
    return juce::Result::ok();
}

juce::Result ProjectSession::applyMeasuredLevels(const juce::String& rackID, const juce::String& node, const LevelMeasurement& measurement)
{
    if (!edit) return juce::Result::fail("No project is open.");
    const auto link = articulationLibraryLink(rackID, node);
    if (!link || !link->embedded) return juce::Result::fail("This Articulation Split has no library.");
    auto map = *link->embedded;
    bool any = false;
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
        if (measurement.offsets[i] && !measurement.silent[i]) { map.gain.offsetsDb[i] = measurement.offsets[i]; any = true; }
    if (!any) return juce::Result::fail("Nothing was measured.");
    map.gain.present = true;
    map.gain.source = "measured";
    tracktion::Plugin* plugin = nullptr;
    for (auto* candidate : tracktion::getAllPlugins(*edit, false)) if (candidate->itemID.toString() == node) plugin = candidate;
    if (plugin == nullptr) return juce::Result::fail("This Articulation Split no longer exists.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Measure Levels");
    plugin->state.setProperty(juce::Identifier("composerLibrary"), articulationmap::serialise(map), &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}
}

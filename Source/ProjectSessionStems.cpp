#include "ProjectSession.h"
#include "AudioMedia.h"
#include "ProjectPackage.h"
#include "StemSeparation.h"
#include "Transposition.h"

// D146: what Separate Stems reads of the selected audio parts, and its result: a new audio track per stem below each
// original track, the original parts muted, one undo step. The separation itself is stems::Job. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double epsilon = 1.0e-6;
const juce::Identifier crossfadeInID { "composerCrossfadeIn" }, crossfadeOutID { "composerCrossfadeOut" }; // D70
juce::String quoted(const juce::String& name) { return juce::String::fromUTF8("“") + name + juce::String::fromUTF8("”"); }
}

stems::Plan ProjectSession::stemPlan(const std::vector<juce::ValueTree>& identities) const
{
    const auto refuse = [](const juce::String& reason) { return stems::Plan { {}, reason }; };
    if (!edit) return refuse("No composition is open.");
    if (isRecording()) return refuse("Stop recording before separating stems.");
    stems::Plan plan;
    double seconds = 0;
    for (const auto& info : parts())
    {
        if (std::find(identities.begin(), identities.end(), info.identity) == identities.end()) continue;
        auto* wave = findAudioPart(info.identity);
        if (!wave) continue;
        const auto name = quoted(info.name);
        const auto track = wave->getTrack()->state;
        if (trackFrozen(track)) return refuse(name + " is on a frozen track. Unfreeze it to separate its stems.");
        if (trackDisabled(track)) return refuse(name + " is on a disabled track. Enable it to separate its stems.");
        if (const auto takes = refuseAudioTakes({ info.identity }); takes.failed()) return refuse(takes.getErrorMessage());
        if (isAraPart(info.identity)) return refuse(name + " plays through its ARA plugin. Render its ARA edits to audio first.");
        if (mediaMissing(originalReferenceOf(*wave)) || mediaMissing(wave->state[te::IDs::source].toString()))
            return refuse("The audio file of " + name + " is missing.");
        if (isWarped(info.identity))
        {
            // It is separated from the warped copy it plays, which has the transposition in it already.
            if (const auto view = audioPart(info.identity); view && (view->warpPending || view->preparing))
                return refuse(name + " is still being prepared. Try again in a moment.");
            if (!pitchCurveOf(*wave).empty()) return refuse(name + " is warped and transposed. Bounce it in place first.");
        }
        const auto regions = audioAnalysisRegions({ info.identity });
        if (regions.empty() || regions.front().second.fileTo - regions.front().second.fileFrom < 0.01) return refuse(name + " has no audio to separate.");
        const auto& region = regions.front().second;
        if (te::AudioFile(*engine, region.file).getInfo().numChannels > 2) return refuse(name + " has more than two channels.");
        seconds += region.fileTo - region.fileFrom;
        plan.sources.push_back({ info.identity, info.name, region });
    }
    if (plan.sources.empty()) return refuse("Select an audio part to separate.");
    if (seconds > stems::longestSeconds) return refuse("The selected parts hold more than an hour of audio.");
    return plan;
}

juce::File ProjectSession::stemWorkFolder() const
{
    // On the project's volume, so finished files are renamed into it; beside an untitled project's media folder,
    // which the first save removes.
    const auto root = mediaRoot();
    return (root == untitledMedia ? root.getParentDirectory() : root).getChildFile(".stems-" + juce::Uuid().toString());
}

juce::Result ProjectSession::addStems(const std::vector<stems::Source>& sources, const std::array<bool, 6>& choice,
                                      const std::vector<stems::Separated>& separated, juce::StringArray& skipped)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before adding the stems.");
    // The document may have changed while the job ran: a part that no longer plays the separated audio gets nothing.
    struct Item { te::WaveAudioClip* part; te::AudioTrack* track; audioAnalysis::Region region; const stems::Separated* made; juce::StringArray references; };
    std::vector<Item> items;
    for (size_t i = 0; i < sources.size() && i < separated.size(); ++i)
    {
        const auto now = stemPlan({ sources[i].part });
        const auto& was = sources[i].region;
        // By name: the first save moves an untitled project's files.
        const auto same = [&](const audioAnalysis::Region& region)
        {
            return region.file.getFileName() == was.file.getFileName() && std::abs(region.fileFrom - was.fileFrom) < epsilon
                && std::abs(region.fileTo - was.fileTo) < epsilon;
        };
        auto* part = findAudioPart(sources[i].part);
        auto* track = part != nullptr ? dynamic_cast<te::AudioTrack*>(part->getTrack()) : nullptr;
        if (track == nullptr || now.sources.size() != 1 || !same(now.sources.front().region)) skipped.add(sources[i].name);
        else items.push_back({ part, track, now.sources.front().region, &separated[i], {} });
    }
    if (items.empty()) return juce::Result::ok();

    stop();
    const auto names = stems::tracksOf(choice);
    const auto folder = mediaRoot().getChildFile(projectPackage::audioFolder);
    juce::Array<juce::File> written;
    const auto removeFiles = [&] { for (const auto& file : written) file.deleteFile(); };
    if (!folder.createDirectory()) return juce::Result::fail("Could not create the project's Audio folder.");
    for (auto& item : items)
        for (int stem = 0; stem < names.size(); ++stem)
        {
            const auto legal = juce::File::createLegalFileName(item.part->getName());
            const auto file = audioMedia::uniqueName(folder, (legal.isNotEmpty() ? legal : juce::String("Part")) + " " + names[stem] + ".wav");
            if (!item.made->files[static_cast<size_t>(stem)].moveFileTo(folder.getChildFile(file)))
            {
                removeFiles();
                return juce::Result::fail("Could not write the stems into the project.");
            }
            written.add(folder.getChildFile(file));
            item.references.add(projectPackage::reference(file));
        }
    mediaPresence.clear();

    const bool wasModified = modified;
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Separate Stems");
    const auto fail = [&](const juce::String& message)
    {
        history.undoCurrentTransactionOnly();
        removeFiles();
        modified = wasModified;
        return juce::Result::fail(message);
    };
    std::vector<te::AudioTrack*> originals;
    for (const auto& item : items)
        if (std::find(originals.begin(), originals.end(), item.track) == originals.end()) originals.push_back(item.track);
    std::vector<juce::ValueTree> added;
    for (auto* original : originals)
    {
        auto* above = original;
        for (int stem = 0; stem < names.size(); ++stem)
        {
            auto* track = insertAudioTrackBelow(*above, original->getName() + " " + names[stem], original->state[trackFolder::trackProperty]);
            if (track == nullptr) return fail("Unable to create the stem tracks.");
            above = track;
            if (const auto colour = original->getColour(); colour.getAlpha() > 0) track->setColour(colour);
            // What the parts follow from their track: the project's transposition and the stretch mode.
            for (const auto& property : { transpose::excludedID, juce::Identifier("composerStretchMode") })
                if (original->state.hasProperty(property)) track->state.setProperty(property, original->state[property], &history);
            {
                const juce::ScopedValueSetter<bool> gesture(channelGesture, true); // inside this undo step
                setTrackGainDb(track->state, trackGainDb(original->state));
                setTrackPan(track->state, trackPan(original->state));
            }
            if (auto* output = original->getOutput().getDestinationTrack()) routeOutputTo(*track, *output);
            for (const auto& item : items)
            {
                if (item.track != original) continue;
                auto& part = *item.part;
                const auto position = part.getPosition();
                const auto stretch = item.region.stretch;
                const auto from = static_cast<double>(item.made->first) / item.made->rate;
                const auto to = static_cast<double>(item.made->first + item.made->count) / item.made->rate;
                // The file starts and ends on whole samples around what the part plays.
                const auto offset = std::max(0.0, (item.region.reversed ? to - item.region.fileTo : item.region.fileFrom - from) * stretch);
                auto wave = track->insertWaveClip(part.getName() + " " + names[stem], projectPackage::resolve(mediaRoot(), item.references[stem]),
                                                  { position.time, {} }, false);
                if (!wave) return fail("Unable to add the stems.");
                wave->state.setProperty(te::IDs::source, item.references[stem], &history); // relative to the package, as imports are
                wave->state.setProperty("composerStem", names[stem], &history); // D154: the Orchestra names it
                wave->sourceMediaChanged();
                if (item.region.reversed) wave->setIsReversed(true);
                setStretchRatio(*wave, stretch, &history);
                if (const juce::Identifier mode("composerStretchMode"); part.state.hasProperty(mode)) wave->state.setProperty(mode, part.state[mode], &history);
                wave->setPosition({ position.time, te::TimeDuration::fromSeconds(offset) });
                wave->setColour(part.getColour());
                wave->setGainDB(part.getGainDB());
                wave->setFadeInType(part.getFadeInType());
                wave->setFadeOutType(part.getFadeOutType());
                wave->setFadeOut(part.getFadeOut());
                wave->setFadeIn(part.getFadeIn());
                // A crossfade (D70) stays one only with a neighbour that is separated too; else its fade is the part's own.
                const auto crosses = [&](te::TimePosition edge)
                {
                    return std::any_of(items.begin(), items.end(), [&](const Item& other)
                    {
                        const auto range = other.part->getPosition().time;
                        return other.part != item.part && other.track == original && range.getStart() < edge && edge < range.getEnd();
                    });
                };
                if (part.state.hasProperty(crossfadeInID) && crosses(position.getStart()))
                    wave->state.setProperty(crossfadeInID, part.state[crossfadeInID], &history);
                if (part.state.hasProperty(crossfadeOutID) && crosses(position.getEnd()))
                    wave->state.setProperty(crossfadeOutID, part.state[crossfadeOutID], &history);
                // D77: the gain curve sits on the seconds of the part's file: the same moments in the stem's.
                if (auto curve = gainCurvePoints(part.state); !curve.empty())
                {
                    const auto old = gainCurveMapping(part.state), fresh = gainCurveMapping(wave->state);
                    if (!old || !fresh) return fail("Unable to add the stems.");
                    for (auto& point : curve) point.time = fresh->anchorOf(old->editOf(point.time));
                    const juce::ScopedValueSetter<bool> batch(automationBatch, true); // inside this undo step
                    if (const auto drawn = setGainCurve(wave->state, std::move(curve), {}); drawn.failed()) return fail(drawn.getErrorMessage());
                }
                prepareStretched(*wave);
                added.push_back(wave->state);
            }
        }
    }
    for (const auto& item : items) item.part->setMuted(true);
    reconcileRouting();
    reconcileCrossfades();
    setActiveTrack(items.front().track->state);
    clip = nullptr;
    partSelection = added;
    restoreSelection();
    modified = true;
    edit->restartPlayback();
    return juce::Result::ok();
}
}

#include "ProjectSession.h"
#include "ArticulationDirections.h"
#include "MidiTakes.h"

// D71 part-edge time stretch. A MIDI part's content is scaled in its own beats (notes, controllers, takes and
// comp, articulation directions, region automation), so the part keeps no ratio. An audio part keeps its total
// ratio (composerStretch) and plays a copy of its file prepared off the audio thread through its D75 stretch
// mode (ProjectSessionQuantise.cpp); its offset and fades scale with it so the same audio plays across the new
// length. In ARA the plugin stretches, at Tracktion's speed ratio. Message thread only; every stretch is one
// undo step.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr double epsilon = 1.0e-9, minimumMidiBeats = 1.0 / 960.0, minimumAudioSeconds = 0.01, maximumBeats = 1000000;
double beatAt(te::Edit& edit, te::TimePosition time) { return edit.tempoSequence.toBeats(time).inBeats(); }
te::TimePosition timeAt(te::Edit& edit, double beat) { return edit.tempoSequence.toTime(te::BeatPosition::fromBeats(beat)); }
double stretchOf(const te::WaveAudioClip& wave) { return ProjectSession::stretchRatioOf(wave); }
const juce::Identifier stretchId { "composerStretch" }, araDormantId { "composerAraDormant" };
// Tracktion waits 600 ms after a change before it renders the stretched proxy, and the clip's change callbacks
// re-arm that wait after the edit. On the next message-loop turn the edit is complete: a running wait is cut
// to 1 ms (beginRenderingNewProxyIfNeeded), or one is armed and cut at once.
void prepareNow(te::WaveAudioClip& wave)
{
    // A weak reference: a part or document gone by then is simply skipped.
    juce::MessageManager::callAsync([clip = te::SafeSelectable<te::AudioClipBase>(wave)]
    {
        if (auto* audio = clip.get())
        {
            audio->beginRenderingNewProxyIfNeeded();
            audio->beginRenderingNewProxyIfNeeded();
        }
    });
}

// Sequence beats times `ratio`, so a part-local position p becomes p × ratio from the anchored edge.
void stretchMidi(te::MidiClip& clip, double ratio, bool fromLeft)
{
    auto& edit = clip.edit;
    auto* undo = &edit.getUndoManager();
    const auto position = clip.getPosition();
    const auto start = beatAt(edit, position.getStart()), end = beatAt(edit, position.getEnd());
    const auto lead = start - clip.getContentStartBeat().inBeats(); // the part's start in its sequence beats
    const auto length = (end - start) * ratio;
    const auto newStart = fromLeft ? end - length : start;
    clip.getSequence().rescale(ratio, undo);
    for (auto* note : clip.getSequence().getNotes())
        if (note->getLengthBeats().inBeats() < minimumMidiBeats)
            note->setStartAndLength(note->getStartBeat(), te::BeatDuration::fromBeats(minimumMidiBeats), undo);
    takes::scale(clip.state, ratio, minimumMidiBeats, undo);
    std::vector<directions::Direction> changes;
    if (directions::read(clip.state, changes).wasOk() && !changes.empty())
    {
        for (auto& change : changes) change.beat *= ratio;
        directions::write(clip.state, changes, undo);
    }
    const auto startTime = timeAt(edit, newStart);
    const auto offset = std::abs(lead) <= epsilon ? te::TimeDuration() : startTime - timeAt(edit, newStart - lead * ratio);
    clip.setPosition({ { startTime, timeAt(edit, newStart + length) }, offset });
}
// Speed divided by `ratio`; the offset (in the part's time) and the fades scale so the same audio plays.
void stretchAudio(te::WaveAudioClip& wave, double ratio, bool fromLeft)
{
    const auto position = wave.getPosition();
    const auto start = position.getStart().inSeconds(), end = position.getEnd().inSeconds();
    const auto length = (end - start) * ratio;
    const auto newStart = fromLeft ? end - length : start;
    const auto fadeIn = wave.getFadeIn() * ratio, fadeOut = wave.getFadeOut() * ratio;
    ProjectSession::setStretchRatio(wave, stretchOf(wave) * ratio, &wave.edit.getUndoManager());
    wave.setPosition({ { te::TimePosition::fromSeconds(newStart), te::TimePosition::fromSeconds(newStart + length) },
                       position.getOffset() * ratio });
    wave.setFadeIn(fadeIn);
    wave.setFadeOut(fadeOut);
}
}

void ProjectSession::prepareStretch(te::WaveAudioClip& wave) { prepareNow(wave); }

double ProjectSession::stretchRatioOf(const te::WaveAudioClip& wave)
{
    // A part without the property is unstretched, or a pre-D75 one not adopted yet: its speed says.
    return wave.state.hasProperty(stretchId) ? static_cast<double>(wave.state[stretchId]) : 1.0 / wave.getSpeedRatio();
}
void ProjectSession::applyStretchSpeed(te::WaveAudioClip& wave, juce::UndoManager* undo)
{
    // ARA (live, or dormant while its plugin is missing) stretches at Tracktion's speed; a plain part plays its
    // prepared copy at speed 1.
    const auto inAra = wave.isUsingARA() || wave.state.hasProperty(araDormantId);
    const auto speed = inAra ? 1.0 / stretchOf(wave) : 1.0;
    if (std::abs(wave.getSpeedRatio() - speed) > 1.0e-12) wave.state.setProperty(te::IDs::speed, speed, undo);
}
void ProjectSession::setStretchRatio(te::WaveAudioClip& wave, double ratio, juce::UndoManager* undo)
{
    if (std::abs(ratio - 1.0) < 1.0e-9) wave.state.setProperty(stretchId, 1.0, undo); // kept: 1 is not "unknown"
    else wave.state.setProperty(stretchId, ratio, undo);
    applyStretchSpeed(wave, undo);
}
void ProjectSession::prepareStretched(te::WaveAudioClip& wave)
{
    if (wave.isUsingARA()) return; // the plugin stretches
    if (wave.state.hasProperty(araDormantId)) { if (std::abs(stretchOf(wave) - 1.0) > 1.0e-6) prepareNow(wave); return; }
    syncWarp(wave);
}
void ProjectSession::lockAudioToTime(te::AudioTrack& track)
{
    for (auto* clip : track.getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip))
            for (const auto& follows : { te::IDs::autoTempo, te::IDs::autoPitch })
                if (static_cast<bool>(wave->state[follows])) wave->state.setProperty(follows, false, nullptr);
}
void ProjectSession::adoptEarlierStretch(te::Edit& document)
{
    for (auto* track : te::getAudioTracks(document))
    {
        lockAudioToTime(*track);
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip); wave && !wave->state.hasProperty(stretchId))
            {
                wave->state.setProperty(stretchId, 1.0 / wave->getSpeedRatio(), nullptr);
                applyStretchSpeed(*wave, nullptr);
            }
    }
}
te::TimeDuration ProjectSession::playedLength(te::WaveAudioClip& wave) const
{
    if (wave.isUsingARA() || wave.state.hasProperty(araDormantId)) return wave.getMaximumLength();
    // D76: a part with takes reaches as far as its takes' audio (content seconds from its origin).
    if (audioTakes::isHost(wave.state))
        return te::TimeDuration::fromSeconds(std::max(audioTakes::extent(audioTakes::read(wave.state)).second,
                                                      wave.getPosition().getOffset().inSeconds() + wave.getPosition().getLength().inSeconds()));
    const auto seconds = audioFileSeconds(wave.state);
    return seconds > 0 ? te::TimeDuration::fromSeconds(seconds * stretchOf(wave)) : wave.getMaximumLength();
}
void ProjectSession::stretchAudioClip(te::WaveAudioClip& wave, double ratio, bool fromLeft) { stretchAudio(wave, ratio, fromLeft); } // D73 Slice

ProjectSession::StretchLimits ProjectSession::stretchLimits(const std::vector<juce::ValueTree>& identities, bool fromLeft) const
{
    // MIDI keeps no ratio, so 25–400 % bounds each gesture; an audio part's bound is its total stretch.
    StretchLimits limits { 0.0, std::numeric_limits<double>::max(), {} };
    const auto refuse = [&limits](const juce::String& reason) { limits = { 1, 1, reason }; return limits; };
    if (!edit) return refuse("No composition is open.");
    if (isRecording()) return refuse("Parts cannot be stretched while recording.");
    if (identities.empty()) return refuse("Select a part to stretch.");
    for (const auto& identity : identities)
    {
        if (auto* wave = findAudioPart(identity))
        {
            if (mediaMissing(originalReferenceOf(*wave))) return refuse("A missing audio part cannot be stretched; relink it first.");
            const auto position = wave->getPosition();
            const auto start = position.getStart().inSeconds(), end = position.getEnd().inSeconds(), length = end - start;
            const auto stretch = stretchOf(*wave);
            limits.low = std::max({ limits.low, minimumStretch / stretch, minimumAudioSeconds / length });
            limits.high = std::min(limits.high, maximumStretch / stretch);
            limits.high = std::min(limits.high, fromLeft ? end / length : (te::Edit::getMaximumEditEnd().inSeconds() - start) / length);
            continue;
        }
        auto* clip = findPart(identity);
        if (!clip) return refuse("Part no longer exists.");
        if (clip->isLooping()) return refuse("A looped MIDI part cannot be stretched.");
        const auto start = beatAt(*edit, clip->getPosition().getStart()), end = beatAt(*edit, clip->getPosition().getEnd());
        const auto length = end - start;
        limits.low = std::max({ limits.low, minimumStretch, minimumMidiBeats / length });
        limits.high = std::min({ limits.high, maximumStretch, fromLeft ? end / length : (maximumBeats - start) / length });
    }
    if (limits.high < limits.low) return refuse("These parts cannot be stretched together.");
    return limits;
}

juce::Result ProjectSession::stretchParts(const std::vector<juce::ValueTree>& identities, double ratio, bool fromLeft)
{
    if (const auto refused = refuseAudioTakes(identities); refused.failed()) return refused; // D76
    const auto limits = stretchLimits(identities, fromLeft);
    if (limits.refusal.isNotEmpty()) return juce::Result::fail(limits.refusal);
    if (!std::isfinite(ratio) || ratio < limits.low - 1.0e-6 || ratio > limits.high + 1.0e-6)
        return juce::Result::fail("A stretch stays between 25 % and 400 %, inside the project.");
    if (std::abs(ratio - 1.0) < 1.0e-6) return juce::Result::ok();
    std::vector<te::MidiClip*> midi;
    std::vector<te::WaveAudioClip*> audio;
    std::vector<directions::Part> replacements;
    for (const auto& identity : identities)
    {
        if (auto* wave = findAudioPart(identity)) { audio.push_back(wave); continue; }
        auto* clip = findPart(identity);
        midi.push_back(clip);
        // D63: the directions move with the notes; the stretched part must still compile with its track.
        auto part = directions::describe(*clip);
        const auto length = (part.end - part.start) * ratio;
        if (fromLeft) part.start = part.end - length; else part.end = part.start + length;
        for (auto& change : part.changes) change.beat *= ratio;
        replacements.push_back(std::move(part));
    }
    if (!replacements.empty())
        if (auto result = directions::preflight(*edit, replacements); result.failed()) return result;
    // A loop that covered one whole part follows it, as a resize does.
    const auto loop = loopRangeInBeats();
    bool loopFollows = false;
    if (identities.size() == 1 && loopEnabled)
        if (auto* item = findAnyPart(identities.front()))
        {
            const auto range = edit->tempoSequence.toBeats(item->getPosition().time);
            loopFollows = std::abs(loop.startBeats - range.getStart().inBeats()) < 1.0e-6
                       && std::abs(loop.endBeats - range.getEnd().inBeats()) < 1.0e-6;
        }
    edit->getUndoManager().beginNewTransaction(identities.size() > 1 ? "Stretch parts" : audio.empty() ? "Stretch MIDI part" : "Stretch audio part");
    for (auto* clip : midi)
    {
        stretchMidi(*clip, ratio, fromLeft);
        scaleRegionAutomation(*clip, ratio, edit->getUndoManager());
    }
    for (auto* wave : audio)
    {
        stretchAudio(*wave, ratio, fromLeft);
        scaleRegionAutomation(*wave, ratio, edit->getUndoManager());
    }
    if (!audio.empty()) reconcileCrossfades(); // D70: a stretch into a neighbour crossfades, away from it ends one
    for (auto* wave : audio) prepareStretched(*wave); // D87: an ARA part's plugin stretches
    if (loopFollows) applyLoopRange();
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::canResetStretch(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit || isRecording()) return false;
    return std::any_of(identities.begin(), identities.end(), [this](const juce::ValueTree& identity)
    {
        const auto* wave = findAudioPart(identity);
        return wave && std::abs(stretchOf(*wave) - 1.0) > 1.0e-6 && !mediaMissing(originalReferenceOf(*wave));
    });
}

juce::Result ProjectSession::resetStretch(const std::vector<juce::ValueTree>& identities)
{
    if (!canResetStretch(identities)) return juce::Result::fail("No stretched audio part is selected.");
    edit->getUndoManager().beginNewTransaction("Reset stretch");
    for (const auto& identity : identities)
    {
        auto* wave = findAudioPart(identity);
        if (!wave || std::abs(stretchOf(*wave) - 1.0) <= 1.0e-6 || mediaMissing(originalReferenceOf(*wave))) continue;
        const auto ratio = 1.0 / stretchOf(*wave);
        stretchAudio(*wave, ratio, false);
        scaleRegionAutomation(*wave, ratio, edit->getUndoManager());
        // The unstretched length may run past the file's end: it stops there, and so do its fades.
        const auto position = wave->getPosition();
        const auto fileEnd = position.getStart() - position.getOffset() + playedLength(*wave);
        if (fileEnd < position.getEnd())
        {
            const auto end = std::max(fileEnd, position.getStart() + te::TimeDuration::fromSeconds(minimumAudioSeconds));
            wave->setPosition({ { position.getStart(), end }, position.getOffset() });
            const auto length = (end - position.getStart()).inSeconds();
            const auto fadeIn = wave->getFadeIn().inSeconds(), fadeOut = wave->getFadeOut().inSeconds();
            if (fadeIn + fadeOut > length)
            {
                const auto scale = length / (fadeIn + fadeOut);
                wave->setFadeIn(te::TimeDuration::fromSeconds(fadeIn * scale));
                wave->setFadeOut(te::TimeDuration::fromSeconds(fadeOut * scale));
            }
        }
        prepareStretched(*wave);
    }
    reconcileCrossfades();
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
// D75 stretch modes: a name on the part, its track or the edit; absent is Auto.
namespace
{
const juce::Identifier stretchModeId { "composerStretchMode" };
std::optional<stretch::Mode> modeIn(const juce::ValueTree& state) { return stretch::fromId(state[stretchModeId].toString()); }
void writeMode(juce::ValueTree state, std::optional<stretch::Mode> mode, juce::UndoManager* undo)
{
    if (mode) state.setProperty(stretchModeId, stretch::idOf(*mode), undo);
    else state.removeProperty(stretchModeId, undo);
}
bool inAraState(const te::WaveAudioClip& wave) { return wave.isUsingARA() || wave.state.hasProperty(araDormantId); }
}

std::optional<stretch::Mode> ProjectSession::partStretchMode(const juce::ValueTree& part) const { return modeIn(part); }
std::optional<stretch::Mode> ProjectSession::trackStretchMode(const juce::ValueTree& track) const { return modeIn(track); }
stretch::Mode ProjectSession::projectStretchMode() const { return edit ? modeIn(edit->state).value_or(stretch::projectDefault) : stretch::projectDefault; }
stretch::Mode ProjectSession::effectiveTrackStretchMode(const juce::ValueTree& track) const { return modeIn(track).value_or(projectStretchMode()); }
stretch::Mode ProjectSession::effectiveStretchMode(const juce::ValueTree& part) const
{
    // A clip's state is a child of its track's.
    if (const auto own = modeIn(part)) return *own;
    return effectiveTrackStretchMode(part.getParent());
}

juce::String ProjectSession::stretchModeRefusal(const std::vector<juce::ValueTree>& identities) const
{
    if (!edit) return "No composition is open.";
    if (isRecording()) return "Parts cannot change stretch mode while recording.";
    bool ara = false;
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity))
        {
            if (!inAraState(*wave)) return {};
            ara = true;
        }
    return ara ? "This part stretches in its ARA plug-in." : "Select an audio part.";
}

juce::Result ProjectSession::setPartStretchMode(const std::vector<juce::ValueTree>& identities, std::optional<stretch::Mode> mode)
{
    if (const auto refused = refuseAudioTakes(identities); refused.failed()) return refused; // D76
    if (const auto refusal = stretchModeRefusal(identities); refusal.isNotEmpty()) return juce::Result::fail(refusal);
    std::vector<te::WaveAudioClip*> waves;
    for (const auto& identity : identities)
        if (auto* wave = findAudioPart(identity); wave && !inAraState(*wave) && modeIn(wave->state) != mode) waves.push_back(wave);
    if (waves.empty()) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Set stretch mode");
    for (auto* wave : waves) writeMode(wave->state, mode, &history);
    for (auto* wave : waves) prepareStretched(*wave);
    modified = true;
    return juce::Result::ok();
}

ProjectSession::StretchModeChange ProjectSession::reprepare(const std::function<bool(const te::WaveAudioClip&)>& follows)
{
    // Only parts that play a copy (stretched or warped) prepare again; the others take the mode when stretched.
    StretchModeChange change;
    for (auto* track : te::getAudioTracks(*edit))
        for (auto* clip : track->getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*>(clip); wave && !inAraState(*wave))
            {
                const auto plan = stretchPlanOf(*wave);
                if (plan.markers.empty() && std::abs(plan.ratio - 1.0) <= 1.0e-6) continue;
                if (!follows(*wave)) { ++change.ownMode; continue; }
                ++change.following;
                syncWarp(*wave);
                if (expectedWarpReference(*wave) != wave->state[te::IDs::source].toString()) ++change.preparing;
            }
    return change;
}

juce::Result ProjectSession::setTrackStretchMode(const std::vector<juce::ValueTree>& tracks, std::optional<stretch::Mode> mode, StretchModeChange* change)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Tracks cannot change stretch mode while recording.");
    std::vector<juce::ValueTree> chosen;
    for (const auto& track : tracks)
        if (track.isValid() && dynamic_cast<te::AudioTrack*>(te::findTrackForState(*edit, track))) chosen.push_back(track);
    if (chosen.empty()) return juce::Result::fail("Select a track.");
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Set track stretch mode");
    for (const auto& track : chosen) writeMode(track, mode, &history);
    const auto result = reprepare([&chosen](const te::WaveAudioClip& wave)
    {
        return !modeIn(wave.state) && std::find(chosen.begin(), chosen.end(), wave.state.getParent()) != chosen.end();
    });
    if (change) *change = result;
    // Parts on other tracks are not this change's: count only those on the chosen tracks.
    if (change)
    {
        change->ownMode = 0;
        for (const auto& track : chosen)
            for (const auto clip : track)
                if (modeIn(clip))
                    if (auto* wave = findAudioPart(clip); wave && !inAraState(*wave))
                        if (const auto plan = stretchPlanOf(*wave); !plan.markers.empty() || std::abs(plan.ratio - 1.0) > 1.0e-6) ++change->ownMode;
    }
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setProjectStretchMode(stretch::Mode mode, StretchModeChange* change)
{
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("The project cannot change stretch mode while recording.");
    if (projectStretchMode() == mode && edit->state.hasProperty(stretchModeId)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Set project stretch mode");
    writeMode(edit->state, mode, &history);
    const auto result = reprepare([](const te::WaveAudioClip& wave) { return !modeIn(wave.state) && !modeIn(wave.state.getParent()); });
    if (change) *change = result;
    modified = true;
    return juce::Result::ok();
}
}


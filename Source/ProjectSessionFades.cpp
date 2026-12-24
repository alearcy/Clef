#include "ProjectSession.h"
#include "AudioFades.h"
#include <map>
#include <set>

// D70 fades and crossfades on audio parts. A fade is Tracktion's own clip fade (seconds and curve), so playback,
// render, copy, split and save carry it. A crossfade is the pair of fades two overlapping parts on one track
// get across exactly their overlap; each part remembers the overlap it last crossfaded at its start and at its
// end, so an edit that leaves an overlap unchanged keeps it as it is (a removed crossfade stays summed) and one
// that changes it turns the crossfade on again. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
const juce::Identifier crossfadeInID { "composerCrossfadeIn" }, crossfadeOutID { "composerCrossfadeOut" };
constexpr double epsilon = 1.0e-6;
constexpr auto equalPower = te::AudioFadeCurve::convex, equalGain = te::AudioFadeCurve::linear;

// The audio part this one crossfades with at its start (the earlier part reaching furthest into it) and at its
// end (the later part starting earliest inside it). A part lying wholly inside another crossfades with neither.
struct Overlap
{
    double in = 0, out = 0;
    te::WaveAudioClip* before = nullptr;
    te::WaveAudioClip* after = nullptr;
};
// An audio part's place in seconds on its track: the arrangement's, or a move preview's.
struct Span
{
    te::WaveAudioClip* part = nullptr;
    double start = 0, end = 0;
};
Overlap overlapAmong(const std::vector<Span>& spans, const te::WaveAudioClip* self, double start, double end)
{
    Overlap result;
    double furthest = start, earliest = end;
    for (const auto& other : spans)
    {
        if (other.part == self) continue;
        const auto s = other.start, e = other.end;
        if (s < start - epsilon && e > start + epsilon && e < end - epsilon && e > furthest) { furthest = e; result.before = other.part; }
        if (s > start + epsilon && s < end - epsilon && e > end + epsilon && s < earliest) { earliest = s; result.after = other.part; }
    }
    if (result.before) result.in = furthest - start;
    if (result.after) result.out = end - earliest;
    return result;
}
Overlap overlapOf(const te::WaveAudioClip& part)
{
    auto* track = part.getClipTrack();
    // D106: a muted part plays nothing, so it neither overlaps nor crossfades a part over it. D76: a host's
    // segments are its comp, never parts of their own.
    if (!track || part.isMuted() || part.state.hasProperty(audioTakes::segmentOfID)) return {};
    std::vector<Span> spans;
    for (auto* item : track->getClips())
        if (auto* other = dynamic_cast<te::WaveAudioClip*>(item); other && !other->isMuted() && !other->state.hasProperty(audioTakes::segmentOfID))
            spans.push_back({ other, other->getPosition().getStart().inSeconds(), other->getPosition().getEnd().inSeconds() });
    return overlapAmong(spans, &part, part.getPosition().getStart().inSeconds(), part.getPosition().getEnd().inSeconds());
}
// The fade at an edge whose overlap is now `now` and last crossfaded at `remembered`: kept while the overlap is
// the remembered one (a removed crossfade stays summed), the overlap's length when it changed (Equal power when
// it is new), none once the overlap ended (the fades that formed its crossfade go with it).
struct EdgeFade
{
    double seconds = 0;
    te::AudioFadeCurve::Type shape = equalPower;
};
EdgeFade followOverlap(double remembered, double now, EdgeFade fade)
{
    if (now <= epsilon) return remembered <= epsilon ? fade : EdgeFade { 0, fade.shape };
    if (std::abs(remembered - now) <= epsilon) return fade;
    return { now, remembered <= epsilon ? equalPower : fade.shape };
}
// Both fades clamped to the part's length, scaled down together only when they cannot both fit.
std::pair<double, double> fitFades(double length, double in, double out)
{
    in = std::clamp(in, 0.0, length);
    out = std::clamp(out, 0.0, length);
    if (in + out > length && in + out > 0)
    {
        const auto scale = length / (in + out);
        in *= scale;
        out *= scale;
    }
    return { in, out };
}
// Writes both fades without Tracktion's proportional rescale (which would shorten the other one).
void writeFades(te::AudioClipBase& part, double in, double out)
{
    std::tie(in, out) = fitFades(part.getPosition().getLength().inSeconds(), in, out);
    if (std::abs(part.getFadeIn().inSeconds() - in) < 1.0e-9 && std::abs(part.getFadeOut().inSeconds() - out) < 1.0e-9) return;
    part.setFadeIn({});
    part.setFadeOut(te::TimeDuration::fromSeconds(out));
    part.setFadeIn(te::TimeDuration::fromSeconds(in));
}
void setShape(te::AudioClipBase& part, bool fadeIn, te::AudioFadeCurve::Type shape)
{
    if ((fadeIn ? part.getFadeInType() : part.getFadeOutType()) == shape) return;
    if (fadeIn) part.setFadeInType(shape); else part.setFadeOutType(shape);
}
te::AudioFadeCurve::Type crossfadeShape(te::AudioFadeCurve::Type shape) { return shape == equalGain ? equalGain : equalPower; }
}

//==============================================================================
void ProjectSession::writeAudioFades(te::AudioClipBase& part, double in, double out) { writeFades(part, in, out); }
void ProjectSession::describeFades(AudioPartView& view, const te::WaveAudioClip& part) const
{
    view.fadeInSeconds = part.getFadeIn().inSeconds();
    view.fadeOutSeconds = part.getFadeOut().inSeconds();
    view.fadeInShape = part.getFadeInType();
    view.fadeOutShape = part.getFadeOutType();
    // An overlap compares the part with every other part of its track, and a view is asked on every paint: with
    // the hundreds of pieces a Slice leaves on one track that is the paint. Kept until the edit changes.
    const auto read = [&part] { const auto overlap = overlapOf(part); return std::pair { overlap.in, overlap.out }; };
    auto seconds = std::pair { 0.0, 0.0 };
    if (!juce::MessageManager::existsAndIsCurrentThread()) seconds = read();
    else
    {
        if (const auto generation = editGeneration(); overlapsGeneration != generation)
        {
            overlapsRead.clear();
            overlapsGeneration = generation;
        }
        const auto [found, added] = overlapsRead.try_emplace(&part);
        if (added) found->second = read();
        seconds = found->second;
    }
    view.overlapInSeconds = seconds.first;
    view.overlapOutSeconds = seconds.second;
}
void ProjectSession::reconcileCrossfades()
{
    auto* history = &edit->getUndoManager();
    for (auto* track : channelTracks(*edit))
        for (auto* item : track->getClips())
        {
            auto* part = dynamic_cast<te::WaveAudioClip*>(item);
            if (!part || part->state.hasProperty(audioTakes::segmentOfID)) continue;
            const auto overlap = overlapOf(*part);
            bool changed = false;
            const auto follow = [&](const juce::Identifier& id, double now, bool fadeIn)
            {
                const auto remembered = static_cast<double>(part->state.getProperty(id, 0.0));
                const EdgeFade was { (fadeIn ? part->getFadeIn() : part->getFadeOut()).inSeconds(), fadeIn ? part->getFadeInType() : part->getFadeOutType() };
                const auto next = followOverlap(remembered, now, was);
                if (now <= epsilon) { if (remembered > epsilon) part->state.removeProperty(id, history); }
                else if (std::abs(remembered - now) > epsilon) part->state.setProperty(id, now, history);
                if (std::abs(next.seconds - was.seconds) > 1.0e-9 || std::abs(remembered - now) > epsilon) changed = true;
                setShape(*part, fadeIn, next.shape);
                return next.seconds;
            };
            const auto in = follow(crossfadeInID, overlap.in, true);
            const auto out = follow(crossfadeOutID, overlap.out, false);
            if (changed) writeFades(*part, in, out);
        }
    // D76: every host's segments follow its new place, length, fades and mute.
    reconcileAudioTakes(history);
}
std::unordered_map<juce::String, ProjectSession::AudioPartView> ProjectSession::audioPartsMoved(
    const std::vector<juce::ValueTree>& moving, int trackOffset, double beatOffset) const
{
    // Where every part would be: moved parts by the offsets (their length in seconds kept, as moveParts does).
    struct Placed
    {
        int track;
        Span span;
    };
    std::vector<Placed> placed;
    std::map<int, std::vector<Span>> spans; // by destination track; a muted part crossfades with nothing
    std::set<int> touched;
    const auto tracks = channelTracks(*edit);
    for (int index = 0; index < tracks.size(); ++index)
        for (auto* item : tracks[index]->getClips())
        {
            auto* part = dynamic_cast<te::WaveAudioClip*>(item);
            if (!part || part->state.hasProperty(audioTakes::segmentOfID)) continue;
            int track = index;
            auto start = part->getPosition().getStart();
            if (std::find(moving.begin(), moving.end(), part->state) != moving.end())
            {
                track += trackOffset;
                start = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(edit->tempoSequence.toBeats(start).inBeats() + beatOffset));
                touched.insert(index);
                touched.insert(track);
            }
            const Span span { part, start.inSeconds(), start.inSeconds() + part->getPosition().getLength().inSeconds() };
            placed.push_back({ track, span });
            if (!part->isMuted()) spans[track].push_back(span);
        }
    std::unordered_map<juce::String, AudioPartView> result;
    for (const auto& [track, self] : placed)
    {
        if (!touched.count(track)) continue;
        auto view = audioPart(self.part->state);
        if (!view) continue;
        const auto overlap = overlapAmong(spans[track], self.part, self.start, self.end);
        const auto in = followOverlap(self.part->state.getProperty(crossfadeInID, 0.0), overlap.in, { view->fadeInSeconds, view->fadeInShape });
        const auto out = followOverlap(self.part->state.getProperty(crossfadeOutID, 0.0), overlap.out, { view->fadeOutSeconds, view->fadeOutShape });
        std::tie(view->fadeInSeconds, view->fadeOutSeconds) = (in.seconds != view->fadeInSeconds || out.seconds != view->fadeOutSeconds)
            ? fitFades(view->lengthSeconds, in.seconds, out.seconds) : std::make_pair(view->fadeInSeconds, view->fadeOutSeconds);
        view->fadeInShape = in.shape;
        view->fadeOutShape = out.shape;
        view->overlapInSeconds = overlap.in;
        view->overlapOutSeconds = overlap.out;
        view->startSeconds = self.start;
        result.emplace(self.part->state[te::IDs::id].toString(), *view);
    }
    return result;
}
void ProjectSession::adoptCrossfades(te::Edit& target)
{
    // Overlaps saved before D70 summed: remembered as they are, with no fade, so they keep sounding that way
    // until an edit changes them. Not an edit: no undo step, the document is not modified.
    for (auto* track : channelTracks(target)) sumOverlaps(*track, nullptr);
}
void ProjectSession::sumOverlaps(te::AudioTrack& track, juce::UndoManager* history)
{
    for (auto* item : track.getClips())
        if (auto* part = dynamic_cast<te::WaveAudioClip*>(item); part && !part->state.hasProperty(audioTakes::segmentOfID))
        {
            const auto overlap = overlapOf(*part);
            if (overlap.in > epsilon && !part->state.hasProperty(crossfadeInID)) part->state.setProperty(crossfadeInID, overlap.in, history);
            if (overlap.out > epsilon && !part->state.hasProperty(crossfadeOutID)) part->state.setProperty(crossfadeOutID, overlap.out, history);
        }
}

//==============================================================================
juce::Result ProjectSession::setAudioFade(const juce::ValueTree& identity, bool fadeIn, double seconds)
{
    return setAudioFades({ identity }, fadeIn, seconds);
}
juce::Result ProjectSession::setAudioFades(const std::vector<juce::ValueTree>& identities, bool fadeIn, double seconds)
{
    if (!std::isfinite(seconds)) return juce::Result::fail("Invalid fade length.");
    struct Change { te::WaveAudioClip* part; double in, out; bool isNew; };
    std::vector<Change> changes;
    bool audio = false, free = false;
    for (const auto& identity : identities)
    {
        auto* part = findAudioPart(identity);
        if (!part) continue;
        audio = true;
        const auto overlap = overlapOf(*part);
        if ((fadeIn ? overlap.in : overlap.out) > epsilon) continue;
        free = true;
        const auto length = part->getPosition().getLength().inSeconds();
        auto in = part->getFadeIn().inSeconds(), out = part->getFadeOut().inSeconds();
        auto& fade = fadeIn ? in : out;
        const auto previous = fade;
        // The dragged fade stops at the other one.
        fade = std::clamp(seconds, 0.0, std::max(0.0, length - (fadeIn ? out : in)));
        if (std::abs(fade - previous) >= 1.0e-9) changes.push_back({ part, in, out, previous <= 0 && fade > 0 });
    }
    if (!audio) return juce::Result::fail("Only audio parts have fades.");
    if (!free) return juce::Result::fail("A crossfade lasts as long as the overlap: move or trim the parts to change it.");
    if (changes.empty()) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction(fadeIn ? "Fade in" : "Fade out");
    for (const auto& change : changes)
    {
        if (change.isNew) setShape(*change.part, fadeIn, equalPower); // a new fade is Convex
        writeFades(*change.part, change.in, change.out);
    }
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::hasAudioFade(const std::vector<juce::ValueTree>& identities, FadeEdge edge) const
{
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity))
        {
            const auto overlap = overlapOf(*part);
            if (edge == FadeEdge::crossfade && ((overlap.in > epsilon && part->getFadeIn().inSeconds() > 0)
                                                || (overlap.out > epsilon && part->getFadeOut().inSeconds() > 0))) return true;
            if (edge == FadeEdge::in && overlap.in <= epsilon && part->getFadeIn().inSeconds() > 0) return true;
            if (edge == FadeEdge::out && overlap.out <= epsilon && part->getFadeOut().inSeconds() > 0) return true;
        }
    return false;
}
std::optional<te::AudioFadeCurve::Type> ProjectSession::audioFadeShape(const std::vector<juce::ValueTree>& identities, FadeEdge edge) const
{
    std::optional<te::AudioFadeCurve::Type> shared;
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity); part && hasAudioFade({ identity }, edge))
        {
            const auto overlap = overlapOf(*part);
            const auto shape = edge == FadeEdge::in ? part->getFadeInType()
                             : edge == FadeEdge::out ? part->getFadeOutType()
                             : crossfadeShape(overlap.in > epsilon && part->getFadeIn().inSeconds() > 0 ? part->getFadeInType() : part->getFadeOutType());
            if (shared && *shared != shape) return std::nullopt;
            shared = shape;
        }
    return shared;
}
juce::Result ProjectSession::setAudioFadeShape(const std::vector<juce::ValueTree>& identities, FadeEdge edge, te::AudioFadeCurve::Type shape)
{
    if (edge == FadeEdge::crossfade && shape != equalPower && shape != equalGain)
        return juce::Result::fail("A crossfade is Equal power or Equal gain.");
    if (!hasAudioFade(identities, edge))
        return juce::Result::fail(edge == FadeEdge::in ? "Select an audio part with a fade in."
                                : edge == FadeEdge::out ? "Select an audio part with a fade out."
                                                        : "Select an audio part with a crossfade.");
    if (audioFadeShape(identities, edge) == shape) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction(edge == FadeEdge::crossfade ? "Crossfade shape" : edge == FadeEdge::in ? "Fade in shape" : "Fade out shape");
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity); part && hasAudioFade({ identity }, edge))
        {
            if (edge != FadeEdge::crossfade) { setShape(*part, edge == FadeEdge::in, shape); continue; }
            // Both sides of each of its crossfades.
            const auto overlap = overlapOf(*part);
            if (overlap.in > epsilon && part->getFadeIn().inSeconds() > 0)
            {
                setShape(*part, true, shape);
                setShape(*overlap.before, false, shape);
            }
            if (overlap.out > epsilon && part->getFadeOut().inSeconds() > 0)
            {
                setShape(*part, false, shape);
                setShape(*overlap.after, true, shape);
            }
        }
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setCrossfadeShape(const juce::ValueTree& identity, te::AudioFadeCurve::Type shape)
{
    auto* part = findAudioPart(identity);
    const auto overlap = part ? overlapOf(*part) : Overlap {};
    if (!part || overlap.in <= epsilon || part->getFadeIn().inSeconds() <= 0) return juce::Result::fail("That part has no crossfade at its start.");
    shape = crossfadeShape(shape);
    if (part->getFadeInType() == shape && overlap.before->getFadeOutType() == shape) return juce::Result::ok();
    edit->getUndoManager().beginNewTransaction("Crossfade shape");
    setShape(*part, true, shape);
    setShape(*overlap.before, false, shape);
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
std::vector<juce::ValueTree> ProjectSession::playheadFadeParts() const
{
    auto result = selectedArrangementParts();
    if (trackSelection.size() < 2) return result;
    for (const auto& part : parts())
        if (part.audio && std::find(trackSelection.begin(), trackSelection.end(), trackIdentity(part.track)) != trackSelection.end()
            && !partFrozen(part.identity) && std::find(result.begin(), result.end(), part.identity) == result.end())
            result.push_back(part.identity);
    return result;
}
bool ProjectSession::canFadeToPlayhead(bool fadeIn) const
{
    const auto now = secondsAtBeat(positionInBeats());
    for (const auto& identity : playheadFadeParts())
        if (auto* part = findAudioPart(identity))
        {
            const auto position = part->getPosition();
            const auto overlap = overlapOf(*part);
            if (now > position.getStart().inSeconds() + epsilon && now < position.getEnd().inSeconds() - epsilon
                && (fadeIn ? overlap.in : overlap.out) <= epsilon) return true;
        }
    return false;
}
juce::Result ProjectSession::fadeToPlayhead(bool fadeIn)
{
    if (!canFadeToPlayhead(fadeIn)) return juce::Result::fail("Put the playhead inside a selected audio part.");
    const auto now = secondsAtBeat(positionInBeats());
    edit->getUndoManager().beginNewTransaction(fadeIn ? "Fade in to playhead" : "Fade out from playhead");
    for (const auto& identity : playheadFadeParts())
        if (auto* part = findAudioPart(identity))
        {
            const auto position = part->getPosition();
            const auto start = position.getStart().inSeconds(), end = position.getEnd().inSeconds();
            const auto overlap = overlapOf(*part);
            if (now <= start + epsilon || now >= end - epsilon || (fadeIn ? overlap.in : overlap.out) > epsilon) continue;
            auto in = part->getFadeIn().inSeconds(), out = part->getFadeOut().inSeconds();
            if (fadeIn)
            {
                if (in <= 0) setShape(*part, true, equalPower);
                in = now - start;
                out = std::min(out, end - now); // the fade out shortens to make room
            }
            else
            {
                if (out <= 0) setShape(*part, false, equalPower);
                out = end - now;
                in = std::min(in, now - start);
            }
            writeFades(*part, in, out);
        }
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
bool ProjectSession::canRemoveAudioFades(const std::vector<juce::ValueTree>& identities) const
{
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity); part && (part->getFadeIn().inSeconds() > 0 || part->getFadeOut().inSeconds() > 0))
            return true;
    return false;
}
juce::Result ProjectSession::removeAudioFades(const std::vector<juce::ValueTree>& identities)
{
    if (!canRemoveAudioFades(identities)) return juce::Result::fail("No fades to remove.");
    edit->getUndoManager().beginNewTransaction("Remove fades");
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity))
        {
            // The other side of each crossfade goes too; the overlaps stay remembered, so they sum.
            const auto overlap = overlapOf(*part);
            if (overlap.in > epsilon) writeFades(*overlap.before, overlap.before->getFadeIn().inSeconds(), 0);
            if (overlap.out > epsilon) writeFades(*overlap.after, 0, overlap.after->getFadeOut().inSeconds());
            writeFades(*part, 0, 0);
        }
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
juce::Result ProjectSession::crossfadeAudioParts(const std::vector<juce::ValueTree>& identities)
{
    // Pairs of consecutive selected audio parts on each track, in time order.
    std::map<te::ClipTrack*, std::vector<te::WaveAudioClip*>> byTrack;
    for (const auto& identity : identities)
        if (auto* part = findAudioPart(identity); part && part->getClipTrack()) byTrack[part->getClipTrack()].push_back(part);
    struct Plan { te::WaveAudioClip* first; te::WaveAudioClip* second; double extendFirst = 0, extendSecond = 0, overlap = 0; };
    std::vector<Plan> plans;
    const auto half = crossfadeSelectedSeconds / 2;
    for (auto& [track, parts] : byTrack)
    {
        std::sort(parts.begin(), parts.end(), [](auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        for (size_t i = 1; i < parts.size(); ++i)
        {
            auto* first = parts[i - 1];
            auto* second = parts[i];
            const auto a = first->getPosition(), b = second->getPosition();
            if (b.getEnd() <= a.getEnd() + te::TimeDuration::fromSeconds(epsilon))
                return juce::Result::fail("A part lying inside another does not crossfade.");
            const auto overlap = (a.getEnd() - b.getStart()).inSeconds();
            if (overlap < -epsilon) return juce::Result::fail("The parts do not touch.");
            Plan plan { first, second };
            if (overlap > epsilon) plan.overlap = overlap;
            else
            {
                // Each part grows over the other by what its file has beyond the edge, up to half the length.
                const auto missingFirst = mediaMissing(first->state[te::IDs::source].toString());
                const auto missingSecond = mediaMissing(second->state[te::IDs::source].toString());
                const auto afterEnd = missingFirst ? 0.0 : (playedLength(*first) - a.getOffset() - a.getLength()).inSeconds(); // D71: stretched time
                const auto beforeStart = missingSecond ? 0.0 : std::min(b.getOffset().inSeconds(), b.getStart().inSeconds());
                plan.extendFirst = std::clamp(afterEnd, 0.0, half);
                plan.extendSecond = std::clamp(beforeStart, 0.0, half);
                if (plan.extendFirst + plan.extendSecond <= epsilon) return juce::Result::fail("No audio beyond the edge to crossfade.");
            }
            plans.push_back(plan);
        }
    }
    if (plans.empty()) return juce::Result::fail("Select two touching or overlapping audio parts on one track.");
    stop();
    auto* history = &edit->getUndoManager();
    history->beginNewTransaction("Crossfade parts");
    for (const auto& plan : plans)
    {
        if (plan.overlap > 0)
        {
            // An existing overlap: its crossfade on again (a removed one), at the shape it had.
            writeFades(*plan.second, plan.overlap, plan.second->getFadeOut().inSeconds());
            writeFades(*plan.first, plan.first->getFadeIn().inSeconds(), plan.overlap);
            plan.second->state.setProperty(crossfadeInID, plan.overlap, history);
            plan.first->state.setProperty(crossfadeOutID, plan.overlap, history);
            continue;
        }
        const auto a = plan.first->getPosition(), b = plan.second->getPosition();
        const auto extendFirst = te::TimeDuration::fromSeconds(plan.extendFirst), extendSecond = te::TimeDuration::fromSeconds(plan.extendSecond);
        plan.first->setPosition({ { a.getStart(), a.getEnd() + extendFirst }, a.getOffset() });
        plan.second->setPosition({ { b.getStart() - extendSecond, b.getEnd() }, b.getOffset() - extendSecond });
    }
    reconcileCrossfades(); // the new overlaps crossfade at Equal power
    reconcileAudioTakes(&edit->getUndoManager()); // D76: a host's edge fades reach its segments
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
bool ProjectSession::antiClickFades() const { return audioFades::antiClick.load(); }
juce::Result ProjectSession::setAntiClickFades(bool enabled)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    properties.setValue(audioFades::settingKey, enabled);
    properties.saveIfNeeded();
    if (audioFades::antiClick.exchange(enabled) != enabled) edit->restartPlayback(); // the graph reads it when built
    return juce::Result::ok();
}
}

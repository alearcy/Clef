#include "ProjectSession.h"
#include "RandomColours.h"
#include "StereoWidthPlugin.h"
#include "ChannelMutePlugin.h"
#include "TrackRouting.h"
#include "ParameterAction.h"
#include "LinkedTracks.h"
#include <set>

// D61: track automation. Tracktion owns the curves (in each parameter's state) and their undo
// history; this file names parameters by stable keys, converts beats and normalised values, and
// keeps the lane view state on the track.
namespace te = tracktion;

namespace composer
{
stereoWidth::StereoWidthPlugin* ensureWidthStage(te::AudioTrack&);
channelMute::ChannelMutePlugin* findMuteStage(te::AudioTrack&);
channelMute::ChannelMutePlugin* ensureMuteStage(te::AudioTrack&);

namespace
{
const juce::Identifier lanesType { "COMPOSERAUTOLANES" }, laneType { "LANE" }, keyID { "key" }, heightID { "height" },
    colourID { "colour" }, hiddenID { "hidden" }, regionID { "region" },
    shownID { "composerAutomationShown" };
const juce::String volumeKey { "channel/volume" }, panKey { "channel/pan" }, widthKey { "channel/width" }, muteKey { "channel/mute" };

juce::String keyOf(const te::AutomatableParameter& parameter)
{
    return parameter.automatableEditElement.itemID.toString() + "/" + parameter.paramID;
}

stereoWidth::StereoWidthPlugin* findWidth(te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* stage = dynamic_cast<stereoWidth::StereoWidthPlugin*>(plugin)) return stage;
    return nullptr;
}

bool isDiscrete(const te::AutomatableParameter& parameter)
{
    if (parameter.isDiscrete()) return true;
    const auto& range = parameter.valueRange;
    return range.interval > 0.0f && (range.end - range.start) / range.interval <= 64.0f;
}

// D151: a linked track offers only what is in its Plugin slot, its MIDI nodes; the rest waits until it is unlinked.
bool inSlot(const te::Plugin& plugin) { return static_cast<bool>(plugin.state["composerInstrument"]); }

// Visits the parameters a channel offers besides its own volume, pan, width and mute, in chain order:
// sends, then each insert (or the instrument), a rack's macros before its nodes. Unnamed visits pass empty
// group and name: an instrument can hold thousands of parameters, and building their names costs.
template <bool named = true, typename Visit>
void forEachChainParameter(te::AudioTrack& track, Visit&& visit, bool slotOnly = false)
{
    const auto text = [](auto&& make) { if constexpr (named) return juce::String(make()); else return juce::String(); };
    for (auto* plugin : track.pluginList)
    {
        if (slotOnly && !inSlot(*plugin)) continue;
        if (auto* send = dynamic_cast<te::AuxSendPlugin*>(plugin))
        {
            // A D58 sidechain feed is routing, not a send the composer mixes.
            if (sidechain::tagged(send->state)) continue;
            if (auto parameter = send->getAutomatableParameterByID("send level"))
                visit(juce::String("Sends"), text([&] { return send->getBusName() + juce::String::fromUTF8(" \xe2\x80\xba Level"); }), *parameter);
        }
        else if (auto* external = dynamic_cast<te::ExternalPlugin*>(plugin))
        {
            for (auto* parameter : external->getAutomatableParameters())
                visit(text([&] { return external->getName(); }), text([&] { return parameter->getParameterName(); }), *parameter);
        }
        else if (auto* rack = dynamic_cast<te::RackInstance*>(plugin); rack != nullptr && rack->type != nullptr)
        {
            const auto group = text([&] { return rack->type->rackName.get(); });
            for (auto* macro : rack->type->getMacroParameters())
                visit(group, text([&] { return juce::String::fromUTF8("Macro \xe2\x80\xba ") + macro->getParameterName(); }), *macro);
            for (auto* node : rack->type->getPlugins())
                for (auto* parameter : node->getAutomatableParameters())
                    visit(group, text([&] { return node->getName() + juce::String::fromUTF8(" \xe2\x80\xba ") + parameter->getParameterName(); }), *parameter);
        }
    }
}

juce::ValueTree lanesOf(const juce::ValueTree& track) { return track.getChildWithName(lanesType); }

// D61.2: a part's Region curve for a parameter is the absolute curve of Tracktion's clip curve modifier
// aimed at it. Its points are in the part's content beats.
te::AutomationCurveModifier* regionModifier(te::Clip& clip, const te::AutomatableParameter& parameter, bool create)
{
    auto* list = clip.getAutomationCurveList(create);
    if (list == nullptr) return nullptr;
    for (auto& item : list->getItems())
        if (te::getParameter(*item).get() == &parameter) return item.get();
    return create ? list->addCurve(parameter).get() : nullptr;
}
te::AutomationCurve& absoluteCurve(te::AutomationCurveModifier& modifier) { return modifier.getCurve(te::CurveModifierType::absolute).curve; }

// Every Region curve aimed at the parameter on the track's parts.
std::vector<te::AutomationCurveModifier*> regionModifiers(te::AudioTrack& track, const te::AutomatableParameter& parameter)
{
    std::vector<te::AutomationCurveModifier*> result;
    for (auto* clip : track.getClips())
        if (auto* modifier = regionModifier(*clip, parameter, false); modifier != nullptr && absoluteCurve(*modifier).getNumPoints() > 0)
            result.push_back(modifier);
    return result;
}

// The parameters of a track with Region points, for the "automated" marks.
std::set<const te::AutomatableParameter*> regionParameters(te::AudioTrack& track)
{
    std::set<const te::AutomatableParameter*> result;
    for (auto* clip : track.getClips())
        if (auto* list = clip->getAutomationCurveList(false))
            for (auto& item : list->getItems())
                if (absoluteCurve(*item).getNumPoints() > 0)
                    if (auto parameter = te::getParameter(*item)) result.insert(parameter.get());
    return result;
}

// Tracktion's bypass test passes while any of a modifier's three curves is live, so R gates all three.
void bypassRegion(te::AutomationCurveModifier& modifier, bool bypass, juce::UndoManager* history)
{
    for (auto type : { te::CurveModifierType::absolute, te::CurveModifierType::relative, te::CurveModifierType::scale })
    {
        auto state = modifier.getCurve(type).curve.state;
        if (bypass) state.setProperty(te::IDs::bypass, true, history);
        else state.removeProperty(te::IDs::bypass, history);
    }
}

bool isSteps(const juce::String& key, const te::AutomatableParameter& parameter) { return key == "channel/mute" || isDiscrete(parameter); }

// One curve rewritten from lane points (sorted; values normalised; steps snapped and held).
void writeCurve(te::AutomationCurve& curve, te::AutomatableParameter& parameter, bool steps, std::vector<ProjectSession::AutomationPoint> points,
                const std::function<te::EditPosition(double)>& at, juce::UndoManager& history)
{
    std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    const auto real = [&](double normalised)
    {
        auto value = parameter.valueRange.convertFrom0to1(static_cast<float>(juce::jlimit(0.0, 1.0, normalised)));
        if (steps) value = parameter.valueRange.snapToLegalValue(value);
        return value;
    };
    curve.clear(&history);
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto& point = points[i];
        // Steps hold until the next point: the jump is a pair of points at one position.
        if (steps && i > 0 && !juce::approximatelyEqual(real(points[i - 1].value), real(point.value)))
            curve.addPoint(at(point.beat), real(points[i - 1].value), 0.0f, &history);
        curve.addPoint(at(point.beat), real(point.value), steps ? 0.0f : static_cast<float>(juce::jlimit(-1.0, 1.0, point.curve)), &history);
    }
}

std::vector<ProjectSession::AutomationPoint> readCurve(const te::AutomationCurve& curve, const te::AutomatableParameter& parameter, bool steps,
                                                       const std::function<double(te::EditPosition)>& beatOf)
{
    std::vector<ProjectSession::AutomationPoint> result;
    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        const auto beat = beatOf(curve.getPointPosition(i));
        // A step is stored as two points at one position (old value, new value): keep the new one.
        if (steps && i + 1 < curve.getNumPoints() && std::abs(beatOf(curve.getPointPosition(i + 1)) - beat) < 1.0e-6) continue;
        result.push_back({ beat, juce::jlimit(0.0, 1.0, static_cast<double>(parameter.valueRange.convertTo0to1(curve.getPointValue(i)))),
                           steps ? 0.0 : static_cast<double>(curve.getPointCurve(i)) });
    }
    return result;
}

double contentBeat(te::EditPosition position, const te::TempoSequence& tempo) { return te::toBeats(position, tempo).inBeats(); }

// Simplify: drops the points the curve does not need. Steps keep only their changes; a continuous
// curve keeps its ends, every bent segment, and (Douglas-Peucker on the value) each point that strays
// more than `tolerance` from the straight line between the points kept around it.
std::vector<ProjectSession::AutomationPoint> simplified(const std::vector<ProjectSession::AutomationPoint>& points, bool steps, double tolerance)
{
    if (points.size() < 3) return points;
    std::vector<ProjectSession::AutomationPoint> result;
    if (steps)
    {
        for (const auto& point : points)
            if (result.empty() || std::abs(point.value - result.back().value) > 1.0e-6) result.push_back(point);
        return result;
    }
    const auto n = points.size();
    std::vector<bool> keep(n, false);
    keep.front() = keep.back() = true;
    for (size_t i = 0; i + 1 < n; ++i)
        if (std::abs(points[i].curve) > 1.0e-6) keep[i] = keep[i + 1] = true;
    const std::function<void(size_t, size_t)> split = [&](size_t a, size_t b)
    {
        double worst = tolerance;
        size_t at = 0;
        for (size_t i = a + 1; i < b; ++i)
        {
            const auto span = points[b].beat - points[a].beat;
            const auto line = span <= 1.0e-9 ? points[a].value
                            : points[a].value + (points[b].value - points[a].value) * (points[i].beat - points[a].beat) / span;
            if (const auto d = std::abs(points[i].value - line); d > worst) { worst = d; at = i; }
        }
        if (at == 0) return;
        keep[at] = true;
        split(a, at);
        split(at, b);
    };
    for (size_t a = 0, b = 1; b < n; ++b)
        if (keep[b]) { split(a, b); a = b; }
    for (size_t i = 0; i < n; ++i) if (keep[i]) result.push_back(points[i]);
    return result;
}

// D62: a curve's value at a lane beat, for the glide's two ends: steps hold, segments are straight
// (a bend is not followed; the glide is short).
double valueAt(const std::vector<ProjectSession::AutomationPoint>& points, double beat, double fallback, bool steps)
{
    if (points.empty()) return fallback;
    if (beat <= points.front().beat) return points.front().value;
    for (size_t i = 1; i < points.size(); ++i)
        if (beat < points[i].beat)
        {
            const auto& a = points[i - 1];
            const auto& b = points[i];
            if (steps || b.beat - a.beat <= 1.0e-9) return a.value;
            return a.value + (b.value - a.value) * (beat - a.beat) / (b.beat - a.beat);
        }
    return points.back().value;
}

// D62: one recorded run written over a curve. Its points replace the curve from its first beat to
// `end` (the run's last beat plus the glide); the curve's own value comes back at `end`.
// `old` is the value that plays there when the curve has no point of its own.
std::vector<ProjectSession::AutomationPoint> applyRun(std::vector<ProjectSession::AutomationPoint> points,
                                                      const std::vector<ProjectSession::AutomationPoint>& run, double end,
                                                      const std::function<double(double)>& old, bool steps)
{
    if (run.empty()) return points;
    const auto start = run.front().beat, last = run.back().beat;
    end = std::max(end, last);
    const auto curveAt = [&](double beat) { return points.empty() ? old(beat) : valueAt(points, beat, old(beat), steps); };
    const auto anchor = curveAt(start), tail = curveAt(end);
    std::erase_if(points, [&](const auto& p) { return p.beat >= start - 1.0e-9 && p.beat <= end + 1.0e-9; });
    auto written = simplified(run, steps, 0.01);
    if (std::abs(anchor - written.front().value) > 1.0e-4) written.insert(written.begin(), { start, anchor, 0.0 });
    if (end > last + 1.0e-9 || std::abs(tail - written.back().value) > 1.0e-4) written.push_back({ end, tail, 0.0 });
    points.insert(points.end(), written.begin(), written.end());
    std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    return points;
}
}

//==============================================================================
// Hand moves only (a control or a plugin window), reported by Tracktion on the message thread.
// D61 read: while a hand moves an automated parameter its curve is bypassed, so the gesture wins;
// the curve takes over at the end of a channel gesture, or 300 ms after the last move otherwise
// (a plugin window reports no gesture end here). The bypass is never an undo step.
// D62 write pass: from play to stop, a move on a channel in Touch, Latch or Write is kept here as runs
// of (seconds, normalised value), its curves held the same way; at stop the runs land on the lanes'
// curves (Track, or the parts' Region curves) in one undo step. Tracktion's own recorder stays off: it
// ignores rack parameters (no owner track) and Region curves.
struct ProjectSession::AutomationTouch : te::ParameterChangeHandler::Listener, te::AutomatableParameter::Listener, juce::Timer
{
    AutomationTouch(ProjectSession& s, te::Edit& e) : session(s), edit(e)
    {
        edit.getParameterChangeHandler().addListener(*this);
        edit.getAutomationRecordManager().setWritingAutomation(false);
    }
    ~AutomationTouch() override
    {
        stopTimer();
        endPass(false);
        release();
        edit.getParameterChangeHandler().removeListener(*this);
    }

    // Compares addresses only and reads the live candidate it matches, so a parameter that has since been
    // deleted is simply not found.
    std::optional<std::pair<juce::ValueTree, juce::String>> locate(const te::AutomatableParameter* parameter) const
    {
        for (auto* track : channelTracks(edit))
        {
            const auto identity = track->state;
            if (auto* fader = track->getVolumePlugin())
            {
                if (parameter == fader->volParam.get()) return std::pair { identity, volumeKey };
                if (parameter == fader->panParam.get()) return std::pair { identity, panKey };
            }
            if (auto* width = findWidth(*track); width != nullptr && parameter == width->widthParameter.get()) return std::pair { identity, widthKey };
            if (auto* mute = findMuteStage(*track); mute != nullptr && parameter == mute->muteParameter.get()) return std::pair { identity, muteKey };
            te::AutomatableParameter* found = nullptr;
            forEachChainParameter<false>(*track, [&](const juce::String&, const juce::String&, te::AutomatableParameter& candidate)
            {
                if (found == nullptr && &candidate == parameter) found = &candidate;
            });
            if (found != nullptr) return std::pair { identity, keyOf(*found) };
        }
        return {};
    }
    static juce::String identityOf(const te::AutomatableParameter& parameter) { return parameter.paramID + "@" + parameter.getOwnerID().toString(); }

    void pluginParameterChanged(te::AutomatableParameter& parameter, bool followingAutomation) override
    {
        if (followingAutomation || !juce::MessageManager::getInstance()->isThisTheMessageThread()) return;
        session.lastTouched = &parameter;
        session.lastTouchedIdentity = identityOf(parameter);
        // A plugin can report thousands of changes at once (Kontakt after loading), so the parameter is only
        // looked up when a track writes automation; Last touched is located when it is asked for.
        const auto tracks = channelTracks(edit);
        const bool writing = std::any_of(tracks.begin(), tracks.end(),
                                         [](te::AudioTrack* track) { return track->automationMode.get() != te::AutomationMode::read; });
        const auto where = writing ? locate(&parameter) : std::nullopt;
        if (where)
            if (auto* track = session.resolveTrack(where->first); track != nullptr && track->automationMode.get() != te::AutomationMode::read)
            {
                if (pass) { moved(parameter, where->first, where->second, track->automationMode.get()); return; }
                if (!session.automationRead() && session.isPlaying() && !warned)
                {
                    warned = true;
                    status("Automation read is off: " + session.trackName(where->first) + " not writing");
                }
            }
        hold(parameter);
    }

    // The Track curve and, on the parameter's own track, every part's Region curve (all three of its
    // curves, as R does) that plays now.
    std::vector<juce::ValueTree> liveCurves(te::AutomatableParameter& parameter) const
    {
        std::vector<juce::ValueTree> curves;
        if (parameter.hasAutomationPoints() && !parameter.getCurve().bypass.get()) curves.push_back(parameter.getCurve().state);
        if (!parameter.getModifiers().isEmpty())
            for (auto* track : channelTracks(edit))
                for (auto* modifier : regionModifiers(*track, parameter))
                    if (!absoluteCurve(*modifier).bypass.get())
                        for (auto type : { te::CurveModifierType::absolute, te::CurveModifierType::relative, te::CurveModifierType::scale })
                            curves.push_back(modifier->getCurve(type).curve.state);
        return curves;
    }
    static void bypass(std::vector<juce::ValueTree>& into, std::vector<juce::ValueTree> curves)
    {
        for (auto state : curves)
        {
            if (std::find(into.begin(), into.end(), state) != into.end()) continue;
            into.push_back(state);
            state.setProperty(te::IDs::bypass, true, nullptr);
        }
    }
    static void unbypass(std::vector<juce::ValueTree>& from)
    {
        for (auto state : from) state.removeProperty(te::IDs::bypass, nullptr);
        from.clear();
    }

    void hold(te::AutomatableParameter& parameter)
    {
        lastMove = juce::Time::getMillisecondCounterHiRes();
        if (!edit.getAutomationRecordManager().isReadingAutomation()) return;
        const auto before = held.size();
        bypass(held, liveCurves(parameter));
        if (held.size() > before) startTimer(50);
    }
    bool isHeld(const juce::ValueTree& curveState) const
    {
        if (std::find(held.begin(), held.end(), curveState) != held.end()) return true;
        for (const auto& write : writes)
            if (std::find(write.held.begin(), write.held.end(), curveState) != write.held.end()) return true;
        return false;
    }
    void timerCallback() override
    {
        if (pass) tick();
        if (!held.empty() && !session.channelGesture && juce::Time::getMillisecondCounterHiRes() - lastMove >= 300.0)
        {
            unbypass(held);
        }
        if (!pass && held.empty()) stopTimer();
    }
    // Ends the D61 hand holds and the pass's holds (a save, a curve edit); a pass move holds again.
    void release()
    {
        unbypass(held);
        for (auto& write : writes) unbypass(write.held);
        if (!pass) stopTimer();
    }

    //==========================================================================
    struct Sample { double seconds, value; };
    struct Write
    {
        juce::ValueTree track;
        juce::String key;
        te::AutomatableParameter::Ptr parameter;
        te::AutomationMode mode = te::AutomationMode::touch;
        double original = 0, value = 0, lastMove = 0;
        std::vector<std::vector<Sample>> runs;
        std::vector<juce::ValueTree> held;
        bool open = false, channel = false;
    };

    double now() const
    {
        if (session.automationClock) return session.automationClock();
        auto& transport = edit.getTransport();
        if (auto* context = transport.getCurrentPlaybackContext()) return context->getPosition().inSeconds();
        return transport.getPosition().inSeconds();
    }
    static double normalised(te::AutomatableParameter& parameter)
    {
        return juce::jlimit(0.0, 1.0, static_cast<double>(parameter.valueRange.convertTo0to1(parameter.getCurrentBaseValue())));
    }
    // The value the live curves give at `seconds`, read from the curves: while the music plays the audio thread keeps
    // moving the parameter's own value, earlier or later than this position when the graph has latency.
    double curveValue(te::AutomatableParameter& parameter, double seconds) const
    {
        const auto time = te::TimePosition::fromSeconds(seconds);
        auto value = parameter.getCurrentBaseValue();
        if (parameter.hasAutomationPoints() && !parameter.getCurve().bypass.get()) value = te::getValueAt(parameter, time);
        // A part's Region curve plays over the Track curve while the part does.
        for (auto* track : channelTracks(edit))
            for (auto* clip : track->getClips())
            {
                auto* modifier = clip->getPosition().time.contains(time) ? regionModifier(*clip, parameter, false) : nullptr;
                if (modifier == nullptr) continue;
                auto& curve = absoluteCurve(*modifier);
                if (curve.getNumPoints() > 0 && !curve.bypass.get())
                    value = curve.getValueAt(te::EditPosition(te::BeatPosition::fromBeats(edit.tempoSequence.toBeats(time).inBeats()
                        - clip->getContentStartBeat().inBeats())), value);
            }
        return juce::jlimit(0.0, 1.0, static_cast<double>(parameter.valueRange.convertTo0to1(value)));
    }
    Write* writeFor(const te::AutomatableParameter& parameter)
    {
        for (auto& write : writes) if (write.parameter.get() == &parameter) return &write;
        return nullptr;
    }

    void startPass()
    {
        if (pass) endPass(true);
        warned = false;
        if (!session.automationRead()) return;
        pass = true;
        lastPosition = now();
        for (auto* track : channelTracks(edit))
        {
            const auto mode = track->automationMode.get();
            if (mode == te::AutomationMode::read) continue;
            // The values before the pass: a parameter without a curve returns to it after a touch.
            const auto remember = [this](te::AutomatableParameter& parameter)
            {
                if (originals.count(&parameter) == 0) originals[&parameter] = normalised(parameter);
                // Plugin windows report their gestures: Touch ends with the gesture.
                if (std::find_if(listened.begin(), listened.end(), [&](const auto& p) { return p.get() == &parameter; }) == listened.end())
                {
                    listened.push_back(&parameter);
                    parameter.addListener(this);
                }
            };
            for (const auto& target : session.automationTargets(track->state))
                if (auto* parameter = session.automationParameter(track->state, target.key)) remember(*parameter);
            if (mode != te::AutomationMode::write) continue;
            // Write: every lane of the channel (open, or with a curve) is written from the start.
            std::vector<juce::String> keys;
            for (const auto& lane : session.automationLanes(track->state)) keys.push_back(lane.key);
            for (const auto& target : session.automationTargets(track->state))
                if (target.automated && std::find(keys.begin(), keys.end(), target.key) == keys.end()) keys.push_back(target.key);
            for (const auto& key : keys)
                if (auto* parameter = session.automationParameter(track->state, key))
                {
                    // The value that plays at the start is the one written until the hand moves it.
                    const auto value = curveValue(*parameter, lastPosition);
                    parameter->updateToFollowCurve(te::TimePosition::fromSeconds(lastPosition));
                    auto& write = begin(*parameter, track->state, key, mode);
                    write.value = value;
                    open(write, lastPosition);
                }
        }
        startTimer(50);
    }

    Write& begin(te::AutomatableParameter& parameter, const juce::ValueTree& track, const juce::String& key, te::AutomationMode mode)
    {
        if (auto* write = writeFor(parameter)) return *write;
        Write write;
        write.track = track;
        write.key = key;
        write.parameter = &parameter;
        write.mode = mode;
        write.value = normalised(parameter);
        write.original = originals.count(&parameter) > 0 ? originals[&parameter] : write.value;
        writes.push_back(std::move(write));
        return writes.back();
    }
    void open(Write& write, double seconds)
    {
        write.open = true;
        write.runs.push_back({ { seconds, write.value } });
        write.lastMove = juce::Time::getMillisecondCounterHiRes();
        if (write.parameter != nullptr) bypass(write.held, liveCurves(*write.parameter));
    }
    void close(Write& write, double seconds)
    {
        if (!write.open) return;
        write.open = false;
        auto& run = write.runs.back();
        run.push_back({ std::max(seconds, run.back().seconds), write.value });
        unbypass(write.held);
    }

    void moved(te::AutomatableParameter& parameter, const juce::ValueTree& track, const juce::String& key, te::AutomationMode mode)
    {
        const auto seconds = now();
        follow(seconds);
        auto* existing = writeFor(parameter);
        if (existing == nullptr)
        {
            // A parameter moved without a lane gets a Track lane, opened last.
            bool hasLane = false;
            for (const auto& lane : session.automationLanes(track)) hasLane = hasLane || lane.key == key;
            if (!hasLane && session.addAutomationLane(track, key).wasOk())
                if (const auto target = session.automationTarget(track, key))
                    status(juce::String::fromUTF8("New lane: ") + session.trackName(track) + juce::String::fromUTF8(" \xe2\x80\xba ")
                           + (target->group == "Channel" ? target->name : target->group + juce::String::fromUTF8(" \xe2\x80\xba ") + target->name));
        }
        auto& write = existing != nullptr ? *existing : begin(parameter, track, key, mode);
        const auto value = normalised(parameter);
        if (!write.open)
        {
            write.channel = session.channelGesture;
            open(write, seconds);
        }
        else
        {
            auto& run = write.runs.back();
            // A still hand between moves holds its value.
            if (seconds - run.back().seconds > 0.06) run.push_back({ seconds, write.value });
            if (write.held.empty()) bypass(write.held, liveCurves(parameter));
        }
        write.channel = write.channel || session.channelGesture;
        write.value = value;
        write.runs.back().push_back({ seconds, value });
        write.lastMove = juce::Time::getMillisecondCounterHiRes();
    }

    // Touch ends with the gesture: a channel drag, a plugin window's gesture, otherwise 500 ms after
    // the last move (a MIDI controller, a typed value).
    void channelGestureEnded()
    {
        if (!pass) return;
        const auto seconds = now();
        for (auto& write : writes)
            if (write.open && write.channel && write.mode == te::AutomationMode::touch) close(write, seconds);
    }
    void curveHasChanged(te::AutomatableParameter&) override {}
    void parameterChangeGestureBegin(te::AutomatableParameter& parameter) override { gestures.insert(&parameter); }
    void parameterChangeGestureEnd(te::AutomatableParameter& parameter) override
    {
        gestures.erase(&parameter);
        if (auto* write = writeFor(parameter); write != nullptr && write->open && write->mode == te::AutomationMode::touch && !write->channel)
            close(*write, now());
    }

    // A loop wrap or a locate: each open run ends where the playhead left and goes on where it lands,
    // so a later loop pass overwrites the earlier one.
    void follow(double seconds)
    {
        if (seconds < lastPosition - 0.05)
        {
            auto& transport = edit.getTransport();
            const auto end = transport.looping ? std::max(lastPosition, transport.getLoopRange().getEnd().inSeconds()) : lastPosition;
            for (auto& write : writes)
                if (write.open)
                {
                    close(write, end);
                    open(write, seconds);
                }
            lastPosition = seconds;
        }
        else lastPosition = std::max(lastPosition, seconds);
    }

    void tick()
    {
        // A transport that stopped by itself ends the pass (a test clock leaves that to the test's stop).
        if (!session.isPlaying() && !session.automationClock) { endPass(true); return; }
        const auto seconds = now();
        follow(seconds);
        const auto ms = juce::Time::getMillisecondCounterHiRes();
        for (auto& write : writes)
            if (write.open && write.mode == te::AutomationMode::touch && !write.channel && gestures.count(write.parameter.get()) == 0
                && ms - write.lastMove >= 500.0)
                close(write, seconds);
    }

    // Stop: Latch and Write runs end here, then everything lands in one undo step.
    void endPass(bool commitWrites)
    {
        if (!pass) return;
        pass = false;
        const auto seconds = session.isPlaying() || session.automationClock ? std::max(now(), lastPosition) : lastPosition;
        for (auto& write : writes) close(write, seconds);
        for (auto& parameter : listened) parameter->removeListener(this);
        listened.clear();
        gestures.clear();
        originals.clear();
        auto done = std::move(writes);
        writes.clear();
        if (commitWrites) commit(done);
    }

    // The pass's runs on their lanes: a Track lane's curve, or a Region lane's parts (outside every part
    // nothing is written). A lane whose R was off reads again; Write drops to Latch. One undo step.
    void commit(std::vector<Write>& done)
    {
        std::erase_if(done, [](const Write& write) { return write.runs.empty(); });
        if (done.empty()) return;
        unbypass(held);
        const auto glide = session.automationGlideMs() / 1000.0;
        const auto beatAt = [this](double seconds)
        { return edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(std::max(0.0, seconds))).inBeats(); };
        auto& history = edit.getUndoManager();
        history.beginNewTransaction("Write automation");
        juce::StringArray refused, latched;
        {
            const juce::ScopedValueSetter<bool> batch(session.automationBatch, true);
            for (auto& write : done)
            {
                auto* track = session.resolveTrack(write.track);
                auto* parameter = track != nullptr ? session.automationParameter(write.track, write.key) : nullptr;
                if (parameter == nullptr) continue; // its plugin or send went during the pass
                const bool steps = isSteps(write.key, *parameter);
                const bool reads = session.automationLaneRead(write.track, write.key);
                const auto original = write.original;
                struct Run { std::vector<AutomationPoint> points; double end; };
                std::vector<Run> runs;
                for (const auto& samples : write.runs)
                {
                    Run run;
                    for (const auto& sample : samples) run.points.push_back({ beatAt(sample.seconds), sample.value, 0.0 });
                    run.end = beatAt(samples.back().seconds + glide);
                    runs.push_back(std::move(run));
                }
                auto trackPoints = session.automationPoints(write.track, write.key);
                if (!session.automationLaneRegion(write.track, write.key))
                {
                    for (const auto& run : runs)
                        trackPoints = applyRun(std::move(trackPoints), run.points, run.end, [original](double) { return original; }, steps);
                    session.setAutomationPoints(write.track, write.key, trackPoints, "Write automation");
                }
                else
                {
                    std::vector<std::pair<double, double>> parts;
                    for (auto* clip : track->getClips())
                    {
                        auto* part = dynamic_cast<te::MidiClip*>(clip);
                        if (part == nullptr) continue;
                        const auto from = session.partStartInBeats(*part);
                        const auto to = edit.tempoSequence.toBeats(part->getPosition().getEnd()).inBeats();
                        parts.push_back({ from, to });
                        auto points = session.regionAutomationPoints(part->state, write.key);
                        bool touched = false;
                        for (const auto& run : runs)
                        {
                            const auto start = std::max(run.points.front().beat, from), end = std::min(run.end, to);
                            if (end <= start + 1.0e-9) continue;
                            // The run inside the part, part-local, cut at the part's edges with the values it had there.
                            const auto last = std::min(end, run.points.back().beat);
                            const auto runValue = [&run, original, steps](double beat) { return valueAt(run.points, beat, original, steps); };
                            std::vector<AutomationPoint> local { { start - from, runValue(start), 0.0 } };
                            for (const auto& point : run.points)
                                if (point.beat > start + 1.0e-9 && point.beat < last - 1.0e-9) local.push_back({ point.beat - from, point.value, 0.0 });
                            if (last > start + 1.0e-9) local.push_back({ last - from, runValue(last), 0.0 });
                            const auto old = [&trackPoints, from, original, steps](double beat) { return valueAt(trackPoints, beat + from, original, steps); };
                            points = applyRun(std::move(points), local, end - from, old, steps);
                            touched = true;
                        }
                        if (touched) session.setRegionAutomationPoints(part->state, write.key, points, "Write automation");
                    }
                    for (const auto& run : runs)
                    {
                        auto outside = run.points.back().beat - run.points.front().beat;
                        for (const auto& [from, to] : parts)
                            outside -= std::max(0.0, std::min(to, run.points.back().beat) - std::max(from, run.points.front().beat));
                        if (outside > 1.0e-3)
                            if (const auto target = session.automationTarget(write.track, write.key))
                                refused.addIfNotAlreadyThere(target->name + " on " + session.trackName(write.track));
                    }
                }
                // Writing to a lane whose R was off reads it again.
                if (!reads)
                {
                    if (parameter->hasAutomationPoints()) parameter->getCurve().state.setProperty(te::IDs::bypass, false, &history);
                    for (auto* modifier : regionModifiers(*track, *parameter)) bypassRegion(*modifier, false, &history);
                }
                if (write.mode == te::AutomationMode::write && track->automationMode.get() == te::AutomationMode::write)
                {
                    track->automationMode = te::AutomationMode::latch;
                    latched.addIfNotAlreadyThere(session.trackName(write.track));
                }
            }
        }
        history.beginNewTransaction();
        session.modified = true;
        juce::StringArray lines;
        if (!latched.isEmpty()) lines.add("Write pass ended: " + latched.joinIntoString(", ") + " now in Latch");
        if (!refused.isEmpty()) lines.add("Region automation lives in a part: " + refused.joinIntoString(", ") + " not written outside parts");
        if (!lines.isEmpty()) status(lines.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 ")));
    }

    void status(const juce::String& text) { if (session.onAutomationStatus) session.onAutomationStatus(text); }

    ProjectSession& session;
    te::Edit& edit;
    std::vector<juce::ValueTree> held;
    double lastMove = 0;
    bool pass = false, warned = false;
    double lastPosition = 0;
    std::vector<Write> writes;
    std::vector<te::AutomatableParameter::Ptr> listened;
    std::set<const te::AutomatableParameter*> gestures;
    std::map<const te::AutomatableParameter*, double> originals;
};

te::AutomatableParameter* ProjectSession::automationParameter(const juce::ValueTree& identity, const juce::String& key, bool create) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr || !identity.isValid() || key.isEmpty()) return nullptr;
    if (key == volumeKey || key == panKey)
    {
        auto* fader = track->getVolumePlugin();
        if (fader == nullptr) return nullptr;
        return key == volumeKey ? fader->volParam.get() : fader->panParam.get();
    }
    if (key == widthKey)
    {
        auto* stage = create ? ensureWidthStage(*track) : findWidth(*track);
        return stage != nullptr ? stage->widthParameter.get() : nullptr;
    }
    if (key == muteKey)
    {
        auto* stage = create ? ensureMuteStage(*track) : findMuteStage(*track);
        return stage != nullptr ? stage->muteParameter.get() : nullptr;
    }
    te::AutomatableParameter* found = nullptr;
    forEachChainParameter<false>(*track, [&](const juce::String&, const juce::String&, te::AutomatableParameter& parameter)
    {
        if (found == nullptr && keyOf(parameter) == key) found = &parameter;
    });
    return found;
}

std::vector<ProjectSession::AutomationTarget> ProjectSession::automationTargets(const juce::ValueTree& identity) const
{
    std::vector<AutomationTarget> result;
    auto* track = resolveTrack(identity);
    if (track == nullptr || !identity.isValid()) return result;
    const auto regions = regionParameters(*track);
    const auto automated = [&regions](te::AutomatableParameter* parameter)
    { return parameter != nullptr && (parameter->hasAutomationPoints() || regions.count(parameter) > 0); };
    const bool linked = static_cast<bool>(linkedTrack::linkOf(*track));
    for (const auto& [key, name] : { std::pair { volumeKey, "Volume" }, { panKey, "Pan" }, { widthKey, "Width" }, { muteKey, "Mute" } })
        if (!linked) result.push_back({ key, "Channel", name, key == muteKey, automated(automationParameter(identity, key)) });
    forEachChainParameter(*track, [&](const juce::String& group, const juce::String& name, te::AutomatableParameter& parameter)
    {
        result.push_back({ keyOf(parameter), group, name, isDiscrete(parameter), automated(&parameter) });
    }, linked);
    return result;
}

std::optional<ProjectSession::AutomationTarget> ProjectSession::automationTarget(const juce::ValueTree& identity, const juce::String& key) const
{
    for (const auto& target : automationTargets(identity))
        if (target.key == key) return target;
    return {};
}

std::vector<ProjectSession::AutomationPoint> ProjectSession::automationPoints(const juce::ValueTree& identity, const juce::String& key) const
{
    auto* parameter = automationParameter(identity, key);
    if (parameter == nullptr) return {};
    return readCurve(parameter->getCurve(), *parameter, isSteps(key, *parameter),
                     [this](te::EditPosition p) { return contentBeat(p, edit->tempoSequence); });
}

juce::Result ProjectSession::setAutomationPoints(const juce::ValueTree& identity, const juce::String& key,
                                                 std::vector<AutomationPoint> points, const juce::String& undoName)
{
    if (resolveTrack(identity) == nullptr || !identity.isValid()) return juce::Result::fail("Track no longer exists.");
    for (const auto& point : points)
        if (!std::isfinite(point.beat) || !std::isfinite(point.value) || !std::isfinite(point.curve) || point.beat < 0.0)
            return juce::Result::fail("Automation points need a position at or after the start and a finite value.");
    auto& history = edit->getUndoManager();
    const auto begin = [&](const juce::String& name) { if (!automationBatch) history.beginNewTransaction(name); };
    begin(undoName);
    auto* parameter = automationParameter(identity, key, !points.empty());
    if (parameter == nullptr)
    {
        begin({});
        return points.empty() ? juce::Result::ok() : juce::Result::fail("This parameter can no longer be automated.");
    }
    writeCurve(parameter->getCurve(), *parameter, isSteps(key, *parameter), std::move(points),
               [this](double beat) { return te::EditPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat))); }, history);
    begin({});
    modified = true;
    return juce::Result::ok();
}

//==============================================================================
// D61.2 Region automation. Lane beats are part-local (from the part's start, the notes' frame); the
// curve's are the part's content beats (from its start minus its offset).
std::vector<ProjectSession::AutomationPoint> ProjectSession::regionAutomationPoints(const juce::ValueTree& part, const juce::String& key) const
{
    auto* clip = findPart(part);
    auto* parameter = clip != nullptr && clip->getTrack() != nullptr ? automationParameter(clip->getTrack()->state, key) : nullptr;
    auto* modifier = parameter != nullptr ? regionModifier(*clip, *parameter, false) : nullptr;
    if (modifier == nullptr) return {};
    const auto offset = partStartInBeats(*clip) - clip->getContentStartBeat().inBeats();
    return readCurve(absoluteCurve(*modifier), *parameter, isSteps(key, *parameter),
                     [this, offset](te::EditPosition p) { return contentBeat(p, edit->tempoSequence) - offset; });
}

juce::Result ProjectSession::setRegionAutomationPoints(const juce::ValueTree& part, const juce::String& key,
                                                       std::vector<AutomationPoint> points, const juce::String& undoName)
{
    auto* clip = findPart(part);
    if (clip == nullptr || clip->getTrack() == nullptr) return juce::Result::fail("Part no longer exists.");
    const auto length = edit->tempoSequence.toBeats(clip->getPosition().getEnd()).inBeats() - partStartInBeats(*clip);
    for (const auto& point : points)
        if (!std::isfinite(point.beat) || !std::isfinite(point.value) || !std::isfinite(point.curve)
            || point.beat < -1.0e-9 || point.beat > length + 1.0e-9)
            return juce::Result::fail("Region automation points must lie inside their part.");
    const auto track = clip->getTrack()->state;
    const bool reads = automationLaneRead(track, key);
    auto& history = edit->getUndoManager();
    const auto begin = [&](const juce::String& name) { if (!automationBatch) history.beginNewTransaction(name); };
    begin(undoName);
    auto* parameter = automationParameter(track, key, !points.empty());
    if (parameter == nullptr)
    {
        begin({});
        return points.empty() ? juce::Result::ok() : juce::Result::fail("This parameter can no longer be automated.");
    }
    auto* modifier = regionModifier(*clip, *parameter, false);
    const bool created = modifier == nullptr && !points.empty();
    if (created) modifier = regionModifier(*clip, *parameter, true);
    if (modifier == nullptr) { begin({}); return juce::Result::ok(); }
    if (points.empty()) modifier->remove();
    else
    {
        const auto offset = partStartInBeats(*clip) - clip->getContentStartBeat().inBeats();
        writeCurve(absoluteCurve(*modifier), *parameter, isSteps(key, *parameter), std::move(points),
                   [offset](double beat) { return te::EditPosition(te::BeatPosition::fromBeats(beat + offset)); }, history);
        // A new Region curve follows the lane's R.
        if (created && !reads) bypassRegion(*modifier, true, &history);
    }
    begin({});
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setAutomationEdits(const std::vector<AutomationEdit>& edits, const juce::String& undoName)
{
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(undoName);
    {
        const juce::ScopedValueSetter<bool> batch(automationBatch, true);
        for (const auto& change : edits)
        {
            const bool gain = change.key == gainLaneKey || change.key == gainLaneSecondsKey; // D77: a part's gain line
            const auto result = gain ? setGainLanePoints(change.part, change.points, undoName, change.key == gainLaneSecondsKey)
                              : change.part.isValid() ? setRegionAutomationPoints(change.part, change.key, change.points, undoName)
                                                      : setAutomationPoints(change.track, change.key, change.points, undoName);
            if (result.failed())
            {
                history.undoCurrentTransactionOnly();
                history.beginNewTransaction();
                reconnectRegionAutomation();
                return result;
            }
        }
    }
    history.beginNewTransaction();
    return juce::Result::ok();
}

juce::Result ProjectSession::deleteAutomation(const juce::ValueTree& identity, const juce::String& key)
{
    auto* parameter = automationParameter(identity, key);
    auto* track = resolveTrack(identity);
    if (parameter == nullptr || track == nullptr) return juce::Result::ok();
    const auto regions = regionModifiers(*track, *parameter);
    if (!parameter->hasAutomationPoints() && regions.empty()) return juce::Result::ok();
    releaseHeldAutomation();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Delete automation");
    // The Track curve and every part's Region curve of the parameter.
    parameter->getCurve().clear(&history);
    for (auto* modifier : regions) modifier->remove();
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::resetAutomation(const juce::ValueTree& identity, const juce::String& key)
{
    if (resolveTrack(identity) == nullptr || !identity.isValid()) return juce::Result::fail("Track no longer exists.");
    auto* parameter = automationParameter(identity, key);
    if (parameter == nullptr) return juce::Result::fail("This parameter has no automation to reset.");
    const auto fallback = key == widthKey ? 1.0f : key == muteKey ? 0.0f : parameter->getCurrentBaseValue();
    const auto target = parameter->valueRange.getRange().clipValue(parameter->getDefaultValue().value_or(fallback));
    const bool hasCurve = parameter->hasAutomationPoints();
    const auto regions = regionModifiers(*resolveTrack(identity), *parameter);
    if (!hasCurve && regions.empty() && juce::approximatelyEqual(parameter->getCurrentBaseValue(), target)) return juce::Result::ok();
    releaseHeldAutomation();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Reset automation lane");
    // The curves go first, so the default is not overwritten by the curve that is being removed.
    if (hasCurve) parameter->getCurve().clear(&history);
    for (auto* modifier : regions) modifier->remove();
    ParameterAction::perform(history, parameter, [&] { parameter->setParameter(target, juce::sendNotification); });
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::String ProjectSession::gainText(double db)
{
    if (db <= gainCurve::silentDb) return juce::String::fromUTF8("\xe2\x88\x92\xe2\x88\x9e dB");
    const auto rounded = std::round(db * 10.0) / 10.0;
    return (rounded > 0 ? "+" : rounded < 0 ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String()) + juce::String(std::abs(rounded), 1) + " dB";
}

juce::String ProjectSession::automationValueText(const juce::ValueTree& identity, const juce::String& key, double normalised) const
{
    if (key == muteKey) return normalised >= 0.5 ? "on" : "off";
    if (key == gainLaneKey || key == gainLaneSecondsKey) return gainText(gainCurve::dbOf(normalised)); // D77: the gain line's total level
    auto* parameter = automationParameter(identity, key);
    if (parameter == nullptr)
    {
        if (key == widthKey) return juce::String(juce::roundToInt(juce::jlimit(0.0, 1.0, normalised) * 100.0)) + " %";
        return {};
    }
    const auto value = parameter->valueRange.convertFrom0to1(static_cast<float>(juce::jlimit(0.0, 1.0, normalised)));
    auto text = parameter->valueToString(value).trim();
    const auto label = parameter->getLabel().trim();
    if (label.isNotEmpty() && !text.endsWithIgnoreCase(label)) text << " " << label;
    return text;
}

std::optional<double> ProjectSession::automationValueFromText(const juce::ValueTree& identity, const juce::String& key, const juce::String& text) const
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty()) return {};
    if (key == gainLaneKey || key == gainLaneSecondsKey)
    {
        // D77: "-6", "-6 dB", "−6.0 dB"; "-inf" is silence.
        const auto plain = trimmed.replace(juce::String::fromUTF8("\xe2\x88\x92"), "-").upToFirstOccurrenceOf("dB", false, true).trim();
        if (plain.containsIgnoreCase("inf")) return 0.0;
        if (!plain.containsOnly("+-.0123456789")) return {};
        return gainCurve::positionOf(plain.getDoubleValue());
    }
    if (key == muteKey)
    {
        if (trimmed.equalsIgnoreCase("on") || trimmed == "1") return 1.0;
        if (trimmed.equalsIgnoreCase("off") || trimmed == "0") return 0.0;
        return {};
    }
    auto* parameter = automationParameter(identity, key);
    if (parameter == nullptr)
    {
        if (key != widthKey) return {};
        const auto percent = trimmed.retainCharacters("0123456789.-").getDoubleValue();
        return juce::jlimit(0.0, 1.0, percent / 100.0);
    }
    if (!trimmed.containsAnyOf("0123456789")) return {};
    const auto value = parameter->stringToValue(trimmed);
    if (!std::isfinite(value)) return {};
    return juce::jlimit(0.0, 1.0, static_cast<double>(parameter->valueRange.convertTo0to1(parameter->valueRange.getRange().clipValue(value))));
}

double ProjectSession::automationCurrentValue(const juce::ValueTree& identity, const juce::String& key) const
{
    auto* parameter = automationParameter(identity, key);
    if (parameter == nullptr) return key == widthKey ? 1.0 : 0.0;
    return juce::jlimit(0.0, 1.0, static_cast<double>(parameter->getCurrentNormalisedValue()));
}

std::vector<ProjectSession::AutomationLane> ProjectSession::automationLanes(const juce::ValueTree& identity) const
{
    std::vector<AutomationLane> result;
    auto* track = resolveTrack(identity);
    if (track == nullptr || !identity.isValid()) return result;
    std::optional<std::set<juce::String>> offered; // D151
    if (lanesOf(identity).getNumChildren() > 0 && linkedTrack::linkOf(*track))
    {
        offered.emplace();
        forEachChainParameter<false>(*track, [&](const juce::String&, const juce::String&, te::AutomatableParameter& parameter) { offered->insert(keyOf(parameter)); }, true);
    }
    for (auto lane : lanesOf(identity))
    {
        const auto key = lane[keyID].toString();
        if (static_cast<bool>(lane[hiddenID]) || (offered && offered->count(key) == 0)) continue;
        // A lane whose parameter went (a removed plugin or send) is dropped from the view.
        if (key.isEmpty() || (!key.startsWith("channel/") && automationParameter(identity, key) == nullptr)) continue;
        // A reopened document reads attributes back as strings.
        const auto stored = lane[heightID].toString().trim();
        const int height = stored.containsOnly("0123456789") && stored.isNotEmpty()
            ? juce::jlimit(automationLaneMinimum, automationLaneMaximum, stored.getIntValue()) : automationLaneDefault;
        result.push_back({ key, height, static_cast<bool>(lane[regionID]) });
    }
    return result;
}

juce::Result ProjectSession::addAutomationLane(const juce::ValueTree& identity, const juce::String& key)
{
    if (resolveTrack(identity) == nullptr || !identity.isValid()) return juce::Result::fail("Track no longer exists.");
    if (!automationTarget(identity, key)) return juce::Result::fail("This parameter cannot be automated.");
    if (key == widthKey || key == muteKey)
        if (automationParameter(identity, key) == nullptr)
        {
            auto& history = edit->getUndoManager();
            history.beginNewTransaction(key == widthKey ? "Width automation" : "Mute automation");
            const bool created = automationParameter(identity, key, true) != nullptr;
            history.beginNewTransaction();
            if (!created) return juce::Result::fail("The channel stage could not be created.");
        }
    auto track = identity;
    auto lanes = lanesOf(track);
    if (!lanes.isValid()) { lanes = juce::ValueTree(lanesType); track.appendChild(lanes, nullptr); }
    auto lane = lanes.getChildWithProperty(keyID, key);
    if (!lane.isValid())
    {
        lane = juce::ValueTree(laneType);
        lane.setProperty(keyID, key, nullptr);
        lanes.appendChild(lane, nullptr);
    }
    else if (static_cast<bool>(lane[hiddenID]))
    {
        // A hidden lane comes back last, with its height and colour.
        lane.removeProperty(hiddenID, nullptr);
        lanes.moveChild(lanes.indexOf(lane), lanes.getNumChildren() - 1, nullptr);
    }
    track.setProperty(shownID, true, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::hideAutomationLane(const juce::ValueTree& identity, const juce::String& key)
{
    auto lane = lanesOf(identity).getChildWithProperty(keyID, key);
    if (!lane.isValid() || static_cast<bool>(lane[hiddenID])) return juce::Result::ok();
    lane.setProperty(hiddenID, true, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::setAutomationLaneHeight(const juce::ValueTree& identity, const juce::String& key, int height)
{
    auto lane = lanesOf(identity).getChildWithProperty(keyID, key);
    if (!lane.isValid() || static_cast<bool>(lane[hiddenID])) return juce::Result::fail("The lane is not open.");
    const int clamped = juce::jlimit(automationLaneMinimum, automationLaneMaximum, height);
    if (static_cast<int>(lane[heightID]) == clamped && lane.hasProperty(heightID)) return juce::Result::ok();
    lane.setProperty(heightID, clamped, nullptr);
    modified = true;
    return juce::Result::ok();
}

juce::Colour ProjectSession::automationLaneColour(const juce::ValueTree& identity, const juce::String& key) const
{
    const auto stored = lanesOf(identity).getChildWithProperty(keyID, key)[colourID].toString();
    return stored.length() == 8 && stored.containsOnly("0123456789abcdefABCDEF") ? juce::Colour::fromString(stored) : juce::Colour();
}

juce::Result ProjectSession::setAutomationLaneColour(const juce::ValueTree& identity, const juce::String& key, juce::Colour colour)
{
    auto lane = lanesOf(identity).getChildWithProperty(keyID, key);
    if (!lane.isValid() || static_cast<bool>(lane[hiddenID])) return juce::Result::fail("The lane is not open.");
    const auto opaque = colour.getAlpha() > 0 ? colour.withAlpha(1.0f) : juce::Colour();
    if (opaque == automationLaneColour(identity, key)) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(opaque.isTransparent() ? "Reset automation colour" : "Automation colour");
    if (opaque.isTransparent()) lane.removeProperty(colourID, &history);
    else lane.setProperty(colourID, opaque.toString(), &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::randomiseAutomationLaneColours(const std::vector<juce::ValueTree>& tracks)
{
    std::vector<juce::ValueTree> lanes;
    for (const auto& track : tracks)
        for (const auto& lane : lanesOf(track))
            if (lane.hasProperty(keyID) && !static_cast<bool>(lane[hiddenID])) lanes.push_back(lane);
    if (lanes.empty()) return juce::Result::fail("No automation lane is open on the selected tracks.");
    const auto colours = randomColours(lanes.size());
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(lanes.size() == 1 ? "Random automation colour" : "Random automation colours");
    for (size_t i = 0; i < lanes.size(); ++i) lanes[i].setProperty(colourID, colours[i].toString(), &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::showAutomatedLanes(const juce::ValueTree& identity)
{
    if (resolveTrack(identity) == nullptr || !identity.isValid()) return juce::Result::fail("Track no longer exists.");
    for (const auto& target : automationTargets(identity))
        if (target.automated)
            if (auto result = addAutomationLane(identity, target.key); result.failed()) return result;
    return setAutomationLanesShown(identity, true);
}

bool ProjectSession::automationLanesShown(const juce::ValueTree& identity) const
{
    return identity.isValid() && static_cast<bool>(identity.getProperty(shownID, true));
}

juce::Result ProjectSession::setAutomationLanesShown(const juce::ValueTree& identity, bool shown)
{
    if (resolveTrack(identity) == nullptr || !identity.isValid()) return juce::Result::fail("Track no longer exists.");
    if (automationLanesShown(identity) == shown) return juce::Result::ok();
    auto track = identity;
    track.setProperty(shownID, shown, nullptr);
    modified = true;
    return juce::Result::ok();
}

int ProjectSession::automatedParameterCount(const juce::ValueTree& identity) const
{
    // Polled by the channel strip: counted without building the targets' names.
    auto* track = resolveTrack(identity);
    if (track == nullptr || !identity.isValid()) return 0;
    const auto regions = regionParameters(*track);
    const auto automated = [&regions](te::AutomatableParameter* parameter)
    { return parameter != nullptr && (parameter->hasAutomationPoints() || regions.count(parameter) > 0); };
    int count = 0;
    const bool linked = static_cast<bool>(linkedTrack::linkOf(*track));
    if (!linked)
        for (const auto& key : { volumeKey, panKey, widthKey, muteKey }) count += automated(automationParameter(identity, key)) ? 1 : 0;
    forEachChainParameter<false>(*track, [&](const juce::String&, const juce::String&, te::AutomatableParameter& parameter)
    { count += automated(&parameter) ? 1 : 0; }, linked);
    return count;
}

bool ProjectSession::automationLaneRead(const juce::ValueTree& identity, const juce::String& key) const
{
    auto* parameter = automationParameter(identity, key);
    auto* track = resolveTrack(identity);
    if (parameter == nullptr || track == nullptr) return true;
    // R covers the Track curve and the parts' Region curves; it reads from the Track curve when there is one.
    te::AutomationCurve* curve = parameter->hasAutomationPoints() ? &parameter->getCurve() : nullptr;
    if (curve == nullptr)
        if (const auto regions = regionModifiers(*track, *parameter); !regions.empty()) curve = &absoluteCurve(*regions.front());
    if (curve == nullptr) return true;
    // A curve held by a hand gesture still reads as R on.
    if (automationTouch && automationTouch->isHeld(curve->state)) return true;
    return !curve->bypass.get();
}

bool ProjectSession::hasAutomation(const juce::ValueTree& identity, const juce::String& key) const
{
    auto* parameter = automationParameter(identity, key);
    auto* track = resolveTrack(identity);
    return parameter != nullptr && track != nullptr && (parameter->hasAutomationPoints() || !regionModifiers(*track, *parameter).empty());
}

juce::Result ProjectSession::setAutomationLaneRead(const juce::ValueTree& identity, const juce::String& key, bool read)
{
    auto* parameter = automationParameter(identity, key);
    // Without points the curve's state is detached from the document, so R would not be kept.
    if (parameter == nullptr || !hasAutomation(identity, key)) return juce::Result::fail("This parameter has no automation yet.");
    if (automationLaneRead(identity, key) == read) return juce::Result::ok();
    releaseHeldAutomation();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(read ? "Read automation" : "Ignore automation");
    if (parameter->hasAutomationPoints()) parameter->getCurve().state.setProperty(te::IDs::bypass, !read, &history);
    for (auto* modifier : regionModifiers(*resolveTrack(identity), *parameter)) bypassRegion(*modifier, !read, &history);
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

bool ProjectSession::automationLaneRegion(const juce::ValueTree& identity, const juce::String& key) const
{
    return static_cast<bool>(lanesOf(identity).getChildWithProperty(keyID, key)[regionID]);
}

juce::Result ProjectSession::setAutomationLaneRegion(const juce::ValueTree& identity, const juce::String& key, bool region)
{
    auto lane = lanesOf(identity).getChildWithProperty(keyID, key);
    if (!lane.isValid() || static_cast<bool>(lane[hiddenID])) return juce::Result::fail("The lane is not open.");
    if (automationLaneRegion(identity, key) == region) return juce::Result::ok();
    // View state, like the lane's height: saved with the track, no undo step.
    if (region) lane.setProperty(regionID, true, nullptr);
    else lane.removeProperty(regionID, nullptr);
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::scaleRegionAutomation(te::Clip& clip, double factor, juce::UndoManager& history)
{
    auto* list = clip.getAutomationCurveList(false);
    if (list == nullptr || !std::isfinite(factor) || factor <= 0) return;
    for (auto& item : list->getItems())
    {
        auto& curve = absoluteCurve(*item);
        struct Raw { double beat; float value, bend; };
        std::vector<Raw> points;
        for (int i = 0; i < curve.getNumPoints(); ++i)
            points.push_back({ contentBeat(curve.getPointPosition(i), edit->tempoSequence) * factor, curve.getPointValue(i), curve.getPointCurve(i) });
        if (points.empty()) continue;
        curve.clear(&history);
        for (const auto& point : points) curve.addPoint(te::EditPosition(te::BeatPosition::fromBeats(point.beat)), point.value, point.bend, &history);
    }
}
void ProjectSession::moveRegionAutomation(te::Clip& clip, double shift, bool trim, juce::UndoManager& history)
{
    auto* list = clip.getAutomationCurveList(false);
    if (list == nullptr) return;
    const auto length = edit->tempoSequence.toBeats(clip.getPosition().getEnd()).inBeats()
                      - edit->tempoSequence.toBeats(clip.getPosition().getStart()).inBeats();
    const auto offset = edit->tempoSequence.toBeats(clip.getPosition().getStart()).inBeats() - clip.getContentStartBeat().inBeats();
    for (auto& item : list->getItems())
    {
        auto& curve = absoluteCurve(*item);
        if (curve.getNumPoints() == 0) continue;
        struct Raw { double beat; float value, bend; };
        std::vector<Raw> points;
        const auto valueAt = [&](double beat) { return curve.getValueAt(te::EditPosition(te::BeatPosition::fromBeats(beat - shift)), curve.getPointValue(0)); };
        const auto from = offset, to = offset + length;
        bool cutStart = false, cutEnd = false;
        for (int i = 0; i < curve.getNumPoints(); ++i)
        {
            const auto beat = contentBeat(curve.getPointPosition(i), edit->tempoSequence) + shift;
            if (trim && beat < from - 1.0e-9) { cutStart = true; continue; }
            if (trim && beat > to + 1.0e-9) { cutEnd = true; continue; }
            points.push_back({ beat, curve.getPointValue(i), curve.getPointCurve(i) });
        }
        // A trimmed part keeps the value it played at its edges.
        if (cutStart) points.insert(points.begin(), { from, valueAt(from), 0.0f });
        if (cutEnd) points.push_back({ to, valueAt(to), 0.0f });
        curve.clear(&history);
        for (const auto& point : points) curve.addPoint(te::EditPosition(te::BeatPosition::fromBeats(point.beat)), point.value, point.bend, &history);
    }
}

juce::Result ProjectSession::simplifyAutomation(const juce::ValueTree& identity, const juce::String& key, bool region)
{
    auto* track = resolveTrack(identity);
    auto* parameter = automationParameter(identity, key);
    if (track == nullptr || parameter == nullptr) return juce::Result::fail("This parameter has no automation to simplify.");
    const bool steps = isSteps(key, *parameter);
    constexpr double tolerance = 0.01; // 1 % of the parameter's range
    const auto beatOf = [this](te::EditPosition p) { return contentBeat(p, edit->tempoSequence); };
    // The curves the lane edits: the Track curve, or every part's Region curve (in content beats).
    std::vector<te::AutomationCurve*> curves;
    if (region) for (auto* modifier : regionModifiers(*track, *parameter)) curves.push_back(&absoluteCurve(*modifier));
    else if (parameter->hasAutomationPoints()) curves.push_back(&parameter->getCurve());
    std::vector<std::pair<te::AutomationCurve*, std::vector<AutomationPoint>>> changes;
    for (auto* curve : curves)
    {
        const auto points = readCurve(*curve, *parameter, steps, beatOf);
        auto fewer = simplified(points, steps, tolerance);
        if (fewer.size() < points.size()) changes.push_back({ curve, std::move(fewer) });
    }
    if (changes.empty()) return juce::Result::ok();
    releaseHeldAutomation();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Simplify automation");
    for (auto& [curve, points] : changes)
    {
        const bool timeBased = curve == &parameter->getCurve();
        writeCurve(*curve, *parameter, steps, std::move(points), [this, timeBased](double beat)
        {
            return timeBased ? te::EditPosition(edit->tempoSequence.toTime(te::BeatPosition::fromBeats(beat)))
                             : te::EditPosition(te::BeatPosition::fromBeats(beat));
        }, history);
    }
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

void ProjectSession::reconnectRegionAutomation()
{
    // Undoing a part's deletion restores its curve modifiers after the part, which Tracktion only builds
    // when the part is created: building its list now connects them to their parameters again.
    for (auto* track : channelTracks(*edit))
        for (auto* clip : track->getClips()) clip->getAutomationCurveList(false);
}

void ProjectSession::copyRegionAutomation(te::Clip& source, te::Clip& target, juce::UndoManager& history)
{
    const auto curves = source.state.getChildWithName(te::IDs::AUTOMATIONCURVES);
    if (!curves.isValid() || curves.getNumChildren() == 0) return;
    // The list must exist first, so the copied modifiers are built and connected to their parameters.
    target.getAutomationCurveList(true);
    auto destination = target.state.getChildWithName(te::IDs::AUTOMATIONCURVES);
    for (const auto& modifier : curves)
    {
        juce::ValueTree holder(te::IDs::AUTOMATIONCURVES);
        holder.appendChild(modifier.createCopy(), nullptr);
        te::assignNewIDsToAutomationCurveModifiers(*edit, holder);
        auto copy = holder.getChild(0);
        holder.removeChild(copy, nullptr);
        destination.appendChild(copy, &history);
    }
}

void ProjectSession::mergeRegionAutomation(te::Clip& source, te::Clip& target, double delta, double from, double to, juce::UndoManager& history)
{
    auto* list = source.getAutomationCurveList(false);
    if (list == nullptr) return;
    for (auto& item : list->getItems())
    {
        auto parameter = te::getParameter(*item);
        auto& curve = absoluteCurve(*item);
        if (parameter == nullptr || curve.getNumPoints() == 0) continue;
        auto* destination = regionModifier(target, *parameter, true);
        if (destination == nullptr) continue;
        auto& into = absoluteCurve(*destination);
        for (int i = 0; i < curve.getNumPoints(); ++i)
        {
            const auto beat = contentBeat(curve.getPointPosition(i), edit->tempoSequence);
            if (beat < from - 1.0e-9 || beat >= to - 1.0e-9) continue;
            into.addPoint(te::EditPosition(te::BeatPosition::fromBeats(beat + delta)), curve.getPointValue(i), curve.getPointCurve(i), &history);
        }
    }
}

bool ProjectSession::automationRead() const { return edit == nullptr || edit->getAutomationRecordManager().isReadingAutomation(); }

void ProjectSession::setAutomationRead(bool read)
{
    if (edit == nullptr || automationRead() == read) return;
    // D62: read off ends a write pass (what was written lands); read on while playing starts one.
    if (!read && automationTouch) automationTouch->endPass(true);
    // Saved in the document's transport state; not an undo step.
    edit->getAutomationRecordManager().setReadingAutomation(read);
    modified = true;
    if (read && automationTouch && isPlaying()) automationTouch->startPass();
}

juce::String ProjectSession::macroAutomationKey(const juce::String& rackID, const juce::String& macroID) const
{
    auto type = edit != nullptr && rackID.isNotEmpty() ? edit->getRackList().getRackTypeForID(te::EditItemID::fromString(rackID)) : nullptr;
    if (type == nullptr) return {};
    for (auto* macro : type->getMacroParameters())
        if (macro->paramID == macroID) return keyOf(*macro);
    return {};
}

juce::String ProjectSession::sendAutomationKey(const juce::ValueTree& identity, int bus) const
{
    auto* track = resolveTrack(identity);
    if (track == nullptr || !identity.isValid()) return {};
    juce::String key;
    forEachChainParameter(*track, [&](const juce::String& group, const juce::String&, te::AutomatableParameter& parameter)
    {
        if (key.isEmpty() && group == "Sends")
            if (auto* send = dynamic_cast<te::AuxSendPlugin*>(&parameter.automatableEditElement); send != nullptr && send->getBusNumber() == bus)
                key = keyOf(parameter);
    });
    return key;
}

std::optional<std::pair<juce::ValueTree, juce::String>> ProjectSession::lastTouchedParameter() const
{
    // Located now: a parameter whose plugin or track has gone is no longer anywhere, and the identity check
    // refuses a new parameter that happens to reuse a deleted one's address.
    if (lastTouched == nullptr || automationTouch == nullptr) return {};
    const auto where = automationTouch->locate(lastTouched);
    if (!where) return {};
    const auto* live = automationParameter(where->first, where->second);
    if (live == nullptr || AutomationTouch::identityOf(*live) != lastTouchedIdentity) return {};
    return where;
}

void ProjectSession::releaseHeldAutomation()
{
    if (automationTouch) automationTouch->release();
}

void ProjectSession::clearHeldAutomationInSnapshot(juce::ValueTree snapshot)
{
    if (!automationTouch) return;
    const auto clear = [&](auto&& self, const juce::ValueTree& live, juce::ValueTree copy) -> void
    {
        if (live.hasProperty(te::IDs::bypass) && automationTouch->isHeld(live))
            copy.removeProperty(te::IDs::bypass, nullptr);
        for (int i = 0; i < live.getNumChildren(); ++i)
            self(self, live.getChild(i), copy.getChild(i));
    };
    clear(clear, edit->state, std::move(snapshot));
}

//==============================================================================
// D62 record modes: Tracktion's own per-track AutomationMode, saved with the track; the writing is ours.
te::AutomationMode ProjectSession::automationMode(const juce::ValueTree& identity) const
{
    auto* track = resolveTrack(identity);
    return track != nullptr ? track->automationMode.get() : te::AutomationMode::read;
}

juce::Result ProjectSession::setAutomationMode(const std::vector<juce::ValueTree>& identities, te::AutomationMode mode)
{
    std::vector<te::AudioTrack*> tracks;
    for (const auto& identity : identities)
        if (auto* track = resolveTrack(identity); track != nullptr && identity.isValid()) tracks.push_back(track);
    if (tracks.empty()) return juce::Result::fail("No channel selected.");
    if (std::all_of(tracks.begin(), tracks.end(), [mode](auto* t) { return t->automationMode.get() == mode; })) return juce::Result::ok();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction("Automation mode " + automationModeName(mode));
    for (auto* track : tracks) track->automationMode = mode;
    history.beginNewTransaction();
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::cycleAutomationMode(const std::vector<juce::ValueTree>& identities)
{
    if (identities.empty() || resolveTrack(identities.front()) == nullptr) return juce::Result::fail("No channel selected.");
    // The first channel leads: Read, Touch, Latch, Write, then Read again.
    const auto next = static_cast<te::AutomationMode>((static_cast<int>(automationMode(identities.front())) + 1) % 4);
    return setAutomationMode(identities, next);
}

juce::Result ProjectSession::setAllAutomationRead()
{
    std::vector<juce::ValueTree> all;
    for (auto* track : channelTracks(*edit)) all.push_back(track->state);
    return setAutomationMode(all, te::AutomationMode::read);
}

juce::String ProjectSession::automationModeName(te::AutomationMode mode)
{
    switch (mode)
    {
        case te::AutomationMode::touch: return "Touch";
        case te::AutomationMode::latch: return "Latch";
        case te::AutomationMode::write: return "Write";
        case te::AutomationMode::read: break;
    }
    return "Read";
}

bool ProjectSession::automationWriting(const juce::ValueTree& identity, const juce::String& key) const
{
    if (!automationTouch || !automationTouch->pass) return false;
    for (const auto& write : automationTouch->writes)
        if (write.open && write.track == identity && (key.isEmpty() || write.key == key)) return true;
    return false;
}

std::vector<std::vector<ProjectSession::AutomationPoint>> ProjectSession::automationWriteRuns(const juce::ValueTree& identity, const juce::String& key) const
{
    std::vector<std::vector<AutomationPoint>> result;
    if (!automationTouch || !automationTouch->pass) return result;
    for (const auto& write : automationTouch->writes)
        if (write.track == identity && write.key == key)
            for (const auto& samples : write.runs)
            {
                auto& run = result.emplace_back();
                for (const auto& sample : samples)
                    run.push_back({ edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(std::max(0.0, sample.seconds))).inBeats(), sample.value, 0.0 });
                // An open run reaches the playhead.
                if (write.open && &samples == &write.runs.back())
                    run.push_back({ edit->tempoSequence.toBeats(te::TimePosition::fromSeconds(std::max(0.0, automationTouch->now()))).inBeats(), write.value, 0.0 });
            }
    return result;
}

int ProjectSession::automationGlideMs() const
{
    return juce::jlimit(0, automationGlideMaximumMs, engine->getPropertyStorage().getPropertiesFile().getIntValue("automationGlideMs", automationGlideDefaultMs));
}

juce::Result ProjectSession::setAutomationGlideMs(int milliseconds)
{
    if (milliseconds < 0 || milliseconds > automationGlideMaximumMs)
        return juce::Result::fail("The touch glide must be between 0 and " + juce::String(automationGlideMaximumMs) + " ms.");
    // An application setting, like the low-latency buffer: never the document's, never an undo step.
    engine->getPropertyStorage().getPropertiesFile().setValue("automationGlideMs", milliseconds);
    return juce::Result::ok();
}

void ProjectSession::automationGestureEnded() { if (automationTouch) automationTouch->channelGestureEnded(); }
void ProjectSession::startAutomationPass() { if (automationTouch) automationTouch->startPass(); }
void ProjectSession::markAutomationStop() { if (automationTouch && automationTouch->pass) automationTouch->lastPosition = std::max(automationTouch->lastPosition, automationTouch->now()); }
void ProjectSession::endAutomationPass() { if (automationTouch) automationTouch->endPass(true); }

void ProjectSession::watchParameterTouches()
{
    automationTouch.reset();
    if (edit != nullptr) automationTouch = std::make_shared<AutomationTouch>(*this, *edit);
}
}

#include "ProjectSession.h"

// D102: the MIDI functions drawer's session layer. The arithmetic lives in MidiFunctions.h; this file
// collects the notes, writes the result under the edit's undo manager and keeps the live preview's
// single transaction. Message thread only.
namespace composer
{
namespace te = tracktion;

namespace
{
constexpr auto settingsKey = "midiFunctions";

bool sameValue(const midifn::Note& a, const midifn::Note& b)
{
    return std::abs(a.start - b.start) < 1.0e-9 && std::abs(a.length - b.length) < 1.0e-9 && a.pitch == b.pitch && a.velocity == b.velocity;
}

bool humanizableController(int type)
{
    return type == controller::channelPressureType
        || (controller::isControllerNumber(type) && !controller::isExcludedController(type));
}
}

juce::String ProjectSession::midiFunctionName(MidiFunction function)
{
    switch (function)
    {
        case MidiFunction::quantize: return "Quantize";
        case MidiFunction::humanize: return "Humanize";
        case MidiFunction::transpose: return "Transpose";
        case MidiFunction::noteOperator: return "Note operator";
        case MidiFunction::strum: return "Strum";
        case MidiFunction::legato: return "Legato";
        case MidiFunction::scaleQuantize: return "Quantise pitch to scale"; // the D69 command's undo name
    }
    return {};
}

juce::String ProjectSession::midiFunctionSettings() const
{
    return engine->getPropertyStorage().getPropertiesFile().getValue(settingsKey);
}

void ProjectSession::setMidiFunctionSettings(const juce::String& text)
{
    auto& properties = engine->getPropertyStorage().getPropertiesFile();
    if (properties.getValue(settingsKey) == text) return;
    properties.setValue(settingsKey, text);
    properties.saveIfNeeded();
}

juce::Result ProjectSession::writeMidiFunction(const MidiFunctionRequest& request, int& changed, std::vector<juce::ValueTree>* produced)
{
    changed = 0;
    if (produced) produced->clear();
    struct Item { te::MidiClip* part; te::MidiNote* note; double content; midifn::Note value; };
    std::vector<Item> items;
    for (const auto& state : request.notes)
    {
        if (!state.isValid() || !state.hasType(te::IDs::NOTE)) continue;
        auto* part = findPart(partOfNote(state));
        if (!part) continue;
        if (auto locked = partLocked(part->state); locked.failed()) return locked; // D154
        auto* note = part->getSequence().getNoteFor(state);
        if (!note || std::any_of(items.begin(), items.end(), [note](const Item& i) { return i.note == note; })) continue;
        const auto content = part->getContentStartBeat().inBeats();
        items.push_back({ part, note, content, { content + note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(),
                                                 note->getNoteNumber(), note->getVelocity() } });
    }
    if (items.empty()) return juce::Result::fail("Select notes or MIDI parts first.");
    // A stable order (time, then pitch) keeps a preview's random draws on the same notes.
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b)
    { return a.value.start < b.value.start - 1.0e-9 || (std::abs(a.value.start - b.value.start) <= 1.0e-9 && a.value.pitch < b.value.pitch); });

    std::vector<midifn::Note> values;
    std::vector<double> floors;
    for (const auto& item : items)
    {
        values.push_back(item.value);
        floors.push_back(std::max(item.content, partStartInBeats(*item.part)));
    }
    const auto meters = timeSignatures();
    std::vector<std::vector<midifn::Note>> results(items.size());
    switch (request.function)
    {
        case MidiFunction::quantize:
        {
            const auto q = midifn::quantize(meters, request.quantize, values, floors);
            for (size_t i = 0; i < q.size(); ++i) results[i] = { q[i] };
            break;
        }
        case MidiFunction::humanize:
        {
            std::vector<double> bps;
            for (const auto& v : values)
            {
                const auto a = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(v.start));
                const auto b = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(v.start + 0.01));
                const auto seconds = (b - a).inSeconds();
                bps.push_back(seconds > 0 ? 0.01 / seconds : 2.0);
            }
            const auto h = midifn::humanize(request.humanize, values, floors, bps, midifn::randoms(request.seed, values.size()),
                                            midifn::randoms(request.seed + 1, values.size()));
            for (size_t i = 0; i < h.size(); ++i) results[i] = { h[i] };
            break;
        }
        case MidiFunction::transpose:
        {
            std::vector<int> pitches;
            std::vector<chord::Scale> scales;
            for (const auto& v : values) { pitches.push_back(v.pitch); scales.push_back(scaleAt(v.start)); }
            const auto t = midifn::transpose(request.transpose, pitches, scales);
            if (!t) return juce::Result::fail("Transpose would move notes outside 0-127.");
            for (size_t i = 0; i < values.size(); ++i) { auto v = values[i]; v.pitch = (*t)[i]; results[i] = { v }; }
            break;
        }
        case MidiFunction::strum:
        {
            std::vector<int> groups;
            std::vector<te::MidiClip*> seen;
            std::vector<double> bps;
            for (const auto& item : items)
            {
                auto it = std::find(seen.begin(), seen.end(), item.part);
                if (it == seen.end()) { seen.push_back(item.part); it = seen.end() - 1; }
                groups.push_back(static_cast<int>(it - seen.begin()));
                const auto a = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(item.value.start));
                const auto b = edit->tempoSequence.toTime(te::BeatPosition::fromBeats(item.value.start + 0.01));
                const auto seconds = (b - a).inSeconds();
                bps.push_back(seconds > 0 ? 0.01 / seconds : 2.0);
            }
            const auto r = midifn::strum(request.strum, values, groups, bps);
            for (size_t i = 0; i < r.size(); ++i) results[i] = { r[i] };
            break;
        }
        case MidiFunction::legato:
        {
            // Each part on its own; the next attack may be any note of the part, selected or not.
            std::map<te::MidiClip*, std::vector<midifn::Note>> partNotes;
            for (const auto& item : items)
                if (!partNotes.count(item.part))
                {
                    auto& all = partNotes[item.part];
                    for (auto* n : item.part->getSequence().getNotes())
                        all.push_back({ item.content + n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber(), n->getVelocity() });
                }
            const auto overlap = std::clamp(request.legatoOverlapTicks, 0, 960) / 960.0;
            for (size_t i = 0; i < items.size(); ++i)
                results[i] = midifn::legato({ values[i] }, partNotes[items[i].part], overlap);
            break;
        }
        case MidiFunction::scaleQuantize:
            // D69: each note follows the scale in force at its start; only the pitch changes.
            for (size_t i = 0; i < values.size(); ++i)
            {
                auto v = values[i];
                v.pitch = chord::toScale(scaleAt(v.start), v.pitch, request.scaleDirection);
                results[i] = { v };
            }
            break;
        case MidiFunction::noteOperator:
            for (size_t i = 0; i < values.size(); ++i)
            {
                meter::Bar bar;
                const auto barLength = meter::barAt(meters, values[i].start, bar) ? bar.length : 4.0;
                results[i] = midifn::split(values[i], request.noteOperator, barLength);
            }
            break;
    }

    // Humanize's controllers: every 7-bit lane point of the parts in scope, limited to the selected
    // notes' range when the scope is a note selection.
    struct PointChange { te::MidiControllerEvent* event; int type, value; };
    std::vector<PointChange> points;
    if (request.function == MidiFunction::humanize && request.humanize.controllers && request.humanize.controllerAmount > 0)
    {
        std::vector<te::MidiClip*> parts;
        for (const auto& item : items)
            if (std::find(parts.begin(), parts.end(), item.part) == parts.end()) parts.push_back(item.part);
        juce::int64 stream = request.seed + 2;
        for (auto* part : parts)
        {
            double from = -1.0e9, to = 1.0e9;
            if (request.fromSelection)
            {
                from = 1.0e9; to = -1.0e9;
                for (const auto& item : items)
                    if (item.part == part)
                    {
                        from = std::min(from, item.value.start - item.content);
                        to = std::max(to, item.value.start + item.value.length - item.content);
                    }
            }
            std::map<int, std::vector<te::MidiControllerEvent*>> byType;
            for (auto* event : part->getSequence().getControllerEvents())
                if (event && humanizableController(event->getType())) byType[event->getType()].push_back(event);
            for (auto& [type, events] : byType)
            {
                std::vector<controller::Point> lane;
                for (auto* e : events) lane.push_back({ e->getBeatPosition().inBeats(), controller::editableValue(type, e->getControllerValue()) });
                const auto moved = midifn::humanizePoints(lane, request.humanize.controllerAmount, from, to,
                                                          midifn::randoms(stream++, lane.size()));
                for (size_t i = 0; i < events.size(); ++i)
                    if (moved[i].value != lane[i].value) points.push_back({ events[i], type, moved[i].value });
            }
        }
    }

    for (size_t i = 0; i < items.size(); ++i)
        if (results[i].size() != 1 || !sameValue(results[i].front(), items[i].value)) ++changed;
    changed += static_cast<int>(points.size());
    if (changed == 0)
    {
        switch (request.function)
        {
            case MidiFunction::quantize: return juce::Result::fail("Nothing to quantize.");
            case MidiFunction::humanize: return juce::Result::fail("Nothing to humanize.");
            case MidiFunction::transpose: return juce::Result::fail("Nothing to transpose.");
            case MidiFunction::noteOperator: return juce::Result::fail("No note is long enough to split.");
            case MidiFunction::strum: return juce::Result::fail("No chord to strum.");
            case MidiFunction::legato: return juce::Result::fail("Every note already reaches the next attack.");
            case MidiFunction::scaleQuantize: return juce::Result::fail("Every note is already in the scale.");
        }
    }

    // D37: a part grows to the right when a result ends past it; starts never go before the part.
    std::map<te::MidiClip*, PartGrowth> growths;
    std::vector<directions::Part> articulationGrowth;
    {
        std::map<te::MidiClip*, double> ends;
        for (size_t i = 0; i < items.size(); ++i)
        {
            auto& end = ends[items[i].part];
            for (const auto& r : results[i]) end = std::max(end, r.start + r.length - items[i].content);
        }
        for (auto& [part, end] : ends)
        {
            for (auto* note : part->getSequence().getNotes())
                if (std::none_of(items.begin(), items.end(), [note](const Item& i) { return i.note == note; }))
                    end = std::max(end, note->getStartBeat().inBeats() + note->getLengthBeats().inBeats());
            const auto growth = planPartGrowth(*part, 0.0, end);
            if (!growth) return juce::Result::fail("Notes cannot start before the project start.");
            growths[part] = *growth;
            if (growth->grow)
            {
                auto p = directions::describe(*part);
                p.start = growth->start; p.end = growth->start + growth->length;
                p.changes = directions::shifted(p.changes, growth->shift, false, 0, 0);
                articulationGrowth.push_back(std::move(p));
            }
        }
    }
    if (!articulationGrowth.empty())
        if (auto result = directions::preflight(*edit, articulationGrowth); result.failed()) return result;

    auto& history = edit->getUndoManager();
    for (auto& [part, growth] : growths)
        if (growth.grow) applyNoteDrivenPartGrowth(*part, growth.start, growth.length, growth.shift, history);
    for (size_t i = 0; i < items.size(); ++i)
    {
        const auto& item = items[i];
        const auto shift = growths[item.part].shift;
        const auto local = [&](const midifn::Note& n) { return n.start - item.content + shift; };
        const auto& first = results[i].front();
        const auto colour = item.note->getColour();
        if (!sameValue(first, item.value))
        {
            item.note->setStartAndLength(te::BeatPosition::fromBeats(local(first)), te::BeatDuration::fromBeats(first.length), &history);
            if (first.pitch != item.value.pitch) item.note->setNoteNumber(first.pitch, &history);
            if (first.velocity != item.value.velocity) item.note->setVelocity(first.velocity, &history);
        }
        if (produced) produced->push_back(item.note->state);
        for (size_t k = 1; k < results[i].size(); ++k)
        {
            const auto& r = results[i][k];
            auto* added = item.part->getSequence().addNote(r.pitch, te::BeatPosition::fromBeats(local(r)),
                                                           te::BeatDuration::fromBeats(r.length), r.velocity, colour, &history);
            if (produced && added) produced->push_back(added->state);
        }
    }
    for (const auto& p : points)
        p.event->setControllerValue(controller::storedValue(p.type, p.value), &history);
    modified = true;
    return juce::Result::ok();
}

juce::Result ProjectSession::runMidiFunction(const MidiFunctionRequest& request, int& changed, std::vector<juce::ValueTree>* produced)
{
    changed = 0;
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) return juce::Result::fail("Stop recording before using the MIDI functions.");
    cancelMidiPreview();
    auto& history = edit->getUndoManager();
    history.beginNewTransaction(midiFunctionName(request.function));
    auto result = writeMidiFunction(request, changed, produced);
    history.beginNewTransaction();
    return result;
}

bool ProjectSession::midiPreviewIsCurrent() const
{
    if (!midiPreviewState || !edit) return false;
    const auto& history = edit->getUndoManager();
    if (!midiPreviewState->written) return history.getUndoDescriptions().size() == midiPreviewState->depth;
    return history.getUndoDescriptions().size() == midiPreviewState->depth
        && history.getUndoDescription() == midiFunctionName(midiPreviewState->function);
}

juce::Result ProjectSession::previewMidiFunction(const MidiFunctionRequest& request, int& changed, std::vector<juce::ValueTree>* produced)
{
    changed = 0;
    if (produced) produced->clear();
    if (!edit) return juce::Result::fail("No composition is open.");
    if (isRecording()) { cancelMidiPreview(); return juce::Result::fail("Stop recording before using the MIDI functions."); }
    if (midiPreviewState && midiPreviewState->function != request.function) cancelMidiPreview();
    // Another edit took over the history since the last recompute: that preview is part of history now.
    if (midiPreviewState && !midiPreviewIsCurrent()) midiPreviewState.reset();
    auto& history = edit->getUndoManager();
    const auto name = midiFunctionName(request.function);
    if (!midiPreviewState)
    {
        MidiPreviewState state;
        state.function = request.function;
        state.inhibitor = std::make_unique<te::Edit::UndoTransactionInhibitor>(*edit);
        state.depth = history.getUndoDescriptions().size();
        midiPreviewState = std::move(state);
    }
    else if (midiPreviewState->written)
    {
        // Back to the original notes (and the redo history as it was), then the new result.
        history.undoCurrentTransactionOnly();
        midiPreviewState->depth = history.getUndoDescriptions().size();
        midiPreviewState->written = false;
    }
    history.beginNewTransaction(name);
    auto result = writeMidiFunction(request, changed, produced);
    if (history.getNumActionsInCurrentTransaction() > 0)
    {
        midiPreviewState->written = true;
        midiPreviewState->depth = history.getUndoDescriptions().size();
    }
    return result;
}

void ProjectSession::applyMidiPreview()
{
    if (!midiPreviewState) return;
    midiPreviewState.reset();
    if (edit) edit->getUndoManager().beginNewTransaction();
}

bool ProjectSession::cancelMidiPreview()
{
    if (!midiPreviewState) return false;
    const bool undo = midiPreviewState->written && midiPreviewIsCurrent();
    midiPreviewState.reset();
    if (!undo || !edit) return false;
    edit->getUndoManager().undoCurrentTransactionOnly();
    return true;
}

std::optional<ProjectSession::MidiFunction> ProjectSession::midiPreview() const
{
    if (!midiPreviewState) return std::nullopt;
    return midiPreviewState->function;
}
}

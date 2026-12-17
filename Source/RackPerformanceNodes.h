#pragma once
#include "RackMidiNodes.h"
#include "ArticulationSends.h"
#include "ArticulationNodeRows.h"
#include "ArticulationPhrases.h"
#include <tracktion_graph/tracktion_graph.h>
#include "ClipAdvance.h"
#include <set>

// D59.3b MIDI nodes: Articulation Split, Range Guard, CC Remap and Arpeggiator. Same rules as the
// D59.3a nodes: instrument racks only, note-offs follow their note-ons, bypass passes MIDI unchanged,
// numeric values are AutomatableParameters, modes and lists are plain settings on the node's state.
namespace composer::rackNode
{
inline constexpr int minimumRows = 1, maximumRows = 16;
inline constexpr float maximumAdvanceMs = 500.0f;

//==============================================================================
// An articulation's trigger: a keyswitch note, a CC number at one value, a program change, or the
// channel a note arrives on. Packed into one int for the audio thread.
struct Trigger
{
    enum Kind { none = 0, note, controller, program, channel };
    Kind kind = none;
    int number = 0, value = 0;
    int pack() const { return static_cast<int>(kind) << 16 | (number & 0xff) << 8 | (value & 0xff); }
    static Trigger unpack(int packed) { return { static_cast<Kind>(juce::jlimit(0, 4, packed >> 16)), (packed >> 8) & 0xff, packed & 0xff }; }
    bool operator==(const Trigger& other) const
    {
        return kind == other.kind && (kind == none || (number == other.number && (kind != controller || value == other.value)));
    }
};

// "C0", "C#0", "Db1" (notes as everywhere: C3 is middle C), "CC32 3" (also "CC32=3", "CC32 · 3"),
// "PC 5" (programs 1-128, as instruments list them), "Ch 2"; empty for no trigger.
inline std::optional<Trigger> parseTrigger(const juce::String& raw)
{
    const auto text = raw.trim().replace(juce::String::fromUTF8("·"), " ").replace("=", " ").replace(":", " ").toUpperCase();
    if (text.isEmpty()) return Trigger {};
    const auto numbers = [](const juce::String& rest)
    {
        auto parts = juce::StringArray::fromTokens(rest, " ,", {});
        parts.removeEmptyStrings();
        std::vector<int> values;
        for (const auto& part : parts)
        {
            if (!part.containsOnly("0123456789")) return std::vector<int> {};
            values.push_back(part.getIntValue());
        }
        return values;
    };
    if (text.startsWith("CC"))
    {
        const auto n = numbers(text.substring(2));
        if (n.size() == 2 && n[0] < 128 && n[1] < 128) return Trigger { Trigger::controller, n[0], n[1] };
        return std::nullopt;
    }
    if (text.startsWith("PC"))
    {
        const auto n = numbers(text.substring(2));
        if (n.size() == 1 && n[0] >= 1 && n[0] <= 128) return Trigger { Trigger::program, n[0] - 1, 0 };
        return std::nullopt;
    }
    if (text.startsWith("CH"))
    {
        const auto n = numbers(text.substring(2));
        if (n.size() == 1 && n[0] >= 1 && n[0] <= 16) return Trigger { Trigger::channel, n[0], 0 };
        return std::nullopt;
    }
    const auto note = parseNote(raw.trim());
    if (std::isnan(note) || note < 0.0f || note > 127.0f || std::round(note) != note) return std::nullopt;
    return Trigger { Trigger::note, static_cast<int>(note), 0 };
}

inline juce::String triggerText(const Trigger& trigger)
{
    switch (trigger.kind)
    {
        case Trigger::note: return noteName(trigger.number);
        case Trigger::controller: return "CC" + juce::String(trigger.number) + juce::String::fromUTF8(" · ") + juce::String(trigger.value);
        case Trigger::program: return "PC " + juce::String(trigger.number + 1);
        case Trigger::channel: return "Ch " + juce::String(trigger.number);
        case Trigger::none: break;
    }
    return {};
}

//==============================================================================
// One output per articulation. The parent decides the row of every message it passes and its
// outlets keep their own row's messages (a CC or pitch bend without a row reaches every output).
class ArticulationSplitNode final : public SplitNode
{
public:
    explicit ArticulationSplitNode(tracktion::PluginCreationInfo info) : SplitNode(info)
    {
        declare("rows", minimumRows, maximumRows, 2);
        for (int r = 0; r < maximumRows; ++r)
            declare("skipFirst" + juce::String(r + 1), 0, 1, 0);
        for (int r = 0; r < maximumRows; ++r)
            advances[(size_t) r].bind(*this, addParam("advance" + juce::String(r + 1), "Advance " + juce::String(r + 1), { 0.0f, maximumAdvanceMs, 1.0f },
                [](float v) { return juce::String(juce::roundToInt(v)) + " ms"; },
                [](const juce::String& s) { return s.retainCharacters("0123456789.").getFloatValue(); }), "Advance" + juce::String(r + 1), 0.0f);
        active.bind(*this, addParam("articulation", "Articulation", { 0.0f, static_cast<float>(maximumRows - 1), 1.0f },
            [this](float v) { return rowName(juce::roundToInt(v)); },
            [this](const juce::String& s) { return static_cast<float>(rowNamed(s)); }), "Articulation", 0.0f);
        queue.reserve(4096);
        out.reserve(4096);
        mirrored();
        const auto initialSends = outputConfiguration.getScopedAccess(); // Seed the fallback before audio and UI can run concurrently.
    }
    ~ArticulationSplitNode() override
    {
        notifyListenersOfDeletion();
        for (auto& advance : advances) advance.release();
        active.release();
    }
    static const char* getPluginName() { return "Articulation Split"; }
    juce::String getName() const override { return "Articulation Split"; }
    juce::String getPluginType() override { return articulationType; }
    int zones() const override { return read(0); }
    juce::String zoneName(int zone) const override { return rowName(zone); }
    float zoneGain(int zone, int, int) const override { return zone == playing.load(std::memory_order_relaxed) ? 1.0f : 0.0f; }
    float zoneGainAt(int zone, int index, int, int) const override { return rowAt(index) == zone ? 1.0f : 0.0f; }
    bool zoneTakes(int zone, int index) const override { const auto row = rowAt(index); return row < 0 || row == zone; }

    static juce::String defaultName(int row)
    {
        if (row == 0) return "Legato";
        if (row == 1) return "Staccato";
        return "Articulation " + juce::String(row + 1);
    }
    // New rows take the next keyswitch up from C0.
    static Trigger defaultTrigger(int row) { return { Trigger::note, 24 + row, 0 }; }
    juce::String rowName(int row) const
    {
        row = juce::jlimit(0, maximumRows - 1, row);
        const auto stored = state[nameID(row)].toString();
        return stored.isNotEmpty() ? stored : defaultName(row);
    }
    int rowNamed(const juce::String& text) const
    {
        for (int r = 0; r < zones(); ++r)
            if (rowName(r).equalsIgnoreCase(text.trim())) return r;
        return juce::jlimit(0, maximumRows - 1, text.getIntValue() - 1);
    }
    Trigger trigger(int row) const
    {
        const auto& stored = state[triggerID(row)];
        return stored.isVoid() ? defaultTrigger(row) : Trigger::unpack(static_cast<int>(stored));
    }
    // Legacy packed values stay readable; new edits store the complete sequence in the same property.
    ArticulationSends sends(int row) const
    {
        const auto& stored = state[outID(row)];
        const auto numeric = stored.isString() ? sendsNumber(stored.toString(), 0x3ffff) : std::optional<int>();
        const bool legacyString = numeric && (*numeric == 0 || *numeric >= 0x10000);
        if (stored.isString() && !legacyString)
        {
            if (auto parsed = parseSends(stored.toString())) return *parsed;
            ArticulationSends invalid; invalid.valid = false; return invalid;
        }
        const auto t = stored.isVoid() ? trigger(row) : Trigger::unpack(static_cast<int>(stored));
        ArticulationSends result;
        if (!stored.isVoid() && (!(stored.isInt() || stored.isInt64() || legacyString) || static_cast<juce::int64>(stored) != t.pack()
            || t.kind == Trigger::channel || (t.kind == Trigger::note && t.number > 127)
            || (t.kind == Trigger::controller && (t.number > 127 || t.value > 127))
            || (t.kind == Trigger::program && t.number > 127)))
        { result.valid = false; return result; }
        if (t.kind != Trigger::none && t.kind != Trigger::channel)
        {
            result.count = 1;
            result.entries[0] = { t.kind == Trigger::note ? ArticulationSends::Entry::note
                : t.kind == Trigger::controller ? ArticulationSends::Entry::controller : ArticulationSends::Entry::program, t.number, t.value, 0 };
        }
        return result;
    }
    bool validSends() const
    { for (int r = 0; r < zones(); ++r) if (!sends(r).valid) return false; return true; }
    // The articulation playing now (last trigger or automation), for the editor.
    int playingRow() const { return playing.load(std::memory_order_relaxed); }

    std::optional<juce::String> text(const juce::String& key) const override
    {
        if (const auto row = rowOf(key, "name")) return rowName(*row);
        if (const auto row = rowOf(key, "trigger")) return triggerText(trigger(*row));
        if (const auto row = rowOf(key, "out"))
        { const auto value = sends(*row); return value.valid ? value.text() : state[outID(*row)].toString(); }
        // D128: velocity-zone advances and the first-note advance, kept as text like the other row settings.
        if (const auto row = rowOf(key, "velzones")) return state[zonesID(*row)].toString();
        if (const auto row = rowOf(key, "firstnote")) return state[firstNoteID(*row)].toString();
        return std::nullopt;
    }
    juce::Result setText(const juce::String& key, const juce::String& value, juce::UndoManager* undo) override
    {
        if (const auto row = rowOf(key, "name"))
        {
            const auto name = value.trim();
            if (name.isEmpty()) return juce::Result::fail("An articulation needs a name.");
            state.setProperty(nameID(*row), name, undo);
            return juce::Result::ok();
        }
        if (const auto row = rowOf(key, "trigger"))
        {
            const auto parsed = parseTrigger(value);
            if (!parsed) return juce::Result::fail("Type a note (\"C0\"), a CC and value (\"CC32 3\"), a program (\"PC 5\") or a channel (\"Ch 2\").");
            for (int other = 0; other < zones() && parsed->kind != Trigger::none; ++other)
                if (other != *row && trigger(other) == *parsed)
                    return juce::Result::fail(rowName(other) + " already uses " + triggerText(*parsed) + ".");
            state.setProperty(triggerID(*row), parsed->pack(), undo);
            return juce::Result::ok();
        }
        if (const auto row = rowOf(key, "out"))
        {
            const auto parsed = parseSends(value);
            if (!parsed) return juce::Result::fail(sendsError);
            state.setProperty(outID(*row), parsed->text(), undo);
            return juce::Result::ok();
        }
        if (const auto row = rowOf(key, "velzones"))
        {
            const auto parsed = composer::articulationmap::parseZones(value);
            if (!parsed) return juce::Result::fail("Type up to 8 velocity zones as low-high:milliseconds, for example 0-50:300, 51-127:200 (ascending, 0-500 ms).");
            setOrRemove(zonesID(*row), composer::articulationmap::formatZones(*parsed), undo);
            return juce::Result::ok();
        }
        if (const auto row = rowOf(key, "firstnote"))
        {
            const auto trimmed = value.trim();
            if (trimmed.isNotEmpty() && (!trimmed.containsOnly("0123456789") || trimmed.length() > 3 || trimmed.getIntValue() > static_cast<int>(maximumAdvanceMs)))
                return juce::Result::fail("Type the first-note advance in milliseconds (0-500), or leave it empty.");
            setOrRemove(firstNoteID(*row), trimmed, undo);
            return juce::Result::ok();
        }
        return juce::Result::fail("Unknown node setting.");
    }

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        SplitNode::initialise(info);
        resetAll();
    }
    void reset() override { SplitNode::reset(); resetAll(); }

    // The track's clip feed writes here; see ClipAdvance.h.
    composer::advance::Channel::Ptr feed { new composer::advance::Channel() };
    std::array<Bound, maximumRows> advances;
    Bound active;
    std::atomic<bool> directionOverflow { false }, unavailableDirection { false }, invalidSends { false };

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* midi = fc.bufferForMidiMessages;
        if (midi == nullptr) return;
        const auto access = outputConfiguration.getScopedAccess();
        const auto* configuration = access.get();
        const auto timingAccess = timingConfiguration.getScopedAccess();
        timing = timingAccess.get();
        if (configuration != nullptr && configuration->generation != appliedSendsGeneration)
        { sent.fill(-1); appliedSendsGeneration = configuration->generation; }
        const int rows = zones();
        const bool badSends = configuration == nullptr || std::any_of(configuration->rows.begin(), configuration->rows.begin() + rows,
            [](const auto& s) { return !s.valid; });
        if (badSends) invalidSends.store(true, std::memory_order_relaxed);
        followParameter(rows);
        out.clear();
        auto& channel = *feed;
        const bool fresh = channel.serial != lastSerial;
        if (fresh) consumedSamples = 0;
        const bool fed = fresh || (channel.blockSamples > 0 && consumedSamples < channel.blockSamples);
        const auto referenceStart = channel.blockStart + consumedSamples;
        directionSnapshot = fed ? channel.directions : nullptr;
        const bool advanced = fed && channel.advanced;
        for (int r = 0; r < maximumRows; ++r) skipFirst[static_cast<size_t>(r)] = read(static_cast<size_t>(r + 1)) != 0;
        if (midi->isAllNotesOff)
        {
            directionFailed = false;
            liveRoutes.fill(0);
            liveEaten.fill(0);
            sent.fill(-1);
            flushClip(fc.midiBufferOffset);
            flushDirectedLive(fc.midiBufferOffset);
        }
        if (fresh)
        {
            if (wasAdvanced && !channel.advanced) flushClip(fc.midiBufferOffset);
            wasAdvanced = channel.advanced;
            if (channel.rebuilt && !channel.reset)
            {
                queue.clear(); directedClip.retainStarted(referenceStart);
                for (auto& route : clipRoutes) if (route.on && route.at >= referenceStart) route = {};
            }
            if (channel.serial != lastSerial + 1 || channel.reset)
            { directionFailed = false; flushClip(fc.midiBufferOffset); flushDirectedLive(fc.midiBufferOffset); }
            lastSerial = channel.serial;
        }
        else if (!fed)
        { if (!queue.empty() || anyClipNote) flushClip(fc.midiBufferOffset); flushDirectedLive(fc.midiBufferOffset); }
        const bool failedBefore = directionFailed;
        directedLiveBefore = directedLive; directedClipBefore = directedClip;
        // Live input (and clip MIDI nobody reads ahead) plays at once.
        for (const auto& message : *midi)
            if (!(advanced && (message.composerAttack.part != 0 || channel.isClipSource(message.mpeSourceID)
                || (directionSnapshot && message.composerAttack.part != 0 && directionSnapshot->find(message.composerAttack.part))))) live(message, rows);
        if (advanced && !channel.overflow)
        {
            if (fresh)
            {
                if (channel.reset || channel.rebuilt) chase(channel, rows);
                for (const auto& event : channel.events) schedule(event.due, event.message, rows, referenceStart, channel.sampleRate, event.context, event.attackTime, event.offTime);
                resumedPhrases.clear();
            }
            release(referenceStart, fc.bufferNumSamples, channel.sampleRate, fc.midiBufferOffset);
            blockEnd = referenceStart + fc.bufferNumSamples;
        }
        if (channel.overflow && fed) markDirectionOverflow();
        if (badSends)
        {
            directionFailed = true; queue.clear();
            out.erase(std::remove_if(out.begin(), out.end(), [](const Item& item) { return !item.message.isNoteOff(); }), out.end());
        }
        for (size_t i = 0; i < out.size(); ++i) out[i].order = i;
        std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.time == b.time ? a.order < b.order : a.time < b.time; });
        const auto requiredOutput = [&]
        {
            size_t count = out.size(); auto last = sent;
            for (const auto& item : out)
            {
                if (item.setupOnly) --count;
                if ((item.setupOnly || item.message.isNoteOn()) && item.row >= 0 && configuration != nullptr)
                {
                    const auto& sends = configuration->rows[static_cast<size_t>(item.row)];
                    const auto ch = static_cast<size_t>((sends.channel != 0 ? sends.channel : item.message.getChannel()) - 1);
                    if (item.setupOnly || item.row != last[ch])
                    {
                        count += static_cast<size_t>(sends.events());
                        last[ch] = item.row;
                    }
                }
            }
            return count;
        };
        if (requiredOutput() > static_cast<size_t>(midi::eventCapacity)) markDirectionOverflow();
        if (!failedBefore && directionFailed)
        {
            queue.clear(); directedLive = directedLiveBefore; directedClip = directedClipBefore;
            directedClip.retainStarted(referenceStart); blockEnd = referenceStart;
            out.erase(std::remove_if(out.begin(), out.end(), [](const Item& item)
                { return item.message.composerAttack.isDirected() && !item.message.isNoteOff(); }), out.end());
            if (requiredOutput() > static_cast<size_t>(midi::eventCapacity))
                out.erase(std::remove_if(out.begin(), out.end(), [](const Item& item) { return !item.message.isNoteOff(); }), out.end());
        }
        if (directionFailed) { flushDirectedLive(fc.midiBufferOffset); flushDirectedClip(fc.midiBufferOffset); }
        if (requiredOutput() > static_cast<size_t>(midi::eventCapacity))
        {
            markDirectionOverflow();
            out.erase(std::remove_if(out.begin(), out.end(), [](const Item& item) { return !item.message.isNoteOff(); }), out.end());
        }
        for (size_t i = 0; i < out.size(); ++i) out[i].order = i;
        std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.time == b.time ? a.order < b.order : a.time < b.time; });
        const bool allOff = midi->isAllNotesOff;
        midi->clear();
        midi->isAllNotesOff = allOff;
        int count = 0;
        const auto add = [&](const tracktion::MidiMessageWithSource& m, double time, int row)
        {
            if (count >= static_cast<int>(rowsOut.size())) { markDirectionOverflow(); return; }
            auto tagged = m;
            tagged.composerAttack.routedTarget = itemID.getRawID(); tagged.composerAttack.routedRow = row;
            midi->add(std::move(tagged), time);
            if (count < static_cast<int>(rowsOut.size())) rowsOut[(size_t) count++] = static_cast<std::int8_t>(row);
        };
        // In the order the instrument hears them: a note in another articulation than the last
        // keyswitch sent takes its row's keyswitch just before it, at the note's (advanced) time.
        for (const auto& item : out)
        {
            if ((item.setupOnly || item.message.isNoteOn()) && item.row >= 0 && configuration != nullptr)
            {
                const auto& sends = configuration->rows[static_cast<size_t>(item.row)];
                const int ch = sends.channel != 0 ? sends.channel : item.message.getChannel();
                if (item.setupOnly || sent[static_cast<size_t>(ch - 1)] != item.row)
                {
                    sent[static_cast<size_t>(ch - 1)] = item.row;
                    for (int i = 0; i < sends.count; ++i)
                    {
                        const auto& e = sends.entries[static_cast<size_t>(i)];
                        if (e.kind == ArticulationSends::Entry::note)
                        {
                            add({ juce::MidiMessage::noteOn(ch, e.a, (juce::uint8) sends.velocity), source }, item.time, item.row);
                            add({ juce::MidiMessage::noteOff(ch, e.a), source }, item.time, item.row);
                        }
                        else if (e.kind == ArticulationSends::Entry::controller)
                            add({ juce::MidiMessage::controllerEvent(ch, e.a, e.b), source }, item.time, item.row);
                        else
                        {
                            if (e.kind == ArticulationSends::Entry::bankProgram)
                            {
                                add({ juce::MidiMessage::controllerEvent(ch, 0, e.a), source }, item.time, item.row);
                                add({ juce::MidiMessage::controllerEvent(ch, 32, e.b), source }, item.time, item.row);
                            }
                            add({ juce::MidiMessage::programChange(ch, e.kind == ArticulationSends::Entry::program ? e.a : e.c), source }, item.time, item.row);
                        }
                    }

                }
            }
            if (!item.setupOnly) add(item.message, item.time, item.row);
        }
        outCount = count;
        playing.store(current, std::memory_order_relaxed);
        if (fed) { consumedSamples += fc.bufferNumSamples; blockEnd = referenceStart + fc.bufferNumSamples; }
        directionSnapshot = nullptr;
    }

    void applyBypassedToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* midi = fc.bufferForMidiMessages;
        if (midi == nullptr) return;
        out.clear(); directionSnapshot = nullptr;
        flushClip(fc.midiBufferOffset);
        if (midi->isAllNotesOff) { flushDirectedLive(fc.midiBufferOffset); liveRoutes.fill(0); liveEaten.fill(0); }
        for (const auto& message : *midi)
        {
            if (message.composerAttack.isDirected())
            {
                if (message.isNoteOn())
                {
                    if (!directedLive.add(message.composerAttack, slot(message), midi::noDirection, 0, message.mpeSourceID))
                    { directionOverflow.store(true, std::memory_order_relaxed); flushDirectedLive(message.getTimeStamp()); continue; }
                }
                else if (message.isNoteOff())
                    if (const auto route = directedLive.take(message.composerAttack, slot(message)))
                    {
                        auto off = message; off.composerAttack = route->context; off.mpeSourceID = route->source;
                        emit({ message.getTimeStamp(), off, route->value >= 0 ? route->value : -1 }); continue;
                    }
            }
            emit({ message.getTimeStamp(), message, -1 });
        }
        const auto allOff = midi->isAllNotesOff;
        midi->clear(); midi->isAllNotesOff = allOff;
        int count = 0;
        for (const auto& item : out)
        {
            auto tagged = item.message;
            tagged.composerAttack.routedTarget = itemID.getRawID(); tagged.composerAttack.routedRow = item.row;
            midi->add(std::move(tagged), item.time);
            rowsOut[static_cast<size_t>(count++)] = static_cast<std::int8_t>(item.row);
        }
        outCount = count; lastSerial = feed->serial; sent.fill(-1);
    }

protected:
    void mirrored() override
    {
        SendsConfiguration next;
        for (int r = 0; r < maximumRows; ++r)
        {
            triggers[(size_t) r].store(trigger(r).pack(), std::memory_order_relaxed);
            next.rows[static_cast<size_t>(r)] = sends(r);
        }
        if (sendsGeneration == 0 || next.rows != publishedSends)
        {
            publishedSends = next.rows; next.generation = ++sendsGeneration;
            auto retired = outputConfiguration.pushNonRealTime(std::move(next));
        }
        TimingConfiguration timingNext;
        for (int r = 0; r < maximumRows; ++r)
        {
            auto& row = timingNext.rows[static_cast<size_t>(r)];
            if (const auto zones = composer::articulationmap::parseZones(state[zonesID(r)].toString()))
                for (const auto& z : *zones) row.zones[static_cast<size_t>(row.count++)] = { z.low, z.high, static_cast<float>(z.advanceMs) };
            const auto first = state[firstNoteID(r)].toString();
            row.firstNoteMs = first.isNotEmpty() ? juce::jlimit(0.0f, maximumAdvanceMs, first.getFloatValue()) : -1.0f;
        }
        if (timingGeneration == 0 || !(timingNext.rows == publishedTiming))
        {
            publishedTiming = timingNext.rows; ++timingGeneration;
            auto retired = timingConfiguration.pushNonRealTime(std::move(timingNext));
        }
    }

private:
    struct Item { double time; tracktion::MidiMessageWithSource message; int row; size_t order = 0; bool setupOnly = false; };
    struct Pending { std::int64_t due; juce::MidiMessage message; int row; composer::midi::AttackContext context; std::uint64_t owner = 0; };
    struct Route { int row = -1; std::int64_t at = 0; bool on = false; composer::midi::AttackContext context; std::int64_t advance = 0; };

    static juce::Identifier nameID(int row) { return "composerMidi_name" + juce::String(row + 1); }
    static juce::Identifier triggerID(int row) { return "composerMidi_trigger" + juce::String(row + 1); }
    static juce::Identifier outID(int row) { return "composerMidi_out" + juce::String(row + 1); }
    static juce::Identifier zonesID(int row) { return "composerMidi_velzones" + juce::String(row + 1); }
    static juce::Identifier firstNoteID(int row) { return "composerMidi_firstnote" + juce::String(row + 1); }
    void setOrRemove(const juce::Identifier& id, const juce::String& value, juce::UndoManager* undo)
    { if (value.isEmpty()) state.removeProperty(id, undo); else state.setProperty(id, value, undo); }
    static std::optional<int> rowOf(const juce::String& key, const juce::String& prefix)
    {
        if (!key.startsWith(prefix) || key.length() <= prefix.length() || !key.substring(prefix.length()).containsOnly("0123456789")) return std::nullopt;
        const auto row = key.substring(prefix.length()).getIntValue() - 1;
        return juce::isPositiveAndBelow(row, maximumRows) ? std::optional<int>(row) : std::nullopt;
    }
    static int slot(const juce::MidiMessage& m) { return (juce::jlimit(1, 16, m.getChannel()) - 1) * 128 + m.getNoteNumber(); }
    int rowAt(int index) const { return juce::isPositiveAndBelow(index, outCount) ? rowsOut[(size_t) index] : -1; }
    Trigger triggerAt(int row) const { return Trigger::unpack(triggers[(size_t) row].load(std::memory_order_relaxed)); }

    // The row a trigger message selects (channels route single notes instead), or none.
    std::optional<int> matched(const juce::MidiMessage& m, int rows) const
    {
        for (int r = 0; r < rows; ++r)
        {
            const auto t = triggerAt(r);
            if ((t.kind == Trigger::note && m.isNoteOn() && m.getNoteNumber() == t.number)
                || (t.kind == Trigger::controller && m.isController() && m.getControllerNumber() == t.number && m.getControllerValue() == t.value)
                || (t.kind == Trigger::program && m.isProgramChange() && m.getProgramChangeNumber() == t.number))
                return r;
        }
        return std::nullopt;
    }
    int rowForNote(const juce::MidiMessage& m, int rows) const
    {
        for (int r = 0; r < rows; ++r)
            if (const auto t = triggerAt(r); t.kind == Trigger::channel && m.getChannel() == t.number) return r;
        return juce::jlimit(0, rows - 1, current);
    }
    // Automation and macros move the parameter; the latest of trigger and parameter wins.
    void followParameter(int rows)
    {
        const int value = juce::jlimit(0, maximumRows - 1, juce::roundToInt(active.get()));
        if (value != lastParameter) { lastParameter = value; current = value; }
        current = juce::jlimit(0, rows - 1, current);
    }
    // The row's advance in samples; a note velocity (1-127) picks its velocity zone when the row has any.
    std::int64_t advanceOf(int row, double rate, int velocity = -1) const
    {
        row = juce::jlimit(0, maximumRows - 1, row);
        auto milliseconds = advances[(size_t) row].get();
        if (velocity >= 0 && timing != nullptr)
        {
            const auto& rowTiming = timing->rows[(size_t) row];
            for (int i = 0; i < rowTiming.count; ++i)
                if (velocity >= rowTiming.zones[(size_t) i].low && velocity <= rowTiming.zones[(size_t) i].high)
                { milliseconds = rowTiming.zones[(size_t) i].ms; break; }
        }
        return static_cast<std::int64_t>(std::llround(juce::jlimit(0.0f, maximumAdvanceMs, milliseconds) * rate / 1000.0));
    }

    void selectLiveTrigger(int row, const tracktion::MidiMessageWithSource& message)
    {
        current = row;
        // Clip selectors retain attack/chase timing; physical selectors explicitly reassert Sends now.
        if (message.composerAttack.part == 0 && !feed->isClipSource(message.mpeSourceID))
            emit({ message.getTimeStamp(), message, row, 0, true });
    }

    void live(const tracktion::MidiMessageWithSource& m, int rows)
    {
        const auto time = m.getTimeStamp();
        if (m.composerAttack.isDirected())
        {
            if (m.isNoteOn())
            {
                if (directionFailed) return;
                const auto resolved = directionSnapshot ? directionSnapshot->rowFor(m.composerAttack) : midi::unavailableDirection;
                const auto row = resolved == midi::noDirection ? rowForNote(m, rows) : resolved;
                if (resolved == midi::unavailableDirection) unavailableDirection.store(true, std::memory_order_relaxed);
                if (!directedLive.add(m.composerAttack, slot(m), row, 0, m.mpeSourceID))
                { markDirectionOverflow(); return; }
                if (row >= 0) emit({ time, m, row });
                return;
            }
            if (m.isNoteOff())
            {
                if (const auto route = directedLive.take(m.composerAttack, slot(m)); route && route->value != midi::unavailableDirection)
                {
                    auto off = m; off.composerAttack = route->context; off.mpeSourceID = route->source;
                    emit({ time, off, route->value >= 0 ? route->value : -1 });
                }
                return;
            }
            emit({ time, m, -1 }); return;
        }
        if (m.isNoteOn())
        {
            if (const auto row = matched(m, rows)) { selectLiveTrigger(*row, m); liveEaten[(size_t) slot(m)] = 1; return; }
            const int row = rowForNote(m, rows);
            liveRoutes[(size_t) slot(m)] = static_cast<std::uint8_t>(row + 1);
            emit({ time, m, row });
            return;
        }
        if (m.isNoteOff())
        {
            auto& eaten = liveEaten[(size_t) slot(m)];
            if (eaten != 0) { eaten = 0; return; }
            auto& route = liveRoutes[(size_t) slot(m)];
            emit({ time, m, route == 0 ? -1 : route - 1 });
            route = 0;
            return;
        }
        if (const auto row = matched(m, rows)) { selectLiveTrigger(*row, m); return; } // trigger CC or program: eaten
        emit({ time, m, -1 });
    }

    // A clip event read ahead: it plays at `due` less its output's advance, never before this block.
    void schedule(std::int64_t due, const juce::MidiMessage& m, int rows, std::int64_t start, double rate, composer::midi::AttackContext context,
                  double attackTime = std::numeric_limits<double>::quiet_NaN(), double offTime = std::numeric_limits<double>::quiet_NaN())
    {
        if (context.isDirected() && (m.isNoteOn() || m.isNoteOff()))
        {
            if (m.isNoteOn())
            {
                if (directionFailed) return;
                if (directedClip.hasAttack(context, slot(m))) return;
                const auto resolved = directionSnapshot ? directionSnapshot->rowFor(context) : midi::unavailableDirection;
                const auto row = resolved == midi::noDirection ? rowForNote(m, rows) : resolved;
                if (row < 0) unavailableDirection.store(true, std::memory_order_relaxed);
                const auto shift = row >= 0 ? noteAdvance(row, m, context, attackTime, offTime, rate) : 0;
                const auto at = row >= 0 ? std::max(start, due - shift) : due;
                if (!directedClip.add(context, slot(m), row, at, source, shift))
                { markDirectionOverflow(); return; }
                if (row >= 0) enqueue({ at, m, row, context });
            }
            else if (const auto route = directedClip.take(context, slot(m), true))
            {
                if (route->value >= 0) enqueue({ std::max(route->due, due - route->advance), m, route->value, route->context, route->order });
                else directedClip.erase(route->order);
            }
            return;
        }
        if (m.isNoteOn())
        {
            const auto& held = clipRoutes[(size_t) slot(m)];
            if (held.on && held.at < start && held.context.part == context.part && held.context.sourceTime == context.sourceTime) return;
            if (const auto row = matched(m, rows)) { current = *row; clipEaten[(size_t) slot(m)] = 1; return; }
            const int row = rowForNote(m, rows);
            const auto shift = noteAdvance(row, m, context, attackTime, offTime, rate);
            const auto at = std::max(start, due - shift);
            clipRoutes[(size_t) slot(m)] = { row, at, true, context, shift };
            anyClipNote = true;
            enqueue({ at, m, row, context });
            return;
        }
        if (m.isNoteOff())
        {
            auto& eaten = clipEaten[(size_t) slot(m)];
            if (eaten != 0) { eaten = 0; return; }
            const auto& route = clipRoutes[(size_t) slot(m)];
            if (!route.on) return;
            // The note keeps its output's advance; it never ends before it starts.
            enqueue({ std::max(route.at, due - route.advance), m, route.row, route.context });
            return;
        }
        if (const auto row = matched(m, rows)) { current = *row; return; }
        // Controllers, bends and the rest reach every output, each with its own advance.
        for (int r = 0; r < rows; ++r) enqueue({ std::max(start, due - advanceOf(r, rate)), m, r });
    }
    void enqueue(Pending pending)
    {
        if (queue.size() >= static_cast<size_t>(midi::eventCapacity)) { markDirectionOverflow(); return; }
        const auto at = std::upper_bound(queue.begin(), queue.end(), pending.due, [](std::int64_t due, const Pending& p) { return due < p.due; });
        queue.insert(at, std::move(pending));
    }
    void release(std::int64_t start, int samples, double rate, double offset)
    {
        size_t done = 0;
        for (; done < queue.size() && queue[done].due < start + samples; ++done)
        {
            auto& p = queue[done];
            if (p.message.isNoteOff())
            {
                if (p.owner != 0) directedClip.erase(p.owner);
                else
                {
                    auto& route = clipRoutes[(size_t) slot(p.message)];
                    // Only its own note: the same pitch read ahead since then keeps its route for its note-off.
                    if (route.on && route.row == p.row && route.context.part == p.context.part
                        && route.context.sourceTime == p.context.sourceTime) route = {};
                }
            }
            tracktion::MidiMessageWithSource message(juce::MidiMessage(p.message), source);
            message.composerAttack = p.context;
            emit({ offset + static_cast<double>(std::max<std::int64_t>(0, p.due - start)) / rate, message, p.row });
        }
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(done));
    }
    // A jump or stop: queued events go, clip notes already sounding end now.
    void flushClip(double offset)
    {
        queue.clear();
        flushDirectedClip(offset);
        for (int s = 0; s < static_cast<int>(clipRoutes.size()); ++s)
        {
            auto& route = clipRoutes[(size_t) s];
            if (route.on && route.at < blockEnd)
            {
                tracktion::MidiMessageWithSource off(juce::MidiMessage::noteOff(s / 128 + 1, s % 128), source);
                off.composerAttack = route.context;
                emit({ offset, off, route.row });
            }
            route = {};
        }
        clipEaten.fill(0);
        phrases.clear(); resumedPhrases.clear();
        anyClipNote = false;
        sent.fill(-1); // after a start, jump or stop each channel hears its setup again
    }
    bool emit(Item item)
    {
        if (out.size() >= static_cast<size_t>(midi::eventCapacity)) { markDirectionOverflow(); return false; }
        out.push_back(std::move(item)); return true;
    }
    void markDirectionOverflow() { directionFailed = true; directionOverflow.store(true, std::memory_order_relaxed); }
    void flushDirectedClip(double offset)
    {
        directedClip.drain([&](const midi::Routes::Route& route)
        {
            if (route.value < 0 || route.due >= blockEnd) return true;
            tracktion::MidiMessageWithSource off(juce::MidiMessage::noteOff(route.key / 128 + 1, route.key % 128), route.source);
            off.composerAttack = route.context;
            return emit({ offset, off, route.value });
        });
    }
    void flushDirectedLive(double offset)
    {
        directedLive.drain([&](const midi::Routes::Route& route)
        {
            if (route.value == midi::unavailableDirection) return true;
            tracktion::MidiMessageWithSource off(juce::MidiMessage::noteOff(route.key / 128 + 1, route.key % 128), route.source);
            off.composerAttack = route.context;
            return emit({ offset, off, route.value >= 0 ? route.value : -1 });
        });
    }
    std::int64_t noteAdvance(int row, const juce::MidiMessage& message, const midi::AttackContext& context,
                             double time, double end, double rate)
    {
        const auto resumed = resumedPhrases.take(context, slot(message), false, true);
        const bool connected = resumed ? resumed->value == row && resumed->due != 0
                                       : phrases.attack(message.getChannel(), row, time, end);
        auto advance = advanceOf(row, rate, message.getVelocity());
        // D128: a phrase's first note may take its own advance (unless the row skips it altogether).
        if (!connected && !skipFirst[static_cast<size_t>(row)] && timing != nullptr)
            if (const auto first = timing->rows[static_cast<size_t>(juce::jlimit(0, maximumRows - 1, row))].firstNoteMs; first >= 0.0f)
                advance = static_cast<std::int64_t>(std::llround(first * rate / 1000.0));
        if (!skipFirst[static_cast<size_t>(row)]) return advance;
        if (!connected) return 0;
        // A transition cannot precede the unadvanced phrase attack when the interval is very short.
        const auto available = resumed ? resumed->advance
            : static_cast<std::int64_t>(std::llround(phrases.sinceStart(message.getChannel(), row, time) * rate));
        return std::min(advance, available);
    }
    // Replay original attacks for phrase/chase state; resumed output timestamps cannot define legato.
    void chase(const composer::advance::Channel& channel, int rows)
    {
        phrases.clear(); resumedPhrases.clear();
        if (channel.timeline == nullptr) return;
        for (const auto& event : *channel.timeline)
        {
            if (event.time >= channel.resetTime) break;
            if (!event.context.isDirected())
                if (const auto row = matched(event.message, rows)) { current = *row; continue; }
            if (!event.message.isNoteOn()) continue;
            const auto resolved = event.context.isDirected() && directionSnapshot ? directionSnapshot->rowFor(event.context) : midi::noDirection;
            auto row = resolved == midi::noDirection ? rowForNote(event.message, rows) : resolved;
            // A rebuilt graph must seed phrases from held ownership, even if selectors were edited.
            if (const auto* held = directedClip.findAttack(event.context, slot(event.message))) row = held->value;
            else if (const auto& held = clipRoutes[static_cast<size_t>(slot(event.message))]; held.on
                && held.context.part == event.context.part && held.context.sourceTime == event.context.sourceTime) row = held.row;
            if (row < 0) continue;
            const bool connected = phrases.attack(event.message.getChannel(), row, event.time, event.offTime);
            if (event.offTime > channel.resetTime && !resumedPhrases.add(event.context, slot(event.message), row, connected ? 1 : 0, 0,
                static_cast<std::int64_t>(std::llround(phrases.sinceStart(event.message.getChannel(), row, event.time) * channel.sampleRate))))
                markDirectionOverflow();
        }
    }
    void resetAll()
    {
        liveRoutes.fill(0);
        liveEaten.fill(0);
        clipEaten.fill(0);
        phrases.clear(); resumedPhrases.clear();
        for (auto& route : clipRoutes) route = {};
        queue.clear();
        anyClipNote = false;
        lastParameter = -1;
        sent.fill(-1);
        followParameter(zones());
        lastSerial = feed->serial;
        outCount = 0;
        directedLive.clear(); directedClip.clear(); directionSnapshot = nullptr;
        directionFailed = false;
        consumedSamples = feed->blockSamples; blockEnd = 0; wasAdvanced = feed->advanced;
    }

    // D128: per-row advance by velocity zone and for the first note of a phrase; read on the audio thread like the Sends.
    struct TimingZone { int low = 0, high = 127; float ms = 0.0f; bool operator==(const TimingZone& o) const { return low == o.low && high == o.high && ms == o.ms; } };
    struct RowTiming
    {
        std::array<TimingZone, composer::articulationmap::nodeMaximumZones> zones {};
        int count = 0;
        float firstNoteMs = -1.0f; // negative: none
        bool operator==(const RowTiming& o) const { return zones == o.zones && count == o.count && firstNoteMs == o.firstNoteMs; }
    };
    struct TimingConfiguration { std::array<RowTiming, maximumRows> rows {}; };
    tracktion::graph::LockFreeObject<TimingConfiguration> timingConfiguration;
    std::array<RowTiming, maximumRows> publishedTiming {};
    std::uint64_t timingGeneration = 0;
    const TimingConfiguration* timing = nullptr; // valid inside applyToBuffer only
    struct SendsConfiguration { std::array<ArticulationSends, maximumRows> rows {}; std::uint64_t generation = 0; };
    tracktion::graph::LockFreeObject<SendsConfiguration> outputConfiguration;
    std::array<ArticulationSends, maximumRows> publishedSends {};
    std::uint64_t sendsGeneration = 0, appliedSendsGeneration = 0;
    std::array<std::atomic<int>, maximumRows> triggers {};
    std::array<int, 16> sent {};
    std::array<std::uint8_t, 16 * 128> liveRoutes {}, liveEaten {}, clipEaten {};
    std::array<Route, 16 * 128> clipRoutes {};
    std::vector<Pending> queue;
    std::vector<Item> out;
    midi::Routes directedLive, directedClip, directedLiveBefore, directedClipBefore, resumedPhrases;
    midi::ArticulationPhrases phrases;
    std::array<bool, maximumRows> skipFirst {};
    const midi::DirectionSnapshot* directionSnapshot = nullptr;
    int consumedSamples = 0;
    bool wasAdvanced = true;
    bool directionFailed = false;
    std::array<std::int8_t, 4096> rowsOut {};
    int outCount = 0, current = 0, lastParameter = -1;
    std::atomic<int> playing { 0 };
    std::uint64_t lastSerial = 0;
    std::int64_t blockEnd = 0;
    bool anyClipNote = false;
    tracktion::MPESourceID source = tracktion::createUniqueMPESourceID();
};

//==============================================================================
// Real ranges, as they sound (C3 is middle C); "Custom" when Low and High were typed.
struct InstrumentRange { const char* name; int low, high; };
inline const std::vector<InstrumentRange>& instrumentRanges()
{
    static const std::vector<InstrumentRange> ranges {
        { "Piccolo", 74, 108 }, { "Flute", 60, 96 }, { "Alto flute", 55, 91 }, { "Oboe", 58, 91 }, { "Cor anglais", 52, 84 },
        { "Clarinet", 50, 94 }, { "Bass clarinet", 34, 77 }, { "Bassoon", 34, 75 }, { "Contrabassoon", 22, 53 },
        { "Horn", 34, 77 }, { "Trumpet", 54, 82 }, { "Trombone", 40, 72 }, { "Bass trombone", 34, 70 }, { "Tuba", 26, 65 },
        { "Timpani", 40, 57 }, { "Glockenspiel", 79, 108 }, { "Xylophone", 65, 108 }, { "Marimba", 45, 96 }, { "Celesta", 60, 108 },
        { "Harp", 23, 103 }, { "Piano", 21, 108 }, { "Soprano", 60, 81 }, { "Alto", 53, 77 }, { "Tenor", 48, 69 }, { "Bass", 40, 64 },
        { "Violin", 55, 103 }, { "Viola", 48, 91 }, { "Cello", 36, 76 }, { "Double bass", 28, 67 } };
    return ranges;
}

class RangeGuardNode final : public MidiNode
{
public:
    explicit RangeGuardNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        declare("preset", 0, static_cast<int>(instrumentRanges().size()), 0); // 0: custom
        low.bind(*this, noteParameter(*this, "low", "Low", 0, 127), "Low", 55.0f);
        high.bind(*this, noteParameter(*this, "high", "High", 0, 127), "High", 103.0f);
    }
    ~RangeGuardNode() override { notifyListenersOfDeletion(); low.release(); high.release(); }
    static const char* getPluginName() { return "Range Guard"; }
    juce::String getName() const override { return "Range Guard"; }
    juce::String getPluginType() override { return rangeGuardType; }
    static juce::StringArray presetNames()
    {
        juce::StringArray names { "Custom" };
        for (const auto& range : instrumentRanges()) names.add(range.name);
        return names;
    }
    // A preset writes its range; typed limits that differ from it read as Custom.
    std::optional<int> setting(const juce::String& key) const override
    {
        if (key != "preset") return MidiNode::setting(key);
        const auto chosen = MidiNode::setting(key).value_or(0);
        if (chosen > 0)
        {
            const auto& range = instrumentRanges()[(size_t) chosen - 1];
            if (juce::roundToInt(low.value.get()) == range.low && juce::roundToInt(high.value.get()) == range.high) return chosen;
        }
        return 0;
    }
    juce::Result setSetting(const juce::String& key, int value, juce::UndoManager* undo) override
    {
        if (const auto result = MidiNode::setSetting(key, value, undo); result.failed() || key != "preset" || value == 0) return result;
        const auto& range = instrumentRanges()[(size_t) value - 1];
        low.value.setValue(static_cast<float>(range.low), undo);
        high.value.setValue(static_cast<float>(range.high), undo);
        return juce::Result::ok();
    }
    std::pair<int, int> range() const
    {
        const int a = juce::roundToInt(low.get()), b = juce::roundToInt(high.get());
        return { std::min(a, b), std::max(a, b) };
    }
    // An out-of-range note moves by octaves to the nearest one inside; with none inside (a range
    // under an octave), to the nearest limit.
    static int fold(int pitch, int lowest, int highest)
    {
        if (pitch >= lowest && pitch <= highest) return pitch;
        int moved = pitch;
        if (pitch < lowest) while (moved < lowest) moved += 12;
        else while (moved > highest) moved -= 12;
        if (moved >= lowest && moved <= highest) return moved;
        return pitch < lowest ? lowest : highest;
    }
    Bound low, high;

protected:
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        const auto [a, b] = range();
        return Note { channel, fold(pitch, a, b), velocity };
    }
};

//==============================================================================
// Controllers renamed: CC a arrives as CC b, value unchanged. One row per source CC.
class CcRemapNode final : public MidiNode
{
public:
    explicit CcRemapNode(tracktion::PluginCreationInfo info) : MidiNode(info) { mirrored(); }
    ~CcRemapNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "CC Remap"; }
    juce::String getName() const override { return "CC Remap"; }
    juce::String getPluginType() override { return ccRemapType; }
    using Row = std::pair<int, int>;
    // "1>11 2>21": rows in the order they were added.
    static std::optional<std::vector<Row>> parse(const juce::String& text)
    {
        std::vector<Row> rows;
        for (const auto& token : juce::StringArray::fromTokens(text, " ", {}))
        {
            if (token.isEmpty()) continue;
            const auto from = token.upToFirstOccurrenceOf(">", false, false), to = token.fromFirstOccurrenceOf(">", false, false);
            if (!from.containsOnly("0123456789") || !to.containsOnly("0123456789") || from.isEmpty() || to.isEmpty()) return std::nullopt;
            const int a = from.getIntValue(), b = to.getIntValue();
            if (a > 127 || b > 127) return std::nullopt;
            if (std::any_of(rows.begin(), rows.end(), [a](const Row& row) { return row.first == a; })) return std::nullopt;
            rows.push_back({ a, b });
        }
        return rows;
    }
    static juce::String format(const std::vector<Row>& rows)
    {
        juce::StringArray tokens;
        for (const auto& [a, b] : rows) tokens.add(juce::String(a) + ">" + juce::String(b));
        return tokens.joinIntoString(" ");
    }
    std::vector<Row> rows() const { return parse(state[mapID].toString()).value_or(std::vector<Row> {}); }
    std::optional<juce::String> text(const juce::String& key) const override
    {
        if (key == "map") return format(rows());
        return std::nullopt;
    }
    juce::Result setText(const juce::String& key, const juce::String& value, juce::UndoManager* undo) override
    {
        if (key != "map") return juce::Result::fail("Unknown node setting.");
        const auto parsed = parse(value);
        if (!parsed) return juce::Result::fail("A source CC can appear in one row only (0-127).");
        state.setProperty(mapID, format(*parsed), undo);
        return juce::Result::ok();
    }

protected:
    void mirrored() override
    {
        std::array<int, 128> next;
        next.fill(-1);
        for (const auto& [a, b] : rows()) next[(size_t) a] = b;
        for (size_t i = 0; i < next.size(); ++i) targets[i].store(next[i], std::memory_order_relaxed);
    }
    bool other(juce::MidiMessage& m) override
    {
        if (!m.isController()) return true;
        const int target = targets[(size_t) m.getControllerNumber()].load(std::memory_order_relaxed);
        if (target >= 0)
        {
            const auto time = m.getTimeStamp();
            m = juce::MidiMessage::controllerEvent(m.getChannel(), target, m.getControllerValue());
            m.setTimeStamp(time);
        }
        return true;
    }

private:
    inline static const juce::Identifier mapID { "composerMidi_map" };
    std::array<std::atomic<int>, 128> targets {};
};

//==============================================================================
// An arpeggiator locked to the project's grid and tempo, transport running or stopped.
class ArpeggiatorNode final : public MidiNode
{
public:
    static constexpr int maximumSteps = 16, maximumHeld = 32;
    enum Mode { notes = 0, chord, bassChord };
    enum Order { up = 0, down, upDown, downUp, zigzag, asPlayed, random };
    static juce::StringArray modeNames() { return { "Notes", "Chord", "Bass + chord" }; }
    static juce::StringArray orderNames() { return { "Up", "Down", "Up-down", "Down-up", "Zigzag", "As played", "Random" }; }
    static juce::StringArray rateNames() { return { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32" }; }
    static juce::StringArray feelNames() { return { "Straight", "Triplet", "Dotted" }; }
    static juce::StringArray directionNames() { return { "Up", "Down", "Both" }; }
    static juce::StringArray retriggerNames() { return { "Off", "Note", "Bar" }; }

    explicit ArpeggiatorNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        workMidi.reserve(composer::midi::eventCapacity);
        declare("mode", 0, 2, 0);
        declare("order", 0, 6, 0);
        declare("ends", 0, 1, 0);      // 0 repeat the turning notes, 1 strike them once
        declare("rate", 0, 5, 4);      // 1/16
        declare("feel", 0, 2, 0);
        declare("octaves", 0, 3, 0);   // 1 to 4 octaves
        declare("direction", 0, 2, 0);
        declare("retrigger", 0, 2, 0);
        declare("latch", 0, 1, 0);
        declare("steps", 1, maximumSteps, 8);
        for (int s = 0; s < maximumSteps; ++s) { declare("rest" + juce::String(s + 1), 0, 1, 0); declare("tie" + juce::String(s + 1), 0, 1, 0); }
        const auto percent = [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; };
        const auto fromPercent = [](const juce::String& s) { return s.retainCharacters("0123456789.-").getFloatValue() / 100.0f; };
        gate.bind(*this, addParam("gate", "Gate", { 0.05f, 2.0f }, percent, fromPercent), "Gate", 0.7f);
        swing.bind(*this, addParam("swing", "Swing", { 0.0f, 0.75f }, percent, fromPercent), "Swing", 0.0f);
        strum.bind(*this, addParam("strum", "Strum", { 0.0f, 100.0f, 1.0f },
            [](float v) { return juce::String(juce::roundToInt(v)) + " ms"; },
            [](const juce::String& s) { return s.retainCharacters("0123456789.").getFloatValue(); }), "Strum", 0.0f);
        for (int s = 0; s < maximumSteps; ++s)
            velocities[(size_t) s].bind(*this, addParam("velocity" + juce::String(s + 1), "Step " + juce::String(s + 1) + " velocity", { 0.0f, 1.0f },
                                                         percent, fromPercent), "Velocity" + juce::String(s + 1), 1.0f);
        pending.reserve(512);
        previousPending.reserve(512);
        held.reserve(maximumHeld); strokesScratch.reserve(maximumHeld); sortedScratch.reserve(maximumHeld);
        byOrderScratch.reserve(maximumHeld);
        cycleScratch.reserve(maximumHeld * 14); pitchesScratch.reserve(maximumHeld * 7); playedScratch.reserve(maximumHeld * 7);
        declared = true;
    }
    ~ArpeggiatorNode() override
    {
        notifyListenersOfDeletion();
        for (auto* bound : { &gate, &swing, &strum }) bound->release();
        for (auto& velocity : velocities) velocity.release();
    }
    static const char* getPluginName() { return "Arpeggiator"; }
    juce::String getName() const override { return "Arpeggiator"; }
    juce::String getPluginType() override { return arpeggiatorType; }

    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        MidiNode::initialise(info);
        rate = info.sampleRate > 0 ? info.sampleRate : 44100.0;
        adoptTempo();
        clearAll();
    }
    void initialiseWithoutStopping(const tracktion::PluginInitialisationInfo&) override { adoptTempo(); }
    void reset() override { MidiNode::reset(); clearAll(); }

    // Set by the clip feed when the arpeggiator sits after an advanced articulation output: its
    // notes arrive that early, so its grid moves with them.
    std::atomic<float> gridAdvanceMs { 0.0f };
    Bound gate, swing, strum;
    std::array<Bound, maximumSteps> velocities;

    // The notes one step plays from the held ones: a pure function, so the checks can drive it.
    struct Held { int pitch, velocity, channel, order; composer::midi::AttackContext context {}; bool contextual = false; };
    std::atomic<bool> contextOverflow { false }; // B3 playback owner must poll and report this latched fault.
    static std::vector<int> octaveOffsets(int octaves, int direction)
    {
        std::vector<int> offsets;
        const int span = juce::jlimit(1, 4, octaves) - 1;
        if (direction == 1) for (int o = -span; o <= 0; ++o) offsets.push_back(o * 12);
        else if (direction == 2) for (int o = -span; o <= span; ++o) offsets.push_back(o * 12);
        else for (int o = 0; o <= span; ++o) offsets.push_back(o * 12);
        return offsets;
    }
    // The cycle the order walks for one octave layout (Notes mode).
    static std::vector<int> cycle(const std::vector<Held>& held, int order, bool once, int octaves, int direction)
    {
        std::vector<int> result, pitches, played;
        std::vector<Held> byOrder;
        cycleInto(held, order, once, octaves, direction, result, pitches, played, byOrder);
        return result;
    }
    static void cycleInto(const std::vector<Held>& held, int order, bool once, int octaves, int direction,
                          std::vector<int>& result, std::vector<int>& pitches, std::vector<int>& played, std::vector<Held>& byOrder)
    {
        result.clear(); pitches.clear(); played.clear(); byOrder = held;
        std::sort(byOrder.begin(), byOrder.end(), [](const Held& a, const Held& b) { return a.order < b.order; });
        const int span = juce::jlimit(1, 4, octaves) - 1;
        for (int octave = direction == 0 ? 0 : -span; octave <= (direction == 1 ? 0 : span); ++octave)
            for (const auto& note : byOrder)
                if (juce::isPositiveAndBelow(note.pitch + octave * 12, 128)) played.push_back(note.pitch + octave * 12);
        pitches = played;
        std::sort(pitches.begin(), pitches.end());
        pitches.erase(std::unique(pitches.begin(), pitches.end()), pitches.end());
        const int n = static_cast<int>(pitches.size());
        const auto descending = [&] { result.assign(pitches.rbegin(), pitches.rend()); };
        switch (order)
        {
            case down: descending(); break;
            case upDown: case downUp:
            {
                // Repeat strikes the turning notes twice (C E G G E C); once strikes them once (C E G E).
                if (order == upDown) result = pitches; else descending();
                for (int i = 0; i < n; ++i)
                    if (!once || (i != 0 && i != n - 1)) result.push_back(result[(size_t) (n - 1 - i)]);
                break;
            }
            case zigzag:
                // Up two, back one: C G E B G D... (fewer than three notes play up).
                if (n < 3) { result = pitches; break; }
                for (int k = 0;; ++k)
                {
                    const int index = k % 2 == 0 ? k / 2 : k / 2 + 2;
                    if (index >= n) break;
                    result.push_back(pitches[(size_t) index]);
                }
                break;
            case asPlayed: result = played; break;
            default: result = pitches; break;
        }
    }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        auto* midi = fc.bufferForMidiMessages;
        if (midi == nullptr) return;
        const int samples = fc.bufferNumSamples;
        auto& output = workMidi;
        output.clear();
        midiOverflowed = false;
        if (midi->isAllNotesOff) { flush(output, fc.midiBufferOffset); held.clear(); clearContributions(); keysDown = 0; }
        previousPending = pending;
        if (unlatch.exchange(false) && keysDown == 0) { held.clear(); clearContributions(); }
        // The project grid: beats at the block's start, from the timeline while playing and from a
        // clock running at the project tempo while stopped.
        // A failed try-lock (adopt on the message thread) keeps the last grid and the free clock's beat.
        double beat = freeBeat, bpm = lastBpm, barStart = lastBarStart, barLength = lastBarLength;
        {
            const juce::SpinLock::ScopedTryLockType lock(tempoLock);
            if (lock.isLocked() && tempo != nullptr)
            {
                tempo->set(fc.editTime.getStart());
                bpm = tempo->getTempo();
                const auto signature = tempo->getTimeSignature();
                barLength = 4.0 * signature.numerator / std::max(1, signature.denominator);
                const auto here = tempo->getBeats().inBeats();
                barStart = here - tempo->getBarsBeats().beats.inBeats();
                if (fc.isPlaying) beat = here;
                else if (wasPlaying || !clockStarted) beat = here;
                lastBpm = bpm; lastBarStart = barStart; lastBarLength = barLength;
            }
        }
        // Directed clip ownership ends on a transport discontinuity; live contributors remain held.
        const bool jump = clockStarted && ((wasPlaying && !fc.isPlaying) || std::abs(beat - expectedBeat) > 1.0e-3);
        if (jump)
        {
            for (size_t i = 0; i < pending.size();)
                if (pending[i].context.isDirected())
                {
                    emitOff(output, pending[i].channel, pending[i].pitch, fc.midiBufferOffset, pending[i].context);
                    sounding[key(pending[i].channel, pending[i].pitch)] = 0;
                    pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(i));
                }
                else ++i;
            keysDown = std::max(0, keysDown - contributions.eraseDirected());
            for (auto& note : held) if (note.contextual) note.context = contributions.contextFor(static_cast<int>(key(note.channel, note.pitch)));
            held.erase(std::remove_if(held.begin(), held.end(), [&](const Held& note)
                { return note.contextual && !contributions.contains(static_cast<int>(key(note.channel, note.pitch))); }), held.end());
        }
        if (!clockStarted || jump) lastStart = -std::numeric_limits<double>::infinity();
        clockStarted = true;
        wasPlaying = fc.isPlaying;
        const double beatsPerSample = bpm / 60.0 / rate;
        const double end = beat + beatsPerSample * samples;
        // Input in time order; the steps in between play the notes held at their moment.
        double cursor = beat;
        for (const auto& message : *midi)
        {
            const auto at = std::min(end, beat + std::max(0.0, message.getTimeStamp() - fc.midiBufferOffset) * rate * beatsPerSample);
            steps(cursor, at, beat, beatsPerSample, barStart, barLength, fc.midiBufferOffset, output);
            cursor = std::max(cursor, at);
            if (message.isNoteOn())
            {
                if (!press(message))
                {
                    contextOverflow.store(true, std::memory_order_relaxed);
                    flush(output, fc.midiBufferOffset);
                    held.clear(); clearContributions(); keysDown = 0;
                }
            }
            else if (message.isNoteOff())
            {
                if (message.composerAttack.isDirected())
                    if (const auto route = releaseBypassedContext(message))
                    {
                        if (route->value >= 0)
                        {
                            tracktion::MidiMessageWithSource off(juce::MidiMessage::noteOff(route->value / 128 + 1, route->value % 128), route->source);
                            off.composerAttack = route->context; appendMidi(output, std::move(off), message.getTimeStamp());
                        }
                        continue;
                    }
                lift(message);
            }
            else appendMidi(output, message, message.getTimeStamp());
        }
        steps(cursor, end, beat, beatsPerSample, barStart, barLength, fc.midiBufferOffset, output);
        releaseDue(output, fc.midiBufferOffset, samples);
        if (midiOverflowed)
        {
            output.clear();
            for (const auto& off : previousPending) emitOff(output, off.channel, off.pitch, fc.midiBufferOffset, off.context);
            flush(output, fc.midiBufferOffset);
            held.clear(); clearContributions(); keysDown = 0;
        }
        clock += samples;
        expectedBeat = end;
        freeBeat = end;
        const bool allOff = midi->isAllNotesOff;
        midi->clear();
        midi->mergeFromAndClear(output);
        midi->isAllNotesOff = allOff;
        midi->sortByTimestamp();
    }

    void applyBypassedToBuffer(const tracktion::PluginRenderContext& fc) override
    {
        if (auto* midi = fc.bufferForMidiMessages)
        {
            if (midi->size() + static_cast<int>(pending.size()) > composer::midi::eventCapacity)
            { midi->clear(); contextOverflow.store(true, std::memory_order_relaxed); }
            flush(*midi, fc.midiBufferOffset);
            held.clear(); clearContributions(); keysDown = 0;
            MidiNode::applyBypassedToBuffer(fc);
            midi->sortByTimestamp();
        }
    }

protected:
    void mirrored() override { if (declared && read(8) == 0) unlatch = true; } // declare() mirrors before every setting exists

private:
    using MidiMessageArray = tracktion::MidiMessageArray;
    struct Off { std::int64_t due; int channel, pitch; composer::midi::AttackContext context; };
    static size_t key(int channel, int pitch) { return (size_t) ((juce::jlimit(1, 16, channel) - 1) * 128 + juce::jlimit(0, 127, pitch)); }

    double stepBeats() const
    {
        static constexpr double lengths[] { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
        const auto base = lengths[juce::jlimit(0, 5, read(3))];
        const int feel = read(4);
        return feel == 1 ? base * 2.0 / 3.0 : feel == 2 ? base * 1.5 : base;
    }
    void adoptTempo()
    {
        auto next = std::make_unique<tracktion::tempo::Sequence::Position>(tracktion::createPosition(edit.tempoSequence));
        const juce::SpinLock::ScopedLockType lock(tempoLock);
        tempo = std::move(next);
    }
    void clearAll()
    {
        held.clear();
        clearContributions();
        pending.clear();
        sounding.fill(0);
        keysDown = 0;
        played = 0;
        lastStart = -std::numeric_limits<double>::infinity();
        retriggerBeat = 0.0;
        retriggerPending = false;
        dice.setSeed(59);
        clock = 0;
        clockStarted = false;
    }
    void clearContributions() { contributions.clear(); incompleteContributions = false; }
    bool press(const tracktion::MidiMessageWithSource& m)
    {
        // A new chord after every key went up replaces a latched one, and restarts a note retrigger.
        if (keysDown == 0)
        {
            if (read(8) != 0) { held.clear(); clearContributions(); }
            if (read(7) == 1) retriggerPending = true;
            if (held.empty()) { clearContributions(); played = 0; dice.setSeed(59); }
        }
        ++keysDown;
        auto found = std::find_if(held.begin(), held.end(), [&](const Held& h) { return h.pitch == m.getNoteNumber() && h.channel == m.getChannel(); });
        if (found == held.end() && static_cast<int>(held.size()) >= maximumHeld) return true;
        if (incompleteContributions && m.composerAttack.isDirected()) return false;
        if (!contributions.press(static_cast<int>(key(m.getChannel(), m.getNoteNumber())), m.mpeSourceID, m.composerAttack))
        {
            if (m.composerAttack.isDirected() || std::any_of(held.begin(), held.end(), [](const Held& h) { return h.contextual; })) return false;
            incompleteContributions = true;
        }
        if (found == held.end())
            held.push_back({ m.getNoteNumber(), m.getVelocity(), m.getChannel(), arrivals++, m.composerAttack, m.composerAttack.isDirected() });
        else if (m.composerAttack.isDirected()) { found->context = m.composerAttack; found->contextual = true; }
        return true;
    }
    void lift(const tracktion::MidiMessageWithSource& m)
    {
        keysDown = std::max(0, keysDown - 1);
        if (read(8) != 0) return; // latched: the chord stays
        const auto slot = static_cast<int>(key(m.getChannel(), m.getNoteNumber()));
        const auto found = std::find_if(held.begin(), held.end(), [&](const Held& h) { return h.pitch == m.getNoteNumber() && h.channel == m.getChannel(); });
        if (found != held.end() && found->contextual)
        {
            contributions.release(slot, m.mpeSourceID);
            if (contributions.contains(slot)) { found->context = contributions.contextFor(slot); return; }
        }
        contributions.erase(slot);
        held.erase(std::remove_if(held.begin(), held.end(), [&](const Held& h) { return h.pitch == m.getNoteNumber() && h.channel == m.getChannel(); }), held.end());
    }

    // Every grid step whose start (swung on odd steps, moved early by the grid advance) falls in [from, to).
    void steps(double from, double to, double blockBeat, double beatsPerSample, double barStart, double barLength, double offset, MidiMessageArray& output)
    {
        if (to <= from) return;
        const auto length = stepBeats();
        const auto early = gridAdvanceMs.load(std::memory_order_relaxed) / 1000.0 * beatsPerSample * rate;
        const auto swung = swing.get() * length;
        for (auto k = static_cast<std::int64_t>(std::floor((from + early) / length)) - 1;; ++k)
        {
            const auto grid = static_cast<double>(k) * length - early;
            if (grid >= to) break;
            const auto start = grid + ((k & 1) != 0 ? swung : 0.0);
            // By beat, not step number: a rate change renumbers the steps (a slower rate never waits for the old count).
            if (start < from || start >= to || start <= lastStart + 1.0e-9) continue;
            lastStart = start;
            playStep(k, grid, length, (start - blockBeat) / beatsPerSample, beatsPerSample, barStart, barLength, offset, output, start + early);
        }
    }
    void playStep(std::int64_t k, double gridBeat, double length, double sampleAt, double beatsPerSample,
                  double barStart, double barLength, double offset, MidiMessageArray& output, double attackBeat)
    {
        if (midiOverflowed) return;
        // The step pattern counts from the project start, from the last fresh chord, or from each bar.
        std::int64_t index = k;
        const int retrigger = read(7);
        if (retrigger == 1)
        {
            if (retriggerPending) { retriggerBeat = gridBeat; retriggerPending = false; played = 0; }
            index = static_cast<std::int64_t>(std::floor((gridBeat - retriggerBeat) / length + 1.0e-6));
        }
        else if (retrigger == 2)
        {
            const auto intoBar = std::fmod(std::fmod(gridBeat - barStart, barLength) + barLength, barLength);
            index = static_cast<std::int64_t>(std::floor(intoBar / length + 1.0e-6));
            if (index == 0) played = 0;
        }
        if (held.empty()) return;
        const int stepCount = read(9);
        const int step = static_cast<int>(((index % stepCount) + stepCount) % stepCount);
        const auto stepSamples = length / beatsPerSample;
        const auto gateSamples = std::max(1.0, stepSamples * gate.get());
        if (read(10 + step * 2) != 0) return; // rest
        if (read(11 + step * 2) != 0)
        {
            // Tie: the notes sounding carry on through this step.
            for (auto& off : pending) off.due = std::max(off.due, clock + static_cast<std::int64_t>(sampleAt + gateSamples));
            return;
        }
        auto& strokes = strokesScratch;
        strokes.clear();
        const int mode = read(0);
        if (mode == notes)
        {
            auto& order = cycleScratch;
            cycleInto(held, read(1) == random ? up : read(1), read(2) == 1, read(5) + 1, read(6), order, pitchesScratch, playedScratch, byOrderScratch);
            if (order.empty()) return;
            const auto pitch = read(1) == random ? order[(size_t) dice.nextInt(static_cast<int>(order.size()))]
                                                 : order[(size_t) (played % static_cast<std::int64_t>(order.size()))];
            const auto& from = sourceOf(pitch);
            strokes.push_back({ pitch, from.velocity, from.channel, 0, contextForPitch(pitch), from.contextual });
        }
        else
        {
            auto& sorted = sortedScratch;
            sorted = held;
            std::sort(sorted.begin(), sorted.end(), [](const Held& a, const Held& b) { return a.pitch < b.pitch; });
            const auto span = read(5), direction = read(6);
            const auto first = direction == 0 ? 0 : -span, last = direction == 1 ? 0 : span;
            const int octave = (first + static_cast<int>(played % (last - first + 1))) * 12;
            // Bass + chord: the lowest note on even strokes, the rest of the chord on odd ones.
            if (mode == bassChord && sorted.size() > 1)
            {
                if (played % 2 == 0) sorted.resize(1);
                else sorted.erase(sorted.begin());
            }
            for (auto note : sorted)
                if (juce::isPositiveAndBelow(note.pitch + octave, 128)) { note.pitch += octave; strokes.push_back(note); }
        }
        ++played;
        const auto velocityScale = velocities[(size_t) step].get();
        const auto strumSamples = strum.get() / 1000.0 * rate;
        for (size_t i = 0; i < strokes.size(); ++i)
        {
            if (midiOverflowed) break;
            const auto& note = strokes[i];
            const auto at = std::max(0.0, sampleAt + static_cast<double>(i) * strumSamples);
            const int velocity = juce::jlimit(1, 127, juce::roundToInt(static_cast<float>(note.velocity) * velocityScale));
            if (sounding[key(note.channel, note.pitch)] != 0)
            {
                // The same key again: the earlier stroke ends first.
                const auto previous = std::find_if(pending.begin(), pending.end(), [&](const Off& o) { return o.channel == note.channel && o.pitch == note.pitch; });
                emitOff(output, note.channel, note.pitch, offset + at / rate,
                        previous != pending.end() ? previous->context : composer::midi::AttackContext {});
                pending.erase(std::remove_if(pending.begin(), pending.end(), [&](const Off& o) { return o.channel == note.channel && o.pitch == note.pitch; }), pending.end());
            }
            auto context = note.context;
            context.generated = true;
            context.generatedBeat = attackBeat + (at - sampleAt) * beatsPerSample;
            tracktion::MidiMessageWithSource attack(juce::MidiMessage::noteOn(note.channel, note.pitch, static_cast<juce::uint8>(velocity)), source);
            attack.composerAttack = context;
            appendMidi(output, std::move(attack), offset + at / rate);
            sounding[key(note.channel, note.pitch)] = 1;
            if (pending.size() >= 512) { midiOverflowed = true; contextOverflow.store(true, std::memory_order_relaxed); break; }
            pending.push_back({ clock + static_cast<std::int64_t>(at + gateSamples), note.channel, note.pitch, context });
        }
    }
    // The held note an octave copy comes from (its velocity and channel).
    const Held& sourceOf(int pitch) const
    {
        for (const auto& h : held)
            if ((((pitch - h.pitch) % 12) + 12) % 12 == 0) return h;
        return held.front();
    }
    composer::midi::AttackContext contextForPitch(int pitch) const
    {
        const auto span = read(5) * 12;
        const auto direction = read(6);
        const auto low = direction == 0 ? 0 : -span;
        const auto high = direction == 1 ? 0 : span;
        composer::midi::AttackContext result;
        for (const auto& note : held)
        {
            const auto offset = pitch - note.pitch;
            if (offset < low || offset > high || offset % 12 != 0) continue;
            result = note.context;
            if (result.isDirected()) break;
        }
        return result;
    }
    void emitOff(MidiMessageArray& output, int channel, int pitch, double time, composer::midi::AttackContext context)
    {
        tracktion::MidiMessageWithSource message(juce::MidiMessage::noteOff(channel, pitch), source);
        message.composerAttack = context;
        appendMidi(output, std::move(message), time);
    }
    void appendMidi(MidiMessageArray& output, tracktion::MidiMessageWithSource message, double time)
    {
        if (output.size() >= composer::midi::eventCapacity)
        { midiOverflowed = true; contextOverflow.store(true, std::memory_order_relaxed); return; }
        output.add(std::move(message), time);
    }
    void releaseDue(MidiMessageArray& output, double offset, int samples)
    {
        for (size_t i = 0; i < pending.size();)
        {
            if (pending[i].due < clock + samples)
            {
                const auto& off = pending[i];
                emitOff(output, off.channel, off.pitch,
                        offset + static_cast<double>(std::max<std::int64_t>(0, off.due - clock)) / rate, off.context);
                sounding[key(off.channel, off.pitch)] = 0;
                pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else ++i;
        }
    }
    void flush(MidiMessageArray& output, double offset)
    {
        for (const auto& off : pending) emitOff(output, off.channel, off.pitch, offset, off.context);
        pending.clear();
        sounding.fill(0);
    }

    std::vector<Held> held;
    std::vector<Held> strokesScratch, sortedScratch, byOrderScratch;
    std::vector<int> cycleScratch, pitchesScratch, playedScratch;
    composer::midi::Contributions contributions;
    bool incompleteContributions = false;
    std::vector<Off> pending;
    std::vector<Off> previousPending;
    tracktion::MidiMessageArray workMidi;
    bool midiOverflowed = false;
    std::array<std::uint8_t, 16 * 128> sounding {};
    int keysDown = 0, arrivals = 0;
    std::int64_t played = 0, clock = 0;
    double lastStart = -std::numeric_limits<double>::infinity(), retriggerBeat = 0.0; // beats
    bool retriggerPending = false, wasPlaying = false, clockStarted = false;
    double rate = 44100.0, freeBeat = 0.0, expectedBeat = 0.0, lastBpm = 120.0, lastBarStart = 0.0, lastBarLength = 4.0;
    std::atomic<bool> unlatch { false };
    bool declared = false;
    juce::Random dice { 59 };
    juce::SpinLock tempoLock;
    std::unique_ptr<tracktion::tempo::Sequence::Position> tempo;
    tracktion::MPESourceID source = tracktion::createUniqueMPESourceID();
};

inline tracktion::Plugin::Ptr createMidi(const juce::String& type, tracktion::PluginCreationInfo info)
{
    if (type == articulationType) return new ArticulationSplitNode(std::move(info));
    if (type == rangeGuardType) return new RangeGuardNode(std::move(info));
    if (type == ccRemapType) return new CcRemapNode(std::move(info));
    if (type == arpeggiatorType) return new ArpeggiatorNode(std::move(info));
    return createRoutingMidi(type, std::move(info));
}

//==============================================================================
// Paths inside an instrument rack, by MIDI cable from Rack In.
inline tracktion::RackType::Ptr instrumentRackType(tracktion::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* instance = dynamic_cast<tracktion::RackInstance*>(plugin); instance != nullptr && static_cast<bool>(instance->state["composerInstrument"]))
            return instance->type;
    return {};
}
// The nodes MIDI reaches from Rack In (or from the node `start`), nearest first (breadth first, by MIDI cable).
inline std::vector<tracktion::Plugin*> midiPath(tracktion::RackType& rack, tracktion::EditItemID start = {})
{
    std::vector<tracktion::Plugin*> order;
    std::vector<tracktion::EditItemID> frontier { start };
    std::set<tracktion::EditItemID> seen;
    while (!frontier.empty())
    {
        std::vector<tracktion::EditItemID> next;
        for (const auto& from : frontier)
            for (const auto* connection : rack.getConnections())
                if (connection->sourceID.get() == from && connection->sourcePin.get() == 0 && connection->destPin.get() == 0
                    && connection->destID.get().isValid() && seen.insert(connection->destID.get()).second)
                {
                    next.push_back(connection->destID.get());
                    for (auto* plugin : rack.getPlugins())
                        if (plugin->itemID == connection->destID.get()) order.push_back(plugin);
                }
        frontier = std::move(next);
    }
    return order;
}
template <typename Node> Node* firstOnPath(tracktion::AudioTrack& track)
{
    if (auto rack = instrumentRackType(track))
        for (auto* plugin : midiPath(*rack))
            if (auto* node = dynamic_cast<Node*>(plugin)) return node;
    return nullptr;
}
// The split clip MIDI reaches early: the first on the path, fed by Rack In alone (a node before it
// would be skipped by the early copy, so then nothing is advanced).
inline ArticulationSplitNode* advancedSplit(tracktion::AudioTrack& track)
{
    auto rack = instrumentRackType(track);
    auto* split = rack != nullptr ? firstOnPath<ArticulationSplitNode>(track) : nullptr;
    if (split == nullptr || !split->isEnabled()) return nullptr;
    for (const auto* connection : rack->getConnections())
        if (connection->destID.get() == split->itemID && connection->destPin.get() == 0
            && (connection->sourceID.get().isValid() || connection->sourcePin.get() != 0))
            return nullptr;
    return split;
}
// An arpeggiator after an advanced output moves its grid by that advance; the others keep theirs.
// shortcut: read when the playback graph is built, so a macro moving an advance reaches the
// arpeggiator's grid at the next rebuild; follow the parameter live if that ever matters.
inline void followAdvance(tracktion::AudioTrack& track, ArticulationSplitNode* split)
{
    auto rack = instrumentRackType(track);
    if (rack == nullptr) return;
    for (auto* plugin : rack->getPlugins())
        if (auto* arp = dynamic_cast<ArpeggiatorNode*>(plugin)) arp->gridAdvanceMs = 0.0f;
    if (split == nullptr) return;
    for (auto* plugin : rack->getPlugins())
    {
        if (plugin->state[outletOfID].toString() != split->itemID.toString()) continue;
        const int row = static_cast<int>(plugin->state[outletIndexID]);
        const auto advance = split->advances[(size_t) juce::jlimit(0, maximumRows - 1, row)].get();
        for (auto* downstream : midiPath(*rack, plugin->itemID))
            if (auto* arp = dynamic_cast<ArpeggiatorNode*>(downstream)) arp->gridAdvanceMs = std::max(arp->gridAdvanceMs.load(), advance);
    }
}
}

#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <array>
#include <optional>

// D59.3a native MIDI nodes: they live only in instrument racks, take MIDI and give MIDI, no audio.
//
// Tracktion gives every rack node exactly one MIDI stream (pin 0). A split with several MIDI outputs
// is therefore a visible parent plus one hidden outlet node per zone: the parent passes MIDI to its
// outlets, each outlet keeps the notes of its zone. The session draws the outlets as the parent's
// output pins, so the user only ever sees one node.
//
// Every node pairs note-ons with note-offs: a note-off goes where its note-on went, whatever was
// changed meanwhile. Numeric values are AutomatableParameters (macros map them); modes, switches and
// lists are plain settings on the node's state, mirrored into atomics for the audio thread.
namespace composer::rackNode
{
inline constexpr const char* keySplitType = "composerRackKeySplit";
inline constexpr const char* velocitySplitType = "composerRackVelocitySplit";
inline constexpr const char* velocityCurveType = "composerRackVelocityCurve";
inline constexpr const char* midiFilterType = "composerRackMidiFilter";
inline constexpr const char* transposeType = "composerRackTranspose";
inline constexpr const char* channelType = "composerRackChannel";
inline constexpr const char* midiMergeType = "composerRackMidiMerge";
inline constexpr const char* outletType = "composerRackMidiOutlet";
// D59.3b
inline constexpr const char* articulationType = "composerRackArticulation";
inline constexpr const char* rangeGuardType = "composerRackRangeGuard";
inline constexpr const char* ccRemapType = "composerRackCcRemap";
inline constexpr const char* arpeggiatorType = "composerRackArpeggiator";
// D151: in the Plugin slot of a linked track, the instrument of another track (Source/LinkedTracks.h).
inline constexpr const char* linkType = "composerRackLink";
inline const juce::Identifier linkTrackID { "composerLinkTrack" }, linkInstrumentID { "composerLinkInstrument" }, linkChannelID { "composerLinkChannel" },
    linkNameID { "composerLinkName" }; // the instrument track's name, kept when that track is deleted
inline constexpr int minimumZones = 2, maximumZones = 8;
inline const juce::Identifier outletOfID { "composerOutletOf" }, outletIndexID { "composerOutletIndex" };

inline bool isSplitType(const juce::String& type) { return type == keySplitType || type == velocitySplitType || type == articulationType; }
inline bool isMidiType(const juce::String& type)
{
    return isSplitType(type) || type == velocityCurveType || type == midiFilterType || type == transposeType
        || type == channelType || type == midiMergeType || type == outletType || type == rangeGuardType || type == ccRemapType
        || type == arpeggiatorType || type == linkType;
}

// "C3" is middle C (60), as everywhere in the app; "F#2", "Db4", "C-2" and plain numbers parse too.
inline juce::String noteName(int note) { return juce::MidiMessage::getMidiNoteName(juce::jlimit(0, 127, note), true, true, 3); }
inline float parseNote(const juce::String& raw)
{
    auto text = raw.trim().replace(juce::String::fromUTF8("♯"), "#").replace(juce::String::fromUTF8("♭"), "b");
    if (text.containsOnly("0123456789.-") && text.isNotEmpty()) return text.getFloatValue();
    static const char* letters = "C D EF G A B";
    const auto letter = juce::String(letters).indexOfChar(juce::CharacterFunctions::toUpperCase(text[0]));
    if (letter < 0 || text.isEmpty()) return std::numeric_limits<float>::quiet_NaN();
    int pitch = letter, at = 1;
    if (text[at] == '#') { ++pitch; ++at; }
    else if (text[at] == 'b' || text[at] == 'B') { --pitch; ++at; }
    const auto octave = text.substring(at).trim();
    if (octave.isEmpty() || !octave.containsOnly("0123456789-")) return std::numeric_limits<float>::quiet_NaN();
    return static_cast<float>(pitch + (octave.getIntValue() + 2) * 12);
}

// Crossfade laws shared by both splits: the rising side of an overlap and the falling one.
inline float fadeIn(float t, bool linear)
{
    t = juce::jlimit(0.0f, 1.0f, t);
    return linear ? t : std::sin(t * juce::MathConstants<float>::halfPi);
}
inline float fadeOut(float t, bool linear)
{
    t = juce::jlimit(0.0f, 1.0f, t);
    return linear ? 1.0f - t : std::cos(t * juce::MathConstants<float>::halfPi);
}

class MidiNode : public tracktion::Plugin
{
public:
    explicit MidiNode(tracktion::PluginCreationInfo info) : Plugin(std::move(info))
    { contextCleanup.reserve(static_cast<int>(midi::Routes::capacity * 2)); contextOutput.reserve(midi::eventCapacity); }
    std::atomic<bool> routingOverflow { false };
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return true; }
    bool takesMidiInput() override { return true; }
    bool takesAudioInput() override { return false; }
    bool producesAudioWhenNoAudioInput() override { return false; }
    BusLayout getBusses() const override { return {}; }
    int getNumOutputChannelsGivenInputs(int) override { return 0; }
    void getChannelNames(juce::StringArray*, juce::StringArray*) override {}
    juce::String getSelectableDescription() override { return getName(); }
    void initialise(const tracktion::PluginInitialisationInfo&) override { clearNotes(); }
    void deinitialise() override {}
    void reset() override { clearNotes(); }

    void applyToBuffer(const tracktion::PluginRenderContext& fc) override
    { processMidi(fc, false); }
    virtual void applyBypassedToBuffer(const tracktion::PluginRenderContext& fc)
    { processMidi(fc, true); }

    void processMidi(const tracktion::PluginRenderContext& fc, bool bypassed)
    {
        auto* midi = fc.bufferForMidiMessages;
        if (midi == nullptr) return;
        if (midi->isAllNotesOff) clearNotes();
        cleanupPending = !contextCleanup.isEmpty();
        const bool jump = timelineKnown && ((previousPlaying && !fc.isPlaying)
            || (fc.isPlaying && std::abs(fc.editTime.getStart().inSeconds() - expectedEditTime) > 1.0e-6));
        if (jump) contextRoutes.clear([&](const midi::Routes::Route& route) { queueContextRelease(route, fc.midiBufferOffset); });
        previousPlaying = fc.isPlaying; expectedEditTime = fc.editTime.getEnd().inSeconds(); timelineKnown = true;
        const bool failedBefore = contextFailed;
        contextBefore = contextRoutes;
        for (int i = 0, original = 0; i < midi->size(); ++original)
        {
            messageIndex = original;
            if (handle((*midi)[i], bypassed)) ++i;
            else midi->remove(i);
        }
        if (!failedBefore && contextFailed)
        {
            contextBefore.clear([&](const midi::Routes::Route& route) { queueContextRelease(route, fc.midiBufferOffset); });
            for (int i = 0; i < midi->size();) if ((*midi)[i].composerAttack.isDirected()) midi->remove(i); else ++i;
        }
        if (!contextCleanup.isEmpty())
        {
            const auto count = std::min(std::max(0, composer::midi::eventCapacity - midi->size()), contextCleanup.size() - cleanupRead);
            if (count > 0)
            {
                contextOutput.clear();
                for (int i = 0; i < count; ++i) contextOutput.add(contextCleanup[cleanupRead++]);
                contextOutput.isAllNotesOff = midi->isAllNotesOff;
                for (auto& message : *midi) contextOutput.add(std::move(message));
                midi->swapWith(contextOutput); contextOutput.clear();
                midi->sortByTimestamp();
            }
            if (cleanupRead == contextCleanup.size()) { contextCleanup.clear(); cleanupRead = 0; }
        }
    }

    // Plain settings by key ("zones", "law", "lock"...). False: not a setting of this node.
    virtual std::optional<int> setting(const juce::String& key) const
    {
        for (auto& entry : settings)
            if (entry->key == key) return entry->value.load(std::memory_order_relaxed);
        return std::nullopt;
    }
    virtual juce::Result setSetting(const juce::String& key, int value, juce::UndoManager* undo)
    {
        for (auto& entry : settings)
            if (entry->key == key)
            {
                if (value < entry->low || value > entry->high) return juce::Result::fail("Out of range.");
                state.setProperty(entry->id, value, undo);
                return juce::Result::ok();
            }
        return juce::Result::fail("Unknown node setting.");
    }
    // D59.3b text settings ("name3", "trigger3", "map"): fail when the text is not valid for the key.
    virtual std::optional<juce::String> text(const juce::String&) const { return std::nullopt; }
    virtual juce::Result setText(const juce::String&, const juce::String&, juce::UndoManager*) { return juce::Result::fail("Unknown node setting."); }
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& id) override
    {
        Plugin::valueTreePropertyChanged(tree, id);
        if (tree == state) mirror();
        if (tree == state && id == juce::Identifier("composerArticulation") && state.hasProperty("composerArticulationTargetID"))
            edit.restartPlayback();
        if (tree == state && id == juce::Identifier("composerArticulationAbstract")) edit.restartPlayback(); // D129
    }
    void restorePluginStateFromValueTree(const juce::ValueTree&) override { mirror(); }

protected:
    virtual std::optional<bool> routedMessage(const tracktion::MidiMessageWithSource&) const { return {}; }
    std::optional<midi::Routes::Route> releaseBypassedContext(const tracktion::MidiMessageWithSource& message)
    { return contextRoutes.take(message.composerAttack, slot(message.getChannel(), message.getNoteNumber())); }
    struct Note { int channel, pitch, velocity; };
    // Where a note-on goes (channel, pitch, velocity), or nothing to drop it. Default: unchanged.
    virtual std::optional<Note> noteOn(int channel, int pitch, int velocity) { return Note { channel, pitch, velocity }; }
    // Any other message; false drops it. It may be rewritten in place.
    virtual bool other(juce::MidiMessage&) { return true; }
    virtual void mirrored() {}
    // The position of the message being handled in the block as it arrived (before any removal).
    int messageIndex = 0;

    // Settings live as properties on the state; declared once in the constructor.
    void declare(const juce::String& key, int low, int high, int fallback)
    {
        auto entry = std::make_unique<Setting>();
        entry->key = key;
        entry->id = juce::Identifier("composerMidi_" + key);
        entry->low = low;
        entry->high = high;
        entry->fallback = fallback;
        settings.push_back(std::move(entry));
        mirror();
    }
    int read(size_t index) const { return settings[index]->value.load(std::memory_order_relaxed); }
    void mirror()
    {
        for (auto& entry : settings)
            entry->value.store(juce::jlimit(entry->low, entry->high, static_cast<int>(state.getProperty(entry->id, entry->fallback))), std::memory_order_relaxed);
        mirrored();
    }

private:
    struct Setting
    {
        juce::String key;
        juce::Identifier id;
        int low = 0, high = 1, fallback = 0;
        std::atomic<int> value { 0 };
    };
    bool handle(tracktion::MidiMessageWithSource& m, bool bypassed)
    {
        if (const auto routed = routedMessage(m)) return *routed;
        if (m.composerAttack.isDirected())
        {
            if (m.isNoteOn())
            {
                if (contextFailed) return false;
                if (cleanupPending)
                {
                    contextFailed = true; contextRoutes.clear();
                    routingOverflow.store(true, std::memory_order_relaxed); return false;
                }
                const auto target = bypassed ? std::optional<Note>(Note { m.getChannel(), m.getNoteNumber(), m.getVelocity() })
                                            : noteOn(m.getChannel(), m.getNoteNumber(), m.getVelocity());
                const bool valid = target && target->velocity > 0 && juce::isPositiveAndBelow(target->pitch, 128)
                    && target->channel >= 1 && target->channel <= 16;
                if (!contextRoutes.add(m.composerAttack, slot(m.getChannel(), m.getNoteNumber()),
                    valid ? slot(target->channel, target->pitch) : -1, 0, m.mpeSourceID))
                {
                    contextFailed = true; routingOverflow.store(true, std::memory_order_relaxed);
                    contextRoutes.clear([&](const midi::Routes::Route& route)
                    { queueContextRelease(route, m.getTimeStamp()); });
                    return false;
                }
                if (!valid) return false;
                m.setChannel(target->channel); m.setNoteNumber(target->pitch);
                m.setVelocity(static_cast<float>(juce::jlimit(1, 127, target->velocity)) / 127.0f);
                return true;
            }
            if (m.isNoteOff())
            {
                const auto route = contextRoutes.take(m.composerAttack, slot(m.getChannel(), m.getNoteNumber()));
                if (!route || route->value < 0) return false;
                m.setChannel(route->value / 128 + 1); m.setNoteNumber(route->value % 128);
                m.composerAttack = route->context; m.mpeSourceID = route->source;
                return true;
            }
        }
        if (bypassed) return true;
        if (m.isNoteOn())
        {
            const int channel = m.getChannel(), pitch = m.getNoteNumber();
            const auto target = noteOn(channel, pitch, m.getVelocity());
            auto& route = routes[slot(channel, pitch)];
            if (!target || target->velocity < 1 || !juce::isPositiveAndBelow(target->pitch, 128) || target->channel < 1 || target->channel > 16)
            {
                route = 0;
                return false;
            }
            const auto out = slot(target->channel, target->pitch);
            route = static_cast<std::uint16_t>(out + 1);
            sounding[out] = static_cast<std::uint8_t>(std::min(255, sounding[out] + 1));
            m.setChannel(target->channel);
            m.setNoteNumber(target->pitch);
            m.setVelocity(static_cast<float>(juce::jlimit(1, 127, target->velocity)) / 127.0f);
            return true;
        }
        if (m.isNoteOff())
        {
            auto& route = routes[slot(m.getChannel(), m.getNoteNumber())];
            if (route == 0) return false;
            const int out = route - 1;
            route = 0;
            if (sounding[out] > 0) --sounding[out];
            // Another held input still sounds that output note: its own note-off releases it.
            if (sounding[out] > 0) return false;
            m.setChannel(out / 128 + 1);
            m.setNoteNumber(out % 128);
            return true;
        }
        return other(m);
    }
    static int slot(int channel, int pitch) { return (juce::jlimit(1, 16, channel) - 1) * 128 + juce::jlimit(0, 127, pitch); }
    void queueContextRelease(const midi::Routes::Route& route, double time)
    {
        if (route.value < 0) return;
        tracktion::MidiMessageWithSource off(juce::MidiMessage::noteOff(route.value / 128 + 1, route.value % 128), route.source);
        off.composerAttack = route.context; contextCleanup.add(std::move(off), time);
    }
    void clearNotes()
    {
        routes.fill(0);
        sounding.fill(0);
        contextRoutes.clear(); contextFailed = false;
        contextCleanup.clear(); cleanupRead = 0;
        timelineKnown = false;
    }
    std::vector<std::unique_ptr<Setting>> settings;
    std::array<std::uint16_t, 16 * 128> routes {};
    std::array<std::uint8_t, 16 * 128> sounding {};
    midi::Routes contextRoutes, contextBefore;
    tracktion::MidiMessageArray contextCleanup, contextOutput;
    int cleanupRead = 0;
    bool contextFailed = false, cleanupPending = false;
    bool timelineKnown = false, previousPlaying = false;
    double expectedEditTime = 0;
};

inline tracktion::AutomatableParameter::Ptr noteParameter(MidiNode& node, const juce::String& id, const juce::String& name, float low, float high)
{
    return node.addParam(id, name, { low, high, 1.0f },
        [](float v) { return noteName(juce::roundToInt(v)); }, [](const juce::String& s) { return parseNote(s); });
}
inline tracktion::AutomatableParameter::Ptr wholeParameter(MidiNode& node, const juce::String& id, const juce::String& name, float low, float high,
                                                           const juce::String& unit = {})
{
    return node.addParam(id, name, { low, high, 1.0f },
        [unit](float v) { return juce::String(juce::roundToInt(v)) + unit; }, [](const juce::String& s) { return s.retainCharacters("0123456789.-").getFloatValue(); });
}

// Holds a parameter's value in the node's state, so save, undo and macros meet in one place.
struct Bound
{
    void bind(MidiNode& node, tracktion::AutomatableParameter::Ptr p, const juce::String& property, float fallback)
    {
        parameter = std::move(p);
        value.referTo(node.state, "composer" + property, node.getUndoManager(), fallback);
        parameter->attachToCurrentValue(value);
    }
    void release() { if (parameter) parameter->detachFromCurrentValue(); }
    float get() const { return parameter->getCurrentValue(); }
    juce::CachedValue<float> value;
    tracktion::AutomatableParameter::Ptr parameter;
};

// A split: its outlets ask it how loud each note is in their zone (0 drops it there).
class SplitNode : public MidiNode
{
public:
    using MidiNode::MidiNode;
    virtual int zones() const = 0;
    virtual float zoneGain(int zone, int pitch, int velocity) const = 0;
    virtual juce::String zoneName(int zone) const = 0;
    // The level of the note at `index` in this block's output; a split that decides per message overrides it.
    virtual float zoneGainAt(int zone, int /*index*/, int pitch, int velocity) const { return zoneGain(zone, pitch, velocity); }
    // Whether a message other than a note reaches the zone (all of them, by default).
    virtual bool zoneTakes(int /*zone*/, int /*index*/) const { return true; }
};

class KeySplitNode final : public SplitNode
{
public:
    explicit KeySplitNode(tracktion::PluginCreationInfo info) : SplitNode(info)
    {
        declare("zones", minimumZones, maximumZones, 2);
        declare("law", 0, 1, 0); // 0 equal power, 1 linear
        for (int k = 0; k < maximumZones - 1; ++k)
            splits[(size_t) k].bind(*this, noteParameter(*this, "split" + juce::String(k + 1), "Split " + juce::String(k + 1), 0, 127),
                                    "Split" + juce::String(k + 1), std::min(127.0f, 60.0f + 12.0f * static_cast<float>(k)));
        overlap.bind(*this, wholeParameter(*this, "overlap", "Overlap", 0, 24, " st"), "Overlap", 0.0f);
    }
    ~KeySplitNode() override
    {
        notifyListenersOfDeletion();
        for (auto& split : splits) split.release();
        overlap.release();
    }
    static const char* getPluginName() { return "Key Split"; }
    juce::String getName() const override { return "Key Split"; }
    juce::String getPluginType() override { return keySplitType; }
    int zones() const override { return read(0); }
    juce::String zoneName(int zone) const override
    {
        if (zones() == 2) return zone == 0 ? "Low" : "High";
        return "Zone " + juce::String(zone + 1);
    }
    // The splits in force, kept ascending whatever automation does to any single one.
    float split(int k) const
    {
        float previous = -1.0f;
        float value = 0.0f;
        for (int i = 0; i <= k; ++i)
        {
            value = std::max(previous + 1.0f, std::round(splits[(size_t) i].get()));
            previous = value;
        }
        return value;
    }
    // A zone takes the keys between its two splits; around a split, `overlap` keys sound in both
    // zones, each velocity faded by the key's place in the overlap (half a key in from each edge).
    float zoneGain(int zone, int pitch, int) const override
    {
        const bool linear = read(1) == 1;
        const auto width = std::round(overlap.get());
        const auto edge = [&](float s, bool rising)
        {
            if (width <= 0.0f) return (static_cast<float>(pitch) >= s) == rising ? 1.0f : 0.0f;
            const auto t = (static_cast<float>(pitch) + 0.5f - (s - width * 0.5f)) / width;
            return rising ? fadeIn(t, linear) : fadeOut(t, linear);
        };
        float gain = 1.0f;
        if (zone > 0) gain *= edge(split(zone - 1), true);
        if (zone < zones() - 1) gain *= edge(split(zone), false);
        return gain;
    }
    std::array<Bound, maximumZones - 1> splits;
    Bound overlap;
};

class VelocitySplitNode final : public SplitNode
{
public:
    explicit VelocitySplitNode(tracktion::PluginCreationInfo info) : SplitNode(info)
    {
        declare("law", 0, 1, 0);
        low.bind(*this, wholeParameter(*this, "low", "Overlap low", 1, 127), "Low", 70.0f);
        high.bind(*this, wholeParameter(*this, "high", "Overlap high", 1, 127), "High", 90.0f);
    }
    ~VelocitySplitNode() override
    {
        notifyListenersOfDeletion();
        low.release();
        high.release();
    }
    static const char* getPluginName() { return "Velocity Split"; }
    juce::String getName() const override { return "Velocity Split"; }
    juce::String getPluginType() override { return velocitySplitType; }
    int zones() const override { return 2; }
    juce::String zoneName(int zone) const override { return zone == 0 ? "Soft" : "Loud"; }
    // Below the overlap only Soft plays, above it only Loud; inside it both, faded by the law.
    float zoneGain(int zone, int, int velocity) const override
    {
        const auto a = std::round(std::min(low.get(), high.get())), b = std::round(std::max(low.get(), high.get()));
        const auto v = static_cast<float>(velocity);
        const auto t = b > a ? (v - a) / (b - a) : (v >= a ? 1.0f : 0.0f);
        const bool linear = read(0) == 1;
        return zone == 0 ? fadeOut(t, linear) : fadeIn(t, linear);
    }
    Bound low, high;
};

// One zone of a split, hidden in the editor: its parent decides each note's level here.
class OutletNode final : public MidiNode
{
public:
    explicit OutletNode(tracktion::PluginCreationInfo info) : MidiNode(info) {}
    ~OutletNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "Zone"; }
    juce::String getName() const override { return "Zone"; }
    juce::String getPluginType() override { return outletType; }
    bool canBeDisabled() override { return false; }
    void initialise(const tracktion::PluginInitialisationInfo& info) override
    {
        MidiNode::initialise(info);
        resolve();
    }
    // Every graph rebuild passes here (message thread), so an undo or a duplicate finds its parent.
    void initialiseWithoutStopping(const tracktion::PluginInitialisationInfo&) override { resolve(); }
    int zone() const { return index.load(std::memory_order_relaxed); }

protected:
    std::optional<bool> routedMessage(const tracktion::MidiMessageWithSource& message) const override
    {
        const auto* split = parent.load(std::memory_order_acquire);
        if (split != nullptr && message.composerAttack.routedTarget == split->itemID.getRawID())
            return message.composerAttack.routedRow < 0 || message.composerAttack.routedRow == zone();
        return {};
    }
    void mirrored() override { index.store(static_cast<int>(state[outletIndexID]), std::memory_order_relaxed); } // a removed row renumbers
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        // A bypassed split sends every note to every zone.
        auto* split = parent.load(std::memory_order_acquire);
        if (split == nullptr || !split->isEnabled()) return Note { channel, pitch, velocity };
        const auto scaled = juce::roundToInt(static_cast<float>(velocity) * split->zoneGainAt(zone(), messageIndex, pitch, velocity));
        if (scaled < 1) return std::nullopt;
        return Note { channel, pitch, scaled };
    }
    bool other(juce::MidiMessage&) override
    {
        auto* split = parent.load(std::memory_order_acquire);
        return split == nullptr || !split->isEnabled() || split->zoneTakes(zone(), messageIndex);
    }

private:
    void resolve()
    {
        index.store(static_cast<int>(state[outletIndexID]), std::memory_order_relaxed);
        SplitNode* found = nullptr;
        if (auto rack = getOwnerRackType())
            for (auto* plugin : rack->getPlugins())
                if (plugin->itemID.toString() == state[outletOfID].toString()) found = dynamic_cast<SplitNode*>(plugin);
        // A graph may still read the previous parent: every parent seen stays alive with the outlet.
        if (found != nullptr && std::none_of(held.begin(), held.end(), [found](const auto& p) { return p.get() == found; })) held.push_back(found);
        parent.store(found, std::memory_order_release);
    }
    std::atomic<SplitNode*> parent { nullptr };
    std::vector<juce::ReferenceCountedObjectPtr<SplitNode>> held;
    std::atomic<int> index { 0 };
};

class VelocityCurveNode final : public MidiNode
{
public:
    explicit VelocityCurveNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        curve.bind(*this, addParam("curve", "Curve", { -1.0f, 1.0f },
            [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; },
            [](const juce::String& s) { return s.retainCharacters("0123456789.-").getFloatValue() / 100.0f; }), "Curve", 0.0f);
        minimum.bind(*this, wholeParameter(*this, "min", "Min", 1, 127), "Min", 1.0f);
        maximum.bind(*this, wholeParameter(*this, "max", "Max", 1, 127), "Max", 127.0f);
        random.bind(*this, addParam("random", "Random", { 0.0f, 1.0f },
            [](float v) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; },
            [](const juce::String& s) { return s.retainCharacters("0123456789.-").getFloatValue() / 100.0f; }), "Random", 0.0f);
    }
    ~VelocityCurveNode() override
    {
        notifyListenersOfDeletion();
        for (auto* bound : { &curve, &minimum, &maximum, &random }) bound->release();
    }
    static const char* getPluginName() { return "Velocity Curve"; }
    juce::String getName() const override { return "Velocity Curve"; }
    juce::String getPluginType() override { return velocityCurveType; }
    void initialise(const tracktion::PluginInitialisationInfo& info) override { MidiNode::initialise(info); dice.setSeed(59); }
    void reset() override { MidiNode::reset(); dice.setSeed(59); }
    // Negative curves compress (soft notes come up), positive ones expand; then min..max, then jitter.
    static float shape(float velocity, float bend, float low, float high)
    {
        if (low > high) std::swap(low, high);
        const auto x = juce::jlimit(0.0f, 1.0f, velocity / 127.0f);
        return low + (high - low) * std::pow(x, std::pow(3.0f, juce::jlimit(-1.0f, 1.0f, bend)));
    }
    Bound curve, minimum, maximum, random;

protected:
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        const auto low = std::round(std::min(minimum.get(), maximum.get())), high = std::round(std::max(minimum.get(), maximum.get()));
        auto out = shape(static_cast<float>(velocity), curve.get(), low, high);
        // Seeded, so a render from the same start repeats; ± up to half the range at 100 %.
        if (random.get() > 0.0f) out += (dice.nextFloat() * 2.0f - 1.0f) * random.get() * (high - low) * 0.5f;
        return Note { channel, pitch, juce::roundToInt(juce::jlimit(std::max(1.0f, low), high, out)) };
    }

private:
    juce::Random dice { 59 };
};

class MidiFilterNode final : public MidiNode
{
public:
    explicit MidiFilterNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        declare("mode", 0, 1, 1); // 0 pass the checked kinds, 1 block them
        declare("notes", 0, 1, 0);
        declare("pitchBend", 0, 1, 0);
        declare("aftertouch", 0, 1, 0);
        declare("program", 0, 1, 0);
        mirrored();
    }
    ~MidiFilterNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "MIDI Filter"; }
    juce::String getName() const override { return "MIDI Filter"; }
    juce::String getPluginType() override { return midiFilterType; }
    // CC numbers are settings too: "cc64" reads 1 while CC 64 is in the list.
    std::optional<int> setting(const juce::String& key) const override
    {
        if (const auto cc = controllerOf(key)) return listed(*cc) ? 1 : 0;
        return MidiNode::setting(key);
    }
    juce::Result setSetting(const juce::String& key, int value, juce::UndoManager* undo) override
    {
        const auto cc = controllerOf(key);
        if (!cc) return MidiNode::setSetting(key, value, undo);
        auto list = controllers();
        if (value != 0) list.addIfNotAlreadyThere(*cc); else list.removeAllInstancesOf(*cc);
        list.sort();
        juce::StringArray text;
        for (auto n : list) text.add(juce::String(n));
        state.setProperty(ccsID, text.joinIntoString(" "), undo);
        return juce::Result::ok();
    }
    juce::Array<int> controllers() const
    {
        juce::Array<int> list;
        for (const auto& token : juce::StringArray::fromTokens(state[ccsID].toString(), " ", {}))
            if (juce::isPositiveAndBelow(token.getIntValue(), 128) && token.containsOnly("0123456789")) list.addIfNotAlreadyThere(token.getIntValue());
        return list;
    }

protected:
    void mirrored() override
    {
        std::array<std::uint32_t, 4> bits {};
        for (auto cc : controllers()) bits[(size_t) cc / 32] |= 1u << (cc % 32);
        for (size_t i = 0; i < bits.size(); ++i) ccBits[i].store(bits[i], std::memory_order_relaxed);
    }
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        if (!passes(read(1) != 0)) return std::nullopt;
        return Note { channel, pitch, velocity };
    }
    bool other(juce::MidiMessage& m) override
    {
        if (m.isPitchWheel()) return passes(read(2) != 0);
        if (m.isAftertouch() || m.isChannelPressure()) return passes(read(3) != 0);
        if (m.isProgramChange()) return passes(read(4) != 0);
        if (m.isController()) return passes(listed(m.getControllerNumber()));
        return true; // clock, sysex and the rest are not the filter's business
    }

private:
    bool passes(bool checked) const { return read(0) == 0 ? checked : !checked; }
    bool listed(int cc) const
    {
        return juce::isPositiveAndBelow(cc, 128) && (ccBits[(size_t) cc / 32].load(std::memory_order_relaxed) & (1u << (cc % 32))) != 0;
    }
    static std::optional<int> controllerOf(const juce::String& key)
    {
        if (!key.startsWith("cc") || !key.substring(2).containsOnly("0123456789") || key.length() < 3) return std::nullopt;
        const auto n = key.substring(2).getIntValue();
        return juce::isPositiveAndBelow(n, 128) ? std::optional<int>(n) : std::nullopt;
    }
    inline static const juce::Identifier ccsID { "composerMidi_ccs" };
    std::array<std::atomic<std::uint32_t>, 4> ccBits {};
};

class TransposeNode final : public MidiNode
{
public:
    static constexpr int scaleCount = 12;
    static juce::StringArray scaleNames()
    {
        return { "Major", "Natural minor", "Harmonic minor", "Melodic minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                 "Locrian", "Major pentatonic", "Minor pentatonic", "Blues" };
    }
    explicit TransposeNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        declare("lock", 0, 1, 0);
        declare("tonic", 0, 11, 0);
        declare("scale", 0, scaleCount - 1, 0);
        semitones.bind(*this, addParam("semitones", "Transpose", { -48.0f, 48.0f, 1.0f },
            [](float v) { const int n = juce::roundToInt(v); return (n > 0 ? "+" : "") + juce::String(n) + " st"; },
            [](const juce::String& s) { return s.retainCharacters("0123456789.-").getFloatValue(); }), "Semitones", 0.0f);
    }
    ~TransposeNode() override { notifyListenersOfDeletion(); semitones.release(); }
    static const char* getPluginName() { return "Transpose"; }
    juce::String getName() const override { return "Transpose"; }
    juce::String getPluginType() override { return transposeType; }
    // Out-of-scale notes go to the nearest scale note; a tie goes down.
    static int snap(int pitch, int tonic, int scale)
    {
        static constexpr std::array<int, scaleCount> masks {
            0b101010110101, 0b010110101101, 0b100110101101, 0b101010101101, 0b011010101101, 0b010110101011,
            0b101011010101, 0b011010110101, 0b010101101011, 0b001010010101, 0b010010101001, 0b010011101001 };
        const auto mask = masks[(size_t) juce::jlimit(0, scaleCount - 1, scale)];
        const auto inScale = [&](int p) { return (mask >> (((p - tonic) % 12 + 12) % 12) & 1) != 0; };
        for (int d = 0; d < 12; ++d)
        {
            if (inScale(pitch - d)) return pitch - d;
            if (inScale(pitch + d)) return pitch + d;
        }
        return pitch;
    }
    Bound semitones;

protected:
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        auto out = pitch + juce::roundToInt(semitones.get());
        if (read(0) != 0) out = snap(out, read(1), read(2));
        return Note { channel, out, velocity }; // out of 0..127: dropped, with its note-off
    }
};

class ChannelNode final : public MidiNode
{
public:
    explicit ChannelNode(tracktion::PluginCreationInfo info) : MidiNode(info)
    {
        declare("listen", 0, 16, 0); // 0: all channels
        declare("send", 0, 16, 0);   // 0: keep the channel
    }
    ~ChannelNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "Channel"; }
    juce::String getName() const override { return "Channel"; }
    juce::String getPluginType() override { return channelType; }

protected:
    std::optional<Note> noteOn(int channel, int pitch, int velocity) override
    {
        if (read(0) != 0 && channel != read(0)) return std::nullopt;
        return Note { read(1) != 0 ? read(1) : channel, pitch, velocity };
    }
    bool other(juce::MidiMessage& m) override
    {
        if (m.getChannel() == 0) return true;
        if (read(0) != 0 && m.getChannel() != read(0)) return false;
        if (read(1) != 0) m.setChannel(read(1));
        return true;
    }
};

// Several MIDI lines into one: Tracktion already sums the cables into its input.
class MidiMergeNode final : public MidiNode
{
public:
    using MidiNode::MidiNode;
    ~MidiMergeNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "MIDI Merge"; }
    juce::String getName() const override { return "MIDI Merge"; }
    juce::String getPluginType() override { return midiMergeType; }
};

// D151: MIDI that reaches it plays the instrument its state names; the graph takes it there. Bypassed, it sends nothing.
class LinkNode final : public MidiNode
{
public:
    using MidiNode::MidiNode;
    ~LinkNode() override { notifyListenersOfDeletion(); }
    static const char* getPluginName() { return "Linked Instrument"; }
    juce::String getName() const override { return "Linked Instrument"; }
    juce::String getPluginType() override { return linkType; }
    bool producesAudioWhenNoAudioInput() override { return true; } // an empty linked track still takes previews
    void valueTreePropertyChanged(juce::ValueTree& tree, const juce::Identifier& id) override
    {
        MidiNode::valueTreePropertyChanged(tree, id);
        if (tree == state && (id == linkTrackID || id == linkInstrumentID || id == linkChannelID)) edit.restartPlayback();
    }
};

// The D59.3a nodes; RackPerformanceNodes.h adds the D59.3b ones.
inline tracktion::Plugin::Ptr createRoutingMidi(const juce::String& type, tracktion::PluginCreationInfo info)
{
    if (type == keySplitType) return new KeySplitNode(std::move(info));
    if (type == velocitySplitType) return new VelocitySplitNode(std::move(info));
    if (type == outletType) return new OutletNode(std::move(info));
    if (type == velocityCurveType) return new VelocityCurveNode(std::move(info));
    if (type == midiFilterType) return new MidiFilterNode(std::move(info));
    if (type == transposeType) return new TransposeNode(std::move(info));
    if (type == channelType) return new ChannelNode(std::move(info));
    if (type == midiMergeType) return new MidiMergeNode(std::move(info));
    if (type == linkType) return new LinkNode(std::move(info));
    return {};
}
}

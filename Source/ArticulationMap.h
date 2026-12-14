#pragma once
// D126 — the articulation map: one JSON file per sample library or patch, the same schema for every library.
// Pure model, schema version 1: parse + validate into an immutable value, serialise back, scan a folder.
// Nothing here touches the audio thread, Tracktion or the UI; D128 connects a map to an Articulation Split.
//
// Notes follow Clef's convention (C3 is middle C, 60). Delays are in ms and never positive: the note plays early.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace composer::articulationmap
{
inline constexpr int supportedSchemaVersion = 1;
inline constexpr double maximumAdvanceMs = 500.0; // the limit of the Articulation Split's Advance field

// The fixed, library-independent set. A map may leave any of them out.
enum class Articulation { sustain, legato, staccato, spiccato, marcato, pizzicato };
inline constexpr int articulationCount = 6;
inline constexpr std::array<const char*, articulationCount> articulationNames { "sustain", "legato", "staccato", "spiccato", "marcato", "pizzicato" };

inline const char* nameOf(Articulation a) { return articulationNames[static_cast<size_t>(a)]; }
inline std::optional<Articulation> articulationFromName(const juce::String& name)
{
    for (size_t i = 0; i < articulationNames.size(); ++i)
        if (name == articulationNames[i]) return static_cast<Articulation>(i);
    return std::nullopt;
}

// "C3" is middle C (60); "F#2", "Db4", "C-2" parse too. Same convention as the rack nodes.
inline std::optional<int> parseNoteName(const juce::String& raw)
{
    const auto text = raw.trim().replace(juce::String::fromUTF8("♯"), "#").replace(juce::String::fromUTF8("♭"), "b");
    if (text.isEmpty()) return std::nullopt;
    static const char* letters = "C D EF G A B";
    const auto letter = juce::String(letters).indexOfChar(juce::CharacterFunctions::toUpperCase(text[0]));
    if (letter < 0) return std::nullopt;
    int pitch = letter, at = 1;
    if (text[at] == '#') { ++pitch; ++at; }
    else if (text[at] == 'b' || text[at] == 'B') { --pitch; ++at; }
    const auto octave = text.substring(at);
    if (octave.isEmpty() || !octave.containsOnly("0123456789-") || octave.substring(1).contains("-")) return std::nullopt;
    const auto note = pitch + (octave.getIntValue() + 2) * 12;
    if (note < 0 || note > 127) return std::nullopt;
    return note;
}
inline juce::String noteNameOf(int note)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    note = juce::jlimit(0, 127, note);
    return juce::String(names[note % 12]) + juce::String(note / 12 - 2);
}

// How an articulation is switched on.
struct Trigger
{
    enum class Type { keyswitch, cc, programChange, channel };
    Type type = Type::keyswitch;
    int note = 0;                    // keyswitch
    std::optional<int> velocity;     // keyswitch; empty = keyswitch_defaults.velocity
    int cc = 0, value = 0;           // cc
    int program = 1;                 // program_change, 1-128 as instruments list them
    int channel = 1;                 // channel, 1-16
};

struct VelocityZone
{
    int lowVelocity = 0, highVelocity = 127;
    juce::String speed;
    std::optional<double> ms;        // empty = not measured yet
};

struct Delay
{
    enum class Mode { fixed, velocityZones };
    Mode mode = Mode::fixed;
    std::optional<double> ms;                  // fixed; empty = not measured yet
    std::vector<VelocityZone> zones;           // velocity_zones, ascending and not overlapping
    bool skipFirstNote = false;
    std::optional<double> firstNoteOfPhraseMs; // empty = not measured yet
    juce::String source;
};

struct ArticulationDef
{
    Articulation articulation = Articulation::sustain;
    Trigger trigger;
    std::optional<Trigger> requires_;          // an extra event sent with the trigger: cc or program_change
    Delay delay;
    bool velocityIsLegatoSpeed = false;        // velocity_role: "legato_speed"
};

struct KeyswitchDefaults
{
    double leadTimeMs = 20.0;                  // how long before the note the keyswitch is sent
    int velocity = 100;
    double lengthMs = 10.0;                    // how long the keyswitch is held
};

struct GainCompensation
{
    bool present = false;
    Articulation reference = Articulation::sustain;
    std::array<std::optional<double>, articulationCount> offsetsDb {};   // empty = not measured yet
    juce::String source;
};

struct ClassifierHints
{
    double spiccatoMaxMs = 120.0, staccatoMaxMs = 300.0, legatoMinOverlapMs = 5.0, sustainMinMs = 800.0;
    int marcatoMinVelocity = 110;
};

struct Map
{
    int schemaVersion = supportedSchemaVersion;
    juce::String library, vendor, notes;
    juce::StringArray appliesTo;
    KeyswitchDefaults keyswitchDefaults;
    GainCompensation gain;
    std::array<std::optional<ArticulationDef>, articulationCount> articulations {};
    ClassifierHints hints;

    const ArticulationDef* find(Articulation a) const
    { const auto& slot = articulations[static_cast<size_t>(a)]; return slot ? &*slot : nullptr; }
};

struct LoadResult
{
    std::optional<Map> map;
    juce::StringArray errors;   // "field.path: reason"; the map is empty when there is any
    juce::StringArray warnings; // unknown fields; never stop a load
    bool ok() const { return map.has_value() && errors.isEmpty(); }
};

namespace detail
{
using Object = juce::DynamicObject;

struct Reader
{
    juce::StringArray& errors;
    juce::StringArray& warnings;

    void error(const juce::String& path, const juce::String& reason) { errors.add(path + ": " + reason); }

    static bool isNumber(const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }

    void warnUnknown(const Object& object, const juce::String& path, std::initializer_list<const char*> known)
    {
        for (const auto& property : object.getProperties())
        {
            bool found = false;
            for (const auto* name : known) found = found || property.name.toString() == name;
            if (!found) warnings.add(path + (path.isEmpty() ? "" : ".") + property.name.toString() + ": unknown field ignored");
        }
    }

    // Each reader returns false after reporting; an absent key keeps `out` (the default) and returns true.
    bool optionalObject(const Object& parent, const char* key, const juce::String& path, Object*& out)
    {
        out = nullptr;
        if (!parent.hasProperty(key)) return true;
        const auto& v = parent.getProperty(key);
        if (v.isVoid()) return true;
        out = v.getDynamicObject();
        if (out == nullptr) { error(path, "must be an object"); return false; }
        return true;
    }
    bool text(const Object& o, const char* key, const juce::String& path, juce::String& out, bool required = false)
    {
        if (!o.hasProperty(key)) { if (required) { error(path, "is required"); return false; } return true; }
        const auto& v = o.getProperty(key);
        if (v.isVoid() && !required) return true;
        if (!v.isString() || (required && v.toString().trim().isEmpty())) { error(path, required ? "must be a non-empty string" : "must be a string"); return false; }
        out = v.toString();
        return true;
    }
    bool integer(const Object& o, const char* key, const juce::String& path, int low, int high, int& out)
    {
        if (!o.hasProperty(key)) return true;
        const auto& v = o.getProperty(key);
        if (!(v.isInt() || v.isInt64()) || static_cast<int>(v) < low || static_cast<int>(v) > high || static_cast<juce::int64>(v) != (juce::int64) static_cast<int>(v))
        { error(path, "must be an integer from " + juce::String(low) + " to " + juce::String(high)); return false; }
        out = static_cast<int>(v);
        return true;
    }
    bool requiredInteger(const Object& o, const char* key, const juce::String& path, int low, int high, int& out)
    {
        if (!o.hasProperty(key)) { error(path, "is required"); return false; }
        return integer(o, key, path, low, high, out);
    }
    bool number(const Object& o, const char* key, const juce::String& path, double low, double high, double& out)
    {
        if (!o.hasProperty(key)) return true;
        const auto& v = o.getProperty(key);
        const double d = isNumber(v) ? static_cast<double>(v) : 0.0;
        if (!isNumber(v) || !std::isfinite(d) || d < low || d > high)
        { error(path, "must be a number from " + juce::String(low) + " to " + juce::String(high)); return false; }
        out = d;
        return true;
    }
    // A number, or null for "not measured yet". An absent key is also "not measured".
    bool nullableNumber(const Object& o, const char* key, const juce::String& path, double low, double high, std::optional<double>& out)
    {
        out.reset();
        if (!o.hasProperty(key) || o.getProperty(key).isVoid()) return true;
        double d = 0.0;
        if (!number(o, key, path, low, high, d)) return false;
        out = d;
        return true;
    }
    bool boolean(const Object& o, const char* key, const juce::String& path, bool& out)
    {
        if (!o.hasProperty(key)) return true;
        const auto& v = o.getProperty(key);
        if (!v.isBool()) { error(path, "must be true or false"); return false; }
        out = static_cast<bool>(v);
        return true;
    }
};

inline bool readTrigger(Reader& r, const Object& o, const juce::String& path, Trigger& out, bool onlyEventTypes)
{
    juce::String type;
    if (!r.text(o, "type", path + ".type", type, true)) return false;
    bool ok = true;
    Trigger t;
    if (type == "keyswitch" && !onlyEventTypes)
    {
        t.type = Trigger::Type::keyswitch;
        juce::String name;
        if (!r.text(o, "note", path + ".note", name, true)) return false;
        const auto note = parseNoteName(name);
        if (!note) { r.error(path + ".note", "\"" + name + "\" is not a note name (C-2 to G8, C3 is middle C)"); ok = false; }
        else t.note = *note;
        if (o.hasProperty("velocity") && !o.getProperty("velocity").isVoid())
        {
            int v = 0;
            if (r.integer(o, "velocity", path + ".velocity", 1, 127, v)) t.velocity = v; else ok = false;
        }
        r.warnUnknown(o, path, { "type", "note", "velocity" });
    }
    else if (type == "cc")
    {
        t.type = Trigger::Type::cc;
        ok = r.requiredInteger(o, "cc", path + ".cc", 0, 127, t.cc) && r.requiredInteger(o, "value", path + ".value", 0, 127, t.value);
        r.warnUnknown(o, path, { "type", "cc", "value" });
    }
    else if (type == "program_change")
    {
        t.type = Trigger::Type::programChange;
        ok = r.requiredInteger(o, "program", path + ".program", 1, 128, t.program);
        r.warnUnknown(o, path, { "type", "program" });
    }
    else if (type == "channel" && !onlyEventTypes)
    {
        t.type = Trigger::Type::channel;
        ok = r.requiredInteger(o, "channel", path + ".channel", 1, 16, t.channel);
        r.warnUnknown(o, path, { "type", "channel" });
    }
    else
    {
        r.error(path + ".type", onlyEventTypes ? "must be \"cc\" or \"program_change\"" : "must be \"keyswitch\", \"cc\", \"program_change\" or \"channel\"");
        return false;
    }
    if (ok) out = t;
    return ok;
}

inline bool readDelay(Reader& r, const Object& o, const juce::String& path, Delay& out)
{
    Delay d;
    juce::String mode = "fixed";
    bool ok = r.text(o, "mode", path + ".mode", mode);
    if (mode == "fixed") d.mode = Delay::Mode::fixed;
    else if (mode == "velocity_zones") d.mode = Delay::Mode::velocityZones;
    else if (ok) { r.error(path + ".mode", "must be \"fixed\" or \"velocity_zones\""); ok = false; }

    ok = r.nullableNumber(o, "ms", path + ".ms", -maximumAdvanceMs, 0.0, d.ms) && ok;
    ok = r.boolean(o, "skip_first_note", path + ".skip_first_note", d.skipFirstNote) && ok;
    ok = r.nullableNumber(o, "first_note_of_phrase_ms", path + ".first_note_of_phrase_ms", -maximumAdvanceMs, 0.0, d.firstNoteOfPhraseMs) && ok;
    ok = r.text(o, "source", path + ".source", d.source) && ok;

    if (d.mode == Delay::Mode::velocityZones)
    {
        const auto& zones = o.getProperty("zones");
        if (!zones.isArray() || zones.size() == 0) { r.error(path + ".zones", "velocity_zones needs a non-empty list"); return false; }
        int previousHigh = -1;
        for (int i = 0; i < zones.size(); ++i)
        {
            const auto zonePath = path + ".zones[" + juce::String(i) + "]";
            auto* zo = zones[i].getDynamicObject();
            if (zo == nullptr) { r.error(zonePath, "must be an object"); ok = false; continue; }
            VelocityZone z;
            const auto& range = zo->getProperty("velocity");
            if (!range.isArray() || range.size() != 2 || !(range[0].isInt() || range[0].isInt64()) || !(range[1].isInt() || range[1].isInt64()))
            { r.error(zonePath + ".velocity", "must be [min, max] as two integers"); ok = false; continue; }
            z.lowVelocity = static_cast<int>(range[0]);
            z.highVelocity = static_cast<int>(range[1]);
            if (z.lowVelocity < 0 || z.highVelocity > 127 || z.lowVelocity > z.highVelocity)
            { r.error(zonePath + ".velocity", "must stay within 0-127 with min <= max"); ok = false; continue; }
            if (z.lowVelocity <= previousHigh)
            { r.error(zonePath + ".velocity", "zones must be in ascending order and must not overlap"); ok = false; }
            previousHigh = std::max(previousHigh, z.highVelocity);
            ok = r.text(*zo, "speed", zonePath + ".speed", z.speed) && ok;
            ok = r.nullableNumber(*zo, "ms", zonePath + ".ms", -maximumAdvanceMs, 0.0, z.ms) && ok;
            r.warnUnknown(*zo, zonePath, { "velocity", "speed", "ms" });
            d.zones.push_back(z);
        }
        if (d.ms) r.warnings.add(path + ".ms: ignored in velocity_zones mode");
    }
    else if (o.hasProperty("zones")) r.warnings.add(path + ".zones: ignored in fixed mode");

    r.warnUnknown(o, path, { "mode", "ms", "zones", "skip_first_note", "first_note_of_phrase_ms", "source" });
    if (ok) out = d;
    return ok;
}

inline bool readMap(Reader& r, const Object& root, Map& map)
{
    bool ok = true;
    // The version first: a newer file must never be read half-understood.
    if (!root.hasProperty("schema_version")) { r.error("schema_version", "is required"); return false; }
    int version = 0;
    if (!r.integer(root, "schema_version", "schema_version", 1, 1000000, version)) return false;
    if (version > supportedSchemaVersion)
    { r.error("schema_version", juce::String(version) + " is newer than this version of Clef supports (" + juce::String(supportedSchemaVersion) + ")"); return false; }
    map.schemaVersion = version;

    ok = r.text(root, "library", "library", map.library, true) && ok;
    ok = r.text(root, "vendor", "vendor", map.vendor) && ok;
    ok = r.text(root, "notes", "notes", map.notes) && ok;
    if (root.hasProperty("applies_to") && !root.getProperty("applies_to").isVoid())
    {
        const auto& list = root.getProperty("applies_to");
        bool strings = list.isArray();
        for (int i = 0; strings && i < list.size(); ++i) strings = list[i].isString();
        if (!strings) { r.error("applies_to", "must be a list of strings"); ok = false; }
        else for (int i = 0; i < list.size(); ++i) map.appliesTo.add(list[i].toString());
    }

    Object* section = nullptr;
    if (r.optionalObject(root, "keyswitch_defaults", "keyswitch_defaults", section))
    {
        if (section != nullptr)
        {
            auto& k = map.keyswitchDefaults;
            ok = r.number(*section, "lead_time_ms", "keyswitch_defaults.lead_time_ms", 0.0, 500.0, k.leadTimeMs) && ok;
            ok = r.integer(*section, "velocity", "keyswitch_defaults.velocity", 1, 127, k.velocity) && ok;
            ok = r.number(*section, "length_ms", "keyswitch_defaults.length_ms", 1.0, 5000.0, k.lengthMs) && ok;
            r.warnUnknown(*section, "keyswitch_defaults", { "lead_time_ms", "velocity", "length_ms" });
        }
    }
    else ok = false;

    if (r.optionalObject(root, "gain_compensation", "gain_compensation", section))
    {
        if (section != nullptr)
        {
            auto& g = map.gain;
            g.present = true;
            juce::String method = "cc7", reference = "sustain";
            ok = r.text(*section, "method", "gain_compensation.method", method) && ok;
            if (method != "cc7") { r.error("gain_compensation.method", "only \"cc7\" is supported"); ok = false; }
            ok = r.text(*section, "reference", "gain_compensation.reference", reference) && ok;
            if (const auto ref = articulationFromName(reference)) g.reference = *ref;
            else { r.error("gain_compensation.reference", "\"" + reference + "\" is not an articulation"); ok = false; }
            ok = r.text(*section, "source", "gain_compensation.source", g.source) && ok;
            Object* offsets = nullptr;
            if (r.optionalObject(*section, "offsets_db", "gain_compensation.offsets_db", offsets))
            {
                if (offsets != nullptr)
                {
                    for (const auto& property : offsets->getProperties())
                    {
                        const auto name = property.name.toString();
                        const auto articulation = articulationFromName(name);
                        const auto path = "gain_compensation.offsets_db." + name;
                        if (!articulation) { r.error(path, "unknown articulation"); ok = false; continue; }
                        ok = r.nullableNumber(*offsets, name.toRawUTF8(), path, -96.0, 96.0, g.offsetsDb[static_cast<size_t>(*articulation)]) && ok;
                    }
                }
            }
            else ok = false;
            r.warnUnknown(*section, "gain_compensation", { "method", "reference", "offsets_db", "source" });
        }
    }
    else ok = false;

    Object* articulations = nullptr;
    if (!r.optionalObject(root, "articulations", "articulations", articulations)) ok = false;
    else if (articulations == nullptr || articulations->getProperties().size() == 0) { r.error("articulations", "needs at least one articulation"); ok = false; }
    else
    {
        for (const auto& property : articulations->getProperties())
        {
            const auto name = property.name.toString();
            const auto path = "articulations." + name;
            const auto articulation = articulationFromName(name);
            if (!articulation) { r.error(path, "unknown articulation (sustain, legato, staccato, spiccato, marcato, pizzicato)"); ok = false; continue; }
            auto* o = property.value.getDynamicObject();
            if (o == nullptr) { r.error(path, "must be an object"); ok = false; continue; }
            ArticulationDef def;
            def.articulation = *articulation;
            bool defOk = true;
            Object* trigger = nullptr;
            if (!r.optionalObject(*o, "trigger", path + ".trigger", trigger) || trigger == nullptr)
            { if (trigger == nullptr) r.error(path + ".trigger", "is required"); defOk = false; }
            else defOk = readTrigger(r, *trigger, path + ".trigger", def.trigger, false);
            Object* extra = nullptr;
            if (!r.optionalObject(*o, "requires", path + ".requires", extra)) defOk = false;
            else if (extra != nullptr)
            {
                Trigger t;
                if (readTrigger(r, *extra, path + ".requires", t, true)) def.requires_ = t; else defOk = false;
            }
            Object* delay = nullptr;
            if (!r.optionalObject(*o, "delay", path + ".delay", delay)) defOk = false;
            else if (delay != nullptr) defOk = readDelay(r, *delay, path + ".delay", def.delay) && defOk;
            juce::String role;
            defOk = r.text(*o, "velocity_role", path + ".velocity_role", role) && defOk;
            if (role == "legato_speed") def.velocityIsLegatoSpeed = true;
            else if (role.isNotEmpty()) { r.error(path + ".velocity_role", "only \"legato_speed\" is supported"); defOk = false; }
            r.warnUnknown(*o, path, { "trigger", "requires", "delay", "velocity_role" });
            if (defOk) map.articulations[static_cast<size_t>(*articulation)] = def; else ok = false;
        }
    }

    if (r.optionalObject(root, "classifier_hints", "classifier_hints", section))
    {
        if (section != nullptr)
        {
            auto& h = map.hints;
            ok = r.number(*section, "spiccato_max_ms", "classifier_hints.spiccato_max_ms", 1.0, 60000.0, h.spiccatoMaxMs) && ok;
            ok = r.number(*section, "staccato_max_ms", "classifier_hints.staccato_max_ms", 1.0, 60000.0, h.staccatoMaxMs) && ok;
            ok = r.number(*section, "legato_min_overlap_ms", "classifier_hints.legato_min_overlap_ms", 0.0, 60000.0, h.legatoMinOverlapMs) && ok;
            ok = r.integer(*section, "marcato_min_velocity", "classifier_hints.marcato_min_velocity", 1, 127, h.marcatoMinVelocity) && ok;
            ok = r.number(*section, "sustain_min_ms", "classifier_hints.sustain_min_ms", 1.0, 60000.0, h.sustainMinMs) && ok;
            r.warnUnknown(*section, "classifier_hints", { "spiccato_max_ms", "staccato_max_ms", "legato_min_overlap_ms", "marcato_min_velocity", "sustain_min_ms" });
        }
        if (ok && !(map.hints.spiccatoMaxMs <= map.hints.staccatoMaxMs && map.hints.staccatoMaxMs <= map.hints.sustainMinMs))
        { r.error("classifier_hints", "thresholds must satisfy spiccato_max_ms <= staccato_max_ms <= sustain_min_ms"); ok = false; }
    }
    else ok = false;

    r.warnUnknown(root, "", { "schema_version", "library", "vendor", "applies_to", "notes", "keyswitch_defaults", "gain_compensation",
                              "articulations", "classifier_hints" });
    return ok;
}

inline juce::var number(const std::optional<double>& v) { return v ? juce::var(*v) : juce::var(); }

inline juce::var toVar(const Trigger& t)
{
    auto* o = new Object();
    switch (t.type)
    {
        case Trigger::Type::keyswitch:
            o->setProperty("type", "keyswitch");
            o->setProperty("note", noteNameOf(t.note));
            if (t.velocity) o->setProperty("velocity", *t.velocity);
            break;
        case Trigger::Type::cc: o->setProperty("type", "cc"); o->setProperty("cc", t.cc); o->setProperty("value", t.value); break;
        case Trigger::Type::programChange: o->setProperty("type", "program_change"); o->setProperty("program", t.program); break;
        case Trigger::Type::channel: o->setProperty("type", "channel"); o->setProperty("channel", t.channel); break;
    }
    return juce::var(o);
}
} // namespace detail

// Parse and validate. A map with any error is not returned; unknown fields only add warnings.
inline LoadResult parse(const juce::String& json)
{
    LoadResult result;
    juce::var parsed;
    const auto status = juce::JSON::parse(json, parsed);
    if (status.failed() || parsed.getDynamicObject() == nullptr)
    {
        result.errors.add(status.failed() ? "JSON: " + status.getErrorMessage() : juce::String("JSON: the top level must be an object"));
        return result;
    }
    detail::Reader reader { result.errors, result.warnings };
    Map map;
    if (detail::readMap(reader, *parsed.getDynamicObject(), map) && result.errors.isEmpty()) result.map = std::move(map);
    return result;
}

inline LoadResult load(const juce::File& file)
{
    if (!file.existsAsFile()) { LoadResult r; r.errors.add("File: does not exist"); return r; }
    if (file.getSize() > 1024 * 1024) { LoadResult r; r.errors.add("File: larger than 1 MB, not an articulation map"); return r; }
    return parse(file.loadFileAsString());
}

// Canonical JSON for a map; parse(serialise(m)) gives an equal map, `null` values included.
inline juce::var toVar(const Map& m)
{
    using namespace detail;
    auto* root = new Object();
    root->setProperty("schema_version", m.schemaVersion);
    root->setProperty("library", m.library);
    if (m.vendor.isNotEmpty()) root->setProperty("vendor", m.vendor);
    if (m.appliesTo.size() > 0) { juce::Array<juce::var> a; for (const auto& s : m.appliesTo) a.add(s); root->setProperty("applies_to", a); }
    if (m.notes.isNotEmpty()) root->setProperty("notes", m.notes);

    auto* k = new Object();
    k->setProperty("lead_time_ms", m.keyswitchDefaults.leadTimeMs);
    k->setProperty("velocity", m.keyswitchDefaults.velocity);
    k->setProperty("length_ms", m.keyswitchDefaults.lengthMs);
    root->setProperty("keyswitch_defaults", juce::var(k));

    if (m.gain.present)
    {
        auto* g = new Object();
        g->setProperty("method", "cc7");
        g->setProperty("reference", nameOf(m.gain.reference));
        auto* offsets = new Object();
        for (size_t i = 0; i < articulationNames.size(); ++i) offsets->setProperty(articulationNames[i], number(m.gain.offsetsDb[i]));
        g->setProperty("offsets_db", juce::var(offsets));
        if (m.gain.source.isNotEmpty()) g->setProperty("source", m.gain.source);
        root->setProperty("gain_compensation", juce::var(g));
    }

    auto* articulations = new Object();
    for (size_t i = 0; i < articulationNames.size(); ++i)
    {
        if (!m.articulations[i]) continue;
        const auto& a = *m.articulations[i];
        auto* o = new Object();
        o->setProperty("trigger", toVar(a.trigger));
        if (a.requires_) o->setProperty("requires", toVar(*a.requires_));
        auto* d = new Object();
        d->setProperty("mode", a.delay.mode == Delay::Mode::fixed ? "fixed" : "velocity_zones");
        if (a.delay.mode == Delay::Mode::fixed) d->setProperty("ms", number(a.delay.ms));
        else
        {
            d->setProperty("skip_first_note", a.delay.skipFirstNote);
            d->setProperty("first_note_of_phrase_ms", number(a.delay.firstNoteOfPhraseMs));
            juce::Array<juce::var> zones;
            for (const auto& z : a.delay.zones)
            {
                auto* zo = new Object();
                juce::Array<juce::var> range; range.add(z.lowVelocity); range.add(z.highVelocity);
                zo->setProperty("velocity", range);
                if (z.speed.isNotEmpty()) zo->setProperty("speed", z.speed);
                zo->setProperty("ms", number(z.ms));
                zones.add(juce::var(zo));
            }
            d->setProperty("zones", zones);
        }
        if (a.delay.mode == Delay::Mode::fixed && a.delay.skipFirstNote) d->setProperty("skip_first_note", true);
        if (a.delay.source.isNotEmpty()) d->setProperty("source", a.delay.source);
        o->setProperty("delay", juce::var(d));
        if (a.velocityIsLegatoSpeed) o->setProperty("velocity_role", "legato_speed");
        articulations->setProperty(articulationNames[i], juce::var(o));
    }
    root->setProperty("articulations", juce::var(articulations));

    auto* h = new Object();
    h->setProperty("spiccato_max_ms", m.hints.spiccatoMaxMs);
    h->setProperty("staccato_max_ms", m.hints.staccatoMaxMs);
    h->setProperty("legato_min_overlap_ms", m.hints.legatoMinOverlapMs);
    h->setProperty("marcato_min_velocity", m.hints.marcatoMinVelocity);
    h->setProperty("sustain_min_ms", m.hints.sustainMinMs);
    root->setProperty("classifier_hints", juce::var(h));
    return juce::var(root);
}

inline juce::String serialise(const Map& m) { return juce::JSON::toString(toVar(m), false); }
inline bool operator==(const Map& a, const Map& b) { return serialise(a) == serialise(b); }

// One line per problem, naming the file: what the alert dialog shows when a map does not load.
inline juce::String describeFailure(const juce::File& file, const LoadResult& result)
{
    juce::String text = "The articulation map \"" + file.getFileName() + "\" was not loaded:\n";
    for (const auto& e : result.errors) text << "\n" << e;
    return text;
}

// The folder users keep their maps in: ~/Library/Application Support/Clef/ArticulationMaps/ on macOS.
inline juce::File userFolder()
{
    // JUCE's user application data folder is ~/Library on macOS: Application Support is a child of it.
    auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    base = base.getChildFile("Application Support");
#endif
    return base.getChildFile("Clef").getChildFile("ArticulationMaps");
}

struct ScanEntry { juce::File file; LoadResult result; };

// Every .json file directly in `folder`, valid or not, so one bad file never hides the others.
inline std::vector<ScanEntry> scan(const juce::File& folder)
{
    std::vector<ScanEntry> entries;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.json", juce::File::FollowSymlinks::no))
        entries.push_back({ file, load(file) });
    std::sort(entries.begin(), entries.end(), [](const ScanEntry& a, const ScanEntry& b) { return a.file.getFileName() < b.file.getFileName(); });
    return entries;
}
} // namespace composer::articulationmap

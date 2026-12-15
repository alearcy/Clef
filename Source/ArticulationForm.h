#pragma once
// D127 — the model behind the Articulation Libraries form. Every control edits one field by a path such as
// "art.legato.delay.ms" with its text. An edit is applied to a copy of the map and kept only when D126's own
// validation accepts the whole copy, so the form can never hold a map that would not load again. A rejected
// edit leaves the map as it was and reports the reason; the page keeps the typed text beside that reason.
#include "ArticulationLibraries.h"

namespace composer::articulationmap
{
class Form
{
public:
    explicit Form(Map initial) : map(std::move(initial)), saved(map) {}

    const Map& current() const { return map; }
    bool dirty() const { return !(map == saved); }
    // False while any field holds typed text that was refused: such a form cannot be saved.
    bool canSave() const { return rejected.size() == 0; }
    juce::String errorFor(const juce::String& path) const { return rejected.containsKey(path) ? rejected[path] : juce::String(); }
    void markSaved() { saved = map; rejected.clear(); }
    void revert() { map = saved; rejected.clear(); }

    // Applies `text` to the field. Returns an empty string on success, else the reason (and the field is flagged).
    juce::String set(const juce::String& path, const juce::String& text)
    {
        auto copy = map;
        auto reason = apply(copy, path, text.trim());
        if (reason.isEmpty())
        {
            const auto check = parse(serialise(copy));
            if (!check.ok()) reason = check.errors[0];
        }
        if (reason.isNotEmpty()) { rejected.set(path, reason); return reason; }
        rejected.remove(juce::StringRef(path));
        map = std::move(copy);
        return {};
    }

    // The text a control should show for the field.
    juce::String text(const juce::String& path) const { return read(map, path); }

private:
    Map map, saved;
    juce::StringPairArray rejected;

    static std::optional<double> number(const juce::String& text, bool& ok)
    {
        ok = true;
        if (text.isEmpty()) return std::nullopt;
        if (!text.containsOnly("0123456789.-") || text == "-" || text == ".") { ok = false; return std::nullopt; }
        return text.getDoubleValue();
    }
    // The composer reads delays as "plays early by N ms" (positive); the file stores them negative.
    static juce::String showEarly(const std::optional<double>& v) { return v ? show(-*v) : juce::String(); }
    static juce::String show(double v) { return show(std::optional<double>(v)); }
    static juce::String show(const std::optional<double>& v) { return v ? juce::String(*v, 3).trimCharactersAtEnd("0").trimCharactersAtEnd(".") : juce::String(); }

    static juce::String read(const Map& m, const juce::String& path)
    {
        const auto parts = juce::StringArray::fromTokens(path, ".", {});
        if (path == "library") return m.library;
        if (path == "vendor") return m.vendor;
        if (path == "notes") return m.notes;
        if (path == "appliesTo") return m.appliesTo.joinIntoString(", ");
        if (parts.size() >= 3 && parts[0] == "art")
        {
            const auto a = articulationFromName(parts[1]);
            if (!a) return {};
            const auto* def = m.find(*a);
            const auto field = parts.joinIntoString(".", 2);
            if (field == "enabled") return def != nullptr ? "true" : "false";
            if (def == nullptr) return {};
            const auto& t = def->trigger;
            if (field == "trigger.type") return t.type == Trigger::Type::keyswitch ? "keyswitch" : t.type == Trigger::Type::cc ? "cc" : t.type == Trigger::Type::programChange ? "program_change" : "channel";
            if (field == "trigger.note") return noteNameOf(t.note);
            if (field == "trigger.velocity") return t.velocity ? juce::String(*t.velocity) : juce::String();
            if (field == "trigger.cc") return juce::String(t.cc);
            if (field == "trigger.value") return juce::String(t.value);
            if (field == "trigger.program") return juce::String(t.program);
            if (field == "trigger.channel") return juce::String(t.channel);
            if (field == "requires.type") return !def->requires_ ? "none" : def->requires_->type == Trigger::Type::cc ? "cc" : "program_change";
            if (def->requires_ && field == "requires.cc") return juce::String(def->requires_->cc);
            if (def->requires_ && field == "requires.value") return juce::String(def->requires_->value);
            if (def->requires_ && field == "requires.program") return juce::String(def->requires_->program);
            if (field == "delay.mode") return def->delay.mode == Delay::Mode::fixed ? "fixed" : "velocity_zones";
            if (field == "delay.ms") return show(def->delay.ms);
            if (field == "delay.early") return showEarly(def->delay.ms);
            if (field == "delay.firstEarly") return showEarly(def->delay.firstNoteOfPhraseMs);
            if (field == "delay.skipFirst") return def->delay.skipFirstNote ? "true" : "false";
            if (field == "delay.firstNoteMs") return show(def->delay.firstNoteOfPhraseMs);
            if (field == "velocityRole") return def->velocityIsLegatoSpeed ? "true" : "false";
            if (field == "dynamics") return dynamicsNames[static_cast<size_t>(def->dynamics())];
            if (field == "level") return show(m.gain.offsetsDb[static_cast<size_t>(*a)]);
            if (parts.size() == 5 && parts[2] == "zone")
            {
                const auto i = parts[3].getIntValue();
                if (!juce::isPositiveAndBelow(i, (int) def->delay.zones.size())) return {};
                const auto& z = def->delay.zones[(size_t) i];
                if (parts[4] == "low") return juce::String(z.lowVelocity);
                if (parts[4] == "high") return juce::String(z.highVelocity);
                if (parts[4] == "speed") return z.speed;
                if (parts[4] == "ms") return show(z.ms);
                if (parts[4] == "early") return showEarly(z.ms);
            }
        }
        return {};
    }

    static juce::String apply(Map& m, const juce::String& path, const juce::String& text)
    {
        const auto parts = juce::StringArray::fromTokens(path, ".", {});
        bool ok = true;
        const auto integer = [&](int& out) { if (!text.containsOnly("0123456789-") || text.isEmpty() || text == "-") return false; out = text.getIntValue(); return true; };
        const auto badNumber = juce::String("must be a number");

        if (path == "library") { m.library = text; return {}; }
        if (path == "vendor") { m.vendor = text; return {}; }
        if (path == "notes") { m.notes = text; return {}; }
        if (path == "appliesTo")
        {
            m.appliesTo.clear();
            for (const auto& item : juce::StringArray::fromTokens(text, ",", {})) if (item.trim().isNotEmpty()) m.appliesTo.add(item.trim());
            return {};
        }
        if (parts.size() >= 3 && parts[0] == "art")
        {
            const auto a = articulationFromName(parts[1]);
            if (!a) return "unknown articulation";
            auto& slot = m.articulations[static_cast<size_t>(*a)];
            const auto field = parts.joinIntoString(".", 2);
            if (field == "enabled")
            {
                if (text == "true" && !slot)
                {
                    ArticulationDef def;
                    def.articulation = *a;
                    def.trigger.note = 24 + static_cast<int>(*a);
                    slot = def;
                }
                else if (text == "false") slot.reset();
                return {};
            }
            if (!slot) return "this articulation is switched off";
            auto& def = *slot;
            auto& t = def.trigger;
            if (field == "trigger.type")
            {
                const auto note = t.note;
                t = Trigger {};
                t.note = note;
                if (text == "keyswitch") t.type = Trigger::Type::keyswitch;
                else if (text == "cc") t.type = Trigger::Type::cc;
                else if (text == "program_change") t.type = Trigger::Type::programChange;
                else if (text == "channel") t.type = Trigger::Type::channel;
                else return "unknown trigger type";
                return {};
            }
            if (field == "trigger.note")
            {
                const auto n = parseNoteName(text);
                if (!n) return "is not a note name (C-2 to G8, C3 is middle C)";
                t.note = *n; return {};
            }
            if (field == "trigger.velocity")
            {
                if (text.isEmpty()) { t.velocity.reset(); return {}; }
                int v = 0; if (!integer(v)) return "must be a whole number";
                t.velocity = v; return {};
            }
            if (field == "trigger.cc") return integer(t.cc) ? juce::String() : juce::String("must be a whole number");
            if (field == "trigger.value") return integer(t.value) ? juce::String() : juce::String("must be a whole number");
            if (field == "trigger.program") return integer(t.program) ? juce::String() : juce::String("must be a whole number");
            if (field == "trigger.channel") return integer(t.channel) ? juce::String() : juce::String("must be a whole number");
            if (field == "requires.type")
            {
                if (text == "none") def.requires_.reset();
                else if (text == "cc") { Trigger r; r.type = Trigger::Type::cc; def.requires_ = r; }
                else if (text == "program_change") { Trigger r; r.type = Trigger::Type::programChange; def.requires_ = r; }
                else return "unknown event type";
                return {};
            }
            if (field.startsWith("requires."))
            {
                if (!def.requires_) return "no extra event is set";
                auto& r = *def.requires_;
                if (field == "requires.cc") return integer(r.cc) ? juce::String() : juce::String("must be a whole number");
                if (field == "requires.value") return integer(r.value) ? juce::String() : juce::String("must be a whole number");
                if (field == "requires.program") return integer(r.program) ? juce::String() : juce::String("must be a whole number");
            }
            if (field == "delay.mode")
            {
                if (text == "fixed") { def.delay.mode = Delay::Mode::fixed; return {}; }
                if (text != "velocity_zones") return "unknown delay mode";
                def.delay.mode = Delay::Mode::velocityZones;
                if (def.delay.zones.empty()) def.delay.zones.push_back({});
                return {};
            }
            if (field == "delay.early" || field == "delay.firstEarly")
            {
                const auto n = number(text, ok);
                if (!ok) return badNumber;
                if (n && *n < 0.0) return "must be 0 or more: it is how early the note is sent";
                const auto stored = n ? std::optional<double>(-*n) : std::nullopt;
                (field == "delay.early" ? def.delay.ms : def.delay.firstNoteOfPhraseMs) = stored;
                return {};
            }
            if (field == "delay.ms") { const auto n = number(text, ok); if (!ok) return badNumber; def.delay.ms = n; return {}; }
            if (field == "delay.firstNoteMs") { const auto n = number(text, ok); if (!ok) return badNumber; def.delay.firstNoteOfPhraseMs = n; return {}; }
            if (field == "delay.skipFirst") { def.delay.skipFirstNote = text == "true"; return {}; }
            if (field == "velocityRole") { def.velocityIsLegatoSpeed = text == "true"; return {}; }
            if (field == "level")
            {
                // D133: dB against the reference articulation, typed by the composer or measured later (D134).
                const auto n = number(text, ok);
                if (!ok) return badNumber;
                if (m.gain.reference == *a && n) return "the reference articulation is always 0 dB";
                if (n && (*n < -24.0 || *n > 24.0)) return "must be between -24 and 24 dB";
                m.gain.present = true;
                m.gain.offsetsDb[static_cast<size_t>(*a)] = n;
                m.gain.source = "manual";
                return {};
            }
            if (field == "dynamics")
            {
                for (size_t d = 0; d < dynamicsNames.size(); ++d)
                    if (text == dynamicsNames[d])
                    {
                        const auto chosen = static_cast<Dynamics>(d);
                        def.dynamics_ = chosen == defaultDynamics(def.articulation) ? std::nullopt : std::optional<Dynamics>(chosen);
                        return {};
                    }
                return "must be velocity, cc1 or cc11";
            }
            if (field == "zone.add")
            {
                auto& zones = def.delay.zones;
                const int low = zones.empty() ? 0 : zones.back().highVelocity + 1;
                if (low > 127) return "there is no velocity left for another zone";
                VelocityZone z; z.lowVelocity = low; z.highVelocity = 127;
                zones.push_back(z); return {};
            }
            if (field == "zone.remove")
            {
                if (def.delay.zones.size() <= 1) return "velocity zones need at least one zone";
                def.delay.zones.pop_back(); return {};
            }
            if (parts.size() == 5 && parts[2] == "zone")
            {
                const auto i = parts[3].getIntValue();
                if (!juce::isPositiveAndBelow(i, (int) def.delay.zones.size())) return "no such zone";
                auto& z = def.delay.zones[(size_t) i];
                if (parts[4] == "low") return integer(z.lowVelocity) ? juce::String() : juce::String("must be a whole number");
                if (parts[4] == "high") return integer(z.highVelocity) ? juce::String() : juce::String("must be a whole number");
                if (parts[4] == "speed") { z.speed = text; return {}; }
                if (parts[4] == "ms") { const auto n = number(text, ok); if (!ok) return badNumber; z.ms = n; return {}; }
                if (parts[4] == "early")
                {
                    const auto n = number(text, ok);
                    if (!ok) return badNumber;
                    if (n && *n < 0.0) return "must be 0 or more: it is how early the note is sent";
                    z.ms = n ? std::optional<double>(-*n) : std::nullopt;
                    return {};
                }
            }
        }
        return "unknown field " + path;
    }
};
} // namespace composer::articulationmap

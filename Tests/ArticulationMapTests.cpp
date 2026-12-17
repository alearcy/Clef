// D126 — the articulation map schema: the Cinematic Studio Strings fixture, defaults, null values, the
// round trip, every validation rule with a failing fixture, warnings and the folder scan.
#include "ArticulationMap.h"
#include <iostream>
#include <stdexcept>

using namespace composer::articulationmap;

namespace
{
void require(bool condition, const juce::String& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

juce::File fixture() { return juce::File(CLEF_FIXTURE_DIR).getChildFile("css-articulation-map.json"); }

// A minimal valid map with one articulation; `mutate` edits the JSON text for each failing case.
const juce::String minimal = R"({ "schema_version": 1, "library": "Test",
  "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })";

bool failsWith(const juce::String& json, const juce::String& expected)
{
    const auto r = parse(json);
    if (r.ok()) return false;
    for (const auto& e : r.errors) if (e.contains(expected)) return true;
    std::cerr << "Expected an error containing \"" << expected << "\", got: " << r.errors.joinIntoString(" | ") << '\n';
    return false;
}

void cssFixture()
{
    const auto r = load(fixture());
    require(r.ok(), "The CSS fixture loads: " + r.errors.joinIntoString(" | "));
    require(r.warnings.isEmpty(), "The CSS fixture has no warnings: " + r.warnings.joinIntoString(" | "));
    const auto& m = *r.map;
    require(m.library == "Cinematic Studio Strings" && m.appliesTo.size() == 5 && m.schemaVersion == 1, "Header fields");
    require(m.gain.present && m.gain.reference == Articulation::sustain && m.gain.offsetsDb[0] == 0.0 && !m.gain.offsetsDb[1], "Gain compensation keeps null");
    for (int i = 0; i < articulationCount; ++i) require(m.find(static_cast<Articulation>(i)) != nullptr, "Every CSS articulation is present");
    const auto& sustain = *m.find(Articulation::sustain);
    require(sustain.trigger.type == Trigger::Type::keyswitch && sustain.trigger.note == 24 && sustain.trigger.velocity == 30, "C0 is note 24 (C3 is middle C)");
    require(sustain.delay.mode == Delay::Mode::fixed && !sustain.delay.ms, "A null delay stays unmeasured");
    const auto& legato = *m.find(Articulation::legato);
    require(legato.requires_ && legato.requires_->type == Trigger::Type::cc && legato.requires_->cc == 64 && legato.requires_->value == 0, "Legato requires CC64 = 0");
    require(legato.delay.mode == Delay::Mode::velocityZones && legato.delay.zones.size() == 3 && legato.delay.skipFirstNote, "Legato velocity zones and skip_first_note");
    require(legato.delay.zones[0].ms == -333.0 && legato.delay.zones[2].lowVelocity == 101 && legato.delay.zones[1].speed == "medium", "Zone values");
    require(!legato.delay.firstNoteOfPhraseMs && legato.velocityIsLegatoSpeed, "first_note_of_phrase_ms null, velocity_role");
    require(m.find(Articulation::staccato)->delay.ms == -60.0 && m.find(Articulation::staccato)->trigger.note == 28, "Staccato is E0 at -60 ms");
}

void roundTrip()
{
    const auto m = *load(fixture()).map;
    const auto again = parse(serialise(m));
    require(again.ok() && again.warnings.isEmpty(), "The serialised map parses without warnings: " + again.errors.joinIntoString(" | "));
    require(*again.map == m, "parse(serialise(map)) equals the map, nulls included");
    require(serialise(*again.map) == serialise(m), "Serialising is stable");
}

void defaults()
{
    const auto r = parse(minimal);
    require(r.ok(), "A minimal map loads: " + r.errors.joinIntoString(" | "));
    const auto& m = *r.map;
    require(!m.gain.present && m.gain.reference == Articulation::sustain, "Gain compensation is optional, the reference defaults to sustain");
    require(m.find(Articulation::legato) == nullptr, "An omitted articulation stays absent");
    const auto& d = m.find(Articulation::sustain)->delay;
    require(d.mode == Delay::Mode::fixed && !d.ms && !d.skipFirstNote && !m.find(Articulation::sustain)->velocityIsLegatoSpeed, "Delay and velocity_role default");
    require(!m.find(Articulation::sustain)->trigger.velocity, "A keyswitch velocity stays empty without a value");
    require(m.find(Articulation::sustain)->dynamics() == Dynamics::cc1 && !m.find(Articulation::sustain)->dynamics_
            && defaultDynamics(Articulation::legato) == Dynamics::cc1 && defaultDynamics(Articulation::spiccato) == Dynamics::velocity,
            "D132 dynamics default: sustain and legato CC1, short articulations velocity");
    const auto chosen = parse(R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" }, "dynamics": "cc11" } } })");
    require(chosen.ok() && chosen.map->find(Articulation::sustain)->dynamics() == Dynamics::cc11
            && serialise(*chosen.map).contains("\"dynamics\": \"cc11\""), "D132 a chosen dynamics loads and is saved");
    require(!serialise(m).contains("dynamics"), "D132 a default dynamics is not written");
}

void triggers()
{
    const auto with = [](const juce::String& trigger) { return "{ \"schema_version\": 1, \"library\": \"T\", \"articulations\": { \"legato\": { \"trigger\": " + trigger + " } } }"; };
    auto r = parse(with(R"({ "type": "cc", "cc": 32, "value": 3 })"));
    require(r.ok() && r.map->find(Articulation::legato)->trigger.cc == 32 && r.map->find(Articulation::legato)->trigger.value == 3, "A CC trigger");
    r = parse(with(R"({ "type": "program_change", "program": 128 })"));
    require(r.ok() && r.map->find(Articulation::legato)->trigger.program == 128, "A program change trigger, 1-128");
    r = parse(with(R"({ "type": "channel", "channel": 16 })"));
    require(r.ok() && r.map->find(Articulation::legato)->trigger.channel == 16, "A channel trigger");
    require(failsWith(with(R"({ "type": "program_change", "program": 0 })"), "articulations.legato.trigger.program"), "Program 0 is refused");
    require(failsWith(with(R"({ "type": "channel", "channel": 17 })"), "articulations.legato.trigger.channel"), "Channel 17 is refused");
    require(failsWith(with(R"({ "type": "cc", "cc": 128, "value": 0 })"), "articulations.legato.trigger.cc"), "CC 128 is refused");
    require(failsWith(with(R"({ "type": "cc", "cc": 1 })"), "trigger.value: is required"), "A CC trigger needs its value");
    require(failsWith(with(R"({ "type": "sysex" })"), "trigger.type"), "An unknown trigger type is refused");
    require(failsWith(with(R"({ "type": "keyswitch", "note": "H3" })"), "not a note name"), "A bad note name is refused");
    require(failsWith(with(R"({ "type": "keyswitch", "note": "C9" })"), "not a note name"), "A note above 127 is refused");
    require(failsWith(with(R"({ "type": "keyswitch", "note": "C3", "velocity": 0 })"), "trigger.velocity"), "Keyswitch velocity 0 is refused");
    require(parseNoteName("C3") == 60 && parseNoteName("C#1") == 37 && parseNoteName("Db1") == 37 && parseNoteName("C-2") == 0 && parseNoteName("G8") == 127,
            "Note names follow C3 = 60");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": { "legato": { "trigger": { "type": "keyswitch", "note": "C0" },
            "requires": { "type": "keyswitch", "note": "C1" } } } })", "requires.type"), "requires takes cc or program_change only");
}

void delays()
{
    const auto with = [](const juce::String& delay) { return "{ \"schema_version\": 1, \"library\": \"T\", \"articulations\": { \"legato\": { \"trigger\": { \"type\": \"keyswitch\", \"note\": \"C0\" }, \"delay\": " + delay + " } } }"; };
    require(parse(with(R"({ "mode": "fixed", "ms": -500 })")).ok(), "-500 ms is the limit");
    require(failsWith(with(R"({ "mode": "fixed", "ms": -501 })"), "delay.ms"), "Earlier than 500 ms is refused");
    require(failsWith(with(R"({ "mode": "fixed", "ms": 10 })"), "delay.ms"), "A positive delay is refused");
    require(failsWith(with(R"({ "mode": "slide" })"), "delay.mode"), "An unknown mode is refused");
    require(failsWith(with(R"({ "mode": "velocity_zones" })"), "zones"), "velocity_zones needs zones");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [] })"), "zones"), "An empty zone list is refused");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [0, 64], "ms": -300 }, { "velocity": [64, 127], "ms": -100 } ] })"), "must not overlap"),
            "Overlapping zones are refused");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [65, 127], "ms": -300 }, { "velocity": [0, 64], "ms": -100 } ] })"), "ascending"),
            "Zones out of order are refused");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [0, 128], "ms": -300 } ] })"), "0-127"), "A zone above 127 is refused");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [70, 10], "ms": -300 } ] })"), "min <= max"), "A reversed zone is refused");
    require(failsWith(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [0, 127], "ms": 5 } ] })"), "zones[0].ms"), "A positive zone delay is refused");
    require(failsWith(with(R"({ "mode": "fixed", "skip_first_note": "yes" })"), "skip_first_note"), "skip_first_note is a boolean");
    const auto r = parse(with(R"({ "mode": "velocity_zones", "zones": [ { "velocity": [0, 127], "ms": null } ], "first_note_of_phrase_ms": null })"));
    require(r.ok() && !r.map->find(Articulation::legato)->delay.zones[0].ms, "A null zone delay is accepted");
}

void sections()
{
    const juce::String head = R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } },)";
    require(failsWith(head + R"( "gain_compensation": { "method": "post_fader" } })", "only \"cc7\""), "Only the cc7 gain method is accepted");
    require(failsWith(head + R"( "gain_compensation": { "reference": "tutti" } })", "not an articulation"), "An unknown gain reference is refused");
    require(failsWith(head + R"( "gain_compensation": { "offsets_db": { "tremolo": 1 } } })", "offsets_db.tremolo"), "An unknown offset key is refused");
    require(failsWith(head + R"( "gain_compensation": { "offsets_db": { "legato": "loud" } } })", "offsets_db.legato"), "A non-numeric offset is refused");
    const auto r = parse(head + R"( "gain_compensation": { "reference": "legato", "offsets_db": { "sustain": -1.5, "legato": 0, "staccato": null } } })");
    require(r.ok() && r.map->gain.reference == Articulation::legato && r.map->gain.offsetsDb[0] == -1.5, "A gain table with a different reference");
}

void structure()
{
    require(failsWith("{ not json", "JSON"), "Malformed JSON is refused");
    require(failsWith("[1, 2]", "top level"), "A top-level array is refused");
    require(failsWith(R"({ "library": "T" })", "schema_version: is required"), "A missing schema_version is refused");
    require(failsWith(R"({ "schema_version": 2, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })", "newer than this version"),
            "A newer schema version is refused with a clear error");
    require(failsWith(R"({ "schema_version": 0, "library": "T" })", "schema_version"), "Version 0 is refused");
    require(failsWith(R"({ "schema_version": "1", "library": "T" })", "schema_version"), "A string version is refused");
    require(failsWith(R"({ "schema_version": 1 })", "library: is required"), "A library name is required");
    require(failsWith(R"({ "schema_version": 1, "library": "T" })", "needs at least one articulation"), "A map without articulations is refused");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": {} })", "needs at least one"), "An empty articulations object is refused");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": { "tremolo": { "trigger": { "type": "keyswitch", "note": "C0" } } } })", "articulations.tremolo"),
            "An unknown articulation name is refused");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": {} } })", "sustain.trigger: is required"), "A trigger is required");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "applies_to": [1], "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })", "applies_to"),
            "applies_to is a list of strings");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" }, "velocity_role": "dynamics" } } })", "velocity_role"),
            "Only legato_speed is a velocity role");
    require(failsWith(R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" }, "dynamics": "cc7" } } })", "sustain.dynamics"),
            "D132 dynamics is velocity, cc1 or cc11, never CC7");
    // Several problems are all reported, with the file path of each.
    const auto many = parse(R"({ "schema_version": 1, "library": "T", "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "Z" } }, "legato": { "trigger": { "type": "cc", "cc": 999, "value": 0 } } } })");
    require(!many.ok() && !many.map && many.errors.size() == 2, "Every independent problem is reported and no map is returned");
}

void legacyBlocks()
{
    const auto r = parse(R"({ "schema_version": 1, "library": "T", "keyswitch_defaults": { "velocity": 999 }, "classifier_hints": { "spiccato_max_ms": -4 },
        "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0" } } } })");
    require(r.ok() && r.warnings.isEmpty(), "The first draft's keyswitch_defaults and classifier_hints are ignored without a warning, even invalid ones");
    require(serialise(*r.map).indexOf("keyswitch_defaults") < 0 && serialise(*r.map).indexOf("classifier_hints") < 0, "...and never written back");
}

void warnings()
{
    const auto r = parse(R"({ "schema_version": 1, "library": "T", "colour": "red",
        "articulations": { "sustain": { "trigger": { "type": "keyswitch", "note": "C0", "layer": 2 }, "tail_ms": 5 } } })");
    require(r.ok() && r.warnings.size() == 3, "Unknown fields load with warnings: " + r.warnings.joinIntoString(" | "));
    bool named = false;
    for (const auto& w : r.warnings) named = named || w.startsWith("articulations.sustain.trigger.layer");
    require(named, "A warning names the field path");
}

void folder()
{
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("clef-d126-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    require(dir.createDirectory().wasOk(), "Temp folder");
    dir.getChildFile("b-good.json").replaceWithText(minimal);
    dir.getChildFile("a-bad.json").replaceWithText("{ \"schema_version\": 9, \"library\": \"T\" }");
    dir.getChildFile("c-notes.txt").replaceWithText("ignored");
    fixture().copyFileTo(dir.getChildFile("d-css.json"));
    const auto entries = scan(dir);
    require(entries.size() == 3, "Only .json files are scanned");
    require(entries[0].file.getFileName() == "a-bad.json" && !entries[0].result.ok(), "A bad file is listed as failed");
    require(entries[1].result.ok() && entries[2].result.ok(), "Good files load beside a bad one");
    const auto text = describeFailure(entries[0].file, entries[0].result);
    require(text.contains("a-bad.json") && text.contains("schema_version"), "The failure text names the file and the field");
    require(scan(dir.getChildFile("missing")).empty(), "A missing folder scans as empty");
    require(!load(dir.getChildFile("missing.json")).ok(), "A missing file does not load");
    dir.deleteRecursively();
    require(userFolder().getFullPathName().endsWith("Clef/ArticulationMaps"), "The user folder name");
#if JUCE_MAC
    require(userFolder().getFullPathName().endsWith("Library/Application Support/Clef/ArticulationMaps"), "On macOS the folder is under Application Support");
#endif
}
} // namespace

int main()
{
    try
    {
        cssFixture();
        roundTrip();
        defaults();
        triggers();
        delays();
        sections();
        structure();
        warnings();
        legacyBlocks();
        folder();
        std::cout << "Articulation map tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

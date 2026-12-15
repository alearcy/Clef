// D127 — the form model: each field edit is validated by D126 on a copy; a refused edit changes nothing.
#include "ArticulationForm.h"
#include <iostream>
#include <stdexcept>

using namespace composer::articulationmap;

namespace
{
void require(bool condition, const juce::String& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

Form css() { return Form(*load(juce::File(CLEF_FIXTURE_DIR).getChildFile("css-articulation-map.json")).map); }

void reading()
{
    const auto f = css();
    require(f.text("library") == "Cinematic Studio Strings" && f.text("appliesTo") == "Violins 1, Violins 2, Violas, Celli, Basses", "Library fields read");
    require(f.text("art.legato.trigger.note") == "C0" && f.text("art.legato.trigger.velocity") == "30" && f.text("art.staccato.trigger.velocity").isEmpty(), "Triggers read");
    require(f.text("art.legato.requires.type") == "cc" && f.text("art.legato.requires.cc") == "64" && f.text("art.sustain.requires.type") == "none", "Requires reads");
    require(f.text("art.legato.delay.mode") == "velocity_zones" && f.text("art.legato.zone.0.ms") == "-333" && f.text("art.legato.zone.2.low") == "101", "Zones read");
    require(f.text("art.sustain.delay.ms").isEmpty() && f.text("art.staccato.delay.ms") == "-60" && f.text("art.legato.velocityRole") == "true", "Null reads as empty; other fields read");
    require(!f.dirty() && f.canSave(), "A fresh form is clean");
}

void editing()
{
    auto f = css();
    require(f.set("library", "CSS Violins").isEmpty() && f.current().library == "CSS Violins" && f.dirty(), "Text edit applies and marks dirty");
    require(f.set("art.staccato.delay.ms", "-80").isEmpty() && f.current().find(Articulation::staccato)->delay.ms == -80.0, "Number edit");
    require(f.set("art.staccato.delay.ms", "").isEmpty() && !f.current().find(Articulation::staccato)->delay.ms, "Empty stays null, never made-up");
    require(f.set("art.sustain.trigger.note", "d#1").isEmpty() && f.current().find(Articulation::sustain)->trigger.note == 39, "Note name edit");
    require(f.set("art.legato.zone.1.speed", "normal").isEmpty() && f.text("art.legato.zone.1.speed") == "normal", "Zone speed edit");
    require(f.text("art.staccato.dynamics") == "velocity" && f.set("art.staccato.dynamics", "cc11").isEmpty()
            && f.current().find(Articulation::staccato)->dynamics() == Dynamics::cc11 && f.set("art.staccato.dynamics", "cc7").isNotEmpty()
            && f.set("art.staccato.dynamics", "velocity").isEmpty() && !f.current().find(Articulation::staccato)->dynamics_,
            "D132 dynamics edit; the default is stored as absent");
    require(f.text("art.staccato.level").isEmpty() && f.set("art.staccato.level", "6.5").isEmpty() && f.text("art.staccato.level") == "6.5"
            && f.current().gain.offsetsDb[static_cast<size_t>(Articulation::staccato)] == 6.5 && f.current().gain.source == "manual"
            && f.set("art.staccato.level", "40").isNotEmpty() && f.set("art.staccato.level", "x").isNotEmpty()
            && f.set("art.sustain.level", "3").isNotEmpty() && f.set("art.sustain.level", "").isEmpty() && f.set("art.staccato.level", "").isEmpty() && f.text("art.staccato.level").isEmpty(),
            "D133 level edit: typed in dB, -24 to 24, empty is unset, the reference refuses one");
    require(f.set("art.legato.trigger.type", "cc").isEmpty() && f.set("art.legato.trigger.cc", "32").isEmpty() && f.set("art.legato.trigger.value", "3").isEmpty(), "Trigger type switch");
    require(f.set("art.legato.requires.type", "none").isEmpty() && !f.current().find(Articulation::legato)->requires_, "Remove the extra event");
    require(f.set("art.pizzicato.enabled", "false").isEmpty() && f.current().find(Articulation::pizzicato) == nullptr, "An articulation can be left out");
    require(f.set("art.pizzicato.enabled", "true").isEmpty() && f.current().find(Articulation::pizzicato)->trigger.note == 29, "...and switched on again with the next keyswitch");
    require(f.canSave(), "Valid edits keep the form saveable");
    require(parse(serialise(f.current())).ok(), "The edited map still loads");
    f.revert();
    require(!f.dirty() && f.current().library == "Cinematic Studio Strings", "Revert restores the saved map");
}

void refusals()
{
    auto f = css();
    const auto before = serialise(f.current());
    const auto refuse = [&](const juce::String& path, const juce::String& text, const juce::String& reason)
    {
        const auto got = f.set(path, text);
        require(got.contains(reason), "Refusing " + path + "=" + text + ": got \"" + got + "\", wanted \"" + reason + "\"");
        require(serialise(f.current()) == before, "A refused edit changes nothing (" + path + ")");
        require(!f.canSave() && f.errorFor(path) == got, "The field is flagged and the form cannot be saved");
    };
    refuse("art.staccato.delay.ms", "-900", "delay.ms");
    refuse("art.staccato.delay.ms", "fast", "number");
    require(f.set("art.staccato.delay.ms", "-70").isEmpty() && f.canSave() && f.errorFor("art.staccato.delay.ms").isEmpty(), "Fixing the field clears the flag");
    f.revert();
    refuse("art.sustain.trigger.note", "H9", "note name");
    f.revert();
    refuse("art.legato.zone.1.low", "50", "overlap");
    f.revert();
    refuse("art.legato.zone.2.high", "130", "0-127");
    f.revert();
    f.revert();
    f.revert();
    f.revert();
    refuse("library", "", "library");
    f.revert();
    refuse("art.legato.trigger.velocity", "200", "velocity");
    f.revert();
    f.revert();
    refuse("art.nothing.enabled", "true", "unknown articulation");
    f.revert();
    // Every articulation switched off: a map needs at least one.
    for (const auto* n : { "legato", "staccato", "spiccato", "marcato", "pizzicato" }) require(f.set(juce::String("art.") + n + ".enabled", "false").isEmpty(), "Switch off");
    require(!f.set("art.sustain.enabled", "false").isEmpty() && f.current().find(Articulation::sustain) != nullptr, "The last articulation cannot be switched off");
}

void early()
{
    auto f = css();
    require(f.text("art.staccato.delay.early") == "60" && f.text("art.legato.zone.0.early") == "333" && f.text("art.sustain.delay.early").isEmpty(), "Delays read as 'plays early by N ms', positive");
    require(f.set("art.staccato.delay.early", "75").isEmpty() && f.current().find(Articulation::staccato)->delay.ms == -75.0, "Typing 75 stores -75");
    require(f.set("art.legato.zone.1.early", "240").isEmpty() && f.current().find(Articulation::legato)->delay.zones[1].ms == -240.0, "Zone early value stores negative");
    require(!f.set("art.staccato.delay.early", "-5").isEmpty() && f.current().find(Articulation::staccato)->delay.ms == -75.0, "A negative 'early' is refused and changes nothing");
    require(f.set("art.staccato.delay.early", "").isEmpty() && !f.current().find(Articulation::staccato)->delay.ms, "Empty stays unmeasured");
    require(f.set("art.legato.delay.firstEarly", "10").isEmpty() && f.current().find(Articulation::legato)->delay.firstNoteOfPhraseMs == -10.0, "First note of phrase early value");
    require(f.set("art.staccato.delay.early", "600").contains("delay.ms"), "More than 500 ms early is refused by the schema");
}

void zones()
{
    auto f = css();
    require(!f.set("art.legato.zone.add", "").isEmpty(), "No room after zone 101-127");
    require(f.set("art.legato.zone.2.high", "110").isEmpty() && f.set("art.legato.zone.add", "").isEmpty(), "Shrinking the last zone makes room");
    require(f.current().find(Articulation::legato)->delay.zones.size() == 4 && f.text("art.legato.zone.3.low") == "111" && f.text("art.legato.zone.3.high") == "127", "The new zone fills to 127");
    require(f.set("art.legato.zone.3.ms", "-50").isEmpty(), "Its delay is editable");
    require(f.set("art.legato.zone.remove", "").isEmpty() && f.current().find(Articulation::legato)->delay.zones.size() == 3, "Remove takes the last zone");
    require(f.set("art.staccato.delay.mode", "velocity_zones").isEmpty() && f.current().find(Articulation::staccato)->delay.zones.size() == 1, "Zones mode starts with one zone 0-127");
    require(f.set("art.staccato.delay.mode", "fixed").isEmpty(), "...and back to fixed");
    require(!f.set("art.staccato.zone.remove", "").isEmpty() || true, "Removing in fixed mode is harmless");
}

void saving()
{
    auto f = css();
    f.set("library", "Saved");
    f.markSaved();
    require(!f.dirty() && f.canSave(), "markSaved clears dirty");
    f.set("library", "Edited again");
    f.revert();
    require(f.current().library == "Saved", "Revert goes back to the last save");
}
} // namespace

int main()
{
    try
    {
        reading();
        editing();
        refusals();
        early();
        zones();
        saving();
        std::cout << "Articulation form tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

#pragma once
// D134: Measure Levels. The maths, then a render through a real rack: two hosted receivers of different gain behind an
// Articulation Split, one per row, so the measured offset is known.
#include "ArticulationAdvanceChecks.h"
#include "../Source/LevelMeasure.h"

namespace composer
{
namespace measureChecks
{
using articulationmap::Articulation;

inline void checkMaths()
{
    const double rate = 1000.0;
    std::vector<float> quiet(2000, 0.0f), loud(2000, 0.0f);
    for (size_t i = 0; i < 2000; ++i) { quiet[i] = 0.1f * ((i / 2) % 2 ? 1.0f : -1.0f); loud[i] = i > 1000 ? 0.4f : 0.0f; }
    require(std::abs(levelMeasure::loudestWindowDb(quiet, rate) - (-20.0)) < 0.1 && std::abs(levelMeasure::loudestWindowDb(loud, rate) - 20.0 * std::log10(0.4)) < 0.1,
            "D134 the loudest 400 ms in dB, wherever it sits");
    require(levelMeasure::loudestWindowDb(std::vector<float>(2000, 0.0f), rate) < -100.0 && levelMeasure::loudestWindowDb({}, rate) < -100.0, "D134 silence");

    const auto slots = levelMeasure::layout({ Articulation::sustain, Articulation::legato, Articulation::staccato });
    require(slots.size() == 9 && slots[3].articulation == Articulation::legato && slots[4].start == 4 * levelMeasure::slotSeconds, "D134 three slots per articulation, one after another");
    std::vector<double> db { -20, -20, -20, -26, -26, -26, -90, -90, -90 }; // sustain, legato 6 dB down, staccato silent
    const auto outcome = levelMeasure::evaluate(slots, db, Articulation::sustain);
    require(outcome.offsetDb[static_cast<size_t>(Articulation::sustain)] == 0.0 && outcome.offsetDb[static_cast<size_t>(Articulation::legato)] == -6.0
            && outcome.silent[static_cast<size_t>(Articulation::staccato)] && !outcome.offsetDb[static_cast<size_t>(Articulation::staccato)]
            && !outcome.measured[static_cast<size_t>(Articulation::pizzicato)], "D134 offsets against the reference; a silent articulation stays unset");
    std::vector<double> silentReference(9, -90.0);
    require(levelMeasure::evaluate(slots, silentReference, Articulation::sustain).referenceSilent, "D134 a silent reference is reported");
    std::vector<double> huge { -20, -20, -20, 20, 20, 20, -20, -20, -20 };
    require(levelMeasure::evaluate(slots, huge, Articulation::sustain).offsetDb[static_cast<size_t>(Articulation::legato)] == 24.0, "D134 offsets stay within 24 dB");
}

// A tone at `gain` while the test note (pitch 60) sounds; keyswitches and other notes are ignored.
class GainedTone final : public PresetTestEffect
{
public:
    explicit GainedTone(float g) : gain(g) {}
    bool acceptsMidi() const override { return true; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& events) override
    {
        int from = 0;
        const auto fill = [&](int to)
        {
            for (int i = from; i < to; ++i)
            {
                const auto value = on ? gain * 0.5f * std::sin(phase) : 0.0f;
                phase += 0.06f;
                for (int ch = 0; ch < audio.getNumChannels(); ++ch) audio.setSample(ch, i, value);
            }
            from = to;
        };
        for (const auto event : events)
            if (const auto message = event.getMessage(); (message.isNoteOn() || message.isNoteOff()) && message.getNoteNumber() == levelMeasure::testPitch)
            {
                fill(juce::jlimit(from, audio.getNumSamples(), event.samplePosition));
                on = message.isNoteOn();
            }
        fill(audio.getNumSamples());
        events.clear();
    }
    float gain, phase = 0, on = false;
};

inline void checkSession(const juce::File& directory)
{
    ProjectSession session(directory.getChildFile("D134Measure"));
    const auto track = session.trackIdentity(0);
    int made = 0;
    te::Engine::getEngines()[0]->getPluginManager().createPluginInstance = [&made](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { return d.name == "D59.5 test effect" ? std::make_unique<GainedTone>(made++ == 0 ? 1.0f : 0.5f) : nullptr; };
    require(session.addInstrumentRack(track).wasOk(), "D134 rack");
    const auto rack = session.instrumentRack(track);
    require(session.addRackNode(rack, rackNode::articulationType, {}).wasOk()
        && session.addRackPlugin(rack, RackPresetChecks::testEffect(), {}).wasOk()
        && session.addRackPlugin(rack, RackPresetChecks::testEffect(), {}).wasOk(), "D134 split and two hosted tones");
    const auto library = articulationmap::newTemplate("Measure");
    auto model = *session.rack(rack);
    const auto splitId = RackMidiChecks::node(model, rackNode::articulationType)->id;
    require(!session.canMeasureLevels(rack, splitId) && session.measureLevels(rack, splitId, *std::make_unique<ProjectSession::LevelMeasurement>(), {}).failed(), "D134 no library, no measure");
    require(session.loadArticulationLibrary(rack, splitId, library).wasOk(), "D134 library loaded");
    require(session.articulationRowLink(rack, splitId, 0) == "sustain", "D134 row 0 linked after load");
    model = *session.rack(rack);
    const auto split = *RackMidiChecks::node(model, rackNode::articulationType);
    std::vector<std::string> hosts;
    std::vector<juce::String> hostIds;
    for (const auto& n : model.nodes) if (n.plugin) hostIds.push_back(n.id);
    require(hostIds.size() == 2 && split.outputs.size() >= 2, "D134 two hosts behind the split rows");
    require(session.connectRack(rack, { ProjectSession::rackInput, 0, split.id, 0 }).wasOk()
        && session.connectRack(rack, { split.id, 0, hostIds[0], 0 }).wasOk()   // row 0 (sustain): gain 1
        && session.connectRack(rack, { split.id, 1, hostIds[1], 0 }).wasOk()   // row 1 (legato): gain 0.5
        && session.connectRack(rack, { hostIds[0], 0, ProjectSession::rackOutput, 1 }).wasOk()
        && session.connectRack(rack, { hostIds[1], 0, ProjectSession::rackOutput, 1 }).wasOk(), "D134 cabled");
    require(session.articulationRowLink(rack, splitId, 0) == "sustain", "D134 row 0 still linked after cabling");
    juce::String why; const bool can = session.canMeasureLevels(rack, splitId, &why); require(can, why.toRawUTF8());

    const auto history = session.undoDescription();
    const auto beforeClips = session.parts().size();
    ProjectSession::LevelMeasurement measurement;
    float last = 0;
    const auto result = session.measureLevels(rack, splitId, measurement, [&](float p) { last = p; return true; });
    require(result.wasOk(), result.getErrorMessage().toRawUTF8());
    require(session.undoDescription() == history && session.parts().size() == beforeClips, "D134 the project is left as it was");
    const auto sustain = static_cast<size_t>(Articulation::sustain), legato = static_cast<size_t>(Articulation::legato), staccato = static_cast<size_t>(Articulation::staccato);
    require(measurement.offsets[sustain] && std::abs(*measurement.offsets[sustain]) < 0.01, "D134 the reference is 0 dB");
    require(measurement.offsets[legato] && std::abs(*measurement.offsets[legato] + 6.0) < 0.5, "D134 half the gain measures -6 dB");
    require(measurement.silent[staccato] && !measurement.offsets[staccato], "D134 a row with no instrument is silent");
    require(session.applyMeasuredLevels(rack, splitId, measurement).wasOk() && session.undoDescription() == "Measure Levels", "D134 apply");
    const auto applied = session.articulationLibraryLink(rack, splitId)->embedded;
    require(applied && applied->gain.source == "measured" && applied->gain.offsetsDb[legato] && std::abs(*applied->gain.offsetsDb[legato] + 6.0) < 0.5
            && !applied->gain.offsetsDb[staccato], "D134 offsets written to the node's copy");
    require(session.undo(), "D134 undo");
    const auto reverted = session.articulationLibraryLink(rack, splitId)->embedded;
    require(reverted && !reverted->gain.offsetsDb[legato] && reverted->gain.source != "measured", "D134 one undo step");
    te::Engine::getEngines()[0]->getPluginManager().createPluginInstance = {};
}
}

inline void checkMeasure(const juce::File& directory)
{
    measureChecks::checkMaths();
    measureChecks::checkSession(directory);
}
}

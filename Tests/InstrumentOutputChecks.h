#pragma once
#include "MultiOutputInstrument.h"
#include "OutputChannels.h"
#include "OutputLayout.h"
// D150: instrument output channels. The synthetic instrument plays a different tone on each output. Included after FreezePlaybackChecks.h,
// whose render helpers (renderBuffer, residualDb, freezeEdit) it reuses.

namespace
{
using composer::MultiOutputInstrument;
// Four outputs (stereo, stereo, mono, stereo); the small one has the first two only, as another instrument would.
std::unique_ptr<MultiOutputInstrument> outputsInstrument(bool small = false)
{
    if (small) return std::make_unique<MultiOutputInstrument>("D150 small", 0xD151, std::vector<MultiOutputInstrument::Output> { { "Main" }, { "Close" } });
    return std::make_unique<MultiOutputInstrument>("D150 outputs", 0xD150, std::vector<MultiOutputInstrument::Output> { { "Main" }, { "Close" }, { "Ribbon", true }, { "Hall" } });
}

// An insert that delays by 480 samples and says so, so an output channel has latency of its own to compensate.
struct DelayingEffect : composer::HeldNoteInstrument
{
    DelayingEffect() : HeldNoteInstrument(true) { setLatencySamples(480); }
    bool acceptsMidi() const override { return false; }
    void fillInPluginDescription(juce::PluginDescription& d) const override
    {
        HeldNoteInstrument::fillInPluginDescription(d);
        d.name = getName(); d.isInstrument = false; d.numInputChannels = 2; d.fileOrIdentifier = "/test/D150-delay.vst3"; d.uniqueId = d.deprecatedUid = 0xD152;
    }
    const juce::String getName() const override { return "D150 delay"; }
    void prepareToPlay(double, int) override { held.setSize(2, 480); held.clear(); at = 0; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        for (int i = 0; i < audio.getNumSamples(); ++i, at = (at + 1) % 480)
            for (int c = 0; c < std::min(2, audio.getNumChannels()); ++c)
            {
                const auto in = audio.getSample(c, i);
                audio.setSample(c, i, held.getSample(c, at));
                held.setSample(c, at, in);
            }
    }
    juce::AudioBuffer<float> held;
    int at = 0;
};

// The level of harmonic h of A3 (220 Hz) in one channel, over the steady half of the note.
double harmonicDb(const juce::AudioBuffer<float>& audio, int channel, int h, double rate)
{
    const int from = static_cast<int>(rate * 0.25), count = static_cast<int>(rate * 0.5); // 110 cycles of 220 Hz
    double re = 0, im = 0;
    for (int i = 0; i < count; ++i)
    {
        const auto angle = juce::MathConstants<double>::twoPi * 220.0 * h * i / rate;
        re += audio.getSample(channel, from + i) * std::cos(angle);
        im += audio.getSample(channel, from + i) * std::sin(angle);
    }
    return 20.0 * std::log10(std::max(1e-10, 2.0 * std::sqrt(re * re + im * im) / count));
}
// The harmonics heard in one channel: "3" is plugin channel 3 alone.
juce::String heardOutputs(const juce::AudioBuffer<float>& audio, int channel, double rate)
{
    juce::String heard;
    for (int h = 1; h <= 7; ++h) if (harmonicDb(audio, channel, h, rate) > -60.0) heard << h;
    return heard;
}
}

void checkInstrumentOutputs()
{
    using Session = composer::ProjectSession;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D150-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const auto device = engine.getDeviceManager().getSampleRate();
    const double rate = device > 0 ? device : 48000.0;
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.uniqueId == 0xD152) return std::make_unique<DelayingEffect>();
        return outputsInstrument(d.uniqueId == 0xD151);
    };
    juce::PluginDescription full, small, delay;
    outputsInstrument()->fillInPluginDescription(full);
    outputsInstrument(true)->fillInPluginDescription(small);
    DelayingEffect().fillInPluginDescription(delay);

    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D150 a clean track");
    auto track = session.trackIdentity(0);
    check(session.instrumentOutputs(track).refusal == "Load an instrument first.", "D150 no instrument, no outputs");
    check(session.selectTrack(0) && session.loadInstrument(full).wasOk(), "D150 load");
    const auto beats = freezeEdit().tempoSequence.toBeats(te::TimePosition::fromSeconds(1.0)).inBeats();
    std::vector<juce::ValueTree> added;
    check(session.addParts({ { 0, 0, beats } }).wasOk() && session.selectPart(partsOn(session, 0).front())
          && session.addNotes({ { 0, beats, 57, 100 } }, added).wasOk(), "D150 A3 for a second");

    const double seconds = 1.2;
    const auto upTo = static_cast<int>(rate * seconds);
    const auto play = [&]
    {
        freezeEdit().getTransport().freePlaybackContext(); // a project just opened has its own graph, at the device's block size
        return renderBuffer(freezeEdit(), rate, 512, seconds);
    };
    const auto expect = [&](const juce::String& left, const juce::String& right, const juce::String& what)
    {
        MultiOutputInstrument::blocks = 0;
        const auto audio = play();
        const auto l = heardOutputs(audio, 0, rate), r = heardOutputs(audio, 1, rate);
        check(l == left && r == right, ("D150 " + what + ": heard " + l + " / " + r + ", wanted " + left + " / " + right).toRawUTF8());
        return audio;
    };
    const auto nullsWith = [&](const juce::AudioBuffer<float>& reference, const juce::String& what, int from = 0)
    {
        const auto db = residualDb(reference, play(), from, upTo);
        check(db < -90.0, ("D150 " + what + ": residual " + juce::String(db, 1) + " dB").toRawUTF8());
    };
    // Tracktion deletes an unloaded instance from the message loop, a little later.
    const auto alive = [](int wanted)
    {
        for (int i = 0; i < 200 && MultiOutputInstrument::instances != wanted; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
        return MultiOutputInstrument::instances == wanted;
    };
    const auto channel = [&](const juce::String& name)
    {
        for (const auto& c : session.outputChannels(track)) if (session.trackName(c) == name) return c;
        return juce::ValueTree();
    };
    const auto names = [&]
    {
        juce::StringArray all;
        for (auto* t : composer::channelTracks(freezeEdit())) if (session.role(t->state) != composer::trackRole::Role::master) all.add(t->getName());
        return all.joinIntoString(",");
    };

    const auto mute = [&](const juce::ValueTree& t) { return session.setTrackState({ t }, false, !session.trackMuted(t)); };
    const auto solo = [&](const juce::ValueTree& t) { return session.setTrackState({ t }, true, !session.trackSoloed(t)); };

    // The list, before any channel exists.
    expect("1", "2", "only the main output is heard");
    const auto bare = names();
    auto list = session.instrumentOutputs(track);
    check(list.refusal.isEmpty() && list.groups.size() == 1 && list.groups[0].outputs.size() == 4, ("D150 four outputs listed: " + list.refusal).toRawUTF8());
    const auto& outputs = list.groups[0].outputs;
    check(outputs[0].locked && outputs[0].on && !outputs[1].on && outputs[2].channels == 1 && outputs[3].name.contains("Hall"), "D150 the main output is locked, the ribbon is mono, the names are the plugin's");
    const Session::OutputChoice close { list.groups[0].node, 1 }, ribbon { list.groups[0].node, 2 }, hall { list.groups[0].node, 3 };

    // Two channels: one step, an automatic rack, each output once and exactly as the instrument plays it.
    check(session.setInstrumentOutputs(track, { close, ribbon }).wasOk() && session.undoDescription() == "Instrument outputs", "D150 two channels in one step");
    check(session.outputChannels(track).size() == 2 && session.instrumentRack(track).isNotEmpty(), "D150 the channels and the automatic rack");
    const auto withOutputs = names();
    check(withOutputs.startsWith(session.trackName(track) + ",") && session.trackIdentity(1) == session.outputChannels(track)[0]
          && session.trackIdentity(2) == session.outputChannels(track)[1], ("D150 the channels follow their instrument: " + withOutputs).toRawUTF8());
    const auto closeName = session.trackName(session.outputChannels(track)[0]), ribbonName = session.trackName(session.outputChannels(track)[1]);
    check(closeName.contains("Close") && ribbonName.contains("Ribbon") && session.outputInstrument(channel(closeName)) == track, ("D150 named after the outputs: " + closeName + ", " + ribbonName).toRawUTF8());
    const auto everything = expect("135", "245", "every output once, the mono one on both sides");
    check(MultiOutputInstrument::blocks <= static_cast<int>(std::ceil(rate * seconds / 512.0)) + 2, ("D150 the instrument plays each block once: " + juce::String(MultiOutputInstrument::blocks.load())).toRawUTF8());
    {
        juce::AudioBuffer<float> direct(2, upTo);
        direct.clear();
        const auto step = juce::MathConstants<double>::twoPi * 220.0 / rate;
        double phase = 0;
        for (int i = 0; i < static_cast<int>(rate); ++i, phase += step)
            for (int c = 0; c < 2; ++c)
                direct.setSample(c, i, MultiOutputInstrument::sample(c, phase) + MultiOutputInstrument::sample(c + 2, phase) + MultiOutputInstrument::sample(4, phase));
        const auto db = residualDb(direct, everything, 0, static_cast<int>(rate * 0.99));
        check(db < -90.0, ("D150 the channels null against the outputs themselves: " + juce::String(db, 1) + " dB").toRawUTF8());
    }
    check(session.undo() && names() == bare && session.instrumentRack(track).isEmpty(), "D150 one undo takes the channels and the rack away");
    expect("1", "2", "after undo");
    check(session.redo() && names() == withOutputs, ("D150 redo: " + names()).toRawUTF8());
    nullsWith(everything, "after redo");

    // Mute and solo.
    check(mute(track).wasOk(), "D150 mute the instrument");
    expect("", "", "the instrument's mute silences every output");
    check(mute(track).wasOk() && mute(channel(closeName)).wasOk(), "D150 mute one output");
    expect("15", "25", "one output muted");
    check(mute(channel(closeName)).wasOk() && solo(channel(closeName)).wasOk(), "D150 solo one output");
    expect("3", "4", "one output soloed still receives the notes");
    check(solo(channel(closeName)).wasOk() && solo(track).wasOk(), "D150 solo the instrument");
    expect("135", "245", "the instrument's solo plays every output");
    check(solo(track).wasOk(), "D150 solo off");

    // Removing and adding: the other channels keep their output.
    check(session.removeOutputChannels({ channel(closeName) }).wasOk() && session.undoDescription() == "Remove output channel", "D150 remove a channel");
    expect("15", "25", "a removed channel's output is silent, the next one keeps its own");
    check(session.setInstrumentOutputs(track, { ribbon, hall }).wasOk(), "D150 add the hall");
    expect("156", "257", "the hall added");
    check(session.undo() && session.undo(), "D150 back to two channels");
    nullsWith(everything, "after undoing both");
    check(session.setInstrumentOutputs(track, { close, ribbon }).wasOk() && session.undoDescription() != "Instrument outputs", "D150 no change, no step");

    // They stay with the instrument.
    check(session.moveTracksToFolder({ channel(closeName) }, {}).failed(), "D150 a channel does not move by itself");
    check(session.createFolder("Section", { track }).wasOk(), "D150 the instrument into a folder");
    const auto section = session.trackFolder(track);
    check(section.isNotEmpty() && session.trackFolder(channel(closeName)) == section && session.trackFolder(channel(ribbonName)) == section, "D150 the channels enter it too");
    check(session.undo() && session.trackFolder(channel(closeName)).isEmpty(), "D150 and leave it with undo");
    check(session.addAudioTrack().wasOk() && session.placeTracks({ track }, static_cast<int>(composer::channelTracks(freezeEdit()).size()), {}).wasOk(), "D150 the instrument moves to the end");
    {
        const auto order = names();
        check(order.endsWith(session.trackName(track) + "," + closeName + "," + ribbonName), ("D150 with its channels: " + order).toRawUTF8());
    }
    check(session.undo() && session.undo() && names() == withOutputs, ("D150 back: " + names()).toRawUTF8());

    // Replacing: matched by number; a missing output is silent, named, and recovers.
    check(session.selectTrack(0) && session.loadInstrument(small).wasOk(), "D150 an instrument with two outputs");
    expect("13", "24", "the smaller instrument plays the outputs it has");
    check(session.outputChannels(track).size() == 2 && session.missingOutput(channel(closeName)).isEmpty() && session.missingOutput(channel(ribbonName)) == "No output 3",
          ("D150 the missing output is named: " + session.missingOutput(channel(ribbonName))).toRawUTF8());
    check(session.loadInstrument(full).wasOk() && session.missingOutput(channel(ribbonName)).isEmpty(), "D150 the output returns");
    nullsWith(everything, "after the output returned");
    // Removing the rack, from the slot or from the FX Racks tab, takes the channels with it in one step.
    for (const bool fromSlot : { true, false })
    {
        const auto result = fromSlot ? session.removeInstrument() : session.deleteRack(session.instrumentRack(track));
        check(result.wasOk() && names() == bare && session.outputChannels(track).empty() && session.instrumentRack(track).isEmpty()
              && session.instrumentName() == "None" && session.undoDescription() == "Remove instrument rack", ("D150 the rack goes with its channels: " + names()).toRawUTF8());
        expect("", "", "without the rack");
        check(session.undo() && names() == withOutputs && session.instrumentRack(track).isNotEmpty(), ("D150 one undo brings back the rack and the channels: " + names()).toRawUTF8());
        nullsWith(everything, "after undoing the removal");
        check(session.redo() && names() == bare && session.undo() && names() == withOutputs, "D150 redo and undo the removal");
        nullsWith(everything, "after redoing and undoing the removal");
    }
    {
        const auto rack = session.rack(session.instrumentRack(track));
        juce::StringArray inside;
        for (const auto& n : rack->nodes) if (n.plugin) inside.add(n.id);
        check(session.removeRackNodes(rack->id, inside).wasOk() && session.outputChannels(track).size() == 2 && session.missingOutput(channel(closeName)) == "No output 2",
              "D150 the channels outlive the instrument inside the rack");
    }
    expect("", "", "without an instrument");
    check(session.loadInstrument(full).wasOk() && session.missingOutput(channel(closeName)).isEmpty(), "D150 a new instrument takes the channels");
    nullsWith(everything, "after a new instrument");

    // Bounce and disable.
    {
        Session::BounceSettings bounce;
        const auto plan = session.bouncePlan(bounce, { {}, { track } });
        check(plan.targets.empty() && plan.outputsOf == track && plan.refusal.contains("output channels"), ("D150 bounce is refused: " + plan.refusal).toRawUTF8());
    }
    check(session.setTracksDisabled({ channel(closeName) }, {}, true).failed(), "D150 a channel is not disabled alone");
    check(alive(1) && session.setTracksDisabled({ track }, {}, true).wasOk() && session.trackDisabled(channel(closeName)), "D150 the group is disabled");
    check(alive(0), ("D150 and the instrument unloaded: " + juce::String(MultiOutputInstrument::instances.load()) + " alive").toRawUTF8());
    expect("", "", "disabled");
    check(session.undo() && !session.trackDisabled(channel(closeName)), "D150 enabled again");
    nullsWith(everything, "after enabling");

    // Stems: one per channel, the instrument's with the main output only, their sum the mix.
    const auto stems = [&](const juce::ValueTree& only = {})
    {
        rx::Settings settings;
        settings.mix = true;
        if (only.isValid()) settings.sources.add(only[te::IDs::id].toString());
        else settings.sources.add(track[te::IDs::id].toString());
        if (!only.isValid()) for (const auto& c : session.outputChannels(track)) settings.sources.add(c[te::IDs::id].toString());
        settings.range = rx::RangeKind::project;
        settings.tailSeconds = 0.2;
        settings.sampleRate = rate;
        settings.bitDepth = 32;
        settings.folder = folder.getChildFile("Renders-" + juce::Uuid().toString()).getFullPathName();
        settings.pattern = "$source";
        Session::RenderOutcome outcome;
        const auto plan = session.renderPlan(settings);
        const size_t wanted = only.isValid() ? 2 : 4;
        check(plan.size() == wanted, ("D150 a mix and the stems: " + juce::String(static_cast<int>(plan.size()))).toRawUTF8());
        const auto result = session.render(settings, plan, rx::lameExecutable({}), {}, outcome);
        check(result.wasOk() && outcome.files.size() == wanted, ("D150 stems: " + result.getErrorMessage()).toRawUTF8());
        std::vector<juce::AudioBuffer<float>> audio;
        for (const auto& f : outcome.files) audio.push_back(readAudio(f.file));
        return audio;
    };
    const auto heard = [&](const juce::AudioBuffer<float>& a) { return heardOutputs(a, 0, rate) + "/" + heardOutputs(a, 1, rate); };
    {
        const auto files = stems();
        check(heard(files[0]) == "135/245" && heard(files[1]) == "1/2" && heard(files[2]) == "3/4" && heard(files[3]) == "5/5",
              ("D150 the stems: " + heard(files[0]) + " " + heard(files[1]) + " " + heard(files[2]) + " " + heard(files[3])).toRawUTF8());
        auto sum = files[1];
        for (int s = 2; s < 4; ++s) for (int c = 0; c < 2; ++c) sum.addFrom(c, 0, files[static_cast<size_t>(s)], c, 0, std::min(sum.getNumSamples(), files[static_cast<size_t>(s)].getNumSamples()));
        const auto db = residualDb(files[0], sum, 0, static_cast<int>(rate * 1.1));
        check(db < -90.0, ("D150 the stems sum to the mix: " + juce::String(db, 1) + " dB").toRawUTF8());
        check(mute(track).wasOk(), "D150 mute for the stems");
        const auto muted = stems();
        check(heard(muted[0]) == "/" && heard(muted[1]) == "1/2" && heard(muted[2]) == "3/4", ("D150 chosen stems of a muted instrument: " + heard(muted[0]) + " " + heard(muted[1]) + " " + heard(muted[2])).toRawUTF8());
        check(mute(track).wasOk(), "D150 unmute");
        // A bus fed by one output only: the instrument itself is not heard through it, and still plays for it.
        check(session.routeToNewBus({ channel(closeName) }).wasOk(), "D150 an output into a bus");
        juce::ValueTree bus;
        for (auto* t : composer::channelTracks(freezeEdit())) if (session.role(t->state) == composer::trackRole::Role::bus) bus = t->state;
        const auto files2 = stems(bus);
        check(heard(files2[0]) == "135/245" && heard(files2[1]) == "3/4", ("D150 the stem of that bus: " + heard(files2[0]) + " " + heard(files2[1])).toRawUTF8());
        check(session.undo() && names() == withOutputs, "D150 the bus undone");
    }

    // Freeze: the group in one pass, each channel at its freeze point, one of them with latency of its own.
    check(session.loadEffect(delay, channel(closeName)).wasOk() && session.setTrackGainDb(channel(ribbonName), -6.0).wasOk(), "D150 an insert and a fader");
    session.setFreezeTailSeconds(0.5);
    const auto live = expect("135", "245", "with an insert that has latency");
    // The insert's 480 samples of latency delay the whole live graph; a frozen group has none left.
    juce::AudioBuffer<float> prompt(2, live.getNumSamples());
    prompt.clear();
    for (int c = 0; c < 2; ++c) prompt.copyFrom(c, 0, live, c, 480, live.getNumSamples() - 480);
    const int declick = 64; // a frozen file starts with Tracktion's 40-sample fade, as in D81
    const auto frozenAll = [&] { return session.trackFrozen(track) && session.trackFrozen(channel(closeName)) && session.trackFrozen(channel(ribbonName)); };
    const auto frozenNone = [&] { return !session.trackFrozen(track) && !session.trackFrozen(channel(closeName)) && !session.trackFrozen(channel(ribbonName)); };
    int done = 0;
    const auto frozen = session.freezeTracks({ channel(closeName) }, {}, &done);
    check(frozen.wasOk() && done == 1 && frozenAll() && session.undoDescription() == "Freeze track", ("D150 freeze from a channel: " + frozen.getErrorMessage()).toRawUTF8());
    check(alive(0), "D150 the instrument is unloaded");
    check(session.mediaRoot().getChildFile("Frozen").findChildFiles(juce::File::findFiles, false, "*.wav").size() == 3, "D150 one file per channel, and no mix");
    nullsWith(prompt, "the frozen group", declick);
    check(session.instrumentOutputs(track).refusal == Session::frozenMessage && !session.freezeStale(channel(closeName)), "D150 the outputs are locked while frozen");
    check(session.undo() && frozenNone() && alive(1), "D150 undo thaws the group");
    nullsWith(live, "after undoing the freeze");
    check(session.redo() && frozenAll() && alive(0), "D150 redo freezes it");
    nullsWith(prompt, "after redoing the freeze", declick);
    check(session.freezeTracks({ track }, [](const auto&) { return false; }).failed() && frozenAll(), "D150 a cancelled refreeze keeps the group frozen");
    check(session.freezeTracks({ track }).wasOk() && frozenAll(), "D150 refreeze");
    nullsWith(prompt, "frozen again", declick);

    // Save and reopen, frozen and live.
    const auto document = folder.getChildFile("Outputs.composer");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D150 save and reopen");
    track = session.trackIdentity(0);
    check(session.outputChannels(track).size() == 2 && frozenAll() && alive(0) && !session.isModified(), "D150 the group reopens frozen");
    nullsWith(prompt, "reopened frozen", declick);
    check(session.unfreezeTracks({ channel(ribbonName) }).wasOk() && frozenNone() && alive(1), "D150 unfreeze from a channel");
    nullsWith(live, "unfrozen after reopen");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D150 reopen live");
    track = session.trackIdentity(0);
    nullsWith(live, "reopened live");
    check(session.freezeTracks({ track }).wasOk() && session.save(document).wasOk(), "D150 save frozen");
    session.mediaRoot().getChildFile("Frozen").findChildFiles(juce::File::findFiles, false, "*.wav")[1].deleteFile();
    check(session.open(document).wasOk(), "D150 reopen with one file gone");
    track = session.trackIdentity(0);
    check(frozenNone() && session.takeMissingFreezes().size() == 1, "D150 a missing file thaws the whole group, once");
    nullsWith(live, "thawed for a missing file");

    // A preset of the instrument track is the group; its copy plays its own instrument.
    {
        const auto preset = session.trackPreset(track);
        std::vector<juce::ValueTree> copies;
        check(session.loadTrackPreset(preset, 3, {}, nullptr, &copies).wasOk() && copies.size() == 3, "D150 a track preset holds the group");
        check(session.outputChannels(copies.front()).size() == 2 && session.instrumentRack(copies.front()) != session.instrumentRack(track), "D150 the copy has its own channels and rack");
        check(session.outputChannels(track).size() == 2 && session.missingOutput(copies.back()).isEmpty(), "D150 nothing is shared with the original");
        check(session.undo() && session.outputChannels(track).size() == 2, "D150 undo the copy");
    }

    // Deleting the instrument track deletes its channels, in one step.
    check(session.deleteTracks({ track }).wasOk(), "D150 delete the instrument");
    check(!names().contains(closeName) && !names().contains(ribbonName), ("D150 its channels go: " + names()).toRawUTF8());
    check(session.undo(), "D150 undo the deletion");
    track = session.trackIdentity(0);
    nullsWith(live, "after undoing the deletion");
    std::cout << "D150 instrument outputs passed\n";
}

// The instrument changes its outputs while it is loaded, as Kontakt does from its own window.
void checkChangedOutputs()
{
    using Session = composer::ProjectSession;
    {
        namespace layout = composer::outputLayout;
        const layout::Widths before { 2, 2, 1 }, after { 1, 1, 2, 2 };
        check(layout::movedPin(before, after, 1, 1) == 1 && layout::movedPin(before, after, 2, 2) == 1 && layout::movedPin(before, after, 3, 3) == 2
              && layout::movedPin(before, after, 5, 5) == 3 && layout::movedPin(before, after, 5, 6) == 4, "D150 cables move to the output with the same number");
        check(layout::movedPin(after, before, 5, 1) == -1 && layout::movedPin(before, { 2, 0, 1 }, 3, 3) == -1 && layout::movedPin(before, { 2, 0, 1 }, 5, 5) == 3, "D150 and go with an output that is gone");
    }
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("D150-" + juce::Uuid().toString());
    folder.createDirectory();
    Session session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const auto device = engine.getDeviceManager().getSampleRate();
    const double rate = device > 0 ? device : 48000.0;
    using Outputs = std::vector<MultiOutputInstrument::Output>;
    const Outputs first { { "Main" }, { "Close" }, { "Ribbon", true }, { "KT  Unassigned [1]", true }, { "KT  Unassigned [2]", true } };
    const Outputs second { { "Out 1", true }, { "Out 2", true }, { "Aux" }, { "Out 4", true }, { "Out 5" } };
    static composer::ChangingInstrument* loaded = nullptr;
    const auto make = [first, second] { return std::make_unique<composer::ChangingInstrument>("D150 changing", 0xD156, first, second); };
    engine.getPluginManager().createPluginInstance = [make](const juce::PluginDescription&, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
    { auto instance = make(); loaded = instance.get(); return instance; };
    juce::PluginDescription description;
    make()->fillInPluginDescription(description);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "D150 a clean track");
    auto track = session.trackIdentity(0);
    check(session.selectTrack(0) && session.loadInstrument(description).wasOk(), "D150 load");
    const auto beats = freezeEdit().tempoSequence.toBeats(te::TimePosition::fromSeconds(1.0)).inBeats();
    std::vector<juce::ValueTree> added;
    check(session.addParts({ { 0, 0, beats } }).wasOk() && session.selectPart(partsOn(session, 0).front())
          && session.addNotes({ { 0, beats, 57, 100 } }, added).wasOk(), "D150 A3 for a second");
    const auto expect = [&](const juce::String& wanted, const juce::String& what)
    {
        freezeEdit().getTransport().freePlaybackContext();
        const auto audio = renderBuffer(freezeEdit(), rate, 512, 1.2);
        const auto heard = heardOutputs(audio, 0, rate) + "/" + heardOutputs(audio, 1, rate);
        check(heard == wanted, ("D150 " + what + ": heard " + heard + ", wanted " + wanted).toRawUTF8());
    };
    const auto listed = [&]
    {
        session.readInstrumentOutputs(track);
        juce::StringArray names;
        const auto list = session.instrumentOutputs(track);
        for (const auto& output : list.groups.front().outputs) names.add(output.name + (output.channels == 1 ? " mono" : "") + (output.on ? "*" : ""));
        return names.joinIntoString(",");
    };
    const auto shows = [&](const juce::String& wanted, const juce::String& what)
    { const auto names = listed(); check(names == wanted, ("D150 " + what + ": " + names).toRawUTF8()); };

    // Without a rack: the list and the sound follow; a mono main output is heard on both sides.
    expect("1/2", "the instrument as it loads");
    shows("Main*,Close,Ribbon mono", "outputs the instrument does not use are not offered");
    loaded->configure(1);
    shows("Out 1 mono*,Out 2 mono,Aux,Out 4 mono,Out 5", "the list has the outputs the instrument has now");
    expect("1/1", "a mono main output");
    // The rack made while the main output is mono: it stays centred, whether or not the output after it has a channel.
    {
        const auto mono = session.instrumentOutputs(track).groups.front().node;
        check(session.setInstrumentOutputs(track, { { mono, 4 } }).wasOk(), "D150 the fifth output beside a mono main one");
        expect("16/17", "a mono main output in a new rack");
        check(session.undo() && session.setInstrumentOutputs(track, { { mono, 1 }, { mono, 4 } }).wasOk(), "D150 the second output too");
        expect("126/127", "a mono main output and the output after it, in a new rack");
        check(session.undo() && session.instrumentRack(track).isEmpty(), "D150 back to no rack");
    }
    loaded->configure(0);
    shows("Main*,Close,Ribbon mono", "and has the first ones again");
    expect("1/2", "a stereo main output again");

    // With channels: each keeps the output with its number, whether or not the list is opened.
    const auto node = session.instrumentOutputs(track).groups.front().node;
    check(session.setInstrumentOutputs(track, { { node, 1 }, { node, 2 } }).wasOk(), "D150 two channels");
    expect("135/245", "two channels");
    const auto rackPins = [&]
    {
        juce::StringArray pins;
        const auto rack = session.rack(session.instrumentRack(track));
        for (const auto& n : rack->nodes)
            if (n.plugin) for (const auto& pin : n.outputs) if (!pin.midi) pins.add(pin.name);
        return pins.joinIntoString(",");
    };
    check(rackPins() == "Main,Close,Ribbon", ("D150 the rack has no pins for outputs the instrument does not use: " + rackPins()).toRawUTF8());
    loaded->configure(1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    expect("123/124", "the channels after the instrument changed its outputs");
    shows("Out 1 mono*,Out 2 mono*,Aux*,Out 4 mono,Out 5", "the channels are still ticked");
    check(rackPins() == "Out 1,Out 2,Aux,Out 4,Out 5", ("D150 the rack follows the outputs: " + rackPins()).toRawUTF8());

    // The document keeps the outputs and their cables, and opening it changes nothing.
    const auto document = folder.getChildFile("Changed.composer");
    check(session.save(document).wasOk() && session.open(document).wasOk(), "D150 save and reopen with changed outputs");
    track = session.trackIdentity(0);
    expect("123/124", "reopened with changed outputs");
    check(!session.isModified(), "D150 opening does not change the document");
    shows("Out 1 mono*,Out 2 mono*,Aux*,Out 4 mono,Out 5", "the list after reopening");
    // A channel that was away while the outputs changed comes back on the output with its number.
    check(session.removeOutputChannels({ session.outputChannels(track)[1] }).wasOk(), "D150 remove the third output's channel");
    loaded->configure(0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    expect("13/24", "the first outputs again, without that channel");
    check(session.undo(), "D150 undo the removal");
    expect("135/245", "the channel undo brought back");
    folder.deleteRecursively();
    std::cout << "D150 changed outputs PASS\n";
}

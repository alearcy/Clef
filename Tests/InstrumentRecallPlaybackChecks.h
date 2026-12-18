#pragma once
// F17: muted instruments. A hosted sine instrument that sounds while a note is held (release only through MIDI, as
// with Kontakt) plays a live graph, block by block, while the track's M button is toggled between blocks, as the
// message thread does during playback. Checked: nothing is heard while muted, a note struck after the unmute is
// heard from its first sample, a note muted while held does not ring on after the unmute, and the instrument keeps
// processing while muted (so streamed samples stay warm). Included after FreezePlaybackChecks.h (FreezeSineInstrument,
// freezeEdit, partsOn).

namespace
{
namespace f17
{
std::atomic<int> mutedBlocks { 0 };
std::atomic<bool> trackMuted { false };

// FreezeSineInstrument that also counts the blocks it processed while the test had the track muted.
struct CountingSine : FreezeSineInstrument
{
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if (trackMuted.load()) ++mutedBlocks;
        FreezeSineInstrument::processBlock(audio, midi);
    }
};

// A live (not rendering) graph of the edit, processed block by block; `between` runs on this thread before each
// block with the block's first sample, where the test changes track state as the message thread would.
juce::AudioBuffer<float> play(te::Edit& edit, double rate, int block, double seconds, const std::function<void(int64_t)>& between)
{
    edit.dispatchPendingUpdatesSynchronously();
    te::graph::PlayHead playHead;
    te::graph::PlayHeadState state { playHead };
    te::ProcessState process { state, edit.tempoSequence };
    te::CreateNodeParams params { process };
    params.sampleRate = rate;
    params.blockSize = block;
    te::graph::NodePlayer player;
    player.setNode(te::createNodeForEdit(edit, params), rate, block);
    check(player.getNode() != nullptr, "F17 a live graph");
    playHead.playSyncedToRange({});
    const auto total = static_cast<int>(rate * seconds);
    juce::AudioBuffer<float> result(2, total + block);
    result.clear();
    choc::buffer::ChannelArrayBuffer<float> audio(2, static_cast<choc::buffer::FrameCount>(block));
    te::MidiMessageArray midi;
    for (int64_t position = 0; position < total; position += block)
    {
        between(position);
        audio.clear();
        midi.clear();
        juce::Range<int64_t> range(position, position + block);
        playHead.setReferenceSampleRange(range);
        process.update(rate, range, te::ProcessState::UpdateContinuityFlags::yes);
        player.process({ static_cast<choc::buffer::FrameCount>(block), range, { audio, midi } });
        auto buffer = te::graph::toAudioBuffer(audio.getView());
        for (int c = 0; c < 2; ++c) result.copyFrom(c, static_cast<int>(position), buffer, c, 0, block);
    }
    result.setSize(2, total, true);
    return result;
}

float loudest(const juce::AudioBuffer<float>& a, double rate, double from, double to)
{
    const auto start = static_cast<int>(rate * from), end = std::min(a.getNumSamples(), static_cast<int>(rate * to));
    return end > start ? a.getMagnitude(0, start, end - start) : 0.0f;
}

int firstSound(const juce::AudioBuffer<float>& a, double rate, double from)
{
    for (int i = static_cast<int>(rate * from); i < a.getNumSamples(); ++i)
        if (std::abs(a.getSample(0, i)) > 1.0e-4f) return i;
    return -1;
}
}
}

void checkInstrumentRecallPlayback()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("F17Recall-" + juce::Uuid().toString());
    folder.createDirectory();
    composer::ProjectSession session(folder.getChildFile("Settings"));
    auto& engine = *te::Engine::getEngines()[0];
    const double rate = 48000;
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<f17::CountingSine>(); };
    juce::PluginDescription synth;
    f17::CountingSine().fillInPluginDescription(synth);
    const auto track = session.trackIdentity(0);
    for (const auto& p : partsOn(session, 0)) check(session.deleteParts({ p }).wasOk(), "F17 a clean track");
    check(session.selectTrack(0) && session.loadInstrument(synth).wasOk(), "F17 a sine instrument");
    const auto beats = [&](double seconds) { return freezeEdit().tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    check(session.addParts({ { 0, 0, beats(3.0) } }).wasOk(), "F17 a MIDI part over three seconds");
    // A: 0.2–0.8 s, muted while held (mute 0.5 s, unmute 1.0 s). B: 1.1–1.3 s, struck and released while muted.
    // C: 2.0–2.5 s, struck after the unmute at 1.5 s.
    std::vector<juce::ValueTree> added;
    check(session.selectPart(partsOn(session, 0).front())
          && session.addNotes({ { beats(0.2), beats(0.8) - beats(0.2), 69, 100 }, { beats(1.1), beats(1.3) - beats(1.1), 72, 100 },
                                { beats(2.0), beats(2.5) - beats(2.0), 76, 100 } }, added).wasOk(), "F17 three notes");
    const auto mute = [&](bool on)
    {
        check(session.setTrackState({ track }, false, on).wasOk(), "F17 toggle the M button");
        f17::trackMuted = on;
    };
    for (const int block : { 64, 256, 512 })
    {
        const auto label = " (block " + juce::String(block) + ")";
        f17::mutedBlocks = 0;
        const auto at = [&](double seconds) { return static_cast<int64_t>(rate * seconds) / block * block; };
        const auto audio = f17::play(freezeEdit(), rate, block, 3.0, [&](int64_t position)
        {
            if (position == at(0.5)) mute(true);
            if (position == at(1.0)) mute(false);
            if (position == at(1.05)) mute(true);
            if (position == at(1.5)) mute(false);
        });
        const auto heard = [&](double from, double to) { return f17::loudest(audio, rate, from, to); };
        check(heard(0.25, 0.45) > 0.2f, ("F17 note A sounds before the mute" + label).toRawUTF8());
        check(heard(0.5 + 0.01, 0.99) < 1.0e-4f, ("F17 nothing while muted" + label + " " + juce::String(heard(0.51, 0.99))).toRawUTF8());
        check(heard(1.0 + 0.01, 1.04) < 1.0e-4f,
              ("F17 note A, released while muted, does not ring on after the unmute" + label + " " + juce::String(heard(1.01, 1.04))).toRawUTF8());
        check(heard(1.06, 1.49) < 1.0e-4f, ("F17 note B, struck while muted, is not heard" + label).toRawUTF8());
        check(heard(1.51, 1.99) < 1.0e-4f, ("F17 nothing rings on after the second unmute" + label + " " + juce::String(heard(1.51, 1.99))).toRawUTF8());
        const auto onset = f17::firstSound(audio, rate, 1.9);
        const auto expected = static_cast<int>(std::llround(freezeEdit().tempoSequence.toTime(te::BeatPosition::fromBeats(beats(2.0))).inSeconds() * rate));
        check(std::abs(onset - expected) <= 1, ("F17 note C, struck after the unmute, sounds from its first sample" + label + " onset "
                                                + juce::String(onset) + " expected " + juce::String(expected)).toRawUTF8());
        check(heard(2.6, 3.0) < 1.0e-4f, ("F17 note C ends" + label).toRawUTF8());
        check(f17::mutedBlocks.load() > 0, ("F17 the instrument keeps processing while muted" + label).toRawUTF8());
        std::cout << "F17 mute while playing PASS" << label << ", blocks processed while muted " << f17::mutedBlocks.load() << "\n";
    }

    // Render with the instrument unavailable: the mix and its stem say what they were rendered without, a muted
    // track's missing plugin does not concern the mix, and the plugin's saved state survives a save without it.
    const auto renderWarnings = [&](const juce::String& source, const juce::String& name)
    {
        rx::Settings settings;
        settings.mix = source.isEmpty();
        if (source.isNotEmpty()) settings.sources = { source };
        settings.range = rx::RangeKind::project;
        settings.sampleRate = rate;
        settings.bitDepth = 32;
        settings.folder = folder.getChildFile("Renders").getFullPathName();
        settings.pattern = name;
        composer::ProjectSession::RenderOutcome outcome;
        const auto result = session.render(settings, session.renderPlan(settings), rx::lameExecutable({}), {}, outcome);
        check(result.wasOk() && outcome.files.size() == 1, ("F17 a render: " + result.getErrorMessage()).toRawUTF8());
        return outcome.warnings;
    };
    check(renderWarnings({}, "loaded").isEmpty(), "F17 a complete mix has no warning");
    auto* instance = dynamic_cast<f17::CountingSine*>(dynamic_cast<te::ExternalPlugin*>(te::getAudioTracks(freezeEdit())[0]->pluginList[0])->getAudioPluginInstance());
    check(instance != nullptr, "F17 the instrument instance");
    instance->gain->setValueNotifyingHost(0.37f);
    session.synchronisePluginState();
    const auto project = folder.getChildFile("Recall.composer");
    check(session.save(project).wasOk(), "F17 save with the instrument");
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String& error)
        -> std::unique_ptr<juce::AudioPluginInstance> { error = "not installed"; return {}; };
    check(session.open(project).wasOk(), "F17 reopen without the instrument");
    const auto trackName = te::getAudioTracks(freezeEdit())[0]->getName();
    auto warnings = renderWarnings({}, "missing");
    check(!warnings.isEmpty() && warnings[0].startsWith("Rendered without " + trackName + ": D08 test instrument (not loaded)"),
          ("F17 the mix names the missing instrument: " + warnings.joinIntoString(" | ")).toRawUTF8());
    const auto id = te::getAudioTracks(freezeEdit())[0]->itemID.toString();
    warnings = renderWarnings(id, "missing-stem");
    check(!warnings.isEmpty() && warnings[0].contains("D08 test instrument"), ("F17 so does its stem: " + warnings.joinIntoString(" | ")).toRawUTF8());
    check(session.setTrackState({ session.trackIdentity(0) }, false, true).wasOk(), "F17 mute the track");
    check(!renderWarnings({}, "muted").joinIntoString(" ").contains("D08"), "F17 a muted track's missing plugin does not concern the mix");
    check(session.setTrackState({ session.trackIdentity(0) }, false, false).wasOk(), "F17 unmute the track");
    check(session.save(project).wasOk(), "F17 save without the instrument");
    engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription&, double, int, juce::String&)
        -> std::unique_ptr<juce::AudioPluginInstance> { return std::make_unique<f17::CountingSine>(); };
    check(session.open(project).wasOk(), "F17 reopen with the instrument installed again");
    instance = dynamic_cast<f17::CountingSine*>(dynamic_cast<te::ExternalPlugin*>(te::getAudioTracks(freezeEdit())[0]->pluginList[0])->getAudioPluginInstance());
    check(instance != nullptr && std::abs(instance->gain->get() - 0.37f) < 0.001f, "F17 the saved state survived a save without the plugin");
    check(renderWarnings({}, "restored").isEmpty(), "F17 complete again");
    // Quarantined: held out on purpose, still named.
    const auto plugin = session.instrumentPluginIdentifier(session.trackIdentity(0));
    check(session.quarantinePlugin(plugin).wasOk(), "F17 quarantine the instrument");
    warnings = renderWarnings({}, "quarantined");
    check(!warnings.isEmpty() && warnings[0].contains("D08 test instrument (quarantined)"), ("F17 a quarantined instrument is named: " + warnings.joinIntoString(" | ")).toRawUTF8());
    check(session.releaseQuarantinedPlugin(plugin).wasOk(), "F17 release it");
    std::cout << "F17 render with unavailable plugins PASS\n";
    folder.deleteRecursively();
}

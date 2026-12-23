#pragma once
// What an offline render, a bounce or a freeze must share with playback although no transport moves and nothing
// waits in real time: D141 the IR Loader holds its whole response at the first block, D59.4 an automated morph moves
// its macros. Included after RenderPlaybackChecks.h (readAudio) and the tone, import and part helpers.
#include "BuiltinIrLoaderPlugin.h"
#include "RackModulatorNodes.h"

namespace
{
juce::File writeFloatWave(const juce::File& file, double rate, const juce::AudioBuffer<float>& audio)
{
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions().withSampleRate(rate)
        .withNumChannels(audio.getNumChannels()).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    check(writer != nullptr && writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()), "Offline effects: a fixture wave");
    return file;
}

// `side`: the input the impulse enters, 0 left or 1 right (each feeds its own engine in true stereo).
void checkOfflineConvolution(const juce::File& folder, int channels, int side)
{
    constexpr double rate = 48000;
    constexpr int impulseAt = 12000, length = 96000;
    const auto label = "D141 " + juce::String(channels) + " channels, input " + juce::String(side) + ": ";
    const auto expect = [&](bool ok, const juce::String& what) { check(ok, (label + what).toRawUTF8()); };
    juce::Random random(7);
    juce::AudioBuffer<float> response(channels, length), source(2, 144000);
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < length; ++i) response.setSample(ch, i, (random.nextFloat() - 0.5f) * std::exp(-2.0f * static_cast<float>(i) / length));
    source.clear();
    if (channels == 4) source.setSample(side, impulseAt, 0.5f);
    else for (int ch = 0; ch < 2; ++ch) source.setSample(ch, impulseAt, 0.5f);

    composer::ProjectSession session(folder.getChildFile("ConvolutionSettings" + juce::String(channels) + juce::String(side)));
    check(session.addAudioTrack().wasOk(), "D141 an audio track");
    const auto track = session.selectedTrackIdentity();
    check(session.importAudio({ writeFloatWave(folder.getChildFile("impulse.wav"), rate, source) }, track, 0).wasOk(), "D141 import");
    finishImport(session);
    for (const auto& d : composer::builtinFx::descriptions())
        if (d.name == "Clef IR Loader") check(session.loadEffect(d, track).wasOk(), "D141 the effect");
    auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
    auto* ir = dynamic_cast<composer::builtinFx::IrLoaderPlugin*>(edit.getPluginCache().getPluginFor(session.effectPluginState(0, track)).get());
    check(ir != nullptr, "D141 the plugin");
    ir->pMix->setParameter(1.0f, juce::sendNotificationSync);
    check(ir->loadFile(writeFloatWave(folder.getChildFile("response" + juce::String(channels) + ".wav"), rate, response)).wasOk(), "D141 load the response");

    rx::Settings s;
    s.mix = true;
    s.tailSeconds = 2.0;
    s.sampleRate = rate;
    s.bitDepth = 32;
    s.folder = folder.getChildFile("Convolution" + juce::String(channels) + juce::String(side)).getFullPathName();
    // The first pass follows the load at once, the second re-initialises a warm plugin, the third follows a Length move.
    for (int pass = 0; pass < 3; ++pass)
    {
        s.pattern = "pass " + juce::String(pass);
        const int kept = pass == 2 ? length / 2 : length;
        if (pass == 2) ir->pLength->setParameter(1.0f, juce::sendNotificationSync);
        composer::ProjectSession::RenderOutcome outcome;
        const auto result = session.render(s, session.renderPlan(s), {}, {}, outcome);
        expect(result.wasOk() && outcome.files.size() == 1, "render " + result.getErrorMessage());
        const auto audio = readAudio(outcome.files[0].file);
        expect(audio.getNumSamples() >= impulseAt + length, "the file holds the whole tail");
        const int heard = kept - 480; // the cut fades over 10 ms
        for (int ch = 0; ch < 2; ++ch)
        {
            // The output is the response times one gain (the plugin normalises it): fit the gain, then read the residual.
            const auto wanted = [&](int i) { return static_cast<double>(response.getSample(channels == 4 ? side * 2 + ch : ch, i)); };
            double cross = 0, power = 0;
            for (int i = 0; i < heard; ++i) { cross += wanted(i) * audio.getSample(ch, impulseAt + i); power += wanted(i) * wanted(i); }
            const double gain = cross / power;
            // In windows of 0.1 s, so a missing stretch cannot hide in the rest of the tail.
            double worst = 0;
            for (int from = 0; from + 4800 <= heard; from += 4800)
            {
                double error = 0, level = 0;
                for (int i = from; i < from + 4800; ++i)
                {
                    const auto w = gain * wanted(i);
                    error += std::pow(audio.getSample(ch, impulseAt + i) - w, 2.0);
                    level += w * w;
                }
                worst = std::max(worst, error / std::max(level, 1.0e-30));
            }
            expect(gain > 1.0e-4 && worst < 1.0e-6, "pass " + juce::String(pass) + " channel " + juce::String(ch) + " plays the whole response (worst window "
                   + juce::String(10.0 * std::log10(worst + 1.0e-30), 1) + " dB, gain " + juce::String(gain, 5) + ")");
        }
    }
    std::cout << label << "offline convolution PASS\n";
}

void checkOfflineMorph(const juce::File& folder)
{
    using Session = composer::ProjectSession;
    constexpr double rate = 48000;
    Session session(folder.getChildFile("MorphSettings"));
    check(session.addAudioTrack().wasOk(), "D59.4 an audio track");
    const auto track = session.selectedTrackIdentity();
    check(session.importAudio({ writeToneWave(folder.getChildFile("morph.wav"), rate, 4.0, 440, 0.25f) }, track, 0).wasOk(), "D59.4 import");
    finishImport(session);
    check(session.addRack(track).wasOk(), "D59.4 a rack");
    const auto id = session.racks(track).front().id;
    // Rack In -> knob gain -> toggle gain -> powered gain -> Rack Out.
    juce::StringArray nodes;
    juce::String previous = Session::rackInput;
    for (int i = 0; i < 3; ++i)
    {
        const auto before = session.rack(id)->nodes.size();
        check(session.addRackNode(id, composer::rackNode::gainType, { 0.2f + 0.2f * static_cast<float>(i), 0.4f }).wasOk(), "D59.4 a gain");
        nodes.add(session.rack(id)->nodes[before - 1].id);
        check(session.connectRack(id, { previous, i == 0 ? 1 : 0, nodes[i], 0, false }).wasOk(), "D59.4 a cable");
        previous = nodes[i];
    }
    check(session.connectRack(id, { previous, 0, Session::rackOutput, 1, false }).wasOk(), "D59.4 the last cable");
    const auto macros = session.macros(id);
    const auto knob = macros[0].id, toggle = macros[1].id, power = macros[2].id;
    auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
    const auto plugin = [&](const juce::String& node) {
        for (auto type : edit.getRackList().getTypes())
            for (auto* p : type->getPlugins()) if (p->itemID.toString() == node) return p;
        return static_cast<te::Plugin*>(nullptr);
    };
    plugin(nodes[2])->getAutomatableParameterByID("gain")->setParameter(-12.0f, juce::sendNotificationSync);
    check(session.setMacroKind(id, toggle, Session::MacroKind::toggle).wasOk() && session.setMacroKind(id, power, Session::MacroKind::toggle).wasOk()
          && session.mapMacro(id, knob, nodes[0], "gain").wasOk() && session.mapMacro(id, toggle, nodes[1], "gain").wasOk()
          && session.mapMacro(id, power, nodes[2], Session::nodePower).wasOk(), "D59.4 mappings");
    // A gain is silent at -60 dB, so the toggle runs from -30 to +24 dB.
    auto mapping = session.macro(id, toggle)->mappings.front();
    mapping.at0 = 30.0 / 84.0;
    check(session.setMacroMapping(id, toggle, 0, mapping).wasOk(), "D59.4 the toggle's range");
    const auto set = [&](double k, double t, double p) {
        check(session.setMacroValue(id, knob, k).wasOk() && session.setMacroValue(id, toggle, t).wasOk() && session.setMacroValue(id, power, p).wasOk(), "D59.4 macros");
    };
    // The gain runs from -60 to +24 dB. A: -18, +24, -12 dB on. B: 0, -30 dB, off.
    set(0.5, 1.0, 1.0);
    check(session.storeSnapshot(id, false).wasOk(), "D59.4 store A");
    set(60.0 / 84.0, 0.0, 0.0);
    check(session.storeSnapshot(id, true).wasOk() && session.setMorph(id, 1.0).wasOk() && session.setMorph(id, 0.0).wasOk(), "D59.4 store B, back to A");
    te::AutomatableParameter::Ptr morph;
    for (auto type : edit.getRackList().getTypes())
        for (auto* p : type->getPlugins()) if (auto* node = dynamic_cast<composer::rackNode::MorphNode*>(p)) morph = node->morph;
    check(morph != nullptr, "D59.4 the morph");
    morph->getCurve().addPoint(te::TimePosition(), 0.0f, 0.0f, nullptr);
    morph->getCurve().addPoint(te::TimePosition::fromSeconds(4.0), 1.0f, 0.0f, nullptr);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(120);

    rx::Settings s;
    s.mix = true;
    s.tailSeconds = 0;
    s.sampleRate = rate;
    s.bitDepth = 32;
    s.folder = folder.getChildFile("Morph").getFullPathName();
    const auto racksNow = [&] { return edit.state.getChildWithName(te::IDs::RACKS).toXmlString(); };
    const auto levels = [&](const juce::String& name, double from, juce::StringArray& warnings) {
        s.pattern = name;
        Session::RenderOutcome outcome;
        const auto result = session.render(s, session.renderPlan(s), {}, {}, outcome);
        check(result.wasOk() && outcome.files.size() == 1, ("D59.4 render " + name + ": " + result.getErrorMessage()).toRawUTF8());
        warnings = outcome.warnings;
        return [audio = readAudio(outcome.files[0].file), from](double seconds) {
            return juce::Decibels::gainToDecibels(audio.getRMSLevel(0, static_cast<int>((seconds - from) * rate) - 2400, 4800), -200.0f);
        };
    };
    const auto near = [](const juce::String& name, float level, double wanted) {
        check(std::abs(level - wanted) < 0.3, ("D59.4 " + name + ": " + juce::String(level, 2) + " dB, expected " + juce::String(wanted, 2)).toRawUTF8());
    };
    const double tone = juce::Decibels::gainToDecibels(0.25 / std::sqrt(2.0));
    const auto expected = [&](double t, bool powered) { return tone - 18.0 + 18.0 * t / 4.0 + (t < 2.0 ? 24.0 : -30.0) + (powered ? -12.0 : 0.0); };

    const auto racksBefore = racksNow();
    const auto undoBefore = session.undoDescription();
    juce::StringArray warnings;
    const auto whole = levels("whole", 0.0, warnings);
    for (const double t : { 0.5, 1.0, 1.8, 2.2, 3.0, 3.8 }) near("whole project at " + juce::String(t, 1) + " s", whole(t), expected(t, true));
    check(warnings.size() == 1 && warnings[0].contains("real time"), "D59.4 a morph that switches a node within the range is reported");
    check(racksNow() == racksBefore && session.undoDescription() == undoBefore, "D59.4 the render leaves the racks and the history as they were");
    check(std::abs(session.macro(id, knob)->value - 0.5) < 1.0e-4 && std::abs(session.macro(id, toggle)->value - 1.0) < 1.0e-4 && plugin(nodes[2])->isEnabled(),
          "D59.4 the macros and the node's power are back where the playhead has them");

    // A range that starts past the switch: the node is off for all of it, with nothing to report.
    const auto beats = [&](double seconds) { return edit.tempoSequence.toBeats(te::TimePosition::fromSeconds(seconds)).inBeats(); };
    check(session.setLocators(composer::locator::Kind::loop, composer::locator::Range { beats(3.0), beats(4.0) }).wasOk(), "D59.4 a range");
    s.range = rx::RangeKind::loop;
    const auto late = levels("late", 3.0, warnings);
    near("late range", late(3.5), expected(3.5, false));
    check(warnings.isEmpty() && racksNow() == racksBefore, "D59.4 nothing switches within the late range");
    s.range = rx::RangeKind::project;

    // A freeze renders the same way.
    check(session.freezeTracks({ track }).wasOk(), "D59.4 freeze");
    const auto frozen = levels("frozen", 0.0, warnings);
    for (const double t : { 1.0, 3.0 }) near("frozen at " + juce::String(t, 1) + " s", frozen(t), expected(t, true));
    std::cout << "D59.4 offline morph PASS\n";
}

}

void checkOfflineEffects()
{
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OfflineEffects-" + juce::Uuid().toString());
    folder.createDirectory();
    checkOfflineConvolution(folder, 2, 0);
    for (const int side : { 0, 1 }) checkOfflineConvolution(folder, 4, side);
    checkOfflineMorph(folder);
    folder.deleteRecursively();
}

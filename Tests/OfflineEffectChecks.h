#pragma once
// What an offline render, a bounce or a freeze must share with playback although no transport moves and nothing
// waits in real time: D141 the IR Loader holds its whole response at the first block, D59.4 an automated morph moves
// its macros. Included after RenderPlaybackChecks.h (readAudio) and the tone, import and part helpers.
#include "BuiltinIrLoaderPlugin.h"
#include "RackModulatorNodes.h"
#include <thread>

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

// The convolution against the sum it stands for, in double precision: every partition size, odd block sizes, both layouts.
void checkConvolver()
{
    juce::Random random(3);
    for (const int channels : { 2, 4 })
        for (const int length : { 1, 40, 64, 65, 1024, 1025, 9000, 30000 })
        {
            juce::AudioBuffer<float> response(channels, length);
            for (int ch = 0; ch < channels; ++ch)
                for (int i = 0; i < length; ++i) response.setSample(ch, i, random.nextFloat() - 0.5f);
            composer::PartitionedConvolver convolver(response);
            for (int pass = 0; pass < 2; ++pass) // the second after reset(): nothing of the first is left
            {
                constexpr int total = 45000;
                juce::AudioBuffer<float> audio(2, total);
                audio.clear();
                std::array<std::vector<double>, 2> wanted { std::vector<double>(total), std::vector<double>(total) };
                for (int n = 0; n < 40; ++n)
                {
                    const int at = random.nextInt(total), side = random.nextInt(2);
                    const float value = random.nextFloat() - 0.5f;
                    audio.addSample(side, at, value);
                    for (int out = 0; out < 2; ++out)
                        if (channels == 4 || out == side)
                            for (int i = 0; i < length && at + i < total; ++i)
                                wanted[static_cast<size_t>(out)][static_cast<size_t>(at + i)] += static_cast<double>(value) * response.getSample(channels == 4 ? side * 2 + out : out, i);
                }
                for (int at = 0; at < total;)
                {
                    const int num = juce::jmin(total - at, 1 + random.nextInt(700));
                    float* io[] { audio.getWritePointer(0, at), audio.getWritePointer(1, at) };
                    convolver.process(io, num);
                    at += num;
                }
                double worst = 0, peak = 0;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < total; ++i)
                    {
                        const auto w = wanted[static_cast<size_t>(ch)][static_cast<size_t>(i)];
                        worst = std::max(worst, std::abs(w - audio.getSample(ch, i)));
                        peak = std::max(peak, std::abs(w));
                    }
                check(worst < peak * 1.0e-5, ("D141 the convolution is exact: " + juce::String(channels) + " channels, " + juce::String(length) + " taps, pass "
                      + juce::String(pass) + ", " + juce::String(20.0 * std::log10(worst / peak + 1.0e-12), 1) + " dB").toRawUTF8());
                convolver.reset();
            }
        }
    // The level and the resampling projects were made with, JUCE's: a 44.1 kHz response at 48 kHz.
    juce::AudioBuffer<float> response(2, 30000);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 30000; ++i) response.setSample(ch, i, (random.nextFloat() - 0.5f) * (ch == 0 ? 1.0f : 0.3f) * std::exp(-static_cast<float>(i) / 9000.0f));
    using C = juce::dsp::Convolution;
    C reference;
    auto copy = response;
    reference.loadImpulseResponse(std::move(copy), 44100.0, C::Stereo::yes, C::Trim::no, C::Normalise::yes);
    reference.prepare({ 48000.0, 512, 2 });
    composer::PartitionedConvolver convolver(composer::builtinFx::IrLoaderPlugin::prepared(response, 44100.0, 48000.0));
    std::vector<double> ours, theirs;
    for (int n = 0; n < 160; ++n)
    {
        juce::AudioBuffer<float> a(2, 512), b(2, 512);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) a.setSample(ch, i, random.nextFloat() - 0.5f);
        b.makeCopyOf(a);
        convolver.process(a.getArrayOfWritePointers(), 512);
        juce::dsp::AudioBlock<float> blockB(b);
        reference.process(juce::dsp::ProcessContextReplacing<float>(blockB));
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 512; ++i) { ours.push_back(a.getSample(ch, i)); theirs.push_back(b.getSample(ch, i)); }
    }
    // JUCE adds the response's energy up in single precision, so its level is a hair off: level and shape apart.
    double cross = 0, power = 0, worst = 0, peak = 0;
    for (size_t i = 0; i < ours.size(); ++i) { cross += ours[i] * theirs[i]; power += theirs[i] * theirs[i]; }
    const double level = cross / power;
    for (size_t i = 0; i < ours.size(); ++i) { worst = std::max(worst, std::abs(ours[i] - level * theirs[i])); peak = std::max(peak, std::abs(theirs[i])); }
    const auto shape = 20.0 * std::log10(worst / peak + 1.0e-12), offset = 20.0 * std::log10(level);
    std::cout << "D141 against JUCE's convolution: level " << offset << " dB, difference " << shape << " dB\n";
    check(peak > 0.01 && std::abs(offset) < 0.001 && shape < -110.0, "D141 the same level and resampling as JUCE's convolution");
    std::cout << "D141 the convolution PASS\n";
}

// Responses that change while a block is processed: each arrives, by a crossfade and without a click.
void checkResponseSwap(const juce::File& folder)
{
    constexpr double rate = 48000;
    composer::ProjectSession session(folder.getChildFile("SwapSettings"));
    check(session.addAudioTrack().wasOk(), "D141 a track for the swap");
    const auto track = session.selectedTrackIdentity();
    for (const auto& d : composer::builtinFx::descriptions())
        if (d.name == "Clef IR Loader") check(session.loadEffect(d, track).wasOk(), "D141 the effect for the swap");
    auto& edit = *te::Engine::getEngines()[0]->getActiveEdits().getEdits()[0];
    const te::Plugin::Ptr plugin = edit.getPluginCache().getPluginFor(session.effectPluginState(0, track));
    auto* ir = dynamic_cast<composer::builtinFx::IrLoaderPlugin*>(plugin.get());
    check(ir != nullptr, "D141 the plugin for the swap");
    ir->pMix->setParameter(1.0f, juce::sendNotificationSync);
    // Two responses that turn a steady 1 into +0.125 and -0.125.
    const auto file = [&](float value)
    {
        juce::AudioBuffer<float> audio(4, 96000);
        audio.clear();
        audio.setSample(0, 0, value);
        audio.setSample(3, 0, value);
        return writeFloatWave(folder.getChildFile(value > 0 ? "plus.wav" : "minus.wav"), rate, audio);
    };
    const auto plus = file(0.5f), minus = file(-0.5f);
    check(ir->loadFile(plus).wasOk(), "D141 the first response");
    ir->baseClassInitialise({ te::TimePosition(), rate, 64 });
    std::atomic<bool> running { true };
    std::atomic<float> now { 0.0f };
    float widest = 0.0f; // the audio thread's until it is joined
    std::thread audio([&]
    {
        juce::AudioBuffer<float> buffer(2, 64);
        float last = 0.125f;
        while (running.load())
        {
            for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 1.0f, 64);
            te::PluginRenderContext context(&buffer, 0, 64, nullptr, 0.0, { te::TimePosition(), te::TimeDuration::fromSeconds(64 / rate) }, true, false, false, false);
            ir->applyToBuffer(context);
            for (int i = 0; i < 64; ++i)
            {
                widest = std::max({ widest, std::abs(buffer.getSample(0, i) - last), std::abs(buffer.getSample(0, i) - buffer.getSample(1, i)) });
                last = buffer.getSample(0, i);
            }
            now.store(last);
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
    });
    juce::StringArray problems;
    for (int n = 0; n < 8; ++n)
    {
        const bool negative = n % 2 == 0;
        // Two loads in a row now and then: only the last one counts.
        if (n % 3 == 2 && ir->loadFile(negative ? plus : minus).failed()) problems.add("load");
        if (ir->loadFile(negative ? minus : plus).failed()) problems.add("load");
        const float wanted = negative ? -0.125f : 0.125f;
        for (int waited = 0; waited < 200 && std::abs(now.load() - wanted) > 1.0e-4f; ++waited) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        if (std::abs(now.load() - wanted) > 1.0e-4f) problems.add("response " + juce::String(n) + " did not arrive: " + juce::String(now.load(), 4));
    }
    running = false;
    audio.join();
    ir->baseClassDeinitialise();
    check(problems.isEmpty(), ("D141 every new response is heard: " + problems.joinIntoString("; ")).toRawUTF8());
    check(widest < 0.25f / 2400.0f * 1.5f, ("D141 a new response fades in without a click: largest step " + juce::String(widest, 6)).toRawUTF8());
    std::cout << "D141 responses changed while playing PASS\n";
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
    checkConvolver();
    checkResponseSwap(folder);
    checkOfflineConvolution(folder, 2, 0);
    for (const int side : { 0, 1 }) checkOfflineConvolution(folder, 4, side);
    checkOfflineMorph(folder);
    folder.deleteRecursively();
}

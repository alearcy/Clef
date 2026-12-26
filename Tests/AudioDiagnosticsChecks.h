#pragma once
// D135: the diagnostics' counts, units, statistics, lifecycle and summaries from injected block timings, driver
// counts that are unknown or go backwards, resets and device changes; the plugins of the block that was late; and the cost
// of timing a block and a plugin.
#include "AudioDiagnostics.h"
#include <thread>

namespace composer
{
struct AudioDiagnosticsChecks
{
    static void run(const juce::File& directory)
    {
        const auto log = directory.getChildFile("AudioDiagnostics.log");
        log.deleteFile();
        AudioDiagnostics d(log);
        const auto push = [](int count, float ms, float budget = 256 * 1000.0f / 48000.0f)
        { for (int i = 0; i < count; ++i) audioDiagnostics::probe.push({ juce::Time::getHighResolutionTicks(), ms, budget }); };
        // Plugins are only addresses to the probe; `gone` has been removed since its block.
        double kontakt, opus, sine, gone;
        const auto placeOf = [&](const void* plugin) -> std::optional<AudioDiagnostics::Place>
        {
            if (plugin == &kontakt) return AudioDiagnostics::Place { "Kontakt 7", "Violins 1" };
            if (plugin == &opus) return AudioDiagnostics::Place { "Opus", "Choir" };
            if (plugin == &sine) return AudioDiagnostics::Place { "SINE Player", "Horns" };
            return std::nullopt;
        };
        const auto pushWith = [](float ms, audioDiagnostics::SlowestPlugins slowest)
        { audioDiagnostics::probe.push({ juce::Time::getHighResolutionTicks(), ms, 256 * 1000.0f / 48000.0f, false, slowest }); };
        AudioDiagnostics::Device evo { "Audient EVO16", 48000, 256, 0 };

        push(50, 1.0f); // before the first update: another session's blocks
        d.update(evo, "Cue 1M1", placeOf);
        auto s = d.snapshot();
        require(s.sinceReason == "opened" && s.blocks == 0 && s.overruns == 0 && s.driverDropouts == 0 && s.events.empty(),
                "D135: the first update opens a session with nothing counted");
        require(std::abs(s.budgetMs - 5.3333) < 1.0e-3, "D135: the budget is the buffer over the rate, in ms");

        push(1000, 1.0f);
        push(10, 3.0f);
        pushWith(2.9f, { { { &opus, 2.8f } } }); // slow for its plugin, but in time
        pushWith(7.1f, { { { &kontakt, 6.2f }, { &opus, 1.4f }, { &sine, 0.9f } } });
        pushWith(6.0f, { { { &sine, 5.9f } } }); // over budget as well, but not the worst
        d.update(evo, "Cue 1M1", placeOf);
        s = d.snapshot();
        std::cout << "D135 blocks " << s.blocks << " overruns " << s.overruns << " median " << s.medianMs << " p99 " << s.p99Ms << " worst " << s.worstMs
                  << " load " << s.load.value_or(-1) << "\n";
        require(s.blocks == 1013 && s.overruns == 2, "D135: blocks and engine overruns counted");
        require(std::abs(s.medianMs - 1.0) <= 0.05 && std::abs(s.p99Ms - 3.0) <= 0.05 && std::abs(s.worstMs - 7.1) < 1.0e-4,
                "D135: median, p99 and worst block time in ms");
        require(s.load && *s.load > 0.18f && *s.load < 0.21f, "D135: the load is the share of the budget used");
        require(s.events.size() == 1 && !s.events[0].driver && std::abs(s.events[0].ms - 7.1) < 1.0e-4 && s.events[0].heaviest.size() == 3
                && s.events[0].heaviest[0].plugin == "Kontakt 7" && s.events[0].heaviest[0].track == "Violins 1"
                && std::abs(s.events[0].heaviest[0].ms - 6.2) < 1.0e-4 && s.events[0].heaviest[2].plugin == "SINE Player",
                "D135: an overrun names the slowest plugins of its own block, with their times in it");
        require(s.problems() == 2, "D135: the readout counts the overruns");

        // The driver reports two dropouts, then a lower count (its counter restarted): never negative.
        d.update(evo, "Cue 1M1", placeOf); // nothing new: the late blocks above are no longer recent
        pushWith(3.0f, { { { &gone, 2.0f }, { &opus, 0.6f }, { &sine, 0.01f } } });
        d.update(evo, "Cue 1M1", placeOf);
        pushWith(1.0f, { { { &kontakt, 0.9f } } });
        evo.xruns = 2; // the notice comes one update after its block
        d.update(evo, "Cue 1M1", placeOf);
        s = d.snapshot();
        require(s.driverDropouts == 2 && s.events.size() == 2 && s.events[0].driver && s.problems() == 4, "D135: driver dropouts counted, newest event first");
        require(std::abs(s.events[0].ms - 3.0) < 1.0e-4 && s.events[0].heaviest.size() == 1 && s.events[0].heaviest[0].plugin == "Opus",
                "D135: a dropout names the slowest block around it, without plugins that are gone or took no time");
        evo.xruns = 1;
        d.update(evo, "Cue 1M1", placeOf);
        require(d.snapshot().driverDropouts == 2 && d.snapshot().events.size() == 2, "D135: a driver counter that restarts keeps the count");
        evo.xruns = 2;
        d.update(evo, "Cue 1M1", placeOf);
        require(d.snapshot().driverDropouts == 3 && d.snapshot().events.size() == 3, "D135: dropouts after the restart add up");

        // A block Tracktion silenced for overload is short but heard as a gap: an overrun.
        audioDiagnostics::probe.push({ juce::Time::getHighResolutionTicks(), 0.01f, 256 * 1000.0f / 48000.0f, true });
        d.update(evo, "Cue 1M1", placeOf);
        require(d.snapshot().overruns == 3 && d.snapshot().events.size() == 4 && !d.snapshot().events[0].driver,
                "D135: a silenced block counts as an engine overrun");

        // A late block without plugins blames none, though a slower one came just before.
        pushWith(9.0f, { { { &kontakt, 8.0f } } });
        d.update(evo, "Cue 1M1", placeOf);
        push(1, 6.0f);
        d.update(evo, "Cue 1M1", placeOf);
        require(d.snapshot().events[0].heaviest.empty() && d.snapshot().events[1].heaviest.size() == 1, "D135: a block late for another reason names no plugin");

        // Five events at most.
        for (int i = 0; i < 6; ++i) { pushWith(6.0f, { { { &kontakt, 5.0f } } }); d.update(evo, "Cue 1M1", placeOf); }
        require(d.snapshot().events.size() == AudioDiagnostics::maxEvents, "D135: the latest five events");

        // Reset: a new session; the old one is summarised once.
        d.reset("reset");
        d.flush();
        s = d.snapshot();
        require(s.sinceReason == "reset" && s.blocks == 0 && s.overruns == 0 && s.driverDropouts == 0 && s.events.empty() && !s.load,
                "D135: Reset starts from zero");
        d.update(evo, "Cue 1M1", placeOf);
        require(d.snapshot().driverDropouts == 0 && d.snapshot().problems() == 0 && d.snapshot().events.empty(),
                "D135: after Reset, the driver's earlier dropouts do not come back");
        auto lines = juce::StringArray::fromLines(log.loadFileAsString().trim());
        std::cout << "D135 summary: " << lines.joinIntoString(" | ") << "\n";
        require(lines.size() == 1 && lines[0].contains("Cue 1M1") && lines[0].contains("Audient EVO16") && lines[0].contains("48000 Hz")
                && lines[0].contains("256 samples") && lines[0].contains("engine overruns 11") && lines[0].contains("driver dropouts 3") && lines[0].contains("heaviest Kontakt 7 on Violins 1"),
                "D135: one summary line per session");

        // A session with no playback leaves no line; a device change ends the session.
        d.update({ "Audient EVO16", 48000, 128, 2 }, "Cue 1M1", placeOf);
        d.flush();
        require(d.snapshot().sinceReason == "device change" && juce::StringArray::fromLines(log.loadFileAsString().trim()).size() == 1,
                "D135: a device change starts a session; an empty one is not logged");

        // A driver without a counter: unknown, never zero; overruns still count.
        AudioDiagnostics::Device builtIn { "Mac mini Speakers", 44100, 512, std::nullopt };
        d.update(builtIn, "Cue 1M1", placeOf);
        push(5, 20.0f, 512 * 1000.0f / 44100.0f);
        d.update(builtIn, "Cue 1M1", placeOf);
        s = d.snapshot();
        require(!s.driverDropouts && s.overruns == 5 && s.problems() == 5, "D135: an unreported driver count stays unknown");
        d.reset("reset");
        d.flush();
        require(juce::StringArray::fromLines(log.loadFileAsString().trim())[1].contains("driver dropouts not reported"),
                "D135: the summary says the driver did not report");

        // A project that opens: its late and silenced blocks and the driver's notices do not count, nor do they come back
        // when it is open; what is late afterwards does.
        evo.xruns = 7;
        d.update(evo, "Cue 2M1", placeOf, true);
        pushWith(9.0f, { { { &kontakt, 8.0f } } });
        audioDiagnostics::probe.push({ juce::Time::getHighResolutionTicks(), 0.01f, 256 * 1000.0f / 48000.0f, true });
        evo.xruns = 8;
        d.update(evo, "Cue 2M1", placeOf, true);
        d.update(evo, "Cue 2M1", placeOf);
        s = d.snapshot();
        require(s.blocks == 0 && s.problems() == 0 && s.driverDropouts == 0 && s.events.empty() && s.worstMs == 0,
                "D135: nothing counts while a project opens");
        pushWith(6.0f, { { { &kontakt, 5.0f } } });
        evo.xruns = 9;
        d.update(evo, "Cue 2M1", placeOf);
        s = d.snapshot();
        require(s.blocks == 1 && s.overruns == 1 && s.driverDropouts == 1 && s.events.size() == 2 && std::abs(s.worstMs - 6.0) < 1.0e-4,
                "D135: an open project counts");
        d.update(evo, "Cue 2M1", placeOf, true);
        s = d.snapshot();
        require(s.blocks == 0 && s.problems() == 0 && s.events.empty() && s.worstMs == 0, "D135: opening another ends the count of the one before");

        // The log keeps the last 500 sessions.
        juce::StringArray many;
        for (int i = 0; i < 600; ++i) many.add("old " + juce::String(i));
        log.replaceWithText(many.joinIntoString("\n"));
        push(3, 1.0f, 11.6f);
        d.update(builtIn, "Cue 1M2", placeOf); // project change: the previous (empty) session leaves nothing
        push(3, 1.0f, 11.6f);
        d.update(builtIn, "Cue 1M2", placeOf);
        d.finish();
        d.flush();
        lines = juce::StringArray::fromLines(log.loadFileAsString().trim());
        require(lines.size() == 500 && lines[0] == "old 101" && lines[499].contains("Cue 1M2"), "D135: the last 500 sessions are kept");

        // The three slowest of a block, whichever threads they come from.
        {
            audioDiagnostics::SlowestOfBlock slowest;
            static double plugins[4][500];
            std::vector<std::thread> threads;
            for (int t = 0; t < 4; ++t)
                threads.emplace_back([&slowest, t] { for (int i = 0; i < 500; ++i) slowest.add(&plugins[t][i], 0.001 * ((i * 7 % 500) * 4 + t + 1)); });
            for (auto& thread : threads) thread.join();
            const auto three = slowest.get();
            for (int k = 0; k < 3; ++k) // 7 * 357 = 499 mod 500: the last three times, from threads 3, 2 and 1
                require(three[static_cast<size_t>(k)].plugin == &plugins[3 - k][357] && std::abs(three[static_cast<size_t>(k)].ms - 0.001f * static_cast<float>(2000 - k)) < 1.0e-5f,
                        "D135: the three slowest plugins of a block, slowest first");
            slowest.clear();
            require(slowest.get()[0].plugin == nullptr, "D135: each block starts empty");
        }

        // Cost of timing a block: two clock reads and a push.
        audioDiagnostics::probe.drain([](const audioDiagnostics::Block&) {});
        const int runs = 1000000;
        const auto start = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < runs; ++i)
        {
            const audioDiagnostics::BlockTimer timer(256, 48000);
            if ((i & 4095) == 4095) audioDiagnostics::probe.drain([](const audioDiagnostics::Block&) {});
        }
        const auto ns = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - start) * 1.0e9 / runs;
        std::cout << "D135 timing one block costs " << ns << " ns (" << ns / 5333333.0 * 100.0 << " % of a 256-sample budget at 48 kHz)\n";
        require(ns < 2000.0, "D135: timing a block is cheap");
        const auto pluginStart = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < runs; ++i) const audioDiagnostics::PluginTimer timer(i % 2 == 0 ? &kontakt : &opus);
        const auto pluginNs = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - pluginStart) * 1.0e9 / runs;
        std::cout << "D135 timing one plugin costs " << pluginNs << " ns\n";
        require(pluginNs < 1000.0, "D135: timing a plugin is cheap");
        std::cout << "D135 audio diagnostics PASS\n";
    }
};
}

#include "LoadTestChecks.h"
#include "AudioDiagnosticsView.h"
#include "MonitorGainEffect.h"
namespace composer
{
// D135 through the real graph on a simulated device: one block made late by one plugin (an instrument on a track, the same
// one inside a rack, a Monitor FX) names that plugin with its time in that block, among many quick blocks.
struct AudioDiagnosticsPlaybackChecks
{
    // Each spends the time asked for in one block, once.
    static void stall(std::atomic<double>& ms)
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + ms.exchange(0.0);
        while (juce::Time::getMillisecondCounterHiRes() < until) {}
    }
    static inline std::atomic<double> instrumentMs { 0 }, monitorMs { 0 };
    struct Instrument final : HeldNoteInstrument
    {
        void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override { HeldNoteInstrument::processBlock(audio, midi); stall(instrumentMs); }
    };
    struct Effect final : MonitorGainEffect
    {
        void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override { stall(monitorMs); }
    };

    static void run(const juce::File& directory)
    {
        tracktion::HostedAudioDeviceInterface::Parameters params;
        params.inputChannels = 0; params.outputChannels = 2;
        params.sampleRate = 48000; params.blockSize = 128;
        ProjectSession session(directory.getChildFile("DiagnosticsPlayback"));
        auto& engine = *session.engineHost().engine;
        engine.getPluginManager().createPluginInstance = [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioPluginInstance>
        { if (d.isInstrument) return std::make_unique<Instrument>(); return std::make_unique<Effect>(); };
        auto& audioIO = engine.getDeviceManager().getHostedAudioDeviceInterface();
        audioIO.initialise(params);
        audioIO.prepareToPlay(params.sampleRate, params.blockSize);
        require(session.initialisePlayback().wasOk(), "D135 playback: the simulated device");
        juce::PluginDescription instrument, effect;
        HeldNoteInstrument().fillInPluginDescription(instrument);
        MonitorGainEffect().fillInPluginDescription(effect);
        const auto track = session.trackIdentity(0);
        require(session.renameTrack(track, "Violins 1").wasOk() && session.loadInstrument(instrument).wasOk(), "D135 playback: an instrument");
        auto& fx = session.monitorFx();
        fx.refreshDevice();
        fx.setEnabled(true);
        require(fx.addPlugin(fx.pairs().front(), effect).wasOk(), "D135 playback: a Monitor FX");

        AudioDiagnostics diagnostics(directory.getChildFile("Playback.log"));
        const auto update = [&] { diagnostics.update({ "Simulated", 48000, 128, 0 }, "Cue 1M1", [&](const void* plugin) { return pluginAt(plugin, engine, fx); }); };
        juce::AudioBuffer<float> buffer(2, params.blockSize);
        juce::MidiBuffer midi;
        const auto play = [&](int blocks) { for (int i = 0; i < blocks; ++i) { buffer.clear(); midi.clear(); audioIO.processBlock(buffer, midi); } };
        const auto late = [&](std::atomic<double>& plugin, const juce::String& name, const juce::String& place)
        {
            play(100);
            update();
            diagnostics.reset("reset");
            plugin = 6.0;
            play(1);
            require(plugin == 0.0, "D135 playback: the plugin ran");
            // Read at once: on a busy Mac one of the blocks that follow can be held longer than this one, and an update
            // keeps only its worst block.
            update();
            require(!diagnostics.snapshot().events.empty(), "D135 playback: the late block is an event");
            const auto event = diagnostics.snapshot().events.front();
            play(100);
            update();
            const auto& events = diagnostics.snapshot().events;
            require(std::any_of(events.begin(), events.end(), [&](const auto& e) { return e.ms == event.ms && e.heaviest.size() == event.heaviest.size(); }),
                    "D135 playback: the quick blocks after it leave the event alone");
            require(!event.heaviest.empty(), "D135 playback: the late block has a plugin");
            const auto& first = event.heaviest.front();
            std::cout << "D135 playback: block " << event.ms << " ms, " << first.plugin << " on " << first.track << " " << first.ms << " ms\n";
            require(first.plugin == name && first.track == place && first.ms >= 5.99 && first.ms <= event.ms + 0.001,
                    "D135 playback: the late block names the plugin that made it late");
        };
        require(session.seek(0).wasOk() && session.play().wasOk(), "D135 playback: play");
        late(instrumentMs, HeldNoteInstrument().getName(), "Violins 1");
        late(monitorMs, effect.name, "Monitor FX");
        require(session.wrapInstrumentInRack(track).wasOk(), "D135 playback: the instrument in a rack");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200); // the graph is rebuilt
        late(instrumentMs, HeldNoteInstrument().getName(), "Violins 1");
        session.stop();
        std::cout << "D135 playback PASS\n";
    }
};

// D135 on the physical device: a small buffer under a known load (the E08 load instrument, its cost per block above
// the budget) must show engine overruns, the driver's dropout count where it reports one, and name the instrument.
// 77 = skipped: no output device.
struct AudioDiagnosticsDeviceChecks
{
    static int run(const juce::File& directory, int buffer, double costMicroseconds)
    {
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        LoadTestInstrument::settings().costMicroseconds = costMicroseconds;
        LoadTestInstrument::calibrate();
        style::LookAndFeel look;
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        struct Reset { ~Reset() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } reset;
        auto host = std::make_shared<EngineHost>(directory.getChildFile("Settings"));
        LoadTestChecks::injectInstrument(*host->engine);
        int code = 0;
        {
            MainComponent main(host, directory.getChildFile("Window"), nullptr);
            auto& s = main.session;
            auto& devices = host->engine->getDeviceManager().deviceManager;
            require(s.newComposition().wasOk() && s.initialisePlayback().wasOk(), "D135 device: a composition");
            auto setup = devices.getAudioDeviceSetup();
            if (setup.outputDeviceName.isEmpty()) { std::printf("D135 device: no output device, skipped\n"); return 77; }
            setup.sampleRate = 48000;
            setup.bufferSize = buffer;
            require(devices.setAudioDeviceSetup(setup, true).isEmpty(), "D135 device: the buffer size");
            auto* device = devices.getCurrentAudioDevice();
            require(device != nullptr, "D135 device: open");
            std::printf("D135 device: %s, %.0f Hz, %d samples, instrument %.0f us per block\n", device->getName().toRawUTF8(),
                        device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(), costMicroseconds);
            juce::PluginDescription instrument;
            LoadTestInstrument().fillInPluginDescription(instrument);
            const auto track = s.trackIdentity(0);
            require(s.renameTrack(track, "Violins 1").wasOk() && s.loadInstrument(instrument, { track }).wasOk()
                    && LoadTestChecks::waitForPlugins(s, 60000), "D135 device: the load instrument on Violins 1");
            auto& diagnostics = host->audioDiagnostics();
            for (int i = 0; i < 10; ++i) { main.updateAudioDiagnostics(); LoadTestChecks::pump(100); }
            main.resetAudioDiagnostics();
            require(s.seek(0).wasOk() && s.play().wasOk(), "D135 device: play");
            for (int i = 0; i < 40; ++i) { LoadTestChecks::pump(100); main.updateAudioDiagnostics(); }
            s.stop();
            const auto& d = diagnostics.snapshot();
            std::printf("D135 device: blocks %llu, engine overruns %llu, driver dropouts %s, median %.2f p99 %.2f worst %.2f ms, budget %.2f ms, load %.0f%%\n",
                        static_cast<unsigned long long>(d.blocks), static_cast<unsigned long long>(d.overruns),
                        d.driverDropouts ? juce::String(*d.driverDropouts).toRawUTF8() : "not reported", d.medianMs, d.p99Ms, d.worstMs, d.budgetMs,
                        d.load.value_or(-1.0f) * 100.0f);
            for (const auto& e : d.events)
                std::printf("  %s %s: %s\n", e.time.formatted("%H:%M:%S").toRawUTF8(), e.driver ? "driver dropout" : "engine overrun",
                            AudioDiagnosticsView::heavyText(e.heaviest).toRawUTF8());
            std::printf("D135 device summary: %s\n", diagnostics.summaryLine().toRawUTF8());
            // The instrument's share of each block's budget (its cost is per 256 samples at 48 kHz).
            const auto share = costMicroseconds * 48.0 / 256000.0;
            std::printf("D135 device: instrument share of the budget %.2f\n", share);
            if (share < 0.25)
                require(d.blocks > 500 && d.overruns == 0 && d.driverDropouts.value_or(0) == 0 && d.events.empty(),
                        "D135 device: a light load shows no overrun and no dropout");
            else
            {
                require(d.blocks > 500 && d.overruns > 0 && !d.events.empty(), "D135 device: overruns are counted");
                require(d.events.front().heaviest.size() > 0 && d.events.front().heaviest.front().plugin == LoadTestInstrument::name
                        && d.events.front().heaviest.front().track == "Violins 1", "D135 device: the loaded instrument is named");
            }
            diagnostics.finish();
            diagnostics.flush();
        }
        std::printf("D135 device PASS\n");
        return code;
    }
};
}

#pragma once
// D135: the diagnostics' counts, units, statistics, lifecycle and summaries from injected block timings, driver
// counts that are unknown or go backwards, resets and device changes; and the cost of timing a block.
#include "AudioDiagnostics.h"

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
        const std::vector<AudioDiagnostics::Heavy> loaded { { "Kontakt 7", "Violins 1", 3.2 }, { "Opus", "Choir", 1.4 }, { "SINE Player", "Horns", 0.9 }, { "Extra", "Bass", 0.1 } };
        const auto heaviest = [&] { return loaded; };
        AudioDiagnostics::Device evo { "Audient EVO16", 48000, 256, 0 };

        push(50, 1.0f); // before the first update: another session's blocks
        d.update(evo, "Cue 1M1", heaviest);
        auto s = d.snapshot();
        require(s.sinceReason == "opened" && s.blocks == 0 && s.overruns == 0 && s.driverDropouts == 0 && s.events.empty(),
                "D135: the first update opens a session with nothing counted");
        require(std::abs(s.budgetMs - 5.3333) < 1.0e-3, "D135: the budget is the buffer over the rate, in ms");

        push(1000, 1.0f);
        push(10, 3.0f);
        push(1, 7.1f);
        d.update(evo, "Cue 1M1", heaviest);
        s = d.snapshot();
        std::cout << "D135 blocks " << s.blocks << " overruns " << s.overruns << " median " << s.medianMs << " p99 " << s.p99Ms << " worst " << s.worstMs
                  << " load " << s.load.value_or(-1) << "\n";
        require(s.blocks == 1011 && s.overruns == 1, "D135: blocks and engine overruns counted");
        require(std::abs(s.medianMs - 1.0) <= 0.05 && std::abs(s.p99Ms - 3.0) <= 0.05 && std::abs(s.worstMs - 7.1) < 1.0e-4,
                "D135: median, p99 and worst block time in ms");
        require(s.load && *s.load > 0.18f && *s.load < 0.21f, "D135: the load is the share of the budget used");
        require(s.events.size() == 1 && !s.events[0].driver && std::abs(s.events[0].ms - 7.1) < 1.0e-4 && s.events[0].heaviest.size() == 3
                && s.events[0].heaviest[0].plugin == "Kontakt 7" && s.events[0].heaviest[0].track == "Violins 1",
                "D135: an overrun names the three heaviest plugins");
        require(s.problems() == 1, "D135: the readout counts the overrun");

        // The driver reports two dropouts, then a lower count (its counter restarted): never negative.
        evo.xruns = 2;
        d.update(evo, "Cue 1M1", heaviest);
        s = d.snapshot();
        require(s.driverDropouts == 2 && s.events.size() == 2 && s.events[0].driver && s.problems() == 3, "D135: driver dropouts counted, newest event first");
        evo.xruns = 1;
        d.update(evo, "Cue 1M1", heaviest);
        require(d.snapshot().driverDropouts == 2 && d.snapshot().events.size() == 2, "D135: a driver counter that restarts keeps the count");
        evo.xruns = 2;
        d.update(evo, "Cue 1M1", heaviest);
        require(d.snapshot().driverDropouts == 3 && d.snapshot().events.size() == 3, "D135: dropouts after the restart add up");

        // A block Tracktion silenced for overload is short but heard as a gap: an overrun.
        audioDiagnostics::probe.push({ juce::Time::getHighResolutionTicks(), 0.01f, 256 * 1000.0f / 48000.0f, true });
        d.update(evo, "Cue 1M1", heaviest);
        require(d.snapshot().overruns == 2 && d.snapshot().events.size() == 4 && !d.snapshot().events[0].driver,
                "D135: a silenced block counts as an engine overrun");

        // Five events at most.
        for (int i = 0; i < 6; ++i) { push(1, 6.0f); d.update(evo, "Cue 1M1", heaviest); }
        require(d.snapshot().events.size() == AudioDiagnostics::maxEvents, "D135: the latest five events");

        // Reset: a new session; the old one is summarised once.
        d.reset("reset");
        d.flush();
        s = d.snapshot();
        require(s.sinceReason == "reset" && s.blocks == 0 && s.overruns == 0 && s.driverDropouts == 0 && s.events.empty() && !s.load,
                "D135: Reset starts from zero");
        d.update(evo, "Cue 1M1", heaviest);
        require(d.snapshot().driverDropouts == 0 && d.snapshot().problems() == 0 && d.snapshot().events.empty(),
                "D135: after Reset, the driver's earlier dropouts do not come back");
        auto lines = juce::StringArray::fromLines(log.loadFileAsString().trim());
        std::cout << "D135 summary: " << lines.joinIntoString(" | ") << "\n";
        require(lines.size() == 1 && lines[0].contains("Cue 1M1") && lines[0].contains("Audient EVO16") && lines[0].contains("48000 Hz")
                && lines[0].contains("256 samples") && lines[0].contains("engine overruns 8") && lines[0].contains("driver dropouts 3") && lines[0].contains("heaviest Kontakt 7 on Violins 1"),
                "D135: one summary line per session");

        // A session with no playback leaves no line; a device change ends the session.
        d.update({ "Audient EVO16", 48000, 128, 2 }, "Cue 1M1", heaviest);
        d.flush();
        require(d.snapshot().sinceReason == "device change" && juce::StringArray::fromLines(log.loadFileAsString().trim()).size() == 1,
                "D135: a device change starts a session; an empty one is not logged");

        // A driver without a counter: unknown, never zero; overruns still count.
        AudioDiagnostics::Device builtIn { "Mac mini Speakers", 44100, 512, std::nullopt };
        d.update(builtIn, "Cue 1M1", heaviest);
        push(5, 20.0f, 512 * 1000.0f / 44100.0f);
        d.update(builtIn, "Cue 1M1", heaviest);
        s = d.snapshot();
        require(!s.driverDropouts && s.overruns == 5 && s.problems() == 5, "D135: an unreported driver count stays unknown");
        d.reset("reset");
        d.flush();
        require(juce::StringArray::fromLines(log.loadFileAsString().trim())[1].contains("driver dropouts not reported"),
                "D135: the summary says the driver did not report");

        // The log keeps the last 500 sessions.
        juce::StringArray many;
        for (int i = 0; i < 600; ++i) many.add("old " + juce::String(i));
        log.replaceWithText(many.joinIntoString("\n"));
        push(3, 1.0f, 11.6f);
        d.update(builtIn, "Cue 1M2", heaviest); // project change: the previous (empty) session leaves nothing
        push(3, 1.0f, 11.6f);
        d.update(builtIn, "Cue 1M2", heaviest);
        d.finish();
        d.flush();
        lines = juce::StringArray::fromLines(log.loadFileAsString().trim());
        require(lines.size() == 500 && lines[0] == "old 101" && lines[499].contains("Cue 1M2"), "D135: the last 500 sessions are kept");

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
        std::cout << "D135 audio diagnostics PASS\n";
    }
};
}

#include "LoadTestChecks.h"
#include "AudioDiagnosticsView.h"
namespace composer
{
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

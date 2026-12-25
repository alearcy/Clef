#pragma once
#include "AudioEditingUIChecks.h"
#include "AudioDiagnosticsView.h"

namespace composer
{
// D135 in the real window: the two commands (registry, Commands search, live binding in the readout's tooltip),
// the readout's count and width, the call-out opened from the readout and by the command, Reset through the
// registry, and real-component snapshots compared with the approved mockup (UI/Mockups/D135). The app's own
// diagnostics timer is stopped so the sample session (the mockup's devices and plugins) stays in place.
struct AudioDiagnosticsUIChecks
{
    using UI = AudioEditingUIChecks;

    static void run(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("DiagnosticsUI"));
        main.setSize(1600, 900);
        require(main.session.newComposition().wasOk(), "D135 UI fixture");
        main.refresh();
        main.stopTimer();
        UI::pump(50);
        auto& diagnostics = main.session.engineHost().audioDiagnostics();
        auto& probe = audioDiagnostics::probe;

        for (const auto id : { command::showAudioDiagnostics, command::resetAudioDiagnostics })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr && main.commands.enabled(id), "D135 UI: the command is registered");
            const auto found = main.commands.search(entry->name.fromFirstOccurrenceOf(" ", false, false));
            require(std::find(found.begin(), found.end(), static_cast<int>(id)) != found.end(), "D135 UI: Commands search finds it");
        }

        // A session on the mockup's device: all well.
        const AudioDiagnostics::Device evo { "Audient EVO16", 48000, 256, 0 };
        const float budget = 256 * 1000.0f / 48000.0f;
        double kontakt, opus, sine; // their addresses stand for the plugins
        const auto placeOf = [&](const void* plugin) -> std::optional<AudioDiagnostics::Place>
        {
            if (plugin == &kontakt) return AudioDiagnostics::Place { "Kontakt 7", "Violins 1" };
            if (plugin == &opus) return AudioDiagnostics::Place { "Opus", "Choir" };
            if (plugin == &sine) return AudioDiagnostics::Place { "SINE Player", "Horns" };
            return std::nullopt;
        };
        const auto push = [&](int count, float ms, audioDiagnostics::SlowestPlugins slowest = {})
        { for (int i = 0; i < count; ++i) probe.push({ juce::Time::getHighResolutionTicks(), ms, budget, false, slowest }); };
        diagnostics.update(evo, "Cue 1M1", placeOf);
        push(400, 2.0f);
        diagnostics.update(evo, "Cue 1M1", placeOf);
        main.refreshPerformanceReadout();
        main.resized();
        auto& readout = main.performanceReadout;
        require(readout.isVisible() && readout.problems() == 0 && readout.getWidth() == style::PerformanceReadout::barsWidth,
                "D135 UI: the readout shows the bars alone while all is well");
        const auto binding = main.commands.shortcut(command::showAudioDiagnostics);
        require(binding.isNotEmpty() && readout.getTooltip().contains(binding) && readout.getTooltip().contains("48 kHz")
                && readout.getTooltip().contains("256 samples") && readout.getTooltip().contains("5.33 ms"),
                "D135 UI: the tooltip gives rate, buffer, budget and the live binding");
        const auto bar = [&] { return main.createComponentSnapshot(juce::Rectangle<int>(readout.getRight() - 420, 0, 420 + main.getWidth() - readout.getRight(), 52)); };
        if (renders != juce::File()) UI::write(bar(), renders.getChildFile("audio-diagnostics-readout.png"));

        // Two engine overruns and a driver dropout: the count follows the bars.
        push(1, 5.6f, { { { &kontakt, 3.2f }, { &opus, 1.4f }, { &sine, 0.9f } } }); diagnostics.update(evo, "Cue 1M1", placeOf);
        diagnostics.update(evo, "Cue 1M1", placeOf);
        push(1, 4.9f, { { { &kontakt, 2.8f }, { &opus, 1.2f }, { &sine, 0.8f } } });
        diagnostics.update({ "Audient EVO16", 48000, 256, 1 }, "Cue 1M1", placeOf);
        push(1, 7.1f, { { { &kontakt, 5.2f }, { &opus, 1.4f }, { &sine, 0.9f } } }); diagnostics.update({ "Audient EVO16", 48000, 256, 1 }, "Cue 1M1", placeOf);
        main.refreshPerformanceReadout();
        require(readout.problems() == 3 && readout.getWidth() == style::PerformanceReadout::barsWidth + style::PerformanceReadout::problemsWidth
                && readout.getTitle().contains("3"), "D135 UI: the count of dropouts and overruns widens the readout");
        if (renders != juce::File()) UI::write(bar(), renders.getChildFile("audio-diagnostics-readout-dropouts.png"));

        // A click on the readout opens the call-out; the command closes it.
        readout.triggerClick();
        UI::pump(100);
        auto* box = main.diagnosticsCallout.getComponent();
        require(box != nullptr && box->isShowing(), "D135 UI: a click on the readout opens the call-out");
        auto* view = dynamic_cast<AudioDiagnosticsView*>(box->getChildComponent(0));
        require(view != nullptr && view->getWidth() == AudioDiagnosticsView::width, "D135 UI: the call-out holds the details");
        if (renders != juce::File()) UI::write(box->createComponentSnapshot(box->getLocalBounds()), renders.getChildFile("audio-diagnostics-callout.png"));
        require(diagnostics.snapshot().events.size() == 3 && diagnostics.snapshot().events[1].driver, "D135 UI: three events, the driver dropout in the middle");

        // Reset through the registry: the readout returns to the bars alone. (A call-out of a background test
        // process closes by itself as the app is not frontmost; the toggle is checked in the running app.)
        require(main.commands.invoke(command::resetAudioDiagnostics), "D135 UI: Reset runs");
        UI::pump(100);
        require(readout.problems() == 0 && readout.getWidth() == style::PerformanceReadout::barsWidth && diagnostics.snapshot().sinceReason == "reset"
                && diagnostics.snapshot().events.empty(), "D135 UI: Reset clears the count");
        if (main.diagnosticsCallout) main.diagnosticsCallout->dismiss();
        UI::pump(100);

        // A driver without a counter.
        diagnostics.update({ "Mac mini Speakers", 44100, 512, std::nullopt }, "Cue 1M1", placeOf);
        require(main.commands.invoke(command::showAudioDiagnostics), "D135 UI: Show runs");
        UI::pump(50);
        box = main.diagnosticsCallout.getComponent();
        require(box != nullptr, "D135 UI: Show opens the call-out");
        if (renders != juce::File()) UI::write(box->createComponentSnapshot(box->getLocalBounds()), renders.getChildFile("audio-diagnostics-not-reported.png"));
        if (main.diagnosticsCallout) main.diagnosticsCallout->dismiss();
        UI::pump(100);
        std::cout << "D135 audio diagnostics UI PASS\n";
    }
};
}

#pragma once
#include "GlueUIChecks.h"

namespace composer
{
// D80 in the real window: the three commands (registry, ⌥⌘R, availability), the Render dialog from its command (board
// 1), a render through the progress card to its summary (board 2), Render Again, the overwrite question and Keep both.
struct RenderUIChecks
{
    using UI = AudioEditingUIChecks;
    static void run(const juce::File& directory, const juce::File& renders)
    {
        const auto sources = directory.getChildFile("RenderUISources");
        sources.createDirectory();
        MainComponent main(directory.getChildFile("RenderUI"));
        main.setSize(1400, 900);
        auto& session = main.session;
        require(session.newComposition().wasOk(), "D80 UI fixture");
        require(main.commands.find(command::renderDialog) && main.commands.find(command::renderAgain) && main.commands.find(command::cancelRender),
                "D80 UI: the render commands are registered");
        require(main.commands.shortcut(command::renderDialog).isNotEmpty() && main.commands.shortcut(command::renderAgain).isEmpty(),
                "D80 UI: Render... has its default key, Render Again none");
        require(main.commands.enabled(command::renderDialog) && !main.commands.enabled(command::renderAgain) && !main.commands.enabled(command::cancelRender),
                "D80 UI: Render Again waits for a first render, Cancel Render for a running one");
        require(!main.commands.search("render").empty(), "D80 UI: Commands search finds the render commands");

        const auto track = [&](const juce::String& name, juce::Colour colour) {
            require(session.addAudioTrack().wasOk() && session.renameTrack(session.selectedTrackIdentity(), name).wasOk()
                    && session.setTrackColour(session.selectedTrackIdentity(), colour).wasOk(), "D80 UI: a track");
            const auto t = session.selectedTrackIdentity();
            main.importAudioFiles({ AudioEditingChecks::writeWave(sources.getChildFile(name + ".wav"), 48000, 2, 3.0, 0.3f) }, t, 0);
            UI::settle(main);
            return t;
        };
        const auto v1 = track("Violins I", juce::Colour(0xff2e7d6e)), v2 = track("Violins II", juce::Colour(0xff2e7d6e));
        const auto brass = track("Horns", juce::Colour(0xffa8703a)), celesta = track("Celesta", juce::Colour(0xff5e8f62));
        const auto pad = track("Synth pad", juce::Colour(0xff6e9ab8));
        require(session.createFolder("Strings", { v1, v2 }).wasOk(), "D80 UI: a Strings folder");
        require(session.routeToNewBus({ brass }).wasOk(), "D80 UI: Horns through a bus");
        require(session.setTrackState({ pad }, false, true).wasOk(), "D80 UI: a muted track");
        juce::String lane;
        require(session.addMarkerLane("Cues", &lane).wasOk() && session.addMarker(lane, 0, 2, true).wasOk() && session.addMarker(lane, 2, 4, true).wasOk(),
                "D80 UI: two cues");
        main.refresh();
        juce::ignoreUnused(celesta);

        // Board 1: the dialog from its command.
        require(main.commands.invoke(command::renderDialog) && main.renderDialogContent() != nullptr, "D80 UI: Render... opens the dialog");
        auto* dialog = main.renderDialogContent();
        renderExport::Settings settings;
        settings.mix = true;
        for (const auto& s : session.renderSources())
            if (s.name == "Strings" || s.name == "Celesta" || s.kind == ProjectSession::RenderSource::Kind::bus || s.name == "Violins I") settings.sources.add(s.id);
        settings.range = renderExport::RangeKind::markers;
        settings.normalise = renderExport::Normalise::lufs;
        settings.folder = directory.getChildFile("Renders").getFullPathName();
        dialog->setSettings(settings);
        require(dialog->fileCount() == 10 && dialog->renderButton().getButtonText() == "Render 10 files" && dialog->renderButton().isEnabled(),
                ("D80 UI: five sources over two cues make ten files: " + juce::String(dialog->fileCount()) + " " + settings.sources.joinIntoString(",")
                 + " ranges " + juce::String(static_cast<int>(session.renderRanges(renderExport::RangeKind::markers).size()))).toRawUTF8());
        if (renders != juce::File())
        {
            renders.createDirectory();
            UI::write(dialog->createComponentSnapshot(dialog->getLocalBounds()), renders.getChildFile("render-dialog.png"));
        }
        settings.range = renderExport::RangeKind::project;
        settings.normalise = renderExport::Normalise::off;
        settings.pattern = "$source";
        const auto choice = [&](const juce::String& label) -> juce::TextButton* {
            for (auto* child : dialog->getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*>(child); b && b->getButtonText() == label) return b;
            return nullptr;
        };
        auto floating = settings;
        floating.bitDepth = 32;
        dialog->setSettings(floating);
        auto* floatButton = choice("32-bit float");
        auto* aiff = choice("AIFF");
        require(floatButton && floatButton->isEnabled() && floatButton->getToggleState() && aiff, "F09 WAV float available");
        aiff->onClick();
        require(dialog->settings().bitDepth == 24 && !floatButton->isEnabled() && !floatButton->getToggleState()
                && floatButton->getTooltip().contains("AIFF") && choice("24-bit") && choice("24-bit")->getToggleState(),
                "F09 AIFF falls back to 24 bits and explains the disabled float button");
        if (renders != juce::File())
            UI::write(dialog->createComponentSnapshot(dialog->getLocalBounds()), renders.getChildFile("render-aiff.png"));
        dialog->setSettings(settings);
        require(dialog->fileCount() == 5, "D80 UI: the project range makes five files");
        if (renderExport::lameExecutable(session.lamePath()).existsAsFile())
        {
            auto mp3 = settings;
            mp3.format = renderExport::Format::mp3;
            dialog->setSettings(mp3);
            int rates = 0, depths = 0;
            for (auto* child : dialog->getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->isVisible())
                {
                    rates += b->getButtonText().endsWith("kb/s") ? 1 : 0;
                    depths += b->getButtonText().endsWith("-bit") || b->getButtonText() == "32-bit float" ? 1 : 0;
                }
            require(rates == 4 && depths == 0, "D80 UI: MP3 shows its four rates in place of the bit depths");
            dialog->setSettings(settings);
        }

        // Board 2: Render runs through the card to its summary.
        dialog->renderButton().triggerClick();
        for (int i = 0; i < 1500 && (main.renderWindow != nullptr || main.rendering || main.renderStatus == nullptr); ++i) UI::pump(20);
        require(main.renderWindow == nullptr && !main.rendering && main.renderStatus != nullptr, "D80 UI: the render ends on its summary");
        if (renders != juce::File()) UI::write(main.renderStatus->createComponentSnapshot(main.renderStatus->card()), renders.getChildFile("render-summary.png"));
        int written = 0;
        for (const auto& f : session.renderPlan(settings)) written += f.file.existsAsFile() ? 1 : 0;
        require(written == 5, "D80 UI: five files are written");
        main.renderStatus->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        for (int i = 0; i < 100 && main.renderStatus != nullptr; ++i) UI::pump(20);
        require(main.renderStatus == nullptr && main.commands.enabled(command::renderAgain), "D80 UI: Done closes the card; Render Again is available");

        // Render Again with files in place asks once: Keep both adds " 2".
        require(main.commands.invoke(command::renderAgain) && main.renderQuestion != nullptr
                && main.renderQuestion->content().heading == "5 files already exist in Renders.", "D80 UI: Render Again asks before replacing");
        if (renders != juce::File()) UI::write(main.renderQuestion->createComponentSnapshot(main.renderQuestion->box()), renders.getChildFile("render-overwrite.png"));
        main.renderQuestion->secondaryButton().triggerClick();
        for (int i = 0; i < 1500 && (main.renderQuestion != nullptr || main.rendering || main.renderStatus == nullptr); ++i) UI::pump(20);
        require(main.renderStatus != nullptr && directory.getChildFile("Renders").getChildFile("Mix 2.wav").existsAsFile(), "D80 UI: Keep both adds a number");
        main.renderStatus->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        for (int i = 0; i < 100 && main.renderStatus != nullptr; ++i) UI::pump(20);
        std::cout << "D80 render in the window PASS\n";
    }
};
}

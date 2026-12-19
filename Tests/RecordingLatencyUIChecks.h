#pragma once
// D137 in the real window: the two commands (registry, Commands search, hidden from the Assistant), the Audio
// settings entry and its search, the corrections table (rows, tags, sources, the typed value and its refusal, the
// warning) and the three steps of the calibration dialog, with real-component snapshots compared with the approved
// mockup (UI/Mockups/D137). No device is needed: the table and the dialogs are fed the mockup's values.
#include "AudioEditingUIChecks.h"
#include "AudioSettingsPanel.h"
#include "RecordingLatencyViews.h"
#include "SettingsPanel.h"

namespace composer
{
struct RecordingLatencyUIChecks
{
    using UI = AudioEditingUIChecks;

    static RecordingLatencyTable::State mockupState(bool uncalibrated)
    {
        const juce::Time day(2026, 11, 19, 12, 0);
        RecordingLatencyTable::State s;
        s.device = "Audient EVO16";
        s.rate = 48000;
        s.canCalibrate = true;
        s.uncalibrated = uncalibrated;
        s.rows = { { 64, false, true, recordingLatency::Correction { 38, true, day, 0 } },
                   { 128, false, false, recordingLatency::Correction { 37, true, day, 0 } },
                   { 256, !uncalibrated, false, recordingLatency::Correction { 56, true, day, 0 } },
                   { 512, false, false, recordingLatency::Correction { 60, false, day, -1 } },
                   { 1024, uncalibrated, false, std::nullopt } };
        return s;
    }

    static void run(const juce::File& directory, const juce::File& renders)
    {
        MainComponent main(directory.getChildFile("RecordingLatencyUI"));
        main.setSize(1600, 900);
        require(main.session.newComposition().wasOk(), "D137 UI fixture");
        main.refresh();
        main.stopTimer();
        UI::pump(50);

        for (const auto id : { command::calibrateRecordingLatency, command::resetRecordingLatency })
        {
            const auto* entry = main.commands.find(id);
            require(entry != nullptr, "D137 UI: the command is registered");
            const auto found = main.commands.search(entry->name);
            require(std::find(found.begin(), found.end(), static_cast<int>(id)) != found.end(), "D137 UI: Commands search finds it");
            require(ToolLayer::commandHidden(id), "D137 UI: the Assistant cannot play test clicks or drop corrections");
        }

        // The Audio settings page holds the table, found by its search words.
        main.showSettings(MainComponent::settingsAudio);
        UI::pump(50);
        auto* panel = main.audioSettingsPanel();
        require(panel != nullptr && panel->latencyTable.getParentComponent() != nullptr, "D137 UI: Audio settings holds the recording-latency table");
        if (auto* settings = main.settingsWindow ? dynamic_cast<SettingsPanel*>(main.settingsWindow->getContentComponent()) : nullptr)
        {
            settings->setSearch("calibrate");
            require(settings->matches().contains("Audio/Recording latency"), "D137 UI: search finds Recording latency in Audio");
            settings->setSearch({});
        }
        else require(false, "D137 UI: the settings window opens");

        // The table with the mockup's rows.
        RecordingLatencyTable table;
        table.setSize(720, 10);
        std::vector<std::pair<int, std::optional<int>>> edits;
        table.onEdit = [&](int buffer, std::optional<int> samples)
        {
            if (samples && std::abs(*samples) > recordingLatency::manualLimit) return juce::Result::fail("Type whole samples between -2400 and 2400.");
            edits.push_back({ buffer, samples });
            return juce::Result::ok();
        };
        table.setState(mockupState(false));
        table.setSize(720, table.preferredHeight());
        require(table.field(0) != nullptr && table.field(0)->getText() == "38" && table.field(4)->getText().isEmpty(),
                "D137 UI: each row's field shows its correction; an uncalibrated row is empty");
        require(table.calibrate.isEnabled() && table.reset.isEnabled(), "D137 UI: Calibrate and Reset are available");
        const int calm = table.preferredHeight();
        table.field(3)->setText("44", juce::dontSendNotification);
        table.field(3)->onReturnKey();
        table.field(1)->setText("", juce::dontSendNotification);
        table.field(1)->onReturnKey();
        table.field(2)->setText("3000", juce::dontSendNotification);
        table.field(2)->onReturnKey();
        require(edits.size() == 2 && edits[0] == std::pair<int, std::optional<int>>(512, 44) && edits[1].first == 128 && !edits[1].second,
                "D137 UI: a typed value sets the row, an empty one clears it");
        require(table.field(2)->findColour(juce::TextEditor::outlineColourId) == palette::danger && table.field(2)->getTooltip().contains("2400"),
                "D137 UI: an out-of-range value is refused with its reason");
        table.setState(mockupState(false));
        if (renders != juce::File()) UI::write(snapshot(table), renders.getChildFile("recording-latency-table.png"));
        table.setState(mockupState(true));
        table.setSize(720, table.preferredHeight());
        require(table.preferredHeight() > calm, "D137 UI: a buffer without a correction adds the warning");
        if (renders != juce::File()) UI::write(snapshot(table), renders.getChildFile("recording-latency-uncalibrated.png"));

        // The three steps of the calibration dialog.
        struct Host final : juce::Component { void paint(juce::Graphics& g) override { g.fillAll(palette::background); } } host;
        host.setSize(560, 520);
        host.setOpaque(true);
        const juce::Array<int> buffers { 64, 128, 256, 512, 1024 };
        {
            auto dialog = style::Dialog::showScopedAsync(recordingLatencyView::setupOptions({ "Output 1", "Output 2" }, 0, { "Input 1", "Input 2" }, 0, 48000, buffers)
                                                             .withAssociatedComponent(&host), [](int) {});
            require(static_cast<bool>(dialog), "D137 UI: the setup step opens");
            UI::pump(400);
            if (renders != juce::File()) UI::write(host.createComponentSnapshot(host.getLocalBounds()), renders.getChildFile("recording-latency-setup.png"));
        }
        using State = recordingLatency::Calibration::Row::State;
        std::vector<recordingLatency::Calibration::Row> rows { { 64, State::measured, 38, 0 }, { 128, State::measured, 37, 0 },
                                                               { 256, State::measured, 56, 0 }, { 512, State::measuring }, { 1024, State::waiting } };
        {
            auto body = std::make_shared<CalibrationRows>();
            juce::String heading;
            auto lines = recordingLatencyView::progressLines(rows, heading);
            require(heading == juce::String::fromUTF8("Measuring 512 samples (4 of 5)…") && lines[0].value == "+38 samples" && lines[4].pending,
                    "D137 UI: the measuring step names the buffer and lists the results so far");
            body->setLines(std::move(lines), false, heading);
            bool stopped = false;
            auto dialog = style::Dialog::showScopedAsync(recordingLatencyView::measuringOptions(body, rows.size()).withAssociatedComponent(&host),
                                                         [&](int result) { stopped = result == 0; });
            UI::pump(400);
            if (renders != juce::File()) UI::write(host.createComponentSnapshot(host.getLocalBounds()), renders.getChildFile("recording-latency-measuring.png"));
            dialog.get()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
            require(stopped, "D137 UI: Escape stops a pass");
        }
        rows[3] = { 512, State::measured, 60, 0 };
        rows[4] = { 1024, State::refused, 0, 3, "Not repeatable (spread 3 samples)" };
        {
            const auto day = juce::Time(2026, 11, 19, 12, 0);
            auto lines = recordingLatencyView::resultLines(rows, 48000, [&](int buffer) -> std::optional<recordingLatency::Correction>
            {
                if (buffer == 512) return recordingLatency::Correction { 60, false, day, -1 };
                if (buffer == 1024) return std::nullopt;
                return recordingLatency::Correction { buffer == 64 ? 38 : buffer == 128 ? 37 : 56, true, day, 0 };
            });
            require(lines[0].value == juce::String::fromUTF8("+38 samples · 0.79 ms") && lines[3].now == "+60 (Manual)" && lines[4].refused
                    && lines[4].value.endsWith(juce::String::fromUTF8("— keeps its value")),
                    "D137 UI: results give the new correction beside today's; a refused buffer keeps its value");
            int answer = -1;
            auto dialog = style::Dialog::showScopedAsync(recordingLatencyView::resultsOptions(std::move(lines), 4, "Input 1", "Audient EVO16", 48000)
                                                             .withAssociatedComponent(&host), [&](int result) { answer = result; });
            UI::pump(400);
            if (renders != juce::File()) UI::write(host.createComponentSnapshot(host.getLocalBounds()), renders.getChildFile("recording-latency-results.png"));
            dialog.get()->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
            require(answer == 1, "D137 UI: Return applies");
        }
        main.settingsWindow.reset();
        std::cout << "D137 recording latency UI checks PASS\n";
    }

    static juce::Image snapshot(juce::Component& c)
    {
        juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
        juce::Graphics g(image);
        g.fillAll(palette::background);
        c.paintEntireComponent(g, false);
        return image;
    }
};
}

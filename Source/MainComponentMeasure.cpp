// D134: Measure Levels from the selected Articulation Split: render the test notes, show the offsets, apply them to
// the node's library copy and, when asked, to the library file in Settings.
#include "MainComponent.h"
#include "ComposerStyleDialog.h"

namespace composer
{
namespace
{
juce::String dbText(const std::optional<double>& value, bool signedText)
{
    if (!value) return "not set";
    const auto minus = juce::String::fromUTF8("\xe2\x88\x92");
    return (signedText && *value > 0 ? "+" : "") + (*value < 0 ? minus + juce::String(-*value, 1) : juce::String(*value, 1)) + " dB";
}
}

bool MainComponent::canMeasureLevels() const { return !rendering && rackEditor.canMeasureLevels(); }

void MainComponent::showMeasureLevels()
{
    if (!canMeasureLevels()) return;
    const auto [rack, node] = rackEditor.articulationNode();
    if (rack.isEmpty()) return;
    ProjectSession::LevelMeasurement measurement;
    juce::Result result = juce::Result::ok();
    {
        const juce::ScopedValueSetter<bool> busy(rendering, true);
        renderStatus = std::make_unique<RenderStatusView>(juce::StringArray { "Test notes" }, "MEASURE " + juce::String::fromUTF8("\xc2\xb7") + " RENDERING", "Measuring",
                                                          "Cancel leaves the project as it was.");
        addAndMakeVisible(*renderStatus);
        renderStatus->setBounds(getLocalBounds());
        renderStatus->toFront(true);
        if (renderStatus->isShowing()) renderStatus->grabKeyboardFocus(); // Escape cancels
        result = session.measureLevels(rack, node, measurement, [this](float progress)
        {
            ProjectSession::RenderProgress shown;
            shown.file = 0; shown.files = 1; shown.fileProgress = progress; shown.total = progress; shown.name = "Articulation levels";
            renderStatus->setProgress(shown);
            return !renderStatus->cancelled;
        });
    }
    renderStatus.reset();
    refresh();
    focusEditor();
    if (result.failed())
    {
        if (result.getErrorMessage() == "Measure cancelled.") showStatus("Measure cancelled.");
        else showResult(result);
        return;
    }

    style::NoticeContent content;
    content.title = "Measure Levels";
    content.heading = "Measured levels";
    content.body = "Against " + juce::String(articulationmap::nameOf(measurement.reference)) + ", at the same dynamic: dB louder (+) or quieter ("
                   + juce::String::fromUTF8("\xe2\x88\x92") + ").";
    content.captions = { "Articulation", "Now", "Measured" };
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
    {
        if (!measurement.measured[i]) continue;
        juce::String name = articulationmap::nameOf(static_cast<articulationmap::Articulation>(i));
        name = name.substring(0, 1).toUpperCase() + name.substring(1);
        const bool reference = static_cast<articulationmap::Articulation>(i) == measurement.reference;
        content.rows.push_back({ name, reference ? "Reference" : dbText(measurement.current[i], false),
                                 reference ? "Reference" : measurement.silent[i] ? "no sound" : dbText(measurement.offsets[i], true) });
    }
    if (std::any_of(measurement.silent.begin(), measurement.silent.end(), [](bool silent) { return silent; }))
        content.body += "\n\"No sound\" is left unset: check its row, its keyswitch, or that the instrument has finished loading.";
    content.primary = "Apply";
    content.cancel = "Cancel";
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) { safe->measureNotice.reset(); safe->focusEditor(); } }); };
    measureNotice = std::make_unique<style::NoticeBox>(std::move(content), nullptr,
        [safe, rack = rack, node = node, measurement]
        {
            juce::MessageManager::callAsync([safe, rack, node, measurement]
            {
                if (!safe) return;
                safe->measureNotice.reset();
                const auto applied = safe->session.applyMeasuredLevels(rack, node, measurement);
                safe->refresh();
                if (applied.failed()) { safe->showResult(applied); return; }
                safe->showStatus("Levels measured and applied to the Articulation Split.");
                safe->offerSavingMeasure(rack, node, measurement);
            });
        }, close);
    addAndMakeVisible(*measureNotice);
    measureNotice->setBounds(getLocalBounds());
    measureNotice->toFront(true);
    if (measureNotice->isShowing()) measureNotice->grabKeyboardFocus();
}

// After Apply: the offsets are in this project; the library file in Settings can follow, asking first.
void MainComponent::offerSavingMeasure(const juce::String& rack, const juce::String& node, const ProjectSession::LevelMeasurement& measurement)
{
    const auto link = session.articulationLibraryLink(rack, node);
    if (!link || !link->embedded) return;
    articulationLibraryStore.refresh();
    const articulationmap::ScanEntry* found = nullptr;
    for (const auto& entry : articulationLibraryStore.entries())
        if (entry.result.map && entry.result.map->library == link->name) found = &entry;
    if (found == nullptr) return;
    juce::StringArray replaced;
    for (size_t i = 0; i < articulationmap::articulationCount; ++i)
        if (measurement.offsets[i] && !measurement.silent[i] && found->result.map->gain.offsetsDb[i] && *found->result.map->gain.offsetsDb[i] != *measurement.offsets[i])
            replaced.add(juce::String(articulationmap::nameOf(static_cast<articulationmap::Articulation>(i))));
    auto message = "The offsets are in this project. Save them in the Settings library \"" + link->name + "\" so other projects get them.";
    if (!replaced.isEmpty()) message += " It already has other values for " + replaced.joinIntoString(", ") + "; they are replaced.";
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto file = found->file;
    const auto offsets = link->embedded->gain;
    measureDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Save to the library file too?").withMessage(message)
            .withButton("Project only", 0).withButton("Save to Library", 1).withAssociatedComponent(this),
        [safe, file, offsets](int choice)
        {
            if (choice != 1 || !safe) return;
            const auto current = articulationmap::load(file);
            if (!current.map) { safe->showResult(juce::Result::fail("The library file could not be read again.")); return; }
            auto map = *current.map;
            map.gain = offsets;
            const auto outcome = safe->articulationLibraryStore.save(file, map);
            if (!outcome.errors.isEmpty()) safe->showResult(juce::Result::fail(outcome.errors.joinIntoString("\n")));
            else safe->showStatus("Saved the levels in the library \"" + map.library + "\".");
        });
}
}

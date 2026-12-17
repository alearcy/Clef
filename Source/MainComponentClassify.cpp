// D132: Classify Articulations and Write Dynamics, from the piano roll on the parts it shows.
#include "MainComponent.h"
#include "ComposerStyleDialog.h"

namespace composer
{
namespace
{
// "Library [Cinematic Studio Strings ▾]": the library a new Articulation Split is loaded with.
struct LibraryChoice final : juce::Component
{
    static constexpr int height = 30;
    explicit LibraryChoice(const juce::StringArray& names, const juce::String& last)
    {
        label.setText("Library", juce::dontSendNotification);
        label.setColour(juce::Label::textColourId, palette::secondary);
        label.setFont(style::font(11.0f));
        menu.addItemList(names, 1);
        menu.setSelectedItemIndex(std::max(0, names.indexOf(last)), juce::dontSendNotification);
        menu.setTitle("Library");
        addAndMakeVisible(label);
        addAndMakeVisible(menu);
    }
    void resized() override
    {
        auto area = getLocalBounds().withSizeKeepingCentre(getWidth(), style::metrics::controlHeight);
        label.setBounds(area.removeFromLeft(60));
        menu.setBounds(area);
    }
    juce::Label label;
    juce::ComboBox menu;
};

juce::String countsText(const std::array<int, articulationmap::articulationCount>& counts)
{
    juce::StringArray parts;
    for (size_t i = 0; i < counts.size(); ++i)
        if (counts[i] > 0)
        {
            const juce::String name = articulationmap::articulationNames[i];
            parts.add(name.substring(0, 1).toUpperCase() + name.substring(1) + " " + juce::String(counts[i]));
        }
    return parts.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "));
}
}

bool MainComponent::canClassify() const
{
    return editorOpen && !session.isRecording() && session.classifyPlan(session.selectedParts()).midiParts > 0;
}

void MainComponent::showClassify()
{
    if (!canClassify()) return;
    const auto parts = session.selectedParts();
    const auto plan = session.classifyPlan(parts);
    juce::Component::SafePointer<MainComponent> safe(this);
    if (plan.needSplit.empty()) { confirmClassify(parts, {}); return; }

    articulationLibraryStore.refresh();
    juce::StringArray names;
    std::vector<articulationmap::Map> maps;
    for (const auto& entry : articulationLibraryStore.entries())
        if (entry.result.ok()) { names.add(entry.result.map->library); maps.push_back(*entry.result.map); }
    if (maps.empty())
    {
        classifyDialog = style::Dialog::showScopedAsync(
            style::Dialog::Options().withTitle("No articulation library")
                .withMessage("Import the library of your instrument first, in Settings " + juce::String::fromUTF8("\xe2\x80\xba") + " Articulation Libraries.")
                .withButton("Cancel", 0).withButton("Open Settings", 1).withAssociatedComponent(this),
            [safe](int result) { if (safe && result == 1) safe->showSettings(settingsArticulationLibraries); });
        return;
    }
    const auto who = plan.needSplit.size() == 1 ? session.trackName(plan.needSplit.front())
                                                : juce::String(static_cast<int>(plan.needSplit.size())) + " tracks";
    auto choice = std::make_shared<LibraryChoice>(names, session.applicationSettings().getValue("classifyLibrary"));
    classifyDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Classify Articulations")
            .withMessage(who + (plan.needSplit.size() == 1 ? " has" : " have") + " no Articulation Split. Choose a library: Clef adds the node, "
                         "loaded with it, before the instrument.")
            .withContent(choice, LibraryChoice::height).withButton("Cancel", 0).withButton("Classify", 1).withAssociatedComponent(this),
        [safe, choice, maps, parts](int result)
        {
            if (!safe || result != 1) return;
            const auto index = choice->menu.getSelectedItemIndex();
            if (!juce::isPositiveAndBelow(index, static_cast<int>(maps.size()))) return;
            safe->session.applicationSettings().setValue("classifyLibrary", maps[static_cast<size_t>(index)].library);
            safe->confirmClassify(parts, maps[static_cast<size_t>(index)]);
        });
}

void MainComponent::confirmClassify(const std::vector<juce::ValueTree>& parts, std::optional<articulationmap::Map> library)
{
    const auto plan = session.classifyPlan(parts);
    if (plan.handMadeParts == 0) { runClassify(parts, library); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto message = plan.midiParts == 1 ? juce::String("This part has articulations you drew.")
        : juce::String(plan.handMadeParts) + " of the " + juce::String(plan.midiParts) + " selected parts have articulations you drew.";
    classifyDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Replace your articulations?")
            .withMessage(message + " Classify replaces them; Undo brings them back.")
            .withButton("Cancel", 0).withButton("Replace", 1).withAssociatedComponent(this),
        [safe, parts, library](int result) { if (safe && result == 1) safe->runClassify(parts, library); });
}

void MainComponent::runClassify(const std::vector<juce::ValueTree>& parts, const std::optional<articulationmap::Map>& library)
{
    std::array<int, articulationmap::articulationCount> counts {};
    const auto result = session.classifyArticulations(parts, library ? &*library : nullptr, &counts);
    refresh();
    if (result.failed()) { style::Dialog::notify(this, "Classify Articulations", result.getErrorMessage()); return; }
    juce::Component::SafePointer<MainComponent> safe(this);
    classifyDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Articulations classified")
            .withMessage(countsText(counts) + ". Write the dynamics as velocity and CC now?")
            .withButton("Not Now", 0).withButton("Write Dynamics", 1).withAssociatedComponent(this),
        [safe](int answer) { if (safe && answer == 1) safe->showWriteDynamics(); });
}
}

namespace composer
{
bool MainComponent::canWriteDynamics() const { return canClassify(); }

void MainComponent::showWriteDynamics()
{
    if (!canWriteDynamics()) return;
    const auto parts = session.selectedParts();
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto write = [safe, parts]
    {
        if (!safe) return;
        const auto result = safe->session.writeDynamics(parts);
        safe->refresh();
        if (result.failed()) style::Dialog::notify(safe.getComponent(), "Write Dynamics", result.getErrorMessage());
    };
    const auto edited = session.dynamicsEditedParts(parts);
    if (edited == 0) { write(); return; }
    const auto message = parts.size() == 1 ? juce::String("Velocities or CC in this part were edited by hand since the last write.")
        : juce::String(edited) + " of the selected parts have velocities or CC edited by hand since the last write.";
    classifyDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Replace edited dynamics?")
            .withMessage(message + " Writing replaces them; Undo brings them back.")
            .withButton("Cancel", 0).withButton("Replace", 1).withAssociatedComponent(this),
        [write](int result) { if (result == 1) write(); });
}
}

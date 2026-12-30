// MainComponent: D93 Add Multiple Tracks.
#include "MainComponentHelpers.h"

namespace composer
{
namespace
{
// D93: Add Multiple Tracks. A view of one ProjectSession::NewTracks request; the session creates.
struct AddTracksPanel final : juce::Component
{
    AddTracksPanel(ProjectSession& s, Arrangement& a) : session(s), arrangement(a)
    {
        for (auto* label : { &typeLabel, &countLabel, &nameLabel, &colourLabel, &outputLabel, &instrumentLabel })
            addAndMakeVisible(*label);
        // D100: four kinds in one segmented row; the instrument row stays in place for MIDI only.
        type.setSelected(0);
        type.setTitle("Track type");
        type.onSelect = [this](int index) { type.setSelected(index); update(); };
        count.setRange(1, 64, 1);
        count.setValue(1, juce::dontSendNotification);
        count.setSliderStyle(juce::Slider::IncDecButtons);
        count.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 48, 24);
        count.setTitle("Number of tracks");
        name.setTitle("Base name");
        colour.setTitle("Track colour");
        colour.onClick = [this]
        {
            juce::Component::SafePointer<AddTracksPanel> safe(this);
            arrangement.chooseColour("New tracks", chosen.getAlpha() > 0 ? chosen : juce::Colours::grey,
                [safe](juce::Colour picked) { if (safe) { safe->chosen = picked; safe->update(); } });
        };
        clearColour.onClick = [this] { chosen = {}; update(); };
        output.setTitle("Output");
        output.addItem("Master", 1);
        for (const auto& bus : session.busTracks())
        {
            buses.push_back(bus);
            output.addItem(session.trackName(bus), 100 + static_cast<int>(buses.size()) - 1);
        }
        output.addItem("New bus", 2);
        output.setSelectedId(1, juce::dontSendNotification);
        folder.setTitle("Put in a new folder");
        instrument.setTitle("Instrument");
        instrument.addItem("None", 1);
        for (const auto& description : session.instruments())
        {
            instruments.add(description);
            instrument.addItem(description.name + juce::String::fromUTF8(" \xc2\xb7 ") + PluginList::formatName(description), 100 + instruments.size() - 1);
        }
        instrument.setSelectedId(1, juce::dontSendNotification);
        for (juce::Component* control : { static_cast<juce::Component*>(&type), static_cast<juce::Component*>(&count),
                                         static_cast<juce::Component*>(&name), static_cast<juce::Component*>(&colour),
                                         static_cast<juce::Component*>(&clearColour), static_cast<juce::Component*>(&output),
                                         static_cast<juce::Component*>(&folder), static_cast<juce::Component*>(&instrument),
                                         static_cast<juce::Component*>(&cancel), static_cast<juce::Component*>(&create) })
            addAndMakeVisible(*control);
        create.addShortcut(juce::KeyPress(juce::KeyPress::returnKey));
        cancel.addShortcut(juce::KeyPress(juce::KeyPress::escapeKey));
        create.onClick = [this] { if (onCreate) onCreate(); };
        cancel.onClick = [this] { if (onClose) onClose(); };
        setSize(440, 330);
        update();
    }
    ProjectSession::TrackRole role() const
    {
        return type.getSelected() == 2 ? ProjectSession::TrackRole::fx
             : type.getSelected() == 3 ? ProjectSession::TrackRole::bus : ProjectSession::TrackRole::hybrid;
    }
    bool midiKind() const { return type.getSelected() == 0; }
    ProjectSession::NewTracks request() const
    {
        ProjectSession::NewTracks result;
        result.role = role();
        result.kind = type.getSelected() == 1 ? ProjectSession::TrackKind::audio : ProjectSession::TrackKind::midi;
        result.count = static_cast<int>(count.getValue());
        result.baseName = name.getText();
        result.colour = chosen;
        result.newBus = output.getSelectedId() == 2;
        if (const int index = output.getSelectedId() - 100; juce::isPositiveAndBelow(index, static_cast<int>(buses.size())))
            result.output = buses[static_cast<size_t>(index)];
        result.folder = folder.getToggleState();
        return result;
    }
    std::optional<juce::PluginDescription> chosenInstrument() const
    {
        const int index = instrument.getSelectedId() - 100;
        if (!midiKind() || !juce::isPositiveAndBelow(index, instruments.size())) return {};
        return instruments[index];
    }
    void update()
    {
        const bool musical = role() == ProjectSession::TrackRole::hybrid;
        // Pinned FX/bus channels live outside folders and host no instrument.
        folder.setEnabled(musical);
        if (!musical) folder.setToggleState(false, juce::dontSendNotification);
        instrument.setEnabled(midiKind());
        instrument.setTooltip(midiKind() ? juce::String() : juce::String("MIDI tracks only"));
        instrumentLabel.setEnabled(midiKind());
        name.setTextToShowWhenEmpty(musical ? "Track" : role() == ProjectSession::TrackRole::fx ? "FX" : "Bus",
                                    juce::Colours::grey);
        colour.setButtonText(chosen.getAlpha() > 0 ? "Choose..." : "Default");
        colour.setColour(juce::TextButton::buttonColourId, chosen.getAlpha() > 0 ? chosen
            : getLookAndFeel().findColour(juce::TextButton::buttonColourId));
        clearColour.setEnabled(chosen.getAlpha() > 0);
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        const auto row = [&](juce::Label& label, juce::Component& field)
        {
            auto line = area.removeFromTop(28);
            area.removeFromTop(8);
            label.setBounds(line.removeFromLeft(100));
            field.setBounds(line);
            return line;
        };
        row(typeLabel, type);
        row(countLabel, count);
        row(nameLabel, name);
        auto colourLine = area.removeFromTop(28);
        area.removeFromTop(8);
        colourLabel.setBounds(colourLine.removeFromLeft(100));
        clearColour.setBounds(colourLine.removeFromRight(70));
        colourLine.removeFromRight(8);
        colour.setBounds(colourLine);
        row(outputLabel, output);
        auto folderLine = area.removeFromTop(28);
        area.removeFromTop(8);
        folder.setBounds(folderLine.withTrimmedLeft(100));
        row(instrumentLabel, instrument);
        auto buttons = area.removeFromBottom(30);
        create.setBounds(buttons.removeFromRight(100));
        buttons.removeFromRight(8);
        cancel.setBounds(buttons.removeFromRight(100));
    }
    ProjectSession& session;
    Arrangement& arrangement;
    juce::Label typeLabel { {}, "Type" }, countLabel { {}, "Count" }, nameLabel { {}, "Name" },
                colourLabel { {}, "Colour" }, outputLabel { {}, "Output" }, instrumentLabel { {}, "Instrument" };
    style::SegmentedControl type { { "MIDI", "Audio", "FX", "Bus" } };
    juce::ComboBox output, instrument;
    juce::Slider count;
    juce::TextEditor name;
    juce::TextButton colour, clearColour { "Clear" }, cancel { "Cancel" }, create { "Create" };
    juce::ToggleButton folder { "Put in a new folder" };
    juce::Colour chosen;
    std::vector<juce::ValueTree> buses;
    juce::Array<juce::PluginDescription> instruments;
    std::function<void()> onCreate, onClose;
};
}
void MainComponent::showAddTracksDialog()
{
    if (addTracksWindow && addTracksWindow->isVisible()) { addTracksWindow->toFront(true); return; }
    roll.cancelGesture();
    auto panel = std::make_unique<AddTracksPanel>(session, arrangement);
    juce::Component::SafePointer<MainComponent> safe(this);
    // Closing defers the delete: the window owns the panel whose button is calling.
    const auto close = [safe] { juce::MessageManager::callAsync([safe] { if (safe) safe->addTracksWindow.reset(); }); };
    auto* raw = panel.get();
    panel->onClose = close;
    panel->onCreate = [safe, raw, close]
    {
        if (!safe) return;
        std::vector<juce::ValueTree> created;
        const auto made = safe->session.addTracks(raw->request(), &created);
        if (safe->showResult(made))
            if (const auto description = raw->chosenInstrument())
                safe->showResult(safe->session.loadInstrument(*description, created));
        safe->refresh();
        if (made.wasOk()) close();
    };
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Add Multiple Tracks";
    options.dialogBackgroundColour = palette::background;
    options.componentToCentreAround = this;
    options.resizable = false;
    options.content.setOwned(panel.release());
    options.content->setLookAndFeel(&look);
    // Not modal: the shared colour picker opens beside it and must take clicks.
    addTracksWindow.reset(options.create());
    addTracksWindow->setVisible(true);
}
}

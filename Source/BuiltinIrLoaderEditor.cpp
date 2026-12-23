// D141: Clef IR Loader's editor (mockup UI/Mockups/D139/). Top row: the response menu (the imported folder's
// impulse responses, the loaded one ticked), previous and next, Load file… and Import folder…. The display
// shows the stored response's waveform with the Length marker; an audio file or a folder dropped anywhere on
// the editor loads or imports it. Under it, the node box with one row of knob cells.
#include "BuiltinIrLoaderPlugin.h"
#include "BuiltinFxUi.h"
#include <ComposerStyleDialog.h>

namespace composer::builtinFx
{
namespace
{
const juce::Identifier folderID { "irFolder" };

juce::Array<juce::File> responsesIn(const juce::File& folder)
{
    juce::Array<juce::File> files;
    if (!folder.isDirectory()) return files;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*.wav;*.aif;*.aiff;*.flac", juce::File::findFiles))
        files.add(entry.getFile());
    files.sort();
    return files;
}

bool isAudioFile(const juce::File& f) { return f.hasFileExtension("wav;aif;aiff;flac"); }

class WaveformDisplay final : public juce::Component
{
public:
    explicit WaveformDisplay(IrLoaderPlugin& p) : plugin(p) { setOpaque(true); }
    bool dropHighlight = false;

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.fillAll(palette::canvas);
        const auto mid = area.getCentreY();
        g.setColour(palette::grid);
        g.drawHorizontalLine(juce::roundToInt(mid), area.getX(), area.getRight());
        g.setFont(style::font(style::metrics::small));
        if (!plugin.hasResponse())
        {
            g.setColour(palette::secondary);
            g.drawText("Drop an impulse response (WAV, AIFF, FLAC) or a folder here", area, juce::Justification::centred, false);
        }
        else
        {
            const auto& peaks = plugin.overview();
            juce::Path wave;
            const auto n = static_cast<int>(peaks.size());
            const auto half = area.getHeight() * 0.45f;
            wave.startNewSubPath(area.getX(), mid);
            for (int i = 0; i < n; ++i) wave.lineTo(area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(n - 1), mid - peaks[static_cast<size_t>(i)] * half);
            for (int i = n; --i >= 0;) wave.lineTo(area.getX() + area.getWidth() * static_cast<float>(i) / static_cast<float>(n - 1), mid + peaks[static_cast<size_t>(i)] * half);
            wave.closeSubPath();
            g.setColour(palette::accent.withAlpha(0.35f));
            g.fillPath(wave);
            g.setColour(palette::accent);
            g.strokePath(wave, juce::PathStrokeType(1.0f));
            // Length: the trimmed tail darkened right of a yellow marker.
            const auto total = plugin.responseLengthSeconds();
            const auto kept = juce::jlimit(0.0, 1.0, total > 0.0 ? plugin.pLength->getCurrentValue() / total : 1.0);
            const auto x = area.getX() + area.getWidth() * static_cast<float>(kept);
            if (kept < 1.0)
            {
                g.setColour(palette::background.withAlpha(0.6f));
                g.fillRect(area.withLeft(x));
                g.setColour(style::colours::solo);
                g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
            }
            g.setColour(palette::secondary);
            g.drawText(text::seconds(static_cast<float>(total)) + "  ·  " + (plugin.responseChannels() >= 4 ? juce::String("true stereo") : plugin.responseChannels() == 2 ? juce::String("stereo") : juce::String("mono")),
                       area.reduced(8.0f, 4.0f).removeFromBottom(14.0f), juce::Justification::left, false);
        }
        if (dropHighlight)
        {
            g.setColour(palette::accent);
            g.drawRect(area, 2.0f);
        }
    }

private:
    IrLoaderPlugin& plugin;
};

class IrEditor final : public tracktion::Plugin::EditorComponent, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit IrEditor(IrLoaderPlugin& p)
        : plugin(p), display(p), bypass(p), sync(p.pPreDelaySync, "Sync"),
          note(p.pPreDelayNote, "Pre-delay", static_cast<double>(IrLoaderPlugin::defaultNote))
    {
        addAndMakeVisible(bypass);
        sync.setTooltip("Pre-delay as a note value that follows the tempo, or in milliseconds");
        addAndMakeVisible(sync);
        addChildComponent(note);
        responseMenu.setTooltip("The impulse responses of the imported folder; the loaded one is ticked");
        responseMenu.onClick = [this] { showResponseMenu(); };
        addAndMakeVisible(responseMenu);
        previous.setButtonText(juce::String::fromUTF8("\xe2\x80\xb9"));
        next.setButtonText(juce::String::fromUTF8("\xe2\x80\xba"));
        previous.setTooltip("Previous impulse response in the folder");
        next.setTooltip("Next impulse response in the folder");
        previous.onClick = [this] { step(-1); };
        next.onClick = [this] { step(1); };
        addAndMakeVisible(previous);
        addAndMakeVisible(next);
        loadButton.setButtonText(juce::String::fromUTF8("Load file\xe2\x80\xa6"));
        loadButton.onClick = [this] { choose(false); };
        importButton.setButtonText(juce::String::fromUTF8("Import folder\xe2\x80\xa6"));
        importButton.onClick = [this] { choose(true); };
        addAndMakeVisible(loadButton);
        addAndMakeVisible(importButton);
        addAndMakeVisible(display);
        const auto add = [this](tracktion::AutomatableParameter::Ptr param, const juce::String& caption, double fallback)
        {
            knobs.push_back(std::make_unique<ParameterKnob>(param, caption, fallback));
            addAndMakeVisible(*knobs.back());
        };
        add(plugin.pMix, "Mix", 0.3);
        add(plugin.pPreDelay, "Pre-delay", 0.0);
        add(plugin.pLowCut, "Low cut", 20.0);
        add(plugin.pHighCut, "High cut", 20000.0);
        add(plugin.pGain, "Gain", 0.0);
        add(plugin.pLength, "Length", IrLoaderPlugin::maximumSeconds);
        showPreDelayMode();
        setSize(760, 280);
        startTimerHz(15);
        refreshName();
    }

    bool allowWindowResizing() override { return false; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(palette::surface);
        g.setColour(palette::field);
        g.fillRoundedRectangle(nodeBox.toFloat(), 2.0f);
        g.setColour(palette::divider);
        g.drawRoundedRectangle(nodeBox.toFloat().reduced(0.5f), 2.0f, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        auto top = area.removeFromTop(24);
        bypass.setBounds(top.removeFromLeft(24));
        top.removeFromLeft(8);
        importButton.setBounds(top.removeFromRight(118));
        top.removeFromRight(6);
        loadButton.setBounds(top.removeFromRight(90));
        top.removeFromRight(12);
        previous.setBounds(top.removeFromLeft(24));
        top.removeFromLeft(2);
        responseMenu.setBounds(top.removeFromLeft(juce::jmin(320, top.getWidth() - 26)));
        top.removeFromLeft(2);
        next.setBounds(top.removeFromLeft(24));
        area.removeFromTop(8);
        display.setBounds(area.removeFromTop(120));
        area.removeFromTop(8);
        nodeBox = area;
        auto row = area.reduced(8, 8);
        // Mix, Pre-delay (milliseconds, or the note when synced, in the same cell), Sync, then the rest.
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            const auto cell = row.removeFromLeft(cellWidth).withHeight(cellHeight);
            knobs[i]->setBounds(cell);
            if (i != 1) continue;
            note.setBounds(cell);
            row.removeFromLeft(4);
            sync.setBounds(row.removeFromLeft(48).withSizeKeepingCentre(48, 22).withY(row.getY() + (knobSize - 22) / 2));
            row.removeFromLeft(8);
        }
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return files.size() == 1 && (juce::File(files[0]).isDirectory() || isAudioFile(juce::File(files[0])));
    }
    void fileDragEnter(const juce::StringArray&, int, int) override { display.dropHighlight = true; display.repaint(); }
    void fileDragExit(const juce::StringArray&) override { display.dropHighlight = false; display.repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override
    {
        display.dropHighlight = false;
        const juce::File file(files[0]);
        if (file.isDirectory()) importFolder(file);
        else load(file);
    }

private:
    juce::File folder() const
    {
        const juce::File stored(plugin.state[folderID].toString());
        return stored.isDirectory() ? stored : plugin.sourceFile().getParentDirectory();
    }

    void importFolder(const juce::File& dir)
    {
        const auto files = responsesIn(dir);
        if (files.isEmpty()) { report(juce::Result::fail("No impulse responses (WAV, AIFF, FLAC) in " + dir.getFileName() + ".")); return; }
        plugin.state.setProperty(folderID, dir.getFullPathName(), nullptr);
        load(files.getFirst());
    }

    void load(const juce::File& file)
    {
        report(plugin.loadFile(file));
        refreshName();
        display.repaint();
    }

    void step(int delta)
    {
        const auto files = responsesIn(folder());
        if (files.isEmpty()) return;
        const int at = files.indexOf(plugin.sourceFile());
        load(files[(at < 0 ? 0 : at + delta + files.size()) % files.size()]);
    }

    void choose(bool directory)
    {
        chooser = std::make_unique<juce::FileChooser>(directory ? "Import a folder of impulse responses" : "Load an impulse response",
                                                      folder(), directory ? juce::String() : juce::String("*.wav;*.aif;*.aiff;*.flac"));
        const auto flags = juce::FileBrowserComponent::openMode
                         | (directory ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles);
        chooser->launchAsync(flags, [safe = juce::Component::SafePointer<IrEditor>(this), directory](const juce::FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == juce::File()) return;
            if (directory) safe->importFolder(fc.getResult());
            else safe->load(fc.getResult());
        });
    }

    void showResponseMenu()
    {
        const auto files = responsesIn(folder());
        juce::PopupMenu menu;
        if (files.isEmpty()) menu.addItem(-1, "Import a folder to list its impulse responses", false);
        for (int i = 0; i < files.size(); ++i) menu.addItem(i + 1, files[i].getFileNameWithoutExtension(), true, files[i] == plugin.sourceFile());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&responseMenu),
            [safe = juce::Component::SafePointer<IrEditor>(this), files](int choice)
            { if (safe != nullptr && choice > 0 && choice <= files.size()) safe->load(files[choice - 1]); });
    }

    void refreshName()
    {
        const auto name = plugin.responseName();
        responseMenu.setButtonText((name.isNotEmpty() ? name : juce::String("No impulse response")) + juce::String::fromUTF8(" \xe2\x96\xbe"));
    }

    // Errors are shown as a dialog window (the project's rule), never silently dropped.
    void report(const juce::Result& result)
    {
        if (result.failed()) style::Dialog::notify(this, "Clef IR Loader", result.getErrorMessage());
    }

    void showPreDelayMode()
    {
        const bool synced = plugin.preDelaySynced();
        note.setVisible(synced);
        knobs[1]->setVisible(!synced);
    }

    void timerCallback() override
    {
        for (auto& k : knobs) k->refresh();
        note.refresh();
        sync.refresh();
        bypass.refresh();
        showPreDelayMode();
        refreshName();
        display.repaint();
    }

    IrLoaderPlugin& plugin;
    WaveformDisplay display;
    BypassButton bypass;
    ParameterToggle sync;
    ParameterKnob note;
    juce::TextButton responseMenu, previous, next, loadButton, importButton;
    std::vector<std::unique_ptr<ParameterKnob>> knobs;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> nodeBox;
};
}

std::unique_ptr<tracktion::Plugin::EditorComponent> IrLoaderPlugin::createEditor() { return std::make_unique<IrEditor>(*this); }
}

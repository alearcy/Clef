// D154: the Orchestra view in the window: opening it, its own window, and the notice over a linked part in the piano roll.
#include "MainComponent.h"
#include "OrchestraView.h"
#include "PluginWindow.h"
#include "PresetLibrary.h"

namespace composer
{
namespace
{
class OrchestraWindow final : public PluginWindow
{
public:
    OrchestraWindow(OrchestraView& view, juce::LookAndFeel& look, std::function<bool(const juce::KeyPress&)> keys, std::function<void()> closed)
        : PluginWindow("Orchestra", palette::background, std::move(keys), Size::followsInterfaceScale), onClose(std::move(closed))
    {
        setLookAndFeel(&look);
        setResizable(true, false);
        setResizeLimits(960, 560, 4000, 3000);
        setContentNonOwned(&view, false);
        centreWithSize(1360, 820);
        setVisible(true);
    }
    ~OrchestraWindow() override { clearContentComponent(); setLookAndFeel(nullptr); }
    void closeButtonPressed() override { if (onClose) onClose(); }

private:
    std::function<void()> onClose;
};
}

// In the band above the piano roll while the part it shows is linked: why it cannot be edited, and the two ways on.
class MainComponent::LinkedPartNotice final : public juce::Component
{
public:
    explicit LinkedPartNotice(MainComponent& main)
    {
        for (auto* b : { &open, &write }) addAndMakeVisible(*b);
        open.onClick = [&main] { main.showOrchestra(true); };
        write.onClick = [&main]
        {
            if (main.showResult(main.orchestra.write(main.session.selectedPart()))) main.showStatus("The part is yours to edit.");
            main.refresh();
        };
        write.setTooltip("The part stops following its source and can be edited");
        setTitle("Linked part");
    }
    static constexpr int width = 452, height = 28;
    void paint(juce::Graphics& g) override
    {
        style::drawIcon(g, style::Icon::chain, juce::Rectangle<float>(0, 6, 16, 16), palette::accent);
        g.setFont(style::font());
        g.setColour(palette::text);
        g.drawText("This part follows its source.", getLocalBounds().withTrimmedLeft(22).withRight(open.getX() - 6), juce::Justification::centredLeft, true);
    }
    void resized() override
    {
        auto area = getLocalBounds();
        write.setBounds(area.removeFromRight(108));
        area.removeFromRight(6);
        open.setBounds(area.removeFromRight(130));
    }

private:
    juce::TextButton open { "Open in Orchestra" }, write { "Write This Part" };
};

void MainComponent::createOrchestra()
{
    orchestraView = std::make_unique<OrchestraView>(session, orchestra);
    linkedNotice = std::make_unique<LinkedPartNotice>(*this);
    addChildComponent(*orchestraView);
    addChildComponent(*linkedNotice);
    addChildComponent(orchestraButton);
    orchestraButton.setTitle("Orchestra");
    orchestraButton.setClickingTogglesState(false);
    orchestraButton.onClick = [this] { if (centreView() != CentreView::orchestra) commands.invoke(command::showOrchestra); };
    orchestraView->onChanged = [this] { refresh(); };
    orchestraView->onStatus = [this](const juce::String& text, bool error) { showStatus(text, error); };
    orchestraView->onCommand = [this](int id) { commands.invoke(id); };
    orchestraView->onOpenPart = [this](const juce::ValueTree& part) { if (session.selectPart(part)) showView(CentreView::editor); };
    orchestraView->onDetach = [this]
    {
        if (centreView() == CentreView::orchestra) showView(CentreView::sequencer);
        orchestraView->setDetached(true);
        orchestraView->setVisible(true);
        // The window's button is on the call stack; closing waits for it to return.
        orchestraWindow = std::make_unique<OrchestraWindow>(*orchestraView, look, [this](const juce::KeyPress& key) { return dispatchCommandKey(key, commandContext()); },
            [safe = juce::Component::SafePointer<MainComponent>(this)] { juce::MessageManager::callAsync([safe] { if (safe) safe->attachOrchestra(); }); });
        refresh();
    };
    orchestraView->presetMenu = [this](std::function<void(const juce::ValueTree&, const juce::String&)> chosen)
    { return trackPresetMenu(std::move(chosen)); };
}
void MainComponent::attachOrchestra()
{
    if (orchestraWindow == nullptr) return;
    orchestraWindow.reset();
    orchestraView->setDetached(false);
    addChildComponent(*orchestraView);
    refresh();
    resized();
}
void MainComponent::showOrchestra(bool ofSelectedPart)
{
    if (ofSelectedPart)
        if (const auto part = session.activeArrangementPart(); part.isValid() && !showResult(orchestra.open(part))) return;
    if (!orchestra.any()) return;
    if (orchestraWindow != nullptr) { refresh(); orchestraWindow->toFront(true); return; }
    showView(CentreView::orchestra);
}
// In refresh(): the derived notes first, then what the window shows of them.
void MainComponent::syncOrchestra()
{
    orchestra.sync();
    const bool any = orchestra.any();
    if (!any && orchestraWindow != nullptr) { attachOrchestra(); return; }
    if (!any) orchestraShown = false;
    const bool docked = centreView() == CentreView::orchestra && orchestraWindow == nullptr;
    if (orchestraButton.isVisible() != any) { orchestraButton.setVisible(any); resized(); }
    orchestraButton.setToggleState(docked, juce::dontSendNotification);
    if (orchestraWindow == nullptr) orchestraView->setVisible(docked);
    if (docked) orchestraView->toFront(false);
    if (orchestraView->isVisible()) orchestraView->refresh();
}
void MainComponent::layoutLinkedNotice()
{
    const bool shown = centreView() == CentreView::editor && !audioEditorShown() && orchestra::linkOf(session.selectedPart()).linked();
    linkedNotice->setVisible(shown);
    if (!shown) return;
    // The track band is empty above the Editor, but for MIDI | AUDIO at its right end.
    const int band = arrangement.getY() + arrangement.bodyTop() - style::trackBandHeight;
    linkedNotice->setBounds(roll.getX() + 12, band + (style::trackBandHeight + style::timelineGap - LinkedPartNotice::height) / 2,
                            std::min(LinkedPartNotice::width, roll.getWidth() - 130), LinkedPartNotice::height);
    linkedNotice->toFront(false);
}
}

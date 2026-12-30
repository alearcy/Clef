// D154: the Orchestra view in the window: opening it, its own window, and the notice over a linked part in the piano roll.
#include "MainComponent.h"
#include "OrchestraView.h"
#include "PluginWindow.h"
#include "PresetLibrary.h"
#include "TranscriptionViews.h"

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
    orchestraView->libraries = [this] { return &articulationLibraryStore; };
    orchestraView->hearing = [this]
    {
        OrchestraView::Dettato d;
        if (hearing) d.pending = hearing->wanted;
        d.kept = analysisKept();
        d.running = transcriptionStrip->running();
        return d;
    };
    orchestraView->onHear = [this](const transcription::Settings& settings, bool released) { adjustHearing(settings, released); };
    orchestraView->onAdvanced = [this] { showHearingAdvanced(); };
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
        if (const auto part = session.activeArrangementPart(); part.isValid())
        {
            if (session.isAudioPart(part) && !orchestra::linkOf(part).item.isValid()) { orchestrateAudio(part); return; }
            if (!showResult(orchestra.open(part))) return;
        }
    if (!orchestra.any()) return;
    if (orchestraWindow != nullptr) { refresh(); orchestraWindow->toFront(true); return; }
    showView(CentreView::orchestra);
}

// ---- An audio source -----------------------------------------------------------------------------

namespace
{
// What Dettato is asked for an orchestra: every note on one instrument, and what the clean-up left out.
transcription::Settings forOrchestra(transcription::Settings s)
{
    s.detectInstruments = s.drums = s.tempo.set = false;
    s.leftOut = true;
    return s;
}
bool same(const transcription::Settings& a, const transcription::Settings& b) { return transcription::toText(a) == transcription::toText(b); }
}

bool MainComponent::canOrchestrate() const
{
    const auto part = session.activeArrangementPart();
    if (orchestra.openRefusal(part).isNotEmpty()) return false;
    if (!session.isAudioPart(part) || orchestra::linkOf(part).item.isValid()) return true;
    const auto region = orchestra.regionOf(part);
    return region && (!audioJobRunning() || transcriptions->hearing(part, *region) != nullptr);
}
void MainComponent::orchestrateAudio(const juce::ValueTree& part)
{
    if (const auto refusal = orchestra.openRefusal(part); refusal.isNotEmpty()) { showStatus(refusal, true); return; }
    settleHearing();
    const auto region = orchestra.regionOf(part);
    juce::Component::SafePointer<MainComponent> safe(this);
    if (const auto id = transcriptions->orchestraRecord(part, *region); id != 0) // heard in this session: no question, no new pass
    {
        const auto settings = transcriptions->find(id)->settings;
        transcriptions->decode(id, forOrchestra(settings), [safe, id, part, settings](juce::Result status, std::vector<transcription::Result> results, double)
        {
            auto* record = safe ? safe->transcriptions->find(id) : nullptr;
            if (record == nullptr || !safe->session.isAudioPart(part)) return;
            const Orchestra::Hearing heard { settings, record->parts.front().region, results.empty() ? transcription::Result {} : std::move(results.front()) };
            if (safe->showResult(status.failed() ? status : safe->orchestra.open(part, &heard))) safe->showOrchestra(false);
        });
        return;
    }
    if (audioJobRunning()) { showStatus("Another audio job is running. Orchestrate the part when it ends.", true); return; }
    auto& properties = session.applicationSettings();
    transcription::Settings initial;
    initial.detectInstruments = false;
    initial.instrument = properties.getIntValue("orchestraInstrument", 44); // String Ensemble
    auto panel = std::make_shared<TranscriptionPanel>(TranscriptionPanel::Mode::source, initial, TranscriptionPanel::Context {});
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("What is this audio?")
            .withMessage("Dettato transcribes it as one ensemble, then the Orchestra opens with its voices. No track is added and the tempo stays as it is.")
            .withWidth(720).withContent(panel, panel->preferredHeight()).withButton("Cancel", 0).withButton("Transcribe", 1)
            .withAssociatedComponent(this),
        [safe, panel, part](int result)
        {
            if (!safe || result != 1 || !safe->session.isAudioPart(part) || safe->audioJobRunning()) return;
            safe->session.applicationSettings().setValue("orchestraInstrument", panel->settings().instrument);
            safe->hearForOrchestra(part, panel->settings());
        });
}
// A network pass over the part; its result opens the orchestration, or replaces the notes of the one there is.
void MainComponent::hearForOrchestra(const juce::ValueTree& part, const transcription::Settings& settings)
{
    const auto region = orchestra.regionOf(part);
    if (!region) { showStatus("The part's audio file is missing.", true); return; }
    juce::String name;
    for (const auto& p : session.parts()) if (p.identity == part) name = p.name;
    juce::Component::SafePointer<MainComponent> safe(this);
    transcriptionStrip->start(std::make_unique<transcription::Job>(transcriptions->engine(), std::vector { *region }, forOrchestra(settings), analysisCache),
        { part }, { name }, [safe, part, settings](transcription::Record record, std::vector<transcription::Result> results)
        {
            if (!safe || results.empty()) return juce::Result::ok();
            auto& self = *safe;
            self.settleHearing();
            const Orchestra::Hearing heard { settings, record.parts.front().region, std::move(results.front()) };
            const auto item = orchestra::linkOf(part).item;
            if (item.isValid()) self.orchestra.show(item);
            const auto status = item.isValid() ? self.orchestra.hear(heard, "Transcribe Again") : self.orchestra.open(part, &heard);
            if (status.failed()) return status;
            record.settings = settings;
            record.orchestra = true;
            self.transcriptions->add(std::move(record));
            self.showOrchestra(false);
            return status;
        });
}
bool MainComponent::analysisKept()
{
    const auto& p = orchestra.picture();
    const auto region = p.audio ? orchestra.regionOf(p.source) : std::nullopt;
    return region && transcriptions->hearing(p.source, *region) != nullptr;
}
bool MainComponent::canTranscribeOrchestraAgain()
{
    const auto& p = orchestra.picture();
    return p.audio && !audioJobRunning() && !analysisKept() && orchestra.regionOf(p.source).has_value();
}
void MainComponent::transcribeOrchestraAgain()
{
    if (canTranscribeOrchestraAgain()) hearForOrchestra(orchestra.picture().source, orchestra.picture().dettato);
}
void MainComponent::adjustHearing(const transcription::Settings& settings, bool released)
{
    const auto& p = orchestra.picture();
    if (!p.audio || !analysisKept() || session.isRecording()) return;
    if (!hearing || hearing->item != p.item)
    {
        settleHearing();
        if (same(settings, p.dettato)) return;
        hearing = Hearing { p.item, settings };
    }
    hearing->changed = !same(hearing->wanted, settings) || (!hearing->waiting && !same(settings, orchestra.picture().dettato));
    hearing->wanted = settings;
    hearing->released = released;
    if (hearing->waiting) return; // its answer goes on from here
    if (hearing->changed) requestHearing();
    else if (released) { settleHearing(); refresh(); }
}
void MainComponent::requestHearing()
{
    const auto source = orchestra.picture().source;
    const auto region = orchestra.regionOf(source);
    const auto id = region ? transcriptions->orchestraRecord(source, *region) : 0;
    if (id == 0) { dropHearing(); refresh(); return; }
    hearing->waiting = true;
    hearing->changed = false;
    juce::Component::SafePointer<MainComponent> safe(this);
    transcriptions->decode(id, forOrchestra(hearing->wanted), [safe, id, asked = hearing->wanted](juce::Result status, std::vector<transcription::Result> results, double)
    {
        if (!safe || !safe->hearing) return;
        auto* record = safe->transcriptions->find(id);
        if (status.failed() || record == nullptr || results.empty())
        {
            safe->dropHearing();
            safe->refresh();
            safe->showStatus(status.failed() ? status.getErrorMessage() : juce::String("The analysis is no longer kept."), true);
            return;
        }
        safe->showHeard(asked, { asked, record->parts.front().region, std::move(results.front()) });
    });
}
void MainComponent::showHeard(const transcription::Settings& asked, const Orchestra::Hearing& heard)
{
    if (!hearing || !hearing->waiting) return;
    if (orchestra.picture().item != hearing->item) { dropHearing(); refresh(); return; }
    // The control's own drag goes on; any other gesture ends first.
    if (hearing->released && juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        juce::Timer::callAfterDelay(40, [safe = juce::Component::SafePointer<MainComponent>(this), asked, heard] { if (safe) safe->showHeard(asked, heard); });
        return;
    }
    hearing->waiting = false;
    orchestra.preview(heard);
    if (hearing->changed) requestHearing();
    else if (hearing->released) settleHearing();
    refresh();
}
bool MainComponent::dropHearing()
{
    if (!hearing) return false;
    if (hearing->waiting) transcriptions->drop();
    hearing.reset();
    orchestra.dropPreview();
    return true;
}
void MainComponent::settleHearing()
{
    if (!hearing) return;
    if (hearing->waiting) transcriptions->drop();
    hearing.reset();
    showResult(orchestra.keepPreview());
}
void MainComponent::showHearingAdvanced()
{
    if (!analysisKept() || session.isRecording()) return;
    settleHearing();
    auto panel = std::make_shared<TranscriptionPanel>(TranscriptionPanel::Mode::advanced, orchestra.picture().dettato, TranscriptionPanel::Context {});
    juce::Component::SafePointer<MainComponent> safe(this);
    std::weak_ptr<TranscriptionPanel> shown = panel;
    panel->onChange = [safe, shown] { if (auto p = shown.lock(); safe && p) safe->adjustHearing(p->settings(), false); };
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Advanced")
            .withMessage("The values of Dettato behind the controls. The voices and the linked tracks follow while you type.")
            .withWidth(720).withContent(panel, panel->preferredHeight()).withButton("Cancel", 0).withButton("Apply", 1)
            .withAssociatedComponent(this),
        [safe, panel](int result)
        {
            if (!safe) return;
            if (result == 1) safe->adjustHearing(panel->settings(), true);
            else safe->dropHearing();
            safe->refresh();
        });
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

// D146: Separate Stems in the window.
#include "MainComponent.h"
#include "StemSeparationViews.h"
#include "TranscriptionViews.h"

namespace composer
{
void MainComponent::createStemSeparation()
{
    stemStrip = std::make_unique<StemStrip>(session);
    addChildComponent(*stemStrip);
    juce::Component::SafePointer<MainComponent> safe(this);
    stemStrip->onStarted = [safe] { if (safe) { safe->resized(); safe->refresh(); } };
    stemStrip->onFinished = [safe] { if (safe) { safe->arrangement.refresh(); safe->refresh(); } };
    stemStrip->onNotice = [safe](juce::String heading, juce::String message)
    { if (safe) style::Dialog::notify(safe.getComponent(), heading, message); };
}

bool MainComponent::audioJobRunning() const { return transcriptionStrip->running() || stemStrip->running(); }

void MainComponent::cancelAudioJob()
{
    transcriptionStrip->cancel();
    stemStrip->cancel();
}

bool MainComponent::canSeparateStems() const
{
    // What else keeps a part from being separated is said when the command runs.
    const auto parts = session.selectedArrangementParts();
    return !audioJobRunning() && !session.isRecording()
        && std::any_of(parts.begin(), parts.end(), [this](const auto& part) { return session.isAudioPart(part); });
}

void MainComponent::showSeparateStems()
{
    if (!canSeparateStems()) return;
    const auto plan = session.stemPlan(session.selectedArrangementParts());
    if (plan.refusal.isNotEmpty()) { arrangement.showRefusal(juce::Desktop::getMousePosition(), plan.refusal); return; }
    auto panel = std::make_shared<StemPanel>(stems::choiceFromText(session.applicationSettings().getValue("stemChoice")));
    const auto message = plan.sources.size() == 1
        ? juce::String::fromUTF8("Demucs, built in. The stems of “") + plan.sources.front().name
            + juce::String::fromUTF8("” go on new tracks below it, and the part is muted.")
        : "Demucs, built in. The stems of the " + juce::String(plan.sources.size())
            + " selected parts go on new tracks below them, and the parts are muted.";
    juce::Component::SafePointer<MainComponent> safe(this);
    stemDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Separate Stems").withMessage(message).withWidth(520).withContent(panel, StemPanel::height)
            .withButton("Cancel", 0).withButton("Separate", 1).withAssociatedComponent(this),
        [safe, panel, sources = plan.sources](int result)
        {
            if (!safe || result != 1 || !stems::any(panel->choice())) return;
            safe->session.applicationSettings().setValue("stemChoice", stems::toText(panel->choice()));
            std::vector<audioAnalysis::Region> regions;
            for (const auto& source : sources) regions.push_back(source.region);
            const auto folder = safe->session.stemWorkFolder();
            const auto free = folder.getParentDirectory().getBytesFreeOnVolume();
            safe->stemStrip->start(std::make_unique<stems::Job>(stems::makeDemucsBackend(), std::move(regions), panel->choice(), folder, free), sources);
        });
    panel->onChange = [safe, weak = std::weak_ptr<StemPanel>(panel)]
    {
        const auto shown = weak.lock();
        if (auto* dialog = safe && shown ? safe->stemDialog.get() : nullptr)
            if (auto* button = dialog->button(1)) button->setEnabled(stems::any(shown->choice()));
    };
}
}

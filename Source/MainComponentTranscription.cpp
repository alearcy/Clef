// D131, D139: Transcribe to MIDI and Settings › Transcription.
#include "MainComponent.h"
#include "SettingsPanel.h"
#include "TranscriptionViews.h"

namespace composer
{
void MainComponent::createTranscription()
{
    // D139: a folder per project window for its analyses (each removes its files when dropped); what an earlier run
    // of Clef left is removed once, at the first window.
    const auto caches = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Caches/Clef/Transcription");
    static const bool cleaned = [&]
    {
        for (const auto& stale : caches.findChildFiles(juce::File::findDirectories, false)) stale.deleteRecursively();
        return true;
    }();
    juce::ignoreUnused(cleaned);
    analysisCache = caches.getChildFile(juce::Uuid().toString());
    transcriptionStrip = std::make_unique<TranscriptionStrip>(session);
    addChildComponent(*transcriptionStrip);
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto notice = [safe](juce::String heading, juce::String message)
    { if (safe) style::Dialog::notify(safe.getComponent(), heading, message); };
    transcriptionStrip->onStarted = [safe] { if (safe) { safe->resized(); safe->refresh(); } };
    transcriptionStrip->onFinished = [safe] { if (safe) { safe->arrangement.refresh(); safe->refresh(); } };
    transcriptionStrip->onNotice = notice;
}

bool MainComponent::canTranscribe() const
{
    return !transcriptionStrip->running() && !session.isRecording()
        && !session.audioAnalysisRegions(session.selectedArrangementParts()).empty();
}

void MainComponent::showTranscribe()
{
    if (!canTranscribe()) return;
    auto& settings = session.applicationSettings();
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    auto chooser = std::make_shared<InstrumentChooser>(settings.getValue("transcriptionInstruments"));
    const auto count = static_cast<int>(regions.size());
    const auto message = count == 1 ? juce::String("What is in this audio?")
        : "What is in this audio? The answer applies to the " + juce::String(count) + " selected parts.";
    juce::Component::SafePointer<MainComponent> safe(this);
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Transcribe to MIDI")
            .withMessage(message + juce::String::fromUTF8("\nNotes, velocity and dynamics on new tracks below the audio."))
            .withContent(chooser, InstrumentChooser::height).withButton("Cancel", 0).withButton("Transcribe", 1)
            .withAssociatedComponent(this),
        [safe, chooser, regions](int result)
        {
            if (!safe || result != 1) return;
            const auto answer = chooser->answer();
            const auto chosen = InstrumentChooser::settings(answer);
            if (!chosen) { style::Dialog::notify(safe.getComponent(), "Transcribe to MIDI", "Choose a family or one instrument."); return; }
            safe->session.applicationSettings().setValue("transcriptionInstruments", answer);
            std::vector<juce::ValueTree> parts;
            std::vector<audioAnalysis::Region> inputs;
            for (const auto& [part, region] : regions) { parts.push_back(part); inputs.push_back(region); }
            safe->transcriptionStrip->start(std::make_unique<transcription::Job>(transcription::makeDettatoBackend(),
                    std::move(inputs), *chosen, safe->analysisCache),
                std::move(parts), InstrumentChooser::label(answer));
        });
}

void MainComponent::cancelTranscription() { transcriptionStrip->cancel(); }
bool MainComponent::transcriptionRunning() const { return transcriptionStrip->running(); }

juce::File MainComponent::oldTranscriptionModels()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Clef/Models");
}

std::unique_ptr<juce::Component> MainComponent::makeTranscriptionSettings()
{
    return std::make_unique<TranscriptionSettingsPage>(oldTranscriptionModels());
}

void MainComponent::refreshTranscriptionSettings()
{
    if (auto* page = transcriptionSettingsPage()) page->refresh();
}

TranscriptionSettingsPage* MainComponent::transcriptionSettingsPage() const
{
    if (settingsWindow == nullptr) return nullptr;
    if (auto* settings = dynamic_cast<SettingsPanel*>(settingsWindow->getContentComponent()))
        return dynamic_cast<TranscriptionSettingsPage*>(settings->page());
    return nullptr;
}

}

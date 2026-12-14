// D131: Transcribe to MIDI and Settings › Transcription.
#include "MainComponent.h"
#include "SettingsPanel.h"
#include "TranscriptionViews.h"

namespace composer
{
void MainComponent::createTranscription()
{
    transcriptionStrip = std::make_unique<TranscriptionStrip>(session);
    modelDownloads = std::make_unique<ModelDownloads>();
    addChildComponent(*transcriptionStrip);
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto notice = [safe](juce::String heading, juce::String message)
    { if (safe) style::Dialog::notify(safe.getComponent(), heading, message); };
    transcriptionStrip->onStarted = [safe] { if (safe) { safe->resized(); safe->refresh(); } };
    transcriptionStrip->onFinished = [safe] { if (safe) { safe->arrangement.refresh(); safe->refresh(); } };
    transcriptionStrip->onNotice = notice;
    modelDownloads->onDone = [safe](const transcription::Model& model)
    { if (safe) safe->session.applicationSettings().setValue("transcriptionModel", juce::String(model.id)); };
    modelDownloads->onError = [notice](juce::String message) { notice("Model download failed", message); };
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
    const auto& model = transcription::modelById(settings.getValue("transcriptionModel", "medium"));
    if (!transcription::isDownloaded(model, transcription::modelFolder()))
    {
        showSettings(settingsTranscription);
        return;
    }
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    auto chooser = std::make_shared<InstrumentChooser>(settings.getValue("transcriptionInstruments"));
    const auto count = static_cast<int>(regions.size());
    const auto message = count == 1 ? juce::String("What is in this audio?")
        : "What is in this audio? The answer applies to the " + juce::String(count) + " selected parts.";
    juce::Component::SafePointer<MainComponent> safe(this);
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Transcribe to MIDI")
            .withMessage(message + juce::String::fromUTF8("\nModel: ") + model.name
                         + juce::String::fromUTF8(" · notes, velocity and a CC1 level curve on new tracks below the audio."))
            .withContent(chooser, InstrumentChooser::height).withButton("Cancel", 0).withButton("Transcribe", 1)
            .withAssociatedComponent(this),
        [safe, chooser, regions, &model](int result)
        {
            if (!safe || result != 1) return;
            const auto answer = chooser->answer();
            const auto ids = InstrumentChooser::ids(answer);
            if (ids.empty()) { style::Dialog::notify(safe.getComponent(), "Transcribe to MIDI", "Choose a family or one instrument."); return; }
            safe->session.applicationSettings().setValue("transcriptionInstruments", answer);
            std::vector<juce::ValueTree> parts;
            std::vector<audioAnalysis::Region> inputs;
            for (const auto& [part, region] : regions) { parts.push_back(part); inputs.push_back(region); }
            safe->transcriptionStrip->start(std::make_unique<transcription::Job>(transcription::makeMuscriptorBackend(),
                    transcription::modelFolder().getChildFile(model.file), std::move(inputs), ids),
                std::move(parts), InstrumentChooser::label(answer));
        });
}

void MainComponent::cancelTranscription() { transcriptionStrip->cancel(); }
bool MainComponent::transcriptionRunning() const { return transcriptionStrip->running(); }

void MainComponent::askModelLicence(const transcription::Model& model)
{
    auto link = std::make_shared<juce::HyperlinkButton>("Read the licence", juce::URL(transcription::licenceUrl));
    link->setJustificationType(juce::Justification::centredLeft);
    juce::Component::SafePointer<MainComponent> safe(this);
    juce::Component* anchor = settingsWindow ? settingsWindow->getContentComponent() : this;
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("The model is licensed for non-commercial use")
            .withMessage(juce::String("The ") + model.name + " model (" + model.size
                         + ") is downloaded from huggingface.co/DamRsn/muscriptor-gguf. It is licensed " + transcription::licenceName
                         + " by Kyutai and Mirelo: you may not use it for commercial purposes.")
            .withContent(link, 24).withButton("Cancel", 0).withButton("Accept and download", 1).withAssociatedComponent(anchor),
        [safe, link, &model](int result)
        { if (safe && result == 1) safe->modelDownloads->start(model, transcription::modelFolder()); });
}

std::unique_ptr<juce::Component> MainComponent::makeTranscriptionSettings()
{
    juce::Component::SafePointer<MainComponent> safe(this);
    TranscriptionSettingsPage::Services services;
    services.settings = &session.applicationSettings();
    services.downloads = modelDownloads.get();
    services.folder = transcription::modelFolder();
    services.download = [safe](const transcription::Model& model) { if (safe) safe->askModelLicence(model); };
    services.transcribing = [safe] { return safe && safe->transcriptionRunning(); };
    return std::make_unique<TranscriptionSettingsPage>(std::move(services));
}

TranscriptionSettingsPage* MainComponent::transcriptionSettingsPage() const
{
    if (settingsWindow == nullptr) return nullptr;
    if (auto* settings = dynamic_cast<SettingsPanel*>(settingsWindow->getContentComponent()))
        return dynamic_cast<TranscriptionSettingsPage*>(settings->page());
    return nullptr;
}

void MainComponent::cancelModelDownload() { modelDownloads->cancel(); }
bool MainComponent::modelDownloading() const { return modelDownloads->active() != nullptr; }
}

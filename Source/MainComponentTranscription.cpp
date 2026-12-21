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
    transcriptions = std::make_unique<transcription::Store>();
    transcriptionStrip = std::make_unique<TranscriptionStrip>(session);
    addChildComponent(*transcriptionStrip);
    juce::Component::SafePointer<MainComponent> safe(this);
    const auto notice = [safe](juce::String heading, juce::String message)
    { if (safe) style::Dialog::notify(safe.getComponent(), heading, message); };
    transcriptionStrip->onStarted = [safe] { if (safe) { safe->resized(); safe->refresh(); } };
    transcriptionStrip->onFinished = [safe] { if (safe) { safe->arrangement.refresh(); safe->refresh(); } };
    transcriptionStrip->onNotice = notice;
    transcriptionStrip->onKept = [safe](transcription::Record record) { if (safe) safe->transcriptions->add(std::move(record)); };
}

namespace
{
// D139: the kept transcriptions whose parts are all still in the document.
void pruneTranscriptions(transcription::Store& store, const ProjectSession& session)
{
    const auto parts = session.parts();
    const auto present = [&](const juce::ValueTree& identity)
    { return std::any_of(parts.begin(), parts.end(), [&](const auto& part) { return part.identity == identity; }); };
    store.prune([&](const transcription::Record& record)
    {
        return !record.midiParts.empty() && std::all_of(record.midiParts.begin(), record.midiParts.end(), present)
            && std::all_of(record.parts.begin(), record.parts.end(), [&](const auto& part) { return present(part.audio); });
    });
}

transcription::Record* adjustable(transcription::Store& store, const ProjectSession& session)
{
    for (const auto& part : session.selectedArrangementParts())
        if (auto* record = store.recordOf(part)) return record;
    return nullptr;
}

juce::String partName(const ProjectSession& session, const juce::ValueTree& identity)
{
    for (const auto& part : session.parts()) if (part.identity == identity) return part.name;
    return {};
}
}

bool MainComponent::canTranscribe() const
{
    return !transcriptionStrip->running() && !session.isRecording()
        && !session.audioAnalysisRegions(session.selectedArrangementParts()).empty();
}

void MainComponent::showTranscribe()
{
    if (!canTranscribe()) return;
    auto& properties = session.applicationSettings();
    const auto regions = session.audioAnalysisRegions(session.selectedArrangementParts());
    TranscriptionPanel::Context context;
    juce::StringArray names, slow;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& [part, region] : regions)
    {
        names.add(partName(session, part));
        if (const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(region.file));
            reader != nullptr && reader->sampleRate < transcription::drumSourceRate)
            slow.add(juce::String::fromUTF8("“") + names[names.size() - 1] + juce::String::fromUTF8("” was recorded at ")
                     + juce::String(juce::roundToInt(reader->sampleRate / 1000.0)) + " kHz");
    }
    context.parts = names;
    if (!slow.isEmpty()) context.drumsUnavailable = slow.joinIntoString(", ") + "; the drum model needs 40 kHz or more.";
    if (const auto meters = session.timeSignatures(); !meters.empty())
    {
        double startBeat = 0;
        bool found = false;
        for (const auto& part : session.parts())
            if (std::any_of(regions.begin(), regions.end(), [&](const auto& r) { return r.first == part.identity; })
                && (!found || part.start < startBeat)) { startBeat = part.start; found = true; }
        auto meter = meters.front();
        for (const auto& change : meters) if (change.startBeat <= startBeat + 1e-9) meter = change;
        context.numerator = meter.numerator;
        context.denominator = meter.denominator;
    }
    auto panel = std::make_shared<TranscriptionPanel>(TranscriptionPanel::Mode::transcribe,
        transcription::settingsFromText(properties.getValue("transcriptionSettings")), context);
    const auto count = static_cast<int>(regions.size());
    const auto message = count == 1 ? juce::String::fromUTF8("Dettato, built in. Notes, velocity and dynamics on new tracks below the audio.")
        : juce::String::fromUTF8("Dettato, built in. The settings apply to the ") + juce::String(count) + " selected parts.";
    juce::Component::SafePointer<MainComponent> safe(this);
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Transcribe to MIDI").withMessage(message).withWidth(720)
            .withContent(panel, panel->preferredHeight()).withButton("Cancel", 0).withButton(juce::String::fromUTF8("Transcribe ↩"), 1)
            .withAssociatedComponent(this),
        [safe, panel, regions, names](int result)
        {
            if (!safe || result != 1) return;
            const auto chosen = panel->settings();
            safe->session.applicationSettings().setValue("transcriptionSettings", transcription::toText(chosen));
            std::vector<juce::ValueTree> parts;
            std::vector<audioAnalysis::Region> inputs;
            for (const auto& [part, region] : regions) { parts.push_back(part); inputs.push_back(region); }
            safe->transcriptionStrip->start(std::make_unique<transcription::Job>(transcription::makeDettatoBackend(),
                    std::move(inputs), chosen, safe->analysisCache),
                std::move(parts), names);
        });
}

bool MainComponent::canAdjustTranscription() const
{
    // While a dialog shows (an Adjust preview has the parts out of the document) nothing is pruned.
    if (transcriptionStrip->running() || session.isRecording() || style::Dialog::frontmost() != nullptr) return false;
    pruneTranscriptions(*transcriptions, session);
    return adjustable(*transcriptions, session) != nullptr;
}

void MainComponent::showAdjustTranscription()
{
    if (!canAdjustTranscription()) return;
    auto* record = adjustable(*transcriptions, session);
    const auto id = record->id;
    auto panel = std::make_shared<TranscriptionPanel>(TranscriptionPanel::Mode::adjust, record->settings, TranscriptionPanel::Context {});
    // The preview lives in the document in an open undo step: each new one replaces it, Cancel rolls it back.
    auto writing = std::make_shared<transcription::Writing>();
    writing->step = transcription::Writing::Step::preview;
    juce::String tracks;
    for (const auto& track : record->tracks) tracks << (tracks.isEmpty() ? "" : ", ") << session.trackName(track);
    const auto edited = transcription::notesHash(record->midiParts) != record->notesHash;
    juce::String sources;
    for (const auto& part : record->parts) sources << (sources.isEmpty() ? "" : ", ") << juce::String::fromUTF8("“") << partName(session, part.audio) << juce::String::fromUTF8("”");
    const auto tempoLine = record->tempoSummary.isEmpty() ? juce::String()
        : "Tempo from this transcription, kept as it is: " + record->tempoSummary.upToFirstOccurrenceOf(".", true, false);
    const auto warning = edited ? juce::String("You edited the notes of these tracks after transcribing. Apply replaces those edits.") : juce::String();
    panel->setAdjustLines(warning, juce::String(record->noteCount) + " notes" + juce::String::fromUTF8(" · ") + tracks, tempoLine,
                          "Move a control to preview the change; nothing is kept until Apply.");
    juce::Component::SafePointer<MainComponent> safe(this);
    std::weak_ptr<TranscriptionPanel> weakPanel = panel;
    panel->onChange = [safe, id, weakPanel, writing, warning, tempoLine]
    {
        auto shown = weakPanel.lock();
        if (!safe || !shown) return;
        shown->setAdjustLines(warning, {}, tempoLine, juce::String::fromUTF8("Updating the preview…"));
        safe->transcriptions->decode(id, shown->settings(), [safe, id, weakPanel, writing, warning, tempoLine]
            (juce::Result status, std::vector<transcription::Result> results, double seconds)
        {
            auto panel = weakPanel.lock();
            auto* record = safe ? safe->transcriptions->find(id) : nullptr;
            if (!panel || !record) return;
            if (status.failed()) { panel->setAdjustLines(warning, {}, tempoLine, status.getErrorMessage()); return; }
            std::vector<std::pair<juce::ValueTree, transcription::Result>> found;
            int notes = 0;
            for (size_t i = 0; i < results.size() && i < record->parts.size(); ++i)
            {
                notes += static_cast<int>(results[i].notes.size());
                found.emplace_back(record->parts[i].audio, std::move(results[i]));
            }
            writing->settings = panel->settings();
            writing->replace = record->tracks;
            writing->warps = record->warps;
            const auto applied = safe->session.addTranscription(found, *writing);
            safe->arrangement.refresh();
            safe->refresh();
            if (applied.failed()) { panel->setAdjustLines(warning, {}, tempoLine, applied.getErrorMessage()); return; }
            juce::String tracks;
            for (const auto& track : writing->tracks) tracks << (tracks.isEmpty() ? "" : ", ") << safe->session.trackName(track);
            panel->setAdjustLines(warning, juce::String(notes) + " notes (were " + juce::String(record->noteCount) + ")"
                                  + (tracks.isEmpty() ? juce::String() : juce::String::fromUTF8(" · ") + tracks), tempoLine,
                                  "Preview updated in " + juce::String(seconds, 1) + " s.");
        });
    };
    transcriptionDialog = style::Dialog::showScopedAsync(
        style::Dialog::Options().withTitle("Adjust Transcription")
            .withMessage(juce::String(record->parts.size()) + (record->parts.size() == 1 ? " part" : " parts") + " from " + sources
                         + juce::String::fromUTF8(" · from the kept analysis, no new network pass"))
            .withWidth(720).withContent(panel, panel->preferredHeight()).withButton("Cancel", 0).withButton(juce::String::fromUTF8("Apply ↩"), 1)
            .withAssociatedComponent(this),
        [safe, id, panel, writing](int result)
        {
            if (!safe) return;
            safe->transcriptions->drop();
            auto* record = safe->transcriptions->find(id);
            const auto apply = result == 1 && writing->previewOpen;
            writing->step = apply ? transcription::Writing::Step::apply : transcription::Writing::Step::cancel;
            safe->session.addTranscription({}, *writing);
            if (apply && record != nullptr)
            {
                record->settings = panel->settings();
                record->tracks = writing->tracks;
                record->midiParts = writing->parts;
                record->notesHash = transcription::notesHash(writing->parts);
                int notes = 0;
                for (const auto& part : writing->parts) notes += static_cast<int>(safe->session.notes(part).size());
                record->noteCount = notes;
                safe->session.applicationSettings().setValue("transcriptionSettings", transcription::toText(record->settings));
            }
            safe->arrangement.refresh();
            safe->refresh();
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

#include "TranscriptionViews.h"

namespace composer
{
namespace
{
constexpr int rowHeight = 44;
}

InstrumentChooser::InstrumentChooser(const juce::String& last)
{
    for (const auto& family : transcription::families())
    {
        auto* button = familyButtons.add(new juce::TextButton(family.name));
        button->setClickingTogglesState(true);
        button->setRadioGroupId(1);
        button->setColour(juce::TextButton::buttonOnColourId, palette::content);
        button->setToggleState(last == family.name, juce::dontSendNotification);
        button->onClick = [this] { instrument.setSelectedId(1, juce::dontSendNotification); };
        addAndMakeVisible(button);
    }
    single.setText("Or one instrument", juce::dontSendNotification);
    addAndMakeVisible(single);
    instrument.setTitle("One instrument");
    instrument.addItem("None", 1);
    for (const auto& entry : transcription::instruments) instrument.addItem(entry.name, entry.id + 2);
    instrument.setSelectedId(1, juce::dontSendNotification);
    if (last.startsWith("instrument:")) instrument.setSelectedId(last.fromFirstOccurrenceOf(":", false, false).getIntValue() + 2,
                                                                 juce::dontSendNotification);
    instrument.onChange = [this]
    {
        if (instrument.getSelectedId() > 1)
            for (auto* button : familyButtons) button->setToggleState(false, juce::dontSendNotification);
    };
    addAndMakeVisible(instrument);
}

juce::String InstrumentChooser::answer() const
{
    if (instrument.getSelectedId() > 1) return "instrument:" + juce::String(instrument.getSelectedId() - 2);
    for (auto* button : familyButtons)
        if (button->getToggleState()) return button->getButtonText();
    return {};
}

std::vector<int> InstrumentChooser::ids(const juce::String& answer)
{
    if (answer.startsWith("instrument:")) return { answer.fromFirstOccurrenceOf(":", false, false).getIntValue() };
    for (const auto& family : transcription::families())
        if (answer == family.name) return family.ids;
    return {};
}

juce::String InstrumentChooser::label(const juce::String& answer)
{
    return answer.startsWith("instrument:")
        ? transcription::instrumentName(answer.fromFirstOccurrenceOf(":", false, false).getIntValue()) : answer;
}

void InstrumentChooser::resized()
{
    int x = 0, y = 0;
    for (auto* button : familyButtons)
    {
        const auto width = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), button->getButtonText()) + 28;
        if (x + width > getWidth()) { x = 0; y += 30; }
        button->setBounds(x, y, width, 26);
        x += width + 6;
    }
    single.setBounds(0, height - 28, 130, 26);
    instrument.setBounds(136, height - 28, 220, 26);
}

TranscriptionStrip::TranscriptionStrip(ProjectSession& s) : session(s)
{
    setTitle("Transcription");
    cancelButton.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton);
    setVisible(false);
}

void TranscriptionStrip::start(std::unique_ptr<transcription::Job> started, std::vector<juce::ValueTree> sources, juce::String names)
{
    job = std::move(started);
    parts = std::move(sources);
    instruments = std::move(names);
    cancelButton.setEnabled(true);
    setVisible(true);
    toFront(false);
    startTimerHz(10);
    repaint();
    if (onStarted) onStarted();
}

void TranscriptionStrip::cancel()
{
    if (!job) return;
    job->requestCancel(); // the job ends at the engine's next check; the strip stays until then
    cancelButton.setEnabled(false);
    repaint();
}

juce::String TranscriptionStrip::text() const
{
    if (!job) return {};
    if (job->wasCancelled()) return juce::String::fromUTF8("Cancelling…");
    if (job->preparing()) return juce::String::fromUTF8("Preparing the model…");
    return "Transcribing " + juce::String(job->current() + 1) + " of " + juce::String(job->count())
        + juce::String::fromUTF8(" · ") + instruments;
}

void TranscriptionStrip::timerCallback()
{
    if (!job) { stopTimer(); return; }
    const auto gone = std::none_of(parts.begin(), parts.end(), [this](const auto& part) { return session.isAudioPart(part); });
    if (gone && !job->done()) cancel();
    repaint();
    if (!job->done() || (!job->wasCancelled() && session.isRecording())) return;
    stopTimer();
    const auto finished = std::move(job);
    setVisible(false);
    juce::String heading, message;
    if (!finished->wasCancelled() && !gone)
    {
        if (finished->outcome().failed()) { heading = "Transcription failed"; message = finished->outcome().getErrorMessage(); }
        else
        {
            std::vector<std::pair<juce::ValueTree, transcription::Result>> found;
            bool any = false;
            for (size_t i = 0; i < parts.size() && i < finished->results().size(); ++i)
                if (session.isAudioPart(parts[i]))
                {
                    any = any || !finished->results()[i].notes.empty();
                    found.emplace_back(parts[i], finished->results()[i]);
                }
            if (!any)
            {
                heading = "No notes found";
                message = "The selected audio gave no " + instruments + " notes. Nothing was added to the project.";
            }
            else if (const auto result = session.addTranscription(found); result.failed())
            {
                heading = "Transcription failed";
                message = result.getErrorMessage();
            }
        }
    }
    if (onFinished) onFinished();
    if (heading.isNotEmpty() && onNotice) onNotice(heading, message);
}

void TranscriptionStrip::paint(juce::Graphics& g)
{
    g.setColour(palette::surface);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    g.setColour(palette::divider);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 4.0f, 1.0f);
    if (!job) return;
    auto area = getLocalBounds().reduced(12, 0).withTrimmedRight(100);
    g.setColour(palette::text);
    g.setFont(style::font(style::metrics::body));
    g.drawText(text(), area.removeFromLeft(300), juce::Justification::centredLeft, true);
    if (job->preparing() || job->wasCancelled()) return;
    const auto percent = area.removeFromRight(48);
    g.drawText(juce::String(juce::roundToInt(job->progress() * 100.0f)) + " %", percent, juce::Justification::centredRight, false);
    const auto groove = area.reduced(12, 0).withSizeKeepingCentre(area.getWidth() - 24, 6).toFloat();
    g.setColour(palette::background);
    g.fillRoundedRectangle(groove, 3.0f);
    g.setColour(palette::accent);
    g.fillRoundedRectangle(groove.withWidth(groove.getWidth() * job->progress()), 3.0f);
}

void TranscriptionStrip::resized()
{
    cancelButton.setBounds(getLocalBounds().reduced(8, 0).removeFromRight(88).withSizeKeepingCentre(88, 26));
}

ModelDownloads::ModelDownloads() : juce::Thread("Model download") {}
ModelDownloads::~ModelDownloads()
{
    stop.store(true);
    stopThread(-1);
}

bool ModelDownloads::start(const transcription::Model& wanted, const juce::File& target)
{
    if (model != nullptr) return false;
    stopThread(-1);
    model = &wanted;
    folder = target;
    stop.store(false);
    finished.store(false);
    fraction.store(0);
    startThread();
    startTimerHz(4);
    return true;
}

void ModelDownloads::run()
{
    result = transcription::download(*model, juce::URL(juce::String(transcription::modelSource) + model->file), folder, stop,
                                     [this](float value) { fraction.store(value); });
    finished.store(true, std::memory_order_release);
}

void ModelDownloads::timerCallback()
{
    if (!finished.load(std::memory_order_acquire)) return;
    stopTimer();
    const auto* done = std::exchange(model, nullptr);
    if (result.wasOk()) { if (onDone) onDone(*done); }
    else if (!stop.load() && onError) onError(result.getErrorMessage());
}

TranscriptionSettingsPage::TranscriptionSettingsPage(Services s) : services(std::move(s))
{
    setTitle("Transcription");
    intro.setText("Audio-to-MIDI runs on this Mac. Models are kept in ~/Library/Application Support/Clef/Models.",
                  juce::dontSendNotification);
    licence.setText(juce::String("The models are by Kyutai and Mirelo, licensed ") + transcription::licenceName
                    + ": non-commercial use only. The licence is shown before every download.", juce::dontSendNotification);
    for (auto* label : { &intro, &licence })
    {
        label->setColour(juce::Label::textColourId, palette::secondary);
        label->setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(label);
    }
    for (const auto& model : transcription::models)
    {
        auto* row = rows.add(new Row);
        row->name.setButtonText(model.name);
        row->name.setTitle(juce::String("Use the ") + model.name + " model");
        row->name.setColour(juce::TextButton::buttonOnColourId, palette::content);
        row->name.onClick = [this, &model] { select(model); };
        row->size.setText(model.size, juce::dontSendNotification);
        row->action.onClick = [this, &model]
        {
            if (services.downloads->active() == &model) services.downloads->cancel();
            else { select(model); if (canRemove()) remove(); else download(); }
        };
        for (auto* component : std::initializer_list<juce::Component*> { &row->name, &row->size, &row->state, &row->action })
            addAndMakeVisible(component);
    }
    refresh();
    startTimerHz(4);
}

const transcription::Model& TranscriptionSettingsPage::selected() const
{
    return transcription::modelById(services.settings->getValue("transcriptionModel", "medium"));
}

void TranscriptionSettingsPage::select(const transcription::Model& model)
{
    services.settings->setValue("transcriptionModel", juce::String(model.id));
    refresh();
}

bool TranscriptionSettingsPage::canDownload() const
{
    return services.downloads->active() == nullptr && !transcription::isDownloaded(selected(), services.folder);
}

bool TranscriptionSettingsPage::canRemove() const
{
    return transcription::isDownloaded(selected(), services.folder) && !(services.transcribing && services.transcribing());
}

void TranscriptionSettingsPage::download() { if (canDownload() && services.download) services.download(selected()); }

void TranscriptionSettingsPage::remove()
{
    if (canRemove()) services.folder.getChildFile(selected().file).moveToTrash();
    refresh();
}

void TranscriptionSettingsPage::refresh()
{
    const auto* active = services.downloads->active();
    for (int i = 0; i < rows.size(); ++i)
    {
        const auto& model = transcription::models[i];
        auto& row = *rows[i];
        const auto here = transcription::isDownloaded(model, services.folder);
        const auto chosen = &model == &selected();
        row.name.setToggleState(chosen, juce::dontSendNotification);
        juce::String state = here ? "Downloaded" : "Not downloaded";
        if (active == &model) state = "Downloading " + juce::String(juce::roundToInt(services.downloads->progress() * 100.0f)) + " %";
        else if (chosen && here) state << juce::String::fromUTF8(" · in use");
        row.state.setText(state, juce::dontSendNotification);
        row.action.setButtonText(active == &model ? juce::String("Cancel") : here ? juce::String("Remove") : juce::String::fromUTF8("Download…"));
        row.action.setTitle(row.action.getButtonText() + " " + model.name);
        row.action.setEnabled(active == &model || (here ? !(services.transcribing && services.transcribing()) : active == nullptr));
    }
}

void TranscriptionSettingsPage::resized()
{
    auto area = getLocalBounds().reduced(16, 8);
    intro.setBounds(area.removeFromTop(40));
    area.removeFromTop(8);
    for (auto* row : rows)
    {
        auto line = area.removeFromTop(rowHeight).withTrimmedRight(std::max(0, area.getWidth() - 620)).reduced(0, 9);
        row->name.setBounds(line.removeFromLeft(96));
        line.removeFromLeft(12);
        row->size.setBounds(line.removeFromLeft(80));
        row->action.setBounds(line.removeFromRight(110));
        row->state.setBounds(line);
    }
    area.removeFromTop(12);
    licence.setBounds(area.removeFromTop(44));
}

void TranscriptionSettingsPage::paint(juce::Graphics& g) { g.fillAll(palette::background); }
}

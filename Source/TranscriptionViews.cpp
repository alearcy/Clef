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

std::optional<transcription::Settings> InstrumentChooser::settings(const juce::String& answer)
{
    transcription::Settings result;
    if (answer.startsWith("instrument:"))
    {
        result.detectInstruments = false;
        result.instrument = answer.fromFirstOccurrenceOf(":", false, false).getIntValue();
        result.drums = result.instrument == transcription::drumKit;
        return result;
    }
    for (const auto& family : transcription::families())
        if (answer == family.name)
        {
            result.drums = answer == "Drums";
            return result;
        }
    return std::nullopt;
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
            else
            {
                juce::String tempo;
                if (const auto result = session.addTranscription(found, finished->settings(), &tempo); result.failed())
                {
                    heading = "Transcription failed";
                    message = result.getErrorMessage();
                }
                else if (tempo.isNotEmpty())
                {
                    heading = "Tempo set from the audio";
                    message = tempo;
                }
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

TranscriptionSettingsPage::TranscriptionSettingsPage(juce::File oldModels) : folder(std::move(oldModels))
{
    setTitle("Transcription");
    engine.setText(juce::String::fromUTF8("Audio-to-MIDI runs on this Mac with Dettato 2.0.1, built in: no download, "
                                          "no network."), juce::dontSendNotification);
    licence.setText("Dettato by KobiMusic is licensed", juce::dontSendNotification);
    notice.setText("The instrument grouper was trained partly on recordings licensed for non-commercial research "
                   "(MUSDB18, IRMAS).", juce::dontSendNotification);
    for (auto* label : { &engine, &licence, &notice, &old })
    {
        label->setColour(juce::Label::textColourId, label == &engine ? palette::text : palette::secondary);
        label->setMinimumHorizontalScale(1.0f);
        addAndMakeVisible(label);
    }
    licenceLink.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(licenceLink);
    removeButton.setTitle("Remove the old MuScriptor models");
    removeButton.onClick = [this] { remove(); };
    addChildComponent(removeButton);
    refresh();
}

int64_t TranscriptionSettingsPage::oldModelBytes(const juce::File& folder)
{
    int64_t total = 0;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "muscriptor*.gguf"))
        total += file.getSize();
    return total;
}

bool TranscriptionSettingsPage::removeOldModels(const juce::File& folder)
{
    bool moved = true;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "muscriptor*.gguf"))
        moved = file.moveToTrash() && moved;
    return moved;
}

void TranscriptionSettingsPage::remove()
{
    if (canRemove()) removeOldModels(folder);
    refresh();
}

void TranscriptionSettingsPage::refresh()
{
    const auto bytes = oldModelBytes(folder);
    old.setText(bytes > 0 ? "Old MuScriptor models (" + juce::File::descriptionOfSizeInBytes(bytes) + ") are no longer used."
                          : juce::String(), juce::dontSendNotification);
    removeButton.setVisible(bytes > 0);
}

void TranscriptionSettingsPage::resized()
{
    auto area = getLocalBounds().reduced(16, 8).withTrimmedRight(std::max(0, getWidth() - 652));
    engine.setBounds(area.removeFromTop(rowHeight));
    auto line = area.removeFromTop(28);
    licence.setBounds(line.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), licence.getText()) + 12));
    licenceLink.setBounds(line.removeFromLeft(100));
    notice.setBounds(area.removeFromTop(44));
    area.removeFromTop(12);
    line = area.removeFromTop(rowHeight).reduced(0, 9);
    removeButton.setBounds(line.removeFromRight(110));
    old.setBounds(line);
}

void TranscriptionSettingsPage::paint(juce::Graphics& g) { g.fillAll(palette::background); }
}

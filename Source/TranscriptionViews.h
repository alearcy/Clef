#pragma once
// D131, D139: the interface of audio-to-MIDI: the instrument question, the progress strip that owns the running job
// and Settings › Transcription. Mockup: UI/Mockups/D131/. Plain JUCE controls under the kit's
// look and feel, and the kit's Dialog.
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include "TranscriptionJob.h"
#include <ComposerStyle.h>
#include <optional>

namespace composer
{
// The dialog's body: one of the families, or one instrument. The answer is a family's name or "instrument:<id>".
// Until D139's dialog: a family detects the instruments (Drums adds the drum model); one instrument puts every note
// on it.
class InstrumentChooser final : public juce::Component
{
public:
    static constexpr int height = 100;
    explicit InstrumentChooser(const juce::String& last);
    juce::String answer() const;
    static std::optional<transcription::Settings> settings(const juce::String& answer); // none for an unknown answer
    static juce::String label(const juce::String& answer);
    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> familyButtons;
    juce::Label single;
    juce::ComboBox instrument;
};

// The bar at the bottom of the window while a transcription runs; the project stays editable. It owns the job and
// adds the result to the document. A closed or replaced document cancels the job.
class TranscriptionStrip final : public juce::Component, private juce::Timer
{
public:
    explicit TranscriptionStrip(ProjectSession&);
    void start(std::unique_ptr<transcription::Job>, std::vector<juce::ValueTree> parts, juce::String instruments);
    bool running() const { return job != nullptr; }
    void cancel();
    // Tests: one poll of the job.
    void poll() { timerCallback(); }
    std::function<void()> onStarted, onFinished; // finished: the document may have changed
    std::function<void(juce::String, juce::String)> onNotice;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String text() const;
    ProjectSession& session;
    std::unique_ptr<transcription::Job> job;
    std::vector<juce::ValueTree> parts;
    juce::String instruments;
    juce::TextButton cancelButton { "Cancel" };
};

// D139: the built-in engine, its licences, and the removal of D131's downloaded models.
class TranscriptionSettingsPage final : public juce::Component
{
public:
    // oldModels: where D131 kept its downloads.
    explicit TranscriptionSettingsPage(juce::File oldModels);
    static int64_t oldModelBytes(const juce::File& folder); // 0 when none are left
    static bool removeOldModels(const juce::File& folder);  // to the Trash
    bool canRemove() const { return oldModelBytes(folder) > 0; }
    void remove();
    void refresh();
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    juce::File folder;
    juce::Label engine, licence, notice, old;
    juce::HyperlinkButton licenceLink { "Apache-2.0", juce::URL("https://www.apache.org/licenses/LICENSE-2.0") };
    juce::TextButton removeButton { "Remove" };
};
}

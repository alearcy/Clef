#pragma once
// D131, D139: the interface of audio-to-MIDI: the instrument question, the progress strip that owns the running job
// and Settings › Transcription. Mockup: UI/Mockups/D131/. Plain JUCE controls under the kit's
// look and feel, and the kit's Dialog.
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include "TranscriptionJob.h"
#include "TranscriptionStore.h"
#include <ComposerStyle.h>
#include <optional>

namespace composer
{
// D139: the Transcribe to MIDI dialog's body, and Adjust Transcription's (Mockup UI/Mockups/D139/, boards 1–3):
// Instruments, Notes with the macros and the folded Advanced values, Tempo. Adjust shows Notes only, with the
// preview's lines. The settings are the truth; every control shows them and a moved control changes them.
class TranscriptionPanel final : public juce::Component
{
public:
    enum class Mode { transcribe, adjust };
    struct Context
    {
        juce::StringArray parts;             // the selected audio parts' names, for the tempo source
        juce::String drumsUnavailable;       // why Drums cannot run, or empty
        int numerator = 4, denominator = 4;  // the meter at the first part's start
    };
    static constexpr int width = 688;        // the 720 box less its padding
    TranscriptionPanel(Mode, const transcription::Settings&, Context);
    ~TranscriptionPanel() override;
    const transcription::Settings& settings() const { return current; }
    void setSettings(const transcription::Settings&);
    std::function<void()> onChange;          // a control moved (Adjust previews it)
    int preferredHeight() const;
    void setAdvancedOpen(bool);
    bool advancedOpen() const { return advanced; }
    void reset();                            // the model's defaults for the notes
    // Adjust: the lines under the controls.
    void setAdjustLines(const juce::String& warning, const juce::String& counts, const juce::String& tempo, const juce::String& status);
    // For tests: 0 Sensitivity, 1 Note length, 2 Shortest note, 3 Drum sensitivity, as their value labels read.
    juce::String macroText(int which) const;
    juce::String tempoText() const;
    int cleanupShown() const;
    juce::TextEditor* advancedField(int index);
    juce::Slider& sensitivitySlider();
    void resized() override;

private:
    struct Content;
    std::unique_ptr<Content> content;
    juce::Viewport viewport;
    Mode mode;
    Context context;
    transcription::Settings current;
    bool advanced = false;
    int shownHeight = 0; // the height last given to the dialog
    void fitHeight();
    void refresh();
    void changed();
    int layOut(bool place);
};

// The bar at the bottom of the window while a transcription runs; the project stays editable. It owns the job and
// adds the result to the document. A closed or replaced document cancels the job.
class TranscriptionStrip final : public juce::Component, private juce::Timer
{
public:
    explicit TranscriptionStrip(ProjectSession&);
    // names: the parts' names, for the progress line.
    void start(std::unique_ptr<transcription::Job>, std::vector<juce::ValueTree> parts, juce::StringArray names);
    bool running() const { return job != nullptr; }
    void cancel();
    // Tests: one poll of the job.
    void poll() { timerCallback(); }
    std::function<void()> onStarted, onFinished; // finished: the document may have changed
    std::function<void(juce::String, juce::String)> onNotice;
    std::function<void(transcription::Record)> onKept; // D139: what Adjust needs, once the result joined the project
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::String text() const;
    ProjectSession& session;
    std::unique_ptr<transcription::Job> job;
    std::vector<juce::ValueTree> parts;
    juce::StringArray names;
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
    juce::Label intro, names[4], values[4], notice, old, oldPath;
    juce::HyperlinkButton licenceLink { "Licence", juce::URL("https://www.apache.org/licenses/LICENSE-2.0") };
    juce::TextButton removeButton { "Remove" };
};
}

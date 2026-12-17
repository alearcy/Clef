#pragma once
// D131: the interface of audio-to-MIDI: the instrument question, the progress strip that owns the running job,
// the model downloads and Settings › Transcription. Mockup: UI/Mockups/D131/. Plain JUCE controls under the kit's
// look and feel, and the kit's Dialog.
#include "ComposerTheme.h"
#include "ProjectSession.h"
#include "TranscriptionJob.h"
#include "TranscriptionModels.h"
#include <ComposerStyle.h>

namespace composer
{
// The dialog's body: one of the families, or one instrument. The answer is a family's name or "instrument:<id>".
class InstrumentChooser final : public juce::Component
{
public:
    static constexpr int height = 100;
    explicit InstrumentChooser(const juce::String& last);
    juce::String answer() const;
    static std::vector<int> ids(const juce::String& answer); // empty for an unknown answer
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

// One download at a time; it goes on when the Settings window closes.
class ModelDownloads final : private juce::Thread, private juce::Timer
{
public:
    ModelDownloads();
    ~ModelDownloads() override;
    bool start(const transcription::Model&, const juce::File& folder);
    void cancel() { stop.store(true); }
    const transcription::Model* active() const { return model; }
    float progress() const { return fraction.load(); }
    std::function<void(const transcription::Model&)> onDone;
    std::function<void(juce::String)> onError;

private:
    void run() override;
    void timerCallback() override;
    const transcription::Model* model = nullptr;
    juce::File folder;
    juce::Result result { juce::Result::ok() };
    std::atomic<bool> stop { false }, finished { false };
    std::atomic<float> fraction { 0 };
};

class TranscriptionSettingsPage final : public juce::Component, private juce::Timer
{
public:
    struct Services
    {
        juce::PropertiesFile* settings = nullptr;
        ModelDownloads* downloads = nullptr;
        juce::File folder;
        std::function<void(const transcription::Model&)> download; // asks for the licence first
        std::function<bool()> transcribing;
    };
    explicit TranscriptionSettingsPage(Services);
    const transcription::Model& selected() const;
    bool canDownload() const;
    bool canRemove() const;
    void download();
    void remove();
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    void timerCallback() override { refresh(); }
    void refresh();
    void select(const transcription::Model&);
    Services services;
    struct Row
    {
        juce::TextButton name, action;
        juce::Label size, state;
    };
    juce::OwnedArray<Row> rows;
    juce::Label intro, licence;
};
}

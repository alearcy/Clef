#pragma once
// D131, D146: the bar at the bottom of the window while an audio job (transcription, stem separation) runs; the project
// stays editable. The kind of job owns it and adds its result to the document. A closed document cancels the job.
#include "ComposerTheme.h"
#include <functional>

namespace composer
{
class JobStrip : public juce::Component, private juce::Timer
{
public:
    explicit JobStrip(const juce::String& title);
    bool running() const { return state().running; }
    void cancel(); // the job ends at the engine's next check; the strip stays until then
    // Tests: one poll of the job.
    void poll() { timerCallback(); }
    style::motion::Sheen& backgroundLight() { return light; }
    std::function<void()> onStarted, onFinished; // finished: the document may have changed
    std::function<void(juce::String, juce::String)> onNotice; // heading, message
    void paint(juce::Graphics&) override;
    void resized() override;

protected:
    struct State { bool running = false, done = false, cancelled = false, preparing = false; float progress = 0; };
    struct Notice { juce::String heading, message; };
    virtual State state() const = 0;
    virtual juce::String text() const = 0;       // what the running job does
    virtual void requestCancel() = 0;
    virtual bool gone() const = 0;               // no part is left to add the result to
    virtual bool recording() const = 0;          // a result waits for the end of a recording
    // Takes the finished job away and, with `add`, puts its result in the document. A notice without a heading is none.
    virtual Notice finish(bool add) = 0;
    void started();

private:
    void timerCallback() override;
    juce::TextButton cancelButton { "Cancel" };
    style::motion::Sheen light { *this, 2400.0 }; // D147: crosses the whole strip while the job works
};
}

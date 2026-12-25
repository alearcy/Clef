#pragma once
// D146: the body of the Separate Stems dialog and the strip of its running job. Mockup: UI/Mockups/D146/.
#include "JobStrip.h"
#include "ProjectSession.h"
#include "StemSeparation.h"
#include <ComposerStyle.h>

namespace composer
{
// The six stems as checkboxes, and what the choice makes.
class StemPanel final : public juce::Component
{
public:
    explicit StemPanel(const stems::Choice&);
    static constexpr int height = 258;
    const stems::Choice& choice() const { return current; }
    std::function<void()> onChange;
    juce::ToggleButton& box(stems::Stem stem) { return boxes[static_cast<size_t>(stem)]; }
    juce::String summary() const;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    stems::Choice current;
    std::array<juce::ToggleButton, stems::stemCount> boxes;
    std::array<juce::Label, stems::stemCount> notes;
};

class StemStrip final : public JobStrip
{
public:
    explicit StemStrip(ProjectSession&);
    void start(std::unique_ptr<stems::Job>, std::vector<stems::Source>);

private:
    State state() const override;
    juce::String text() const override;
    void requestCancel() override;
    bool gone() const override;
    bool recording() const override;
    Notice finish(bool add) override;
    ProjectSession& session;
    std::unique_ptr<stems::Job> job;
    std::vector<stems::Source> sources;
};
}

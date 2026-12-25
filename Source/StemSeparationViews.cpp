#include "StemSeparationViews.h"

namespace composer
{
namespace
{
constexpr int captionHeight = 22, rowHeight = 28, gap = 16, summaryHeight = 34;
static_assert(captionHeight + rowHeight * stems::stemCount + gap + 1 + gap + summaryHeight <= StemPanel::height);
constexpr int boxWidth = 16, textInset = 5; // as the kit draws a checkbox
}

StemPanel::StemPanel(const stems::Choice& choice) : current(choice)
{
    setTitle("Separate Stems");
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto stem = static_cast<stems::Stem>(i);
        auto& box = boxes[i];
        box.setButtonText(stems::nameOf(stem));
        box.setTitle(stems::nameOf(stem));
        box.setToggleState(current[i], juce::dontSendNotification);
        box.setMouseClickGrabsKeyboardFocus(false); // Return stays the dialog's
        box.onClick = [this, i]
        {
            current[i] = boxes[i].getToggleState();
            repaint();
            if (onChange) onChange();
        };
        addAndMakeVisible(box);
        const auto note = stem == stems::Stem::piano ? "· the weakest stem of the model"
                        : stem == stems::Stem::other ? "· strings, brass, woodwinds, synths: all the rest, together" : "";
        notes[i].setText(juce::String::fromUTF8(note), juce::dontSendNotification);
        notes[i].setFont(style::font());
        notes[i].setColour(juce::Label::textColourId, palette::secondary);
        notes[i].setBorderSize({});
        notes[i].setInterceptsMouseClicks(false, false); // the whole row is the checkbox
        if (*note != 0) { box.setDescription(notes[i].getText()); addAndMakeVisible(notes[i]); }
    }
}

juce::String StemPanel::summary() const
{
    const auto tracks = stems::tracksOf(current);
    if (!stems::any(current)) return "Choose at least one stem.";
    if (tracks.size() == stems::stemCount && current[static_cast<size_t>(stems::Stem::other)] && !tracks.contains("Rest"))
        return "6 new tracks. Together they sound like the original.";
    juce::StringArray left;
    for (int i = 0; i < stems::stemCount; ++i)
        if (!current[static_cast<size_t>(i)]) left.add(stems::nameOf(static_cast<stems::Stem>(i)));
    const auto last = left[left.size() - 1];
    left.remove(left.size() - 1);
    const auto count = tracks.size() - 1;
    return juce::String(tracks.size()) + " new tracks: " + juce::String(count) + (count == 1 ? " stem" : " stems") + " and Rest, with "
        + (left.isEmpty() ? last : left.joinIntoString(", ") + " and " + last) + (left.isEmpty() ? " in it" : " in one track")
        + ". Together they sound like the original.";
}

void StemPanel::paint(juce::Graphics& g)
{
    auto area = getLocalBounds();
    style::paintSectionHeading(g, area.removeFromTop(captionHeight), "Stems");
    area.removeFromTop(rowHeight * stems::stemCount + gap);
    g.setColour(palette::divider);
    g.fillRect(area.removeFromTop(1));
    area.removeFromTop(gap);
    juce::AttributedString text;
    text.append(summary(), style::font(static_cast<float>(style::metrics::body) + 1.0f), palette::secondary); // the dialog's message
    text.setWordWrap(juce::AttributedString::byWord);
    text.draw(g, area.toFloat());
}

void StemPanel::resized()
{
    auto area = getLocalBounds().withTrimmedTop(captionHeight);
    for (size_t i = 0; i < boxes.size(); ++i)
    {
        const auto row = area.removeFromTop(rowHeight);
        boxes[i].setBounds(row);
        const auto name = juce::GlyphArrangement::getStringWidthInt(style::font(), boxes[i].getButtonText());
        notes[i].setBounds(row.withTrimmedLeft(boxWidth + textInset + name + 6));
    }
}

StemStrip::StemStrip(ProjectSession& s) : JobStrip("Stem separation"), session(s) {}

void StemStrip::start(std::unique_ptr<stems::Job> toRun, std::vector<stems::Source> parts)
{
    job = std::move(toRun);
    sources = std::move(parts);
    started();
}

JobStrip::State StemStrip::state() const
{
    if (!job) return {};
    return { true, job->done(), job->wasCancelled(), job->preparing(), job->progress() };
}

void StemStrip::requestCancel() { job->requestCancel(); }
bool StemStrip::recording() const { return session.isRecording(); }
bool StemStrip::gone() const
{
    return std::none_of(sources.begin(), sources.end(), [this](const auto& source) { return session.isAudioPart(source.part); });
}

juce::String StemStrip::text() const
{
    const auto index = static_cast<size_t>(job->current());
    return "Separating " + juce::String(index + 1) + " of " + juce::String(sources.size()) + juce::String::fromUTF8(" · ")
        + sources[index].name + juce::String::fromUTF8(" · Finding stems");
}

JobStrip::Notice StemStrip::finish(bool add)
{
    const auto finished = std::move(job);
    if (!add) return {};
    if (finished->outcome().failed()) return { "Stems not separated", finished->outcome().getErrorMessage() + " Nothing was changed." };
    juce::StringArray skipped;
    if (const auto result = session.addStems(sources, finished->choice(), finished->results(), skipped); result.failed())
        return { "Stems not separated", result.getErrorMessage() + " Nothing was changed." };
    if (skipped.isEmpty()) return {};
    for (auto& name : skipped) name = juce::String::fromUTF8("“") + name + juce::String::fromUTF8("”");
    return { static_cast<size_t>(skipped.size()) == sources.size() ? "Stems not separated" : "Some stems were not added",
             skipped.joinIntoString(", ") + (skipped.size() == 1 ? " was" : " were")
             + " deleted or changed while the stems were being separated. Nothing was added for " + (skipped.size() == 1 ? "it." : "them.") };
}
}

#include "BounceDialog.h"

namespace composer
{
namespace
{
constexpr int padX = 20, padTop = 18, padBottom = 16, rowH = 22, gap = 14, labelW = 76, labelGap = 12, captionW = 250;
using Signal = ProjectSession::BounceSignal;

int textWidth(const juce::Font& font, const juce::String& text) { return juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(font, text))); }

int captionHeight(const juce::String& text)
{
    juce::AttributedString string;
    string.append(text, style::font(11.0f), palette::secondary);
    juce::TextLayout layout;
    layout.createLayout(string, static_cast<float>(captionW));
    return juce::roundToInt(std::ceil(layout.getHeight()));
}
}

BounceDialog::BounceDialog(Settings initial, std::function<ProjectSession::BouncePlan(const Settings&)> plan)
    : current(initial), planFor(std::move(plan))
{
    setTitle("Bounce in Place");
    setWantsKeyboardFocus(true);
    const juce::StringArray destinations { "Replace part", "New track" }, signals { "Instrument", "Post-insert", "Post-fader" };
    for (int i = 0; i < 2; ++i)
    {
        auto& b = destinationButtons[static_cast<size_t>(i)];
        b.setButtonText(destinations[i]);
        b.onClick = [this, i] { current.newTrack = i == 1; refresh(); };
        addAndMakeVisible(b);
    }
    destinationButtons[0].setTooltip("Audio in place of each part, on its own track");
    destinationButtons[1].setTooltip("A new audio track directly below; the source parts are muted");
    for (int i = 0; i < 3; ++i)
    {
        auto& b = signalButtons[static_cast<size_t>(i)];
        b.setButtonText(signals[i]);
        b.onClick = [this, i] { current.signal = static_cast<Signal>(i); refresh(); };
        addAndMakeVisible(b);
    }
    tail.setRange(0.0, 30.0, 0.1);
    style::makeValueSlider(tail, 2.0);
    tail.setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, rowH);
    tail.setSkewFactorFromMidPoint(5.0);
    tail.setTitle("Tail");
    tail.setTooltip("Seconds rendered after each part, kept as far as they are audible");
    tail.textFromValueFunction = [](double v) { return juce::String(v, 1) + " s"; };
    tail.valueFromTextFunction = [](const juce::String& t) { return t.retainCharacters("0123456789.").getDoubleValue(); };
    tail.onValueChange = [this] { current.tailSeconds = tail.getValue(); };
    addAndMakeVisible(tail);
    cancel.setButtonText("Cancel");
    cancel.onClick = [this] { if (onCancel) onCancel(); };
    addAndMakeVisible(cancel);
    bounce.setButtonText(juce::String::fromUTF8("Bounce \xe2\x86\xa9"));
    bounce.setColour(juce::TextButton::buttonColourId, palette::content);
    bounce.onClick = [this] { if (onBounce) onBounce(current); };
    addAndMakeVisible(bounce);
    refresh();
}

void BounceDialog::setSettings(const Settings& settings)
{
    current = settings;
    refresh();
}

void BounceDialog::refresh()
{
    const auto shown = current.effectiveSignal();
    for (int i = 0; i < 2; ++i) destinationButtons[static_cast<size_t>(i)].setToggleState((i == 1) == current.newTrack, juce::dontSendNotification);
    for (int i = 0; i < 3; ++i)
    {
        auto& b = signalButtons[static_cast<size_t>(i)];
        const bool available = current.newTrack || i == 0;
        b.setToggleState(static_cast<int>(shown) == i, juce::dontSendNotification);
        b.setEnabled(available);
        b.setTooltip(available ? juce::String()
                               : juce::String("Post-insert and Post-fader need New track: on the same track the audio would pass through the inserts again."));
    }
    tail.setValue(current.tailSeconds, juce::dontSendNotification);
    caption = !current.newTrack ? "Only the instrument is printed. Inserts, fader, pan and sends stay live on the track."
            : shown == Signal::instrument ? "Only the instrument is printed. Inserts, fader, pan and sends are copied to the new track."
            : shown == Signal::postInsert ? "Instrument and inserts are printed. Fader, pan and sends are copied to the new track."
                                          : "Instrument, inserts, fader and pan are printed. The new track starts at 0 dB, centred.";
    sendsNote = current.newTrack && shown == Signal::postFader;
    const auto plan = planFor ? planFor(current) : ProjectSession::BouncePlan();
    const auto parts = static_cast<int>(plan.targets.size());
    summary = juce::String(parts) + (parts == 1 ? " part on " : " parts on ") + juce::String(plan.tracks) + (plan.tracks == 1 ? " track" : " tracks");
    skipped = plan.skipped.isEmpty() ? juce::String() : "Skipped: " + plan.skipped.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "));
    bounce.setEnabled(parts > 0);
    bounce.setTooltip(parts > 0 ? juce::String() : plan.refusal);
    const auto before = height;
    resized();
    repaint();
    if (height != before && onHeightChanged) onHeightChanged();
}

void BounceDialog::resized()
{
    labels.clear();
    const int controlsX = padX + labelW + labelGap;
    int y = padTop + rowH;
    skippedArea = {};
    if (skipped.isNotEmpty())
    {
        skippedArea = { padX, y + 2, width - 2 * padX, 16 };
        y += 18;
    }
    y += gap;
    const auto choices = [&](juce::TextButton* buttons, size_t count)
    {
        int x = controlsX;
        for (size_t i = 0; i < count; ++i)
        {
            const auto w = textWidth(style::font(), buttons[i].getButtonText()) + 24;
            buttons[i].setBounds(x, y, w, rowH);
            x += w + 4;
        }
    };
    labels.push_back({ "Destination", y });
    choices(destinationButtons.data(), destinationButtons.size());
    y += rowH + gap;
    labels.push_back({ "Signal", y });
    choices(signalButtons.data(), signalButtons.size());
    y += rowH + 6;
    captionArea = { controlsX, y, captionW, captionHeight(caption) };
    y = captionArea.getBottom();
    noteArea = {};
    if (sendsNote)
    {
        noteArea = { controlsX, y + 6, textWidth(style::font(11.0f), "Sends are not copied.") + 16, 20 };
        y = noteArea.getBottom();
    }
    y += gap;
    labels.push_back({ "Tail", y });
    tail.setBounds(controlsX, y, 168, rowH);
    y += rowH + gap + 4;
    const auto bounceW = textWidth(style::font(), bounce.getButtonText()) + 28;
    bounce.setBounds(width - padX - bounceW, y, bounceW, rowH);
    cancel.setBounds(bounce.getX() - 6 - 68, y, 68, rowH);
    height = y + rowH + padBottom;
}

void BounceDialog::paint(juce::Graphics& g)
{
    g.fillAll(palette::surface);
    g.setColour(palette::text);
    g.setFont(style::font(style::metrics::heading).boldened());
    g.drawText("Bounce in Place", padX, padTop, 200, rowH, juce::Justification::centredLeft, false);
    g.setColour(palette::secondary);
    g.setFont(style::font(11.0f));
    g.drawText(summary, width - padX - 160, padTop, 160, rowH, juce::Justification::centredRight, false);
    if (!skippedArea.isEmpty())
    {
        g.setColour(palette::danger);
        g.drawText(skipped, skippedArea, juce::Justification::centredLeft, true);
    }
    g.setFont(style::font());
    g.setColour(palette::secondary);
    for (const auto& [text, y] : labels) g.drawText(text, padX, y, labelW, rowH, juce::Justification::centredLeft, false);
    juce::AttributedString string;
    string.append(caption, style::font(11.0f), palette::secondary);
    juce::TextLayout layout;
    layout.createLayout(string, static_cast<float>(captionArea.getWidth()));
    layout.draw(g, captionArea.toFloat());
    if (!noteArea.isEmpty())
    {
        g.setColour(palette::field);
        g.fillRoundedRectangle(noteArea.toFloat(), 2.0f);
        g.setColour(palette::text);
        g.setFont(style::font(11.0f));
        g.drawText("Sends are not copied.", noteArea, juce::Justification::centred, false);
    }
}

bool BounceDialog::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey) { if (onCancel) onCancel(); return true; }
    if (key == juce::KeyPress::returnKey) { if (bounce.isEnabled()) bounce.triggerClick(); return true; }
    return false;
}
}

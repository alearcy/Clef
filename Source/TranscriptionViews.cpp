#include "TranscriptionViews.h"

namespace composer
{
namespace
{
constexpr int rowHeight = 44;
}

namespace
{
using transcription::Settings;
// The Advanced values: name, range, whole number or threshold, and where each lives in the settings.
struct Field { const char* name; double low, high; bool whole; double Settings::* real; int Settings::* count; };
const Field fields[] {
    { "Onset threshold", 0.01, 0.99, false, &Settings::onset, nullptr },
    { "Second-voice threshold", 0.01, 0.99, false, &Settings::secondVoice, nullptr },
    { "Frame threshold", 0.01, 0.99, false, &Settings::frame, nullptr },
    { "Offset threshold", 0.01, 0.99, false, &Settings::offset, nullptr },
    { "Frames below frame threshold", 1, 20, true, nullptr, &Settings::lowFrames },
    { "Onset suppression (frames)", 1, 20, true, nullptr, &Settings::suppression },
    { "Offset search start (frames)", 1, 20, true, nullptr, &Settings::offsetStart },
    { "Smallest track (notes)", 1, 500, true, nullptr, &Settings::smallestTrack },
    { "Repairer keep", 0.01, 0.99, false, &Settings::keep, nullptr },
    { "Repairer insert", 0.01, 0.99, false, &Settings::insert, nullptr },
    { "Drum threshold", 0.01, 0.99, false, &Settings::drumThreshold, nullptr },
    { "Drum peak gap (frames)", 1, 20, true, nullptr, &Settings::drumGap } };
constexpr int fieldCount = static_cast<int>(std::size(fields));
const juce::StringArray meters { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "9/8", "12/8" };

juce::String fieldText(const Settings& s, const Field& f)
{
    return f.whole ? juce::String(s.*(f.count)) : juce::String(s.*(f.real), 2);
}
}

struct TranscriptionPanel::Content final : juce::Component
{
    std::vector<int> lines; // section dividers
    juce::Label instrumentsCaption, notesCaption, tempoCaption, instrumentHint, single, drumsHint, advancedNote,
        tempoSummary, warning, counts, tempoLine, status;
    style::SegmentedControl instrumentMode { { "Detect instruments", "One instrument" } };
    juce::OwnedArray<juce::TextButton> familyButtons;
    juce::ComboBox instrument;
    juce::ToggleButton drums { "Drums" }, twoVoices { "Second voice per key" }, tempoOn { "Set the project tempo from this audio" },
        roundWhole { "Round to whole BPM" }, warp { "Warp audio to the grid" };
    juce::Label sliderNames[4], sliderValues[4], cleanupName, voicesName, sourceName, modeName, meterName, warpHint;
    juce::Slider sliders[4];
    style::SegmentedControl cleanup { { "Off", "Gentle", "Standard", "Strong" } };
    style::DisclosureGlyphButton disclosure;
    juce::TextButton advancedButton { "Advanced" }, resetButton { "Reset" };
    juce::Label fieldNames[fieldCount];
    juce::TextEditor fieldEditors[fieldCount];
    juce::ComboBox source, meter;
    style::SegmentedControl tempoMode { { "Follow the audio", "Constant", "Sections" } };

    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::divider);
        for (const auto y : lines) g.fillRect(0, y, getWidth(), 1);
    }
};

TranscriptionPanel::TranscriptionPanel(Mode m, const transcription::Settings& initial, Context c)
    : content(std::make_unique<Content>()), mode(m), context(std::move(c)), current(initial)
{
    auto& k = *content;
    setTitle(mode == Mode::adjust ? "Adjust Transcription" : "Transcribe to MIDI");
    viewport.setViewedComponent(content.get(), false);
    viewport.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport);
    const auto label = [&](juce::Label& l, const juce::String& text, bool secondary = false)
    {
        l.setText(text, juce::dontSendNotification);
        l.setColour(juce::Label::textColourId, secondary ? palette::secondary : palette::text);
        l.setFont(style::font(style::metrics::body));
        l.setBorderSize({});
        l.setMinimumHorizontalScale(1.0f);
        k.addAndMakeVisible(l);
    };
    for (auto* caption : { &k.instrumentsCaption, &k.notesCaption, &k.tempoCaption })
    {
        label(*caption, caption == &k.instrumentsCaption ? "INSTRUMENTS" : caption == &k.notesCaption ? "NOTES" : "TEMPO", true);
        caption->setFont(style::font(style::metrics::small).boldened());
    }
    label(k.instrumentHint, {}, true);
    label(k.single, "Or one instrument");
    label(k.drumsHint, {}, true);
    label(k.advancedNote, "Frames are 20 ms. A value edited by hand shows its macro as Custom; Reset restores the model's defaults.", true);
    label(k.tempoSummary, {}, true);
    label(k.warning, {}, false);
    k.warning.setColour(juce::Label::textColourId, palette::danger);
    label(k.counts, {});
    label(k.tempoLine, {}, true);
    label(k.status, {}, true);
    for (auto* l : { &k.tempoSummary, &k.advancedNote, &k.warning, &k.tempoLine, &k.drumsHint, &k.instrumentHint })
        l->setJustificationType(juce::Justification::topLeft);

    k.instrumentMode.onSelect = [this](int i) { current.detectInstruments = i == 0; changed(); };
    k.addAndMakeVisible(k.instrumentMode);
    for (const auto& family : transcription::families())
    {
        auto* button = k.familyButtons.add(new juce::TextButton(family.name));
        button->setColour(juce::TextButton::buttonOnColourId, palette::content);
        button->onClick = [this, program = family.program] { current.instrument = program; changed(); };
        k.addAndMakeVisible(button);
    }
    k.instrument.setTitle("One instrument");
    for (const auto& entry : transcription::instruments)
        if (entry.id != transcription::drumKit) k.instrument.addItem(entry.name, entry.id + 1);
    k.instrument.onChange = [this] { if (content->instrument.getSelectedId() > 0) { current.instrument = content->instrument.getSelectedId() - 1; changed(); } };
    k.addAndMakeVisible(k.instrument);
    k.drums.onClick = [this] { current.drums = content->drums.getToggleState(); changed(); };
    k.addAndMakeVisible(k.drums);

    const char* names[] { "Sensitivity", "Note length", "Shortest note", "Drum sensitivity" };
    for (int i = 0; i < 4; ++i)
    {
        label(k.sliderNames[i], names[i]);
        label(k.sliderValues[i], {});
        k.sliderValues[i].setJustificationType(juce::Justification::centredRight);
        auto& slider = k.sliders[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        slider.setTitle(names[i]);
        if (i == 2) slider.setRange(0, 250, 10); else slider.setRange(0, 100, 1);
        slider.onValueChange = [this, i]
        {
            const auto v = content->sliders[i].getValue();
            const auto p = juce::roundToInt(v);
            if (i == 0) { current.onset = transcription::macros::onset(p); current.secondVoice = transcription::macros::secondVoice(p); }
            if (i == 1) current.frame = transcription::macros::frame(p);
            if (i == 2) current.shortestNote = v / 1000.0;
            if (i == 3) current.drumThreshold = transcription::macros::drum(p);
            changed();
        };
        k.addAndMakeVisible(slider);
    }
    label(k.cleanupName, "Clean-up");
    k.cleanup.onSelect = [this](int i)
    {
        current.repair = i > 0;
        if (i > 0) { current.keep = transcription::macros::cleanupKeep[i]; current.insert = transcription::macros::cleanupInsert[i]; }
        changed();
    };
    k.addAndMakeVisible(k.cleanup);
    label(k.voicesName, "Two notes on one key");
    k.twoVoices.onClick = [this] { current.twoVoices = content->twoVoices.getToggleState(); changed(); };
    k.addAndMakeVisible(k.twoVoices);

    k.disclosure.onClick = [this] { setAdvancedOpen(!advanced); };
    k.advancedButton.onClick = [this] { setAdvancedOpen(!advanced); };
    k.advancedButton.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    k.resetButton.onClick = [this] { reset(); };
    k.resetButton.setTitle("Reset the notes settings to the model's defaults");
    for (auto* component : std::initializer_list<juce::Component*> { &k.disclosure, &k.advancedButton, &k.resetButton })
        k.addAndMakeVisible(component);
    for (int i = 0; i < fieldCount; ++i)
    {
        label(k.fieldNames[i], fields[i].name);
        auto& editor = k.fieldEditors[i];
        editor.setTitle(fields[i].name);
        editor.setInputRestrictions(6, fields[i].whole ? "0123456789" : "0123456789.");
        editor.setJustification(juce::Justification::centredLeft);
        editor.onTextChange = [this, i]
        {
            const auto text = content->fieldEditors[i].getText();
            const auto& f = fields[i];
            const auto v = text.getDoubleValue();
            if (text.isEmpty() || v < f.low || v > f.high) return; // kept until the value is valid
            if (f.whole) current.*(f.count) = juce::roundToInt(v); else current.*(f.real) = v;
            changed();
        };
        editor.onFocusLost = [this] { refresh(); };
        editor.onReturnKey = [this] { refresh(); };
        k.addChildComponent(k.fieldNames[i]);
        k.addChildComponent(editor);
    }

    label(k.sourceName, "Tempo source");
    label(k.modeName, "Mode");
    label(k.meterName, "Meter");
    label(k.warpHint, juce::String::fromUTF8("· warp markers on every beat; Reset Warp removes them"), true);
    k.tempoOn.onClick = [this] { current.tempo.set = content->tempoOn.getToggleState(); changed(); };
    k.source.setTitle("Tempo source");
    k.source.addItem("Strongest beat (automatic)", 1);
    for (int i = 0; i < context.parts.size(); ++i) k.source.addItem(context.parts[i], i + 2);
    k.source.onChange = [this] { current.tempo.source = content->source.getSelectedId() - 2; changed(); };
    k.tempoMode.onSelect = [this](int i) { current.tempo.mode = static_cast<tempoAnalysis::Mode>(i); changed(); };
    k.meter.setTitle("Meter");
    auto meterItems = meters;
    const auto own = juce::String(context.numerator) + "/" + juce::String(context.denominator);
    if (!meterItems.contains(own)) meterItems.add(own);
    k.meter.addItemList(meterItems, 1);
    k.meter.onChange = [this]
    {
        const auto text = content->meter.getText();
        current.tempo.numerator = text.upToFirstOccurrenceOf("/", false, false).getIntValue();
        current.tempo.denominator = text.fromFirstOccurrenceOf("/", false, false).getIntValue();
        changed();
    };
    k.roundWhole.onClick = [this] { current.tempo.roundWhole = content->roundWhole.getToggleState(); changed(); };
    k.warp.onClick = [this] { current.tempo.warp = content->warp.getToggleState(); changed(); };
    for (auto* component : std::initializer_list<juce::Component*> { &k.tempoOn, &k.source, &k.tempoMode, &k.meter, &k.roundWhole, &k.warp })
        k.addAndMakeVisible(component);
    // The meter is the part's (D43); a stored one from another project does not apply.
    current.tempo.numerator = context.numerator;
    current.tempo.denominator = context.denominator;
    if (current.tempo.source >= context.parts.size()) current.tempo.source = -1;
    if (context.drumsUnavailable.isNotEmpty()) current.drums = false;
    if (!current.detectInstruments && current.instrument == transcription::drumKit) current.instrument = 0;
    refresh();
    shownHeight = preferredHeight();
    setSize(width, shownHeight);
}

TranscriptionPanel::~TranscriptionPanel() { viewport.setViewedComponent(nullptr, false); }

void TranscriptionPanel::setSettings(const transcription::Settings& s)
{
    current = s;
    refresh();
}

void TranscriptionPanel::fitHeight()
{
    const auto height = preferredHeight();
    if (height == shownHeight) return;
    shownHeight = height;
    if (auto* dialog = style::Dialog::containing(this)) dialog->setContentHeight(height);
    resized();
}

void TranscriptionPanel::changed()
{
    refresh();
    fitHeight();
    if (onChange) onChange();
}

void TranscriptionPanel::reset()
{
    transcription::Settings defaults;
    auto s = current;
    s.onset = defaults.onset; s.offset = defaults.offset; s.frame = defaults.frame; s.secondVoice = defaults.secondVoice;
    s.twoVoices = defaults.twoVoices; s.lowFrames = defaults.lowFrames; s.suppression = defaults.suppression;
    s.offsetStart = defaults.offsetStart; s.repair = defaults.repair; s.keep = defaults.keep; s.insert = defaults.insert;
    s.shortestNote = defaults.shortestNote; s.smallestTrack = defaults.smallestTrack; s.drumThreshold = defaults.drumThreshold;
    s.drumGap = defaults.drumGap;
    current = s;
    for (auto& editor : content->fieldEditors) editor.giveAwayKeyboardFocus();
    changed();
}

void TranscriptionPanel::setAdvancedOpen(bool open)
{
    advanced = open;
    refresh();
    fitHeight(); // the settings are unchanged: no preview
}

void TranscriptionPanel::refresh()
{
    using namespace transcription;
    auto& k = *content;
    const auto& s = current;
    k.instrumentMode.setSelected(s.detectInstruments ? 0 : 1);
    k.instrumentHint.setText(s.detectInstruments ? juce::String("One MIDI track per instrument found, named with its General MIDI name.")
                             : "Every note on one track named " + instrumentName(s.instrument) + "; the grouper does not run.",
                             juce::dontSendNotification);
    const auto& all = families();
    for (int i = 0; i < k.familyButtons.size(); ++i)
    {
        const auto& ids = all[static_cast<size_t>(i)].ids;
        const auto lit = std::find(ids.begin(), ids.end(), s.instrument) != ids.end()
            && std::none_of(all.begin(), all.begin() + i, [&](const auto& f) { return std::find(f.ids.begin(), f.ids.end(), s.instrument) != f.ids.end(); });
        k.familyButtons[i]->setToggleState(lit, juce::dontSendNotification);
    }
    k.instrument.setSelectedId(s.instrument + 1, juce::dontSendNotification);
    k.drums.setToggleState(s.drums, juce::dontSendNotification);
    k.drums.setEnabled(context.drumsUnavailable.isEmpty());
    k.drumsHint.setText(context.drumsUnavailable.isNotEmpty() ? "Unavailable: " + context.drumsUnavailable
                        : juce::String::fromUTF8("· drum-kit model, adds a Drums track"), juce::dontSendNotification);

    const int percents[] { macros::percentOf(s.onset, macros::onset), macros::percentOf(s.frame, macros::frame), 0,
                           macros::percentOf(s.drumThreshold, macros::drum) };
    for (int i : { 0, 1, 3 })
    {
        if (percents[i] >= 0) k.sliders[i].setValue(percents[i], juce::dontSendNotification);
        k.sliderValues[i].setText(percents[i] >= 0 ? juce::String(percents[i]) + " %" : juce::String("Custom"), juce::dontSendNotification);
    }
    k.sliders[2].setValue(s.shortestNote * 1000.0, juce::dontSendNotification);
    k.sliderValues[2].setText(s.shortestNote <= 0 ? juce::String("Off") : juce::String(juce::roundToInt(s.shortestNote * 1000.0)) + " ms",
                              juce::dontSendNotification);
    k.cleanup.setSelected(macros::cleanupOf(s));
    k.twoVoices.setToggleState(s.twoVoices, juce::dontSendNotification);
    k.disclosure.setOpen(advanced);
    for (int i = 0; i < fieldCount; ++i)
        if (!k.fieldEditors[i].hasKeyboardFocus(true)) k.fieldEditors[i].setText(fieldText(s, fields[i]), false);

    const auto& t = s.tempo;
    k.tempoOn.setToggleState(t.set, juce::dontSendNotification);
    k.source.setSelectedId(t.source + 2, juce::dontSendNotification);
    k.tempoMode.setSelected(static_cast<int>(t.mode));
    k.meter.setText(juce::String(t.numerator) + "/" + juce::String(t.denominator), juce::dontSendNotification);
    k.roundWhole.setToggleState(t.roundWhole, juce::dontSendNotification);
    k.warp.setToggleState(t.warp, juce::dontSendNotification);
    const auto follow = t.mode == tempoAnalysis::Mode::follow;
    for (auto* component : std::initializer_list<juce::Component*> { &k.source, &k.tempoMode, &k.meter, &k.sourceName, &k.modeName, &k.meterName })
        component->setEnabled(t.set);
    for (auto* component : std::initializer_list<juce::Component*> { &k.roundWhole, &k.warp, &k.warpHint })
        component->setEnabled(t.set && !follow);
    juce::String summary;
    if (!t.set) summary = "The tempo map stays as it is; the notes keep their real times.";
    else
    {
        summary = follow ? juce::String("A tempo point per beat, lightly smoothed: the grid follows every drift; the audio is not warped")
                         : (t.mode == tempoAnalysis::Mode::constant ? juce::String("One tempo for the whole range")
                                                                    : juce::String("Constant stretches, with a change only where the tempo really moves"))
                               + (t.roundWhole ? ", rounded to a whole BPM when the beats stay within 30 ms" : "")
                               + (t.warp ? "; the audio is warped onto the grid and the notes follow it"
                                         : "; the audio is untouched, so the notes stay at their real times");
        summary << ". The parts move less than a bar so the first downbeat lands on a bar line; the result names the tempo found.";
    }
    k.tempoSummary.setText(summary, juce::dontSendNotification);
}

void TranscriptionPanel::setAdjustLines(const juce::String& warning, const juce::String& counts, const juce::String& tempo, const juce::String& status)
{
    auto& k = *content;
    k.warning.setText(warning, juce::dontSendNotification);
    k.counts.setText(counts, juce::dontSendNotification);
    k.tempoLine.setText(tempo, juce::dontSendNotification);
    k.status.setText(status, juce::dontSendNotification);
    fitHeight();
}

juce::String TranscriptionPanel::macroText(int which) const { return content->sliderValues[juce::jlimit(0, 3, which)].getText(); }
juce::String TranscriptionPanel::tempoText() const { return content->tempoSummary.getText(); }
int TranscriptionPanel::cleanupShown() const { return content->cleanup.getSelected(); }
juce::TextEditor* TranscriptionPanel::advancedField(int index) { return index >= 0 && index < fieldCount ? &content->fieldEditors[index] : nullptr; }
juce::Slider& TranscriptionPanel::sensitivitySlider() { return content->sliders[0]; }

int TranscriptionPanel::preferredHeight() const { return const_cast<TranscriptionPanel*>(this)->layOut(false); }

void TranscriptionPanel::resized()
{
    viewport.setBounds(getLocalBounds());
    const auto height = layOut(false);
    content->setSize(getWidth() - (height > getHeight() ? viewport.getScrollBarThickness() : 0), height);
    layOut(true);
}

int TranscriptionPanel::layOut(bool place)
{
    auto& k = *content;
    const int w = place ? k.getWidth() : width;
    constexpr int row = 26, gap = 8, nameWidth = 150, valueWidth = 70;
    int y = 0;
    if (place) k.lines.clear();
    const auto put = [&](juce::Component& c, juce::Rectangle<int> r, bool visible = true)
    {
        if (!place) return;
        c.setVisible(visible);
        if (visible) c.setBounds(r);
    };
    const auto hide = [&](std::initializer_list<juce::Component*> components)
    { if (place) for (auto* c : components) c->setVisible(false); };
    const auto textHeight = [&](const juce::Label& l, int textWidth)
    {
        if (l.getText().isEmpty()) return 0;
        juce::AttributedString text;
        text.append(l.getText(), l.getFont());
        text.setWordWrap(juce::AttributedString::byWord);
        juce::TextLayout laid;
        laid.createLayout(text, static_cast<float>(textWidth));
        return static_cast<int>(std::ceil(laid.getHeight())) + 2;
    };
    const auto caption = [&](juce::Label& l) { put(l, { 0, y, w, 16 }); y += 16 + gap; };
    const auto divider = [&] { y += 4; if (place) k.lines.push_back(y); y += 12; };
    const auto adjust = mode == Mode::adjust;

    if (adjust)
    {
        const auto h = textHeight(k.warning, w);
        put(k.warning, { 0, y, w, h }, h > 0);
        if (h > 0) y += h + gap;
    }
    else hide({ &k.warning });

    if (!adjust)
    {
        caption(k.instrumentsCaption);
        put(k.instrumentMode, { 0, y, 340, 24 });
        y += 24 + gap;
        const auto one = !current.detectInstruments;
        {
            const auto h = std::max(18, textHeight(k.instrumentHint, w));
            put(k.instrumentHint, { 0, y, w, h });
            y += h + gap;
        }
        int x = 0;
        for (auto* button : k.familyButtons)
        {
            const auto bw = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), button->getButtonText()) + 24;
            if (x + bw > w) { x = 0; if (one) y += row + 6; }
            put(*button, { x, y, bw, row }, one);
            x += bw + 6;
        }
        if (one)
        {
            y += row + 6;
            put(k.single, { 0, y, 130, row });
            put(k.instrument, { 136, y, 240, row });
            y += row + gap;
        }
        else hide({ &k.single, &k.instrument });
        const auto drumsWidth = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), "Drums") + 34;
        const auto h = std::max(row - 5, textHeight(k.drumsHint, w - drumsWidth));
        put(k.drums, { 0, y, drumsWidth, row });
        put(k.drumsHint, { drumsWidth, y + 5, w - drumsWidth, h });
        y += h + 5;
        divider();
    }
    else
        hide({ &k.instrumentsCaption, &k.instrumentMode, &k.instrumentHint, &k.single, &k.instrument, &k.drums, &k.drumsHint });
    if (adjust) for (auto* button : k.familyButtons) if (place) button->setVisible(false);

    caption(k.notesCaption);
    const auto sliderRow = [&](int i, bool visible)
    {
        put(k.sliderNames[i], { 0, y, nameWidth, row }, visible);
        put(k.sliders[i], { nameWidth, y, w - nameWidth - valueWidth - gap, row }, visible);
        put(k.sliderValues[i], { w - valueWidth, y, valueWidth, row }, visible);
        if (visible) y += row + 4;
    };
    sliderRow(0, true);
    sliderRow(1, true);
    sliderRow(2, true);
    put(k.cleanupName, { 0, y, nameWidth, row });
    put(k.cleanup, { nameWidth, y + 1, 360, 24 });
    y += row + 4;
    put(k.voicesName, { 0, y, nameWidth, row });
    put(k.twoVoices, { nameWidth, y, 240, row });
    y += row + 4;
    sliderRow(3, current.drums && !adjust);
    put(k.disclosure, { 0, y + 5, 16, 16 });
    const auto advancedWidth = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), "Advanced") + 12;
    put(k.advancedButton, { 16, y, advancedWidth, row });
    put(k.resetButton, { 16 + advancedWidth + 8, y, 80, row });
    y += row;
    if (advanced)
    {
        y += gap;
        const int columnWidth = (w - 24) / 2, fieldWidth = 72;
        for (int i = 0; i < fieldCount; ++i)
        {
            const int x = (i % 2) * (columnWidth + 24), top = y + (i / 2) * (row + 4);
            put(k.fieldNames[i], { x, top, columnWidth - fieldWidth - gap, row });
            put(k.fieldEditors[i], { x + columnWidth - fieldWidth, top + 1, fieldWidth, 24 });
        }
        y += ((fieldCount + 1) / 2) * (row + 4);
        const auto h = textHeight(k.advancedNote, w);
        put(k.advancedNote, { 0, y, w, h });
        y += h;
    }
    else if (place)
    {
        for (auto& l : k.fieldNames) l.setVisible(false);
        for (auto& e : k.fieldEditors) e.setVisible(false);
        k.advancedNote.setVisible(false);
    }

    if (!adjust)
    {
        divider();
        caption(k.tempoCaption);
        put(k.tempoOn, { 0, y, 320, row });
        y += row + 4;
        put(k.sourceName, { 0, y, nameWidth, row });
        put(k.source, { nameWidth, y, 300, row });
        y += row + 4;
        put(k.modeName, { 0, y, nameWidth, row });
        put(k.tempoMode, { nameWidth, y + 1, 400, 24 });
        y += row + 4;
        put(k.meterName, { 0, y, nameWidth, row });
        put(k.meter, { nameWidth, y, 100, row });
        y += row + 4;
        put(k.roundWhole, { nameWidth, y, 240, row });
        y += row;
        const auto warpWidth = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), k.warp.getButtonText()) + 34;
        put(k.warp, { nameWidth, y, warpWidth, row });
        put(k.warpHint, { nameWidth + warpWidth, y, w - nameWidth - warpWidth, row });
        y += row + gap;
        const auto h = textHeight(k.tempoSummary, w);
        put(k.tempoSummary, { 0, y, w, h });
        y += h;
        hide({ &k.counts, &k.tempoLine, &k.status });
    }
    else
    {
        hide({ &k.tempoCaption, &k.tempoOn, &k.sourceName, &k.source, &k.modeName, &k.tempoMode, &k.meterName, &k.meter,
               &k.roundWhole, &k.warp, &k.warpHint, &k.tempoSummary });
        divider();
        put(k.counts, { 0, y, w, 20 });
        y += 22;
        if (const auto h = textHeight(k.tempoLine, w); h > 0) { put(k.tempoLine, { 0, y, w, h }); y += h + 2; }
        else hide({ &k.tempoLine });
        put(k.status, { 0, y, w, 20 });
        y += 20;
    }
    return y;
}

TranscriptionStrip::TranscriptionStrip(ProjectSession& s) : session(s)
{
    setTitle("Transcription");
    cancelButton.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton);
    setVisible(false);
}

void TranscriptionStrip::start(std::unique_ptr<transcription::Job> started, std::vector<juce::ValueTree> sources, juce::StringArray partNames)
{
    job = std::move(started);
    parts = std::move(sources);
    names = std::move(partNames);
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
    if (job->preparing()) return juce::String::fromUTF8("Preparing the model for this Mac…");
    const char* stages[] { "Reading the audio", "Finding notes", "Cleaning up", "Detecting instruments", "Tempo" };
    const auto index = job->current();
    return "Transcribing " + juce::String(index + 1) + " of " + juce::String(job->count())
        + juce::String::fromUTF8(" · ") + names[index] + juce::String::fromUTF8(" · ")
        + stages[static_cast<int>(job->stage())];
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
                message = "The selected audio gave no notes with these settings. Nothing was added to the project. "
                          "Raising Sensitivity may help.";
            }
            else
            {
                transcription::Writing writing;
                writing.settings = finished->settings();
                if (const auto result = session.addTranscription(found, writing); result.failed())
                {
                    heading = "Transcription failed";
                    message = result.getErrorMessage();
                }
                else
                {
                    if (writing.tempoSummary.isNotEmpty())
                    {
                        heading = "Tempo set from the audio";
                        message = writing.tempoSummary;
                    }
                    if (onKept)
                    {
                        transcription::Record record;
                        record.settings = writing.settings;
                        for (size_t i = 0; i < parts.size() && i < finished->results().size() && i < finished->analyses().size()
                                            && i < finished->audio().size(); ++i)
                            record.parts.push_back({ parts[i], finished->regions()[i], finished->analyses()[i], finished->audio()[i],
                                                     finished->results()[i].beats });
                        record.tracks = writing.tracks;
                        record.midiParts = writing.parts;
                        record.warps = writing.warps;
                        record.tempoSummary = writing.tempoSummary;
                        record.notesHash = transcription::notesHash(writing.parts);
                        for (const auto& part : writing.parts) record.noteCount += static_cast<int>(session.notes(part).size());
                        onKept(std::move(record));
                    }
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
    const auto set = [this](juce::Label& label, const juce::String& text, juce::Colour colour)
    {
        label.setText(text, juce::dontSendNotification);
        label.setColour(juce::Label::textColourId, colour);
        label.setFont(style::font(style::metrics::body));
        label.setMinimumHorizontalScale(1.0f);
        label.setJustificationType(juce::Justification::topLeft);
        addAndMakeVisible(label);
    };
    set(intro, "Audio-to-MIDI runs on this Mac with Dettato, built into Clef. Nothing to download.", palette::text);
    const char* rowNames[] { "Engine", "Model revisions", "Runs on", "Licence" };
    const juce::String rowValues[] {
        juce::String::fromUTF8("Dettato 2.0.1 · transcriber, repairer, instrument grouper, drum-kit model"),
        juce::String::fromUTF8("kobimusic/dettato @ a0d1e354 · -evidence @ 5633f28e · -grouper @ 5a94cea2 · -drums @ 97801f23"),
        "Core ML (Apple GPU and Neural Engine), the CPU when it is unavailable",
        "Apache-2.0, KobiMusic" };
    for (int i = 0; i < 4; ++i)
    {
        set(names[i], rowNames[i], palette::secondary);
        set(values[i], rowValues[i], palette::text);
    }
    set(notice, "The instrument grouper was trained partly on recordings licensed for non-commercial research (MUSDB18, IRMAS). "
                "The orchestral drum model is not included for the same reason.", palette::secondary);
    set(old, {}, palette::text);
    set(oldPath, juce::String::fromUTF8("~/Library/Application Support/Clef/Models · they move to the Trash"), palette::secondary);
    licenceLink.setJustificationType(juce::Justification::centredLeft);
    licenceLink.setFont(style::font(style::metrics::body), false, juce::Justification::centredLeft);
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
    for (auto* component : std::initializer_list<juce::Component*> { &old, &oldPath, &removeButton }) component->setVisible(bytes > 0);
}

void TranscriptionSettingsPage::resized()
{
    auto area = getLocalBounds().reduced(16, 12).withTrimmedRight(std::max(0, getWidth() - 680));
    intro.setBounds(area.removeFromTop(24));
    area.removeFromTop(8);
    for (int i = 0; i < 4; ++i)
    {
        auto line = area.removeFromTop(24);
        names[i].setBounds(line.removeFromLeft(130));
        if (i == 3)
        {
            const auto text = juce::GlyphArrangement::getStringWidthInt(style::font(style::metrics::body), values[i].getText()) + 12;
            values[i].setBounds(line.removeFromLeft(text));
            licenceLink.setBounds(line.removeFromLeft(90).translated(0, -3));
        }
        else values[i].setBounds(line);
    }
    area.removeFromTop(8);
    notice.setBounds(area.removeFromTop(40));
    area.removeFromTop(12);
    auto line = area.removeFromTop(44);
    removeButton.setBounds(line.removeFromRight(100).withSizeKeepingCentre(100, 24));
    old.setBounds(line.removeFromTop(22));
    oldPath.setBounds(line);
}

void TranscriptionSettingsPage::paint(juce::Graphics& g) { g.fillAll(palette::background); }
}

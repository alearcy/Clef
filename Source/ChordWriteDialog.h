#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// D06.2: Write chords to track. The panel edits a copy of the document's write settings (voicing
// and rhythm) over a live preview of the real voicing; the owner (ChordWriter) stores them and
// writes on Write. Return writes, Escape cancels.
class ChordWritePanel final : public juce::Component
{
public:
    ChordWritePanel(ProjectSession& s, juce::ValueTree t, std::vector<chord::Event> e)
        : session(s), track(std::move(t)), events(chord::sorted(std::move(e))), value(s.chordWriteSettings()),
          remembered(value.trackPerVoice), hasTrack(track.isValid() && trackKind::isMidi(track))
    {
        // D68: without a MIDI track the chords can only go to new tracks, one per voice.
        if (!hasTrack) { track = {}; value.trackPerVoice = true; }
        setTitle("Write chords to track");
        setDescription("Choose the voicing and the rhythm; the preview shows the notes that will be written. "
                       "Return writes, Escape cancels.");
        static const juce::StringArray spreads { "Close", "Drop-2", "Drop-3", "Drop-2+4", "Open" };
        static const juce::StringArray rhythms { "Sustain", "1/1", "1/2", "1/4", "1/8", "1/16" };
        inversion.onSelect = [this](int i) { value.inversion = i; changed(); };
        inversion.setTitle("Inversion");
        addAndMakeVisible(inversion);
        for (int i = 0; i < spreads.size(); ++i)
            add(spreadButtons, spreads[i], [this, i] { value.spread = static_cast<chord::Spread>(i); changed(); });
        topButton.setTitle("Top note");
        topButton.onClick = [this] { showTopMenu(); };
        bassButton.setTitle("Bass octave");
        bassButton.onClick = [this] { showBassMenu(); };
        voiceLeading.onClick = [this] { value.voiceLeading = voiceLeading.getToggleState(); changed(); };
        separateBass.onClick = [this] { value.separateBass = separateBass.getToggleState(); changed(); };
        doubleRoot.onClick = [this] { value.doubleRoot = doubleRoot.getToggleState(); changed(); };
        trackPerVoice.onClick = [this] { value.trackPerVoice = trackPerVoice.getToggleState(); remembered = value.trackPerVoice; changed(); };
        trackPerVoice.setEnabled(hasTrack);
        for (int i = 0; i < rhythms.size(); ++i)
            add(rhythmButtons, rhythms[i], [this, i] { value.rhythm = static_cast<chord::RhythmValue>(i); changed(); });
        feel.onSelect = [this](int i) { value.feel = static_cast<chord::Feel>(i); changed(); };
        feel.setTitle("Rhythm feel");
        const auto number = [this](juce::Slider& slider, int low, int high, const juce::String& name, const juce::String& suffix)
        {
            slider.setRange(low, high, 1);
            slider.setSliderStyle(juce::Slider::IncDecButtons);
            slider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 52, 22);
            slider.setTextValueSuffix(suffix);
            slider.setTitle(name);
            addAndMakeVisible(slider);
        };
        number(gate, 1, 100, "Gate", " %");
        number(velocity, 1, 127, "Velocity", {});
        gate.onValueChange = [this] { value.gate = static_cast<int>(gate.getValue()); changed(); };
        velocity.onValueChange = [this] { value.velocity = static_cast<int>(velocity.getValue()); changed(); };
        for (juce::Component* c : { static_cast<juce::Component*>(&topButton), static_cast<juce::Component*>(&bassButton),
                                    static_cast<juce::Component*>(&voiceLeading), static_cast<juce::Component*>(&separateBass),
                                    static_cast<juce::Component*>(&doubleRoot), static_cast<juce::Component*>(&feel),
                                    static_cast<juce::Component*>(&trackPerVoice),
                                    static_cast<juce::Component*>(&cancelButton), static_cast<juce::Component*>(&writeButton) })
            addAndMakeVisible(*c);
        writeButton.setColour(juce::TextButton::buttonColourId, palette::content);
        writeButton.addShortcut(juce::KeyPress(juce::KeyPress::returnKey));
        cancelButton.addShortcut(juce::KeyPress(juce::KeyPress::escapeKey));
        writeButton.onClick = [this] { if (onWrite) onWrite(); };
        cancelButton.onClick = [this] { if (onCancel) onCancel(); };
        setSize(640, 498);
        changed();
    }
    std::function<void()> onCancel, onWrite;
    const chord::WriteSettings& settings() const { return value; }
    // What the document remembers: a choice forced by a missing track is not the composer's.
    chord::WriteSettings rememberedSettings() const { auto s = value; s.trackPerVoice = remembered; return s; }
    void setSettings(const chord::WriteSettings& s) { value = chord::clamped(s); changed(); }
    const juce::ValueTree& targetTrack() const { return track; }
    const std::vector<chord::Event>& chords() const { return events; }
    // The line under the preview: what the write does to the track's parts.
    juce::String outcome() const
    {
        const auto [from, to] = chord::span(events);
        const auto range = barsText(from, to);
        if (value.trackPerVoice)
        {
            std::vector<chord::HeldNote> held;
            for (const auto& n : chord::render(events, value)) held.push_back({ n.start, n.start + n.length, n.pitch });
            const int voices = chord::splitVoices(held).voices;
            return "Creates " + juce::String(voices) + (voices == 1 ? " track " : " tracks ")
                + (track.isValid() ? "below " + session.trackName(track) : juce::String("at the end")) + ", " + range;
        }
        const auto target = session.chordWriteTarget(track, from, to);
        if (!target.part.isValid()) return "Creates a part over " + range;
        const auto name = juce::String::fromUTF8("\xe2\x80\x9c") + target.partName + juce::String::fromUTF8("\xe2\x80\x9d");
        return target.extends ? "Extends " + name + " to cover " + range : "Writes into " + name + ", " + range;
    }
    juce::String barsText(double from, double to) const
    {
        const auto first = session.barsInRange(from, from + 1.0e-3), last = session.barsInRange(std::max(from, to - 1.0e-3), to);
        if (first.empty() || last.empty()) return "the range";
        return first.front().number == last.front().number ? "bar " + juce::String(first.front().number)
            : "bars " + juce::String(first.front().number) + juce::String::fromUTF8("\xe2\x80\x93") + juce::String(last.front().number);
    }

    void paint(juce::Graphics& g) override
    {
        const auto [from, to] = chord::span(events);
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText("Write chords to track", 16, 12, 220, 20, juce::Justification::centredLeft);
        juce::StringArray names;
        for (const auto& e : events) names.add(chord::name(e.chord, session.scaleAt(e.start)));
        g.setColour(palette::secondary);
        g.setFont(11.0f);
        g.drawText((track.isValid() ? session.trackName(track) : juce::String("New tracks")) + juce::String::fromUTF8(" \xc2\xb7 ") + barsText(from, to) + juce::String::fromUTF8(" \xc2\xb7 ")
                       + names.joinIntoString(juce::String::fromUTF8(" \xe2\x86\x92 ")),
                   240, 12, getWidth() - 256, 20, juce::Justification::centredRight, true);
        style::paintSectionHeading(g, { 16, voicingTop - 20, 200, 16 }, "Voicing");
        style::paintSectionHeading(g, { 16, rhythmTop - 20, 200, 16 }, "Rhythm");
        style::paintSectionHeading(g, { 16, previewArea.getY() - 20, 200, 16 }, "Preview");
        g.setFont(float(style::metrics::small));
        for (const auto& [y, caption] : captions) g.drawText(caption, 16, y, 96, 22, juce::Justification::centredLeft);
        g.drawText("first chord; voice leading picks the rest", inversion.getRight() + 10, inversion.getY(), 260, 22,
                   juce::Justification::centredLeft);
        g.drawText("Gate applies to grid values only", velocity.getRight() + 10, velocity.getY(), 220, 22, juce::Justification::centredLeft);
        paintPreview(g, from, to);
        g.setFont(11.0f);
        g.setColour(palette::secondary);
        g.drawText(outcome(), 16, cancelButton.getY(), cancelButton.getX() - 28, 24, juce::Justification::centredLeft, true);
    }
    void resized() override
    {
        const int left = 112;
        int y = 64;
        voicingTop = y;
        captions.clear();
        const auto row = [&](const juce::String& caption) { captions.emplace_back(y, caption); const int top = y; y += 28; return top; };
        inversion.setBounds(left, row("INVERSION"), 208, 22);
        int x = left;
        const int spreadY = row("SPREAD");
        for (auto* b : spreadButtons) { b->setBounds(x, spreadY, 70, 22); x += 72; }
        topButton.setBounds(left, row("TOP NOTE"), 200, 22);
        const int optionsY = row({});
        voiceLeading.setBounds(left, optionsY, 112, 22);
        separateBass.setBounds(left + 116, optionsY, 116, 22);
        bassButton.setBounds(left + 236, optionsY, 120, 22);
        doubleRoot.setBounds(left + 366, optionsY, 110, 22);
        trackPerVoice.setBounds(left, row("OUTPUT"), 200, 22);
        y += 24;
        rhythmTop = y;
        x = left;
        const int valueY = row("VALUE");
        for (auto* b : rhythmButtons) { b->setBounds(x, valueY, 52, 22); x += 54; }
        feel.setBounds(x + 8, valueY, 186, 22);
        const int gateY = row(juce::String::fromUTF8("GATE \xc2\xb7 VELOCITY"));
        gate.setBounds(left, gateY, 104, 22);
        velocity.setBounds(left + 112, gateY, 96, 22);
        y += 24;
        writeButton.setBounds(getWidth() - 16 - 80, getHeight() - 16 - 24, 80, 24);
        cancelButton.setBounds(writeButton.getX() - 8 - 80, writeButton.getY(), 80, 24);
        previewArea = { 16, y, getWidth() - 32, std::max(40, writeButton.getY() - 12 - y) };
    }

private:
    friend struct ChordChecks;
    void add(juce::OwnedArray<juce::TextButton>& list, const juce::String& text, std::function<void()> click)
    {
        auto* b = list.add(new juce::TextButton(text));
        b->setTitle(text);
        b->onClick = std::move(click);
        addAndMakeVisible(b);
    }
    // The controls report the settings; Sustain disables what only a grid value uses.
    void changed()
    {
        value = chord::clamped(value);
        inversion.setSelected(value.inversion);
        for (int i = 0; i < spreadButtons.size(); ++i) spreadButtons[i]->setToggleState(static_cast<int>(value.spread) == i, juce::dontSendNotification);
        topButton.setButtonText("Top note at or below: " + chord::pitchName(value.topNote) + juce::String::fromUTF8(" \xe2\x96\xbe"));
        voiceLeading.setToggleState(value.voiceLeading, juce::dontSendNotification);
        separateBass.setToggleState(value.separateBass, juce::dontSendNotification);
        doubleRoot.setToggleState(value.doubleRoot, juce::dontSendNotification);
        trackPerVoice.setToggleState(value.trackPerVoice, juce::dontSendNotification);
        bassButton.setButtonText("Bass octave: " + juce::String(value.bassOctave) + juce::String::fromUTF8(" \xe2\x96\xbe"));
        bassButton.setEnabled(value.separateBass);
        const bool grid = value.rhythm != chord::RhythmValue::sustain;
        for (int i = 0; i < rhythmButtons.size(); ++i) rhythmButtons[i]->setToggleState(static_cast<int>(value.rhythm) == i, juce::dontSendNotification);
        feel.setSelected(static_cast<int>(value.feel));
        feel.setEnabled(grid);
        gate.setValue(value.gate, juce::dontSendNotification);
        gate.setEnabled(grid);
        velocity.setValue(value.velocity, juce::dontSendNotification);
        repaint();
    }
    void showTopMenu()
    {
        juce::PopupMenu menu;
        for (int octave = 3; octave <= 7; ++octave)
        {
            juce::PopupMenu notes;
            for (int pc = 0; pc < 12; ++pc)
            {
                const int pitch = 12 * (octave + 1) + pc;
                notes.addItem(pitch, chord::pitchName(pitch), true, value.topNote == pitch);
            }
            menu.addSubMenu("Octave " + juce::String(octave), notes, true, nullptr, value.topNote / 12 - 1 == octave);
        }
        juce::Component::SafePointer<ChordWritePanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&topButton), [safe](int choice)
        { if (safe && choice != 0) { safe->value.topNote = choice; safe->changed(); } });
    }
    void showBassMenu()
    {
        juce::PopupMenu menu;
        for (int octave = 0; octave <= 4; ++octave)
            menu.addItem(100 + octave, juce::String(octave) + " (C" + juce::String(octave) + juce::String::fromUTF8("\xe2\x80\x93") + "B" + juce::String(octave) + ")",
                         true, value.bassOctave == octave);
        juce::Component::SafePointer<ChordWritePanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bassButton), [safe](int choice)
        { if (safe && choice != 0) { safe->value.bassOctave = choice - 100; safe->changed(); } });
    }
    // The real voicing, read-only, in the target track's colour: one row per semitone over the
    // written range, chord names along the top and the total movement of the upper voices.
    void paintPreview(juce::Graphics& g, double from, double to) const
    {
        const auto area = previewArea.toFloat();
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(area, 2);
        if (events.empty() || to <= from) return;
        const auto notes = chord::render(events, value);
        int low = 127, high = 0;
        for (const auto& n : notes) { low = std::min(low, n.pitch); high = std::max(high, n.pitch); }
        if (notes.empty()) return;
        // The top strip holds the chord names, the bottom one the total movement.
        const auto plot = area.withTrimmedTop(18).withTrimmedBottom(14).reduced(2, 4);
        const float row = std::min(6.0f, plot.getHeight() / static_cast<float>(high - low + 1));
        const auto xOf = [&](double beat) { return plot.getX() + static_cast<float>((beat - from) / (to - from)) * plot.getWidth(); };
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(previewArea);
        g.setFont(float(style::metrics::small));
        for (const auto& e : events)
        {
            g.setColour(palette::grid);
            g.drawVerticalLine(juce::roundToInt(xOf(e.start)), area.getY(), area.getBottom());
            g.setColour(palette::secondary);
            g.drawText(chord::name(e.chord, session.scaleAt(e.start)), juce::roundToInt(xOf(e.start)) + 5, previewArea.getY() + 2,
                       std::max(10, juce::roundToInt(xOf(e.end) - xOf(e.start)) - 8), 14, juce::Justification::centredLeft, true);
        }
        const auto colour = track.isValid() ? session.trackColour(track) : palette::accent;
        for (const auto& n : notes)
        {
            const float x = xOf(n.start), y = plot.getBottom() - (n.pitch - low + 1) * row;
            g.setColour(colour);
            g.fillRoundedRectangle(x + 1, y, std::max(2.0f, xOf(n.start + n.length) - x - 2), std::max(3.0f, row - 1), style::metrics::controlRadius);
        }
        g.setColour(palette::secondary);
        const int total = chord::totalMovement(chord::voiceProgression(events, value));
        g.drawText("Total movement: " + juce::String(total) + (total == 1 ? " semitone" : " semitones"),
                   previewArea.withTrimmedRight(8).withTrimmedBottom(3), juce::Justification::bottomRight);
    }

    ProjectSession& session;
    juce::ValueTree track;
    std::vector<chord::Event> events;
    chord::WriteSettings value;
    style::SegmentedControl inversion { { "Root", "1st", "2nd", "3rd" } }, feel { { "Straight", "Triplet", "Dotted" } };
    juce::OwnedArray<juce::TextButton> spreadButtons, rhythmButtons;
    juce::TextButton topButton, bassButton, cancelButton { "Cancel" }, writeButton { "Write" };
    bool remembered = false, hasTrack = false;
    juce::ToggleButton voiceLeading { "Voice leading" }, separateBass { "Separate bass" }, doubleRoot { "Double root" },
        trackPerVoice { "One track per voice" };
    juce::Slider gate, velocity;
    std::vector<std::pair<int, juce::String>> captions;
    juce::Rectangle<int> previewArea;
    int voicingTop = 64, rhythmTop = 200;
};

// The one path from chords to notes (rule 14): the dialog for the command and a drop on a track,
// no dialog for a drop into the piano roll and Stamp chord. Whenever the written range already
// holds notes it asks Replace / Add / Cancel; each write is one undo step.
class ChordWriter final
{
public:
    ChordWriter(ProjectSession& s, juce::Component& o) : session(s), owner(o) {}
    // The owner reports the result (status line, refresh).
    std::function<void(const juce::Result&)> onDone;

    void open(const juce::ValueTree& track, std::vector<chord::Event> events)
    {
        window.reset();
        if (events.empty()) { done(juce::Result::fail("Select the chords to write first.")); return; }
        auto panel = std::make_unique<ChordWritePanel>(session, track, std::move(events));
        auto* raw = panel.get();
        // Closing defers the delete: the window owns the panel whose button is calling.
        const auto close = [this, alive = std::weak_ptr<int>(life)]
        { juce::MessageManager::callAsync([this, alive] { if (!alive.expired()) window.reset(); }); };
        panel->onCancel = close;
        panel->onWrite = [this, raw, close]
        {
            const bool perVoice = raw->settings().trackPerVoice;
            session.setChordWriteSettings(raw->rememberedSettings());
            const auto track = raw->targetTrack();
            const auto chords = raw->chords();
            close();
            // D68: one new track per voice, below the target (the write settings voice them).
            if (perVoice) done(session.writeChordsToVoiceTracks(track, chords));
            else write(track, chords);
        };
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Write Chords to Track";
        options.dialogBackgroundColour = palette::background;
        options.componentToCentreAround = &owner;
        options.resizable = false;
        options.content.setOwned(panel.release());
        options.content->setLookAndFeel(&owner.getLookAndFeel());
        window.reset(options.create());
        window->setVisible(true);
    }

    void write(const juce::ValueTree& track, std::vector<chord::Event> events, const juce::ValueTree& part = {})
    {
        if (events.empty()) { done(juce::Result::fail("Select the chords to write first.")); return; }
        const auto [from, to] = chord::span(events);
        const auto target = session.chordWriteTarget(track, from, to, part);
        if (target.notes == 0) { done(session.writeChords(track, events, chord::Conflict::replace, part)); return; }
        const auto quoted = [](const juce::String& text) { return juce::String::fromUTF8("\xe2\x80\x9c") + text + juce::String::fromUTF8("\xe2\x80\x9d"); };
        prompt = style::Dialog::showScopedAsync(style::Dialog::Options()
            .withTitle(session.trackName(track) + " already has notes there")
            .withMessage(juce::String(target.notes) + (target.notes == 1 ? " note" : " notes")
                         + (target.partName.isNotEmpty() ? " in " + quoted(target.partName) : juce::String())
                         + ". Replace removes them; Add keeps them and writes the chords on top.")
            .withAssociatedComponent(&owner).withButton("Replace", 1).withButton("Add", 2).withButton("Cancel", 0),
            [this, alive = std::weak_ptr<int>(life), track, events = std::move(events), part](int choice)
            {
                if (alive.expired() || choice == 0) return;
                done(session.writeChords(track, events, choice == 1 ? chord::Conflict::replace : chord::Conflict::add, part));
            });
    }
    ChordWritePanel* panel() const { return window ? dynamic_cast<ChordWritePanel*>(window->getContentComponent()) : nullptr; }

private:
    void done(const juce::Result& result) { if (onDone) onDone(result); }
    ProjectSession& session;
    juce::Component& owner;
    std::unique_ptr<juce::DialogWindow> window;
    style::ScopedDialog prompt;
    std::shared_ptr<int> life = std::make_shared<int>(0);
};
}

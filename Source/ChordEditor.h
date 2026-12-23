#pragma once
#include "ComposerTheme.h"
#include "ProjectSession.h"

namespace composer
{
// D06.1: the chord editor, the content of a callout anchored to the chord it edits (library
// Callout). Builder rows of lit text buttons (root, quality, extension with a maj7 toggle,
// alterations, bass), the scale's diatonic triads and sevenths, a preview of the name, numeral and
// tones, and a chord played on any MIDI input fills it. Return commits, Escape or a click outside
// cancels; the owner writes the commit as one undo step.
class ChordEditor final : public juce::Component, private juce::Timer
{
public:
    ChordEditor(ProjectSession& s, const chord::Chord& initial, const chord::Scale& sc, juce::String heading)
        : session(s), value(initial), scaleInForce(sc), title(std::move(heading))
    {
        setTitle("Chord editor");
        setDescription("Choose root, quality, extension, alterations and bass, or click a diatonic chord. "
                       "Play a chord on a MIDI input to fill the editor. Return commits; Escape cancels.");
        setWantsKeyboardFocus(true);
        static const juce::StringArray qualities { "maj", "min", "dim", "aug", "sus2", "sus4", "5" };
        static const juce::StringArray extensions { juce::String::fromUTF8("—"), "6", "7", "9", "11", "13", "add9", "6/9" };
        static const juce::StringArray alterationNames { "b5", "#5", "b9", "#9", "#11", "b13" };
        for (int pc = 0; pc < 12; ++pc)
            add(roots, chord::noteName(pc, scaleInForce), [this, pc] { value.root = pc; if (value.bass == pc) value.bass = -1; changed(); });
        for (int q = 0; q < qualities.size(); ++q)
            add(qualityButtons, qualities[q], [this, q] { value.quality = static_cast<chord::Quality>(q); normalise(); changed(); });
        for (int e = 0; e < extensions.size(); ++e)
            add(extensionButtons, extensions[e], [this, e] { value.extension = static_cast<chord::Extension>(e); normalise(); changed(); });
        add(majorButtons, "maj7", [this] { value.majorSeventh = !value.majorSeventh; normalise(); changed(); });
        for (int a = 0; a < alterationNames.size(); ++a)
            add(alterationButtons, alterationNames[a], [this, a]
            {
                value.alterations ^= 1 << a;
                // A fifth is flat or sharp, a ninth flat or sharp, never both.
                if (a == 0 && (value.alterations & chord::flat5)) value.alterations &= ~chord::sharp5;
                if (a == 1 && (value.alterations & chord::sharp5)) value.alterations &= ~chord::flat5;
                normalise();
                changed();
            });
        bassButton.onClick = [this] { showBassMenu(); };
        addAndMakeVisible(bassButton);
        for (const bool sevenths : { false, true })
            for (const auto& c : chord::diatonic(scaleInForce, sevenths))
                add(diatonicButtons, chord::name(c, scaleInForce) + "\n" + chord::numeral(c, scaleInForce), [this, c] { value = c; changed(); });
        for (auto* b : diatonicButtons) b->setConnectedEdges(0);
        cancelButton.onClick = [this] { finish(false); };
        okButton.onClick = [this] { finish(true); };
        okButton.setColour(juce::TextButton::buttonColourId, palette::content);
        addAndMakeVisible(cancelButton);
        addAndMakeVisible(okButton);
        setSize(660, 440);
        changed();
        ready = true;
        startTimerHz(20);
    }
    ~ChordEditor() override
    {
        stopTimer();
        session.stopChordAudition();
        // A click outside closes the callout without a commit: that is a cancel.
        if (!finished && onCancel) onCancel();
    }
    std::function<void(const chord::Chord&)> onCommit;
    std::function<void()> onCancel;
    const chord::Chord& chordValue() const { return value; }
    // Tests and the MIDI fill: replace the whole chord.
    void setChord(const chord::Chord& c) { value = c; changed(false); }
    void finish(bool commit)
    {
        if (finished) return;
        finished = true;
        stopTimer();
        if (commit) { if (onCommit) onCommit(value); }
        else if (onCancel) onCancel();
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress(juce::KeyPress::returnKey)) { finish(true); return true; }
        if (key == juce::KeyPress(juce::KeyPress::escapeKey)) { finish(false); return true; }
        return false;
    }
    void paint(juce::Graphics& g) override
    {
        g.setColour(palette::text);
        g.setFont(style::font(style::metrics::heading).boldened());
        g.drawText(title, 16, 12, 400, 20, juce::Justification::centredLeft);
        g.setColour(palette::secondary);
        g.setFont(11.0f);
        g.drawText("Scale: " + chord::scaleName(scaleInForce), getWidth() - 216, 12, 200, 20, juce::Justification::centredRight);
        const juce::Rectangle<int> preview(16, 40, getWidth() - 32, 64);
        g.setColour(palette::canvas);
        g.fillRoundedRectangle(preview.toFloat(), 2);
        g.setColour(palette::text);
        g.setFont(juce::Font(juce::FontOptions(26.0f)));
        g.drawText(chord::name(value, scaleInForce), preview.getX() + 14, preview.getY() + 6, 260, 32, juce::Justification::centredLeft);
        juce::StringArray tones;
        for (const auto pc : chord::pitchClasses(value)) tones.add(chord::noteName(pc, scaleInForce));
        const auto numeral = chord::numeral(value, scaleInForce);
        g.setColour(palette::secondary);
        g.setFont(12.0f);
        g.drawText((numeral.isEmpty() ? juce::String() : numeral + juce::String::fromUTF8(" · ")) + tones.joinIntoString(" "),
                   preview.getX() + 14, preview.getY() + 38, 300, 18, juce::Justification::centredLeft);
        // The MIDI lamp: accent while a key is held on any input.
        const bool hearing = !session.chordInputPitches().empty();
        g.setColour(hearing ? palette::accent : palette::secondary);
        g.fillEllipse(static_cast<float>(preview.getRight() - 262), static_cast<float>(preview.getY() + 10), 8, 8);
        g.setColour(palette::text);
        g.setFont(11.0f);
        g.drawText(juce::String::fromUTF8("MIDI input · play a chord to fill"), preview.getRight() - 250, preview.getY() + 5, 240, 18,
                   juce::Justification::centredLeft);
        paintKeys(g, { preview.getRight() - 262, preview.getY() + 26, 252, 32 });
        g.setColour(palette::secondary);
        g.setFont(float(style::metrics::small));
        for (const auto& [y, caption] : rowCaptions()) g.drawText(caption, 16, y, 90, 22, juce::Justification::centredLeft);
        g.drawText("DIATONIC IN " + chord::scaleName(scaleInForce).toUpperCase() + juce::String::fromUTF8(" · TRIADS / SEVENTHS"),
                   16, diatonicTop - 18, 400, 16, juce::Justification::centredLeft);
    }
    void resized() override
    {
        int y = 116;
        const auto row = [&y](juce::OwnedArray<juce::TextButton>& buttons, int width, int x = 110)
        {
            for (auto* b : buttons) { b->setBounds(x, y, width, 22); x += width + 2; }
            y += 28;
        };
        row(roots, 36);
        row(qualityButtons, 46);
        row(extensionButtons, 44);
        majorButtons[0]->setBounds(110 + 8 * 46 + 8, y - 28, 46, 22);
        row(alterationButtons, 44);
        bassButton.setBounds(110, y, 120, 22);
        y += 28;
        diatonicTop = y + 22;
        for (int i = 0; i < diatonicButtons.size(); ++i)
            diatonicButtons[i]->setBounds(16 + (i % 7) * 70, diatonicTop + (i / 7) * 40, 66, 36);
        okButton.setBounds(getWidth() - 16 - 72, getHeight() - 16 - 24, 72, 24);
        cancelButton.setBounds(okButton.getX() - 8 - 80, okButton.getY(), 80, 24);
    }

private:
    friend struct ChordChecks;
    std::vector<std::pair<int, juce::String>> rowCaptions() const
    {
        return { { 116, "ROOT" }, { 144, "QUALITY" }, { 172, "EXTENSION" }, { 200, "ALTERATIONS" }, { 228, "BASS" } };
    }
    void add(juce::OwnedArray<juce::TextButton>& list, const juce::String& text, std::function<void()> click)
    {
        auto* b = list.add(new juce::TextButton(text));
        b->setTitle(text.replace("\n", " "));
        b->onClick = std::move(click);
        addAndMakeVisible(b);
    }
    // The builder never holds a chord it cannot name: power chords take nothing, a maj7 needs a seventh.
    void normalise()
    {
        if (value.quality == chord::Quality::power) { value.extension = chord::Extension::none; value.majorSeventh = false; value.alterations = 0; }
        const bool seventh = value.extension == chord::Extension::seventh || value.extension == chord::Extension::ninth
                          || value.extension == chord::Extension::eleventh || value.extension == chord::Extension::thirteenth;
        if (!seventh) value.majorSeventh = false;
        if (value.quality == chord::Quality::diminished || value.quality == chord::Quality::augmented)
            value.alterations &= ~(chord::flat5 | chord::sharp5);
        while (std::popcount(static_cast<unsigned>(value.alterations)) > 2) value.alterations &= value.alterations - 1;
    }
    // D06.2: a change made in the editor is heard through the Play via instrument for a moment; a
    // chord played on the MIDI input is already heard by the player, so it only fills the editor.
    void changed(bool audition = true)
    {
        if (ready && audition) { session.auditionChord(value); auditionTicks = 14; }
        for (int i = 0; i < roots.size(); ++i) roots[i]->setToggleState(value.root == i, juce::dontSendNotification);
        for (int i = 0; i < qualityButtons.size(); ++i) qualityButtons[i]->setToggleState(static_cast<int>(value.quality) == i, juce::dontSendNotification);
        const bool power = value.quality == chord::Quality::power;
        for (int i = 0; i < extensionButtons.size(); ++i)
        {
            extensionButtons[i]->setToggleState(static_cast<int>(value.extension) == i, juce::dontSendNotification);
            extensionButtons[i]->setEnabled(!power);
        }
        const bool seventh = value.extension == chord::Extension::seventh || value.extension == chord::Extension::ninth
                          || value.extension == chord::Extension::eleventh || value.extension == chord::Extension::thirteenth;
        majorButtons[0]->setToggleState(value.majorSeventh, juce::dontSendNotification);
        majorButtons[0]->setEnabled(seventh && !power);
        const bool alteredFifth = value.quality == chord::Quality::diminished || value.quality == chord::Quality::augmented;
        for (int i = 0; i < alterationButtons.size(); ++i)
        {
            alterationButtons[i]->setToggleState((value.alterations & (1 << i)) != 0, juce::dontSendNotification);
            alterationButtons[i]->setEnabled(!power && !(alteredFifth && i < 2));
        }
        bassButton.setButtonText("Bass: " + (value.bass < 0 ? juce::String("Root") : chord::noteName(value.bass, scaleInForce))
                                 + juce::String::fromUTF8(" ▾"));
        int index = 0;
        for (const bool sevenths : { false, true })
            for (const auto& c : chord::diatonic(scaleInForce, sevenths))
                if (index < diatonicButtons.size()) diatonicButtons[index++]->setToggleState(c == value, juce::dontSendNotification);
        repaint();
    }
    void showBassMenu()
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Root", true, value.bass < 0);
        for (int pc = 0; pc < 12; ++pc)
            if (pc != value.root) menu.addItem(100 + pc, chord::noteName(pc, scaleInForce), true, value.bass == pc);
        juce::Component::SafePointer<ChordEditor> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bassButton), [safe](int choice)
        {
            if (!safe || choice == 0) return;
            safe->value.bass = choice == 1 ? -1 : choice - 100;
            safe->changed();
        });
    }
    void paintKeys(juce::Graphics& g, juce::Rectangle<int> area) const
    {
        // Two octaves from C: the chord in close position from its root (bass first when slashed).
        std::vector<int> lit;
        const auto pcs = chord::pitchClasses(value);
        int previous = -1;
        for (const auto pc : pcs)
        {
            int pitch = pc;
            while (pitch <= previous) pitch += 12;
            previous = pitch;
            // A tone past the two octaves is shown an octave lower, so every tone stays visible.
            while (pitch >= 24) pitch -= 12;
            lit.push_back(pitch);
        }
        const auto isLit = [&lit](int pitch) { return std::find(lit.begin(), lit.end(), pitch) != lit.end(); };
        static const int whites[] { 0, 2, 4, 5, 7, 9, 11 };
        const float w = area.getWidth() / 14.0f;
        for (int i = 0; i < 14; ++i)
        {
            const int pitch = (i / 7) * 12 + whites[i % 7];
            const juce::Rectangle<float> key(area.getX() + i * w, static_cast<float>(area.getY()), w, static_cast<float>(area.getHeight()));
            g.setColour(isLit(pitch) ? palette::accent : style::colours::cap);
            g.fillRect(key.reduced(0.5f, 0));
        }
        for (int i = 0; i < 14; ++i)
        {
            if (i % 7 == 2 || i % 7 == 6) continue;
            const int pitch = (i / 7) * 12 + whites[i % 7] + 1;
            const juce::Rectangle<float> key(area.getX() + (i + 1) * w - w * 0.3f, static_cast<float>(area.getY()), w * 0.6f, area.getHeight() * 0.62f);
            g.setColour(isLit(pitch) ? palette::accent : palette::background);
            g.fillRect(key);
        }
    }
    void timerCallback() override
    {
        if (auditionTicks > 0 && --auditionTicks == 0) session.stopChordAudition();
        // A played chord fills the editor once per change; letting go keeps the last one.
        const auto heard = session.playedChord();
        if (heard && heard != lastHeard) setChord(*heard);
        lastHeard = heard;
        const bool hearing = !session.chordInputPitches().empty();
        if (hearing != wasHearing) { wasHearing = hearing; repaint(); }
    }

    ProjectSession& session;
    chord::Chord value;
    chord::Scale scaleInForce;
    juce::String title;
    juce::OwnedArray<juce::TextButton> roots, qualityButtons, extensionButtons, majorButtons, alterationButtons, diatonicButtons;
    juce::TextButton bassButton, cancelButton { "Cancel" }, okButton { "OK" };
    int diatonicTop = 300;
    std::optional<chord::Chord> lastHeard;
    bool wasHearing = false, finished = false, ready = false;
    int auditionTicks = 0;
};
}

// D154: the Orchestra view. See OrchestraView.h.
#include "OrchestraView.h"
#include "Commands.h"
#include "ArticulationNodeRows.h"
#include "MeterMap.h"
#include <ComposerStyleTrackIcons.h>
#include <numeric>

namespace composer
{
using namespace orchestra;
namespace metrics = style::metrics;
namespace
{
constexpr int inset = 12, rowGap = 6, lineHeight = 28;
juce::Font bold(int size) { return style::font(static_cast<float>(size)).boldened(); }
juce::Font plain(int size = metrics::body) { return style::font(static_cast<float>(size)); }
juce::String plural(int n, const char* one, const char* many) { return juce::String(n) + " " + (n == 1 ? one : many); }
int widthOf(const juce::Font& font, const juce::String& text) { return juce::roundToInt(std::ceil(juce::GlyphArrangement::getStringWidth(font, text))); }
void text(juce::Graphics& g, const juce::String& s, juce::Rectangle<int> area, const juce::Font& font, juce::Colour colour,
          juce::Justification where = juce::Justification::centredLeft)
{
    g.setFont(font);
    g.setColour(colour);
    g.drawText(s, area, where, true);
}
void panel(juce::Graphics& g, juce::Rectangle<int> area, juce::Colour colour)
{
    g.setColour(colour);
    g.fillRoundedRectangle(area.toFloat(), static_cast<float>(metrics::panelRadius));
}
void heading(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title) { text(g, title, area, bold(metrics::small), palette::accent); }
void toggle(juce::TextButton& button, bool on) { button.setToggleState(on, juce::dontSendNotification); }
juce::String utf8(const char* s) { return juce::String::fromUTF8(s); }
// An option of a panel: its name on a field and a checkbox at the right; the host lets a click anywhere on it tick.
struct Tick final : juce::Button
{
    Tick() : juce::Button("Tick") {}
    void paintButton(juce::Graphics& g, bool over, bool) override
    { style::paintCheckbox(g, getLocalBounds().toFloat().withSizeKeepingCentre(16, 16), getToggleState(), isEnabled(), over ? 1.0f : 0.0f); }
};
void row(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& name, bool enabled = true)
{
    g.setColour(palette::field);
    g.fillRoundedRectangle(area.toFloat(), static_cast<float>(metrics::controlRadius));
    text(g, name, area.withTrimmedLeft(8).withTrimmedRight(lineHeight), plain(), enabled ? palette::text : palette::disabled);
}
// By articulationmap::Articulation: Sustain, Legato, Staccato, Spiccato, Marcato, Pizzicato.
juce::Colour articulationColour(size_t i)
{
    const auto& v = style::colours::voices;
    const juce::Colour colours[] { v[7], palette::accent, v[1], v[0], v[2], v[3] };
    return colours[i];
}
juce::String capitalised(const juce::String& s) { return s.substring(0, 1).toUpperCase() + s.substring(1); }
}

// ---- 1 · Source & Clean-up -----------------------------------------------------------------------

class OrchestraView::Source final : public juce::Component
{
public:
    explicit Source(OrchestraView& o) : view(o)
    {
        for (int i = 0; i < 3; ++i)
        {
            auto& row = rows[static_cast<size_t>(i)];
            row.tick.onClick = [this, i]
            {
                auto s = view.picture().settings;
                auto& on = i == 0 ? s.removeShort : i == 1 ? s.align : s.merge;
                on = !on;
                view.apply(view.orchestra.setSettings(s, names[i]));
            };
            addAndMakeVisible(row.tick);
            row.tick.setTitle(names[i]);
            if (i == 2) continue;
            row.value.setEditable(true);
            row.value.setJustificationType(juce::Justification::centredRight);
            row.value.setFont(plain(metrics::small));
            row.value.setMouseCursor(juce::MouseCursor::IBeamCursor);
            row.value.setTitle(juce::String(names[i]) + " time in milliseconds");
            row.value.setTooltip(i == 0 ? "The shortest note kept, 10 to 250 ms. Click to change it" : "How far apart the notes of a chord may start, 5 to 60 ms. Click to change it");
            row.value.onEditorShow = [this, i]
            {
                auto* editor = rows[static_cast<size_t>(i)].value.getCurrentTextEditor();
                if (editor == nullptr) return;
                const auto& s = view.picture().settings;
                editor->setInputRestrictions(5, "0123456789.");
                editor->setText(juce::String(i == 0 ? s.shortMs : s.alignMs), false);
                editor->selectAll();
            };
            row.value.onTextChange = [this, i]
            {
                auto s = view.picture().settings;
                const auto typed = rows[static_cast<size_t>(i)].value.getText().getDoubleValue();
                if (typed > 0)
                {
                    if (i == 0) s.shortMs = juce::jlimit(leastShortMs, mostShortMs, typed);
                    else s.alignMs = juce::jlimit(leastAlignMs, mostAlignMs, typed);
                }
                view.apply(view.orchestra.setSettings(s, names[i]));
                refresh();
            };
            addAndMakeVisible(row.value);
        }
        for (int i = 0; i < 3; ++i)
        {
            auto& bar = bars[static_cast<size_t>(i)];
            if (i == 2) bar.setRange(0, 250, 10); else bar.setRange(0, 100, 1);
            bar.setDoubleClickReturnValue(true, i == 2 ? 0 : 50);
            bar.textFromValueFunction = [i](double v) { return i < 2 ? juce::String(juce::roundToInt(v)) + " %" : v <= 0 ? juce::String("Off") : juce::String(juce::roundToInt(v)) + " ms"; };
            bar.setTooltip(i == 0 ? "How faint a note may be and still count" : i == 1 ? "How long notes are held" : "Shorter notes are left out");
            bar.onDragStart = [this] { dragging = true; };
            bar.onDragEnd = [this] { dragging = false; hear(dettato, true); };
            bar.onValueChange = [this, i]
            {
                auto s = dettato;
                const double v = bars[static_cast<size_t>(i)].getValue();
                const int percent = juce::roundToInt(v);
                if (i == 0) { s.onset = transcription::macros::onset(percent); s.secondVoice = transcription::macros::secondVoice(percent); }
                if (i == 1) s.frame = transcription::macros::frame(percent);
                if (i == 2) s.shortestNote = v / 1000.0;
                hear(s, !dragging);
            };
            addChildComponent(bar);
        }
        cleanup.onSelect = [this](int i)
        {
            auto s = dettato;
            s.repair = i > 0;
            if (i > 0) { s.keep = transcription::macros::cleanupKeep[i]; s.insert = transcription::macros::cleanupInsert[i]; }
            hear(s, true);
        };
        cleanup.setTitle("Clean-up");
        advanced.onClick = [this] { if (view.onAdvanced) view.onAdvanced(); };
        reset.onClick = [this]
        {
            transcription::Settings s;
            s.detectInstruments = dettato.detectInstruments;
            s.instrument = dettato.instrument;
            hear(s, true);
        };
        reset.setTooltip("Dettato's own values");
        again.onClick = [this] { if (view.onCommand) view.onCommand(command::orchestraTranscribeAgain); };
        again.setTooltip("Hear the audio again, so that these controls work");
        for (auto* c : std::initializer_list<juce::Component*> { &cleanup, &advanced, &reset, &again }) addChildComponent(c);
        removed.onClick = [this] { view.showRemoved = !view.showRemoved; view.refresh(); };
        removed.setTitle("Show removed notes");
        addAndMakeVisible(removed);
        setTitle("Source and clean-up");
    }
    void refresh()
    {
        const auto& p = view.picture();
        const bool on[] { p.settings.removeShort, p.settings.align, p.settings.merge };
        for (size_t i = 0; i < 3; ++i) rows[i].tick.setToggleState(on[i], juce::dontSendNotification);
        rows[0].value.setText("< " + juce::String(p.settings.shortMs) + " ms", juce::dontSendNotification);
        rows[1].value.setText(utf8("± ") + juce::String(p.settings.alignMs) + " ms", juce::dontSendNotification);
        for (size_t i = 0; i < 2; ++i) rows[i].value.setColour(juce::Label::textColourId, on[i] ? palette::secondary : palette::disabled);
        removed.setToggleState(view.showRemoved, juce::dontSendNotification);
        state = p.audio && view.hearing ? view.hearing() : Dettato {};
        dettato = state.pending ? *state.pending : p.dettato;
        using namespace transcription;
        // A value set in Advanced shows its bar at the nearest percent, named Custom.
        const auto percent = [](style::ValueBar& bar, double value, double (*mapping)(int))
        {
            const int exact = macros::percentOf(value, mapping);
            int nearest = std::max(0, exact);
            if (exact < 0) for (int i = 1; i <= 100; ++i) if (std::abs(mapping(i) - value) < std::abs(mapping(nearest) - value)) nearest = i;
            bar.setValue(nearest, juce::dontSendNotification);
            bar.setInstead(exact < 0 ? "Custom" : juce::String());
        };
        percent(bars[0], dettato.onset, macros::onset);
        percent(bars[1], dettato.frame, macros::frame);
        bars[2].setValue(dettato.shortestNote * 1000.0, juce::dontSendNotification);
        cleanup.setSelected(macros::cleanupOf(dettato));
        for (auto& bar : bars) { bar.setVisible(p.audio); bar.setEnabled(state.kept); }
        for (int i = 0; i < cleanup.size(); ++i) cleanup.segment(i).setEnabled(state.kept);
        cleanup.setVisible(p.audio);
        advanced.setVisible(p.audio && state.kept);
        reset.setVisible(p.audio && state.kept);
        again.setVisible(p.audio && !state.kept);
        again.setEnabled(!state.running);
        for (size_t i = 0; i < 3; ++i) { rows[i].tick.setVisible(!p.audio); rows[i].value.setVisible(!p.audio && i < 2); }
        resized();
        repaint();
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(inset, 0);
        title = area.removeFromTop(42);
        card = area.removeFromTop(74);
        area.removeFromTop(8);
        caption = area.removeFromTop(20);
        area.removeFromTop(2);
        if (view.picture().audio)
        {
            for (auto& bar : bars) { bar.setBounds(area.removeFromTop(style::ValueBar::preferredHeight)); area.removeFromTop(rowGap); }
            cleanupName = area.removeFromTop(20);
            cleanup.setBounds(area.removeFromTop(24));
            area.removeFromTop(8);
            auto buttons = area.removeFromTop(24);
            again.setBounds(buttons.withWidth(widthOf(plain(), again.getButtonText()) + 24));
            advanced.setBounds(buttons.removeFromLeft(widthOf(plain(), advanced.getButtonText()) + 20));
            buttons.removeFromLeft(6);
            reset.setBounds(buttons.removeFromLeft(widthOf(plain(), reset.getButtonText()) + 20));
        }
        else for (auto& row : rows)
        {
            row.area = area.removeFromTop(lineHeight);
            row.tick.setBounds(row.area.withLeft(row.area.getRight() - lineHeight));
            row.value.setBounds(row.area.withTrimmedRight(lineHeight + 2).removeFromRight(72));
            area.removeFromTop(rowGap);
        }
        area.removeFromTop(12);
        count = area.removeFromTop(20);
        left = area.removeFromTop(20);
        area.removeFromTop(6);
        removedRow = area.removeFromTop(lineHeight);
        removed.setBounds(removedRow.withLeft(removedRow.getRight() - lineHeight));
        note = area.withTrimmedTop(12).withTrimmedBottom(inset);
    }
    void paint(juce::Graphics& g) override
    {
        const auto& p = view.picture();
        panel(g, getLocalBounds(), palette::surface);
        const juce::String state = !p.audio ? "MIDI ready" : this->state.running ? "Transcribing" : this->state.kept ? "Analysis kept" : "No analysis";
        const auto name = utf8("1 · SOURCE & CLEAN-UP");
        const auto chip = title.withSizeKeepingCentre(title.getWidth(), 20).removeFromRight(widthOf(plain(metrics::small), state) + 14);
        heading(g, title, name);
        if (title.getX() + widthOf(bold(metrics::small), name) + 6 <= chip.getX()) // a narrow panel keeps its title whole
        {
            g.setColour(palette::field);
            g.fillRoundedRectangle(chip.toFloat(), static_cast<float>(metrics::controlRadius));
            text(g, state, chip, plain(metrics::small), palette::text, juce::Justification::centred);
        }

        g.setColour(overCard ? palette::field.brighter(0.06f) : juce::Colour(palette::field));
        g.fillRoundedRectangle(card.toFloat(), static_cast<float>(metrics::controlRadius));
        auto inside = card.reduced(9, 8);
        auto nameLine = inside.removeFromTop(20);
        style::drawDisclosure(g, nameLine.removeFromRight(16).toFloat(), true, palette::secondary);
        text(g, p.name, nameLine, bold(metrics::heading), palette::text);
        const auto bars = view.session.timeSignatures();
        meter::Bar first, last;
        juce::String range;
        if (meter::barAt(bars, p.start, first) && meter::barAt(bars, std::max(p.start, p.start + p.length - 0.001), last))
            range = first.number == last.number ? "bar " + juce::String(first.number) : "bars " + juce::String(first.number) + utf8("–") + juce::String(last.number);
        if (p.audio)
        {
            if (p.sampleRate > 0) range << utf8(" · ") << juce::String(p.sampleRate / 1000.0) << " kHz";
            if (p.warped) range << utf8(" · ") << "warped";
            text(g, range, inside.removeFromTop(19), plain(metrics::small), palette::secondary);
            juce::StringArray origin;
            if (p.stem.isNotEmpty()) origin.add("Stem: " + p.stem);
            if (!p.dettato.detectInstruments) origin.add("Dettato: " + transcription::instrumentName(p.dettato.instrument));
            if (origin.isEmpty()) origin.add("Track: " + p.track);
            text(g, origin.joinIntoString(utf8(" · ")), inside, plain(metrics::small), palette::secondary);
        }
        else text(g, "Track: " + p.track + utf8(" · ") + range, inside.removeFromTop(19), plain(metrics::small), palette::secondary);
        if (!p.audio) text(g, plural(static_cast<int>(p.notes.size()), "note", "notes") + utf8(" · up to ") + juce::String(p.voices.together) + " at once", inside,
             plain(metrics::small), palette::secondary);

        text(g, p.audio ? "DETTATO, LIVE" : "MIDI CLEAN-UP", caption, bold(metrics::small), palette::secondary);
        if (p.audio) text(g, "Clean-up", cleanupName, plain(), palette::secondary);
        else for (size_t i = 0; i < rows.size(); ++i) row(g, rows[i].area, names[i]);
        text(g, plural(p.voices.kept, "note", "notes") + " in " + plural(static_cast<int>(p.voices.roles.size()), "voice", "voices"), count, bold(metrics::heading), palette::text);
        auto details = p.voices.leftOut == 0 ? juce::String("Nothing removed") : juce::String(p.voices.leftOut) + (p.audio ? " left out" : " removed or merged");
        if (p.voices.byHand > 0) details << utf8(" · ") << p.voices.byHand << " by hand";
        text(g, details, left, plain(metrics::small), palette::secondary);
        row(g, removedRow, "Show removed notes");
        g.setFont(plain(metrics::small));
        g.setColour(palette::secondary);
        if (note.getHeight() > 34)
            g.drawFittedText(!p.audio ? "The source part is not changed. Edit it in the piano roll and this view follows."
                             : p.sourceChanged ? "The part plays another file than the one transcribed. Transcribe Again hears it."
                             : this->state.kept ? "The audio is not changed. These controls work on the kept analysis, without a new transcription."
                                                : "The notes are kept in the project. Transcribe Again brings these controls back.", note, juce::Justification::bottomLeft, 4, 1.0f);
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const bool over = card.contains(e.getPosition());
        setMouseCursor(over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (std::exchange(overCard, over) != over) repaint(card);
    }
    void mouseExit(const juce::MouseEvent&) override { if (std::exchange(overCard, false)) repaint(card); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!e.mouseWasClicked()) return;
        for (size_t i = 0; i < rows.size() && !view.picture().audio; ++i)
            if (rows[i].area.contains(e.getPosition())) { rows[i].tick.triggerClick(); return; }
        if (removedRow.contains(e.getPosition())) { removed.triggerClick(); return; }
        if (!card.contains(e.getPosition())) return;
        juce::PopupMenu menu;
        juce::Component::SafePointer<OrchestraView> safe(&view);
        const auto items = view.orchestra.items();
        const auto shown = view.picture().item;
        menu.addSectionHeader("Orchestrated parts");
        for (const auto& item : items)
        {
            juce::PopupMenu::Item entry(item.name + utf8(" — ") + item.source.getParent()[tracktion::IDs::name].toString());
            entry.setID(-1).setTicked(item.state == shown);
            entry.action = [safe, state = item.state] { if (safe) { safe->selected.clear(); safe->orchestra.show(state); safe->lookFromClick = false; safe->refresh(); } };
            menu.addItem(std::move(entry));
        }
        menu.addSeparator();
        juce::PopupMenu::Item open(view.picture().audio ? "Open Source in Audio Editor" : "Open Source in Piano Roll");
        open.setID(-1);
        open.action = [safe] { if (safe && safe->onOpenPart) safe->onOpenPart(safe->picture().source); };
        menu.addItem(std::move(open));
        for (const auto id : { command::orchestraClearCorrections, command::orchestraRemove })
        {
            juce::PopupMenu::Item entry(id == command::orchestraRemove ? "Remove Orchestration" : "Clear Corrections");
            entry.setID(-1).setEnabled(id == command::orchestraRemove || view.picture().voices.byHand > 0);
            entry.action = [safe, id] { if (safe && safe->onCommand) safe->onCommand(id); };
            menu.addItem(std::move(entry));
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(card)));
    }

private:
    static constexpr const char* names[] { "Remove short notes", "Align chord onsets", "Merge same-pitch overlaps" };
    struct Row { juce::Rectangle<int> area; Tick tick; juce::Label value; };
    void hear(const transcription::Settings& s, bool released)
    {
        dettato = s;
        if (view.onHear) view.onHear(s, released);
        if (!dragging) view.refresh();
    }
    OrchestraView& view;
    std::array<Row, 3> rows;
    // The Dettato controls of an audio source; `dettato` is what they show.
    Dettato state;
    transcription::Settings dettato;
    bool dragging = false;
    std::array<style::ValueBar, 3> bars { style::ValueBar("Sensitivity"), style::ValueBar("Note length"), style::ValueBar("Shortest note") };
    style::SegmentedControl cleanup { { "Off", "Gentle", "Std", "Strong" } };
    juce::TextButton advanced { utf8("Advanced…") }, reset { "Reset" }, again { "Transcribe Again" };
    juce::Rectangle<int> cleanupName;
    Tick removed;
    juce::Rectangle<int> title, card, caption, count, left, removedRow, note;
    bool overCard = false;
};

// ---- The voices found ----------------------------------------------------------------------------

class OrchestraView::Palette final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Palette(OrchestraView& o) : view(o) { setTitle("Voices"); }
    int rowHeight() const { return std::min(30, (getHeight() - 8) / std::max(1, static_cast<int>(view.picture().voices.roles.size()))); }
    juce::Rectangle<int> rowBounds(int index) const { return { 4, 6 + index * rowHeight(), getWidth() - 8, rowHeight() - 2 }; }
    int rowAt(juce::Point<int> p) const
    {
        for (int i = 0; i < static_cast<int>(view.picture().voices.roles.size()); ++i) if (rowBounds(i).contains(p)) return i;
        return -1;
    }
    void paint(juce::Graphics& g) override
    {
        const auto& p = view.picture();
        for (int i = 0; i < static_cast<int>(p.voices.roles.size()); ++i)
        {
            const int role = p.voices.roles[static_cast<size_t>(i)];
            auto area = rowBounds(i);
            if (role == view.picked || i == over)
            {
                g.setColour(role == view.picked ? style::colours::controlEdge.withAlpha(0.6f) : juce::Colour(palette::field));
                g.fillRoundedRectangle(area.toFloat(), static_cast<float>(metrics::controlRadius));
            }
            area.reduce(6, 0);
            style::paintVoiceNumber(g, area.removeFromLeft(20).withSizeKeepingCentre(20, 18).toFloat(), i + 1, view.colourOf(role));
            int tracks = 0;
            for (const auto& player : p.players) tracks += (player.playing.roles >> role & 1u) != 0;
            text(g, tracks == 0 ? "No track" : plural(tracks, "track", "tracks"), area.removeFromRight(58), plain(metrics::small),
                 tracks == 0 ? palette::disabled : palette::secondary, juce::Justification::centredRight);
            text(g, roleNames[static_cast<size_t>(role)], area.withTrimmedLeft(8), plain(), palette::text);
        }
    }
    void mouseMove(const juce::MouseEvent& e) override { hover(rowAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { hover(-1); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        pressed = rowAt(e.getPosition());
        if (pressed >= 0) view.pick(view.picture().voices.roles[static_cast<size_t>(pressed)]);
        view.takeKeys();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    { if (pressed >= 0 && e.mouseWasDraggedSinceMouseDown()) view.dragVoice(view.picked, {}, e.getEventRelativeTo(&view).getPosition()); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (pressed >= 0 && e.mouseWasDraggedSinceMouseDown()) view.dropVoice(view.picked, {}, e.getEventRelativeTo(&view).getPosition(), true);
        pressed = -1;
    }

private:
    void hover(int row)
    {
        if (std::exchange(over, row) == row) return;
        setTooltip(row < 0 ? juce::String() : view.selected.empty() ? "Pick this voice, then click a player's range, or drag it onto a player" : "Give the selected notes to this voice");
        repaint();
    }
    OrchestraView& view;
    int over = -1, pressed = -1;
};

// ---- The notes, coloured by voice ----------------------------------------------------------------

class OrchestraView::Notes final : public juce::Component, public juce::SettableTooltipClient, private juce::ScrollBar::Listener
{
public:
    explicit Notes(OrchestraView& o) : view(o)
    {
        setTitle("Notes of the source by voice");
        bar.addListener(this);
        bar.setAutoHide(true);
        addAndMakeVisible(bar);
    }
    static constexpr int rulerHeight = 20;
    void refresh()
    {
        const auto& p = view.picture();
        if (p.item != shownItem || std::abs(p.length - shownLength) > 1.0e-6)
        {
            if (p.item != shownItem) { from = 0; across = std::min(p.length, eightBars()); }
            across = juce::jlimit(1.0, std::max(1.0, p.length), across);
            shownItem = p.item;
            shownLength = p.length;
        }
        low = 127; high = 0;
        for (const auto& note : p.notes) { low = std::min(low, note.pitch); high = std::max(high, note.pitch); }
        if (low > high) { low = 48; high = 72; }
        low -= 2; high += 2;
        scrollTo(from);
    }
    juce::Rectangle<float> grid() const { return getLocalBounds().withTrimmedTop(rulerHeight).withTrimmedBottom(10).toFloat(); }
    float xOf(double beat) const { return static_cast<float>((beat - from) / across * getWidth()); }
    double beatAt(float x) const { return from + x / std::max(1.0, static_cast<double>(getWidth())) * across; }
    juce::Rectangle<float> boundsOf(const Orchestra::Note& note) const
    {
        const auto area = grid();
        const float step = area.getHeight() / static_cast<float>(high - low + 1), height = juce::jlimit(3.0f, 8.0f, step * 1.6f);
        const float y = area.getY() + (static_cast<float>(high - note.pitch) + 0.5f) * step - height * 0.5f, x = xOf(note.start);
        return { x, y, std::max(2.0f, xOf(note.end) - x - 1.0f), height };
    }
    int noteAt(juce::Point<float> p) const
    {
        const auto& all = view.picture().notes;
        for (int i = static_cast<int>(all.size()); --i >= 0;)
            if (all[static_cast<size_t>(i)].role >= 0 && boundsOf(all[static_cast<size_t>(i)]).expanded(1.0f, 2.0f).contains(p)) return i;
        return -1;
    }
    void paint(juce::Graphics& g) override
    {
        const auto& p = view.picture();
        const auto clip = g.getClipBounds().toFloat();
        const auto bars = meter::barsBetween(view.session.timeSignatures(), p.start + from, p.start + from + across);
        // The bar where the numbers read their pitches.
        for (const auto& each : bars)
        {
            const float x = xOf(each.start - p.start), right = xOf(each.start + each.length - p.start);
            const double at = p.start + view.lookBeat;
            if (at >= each.start - 1.0e-6 && at < each.start + each.length - 1.0e-6)
            {
                g.setColour(palette::accent.withAlpha(0.10f));
                g.fillRect(juce::Rectangle<float>::leftTopRightBottom(x, 0, right, static_cast<float>(getHeight())));
            }
            g.setColour(palette::barLine);
            g.fillRect(x, 0.0f, 1.0f, static_cast<float>(getHeight()));
        }
        float free = -1000;
        for (const auto& each : bars)
        {
            const float x = xOf(each.start - p.start);
            if (x < free) continue; // the numbers thin out before they touch
            text(g, juce::String(each.number), juce::Rectangle<int>(juce::roundToInt(x) + 5, 0, 40, rulerHeight), plain(metrics::small), palette::secondary);
            free = x + 32;
        }
        for (const auto& note : p.notes)
        {
            const bool out = note.role < 0;
            if (out && !view.showRemoved) continue;
            const auto area = boundsOf(note);
            if (!area.intersects(clip)) continue;
            const float corner = std::min(2.0f, area.getHeight() * 0.5f);
            if (out)
            {
                g.setColour(palette::secondary.withAlpha(0.7f));
                g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
                continue;
            }
            const bool chosen = isSelected(note.note);
            g.setColour(view.colourOf(note.role).withAlpha(chosen || note.role == view.picked ? 1.0f : 0.6f));
            g.fillRoundedRectangle(area, corner);
            if (chosen) { g.setColour(style::colours::text); g.drawRoundedRectangle(area.expanded(0.5f), corner, 1.5f); }
        }
        if (!band.isEmpty()) style::paintRangeOverlay(g, band.toFloat(), true);
        if (playhead >= from && playhead <= from + across) { g.setColour(palette::text); g.fillRect(xOf(playhead), 0.0f, 1.0f, static_cast<float>(getHeight())); }
    }
    void resized() override { bar.setBounds(getLocalBounds().removeFromBottom(8)); }
    void setPlayhead(double beat, bool follow)
    {
        if (std::abs(beat - playhead) < 1.0e-9) return;
        const auto line = [this](double b) { return juce::Rectangle<int>(juce::roundToInt(std::floor(xOf(b))) - 1, 0, 4, getHeight()); };
        const auto before = line(playhead);
        playhead = beat;
        if (follow && beat >= 0 && beat <= shownLength && (beat < from || beat > from + across)) scrollTo(beat);
        repaint(before);
        repaint(line(beat));
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        view.takeKeys();
        base = e.mods.isShiftDown() || e.mods.isCommandDown() ? view.selected : std::vector<juce::ValueTree>();
        const int hit = noteAt(e.position);
        marquee = false;
        if (hit >= 0)
        {
            const auto& note = view.picture().notes[static_cast<size_t>(hit)];
            auto next = base;
            if (const auto found = std::find(next.begin(), next.end(), note.note); found != next.end()) next.erase(found);
            else if (e.mods.isPopupMenu() && isSelected(note.note)) next = view.selected;
            else next.push_back(note.note);
            view.selectNotes(std::move(next));
            view.look(note.start, true);
        }
        else if (!e.mods.isPopupMenu()) marquee = true;
        if (e.mods.isPopupMenu()) { marquee = false; view.showNoteMenu(); }
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!marquee || !e.mouseWasDraggedSinceMouseDown()) return;
        band = juce::Rectangle<int>(e.getMouseDownPosition(), e.getPosition()).getIntersection(getLocalBounds());
        auto next = base;
        for (const auto& note : view.picture().notes)
            if (note.role >= 0 && boundsOf(note).intersects(band.toFloat()) && std::find(next.begin(), next.end(), note.note) == next.end()) next.push_back(note.note);
        view.selectNotes(std::move(next));
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (marquee && !e.mouseWasDraggedSinceMouseDown())
        {
            view.selectNotes(base);
            // The numbers read the bar clicked.
            const auto& p = view.picture();
            meter::Bar at;
            if (meter::barAt(view.session.timeSignatures(), p.start + juce::jlimit(0.0, p.length, beatAt(e.position.x)), at)) view.look(std::max(0.0, at.start - p.start), true);
        }
        marquee = false;
        band = {};
        repaint();
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const int hit = noteAt(e.position);
        if (std::exchange(over, hit) == hit) return;
        setMouseCursor(hit >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (hit < 0) { setTooltip({}); return; }
        const auto& note = view.picture().notes[static_cast<size_t>(hit)];
        setTooltip(style::pitchName(note.pitch) + ", " + roleNames[static_cast<size_t>(note.role)] + (note.corrected ? ", chosen by hand" : "")
                   + utf8("  |  Press 1–8 to choose its voice"));
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown()) { zoom(std::pow(2.0, -wheel.deltaY * 2.0), e.position.x); return; }
        const float delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        scrollTo(from - delta * across);
    }
    void mouseMagnify(const juce::MouseEvent& e, float factor) override { zoom(1.0 / std::max(0.01f, factor), e.position.x); }

private:
    double eightBars() const
    {
        const auto& p = view.picture();
        double beats = 0;
        int count = 0;
        for (const auto& each : meter::barsBetween(view.session.timeSignatures(), p.start, p.start + p.length)) if (count++ < 8) beats = each.start + each.length - p.start;
        return beats > 0 ? beats : 32.0;
    }
    bool isSelected(const juce::ValueTree& note) const { return std::find(view.selected.begin(), view.selected.end(), note) != view.selected.end(); }
    void zoom(double factor, float x)
    {
        const double at = beatAt(x);
        across = juce::jlimit(std::min(1.0, shownLength), std::max(1.0, shownLength), across * factor);
        scrollTo(at - x / std::max(1.0, static_cast<double>(getWidth())) * across);
    }
    void scrollTo(double beat)
    {
        from = juce::jlimit(0.0, std::max(0.0, shownLength - across), beat);
        bar.setRangeLimits(0.0, std::max(across, shownLength), juce::dontSendNotification);
        bar.setCurrentRange(from, across, juce::dontSendNotification);
        repaint();
    }
    void scrollBarMoved(juce::ScrollBar*, double start) override { from = start; repaint(); }
    OrchestraView& view;
    juce::ScrollBar bar { false };
    juce::ValueTree shownItem;
    double shownLength = 0, from = 0, across = 32, playhead = -1;
    int low = 48, high = 72, over = -1;
    std::vector<juce::ValueTree> base;
    juce::Rectangle<int> band;
    bool marquee = false;
};

// ---- The keyboard over the ranges ----------------------------------------------------------------

OrchestraView::Columns OrchestraView::columns(int width)
{
    Columns c;
    auto area = juce::Rectangle<int>(0, 0, width, 31).withTrimmedLeft(16).withTrimmedRight(8);
    const bool tight = width < 640;
    c.icon = area.removeFromLeft(18);
    area.removeFromLeft(7);
    c.name = area.removeFromLeft(juce::jlimit(84, 190, width / 6));
    area.removeFromLeft(4);
    c.mute = area.removeFromLeft(20);
    area.removeFromLeft(2);
    c.solo = area.removeFromLeft(20);
    area.removeFromLeft(tight ? 6 : 14);
    c.status = area.removeFromRight(tight ? 78 : 92);
    c.doubling = area.removeFromRight(tight ? 58 : 62);
    area.removeFromRight(tight ? 4 : 8);
    c.octave = area.removeFromRight(tight ? 58 : 70);
    area.removeFromRight(tight ? 6 : 12);
    c.range = area;
    return c;
}

class OrchestraView::Keyboard final : public juce::Component
{
public:
    explicit Keyboard(OrchestraView& o) : view(o) { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics& g) override
    {
        const auto& p = view.picture();
        const auto c = columns(getWidth());
        meter::Bar bar;
        juce::String heard;
        if (meter::barAt(view.session.timeSignatures(), p.start + view.lookBeat, bar))
        {
            heard = "Bar " + juce::String(bar.number) + ":";
            for (const int role : p.voices.roles)
                if (const int pitch = view.sounding[static_cast<size_t>(role)]; pitch >= 0) heard << " " << style::pitchName(pitch);
        }
        text(g, heard, juce::Rectangle<int>(10, 4, c.range.getX() - 16, 20), plain(metrics::small), palette::text);
        const auto keys = juce::Rectangle<float>(static_cast<float>(c.range.getX()), 4.0f, static_cast<float>(c.range.getWidth()), 18.0f);
        const float step = keys.getWidth() / static_cast<float>(highestKey - lowestKey + 1);
        for (int pitch = lowestKey; pitch <= highestKey; ++pitch)
        {
            const bool black = style::isBlackKey(pitch);
            g.setColour(black ? juce::Colour(palette::canvas) : style::colours::cap.withAlpha(0.75f));
            g.fillRect(keyX(static_cast<float>(pitch), keys), keys.getY(), std::max(1.0f, step - 0.6f), black ? keys.getHeight() * 0.62f : keys.getHeight());
        }
        for (const int role : p.voices.roles)
            if (const int pitch = view.sounding[static_cast<size_t>(role)]; pitch >= lowestKey && pitch <= highestKey)
            {
                g.setColour(view.colourOf(role));
                g.fillRect(keyX(static_cast<float>(pitch), keys) - 0.5f, keys.getY(), std::max(4.0f, step + 0.5f), keys.getHeight());
            }
        for (int pitch = 24; pitch <= highestKey; pitch += 12)
            if (const float x = keyX(static_cast<float>(pitch), keys); x + 24 <= keys.getRight() + 8)
                text(g, style::pitchName(pitch), juce::Rectangle<int>(juce::roundToInt(x) - 10, 22, 30, 14), plain(metrics::small), palette::secondary, juce::Justification::centred);
        text(g, "Octave", c.octave.withY(4).withHeight(20), plain(metrics::small), palette::secondary, juce::Justification::centred);
        text(g, "Double", c.doubling.withY(4).withHeight(20), plain(metrics::small), palette::secondary, juce::Justification::centred);
        text(g, "Range", c.status.withY(4).withHeight(20), plain(metrics::small), palette::secondary, juce::Justification::centredRight);
    }

private:
    OrchestraView& view;
};

// ---- The players ---------------------------------------------------------------------------------

class OrchestraView::PlayerRow final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit PlayerRow(OrchestraView& o) : view(o)
    {
        for (auto* b : { &mute, &solo })
        {
            b->setClickingTogglesState(false);
            b->onClick = [this, b]
            {
                const bool isSolo = b == &solo;
                view.apply(view.session.setTrackState({ track }, isSolo, !b->getToggleState()));
            };
            addAndMakeVisible(*b);
        }
        lower.onClick = [this] { view.apply(view.orchestra.setOctave(track, octaveNow() - 1)); };
        raise.onClick = [this] { view.apply(view.orchestra.setOctave(track, octaveNow() + 1)); };
        lower.setTitle("Octave down"); raise.setTitle("Octave up");
        lower.setTooltip("Plays its voices an octave lower"); raise.setTooltip("Plays its voices an octave higher");
        doubling.setTooltip("Also plays its voices an octave above or below, where the instrument can");
        doubling.setTitle("Double");
        doubling.onClick = [this]
        {
            juce::PopupMenu menu;
            juce::Component::SafePointer<OrchestraView> safe(&view);
            for (const auto& [name, value] : { std::pair("Off", 0), std::pair("Octave above", 1), std::pair("Octave below", -1) })
            {
                juce::PopupMenu::Item item(name);
                item.setID(-1).setTicked(player() != nullptr && player()->playing.doubling == value);
                item.action = [safe, t = track, value = value] { if (safe) safe->apply(safe->orchestra.setDoubling(t, value)); };
                menu.addItem(std::move(item));
            }
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&doubling));
        };
        for (auto* c : std::initializer_list<juce::Component*> { &lower, &raise, &doubling }) addAndMakeVisible(*c);
    }
    const Orchestra::Player* player() const { return view.picture().player(track); }
    void show(const juce::ValueTree& identity)
    {
        track = identity;
        const auto* p = player();
        if (p == nullptr) return;
        setTitle(p->name);
        toggle(mute, p->muted);
        toggle(solo, p->soloed);
        const bool active = p->active();
        for (auto* c : std::initializer_list<juce::Component*> { &lower, &raise, &doubling }) { c->setVisible(active); c->setEnabled(!p->frozen); }
        lower.setEnabled(!p->frozen && p->playing.octave > -mostOctaves);
        raise.setEnabled(!p->frozen && p->playing.octave < mostOctaves);
        doubling.setButtonText(p->playing.doubling == 0 ? "Off" : p->playing.doubling > 0 ? "Above" : "Below");
        toggle(doubling, p->playing.doubling != 0);
        repaint();
    }
    void resized() override
    {
        const auto c = columns(getWidth());
        const auto centred = [](juce::Rectangle<int> r, int height) { return r.withSizeKeepingCentre(r.getWidth(), height).translated(0, 1); }; // a button's body leaves its last pixels free
        mute.setBounds(centred(c.mute, 20)); solo.setBounds(centred(c.solo, 20));
        lower.setBounds(centred(c.octave.withWidth(22), 22));
        raise.setBounds(centred(c.octave.withLeft(c.octave.getRight() - 22), 22));
        doubling.setBounds(centred(c.doubling, 22));
    }
    juce::Rectangle<float> rangeBounds() const
    {
        const auto* p = player();
        const auto area = columns(getWidth()).range.withSizeKeepingCentre(columns(getWidth()).range.getWidth(), 19).toFloat();
        if (p == nullptr) return area;
        const float left = keyX(static_cast<float>(std::max(lowestKey, p->playing.low)), area), right = keyX(static_cast<float>(std::min(highestKey, p->playing.high) + 1), area);
        return area.withX(left).withRight(std::max(left + 12.0f, right));
    }
    struct Number { int role = 0; juce::Rectangle<float> area; bool out = false; };
    std::vector<Number> numbers() const
    {
        std::vector<Number> result;
        const auto* p = player();
        if (p == nullptr) return result;
        const auto keys = columns(getWidth()).range.toFloat(), bar = rangeBounds();
        for (const int role : view.picture().voices.roles)
        {
            if ((p->playing.roles >> role & 1u) == 0) continue;
            const int heard = view.sounding[static_cast<size_t>(role)];
            const int asked = heard + 12 * p->playing.octave;
            const int pitch = heard < 0 ? (p->playing.low + p->playing.high) / 2 : intoRange(asked, p->playing.low, p->playing.high);
            constexpr auto size = static_cast<float>(style::voiceNumberSize);
            float x = keyX(static_cast<float>(pitch) + 0.5f, keys) - size * 0.5f;
            if (!result.empty()) x = std::min(x, result.back().area.getX() - size - 2.0f); // the top voice comes first; none covers another
            result.push_back({ role, { x, bar.getCentreY() - size * 0.5f, size, size }, heard >= 0 && pitch != asked });
        }
        // Pushed out on the left by crowding: back inside, in order.
        float least = keys.getX();
        for (auto n = result.rbegin(); n != result.rend(); ++n) { n->area.setX(std::max(n->area.getX(), least)); least = n->area.getRight() + 2.0f; }
        return result;
    }
    void paint(juce::Graphics& g) override
    {
        const auto* p = player();
        if (p == nullptr) return;
        const auto c = columns(getWidth());
        const bool active = p->active(), chosen = view.session.selectedTrackIdentity() == track;
        if (over && !chosen)
        {
            g.setColour(palette::field.withAlpha(0.5f));
            g.fillRoundedRectangle(getLocalBounds().toFloat().withTrimmedLeft(4), static_cast<float>(metrics::controlRadius));
        }
        g.setColour(p->colour);
        g.fillRect(0, 0, 4, getHeight());
        const juce::Colour ink = active ? palette::text : palette::disabled;
        style::drawTrackIcon(g, p->icon.isNotEmpty() ? p->icon : style::trackIcon::fromName(p->name), c.icon.withSizeKeepingCentre(18, 18).toFloat(), active ? palette::secondary : palette::disabled);
        const auto font = active ? bold(metrics::body) : plain();
        text(g, style::shortenName(font, p->name, static_cast<float>(c.name.getWidth())), c.name.withHeight(getHeight()), font, ink);
        style::paintRangeBar(g, rangeBounds(), active, overRange, target, active ? juce::String() : "Rests");
        for (const auto& n : numbers()) style::paintVoiceNumber(g, n.area, view.numberOf(n.role), view.colourOf(n.role), n.out, n.role == view.picked);
        if (active)
            text(g, (p->playing.octave > 0 ? "+" : "") + juce::String(p->playing.octave), c.octave.withHeight(getHeight()), plain(), palette::text, juce::Justification::centred);
        const auto [state, colour] = status(*p);
        text(g, state, c.status.withHeight(getHeight()), plain(metrics::small), colour, juce::Justification::centredRight);
        if (chosen)
        {
            g.setColour(palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(getLocalBounds().toFloat().withTrimmedLeft(4).reduced(0.75f), static_cast<float>(metrics::controlRadius), 1.5f);
        }
    }
    static std::pair<juce::String, juce::Colour> status(const Orchestra::Player& p)
    {
        if (p.frozen) return { p.outOfDate ? "Out of date" : "Frozen", p.outOfDate ? palette::danger : palette::secondary };
        if (!p.active()) return { {}, palette::disabled };
        if (p.partHere) return { "Has a part", palette::danger };
        if (p.moved > 0) return { juce::String(p.moved) + " out", palette::text };
        if (p.silent) return { "No instrument", palette::secondary };
        if (p.written) return { "Written", palette::secondary };
        return { "OK", palette::secondary };
    }
    void updateTooltip(juce::Point<int> at)
    {
        const auto* p = player();
        if (p == nullptr) return;
        const auto c = columns(getWidth());
        if (at.x >= c.status.getX())
        {
            juce::StringArray lines;
            if (p->frozen) lines.add(p->outOfDate ? "The frozen audio is out of date: unfreeze the track to bring it up to date" : "The track is frozen: unfreeze it to change what it plays");
            if (p->active() && p->partHere) lines.add("Another part is on this track in the same bars: both play");
            if (p->moved > 0) lines.add(plural(p->moved, "note", "notes") + " out of the instrument's range, moved by octaves");
            if (p->silent) lines.add("The track has no instrument yet");
            if (p->written) lines.add("Its part was written: it no longer follows the source");
            if (lines.isEmpty() && p->active()) lines.add("Every note is inside the range");
            setTooltip(lines.joinIntoString(". "));
        }
        else if (c.range.contains(at.withY(c.range.getCentreY())))
        {
            const auto role = view.picked;
            const auto name = juce::String(roleNames[static_cast<size_t>(role)]);
            setTooltip((p->playing.roles >> role & 1u) != 0 ? "Click to take " + name + " from " + p->name : "Click to give " + name + " to " + p->name);
        }
        else setTooltip(p->name + (p->instrument.isEmpty() ? juce::String(": instrument not recognised, right-click to choose its range") : ": range of " + p->instrument));
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const bool now = rangeBounds().contains(e.position);
        updateTooltip(e.getPosition());
        setMouseCursor(now ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (!over || std::exchange(overRange, now) != now) { over = true; repaint(); }
    }
    void mouseExit(const juce::MouseEvent&) override { over = overRange = false; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override
    {
        dragged = -1;
        view.takeKeys();
        if (e.mods.isPopupMenu()) { selectTrack(); view.showPlayerMenu(track); return; }
        for (const auto& n : numbers()) if (n.area.contains(e.position)) dragged = n.role;
        if (dragged >= 0) { onNumber = true; return; }
        onNumber = false;
        if (!rangeBounds().contains(e.position)) selectTrack();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    { if (dragged >= 0 && e.mouseWasDraggedSinceMouseDown()) view.dragVoice(dragged, track, e.getEventRelativeTo(&view).getPosition()); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) return;
        const auto role = std::exchange(dragged, -1);
        if (role >= 0 && e.mouseWasDraggedSinceMouseDown()) { view.dropVoice(role, track, e.getEventRelativeTo(&view).getPosition(), e.mods.isAltDown()); return; }
        const auto* p = player();
        if (p == nullptr || e.mouseWasDraggedSinceMouseDown()) return;
        if (role >= 0 && role != view.picked) { view.pick(role); return; } // the first click picks the voice, the next takes it
        if (rangeBounds().contains(e.position)) view.apply(view.orchestra.setRoles(track, p->playing.roles ^ 1u << view.picked));
    }
    void setTarget(bool on) { if (std::exchange(target, on) != on) repaint(); }
    juce::ValueTree track;

private:
    int octaveNow() const { return player() != nullptr ? player()->playing.octave : 0; }
    void selectTrack()
    {
        if (view.session.selectedTrackIdentity() == track) return;
        for (int i = 0; i < view.session.trackNames().size(); ++i)
            if (view.session.trackIdentity(i) == track) { view.session.selectTrack(i); break; }
        if (view.onChanged) view.onChanged(); else view.refresh();
    }
    OrchestraView& view;
    style::MuteSoloButton mute { false }, solo { true };
    style::StepButton lower { false }, raise { true };
    juce::TextButton doubling;
    int dragged = -1;
    bool over = false, overRange = false, target = false, onNumber = false;
};

// Rows exist only for what is in view: a template may have hundreds of tracks.
class OrchestraView::Players final : public juce::Viewport
{
public:
    explicit Players(OrchestraView& o) : view(o)
    {
        setViewedComponent(&content, false);
        setScrollBarsShown(true, false);
        setTitle("Players");
    }
    ~Players() override { setViewedComponent(nullptr, false); }
    static constexpr int folderHeight = 22, rowHeight = 31;
    struct Line { juce::String folder; juce::ValueTree track; juce::String name; int top = 0; bool isFolder = false; };
    void refresh()
    {
        lines.clear();
        int y = 0;
        juce::String folder;
        for (const auto& p : view.picture().players)
        {
            if (view.onlyInUse && !p.active()) continue;
            if (p.folder != folder)
            {
                folder = p.folder;
                if (folder.isNotEmpty()) { lines.push_back({ folder, {}, view.session.folder(folder).name, y, true }); y += folderHeight; }
            }
            if (folder.isNotEmpty() && closed.count(folder) != 0) continue;
            lines.push_back({ folder, p.track, p.name, y, false });
            y += rowHeight;
        }
        content.setSize(getMaximumVisibleWidth(), std::max(y, 1));
        layoutRows();
        content.repaint();
        repaint();
    }
    int contentHeight() const { return content.getHeight(); }
    int rowsShown() const { return static_cast<int>(std::count_if(rows.begin(), rows.end(), [](const auto& row) { return row->isVisible(); })); }
    PlayerRow* rowAt(juce::Point<int> inView)
    {
        for (auto& row : rows)
            if (row->isVisible() && getLocalBounds().contains(getLocalPoint(&view, inView)) && row->getLocalBounds().contains(row->getLocalPoint(&view, inView))) return row.get();
        return nullptr;
    }
    PlayerRow* rowOf(const juce::ValueTree& track)
    {
        for (auto& row : rows) if (row->isVisible() && row->track == track) return row.get();
        return nullptr;
    }
    void repaintNumbers() { for (auto& row : rows) if (row->isVisible() && row->player() != nullptr && row->player()->active()) row->repaint(); }
    void setTarget(PlayerRow* target) { for (auto& row : rows) row->setTarget(row.get() == target); }
    void visibleAreaChanged(const juce::Rectangle<int>&) override { layoutRows(); }
    void resized() override
    {
        juce::Viewport::resized();
        content.setSize(getMaximumVisibleWidth(), content.getHeight());
        layoutRows();
    }
    void paint(juce::Graphics& g) override
    {
        if (!lines.empty()) return;
        g.setFont(plain());
        g.setColour(palette::secondary);
        g.drawFittedText(view.onlyInUse ? "No track has a voice yet." : "There are no MIDI tracks to play the voices yet. Add them with New Track or Ensemble.",
                         getLocalBounds().reduced(24), juce::Justification::centred, 3, 1.0f);
    }

private:
    struct Content final : juce::Component
    {
        explicit Content(Players& p) : owner(p) {}
        void paint(juce::Graphics& g) override
        {
            for (const auto& line : owner.lines)
            {
                if (!line.isFolder) continue;
                juce::Rectangle<int> area(0, line.top, getWidth(), folderHeight);
                if (!g.getClipBounds().intersects(area)) continue;
                style::drawDisclosure(g, area.withTrimmedLeft(8).removeFromLeft(16).toFloat(), owner.closed.count(line.folder) == 0, palette::secondary, 14.0f);
                text(g, line.name, area.withTrimmedLeft(26), bold(metrics::small), palette::secondary);
            }
        }
        void mouseUp(const juce::MouseEvent& e) override
        {
            for (const auto& line : owner.lines)
                if (line.isFolder && e.y >= line.top && e.y < line.top + folderHeight)
                {
                    if (owner.closed.erase(line.folder) == 0) owner.closed.insert(line.folder);
                    owner.refresh();
                    return;
                }
        }
        Players& owner;
    };
    void layoutRows()
    {
        const auto shown = getViewArea();
        size_t used = 0;
        for (const auto& line : lines)
        {
            if (line.isFolder || line.top + rowHeight <= shown.getY() || line.top >= shown.getBottom()) continue;
            if (used == rows.size()) { rows.push_back(std::make_unique<PlayerRow>(view)); content.addChildComponent(*rows.back()); }
            auto& row = *rows[used++];
            row.setBounds(0, line.top, content.getWidth(), rowHeight);
            row.show(line.track);
            row.setVisible(true);
        }
        for (; used < rows.size(); ++used) rows[used]->setVisible(false);
    }
    OrchestraView& view;
    std::vector<Line> lines;
    std::set<juce::String> closed; // folders, while the project is open
    std::vector<std::unique_ptr<PlayerRow>> rows;
    Content content { *this };
};

// ---- 3 · Expression & Output ---------------------------------------------------------------------

class OrchestraView::Output final : public juce::Component
{
public:
    explicit Output(OrchestraView& o) : view(o)
    {
        lines.setViewedComponent(&list, false);
        lines.setScrollBarsShown(true, false);
        lines.setScrollBarThickness(6);
        addAndMakeVisible(lines);
        const char* tips[] { "Each note gets its articulation from how it is played: legato, staccato, spiccato or sustain",
                             "The dynamics move CC1, CC11 or the velocity, as each articulation of the library asks",
                             "CC7 evens out how loud each articulation of a library is" };
        for (size_t i = 0; i < ticks.size(); ++i)
        {
            ticks[i].setTitle(names[i]);
            ticks[i].setTooltip(tips[i]);
            ticks[i].onClick = [this, i]
            {
                auto e = view.picture().expression;
                auto& on = i == 0 ? e.classify : i == 1 ? e.dynamics : e.levels;
                on = !on;
                view.apply(view.orchestra.setExpression(e, juce::String(names[i])));
            };
            addAndMakeVisible(ticks[i]);
        }
        sourcePart.onSelect = [this](int index) { view.apply(view.orchestra.setSourcePlays(index == 1)); };
        sourcePart.segment(0).setTooltip("The source part is muted while tracks play its voices");
        sourcePart.segment(1).setTooltip("The source part plays with the tracks");
        addAndMakeVisible(sourcePart);
        action.onClick = [this] { if (view.onCommand) view.onCommand(view.picture().linked > 0 ? command::orchestraWrite : command::orchestraLinkAgain); };
        action.setColour(juce::TextButton::buttonColourId, palette::content);
        addAndMakeVisible(action);
        setTitle("Expression and output");
    }
    void lookAndFeelChanged() override { action.setColour(juce::TextButton::buttonColourId, palette::content); }
    void refresh()
    {
        const auto& p = view.picture();
        const bool marks = !p.marks.empty(), on[] { p.expression.classify, marks && p.expression.dynamics, marks && p.expression.dynamics && p.expression.levels };
        for (size_t i = 0; i < ticks.size(); ++i)
        {
            ticks[i].setToggleState(on[i], juce::dontSendNotification);
            ticks[i].setEnabled(i == 0 || (marks && (i == 1 || p.expression.dynamics)));
        }
        list.setLines(p.libraries, view);
        sourcePart.setSelected(p.sourcePlays ? 1 : 0);
        const bool again = p.linked == 0 && p.written > 0;
        action.setButtonText(again ? "Link Again" : "Write to Tracks");
        action.setTooltip(again ? "The written parts follow the source again" : "The linked parts become ordinary parts you can edit");
        action.setEnabled(p.linked > 0 || p.written > 0);
        resized();
        repaint();
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(inset, 0);
        title = area.removeFromTop(42);
        area.removeFromBottom(inset);
        action.setBounds(area.removeFromBottom(30));
        area.removeFromBottom(8);
        link = area.removeFromBottom(20);
        area.removeFromBottom(2);
        sentence = area.removeFromBottom(34);
        count = area.removeFromBottom(22);
        // What is left holds the libraries and the options; a short panel leaves out the options' sentences.
        constexpr int captions = 3 * 22, box = 66, hints = 2 * 32;
        const int fixed = captions + 8 + 3 * (lineHeight + rowGap) + box + rowGap + lineHeight + 8;
        const int wanted = std::max(1, list.count()) * LibraryRow::height + 8;
        hinted = area.getHeight() >= fixed + hints + std::min(wanted, 3 * LibraryRow::height + 8);
        const auto caption = [&area](juce::Rectangle<int>& place) { place = area.removeFromTop(20); area.removeFromTop(2); };
        caption(librariesCaption);
        libraries = area.removeFromTop(juce::jlimit(LibraryRow::height + 8, std::max(LibraryRow::height + 8, wanted), area.getHeight() - (fixed - 22) - (hinted ? hints : 0)));
        lines.setBounds(libraries.reduced(0, 4));
        list.setSize(lines.getMaximumVisibleWidth(), std::max(list.count() * LibraryRow::height, 1));
        area.removeFromTop(8);
        caption(performanceCaption);
        const auto option = [&](size_t i)
        {
            rows[i] = area.removeFromTop(lineHeight);
            ticks[i].setBounds(rows[i].withLeft(rows[i].getRight() - lineHeight));
            area.removeFromTop(i == 0 || !hinted ? rowGap : 2);
            if (i > 0 && hinted) sentences[i - 1] = area.removeFromTop(30);
        };
        option(0);
        shares = area.removeFromTop(box);
        area.removeFromTop(rowGap);
        option(1);
        option(2);
        caption(outputCaption);
        source = area.removeFromTop(lineHeight);
        sourcePart.setBounds(source.withLeft(source.getRight() - 116).reduced(0, 2));
    }
    void paint(juce::Graphics& g) override
    {
        const auto& p = view.picture();
        panel(g, getLocalBounds(), palette::surface);
        heading(g, title, utf8("3 · EXPRESSION & OUTPUT"));
        const auto small = [&g](const juce::String& s, juce::Rectangle<int> area)
        {
            g.setFont(plain(metrics::small));
            g.setColour(palette::secondary);
            g.drawFittedText(s, area, juce::Justification::topLeft, 2, 1.0f);
        };
        text(g, "ARTICULATION LIBRARIES", librariesCaption, bold(metrics::small), palette::secondary);
        g.setColour(palette::field);
        g.fillRoundedRectangle(libraries.toFloat(), static_cast<float>(metrics::controlRadius));
        if (list.count() == 0) text(g, "The tracks that play appear here", libraries.reduced(8, 0), plain(metrics::small), palette::secondary);
        text(g, "PERFORMANCE", performanceCaption, bold(metrics::small), palette::secondary);
        for (size_t i = 0; i < rows.size(); ++i) row(g, rows[i], i == 1 ? utf8("Dynamics → CC1 / velocity") : juce::String(names[i]), ticks[i].isEnabled());
        paintShares(g);
        if (hinted)
        {
            small(dynamicsText(), sentences[0]);
            small(p.marks.empty() || !p.expression.dynamics ? "Works together with Dynamics."
                  : p.levelsDiffer ? "Evens out the articulations with the levels of each library."
                                   : "The libraries in use have no levels yet: nothing to even out.", sentences[1]);
        }
        text(g, "OUTPUT", outputCaption, bold(metrics::small), palette::secondary);
        text(g, "Source part", source, plain(), palette::text);

        int playing = 0, silent = 0, placed = 0, created = 0;
        unsigned given = 0;
        for (const auto& player : p.players)
            if (player.active()) { ++playing; silent += player.silent; created += player.made; given |= player.playing.roles; }
        for (const int role : p.voices.roles) placed += (given >> role & 1u) != 0;
        text(g, playing == 0 ? "No tracks yet" : plural(playing, "track", "tracks") + (created > 0 ? ", " + juce::String(created) + " new" : juce::String()),
             count, bold(metrics::heading), palette::text);
        const auto missing = static_cast<int>(p.voices.roles.size()) - placed;
        const auto without = static_cast<int>(std::count_if(p.libraries.begin(), p.libraries.end(), [](const auto& l) { return l.library.isEmpty(); }));
        small(playing == 0 ? "Pick a voice, then click the range of the track that plays it."
              : missing > 0 ? plural(missing, "voice has", "voices have") + " no track yet."
              : silent > 0 ? plural(silent, "track has", "tracks have") + " no instrument yet."
              : without > 0 && p.expression.classify ? plural(without, "track or family has", "tracks or families have") + " no library: notes only."
                                                     : juce::String("Every voice has its track."), sentence);
        if (playing == 0) return;
        const bool linked = p.linked > 0;
        style::drawIcon(g, linked ? style::Icon::chain : style::Icon::chainBroken, link.withWidth(14).withSizeKeepingCentre(14, 14).toFloat(), linked ? palette::accent : palette::secondary);
        text(g, linked && p.written > 0 ? juce::String(p.linked) + " linked, " + juce::String(p.written) + " written"
                : linked ? juce::String("Linked: tracks follow every change") : juce::String("Written: the parts are yours to edit"),
             link.withTrimmedLeft(20), plain(metrics::small), linked ? palette::accent : palette::secondary);
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            for (size_t i = 0; i < rows.size(); ++i)
                if (rows[i].contains(e.getPosition()) && ticks[i].isEnabled()) ticks[i].triggerClick();
    }
    // The player whose articulations show: the selected track, else the first in use.
    const Orchestra::Player* shown() const
    {
        const auto& p = view.picture();
        if (const auto* selected = p.player(view.session.selectedTrackIdentity())) return selected;
        const auto first = std::find_if(p.players.begin(), p.players.end(), [](const auto& player) { return player.active(); });
        return first != p.players.end() ? &*first : nullptr;
    }
    juce::String dynamicsText() const
    {
        const auto& p = view.picture();
        if (p.marks.empty()) return p.audio ? "No dynamics were read from the audio: the velocities are kept." : "The MIDI has no dynamics marks: its velocities are kept.";
        int low = dynamics::levels, high = -1;
        for (const auto& mark : p.marks) if (!mark.hairpin()) { low = std::min(low, mark.value); high = std::max(high, mark.value); }
        juce::String range;
        if (high >= 0) range << dynamics::names[low] << (low != high ? juce::String(" to ") + dynamics::names[high] : juce::String()) << ", ";
        return (p.audio ? "Read from the audio level: " : "From the source's dynamics: ") + range + plural(static_cast<int>(p.marks.size()), "mark.", "marks.");
    }

private:
    static constexpr const char* names[] { "Classify articulations", "Dynamics", "Level match (CC7)" };
    // A line of the articulation libraries: who, and the library, which opens the menu.
    struct LibraryRow final : juce::Button
    {
        static constexpr int height = 26;
        LibraryRow() : juce::Button("Library") {}
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            if (over || hasKeyboardFocus(true)) { g.setColour(style::colours::controlEdge.withAlpha(0.6f)); g.fillRect(getLocalBounds()); }
            auto area = getLocalBounds().reduced(8, 0);
            const bool none = line.library.isEmpty();
            const auto chosen = none ? utf8("No map · Pick") : line.library;
            style::drawDisclosure(g, area.removeFromRight(14).toFloat(), true, none ? palette::danger.brighter(0.3f) : juce::Colour(palette::accent), 12.0f);
            const int room = area.getWidth(), wanted = widthOf(plain(), chosen) + 4;
            // A narrow panel leaves out the count before it cuts a name.
            auto who = line.name;
            const auto counted = line.name + " (" + plural(static_cast<int>(line.tracks.size()), "track", "tracks") + ")";
            if (line.folder && widthOf(plain(), counted) + 10 + wanted <= room) who = counted;
            composer::text(g, chosen, area.removeFromRight(std::min(wanted, std::max(room / 2, room - widthOf(plain(), who) - 8))), plain(),
                 none ? palette::danger.brighter(0.3f) : juce::Colour(palette::accent), juce::Justification::centredRight);
            composer::text(g, who, area.withTrimmedRight(6), plain(), palette::text);
        }
        Orchestra::Library line;
    };
    struct List final : juce::Component
    {
        int count() const { return static_cast<int>(rows.size()); }
        void setLines(const std::vector<Orchestra::Library>& lines, OrchestraView& view)
        {
            while (rows.size() > lines.size()) rows.pop_back();
            while (rows.size() < lines.size())
            {
                rows.push_back(std::make_unique<LibraryRow>());
                auto* row = rows.back().get();
                row->onClick = [row, &view] { view.libraryMenu(row->line).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(row)); };
                addAndMakeVisible(row);
            }
            for (size_t i = 0; i < rows.size(); ++i)
            {
                rows[i]->line = lines[i];
                rows[i]->setTitle("Articulation library of " + lines[i].name + ": " + (lines[i].library.isEmpty() ? "No map" : lines[i].library));
                rows[i]->setTooltip(lines[i].library.isEmpty() ? "Choose an articulation library; without one the notes play as they are" : lines[i].library);
                rows[i]->repaint();
            }
            resized();
        }
        void resized() override
        { for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds(0, static_cast<int>(i) * LibraryRow::height, getWidth(), LibraryRow::height); }
        std::vector<std::unique_ptr<LibraryRow>> rows;
    };
    // The share of each articulation on the selected player.
    void paintShares(juce::Graphics& g) const
    {
        const auto& p = view.picture();
        panel(g, shares, palette::canvas);
        auto area = shares.reduced(8, 7);
        auto line = area.removeFromTop(14);
        const auto* player = shown();
        if (player == nullptr) { text(g, "No track yet", line, plain(metrics::small), palette::secondary); return; }
        const auto library = player->library.isEmpty() ? juce::String("No library") : player->library;
        text(g, library, line.removeFromRight(std::min(line.getWidth() / 2, widthOf(plain(metrics::small), library) + 2)), plain(metrics::small), palette::secondary, juce::Justification::centredRight);
        text(g, player->name, line, bold(metrics::small), palette::text);
        area.removeFromTop(6);
        const int total = std::accumulate(player->articulations.begin(), player->articulations.end(), 0);
        if (total == 0)
        {
            g.setFont(plain(metrics::small));
            g.setColour(palette::secondary);
            g.drawFittedText(!player->active() ? "Rests: no voice yet." : !p.expression.classify ? "Notes only, no articulations."
                             : !player->mapped ? "Pick a library to classify this track." : player->clash ? "Another part here has its own articulations." : "Nothing to play here.",
                             area, juce::Justification::topLeft, 2, 1.0f);
            return;
        }
        auto bar = area.removeFromTop(8).toFloat();
        area.removeFromTop(4);
        const float width = bar.getWidth();
        int x = area.getX(), y = area.getY();
        for (size_t i = 0; i < player->articulations.size(); ++i)
        {
            const int notes = player->articulations[i];
            if (notes == 0) continue;
            g.setColour(articulationColour(i));
            g.fillRect(bar.removeFromLeft(width * static_cast<float>(notes) / static_cast<float>(total)).withTrimmedRight(1.0f));
            const auto name = capitalised(articulationmap::articulationNames[i]) + " " + juce::String(juce::roundToInt(100.0 * notes / total)) + "%";
            const int room = widthOf(plain(metrics::small), name) + 12;
            if (x > area.getX() && x + room > area.getRight()) { x = area.getX(); y += 13; }
            if (y + 13 > shares.getBottom()) continue;
            g.fillRoundedRectangle(static_cast<float>(x), static_cast<float>(y) + 4.0f, 7.0f, 7.0f, 2.0f);
            text(g, name, { x + 11, y, room, 14 }, plain(metrics::small), palette::text);
            x += room + 10;
        }
    }

    OrchestraView& view;
    juce::Viewport lines;
    List list;
    std::array<Tick, 3> ticks;
    style::SegmentedControl sourcePart { { "Muted", "Plays" } };
    juce::TextButton action;
    std::array<juce::Rectangle<int>, 3> rows;
    std::array<juce::Rectangle<int>, 2> sentences;
    juce::Rectangle<int> title, librariesCaption, libraries, performanceCaption, shares, outputCaption, source, count, sentence, link;
    bool hinted = true;
};

class OrchestraView::DragNumber final : public juce::Component
{
public:
    DragNumber() { setInterceptsMouseClicks(false, false); setSize(20, 20); }
    void paint(juce::Graphics& g) override { style::paintVoiceNumber(g, getLocalBounds().toFloat(), number, colour, false, true); }
    int number = 1;
    juce::Colour colour;
};

// ---- The view ------------------------------------------------------------------------------------

namespace { constexpr int fixedCounts[] { 0, 3, 4, 5, 6 }; }

OrchestraView::OrchestraView(ProjectSession& s, Orchestra& o)
    : session(s), orchestra(o), source(std::make_unique<Source>(*this)), palette(std::make_unique<Palette>(*this)), notes(std::make_unique<Notes>(*this)),
      keyboard(std::make_unique<Keyboard>(*this)), players(std::make_unique<Players>(*this)), output(std::make_unique<Output>(*this)),
      dragNumber(std::make_unique<DragNumber>())
{
    setOpaque(true);
    setTitle("Orchestra");
    setWantsKeyboardFocus(true);
    sounding.fill(-1);
    for (auto* c : std::initializer_list<juce::Component*> { source.get(), palette.get(), notes.get(), keyboard.get(), players.get(), output.get() }) addAndMakeVisible(*c);
    addChildComponent(*dragNumber);
    for (size_t i = 0; i <= std::size(fixedCounts); ++i)
    {
        counts.push_back(std::make_unique<juce::TextButton>());
        auto& button = *counts.back();
        if (i < std::size(fixedCounts))
        {
            const int voices = fixedCounts[i];
            button.setButtonText(voices == 0 ? "Auto" : juce::String(voices));
            button.setTooltip(voices == 0 ? juce::String("As many voices as notes sound together") : juce::String(voices) + " voices");
            button.onClick = [this, voices] { setCount(voices); };
        }
        else
        {
            button.setTooltip("Other numbers of voices");
            button.onClick = [this] { showCountMenu(); };
        }
        button.setTitle("Voices: " + button.getButtonText());
        addAndMakeVisible(button);
    }
    followLines.setTooltip("Each voice goes on from its own last note with the smallest movement");
    topDown.setTooltip("The highest note is voice 1, the next voice 2, and so on");
    followLines.onClick = [this] { auto v = picture().settings; v.topDown = false; apply(orchestra.setSettings(v, "Follow lines")); };
    topDown.onClick = [this] { auto v = picture().settings; v.topDown = true; apply(orchestra.setSettings(v, "Top down")); };
    newTrack.setButtonText(utf8("+ New Track ▾"));
    newEnsemble.setButtonText(utf8("+ Ensemble ▾"));
    newTrack.setTooltip("Create a track for one player");
    newEnsemble.setTooltip("Create the tracks of a section and give them the voices");
    newTrack.onClick = [this] { showNewTrackMenu(); };
    newEnsemble.onClick = [this] { showEnsembleMenu(); };
    allTracks.onClick = [this] { onlyInUse = false; refresh(); };
    inUse.onClick = [this] { onlyInUse = true; refresh(); };
    detach.onClick = [this] { if (onDetach) onDetach(); };
    for (auto* b : std::initializer_list<juce::Component*> { &followLines, &topDown, &newTrack, &newEnsemble, &allTracks, &inUse, &detach }) addAndMakeVisible(*b);
    lookAndFeelChanged();
}
OrchestraView::~OrchestraView() = default;
void OrchestraView::lookAndFeelChanged()
{
    for (auto* b : { &newTrack, &newEnsemble }) b->setColour(juce::TextButton::textColourOffId, style::colours::create);
}
void OrchestraView::setDetached(bool on) { detach.setVisible(!on); resized(); }

int OrchestraView::numberOf(int role) const
{
    const auto& roles = picture().voices.roles;
    const auto found = std::find(roles.begin(), roles.end(), role);
    return found == roles.end() ? 0 : static_cast<int>(found - roles.begin()) + 1;
}
int OrchestraView::voiceCount() const { return static_cast<int>(picture().voices.roles.size()); }

void OrchestraView::refresh()
{
    const auto& p = picture();
    // Notes that are gone leave the selection; a picked voice that is gone gives way to the nearest one.
    selected.erase(std::remove_if(selected.begin(), selected.end(), [&p](const juce::ValueTree& note)
    { return std::none_of(p.notes.begin(), p.notes.end(), [&note](const auto& n) { return n.note == note && n.role >= 0; }); }), selected.end());
    if (numberOf(picked) == 0 && !p.voices.roles.empty())
        picked = *std::min_element(p.voices.roles.begin(), p.voices.roles.end(), [this](int a, int b) { return std::abs(a - picked) < std::abs(b - picked); });
    for (auto& line : lines) line.clear();
    for (const auto& note : p.notes)
    {
        if (note.role < 0) continue;
        lines[static_cast<size_t>(note.role)].push_back({ note.start, note.pitch });
    }
    for (auto& line : lines) std::sort(line.begin(), line.end());
    if (lookBeat > p.length) { lookBeat = 0; lookFromClick = false; }

    const int fixed = p.settings.voices;
    bool shownCount = false;
    for (size_t i = 0; i < std::size(fixedCounts); ++i) { const bool on = fixedCounts[i] == fixed; toggle(*counts[i], on); shownCount |= on; }
    counts[0]->setButtonText(utf8("Auto · ") + juce::String(p.voices.together));
    toggle(*counts.back(), !shownCount);
    counts.back()->setButtonText(shownCount ? utf8("▾") : juce::String(fixed) + utf8(" ▾"));
    toggle(followLines, !p.settings.topDown);
    toggle(topDown, p.settings.topDown);
    toggle(allTracks, !onlyInUse);
    toggle(inUse, onlyInUse);
    source->refresh();
    output->refresh();
    notes->refresh();
    readSounding();
    players->refresh();
    palette->repaint();
    keyboard->repaint();
    resized(); // the players' panel is as tall as its rows
    repaint();
}
void OrchestraView::readSounding()
{
    sounding.fill(-1);
    for (size_t role = 0; role < lines.size(); ++role)
    {
        const auto& line = lines[role];
        if (line.empty()) continue;
        // The last note that started by now, the highest when several did; before the first, the first.
        const auto after = std::upper_bound(line.begin(), line.end(), std::pair(lookBeat + 1.0e-4, 0));
        sounding[role] = after == line.begin() ? line.front().second : std::prev(after)->second;
    }
}
void OrchestraView::look(double beat, bool fromClick)
{
    lookFromClick = fromClick;
    if (std::abs(beat - lookBeat) < 1.0e-9) return;
    const auto before = sounding;
    const auto& p = picture();
    meter::Bar was, now;
    const auto bars = session.timeSignatures();
    const bool known = meter::barAt(bars, p.start + lookBeat, was) && meter::barAt(bars, p.start + beat, now);
    lookBeat = beat;
    readSounding();
    const bool newBar = !known || was.number != now.number;
    if (newBar) notes->repaint();
    if (newBar || before != sounding) keyboard->repaint();
    if (before != sounding) players->repaintNumbers();
}
void OrchestraView::movePlayhead(double beat)
{
    if (!isShowing()) return;
    const auto& p = picture();
    if (!p.item.isValid()) return;
    const double here = beat - p.start;
    const bool rolling = session.isPlaying();
    notes->setPlayhead(here, rolling);
    const bool inside = here >= 0 && here < p.length;
    if (inside && (rolling || !lookFromClick)) look(here, false);
}
void OrchestraView::apply(const juce::Result& result, const juce::String& done)
{
    if (onStatus && (result.failed() || done.isNotEmpty())) onStatus(result.failed() ? result.getErrorMessage() : done, result.failed());
    if (onChanged) onChanged();
    refresh();
}
void OrchestraView::setCount(int voices)
{
    auto v = picture().settings;
    v.voices = voices;
    apply(orchestra.setSettings(v, "Number of voices"));
}
void OrchestraView::pick(int role)
{
    picked = role;
    if (!selected.empty()) { apply(orchestra.setNoteRole(selected, role)); return; }
    palette->repaint();
    notes->repaint();
    players->repaintNumbers();
}
void OrchestraView::selectNotes(std::vector<juce::ValueTree> next)
{
    if (next == selected) return;
    selected = std::move(next);
    notes->repaint();
}
bool OrchestraView::canGiveVoice(int number) const
{
    return orchestra.any() && number >= 1 && number <= voiceCount() && (!selected.empty() || picture().player(session.selectedTrackIdentity()) != nullptr);
}
juce::Result OrchestraView::giveVoice(int number)
{
    if (number < 1 || number > voiceCount()) return juce::Result::fail("There is no voice " + juce::String(number) + ".");
    const int role = picture().voices.roles[static_cast<size_t>(number - 1)];
    if (!selected.empty()) return orchestra.setNoteRole(selected, role);
    const auto* player = picture().player(session.selectedTrackIdentity());
    if (player == nullptr) return juce::Result::fail("Select a MIDI track to give the voice to.");
    return orchestra.setRoles(player->track, player->playing.roles ^ 1u << role);
}
bool OrchestraView::keyPressed(const juce::KeyPress& key)
{
    if (question != nullptr) return false;
    if (key == juce::KeyPress(juce::KeyPress::escapeKey) && !selected.empty()) { selectNotes({}); return true; }
    if (!key.getModifiers().isAnyModifierKeyDown())
        if (const auto digit = key.getTextCharacter(); digit >= '1' && digit <= '8')
        {
            const int number = digit - '0';
            if (number <= voiceCount()) pick(picture().voices.roles[static_cast<size_t>(number - 1)]); // the selected notes, else the voice in hand
            return true;
        }
    return false;
}
void OrchestraView::linkAgain()
{
    const int edited = orchestra.editedParts();
    if (edited == 0) { apply(orchestra.linkAgain(false), "The tracks follow the source again."); return; }
    style::NoticeContent content;
    content.title = "Link again";
    content.heading = edited == 1 ? "One written part was edited" : juce::String(edited) + " written parts were edited";
    content.body = edited == 1 ? "Replace it with what the voices play now, or keep it as it is and link only the others?"
                               : "Replace them with what the voices play now, or keep them as they are and link only the others?";
    content.question = true;
    content.cancel = "Cancel";
    content.secondary = "Replace";
    content.primary = "Keep Edited";
    juce::Component::SafePointer<OrchestraView> safe(this);
    const auto close = [safe](std::optional<bool> keep)
    {
        juce::MessageManager::callAsync([safe, keep]
        {
            if (!safe) return;
            safe->question.reset();
            if (keep) safe->apply(safe->orchestra.linkAgain(*keep));
            safe->takeKeys();
        });
    };
    question = std::make_unique<style::NoticeBox>(content, [close] { close(false); }, [close] { close(true); }, [close] { close(std::nullopt); });
    addAndMakeVisible(*question);
    question->setBounds(getLocalBounds());
    if (isShowing()) question->grabKeyboardFocus();
}

// ---- Menus ---------------------------------------------------------------------------------------

void OrchestraView::showCountMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<OrchestraView> safe(this);
    for (int n = 1; n <= mostVoices; ++n)
    {
        if (std::find(std::begin(fixedCounts), std::end(fixedCounts), n) != std::end(fixedCounts)) continue;
        juce::PopupMenu::Item item(plural(n, "voice", "voices"));
        item.setID(-1).setTicked(picture().settings.voices == n);
        item.action = [safe, n] { if (safe) safe->setCount(n); };
        menu.addItem(std::move(item));
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(*counts.back()));
}
void OrchestraView::showNewTrackMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<OrchestraView> safe(this);
    struct Family { const char* name; std::vector<const char*> instruments; };
    static const std::vector<Family> families {
        { "Strings", { "Violins I", "Violins II", "Violas", "Cellos", "Basses", "Solo Violin", "Solo Viola", "Solo Cello", "Harp" } },
        { "Woodwinds", { "Piccolo", "Flute", "Oboe", "Cor Anglais", "Clarinet", "Bass Clarinet", "Bassoon", "Contrabassoon" } },
        { "Brass", { "Horns", "Trumpets", "Trombones", "Bass Trombone", "Tuba" } },
        { "Percussion and Keyboards", { "Timpani", "Glockenspiel", "Xylophone", "Marimba", "Celesta", "Piano" } } };
    for (const auto& family : families)
    {
        juce::PopupMenu sub;
        for (const auto* name : family.instruments)
        {
            juce::PopupMenu::Item item(name);
            item.setID(-1);
            item.action = [safe, name = juce::String(name)]
            {
                if (!safe) return;
                juce::ValueTree created;
                safe->apply(safe->orchestra.addTrack(name, created), name + " added. It has no instrument yet.");
            };
            sub.addItem(std::move(item));
        }
        menu.addSubMenu(family.name, sub);
    }
    if (presetMenu)
        menu.addSubMenu("Track Presets", presetMenu([safe](const juce::ValueTree& preset, const juce::String& name)
        {
            if (!safe) return;
            juce::StringArray missing;
            juce::ValueTree created;
            const auto result = safe->orchestra.addPreset(preset, missing, created);
            safe->apply(result, missing.isEmpty() ? name + " added." : name + " added. Not found: " + missing.joinIntoString(", ") + ".");
        }));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(newTrack));
}
void OrchestraView::showEnsembleMenu()
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<OrchestraView> safe(this);
    const auto& all = Orchestra::ensembles();
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
    {
        juce::PopupMenu::Item item(all[static_cast<size_t>(i)].name);
        item.setID(-1);
        item.action = [safe, i, name = juce::String(all[static_cast<size_t>(i)].name)]
        { if (safe) safe->apply(safe->orchestra.addEnsemble(i), name + " added, with the voices from the top."); };
        menu.addItem(std::move(item));
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(newEnsemble));
}
void OrchestraView::showNoteMenu()
{
    if (selected.empty()) return;
    juce::PopupMenu menu;
    juce::Component::SafePointer<OrchestraView> safe(this);
    menu.addSectionHeader(plural(static_cast<int>(selected.size()), "note", "notes"));
    const auto add = [&](const juce::String& name, int role)
    {
        juce::PopupMenu::Item item(name);
        item.setID(-1);
        item.action = [safe, role] { if (safe) safe->apply(safe->orchestra.setNoteRole(safe->selected, role)); };
        menu.addItem(std::move(item));
    };
    for (const int role : picture().voices.roles) add(juce::String(numberOf(role)) + "  " + roleNames[static_cast<size_t>(role)], role);
    menu.addSeparator();
    add("As Found", -1);
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
}
void OrchestraView::showPlayerMenu(const juce::ValueTree& track)
{
    const auto* player = picture().player(track);
    if (player == nullptr) return;
    juce::PopupMenu menu, ranges;
    juce::Component::SafePointer<OrchestraView> safe(this);
    menu.addSectionHeader(player->name);
    for (const int role : picture().voices.roles)
    {
        juce::PopupMenu::Item item(juce::String(numberOf(role)) + "  " + roleNames[static_cast<size_t>(role)]);
        item.setID(-1).setTicked((player->playing.roles >> role & 1u) != 0).setEnabled(!player->frozen);
        item.action = [safe, track, roles = player->playing.roles ^ 1u << role] { if (safe) safe->apply(safe->orchestra.setRoles(track, roles)); };
        menu.addItem(std::move(item));
    }
    menu.addSeparator();
    const auto chosen = [&](const juce::String& name, const juce::String& value, bool ticked)
    {
        juce::PopupMenu::Item item(name);
        item.setID(-1).setTicked(ticked);
        item.action = [safe, track, value] { if (safe) safe->apply(safe->orchestra.setInstrument(track, value)); };
        ranges.addItem(std::move(item));
    };
    const auto own = Orchestra::instrumentOf(player->icon, player->name);
    chosen(own.isEmpty() ? juce::String("Full range") : "From the track: " + own, {}, player->instrument == own);
    ranges.addSeparator();
    for (const auto& name : Orchestra::instruments()) chosen(name, name, player->instrument == name && player->instrument != own);
    menu.addSubMenu("Range", ranges);
    if (player->linked)
    {
        juce::PopupMenu::Item item("Write This Part");
        item.setID(-1);
        item.action = [safe, part = player->part] { if (safe) safe->apply(safe->orchestra.write(part)); };
        menu.addItem(std::move(item));
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition());
}

OrchestraView::RowPlace OrchestraView::rowPlace(const juce::ValueTree& track) const
{
    auto* row = players->rowOf(track);
    if (row == nullptr) return {};
    RowPlace place { row, row->rangeBounds(), {} };
    for (const auto& n : row->numbers()) place.numbers.push_back(n.area);
    return place;
}
juce::Rectangle<float> OrchestraView::noteBounds(const Orchestra::Note& note) const { return notes->boundsOf(note); }
int OrchestraView::rowsShown() const { return players->rowsShown(); }
int OrchestraView::listHeight() const { return players->contentHeight(); }

// ---- Articulation libraries ----------------------------------------------------------------------

juce::PopupMenu OrchestraView::libraryMenu(const Orchestra::Library& line)
{
    juce::PopupMenu menu;
    juce::Component::SafePointer<OrchestraView> safe(this);
    const auto add = [&](const juce::String& name, bool ticked, std::function<void()> action)
    {
        juce::PopupMenu::Item item(name);
        item.setID(-1).setTicked(ticked);
        item.action = std::move(action);
        menu.addItem(std::move(item));
    };
    add("No map", line.library.isEmpty(), [safe, tracks = line.tracks] { if (safe) safe->chooseLibrary(tracks, {}); });
    menu.addSeparator();
    auto* store = libraries ? libraries() : nullptr;
    if (store != nullptr) store->refresh();
    bool any = false;
    if (store != nullptr)
        for (const auto& entry : store->entries())
            if (entry.result.map)
            {
                any = true;
                add(entry.result.map->library, entry.result.map->library == line.library, [safe, tracks = line.tracks, map = *entry.result.map] { if (safe) safe->chooseLibrary(tracks, map); });
            }
    if (any) menu.addSeparator();
    add(utf8("Articulation Libraries Settings…"), false, [safe] { if (safe && safe->onCommand) safe->onCommand(command::openArticulationLibraries); });
    return menu;
}
void OrchestraView::chooseLibrary(const std::vector<juce::ValueTree>& tracks, std::optional<articulationmap::Map> library)
{
    const auto run = [safe = juce::Component::SafePointer<OrchestraView>(this), tracks, library]
    {
        if (!safe) return;
        const auto result = safe->orchestra.setLibrary(tracks, library ? &*library : nullptr);
        safe->apply(result);
        if (result.failed() || !library) return;
        if (const auto warnings = articulationmap::buildRows(*library).warnings; !warnings.isEmpty())
            style::Dialog::notify(safe.getComponent(), "Some rows are not complete", warnings.joinIntoString("\n"));
    };
    const auto edited = library ? orchestra.editedRows(tracks) : 0;
    if (edited == 0) { run(); return; }
    // D128: rows made by hand are never replaced without asking.
    libraryDialog = style::Dialog::showScopedAsync(style::Dialog::Options()
        .withTitle(edited == 1 ? "Replace the rows of an Articulation Split?" : "Replace the rows of " + juce::String(edited) + " Articulation Splits?")
        .withMessage("\"" + library->library + "\" will replace the rows, including the changes you made to them. You can undo it.")
        .withAssociatedComponent(this).withButton("Replace", 1).withButton("Cancel", 0),
        [run](int result) { if (result == 1) run(); });
}

// ---- Dragging a voice ----------------------------------------------------------------------------

void OrchestraView::dragVoice(int role, const juce::ValueTree& from, juce::Point<int> at)
{
    dragNumber->number = numberOf(role);
    dragNumber->colour = colourOf(role);
    dragNumber->setCentrePosition(at);
    dragNumber->setVisible(true);
    dragNumber->toFront(false);
    dragNumber->repaint();
    auto* row = players->rowAt(at);
    players->setTarget(row != nullptr && row->track != from ? row : nullptr);
}
void OrchestraView::dropVoice(int role, const juce::ValueTree& from, juce::Point<int> at, bool copy)
{
    dragNumber->setVisible(false);
    players->setTarget(nullptr);
    auto* row = players->rowAt(at);
    if (row == nullptr || row->track == from || row->player() == nullptr) return;
    const auto to = row->track;
    if (from.isValid() && !copy) apply(orchestra.moveRole(from, to, role));
    else apply(orchestra.setRoles(to, row->player()->playing.roles | 1u << role));
}

// ---- Layout --------------------------------------------------------------------------------------

void OrchestraView::takeKeys() { if (isShowing()) grabKeyboardFocus(); }
void OrchestraView::mouseDown(const juce::MouseEvent&) { takeKeys(); }
void OrchestraView::resized()
{
    auto area = getLocalBounds();
    const int width = area.getWidth(), gap = metrics::sectionGap;
    source->setBounds(area.removeFromLeft(juce::jlimit(200, 264, width / 5)));
    output->setBounds(area.removeFromRight(juce::jlimit(200, 286, width / 5)));
    area.reduce(gap, 0);
    auto top = area.removeFromTop(32);
    const auto place = [&top](juce::Component& c, int w, int space) { c.setBounds(top.removeFromRight(w).withSizeKeepingCentre(w, 26)); top.removeFromRight(space); };
    const auto fit = [](juce::TextButton& b) { return widthOf(bold(metrics::body), b.getButtonText().trimCharactersAtEnd(utf8("▾"))) + (b.getButtonText().contains(utf8("▾")) ? 24 : 14); };
    if (detach.isVisible()) { detach.setBounds(top.removeFromRight(20).withSizeKeepingCentre(20, 20)); top.removeFromRight(8); }
    place(topDown, fit(topDown), 4);
    place(followLines, fit(followLines), 10);
    for (size_t i = counts.size(); i-- > 0;) place(*counts[i], std::max(22, fit(*counts[i])), i == 0 ? 0 : 3);
    headingArea = top;
    auto voices = area.removeFromTop(juce::jlimit(150, 220, area.getHeight() / 4));
    palette->setBounds(voices.removeFromLeft(juce::jlimit(150, 182, area.getWidth() / 4)));
    notes->setBounds(voices);
    keyboard->setBounds(area.removeFromTop(44));
    const int listHeight = std::min(area.getHeight() - 40, std::max(players->contentHeight(), 100) + 6);
    auto list = area.removeFromTop(std::max(40, listHeight));
    auto footer = area.removeFromTop(36);
    players->setBounds(list.withTrimmedTop(6));
    footer.reduce(8, 5);
    newTrack.setBounds(footer.removeFromLeft(fit(newTrack) + 4));
    footer.removeFromLeft(6);
    newEnsemble.setBounds(footer.removeFromLeft(fit(newEnsemble) + 4));
    inUse.setBounds(footer.removeFromRight(fit(inUse)));
    footer.removeFromRight(4);
    allTracks.setBounds(footer.removeFromRight(fit(allTracks)));
    if (question) question->setBounds(getLocalBounds());
}
void OrchestraView::paint(juce::Graphics& g)
{
    g.fillAll(composer::palette::background);
    heading(g, headingArea, utf8("2 · VOICES & PLAYERS"));
    panel(g, palette->getBounds().getUnion(notes->getBounds()), composer::palette::canvas);
    panel(g, players->getBounds().withTrimmedTop(-6).withBottom(newTrack.getBottom() + 5), composer::palette::surface);
}
}

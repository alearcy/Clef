#pragma once
// D86: the score lane of the MIDI editor, included by PianoRoll.cpp. It writes the open parts as notation on the
// roll's own time axis and never edits a note: a click selects the source note or moves the playhead.
#include "ScoreLayout.h"
#include <BinaryData.h>

namespace composer
{
struct PianoRoll::ScoreLane : juce::Component
{
    static constexpr int toolbar = 28, collapsedHeight = toolbar;
    static constexpr float staffSpace = 8.0f;

    struct Written
    {
        ProjectSession::ScoreTrack source;
        score::Score score;
    };
    struct Hit { juce::Rectangle<float> area; juce::ValueTree note; };

    explicit ScoreLane(PianoRoll& p) : owner(p)
    {
        setTitle("Score of the open parts. Click a note to select it, elsewhere to move the playhead.");
        metrics = score::Metrics::parse(juce::String::fromUTF8(ClefScoreData::Bravura_json, ClefScoreData::Bravura_jsonSize));
        bravura = juce::Typeface::createSystemTypefaceFor(ClefScoreData::Bravura_otf, ClefScoreData::Bravura_otfSize);

        setup(fold, "Collapse or expand the score lane", [this]
        {
            auto view = owner.session.scoreRollView();
            view.collapsed = !view.collapsed;
            apply(view);
        });
        setup(concert, "Show the score at concert pitch", [this] { if (owner.session.scoreRollView().transposed) owner.toggleScoreTransposed(); });
        setup(transposed, "Show each track's transposed part", [this] { if (!owner.session.scoreRollView().transposed) owner.toggleScoreTransposed(); });
        concert.setConnectedEdges(juce::Button::ConnectedOnRight);
        transposed.setConnectedEdges(juce::Button::ConnectedOnLeft);
        setup(advanced, "Score settings of the active track", [this] { owner.editScoreSettings(); });
        setup(applyTiming, "Write the displayed start and length of the selected notes to the MIDI", [this] { owner.applyScoreTiming(); });
        setup(close, "Hide the score lane", [this] { owner.toggleScore(); });
        detail.setSliderStyle(juce::Slider::LinearHorizontal);
        detail.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        detail.setRange(0.0, 1.0, 0.01);
        detail.setTitle("Notation detail, clean to faithful");
        detail.setWantsKeyboardFocus(false);
        detail.onValueChange = [this] { setDetail(detail.getValue()); };
        addAndMakeVisible(detail);
    }

    void setup(juce::TextButton& button, const juce::String& tip, std::function<void()> action)
    {
        button.setTooltip(tip);
        button.setWantsKeyboardFocus(false);
        button.onClick = std::move(action);
        addAndMakeVisible(button);
    }

    bool collapsed() const { return owner.session.scoreRollView().collapsed; }

    void apply(const ProjectSession::ScoreRollView& view)
    {
        owner.session.setScoreRollView(view);
        read();
        owner.resized();
        owner.repaintAll();
        if (owner.onPartsChanged) owner.onPartsChanged();
    }

    // The active part's track: the toolbar's slider and settings act on it.
    juce::ValueTree activeTrack() const { return owner.session.selectedPart().getParent(); }

    void setDetail(double value)
    {
        const auto track = activeTrack();
        if (!track.isValid()) return;
        auto settings = owner.session.scoreSettings(track);
        if (std::abs(settings.display.faithful - value) < 1.0e-9) return;
        settings.display.faithful = value;
        owner.report(owner.session.setScoreSettings(track, settings));
        read();
        repaint();
        if (owner.onPartsChanged) owner.onPartsChanged();
    }

    void read()
    {
        written.clear();
        if (owner.scoreShown() && !collapsed())
            for (auto& source : owner.session.scoreTracks())
            {
                auto result = score::transcribe(source.input, source.settings.display);
                written.push_back({ std::move(source), std::move(result) });
            }
        const auto view = owner.session.scoreRollView();
        fold.setButtonText(juce::String::fromUTF8(view.collapsed ? "›" : "⌄"));
        concert.setToggleState(!view.transposed, juce::dontSendNotification);
        transposed.setToggleState(view.transposed, juce::dontSendNotification);
        const auto track = activeTrack();
        detail.setEnabled(track.isValid());
        advanced.setEnabled(track.isValid());
        applyTiming.setEnabled(track.isValid());
        if (track.isValid())
            detail.setValue(owner.session.scoreSettings(track).display.faithful, juce::dontSendNotification);
        sounding.clear();
        repaint();
    }

    void setSounding(double editorBeat)
    {
        std::vector<juce::ValueTree> next;
        const auto beat = editorBeat + owner.session.editorOriginInBeats();
        if (owner.session.isPlaying())
            for (const auto& track : written)
                for (const auto& note : track.source.input.notes)
                    if (beat >= note.start && beat < note.start + note.length)
                        next.push_back(track.source.notes[(size_t) note.id]);
        if (next == sounding) return;
        sounding = std::move(next);
        repaint();
    }

    void resized() override
    {
        auto bar = toolbarBounds().reduced(4, 3);
        fold.setBounds(bar.removeFromLeft(22));
        // "Score" stays in the header column; the controls start on the roll's time area.
        bar = bar.withLeft(owner.keyWidth + 8);
        concert.setBounds(bar.removeFromLeft(66));
        transposed.setBounds(bar.removeFromLeft(84));
        bar.removeFromLeft(52); // "Clean"
        detail.setBounds(bar.removeFromLeft(140));
        bar.removeFromLeft(60); // "Faithful"
        advanced.setBounds(bar.removeFromLeft(88));
        close.setBounds(bar.removeFromRight(22));
        bar.removeFromRight(8);
        applyTiming.setBounds(bar.removeFromRight(std::min(190, bar.getWidth())));
    }

    // The x of a project beat in this component.
    double originX() const
    {
        return owner.keyWidth - owner.viewport->getViewPositionX()
             - (owner.session.editorOriginInBeats() - owner.displayShiftInBeats()) * owner.pixelsPerQuarter;
    }

    juce::Rectangle<int> toolbarBounds() const { return { 0, 0, getWidth(), toolbar }; }
    juce::Rectangle<int> body() const { return getLocalBounds().withTrimmedTop(toolbar); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(style::colours::automationHeader);
        paintCaptions(g);
        if (collapsed()) return;
        const auto area = body();
        g.setColour(style::colours::canvas);
        g.fillRect(area.withTrimmedLeft(owner.keyWidth));
        hits.clear();
        if (!metrics || bravura == nullptr) return;
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(area);
        float top = (float) area.getY() - (float) scroll;
        for (const auto& track : written)
        {
            score::View view;
            view.pixelsPerQuarter = owner.pixelsPerQuarter;
            view.originX = originX();
            view.staffSpace = staffSpace;
            view.top = top;
            view.visibleLeft = owner.keyWidth;
            view.visibleRight = getWidth();
            const auto layout = score::layoutScore(track.score, *metrics, view);
            if (top + layout.height > (float) area.getY() && top < (float) area.getBottom())
                paintTrack(g, track, view, layout);
            top += layout.height;
        }
        contentHeight = (int) std::ceil(top - (float) area.getY() + (float) scroll);
    }

    void paintTrack(juce::Graphics& g, const Written& track, const score::View& view, const score::Layout& layout)
    {
        std::vector<juce::Colour> colours(layout.sources.size());
        for (size_t i = 0; i < layout.sources.size(); ++i)
        {
            colours[i] = style::colours::text;
            for (const auto id : layout.sources[i])
            {
                const auto& note = track.source.notes[(size_t) id];
                if (std::find(sounding.begin(), sounding.end(), note) != sounding.end()) { colours[i] = style::colours::accent; break; }
                if (owner.isSelected(note)) colours[i] = style::colours::scoreSelected;
            }
        }
        {
            const juce::Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(getLocalBounds().withTrimmedLeft(owner.keyWidth));
            drawItems(g, layout.items, &colours, 0.0f);
            for (const auto& head : layout.heads)
                hits.push_back({ { head.x, head.y, head.width, head.height }, track.source.notes[(size_t) head.sourceId] });
            if (!layout.staves.empty())
            {
                g.setColour(style::colours::text);
                g.setFont(style::font(style::metrics::small).italicised());
                for (const auto& [beat, name] : track.source.directions)
                    g.drawText(name, juce::Rectangle<float>((float) view.timeX(beat), layout.staves.front().top - 3.5f * staffSpace, 120.0f, 14.0f),
                               juce::Justification::centredLeft);
            }
        }
        if (!layout.staves.empty()) paintScoreDynamics(g, track, view, layout);
        if (layout.staves.empty()) return;
        // The clef, key and meter in force at the left edge sit in the header column, so they never cover a note.
        std::vector<score::Item> header;
        const auto left = std::max(0.0, (owner.keyWidth - view.originX) / view.pixelsPerQuarter);
        const auto width = score::layoutHeader(track.score, *metrics, view, left, header);
        const auto x = (float) owner.keyWidth - width - 2.0f;
        g.setColour(style::colours::scoreStaff);
        for (const auto& staff : layout.staves)
            for (int line = 0; line < 5; ++line)
                if (staff.clef != score::Clef::rhythm || line == 2)
                    g.fillRect(x, staff.top + (float) line * staffSpace - 0.5f, (float) owner.keyWidth - x, 1.0f);
        drawItems(g, header, nullptr, x);
        const auto above = (int) (layout.staves.front().top - 3.5f * staffSpace) - 14;
        static const char* names[] { "treble", "bass", "alto", "tenor", "rhythmic" };
        const auto clef = track.score.staves.size() > 1 ? juce::String("grand")
                        : juce::String(names[(int) track.score.staves.front().clef]);
        const auto kind = (track.source.settings.display.clef == score::ClefChoice::automatic ? juce::String::fromUTF8("auto · ") : juce::String()) + clef;
        g.setColour(style::colours::text);
        g.setFont(style::font(style::metrics::small));
        const int kindWidth = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), kind) + 2;
        g.drawText(track.source.name, 6, above, std::max(0, owner.keyWidth - kindWidth - 14), 14, juce::Justification::centredLeft);
        g.setColour(style::colours::secondary);
        g.drawText(kind, owner.keyWidth - kindWidth - 4, above, kindWidth, 14, juce::Justification::centredRight);
    }

    // Under the staff, or between the two staves of a grand staff.
    void paintScoreDynamics(juce::Graphics& g, const Written& track, const score::View& view, const score::Layout& layout) const
    {
        static const char32_t glyphs[] { 0xE52A, 0xE52B, 0xE520, 0xE52C, 0xE52D, 0xE522, 0xE52F, 0xE530 };
        const juce::Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(getLocalBounds().withTrimmedLeft(owner.keyWidth));
        const auto y = layout.staves.size() > 1 ? (layout.staves.front().bottom + layout.staves.back().top) / 2.0f + staffSpace
                                                : layout.staves.back().bottom + 4.0f * staffSpace;
        g.setColour(style::colours::text);
        const juce::Font font(juce::FontOptions(bravura).withPointHeight(4.0f * staffSpace));
        for (const auto& mark : track.source.dynamics)
        {
            const auto x = (float) view.timeX(mark.beat);
            if (mark.hairpin())
                DynamicsLane::paintHairpin(g, x, (float) view.timeX(mark.beat + mark.length) - 4.0f, y - 0.5f * staffSpace, mark.value == 1);
            else
            {
                juce::GlyphArrangement text;
                text.addLineOfText(font, juce::String::charToString((juce::juce_wchar) glyphs[mark.value]), x, y);
                text.draw(g);
            }
        }
    }

    void drawItems(juce::Graphics& g, const std::vector<score::Item>& items, const std::vector<juce::Colour>* colours, float dx) const
    {
        const juce::Font font(juce::FontOptions(bravura).withPointHeight(4.0f * staffSpace));
        for (const auto& item : items)
        {
            auto colour = item.role == score::Role::staffLine ? style::colours::scoreStaff
                        : item.role == score::Role::ink ? style::colours::text : style::colours::scoreBar;
            if (colours != nullptr && item.sources >= 0) colour = (*colours)[(size_t) item.sources];
            g.setColour(colour);
            if (item.kind == score::Item::Kind::glyph)
            {
                juce::GlyphArrangement glyphs;
                glyphs.addLineOfText(font, juce::String::charToString((juce::juce_wchar) item.glyph), item.x + dx, item.y);
                glyphs.draw(g);
            }
            else if (item.kind == score::Item::Kind::line)
                g.drawLine(item.x + dx, item.y, item.x2 + dx, item.y2, std::max(1.0f, item.thickness));
            else if (item.kind == score::Item::Kind::beam)
            {
                juce::Path path;
                path.addQuadrilateral(item.x + dx, item.y, item.x2 + dx, item.y2, item.x2 + dx, item.y2 + item.thickness,
                                      item.x + dx, item.y + item.thickness);
                g.fillPath(path);
            }
            else
            {
                const float mx = (item.x + item.x2) / 2 + dx, my = (item.y + item.y2) / 2;
                const float thick = (item.thickness > 0 ? 1.0f : -1.0f) * 0.22f * staffSpace;
                juce::Path path;
                path.startNewSubPath(item.x + dx, item.y);
                path.quadraticTo(mx, my + item.thickness * 2, item.x2 + dx, item.y2);
                path.quadraticTo(mx, my + item.thickness * 2 - thick, item.x + dx, item.y);
                path.closeSubPath();
                g.fillPath(path);
            }
        }
    }

    void paintCaptions(juce::Graphics& g) const
    {
        const auto row = 0;
        g.setColour(style::colours::text);
        g.setFont(style::font(style::metrics::small));
        g.drawText("Score", fold.getRight() + 4, row, 46, toolbar, juce::Justification::centredLeft);
        g.setColour(style::colours::secondary);
        g.drawText("Clean", detail.getX() - 44, row, 40, toolbar, juce::Justification::centredRight);
        g.drawText("Faithful", detail.getRight() + 4, row, 52, toolbar, juce::Justification::centredLeft);
        const auto from = advanced.getRight() + 10, to = applyTiming.getX() - 10;
        const juce::String note = juce::String::fromUTF8("Display only — playback and MIDI unchanged");
        if (to - from >= juce::roundToInt(juce::GlyphArrangement::getStringWidth(style::font(style::metrics::small), note)))
            g.drawText(note, from, row, to - from, toolbar, juce::Justification::centredLeft);
    }

    // The top edge resizes the lane; the staves only select and seek, whatever tool is armed.
    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(e.y < 4 && !collapsed() ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        resizing = e.y < 4 && !collapsed();
        heightAtDown = owner.scoreHeight();
        screenDown = e.getScreenY();
        if (resizing || e.x < owner.keyWidth) return;
        owner.focusEditor();
        owner.cancelGesture();
        if (e.mods.isPopupMenu() || e.y < toolbar) return;
        for (const auto& hit : hits)
            if (hit.area.expanded(1.5f).contains(e.position))
            {
                auto selection = e.mods.isShiftDown() ? owner.selection : std::vector<juce::ValueTree>();
                if (std::find(selection.begin(), selection.end(), hit.note) == selection.end()) selection.push_back(hit.note);
                owner.setSelectedNotes(std::move(selection));
                return;
            }
        const auto beat = (e.position.x - originX()) / owner.pixelsPerQuarter;
        const auto result = owner.session.seek(std::max(0.0, beat));
        if (result.failed()) owner.report(result);
        else if (owner.onSeek) owner.onSeek();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!resizing) return;
        auto view = owner.session.scoreRollView();
        view.height = juce::jlimit(80, 800, heightAtDown - (e.getScreenY() - screenDown));
        owner.session.setScoreRollView(view);
        owner.resized();
        owner.repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (std::exchange(resizing, false) && owner.scoreHeight() != heightAtDown && owner.onPartsChanged) owner.onPartsChanged();
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
        {
            owner.viewport->setViewPosition(std::max(0, owner.viewport->getViewPositionX() - juce::roundToInt(wheel.deltaX * 200.0f)),
                                            owner.viewport->getViewPositionY());
            return;
        }
        scroll = juce::jlimit(0, std::max(0, contentHeight - body().getHeight()), scroll - juce::roundToInt(wheel.deltaY * 120.0f));
        repaint();
    }

    PianoRoll& owner;
    std::optional<score::Metrics> metrics;
    juce::Typeface::Ptr bravura;
    juce::TextButton fold, concert { "Concert" }, transposed { "Transposed" }, advanced { juce::String::fromUTF8("Advanced…") },
        applyTiming { "Apply written timing to MIDI" }, close { juce::String::fromUTF8("✕") };
    juce::Slider detail;
    std::vector<Written> written;
    std::vector<Hit> hits;
    std::vector<juce::ValueTree> sounding;
    int scroll = 0, contentHeight = 0, heightAtDown = 0, screenDown = 0;
    bool resizing = false;
    style::ScopedDialog dialog;
};

bool PianoRoll::scoreShown() const { return session.scoreRollView().shown; }
bool PianoRoll::canUseScore() const { return session.selectedPart().isValid(); }
juce::Component* PianoRoll::scoreLaneComponent() const { return scoreLane.get(); }
std::vector<std::pair<juce::Rectangle<float>, juce::ValueTree>> PianoRoll::scoreHeads() const
{
    std::vector<std::pair<juce::Rectangle<float>, juce::ValueTree>> result;
    for (const auto& hit : scoreLane->hits) result.emplace_back(hit.area, hit.note);
    return result;
}

int PianoRoll::scoreHeight() const
{
    const auto view = session.scoreRollView();
    if (view.collapsed) return ScoreLane::collapsedHeight;
    // The notes keep at least a third of the editor. noteTop() depends on the lane stack, so it is not used here.
    return std::min(view.height, std::max(80, (getHeight() - rulerHeight() - transposeRowExtent()) * 2 / 3 - velocityLaneHeight));
}

void PianoRoll::toggleScore()
{
    auto view = session.scoreRollView();
    view.shown = !view.shown;
    scoreLane->apply(view);
}

void PianoRoll::toggleScoreTransposed()
{
    auto view = session.scoreRollView();
    view.transposed = !view.transposed;
    scoreLane->apply(view);
}

void PianoRoll::changeScoreDetail(double delta)
{
    if (const auto track = scoreLane->activeTrack(); track.isValid())
        scoreLane->setDetail(juce::jlimit(0.0, 1.0, session.scoreSettings(track).display.faithful + delta));
}

void PianoRoll::applyScoreTiming()
{
    cancelGesture();
    const auto result = session.applyWrittenTiming(selection);
    report(result);
    if (result.wasOk())
    {
        refresh();
        if (onEdited) onEdited();
    }
}

void PianoRoll::editScoreSettings()
{
    const auto track = scoreLane->activeTrack();
    if (!track.isValid()) return;
    const auto settings = session.scoreSettings(track);
    const auto& s = settings.display;
    static const int values[] { 4, 8, 16, 32, 64 };
    static const int splits[] { 0, 60, 55 };
    static const int transpositions[] { 0, 2, 3, 7, 9, 14, 21, 12, -12, -5 };
    const auto indexOf = [](const auto& table, int value, int fallback)
    {
        const auto found = std::find(std::begin(table), std::end(table), value);
        return found == std::end(table) ? fallback : (int) (found - std::begin(table));
    };
    const juce::StringArray onOff { "On", "Off" };
    const auto options = style::Dialog::Options()
        .withTitle(juce::String::fromUTF8("Score settings"))
        .withMessage("Saved with this track. Changes the written score only; playback and MIDI stay as recorded.")
        .withChoice("smallest", "Smallest note value", { "1/4", "1/8", "1/16", "1/32", "1/64" }, indexOf(values, s.smallestValue, 2))
        .withChoice("tuplets", "Tuplets", onOff, s.tuplets ? 0 : 1)
        .withChoice("short", "Remove very short notes", onOff, s.removeShortNotes ? 0 : 1)
        .withChoice("overlaps", "Remove overlaps", onOff, s.removeOverlaps ? 0 : 1)
        .withChoice("clef", "Clef", { "Auto", "Treble", "Bass", "Grand staff", "Alto", "Tenor", "Rhythmic" }, (int) s.clef)
        .withChoice("split", "Hand split", { "Auto", "At C4", "At G3" }, indexOf(splits, s.handSplit, 0))
        .withChoice("transposition", "Transposition (written above concert)",
                    { "None (C)", juce::String::fromUTF8("B♭ (major 2nd)"), "A (minor 3rd)", "F (perfect 5th)",
                      juce::String::fromUTF8("E♭ (major 6th)"), juce::String::fromUTF8("B♭ tenor (major 9th)"),
                      juce::String::fromUTF8("E♭ baritone (major 13th)"), "Octave above (basses)", "Octave below (piccolo)",
                      "G alto flute (perfect 4th below)" },
                    indexOf(transpositions, settings.transposition, 0))
        .withButton("Done", 1)
        .withButton("Reset to defaults", 2)
        .withButton("Cancel", 0)
        .withAssociatedComponent(this);
    scoreLane->dialog = style::Dialog::showScopedAsync(options, [this, track](const style::Dialog::Answer& answer)
    {
        if (answer.result == 0) return;
        auto changed = session.scoreSettings(track);
        if (answer.result == 2)
            changed = {};
        else
        {
            auto& display = changed.display;
            display.smallestValue = values[juce::jlimit(0, 4, answer.index("smallest"))];
            display.tuplets = answer.index("tuplets") == 0;
            display.removeShortNotes = answer.index("short") == 0;
            display.removeOverlaps = answer.index("overlaps") == 0;
            display.clef = static_cast<score::ClefChoice>(juce::jlimit(0, 6, answer.index("clef")));
            display.handSplit = splits[juce::jlimit(0, 2, answer.index("split"))];
            changed.transposition = transpositions[juce::jlimit(0, 9, answer.index("transposition"))];
        }
        report(session.setScoreSettings(track, changed));
        scoreLane->read();
        if (onPartsChanged) onPartsChanged();
    });
}
}

#pragma once
#include "ComposerStyle.h"

namespace composer::style::example
{
// An isolated component gallery, not a Tracktion session or a new DAW controller.
class Gallery final : public juce::Component
{
public:
    Gallery()
    {
        setLookAndFeel(&look);
        for (auto* c : { &select, &draw, &erase, &brush }) addAndMakeVisible(*c);
        select.setToggleState(true, juce::dontSendNotification);
        erase.setEnabled(false);
        for (auto* c : { &rewind, &play, &stop, &record, &loopGlyph, &settings }) addAndMakeVisible(*c);
        loopGlyph.setToggleState(true, juce::dontSendNotification);
        snap.addItem("1/16", 1); snap.addItem("1/8", 2); snap.setSelectedId(1);
        addAndMakeVisible(snap);
        addAndMakeVisible(value); value.setText("98"); value.setTitle("Sample velocity");
        for (size_t i = 0; i < faders.size(); ++i)
        {
            auto& f = faders[i]; f.setSliderStyle(juce::Slider::LinearVertical);
            f.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            f.setRange(-60, 6, 0.1); f.setValue(-4.0 - i * 1.4);
            f.setTitle(names[i] + " level"); f.setTooltip(names[i] + " level (illustrative dB range)");
            f.onValueChange = [this] { repaint(); };
            addAndMakeVisible(f);
            auto& p = pans[i]; p.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            p.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0); p.setRange(-1, 1, 0.01);
            p.setTitle(names[i] + " pan"); addAndMakeVisible(p);
            for (auto* b : { &mutes[i], &solos[i] })
            { b->setClickingTogglesState(true); addAndMakeVisible(*b); }
            mutes[i].setButtonText("M"); solos[i].setButtonText("S");
            mutes[i].setTitle(names[i] + " mute"); solos[i].setTitle(names[i] + " solo");
        }
        for (size_t i = 0; i < trackButtons.size(); ++i)
        {
            auto& buttons = trackButtons[i];
            for (size_t j = 0; j < buttons.size(); ++j)
            {
                buttons[j].setButtonText(j == 0 ? "M" : j == 1 ? "S" : "R");
                buttons[j].setTitle(trackNames[i] + (j == 0 ? " mute" : j == 1 ? " solo" : " record"));
                addAndMakeVisible(buttons[j]);
            }
        }
        // UI10: the shared channel and status controls in their states.
        armOn.setToggleState(true, juce::dontSendNotification);
        monitorOn.setToggleState(true, juce::dontSendNotification);
        capture.setToggleState(true, juce::dontSendNotification); capture.setCapturing(true);
        muteOn.setToggleState(true, juce::dontSendNotification); soloOn.setToggleState(true, juce::dontSendNotification);
        powerOn.setToggleState(true, juce::dontSendNotification);
        tapPre.setPreFader(true);
        slotLoaded.setColour(juce::TextButton::buttonColourId, colours::peacock);
        slotBypassed.setColour(juce::TextButton::textColourOffId, colours::disabled);
        browserSegments.setSelected(0);
        mixerTab.setToggleState(true, juce::dontSendNotification);
        width.setRange(0, 1, 0.01); width.setValue(1.0, juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &armOff, &armOn, &capture, &monitorOff, &monitorOn, &notesOff,
                                    &muteOff, &muteOn, &soloOn, &powerOn, &powerOff, &tapPre, &tapPost,
                                    &slotLoaded, &slotBypassed, &slotEmpty, &browserSegments, &editorTab, &mixerTab, &racksTab,
                                    &modChip, &detach, &width })
            addAndMakeVisible(*c);
        setSize(1200, 1290);
    }
    ~Gallery() override { setLookAndFeel(nullptr); }

    void resized() override
    {
        // Same order as the app: Select, Draw, Paint, Erase.
        select.setBounds(20, 66, 28, 28); draw.setBounds(52, 66, 28, 28);
        brush.setBounds(84, 66, 28, 28); erase.setBounds(116, 66, 28, 28);
        // Drawn transport bar: the same glyph order the app uses, plus the settings glyph.
        int glyphX = 432;
        for (auto* c : { &rewind, &play, &stop, &record, &loopGlyph })
        { c->setBounds(glyphX, 66, 28, 28); glyphX += 30; }
        settings.setBounds(1120, 66, 28, 28);
        int x = 20;
        for (auto* c : std::initializer_list<juce::Component*> { &armOff, &armOn, &capture, &monitorOff, &monitorOn, &notesOff })
        { c->setBounds(x, 1236, 22, 20); x += 26; }
        x += 12;
        for (auto* c : std::initializer_list<juce::Component*> { &muteOff, &muteOn, &soloOn }) { c->setBounds(x, 1236, 22, 20); x += 26; }
        x += 12;
        for (auto* c : std::initializer_list<juce::Component*> { &powerOn, &powerOff }) { c->setBounds(x, 1233, 26, 26); x += 28; }
        for (auto* c : std::initializer_list<juce::Component*> { &tapPre, &tapPost }) { c->setBounds(x, 1235, 22, 22); x += 24; }
        x += 12;
        for (auto* c : std::initializer_list<juce::Component*> { &slotLoaded, &slotBypassed, &slotEmpty }) { c->setBounds(x, 1233, 120, 26); x += 124; }
        x += 12;
        browserSegments.setBounds(x, 1234, 210, 24); x += 222;
        modChip.setBounds(x, 1238, 16, 16); x += 22;
        detach.setBounds(x, 1234, 24, 24); x += 30;
        width.setBounds(x, 1226, 40, 40);
        editorTab.setBounds(500, 1268, 60, 20); mixerTab.setBounds(569, 1268, 52, 20); racksTab.setBounds(630, 1268, 72, 20);
        snap.setBounds(190, 68, 84, 24); value.setBounds(348, 68, 64, 24);
        for (size_t i = 0; i < faders.size(); ++i)
        {
            const auto x = 528 + (int) i * metrics::channelWidth;
            pans[i].setBounds(x + 28, 254, 36, 36);
            mutes[i].setBounds(x + 19, 303, 24, 22); solos[i].setBounds(x + 49, 303, 24, 22);
            faders[i].setBounds(x + 14, 350, 47, 210);
        }
        for (size_t i = 0; i < trackButtons.size(); ++i)
        {
            const auto layout = layoutTrackHeader(trackRow(i), i == 3 ? 0 : 1);
            trackButtons[i][0].setBounds(layout.mute); trackButtons[i][1].setBounds(layout.solo);
            trackButtons[i][2].setBounds(layout.record);
        }
    }
    void paint(juce::Graphics& g) override
    {
        g.fillAll(colours::background);
        g.setColour(colours::text); g.setFont(font(metrics::heading));
        g.drawText("Composer Style Kit", 20, 14, 400, 24, juce::Justification::centredLeft);
        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        g.drawText("Native JUCE rendering / sample values / no audio engine", 20, 39, 620, 18, juce::Justification::centredLeft);
        paintPerformance(g, { 1020, 22, 150, 36 }, 0.18f, 0.02f);
        paintTransportBar(g, { 422, 60, 170, 40 });
        g.setColour(colours::secondary);
        g.drawText("Snap", 153, 68, 37, 24, juce::Justification::centredLeft);
        g.drawText("Velocity", 291, 68, 57, 24, juce::Justification::centredLeft);
        g.drawText("FOLDERS / FIXED CONTROL COLUMNS", 20, 112, 470, 20, juce::Justification::centredLeft);
        g.drawText("SLIM STRIPS / FX / BUSES", 528, 112, 640, 20, juce::Justification::centredLeft);
        paintFolderHeader(g, { 20, 140, 240, 28 }, "Keys", false);
        paintFolderHeader(g, { 20, 236, 240, 28 }, "Strings", false);
        for (size_t i = 0; i < trackNames.size(); ++i)
            paintTrackHeader(g, trackRow(i), trackNames[i], colours::tracks[trackColours[i]], i == 3 ? 0 : 1, i == 0);
        const std::array<FolderPart, 4> parts {{ { 0, 4, 0, colours::tracks[0] }, { 5, 3, 0, colours::tracks[0] },
                                                { 1, 3, 1, colours::tracks[1] }, { 6, 2, 1, colours::tracks[1] } }};
        g.setColour(colours::field); g.fillRect(260, 140, 244, 28);
        paintFolderPreview(g, { 268, 145, 228, 18 }, parts, 0, 8, 2);
        for (size_t i = 0; i < trackNames.size(); ++i)
        {
            auto row = trackRow(i).withX(260).withWidth(244);
            g.setColour(colours::canvas); g.fillRect(row);
            for (int beat = 0; beat <= 8; ++beat)
            { g.setColour(beat % 4 == 0 ? colours::barLine : colours::grid); g.drawVerticalLine(268 + beat * 28, (float) row.getY(), (float) row.getBottom()); }
            paintNote(g, { 280.0f + (float) i * 10, (float) row.getY() + 6, 120, 18 }, colours::tracks[trackColours[i]], i == 0, "Part");
        }
        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        g.drawText("Harp is outside folders; its controls share the same columns.", 20, 354, 488, 30, juce::Justification::centredLeft);
        g.drawText("TRACK PALETTE / READABLE NOTE LABELS", 20, 401, 488, 20, juce::Justification::centredLeft);
        for (size_t i = 0; i < colours::tracks.size(); ++i)
            paintNote(g, { 20.0f + (float) (i % 3) * 161, 435.0f + (float) (i / 3) * 35, 150, 26 },
                      colours::tracks[i], i == 5 ? NoteState::primary : NoteState::normal, "C4   Track " + juce::String((int) i + 1));
        for (size_t i = 0; i < faders.size(); ++i)
        {
            const auto x = 528 + (int) i * metrics::channelWidth;
            const auto role = i < 2 ? ChannelRole::track : i < 4 ? ChannelRole::fxReturn : i < 6 ? ChannelRole::bus : ChannelRole::master;
            paintChannelBackground(g, { x, 140, metrics::channelWidth, 473 }, role, colours::tracks[i == 0 ? 0 : 8], i == 0);
            g.setColour(colours::text); g.setFont(font(metrics::small));
            g.drawFittedText(names[i], { x + 5, 150, 82, 22 }, juce::Justification::centredLeft, 1);
            g.setColour(colours::secondary);
            g.drawText(i < 2 ? "Plugin" : i < 4 ? "FX return" : i < 6 ? "Bus" : "Master", x + 5, 176, 82, 18, juce::Justification::centredLeft);
            g.drawText("External FX", x + 5, 205, 82, 22, juce::Justification::centredLeft);
            g.drawText(juce::String(faders[i].getValue(), 1) + " dB", x + 5, 329, 82, 18, juce::Justification::centred);
            for (int db : { 6, 0, -12, -24, -36, -48, -60 })
                g.drawText(juce::String(db), x + 53, faders[i].getY() + juce::roundToInt(faders[i].getPositionOfValue(db)) - 7,
                           24, 14, juce::Justification::centredLeft);
            paintLevelMeter(g, { (float) x + 81, 364, 4, 182 }, 0.55f + (float) (i % 3) * 0.10f);
            g.drawText("Stereo 1-2", x + 5, 580, 82, 20, juce::Justification::centred);
        }
        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        g.drawText("Tools stay borderless. Tab shows a keyboard-only focus cue. Sliders retain native keyboard/accessibility behavior.",
                   20, 654, 1160, 24, juce::Justification::centredLeft);

        paintRoll(g);
    }

private:
    static juce::Rectangle<int> trackRow(size_t i) { return { 20, i < 2 ? 168 + (int) i * 32 : 264 + ((int) i - 2) * 40, 240, 32 }; }

    static juce::Rectangle<int> rollGrid() { return { keybedX + roll::keybedWidth, rulerY + roll::rulerHeight, 1104, 13 * rollRow }; }
    static constexpr int keybedX = 20, rulerY = 720, visibleBeats = 8, rollRow = 16,
                         lowestPitch = 60, highestPitch = 72, laneCount = 2;
    static constexpr int laneStackY = rulerY + roll::rulerHeight + 13 * rollRow + 2;
    static constexpr double beatsPerBar = 4.0, subdivisionBeats = 0.25;

    void paintRoll(juce::Graphics& g)
    {
        const auto grid = rollGrid();
        const auto keybed = juce::Rectangle<int>(keybedX, grid.getY(), roll::keybedWidth, grid.getHeight());
        const auto ruler = juce::Rectangle<int>(grid.getX(), rulerY, grid.getWidth(), roll::rulerHeight);
        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        g.drawText("PIANO ROLL / KEYBED, TIERED GRID, NOTE STATES, VELOCITY AND CONTROLLER LANES",
                   20, rulerY - 30, 1160, 20, juce::Justification::centredLeft);

        paintPitchRows(g, grid, lowestPitch, highestPitch, rollRow);
        paintRollGrid(g, grid, 0, visibleBeats, beatsPerBar, subdivisionBeats);
        // Two pitches sound in this snapshot: the black key C#4 and the white key G4.
        std::array<bool, 128> sounding {};
        sounding[61] = true; sounding[67] = true;
        paintKeybed(g, keybed, lowestPitch, highestPitch, rollRow, sounding, colours::tracks[0]);
        paintRollRuler(g, ruler, 0, visibleBeats, beatsPerBar);

        const auto noteY = [&](int pitch)
        {
            const auto row = pitchRowBounds(grid, pitch, lowestPitch, highestPitch, rollRow);
            return row ? juce::Rectangle<float>((float) row->getX(), (float) row->getY() + 1.0f,
                                               0.0f, (float) row->getHeight() - 2.0f) : juce::Rectangle<float>();
        };
        const auto noteAt = [&](int pitch, double beat, double lengthBeats)
        {
            auto r = noteY(pitch);
            const auto x = (float) (grid.getX() + beat / visibleBeats * grid.getWidth());
            r = r.withX(x).withWidth((float) (lengthBeats / visibleBeats * grid.getWidth()));
            return r.getIntersection(grid.toFloat());
        };
        const auto colour = colours::tracks[0];
        paintNote(g, noteAt(60, 0.5, 2.0), colour, NoteState::normal, "C4");
        paintNote(g, noteAt(62, 3.0, 1.5), colour, NoteState::hovered, "D4");
        paintNote(g, noteAt(64, 5.0, 2.0), colour, NoteState::selected, "E4");
        paintNote(g, noteAt(65, 7.0, 1.0), colour, NoteState::primary, "F4");
        paintNote(g, noteAt(67, 2.0, 1.0), colour, NoteState::muted, "G4");
        paintNote(g, noteAt(69, 4.5, 1.25), colour, NoteState::recordingPreview, "A4");

        const std::array<int, laneCount> heights { roll::controllerLaneHeight, roll::controllerLaneHeight };
        const auto stack = layoutLaneStack({ grid.getX(), laneStackY, grid.getWidth(), 212 }, heights,
                                           roll::velocityLaneHeight);
        const std::array<VelocityBar, 9> velocity {{
            { 0.5, 0.62f, false }, { 1.0, 0.55f, false }, { 2.0, 0.38f, false }, { 2.5, 0.72f, false },
            { 3.0, 0.48f, false }, { 4.5, 0.66f, true }, { 5.0, 0.31f, false }, { 5.5, 0.58f, false },
            { 7.0, 0.80f, true } }};
        paintVelocityLane(g, stack.velocity, velocity, colour, 0, visibleBeats);
        paintLaneHeader(g, juce::Rectangle<int>(keybedX, stack.velocity.getY(), roll::keybedWidth, stack.velocity.getHeight()),
                        "Vel", "127", "0", false, false, false, colour);

        const std::array<ControllerPoint, 6> modulation {{
            { 0.0, 0.10f, false }, { 1.5, 0.35f, false }, { 3.0, 0.20f, true }, { 4.5, 0.55f, false },
            { 6.0, 0.42f, false }, { 7.5, 0.65f, false } }};
        const std::array<ControllerPoint, 4> sustain {{
            { 0.25, 0.0f, false }, { 2.0, 1.0f, false }, { 5.0, 0.0f, false }, { 6.5, 1.0f, false } }};
        for (size_t i = 0; i < stack.controllers.size(); ++i)
        {
            const auto lane = stack.controllers[i];
            const auto header = juce::Rectangle<int>(keybedX, lane.getY(), roll::keybedWidth, lane.getHeight());
            ControllerLaneStyle style;
            style.colour = colour;
            if (i == 0)
            {
                style.ccNumber = 64; style.name = controllerName(64); style.shape = ControllerShape::steps;
                paintControllerLane(g, lane, sustain, style, 0, visibleBeats);
                paintLaneHeader(g, header, "CC 64", "On", "Off", false, false, true, colour);
            }
            else
            {
                style.ccNumber = 1; style.name = controllerName(1); style.shape = ControllerShape::continuous;
                paintControllerLane(g, lane, modulation, style, 0, visibleBeats);
                paintLaneHeader(g, header, "CC 1", "127", "0", false, true, true, colour);
            }
            g.setColour(colours::divider);
            g.fillRect(lane.getX(), stack.gutters[i].getY() + stack.gutters[i].getHeight() / 2, lane.getWidth(), 1);
        }
        paintPlayhead(g, ruler, 3.5, 0, visibleBeats);
        paintPlayhead(g, grid, 3.5, 0, visibleBeats);
        paintPlayhead(g, stack.velocity, 3.5, 0, visibleBeats);
        for (const auto& lane : stack.controllers) paintPlayhead(g, lane, 3.5, 0, visibleBeats);

        g.setColour(colours::secondary); g.setFont(font(metrics::small));
        g.drawText("Lanes stack above velocity and keep the part colour; switches are stepped, not filled curves. "
                   "Sample values and lane membership are illustrative: adding, removing, resizing and persisting "
                   "controller lanes is a separate engine/command task.", 20, 1180, 1160, 24,
                   juce::Justification::centredLeft);
        g.drawText("UI10 shared controls: arm, armed, recording, monitor, monitoring, notes; mute, solo; power, tap; slots; segments, ~, detach, width; panel switch",
                   20, 1212, 1160, 18, juce::Justification::centredLeft);
        g.setColour(colours::divider);
        g.fillRect(editorTab.getRight() + 4, editorTab.getBounds().getCentreY() - 5, 1, 10);
        g.fillRect(mixerTab.getRight() + 4, mixerTab.getBounds().getCentreY() - 5, 1, 10);
    }

    LookAndFeel look;
    ToolButton select { Icon::select, "Select" }, draw { Icon::draw, "Draw" }, erase { Icon::erase, "Erase" }, brush { Icon::paint, "Paint" },
        rewind { Icon::rewind, "Back to start" }, play { Icon::play, "Play" }, stop { Icon::stop, "Stop" },
        record { Icon::record, "Record" }, loopGlyph { Icon::loop, "Loop" }, settings { Icon::settings, "Settings" };
    TrackStateButton armOff { TrackStateButton::Kind::record }, armOn { TrackStateButton::Kind::record },
        capture { TrackStateButton::Kind::record }, monitorOff { TrackStateButton::Kind::monitor },
        monitorOn { TrackStateButton::Kind::monitor }, notesOff { TrackStateButton::Kind::notes };
    MuteSoloButton muteOff { false }, muteOn { false }, soloOn { true };
    PowerButton powerOn { "Insert power" }, powerOff { "Bypassed insert power" };
    TapButton tapPre { "Pre-fader send" }, tapPost { "Post-fader send" };
    SlotButton slotLoaded { "FX 1: BBC SO Strings" }, slotBypassed { "FX 2: Valhalla Room" }, slotEmpty { "Add audio effect..." };
    SegmentedControl browserSegments { { "Tracks", "Racks", "Plugins" } };
    TextToggle editorTab { "EDITOR", colours::secondary, metrics::small }, mixerTab { "MIXER", colours::secondary, metrics::small },
        racksTab { "FX RACKS", colours::secondary, metrics::small };
    ModChip modChip;
    DetachButton detach { "Detach rack" };
    WidthKnob width;
    juce::ComboBox snap;
    juce::TextEditor value;
    std::array<juce::Slider, 7> faders, pans;
    std::array<juce::TextButton, 7> mutes, solos;
    std::array<std::array<juce::TextButton, 3>, 4> trackButtons;
    const std::array<juce::String, 7> names { "Piano", "Harp", "Hall", "Room", "Strings", "Music", "Master" };
    const std::array<juce::String, 4> trackNames { "Piano", "Felt Piano", "Violins I", "Harp" };
    const std::array<size_t, 4> trackColours { 0, 1, 2, 8 };
};
}

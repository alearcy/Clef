#pragma once
// Private to the arrangement files: the timeline inside Arrangement. Large members are defined in the
// ArrangementTimeline*.cpp files.
#include "Arrangement.h"
#include "EngineHost.h"
#include "TrackCreationMenu.h"
#include "ColourPicker.h"
#include "GridControls.h"
#include "MenuAnchor.h"
#include "Playhead.h"
#include "NotePreview.h"
#include "InlineNotes.h"
#include "VelocityEntry.h"
#include "TempoLane.h"
#include "MarkerLanes.h"
#include "ChordLane.h"
#include "TransposeLane.h"
#include "ChordWriteDialog.h"
#include "ArrangementLane.h"
#include "TimelineRows.h"
#include "LocatorBand.h"
#include "PinnedMacros.h"
#include "AutomationLane.h"
#include "AutomationControls.h"
#include "PresetList.h"
#include "PluginList.h"
#include "AudioFileList.h"
#include "AudioImportViews.h"
#include "AudioProcessViews.h"
#include "AudioMedia.h"
#include "WaveformDrawing.h"
#include "MonitorButtonState.h"
#include "TrackFilter.h"
#include "TrackIcons.h"
#include <charconv>
#include <iterator>
#include <optional>
#include <unordered_map>

namespace composer
{
inline juce::KeyPress partShortcut(int action)
{
    switch (action)
    {
        case 1: return juce::KeyPress('C', juce::ModifierKeys::commandModifier, 0);
        case 2: return juce::KeyPress(juce::KeyPress::returnKey);
        case 3: return juce::KeyPress('D', juce::ModifierKeys::commandModifier, 0);
        case 4: return juce::KeyPress(juce::KeyPress::backspaceKey);
        case 5: return juce::KeyPress('V', juce::ModifierKeys::commandModifier, 0);
        case 6: return juce::KeyPress(juce::KeyPress::F2Key, juce::ModifierKeys::shiftModifier, 0);
        default: return {};
    }
}
struct Arrangement::Timeline : juce::Component, juce::Timer, juce::DragAndDropTarget, juce::FileDragAndDropTarget, juce::TooltipClient
{
    explicit Timeline(Arrangement& a);
    ~Timeline() override { abortStatePaint(); }
    struct RouteButton : juce::TextButton
    {
        explicit RouteButton(const juce::String& text) : juce::TextButton(text) {}
        bool problem = false; // D123: the ARA chip of a missing or quarantined plugin
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground(g, *this, palette::field, over, down);
            g.setColour(!isEnabled() ? palette::disabled : problem ? palette::danger : palette::text);
            g.setFont(11.0f);
            g.drawText(getButtonText(), getLocalBounds().reduced(4, 0), juce::Justification::centredLeft, true);
        }
    };
    struct Controls : juce::Component
    {
        struct StateButton : style::MuteSoloButton
        {
            StateButton(Controls& c, bool s) : style::MuteSoloButton(s), controls(c), solo(s)
            {
                onClick = [this] { controls.timeline.toggleState(controls.target, solo); };
            }
            void mouseDown(const juce::MouseEvent& e) override
            {
                if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu()) return;
                if (isShowing()) grabKeyboardFocus();
                controls.timeline.beginStatePaint(controls.target, solo, e.getEventRelativeTo(&controls.timeline).position);
                beginDragAutoRepeat(50);
            }
            void mouseDrag(const juce::MouseEvent& e) override
            { controls.timeline.dragStatePaint(e.getEventRelativeTo(&controls.timeline)); }
            void mouseUp(const juce::MouseEvent&) override { controls.timeline.endStatePaint(); }
            bool keyPressed(const juce::KeyPress& key) override
            {
                if (controls.timeline.paintingState)
                { controls.timeline.endStatePaint(); return true; }
                return juce::TextButton::keyPressed(key);
            }
            Controls& controls;
            bool solo;
        };

        // REC paints like M and S: press on one header and drag over the others to arm (or disarm) them all.
        struct ArmButton : style::TrackStateButton
        {
            explicit ArmButton(Controls& c) : style::TrackStateButton(style::TrackStateButton::Kind::record), controls(c) {}
            void mouseDown(const juce::MouseEvent& e) override
            {
                painting = false;
                if (!e.mods.isLeftButtonDown() || e.mods.isPopupMenu() || !isEnabled())
                { style::TrackStateButton::mouseDown(e); return; }
                pressed = true;
                start = e.getEventRelativeTo(&controls.timeline).position;
                if (isShowing()) grabKeyboardFocus();
                style::TrackStateButton::mouseDown(e);
            }
            void mouseDrag(const juce::MouseEvent& e) override
            {
                if (pressed && !painting && e.getDistanceFromDragStart() >= 4)
                {
                    painting = true;
                    setState(juce::Button::buttonNormal); // the sweep is not a click
                    controls.timeline.beginArmPaint(controls.target, start);
                }
                if (painting) controls.timeline.dragStatePaint(e.getEventRelativeTo(&controls.timeline));
                else style::TrackStateButton::mouseDrag(e);
            }
            void mouseUp(const juce::MouseEvent& e) override
            {
                const bool wasPainting = painting;
                pressed = painting = false;
                if (wasPainting) controls.timeline.endStatePaint();
                else style::TrackStateButton::mouseUp(e);
            }
            Controls& controls;
            juce::Point<float> start;
            bool pressed = false, painting = false;
        };

        // D55: post-fader stereo meter at the header's right edge; a clip latches until clicked.
        struct HeaderMeter : juce::Component, juce::SettableTooltipClient
        {
            static constexpr int width = 9;
            ProjectSession::MeterBallistics ballistics;
            bool clipped = false;
            void update(const ProjectSession::MeterReading& reading)
            {
                const auto before = std::tuple(ballistics.peakL, ballistics.peakR, ballistics.holdL, ballistics.holdR, clipped);
                ballistics.update(reading);
                clipped = clipped || reading.clipped;
                if (before != std::tuple(ballistics.peakL, ballistics.peakR, ballistics.holdL, ballistics.holdR, clipped)) repaint();
            }
            void paint(juce::Graphics& g) override
            {
                // No frame: the two bars stand on the header's own background.
                const auto bar = getLocalBounds().toFloat().reduced(1.0f).withWidth(3.0f);
                style::paintLevelMeter(g, bar, style::LevelMeterState { ballistics.peakL, ballistics.holdL, clipped });
                style::paintLevelMeter(g, bar.withX(5.0f), style::LevelMeterState { ballistics.peakR, ballistics.holdR, clipped });
            }
            void mouseDown(const juce::MouseEvent&) override { clipped = false; repaint(); }
        };
        HeaderMeter meter;
        Controls(Timeline& t, juce::ValueTree identity) : timeline(t), target(identity)
        {
            setInterceptsMouseClicks(false, true);
            // UI14: a header does not move relative to its own buttons; a horizontal scroll only blits its picture.
            setBufferedToImage(true);
            addAndMakeVisible(meter);
            // D59.2: the macro-lane chip, left of the M/S block on tracks with pinned macros.
            addChildComponent(macrosToggle);
            macrosToggle.setClickingTogglesState(false);
            macrosToggle.onClick = [this] { run(command::showPinnedMacros); };
            // D61: the automation chip shows or hides the lanes; without lanes it opens the picker.
            addAndMakeVisible(automationToggle);
            automationToggle.setClickingTogglesState(false);
            automationToggle.onClick = [this]
            {
                auto& session = timeline.owner.session;
                if (session.automationLanes(target).empty()) timeline.owner.showAutomationPicker(target, &automationToggle);
                else run(command::automationShowLanes);
            };
            // D66: "T n" after A n shows or hides the take lanes; absent below two takes.
            addChildComponent(takesToggle);
            takesToggle.setClickingTogglesState(false);
            takesToggle.onClick = [this] { run(command::takeLanes); };
            // D62: the mode chip after A n; it opens the mode menu.
            addChildComponent(modeChip);
            modeChip.onClick = [this] { if (timeline.owner.onAutomationModeMenu) timeline.owner.onAutomationModeMenu(target, modeChip); };
            meter.setTitle("Track level");
            meter.setTooltip("Post-fader level. Click to clear the clip indicator.");
            for (auto* button : std::initializer_list<juce::Button*> {&mute, &solo, &freeze, &power, &arm, &monitor, &notes, &input, &output, &fx, &ara, &mono})
            {
                addAndMakeVisible(button);
                button->setWantsKeyboardFocus(true);
                button->setMouseClickGrabsKeyboardFocus(true);
            }
            // Hybrid tracks keep input/output/instrument slots. FX returns and buses
            // expose their sends, audio-effect inserts and bus destination instead.
            // D81: the clicked track, or every selected track when it is one of them.
            freeze.onClick = [this] { run(command::toggleFreeze); };
            power.onClick = [this] { run(command::toggleTrackEnabled); }; // D83: same targets as freeze
            arm.onClick = [this] { run(command::trackArm); };
            // D100: one monitor button per track: MIDI monitoring on a MIDI track, audio monitoring on an audio track.
            monitor.onClick = [this] { run(audio() ? command::trackAudioMonitor : command::monitor); };
            notes.onClick = [this] { run(command::inlineEditing); };
            // The route slots' menus open beside the slot itself, not beside the inspector's copy.
            input.onClick = [this] { const menuAnchor::ScopedAnchor at(input); run(hybrid() ? command::trackInput : command::trackSends); };
            output.onClick = [this] { const menuAnchor::ScopedAnchor at(output); run(hybrid() || isMaster() ? command::trackOutput : command::trackBusOutput); };
            fx.onClick = [this] { const menuAnchor::ScopedAnchor at(fx); run(midi() ? command::instruments : command::trackEffect); };
            // D123: the ARA chip opens the track's ARA slot (picker when empty, slot menu when loaded).
            ara.onClick = [this] { if (timeline.owner.onAraMenu) timeline.owner.onAraMenu(target, ara); };
            // The master listens in mono from its own header row, exactly like mute sits there.
            mono.onClick = [this] { run(command::masterMono); };
        }
        void focusOfChildComponentChanged(juce::Component::FocusChangeType cause) override
        {
            const bool focused = hasKeyboardFocus(true);
            if (focused) timeline.partKeyboardTarget = false;
            // A click also focuses a button; only Tab keeps the row's hover controls in view.
            tabbed = focused && (cause == focusChangedByTabKey || (tabbed && cause != focusChangedByMouseClick));
            showHoverControls();
        }
        // Automation and inline editing show under the pointer or the Tab focus; automation also stays while a parameter
        // has a curve. They fade out instead of hiding, so their columns, keyboard order and accessibility stay.
        void setPointed(bool value)
        {
            if (std::exchange(pointed, value) != value) showHoverControls();
        }
        void showHoverControls()
        {
            const bool all = pointed || tabbed;
            const float chip = timeline.owner.session.trackDisabled(target) ? 0.45f : 1.0f; // D83
            automationToggle.setAlpha(all || automated ? chip : 0.0f);
            notes.setAlpha(all ? 1.0f : 0.0f);
        }
        void run(int id)
        {
            if (timeline.owner.onTrackCommand) timeline.owner.onTrackCommand(id, target);
        }
        bool folderHeader = false;
        void setFolderHeader(bool value)
        {
            if (folderHeader == value) return;
            folderHeader = value;
            resized();
        }
        void resized() override
        {
            // The meter always owns a full-height column at the right edge; the controls sit left of it.
            meter.setBounds(getWidth() - HeaderMeter::width - 2, 2, HeaderMeter::width, std::max(4, getHeight() - 4));
            meter.setVisible(!timeline.owner.session.isLinkedTrack(target)); // D151: its sound is on the instrument's track
            // UI10.5: every control on the name line, in the list's shared columns (kit layout).
            const bool masterRow = isMaster();
            const auto kind = Timeline::headerKind(role(), folderHeader);
            const auto layout = timeline.headerLayout(getWidth(), getHeight(), kind);
            const auto& s = timeline.owner.session;
            const auto place = [&](juce::Component& c, style::HeaderSlot slot, bool wanted = true)
            {
                const auto r = layout.slot(slot);
                c.setVisible(wanted && !r.isEmpty());
                // A hidden control keeps an intact 22 × 20 target, reached again by keyboard and the context menu.
                c.setBounds(r.isEmpty() ? juce::Rectangle<int>(0, 0, 22, 20) : r);
            };
            place(mute, style::HeaderSlot::mute);
            place(solo, style::HeaderSlot::solo, !masterRow);
            mono.setVisible(masterRow && !layout.mono.isEmpty());
            mono.setBounds(layout.mono);
            place(freeze, style::HeaderSlot::freeze, hybrid());
            place(power, style::HeaderSlot::power, !masterRow && role() != ProjectSession::TrackRole::output);
            place(arm, style::HeaderSlot::arm, hybrid());
            place(monitor, style::HeaderSlot::monitor, hybrid());
            place(notes, style::HeaderSlot::notes, midi());
            place(modeChip, style::HeaderSlot::mode, !folderHeader);
            place(automationToggle, style::HeaderSlot::automation);
            place(takesToggle, style::HeaderSlot::takes, midi() && s.trackTakeCount(target) >= 2);
            place(macrosToggle, style::HeaderSlot::macros, s.hasPinnedMacros(target));
            // Track headers keep only transport/state controls (S, M, monitor, arm, inline edit, automation, takes);
            // input, output, FX and ARA routing live in the left channel strip and context menu.
            input.setVisible(false);
            output.setVisible(false);
            fx.setVisible(false);
            ara.setVisible(false);
        }
        ProjectSession::TrackRole role() const { return timeline.owner.session.role(target); }
        bool hybrid() const { return trackRole::acceptsClips(role()); }
        bool midi() const { return trackKind::isMidi(target); }
        bool audio() const { return trackKind::isAudio(target); }
        bool isMaster() const { return role() == ProjectSession::TrackRole::master; }
        void refresh()
        {
            auto& s = timeline.owner.session;
            const bool masterRow = isMaster();
            resized();
            const auto name = s.trackName(target);
            const bool recording = s.recordingOn(target), armed = s.recordArmed(target);
            arm.setCapturing(recording);
            arm.setToggleState(armed || recording, juce::dontSendNotification);
            auto monitorState = juce::String();
            if (audio())
            {
                monitor.setToggleState(s.audioMonitoring(target), juce::dontSendNotification);
                monitor.setMonitorMark(style::TrackStateButton::MonitorMark::manual);
                monitorState = "Audio Monitoring: " + juce::String(s.audioMonitoring(target) ? "On" : "Off") + " | " + s.audioInputName(target);
            }
            else monitorState = showMonitorState(monitor, s, target);
            // A routing row (bus, FX return) never arms or monitors; set once, so an unchanged row repaints nothing.
            const bool clips = masterRow || midi() || audio();
            // D81: a frozen track neither arms nor monitors; D83: nor does a disabled one.
            const bool frozen = s.trackFrozen(target), disabled = s.trackDisabled(target);
            arm.setEnabled(clips && !s.isRecording() && !frozen && !disabled); monitor.setEnabled(clips && !s.isRecording() && !frozen && !disabled);
            input.setEnabled(!s.isRecording());
            // D83: a disabled row's chips are dimmed like its name; they stay usable.
            for (auto* chip : std::initializer_list<juce::Component*> { &modeChip, &takesToggle, &macrosToggle })
                chip->setAlpha(disabled ? 0.45f : 1.0f);
            const auto hint = [&](juce::Button& b, int id, juce::String text)
            {
                b.setTitle(name + ": " + text);
                b.setTooltip(withShortcut(b.getTitle(), timeline.owner.commandShortcut ? timeline.owner.commandShortcut(id) : juce::String()));
            };
            if (s.hasPinnedMacros(target))
            {
                // Lit while the lane is open; the count is the number of pinned macros.
                const auto count = static_cast<int>(s.pinnedMacros(target).size());
                const bool shown = s.pinnedMacrosShown(target);
                macrosToggle.setButtonText(juce::String::fromUTF8("◆") + juce::String(count));
                macrosToggle.setToggleState(shown, juce::dontSendNotification);
                hint(macrosToggle, command::showPinnedMacros, juce::String(shown ? "Hide" : "Show") + " the macro lane ("
                     + juce::String(count) + (count == 1 ? " pinned macro)" : " pinned macros)"));
            }
            {
                // D61: "A n", n = parameters with a curve; lit while the lanes are open.
                const int curves = s.automatedParameterCount(target);
                const bool open = s.automationLanesShown(target) && !s.automationLanes(target).empty();
                automated = curves > 0;
                automationToggle.setButtonText(curves > 0 ? "A " + juce::String(curves) : juce::String("A"));
                automationToggle.setToggleState(open, juce::dontSendNotification);
                hint(automationToggle, s.automationLanes(target).empty() ? command::automationAddParameter : command::automationShowLanes,
                     s.automationLanes(target).empty() ? juce::String("Add an automation lane")
                        : juce::String(open ? "Hide" : "Show") + " the automation lanes (" + juce::String(curves)
                          + (curves == 1 ? " parameter with a curve)" : " parameters with a curve)"));
            }
            if (const int takes = s.trackTakeCount(target); takes >= 2)
            {
                const bool open = s.takeLanesShown(target);
                takesToggle.setButtonText("T " + juce::String(takes));
                takesToggle.setToggleState(open, juce::dontSendNotification);
                hint(takesToggle, command::takeLanes, juce::String(open ? "Hide" : "Show") + " the take lanes (" + juce::String(takes) + " takes)");
            }
            modeChip.show(s.automationMode(target), s.automationWriting(target), s.automationRead(),
                          timeline.owner.commandShortcut ? timeline.owner.commandShortcut(command::automationModeCycle) : juce::String());
            modeChip.setTitle(name + ": " + modeChip.getTitle());
            mute.setToggleState(s.trackMuted(target), juce::dontSendNotification);
            solo.setToggleState(s.trackSoloed(target), juce::dontSendNotification);
            hint(mute, command::trackMute, s.trackMuted(target) ? "Mute on" : "Mute off");
            hint(solo, command::trackSolo, s.trackSoloed(target) ? "Solo on" : "Solo off");
            mute.setDescription("Toggle Track Mute. Hold and sweep the M column to apply the same state.");
            solo.setDescription("Toggle Track Solo. Solo is additive. Hold and sweep the S column to apply the same state.");
            if (hybrid())
            {
                const bool stale = frozen && s.freezeStale(target);
                const auto refusal = frozen ? juce::String() : s.freezeRefusal(target);
                freeze.setToggleState(frozen, juce::dontSendNotification);
                freeze.setStale(stale);
                freeze.setEnabled(frozen || refusal.isEmpty());
                hint(freeze, command::toggleFreeze, stale ? "Freeze is out of date" : frozen ? "Unfreeze track" : refusal.isEmpty() ? "Freeze track" : refusal);
                freeze.setDescription("Freeze or unfreeze the track. A frozen track plays one audio file and its plugins before the freeze point are unloaded.");
            }
            if (!masterRow)
            {
                // D83: lit while disabled by itself; a folder that disables it makes the button unavailable.
                const auto by = s.disablingFolder(target);
                const auto refusal = s.disableRefusal(target);
                power.setToggleState(disabled && by.isEmpty(), juce::dontSendNotification);
                power.setByFolder(by.isNotEmpty());
                power.setEnabled(refusal.isEmpty());
                hint(power, command::toggleTrackEnabled, by.isNotEmpty() ? "Disabled by folder " + s.folder(by).name
                     : refusal.isNotEmpty() ? refusal.trimCharactersAtEnd(".") : disabled ? "Enable track" : "Disable track");
                power.setDescription("Disable or enable the track. A disabled track is silent and its plugins are unloaded; its parts stay editable.");
            }
            hint(arm, command::trackArm, juce::String::fromUTF8(recording ? "Recording" : armed ? "Armed — disarm recording" : "Arm recording"));
            // D137: an audio track records with the device's reported latency on a buffer the composer has not calibrated.
            if (audio() && s.engineHost().recordingLatency().uncalibratedBuffer())
                arm.setTooltip(arm.getTooltip() + "\nRecording latency not calibrated for this buffer");
            hint(monitor, audio() ? command::trackAudioMonitor : command::monitor, monitorState);
            notes.setToggleState(s.inlineEditing(target), juce::dontSendNotification);
            hint(notes, command::inlineEditing, s.inlineEditing(target) ? "Inline note editing on" : "Inline note editing off");
            showHoverControls();
            auto inputName = juce::String("None");
            const auto inputID = s.midiInputID(target);
            if (inputID.isNotEmpty())
            {
                inputName = "Unavailable input";
                for (const auto& d : s.midiInputs()) if (d.identifier == inputID) inputName = d.name;
            }
            const auto outputName = s.audioOutputName(target);
            // D100: In names the one input of the track's kind.
            const auto inputText = audio() ? s.audioInputName(target) : "MIDI " + inputName;
            input.setButtonText("In: " + inputText);
            // D127: other tracks feeding this one show in the track's accent.
            if (audio() && s.trackInputCount(target) > 0) input.setColour(juce::TextButton::textColourOffId, s.trackColour(target));
            else input.removeColour(juce::TextButton::textColourOffId);
            output.setButtonText("Out: " + outputName);
            hint(input, command::trackInput, "Choose Track Input: " + inputText);
            hint(output, command::trackOutput, "Choose Track Output: " + outputName);
            if (masterRow)
            {
                // The master ends the path: inserts before its fader, hardware output after it.
                const auto effects = s.effectNames(target);
                fx.setButtonText(effects.isEmpty() ? juce::String("FX: none") : "FX: " + effects.joinIntoString(", "));
                hint(fx, command::trackEffect, "Master audio effects: "
                    + (effects.isEmpty() ? juce::String("none") : effects.joinIntoString(", ")));
                hint(output, command::trackOutput, "Master audio output: " + outputName);
                mono.setToggleState(s.masterMono(), juce::dontSendNotification);
                hint(mono, command::masterMono, s.masterMono() ? "Mono listening on" : "Mono listening off");
                mono.setDescription("Listen to the master in mono. The fold is applied after the fader and shown by the master meter.");
                return;
            }
            if (midi())
            {
                fx.setButtonText("Plugin: " + s.instrumentName(target));
                hint(fx, command::instruments, "Plugin slot: " + s.instrumentName(target)
                    + (s.midiOutputID(target).isNotEmpty() ? " | Legacy MIDI retained — choose VirtualExternal to migrate" : " | For hardware, choose VirtualExternal"));
            }
            else if (audio())
            {
                // D100: an audio track has no Plugin slot; its third field lists the inserts.
                const auto effects = s.effectNames(target);
                fx.setButtonText(effects.isEmpty() ? juce::String("FX: none") : "FX: " + effects.joinIntoString(", "));
                hint(fx, command::trackEffect, "Audio effects: " + (effects.isEmpty() ? juce::String("none") : effects.joinIntoString(", ")));
                // D123: the ARA slot's chip; a missing or quarantined plugin reads in danger.
                const auto slot = s.trackAra(target);
                ara.setButtonText(slot.id.isEmpty() ? juce::String::fromUTF8("ARA: \xe2\x80\x94") : "ARA: " + slot.name);
                ara.problem = slot.problem.isNotEmpty();
                hint(ara, command::araTrackSet, slot.id.isEmpty() ? juce::String("ARA plugin for the whole track: none")
                     : "ARA plugin for the whole track: " + slot.name + (slot.problem.isEmpty() ? juce::String() : " " + slot.problem));
            }
            else
            {
                const auto channels = static_cast<int>(s.sends(target).size());
                const auto sends = juce::String("Sends: ") + (channels > 0 ? juce::String(channels) : "none");
                input.setButtonText(sends);
                hint(input, command::trackSends, sends + " into FX returns");
                const auto effects = s.effectNames(target);
                fx.setButtonText(effects.isEmpty() ? juce::String("FX: none") : "FX: " + effects.joinIntoString(", "));
                hint(fx, command::trackEffect, "Audio effects: " + (effects.isEmpty() ? juce::String("none") : effects.joinIntoString(", ")));
                hint(output, command::trackBusOutput, "Output: " + outputName);
            }
            // UI10 Fix 6: an audio track's lit monitor marks a missing input ("A!"); a MIDI track never monitors audio (D100).
            if (hybrid())
                monitor.setBadge(audio() && s.audioMonitoring(target) && s.audioInputName(target).startsWith("Unavailable:")
                                 ? juce::String("A!") : juce::String(), palette::danger);
        }
        Timeline& timeline;
        juce::ValueTree target;
        juce::TextButton macrosToggle, automationToggle, takesToggle;
        AutomationModeChip modeChip;
        StateButton mute {*this, false}, solo {*this, true};
        style::FreezeButton freeze; // D81
        style::DisableButton power; // D83
        ArmButton arm {*this};
        style::TrackStateButton monitor { style::TrackStateButton::Kind::monitor }, notes { style::TrackStateButton::Kind::notes };
        RouteButton input {"In"}, output {"Out"}, fx {"FX 1"}, ara {"ARA"};
        juce::TextButton mono {"MONO"};
        bool pointed = false, tabbed = false, automated = false; // see showHoverControls
    };
    struct NameEditor : juce::TextEditor
    {
        explicit NameEditor(Timeline& t) : timeline(t)
        {
            setTitle("Track name");
            setFont(style::font(style::metrics::heading).boldened());
            setMultiLine(false);
            setSelectAllWhenFocused(true);
            setIndents(3, 1);
            setBorder(juce::BorderSize<int>(1));
            setColour(backgroundColourId, palette::field);
            setColour(textColourId, palette::text);
            setColour(focusedOutlineColourId, palette::accent);
            setColour(highlightColourId, palette::content);
            setColour(highlightedTextColourId, juce::Colours::white);
            onTextChange = [this] { setDescription("Enter commits; Escape cancels; Tab edits next track; Shift-Tab edits previous track."); };
        }
        void focusLost(juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost(cause);
            // Commit synchronously: JUCE's deferred onFocusLost may arrive after Tab has opened the next row.
            if (isVisible()) timeline.finishRename();
        }
        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key.getKeyCode() == juce::KeyPress::escapeKey) { timeline.closeRename(); return true; }
            if (key.getKeyCode() == juce::KeyPress::returnKey) { timeline.finishRename(); return true; }
            if (key.getKeyCode() == juce::KeyPress::tabKey)
            { timeline.finishRename(key.getModifiers().isShiftDown() ? -1 : 1); return true; }
            return juce::TextEditor::keyPressed(key);
        }
        Timeline& timeline;
    };
    NameEditor nameEditor {*this};
    juce::ValueTree renameTarget;
    juce::String folderRenameTarget;
    int renameTake = -1; // D66 addition: with renameTarget, the take lane being renamed
    int renameRow() const;
    void closeRename()
    {
        renameTarget = {};
        folderRenameTarget = {};
        renameTake = -1;
        const bool focused = nameEditor.hasKeyboardFocus(true);
        nameEditor.setVisible(false);
        if (focused && isShowing()) grabKeyboardFocus();
    }
    // The sticky header, the track band, the divider and an open name editor stay over the rows' controls, in this
    // order. A toFront that reorders repaints the child's whole bounds, so nothing moves while the order holds.
    void keepInFront();
    void positionNameEditor();
    void beginRename(const juce::ValueTree& target);
    void beginTakeRename(const juce::ValueTree& track, int take);
    // Tab order through names: tracks and their open take lanes, in row order (folders and the master skipped).
    void renameAlong(int fromRow, int direction);
    void beginFolderRename(const juce::String& id);
    bool finishRename(int direction = 0);
    struct PartNameEditor : juce::TextEditor
    {
        explicit PartNameEditor(Timeline& t) : timeline(t)
        {
            setTitle("Part name");
            setFont(juce::Font(juce::FontOptions(11.0f)));
            setMultiLine(false);
            setSelectAllWhenFocused(true);
            setIndents(3, 0);
            setBorder(juce::BorderSize<int>(1));
            setColour(backgroundColourId, palette::field);
            setColour(textColourId, palette::text);
            setColour(focusedOutlineColourId, palette::accent);
            setColour(highlightColourId, palette::content);
            setColour(highlightedTextColourId, juce::Colours::white);
        }
        void focusLost(juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost(cause);
            // Commit synchronously so a focus change cannot leave an uncommitted edit behind.
            if (isVisible()) timeline.finishPartRename();
        }
        bool keyPressed(const juce::KeyPress& key) override
        {
            if (key.getKeyCode() == juce::KeyPress::escapeKey) { timeline.closePartRename(); return true; }
            if (key.getKeyCode() == juce::KeyPress::returnKey) { timeline.finishPartRename(); return true; }
            return juce::TextEditor::keyPressed(key);
        }
        Timeline& timeline;
    };
    PartNameEditor partNameEditor {*this};
    juce::ValueTree partRenameTarget;
    // By value: the session builds parts() on demand, so a pointer into it would dangle.
    std::optional<PartInfo> findPartInfo(const juce::ValueTree& identity) const
    {
        if (!identity.isValid()) return {};
        for (const auto& part : owner.session.parts())
            if (part.identity == identity) return part;
        return {};
    }
    void closePartRename()
    {
        partRenameTarget = {};
        const bool focused = partNameEditor.hasKeyboardFocus(true);
        partNameEditor.setVisible(false);
        if (focused && isShowing()) grabKeyboardFocus();
    }
    // The editor follows its part through scrolling, column or height changes; a removed
    // part closes it instead of retargeting the edit.
    void positionPartNameEditor();
    void beginPartRename(const juce::ValueTree& target);
    bool finishPartRename();
    std::vector<std::unique_ptr<Controls>> controls;
    // D83: a visual folder row's disable button (a bus folder's row is its bus channel's controls).
    std::map<juce::String, std::unique_ptr<style::DisableButton>> folderPowers;
    void updateFolderPowers(bool contentChanged);
    // D55: header meters read their own client per track; hidden rows do not poll.
    void timerCallback() override;
    // UI10.5: the optional header columns any track of the list uses; every row keeps them, so the
    // controls line up from the first track to the master.
    style::HeaderColumns listColumns;
    void updateHeaderColumns();
    static style::HeaderRowKind headerKind(ProjectSession::TrackRole role, bool folder)
    {
        return folder ? style::HeaderRowKind::folder : role == ProjectSession::TrackRole::master ? style::HeaderRowKind::master
             : trackRole::acceptsClips(role) ? style::HeaderRowKind::track : style::HeaderRowKind::routing;
    }
    // The header's controls for a row of `width` (the controls' own width, meter included).
    style::HeaderControls headerLayout(int width, int height, style::HeaderRowKind kind) const
    {
        // UI10 Fix 6: the controls end 8 px left of the meter (meter width plus its 2 px inset).
        constexpr int meterReserve = Controls::HeaderMeter::width + 2 + 8;
        return style::layoutHeaderControls({ 0, 0, std::max(0, width - meterReserve), height }, 6, kind, listColumns,
                                           std::max(0, labelWidth - meterReserve));
    }
    int headerNameWidth(int width, int height, ProjectSession::TrackRole role, bool folder = false) const
    {
        return std::max(20, headerLayout(width, height, headerKind(role, folder)).nameRight - 6);
    }
    // `contentChanged` false (a scroll) only moves the sticky controls: what they show is read on the refreshes that
    // follow a change, and reading every header again on each scroll step cost a sixth of the step.
    void updateControls(bool contentChanged = true);
    // The one header under `point` (timeline coordinates) shows its hover controls; none without a point.
    void pointAtHeader(std::optional<juce::Point<int>> point);
    void followHeaderPointer();
    bool paintingState = false, paintSolo = false, paintValue = false, paintDirty = false, paintArm = false;
    juce::Point<float> lastPaintPoint;
    void toggleState(const juce::ValueTree& target, bool solo)
    {
        endStatePaint();
        auto& s = owner.session;
        owner.apply(s.setTrackState({target}, solo, !(solo ? s.trackSoloed(target) : s.trackMuted(target))));
        updateControls();
    }
    // Painting applies to the model immediately but must not run the global
    // refresh: that refresh (Arrangement::refresh) cancels gestures. The outside
    // world is notified once, when the sweep ends.
    void applyPaintState(const std::vector<juce::ValueTree>& targets);
    void beginStatePaint(const juce::ValueTree& target, bool solo, juce::Point<float> point);
    void beginArmPaint(const juce::ValueTree& target, juce::Point<float> point);
    void endStatePaint()
    {
        if (!paintingState) return;
        paintingState = false;
        owner.session.endTrackStateGesture();
        if (!paintDirty) return;
        paintDirty = false;
        if (owner.onChanged) owner.onChanged();
    }
    // A structural or global refresh aborts the sweep without re-entering it.
    void abortStatePaint()
    {
        if (!paintingState) return;
        paintingState = false;
        paintDirty = false;
        owner.session.endTrackStateGesture();
    }
    static bool crosses(juce::Point<float> a, juce::Point<float> b, juce::Rectangle<float> r);
    void dragStatePaint(const juce::MouseEvent& e);
    static constexpr int rulerBase = 24;
    // D90: the timeline rows, then the locator band at the ruler's bottom.
    int rowsHeight() const { return timecode::rulerHeight(owner.session.rulerRows(), rulerBase); }
    int rulerHeight() const { return rowsHeight() + locator::bandHeight; }
    int preferredLabelWidth = 380, labelWidth = preferredLabelWidth; // Default header width (composer request 2026-12-28): fits names, badges and controls at first sight
    TempoLane lane; // built from the constructor argument: `owner` is declared later
    MarkerLanes markers;
    ChordLane chords;
    TransposeLane transposition;
    ArrangementLane blocks;
    // D48: the horizontal zoom in pixels per beat; the session owns it as document view state.
    double scale;
    void setScale(double pixelsPerBeat)
    {
        scale = pixelsPerBeat;
        lane.setScale(pixelsPerBeat);
        markers.setScale(pixelsPerBeat);
        chords.setScale(pixelsPerBeat);
        transposition.setScale(pixelsPerBeat);
        blocks.setScale(pixelsPerBeat);
    }
    // The sticky header: the ruler band, the tempo row and the marker lanes. Rows start under it in
    // content coordinates.
    // The sticky header: ruler, the global band (tempo, markers, arrangement) and the seam closing it.
    int headerHeight() const { return rulerHeight() + lane.laneHeight() + markers.totalHeight() + chords.totalHeight() + transposition.totalHeight() + blocks.totalHeight() + style::trackBandHeight; }
    // D101: the track band closes the global band. It is a child in front of the rows' controls, so a row scrolled
    // under it never shows through; it paints the band, its top rule and the filter's count.
    struct TrackBand : juce::Component
    {
        explicit TrackBand(Timeline& t) : timeline(t) {}
        void paint(juce::Graphics& g) override
        {
            g.fillAll(palette::background);
            const auto tools = getLocalBounds().withTrimmedTop(style::timelineGap);
            g.setColour(palette::surface);
            g.fillRect(tools);
            if (timeline.filter.isEmpty()) return;
            g.setColour(palette::secondary);
            g.setFont(style::font(style::metrics::small));
            g.drawText(timeline.filterCount(), timeline.labelWidth + 10, tools.getY(), 260, tools.getHeight(), juce::Justification::centredLeft, true);
        }
        Timeline& timeline;
    };
    TrackBand band { *this };
    // D101: the track band's search field and "+" menu button; `filter` is its normalised text.
    style::SearchField search;
    style::ToolButton addButton { style::Icon::plus, "Add track" };
    juce::String filter;
    void applySearch()
    {
        const auto next = trackFilter::normalised(search.getText());
        if (next == filter) return;
        filter = next;
        owner.refresh();
    }
    int bodyTop() const { return owner.viewport.getViewPositionY() + headerHeight(); }
    struct ColumnDivider : juce::Component
    {
        explicit ColumnDivider(Timeline& t) : timeline(t)
        {
            setTitle("Resize track column");
            setDescription("Drag horizontally. Escape cancels. Widen/Narrow/Reset track column are available in Commands.");
            setWantsKeyboardFocus(true);
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        }
        void mouseDown(const juce::MouseEvent& e) override
        {
            original = timeline.labelWidth; startX = e.getScreenX(); dragging = true;
            if (isShowing()) grabKeyboardFocus();
        }
        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (dragging) timeline.owner.setTrackColumnWidth(original + e.getScreenX() - startX);
        }
        void mouseUp(const juce::MouseEvent&) override { dragging = false; }
        bool keyPressed(const juce::KeyPress& key) override
        {
            if (dragging)
            {
                if (key.getKeyCode() == juce::KeyPress::escapeKey)
                {
                    dragging = false; timeline.owner.setTrackColumnWidth(original);
                }
                return true;
            }
            if (key.getKeyCode() == juce::KeyPress::leftKey) { timeline.owner.setTrackColumnWidth(timeline.labelWidth - 24); return true; }
            if (key.getKeyCode() == juce::KeyPress::rightKey) { timeline.owner.setTrackColumnWidth(timeline.labelWidth + 24); return true; }
            return false;
        }
        void paint(juce::Graphics& g) override
        {
            g.setColour(hasKeyboardFocus(true) ? palette::accent : palette::divider);
            // D101: the track band is one open strip; the column line skips it.
            g.fillRect(getWidth() - 1, 0, 1, std::max(0, gap.getStart()));
            g.fillRect(getWidth() - 1, gap.getEnd(), 1, std::max(0, getHeight() - gap.getEnd()));
        }
        juce::Range<int> gap;
        Timeline& timeline;
        int original = 130, startX = 0;
        bool dragging = false;
    };
    ColumnDivider divider {*this};
    // Derived geometry only. Rows are channels and folder headers in presentation order;
    // membership, nesting, routing and undo history stay in the session.
    struct Row
    {
        bool isFolder = false;
        juce::String folderID;
        int track = -1;   // channel row, or the bus channel that stands for a bus folder
        int depth = 0;    // indent level from folder nesting
        bool pinned = false; // row belongs to the fixed bottom block (bus, FX, master)
        // D59.2: a macro lane under channel laneOf (track stays -1, so no part, note or track
        // gesture ever lands on it); its header holds that channel's pinned macros.
        int laneOf = -1;
        // D61: an automation lane (its parameter key and lane height) or the "+ Lane" gap under laneOf.
        juce::String automation;
        int automationHeight = 0;
        bool addLane = false;
        // D66: a take lane (its take index) under laneOf.
        int take = -1;
        bool takeLane() const { return take >= 0; }
        bool macroLane() const { return laneOf >= 0 && automation.isEmpty() && !addLane && take < 0; }
        bool automationLane() const { return laneOf >= 0 && automation.isNotEmpty(); }
        int outputs = 0;  // D150: how many output channels this instrument track has
        int owner() const { return track >= 0 ? track : laneOf; }
    };
    // D150: while an instrument has output channels, MIDI and audio rows leave room for its arrow, so the names line up.
    static constexpr int outputArrowWidth = 16;
    bool outputArrows = false;
    int arrowRoom(ProjectSession::TrackRole role) const { return outputArrows && trackRole::acceptsClips(role) ? outputArrowWidth : 0; }
    juce::Rectangle<float> outputArrowArea(int row) const; // empty for a row without output channels
    // D59.2: the lane's header grid of pinned macros, one per channel with an open lane.
    std::map<juce::String, std::unique_ptr<PinnedMacroGrid>> laneGrids;
    // D61: automation lanes. One header per open lane, one "+ Lane" button per gap, keyed by
    // channel ID (and parameter key); the editor holds the one gesture and the point selection.
    std::map<juce::String, std::unique_ptr<AutomationLaneHeader>> automationHeaders;
    // Review 2026-11-05: "+ Add lane" is flat secondary text, as in the piano roll's lane stack.
    struct AddLaneButton final : juce::Button
    {
        AddLaneButton() : juce::Button("+ Add lane") {}
        void paintButton(juce::Graphics& g, bool over, bool down) override
        {
            g.setColour(over || down ? palette::text : palette::secondary);
            g.setFont(float(style::metrics::small));
            g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centredLeft, false);
            if (style::showsFocusRing(*this)) { g.setColour(palette::accent); g.drawRect(getLocalBounds(), 1); }
        }
    };
    std::map<juce::String, std::unique_ptr<AddLaneButton>> addLaneButtons;
    // D66: a take lane's header (board "D66 · Takes"): recessed like an automation lane's, indented one step,
    // with the track stripe, "Take n" and where the comp plays it. A click plays the whole take; ▾ opens the
    // lane menu.
    struct TakeLaneHeader final : juce::Button
    {
        struct MenuButton final : juce::Button
        {
            MenuButton() : juce::Button("Take lane menu") {}
            void paintButton(juce::Graphics& g, bool over, bool down) override
            {
                style::drawDisclosure(g, getLocalBounds().toFloat(), true, over || down ? palette::text : palette::secondary, 14.0f);
                if (style::showsFocusRing(*this)) { g.setColour(palette::accent); g.drawRect(getLocalBounds(), 1); }
            }
        };
        // D76: Solo take, a raised glyph-sized toggle whose lit state is a peacock body with a text "S".
        struct SoloButton final : juce::Button
        {
            SoloButton() : juce::Button("Solo take") {}
            void paintButton(juce::Graphics& g, bool over, bool down) override
            {
                const bool lit = getToggleState();
                style::paintControlBody(g, getLocalBounds(), lit ? palette::content : palette::field, isEnabled(), over, lit || down);
                g.setColour(lit || over ? palette::text : palette::secondary);
                g.setFont(style::font(style::metrics::small).boldened());
                g.drawText("S", getLocalBounds(), juce::Justification::centred, false);
            }
        };
        TakeLaneHeader() : juce::Button("Take")
        {
            addAndMakeVisible(menu);
            addChildComponent(solo);
            addChildComponent(gain);
            setWantsKeyboardFocus(true);
        }
        void resized() override
        {
            menu.setBounds(getWidth() - 28, (getHeight() - 20) / 2, 20, 20);
            const bool twoLines = getHeight() >= 34;
            solo.setVisible(audio);
            gain.setVisible(audio && twoLines);
            solo.setBounds(getWidth() - 50, twoLines ? 3 : (getHeight() - 16) / 2, 18, 16);
            gain.setBounds(getWidth() - 152, 20, 122, 18);
        }
        juce::Rectangle<int> nameArea() const
        {
            const bool twoLines = getHeight() >= 34;
            return { 6, twoLines ? 3 : 0, getWidth() - 40, twoLines ? 18 : getHeight() };
        }
        // A click on the name waits out the double-click time, so a double-click renames without first
        // playing the whole take; elsewhere (and from the keyboard) the click acts at once.
        void mouseUp(const juce::MouseEvent& e) override
        {
            clicksOnName = nameArea().contains(e.getPosition()) ? e.getNumberOfClicks() : 0;
            juce::Button::mouseUp(e);
            clicksOnName = 0;
        }
        void mouseDoubleClick(const juce::MouseEvent& e) override
        {
            if (!nameArea().contains(e.getPosition())) return;
            pendingUse.stopTimer();
            if (onRename) onRename();
        }
        void clicked() override
        {
            if (clicksOnName == 1) pendingUse.startTimer(juce::MouseEvent::getDoubleClickTimeout());
            else if (clicksOnName == 0 && onUse) onUse();
        }
        struct PendingUse final : juce::Timer
        {
            std::function<void()> fire;
            void timerCallback() override { stopTimer(); if (fire) fire(); }
        };
        void paintButton(juce::Graphics& g, bool over, bool) override
        {
            g.setColour(over ? style::colours::automationHeader.brighter(0.15f) : style::colours::automationHeader);
            g.fillRect(getLocalBounds());
            g.setColour(colour);
            g.fillRect(0, 0, 2, getHeight());
            const bool twoLines = getHeight() >= 34;
            g.setColour(palette::text);
            g.setFont(style::font(11.0f).boldened());
            g.drawText(name, 10, twoLines ? 4 : 0, getWidth() - 44, twoLines ? 16 : getHeight(), juce::Justification::centredLeft, true);
            if (twoLines)
            {
                g.setColour(palette::secondary);
                g.setFont(float(style::metrics::small));
                g.drawText(caption, 10, 20, getWidth() - (audio ? 160 : 44), 14, juce::Justification::centredLeft, true);
            }
            // D76: the take group's link glyph and its size after the name.
            if (linked > 0)
            {
                g.setFont(style::font(11.0f).boldened());
                const float x = 10.0f + std::min(static_cast<float>(getWidth() - 110), juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name) + 8.0f);
                const float y = twoLines ? 7.0f : getHeight() / 2.0f - 4.0f;
                g.setColour(palette::secondary);
                g.drawRoundedRectangle(x + 0.6f, y + 1.0f, 6.0f, 4.6f, 2.3f, 1.2f);
                g.drawRoundedRectangle(x + 5.2f, y + 1.0f, 6.0f, 4.6f, 2.3f, 1.2f);
                g.setFont(float(style::metrics::small));
                g.drawText(juce::String(linked), juce::Rectangle<float>(x + 14, y - 3, 20, 13).toNearestInt(), juce::Justification::centredLeft, false);
            }
            if (hasKeyboardFocus(false) || focused)
            {
                g.setColour(palette::accent.withAlpha(0.8f));
                g.drawRect(getLocalBounds().toFloat().reduced(0.75f), 1.5f);
            }
        }
        MenuButton menu;
        SoloButton solo;
        juce::Slider gain;
        bool audio = false; // D76: the lane shows audio parts (Solo take and its gain)
        int linked = 0;     // D76: the size of the lane's take group
        juce::Colour colour;
        juce::String name, caption;
        bool focused = false;
        int clicksOnName = 0;
        std::function<void()> onUse, onRename;
        PendingUse pendingUse;
    };
    std::map<juce::String, std::unique_ptr<TakeLaneHeader>> takeHeaders;
    // The take lane pressed last: the target of the take commands. A Select drag on a lane comps its range.
    juce::ValueTree focusedTakeTrack, focusedTakePart;
    int focusedTakeIndex = -1;
    int compRow = -1;
    double compAnchor = 0, compEnd = 0;
    // D76: the audio comp cut pressed or pointed at last (the target of the shape commands), a cut's crossfade
    // length dragged on its part, and a take slipped on its lane (Cmd-drag).
    std::optional<std::pair<juce::ValueTree, double>> focusedCut;
    struct CompFade { juce::ValueTree part; double beat = 0, seconds = 0; bool equalGain = false; };
    std::optional<CompFade> hoverFade, draggingFade;
    double fadePreview = 0;
    struct TakeSlip { juce::ValueTree part; int row = -1, take = 0; double downBeat = 0, beats = 0; bool snapped = false; };
    std::optional<TakeSlip> takeSlip;
    automationLane::Editor automationEditor;
    // D77: the flat gain line's drag (a part without points): the part gain follows, one undo step.
    struct GainDrag { juce::ValueTree part; double startDb = 0, db = 0; float downY = 0; juce::Rectangle<float> band; bool moved = false; };
    std::optional<GainDrag> gainDrag;
    juce::ValueTree resizingLaneTrack;
    juce::String resizingLaneKey;
    juce::ValueTree resizingTakeTrack;
    int resizingTakeIndex = -1;
    // The lane the composer last pressed: the target of the lane commands.
    juce::ValueTree focusedLaneTrack;
    juce::String focusedLaneKey;
    // The last press landed on a lane: the track height commands resize that lane.
    bool laneKeyboardTarget = false;
    static juce::String laneID(const juce::ValueTree& track, const juce::String& key) { return track[tracktion::IDs::id].toString() + "|" + key; }
    automationLane::Frame frameFor(int r) const
    {
        const float bandTop = static_cast<float>(top(r) + automationLane::gutter + automationLane::padding);
        const float bandHeight = static_cast<float>(std::max(4, height(r) - automationLane::gutter - automationLane::padding * 2));
        return { { static_cast<float>(labelWidth), bandTop, static_cast<float>(std::max(1, getWidth() - labelWidth)), bandHeight },
                 xOfBeatExact(0), scale };
    }
    bool laneSteps(const juce::ValueTree& track, const juce::String& key) const
    {
        const auto target = owner.session.automationTarget(track, key);
        return target && target->discrete;
    }
    // D61.2: the parts on a lane's channel, and the one under an x.
    std::vector<PartInfo> partsOn(int channel) const
    {
        std::vector<PartInfo> result;
        for (const auto& part : partsNow()) if (part.track == channel) result.push_back(part);
        return result;
    }
    std::optional<PartInfo> partAt(int channel, float x) const
    {
        const auto beat = beatOfX(x);
        for (const auto& part : partsOn(channel))
            if (beat >= part.start - 1.0e-9 && beat <= part.start + part.length + 1.0e-9) return part;
        return {};
    }
    // A Track lane edits the track's curve; a Region lane the points of the part under x, in its
    // part-local beats. Nothing when a Region lane has no part there.
    std::optional<automationLane::Editor::Context> laneContext(int r, float x) const;
    // D61.3: a marquee covers the points of every lane row it crosses (each part of a Region lane).
    std::vector<automationLane::Editor::Context> lanesIn(juce::Rectangle<float> area) const;
    // ---- D77 gain lines -------------------------------------------------------------------------------------
    // The gain line's band on an audio part: its waveform area under the name row.
    automationLane::Frame gainFrame(const PartInfo& part) const
    {
        return { previewBounds(bounds(part)), xOfBeatExact(part.start), scale };
    }
    automationLane::Editor::Context gainContext(const PartInfo& part) const;
    bool gainPointsSelected() const
    {
        const auto& picked = automationEditor.selection();
        return std::any_of(picked.begin(), picked.end(), [](const auto& lane) { return lane.key == ProjectSession::gainLaneKey && !lane.indices.empty(); });
    }
    bool editingGain(const PartInfo& part) const
    {
        return automationEditor.editing(owner.session.trackIdentity(part.track), ProjectSession::gainLaneKey, part.identity);
    }
    // The line's position (0…1) at an arrangement beat. Exact (through the part's stretch, warp and reverse) from the
    // stored points; the editor's working copy while a gesture runs.
    std::function<double(double)> gainPositionAt(const PartInfo& part, bool stored = false) const;
    // The waveform's scale by the curve at an original-file second (relative to the part gain); empty without points.
    std::pair<std::function<float(double)>, std::uint64_t> gainScale(const PartInfo& part) const;
    // Paints the line over an audio part: the dashed 0 dB level, the total as it plays, the points (selected in oxblood),
    // the bend handles and, while a point or the flat line is dragged, its readout.
    void paintGainLine(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour ink, juce::Colour zero);
    // A press on a gain line (Show Gain Lines on): the armed tool edits the part's curve; Select only near the line
    // or a point, where a part without points drags its part gain. Name row, edges, fade handles and Scissors keep
    // their part gestures.
    bool beginGainGesture(const juce::MouseEvent& e);
    void dragGain(const juce::MouseEvent& e);

    void regionFrame(automationLane::Editor::Context& context, const PartInfo& part) const;
    juce::String noPartMessage(int r, float x) const
    {
        const auto beat = std::max(0.0, static_cast<double>(beatOfX(x)));
        const auto bar = owner.session.formatPosition(timecode::Format::bars, beat).upToFirstOccurrenceOf(".", false, false);
        return juce::String::fromUTF8("Region automation lives in a part \xe2\x80\x94 there is no part at bar ") + bar + " on "
             + owner.session.trackName(owner.session.trackIdentity(rows[static_cast<size_t>(r)].laneOf)) + ".";
    }
    // The bottom seam of an automation lane resizes it (it is the next lane's gutter, or the gap).
    // D66 addition: a take lane's own height, or the live preview while its seam is dragged.
    int takeLaneHeightOf(const Row& row) const
    {
        const auto track = owner.session.trackIdentity(row.laneOf);
        return track == resizingTakeTrack && row.take == resizingTakeIndex ? resizePreview : owner.session.takeLaneHeight(track, row.take);
    }
    int takeEdgeAt(juce::Point<float> point) const;
    // D66 addition: a comp cut on a take lane: a boundary of the part's comp where this lane's take starts or ends,
    // within 4 pixels. With Select it is dragged between its neighbouring cuts.
    struct CompCut { juce::ValueTree part, track; double beat = 0, low = 0, high = 0; int take = -1; };
    std::optional<CompCut> compCutAt(juce::Point<float> point) const;
    std::optional<CompCut> hoverCut, draggingCut;
    double cutPreview = 0;
    // A take's ranges as painted: while a cut is dragged, the edges at it follow the preview.
    std::vector<std::pair<double, double>> shownTakeRanges(const juce::ValueTree& part, int take) const;
    int laneEdgeAt(juce::Point<float> point) const;
    void paintAutomationLanes(juce::Graphics& g, juce::Rectangle<int> area);
    // D62: what the pass has written so far, a 2 px danger stroke (it lands on stop, thinned).
    static void paintWriting(juce::Graphics& g, const std::vector<std::vector<ProjectSession::AutomationPoint>>& runs, const automationLane::Frame& frame);
    // The lanes a pass writes repaint while it runs, and once more when it lands.
    void repaintWritingLanes();
    std::set<int> writingRows;
    // D61.3: the Shape preview over its lane, and the marquee across lanes.
    void paintShapePreview(juce::Graphics& g);
    automationLane::Look laneLook(const juce::ValueTree& track, const juce::String& key) const
    {
        automationLane::Look look;
        const auto custom = owner.session.automationLaneColour(track, key);
        look.colour = custom.isTransparent() ? owner.session.trackColour(track) : custom;
        look.steps = laneSteps(track, key);
        look.read = owner.session.automationLaneRead(track, key) && owner.session.automationRead();
        return look;
    }
    // D61.2, the board: parts are a faint track-colour band holding their Region curves; elsewhere a
    // darker band where the Track curve plays as a dashed guide.
    void paintRegionLane(juce::Graphics& g, int r, juce::Rectangle<int> laneArea);
    void updateAutomationControls();
    // D66: "Plays 9.1–11.1, 14.1–17.1" (bar.beat), or that the comp does not play the take.
    juce::String takeCaption(const juce::ValueTree& track, int take) const;
    void updateTakeControls();
    void focusTake(const juce::ValueTree& track, int take);
    // D66: each part's take on its lane: an 8 % band, 24 % where the comp plays the take, its notes at full
    // strength there and at 35 % elsewhere; the comp drag shows the shared range overlay and its readout.
    void paintTakeLanes(juce::Graphics& g, juce::Rectangle<int> area);
    // D66: on a part with takes, dashed section edges and a "Take n" caption per section.
    void paintCompMarks(juce::Graphics& g, const juce::ValueTree& identity, double partStart, juce::Rectangle<float> rect, juce::Colour ink);
    void focusLane(const juce::ValueTree& track, const juce::String& key);
    // The playhead moves: the headers' values follow it.
    void updateAutomationValues()
    {
        for (auto& [id, header] : automationHeaders)
            if (header->isVisible()) showValue(*header);
    }
    // The value at the playhead in its units; D62: a lane that writes says so beside it, in danger.
    void showValue(AutomationLaneHeader& header)
    {
        const bool writing = owner.session.automationWriting(header.track, header.key);
        header.setValue(owner.session.automationValueText(header.track, header.key, owner.session.automationCurrentValue(header.track, header.key))
                        + (writing ? juce::String::fromUTF8(" \xc2\xb7 writing") : juce::String()), writing);
    }
    static constexpr int laneCaption = 18;
    bool hasMacroLane(const juce::ValueTree& identity) const
    {
        return owner.session.hasPinnedMacros(identity) && owner.session.pinnedMacrosShown(identity);
    }
    // Rows of cells as wide as the lane's header, so every pinned macro is always visible.
    int laneHeightFor(int track, int depth) const
    {
        const auto count = static_cast<int>(owner.session.pinnedMacros(owner.session.trackIdentity(track)).size());
        const int per = std::max(1, (labelWidth - depth * indentStep - 12) / PinnedMacroGrid::cellWidth);
        return laneCaption + std::max(1, (count + per - 1) / per) * PinnedMacroGrid::cellHeight + 4;
    }
    std::vector<Row> rows;
    // Pixels a nested row's whole header steps right per folder depth.
    static constexpr int indentStep = 14;
    std::vector<int> rowTops { rulerBase };
    // First pinned row; rows[pinnedStart..] are laid out in the sticky bottom block.
    int pinnedStart = 0;
    // D50: rows[0..topEnd) are pinned to the top and stick under the header.
    int topEnd = 0;
    // While painting the sticky top block, rows below it render nowhere.
    bool paintingTopBlock = false;
    ProjectSession::FolderInfo folderOf(const juce::String& id) const { return owner.session.folder(id); }
    void rebuildRows();
    int top(int row) const
    {
        row = std::clamp(row, 0, static_cast<int>(rows.size()));
        if (row < topEnd) return owner.viewport.getViewPositionY() + rowTops[static_cast<size_t>(row)];
        // Every pinned row, the first one included, is laid out in the sticky block.
        if (row < pinnedStart) return rowTops[static_cast<size_t>(row)];
        return pinnedTop() + rowTops[static_cast<size_t>(row)] - rowTops[static_cast<size_t>(pinnedStart)];
    }
    int height(int row) const { return rowTops[static_cast<size_t>(std::clamp(row + 1, 0, static_cast<int>(rowTops.size()) - 1))]
        - rowTops[static_cast<size_t>(std::clamp(row, 0, static_cast<int>(rowTops.size()) - 1))]; }
    // D50: bottom of the sticky top block (the body top when nothing is pinned).
    int topBlockBottom() const { return owner.viewport.getViewPositionY() + rowTops[static_cast<size_t>(topEnd)]; }
    // A scrolling row whose top slid under the sticky top block.
    // A scrolling row partly or wholly under the pinned top block or the sticky bottom block hides its controls.
    bool underStickyBlock(int row) const
    {
        if (row < topEnd || row >= pinnedStart) return false;
        if (topEnd > 0 && top(row) < topBlockBottom()) return true;
        return pinnedStart < static_cast<int>(rows.size()) && top(row) + height(row) > pinnedTop();
    }
    int pinnedHeight() const { return rowTops.back() - rowTops[static_cast<size_t>(pinnedStart)]; }
    // Bottom of the scrolling musical rows in content coordinates.
    int normalContentBottom() const { return rowTops[static_cast<size_t>(pinnedStart)]; }
    // D29: the pinned block is sticky at the bottom of the visible area, over the music that scrolls
    // under it (the content ends with room for the last row to clear it). In a view too short to leave
    // the music as much room as the block, it follows the content instead, so the music stays reachable.
    int pinnedTop() const
    {
        if (pinnedStart >= static_cast<int>(rows.size())) return normalContentBottom();
        const int visibleBottom = owner.viewport.getViewPositionY() + owner.viewport.getMaximumVisibleHeight();
        const int sticky = visibleBottom - pinnedHeight();
        // Stay sticky at the bottom as long as at least one normal track row remains reachable between top-pinned and bottom-pinned blocks.
        return sticky - topBlockBottom() >= std::min(pinnedHeight(), trackHeight::normal) ? sticky : std::max(normalContentBottom(), sticky);
    }
    // Scrollable content ends with the pinned block, so the last musical row can clear it.
    int contentHeight() const { return normalContentBottom() + pinnedHeight() + 38; }
    int rowAt(float y) const;
    // Channel index for hit testing; a bus folder row stands for its bus channel.
    int trackAt(float y) const
    {
        const int row = rowAt(y);
        return row < 0 ? -1 : rows[static_cast<size_t>(row)].track;
    }
    int rowOfTrack(int track) const
    {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].track == track) return static_cast<int>(i);
        return -1;
    }
    int rowOfFolder(const juce::String& id) const
    {
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].isFolder && rows[i].folderID == id) return static_cast<int>(i);
        return -1;
    }
    bool trackVisible(int track) const { return rowOfTrack(track) >= 0; }
    int edgeAt(juce::Point<float> point) const;
    void updateHeight()
    {
        rebuildRows();
        setSize(getWidth(), std::max(owner.viewport.getMaximumVisibleHeight(), contentHeight()));
        updateControls();
        repaint();
    }
    static juce::Rectangle<float> previewBounds(juce::Rectangle<float> rect)
    {
        const auto offset = std::min(17.0f, rect.getHeight() - 3);
        return {rect.getX(), rect.getY() + offset, rect.getWidth(),
                std::max(1.0f, rect.getHeight() - offset - 4)};
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverCut && !draggingCut) { hoverCut.reset(); repaint(); }
        if (hoverFade && !draggingFade) { hoverFade.reset(); repaint(); } // D76
        if (hoverAudio.isValid() || hoverCrossfade.isValid()) { hoverAudio = hoverCrossfade = {}; repaint(); } // D70
        if (stretchHover) { stretchHover.reset(); repaint(); } // D71
        slipHover = false; // D104
    }
    void mouseMove(const juce::MouseEvent& e) override;
    // The sticky track-header column, left of the beat axis.
    bool inTrackColumn(juce::Point<float> point) const { return point.x < owner.viewport.getViewPositionX() + labelWidth; }
    bool inRuler(juce::Point<float> point) const
    {
        const int y = owner.viewport.getViewPositionY();
        return point.y >= y && point.y < y + rowsHeight() && point.x >= owner.viewport.getViewPositionX() + labelWidth;
    }
    bool inLocatorBand(juce::Point<float> point) const
    {
        const int y = owner.viewport.getViewPositionY() + rowsHeight();
        return point.y >= y && point.y < y + locator::bandHeight && point.x >= owner.viewport.getViewPositionX() + labelWidth;
    }
    int locatorRow(juce::Point<float> point) const
    {
        return juce::roundToInt(point.y) - owner.viewport.getViewPositionY() - rowsHeight();
    }
    // D105: the axis is a window of the whole arrangement, at most axisWindow px wide, so every position in it stays
    // exact in float. axisOffset is the window's left edge in whole-arrangement pixels (whole pixels; 0 while the
    // arrangement fits); content x of a beat is labelWidth + beat × scale − axisOffset.
    static constexpr double axisWindow = 4194304.0;
    double axisOffset = 0;
    double leadIn = 0; // D121: pixels before beat 0, where the Editor's keybed and drawer lie
    double axisEnd = 32; // the arrangement's end in beats, set by refresh(); the scroll bar spans to it
    double xOfBeatExact(double beat) const { return labelWidth + leadIn + beat * scale - axisOffset; }
    static constexpr double farEdge = 8192.0;
    // D105: sample depth, where one sample of the project clock is at least 2 px wide at `beat`. There audio edits
    // land on whole samples instead of a grid that is far coarser; MIDI keeps its grid.
    double pixelsPerSample(double beat) const
    {
        const auto secondsPerBeat = (owner.session.secondsAtBeat(beat + 1.0e-3) - owner.session.secondsAtBeat(beat)) / 1.0e-3;
        const auto rate = owner.session.displaySampleRate();
        return secondsPerBeat > 0 && rate > 0 ? scale / (secondsPerBeat * rate) : 0.0;
    }
    bool atSampleDepth(double beat) const { return pixelsPerSample(beat) >= 2.0; }
    double toWholeSample(double beat) const
    {
        const auto rate = owner.session.displaySampleRate();
        return owner.session.beatAtSeconds(std::round(owner.session.secondsAtBeat(beat) * rate) / rate);
    }
    // A beat delta whose length in seconds, measured from `from`, is a whole number of samples.
    double wholeSampleDelta(double from, double delta) const
    {
        const auto rate = owner.session.displaySampleRate();
        const auto seconds = owner.session.secondsAtBeat(from + delta) - owner.session.secondsAtBeat(from);
        return owner.session.beatAtSeconds(owner.session.secondsAtBeat(from) + std::round(seconds * rate) / rate) - from;
    }
    // Where an audio edit lands: free with Alt, on a whole sample at sample depth, else on the grid.
    double snapAudio(double beat, bool free) const
    {
        return free ? beat : atSampleDepth(beat) ? toWholeSample(beat) : owner.session.snapToGrid(beat, scale);
    }
    // "sample 4 013 701": the project clock's sample at a beat, digits in groups of three.
    juce::String sampleText(double beat) const;
    double beatOfX(double x) const { return (x - labelWidth - leadIn + axisOffset) / scale; }
    float xOfBeat(double beat) const { return static_cast<float>(xOfBeatExact(beat)); }
    // A whole-pixel x for lines, kept in int range for beats far outside the window (D105).
    int xPixel(double beat) const { return juce::roundToInt(std::clamp(xOfBeatExact(beat), -farEdge, getWidth() + farEdge)); }
    std::optional<locatorBand::Gesture> locatorGesture;
    void scrubTo(float x, bool press)
    {
        // The press relocates through seek() (playback continues there); later drag positions use scrub().
        // The playhead lands on the grid, as parts and notes do; Alt places it freely.
        const auto free = juce::ModifierKeys::currentModifiers.isAltDown();
        const auto beat = std::max(0.0, free ? beatOfX(x) : owner.session.snapToGrid(beatOfX(x), scale));
        const auto result = press ? owner.session.seek(beat) : owner.session.scrub(beat);
        if (result.failed()) { if (owner.onError) owner.onError(result.getErrorMessage()); }
        else
        {
            if (owner.onSeek) owner.onSeek();
            if (owner.onRulerLocate) owner.onRulerLocate();
        }
    }
    juce::Rectangle<float> bounds(const PartInfo& p) const;
    void paint(juce::Graphics& g) override;
    int shownTracks() const
    {
        int shown = 0;
        for (const auto& row : rows)
            if (row.track >= 0 && !row.isFolder && !row.pinned) ++shown;
        return shown;
    }
    juce::String filterCount() const
    {
        int total = 0;
        for (int i = 0; i < owner.session.trackNames().size(); ++i)
            if (!trackRole::isPinned(owner.session.role(owner.session.trackIdentity(i)))) ++total;
        return juce::String(shownTracks()) + " of " + juce::String(total) + " tracks" + juce::String::fromUTF8(" \xc2\xb7 ") + "Esc clears";
    }
    // What one paint asks the session more than once, read once: every such question walks the edit's tracks,
    // and a paint asks them per part (its colour, its audio view, its fades) whatever the size of its clip.
    // An audio part's fades as fadeLayout reads them, in seconds.
    struct FadeTimes
    {
        double startSeconds = 0, lengthSeconds = 0, fadeInSeconds = 0, fadeOutSeconds = 0, overlapInSeconds = 0, overlapOutSeconds = 0;
        tracktion::AudioFadeCurve::Type fadeInShape = tracktion::AudioFadeCurve::convex, fadeOutShape = tracktion::AudioFadeCurve::convex;
    };
    struct PaintModel
    {
        std::vector<juce::ValueTree> tracks;
        std::vector<juce::Colour> colours;
        std::optional<std::vector<PartInfo>> parts;
        // By part id: a sliced kit paints hundreds of parts, each asking several times.
        std::unordered_map<juce::String, std::optional<ProjectSession::AudioPartView>> audio;
        std::unordered_map<juce::String, std::optional<FadeTimes>> fades;
        std::optional<std::unordered_map<juce::String, ProjectSession::AudioPartView>> moved; // while parts are dragged
    };
    mutable std::optional<PaintModel> paintModel; // set only while paint() runs
    juce::ValueTree trackAt(int index) const
    {
        if (!paintModel) return owner.session.trackIdentity(index);
        if (paintModel->tracks.empty())
            for (int i = 0, count = owner.session.trackNames().size(); i < count; ++i) paintModel->tracks.push_back(owner.session.trackIdentity(i));
        return juce::isPositiveAndBelow(index, static_cast<int>(paintModel->tracks.size())) ? paintModel->tracks[static_cast<size_t>(index)] : juce::ValueTree();
    }
    juce::Colour trackColourAt(int index) const;
    std::vector<PartInfo> partsNow() const
    {
        if (!paintModel) return owner.session.parts();
        if (!paintModel->parts) paintModel->parts = owner.session.parts();
        return *paintModel->parts;
    }
    std::optional<ProjectSession::AudioPartView> audioView(const juce::ValueTree& identity) const
    {
        if (!paintModel) return owner.session.audioPart(identity);
        const auto id = identity[tracktion::IDs::id].toString();
        if (id.isEmpty()) return owner.session.audioPart(identity);
        if (const auto found = paintModel->audio.find(id); found != paintModel->audio.end()) return found->second;
        return paintModel->audio.emplace(id, owner.session.audioPart(identity)).first->second;
    }
    // Caption widths by font and text: shaping a part's name again on every paint costs more than drawing it.
    mutable std::unordered_map<juce::String, float> textWidths;
    float textWidth(const juce::Font& font, const juce::String& text) const
    {
        if (textWidths.size() > 4096) textWidths.clear();
        const auto key = font.toString() + "\n" + text;
        if (const auto found = textWidths.find(key); found != textWidths.end()) return found->second;
        return textWidths[key] = juce::GlyphArrangement::getStringWidth(font, text);
    }
    // Part captions, shaped once per font, text and box size: as Graphics::drawText, whose own cache keeps 128 and
    // so shapes again on every paint once a view shows more captions than that (a sliced drum kit shows hundreds).
    // D144: the name a header row shows in `width`; a shortened one is kept whole for the row's tooltip.
    juce::String shownHeaderName(const juce::Graphics& g, int row, const juce::String& name, int width)
    {
        const auto shown = style::shortenName(g.getCurrentFont(), name, static_cast<float>(width));
        if (shown == name) shortenedNames.erase(row);
        else shortenedNames[row] = name;
        return shown;
    }
    juce::String headerNameTooltip(int row) const
    {
        const auto found = shortenedNames.find(row);
        return found != shortenedNames.end() ? found->second : juce::String();
    }
    std::map<int, juce::String> shortenedNames; // by row, as last painted
    // D149: the icon a header row shows (empty: the kind or folder glyph), and where that icon or glyph is drawn: empty
    // for rows that have neither.
    juce::String shownHeaderIcon(int row) const;
    juce::Rectangle<float> headerIconArea(int row) const;
    std::optional<juce::Rectangle<int>> headerIconScreenArea(const juce::ValueTree& target) const;
    mutable std::unordered_map<juce::String, juce::GlyphArrangement> captionGlyphs;
    mutable std::unordered_map<juce::String, float> captionWidths; // the unconstrained width of each "f" entry
    void drawCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, bool ellipsis = true) const;
    void paintRows(juce::Graphics& g);
    // The grid, the lanes and the parts: everything the fixed column is painted over.
    void paintTimeline(juce::Graphics& g, juce::Rectangle<int> area);
    void paintContent(juce::Graphics& g);
    // D51: a folder row shows its members' parts, nested folders included, as dimmed read-only
    // miniatures: one band per member, merged when the members outnumber readable bands.
    void paintFolderThumbnails(juce::Graphics& g, const std::vector<PartInfo>& parts, juce::Rectangle<int> clip);
    // D43: bar numbers follow the meter map, and a bar that starts a change also shows that meter,
    // so a 6/8 section is readable without a separate lane. Drawn in the sticky lane's coordinates.
    void paintRuler(juce::Graphics& g);
    // D45: every marker crosses the rows from top to bottom, the pinned footer included.
    void paintMarkerLines(juce::Graphics& g, float top, float bottom);
    // The pinned block is an opaque footer: scrolled music never shows through it, and the same
    // beat grid and playhead continue across it so the footer still reads as part of the timeline.
    void paintPinnedBlock(juce::Graphics& g, int left);
    // Alternate bars, subdivisions and bar lines between two heights, across the clip's `area`.
    void paintGrid(juce::Graphics& g, juce::Rectangle<int> area, int top, int bottom);
    bool clearPartSelection(); // false when no part was selected
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void setPlayhead(double beat);
    std::vector<juce::ValueTree> rowTracks() const; // the channels shown, top to bottom
    bool selectRowTrack(int track, bool extend);
    void extendTrackSelection(int direction);
    void showRow(int row); // scrolls until the row is in the view
    void selectHeaderRow(juce::Point<float> position, bool extend);
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;
    void cancel();
    juce::ValueTree resizingTrack;
    juce::String resizingFolder;
    int resizeOriginal = trackHeight::normal, resizePreview = trackHeight::normal;
    float resizeDownY = 0;
    // Header drag: reorder channels and folders, and move them in or out of folders.
    juce::ValueTree draggedTrack;
    juce::String draggedFolder;
    juce::Point<float> dragDownPoint;
    bool dragArmed = false, dragActive = false;
    bool deferredHeaderSelect = false; // a press inside a multi-track selection selects on release, not on press
    int dropRow = -1, dropTrackIndex = -1, dropDepth = 0, dropIntoFolderRow = -1;
    juce::String dropFolder, dropBeforeFolder;
    void updateDropTarget(juce::Point<float> point);
    // Scrolls the rows when a header drag nears or passes their visible top or bottom. Returns where the pointer then is
    // in the content, held inside the visible rows while there is more to scroll, so a release lands where the line shows.
    juce::Point<float> scrollTrackDrag(juce::Point<float> point);
    // D94: a track preset or a plugin dragged from the Browser. A plugin over a channel's header, away
    // from its edges, goes to that channel; anything else lands between rows like a moved track, and an
    // effect over empty space lands nowhere.
    bool browserDrop = false;
    juce::ValueTree browserTarget;
    int browserTargetRow = -1;
    // D06.2: chords dragged out of the chord lane. Over a MIDI track's lane the dashed ghost shows the
    // range they would be written to, held where the pointer grabbed them and snapped to the grid (Alt free);
    // the drop opens Write chords to track.
    std::vector<chord::Event> chordDrop;
    int chordDropRow = -1;
    void updateChordDrop(const std::vector<int>& ids, juce::Point<float> at, double grabOffset);
    void paintChordDrop(juce::Graphics& g, int left);
    bool isInterestedInDragSource(const SourceDetails& details) override
    {
        return PresetList::isTrackPresetDrag(details.description) || PresetList::isPresetDrag(details.description)
            || PluginList::pluginFor(details.description).has_value() || !ChordLane::draggedChords(details.description).empty()
            || !AudioFileList::filesFor(details.description).isEmpty();
    }
    void itemDragMove(const SourceDetails& details) override;
    void itemDragExit(const SourceDetails&) override
    {
        clearAudioDrop();
        chordDrop.clear();
        chordDropRow = -1;
        browserDrop = false;
        dropRow = browserTargetRow = -1;
        repaint();
    }
    void itemDropped(const SourceDetails& details) override;
    void paintDragIndicator(juce::Graphics& g, int left);
    void finishTrackDrag();
    // D49: inline note editing, one part at a time. Values are part-local beats; the pitch axis stays
    // frozen while a gesture runs and refits on release. One gesture is one Tracktion transaction.
    enum class NoteGesture { none, move, resize, resizeStart, lasso, paint, erase, velocity, laneResize, draw, copy };
    NoteGesture noteGesture = NoteGesture::none;
    bool noteKeyboardTarget = false;
    PartInfo notePart;
    inlineNotes::Axis noteAxis;
    std::vector<NoteEdit> noteStarting, notePreviewEdits;
    std::vector<juce::ValueTree> noteBase, noteErase;
    NoteValue noteAnchor;
    juce::ValueTree noteCopyPressed; // D156: the note under the press of a copy drag
    bool noteCopyMoved = false;
    juce::Point<float> noteDown, noteLast;
    juce::Rectangle<float> noteLasso;
    double paintAnchor = 0;
    int paintPitchRow = 60, laneStart = 0, lanePreview = 0;
    // Wheel scroll of each track's pitch axis, in semitones from the fitted range; session-local view.
    std::vector<std::pair<juce::ValueTree, int>> pitchOffsets;
    float wheelRemainder = 0;
    int pitchOffset(int track) const
    {
        const auto id = owner.session.trackIdentity(track);
        for (const auto& [tree, offset] : pitchOffsets) if (tree == id) return offset;
        return 0;
    }
    int velocityHeightFor(int track) const
    {
        const auto id = owner.session.trackIdentity(track);
        if (!owner.session.inlineVelocityLane(id)) return 0;
        return noteGesture == NoteGesture::laneResize && track == notePart.track ? lanePreview
                                                                                : owner.session.inlineVelocityHeight(id);
    }
    // Plain vertical wheel over an inline part or its header keybed scrolls that track's pitches.
    bool wheelInline(juce::Point<float> position, const juce::MouseWheelDetails& wheel);
    bool inlineTrackActive(const juce::ValueTree& track) const
    {
        if (!owner.session.inlineEditing(track)) return false;
        return !(resizingTrack == track && resizePreview < trackHeight::presets[3]);
    }
    bool inlinePart(const PartInfo& part) const
    { return !part.audio && inlineTrackActive(owner.session.trackIdentity(part.track)); }
    // One axis per track, fitted to the notes of all its parts, so the header keybed serves them all.
    inlineNotes::Axis trackAxis(int track) const;
    inlineNotes::Layout inlineLayout(const PartInfo& part) const
    {
        return inlineNotes::layout(previewBounds(bounds(part)), part.length, trackAxis(part.track), velocityHeightFor(part.track));
    }
    static constexpr int inlineKeybedWidth = 20;
    int keybedWidthFor(int track) const
    {
        return track >= 0 && inlineTrackActive(trackAt(track)) ? inlineKeybedWidth : 0;
    }
    void paintInlineKeybeds(juce::Graphics& g, int left);
    // The note under the pointer in an inline part, and where on it the pointer is.
    struct NoteHit { NoteEdit note; juce::Rectangle<float> bounds; bool start = false, end = false; };
    std::optional<NoteHit> inlineNoteAt(const PartInfo& part, juce::Point<float> position) const;
    bool inlineLaneEdgeAt(juce::Point<float> position) const
    {
        const auto part = inlineAreaAt(position);
        if (!part) return false;
        const auto lane = inlineLayout(*part).velocity;
        return !lane.isEmpty() && std::abs(position.y - lane.getY()) <= 3.0f;
    }
    bool inlineEdgeAt(juce::Point<float> position) const
    {
        if (owner.tool == Arrangement::Tool::erase || owner.tool == Arrangement::Tool::paint
            || owner.tool == Arrangement::Tool::cut || owner.tool == Arrangement::Tool::glue) return false;
        const auto part = inlineAreaAt(position);
        const auto hit = part ? inlineNoteAt(*part, position) : std::nullopt;
        return hit && (hit->start || hit->end);
    }
    std::optional<PartInfo> inlineAreaAt(juce::Point<float> position) const
    {
        if (position.y < bodyTop() || position.x < owner.viewport.getViewPositionX() + labelWidth) return {};
        if (const auto part = partAt(position); part && inlinePart(*part)
            && previewBounds(bounds(*part)).contains(position))
            return part;
        return {};
    }
    // Notes the part shows: those inside its visible length, with the live gesture preview applied.
    std::vector<NoteEdit> inlineNotesOf(const PartInfo& part) const;
    std::vector<juce::ValueTree> noteSelection() const
    { return owner.selectedNotes ? owner.selectedNotes() : std::vector<juce::ValueTree>{}; }
    static bool contains(const std::vector<juce::ValueTree>& list, const juce::ValueTree& id)
    { return std::find(list.begin(), list.end(), id) != list.end(); }
    void selectNotes(std::vector<juce::ValueTree> notes)
    {
        if (owner.onSelectNotes) owner.onSelectNotes(std::move(notes));
        repaint();
    }
    void paintInline(juce::Graphics& g, const PartInfo& part, juce::Colour colour);
    double snapLocal(double local, bool bypass, grid::Rounding rounding = grid::Rounding::nearest) const
    {
        if (bypass) return local;
        return owner.session.snapToGrid(notePart.start + local, scale, rounding) - notePart.start;
    }
    double cellAt(float x, bool bypass) const
    {
        const auto local = std::max(0.0, inlineLayout(notePart).beatAt(x));
        if (bypass || owner.session.gridSetting().mode == grid::Mode::free) return std::floor(local * 960.0) / 960.0;
        return std::max(0.0, snapLocal(local, false, grid::Rounding::down));
    }
    // Part-local values into the editor frame of ProjectSession's note API.
    std::vector<NoteEdit> toFrame(std::vector<NoteEdit> notes) const
    {
        const auto offset = notePart.start - owner.session.editorOriginInBeats();
        for (auto& note : notes) note.value.start += offset;
        return notes;
    }
    // D49 velocity readout and entry: the dot under the pointer, its bubble and the numeric field.
    juce::ValueTree shownVelocity;
    velocity::Field velocityField;
    std::vector<NoteEdit> velocityEditing;
    PartInfo velocityPart;
    std::optional<NoteEdit> velocityDotAt(const PartInfo& part, juce::Point<float> position) const;
    void hoverVelocity(juce::Point<float> position);
    // Opens the field on a dot: it writes the selection when the note is part of it, else that note.
    void editVelocity(const PartInfo& part, const NoteEdit& note);
    void applyVelocityEntry(int value)
    {
        notePart = velocityPart;
        const auto edits = toFrame(velocity::withVelocity(velocityEditing, value));
        velocityEditing.clear();
        owner.apply(owner.session.editNotes(edits));
    }
    // The command: the field on the first selected note of an inline part with a visible lane.
    bool editSelectedVelocity()
    {
        const auto selection = noteSelection();
        for (const auto& part : owner.session.parts())
            if (inlinePart(part) && !inlineLayout(part).velocity.isEmpty())
                for (const auto& note : inlineNotesOf(part))
                    if (contains(selection, note.identity)) { editVelocity(part, note); return true; }
        return false;
    }
    void beginNoteGesture(const PartInfo& part, const juce::MouseEvent& e);
    void extendNotePaint(float x, bool bypass);
    void collectNoteErase(juce::Point<float> position);
    void dragVelocity(juce::Point<float> position);
    void dragNoteGesture(const juce::MouseEvent& e);
    void commitNoteGesture();
    void cancelNoteGesture()
    {
        if (noteGesture == NoteGesture::none) return;
        noteGesture = NoteGesture::none;
        shownVelocity = {}; // the next pointer move reads the dot again
        noteStarting.clear(); notePreviewEdits.clear(); noteErase.clear(); noteLasso = {};
        repaint();
    }
    Arrangement& owner;
    PartInfo moving;
    juce::Point<float> down;
    juce::ValueTree resizingPart;
    double partResizeStart = 0, partResizeOriginal = 0, partResizePreview = 0, partResizeDownX = 0;
    double playheadBeat = 0, previewStart = 0;
    int previewTrack = 0;
    bool dragging = false, partKeyboardTarget = true;
    // D46: part multi-selection state: the last plain-clicked part anchors Shift ranges.
    juce::ValueTree rangeAnchor;
    bool groupDrag = false, dragMoved = false, marqueeArmed = false, marqueeExtend = false;
    std::optional<ProjectSession::TrackSelection> draggedTracks; // several selected tracks a part drag keeps selected
    bool copyDrag = false; // Cmd-drag of parts: the drop copies them, the originals stay
    // D46/D73: the selection a click on one of its parts collapsed, kept for the double-click that may follow, so
    // the double-click opens the whole selection with that part active.
    std::vector<juce::ValueTree> collapsedSelection;
    juce::ValueTree collapsedOn;
    bool collapseReopens = false; // the pressed part was already selected with others, not joined by the press
    double collapsedAt = 0;
    juce::Point<float> marqueeDown;
    juce::Rectangle<float> marqueeRect;
    std::vector<juce::ValueTree> marqueeHits;
    void togglePart(const juce::ValueTree& identity);
    void selectRange(const juce::ValueTree& identity);
    bool scrubbingPlayhead = false;
    // Paint and Erase are gesture tools: one Tracktion transaction per stroke, previewed here.
    static constexpr double barLength = 4, paintedLength = 16;
    double beatAt(float x) const { return std::max(0.0, beatOfX(x)); }
    std::optional<PartInfo> partEndAt(juce::Point<float> position) const;
    // D81: the part under the pointer for every gesture. A frozen track's parts are locked, so they are not found
    // here; frozenPartAt finds them for the click that says so.
    // A scrolling part under the sticky top or bottom block is hidden there: the block takes the click.
    bool coveredBySticky(const PartInfo& p, float y) const
    {
        const int row = rowOfTrack(p.track);
        if (row < topEnd || row >= pinnedStart) return false;
        return (topEnd > 0 && y < static_cast<float>(topBlockBottom()))
            || (pinnedStart < static_cast<int>(rows.size()) && y >= static_cast<float>(pinnedTop()));
    }
    std::optional<PartInfo> partAt(juce::Point<float> position) const
    {
        const auto parts = owner.session.parts();
        for (auto it = parts.rbegin(); it != parts.rend(); ++it)
            if (bounds(*it).contains(position) && !coveredBySticky(*it, position.y)) return owner.session.partFrozen(it->identity) ? std::nullopt : std::optional<PartInfo>(*it);
        return {};
    }
    std::optional<PartInfo> frozenPartAt(juce::Point<float> position) const
    {
        const auto parts = owner.session.parts();
        for (auto it = parts.rbegin(); it != parts.rend(); ++it)
            if (bounds(*it).contains(position) && !coveredBySticky(*it, position.y) && owner.session.partFrozen(it->identity)) return *it;
        return {};
    }
    bool isEraseTarget(const juce::ValueTree& identity) const
    { return std::find(eraseTargets.begin(), eraseTargets.end(), identity) != eraseTargets.end(); }
    void collectErase(juce::Point<float> position, bool begin);
    // D92 scissors: the targets are fixed at the press, the stroke collects project-beat cuts.
    std::vector<juce::ValueTree> cutTargetsAt(juce::Point<float> position) const
    {
        const auto part = position.y >= bodyTop() ? partAt(position) : std::nullopt;
        return part ? gestureParts(*part, Align::any) : std::vector<juce::ValueTree> {};
    }
    // The parts a move, fade or cut on `pressed` acts on: every selected part when it is one of several; else, when
    // its track is one of several selected tracks, the parts of all of them that line up with it; else that part.
    enum class Align { start, end, any };
    std::vector<juce::ValueTree> gestureParts(const PartInfo& pressed, Align) const;
    // Selects them with `pressed` active. Several selected tracks stay selected, and are returned; a plain
    // selection of a part would leave its own track only.
    std::optional<ProjectSession::TrackSelection> selectGestureParts(const PartInfo& pressed, const std::vector<juce::ValueTree>& parts);
    double cutBeatAt(juce::Point<float> at, bool alt) const
    {
        const auto beat = beatAt(at.x);
        // D105: at sample depth an audio part is cut on a whole sample (Alt: where the pointer is).
        if (atSampleDepth(beat) && cutsAudio(at)) return alt ? beat : toWholeSample(beat);
        return alt ? std::round(beat * 960.0) / 960.0 : owner.session.snapToGrid(beat, scale);
    }
    bool cutsAudio(juce::Point<float> at) const
    {
        const auto targets = cutting ? cutTargets : cutTargetsAt(at);
        for (const auto& target : targets) if (owner.session.isAudioPart(target)) return true;
        return false;
    }
    void beginCut(const juce::MouseEvent& e);
    void extendCut(const juce::MouseEvent& e);
    void cancelCut() { cutting = false; cutTargets.clear(); cutBeats.clear(); }
    void paintCuts(juce::Graphics& g);
    std::vector<juce::ValueTree> cutTargets;
    std::vector<double> cutBeats;
    float cutPointerX = 0;
    bool cutting = false;
    // D79 glue: the parts the stroke crossed, in order, and the stroke itself. A press on a selected part brings the
    // selected parts of every crossed track; a stroke that crossed one part glues it to the next part on its track.
    // Overlapping parts are crossed together, the covered ones included.
    std::vector<juce::ValueTree> glueCrossed;
    std::vector<juce::Point<float>> glueStroke;
    bool gluing = false, glueWithSelection = false;
    void beginGlue(juce::Point<float> at);
    void collectGlue(juce::Point<float> at);
    void extendGlue(juce::Point<float> at)
    {
        // Every 4 pixels along the drag, so a fast stroke still crosses the parts between two mouse events.
        const auto from = glueStroke.back();
        const auto steps = std::max(1, juce::roundToInt(from.getDistanceFrom(at) / 4.0f));
        for (int i = 1; i <= steps; ++i) collectGlue(from + (at - from) * (static_cast<float>(i) / static_cast<float>(steps)));
        if (glueStroke.size() < 4096) glueStroke.push_back(at);
        repaint();
    }
    void cancelGlue() { if (gluing) repaint(); gluing = glueWithSelection = false; glueCrossed.clear(); glueStroke.clear(); }
    std::vector<juce::ValueTree> glueTargets() const;
    void paintGlue(juce::Graphics& g);
    void beginPaint(juce::Point<float> position);
    void extendPaint(float x);
    void paintPendingParts(juce::Graphics& g) const;
    //==============================================================================
    // D05 audio parts: waveform, missing state, left trim, drops from Finder and the Browser, pending import.
    juce::AudioFormatManager thumbnailFormats; // probes dropped files
    // Tracktion's thumbnails, saved on disk, so a reopened project draws its waveforms at once.
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnailBase>> thumbnails;
    std::set<juce::String> thumbnailsOfMissingFiles; // read again once their file is back (a relink)
    juce::AudioThumbnailBase* thumbnailFor(const juce::File& file);
    void paintOverChildren(juce::Graphics& g) override;
    void paintTrimReadout(juce::Graphics& g);
    // h:mm:ss.fff; D105: four decimals (tenths of a millisecond) where single samples are edited.
    static juce::String clockText(double seconds, int decimals = 3)
    {
        const auto unit = decimals == 4 ? 10000LL : 1000LL;
        const auto ticks = static_cast<long long>(std::llround(seconds * static_cast<double>(unit)));
        const auto whole = ticks / unit;
        return juce::String(whole / 3600) + ":" + juce::String((whole / 60) % 60).paddedLeft('0', 2) + ":"
             + juce::String(whole % 60).paddedLeft('0', 2) + "." + juce::String(ticks % unit).paddedLeft('0', decimals);
    }
    waveform::SampleReaders sampleReaders;
    // D73: `toFile` maps the seconds [from, to) are given in (a warped copy's) to the seconds of `file` (its
    // original), so a warped part draws at once from the original's overview, without waiting for its copy.
    // D77: `curve` scales each column by the part's gain curve at that column's original-file second (relative to
    // the part gain, which `gain` carries); `curveKey` tells one curve from another for the kept outlines.
    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> area, const juce::File& file, double from, double to, juce::Colour ink, bool split,
                       float gain = 1.0f, bool flipped = false, std::function<double(double)> toFile = {}, std::uint64_t map = 0,
                       std::function<float(double)> curve = {}, std::uint64_t curveKey = 0);
    // D105: the file's own samples for the visible columns (plus the smoothing margin), read once per paint.
    static waveform::ColumnPeaks rawPeaks(juce::AudioFormatReader& reader, juce::Rectangle<int> into, juce::Rectangle<int> visible,
                                          double from, double to, int first, int last)
    {
        const auto secondsPerPixel = (to - from) / into.getWidth();
        const auto left = std::max(into.getX(), visible.getX() - 4), right = std::min(into.getRight(), visible.getRight() + 4);
        return waveform::filePeaks(reader, from + (left - into.getX()) * secondsPerPixel, from + (right - into.getX()) * secondsPerPixel, first, last);
    }
    // D105: below one sample per pixel, one line through the samples of channels [first, last) (their mean, when
    // several share the area), a hairline at zero, and a dot on each sample once samples are 6 px apart. Values are
    // scaled by zoom and flattened at the area's edge, like the filled shape.
    static void paintSampleLine(juce::Graphics& g, juce::AudioFormatReader& reader, juce::Rectangle<float> into, juce::Rectangle<int> visible,
                                double from, double to, int first, int last, float zoom, juce::Colour ink);
    // The outline of a waveform drawn from the overview, kept between paints: reading the peaks and tracing the
    // curve is most of a repaint, and a scroll only moves the drawing. It is drawn again for another region, size,
    // zoom or file (or a file still being read), in runs of 512 columns so a long part keeps what a scroll reveals.
    struct WaveformOutline
    {
        juce::String file;
        juce::int64 thumbnail = 0, loaded = 0;
        std::uint64_t map = 0; // the warp map the peaks were read through, 0 without one
        int first = 0, last = 0, width = 0, height = 0, columnsFrom = 0, columnsTo = 0;
        double from = 0, to = 0;
        float zoom = 1.0f;
        bool operator==(const WaveformOutline&) const = default;
        std::uint64_t hash() const
        {
            auto key = static_cast<std::uint64_t>(file.hashCode64());
            const auto mix = [&key](std::uint64_t value) { key = (key ^ value) * 1099511628211ull; };
            for (const auto value : { thumbnail, loaded, static_cast<juce::int64>(map), static_cast<juce::int64>(first), static_cast<juce::int64>(last),
                                      static_cast<juce::int64>(width), static_cast<juce::int64>(height), static_cast<juce::int64>(columnsFrom),
                                      static_cast<juce::int64>(columnsTo) })
                mix(static_cast<std::uint64_t>(value));
            mix(std::hash<double> {}(from)); mix(std::hash<double> {}(to)); mix(std::hash<float> {}(zoom));
            return key;
        }
    };
    struct KeptOutline { WaveformOutline of; juce::Path path; std::uint64_t used = 0; };
    std::unordered_map<std::uint64_t, KeptOutline> waveformOutlines;
    // Last settled (hashCode, numSamplesFinished) per file, so a transient SmartThumbnail reload on undo/cut
    // keeps drawing the already-cached waveform outlines instead of blanking the part.
    struct ThumbnailState { juce::int64 hash = 0, loaded = 0; int channels = 0; };
    std::unordered_map<juce::String, ThumbnailState> lastThumbnailState;
    std::uint64_t outlinePaint = 0; // counts paints: an outline not drawn in the last two can go
    void fillKeptWaveform(juce::Graphics& g, juce::Rectangle<int> into, juce::Rectangle<int> visible, WaveformOutline of, const waveform::ColumnPeaks& peaksOf, bool allowCompute = true);
    // A part's title band always keeps the track colour; selecting the part turns its content into one neutral tone.
    // A row too low for a band turns whole, inside a thicker frame of the track colour.
    struct PartLook
    {
        juce::Colour track, body, title; // title: the ink of the name
        bool selected = false, band = true;
        juce::Colour accent() const { return selected ? style::colours::peacock : palette::accent; }
    };
    static constexpr float titleBandHeight = 16.0f, titleBandMinimum = 28.0f;
    // The name's row: its capitals sit midway between the band's top and its line; without a band it keeps 2 px above.
    static juce::Rectangle<float> captionArea(juce::Rectangle<float> rect, float lead, bool band)
    {
        return { rect.getX() + lead, rect.getY() + (band ? 0.0f : 2.0f), std::max(0.0f, rect.getWidth() - lead - 7), 13 };
    }
    static PartLook partLook(const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour, bool selected);
    static void paintPartBody(juce::Graphics& g, juce::Rectangle<float> rect, const PartLook& look);
    // Curves that cross the title take the ink of each colour they lie on.
    template <typename Paint> static void overBandAndBody(juce::Graphics& g, juce::Rectangle<float> rect, const PartLook& look, Paint&& paint)
    {
        if (look.track == look.body || !look.band) { paint(look.body); return; }
        const auto area = rect.toNearestInt();
        const auto split = juce::roundToInt(rect.getY() + titleBandHeight);
        { const juce::Graphics::ScopedSaveState saved(g); if (g.reduceClipRegion(area.withBottom(split))) paint(look.track); }
        { const juce::Graphics::ScopedSaveState saved(g); if (g.reduceClipRegion(area.withTop(split))) paint(look.body); }
    }
    void paintAudioPart(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const PartLook& look);
    // D76: " · 3 takes · linked 2" after an audio part's name.
    juce::String takesSuffix(const juce::ValueTree& identity) const
    {
        auto text = juce::String::fromUTF8(" \xc2\xb7 ") + juce::String(owner.session.partTakeCount(identity)) + " takes";
        if (const int linked = owner.session.takeGroupSize(identity); linked > 0) text << juce::String::fromUTF8(" \xc2\xb7 linked ") << linked;
        return text;
    }
    // D76 board 1: an audio part with takes draws its comp as it plays (each section's waveform from its take),
    // D66's dashed cuts and captions, and each cut's crossfade: a small X while it is narrower than 8 px, else
    // D70's drawing (the shaded overlap, both curves and its edges) with an accent edge while hovered or dragged.
    // A solo shows "Solo Take n" in accent.
    void paintAudioComp(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const PartLook& look, juce::Colour ink);
    // A cut's crossfade on screen: it reaches half its length to each side of the cut.
    std::pair<float, float> fadeEdges(double beat, double seconds) const
    {
        const double at = owner.session.secondsAtBeat(beat);
        return { xOfBeat(owner.session.beatAtSeconds(at - seconds / 2)), xOfBeat(owner.session.beatAtSeconds(at + seconds / 2)) };
    }
    // The cut crossfade under the pointer on an audio part with takes: its edges (wide enough to drag) or its X.
    std::optional<std::pair<CompFade, bool>> compFadeAt(juce::Point<float> point) const;
    // Tells one warp map from another for the kept outlines; never 0, which means no map.
    static std::uint64_t warpMapKey(const std::vector<audioQuantise::Marker>& markers, double length)
    {
        std::uint64_t key = 1469598103934665603ull;
        const auto mix = [&key](double value) { key = (key ^ std::hash<double> {}(value)) * 1099511628211ull; };
        mix(length);
        for (const auto& marker : markers) { mix(marker.source); mix(marker.warp); }
        return key | 1ull;
    }
    // The part's own region of its file, from..to in the part's (stretched) time: D71 divides by the stretch, D72
    // mirrors a reversed part into its original file and draws it flipped, and scales the drawing by its gain.
    void paintPartWaveform(juce::Graphics& g, juce::Rectangle<float> area, const ProjectSession::AudioPartView& view, double from, double to,
                           juce::Colour ink, bool split, const std::pair<std::function<float(double)>, std::uint64_t>& curve = {});
    // Audio seconds advance linearly with x only between tempo points (along a ramp or curve, only over a few
    // pixels), so a waveform drawn over beats [fromBeat, toBeat] is drawn one such span at a time: `paint` gets
    // each span's x range and its seconds since fromBeat. Inner cuts sit on whole pixels so spans abut exactly.
    void forEachTempoSpan(double fromBeat, double toBeat, const std::function<void(float x0, float x1, double s0, double s1)>& paint) const;
    // D72 board 3: while the Strip silence call-out is open, every previewed part dims what would go with the canvas
    // at 60 %, marks each new piece edge with a 1-px capLight line and draws the threshold as a dashed accent pair.
    void paintStripPreview(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, const ProjectSession::AudioPartView& view, bool split, juce::Colour threshold);
    void paintTrimmedAway(juce::Graphics& g, const PartInfo& part, juce::Colour colour);
    juce::ValueTree trimmingPart;
    double trimOriginal = 0, trimPreview = 0, trimEnd = 0, trimEarliest = 0;
    float trimDownX = 0;
    juce::String trimReadout;
    std::optional<std::pair<double, double>> partResizeLimits; // D05: an audio end's (minimum, maximum) length

    // D70 fades and crossfades (board 1 of the D70 mockup). A fade's curve runs from the edge to its length
    // across the part's height in the part's ink; the audio outside it is dimmed with the canvas. Handles sit
    // in the top corners (the top 10 px of the edge; the rest still trims); Option + vertical drag on a curve
    // steps its shape. The curves are Tracktion's own, so the drawing is what plays.
    using FadeShape = tracktion::AudioFadeCurve::Type;
    static constexpr float fadeHandleSize = 7.0f, fadeHandleZone = 10.0f, fadeMinimumWidth = 24.0f;
    struct FadeDrag
    {
        juce::ValueTree part;                // the pressed one, whose fade the readout shows
        std::vector<juce::ValueTree> parts; // every part that takes its length
        bool fadeIn = true;
        double original = 0, preview = 0, limit = 0, start = 0, end = 0;
        float downX = 0, originX = 0;   // the press and the fade's end then: the end follows the pointer's travel
        std::optional<double> snapBeat; // Cmd: the grid line the fade's end snapped to
    };
    std::optional<FadeDrag> fadeDrag;
    struct ShapeDrag
    {
        juce::ValueTree part;
        std::vector<juce::ValueTree> parts;
        ProjectSession::FadeEdge edge = ProjectSession::FadeEdge::in;
        std::vector<FadeShape> choices;
        int original = 0, preview = 0;
        float downY = 0;
    };
    std::optional<ShapeDrag> shapeDrag;

    // D71 part-edge time stretch (board 1 of the D71 mockup). Control over a part's edge band (below the D70 fade
    // handles) shows the stretch cursor and lifts the band; Control + drag stretches every selected part by the
    // grabbed part's ratio, each anchored at its opposite edge. MIDI snaps to the grid (Alt frees it), audio moves
    // freely (Cmd snaps). Control-click without moving opens the part menu on release. One undo step.
    struct StretchDrag
    {
        juce::ValueTree grabbed, track;
        bool fromLeft = false, audio = false, started = false, snapped = false, limited = false;
        std::vector<juce::ValueTree> parts;
        ProjectSession::StretchLimits limits;
        double start = 0, end = 0, ratio = 1, snapBeat = 0;
        float downX = 0;
        juce::Point<int> screen;
    };
    std::optional<StretchDrag> stretchDrag;
    struct StretchHover
    {
        juce::ValueTree part;
        bool fromLeft = false;
        bool operator==(const StretchHover&) const = default;
    };
    std::optional<StretchHover> stretchHover;
    bool audioPreparing = false; // a painted audio part is still preparing its stretched audio
    static constexpr float stretchThreshold = 3.0f;
    bool stretchTool() const
    {
        return owner.tool != Arrangement::Tool::paint && owner.tool != Arrangement::Tool::erase && owner.tool != Arrangement::Tool::cut
            && owner.tool != Arrangement::Tool::glue;
    }
    // The part whose edge band is under the pointer and whether it is the left edge.
    std::optional<std::pair<PartInfo, bool>> stretchEdgeAt(juce::Point<float> position) const;
    // True while Control is held over an edge band (the stretch cursor is set) or a stretch is armed.
    bool updateStretchHover(juce::Point<float> position, juce::ModifierKeys mods)
    {
        std::optional<StretchHover> next;
        if (mods.isCtrlDown() && !mods.isAnyMouseButtonDown() && stretchTool())
            if (const auto hit = stretchEdgeAt(position)) next = StretchHover { hit->first.identity, hit->second };
        if (next != stretchHover) { stretchHover = next; repaint(); }
        if (stretchHover) setMouseCursor(style::stretchCursor());
        return stretchHover.has_value() || stretchDrag.has_value();
    }
    void modifierKeysChanged(const juce::ModifierKeys& mods) override;
    // The cursor for a still pointer whose modifiers changed.
    void pointAgain(juce::Point<float> position, juce::ModifierKeys mods);
    // D156: with Select, Cmd draws on empty space and copies a dragged inline note. The cursor that says which.
    bool quickModifier(juce::ModifierKeys mods) const { return owner.tool == Arrangement::Tool::select && mods.isCommandDown(); }
    std::optional<juce::MouseCursor> quickCursorAt(juce::Point<float> position, juce::ModifierKeys mods) const;
    void armStretch(const PartInfo& part, bool fromLeft, const juce::MouseEvent& e);
    void dragStretch(const juce::MouseEvent& e);
    void finishStretch();
    bool stretching(const juce::ValueTree& identity) const
    {
        return stretchDrag && stretchDrag->started && stretchDrag->limits.refusal.isEmpty() && contains(stretchDrag->parts, identity);
    }
    // An audio part's view as the stretch would leave it: its time, offset, file length, stretch and fades scaled.
    std::optional<ProjectSession::AudioPartView> stretchedView(const juce::ValueTree& identity, std::optional<ProjectSession::AudioPartView> view) const;
    // The part as the stretch would leave it: MIDI in beats, audio in seconds.
    PartInfo stretchedPart(PartInfo part) const;
    // Where the dragged edge was before the stretch: a dashed 1-px line in the part's ink at 50 %.
    void paintStretchOrigin(juce::Graphics& g, const PartInfo& original, juce::Rectangle<float> rect, juce::Colour ink);
    // D104 slip editing. Cmd + Option over a part's body (not its edge bands or D70 fade handles) shows the slip
    // cursor; Cmd + Option + drag slides the content of the part, or of every selected part when it is selected,
    // under fixed edges. Free; Shift puts the grabbed content point on the nearest grid line. Audio stops at its
    // file. Only the content inside the edges shows (no ghost beyond them, by the composer's choice), with a readout chip.
    // Released without moving it is the Cmd-click it was before (toggle the part). One undo step.
    struct SlipDrag
    {
        juce::ValueTree grabbed;
        bool audio = false, started = false, snapped = false, limited = false, shift = false;
        std::vector<juce::ValueTree> parts;
        ProjectSession::SlipLimits limits;
        double grabBeat = 0, beats = 0, snapBeat = 0;
        float downX = 0, lastX = 0;
    };
    std::optional<SlipDrag> slipDrag;
    bool slipHover = false;
    static bool slipModifiers(juce::ModifierKeys mods) { return mods.isCommandDown() && mods.isAltDown() && !mods.isCtrlDown(); }
    // The part whose body is under the pointer: inside it, clear of the edge bands and the fade handles.
    std::optional<PartInfo> slipBodyAt(juce::Point<float> position) const;
    // True while Cmd + Option is held over a part's body (the slip cursor is set) or a slip is armed.
    bool updateSlipHover(juce::Point<float> position, juce::ModifierKeys mods)
    {
        slipHover = slipModifiers(mods) && !mods.isAnyMouseButtonDown() && stretchTool() && slipBodyAt(position).has_value();
        if (slipHover || slipDrag) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return slipHover || slipDrag.has_value();
    }
    void armSlip(const PartInfo& part, const juce::MouseEvent& e);
    void dragSlip(const juce::MouseEvent& e);
    void updateSlip();
    void finishSlip();
    bool slipping(const juce::ValueTree& identity) const
    {
        return slipDrag && slipDrag->started && slipDrag->limits.refusal.isEmpty() && contains(slipDrag->parts, identity);
    }
    // An audio part's view with its offset as the slip would leave it.
    std::optional<ProjectSession::AudioPartView> slippedView(const juce::ValueTree& identity, std::optional<ProjectSession::AudioPartView> view) const
    {
        if (!view || !slipping(identity)) return view;
        const auto seconds = slipDrag->beats * owner.session.secondsPerBeatAt(view->startSeconds);
        view->offsetSeconds = std::clamp(view->offsetSeconds - seconds, 0.0, std::max(0.0, view->sourceSeconds - view->lengthSeconds));
        return view;
    }
    // A MIDI part's notes in its own beats, moved as the slip would move them.
    std::vector<NoteEdit> slippedNotes(const juce::ValueTree& identity) const
    {
        auto notes = owner.session.notes(identity);
        if (slipping(identity))
            for (auto& note : notes) note.value.start += slipDrag->beats;
        return notes;
    }
    // "Slip +0.1.240 · grid" (MIDI: bars.beats.ticks) or "Slip −0.512 s · −0.1.024 · limit" (audio).
    juce::String slipReadout() const;
    // The grid line the grabbed point snapped to and the readout above the grabbed part.
    void paintSlipOverlay(juce::Graphics& g);
    // An audio part's name row: its name, the ratio badge when it is stretched, and the preparing bar.
    // D106: an audio take's region as D15's (selection at 35 %, danger outline and label) with the incoming
    // waveform in the danger ink, the latest stretch of the file (a loop take shows its current pass).
    void paintAudioRecording(juce::Graphics& g, const ProjectSession::AudioRecordingPreview& recording);
    bool captionCoveredByRecording(int track, juce::Rectangle<float> caption) const;
    // D106: " · Muted" and the crossed speaker after a muted part's name, in `text`.
    // A part's name stays at the left edge of the view while the part scrolls under it, never past its own end.
    float stickyLead(juce::Rectangle<float> part, float rest, const juce::String& name) const;
    void paintMutedCaption(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> caption);
    // D106: "N muted below" in a part's lower-left corner when it covers muted pieces; drops on a narrow or short part.
    void paintMutedBelow(juce::Graphics& g, juce::Rectangle<float> rect, int count, juce::Colour ink);
    void paintAudioCaption(juce::Graphics& g, const juce::String& name, juce::Rectangle<float> caption, juce::Colour ink, juce::Colour barInk,
                           const std::optional<ProjectSession::AudioPartView>& view, float barY);
    // D75: " · Tape" after the name of a part that plays a copy (stretched or warped) in a mode other than Polyphonic.
    static juce::String modeSuffix(const std::optional<ProjectSession::AudioPartView>& view)
    {
        if (!view || view->stretchMode == stretch::Mode::polyphonic || view->originalSeconds <= 0 || view->araPlugin.isNotEmpty()) return {};
        return juce::String::fromUTF8(" · ") + stretch::nameOf(view->stretchMode);
    }
    // D75: Tape's pitch change at a ratio: "−12 st", "+7.0 st" (one decimal when not whole), a true minus sign.
    static juce::String semitonesText(double ratio)
    {
        const auto st = stretch::tapeSemitones(ratio);
        const auto tenth = std::round(st * 10.0) / 10.0;
        const auto whole = std::abs(tenth - std::round(tenth)) < 1.0e-9;
        const auto sign = tenth < -1.0e-9 ? juce::String::fromUTF8("−") : tenth > 1.0e-9 ? juce::String("+") : juce::String();
        return sign + (whole ? juce::String(juce::roundToInt(std::abs(tenth))) : juce::String(std::abs(tenth), 1)) + " st";
    }
    // "+4.2 dB", "−3.0 dB": one decimal, a true minus sign.
    static juce::String gainText(double db)
    {
        const auto tenth = std::round(db * 10.0) / 10.0;
        return (tenth < 0 ? juce::String::fromUTF8("−") : juce::String("+")) + juce::String(std::abs(tenth), 1) + " dB";
    }
    // D72: an audio part's tooltip spells out its badges.
    juce::String getTooltip() override
    {
        const auto pointer = getMouseXYRelative();
        // D144: a header whose name is shortened says it whole.
        if (const int x = pointer.x - owner.viewport.getViewPositionX(); x >= 0 && x < labelWidth)
        {
            const int row = rowAt(static_cast<float>(pointer.y));
            if (outputArrowArea(row).expanded(2.0f).contains(pointer.toFloat())) // D150
            {
                const auto track = owner.session.trackIdentity(rows[static_cast<size_t>(row)].track);
                return (owner.session.outputsCollapsed(track, false) ? "Show the output channels of " : "Hide the output channels of ") + owner.session.trackName(track);
            }
            if (row >= 0 && rows[static_cast<size_t>(row)].track >= 0)
                if (const auto missing = owner.session.missingOutput(owner.session.trackIdentity(rows[static_cast<size_t>(row)].track)); missing.isNotEmpty())
                    return "This instrument has n" + missing.substring(1) + ". The channel is silent.";
            // D149: the icon says its name and the kind it stands in for.
            if (const auto icon = shownHeaderIcon(row); icon.isNotEmpty() && headerIconArea(row).contains(pointer.toFloat()))
            {
                const auto& entry = rows[static_cast<size_t>(row)];
                return style::trackIcon::find(icon)->name + ", " + (entry.isFolder ? juce::String("folder")
                    : trackKind::isAudio(owner.session.trackIdentity(entry.track)) ? juce::String("audio track") : juce::String("MIDI track"));
            }
            if (row >= 0 && rows[static_cast<size_t>(row)].track >= 0) // D151
                if (const auto link = owner.session.trackLink(owner.session.trackIdentity(rows[static_cast<size_t>(row)].track)))
                    return link->problem.isNotEmpty() ? link->problem
                        : headerNameTooltip(row) + (headerNameTooltip(row).isEmpty() ? "" : "\n") + "Plays " + link->instrumentName + " on " + link->trackName
                              + ", channel " + juce::String(link->channel) + (link->silence.isEmpty() ? juce::String(".") : ". Silent: " + link->silence + ".");
            return headerNameTooltip(row);
        }
        const auto part = partAt(pointer.toFloat());
        return part && part->audio ? owner.audioPartTooltip(part->identity) : juce::String();
    }
    juce::String barsLength(double startBeat, double beats) const
    {
        const auto meter = owner.session.timeSignatureAt(startBeat);
        const auto barTicks = std::max(1, juce::roundToInt(meter.numerator * 4.0 / meter.denominator * 960.0));
        const auto ticks = juce::roundToInt(beats * 960.0);
        const auto rest = ticks % barTicks;
        return juce::String(ticks / barTicks) + "." + juce::String(rest / 960) + "." + juce::String(rest % 960).paddedLeft('0', 3);
    }
    // "Stretch 125 % · 2.2.000 · grid" (MIDI: bars.beats.ticks) or "Stretch 400 % · limit · 6.000 s" (audio: the total).
    juce::String stretchReadout() const;
    // The grabbed part's readout above its dragged edge and, when snapped, the grid line it snapped to.
    void paintStretchOverlay(juce::Graphics& g);
    juce::ValueTree hoverAudio, hoverCrossfade;
    struct FadeLayout
    {
        juce::Rectangle<float> rect;
        double fadeIn = 0, fadeOut = 0, overlapIn = 0, overlapOut = 0;
        FadeShape inShape = FadeShape::convex, outShape = FadeShape::convex;
        float inEnd = 0, outStart = 0, overlapEnd = 0;
        bool crossfadeOn() const { return overlapIn > 0 && fadeIn > 0; }
        float handleInX() const { return fadeIn > 0 ? inEnd : rect.getX() + fadeHandleSize / 2 + 0.5f; }
        float handleOutX() const { return fadeOut > 0 ? outStart : rect.getRight() - fadeHandleSize / 2 - 0.5f; }
    };
    static juce::String shapeName(ProjectSession::FadeEdge edge, FadeShape shape)
    {
        if (edge == ProjectSession::FadeEdge::crossfade) return shape == FadeShape::linear ? "Equal gain" : "Equal power";
        return shape == FadeShape::linear ? "Linear" : shape == FadeShape::concave ? "Concave" : shape == FadeShape::sCurve ? "S-curve" : "Convex";
    }
    // While parts are dragged, every audio part shows the fades the move would leave: a crossfade forms as two
    // parts meet, follows the overlap and goes once they part, before the mouse is released.
    // What fadeLayout reads of a part's view: a paint asks it three times per part (its body, fades and overlap),
    // and copying the whole view (a warped slice's markers among it) each time costs more than the layout.
    std::optional<FadeTimes> fadeView(const juce::ValueTree& identity) const;
    std::optional<ProjectSession::AudioPartView> readFadeView(const juce::ValueTree& identity) const
    {
        if (!dragging || (previewStart == moving.start && previewTrack == moving.track)) return stretchedView(identity, audioView(identity));
        // The whole preview is worked out once per paint, for every part it changes.
        const auto preview = [this]
        {
            const auto moved = groupDrag ? owner.session.selectedArrangementParts() : std::vector<juce::ValueTree> { moving.identity };
            return owner.session.audioPartsMoved(moved, previewTrack - moving.track, previewStart - moving.start);
        };
        std::unordered_map<juce::String, ProjectSession::AudioPartView> outsidePaint;
        if (paintModel && !paintModel->moved) paintModel->moved = preview();
        else if (!paintModel) outsidePaint = preview();
        const auto& views = paintModel ? *paintModel->moved : outsidePaint;
        const auto found = views.find(identity[tracktion::IDs::id].toString());
        return found != views.end() ? std::optional(found->second) : audioView(identity);
    }
    std::optional<FadeLayout> fadeLayout(const PartInfo& part, juce::Rectangle<float> rect) const;
    // A fade's curve from x0 to x1 (rising: a fade in); closed over the top it is the dimmed area outside it.
    static juce::Path fadePath(juce::Rectangle<float> rect, float x0, float x1, FadeShape shape, bool rising, bool area);
    void paintFades(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour);
    // The overlap at an audio part's start, painted after every part so the earlier part (or a lifted one being
    // dragged over it) never hides it: the X of the two curves across exactly the overlap with the earlier part's
    // end a 1-px line, or, with the crossfade removed, that hidden end dashed (the overlap sums).
    void paintOverlap(juce::Graphics& g, const PartInfo& part, juce::Rectangle<float> rect, juce::Colour colour);
    struct FadeHit { PartInfo part; bool fadeIn = true; };
    std::optional<FadeHit> fadeHandleAt(juce::Point<float> position) const;
    struct ShapeHit { PartInfo part; ProjectSession::FadeEdge edge = ProjectSession::FadeEdge::in; };
    std::optional<ShapeHit> fadeShapeAt(juce::Point<float> position) const;
    // The fade curve of one audio part under the pointer (8 px either side of it, or the top 10 px over it).
    std::optional<ShapeHit> fadeShapeOn(const PartInfo& part, juce::Point<float> position) const;
    void beginFadeDrag(const FadeHit& hit, float x);
    void beginShapeDrag(const ShapeHit& hit, float y);
    void dragFade(const juce::MouseEvent& e);
    void endFadeGesture();
    void updateFadeHover(juce::Point<float> position);
    // A chip's top: `above` px over the part, or just inside its top edge when that would be under the band.
    float chipTop(const juce::Rectangle<float>& part, float above) const
    {
        const auto y = part.getY() - above;
        return y >= static_cast<float>(bodyTop()) + 1.0f ? y : part.getY() + 3.0f;
    }
    void paintFadeChip(juce::Graphics& g, float x, float y, const juce::String& text);
    // The Option-drag chip: the edge's shapes, the previewed one lit, and its name; above the part (inside its
    // top on the first visible row). Fades and crossfades alike.
    struct ShapeChip { juce::Rectangle<float> box; FadeShape shape; juce::String label; };
    std::optional<ShapeChip> shapeChip() const;
    void paintFadeOverlay(juce::Graphics& g);
    std::optional<PartInfo> partStartAt(juce::Point<float> position) const;
    // D112: range gestures and drawing (ArrangementTimelineRange.cpp).
    struct RangeDrag { juce::Point<float> down; double anchor = 0; int row = 0; bool moved = false; };
    std::optional<RangeDrag> rangeDrag;
    bool rangeRow(int row) const;
    bool partZoneAt(juce::Point<float> position) const;
    bool rangeGestureAt(juce::Point<float> position, juce::ModifierKeys mods) const;
    void beginRange(const juce::MouseEvent& e);
    void dragRange(const juce::MouseEvent& e);
    void finishRange();
    juce::String rangeReadout(const range::Selection&) const;
    void paintRange(juce::Graphics& g);
    void paintRangeRuler(juce::Graphics& g);
    // D113: a drag on the ruler selects timeline time; a click locates the playhead on release; within a few
    // pixels of the playhead a drag scrubs it. Both are in ArrangementTimelineRange.cpp.
    struct TimelineDrag { juce::Point<float> down; double anchor = 0; bool moved = false; };
    std::optional<TimelineDrag> timelineDrag;
    bool playheadGripAt(float x) const;
    void beginTimeline(const juce::MouseEvent& e);
    void dragTimeline(const juce::MouseEvent& e);
    void finishTimeline(const juce::MouseEvent& e);
    void paintTimeline(juce::Graphics& g);

    // Drops: the files and their lengths, the target row (or empty space), the start and any refusal.
    struct AudioDrop
    {
        juce::Array<juce::File> files;
        // name, length (importable files only): seconds, or beats for the parts of MIDI files (D119).
        std::vector<std::pair<juce::String, double>> items;
        bool midi = false, mixed = false;
        juce::String midiError;
        int row = -1;            // the target track's row; -1 over empty space
        juce::ValueTree track;
        double beat = 0;
        juce::String refusal;
        juce::Point<float> at;
        bool active = false;
    } audioDrop;
    void prepareAudioDrop(const juce::Array<juce::File>& files)
    {
        audioDrop = {};
        audioDrop.files = files;
        const auto midiFiles = std::count_if(files.begin(), files.end(), [](const juce::File& f) { return midiFile::isMidiFile(f); });
        audioDrop.midi = midiFiles > 0;
        audioDrop.mixed = midiFiles > 0 && midiFiles < files.size();
        if (audioDrop.midi)
        {
            for (const auto& file : files)
            {
                if (audioDrop.mixed) break;
                midiFile::Content content;
                if (const auto read = midiFile::read(file, content); read.failed()) audioDrop.midiError = read.getErrorMessage();
                else for (const auto& part : content.parts) audioDrop.items.emplace_back(part.name, part.events.getEndTime());
            }
            return;
        }
        if (thumbnailFormats.getNumKnownFormats() == 0) thumbnailFormats.registerBasicFormats();
        for (const auto& file : files)
            if (const auto probe = audioMedia::probe(thumbnailFormats, file); probe.ok()) audioDrop.items.emplace_back(file.getFileName(), probe.seconds);
    }
    void updateAudioDrop(juce::Point<float> at, bool free);
    void clearAudioDrop()
    {
        if (!audioDrop.active && audioDrop.files.isEmpty()) return;
        audioDrop = {};
        repaint();
    }
    void dropAudio()
    {
        const auto drop = audioDrop;
        clearAudioDrop();
        if (drop.refusal.isNotEmpty()) { if (owner.onError) owner.onError(drop.refusal); return; }
        if (drop.midi) { if (owner.onMidiDropped) owner.onMidiDropped(drop.files, drop.track, drop.beat); return; }
        if (owner.onAudioDropped) owner.onAudioDropped(drop.files, drop.track, drop.beat);
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return !files.isEmpty(); }
    juce::Array<juce::File> filesOf(const juce::StringArray& paths) const
    {
        juce::Array<juce::File> files;
        for (const auto& path : paths) if (juce::File::isAbsolutePath(path)) files.add(juce::File(path));
        return files;
    }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override
    {
        prepareAudioDrop(filesOf(files));
        updateAudioDrop({ static_cast<float>(x), static_cast<float>(y) }, juce::ModifierKeys::currentModifiers.isAltDown());
    }
    void fileDragMove(const juce::StringArray& files, int x, int y) override
    {
        if (audioDrop.files != filesOf(files)) prepareAudioDrop(filesOf(files));
        updateAudioDrop({ static_cast<float>(x), static_cast<float>(y) }, juce::ModifierKeys::currentModifiers.isAltDown());
    }
    void fileDragExit(const juce::StringArray&) override { clearAudioDrop(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override
    {
        prepareAudioDrop(filesOf(files));
        updateAudioDrop({ static_cast<float>(x), static_cast<float>(y) }, juce::ModifierKeys::currentModifiers.isAltDown());
        dropAudio();
    }

    // Ghosts, shared by a drop and a pending import: row 0 is the target track, k > 0 the k-th new track below
    // it (or below the last track when there is no target).
    int ghostRowHeight() const { return trackHeight::normal; }
    juce::Rectangle<float> ghostRow(int targetRow, int k) const
    {
        const int left = owner.viewport.getViewPositionX();
        if (targetRow >= 0 && k == 0) return juce::Rectangle<int>(left, top(targetRow), getWidth() - left, height(targetRow)).toFloat();
        const int base = targetRow >= 0 ? top(targetRow) + height(targetRow) : std::max(bodyTop(), normalContentBottom());
        const int index = targetRow >= 0 ? k - 1 : k;
        return juce::Rectangle<int>(left, base + index * ghostRowHeight(), getWidth() - left, ghostRowHeight()).toFloat();
    }
    juce::Rectangle<float> ghostPart(juce::Rectangle<float> row, double beat, double seconds) const
    {
        const auto end = owner.session.beatAtSeconds(owner.session.secondsAtBeat(beat) + seconds);
        return { xOfBeat(beat), row.getY() + 3, static_cast<float>(std::max(6.0, (end - beat) * scale)), row.getHeight() - 6 };
    }
    void paintGhostHeader(juce::Graphics& g, juce::Rectangle<float> row, bool midi = false);
    void paintGhostPart(juce::Graphics& g, juce::Rectangle<float> rect, const juce::String& name, const juce::String& detail,
                        juce::Colour edge, std::optional<float> progress = {});
    static juce::String lengthText(double seconds)
    {
        const auto tenths = juce::roundToInt(seconds * 10.0);
        return juce::String(tenths / 36000) + ":" + juce::String((tenths / 600) % 60).paddedLeft('0', 2) + ":"
             + juce::String((tenths / 10) % 60).paddedLeft('0', 2) + "." + juce::String(tenths % 10);
    }
    void paintAudioDrop(juce::Graphics& g);
    // The pending import: each file waits at its place with a progress fill; the call-out hangs from the first.
    juce::Rectangle<float> pendingAnchor;
    void paintPendingImport(juce::Graphics& g);
    void layoutPendingImport();
    std::vector<ProjectSession::PartSpec> paintPreview;
    std::vector<juce::ValueTree> eraseTargets;
    int paintTrack = 0;
    bool painting = false, erasing = false;
};
}
